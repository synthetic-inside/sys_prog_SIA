# Дослідження апаратних компонентів (ЛР1, Крок 5)

**Цільова платформа:** `STM32F103C8T6` (Blue Pill, `board-stm32-bluepill` у Wokwi Simulator)  
**Тактування:** HSE 8 МГц → PLL ×9 → **SYSCLK = 72 МГц**, AHB = 72 МГц, APB1 = 36 МГц (таймери APB1 = 72 МГц), APB2 = 72 МГц, ADC = 12 МГц.

---

## 1. Зведена таблиця компонентів

| Компонент | Інтерфейс і параметри | Підключення пінів (STM32F103C8) | Живлення та струм | Ключові регістри / команди ідентифікації та роботи | Першоджерело (Datasheet) |
|---|---|---|---|---|---|
| **STM32F103C8T6** (Cortex-M3, LQFP48) | Core 72 МГц, 64 КБ Flash, 20 КБ RAM; USART1, I²C1, SPI1, ADC1, TIM2, DWT CYCCNT | `PA9/PA10` (USART1), `PB6/PB7` (I²C1), `PA4..PA7` (SPI1), `PA0` (ADC1), `PA1` (TIM2), `PB12` (EXTI12), `PC13/PB1/PB10` (LED) | VDD = 2.0–3.6 В (ном. 3.3 В); I_DD ≈ 36 мА @ 72 МГц (усі периферії активні) | `DWT->CYCCNT` (`0xE0001004`), `CoreDebug->DEMCR` (`0xE000EDFC`), `RCC_CFGR`, `AFIO_MAPR` | ST **DS5319** Rev 19 (Table 5 pp. 28–33 Pinouts; Table 13 p. 41 Current consumption); ST **RM0008** Rev 21 (§7–9, §25–27) |
| **InvenSense MPU-6050** (`wokwi-mpu6050`) | **I²C1**, 7-бітна адреса `0x68` (`AD0=GND`) або `0x69` (`AD0=VCC`); 100 кГц (Standard) / до 400 кГц (Fast) | `VCC → 3V3`, `GND → GND`, `AD0 → GND`, `SCL → PB6` (5V-tol, AF_OD), `SDA → PB7` (5V-tol, AF_OD) | VDD = 2.375–3.46 В (3.3 В); I_DD = 3.9 мА (гіро+аксель активні), 5 мкА (sleep) | `WHO_AM_I` (`0x75`) = `0x68`; `PWR_MGMT_1` (`0x6B`) ← `0x00` (вихід зі сну); `ACCEL_CONFIG` (`0x1C`); `GYRO_CONFIG` (`0x1B`); дані: `0x3B..0x48` (14 байт burst: Accel + Temp + Gyro) | InvenSense **PS-MPU-6000A-00** Rev 3.4 (§6.1 p. 12 Electrical; §9.2 p. 33 I²C addr); **RM-MPU-6000A-00** Rev 4.2 (§4.28 p. 40 `PWR_MGMT_1`; §4.32 p. 45 `WHO_AM_I`) |
| **OLED 128×64 SSD1306** (`board-ssd1306`) | **I²C1** (спільна з MPU-6050), 7-бітна адреса `0x3C` (SA0=0) або `0x3D` (SA0=1); 100 кГц / до 400 кГц | `VCC → 3V3`, `GND → GND`, `SCL → PB6`, `SDA → PB7` | VDD = 1.65–3.3 В (модуль 3.3–5 В із LDO); I_CC ≈ 10–20 мА (залежно від % засвічених пікселів) | Контрольний байт `0x00` (команди) / `0x40` (GDDRAM дані); init: `0xAE` (Display OFF), `0x8D 0x14` (Charge Pump ON), `0x20 0x00` (Horizontal addressing), `0xAF` (Display ON) | Solomon Systech **SSD1306** Rev 1.1 (§8.1.5 pp. 20–21 I²C interface & slave address; §9 pp. 28–32 Command Table) |
| **MicroSD Card Module** (`wokwi-microsd-card`) | **SPI1**, Mode 0 (`CPOL=0, CPHA=0`), MSB-first; init ≤ 400 кГц (`281.25 кГц`), робота до 18–25 МГц (`2.25 МГц`) | `VCC → 3V3`, `GND → GND`, `CS# → PA4` (SW GPIO_PP), `SCK → PA5`, `DO (MISO) → PA6`, `DI (MOSI) → PA7` | VDD = 2.7–3.6 В (3.3 В); читання ~20–40 мА, запис блоку піково до 60–100 мА | 80 dummy clocks (`CS#=HIGH`), `CMD0` (`0x40`, R1=`0x01`), `CMD8` (`0x48`, check pattern `0x1AA`), `CMD55+ACMD41` (init), `CMD58` (OCR/CCS), `CMD17` (read 512 B block), `CMD24` (write 512 B block) | SD Association **Physical Layer Simplified Specification** v8.00 (§7.2 pp. 211–228 SPI Mode init & commands; §7.3.1.3 Command format) |
| **Потенціометр (емуляція GM5528)** (`wokwi-potentiometer`) | **ADC1_IN0**, 12-бітний АЦП (0..4095), діапазон `0..3.3 В` (`V_REF+ = VDDA = 3.3 В`), `f_ADC = 12 МГц` | `VCC → 3V3`, `GND → GND`, `SIG → PA0` (Analog Input, не 5V-tolerant!) | 3.3 В; при опорі 10 кОм струм дільника `I = 3.3 В / 10 кОм = 0.33 мА` | `ADC1->CR2` (ADON, SWSTART), `ADC1->SMPR2` (55.5 циклів), `ADC1->DR` (12-бітний результат); час перетворення `(55.5 + 12.5) / 12 МГц = 5.67 мкс` | ST **DS5319** (§5.3.17 p. 77 ADC characteristics: max 14 МГц); ST **RM0008** (§11.6 p. 224 Channel-by-channel sample time) |
| **Сервопривод SG90** (`wokwi-servo`) | **TIM2_CH2 PWM**, `50 Гц` (період `20 мс`), імпульс `1.0–2.0 мс` (`0°..180°`, `1.5 мс = 90°`) | `V+ → 5V` (окреме силове живлення на реальному стенді!), `GND → GND` (спільна земля), `PWM → PA1` (AF_PP) | 4.8–6.0 В (ном. 5 В); холостий хід ~10 мА, робочий ~100–250 мА, піковий (stall) до **500–650 мА** | `TIM2->PSC = 71` (72 МГц / 72 = 1 МГц), `TIM2->ARR = 19999` (20000 мкс = 20 мс), `TIM2->CCR2 = 1000..2000` | TowerPro **SG90 Datasheet** (Operating voltage 4.8 V, PWM period 20 ms, pulse width 1–2 ms); ST **RM0008** (§15.3.9 PWM mode) |
| **Кнопка тривоги** (`wokwi-pushbutton`) | **GPIO Input + EXTI12**, активний рівень LOW (внутрішній pull-up ~40 кОм), переривання по спадаючому фронту | `1.l → PB12` (`EXTI12`, `EXTI15_10_IRQn`), `2.l → GND` | Логічний рівень 3.3 В; при натисканні `I ≈ 3.3 В / 40 кОм ≈ 82 мкА` | `AFIO->EXTICR[3]` (PB12 → EXTI12), `EXTI->FTSR`, `EXTI->IMR`, `EXTI->PR` | ST **DS5319** (Table 36 p. 64 Weak pull-up `R_PU = 30..50 кОм`); ST **RM0008** (§10.2 EXTI) |
| **Світлодіоди ARM / ALARM** (`wokwi-led` + 220 Ом) | **GPIO Output Push-Pull** (активний HIGH); бортовий `PC13` (активний LOW) | `PB1 → 220 Ω → LED_ARM → GND`; `PB10 → 220 Ω → LED_ALARM → GND`; `PC13` (бортовий LED) | 3.3 В; при `V_f ≈ 2.0 В` струм `I = (3.3 - 2.0) / 220 ≈ 5.9 мА` (ліміт піна STM32 = ±25 мА) | `GPIOB->BSRR`, `GPIOC->BSRR` (атомарний запис за 1 такт) | ST **DS5319** (Table 7 p. 34 Max output current per I/O = 25 мА, total `I_VDD` ≤ 150 мА) |
| **UART CLI / Logger** (`$serialMonitor`) | **USART1**, `115200 бод`, `8N1`, без апаратного flow control | `PA9 (TX) → $serialMonitor:RX`, `PA10 (RX) → $serialMonitor:TX` | 3.3 В CMOS (на реальному стенді через USB-UART адаптер у режимі 3.3 В) | `USART1->BRR = 72000000 / 115200 = 625 = 0x0271` (похибка 0.00%!) | ST **RM0008** (§27.3.4 p. 798 Fractional baud rate generation, Table 192) |

