/* TSTOPN.C
** Test for ftpd#495: a data set that no RAKF profile covers is answered 550
** where its OPEN would end in abend S913.
**
** OPEN asks RAKF only for a data set whose format 1 DSCB carries the RACF
** indicator, and then accepts nothing but return code 0.  Without the
** indicator it opens whatever RAKF would answer, so FTPD must go on opening
** those.  OPEN asks under the data set's own name, also when the client
** named a catalog alias.
**
** The test compiles ftpd#mvs.c into this program with racf_auth(), the
** DSCB's indicator and everything that opens replaced: fopen(), __listpd(),
** __walkpd(), __renmemv() and IDCAMS DELETE.  The allocations, the catalog
** and the DSCB are real.  Nothing is read, written or deleted by a command
** under test.
**
** PARM='<name>' is a data set name that must not exist, default
** IBMUSER.FTPD.TOPN; no data set or alias may exist under "<name>." either.
** The test allocates the data set, a PDS "<name>.LIB" and the aliases
** "<name>.ALIAS" and "<name>.LIBA", and removes them.
**
** MVS only: SVC 99, the JFCB, the catalog and the MVS headers ftpd#mvs.c
** needs.
*/
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#mvs.h"
#include "ftpd#dat.h"
#include "ftpd#aut.h"
#include <mvs/dscb.h>
#include <mvs/dynalloc.h>
#include <mvs/idcams.h>
#include <mvs/pds.h>
#include <mvs/racf.h>
#include <mbtcheck.h>
#include "tstdata.h"
#include "tststub.h"

#define DFLT_DSN    "IBMUSER.FTPD.TOPN"

static ftpd_server_t    server;
static ftpd_session_t   session;

static int      rakf_rc;            /* what RAKF answers                 */
static const char *rakf_no;         /* a name RAKF refuses with 8, or NULL */
static int      indicator;          /* RACF indicator of every DSCB      */
static char     asked[64];          /* resource of the last RACHECK      */
static int      opens;              /* fopen, __listpd, __walkpd,
                                    ** __renmemv, DELETE of a member     */
static int      scratches;          /* DELETE of a whole data set        */

static int
tstopn_racf_auth(ACEE *acee, const char *classname, const char *resource,
                 int attr)
{
    (void)acee; (void)classname; (void)attr;
    snprintf(asked, sizeof(asked), "%s", resource);
    if (rakf_no && strcmp(resource, rakf_no) == 0)
        return 8;
    return rakf_rc;
}

static int
tstopn_dscbdv(const char *dsn, const char *vol, DSCB *dscb)
{
    int rc = __dscbdv(dsn, vol, dscb);

    if (rc == 0) {
        if (indicator)
            dscb->dscb1.dsind |= IND40;
        else
            dscb->dscb1.dsind &= ~IND40;
    }
    return rc;
}

static FILE *
tstopn_fopen(const char *name, const char *mode)
{
    (void)name; (void)mode;
    opens++;
    return NULL;
}

static PDSLIST **
tstopn_listpd(const char *dsn, const char *filter)
{
    (void)dsn; (void)filter;
    opens++;
    return NULL;
}

static int
tstopn_walkpd(const char *dsn, const char *filter,
              int (*fn)(void *, const PDSLIST *), void *arg)
{
    (void)dsn; (void)filter; (void)fn; (void)arg;
    opens++;
    return 0;
}

static int
tstopn_renmemv(const char *dsn, const char *vol, const char *oldmem,
               const char *newmem)
{
    (void)dsn; (void)vol; (void)oldmem; (void)newmem;
    opens++;
    return 0;
}

static int
tstopn_idcams(const char *fmt, ...)
{
    char cmd[128];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(cmd, sizeof(cmd), fmt, ap);
    va_end(ap);

    /* rename's catalog work stays real; DELE and RMD delete on a DD */
    if (strstr(cmd, "DELETE ") == NULL || strstr(cmd, " FILE(") == NULL)
        return idcams("%s", cmd);

    /* a member is deleted through an OPEN of the PDS, a data set is not */
    if (strchr(cmd, '(') != strstr(cmd, " FILE(") + 5)
        opens++;
    else
        scratches++;
    return 0;
}

#define racf_auth   tstopn_racf_auth
#define __dscbdv    tstopn_dscbdv
#define fopen       tstopn_fopen
#define __listpd    tstopn_listpd
#define __walkpd    tstopn_walkpd
#define __renmemv   tstopn_renmemv
#define idcams      tstopn_idcams
#include "../src/ftpd#mvs.c"
#undef racf_auth
#undef __dscbdv
#undef fopen
#undef __listpd
#undef __walkpd
#undef __renmemv
#undef idcams

