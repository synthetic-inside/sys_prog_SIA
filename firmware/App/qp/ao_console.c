#include <string.h>
#include "app_ao.h"

Q_DEFINE_THIS_MODULE("ao_console")

typedef struct {
  QActive  super;
  QTimeEvt bench_te;
  uint8_t  bench_step;
} ConsoleAo;

static ConsoleAo l_console;
QActive * const AO_Console = &l_console.super;

static QEvt const l_status_evt    = QEVT_INITIALIZER(CMD_STATUS_SIG);
static QEvt const l_clear_evt     = QEVT_INITIALIZER(CMD_CLEAR_SIG);
static QEvt const l_log_scan_evt  = QEVT_INITIALIZER(CMD_LOG_SCAN_SIG);
static QEvt const l_fault_i2c_evt = QEVT_INITIALIZER(CMD_FAULT_I2C_SIG);

extern uint16_t Logger_get_defer_min(void);

static QState Console_initial(ConsoleAo * const me, void const * const par);
static QState Console_active(ConsoleAo * const me, QEvt const * const e);

void Console_ctor(void)
{
  QActive_ctor(&l_console.super, Q_STATE_CAST(&Console_initial));
  QTimeEvt_ctorX(&l_console.bench_te, &l_console.super, BENCH_TICK_SIG, 0U);
  l_console.bench_step = 0U;
}

void Console_post_reply(QActive * const sender, const char *text)
{
  Q_UNUSED_PAR(sender);
  TextEvt * const te = Q_NEW_X(TextEvt, 1U, REPLY_SIG);
  if (te != (TextEvt *)0)
  {
    strncpy(te->text, text, sizeof(te->text) - 1U);
    te->text[sizeof(te->text) - 1U] = '\0';
    (void)QACTIVE_POST_X(AO_Console, &te->super, 1U, sender);
  }
}

static void console_dispatch_line(ConsoleAo * const me, const char *cmd)
{
  Q_UNUSED_PAR(me);
  if (strcmp(cmd, "STATUS") == 0)
  {
    QACTIVE_POST(AO_Controller, &l_status_evt, &me->super);
  }
  else if (strcmp(cmd, "MODE CARGO") == 0 || strcmp(cmd, "MODE SITE") == 0)
  {
    CmdEvt * const ce = Q_NEW(CmdEvt, CMD_MODE_SIG);
    ce->arg0 = (strcmp(cmd, "MODE SITE") == 0) ? 1U : 0U;
    QACTIVE_POST(AO_Controller, &ce->super, &me->super);
  }
  else if (strncmp(cmd, "SEAL ", 5U) == 0)
  {
    CmdEvt * const ce = Q_NEW(CmdEvt, CMD_SEAL_SIG);
    strncpy(ce->str, cmd + 5, sizeof(ce->str) - 1U);
    ce->str[sizeof(ce->str) - 1U] = '\0';
    QACTIVE_POST(AO_Controller, &ce->super, &me->super);
  }
  else if (strncmp(cmd, "UNSEAL ", 7U) == 0)
  {
    CmdEvt * const ce = Q_NEW(CmdEvt, CMD_UNSEAL_SIG);
    strncpy(ce->str, cmd + 7, sizeof(ce->str) - 1U);
    ce->str[sizeof(ce->str) - 1U] = '\0';
    QACTIVE_POST(AO_Controller, &ce->super, &me->super);
  }
  else if (strcmp(cmd, "LOG") == 0)
  {
    QACTIVE_POST(AO_Logger, &l_log_scan_evt, &me->super);
  }
  else if (strcmp(cmd, "CLEAR") == 0)
  {
    QACTIVE_POST(AO_Controller, &l_clear_evt, &me->super);
    QACTIVE_POST(AO_Logger,     &l_clear_evt, &me->super);
  }
  else if (strcmp(cmd, "STATS") == 0)
  {
    BSP_print_stats();
  }
  else if (strcmp(cmd, "TASKS") == 0)
  {
    BSP_print_tasks();
  }
  else if (strcmp(cmd, "STACK") == 0)
  {
    BSP_print_stack();
  }
  else if (strcmp(cmd, "MEM") == 0)
  {
    BSP_print_mem();
  }
  else if (strcmp(cmd, "QSTAT") == 0)
  {
    BSP_print_qstat(Logger_get_defer_min());
  }
  else if (strcmp(cmd, "RESET_STATS") == 0)
  {
    BSP_reset_stats();
    BSP_uart_print("OK RESET_STATS\r\n");
  }
  else if (strcmp(cmd, "SCENARIO S1") == 0 ||
           strcmp(cmd, "SCENARIO S2") == 0 ||
           strcmp(cmd, "SCENARIO S3") == 0)
  {
    uint8_t sc = (uint8_t)(cmd[10] - '0');
    BSP_set_scenario(sc);
    BSP_reset_stats();
    CmdEvt * const ce1 = Q_NEW(CmdEvt, CMD_SCENARIO_SIG);
    ce1->arg0 = sc;
    QACTIVE_POST(AO_Display, &ce1->super, &me->super);
    CmdEvt * const ce2 = Q_NEW(CmdEvt, CMD_SCENARIO_SIG);
    ce2->arg0 = sc;
    QACTIVE_POST(AO_Logger, &ce2->super, &me->super);
    BSP_uart_print(sc == 1U ? "OK SCENARIO=S1\r\n" :
                   (sc == 2U ? "OK SCENARIO=S2\r\n" : "OK SCENARIO=S3\r\n"));
  }
  else if (strcmp(cmd, "FAULT I2C") == 0)
  {
    QACTIVE_POST(AO_Bus, &l_fault_i2c_evt, &me->super);
  }
  else
  {
    BSP_uart_print("ERR unknown_cmd\r\n");
  }
  BSP_record_cmd_done();
}

