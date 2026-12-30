/*
** FTPD MVS Dataset Operations
**
** Catalog-based dataset access using libc370:
** - CWD: navigate dataset prefixes (quoted=absolute, unquoted=relative)
** - LIST/NLST: catalog search for data sets, __listpd() for PDS members
** - SIZE: __locate() + __dscbdv() for DSCB attributes
** - RETR/STOR/DELE/MKD/RMD/RNFR/RNTO/APPE: dataset I/O
*/
#include "ftpd.h"
#include "ftpd#rec.h"
#include "ftpd#ses.h"
#include "ftpd#aut.h"
#include "ftpd#cat.h"
#include "ftpd#dat.h"
#include "ftpd#dsl.h"
#include "ftpd#dsn.h"
#include "ftpd#lck.h"
#include "ftpd#lmp.h"
#include "ftpd#lse.h"
#include "ftpd#lvl.h"
#include "ftpd#mvs.h"
#include "ftpd#ret.h"
#include "ftpd#xlt.h"
#include <mvs/dd.h>
#include <mvs/dscb.h>
#include <mvs/dynalloc.h>
#include <mvs/idcams.h>
#include <mvs/pds.h>
#include <time.h>

/* --------------------------------------------------------------------
** Helper: check RACF dataset access for the current session.
**
** Returns 0 if access is permitted, -1 if denied.
** On denial, sends a 550 reply with the dataset name.
** ----------------------------------------------------------------- */
static int
check_dataset_access(ftpd_session_t *sess, const char *dsn, int attr)
{
    int rc;

    if (!sess->acee)
        return 0;   /* no ACEE available — skip check */

    rc = racf_auth(sess->acee, "DATASET", dsn, attr);

    /* Not protected: no profile covers this data set.  Whether it can be
    ** opened on that answer depends on the data set, which only the DD can
    ** say, so a command that opens asks again there, see alloc_for_open().
    ** DELE, RMD and a data set rename do not open it, and SVC 99 and DADSM
    ** decide for themselves. */
    if (rc == FTPD_RACF_NOTPROT)
        ftpd_log(LOG_DEBUG, "%s: %s is not protected by RAKF - allowed for %s",
                 __func__, dsn, sess->user);

    if (!ftpd_racf_allowed(rc)) {
        ftpd_log(LOG_WARN, "%s: %s access denied to %s for %s",
                 __func__, attr == RACF_ATTR_READ    ? "READ"    :
                           attr == RACF_ATTR_UPDATE  ? "UPDATE"  :
                           attr == RACF_ATTR_CONTROL ? "CONTROL" :
                           "ALTER",
                 dsn, sess->user);
        ftpd_session_reply(sess, FTP_550,
            "Access denied to %s", dsn);
        return -1;
    }
    return 0;
}

/* --------------------------------------------------------------------
** Helper: may the current session create this data set?
**
** Returns 0 if so, -1 if not, after a 550 reply.
**
** Stricter than check_dataset_access() on purpose: creating a data set needs
** ALTER, and DADSM Allocate accepts only return code 0.  On 4 ("no profile
** covers this name") as on 8 the SVC 99 can end in abend S130 (#491), so
** the question has to be answered before the allocation.
** ----------------------------------------------------------------- */
static int
check_create_access(ftpd_session_t *sess, const char *dsn)
{
    int rc;

    if (!sess->acee)
        return 0;   /* no ACEE available — skip check */

    rc = racf_auth(sess->acee, "DATASET", dsn, RACF_ATTR_ALTER);
    if (rc != 0) {
        ftpd_log(LOG_WARN, "%s: ALTER access denied to %s for %s (rc=%d)",
                 __func__, dsn, sess->user, rc);
        ftpd_session_reply(sess, FTP_550,
            "Access denied to %s", dsn);
        return -1;
    }
    return 0;
}

/* --------------------------------------------------------------------
** SVC 99 request block and text unit, shared by the dynamic allocation
** helpers below (types only, no module data).
** ----------------------------------------------------------------- */
typedef struct s99_rb {
    char            len;
    char            verb;
    char            flag1;
    char            flag2;
    short           error;
    short           info;
    void            *txtptr;
    void            *rbx99;
    unsigned        flag3;
} s99_rb_t;

typedef struct s99_tu {
    short           key;
    short           numparms;
    short           parm1_len;
    char            parm1[98];
} s99_tu_t;

/* Fill one text unit.  A key without a value (DALCYL, DALRLSE) passes
** nparms 0; one whose value the system returns (DALRTDDN) passes no data. */
static void
tu_put(s99_tu_t *tu, int key, int nparms, int len, const void *data)
{
    tu->key = (short)key;
    tu->numparms = (short)nparms;
    tu->parm1_len = (short)len;
    if (data && len > 0)
        memcpy(tu->parm1, data, len);
}

/* Text unit carrying an unsigned number in 1..3 big-endian bytes. */
static void
tu_put_num(s99_tu_t *tu, int key, int nbytes, int value)
{
    char b[3];

    b[0] = (char)((value >> 16) & 0xFF);
    b[1] = (char)((value >> 8) & 0xFF);
    b[2] = (char)(value & 0xFF);
    tu_put(tu, key, 1, nbytes, b + (3 - nbytes));
}

/* --------------------------------------------------------------------
** Helper: unallocate a ddname via SVC99.
** ----------------------------------------------------------------- */
static void
free_ddname(const char *ddname)
{
    s99_rb_t rb;
    s99_tu_t tu;
    void *tu_list[2];

    memset(&rb, 0, sizeof(rb));
    memset(&tu, 0, sizeof(tu));

    tu_list[0] = &tu;
    tu.key = 0x0001;             /* DALDDNAM */
    tu.numparms = 1;
    tu.parm1_len = (short)strlen(ddname);
    memcpy(tu.parm1, ddname, tu.parm1_len);

    tu_list[0] = (void *)((unsigned long)tu_list[0] | 0x80000000);
    tu_list[1] = 0;

    rb.len = 20;
    rb.verb = 0x02;              /* S99VRBUN = UNALLOCATE */
    rb.txtptr = tu_list;

    __svc99(&rb);
}

/* --------------------------------------------------------------------
** Helper: allocate an existing data set and keep the DD.  Returns the
** ddname in ddout (8 characters and the terminator).
**
** S99NOMNT: a data set on a volume that is not mounted fails HERE.  Without
** it SVC 99 asks the operator to mount the volume (IEF238D) and waits, and
** an FTP client has no way to see or answer that.  So every command that
** works on an existing data set allocates it through this function and opens
** "DD:<ddname>"; a name handed to fopen() would be allocated by libc370
** without S99NOMNT, and created anew when that fails (#494).
**
** status is S99_SHR or S99_OLD.  opts: S99_RLSE releases the unused space at
** CLOSE.  retpd > 0 puts a retention period on the DD.
**
** SITE RETPD for STOR: a data set that already carries a retention period
** is not opened for output without the operator's say-so (IEC507D), so the
** period cannot be given to the NEW allocation that STOR makes.  OPEN output
** of an unretained data set, with the period on the DD instead, does not
** ask, and CLOSE writes the date from the DD's JFCB into the DSCB.
**
** Returns 0, S99_NOVOL when the volume is not mounted, or -1.
** ----------------------------------------------------------------- */
#define S99_OLD     0x01        /* DALSTATS values                       */
#define S99_SHR     0x08
#define S99_RLSE    1
#define S99_EXTEND  2           /* alloc_for_open(): OPEN EXTEND        */
#define S99_NOVOL   -2          /* alloc_existing(): volume not mounted  */
#define S99_DENIED  -3          /* alloc_for_open(): OPEN would be refused */
#define S99_RETAINED -4         /* alloc_for_open(): OPEN would ask IEC507D */
#define S99_ERR_NOVOL 0x0218    /* S99ERROR: not mounted, mount refused */

static int
alloc_existing(const char *dsn, char status, int opts, int retpd,
               char *ddout)
{
    s99_rb_t rb;
    s99_tu_t tu[5];
    void *tu_list[5];
    int n = 0;
    int err;
    int i;

    ddout[0] = '\0';
    memset(&rb, 0, sizeof(rb));
    memset(tu, 0, sizeof(tu));
    memset(tu_list, 0, sizeof(tu_list));

    tu_put(&tu[n++], 0x0055, 1, 8, NULL);                     /* DALRTDDN */
    tu_put(&tu[n++], 0x0002, 1, (int)strlen(dsn), dsn);       /* DALDSNAM */
    tu_put(&tu[n++], 0x0004, 1, 1, &status);                  /* DALSTATS */
    if (retpd > 0)
        tu_put_num(&tu[n++], 0x0023, 2, retpd);               /* DALRETPD */
    if (opts & S99_RLSE)
        tu_put(&tu[n++], 0x000D, 0, 0, NULL);                 /* DALRLSE  */

    for (i = 0; i < n; i++)
        tu_list[i] = &tu[i];
    tu_list[n - 1] = (void *)((unsigned long)tu_list[n - 1] | 0x80000000);

    rb.len = 20;
    rb.verb = 0x01;             /* S99VRBAL = ALLOCATE */
    rb.flag1 = 0x40 | 0x20;     /* S99NOCNV | S99NOMNT */
    rb.txtptr = tu_list;

    err = __svc99(&rb);
    if (err) {
        ftpd_log(LOG_INFO, "%s: SVC99 alloc failed for %s, rc=%d "
                 "err=%04X info=%04X", __func__, dsn, err,
                 (unsigned short)rb.error, (unsigned short)rb.info);
        return rb.error == S99_ERR_NOVOL ? S99_NOVOL : -1;
    }

    memcpy(ddout, tu[0].parm1, 8);
    ddout[8] = '\0';

    return 0;
}

/* Release the DD that no FILE owns, if there is one.  Also the step of ABEND
** recovery for an ABEND between the allocation and the point where the FILE
** takes the DD over. */
void
ftpd_mvs_free_dd(ftpd_session_t *sess)
{
    char ddname[sizeof(sess->cur_dd)];

    if (!sess->cur_dd[0])
        return;

    /* cleared first: a failing unallocation is not tried twice */
    memcpy(ddname, sess->cur_dd, sizeof(ddname));
    sess->cur_dd[0] = '\0';
    free_ddname(ddname);
}

/* --------------------------------------------------------------------
** Helper: the SWA block at the three-byte address 'at', NULL for zero.
** Such an address points 16 bytes in front of the block.
** ----------------------------------------------------------------- */
static const unsigned char *
swa_block(const void *at)
{
    const unsigned char *a = at;
    unsigned long addr = ((unsigned long)a[0] << 16
                          | (unsigned long)a[1] << 8
                          | (unsigned long)a[2]);

    return addr ? (const unsigned char *)(addr + 16) : NULL;
}

/* --------------------------------------------------------------------
** Helper: the JFCB of DD 'ddname', NULL when there is no such DD.
** ----------------------------------------------------------------- */
static const JFCB *
dd_jfcb(const char *ddname)
{
    DSAB *dsab = get_dsab(0, ddname);
    TIOTDD *dd;

    if (!dsab || !(dd = dsab->dsabtiot))
        return NULL;

    return (const JFCB *)swa_block(dd->TIOEJFCB);
}

/* --------------------------------------------------------------------
** Helper: volume serial 'i' of a JFCB, from 0 and below jfcbnvol.
**
** Five serials are in the JFCB itself, the others in its extension blocks,
** 15 to a block from offset 4.  jfcbexad addresses the first block, each
** block begins with the address of the next one (IEFJFCBX).
**
** Returns 0, or -1 when the chain of blocks ends before volume 'i'.
** ----------------------------------------------------------------- */
#define JFCB_VOLS       5
#define JFCBX_VOLS      15
#define JFCBX_VOL_AT    4

static int
jfcb_volume(const JFCB *jfcb, int i, char vol[7])
{
    const unsigned char *ext;
    const void *serial;

    if (i < JFCB_VOLS) {
        serial = jfcb->jfcbvols + i * 6;
    } else {
        ext = swa_block(jfcb->jfcbexad);
        for (i -= JFCB_VOLS; ext && i >= JFCBX_VOLS; i -= JFCBX_VOLS)
            ext = swa_block(ext);
        if (!ext)
            return -1;
        serial = ext + JFCBX_VOL_AT + i * 6;
    }

    memcpy(vol, serial, 6);
    vol[6] = '\0';

    return 0;
}

/* --------------------------------------------------------------------
** Helper: the data set name and volume on DD 'ddname'.
**
** The JFCB of the DD holds the data set name and the volume that OPEN
** works with -- for a catalog alias the name of the data set behind it.
**
** Returns 0, or -1 when there is no such DD.
** ----------------------------------------------------------------- */
static int
dd_name(const char *ddname, char dsn[45], char vol[7])
{
    const JFCB *jfcb = dd_jfcb(ddname);
    int n;

    if (!jfcb)
        return -1;

    memcpy(dsn, jfcb->jfcbdsnm, 44);
    for (n = 44; n > 0 && dsn[n - 1] == ' '; n--)
        ;
    dsn[n] = '\0';
    memcpy(vol, jfcb->jfcbvols, 6);
    vol[6] = '\0';

    return 0;
}

/* --------------------------------------------------------------------
** Helper: the data set on DD 'ddname' as OPEN will see it.
**
** 'dsn' gets the name on the DD, 'dscb' the format 1 DSCB of that data set
** on the volume of the DD.
**
** Returns 0, or -1 when there is no such DD or its DSCB cannot be read.
** ----------------------------------------------------------------- */
static int
dd_dscb(const char *ddname, char dsn[45], DSCB *dscb)
{
    char vol[7];

    if (dd_name(ddname, dsn, vol) != 0)
        return -1;

    memset(dscb, 0, sizeof(*dscb));

    return __dscbdv(dsn, vol, dscb) == 0 ? 0 : -1;
}

/* --------------------------------------------------------------------
** Helper: would OPEN of the data set on 'ddname' end in abend S913?
**
** OPEN asks RAKF only for a data set whose DSCB carries the RACF indicator,
** and then accepts nothing but return code 0: 4, "no profile covers this
** name", ends in S913 like 8.  Without the indicator it opens the data set
** without asking, so such a data set stays usable with no profile (#495).
** RAKF is asked with the name on the DD, not with the one the client typed:
** OPEN does not know about an alias.
**
** 'attr' is the access the OPEN needs, READ or UPDATE.  Returns 0 as well
** when the DD or its DSCB cannot be read: OPEN then answers for itself.
** ----------------------------------------------------------------- */
static int
open_refused(ftpd_session_t *sess, const char *ddname, int attr)
{
    char dsn[45];
    DSCB dscb;
    int rc;

    if (!sess->acee)
        return 0;   /* no ACEE available -- skip check */

    if (dd_dscb(ddname, dsn, &dscb) != 0)
        return 0;

    if (!(dscb.dscb1.dsind & IND40))
        return 0;

    rc = racf_auth(sess->acee, "DATASET", dsn, attr);
    if (rc == 0)
        return 0;

    ftpd_log(LOG_WARN, "%s: %s access denied to %s for %s (rc=%d, "
             "RACF indicated data set)", __func__,
             attr == RACF_ATTR_READ ? "READ" : "UPDATE",
             dsn, sess->user, rc);

    return 1;
}

/* --------------------------------------------------------------------
** The volume list __locate() leaves in its work area: a halfword count,
** then per volume the device type (4), the volume serial (6) and the data
** set sequence number (2).  CATALOG takes the list in the same form.
** ----------------------------------------------------------------- */
#define CATVOL_ENTRY    12
#define CATVOL_MAX      20      /* what one work area holds */

static int
catvol_count(const LOCWORK *lw)
{
    const unsigned char *w = (const unsigned char *)lw;

    return (w[0] << 8) | w[1];
}

/* Volume serial of entry i.  For an entry cataloged as "******", the
** system residence volume, LOCATE has put the real serial here. */
static void
catvol_serial(const LOCWORK *lw, int i, char vol[7])
{
    const unsigned char *w = (const unsigned char *)lw;

    memcpy(vol, w + 2 + i * CATVOL_ENTRY + 4, 6);
    vol[6] = '\0';
}

/* --------------------------------------------------------------------
** Helper: the expiration date of 'dsn' on volume 'vol'.
**
** Returns 1 and the date when the data set is retained there, 0 when it is
** not, -1 when there is no DSCB to read.
** ----------------------------------------------------------------- */
static int
volume_retained(const char *dsn, const char *vol, ftpd_ret_date_t *until)
{
    DSCB dscb;
    time_t now;
    struct tm tm;

    memset(&dscb, 0, sizeof(dscb));
    if (__dscbdv(dsn, vol, &dscb) != 0)
        return -1;

    now = time(NULL);
    if (localtime_r(&now, &tm) == NULL)
        return 0;

    return ftpd_ret_unexpired((const unsigned char *)dscb.dscb1.expdt,
                              tm.tm_year + 1900, tm.tm_yday + 1, until);
}

/* --------------------------------------------------------------------
** Helper: the expiration date on the volume that OPEN EXTEND works on.
**
** For a data set on several volumes that is the last volume of the DD which
** holds the data set, not the first one.  The volumes are those of the DD's
** JFCB, the list OPEN works with.
** ----------------------------------------------------------------- */
static int
extend_retained(const char *ddname, const char *dsn, ftpd_ret_date_t *until)
{
    const JFCB *jfcb = dd_jfcb(ddname);
    char vol[7];
    int rc;
    int i;

    if (!jfcb)
        return 0;

    i = (unsigned char)jfcb->jfcbnvol;
    while (--i > 0) {           /* the first volume is the caller's */
        if (jfcb_volume(jfcb, i, vol) != 0)
            continue;
        rc = volume_retained(dsn, vol, until);
        if (rc >= 0)
            return rc;
    }

    return 0;
}

/* --------------------------------------------------------------------
** Helper: is the data set on 'ddname' under a retention period?
**
** OPEN for output of a data set whose expiration date has not passed does not
** write: it raises IEC507D and the thread waits for an operator reply that
** nobody sends (#198).  Asking the DSCB first lets the command answer 550
** instead.  The DSCB of the base data set decides, for a PDS member as well:
** a PDS that MKD created under SITE RETPD refuses its first member too.
**
** The volume of the DD is asked; for an OPEN EXTEND ('extend') the volume it
** appends on as well.
**
** Returns 1 and the date when retained.  0 when it is not -- and when the
** DSCB cannot be read: OPEN then finds no expiration date either and
** answers for itself.
** ----------------------------------------------------------------- */
static int
dd_retained(const char *ddname, int extend, ftpd_ret_date_t *until)
{
    char dsn[45];
    char vol[7];

    if (dd_name(ddname, dsn, vol) != 0)
        return 0;

    if (volume_retained(dsn, vol, until) == 1)
        return 1;

    return extend && extend_retained(ddname, dsn, until);
}

/* --------------------------------------------------------------------
** Helper: alloc_existing() for a data set that is going to be opened.
**
** 'until' is not NULL for an OPEN that writes: a data set under a retention
** period is then refused as well.  Both questions are put to the DD, so they
** are about the data set and the volume that OPEN is going to work on; opts
** S99_EXTEND tells that the OPEN appends.
**
** The DD goes into sess->cur_dd.  Returns what alloc_existing() returns,
** S99_DENIED when the OPEN would be refused, or S99_RETAINED, with the date
** in *until, when it would ask the operator; in both cases the DD is
** released.  The caller sends the reply.
** ----------------------------------------------------------------- */
static int
alloc_for_open(ftpd_session_t *sess, const char *dsn, char status, int opts,
               int retpd, int attr, ftpd_ret_date_t *until)
{
    int rc = alloc_existing(dsn, status, opts, retpd, sess->cur_dd);

    if (rc != 0)
        return rc;

    if (open_refused(sess, sess->cur_dd, attr))
        rc = S99_DENIED;
    else if (until && dd_retained(sess->cur_dd, opts & S99_EXTEND, until))
        rc = S99_RETAINED;

    if (rc != 0)
        ftpd_mvs_free_dd(sess);

    return rc;
}

/* --------------------------------------------------------------------
** Helper: hand the DD in sess->cur_dd over to the FILE opened on it.
** Every close of the FILE -- and recovery's -- then releases the DD; the
** one exception is store_close(), for a member that was written.
** Relies on libc370 2.30.5 internals (FILE flags, __fpfree): re-check on a
** libc370 bump.
**
** The open handle is tracked so ABEND recovery can release it (DCB + DD)
** if the transfer ABENDs.
** ----------------------------------------------------------------- */
static void
track_file(ftpd_session_t *sess, FILE *fp)
{
    fp->flags |= _FILE_FLAG_DYNAMIC;
    sess->cur_file = fp;
    sess->cur_dd[0] = '\0';
}

