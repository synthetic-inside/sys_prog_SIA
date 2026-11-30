#include <string.h>
#include "self_test.h"

#define SD_SELFTEST_LBA 100U

bool self_test_run(mpu6050_t *mpu, ssd1306_t *oled, sd_spi_t *sd,
                   light_sensor_t *light, servo_t *servo,
                   self_test_report_t *out)
{
  if (out == NULL)
  {
    return false;
  }
  memset(out, 0, sizeof(*out));

  /* 1. MPU-6050: WHO_AM_I == 0x68, init, physical plausibility |a| in [800..1200] mg */
  if (mpu != NULL)
  {
    if (mpu6050_read_id(mpu, &out->mpu_id) == BUS_OK &&
        out->mpu_id == MPU6050_WHO_AM_I_VAL &&
        mpu6050_init(mpu) == BUS_OK)
    {
      mpu6050_data_t data;
      if (mpu6050_read(mpu, &data) == BUS_OK)
      {
        out->mpu_norm_mg = mpu6050_accel_norm_mg(&data);
        out->mpu_temp_mc = data.temp_mc;
        out->mpu_ok = (out->mpu_norm_mg >= 800U && out->mpu_norm_mg <= 1200U);
      }
    }
  }

  /* 2. SSD1306 OLED: I2C ACK on 0x3C + init + banner draw */
  if (oled != NULL)
  {
    if (ssd1306_probe(oled) == BUS_OK &&
        ssd1306_init(oled) == BUS_OK &&
        ssd1306_draw_text_page(oled, 0U, "INCIDENT RECORDER") == BUS_OK &&
        ssd1306_draw_text_page(oled, 1U, "SELFTEST RUNNING") == BUS_OK)
    {
      out->oled_ok = true;
    }
  }

  /* 3. MicroSD SPI: CMD0/CMD8/ACMD41/CMD58 + byte-for-byte write/readback test */
  if (sd != NULL)
  {
    if (sd_spi_init(sd) == BUS_OK)
    {
      out->sd_ocr = sd->ocr;
      static uint8_t s_wr[SD_BLOCK_SIZE];
      static uint8_t s_rd[SD_BLOCK_SIZE];
      for (size_t i = 0U; i < SD_BLOCK_SIZE; i++)
      {
        s_wr[i] = (uint8_t)((i * 7U + 0xA5U) & 0xFFU);
      }
      memset(s_rd, 0, sizeof(s_rd));
      if (sd_spi_write_block(sd, SD_SELFTEST_LBA, s_wr) == BUS_OK &&
          sd_spi_read_block(sd, SD_SELFTEST_LBA, s_rd) == BUS_OK)
      {
        out->sd_rw_match = (memcmp(s_wr, s_rd, SD_BLOCK_SIZE) == 0);
        out->sd_ok       = out->sd_rw_match;
      }
    }
  }

  /* 4. Light sensor (ADC1_IN0): value in valid 12-bit range 0..4095 */
  if (light != NULL)
  {
    if (light_sensor_read(light, &out->light_sample) == BUS_OK &&
        out->light_sample.raw <= LIGHT_ADC_MAX_RAW)
    {
      out->light_ok = true;
    }
  }

  /* 5. Servo SG90 (TIM2_CH2): set 0 deg then 90 deg neutral (1500 us) */
  if (servo != NULL)
  {
    if (servo_set_angle(servo, 0U) == BUS_OK &&
        servo_set_angle(servo, 90U) == BUS_OK)
    {
      out->servo_pulse_us = servo->last_pulse_us;
      out->servo_ok       = (out->servo_pulse_us == 1500U);
    }
  }

  return (out->mpu_ok && out->oled_ok && out->sd_ok && out->light_ok && out->servo_ok);
}

bus_status_t self_test_trigger_i2c_nack_anomaly(const bus_i2c_t *i2c)
{
  if (i2c == NULL || i2c->mem_read == NULL)
  {
    return BUS_ERR_PARAM;
  }
  uint8_t dummy = 0U;
  /* Address 0x55 has no device on I2C1 -> guaranteed NACK visible in PulseView */
  return i2c->mem_read(i2c->ctx, 0x55U, 0x00U, &dummy, 1U, 20U);
}
