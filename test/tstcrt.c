/* TSTCRT.C
** Test for ftpd#491: STOR, APPE and MKD allocate a new data set only when
** RAKF answers 0 for ALTER.
**
** DADSM Allocate accepts no other answer: on 4 ("no profile covers this
** name") or 8 the allocation can end in abend S130.  An existing data set is
** replaced or extended with UPDATE, as before.
**
** The test compiles ftpd#mvs.c into this program with racf_auth(), the two
** allocation calls and fopen() replaced, so that each answer of RAKF can be
** chosen and nothing is ever allocated or opened.  The catalog lookups are
** real: PARM='<name>' is a data set name that must not exist, default
** IBMUSER.FTPD.TCRT.NEW; SYS1.MACLIB is the existing data set.
**
** MVS only: the catalog, and the MVS headers ftpd#mvs.c needs.
*/
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#mvs.h"
#include "ftpd#dat.h"
#include "ftpd#aut.h"
#include <mvs/dynalloc.h>
#include <mvs/racf.h>
#include <mbtcheck.h>

#define DFLT_NEW    "IBMUSER.FTPD.TCRT.NEW"
#define OLD_PDS     "SYS1.MACLIB"

static ftpd_server_t    server;
static ftpd_session_t   sess;

static int      rc_update;          /* RAKF's answer for UPDATE     */
static int      rc_alter;           /* RAKF's answer for ALTER      */
static int      alter_asked;
static int      allocations;        /* __dsalcf() and __svc99()     */
static int      opens;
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

int ftpd_data_open(ftpd_session_t *s)  { (void)s; return -1; }
int ftpd_data_send(ftpd_session_t *s, const void *b, int n)
{
    (void)s; (void)b; (void)n;
    return 0;
}
void ftpd_data_close(ftpd_session_t *s) { (void)s; }
int ftpd_data_recv(ftpd_session_t *s, void *b, int n)
{
    (void)s; (void)b; (void)n;
    return 0;
}
int ftpd_data_printf(ftpd_session_t *s, const char *fmt, ...)
{
    (void)s; (void)fmt;
    return 0;
}
int ftpd_racf_allowed(int rc) { return rc == 0 || rc == FTPD_RACF_NOTPROT; }
void ftpd_acee_enter(ftpd_session_t *s) { (void)s; }
void ftpd_acee_leave(ftpd_session_t *s) { (void)s; }

static int
tstcrt_racf_auth(ACEE *acee, const char *classname, const char *resource,
                 int attr)
{
    (void)acee; (void)classname; (void)resource;

    if (attr == RACF_ATTR_ALTER) {
        alter_asked++;
        return rc_alter;
    }
    if (attr == RACF_ATTR_UPDATE)
        return rc_update;
    return 0;
}

static int
tstcrt_dsalcf(char *ddname, const char *fmt, ...)
{
    (void)ddname; (void)fmt;
    allocations++;
    return -1;
}

static int
tstcrt_svc99(void *rb)
{
    (void)rb;
    allocations++;
    return 4;
}

static FILE *
tstcrt_fopen(const char *name, const char *mode)
{
    (void)name; (void)mode;
    opens++;
    return NULL;
}

#define racf_auth   tstcrt_racf_auth
#define __dsalcf    tstcrt_dsalcf
#define __svc99     tstcrt_svc99
#define fopen       tstcrt_fopen
#include "../src/ftpd#mvs.c"
#undef racf_auth
#undef __dsalcf
#undef __svc99
#undef fopen

static void
fresh(int update, int alter)
{
    static int acee;            /* any non-NULL ACEE: the stub ignores it */

    memset(&server, 0, sizeof(server));
    memset(&sess, 0, sizeof(sess));
    sess.server = &server;
    sess.acee = (void *)&acee;
    sess.fsmode = FS_MVS;
    sess.type = XFER_TYPE_A;
    strcpy(sess.user, "IBMUSER");
    strcpy(sess.alloc.recfm, "FB");
    sess.alloc.lrecl = 80;
    sess.alloc.blksize = 3120;
    strcpy(sess.alloc.spacetype, "TRK");
    sess.alloc.primary = 1;
    sess.alloc.secondary = 1;
    sess.alloc.dirblks = 1;

    rc_update = update;
    rc_alter = alter;
    alter_asked = 0;
    allocations = 0;
    opens = 0;
    last_code = 0;
    last_text[0] = '\0';
}

static int
denied(void)
{
    return last_code == FTP_550
        && strncmp(last_text, "Access denied to ", 17) == 0;
}

typedef int (*command_t)(ftpd_session_t *, const char *);

/* A new name: refused unless RAKF answers 0 for ALTER. */
static void
new_name(const char *label, command_t cmd, const char *arg)
{
    static const struct { int update, alter; } no[] = {
        { 4, 4 },               /* no profile covers the name   */
        { 0, 8 },               /* UPDATE, but not ALTER        */
    };
    char msg[128];
    int i;

    for (i = 0; i < 2; i++) {
        fresh(no[i].update, no[i].alter);
        cmd(&sess, arg);
        snprintf(msg, sizeof(msg), "%s new, ALTER rc=%d: 550 Access denied",
                 label, no[i].alter);
        CHECK(denied(), msg);
        snprintf(msg, sizeof(msg), "%s new, ALTER rc=%d: nothing allocated",
                 label, no[i].alter);
        CHECK(allocations == 0, msg);
    }

    fresh(0, 0);
    cmd(&sess, arg);
    snprintf(msg, sizeof(msg), "%s new, ALTER rc=0: allocates", label);
    CHECK(allocations == 1, msg);
}

int
main(int argc, char **argv)
{
    const char *dsn = (argc > 1 && argv[1][0]) ? argv[1] : DFLT_NEW;
    char arg[FTPD_MAX_DSN_LEN + 3];
    char old[] = "'" OLD_PDS "(TSTCRT)'";
    LOCWORK lw;

    printf("=== FTPD create needs ALTER tests (#491) ===\n");

    memset(&lw, 0, sizeof(lw));
    CHECK(__locate(dsn, &lw) != 0, "the new name is not cataloged");
    snprintf(arg, sizeof(arg), "'%s'", dsn);

    new_name("STOR", ftpd_mvs_stor, arg);
    new_name("APPE", ftpd_mvs_appe, arg);
    new_name("MKD", ftpd_mvs_mkd, arg);

    /* An existing data set keeps needing UPDATE only. */
    fresh(0, 8);
    ftpd_mvs_stor(&sess, old);
    CHECK(opens == 1 && !denied(), "STOR existing, UPDATE only: opens");
    CHECK(alter_asked == 0 && allocations == 0,
          "STOR existing: ALTER is not asked, nothing allocated");

    fresh(4, 4);
    ftpd_mvs_stor(&sess, old);
    CHECK(opens == 1 && !denied(), "STOR existing, no profile: opens");

    fresh(8, 8);
    ftpd_mvs_stor(&sess, old);
    CHECK(denied() && opens == 0, "STOR existing, no UPDATE: 550");

    /* MKD of an existing data set answers as before. */
    fresh(4, 4);
    ftpd_mvs_mkd(&sess, "'" OLD_PDS "'");
    CHECK(last_code == FTP_550 && strstr(last_text, "already exists") != NULL,
          "MKD existing, no profile: already exists");

    fresh(8, 8);
    ftpd_mvs_mkd(&sess, "'" OLD_PDS "'");
    CHECK(denied() && allocations == 0, "MKD existing, ALTER rc=8: 550");

    return mbt_test_summary("TSTCRT");
}
