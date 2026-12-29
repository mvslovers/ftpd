/* TSTLCK.C
** Test for the data set lock (ftpd#520): a DEQ that fails is logged.
**
** The worker task lives on, so an ENQ it could not release stays held: every
** later writer of that data set is answered 450 until FTPD is restarted.
** Without a log line nothing says why.
**
** The test compiles ftpd#lck.c into this program with ENQ/DEQ and the log
** replaced, so that each return code can be chosen and nothing is ever
** enqueued.
**
** MVS only: ftpd#lck.c needs the MVS headers.
*/
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#log.h"
#include "ftpd#lck.h"
#include <mvs/enq.h>
#include <mbtcheck.h>

#define DSN     "IBMUSER.FTPD.TLCK"

static int      rc_enq;             /* answer of ENQ                */
static int      rc_deq;             /* answer of DEQ                */
static int      deqs;
static int      errors;             /* LOG_ERROR lines              */
static char     last_error[256];

static int
tstlck_enqdeq(const char *qn, const char *rn, unsigned options, int deq)
{
    (void)qn; (void)rn; (void)options;

    if (!deq)
        return rc_enq;
    deqs++;
    return rc_deq;
}

static void
tstlck_log(int level, const char *fmt, ...)
{
    va_list ap;

    if (level != LOG_ERROR)
        return;
    errors++;
    va_start(ap, fmt);
    vsnprintf(last_error, sizeof(last_error), fmt, ap);
    va_end(ap);
}

#define __enqdeq    tstlck_enqdeq
#define ftpd_log    tstlck_log
#include "../src/ftpd#lck.c"

static ftpd_server_t    server;
static ftpd_session_t   session;

static void
arm(int enq, int deq)
{
    rc_enq = enq;
    rc_deq = deq;
    deqs = 0;
    errors = 0;
    last_error[0] = '\0';
}

/* Is there one error line, with the data set and the return code? */
static int
reported(const char *rc)
{
    return errors == 1 && strstr(last_error, DSN " ") != NULL
        && strstr(last_error, rc) != NULL;
}

int
main(void)
{
    session.server = &server;

    arm(0, 0);
    CHECK(ftpd_lck_acquire(&session, DSN) == FTPD_LCK_HELD, "the lock is had");
    ftpd_lck_release(&session);
    CHECK(deqs == 1 && errors == 0, "a release that works says nothing");
    CHECK(session.lock_rname[0] == '\0', "the session names no lock");

    arm(0, 8);
    CHECK(ftpd_lck_acquire(&session, DSN) == FTPD_LCK_HELD, "the lock is had");
    ftpd_lck_release(&session);
    CHECK(reported("rc=8"), "DEQ rc 8 of a held lock is logged");
    CHECK(session.lock_rname[0] == '\0', "the next command is not refused");

    arm(8, 4);
    CHECK(ftpd_lck_acquire(&session, DSN) == FTPD_LCK_HELD,
          "a lock the task still held is taken over");
    errors = 0;                     /* the line about that */
    ftpd_lck_release(&session);
    CHECK(reported("rc=4"), "DEQ rc 4 is logged");

    /* What an ABEND while waiting leaves: the name, and nothing enqueued */
    arm(0, 8);
    ftpd_rnm_dsn(session.lock_rname, DSN);
    ftpd_lck_release(&session);
    CHECK(deqs == 1 && errors == 0, "not held after waiting is no error");

    arm(0, 4);
    ftpd_rnm_dsn(session.lock_rname, DSN);
    ftpd_lck_release(&session);
    CHECK(reported("rc=4"), "any other code is, held or not");

    /* FTPD stopping: the lock is had and given back at once */
    server.flags |= FTPD_QUIESCE;
    arm(0, 8);
    CHECK(ftpd_lck_acquire(&session, DSN) == FTPD_LCK_STOPPING,
          "no upload is started during a shutdown");
    CHECK(deqs == 1 && reported("rc=8"), "a DEQ that fails there is logged");

    return mbt_test_summary("TSTLCK");
}
