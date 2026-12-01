#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "main.h"
#include "platform_board.h"
#include "perf.h"
#include "mpu6050.h"
#include "ssd1306.h"
#include "sd_spi.h"
#include "servo.h"
#include "light_sensor.h"
#include "incident_logic.h"
#include "journal.h"
#include "self_test.h"

#ifndef GIT_REV
#define GIT_REV "dev"
#endif

#define IMU_PERIOD_US      10000U   /* FR-02: 10 ms (100 Hz) */
#define LIGHT_PERIOD_US    100000U  /* FR-05: 100 ms         */
#define OLED_PERIOD_US     500000U  /* FR-08: 500 ms         */
#define UART_RING_SIZE     128U

typedef enum {
  SCENARIO_S1_IDLE    = 1,
  SCENARIO_S2_NOMINAL = 2,
  SCENARIO_S3_WORST   = 3
} scenario_t;

UART_HandleTypeDef huart1;
I2C_HandleTypeDef  hi2c1;
SPI_HandleTypeDef  hspi1;
ADC_HandleTypeDef  hadc1;
TIM_HandleTypeDef  htim2;

/* Shared ISR <-> super loop state (documented in LR3 limitations) */
static volatile uint32_t g_btn_t_event    = 0U;
static volatile uint8_t  g_btn_pending    = 0U;
static volatile uint32_t g_btn_count      = 0U;

static volatile uint8_t  g_uart_ring[UART_RING_SIZE];
static volatile uint16_t g_uart_head      = 0U;
static volatile uint16_t g_uart_tail      = 0U;
static volatile uint32_t g_uart_overrun   = 0U;
static volatile uint32_t g_cmd_rx_cyc     = 0U;

/* Device and application instances */
static mpu6050_t      g_mpu;
static ssd1306_t      g_oled;
static sd_spi_t       g_sd;
static light_sensor_t g_light;
static servo_t        g_servo;
static incident_ctx_t g_inc_ctx;
static journal_t      g_journal;

static mpu6050_data_t g_last_imu;
static light_sample_t g_last_light;
static scenario_t     g_scenario      = SCENARIO_S2_NOMINAL;
static uint8_t        g_pending_log   = 0U;
static incident_type_t g_pending_type = INC_NONE;

/* Performance metrics (baseline for LR4 & LR5) */
static perf_stat_t   st_imu         = { .name = "imu" };
static perf_stat_t   st_light       = { .name = "light" };
static perf_stat_t   st_oled        = { .name = "oled" };
static perf_stat_t   st_sd_write    = { .name = "sd_write" };
static perf_stat_t   st_cli         = { .name = "cli" };
static perf_stat_t   st_loop        = { .name = "loop" };
static perf_stat_t   st_btn_latency = { .name = "btn_latency" };
static perf_stat_t   st_cmd_latency = { .name = "cmd_latency" };
static perf_jitter_t jt_imu;

static uint32_t g_busy_cycles  = 0U;
static uint32_t g_window_start = 0U;
static uint32_t g_last_load_pct = 0U;

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static HAL_StatusTypeDef MX_USART1_UART_Init(void);
static HAL_StatusTypeDef MX_I2C1_Init(void);
static HAL_StatusTypeDef MX_SPI1_Init(void);
static HAL_StatusTypeDef MX_ADC1_Init(void);
static HAL_StatusTypeDef MX_TIM2_Init(void);

static void reset_all_stats(void);
static void print_stats(void);
static void handle_cli_cmd(const char *cmd);
static bool uart_ring_pop(uint8_t *out);

void app_uart_rx_isr(uint8_t byte)
{
  uint16_t next = (uint16_t)((g_uart_head + 1U) % UART_RING_SIZE);
  if (next == g_uart_tail)
  {
    g_uart_overrun++;
    return;
  }
  g_uart_ring[g_uart_head] = byte;
  g_uart_head = next;
  if (byte == '\n' || byte == '\r')
  {
    g_cmd_rx_cyc = perf_now();
  }
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == BTN_EVENT_Pin)
  {
    g_btn_t_event = perf_now();
    g_btn_pending = 1U;
    g_btn_count++;
  }
}