static void
fresh(int rc, int ind)
{
    static int acee;            /* any non-NULL ACEE: the stub ignores it */

    memset(&server, 0, sizeof(server));
    memset(&session, 0, sizeof(session));
    session.server = &server;
    session.acee = (void *)&acee;
    session.fsmode = FS_MVS;
    session.type = XFER_TYPE_A;
    strcpy(session.user, "IBMUSER");

    rakf_rc = rc;
    rakf_no = NULL;
    indicator = ind;
    asked[0] = '\0';
    opens = 0;
    scratches = 0;
    last_code = 0;
    last_text[0] = '\0';
}

typedef int (*command_t)(ftpd_session_t *, const char *);

/* One command that opens the data set, under the three answers that matter.
** 'rnfr' is the pending RNFR of an RNTO, NULL otherwise. */
static void
opening(const char *label, command_t cmd, const char *arg, const char *rnfr)
{
    static const struct {
        int rc;
        int ind;
        int refused;
    } cases[] = {
        { 4, 1, 1 },        /* no profile, indicator: OPEN ends in S913  */
        { 4, 0, 0 },        /* no profile, no indicator: OPEN works      */
        { 0, 1, 0 },        /* a profile permits the access              */
    };
    char msg[128];

    for (int i = 0; i < 3; i++) {
        fresh(cases[i].rc, cases[i].ind);
        if (rnfr)
            snprintf(session.rnfr_path, sizeof(session.rnfr_path), "%s",
                     rnfr);
        cmd(&session, arg);

        snprintf(msg, sizeof(msg), "%s, rc=%d, indicator %s: %s", label,
                 cases[i].rc, cases[i].ind ? "on" : "off",
                 cases[i].refused ? "550, not opened" : "opens");
        if (cases[i].refused)
            CHECK(denied() && opens == 0, msg);
        else
            CHECK(!denied() && opens > 0, msg);

        snprintf(msg, sizeof(msg), "%s, rc=%d, indicator %s: DD released",
                 label, cases[i].rc, cases[i].ind ? "on" : "off");
        CHECK(session.cur_dd[0] == '\0', msg);
    }
}

/* A profile permits the alias and refuses the data set behind it. */
static void
real_name_refused(const char *label, command_t cmd, const char *arg,
                  const char *real)
{
    char msg[128];

    fresh(0, 1);
    rakf_no = real;
    cmd(&session, arg);

    snprintf(msg, sizeof(msg), "%s, rc=8 for the real name: 550, not opened",
             label);
    CHECK(denied() && opens == 0, msg);
    snprintf(msg, sizeof(msg), "%s, rc=8 for the real name: DD released",
             label);
    CHECK(session.cur_dd[0] == '\0', msg);
}

static void
list_pds(const char *dsn)
{
    static const int ind[] = { 1, 0 };
    char msg[128];

    for (int i = 0; i < 2; i++) {
        fresh(4, ind[i]);
        session.in_pds = 1;
        strcpy(session.pds_name, dsn);
        strcpy(session.mvs_cwd, dsn);
        ftpd_mvs_list(&session, "", 1);
        snprintf(msg, sizeof(msg), "NLST of a PDS, rc=4, indicator %s: %s",
                 ind[i] ? "on" : "off",
                 ind[i] ? "550, not opened" : "opens");
        if (ind[i])
            CHECK(denied() && opens == 0, msg);
        else
            CHECK(!denied() && opens == 1, msg);
    }
}

