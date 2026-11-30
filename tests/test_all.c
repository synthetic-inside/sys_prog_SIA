#include <string.h>
#include "unity.h"
#include "fake_bus.h"
#include "mpu6050.h"
#include "ssd1306.h"
#include "sd_spi.h"
#include "servo.h"
#include "light_sensor.h"
#include "crc32.h"
#include "incident_logic.h"
#include "journal.h"
#include "self_test.h"

static fake_i2c_ctx_t s_i2c_ctx;
static bus_i2c_t      s_i2c_bus;
static fake_spi_ctx_t s_spi_ctx;
static bus_spi_t      s_spi_bus;
static fake_adc_ctx_t s_adc_ctx;
static bus_adc_t      s_adc_bus;
static fake_pwm_ctx_t s_pwm_ctx;
static bus_pwm_t      s_pwm_bus;

void setUp(void)
{
  fake_i2c_init(&s_i2c_ctx, &s_i2c_bus);
  fake_spi_init(&s_spi_ctx, &s_spi_bus);
  fake_adc_init(&s_adc_ctx, &s_adc_bus);
  fake_pwm_init(&s_pwm_ctx, &s_pwm_bus);
}

void tearDown(void) {}

/* ---- MPU-6050 tests ---- */
static void test_mpu6050_init_and_conversion_resting_1g(void)
{
  mpu6050_t mpu;
  mpu6050_bind(&mpu, &s_i2c_bus, MPU6050_ADDR_DEFAULT);

  /* Datasheet RM-MPU-6000A-00 p.30: Temp(C) = raw/340 + 36.53 -> raw=-4090 => ~24.50 C */
  const uint8_t burst[14] = {
    0x00, 0x00, /* ax = 0      -> 0 mg */
    0x00, 0x00, /* ay = 0      -> 0 mg */
    0x40, 0x00, /* az = 16384  -> 1000 mg (1.00 g) */
    0xF0, 0x06, /* temp = -4090 -> 24501 mC (~24.5 C) */
    0x00, 0x83, /* gx = 131    -> 1000 mdps (1.0 dps) */
    0x00, 0x00,
    0x00, 0x00
  };
  memcpy(&s_i2c_ctx.mpu_regs[MPU6050_REG_ACCEL_XOUT_H], burst, sizeof(burst));

  TEST_ASSERT_EQUAL(BUS_OK, mpu6050_init(&mpu));
  TEST_ASSERT_EQUAL_UINT8(0x01U, s_i2c_ctx.mpu_regs[MPU6050_REG_PWR_MGMT_1]);

  mpu6050_data_t data;
  TEST_ASSERT_EQUAL(BUS_OK, mpu6050_read(&mpu, &data));
  TEST_ASSERT_EQUAL_INT32(0, data.ax_mg);
  TEST_ASSERT_EQUAL_INT32(0, data.ay_mg);
  TEST_ASSERT_EQUAL_INT32(1000, data.az_mg);
  TEST_ASSERT_INT32_WITHIN(50, 24500, data.temp_mc);
  TEST_ASSERT_EQUAL_INT32(1000, data.gx_mdps);
  TEST_ASSERT_EQUAL_UINT32(1000U, mpu6050_accel_norm_mg(&data));
}

static void test_mpu6050_wrong_id_and_bus_errors(void)
{
  mpu6050_t mpu;
  mpu6050_bind(&mpu, &s_i2c_bus, MPU6050_ADDR_DEFAULT);

  s_i2c_ctx.mpu_regs[MPU6050_REG_WHO_AM_I] = 0x71U; /* wrong chip ID */
  TEST_ASSERT_EQUAL(BUS_ERR_IO, mpu6050_init(&mpu));

  s_i2c_ctx.mpu_regs[MPU6050_REG_WHO_AM_I] = MPU6050_WHO_AM_I_VAL;
  s_i2c_ctx.inject_error = BUS_ERR_NACK;
  TEST_ASSERT_EQUAL(BUS_ERR_NACK, mpu6050_init(&mpu));

  s_i2c_ctx.inject_error = BUS_ERR_TIMEOUT;
  mpu6050_data_t data;
  TEST_ASSERT_EQUAL(BUS_ERR_TIMEOUT, mpu6050_read(&mpu, &data));
}

