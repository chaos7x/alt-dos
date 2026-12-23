/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/* FAPI.LIB: Zeichenkette mit Nullbyte auf die Standardausgabe */
#define FAPI_LIB
#include "../apps/fapi.h"

void puts(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    fapi_call(FAPI_WRITE, STDOUT, (unsigned short)s, n);
}