static bool uart_ring_pop(uint8_t *out)
{
  if (g_uart_tail == g_uart_head)
  {
    return false;
  }
  *out = g_uart_ring[g_uart_tail];
  g_uart_tail = (uint16_t)((g_uart_tail + 1U) % UART_RING_SIZE);
  return true;
}

static uint32_t button_task(void)
{
  if (g_btn_pending == 0U)
  {
    return 0U;
  }
  uint32_t t0 = perf_now();
  g_btn_pending = 0U;

  PROBE2_ON();
  uint32_t lat = perf_now() - g_btn_t_event;
  perf_add(&st_btn_latency, lat);

  platform_led_toggle(PLATFORM_LED_ALARM);
  g_inc_ctx.incident_count++;
  if (g_inc_ctx.seal == SEAL_ARMED)
  {
    g_inc_ctx.seal = SEAL_ALARM;
  }
  (void)servo_set_angle(&g_servo, incident_target_servo_deg(&g_inc_ctx));
  g_pending_log  = 1U;
  g_pending_type = INC_MANUAL_BTN;
  PROBE2_OFF();

  printf("EVT t_us=%lu name=btn_react lat_us=%lu\r\n",
         (unsigned long)perf_now_us64(),
         (unsigned long)perf_cycles_to_us(lat));
  return perf_now() - t0;
}

static uint32_t imu_task(uint32_t *next_due_cyc)
{
  uint32_t now = perf_now();
  uint32_t period_cyc = IMU_PERIOD_US * (SystemCoreClock / 1000000U);
  if ((int32_t)(now - *next_due_cyc) < 0)
  {
    return 0U;
  }
  *next_due_cyc = now + period_cyc;

  PROBE0_ON();
  uint32_t t0 = perf_now();
  perf_jitter_sample(&jt_imu, t0);

  if (mpu6050_read(&g_mpu, &g_last_imu) == BUS_OK)
  {
    incident_type_t inc = incident_eval_imu(&g_inc_ctx, &g_last_imu);
    if (inc != INC_NONE)
    {
      platform_led_set(PLATFORM_LED_ALARM, true);
      (void)servo_set_angle(&g_servo, incident_target_servo_deg(&g_inc_ctx));
      g_pending_log  = 1U;
      g_pending_type = inc;
    }
  }
  uint32_t elapsed = perf_now() - t0;
  PROBE0_OFF();
  perf_add(&st_imu, elapsed);
  return elapsed;
}

static uint32_t light_task(uint32_t *next_due_cyc)
{
  uint32_t now = perf_now();
  uint32_t period_cyc = LIGHT_PERIOD_US * (SystemCoreClock / 1000000U);
  if ((int32_t)(now - *next_due_cyc) < 0)
  {
    return 0U;
  }
  *next_due_cyc = now + period_cyc;

  uint32_t t0 = perf_now();
  if (light_sensor_read(&g_light, &g_last_light) == BUS_OK)
  {
    incident_type_t inc = incident_eval_light(&g_inc_ctx, &g_last_light);
    if (inc != INC_NONE)
    {
      platform_led_set(PLATFORM_LED_ALARM, true);
      (void)servo_set_angle(&g_servo, incident_target_servo_deg(&g_inc_ctx));
      g_pending_log  = 1U;
      g_pending_type = inc;
    }
  }
  uint32_t elapsed = perf_now() - t0;
  perf_add(&st_light, elapsed);
  return elapsed;
}

static uint32_t oled_task(uint32_t *next_due_cyc)
{
  if (g_scenario == SCENARIO_S1_IDLE)
  {
    return 0U;
  }
  uint32_t now = perf_now();
  uint32_t period_us  = (g_scenario == SCENARIO_S3_WORST) ? 150000U : OLED_PERIOD_US;
  uint32_t period_cyc = period_us * (SystemCoreClock / 1000000U);
  if ((int32_t)(now - *next_due_cyc) < 0)
  {
    return 0U;
  }
  *next_due_cyc = now + period_cyc;

  PROBE1_ON();
  uint32_t t0 = perf_now();
  char line[24];
  snprintf(line, sizeof(line), "%s %s",
           incident_mode_str(g_inc_ctx.mode),
           incident_seal_str(g_inc_ctx.seal));
  (void)ssd1306_draw_text_page(&g_oled, 0U, line);

  snprintf(line, sizeof(line), "INC:%lu N:%lu",
           (unsigned long)g_inc_ctx.incident_count,
           (unsigned long)mpu6050_accel_norm_mg(&g_last_imu));
  (void)ssd1306_draw_text_page(&g_oled, 1U, line);

  snprintf(line, sizeof(line), "LGT:%u%% SC:S%u",
           (unsigned int)g_last_light.percent,
           (unsigned int)g_scenario);
  (void)ssd1306_draw_text_page(&g_oled, 2U, line);

  uint32_t elapsed = perf_now() - t0;
  PROBE1_OFF();
  perf_add(&st_oled, elapsed);
  return elapsed;
}

