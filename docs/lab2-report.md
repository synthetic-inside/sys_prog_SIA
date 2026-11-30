<!-- ТИТУЛЬНИЙ АРКУШ: буде додано при експорті звіту в PDF -->

# Звіт з лабораторної роботи №2
## Інтеграція сенсорної підсистеми: схема підключення, верифікація інтерфейсів логічним аналізатором, архітектура програмного проєкту

**Курс:** Системне програмування вбудованих систем  
**Форма виконання:** індивідуальна, Форма B — Wokwi Simulator (`STM32F103C8T6`, STM32 HAL)  
**Репозиторій:** [https://github.com/synthetic-inside/sys_prog_SIA](https://github.com/synthetic-inside/sys_prog_SIA) (тег `lab2`)

---

## 1. Мета роботи

У ЛР1 було налаштовано тулчейн та затверджено PRD. Мета ЛР2 — довести апаратну й програмну сумісність усіх 5 пристроїв продукту (*Incident Recorder: Cargo + Site*) в одній прошивці одночасно, верифікувати реальні сигнали всіх шин логічним аналізатором у PulseView, перейти до строго шаруватої архітектури з автоматичним контролем залежностей та покрити драйвери й бізнес-логіку хостовими unit-тестами.

---

## 2. Аргументація архітектурних рішень та схеми підключення

Повна специфікація пінів, розрахунки тактування, перевірка 6 типів конфліктів, бюджет живлення та відхилені варіанти наведені у [`docs/pinout.md`](pinout.md) (коміт [`faf00ef`](https://github.com/synthetic-inside/sys_prog_SIA/commit/faf00ef)).

Ключові інженерні обґрунтування:
- **Спільна шина `I2C1` (`PB6/PB7`, 100 кГц) для `MPU-6050` (`0x68`) і `SSD1306` (`0x3C`):** обидва піни 5V-tolerant (`DS5319` Table 5 p. 32), підтримують Open-Drain; адреси не перетинаються (`AD0=GND → 0x68`), а спільна шина свідомо формує реалістичний сценарій конкуренції за ресурс для ЛР4–ЛР5.
- **Програмний `CS#` (`PA4`) для MicroSD на `SPI1` (`PA5..PA7`, Mode 0):** апаратний `NSS` у STM32F1 при виході з `HAL_SPI_Transmit` перериває транзакцію, тоді як протокол SD вимагає утримувати `CS#=LOW` протягом усієї 512-байтної передачі + перевірки токена + очікування готовності (`SD Spec v8.00`, §7.2.4).
- **Дві частоти `SPI1` (`281.25 кГц` → `2.25 МГц`):** ініціалізація SD-карти потребує `f_SCK ≤ 400 кГц` (`72 МГц / 256 = 281.25 кГц`), після чого драйвер перемикає дільник на `/32` (`2.25 МГц`).
- **Окреме живлення `5V` для сервопривода `SG90`:** піковий пусковий струм `500–650 мА` перевищує ліміт бортового LDO `3V3` (`300 мА`), тому живлення винесено на окрему лінію `5V` зі спільною `GND`.
- **Відсутність конфліктів DMA1 (`RM0008` Table 78):** `ADC1` (Ch1), `SPI1_RX/TX` (Ch2/3), `USART1_TX/RX` (Ch4/5), `I2C1_TX/RX` (Ch6/7).

### Інструкція з підключення стенда
1. Відкрийте проєкт у VS Code з плагіном **Wokwi for VS Code** — файл [`diagram.json`](../diagram.json) містить повну монтажну схему, яка 1-в-1 відповідає таблиці в [`docs/pinout.md`](pinout.md).
2. Виконайте `make build` для отримання `firmware/build/firmware.elf`.
3. Натисніть `F1 → Wokwi: Start Simulator`: автоматично запуститься `SELFTEST` усіх 5 пристроїв із виводом у Serial Monitor (`115200 8N1`).
4. Для запису окремих транзакцій введіть у Serial Monitor: `PROBE I2C`, `PROBE SPI`, `PROBE PWM`, `PROBE ADC`, `PROBE ANOMALY`, потім зупиніть симуляцію — Wokwi збереже `docs/captures/wokwi.vcd`.

---

## 3. Аналіз записів логічного аналізатора

Повний розбір протоколів, ручне бітове декодування `MPU-6050 WHO_AM_I` та команди для `sigrok-cli` винесено у [`docs/captures/analysis.md`](captures/analysis.md).

| Інтерфейс | Файл запису | Розрахунковий параметр | Виміряний параметр (PulseView) | Збіг із datasheet |
|---|---|---|---|---|
| `I2C1` (`MPU-6050` + `SSD1306`) | `docs/captures/lr2_i2c_probe.vcd` | `f_SCL = 100.0 кГц`, `WHO_AM_I = 0x68` | `[TBD після прогону Wokwi]` | `[TBD]` |
| `I2C1` аномалія (NACK `0x55`) | `docs/captures/lr2_i2c_anomaly_nack.vcd` | 9-й такт `SDA=1 (NACK)`, `BUS_ERR_NACK` | `[TBD]` | `[TBD]` |
| `SPI1` (`MicroSD`) | `docs/captures/lr2_spi_probe.vcd` | `281.25 кГц` init / `2.25 МГц` run, `CMD0/8/55/41/58/24/17` | `[TBD]` | `[TBD]` |
| `UART` (`USART1`) | `docs/captures/lr2_uart.vcd` | `115200 бод`, `8N1` (`8.68 мкс/біт`) | `[TBD]` | `[TBD]` |
| `PWM` (`TIM2_CH2`) | `docs/captures/lr2_pwm_probe.vcd` | `T = 20.00 мс`, `1.0 / 1.5 / 2.0 мс` | `[TBD]` | `[TBD]` |
| `ADC1` (`PROBE0` на `PB14`) | `docs/captures/lr2_adc_probe.vcd` | `T_conv = 5.67 мкс` (+ HAL overhead) | `[TBD]` | `[TBD]` |

> **[TODO після локального запуску Wokwi + PulseView]:** додати скріншоти у `docs/lab_2/img/` (`i2c_manual_decode.png`, `i2c_nack.png`, `spi_sd.png`, `pwm_servo.png`, `uart_selftest.png`) та заповнити колонку виміряних параметрів за допомогою `python tools/decode_vcd.py`.

---

## 4. Опис структури проєкту

Детальний опис шарів, правил `#include`, Component Diagram та таблиці зафіксованих версій бібліотек наведено у [`docs/architecture.md`](architecture.md) (коміти [`eec4729`](https://github.com/synthetic-inside/sys_prog_SIA/commit/eec4729), [`faf00ef`](https://github.com/synthetic-inside/sys_prog_SIA/commit/faf00ef)).
- Збірка власного коду (`Core/`, `Platform/`, `Devices/`, `App/`) виконується з прапорцями `-Wall -Wextra -Werror -Wshadow -fstack-usage -Wstack-usage=512`.
- Правило ізоляції перевіряється автоматично скриптом `python3 tools/check_deps.py` (`DEPENDENCY CHECK PASSED`).

---

## 5. Результати хостового тестування

Набір тестів на фреймворку **Unity v2.6.1** (`tests/unity`, коміт [`b95594a`](https://github.com/synthetic-inside/sys_prog_SIA/commit/b95594a)) і test doubles (`tests/fakes/fake_bus.c`, коміт [`42185c9`](https://github.com/synthetic-inside/sys_prog_SIA/commit/42185c9)) запускається командою `make test` / `make coverage` та у GitHub Actions CI.

| Тест (`tests/test_all.c`) | Що перевіряє | Тип test double |
|---|---|---|
| `test_mpu6050_init_and_conversion_resting_1g` | Ініціалізація, формула температури з datasheet (`raw/340+36.53`), перетворення в `mg`/`mdps`, `\|a\|=1000 mg` | Fake I²C register map |
| `test_mpu6050_wrong_id_and_bus_errors` | Невірний `WHO_AM_I` (`0x71`), `BUS_ERR_NACK`, `BUS_ERR_TIMEOUT` | Stub error injection |
| `test_sd_spi_init_command_sequence_and_rw` | Строга послідовність `CMD0→CMD8→CMD55→ACMD41→CMD58`, перемикання на fast clock, побайтовий збіг `CMD24`/`CMD17` | Mock + stateful SD fake |
| `test_sd_spi_write_rejected_and_timeout` | Відхилення запису (`data_resp != 0x05`), timeout читання | Stub error injection |
| `test_ssd1306_init_and_page_write` | ACK/NACK на `0x3C`, init-послідовність, контрольний байт `0x40` і довжина 129 Б | Mock/Spy I²C |
| `test_servo_and_light_conversion` | Клемпінг кута (`0°/90°/220°→1000/1500/2000 мкс`), `4095 → 3300 мВ / 100%` | Spy PWM + Stub ADC |
| `test_crc32_standard_vector` | Стандартний вектор IEEE 802.3 `"123456789" → 0xCBF43926` | Pure unit test |
| `test_incident_logic_cargo_site_and_crc_tamper` | Пароль `SEAL`, детекція `SHOCK` і `LIGHT_BREACH`, виявлення пошкодження 1 біта через CRC-32 | Pure unit test |
| `test_selftest_all_pass_and_nack_anomaly` | Повний `self_test_run()` усіх 5 пристроїв + навмисний `NACK` на `0x55` | Integrated fakes |
| `test_journal_append_read_and_integrity_scan` | Запис/читання 512 Б секторів журналу та виявлення пошкодження CRC-32 | Stateful SD fake |

- **Результат прогону Unity у GitHub Actions CI (`make -C tests coverage`):** **`10 Tests 0 Failures 0 Ignored — OK`** (компіляція з `-std=c11 -Wall -Wextra -Werror`).
- **Споживання пам’яті прошивки ЛР2 (`tag lab2`, `--print-memory-usage`):** Flash = **26 860 Б / 64 КБ (40.99%)**, RAM = **4 736 Б / 20 КБ (23.12%)** (`text=26740`, `data=120`, `bss=4624`).
- **Цільовий поріг покриття (`gcov`):** ≥ 80% рядків для `Devices/` і `App/` (обґрунтування: апаратний код у `Core/` і `Platform/Src/` свідомо винесений за межі хостових тестів і перевіряється на Wokwi/PulseView).
- **Фактичне покриття (`gcov -b`):** `[TBD — оновити після наступного push із виправленим шляхом .gcno у tests/Makefile]`.

---

## 6. Журнал проблем

### Проблема 1: Великий розмір кадру стека у `self_test_run()` через два локальні буфери SD
- **Симптом:** Два локальні масиви `uint8_t wr[512]` і `rd[512]` створюють кадр стека > 1024 Б, що порушує ліміт `-Wstack-usage=512`.
- **Причина (root cause):** Блок MicroSD має фіксований розмір 512 Б; розміщення двох буферів на стеку з’їдає більше половини 2 КБ стека `STM32F103C8`.
- **Виправлення:** Перенесено тестові буфери у `static` змінні всередині `self_test_run()` (`firmware/App/Src/self_test.c`), зменшивши кадр стека до < 96 Б. Коміт: [`eec4729`](https://github.com/synthetic-inside/sys_prog_SIA/commit/eec4729).

### Проблема 2: Обмежений обсяг RAM (20 КБ) для графічного буфера SSD1306
- **Симптом:** Повний кадровий буфер `128×64 / 8 = 1024 Б` плюс буфери SD і майбутні стеки задач FreeRTOS/QP значно скорочують вільну RAM.
- **Причина (root cause):** У `STM32F103C8` всього 20 КБ SRAM, тому зберігання повного зображення в ОЗП недоцільне для текстового статусного екрана.
- **Виправлення:** Реалізовано посторінковий рендеринг (`ssd1306_draw_text_page()`) із локальним буфером 129 Б на одну сторінку та компактним 5×7 шрифтом у Flash. Коміт: [`eec4729`](https://github.com/synthetic-inside/sys_prog_SIA/commit/eec4729).

### Проблема 3: Прийом байтів SPI у режимі SD вимагає передачі `0xFF` по MOSI
- **Симптом:** Стандартний `HAL_SPI_Receive()` може виставляти `0x00` на MOSI під час читання відповіді R1/даних SD-карти.
- **Причина (root cause):** За специфікацією SD SPI (`§7.2`), лінія `DI/MOSI` має утримуватися у `HIGH (0xFF)` під час очікування відповіді карти.
- **Виправлення:** У `spi1_tx_rx()` (`firmware/Platform/Src/platform_board.c`) при `tx == NULL && rx != NULL` явно передається `0xFF` через `HAL_SPI_TransmitReceive()`. Коміт: [`eec4729`](https://github.com/synthetic-inside/sys_prog_SIA/commit/eec4729).

### Проблема 4: Контроль заборони `#include "stm32f1xx_hal.h"` у драйверах і бізнес-логіці
- **Симптом:** Без формальної перевірки у `Devices/` або `App/` легко випадково затягнути `HAL_Delay()` чи `main.h`, що ламає хостову збірку тестів.
- **Причина (root cause):** Перевірка «на честь» не гарантує збереження чистоти меж шарів при розвитку проєкту в ЛР3–ЛР5.
- **Виправлення:** Написано `tools/check_deps.py`, який блокує збірку та CI при появі заборонених інклюдів у `Devices/` або `App/`. Коміт: [`42185c9`](https://github.com/synthetic-inside/sys_prog_SIA/commit/42185c9).

### Проблема 5: Верифікація моменту вимірювання АЦП без цифрової шини
- **Симптом:** Аналоговий канал `ADC1_IN0` (`PA0`) не генерує цифрових пакетів, які можна декодувати логічним аналізатором.
- **Причина (root cause):** Логічний аналізатор фіксує лише дискретні рівні `0`/`1`.
- **Виправлення:** Обгорнуто `HAL_ADC_Start..Stop` у `adc1_read_raw()` перемиканням службового піна `PROBE0` (`PB14`), що дозволяє вимірювати точний час і період вибірок АЦП у PulseView. Коміт: [`eec4729`](https://github.com/synthetic-inside/sys_prog_SIA/commit/eec4729).

### Проблема 6 (виявлена за записом VCD логічного аналізатора): Зависання `I2C1` на Repeated-START у `HAL_I2C_Mem_Read()`
- **Симптом:** У першому прогоні ЛР2 в Wokwi `SELFTEST` повернув `dev=mpu6050 status=FAIL id=0x00` і каскадний `dev=ssd1306 status=FAIL`.
- **Причина (root cause):** Декодування запису `wokwi.vcd` показало, що на `8089.77 мкс` МК успішно передав `START + 0xD0 (ACK) + 0x75 (ACK)`, після чого лінія `I2C_SCL` залишилася в `0` назавжди — `HAL_I2C_Mem_Read()` намагається згенерувати Repeated-START без `STOP`, що блокує периферію `I2C1` STM32F1 у симуляторі в стані `BUSY` і зриває всі подальші звернення до `SSD1306`.
- **Виправлення:** У `firmware/Platform/Src/platform_board.c` реалізовано `i2c1_mem_read()` як дві окремі транзакції `HAL_I2C_Master_Transmit()` (запис адреси регістра + `STOP`) і `HAL_I2C_Master_Receive()` (`START` + читання + `STOP`) та додано автоматичне відновлення шини `i2c1_recover_if_stuck()` (`DeInit/Init`) при `HAL_TIMEOUT/HAL_BUSY`.

### Проблема 7 (виявлена за записом VCD логічного аналізатора): Передчасне опускання `SPI_CS#` та залишковий байт `RXNE` після `HAL_SPI_Transmit()`
- **Симптом:** У першому прогоні ЛР2 `SELFTEST` повернув `dev=sd_spi status=FAIL ocr=0x00000000`, попри коректну частоту `SPI_SCK = 281.7 кГц`.
- **Причина (root cause):** Аналіз переходів у `wokwi.vcd` виявив, що `SPI_CS` переходив у `0` на `85043.025 мкс` (`SCK=1`, ще до завершення 80-го такту ініціалізації на `85047.600 мкс`), що зсувало кадр `CMD0` (`0x40`) на 1 біт; крім того, однобічний `HAL_SPI_Transmit()` не вичитував `SPI1->DR` (`RXNE`), тому перше опитування R1 миттєво повертало застарілий `0x00` замість `0x01`.
- **Виправлення:** У `firmware/Platform/Src/platform_board.c` функцію `spi1_tx_rx()` переведено на повний дуплекс `HAL_SPI_TransmitReceive()` із обов’язковим очікуванням скидання `SPI_FLAG_BSY` і короткою затримкою стабілізації перед перемиканням `CS#` у `spi1_cs_set()`, а в `sd_spi_write_block()` додано опитування токена відповіді (до 8 байт).

---

## 7. Відеозвіт (сценарій 2–3 хв)

**Посилання на Google Drive:** `[TODO: вставити посилання на відео ЛР2]`

1. *(0:00–0:25)* Представлення голосом (ім’я, курс, група), показ `make check-deps && make test && make build`.
2. *(0:25–1:25)* Запуск у Wokwi Simulator: демонстрація `SELFTEST summary=PASS` у UART для всіх 5 пристроїв, текст на OLED, реакція на кнопку й сервопривод, виконання `PROBE I2C`, `PROBE SPI`, `PROBE ANOMALY`.
3. *(1:25–2:30)* Відкриття `docs/captures/wokwi.vcd` у PulseView: декодери `i2c` (видно `0x68`, `0x3C` і `NACK` на `0x55`), `spi` (`CMD0/8/24/17`) і `pwm` (1.0 / 1.5 / 2.0 мс).
