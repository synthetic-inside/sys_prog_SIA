#include <stdio.h>
#include "app_ao.h"

Q_DEFINE_THIS_MODULE("ao_controller")

typedef struct {
  QActive        super;
  incident_ctx_t ctx;
  mpu6050_data_t last_imu;
  light_sample_t last_light;
  uint32_t       log_seq;
} ControllerAo;

static ControllerAo l_ctrl;
QActive * const AO_Controller = &l_ctrl.super;

static QEvt const l_alarm_evt = QEVT_INITIALIZER(ALARM_SIG);

static QState Controller_initial(ControllerAo * const me, void const * const par);
static QState Controller_active(ControllerAo * const me, QEvt const * const e);
static QState Controller_unlocked(ControllerAo * const me, QEvt const * const e);
static QState Controller_armed(ControllerAo * const me, QEvt const * const e);
static QState Controller_alarm(ControllerAo * const me, QEvt const * const e);

void Controller_ctor(void)
{
  ControllerAo * const me = &l_ctrl;
  QActive_ctor(&me->super, Q_STATE_CAST(&Controller_initial));
  incident_ctx_init(&me->ctx);
  me->log_seq = 0U;
}

static void controller_post_log(ControllerAo * const me, incident_type_t type)
{
  LogEvt * const le = Q_NEW_X(LogEvt, 1U, LOG_SIG);
  if (le != (LogEvt *)0)
  {
    incident_build_record(&me->ctx, me->log_seq++, BSP_tick_ms(),
                          type, &me->last_imu, me->last_light.raw, &le->rec);
    if (!QACTIVE_POST_X(AO_Logger, &le->super, 1U, &me->super))
    {
      BSP_record_lost_log();
    }
  }
  else
  {
    BSP_record_lost_log();
  }
}

static void controller_handle_button(ControllerAo * const me, uint32_t press_cyc)
{
  uint32_t lat_cyc = BSP_now_cyc() - press_cyc;
  BSP_record_btn_latency(lat_cyc);
  me->ctx.incident_count++;
  controller_post_log(me, INC_MANUAL_BTN);
  char msg[64];
  snprintf(msg, sizeof(msg), "EVT t_us=%lu name=btn_react lat_us=%lu\r\n",
           (unsigned long)BSP_now_us64(),
           (unsigned long)BSP_cyc_to_us(lat_cyc));
  Console_post_reply(&me->super, msg);
}

static QState Controller_initial(ControllerAo * const me, void const * const par)
{
  Q_UNUSED_PAR(par);
  QActive_subscribe(&me->super, SAMPLE_READY_SIG);
  return Q_TRAN(&Controller_unlocked);
}

/* Superstate: handles common commands across unlocked, armed, and alarm substates */
static QState Controller_active(ControllerAo * const me, QEvt const * const e)
{
  Q_REQUIRE(e != (QEvt const *)0);
  switch (e->sig)
  {
    case CMD_MODE_SIG:
    {
      rec_mode_t m = (Q_EVT_CAST(CmdEvt)->arg0 == 1U) ? REC_MODE_SITE : REC_MODE_CARGO;
      incident_set_mode(&me->ctx, m);
      Console_post_reply(&me->super, (m == REC_MODE_SITE) ? "OK MODE=SITE\r\n" : "OK MODE=CARGO\r\n");
      return Q_HANDLED();
    }
    case CMD_STATUS_SIG:
    {
      char msg[64];
      snprintf(msg, sizeof(msg), "STATUS mode=%s seal=%s inc=%lu norm=%lu sc=S%u\r\n",
               incident_mode_str(me->ctx.mode),
               incident_seal_str(me->ctx.seal),
               (unsigned long)me->ctx.incident_count,
               (unsigned long)mpu6050_accel_norm_mg(&me->last_imu),
               (unsigned int)BSP_get_scenario());
      Console_post_reply(&me->super, msg);
      return Q_HANDLED();
    }
    case CMD_CLEAR_SIG:
      me->ctx.incident_count = 0U;
      me->log_seq            = 0U;
      Console_post_reply(&me->super, "OK CLEAR\r\n");
      return Q_HANDLED();
    case SAMPLE_READY_SIG:
    {
      SampleEvt const * const se = Q_EVT_CAST(SampleEvt);
      me->last_imu   = se->imu;
      me->last_light = se->light;
      return Q_HANDLED();
    }
    default:
      return Q_SUPER(&QHsm_top);
  }
}

