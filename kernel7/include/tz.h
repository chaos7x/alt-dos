/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Ortszeit, Weltzeit und FAT-Zeit. Der Text der Funktionen steht hier: gebraucht
 * werden sie im Kernel (fs.c) und in CHKDSK (chk/ntfs.c), dort je genau einmal */
#include "fs.h"

/* ext und NTFS fuehren Weltzeit, AT-DOS rechnet in Ortszeit: mitteleuropaeische,
 * wie die 6.x ohne SET TZ. Sommer: letzter Sonntag im Maerz bis Oktober, 1 Uhr UTC */
int summer_time(uint32_t u)
{
    uint32_t d = u / 86400, y = (4 * d + 2) / 1461, a = (y * 1461 + 1) / 4 + 89 + ((y & 3) == 2);
    uint32_t z = a + 214;               /* a: 31. Maerz, z: 31. Oktober */
    a -= (a + 4) % 7;                   /* 1.1.1970 war ein Donnerstag */
    z -= (z + 4) % 7;
    return u - 3600 >= a * 86400 && u - 3600 < z * 86400;
}

uint32_t local_time(uint32_t u)
{
    return u ? u + 3600 + (summer_time(u) ? 3600 : 0) : 0;
}

uint32_t utc_time(uint32_t l)
{
    return l < 7200 ? 0 : summer_time(l - 7200) ? l - 7200 : l - 3600;
}

/* Datum und Zeit aus einem FAT-Eintrag */
const uint16_t tage[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273,
                                 304, 334 };

uint32_t unix_time(uint32_t d, uint32_t t)
{
    uint32_t y = d >> 9, m = (d >> 5 & 15) - 1, n;  /* seit 1980 */
    if (m > 11)
        return 0;
    n = 3652 + y * 365 + (y + 3) / 4 + tage[m] + (d & 31) - 1;
    if (m > 1 && !(y & 3) && y != 120)
        n++;
    if (y > 120)                        /* 2100 ist kein Schaltjahr */
        n--;
    return n * 86400 + (t >> 11) * 3600 + (t >> 5 & 63) * 60 + (t & 31) * 2;
}
