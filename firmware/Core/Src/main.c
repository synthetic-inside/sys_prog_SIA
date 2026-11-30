#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "main.h"
#include "platform_board.h"
#include "mpu6050.h"
#include "ssd1306.h"
#include "sd_spi.h"
#include "servo.h"
#include "light_sensor.h"
#include "self_test.h"

UART_HandleTypeDef huart1;
I2C_HandleTypeDef  hi2c1;
SPI_HandleTypeDef  hspi1;
ADC_HandleTypeDef  hadc1;
TIM_HandleTypeDef  htim2;

static volatile uint32_t g_btn_presses = 0U;
static volatile uint8_t  g_btn_event   = 0U;

static mpu6050_t      g_mpu;
static ssd1306_t      g_oled;
static sd_spi_t       g_sd;
static light_sensor_t g_light;
static servo_t        g_servo;

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static HAL_StatusTypeDef MX_USART1_UART_Init(void);
static HAL_StatusTypeDef MX_I2C1_Init(void);
static HAL_StatusTypeDef MX_SPI1_Init(void);
static HAL_StatusTypeDef MX_ADC1_Init(void);
static HAL_StatusTypeDef MX_TIM2_Init(void);
static void print_selftest(const self_test_report_t *rep, bool all_ok);
static void handle_cli_line(const char *cmd);

int main(void)
{
  HAL_Init();
  SystemClock_Config();
  MX_GPIO_Init();

  if (MX_USART1_UART_Init() != HAL_OK)
  {
    Error_Handler();
  }
  setvbuf(stdout, NULL, _IONBF, 0);

  (void)MX_I2C1_Init();
  (void)MX_SPI1_Init();
  (void)MX_ADC1_Init();
  (void)MX_TIM2_Init();
  (void)HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2);

  platform_board_init();
  mpu6050_bind(&g_mpu, platform_get_i2c1(), MPU6050_ADDR_DEFAULT);
  ssd1306_bind(&g_oled, platform_get_i2c1(), SSD1306_ADDR_DEFAULT);
  sd_spi_bind(&g_sd, platform_get_spi1());
  light_sensor_bind(&g_light, platform_get_adc1());
  servo_bind(&g_servo, platform_get_pwm_servo());

  printf("\r\nBOOT app=incident_recorder lab=LR2 mcu=STM32F103C8 sysclk=%lu\r\n",
         (unsigned long)HAL_RCC_GetSysClockFreq());

  self_test_report_t rep;
  bool ok = self_test_run(&g_mpu, &g_oled, &g_sd, &g_light, &g_servo, &rep);
  print_selftest(&rep, ok);

  platform_led_set(PLATFORM_LED_ARM, ok);
  platform_led_set(PLATFORM_LED_ALARM, !ok);
  (void)ssd1306_draw_text_page(&g_oled, 1U, ok ? "SELFTEST: PASS" : "SELFTEST: FAIL");

  char   cli_buf[64];
  size_t cli_len = 0U;
  uint32_t last_ms = platform_get_tick_ms();

  while (1)
  {
    int ch = platform_uart_getc_nonblocking();
    if (ch >= 0)
    {
      if (ch == '\r' || ch == '\n')
      {
        if (cli_len > 0U)
        {
          cli_buf[cli_len] = '\0';
          handle_cli_line(cli_buf);
          cli_len = 0U;
        }
      }
      else if (cli_len < sizeof(cli_buf) - 1U)
      {
        cli_buf[cli_len++] = (char)ch;
      }
    }

    if (g_btn_event != 0U)
    {
      g_btn_event = 0U;
      platform_led_toggle(PLATFORM_LED_ALARM);
      uint8_t next_deg = (g_servo.last_angle_deg == 90U) ? 180U : 90U;
      (void)servo_set_angle(&g_servo, next_deg);
      printf("EVT btn_count=%lu servo_deg=%u pulse_us=%u\r\n",
             (unsigned long)g_btn_presses,
             (unsigned int)g_servo.last_angle_deg,
             (unsigned int)g_servo.last_pulse_us);
    }

    uint32_t now = platform_get_tick_ms();
    if ((now - last_ms) >= 1000U)
    {
      last_ms = now;
      platform_led_toggle(PLATFORM_LED_HEARTBEAT);

      mpu6050_data_t imu = {0};
      light_sample_t light = {0};
      (void)mpu6050_read(&g_mpu, &imu);
      (void)light_sensor_read(&g_light, &light);

      printf("SAMPLE t_ms=%lu ax=%ld ay=%ld az=%ld norm=%lu temp_mc=%ld light_raw=%u light_mv=%u\r\n",
             (unsigned long)now,
             (long)imu.ax_mg, (long)imu.ay_mg, (long)imu.az_mg,
             (unsigned long)mpu6050_accel_norm_mg(&imu),
             (long)imu.temp_mc,
             (unsigned int)light.raw,
             (unsigned int)light.mv);
    }
  }
}

