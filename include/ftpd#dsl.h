#ifndef FTPD_DSL_H
#define FTPD_DSL_H
/*
** FTPD Data Set List: the MVS side
**
** The catalog search behind ftpd_cat_walk() and the fields of one LIST line.
** Neither needs APF authorization, and neither opens a data set.
*/
#include <mvs/dslist.h>

/*
** One generic locate (SVC 26) for the names that begin with the len bytes at
** prefix; the ask callback of ftpd_cat_walk().  ctx is not used.  Returns
** the return code of the SVC, reason receives its reason bytes.
*/
int ftpd_dsl_ask(void *ctx, const char *prefix, int len, unsigned char *area,
                 unsigned *reason)                       asm("FTPDSLAS");

/*
** Fill ds with what LIST shows of the cataloged data set dsn: its first
** volume from the catalog, the rest from the DSCB.  A data set whose DSCB
** cannot be read keeps its name and volume and empty fields.
**
** Returns 0, or the LOCATE return code when the catalog gives no volume:
** 8 means the entry is gone.
*/
int ftpd_dsl_fill(const char *dsn, DSLIST *ds)           asm("FTPDSLFL");

#endif /* FTPD_DSL_H */
