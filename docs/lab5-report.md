<!-- ТИТУЛЬНИЙ АРКУШ: буде додано при експорті звіту в PDF -->

# Звіт з лабораторної роботи №5
## Реалізація вимог продукту на QP/C поверх FreeRTOS: активні об’єкти, керування ресурсами через події і порівняння трьох підходів

**Курс:** Системне програмування вбудованих систем  
**Форма виконання:** індивідуальна, Форма B — Wokwi Simulator (`STM32F103C8T6`, FreeRTOS `V11.3.3` + QP/C `v8.1.6`)  
**Репозиторій:** [https://github.com/synthetic-inside/sys_prog_SIA](https://github.com/synthetic-inside/sys_prog_SIA) (тег `lab5`; базові версії — `lab3`, `lab4`)

---

## 1. Мета роботи

Перебудувати *Incident Recorder (Cargo + Site)* за моделлю **активних об’єктів (AO)** фреймворку **QP/C v8.1.6** поверх незмінного ядра **FreeRTOS V11.3.3** (порт `ports/freertos`, без вбудованих ядер QV/QK/QXK), повністю прибрати м’ютекси, семафори й блокувальні виклики з прикладного коду, передати кожен спільний ресурс AO-власнику, побудувати формальні діаграми станів і послідовності та провести фінальне кількісне порівняння трьох підходів (**Super loop vs FreeRTOS vs QP/C на FreeRTOS**).

---

## 2. Схема активних об’єктів, заміна механізмів і AO-власники ресурсів

Повний опис 6 активних об’єктів (`AO_Bus (6)`, `AO_Sensor (5)`, `AO_Controller (4)`, `AO_Console (3)`, `AO_Logger (2)`, `AO_Display (1)`), таблицю заміни механізмів ЛР4, діаграму взаємодії та розклад статичної пам’яті наведено у [`docs/qp-design.md`](qp-design.md) (коміти [`95b906b`](https://github.com/synthetic-inside/sys_prog_SIA/commit/95b906b), [`e12f182`](https://github.com/synthetic-inside/sys_prog_SIA/commit/e12f182), [`3459479`](https://github.com/synthetic-inside/sys_prog_SIA/commit/3459479)).

### AO-власники спільних ресурсів
1. **`AO_Bus` (пріоритет 6, `ao_bus.c`) — власник `I2C1` (`MPU-6050` + `SSD1306`):**
   - *Клієнти:* `AO_Sensor (5)` та `AO_Display (1)`.
   - *Протокол:* клієнт надсилає `BusReqEvt(BUS_REQ_SIG)` із полем `replyTo` і видом операції (`BUS_OP_MPU_READ` / `BUS_OP_OLED_PAGE`), отримує `BusDoneEvt(BUS_DONE_SIG)`.
   - *Пріоритет:* `6 > 5 > 1` — вищий за всіх клієнтів (аналог Priority Ceiling Protocol, інверсія пріоритетів неможлива).
   - *Обробка збоїв:* після 3 збоїв поспіль переходить у `Bus_fault`, запускає `QTimeEvt` `BUS_RECOVER_SIG` (10 мс) і миттєво відповідає клієнтам `BUS_ERR_IO`, щоб ніхто не зависав.
2. **`AO_Console` (пріоритет 3, `ao_console.c`) — власник `USART1 TX`:**
   - Усі інші AO не викликають `printf()` напряму, а надсилають `TextEvt(REPLY_SIG)` через `Console_post_reply()`.
3. **`AO_Logger` (пріоритет 2, `ao_logger.c`) — власник `SPI1` / `MicroSD`:**
   - Пише по 1 блоку 512 Б за RTC-крок із `LOG_POLL_SIG` (`QTimeEvt`, 2 мс), а вхідні `LOG_SIG` під час запису відкладає через `QActive_defer()` та повертає в `Logger_idle:entry` через `QActive_recall()`.

### Результат перевірки дотримання принципів QP/C (ЛР5 §4.4)
```text
$ python3 tools/check_deps.py
DEPENDENCY & QP/C PRINCIPLE CHECK PASSED: 0 forbidden HAL/FreeRTOS/blocking calls in Devices/ and App/.

$ grep -rnE 'xSemaphore|xQueue|vTaskDelay|TaskNotify|EventGroup|xTimer' \
    firmware/App --include='*.c' --exclude=bsp.c --exclude=main.c
(порожньо — 0 збігів)

$ grep -rn 'HAL_Delay' firmware/App
(порожньо — 0 збігів)
```
Винятків немає; кількість м’ютексів і семафорів у прикладному коді = **0**.

---

## 3. Діаграми станів і діаграма послідовності

- **Усі 6 машин станів** (включно з ієрархічною машиною `AO_Controller` із суперстаном `Controller_active` і підстанами `unlocked / armed / alarm` та 5 машин із ≥ 2 станами): [`docs/statecharts/all_statecharts.puml`](statecharts/all_statecharts.puml). Усі імена станів і сигналів 1-в-1 збігаються з кодом (`ao_*.c`, `app_ao.h`).
- **Діаграма послідовності для фрагмента S3** (витіснення `AO_Display (1)` задачами `AO_Sensor (5)`, `AO_Bus (6)` та `AO_Controller (4)` при приході `SENSOR_TICK_SIG` і `BUTTON_SIG`): [`docs/statecharts/s3_sequence.puml`](statecharts/s3_sequence.puml).
> **[TODO після прогону Wokwi]:** експортувати `.puml` у PNG/SVG і додати підтверджуючий скріншот `docs/captures/lr5_s3_chronology.vcd` у PulseView (`PROBE0..PROBE2` = пріоритет `0..6`).

---

## 4. Фінальне порівняння трьох підходів, метрики і сценарії §9.2–§9.3

Повна фінальна таблиця трьох підходів (`Super loop` vs `FreeRTOS` vs `QP/C на FreeRTOS`), якісне порівняння та перевірка висновків ЛР4 винесені в [`docs/comparison.md`](comparison.md).

### Таблиця статусу FR для трьох підходів поруч

| FR | Super loop (ЛР3) | FreeRTOS (ЛР4) | QP/C на FreeRTOS (ЛР5) |
|---|---|---|---|
| **FR-01** (`CARGO`/`SITE`) | Виконана | Виконана | Виконана (`Controller_active`) |
| **FR-02** (`MPU-6050` 10 мс) | Не виконана в S3 | З обмеженням (`i2cMutex`) | **Виконана** (`AO_Sensor` + `AO_Bus`) |
| **FR-03** (`SHOCK`/`TILT`/`VIB`) | Виконана | Виконана | Виконана (`Controller_armed`) |
| **FR-04** (`BTN_EVENT` ≤ 20 мс) | Недосяжна в S3 | Виконана | **Виконана** (`BUTTON_SIG` → `Controller`) |
| **FR-05** (`ADC1` 100 мс) | Виконана (з джитером) | Виконана | Виконана |
| **FR-06** (Пломба `SG90`) | Виконана | Виконана | Виконана (`entry`-дії станів `Controller`) |
| **FR-07** (Журнал MicroSD CRC-32) | Виконана | Виконана | Виконана (`AO_Logger` + `deferQ`) |
| **FR-08** (OLED `SSD1306` ≥ 2 Гц) | Виконана (блокує цикл) | Виконана | Виконана (`AO_Display` по 1 стор./крок) |
| **FR-09** (CLI ≤ 100 мс, 0 втрат) | З обмеженням | Виконана | **Виконана** (`AO_Console` + `LINE_SIG`) |
| **FR-10** (`SELFTEST` + відмови) | З обмеженням | Виконана | **Виконана** (`Sensor_fault` + `Bus_fault`) |

### Результати сценаріїв §9.3, специфічних для QP/C
1. **М’ютекс проти AO-власника (`i2cMutex` ЛР4 vs `AO_Bus` ЛР5):** порівнюється `st_i2c_wait` (ЛР4) і `st_bus_wait` (ЛР5) у S3 та в умовах інверсії пріоритетів (`[TBD після прогону Wokwi]`).
2. **Блокувальний виклик в обробнику (`vTaskDelay` у `AO_Logger` / `AO_Bus`):** демонструє деградацію черги AO і ріст `bus_wait` при порушенні правила RTC (`[TBD]`).
3. **Довгий RTC-крок:** об’єднання 4 блоків запису в один RTC-крок затримує реакцію `AO_Logger` на наступну подію до кінця кроку (`[TBD]`).
4. **Переповнення черги:** `QACTIVE_POST_FROM_ISR` при переповненні викликає `Q_onError("qf_port", 630)`; для потокових `LINE_SIG` та `LOG_SIG` обрано `QACTIVE_POST_X_*` із запасом `margin=1` і лічильником `LOST` (команда `QSTAT`), а для команд керування — `QACTIVE_POST` (гарантія доставки).
5. **Вичерпання пулу:** зменшення `l_sml_pool` до 1 блоку викликає `Q_onError("qf_dyn", 630)` на `Q_NEW`, тоді як `Q_NEW_X_FROM_ISR` безпечно повертає `NULL` і інкрементує `s_lost_lines`.
6. **Неочікувана подія:** запізніле `SENSOR_TICK_SIG` у `Sensor_waiting`/`Sensor_fault` або `DISPLAY_TICK_SIG` у `Display_updating` явно ігнорується поточним станом без пошкодження автомата.
7. **Відмова сенсора та збій шини:** після 3 помилок `Sensor` переходить у `Sensor_fault` (відновлення за `RETRY_SIG` 100 мс), а `Bus` у `Bus_fault` (відновлення за 10 мс) із миттєвою відповіддю `BUS_ERR_IO` клієнтам (`FAULT I2C`).

---

## 5. Журнал проблем (включно зі специфічними для QP/C)

### Проблема 1 (QP/C-специфічна): Відмінність сигнатури `Q_NEW_X_FROM_ISR` від `Q_NEW_X` у QP/C 8.1.6
- **Симптом:** Виклик `ce = Q_NEW_X_FROM_ISR(CmdEvt, 1U, BUTTON_SIG)` не компілюється, оскільки макрос у `ports/freertos/qp_port.h` вимагає 4 аргументи.
- **Причина (root cause):** У QP/C 8.1.6 `Q_NEW_X(evtT_, margin_, sig_)` повертає вказівник, а `Q_NEW_X_FROM_ISR(e_, evtT_, margin_, sig_)` приймає вихідний вказівник першим аргументом.
- **Виправлення:** Переписано виклики у `HAL_GPIO_EXTI_Callback` та `app_uart_rx_isr` у `firmware/App/qp/bsp.c` на 4-аргументну форму `Q_NEW_X_FROM_ISR(ce, CmdEvt, 1U, BUTTON_SIG)`. Коміт: [`e12f182`](https://github.com/synthetic-inside/sys_prog_SIA/commit/e12f182).

### Проблема 2 (QP/C-специфічна): Помилка порядку реєстрації пулів подій (`qf_dyn, 110`)
- **Симптом:** Якщо `Pool 1` має розмір більший або рівний `Pool 2`, `QF_poolInit()` завершується аварійно у `Q_onError("qf_dyn", 110)`.
- **Причина (root cause):** QP/C вибирає перший пул, у який поміщається подія, тому пули мусять реєструватися строго за зростанням розміру блоку.
- **Виправлення:** Події згруповано в `SmallEvtUnion` і `MediumEvtUnion` та додано перевірку на етапі компіляції `_Static_assert(sizeof(SmallEvtUnion) < sizeof(MediumEvtUnion), ...)` у `main.c`. Коміт: [`e12f182`](https://github.com/synthetic-inside/sys_prog_SIA/commit/e12f182).

### Проблема 3 (QP/C-специфічна): Виключення `qf_actq.c` та вимірювання заповненості черг у порті FreeRTOS
- **Симптом:** Додавання `src/qf/qf_actq.c` викликає конфлікт символів із `ports/freertos/qf_port.c`, а `QActive_getQueueMin()` у цьому порті завжди повертає `0`.
- **Причина (root cause):** У порті до FreeRTOS черги AO реалізовані через `QueueHandle_t` FreeRTOS замість власної черги QF.
- **Виправлення:** Виключено `qf_actq.c` із `firmware/Makefile` та додано `traceQUEUE_RECEIVE` у `FreeRTOSConfig.h` із реєстрацією AO у `bsp.c` для команди `QSTAT` (ЛР5 §8.4). Коміт: [`e12f182`](https://github.com/synthetic-inside/sys_prog_SIA/commit/e12f182).

### Проблема 4: Коментар у стилі C у `firmware/Makefile`
- **Симптом:** Використання `/* ... */` замість `#` у `Makefile` призводить до синтаксичної помилки GNU Make.
- **Причина (root cause):** GNU Make розпізнає лише `#` як початок коментаря.
- **Виправлення:** Замінено коментар на `# Note: ...` у `firmware/Makefile`. Коміт: [`e12f182`](https://github.com/synthetic-inside/sys_prog_SIA/commit/e12f182).

### Проблема 5: Конфлікт прямих викликів `printf()` з кількох AO
- **Симптом:** При прямому виклику `printf()` з `AO_Controller`, `AO_Logger` та `AO_Console` рядки в UART змішуються, або доводиться повертати `uartMutex` (що порушує п. 4.1).
- **Причина (root cause):** `USART1 TX` — спільний ресурс.
- **Виправлення:** Передано `USART1 TX` у виключне володіння `AO_Console` через подію `REPLY_SIG` (`Console_post_reply()`), повністю прибравши `uartMutex`. Коміт: [`e12f182`](https://github.com/synthetic-inside/sys_prog_SIA/commit/e12f182).

---

## 6. Фінальний висновок: який підхід обрати для продукту?

Спираючись на три реалізації *Incident Recorder (Cargo + Site)*:
1. **Для серійного розвитку цього продукту найкращий вибір — QP/C поверх FreeRTOS (ЛР5):** при збереженні жорстких часових характеристик FreeRTOS (`FR-02`, `FR-04`, `FR-09`) він **повністю усуває м’ютекси (`2 → 0`) і спільні змінні (`7 → 0`)**, гарантує відсутність інверсії пріоритетів через `AO_Bus`, додає лише **+3 680 Б Flash** (+8.4% до ЛР4: `43 592 → 47 272 Б`, 72.13% від 64 КБ), але при цьому **зменшує використання RAM на −1 392 Б (−9.1%)** (`15 328 → 13 936 Б`, 68.05% від 20 КБ) завдяки 100% статичному виділенню AO та пулів подій, і дає формальну ієрархічну машину станів `Controller`, яка виключає неузгоджені режими пломби.
2. **Коли варто обрати чистий FreeRTOS (ЛР4):** якщо команда не знайома з моделлю активних об’єктів, ліцензія **GPLv3** QP/C неприйнятна для закритого комерційного продукту без купівлі комерційної ліцензії, а кількість спільних ресурсів і станів невелика.
3. **Коли варто обрати Super loop (ЛР3):** для надпростих однофункціональних сенсорних вузлів із жорстким обмеженням пам’яті (≤ 16 КБ Flash / ≤ 4 КБ RAM), де відсутні одночасні довгі блокувальні операції та жорсткі дедлайни.

---

## 7. Відеозвіт (сценарій 3–4 хв)

**Посилання на Google Drive:** `[TODO: вставити посилання на відео ЛР5]`

1. *(0:00–0:30)* Представлення (ім’я, курс, група), запуск `BOOT arch=qpc_freertos lab=LR5`, показ порожнього виводу перевірки §4.4 (`python tools/check_deps.py`).
2. *(0:30–1:45)* Послідовне порівняння `lab3`, `lab4`, `lab5` у `SCENARIO S3` із натисканням `btn1` та порівняння `i2c_wait` (ЛР4) vs `bus_wait` (ЛР5).
3. *(1:45–2:45)* Виконання команд `STATS`, `TASKS`, `STACK`, `QSTAT` (видно `QUEUE max_used`, `DEFER min_free`, `POOL min_free`, `LOST=0`) та `FAULT I2C` (перехід `AO_Bus` і відновлення без зависання).
4. *(2:45–3:30)* Показ `wokwi.vcd` у PulseView: хронологія витіснення AO (`PROBE0..PROBE2` = пріоритети 1..6) із зіставленням із `docs/statecharts/s3_sequence.puml`.
