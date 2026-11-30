#include <stdio.h>
#include <stdint.h>
#include "main.h"

UART_HandleTypeDef huart1;
I2C_HandleTypeDef  hi2c1;
SPI_HandleTypeDef  hspi1;
ADC_HandleTypeDef  hadc1;
TIM_HandleTypeDef  htim2;

static volatile uint32_t g_btn_presses = 0U;
static volatile uint8_t  g_btn_event   = 0U;

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static HAL_StatusTypeDef MX_USART1_UART_Init(void);
static HAL_StatusTypeDef MX_I2C1_Init(void);
static HAL_StatusTypeDef MX_SPI1_Init(void);
static HAL_StatusTypeDef MX_ADC1_Init(void);
static HAL_StatusTypeDef MX_TIM2_Init(void);
static void i2c1_scan(void);
static HAL_StatusTypeDef spi1_sd_wakeup_probe(void);
static uint16_t adc1_read_single(void);

int main(void)
{
  HAL_Init();
  SystemClock_Config();
  MX_GPIO_Init();

  HAL_StatusTypeDef st_uart = MX_USART1_UART_Init();
  if (st_uart != HAL_OK)
  {
    Error_Handler();
  }

  /* Disable stdout buffering so printf flushes immediately over UART1 */
  setvbuf(stdout, NULL, _IONBF, 0);

  HAL_StatusTypeDef st_i2c = MX_I2C1_Init();
  HAL_StatusTypeDef st_spi = MX_SPI1_Init();
  HAL_StatusTypeDef st_adc = MX_ADC1_Init();
  HAL_StatusTypeDef st_tim = MX_TIM2_Init();
  HAL_StatusTypeDef st_pwm = HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2);

  printf("\r\nhello from STM32\r\n");
  printf("Incident Recorder (Cargo + Site) - LR1 Bring-Up\r\n");
  printf("MCU: STM32F103C8T6 | SYSCLK: %lu Hz\r\n", (unsigned long)HAL_RCC_GetSysClockFreq());
  printf("HAL init: USART1=%s I2C1=%s SPI1=%s ADC1=%s TIM2=%s PWM=%s\r\n",
         st_uart == HAL_OK ? "OK" : "ERR",
         st_i2c  == HAL_OK ? "OK" : "ERR",
         st_spi  == HAL_OK ? "OK" : "ERR",
         st_adc  == HAL_OK ? "OK" : "ERR",
         st_tim  == HAL_OK ? "OK" : "ERR",
         st_pwm  == HAL_OK ? "OK" : "ERR");

  /* Verify I2C1 bus activity (visible on Wokwi Logic Analyzer) */
  i2c1_scan();

  /* Send 80 dummy clocks over SPI1 with CS# HIGH (SD card wake-up probe) */
  HAL_StatusTypeDef st_sd_probe = spi1_sd_wakeup_probe();
  printf("SPI1 probe (80 dummy clocks, CS#=HIGH): %s\r\n",
         st_sd_probe == HAL_OK ? "OK" : "ERR");

  /* Set initial armed LED ON, alarm LED OFF */
  HAL_GPIO_WritePin(LED_ARM_GPIO_Port, LED_ARM_Pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LED_ALARM_GPIO_Port, LED_ALARM_Pin, GPIO_PIN_RESET);

  uint32_t last_tick_ms = HAL_GetTick();
  uint8_t  servo_toggle = 0U;

  while (1)
  {
    if (g_btn_event != 0U)
    {
      g_btn_event = 0U;
      HAL_GPIO_TogglePin(LED_ALARM_GPIO_Port, LED_ALARM_Pin);
      servo_toggle ^= 1U;
      __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, servo_toggle ? 2000U : 1500U);
      printf("event button count=%lu servo_us=%u\r\n",
             (unsigned long)g_btn_presses,
             servo_toggle ? 2000U : 1500U);
    }

    uint32_t now = HAL_GetTick();
    if ((now - last_tick_ms) >= 1000U)
    {
      last_tick_ms = now;
      HAL_GPIO_TogglePin(LED_HEARTBEAT_GPIO_Port, LED_HEARTBEAT_Pin);
      uint16_t adc_raw = adc1_read_single();
      printf("tick %lu adc=%u btn=%lu\r\n",
             (unsigned long)now,
             (unsigned int)adc_raw,
             (unsigned long)g_btn_presses);
    }
  }
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == BTN_EVENT_Pin)
  {
    g_btn_presses++;
    g_btn_event = 1U;
  }
}

