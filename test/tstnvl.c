/* TSTNVL.C
** Test for ftpd#494: a data set on a volume that is not mounted is answered
** 550 at once.  FTPD allocates an existing data set with S99NOMNT, so MVS
** does not ask the operator to mount the volume, and it opens the DD: a
** data set name handed to fopen() or to IDCAMS without FILE() would be
** allocated without S99NOMNT.  A member rename names the volume, a data
** set rename works on the VTOC and the catalog, not IDCAMS ALTER.
**
** A data set rename takes the number of volumes from the JFCB of its DD
** (#509).  Its cases use a real DD; for the count alone get_dsab() is
** replaced, to give a JFCB that names more volumes than the test system has
** to spare, or none.
**
** The test compiles ftpd#mvs.c into this program with SVC 99, fopen(),
** idcams(), __renmemv() and __renamev() replaced, so it needs no volume
** that is not mounted: the replaced SVC 99 gives the answer MVS gives for
** one.  The replaced commands open and delete nothing.  The data set renames
** at the end are real, and so are the catalog aliases: a member named
** through an alias has to reach DELETE and __renmemv() under the real name,
** and a data set rename has to keep the aliases of the data set.
**
** A name read from the catalog goes into a command only when it is a data
** set name.  LISTCAT is replaced for these cases, to list names that are
** none.
**
** A data set rename must not reach a second data set: cataloging a name of
** the generation form under a generation data group enters it into the
** group, and a full group scratches its oldest generation.  The group and
** the expiration date of a catalog entry are real here, too.
**
** PARM='<name>' is a data set name that must not exist, default
** IBMUSER.FTPD.TNVL; no data set or alias may exist under it or under
** "<name>." either.  The test allocates the data set, so that the commands
** find one, a PDS "<name>.LIB", the aliases "<name>.ALIAS" and
** "<name>.LIBA" and a generation data group "<name>.GDG" with three
** generations, and deletes them again.
**
** MVS only: the catalog, SVC 99, the JFCB, and the MVS headers ftpd#mvs.c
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
#include "ftpd#lck.h"
#include <mvs/dd.h>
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
static int      allocs_at_connect;  /* allocations, unallocations and   */
static int      freed_at_connect;   /* fopen() calls when the data      */
static int      opens_at_connect;   /* connection was opened            */
static int      utilities;          /* idcams() and __renmemv()         */
static int      deletes_on_dd;      /* idcams() DELETE ... FILE(our DD) */
static char     renmem_vol[7];      /* volume given to __renmemv()      */
static char     renmem_dsn[45];     /* ... and the data set name        */
static int      renmem_freed;       /* unallocations before __renmemv() */
static int      real_dd;            /* SVC 99 is not replaced           */
static int      jfcb_volumes;       /* volumes the JFCB of a DD names,
                                       0 = the real JFCB, -1 = no JFCB  */
static char     delete_cmd[128];    /* the last idcams() DELETE         */
static int      alias_fails;        /* DEFINE ALIAS is to fail          */
static int      defines;            /* DEFINE ALIAS                     */
static char     listed[2][128];     /* what LISTCAT is to print, or ""  */
static char     wtos[512];          /* what went to the console         */
static int      renames;            /* __renamev()                      */
static int      renames_fail;       /* ... and it is to fail            */
static char     blind[45];          /* LISTCAT of this name fails       */

extern int real_renamev(const char *dsn, const char *vol,
                        const char *newdsn) asm("@@RENAMV");
static int      last_code;
static char     last_text[256];

static int tstnvl_svc99(void *rb);
static DSAB *tstnvl_get_dsab(void *tcb, const char *ddname);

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

