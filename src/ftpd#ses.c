/*
** FTPD Session Handler
**
** Per-connection state machine and thread lifecycle.
** Each FTP client runs in its own thdmgr worker thread.
*/
#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#lin.h"               /* command line assembly           */
#include "ftpd#msk.h"               /* what the trace may record       */
#include "ftpd#rln.h"               /* reply line, cut to the buffer   */
#include "ftpd#aut.h"               /* identity window for the scratch */
#include "ftpd#mvs.h"               /* ftpd_mvs_scratch()              */
#include "ftpd#lck.h"               /* data set lock of an upload      */
#include "ftpd#cmd.h"
#include "ftpd#abd.h"               /* is the abandoned DD still held? */
#include "ftpd#abc.h"               /* ABEND code text for the WTOs    */
#include "ftpd#dat.h"
#include "ftpd#ufs.h"
#include "libufs.h"                 /* UFSFILE, ufs_fclose()          */
#include <mvs/lock.h>               /* unlock() — identity window ENQ */
#include <mvs/file.h>               /* __fabandon()                   */
#include <mvs/dd.h>                 /* __tiot()                       */
#include <sys/socket.h>
#include <sys/select.h>
#include <mvs/socket.h>

/* --------------------------------------------------------------------
** Allocate and initialize a new session
** ----------------------------------------------------------------- */
ftpd_session_t *
ftpd_session_new(ftpd_server_t *server, int sock)
{
    ftpd_session_t *sess;

    sess = calloc(1, sizeof(ftpd_session_t));
    if (!sess) {
        ftpd_log(LOG_ERROR, "%s: calloc failed", __func__);
        return NULL;
    }

    strcpy(sess->eye, FTPD_SES_EYE);
    sess->ctrl_sock = sock;
    sess->data_sock = -1;
    sess->pasv_sock = -1;
    sess->data_mode = DATA_NONE;
    sess->state = SESS_GREETING;
    sess->filetype = FT_SEQ;
    sess->fsmode = FS_MVS;
    sess->prev_fsmode = FS_MVS;
    sess->type = XFER_TYPE_A;
    sess->stru = XFER_STRU_F;
    sess->authenticated = 0;
    sess->auth_attempts = 0;
    sess->acee = NULL;
    sess->rest_offset = 0;
    sess->ufs = NULL;
    strcpy(sess->ufs_cwd, "/");
    sess->server = server;

    /* Set default allocation from server config */
    strcpy(sess->alloc.recfm, server->config.defaults.recfm);
    sess->alloc.lrecl = server->config.defaults.lrecl;
    sess->alloc.blksize = server->config.defaults.blksize;
    sess->alloc.primary = server->config.defaults.primary;
    sess->alloc.secondary = server->config.defaults.secondary;
    strcpy(sess->alloc.spacetype, server->config.defaults.spacetype);
    strcpy(sess->alloc.volume, server->config.defaults.volume);
    strcpy(sess->alloc.unit, server->config.defaults.unit);
    sess->alloc.dirblks = server->config.defaults.directory;
    sess->alloc.retpd = 0;

    return sess;
}

static int ftpd_session_reset_reported(ftpd_session_t *sess);

/* --------------------------------------------------------------------
** Free session resources
** ----------------------------------------------------------------- */
void
ftpd_session_free(ftpd_session_t *sess)
{
    if (!sess)
        return;

    if (sess->data_sock >= 0)
        closesocket(sess->data_sock);
    if (sess->pasv_sock >= 0)
        closesocket(sess->pasv_sock);
    if (sess->ctrl_sock >= 0)
        closesocket(sess->ctrl_sock);

    ftpd_ufs_free(sess);

    ftpd_lck_release(sess);

    /* An identity reset that failed (FTPD077E) can leave ASXBSENV on this
    ** session's ACEE, and racf_logout() would then clear the field to zero,
    ** which RAKF reads as "permitted".  Put the STC identity back first,
    ** with the window's ENQ held; should that fail too, keep the ACEE in
    ** storage instead of deleting it. */
    if (sess->acee && racf_get_acee() == sess->acee) {
        lock(&sess->server->acee_lock, LOCK_EXC);
        if (ftpd_session_reset_reported(sess) != 0)
            sess->acee = NULL;
        unlock(&sess->server->acee_lock, LOCK_EXC);
    }

    if (sess->acee)
        racf_logout(&sess->acee);

    free(sess);
}

