/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Einstellungen (Systemsteuerung)
 *
 * Gelten tun sie beim Anzeigedienst, sofort und fuer alle Programme (DM_SET).
 * WIN.INI schreibt GuiSysParam wie in der 6.x nur, wenn ini es sagt. */
#include "gi.h"

DWORD GuiGetLookColor(int i)            /* ohne das, was einzeln geaendert ist */
{
    return i >= 0 && i < NCOLOR ? SWAPC(dsp_plain()->color[i]) : 0;
}
void GuiSetSysColors(int n, const int *idx, const DWORD *val)
{
    struct dm_set s;
    if (!dsp_ask(&s))
        return;
    while (n-- > 0)
        if (idx[n] >= 0 && idx[n] < NCOLOR)
            s.color[idx[n]] = val[n] == LOOK_COLOR ? DC_NONE : SWAPC(val[n]);
    dsp_set(&s);
}
void GuiSetDoubleClickTime(WORD ms)
{
    struct dm_set s;
    if (!dsp_ask(&s))
        return;
    s.click_ms = (uint16_t)(ms ? ms : 500);
    dsp_set(&s);
}
BOOL GuiSwapMouseButton(BOOL on)
{
    struct dm_set s;
    BOOL was;
    if (!dsp_ask(&s))
        return 0;
    was = s.swap;
    s.swap = on != 0;
    dsp_set(&s);
    return was;
}
void GuiSetCaretBlinkTime(WORD ms) { (void)ms; }        /* sie blinkt nicht */

static void keep(WORD ini, const char *sec, const char *key, int v)
{
    char t[12], *p = t + sizeof t;
    if (!(ini & 1))
        return;
    *--p = 0;
    do
        *--p = (char)('0' + v % 10);
    while (v /= 10);
    GuiWriteProfile("WIN.INI", sec, key, p);
}
BOOL GuiSysParam(WORD act, WORD p, const void *pv, WORD n, WORD ini)
{
    struct dm_set s;
    const int16_t *m = pv;               /* short der Programme hat 16 Bit */
    const char *t = pv;
    char name[sizeof s.saver];
    int i;
    (void)n;
    if (!dsp_ask(&s))
        return 0;
    switch (act) {
    case SPI_SETMOUSE:                  /* zwei Schwellen und die Stufe */
        s.near = (uint16_t)m[0];
        s.far = (uint16_t)m[1];
        s.speed = (uint8_t)m[2];
        keep(ini, "windows", "MouseThreshold1", m[0]);
        keep(ini, "windows", "MouseThreshold2", m[1]);
        keep(ini, "windows", "MouseSpeed", m[2]);
        break;
    case SPI_SETSCREENSAVETIMEOUT:
        if (s.saver_s)
            s.saver_s = (uint16_t)p;
        keep(ini, "windows", "ScreenSaveTimeOut", (int)p);
        break;
    case SPI_SETSCREENSAVEACTIVE:       /* welcher, steht schon in SYSTEM.INI */
        s.saver_s = p ? (uint16_t)GuiGetProfileInt("WIN.INI", "windows", "ScreenSaveTimeOut", 300) : 0;
        memset(s.saver, 0, sizeof s.saver);
        GuiGetProfile("SYSTEM.INI", "boot", "SCRNSAVE.EXE", "", name, sizeof name);
        lib_utf8(s.saver, sizeof s.saver, plain(name));
        keep(ini, "windows", "ScreenSaveActive", p != 0);
        break;
    case SPI_SETDESKPATTERN:            /* acht Zahlen oder "(None)" */
        memset(s.pattern, 0, sizeof s.pattern);
        for (i = 0; i < 8; i++) {
            while (*t == ' ')
                t++;
            if (*t < '0' || *t > '9')
                break;
            for (; *t >= '0' && *t <= '9'; t++)
                s.pattern[i] = (uint8_t)(s.pattern[i] * 10 + (*t - '0'));
        }
        if (ini & 1)
            GuiWriteProfile("WIN.INI", "Desktop", "Pattern", pv);
        break;
    case SPI_SETDESKWALLPAPER:
        memset(s.wallpaper, 0, sizeof s.wallpaper);
        s.wall = 0;
        if (*t && *t != '(') {
            if (s_len(t) >= (int)sizeof s.wallpaper)
                return 0;
            lib_utf8(s.wallpaper, sizeof s.wallpaper, plain(t));
            s.wall = GuiGetProfileInt("WIN.INI", "Desktop", "TileWallpaper", 0) ? 2 : 1;
        }
        if (ini & 1)
            GuiWriteProfile("WIN.INI", "Desktop", "Wallpaper", pv);
        break;
    default:
        return 0;
    }
    dsp_set(&s);
    return 1;
}