int
main(int argc, char **argv)
{
    const char *dsn = (argc > 1 && argv[1][0]) ? argv[1] : DFLT_DSN;
    char lib[FTPD_MAX_DSN_LEN + 1];
    char alias[FTPD_MAX_DSN_LEN + 1];
    char liba[FTPD_MAX_DSN_LEN + 1];
    char q[FTPD_MAX_DSN_LEN + 3];
    char qa[FTPD_MAX_DSN_LEN + 3];
    char qlib[FTPD_MAX_DSN_LEN + 12];
    char qlib2[FTPD_MAX_DSN_LEN + 12];
    char qlibn[FTPD_MAX_DSN_LEN + 12];
    char qliba[FTPD_MAX_DSN_LEN + 12];
    char from[FTPD_MAX_DSN_LEN + 12];
    char qnew[FTPD_MAX_DSN_LEN + 8];
    char ddname[9];
    LOCWORK lw;

    printf("=== FTPD no profile, no ABEND S913 tests (#495) ===\n");

    snprintf(lib, sizeof(lib), "%s.LIB", dsn);
    snprintf(alias, sizeof(alias), "%s.ALIAS", dsn);
    snprintf(liba, sizeof(liba), "%s.LIBA", dsn);

    memset(&lw, 0, sizeof(lw));
    if (__locate(dsn, &lw) == 0 ||
        __dsalcf(ddname, "DSN=%s;DISP=(NEW,CATLG,DELETE);DSORG=PS;"
                 "RECFM=FB;LRECL=80;BLKSIZE=800;SPACE=TRK(1,1)", dsn) != 0) {
        CHECK(0, "the scratch data set could be allocated");
        return mbt_test_summary("TSTOPN");
    }
    __dsfree(ddname);
    if (__dsalcf(ddname, "DSN=%s;DISP=(NEW,CATLG,DELETE);DSORG=PO;"
                 "RECFM=FB;LRECL=80;BLKSIZE=800;SPACE=TRK(1,1,2)", lib) != 0) {
        CHECK(0, "the scratch PDS could be allocated");
        idcams(" DELETE '%s'", dsn);
        return mbt_test_summary("TSTOPN");
    }
    __dsfree(ddname);
    CHECK(idcams(" DEFINE ALIAS (NAME(%s) RELATE(%s))", alias, dsn) == 0 &&
          idcams(" DEFINE ALIAS (NAME(%s) RELATE(%s))", liba, lib) == 0,
          "the aliases could be defined");

    snprintf(q, sizeof(q), "'%s'", dsn);
    snprintf(qa, sizeof(qa), "'%s'", alias);
    snprintf(qlib, sizeof(qlib), "'%s(A)'", lib);
    snprintf(qlib2, sizeof(qlib2), "'%s(B)'", lib);
    snprintf(qlibn, sizeof(qlibn), "'%s(NEW)'", lib);
    snprintf(qliba, sizeof(qliba), "'%s(A)'", liba);
    snprintf(from, sizeof(from), "%s(A)", lib);
    snprintf(qnew, sizeof(qnew), "'%s.NEW'", dsn);

    opening("RETR", ftpd_mvs_retr, q, NULL);
    opening("RETR member", ftpd_mvs_retr, qlib, NULL);
    opening("STOR", ftpd_mvs_stor, q, NULL);
    opening("STOR member", ftpd_mvs_stor, qlibn, NULL);
    opening("APPE", ftpd_mvs_appe, q, NULL);
    opening("APPE member", ftpd_mvs_appe, qlibn, NULL);
    opening("DELE member", ftpd_mvs_dele, qlib, NULL);
    opening("RNFR member", ftpd_mvs_rnfr, qlib, NULL);
    opening("RNTO member", ftpd_mvs_rnto, qlib2, from);
    list_pds(lib);

    /* RAKF is asked for the name OPEN uses, not for the alias. */
    opening("RETR alias", ftpd_mvs_retr, qa, NULL);
    fresh(4, 1);
    ftpd_mvs_retr(&session, qa);
    CHECK(strcmp(asked, dsn) == 0, "RETR alias: RAKF asked for the real name");
    opening("STOR alias", ftpd_mvs_stor, qa, NULL);
    opening("RETR member of an alias", ftpd_mvs_retr, qliba, NULL);
    fresh(4, 1);
    ftpd_mvs_retr(&session, qliba);
    CHECK(strcmp(asked, lib) == 0,
          "RETR member of an alias: RAKF asked for the real name");
    real_name_refused("RETR alias", ftpd_mvs_retr, qa, dsn);
    real_name_refused("STOR alias", ftpd_mvs_stor, qa, dsn);
    real_name_refused("RETR member of an alias", ftpd_mvs_retr, qliba, lib);

    /* Nothing here opens the data set: unchanged. */
    fresh(4, 1);
    ftpd_mvs_dele(&session, q);
    CHECK(last_code == FTP_250 && scratches == 1, "DELE, rc=4: deletes");
    fresh(4, 1);
    ftpd_mvs_rmd(&session, q);
    CHECK(last_code == FTP_250 && scratches == 1, "RMD, rc=4: deletes");
    fresh(4, 1);
    snprintf(session.rnfr_path, sizeof(session.rnfr_path), "%s", dsn);
    ftpd_mvs_rnto(&session, qnew);
    CHECK(last_code == FTP_250, "RNTO, rc=4: renames");
    fresh(4, 1);
    snprintf(session.rnfr_path, sizeof(session.rnfr_path), "%s.NEW", dsn);
    ftpd_mvs_rnto(&session, q);
    CHECK(last_code == FTP_250, "RNTO back, rc=4: renames");

    /* deleting a data set takes its aliases with it */
    CHECK(idcams(" DELETE '%s'", lib) == 0 &&
          idcams(" DELETE '%s'", dsn) == 0 &&
          __locate(alias, &lw) != 0 && __locate(liba, &lw) != 0,
          "the scratch names are removed");

    return mbt_test_summary("TSTOPN");
}
