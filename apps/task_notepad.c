/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NOTEPAD - Texteditor der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf auf dem EDIT-Feld des Kerns (Text bis knapp 64 KB in der
 * lokalen Halde des Vertreters): Neu, Oeffnen, Speichern (unter), Rueck-
 * gaengig, Ausschneiden/Kopieren/Einfuegen, Alles markieren, Suchen und
 * Weitersuchen (F3), Zeichensatz DOS (OEM, Vorgabe - Dateien aus CMD und
 * EDIT) oder Windows (ANSI). LF allein wird beim Laden zu CR LF. Datei als
 * Argument. Drucken mit Dateiname als Kopf- und Seitenzahl als Fusszeile,
 * Uhrzeit/Datum (F5) im Format aus WIN.INI [intl]. FX-Prozess neben GUI.EXE.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"

#define MAXTEXT 60000u
#define CHUNK   4096

#define ID_EDIT     10
#define ID_NEU      100
#define ID_OEFFNEN  101
#define ID_SPEICH   102
#define ID_SPUNTER  103
#define ID_ENDE     104
#define ID_DRUCKEN  105
#define ID_UNDO     110
#define ID_CUT      111
#define ID_COPY     112
#define ID_PASTE    113
#define ID_DEL      114
#define ID_ALL      115
#define ID_SUCHEN   116
#define ID_WEITER   117
#define ID_ZEIT     118
#define ID_OEM      120
#define ID_ANSI     121
#define ID_INFO     130

static HWND hmain, hed;
static HMENU hopt;
static char file[FAPI_PATHLEN];         /* ANSI, leer = unbenannt       */
static char ofile[FAPI_PATHLEN];        /* OEM fuer das FAPI            */
static char buf[CHUNK + 8], out[2 * CHUNK + 8], line[300];
static char pat[80];
static BYTE oem = 1;
static const char FILTER[] = "Textdateien (*.TXT)|*.TXT|Alle Dateien (*.*)|*.*";

/* ---- Zeichensatz ---------------------------------------------------------- */
static void conv(char *s, WORD n, int to_ansi)
{
    static char one[2];
    WORD i;
    if (!oem)
        return;
    for (i = 0; i < n; i++)
        if ((BYTE)s[i] >= 0x80) {
            one[0] = s[i];
            one[1] = 0;
            if (to_ansi)
                GuiOemToAnsi(one, one);
            else
                GuiAnsiToOem(one, one);
            s[i] = one[0];
        }
}

static void title(void)
{
    const char *n = file;
    const char *p;
    for (p = file; *p; p++)
        if (*p == '\\' || *p == ':')
            n = p + 1;
    scopy(line, "Notizen - ", sizeof(line));
    scat(line, *n ? n : "(unbenannt)", sizeof(line));
    GuiSetWindowText(hmain, line);
}

static void set_oem(BYTE v)
{
    oem = v;
    GuiCheckMenuItem(hopt, ID_OEM, oem ? MF_CHECKED : MF_UNCHECKED);
    GuiCheckMenuItem(hopt, ID_ANSI, oem ? MF_UNCHECKED : MF_CHECKED);
}

/* ---- Laden, Speichern ------------------------------------------------------- */
static void clear(void)
{
    GuiSetWindowText(hed, "");
    GuiSendMessage(hed, EM_SETMODIFY, 0, 0);
    GuiSendMessage(hed, EM_EMPTYUNDOBUFFER, 0, 0);
}

