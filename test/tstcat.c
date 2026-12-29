/* TSTCAT.C
** Tests for ftpd_cat_walk() -- the catalog level search behind LIST and NLST
** (issue #514).
**
** The report: a level with more than 1453 entries listed 1453 of them and
** answered 226.  The search itself answers no more than that, with return
** code 0, so the walk has to ask again under longer prefixes.
**
** The catalog here answers as the measured one does: return code 0, the
** catalog name first, then at most FTPD_CAT_FULL entries of the prefix in
** ascending order.
**
** Free of project and MVS headers, so a DUAL test: native via `mbt test`,
** on MVS via `mbt test --mvs`.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ftpd#cat.h"
#include <mbtcheck.h>

#define MAXNAMES    3200
#define CATALOG     "UCAT.TEST"

struct entry {
    char type;
    char name[FTPD_CAT_NAMELEN];        /* blank padded */
};

/* The catalog, and what a walk over it saw. */
struct catalog {
    struct entry    *e;
    int             count;
    int             cap;            /* data entries in one answer       */

    int             asks;
    int             fail_at;        /* this search answers fail_rc      */
    int             fail_rc;
    int             short_used;     /* answer an impossible length      */
    int             not_found;      /* answer "not found" when empty    */

    int             seen;           /* entries handed over              */
    int             nonvsam;        /* ... of them type 'A'             */
    int             next;           /* index the next one must have     */
    int             wrong;          /* handed over out of turn          */
    int             stop_after;     /* stop once so many were seen      */
    int             stopped;
    int             asks_stopped;   /* searches made after that         */
    int             skip;           /* the callback refuses so many     */
    int             kept;
    char            first_kept[FTPD_CAT_NAMELEN + 1];

    const char      *level;         /* entries below it are expected    */
};

static struct entry entries[MAXNAMES];
static unsigned char area[FTPD_CAT_AREALEN + 1];
static struct catalog cg;

static int
by_name(const void *a, const void *b)
{
    return memcmp(((const struct entry *)a)->name,
                  ((const struct entry *)b)->name, FTPD_CAT_NAMELEN);
}

static void
reset(void)
{
    memset(&cg, 0, sizeof(cg));
    cg.e = entries;
    cg.cap = FTPD_CAT_FULL;
}

/* Adds a name; a name that is there already is dropped by sorted(). */
static void
add(int type, const char *name)
{
    struct entry *e = &cg.e[cg.count++];
    size_t len = strlen(name);

    if (len > FTPD_CAT_NAMELEN) {
        printf("test name too long: %s\n", name);
        exit(8);
    }
    e->type = (char)type;
    memset(e->name, ' ', sizeof(e->name));
    memcpy(e->name, name, len);
}

static void
sorted(void)
{
    int i;
    int n;

    qsort(cg.e, cg.count, sizeof(cg.e[0]), by_name);
    for (i = 1, n = cg.count ? 1 : 0; i < cg.count; i++)
        if (by_name(&cg.e[i], &cg.e[n - 1]) != 0)
            cg.e[n++] = cg.e[i];
    cg.count = n;
}

static void
put_entry(unsigned char *p, int type, const char *name, size_t len)
{
    p[0] = (unsigned char)type;
    memset(p + 1, ' ', FTPD_CAT_NAMELEN);
    memcpy(p + 1, name, len);
}

static int
ask(void *ctx, const char *prefix, int len, unsigned char *wa,
    unsigned *reason)
{
    struct catalog *c = ctx;
    unsigned used;
    int off = FTPD_CAT_HDRLEN;
    int n = 0;
    int i;

    c->asks++;
    if (c->stopped)
        c->asks_stopped++;
    if (c->fail_at && c->asks >= c->fail_at) {
        *reason = 0x11223344;
        return c->fail_rc;
    }
    if (c->short_used) {
        wa[2] = 0;
        wa[3] = 2;
        return 0;
    }

    put_entry(wa + off, FTPD_CAT_CATNAME, CATALOG, strlen(CATALOG));
    off += FTPD_CAT_ENTLEN;

    for (i = 0; i < c->count && n < c->cap; i++) {
        if (memcmp(c->e[i].name, prefix, len) != 0)
            continue;
        put_entry(wa + off, c->e[i].type, c->e[i].name, FTPD_CAT_NAMELEN);
        off += FTPD_CAT_ENTLEN;
        n++;
    }
    if (n == 0 && c->not_found)
        return FTPD_CAT_NOENTRY;

    used = (unsigned)off;
    wa[2] = (unsigned char)(used >> 8);
    wa[3] = (unsigned char)used;
    return 0;
}

static int
stop(void *ctx)
{
    struct catalog *c = ctx;

    if (c->stop_after && c->seen >= c->stop_after)
        c->stopped = 1;
    return c->stopped;
}

