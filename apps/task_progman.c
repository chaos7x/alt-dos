/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PROGMAN - Shell der Oberflaeche ("Programme", docs/GUI-NATIV.md)
 *
 * Eigener Entwurf: Gruppen als MDI-Fenster mit Symbolen, Starten per
 * Doppelklick oder Eingabe, Gruppen und Programme anlegen, aendern,
 * loeschen, Ausfuehren, Fenster anordnen, Oberflaeche beenden. Ablage in
 * PROGRAMM.INI im Verzeichnis der Oberflaeche (Vorgabe X:\DOS\GUI):
 *   [Gruppen]   1=Name|x|y|cx|cy|zustand ...
 *   [Gruppe n]  1=Titel|Befehl|Symboldatei|Nummer ...
 * Laeuft als FX-Prozess neben GUI.EXE; Texte sind ANSI.
 * Dateinamen wie Windows 3.1 (PROGMAN, WINFILE, NOTEPAD, CLOCK, CALC,
 * 03.12.2026); Eintraege mit den alten Namen (PROGRAMM.EXE ...) nimmt
 * load() mit den neuen. Die INI behaelt ihren Namen (PROGMAN.INI waere
 * die von Windows, falls WINDIR dorthin zeigt).
 */
#include "fapi.h"
#include "atgui.h"

#define NGRP    8
#define NITEM   24
#define CW      100                     /* Zelle eines Symbols            */
#define CH      66

#define ID_NEU      100
#define ID_OEFFNEN  101
#define ID_EIGEN    102
#define ID_LOESCHEN 103
#define ID_AUSF     104
#define ID_ENDE     105
#define ID_UEBER    110
#define ID_NEBEN    111
#define ID_ANORD    112
#define ID_INFO     120
#define ID_CLIENT   1
#define ID_FIRST    500                 /* Fenster-Menue: Gruppen         */

struct item {
    char  title[24];
    char  cmd[72];
    char  icon[40];
    BYTE  idx;
    HICON hi;
};
struct grp {
    char  name[24];
    HWND  h;
    short n, sel;
    short x, y, cx, cy, st;
    struct item it[NITEM];
};
static struct grp g[NGRP];
static short ng;
static HWND hframe, hclient;
static HBRUSH hsel;
static HMENU hwinmenu;
static char windir[80];
static const char INI[] = "PROGRAMM.INI";
static char line[200], tmp[200];
static BYTE tpl[700];

/* ---- kleine Hilfen ------------------------------------------------------ */
static short slen(const char *s) { short n = 0; while (s[n]) n++; return n; }
static void scpy(char *d, const char *s, short n)
{
    while (--n > 0 && *s)
        *d++ = *s++;
    *d = 0;
}
static void scat(char *d, const char *s) { scpy(d + slen(d), s, 200); }
static void bcpy(void *d, const void *s, WORD n)  /* statt Strukturzuweisung */
{
    BYTE *a = d;
    const BYTE *b = s;
    while (n--)
        *a++ = *b++;
}
static void num(char *d, short v)
{
    char b[7];
    short i = 0;
    WORD u = v < 0 ? (WORD)-v : (WORD)v;
    if (v < 0)
        *d++ = '-';
    do b[i++] = (char)('0' + u % 10); while (u /= 10);
    while (i) *d++ = b[--i];
    *d = 0;
}
static short atoi_(const char *s)
{
    short v = 0, neg = 0;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    return neg ? -v : v;
}
static short upc(char c) { return c >= 'a' && c <= 'z' ? c - 32 : (BYTE)c; }
/* gleich ohne Gross/klein */
static short ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y)
            return 0;
    }
    return *a == *b;
}

static short ends_with(const char *s, const char *e)
{
    short a = slen(s), b = slen(e), i;
    if (a < b) return 0;
    for (i = 0; i < b; i++)
        if (upc(s[a - b + i]) != upc(e[i]))
            return 0;
    return 1;
}
/* naechstes Feld bis '|' -> d, Zeiger dahinter */
static const char *field(const char *s, char *d, short n)
{
    while (*s && *s != '|') {
        if (n > 1) { *d++ = *s; n--; }
        s++;
    }
    *d = 0;
    return *s ? s + 1 : s;
}
static void secname(char *d, short gi)
{
    scpy(d, "Gruppe ", 20);
    num(d + 7, gi + 1);
}

