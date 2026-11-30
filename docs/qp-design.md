# Проєктування застосунку на QP/C поверх FreeRTOS (ЛР5)

## 1. Активні об’єкти (AO) та пріоритети

Ядро: `FreeRTOS-Kernel V11.3.3` (та сама версія й конфігурація тіку 1000 Гц, що в ЛР4).  
Фреймворк: `QP/C v8.1.6` (`firmware/Middlewares/qpc`, порт `ports/freertos`, ліцензія **GPLv3** для навчального проєкту).

| AO | Файл | Пріоритет | Черга / Стек | Роль і обґрунтування пріоритету |
|---|---|---:|---:|---|
| **`AO_Bus`** | `ao_bus.c` | **6** (найвищий) | 8 / 640 Б | **AO-власник шини `I2C1`** (`MPU-6050` + `SSD1306`). Пріоритет вищий за всіх клієнтів (`Sensor`, `Display`) — аналог протоколу стелі пріоритетів (Priority Ceiling), інверсія пріоритетів неможлива. |
| **`AO_Sensor`** | `ao_sensor.c` | **5** | 8 / 640 Б | Періодичний `QTimeEvt` 10 мс (**FR-02**), запитує `MPU-6050` через `AO_Bus`, читає `ADC1`, публікує `SAMPLE_READY_SIG`. |
| **`AO_Controller`** | `ao_controller.c` | **4** | 8 / 640 Б | **Ієрархічна машина станів (HSM)** із суперстаном `Controller_active` і підстанами `unlocked / armed / alarm`. Реакція на `BUTTON_SIG` (**FR-04**) і детекція інцидентів (**FR-03/FR-05/FR-06**). |
| **`AO_Console`** | `ao_console.c` | **3** | 8 / 1280 Б | **AO-власник `USART1 TX`** і парсер CLI (**FR-09**). Приймає `LINE_SIG` з ISR і `REPLY_SIG` від інших AO — `uartMutex` більше не потрібен. |
| **`AO_Logger`** | `ao_logger.c` | **2** | 8 (+ defer 8) / 768 Б | **AO-власник `SPI1` / MicroSD** (**FR-07**). Пише по 1 блоку за RTC-крок із `QTimeEvt` `LOG_POLL_SIG` і відкладає вхідні `LOG_SIG` через `QActive_defer/recall`. |
| **`AO_Display`** | `ao_display.c` | **1** (найнижчий) | 8 / 640 Б | Періодично (500 / 150 мс) оновлює `SSD1306` (**FR-08**) по 1 сторінці за запит `BUS_REQ_SIG` до `AO_Bus`. |

---

## 2. Таблиця заміни механізмів ЛР4 на механізми QP/C (ЛР5 §4.2 та §4.3)

| Що було в ЛР4 (FreeRTOS) | Що стало в ЛР5 (QP/C на FreeRTOS) | Де в проєкті |
|---|---|---|
| `vEventTask` (prio 5) + змінні `mode`/`seal` | `AO_Controller` (prio 4), ієрархічна МС `active → {unlocked, armed, alarm}` | `ao_controller.c` |
| `vSensorTask` (prio 4) + `vTaskDelayUntil(10 ms)` | `AO_Sensor` (prio 5) + періодична `QTimeEvt` (`SENSOR_TICK_SIG`, 10 мс) | `ao_sensor.c` |
| `vCmdTask` (prio 3) + `sbUartRx` + `uartMutex` | `AO_Console` (prio 3, власник UART TX) + `LINE_SIG` (ISR) + `REPLY_SIG` | `ao_console.c`, `bsp.c` |
| `vLoggerTask` (prio 2) + `qLog` | `AO_Logger` (prio 2) + `LOG_SIG` + `QActive_defer/recall` + `LOG_POLL_SIG` | `ao_logger.c` |
| `vOledTask` (prio 1) + `vTaskDelay()` | `AO_Display` (prio 1) + `DISPLAY_TICK_SIG` + посторінкові `BUS_REQ_SIG` | `ao_display.c` |
| **`i2cMutex` (м’ютекс спільної шини)** | **`AO_Bus` (prio 6, AO-власник `I2C1`)** + `BUS_REQ_SIG`/`BUS_DONE_SIG` | `ao_bus.c` |
| `vTaskNotifyGiveFromISR(hEventTask)` | `Q_NEW_X_FROM_ISR` + `QACTIVE_POST_X_FROM_ISR(AO_Controller, BUTTON_SIG)` | `bsp.c` |
| Глобальні `g_last_imu` / `g_last_light` | Публікація-підписка `QACTIVE_PUBLISH(SAMPLE_READY_SIG)` та `ALARM_SIG` | `ao_sensor.c`, `ao_controller.c`, `ao_display.c` |
| Динамічний `heap_4` (10 КБ) | Повністю статичні стеки, черги, пули подій (`Pool 1: 16`, `Pool 2: 12`) | `main.c` |

