/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s (docs/WIN32S.md "Stand RICHED32"): das Textfeld "RICHEDIT" aus
 * RICHED32.DLL. Schreibt W32RTEST.LOG ins aktuelle Verzeichnis;
 * tests/win32/soll-r.txt ist dieselbe Datei aus Wine 9.0 (vergleich.py).
 * Zeilen mit # davor haengen vom System ab (Schriftgroessen, Schreibweise
 * des RTF). Mit /S bleibt das Fenster zum Ansehen und Tippen stehen.
 */
#define _RICHEDIT_VER 0x0100
#include <stdarg.h>
#include <stddef.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <commdlg.h>
#include <richedit.h>

static HANDLE lf;
static HWND win, ed;
static char last[600], big[9000];

static void put(const char *s)
{
    DWORD n;
    WriteFile(lf, s, lstrlenA(s), &n, 0);
}
static void __cdecl val(const char *f, ...)
{
    char b[1100];
    va_list a;
    va_start(a, f);
    wvsprintfA(b, f, a);
    va_end(a);
    lstrcatA(b, "\r\n");
    put(b);
}
static void note(const char *f, int a, int b, int c)
{
    char t[80];
    wsprintfA(t, f, a, b, c);
    if (lstrlenA(last) + lstrlenA(t) < sizeof(last) - 1)
        lstrcatA(last, t);
}
static void said(const char *n)
{
    val("%s:%s", n, last);
    last[0] = 0;
}
static void pump(void)
{
    MSG m;
    while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
}
#define S(m, w, l) SendMessageA(ed, m, (WPARAM)(w), (LPARAM)(l))

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    static int prot;
    switch (m) {
    case WM_COMMAND:
        if (LOWORD(w) == 7)
            note(" C%x", HIWORD(w), 0, 0);
        return 0;
    case WM_NOTIFY: {
        NMHDR *n = (NMHDR *)l;
        if (n->idFrom != 7 || n->hwndFrom != ed)
            note(" falsch%d", n->idFrom, 0, 0);
        if (n->code == EN_SELCHANGE)
            note(" S%d-%d/%d", ((SELCHANGE *)l)->chrg.cpMin, ((SELCHANGE *)l)->chrg.cpMax, ((SELCHANGE *)l)->chrg.cpMin < ((SELCHANGE *)l)->chrg.cpMax ? ((SELCHANGE *)l)->seltyp : 0);
        else if (n->code == EN_PROTECTED) {
            note(" P%d-%d", ((ENPROTECTED *)l)->chrg.cpMin, ((ENPROTECTED *)l)->chrg.cpMax, 0);
            return prot = 1;
        } else if (n->code == EN_MSGFILTER)
            note(" F%x", ((MSGFILTER *)l)->msg, 0, 0);
        else if (n->code == EN_REQUESTRESIZE)
            note(" R", 0, 0, 0);
        else
            note(" N%x", n->code, 0, 0);
        return 0;
    }
    case WM_SIZE:
        if (ed)
            MoveWindow(ed, 0, 0, LOWORD(l), HIWORD(l), TRUE);
        return 0;
    case WM_SETFOCUS:
        SetFocus(ed);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}