/* ---- Symbole ------------------------------------------------------------ */
static HICON icon_for(struct item *it)
{
    HICON h = 0;
    if (it->icon[0]) {
        if (it->icon[1] == ':' || it->icon[0] == '\\')
            scpy(tmp, it->icon, sizeof(tmp));
        else {
            scpy(tmp, windir, sizeof(tmp));
            scat(tmp, "\\");
            scat(tmp, it->icon);
        }
        h = GuiExtractIcon(tmp, it->idx);
    }
    if (h <= 1) {                       /* aus dem Programm (Win16)       */
        short i;
        for (i = 0; it->cmd[i] && it->cmd[i] != ' '; i++)
            tmp[i] = it->cmd[i];
        tmp[i] = 0;
        if (ends_with(tmp, ".EXE"))
            h = GuiExtractIcon(tmp, 0);
    }
    if (h <= 1) {
        scpy(tmp, windir, sizeof(tmp));
        scat(tmp, "\\STANDARD.ICO");
        h = GuiExtractIcon(tmp, 0);
    }
    if (h <= 1)
        h = GuiLoadIcon(IDI_APPLICATION);
    return h;
}

/* ---- Ablage --------------------------------------------------------------- */
static void save_grp(short gi)
{
    struct grp *p = &g[gi];
    char sec[20], key[6];
    short i;
    secname(sec, gi);
    GuiWriteProfile(INI, sec, 0, 0);            /* Abschnitt neu        */
    for (i = 0; i < p->n; i++) {
        struct item *it = &p->it[i];
        num(key, i + 1);
        scpy(line, it->title, sizeof(line));
        scat(line, "|"); scat(line, it->cmd);
        scat(line, "|"); scat(line, it->icon);
        scat(line, "|"); num(line + slen(line), it->idx);
        GuiWriteProfile(INI, sec, key, line);
    }
}
static void save_list(void)
{
    char key[6];
    short i;
    GuiWriteProfile(INI, "Gruppen", 0, 0);
    for (i = 0; i < ng; i++) {
        struct grp *p = &g[i];
        RECT r;
        POINT pt;
        if (p->h && !GuiIsIconic(p->h)) {
            GuiGetWindowRect(p->h, &r);
            pt.x = r.left; pt.y = r.top;
            GuiScreenToClient(hclient, &pt);
            p->x = pt.x; p->y = pt.y;
            p->cx = r.right - r.left; p->cy = r.bottom - r.top;
        }
        p->st = p->h && GuiIsIconic(p->h) ? 1 : 0;
        num(key, i + 1);
        scpy(line, p->name, sizeof(line));
        scat(line, "|"); num(line + slen(line), p->x);
        scat(line, "|"); num(line + slen(line), p->y);
        scat(line, "|"); num(line + slen(line), p->cx);
        scat(line, "|"); num(line + slen(line), p->cy);
        scat(line, "|"); num(line + slen(line), p->st);
        GuiWriteProfile(INI, "Gruppen", key, line);
    }
}

static void add_item(short gi, const char *t, const char *c, const char *ic)
{
    struct item *it;
    if (g[gi].n >= NITEM)
        return;
    it = &g[gi].it[g[gi].n++];
    scpy(it->title, t, sizeof(it->title));
    scpy(it->cmd, c, sizeof(it->cmd));
    scpy(it->icon, ic, sizeof(it->icon));
    it->idx = 0;
    it->hi = 0;
}

static void defaults(void)
{
    ng = 2;
    scpy(g[0].name, "Hauptgruppe", sizeof(g[0].name));
    g[0].x = 10; g[0].y = 10; g[0].cx = 430; g[0].cy = 220;
    add_item(0, "Dateien", "WINFILE.EXE", "WINFILE.ICO");
    add_item(0, "Notizen", "NOTEPAD.EXE", "NOTEPAD.ICO");
    add_item(0, "Befehlszeile", "CMD.EXE", "FENSTER.ICO");
    add_item(0, "DOS-Box", "COMMAND.COM", "DOS.ICO");
    add_item(0, "Systeminfo", "SYSINFO.EXE", "SYSINFO.ICO");
    add_item(0, "Systemsteuerung", "CONTROL.EXE", "CONTROL.ICO");
    scpy(g[1].name, "Zubeh\xF6r", sizeof(g[1].name));
    g[1].x = 60; g[1].y = 160; g[1].cx = 360; g[1].cy = 160;
    add_item(1, "Uhr", "CLOCK.EXE", "CLOCK.ICO");
    add_item(1, "Rechner", "CALC.EXE", "CALC.ICO");
    save_grp(0);
    save_grp(1);
}

