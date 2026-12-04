# Проєктування застосунку на QP/C поверх FreeRTOS (ЛР5)

## 1. Активні об’єкти (AO) та пріоритети

Ядро: `FreeRTOS-Kernel V11.3.3` (порт `ARM_CM0` із `PRIMASK` + `EXTI0` PendSV-трампліном і захистом `g_crit_depth` для сумісності з Wokwi STM32F103; частота тіку `1000 Гц`).  
Фреймворк: `QP/C v8.1.6` (`firmware/Middlewares/qpc`, порт `ports/freertos`, ліцензія **GPLv3** для навчального проєкту).

| AO | Файл | Пріоритет | Черга / Стек | Роль і обґрунтування пріоритету |
|---|---|---:|---:|---|
| **`AO_Controller`** | `ao_controller.c` | **6** (найвищий) | 12 / 800 Б (`200 w`) | **Ієрархічна машина станів (HSM)** із суперстаном `Controller_active` і підстанами `unlocked / armed / alarm`. Не є клієнтом `AO_Bus` і не блокується — забезпечує субмілісекундну реакцію на `BUTTON_SIG` (**FR-04**: `0.35–0.44 мс` у S3!) та керує LED/Servo (**FR-03/FR-05/FR-06**). |
| **`AO_Bus`** | `ao_bus.c` | **5** | 12 / 800 Б (`200 w`) | **AO-власник шини `I2C1`** (`MPU-6050` + `SSD1306`). Пріоритет суворо вищий за **всіх своїх клієнтів** (`Sensor=4`, `Console=3`, `Display=1`) — аналог Priority Ceiling Protocol (ЛР5 §5.8), інверсія пріоритетів неможлива. |
| **`AO_Sensor`** | `ao_sensor.c` | **4** | 12 / 640 Б (`160 w`) | Періодичний `QTimeEvt` 10 мс (**FR-02**), запитує `MPU-6050` через `AO_Bus`, читає `ADC1`, публікує `SAMPLE_READY_SIG` із пул-резервом `margin=10`. |
| **`AO_Console`** | `ao_console.c` | **3** | 12 / 1280 Б (`320 w`) | **AO-власник `USART1 TX`** і парсер CLI (**FR-09**). Приймає `LINE_SIG` з ISR і `REPLY_SIG` від інших AO — `uartMutex` більше не потрібен. |
| **`AO_Logger`** | `ao_logger.c` | **2** | 12 (+ defer 8) / 832 Б (`208 w`) | **AO-власник `SPI1` / MicroSD** (**FR-07**). Пише по 1 блоку 512 Б за RTC-крок із паузою 40 мс (`LOG_POLL_SIG`), а вхідні `LOG_SIG` відкладає через `QActive_defer/recall`. |
| **`AO_Display`** | `ao_display.c` | **1** (найнижчий) | 32 / 640 Б (`160 w`) | Періодично (500 / 150 мс) оновлює `SSD1306` (**FR-08**) по 1 сторінці за запит `BUS_REQ_SIG` до `AO_Bus`. Черга на 32 події поглинає сплески `SAMPLE_READY_SIG` під час запису SD у S3. |

---

## 2. Таблиця заміни механізмів ЛР4 на механізми QP/C (ЛР5 §4.2 та §4.3)

