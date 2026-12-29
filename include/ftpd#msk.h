#ifndef FTPD_MSK_H
#define FTPD_MSK_H
/*
** FTPD Trace Masking
**
** Decides what the protocol trace records for a command line and for the
** reply that repeats the first word of one.  The argument of PASS is never
** recorded; a fixed mask stands in its place, whatever its length.
**
** Free of project and MVS headers on purpose, so a host unit test can link it
** (test/tstmsk.c).  No state of its own.
*/

/* What the trace records instead of a PASS line. */
#define FTPD_MSK_LINE    "PASS ********"

/* Start of the reply that repeats the command word (ftpd#cmd.c). */
#define FTPD_MSK_UNKNOWN "unknown command "

/* What the trace records instead of such a reply when the word is masked. */
#define FTPD_MSK_REPLY   "unknown command ********"

/*
** The text the trace records for the command line: line itself, or
** FTPD_MSK_LINE when the first letters of the line are PASS in any case.
** That is wider than what runs as PASS -- leading blanks or other
** non-letters are skipped and no blank has to follow -- so that a mistyped
** PASS line is masked too.
*/
const char *ftpd_msk_command(const char *line)           asm("FTPMSKCM");

/*
** 1 if the reply text is FTPD_MSK_UNKNOWN followed by a word that
** ftpd_msk_command() would mask, else 0.
*/
int ftpd_msk_reply(const char *text)                     asm("FTPMSKRP");

#endif /* FTPD_MSK_H */
