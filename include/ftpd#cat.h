#ifndef FTPD_CAT_H
#define FTPD_CAT_H
/*
** FTPD Catalog Level Search
**
** IDCAMS LISTC LEVEL answers at most 1453 entries and says nothing when
** there are more (#514).  The limit is not IDCAMS's: it takes the names of a
** level from one generic locate (SVC 26), and catalog management stops that
** answer after the catalog name and 1453 entries, with return code 0.  All
** entry types count, so a level with GDG bases, aliases or clusters in front
** of its data sets listed fewer than 1453 of them.
**
** The same search takes a prefix that ends anywhere in a name.  When an
** answer is full, this walk asks again for the prefix extended by one byte,
** until every answer fits.  Names come back in ascending order and each one
** once.
**
** The SVC is a callback.  This file is free of project and MVS headers, so a
** host test can link it with a catalog of its own (test/tstcat.c).
*/

#define FTPD_CAT_NAMELEN    44      /* a data set name, blank padded    */
#define FTPD_CAT_ENTLEN     45      /* an answer entry: type, name      */
#define FTPD_CAT_HDRLEN     4       /* area size and used length        */
#define FTPD_CAT_AREALEN    65535   /* what the size halfword can say   */
#define FTPD_CAT_FULL       1453    /* entries in a full answer         */

#define FTPD_CAT_CATNAME    '0'     /* entry that names the catalog     */
#define FTPD_CAT_NONVSAM    'A'     /* entry of a non-VSAM data set     */

/* A level with nothing below it, an unknown first qualifier included,
** answers 0 with the catalog name alone (measured on MVS 3.8j).  8 is the
** catalog's "not found" and is taken the same way.  Every other code is a
** failure: an alias to a catalog that cannot be opened answers 4. */
#define FTPD_CAT_NOENTRY    8

/* Results of ftpd_cat_walk(). */
#define FTPD_CAT_OK         0       /* every entry was handed over      */
#define FTPD_CAT_STOP       1       /* a callback ended the walk        */
#define FTPD_CAT_FAIL       (-1)    /* the search failed, see rc        */

typedef struct ftpd_cat {
    /* One generic search for the names that begin with the len bytes at
    ** prefix.  area has FTPD_CAT_AREALEN bytes, its first halfword holds
    ** that size.  Returns the return code of the search; reason receives
    ** what the service says about a failure. */
    int (*ask)(void *ctx, const char *prefix, int len, unsigned char *area,
               unsigned *reason);

    /* Nonzero ends the walk.  Asked before every search and before every
    ** entry.  May be NULL. */
    int (*stop)(void *ctx);

    /* One entry: its type and its name, without trailing blanks.  Nonzero
    ** ends the walk. */
    int (*entry)(void *ctx, int type, const char *name);

    void            *ctx;       /* handed to the callbacks              */
    unsigned char   *area;      /* work area, FTPD_CAT_AREALEN bytes    */
    int             full;       /* 0: FTPD_CAT_FULL; a test sets less   */

    int             rc;         /* FTPD_CAT_FAIL: return code of ask    */
    unsigned        reason;     /* FTPD_CAT_FAIL: its reason            */
} ftpd_cat_t;

/*
** Hand every catalog entry below level to the entry callback.
**
** level is a data set name prefix without a trailing dot; the entries are
** those whose name begins with level and a dot.  A level that is empty or
** leaves no room for the dot in 44 characters has none, and no search is
** made for it.
**
** The recursion is at most 43 deep, one level for each character a prefix
** grows by, with under 100 bytes of locals each.
**
** Returns FTPD_CAT_OK, FTPD_CAT_STOP or FTPD_CAT_FAIL.  After a failure
** entries may already have been handed over.
*/
int ftpd_cat_walk(ftpd_cat_t *cat, const char *level)    asm("FTPCATWK");

#endif /* FTPD_CAT_H */
