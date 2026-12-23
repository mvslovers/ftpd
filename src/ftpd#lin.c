/*
** FTPD command line assembly
**
** See include/ftpd#lin.h.
*/
#include "ftpd#lin.h"

void
ftpd_line_init(ftpd_line_t *ln)
{
    ln->len = 0;
    ln->overflow = 0;
}

int
ftpd_line_feed(ftpd_line_t *ln, char *buf, int bufsize,
               unsigned char c, const unsigned char *xlat)
{
    /* CR is dropped wherever it stands, so it counts for nothing and a
    ** CR LF pair at the limit changes nothing. */
    if (c == 0x0D)
        return FTPD_LINE_MORE;

    if (c == 0x0A) {
        if (ln->overflow) {
            ln->len = 0;
            buf[0] = '\0';
            return FTPD_LINE_LONG;
        }
        buf[ln->len] = '\0';
        return FTPD_LINE_DONE;
    }

    /* Past the limit: keep nothing, but keep reading to the LF. */
    if (ln->overflow)
        return FTPD_LINE_MORE;

    if (ln->len >= bufsize - 2) {
        ln->overflow = 1;
        return FTPD_LINE_MORE;
    }

    buf[ln->len++] = (char)(xlat ? xlat[c] : c);
    return FTPD_LINE_MORE;
}
