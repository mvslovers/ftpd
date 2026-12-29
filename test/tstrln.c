/* TSTRLN.C
** Tests for ftpd#rln.c -- one line of a control reply in a fixed buffer.
**
** Free of project and MVS headers, so a DUAL test: native via `mbt test`,
** on MVS via `mbt test --mvs`.
*/
#include <stdio.h>
#include <string.h>

#include "ftpd#rln.h"
#include <mbtcheck.h>

#define SIZE  512                   /* the reply buffer of ftpd#ses.c  */
#define GUARD 256                   /* must stay untouched behind it   */
#define TEXT  (SIZE - 3)            /* longest text before CR LF       */

static char arena[SIZE + GUARD];
static char arg[2048];

/* Build "250 <n times a>" the way ftpd_session_reply() does. */
static int
reply(int n)
{
    int len;

    memset(arena, '#', sizeof(arena));
    memset(arg, 'a', n);
    arg[n] = '\0';

    len = ftpd_rln_add(arena, SIZE, 0, "%d ", 250);
    len = ftpd_rln_add(arena, SIZE, len, "%s", arg);
    return ftpd_rln_end(arena, len);
}

/* Nothing was written behind the buffer. */
static int
guarded(void)
{
    int i;

    for (i = SIZE; i < SIZE + GUARD; i++)
        if (arena[i] != '#')
            return 0;

    return 1;
}

/* The line of length len is "250 aaa...", CR LF, NUL. */
static int
well_formed(int len)
{
    int i;

    if (len < 6 || len >= SIZE || strncmp(arena, "250 ", 4) != 0)
        return 0;
    for (i = 4; i < len - 2; i++)
        if (arena[i] != 'a')
            return 0;

    return arena[len - 2] == '\r' && arena[len - 1] == '\n' &&
           arena[len] == '\0';
}

int
main(void)
{
    int len;

    printf("=== FTPD reply line tests ===\n");

    /* --- the length after a format step ------------------------------ */
    CHECK(ftpd_rln_fit(SIZE, 4, 10) == 14, "a part that fits is kept");
    CHECK(ftpd_rln_fit(SIZE, 4, TEXT - 4) == TEXT, "  also an exact fit");
    CHECK(ftpd_rln_fit(SIZE, 4, TEXT - 3) == TEXT, "one too long is cut");
    CHECK(ftpd_rln_fit(SIZE, 4, 100000) == TEXT, "far too long is cut");
    CHECK(ftpd_rln_fit(SIZE, 4, 2147483647) == TEXT,
          "  the largest int does not wrap");
    CHECK(ftpd_rln_fit(SIZE, 4, -1) == 4, "a negative result adds nothing");
    CHECK(ftpd_rln_fit(SIZE, TEXT, 5) == TEXT, "a full line stays full");

    /* --- whole lines ------------------------------------------------- */
    len = reply(10);
    CHECK(len == 16 && well_formed(len) && guarded(), "a short reply");

    len = reply(TEXT - 4);
    CHECK(len == SIZE - 1 && well_formed(len), "an exact fit is complete");
    CHECK(guarded(), "  and stays in the buffer");

    len = reply(TEXT - 3);
    CHECK(len == SIZE - 1 && well_formed(len), "one too long ends in CR LF");
    CHECK(guarded(), "  and stays in the buffer");

    len = reply((int)sizeof(arg) - 1);
    CHECK(len == SIZE - 1 && well_formed(len), "far too long ends in CR LF");
    CHECK(guarded(), "  and stays in the buffer");

    /* --- the other separator, one format for code and text ----------- */
    memset(arena, '#', sizeof(arena));
    len = ftpd_rln_add(arena, SIZE, 0, "%d-%s", 250, arg);
    CHECK(len == TEXT && arena[len] == '\0',
          "a first line of several is cut and terminated");
    len = ftpd_rln_end(arena, len);
    CHECK(len == SIZE - 1 && arena[len - 2] == '\r' && arena[len - 1] == '\n' &&
          guarded(), "  and ends in CR LF inside the buffer");

    return mbt_test_summary("TSTRLN");
}
