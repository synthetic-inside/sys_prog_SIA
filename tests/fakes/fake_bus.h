#ifndef FAKE_BUS_H
#define FAKE_BUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "bus_if.h"

#define FAKE_I2C_MAX_REGS 256U
#define FAKE_SPI_LOG_MAX  64U
#define FAKE_SD_BLOCKS    128U

typedef struct {
  uint8_t      mpu_regs[FAKE_I2C_MAX_REGS];
  bool         mpu_present;
  bool         oled_present;
  bus_status_t inject_error;
  uint32_t     oled_writes;
  uint8_t      last_oled_ctrl;
  size_t       last_oled_len;
  uint8_t      last_addr;
} fake_i2c_ctx_t;

typedef struct {
  uint8_t      cmd_log[FAKE_SPI_LOG_MAX];
  size_t       cmd_log_len;
  uint32_t     cs_assert_count;
  bool         cs_active;
  bool         fast_clock;
  bus_status_t inject_error;
  bool         force_bad_data_resp;
  bool         sdhc_mode;

  /* Internal SD SPI emulator state */
  uint8_t  rx_queue[600];
  size_t   rx_head;
  size_t   rx_tail;
  uint8_t  cmd_buf[6];
  size_t   cmd_pos;
  bool     expect_write_block;
  bool     in_write_data;
  uint32_t write_lba;
  size_t   write_pos;
  uint8_t  storage[FAKE_SD_BLOCKS][512];
} fake_spi_ctx_t;

typedef struct {
  uint16_t     raw_value;
  bus_status_t inject_error;
} fake_adc_ctx_t;

typedef struct {
  uint16_t     last_pulse_us;
  uint32_t     call_count;
  bus_status_t inject_error;
} fake_pwm_ctx_t;

void fake_i2c_init(fake_i2c_ctx_t *ctx, bus_i2c_t *bus);
void fake_spi_init(fake_spi_ctx_t *ctx, bus_spi_t *bus);
void fake_adc_init(fake_adc_ctx_t *ctx, bus_adc_t *bus);
void fake_pwm_init(fake_pwm_ctx_t *ctx, bus_pwm_t *bus);

#endif /* FAKE_BUS_H */
