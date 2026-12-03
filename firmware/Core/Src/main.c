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

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "stream_buffer.h"

#ifndef GIT_REV
#define GIT_REV "dev"
#endif

#define IMU_PERIOD_MS   10U
#define IMU_PERIOD_US   10000U
#define OLED_PERIOD_MS  500U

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

/* Device & App objects (reused unchanged from LR2-LR3) */
static mpu6050_t      g_mpu;
static ssd1306_t      g_oled;
static sd_spi_t       g_sd;
static light_sensor_t g_light;
static servo_t        g_servo;
static incident_ctx_t g_inc_ctx;
static journal_t      g_journal;

static mpu6050_data_t g_last_imu;
static light_sample_t g_last_light;
static volatile scenario_t g_scenario        = SCENARIO_S2_NOMINAL;
static volatile uint8_t    g_use_sem_no_pi   = 0U; /* For §7.2.1 priority inversion test */

/* FreeRTOS handles */
static TaskHandle_t         hEventTask  = NULL;
static QueueHandle_t        qLog        = NULL;
static SemaphoreHandle_t    i2cMutex    = NULL;
static SemaphoreHandle_t    i2cBinSem   = NULL;
static SemaphoreHandle_t    uartMutex   = NULL;
static StreamBufferHandle_t sbUartRx    = NULL;

/* Performance metrics (identical format to LR3 + OS-specific metrics) */
static volatile uint32_t g_btn_t_event   = 0U;
static volatile uint32_t g_cmd_rx_cyc    = 0U;
static volatile uint32_t g_uart_overrun  = 0U;
static volatile uint32_t g_qlog_dropped  = 0U;
static volatile uint32_t g_i2c_timeouts  = 0U;

static perf_stat_t   st_imu         = { .name = "imu" };
static perf_stat_t   st_oled        = { .name = "oled" };
static perf_stat_t   st_sd_write    = { .name = "sd_write" };
static perf_stat_t   st_btn_latency = { .name = "btn_latency" };
static perf_stat_t   st_cmd_latency = { .name = "cmd_latency" };
static perf_stat_t   st_i2c_wait    = { .name = "i2c_wait" };
static perf_stat_t   st_tick_hook   = { .name = "tick_hook" };
static perf_jitter_t jt_imu;

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static HAL_StatusTypeDef MX_USART1_UART_Init(void);
static HAL_StatusTypeDef MX_I2C1_Init(void);
static HAL_StatusTypeDef MX_SPI1_Init(void);
static HAL_StatusTypeDef MX_ADC1_Init(void);
static HAL_StatusTypeDef MX_TIM2_Init(void);
static void reset_all_stats(void);

/* ---- FreeRTOS hooks & trace ---- */
static void raw_uart_puts(const char *s)
{
  while (*s != '\0')
  {
    while ((USART1->SR & USART_SR_TXE) == 0U) {}
    USART1->DR = (uint8_t)(*s++);
  }
}

void rtos_trace_switch_in(uint32_t prio)
{
  /* Output current task priority (0..7) on PROBE0/PROBE1/PROBE2 for logic analyzer chronology */
  if ((prio & 1U) != 0U) { PROBE0_ON(); } else { PROBE0_OFF(); }
  if ((prio & 2U) != 0U) { PROBE1_ON(); } else { PROBE1_OFF(); }
  if ((prio & 4U) != 0U) { PROBE2_ON(); } else { PROBE2_OFF(); }
}

void rtos_assert_failed(const char *file, int line)
{
  SysTick->CTRL = 0U;
  __disable_irq();
  raw_uart_puts("\r\nASSERT ");
  char num[12];
  int i = 0;
  int v = line;
  if (v <= 0)
  {
    num[i++] = '0';
  }
  else
  {
    while (v > 0 && i < 10)
    {
      num[i++] = (char)('0' + (v % 10));
      v /= 10;
    }
  }
  while (i > 0)
  {
    while ((USART1->SR & USART_SR_TXE) == 0U) {}
    USART1->DR = (uint8_t)num[--i];
  }
  raw_uart_puts(" ");
  raw_uart_puts(file ? file : "?");
  raw_uart_puts("\r\n");
  for (;;) {}
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
  (void)xTask;
  taskDISABLE_INTERRUPTS();
  printf("FATAL stack overflow in %s\r\n", pcTaskName);
  for (;;) {}
}

