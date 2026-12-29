/* TSTBIG.C
** Test for LIST/NLST of a level with more than 1453 entries (#514).
**
** IDCAMS LISTC LEVEL answers 1453 catalog entries and no more, with
** condition code 0, so NLST listed 1453 of the data sets and answered 226,
** and a data set behind them was answered 550 "No data sets found." when it
** was asked for by name.
**
** The test catalogs ENTRIES names with CAMLST CAT -- catalog entries only,
** nothing is allocated on a volume -- and calls ftpd_mvs_list() with a data
** connection that counts the lines.  NLST needs nothing but the names.  The
** entries are uncataloged at the end.
**
** MVS only: the catalog and SVC 26.  parm is the qualifier the names are
** cataloged under; nothing may be cataloged under it.  It takes some
** seconds for each thousand entries.
*/
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#mvs.h"
#include "ftpd#dat.h"
#include "ftpd#aut.h"
#include <mbtcheck.h>

#define ENTRIES     1460        /* above 1453 */

static ftpd_server_t    server;
static ftpd_session_t   sess;

static int      last_code;
static int      lines;
static char     last_line[64];
static char     hlq[12];        /* first qualifier of parm, with its dot */

int
ftpd_session_reply(ftpd_session_t *s, int code, const char *fmt, ...)
{
    (void)s;
    (void)fmt;
    last_code = code;
    return 0;
}

int ftpd_data_open(ftpd_session_t *s)  { s->data_failed = 0; return 0; }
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

/* Counts the lines of a listing and keeps the last one. */
int
ftpd_data_printf(ftpd_session_t *s, const char *fmt, ...)
{
    va_list ap;

    (void)s;
    va_start(ap, fmt);
    vsnprintf(last_line, sizeof(last_line), fmt, ap);
    va_end(ap);
    lines++;
    return 0;
}

int ftpd_racf_allowed(int rc) { return rc == 0 || rc == FTPD_RACF_NOTPROT; }
void ftpd_acee_enter(ftpd_session_t *s) { (void)s; }
void ftpd_acee_leave(ftpd_session_t *s) { (void)s; }

/* ftpd#mvs.c is part of this translation unit for catalog_svc(). */
#include "../src/ftpd#mvs.c"

static void
nlst(const char *arg)
{
    memset(&server, 0, sizeof(server));
    memset(&sess, 0, sizeof(sess));
    sess.server = &server;
    sess.fsmode = FS_MVS;
    strcpy(sess.mvs_cwd, hlq);
    last_code = 0;
    lines = 0;
    last_line[0] = '\0';
    ftpd_mvs_list(&sess, arg, 1);
}

int
main(int argc, char **argv)
{
    static LOCWORK volumes;     /* a volume list for CAMLST CAT */
    char dsn[45];
    char arg[64];
    char want[64];
    const char *qual;
    const char *dot;
    size_t skip;
    int made = 0;
    int left = 0;
    int i;

    printf("=== FTPD LIST beyond 1453 entries (#514) ===\n");

    qual = argc < 2 ? "" : argv[1];
    dot = strchr(qual, '.');
    if (!dot || dot - qual > 8 || strlen(qual) > 38) {
        printf("parm: a qualifier of at least two levels, nothing below it\n");
        return 8;
    }
    skip = dot - qual + 1;
    memcpy(hlq, qual, skip);

    memset(&volumes, 0, sizeof(volumes));
    CHECK(__locate("SYS1.MACLIB", &volumes) == 0, "a volume list to use");

    for (i = 1; i <= ENTRIES; i++) {
        snprintf(dsn, sizeof(dsn), "%s.A%04d", qual, i);
        if (catalog_svc(CAMLST_CAT, dsn, &volumes) != 0)
            break;
        made++;
    }
    CHECK(made == ENTRIES, "the names are cataloged");

    if (made == ENTRIES) {
        snprintf(arg, sizeof(arg), "'%s.*'", qual);
        nlst(arg);
        printf("%s: %d lines, reply %d, last %s", arg, lines, last_code,
               last_line);
        CHECK(lines == ENTRIES, "every name of the level is listed");
        snprintf(want, sizeof(want), "%s.A%04d\r\n", qual + skip, ENTRIES);
        CHECK(strcmp(last_line, want) == 0, "up to the last one");
        CHECK(last_code == FTP_226, "226");

        snprintf(arg, sizeof(arg), "'%s.A%04d'", qual, ENTRIES);
        nlst(arg);
        printf("%s: %d lines, reply %d\n", arg, lines, last_code);
        CHECK(lines == 1 && last_code == FTP_226,
              "a name behind the 1453rd is found, not 550");
    }

    for (i = 1; i <= made; i++) {
        snprintf(dsn, sizeof(dsn), "%s.A%04d", qual, i);
        if (catalog_svc(CAMLST_UNCAT, dsn, NULL) != 0)
            left++;
    }
    CHECK(left == 0, "and uncataloged again");

    return mbt_test_summary("TSTBIG");
}
