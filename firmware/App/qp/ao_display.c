#include <stdio.h>
#include "app_ao.h"

Q_DEFINE_THIS_MODULE("ao_display")

typedef struct {
  QActive        super;
  QTimeEvt       tick_te;
  uint8_t        page_idx;
  uint8_t        scenario;
  uint32_t       alarm_cnt;
  mpu6050_data_t last_imu;
  light_sample_t last_light;
} DisplayAo;

static DisplayAo l_display;
QActive * const AO_Display = &l_display.super;

static QState Display_initial(DisplayAo * const me, void const * const par);
static QState Display_idle(DisplayAo * const me, QEvt const * const e);
static QState Display_updating(DisplayAo * const me, QEvt const * const e);

void Display_ctor(void)
{
  DisplayAo * const me = &l_display;
  QActive_ctor(&me->super, Q_STATE_CAST(&Display_initial));
  QTimeEvt_ctorX(&me->tick_te, &me->super, DISPLAY_TICK_SIG, 0U);
  me->page_idx  = 0U;
  me->scenario  = 2U;
  me->alarm_cnt = 0U;
}

static void display_post_page(DisplayAo * const me, uint8_t page)
{
  BusReqEvt * const req = Q_NEW_X(BusReqEvt, 2U, BUS_REQ_SIG);
  if (req == (BusReqEvt *)0)
  {
    return;
  }
  req->replyTo = &me->super;
  req->req_cyc = BSP_now_cyc();
  req->op      = BUS_OP_OLED_PAGE;
  req->page    = page;

  if (page == 0U)
  {
    snprintf(req->text, sizeof(req->text), "QP/C SC:S%u", (unsigned int)me->scenario);
  }
  else if (page == 1U)
  {
    uint16_t alm_short  = (me->alarm_cnt > 9999U) ? 9999U : (uint16_t)me->alarm_cnt;
    uint32_t norm_mg    = mpu6050_accel_norm_mg(&me->last_imu);
    uint16_t norm_short = (norm_mg > 65535U) ? 65535U : (uint16_t)norm_mg;
    snprintf(req->text, sizeof(req->text), "ALM:%u N:%u",
             (unsigned int)alm_short, (unsigned int)norm_short);
  }
  else
  {
    snprintf(req->text, sizeof(req->text), "LGT:%u%%", (unsigned int)me->last_light.percent);
  }

  QACTIVE_POST(AO_Bus, &req->super, &me->super);
}

static QState Display_initial(DisplayAo * const me, void const * const par)
{
  Q_UNUSED_PAR(par);
  QActive_subscribe(&me->super, SAMPLE_READY_SIG);
  QActive_subscribe(&me->super, ALARM_SIG);
  QTimeEvt_armX(&me->tick_te, MS(500U), MS(500U));
  return Q_TRAN(&Display_idle);
}

static QState Display_idle(DisplayAo * const me, QEvt const * const e)
{
  Q_REQUIRE(e != (QEvt const *)0);
  switch (e->sig)
  {
    case SAMPLE_READY_SIG:
    {
      SampleEvt const * const se = Q_EVT_CAST(SampleEvt);
      me->last_imu   = se->imu;
      me->last_light = se->light;
      return Q_HANDLED();
    }
    case ALARM_SIG:
      me->alarm_cnt++;
      return Q_HANDLED();
    case CMD_SCENARIO_SIG:
    {
      me->scenario = (uint8_t)Q_EVT_CAST(CmdEvt)->arg0;
      (void)QTimeEvt_disarm(&me->tick_te);
      uint32_t ms = (me->scenario == 3U) ? 150U : 500U;
      QTimeEvt_armX(&me->tick_te, MS(ms), MS(ms));
      return Q_HANDLED();
    }
    case DISPLAY_TICK_SIG:
      BSP_led_hb_toggle();
      if (me->scenario == 1U)
      {
        return Q_HANDLED();
      }
      me->page_idx = 0U;
      return Q_TRAN(&Display_updating);
    default:
      return Q_SUPER(&QHsm_top);
  }
}

static QState Display_updating(DisplayAo * const me, QEvt const * const e)
{
  switch (e->sig)
  {
    case Q_ENTRY_SIG:
      display_post_page(me, me->page_idx);
      return Q_HANDLED();
    case BUS_DONE_SIG:
      if (++me->page_idx < 3U)
      {
        display_post_page(me, me->page_idx);
        return Q_HANDLED();
      }
      return Q_TRAN(&Display_idle);
    case SAMPLE_READY_SIG:
    {
      SampleEvt const * const se = Q_EVT_CAST(SampleEvt);
      me->last_imu   = se->imu;
      me->last_light = se->light;
      return Q_HANDLED();
    }
    case ALARM_SIG:
      me->alarm_cnt++;
      return Q_HANDLED();
    case CMD_SCENARIO_SIG:
    {
      me->scenario = (uint8_t)Q_EVT_CAST(CmdEvt)->arg0;
      (void)QTimeEvt_disarm(&me->tick_te);
      uint32_t ms = (me->scenario == 3U) ? 150U : 500U;
      QTimeEvt_armX(&me->tick_te, MS(ms), MS(ms));
      return Q_HANDLED();
    }
    case DISPLAY_TICK_SIG:
      return Q_HANDLED(); /* Already updating; skip overlapping tick */
    default:
      return Q_SUPER(&QHsm_top);
  }
}
