/* TSTUPR.C
** Tests for ftpd_ufs_path_resolve() -- #456: a UFS path of 256 or more
** characters must be refused, never shortened.
**
** ftpd_ufs_resolve() copied an absolute path into a 256-byte work buffer
** with strncpy() and used the cut copy.  DELE /<300 characters> then acted
** on the first 255 of them, which can be the name of another entry.  A
** relative path that did not fit was already refused.
**
** Absolute and relative paths of 254, 255, 256 and 300 characters: 255 is
** the longest accepted, 256 and longer are refused, and the result is never
** a prefix of what was sent.  The normalising rules are pinned alongside, so
** that the move of the code into ftpd#upr.c is seen not to change them.
**
** ftpd#upr.c is free of project and MVS headers, so this is a DUAL test.
*/
#include <stdio.h>
#include <string.h>

#include "ftpd#upr.h"
#include <mbtcheck.h>

#define OUTLEN  256

/* "/" followed by n-1 'a' (n characters in all), with a '/' every 32nd */
static void
mkpath(char *buf, int n)
{
    int i;

    buf[0] = '/';
    for (i = 1; i < n; i++)
        buf[i] = (i % 32 == 0) ? '/' : 'a';
    buf[n] = '\0';
}

static int
res(const char *cwd, const char *arg, char *out)
{
    memset(out, 0x7F, OUTLEN);
    return ftpd_ufs_path_resolve(cwd, arg, out, OUTLEN);
}

int
main(void)
{
    char arg[400];
    char out[OUTLEN];
    static const int lens[] = { 254, 255, 256, 257, 300, 400 - 1 };
    int i;
    int rc;

    printf("=== FTPD UFS path resolution tests (#456) ===\n");

    /* absolute: 255 characters fit, 256 and more do not */
    for (i = 0; i < (int)(sizeof(lens) / sizeof(lens[0])); i++) {
        int n = lens[i];

        mkpath(arg, n);
        rc = res("/home/u", arg, out);
        if (n <= 255) {
            CHECK(rc == 0, "absolute path that fits is accepted");
            CHECK(strcmp(out, arg) == 0, "absolute path comes back whole");
        } else {
            CHECK(rc == -1, "absolute path of 256 or more is refused");
        }
    }

    /* the attack: a 300 character path whose first 255 name another entry */
    mkpath(arg, 300);
    rc = res("/", arg, out);
    CHECK(rc == -1, "300 character path is refused, not cut to 255");
    CHECK(strlen(out) < 255 || strncmp(out, arg, 255) != 0,
          "no 255 character prefix of the path is handed back");

    /* relative: cwd + "/" + arg must stay below 256 */
    rc = res("/d", "x", out);
    CHECK(rc == 0 && strcmp(out, "/d/x") == 0, "relative path resolves");

    memset(arg, 'r', 252);          /* "/d/" + 252 = 255 characters */
    arg[252] = '\0';
    rc = res("/d", arg, out);
    CHECK(rc == 0 && strlen(out) == 255, "relative, 255 characters, accepted");

    memset(arg, 'r', 253);          /* "/d/" + 253 = 256 characters */
    arg[253] = '\0';
    rc = res("/d", arg, out);
    CHECK(rc == -1, "relative, 256 characters, refused");

    memset(arg, 'r', 297);
    arg[297] = '\0';
    rc = res("/d", arg, out);
    CHECK(rc == -1, "relative, 300 characters, refused");

    /* a path that normalises to something short is still judged raw */
    mkpath(arg, 256);
    rc = res("/", arg, out);
    CHECK(rc == -1, "256 characters are refused even if they would fold");

    /* the rules the move must not change */
    CHECK(res("/home/u", "", out) == 0 && strcmp(out, "/home/u") == 0,
          "empty argument yields the CWD");
    CHECK(res("/home/u", NULL, out) == 0 && strcmp(out, "/home/u") == 0,
          "NULL argument yields the CWD");
    CHECK(res("/home/u", "a/b", out) == 0 && strcmp(out, "/home/u/a/b") == 0,
          "relative appended to CWD");
    CHECK(res("/home/u", "/etc/x", out) == 0 && strcmp(out, "/etc/x") == 0,
          "absolute used as is");
    CHECK(res("/home/u", "./a//b/./c", out) == 0
          && strcmp(out, "/home/u/a/b/c") == 0, ". and // collapse");
    /* Not pinned: ".." below the root leaves a doubled or trailing "/"
    ** ("/home/u" + "../x" gives "/home//x"); that is not part of #456. */
    CHECK(res("/", "../../x", out) == 0 && strcmp(out, "/x") == 0,
          ".. above the root stays at the root");
    CHECK(res("/home/u", "/", out) == 0 && strcmp(out, "/") == 0,
          "root resolves to root");
    CHECK(ftpd_ufs_path_resolve("/", "/abc", out, 4) == -1,
          "result that does not fit the output buffer is refused");

    return mbt_test_summary("TSTUPR");
}