/* The data connection always stands: STOR and APPE open the data set only
** after it (#516), so a failed one would end them before the OPEN. */
int
ftpd_data_open(ftpd_session_t *s)
{
    (void)s;
    allocs_at_connect = allocations;
    freed_at_connect = dd_freed;
    opens_at_connect = opens;
    return 0;
}
int ftpd_racf_allowed(int rc) { (void)rc; return 1; }
void ftpd_acee_enter(ftpd_session_t *s) { (void)s; }
void ftpd_acee_leave(ftpd_session_t *s) { (void)s; }
int  ftpd_lck_acquire(ftpd_session_t *s, const char *dsn)
{ (void)s; (void)dsn; return FTPD_LCK_HELD; }
void ftpd_lck_release(ftpd_session_t *s) { (void)s; }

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

    /* real: it is what keeps the aliases of a renamed data set */
    if (strstr(cmd, "DEFINE ALIAS ")) {
        defines++;
        return alias_fails ? 8 : idcams("%s", cmd);
    }

    /* real: it removes a catalog entry that has not expired */
    if (strstr(cmd, " NOSCRATCH PURGE"))
        return idcams("%s", cmd);

    utilities++;
    snprintf(delete_cmd, sizeof(delete_cmd), "%s", cmd);
    if (strstr(cmd, "DELETE ") && strstr(cmd, " FILE(TSTNVLDD)"))
        deletes_on_dd++;
    return 8;
}

/* LISTCAT: the lines in listed[] when there are any, else the real one. */
static int
tstnvl_idcams_sysprint(IDCAMS_SYSPRINT fn, void *arg, const char *fmt, ...)
{
    char cmd[128];
    va_list ap;
    int i;

    if (listed[0][0]) {
        for (i = 0; i < 2; i++)
            fn(arg, 0, listed[i], (int)strlen(listed[i]));
        return 0;
    }

    va_start(ap, fmt);
    vsnprintf(cmd, sizeof(cmd), fmt, ap);
    va_end(ap);

    if (blind[0]) {
        char want[64];

        snprintf(want, sizeof(want), " LISTCAT ENTRIES(%s)", blind);
        if (strcmp(cmd, want) == 0)
            return 16;
    }

    return idcams_sysprint(fn, arg, "%s", cmd);
}

/* The session's ACEE is a dummy, so RACF is not asked.  What it answers for
** an OPEN is TSTOPN's case. */
static int
tstnvl_racf_auth(ACEE *acee, const char *classname, const char *resource,
                 int attr)
{
    (void)acee; (void)classname; (void)resource; (void)attr;
    return 0;
}

static void
tstnvl_wto(const char *fmt, ...)
{
    char line[128];
    va_list ap;
    size_t used = strlen(wtos);

    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);

    snprintf(wtos + used, sizeof(wtos) - used, "%s\n", line);
}

static int
tstnvl_renmemv(const char *dsn, const char *vol, const char *oldmem,
               const char *newmem)
{
    (void)oldmem; (void)newmem;
    utilities++;
    renmem_freed = dd_freed;
    snprintf(renmem_dsn, sizeof(renmem_dsn), "%s", dsn);
    if (vol)
        snprintf(renmem_vol, sizeof(renmem_vol), "%s", vol);
    return 8;
}

static int
tstnvl_renamev(const char *dsn, const char *vol, const char *newdsn)
{
    renames++;
    if (renames_fail) {
        /* 2: take the new name's catalog entry away, so that the
        ** UNCATALOG of the rollback fails too */
        if (renames_fail == 2)
            idcams(" DELETE '%s' NOSCRATCH", newdsn);
        errno = EIO;
        return 8;
    }
    return real_renamev(dsn, vol, newdsn);
}

#define __svc99     tstnvl_svc99
#define get_dsab    tstnvl_get_dsab
#define fopen       tstnvl_fopen
#define idcams      tstnvl_idcams
#define idcams_sysprint tstnvl_idcams_sysprint
#define __renmemv   tstnvl_renmemv
#define __renamev   tstnvl_renamev
#define ftpd_log_wto    tstnvl_wto
#define racf_auth   tstnvl_racf_auth
#include "../src/ftpd#mvs.c"
#undef __svc99
#undef get_dsab
#undef fopen
#undef idcams
#undef idcams_sysprint
#undef __renmemv
#undef __renamev
#undef ftpd_log_wto
#undef racf_auth

