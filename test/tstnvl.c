/* TSTNVL.C
** Test for ftpd#494: a data set on a volume that is not mounted is answered
** 550 at once.  FTPD allocates an existing data set with S99NOMNT, so MVS
** does not ask the operator to mount the volume, and it opens the DD: a
** data set name handed to fopen() or to IDCAMS without FILE() would be
** allocated without S99NOMNT.  A member rename names the volume, a data
** set rename works on the VTOC and the catalog, not IDCAMS ALTER.
**
** The test compiles ftpd#mvs.c into this program with SVC 99, fopen(),
** idcams(), __renmemv() and __renamev() replaced, so it needs no volume
** that is not mounted: the replaced SVC 99 gives the answer MVS gives for
** one.  The replaced commands open and delete nothing.  The data set rename
** at the end is real.
**
** PARM='<name>' is a data set name that must not exist, default
** IBMUSER.FTPD.TNVL; "<name>.NEW" must not exist either.  The test
** allocates the first, so that the commands find a data set, and deletes it
** again.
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
#include <mvs/dscb.h>
#include <mvs/dynalloc.h>
#include <mvs/idcams.h>
#include <mvs/pds.h>
#include <mvs/racf.h>
#include <mbtcheck.h>
#include "tstdata.h"

#define DFLT_DSN    "IBMUSER.FTPD.TNVL"
#define NOT_MOUNTED 0x0218          /* S99ERROR                         */
#define IN_USE      0x0210          /* S99ERROR                         */

static ftpd_server_t    server;
static ftpd_session_t   session;

static int      svc99_error;        /* S99ERROR to answer, 0 = allocate */
static int      allocations;        /* allocations asked for            */
static int      mount_allowed;      /* allocations without S99NOMNT     */
static int      dd_freed;           /* unallocations                    */
static int      opens;              /* fopen()                          */
static int      opens_by_name;      /* ... of anything but "DD:"        */
static int      utilities;          /* idcams() and __renmemv()         */
static int      deletes_on_dd;      /* idcams() DELETE ... FILE(our DD) */
static char     renmem_vol[7];      /* volume given to __renmemv()      */
static int      renames;            /* __renamev()                      */
static int      renames_fail;       /* ... and it is to fail            */

extern int real_renamev(const char *dsn, const char *vol,
                        const char *newdsn) asm("@@RENAMV");
static int      last_code;
static char     last_text[256];

static int tstnvl_svc99(void *rb);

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
int ftpd_racf_allowed(int rc) { (void)rc; return 1; }
void ftpd_acee_enter(ftpd_session_t *s) { (void)s; }
void ftpd_acee_leave(ftpd_session_t *s) { (void)s; }

static FILE *
tstnvl_fopen(const char *name, const char *mode)
{
    (void)mode;
    opens++;
    if (strncmp(name, "DD:", 3) != 0)
        opens_by_name++;
    return NULL;
}

static int
tstnvl_idcams(const char *fmt, ...)
{
    char cmd[128];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(cmd, sizeof(cmd), fmt, ap);
    va_end(ap);

    utilities++;
    if (strstr(cmd, "DELETE ") && strstr(cmd, " FILE(TSTNVLDD)"))
        deletes_on_dd++;
    return 8;
}

static int
tstnvl_renmemv(const char *dsn, const char *vol, const char *oldmem,
               const char *newmem)
{
    (void)dsn; (void)oldmem; (void)newmem;
    utilities++;
    if (vol)
        snprintf(renmem_vol, sizeof(renmem_vol), "%s", vol);
    return 8;
}

static int
tstnvl_renamev(const char *dsn, const char *vol, const char *newdsn)
{
    renames++;
    if (renames_fail) {
        errno = EIO;
        return 8;
    }
    return real_renamev(dsn, vol, newdsn);
}

#define __svc99     tstnvl_svc99
#define fopen       tstnvl_fopen
#define idcams      tstnvl_idcams
#define __renmemv   tstnvl_renmemv
#define __renamev   tstnvl_renamev
#include "../src/ftpd#mvs.c"
#undef __svc99
#undef fopen
#undef idcams
#undef __renmemv
#undef __renamev