/* --------------------------------------------------------------------
** Queue a session to the worker pool; release it if the pool says no.
**
** cthread_queue_add() answers -1 when the manager is quiescing or stopped
** (libc370 2.19.0 and later; earlier versions returned 0 and dropped the
** element) and when it has no storage for the queue element.  Nobody owns
** the session then, so it is answered with 421 and freed here, which
** closes the control socket.
** ----------------------------------------------------------------- */
int
ftpd_session_queue(ftpd_server_t *server, ftpd_session_t *sess)
{
    if (cthread_queue_add(server->mgr, sess) == 0)
        return 0;

    ftpd_log(LOG_WARN, "%s: no worker for connection on socket %d, closed",
             __func__, sess->ctrl_sock);
    ftpd_session_reply(sess, FTP_421,
                       "Service not available, closing control connection");
    ftpd_session_free(sess);
    return -1;
}

/* --------------------------------------------------------------------
** Write raw bytes to the control connection.
**
** Every reply funnels through here so a failed write is noticed once,
** centrally, instead of at ~200 call sites: the session is marked
** closing, and the command loop ends on its next iteration.  Callers
** may ignore the return value and still terminate correctly.
**
** No retry and no interpretation of transport-level codes happens here.
** On a blocking socket -- which the control connection is, FIONBIO is
** set only on the listener -- waiting out a full send buffer is the C
** library's job (libc370 issue #120).  Anything negative that reaches
** us means the peer is gone.
** ----------------------------------------------------------------- */
int
ftpd_session_send(ftpd_session_t *sess, const char *buf, int len)
{
    int sent = 0;
    int rc;

    if (sess->ctrl_dead)
        return -1;

    while (sent < len) {
        rc = send(sess->ctrl_sock, buf + sent, len - sent, 0);
        if (rc <= 0) {
            /* Report once per session: a dead control connection
            ** otherwise produces one message per queued reply. */
            ftpd_log(LOG_INFO,
                     "%s: control write failed after %d of %d bytes, "
                     "socket %d, rc=%d, errno=%d -- closing session",
                     __func__, sent, len, sess->ctrl_sock, rc,
                     (rc < 0) ? errno : 0);
            sess->ctrl_dead = 1;
            sess->state = SESS_CLOSING;
            return -1;
        }
        sent += rc;
    }

    return 0;
}

/* --------------------------------------------------------------------
** Send FTP reply on control connection (EBCDIC -> ASCII)
** ----------------------------------------------------------------- */
int
ftpd_session_reply(ftpd_session_t *sess, int code, const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    int len;
    int i;
    int rc;
    int masked;

    /* Format: "code message\r\n", a message that does not fit is cut */
    len = ftpd_rln_add(buf, sizeof(buf), 0, "%d ", code);

    va_start(ap, fmt);
    len = ftpd_rln_vadd(buf, sizeof(buf), len, fmt, ap);
    va_end(ap);

    /* Decided while the text is still EBCDIC, and before CR LF takes the
    ** place of its NUL.
    */
    masked = ftpd_msk_reply(buf + 4);

    len = ftpd_rln_end(buf, len);

    /* EBCDIC -> ASCII */
    for (i = 0; i < len; i++)
        buf[i] = ebc2asc[(unsigned char)buf[i]];

    rc = ftpd_session_send(sess, buf, len);

    /* Trace what actually went out -- a reply that never reached the
    ** client must not appear in the trace as if it had. */
    if (rc == 0) {
        if (masked)
            ftpd_trace(">>> %d %s", code, FTPD_MSK_REPLY);
        else
            ftpd_trace(">>> %d %.*s", code, len - 2, buf + 4);
    }

    return rc;
}

/* --------------------------------------------------------------------
** Send multi-line FTP reply
** ----------------------------------------------------------------- */
int
ftpd_session_reply_multi(ftpd_session_t *sess, int code,
                         const char *first, const char *last)
{
    char buf[512];
    int len;
    int i;

    /* First line: "code-text\r\n" */
    len = ftpd_rln_add(buf, sizeof(buf), 0, "%d-%s", code, first);
    len = ftpd_rln_end(buf, len);
    for (i = 0; i < len; i++)
        buf[i] = ebc2asc[(unsigned char)buf[i]];
    if (ftpd_session_send(sess, buf, len) < 0)
        return -1;

    /* Last line: "code text\r\n" */
    len = ftpd_rln_add(buf, sizeof(buf), 0, "%d %s", code, last);
    len = ftpd_rln_end(buf, len);
    for (i = 0; i < len; i++)
        buf[i] = ebc2asc[(unsigned char)buf[i]];
    return ftpd_session_send(sess, buf, len);
}