static BYTE part;                       /* nur ein Teil ist geladen        */
static int load(const char *ansi)
{
    WORD h, n, i, k;
    unsigned long total = 0;
    BYTE cr = 0;
    GuiAnsiToOem(ansi, ofile);
    h = DosOpen(ofile);
    if (FAPI_FAILED(h)) {
        GuiMessageBox(hmain, "Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen.", "Notizen",
                      MB_OK | MB_ICONEXCLAMATION);
        title();                                /* der alte Text bleibt    */
        return 0;
    }
    scopy(file, ansi, sizeof(file));
    part = 0;
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    GuiSendMessage(hed, EM_SETREADONLY, 0, 0);
    clear();
    for (;;) {
        n = DosRead(h, buf, CHUNK);
        if (FAPI_FAILED(n))
            part = 2;
        if (part || !n)
            break;
        for (i = k = 0; i < n; i++) {            /* LF -> CR LF, ^Z = Ende */
            char c = buf[i];
            if (c == 0x1A)
                break;
            if (c == '\n' && !cr)
                out[k++] = '\r';
            cr = c == '\r';
            out[k++] = c;
        }
        out[k] = 0;
        conv(out, k, 1);
        total += k;
        if (total > MAXTEXT) {
            GuiMessageBox(hmain, "Die Datei ist zu gro\xDF f\xFCr Notizen (\xFC" "ber 60 KB) - "
                          "nur der Anfang ist geladen, Speichern gesperrt.",
                          "Notizen", MB_OK | MB_ICONEXCLAMATION);
            part = 1;
            break;
        }
        GuiSendMessageStr(hed, EM_REPLACESEL, 0, out);
        if (i < n)
            break;
    }
    DosClose(h);
    if (part != 1 && (part || GuiGetWindowTextLength(hed) != (WORD)total)) {
        part = 2;                               /* Lesefehler, Nullbytes   */
        GuiMessageBox(hmain, "Die Datei l\xE4\xDFt sich nicht vollst\xE4ndig zeigen - "
                      "Speichern gesperrt.", "Notizen", MB_OK | MB_ICONEXCLAMATION);
    }
    if (part)
        GuiSendMessage(hed, EM_SETREADONLY, 1, 0);
    GuiSendMessage(hed, EM_SETSEL, 0, MAKELONG(0, 0));
    GuiSendMessage(hed, EM_SETMODIFY, 0, 0);
    GuiSendMessage(hed, EM_EMPTYUNDOBUFFER, 0, 0);
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
    title();
    return 1;
}

