/* TSTLFC.C
** Test for ftpd#333: the LISTFILTER setting of DD:FTPDPRM.  Filtering is the
** default; only NO turns it off, and a value that is neither YES nor NO
** leaves it on.
**
** The test compiles ftpd#cfg.c into this program and hands parse_line() the
** lines of a configuration.
**
** MVS only: ftpd#cfg.c needs the MVS headers.
*/
#include <stdio.h>
#include <string.h>

#include <mbtcheck.h>

#include "../src/ftpd#cfg.c"

/* The setting after the defaults and these lines. */
static int
after(const char *first, const char *second)
{
    static ftpd_config_t cfg;
    char line[80];

    ftpdcfg_defaults(&cfg);
    if (first) {
        strcpy(line, first);
        parse_line(&cfg, line);
    }
    if (second) {
        strcpy(line, second);
        parse_line(&cfg, line);
    }
    return cfg.listfilter;
}

int
main(void)
{
    printf("=== FTPD LISTFILTER setting (#333) ===\n");

    CHECK(after(NULL, NULL) == 1, "no entry: filtering");
    CHECK(after("LISTFILTER=NO", NULL) == 0, "NO: every name");
    CHECK(after("listfilter = no", NULL) == 0, "lower case, blanks");
    CHECK(after("LISTFILTER=YES", NULL) == 1, "YES: filtering");
    CHECK(after("LISTFILTER=NO", "LISTFILTER=YES") == 1, "the last one wins");
    CHECK(after("LISTFILTER=OFF", NULL) == 1, "an invalid value: filtering");
    CHECK(after("LISTFILTER=", NULL) == 1, "an empty value: filtering");
    CHECK(after("LISTFILTER=NO", "LISTFILTER=N0") == 1,
          "an invalid value after NO: filtering");
    CHECK(after("#LISTFILTER=NO", NULL) == 1, "a comment: filtering");

    return mbt_test_summary("TSTLFC");
}