/* The replaced SVC 99: count, and answer svc99_error. */
static int
tstnvl_svc99(void *p)
{
    s99_rb_t *rb = p;

    if (rb->verb != 0x01) {
        dd_freed++;
        return 0;
    }

    allocations++;
    if (!(rb->flag1 & 0x20))        /* S99NOMNT */
        mount_allowed++;

    if (svc99_error) {
        rb->error = (short)svc99_error;
        return 4;
    }

    {
        s99_tu_t **list = rb->txtptr;
        s99_tu_t *tu = (s99_tu_t *)((unsigned long)list[0] & 0x7FFFFFFF);

        if (tu->key == 0x0055)      /* DALRTDDN */
            memcpy(tu->parm1, "TSTNVLDD", 8);
    }
    return 0;
}

static void
fresh(int error)
{
    static int acee;            /* any non-NULL ACEE: the stub ignores it */

    memset(&server, 0, sizeof(server));
    memset(&session, 0, sizeof(session));
    session.server = &server;
    session.acee = (void *)&acee;
    session.fsmode = FS_MVS;
    session.type = XFER_TYPE_A;
    strcpy(session.user, "IBMUSER");

    svc99_error = error;
    allocations = 0;
    mount_allowed = 0;
    dd_freed = 0;
    opens = 0;
    opens_by_name = 0;
    utilities = 0;
    deletes_on_dd = 0;
    renmem_vol[0] = '\0';
    renames = 0;
    renames_fail = 0;
    last_code = 0;
    last_text[0] = '\0';
}

/* What every command must answer for a volume that is not mounted. */
static void
refused(const char *label)
{
    char msg[128];

    snprintf(msg, sizeof(msg), "%s: 550 volume is not mounted", label);
    CHECK(last_code == FTP_550 &&
          strstr(last_text, "is on a volume that is not mounted") != NULL,
          msg);
    snprintf(msg, sizeof(msg), "%s: allocated with S99NOMNT only", label);
    CHECK(allocations > 0 && mount_allowed == 0, msg);
    snprintf(msg, sizeof(msg), "%s: nothing opened, deleted or renamed",
             label);
    CHECK(opens == 0 && utilities == 0 && renames == 0, msg);
    snprintf(msg, sizeof(msg), "%s: no DD left to release", label);
    CHECK(session.cur_dd[0] == '\0', msg);
}

typedef int (*command_t)(ftpd_session_t *, const char *);

static void
not_mounted(const char *label, command_t cmd, const char *arg)
{
    fresh(NOT_MOUNTED);
    cmd(&session, arg);
    refused(label);
}