/* --------------------------------------------------------------------
** Helper: close the FILE that mvs_store() writes to.
**
** Releasing the DD of a PDS member that was opened for output makes MVS go
** to the catalog, and in a RACF indicated catalog that access is checked
** against ASXBSENV.  Under the STC identity it ends in RAKF000A and IEC331I
** 056-006 on the console, although the member is stored (#123).  So the DD
** of a member is taken back from the FILE, and released in an identity
** window after CLOSE, under the user that allocated it.
**
** CLOSE itself stays outside the window.  The window is nevertheless opened
** with a DD allocated: the one exception to the rule in ftpd#aut.h.  The DD
** is released before this returns, so before mvs_store() releases the data
** set lock.
**
** While fclose() runs, the DD is named in sess->cur_dd and in the FILE, so
** recovery from an ABEND inside CLOSE (SB14) finds it, see
** ftpd_session_recover().
**
** Returns what fclose() returns, with errno as fclose() left it.  cur_file
** stays set until fclose() has returned (#223).
** ----------------------------------------------------------------- */
static int
store_close(ftpd_session_t *sess, FILE *fp, int is_member)
{
    int rc;
    int err;

    if (is_member) {
        memcpy(sess->cur_dd, fp->ddname, sizeof(sess->cur_dd) - 1);
        sess->cur_dd[sizeof(sess->cur_dd) - 1] = '\0';
        fp->flags &= 0xFFFF - _FILE_FLAG_DYNAMIC;
    }

    rc = fclose(fp);
    err = errno;
    sess->cur_file = NULL;

    if (is_member) {
        ftpd_acee_enter(sess);
        ftpd_mvs_free_dd(sess);
        ftpd_acee_leave(sess);
    }

    errno = err;

    return rc;
}

/* --------------------------------------------------------------------
** Helper: the one reply for a data set whose volume is not mounted.
** ----------------------------------------------------------------- */
static void
novol_reply(ftpd_session_t *sess, const char *dsn)
{
    ftpd_session_reply(sess, FTP_550,
        "%s is on a volume that is not mounted.", dsn);
}

/* --------------------------------------------------------------------
** Helper: the one reply for a data set the user may not open.
** ----------------------------------------------------------------- */
static void
denied_reply(ftpd_session_t *sess, const char *dsn)
{
    ftpd_session_reply(sess, FTP_550, "Access denied to %s", dsn);
}

/* --------------------------------------------------------------------
** Helper: send the reply when 'rc' from alloc_for_open() says that the
** volume is not mounted or that the user may not open the data set.
**
** Returns 1 when the reply was sent, 0 when 'rc' is neither of the two.
** ----------------------------------------------------------------- */
static int
refused_reply(ftpd_session_t *sess, int rc, const char *dsn)
{
    if (rc == S99_NOVOL)
        novol_reply(sess, dsn);
    else if (rc == S99_DENIED)
        denied_reply(sess, dsn);
    else
        return 0;

    return 1;
}

/* --------------------------------------------------------------------
** Helper: the one reply for a data set under a retention period, for the
** command 'verb'.
** ----------------------------------------------------------------- */
static void
retained_reply(ftpd_session_t *sess, const char *verb, const char *dsn,
               const ftpd_ret_date_t *until)
{
    const char *what = strcmp(verb, "APPE") == 0 ? "appending" : "writing";

    /* 99000, 27000: the date as the DSCB has it, there is no calendar day */
    if (!until->permanent && until->month == 0) {
        ftpd_log(LOG_INFO, "%s: %s has the expiration date %02d%03d, refused",
                 verb, dsn, until->year % 100, until->yday);
        ftpd_session_reply(sess, FTP_550,
            "%s has the expiration date %02d%03d and is not opened for %s.",
            dsn, until->year % 100, until->yday, what);
        return;
    }

    ftpd_log(LOG_INFO, "%s: %s retained until %04d.%03d, refused",
             verb, dsn, until->year, until->yday);
    if (until->permanent)
        ftpd_session_reply(sess, FTP_550,
            "%s has a permanent retention period and is not opened for %s.",
            dsn, what);
    else
        ftpd_session_reply(sess, FTP_550,
            "%s is retained until %04d-%02d-%02d (%04d.%03d) and is not "
            "opened for %s before then.", dsn, until->year, until->month,
            until->day, until->year, until->yday, what);
}

/* --------------------------------------------------------------------
** Helper: the reply for a STOR or APPE that does not get its existing data
** set open.  'rc' is what alloc_for_open() returned, 0 when it was fopen()
** that failed.
** ----------------------------------------------------------------- */
static void
open_failed_reply(ftpd_session_t *sess, int rc, const char *verb,
                  const char *dsn, const ftpd_ret_date_t *until)
{
    if (rc == S99_RETAINED)
        retained_reply(sess, verb, dsn, until);
    else if (!refused_reply(sess, rc, dsn))
        ftpd_session_reply(sess, FTP_550,
            "Cannot open dataset %s for %s", dsn,
            strcmp(verb, "APPE") == 0 ? "appending" : "writing");
}

/* --------------------------------------------------------------------
** Helper: rename member 'from' of 'dsn' to 'to'.
**
** __renmemv() allocates and opens the PDS itself.  Whether the user may
** open it, and whether the system would open it for writing without asking
** the operator, is therefore asked on a DD of our own.  That DD is held
** until __renmemv() has returned, and __renmemv() is given its name and
** volume: what was checked is what gets opened.  The volume also keeps a
** mount request away, __renmemv() then allocates with S99NOMNT.
**
** Returns what alloc_for_open() returns; when that is 0, *rc holds the
** result of __renmemv().
** ----------------------------------------------------------------- */
static int
member_rename(ftpd_session_t *sess, const char *dsn, const char *from,
              const char *to, int *rc, ftpd_ret_date_t *until)
{
    char name[45];
    char vol[7];
    int arc;

    ftpd_acee_enter(sess);
    arc = alloc_for_open(sess, dsn, S99_SHR, 0, 0, RACF_ATTR_UPDATE, until);
    if (arc == 0) {
        *rc = -1;
        if (dd_name(sess->cur_dd, name, vol) == 0)
            *rc = __renmemv(name, vol, from, to);
        ftpd_mvs_free_dd(sess);
    }
    ftpd_acee_leave(sess);

    return arc;
}

/* --------------------------------------------------------------------
** What LISTCAT says about one catalog entry: for an alias the name it
** stands for, for a data set the aliases defined for it and whether it is a
** generation; also whether the name is a generation data group, or nothing
** at all.  LISTCAT reads the catalog only, so no volume is asked for.
** ----------------------------------------------------------------- */
#define ALIAS_MAX       32

struct catlist {
    int     seen;                   /* the entry itself was listed      */
    int     is_alias;
    int     is_group;               /* a generation data group          */
    int     missing;                /* IDC3012I, no such entry          */
    int     generation;             /* a generation of a group          */
    char    real[45];               /* alias: the name it stands for    */
    int     aliases;                /* may exceed ALIAS_MAX             */
    char    alias[ALIAS_MAX][45];
};

/* One SYSPRINT line.  It runs in IDCAMS's output exit: only copy.
** text[0] is the carriage control; an entry starts in the next column as
** "NONVSAM ------- name", "ALIAS --------- name" or
** "GDG BASE ------ name", and what belongs to it follows indented as
** "NONVSAM--name", "ALIAS----name" or "GDG------name". */
static void
catlist_line(void *arg, int msgno, const char *text, int len)
{
    struct catlist *cl = arg;
    char *name;
    int i = 1;
    int n;

    if (msgno == 3012)
        cl->missing = 1;
    if (msgno || len < 17)
        return;

    /* not 'seen': a group is no entry to rename or to resolve */
    if (memcmp(text + 1, "GDG BASE ------ ", 16) == 0) {
        cl->is_group = 1;
        return;
    }
    if (memcmp(text + 1, "NONVSAM ------- ", 16) == 0 ||
        memcmp(text + 1, "CLUSTER ------- ", 16) == 0 ||
        memcmp(text + 1, "USERCATALOG --- ", 16) == 0) {
        cl->seen = 1;
        return;
    }
    if (memcmp(text + 1, "ALIAS --------- ", 16) == 0) {
        cl->seen = 1;
        cl->is_alias = 1;
        return;
    }

    while (i < len && text[i] == ' ')
        i++;
    if (i + 9 >= len)
        return;

    if (!cl->is_alias && memcmp(text + i, "GDG------", 9) == 0) {
        cl->generation = 1;
        return;
    }

    if (cl->is_alias && memcmp(text + i, "NONVSAM--", 9) == 0) {
        name = cl->real;
    } else if (!cl->is_alias && memcmp(text + i, "ALIAS----", 9) == 0) {
        if (cl->aliases >= ALIAS_MAX) {
            cl->aliases++;
            return;
        }
        name = cl->alias[cl->aliases++];
    } else {
        return;
    }

    /* The whole rest of the line, less the padding: a name cut off at a
    ** blank could pass catalog_name_ok() as another name.  Too long is no
    ** name either. */
    i += 9;
    for (n = len - i; n > 0; n--)
        if (text[i + n - 1] != ' ' && text[i + n - 1] != '\0')
            break;
    if (n > 44)
        n = 0;
    memcpy(name, text + i, n);
    name[n] = '\0';
}

/* --------------------------------------------------------------------
** A name out of the catalog goes into an IDCAMS command only when it is a
** data set name, as a name from the client has to be.
** ----------------------------------------------------------------- */
static int
catalog_name_ok(const char *name)
{
    return strchr(name, '(') == NULL && ftpd_dsn_valid(name, 0);
}

/* The caller frees the result.  NULL when the entry cannot be listed. */
static struct catlist *
catlist_read(const char *dsn)
{
    struct catlist *cl = calloc(1, sizeof(*cl));
    int rc;

    if (!cl)
        return NULL;

    rc = idcams_sysprint(catlist_line, cl, " LISTCAT ENTRIES(%s) ALL", dsn);
    if (!cl->seen) {
        ftpd_log(LOG_ERROR, "%s: LISTCAT %s rc=%d", __func__, dsn, rc);
        free(cl);
        return NULL;
    }

    return cl;
}

/* --------------------------------------------------------------------
** Helper: has 'dsn' the form of a generation, <group>.GnnnnVnn?
** ----------------------------------------------------------------- */
#define GEN_SUFFIX      9       /* ".GnnnnVnn" */

static int
generation_name(const char *dsn)
{
    size_t len = strlen(dsn);
    const char *q;
    int i;

    if (len <= GEN_SUFFIX)
        return 0;
    q = dsn + len - GEN_SUFFIX;
    if (q[0] != '.' || q[1] != 'G' || q[6] != 'V')
        return 0;
    for (i = 2; i < GEN_SUFFIX; i++)
        if (i != 6 && !isdigit((unsigned char)q[i]))
            return 0;

    return 1;
}

/* --------------------------------------------------------------------
** Helper: would cataloging 'dsn', a name of the generation form, make it a
** generation?  GROUP_NONE only when LISTCAT shows that the name without its
** last qualifier is something else, or nothing.
** ----------------------------------------------------------------- */
enum group_rc { GROUP_NONE = 0, GROUP_EXISTS, GROUP_UNKNOWN };

static enum group_rc
group_of(const char *dsn)
{
    struct catlist *cl = calloc(1, sizeof(*cl));
    enum group_rc result = GROUP_UNKNOWN;
    char group[45];
    int rc;

    if (!cl)
        return result;

    snprintf(group, sizeof(group), "%.*s",
             (int)(strlen(dsn) - GEN_SUFFIX), dsn);
    rc = idcams_sysprint(catlist_line, cl, " LISTCAT ENTRIES(%s)", group);
    if (cl->is_group)
        result = GROUP_EXISTS;
    else if (cl->seen || cl->missing)
        result = GROUP_NONE;
    else
        ftpd_log(LOG_ERROR, "%s: LISTCAT %s rc=%d", __func__, group, rc);
    free(cl);

    return result;
}

/* --------------------------------------------------------------------
** Helper: the name a member operation has to use.
**
** Neither DELETE ... FILE() nor a member rename that names the volume
** resolves a catalog alias, so for one 'out' gets the name the alias stands
** for; any other name is copied as it is.  Only the catalog can tell: an
** uncataloged data set on the same volume may have the name of an alias, so
** a VTOC entry under 'dsn' says nothing.
** ----------------------------------------------------------------- */
static void
member_base(const char *dsn, char out[45])
{
    struct catlist *cl;
    LOCWORK lw;

    snprintf(out, 45, "%s", dsn);

    memset(&lw, 0, sizeof(lw));
    if (__locate(dsn, &lw) != 0)
        return;

    cl = catlist_read(dsn);
    if (cl && cl->is_alias && catalog_name_ok(cl->real))
        snprintf(out, 45, "%s", cl->real);
    free(cl);
}

/* --------------------------------------------------------------------
** Helper: the name the data set lock of 'dsn' goes by, which for a catalog
** alias is the name behind it: an upload through the alias and one under the
** real name have to meet (ftpd#lck.h).
**
** A name that is not cataloged is its own.  For a cataloged one the DD tells:
** SVC 99 has resolved an alias in its JFCB.  Where there is no DD -- another
** job holds the data set -- the catalog is asked.  When neither can say, the
** name as typed is not used: it might lock nothing.
**
** Allocates inside an identity window of its own, so it is called before the
** lock is taken, never with it being waited for.
**
** Returns 0 with the name in 'out', or -1 with the reply sent.
** ----------------------------------------------------------------- */
static int
lock_name(ftpd_session_t *sess, const char *dsn, char out[45])
{
    struct catlist *cl;
    LOCWORK lw;
    char vol[7];
    int rc;

    snprintf(out, 45, "%s", dsn);

    memset(&lw, 0, sizeof(lw));
    if (__locate(dsn, &lw) != 0)
        return 0;

    ftpd_acee_enter(sess);
    rc = alloc_existing(dsn, S99_SHR, 0, 0, sess->cur_dd);
    if (rc == 0) {
        rc = dd_name(sess->cur_dd, out, vol);
        ftpd_mvs_free_dd(sess);
    }
    if (rc != 0 && rc != S99_NOVOL) {
        cl = catlist_read(dsn);
        if (cl && !cl->is_alias) {
            snprintf(out, 45, "%s", dsn);
            rc = 0;
        } else if (cl && catalog_name_ok(cl->real)) {
            snprintf(out, 45, "%s", cl->real);
            rc = 0;
        }
        free(cl);
    }
    ftpd_acee_leave(sess);

    if (rc == 0)
        return 0;
    if (rc == S99_NOVOL) {
        novol_reply(sess, dsn);
    } else {
        ftpd_log(LOG_ERROR, "%s: the data set behind %s cannot be named",
                 __func__, dsn);
        ftpd_session_reply(sess, FTP_451,
            "Cannot tell which data set %s is, nothing was changed.", dsn);
    }

    return -1;
}

/* --------------------------------------------------------------------
** Helper: take the lock of the data set behind 'dsn' for a command that
** changes it.  The caller releases it with ftpd_lck_release(); recovery does
** after an ABEND.  Not to be called inside an identity window or with a DD
** allocated.
**
** Returns 0 when the lock is held, -1 with the reply sent and nothing
** changed.
** ----------------------------------------------------------------- */
static int
lock_dataset(ftpd_session_t *sess, const char *dsn)
{
    char real[45];

    if (lock_name(sess, dsn, real) != 0)
        return -1;

    switch (ftpd_lck_acquire(sess, real)) {
    case FTPD_LCK_HELD:
        return 0;
    case FTPD_LCK_BUSY:
        ftpd_log(LOG_INFO, "%s: %s stayed in use for %d s, refused",
                 __func__, real, FTPD_LCK_SECONDS);
        ftpd_session_reply(sess, FTP_450,
            "%s is being changed by another request, try again later; "
            "nothing was changed.", dsn);
        break;
    case FTPD_LCK_STOPPING:
        ftpd_session_reply(sess, FTP_450,
            "FTPD is stopping, nothing was changed in %s.", dsn);
        break;
    default:
        ftpd_session_reply(sess, FTP_451,
            "Cannot lock %s, nothing was changed.", dsn);
        break;
    }

    return -1;
}

/* --------------------------------------------------------------------
** Helper: IDCAMS DELETE of a data set, or of one member of it (member ""
** for the data set), on a DD of our own.
**
** DELETE by name alone allocates the data set itself and without
** S99NOMNT: a volume that is not mounted is then requested from the
** operator.  With FILE() IDCAMS works on the DD it is given, which is
** allocated here with S99NOMNT -- so there is no DELETE without FILE() in
** this module, however the allocation turned out.  DISP=OLD for a member
** too: IDCAMS by name asks for the data set exclusively, and a DELE stays
** refused while another job uses it.
**
** A member of a PDS under a retention period is not deleted: that needs an
** OPEN for output, see alloc_for_open().  Deleting a whole data set opens
** nothing and is not asked about.
**
** A member named through a catalog alias is deleted under the real name,
** see member_base().  DELETE of an alias as a whole keeps the alias name:
** it removes the alias and leaves the data set.
**
** Returns 0 when IDCAMS ran, with its condition code in *cc; otherwise
** what alloc_existing() or alloc_for_open() returned, and nothing was
** deleted.
** ----------------------------------------------------------------- */
static int
delete_on_dd(ftpd_session_t *sess, const char *dsn, const char *member,
             int *cc, ftpd_ret_date_t *until)
{
    char cmd[128];
    char base[45];
    int rc;

    ftpd_acee_enter(sess);
    if (member[0]) {
        /* IDCAMS opens the PDS to delete a member, not to delete the whole
        ** data set */
        member_base(dsn, base);
        dsn = base;
        rc = alloc_for_open(sess, dsn, S99_OLD, 0, 0, RACF_ATTR_UPDATE,
                            until);
    } else {
        rc = alloc_existing(dsn, S99_OLD, 0, 0, sess->cur_dd);
    }
    if (rc == 0) {
        if (member[0])
            snprintf(cmd, sizeof(cmd), " DELETE '%s(%s)' FILE(%s)",
                     dsn, member, sess->cur_dd);
        else
            snprintf(cmd, sizeof(cmd), " DELETE '%s' FILE(%s)",
                     dsn, sess->cur_dd);
        *cc = idcams("%s", cmd);
        ftpd_mvs_free_dd(sess);
    }
    ftpd_acee_leave(sess);

    if (rc == 0 && *cc != 0)
        ftpd_log(LOG_ERROR, "%s: idcams(\"%s\") rc=%d", __func__, cmd, *cc);

    return rc;
}

/* --------------------------------------------------------------------
** Helper: CATALOG or UNCATALOG a data set (SVC 26).  Neither needs the
** data set's volume, so neither can ask for it.  vollist is the list to
** catalog 'dsn' with, NULL for UNCATALOG.  Returns the return code.
** ----------------------------------------------------------------- */
#define CAMLST_CAT      0x64000000U     /* CAMLST CAT,dsn,,vollist */
#define CAMLST_UNCAT    0x0C000000U     /* CAMLST UNCAT,dsn        */

static int
catalog_svc(unsigned flags, const char *dsn, const void *vollist)
{
    char name[44];
    struct {
        unsigned    flags;
        const char  *dsn;
        const void  *unused;
        const void  *vollist;
    } parms;
    int rc;

    rc = strlen(dsn);
    if (rc > (int)sizeof(name))
        rc = sizeof(name);
    memset(name, ' ', sizeof(name));
    memcpy(name, dsn, rc);

    parms.flags   = flags;
    parms.dsn     = name;
    parms.unused  = NULL;
    parms.vollist = vollist;

    __asm__ __volatile__(
        "LR\t1,%1\n\t"
        "SVC\t26\n\t"
        "LR\t%0,15"
        : "=r" (rc)
        : "r" (&parms)
        : "0", "1", "14", "15", "memory");

    return rc;
}

/* --------------------------------------------------------------------
** Helper: rename a cataloged data set.
**
** Not IDCAMS ALTER: it allocates the data set itself and without
** S99NOMNT, and FILE() does not change that, so a volume that is not
** mounted would be requested from the operator.  Every step here either
** works on the catalog alone or on a volume it names, and a volume that is
** not mounted makes it fail (__dscbdv() and __renamev() ask for none).
**
** The order is chosen so that the data set is found through the catalog
** whichever step fails: catalog the new name, rename on the volumes, and
** only then uncatalog the old name.
**
** UNCATALOG takes the aliases of an entry with it.  They are read before
** anything changes and defined again for the new name.  It does not remove
** an entry that has not expired; IDCAMS DELETE NOSCRATCH PURGE does, on the
** catalog alone.
**
** CATALOG enters a name of the generation form into its generation data
** group, and a full group then drops its oldest generation, under SCRATCH
** from the volume too.  Such a name is refused when the group exists, and a
** generation is not renamed out of its group.
**
** A VSAM cluster has no VTOC entry under its name: OBTAIN makes one up for
** it, marked VSAM, and RENAME finds nothing.  ALTER is not used here, so a
** cluster is refused.
**
** Called inside the session's identity window; sends no reply.
** ----------------------------------------------------------------- */
enum ren_rc {
    REN_OK = 0,
    REN_OLD_LEFT,       /* renamed; the old name is still cataloged      */
    REN_NOVOL,          /* volume not mounted                            */
    REN_NOALLOC,        /* the data set cannot be allocated              */
    REN_NOENT,          /* not cataloged                                 */
    REN_NOTHERE,        /* not in the VTOC of its volume                 */
    REN_VSAM,           /* a VSAM data set                               */
    REN_TOOMANY,        /* more volumes than one work area holds         */
    REN_NOCAT,          /* the new name cannot be cataloged              */
    REN_FAILED,         /* RENAME failed, nothing changed                */
    REN_EXISTS,         /* the new name is taken on a volume             */
    REN_PARTIAL,        /* some volumes renamed and not renamed back     */
    REN_ALIAS_LOST,     /* renamed; an alias could not be defined again  */
    REN_NOLIST,         /* the catalog entry cannot be listed            */
    REN_ISALIAS,        /* the name to rename is a catalog alias         */
    REN_ALIASES,        /* more aliases than ALIAS_MAX                   */
    REN_GENERATION,     /* the name to rename is a generation            */
    REN_INGROUP,        /* the new name would be a generation            */
    REN_NOGROUP         /* ... or that cannot be told                    */
};

