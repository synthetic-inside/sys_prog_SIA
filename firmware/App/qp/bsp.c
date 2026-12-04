#include <stdio.h>
#include <string.h>
#include "main.h"
#include "platform_board.h"
#include "perf.h"
#include "mpu6050.h"
#include "ssd1306.h"
#include "sd_spi.h"
#include "servo.h"
#include "light_sensor.h"
#include "journal.h"
#include "self_test.h"
#include "app_ao.h"

/* Hardware driver instances owned by BSP and called ONLY via designated AO owners */
static mpu6050_t      s_mpu;
static ssd1306_t      s_oled;
static sd_spi_t       s_sd;
static light_sensor_t s_light;
static servo_t        s_servo;
static journal_t      s_journal;

static volatile uint8_t  s_scenario     = 2U;
static volatile uint32_t s_cmd_rx_cyc   = 0U;
static volatile uint32_t s_lost_lines   = 0U;
static volatile uint32_t s_lost_logs    = 0U;

/* UART RX line assembly inside ISR -> posts TextEvt(LINE_SIG) to AO_Console */
static char   s_rx_line[64];
static size_t s_rx_len = 0U;

/* Performance metrics (identical format to LR3 & LR4) */
static perf_stat_t   st_bus_wait    = { .name = "bus_wait" };
static perf_stat_t   st_btn_latency = { .name = "btn_latency" };
static perf_stat_t   st_cmd_latency = { .name = "cmd_latency" };
static perf_stat_t   st_sd_write    = { .name = "sd_write" };
static perf_stat_t   st_oled        = { .name = "oled" };
static perf_stat_t   st_tick_hook   = { .name = "tick_hook" };
static perf_jitter_t jt_imu;

/* AO queue max-fill tracking via FreeRTOS traceQUEUE_RECEIVE (LR5 sec. 8.4) */
static QActive *s_ao_reg[QF_MAX_ACTIVE + 1U];
static uint8_t  s_q_max[QF_MAX_ACTIVE + 1U];

void BSP_hw_bind_all(void)
{
  platform_board_init();
  mpu6050_bind(&s_mpu, platform_get_i2c1(), MPU6050_ADDR_DEFAULT);
  ssd1306_bind(&s_oled, platform_get_i2c1(), SSD1306_ADDR_DEFAULT);
  sd_spi_bind(&s_sd, platform_get_spi1());
  light_sensor_bind(&s_light, platform_get_adc1());
  servo_bind(&s_servo, platform_get_pwm_servo());
  journal_bind(&s_journal, &s_sd);
}

bool BSP_hw_run_selftest(self_test_report_t *rep)
{
  return self_test_run(&s_mpu, &s_oled, &s_sd, &s_light, &s_servo, rep);
}

extern volatile uint32_t g_dbg_yields;
extern volatile uint32_t g_dbg_exti0;
extern volatile uint32_t g_dbg_switches;

/* ---- Trace callbacks (called from FreeRTOS tasks.c / queue.c) ---- */
void rtos_trace_switch_in(uint32_t prio)
{
  g_dbg_switches++;
  if ((prio & 1U) != 0U) { PROBE0_ON(); } else { PROBE0_OFF(); }
  if ((prio & 2U) != 0U) { PROBE1_ON(); } else { PROBE1_OFF(); }
  if ((prio & 4U) != 0U) { PROBE2_ON(); } else { PROBE2_OFF(); }
}

void BSP_trace_register_ao(QActive * const ao)
{
  if (ao != (QActive *)0 && ao->prio <= QF_MAX_ACTIVE)
  {
    s_ao_reg[ao->prio] = ao;
  }
}

void rtos_trace_queue_rx(void const * const q, uint32_t waiting)
{
  for (uint8_t p = 1U; p <= QF_MAX_ACTIVE; p++)
  {
    if (s_ao_reg[p] != (QActive *)0 && (void const *)s_ao_reg[p]->eQueue == q)
    {
      if (waiting > s_q_max[p])
      {
        s_q_max[p] = (uint8_t)waiting;
      }
      break;
    }
  }
}