void vApplicationMallocFailedHook(void)
{
  taskDISABLE_INTERRUPTS();
  printf("FATAL FreeRTOS heap exhausted\r\n");
  for (;;) {}
}

static volatile uint8_t g_bench_started = 0U;

static void raw_uart_hex(uint32_t v)
{
  static const char hex[16] = "0123456789ABCDEF";
  for (int i = 28; i >= 0; i -= 4)
  {
    while ((USART1->SR & USART_SR_TXE) == 0U) {}
    USART1->DR = (uint8_t)hex[(v >> i) & 0xFU];
  }
}

void vApplicationTickHook(void)
{
  static uint32_t s_tk = 0U;
  uint32_t t0 = perf_now();
  PROBE3_ON();
  PROBE3_OFF();
  perf_add(&st_tick_hook, perf_now() - t0);
  s_tk++;
  if ((s_tk == 1000U) && (g_bench_started == 0U))
  {
    uint32_t psp = __get_PSP();
    const volatile uint32_t *f = (const volatile uint32_t *)psp;
    raw_uart_puts("\r\nSTALL task=");
    raw_uart_puts(pcTaskGetName(NULL));
    raw_uart_puts(" psp=");
    raw_uart_hex(psp);
    raw_uart_puts(" pc=");
    raw_uart_hex(f[6]);
    raw_uart_puts(" lr=");
    raw_uart_hex(f[5]);
    raw_uart_puts("\r\n");
  }
}

void vApplicationGetIdleTaskMemory(StaticTask_t **ppxIdleTaskTCBBuffer,
                                   StackType_t **ppxIdleTaskStackBuffer,
                                   configSTACK_DEPTH_TYPE *pulIdleTaskStackSize)
{
  static StaticTask_t s_idle_tcb;
  static StackType_t  s_idle_stk[configMINIMAL_STACK_SIZE];
  *ppxIdleTaskTCBBuffer   = &s_idle_tcb;
  *ppxIdleTaskStackBuffer = s_idle_stk;
  *pulIdleTaskStackSize   = configMINIMAL_STACK_SIZE;
}

/* ---- Shared I2C1 lock helper (mutex vs binary semaphore for priority inversion test) ---- */
static BaseType_t i2c_lock(TickType_t wait_ticks)
{
  uint32_t t0 = perf_now();
  SemaphoreHandle_t lock = (g_use_sem_no_pi != 0U) ? i2cBinSem : i2cMutex;
  BaseType_t ok = xSemaphoreTake(lock, wait_ticks);
  perf_add(&st_i2c_wait, perf_now() - t0);
  return ok;
}

static void i2c_unlock(void)
{
  SemaphoreHandle_t lock = (g_use_sem_no_pi != 0U) ? i2cBinSem : i2cMutex;
  (void)xSemaphoreGive(lock);
}

/* ---- ISRs: minimal work, FromISR API only ---- */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == BTN_EVENT_Pin && hEventTask != NULL)
  {
    BaseType_t woken = pdFALSE;
    g_btn_t_event = perf_now();
    vTaskNotifyGiveFromISR(hEventTask, &woken);
    portYIELD_FROM_ISR(woken);
  }
}

void app_uart_rx_isr(uint8_t byte)
{
  if (sbUartRx == NULL)
  {
    return;
  }
  BaseType_t woken = pdFALSE;
  if (byte == '\n' || byte == '\r')
  {
    g_cmd_rx_cyc = perf_now();
  }
  if (xStreamBufferSendFromISR(sbUartRx, &byte, 1U, &woken) == 0U)
  {
    g_uart_overrun++;
  }
  portYIELD_FROM_ISR(woken);
}

/* ---- Tasks ---- */
static void vEventTask(void *arg)
{
  (void)arg;
  for (;;)
  {
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    uint32_t lat = perf_now() - g_btn_t_event;
    perf_add(&st_btn_latency, lat);

    platform_led_toggle(PLATFORM_LED_ALARM);
    g_inc_ctx.incident_count++;
    if (g_inc_ctx.seal == SEAL_ARMED)
    {
      g_inc_ctx.seal = SEAL_ALARM;
    }
    (void)servo_set_angle(&g_servo, incident_target_servo_deg(&g_inc_ctx));

    incident_record_t rec;
    incident_build_record(&g_inc_ctx, g_inc_ctx.incident_count, platform_get_tick_ms(),
                          INC_MANUAL_BTN, &g_last_imu, g_last_light.raw, &rec);
    if (xQueueSend(qLog, &rec, pdMS_TO_TICKS(5U)) != pdTRUE)
    {
      g_qlog_dropped++;
    }

    if (xSemaphoreTake(uartMutex, pdMS_TO_TICKS(20U)) == pdTRUE)
    {
      printf("EVT t_us=%lu name=btn_react lat_us=%lu\r\n",
             (unsigned long)perf_now_us64(),
             (unsigned long)perf_cycles_to_us(lat));
      (void)xSemaphoreGive(uartMutex);
    }
  }
}

