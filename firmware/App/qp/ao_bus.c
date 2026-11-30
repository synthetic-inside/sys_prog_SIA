#include <stdio.h>
#include "app_ao.h"

Q_DEFINE_THIS_MODULE("ao_bus")

#define BUS_FAULT_THRESHOLD 3U

typedef struct {
  QActive  super;
  QTimeEvt recover_te;
  uint8_t  err_streak;
} BusAo;

static BusAo l_bus;
QActive * const AO_Bus = &l_bus.super;

static QState Bus_initial(BusAo * const me, void const * const par);
static QState Bus_serving(BusAo * const me, QEvt const * const e);
static QState Bus_fault(BusAo * const me, QEvt const * const e);

void Bus_ctor(void)
{
  BusAo * const me = &l_bus;
  QActive_ctor(&me->super, Q_STATE_CAST(&Bus_initial));
  QTimeEvt_ctorX(&me->recover_te, &me->super, BUS_RECOVER_SIG, 0U);
  me->err_streak = 0U;
}

static QState Bus_initial(BusAo * const me, void const * const par)
{
  Q_UNUSED_PAR(par);
  me->err_streak = 0U;
  return Q_TRAN(&Bus_serving);
}

static QState Bus_serving(BusAo * const me, QEvt const * const e)
{
  Q_REQUIRE(e != (QEvt const *)0);
  switch (e->sig)
  {
    case BUS_REQ_SIG:
    {
      BusReqEvt const * const req = Q_EVT_CAST(BusReqEvt);
      BusDoneEvt * const done = Q_NEW(BusDoneEvt, BUS_DONE_SIG);
      done->req_cyc = req->req_cyc;
      done->status  = BUS_ERR_PARAM;

      if (req->op == BUS_OP_MPU_READ)
      {
        done->status = BSP_hw_mpu_read(&done->imu);
      }
      else if (req->op == BUS_OP_OLED_PAGE)
      {
        uint32_t t0 = BSP_now_cyc();
        done->status = BSP_hw_oled_page(req->page, req->text);
        BSP_record_oled_step(BSP_now_cyc() - t0);
      }
      else if (req->op == BUS_OP_FAULT_PROBE)
      {
        done->status = BSP_hw_i2c_fault_probe();
      }

      if (req->replyTo != (QActive *)0)
      {
        QACTIVE_POST(req->replyTo, &done->super, &me->super);
      }

      if (done->status != BUS_OK)
      {
        if (++me->err_streak >= BUS_FAULT_THRESHOLD)
        {
          return Q_TRAN(&Bus_fault);
        }
      }
      else
      {
        me->err_streak = 0U;
      }
      return Q_HANDLED();
    }
    case CMD_FAULT_I2C_SIG:
    {
      uint32_t t0 = BSP_now_cyc();
      bus_status_t st = BSP_hw_i2c_fault_probe();
      char msg[64];
      snprintf(msg, sizeof(msg), "FAULT iface=I2C st=%d block_us=%lu owner=AO_Bus\r\n",
               (int)st, (unsigned long)BSP_cyc_to_us(BSP_now_cyc() - t0));
      Console_post_reply(&me->super, msg);
      return Q_HANDLED();
    }
    default:
      return Q_SUPER(&QHsm_top);
  }
}

static QState Bus_fault(BusAo * const me, QEvt const * const e)
{
  switch (e->sig)
  {
    case Q_ENTRY_SIG:
      /* Schedule bus recovery after 10 ms without blocking any AO */
      QTimeEvt_armX(&me->recover_te, MS(10U), 0U);
      return Q_HANDLED();
    case Q_EXIT_SIG:
      (void)QTimeEvt_disarm(&me->recover_te);
      me->err_streak = 0U;
      return Q_HANDLED();
    case BUS_REQ_SIG:
    {
      /* Fail fast: reply immediately with BUS_ERR_IO so clients never hang */
      BusReqEvt const * const req = Q_EVT_CAST(BusReqEvt);
      if (req->replyTo != (QActive *)0)
      {
        BusDoneEvt * const done = Q_NEW(BusDoneEvt, BUS_DONE_SIG);
        done->req_cyc = req->req_cyc;
        done->status  = BUS_ERR_IO;
        QACTIVE_POST(req->replyTo, &done->super, &me->super);
      }
      return Q_HANDLED();
    }
    case BUS_RECOVER_SIG:
      return Q_TRAN(&Bus_serving);
    default:
      return Q_SUPER(&QHsm_top);
  }
}