/* alte Dateinamen der eigenen Programme (bis 03.12.2026) */
static void renamed(char *s, short n)
{
    static const char *const tab[] = {
        "PROGRAMM", "PROGMAN", "DATEIEN", "WINFILE", "NOTIZEN", "NOTEPAD",
        "UHR", "CLOCK", "RECHNER", "CALC" };
    short i, k, l;
    for (i = 0; i < 10; i += 2) {
        const char *o = tab[i];
        l = slen(o);
        for (k = 0; k < l && upc(s[k]) == o[k]; k++)
            ;
        if (k == l && s[l] == '.') {
            scpy(tmp, s + l, sizeof(tmp));
            scpy(s, tab[i + 1], n);
            scpy(s + slen(s), tmp, n - slen(s));
            return;
        }
    }
}

static void load(void)
{
    char key[6], sec[20], f[16];
    const char *s;
    short i, k;
    ng = 0;
    for (i = 0; i < NGRP; i++) {
        num(key, i + 1);
        if (!GuiGetProfile(INI, "Gruppen", key, "", line, sizeof(line)))
            break;
        s = field(line, g[i].name, sizeof(g[i].name));
        s = field(s, f, sizeof(f)); g[i].x = atoi_(f);
        s = field(s, f, sizeof(f)); g[i].y = atoi_(f);
        s = field(s, f, sizeof(f)); g[i].cx = atoi_(f);
        s = field(s, f, sizeof(f)); g[i].cy = atoi_(f);
        field(s, f, sizeof(f)); g[i].st = atoi_(f);
        secname(sec, i);
        g[i].n = 0;
        for (k = 0; k < NITEM; k++) {
            struct item *it = &g[i].it[k];
            num(key, k + 1);
            if (!GuiGetProfile(INI, sec, key, "", line, sizeof(line)))
                break;
            s = field(line, it->title, sizeof(it->title));
            s = field(s, it->cmd, sizeof(it->cmd));
            s = field(s, it->icon, sizeof(it->icon));
            renamed(it->cmd, sizeof(it->cmd));
            renamed(it->icon, sizeof(it->icon));
            field(s, f, sizeof(f));
            it->idx = (BYTE)atoi_(f);
            it->hi = 0;
            g[i].n++;
        }
        ng++;
    }
    if (!ng) {
        defaults();
        save_list();
    }
}

/* ---- Gruppenfenster -------------------------------------------------------- */
static short grp_of(HWND h)
{
    short i;
    for (i = 0; i < ng; i++)
        if (g[i].h == h)
            return i;
    return -1;
}

static short cols_of(HWND h)
{
    RECT r;
    short c;
    GuiGetClientRect(h, &r);
    c = r.right / CW;
    return c < 1 ? 1 : c;
}

static void cell_c(short c, short i, RECT *r)
{
    r->left = (i % c) * CW;
    r->top = (i / c) * CH + 4;
    r->right = r->left + CW;
    r->bottom = r->top + CH;
}
static void cell(HWND h, short i, RECT *r)
{
    cell_c(cols_of(h), i, r);
}

static void start(struct item *it)
{
    if (ends_with(it->cmd, ".CMD")) {          /* Stapeldatei von CMD   */
        scpy(line, "CMD.EXE /C ", sizeof(line));
        scat(line, it->cmd);
    } else if (ieq(it->cmd, "COMMAND.COM") || ieq(it->cmd, "COMMAND")) {
        /* COMMAND.COM liegt in \DOS\MDOS (nicht im PATH): voller Pfad auf
           dem Startlaufwerk (Laufwerk aus COMSPEC) - gilt auch fuer schon
           gespeicherte Gruppen */
        static char cs[80];
        scpy(line, "C:\\DOS\\MDOS\\COMMAND.COM", sizeof(line));
        if (!FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) && cs[0] && cs[1] == ':')
            line[0] = cs[0];
    } else
        scpy(line, it->cmd, sizeof(line));
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    if (GuiWinExec(line, SW_SHOWNORMAL) < 32) {
        scpy(tmp, "\"", sizeof(tmp));
        scat(tmp, it->cmd);
        scat(tmp, "\" lie\xDF sich nicht starten.");
        GuiMessageBox(hframe, tmp, "Programme", MB_OK | MB_ICONEXCLAMATION);
    }
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
}