static char *esc(const char *s)                     /* Steuerzeichen lesbar   */
{
    static char b[1000];
    int k = 0;
    for (; *s && k < 990; s++)
        if (*s == '\r') b[k++] = '\\', b[k++] = 'r';
        else if (*s == '\n') b[k++] = '\\', b[k++] = 'n';
        else if (*s == '\t') b[k++] = '\\', b[k++] = 't';
        else if (*s == '\v') b[k++] = '\\', b[k++] = 'v';
        else if ((unsigned char)*s > 126 || (unsigned char)*s < 32) { wsprintfA(b + k, "<%02x>", (unsigned char)*s); k += 4; }
        else b[k++] = *s;
    b[k] = 0;
    return b;
}
static void text(const char *n)
{
    char b[900];
    int r = GetWindowTextA(ed, b, sizeof(b)), l = GetWindowTextLengthA(ed);
    val("%s.text %d %d %s", n, r, l, esc(b));
}
static void sel(int a, int b)
{
    CHARRANGE r;
    r.cpMin = a;
    r.cpMax = b;
    S(EM_EXSETSEL, 0, &r);
}
static void showsel(const char *n)
{
    CHARRANGE r;
    char b[300];
    int k;
    S(EM_EXGETSEL, 0, &r);
    b[0] = 0;
    k = S(EM_GETSELTEXT, 0, b);
    val("%s.sel %d-%d typ %d, %d %s", n, r.cpMin, r.cpMax, S(EM_SELECTIONTYPE, 0, 0), k, esc(b));
}
static void showchar(const char *n, int a, int b)
{
    CHARFORMATA c;
    DWORD m;
    sel(a, b);
    ZeroMemory(&c, sizeof(c));
    c.cbSize = sizeof(c);
    m = S(EM_GETCHARFORMAT, 1, &c);
    m &= CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_PROTECTED | CFM_SIZE | CFM_COLOR | CFM_FACE | CFM_OFFSET;
    val("%s.zeichen %d-%d maske %08x eff %08x h %d off %d farbe %06x %s", n, a, b, m,
        c.dwEffects & m & 0x4000001F,
        m & CFM_SIZE ? c.yHeight : 0, m & CFM_OFFSET ? c.yOffset : 0,
        m & CFM_COLOR && !(c.dwEffects & CFE_AUTOCOLOR) ? c.crTextColor : 0, m & CFM_FACE ? c.szFaceName : "-");
}
static void showpar(const char *n, int a, int b)
{
    PARAFORMAT p;
    DWORD m;
    int i;
    char t[200];
    sel(a, b);
    ZeroMemory(&p, sizeof(p));
    p.cbSize = sizeof(p);
    m = S(EM_GETPARAFORMAT, 0, &p) & 0x3F;
    t[0] = 0;
    if (m & PFM_TABSTOPS)
        for (i = 0; i < p.cTabCount; i++)
            wsprintfA(t + lstrlenA(t), " %d", p.rgxTabs[i]);
    val("%s.absatz %d-%d maske %02x num %d li %d re %d off %d aus %d tab%s", n, a, b, m, m & PFM_NUMBERING ? p.wNumbering : 0,
        m & PFM_STARTINDENT ? p.dxStartIndent : 0, m & PFM_RIGHTINDENT ? p.dxRightIndent : 0,
        m & PFM_OFFSET ? p.dxOffset : 0, m & PFM_ALIGNMENT ? p.wAlignment : 0, t);
}
static void setchar(int a, int b, DWORD mask, DWORD eff, int h, COLORREF col, const char *face)
{
    CHARFORMATA c;
    sel(a, b);
    ZeroMemory(&c, sizeof(c));
    c.cbSize = sizeof(c);
    c.dwMask = mask;
    c.dwEffects = eff;
    c.yHeight = h;
    c.crTextColor = col;
    if (face)
        lstrcpyA(c.szFaceName, face);
    S(EM_SETCHARFORMAT, SCF_SELECTION, &c);
}

/* ---- Stroeme ---- */
struct st { const char *p; int n, step, calls; };
static DWORD CALLBACK rein(DWORD_PTR k, LPBYTE b, LONG n, LONG *got)
{
    struct st *s = (struct st *)k;
    int i, m = s->n < s->step ? s->n : s->step;
    if (m > n)
        m = n;
    for (i = 0; i < m; i++)
        b[i] = s->p[i];
    s->p += m;
    s->n -= m;
    s->calls++;
    *got = m;
    return 0;
}
static DWORD CALLBACK raus(DWORD_PTR k, LPBYTE b, LONG n, LONG *got)
{
    struct st *s = (struct st *)k;
    int i;
    for (i = 0; i < n && s->n < sizeof(big) - 1; i++)
        big[s->n++] = b[i];
    big[s->n] = 0;
    *got = n;
    return 0;
}
static int load(const char *t, int how, int step, DWORD *err)
{
    EDITSTREAM e;
    struct st s;
    int r;
    s.p = t;
    s.n = lstrlenA(t);
    s.step = step;
    s.calls = 0;
    e.dwCookie = (DWORD_PTR)&s;
    e.dwError = 0;
    e.pfnCallback = rein;
    r = S(EM_STREAMIN, how, &e);
    *err = e.dwError;
    return r;
}
static int save(int how)
{
    EDITSTREAM e;
    struct st s;
    s.n = 0;
    big[0] = 0;
    e.dwCookie = (DWORD_PTR)&s;
    e.dwError = 0;
    e.pfnCallback = raus;
    S(EM_STREAMOUT, how, &e);
    return s.n;
}
static const char doc[] =
    "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0\\froman Times New Roman;}{\\f1\\fswiss Arial;}{\\f2\\fmodern Courier New;}}\r\n"
    "{\\colortbl;\\red255\\green0\\blue0;\\red0\\green0\\blue255;}{\\stylesheet{\\s0 Standard;}}"
    "{\\info{\\title Titel}}{\\*\\generator nichts;}\r\n"
    "\\pard\\plain\\f0\\fs24 Zeile \\b fett\\b0  und \\i kursiv\\i0 , \\ul unter\\ulnone .\\par\r\n"
    "\\pard\\qc\\f1\\fs36\\cf1 Mitte\\cf0\\par\r\n"
    "\\pard\\li720\\ri360\\fi-360\\tx1440\\tx2880\\f2\\fs20 a\\tab b\\'e4\\{\\}\\\\\\par\r\n"
    "\\pard\\qr {\\f0\\fs48\\cf2 rechts} {\\strike weg}\\par\r\n"
    "\\pard\\plain\\f0\\fs24 {\\protect zu} ende}";

