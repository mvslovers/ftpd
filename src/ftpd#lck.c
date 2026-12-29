/*
** FTPD Data Set Lock, see ftpd#lck.h.
*/
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <mvs/enq.h>
#include <mvs/lock.h>

#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#log.h"
#include "ftpd#lck.h"

#define LCK_POLL_USEC   100000U
#define LCK_POLLS       (FTPD_LCK_SECONDS * 10)

/* What ENQ RET=USE answers */
#define LCK_RC_GOT      0
#define LCK_RC_BUSY     4       /* another task has it              */
#define LCK_RC_OWN      8       /* this task has it already         */

/* What DEQ RET=HAVE answers for an ENQ the task does not hold */
#define LCK_DEQ_NOTHELD 8

/* --------------------------------------------------------------------
** The line: sessions that wait for a data set lock, oldest first.  An entry
** is the session itself, named by sess->lock_rname.
** ----------------------------------------------------------------- */
static void
queue_join(ftpd_session_t *sess)
{
    ftpd_server_t *server = sess->server;
    ftpd_session_t **at;

    lock(&server->lck_qlock, LOCK_EXC);
    for (at = &server->lck_queue; *at; at = &(*at)->lck_next)
        ;
    sess->lck_next = NULL;
    *at = sess;
    unlock(&server->lck_qlock, LOCK_EXC);
}

/* Takes the session out of the line; does nothing when it is not in it. */
static void
queue_leave(ftpd_session_t *sess)
{
    ftpd_server_t *server = sess->server;
    ftpd_session_t **at;

    lock(&server->lck_qlock, LOCK_EXC);
    for (at = &server->lck_queue; *at; at = &(*at)->lck_next) {
        if (*at == sess) {
            *at = sess->lck_next;
            break;
        }
    }
    sess->lck_next = NULL;
    unlock(&server->lck_qlock, LOCK_EXC);
}

/* Is nobody ahead of this session for the same data set? */
static int
queue_first(ftpd_session_t *sess)
{
    ftpd_server_t *server = sess->server;
    ftpd_session_t *q;
    int first = 1;

    lock(&server->lck_qlock, LOCK_EXC);
    for (q = server->lck_queue; q && q != sess; q = q->lck_next) {
        if (strcmp(q->lock_rname, sess->lock_rname) == 0) {
            first = 0;
            break;
        }
    }
    unlock(&server->lck_qlock, LOCK_EXC);

    return first;
}

/* --------------------------------------------------------------------
** DEQ of the name the session carries.
**
** An ENQ that cannot be released stays with the worker task, which lives
** on: every later writer of the data set is answered 450 until FTPD is
** restarted, so it is logged.  Not held is no error when the session was
** still waiting for it, as after an ABEND there.
** ----------------------------------------------------------------- */
static void
deq_lock(ftpd_session_t *sess)
{
    int rc;

    rc = DEQ(FTPD_LCK_QNAME, sess->lock_rname, ENQ_SYSTEM | ENQ_HAVE);
    if (rc != 0 && (sess->lock_held || rc != LCK_DEQ_NOTHELD))
        ftpd_log(LOG_ERROR, "%s: DEQ for %.*s rc=%d, writers of it may be "
                 "refused until FTPD is restarted", __func__,
                 (int)strcspn(sess->lock_rname, " "), sess->lock_rname, rc);
    sess->lock_held = 0;
}

int
ftpd_lck_acquire(ftpd_session_t *sess, const char *dsn)
{
    char rname[FTPD_RNM_LEN + 1];
    time_t start;
    int result;
    int rc;
    int i;

    if (sess->lock_rname[0] || ftpd_rnm_dsn(rname, dsn) != 0) {
        ftpd_log(LOG_ERROR, "%s: no lock for '%s', holding '%s'", __func__,
                 dsn, sess->lock_rname);
        return FTPD_LCK_FAILED;
    }

    /* Named before it is asked for: an ABEND in between leaves recovery a
    ** name to release, and releasing what is not held does nothing. */
    memcpy(sess->lock_rname, rname, sizeof(sess->lock_rname));
    queue_join(sess);
    start = time(NULL);

    for (i = 0; ; i++) {
        rc = LCK_RC_BUSY;
        if (queue_first(sess))
            rc = ENQ(FTPD_LCK_QNAME, sess->lock_rname,
                     ENQ_EXC | ENQ_SYSTEM | ENQ_USE);
        if (rc == LCK_RC_GOT || rc == LCK_RC_OWN) {
            if (rc == LCK_RC_OWN)
                ftpd_log(LOG_ERROR, "%s: '%s' was still held by this task",
                         __func__, dsn);
            sess->lock_held = 1;
            /* A shutdown ends the upload that was holding the lock, so
            ** getting it can mean just that.  No new upload is started
            ** then: it would be cut off half way. */
            if (sess->server->flags & FTPD_QUIESCE) {
                deq_lock(sess);
                result = FTPD_LCK_STOPPING;
                break;
            }
            queue_leave(sess);
            return FTPD_LCK_HELD;
        }
        if (rc != LCK_RC_BUSY) {
            ftpd_log(LOG_ERROR, "%s: ENQ for '%s' rc=%d", __func__, dsn, rc);
            result = FTPD_LCK_FAILED;
            break;
        }
        if (sess->server->flags & FTPD_QUIESCE) {
            result = FTPD_LCK_STOPPING;
            break;
        }
        /* 100 polls are 10 seconds, on a busy system more: the clock ends
        ** the wait before a client gives up on the reply. */
        if (i >= LCK_POLLS || time(NULL) - start > FTPD_LCK_SECONDS) {
            result = FTPD_LCK_BUSY;
            break;
        }
        usleep(LCK_POLL_USEC);
    }

    queue_leave(sess);
    sess->lock_rname[0] = '\0';

    return result;
}

void
ftpd_lck_release(ftpd_session_t *sess)
{
    if (!sess->lock_rname[0])
        return;

    /* After an ABEND while waiting the session is still in the line, maybe
    ** with the line's own ENQ held. */
    unlock(&sess->server->lck_qlock, LOCK_EXC);
    queue_leave(sess);

    deq_lock(sess);
    sess->lock_rname[0] = '\0';
}