static uint32_t sd_log_task(void)
{
  if (g_pending_log == 0U && g_scenario != SCENARIO_S3_WORST)
  {
    return 0U;
  }
  incident_type_t type = (g_pending_log != 0U) ? g_pending_type : INC_SHOCK;
  g_pending_log = 0U;

  PROBE1_ON();
  uint32_t t0 = perf_now();
  incident_record_t rec;
  incident_build_record(&g_inc_ctx, g_journal.head_seq, platform_get_tick_ms(),
                        type, &g_last_imu, g_last_light.raw, &rec);
  (void)journal_append(&g_journal, &rec);

  /* In worst-case S3, emulate 4-block burst flush + NAND program settle (super-loop bottleneck) */
  if (g_scenario == SCENARIO_S3_WORST)
  {
    for (uint8_t k = 0U; k < 3U; k++)
    {
      (void)journal_append(&g_journal, &rec);
    }
  }
  uint32_t elapsed = perf_now() - t0;
  PROBE1_OFF();
  perf_add(&st_sd_write, elapsed);
  return elapsed;
}

static uint32_t cli_task(char *buf, size_t buf_sz, size_t *len)
{
  uint8_t ch = 0U;
  if (!uart_ring_pop(&ch))
  {
    return 0U;
  }

  uint32_t t0 = perf_now();
  do
  {
    if (ch == '\r' || ch == '\n')
    {
      if (*len > 0U)
      {
        buf[*len] = '\0';
        handle_cli_cmd(buf);
        if (g_cmd_rx_cyc != 0U)
        {
          perf_add(&st_cmd_latency, perf_now() - g_cmd_rx_cyc);
          g_cmd_rx_cyc = 0U;
        }
        *len = 0U;
      }
    }
    else if (*len < (buf_sz - 1U))
    {
      buf[(*len)++] = (char)ch;
    }
  } while (uart_ring_pop(&ch));

  uint32_t elapsed = perf_now() - t0;
  perf_add(&st_cli, elapsed);
  return elapsed;
}