static void make(DWORD style)
{
    HWND o = ed;
    ed = 0;
    if (o)
        DestroyWindow(o);
    ed = CreateWindowExA(0, "RICHEDIT", "", WS_CHILD | WS_VISIBLE | style, 0, 0, 400, 200, win, (HMENU)7,
                         GetModuleHandleA(0), 0);
    last[0] = 0;
}

/* ---- Pruefungen ---- */
static void plain(void)
{
    char b[80];
    int i;
    POINTL p, q;
    val("fenster %d", ed != 0);
    val("start limit %d zeilen %d mod %d optionen %x maske %x", S(EM_GETLIMITTEXT, 0, 0), S(EM_GETLINECOUNT, 0, 0),
        S(EM_GETMODIFY, 0, 0), S(EM_GETOPTIONS, 0, 0) & 0xC0, S(EM_GETEVENTMASK, 0, 0));
    val("settext %d", SetWindowTextA(ed, "Erste Zeile\r\nzweite\nDritte Zeile, Wort_a\r\n\r\nEnde"));
    text("a");
    val("a.zeilen %d mod %d", S(EM_GETLINECOUNT, 0, 0), S(EM_GETMODIFY, 0, 0));
    for (i = 0; i < 6; i++) {
        *(WORD *)b = sizeof(b) - 1;
        b[2] = b[3] = b[4] = 0;
        {
            int n = S(EM_GETLINE, i, b);
            b[n] = 0;
            val("%sa.zeile%d hol %d %s", i == 4 ? "#" : "", i, n, n ? esc(b) : "");
            n = S(EM_LINEINDEX, i, 0);
            val("a.zeile%d index %d laenge %d", i, n, n < 0 ? 0 : S(EM_LINELENGTH, n, 0));
        }
    }
    for (i = 0; i < 46; i += 5)
        val("a.zeilevon %d: %d %d", i, S(EM_LINEFROMCHAR, i, 0), S(EM_EXLINEFROMCHAR, 0, i));
    S(EM_SETSEL, 3, 8);
    showsel("b");
    {
        DWORD x = 0, y = 0, r = S(EM_GETSEL, &x, &y);
        val("b.getsel %x %d %d", r, x, y);
    }
    sel(6, 15);
    showsel("c");
    sel(12, 12);                                    /* zwischen CR und LF     */
    showsel("d");
    sel(4, 2);
    showsel("e");
    S(EM_SETSEL, -1, 0);
    val("f.leer %d", S(EM_SELECTIONTYPE, 0, 0));
    {
        TEXTRANGEA t;
        t.chrg.cpMin = 6;
        t.chrg.cpMax = 16;
        t.lpstrText = b;
        i = S(EM_GETTEXTRANGE, 0, &t);
        val("g.bereich %d %s", i, esc(b));
    }
    sel(0, 5);
    S(EM_REPLACESEL, 1, "Neue");
    text("h");
    showsel("h");
    val("h.mod %d undo %d", S(EM_GETMODIFY, 0, 0), S(EM_CANUNDO, 0, 0));
    val("h.zurueck %d", S(EM_UNDO, 0, 0));
    text("i");
    S(EM_EMPTYUNDOBUFFER, 0, 0);
    val("i.undo %d", S(EM_CANUNDO, 0, 0));
    S(EM_SETMODIFY, 0, 0);
    val("i.mod %d", S(EM_GETMODIFY, 0, 0));
    sel(5, 5);
    S(EM_REPLACESEL, 0, "\nX\r\n");
    text("j");
    /* Lage */
    S(EM_POSFROMCHAR, &p, 0);
    S(EM_POSFROMCHAR, &q, 3);
    val("k.lage zeile gleich %d rechts davon %d", p.y == q.y, q.x > p.x);
    q.x += 1;
    q.y += 3;
    val("k.zeichen %d", S(EM_CHARFROMPOS, 0, &q));
    S(EM_POSFROMCHAR, &q, S(EM_LINEINDEX, 2, 0));
    val("k.zeile2 %d %d", q.x == p.x, q.y > p.y);
}
static void suchen(void)
{
    static const struct { const char *t; int how, a, b; } f[] = {
        { "wort", 0, 0, -1 }, { "wort", FR_MATCHCASE, 0, -1 }, { "Wort", FR_MATCHCASE, 0, -1 },
        { "Wort", FR_WHOLEWORD, 0, -1 }, { "Wort", 0, 6, -1 }, { "Wort", 0, 0, 12 }, { "Wort", 0, 14, -1 },
        { "ein", FR_WHOLEWORD, 0, -1 }, { "nicht", 0, 0, -1 }, { "\r\nz", 0, 0, -1 }
    };
    FINDTEXTEXA x;
    int i, r;
    SetWindowTextA(ed, "Ein Wort, noch ein Wortteil\r\nzwei  Worte: wort");
    for (i = 0; i < sizeof(f) / sizeof(f[0]); i++) {
        x.chrg.cpMin = f[i].a;
        x.chrg.cpMax = f[i].b;
        x.lpstrText = (LPSTR)f[i].t;
        x.chrgText.cpMin = x.chrgText.cpMax = -2;
        r = S(EM_FINDTEXTEX, f[i].how | FR_DOWN, &x);
        val("suchen%d %d: %d-%d, %d", i, r, x.chrgText.cpMin, x.chrgText.cpMax, S(EM_FINDTEXT, f[i].how | FR_DOWN, &x));
    }
    for (i = 0; i < 12; i++)
        val("#wort %d: links %d rechts %d trenner %d", i, S(EM_FINDWORDBREAK, WB_MOVEWORDLEFT, i),
            S(EM_FINDWORDBREAK, WB_MOVEWORDRIGHT, i), S(EM_FINDWORDBREAK, WB_ISDELIMITER, i));
}
/* eine feste Schrift, damit die Vorgabe nicht vom System abhaengt */
static void schrift(void)
{
    HFONT f = CreateFontA(-20, 0, 0, 0, FW_NORMAL, 0, 0, 0, ANSI_CHARSET, 0, 0, 0, FF_SWISS | VARIABLE_PITCH, "Arial");
    S(WM_SETFONT, f, 0);
    val("#schrift %d", (HFONT)S(WM_GETFONT, 0, 0) == f);
    showchar("schrift", 0, 0);
}
static void formate(void)
{
    PARAFORMAT p;
    CHARFORMATA c;
    DWORD m;
    SetWindowTextA(ed, "eins zwei drei\r\nvier\r\nfuenf");
    setchar(0, 27, CFM_FACE | CFM_SIZE | CFM_COLOR, CFE_AUTOCOLOR, 200, 0, "Arial");
    showchar("f1", 0, 4);
    setchar(5, 9, CFM_BOLD | CFM_ITALIC, CFE_BOLD, 0, 0, 0);
    showchar("f2", 5, 9);
    showchar("f2", 0, 9);
    showchar("f2", 9, 9);
    showchar("f2", 5, 5);
    setchar(0, 14, CFM_SIZE | CFM_COLOR, 0, 480, RGB(1, 2, 3), 0);
    showchar("f3", 0, 14);
    showchar("f3", 0, 20);
    setchar(7, 7, CFM_UNDERLINE, CFE_UNDERLINE, 0, 0, 0);    /* fuers Tippen */
    S(EM_REPLACESEL, 1, "XY");
    text("f4");
    showchar("f4", 7, 9);
    showchar("f4", 9, 10);
    ZeroMemory(&c, sizeof(c));
    c.cbSize = sizeof(c);
    c.dwMask = CFM_STRIKEOUT;
    c.dwEffects = CFE_STRIKEOUT;
    sel(19, 19);
    S(EM_SETCHARFORMAT, SCF_SELECTION | SCF_WORD, &c);
    showchar("f5", 18, 22);
    m = S(EM_GETCHARFORMAT, 0, &c);
    val("f6 vorgabe %x eff %x", m & 0x1F, c.dwEffects & 0x1F);
    /* Absaetze */
    showpar("p1", 0, 0);
    ZeroMemory(&p, sizeof(p));
    p.cbSize = sizeof(p);
    p.dwMask = PFM_ALIGNMENT | PFM_STARTINDENT | PFM_OFFSET | PFM_RIGHTINDENT | PFM_TABSTOPS;
    p.wAlignment = PFA_CENTER;
    p.dxStartIndent = 300;
    p.dxOffset = 150;
    p.dxRightIndent = 90;
    p.cTabCount = 2;
    p.rgxTabs[0] = 500;
    p.rgxTabs[1] = 1000;
    sel(19, 20);
    val("p2 %d", S(EM_SETPARAFORMAT, 0, &p));
    showpar("p2", 0, 5);
    showpar("p2", 18, 18);
    showpar("p2", 24, 24);
    showpar("p2", 5, 24);
    p.dwMask = PFM_OFFSETINDENT & ~PFM_STARTINDENT;
    p.dxStartIndent = 200;
    sel(0, 24);
    S(EM_SETPARAFORMAT, 0, &p);
    showpar("p3", 0, 5);
    showpar("p3", 18, 18);
    p.dwMask = PFM_NUMBERING;
    p.wNumbering = PFN_BULLET;
    sel(24, 24);
    S(EM_SETPARAFORMAT, 0, &p);
    showpar("p4", 24, 24);
    sel(20, 20);
    S(EM_REPLACESEL, 1, "\r\n");
    showpar("p5", 18, 18);
    showpar("p5", 22, 22);
    text("p5");
}
static void rtf(void)
{
    static const char *const r[] = {
        "{\\rtf1 abc\\par}", "{\\rtf1 abc\\par def}", "{\\rtf1 a\\line b\\par\\par}", "{\\rtf1\\ansi a\\~b\\_c\\-d}",
        "{\\rtf1 \\lquote x\\rquote  \\bullet  \\emdash\\endash}", "{\\rtf1{\\*\\nix weg}da{\\nix2 doch}}",
        "{\\rtf1 \\u228?x\\uc2\\u246ab y}", "{\\rtf1 x{\\pict\\wmetafile8 010203}y}",
        "{\\rtf1 a{\\b b{\\i c}d}e}", "{\\rtf1\\pard a\\\r\nb}", "kein RTF"
    };
    DWORD e;
    int i, n;
    n = load(doc, SF_RTF, 50, &e);
    val("#rtf.laden %d fehler %d", n == lstrlenA(doc), e);
    text("rtf");
    val("rtf.mod %d zeilen %d", S(EM_GETMODIFY, 0, 0), S(EM_GETLINECOUNT, 0, 0));
    showsel("rtf");
    showchar("r1", 0, 5);
    showchar("r1", 6, 10);
    showchar("r1", 15, 21);
    showchar("r1", 23, 28);
    showchar("r1", 31, 36);
    showchar("r1", 38, 40);
    showchar("r1", 47, 53);
    showchar("r1", 54, 57);
    showchar("#r1", 59, 61);
    showpar("r2", 0, 0);
    showpar("r2", 32, 32);
    showpar("r2", 38, 38);
    showpar("r2", 47, 47);
    showpar("#r2", 59, 59);
    n = save(SF_TEXT);
    val("rtf.text %d %s", n, esc(big));
    n = save(SF_RTF);
    val("#rtf.raus %d", n);
    big[n < 900 ? n : 900] = 0;
    val("#%s", esc(big));
    n = save(SF_RTF);
    SetWindowTextA(ed, "");
    load(big, SF_RTF, 4000, &e);                    /* einmal hin und zurueck */
    text("s");
    showchar("s1", 0, 5);
    showchar("s1", 6, 10);
    showchar("s1", 15, 21);
    showchar("s1", 31, 36);
    showchar("s1", 47, 53);
    showchar("#s1", 59, 61);
    showpar("s2", 32, 32);
    showpar("#s2", 38, 38);
    showpar("s2", 47, 47);
    showpar("#s2", 59, 59);
    for (i = 0; i < sizeof(r) / sizeof(r[0]); i++) {
        char t[8];
        SetWindowTextA(ed, "alt");
        n = load(r[i], SF_RTF, 7, &e);
        wsprintfA(t, "t%d", i);
        val("%s fehler %d", t, e);
        text(t);
    }
    SetWindowTextA(ed, "vorher nachher");
    sel(7, 7);
    load("{\\rtf1\\b mitten}", SF_RTF | SFF_SELECTION, 100, &e);
    text("u");
    showsel("u");
    showchar("u", 7, 13);
    showchar("u", 0, 7);
    sel(8, 11);
    n = save(SF_TEXT | SFF_SELECTION);
    val("u.auswahl %d %s", n, big);
    load("nur\nText\r\n", SF_TEXT, 100, &e);
    text("v");
    SetWindowTextA(ed, "{\\rtf1 aus \\b settext}");
    text("w");
}
static void meldungen(void)
{
    CHARFORMATA c;
    SetWindowTextA(ed, "Anfang");
    val("m.maske %x", S(EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SELCHANGE | ENM_PROTECTED));
    val("m.maske %x", S(EM_GETEVENTMASK, 0, 0));
    last[0] = 0;
    sel(1, 3);
    said("m.auswahl");
    sel(1, 3);
    said("m.gleich");
    S(EM_REPLACESEL, 1, "xx");
    said("m.ersetzen");
    S(WM_CHAR, 'y', 0);
    said("m.taste");
    S(WM_KEYDOWN, VK_BACK, 0);
    S(WM_CHAR, 8, 0);
    said("m.rueck");
    S(WM_KEYDOWN, VK_DELETE, 0);
    said("m.entf");
    text("m");
    S(WM_CHAR, 13, 0);
    said("m.eingabe");
    text("m2");
    S(WM_KEYDOWN, VK_UP, 0);
    showsel("m.hoch");
    S(WM_KEYDOWN, VK_END, 0);
    showsel("m.ende");
    S(WM_KEYDOWN, VK_RIGHT, 0);
    showsel("#m.rechts");
    S(WM_KEYDOWN, VK_LEFT, 0);
    showsel("m.links");
    S(WM_KEYDOWN, VK_HOME, 0);
    showsel("m.anfang");
    last[0] = 0;
    /* geschuetzt */
    SetWindowTextA(ed, "offen zu offen");
    ZeroMemory(&c, sizeof(c));
    c.cbSize = sizeof(c);
    c.dwMask = c.dwEffects = CFM_PROTECTED;
    sel(6, 8);
    S(EM_SETCHARFORMAT, SCF_SELECTION, &c);
    last[0] = 0;
    sel(7, 7);
    last[0] = 0;
    S(WM_CHAR, 'q', 0);
    said("#m.schutz");
    val("#m3 %d", GetWindowTextLengthA(ed));
    SetWindowTextA(ed, "offen zu offen");
    sel(2, 2);
    last[0] = 0;
    S(WM_CHAR, 'q', 0);
    said("m.offen");
    text("m4");
    S(EM_SETEVENTMASK, 0, ENM_KEYEVENTS);
    last[0] = 0;
    S(WM_CHAR, 'r', 0);
    said("m.filter");
    S(EM_SETEVENTMASK, 0, 0);
    /* Grenze, nur lesen */
    SetWindowTextA(ed, "abc");
    S(EM_EXLIMITTEXT, 0, 5);
    val("m.limit %d", S(EM_GETLIMITTEXT, 0, 0));
    sel(3, 3);
    last[0] = 0;
    S(WM_CHAR, 'd', 0);
    S(WM_CHAR, 'e', 0);
    S(WM_CHAR, 'f', 0);
    said("#m.voll");
    text("m5");
    S(EM_SETREADONLY, 1, 0);
    S(WM_CHAR, 8, 0);
    text("m6");
    val("m.lesen %d %x", (GetWindowLongA(ed, GWL_STYLE) & ES_READONLY) != 0, S(EM_GETOPTIONS, 0, 0) & ECO_READONLY);
    S(EM_SETREADONLY, 0, 0);
    val("m.optionen %x", S(EM_SETOPTIONS, ECOOP_OR, ECO_NOHIDESEL) & 0x9C0);
    val("m.optionen %x", S(EM_SETOPTIONS, ECOOP_XOR, ECO_NOHIDESEL) & 0x9C0);
    val("m.farbe %d", S(EM_SETBKGNDCOLOR, 0, RGB(255, 255, 0)) == GetSysColor(COLOR_WINDOW));
    val("m.farbe %x", S(EM_SETBKGNDCOLOR, 1, 0));
}
static void ablage(void)
{
    UINT f = RegisterClipboardFormatA("Rich Text Format");
    S(EM_EXLIMITTEXT, 0, 30000);
    SetWindowTextA(ed, "");
    if (OpenClipboard(win)) {
        EmptyClipboard();
        CloseClipboard();
    }
    val("z.leer %d", S(EM_CANPASTE, 0, 0));
    SetWindowTextA(ed, "alpha beta\r\ngamma");
    setchar(6, 10, CFM_BOLD, CFE_BOLD, 0, 0, 0);
    sel(6, 14);
    S(WM_COPY, 0, 0);
    val("z.formate %d %d kann %d %d", IsClipboardFormatAvailable(CF_TEXT), IsClipboardFormatAvailable(f),
        S(EM_CANPASTE, 0, 0), S(EM_CANPASTE, f, 0));
    sel(0, 0);
    S(WM_PASTE, 0, 0);
    text("z1");
    showchar("z1", 0, 4);
    showchar("z1", 6, 8);
    S(EM_UNDO, 0, 0);
    text("z2");
    sel(0, 6);
    S(WM_CUT, 0, 0);
    text("z3");
    sel(0, 4);
    S(EM_PASTESPECIAL, CF_TEXT, 0);
    text("z4");
    showchar("z4", 0, 5);
}
static void seiten(void)
{
    FORMATRANGE f;
    HDC dc = GetDC(0);
    int i, n = 0, k;
    big[0] = 0;
    for (i = 0; i < 100; i++)
        wsprintfA(big + lstrlenA(big), "Zeile %d%s", i, i < 99 ? "\r\n" : "");
    SetWindowTextA(ed, big);
    setchar(0, -1, CFM_FACE | CFM_SIZE, 0, 240, 0, "Arial");
    ZeroMemory(&f, sizeof(f));
    f.hdc = f.hdcTarget = dc;
    f.rc.right = f.rcPage.right = 6000;
    f.rc.bottom = f.rcPage.bottom = 6000;
    f.chrg.cpMax = -1;
    for (i = 0; i < 20; i++) {
        k = S(EM_FORMATRANGE, 0, &f);
        if (k <= f.chrg.cpMin)
            break;
        f.chrg.cpMin = k;
        n++;
        if (k >= GetWindowTextLengthA(ed))
            break;
    }
    S(EM_FORMATRANGE, 0, 0);
    ReleaseDC(0, dc);
    val("#d.fertig %d mehrere %d", f.chrg.cpMin >= GetWindowTextLengthA(ed), n > 2);
    val("#d.seiten %d", n);
    val("d.zeilen %d", S(EM_GETLINECOUNT, 0, 0));
    sel(0, 0);
    S(EM_SCROLLCARET, 0, 0);
    S(EM_LINESCROLL, 0, 30);
    val("#d.oben %d", S(EM_GETFIRSTVISIBLELINE, 0, 0));
    sel(0, 0);
    S(EM_SCROLLCARET, 0, 0);
    val("d.marke %d", S(EM_GETFIRSTVISIBLELINE, 0, 0));
}
static void ole(void)
{
    void **o = 0;
    int r = S(EM_GETOLEINTERFACE, 0, &o);
    val("o.schnitt %d %d", r != 0, o != 0);
    if (o) {
        void **v = *(void ***)o;
        val("o.objekte %d", ((LONG (WINAPI *)(void *))v[4])(o));
        ((ULONG (WINAPI *)(void *))v[2])(o);
    }
}

