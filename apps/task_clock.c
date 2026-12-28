/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CLOCK - Uhr der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf: Zifferblatt mit Stunden-, Minuten- und Sekundenzeiger,
 * darunter Uhrzeit und Datum. Gezeichnet in ein Speicherbild und dann auf
 * einmal kopiert (kein Flackern). Das FAPI liefert die Zeit im FAT-Format
 * (2-s-Schritte) - die Sekunden zaehlt die Uhr mit DosQTicks selbst weiter
 * und gleicht sich an jedem Wechsel der FAT-Zeit neu ab. FX-Prozess.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"

static HWND hmain;
static WORD fdate, ftime;               /* zuletzt gelesene FAT-Zeit    */
static short hh, mm, ss;                /* angezeigte Zeit               */
static WORD lastt, acc;                 /* DosQTicks, Rest in 1/100 s    */

/* sin(i * 6 Grad) * 127, i = 0..14 (Viertelkreis) */
static const signed char sn[16] = {
    0, 13, 26, 39, 52, 64, 75, 85, 94, 103, 110, 116, 121, 124, 126, 127
};
static short sin60(short i)             /* i = 0..59                    */
{
    i %= 60;
    if (i < 0) i += 60;
    if (i <= 15) return sn[i];
    if (i <= 30) return sn[30 - i];
    if (i <= 45) return -sn[i - 30];
    return -sn[60 - i];
}
static short cos60(short i) { return sin60(i + 15); }

static void two(char *d, WORD v)
{
    d[0] = (char)('0' + v / 10 % 10);
    d[1] = (char)('0' + v % 10);
}

static void tick(void)
{
    static WORD dt[2];
    WORD now = DosQTicks(), d = now - lastt;
    lastt = now;
    DosGetDateTime(dt);
    if (dt[1] != ftime || dt[0] != fdate) {     /* neue 2-s-Stufe: abgleichen */
        fdate = dt[0];
        ftime = dt[1];
        hh = ftime >> 11;
        mm = ftime >> 5 & 63;
        ss = (ftime & 31) * 2;
        acc = 0;
        return;
    }
    acc += d;
    while (acc >= 100 && ss < 59) {             /* bis zur naechsten Stufe */
        acc -= 100;
        ss++;
    }
}

static void hand(HDC dc, short cx, short cy, short pos, short len, short w, DWORD c)
{
    HPEN p = GuiCreatePen(PS_SOLID, w, c), o;
    o = GuiSelectObject(dc, p);
    GuiMoveTo(dc, cx, cy);
    GuiLineTo(dc, cx + (len * sin60(pos) / 128),
              cy - (len * cos60(pos) / 128));
    GuiSelectObject(dc, o);
    GuiDeleteObject(p);
}

static HBITMAP cbm;                     /* Bild der Uhr (wird behalten) */
static short cbw, cbh;

