# Проєктування застосунку на FreeRTOS (ЛР4)

## 1. Конфігурація ядра FreeRTOS

- **Версія ядра:** `FreeRTOS-Kernel V11.3.3` (`firmware/Middlewares/FreeRTOS`, git submodule `8959280`)
- **Порт:** `portable/GCC/ARM_CM0/port.c` (`PRIMASK`-маскування замість `BASEPRI` + `--wrap=vStartFirstTask` і `EXTI0_IRQHandler` як PendSV-трамплін, оскільки модель Cortex-M3 у Wokwi ігнорує `SCB->ICSR PENDSVSET`, `SVC` і читання `NVIC->IP[]`; повністю сумісний із реальним STM32F103).
- **Схема heap:** `heap_4.c`, `configTOTAL_HEAP_SIZE = 10 240 Б` (10 КБ; `min_ever_free = 2 952 Б` у S3) + увімкнено `configSUPPORT_STATIC_ALLOCATION = 1` (підготовка до ЛР5 QP/C).
- **Частота тіку:** `configTICK_RATE_HZ = 1000 Гц` (1 мс роздільна здатність затримок).
- **HAL Timebase (`stm32f1xx_hal_timebase_tim.c`):** до старту планувальника — `DWT->CYCCNT` (мілісекундний лічильник без залежності від `TIM4` у Wokwi), після старту — `xTaskGetTickCount()`.
- **Пріоритети NVIC:** `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY = 5`; `EXTI15_10` та `USART1` на рівні `5`, `EXTI0` (PendSV-трамплін) та `SysTick` на рівні `15`.
- **Діагностика:** `configCHECK_FOR_STACK_OVERFLOW = 2`, `configUSE_MALLOC_FAILED_HOOK = 1`, `configGENERATE_RUN_TIME_STATS = 1` (`DWT->CYCCNT`), `configUSE_TICK_HOOK = 1`, `traceTASK_SWITCHED_IN()` → вивід 3-бітного пріоритету на `PROBE0..PROBE2`.

## 2. Розбиття на задачі, пріоритети і стеки (`tag lab4`, `7b1b8e3`)

| Задача | Пріоритет | Запуск / блокування | Стек (слів / Б) | Запас у S3 (слів) | Обґрунтування вимогами PRD (deadline-monotonic) |
|---|---:|---|---:|---:|---|
| `event` (`vEventTask`) | **5** (найвищий) | `ulTaskNotifyTake()` від `EXTI15_10` ISR | 224 / 896 Б | **110** | Найжорсткіша вимога реакції на подію **FR-04 (≤ 20 мс)** → `max 8.02 мс` |
| `sensor` (`vSensorTask`) | **4** | `vTaskDelayUntil(10 ms)` *(з ресинхр. при overrun)* | 224 / 896 Б | **125** | Періодика `MPU-6050` **FR-02** + `ADC1` кожні 100 мс (**FR-05**) |
| `cmd` (`vCmdTask`) | **3** | `xStreamBufferReceive()` + авто-бенчмарк | 384 / 1536 Б | **148** | Інтерактивний CLI **FR-09**; більший стек під `printf`/`vTaskGetRunTimeStats` |
| `logger` (`vLoggerTask`) | **2** | `xQueueReceive(qLog)` | 256 / 1024 Б | **175** | Запис у MicroSD по SPI1 (**FR-07**) через чергу `qLog[16]` |
| `oled` (`vOledTask`) | **1** (найнижчий) | `vTaskDelay(500 / 150 ms)` | 256 / 1024 Б | **138** | Довге оновлення OLED по I²C1 (**FR-08**, по 1 сторінці під `i2cMutex`) |
| `IDLE` | **0** | Автоматично ядром (static) | 128 / 512 Б | **101** | Простій CPU (`29%` у S1, `11%` у S3) |

## 3. Діаграма взаємодії задач і примітивів синхронізації

```mermaid
flowchart LR
    EXTI["EXTI15_10 ISR\n(PB12)"] -- "vTaskNotifyGiveFromISR" --> Event["vEventTask (prio 5)"]
    UART_ISR["USART1 RXNE ISR"] -- "xStreamBufferSendFromISR\n(sbUartRx 128B)" --> Cmd["vCmdTask (prio 3)"]
    Tick["SysTick 1 kHz"] -- "vTaskDelayUntil 10ms" --> Sensor["vSensorTask (prio 4)"]

    Event -- "xQueueSend (qLog, 16)" --> Logger["vLoggerTask (prio 2)"]
    Sensor -- "xQueueSend (qLog, 16)" --> Logger

    Sensor -- "i2cMutex (PI)" --> I2C1["I2C1 Bus\n(MPU-6050 + SSD1306)"]
    Oled["vOledTask (prio 1)"] -- "i2cMutex (PI)" --> I2C1

    Event -- "uartMutex" --> UART["USART1 TX"]
    Cmd -- "uartMutex" --> UART
    Logger --> SPI1["SPI1 Bus\n(MicroSD)"]
```