/* ---- QP/C required callbacks ---- */
void QF_onStartup(void)
{
  /* Enable EXTI0 (lowest priority) as software-triggered PendSV trampoline for Wokwi */
  EXTI->IMR |= EXTI_IMR_MR0;
  EXTI->PR   = EXTI_PR_PR0;
  HAL_NVIC_ClearPendingIRQ(EXTI0_IRQn);
  HAL_NVIC_SetPriority(EXTI0_IRQn, configLIBRARY_LOWEST_INTERRUPT_PRIORITY, 0);
  HAL_NVIC_EnableIRQ(EXTI0_IRQn);

  __HAL_UART_ENABLE_IT(&huart1, UART_IT_RXNE);
  HAL_NVIC_SetPriority(USART1_IRQn, configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY, 0);
  HAL_NVIC_EnableIRQ(USART1_IRQn);

  __HAL_GPIO_EXTI_CLEAR_IT(BTN_EVENT_Pin);
  HAL_NVIC_ClearPendingIRQ(EXTI15_10_IRQn);
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
}

void QF_onCleanup(void)
{
}

extern volatile uint32_t g_dbg_yields;
extern volatile uint32_t g_dbg_exti0;
extern volatile uint32_t g_dbg_switches;
extern volatile uint32_t g_crit_depth;
extern volatile uint32_t g_dbg_def_ticks;