static void vSensorTask(void *arg)
{
  (void)arg;
  TickType_t last_wake = xTaskGetTickCount();
  uint32_t   light_div = 0U;

  for (;;)
  {
    /* On Wokwi I2C1, mpu6050_read() takes ~20 ms (> 10 ms period). Resync last_wake
     * on overrun so vSensorTask always leaves slack for lower-priority tasks. */
    if ((int32_t)(xTaskGetTickCount() - last_wake) >= (int32_t)pdMS_TO_TICKS(IMU_PERIOD_MS))
    {
      last_wake = xTaskGetTickCount();
    }
    vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(IMU_PERIOD_MS));

    uint32_t t0 = perf_now();
    perf_jitter_sample(&jt_imu, t0);

    if (i2c_lock(pdMS_TO_TICKS(5U)) == pdTRUE)
    {
      if (mpu6050_read(&g_mpu, &g_last_imu) == BUS_OK)
      {
        incident_type_t inc = incident_eval_imu(&g_inc_ctx, &g_last_imu);
        if (inc != INC_NONE)
        {
          platform_led_set(PLATFORM_LED_ALARM, true);
          (void)servo_set_angle(&g_servo, incident_target_servo_deg(&g_inc_ctx));
          incident_record_t rec;
          incident_build_record(&g_inc_ctx, g_inc_ctx.incident_count, platform_get_tick_ms(),
                                inc, &g_last_imu, g_last_light.raw, &rec);
          if (xQueueSend(qLog, &rec, 0U) != pdTRUE)
          {
            g_qlog_dropped++;
          }
        }
      }
      i2c_unlock();
    }
    else
    {
      g_i2c_timeouts++;
    }

    /* Every 10th tick (100 ms): read ADC light sensor */
    if (++light_div >= 10U)
    {
      light_div = 0U;
      if (light_sensor_read(&g_light, &g_last_light) == BUS_OK)
      {
        incident_type_t inc = incident_eval_light(&g_inc_ctx, &g_last_light);
        if (inc != INC_NONE)
        {
          platform_led_set(PLATFORM_LED_ALARM, true);
          (void)servo_set_angle(&g_servo, incident_target_servo_deg(&g_inc_ctx));
          incident_record_t rec;
          incident_build_record(&g_inc_ctx, g_inc_ctx.incident_count, platform_get_tick_ms(),
                                inc, &g_last_imu, g_last_light.raw, &rec);
          if (xQueueSend(qLog, &rec, 0U) != pdTRUE)
          {
            g_qlog_dropped++;
          }
        }
      }
    }

    perf_add(&st_imu, perf_now() - t0);
  }
}

static void vLoggerTask(void *arg)
{
  (void)arg;
  incident_record_t rec;

  for (;;)
  {
    TickType_t wait = (g_scenario == SCENARIO_S3_WORST) ? pdMS_TO_TICKS(50U) : portMAX_DELAY;
    BaseType_t got  = xQueueReceive(qLog, &rec, wait);
    if (got == pdTRUE || g_scenario == SCENARIO_S3_WORST)
    {
      if (got != pdTRUE)
      {
        incident_build_record(&g_inc_ctx, g_journal.head_seq, platform_get_tick_ms(),
                              INC_SHOCK, &g_last_imu, g_last_light.raw, &rec);
      }
      uint32_t t0 = perf_now();
      (void)journal_append(&g_journal, &rec);
      if (g_scenario == SCENARIO_S3_WORST)
      {
        for (uint8_t k = 0U; k < 3U; k++)
        {
          (void)journal_append(&g_journal, &rec);
        }
      }
      perf_add(&st_sd_write, perf_now() - t0);
    }
  }
}

