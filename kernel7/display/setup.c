/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Anzeigedienst: Einstellungen aus WIN.INI und SYSTEM.INI
 *
 * Dieselben Schluessel wie bei Windows 3.1. Gelesen wird nur beim Start; danach
 * schreibt die Systemsteuerung die Datei und sagt es dem Dienst mit DM_SET. */
#include "display.h"
#include "../include/setkeys.h"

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

static void utf(char *s, unsigned max)  /* aus der Datei: CP437 */
{
    char t[80];
    unsigned i, n = 0;
    for (i = 0; s[i] && n + 4 < max; i++)
        n += utf8_put(t + n, cp437_uni((uint8_t)s[i]));
    t[n] = 0;
    memcpy(s, t, n + 1);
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

void setup_read(struct dm_set *s)
{
    static const char *const color[NCOLOR] = SET_COLORS;
    static const char win[] = "C:/DOS/WIN.INI", sys[] = "C:/DOS/SYSTEM.INI";
    char t[80], *b, *e;
    uint32_t v[8], n, on = 0;
    unsigned i;

    memset(s, 0, sizeof *s);
    for (i = 0; i < NCOLOR; i++)
        s->color[i] = DC_NONE;
    s->click_ms = 400;
    b = load(win, sizeof win - 1, &n);
    if (b) {
        e = b + n;
#define NUM(sec, key, k) (get(b, e, sec, key, t, sizeof t) && numbers(t, v, k) == k)
        for (i = 0; i < NCOLOR; i++)
            if (NUM("colors", color[i], 3))
                s->color[i] = (v[0] & 255) << 16 | (v[1] & 255) << 8 | (v[2] & 255);
        if (NUM("windows", "DoubleClickSpeed", 1) && v[0] >= 100 && v[0] <= 5000)
            s->click_ms = (uint16_t)v[0];
        if (NUM("windows", "MouseSpeed", 1) && v[0] <= 2)
            s->speed = (uint8_t)v[0];
        if (NUM("windows", "MouseThreshold1", 1))
            s->near = (uint16_t)v[0];
        if (NUM("windows", "MouseThreshold2", 1))
            s->far = (uint16_t)v[0];
        if (NUM("windows", "SwapMouseButtons", 1))
            s->swap = v[0] != 0;
        if (NUM("windows", "ScreenSaveActive", 1))
            on = v[0];
        if (on && NUM("windows", "ScreenSaveTimeOut", 1) && v[0] <= 36000)
            s->saver_s = (uint16_t)v[0];
        if (NUM("windows", "KeyboardSpeed", 1) && v[0] <= 31) {
            n = 31 - v[0];
            n |= NUM("windows", "KeyboardDelay", 1) ? (v[0] & 3) << 5 : 1 << 5;
            nk1(NK_KEYRATE, n);
        }
        if (NUM("desktop", "Pattern", 8))
            for (i = 0; i < 8; i++)
                s->pattern[i] = (uint8_t)v[i];
        if (get(b, e, "desktop", "Wallpaper", t, sizeof s->wallpaper) && *t && *t != '(') {
            memcpy(s->wallpaper, t, sizeof s->wallpaper);
            s->wall = NUM("desktop", "TileWallpaper", 1) && v[0] ? 2 : 1;
        }
        utf(s->wallpaper, sizeof s->wallpaper);
        nk2(NK_MEM_FREE, b, 0);
    }
    b = load(sys, sizeof sys - 1, &n);
    if (b) {
        get(b, b + n, "boot", "SCRNSAVE.EXE", s->saver, sizeof s->saver);
        utf(s->saver, sizeof s->saver);
        nk2(NK_MEM_FREE, b, 0);
    }
}
