/* TSTDATA.H
** Stand-ins for the data connection, for the tests that compile ftpd#mvs.c
** into themselves.  Each test keeps its own ftpd_data_open(), which decides
** how far a transfer gets.
*/
#ifndef TSTDATA_H
#define TSTDATA_H

#include "ftpd#dat.h"

int ftpd_data_send(ftpd_session_t *s, const void *b, int n)
{
    (void)s; (void)b; (void)n;
    return 0;
}
void ftpd_data_close(ftpd_session_t *s) { (void)s; }
int ftpd_data_recv(ftpd_session_t *s, void *b, int n)
{
    (void)s; (void)b; (void)n;
    return 0;
}
int ftpd_data_printf(ftpd_session_t *s, const char *fmt, ...)
{
    (void)s; (void)fmt;
    return 0;
}
const char *ftpd_data_why(const ftpd_session_t *s)
{
    (void)s;
    return "data connection lost";
}

#endif