/* nur das Feld von Eintrag i neu zeichnen (Auswahl, Fokus) - das ganze
   Fenster dauerte auf dem 386 sichtbar Symbol fuer Symbol */
static void inv_item(HWND h, short i)
{
    RECT r;
    if (i < 0)
        return;
    cell(h, i, &r);
    GuiInvalidateRect(h, &r, 1);
}

static void grp_paint(HWND h, short gi)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    struct grp *p = &g[gi];
    short i, c = cols_of(h);            /* Spalten, Fokus, Farbe einmal: */
    HWND foc = GuiGetFocus();           /* jeder Aufruf mit Ergebnis     */
    DWORD hl = GuiGetSysColor(COLOR_HIGHLIGHTTEXT);     /* leert das Buendel */
    RECT r, t;
    GuiSetBkMode(dc, TRANSPARENT);
    for (i = 0; p && i < p->n; i++) {
        struct item *it = &p->it[i];
        cell_c(c, i, &r);
        if (r.right <= ps.rcPaint.left || r.left >= ps.rcPaint.right ||
            r.bottom <= ps.rcPaint.top || r.top >= ps.rcPaint.bottom)
            continue;                   /* nicht im neuen Bereich        */
        if (!it->hi)
            it->hi = icon_for(it);
        GuiDrawIcon(dc, r.left + (CW - 32) / 2, r.top + 2, it->hi);
        t.left = r.left + 2; t.right = r.right - 2;
        t.top = r.top + 36; t.bottom = r.bottom;
        if (i == p->sel && foc == h) {
            RECT m;
            short tw = LOWORD(GuiGetTextExtent(dc, it->title, -1));
            m.left = r.left + (CW - tw) / 2 - 2;
            m.right = m.left + tw + 4;
            if (m.left < t.left) { m.left = t.left; m.right = t.right; }
            m.top = t.top;
            m.bottom = t.top + 18;
            GuiFillRect(dc, &m, hsel);
            GuiSetTextColor(dc, hl);
        } else
            GuiSetTextColor(dc, RGB(0, 0, 0));
        GuiDrawTextB(dc, it->title, -1, &t, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
    }
    GuiEndPaint(h, &ps);
}

static short hit(HWND h, short gi, short x, short y)
{
    short c = cols_of(h), i;
    if (x < 0 || y < 4)
        return -1;
    i = ((y - 4) / CH) * c + x / CW;
    if (x / CW >= c || i >= g[gi].n)
        return -1;
    return i;
}

static long grpproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short gi = grp_of(h), i;
    if (gi < 0)
        return GuiDefMDIChildProc(h, m, wp, lp);
    switch (m) {
    case WM_PAINT:
        grp_paint(h, gi);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        inv_item(h, g[gi].sel);
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        i = hit(h, gi, (short)LOWORD(lp), (short)HIWORD(lp));
        if (i >= 0 && i != g[gi].sel) {
            inv_item(h, g[gi].sel);
            g[gi].sel = i;
            inv_item(h, i);
        }
        if (m == WM_LBUTTONDBLCLK && i >= 0)
            start(&g[gi].it[i]);
        break;
    case WM_KEYDOWN: {
        short c = cols_of(h), s = g[gi].sel, n = g[gi].n;
        if ((wp == VK_F6 || wp == VK_TAB) && GuiGetKeyState(VK_CONTROL) < 0) {
            GuiSendMessage(hclient, WM_MDINEXT, 0, 0);   /* naechste Gruppe */
            return 0;
        }
        if (!n)
            break;
        if (wp == VK_LEFT && s > 0) s--;
        else if (wp == VK_RIGHT && s < n - 1) s++;
        else if (wp == VK_UP && s >= c) s -= c;
        else if (wp == VK_DOWN && s + c < n) s += c;
        else if (wp == VK_HOME) s = 0;
        else if (wp == VK_END) s = n - 1;
        else if (wp == VK_RETURN) {
            if (s >= 0) start(&g[gi].it[s]);
            return 0;
        } else if (wp == VK_DELETE) {
            GuiPostMessage(hframe, WM_COMMAND, ID_LOESCHEN, 0);
            return 0;
        }
        if (s < 0) s = 0;
        if (s != g[gi].sel) {
            inv_item(h, g[gi].sel);
            g[gi].sel = s;
            inv_item(h, s);
        }
        return 0;
    }
    case WM_SIZE:
        GuiInvalidateRect(h, 0, 1);
        break;
    case WM_CLOSE:                              /* Gruppen nur verkleinern */
        GuiShowWindow(h, SW_MINIMIZE);
        return 0;
    }
    return GuiDefMDIChildProc(h, m, wp, lp);
}

