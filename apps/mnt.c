/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mnt.c - eingehaengte Laufwerke erkennen (mnt.h). CMD (DGROUP voll)
   bindet die Datei ein und gibt mit MNT_BUF 2 * FAPI_PATHLEN Byte vor. */
#ifndef MNT_BUF
#define FAPI_NO_IMPL
#include "fapi.h"
#include "mnt.h"
static char m_real[FAPI_PATHLEN], m_join[FAPI_PATHLEN];
#else
#define m_real MNT_BUF
#define m_join (MNT_BUF + FAPI_PATHLEN)
#endif

static char m_up(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 32) : c == '/' ? '\\' : c;
}

/* gleich ohne Gross/Klein; Umlaute haengen von der Codepage ab und gelten
   untereinander als gleich - lieber einmal zu viel geschuetzt */
static int m_same(char a, char b)
{
    return m_up(a) == m_up(b) || ((a & 0x80) && (b & 0x80));
}

/* Verzeichnisse von p an o (Laenge n) haengen; base = kuerzeste Laenge */
static unsigned m_add(char *o, unsigned n, unsigned base, const char *p)
{
    unsigned k;
    for (; *p; p += k) {
        while (*p == '\\' || *p == '/')
            p++;
        for (k = 0; p[k] && p[k] != '\\' && p[k] != '/'; k++)
            ;
        if (!k || (k == 1 && p[0] == '.'))
            continue;
        if (k == 2 && p[0] == '.' && p[1] == '.') {
            while (n > base && o[--n] != '\\')
                ;
            continue;
        }
        if (n + k + 2 > FAPI_PATHLEN)
            break;
        o[n++] = '\\';
        for (k = 0; p[k] && p[k] != '\\' && p[k] != '/'; k++)
            o[n++] = p[k];
    }
    return n;
}

void real_path(const char *p, char *o)
{
    unsigned n = 0, base, d;
    if (p[0] && p[1] == ':') {
        d = (unsigned)(m_up(p[0]) - 'A');
        p += 2;
    } else
        d = DosQCurDisk();
    if (DosQSubst(d, o)) {
        o[0] = (char)('A' + d);
        o[1] = ':';
        n = 2;
    } else {
        while (o[n])
            n++;
        if (n && o[n - 1] == '\\')
            n--;
    }
    base = n;
    if (p[0] != '\\' && p[0] != '/' && DosQCurDirD(d, m_join) == 0)
        n = m_add(o, n, base, m_join + 2);      /* relativ               */
    o[m_add(o, n, base, p)] = 0;
}

int mounted(const char *path)
{
    unsigned i, k;
    int below = 0;
    real_path(path, m_real);
    for (i = 0; i < NMNT; i++) {
        if (DosQJoin(i, m_join))
            continue;
        for (k = 0; m_real[k] && m_same(m_join[k], m_real[k]); k++)
            ;
        if (m_real[k])
            continue;
        if (!m_join[k])
            return 1;
        if (m_join[k] == '\\')
            below = 2;
    }
    return below;
}
