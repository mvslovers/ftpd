/* TSTLFL.C
** Test for ftpd#333: LIST and NLST of data sets show only what the user may
** read (LISTFILTER=YES), and every name with LISTFILTER=NO.
**
** The test compiles ftpd#mvs.c into this program with racf_auth() replaced,
** so that each answer of RAKF can be chosen by the last qualifier of a name:
** one that begins with B answers 4 (no profile), with C 8, any other 0.  ftpd#ses.c comes
** along for ftpd_session_recover(): an ABEND inside the catalog search must
** not leave the 64 KB work area behind.
**
** The names are cataloged with CAMLST CAT -- catalog entries only, nothing is
** allocated on a volume -- and uncataloged at the end.  A second set of more
** than 1453 names has its readable ones behind the 1453rd (#514).
**
** MVS only: the catalog and SVC 26.  parm is the qualifier the names are
** cataloged under; nothing may be cataloged under it.  It takes some seconds
** for each thousand entries.
*/
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#mvs.h"
#include "ftpd#dat.h"
#include "ftpd#aut.h"
#include "ftpd#cmd.h"
#include <mvs/racf.h>
#include <mvs/recovery.h>
#include <mbtcheck.h>

#define MANY        1460        /* above 1453 */

static ftpd_server_t    server;
static ftpd_session_t   sess;
static int              an_acee;    /* any address: the stub only compares */

/* What a listing did. */
static int      last_code;
static int      saw_150;
static int      opens;
static int      lines;
static char     out[2048];          /* the lines, as far as they fit   */
static size_t   outlen;

/* What the replaced racf_auth() saw. */
static int      asked;
static int      asked_wrong;        /* class, attribute or ACEE        */
static int      abend_in_check;

static int
tstlfl_racf_auth(ACEE *acee, const char *classname, const char *resource,
                 int attr)
{
    const char *last = strrchr(resource, '.');

    asked++;
    if (acee != (ACEE *)&an_acee || strcmp(classname, "DATASET") != 0 ||
        attr != RACF_ATTR_READ)
        asked_wrong++;

    if (abend_in_check)
        __asm__ __volatile__("DC\tH'0'");

    switch (last ? last[1] : ' ') {
    case 'B':   return 4;
    case 'C':   return 8;
    default:    return 0;
    }
}

static int
tstlfl_reply(ftpd_session_t *s, int code, const char *fmt, ...)
{
    (void)s;
    (void)fmt;
    last_code = code;
    if (code == FTP_150)
        saw_150 = 1;
    return 0;
}

int ftpd_data_open(ftpd_session_t *s)
{
    s->data_failed = 0;
    opens++;
    return 0;
}
void ftpd_data_close(ftpd_session_t *s) { (void)s; }
const char *ftpd_data_why(const ftpd_session_t *s) { (void)s; return ""; }
int ftpd_data_send(ftpd_session_t *s, const void *buf, int len)
{
    (void)s;
    (void)buf;
    return len;
}
int ftpd_data_recv(ftpd_session_t *s, void *buf, int len)
{
    (void)s;
    (void)buf;
    (void)len;
    return 0;
}

int
ftpd_data_printf(ftpd_session_t *s, const char *fmt, ...)
{
    char line[256];
    size_t len;
    va_list ap;

    (void)s;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    lines++;
    len = strlen(line);
    if (outlen + len < sizeof(out)) {
        memcpy(out + outlen, line, len + 1);
        outlen += len;
    }
    return 0;
}

int ftpd_racf_allowed(int rc) { return rc == 0 || rc == FTPD_RACF_NOTPROT; }
void ftpd_acee_enter(ftpd_session_t *s) { (void)s; }
void ftpd_acee_leave(ftpd_session_t *s) { (void)s; }

/* The rest of what ftpd#ses.c calls and no listing reaches. */
int ftpd_cmd_dispatch(ftpd_session_t *s, const char *cmd, const char *arg)
{
    (void)s;
    (void)cmd;
    (void)arg;
    return 0;
}
void ftpd_ufs_free(ftpd_session_t *s) { (void)s; }

/* The replies of the listing are recorded, the ones of ftpd#ses.c -- its
** recovery -- stay the real ones: there is no control connection. */
#define ftpd_session_reply  tstlfl_reply
#define racf_auth           tstlfl_racf_auth
#include "../src/ftpd#mvs.c"
#undef ftpd_session_reply
#undef racf_auth
#include "../src/ftpd#ses.c"