---

## 3. Діаграма взаємодії активних об’єктів

```mermaid
flowchart LR
    Tick["SysTick ISR\n(vApplicationTickHook)"] -- "QTIMEEVT_TICK_FROM_ISR" --> Sensor["AO_Sensor (5)\nidle / waiting / fault"]
    EXTI["EXTI15_10 ISR (PB12)"] -- "BUTTON_SIG" --> Ctrl["AO_Controller (4)\nHSM: active -> unlocked/armed/alarm"]
    UART_ISR["USART1 RXNE ISR"] -- "LINE_SIG" --> Console["AO_Console (3)\nUART TX Owner"]

    Sensor -- "BUS_REQ / BUS_DONE" --> Bus["AO_Bus (6)\nI2C1 Owner\nserving / fault"]
    Display["AO_Display (1)\nidle / updating"] -- "BUS_REQ / BUS_DONE" --> Bus

    Sensor -. "PUBLISH SAMPLE_READY" .-> Ctrl
    Sensor -. "PUBLISH SAMPLE_READY" .-> Display
    Ctrl -. "PUBLISH ALARM" .-> Display
    Ctrl -. "PUBLISH ALARM" .-> Logger["AO_Logger (2)\nSPI1 SD Owner\nidle / writing (deferQ)"]

    Ctrl -- "LOG_SIG" --> Logger
    Console -- "CMD_*_SIG" --> Ctrl
    Console -- "CMD_LOG_SCAN / SCENARIO" --> Logger
    Console -- "CMD_SCENARIO" --> Display
    Console -- "CMD_FAULT_I2C" --> Bus
    Ctrl -- "REPLY_SIG" --> Console
    Logger -- "REPLY_SIG" --> Console
    Bus -- "REPLY_SIG" --> Console
```

Повні PlantUML-діаграми усіх 6 машин станів та діаграма послідовності S3 знаходяться у [`docs/statecharts/`](statecharts/).

---

## 4. Статична пам’ять QP/C (ЛР5 §8.4)

| Складова | Розрахунок | Обсяг (Б) |
|---|---|---:|
| Стеки 6 задач AO | `(160 + 160 + 160 + 320 + 192 + 160) × 4` | **4 608 Б** |
| Стек `IDLE` | `96 × 4` | **384 Б** |
| Черги 6 AO (`QEvtPtr[8]`) | `6 × 8 × 4` | **192 Б** |
| Черга відкладених подій `Logger` (`defer_sto[8]`) | `8 × 4` | **32 Б** |
| Пул подій 1 (`SmallEvtUnion[16]`) | `16 × sizeof(SmallEvtUnion)` (~48 Б) | **~768 Б** |
| Пул подій 2 (`MediumEvtUnion[12]`) | `12 × sizeof(MediumEvtUnion)` (~72 Б) | **~864 Б** |
| Структури AO (`StaticTask_t` + `StaticQueue_t` + приватні поля) | `6 × ~210 Б` | **~1 260 Б** |
| Таблиця підписників (`subscrSto[MAX_PUB_SIG]`) | `z map-файла` | **~24 Б** |
| Стек переривань (MSP) | `_Min_Stack_Size = 0x400` | **1 024 Б** |