static void open_grp(short gi)
{
    struct grp *p = &g[gi];
    short cx = p->cx > 60 ? p->cx : 360, cy = p->cy > 40 ? p->cy : 180;
    p->sel = p->n ? 0 : -1;
    p->h = 0;
    p->h = GuiMDICreate(hclient, "PGruppe", p->name, p->x, p->y, cx, cy, 0, gi);
    if (p->h && p->st == 1)
        GuiShowWindow(p->h, SW_MINIMIZE);
}

static short active_grp(void)
{
    HWND a = (HWND)GuiSendMessage(hclient, WM_MDIGETACTIVE, 0, 0);
    return grp_of(a);
}

/* ---- Dialoge ----------------------------------------------------------- */
static char d1[72], d2[72], d3[40];
static short dsel;

static long dproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiSetDlgItemText(h, 11, d1);
        GuiSetDlgItemText(h, 12, d2);
        GuiSetDlgItemText(h, 13, d3);
        GuiCheckDlgButton(h, 21, dsel == 0);
        GuiCheckDlgButton(h, 22, dsel == 1);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK) {
            GuiGetDlgItemText(h, 11, d1, sizeof(d1));
            GuiGetDlgItemText(h, 12, d2, sizeof(d2));
            GuiGetDlgItemText(h, 13, d3, sizeof(d3));
            dsel = GuiIsDlgButtonChecked(h, 22) ? 1 : 0;
        }
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void okcancel(struct dlgb *d, short y, short w)
{
    DlgItem(d, w / 2 - 54, y, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(d, w / 2 + 4, y, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON",
            "Abbrechen");
}

static short dlg_field(const char *title, const char *label)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 60, 60, 200, 64, title);
    DlgItem(&d, 8, 8, 184, 10, 0xFFFF, SS_LEFT, "STATIC", label);
    DlgItem(&d, 8, 20, 184, 12, 11, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    okcancel(&d, 42, 200);
    return GuiDialogBox(tpl, d.n, hframe, dproc, 0);
}

static short dlg_item(const char *title)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 50, 50, 220, 104, title);
    DlgItem(&d, 8, 10, 56, 10, 0xFFFF, SS_LEFT, "STATIC", "&Titel:");
    DlgItem(&d, 66, 8, 146, 12, 11, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 30, 56, 10, 0xFFFF, SS_LEFT, "STATIC", "&Befehl:");
    DlgItem(&d, 66, 28, 146, 12, 12, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 50, 56, 10, 0xFFFF, SS_LEFT, "STATIC", "&Symbol:");
    DlgItem(&d, 66, 48, 146, 12, 13, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 66, 204, 10, 0xFFFF, SS_LEFT, "STATIC",
            "(Symboldatei .ICO oder Programm; leer = aus dem Programm)");
    okcancel(&d, 84, 220);
    return GuiDialogBox(tpl, d.n, hframe, dproc, 0);
}

static short dlg_neu(void)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 70, 60, 170, 70,
             "Neu");
    DlgItem(&d, 10, 8, 150, 12, 21, BS_AUTORADIOBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON",
            "Programm&gruppe");
    DlgItem(&d, 10, 22, 150, 12, 22, BS_AUTORADIOBUTTON, "BUTTON", "&Programm");
    okcancel(&d, 48, 170);
    return GuiDialogBox(tpl, d.n, hframe, dproc, 0);
}

