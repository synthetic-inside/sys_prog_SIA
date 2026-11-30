# Проєктування застосунку на FreeRTOS (ЛР4)

## 1. Конфігурація ядра FreeRTOS

- **Версія ядра:** `FreeRTOS-Kernel V11.3.3` (`firmware/Middlewares/FreeRTOS`, git submodule `8959280`)
- **Порт:** `portable/GCC/ARM_CM3/port.c` (ARM Cortex-M3 без FPU для `STM32F103C8`)
- **Схема heap:** `heap_4.c`, `configTOTAL_HEAP_SIZE = 10 240 Б` (10 КБ) + увімкнено `configSUPPORT_STATIC_ALLOCATION = 1` (підготовка до ЛР5 QP/C)
- **Частота тіку:** `configTICK_RATE_HZ = 1000 Гц` (1 мс роздільна здатність затримок)
- **HAL Timebase Source:** `TIM4` (`stm32f1xx_hal_timebase_tim.c`, 1 кГц) — звільняє `SysTick` виключно для FreeRTOS (`LR4 §4.10`).
- **NVIC Priority Grouping:** `NVIC_PRIORITYGROUP_4` (4 біти пріоритету витіснення, 0 субпріоритетів); `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY = 5`. Переривання `EXTI15_10` та `USART1` мають пріоритет `5`, `SysTick`/`PendSV`/`TIM4` — `15`.
- **Діагностика:** `configCHECK_FOR_STACK_OVERFLOW = 2`, `configUSE_MALLOC_FAILED_HOOK = 1`, `configGENERATE_RUN_TIME_STATS = 1` (лічильник `DWT->CYCCNT`), `configUSE_TICK_HOOK = 1`, `traceTASK_SWITCHED_IN()` → вивід пріоритету на `PROBE0..PROBE2`.

## 2. Розбиття на задачі, пріоритети і стеки

| Задача | Пріоритет | Запуск / блокування | Стек (слів / Б) | Обґрунтування вимогами PRD (deadline-monotonic) |
|---|---:|---|---:|---|
| `event` (`vEventTask`) | **5** (найвищий) | `ulTaskNotifyTake()` від `EXTI15_10` ISR | 224 / 896 Б | Найжорсткіша вимога реакції на подію **FR-04 (≤ 20 мс)** |
| `sensor` (`vSensorTask`) | **4** | `vTaskDelayUntil(10 ms)` | 224 / 896 Б | Жорсткий період 10 мс і джитер **FR-02 (≤ 2 мс)** + ADC кожні 100 мс (FR-05) |
| `cmd` (`vCmdTask`) | **3** | `xStreamBufferReceive()` від `USART1` ISR | 384 / 1536 Б | Інтерактивний CLI **FR-09 (≤ 100 мс)**; більший стек під `printf`/`vTaskGetRunTimeStats` |
| `logger` (`vLoggerTask`) | **2** | `xQueueReceive(qLog)` | 256 / 1024 Б | Запис у MicroSD по SPI1 (**FR-07**) може відкладатися без втрат у черзі на 16 записів |
| `oled` (`vOledTask`) | **1** (найнижчий) | `vTaskDelay(500 / 150 ms)` | 256 / 1024 Б | Довге оновлення OLED по I²C1 (**FR-08**): має поступатися всім іншим задачам |
| `IDLE` | **0** | Автоматично ядром (static) | 96 / 384 Б | Простій CPU, підрахунок вільного ресурсу в `vTaskGetRunTimeStats()` |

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
