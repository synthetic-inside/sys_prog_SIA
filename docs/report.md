<!-- ТИТУЛЬНИЙ АРКУШ: буде додано при експорті звіту в PDF -->

# Звіт з лабораторної роботи №1
## Налаштування середовища розробки та bring-up STM32-платформи

**Курс:** Системне програмування вбудованих систем  
**Форма виконання:** індивідуальна, Форма B — симулятор Wokwi (STM32 HAL, C11, без Arduino)  
**Проєкт:** Мультирежимний реєстратор інцидентів (*Incident Recorder: Cargo + Site*)  
**Репозиторій:** [https://github.com/synthetic-inside/sys_prog_SIA](https://github.com/synthetic-inside/sys_prog_SIA)

---

## 4.1. Мета лабораторної роботи

На старті завдання сприймалося як підготовка інструментів для компіляції простої прошивки «hello world» для STM32. У процесі виконання мета уточнилася до побудови повноцінного, відтворюваного інженерного фундаменту для всього курсу (ЛР1–ЛР5):
- створити ізольований Docker-тулчейн (`arm-none-eabi-gcc`, `newlib-nano`, `srecord`, хостовий `gcc`, `lcov`, `sigrok-cli`) та автоматизований CI у GitHub Actions, щоб збірка була побайтно відтворюваною на будь-якій машині;
- налаштувати і перевірити всі ключові периферійні інтерфейси цільового мікроконтролера `STM32F103C8T6` через STM32 HAL (`USART1`, `I2C1`, `SPI1`, `ADC1`, `TIM2 PWM`, `EXTI12`, `GPIO`) і переконатися в наявності реальної активності на шинах у Wokwi та логічному аналізаторі;
- дослідити первинні datasheet-и усіх запланованих сенсорів і виконавчих пристроїв та зафіксувати вимоги до продукту в `PRD.md`, щоб у ЛР2–ЛР5 послідовно реалізувати один і той самий продукт у трьох архітектурах (super loop, FreeRTOS, QP/C).

*(Робота виконується індивідуально, тому згідно з п. 4.2 методички таблиця розподілу обов’язків не створюється.)*

---

## 4.3. Процес виконання

### Хронологія робіт та посилання на коміти

1. **Ініціалізація структури репозиторію** — створено приватний репозиторій [synthetic-inside/sys_prog_SIA](https://github.com/synthetic-inside/sys_prog_SIA), налаштовано `.gitignore`, `README.md` та структуру каталогів: коміт [`2b25ea7`](https://github.com/synthetic-inside/sys_prog_SIA/commit/2b25ea7).
2. **Налаштування Docker-тулчейну, `Makefile` і CI** — створено `docker/Dockerfile` на базі `ubuntu:22.04`, кореневий `Makefile` (таргети `docker-image`, `build`, `size`, `flash`, `monitor`, `clean`) і workflow `.github/workflows/ci.yml` для автоматичної перевірки збірки: коміт [`e2ae2bd`](https://github.com/synthetic-inside/sys_prog_SIA/commit/e2ae2bd).
3. **Фіксація версій STM32 HAL і CMSIS** — підключено офіційні субмодулі ST (`stm32f1xx-hal-driver` `v1.1.9`, `cmsis-device-f1` `v4.3.5`, `cmsis-core` `v5.9.0_20220705`): коміт [`c4f3663`](https://github.com/synthetic-inside/sys_prog_SIA/commit/c4f3663).
4. **Bring-up прошивка STM32 HAL та конфігурація CubeMX** — створено `firmware/firmware.ioc`, лінкер-скрипт `STM32F103C8Tx_FLASH.ld` (64 КБ Flash / 20 КБ RAM), `firmware/Makefile`, `stm32f1xx_hal_conf.h` (увімкнено лише потрібні модулі), переривання, `_write()`-hook для `printf → USART1`, дерево тактування 72 МГц, ініціалізацію `USART1`, `I2C1`, `SPI1`, `ADC1`, `TIM2_CH2` (PWM), `EXTI12`, сканування шини `I2C1` (`HAL_I2C_IsDeviceReady`) та тестовий пакет `SPI1`: коміт [`6c26e4b`](https://github.com/synthetic-inside/sys_prog_SIA/commit/6c26e4b).
5. **Конфігурація симулятора Wokwi** — створено `wokwi.toml` та `diagram.json` з усіма компонентами продукту (`board-stm32-bluepill`, `wokwi-mpu6050`, `board-ssd1306`, `wokwi-microsd-card`, `wokwi-potentiometer`, `wokwi-servo`, `wokwi-pushbutton`, LED + 220 Ω) і 8-канальним `wokwi-logic-analyzer`: коміт [`4e3dc22`](https://github.com/synthetic-inside/sys_prog_SIA/commit/4e3dc22).
6. **Аналіз компонентів і PRD** — задокументовано таблицю сенсорів із посиланнями на сторінки datasheet-ів у `docs/hardware-components.md` та сформульовано 10 функціональних вимог і план тестування у `docs/PRD.md`: коміт [`7fc0287`](https://github.com/synthetic-inside/sys_prog_SIA/commit/7fc0287).

### Скріншоти ключових етапів налаштування

> **[TODO після локального запуску]:** Залишилось додати 3 скріншоти у `docs/screenshots/` (`wokwi-uart-output.jpg` вже знято та збережено):
> 1. `docs/screenshots/cubemx-pinout.png` — відкрийте `firmware/firmware.ioc` у STM32CubeMX (вкладка *Pinout & Configuration*).
> 2. `docs/screenshots/cubemx-clock.png` — вкладка *Clock Configuration* у STM32CubeMX (видно HSE 8 МГц → PLL ×9 → SYSCLK 72 МГц, APB1 36 МГц, APB2 72 МГц, ADC 12 МГц).
> 3. `docs/screenshots/logic-analyzer-i2c-spi.png` — відкрийте `docs/captures/wokwi.vcd` у PulseView і зробіть скріншот тактових імпульсів `I2C_SCL/SDA` та `SPI_SCK/MOSI`.

### Результати збірки прошивки ЛР1 (`tag lab1`, GitHub Actions CI)

```text
Memory region         Used Size  Region Size  %age Used
           FLASH:       17008 B        64 KB     25.95%
             RAM:        3096 B        20 KB     15.12%
   text    data     bss     dec     hex filename
  16888     120    2984   19992    4e18 build/firmware.elf
```

![STM32CubeMX Pinout](screenshots/cubemx-pinout.png)
*Рис. 1. Розподіл пінів STM32F103C8T6 у STM32CubeMX (`firmware/firmware.ioc`).*

![STM32CubeMX Clock Configuration](screenshots/cubemx-clock.png)
*Рис. 2. Дерево тактування SYSCLK = 72 МГц (HSE 8 МГц × PLL 9).*

![Wokwi UART Logger](screenshots/wokwi-uart-output.jpg)
*Рис. 3. Запуск прошивки у Wokwi Simulator: вивід `hello from STM32`, `SYSCLK: 72000000 Hz`, `HAL init: ... OK`, I²C-сканування (`0x3C`, `0x68`), `SPI1 probe: OK` та щосекундний `tick`.*

![PulseView Logic Analyzer Capture](screenshots/logic-analyzer-i2c-spi.png)
*Рис. 4. Верифікація активності шин I²C1 та SPI1 за записом `wokwi-logic-analyzer` у PulseView.*

### Журнал проблем і складнощів

#### Проблема 1: Вибір STM32-плати, сумісної з Wokwi та вимогами ЛР3–ЛР5
- **Симптом:** Початково планувалося використати `NUCLEO-F411RE` або `NUCLEO-C031C6`, однак Wokwi не підтримує сімейство STM32F4, а `board-st-nucleo-c031c6` має лише 32 КБ Flash, 12 КБ RAM і ядро Cortex-M0+ без лічильника циклів `DWT->CYCCNT`.
- **Причина (root cause):** Обмежений перелік підтримуваних STM32-плат у Wokwi та архітектурні особливості Cortex-M0+ (відсутність блоку DWT і малий запас ОЗП для одночасного запуску FreeRTOS + QP/C у ЛР4–ЛР5).
- **Виправлення:** Обрано `STM32F103C8T6` (`board-stm32-bluepill`, Cortex-M3 @ 72 МГц, 64 КБ Flash, 20 КБ RAM), для якого в Wokwi реалізовано `DWT`, `USART`, `I2C`, `SPI`, `ADC1`, `TIM1–TIM4`, `DMA` та `EXTI`. Конфігурацію зафіксовано в комітах [`6c26e4b`](https://github.com/synthetic-inside/sys_prog_SIA/commit/6c26e4b) і [`4e3dc22`](https://github.com/synthetic-inside/sys_prog_SIA/commit/4e3dc22).

#### Проблема 2: Невідповідність розміру Flash та вирівнювання вершини стека у шаблонному лінкер-скрипті ST
- **Симптом:** Офіційний лінкер-скрипт із CMSIS (`STM32F103XB_FLASH.ld`) описує регіон `FLASH LENGTH = 128K` і задає `_estack = 0x20004FFF`.
- **Причина (root cause):** Макрос `STM32F103xB` використовується спільно для Medium-Density МК `F103C8` (64 КБ) і `F103CB` (128 КБ), тому шаблон за замовчуванням не захищає від переповнення 64 КБ Flash; крім того, `_estack = 0x20004FFF` не вирівняний за межею 8 байт згідно з AAPCS для ARM Cortex-M.
- **Виправлення:** Створено власний лінкер-скрипт `firmware/STM32F103C8Tx_FLASH.ld` із `LENGTH = 64K`, 8-байтним вирівнюванням `_estack = ORIGIN(RAM) + LENGTH(RAM)` (`0x20005000`) та збільшеним `_Min_Stack_Size = 0x800` (2 КБ) для подальшого stack painting у ЛР3. Коміт: [`6c26e4b`](https://github.com/synthetic-inside/sys_prog_SIA/commit/6c26e4b).

#### Проблема 3: Буферизація `stdout` і вивід `printf()` через `newlib-nano` по `USART1`
- **Симптом:** При використанні `--specs=nano.specs` стандартний `printf()` не передає дані в UART без реалізації системного виклику `_write()`, а при буферизованому `stdout` рядки без символу нового рядка можуть затримуватися в буфері до заповнення.
- **Причина (root cause):** `libnosys` надає заглушку `_write()`, яка нічого не виводить, а `newlib` за замовчуванням буферизує `stdout`.
- **Виправлення:** Додано `firmware/Core/Src/syscalls.c` із перевизначенням `_write()` через `HAL_UART_Transmit(&huart1, ...)` та виклик `setvbuf(stdout, NULL, _IONBF, 0)` одразу після ініціалізації `USART1` у `main.c`. Коміт: [`6c26e4b`](https://github.com/synthetic-inside/sys_prog_SIA/commit/6c26e4b).

#### Проблема 4: Відмінності HAL STM32F1 від STM32F4 при конфігурації ADC1, AF та порядку ініціалізації I2C1
- **Симптом:** Підходи з прикладів для STM32F4 (поле `GPIO_InitTypeDef.Alternate`, `hadc1.Init.ClockPrescaler`, увімкнення тактування `I2C1` до налаштування пінів) не компілюються або призводять до зависання прапорця `BUSY` на STM32F1.
- **Причина (root cause):** У STM32F1 альтернативні функції задаються через `GPIO_MODE_AF_PP`/`AF_OD` і регістр `AFIO_MAPR`, подільник тактування АЦП керується через `RCC_CFGR` (`HAL_RCCEx_PeriphCLKConfig`, макс. 14 МГц → `72 / 6 = 12 МГц`), а блок `I2C1` чутливий до стану ліній `PB6/PB7` у момент увімкнення тактування (errata STM32F103).
- **Виправлення:** Налаштовано `HAL_RCCEx_PeriphCLKConfig` (`RCC_ADCPCLK2_DIV6`) у `SystemClock_Config()`, а в `HAL_I2C_MspInit()` піни `PB6/PB7` конфігуруються в `GPIO_MODE_AF_OD` перед викликом `__HAL_RCC_I2C1_CLK_ENABLE()`. Коміт: [`6c26e4b`](https://github.com/synthetic-inside/sys_prog_SIA/commit/6c26e4b).

#### Проблема 5: Кросплатформність Docker-обгортки у кореневому `Makefile` на Windows і Linux
- **Симптом:** Команда `docker run --user $(id -u):$(id -g) -v $(PWD):/workspace` із прикладу для Linux/macOS завершується помилкою на Windows через відсутність утиліти `id` та змінної `$(PWD)`.
- **Причина (root cause):** На Windows Docker Desktop автоматично відображає права доступу до змонтованого каталогу хоста без `--user`, а поточна директорія у GNU Make задається через `$(CURDIR)`.
- **Виправлення:** Додано автоматичне визначення ОС (`ifeq ($(OS),Windows_NT)`) у кореневому `Makefile` та налаштовано GitHub Actions CI на `ubuntu-22.04` для гарантованої перевірки збірки на кожен push/PR. Коміт: [`e2ae2bd`](https://github.com/synthetic-inside/sys_prog_SIA/commit/e2ae2bd).

---

## 4.4. Висновок

У ході лабораторної роботи №1:
- **Опановано практично:** побудову ізольованого тулчейну `arm-none-eabi-gcc` у Docker, структуру лінкер-скрипта та startup-коду Cortex-M3, налаштування дерева тактування STM32F1 (HSE 8 МГц → PLL 72 МГц, APB1 = 36 МГц, APB2 = 72 МГц, ADC = 12 МГц), перенаправлення `printf` у `USART1` через `_write()`, а також ініціалізацію й базову перевірку інтерфейсів `I2C1`, `SPI1`, `ADC1`, `TIM2 PWM` і `EXTI12` на рівні STM32 HAL без Arduino.
- **План на ЛР2:** деталізувати `docs/pinout.md` з аналізом усіх 6 типів конфліктів (піни, периферія, DMA, електрика, корпус), реорганізувати прошивку у шарувату архітектуру (`Platform/` → `Devices/` → `App/`), написати повноцінні драйвери `MPU-6050`, `SSD1306`, `MicroSD`, `Servo` і `ADC`, записати та декодувати транзакції кожної шини в PulseView, а також покрити драйвери хостовими unit-тестами.
- **Що зробив би інакше:** одразу перевіряти список підтримуваних плат і периферій симулятора Wokwi до першого начерку конфігурації — це дозволило б уникнути витрат часу на порівняння з STM32F4 та ESP32.

---

## 4.5. Матеріали та посилання

1. STMicroelectronics. *DS5319 — STM32F103x8, STM32F103xB Medium-density performance line ARM-based 32-bit MCU Datasheet*, Rev. 19. URL: https://www.st.com/resource/en/datasheet/stm32f103c8.pdf
2. STMicroelectronics. *RM0008 — STM32F101xx, STM32F102xx, STM32F103xx Reference Manual*, Rev. 21. URL: https://www.st.com/resource/en/reference_manual/rm0008-stm32f101xx-stm32f102xx-stm32f103xx-stm32f105xx-and-stm32f107xx-advanced-armbased-32bit-mcus-stmicroelectronics.pdf
3. STMicroelectronics. *STM32F1xx HAL Driver Repository (v1.1.9)*. URL: https://github.com/STMicroelectronics/stm32f1xx-hal-driver
4. InvenSense. *MPU-6000 and MPU-6050 Product Specification (PS-MPU-6000A-00, Rev. 3.4)* & *Register Map and Descriptions (RM-MPU-6000A-00, Rev. 4.2)*. URL: https://invensense.tdk.com/products/motion-tracking/6-axis/mpu-6050/
5. Solomon Systech. *SSD1306 128×64 Dot Matrix OLED/PLED Segment/Common Driver with Controller Datasheet*, Rev. 1.1. URL: https://cdn-shop.adafruit.com/datasheets/SSD1306.pdf
6. SD Association. *SD Specifications Part 1: Physical Layer Simplified Specification*, Version 8.00. URL: https://www.sdcard.org/downloads/pls/
7. Wokwi Documentation. *STM32 Blue Pill (`board-stm32-bluepill`) & Logic Analyzer (`wokwi-logic-analyzer`)*. URL: https://docs.wokwi.com/parts/board-stm32-bluepill та https://docs.wokwi.com/guides/logic-analyzer
8. Sigrok / PulseView Wiki. URL: https://sigrok.org/wiki/PulseView

---

## 4.6. Відеозвіт

**Посилання на Google Drive:** `[TODO: вставити посилання на відеозвіт 2–3 хв на Google Drive]`

**Сценарій запису (2–3 хв):**
1. *(0:00–0:20)* Представлення голосом: ім’я та прізвище, курс, група, форма виконання (Форма B — Wokwi Simulator, індивідуально), назва проєкту (*Incident Recorder: Cargo + Site*).
2. *(0:20–0:55)* Показати термінал: виконання `make build` у Docker-контейнері (видно компіляцію `arm-none-eabi-gcc`, генерацію `firmware.elf` і таблицю Flash/RAM).
3. *(0:55–2:00)* Показати VS Code + Wokwi Simulator (`F1 → Wokwi: Start Simulator`): видно підключені компоненти (`STM32 Blue Pill`, `MPU-6050`, `SSD1306`, `MicroSD`, `Potentiometer`, `Servo`, `Button`, `Logic Analyzer`), вивід у Serial Monitor (`hello from STM32`, `HAL init: ... OK`, знайдені `0x3C` і `0x68`, щосекундний `tick`), покрутити потенціометр (змінюється `adc=...`) і натиснути кнопку `EVENT` (перемикається червоний LED, повертається сервопривод і виводиться `event button`).
4. *(2:00–2:30)* Зупинити симуляцію, відкрити `docs/captures/wokwi.vcd` у PulseView і показати реальні імпульси на `I2C_SCL/SDA`, `SPI_SCK/MOSI` та `SERVO_PWM`.

---

## 4.7. Product Requirements Document (PRD)

Повний документ PRD розміщено в окремому файлі репозиторію: [`docs/PRD.md`](PRD.md).  
Детальне дослідження компонентів із посиланнями на datasheet-и: [`docs/hardware-components.md`](hardware-components.md).
