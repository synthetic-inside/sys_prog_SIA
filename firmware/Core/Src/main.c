#include <stdio.h>
#include <stdint.h>
#include "main.h"
#include "perf.h"
#include "self_test.h"
#include "app_ao.h"

#ifndef GIT_REV
#define GIT_REV "dev"
#endif

UART_HandleTypeDef huart1;
I2C_HandleTypeDef  hi2c1;
SPI_HandleTypeDef  hspi1;
ADC_HandleTypeDef  hadc1;
TIM_HandleTypeDef  htim2;

extern void BSP_hw_bind_all(void);
extern bool BSP_hw_run_selftest(self_test_report_t *rep);

/* Static QP/C memory pools (strictly ascending block size) */
typedef union {
  CmdEvt     cmd;
  BusReqEvt  bus_req;
  BusDoneEvt bus_done;
  SampleEvt  sample;
} SmallEvtUnion;

typedef union {
  TextEvt text;
  LogEvt  log;
} MediumEvtUnion;

_Static_assert(sizeof(SmallEvtUnion) < sizeof(MediumEvtUnion),
               "QP/C event pools must be registered in strictly ascending size order");

static QF_MPOOL_EL(SmallEvtUnion)  l_sml_pool[32];
static QF_MPOOL_EL(MediumEvtUnion) l_med_pool[16];
static QSubscrList                 l_subscr_sto[MAX_PUB_SIG];

/* Static AO event queues (sized for burst absorption under S3 + console printouts) */
static QEvtPtr l_bus_q[12];
static QEvtPtr l_sensor_q[12];
static QEvtPtr l_ctrl_q[12];
static QEvtPtr l_console_q[12];
static QEvtPtr l_logger_q[12];
static QEvtPtr l_display_q[32];

/* Static AO FreeRTOS stacks (StackType_t = 4 bytes on Cortex-M3) */
static StackType_t l_bus_stk[200];
static StackType_t l_sensor_stk[160];
static StackType_t l_ctrl_stk[200];
static StackType_t l_console_stk[320];
static StackType_t l_logger_stk[208];
static StackType_t l_display_stk[160];

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static HAL_StatusTypeDef MX_USART1_UART_Init(void);
static HAL_StatusTypeDef MX_I2C1_Init(void);
static HAL_StatusTypeDef MX_SPI1_Init(void);
static HAL_StatusTypeDef MX_ADC1_Init(void);
static HAL_StatusTypeDef MX_TIM2_Init(void);

int main(void)
{
  stack_paint();
  HAL_Init();
  SystemClock_Config();
  MX_GPIO_Init();
  perf_init();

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

  BSP_hw_bind_all();

  uint32_t boot_t0 = perf_now();
  self_test_report_t rep;
  bool ok = BSP_hw_run_selftest(&rep);
  uint32_t boot_us = perf_cycles_to_us(perf_now() - boot_t0);

  printf("\r\nBOOT app=incident_recorder arch=qpc_freertos lab=LR5 git=%s sysclk=%lu boot_us=%lu selftest=%s\r\n",
         GIT_REV, (unsigned long)HAL_RCC_GetSysClockFreq(),
         (unsigned long)boot_us, ok ? "PASS" : "FAIL");

  BSP_reset_stats();

  /* Initialize QP/C framework on top of FreeRTOS */
  QF_init();
  QF_poolInit(l_sml_pool, sizeof(l_sml_pool), sizeof(l_sml_pool[0]));
  QF_poolInit(l_med_pool, sizeof(l_med_pool), sizeof(l_med_pool[0]));
  QActive_psInit(l_subscr_sto, Q_DIM(l_subscr_sto));

  Bus_ctor();
  Sensor_ctor();
  Controller_ctor();
  Console_ctor();
  Logger_ctor();
  Display_ctor();

  QActive_setAttr(AO_Bus,        TASK_NAME_ATTR, "Bus");
  QActive_setAttr(AO_Sensor,     TASK_NAME_ATTR, "Sensor");
  QActive_setAttr(AO_Controller, TASK_NAME_ATTR, "Controller");
  QActive_setAttr(AO_Console,    TASK_NAME_ATTR, "Console");
  QActive_setAttr(AO_Logger,     TASK_NAME_ATTR, "Logger");
  QActive_setAttr(AO_Display,    TASK_NAME_ATTR, "Display");

  QActive_start(AO_Bus,        PRIO_BUS,        l_bus_q,     Q_DIM(l_bus_q),
                l_bus_stk,     sizeof(l_bus_stk),     (void *)0);
  QActive_start(AO_Sensor,     PRIO_SENSOR,     l_sensor_q,  Q_DIM(l_sensor_q),
                l_sensor_stk,  sizeof(l_sensor_stk),  (void *)0);
  QActive_start(AO_Controller, PRIO_CONTROLLER, l_ctrl_q,    Q_DIM(l_ctrl_q),
                l_ctrl_stk,    sizeof(l_ctrl_stk),    (void *)0);
  QActive_start(AO_Console,    PRIO_CONSOLE,    l_console_q, Q_DIM(l_console_q),
                l_console_stk, sizeof(l_console_stk), (void *)0);
  QActive_start(AO_Logger,     PRIO_LOGGER,     l_logger_q,  Q_DIM(l_logger_q),
                l_logger_stk,  sizeof(l_logger_stk),  (void *)0);
  QActive_start(AO_Display,    PRIO_DISPLAY,    l_display_q, Q_DIM(l_display_q),
                l_display_stk, sizeof(l_display_stk), (void *)0);

  BSP_trace_register_ao(AO_Bus);
  BSP_trace_register_ao(AO_Sensor);
  BSP_trace_register_ao(AO_Controller);
  BSP_trace_register_ao(AO_Console);
  BSP_trace_register_ao(AO_Logger);
  BSP_trace_register_ao(AO_Display);

  return QF_run(); /* Calls QF_onStartup() and vTaskStartScheduler() */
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
  if (HAL_RCC_OscConfig(&osc) != HAL_OK) { Error_Handler(); }

  clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                       RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
  clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
  clk.APB1CLKDivider = RCC_HCLK_DIV2;
  clk.APB2CLKDivider = RCC_HCLK_DIV1;
  if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK) { Error_Handler(); }

  periphclk.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  periphclk.AdcClockSelection    = RCC_ADCPCLK2_DIV6;
  if (HAL_RCCEx_PeriphCLKConfig(&periphclk) != HAL_OK) { Error_Handler(); }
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
  if (st != HAL_OK) { return st; }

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
  if (st != HAL_OK) { return st; }

  oc.OCMode     = TIM_OCMODE_PWM1;
  oc.Pulse      = 1500U;
  oc.OCPolarity = TIM_OCPOLARITY_HIGH;
  oc.OCFastMode = TIM_OCFAST_DISABLE;
  st = HAL_TIM_PWM_ConfigChannel(&htim2, &oc, TIM_CHANNEL_2);
  if (st != HAL_OK) { return st; }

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
  while (1) {}
}
