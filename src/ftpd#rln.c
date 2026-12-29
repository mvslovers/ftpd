/*
** FTPD Reply Line
**
** See include/ftpd#rln.h.
*/
#include <stdio.h>

#include "ftpd#rln.h"

int
ftpd_rln_fit(int size, int len, int n)
{
    int room = size - 3 - len;      /* CR, LF and NUL follow the text */

    if (n < 0)
        n = 0;
    if (n > room)
        n = room;

    return len + n;
}

int
ftpd_rln_vadd(char *buf, int size, int len, const char *fmt, va_list ap)
{
    int n = vsnprintf(buf + len, size - 2 - len, fmt, ap);

    len = ftpd_rln_fit(size, len, n);
    buf[len] = '\0';
    return len;
}

int
ftpd_rln_add(char *buf, int size, int len, const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    len = ftpd_rln_vadd(buf, size, len, fmt, ap);
    va_end(ap);

    return len;
}

int
ftpd_rln_end(char *buf, int len)
{
    buf[len++] = '\r';
    buf[len++] = '\n';
    buf[len] = '\0';
    return len;
}
