#ifndef SERVO_H
#define SERVO_H

#include <stdint.h>
#include "bus_if.h"

#define SERVO_MIN_PULSE_US  1000U
#define SERVO_MAX_PULSE_US  2000U
#define SERVO_MAX_ANGLE_DEG 180U

typedef struct {
  const bus_pwm_t *pwm;
  uint8_t          last_angle_deg;
  uint16_t         last_pulse_us;
} servo_t;

void         servo_bind(servo_t *dev, const bus_pwm_t *pwm);
uint16_t     servo_angle_to_pulse_us(uint8_t angle_deg);
bus_status_t servo_set_angle(servo_t *dev, uint8_t angle_deg);

#endif /* SERVO_H */