static QState Controller_unlocked(ControllerAo * const me, QEvt const * const e)
{
  switch (e->sig)
  {
    case Q_ENTRY_SIG:
      me->ctx.seal = SEAL_UNLOCKED;
      BSP_led_arm(false);
      BSP_led_alarm(false);
      BSP_servo_angle(0U);
      return Q_HANDLED();
    case CMD_SEAL_SIG:
      if (incident_seal(&me->ctx, Q_EVT_CAST(CmdEvt)->str))
      {
        Console_post_reply(&me->super, "OK SEAL=ARMED\r\n");
        return Q_TRAN(&Controller_armed);
      }
      Console_post_reply(&me->super, "ERR SEAL=UNLOCKED\r\n");
      return Q_HANDLED();
    case BUTTON_SIG:
      controller_handle_button(me, Q_EVT_CAST(CmdEvt)->arg0);
      return Q_TRAN(&Controller_alarm);
    default:
      return Q_SUPER(&Controller_active);
  }
}

static QState Controller_armed(ControllerAo * const me, QEvt const * const e)
{
  switch (e->sig)
  {
    case Q_ENTRY_SIG:
      me->ctx.seal = SEAL_ARMED;
      BSP_led_arm(true);
      BSP_led_alarm(false);
      BSP_servo_angle(90U);
      return Q_HANDLED();
    case SAMPLE_READY_SIG:
    {
      SampleEvt const * const se = Q_EVT_CAST(SampleEvt);
      me->last_imu   = se->imu;
      me->last_light = se->light;
      incident_type_t inc = incident_eval_imu(&me->ctx, &se->imu);
      if (inc == INC_NONE)
      {
        inc = incident_eval_light(&me->ctx, &se->light);
      }
      if (inc != INC_NONE)
      {
        controller_post_log(me, inc);
        return Q_TRAN(&Controller_alarm);
      }
      return Q_HANDLED();
    }
    case BUTTON_SIG:
      controller_handle_button(me, Q_EVT_CAST(CmdEvt)->arg0);
      return Q_TRAN(&Controller_alarm);
    case CMD_UNSEAL_SIG:
      if (incident_unseal(&me->ctx, Q_EVT_CAST(CmdEvt)->str))
      {
        Console_post_reply(&me->super, "OK SEAL=UNLOCKED\r\n");
        return Q_TRAN(&Controller_unlocked);
      }
      Console_post_reply(&me->super, "ERR SEAL=ARMED\r\n");
      return Q_HANDLED();
    default:
      return Q_SUPER(&Controller_active);
  }
}

static QState Controller_alarm(ControllerAo * const me, QEvt const * const e)
{
  switch (e->sig)
  {
    case Q_ENTRY_SIG:
      me->ctx.seal = SEAL_ALARM;
      BSP_led_alarm(true);
      BSP_servo_angle(180U);
      QACTIVE_PUBLISH(&l_alarm_evt, &me->super);
      return Q_HANDLED();
    case BUTTON_SIG:
      controller_handle_button(me, Q_EVT_CAST(CmdEvt)->arg0);
      return Q_HANDLED();
    case CMD_UNSEAL_SIG:
      if (incident_unseal(&me->ctx, Q_EVT_CAST(CmdEvt)->str))
      {
        Console_post_reply(&me->super, "OK SEAL=UNLOCKED\r\n");
        return Q_TRAN(&Controller_unlocked);
      }
      Console_post_reply(&me->super, "ERR SEAL=ALARM\r\n");
      return Q_HANDLED();
    default:
      return Q_SUPER(&Controller_active);
  }
}