/* --------------------------------------------------------------------
** Read one command line from control connection.
** Reads byte-by-byte, converts ASCII -> EBCDIC.
** Returns command length, or -1 on error/disconnect.
**
** A line of more than FTPD_MAX_CMD_LEN - 2 characters is dropped up to
** its LF and answered with one 500; the loop then reads on, so the caller
** never sees a cut line or the tail of one (#458).
**
** Uses short select() timeout (5 seconds) and checks FTPD_QUIESCE
** on every timeout — matching HTTPD's ftpcgets.c pattern.  The real
** idle timeout is measured cumulatively across multiple 5s rounds.
** Without this, a 300s select() blocks shutdown for up to 5 minutes
** because cthread_manager_term() waits for all workers to exit.
** ----------------------------------------------------------------- */
int
ftpd_session_getline(ftpd_session_t *sess)
{
    unsigned char c;
    int rc;
    int idle_timeout;
    time_t now;
    fd_set rfds;
    struct timeval tv;

    ftpd_line_init(&sess->line);
    memset(sess->cmd, 0, sizeof(sess->cmd));

    idle_timeout = sess->server->config.idle_timeout;
    if (idle_timeout <= 0)
        idle_timeout = 300;

    /* Idle start lives in the session struct (heap) — immune to
    ** stack corruption caused by select()/SVC 75.
    */
    sess->idle_start = time(NULL);

    for (;;) {
        /* Short select timeout — poll every 5 seconds so we can
        ** check the shutdown flag.  The real idle timeout is
        ** measured cumulatively via idle_start/now.
        */
        FD_ZERO(&rfds);
        FD_SET(sess->ctrl_sock, &rfds);
        tv.tv_sec = 5;
        tv.tv_usec = 0;

        rc = select(sess->ctrl_sock + 1, &rfds, NULL, NULL, &tv);
        if (rc < 0)
            return -1;

        if (rc == 0) {
            /* select() timed out — check shutdown and idle */
            if (sess->server->flags & FTPD_QUIESCE)
                return -1;

            now = time(NULL);
            if (now > sess->idle_start &&
                (now - sess->idle_start) >= (time_t)idle_timeout) {
                ftpd_session_reply(sess, FTP_421,
                                   "Idle timeout, closing connection");
                return -1;
            }
            continue;
        }

        rc = recv(sess->ctrl_sock, &c, 1, 0);
        if (rc <= 0)
            return -1;

        /* CR is skipped, LF ends the command, the rest is translated
        ** ASCII -> EBCDIC into sess->cmd. */
        rc = ftpd_line_feed(&sess->line, sess->cmd, sizeof(sess->cmd),
                            c, asc2ebc);

        if (rc == FTPD_LINE_DONE) {
            ftpd_trace("<<< %s", ftpd_msk_command(sess->cmd));
            return sess->line.len;
        }

        if (rc == FTPD_LINE_LONG) {
            /* A line that does not fit is answered once and dropped
            ** whole, to its LF: cutting it would run the front as a
            ** command and read the rest as the next one (#458). */
            ftpd_trace("<<< (command line too long, discarded)");
            if (ftpd_session_reply(sess, FTP_500,
                                   "Command line too long") < 0)
                return -1;

            /* The client is still there: it is an idle round again. */
            ftpd_line_init(&sess->line);
            sess->idle_start = time(NULL);
        }
    }
}

/* --------------------------------------------------------------------
** try()-wrapped command dispatch.
**
** try() returns the ABEND code (0 on clean completion) and discards the
** wrapped function's own return value, so ftpd_cmd_dispatch()'s rc — which
** signals the command loop to exit (QUIT, auth failure, fatal I/O) — is
** stashed in the session and read by the caller after try() returns.
** ----------------------------------------------------------------- */
static int
ftpd_run_command(ftpd_session_t *sess, const char *cmd, const char *arg)
{
    sess->dispatch_rc = ftpd_cmd_dispatch(sess, cmd, arg);
    return 0;
}

