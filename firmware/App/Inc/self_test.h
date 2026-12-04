#ifndef SELF_TEST_H
#define SELF_TEST_H

#include <stdbool.h>
#include "mpu6050.h"
#include "ssd1306.h"
#include "sd_spi.h"
#include "servo.h"
#include "light_sensor.h"

typedef struct {
  bool     mpu_ok;
  uint8_t  mpu_id;
  uint32_t mpu_norm_mg;
  int32_t  mpu_temp_mc;

  bool     oled_ok;

  bool     sd_ok;
  bool     sd_rw_match;
  uint32_t sd_ocr;

  bool           light_ok;
  light_sample_t light_sample;

  bool     servo_ok;
  uint16_t servo_pulse_us;
} self_test_report_t;

bool self_test_run(mpu6050_t *mpu, ssd1306_t *oled, sd_spi_t *sd,
                   light_sensor_t *light, servo_t *servo,
                   self_test_report_t *out);

/* Deliberate I2C anomaly probe (NACK on unused address 0x55) for LR2 sec. 4.4 */
bus_status_t self_test_trigger_i2c_nack_anomaly(const bus_i2c_t *i2c);

#endif /* SELF_TEST_H */