static void i2c1_scan(void)
{
  uint8_t found = 0U;
  printf("I2C1 scan (0x08..0x77):\r\n");

  for (uint8_t addr = 0x08U; addr <= 0x77U; addr++)
  {
    if (HAL_I2C_IsDeviceReady(&hi2c1, (uint16_t)(addr << 1), 2U, 20U) == HAL_OK)
    {
      const char *name = "unknown";
      if (addr == 0x3CU)
      {
        name = "SSD1306 OLED";
      }
      else if (addr == 0x68U)
      {
        name = "MPU-6050 IMU";
      }
      printf("  - found 0x%02X (%s)\r\n", (unsigned int)addr, name);
      found++;
    }
  }

  printf("I2C1 scan done: %u device(s) found\r\n", (unsigned int)found);
}

static HAL_StatusTypeDef spi1_sd_wakeup_probe(void)
{
  uint8_t dummy[10];
  for (size_t i = 0U; i < sizeof(dummy); i++)
  {
    dummy[i] = 0xFFU;
  }
  HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_SET);
  return HAL_SPI_Transmit(&hspi1, dummy, (uint16_t)sizeof(dummy), 100U);
}

static uint16_t adc1_read_single(void)
{
  if (HAL_ADC_Start(&hadc1) != HAL_OK)
  {
    return 0U;
  }
  uint16_t val = 0U;
  if (HAL_ADC_PollForConversion(&hadc1, 20U) == HAL_OK)
  {
    val = (uint16_t)HAL_ADC_GetValue(&hadc1);
  }
  (void)HAL_ADC_Stop(&hadc1);
  return val;
}

static void SystemClock_Config(void)
{
  RCC_OscInitTypeDef       osc       = {0};
  RCC_ClkInitTypeDef       clk       = {0};
  RCC_PeriphCLKInitTypeDef periphclk = {0};

  /* 8 MHz HSE -> PLL x9 -> 72 MHz SYSCLK */
  osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  osc.HSEState       = RCC_HSE_ON;
  osc.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  osc.HSIState       = RCC_HSI_ON;
  osc.PLL.PLLState   = RCC_PLL_ON;
  osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
  osc.PLL.PLLMUL     = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&osc) != HAL_OK)
  {
    Error_Handler();
  }

  clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                       RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
  clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;  /* 72 MHz */
  clk.APB1CLKDivider = RCC_HCLK_DIV2;    /* 36 MHz (TIM2..4 = 72 MHz) */
  clk.APB2CLKDivider = RCC_HCLK_DIV1;    /* 72 MHz */
  if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }

  /* ADC clock: 72 MHz / 6 = 12 MHz (max 14 MHz per DS5319) */
  periphclk.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  periphclk.AdcClockSelection    = RCC_ADCPCLK2_DIV6;
  if (HAL_RCCEx_PeriphCLKConfig(&periphclk) != HAL_OK)
  {
    Error_Handler();
  }
}

static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef gpio = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();

  /* Initial output states: SD CS# HIGH, PC13 LED HIGH (OFF), status/probe LOW */
  HAL_GPIO_WritePin(GPIOA, SD_CS_Pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(GPIOA, PROBE2_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(GPIOB, LED_ARM_Pin | LED_ALARM_Pin | PROBE0_Pin | PROBE1_Pin | PROBE3_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(GPIOC, LED_HEARTBEAT_Pin, GPIO_PIN_SET);

  /* PA4 (SD_CS), PA8 (PROBE2) */
  gpio.Pin   = SD_CS_Pin | PROBE2_Pin;
  gpio.Mode  = GPIO_MODE_OUTPUT_PP;
  gpio.Pull  = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOA, &gpio);

  /* PB1 (LED_ARM), PB10 (LED_ALARM), PB11 (PROBE3), PB14 (PROBE0), PB15 (PROBE1) */
  gpio.Pin   = LED_ARM_Pin | LED_ALARM_Pin | PROBE0_Pin | PROBE1_Pin | PROBE3_Pin;
  gpio.Mode  = GPIO_MODE_OUTPUT_PP;
  gpio.Pull  = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOB, &gpio);

  /* PC13 (Onboard Heartbeat LED, active LOW on Blue Pill) */
  gpio.Pin   = LED_HEARTBEAT_Pin;
  gpio.Mode  = GPIO_MODE_OUTPUT_PP;
  gpio.Pull  = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &gpio);

  /* PB12 (User Event Button -> EXTI12 falling edge, internal pull-up) */
  gpio.Pin  = BTN_EVENT_Pin;
  gpio.Mode = GPIO_MODE_IT_FALLING;
  gpio.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(BTN_EVENT_GPIO_Port, &gpio);

  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
}