static void cmd_neu(void)
{
    short gi = active_grp();
    dsel = gi >= 0 ? 1 : 0;
    d1[0] = d2[0] = d3[0] = 0;
    if (dlg_neu() != IDOK)
        return;
    if (dsel == 0) {
        if (ng >= NGRP) {
            GuiMessageBox(hframe, "Es gibt schon zu viele Gruppen.", "Programme", MB_OK);
            return;
        }
        d1[0] = 0;
        if (dlg_field("Neue Gruppe", "&Name der Gruppe:") != IDOK || !d1[0])
            return;
        gi = ng++;
        scpy(g[gi].name, d1, sizeof(g[gi].name));
        g[gi].n = 0;
        g[gi].x = (short)0x8000; g[gi].y = (short)0x8000;
        g[gi].cx = (short)0x8000; g[gi].cy = (short)0x8000;
        g[gi].st = 0;
        open_grp(gi);
        save_grp(gi);
        save_list();
        return;
    }
    if (gi < 0) {
        GuiMessageBox(hframe, "Bitte zuerst eine Gruppe ausw\xE4hlen.", "Programme", MB_OK);
        return;
    }
    if (g[gi].n >= NITEM) {
        GuiMessageBox(hframe, "Die Gruppe ist voll.", "Programme", MB_OK);
        return;
    }
    d1[0] = d2[0] = d3[0] = 0;
    if (dlg_item("Neues Programm") != IDOK || !d2[0])
        return;
    if (!d1[0])
        scpy(d1, d2, sizeof(d1));
    add_item(gi, d1, d2, d3);
    g[gi].sel = g[gi].n - 1;
    save_grp(gi);
    GuiInvalidateRect(g[gi].h, 0, 1);
}

static void cmd_eigen(void)
{
    short gi = active_grp(), s;
    struct item *it;
    if (gi < 0)
        return;
    s = g[gi].sel;
    if (s < 0 || s >= g[gi].n) {               /* Gruppe umbenennen     */
        scpy(d1, g[gi].name, sizeof(d1));
        if (dlg_field("Gruppe", "&Name der Gruppe:") == IDOK && d1[0]) {
            scpy(g[gi].name, d1, sizeof(g[gi].name));
            GuiSetWindowText(g[gi].h, d1);
            save_list();
        }
        return;
    }
    it = &g[gi].it[s];
    scpy(d1, it->title, sizeof(d1));
    scpy(d2, it->cmd, sizeof(d2));
    scpy(d3, it->icon, sizeof(d3));
    if (dlg_item("Eigenschaften") != IDOK || !d2[0])
        return;
    scpy(it->title, d1[0] ? d1 : d2, sizeof(it->title));
    scpy(it->cmd, d2, sizeof(it->cmd));
    scpy(it->icon, d3, sizeof(it->icon));
    if (it->hi)
        GuiDestroyIcon(it->hi);
    it->hi = 0;
    save_grp(gi);
    GuiInvalidateRect(g[gi].h, 0, 1);
}

