/* TSTRNM.C
** Tests for ftpd#rnm.c -- the RNAME of the data set lock (ftpd#520).
**
** Another program builds the same name to serialise against FTPD, and
** __enqdeq() takes its length from strlen().  So the form is the contract:
** 44 characters, blank padded, upper case, a NUL behind them.
**
** Free of project and MVS headers, so a DUAL test: native via `mbt test`,
** on MVS via `mbt test --mvs`.
*/
#include <stdio.h>
#include <string.h>

#include "ftpd#rnm.h"
#include <mbtcheck.h>

#define GUARD 16                    /* must stay untouched behind it   */

static char arena[FTPD_RNM_LEN + 1 + GUARD];

static int
build(const char *dsn)
{
    memset(arena, '#', sizeof(arena));
    return ftpd_rnm_dsn(arena, dsn);
}

static int
guarded(void)
{
    int i;

    for (i = FTPD_RNM_LEN + 1; i < (int)sizeof(arena); i++)
        if (arena[i] != '#')
            return 0;

    return 1;
}

/* arena holds 'head', then blanks to 44 characters, then the NUL */
static int
padded(const char *head)
{
    size_t n = strlen(head);
    size_t i;

    if (strlen(arena) != FTPD_RNM_LEN || memcmp(arena, head, n) != 0)
        return 0;
    for (i = n; i < FTPD_RNM_LEN; i++)
        if (arena[i] != ' ')
            return 0;

    return 1;
}

int
main(void)
{
    const char *full = "A2345678.B2345678.C2345678.D2345678.E2345678";
    char over[FTPD_RNM_LEN + 2];

    CHECK(strlen(full) == FTPD_RNM_LEN, "the longest name has 44 characters");

    CHECK(build("SYS1.MACLIB") == 0, "a name is taken");
    CHECK(padded("SYS1.MACLIB"), "padded with blanks to 44, NUL behind");
    CHECK(guarded(), "nothing written behind the 45 bytes");

    CHECK(build("sys1.MacLib") == 0, "a name in any case is taken");
    CHECK(padded("SYS1.MACLIB"), "upper case");

    CHECK(build("SYS1.MACLIB     ") == 0, "trailing blanks are taken");
    CHECK(padded("SYS1.MACLIB"), "trailing blanks give the same name");

    CHECK(build(full) == 0, "44 characters are taken");
    CHECK(strcmp(arena, full) == 0, "44 characters stand as they are");
    CHECK(guarded(), "nothing written behind the 45 bytes, full length");

    memcpy(over, full, FTPD_RNM_LEN);
    over[FTPD_RNM_LEN] = 'X';
    over[FTPD_RNM_LEN + 1] = '\0';
    CHECK(build(over) == -1 && arena[0] == '\0', "45 characters are refused");
    CHECK(guarded(), "nothing written behind the 45 bytes, refused name");

    CHECK(build("") == -1 && arena[0] == '\0', "an empty name is refused");
    CHECK(build("    ") == -1, "a name of blanks is refused");
    CHECK(build("SYS1.MACLIB(ASMM)") == -1 && arena[0] == '\0',
          "a member is no part of the name");

    return mbt_test_summary("TSTRNM");
}
