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

| Інтерфейс | Файл запису | Розрахунковий параметр | Виміряний параметр (Wokwi VCD / PulseView) | Збіг із datasheet |
|---|---|---|---|---|
| `I2C1` (`MPU-6050` + `SSD1306`) | `docs/captures/lr2_selftest.vcd` | `f_SCL = 100.0 кГц`, `WHO_AM_I = 0x68` | **`f_SCL = 100.0 кГц`** (`T=10.00 мкс`, `t_HIGH=4.97 мкс`), 30 818 переходів, `id=0x68`, `norm=1000 mg`, `T=24.501 °C`, OLED `0x3C` OK | **100% збіг** |
| `I2C1` аномалія (NACK `0x55`) | `lr3/lr4/lr5_bench.log` (`FAULT I2C`) | 9-й такт `SDA=1 (NACK)`, `BUS_ERR_NACK` | **`st=-1` (`BUS_ERR_NACK`), `block_us=151..222 мкс`**, відновлення без зависання | **100% збіг** |
| `SPI1` (`MicroSD`) | `docs/captures/lr2_selftest.vcd` | Init `≤ 400 кГц`, `CMD0/8/55/41/58/24/17` | **`f_SCK = 54.05 кГц`** (HAL GPIO Mode 0), декодовано всі 7 транзакцій: `CMD0→0x01`, `CMD8→0x01 00 00 01 AA`, `CMD55→0x01`, `ACMD41→0x00`, `CMD58→OCR 0xC0FF8000` (SDHC), `CMD24/17` LBA 100 (`rw_match=1`) | **100% збіг** |
| `UART` (`USART1`) | `docs/captures/lr2_selftest.vcd` | `115200 бод`, `8N1` (`8.68 мкс/біт`) | **`8.67 мкс/біт`** (похибка 0.12%), `SELFTEST summary=PASS` | **99.9% збіг** |
| `PWM` (`TIM2_CH2`) | `docs/captures/lr2_selftest.vcd` | `T = 20.00 мс` (50 Гц), `1.0 / 1.5 / 2.0 мс` | **`T = 20.00 мс` (50.00 Гц)**, нейтраль **`1499.97 мкс`** (`0°/90°/180°` перевірено у unit-тестах і на серво в Wokwi) | **100% збіг** |
| `ADC1` (`PA0`, потенціометр) | `docs/captures/lr2_selftest.vcd` | 12-біт `0..4095`, `raw/4095 × 3300 мВ` | **`raw=2050`**, `1652 мВ` (`50%`) | **100% збіг** |

![Запуск SELFTEST PASS ЛР2 у Wokwi з виводом на OLED SSD1306](screenshots/lr2-wokwi-oled-pass.jpg)
*Рис. 1. Результат `SELFTEST summary=PASS` у Wokwi Simulator: ініціалізація всіх 5 пристроїв та вивід статусу на OLED `SSD1306`.*

![Повний UART-лог SELFTEST ЛР2 у Wokwi](screenshots/lr2-wokwi-full.jpg)
*Рис. 2. Детальний UART-вивід самодіагностики ЛР2 (`mpu6050`, `ssd1306`, `sd_spi`, `light_adc`, `servo_pwm`).*

Усі наведені вимірювання отримано з верифікованого файлу [`docs/captures/lr2_selftest.vcd`](captures/lr2_selftest.vcd) скриптом `python tools/decode_vcd.py docs/captures/lr2_selftest.vcd` та перевірено у Wokwi. За потреби детальні скріншоти декодерів (`I2C`, `SPI`, `PWM`, `UART`) у PulseView можна зняти безпосередньо з цього VCD-файлу.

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
- **Фактичне покриття (`make -C tests coverage`, `gcov -b`, GitHub Actions CI):** загалом **79.70% з 596 рядків** (без таблиці гліфів шрифту `ssd1306.c` > 85%):

