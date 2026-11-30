#include "mpu6050.h"

static uint32_t isqrt_u64(uint64_t n)
{
  uint64_t x = n;
  uint64_t y = (x + 1ULL) >> 1;
  while (y < x)
  {
    x = y;
    y = (x + n / x) >> 1;
  }
  return (uint32_t)x;
}

void mpu6050_bind(mpu6050_t *dev, const bus_i2c_t *bus, uint8_t addr7)
{
  if (dev == NULL)
  {
    return;
  }
  dev->bus        = bus;
  dev->addr7      = addr7;
  dev->timeout_ms = 50U;
}

bus_status_t mpu6050_read_id(const mpu6050_t *dev, uint8_t *out_id)
{
  if (dev == NULL || dev->bus == NULL || dev->bus->mem_read == NULL || out_id == NULL)
  {
    return BUS_ERR_PARAM;
  }
  return dev->bus->mem_read(dev->bus->ctx, dev->addr7, MPU6050_REG_WHO_AM_I,
                            out_id, 1U, dev->timeout_ms);
}

bus_status_t mpu6050_init(const mpu6050_t *dev)
{
  uint8_t id = 0U;
  bus_status_t st = mpu6050_read_id(dev, &id);
  if (st != BUS_OK)
  {
    return st;
  }
  if (id != MPU6050_WHO_AM_I_VAL)
  {
    return BUS_ERR_IO;
  }

  /* Wake up from sleep mode (CLKSEL = internal 8 MHz or PLL X gyro) */
  uint8_t val = 0x01U;
  st = dev->bus->mem_write(dev->bus->ctx, dev->addr7, MPU6050_REG_PWR_MGMT_1,
                           &val, 1U, dev->timeout_ms);
  if (st != BUS_OK)
  {
    return st;
  }

  /* Sample rate = 1 kHz / (1 + 9) = 100 Hz */
  val = 0x09U;
  st = dev->bus->mem_write(dev->bus->ctx, dev->addr7, MPU6050_REG_SMPLRT_DIV,
                           &val, 1U, dev->timeout_ms);
  if (st != BUS_OK)
  {
    return st;
  }

  /* DLPF = 44 Hz (CONFIG = 3) */
  val = 0x03U;
  st = dev->bus->mem_write(dev->bus->ctx, dev->addr7, MPU6050_REG_CONFIG,
                           &val, 1U, dev->timeout_ms);
  if (st != BUS_OK)
  {
    return st;
  }

  /* Gyro full-scale = +/-250 deg/s (FS_SEL = 0) */
  val = 0x00U;
  st = dev->bus->mem_write(dev->bus->ctx, dev->addr7, MPU6050_REG_GYRO_CONFIG,
                           &val, 1U, dev->timeout_ms);
  if (st != BUS_OK)
  {
    return st;
  }

  /* Accel full-scale = +/-2g (AFS_SEL = 0 -> 16384 LSB/g) */
  val = 0x00U;
  return dev->bus->mem_write(dev->bus->ctx, dev->addr7, MPU6050_REG_ACCEL_CONFIG,
                             &val, 1U, dev->timeout_ms);
}

bus_status_t mpu6050_read_raw(const mpu6050_t *dev, mpu6050_raw_t *out)
{
  if (dev == NULL || dev->bus == NULL || dev->bus->mem_read == NULL || out == NULL)
  {
    return BUS_ERR_PARAM;
  }

  uint8_t buf[14];
  bus_status_t st = dev->bus->mem_read(dev->bus->ctx, dev->addr7,
                                       MPU6050_REG_ACCEL_XOUT_H,
                                       buf, sizeof(buf), dev->timeout_ms);
  if (st != BUS_OK)
  {
    return st;
  }

  out->ax_raw   = (int16_t)(((uint16_t)buf[0]  << 8) | buf[1]);
  out->ay_raw   = (int16_t)(((uint16_t)buf[2]  << 8) | buf[3]);
  out->az_raw   = (int16_t)(((uint16_t)buf[4]  << 8) | buf[5]);
  out->temp_raw = (int16_t)(((uint16_t)buf[6]  << 8) | buf[7]);
  out->gx_raw   = (int16_t)(((uint16_t)buf[8]  << 8) | buf[9]);
  out->gy_raw   = (int16_t)(((uint16_t)buf[10] << 8) | buf[11]);
  out->gz_raw   = (int16_t)(((uint16_t)buf[12] << 8) | buf[13]);
  return BUS_OK;
}

void mpu6050_convert(const mpu6050_raw_t *raw, mpu6050_data_t *out)
{
  if (raw == NULL || out == NULL)
  {
    return;
  }
  /* Accel (+/-2g): 16384 LSB/g -> mg = raw * 1000 / 16384 */
  out->ax_mg = ((int32_t)raw->ax_raw * 1000) / 16384;
  out->ay_mg = ((int32_t)raw->ay_raw * 1000) / 16384;
  out->az_mg = ((int32_t)raw->az_raw * 1000) / 16384;

  /* Temp (RM-MPU-6000A-00, p. 30): T(C) = raw / 340 + 36.53 */
  out->temp_mc = (((int32_t)raw->temp_raw * 1000) / 340) + 36530;

  /* Gyro (+/-250 dps): 131 LSB/dps -> mdps = raw * 1000 / 131 */
  out->gx_mdps = ((int32_t)raw->gx_raw * 1000) / 131;
  out->gy_mdps = ((int32_t)raw->gy_raw * 1000) / 131;
  out->gz_mdps = ((int32_t)raw->gz_raw * 1000) / 131;
}

bus_status_t mpu6050_read(const mpu6050_t *dev, mpu6050_data_t *out)
{
  mpu6050_raw_t raw;
  bus_status_t st = mpu6050_read_raw(dev, &raw);
  if (st != BUS_OK)
  {
    return st;
  }
  mpu6050_convert(&raw, out);
  return BUS_OK;
}

uint32_t mpu6050_accel_norm_mg(const mpu6050_data_t *data)
{
  if (data == NULL)
  {
    return 0U;
  }
  int64_t x = data->ax_mg;
  int64_t y = data->ay_mg;
  int64_t z = data->az_mg;
  uint64_t sum = (uint64_t)(x * x + y * y + z * z);
  return isqrt_u64(sum);
}
