/*
** FTPD Catalog Level Search -- see ftpd#cat.h
**
** Names are compared byte by byte, in the order the catalog returns them.
** Nothing here assumes which characters a name is made of: a prefix is
** extended by every byte value that can still follow.
*/
#include <stddef.h>
#include <string.h>

#include "ftpd#cat.h"

/* The type byte of entry i of an answer, the name follows it. */
#define ENTRY(cat, off)     ((cat)->area + (off))

static int
cat_stopped(const ftpd_cat_t *cat)
{
    return cat->stop != NULL && cat->stop(cat->ctx) != 0;
}

/* One search.  used receives the length of the answer. */
static int
cat_ask(ftpd_cat_t *cat, const char *prefix, int len, int *used)
{
    unsigned reason = 0;
    int rc;

    *used = FTPD_CAT_HDRLEN;
    if (cat_stopped(cat))
        return FTPD_CAT_STOP;

    cat->area[0] = (FTPD_CAT_AREALEN >> 8) & 0xFF;
    cat->area[1] = FTPD_CAT_AREALEN & 0xFF;
    cat->area[2] = 0;
    cat->area[3] = 0;

    rc = cat->ask(cat->ctx, prefix, len, cat->area, &reason);
    if (rc == FTPD_CAT_NOENTRY)
        return FTPD_CAT_OK;

    if (rc == 0) {
        *used = (cat->area[2] << 8) | cat->area[3];
        /* never read behind the area */
        if (*used >= FTPD_CAT_HDRLEN && *used <= FTPD_CAT_AREALEN)
            return FTPD_CAT_OK;
        *used = FTPD_CAT_HDRLEN;
    }

    cat->rc = rc;
    cat->reason = reason;
    return FTPD_CAT_FAIL;
}

/* Hand over the entries of the answer that begin with prefix and whose byte
** behind the prefix sorts below limit.  limit 256 takes them all. */
static int
cat_emit(ftpd_cat_t *cat, const char *prefix, int len, int used, int limit)
{
    char name[FTPD_CAT_NAMELEN + 1];
    const unsigned char *e;
    int off;
    int n;

    for (off = FTPD_CAT_HDRLEN; off + FTPD_CAT_ENTLEN <= used;
         off += FTPD_CAT_ENTLEN) {
        e = ENTRY(cat, off);
        if (e[0] == FTPD_CAT_CATNAME)
            continue;
        if (memcmp(e + 1, prefix, len) != 0)
            continue;
        if (limit <= 0xFF && e[1 + len] >= limit)
            continue;

        if (cat_stopped(cat))
            return FTPD_CAT_STOP;

        for (n = FTPD_CAT_NAMELEN; n > 0 && e[n] == ' '; n--)
            ;
        memcpy(name, e + 1, n);
        name[n] = '\0';

        if (cat->entry(cat->ctx, e[0], name) != 0)
            return FTPD_CAT_STOP;
    }

    return FTPD_CAT_OK;
}

/* Hand over everything that begins with the len bytes of pfx.  pfx has room
** for FTPD_CAT_NAMELEN bytes; the bytes from len on are scratch. */
static int
cat_below(ftpd_cat_t *cat, char *pfx, int len)
{
    char last[FTPD_CAT_NAMELEN];
    const unsigned char *first = NULL;
    const unsigned char *e;
    int full = cat->full > 0 ? cat->full : FTPD_CAT_FULL;
    int entries = 0;
    int used;
    int off;
    int rc;
    int c;
    int k;
    int q;

    rc = cat_ask(cat, pfx, len, &used);
    if (rc != FTPD_CAT_OK)
        return rc;

    for (off = FTPD_CAT_HDRLEN; off + FTPD_CAT_ENTLEN <= used;
         off += FTPD_CAT_ENTLEN) {
        e = ENTRY(cat, off);
        if (e[0] == FTPD_CAT_CATNAME || memcmp(e + 1, pfx, len) != 0)
            continue;
        if (first == NULL)
            first = e + 1;
        memcpy(last, e + 1, FTPD_CAT_NAMELEN);
        entries++;
    }

    /* The second test is the length of a full answer, catalog name and
    ** entries: it holds even should the catalog name be listed twice. */
    if (first == NULL || len >= FTPD_CAT_NAMELEN ||
        (entries < full &&
         used < FTPD_CAT_HDRLEN + (full + 1) * FTPD_CAT_ENTLEN))
        return cat_emit(cat, pfx, len, used, 256);

    /* The answer is full, so there may be more.  How far do its first and
    ** last name agree?  Every name between them does too. */
    for (q = len; q < FTPD_CAT_NAMELEN; q++)
        if (first[q] != (unsigned char)last[q] || last[q] == ' ')
            break;

    if (q > len) {
        /* They share more than the prefix.  Nothing sorts in front of the
        ** shared part, so read below it, then what sorts behind it, from the
        ** longest prefix back to the one that was asked for. */
        memcpy(pfx + len, last + len, q - len);
        rc = cat_below(cat, pfx, q);
        for (k = q - 1; rc == FTPD_CAT_OK && k >= len; k--) {
            memcpy(pfx + len, last + len, k - len);
            for (c = (unsigned char)last[k] + 1;
                 rc == FTPD_CAT_OK && c <= 0xFF; c++) {
                pfx[k] = (char)c;
                rc = cat_below(cat, pfx, k + 1);
            }
        }
        return rc;
    }

    /* The names differ right behind the prefix.  The answer is sorted: what
    ** sorts below the last name's next byte is complete, everything from
    ** that byte on is asked for again. */
    rc = cat_emit(cat, pfx, len, used, (unsigned char)last[len]);
    for (c = (unsigned char)last[len]; rc == FTPD_CAT_OK && c <= 0xFF; c++) {
        pfx[len] = (char)c;
        rc = cat_below(cat, pfx, len + 1);
    }

    return rc;
}

int
ftpd_cat_walk(ftpd_cat_t *cat, const char *level)
{
    char pfx[FTPD_CAT_NAMELEN];
    size_t len = strlen(level);

    cat->rc = 0;
    cat->reason = 0;

    if (len == 0 || len >= FTPD_CAT_NAMELEN)
        return FTPD_CAT_OK;

    memcpy(pfx, level, len);
    pfx[len] = '.';

    return cat_below(cat, pfx, (int)len + 1);
}