static char     hlq[12];        /* first qualifier of parm, with its dot */
static const char *qual;        /* parm                                  */
static size_t   skip;           /* length of hlq                         */

static void
prepare(int listfilter, int with_acee)
{
    memset(&server, 0, sizeof(server));
    memset(&sess, 0, sizeof(sess));
    server.config.listfilter = listfilter;
    sess.server = &server;
    sess.ctrl_sock = -1;
    sess.data_sock = -1;
    sess.pasv_sock = -1;
    sess.fsmode = FS_MVS;
    sess.acee = with_acee ? (ACEE *)&an_acee : NULL;
    strcpy(sess.mvs_cwd, hlq);
    last_code = 0;
    saw_150 = 0;
    opens = 0;
    lines = 0;
    outlen = 0;
    out[0] = '\0';
    asked = 0;
    asked_wrong = 0;
    abend_in_check = 0;
}

static void
list(int listfilter, int with_acee, const char *pattern, int nlst)
{
    char arg[64];

    prepare(listfilter, with_acee);
    snprintf(arg, sizeof(arg), "'%s.%s'", qual, pattern);
    ftpd_mvs_list(&sess, arg, nlst);
    printf("LISTFILTER=%s%s %s %s: %d lines, reply %d, %d checks\n",
           listfilter ? "YES" : "NO", with_acee ? "" : " no ACEE",
           nlst ? "NLST" : "LIST", arg, lines, last_code, asked);
}

/* Is the name of the set and qualifier among the lines? */
static int
shown(const char *set, const char *name)
{
    char want[64];

    snprintf(want, sizeof(want), "%s.%s.%s", qual + skip, set, name);
    return strstr(out, want) != NULL;
}

static int
in_area_of(const char *set, const char *name, int op, LOCWORK *volumes)
{
    char dsn[45];

    snprintf(dsn, sizeof(dsn), "%s.%s.%s", qual, set, name);
    return catalog_svc(op, dsn, volumes);
}

static int
tstlfl_listing(int nlst)
{
    char arg[64];

    snprintf(arg, sizeof(arg), "'%s.M.*'", qual);
    ftpd_mvs_list(&sess, arg, nlst);
    return 0;
}

static void
answers(void)
{
    static char unfiltered[sizeof(out)];
    int nlst;

    for (nlst = 1; nlst >= 0; nlst--) {
        const char *cmd = nlst ? "NLST" : "LIST";
        int head = nlst ? 0 : 1;        /* LIST has a header line */
        char msg[128];

        list(1, 1, "M.*", nlst);
        snprintf(msg, sizeof(msg), "%s YES: rc 0 and 4 shown, 8 hidden", cmd);
        CHECK(lines == head + 2 && shown("M", "A") && shown("M", "B") &&
              !shown("M", "C"), msg);
        snprintf(msg, sizeof(msg), "%s YES: 226", cmd);
        CHECK(last_code == FTP_226, msg);
        snprintf(msg, sizeof(msg),
                 "%s YES: each name asked once, READ on DATASET, session ACEE",
                 cmd);
        CHECK(asked == 3 && asked_wrong == 0, msg);
        snprintf(msg, sizeof(msg), "%s YES: the work area is released", cmd);
        CHECK(sess.cat_area == NULL, msg);

        list(0, 1, "M.*", nlst);
        snprintf(msg, sizeof(msg), "%s NO: every name, no check", cmd);
        CHECK(lines == head + 3 && shown("M", "C") && asked == 0 &&
              last_code == FTP_226, msg);
        memcpy(unfiltered, out, sizeof(out));

        /* Nothing to hide: the filter changes no byte of the list. */
        list(1, 1, "R.*", nlst);
        memcpy(unfiltered, out, sizeof(out));
        list(0, 1, "R.*", nlst);
        snprintf(msg, sizeof(msg),
                 "%s: the same bytes with YES and NO where all is readable",
                 cmd);
        CHECK(lines == head + 2 && strcmp(out, unfiltered) == 0, msg);

        list(1, 1, "H.*", nlst);
        snprintf(msg, sizeof(msg),
                 "%s YES, all refused: 550, no 150, no data connection", cmd);
        CHECK(last_code == FTP_550 && !saw_150 && opens == 0 && lines == 0 &&
              asked == 2, msg);

        list(0, 1, "H.*", nlst);
        snprintf(msg, sizeof(msg), "%s NO, all refused by RAKF: listed", cmd);
        CHECK(lines == head + 2 && asked == 0 && last_code == FTP_226, msg);

        list(1, 1, "M.C", nlst);
        snprintf(msg, sizeof(msg), "%s YES, a refused name in full: 550", cmd);
        CHECK(last_code == FTP_550 && lines == 0, msg);

        list(1, 0, "M.*", nlst);
        snprintf(msg, sizeof(msg),
                 "%s YES without an ACEE: 550, RAKF is not asked", cmd);
        CHECK(last_code == FTP_550 && !saw_150 && lines == 0 && asked == 0,
              msg);

        list(0, 0, "M.*", nlst);
        snprintf(msg, sizeof(msg), "%s NO without an ACEE: every name", cmd);
        CHECK(lines == head + 3 && last_code == FTP_226, msg);
    }
}

