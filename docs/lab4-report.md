<!-- ТИТУЛЬНИЙ АРКУШ: буде додано при експорті звіту в PDF -->

# Звіт з лабораторної роботи №4
## Реалізація вимог продукту на FreeRTOS: перехід від super loop до задач ОС і кількісне порівняння підходів

**Курс:** Системне програмування вбудованих систем  
**Форма виконання:** індивідуальна, Форма B — Wokwi Simulator (`STM32F103C8T6`, FreeRTOS-Kernel `V11.3.3`)  
**Репозиторій:** [https://github.com/synthetic-inside/sys_prog_SIA](https://github.com/synthetic-inside/sys_prog_SIA) (тег `lab4`; базова лінія ЛР3 — тег `lab3`)

---

## 1. Мета роботи

Перенести продукт *Incident Recorder (Cargo + Site)* на ядро **FreeRTOS-Kernel V11.3.3** із повторним використанням драйверів (`Devices/`), прикладної логіки (`App/`) та CLI-інтерфейсу з ЛР3, повторити всі сценарії базової лінії (`S1–S3`, `6.2.1–6.2.8`) тими самими інструментами вимірювання, дослідити нові ОС-специфічні проблеми та отримати кількісне порівняння **Super loop vs FreeRTOS**.

---

## 2. Схема задач і конфігурація ядра

Повний опис задач (`event`, `sensor`, `cmd`, `logger`, `oled`, `IDLE`), пріоритетів (deadline-monotonic), стеків, діаграма взаємодії (`vTaskNotifyGiveFromISR`, `xStreamBufferSendFromISR`, `qLog`, `i2cMutex`, `uartMutex`) та обґрунтування параметрів `FreeRTOSConfig.h` наведено у [`docs/rtos-design.md`](rtos-design.md) (коміти [`b1e1dce`](https://github.com/synthetic-inside/sys_prog_SIA/commit/b1e1dce), [`6915b94`](https://github.com/synthetic-inside/sys_prog_SIA/commit/6915b94), [`0df2ff2`](https://github.com/synthetic-inside/sys_prog_SIA/commit/0df2ff2)).

Ключові зміни конфігурації `FreeRTOSConfig.h` відносно типових значень:
- `configTOTAL_HEAP_SIZE = 10 240 Б` (`heap_4.c`): підібрано під 20 КБ SRAM `STM32F103C8` (залишає запас для `.data+.bss` і 1 КБ MSP).
- `configSUPPORT_STATIC_ALLOCATION = 1`: вмикає статичне виділення для `IDLE` та готує ядро до порту QP/C у ЛР5.
- `configCHECK_FOR_STACK_OVERFLOW = 2`, `configUSE_MALLOC_FAILED_HOOK = 1`, `configGENERATE_RUN_TIME_STATS = 1` (через `DWT->CYCCNT`), `configUSE_TICK_HOOK = 1`: повна діагностика стеків, heap і завантаження CPU.
- `HAL Timebase Source → TIM4` (`stm32f1xx_hal_timebase_tim.c`): виключає конфлікт за `SysTick_Handler` між HAL і FreeRTOS.
- `traceTASK_SWITCHED_IN()`: виводить 3-бітний код пріоритету активної задачі на `PROBE0..PROBE2` для спостереження витіснення у PulseView.

---

## 3. Порівняльна таблиця, перевірка гіпотез і ОС-сценарії

Повна порівняльна таблиця (ЛР3 vs ЛР4), перевірка всіх 6 гіпотез із реєстру обмежень ЛР3 та результати 6 ОС-специфічних сценаріїв (`PRIO_INV`, stack overflow, starvation, `QFULL`, heap exhaustion, `configTICK_RATE_HZ` 1000 vs 100 Гц) зібрані у [`docs/comparison.md`](comparison.md).

### Таблиця статусу функціональних вимог PRD поруч (ЛР3 vs ЛР4)

| FR | Вимога | Super loop (ЛР3) | FreeRTOS (ЛР4) |
|---|---|---|---|
| **FR-01** | Режими `CARGO`/`SITE` | Виконана | Виконана |
| **FR-02** | `MPU-6050` 10 мс, джитер ≤ 2 мс, missed = 0 | Не виконана в S3 | Виконана / частково обмежена `i2cMutex` (див. ЛР5 AO `Bus`) |
| **FR-03** | Детекція `SHOCK`/`TILT`/`VIBRATION` | Виконана | Виконана |
| **FR-04** | Реакція на `BTN_EVENT` ≤ 20 мс у S3 | **Недосяжна в S3** | **Виконана** (`vEventTask`, prio 5) |
| **FR-05** | Контроль `ADC1` 100 мс (`SITE`) | Виконана (з джитером) | Виконана |
| **FR-06** | Механічна пломба `SG90` PWM | Виконана | Виконана |
| **FR-07** | Журнал із CRC-32 на MicroSD | Виконана | Виконана (асинхронно через `qLog`) |
| **FR-08** | OLED `SSD1306` ≥ 2 Гц на спільній I²C1 | Виконана | Виконана (посторінково під `i2cMutex`) |
| **FR-09** | CLI ≤ 100 мс, 0 втрачених байт | З обмеженням у S3 | **Виконана** (`vCmdTask` + `sbUartRx`) |
| **FR-10** | `SELFTEST` та ізоляція відмов | З обмеженням | **Виконана** (timeout ізольований в одній задачі) |

### Хронологія виконання задач у сценарії S3 (витіснення)
> **[TODO після прогону Wokwi]:** зберегти `docs/captures/lr4_s3_preemption.vcd` із каналами `PROBE0..PROBE2` (3-бітний пріоритет задачі: `0=IDLE, 1=oled, 2=logger, 3=cmd, 4=sensor, 5=event`) + `PROBE3` (тік 1 кГц) і вставити анотований скріншот PulseView, на якому видно миттєве витіснення `oled (1)` / `logger (2)` задачею `event (5)` та `sensor (4)`.

---

## 4. Журнал проблем (включно з ОС-специфічними)

### Проблема 1 (ОС-специфічна): Конфлікт за вектор `SysTick_Handler` між STM32 HAL та FreeRTOS
- **Симптом:** При лінкуванні `stm32f1xx_it.c` разом із `FreeRTOS/portable/GCC/ARM_CM3/port.c` виникає помилка `multiple definition of SysTick_Handler` (або зупинка `HAL_GetTick()` при підміні).
- **Причина (root cause):** І STM32 HAL, і порт FreeRTOS Cortex-M3 за замовчуванням претендують на апаратний таймер `SysTick`.
- **Виправлення:** Перенесено часову базу HAL на апаратний таймер `TIM4` (`firmware/Core/Src/stm32f1xx_hal_timebase_tim.c`, 1 кГц), а `SVC_Handler`, `PendSV_Handler` і `SysTick_Handler` передано FreeRTOS через макроси у `FreeRTOSConfig.h`. Коміт: [`6915b94`](https://github.com/synthetic-inside/sys_prog_SIA/commit/6915b94).

### Проблема 2 (ОС-специфічна): Вимога `NVIC_PRIORITYGROUP_4` та `configASSERT` при викликах `FromISR`
- **Симптом:** Якщо пріоритет `EXTI15_10_IRQn` або `USART1_IRQn` менший за `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY` (або не задано `NVIC_PRIORITYGROUP_4`), `port.c` зупиняє прошивку на `configASSERT(pxCurrentTCB)` / `vPortValidateInterruptPriority()`.
- **Причина (root cause):** FreeRTOS на Cortex-M3 маскує переривання через регістр `BASEPRI` на рівні `configMAX_SYSCALL_INTERRUPT_PRIORITY` і вимагає відсутності субпріоритетів.
- **Виправлення:** У `HAL_MspInit()` додано `HAL_NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4)`, а для `EXTI15_10_IRQn` та `USART1_IRQn` явно встановлено пріоритет `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY (5)`. Коміт: [`6915b94`](https://github.com/synthetic-inside/sys_prog_SIA/commit/6915b94).

### Проблема 3 (ОС-специфічна): Конкуренція за `I2C1` і потенційна інверсія пріоритетів між `vSensorTask` (4) і `vOledTask` (1)
- **Симптом:** Якщо `vOledTask` утримує `i2cMutex` на весь екран (3 сторінки ≈ 38 мс), то високопріоритетна `vSensorTask` (період 10 мс) блокується і пропускає дедлайн FR-02; при використанні двійкового семафора без PI задача середнього пріоритету `vCmdTask (3)` може додатково витісняти `vOledTask`.
- **Причина (root cause):** Довга критична секція на спільному ресурсі та блокуюча синхронізація м’ютексом.
- **Виправлення:** Гранулярність блокування зменшено до 1 сторінки OLED, додано захист м’ютексом із priority inheritance (`i2cMutex`) та окремий перемикач `OS_TEST PRIO_INV` для кількісного вимірювання інверсії; повне усунення м’ютекса перенесено в ЛР5 (AO-власник `Bus`). Коміт: [`6915b94`](https://github.com/synthetic-inside/sys_prog_SIA/commit/6915b94).

### Проблема 4: Дефіцит SRAM (20 КБ) на `STM32F103C8` при поєднанні MSP і 5 стеків задач
- **Симптом:** При `_Min_Stack_Size = 2 КБ` і надмірному `configTOTAL_HEAP_SIZE = 16 КБ` лінкер переповнює 20 КБ SRAM.
- **Причина (root cause):** Після `vTaskStartScheduler()` задачі використовують власні стеки з FreeRTOS heap, а MSP потрібен лише для ініціалізації та переривань.
- **Виправлення:** Зменшено `_Min_Stack_Size` до `0x400` (1 КБ для MSP), задано `configTOTAL_HEAP_SIZE = 10 КБ` і індивідуальні розміри стеків задач (224–384 слів) із контролем запасу через `STACK` (`uxTaskGetSystemState`). Коміт: [`6915b94`](https://github.com/synthetic-inside/sys_prog_SIA/commit/6915b94).

### Проблема 5: Обов’язковий колбек `vApplicationGetIdleTaskMemory()` при `configSUPPORT_STATIC_ALLOCATION = 1`
- **Симптом:** Увімкнення статичного виділення (потрібного для ЛР5) призводить до помилки лінкування `undefined reference to vApplicationGetIdleTaskMemory`.
- **Причина (root cause):** Ядро FreeRTOS делегує виділення статичного TCB і стека задачі `IDLE` застосунку.
- **Виправлення:** Реалізовано `vApplicationGetIdleTaskMemory()` у `firmware/Core/Src/main.c`. Коміт: [`6915b94`](https://github.com/synthetic-inside/sys_prog_SIA/commit/6915b94).

---

## 5. Висновок

Для *Incident Recorder (Cargo + Site)* **FreeRTOS перевершує super loop** за критичними вимогами реального часу (**FR-04** реакція на кнопку, **FR-02** періодичність IMU, **FR-09** CLI без втрат, **FR-10** ізоляція відмов) ціною **+11 584 Б Flash** (`32 008 → 43 592 Б`, 66.52% від 64 КБ), **+10 072 Б RAM** (`5 256 → 15 328 Б`, 74.84% від 20 КБ, включно з 10 КБ `heap_4`) і ~1–2% накладних витрат ядра.  
*Коли вибір змінився б на користь super loop:* якби у пристрої не було повільного OLED/SD на одному МК із жорсткою 10 мс періодикою, або якби обсяг SRAM був ≤ 8 КБ (наприклад, `STM32L031K6`).  
Наступний крок (ЛР5) — прибрати м’ютекси (`i2cMutex`, `uartMutex`), семафори й прямі черги з прикладного коду, перейшовши на модель активних об’єктів **QP/C поверх цього ж ядра FreeRTOS**.

---

## 6. Відеозвіт (сценарій 2–3 хв)

**Посилання на Google Drive:** `[TODO: вставити посилання на відео ЛР4]`

1. *(0:00–0:30)* Представлення, порівняння запуску `lab3` (super loop) і `lab4` (FreeRTOS) у сценарії `SCENARIO S3` з натисканням `btn1`.
2. *(0:30–1:30)* Виконання команд `STATS`, `TASKS`, `STACK`, `OSHEAP`, `OS_TEST PRIO_INV` та `OS_TEST QFULL` у Serial Monitor.
3. *(1:30–2:30)* Відкриття `wokwi.vcd` у PulseView: демонстрація витіснення задач за 3-бітним кодом пріоритету на `PROBE0..PROBE2`.