static void vOledTask(void *arg)
{
  (void)arg;
  char line[24];

  for (;;)
  {
    uint32_t period = (g_scenario == SCENARIO_S3_WORST) ? 150U : OLED_PERIOD_MS;
    vTaskDelay(pdMS_TO_TICKS(period));
    platform_led_toggle(PLATFORM_LED_HEARTBEAT);

    if (g_scenario == SCENARIO_S1_IDLE)
    {
      continue;
    }

    uint32_t t0 = perf_now();
    /* Acquire I2C1 lock per page so vSensorTask (prio 4) is never blocked for full screen */
    for (uint8_t page = 0U; page < 3U; page++)
    {
      if (page == 0U)
      {
        snprintf(line, sizeof(line), "%s %s",
                 incident_mode_str(g_inc_ctx.mode),
                 incident_seal_str(g_inc_ctx.seal));
      }
      else if (page == 1U)
      {
        snprintf(line, sizeof(line), "INC:%lu N:%lu",
                 (unsigned long)g_inc_ctx.incident_count,
                 (unsigned long)mpu6050_accel_norm_mg(&g_last_imu));
      }
      else
      {
        snprintf(line, sizeof(line), "LGT:%u%% RTOS:S%u",
                 (unsigned int)g_last_light.percent,
                 (unsigned int)g_scenario);
      }

      if (i2c_lock(pdMS_TO_TICKS(50U)) == pdTRUE)
      {
        (void)ssd1306_draw_text_page(&g_oled, page, line);
        i2c_unlock();
      }
    }
    perf_add(&st_oled, perf_now() - t0);
  }
}

static void print_stats_locked(void)
{
  perf_print_stat(&st_imu);
  perf_print_stat(&st_oled);
  perf_print_stat(&st_sd_write);
  perf_print_stat(&st_btn_latency);
  perf_print_stat(&st_cmd_latency);
  perf_print_stat(&st_i2c_wait);
  perf_print_stat(&st_tick_hook);
  printf("JITTER task=imu n=%lu min_us=%ld max_us=%ld missed=%lu\r\n",
         (unsigned long)jt_imu.count,
         (long)(jt_imu.count ? jt_imu.jitter_min_us : 0),
         (long)(jt_imu.count ? jt_imu.jitter_max_us : 0),
         (unsigned long)jt_imu.missed);
  printf("UART overrun=%lu qlog_drop=%lu i2c_to=%lu\r\n",
         (unsigned long)g_uart_overrun,
         (unsigned long)g_qlog_dropped,
         (unsigned long)g_i2c_timeouts);
}

static void handle_cli_cmd(const char *cmd)
{
  if (xSemaphoreTake(uartMutex, pdMS_TO_TICKS(100U)) != pdTRUE)
  {
    return;
  }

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
           (unsigned long)valid, (unsigned long)g_journal.crc_errors,
           (unsigned long)g_journal.head_seq);
  }
  else if (strcmp(cmd, "CLEAR") == 0)
  {
    g_inc_ctx.incident_count = 0U;
    g_journal.head_seq       = 0U;
    g_journal.valid_count    = 0U;
    printf("OK CLEAR\r\n");
  }
  else if (strcmp(cmd, "STATS") == 0)
  {
    print_stats_locked();
  }
  else if (strcmp(cmd, "TASKS") == 0)
  {
    static char s_stats_buf[384];
    vTaskGetRunTimeStats(s_stats_buf);
    printf("%s\r\n", s_stats_buf);
  }
  else if (strcmp(cmd, "STACK") == 0)
  {
    TaskStatus_t st[8];
    UBaseType_t  n = uxTaskGetSystemState(st, 8U, NULL);
    for (UBaseType_t i = 0U; i < n; i++)
    {
      printf("STACK task=%s free_min_words=%u\r\n",
             st[i].pcTaskName, (unsigned int)st[i].usStackHighWaterMark);
    }
    printf("STACK task=MSP used=%lu reserved=%lu\r\n",
           (unsigned long)stack_used_bytes(), (unsigned long)stack_reserved_bytes());
  }
  else if (strcmp(cmd, "MEM") == 0 || strcmp(cmd, "OSHEAP") == 0)
  {
    printf("HEAP free=%u min_ever_free=%u total=%u\r\n",
           (unsigned int)xPortGetFreeHeapSize(),
           (unsigned int)xPortGetMinimumEverFreeHeapSize(),
           (unsigned int)configTOTAL_HEAP_SIZE);
    printf("STACK used=%lu reserved=%lu\r\n",
           (unsigned long)stack_used_bytes(), (unsigned long)stack_reserved_bytes());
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
  else if (strcmp(cmd, "OS_TEST PRIO_INV") == 0)
  {
    g_use_sem_no_pi ^= 1U;
    perf_stat_reset(&st_i2c_wait);
    printf("OK PRIO_INV mode=%s\r\n",
           g_use_sem_no_pi ? "BINARY_SEM_NO_PI" : "MUTEX_WITH_PI");
  }
  else if (strcmp(cmd, "OS_TEST QFULL") == 0)
  {
    incident_record_t dummy = { .magic = INCIDENT_MAGIC };
    uint32_t dropped = 0U;
    for (uint32_t i = 0U; i < 32U; i++)
    {
      if (xQueueSend(qLog, &dummy, 0U) != pdTRUE)
      {
        dropped++;
      }
    }
    g_qlog_dropped += dropped;
    printf("OS_TEST QFULL sent=32 dropped=%lu\r\n", (unsigned long)dropped);
  }
  else if (strcmp(cmd, "OS_TEST STARVE") == 0)
  {
    /* Controlled 500 ms busy burn at prio 3 to demonstrate starvation of prio 1-2 & IDLE */
    uint32_t t0 = perf_now();
    while (perf_cycles_to_us(perf_now() - t0) < 500000U) {}
    printf("OS_TEST STARVE burn_ms=500 done\r\n");
  }
  else if (strcmp(cmd, "FAULT I2C") == 0)
  {
    uint32_t t0 = perf_now();
    bus_status_t st = BUS_ERR_TIMEOUT;
    if (i2c_lock(pdMS_TO_TICKS(50U)) == pdTRUE)
    {
      st = self_test_trigger_i2c_nack_anomaly(platform_get_i2c1());
      i2c_unlock();
    }
    printf("FAULT iface=I2C st=%d block_us=%lu\r\n",
           (int)st, (unsigned long)perf_cycles_to_us(perf_now() - t0));
  }
  else
  {
    printf("ERR unknown_cmd=%s\r\n", cmd);
  }

  (void)xSemaphoreGive(uartMutex);
}

