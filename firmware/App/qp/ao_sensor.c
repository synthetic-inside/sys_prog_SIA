#include "app_ao.h"

Q_DEFINE_THIS_MODULE("ao_sensor")

#define SENSOR_FAIL_LIMIT 3U

typedef struct {
  QActive        super;
  QTimeEvt       tick_te;
  QTimeEvt       retry_te;
  uint8_t        fails;
  uint8_t        light_div;
  light_sample_t last_light;
} SensorAo;

static SensorAo l_sensor;
QActive * const AO_Sensor = &l_sensor.super;

static QState Sensor_initial(SensorAo * const me, void const * const par);
static QState Sensor_idle(SensorAo * const me, QEvt const * const e);
static QState Sensor_waiting(SensorAo * const me, QEvt const * const e);
static QState Sensor_fault(SensorAo * const me, QEvt const * const e);

void Sensor_ctor(void)
{
  SensorAo * const me = &l_sensor;
  QActive_ctor(&me->super, Q_STATE_CAST(&Sensor_initial));
  QTimeEvt_ctorX(&me->tick_te,  &me->super, SENSOR_TICK_SIG,  0U);
  QTimeEvt_ctorX(&me->retry_te, &me->super, SENSOR_RETRY_SIG, 0U);
  me->fails     = 0U;
  me->light_div = 0U;
}

static void sensor_request_mpu(SensorAo * const me)
{
  BusReqEvt * const req = Q_NEW(BusReqEvt, BUS_REQ_SIG);
  req->replyTo = &me->super;
  req->req_cyc = BSP_now_cyc();
  req->op      = BUS_OP_MPU_READ;
  req->page    = 0U;
  req->text[0] = '\0';
  QACTIVE_POST(AO_Bus, &req->super, &me->super);
}

static QState Sensor_initial(SensorAo * const me, void const * const par)
{
  Q_UNUSED_PAR(par);
  QTimeEvt_armX(&me->tick_te, MS(10U), MS(10U)); /* Strict 10 ms period (FR-02) */
  return Q_TRAN(&Sensor_idle);
}

static QState Sensor_idle(SensorAo * const me, QEvt const * const e)
{
  Q_REQUIRE(e != (QEvt const *)0);
  switch (e->sig)
  {
    case SENSOR_TICK_SIG:
      BSP_record_imu_jitter(BSP_now_cyc());
      if (++me->light_div >= 10U)
      {
        me->light_div = 0U;
        (void)BSP_hw_light_read(&me->last_light);
      }
      sensor_request_mpu(me);
      return Q_TRAN(&Sensor_waiting);
    default:
      return Q_SUPER(&QHsm_top);
  }
}

static QState Sensor_waiting(SensorAo * const me, QEvt const * const e)
{
  switch (e->sig)
  {
    case BUS_DONE_SIG:
    {
      BusDoneEvt const * const done = Q_EVT_CAST(BusDoneEvt);
      BSP_record_bus_wait(BSP_now_cyc() - done->req_cyc);

      if (done->status == BUS_OK)
      {
        me->fails = 0U;
        /* Reserve 10 blocks in Pool 1 for Bus/Cmd/Button events (PSiCC2 event-pool margin) */
        SampleEvt * const se = Q_NEW_X(SampleEvt, 10U, SAMPLE_READY_SIG);
        if (se != (SampleEvt *)0)
        {
          se->imu   = done->imu;
          se->light = me->last_light;
          QACTIVE_PUBLISH(&se->super, &me->super);
        }
        return Q_TRAN(&Sensor_idle);
      }
      if (++me->fails >= SENSOR_FAIL_LIMIT)
      {
        return Q_TRAN(&Sensor_fault);
      }
      return Q_TRAN(&Sensor_idle);
    }
    case SENSOR_TICK_SIG:
      /* Bus reply still in flight; ignore overlapping tick cleanly */
      return Q_HANDLED();
    default:
      return Q_SUPER(&QHsm_top);
  }
}

static QState Sensor_fault(SensorAo * const me, QEvt const * const e)
{
  switch (e->sig)
  {
    case Q_ENTRY_SIG:
      QTimeEvt_armX(&me->retry_te, MS(100U), MS(100U));
      return Q_HANDLED();
    case Q_EXIT_SIG:
      (void)QTimeEvt_disarm(&me->retry_te);
      me->fails = 0U;
      return Q_HANDLED();
    case SENSOR_RETRY_SIG:
      sensor_request_mpu(me);
      return Q_HANDLED();
    case BUS_DONE_SIG:
      if (Q_EVT_CAST(BusDoneEvt)->status == BUS_OK)
      {
        return Q_TRAN(&Sensor_idle);
      }
      return Q_HANDLED();
    case SENSOR_TICK_SIG:
      return Q_HANDLED(); /* Suppressed while sensor is in fault */
    default:
      return Q_SUPER(&QHsm_top);
  }
}