static void cmd_loeschen(void)
{
    short gi = active_grp(), s, i;
    if (gi < 0)
        return;
    s = g[gi].sel;
    if (s >= 0 && s < g[gi].n) {
        scpy(tmp, "Programm \"", sizeof(tmp));
        scat(tmp, g[gi].it[s].title);
        scat(tmp, "\" l\xF6schen?");
        if (GuiMessageBox(hframe, tmp, "L\xF6schen", MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        if (g[gi].it[s].hi)
            GuiDestroyIcon(g[gi].it[s].hi);
        for (i = s; i < g[gi].n - 1; i++)
            bcpy(&g[gi].it[i], &g[gi].it[i + 1], sizeof(struct item));
        g[gi].n--;
        if (g[gi].sel >= g[gi].n)
            g[gi].sel = g[gi].n - 1;
        save_grp(gi);
        GuiInvalidateRect(g[gi].h, 0, 1);
        return;
    }
    scpy(tmp, "Gruppe \"", sizeof(tmp));
    scat(tmp, g[gi].name);
    scat(tmp, "\" mit allen Eintr\xE4gen l\xF6schen?");
    if (GuiMessageBox(hframe, tmp, "L\xF6schen", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    GuiSendMessage(hclient, WM_MDIDESTROY, g[gi].h, 0);
    for (i = gi; i < ng - 1; i++) {
        bcpy(&g[i], &g[i + 1], sizeof(struct grp));
        save_grp(i);
    }
    ng--;
    secname(tmp, ng);
    GuiWriteProfile(INI, tmp, 0, 0);
    save_list();
}

static void cmd_ausf(void)
{
    struct item it;
    d1[0] = 0;
    if (dlg_field("Ausf\xFChren", "&Befehlszeile:") != IDOK || !d1[0])
        return;
    scpy(it.cmd, d1, sizeof(it.cmd));
    start(&it);
}

/* ---- Rahmen ---------------------------------------------------------------- */
static long frameproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short gi;
    switch (m) {
    case WM_CREATE:
        hclient = GuiCreateMDIClient(h, hwinmenu, ID_FIRST, ID_CLIENT);
        return 0;
    case WM_COMMAND:
        switch (wp) {
        case ID_NEU: cmd_neu(); return 0;
        case ID_OEFFNEN:
            gi = active_grp();
            if (gi >= 0 && g[gi].sel >= 0 && g[gi].sel < g[gi].n)
                start(&g[gi].it[g[gi].sel]);
            return 0;
        case ID_EIGEN: cmd_eigen(); return 0;
        case ID_LOESCHEN: cmd_loeschen(); return 0;
        case ID_AUSF: cmd_ausf(); return 0;
        case ID_ENDE: GuiPostMessage(h, WM_CLOSE, 0, 0); return 0;
        case ID_UEBER: GuiSendMessage(hclient, WM_MDICASCADE, 0, 0); return 0;
        case ID_NEBEN: GuiSendMessage(hclient, WM_MDITILE, 0, 0); return 0;
        case ID_ANORD: GuiSendMessage(hclient, WM_MDIICONARRANGE, 0, 0); return 0;
        case ID_INFO:
            GuiMessageBox(h, "Programme - Shell der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Doppelklick oder Eingabe startet ein Programm,\n"
                          "Datei/Neu legt Gruppen und Programme an.",
                          "Info", MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (GuiMessageBox(h, "Die Oberfl\xE4" "che wird beendet.", "Programme",
                          MB_OKCANCEL | MB_ICONINFORMATION) != IDOK)
            return 0;
        save_list();
        GuiExitWindows();
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefFrameProc(h, hclient, m, wp, lp);
}

void main(void)
{
    HMENU mb, m1, m3;
    short i;
    if (!GuiInit("PROGRAMM")) {
        puts("PROGRAMM ist die Shell der Oberfl\x84" "che - Start mit GUI.\r\n");
        DosExit(1);
    }
    GuiGetWindowsDirectory(windir, sizeof(windir));
    {
        static char od[80];
        GuiAnsiToOem(windir, od);
        DosMkDir(od);                       /* INI und Symbole liegen dort */
    }
    load();
    hsel = GuiCreateSolidBrush(GuiGetSysColor(COLOR_HIGHLIGHT));
    GuiRegisterClass("Programme", frameproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("PGruppe", grpproc, CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW,
                     GuiGetStockObject(WHITE_BRUSH), 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_NEU, "&Neu...");
    GuiAppendMenu(m1, MF_STRING, ID_OEFFNEN, "\xD6&ffnen\tEingabe");
    GuiAppendMenu(m1, MF_STRING, ID_EIGEN, "&Eigenschaften...");
    GuiAppendMenu(m1, MF_STRING, ID_LOESCHEN, "&L\xF6schen\tEntf");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_AUSF, "&Ausf\xFChren...");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "Oberfl\xE4" "che &beenden");
    hwinmenu = GuiCreatePopupMenu();
    GuiAppendMenu(hwinmenu, MF_STRING, ID_UEBER, "\xDC&berlappend");
    GuiAppendMenu(hwinmenu, MF_STRING, ID_NEBEN, "&Nebeneinander");
    GuiAppendMenu(hwinmenu, MF_STRING, ID_ANORD, "&Symbole anordnen");
    m3 = GuiCreatePopupMenu();
    GuiAppendMenu(m3, MF_STRING, ID_INFO, "&Info...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Datei");
    GuiAppendMenu(mb, MF_POPUP, hwinmenu, "&Fenster");
    GuiAppendMenu(mb, MF_POPUP, m3, "&Hilfe");
    hframe = GuiCreateWindow(0, "Programme", "Programme", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             0, 0, GuiGetSystemMetrics(SM_CXSCREEN),
                             GuiGetSystemMetrics(SM_CYSCREEN), 0, mb, 0);
    for (i = 0; i < ng; i++)
        open_grp(i);
    GuiShowWindow(hframe, SW_SHOWNORMAL);
    GuiUpdateWindow(hframe);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
