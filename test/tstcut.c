/* TSTCUT.C
** Test for ftpd#464: a STOR whose data connection ends with an error, or
** that a shutdown cuts off, is not a stored file.
**
** ftpd_data_recv() answers -1 for both.  The loops of STOR took that for the
** end of the file: what had arrived was written and the client read 250.
** Such a transfer now ends in 426, and a data set that the STOR created is
** not left behind.  One that was there before stays and is named as
** incomplete.
**
** The test compiles ftpd#mvs.c into this program with the data connection
** replaced by a scripted one: it hands out one line, then ends the transfer
** with 0 (end of file) or -1.  The data sets are real.
**
** PARM='<name>' is the qualifier the test creates its data sets under,
** default IBMUSER.FTPD.TCUT.
**
** MVS only: the catalog, SVC 99, and the MVS headers ftpd#mvs.c needs.
*/
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#mvs.h"
#include "ftpd#dat.h"
#include "ftpd#aut.h"
#include "ftpd#lck.h"
#include <mvs/dynalloc.h>
#include <mvs/file.h>
#include <mbtcheck.h>

#define DFLT_DSN    "IBMUSER.FTPD.TCUT"

static ftpd_server_t    server;
static ftpd_session_t   sess;

static int      recv_end;           /* what follows the data: 0 or -1     */
static int      recv_calls;
static int      last_code;
static char     last_text[256];

int
ftpd_session_reply(ftpd_session_t *s, int code, const char *fmt, ...)
{
    va_list ap;

    (void)s;
    last_code = code;
    va_start(ap, fmt);
    vsnprintf(last_text, sizeof(last_text), fmt, ap);
    va_end(ap);
    return 0;
}

int ftpd_data_open(ftpd_session_t *s)  { (void)s; return 0; }
void ftpd_data_close(ftpd_session_t *s) { (void)s; }
int ftpd_data_send(ftpd_session_t *s, const void *b, int n)
{
    (void)s; (void)b; (void)n;
    return 0;
}
int ftpd_data_printf(ftpd_session_t *s, const char *fmt, ...)
{
    (void)s; (void)fmt;
    return 0;
}
const char *ftpd_data_why(const ftpd_session_t *s)
{
    (void)s;
    return "data connection lost";
}

/* One ASCII line "AB" with its line end, then the scripted end. */
int ftpd_data_recv(ftpd_session_t *s, void *b, int n)
{
    static const unsigned char line[4] = { 0x41, 0x42, 0x0D, 0x0A };
    int len = n < (int)sizeof(line) ? n : (int)sizeof(line);

    (void)s;
    if (recv_calls++ > 0)
        return recv_end;
    memcpy(b, line, len);
    return len;
}

int ftpd_racf_allowed(int rc) { (void)rc; return 1; }
void ftpd_acee_enter(ftpd_session_t *s) { (void)s; }
void ftpd_acee_leave(ftpd_session_t *s) { (void)s; }
int  ftpd_lck_acquire(ftpd_session_t *s, const char *dsn)
{ (void)s; (void)dsn; return FTPD_LCK_HELD; }
void ftpd_lck_release(ftpd_session_t *s) { (void)s; }

#include "../src/ftpd#mvs.c"

static int
cataloged(const char *dsn)
{
    LOCWORK lw;

    memset(&lw, 0, sizeof(lw));
    return __locate(dsn, &lw) == 0;
}

static void
stor(const char *dsn, char type, int end)
{
    char arg[64];

    memset(&sess, 0, sizeof(sess));
    sess.server = &server;
    sess.fsmode = FS_MVS;
    sess.type = type;
    strcpy(sess.user, "IBMUSER");
    strcpy(sess.alloc.recfm, "FB");
    sess.alloc.lrecl = 80;
    sess.alloc.blksize = 3120;
    sess.alloc.primary = 1;
    sess.alloc.secondary = 1;
    strcpy(sess.alloc.spacetype, "TRK");

    recv_end = end;
    recv_calls = 0;
    last_code = 0;
    last_text[0] = '\0';

    snprintf(arg, sizeof(arg), "'%s'", dsn);
    ftpd_mvs_stor(&sess, arg);
    ftpd_mvs_free_dd(&sess);
}

int
main(int argc, char **argv)
{
    const char *base = (argc > 1 && argv[1][0]) ? argv[1] : DFLT_DSN;
    static const char types[] = { XFER_TYPE_I, XFER_TYPE_A, XFER_TYPE_E };
    char newdsn[48];
    char olddsn[48];
    char what[80];
    int i;

    printf("=== FTPD cut STOR tests (#464) ===\n");

    snprintf(newdsn, sizeof(newdsn), "%s.NEW", base);
    snprintf(olddsn, sizeof(olddsn), "%s.OLD", base);
    CHECK(!cataloged(newdsn) && !cataloged(olddsn),
          "the test data sets do not exist yet");
    if (cataloged(newdsn) || cataloged(olddsn))
        return mbt_test_summary("TSTCUT");

    for (i = 0; i < 3; i++) {
        stor(newdsn, types[i], -1);
        snprintf(what, sizeof(what), "new, TYPE %c, cut: 426", types[i]);
        CHECK_EQ(last_code, FTP_426, what);
        snprintf(what, sizeof(what), "new, TYPE %c, cut: not left behind",
                 types[i]);
        CHECK(!cataloged(newdsn), what);
        if (cataloged(newdsn))
            ftpd_mvs_scratch(&sess, newdsn);
    }

    /* The control: the same script with an end of file is a stored file. */
    stor(olddsn, XFER_TYPE_I, 0);
    CHECK_EQ(last_code, FTP_250, "end of file: 250");
    CHECK(cataloged(olddsn), "end of file: the data set is there");

    for (i = 0; i < 3; i++) {
        stor(olddsn, types[i], -1);
        snprintf(what, sizeof(what), "existing, TYPE %c, cut: 426",
                 types[i]);
        CHECK_EQ(last_code, FTP_426, what);
        CHECK(strstr(last_text, "is incomplete") != NULL,
              "existing, cut: named as incomplete");
        CHECK(cataloged(olddsn), "existing, cut: still there");
    }

    CHECK(ftpd_mvs_scratch(&sess, olddsn) == 0, "clean up");

    return mbt_test_summary("TSTCUT");
}
