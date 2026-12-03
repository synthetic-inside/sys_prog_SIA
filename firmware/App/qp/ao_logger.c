#include <stdio.h>
#include "app_ao.h"

Q_DEFINE_THIS_MODULE("ao_logger")

typedef struct {
  QActive           super;
  QTimeEvt          poll_te;
  QEQueue           defer_q;
  QEvtPtr           defer_sto[8];
  incident_record_t cur_rec;
  uint8_t           chunks_left;
  uint8_t           scenario;
} LoggerAo;

static LoggerAo l_logger;
QActive * const AO_Logger = &l_logger.super;

static QState Logger_initial(LoggerAo * const me, void const * const par);
static QState Logger_idle(LoggerAo * const me, QEvt const * const e);
static QState Logger_writing(LoggerAo * const me, QEvt const * const e);

void Logger_ctor(void)
{
  LoggerAo * const me = &l_logger;
  QActive_ctor(&me->super, Q_STATE_CAST(&Logger_initial));
  QTimeEvt_ctorX(&me->poll_te, &me->super, LOG_POLL_SIG, 0U);
  QEQueue_init(&me->defer_q, me->defer_sto, Q_DIM(me->defer_sto));
  me->chunks_left = 0U;
  me->scenario    = 2U;
}

uint16_t Logger_get_defer_min(void)
{
  return (uint16_t)l_logger.defer_q.nMin;
}

static QState Logger_initial(LoggerAo * const me, void const * const par)
{
  Q_UNUSED_PAR(par);
  QActive_subscribe(&me->super, ALARM_SIG);
  return Q_TRAN(&Logger_idle);
}

static QState Logger_idle(LoggerAo * const me, QEvt const * const e)
{
  Q_REQUIRE(e != (QEvt const *)0);
  switch (e->sig)
  {
    case Q_ENTRY_SIG:
      /* Recall any deferred LOG events now that Logger is idle */
      (void)QActive_recall(&me->super, &me->defer_q);
      if (me->scenario == 3U)
      {
        QTimeEvt_armX(&me->poll_te, MS(50U), 0U);
      }
      return Q_HANDLED();
    case Q_EXIT_SIG:
      (void)QTimeEvt_disarm(&me->poll_te);
      return Q_HANDLED();
    case LOG_SIG:
      me->cur_rec     = Q_EVT_CAST(LogEvt)->rec;
      me->chunks_left = (me->scenario == 3U) ? 4U : 1U;
      return Q_TRAN(&Logger_writing);
    case LOG_POLL_SIG:
      if (me->scenario == 3U)
      {
        me->cur_rec.magic = INCIDENT_MAGIC;
        me->chunks_left   = 4U;
        return Q_TRAN(&Logger_writing);
      }
      return Q_HANDLED();
    case CMD_SCENARIO_SIG:
      me->scenario = (uint8_t)Q_EVT_CAST(CmdEvt)->arg0;
      (void)QTimeEvt_disarm(&me->poll_te);
      if (me->scenario == 3U)
      {
        QTimeEvt_armX(&me->poll_te, MS(50U), 0U);
      }
      return Q_HANDLED();
    case CMD_LOG_SCAN_SIG:
    {
      uint32_t crc_err = 0U, head = 0U;
      uint32_t valid = BSP_hw_journal_scan(&crc_err, &head);
      char msg[64];
      snprintf(msg, sizeof(msg), "LOG valid=%lu crc_err=%lu head=%lu\r\n",
               (unsigned long)valid, (unsigned long)crc_err, (unsigned long)head);
      Console_post_reply(&me->super, msg);
      return Q_HANDLED();
    }
    case CMD_CLEAR_SIG:
      BSP_hw_journal_clear();
      return Q_HANDLED();
    default:
      return Q_SUPER(&QHsm_top);
  }
}

static QState Logger_writing(LoggerAo * const me, QEvt const * const e)
{
  switch (e->sig)
  {
    case Q_ENTRY_SIG:
    {
      /* Write one 512 B block per RTC step; remaining blocks scheduled via QTimeEvt (no blocking loop) */
      uint32_t t0 = BSP_now_cyc();
      (void)BSP_hw_journal_append(&me->cur_rec);
      BSP_record_sd_write(BSP_now_cyc() - t0);
      if (me->chunks_left > 0U)
      {
        me->chunks_left--;
      }
      /* Yield 40 ms between 512 B chunks so lower-prio AO_Display drains SAMPLE_READY bursts */
      QTimeEvt_armX(&me->poll_te, MS(40U), 0U);
      return Q_HANDLED();
    }
    case Q_EXIT_SIG:
      (void)QTimeEvt_disarm(&me->poll_te);
      return Q_HANDLED();
    case LOG_POLL_SIG:
      if (me->chunks_left > 0U)
      {
        return Q_TRAN(&Logger_writing); /* Next chunk as separate RTC step */
      }
      return Q_TRAN(&Logger_idle);
    case LOG_SIG:
      /* Defer incoming LOG events instead of blocking */
      if (!QActive_defer(&me->super, &me->defer_q, e))
      {
        BSP_record_lost_log();
      }
      return Q_HANDLED();
    case CMD_SCENARIO_SIG:
      me->scenario = (uint8_t)Q_EVT_CAST(CmdEvt)->arg0;
      return Q_HANDLED();
    default:
      return Q_SUPER(&QHsm_top);
  }
}
