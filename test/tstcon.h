/* TSTCON.H
** Server stubs for the tests that compile ftpd#mvs.c into the program and
** read its listings (TSTBIG, TSTLFL): the part of the data connection that
** does nothing, and no ACEE to switch to.  The test itself defines
** ftpd_data_open() and ftpd_data_printf(), which it counts with.  Include
** once, ahead of ftpd#mvs.c.
*/
#ifndef TSTCON_H
#define TSTCON_H

#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#dat.h"
#include "ftpd#aut.h"
#include "ftpd#lck.h"

void ftpd_data_close(ftpd_session_t *s) { (void)s; }
const char *ftpd_data_why(const ftpd_session_t *s) { (void)s; return ""; }

int
ftpd_data_send(ftpd_session_t *s, const void *buf, int len)
{
    (void)s;
    (void)buf;
    return len;
}

int
ftpd_data_recv(ftpd_session_t *s, void *buf, int len)
{
    (void)s;
    (void)buf;
    (void)len;
    return 0;
}

int ftpd_racf_allowed(int rc) { return rc == 0 || rc == FTPD_RACF_NOTPROT; }
void ftpd_acee_enter(ftpd_session_t *s) { (void)s; }
void ftpd_acee_leave(ftpd_session_t *s) { (void)s; }
int  ftpd_lck_acquire(ftpd_session_t *s, const char *dsn)
{ (void)s; (void)dsn; return FTPD_LCK_HELD; }
void ftpd_lck_release(ftpd_session_t *s) { (void)s; }

#endif /* TSTCON_H */