static void bench_banner(const char *s)
{
  if (xSemaphoreTake(uartMutex, pdMS_TO_TICKS(100U)) == pdTRUE)
  {
    printf("%s", s);
    g_bench_started = 1U;
    (void)xSemaphoreGive(uartMutex);
  }
}

static void vCmdTask(void *arg)
{
  (void)arg;
  char       line[64];
  size_t     len        = 0U;
  uint8_t    bench_step = 0U;
  TickType_t bench_t0   = xTaskGetTickCount();

  for (;;)
  {
    uint8_t c = 0U;
    if (xStreamBufferReceive(sbUartRx, &c, 1U, pdMS_TO_TICKS(250U)) == 1U)
    {
      if (c == '\r' || c == '\n')
      {
        if (len > 0U)
        {
          line[len] = '\0';
          handle_cli_cmd(line);
          if (g_cmd_rx_cyc != 0U)
          {
            perf_add(&st_cmd_latency, perf_now() - g_cmd_rx_cyc);
            g_cmd_rx_cyc = 0U;
          }
          len = 0U;
        }
      }
      else if (len < (sizeof(line) - 1U))
      {
        line[len++] = (char)c;
      }
    }

    TickType_t elapsed = xTaskGetTickCount() - bench_t0;
    if (bench_step == 0U && elapsed >= pdMS_TO_TICKS(200U))
    {
      bench_banner("=== BENCH S1 (6s) ===\r\n");
      handle_cli_cmd("SCENARIO S1");
      bench_t0   = xTaskGetTickCount();
      bench_step = 1U;
    }
    else if (bench_step == 1U && elapsed >= pdMS_TO_TICKS(6000U))
    {
      bench_banner("=== S1 RESULTS ===\r\n");
      handle_cli_cmd("STATS");
      handle_cli_cmd("MEM");
      handle_cli_cmd("TASKS");
      handle_cli_cmd("STACK");
      bench_banner("=== BENCH S2 (6s) ===\r\n");
      handle_cli_cmd("SCENARIO S2");
      bench_t0   = xTaskGetTickCount();
      bench_step = 2U;
    }
    else if (bench_step == 2U && elapsed >= pdMS_TO_TICKS(6000U))
    {
      bench_banner("=== S2 RESULTS ===\r\n");
      handle_cli_cmd("STATUS");
      handle_cli_cmd("STATS");
      handle_cli_cmd("FAULT I2C");
      handle_cli_cmd("LOG");
      bench_banner("=== BENCH S3 (12s) - PRESS RED EVENT BUTTON NOW! ===\r\n");
      handle_cli_cmd("SCENARIO S3");
      bench_t0   = xTaskGetTickCount();
      bench_step = 3U;
    }
    else if (bench_step == 3U && elapsed >= pdMS_TO_TICKS(12000U))
    {
      bench_banner("=== S3 RESULTS ===\r\n");
      handle_cli_cmd("STATS");
      handle_cli_cmd("MEM");
      handle_cli_cmd("TASKS");
      handle_cli_cmd("STACK");
      bench_banner("=== BENCH OS_TEST PRIO_INV (4s) ===\r\n");
      handle_cli_cmd("OS_TEST PRIO_INV");
      bench_t0   = xTaskGetTickCount();
      bench_step = 4U;
    }
    else if (bench_step == 4U && elapsed >= pdMS_TO_TICKS(4000U))
    {
      bench_banner("=== PRIO_INV RESULTS ===\r\n");
      handle_cli_cmd("STATS");
      handle_cli_cmd("OS_TEST PRIO_INV");
      handle_cli_cmd("OS_TEST QFULL");
      bench_banner("=== BENCH DONE ===\r\n");
      bench_step = 5U;
    }
  }
}

