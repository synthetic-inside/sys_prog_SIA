# Incident Recorder (Cargo + Site) — STM32 Embedded Systems Course

Індивідуальний навчальний проєкт із курсу **«Системне програмування вбудованих систем»** (ЛР1–ЛР5).

- **Репозиторій:** [synthetic-inside/sys_prog_SIA](https://github.com/synthetic-inside/sys_prog_SIA)
- **Форма виконання:** Форма B — Wokwi Simulator + STM32 HAL (C11, без Arduino)
- **Цільова платформа:** `STM32F103C8T6` (`board-stm32-bluepill`, ARM Cortex-M3 @ 72 МГц, 64 КБ Flash, 20 КБ RAM)
- **Тема проєкту:** Мультирежимний реєстратор інцидентів (*Incident Recorder: Cargo + Site*, адаптація Проєкту 4 з Додатку А під Wokwi)

## Структура репозиторію

```text
├── docker/Dockerfile                 # Відтворюваний тулчейн (arm-none-eabi-gcc, gcc, srecord, lcov, sigrok-cli)
├── firmware/
│   ├── Core/                         # Ініціалізація HAL, переривання (Wokwi RTOS порт), syscalls, FreeRTOSConfig.h, main.c
│   ├── Platform/                     # Адаптери шин (bus_*.h, platform_board.c) та DWT/stack-інструментарій (perf.c)
│   ├── Devices/                      # Апаратно-незалежні драйвери (mpu6050, ssd1306, sd_spi, servo, light_sensor)
│   ├── App/
│   │   ├── Inc/, Src/                # Бізнес-логіка (crc32, incident_logic, journal, self_test) — без HAL
│   │   └── qp/                       # 6 активних об’єктів QP/C (ao_bus..ao_display, bsp.c, app_ao.h, qp_config.h)
│   ├── Drivers/                      # Субмодулі ST (HAL v1.1.9, CMSIS-F1 v4.3.5, CMSIS-Core v5.9.0)
│   ├── Middlewares/                  # Субмодулі FreeRTOS-Kernel V11.3.3 та QP/C v8.1.6
│   ├── firmware.ioc                  # Еталонна конфігурація розпіновки/тактування STM32CubeMX
│   ├── STM32F103C8Tx_FLASH.ld        # Лінкер-скрипт (64 КБ Flash / 20 КБ RAM)
│   └── Makefile                      # Збірка прошивки (ELF, HEX, BIN, MAP, .su)
├── tests/
│   ├── unity/                        # Субмодуль ThrowTheSwitch Unity v2.6.1
│   ├── fakes/                        # Тестові двійники шин I2C/SPI/ADC/PWM (fake_bus.c/h)
│   ├── test_all.c                    # 10 хостових unit-тестів драйверів і бізнес-логіки
│   └── Makefile                      # Хостова збірка тестів і gcov-покриття
├── tools/
│   ├── check_deps.py                 # Автоматичний контроль меж шарів і принципів QP/C
│   ├── decode_vcd.py                 # Розбір VCD-записів Wokwi Logic Analyzer
│   └── parse_metrics.py              # Агрегатор метрик UART-бенчмарків (LR3/LR4/LR5)
├── docs/
│   ├── PRD.md                        # Product Requirements Document (FR-01..FR-10 + план тестування)
│   ├── hardware-components.md        # Аналіз компонентів із посиланнями на datasheet-и
│   ├── pinout.md                     # Специфікація пінів, DMA, живлення, перевірка 6 типів конфліктів
│   ├── architecture.md               # Шарувата архітектура і правила залежностей
│   ├── tasks.md                      # Декомпозиція задач Super Loop (ЛР3)
│   ├── limitations.md                # Реєстр 6 обмежень Super Loop (ЛР3)
│   ├── baseline-lab4.md              # Виміряна базова лінія ЛР3 і перевірка гіпотез
│   ├── rtos-design.md                # Дизайн задач і примітивів FreeRTOS (ЛР4)
│   ├── qp-design.md                  # Дизайн 6 активних об’єктів QP/C і статичної пам’яті (ЛР5)
│   ├── comparison.md                 # Фінальне кількісне порівняння Super Loop vs FreeRTOS vs QP/C
│   ├── report.md                     # Звіт лабораторної роботи №1
│   ├── lab2-report.md                # Звіт лабораторної роботи №2
│   ├── lab3-report.md                # Звіт лабораторної роботи №3
│   ├── lab4-report.md                # Звіт лабораторної роботи №4
│   ├── lab5-report.md                # Звіт лабораторної роботи №5
│   ├── statecharts/                  # PlantUML-діаграми 6 машин станів і послідовності S3
│   ├── metrics/                      # Первинні логи бенчмарків (lr3_bench.log, lr4_bench.log, lr5_bench.log)
│   ├── screenshots/                  # Скріншоти симуляції Wokwi (ЛР1–ЛР5)
│   └── captures/                     # Записи логічного аналізатора (lr1_bringup.vcd, lr2_selftest.vcd) та analysis.md
├── .github/workflows/ci.yml          # CI: check_deps, Unity + gcov, матрична збірка тегів lab1..lab5
├── diagram.json                      # Схема підключення компонентів у Wokwi
├── wokwi.toml                        # Конфігурація запуску ELF у Wokwi for VS Code
└── Makefile                          # Коренева обгортка (docker-image, build, test, check-deps, clean)
```

## Швидкий старт (Build → Test → Run)

```bash
# 1. Клонування з усіма субмодулями (HAL, CMSIS, Unity, FreeRTOS, QP/C)
git clone --recursive https://github.com/synthetic-inside/sys_prog_SIA.git
cd sys_prog_SIA

# 2. Перевірка архітектурних залежностей та хостових тестів
python3 tools/check_deps.py
make -C tests coverage

# 3. Збірка прошивки (у Docker або локальним arm-none-eabi-gcc)
make docker-image
make build

# 4. Запуск у Wokwi for VS Code
#    Відкрийте папку проєкту у VS Code -> F1 -> "Wokwi: Start Simulator"
#    Wokwi автоматично підхопить wokwi.toml та diagram.json і відкриє Serial Monitor (USART1, 115200 8N1).
```

## Версії зафіксованих бібліотек

| Бібліотека | Репозиторій | Версія / тег | Ліцензія |
|---|---|---|---|
| STM32F1xx HAL Driver | `STMicroelectronics/stm32f1xx-hal-driver` | `v1.1.9` | BSD-3-Clause |
| CMSIS Device F1 | `STMicroelectronics/cmsis-device-f1` | `v4.3.5` | Apache-2.0 |
| ARM CMSIS Core | `STMicroelectronics/cmsis-core` | `v5.9.0_20220705` | Apache-2.0 |
| ThrowTheSwitch Unity | `ThrowTheSwitch/Unity` | `v2.6.1` | MIT |
| FreeRTOS-Kernel | `FreeRTOS/FreeRTOS-Kernel` | `V11.3.3` | MIT |
| QP/C RTEF | `QuantumLeaps/qpc` | `v8.1.6` | **GPLv3** (для навчального проєкту; комерційна для закритого коду) |

## Статус лабораторних робіт

- [x] **ЛР1 (`tag lab1`):** Налаштування тулчейну, STM32 HAL bring-up, `PRD.md`, `hardware-components.md`, звіт (`docs/report.md`).
- [x] **ЛР2 (`tag lab2`):** Pinout-специфікація, шарувата архітектура, 5 драйверів, 10 тестів Unity + gcov (79.70%), CI, VCD-аналіз (`docs/lab2-report.md`).
- [x] **ЛР3 (`tag lab3`):** Bare metal (super loop), DWT/GPIO/stack інструментарій, вимірювання S1–S3, реєстр 6 обмежень, базова лінія (`docs/lab3-report.md`).
- [x] **ЛР4 (`tag lab4`):** FreeRTOS-Kernel V11.3.3, 5 задач, м’ютекси/черги/stream buffer, Wokwi RTOS порт, порівняння з ЛР3 (`docs/lab4-report.md`).
- [x] **ЛР5 (`tag lab5`):** QP/C v8.1.6 поверх FreeRTOS, 6 активних об’єктів (ієрархічна МС `Controller` + AO-власники `Bus`/`Console`/`Logger`), PlantUML-діаграми, фінальне порівняння трьох підходів (`docs/lab5-report.md`).