/* ---- MicroSD SPI mock command-sequence & read/write tests ---- */
static void test_sd_spi_init_command_sequence_and_rw(void)
{
  sd_spi_t sd;
  sd_spi_bind(&sd, &s_spi_bus);

  TEST_ASSERT_EQUAL(BUS_OK, sd_spi_init(&sd));
  TEST_ASSERT_TRUE(sd.initialized);
  TEST_ASSERT_TRUE(sd.is_sdhc);
  TEST_ASSERT_TRUE(s_spi_ctx.fast_clock);

  /* Verify exact SPI initialization command sequence per SD Spec v8.00 */
  TEST_ASSERT_EQUAL_UINT(5U, s_spi_ctx.cmd_log_len);
  TEST_ASSERT_EQUAL_UINT8(SD_CMD0_GO_IDLE,      s_spi_ctx.cmd_log[0]);
  TEST_ASSERT_EQUAL_UINT8(SD_CMD8_SEND_IF_COND, s_spi_ctx.cmd_log[1]);
  TEST_ASSERT_EQUAL_UINT8(SD_CMD55_APP_CMD,     s_spi_ctx.cmd_log[2]);
  TEST_ASSERT_EQUAL_UINT8(SD_ACMD41_SEND_OP,    s_spi_ctx.cmd_log[3]);
  TEST_ASSERT_EQUAL_UINT8(SD_CMD58_READ_OCR,    s_spi_ctx.cmd_log[4]);

  uint8_t wr[SD_BLOCK_SIZE];
  uint8_t rd[SD_BLOCK_SIZE];
  for (size_t i = 0U; i < SD_BLOCK_SIZE; i++)
  {
    wr[i] = (uint8_t)(i ^ 0x5AU);
  }
  memset(rd, 0, sizeof(rd));

  TEST_ASSERT_EQUAL(BUS_OK, sd_spi_write_block(&sd, 12U, wr));
  TEST_ASSERT_EQUAL(BUS_OK, sd_spi_read_block(&sd, 12U, rd));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(wr, rd, SD_BLOCK_SIZE);
  TEST_ASSERT_EQUAL_UINT8(SD_CMD24_WRITE_BLOCK, s_spi_ctx.cmd_log[5]);
  TEST_ASSERT_EQUAL_UINT8(SD_CMD17_READ_SINGLE, s_spi_ctx.cmd_log[6]);
}

static void test_sd_spi_write_rejected_and_timeout(void)
{
  sd_spi_t sd;
  sd_spi_bind(&sd, &s_spi_bus);
  TEST_ASSERT_EQUAL(BUS_OK, sd_spi_init(&sd));

  uint8_t blk[SD_BLOCK_SIZE] = {0};
  s_spi_ctx.force_bad_data_resp = true;
  TEST_ASSERT_EQUAL(BUS_ERR_IO, sd_spi_write_block(&sd, 5U, blk));

  s_spi_ctx.force_bad_data_resp = false;
  s_spi_ctx.inject_error        = BUS_ERR_TIMEOUT;
  TEST_ASSERT_EQUAL(BUS_ERR_TIMEOUT, sd_spi_read_block(&sd, 5U, blk));
}

/* ---- SSD1306, Servo, LightSensor tests ---- */
static void test_ssd1306_init_and_page_write(void)
{
  ssd1306_t oled;
  ssd1306_bind(&oled, &s_i2c_bus, SSD1306_ADDR_DEFAULT);
  TEST_ASSERT_EQUAL(BUS_OK, ssd1306_probe(&oled));
  TEST_ASSERT_EQUAL(BUS_OK, ssd1306_init(&oled));
  TEST_ASSERT_EQUAL(BUS_OK, ssd1306_draw_text_page(&oled, 0U, "CARGO ARMED"));
  TEST_ASSERT_EQUAL_UINT8(0x40U, s_i2c_ctx.last_oled_ctrl);
  TEST_ASSERT_EQUAL_UINT(129U, s_i2c_ctx.last_oled_len);

  s_i2c_ctx.oled_present = false;
  TEST_ASSERT_EQUAL(BUS_ERR_NACK, ssd1306_probe(&oled));
}

static void test_servo_and_light_conversion(void)
{
  servo_t servo;
  servo_bind(&servo, &s_pwm_bus);
  TEST_ASSERT_EQUAL(BUS_OK, servo_set_angle(&servo, 0U));
  TEST_ASSERT_EQUAL_UINT16(1000U, s_pwm_ctx.last_pulse_us);
  TEST_ASSERT_EQUAL(BUS_OK, servo_set_angle(&servo, 90U));
  TEST_ASSERT_EQUAL_UINT16(1500U, s_pwm_ctx.last_pulse_us);
  TEST_ASSERT_EQUAL(BUS_OK, servo_set_angle(&servo, 220U)); /* Clamped to 180 */
  TEST_ASSERT_EQUAL_UINT16(2000U, s_pwm_ctx.last_pulse_us);

  light_sensor_t ls;
  light_sensor_bind(&ls, &s_adc_bus);
  s_adc_ctx.raw_value = 4095U;
  light_sample_t sample;
  TEST_ASSERT_EQUAL(BUS_OK, light_sensor_read(&ls, &sample));
  TEST_ASSERT_EQUAL_UINT16(3300U, sample.mv);
  TEST_ASSERT_EQUAL_UINT8(100U, sample.percent);
}

/* ---- CRC-32 & Incident business logic tests ---- */
static void test_crc32_standard_vector(void)
{
  const char *vec = "123456789";
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926U, crc32_calc(vec, 9U));
}

