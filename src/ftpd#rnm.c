/*
** FTPD Resource Name -- the RNAME of the data set lock, see ftpd#rnm.h.
*/
#include <ctype.h>
#include <string.h>

#include "ftpd#rnm.h"

int
ftpd_rnm_dsn(char out[FTPD_RNM_LEN + 1], const char *dsn)
{
    size_t len = strlen(dsn);
    size_t i;

    out[0] = '\0';

    while (len > 0 && dsn[len - 1] == ' ')
        len--;
    if (len == 0 || len > FTPD_RNM_LEN || memchr(dsn, '(', len) != NULL)
        return -1;

    for (i = 0; i < len; i++)
        out[i] = (char)toupper((unsigned char)dsn[i]);
    memset(out + len, ' ', FTPD_RNM_LEN - len);
    out[FTPD_RNM_LEN] = '\0';

    return 0;
}