static HAL_StatusTypeDef MX_USART1_UART_Init(void)
{
  huart1.Instance          = USART1;
  huart1.Init.BaudRate     = 115200U;
  huart1.Init.WordLength   = UART_WORDLENGTH_8B;
  huart1.Init.StopBits     = UART_STOPBITS_1;
  huart1.Init.Parity       = UART_PARITY_NONE;
  huart1.Init.Mode         = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  return HAL_UART_Init(&huart1);
}

static HAL_StatusTypeDef MX_I2C1_Init(void)
{
  hi2c1.Instance             = I2C1;
  hi2c1.Init.ClockSpeed      = 100000U; /* Standard Mode 100 kHz */
  hi2c1.Init.DutyCycle       = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1     = 0U;
  hi2c1.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2     = 0U;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;
  return HAL_I2C_Init(&hi2c1);
}

static HAL_StatusTypeDef MX_SPI1_Init(void)
{
  hspi1.Instance               = SPI1;
  hspi1.Init.Mode              = SPI_MODE_MASTER;
  hspi1.Init.Direction         = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize          = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity       = SPI_POLARITY_LOW;       /* Mode 0: CPOL=0 */
  hspi1.Init.CLKPhase          = SPI_PHASE_1EDGE;        /* Mode 0: CPHA=0 */
  hspi1.Init.NSS               = SPI_NSS_SOFT;           /* Software CS# on PA4 */
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_256; /* 72MHz/256 = 281.25 kHz */
  hspi1.Init.FirstBit          = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode            = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial     = 10U;
  return HAL_SPI_Init(&hspi1);
}

static HAL_StatusTypeDef MX_ADC1_Init(void)
{
  ADC_ChannelConfTypeDef ch = {0};

  hadc1.Instance                   = ADC1;
  hadc1.Init.ScanConvMode          = ADC_SCAN_DISABLE;
  hadc1.Init.ContinuousConvMode    = DISABLE;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConv      = ADC_SOFTWARE_START;
  hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion       = 1U;
  HAL_StatusTypeDef st = HAL_ADC_Init(&hadc1);
  if (st != HAL_OK)
  {
    return st;
  }

  ch.Channel      = ADC_CHANNEL_0;
  ch.Rank         = ADC_REGULAR_RANK_1;
  ch.SamplingTime = ADC_SAMPLETIME_55CYCLES_5;
  return HAL_ADC_ConfigChannel(&hadc1, &ch);
}

static HAL_StatusTypeDef MX_TIM2_Init(void)
{
  TIM_OC_InitTypeDef oc   = {0};
  GPIO_InitTypeDef   gpio = {0};

  /* TIM2 clock = 72 MHz; Prescaler = 72-1 -> 1 MHz (1 us/tick); Period = 20000-1 -> 50 Hz */
  htim2.Instance               = TIM2;
  htim2.Init.Prescaler         = 72U - 1U;
  htim2.Init.CounterMode       = TIM_COUNTERMODE_UP;
  htim2.Init.Period            = 20000U - 1U;
  htim2.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
  HAL_StatusTypeDef st = HAL_TIM_PWM_Init(&htim2);
  if (st != HAL_OK)
  {
    return st;
  }

  oc.OCMode     = TIM_OCMODE_PWM1;
  oc.Pulse      = 1500U; /* 1.5 ms neutral (90 deg) */
  oc.OCPolarity = TIM_OCPOLARITY_HIGH;
  oc.OCFastMode = TIM_OCFAST_DISABLE;
  st = HAL_TIM_PWM_ConfigChannel(&htim2, &oc, TIM_CHANNEL_2);
  if (st != HAL_OK)
  {
    return st;
  }

  /* Post-init PA1 -> TIM2_CH2 (AF Push-Pull) */
  __HAL_RCC_GPIOA_CLK_ENABLE();
  gpio.Pin   = SERVO_PWM_Pin;
  gpio.Mode  = GPIO_MODE_AF_PP;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(SERVO_PWM_GPIO_Port, &gpio);

  return HAL_OK;
}

void Error_Handler(void)
{
  __disable_irq();
  while (1)
  {
  }
}