/* The index of the next entry below the level, from i on. */
static int
next_below(const struct catalog *c, int i)
{
    size_t len = strlen(c->level);

    while (i < c->count &&
           !(memcmp(c->e[i].name, c->level, len) == 0 &&
             c->e[i].name[len] == '.'))
        i++;
    return i;
}

static int
entry(void *ctx, int type, const char *name)
{
    struct catalog *c = ctx;
    char want[FTPD_CAT_NAMELEN + 1];
    int i = next_below(c, c->next);
    int n;

    c->seen++;
    if (type == FTPD_CAT_NONVSAM)
        c->nonvsam++;

    if (i >= c->count) {
        c->wrong++;
    } else {
        for (n = FTPD_CAT_NAMELEN; n > 0 && c->e[i].name[n - 1] == ' '; n--)
            ;
        memcpy(want, c->e[i].name, n);
        want[n] = '\0';
        if (strcmp(want, name) != 0 || c->e[i].type != (char)type)
            c->wrong++;
        c->next = i + 1;
    }

    if (c->seen > c->skip) {
        if (c->kept++ == 0)
            strcpy(c->first_kept, name);
    }
    return 0;
}

/* Walk level; the full size the walk assumes follows the catalog's cap. */
static int
walk(const char *level, ftpd_cat_t *cat)
{
    memset(cat, 0, sizeof(*cat));
    cat->ask = ask;
    cat->stop = stop;
    cat->entry = entry;
    cat->ctx = &cg;
    cat->area = area;
    cat->full = cg.cap == FTPD_CAT_FULL ? 0 : cg.cap;

    cg.level = level;
    return ftpd_cat_walk(cat, level);
}

/* Every entry below the level once, in order, and nothing else. */
static int
complete(const char *level)
{
    ftpd_cat_t cat;
    int rc = walk(level, &cat);

    return rc == FTPD_CAT_OK && cg.wrong == 0 &&
           next_below(&cg, cg.next) == cg.count;
}

static void
numbered(const char *head, int count)
{
    char name[FTPD_CAT_NAMELEN + 16];
    int i;

    reset();
    for (i = 1; i <= count; i++) {
        snprintf(name, sizeof(name), "%s%04d", head, i);
        add(FTPD_CAT_NONVSAM, name);
    }
    sorted();
}

/* A small generator, so that host and MVS walk the same catalogs. */
static unsigned seed = 514;

static unsigned
rnd(unsigned n)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 16) % n;
}