---

## 2. Аналіз живлення (Power Budget)

На реальній платі Blue Pill лінійний стабілізатор `RT9193-33` (або `AMS1117-3.3`) видає по лінії `3V3` максимум **300 мА** (для `RT9193`) / **800 мА** (для `AMS1117`, обмежено теплом).

| Лінія живлення | Споживачі | Типовий струм, мА | Піковий струм, мА | Оцінка запасу |
|---|---|---:|---:|---|
| **3.3 В (логіка)** | STM32F103C8 (36) + MPU-6050 (3.9) + SSD1306 (15) + MicroSD (30 / 80 пік) + Pot (0.3) + 2×LED (12) | **97.2 мА** | **147.2 мА** | Запас > 2× навіть для 300 мА LDO (`RT9193-33`). Можна живити від лінії `3V3` плати. |
| **5.0 В (силова)** | Сервопривод SG90 | **150 мА** | **600 мА** | **Критично:** не можна живити від лінії `3V3` МК (просідання напруги викликає brown-out reset). У реальній схемі живиться від окремого 5 В BEC / `ZK-4KX` зі спільною землею `GND`. У Wokwi підключено до шини `5V.1` (ідеальне джерело в симуляторі). |

---

## 3. Примітка щодо обмежень симулятора Wokwi (Форма B)

У Wokwi відсутні фізичні перехідні процеси живлення, деградація фронтів на I²C через паразитну ємність дротів, підтягувальні резистори I²C емулюються ідеально, а час запису блоку MicroSD не відтворює реальний wear-leveling флеш-контролера. Для проєктування схеми ми однаково дотримуємось усіх електричних обмежень реального заліза (5V-tolerant піни для I²C, окрема силова лінія для сервопривода, обмеження струму LED резисторами 220 Ом, `f_ADC ≤ 14 МГц`).
