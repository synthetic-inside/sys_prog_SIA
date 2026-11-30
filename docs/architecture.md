# Архітектура програмного проєкту (ЛР2, §3.4 та §4.5)

## 1. Принцип шаруватої архітектури

Прошивка розділена на п’ять ізольованих шарів із жорстко однонапрямленими залежностями. Головна мета — забезпечити виконання і тестування драйверів (`Devices/`) та бізнес-логіки (`App/`) на хості (`x86_64/ARM64 gcc`) без мікроконтролера та без залежності від STM32 HAL.

```text
firmware/
├── Core/        ← ініціалізація CubeMX/HAL, вектори переривань, main.c
├── Drivers/     ← CMSIS + STM32F1xx HAL (git submodules, не редагуються)
├── Platform/    ← адаптація до плати: bus_if.h (чистий C) + platform_board.c (обгортки HAL)
├── Devices/     ← апаратно-незалежні драйвери (MPU-6050, SSD1306, MicroSD, Servo, Light)
└── App/         ← бізнес-логіка продукту (CRC-32, правила Cargo/Site, self-test)
tests/           ← хостові unit-тести на Unity + fake/mock шини + gcov
tools/           ← автоматична перевірка залежностей (check_deps.py) і аналіз VCD/логів
```

## 2. Component Diagram

```mermaid
flowchart TD
    subgraph Host["Host Testing (x86/ARM64 gcc)"]
        Tests["tests/ (Unity + fake_bus)"]
    end

    subgraph Firmware["firmware/ (arm-none-eabi-gcc)"]
        Core["Core/\n(main.c, IRQ, CubeMX init)"]
        App["App/\n(incident_logic, crc32, self_test)"]
        Devices["Devices/\n(mpu6050, ssd1306, sd_spi,\nservo, light_sensor)"]
        BusIF["Platform/Inc/bus_if.h\n(pure C vtable interfaces)"]
        Platform["Platform/Src/platform_board.c\n(HAL adapters & board pins)"]
        HAL["Drivers/\n(STM32F1xx HAL + CMSIS)"]
    end

    Core --> App
    Core --> Devices
    Core --> Platform
    Core --> HAL

    App --> Devices
    App --> BusIF

    Devices --> BusIF

    Platform --> BusIF
    Platform --> HAL

    Tests --> App
    Tests --> Devices
    Tests --> BusIF
```

## 3. Правила залежностей та автоматична перевірка

| Шар | Дозволені `#include` | Заборонені `#include` |
|---|---|---|
| `Devices/` | Стандартна бібліотека C (`stdint.h`, `stdbool.h`, `string.h`), `bus_if.h` | `stm32f1xx*`, `main.h`, `platform_board.h`, заголовки `App/`, `FreeRTOS` |
| `App/` | Стандартна бібліотека C, `Devices/Inc/*.h`, `bus_if.h` | `stm32f1xx*`, `main.h`, `platform_board.h` |
| `Platform/` | `bus_if.h`, `main.h`, `stm32f1xx_hal.h` | — (єдине місце знання про плату, піни й хендли HAL) |
| `Core/` | Усі шари (композиція / dependency injection у `main()`) | — |

**Як драйвер працює без HAL:** кожен драйвер приймає вказівник на інтерфейсну структуру шини (`bus_i2c_t`, `bus_spi_t`, `bus_adc_t`, `bus_pwm_t` із `Platform/Inc/bus_if.h`), що містить `void *ctx` та вказівники на функції (`mem_read`, `mem_write`, `tx_rx`, `cs_set`). У прошивці `Platform/` передає HAL-обгортки, а в хостових тестах `tests/fakes/fake_bus.c` передає fake/mock реалізації.

**Автоматична перевірка:** скрипт [`tools/check_deps.py`](../tools/check_deps.py) перевіряє всі `.c`/`.h` файли у `firmware/Devices/` та `firmware/App/` і запускається автоматично на кожен `make build` та у GitHub Actions CI (`.github/workflows/ci.yml`).

## 4. Обґрунтування модулів HAL (`stm32f1xx_hal_conf.h`)

Увімкнено лише 14 необхідних модулів: `RCC`, `FLASH`, `PWR`, `CORTEX`, `GPIO`, `EXTI`, `DMA`, `UART` (`USART1`), `I2C` (`I2C1`), `SPI` (`SPI1`), `ADC` (`ADC1`), `TIM` (`TIM2`), `CRC` (підготовка до ЛР3), `HAL`. Усі невикористані периферійні модулі (`CAN`, `USB/PCD`, `ETH`, `DAC`, `RTC`, `I2S` тощо) вимкнені.

## 5. Зафіксовані версії зовнішніх бібліотек

| Бібліотека | Шлях | Спосіб фіксації | Версія / тег |
|---|---|---|---|
| STM32F1xx HAL Driver | `firmware/Drivers/STM32F1xx_HAL_Driver` | Git submodule | `v1.1.9` (`7bda310`) |
| CMSIS Device F1 | `firmware/Drivers/CMSIS/Device/ST/STM32F1xx` | Git submodule | `v4.3.5` (`8a76309`) |
| ARM CMSIS Core | `firmware/Drivers/CMSIS/Core` | Git submodule | `v5.9.0_20220705` (`1a2f783`) |
| ThrowTheSwitch Unity | `tests/unity` | Git submodule | `v2.6.1` (`cbcd08f`) |
