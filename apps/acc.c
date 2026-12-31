/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * acc.c - gemeinsame Hilfen der Zubehoerprogramme (acc.h)
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "acc.h"

static char sep[12];

long acc_gray(WORD dc, DWORD lp)
{
    if (HIWORD(lp) != CTLCOLOR_BTN && HIWORD(lp) != CTLCOLOR_STATIC)
        return 0;
    GuiSetBkColor(dc, RGB(192, 192, 192));
    return GuiGetStockObject(LTGRAY_BRUSH);
}

char *acc_num(char *p, WORD v, int zwei)
{
    if (v >= 10000) *p++ = (char)('0' + v / 10000);
    if (v >= 1000) *p++ = (char)('0' + v / 1000 % 10);
    if (v >= 100) *p++ = (char)('0' + v / 100 % 10);
    if (zwei || v >= 10) *p++ = (char)('0' + v / 10 % 10);
    *p++ = (char)('0' + v % 10);
    *p = 0;
    return p;
}

static void intl(const char *key, const char *def, char *d, short n)
{
    GuiGetProfile("WIN.INI", "intl", key, def, d, n);
}

/* die Angaben werden einmal gelesen: Listen zeigen viele Zeiten */
static BYTE t_ok, t24, t_sep;
static char t_am[10], t_pm[10];

char *acc_time(char *p, WORD min)
{
    WORD hh = min / 60;
    const char *s;
    if (!t_ok) {
        t_ok = 1;
        t24 = (BYTE)GuiGetProfileInt("WIN.INI", "intl", "iTime", 1);
        intl("sTime", ":", sep, 2);
        t_sep = sep[0] ? sep[0] : ':';
        intl("s1159", "", t_am, sizeof(t_am));
        intl("s2359", "", t_pm, sizeof(t_pm));
    }
    p = t24 ? acc_num(p, hh, 1) : acc_num(p, hh % 12 ? hh % 12 : 12, 0);
    *p++ = t_sep;
    p = acc_num(p, min % 60, 1);
    s = hh >= 12 ? t_pm : t_am;
    if (*s && !t24) {
        *p++ = ' ';
        while (*s)
            *p++ = *s++;
        *p = 0;
    }
    return p;
}

WORD acc_mdays(WORD y, WORD m)
{
    static const BYTE t[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2 && !(y & 3) && (y % 100 || !(y % 400)))
        return 29;
    return t[m - 1];
}

WORD acc_days(WORD y, WORD m, WORD d)
{
    WORD n = 0, i;
    for (i = 1980; i < y; i++)
        n += acc_mdays(i, 2) == 29 ? 366 : 365;
    for (i = 1; i < m; i++)
        n += acc_mdays(y, i);
    return n + d - 1;
}

void acc_date(WORD day, WORD *y, WORD *m, WORD *d)
{
    WORD n;
    for (*y = 1980; day >= (n = acc_mdays(*y, 2) == 29 ? 366 : 365); ++*y)
        day -= n;
    for (*m = 1; day >= (n = acc_mdays(*y, *m)); ++*m)
        day -= n;
    *d = day + 1;
}

WORD acc_wday(WORD day) { return (day + 1) % 7; }       /* 1.1.1980: Dienstag */

char *acc_sdate(char *p, WORD day)
{
    static char pic[40];
    WORD y, m, d, i, k = 0, v[3], order = GuiGetProfileInt("WIN.INI", "intl", "iDate", 1);
    acc_date(day, &y, &m, &d);
    intl("sShortDate", "", pic, sizeof(pic));
    for (i = 0; pic[i]; i++)
        k += pic[i] == 'y';
    if (k && k <= 2)
        y %= 100;
    v[order == 1 ? 0 : order == 2 ? 2 : 1] = d;
    v[order == 0 ? 0 : 1] = m;
    v[order == 2 ? 0 : 2] = y;
    intl("sDate", ".", sep, 2);
    for (i = 0; i < 3; i++) {
        if (i) *p++ = sep[0] ? sep[0] : '.';
        p = acc_num(p, v[i], 1);
    }
    return p;
}

void acc_now(WORD *day, WORD *min)
{
    static unsigned short dt[2];        /* WORD hat in der 7.x 32 Bit     */
    DosGetDateTime(dt);
    *day = acc_days(1980 + (dt[0] >> 9), (dt[0] >> 5) & 15, dt[0] & 31);
    *min = (dt[1] >> 11) * 60 + ((dt[1] >> 5) & 63);
}

unsigned short acc_rnd(void)
{
    static DWORD seed;
    static BYTE ok;
    if (!ok) {                          /* der Vorrat gibt oft nur wenige Byte */
        static DWORD r[4];
        static WORD dt[8];
        ok = 1;
        fapi_call(FAPI_RANDOM, (WORD)r, sizeof(r), 0);
        DosGetDateTime(dt);
        seed = r[0] ^ r[1] ^ r[2] ^ r[3] ^ *(DWORD *)dt ^ *(DWORD *)(dt + 2);
    }
    seed = seed * 69069UL + 1;
    return (unsigned short)(seed >> 16);
}

/* ---- Drucken -------------------------------------------------------------- */
BOOL acc_popen(struct accpr *p, HWND owner, const char *title)
{
    p->dc = GuiCreateDC(0, "", 0);
    p->page = 0;
    p->open = p->err = 0;
    if (!p->dc) {
        GuiMessageBox(owner, "Es ist kein Drucker eingerichtet.", "Drucken",
                      MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    p->dpix = GuiGetDeviceCaps(p->dc, LOGPIXELSX);
    p->dpiy = GuiGetDeviceCaps(p->dc, LOGPIXELSY);
    if (p->dpix < 50) p->dpix = 300;
    if (p->dpiy < 50) p->dpiy = 300;
    p->w = GuiGetDeviceCaps(p->dc, HORZRES);
    p->h = GuiGetDeviceCaps(p->dc, VERTRES);
    GuiSetBkMode(p->dc, TRANSPARENT);
    if (GuiStartDoc(p->dc, title) <= 0)
        p->err = 1;
    return 1;
}

void acc_ppage(struct accpr *p)
{
    if (p->open || p->err)
        return;
    if (GuiStartPage(p->dc) <= 0) {
        p->err = 1;
        return;
    }
    p->open = 1;
    p->page++;
}

void acc_pend(struct accpr *p)
{
    if (!p->open)
        return;
    p->open = 0;
    if (GuiEndPage(p->dc) <= 0)
        p->err = 1;
}

void acc_pclose(struct accpr *p, HWND owner)
{
    acc_pend(p);
    if (!p->err)
        GuiEndDoc(p->dc);
    GuiSelectObjectB(p->dc, GuiGetStockObject(SYSTEM_FONT));
    GuiDeleteDC(p->dc);
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
    if (p->err)
        GuiMessageBox(owner, "Das Dokument lie\xDF sich nicht drucken.", "Drucken",
                      MB_OK | MB_ICONEXCLAMATION);
}

HFONT acc_font(const char *face, WORD pt10, short dpi, BYTE bold, BYTE ital, BYTE under)
{
    static LOGFONT lf;
    lf.lfHeight = -(short)(((DWORD)pt10 * (WORD)dpi + 360) / 720);
    lf.lfWeight = bold ? 700 : 400;
    lf.lfItalic = ital;
    lf.lfUnderline = under;
    scopy(lf.lfFaceName, face, sizeof(lf.lfFaceName));
    return GuiCreateFontIndirect(&lf);
}