static void test_incident_logic_cargo_site_and_crc_tamper(void)
{
  incident_ctx_t ctx;
  incident_ctx_init(&ctx);

  TEST_ASSERT_FALSE(incident_seal(&ctx, "0000"));
  TEST_ASSERT_TRUE(incident_seal(&ctx, "1234"));
  TEST_ASSERT_EQUAL(SEAL_ARMED, ctx.seal);
  TEST_ASSERT_EQUAL_UINT8(90U, incident_target_servo_deg(&ctx));

  /* CARGO shock > 2.5g */
  mpu6050_data_t shock = { .ax_mg = 0, .ay_mg = 0, .az_mg = 3000, .temp_mc = 25000 };
  TEST_ASSERT_EQUAL(INC_SHOCK, incident_eval_imu(&ctx, &shock));
  TEST_ASSERT_EQUAL(SEAL_ALARM, ctx.seal);
  TEST_ASSERT_EQUAL_UINT8(180U, incident_target_servo_deg(&ctx));

  /* Build and verify persistent record CRC-32 */
  incident_record_t rec;
  incident_build_record(&ctx, 1U, 12345U, INC_SHOCK, &shock, 1024U, &rec);
  TEST_ASSERT_TRUE(incident_verify_record(&rec));
  rec.az_mg ^= 1; /* Simulate bit flip / power-loss corruption */
  TEST_ASSERT_FALSE(incident_verify_record(&rec));

  /* SITE mode light breach */
  incident_set_mode(&ctx, REC_MODE_SITE);
  light_sample_t bright = { .raw = 3100U, .mv = 2500U, .percent = 75U };
  TEST_ASSERT_EQUAL(INC_LIGHT_BREACH, incident_eval_light(&ctx, &bright));
}

/* ---- Simultaneous SelfTest & Anomaly probe ---- */
static void test_selftest_all_pass_and_nack_anomaly(void)
{
  mpu6050_t mpu;
  ssd1306_t oled;
  sd_spi_t sd;
  light_sensor_t ls;
  servo_t servo;

  mpu6050_bind(&mpu, &s_i2c_bus, MPU6050_ADDR_DEFAULT);
  ssd1306_bind(&oled, &s_i2c_bus, SSD1306_ADDR_DEFAULT);
  sd_spi_bind(&sd, &s_spi_bus);
  light_sensor_bind(&ls, &s_adc_bus);
  servo_bind(&servo, &s_pwm_bus);

  self_test_report_t rep;
  TEST_ASSERT_TRUE(self_test_run(&mpu, &oled, &sd, &ls, &servo, &rep));
  TEST_ASSERT_TRUE(rep.mpu_ok && rep.oled_ok && rep.sd_ok && rep.light_ok && rep.servo_ok);
  TEST_ASSERT_EQUAL(BUS_ERR_NACK, self_test_trigger_i2c_nack_anomaly(&s_i2c_bus));
}

static void test_journal_append_read_and_integrity_scan(void)
{
  sd_spi_t sd;
  sd_spi_bind(&sd, &s_spi_bus);
  TEST_ASSERT_EQUAL(BUS_OK, sd_spi_init(&sd));

  journal_t j;
  journal_bind(&j, &sd);
  incident_ctx_t ctx;
  incident_ctx_init(&ctx);
  mpu6050_data_t imu = { .ax_mg = 100, .ay_mg = -50, .az_mg = 2800, .temp_mc = 25000 };

  for (uint32_t i = 0U; i < 3U; i++)
  {
    incident_record_t rec;
    incident_build_record(&ctx, i, 1000U * (i + 1U), INC_SHOCK, &imu, 1200U, &rec);
    TEST_ASSERT_EQUAL(BUS_OK, journal_append(&j, &rec));
  }

  journal_t j_reboot;
  journal_bind(&j_reboot, &sd);
  TEST_ASSERT_EQUAL_UINT32(3U, journal_scan_integrity(&j_reboot));
  TEST_ASSERT_EQUAL_UINT32(0U, j_reboot.crc_errors);
  TEST_ASSERT_EQUAL_UINT32(3U, j_reboot.head_seq);
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_mpu6050_init_and_conversion_resting_1g);
  RUN_TEST(test_mpu6050_wrong_id_and_bus_errors);
  RUN_TEST(test_sd_spi_init_command_sequence_and_rw);
  RUN_TEST(test_sd_spi_write_rejected_and_timeout);
  RUN_TEST(test_ssd1306_init_and_page_write);
  RUN_TEST(test_servo_and_light_conversion);
  RUN_TEST(test_crc32_standard_vector);
  RUN_TEST(test_incident_logic_cargo_site_and_crc_tamper);
  RUN_TEST(test_selftest_all_pass_and_nack_anomaly);
  RUN_TEST(test_journal_append_read_and_integrity_scan);
  return UNITY_END();
}