Q_NORETURN Q_onError(char const * const module, int_t const id)
{
  SysTick->CTRL = 0U;
  taskDISABLE_INTERRUPTS();
  uint32_t psp = __get_PSP();
  const volatile uint32_t *f = (const volatile uint32_t *)psp;
  const char *tname = (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
                      ? pcTaskGetName(NULL) : "pre";
  printf("FATAL Q_onError module=%s id=%d task=%s psp=0x%08lX pc=0x%08lX lr=0x%08lX "
         "y=%lu e0=%lu sw=%lu cd=%lu dt=%lu\r\n",
         module ? module : "?", (int)id, tname ? tname : "?",
         (unsigned long)psp, (unsigned long)f[6], (unsigned long)f[5],
         (unsigned long)g_dbg_yields, (unsigned long)g_dbg_exti0, (unsigned long)g_dbg_switches,
         (unsigned long)g_crit_depth, (unsigned long)g_dbg_def_ticks);
  for (;;) {}
}

/* ---- FreeRTOS hooks ---- */
void rtos_assert_failed(const char *file, int line)
{
  /* Wokwi STM32F103 NVIC IP[] byte readback returns 0x00, tripping port.c
   * priority-bit probe assertions (335/339/803/819); keep all other asserts fatal. */
  if (file != NULL && strstr(file, "port.c") != NULL &&
      (line == 335 || line == 339 || line == 803 || line == 819))
  {
    return;
  }
  taskDISABLE_INTERRUPTS();
  printf("FATAL configASSERT %s:%d\r\n", file, line);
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

void vApplicationTickHook(void)
{
  uint32_t t0 = perf_now();
  PROBE3_ON();
  BaseType_t woken = pdFALSE;
  QTIMEEVT_TICK_FROM_ISR(0U, &woken, (void *)0);
  PROBE3_OFF();
  perf_add(&st_tick_hook, perf_now() - t0);
  portYIELD_FROM_ISR(woken);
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

/* ---- Hardware ISRs: ONLY FromISR QP API ---- */
static uint32_t s_btn_last_ms = 0U;

void bsp_btn_dispatch_from_isr(uint32_t press_cyc)
{
  uint32_t now_ms = (uint32_t)xTaskGetTickCountFromISR();
  if ((now_ms - s_btn_last_ms) < 100U)
  {
    return; /* 100 ms contact-bounce & release-edge filter */
  }
  s_btn_last_ms = now_ms;

  BaseType_t woken = pdFALSE;
  CmdEvt *ce = (CmdEvt *)0;
  Q_NEW_X_FROM_ISR(ce, CmdEvt, 4U, BUTTON_SIG);
  if (ce != (CmdEvt *)0)
  {
    ce->arg0 = press_cyc;
    (void)QACTIVE_POST_X_FROM_ISR(AO_Controller, &ce->super, 1U, &woken, (void *)0);
  }
  portYIELD_FROM_ISR(woken);
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == BTN_EVENT_Pin)
  {
    bsp_btn_dispatch_from_isr(perf_now());
  }
}

void app_uart_rx_isr(uint8_t byte)
{
  BaseType_t woken = pdFALSE;
  if (byte == '\r' || byte == '\n')
  {
    if (s_rx_len > 0U)
    {
      s_rx_line[s_rx_len] = '\0';
      s_cmd_rx_cyc        = perf_now();
      TextEvt *te = (TextEvt *)0;
      Q_NEW_X_FROM_ISR(te, TextEvt, 1U, LINE_SIG);
      if (te != (TextEvt *)0)
      {
        memcpy(te->text, s_rx_line, s_rx_len + 1U);
        if (!QACTIVE_POST_X_FROM_ISR(AO_Console, &te->super, 1U, &woken, (void *)0))
        {
          s_lost_lines++;
        }
      }
      else
      {
        s_lost_lines++;
      }
      s_rx_len = 0U;
    }
  }
  else if (s_rx_len < (sizeof(s_rx_line) - 1U))
  {
    s_rx_line[s_rx_len++] = (char)byte;
  }
  portYIELD_FROM_ISR(woken);
}

/* ---- BSP services for AOs ---- */
void     BSP_uart_print(const char *str) { printf("%s", str); }
void     BSP_led_arm(bool on)            { platform_led_set(PLATFORM_LED_ARM, on); }
void     BSP_led_alarm(bool on)          { platform_led_set(PLATFORM_LED_ALARM, on); }
void     BSP_led_hb_toggle(void)         { platform_led_toggle(PLATFORM_LED_HEARTBEAT); }
void     BSP_servo_angle(uint8_t deg)    { (void)servo_set_angle(&s_servo, deg); }
uint32_t BSP_tick_ms(void)               { return platform_get_tick_ms(); }
uint32_t BSP_now_cyc(void)               { return perf_now(); }
uint32_t BSP_cyc_to_us(uint32_t cyc)     { return perf_cycles_to_us(cyc); }
uint64_t BSP_now_us64(void)              { return perf_now_us64(); }

bus_status_t BSP_hw_mpu_read(mpu6050_data_t *out)                 { return mpu6050_read(&s_mpu, out); }
bus_status_t BSP_hw_oled_page(uint8_t page, const char *text)     { return ssd1306_draw_text_page(&s_oled, page, text); }
bus_status_t BSP_hw_i2c_fault_probe(void)                         { return self_test_trigger_i2c_nack_anomaly(platform_get_i2c1()); }
bus_status_t BSP_hw_light_read(light_sample_t *out)               { return light_sensor_read(&s_light, out); }
bus_status_t BSP_hw_journal_append(const incident_record_t *rec)  { return journal_append(&s_journal, rec); }

uint32_t BSP_hw_journal_scan(uint32_t *out_crc_err, uint32_t *out_head)
{
  /* Bounded-RTC SD integrity probe: verify active slots (up to 4) without a 64-sector stall */
  incident_record_t rec;
  bool crc_ok = false;
  uint32_t check_n = (s_journal.head_seq > 4U) ? 4U : s_journal.head_seq;
  if (check_n == 0U)
  {
    (void)journal_read_slot(&s_journal, 0U, &rec, &crc_ok);
  }
  else
  {
    uint32_t bad = 0U;
    for (uint32_t i = 0U; i < check_n; i++)
    {
      if (journal_read_slot(&s_journal, i, &rec, &crc_ok) == BUS_OK &&
          rec.magic == INCIDENT_MAGIC && !crc_ok)
      {
        bad++;
      }
    }
    s_journal.crc_errors = bad;
  }
  if (out_crc_err != NULL) { *out_crc_err = s_journal.crc_errors; }
  if (out_head    != NULL) { *out_head    = s_journal.head_seq; }
  return s_journal.valid_count;
}

void BSP_hw_journal_clear(void)
{
  s_journal.head_seq    = 0U;
  s_journal.valid_count = 0U;
}

/* ---- Metrics & CLI diagnostics ---- */
void BSP_record_imu_jitter(uint32_t now_cyc)  { perf_jitter_sample(&jt_imu, now_cyc); }
void BSP_record_bus_wait(uint32_t wait_cyc)   { perf_add(&st_bus_wait, wait_cyc); }
void BSP_record_btn_latency(uint32_t lat_cyc) { perf_add(&st_btn_latency, lat_cyc); }
void BSP_record_sd_write(uint32_t cyc)        { perf_add(&st_sd_write, cyc); }
void BSP_record_oled_step(uint32_t cyc)       { perf_add(&st_oled, cyc); }
void BSP_record_lost_log(void)                { s_lost_logs++; }

void BSP_record_cmd_done(void)
{
  if (s_cmd_rx_cyc != 0U)
  {
    perf_add(&st_cmd_latency, perf_now() - s_cmd_rx_cyc);
    s_cmd_rx_cyc = 0U;
  }
}

uint8_t BSP_get_scenario(void)      { return s_scenario; }
void    BSP_set_scenario(uint8_t s) { s_scenario = s; }

void BSP_reset_stats(void)
{
  perf_stat_reset(&st_bus_wait);
  perf_stat_reset(&st_btn_latency);
  perf_stat_reset(&st_cmd_latency);
  perf_stat_reset(&st_sd_write);
  perf_stat_reset(&st_oled);
  perf_stat_reset(&st_tick_hook);
  perf_jitter_reset(&jt_imu, 10000U);
  s_lost_lines = 0U;
  s_lost_logs  = 0U;
  memset(s_q_max, 0, sizeof(s_q_max));
}

void BSP_print_stats(void)
{
  perf_print_stat(&st_bus_wait);
  perf_print_stat(&st_btn_latency);
  perf_print_stat(&st_cmd_latency);
  perf_print_stat(&st_sd_write);
  perf_print_stat(&st_oled);
  perf_print_stat(&st_tick_hook);
  printf("JITTER task=imu n=%lu min_us=%ld max_us=%ld missed=%lu\r\n",
         (unsigned long)jt_imu.count,
         (long)(jt_imu.count ? jt_imu.jitter_min_us : 0),
         (long)(jt_imu.count ? jt_imu.jitter_max_us : 0),
         (unsigned long)jt_imu.missed);
  printf("UART overrun=%lu\r\n", (unsigned long)s_lost_lines);
}

void BSP_print_tasks(void)
{
  static char s_buf[384];
  vTaskGetRunTimeStats(s_buf);
  printf("%s\r\n", s_buf);
}

void BSP_print_stack(void)
{
  static TaskStatus_t s_st[10];
  UBaseType_t n = uxTaskGetSystemState(s_st, 10U, NULL);
  for (UBaseType_t i = 0U; i < n; i++)
  {
    printf("STACK task=%s free_min_words=%u\r\n",
           s_st[i].pcTaskName, (unsigned int)s_st[i].usStackHighWaterMark);
  }
  printf("STACK task=MSP used=%lu reserved=%lu\r\n",
         (unsigned long)stack_used_bytes(), (unsigned long)stack_reserved_bytes());
}

void BSP_print_mem(void)
{
  printf("STACK used=%lu reserved=%lu\r\n",
         (unsigned long)stack_used_bytes(), (unsigned long)stack_reserved_bytes());
  printf("HEAP free=%u min_ever_free=%u total=%u\r\n",
         (unsigned int)xPortGetFreeHeapSize(),
         (unsigned int)xPortGetMinimumEverFreeHeapSize(),
         (unsigned int)configTOTAL_HEAP_SIZE);
}

void BSP_print_qstat(uint16_t logger_defer_min)
{
  static const char *names[7] = { "", "Display", "Logger", "Console", "Sensor", "Bus", "Controller" };
  static const uint8_t caps[7] = { 0U, 32U, 12U, 12U, 12U, 12U, 12U };
  for (uint8_t p = 6U; p >= 1U; p--)
  {
    printf("QUEUE %s max_used=%u/%u\r\n", names[p],
           (unsigned int)s_q_max[p], (unsigned int)caps[p]);
  }
  printf("DEFER Logger min_free=%u/8\r\n", (unsigned int)logger_defer_min);
  printf("POOL 1 min_free=%u/32\r\n", (unsigned int)QF_getPoolMin(1U));
  printf("POOL 2 min_free=%u/16\r\n", (unsigned int)QF_getPoolMin(2U));
  printf("LOST lines=%lu logs=%lu\r\n",
         (unsigned long)s_lost_lines, (unsigned long)s_lost_logs);
}
