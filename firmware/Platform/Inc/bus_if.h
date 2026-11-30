#ifndef BUS_IF_H
#define BUS_IF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
  BUS_OK          = 0,
  BUS_ERR_NACK    = -1,
  BUS_ERR_TIMEOUT = -2,
  BUS_ERR_PARAM   = -3,
  BUS_ERR_IO      = -4
} bus_status_t;

typedef struct {
  void *ctx;
  bus_status_t (*is_ready)(void *ctx, uint8_t dev_addr7, uint32_t timeout_ms);
  bus_status_t (*mem_read)(void *ctx, uint8_t dev_addr7, uint8_t reg,
                           uint8_t *buf, size_t len, uint32_t timeout_ms);
  bus_status_t (*mem_write)(void *ctx, uint8_t dev_addr7, uint8_t reg,
                            const uint8_t *buf, size_t len, uint32_t timeout_ms);
  bus_status_t (*write)(void *ctx, uint8_t dev_addr7,
                        const uint8_t *buf, size_t len, uint32_t timeout_ms);
} bus_i2c_t;

typedef struct {
  void *ctx;
  void (*cs_set)(void *ctx, bool active);
  bus_status_t (*tx_rx)(void *ctx, const uint8_t *tx, uint8_t *rx,
                        size_t len, uint32_t timeout_ms);
  void (*set_fast_clock)(void *ctx, bool fast);
} bus_spi_t;

typedef struct {
  void *ctx;
  bus_status_t (*read_raw)(void *ctx, uint16_t *out_raw);
} bus_adc_t;

typedef struct {
  void *ctx;
  bus_status_t (*set_pulse_us)(void *ctx, uint16_t pulse_us);
} bus_pwm_t;

#endif /* BUS_IF_H */