/* Was die MFC (CRichEditView) braucht: gemeldete Hoehe, Flaeche in der
   Metadatei, Meldungen ans neue Elternfenster nach SetParent */
static int kinder;
static LRESULT CALLBACK proc2(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_COMMAND && HIWORD(w) == EN_CHANGE)
        kinder++;
    return DefWindowProcA(h, m, w, l);
}
static void mfc(void)
{
    static BYTE bits[4000];
    FORMATRANGE f;
    HDC dc = GetDC(0), md;
    HMETAFILE mf;
    HWND neu;
    WNDCLASSA c;
    DWORD i, n, ext = 0;
    int k;
    make(ES_MULTILINE | WS_VSCROLL | ES_AUTOVSCROLL | ES_WANTRETURN);
    SetWindowTextA(ed, "eins\r\nzwei");
    ZeroMemory(&f, sizeof(f));
    f.hdc = f.hdcTarget = dc;
    f.rc.right = f.rcPage.right = 6000;
    f.rc.bottom = f.rcPage.bottom = 32767;
    f.chrg.cpMax = -1;
    k = S(EM_FORMATRANGE, 0, &f);
    S(EM_FORMATRANGE, 0, 0);
    val("mfc.alles %d", k == GetWindowTextLengthA(ed) || k == GetWindowTextLengthA(ed) - 1);
    val("mfc.hoehe %d", f.rc.bottom > 300 && f.rc.bottom < 1500);
    md = CreateMetaFileA(0);
    f.hdc = md;
    S(EM_FORMATRANGE, 1, &f);
    S(EM_FORMATRANGE, 0, 0);
    mf = CloseMetaFile(md);
    n = GetMetaFileBitsEx(mf, sizeof(bits), bits);
    for (i = 18; i + 6 <= n && *(DWORD *)(bits + i); i += *(DWORD *)(bits + i) * 2)
        if (*(WORD *)(bits + i + 4) == 0x020C)
            ext++;
    val("mfc.flaeche %d", ext > 0);
    DeleteMetaFile(mf);
    ReleaseDC(0, dc);
    ZeroMemory(&c, sizeof(c));
    c.lpfnWndProc = proc2;
    c.hInstance = GetModuleHandleA(0);
    c.lpszClassName = "RTEST2";
    RegisterClassA(&c);
    neu = CreateWindowA("RTEST2", "", WS_CHILD | WS_VISIBLE, 0, 0, 200, 100, win, 0, c.hInstance, 0);
    S(EM_SETEVENTMASK, 0, ENM_CHANGE);
    SetParent(ed, neu);
    kinder = 0;
    S(WM_CHAR, 'x', 1);
    val("mfc.umzug %d", kinder);
    SetParent(ed, win);
    DestroyWindow(neu);
    last[0] = 0;
}