/* An ABEND inside the catalog search unwinds past the release of the work
** area; the recovery of the session releases it. */
static void
abend(void)
{
    unsigned rc;

    prepare(1, 1);
    abend_in_check = 1;
    rc = try(tstlfl_listing, 1);
    abend_in_check = 0;

    CHECK(rc != 0 && asked == 1, "the check abended inside the search");
    CHECK(sess.cat_area != NULL, "the work area is still with the session");

    ftpd_session_recover(&sess, rc, "NLST");
    CHECK(sess.cat_area == NULL, "recovery releases it");

    ftpd_session_recover(&sess, rc, "NLST");
    CHECK(sess.cat_area == NULL, "a second recovery frees nothing twice");
}

int
main(int argc, char **argv)
{
    static LOCWORK volumes;     /* a volume list for CAMLST CAT */
    static const char *const few[][2] = {
        { "M", "A" }, { "M", "B" }, { "M", "C" },   /* mixed      */
        { "R", "A" }, { "R", "B" },                 /* readable   */
        { "H", "C1" }, { "H", "C2" },               /* hidden     */
    };
    const int nfew = sizeof(few) / sizeof(few[0]);
    char name[20];
    char want[64];
    const char *dot;
    int made = 0;
    int left = 0;
    int i;

    printf("=== FTPD LIST shows readable data sets only (#333) ===\n");

    qual = argc < 2 ? "" : argv[1];
    dot = strchr(qual, '.');
    if (!dot || dot - qual > 8 || strlen(qual) > 30) {
        printf("parm: a qualifier of at least two levels, nothing below it\n");
        return 8;
    }
    skip = dot - qual + 1;
    memcpy(hlq, qual, skip);

    memset(&volumes, 0, sizeof(volumes));
    CHECK(__locate("SYS1.MACLIB", &volumes) == 0, "a volume list to use");

    for (i = 0; i < nfew; i++)
        if (in_area_of(few[i][0], few[i][1], CAMLST_CAT, &volumes) != 0)
            break;
    CHECK(i == nfew, "the names are cataloged");

    if (i == nfew) {
        answers();
        abend();
    }

    for (i = 0; i < nfew; i++)
        if (in_area_of(few[i][0], few[i][1], CAMLST_UNCAT, NULL) != 0)
            left++;

    /* MANY names the user may not read, then two that are readable: they
    ** sort behind all of them. */
    for (i = 1; i <= MANY; i++) {
        snprintf(name, sizeof(name), "C%04d", i);
        if (in_area_of("L", name, CAMLST_CAT, &volumes) != 0)
            break;
        made++;
    }
    CHECK(made == MANY &&
          in_area_of("L", "Z1", CAMLST_CAT, &volumes) == 0 &&
          in_area_of("L", "Z2", CAMLST_CAT, &volumes) == 0,
          "more than 1453 names are cataloged");

    list(1, 1, "L.*", 1);
    CHECK(lines == 2 && shown("L", "Z1") && shown("L", "Z2"),
          "the readable names behind the 1453rd are listed");
    CHECK(last_code == FTP_226, "226, not 550");
    CHECK(asked == MANY + 2, "every name of the level was asked");

    list(0, 1, "L.*", 1);
    snprintf(want, sizeof(want), "every name with NO: %d", MANY + 2);
    CHECK(lines == MANY + 2 && asked == 0, want);

    for (i = 1; i <= made; i++) {
        snprintf(name, sizeof(name), "C%04d", i);
        if (in_area_of("L", name, CAMLST_UNCAT, NULL) != 0)
            left++;
    }
    if (in_area_of("L", "Z1", CAMLST_UNCAT, NULL) != 0)
        left++;
    if (in_area_of("L", "Z2", CAMLST_UNCAT, NULL) != 0)
        left++;
    CHECK(left == 0, "and uncataloged again");

    return mbt_test_summary("TSTLFL");
}