static enum ren_rc
rename_dataset(ftpd_session_t *sess, const char *src, const char *dsn,
               char vol[7])
{
    struct catlist *cl = NULL;
    const JFCB *jfcb;
    LOCWORK lw;
    DSCB dscb;
    enum ren_rc result = REN_OK;
    int n;
    int i;
    int rc;

    /* exclusively, as IDCAMS ALTER would take it */
    rc = alloc_existing(src, S99_OLD, 0, 0, sess->cur_dd);
    if (rc != 0)
        return rc == S99_NOVOL ? REN_NOVOL : REN_NOALLOC;

    /* The count of __locate() stops at CATVOL_MAX, for a longer list as
    ** well (#509): only the JFCB of the DD tells that there are more. */
    jfcb = dd_jfcb(sess->cur_dd);
    if (!jfcb) {
        ftpd_log(LOG_ERROR, "%s: no JFCB for %s", __func__, src);
        result = REN_NOALLOC;
        goto done;
    }
    if ((unsigned char)jfcb->jfcbnvol > CATVOL_MAX) {
        result = REN_TOOMANY;
        goto done;
    }

    memset(&lw, 0, sizeof(lw));
    if (__locate(src, &lw) != 0) {
        result = REN_NOENT;
        goto done;
    }

    n = catvol_count(&lw);
    if (n < 1 || n > CATVOL_MAX) {
        result = REN_TOOMANY;
        goto done;
    }

    /* every volume mounted and holding the data set, before any change */
    for (i = 0; i < n; i++) {
        catvol_serial(&lw, i, vol);
        rc = __dscbdv(src, vol, &dscb);
        if (rc != 0) {
            result = rc == 4 ? REN_NOVOL : REN_NOTHERE;
            goto done;
        }
        if (dscb.dscb1.dsorg2 & ORGAM) {
            result = REN_VSAM;
            goto done;
        }
    }

    cl = catlist_read(src);
    if (!cl) {
        result = REN_NOLIST;
        goto done;
    }
    /* RENAME would act on an uncataloged data set of the alias's name */
    if (cl->is_alias) {
        result = REN_ISALIAS;
        goto done;
    }
    if (cl->aliases > ALIAS_MAX) {
        result = REN_ALIASES;
        goto done;
    }
    if (cl->generation) {
        result = REN_GENERATION;
        goto done;
    }
    if (generation_name(dsn)) {
        enum group_rc group = group_of(dsn);

        if (group != GROUP_NONE) {
            result = group == GROUP_EXISTS ? REN_INGROUP : REN_NOGROUP;
            goto done;
        }
    }

    rc = catalog_svc(CAMLST_CAT, dsn, &lw);
    if (rc != 0) {
        ftpd_log(LOG_ERROR, "%s: CATALOG %s rc=%d", __func__, dsn, rc);
        result = REN_NOCAT;
        goto done;
    }

    for (i = 0; i < n; i++) {
        catvol_serial(&lw, i, vol);
        rc = __renamev(src, vol, dsn);
        if (rc == 0)
            continue;

        ftpd_log(LOG_ERROR, "%s: RENAME %s to %s on %s rc=%d errno=%d",
                 __func__, src, dsn, vol, rc, errno);
        result = REN_FAILED;
        if (rc == 8 && errno == EEXIST)
            result = REN_EXISTS;
        else if (rc == 8 && errno == ENOENT)
            result = REN_NOTHERE;

        /* put back what was renamed already */
        while (i-- > 0) {
            char back[7];

            catvol_serial(&lw, i, back);
            if (__renamev(dsn, back, src) != 0)
                result = REN_PARTIAL;
        }

        /* with volumes under both names, both stay cataloged */
        if (result == REN_PARTIAL) {
            ftpd_log_wto("FTPD078W %s PARTLY RENAMED TO %s, CHECK THE VOLUMES",
                         src, dsn);
            goto done;
        }
        rc = catalog_svc(CAMLST_UNCAT, dsn, NULL);
        if (rc != 0)
            ftpd_log_wto("FTPD083W RENAME FAILED, CATALOG ENTRY %s LEFT, RC=%d",
                         dsn, rc);
        goto done;
    }

    rc = catalog_svc(CAMLST_UNCAT, src, NULL);
    if (rc != 0 &&
        idcams(" DELETE '%s' NONVSAM NOSCRATCH PURGE", src) != 0) {
        ftpd_log_wto("FTPD079W %s RENAMED, OLD CATALOG ENTRY LEFT, RC=%d",
                     src, rc);
        result = REN_OLD_LEFT;
        goto done;
    }

    for (i = 0; i < cl->aliases; i++) {
        rc = -1;        /* reported when no command was run */
        if (catalog_name_ok(cl->alias[i]))
            rc = idcams(" DEFINE ALIAS (NAME(%s) RELATE(%s))",
                        cl->alias[i], dsn);
        if (rc != 0) {
            ftpd_log_wto("FTPD084W RENAME DROPPED ALIAS %s, RC=%d",
                         cl->alias[i], rc);
            ftpd_log_wto("FTPD084W DEFINE IT AGAIN FOR %s", dsn);
            result = REN_ALIAS_LOST;
        }
    }

done:
    free(cl);
    ftpd_mvs_free_dd(sess);
    return result;
}

/* --------------------------------------------------------------------
** Helper: sanitize a client-supplied PDS member name into a valid MVS
** member name:
**   - strip any extension (everything from the first '.')
**   - uppercase
**   - truncate to 8 characters (FTPD_MAX_MBR_LEN)
** Writes at most FTPD_MAX_MBR_LEN + 1 bytes to out.
** Returns 0 on success, -1 if no usable name remains (e.g. ".foo").
** ----------------------------------------------------------------- */
static int
sanitize_member(const char *in, char *out, int outsz)
{
    int m = 0;
    int i;

    if (outsz < 1)
        return -1;

    for (i = 0; in[i] && in[i] != '.' &&
                m < FTPD_MAX_MBR_LEN && m < outsz - 1; i++)
        out[m++] = (char)toupper((unsigned char)in[i]);
    out[m] = '\0';

    return (m > 0) ? 0 : -1;
}

/* --------------------------------------------------------------------
** Helper: build a fully-qualified dataset name from CWD + argument.
**
** Quoting rules (z/OS FTP compatible):
**   'DSN.NAME'  → absolute (strip quotes)
**   DSN.NAME    → relative: prepend mvs_cwd prefix
**
** Result is uppercased and null-terminated in buf (max 44 chars).
**
** Returns 0 on success, or, with the reply left to dsn_error():
**   -1  the name is too long
**   -2  the name holds a wildcard and the caller resolves one name
**   -3  the name holds a character a data set name may not hold
**   -4  a '**' of a pattern is not a qualifier of its own (#344)
** ----------------------------------------------------------------- */
static int
resolve_dsn(ftpd_session_t *sess, const char *arg, char *buf, int bufsz,
            int allow_wildcards)
{
    const char *src;
    int len;
    int i;

    if (!arg || !arg[0]) {
        /* No argument — use CWD as-is */
        strncpy(buf, sess->mvs_cwd, bufsz - 1);
        buf[bufsz - 1] = '\0';
        return 0;
    }

    /* Reject wildcards unless explicitly allowed (LIST/NLST).  Asked of the
    ** raw argument rather than of the resolved name, because the PDS member
    ** branch below returns before the name is validated -- and a member is
    ** not a pattern either. */
    if (!allow_wildcards && strpbrk(arg, FTPD_DSN_WILDCARDS) != NULL) {
        return -2;
    }

    if (arg[0] == '\'') {
        /* Absolute: strip surrounding quotes */
        src = arg + 1;
        len = strlen(src);
        if (len > 0 && src[len - 1] == '\'')
            len--;
        if (len >= bufsz || len > FTPD_MAX_DSN_LEN)
            return -1;
        memcpy(buf, src, len);
        buf[len] = '\0';
    } else if (sess->in_pds && arg[0] != '\'' && !strchr(arg, '(')) {
        /* Inside a PDS: an unquoted argument is a MEMBER reference.
        ** A dot here is a filename extension, not a qualifier separator.
        ** Strip any leading path, then sanitize the filename into a
        ** valid member (extension stripped, uppercased, max 8 chars).
        ** Arguments that already contain '(' are an explicit member
        ** form and fall through to the branch below, where split_member()
        ** applies the same sanitization. */
        char member[FTPD_MAX_MBR_LEN + 1];
        const char *base = arg;
        const char *slash;

        slash = strrchr(base, '/');
        if (slash) base = slash + 1;

        if (sanitize_member(base, member, sizeof(member)) != 0)
            return -1;   /* no usable member name, e.g. ".foo" */

        len = snprintf(buf, bufsz, "%s(%s)", sess->pds_name, member);
        if (len >= bufsz)
            return -1;

        /* sanitize_member() uppercases and cuts the name down, it does not
        ** look at the characters.  Ask like every other branch does. */
        if (!ftpd_dsn_valid(buf, allow_wildcards))
            return -3;

        return 0;        /* member already clean; skip uppercase/dot-strip */
    } else {
        /* Relative: prepend CWD prefix */
        len = snprintf(buf, bufsz, "%s%s", sess->mvs_cwd, arg);
        if (len >= bufsz || len > FTPD_MAX_DSN_LEN)
            return -1;
    }

    /* Uppercase */
    for (i = 0; buf[i]; i++)
        buf[i] = (char)toupper((unsigned char)buf[i]);

    /* Strip trailing dot if present */
    len = strlen(buf);
    if (len > 0 && buf[len - 1] == '.')
        buf[len - 1] = '\0';

    /* Ask last, with the name in the form the rest of FTPD will use it:
    ** a client that sends its local path as the remote name (`put
    ** build/x.xmit`) used to get that '/' carried through LOCATE and into
    ** SVC 99, which reported an allocation failure for a name that was
    ** never allocatable (#95). */
    if (!ftpd_dsn_valid(buf, allow_wildcards))
        return -3;

    /* Only a pattern can hold a '*': the other commands were sent back with
    ** -2 above. */
    if (allow_wildcards && !ftpd_dsn_stars_ok(buf))
        return -4;

    return 0;
}

/* --------------------------------------------------------------------
** CWD — change working directory (MVS dataset prefix)
** ----------------------------------------------------------------- */
/* --------------------------------------------------------------------
** Helper: is c one of the characters that make a name a pattern?
** Guards against '\0', which strchr() would report as a member of any set.
** ----------------------------------------------------------------- */
static int
is_wildcard(char c)
{
    return c != '\0' && strchr(FTPD_DSN_WILDCARDS, c) != NULL;
}

/* --------------------------------------------------------------------
** Helper: generate z/OS-compatible wildcard error message.
** Identifies the problematic qualifier and says "begins with"
** or "contains" depending on position.
** ----------------------------------------------------------------- */
static void
wildcard_error(ftpd_session_t *sess, const char *arg)
{
    /* Find the qualifier containing the wildcard */
    const char *p = arg;
    const char *qstart = arg;
    char qual[46];
    const char *wc;
    int qlen;

    /* Skip leading quote */
    if (*p == '\'') {
        p++;
        qstart = p;
    }

    /* Find the qualifier with the wildcard */
    while (*p) {
        if (*p == '.' || *p == '\'') {
            /* Check if this qualifier had a wildcard */
            wc = qstart;
            while (wc < p) {
                if (is_wildcard(*wc))
                    goto found;
                wc++;
            }
            qstart = p + 1;
        }
        p++;
    }
    /* Check last qualifier */
    wc = qstart;
    while (*wc) {
        if (is_wildcard(*wc))
            goto found;
        wc++;
    }
    /* Fallback */
    ftpd_session_reply(sess, FTP_501, "Invalid dataset name");
    return;

found:
    /* Extract the qualifier */
    p = qstart;
    qlen = 0;
    while (p[qlen] && p[qlen] != '.' && p[qlen] != '\'' && qlen < 44)
        qlen++;
    memcpy(qual, p, qlen);
    qual[qlen] = '\0';

    if (qstart == arg || (arg[0] == '\'' && qstart == arg + 1) ||
        *(qstart - 1) == '.') {
        /* First char of qualifier is the wildcard? */
        if (is_wildcard(*qstart)) {
            ftpd_session_reply(sess, FTP_501,
                "A qualifier in \"%s\" begins with an invalid character",
                qual);
        } else {
            ftpd_session_reply(sess, FTP_501,
                "A qualifier in \"%s\" contains an invalid character",
                qual);
        }
    } else {
        ftpd_session_reply(sess, FTP_501,
            "A qualifier in \"%s\" contains an invalid character", qual);
    }
}

/* --------------------------------------------------------------------
** Helper: reply to a resolve_dsn() failure.
**
** Every command resolves a name the same way and used to answer the same
** single "Invalid dataset name" for every way it can go wrong.  Saying
** which one it was is worth more than the sentence: a wildcard names the
** qualifier that carries it, and an unusable character comes back with the
** name FTPD actually built, which is the surprising part when the client
** sent a path and got a data set name (#95).
**
** arg -- the argument as the client sent it, for the wildcard message.
** dsn -- the resolved name; read only for -3, where resolve_dsn() has
**        filled it in completely.
** ----------------------------------------------------------------- */
static void
dsn_error(ftpd_session_t *sess, const char *arg, const char *dsn, int rc)
{
    if (rc == -2) {
        wildcard_error(sess, arg);
        return;
    }

    if (rc == -4) {
        ftpd_session_reply(sess, FTP_501,
            "** must be preceded and followed by a period or blank");
        return;
    }

    if (rc == -3) {
        ftpd_session_reply(sess, FTP_501,
            "Invalid data set name \"'%s'\".  Use MVS Dsname conventions.",
            dsn);
        return;
    }

    ftpd_session_reply(sess, FTP_501, "Invalid dataset name");
}

/* --------------------------------------------------------------------
** Helper: resolve a name for a command that acts on a data set as a whole
** (CWD, MKD, RMD).  A member is refused with the reply already sent:
** CWD sets a prefix and DSN(MEMBER) kept as one would be read back by LIST
** as a data set name; RMD would delete the member; and neither RACF nor
** LOCATE can be asked about DSN(MEMBER), so the check has to come before
** both (#339).
**
** Returns 0 with the name in buf, -1 after a 501 reply.
** ----------------------------------------------------------------- */
static int
resolve_whole_dsn(ftpd_session_t *sess, const char *arg, char *buf, int bufsz)
{
    int rc = resolve_dsn(sess, arg, buf, bufsz, 0);

    if (rc == 0 && ftpd_dsn_has_member(buf))
        rc = -3;
    if (rc != 0) {
        dsn_error(sess, arg, buf, rc);
        return -1;
    }

    return 0;
}

/* --------------------------------------------------------------------
** CDUP — remove last qualifier from CWD
** SYS1.MACLIB. → SYS1.
** SYS1. → (empty, reset to HLQ)
** ----------------------------------------------------------------- */
int
ftpd_mvs_cdup(ftpd_session_t *sess)
{
    char *dot;
    int len;

    /* Leave PDS context */
    sess->in_pds = 0;
    sess->pds_name[0] = '\0';

    /* Strip trailing dot first */
    len = strlen(sess->mvs_cwd);
    if (len > 0 && sess->mvs_cwd[len - 1] == '.')
        sess->mvs_cwd[--len] = '\0';

    /* Find the last dot — everything after it is the last qualifier */
    dot = strrchr(sess->mvs_cwd, '.');
    if (dot) {
        dot[1] = '\0';  /* Keep the dot: SYS1.MACLIB → SYS1. */
    } else {
        /* At top level — reset to HLQ */
        strcpy(sess->mvs_cwd, sess->hlq);
    }

    ftpd_session_reply(sess, FTP_250,
        "\"%s\" is the working directory name prefix.",
        sess->mvs_cwd);

    return 0;
}

/* --------------------------------------------------------------------
** CWD — change working directory (MVS dataset prefix)
**
** z/OS behavior:
** - CWD sets prefix only, no existence check (always 250)
** - Exception: if resolved name is a PDS, response says so
** - CWD .. is treated as CDUP, CWD . changes nothing
** ----------------------------------------------------------------- */
int
ftpd_mvs_cwd(ftpd_session_t *sess, const char *arg)
{
    char dsn[FTPD_MAX_DSN_LEN + 2];
    int is_pds;
    int has_trailing_dot;

    /* CWD .. / CWD handled as CDUP */
    if (arg && strcmp(arg, "..") == 0)
        return ftpd_mvs_cdup(sess);

    /* CWD . means stay here, and has to be answered before the prefix is
    ** built: "HLQ." + "." is "HLQ..", one trailing dot comes off again, and
    ** the empty qualifier that remains would answer 501 for what every
    ** client sends as a no-op (#95).
    **
    ** It also has to be a real no-op.  Resolving it used to clear the PDS
    ** context while keeping the PDS as the prefix, which left a session
    ** where `put x` addressed the data set HLQ.PDS.X. */
    if (arg && strcmp(arg, ".") == 0) {
        if (sess->in_pds)
            ftpd_session_reply(sess, FTP_250,
                "The working directory \"%s\" is a partitioned data set",
                sess->pds_name);
        else
            ftpd_session_reply(sess, FTP_250,
                "\"%s\" is the working directory name prefix.",
                sess->mvs_cwd);
        return 0;
    }

    /* Detect trailing dot BEFORE resolve_dsn strips it.
    ** z/OS behavior (verified on z/OS 3.1):
    **   CWD 'SYS1.MACLIB'  → PDS detection via OBTAIN (no trailing dot)
    **   CWD 'SYS1.MACLIB.' → prefix-only, no I/O (trailing dot) */
    has_trailing_dot = 0;
    if (arg && arg[0]) {
        int alen = strlen(arg);
        /* Check the char before closing quote (quoted) or last char (unquoted) */
        if (arg[0] == '\'' && alen >= 3 && arg[alen - 1] == '\'') {
            has_trailing_dot = (arg[alen - 2] == '.');
        } else {
            has_trailing_dot = (arg[alen - 1] == '.');
        }
    }

    if (resolve_whole_dsn(sess, arg, dsn, sizeof(dsn)) != 0)
        return 0;

    /* PDS detection only if argument had NO trailing dot.
    ** Trailing dot = prefix-only mode (no I/O, no OBTAIN). */
    if (!has_trailing_dot) {
        is_pds = ftpd_mvs_is_pds(dsn);
    } else {
        is_pds = 0;
    }

    /* Track PDS context for RETR/STOR/DELE member access */
    if (is_pds == 1) {
        sess->in_pds = 1;
        strncpy(sess->pds_name, dsn, sizeof(sess->pds_name) - 1);
        sess->pds_name[sizeof(sess->pds_name) - 1] = '\0';
    } else {
        sess->in_pds = 0;
        sess->pds_name[0] = '\0';
    }

    /* Set CWD — always add trailing dot for prefix matching */
    {
        int len = strlen(dsn);
        if (len > 0 && dsn[len - 1] != '.') {
            if (len < FTPD_MAX_DSN_LEN) {
                dsn[len] = '.';
                dsn[len + 1] = '\0';
            }
        }
    }

    strcpy(sess->mvs_cwd, dsn);

    if (is_pds == 1) {
        ftpd_session_reply(sess, FTP_250,
            "The working directory \"%s\" is a partitioned data set",
            sess->pds_name);
    } else {
        ftpd_session_reply(sess, FTP_250,
            "\"%s\" is the working directory name prefix.",
            sess->mvs_cwd);
    }

    ftpd_log(LOG_INFO, "%s: CWD -> %s (in_pds=%d trailing_dot=%d)",
             __func__, sess->mvs_cwd, sess->in_pds, has_trailing_dot);

    return 0;
}

/* --------------------------------------------------------------------
** Check if a dataset is a PDS (DSORG=PO)
** ----------------------------------------------------------------- */
int
ftpd_mvs_is_pds(const char *dsn)
{
    LOCWORK lw;
    DSCB dscb;
    int rc;

    memset(&lw, 0, sizeof(lw));
    rc = __locate(dsn, &lw);
    if (rc != 0)
        return -1;

    memset(&dscb, 0, sizeof(dscb));
    rc = __dscbdv(dsn, lw.volser, &dscb);
    if (rc != 0)
        return -1;

    /* Check DSORG for PO (partitioned) */
    if (dscb.dscb1.dsorg1 & DSGPO)
        return 1;

    return 0;
}

