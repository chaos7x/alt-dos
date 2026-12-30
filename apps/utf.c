/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * utf.c - UTF-8 <-> CP437 fuer die Programme der Domaene (6.9)
 *
 * Kerberos und LDAP sprechen UTF-8, Bildschirm und Tastatur CP437. Ohne
 * Umsetzung scheiterte jede Anmeldung mit einem Umlaut in Name oder
 * Kennwort, und NET USER zeigte Namen mit Umlauten verstuemmelt.
 */
#include "utf.h"

/* CP437 ab 80h -> Unicode (wie SMBCLI) */
static const unsigned short cp437u[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0
};

/* naechstes Zeichen ab *p (vor e); ungueltig oder ueber FFFFh: '?' */
unsigned utf_get(const unsigned char **p, const unsigned char *e)
{
    const unsigned char *s = *p;
    unsigned u = *s++, n;
    if (u < 0x80) {
        *p = s;
        return u;
    }
    if (u >= 0xC0 && u < 0xE0)
        n = 1, u &= 0x1F;
    else if (u >= 0xE0 && u < 0xF0)
        n = 2, u &= 0x0F;
    else
        n = 0, u = '?';
    for (; n && s < e && (*s & 0xC0) == 0x80; n--)
        u = u << 6 | (*s++ & 0x3F);
    if (n)
        u = '?';
    while (s < e && (*s & 0xC0) == 0x80)
        s++;
    *p = s;
    return u;
}

char uni_437(unsigned u)
{
    unsigned i;
    if (u < 0x80)
        return (char)u;
    for (i = 0; i < 128; i++)
        if (cp437u[i] == u)
            return (char)(0x80 + i);
    return '?';
}

/* n Byte UTF-8 ab v -> CP437 nach d (mit 0 am Ende) */
void utf_437(char *d, unsigned max, const void *v, unsigned n)
{
    const unsigned char *p = v, *e = p + n;
    unsigned k = 0;
    while (p < e && k < max - 1)
        d[k++] = uni_437(utf_get(&p, e));
    d[k] = 0;
}

/* CP437 -> UTF-8 (nie ein halbes Zeichen am Ende) */
void utf_from(const char *s, char *d, unsigned max)
{
    unsigned n = 0, u;
    for (; *s; s++) {
        u = (unsigned char)*s;
        if (u >= 0x80)
            u = cp437u[u - 0x80];
        if (n + (u < 0x80 ? 1 : u < 0x800 ? 2 : 3) >= max)
            break;
        if (u >= 0x800) {
            d[n++] = (char)(0xE0 | u >> 12);
            d[n++] = (char)(0x80 | (u >> 6 & 0x3F));
            d[n++] = (char)(0x80 | (u & 0x3F));
        } else if (u >= 0x80) {
            d[n++] = (char)(0xC0 | u >> 6);
            d[n++] = (char)(0x80 | (u & 0x3F));
        } else
            d[n++] = (char)u;
    }
    d[n] = 0;
}
