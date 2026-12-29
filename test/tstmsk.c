/* TSTMSK.C
** Tests for ftpd_msk_command() and ftpd_msk_reply() -- what the protocol
** trace records for a command line and for the reply that repeats its word.
**
** Free of project and MVS headers, so a DUAL test: native via `mbt test`,
** on MVS via `mbt test --mvs`.
*/
#include <stdio.h>
#include <string.h>

#include "ftpd#msk.h"
#include <mbtcheck.h>

/* The line is replaced by the fixed mask. */
static int
masked(const char *line)
{
    return strcmp(ftpd_msk_command(line), FTPD_MSK_LINE) == 0;
}

/* The line goes into the trace as it is. */
static int
kept(const char *line)
{
    return ftpd_msk_command(line) == line;
}

int
main(void)
{
    printf("=== FTPD trace masking tests ===\n");

    /* --- PASS lines --------------------------------------------------- */
    CHECK(masked("PASS geheim"), "PASS with an argument is masked");
    CHECK(masked("pass geheim"), "  in lower case");
    CHECK(masked("PaSs geheim"), "  in mixed case");
    CHECK(masked("PASS    geheim"), "  with several blanks");
    CHECK(masked("PASSgeheim"), "  without a blank");
    CHECK(masked("PASS\tgeheim"), "  with a tab");
    CHECK(masked("  PASS geheim"), "  with leading blanks");
    CHECK(masked("\t PASSgeheim"), "  with leading tab and blank");
    CHECK(masked("?PASS geheim"), "  behind a non-letter");
    CHECK(masked("PASS"), "a bare PASS reads like any other");
    CHECK(masked("PASS "), "  and so does PASS with a blank");
    CHECK(strcmp(ftpd_msk_command("PASS x"),
                 ftpd_msk_command("PASS a much longer phrase")) == 0,
          "the mask does not depend on the length");

    /* --- everything else ---------------------------------------------- */
    CHECK(kept("USER IBMUSER"), "USER is kept");
    CHECK(kept("PASV"), "PASV is kept");
    CHECK(kept("pasv"), "  in lower case");
    CHECK(kept("PAS"), "a shorter word is kept");
    CHECK(kept(""), "an empty line is kept");
    CHECK(kept("    "), "a blank line is kept");
    CHECK(kept("RETR PASS.DATA"), "PASS in an argument is kept");
    CHECK(kept("SITE LRECL=80"), "SITE is kept");

    /* --- the reply that repeats the command word ---------------------- */
    CHECK(ftpd_msk_reply("unknown command PASSGEH") == 1,
          "a repeated PASS word is masked");
    CHECK(ftpd_msk_reply("unknown command PASS\tGE\r\n") == 1,
          "  with the line end behind it");
    CHECK(ftpd_msk_reply("unknown command \tPASSGE") == 1,
          "  behind a tab");
    CHECK(ftpd_msk_reply("unknown command FOO") == 0,
          "another unknown command is kept");
    CHECK(ftpd_msk_reply("unknown command ") == 0,
          "an empty word is kept");
    CHECK(ftpd_msk_reply("Command line too long") == 0,
          "another 500 is kept");
    CHECK(ftpd_msk_reply("Send password please.") == 0,
          "the reply to USER is kept");

    return mbt_test_summary("TSTMSK");
}