/* --------------------------------------------------------------------
** SITE DCBDSN: RECFM, LRECL and BLKSIZE of a model data set.
**
** READ access is asked of RAKF for the session's ACEE before the DSCB is
** touched: LOCATE and OBTAIN check nothing, so without it any logged-in user
** could read the attributes of a data set RAKF keeps from them.  No window
** (ftpd_acee_enter) is needed -- racf_auth() takes the ACEE as an argument.
**
** Of the RECFM bits only F, V, U, B and A reach the allocation (the SVC 99
** text units in ftpd_mvs_stor() know no others), and sess->alloc.recfm holds
** three characters.  S, T and M are left out and named in m->note.
** ----------------------------------------------------------------- */
int
ftpd_mvs_dcbmodel(ftpd_session_t *sess, const char *dsn,
                  ftpd_dcbmodel_t *m, char *err, int errsz)
{
    LOCWORK lw;
    DSCB dscb;
    unsigned char rf;
    int n = 0;
    int rc;

    memset(m, 0, sizeof(*m));

    if (sess->acee) {
        rc = racf_auth(sess->acee, "DATASET", dsn, RACF_ATTR_READ);
        if (!ftpd_racf_allowed(rc)) {
            ftpd_log(LOG_WARN, "%s: READ access denied to %s for %s",
                     __func__, dsn, sess->user);
            snprintf(err, errsz, "DCBDSN: access to %s denied", dsn);
            return -1;
        }
    }

    memset(&lw, 0, sizeof(lw));
    if (__locate(dsn, &lw) != 0) {
        snprintf(err, errsz, "DCBDSN: %s is not cataloged", dsn);
        return -1;
    }

    memset(&dscb, 0, sizeof(dscb));
    if (__dscbdv(dsn, lw.volser, &dscb) != 0) {
        snprintf(err, errsz, "DCBDSN: no format 1 DSCB for %s", dsn);
        return -1;
    }

    rf = dscb.dscb1.recfm;
    if ((rf & RECFU) == RECFU)
        m->recfm[n++] = 'U';
    else if (rf & RECFV)
        m->recfm[n++] = 'V';
    else if (rf & RECFF)
        m->recfm[n++] = 'F';
    else {
        snprintf(err, errsz, "DCBDSN: %s has no RECFM recorded", dsn);
        return -1;
    }
    if (rf & RECFB)
        m->recfm[n++] = 'B';
    if (rf & RECFA)
        m->recfm[n++] = 'A';
    m->recfm[n] = '\0';

    if (rf & (RECFS | RECFT | RECMC))
        snprintf(m->note, sizeof(m->note),
                 "RECFM attribute %s of %s is not carried over",
                 (rf & RECFS) ? "S" : (rf & RECFT) ? "T" : "M", dsn);

    m->lrecl = dscb.dscb1.lrecl;
    m->blksize = dscb.dscb1.blksz;
    return 0;
}

/* --------------------------------------------------------------------
** Format and send dataset list entry on data connection
** ----------------------------------------------------------------- */
static void
send_ds_entry(ftpd_session_t *sess, DSLIST *ds, int nlst,
              const char *prefix)
{
    /* z/OS strips the CWD prefix from dataset names in LIST output */
    const char *name = ds->dsn;
    int pfxlen = strlen(prefix);

    if (pfxlen > 0 && strncmp(name, prefix, pfxlen) == 0)
        name += pfxlen;

    if (nlst) {
        ftpd_data_printf(sess, "%s\r\n", name);
    } else {
        ftpd_data_printf(sess,
            "%-6s %-4s %4d/%02d/%02d %2d %4d  %-5s %5d %5d  %-4s %s\r\n",
            ds->volser, ds->dev,
            ds->rfyear, ds->rfmon, ds->rfday,
            ds->extents, ds->used_trks,
            ds->recfm, ds->lrecl, ds->blksize,
            ds->dsorg, name);
    }
}

/* --------------------------------------------------------------------
** Decode a packed BCD byte to integer (e.g. 0x19 → 19).
** ----------------------------------------------------------------- */
static int
bcd_byte(unsigned char b)
{
    return ((b >> 4) & 0x0F) * 10 + (b & 0x0F);
}