static void print_selftest(const self_test_report_t *rep, bool all_ok)
{
  printf("SELFTEST dev=mpu6050 status=%s id=0x%02X norm_mg=%lu temp_mc=%ld\r\n",
         rep->mpu_ok ? "OK" : "FAIL",
         (unsigned int)rep->mpu_id,
         (unsigned long)rep->mpu_norm_mg,
         (long)rep->mpu_temp_mc);
  printf("SELFTEST dev=ssd1306 status=%s addr=0x3C\r\n",
         rep->oled_ok ? "OK" : "FAIL");
  printf("SELFTEST dev=sd_spi status=%s ocr=0x%08lX rw_match=%u\r\n",
         rep->sd_ok ? "OK" : "FAIL",
         (unsigned long)rep->sd_ocr,
         rep->sd_rw_match ? 1U : 0U);
  printf("SELFTEST dev=light_adc status=%s raw=%u mv=%u pct=%u\r\n",
         rep->light_ok ? "OK" : "FAIL",
         (unsigned int)rep->light_sample.raw,
         (unsigned int)rep->light_sample.mv,
         (unsigned int)rep->light_sample.percent);
  printf("SELFTEST dev=servo_pwm status=%s pulse_us=%u\r\n",
         rep->servo_ok ? "OK" : "FAIL",
         (unsigned int)rep->servo_pulse_us);
  printf("SELFTEST summary=%s\r\n", all_ok ? "PASS" : "FAIL");
}

static void handle_cli_line(const char *cmd)
{
  if (strcmp(cmd, "SELFTEST") == 0)
  {
    self_test_report_t rep;
    bool ok = self_test_run(&g_mpu, &g_oled, &g_sd, &g_light, &g_servo, &rep);
    print_selftest(&rep, ok);
  }
  else if (strcmp(cmd, "PROBE I2C") == 0)
  {
    uint8_t id = 0U;
    mpu6050_data_t imu = {0};
    bus_status_t s1 = mpu6050_read_id(&g_mpu, &id);
    bus_status_t s2 = mpu6050_read(&g_mpu, &imu);
    bus_status_t s3 = ssd1306_draw_text_page(&g_oled, 2U, "I2C PROBE OK");
    printf("PROBE iface=I2C id=0x%02X st_id=%d st_burst=%d st_oled=%d\r\n",
           (unsigned int)id, (int)s1, (int)s2, (int)s3);
  }
  else if (strcmp(cmd, "PROBE SPI") == 0)
  {
    static uint8_t s_blk[SD_BLOCK_SIZE];
    memset(s_blk, 0x5AU, sizeof(s_blk));
    bus_status_t sw = sd_spi_write_block(&g_sd, 101U, s_blk);
    bus_status_t sr = sd_spi_read_block(&g_sd, 101U, s_blk);
    printf("PROBE iface=SPI lba=101 st_wr=%d st_rd=%d b0=0x%02X\r\n",
           (int)sw, (int)sr, (unsigned int)s_blk[0]);
  }
  else if (strcmp(cmd, "PROBE PWM") == 0)
  {
    (void)servo_set_angle(&g_servo, 0U);
    platform_delay_ms(100U);
    (void)servo_set_angle(&g_servo, 180U);
    platform_delay_ms(100U);
    (void)servo_set_angle(&g_servo, 90U);
    printf("PROBE iface=PWM pulses=1000,2000,1500\r\n");
  }
  else if (strcmp(cmd, "PROBE ADC") == 0)
  {
    light_sample_t ls = {0};
    bus_status_t st = light_sensor_read(&g_light, &ls);
    printf("PROBE iface=ADC st=%d raw=%u mv=%u\r\n",
           (int)st, (unsigned int)ls.raw, (unsigned int)ls.mv);
  }
  else if (strcmp(cmd, "PROBE ANOMALY") == 0)
  {
    bus_status_t st = self_test_trigger_i2c_nack_anomaly(platform_get_i2c1());
    printf("PROBE iface=I2C_ANOMALY addr=0x55 st=%d (expected NACK=-1)\r\n", (int)st);
  }
  else
  {
    printf("ERR unknown_cmd=%s cmds=SELFTEST|PROBE I2C|PROBE SPI|PROBE PWM|PROBE ADC|PROBE ANOMALY\r\n", cmd);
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

static void SystemClock_Config(void)
{
  RCC_OscInitTypeDef       osc       = {0};
  RCC_ClkInitTypeDef       clk       = {0};
  RCC_PeriphCLKInitTypeDef periphclk = {0};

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
  clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
  clk.APB1CLKDivider = RCC_HCLK_DIV2;
  clk.APB2CLKDivider = RCC_HCLK_DIV1;
  if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }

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

  HAL_GPIO_WritePin(GPIOA, SD_CS_Pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(GPIOA, PROBE2_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(GPIOB, LED_ARM_Pin | LED_ALARM_Pin | PROBE0_Pin | PROBE1_Pin | PROBE3_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(GPIOC, LED_HEARTBEAT_Pin, GPIO_PIN_SET);

  gpio.Pin   = SD_CS_Pin | PROBE2_Pin;
  gpio.Mode  = GPIO_MODE_OUTPUT_PP;
  gpio.Pull  = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOA, &gpio);

  gpio.Pin   = LED_ARM_Pin | LED_ALARM_Pin | PROBE0_Pin | PROBE1_Pin | PROBE3_Pin;
  gpio.Mode  = GPIO_MODE_OUTPUT_PP;
  gpio.Pull  = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOB, &gpio);

  gpio.Pin   = LED_HEARTBEAT_Pin;
  gpio.Mode  = GPIO_MODE_OUTPUT_PP;
  gpio.Pull  = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &gpio);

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
  hi2c1.Init.ClockSpeed      = 100000U;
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
  hspi1.Init.CLKPolarity       = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase          = SPI_PHASE_1EDGE;
  hspi1.Init.NSS               = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_256;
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
  oc.Pulse      = 1500U;
  oc.OCPolarity = TIM_OCPOLARITY_HIGH;
  oc.OCFastMode = TIM_OCFAST_DISABLE;
  st = HAL_TIM_PWM_ConfigChannel(&htim2, &oc, TIM_CHANNEL_2);
  if (st != HAL_OK)
  {
    return st;
  }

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