/* The replaced SVC 99: count, and answer svc99_error.  With real_dd the
** request is passed on: a member rename takes the name and the volume it
** gives __renmemv() from the DD, so there has to be one. */
static int
tstnvl_svc99(void *p)
{
    s99_rb_t *rb = p;

    if (rb->verb != 0x01) {
        dd_freed++;
        return real_dd ? __svc99(p) : 0;
    }

    allocations++;
    if (!(rb->flag1 & 0x20))        /* S99NOMNT */
        mount_allowed++;

    if (svc99_error) {
        rb->error = (short)svc99_error;
        return 4;
    }
    if (real_dd)
        return __svc99(p);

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

    real_dd = 0;
    jfcb_volumes = 0;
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
    allocs_at_connect = -1;
    freed_at_connect = -1;
    opens_at_connect = -1;
    utilities = 0;
    deletes_on_dd = 0;
    renmem_vol[0] = '\0';
    renmem_dsn[0] = '\0';
    renmem_freed = -1;
    delete_cmd[0] = '\0';
    alias_fails = 0;
    defines = 0;
    listed[0][0] = '\0';
    listed[1][0] = '\0';
    wtos[0] = '\0';
    renames = 0;
    renames_fail = 0;
    blind[0] = '\0';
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

/* An empty data set on 'vol' that no catalog knows, and its deletion. */
static int
uncataloged(const char *dsn, const char *vol, const char *dcb)
{
    char ddname[9];

    if (__dsalcf(ddname, "DSN=%s;DISP=(NEW,KEEP);UNIT=SYSDA;VOLSER=%s;%s;"
                 "RECFM=FB;LRECL=80;BLKSIZE=800;SPACE=TRK(1,1)",
                 dsn, vol, dcb) != 0)
        return 0;
    __dsfree(ddname);
    return 1;
}

static int
scratched(const char *dsn, const char *vol)
{
    char ddname[9];

    if (__dsalcf(ddname, "DSN=%s;DISP=(OLD,DELETE);UNIT=SYSDA;VOLSER=%s",
                 dsn, vol) != 0)
        return 0;
    __dsfree(ddname);
    return 1;
}

/* Is 'dsn' cataloged and on the volume the catalog names? */
static int
present(const char *dsn)
{
    LOCWORK lw;
    DSCB dscb;
    char vol[7];

    memset(&lw, 0, sizeof(lw));
    if (__locate(dsn, &lw) != 0)
        return 0;
    catvol_serial(&lw, 0, vol);
    return __dscbdv(dsn, vol, &dscb) == 0;
}

static int
cataloged(const char *dsn)
{
    LOCWORK lw;

    memset(&lw, 0, sizeof(lw));
    return __locate(dsn, &lw) == 0;
}

/* RNFR 'from' and RNTO 'to' */
static void
rename_to(const char *from, const char *to)
{
    char arg[FTPD_MAX_DSN_LEN + 32];

    real_dd = 1;
    strcpy(session.rnfr_path, from);
    snprintf(arg, sizeof(arg), "'%s'", to);
    ftpd_mvs_rnto(&session, arg);
}

/* A generation of the test's group, unless it is there. */
static void
generation(const char *dsn)
{
    char ddname[9];

    if (!cataloged(dsn) &&
        __dsalcf(ddname, "DSN=%s;DISP=(NEW,CATLG,DELETE);DSORG=PS;RECFM=FB;"
                 "LRECL=80;BLKSIZE=800;SPACE=TRK(1,1)", dsn) == 0)
        __dsfree(ddname);
}

/* RNTO of 'from' is refused with 'why' and changes neither name.  A rename
** that went through is taken back, so that each case stands by itself. */
static void
rename_refused(const char *label, const char *from, const char *to,
               const char *why)
{
    int before = cataloged(to);
    char msg[128];

    rename_to(from, to);
    snprintf(msg, sizeof(msg), "%s: 550", label);
    CHECK(last_code == FTP_550 && strstr(last_text, why) != NULL, msg);
    snprintf(msg, sizeof(msg), "%s: nothing renamed or cataloged", label);
    CHECK(renames == 0 && present(from) && cataloged(to) == before, msg);
    if (!cataloged(from) && cataloged(to) && !before) {
        fresh(0);
        rename_to(to, from);
    }
}

typedef int (*command_t)(ftpd_session_t *, const char *);

static void
not_mounted(const char *label, command_t cmd, const char *arg)
{
    fresh(NOT_MOUNTED);
    cmd(&session, arg);
    refused(label);
}

/* The address form of jfcbexad and JFCBXTTR: 16 bytes in front of the block */
static void
swa_address(void *field, const void *block)
{
    unsigned long at = (unsigned long)block - 16;
    unsigned char *f = field;

    f[0] = (unsigned char)(at >> 16);
    f[1] = (unsigned char)(at >> 8);
    f[2] = (unsigned char)at;
}

/* The DSAB of a DD.  With jfcb_volumes it is one whose JFCB names that many
** volumes; nothing else of that JFCB is filled in. */
static DSAB *
tstnvl_get_dsab(void *tcb, const char *ddname)
{
    static DSAB dsab;
    static TIOTDD dd;
    static JFCB jfcb;

    if (!jfcb_volumes)
        return get_dsab(tcb, ddname);
    if (jfcb_volumes < 0)
        return NULL;

    jfcb.jfcbnvol = jfcb_volumes;
    swa_address(dd.TIOEJFCB, &jfcb);
    dsab.dsabtiot = &dd;
    return &dsab;
}

/* A JFCB with 36 volumes: five in the JFCB, then three extension blocks */
static void
volume_list(void)
{
    static JFCB jfcb;
    static unsigned char ext[3][176];
    static const int probe[] = { 0, 4, 5, 19, 20, 34, 35 };
    char vol[7];
    char want[8];
    int right = 0;
    int i;
    int n;

    for (i = 0; i < 36; i++) {
        void *at;

        if (i < 5)
            at = jfcb.jfcbvols + i * 6;
        else
            at = ext[(i - 5) / 15] + 4 + (i - 5) % 15 * 6;
        snprintf(want, sizeof(want), "V%05d", i);
        memcpy(at, want, 6);
    }
    swa_address(jfcb.jfcbexad, ext[0]);
    swa_address(ext[0], ext[1]);
    swa_address(ext[1], ext[2]);
    jfcb.jfcbnvol = 36;

    for (n = 0; n < (int)(sizeof(probe) / sizeof(probe[0])); n++) {
        snprintf(want, sizeof(want), "V%05d", probe[n]);
        if (jfcb_volume(&jfcb, probe[n], vol) == 0 && strcmp(vol, want) == 0)
            right++;
    }
    CHECK(right == n, "the volumes of a JFCB and its extension blocks");

    memset(ext[0], 0, 3);           /* the chain ends after one block */
    CHECK(jfcb_volume(&jfcb, 19, vol) == 0 &&
          jfcb_volume(&jfcb, 20, vol) == -1,
          "no volume behind the end of the chain");
}

int
main(int argc, char **argv)
{
    const char *dsn = (argc > 1 && argv[1][0]) ? argv[1] : DFLT_DSN;
    char q[FTPD_MAX_DSN_LEN + 3];
    char qm[FTPD_MAX_DSN_LEN + 12];
    char other[FTPD_MAX_DSN_LEN + 12];
    char newdsn[FTPD_MAX_DSN_LEN + 8];
    char lib[FTPD_MAX_DSN_LEN + 8];
    char liba[FTPD_MAX_DSN_LEN + 8];
    char dsna[FTPD_MAX_DSN_LEN + 8];
    char want[FTPD_MAX_DSN_LEN + 32];
    struct catlist *cl;
    char ddname[9];
    char vol[7];
    char libvol[7];
    LOCWORK lw;

    printf("=== FTPD volume not mounted tests (#494) ===\n");

    volume_list();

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
    ** when the open fails.  STOR allocates three times: once to name the
    ** data set for its lock (#520), once to ask ahead of the data
    ** connection, and once for the OPEN after it (#516). */
    fresh(0);
    ftpd_mvs_stor(&session, q);
    CHECK(allocations == 3 && mount_allowed == 0,
          "STOR, mounted: allocated with S99NOMNT");
    CHECK(allocs_at_connect == 2 && freed_at_connect == 2 &&
          opens_at_connect == 0,
          "STOR, mounted: no DD held or opened at the data connection");
    CHECK(opens == 1 && opens_by_name == 0, "STOR, mounted: opens DD:");
    CHECK(dd_freed == 3 && session.cur_dd[0] == '\0',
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

    /* A member rename names the volume, and holds its DD until it is done. */
    fresh(0);
    real_dd = 1;
    snprintf(session.rnfr_path, sizeof(session.rnfr_path), "%s(A)", dsn);
    ftpd_mvs_rnto(&session, qm);
    CHECK(utilities == 1 && renmem_vol[0] != '\0',
          "RNTO member: __renmemv() with the volume");
    /* the one DD released before __renmemv() is the lock's look-up */
    CHECK(renmem_freed == 1 && dd_freed == 2 && session.cur_dd[0] == '\0',
          "RNTO member: the DD is held over __renmemv(), then released");

    /* A data set rename that fails on the volume leaves the catalog as it
    ** was. */
    fresh(0);
    real_dd = 1;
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
    real_dd = 1;
    strcpy(session.rnfr_path, dsn);
    ftpd_mvs_rnto(&session, other);
    CHECK(last_code == FTP_250, "RNTO: 250");
    memset(&lw, 0, sizeof(lw));
    CHECK(__locate(newdsn, &lw) == 0, "RNTO: the new name is cataloged");
    memset(&lw, 0, sizeof(lw));
    CHECK(__locate(dsn, &lw) != 0, "RNTO: the old name is not");
    CHECK(utilities == 0, "RNTO: no IDCAMS");

    fresh(0);
    real_dd = 1;
    strcpy(session.rnfr_path, newdsn);
    ftpd_mvs_rnto(&session, q);
    CHECK(last_code == FTP_250, "RNTO back: 250");

    /* More volumes than one work area of __locate() holds (#509).  The
    ** count of __locate() stops at 20 there, so the JFCB of the DD has to
    ** tell.  Only its count is made up: the data set is on one volume, and
    ** a rename that goes through does rename it, and is taken back. */
    fresh(0);
    real_dd = 1;
    jfcb_volumes = 21;
    rename_refused("RNTO, 21 volumes", dsn, newdsn, "is on too many volumes");
    CHECK(session.cur_dd[0] == '\0', "... the DD is released");

    fresh(0);
    real_dd = 1;
    jfcb_volumes = 20;
    rename_to(dsn, newdsn);
    CHECK(last_code == FTP_250 && present(newdsn) && !cataloged(dsn),
          "RNTO, 20 volumes: 250");
    fresh(0);
    real_dd = 1;
    rename_to(newdsn, dsn);
    CHECK(last_code == FTP_250, "RNTO back after it: 250");

    fresh(0);
    real_dd = 1;
    jfcb_volumes = -1;
    rename_refused("RNTO, no JFCB", dsn, newdsn, "could not be allocated");

    /* The rollback cannot remove the new entry: it says so. */
    fresh(0);
    real_dd = 1;
    renames_fail = 2;
    strcpy(session.rnfr_path, dsn);
    ftpd_mvs_rnto(&session, other);
    CHECK(last_code == FTP_550 && strstr(wtos, "FTPD083W") != NULL,
          "RNTO, rollback failed: FTPD083W on the console");

    /* --- catalog aliases --------------------------------------------- */
    snprintf(lib, sizeof(lib), "%s.LIB", dsn);
    snprintf(liba, sizeof(liba), "%s.LIBA", dsn);
    snprintf(dsna, sizeof(dsna), "%s.ALIAS", dsn);
    if (__dsalcf(ddname, "DSN=%s;DISP=(NEW,CATLG,DELETE);DSORG=PO;DIRBLKS=2;"
                 "RECFM=FB;LRECL=80;BLKSIZE=800;SPACE=TRK(1,1)", lib) != 0) {
        CHECK(0, "the scratch PDS could be allocated");
        return mbt_test_summary("TSTNVL");
    }
    __dsfree(ddname);
    CHECK(idcams(" DEFINE ALIAS (NAME(%s) RELATE(%s))", liba, lib) == 0 &&
          idcams(" DEFINE ALIAS (NAME(%s) RELATE(%s))", dsna, dsn) == 0,
          "the aliases are defined");

    fresh(0);
    snprintf(qm, sizeof(qm), "'%s(A)'", liba);
    ftpd_mvs_dele(&session, qm);
    snprintf(want, sizeof(want), " DELETE '%s(A)' FILE(", lib);
    CHECK(strstr(delete_cmd, want) != NULL,
          "DELE member through an alias: DELETE under the real name");

    fresh(0);
    real_dd = 1;
    snprintf(session.rnfr_path, sizeof(session.rnfr_path), "%s(A)", liba);
    snprintf(qm, sizeof(qm), "'%s(B)'", liba);
    ftpd_mvs_rnto(&session, qm);
    CHECK(strcmp(renmem_dsn, lib) == 0,
          "RNTO member through an alias: __renmemv() under the real name");

    /* An uncataloged data set on the same volume may have the name of an
    ** alias.  The alias stays an alias: nothing may act on that data set. */
    /* each on the volume of the alias's target */
    memset(&lw, 0, sizeof(lw));
    __locate(dsn, &lw);
    catvol_serial(&lw, 0, vol);
    memset(&lw, 0, sizeof(lw));
    __locate(lib, &lw);
    catvol_serial(&lw, 0, libvol);
    CHECK(uncataloged(dsna, vol, "DSORG=PS") &&
          uncataloged(liba, libvol, "DSORG=PO;DIRBLKS=2"),
          "uncataloged data sets under the alias names");

    fresh(0);
    snprintf(qm, sizeof(qm), "'%s(A)'", liba);
    ftpd_mvs_dele(&session, qm);
    snprintf(want, sizeof(want), " DELETE '%s(A)' FILE(", lib);
    CHECK(strstr(delete_cmd, want) != NULL,
          "... DELE member through the alias: still under the real name");

    fresh(0);
    real_dd = 1;
    snprintf(session.rnfr_path, sizeof(session.rnfr_path), "%s(A)", liba);
    snprintf(qm, sizeof(qm), "'%s(B)'", liba);
    ftpd_mvs_rnto(&session, qm);
    CHECK(strcmp(renmem_dsn, lib) == 0,
          "... RNTO member through the alias: still under the real name");

    fresh(0);
    real_dd = 1;
    strcpy(session.rnfr_path, dsna);
    ftpd_mvs_rnto(&session, other);
    memset(&lw, 0, sizeof(lw));
    CHECK(last_code == FTP_550 &&
          strstr(last_text, "is a catalog alias") != NULL && renames == 0 &&
          __locate(newdsn, &lw) != 0,
          "... RNTO of the data set alias: 550, nothing renamed");

    CHECK(scratched(dsna, vol) && scratched(liba, libvol),
          "the uncataloged data sets are deleted");

    /* DELE of the alias itself keeps the name: it removes the alias only */
    fresh(0);
    snprintf(qm, sizeof(qm), "'%s'", liba);
    ftpd_mvs_dele(&session, qm);
    snprintf(want, sizeof(want), " DELETE '%s' FILE(", liba);
    CHECK(strstr(delete_cmd, want) != NULL,
          "DELE of an alias: DELETE under the alias name");

    fresh(0);
    real_dd = 1;
    strcpy(session.rnfr_path, dsn);
    ftpd_mvs_rnto(&session, other);
    memset(&lw, 0, sizeof(lw));
    CHECK(last_code == FTP_250 && strstr(last_text, "alias") == NULL &&
          __locate(dsna, &lw) == 0,
          "RNTO of a data set with an alias: the alias is kept");
    cl = catlist_read(dsna);
    CHECK(cl && cl->is_alias && strcmp(cl->real, newdsn) == 0,
          "... and stands for the new name");
    free(cl);

    fresh(0);
    real_dd = 1;
    alias_fails = 1;
    strcpy(session.rnfr_path, newdsn);
    ftpd_mvs_rnto(&session, q);
    CHECK(last_code == FTP_250 &&
          strstr(last_text, "not every alias") != NULL &&
          strstr(wtos, "FTPD084W") != NULL,
          "RNTO, alias not defined again: 250 says so, FTPD084W");

    /* --- names from the catalog that are no data set names ------------ */
    {
        const char *bad[3] = { "%s;X", "%s X", "%s(X)" };
        char name[FTPD_MAX_DSN_LEN + 16];
        char msg[128];
        int i;

        for (i = 0; i < 3; i++) {
            snprintf(name, sizeof(name), bad[i], lib);

            /* a real DD: the lock takes the data set behind the alias
            ** from it, whatever the catalog lists */
            fresh(0);
            real_dd = 1;
            snprintf(listed[0], sizeof(listed[0]), " ALIAS --------- %s",
                     liba);
            snprintf(listed[1], sizeof(listed[1]), "     NONVSAM--%s   ",
                     name);
            snprintf(qm, sizeof(qm), "'%s(A)'", liba);
            ftpd_mvs_dele(&session, qm);
            snprintf(want, sizeof(want), " DELETE '%s(A)' FILE(", liba);
            snprintf(msg, sizeof(msg),
                     "DELE member, listed name %d not usable: not used", i);
            CHECK(strstr(delete_cmd, want) != NULL, msg);
        }

        fresh(0);
        real_dd = 1;
        snprintf(listed[0], sizeof(listed[0]), " NONVSAM ------- %s", dsn);
        snprintf(listed[1], sizeof(listed[1]), "     ALIAS----%s;X", dsna);
        strcpy(session.rnfr_path, dsn);
        ftpd_mvs_rnto(&session, other);
        CHECK(last_code == FTP_250 && defines == 0 &&
              strstr(last_text, "not every alias") != NULL &&
              strstr(wtos, "FTPD084W") != NULL,
              "RNTO, listed alias not usable: no DEFINE, FTPD084W");

        fresh(0);
        real_dd = 1;
        strcpy(session.rnfr_path, newdsn);
        ftpd_mvs_rnto(&session, q);
        CHECK(last_code == FTP_250, "RNTO back after it: 250");
    }

    /* --- generation data groups --------------------------------------- */
    {
        char grp[FTPD_MAX_DSN_LEN + 8];
        char gen[4][FTPD_MAX_DSN_LEN + 20];
        char next[FTPD_MAX_DSN_LEN + 20];
        char nogroup[FTPD_MAX_DSN_LEN + 20];
        int i;

        CHECK(generation_name("A.G0001V00") && generation_name("A.B.G9999V99")
              && !generation_name("G0001V00")
              && !generation_name("A.G001V00")
              && !generation_name("A.G0001V0X")
              && !generation_name("A.XG0001V00"),
              "the names that have the form of a generation");

        snprintf(grp, sizeof(grp), "%s.GDG", dsn);
        for (i = 0; i < 4; i++)
            snprintf(gen[i], sizeof(gen[i]), "%s.G%04dV00", grp, i + 1);
        snprintf(next, sizeof(next), "%s.G0009V00", grp);
        snprintf(nogroup, sizeof(nogroup), "%s.NOG.G0001V00", dsn);

        CHECK(idcams(" DEFINE GDG(NAME(%s) LIMIT(3) NOEMPTY SCRATCH)",
                     grp) == 0, "the generation data group is defined");

        fresh(0);
        rename_refused("RNTO into an empty group", dsn, gen[0],
                       "would be a generation");

        for (i = 0; i < 3; i++)
            generation(gen[i]);
        CHECK(present(gen[0]) && present(gen[1]) && present(gen[2]),
              "the group is full");

        fresh(0);
        rename_refused("RNTO into a full group", dsn, gen[3],
                       "would be a generation");
        CHECK(present(gen[0]), "... the oldest generation is still there");

        /* refused by RENAME, after the new name had entered the group */
        generation(gen[0]);
        memset(&lw, 0, sizeof(lw));
        __locate(dsn, &lw);
        catvol_serial(&lw, 0, vol);
        CHECK(uncataloged(gen[3], vol, "DSORG=PS"),
              "an uncataloged data set under the next name");
        fresh(0);
        rename_refused("RNTO into a full group, name taken", dsn, gen[3],
                       "would be a generation");
        CHECK(present(gen[0]), "... the oldest generation is still there");
        CHECK(scratched(gen[3], vol), "the uncataloged data set is deleted");

        generation(gen[0]);
        fresh(0);
        strcpy(blind, grp);
        rename_refused("RNTO, the group cannot be listed", dsn, gen[3],
                       "cannot tell");

        fresh(0);
        rename_refused("RNTO of a generation", gen[1], newdsn,
                       "is a generation");
        fresh(0);
        rename_refused("RNTO of a generation to another number", gen[0], next,
                       "is a generation");

        generation(gen[0]);
        fresh(0);
        rename_to(dsn, grp);
        CHECK(last_code == FTP_550 && renames == 0 && present(dsn) &&
              present(gen[0]) && present(gen[1]) && present(gen[2]),
              "RNTO to the name of the group: 550, nothing changed");

        /* Without a group the catalog takes such a name from ALTER NEWNAME
        ** only, which FTPD does not use: neither SVC 26 nor DEFINE creates
        ** it.  An entry that has one is renamed like any other. */
        fresh(0);
        rename_to(dsn, nogroup);
        CHECK(last_code == FTP_550 &&
              strstr(last_text, "cannot be cataloged") != NULL &&
              present(dsn) && !cataloged(nogroup),
              "RNTO to a generation name without a group: 550");
        CHECK(idcams(" ALTER %s NEWNAME(%s)", dsn, nogroup) == 0 &&
              present(nogroup), "an entry under such a name");
        fresh(0);
        rename_to(nogroup, dsn);
        CHECK(last_code == FTP_250 && present(dsn) && !cataloged(nogroup)
              && strstr(wtos, "FTPD079W") == NULL,
              "RNTO from a generation name without a group: 250");
        if (cataloged(nogroup))
            idcams(" DELETE '%s' NONVSAM NOSCRATCH PURGE", nogroup);

        /* ALTER NEWNAME does not enter the name into the group */
        CHECK(idcams(" ALTER %s NEWNAME(%s)", dsn, next) == 0 &&
              present(next), "an entry with a generation name, not in it");
        fresh(0);
        rename_to(next, dsn);
        CHECK(last_code == FTP_250 && present(dsn),
              "RNTO of that entry: 250");

        for (i = 0; i < 3; i++)
            idcams(" DELETE '%s'", gen[i]);
        CHECK(idcams(" DELETE %s GDG", grp) == 0,
              "the generation data group is deleted");
    }

    /* --- a catalog entry that has not expired ------------------------- */
    CHECK(idcams(" ALTER %s TO(99365)", dsn) == 0 &&
          catalog_svc(CAMLST_UNCAT, dsn, NULL) != 0 && cataloged(dsn),
          "an entry that UNCATALOG does not remove");
    fresh(0);
    rename_to(dsn, newdsn);
    CHECK(last_code == FTP_250 && strstr(last_text, "still cataloged") == NULL
          && strstr(wtos, "FTPD079W") == NULL,
          "RNTO of an unexpired entry: 250, no FTPD079W");
    CHECK(!cataloged(dsn) && present(newdsn),
          "... the old entry is gone");
    if (cataloged(dsn))
        idcams(" DELETE '%s' NONVSAM NOSCRATCH PURGE", dsn);
    fresh(0);
    rename_to(newdsn, dsn);
    CHECK(last_code == FTP_250, "RNTO back after it: 250");

    CHECK(idcams(" DELETE '%s'", lib) == 0, "the scratch PDS is deleted");

    CHECK(idcams(" DELETE '%s'", dsn) == 0, "the scratch data set is deleted");

    return mbt_test_summary("TSTNVL");
}