/* --------------------------------------------------------------------
** Is this ABEND code an out-of-space condition (the x37 family)?
**
** try() reports a system ABEND as 0x00sssuuu, so the system code is bits
** 12-23.  SB37 is "no more space on the volume", SD37 "no more directory
** blocks", SE37 "no more extents" -- three ways of saying the data set
** cannot grow, and all three are permanent for a client that would only
** retry the same transfer into the same data set.
** ----------------------------------------------------------------- */
static int
space_abend(unsigned abcode)
{
    unsigned sys = (abcode >> 12) & 0xFFF;

    return sys == 0xB37 || sys == 0xD37 || sys == 0xE37;
}

/* --------------------------------------------------------------------
** Is this a member write that ABENDed SB14, i.e. a PDS directory with no
** room for the entry?
**
** The STOW in CLOSE finds no room and the CLOSE ABENDs SB14-0C (IEC217I,
** module IGG0201Z), measured with a member STOR into a PDS of one directory
** block.  libc370 2.24.1 does not turn it into a return code the way it does
** an x37, so the ESTAE sees it.  try() reports 0x00B14000 -- the reason code
** is not in it, only in the console message -- so SB14 during a write is all
** there is to go on, and the reply says "most likely".
** ----------------------------------------------------------------- */
static int
directory_full_abend(unsigned abcode, const char *verb)
{
    return ((abcode >> 12) & 0xFFF) == 0xB14
        && (strcmp(verb, "STOR") == 0 || strcmp(verb, "APPE") == 0);
}

/* --------------------------------------------------------------------
** Scratch the data set a STOR created for a transfer that then ABENDed.
**
** The work is ftpd_mvs_scratch()'s; this exists to be the thing the session
** loop can hand to try(), and to clear the field whatever the outcome so a
** data set is attempted once and not on every later recovery.
**
** Called from the loop and not from the recovery handler itself: the scratch
** opens an identity window, an ABEND with that window open must not be what
** leaves it open, and out in the loop there is still someone to put the
** identity back.
** ----------------------------------------------------------------- */
static int
ftpd_session_scratch(ftpd_session_t *sess)
{
#ifdef FTPD_DEBUG_ABEND
    /* SITE ABEND=SCRATCH: wait until another session has its window open,
    ** then ABEND outside any window. */
    if (sess->debug_abend_scratch) {
        sess->debug_abend_scratch = 0;
        ftpd_log_wto("FTPD072W DEBUG ABEND=SCRATCH WAITS SOCKET=%d",
                     sess->ctrl_sock);
        __asm__("STIMER WAIT,BINTVL==F'500'" : : : "0", "1", "14", "15");
        ftpd_log_wto("FTPD072W DEBUG ABEND=SCRATCH FIRING SOCKET=%d",
                     sess->ctrl_sock);
        __asm__ __volatile__("MVI   0,0" : : : "memory"); /* force S0C4 */
    }
#endif

    ftpd_mvs_scratch(sess, sess->cur_new_dsn);
    sess->cur_new_dsn[0] = '\0';

    return 0;
}

/* --------------------------------------------------------------------
** Put the STC identity back into ASXBSENV, if this task holds the window.
**
** A function of its own so it can be handed to try(): the MODESET inside
** racf_set_acee() is the one step of the recovery that can ABEND again, and
** the client must be answered whether it does or not.
** ----------------------------------------------------------------- */
static int
ftpd_session_reset_identity(ftpd_session_t *sess)
{
#ifdef FTPD_DEBUG_ABEND
    /* SITE ABEND=KEEP: the reset at session end fails too. */
    if (sess->debug_abend_reset && sess->state == SESS_CLOSING) {
        __asm__ __volatile__("MVI   0,0" : : : "memory"); /* force S0C4 */
    }
#endif

    ftpd_acee_restore(sess->server);

    return 0;
}

/* --------------------------------------------------------------------
** The reset under a try() of its own, with FTPD077E when it fails.
** Returns what try() returned, 0 for a reset that ran.
** ----------------------------------------------------------------- */
static int
ftpd_session_reset_reported(ftpd_session_t *sess)
{
    char code[FTPD_ABC_LEN];
    int rc = try(ftpd_session_reset_identity, sess);

    if (ftpd_abc_text(rc, code))
        ftpd_log_wto("FTPD077E IDENTITY RESET ABENDED %s -- "
                     "ASXBSENV MAY STILL HOLD A USER ACEE", code);
    else if (rc < 0)
        ftpd_log_wto("FTPD077E IDENTITY RESET NOT RUN, ESTAE FAILED -- "
                     "ASXBSENV MAY STILL HOLD A USER ACEE");

    return rc;
}