int main(void)
{
    WNDCLASSA c;
    HMODULE m;
    const char *a = GetCommandLineA();
    int stay = 0;
    for (; *a; a++)
        if (a[0] == '/' && (a[1] | 32) == 's')
            stay = 1;
    lf = CreateFileA("W32RTEST.LOG", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    m = LoadLibraryA("RICHED32.DLL");
    val("dll %d", m != 0);
    ZeroMemory(&c, sizeof(c));
    c.lpfnWndProc = proc;
    c.hInstance = GetModuleHandleA(0);
    c.hCursor = LoadCursorA(0, IDC_ARROW);
    c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    c.lpszClassName = "RTEST";
    RegisterClassA(&c);
    win = CreateWindowA("RTEST", "Textfeld RICHEDIT", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 20, 20, 480, 320, 0, 0,
                        c.hInstance, 0);
    ShowWindow(win, SW_SHOW);
    make(ES_MULTILINE | WS_VSCROLL | ES_AUTOVSCROLL | ES_WANTRETURN);
    plain();
    pump();
    suchen();
    schrift();
    formate();
    pump();
    rtf();
    pump();
    meldungen();
    ablage();
    seiten();
    pump();
    ole();
    /* Absatzenden bleiben, wie sie kamen */
    {
        static const char *const z[] = { "a\rb\rc", "a\n\nb", "a\r\r\nb", "a\r\r\n\rb", "a\r\n\r\r\n\r\nb" };
        int i;
        for (i = 0; i < 5; i++) {
            SetWindowTextA(ed, z[i]);
            text("n");
            val("n.zeilen %d", S(EM_GETLINECOUNT, 0, 0));
        }
    }
    make(ES_AUTOHSCROLL);
    SetWindowTextA(ed, "eine Zeile\r\nzweite");
    text("e");
    val("e.zeilen %d", S(EM_GETLINECOUNT, 0, 0));
    mfc();
    if (stay) {
        DWORD e;
        RECT r;
        make(ES_MULTILINE | WS_VSCROLL | ES_AUTOVSCROLL | ES_WANTRETURN);
        load(doc, SF_RTF, 4000, &e);
        sel(-1, 0);
        sel(100000, 100000);
        load("{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0\\fswiss Arial;}}\\pard\\plain\\f0\\fs20\\par "
             "{\\pntext\\'b7}{\\*\\pn\\pnlvlblt}\\fi-300\\li300 Punkt eins, lang genug, dass die Zeile hier am rechten Rand "
             "umbrechen muss und einger\\'fcckt weitergeht\\par Punkt zwei, H\\sub 2\\nosupersub O und m\\super 2\\par}",
             SF_RTF | SFF_SELECTION, 4000, &e);
        GetClientRect(win, &r);
        MoveWindow(ed, 0, 0, r.right, r.bottom, TRUE);
        SetFocus(ed);
        val("ende");
        CloseHandle(lf);
        {
            MSG q;
            while (GetMessageA(&q, 0, 0, 0)) {
                TranslateMessage(&q);
                DispatchMessageA(&q);
            }
        }
        ExitProcess(0);
    }
    DestroyWindow(win);
    pump();
    val("ende");
    CloseHandle(lf);
    ExitProcess(0);
}
