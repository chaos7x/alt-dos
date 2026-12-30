/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Werte aus .INI-Dateien lesen, fuer native Programme (Dienst, TERM) */
#ifndef INI_H
#define INI_H

#define MAXINI  32768

static uint32_t low(int c) { return (uint32_t)(c >= 'A' && c <= 'Z' ? c + 32 : c); }
static const char *skip(const char *s, const char *e)
{
    while (s < e && (*s == ' ' || *s == '\t'))
        s++;
    return s;
}
/* s beginnt mit key, danach end: Stelle dahinter, sonst 0 */
static const char *after(const char *s, const char *e, const char *key, char end)
{
    while (s < e && *key && low(*s) == low(*key))
        s++, key++;
    s = skip(s, e);
    return !*key && s < e && *s == end ? s + 1 : 0;
}
/* Wert nach out, ohne Leerzeichen am Rand; 0 = gibt es nicht */
static int get(const char *s, const char *e, const char *sec, const char *key, char *out,
               unsigned max)
{
    const char *v = 0, *z;
    int in = 0;
    unsigned n = 0;
    for (; s < e; s = z + 1) {
        for (z = s; z < e && *z != '\n'; z++)
            ;
        s = skip(s, z);
        if (s < z && *s == '[')
            in = after(s + 1, z, sec, ']') != 0;
        else if (in && (v = after(s, z, key, '=')) != 0)
            break;
    }
    if (!v)
        return 0;
    for (v = skip(v, z); v < z && *v != '\r' && n < max - 1; )
        out[n++] = *v++;
    while (n && out[n - 1] == ' ')
        n--;
    out[n] = 0;
    return 1;
}
/* bis zu n Zahlen; wie viele es waren */
static unsigned numbers(const char *s, uint32_t *v, unsigned n)
{
    unsigned k = 0;
    while (k < n) {
        while (*s && (*s < '0' || *s > '9'))
            s++;
        if (!*s)
            break;
        for (v[k] = 0; *s >= '0' && *s <= '9'; s++)
            v[k] = v[k] * 10 + (uint32_t)(*s - '0');
        k++;
    }
    return k;
}

static char *load(const char *path, unsigned len, uint32_t *n)
{
    int32_t h = nk3(NK_OPEN, path, len, 0), r, m;
    *n = 0;
    if (h < 0)
        return 0;
    m = nk3(NK_MEM_ALLOC, 0, MAXINI, NKP_R | NKP_W);
    if (m < 0 && m > -4096)
        m = 0;
    while (m && *n < MAXINI &&
           (r = nk5(NK_READ, h, NK_U((char *)m + *n), MAXINI - *n, NK_POS, NK_POS)) > 0)
        *n += (uint32_t)r;
    nk1(NK_CLOSE, h);
    return (char *)m;
}
#endif
