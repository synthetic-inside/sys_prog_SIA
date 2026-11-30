#ifndef INCIDENT_LOGIC_H
#define INCIDENT_LOGIC_H

#include <stdbool.h>
#include <stdint.h>
#include "mpu6050.h"
#include "light_sensor.h"

#define INCIDENT_MAGIC          0x52454331U /* "REC1" */
#define INCIDENT_SHOCK_TH_MG    2500U       /* FR-03: > 2.5 g */
#define INCIDENT_TILT_TH_MG     707         /* sin(45 deg) * 1000 mg */
#define INCIDENT_VIB_DELTA_MG   450U        /* Site mode vibration delta */
#define INCIDENT_LIGHT_TH_RAW   2500U       /* FR-05: > 2500 / 4095 */

typedef enum {
  REC_MODE_CARGO = 0,
  REC_MODE_SITE  = 1
} rec_mode_t;

typedef enum {
  SEAL_UNLOCKED = 0,
  SEAL_ARMED    = 1,
  SEAL_ALARM    = 2
} seal_state_t;

typedef enum {
  INC_NONE         = 0,
  INC_SHOCK        = 1,
  INC_TILT         = 2,
  INC_VIBRATION    = 3,
  INC_LIGHT_BREACH = 4,
  INC_MANUAL_BTN   = 5
} incident_type_t;

typedef struct {
  uint32_t magic;
  uint32_t seq;
  uint32_t timestamp_ms;
  uint8_t  mode;
  uint8_t  type;
  uint16_t light_raw;
  int32_t  ax_mg;
  int32_t  ay_mg;
  int32_t  az_mg;
  int32_t  temp_mc;
  uint32_t crc32;
} incident_record_t;

typedef struct {
  rec_mode_t   mode;
  seal_state_t seal;
  uint32_t     incident_count;
  uint16_t     light_threshold;
  uint32_t     shock_threshold_mg;
  int32_t      prev_norm_mg;
  bool         has_prev_imu;
} incident_ctx_t;

void            incident_ctx_init(incident_ctx_t *ctx);
void            incident_set_mode(incident_ctx_t *ctx, rec_mode_t mode);
bool            incident_seal(incident_ctx_t *ctx, const char *password);
bool            incident_unseal(incident_ctx_t *ctx, const char *password);
uint8_t         incident_target_servo_deg(const incident_ctx_t *ctx);
incident_type_t incident_eval_imu(incident_ctx_t *ctx, const mpu6050_data_t *imu);
incident_type_t incident_eval_light(incident_ctx_t *ctx, const light_sample_t *light);
void            incident_build_record(const incident_ctx_t *ctx, uint32_t seq,
                                      uint32_t now_ms, incident_type_t type,
                                      const mpu6050_data_t *imu, uint16_t light_raw,
                                      incident_record_t *out);
bool            incident_verify_record(const incident_record_t *rec);
const char     *incident_type_str(incident_type_t type);
const char     *incident_mode_str(rec_mode_t mode);
const char     *incident_seal_str(seal_state_t seal);

#endif /* INCIDENT_LOGIC_H */