int
main(void)
{
    static const char alphabet[] = "AAAAABBC.$#@-{09aZ!\xFE\xFF";
    ftpd_cat_t cat;
    char name[FTPD_CAT_NAMELEN + 16];
    int sizes[] = { 1, 1452, 1453, 1454, 3000 };
    int round;
    int bad;
    int i;
    int j;

    printf("=== FTPD catalog level search tests (#514) ===\n");

    /* --- around the limit of one answer ------------------------------- */
    for (i = 0; i < 5; i++) {
        numbered("LVL.V.A", sizes[i]);
        snprintf(name, sizeof(name), "%d entries: every one, once", sizes[i]);
        CHECK(complete("LVL.V"), name);
        CHECK(cg.seen == sizes[i], "the number of entries is that of the level");
    }

    numbered("LVL.V.A", 1452);
    walk("LVL.V", &cat);
    CHECK(cg.asks == 1, "1452 entries: one search, the answer is not full");

    numbered("LVL.V.A", 3000);
    walk("LVL.V", &cat);
    printf("3000 entries in one qualifier: %d searches\n", cg.asks);
    CHECK(cg.asks < 1000, "the searches do not grow with the alphabet squared");

    /* --- every entry type counts against the limit -------------------- */
    reset();
    for (i = 1; i <= 400; i++) {
        snprintf(name, sizeof(name), "LVL.V.A%04d", i);
        add(i <= 200 ? 'B' : i <= 300 ? 'X' : i <= 350 ? 'C' : 'D', name);
    }
    for (i = 1; i <= 1300; i++) {
        snprintf(name, sizeof(name), "LVL.V.N%04d", i);
        add(FTPD_CAT_NONVSAM, name);
    }
    sorted();
    CHECK(complete("LVL.V"), "other types in front: every entry, once");
    CHECK(cg.nonvsam == 1300, "all 1300 data sets, not the 1053 that fit");

    /* --- a name that is exactly a prefix of the others ---------------- */
    numbered("LVL.V.AB.X", 2000);
    add(FTPD_CAT_NONVSAM, "LVL.V.A");
    add(FTPD_CAT_NONVSAM, "LVL.V.AB");
    add(FTPD_CAT_NONVSAM, "LVL.V.ABA");
    add(FTPD_CAT_NONVSAM, "LVL.V.B");
    add(FTPD_CAT_NONVSAM, "LVL.VX.OTHER");
    add(FTPD_CAT_NONVSAM, "LVL.V");
    sorted();
    CHECK(complete("LVL.V"),
          "names equal to a prefix are listed once, the level itself and a "
          "longer qualifier beside it are not");
    CHECK(cg.seen == 2004, "2004 names below LVL.V");

    /* --- long names that agree almost to the end ---------------------- */
    numbered("LVL.V.XXXXXXXX.XXXXXXXX.XXXXXXXX.XXXXX.A", 3000);
    CHECK(complete("LVL.V"), "44 characters, 40 in common: every one, once");
    CHECK(cg.seen == 3000, "all 3000");
    printf("3000 names with a long common start: %d searches\n", cg.asks);

    /* --- a filter that refuses everything up to the old limit (#333) -- */
    numbered("LVL.V.A", 3000);
    cg.skip = 1453;
    CHECK(complete("LVL.V"), "a refusing callback does not end the walk");
    CHECK(cg.kept == 3000 - 1453, "the names behind the 1453rd reach it");
    CHECK(strcmp(cg.first_kept, "LVL.V.A1454") == 0, "starting at the 1454th");

    /* --- the walk is ended by the caller ------------------------------ */
    numbered("LVL.V.A", 3000);
    cg.stop_after = 1500;
    CHECK(walk("LVL.V", &cat) == FTPD_CAT_STOP, "stopped after 1500 entries");
    CHECK(cg.seen == 1500, "no entry after the stop");
    CHECK(cg.asks_stopped == 0, "and no search");

    numbered("LVL.V.A", 3000);
    cg.stopped = 1;
    CHECK(walk("LVL.V", &cat) == FTPD_CAT_STOP && cg.asks == 0,
          "stopped before the walk: no search at all");

    /* --- nothing there, and no level ---------------------------------- */
    numbered("LVL.V.A", 3);
    CHECK(walk("LVL.W", &cat) == FTPD_CAT_OK && cg.seen == 0,
          "an empty level: no entry, no failure");

    numbered("LVL.V.A", 3);
    cg.not_found = 1;
    CHECK(walk("LVL.W", &cat) == FTPD_CAT_OK && cg.seen == 0,
          "\"not found\" for the level: no entry, no failure");
    numbered("LVL.V.A", 3000);
    cg.not_found = 1;
    CHECK(complete("LVL.V"), "\"not found\" for a longer prefix: all 3000");

    numbered("LVL.V.A", 3);
    CHECK(walk("", &cat) == FTPD_CAT_OK && cg.asks == 0, "no level: no search");
    CHECK(walk("A2345678.B2345678.C2345678.D2345678.E2345678", &cat) ==
          FTPD_CAT_OK && cg.asks == 0,
          "44 characters leave no room for the dot: no search");
    CHECK(walk("A2345678.B2345678.C2345678.D2345678.E234567", &cat) ==
          FTPD_CAT_OK && cg.asks == 1,
          "43 characters are searched");

    /* --- the search fails --------------------------------------------- */
    numbered("LVL.V.A", 3000);
    cg.fail_at = 1;
    cg.fail_rc = 4;
    CHECK(walk("LVL.V", &cat) == FTPD_CAT_FAIL && cg.seen == 0,
          "a failing search is not an empty level");
    CHECK(cat.rc == 4 && cat.reason == 0x11223344,
          "return code and reason are kept");

    numbered("LVL.V.A", 3000);
    cg.fail_at = 4;
    cg.fail_rc = 24;
    CHECK(walk("LVL.V", &cat) == FTPD_CAT_FAIL && cat.rc == 24,
          "a failure part way ends the walk");
    CHECK(cg.asks == 4, "no search after the failed one");

    numbered("LVL.V.A", 3);
    cg.short_used = 1;
    CHECK(walk("LVL.V", &cat) == FTPD_CAT_FAIL && cg.seen == 0,
          "a length below the header is a failure, nothing is read");

    /* --- random catalogs, small answers, any byte in a name ----------- */
    bad = 0;
    for (round = 0; round < 300; round++) {
        reset();
        cg.cap = 2 + (int)rnd(6);
        for (i = 0; i < 60; i++) {
            int len = 1 + (int)rnd(rnd(4) == 0 ? 40 : 6);

            strcpy(name, "L.V.");
            for (j = 0; j < len; j++)
                name[4 + j] = alphabet[rnd(sizeof(alphabet) - 1)];
            name[4 + len] = '\0';
            add(FTPD_CAT_NONVSAM, name);
        }
        sorted();
        if (!complete("L.V"))
            bad++;
    }
    CHECK(bad == 0, "300 random catalogs: every name once, in order");

    return mbt_test_summary("TSTCAT");
}
