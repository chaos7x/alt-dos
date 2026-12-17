/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SYSINFO - Systemangaben in der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf: Version und Build, Prozessor, Speicher, Auslagerungs-
 * datei, laufende Programme, Laufzeit, Bildschirm, BIOS, freier Platz des
 * Startlaufwerks - alle 2 s neu. Werte aus dem FAPI (DosSysInfo,
 * DosMemInfo, DosProc, DosFreeSpaceKB). FX-Prozess.
 */
#include "fapi.h"
#include "atgui.h"
#include "../build/version.h"

static HWND hmain;
static char ln[12][96];
static short nl;
static struct fapi_sysinfo si;
static struct fapi_meminfo mi;
static struct fapi_proc2 pr;
/* cpu = 3: auf main genau der 386 (486 meldet 4), auf 5.x (ohne CPU386)
   "386 oder neuer" - der 5.x-Kernel unterscheidet den 486 nicht */
#ifdef CPU386
#define T386  "80386"
#else
#define T386  "80386 oder neuer"
#endif

static struct fapi_cacheinfo ci;

static WORD slen(const char *s) { WORD n = 0; while (s[n]) n++; return n; }
static void cat(char *d, const char *s)
{
    d += slen(d);
    while ((*d++ = *s++) != 0)
        ;
}
static void fmtnum(char *d, DWORD v)    /* mit Punkten, ohne 32-Bit-Division */
{
    static const DWORD p10[] = { 1000000000UL, 100000000UL, 10000000UL, 1000000UL,
                                 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    short i, any = 0, k = 0;
    for (i = 0; i < 10; i++) {
        char c = '0';
        while (v >= p10[i]) { v -= p10[i]; c++; }
        if (c != '0' || any || i == 9) {
            if (any && (10 - i) % 3 == 0)
                d[k++] = '.';
            d[k++] = c;
            any = 1;
        }
    }
    d[k] = 0;
}
static void catn(char *d, DWORD v)
{
    fmtnum(d + slen(d), v);
}
static char *line(void)
{
    ln[nl][0] = 0;
    return ln[nl++];
}

static void collect(void)
{
    static DWORD fr[2];
    char *s;
    WORD v = DosGetVersion(), i, n = 0, box = 0;
    DWORD sec = 0;
    short d;
    nl = 0;
    s = line();
    cat(s, "AT-DOS ");
    catn(s, v >> 8);
    cat(s, ".");
    {
        char t[4];
        WORD m = v & 0xFF;
        t[0] = (char)('0' + m / 10 % 10); t[1] = (char)('0' + m % 10); t[2] = 0;
        cat(s, t);
    }
    cat(s, "  (Build " ATDOS_BUILD ", " ATDOS_REV ", " ATDOS_DATE ")");
    DosSysInfo(&si);
    s = line();
    cat(s, "Prozessor: ");
    cat(s, si.cpu >= 4 ? "80486 oder neuer" : si.cpu >= 3 ? T386 : "80286");
    cat(s, si.fpu == 0 ? ", kein Koprozessor" : si.fpu == 1 ? ", Koprozessor 287"
           : si.cpu < 3 ? ", Koprozessor 287XL"     /* 387-Befehle am 286 */
                        : ", Koprozessor 387");
    DosMemInfo(&mi);
    s = line();
    cat(s, "Arbeitsspeicher: ");
    catn(s, mi.total_kb32);
    cat(s, " KB, frei ");
    catn(s, mi.free_kb32);
    cat(s, " KB");
    /* der Cache waechst in den freien Speicher und gibt ihn bei Bedarf
       zurueck - "frei 0 KB" allein sieht nach vollem Speicher aus (MEM
       nennt es "Verfuegbar") */
    if (!DosCacheInfo(&ci) && ci.max_kb > ci.min_kb && ci.kb > ci.min_kb) {
        cat(s, ", verf\xFCgbar ");
        catn(s, mi.free_kb32 + ci.kb - ci.min_kb);
        cat(s, " KB");
    }
    s = line();
    if (mi.swap_kb) {
        cat(s, "Auslagerungsdatei: ");
        catn(s, mi.swap_kb);
        cat(s, " KB, belegt ");
        catn(s, mi.swapped_kb);
        cat(s, " KB");
    } else
        cat(s, "Auslagerungsdatei: keine");
    if (mi.box_kb) {
        s = line();
        cat(s, "DOS-Boxen: ");
        catn(s, mi.box_kb);
        cat(s, " KB");
    }
    for (i = 0; i < 96; i++) {
        if (FAPI_FAILED(DosProc(PROC_INFO2, i, &pr)))
            break;
        if (!pr.p.state)
            continue;
        n++;
        if (pr.p.kind)
            box++;
        if (pr.p.flags & PROC_SELF)
            sec = pr.now;
    }
    s = line();
    cat(s, "Laufende Programme: ");
    catn(s, n);
    if (box) {
        cat(s, " (davon DOS-Boxen ");
        catn(s, box);
        cat(s, ")");
    }
    {                                           /* Takte -> Minuten     */
        WORD min = 0;
        while (sec >= 6000UL) { sec -= 6000UL; min++; }
        s = line();
        cat(s, "Laufzeit: ");
        if (min >= 60) {
            catn(s, min / 60);
            cat(s, " Std. ");
        }
        catn(s, min % 60);
        cat(s, " Min.");
    }
    s = line();
    cat(s, "Bildschirm: ");
    catn(s, GuiGetSystemMetrics(SM_CXSCREEN));
    cat(s, " \xD7 ");
    catn(s, GuiGetSystemMetrics(SM_CYSCREEN));
    {                                   /* Farbtiefe wie CONTROL        */
        short bp = GuiGetDeviceCaps(0, 12); /* BITSPIXEL                    */
        cat(s, bp >= 32 ? " Punkte, True Color (32 Bit)" :
               bp >= 24 ? " Punkte, True Color (24 Bit)" :
               bp >= 16 ? " Punkte, High Color (16 Bit)" :
               bp >= 8 ? " Punkte, 256 Farben" : " Punkte, 16 Farben");
    }
    s = line();
    cat(s, "BIOS: ");
    si.bios_name[40] = 0;
    {
        static char a[64];
        GuiOemToAnsi(si.bios_name, a);
        cat(s, a);
    }
    s = line();
    cat(s, "BIOS-Datum: ");
    si.bios_date[8] = 0;
    cat(s, si.bios_date);
    d = DosQCurDisk();
    s = line();
    cat(s, "Laufwerk ");
    {
        char t[3];
        t[0] = (char)('A' + d); t[1] = ':'; t[2] = 0;
        cat(s, t);
    }
    if (!FAPI_FAILED(DosFreeSpaceKB(d, fr))) {
        cat(s, " frei: ");
        catn(s, fr[1]);
        cat(s, " KB");
    }
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    short i;
    switch (m) {
    case WM_CREATE:
        GuiSetTimer(h, 1, 2000);
        return 0;
    case WM_TIMER: {                    /* nur geaenderte Zeilen neu - das
                                           ganze Fenster blinkte auf dem 386 */
        static char old[12][96];
        short on = nl, k;
        RECT r;
        for (i = 0; i < nl; i++)
            for (k = 0; (old[i][k] = ln[i][k]) != 0; k++)
                ;
        collect();
        GuiGetClientRect(h, &r);
        for (i = 0; i < nl || i < on; i++) {
            for (k = 0; i < nl && i < on && ln[i][k] == old[i][k] && ln[i][k]; k++)
                ;
            if (i < nl && i < on && ln[i][k] == old[i][k])
                continue;               /* gleich                        */
            r.top = 8 + i * 18;
            r.bottom = r.top + 18;
            GuiInvalidateRect(h, &r, 1);
        }
        return 0;
    }
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiSetBkMode(dc, TRANSPARENT);
        for (i = 0; i < nl; i++)
            GuiTextOut(dc, 10, 8 + i * 18, ln[i], -1);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    if (!GuiInit("SYSINFO")) {
        puts("SYSINFO l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    collect();
    GuiRegisterClass("SysInfo", mainproc, 0, GuiGetStockObject(WHITE_BRUSH), 0, 0);
    hmain = GuiCreateWindow(0, "SysInfo", "Systeminfo", WS_OVERLAPPEDWINDOW, 60, 60, 520,
                            8 + 18 * 12 + 50, 0, 0, 0);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