int main(void)
{
  /* Paint stack immediately before any heavy frames (LR3 §5.4) */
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

  /* Enable USART1 RXNE interrupt for non-blocking CLI ring buffer */
  __HAL_UART_ENABLE_IT(&huart1, UART_IT_RXNE);
  HAL_NVIC_SetPriority(USART1_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(USART1_IRQn);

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
  incident_ctx_init(&g_inc_ctx);
  journal_bind(&g_journal, &g_sd);

  uint32_t boot_t0 = perf_now();
  self_test_report_t rep;
  bool ok = self_test_run(&g_mpu, &g_oled, &g_sd, &g_light, &g_servo, &rep);
  uint32_t boot_us = perf_cycles_to_us(perf_now() - boot_t0);

  printf("\r\nBOOT app=incident_recorder arch=superloop lab=LR3 git=%s sysclk=%lu boot_us=%lu selftest=%s\r\n",
         GIT_REV, (unsigned long)HAL_RCC_GetSysClockFreq(),
         (unsigned long)boot_us, ok ? "PASS" : "FAIL");

  platform_led_set(PLATFORM_LED_ARM, ok);
  printf("=== BENCH S1 (6s) ===\r\n");
  handle_cli_cmd("SCENARIO S1");

  uint32_t next_imu   = perf_now();
  uint32_t next_light = perf_now();
  uint32_t next_oled  = perf_now();
  uint32_t bench_sec  = 0U;
  char     cli_buf[64];
  size_t   cli_len    = 0U;
  g_window_start      = perf_now();

  while (1)
  {
    uint32_t t_loop = perf_now();
    PROBE3_ON();

    g_busy_cycles += button_task();
    g_busy_cycles += imu_task(&next_imu);
    g_busy_cycles += light_task(&next_light);
    g_busy_cycles += oled_task(&next_oled);
    g_busy_cycles += sd_log_task();
    g_busy_cycles += cli_task(cli_buf, sizeof(cli_buf), &cli_len);

    PROBE3_OFF();
    perf_add(&st_loop, perf_now() - t_loop);

    uint32_t win = perf_now() - g_window_start;
    if (win >= SystemCoreClock)
    {
      g_last_load_pct = (uint32_t)(((uint64_t)g_busy_cycles * 100ULL) / win);
      g_busy_cycles   = 0U;
      g_window_start  = perf_now();
      platform_led_toggle(PLATFORM_LED_HEARTBEAT);

      bench_sec++;
      if (bench_sec == 6U)
      {
        printf("=== S1 RESULTS ===\r\n");
        handle_cli_cmd("STATS");
        handle_cli_cmd("MEM");
        printf("=== BENCH S2 (6s) ===\r\n");
        handle_cli_cmd("SCENARIO S2");
      }
      else if (bench_sec == 12U)
      {
        printf("=== S2 RESULTS ===\r\n");
        handle_cli_cmd("STATUS");
        handle_cli_cmd("STATS");
        handle_cli_cmd("FAULT I2C");
        handle_cli_cmd("LOG");
        printf("=== BENCH S3 (12s) - PRESS RED EVENT BUTTON NOW! ===\r\n");
        handle_cli_cmd("SCENARIO S3");
      }
      else if (bench_sec == 24U)
      {
        printf("=== S3 RESULTS ===\r\n");
        handle_cli_cmd("STATS");
        handle_cli_cmd("MEM");
        printf("=== BENCH DONE ===\r\n");
      }
    }
  }
}

static void reset_all_stats(void)
{
  perf_stat_reset(&st_imu);
  perf_stat_reset(&st_light);
  perf_stat_reset(&st_oled);
  perf_stat_reset(&st_sd_write);
  perf_stat_reset(&st_cli);
  perf_stat_reset(&st_loop);
  perf_stat_reset(&st_btn_latency);
  perf_stat_reset(&st_cmd_latency);
  perf_jitter_reset(&jt_imu, IMU_PERIOD_US);
  g_uart_overrun = 0U;
  g_busy_cycles  = 0U;
  g_window_start = perf_now();
}

static void print_stats(void)
{
  perf_print_stat(&st_imu);
  perf_print_stat(&st_light);
  perf_print_stat(&st_oled);
  perf_print_stat(&st_sd_write);
  perf_print_stat(&st_cli);
  perf_print_stat(&st_loop);
  perf_print_stat(&st_btn_latency);
  perf_print_stat(&st_cmd_latency);
  printf("JITTER task=imu n=%lu min_us=%ld max_us=%ld missed=%lu\r\n",
         (unsigned long)jt_imu.count,
         (long)(jt_imu.count ? jt_imu.jitter_min_us : 0),
         (long)(jt_imu.count ? jt_imu.jitter_max_us : 0),
         (unsigned long)jt_imu.missed);
  printf("UART overrun=%lu\r\n", (unsigned long)g_uart_overrun);
  printf("LOAD pct=%lu\r\n", (unsigned long)g_last_load_pct);
}

static void handle_cli_cmd(const char *cmd)
{
  if (strcmp(cmd, "STATUS") == 0)
  {
    printf("STATUS mode=%s seal=%s inc=%lu norm_mg=%lu light=%u sc=S%u\r\n",
           incident_mode_str(g_inc_ctx.mode),
           incident_seal_str(g_inc_ctx.seal),
           (unsigned long)g_inc_ctx.incident_count,
           (unsigned long)mpu6050_accel_norm_mg(&g_last_imu),
           (unsigned int)g_last_light.raw,
           (unsigned int)g_scenario);
  }
  else if (strcmp(cmd, "MODE CARGO") == 0)
  {
    incident_set_mode(&g_inc_ctx, REC_MODE_CARGO);
    printf("OK MODE=CARGO\r\n");
  }
  else if (strcmp(cmd, "MODE SITE") == 0)
  {
    incident_set_mode(&g_inc_ctx, REC_MODE_SITE);
    printf("OK MODE=SITE\r\n");
  }
  else if (strncmp(cmd, "SEAL ", 5U) == 0)
  {
    bool ok = incident_seal(&g_inc_ctx, cmd + 5);
    if (ok)
    {
      platform_led_set(PLATFORM_LED_ARM, true);
      platform_led_set(PLATFORM_LED_ALARM, false);
      (void)servo_set_angle(&g_servo, incident_target_servo_deg(&g_inc_ctx));
    }
    printf("%s SEAL=%s\r\n", ok ? "OK" : "ERR", incident_seal_str(g_inc_ctx.seal));
  }
  else if (strncmp(cmd, "UNSEAL ", 7U) == 0)
  {
    bool ok = incident_unseal(&g_inc_ctx, cmd + 7);
    if (ok)
    {
      platform_led_set(PLATFORM_LED_ARM, false);
      platform_led_set(PLATFORM_LED_ALARM, false);
      (void)servo_set_angle(&g_servo, incident_target_servo_deg(&g_inc_ctx));
    }
    printf("%s SEAL=%s\r\n", ok ? "OK" : "ERR", incident_seal_str(g_inc_ctx.seal));
  }
  else if (strcmp(cmd, "LOG") == 0)
  {
    uint32_t valid = journal_scan_integrity(&g_journal);
    printf("LOG valid=%lu crc_err=%lu head=%lu\r\n",
           (unsigned long)valid,
           (unsigned long)g_journal.crc_errors,
           (unsigned long)g_journal.head_seq);
  }
  else if (strcmp(cmd, "CLEAR") == 0)
  {
    g_inc_ctx.incident_count = 0U;
    g_journal.head_seq       = 0U;
    g_journal.valid_count    = 0U;
    printf("OK CLEAR\r\n");
  }
  else if (strcmp(cmd, "SELFTEST") == 0)
  {
    self_test_report_t rep;
    bool ok = self_test_run(&g_mpu, &g_oled, &g_sd, &g_light, &g_servo, &rep);
    printf("SELFTEST summary=%s mpu=%u oled=%u sd=%u light=%u servo=%u\r\n",
           ok ? "PASS" : "FAIL",
           rep.mpu_ok, rep.oled_ok, rep.sd_ok, rep.light_ok, rep.servo_ok);
  }
  else if (strcmp(cmd, "STATS") == 0)
  {
    print_stats();
  }
  else if (strcmp(cmd, "MEM") == 0)
  {
    printf("STACK used=%lu reserved=%lu\r\n",
           (unsigned long)stack_used_bytes(),
           (unsigned long)stack_reserved_bytes());
    heap_report();
  }
  else if (strcmp(cmd, "RESET_STATS") == 0)
  {
    reset_all_stats();
    printf("OK RESET_STATS\r\n");
  }
  else if (strcmp(cmd, "SCENARIO S1") == 0)
  {
    g_scenario = SCENARIO_S1_IDLE;
    reset_all_stats();
    printf("OK SCENARIO=S1\r\n");
  }
  else if (strcmp(cmd, "SCENARIO S2") == 0)
  {
    g_scenario = SCENARIO_S2_NOMINAL;
    reset_all_stats();
    printf("OK SCENARIO=S2\r\n");
  }
  else if (strcmp(cmd, "SCENARIO S3") == 0)
  {
    g_scenario = SCENARIO_S3_WORST;
    reset_all_stats();
    printf("OK SCENARIO=S3\r\n");
  }
  else if (strcmp(cmd, "FAULT I2C") == 0)
  {
    uint32_t t0 = perf_now();
    bus_status_t st = self_test_trigger_i2c_nack_anomaly(platform_get_i2c1());
    printf("FAULT iface=I2C st=%d block_us=%lu\r\n",
           (int)st, (unsigned long)perf_cycles_to_us(perf_now() - t0));
  }
  else
  {
    printf("ERR unknown_cmd=%s\r\n", cmd);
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
