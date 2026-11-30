#ifndef PLATFORM_BOARD_H
#define PLATFORM_BOARD_H

#include <stdbool.h>
#include <stdint.h>
#include "bus_if.h"

typedef enum {
  PLATFORM_LED_HEARTBEAT = 0,
  PLATFORM_LED_ARM       = 1,
  PLATFORM_LED_ALARM     = 2
} platform_led_t;

void platform_board_init(void);

const bus_i2c_t *platform_get_i2c1(void);
const bus_spi_t *platform_get_spi1(void);
const bus_adc_t *platform_get_adc1(void);
const bus_pwm_t *platform_get_pwm_servo(void);

void     platform_led_set(platform_led_t led, bool on);
void     platform_led_toggle(platform_led_t led);
void     platform_probe_set(uint8_t ch, bool high);
uint32_t platform_get_tick_ms(void);
void     platform_delay_ms(uint32_t ms);
int      platform_uart_getc_nonblocking(void);
void     platform_uart_write(const char *str);

#endif /* PLATFORM_BOARD_H */
