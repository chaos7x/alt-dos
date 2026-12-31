/* SPDX-License-Identifier: GPL-2.0-or-later */
/* druck.c - druckt auf alle Drucker nach C:\O\Pdf.PRN (d Drucker, f Fall):
 * 1 zwei Seiten, 2 quer mit 3 Exemplaren, 3 Hoch -> Quer zwischen zwei
 * Seiten (ResetDC), 4 zwei Auftraege Seite fuer Seite verschraenkt; P04 muss
 * P01 gleichen, P24 P21. Gebaut und gestartet von prog.sh */
#include "w16log.h"
#include <drivinit.h>
#define DM_ORIENTATION 1L
#define DM_PAPERSIZE 2L
#define DM_COPIES 0x100L
HDC WINAPI ResetDC(HDC, const DEVMODE FAR *);
static void _fmemset(void FAR *p, int c, unsigned n)
{
    BYTE FAR *b = p;
    while (n--)
        *b++ = (BYTE)c;
}
static const char *dn[7] = { "AT-DOS Laserdrucker", "AT-DOS Farbdrucker", "AT-DOS PostScript-Drucker",
    "AT-DOS Epson 24 Nadeln", "AT-DOS Epson 9 Nadeln", "AT-DOS IBM 24 Nadeln", "AT-DOS IBM 9 Nadeln" };
static DEVMODE dm[2];
static HFONT f;
static void seite(HDC dc, int n, const char *t)
{
    static char s[80];
    RECT r;
    HFONT o = SelectObject(dc, f);
    wsprintf(s, "%s Seite %d", (LPSTR)t, n);
    TextOut(dc, 50, 50, s, lstrlen(s));
    Rectangle(dc, 40, 200, 600, 400);
    SetTextColor(dc, RGB(255, 0, 0));
    TextOut(dc, 50, 450, "Rot", 3);
    SetTextColor(dc, 0);
    r.left = 100; r.top = 600; r.right = 300; r.bottom = 700;
    FillRect(dc, &r, GetStockObject(GRAY_BRUSH));
    MoveTo(dc, 0, 0); LineTo(dc, 900, 900);
    SelectObject(dc, o);
}
static void name(char *p, int d, int fall)
{
    wsprintf(p, "C:\\O\\P%d%d.PRN", d, fall);
}
static HDC auf(int d, int fall, DEVMODE *m)
{
    static char fn[2][40]; static DOCINFO di; HDC dc;
    dc = CreateDC("ATPCL", dn[d], "LPT1:", m);
    if (!dc) { lg_num("CreateDC.fehlt", d); return 0; }
    name(fn[0], d, fall);
    di.cbSize = sizeof(di); di.lpszDocName = "Probe"; di.lpszOutput = fn[0];
    lg_num("StartDoc", StartDoc(dc, &di) > 0);
    return dc;
}
static void m0(DEVMODE *m, int d, int quer, int kop)
{
    _fmemset(m, 0, sizeof(*m));
    lstrcpy(m->dmDeviceName, dn[d]); m->dmSpecVersion = 0x30A; m->dmSize = sizeof(DEVMODE);
    m->dmFields = DM_ORIENTATION | DM_COPIES | DM_PAPERSIZE;
    m->dmOrientation = quer ? 2 : 1; m->dmCopies = kop; m->dmPaperSize = 9;
}
int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmdl, int show)
{
    int d, i; HDC a, b;
    lg_open(hi, "PROG");
    f = CreateFont(-60, 0, 0, 0, 700, 0, 0, 0, 0, 0, 0, 0, FF_ROMAN | VARIABLE_PITCH, "Times New Roman");
    for (d = 0; d < 7; d++) {
        if ((a = auf(d, 1, NULL)) != 0) {              /* 1: zwei Seiten */
            for (i = 1; i <= 2; i++) { StartPage(a); seite(a, i, "Hoch"); EndPage(a); }
            EndDoc(a); DeleteDC(a);
        }
        m0(&dm[0], d, 1, 3);
        if ((a = auf(d, 2, &dm[0])) != 0) {            /* 2: quer, 3 Exemplare */
            StartPage(a); seite(a, 1, "Quer"); EndPage(a); EndDoc(a); DeleteDC(a);
        }
        m0(&dm[0], d, 0, 1); m0(&dm[1], d, 1, 1);
        if ((a = auf(d, 3, &dm[0])) != 0) {            /* 3: Wechsel zwischen Seiten */
            StartPage(a); seite(a, 1, "Hoch"); EndPage(a);
            lg_yes("ResetDC", ResetDC(a, &dm[1]) != 0);
            StartPage(a); seite(a, 2, "Quer"); EndPage(a); EndDoc(a); DeleteDC(a);
        }
    }
    a = auf(0, 4, NULL); b = auf(2, 4, NULL);           /* 4: zwei Auftraege verschraenkt */
    for (i = 1; i <= 2; i++) {
        StartPage(a); StartPage(b); seite(a, i, "Hoch"); seite(b, i, "Hoch"); EndPage(a); EndPage(b);
    }
    EndDoc(b); EndDoc(a); DeleteDC(a); DeleteDC(b);
    DeleteObject(f);
    lg_note("Ende"); lg_close();
    if (cmdl[0] == '/') ExitWindows(0, 0);
    return 0;
}