static void paint(HWND h)
{
    static const char *wt[] = { "Sonntag", "Montag", "Dienstag", "Mittwoch\0",
                                "Donnerstag", "Freitag", "Samstag\0" };
    static const char *mo[] = { ". Januar", ". Februar", ". M\xE4rz", ". April", ". Mai", ". Juni",
                                ". Juli", ". August", ". September", ". Oktober", ". November",
                                ". Dezember" };
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps), md;
    HBITMAP bm, ob;
    RECT r, f;
    short cx, cy, rad, i, w, hgt;
    char t[48];
    WORD y, m, d, k, wd;
    GuiGetClientRect(h, &r);
    w = r.right;
    hgt = r.bottom;
    md = GuiCreateCompatibleDC(dc);
    if (cbm && (cbw != w || cbh != hgt)) {
        GuiDeleteObject(cbm);
        cbm = 0;
    }
    if (!cbm) {                                 /* Bild behalten, solange */
        cbm = GuiCreateCompatibleBitmap(dc, w, hgt);   /* die Groesse gilt */
        cbw = w;
        cbh = hgt;
    }
    bm = cbm;
    if (!bm) {                                  /* kein Speicher: direkt */
        GuiDeleteDC(md);
        md = dc;
    } else
        ob = GuiSelectObject(md, bm);
    GuiFillRect(md, &r, GuiGetStockObject(LTGRAY_BRUSH));
    cx = w / 2;
    cy = (hgt - 40) / 2 + 4;
    rad = (w < hgt - 40 ? w : hgt - 40) / 2 - 8;
    if (rad < 20) rad = 20;
    GuiSelectObject(md, GuiGetStockObject(WHITE_BRUSH));
    GuiEllipse(md, cx - rad, cy - rad, cx + rad, cy + rad);
    for (i = 0; i < 60; i += 5) {               /* Stundenstriche        */
        short a = rad - (i % 15 ? 6 : 10);
        GuiMoveTo(md, cx + (a * sin60(i) / 128), cy - (a * cos60(i) / 128));
        GuiLineTo(md, cx + ((rad - 2) * sin60(i) / 128),
                  cy - ((rad - 2) * cos60(i) / 128));
    }
    hand(md, cx, cy, (hh % 12) * 5 + mm / 12, rad * 5 / 10, 3, RGB(0, 0, 128));
    hand(md, cx, cy, mm, rad * 8 / 10, 2, RGB(0, 0, 0));
    hand(md, cx, cy, ss, rad * 9 / 10, 1, RGB(192, 0, 0));
    /* Uhrzeit und Datum */
    two(t, hh); t[2] = ':'; two(t + 3, mm); t[5] = ':'; two(t + 6, ss); t[8] = 0;
    GuiSetBkMode(md, TRANSPARENT);
    f.left = 0; f.right = w; f.top = hgt - 36; f.bottom = hgt - 18;
    GuiDrawTextB(md, t, -1, &f, DT_CENTER | DT_SINGLELINE);
    y = 1980 + (fdate >> 9);
    m = fdate >> 5 & 15;
    d = fdate & 31;
    {                                           /* Wochentag (Zeller)    */
        WORD yy = y, mm2 = m;
        if (mm2 < 3) { mm2 += 12; yy--; }
        wd = (d + (13 * (mm2 + 1)) / 5 + yy % 100 + (yy % 100) / 4 + (yy / 100) / 4 +
              5 * (yy / 100) + 6) % 7;          /* 0 = Sonntag           */
    }
    k = 0;
    if (m >= 1 && m <= 12) {
        const char *s = wt[wd];
        while (*s) t[k++] = *s++;
        t[k++] = ','; t[k++] = ' ';
        if (d >= 10) t[k++] = (char)('0' + d / 10);
        t[k++] = (char)('0' + d % 10);
        s = mo[m - 1];
        while (*s) t[k++] = *s++;
        t[k++] = ' ';
        t[k++] = (char)('0' + y / 1000); t[k++] = (char)('0' + y / 100 % 10);
        two(t + k, y % 100); k += 2;
    }
    t[k] = 0;
    f.top = hgt - 18; f.bottom = hgt - 2;
    GuiDrawTextB(md, t, -1, &f, DT_CENTER | DT_SINGLELINE);
    if (bm) {
        GuiBitBlt(dc, 0, 0, w, hgt, md, 0, 0, SRCCOPY);
        GuiSelectObject(md, ob);
        GuiDeleteDC(md);
    }
    GuiEndPaint(h, &ps);
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static short lsec = -1;
    switch (m) {
    case WM_CREATE:
        GuiSetTimer(h, 1, 250);
        return 0;
    case WM_TIMER:
        tick();
        if (ss != lsec) {
            lsec = ss;
            GuiInvalidateRect(h, 0, 0);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;                               /* Bild deckt alles      */
    case WM_PAINT:
        paint(h);
        return 0;
    case WM_SIZE:
        GuiInvalidateRect(h, 0, 0);
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        if (cbm)
            GuiDeleteObject(cbm);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    if (!GuiInit("UHR")) {
        puts("UHR l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    lastt = DosQTicks();
    tick();
    GuiRegisterClass("Uhr\0\0", mainproc, CS_HREDRAW | CS_VREDRAW, 0, 0, 0);
    hmain = GuiCreateWindow(0, "Uhr\0\0", "Uhr\0\0", WS_OVERLAPPEDWINDOW, 390, 40, 248, 270, 0, 0, 0);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiHelpKey(HLP_CLOCK);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
