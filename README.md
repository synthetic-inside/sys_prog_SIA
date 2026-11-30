# Incident Recorder (Cargo + Site) — STM32 Embedded Systems Course

Індивідуальний навчальний проєкт із курсу **«Системне програмування вбудованих систем»** (ЛР1–ЛР5).

- **Репозиторій:** [synthetic-inside/sys_prog_SIA](https://github.com/synthetic-inside/sys_prog_SIA)
- **Форма виконання:** Форма B — Wokwi Simulator + STM32 HAL (C11, без Arduino)
- **Цільова платформа:** `STM32F103C8T6` (`board-stm32-bluepill`, ARM Cortex-M3 @ 72 МГц, 64 КБ Flash, 20 КБ RAM)
- **Тема проєкту:** Мультирежимний реєстратор інцидентів (*Incident Recorder: Cargo + Site*, адаптація Проєкту 4 з Додатку А під Wokwi)

## Структура репозиторію

```text
├── docker/Dockerfile             # Відтворюваний тулчейн (arm-none-eabi-gcc, gcc, srecord, lcov, sigrok-cli)
├── firmware/
│   ├── Core/                     # Код ініціалізації HAL, переривання, _write() hook, main.c
│   ├── Drivers/                  # Зафіксовані офіційні субмодулі ST (HAL v1.1.9, CMSIS-F1 v4.3.5, CMSIS-Core v5.9.0)
│   ├── firmware.ioc              # Конфігурація STM32CubeMX
│   ├── STM32F103C8Tx_FLASH.ld    # Лінкер-скрипт (64 КБ Flash / 20 КБ RAM)
│   └── Makefile                  # Збірка прошивки (ELF, HEX, BIN, MAP, .su)
├── docs/
│   ├── PRD.md                    # Product Requirements Document (FR-01..FR-10 + план тестування)
│   ├── hardware-components.md    # Аналіз компонентів із посиланнями на datasheet-и
│   ├── report.md                 # Звіт лабораторної роботи №1
│   ├── screenshots/              # Скріншоти CubeMX, Wokwi, PulseView
│   └── captures/                 # Записи логічного аналізатора (.vcd / .sr)
├── .github/workflows/ci.yml      # Автоматична збірка прошивки на кожен push / PR
├── diagram.json                  # Схема підключення компонентів у Wokwi
├── wokwi.toml                    # Конфігурація запуску ELF у Wokwi for VS Code
└── Makefile                      # Коренева обгортка (docker-image, build, flash, monitor, clean)
```

## Швидкий старт (Build → Flash → Monitor)

```bash
# 1. Клонування з субмодулями ST HAL/CMSIS
git clone --recursive https://github.com/synthetic-inside/sys_prog_SIA.git
cd sys_prog_SIA

# 2. Один раз зібрати Docker-образ тулчейну
make docker-image

# 3. Зібрати прошивку (виведе firmware/build/firmware.elf, .hex, .bin та використання пам'яті)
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

- [x] **ЛР1 (`tag lab1`):** Налаштування тулчейну, STM32 HAL bring-up, `PRD.md`, `hardware-components.md`, звіт.
- [x] **ЛР2 (`tag lab2`):** Pinout-специфікація, шарувата архітектура, 5 драйверів, хостові тести Unity + gcov, CI, VCD-аналіз.
- [x] **ЛР3 (`tag lab3`):** Bare metal (super loop), DWT/GPIO/stack інструментарій, сценарії S1–S3, реєстр 6 обмежень, базова лінія.
- [x] **ЛР4 (`tag lab4`):** FreeRTOS-Kernel V11.3.3, 5 задач, м’ютекси/черги/stream buffer, TIM4 timebase, порівняння з ЛР3.
- [x] **ЛР5 (`tag lab5`):** QP/C v8.1.6 поверх FreeRTOS, 6 активних об’єктів (ієрархічна МС `Controller` + AO-власники `Bus`/`Console`/`Logger`), PlantUML-діаграми, фінальне порівняння трьох підходів.
