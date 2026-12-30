/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CLIPTEST - prueft Zwischenablage und GuiUnregisterClass fuer eigene
 * GUI-Programme (atgui.h, guiclip.c, docs/SDK-DDK.md Punkt 7).
 *
 * Teil 1 allein, Teil 2 mit dem Win16-Programm CLIPW16.EXE (gui/demo) im
 * selben Verzeichnis: CLIPTEST legt ab, CLIPW16 liest und legt selbst ab,
 * CLIPTEST liest. Teil 3 (CLIPTEST /R, startet sich selbst): die Daten
 * ueberleben das Ende des Programms, das sie abgelegt hat.
 * Protokoll CLIPTEST.LOG bzw. CLIPTES2.LOG (Zeilen "OK ..."/"FEHLER
 * ...") im aktuellen Verzeichnis; CLIPTEST /X beendet am Schluss die Oberflaeche.
 */
#include "fapi.h"
#include "atgui.h"

#define BIG1 100000UL                   /* CLIPTEST -> CLIPW16            */
#define BIG2 70001UL                    /* CLIPW16 -> CLIPTEST            */
#define STEP 6000

static HWND hmain;
static WORD f_big, f_late, f_back;      /* eigene Formate                 */
static WORD late, destroyed, drawn;
static int lf, bad;
static char num[8];
static BYTE part[STEP];

static WORD len(const char *s) { WORD n = 0; while (s[n]) n++; return n; }
static int same(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static void out(const char *s) { DosWrite(lf, s, len(s)); }
static void res(const char *what, int ok, WORD v)
{
    int i = 6;
    out(ok ? "OK " : "FEHLER ");
    out(what);
    num[7] = 0;
    num[6] = 0;
    do num[--i] = (char)('0' + v % 10); while ((v /= 10) != 0 && i);
    out(" (");
    out(num + i);
    out(")\r\n");
    if (!ok)
        bad++;
}
/* Muster der grossen Bloecke: haengt an der Stelle, auch ueber 64 KB */
static BYTE pat(DWORD o) { return (BYTE)(LOWORD(o) ^ LOWORD(o) >> 7 ^ HIWORD(o) * 37); }

static int put_big(WORD f, DWORD n)
{
    DWORD o;
    WORD i, k;
    for (o = 0; o < n; o += k) {
        k = n - o > STEP ? STEP : (WORD)(n - o);
        for (i = 0; i < k; i++)
            part[i] = pat(o + i);
        if (!GuiSetClipboardPart(f, n, o, part, k))
            return 0;
    }
    return 1;
}
static int chk_big(WORD f, DWORD n)
{
    DWORD o;
    WORD i, k;
    if (GuiGetClipboardSize(f) < n)
        return 0;
    for (o = 0; o < n; o += k) {
        k = n - o > STEP ? STEP : (WORD)(n - o);
        if (GuiGetClipboardData(f, o, part, k) != k)
            return 0;
        for (i = 0; i < k; i++)
            if (part[i] != pat(o + i))
                return 0;
    }
    return 1;
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (m == WM_RENDERFORMAT && wp == f_late) {
        late++;
        GuiSetClipboardData(f_late, "spaet", 6);
        return 0;
    }
    if (m == WM_DESTROYCLIPBOARD)
        destroyed++;
    if (m == WM_DRAWCLIPBOARD)
        drawn++;
    return GuiDefWindowProc(h, m, wp, lp);
}

/* Nachrichten bedienen, bis *v den Wert w erreicht oder ms um sind */
static int pump(WORD *v, WORD w, WORD ms)
{
    MSG m;
    WORD t = DosQTicks();
    while ((!v || *v < w) && (WORD)(DosQTicks() - t) < ms / 10) {
        while (GuiPeekMessage(&m, 0, 0, 0, 1))
            GuiDispatchMessage(&m);
        DosSleep(20);
    }
    return v && *v >= w;
}

static void classes(void)
{
    HWND h;
    res("Klasse anmelden", GuiRegisterClass("ClipKl", mainproc, 0, 0, 0, 0) != 0, 0);
    h = GuiCreateWindow(0, "ClipKl", "x", WS_POPUP, 0, 0, 10, 10, 0, 0, 0);
    res("Fenster der Klasse", h != 0, 0);
    res("Abmelden mit Fenster abgelehnt", !GuiUnregisterClass("ClipKl"), 0);
    GuiDestroyWindow(h);
    res("Abmelden ohne Fenster", GuiUnregisterClass("ClipKl"), 0);
    res("zweimal Abmelden abgelehnt", !GuiUnregisterClass("ClipKl"), 0);
    h = GuiCreateWindow(0, "ClipKl", "x", WS_POPUP, 0, 0, 10, 10, 0, 0, 0);
    res("kein Fenster ohne Klasse", h == 0, 0);
    res("wieder anmelden", GuiRegisterClass("ClipKl", mainproc, 0, 0, 0, 0) != 0, 0);
    res("wieder abmelden", GuiUnregisterClass("ClipKl"), 0);
    res("Systemklasse bleibt", !GuiUnregisterClass("BUTTON"), 0);
}

static void alone(void)
{
    static const char ansi[] = "Gr\xF6\xDF" "e \xC4";
    static const char oem[] = "Gr\x94\xE1" "e \x8E";
    static char b[40];
    WORD n;
    res("Setzen ohne Oeffnen abgelehnt", !GuiSetClipboardData(CF_TEXT, ansi, sizeof(ansi)), 0);
    res("Oeffnen", GuiOpenClipboard(hmain), 0);
    res("Leeren", GuiEmptyClipboard(), 0);
    res("Besitzer", GuiGetClipboardOwner() == hmain, 0);
    res("leer", GuiCountClipboardFormats() == 0 && !GuiGetClipboardSize(CF_TEXT), 0);
    res("Text ohne 0 ablegen", GuiSetClipboardData(CF_TEXT, ansi, sizeof(ansi) - 1), 0);
    res("zuviel abgelehnt", !GuiSetClipboardPart(CF_DIB, 4, 0, ansi, 5), 0);
    res("Bitmap als Daten abgelehnt", !GuiSetClipboardData(CF_BITMAP, ansi, 4), 0);
    res("Schliessen", GuiCloseClipboard(), 0);
    res("Format da", GuiIsClipboardFormatAvailable(CF_TEXT) &&
                     GuiIsClipboardFormatAvailable(CF_OEMTEXT) &&
                     !GuiIsClipboardFormatAvailable(CF_DIB), 0);
    n = DosClipGet(0, b, sizeof(b) - 1);
    b[FAPI_FAILED(n) ? 0 : n] = 0;
    res("DosClipGet sieht den Text", same(b, oem), n);
    GuiOpenClipboard(hmain);
    n = GuiGetClipboardData(CF_TEXT, 0, b, sizeof(b));
    res("CF_TEXT", n == sizeof(ansi) && same(b, ansi), n);
    n = GuiGetClipboardData(CF_OEMTEXT, 0, b, sizeof(b));
    res("CF_OEMTEXT", n == sizeof(oem) && same(b, oem), n);
    n = GuiGetClipboardData(CF_TEXT, 2, b, 3);
    res("Stueck aus der Mitte", n == 3 && b[0] == ansi[2] && b[2] == ansi[4], n);
    res("hinter dem Ende", !GuiGetClipboardData(CF_TEXT, 100, b, 3), 0);
    res("Aufzaehlen", GuiEnumClipboardFormats(0) == CF_TEXT &&
                      GuiEnumClipboardFormats(CF_TEXT) == CF_OEMTEXT &&
                      !GuiEnumClipboardFormats(CF_OEMTEXT), 0);
    GuiCloseClipboard();
    DosClipPut(0, oem, 3);
    res("DosClipPut kommt an", GuiIsClipboardFormatAvailable(CF_TEXT), 0);
    GuiOpenClipboard(hmain);
    n = GuiGetClipboardData(CF_TEXT, 0, b, sizeof(b));
    res("Text daraus", n == 4 && same(b, "Gr\xF6"), n);
    GuiCloseClipboard();
}

/* Dateiform, Masse und Zeichnen (6.9, gui/clipvw.c) */
static BYTE f1[400], f2[400];
static BOOL gleich(DWORD n)
{
    WORD i;
    for (i = 0; i < (WORD)n; i++)
        if (f1[i] != f2[i])
            return 0;
    return 1;
}
static short zeig(WORD f)
{
    static RECT r = { 0, 0, 300, 100 };
    HDC dc = GuiGetDC(hmain);
    short k = GuiDrawClipboard(hmain, dc, f, 0, 0, &r);
    GuiReleaseDC(hmain, dc);
    return k;
}
static void flat(void)
{
    /* METAFILEPICT 1 x 2 cm, Kopf, Rectangle 0,0-100,100, Ende */
    static const WORD mf[] = { 8, 1000, 2000, 0,  1, 9, 0x300, 19, 0, 0, 7, 0, 0,
                               7, 0, 0x41B, 100, 100, 0, 0,  3, 0, 0 };
    static const WORD pal[] = { 0x300, 2, 0x2010, 0x30, 0xFFFF, 0xFF };
    static char b[20];
    HBITMAP bm;
    HDC dc, m;
    HGDIOBJ o;
    DWORD n;
    WORD i;
    dc = GuiGetDC(hmain);
    m = GuiCreateCompatibleDC(dc);
    bm = GuiCreateCompatibleBitmap(dc, 20, 10);
    o = GuiSelectObject(m, bm);
    GuiPatBlt(m, 0, 0, 20, 10, WHITENESS);
    GuiPatBlt(m, 3, 2, 7, 5, BLACKNESS);
    GuiSelectObjectB(m, o);
    GuiDeleteDC(m);
    GuiReleaseDC(hmain, dc);
    GuiOpenClipboard(hmain);
    GuiEmptyClipboard();
    GuiSetClipboardHandle(CF_BITMAP, bm);
    n = GuiGetClipboardFlatSize(CF_BITMAP);
    res("Bild: Dateiform", n > 14 && n <= 400 && GuiGetClipboardFlat(CF_BITMAP, 0, f1, 400) == n &&
                           *(WORD *)(f1 + 2) == 20 && *(WORD *)(f1 + 4) == 10, (WORD)n);
    res("Bild: ab 10", GuiGetClipboardFlat(CF_BITMAP, 10, f2, 6) == 6 && f2[4] == f1[14], 0);
    res("Bild: Masse", GuiGetClipboardExtent(hmain, CF_BITMAP) == MAKELONG(20, 10), 0);
    GuiEmptyClipboard();
    res("leer: nichts", !GuiGetClipboardFlatSize(CF_BITMAP) && !GuiGetClipboardExtent(hmain, CF_BITMAP) &&
                        !zeig(CF_BITMAP), 0);
    res("Bild setzen", GuiSetClipboardFlat(CF_BITMAP, n, 0, f1, 20) &&
                       GuiSetClipboardFlat(CF_BITMAP, n, 20, f1 + 20, (WORD)n - 20), 0);
    res("Bild gleich", GuiGetClipboardFlat(CF_BITMAP, 0, f2, 400) == n && gleich(n), 0);
    res("Bild zeichnen", zeig(CF_BITMAP) == 1, 0);
    f1[8] = 3;                                  /* 3 Ebenen gibt es nicht */
    res("falsche Farbtiefe abgelehnt", !GuiSetClipboardFlat(CF_BITMAP, n, 0, f1, (WORD)n), 0);
    res("nur ein Kopf abgelehnt", !GuiSetClipboardFlat(CF_BITMAP, 14, 0, f1, 14), 0);
    res("Metadatei setzen", GuiSetClipboardFlat(CF_METAFILEPICT, sizeof(mf), 0, mf, sizeof(mf)), 0);
    n = GuiGetClipboardFlat(CF_METAFILEPICT, 0, f2, 400);
    for (i = 0; i < sizeof(mf); i++)
        f1[i] = ((const BYTE *)mf)[i];
    res("Metadatei gleich", n >= sizeof(mf) && gleich(sizeof(mf)), (WORD)n);
    n = GuiGetClipboardExtent(hmain, CF_METAFILEPICT);
    res("Metadatei: Masse", LOWORD(n) > 20 && HIWORD(n) >= LOWORD(n) * 2 - 1 &&
                            HIWORD(n) <= LOWORD(n) * 2 + 1, LOWORD(n));
    res("Metadatei zeichnen", zeig(CF_METAFILEPICT) == 1, 0);
    res("Unsinn als Metadatei", !GuiSetClipboardFlat(CF_METAFILEPICT, 100, 0, pal, sizeof(pal)) ||
                                !GuiSetClipboardFlat(CF_METAFILEPICT, 100, 12, f2, 88), 0);
    res("Palette setzen", GuiSetClipboardFlat(CF_PALETTE, sizeof(pal), 0, pal, sizeof(pal)), 0);
    n = GuiGetClipboardFlat(CF_PALETTE, 0, f2, 400);
    for (i = 0; i < sizeof(pal); i++)
        f1[i] = ((const BYTE *)pal)[i];
    res("Palette gleich", n == sizeof(pal) && gleich(n), (WORD)n);
    res("Palette zeichnen", zeig(CF_PALETTE) == 1, 0);
    GuiEmptyClipboard();
    GuiSetClipboardData(CF_TEXT, "eins\r\nzwei\r\ndrei", 17);
    n = GuiGetClipboardExtent(hmain, CF_TEXT);
    res("Text: Masse", LOWORD(n) > 16 && HIWORD(n) % 3 == 0 && HIWORD(n) > 30, HIWORD(n));
    res("Text zeichnen", zeig(CF_TEXT) == 1, 0);
    res("Text: Dateiform", GuiGetClipboardFlatSize(CF_TEXT) == 17, 0);
    GuiEmptyClipboard();
    GuiCloseClipboard();
    i = GuiRegisterClipboardFormat("AT-DOS Name");
    res("Name eines Formats", GuiGetClipboardFormatName(i, b, sizeof(b)) == 11 && same(b, "AT-DOS Name"), 0);
    res("Name gekuerzt", GuiGetClipboardFormatName(i, b, 7) == 6 && same(b, "AT-DOS"), 0);
    res("kein Name", !GuiGetClipboardFormatName(CF_TEXT, b, sizeof(b)), 0);
}

static void with_w16(void)
{
    static char b[40];
    HWND next;
    WORD n;
    f_big = GuiRegisterClipboardFormat("AT-DOS Pruefblock");
    f_late = GuiRegisterClipboardFormat("AT-DOS spaet");
    f_back = GuiRegisterClipboardFormat("AT-DOS zurueck");
    res("Formate", f_big >= 0xC000u && f_late > f_big && f_back > f_late, 0);
    GuiOpenClipboard(hmain);
    GuiEmptyClipboard();
    res("Text", GuiSetClipboardData(CF_TEXT, "von CLIPTEST", 13), 0);
    res("100.000 Byte in Stuecken", put_big(f_big, BIG1), 0);
    GuiSetClipboardHandle(f_late, 0);
    GuiCloseClipboard();
    GuiOpenClipboard(hmain);
    res("selbst zurueckgelesen", chk_big(f_big, BIG1), 0);
    GuiCloseClipboard();
    next = GuiSetClipboardViewer(hmain);
    drawn = destroyed = 0;                      /* 1x kommt gleich        */
    n = GuiWinExec("CLIPW16.EXE", SW_SHOWNORMAL);
    if (n <= 31) {
        res("CLIPW16.EXE starten", 0, n);
        return;
    }
    res("CLIPW16 hat abgelegt", pump(&drawn, 1, 20000), drawn);
    res("WM_RENDERFORMAT einmal", late == 1, late);
    res("WM_DESTROYCLIPBOARD", destroyed == 1, destroyed);
    GuiOpenClipboard(hmain);
    n = GuiGetClipboardData(CF_TEXT, 0, b, sizeof(b));
    res("Text aus Win16", same(b, "von CLIPW16"), n);
    res("70.001 Byte aus Win16", chk_big(f_back, BIG2), 0);
    res("Format aus Win16 auf Abruf", GuiGetClipboardData(f_late, 0, b, sizeof(b)) >= 5 &&
                                      same(b, "Win16"), 0);
    GuiEmptyClipboard();                        /* CLIPW16 endet darauf   */
    GuiCloseClipboard();
    res("Betrachter abmelden", GuiChangeClipboardChain(hmain, next), 0);
    pump(0, 0, 1000);
}

void main(void)
{
    static char a[FAPI_ARGLEN];
    WORD i = 0, second, ex;
    DosGetArgs(a);
    while (a[i] == ' ')
        i++;
    second = a[i] == '/' && (a[i + 1] & 0xDF) == 'R';
    ex = a[i] == '/' && ((a[i + 1] & 0xDF) == 'X' || second && a[i + 2] == 'X');
    if (!GuiInit("CLIPTEST")) {
        puts("CLIPTEST l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    lf = DosCreate(second ? "CLIPTES2.LOG" : "CLIPTEST.LOG");
    GuiRegisterClass("ClipTest", mainproc, 0, GuiGetStockObject(WHITE_BRUSH), 0, 0);
    hmain = GuiCreateWindow(0, "ClipTest", "CLIPTEST", WS_OVERLAPPEDWINDOW, 20, 20, 300, 100,
                            0, 0, 0);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    f_big = GuiRegisterClipboardFormat("AT-DOS Pruefblock");
    if (second) {
        pump(0, 0, 2000);                       /* der erste ist jetzt weg */
        GuiOpenClipboard(hmain);
        res("Daten ueberleben das Ende", chk_big(f_big, BIG1), 0);
        GuiEmptyClipboard();
        GuiCloseClipboard();
    } else {
        classes();
        alone();
        flat();
        with_w16();
        GuiOpenClipboard(hmain);
        GuiEmptyClipboard();
        res("letzter Block", put_big(f_big, BIG1), 0);
        GuiCloseClipboard();
        res("Fehler im ersten Lauf", !bad, bad);
        DosClose(lf);
        lf = -1;
        GuiWinExec(ex ? "CLIPTEST.EXE /RX" : "CLIPTEST.EXE /R", SW_SHOWNORMAL);
    }
    if (lf >= 0)
        DosClose(lf);
    GuiDestroyWindow(hmain);
    if (second && ex)
        GuiExitWindows();
    GuiTerm();
    DosExit(bad != 0);
}