static QState Console_initial(ConsoleAo * const me, void const * const par)
{
  Q_UNUSED_PAR(par);
  return Q_TRAN(&Console_active);
}

static QState Console_active(ConsoleAo * const me, QEvt const * const e)
{
  Q_REQUIRE(e != (QEvt const *)0);
  switch (e->sig)
  {
    case Q_ENTRY_SIG:
      me->bench_step = 0U;
      QTimeEvt_armX(&me->bench_te, MS(200U), 0U);
      return Q_HANDLED();
    case BENCH_TICK_SIG:
      if (me->bench_step == 0U)
      {
        BSP_uart_print("=== BENCH S1 (6s) ===\r\n");
        console_dispatch_line(me, "SCENARIO S1");
        me->bench_step = 1U;
        QTimeEvt_armX(&me->bench_te, MS(6000U), 0U);
      }
      else if (me->bench_step == 1U)
      {
        BSP_uart_print("=== S1 RESULTS ===\r\n");
        console_dispatch_line(me, "STATS");
        console_dispatch_line(me, "MEM");
        me->bench_step = 2U;
        QTimeEvt_armX(&me->bench_te, MS(100U), 0U);
      }
      else if (me->bench_step == 2U)
      {
        console_dispatch_line(me, "TASKS");
        console_dispatch_line(me, "STACK");
        console_dispatch_line(me, "QSTAT");
        me->bench_step = 3U;
        QTimeEvt_armX(&me->bench_te, MS(100U), 0U);
      }
      else if (me->bench_step == 3U)
      {
        BSP_uart_print("=== BENCH S2 (6s) ===\r\n");
        console_dispatch_line(me, "SCENARIO S2");
        me->bench_step = 4U;
        QTimeEvt_armX(&me->bench_te, MS(6000U), 0U);
      }
      else if (me->bench_step == 4U)
      {
        BSP_uart_print("=== S2 RESULTS ===\r\n");
        console_dispatch_line(me, "STATUS");
        console_dispatch_line(me, "STATS");
        me->bench_step = 5U;
        QTimeEvt_armX(&me->bench_te, MS(100U), 0U);
      }
      else if (me->bench_step == 5U)
      {
        console_dispatch_line(me, "FAULT I2C");
        console_dispatch_line(me, "LOG");
        me->bench_step = 6U;
        QTimeEvt_armX(&me->bench_te, MS(1000U), 0U);
      }
      else if (me->bench_step == 6U)
      {
        BSP_uart_print("=== BENCH S3 (12s) - PRESS RED EVENT BUTTON NOW! ===\r\n");
        console_dispatch_line(me, "SCENARIO S3");
        me->bench_step = 7U;
        QTimeEvt_armX(&me->bench_te, MS(12000U), 0U);
      }
      else if (me->bench_step == 7U)
      {
        BSP_uart_print("=== S3 RESULTS ===\r\n");
        console_dispatch_line(me, "STATS");
        console_dispatch_line(me, "MEM");
        me->bench_step = 8U;
        QTimeEvt_armX(&me->bench_te, MS(100U), 0U);
      }
      else if (me->bench_step == 8U)
      {
        console_dispatch_line(me, "TASKS");
        console_dispatch_line(me, "STACK");
        me->bench_step = 9U;
        QTimeEvt_armX(&me->bench_te, MS(100U), 0U);
      }
      else if (me->bench_step == 9U)
      {
        console_dispatch_line(me, "QSTAT");
        BSP_uart_print("=== BENCH DONE ===\r\n");
        me->bench_step = 10U;
      }
      return Q_HANDLED();
    case LINE_SIG:
      console_dispatch_line(me, Q_EVT_CAST(TextEvt)->text);
      return Q_HANDLED();
    case REPLY_SIG:
      /* AO_Console is the sole owner of USART1 TX: no uartMutex needed */
      BSP_uart_print(Q_EVT_CAST(TextEvt)->text);
      return Q_HANDLED();
    default:
      return Q_SUPER(&QHsm_top);
  }
}
