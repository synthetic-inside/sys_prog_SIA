#ifndef APP_AO_H
#define APP_AO_H

#include <stdbool.h>
#include <stdint.h>
#include "qpc.h"
#include "mpu6050.h"
#include "light_sensor.h"
#include "incident_logic.h"

#define BSP_TICKS_PER_SEC 1000U
#define MS(ms_)           ((uint32_t)((((uint32_t)(ms_)) * BSP_TICKS_PER_SEC + 999U) / 1000U))

/* Unique AO priorities (1..QF_MAX_ACTIVE, higher number = higher priority) */
enum AoPrios {
  PRIO_DISPLAY    = 1U,
  PRIO_LOGGER     = 2U,
  PRIO_CONSOLE    = 3U,
  PRIO_SENSOR     = 4U,
  PRIO_BUS        = 5U, /* Resource owner priority > all I2C clients (Sensor/Console/Display) */
  PRIO_CONTROLLER = 6U  /* Safety-critical alarm/button responder (independent of AO_Bus) */
};

/* Application signals (published signals < MAX_PUB_SIG) */
enum AppSignals {
  SAMPLE_READY_SIG = Q_USER_SIG, /* Published by AO_Sensor */
  ALARM_SIG,                     /* Published by AO_Controller */
  MAX_PUB_SIG,

  /* Direct events */
  BUTTON_SIG = MAX_PUB_SIG,      /* From EXTI15_10 ISR */
  LINE_SIG,                      /* From USART1 RXNE ISR -> AO_Console */
  REPLY_SIG,                     /* Any AO -> AO_Console (UART TX owner) */

  BUS_REQ_SIG,                   /* Sensor / Display -> AO_Bus */
  BUS_DONE_SIG,                  /* AO_Bus -> replyTo */
  BUS_RECOVER_SIG,               /* AO_Bus recovery QTimeEvt */

  SENSOR_TICK_SIG,               /* 10 ms periodic QTimeEvt */
  SENSOR_RETRY_SIG,              /* 100 ms fault recovery QTimeEvt */

  CMD_MODE_SIG,                  /* Console -> Controller */
  CMD_SEAL_SIG,                  /* Console -> Controller */
  CMD_UNSEAL_SIG,                /* Console -> Controller */
  CMD_STATUS_SIG,                /* Console -> Controller */
  CMD_SCENARIO_SIG,              /* Console -> Display / Logger */
  CMD_FAULT_I2C_SIG,             /* Console -> Bus (deliberate fault test) */
  CMD_LOG_SCAN_SIG,              /* Console -> Logger */
  CMD_CLEAR_SIG,                 /* Console -> Controller / Logger */

  LOG_SIG,                       /* Controller / Logger stress -> AO_Logger */
  LOG_POLL_SIG,                  /* AO_Logger non-blocking chunk/poll QTimeEvt */

  DISPLAY_TICK_SIG,              /* AO_Display periodic QTimeEvt */
  BENCH_TICK_SIG,                /* AO_Console automated S1/S2/S3 benchmark QTimeEvt */
  MAX_SIG
};

typedef enum {
  BUS_OP_MPU_READ = 0,
  BUS_OP_OLED_PAGE,
  BUS_OP_FAULT_PROBE
} bus_op_kind_t;

/* Pool 1 events (<= 48 bytes) */
typedef struct {
  QEvt            super;
  mpu6050_data_t  imu;
  light_sample_t  light;
} SampleEvt;

typedef struct {
  QEvt           super;
  QActive       *replyTo;
  uint32_t       req_cyc;
  bus_op_kind_t  op;
  uint8_t        page;
  char           text[22];
} BusReqEvt;

typedef struct {
  QEvt           super;
  bus_status_t   status;
  uint32_t       req_cyc;
  mpu6050_data_t imu;
} BusDoneEvt;

typedef struct {
  QEvt     super;
  uint32_t arg0;
  uint32_t arg1;
  char     str[16];
} CmdEvt;

/* Pool 2 events (<= 72 bytes) */
typedef struct {
  QEvt super;
  char text[64];
} TextEvt;

typedef struct {
  QEvt              super;
  incident_record_t rec;
} LogEvt;

/* Active Object opaque pointers */
extern QActive * const AO_Bus;
extern QActive * const AO_Sensor;
extern QActive * const AO_Controller;
extern QActive * const AO_Console;
extern QActive * const AO_Logger;
extern QActive * const AO_Display;

/* Constructors */
void Bus_ctor(void);
void Sensor_ctor(void);
void Controller_ctor(void);
void Console_ctor(void);
void Logger_ctor(void);
void Display_ctor(void);

/* BSP services usable by AOs without exposing FreeRTOS/HAL headers */
void     BSP_uart_print(const char *str);
void     BSP_led_arm(bool on);
void     BSP_led_alarm(bool on);
void     BSP_led_hb_toggle(void);
void     BSP_servo_angle(uint8_t deg);
uint32_t BSP_tick_ms(void);
uint32_t BSP_now_cyc(void);
uint32_t BSP_cyc_to_us(uint32_t cyc);
uint64_t BSP_now_us64(void);

bus_status_t BSP_hw_mpu_read(mpu6050_data_t *out);
bus_status_t BSP_hw_oled_page(uint8_t page, const char *text);
bus_status_t BSP_hw_i2c_fault_probe(void);
bus_status_t BSP_hw_light_read(light_sample_t *out);
bus_status_t BSP_hw_journal_append(const incident_record_t *rec);
uint32_t     BSP_hw_journal_scan(uint32_t *out_crc_err, uint32_t *out_head);
void         BSP_hw_journal_clear(void);

/* Instrumentation & diagnostic commands implemented in bsp.c */
void BSP_record_imu_jitter(uint32_t now_cyc);
void BSP_record_bus_wait(uint32_t wait_cyc);
void BSP_record_btn_latency(uint32_t lat_cyc);
void BSP_record_sd_write(uint32_t cyc);
void BSP_record_oled_step(uint32_t cyc);
void BSP_record_cmd_done(void);
void BSP_record_lost_log(void);
void BSP_reset_stats(void);
void BSP_print_stats(void);
void BSP_print_tasks(void);
void BSP_print_stack(void);
void BSP_print_mem(void);
void BSP_print_qstat(uint16_t logger_defer_min);
void BSP_trace_register_ao(QActive * const ao);

/* Active scenario selector (1=S1, 2=S2, 3=S3) */
uint8_t BSP_get_scenario(void);
void    BSP_set_scenario(uint8_t sc);

/* Helper for AOs to send text replies to AO_Console (UART TX owner) */
void Console_post_reply(QActive * const sender, const char *text);

#endif /* APP_AO_H */
