#ifndef MPU6050_H
#define MPU6050_H

#include <stdint.h>
#include "bus_if.h"

#define MPU6050_ADDR_DEFAULT     0x68U
#define MPU6050_REG_SMPLRT_DIV   0x19U
#define MPU6050_REG_CONFIG       0x1AU
#define MPU6050_REG_GYRO_CONFIG  0x1BU
#define MPU6050_REG_ACCEL_CONFIG 0x1CU
#define MPU6050_REG_ACCEL_XOUT_H 0x3BU
#define MPU6050_REG_PWR_MGMT_1   0x6BU
#define MPU6050_REG_WHO_AM_I     0x75U
#define MPU6050_WHO_AM_I_VAL     0x68U

typedef struct {
  int16_t ax_raw;
  int16_t ay_raw;
  int16_t az_raw;
  int16_t temp_raw;
  int16_t gx_raw;
  int16_t gy_raw;
  int16_t gz_raw;
} mpu6050_raw_t;

typedef struct {
  int32_t ax_mg;     /* milli-g (±2g range: 16384 LSB/g)       */
  int32_t ay_mg;
  int32_t az_mg;
  int32_t temp_mc;   /* milli-degC: (raw/340 + 36.53) * 1000   */
  int32_t gx_mdps;   /* milli-deg/s (±250 dps: 131 LSB/dps)    */
  int32_t gy_mdps;
  int32_t gz_mdps;
} mpu6050_data_t;

typedef struct {
  const bus_i2c_t *bus;
  uint8_t          addr7;
  uint32_t         timeout_ms;
} mpu6050_t;

void         mpu6050_bind(mpu6050_t *dev, const bus_i2c_t *bus, uint8_t addr7);
bus_status_t mpu6050_read_id(const mpu6050_t *dev, uint8_t *out_id);
bus_status_t mpu6050_init(const mpu6050_t *dev);
bus_status_t mpu6050_read_raw(const mpu6050_t *dev, mpu6050_raw_t *out);
void         mpu6050_convert(const mpu6050_raw_t *raw, mpu6050_data_t *out);
bus_status_t mpu6050_read(const mpu6050_t *dev, mpu6050_data_t *out);
uint32_t     mpu6050_accel_norm_mg(const mpu6050_data_t *data);

#endif /* MPU6050_H */