| Що було в ЛР4 (FreeRTOS) | Що стало в ЛР5 (QP/C на FreeRTOS) | Де в проєкті |
|---|---|---|
| `vEventTask` (prio 5) + змінні `mode`/`seal` | `AO_Controller` (prio 6), ієрархічна МС `active → {unlocked, armed, alarm}` | `ao_controller.c` |
| `vSensorTask` (prio 4) + `vTaskDelayUntil(10 ms)` | `AO_Sensor` (prio 4) + періодична `QTimeEvt` (`SENSOR_TICK_SIG`, 10 мс) | `ao_sensor.c` |
| `vCmdTask` (prio 3) + `sbUartRx` + `uartMutex` | `AO_Console` (prio 3, власник UART TX) + `LINE_SIG` (ISR) + `REPLY_SIG` | `ao_console.c`, `bsp.c` |
| `vLoggerTask` (prio 2) + `qLog[16]` | `AO_Logger` (prio 2) + `LOG_SIG` + `QActive_defer/recall` (`defer_sto[8]`) + `LOG_POLL_SIG` | `ao_logger.c` |
| `vOledTask` (prio 1) + `vTaskDelay()` | `AO_Display` (prio 1) + `DISPLAY_TICK_SIG` + посторінкові `BUS_REQ_SIG` | `ao_display.c` |
| **`i2cMutex` (м’ютекс спільної шини)** | **`AO_Bus` (prio 5, AO-власник `I2C1`)** + `BUS_REQ_SIG`/`BUS_DONE_SIG` | `ao_bus.c` |
| `vTaskNotifyGiveFromISR(hEventTask)` | `Q_NEW_X_FROM_ISR` (`margin=4`, 100 мс антибрязкіт) + `QACTIVE_POST_X_FROM_ISR(AO_Controller, BUTTON_SIG)` | `bsp.c` |
| Глобальні `g_last_imu` / `g_last_light` | Публікація-підписка `QACTIVE_PUBLISH(SAMPLE_READY_SIG)` та `ALARM_SIG` | `ao_sensor.c`, `ao_controller.c`, `ao_display.c` |
| Динамічний `heap_4` (10 240 Б) | 100% статичні стеки, черги, 2 пули подій (`Pool 1: 32`, `Pool 2: 16`) | `main.c` |

---

## 3. Діаграма взаємодії активних об’єктів

```mermaid
flowchart LR
    Tick["SysTick ISR\n(vApplicationTickHook)"] -- "QTIMEEVT_TICK_FROM_ISR" --> Sensor["AO_Sensor (4)\nidle / waiting / fault"]
    EXTI["EXTI15_10 ISR (PB12)\n100ms debounce"] -- "BUTTON_SIG" --> Ctrl["AO_Controller (6)\nHSM: active -> unlocked/armed/alarm"]
    UART_ISR["USART1 RXNE ISR"] -- "LINE_SIG" --> Console["AO_Console (3)\nUART TX Owner"]

    Sensor -- "BUS_REQ / BUS_DONE" --> Bus["AO_Bus (5)\nI2C1 Owner\nserving / fault"]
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

## 4. Статична пам’ять QP/C (`firmware-lab5`, `02bc092`)

| Складова | Розрахунок | Обсяг (Б) |
|---|---|---:|
| Стеки 6 задач AO | `(200 + 160 + 200 + 320 + 208 + 160) × 4` | **4 992 Б** |
| Стек `IDLE` | `128 × 4` | **512 Б** |
| Черги 6 AO (`5×12 + 32` елементів `QEvtPtr`) | `92 × 4` | **368 Б** |
| Черга відкладених подій `Logger` (`defer_sto[8]`) | `8 × 4` | **32 Б** |
| Пул подій 1 (`SmallEvtUnion[32]`) | `32 × sizeof(SmallEvtUnion)` (~48 Б) | **~1 536 Б** |
| Пул подій 2 (`MediumEvtUnion[16]`) | `16 × sizeof(MediumEvtUnion)` (~72 Б) | **~1 152 Б** |
| Структури AO (`StaticTask_t` + `StaticQueue_t` + поля) | `6 × ~220 Б` | **~1 320 Б** |
| Таблиця підписників (`subscrSto[MAX_PUB_SIG]`) | `MAX_PUB_SIG × sizeof(QSubscrList)` | **~24 Б** |
| Стек переривань (MSP) + службовий heap | `_Min_Stack_Size = 1024`, `_Min_Heap_Size = 256` | **1 284 Б** |
| **Разом по прошивці (`firmware.elf`, `02bc092`)** | **FLASH = 48 316 Б (73.72%)** | **RAM = 15 616 Б (76.25%, статика 14 332 Б)** |
