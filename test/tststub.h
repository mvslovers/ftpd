/* TSTSTUB.H
** Server stubs for the tests that compile ftpd#mvs.c into the program: the
** reply is recorded instead of sent and there is no ACEE to switch to.  The
** data connection always stands: STOR and APPE open the data set only after
** it (#516), so a failed one would end them before the OPEN under test.
** Include once, ahead of ftpd#mvs.c.
*/
#ifndef TSTSTUB_H
#define TSTSTUB_H

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#dat.h"
#include "ftpd#aut.h"
#include "ftpd#lck.h"

static int      last_code;
static char     last_text[256];

int
ftpd_session_reply(ftpd_session_t *s, int code, const char *fmt, ...)
{
    va_list ap;

    (void)s;
    last_code = code;
    va_start(ap, fmt);
    vsnprintf(last_text, sizeof(last_text), fmt, ap);
    va_end(ap);
    return 0;
}

int ftpd_data_open(ftpd_session_t *s)  { (void)s; return 0; }
int ftpd_racf_allowed(int rc) { return rc == 0 || rc == FTPD_RACF_NOTPROT; }
void ftpd_acee_enter(ftpd_session_t *s) { (void)s; }
void ftpd_acee_leave(ftpd_session_t *s) { (void)s; }

/* one program, one task: the data set lock is always to be had */
int ftpd_lck_acquire(ftpd_session_t *s, const char *dsn)
{
    (void)s;
    (void)dsn;
    return FTPD_LCK_HELD;
}
void ftpd_lck_release(ftpd_session_t *s) { (void)s; }

/* Was the last reply the refusal of a data set? */
static int
denied(void)
{
    return last_code == FTP_550
        && strncmp(last_text, "Access denied to ", 17) == 0;
}

#endif /* TSTSTUB_H */
