#include "servo.h"

void servo_bind(servo_t *dev, const bus_pwm_t *pwm)
{
  if (dev == NULL)
  {
    return;
  }
  dev->pwm            = pwm;
  dev->last_angle_deg = 90U;
  dev->last_pulse_us  = 1500U;
}

uint16_t servo_angle_to_pulse_us(uint8_t angle_deg)
{
  if (angle_deg > SERVO_MAX_ANGLE_DEG)
  {
    angle_deg = SERVO_MAX_ANGLE_DEG;
  }
  return (uint16_t)(SERVO_MIN_PULSE_US +
                    ((uint32_t)angle_deg * (SERVO_MAX_PULSE_US - SERVO_MIN_PULSE_US)) /
                    SERVO_MAX_ANGLE_DEG);
}

bus_status_t servo_set_angle(servo_t *dev, uint8_t angle_deg)
{
  if (dev == NULL || dev->pwm == NULL || dev->pwm->set_pulse_us == NULL)
  {
    return BUS_ERR_PARAM;
  }
  if (angle_deg > SERVO_MAX_ANGLE_DEG)
  {
    angle_deg = SERVO_MAX_ANGLE_DEG;
  }
  uint16_t pulse = servo_angle_to_pulse_us(angle_deg);
  bus_status_t st = dev->pwm->set_pulse_us(dev->pwm->ctx, pulse);
  if (st == BUS_OK)
  {
    dev->last_angle_deg = angle_deg;
    dev->last_pulse_us  = pulse;
  }
  return st;
}