/* --------------------------------------------------------------------
** Per-command ABEND recovery.
**
** Runs after try() catches an ABEND in ftpd_run_command().  libc370's
** try() is SDWA-retry that unwinds the stack back to the try() frame and
** resumes in normal task mode, so this handler runs on a valid stack and
** may use ordinary services (racf_set_acee, fclose, send, WTO).  The
** session struct is heap-allocated and survives; only stack frames below
** try() are gone.
**
** This function is itself run under try() by the caller, so a re-ABEND in
** a cleanup step is contained.  Ordering is therefore deliberate: restore
** the identity and release its ENQ first (so they hold even on a re-ABEND);
** WTO + tell the client next; and only then perform the one step that can
** plausibly re-ABEND (fclose on a possibly-corrupt DCB), so a cleanup
** failure can never leave the client hanging.
**
** 'verb' is the parsed FTP command word only (no arguments) — never the
** raw command line, which for PASS would contain the password.
** ----------------------------------------------------------------- */
static int
ftpd_session_recover(ftpd_session_t *sess, unsigned abcode, const char *verb)
{
    FILE *fp;
    char code[FTPD_ABC_LEN];

    /* 1. Reset the address-space-wide ASXBSENV to the STC identity, if the
    ** ABEND left this task's window open.
    **
    ** ftpd switches that field to the session's ACEE around every operation
    ** that authorizes against it — data set OPEN has no parameter list to
    ** carry an ACEE, so ASXBSENV is the only way to say who is opening
    ** (ftpd_acee_enter/leave, ftpd#aut.c).  An ABEND inside such a window
    ** skips the leave(), so the shared field is left holding this session's
    ** user, and every sibling TCB in the address space authorizes as that
    ** user until something writes the field again.  racf_auth() and
    ** racf_login() do not touch ASXBSENV, and racf_logout() only clears it —
    ** by __cas() against the ACEE it is deleting
    ** (libc370/src/mvs/racf/raclgout.c) — so putting the STC identity back
    ** is this handler's job.
    **
    ** Only this task's window: ftpd_acee_restore() leaves the field alone
    ** unless this task holds the window's ENQ.  An ABEND outside a window
    ** has switched nothing, and the field may then hold the identity of
    ** another session that is inside its own window.
    **
    ** The STC identity should be least-privilege: until the next window
    ** sets the field, it is what the address space rests on
    ** (docs/FTPD_RAKF_SETUP.md, section 5).
    **
    ** This runs first because it must hold even if a later cleanup step
    ** re-ABENDs.
    **
    ** Only on an authorized task, and under a try() of its own.  Without
    ** authorization racf_set_acee() ABENDs S047 on its MODESET, and that is
    ** also how a task that never could log anyone in gets here: an
    ** unauthorized FTPD has no identity window to reset, and a second ABEND
    ** at this point used to end the whole recovery before it reached the
    ** WTO and the reply (#258).  Should the reset ABEND anyway, the client
    ** is still answered below and the operator is told what is left. */
    if (sess->server->authorized)
        ftpd_session_reset_reported(sess);

    /* 2. Release the identity window's ENQ, which the ABEND skipped past.
    ** MVS DEQs a task's ENQs at task termination, but recovery keeps the
    ** task alive, so an orphaned window would stall every other session's
    ** data set access until this worker's next command — and there is no
    ** next command for a session that then sits idle.
    **
    ** MUST follow step 1, and for the same reason leave() resets before it
    ** unlocks: release first and the next window's owner sets its ACEE,
    ** which step 1 would then overwrite with the STC identity.  A step 1
    ** that ABENDed does not keep this step from running: a window that
    ** stays locked stalls every session, a window left on a user identity
    ** is what FTPD077E reports.
    **
    ** Ownership-safe without a tracking flag: unlock() is DEQ RET=HAVE
    ** (@@lkunlk.c -> @@enqdeq.c: pl.opt=HAVE, SVC 48, returns pl.rc — never
    ** ABENDs) and MVS ENQ ownership is per-TCB, so this can only release an
    ** ENQ this task owns.  ABEND outside a window (the common case): RC=8,
    ** nothing released, no concurrent window disturbed. */
    unlock(&sess->server->acee_lock, LOCK_EXC);

    /* 3. Count + WTO now, before the risky cleanup, so the diagnostic
    ** survives even a cleanup re-ABEND.  total_recover accumulates over
    ** the STC lifetime (per-session growth is bounded by FTPD_MAX_RECOVER)
    ** so leaked-resource accumulation from the documented residual windows
    ** stays observable in the operator log. */
    sess->server->total_recover++;
    if (ftpd_abc_text((int)abcode, code))
        ftpd_log_wto("FTPD070E ABEND %s RECOVERED CMD=%s SOCKET=%d "
                     "TOTAL=%u", code, verb, sess->ctrl_sock,
                     sess->server->total_recover);
    else
        ftpd_log_wto("FTPD070E ABEND RECOVERY (ESTAE CREATE FAILED) "
                     "CMD=%s SOCKET=%d TOTAL=%u",
                     verb, sess->ctrl_sock, sess->server->total_recover);

    /* 4. Tell the client before touching in-flight resources, so a
    ** re-ABEND in cleanup cannot leave it hanging until timeout.
    **
    ** An x37 gets 552, not 451.  The distinction is not cosmetic: 4xx is
    ** RFC 959 "transient, the client is encouraged to try again", and a
    ** conforming client duly does -- against a data set that is now too
    ** small AND already catalogued, so the retry skips the allocation
    ** entirely and ABENDs at the same record.  552 is the permanent reply
    ** RFC 959 defines for exactly this condition, and it names the problem
    ** instead of calling out-of-space a "local error" (#129).
    **
    ** B37 is the sequential case (no more space on the volume), D37 the
    ** directory one, E37 out of extents.  Everything else keeps 451:
    ** recovery genuinely does not know what went wrong there. */
    if (space_abend(abcode))
        ftpd_session_reply(sess, FTP_552,
            "Requested file action aborted: out of space on the data set "
            "(ABEND S%03X). Allocate more space with SITE PRIMARY/SECONDARY "
            "and CYLINDERS, or ask the administrator to raise DEFPRIMARY.",
            (abcode >> 12) & 0xFFF);
    else if (directory_full_abend(abcode, verb))
        /* Permanent for the same reason, and no SITE can grow a directory:
        ** the blocks are fixed when the PDS is created, so the hint is for
        ** the next MKD. */
        ftpd_session_reply(sess, FTP_552,
            "Requested file action aborted: the directory of the PDS is "
            "most likely full (ABEND SB14). It cannot be extended; "
            "create the PDS with more directory blocks (SITE DIRECTORY=n, "
            "then MKD) and copy the members.");
    else
        ftpd_session_reply(sess, FTP_451,
            "Requested action aborted: local error in processing.");

    /* 5. Close the data connection BEFORE anything that can fail.
    **
    ** It cannot ABEND -- it is a socket -- and until it is closed the
    ** client is still writing into a connection nobody will read.  It used
    ** to come last, after the two file closes, and an ABEND in the MVS one
    ** (step 7) skipped it: the client then sat on a dead transfer until
    ** FTPD's idle timeout fired 300 seconds later.  Measured on mvsdev
    ** 2026-09-09 with a 720 KB upload into TRK(1,0). */
    ftpd_data_close(sess);

    /* 6. Release the in-flight UFS handle, if this was a UFS transfer.  At
    ** most one of the two is set: a session is in MVS or UFS mode, and one
    ** transfer at a time. */
    if (sess->cur_ufs_file) {
        UFSFILE *uf = sess->cur_ufs_file;
        sess->cur_ufs_file = NULL;
        /* KNOWN LIMITATION: ufs_fclose() is a cross-AS request to UFSD
        ** with no timeout in the libufs API.  If UFSD is dead/hung this
        ** can BLOCK — the inner try() catches ABENDs, not hangs — and
        ** wedge the worker.  The 451 was already sent, so the client is
        ** not left hanging.  This is not worse than normal operation
        ** (ufsfree() at session teardown would block on a dead UFSD too);
        ** bounding it needs a timeout that libufs does not yet expose. */
        ufs_fclose(&uf);
    }

    /* 7. Release the in-flight MVS transfer handle, and NOT with fclose().
    **
    ** fclose() flushes before it closes, so when the pending block is what
    ** could not be written it re-drives the failing WRITE and ABENDs inside
    ** the close -- never reaching the point where it frees fopen's SVC 99
    ** DD.  The DD then keeps the data set allocated for the life of the STC,
    ** which is what used to make every later attempt to scratch or delete it
    ** answer IDCAMS RC=8, from this session and from any other.  Measured on
    ** mvsdev 2026-09-09, before there was anything to do about it.
    **
    ** __fabandon() (libc370#168) is that something: it discards the buffer,
    ** tells the DCB there is nothing pending, and closes under an ESTAE of
    ** its own, so recovery continues either way and the DD is released.  It
    ** exists for exactly this caller -- an ESTAE that has just recovered an
    ** x37 on a data set it created and now wants to scratch it.
    **
    ** Clear the tracking field BEFORE the call so a failure here can never
    ** cause a double close on a subsequent recovery.
    **
    ** A positive rc is the ABEND code of a CLOSE that failed, and says
    ** nothing about the DD: __fabandon() unallocates after a failed CLOSE
    ** too, and the first recovered SB14 of a process abends SA0A there with
    ** the DD freed all the same (#232, libc370#705).  So the TIOT decides
    ** whether the scratch in the session loop will still be refused -- the
    ** DD name is copied first, out of the FILE the call is about to free. */
    fp = sess->cur_file;
    sess->cur_file = NULL;
    if (fp) {
        char ddname[sizeof(fp->ddname)];
        int arc;

        memcpy(ddname, fp->ddname, sizeof(ddname));
        ddname[sizeof(ddname) - 1] = '\0';

        /* STOR into a member keeps the DD out of the FILE while CLOSE runs,
        ** see store_close() in ftpd#mvs.c.  Hand it back, so __fabandon()
        ** releases it and the check below sees the result. */
        if (sess->cur_dd[0]) {
            sess->cur_dd[0] = '\0';
            fp->flags |= _FILE_FLAG_DYNAMIC;
        }

        arc = __fabandon(fp);

        if (arc > 0) {
            int state = ftpd_abd_dd_state(__tiot(), ddname);

            ftpd_log_wto("FTPD076W ABANDON AFTER %s RETURNED %d -- %s",
                         verb, arc, ftpd_abd_close_text(state));
        } else if (arc < 0) {
            ftpd_log_wto("FTPD076W ABANDON AFTER %s RETURNED %d -- "
                         "SEE __fabandon() IN CLIBIO.H", verb, arc);
        }
    }

    /* 8. A DD that no FILE had taken over yet: the ABEND came between the
    ** allocation and the open, or during a directory read. */
    ftpd_mvs_free_dd(sess);

    /* 9. The work area of a data set listing, 64 KB. */
    ftpd_mvs_free_cat(sess);

    return 0;
}

