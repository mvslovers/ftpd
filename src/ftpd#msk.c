/*
** FTPD Trace Masking
**
** See include/ftpd#msk.h.
*/
#include <ctype.h>
#include <string.h>

#include "ftpd#msk.h"

static int
is_pass_line(const char *line)
{
    static const char verb[] = "PASS";
    int i;

    while (*line && !isalpha((unsigned char)*line))
        line++;

    for (i = 0; verb[i]; i++)
        if (toupper((unsigned char)line[i]) != verb[i])
            return 0;

    return 1;
}

const char *
ftpd_msk_command(const char *line)
{
    return is_pass_line(line) ? FTPD_MSK_LINE : line;
}

int
ftpd_msk_reply(const char *text)
{
    size_t n = sizeof(FTPD_MSK_UNKNOWN) - 1;

    return strncmp(text, FTPD_MSK_UNKNOWN, n) == 0 && is_pass_line(text + n);
}