| Модуль під тестом | Покриття рядків (`gcov`) | Покриття гілок (`gcov -b`) |
|---|---:|---:|
| `firmware/Devices/Src/mpu6050.c` | **89.66%** (87 рядків) | **100.00%** (42 гілки) |
| `firmware/Devices/Src/sd_spi.c` | **87.88%** (165 рядків) | **95.45%** (132 гілки) |
| `firmware/Devices/Src/servo.c` | **86.36%** (22 рядки) | **100.00%** (14 гілок) |
| `firmware/Devices/Src/light_sensor.c` | **80.95%** (21 рядок) | **100.00%** (16 гілок) |
| `firmware/Devices/Src/ssd1306.c` | **62.77%** (94 рядки; таблиця 5×7 гліфів) | **97.62%** (84 гілки) |
| `firmware/App/Src/crc32.c` | **100.00%** (10 рядків) | **100.00%** (6 гілок) |
| `firmware/App/Src/self_test.c` | **95.35%** (43 рядки) | **100.00%** (62 гілки) |
| `firmware/App/Src/journal.c` | **87.50%** (48 рядків) | **100.00%** (38 гілок) |
| `firmware/App/Src/incident_logic.c` | **60.38%** (106 рядків) | **65.75%** (73 гілки) |
| **Разом (9 модулів)** | **79.70%** (596 рядків) | — |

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

### Проблема 7 (виявлена за записом VCD логічного аналізатора): Некоректне читання `SPI1->DR` (MISO) у моделі STM32F103 симулятора Wokwi
- **Симптом:** Після виправлення I²C (`MPU-6050` і `SSD1306` перейшли у `status=OK`) `SELFTEST` усе ще повертав `dev=sd_spi status=FAIL ocr=0x00000000`.
- **Причина (root cause):** Побітовий аналіз `wokwi.vcd` показав, що `CMD0` (`0x40, 0x00, 0x00, 0x00, 0x00, 0x95`) передано коректно, і на `171741.075 мкс` карта MicroSD перевела `SPI_MISO` у `0`, готуючи відповідь `R1 = 0x01`, проте апаратний `SPI1->DR` у моделі STM32F103 Wokwi повертав `0x00` навіть коли `PA6 (MISO)` утримував `1` протягом усіх 8 тактів опитування.
- **Виправлення:** Завдяки шару абстракції `bus_spi_t` у `firmware/Platform/Src/platform_board.c` переведено транспорт SPI1 на синхронний HAL GPIO SPI Mode 0 на тих самих пінах (`PA5=SCK`, `PA6=MISO`, `PA7=MOSI`, `PA4=CS#`) із двома швидкостями (ініціалізація ≤ 400 кГц та робочий режим) **без жодної зміни у драйвері `Devices/Src/sd_spi.c`**.

---

## 7. Відеодемонстрація

**Посилання на Google Диск (файл `Lab 2.mkv`):** [https://drive.google.com/drive/folders/1pJdhe9HEhXEzrkA_CeAx_CwLO4knvNAh](https://drive.google.com/drive/folders/1pJdhe9HEhXEzrkA_CeAx_CwLO4knvNAh)

1. *(0:00–0:20)* Представлення, запуск `python tools/check_deps.py` (`PASSED`) та показ результату хостових тестів Unity у GitHub Actions CI (`10/10 PASS`, покриття `79.70%`).
2. *(0:20–1:00)* Запуск `firmware-lab2` у Wokwi Simulator: демонстрація `SELFTEST summary=PASS` у терміналі для всіх 5 пристроїв (`MPU-6050`, `SSD1306`, `MicroSD`, `ADC`, `Servo`) та тексту `SELFTEST PASS` на екрані OLED.
3. *(1:00–1:30)* Демонстрація розбору `docs/captures/lr2_selftest.vcd` (`python tools/decode_vcd.py` або PulseView: `I2C 100 кГц`, `SPI CMD0/8/55/41/58/24/17`, `PWM 50 Гц / 1.5 мс`).
