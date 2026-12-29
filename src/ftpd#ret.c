/*
** FTPD Retention Check
**
** See include/ftpd#ret.h.
*/
#include <string.h>

#include "ftpd#ret.h"

static int
month_days(int year, int month)
{
    switch (month) {
    case 2:
        return ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)
            ? 29 : 28;
    case 4: case 6: case 9: case 11:
        return 30;
    default:
        return 31;
    }
}

/* --------------------------------------------------------------------
** Is the data set still retained?  See ftpd#ret.h for the contract.
** ----------------------------------------------------------------- */
int
ftpd_ret_unexpired(const unsigned char expdt[3], int cur_year, int cur_yday,
                   ftpd_ret_date_t *until)
{
    int year;
    int yday;
    int permanent;
    int m;
    int left;

    if (expdt[0] == 0 && expdt[1] == 0 && expdt[2] == 0)
        return 0;                       /* no expiration date */

    /* One rule for every year byte: OPEN compares it unchanged with the
    ** two-digit year, so 100 and more lies in the future (2100 and on). */
    year = 2000 + expdt[0];
    yday = (expdt[1] << 8) | expdt[2];

    permanent = (expdt[0] == 99 && (yday == 365 || yday == 366));

    /* Year and day are compared as they stand, also when the day is none of
    ** the calendar: OPEN asks for day 000 of a year to come (IEC507D). */
    if (!permanent) {
        if (year < cur_year)
            return 0;
        if (year == cur_year && yday <= cur_yday)
            return 0;
    }

    if (until) {
        memset(until, 0, sizeof(*until));
        until->year = year;
        until->yday = yday;
        until->permanent = permanent;

        if (yday >= 1 && yday <= (month_days(year, 2) == 29 ? 366 : 365)) {
            left = yday;
            for (m = 1; m < 12 && left > month_days(year, m); m++)
                left -= month_days(year, m);
            until->month = m;
            until->day = left;
        }
    }

    return 1;
}

/* --------------------------------------------------------------------
** A whole decimal number 0..max.  See ftpd#ret.h.
** ----------------------------------------------------------------- */
int
ftpd_ret_parse_days(const char *s, int max, int *out)
{
    long v = 0;

    if (s[0] == '\0' || strlen(s) > 9)
        return 0;
    for (int i = 0; s[i]; i++) {
        if (s[i] < '0' || s[i] > '9')
            return 0;
        v = v * 10 + (s[i] - '0');
    }
    if (v > max)
        return 0;
    *out = (int)v;
    return 1;
}