/* --------------------------------------------------------------------
** Convert day-of-year to month and day-of-month.
** ----------------------------------------------------------------- */
static void
julian_to_cal(int year, int doy, int *mon, int *mday)
{
    static const int mdays[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int leap = (year % 4 == 0);
    int m, d;

    d = doy;
    for (m = 0; m < 12; m++) {
        int md = mdays[m];
        if (m == 1 && leap) md++;
        if (d <= md) break;
        d -= md;
    }
    *mon = m + 1;
    *mday = (d > 0) ? d : 1;
}

/* --------------------------------------------------------------------
** Check if a PDS member has valid ISPF statistics in its userdata.
** Returns 1 if the userdata looks like ISPF format, 0 otherwise.
** ----------------------------------------------------------------- */
static int
has_valid_ispf_stats(PDSLIST *pd)
{
    int udata_hw;
    unsigned char ver, mod;

    udata_hw = pd->idc & PDSLIST_IDC_UDATA;

    /* Minimum 7 halfwords (14 bytes) covers the core ISPF fields
    ** through modhm[2].  Full stats with userid are 15 hw (30 bytes),
    ** but older ISPF versions and some utilities store fewer.
    */
    if (udata_hw < 7) return 0;

    /* Version: binary 1-99 (NOT packed BCD despite cliblist.h comment) */
    ver = pd->udata[0];
    if (ver == 0 || ver > 99) return 0;

    /* Mod: binary 0-99 */
    mod = pd->udata[1];
    if (mod > 99) return 0;

    /* Century bytes (offset 4 and 8): must be 0 (1900s) or 1 (2000s).
    ** Only check if we have enough bytes.
    */
    if (udata_hw >= 3 && pd->udata[4] > 1) return 0;  /* crecent */
    if (udata_hw >= 5 && pd->udata[8] > 1) return 0;  /* modcent */

    return 1;
}

/* --------------------------------------------------------------------
** Format ISPF statistics directly from the raw ispfdata struct.
** Bypasses __fmtisp() which has stricter halfword requirements.
** Sends the formatted line on the data connection.
** ----------------------------------------------------------------- */
static void
send_ispf_stats(ftpd_session_t *sess, PDSLIST *pd, const char *name)
{
    ISPFDATA *isp = (ISPFDATA *)pd->udata;
    int udata_hw = pd->idc & PDSLIST_IDC_UDATA;
    int vv, mm;
    int cyy, cddd, myy, mddd;
    int cyear, myear;
    int cmon, cmday, mmon, mmday;
    int hh, mi;
    unsigned curlines, initlines, modlines;
    char userid[9];

    /* Version and mod are binary (not packed BCD) */
    vv = isp->ver;
    mm = isp->mod;

    /* Decode created julian date: 3 bytes packed = YYDDD+ */
    cyy = bcd_byte(isp->creydd[0]);
    cddd = ((isp->creydd[1] >> 4) & 0x0F) * 100
         + (isp->creydd[1] & 0x0F) * 10
         + ((isp->creydd[2] >> 4) & 0x0F);
    cyear = (isp->crecent == 0) ? 1900 + cyy : 2000 + cyy;
    julian_to_cal(cyear, cddd, &cmon, &cmday);

    /* Decode modified julian date */
    myy = bcd_byte(isp->modydd[0]);
    mddd = ((isp->modydd[1] >> 4) & 0x0F) * 100
         + (isp->modydd[1] & 0x0F) * 10
         + ((isp->modydd[2] >> 4) & 0x0F);
    myear = (isp->modcent == 0) ? 1900 + myy : 2000 + myy;
    julian_to_cal(myear, mddd, &mmon, &mmday);

    /* Decode packed time */
    hh = bcd_byte(isp->modhm[0]);
    mi = bcd_byte(isp->modhm[1]);

    /* Line counts (need at least 10 hw = 20 bytes) */
    if (udata_hw >= 10) {
        curlines = isp->curlines;
        initlines = isp->initlines;
        modlines = isp->modlines;
    } else {
        curlines = initlines = modlines = 0;
    }

    /* Userid (need at least 14 hw = 28 bytes) */
    if (udata_hw >= 14) {
        memcpy(userid, isp->userid, 8);
        userid[8] = '\0';
        {
            int j = 7;
            while (j >= 0 && userid[j] == ' ')
                userid[j--] = '\0';
        }
    } else {
        userid[0] = '\0';
    }

    ftpd_data_printf(sess,
        "%-8s  %2d.%02d %4d/%02d/%02d %4d/%02d/%02d %02d:%02d"
        " %5u %5u %5u %-8s\r\n",
        name, vv, mm,
        cyear, cmon, cmday,
        myear, mmon, mmday, hh, mi,
        curlines, initlines, modlines, userid);
}

/* --------------------------------------------------------------------
** Format and send PDS member list entry
** ----------------------------------------------------------------- */
static void
send_pds_entry(ftpd_session_t *sess, PDSLIST *pd, int nlst,
               const char *recfm)
{
    char name[9];

    memcpy(name, pd->name, 8);
    name[8] = '\0';
    /* Trim trailing spaces */
    {
        int i = 7;
        while (i >= 0 && name[i] == ' ')
            name[i--] = '\0';
    }

    if (nlst) {
        ftpd_data_printf(sess, "%s\r\n", name);
    } else if (recfm[0] == 'U') {
        /* Load module — parse LOADDATA directly from PDS user data.
        ** __fmtloa() maps wrong fields for SIZE/TTR.
        */
        int udata_hw = pd->idc & PDSLIST_IDC_UDATA;
        if (udata_hw >= 7) {
            /* Enough user data for basic LOADDATA fields */
            LOADDATA *ld = (LOADDATA *)pd->udata;
            char attr[48];
            char *ap = attr;
            unsigned long sz;
            int ac = 0;

            /* SIZE = loadstor (3 bytes, big-endian) */
            sz = ((unsigned long)ld->loadstor[0] << 16) |
                 ((unsigned long)ld->loadstor[1] << 8) |
                  (unsigned long)ld->loadstor[2];

            /* Attributes — fixed 2-char columns matching ISPF layout:
            ** -- -- PG RF RN RU -- --  (8 positions × 3 chars)
            ** Each position is "XX " if set, "   " if absent.
            ** ISPF order: NE OL PG RF RN RU OV TS
            */
            ap = attr;
            /* NE = not executable (inverse of LOADEXEC) */
            if (!(ld->loadatr1 & LOADEXEC))
                { memcpy(ap, "NE ", 3); } else { memcpy(ap, "   ", 3); }
            ap += 3;
            /* OL = only loadable */
            if (ld->loadatr1 & LOADLOAD)
                { memcpy(ap, "OL ", 3); } else { memcpy(ap, "   ", 3); }
            ap += 3;
            /* PG = page alignment required */
            if (ld->loadftb1 & LOADPAGA)
                { memcpy(ap, "PG ", 3); } else { memcpy(ap, "   ", 3); }
            ap += 3;
            /* RF = refreshable */
            if (ld->loadatr2 & LOADREFR)
                { memcpy(ap, "RF ", 3); } else { memcpy(ap, "   ", 3); }
            ap += 3;
            /* RN = reentrant */
            if (ld->loadatr1 & LOADRENT)
                { memcpy(ap, "RN ", 3); } else { memcpy(ap, "   ", 3); }
            ap += 3;
            /* RU = reusable */
            if (ld->loadatr1 & LOADREUS)
                { memcpy(ap, "RU ", 3); } else { memcpy(ap, "   ", 3); }
            ap += 3;
            /* OV = overlay */
            if (ld->loadatr1 & LOADOVLY)
                { memcpy(ap, "OV ", 3); } else { memcpy(ap, "   ", 3); }
            ap += 3;
            /* TS = testran */
            if (ld->loadatr1 & LOADTEST)
                { memcpy(ap, "TS ", 3); } else { memcpy(ap, "   ", 3); }
            ap += 3;
            *ap = '\0';

            /* AC from APF section if present */
            if ((ld->loadftb1 & LOADAPFLG) && udata_hw >= 12) {
                LOADS04 *apf = (LOADS04 *)(pd->udata +
                    sizeof(LOADDATA));
                /* Skip scatter/alias/ssi sections based on flags */
                unsigned char *p = ld->loadbcend;
                if (ld->loadatr1 & LOADSCTR)
                    p += sizeof(LOADS01);
                if (pd->idc & PDSLIST_IDC_ALIAS)
                    p += sizeof(LOADS02);
                if (ld->loadftb1 & LOADSSI)
                    p += sizeof(LOADS03);
                apf = (LOADS04 *)p;
                if ((unsigned char *)apf + 2 <=
                    pd->udata + udata_hw * 2)
                    ac = apf->loadapfac;
            }

            /* Alias detection: if PDSLIST_IDC_ALIAS is set,
            ** the real member name is in loads02.loadmnm
            */
            {
                char aliasof[9];
                aliasof[0] = '\0';
                if (pd->idc & PDSLIST_IDC_ALIAS) {
                    /* Find the alias section in user data */
                    unsigned char *p = ld->loadbcend;
                    if (ld->loadatr1 & LOADSCTR)
                        p += sizeof(LOADS01);
                    if ((unsigned char *)p + sizeof(LOADS02) <=
                        pd->udata + udata_hw * 2) {
                        LOADS02 *al = (LOADS02 *)p;
                        memcpy(aliasof, al->loadmnm, 8);
                        aliasof[8] = '\0';
                        /* Trim trailing spaces */
                        {
                            int j = 7;
                            while (j >= 0 && aliasof[j] == ' ')
                                aliasof[j--] = '\0';
                        }
                    }
                }

                ftpd_data_printf(sess,
                    "%-8s  %06lX   %02X%02X%02X %-8s %02d %s%s    24    24\r\n",
                    name, sz,
                    pd->ttr[0], pd->ttr[1], pd->ttr[2],
                    aliasof, ac,
                    (ld->loadatr2 & LOADFLVL) ? "FO " : "   ",
                    attr);
            }
        } else {
            ftpd_data_printf(sess, "%-8s\r\n", name);
        }
    } else {
        /* Text member — decode ISPF stats directly from raw ispfdata.
        ** Bypasses __fmtisp() which rejects members with < 15 halfwords.
        ** System utilities (IEBUPDTE, IEBCOPY) write non-ISPF userdata;
        ** has_valid_ispf_stats() filters those out.
        */
        if (has_valid_ispf_stats(pd)) {
            send_ispf_stats(sess, pd, name);
        } else {
            ftpd_data_printf(sess, "%-8s\r\n", name);
        }
    }
}

/* One data set listing, handed to the callbacks of the catalog walk. */
struct dslist_run {
    ftpd_session_t  *sess;
    const char      *filter;        /* NULL: the whole level            */
    int             has_wildcard;
    int             nlst;
    int             opened;         /* 150 sent, data connection open   */
    int             no_data;        /* 425 sent                         */
    int             locate_rc;      /* LOCATE failed, 0 for none        */
};

/* --------------------------------------------------------------------
** Release the work area of the catalog search of a LIST/NLST.  The session
** owns it, so that ABEND recovery finds it; the pointer is cleared first, so
** that a second recovery does not free it again.
** ----------------------------------------------------------------- */
void
ftpd_mvs_free_cat(ftpd_session_t *sess)
{
    unsigned char *area = sess->cat_area;

    sess->cat_area = NULL;
    free(area);
}

/* May the user read dsn?  racf_auth() takes the ACEE as an argument, so no
** identity window is needed.  Without an ACEE the answer is no: racf_auth()
** would check against the ACEE of the address space, which is the server's.
** A refusal is what a filtered list is made of, so it is not logged. */
static int
dslist_readable(ftpd_session_t *sess, const char *dsn)
{
    if (!sess->acee)
        return 0;

    return ftpd_racf_allowed(racf_auth(sess->acee, "DATASET", dsn,
                                       RACF_ATTR_READ));
}

/* After a shutdown or a lost data connection nothing more is read. */
static int
dslist_stop(void *ctx)
{
    struct dslist_run *run = ctx;

    if (run->sess->server->flags & FTPD_QUIESCE)
        return 1;
    /* data_failed is that of the last transfer until this one is open */
    return run->opened && run->sess->data_failed;
}

/* One catalog entry of the level.  The data connection is opened with the
** first data set that is shown, so that a listing that shows none can still
** be answered 550 (#344). */
static int
dslist_entry(void *ctx, int type, const char *name)
{
    struct dslist_run *run = ctx;
    ftpd_session_t *sess = run->sess;
    DSLIST ds;
    int rc;

    if (type != FTPD_CAT_NONVSAM)
        return 0;
    if (!ftpd_lvl_keep(run->filter, run->has_wildcard, name))
        return 0;
    if (sess->server->config.listfilter && !dslist_readable(sess, name))
        return 0;

    if (run->nlst) {
        memset(&ds, 0, sizeof(ds));
        strncpy(ds.dsn, name, sizeof(ds.dsn) - 1);
    } else {
        rc = ftpd_dsl_fill(name, &ds);
        if (rc == 8)
            return 0;               /* uncataloged since the search */
        if (rc != 0) {
            run->locate_rc = rc;
            ftpd_log(LOG_ERROR, "LIST: LOCATE %s failed, rc=%d", name, rc);
            return 1;
        }
    }

    if (!run->opened) {
        ftpd_session_reply(sess, FTP_150,
                           "Opening data connection for file list");
        if (ftpd_data_open(sess) != 0) {
            run->no_data = 1;
            ftpd_session_reply(sess, FTP_425,
                               "Cannot open data connection");
            return 1;
        }
        run->opened = 1;

        /* List header (z/OS format) */
        if (!run->nlst) {
            ftpd_data_printf(sess,
                "Volume Unit    Referred Ext Used Recfm "
                "Lrecl BlkSz Dsorg Dsname\r\n");
        }
    }

    send_ds_entry(sess, &ds, run->nlst, sess->mvs_cwd);

    return sess->data_failed;
}

/* --------------------------------------------------------------------
** LIST/NLST — dataset or PDS member listing
**
** z/OS behavior:
** - In PDS context, arg is a member filter (e.g. "R*")
** - 'DSN(pattern)' lists the members of DSN from any CWD; a DSN that is
**   not a PDS answers 550 "No data sets found." (#302)
** - In dataset context, arg with wildcards filters the listing
** - A data set listing that shows nothing -- no match for the name or
**   pattern, or an empty level -- answers 550 "No data sets found." before
**   the data connection is opened, as z/OS does; a 226 behind an empty list
**   leaves a client that waits for a line (Zowe zftp) hanging (#344)
** - LISTFILTER=YES: a data set listing shows only what the user may read,
**   and one that may read none of it is answered like an empty one (#333)
** - A '**' that is not a qualifier of its own ("**ASM") answers 501 (#344)
** ----------------------------------------------------------------- */
int
ftpd_mvs_list(ftpd_session_t *sess, const char *arg, int nlst)
{
    char prefix[FTPD_MAX_DSN_LEN + 2];
    char cwd_notrail[FTPD_MAX_DSN_LEN + 2];
    int is_pds;
    char mdsn[FTPD_MAX_DSN_LEN + 2];
    char mpat[FTPD_MAX_MBR_LEN + 2];
    int cwd_len;
    int mrc;
    const char *member_filter;

    /* Strip trailing dot from CWD for catalog queries */
    strncpy(cwd_notrail, sess->mvs_cwd, sizeof(cwd_notrail) - 1);
    cwd_notrail[sizeof(cwd_notrail) - 1] = '\0';
    cwd_len = strlen(cwd_notrail);
    if (cwd_len > 0 && cwd_notrail[cwd_len - 1] == '.')
        cwd_notrail[--cwd_len] = '\0';

    /* Use cached PDS state from CWD instead of re-checking DSCB */
    is_pds = sess->in_pds;

    member_filter = NULL;

    /* LIST 'DSN(pattern)' answers with the member list of DSN, whatever the
    ** CWD is -- the Zowe FTP plugin sends nothing else to list members or to
    ** find one before it downloads (#302).  The data set itself is looked up
    ** here: __locate() on the CWD, as the data set listing below does, would
    ** find the CWD and not the data set asked for. */
    mrc = ftpd_lmp_split(arg, sess->mvs_cwd, mdsn, sizeof(mdsn),
                         mpat, sizeof(mpat));
    if (mrc < 0) {
        dsn_error(sess, arg, mdsn, mrc);
        return 0;
    }
    if (mrc == 1) {
        if (ftpd_mvs_is_pds(mdsn) != 1) {
            ftpd_session_reply(sess, FTP_550, "No data sets found.");
            return 0;
        }
        is_pds = 1;
        strcpy(prefix, mdsn);
        if (mpat[0] && strcmp(mpat, "*") != 0)
            member_filter = mpat;
    } else if (is_pds) {
        /* PDS context: arg is a member filter, not a dataset name */
        strcpy(prefix, sess->pds_name);
        if (arg && arg[0])
            member_filter = arg;
    } else if (arg && arg[0]) {
        /* Dataset context with argument.
        ** "ls *" is equivalent to "ls" (list everything under CWD).
        */
        if (strcmp(arg, "*") == 0) {
            strcpy(prefix, cwd_notrail);
        } else {
            int rc = resolve_dsn(sess, arg, prefix, sizeof(prefix), 1);
            if (rc != 0) {
                dsn_error(sess, arg, prefix, rc);
                return 0;
            }
            /* A '(' here is a member form that ftpd_lmp_split() did not
            ** take.  resolve_dsn() now rejects the malformed ones itself
            ** (#335); this stays for a well-formed member the splitter
            ** left alone, which a data set listing has no use for (#331). */
            if (strchr(prefix, '(') != NULL) {
                dsn_error(sess, arg, prefix, -3);
                return 0;
            }
        }
    } else {
        /* No arg: use CWD prefix */
        strcpy(prefix, cwd_notrail);
    }

    if (is_pds == 1) {
        /* --- PDS member listing --- */
        PDSLIST **pds;
        DSLIST **dsl;
        char recfm[5];
        int i;
        int count;
        int list_errno;
        int recfm_errno;
        int arc;

        /* Uppercase member filter */
        char filter_buf[9];
        const char *filter = NULL;

        /* Authorize READ against the logged-in user before opening the
        ** PDS directory. __listpd() OPENs the PDS with BPAM; without this
        ** the OPEN runs under the STC identity (FTPD), so a RAKF denial
        ** escalates to ABEND S913. Mirrors the RETR/STOR access check. */
        if (check_dataset_access(sess, prefix, RACF_ATTR_READ) != 0)
            return 0;   /* 550 already sent — do NOT open the PDS */

        if (member_filter) {
            for (i = 0; i < 8 && member_filter[i]; i++)
                filter_buf[i] = (char)toupper(
                    (unsigned char)member_filter[i]);
            filter_buf[i] = '\0';
            filter = filter_buf;
        }

        /* Open the PDS directory under the user's security environment,
        ** so the RAKF authorization check evaluates against the user.
        **
        ** __listpd() answers NULL for an empty directory and for one it
        ** could not read, and since libc370 2.0 also when storage ran out
        ** part way -- with errno ENOMEM, where 1.x returned a short list
        ** (#158).  errno is cleared first so a stale ENOMEM cannot turn an
        ** empty PDS into a storage error, and read before the window
        ** closes, since racf_set_acee() and the DEQ come after it. */
        pds = NULL;
        list_errno = 0;
        ftpd_acee_enter(sess);
        arc = alloc_for_open(sess, prefix, S99_SHR, 0, 0, RACF_ATTR_READ,
                             NULL);
        if (arc == 0) {
            char ddfile[16];

            snprintf(ddfile, sizeof(ddfile), "DD:%s", sess->cur_dd);
            errno = 0;
            pds = __listpd(ddfile, filter);
            list_errno = errno;
            ftpd_mvs_free_dd(sess);
        }
        ftpd_acee_leave(sess);
        if (refused_reply(sess, arc, prefix))
            return 0;
        if (ftpd_list_nomem(pds, list_errno)) {
            ftpd_log(LOG_ERROR, "LIST: out of storage reading the "
                     "directory of %s", prefix);
            ftpd_session_reply(sess, FTP_451,
                               "Insufficient storage to list %s.", prefix);
            return 0;
        }
        if (!pds || !pds[0]) {
            if (pds) __freepd(&pds);
            ftpd_session_reply(sess, FTP_550,
                               "No data sets found.");
            return 0;
        }

        /* Count results */
        for (count = 0; pds[count]; count++)
            ;

        /* Get RECFM for formatting.
        ** Try __listds first; if it returns nothing (LISTC may not
        ** find a single exact dataset), fall back to DSCB lookup.
        */
        recfm[0] = '\0';
        /* No identity window.  __listds() is not the plain catalog read it
        ** looks like: it LINKs IDCAMS into this task, which sees whatever
        ** ASXBSENV holds, but LISTC performs no per-entry data set
        ** authorization, so a window would change nothing (#123).
        **
        ** NULL here also means "ran out of storage" (errno ENOMEM, #118),
        ** and that must not fall through to the DSCB lookup and a normal
        ** listing: the shortage is the answer.  errno is cleared first and
        ** copied at once, as for __listpd() above. */
        errno = 0;
        dsl = __listds(prefix, "NONVSAM VOLUME", NULL);
        recfm_errno = errno;
        if (ftpd_list_nomem(dsl, recfm_errno)) {
            ftpd_log(LOG_ERROR, "LIST: out of storage looking up the "
                     "RECFM of %s", prefix);
            __freepd(&pds);
            ftpd_session_reply(sess, FTP_451,
                               "Insufficient storage to list %s.", prefix);
            return 0;
        }
        if (dsl && dsl[0])
            strncpy(recfm, dsl[0]->recfm, sizeof(recfm) - 1);
        if (dsl)
            __freeds(&dsl);

        if (recfm[0] == '\0') {
            /* DSCB fallback for RECFM */
            LOCWORK lw;
            DSCB dscb;
            memset(&lw, 0, sizeof(lw));
            if (__locate(prefix, &lw) == 0) {
                memset(&dscb, 0, sizeof(dscb));
                if (__dscbdv(prefix, lw.volser, &dscb) == 0) {
                    if ((dscb.dscb1.recfm & RECFU) == RECFU)
                        strcpy(recfm, "U");
                    else if (dscb.dscb1.recfm & RECFV)
                        strcpy(recfm, "V");
                    else if (dscb.dscb1.recfm & RECFF)
                        strcpy(recfm, "F");
                }
            }
        }

        /* Open data connection */
        ftpd_session_reply(sess, FTP_150,
                           "Opening data connection for file list");
        if (ftpd_data_open(sess) != 0) {
            __freepd(&pds);
            ftpd_session_reply(sess, FTP_425,
                               "Cannot open data connection");
            return 0;
        }

        /* List header */
        if (!nlst) {
            if (recfm[0] != 'U') {
                ftpd_data_printf(sess,
                    " Name     VV.MM   Created       Changed"
                    "      Size  Init   Mod   Id\r\n");
            } else {
                ftpd_data_printf(sess,
                    " Name      Size     TTR   Alias-of"
                    " AC --------- Attributes --------- Amode Rmode\r\n");
            }
        }

        for (i = 0; pds[i] && !sess->data_failed; i++)
            send_pds_entry(sess, pds[i], nlst, recfm);
        __freepd(&pds);
    } else {
        /* --- Dataset listing --- */
        struct dslist_run run;
        ftpd_cat_t cat;
        char level[FTPD_MAX_DSN_LEN + 2];
        int has_filter;
        int wrc;

        /* Determine if we need to filter results.
        ** "ls *" was normalized to no-arg above (prefix == cwd).
        ** Any other arg means we filter:
        **   - with wildcards: ftpd_dsn_match() for pattern matching, through
        **     ftpd_lvl_keep()
        **   - without wildcards: prefix match on resolved name
        */
        has_filter = (arg && arg[0] && strcmp(arg, "*") != 0);

        /* The catalog level to read is the one that holds what the filter
        ** can match, which is not the working directory when the name is
        ** absolute: LIST 'SYS2.PROCLIB' and LIST 'SYS2.**' read SYS2
        ** whatever the CWD is (#331).  Reading the CWD and filtering would
        ** never see a name outside it.  A filter whose first qualifier is a
        ** pattern has no level, and keeps the CWD as before. */
        strcpy(level, cwd_notrail);
        if (has_filter)
            ftpd_lvl_of(prefix, level, sizeof(level));

        memset(&run, 0, sizeof(run));
        run.sess = sess;
        run.filter = has_filter ? prefix : NULL;
        run.has_wildcard = (has_filter &&
                            (strchr(arg, '*') || strchr(arg, '%')));
        run.nlst = nlst;

        /* The names come from the generic locate that LISTC LEVEL itself
        ** issues, not from __listds(): IDCAMS stops at 1453 catalog entries
        ** of any type and says nothing (#514).  ftpd_cat_walk() asks again
        ** under longer prefixes until it has them all, and the entries are
        ** sent as they arrive, so the storage used does not grow with the
        ** level.
        **
        ** No identity window: the search performs no per-entry data set
        ** authorization, so a window would change nothing (measured with
        ** LISTC, #123, and with the search itself, #514).  It would cost an
        ** address-space wide ENQ per LIST.  LISTFILTER=YES asks RAKF for
        ** each name instead, with the session ACEE as an argument (#333).
        ** With LISTFILTER=NO every cataloged name is shown, as ISPF 3.4
        ** does.  What the data sets hold is checked one level in either way:
        ** the member listing via __listpd() above, and the content via
        ** RETR. */
        memset(&cat, 0, sizeof(cat));
        cat.ask = ftpd_dsl_ask;
        cat.stop = dslist_stop;
        cat.entry = dslist_entry;
        cat.ctx = &run;
        cat.area = sess->cat_area = malloc(FTPD_CAT_AREALEN);
        if (!cat.area) {
            ftpd_log(LOG_ERROR, "LIST: out of storage listing %s", level);
            ftpd_session_reply(sess, FTP_451,
                               "Insufficient storage to list %s.", level);
            return 0;
        }

        wrc = ftpd_cat_walk(&cat, level);
        ftpd_mvs_free_cat(sess);
        if (wrc == FTPD_CAT_FAIL)
            ftpd_log(LOG_ERROR, "LIST: catalog search under %s failed, "
                     "rc=%d reason=%08X", level, cat.rc, cat.reason);

        if (run.no_data)
            return 0;               /* 425 already sent */

        if (!run.opened) {
            /* Nothing was sent.  An empty level, and a level that holds
            ** nothing the filter lets through, both come to the same answer,
            ** given before the data connection exists: a client that got 150
            ** and then 226 for an empty list was left waiting for a line
            ** (#344). */
            if (wrc == FTPD_CAT_FAIL || run.locate_rc != 0)
                ftpd_session_reply(sess, FTP_451,
                                   "Cannot read the catalog for %s.", level);
            else if (wrc == FTPD_CAT_STOP)
                ftpd_session_reply(sess, FTP_451,
                                   "Transfer aborted: FTPD is shutting "
                                   "down.");
            else
                ftpd_session_reply(sess, FTP_550, "No data sets found.");
            return 0;
        }

        /* A listing that is not complete is never answered 226.  A lost
        ** data connection and a shutdown are answered 426 below. */
        if ((wrc == FTPD_CAT_FAIL || run.locate_rc != 0) &&
            !sess->data_failed) {
            ftpd_data_close(sess);
            ftpd_session_reply(sess, FTP_451,
                               "Cannot read the catalog for %s.", level);
            return 0;
        }
        if (wrc == FTPD_CAT_STOP)
            sess->data_failed = 1;  /* stopped between two lines */
    }

    ftpd_data_close(sess);
    if (sess->data_failed)
        ftpd_session_reply(sess, FTP_426, "Transfer aborted: %s.",
                           ftpd_data_why(sess));
    else
        ftpd_session_reply(sess, FTP_226, "List completed successfully.");

    return 0;
}

/* --------------------------------------------------------------------
** Helper: split DSN(MEMBER) into base dataset name and member name.
** If no parentheses, member[0] = '\0'.
** Modifies dsn in place (strips the member part).
** ----------------------------------------------------------------- */
static void
split_member(char *dsn, char *member, int mbrsz)
{
    char *lp = strchr(dsn, '(');
    char *rp;
    char raw[FTPD_MAX_DSN_LEN + 1];
    int rlen;

    member[0] = '\0';
    if (!lp)
        return;

    /* Extract the raw text between the parentheses */
    rp = strchr(lp, ')');
    rlen = (rp ? rp : lp + strlen(lp)) - (lp + 1);
    if (rlen >= (int)sizeof(raw))
        rlen = sizeof(raw) - 1;
    memcpy(raw, lp + 1, rlen);
    raw[rlen] = '\0';

    /* Sanitize: strip extension, uppercase, max 8 chars. A client may
    ** send 'DSN(name.ext)' (e.g. FileZilla) — without this the extension
    ** and its dot would leak into the physical member name. */
    if (sanitize_member(raw, member, mbrsz) != 0)
        member[0] = '\0';

    /* Remove member part from dsn */
    *lp = '\0';
}

/* --------------------------------------------------------------------
** Helper: what an idcams() return code means, in words.
**
** The value is IDCAMS's highest condition code.  The messages that explain
** it go to SYSPRINT, and libc370's IDCAMS IO exit discards them
** (src/clib/idcams.c, OP_PUT) -- so the condition code is all a caller has,
** and "failed" is all the client used to be told.
**
** Measured on MVS 3.8j, one IDCAMS step per case:
**   ALTER of a data set that does not exist  IDC3012I ENTRY ... NOT FOUND
**                                            -> condition code 8
**   ALTER to a name with a 9-character qualifier
**                                            IDC3203I ITEM ... DOES NOT
**                                            ADHERE TO RESTRICTIONS -> 12
**   DELETE of a data set that does not exist IDC3012I ... NOT FOUND -> 8
**
** 8 is the catalog's general "no" and covers a refusal as well as a missing
** entry, so the wording names both rather than guessing between them.
** Negative values come from libc370: IDCAMS could not be invoked at all.
** ----------------------------------------------------------------- */
static const char *
idcams_reason(int rc)
{
    if (rc < 0)
        return "IDCAMS could not be invoked";

    switch (rc) {
    case 4:  return "IDCAMS reported a warning";
    case 8:  return "not in the catalog, or refused";
    case 12: return "the data set name was rejected as invalid";
    case 16: return "IDCAMS terminated";
    default: return "IDCAMS reported an error";
    }
}

/* --------------------------------------------------------------------
** Helper: is 'member' present in PDS 'dsn'?
**
** __locate() answers for the base data set only — it resolves DSN(MEMBER) by
** ignoring the member entirely — so member existence needs the directory.
** Walks it with __walkpd() under the session identity, exactly as LIST reads
** it; the caller has already established that the base data set exists.
** __walkpd() stops at the first match, so the answer costs the same
** whatever the size of the directory (#158).  It gets a "DD:" name, see
** alloc_for_open().
**
** Returns 1 if the member is there, 0 if it is not (or the directory could
** not be read, which for the callers here means the same thing: do not
** proceed), S99_NOVOL if the volume is not mounted, S99_DENIED if the user
** may not open the PDS.
** ----------------------------------------------------------------- */
struct member_find {
    char    want[8];            /* blank padded, as the directory holds it */
    int     found;
};

static int
member_match(void *arg, const PDSLIST *entry)
{
    struct member_find *mf = arg;

    if (memcmp(entry->name, mf->want, sizeof(mf->want)) != 0)
        return 0;               /* go on */

    mf->found = 1;
    return 1;                   /* stop */
}

static int
member_exists(ftpd_session_t *sess, const char *dsn, const char *member)
{
    struct member_find mf;
    int rc;
    int i;

    /* Directory entries are 8 bytes, blank padded and not terminated. */
    memset(&mf, 0, sizeof(mf));
    memset(mf.want, ' ', sizeof(mf.want));
    for (i = 0; i < (int)sizeof(mf.want) && member[i]; i++)
        mf.want[i] = member[i];

    ftpd_acee_enter(sess);
    rc = alloc_for_open(sess, dsn, S99_SHR, 0, 0, RACF_ATTR_READ, NULL);
    if (rc == 0) {
        char ddfile[16];

        snprintf(ddfile, sizeof(ddfile), "DD:%s", sess->cur_dd);
        rc = __walkpd(ddfile, member, member_match, &mf);
        ftpd_mvs_free_dd(sess);
    }
    ftpd_acee_leave(sess);

    if (rc == S99_NOVOL || rc == S99_DENIED)
        return rc;
    if (rc < 0)
        return 0;

    return mf.found;
}

/* --------------------------------------------------------------------
** Helper: format RECFM name for 125 response.
** Uses _FILE_RECFM_* constants from clibio.h (FILE struct recfm).
** F/FB → "FIX", V/VB → "VAR", U → "UND"
** ----------------------------------------------------------------- */
static const char *
recfm_label(unsigned char recfm)
{
    switch (recfm & _FILE_RECFM_TYPE) {
    case _FILE_RECFM_F: return "FIX";
    case _FILE_RECFM_V: return "VAR";
    case _FILE_RECFM_U: return "UND";
    default:            return "UNK";
    }
}

/* --------------------------------------------------------------------
** RETR — send dataset or PDS member to client
** ----------------------------------------------------------------- */
int
ftpd_mvs_retr(ftpd_session_t *sess, const char *arg)
{
    char dsn[FTPD_MAX_DSN_LEN + 2];
    char member[FTPD_MAX_MBR_LEN + 1];
    char fname[FTPD_MAX_DSN_LEN + FTPD_MAX_MBR_LEN + 4];
    char ddfile[FTPD_MAX_MBR_LEN + 16];
    FILE *fp;
    const char *rmode;
    char buf[32768];
    size_t n;
    int rc;
    long total;
    int lrecl;
    int is_fixed;
    int aborted = 0;            /* data connection died mid-transfer */
    int io_err  = 0;            /* uncorrectable read error on the data set */
    int io_errno = 0;           /* errno as of that error, before fclose()  */

    if (!arg || !arg[0]) {
        ftpd_session_reply(sess, FTP_501, "Missing dataset name");
        return 0;
    }

    rc = resolve_dsn(sess, arg, dsn, sizeof(dsn), 0);
    if (rc != 0) {
        dsn_error(sess, arg, dsn, rc);
        return 0;
    }

    split_member(dsn, member, sizeof(member));

    /* Build fopen filename — single-quoted for fully qualified DSN */
    if (member[0])
        snprintf(fname, sizeof(fname), "'%s(%s)'", dsn, member);
    else
        snprintf(fname, sizeof(fname), "'%s'", dsn);
    snprintf(sess->xfer_name, sizeof(sess->xfer_name), "%s", fname);

    ftpd_log(LOG_INFO, "RETR: arg='%s' dsn='%s' member='%s' fname='%s'",
             arg, dsn, member, fname);

    /* RACF access check */
    if (check_dataset_access(sess, dsn, RACF_ATTR_READ) != 0)
        return 0;

    /* Switch to user's security environment for fopen.
    **
    ** A "rb" stream on RECFM=V is a run of bytes over the record boundaries
    ** (RDWs stripped), so fread(lrecl) concatenates the records and re-wraps
    ** them at LRECL (#185).  RECFM=U is the same over its blocks, and a text
    ** STOR writes one block per line (#245).  A text transfer of a V or U
    ** data set therefore reopens it in text mode, where fgets() returns one
    ** record or block per call.  Only the RECFM in the DCB tells which case
    ** this is, so the first open is always "rb".
    **
    ** The DD is allocated once, here, and opened by its name. */
    ftpd_acee_enter(sess);
    rc = alloc_for_open(sess, dsn, S99_SHR, 0, 0, RACF_ATTR_READ, NULL);
    ftpd_acee_leave(sess);
    if (refused_reply(sess, rc, dsn))
        return 0;
    if (member[0])
        snprintf(ddfile, sizeof(ddfile), "DD:%s(%s)", sess->cur_dd, member);
    else
        snprintf(ddfile, sizeof(ddfile), "DD:%s", sess->cur_dd);

    rmode = "rb";
    for (;;) {
        fp = NULL;
        if (rc == 0) {
            ftpd_acee_enter(sess);
            fp = fopen(ddfile, rmode);
            ftpd_acee_leave(sess);
        }
        if (fp == NULL) {
            ftpd_mvs_free_dd(sess);
            ftpd_log(LOG_INFO, "RETR: open of %s failed", fname);
            if (member[0])
                ftpd_session_reply(sess, FTP_550,
                    "Request nonexistent member %s(%s) to be sent.",
                    dsn, member);
            else
                ftpd_session_reply(sess, FTP_550,
                    "Data set %s not found", dsn);
            return 0;
        }
        if (rmode[1] == 'b' && sess->type == XFER_TYPE_A &&
            ((fp->recfm & _FILE_RECFM_TYPE) == _FILE_RECFM_V ||
             (fp->recfm & _FILE_RECFM_TYPE) == _FILE_RECFM_U)) {
            fclose(fp);
            rmode = "r";
            continue;
        }
        break;
    }

    track_file(sess, fp);

    /* Read LRECL/RECFM from file handle — libc370 populates from DCB.
    ** For RECFM=U, lrecl is 0; use blksize instead (mvsmf pattern). */
    is_fixed = (fp->recfm & _FILE_RECFM_TYPE) == _FILE_RECFM_F;
    {
        int is_undefined =
            (fp->recfm & _FILE_RECFM_TYPE) == _FILE_RECFM_U;
        lrecl = is_undefined ? (int)fp->blksize : (int)fp->lrecl;
    }

    /* 125 response with RECFM and LRECL info */
    ftpd_session_reply(sess, FTP_125,
        "Sending data set %s %srecfm %d",
        member[0] ? arg : dsn,
        recfm_label(fp->recfm), lrecl);

    if (ftpd_data_open(sess) != 0) {
        fclose(fp);
        sess->cur_file = NULL;
        ftpd_session_reply(sess, FTP_425,
                           "Cannot open data connection");
        return 0;
    }

    total = 0;

#ifdef FTPD_DEBUG_ABEND
    /* SITE ABEND=XFER injection (#63): ABEND here with cur_file set and the
    ** data connection open, to exercise recovery's fclose(cur_file) +
    ** clear-before-close idempotency.  One-shot: disarm before firing. */
    if (sess->debug_abend_xfer) {
        volatile int *trap = (volatile int *)0;
        sess->debug_abend_xfer = 0;
        ftpd_log_wto("FTPD072W DEBUG ABEND=XFER FIRING MID-RETR SOCKET=%d",
                     sess->ctrl_sock);
        *trap = 0;                     /* force S0C4 */
    }
#endif

    ftpd_log(LOG_INFO, "RETR: dsn=%s type=%c lrecl=%d blksize=%d recfm=0x%02X",
             dsn, sess->type == XFER_TYPE_I ? 'I' :
                  sess->type == XFER_TYPE_A ? 'A' : 'E',
             lrecl, fp->blksize, fp->recfm);

    if (sess->type == XFER_TYPE_I) {
        /* ---------------------------------------------------------------
        ** Binary mode: fread lrecl bytes per record, send raw.
        ** Matches mvsmf dsapi.c read_and_send_dataset(DATA_TYPE_BINARY).
        ** --------------------------------------------------------------- */
        int recnum = 0;

        if (lrecl > 0) {
            while ((n = fread(buf, 1, lrecl, fp)) > 0) {
                if (ftpd_data_send(sess, buf, (int)n) < 0) {
                    aborted = 1;
                    break;
                }
                total += n;
                recnum++;
            }
        }

        ftpd_log(LOG_INFO,
                 "RETR BIN: %s sent=%ld records=%d lrecl=%d",
                 aborted ? "ABORTED" : "done", total, recnum, lrecl);
    }
    else if (sess->type == XFER_TYPE_A) {
        /* ---------------------------------------------------------------
        ** ASCII mode: one record per line, trim, xlat, CRLF.
        ** For FB: each fread returns exactly LRECL bytes (one record).
        ** For V and U (opened in text mode above): each fgets returns one
        ** record or block and its '\n'; lrecl + 2 holds the longest one, the
        ** newline and the terminator (for U lrecl is the block size).
        ** --------------------------------------------------------------- */
        if (lrecl > 0 && rmode[1] != 'b') {
            size_t fgsz = (size_t)lrecl + 2 > sizeof(buf)
                              ? sizeof(buf) : (size_t)lrecl + 2;

            while (fgets(buf, (int)fgsz, fp) != NULL) {
                int end = (int)strlen(buf);

                if (end > 0 && buf[end - 1] == '\n')
                    end--;

                if (!sess->trailing) {
                    while (end > 0 && buf[end - 1] == ' ')
                        end--;
                }

                ftpd_xlat_mvs_e2a((unsigned char *)buf, end);

                buf[end]     = ASCII_CR;
                buf[end + 1] = ASCII_LF;
                if (ftpd_data_send(sess, buf, end + 2) < 0) {
                    aborted = 1;
                    break;
                }
                total += end + 2;
            }
        }
        else if (lrecl > 0) {
            while ((n = fread(buf, 1, lrecl, fp)) > 0) {
                int end = (int)n;

                /* Trim trailing blanks (unless SITE TRAILING) */
                if (!sess->trailing) {
                    while (end > 0 && buf[end - 1] == ' ')
                        end--;
                }

                /* Translate EBCDIC -> ASCII (CP037 for MVS datasets) */
                ftpd_xlat_mvs_e2a((unsigned char *)buf, end);

                buf[end]     = ASCII_CR;
                buf[end + 1] = ASCII_LF;
                if (ftpd_data_send(sess, buf, end + 2) < 0) {
                    aborted = 1;
                    break;
                }
                total += end + 2;
            }
        }
    }
    else {
        /* TYPE E: send EBCDIC as-is, fread lrecl bytes per record */
        if (lrecl > 0) {
            while ((n = fread(buf, 1, lrecl, fp)) > 0) {
                if (ftpd_data_send(sess, buf, (int)n) < 0) {
                    aborted = 1;
                    break;
                }
                total += n;
            }
        }
    }

    /* Since libc370 1.0.4 an I/O error the access method could not correct
    ** is ferror() + errno instead of ABEND S001, and feof() is deliberately
    ** NOT set -- so a bad track ends every one of the loops above exactly
    ** like the end of the data set, with no way for the client to tell a
    ** fragment from the whole thing.  The flag is sticky on the FILE, so one
    ** check covers all three transfer modes; it has to be read before the
    ** FILE is closed and freed.
    **
    ** Since 1.0.6 a failed stream also fails fast (libc370#149), so a read
    ** after the error returns 0 rather than re-driving it.  That ends these
    ** loops one iteration earlier and changes nothing about the verdict: the
    ** loops already stop on a short read and ferror() already decides. */
    io_err = (ferror(fp) != 0);

    /* fclose() and ftpd_data_close() below both issue services of their own
    ** and either can overwrite errno.  Take it while it still belongs to the
    ** read that failed -- the log line exists to be believed. */
    if (io_err)
        io_errno = errno;

    ftpd_log(LOG_INFO, "RETR: %s %s after %ld bytes",
             io_err ? "read error on" : aborted ? "aborting" : "closing",
             fname, total);

    /* cur_file stays set until fclose() has returned, as in STOR (#223).
    ** An ABEND inside the CLOSE does not return, and recovery reaches the
    ** FILE and fopen's DD only through cur_file: cleared first, the DD stayed
    ** allocated for the life of the address space.  Clearing right after the
    ** return keeps what the early clear was for: once fclose() has freed the
    ** FILE, a later ABEND must not close it a second time. */
    fclose(fp);
    sess->cur_file = NULL;
    ftpd_data_close(sess);

    sess->xfer_count++;

    /* An aborted transfer must not be reported as a completed one -- the
    ** client is left with an incomplete data set and has to know.  total
    ** counts only what actually left the machine, so it is the honest
    ** number to report. */
    if (aborted) {
        ftpd_session_reply(sess, FTP_426,
                           "Transfer aborted: %s after %ld bytes.",
                           ftpd_data_why(sess), total);
        return 0;
    }

    /* The data set is at fault, not the connection -- 451, and the byte
    ** count so the client knows how far the fragment it holds reaches. */
    if (io_err) {
        ftpd_log(LOG_ERROR,
                 "RETR: read error on %s after %ld bytes (errno=%d)",
                 fname, total, io_errno);
        ftpd_session_reply(sess, FTP_451,
                           "Read error on data set after %ld bytes: "
                           "transfer is incomplete.", total);
        return 0;
    }

    ftpd_session_reply(sess, FTP_250,
                       "Transfer completed successfully.");
    return 0;
}

/* --------------------------------------------------------------------
** Helper: one STOR record out to the data set.
**
** Since libc370 1.0.4 an I/O error the access method could not correct is
** ferror() + errno instead of ABEND S001, so a failing PUT no longer stops
** the transfer by itself:
** unchecked, STOR keeps issuing writes against a DCB that already failed and
** still ends in 250 with an incomplete data set on DASD.  ferror() is the
** reliable witness here -- it is set whether the failure surfaces in the
** fwrite() count, in the fflush() return, or only in the sticky flag -- so
** the write sequence stays exactly as it was and the flag decides.
**
** On failure errno is handed back through *saved_errno: a lot of the STOR
** path runs between the failing record and the 451 that reports it, and any
** of it may overwrite errno.  Taking it here is the only place it is still
** the write's own.
**
** Returns 0 on success, -1 once the FILE is in error.
** ----------------------------------------------------------------- */
static int
stor_put(const void *buf, size_t len, FILE *fp, int *saved_errno)
{
    fwrite(buf, 1, len, fp);
    fflush(fp);

    if (!ferror(fp))
        return 0;

    *saved_errno = errno;
    return -1;
}

/* --------------------------------------------------------------------
** Helper: the record length a binary or EBCDIC STOR cuts the stream into.
**
** F and V: LRECL.  U: BLKSIZE.  A spanned data set (RECFM=VBS, or VB that
** OPEN made spanned) takes LRECL-8 data bytes at most: libc370's @@AWRITE
** refuses a record whose RDW + data + 4 exceeds LRECL with ABEND 002, and
** a chunk of LRECL bytes always runs into that, even for a file of 100
** bytes, since the last record is padded to full length (#431, #432).
**
** Returns 0 when the data set holds no record at all.
** ----------------------------------------------------------------- */
static size_t
stor_eff_lrecl(const FILE *fp)
{
    int max;

    if ((fp->recfm & _FILE_RECFM_TYPE) == _FILE_RECFM_U)
        return fp->blksize > 0 ? (size_t)fp->blksize : 0;

    if ((fp->recfm & _FILE_RECFM_TYPE) == _FILE_RECFM_V &&
        (fp->recfm & _FILE_RECFM_S)) {
        max = ftpd_rec_maxdata(FTPD_REC_VS, fp->lrecl, fp->blksize,
                               fp->lrecl);
        return max > 0 ? (size_t)max : 0;
    }

    return fp->lrecl > 0 ? (size_t)fp->lrecl : 0;
}

/* --------------------------------------------------------------------
** Helper: the SPACE= operand for the session's allocation unit.
**
** TRK and CYL name themselves.  BLOCK has no keyword: SVC 99 takes an
** average block length (DALBLKLN) and the opts-string form __dsalc()
** understands is the block length itself -- "SPACE=3120(10,5)", which it
** rewrites to "3120=10,5" and passes to __txblk().  Writing "BLK" there
** would hand __txblk() the literal string.
**
** A block unit with no block size cannot be expressed at all, so it falls
** back to tracks; ftpdcfg_load() and SITE both refuse that combination up
** front, this is the belt to their braces.
**
** Returns buf.
** ----------------------------------------------------------------- */
static const char *
space_operand(ftpd_session_t *sess, char *buf, size_t bufsz)
{
    if (strcmp(sess->alloc.spacetype, "CYL") == 0) {
        strcpy(buf, "CYL");
    }
    else if (strcmp(sess->alloc.spacetype, "BLK") == 0 &&
             sess->alloc.blksize > 0) {
        snprintf(buf, bufsz, "%d", sess->alloc.blksize);
    }
    else {
        if (strcmp(sess->alloc.spacetype, "BLK") == 0)
            ftpd_log(LOG_WARN, "%s: BLOCK allocation unit without a "
                     "BLKSIZE, using TRK", __func__);
        strcpy(buf, "TRK");
    }

    return buf;
}

/* --------------------------------------------------------------------
** Helper: allocate a NEW dataset via SVC99 using session alloc params.
** Returns allocated ddname in ddout (8 chars + null).
** Returns 0 on success, -1 on error.
** ----------------------------------------------------------------- */
static int
alloc_new_dataset(ftpd_session_t *sess, const char *dsn,
                  int is_pds, char *ddout)
{
    /*
    ** Use the __fildef pattern from libc370 but with custom params.
    ** Build SVC99 text units directly (same as @@fildef.c).
    */
    s99_rb_t rb;
    s99_tu_t tu[16];

    void *tu_list[17];
    int idx = 0;
    int err;

    memset(&rb, 0, sizeof(rb));
    memset(tu, 0, sizeof(tu));

    /* Return DDNAME */
    tu_list[idx] = &tu[idx];
    tu[idx].key = 0x0055;       /* DALRTDDN */
    tu[idx].numparms = 1;
    tu[idx].parm1_len = 8;
    idx++;

    /* Dataset name */
    tu_list[idx] = &tu[idx];
    tu[idx].key = 0x0002;       /* DALDSNAM */
    tu[idx].numparms = 1;
    tu[idx].parm1_len = (short)strlen(dsn);
    strncpy(tu[idx].parm1, dsn, sizeof(tu[idx].parm1) - 1);
    idx++;

    /* DISP=NEW */
    tu_list[idx] = &tu[idx];
    tu[idx].key = 0x0004;       /* DALSTATS */
    tu[idx].numparms = 1;
    tu[idx].parm1_len = 1;
    tu[idx].parm1[0] = 0x04;   /* NEW */
    idx++;

    /* Normal disposition: CATALOG */
    tu_list[idx] = &tu[idx];
    tu[idx].key = 0x0005;       /* DALNDISP */
    tu[idx].numparms = 1;
    tu[idx].parm1_len = 1;
    tu[idx].parm1[0] = 0x02;   /* CATLG */
    idx++;

    /* DSORG */
    tu_list[idx] = &tu[idx];
    tu[idx].key = 0x003C;       /* DALDSORG */
    tu[idx].numparms = 1;
    tu[idx].parm1_len = 2;
    if (is_pds) {
        tu[idx].parm1[0] = 0x02;   /* PO */
        tu[idx].parm1[1] = 0x00;
    } else {
        tu[idx].parm1[0] = 0x40;   /* PS */
        tu[idx].parm1[1] = 0x00;
    }
    idx++;

    /* RECFM */
    {
        unsigned char rf = 0;
        if (sess->alloc.recfm[0] == 'F') rf = 0x80;
        else if (sess->alloc.recfm[0] == 'V') rf = 0x40;
        else if (sess->alloc.recfm[0] == 'U') rf = 0xC0;
        if (strchr(sess->alloc.recfm, 'B')) rf |= 0x10;
        if (strchr(sess->alloc.recfm, 'A')) rf |= 0x04;

        tu_list[idx] = &tu[idx];
        tu[idx].key = 0x0049;   /* DALRECFM */
        tu[idx].numparms = 1;
        tu[idx].parm1_len = 1;
        tu[idx].parm1[0] = (char)rf;
        idx++;
    }

    /* LRECL */
    if (sess->alloc.lrecl > 0) {
        tu_list[idx] = &tu[idx];
        tu[idx].key = 0x0042;   /* DALLRECL */
        tu[idx].numparms = 1;
        tu[idx].parm1_len = 2;
        tu[idx].parm1[0] = (char)((sess->alloc.lrecl >> 8) & 0xFF);
        tu[idx].parm1[1] = (char)(sess->alloc.lrecl & 0xFF);
        idx++;
    }

    /* BLKSIZE */
    if (sess->alloc.blksize > 0) {
        tu_list[idx] = &tu[idx];
        tu[idx].key = 0x0030;   /* DALBLKSZ */
        tu[idx].numparms = 1;
        tu[idx].parm1_len = 2;
        tu[idx].parm1[0] = (char)((sess->alloc.blksize >> 8) & 0xFF);
        tu[idx].parm1[1] = (char)(sess->alloc.blksize & 0xFF);
        idx++;
    }

    /* Space unit: TRK, CYL, or an average block length (BLOCK).
    ** The quantities below are the session's, without a fallback: they come
    ** from DEFPRIMARY/DEFSECONDARY and are range-checked at config load and
    ** at SITE time, so anything arriving here was asked for (#100). */
    tu_list[idx] = &tu[idx];
    if (strcmp(sess->alloc.spacetype, "CYL") == 0) {
        tu[idx].key = 0x0008;   /* DALCYL */
        tu[idx].numparms = 0;
        tu[idx].parm1_len = 0;
    } else if (strcmp(sess->alloc.spacetype, "BLK") == 0 &&
               sess->alloc.blksize > 0) {
        int b = sess->alloc.blksize;
        tu[idx].key = 0x0009;   /* DALBLKLN — average block length */
        tu[idx].numparms = 1;
        tu[idx].parm1_len = 3;
        tu[idx].parm1[0] = (char)((b >> 16) & 0xFF);
        tu[idx].parm1[1] = (char)((b >> 8) & 0xFF);
        tu[idx].parm1[2] = (char)(b & 0xFF);
    } else {
        if (strcmp(sess->alloc.spacetype, "BLK") == 0)
            ftpd_log(LOG_WARN, "%s: BLOCK allocation unit without a "
                     "BLKSIZE, using TRK", __func__);
        tu[idx].key = 0x0007;   /* DALTRK */
        tu[idx].numparms = 0;
        tu[idx].parm1_len = 0;
    }
    idx++;

    /* Primary + secondary space */
    tu_list[idx] = &tu[idx];
    tu[idx].key = 0x000A;       /* DALPRIME */
    tu[idx].numparms = 1;
    tu[idx].parm1_len = 3;
    {
        int p = sess->alloc.primary;
        tu[idx].parm1[0] = (char)((p >> 16) & 0xFF);
        tu[idx].parm1[1] = (char)((p >> 8) & 0xFF);
        tu[idx].parm1[2] = (char)(p & 0xFF);
    }
    idx++;

    tu_list[idx] = &tu[idx];
    tu[idx].key = 0x000B;       /* DALSECND */
    tu[idx].numparms = 1;
    tu[idx].parm1_len = 3;
    {
        int s = sess->alloc.secondary;
        tu[idx].parm1[0] = (char)((s >> 16) & 0xFF);
        tu[idx].parm1[1] = (char)((s >> 8) & 0xFF);
        tu[idx].parm1[2] = (char)(s & 0xFF);
    }
    idx++;

    /* Placement -- only when asked for.  Empty means the system chooses,
    ** which is what this path did unconditionally before #133.
    **
    ** NB the arrays above were sized to exactly the twelve text units this
    ** built, with no headroom; they grew with these two. */
    if (sess->alloc.unit[0]) {
        tu_list[idx] = &tu[idx];
        tu[idx].key = 0x0015;   /* DALUNIT */
        tu[idx].numparms = 1;
        tu[idx].parm1_len = (short)strlen(sess->alloc.unit);
        strncpy(tu[idx].parm1, sess->alloc.unit, sizeof(tu[idx].parm1) - 1);
        idx++;
    }

    if (sess->alloc.volume[0]) {
        tu_list[idx] = &tu[idx];
        tu[idx].key = 0x0010;   /* DALVLSER */
        tu[idx].numparms = 1;
        tu[idx].parm1_len = (short)strlen(sess->alloc.volume);
        strncpy(tu[idx].parm1, sess->alloc.volume, sizeof(tu[idx].parm1) - 1);
        idx++;
    }

    /* Directory blocks for PDS */
    if (is_pds) {
        int d = sess->alloc.dirblks;
        tu_list[idx] = &tu[idx];
        tu[idx].key = 0x000C;   /* DALDIR */
        tu[idx].numparms = 1;
        tu[idx].parm1_len = 3;
        tu[idx].parm1[0] = (char)((d >> 16) & 0xFF);
        tu[idx].parm1[1] = (char)((d >> 8) & 0xFF);
        tu[idx].parm1[2] = (char)(d & 0xFF);
        idx++;
    }

    /* Retention period.  0 is "none" and sends nothing; the range is the
    ** SITE RETPD one, which fits the two bytes DALRETPD carries. */
    if (sess->alloc.retpd > 0) {
        tu_list[idx] = &tu[idx];
        tu_put_num(&tu[idx], 0x0023, 2, sess->alloc.retpd);  /* DALRETPD */
        idx++;
    }

    /* End of list */
    tu_list[idx] = (void *)0x80000000;

    /* Mark last real entry with high bit */
    {
        unsigned long last = (unsigned long)tu_list[idx - 1];
        tu_list[idx - 1] = (void *)(last | 0x80000000);
    }
    tu_list[idx] = 0;

    /* Issue SVC 99 */
    rb.len = 20;
    rb.verb = 0x01;     /* S99VRBAL = ALLOCATE */
    /* S99NOCNV, and S99NOMNT so a volume that is not mounted FAILS here
    ** instead of asking the operator to mount it and waiting for an answer
    ** that may never come (IEF238D). */
    rb.flag1 = 0x40 | 0x20;
    rb.txtptr = tu_list;

    err = __svc99(&rb);
    if (err) {
        ftpd_log(LOG_ERROR, "%s: SVC99 alloc failed for %s, rc=%d err=%d",
                 __func__, dsn, err, rb.error);
        return -1;
    }

    /* Return allocated DDNAME */
    memcpy(ddout, tu[0].parm1, 8);
    ddout[8] = '\0';

    return 0;
}

/* --------------------------------------------------------------------
** Scratch a data set a failed transfer created.
**
** Runs under the session's identity: the data set belongs to the logged-in
** user and the STC identity is least-privilege by design, so IDCAMS under
** it would be refused.  The caller must have closed the transfer's FILE
** first -- see the header.
**
** Sends no reply.  The caller is in the middle of composing one, and what
** it has to tell the client is why the transfer failed, not what became of
** the wreckage; that goes to the operator.
**
** No try() of its own, and it does not need one from either caller.  On the
** normal path it runs inside the try()-wrapped command dispatch, so an ABEND
** in IDCAMS with the identity window open reaches ftpd_session_recover(),
** whose first two steps are exactly the repair: put the STC identity back,
** then release the window's ENQ.  On the ABEND path the session loop wraps
** it and repairs the same two things itself.
** ----------------------------------------------------------------- */
int
ftpd_mvs_scratch(ftpd_session_t *sess, const char *dsn)
{
    int  cc = 0;
    int  rc;

    if (!dsn || !dsn[0])
        return -1;

    rc = delete_on_dd(sess, dsn, "", &cc, NULL);
    if (rc != 0) {
        ftpd_log_wto("FTPD073W COULD NOT SCRATCH %s, NOT ALLOCATED", dsn);
        return rc;
    }
    rc = cc;

    if (rc != 0)
        ftpd_log_wto("FTPD073W COULD NOT SCRATCH %s, IDCAMS RC=%d", dsn, rc);
    else
        ftpd_log_wto("FTPD074I SCRATCHED %s AFTER A FAILED TRANSFER", dsn);

    return rc;
}

/* --------------------------------------------------------------------
** STOR and APPE under the lock of the data set 'dsn': everything from the
** first question whether it exists to the reply, a scratch after a failure
** included.  'dsn' and 'member' are the argument 'arg' taken apart and
** authorized, see mvs_store().
**
** One body for both: they differ in what happens to a data set that already
** holds records.  STOR replaces them ("wb").  APPE keeps them and adds to the
** end ("ab"), which only a sequential data set can do -- BPAM cannot extend a
** member in place, so APPE to an existing member answers 550 and touches
** nothing (appending to a member waits for libc370#204).  A data set or member
** that does not exist yet is created by either command.
** ----------------------------------------------------------------- */
static int
store_locked(ftpd_session_t *sess, const char *arg, const char *dsn,
             const char *member, int append)
{
    const char *verb = append ? "APPE" : "STOR";
    char fname[FTPD_MAX_DSN_LEN + FTPD_MAX_MBR_LEN + 4];
    char ddfile[FTPD_MAX_MBR_LEN + 16];
    FILE *fp;
    LOCWORK lw;
    int ds_exists;
    int allocated_new;
    int rc;
    long total;
    char netbuf[FTPD_DATA_BUF_SIZE];
    char recbuf[32768];
    int recpos;
    int nread;
    int is_fixed;
    int io_err = 0;             /* uncorrectable write error on the data set */
    int io_errno = 0;           /* errno as of that error, before fclose()   */
    int cut_off = 0;            /* the data connection ended with an error
                                ** or FTPD is stopping: not the whole file  */
    int maxdata = 0;            /* TYPE A: data bytes one record holds       */
    long over = 0;              /* TYPE A: bytes of this line past maxdata   */
    long cut = 0;               /* TYPE A: lines cut to fit a record         */
    int too_long = 0;           /* TYPE A: a line did not fit, no TRUNCATE   */
    const char *mode;
    ftpd_ret_date_t until;

    allocated_new = 0;

    /* Check if dataset exists */
    memset(&lw, 0, sizeof(lw));
    ds_exists = (__locate(dsn, &lw) == 0);

    if (!ds_exists && member[0]) {
        ftpd_session_reply(sess, FTP_550,
            "%s(%s) requests a nonexistent partitioned data set. "
            "Use MKD command to create it.", dsn, member);
        return 0;
    }

    /* APPE has nothing to append to in a PDS.  Refuse before anything is
    ** allocated or opened, so the member cannot be touched whatever an "ab"
    ** open of a member would do in the libc370 at hand.  A member that is not
    ** there yet is created as STOR creates it. */
    rc = 0;
    if (append && ds_exists && member[0])
        rc = member_exists(sess, dsn, member);
    if (rc == S99_DENIED) {
        denied_reply(sess, dsn);
        return 0;
    }
    if (rc == 1) {
        ftpd_log(LOG_INFO, "APPE: %s(%s) exists, refused", dsn, member);
        ftpd_session_reply(sess, FTP_550,
            "APPE cannot append to the existing member %s(%s): appending "
            "to a PDS member is not supported, the member is unchanged. "
            "Use STOR to replace it.", dsn, member);
        return 0;
    }

    /* ...and a PDS named without a member has no end to append to either. */
    if (append && ds_exists && !member[0] && ftpd_mvs_is_pds(dsn) == 1) {
        ftpd_session_reply(sess, FTP_550,
            "APPE needs a sequential data set or a new member: %s is a "
            "partitioned data set.", dsn);
        return 0;
    }

    /* The UPDATE check above covers writing; a new name needs more. */
    if (!ds_exists && check_create_access(sess, dsn) != 0)
        return 0;

    if (member[0])
        snprintf(fname, sizeof(fname), "'%s(%s)'", dsn, member);
    else
        snprintf(fname, sizeof(fname), "'%s'", dsn);
    snprintf(sess->xfer_name, sizeof(sess->xfer_name), "%s", fname);

    /* "ab" only where there is something to extend: an existing sequential
    ** data set.  A new data set and a new member are written from the start,
    ** and the PDS member case was refused above. */
    mode = (append && ds_exists && !member[0]) ? "ab" : "wb";

    /* The order of what follows: nothing is created or opened for output
    ** before the data connection stands.  An OPEN for output empties what
    ** is there, so a STOR that ends in 425 must not have got that far (#516).
    ** The 125 goes ahead of the connection, a client in passive mode may
    ** connect only once it has it.
    **
    ** What would refuse an existing data set is asked ahead of the 125 as
    ** well, so a refusal stays a 550 of its own.  The DD is released again:
    ** it is not held while FTPD waits for the client, and the question is
    ** put once more at the OPEN. */
    if (ds_exists) {
        ftpd_acee_enter(sess);
        rc = alloc_for_open(sess, dsn, member[0] ? S99_SHR : S99_OLD,
                            mode[0] == 'a' ? S99_EXTEND : 0, 0,
                            RACF_ATTR_UPDATE, &until);
        ftpd_mvs_free_dd(sess);
        ftpd_acee_leave(sess);
        if (rc != 0) {
            open_failed_reply(sess, rc, verb, dsn, &until);
            return 0;
        }
    }

    ftpd_session_reply(sess, FTP_125, "%s data set %s",
                       append ? "Appending to" : "Storing",
                       member[0] ? arg : dsn);

    if (ftpd_data_open(sess) != 0) {
        ftpd_session_reply(sess, FTP_425,
                           "Cannot open data connection");
        return 0;
    }

    /* From here on a failure closes the data connection before the reply. */

    /* Step 1: If dataset doesn't exist, create it via __dsalcf():
    ** SVC 99 allocation, then __dsfree() to release the DD.  Step 2
    ** allocates it again like any other, and OPEN reads the DCB back from
    ** the new DSCB on DASD.
    **
    ** The space quantities are the session's, with no fallback behind them.
    ** They start at DEFPRIMARY/DEFSECONDARY/DEFSPACETYPE and are range
    ** checked there and in SITE, so what arrives here was asked for -- the
    ** fallbacks this used to carry substituted 100/50 for any value atoi()
    ** turned into 0, which is how "SITE PRIMARY=abc" silently allocated
    ** something nobody had requested (#100). */
    if (!ds_exists) {
        char opts[256];
        char spc[16];
        char ddname[9];
        int  n;

        n = snprintf(opts, sizeof(opts),
            "DSN=%s;DISP=(NEW,CATLG,DELETE);DSORG=PS;RECFM=%s;"
            "LRECL=%d;BLKSIZE=%d;SPACE=%s(%d,%d)",
            dsn,
            sess->alloc.recfm,
            sess->alloc.lrecl,
            sess->alloc.blksize,
            space_operand(sess, spc, sizeof(spc)),
            sess->alloc.primary,
            sess->alloc.secondary);

        /* Placement, when there is any to state.  Empty means "let the
        ** system choose", which is what every allocation did before #133 --
        ** DEFUNIT and DEFVOLUME were stored, printed by the CONFIG command
        ** and read by nobody, so a client's SITE UNIT=/VOLUME= went the same
        ** way.  __dsalc() understands both keywords (@@dsalc.c). */
        if (n > 0 && n < (int)sizeof(opts) && sess->alloc.unit[0])
            n += snprintf(opts + n, sizeof(opts) - n, ";UNIT=%s",
                          sess->alloc.unit);
        if (n > 0 && n < (int)sizeof(opts) && sess->alloc.volume[0])
            snprintf(opts + n, sizeof(opts) - n, ";VOLSER=%s",
                     sess->alloc.volume);

        ftpd_log(LOG_INFO, "%s: __dsalcf opts='%s'", verb, opts);

        /* Allocate under the logged-in user's security environment, not
        ** the STC identity — the OPEN below runs under the same ACEE.
        ** Running SVC 99 under FTPD would authorize against the STC, then
        ** OPEN under the user ACEE would ABEND S130.
        **
        ** NOTE (ABEND-recovery residual): this __dsalcf/__dsfree pair
        ** completes before anything tracks the DD, so an ABEND in this
        ** narrow window is NOT caught by recovery.  It would leak the DD
        ** and, because DISP=(NEW,CATLG,DELETE) catalogs on normal
        ** disposition, leave an empty catalogued dataset behind.  The
        ** window is a few instructions (two SVC 99 calls) and is not
        ** instrumented; total_recover in the operator log makes any such
        ** accumulation observable. */
        ftpd_acee_enter(sess);
        rc = __dsalcf(ddname, "%s", opts);
        if (rc == 0)
            __dsfree(ddname);   /* release DD — step 2 allocates its own */
        ftpd_acee_leave(sess);

        if (rc != 0) {
            ftpd_log(LOG_ERROR, "%s: __dsalcf failed rc=%d", verb, rc);
            ftpd_data_close(sess);
            ftpd_session_reply(sess, FTP_550,
                "Cannot allocate dataset %s", dsn);
            return 0;
        }
        allocated_new = 1;
    }

    /* Step 2: allocate the data set and open it by its DD name, see
    ** alloc_for_open().  SHR for a member, OLD otherwise.
    **
    ** RLSE on a data set THIS STOR created, and only then (#128).
    **
    ** FTP tells the server no size at STOR time and FTPD implements no ALLO,
    ** so the allocation above is a guess that has to be generous enough for
    ** the largest upload the site expects -- and without RLSE every small
    ** upload then keeps that whole guess.  Releasing the unused extent at
    ** CLOSE is what makes a generous DEFPRIMARY affordable.
    **
    ** Not for a data set that already existed: its size is somebody's
    ** decision, and silently shrinking it to whatever this transfer happened
    ** to contain is not FTPD's call to make.
    **
    ** SITE RETPD goes on the same DD, see alloc_existing().
    **
    ** A data set under a retention period is refused here, before the OPEN,
    ** for STOR and APPE alike (#198).  One created above has no expiration
    ** date yet, OPEN writes it.  So a retained data set is never one of this
    ** command's, and is not scratched.
    **
    ** The DD is allocated, asked and opened in one identity window. */
    fp = NULL;
    ftpd_acee_enter(sess);
    rc = alloc_for_open(sess, dsn, member[0] ? S99_SHR : S99_OLD,
                        (allocated_new ? S99_RLSE : 0)
                            | (mode[0] == 'a' ? S99_EXTEND : 0),
                        allocated_new ? sess->alloc.retpd : 0,
                        RACF_ATTR_UPDATE, &until);
    if (rc == 0) {
        if (member[0])
            snprintf(ddfile, sizeof(ddfile), "DD:%s(%s)", sess->cur_dd,
                     member);
        else
            snprintf(ddfile, sizeof(ddfile), "DD:%s", sess->cur_dd);

        ftpd_log(LOG_INFO, "%s: fopen('%s', '%s') for %s new=%d", verb,
                 ddfile, mode, fname, allocated_new);

        /* under the user's security environment, as the allocation is */
        fp = fopen(ddfile, mode);
    }
    ftpd_acee_leave(sess);

    if (fp == NULL) {
        ftpd_mvs_free_dd(sess);
        ftpd_data_close(sess);
        /* What this command created is not left behind, empty.  A data set
        ** that is retained here is not that one, which has no expiration
        ** date yet: somebody else's, it stays. */
        if (allocated_new && rc != S99_RETAINED) {
            ftpd_mvs_scratch(sess, dsn);
            ftpd_session_reply(sess, FTP_550,
                "Cannot allocate dataset %s", dsn);
        } else {
            open_failed_reply(sess, rc, verb, dsn, &until);
        }
        return 0;
    }

    track_file(sess, fp);

    /* And, when this STOR created the data set, name it so recovery can
    ** scratch it.  DISP=(NEW,CATLG,DELETE) above already says what should
    ** become of it on an abnormal end -- but the DD carrying that
    ** disposition was freed before the open, so nothing ever performs it.
    ** The partial data set stays catalogued, and every retry then finds
    ** ds_exists, skips the allocation entirely and fails identically, which
    ** is what an x37 looks like from a client that is only trying again
    ** (#129).
    **
    ** Set only here, after the open: an ABEND in the OPEN of a data set this
    ** command created leaves it cataloged and empty, and recovery releases
    ** the DD only. */
    if (allocated_new) {
        strncpy(sess->cur_new_dsn, dsn, sizeof(sess->cur_new_dsn) - 1);
        sess->cur_new_dsn[sizeof(sess->cur_new_dsn) - 1] = '\0';
    }

#ifdef FTPD_DEBUG_ABEND
    /* SITE ABEND=SCRATCH: ABEND with cur_new_dsn set, outside any window, so
    ** that the session loop scratches the data set this STOR created. */
    if (sess->debug_abend_stor) {
        sess->debug_abend_stor = 0;
        ftpd_log_wto("FTPD072W DEBUG ABEND=SCRATCH FIRING MID-STOR SOCKET=%d",
                     sess->ctrl_sock);
        __asm__ __volatile__("MVI   0,0" : : : "memory"); /* force S0C4 */
    }
#endif

    total = 0;
    recpos = 0;
    is_fixed = (fp->recfm & _FILE_RECFM_TYPE) == _FILE_RECFM_F;

    ftpd_log(LOG_INFO, "%s: dsn=%s type=%c lrecl=%d blksize=%d recfm=0x%02X",
             verb, dsn, sess->type == XFER_TYPE_I ? 'I' :
                  sess->type == XFER_TYPE_A ? 'A' : 'E',
             fp->lrecl, fp->blksize, fp->recfm);

    if (sess->type != XFER_TYPE_A) {
        /* ---------------------------------------------------------------
        ** TYPE I and TYPE E: the bytes go to the data set as they come.
        ** Binary mode: exact mvsMF dsapi.c pattern (lines 1013-1054).
        ** Accumulate into eff_lrecl-sized records, fwrite+fflush each.
        ** recv directly into record_buffer, limited to space remaining.
        ** --------------------------------------------------------------- */
        int is_undefined =
            (fp->recfm & _FILE_RECFM_TYPE) == _FILE_RECFM_U;
        const char *kind = sess->type == XFER_TYPE_I ? "BIN" : "EBC";
        size_t eff_lrecl = stor_eff_lrecl(fp);
        char *record_buffer = NULL;
        size_t record_pos = 0;
        int recnum = 0;

        if (eff_lrecl > 0)
            record_buffer = calloc(1, eff_lrecl);

        /* Nothing can be stored, so no way on from here may end in a 250:
        ** the client would delete its copy (#512). */
        if (!record_buffer) {
            sess->cur_new_dsn[0] = '\0';
            store_close(sess, fp, member[0] != '\0');
            ftpd_data_close(sess);
            if (allocated_new)
                ftpd_mvs_scratch(sess, dsn);
            ftpd_session_reply(sess, FTP_550, eff_lrecl == 0 ?
                "Dataset has zero record length" :
                "Memory allocation failed");
            return 0;
        }

        ftpd_log(LOG_INFO,
                 "%s %s: start eff_lrecl=%lu recfm=0x%02X%s",
                 verb, kind, (unsigned long)eff_lrecl, fp->recfm,
                 is_undefined ? " (U)" : "");

        /* Recv directly into record_buffer, limited to space left */
        while (1) {
            size_t space = eff_lrecl - record_pos;
            int n = ftpd_data_recv(sess,
                        record_buffer + record_pos, (int)space);
            if (n < 0) cut_off = 1;
            if (n <= 0) break;

            total += n;
            record_pos += n;

            if (record_pos >= eff_lrecl) {
                if (stor_put(record_buffer, record_pos, fp, &io_errno) != 0) {
                    io_err = 1;
                    break;
                }
                record_pos = 0;
                recnum++;
            }
        }

        /* Final partial record: pad with 0x00 (skip for RECFM=U) */
        if (!io_err && !cut_off && record_pos > 0) {
            if (!is_undefined) {
                memset(record_buffer + record_pos, 0x00,
                       eff_lrecl - record_pos);
                record_pos = eff_lrecl;
            }
            if (stor_put(record_buffer, record_pos, fp, &io_errno) != 0)
                io_err = 1;
            else
                recnum++;
        }

        free(record_buffer);

        ftpd_log(LOG_INFO,
                 "%s %s: done total=%ld records=%d eff_lrecl=%lu",
                 verb, kind, total, recnum, (unsigned long)eff_lrecl);
    }
    else {
        /* ---------------------------------------------------------------
        ** ASCII mode: buffer until CRLF, translate, write records.
        ** --------------------------------------------------------------- */
        /* A line is one record.  One longer than the record holds used to
        ** be cut without a word and answered 250; now it fails the transfer,
        ** or -- with SITE TRUNCATE, as on z/OS -- is cut and the 250 says so
        ** (#207).  recbuf only ever holds maxdata bytes of a line; the rest
        ** is counted in `over`.  A data set with no usable length keeps the
        ** old limit of the buffer. */
        maxdata = ftpd_rec_maxdata(
            (fp->recfm & _FILE_RECFM_TYPE) == _FILE_RECFM_V ?
                ((fp->recfm & _FILE_RECFM_S) ? FTPD_REC_VS : FTPD_REC_V) :
            (fp->recfm & _FILE_RECFM_TYPE) == _FILE_RECFM_U ? FTPD_REC_U :
                                                              FTPD_REC_F,
            fp->lrecl, fp->blksize, (int)sizeof(recbuf) - 1);
        if (maxdata < 0)
            maxdata = (int)sizeof(recbuf) - 1;

        while ((nread = ftpd_data_recv(sess, netbuf, sizeof(netbuf))) > 0) {
            int i;
            total += nread;

            for (i = 0; i < nread; i++) {
                if (netbuf[i] == ASCII_CR) {
                    continue;   /* Skip CR, LF triggers record write */
                }
                if (netbuf[i] == ASCII_LF) {
                    if (over > 0) {
                        if (!sess->truncate) {
                            too_long = 1;
                            io_err = 1;
                            break;
                        }
                        cut++;
                        over = 0;
                    }

                    /* End of record — translate ASCII→EBCDIC (CP037) */
                    ftpd_xlat_mvs_a2e((unsigned char *)recbuf, recpos);

                    /* Pad FB records with EBCDIC blanks */
                    if (is_fixed && fp->lrecl > 0) {
                        while (recpos < fp->lrecl)
                            recbuf[recpos++] = ' ';  /* EBCDIC blank */
                        if (stor_put(recbuf, fp->lrecl, fp, &io_errno) != 0)
                            io_err = 1;
                    } else {
                        /* fwrite() of zero bytes writes no record, so an
                        ** empty line vanished from V and U data sets (#185).
                        ** It is stored as a record of one blank, which RETR
                        ** trims back to an empty line. */
                        if (recpos == 0)
                            recbuf[recpos++] = ' ';
                        if (stor_put(recbuf, recpos, fp, &io_errno) != 0)
                            io_err = 1;
                    }
                    recpos = 0;
                    if (io_err)
                        break;
                    continue;
                }
                if (recpos < maxdata)
                    recbuf[recpos++] = netbuf[i];
                else
                    over++;
            }

            if (io_err)
                break;
        }
        if (nread < 0)
            cut_off = 1;

        /* The last line may end without a line end, and be too long too */
        if (!io_err && !cut_off && over > 0) {
            if (!sess->truncate) {
                too_long = 1;
                io_err = 1;
            } else {
                cut++;
            }
        }

        /* Flush any remaining partial record */
        if (!io_err && !cut_off && recpos > 0) {
            ftpd_xlat_mvs_a2e((unsigned char *)recbuf, recpos);
            if (is_fixed && fp->lrecl > 0) {
                while (recpos < fp->lrecl)
                    recbuf[recpos++] = ' ';  /* EBCDIC blank */
            }
            if (stor_put(recbuf, recpos, fp, &io_errno) != 0)
                io_err = 1;
        }
    }

    ftpd_log(LOG_INFO, "%s: %s %s", verb,
             too_long ? "record too long for" :
             io_err ? "write error on" :
             cut_off ? "incomplete transfer to" : "closing", fname);

    /* Stop promising a scratch here.  Past this point an ABEND in the final
    ** flush or CLOSE leaves fopen's DD allocated until recovery has run
    ** __fabandon(), and scratching a data set under a DD that still holds
    ** its ENQ would mean opening an identity window while holding a data set
    ** ENQ, which ftpd#aut.h forbids for deadlock freedom.  So a data set
    ** this STOR created is not scratched when the close itself ABENDs. */
    sess->cur_new_dsn[0] = '\0';

    /* stor_put() flushed every record, so this normally has nothing left to
    ** do -- but fclose() would flush and CLOSE anyway, and once it has run
    ** the FILE is freed and ferror() can no longer be asked.  Flush here
    ** instead, while there is still someone to ask. */
    fflush(fp);
    if (ferror(fp)) {
        /* Only the final flush's own errno is new here -- an error the loop
        ** already reported carries the errno stor_put() saved at the time,
        ** and that is the one worth keeping. */
        if (!io_err)
            io_errno = errno;
        io_err = 1;
    }

    /* ...and fclose() can still fail on its own.  The flush hands records to
    ** QSAM, which writes a block when it fills, so a partial last block --
    ** and with it a whole member smaller than one block -- reaches DASD
    ** inside CLOSE, and an x37 there is reported by fclose() alone (EOF,
    ** ENOSPC).  A STOR into a full PDS answered 250 for a member that was
    ** never stored.  Read errno before ftpd_data_close() issues services of
    ** its own.
    **
    ** cur_file stays set across the flush and the CLOSE, and is cleared the
    ** moment fclose() returns -- not before it.  A CLOSE that ABENDs does not
    ** return: SB14 for a PDS directory with no room for the member (STOW
    ** inside CLOSE), and fclose() leaves the DCB open and fopen's DD
    ** allocated.  Recovery reaches them only through cur_file, and with it
    ** cleared first the DD stayed allocated to the old data set name for the
    ** life of the address space: a rename of the full PDS followed by an MKD
    ** of the old name was refused, and the shutdown ended with SA0A (#223,
    ** #194).  Clearing right after the return keeps what the early clear was
    ** for: once fclose() has freed the FILE, a later ABEND (in
    ** ftpd_data_close(), the reply) must not close it a second time. */
    rc = store_close(sess, fp, member[0] != '\0');
    if (rc != 0) {
        if (!io_err)
            io_errno = errno;
        io_err = 1;
    }
    ftpd_data_close(sess);

    sess->xfer_count++;

    /* An incomplete data set on DASD must not be reported as a stored one:
    ** the client is the only party that still holds the whole file, and it
    ** will delete its copy on a 250. */
    if (io_err) {
        if (too_long)
            ftpd_log(LOG_ERROR,
                     "%s: a line is longer than the %d data bytes of one "
                     "record of %s after %ld bytes received", verb, maxdata,
                     fname, total);
        else
            ftpd_log(LOG_ERROR,
                     "%s: write error on %s after %ld bytes received "
                     "(errno=%d)", verb, fname, total, io_errno);

        /* A data set this STOR created and could not fill is removed.
        ** DISP=(NEW,CATLG,DELETE) already declares that, but the DD
        ** carrying the disposition is freed before the transfer starts, so
        ** nothing performs it -- and a data set left catalogued makes the
        ** next attempt skip the allocation and fail identically, whatever
        ** the client asks for with SITE (#127).  Safe here because fclose()
        ** above has released the DCB and fopen's DD: ftpd#aut.h forbids
        ** opening an identity window while a data set ENQ is held. */
        if (allocated_new)
            ftpd_mvs_scratch(sess, dsn);

        /* Out of space is permanent, and saying so is the whole point.
        ** RFC 959 reads 4xx as "transient, the client is encouraged to try
        ** again", and a conforming client does -- into a data set that is
        ** still exactly as small as the one that just failed.  552 is the
        ** code RFC 959 defines for an exceeded storage allocation.
        **
        ** ENOSPC only started arriving here with libc370 1.0.6 (#176): the
        ** x37 used to be an ABEND, caught by the ESTAE, and answered 552 by
        ** ftpd_session_recover() instead.  The exit libc370 now plants means
        ** the condition arrives as an ordinary failed write, so without this
        ** split the same upload would go back to answering 451 -- the reply
        ** #129 removed, for the reason #129 gave (#135).
        **
        ** The 552 says nothing about a byte count on purpose: total counts
        ** what arrived from the client, not what reached DASD. */
        if (too_long)
            ftpd_session_reply(sess, FTP_451,
                               "File transfer failed. File contains records "
                               "that are longer than the LRECL (%d data "
                               "bytes). Use SITE TRUNCATE to cut them; the "
                               "data set is incomplete.", maxdata);
        else if (io_errno == ENOSPC)
            ftpd_session_reply(sess, FTP_552,
                               "Requested file action aborted: out of space "
                               "on the data set. Allocate more space with "
                               "SITE PRIMARY/SECONDARY and CYLINDERS, or ask "
                               "the administrator to raise DEFPRIMARY.");
        else
            ftpd_session_reply(sess, FTP_451,
                               "Write error on data set after %ld bytes "
                               "received: the data set is incomplete.", total);
        return 0;
    }

    /* The client did not get to send all of it (#464).  Same clean-up as for
    ** a write error: what this STOR created goes, what was there before is
    ** named as incomplete. */
    if (cut_off) {
        const char *left = "is incomplete";

        if (allocated_new && ftpd_mvs_scratch(sess, dsn) == 0)
            left = "was not kept";

        ftpd_log(LOG_ERROR, "%s: %s after %ld bytes received, %s %s", verb,
                 ftpd_data_why(sess), total, fname, left);
        ftpd_session_reply(sess, FTP_426,
                           "Transfer aborted, %s: %s %s.",
                           ftpd_data_why(sess), fname, left);
        return 0;
    }

    if (cut > 0) {
        ftpd_log(LOG_WARN, "%s: %ld line(s) cut to %d data bytes in %s",
                 verb, cut, maxdata, fname);
        ftpd_session_reply(sess, FTP_250,
                           "Transfer completed successfully "
                           "(data was truncated).");
        return 0;
    }

    ftpd_session_reply(sess, FTP_250,
                       "Transfer completed successfully.");
    return 0;
}

/* --------------------------------------------------------------------
** STOR and APPE: one upload at a time into a data set, whether it is a PDS
** or a sequential one (ftpd#520, ftpd#526).  A second one waits up to 10
** seconds and is then answered 450 with nothing changed.
**
** The lock covers the wait for the data connection as well, so that the 125
** promises what the lock already holds.
** ----------------------------------------------------------------- */
static int
mvs_store(ftpd_session_t *sess, const char *arg, int append)
{
    char dsn[FTPD_MAX_DSN_LEN + 2];
    char member[FTPD_MAX_MBR_LEN + 1];
    int rc;

    if (!arg || !arg[0]) {
        ftpd_session_reply(sess, FTP_501, "Missing dataset name");
        return 0;
    }

    rc = resolve_dsn(sess, arg, dsn, sizeof(dsn), 0);
    if (rc != 0) {
        dsn_error(sess, arg, dsn, rc);
        return 0;
    }

    split_member(dsn, member, sizeof(member));

    /* RACF access check */
    if (check_dataset_access(sess, dsn, RACF_ATTR_UPDATE) != 0)
        return 0;

    if (lock_dataset(sess, dsn) != 0)
        return 0;

    rc = store_locked(sess, arg, dsn, member, append);
    ftpd_lck_release(sess);

    return rc;
}

int
ftpd_mvs_stor(ftpd_session_t *sess, const char *arg)
{
    return mvs_store(sess, arg, 0);
}

/* --------------------------------------------------------------------
** APPE — append to dataset (create if not exists)
** ----------------------------------------------------------------- */
int
ftpd_mvs_appe(ftpd_session_t *sess, const char *arg)
{
    return mvs_store(sess, arg, 1);
}

/* --------------------------------------------------------------------
** DELE — delete dataset or PDS member
** ----------------------------------------------------------------- */
int
ftpd_mvs_dele(ftpd_session_t *sess, const char *arg)
{
    char dsn[FTPD_MAX_DSN_LEN + 2];
    char member[FTPD_MAX_MBR_LEN + 1];
    LOCWORK lw;
    ftpd_ret_date_t until;
    int rc;
    int cc = 0;

    if (!arg || !arg[0]) {
        ftpd_session_reply(sess, FTP_501, "Missing dataset name");
        return 0;
    }

    rc = resolve_dsn(sess, arg, dsn, sizeof(dsn), 0);
    if (rc != 0) {
        dsn_error(sess, arg, dsn, rc);
        return 0;
    }

    split_member(dsn, member, sizeof(member));

    /* RACF access check */
    if (check_dataset_access(sess, dsn, RACF_ATTR_ALTER) != 0)
        return 0;

    /* Verify existence */
    memset(&lw, 0, sizeof(lw));
    rc = __locate(dsn, &lw);
    if (rc != 0) {
        ftpd_session_reply(sess, FTP_550,
            "DELE fails: %s does not exist.", dsn);
        return 0;
    }

    /* A member goes out of a directory an upload may be writing, so it takes
    ** the lock.  A whole data set does not.  Once an upload has it open,
    ** the allocation here is refused (550).  Before that, while the upload
    ** waits for its data connection with nothing allocated, DELE, RMD and a
    ** rename go through, and the upload then ends in 550.  No 250 is wrong
    ** either way. */
    if (member[0] && lock_dataset(sess, dsn) != 0)
        return 0;

    rc = delete_on_dd(sess, dsn, member, &cc, &until);
    ftpd_lck_release(sess);
    if (rc == S99_RETAINED) {
        retained_reply(sess, "DELE", dsn, &until);
        return 0;
    }
    if (refused_reply(sess, rc, dsn))
        return 0;
    if (rc != 0) {
        ftpd_session_reply(sess, FTP_550,
            "DELE fails: %s could not be allocated, it may be in use.", dsn);
        return 0;
    }
    if (cc != 0) {
        ftpd_session_reply(sess, FTP_550,
            "DELE fails: %s could not be deleted -- %s (IDCAMS rc=%d).",
            dsn, idcams_reason(cc), cc);
        return 0;
    }

    if (member[0])
        ftpd_session_reply(sess, FTP_250,
            "%s(%s) deleted.", dsn, member);
    else
        ftpd_session_reply(sess, FTP_250,
            "%s deleted.", dsn);

    return 0;
}

/* --------------------------------------------------------------------
** MKD — create a new PDS
** ----------------------------------------------------------------- */
int
ftpd_mvs_mkd(ftpd_session_t *sess, const char *arg)
{
    char dsn[FTPD_MAX_DSN_LEN + 2];
    char ddname[9];
    LOCWORK lw;
    int rc;

    if (!arg || !arg[0]) {
        ftpd_session_reply(sess, FTP_501, "Missing dataset name");
        return 0;
    }

    if (resolve_whole_dsn(sess, arg, dsn, sizeof(dsn)) != 0)
        return 0;

    /* Check if it already exists */
    memset(&lw, 0, sizeof(lw));
    if (__locate(dsn, &lw) == 0) {
        /* Say so only to someone who may have the data set. */
        if (check_dataset_access(sess, dsn, RACF_ATTR_ALTER) != 0)
            return 0;
        ftpd_session_reply(sess, FTP_550,
            "%s already exists.", dsn);
        return 0;
    }

    /* RACF access check */
    if (check_create_access(sess, dsn) != 0)
        return 0;

    ftpd_log(LOG_INFO, "MKD: %s directory=%d retpd=%d", dsn,
             sess->alloc.dirblks, sess->alloc.retpd);

    /* Allocate new PDS under user's security environment */
    ftpd_acee_enter(sess);
    rc = alloc_new_dataset(sess, dsn, 1, ddname);
    ftpd_acee_leave(sess);
    if (rc != 0) {
        ftpd_session_reply(sess, FTP_550,
            "Cannot create %s", dsn);
        return 0;
    }

    /* Unallocate — we just needed to create it */
    free_ddname(ddname);

    ftpd_session_reply(sess, FTP_257,
        "'%s' created.", dsn);

    return 0;
}

/* --------------------------------------------------------------------
** RMD — remove (scratch) a PDS
** ----------------------------------------------------------------- */
int
ftpd_mvs_rmd(ftpd_session_t *sess, const char *arg)
{
    char dsn[FTPD_MAX_DSN_LEN + 2];
    LOCWORK lw;
    int rc;
    int cc = 0;

    if (!arg || !arg[0]) {
        ftpd_session_reply(sess, FTP_501, "Missing dataset name");
        return 0;
    }

    if (resolve_whole_dsn(sess, arg, dsn, sizeof(dsn)) != 0)
        return 0;

    /* RACF access check */
    if (check_dataset_access(sess, dsn, RACF_ATTR_ALTER) != 0)
        return 0;

    /* Verify existence */
    memset(&lw, 0, sizeof(lw));
    if (__locate(dsn, &lw) != 0) {
        ftpd_session_reply(sess, FTP_550,
            "\"%s\" data set does not exist.", dsn);
        return 0;
    }

    rc = delete_on_dd(sess, dsn, "", &cc, NULL);
    if (rc == S99_NOVOL) {
        novol_reply(sess, dsn);
        return 0;
    }
    if (rc != 0) {
        ftpd_session_reply(sess, FTP_550,
            "Cannot remove %s, it could not be allocated and may be in use.",
            dsn);
        return 0;
    }
    if (cc != 0) {
        ftpd_session_reply(sess, FTP_550,
            "Cannot remove %s -- %s (IDCAMS rc=%d).",
            dsn, idcams_reason(cc), cc);
        return 0;
    }

    ftpd_session_reply(sess, FTP_250, "%s deleted.", dsn);

    return 0;
}

/* --------------------------------------------------------------------
** RNFR — store rename source, verify existence
** ----------------------------------------------------------------- */
int
ftpd_mvs_rnfr(ftpd_session_t *sess, const char *arg)
{
    char dsn[FTPD_MAX_DSN_LEN + 2];
    char full[FTPD_MAX_DSN_LEN + 2];
    char member[FTPD_MAX_MBR_LEN + 1];
    LOCWORK lw;
    int rc;

    if (!arg || !arg[0]) {
        ftpd_session_reply(sess, FTP_501, "Missing dataset name");
        return 0;
    }

    rc = resolve_dsn(sess, arg, dsn, sizeof(dsn), 0);
    if (rc != 0) {
        dsn_error(sess, arg, dsn, rc);
        return 0;
    }

    /* Keep the name as given for RNTO, then work on the base name.  Every
    ** check below is about the data set or its directory, and neither
    ** __locate() nor a RAKF DATASET profile can be asked about DSN(MEMBER):
    ** LOCATE resolves the base name and ignores the member, and profiles are
    ** held under data set names (#92). */
    strncpy(full, dsn, sizeof(full) - 1);
    full[sizeof(full) - 1] = '\0';
    split_member(dsn, member, sizeof(member));

    /* RACF access check (ALTER needed for rename) */
    if (check_dataset_access(sess, dsn, RACF_ATTR_ALTER) != 0)
        return 0;

    /* Verify existence — of the data set, and of the member if one is named */
    memset(&lw, 0, sizeof(lw));
    if (__locate(dsn, &lw) != 0) {
        ftpd_session_reply(sess, FTP_550,
            "RNFR fails: %s does not exist.", dsn);
        return 0;
    }

    rc = member[0] ? member_exists(sess, dsn, member) : 1;
    if (refused_reply(sess, rc, dsn))
        return 0;
    if (rc != 1) {
        ftpd_session_reply(sess, FTP_550,
            "RNFR fails: %s(%s) does not exist.", dsn, member);
        return 0;
    }

    /* Store for RNTO */
    strncpy(sess->rnfr_path, full, sizeof(sess->rnfr_path) - 1);
    sess->rnfr_path[sizeof(sess->rnfr_path) - 1] = '\0';

    ftpd_session_reply(sess, FTP_350,
        "RNFR accepted. Please supply new name for RNTO.");

    return 0;
}

/* --------------------------------------------------------------------
** RNTO — rename dataset from rnfr_path to new name
** ----------------------------------------------------------------- */
int
ftpd_mvs_rnto(ftpd_session_t *sess, const char *arg)
{
    char dsn[FTPD_MAX_DSN_LEN + 2];
    char tmember[FTPD_MAX_MBR_LEN + 1];
    char src[FTPD_MAX_DSN_LEN + 2];
    char smember[FTPD_MAX_MBR_LEN + 1];
    LOCWORK lw;
    char vol[7] = "";
    enum ren_rc ren;
    ftpd_ret_date_t until;
    int arc;
    int rc;

    if (!sess->rnfr_path[0]) {
        ftpd_session_reply(sess, FTP_503,
            "RNFR not received.");
        return 0;
    }

    if (!arg || !arg[0]) {
        ftpd_session_reply(sess, FTP_501, "Missing dataset name");
        return 0;
    }

    rc = resolve_dsn(sess, arg, dsn, sizeof(dsn), 0);
    if (rc != 0) {
        dsn_error(sess, arg, dsn, rc);
        return 0;
    }

    strncpy(src, sess->rnfr_path, sizeof(src) - 1);
    src[sizeof(src) - 1] = '\0';
    split_member(src, smember, sizeof(smember));
    split_member(dsn, tmember, sizeof(tmember));

    /* A member and a data set are different kinds of thing: STOW renames a
    ** directory entry, a data set rename changes the VTOC and catalog, and
    ** neither turns one into the other.  Say which way round it was. */
    if ((smember[0] != '\0') != (tmember[0] != '\0')) {
        if (smember[0])
            ftpd_session_reply(sess, FTP_550,
                "Rename fails: cannot rename member %s(%s) to data set %s.",
                src, smember, dsn);
        else
            ftpd_session_reply(sess, FTP_550,
                "Rename fails: cannot rename data set %s to member %s(%s).",
                src, dsn, tmember);
        sess->rnfr_path[0] = '\0';
        return 0;
    }

    /* --- member -> member: STOW change, not IDCAMS --------------------- */
    if (smember[0]) {
        if (strcmp(src, dsn) != 0) {
            ftpd_session_reply(sess, FTP_550,
                "Rename fails: cannot move a member between data sets "
                "(%s -> %s).", src, dsn);
            sess->rnfr_path[0] = '\0';
            return 0;
        }

        if (check_dataset_access(sess, dsn, RACF_ATTR_ALTER) != 0) {
            sess->rnfr_path[0] = '\0';
            return 0;
        }

        /* __renmemv() allocates, opens, STOWs and closes the PDS, so it
        ** carries its own existence checks — rc 8 for a missing source and
        ** rc 4 for an occupied target are exactly the two answers __locate()
        ** could never give here (#92). */
        if (lock_dataset(sess, dsn) != 0) {
            sess->rnfr_path[0] = '\0';
            return 0;
        }
        arc = member_rename(sess, dsn, smember, tmember, &rc, &until);
        ftpd_lck_release(sess);
        if (arc == S99_RETAINED) {
            retained_reply(sess, "RNTO", dsn, &until);
            sess->rnfr_path[0] = '\0';
            return 0;
        }
        if (refused_reply(sess, arc, dsn)) {
            sess->rnfr_path[0] = '\0';
            return 0;
        }

        if (arc != 0) {
            memset(&lw, 0, sizeof(lw));
            if (__locate(dsn, &lw) != 0) {
                ftpd_session_reply(sess, FTP_550,
                    "Rename fails: %s does not exist.", dsn);
                sess->rnfr_path[0] = '\0';
                return 0;
            }
            rc = -1;    /* not allocated, nothing was renamed */
        }

        switch (rc) {
        case 0:
            ftpd_session_reply(sess, FTP_250, "%s(%s) renamed to %s(%s)",
                               dsn, smember, dsn, tmember);
            break;
        case 4:
            ftpd_session_reply(sess, FTP_550,
                "Rename fails: %s(%s) already exists.", dsn, tmember);
            break;
        case 8:
            ftpd_session_reply(sess, FTP_550,
                "Rename fails: %s(%s) does not exist.", dsn, smember);
            break;
        default:
            ftpd_log(LOG_ERROR, "%s: rename %s(%s) to %s(%s) rc=%d",
                     __func__, dsn, smember, dsn, tmember, rc);
            ftpd_session_reply(sess, FTP_550,
                "Rename of %s(%s) to %s(%s) failed.",
                dsn, smember, dsn, tmember);
            break;
        }

        sess->rnfr_path[0] = '\0';
        return 0;
    }

    /* --- data set -> data set: RENAME and the catalog ------------------ */

    /* Check target does not exist */
    memset(&lw, 0, sizeof(lw));
    if (__locate(dsn, &lw) == 0) {
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s already exists.", dsn);
        sess->rnfr_path[0] = '\0';
        return 0;
    }

    /* Authorize the TARGET name too.  RNFR already checked ALTER on the
    ** source; without this the new name is only ever checked by IDCAMS
    ** itself, i.e. by the RAKF check that runs under the address-space-wide
    ** ASXBSENV — the one identity FTPD cannot guarantee is its own while
    ** other sessions run (#64).  A denial clears the pending RNFR, like
    ** every other failure path here. */
    if (check_dataset_access(sess, dsn, RACF_ATTR_ALTER) != 0) {
        sess->rnfr_path[0] = '\0';
        return 0;
    }

    ftpd_acee_enter(sess);
    ren = rename_dataset(sess, src, dsn, vol);
    ftpd_acee_leave(sess);

    switch (ren) {
    case REN_OK:
        ftpd_session_reply(sess, FTP_250, "%s renamed to %s", src, dsn);
        break;
    case REN_OLD_LEFT:
        ftpd_session_reply(sess, FTP_250,
            "%s renamed to %s; %s is still cataloged.", src, dsn, src);
        break;
    case REN_ALIAS_LOST:
        ftpd_session_reply(sess, FTP_250,
            "%s renamed to %s; not every alias of it was kept.", src, dsn);
        break;
    case REN_NOLIST:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: the catalog entry of %s cannot be listed.", src);
        break;
    case REN_ISALIAS:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s is a catalog alias.", src);
        break;
    case REN_ALIASES:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s has more than %d aliases.", src, ALIAS_MAX);
        break;
    case REN_GENERATION:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s is a generation of a generation data group.",
            src);
        break;
    case REN_INGROUP:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s would be a generation of a generation data "
            "group.",
            dsn);
        break;
    case REN_NOGROUP:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: cannot tell whether %s would be a generation.",
            dsn);
        break;
    case REN_NOVOL:
        novol_reply(sess, src);
        break;
    case REN_NOALLOC:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s could not be allocated, it may be in use.", src);
        break;
    case REN_NOENT:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s does not exist.", src);
        break;
    case REN_NOTHERE:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s is not a data set on volume %s.", src, vol);
        break;
    case REN_VSAM:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s is a VSAM data set.", src);
        break;
    case REN_TOOMANY:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s is on too many volumes.", src);
        break;
    case REN_NOCAT:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s cannot be cataloged.", dsn);
        break;
    case REN_EXISTS:
        ftpd_session_reply(sess, FTP_550,
            "Rename fails: %s already exists on volume %s.", dsn, vol);
        break;
    case REN_PARTIAL:
        ftpd_session_reply(sess, FTP_550,
            "Rename of %s to %s failed part way; both names are cataloged.",
            src, dsn);
        break;
    default:
        ftpd_session_reply(sess, FTP_550,
            "Rename of %s to %s failed on volume %s.", src, dsn, vol);
        break;
    }

    sess->rnfr_path[0] = '\0';

    return 0;
}