static void reset_all_stats(void)
{
  perf_stat_reset(&st_imu);
  perf_stat_reset(&st_oled);
  perf_stat_reset(&st_sd_write);
  perf_stat_reset(&st_btn_latency);
  perf_stat_reset(&st_cmd_latency);
  perf_stat_reset(&st_i2c_wait);
  perf_stat_reset(&st_tick_hook);
  perf_jitter_reset(&jt_imu, IMU_PERIOD_US);
  g_uart_overrun = 0U;
  g_qlog_dropped = 0U;
  g_i2c_timeouts = 0U;
}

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

  __HAL_UART_ENABLE_IT(&huart1, UART_IT_RXNE);
  HAL_NVIC_SetPriority(USART1_IRQn, configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY, 0);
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

  printf("\r\nBOOT app=incident_recorder arch=freertos lab=LR4 git=%s sysclk=%lu boot_us=%lu selftest=%s\r\n",
         GIT_REV, (unsigned long)HAL_RCC_GetSysClockFreq(),
         (unsigned long)boot_us, ok ? "PASS" : "FAIL");

  platform_led_set(PLATFORM_LED_ARM, ok);
  reset_all_stats();

  qLog      = xQueueCreate(16U, sizeof(incident_record_t));
  i2cMutex  = xSemaphoreCreateMutex();
  i2cBinSem = xSemaphoreCreateBinary();
  uartMutex = xSemaphoreCreateMutex();
  sbUartRx  = xStreamBufferCreate(128U, 1U);
  configASSERT(qLog && i2cMutex && i2cBinSem && uartMutex && sbUartRx);
  (void)xSemaphoreGive(i2cBinSem);

  configASSERT(xTaskCreate(vEventTask,  "event",  224U, NULL, 5U, &hEventTask) == pdPASS);
  configASSERT(xTaskCreate(vSensorTask, "sensor", 224U, NULL, 4U, NULL)        == pdPASS);
  configASSERT(xTaskCreate(vCmdTask,    "cmd",    384U, NULL, 3U, NULL)        == pdPASS);
  configASSERT(xTaskCreate(vLoggerTask, "logger", 256U, NULL, 2U, NULL)        == pdPASS);
  configASSERT(xTaskCreate(vOledTask,   "oled",   256U, NULL, 1U, NULL)        == pdPASS);

  /* Enable EXTI0 (lowest priority) as software-triggered PendSV trampoline for Wokwi,
   * and clear any boot-time EXTI12/NVIC latch before enabling BTN_EVENT interrupt. */
  EXTI->IMR |= EXTI_IMR_MR0;
  EXTI->PR   = EXTI_PR_PR0;
  HAL_NVIC_ClearPendingIRQ(EXTI0_IRQn);
  HAL_NVIC_SetPriority(EXTI0_IRQn, configLIBRARY_LOWEST_INTERRUPT_PRIORITY, 0);
  HAL_NVIC_EnableIRQ(EXTI0_IRQn);

  __HAL_GPIO_EXTI_CLEAR_IT(BTN_EVENT_Pin);
  HAL_NVIC_ClearPendingIRQ(EXTI15_10_IRQn);
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  vTaskStartScheduler();
  for (;;) {}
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
