#include <stdlib.h>
#include <string.h>
#include "crc32.h"
#include "incident_logic.h"

#define DEFAULT_SEAL_PASS "1234"

static int32_t iabs32(int32_t v)
{
  return (v < 0) ? -v : v;
}

void incident_ctx_init(incident_ctx_t *ctx)
{
  if (ctx == NULL)
  {
    return;
  }
  ctx->mode               = REC_MODE_CARGO;
  ctx->seal               = SEAL_UNLOCKED;
  ctx->incident_count     = 0U;
  ctx->light_threshold    = INCIDENT_LIGHT_TH_RAW;
  ctx->shock_threshold_mg = INCIDENT_SHOCK_TH_MG;
  ctx->prev_norm_mg       = 1000;
  ctx->has_prev_imu       = false;
}

void incident_set_mode(incident_ctx_t *ctx, rec_mode_t mode)
{
  if (ctx == NULL)
  {
    return;
  }
  ctx->mode         = mode;
  ctx->has_prev_imu = false;
}

bool incident_seal(incident_ctx_t *ctx, const char *password)
{
  if (ctx == NULL || password == NULL)
  {
    return false;
  }
  if (strcmp(password, DEFAULT_SEAL_PASS) != 0)
  {
    return false;
  }
  ctx->seal = SEAL_ARMED;
  return true;
}

bool incident_unseal(incident_ctx_t *ctx, const char *password)
{
  if (ctx == NULL || password == NULL)
  {
    return false;
  }
  if (strcmp(password, DEFAULT_SEAL_PASS) != 0)
  {
    return false;
  }
  ctx->seal = SEAL_UNLOCKED;
  return true;
}

uint8_t incident_target_servo_deg(const incident_ctx_t *ctx)
{
  if (ctx == NULL)
  {
    return 0U;
  }
  switch (ctx->seal)
  {
    case SEAL_UNLOCKED: return 0U;
    case SEAL_ARMED:    return 90U;
    case SEAL_ALARM:    return 180U;
    default:            return 0U;
  }
}

incident_type_t incident_eval_imu(incident_ctx_t *ctx, const mpu6050_data_t *imu)
{
  if (ctx == NULL || imu == NULL)
  {
    return INC_NONE;
  }

  uint32_t norm_mg = mpu6050_accel_norm_mg(imu);
  incident_type_t detected = INC_NONE;

  if (ctx->mode == REC_MODE_CARGO)
  {
    if (norm_mg > ctx->shock_threshold_mg)
    {
      detected = INC_SHOCK;
    }
    else if (iabs32(imu->ax_mg) > INCIDENT_TILT_TH_MG ||
             iabs32(imu->ay_mg) > INCIDENT_TILT_TH_MG)
    {
      detected = INC_TILT;
    }
  }
  else
  {
    if (ctx->has_prev_imu)
    {
      int32_t diff = iabs32((int32_t)norm_mg - ctx->prev_norm_mg);
      if ((uint32_t)diff > INCIDENT_VIB_DELTA_MG)
      {
        detected = INC_VIBRATION;
      }
    }
  }

  ctx->prev_norm_mg = (int32_t)norm_mg;
  ctx->has_prev_imu = true;

  if (detected != INC_NONE)
  {
    ctx->incident_count++;
    if (ctx->seal == SEAL_ARMED)
    {
      ctx->seal = SEAL_ALARM;
    }
  }
  return detected;
}

incident_type_t incident_eval_light(incident_ctx_t *ctx, const light_sample_t *light)
{
  if (ctx == NULL || light == NULL)
  {
    return INC_NONE;
  }
  if (ctx->mode == REC_MODE_SITE && light->raw > ctx->light_threshold)
  {
    ctx->incident_count++;
    if (ctx->seal == SEAL_ARMED)
    {
      ctx->seal = SEAL_ALARM;
    }
    return INC_LIGHT_BREACH;
  }
  return INC_NONE;
}

void incident_build_record(const incident_ctx_t *ctx, uint32_t seq,
                           uint32_t now_ms, incident_type_t type,
                           const mpu6050_data_t *imu, uint16_t light_raw,
                           incident_record_t *out)
{
  if (out == NULL)
  {
    return;
  }
  memset(out, 0, sizeof(*out));
  out->magic        = INCIDENT_MAGIC;
  out->seq          = seq;
  out->timestamp_ms = now_ms;
  out->mode         = (ctx != NULL) ? (uint8_t)ctx->mode : 0U;
  out->type         = (uint8_t)type;
  out->light_raw    = light_raw;
  if (imu != NULL)
  {
    out->ax_mg   = imu->ax_mg;
    out->ay_mg   = imu->ay_mg;
    out->az_mg   = imu->az_mg;
    out->temp_mc = imu->temp_mc;
  }
  out->crc32 = crc32_calc(out, sizeof(*out) - sizeof(out->crc32));
}

bool incident_verify_record(const incident_record_t *rec)
{
  if (rec == NULL || rec->magic != INCIDENT_MAGIC)
  {
    return false;
  }
  uint32_t expected = crc32_calc(rec, sizeof(*rec) - sizeof(rec->crc32));
  return (expected == rec->crc32);
}

const char *incident_type_str(incident_type_t type)
{
  switch (type)
  {
    case INC_SHOCK:        return "SHOCK";
    case INC_TILT:         return "TILT";
    case INC_VIBRATION:    return "VIBRATION";
    case INC_LIGHT_BREACH: return "LIGHT_BREACH";
    case INC_MANUAL_BTN:   return "MANUAL_BTN";
    default:               return "NONE";
  }
}

const char *incident_mode_str(rec_mode_t mode)
{
  return (mode == REC_MODE_SITE) ? "SITE" : "CARGO";
}

const char *incident_seal_str(seal_state_t seal)
{
  switch (seal)
  {
    case SEAL_ARMED:    return "ARMED";
    case SEAL_ALARM:    return "ALARM";
    default:            return "UNLOCKED";
  }
}
