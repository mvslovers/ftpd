#ifndef FTPD_RLN_H
#define FTPD_RLN_H
/*
** FTPD Reply Line
**
** Builds one line of a reply on the control connection in a buffer of a fixed
** size.  A text that does not fit is cut, so that CR LF and a NUL always
** follow it inside the buffer.
**
** A line is built in two steps: ftpd_rln_add() / ftpd_rln_vadd() append text
** and keep the line NUL-terminated, ftpd_rln_end() then appends CR LF.  Text
** can be examined as a C string between the two.
**
** size is the size of the buffer and at least 4; len is the number of
** characters already in the line, 0 to start one.
**
** Free of project and MVS headers on purpose, so a host unit test can link it
** (test/tstrln.c).  No state of its own.
*/
#include <stdarg.h>

/*
** The length of the line after a format step: len characters were there and
** snprintf()/vsnprintf() returned n for the next part.  Never more than
** size - 3; a negative n adds nothing.
*/
int ftpd_rln_fit(int size, int len, int n)                  asm("FTPRLNFT");

/* Append formatted text to the line, return its new length. */
int ftpd_rln_vadd(char *buf, int size, int len,
                  const char *fmt, va_list ap)              asm("FTPRLNVA");
int ftpd_rln_add(char *buf, int size, int len,
                 const char *fmt, ...)                      asm("FTPRLNAD");

/*
** Append CR LF and a NUL to a line of len characters as returned by the
** functions above, return len + 2.
*/
int ftpd_rln_end(char *buf, int len)                        asm("FTPRLNEN");

#endif /* FTPD_RLN_H */