/* --------------------------------------------------------------------
** Main session loop -- thdmgr worker thread entry point.
**
** This function is called by cthread_worker_wait() with the session
** data pointer. It runs the full FTP session until QUIT or error.
** ----------------------------------------------------------------- */
int
ftpd_session_run(void *udata, CTHDWORK *work)
{
    ftpd_server_t *server = (ftpd_server_t *)udata;
    ftpd_session_t *sess = NULL;
    char *data = NULL;
    int rc;
    int try_rc;
    int recover_count;
    char cmd[8];
    char *arg;
    char *p;
    int i;

    for (;;) {
        rc = cthread_worker_wait(work, &data);

        if (rc == CTHDWORK_POST_SHUTDOWN)
            break;

        if (rc != CTHDWORK_POST_REQUEST || !data)
            continue;

        sess = (ftpd_session_t *)data;

        /* Verify eye catcher */
        if (strcmp(sess->eye, FTPD_SES_EYE) != 0) {
            ftpd_log(LOG_ERROR, "%s: invalid session eye catcher", __func__);
            continue;
        }

        server->num_sessions++;
        server->total_sessions++;

        ftpd_log(LOG_INFO, "%s: session started, socket %d", __func__,
                 sess->ctrl_sock);

        /* Send 220 greeting.  Only advance the state if it went out --
        ** otherwise the assignment would overwrite the SESS_CLOSING that
        ** the failed write just set. */
        if (ftpd_session_reply(sess, FTP_220, "%s",
                               server->config.banner) == 0)
            sess->state = SESS_AUTH_USER;

        /* Consecutive per-command ABEND recoveries; reset on any clean
        ** command so the guard only trips on a wedged session. */
        recover_count = 0;

        /* Command loop.  ctrl_dead is tested separately from the state:
        ** a handler that sets its own state after a failed reply would
        ** otherwise clear SESS_CLOSING again. */
        while (sess->state != SESS_CLOSING && !sess->ctrl_dead) {
            /* A session whose command was cut short by the shutdown, or
            ** has just ended, is not left waiting for the next one: the
            ** pool gives a busy worker up after a while (#464). */
            if (work->state == CTHDWORK_STATE_SHUTDOWN ||
                (server->flags & FTPD_QUIESCE))
                break;

            rc = ftpd_session_getline(sess);
            if (rc < 0) {
                ftpd_log(LOG_INFO, "%s: session disconnect, socket %d",
                         __func__, sess->ctrl_sock);
                break;
            }
            if (rc == 0)
                continue;

            /* Parse command: first word (up to 4 chars) + argument */
            p = sess->cmd;
            i = 0;
            while (*p && *p != ' ' && i < (int)sizeof(cmd) - 1) {
                /* Uppercase the command */
                cmd[i] = (char)toupper((unsigned char)*p);
                i++;
                p++;
            }
            cmd[i] = '\0';

            /* Skip spaces to find argument */
            while (*p == ' ')
                p++;
            arg = p;

            /* Dispatch under ESTAE recovery.  try() returns the ABEND
            ** code (0 = clean); the handler's real rc is stashed in
            ** sess->dispatch_rc.  A negative try_rc means the ESTAE could
            ** not be created (the command did not run); treat it like a
            ** recovery so the client is answered and the guard advances. */
            sess->dispatch_rc = 0;
            try_rc = try(ftpd_run_command, sess, cmd, arg);
            sess->xfer_name[0] = '\0';

            if (try_rc != 0) {
                unsigned abcode = (try_rc > 0) ? (unsigned)try_rc : 0;

                recover_count++;

                /* Contain a re-ABEND during recovery itself. */
                try(ftpd_session_recover, sess, abcode, cmd);

                /* Scratch a data set the ABENDed STOR had just created.
                ** Deliberately here and not inside the handler above: it
                ** needs the session identity, and an ABEND with that window
                ** open would leave the address space on a foreign ACEE with
                ** the ENQ held -- the one state the design rules out.  Out
                ** here the handler has finished, so the two can be repaired
                ** exactly as its own steps 1 and 2 do. */
                if (sess->cur_new_dsn[0]) {
                    if (try(ftpd_session_scratch, sess) != 0) {
                        ftpd_acee_restore(server);
                        unlock(&server->acee_lock, LOCK_EXC);
                        ftpd_mvs_free_dd(sess);
                        ftpd_log_wto("FTPD075E ABEND WHILE SCRATCHING %s -- "
                                     "IDENTITY RESTORED, DATA SET LEFT",
                                     sess->cur_new_dsn);
                        sess->cur_new_dsn[0] = '\0';
                    }
                }

                /* Last, with the DD released and a new data set gone: the
                ** data set lock the command may have held (ftpd#lck.h).
                ** Here and not in the handler, so that it is released even
                ** when the handler ABENDs itself. */
                ftpd_lck_release(sess);

                /* A session that ABENDs every command is wedged (e.g.
                ** corrupt state); stop recovering and close it cleanly.
                ** The worker survives and serves the next connection. */
                if (recover_count >= FTPD_MAX_RECOVER) {
                    ftpd_log_wto("FTPD071E SESSION SOCKET=%d CLOSED AFTER "
                                 "%d CONSECUTIVE ABENDS", sess->ctrl_sock,
                                 recover_count);
                    break;
                }
                continue;
            }

            recover_count = 0;

            if (sess->dispatch_rc < 0)
                break;
        }

        /* Cleanup */
        ftpd_log(LOG_INFO, "%s: session ended, user=%s sent=%ld recv=%ld "
                 "xfers=%d", __func__,
                 sess->user[0] ? sess->user : "(none)",
                 sess->bytes_sent, sess->bytes_recv, sess->xfer_count);

        if (ftpd_jwn_tally_session_more(&sess->jwn) > 0) {
            char who[FTPD_JWN_PRTSZ];

            ftpd_jwn_printable(who, sizeof(who), sess->user);
            ftpd_log(LOG_WARN, "JES denied: user=%s and %d more denied",
                     who, ftpd_jwn_tally_session_more(&sess->jwn));
        }

        if (ftpd_jwn_tally_session_err_more(&sess->jwn) > 0) {
            char who[FTPD_JWN_PRTSZ];

            ftpd_jwn_printable(who, sizeof(who), sess->user);
            ftpd_log(LOG_ERROR, "JES error: user=%s and %d more ERR",
                     who, ftpd_jwn_tally_session_err_more(&sess->jwn));
        }

        server->total_bytes_in += sess->bytes_recv;
        server->total_bytes_out += sess->bytes_sent;
        server->num_sessions--;

        ftpd_session_free(sess);
        sess = NULL;
    }

    return 0;
}
