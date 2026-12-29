/*
** FTPD Data Set List: the MVS side -- see ftpd#dsl.h
*/
#include <string.h>
#include <time.h>
#include <ext/time64.h>    /* timegm() */
#include <mvs/dscb.h>

#include "ftpd#cat.h"
#include "ftpd#dsl.h"

/* The catalog parameter list, IEZCTGPL in SYS1.AMODGEN. */
typedef struct {
    unsigned char   optn1;
    unsigned char   optn2;
    unsigned char   optn3;
    unsigned char   optn4;
    void            *ent;           /* CTGENT: the name              */
    void            *cat;           /* CTGCAT: a catalog, or NULL    */
    void            *wka;           /* CTGWKA: the answer            */
    unsigned char   dsorg[2];
    unsigned char   type;
    unsigned char   nofld;
    unsigned char   ddnm[4];        /* on return: feedback, reason   */
    void            *pswd;
    void            *field;
} CTGPL;

#define CTGNAME     0x04        /* optn1: CTGENT is a name            */
#define CTGGENLD    0x01        /* optn1: generic locate              */
#define CTGRCATN    0x20        /* optn2: return the catalog name     */
#define CTGSUPLT    0x10        /* optn3: super locate                */
#define CTGAM0      0x01        /* optn3: VSAM request                */

int
ftpd_dsl_ask(void *ctx, const char *prefix, int len, unsigned char *area,
             unsigned *reason)
{
    CTGPL pl;
    char name[1 + FTPD_CAT_NAMELEN];
    int rc;

    (void)ctx;

    if (len < 0 || len > FTPD_CAT_NAMELEN)
        len = FTPD_CAT_NAMELEN;

    /* The macro does not say how a generic name is passed.  A length byte
    ** and the name is what IDCAMS passes for LISTC LEVEL, and the answer --
    ** a halfword with the area size, one with the used length, then entries
    ** of a type byte and a 44 byte name, the catalog name first -- is what
    ** it gets back.  Both are observed on MVS 3.8j (#514). */
    name[0] = (char)len;
    memset(name + 1, ' ', FTPD_CAT_NAMELEN);
    memcpy(name + 1, prefix, len);

    memset(&pl, 0, sizeof(pl));
    pl.optn1 = CTGNAME | CTGGENLD;
    pl.optn2 = CTGRCATN;
    pl.optn3 = CTGSUPLT | CTGAM0;
    pl.ent = name;
    pl.wka = area;

    __asm__ __volatile__(
        "LR\t1,%1\n\t"
        "SVC\t26\n\t"
        "LR\t%0,15"
        : "=r" (rc)
        : "r" (&pl)
        : "0", "1", "14", "15", "memory");

    memcpy(reason, pl.ddnm, sizeof(*reason));

    return rc;
}

/* The DSCB fields are turned into text the way __listds() does it (libc370,
** @@listds.c), so that a LIST line reads as it did before. */
int
ftpd_dsl_fill(const char *dsn, DSLIST *ds)
{
    LOCWORK lw;
    DSCB dscb;
    DSCB dscb4;
    DSCB1 *dscb1 = &dscb.dscb1;
    struct tm tm;
    const char *p;
    unsigned short trk_per_cyl = 0;
    int rc;

    memset(ds, 0, sizeof(*ds));
    strncpy(ds->dsn, dsn, sizeof(ds->dsn) - 1);

    memset(&lw, 0, sizeof(lw));
    rc = __locate(ds->dsn, &lw);
    if (rc != 0)
        return rc;
    memcpy(ds->volser, lw.volser, sizeof(lw.volser));

    memset(&dscb, 0, sizeof(dscb));
    if (__dscbdv(ds->dsn, ds->volser, &dscb) != 0)
        return 0;       /* listed with name and volume */

    p = NULL;
    switch (dscb1->dsorg1 & 0x7F) {
    case DSGIS: p = "IS";   break;
    case DSGPS: p = "PS";   break;
    case DSGDA: p = "DA";   break;
    case DSGPO: p = "PO";   break;
    }
    if (dscb1->dsorg2 == ORGAM)
        p = "VS";
    if (p)
        strcpy(ds->dsorg, p);

    p = NULL;
    switch (dscb1->recfm & 0xC0) {
    case RECFF: p = "F";    break;
    case RECFV: p = "V";    break;
    case RECFU: p = "U";    break;
    }
    if (p) strcat(ds->recfm, p);
    if (dscb1->recfm & RECFB) strcat(ds->recfm, "B");
    if (dscb1->recfm & RECFS) strcat(ds->recfm, "S");
    if (dscb1->recfm & RECFA) strcat(ds->recfm, "A");
    if (dscb1->recfm & RECMC) strcat(ds->recfm, "M");

    ds->extents = dscb1->noepv;
    ds->lrecl   = dscb1->lrecl;
    ds->blksize = dscb1->blksz;
    ds->used_trks = (((unsigned)dscb1->lstar[0] << 8)
                  |  (unsigned)dscb1->lstar[1]) + 1;

    /* The device type from the tracks per cylinder of the format 4 DSCB.
    ** struct dscb4 includes key[44] but __dscbv() returns data only, so
    ** dstrk is at data offset 20. */
    memset(&dscb4, 0, sizeof(dscb4));
    if (__dscbv(ds->volser, &dscb4) == 0)
        trk_per_cyl = ((unsigned char)dscb4.work[20] << 8)
                    |  (unsigned char)dscb4.work[21];
    if (trk_per_cyl == 0)
        trk_per_cyl = 30;       /* 3350 */

    switch (trk_per_cyl) {
    case 30: strcpy(ds->dev, "3350"); break;
    case 12: strcpy(ds->dev, "3375"); break;
    case 19: strcpy(ds->dev, "3380"); break;
    case 15: strcpy(ds->dev, "3390"); break;
    default: strcpy(ds->dev, "3390"); break;
    }

    /* Last referenced.  A data set never referenced has day 0 of 1900,
    ** which __listds() shows as 2000/12/31. */
    ds->rfyear = 1900 + dscb1->refd[0];
    if (ds->rfyear < 1980)
        ds->rfyear += 100;
    ds->rfjday = *(unsigned short *)&dscb1->refd[1];
    memset(&tm, 0, sizeof(tm));
    tm.tm_year = ds->rfyear - 1900;
    tm.tm_mday = ds->rfjday;
    timegm(&tm);
    ds->rfmon = tm.tm_mon + 1;
    ds->rfday = tm.tm_mday;

    return 0;
}