int
main(int argc, char **argv)
{
    const char *dsn = (argc > 1 && argv[1][0]) ? argv[1] : DFLT_DSN;
    char q[FTPD_MAX_DSN_LEN + 3];
    char qm[FTPD_MAX_DSN_LEN + 12];
    char other[FTPD_MAX_DSN_LEN + 12];
    char newdsn[FTPD_MAX_DSN_LEN + 8];
    char ddname[9];
    LOCWORK lw;

    printf("=== FTPD volume not mounted tests (#494) ===\n");

    memset(&lw, 0, sizeof(lw));
    if (__locate(dsn, &lw) == 0 ||
        __dsalcf(ddname, "DSN=%s;DISP=(NEW,CATLG,DELETE);DSORG=PS;"
                 "RECFM=FB;LRECL=80;BLKSIZE=800;SPACE=TRK(1,1)", dsn) != 0) {
        CHECK(0, "the scratch data set could be allocated");
        return mbt_test_summary("TSTNVL");
    }
    __dsfree(ddname);

    snprintf(q, sizeof(q), "'%s'", dsn);
    snprintf(qm, sizeof(qm), "'%s(A)'", dsn);
    snprintf(other, sizeof(other), "'%s.NEW'", dsn);
    snprintf(newdsn, sizeof(newdsn), "%s.NEW", dsn);

    not_mounted("RETR", ftpd_mvs_retr, q);
    not_mounted("RETR member", ftpd_mvs_retr, qm);
    not_mounted("STOR", ftpd_mvs_stor, q);
    not_mounted("STOR member", ftpd_mvs_stor, qm);
    not_mounted("APPE", ftpd_mvs_appe, q);
    not_mounted("APPE member", ftpd_mvs_appe, qm);
    not_mounted("DELE", ftpd_mvs_dele, q);
    not_mounted("DELE member", ftpd_mvs_dele, qm);
    not_mounted("RMD", ftpd_mvs_rmd, q);
    not_mounted("RNFR member", ftpd_mvs_rnfr, qm);

    fresh(NOT_MOUNTED);
    strcpy(session.rnfr_path, dsn);
    ftpd_mvs_rnto(&session, other);
    refused("RNTO");

    fresh(NOT_MOUNTED);
    snprintf(session.rnfr_path, sizeof(session.rnfr_path), "%s(A)", dsn);
    snprintf(qm, sizeof(qm), "'%s(B)'", dsn);
    ftpd_mvs_rnto(&session, qm);
    refused("RNTO member");

    /* LIST in a partitioned data set whose volume went away after CWD */
    fresh(NOT_MOUNTED);
    session.in_pds = 1;
    strcpy(session.pds_name, dsn);
    strcpy(session.mvs_cwd, dsn);
    ftpd_mvs_list(&session, "", 1);
    refused("NLST of a PDS");

    /* A mounted volume: the DD is opened by its name and released again
    ** when the open fails. */
    fresh(0);
    ftpd_mvs_stor(&session, q);
    CHECK(allocations == 1 && mount_allowed == 0,
          "STOR, mounted: allocated with S99NOMNT");
    CHECK(opens == 1 && opens_by_name == 0, "STOR, mounted: opens DD:");
    CHECK(dd_freed == 1 && session.cur_dd[0] == '\0',
          "STOR, open failed: the DD is released");

    fresh(0);
    ftpd_mvs_retr(&session, q);
    CHECK(opens == 1 && opens_by_name == 0, "RETR, mounted: opens DD:");
    CHECK(dd_freed == 1 && session.cur_dd[0] == '\0',
          "RETR, open failed: the DD is released");

    /* The data set cannot be allocated for another reason: IDCAMS is not
    ** run without the DD, and nothing is renamed. */
    fresh(IN_USE);
    ftpd_mvs_dele(&session, q);
    CHECK(last_code == FTP_550 && utilities == 0,
          "DELE, allocation failed: 550, IDCAMS not run");
    fresh(IN_USE);
    ftpd_mvs_rmd(&session, q);
    CHECK(last_code == FTP_550 && utilities == 0,
          "RMD, allocation failed: 550, IDCAMS not run");
    fresh(IN_USE);
    strcpy(session.rnfr_path, dsn);
    ftpd_mvs_rnto(&session, other);
    CHECK(last_code == FTP_550 && utilities == 0 && renames == 0,
          "RNTO, allocation failed: 550, nothing renamed");

    /* DELETE works on the DD that was allocated, and releases it. */
    fresh(0);
    ftpd_mvs_dele(&session, q);
    CHECK(utilities == 1 && deletes_on_dd == 1, "DELE: DELETE with FILE()");
    CHECK(dd_freed == 1 && session.cur_dd[0] == '\0', "DELE: DD released");
    fresh(0);
    ftpd_mvs_rmd(&session, q);
    CHECK(utilities == 1 && deletes_on_dd == 1, "RMD: DELETE with FILE()");

    /* A member rename names the volume. */
    fresh(0);
    snprintf(session.rnfr_path, sizeof(session.rnfr_path), "%s(A)", dsn);
    ftpd_mvs_rnto(&session, qm);
    CHECK(utilities == 1 && renmem_vol[0] != '\0',
          "RNTO member: __renmemv() with the volume");

    /* A data set rename that fails on the volume leaves the catalog as it
    ** was. */
    fresh(0);
    renames_fail = 1;
    strcpy(session.rnfr_path, dsn);
    ftpd_mvs_rnto(&session, other);
    memset(&lw, 0, sizeof(lw));
    CHECK(last_code == FTP_550 && renames == 1 && __locate(dsn, &lw) == 0,
          "RNTO, RENAME failed: 550, the old name stays cataloged");
    memset(&lw, 0, sizeof(lw));
    CHECK(__locate(newdsn, &lw) != 0,
          "RNTO, RENAME failed: the new name is not left cataloged");

    /* The real rename, and back. */
    fresh(0);
    strcpy(session.rnfr_path, dsn);
    ftpd_mvs_rnto(&session, other);
    CHECK(last_code == FTP_250, "RNTO: 250");
    memset(&lw, 0, sizeof(lw));
    CHECK(__locate(newdsn, &lw) == 0, "RNTO: the new name is cataloged");
    memset(&lw, 0, sizeof(lw));
    CHECK(__locate(dsn, &lw) != 0, "RNTO: the old name is not");
    CHECK(utilities == 0, "RNTO: no IDCAMS");

    fresh(0);
    strcpy(session.rnfr_path, newdsn);
    ftpd_mvs_rnto(&session, q);
    CHECK(last_code == FTP_250, "RNTO back: 250");

    CHECK(idcams(" DELETE '%s'", dsn) == 0, "the scratch data set is deleted");

    return mbt_test_summary("TSTNVL");
}