static int save_to(const char *ansi)
{
    WORD h, len, off, n;
    if (part) {                                 /* sonst ginge der Rest verloren */
        GuiMessageBox(hmain, "Nur ein Teil der Datei ist geladen - Speichern ist gesperrt.",
                      "Notizen", MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    scopy(line, ansi, sizeof(line));
    GuiAnsiToOem(line, ofile);
    h = DosCreate(ofile);
    if (FAPI_FAILED(h)) {
        GuiMessageBox(hmain, "Die Datei l\xE4\xDFt sich nicht anlegen.", "Notizen",
                      MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    len = GuiGetWindowTextLength(hed);
    for (off = 0; off < len; off += n) {
        n = GuiGetTextPart(hed, off, buf, CHUNK);
        if (!n)
            break;
        conv(buf, n, 0);
        if (DosWrite(h, buf, n) != n)
            break;
    }
    if (FAPI_FAILED(DosClose(h)) || off < len) {
        GuiMessageBox(hmain, "Fehler beim Schreiben (Datentr\xE4ger voll?).", "Notizen",
                      MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    scopy(file, ansi, sizeof(file));
    GuiSendMessage(hed, EM_SETMODIFY, 0, 0);
    title();
    return 1;
}

static int save_as(void)
{
    if (part)
        return save_to(file);                   /* Meldung                 */
    scopy(line, file, sizeof(line));
    if (!GuiFileDialog(hmain, 1, "Speichern unter", FILTER, line, sizeof(line)) || !line[0])
        return 0;
    return save_to(line);
}

static int save(void)
{
    if (!file[0])
        return save_as();
    return save_to(file);
}

/* 1 = weitermachen (gespeichert oder verworfen), 0 = abgebrochen */
static int ask_save(void)
{
    short r;
    if (!GuiSendMessage(hed, EM_GETMODIFY, 0, 0))
        return 1;
    r = GuiMessageBox(hmain, "Der Text wurde ge\xE4ndert. Speichern?", "Notizen",
                      MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL)
        return 0;
    return r == IDNO || save();
}

/* ---- Suchen ----------------------------------------------------------------- */
static BYTE upa(BYTE c)
{
    if (c >= 'a' && c <= 'z') return c - 32;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;   /* Latin-1 */
    return c;
}

static void find_next(void)
{
    WORD len = GuiGetWindowTextLength(hed), pl = slen(pat), off, n, i, j;
    DWORD sel = GuiSendMessage(hed, EM_GETSEL, 0, 0);
    WORD start = HIWORD(sel);
    if (!pl)
        return;
    for (off = start; off < len; ) {
        n = GuiGetTextPart(hed, off, buf, CHUNK);
        if (n < pl)
            break;
        for (i = 0; i + pl <= n; i++) {
            for (j = 0; j < pl && upa(buf[i + j]) == upa(pat[j]); j++)
                ;
            if (j == pl) {
                GuiSendMessage(hed, EM_SETSEL, 0, MAKELONG(off + i, off + i + pl));
                return;
            }
        }
        if (n < CHUNK)
            break;
        off += n - pl + 1;                      /* Ueberlappung          */
    }
    scopy(line, "\"", sizeof(line));
    scat(line, pat, sizeof(line));
    scat(line, "\" nicht gefunden.", sizeof(line));
    GuiMessageBox(hmain, line, "Suchen", MB_OK | MB_ICONINFORMATION);
}

/* ---- Uhrzeit und Datum ------------------------------------------------------ */
static char *num2(char *p, WORD v, int zwei)
{
    if (v >= 1000) *p++ = (char)('0' + v / 1000);
    if (v >= 100) *p++ = (char)('0' + v / 100 % 10);
    if (zwei || v >= 10) *p++ = (char)('0' + v / 10 % 10);
    *p++ = (char)('0' + v % 10);
    return p;
}

static void intl(const char *key, const char *def, char *d, short n)
{
    GuiGetProfile("WIN.INI", "intl", key, def, d, n);
}

static void put_time(void)
{
    static WORD dt[2];
    static char sep[10];
    WORD v[3], y, hh, i, k = 0, order = GuiGetProfileInt("WIN.INI", "intl", "iDate", 1);
    char *p = line;
    DosGetDateTime(dt);
    hh = dt[1] >> 11;                           /* Uhrzeit              */
    intl("sTime", ":", sep, 2);
    if (GuiGetProfileInt("WIN.INI", "intl", "iTime", 1))
        p = num2(p, hh, 1);
    else
        p = num2(p, hh % 12 ? hh % 12 : 12, 0);
    *p++ = sep[0] ? sep[0] : ':';
    p = num2(p, (dt[1] >> 5) & 63, 1);
    if (hh >= 12) intl("s2359", "", sep, sizeof(sep));
    else          intl("s1159", "", sep, sizeof(sep));
    if (sep[0]) *p++ = ' ';
    scopy(p, sep, sizeof(sep));
    p += slen(p);
    *p++ = ' ';
    intl("sShortDate", "", buf, 40);            /* yy = zweistellig     */
    for (i = 0; buf[i]; i++)
        k += buf[i] == 'y';
    y = 1980 + (dt[0] >> 9);
    if (k && k <= 2)
        y %= 100;
    v[order == 1 ? 0 : order == 2 ? 2 : 1] = dt[0] & 31;
    v[order == 0 ? 0 : 1] = (dt[0] >> 5) & 15;
    v[order == 2 ? 0 : 2] = y;
    intl("sDate", ".", sep, 2);
    for (i = 0; i < 3; i++) {
        if (i) *p++ = sep[0] ? sep[0] : '.';
        p = num2(p, v[i], 1);
    }
    *p = 0;
    GuiSendMessageStr(hed, EM_REPLACESEL, 0, line);
}

/* ---- Drucken ------------------------------------------------------------------
   Schrift gleicher Breite (10 Punkt), daher Umbruch nach Zeichen je Zeile;
   Kopf: Dateiname, Fuss: Seite. Rand 3/4 Zoll. */
static struct {
    HDC dc;
    short x, top, y, bot, foot, ch, w;          /* Druckerpunkte        */
    WORD page;
    BYTE open, err;
} pr;

static void pr_center(short y, const char *s)
{
    short n = slen(s), w = LOWORD(GuiGetTextExtent(pr.dc, s, n));
    GuiTextOut(pr.dc, pr.x + (w < pr.w ? (pr.w - w) / 2 : 0), y, s, n);
}

static void pr_end(void)
{
    char *p;
    if (!pr.open)
        return;
    scopy(line, "Seite ", 32);
    p = num2(line + slen(line), pr.page, 0);
    *p = 0;
    pr_center(pr.foot, line);
    if (GuiEndPage(pr.dc) <= 0)
        pr.err = 1;
    pr.open = 0;
}

static void pr_line(const char *s, short n)
{
    const char *f = file, *p;
    if (pr.open && pr.y + pr.ch > pr.bot)
        pr_end();
    if (pr.err)
        return;
    if (!pr.open) {
        if (GuiStartPage(pr.dc) <= 0) {
            pr.err = 1;
            return;
        }
        pr.open = 1;
        pr.page++;
        for (p = file; *p; p++)
            if (*p == '\\' || *p == ':')
                f = p + 1;
        pr_center(pr.top - 2 * pr.ch, *f ? f : "(unbenannt)");
        pr.y = pr.top;
    }
    if (n)
        GuiTextOut(pr.dc, pr.x, pr.y, s, n);
    pr.y += pr.ch;
}

static void print_text(void)
{
    static LOGFONT lf;
    static TEXTMETRIC tm;
    static char zl[256];                        /* Druckzeile           */
    HFONT f;
    short dpi, mg, k = 0, cols;
    WORD len = GuiGetWindowTextLength(hed), off, n, i;
    BYTE voll = 0;                              /* gerade umbrochen     */

    pr.dc = GuiCreateDC(0, "", 0);
    if (!pr.dc) {
        GuiMessageBox(hmain, "Es ist kein Drucker eingerichtet.", "Drucken",
                      MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    dpi = GuiGetDeviceCaps(pr.dc, 90);          /* LOGPIXELSY           */
    if (dpi < 50) dpi = 300;
    lf.lfHeight = -(short)((dpi * 5 + 18) / 36);        /* 10 Punkt     */
    lf.lfWeight = 400;
    lf.lfPitchAndFamily = 0x31;                 /* FIXED_PITCH|FF_MODERN */
    scopy(lf.lfFaceName, "Courier New", sizeof(lf.lfFaceName));
    f = GuiCreateFontIndirect(&lf);
    GuiSelectObjectB(pr.dc, f);
    GuiGetTextMetrics(pr.dc, &tm);
    pr.ch = tm.tmHeight + tm.tmExternalLeading;
    mg = dpi / 4 * 3;
    pr.x = mg;
    pr.w = GuiGetDeviceCaps(pr.dc, 8) - 2 * mg;
    pr.top = mg + 2 * pr.ch;
    pr.foot = GuiGetDeviceCaps(pr.dc, 10) - mg - pr.ch;
    pr.bot = pr.foot - pr.ch;
    pr.page = 0;
    pr.open = pr.err = 0;
    n = LOWORD(GuiGetTextExtent(pr.dc, "0000000000", 10));
    cols = n ? (WORD)pr.w / ((n + 9) / 10) : 80;
    if (cols > sizeof(zl)) cols = sizeof(zl);
    if (cols < 10) cols = 10;

    if (GuiStartDoc(pr.dc, file[0] ? file : "Notizen") <= 0)
        pr.err = 1;
    for (off = 0; !pr.err && off < len; off += n) {
        n = GuiGetTextPart(hed, off, buf, CHUNK);
        if (!n)
            break;
        for (i = 0; i < n && !pr.err; i++) {
            char c = buf[i];
            if (c == '\r')
                continue;
            if (c == '\n') {
                if (!voll || k)                 /* genau volle Zeile:   */
                    pr_line(zl, k);             /* keine leere danach   */
                k = voll = 0;
                continue;
            }
            voll = 0;
            if (c == '\f') {
                if (k) pr_line(zl, k);
                k = 0;
                pr_end();
                continue;
            }
            do
                zl[k++] = c == '\t' ? ' ' : c;
            while (c == '\t' && (k & 7) && k < cols);
            if (k >= cols) {
                pr_line(zl, k);
                k = 0;
                voll = 1;
            }
        }
    }
    if (!pr.err && (k || !pr.page))
        pr_line(zl, k);
    pr_end();
    if (!pr.err)
        GuiEndDoc(pr.dc);
    GuiSelectObjectB(pr.dc, GuiGetStockObject(SYSTEM_FONT));
    GuiDeleteObject(f);
    GuiDeleteDC(pr.dc);
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
    if (pr.err)
        GuiMessageBox(hmain, "Der Text lie\xDF sich nicht drucken.", "Drucken",
                      MB_OK | MB_ICONEXCLAMATION);
}

/* ---- Fenster ------------------------------------------------------------------ */
static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    RECT r;
    switch (m) {
    case WM_CREATE:
        hed = GuiCreateWindow(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL |
                              ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL, 0, 0, 100, 100,
                              h, ID_EDIT, 0);
        GuiSendMessage(hed, EM_LIMITTEXT, (WORD)MAXTEXT, 0);
        return 0;
    case WM_SIZE:
        GuiGetClientRect(h, &r);
        GuiMoveWindow(hed, 0, 0, r.right, r.bottom, 1);
        return 0;
    case WM_SETFOCUS:
        GuiSetFocus(hed);
        return 0;
    case WM_COMMAND:
        switch (wp) {
        case ID_NEU:
            if (ask_save()) {
                clear();
                part = 0;
                GuiSendMessage(hed, EM_SETREADONLY, 0, 0);
                file[0] = 0;
                title();
            }
            return 0;
        case ID_OEFFNEN:
            if (ask_save()) {
                line[0] = 0;
                if (GuiFileDialog(h, 0, "\xD6" "ffnen", FILTER, line, sizeof(line)) && line[0])
                    load(line);
            }
            return 0;
        case ID_SPEICH: save(); return 0;
        case ID_SPUNTER: save_as(); return 0;
        case ID_DRUCKEN: print_text(); return 0;
        case ID_ENDE: GuiPostMessage(h, WM_CLOSE, 0, 0); return 0;
        case ID_UNDO: GuiSendMessage(hed, WM_UNDO, 0, 0); return 0;
        case ID_CUT: GuiSendMessage(hed, WM_CUT, 0, 0); return 0;
        case ID_COPY: GuiSendMessage(hed, WM_COPY, 0, 0); return 0;
        case ID_PASTE: GuiSendMessage(hed, WM_PASTE, 0, 0); return 0;
        case ID_DEL: GuiSendMessage(hed, WM_CLEAR, 0, 0); return 0;
        case ID_ALL: GuiSendMessage(hed, EM_SETSEL, 0, MAKELONG(0, 0xFFFF)); return 0;
        case ID_ZEIT: put_time(); return 0;
        case ID_SUCHEN:
            if (GuiInputBox(h, "Suchen", "Suchen nach:", pat, sizeof(pat)))
                find_next();
            return 0;
        case ID_WEITER:
            if (pat[0]) find_next();
            else GuiPostMessage(h, WM_COMMAND, ID_SUCHEN, 0);
            return 0;
        case ID_OEM: set_oem(1); return 0;
        case ID_ANSI: set_oem(0); return 0;
        case ID_INFO:
            GuiMessageBox(h, "Notizen - Texteditor der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Zeichensatz DOS (Codepage) oder Windows (ANSI)\n"
                          "unter Optionen, F3 sucht weiter.", "Info",
                          MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        break;
    case WM_DROPFILES: {                        /* aus dem Datei-Manager */
        static char nm[300];
        if (GuiDropGet(wp, nm, sizeof(nm)) && ask_save()) {
            GuiSetFocus(hed);                   /* nach vorn             */
            GuiOemToAnsi(nm, line);
            load(line);
        }
        return 0;
    }
    case WM_CLOSE:
        if (ask_save())
            GuiDestroyWindow(h);
        return 0;
    case WM_QUERYENDSESSION:
        return ask_save();
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HMENU mb, m1, m2, m4;
    MSG msg;
    static char args[FAPI_ARGLEN];
    char *a;
    if (!GuiInit("NOTIZEN")) {
        puts("NOTIZEN l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    GuiRegisterClass("Notizen", mainproc, 0, 0, 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_NEU, "&Neu");
    GuiAppendMenu(m1, MF_STRING, ID_OEFFNEN, "\xD6&" "ffnen...");
    GuiAppendMenu(m1, MF_STRING, ID_SPEICH, "&Speichern");
    GuiAppendMenu(m1, MF_STRING, ID_SPUNTER, "Speichern &unter...");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_DRUCKEN, "&Drucken");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "&Beenden");
    m2 = GuiCreatePopupMenu();
    GuiAppendMenu(m2, MF_STRING, ID_UNDO, "&R\xFC" "ckg\xE4ngig\tStrg+Z");
    GuiAppendMenu(m2, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m2, MF_STRING, ID_CUT, "&Ausschneiden\tStrg+X");
    GuiAppendMenu(m2, MF_STRING, ID_COPY, "&Kopieren\tStrg+C");
    GuiAppendMenu(m2, MF_STRING, ID_PASTE, "&Einf\xFCgen\tStrg+V");
    GuiAppendMenu(m2, MF_STRING, ID_DEL, "&L\xF6schen\tEntf");
    GuiAppendMenu(m2, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m2, MF_STRING, ID_ALL, "Alles &markieren");
    GuiAppendMenu(m2, MF_STRING, ID_ZEIT, "Uhrzeit/&Datum\tF5");
    GuiAppendMenu(m2, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m2, MF_STRING, ID_SUCHEN, "&Suchen...");
    GuiAppendMenu(m2, MF_STRING, ID_WEITER, "&Weitersuchen\tF3");
    hopt = GuiCreatePopupMenu();
    GuiAppendMenu(hopt, MF_STRING, ID_OEM, "Zeichensatz &DOS (Codepage)");
    GuiAppendMenu(hopt, MF_STRING, ID_ANSI, "Zeichensatz &Windows (ANSI)");
    m4 = GuiCreatePopupMenu();
    GuiHelpMenu(m4, HLP_NOTEPAD, 1);
    GuiAppendMenu(m4, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m4, MF_STRING, ID_INFO, "I&nfo...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Datei");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Bearbeiten");
    GuiAppendMenu(mb, MF_POPUP, hopt, "&Optionen");
    GuiAppendMenu(mb, MF_POPUP, m4, "&Hilfe");
    hmain = GuiCreateWindow(0, "Notizen", "Notizen", WS_OVERLAPPEDWINDOW, 40, 30, 560, 380,
                            0, mb, 0);
    set_oem(1);
    GuiDropAccept(hmain, 1);
    DosGetArgs(args);
    a = skip(args);
    if (*a == '"')                      /* "C:\Lange Datei.TXT"          */
        word(a, a, FAPI_ARGLEN);
    if (*a) {
        GuiOemToAnsi(a, line);                  /* Befehlszeile ist OEM  */
        load(line);
    } else
        title();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hed);
    while (GuiGetMessage(&msg, 0, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F3) {
            GuiPostMessage(hmain, WM_COMMAND, ID_WEITER, 0);
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F5) {
            put_time();
            continue;
        }
        GuiTranslateMessage(&msg);
        GuiDispatchMessage(&msg);
    }
    GuiTerm();
    DosExit(0);
}
