/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PROGMAN - Shell der Oberflaeche ("Programme", docs/GUI-NATIV.md)
 *
 * Eigener Entwurf: Gruppen als MDI-Fenster mit Symbolen, Starten per
 * Doppelklick oder Eingabe, Gruppen und Programme anlegen, aendern,
 * loeschen, Ausfuehren, Fenster anordnen, Oberflaeche beenden. Ablage in
 * PROGRAMM.INI im Verzeichnis der Oberflaeche (Windows-Verzeichnis, Vorgabe X:\DOS):
 *   [Gruppen]   1=Name|x|y|cx|cy|zustand (0 normal, 1 Symbol, 2 gross) ...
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
#define CH      70                      /* Platz fuer zwei Titelzeilen   */

#define ID_NEU      100
#define ID_OEFFNEN  101
#define ID_EIGEN    102
#define ID_LOESCHEN 103
#define ID_AUSF     104
#define ID_ENDE     105
#define ID_VERSCH   106
#define ID_KOPIE    107
#define ID_AUTO     130                 /* Optionen                       */
#define ID_MINRUN   131
#define ID_SAVE     132
#define ID_UEBER    110
#define ID_NEBEN    111
#define ID_ANORD    112
#define ID_INFO     120
#define ID_HINHALT  121                 /* Hilfe (es gibt keine: grau)    */
#define ID_HSUCHEN  122
#define ID_HBENUTZ  123
#define ID_HLERN    124
#define ID_CLIENT   1
#define ID_FIRST    500                 /* Fenster-Menue: Gruppen         */

struct item {
    char  title[40];                    /* wie Windows 3.1 */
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
    short sy;                           /* Bildlauf: Pixel nach unten     */
    struct item it[NITEM];
};
static struct grp g[NGRP];
static short ng;
static HWND hframe, hclient;
static HBRUSH hsel;
static HFONT hfnt;                      /* kleine Schrift der Beschriftung */
static HMENU hwinmenu;
static char windir[80];
static const char INI[] = "PROGRAMM.INI";
static char line[200], tmp[200];
static BYTE tpl[700];
/* Optionen wie der Programm-Manager von Windows 3.1, [Settings] der INI:
   SaveSettings, AutoArrange, MinOnRun, Window (links oben rechts unten
   Zustand), Order (Gruppen von unten nach oben) */
static BYTE o_save = 1, o_auto = 1, o_minrun;
static HMENU hoptmenu;
static short dcomb = -1;                /* Dialog mit Gruppenliste        */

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
static short GuiGetProfileInt_(const char *f, const char *sec, const char *key, short def)
{
    char b[8];
    if (!GuiGetProfile(f, sec, key, "", b, sizeof(b)) || !b[0])
        return def;
    return atoi_(b);
}
static void secname(char *d, short gi)
{
    scpy(d, "Gruppe ", 20);
    num(d + 7, gi + 1);
}

/* ---- Symbole ------------------------------------------------------------ */
/* Seit 17.12.2026 stecken die Symbole im Programm (Ressourcenteil im
   FX-Format, include/fx.h): PROGMAN.EXE 0 Programm-Manager, 1 Gruppe,
   2 Standard, 3 Befehlszeile, 4 DOS-Box; CONTROL.EXE 0, dann die Bereiche.
   Alte Eintraege mit .ICO-Namen, deren Datei fehlt, finden hier hin.     */
static const char *const old_ico[] = {
    "PROGMAN", "PROGMAN.EXE", "0", "GRUPPE", "PROGMAN.EXE", "1",
    "STANDARD", "PROGMAN.EXE", "2", "FENSTER", "PROGMAN.EXE", "3",
    "DOS", "PROGMAN.EXE", "4", "CPFARBE", "CONTROL.EXE", "1",
    "CPANZ", "CONTROL.EXE", "2", "CPMAUS", "CONTROL.EXE", "3",
    "CPTAST", "CONTROL.EXE", "4", "CPZEIT", "CONTROL.EXE", "5",
    "CPLAND", "CONTROL.EXE", "6", "CPKLANG", "CONTROL.EXE", "7",
    "CPSCHR", "CONTROL.EXE", "8", "CPDRUCK", "CONTROL.EXE", "9", 0 };

/* Symbol idx aus Datei f (ohne Pfad: im Windows-Verzeichnis) */
static HICON icon_file(const char *f, short idx)
{
    if (f[1] == ':' || f[0] == '\\')
        scpy(tmp, f, sizeof(tmp));
    else {
        scpy(tmp, windir, sizeof(tmp));
        scat(tmp, "\\");
        scat(tmp, f);
    }
    return GuiExtractIcon(tmp, idx);
}

/* "NAME.ICO" ohne die Datei: Symbol aus dem Programm (Tabelle oben, sonst
   NAME.EXE) */
static HICON icon_old(const char *f)
{
    char n[13];
    short i, k;
    for (i = 0; f[i]; i++)
        if (f[i] == '\\' || f[i] == ':')
            return 0;
    if (!ends_with(f, ".ICO") || i > 12)
        return 0;
    for (k = 0; k < i - 4; k++)
        n[k] = f[k];
    n[k] = 0;
    for (i = 0; old_ico[i]; i += 3)
        if (ieq(n, old_ico[i]))
            return icon_file(old_ico[i + 1], (short)(old_ico[i + 2][0] - '0'));
    scat(n, ".EXE");
    return icon_file(n, 0);
}

static HICON icon_for(struct item *it)
{
    HICON h = 0;
    if (it->icon[0]) {
        h = icon_file(it->icon, it->idx);
        if (h <= 1)
            h = icon_old(it->icon);
    }
    if (h <= 1) {                       /* aus dem Programm (Win16, FX)   */
        short i;
        for (i = 0; it->cmd[i] && it->cmd[i] != ' '; i++)
            tmp[i] = it->cmd[i];
        tmp[i] = 0;
        if (ends_with(tmp, ".EXE"))
            h = GuiExtractIcon(tmp, 0);
    }
    if (h <= 1)
        h = icon_file("PROGMAN.EXE", 2);        /* Standard              */
    if (h <= 1)
        h = GuiLoadIcon(IDI_APPLICATION);
    return h;
}

/* eigenes Symbol (0 = keins, dann das eingebaute) */
static HICON own_icon(short idx)
{
    HICON h = icon_file("PROGMAN.EXE", idx);
    return h > 1 ? h : 0;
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
/* normale Lage einer Gruppe merken (WM_SIZE/WM_MOVE): als Symbol oder
   vergroessert bleibt die letzte normale stehen, wie bei Windows 3.1
   (rcNormal). Vorher las save_list die Lage erst beim Sichern - eine
   Gruppe, die dabei Symbol war, verlor ihre Groesse (vom Nutzer
   gemeldet, 22.12.2026: "Microsoft Office" nach Neustart wieder in der
   Anfangsgroesse) */
static void grp_rect(short gi)
{
    struct grp *p = &g[gi];
    RECT r;
    POINT pt;
    if (!p->h || GuiIsIconic(p->h) || GuiIsZoomed(p->h))
        return;
    GuiGetWindowRect(p->h, &r);
    pt.x = r.left; pt.y = r.top;
    GuiScreenToClient(hclient, &pt);
    p->x = pt.x; p->y = pt.y;
    p->cx = r.right - r.left; p->cy = r.bottom - r.top;
}
static void save_list(void)
{
    char key[6];
    short i;
    GuiWriteProfile(INI, "Gruppen", 0, 0);
    for (i = 0; i < ng; i++) {
        struct grp *p = &g[i];
        grp_rect(i);
        p->st = !p->h ? 0 : GuiIsIconic(p->h) ? 1 : GuiIsZoomed(p->h) ? 2 : 0;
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

static void add_item(short gi, const char *t, const char *c, const char *ic, short idx)
{
    struct item *it;
    if (g[gi].n >= NITEM)
        return;
    it = &g[gi].it[g[gi].n++];
    scpy(it->title, t, sizeof(it->title));
    scpy(it->cmd, c, sizeof(it->cmd));
    scpy(it->icon, ic, sizeof(it->icon));
    it->idx = (BYTE)idx;
    it->hi = 0;
}

static void defaults(void)
{
    ng = 2;
    scpy(g[0].name, "Hauptgruppe", sizeof(g[0].name));
    g[0].x = 10; g[0].y = 10; g[0].cx = 430; g[0].cy = 220;
    /* Symbole aus dem Programm (leer), CMD und DOS-Box aus PROGMAN.EXE */
    add_item(0, "Dateien", "WINFILE.EXE", "", 0);
    add_item(0, "Notizen", "NOTEPAD.EXE", "", 0);
    add_item(0, "Befehlszeile", "CMD.EXE", "PROGMAN.EXE", 3);
    add_item(0, "DOS-Box", "COMMAND.COM", "PROGMAN.EXE", 4);
    add_item(0, "Systeminfo", "SYSINFO.EXE", "", 0);
    add_item(0, "Systemsteuerung", "CONTROL.EXE", "", 0);
    add_item(0, "Druck-Manager", "DRUCKMAN.EXE", "", 0);
    scpy(g[1].name, "Zubeh\xF6r", sizeof(g[1].name));
    g[1].x = 60; g[1].y = 160; g[1].cx = 360; g[1].cy = 160;
    add_item(1, "Uhr", "CLOCK.EXE", "", 0);
    add_item(1, "Rechner", "CALC.EXE", "", 0);
    add_item(1, "Klangrecorder", "KLANGREC.EXE", "", 0);
    add_item(1, "CD-Spieler", "CDSPIEL.EXE", "", 0);
    add_item(1, "Medienwiedergabe", "MEDIA.EXE", "", 0);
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

static void cell_c(short c, short i, RECT *r, short sy)
{
    r->left = (i % c) * CW;
    r->top = (i / c) * CH + 4 - sy;
    r->right = r->left + CW;
    r->bottom = r->top + CH;
}
static void cell(HWND h, short i, RECT *r)
{
    short gi = grp_of(h);
    cell_c(cols_of(h), i, r, gi >= 0 ? g[gi].sy : 0);
}

/* Bildlaufleiste wie Windows 3.1: nur, wenn Symbole unten herausstehen
   (vom Nutzer gemeldet, 17.12.2026: Gruppe "Microsoft Office", untere
   Reihe abgeschnitten). SetScrollRange blendet die Leiste ein und aus;
   mit Leiste wird der Bereich schmaler, daher ein zweiter Durchgang */
static short sb_max(HWND h, short gi)
{
    RECT r;
    short c = cols_of(h), t;
    GuiGetClientRect(h, &r);
    t = (g[gi].n + c - 1) / c * CH + 4;
    return t > r.bottom ? t - r.bottom : 0;
}
static void sb_upd(HWND h, short gi)
{
    static char busy;
    short mx;
    if (busy || !h || gi < 0)
        return;
    busy = 1;
    GuiSetScrollRange(h, SB_VERT, 0, sb_max(h, gi), 0);
    mx = sb_max(h, gi);
    GuiSetScrollRange(h, SB_VERT, 0, mx, 0);
    if (g[gi].sy > mx)
        g[gi].sy = mx;
    if (g[gi].sy < 0)
        g[gi].sy = 0;
    GuiSetScrollPos(h, SB_VERT, g[gi].sy, 1);
    busy = 0;
}
static void set_sy(HWND h, short gi, short y)
{
    short mx = sb_max(h, gi);
    if (y > mx) y = mx;
    if (y < 0) y = 0;
    if (y == g[gi].sy)
        return;
    g[gi].sy = y;
    GuiSetScrollPos(h, SB_VERT, y, 1);
    GuiInvalidateRect(h, 0, 1);
}
/* Gruppe neu zeichnen (Inhalt geaendert): Leiste nachziehen */
static void grp_inval(short gi)
{
    if (!g[gi].h)
        return;
    sb_upd(g[gi].h, gi);
    GuiInvalidateRect(g[gi].h, 0, 1);
}

static void start(struct item *it)
{
    if (ends_with(it->cmd, ".CMD")) {          /* Stapeldatei von CMD   */
        scpy(line, "CMD.EXE /C ", sizeof(line));
        scat(line, it->cmd);
    } else if (ieq(it->cmd, "COMMAND.COM") || ieq(it->cmd, "COMMAND")) {
#ifdef CPU386
        /* COMMAND.COM liegt in \DOS\MDOS (nicht im PATH): voller Pfad auf
           dem Startlaufwerk (Laufwerk aus COMSPEC) - gilt auch fuer schon
           gespeicherte Gruppen */
        static char cs[80];
        scpy(line, "C:\\DOS\\MDOS\\COMMAND.COM", sizeof(line));
#else
        /* 5.x: die DOS-Box ist RBOX (Real Mode, eine Box), COMMAND.COM
           allein startet der Kernel nicht. Wie die Box bei OS/2 1.x:
           laeuft sie schon, nur nach vorn (RB_SHOW), sonst RBOX /W aus
           \DOS des Startlaufwerks (/W: Fehler bleiben bis zu einer Taste
           stehen). Der Zweig ging beim Rueckport von 6.6 (16.12.2026)
           einmal verloren, daher steht er auf main mit. */
        static char cs[80];
        if (!FAPI_FAILED(DosRBox(RB_SHOW, 0, 0)))
            return;
        scpy(line, "C:\\DOS\\RBOX.EXE /W", sizeof(line));
#endif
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
    } else if (o_minrun)                        /* Symbol nach Programmstart */
        GuiShowWindow(hframe, SW_MINIMIZE);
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

/* Titel in Zeilen fuer die Breite wmax nach tmp: an Leerzeichen, sonst
   hinter einem Bindestrich, sonst an der Zeichengrenze - wie Windows 3.1
   die Symboltitel umbricht ("Medien-Wiedergabe", vom Nutzer gemeldet,
   17.12.2026: wurde abgeschnitten) */
static void wrap_title(HDC dc, const char *s, short wmax)
{
    short n = slen(s), a = 0, o = 0, e, best;
    while (a < n && o < (short)sizeof(tmp) - 2) {
        best = -1;
        for (e = a + 1; e <= n; e++)
            if (e == n || s[e] == ' ' || s[e - 1] == '-') {
                if ((short)LOWORD(GuiGetTextExtent(dc, s + a, e - a)) > wmax)
                    break;
                best = e;
            }
        if (best < 0)                           /* kein Umbruch passt */
            for (best = a + 1; best < n &&
                 (short)LOWORD(GuiGetTextExtent(dc, s + a, best + 1 - a)) <= wmax; best++)
                ;
        while (a < best && o < (short)sizeof(tmp) - 2)
            tmp[o++] = s[a++];
        while (a < n && s[a] == ' ')
            a++;
        if (a < n)
            tmp[o++] = '\n';
    }
    tmp[o] = 0;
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
    HGDIOBJ of = hfnt ? GuiSelectObject(dc, hfnt) : 0;
    GuiSetBkMode(dc, TRANSPARENT);
    for (i = 0; p && i < p->n; i++) {
        struct item *it = &p->it[i];
        cell_c(c, i, &r, p->sy);
        if (r.right <= ps.rcPaint.left || r.left >= ps.rcPaint.right ||
            r.bottom <= ps.rcPaint.top || r.top >= ps.rcPaint.bottom)
            continue;                   /* nicht im neuen Bereich        */
        if (!it->hi)
            it->hi = icon_for(it);
        GuiDrawIcon(dc, r.left + (CW - 32) / 2, r.top + 2, it->hi);
        t.left = r.left + 2; t.right = r.right - 2;
        t.top = r.top + 36; t.bottom = r.bottom;
        wrap_title(dc, it->title, t.right - t.left);
        if (i == p->sel && foc == h) {
            RECT m;
            short tw = 0, a = 0, e, w;          /* breiteste Zeile        */
            for (e = 0; ; e++)
                if (!tmp[e] || tmp[e] == '\n') {
                    w = LOWORD(GuiGetTextExtent(dc, tmp + a, e - a));
                    if (w > tw) tw = w;
                    if (!tmp[e]) break;
                    a = e + 1;
                }
            if (tw > t.right - t.left)
                tw = t.right - t.left;
            m.left = r.left + (CW - tw) / 2 - 2;
            m.right = m.left + tw + 4;
            if (m.left < t.left) { m.left = t.left; m.right = t.right; }
            m.top = t.top;
            {                           /* so hoch wie der Text (2 Zeilen) */
                RECT c;
                c.left = t.left; c.right = t.right; c.top = 0; c.bottom = 0;
                m.bottom = t.top + GuiDrawText(dc, tmp, -1, &c,
                                               DT_CENTER | DT_NOPREFIX | 0x0400);
                if (m.bottom < t.top + 16) m.bottom = t.top + 18;
            }
            GuiFillRect(dc, &m, hsel);
            GuiSetTextColor(dc, hl);
        } else
            GuiSetTextColor(dc, RGB(0, 0, 0));
        GuiDrawTextB(dc, tmp, -1, &t, DT_CENTER | DT_NOPREFIX);
    }
    if (of)
        GuiSelectObject(dc, of);
    GuiEndPaint(h, &ps);
}

static short hit(HWND h, short gi, short x, short y)
{
    short c = cols_of(h), i;
    y += g[gi].sy;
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
        if (wp == VK_F7 || wp == VK_F8) {               /* verschieben/kopieren */
            GuiPostMessage(hframe, WM_COMMAND, wp == VK_F7 ? ID_VERSCH : ID_KOPIE, 0);
            return 0;
        }
        if ((wp == VK_F5 || wp == VK_F4) && GuiGetKeyState(VK_SHIFT) < 0) {
            GuiPostMessage(hframe, WM_COMMAND, wp == VK_F5 ? ID_UEBER : ID_NEBEN, 0);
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
            RECT r, cr;
            inv_item(h, g[gi].sel);
            g[gi].sel = s;
            inv_item(h, s);
            cell(h, s, &r);                     /* Auswahl sichtbar halten */
            GuiGetClientRect(h, &cr);
            if (r.top < 4)
                set_sy(h, gi, g[gi].sy + r.top - 4);
            else if (r.bottom > cr.bottom)
                set_sy(h, gi, g[gi].sy + r.bottom - cr.bottom);
        }
        return 0;
    }
    case WM_SYSKEYDOWN:                         /* Alt+Eingabe: Eigenschaften */
        if (wp == VK_RETURN) {
            GuiPostMessage(hframe, WM_COMMAND, ID_EIGEN, 0);
            return 0;
        }
        break;
    case WM_MOVE:
        grp_rect(gi);
        break;
    case WM_SIZE:
        grp_rect(gi);
        sb_upd(h, gi);
        GuiInvalidateRect(h, 0, 1);
        break;
    case WM_VSCROLL: {
        RECT r;
        short y = g[gi].sy;
        GuiGetClientRect(h, &r);
        switch (wp) {
        case SB_LINEUP: y -= CH / 2; break;
        case SB_LINEDOWN: y += CH / 2; break;
        case SB_PAGEUP: y -= r.bottom; break;
        case SB_PAGEDOWN: y += r.bottom; break;
        case SB_THUMBPOSITION:
        case SB_THUMBTRACK: y = (short)LOWORD(lp); break;
        case SB_TOP: y = 0; break;
        case SB_BOTTOM: y = 32000; break;
        }
        set_sy(h, gi, y);
        return 0;
    }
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
    p->sy = 0;
    p->h = GuiMDICreate(hclient, "PGruppe", p->name, p->x, p->y, cx, cy, 0, gi);
    sb_upd(p->h, gi);
    if (p->h && p->st == 1)
        GuiShowWindow(p->h, SW_MINIMIZE);
    else if (p->h && p->st == 2)                /* vergroessert          */
        GuiShowWindow(p->h, SW_SHOWMAXIMIZED);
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
        if (dcomb >= 0) {                       /* Zielgruppe waehlen    */
            short i;
            for (i = 0; i < ng; i++)
                GuiSendMessageStr(GuiGetDlgItem(h, 14), CB_ADDSTRING, 0, g[i].name);
            GuiSendDlgItemMessage(h, 14, CB_SETCURSEL, dcomb, 0);
        }
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK) {
            GuiGetDlgItemText(h, 11, d1, sizeof(d1));
            GuiGetDlgItemText(h, 12, d2, sizeof(d2));
            GuiGetDlgItemText(h, 13, d3, sizeof(d3));
            dsel = GuiIsDlgButtonChecked(h, 22) ? 1 : 0;
            if (dcomb >= 0)
                dcomb = (short)GuiSendDlgItemMessage(h, 14, CB_GETCURSEL, 0, 0);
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

/* Feld "Symbol" des Dialogs: "DATEI" oder "DATEI,Nummer" */
static void icon_split(struct item *it, char *f)
{
    short i;
    it->idx = 0;
    for (i = 0; f[i]; i++)
        if (f[i] == ',') {
            f[i] = 0;
            it->idx = (BYTE)atoi_(f + i + 1);
            break;
        }
    scpy(it->icon, f, sizeof(it->icon));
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
            "(.ICO oder Programm[,Nummer]; leer = aus dem Programm)");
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
    add_item(gi, d1, d2, "", 0);
    icon_split(&g[gi].it[g[gi].n - 1], d3);
    g[gi].sel = g[gi].n - 1;
    save_grp(gi);
    grp_inval(gi);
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
    if (it->idx && d3[0]) {                     /* "PROGMAN.EXE,3"       */
        scat(d3, ",");
        num(d3 + slen(d3), it->idx);
    }
    if (dlg_item("Eigenschaften") != IDOK || !d2[0])
        return;
    scpy(it->title, d1[0] ? d1 : d2, sizeof(it->title));
    scpy(it->cmd, d2, sizeof(it->cmd));
    icon_split(it, d3);
    if (it->hi)
        GuiDestroyIcon(it->hi);
    it->hi = 0;
    save_grp(gi);
    grp_inval(gi);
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
        grp_inval(gi);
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

/* Programm in eine andere Gruppe verschieben (F7) oder kopieren (F8),
   Aufbau wie beim Programm-Manager: Programm, Aus Gruppe, In Gruppe */
static void cmd_movecopy(short copy)
{
    struct dlgb d;
    short gi = active_grp(), s, to;
    if (gi < 0 || (s = g[gi].sel) < 0 || s >= g[gi].n)
        return;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 50, 50, 220, 84,
             copy ? "Programm kopieren" : "Programm verschieben");
    scpy(tmp, copy ? "Programm kopieren: " : "Programm verschieben: ", sizeof(tmp));
    scat(tmp, g[gi].it[s].title);
    DlgItem(&d, 8, 6, 204, 10, 0xFFFF, SS_LEFT, "STATIC", tmp);
    scpy(line, "Aus Gruppe: ", sizeof(line));
    scat(line, g[gi].name);
    DlgItem(&d, 8, 18, 204, 10, 0xFFFF, SS_LEFT, "STATIC", line);
    DlgItem(&d, 8, 34, 56, 10, 0xFFFF, SS_LEFT, "STATIC", "&In Gruppe:");
    DlgItem(&d, 66, 32, 146, 70, 14, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    okcancel(&d, 62, 220);
    d1[0] = d2[0] = d3[0] = 0;
    dcomb = gi;
    if (GuiDialogBox(tpl, d.n, hframe, dproc, 0) != IDOK) {
        dcomb = -1;
        return;
    }
    to = dcomb;
    dcomb = -1;
    if (to < 0 || to >= ng || (to == gi && !copy))
        return;
    if (g[to].n >= NITEM) {
        GuiMessageBox(hframe, "Die Gruppe ist voll.", "Programme", MB_OK);
        return;
    }
    bcpy(&g[to].it[g[to].n], &g[gi].it[s], sizeof(struct item));
    g[to].it[g[to].n].hi = 0;
    g[to].n++;
    save_grp(to);
    grp_inval(to);
    if (!copy) {
        short i;
        if (g[gi].it[s].hi)
            GuiDestroyIcon(g[gi].it[s].hi);
        for (i = s; i < g[gi].n - 1; i++)
            bcpy(&g[gi].it[i], &g[gi].it[i + 1], sizeof(struct item));
        g[gi].n--;
        if (g[gi].sel >= g[gi].n)
            g[gi].sel = g[gi].n - 1;
        save_grp(gi);
        grp_inval(gi);
    }
}

/* Optionen und Lage des Hauptfensters; Anordnung der Gruppen (Order) */
static void save_opts(void)
{
    num(line, o_save);
    GuiWriteProfile(INI, "Settings", "SaveSettings", line);
    num(line, o_auto);
    GuiWriteProfile(INI, "Settings", "AutoArrange", line);
    num(line, o_minrun);
    GuiWriteProfile(INI, "Settings", "MinOnRun", line);
}
static void save_settings(void)
{
    RECT r;
    HWND c;
    short k, n = 0, ord[NGRP];
    save_list();
    if (!GuiIsIconic(hframe)) {
        short z = GuiIsZoomed(hframe);
        if (!z) {
            GuiGetWindowRect(hframe, &r);
            num(line, r.left); scat(line, " ");
            num(line + slen(line), r.top); scat(line, " ");
            num(line + slen(line), r.right); scat(line, " ");
            num(line + slen(line), r.bottom); scat(line, z ? " 3" : " 1");
            GuiWriteProfile(INI, "Settings", "Window", line);
        } else {                                /* Lage behalten, Zustand */
            GuiGetProfile(INI, "Settings", "Window", "0 0 640 480 1", line, sizeof(line));
            k = slen(line);
            if (k) line[k - 1] = '3';
            GuiWriteProfile(INI, "Settings", "Window", line);
        }
    }
    for (c = GuiGetWindow(hclient, GW_CHILD); c && n < NGRP; c = GuiGetWindow(c, GW_HWNDNEXT))
        if ((k = grp_of(c)) >= 0)
            ord[n++] = k;                       /* oben zuerst           */
    line[0] = 0;
    while (n--) {                               /* von unten nach oben   */
        scat(line, " ");
        num(line + slen(line), ord[n] + 1);
    }
    GuiWriteProfile(INI, "Settings", "Order", line);
    save_opts();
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

/* PM_RELOAD: Gruppen neu aus PROGRAMM.INI - der DDE-Server der Oberflaeche
   (gui/ddeprog.c) hat sie geaendert (Setup-Programme legen so ihre
   Programmgruppen an, wie beim Programm-Manager von Windows) */
#define PM_RELOAD 0x0450
static void reload(void)
{
    short i, k;
    for (i = 0; i < ng; i++) {
        for (k = 0; k < g[i].n; k++)
            if (g[i].it[k].hi) {
                GuiDestroyIcon(g[i].it[k].hi);
                g[i].it[k].hi = 0;
            }
        if (g[i].h)
            GuiSendMessage(hclient, WM_MDIDESTROY, g[i].h, 0);
        g[i].h = 0;
    }
    load();
    for (i = 0; i < ng; i++)
        open_grp(i);
}

/* ---- Rahmen ---------------------------------------------------------------- */
static long frameproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short gi;
    switch (m) {
    case PM_RELOAD:
        reload();
        return 0;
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
        case ID_VERSCH: cmd_movecopy(0); return 0;
        case ID_KOPIE: cmd_movecopy(1); return 0;
        case ID_ENDE:                           /* mit Umschalt: nur die */
            if (GuiGetKeyState(VK_SHIFT) < 0) { /* Einstellungen sichern */
                save_settings();
                return 0;
            }
            GuiPostMessage(h, WM_CLOSE, 0, 0);
            return 0;
        case ID_AUTO:
        case ID_MINRUN:
        case ID_SAVE: {
            BYTE *o = wp == ID_AUTO ? &o_auto : wp == ID_MINRUN ? &o_minrun : &o_save;
            *o = (BYTE)!*o;
            GuiCheckMenuItem(hoptmenu, wp, *o ? MF_CHECKED : 0);
            save_opts();
            if (wp == ID_AUTO && o_auto) {      /* gleich anordnen       */
                short i;
                for (i = 0; i < ng; i++)
                    grp_inval(i);
            }
            return 0;
        }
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
        if (o_save)                             /* wie der Programm-Manager: */
            save_settings();                    /* Lage nur auf Wunsch   */
        GuiExitWindows();
        return 0;
    /* Ende von aussen (TASKMGR /Q, Strg+Alt+Entf, SHUTDOWN, Setup-
       Programme mit ExitWindows): WM_CLOSE kommt dann nie - wie der
       Programm-Manager von Windows 3.1 hier sichern (vom Nutzer gemeldet,
       18.12.2026: Groesse der Gruppe "Microsoft Office" ging verloren) */
    case WM_ENDSESSION:
        if (wp && o_save)
            save_settings();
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
    o_save = (BYTE)(GuiGetProfileInt_(INI, "Settings", "SaveSettings", 1) != 0);
    o_auto = (BYTE)(GuiGetProfileInt_(INI, "Settings", "AutoArrange", 1) != 0);
    o_minrun = (BYTE)(GuiGetProfileInt_(INI, "Settings", "MinOnRun", 0) != 0);
    hsel = GuiCreateSolidBrush(GuiGetSysColor(COLOR_HIGHLIGHT));
    {                   /* Beschriftung klein wie Windows 3.1 (die Schrift */
        LOGFONT lf;     /* der Symboltitel, MS Sans Serif 8), umgebrochen  */
        short k;
        for (k = 0; k < (short)sizeof(lf); k++)
            ((char *)&lf)[k] = 0;
        lf.lfHeight = -11;
        lf.lfWeight = 400;
        scpy(lf.lfFaceName, "MS Sans Serif", sizeof(lf.lfFaceName));
        hfnt = GuiCreateFontIndirect(&lf);
    }
    /* Symbole fuer den minimierten Zustand wie beim Programm-Manager von
       Windows 3.1: Gruppen als Fenster mit kleinen Programmsymbolen
       (Symbol 1 aus PROGMAN.EXE), der Rahmen mit Symbol 0 - vorher das leere
       Fenster IDI_APPLICATION (vom Nutzer gemeldet, 17.12.2026) */
    GuiRegisterClass("Programme", frameproc, 0, GuiGetStockObject(LTGRAY_BRUSH),
                     own_icon(0), 0);
    GuiRegisterClass("PGruppe", grpproc, CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW,
                     GuiGetStockObject(WHITE_BRUSH), own_icon(1), 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    /* Menues wie der Programm-Manager von Windows 3.1 */
    GuiAppendMenu(m1, MF_STRING, ID_NEU, "&Neu...");
    GuiAppendMenu(m1, MF_STRING, ID_OEFFNEN, "\xD6&ffnen\tEingabetaste");
    GuiAppendMenu(m1, MF_STRING, ID_VERSCH, "&Verschieben...\tF7");
    GuiAppendMenu(m1, MF_STRING, ID_KOPIE, "&Kopieren...\tF8");
    GuiAppendMenu(m1, MF_STRING, ID_LOESCHEN, "&L\xF6schen\tEntf");
    GuiAppendMenu(m1, MF_STRING, ID_EIGEN, "&Eigenschaften...\tAlt+Eingabetaste");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_AUSF, "&Ausf\xFChren...");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "Oberfl\xE4" "che &beenden...");
    hoptmenu = GuiCreatePopupMenu();
    GuiAppendMenu(hoptmenu, MF_STRING | (o_auto ? MF_CHECKED : 0), ID_AUTO, "&Automatisch anordnen");
    GuiAppendMenu(hoptmenu, MF_STRING | (o_minrun ? MF_CHECKED : 0), ID_MINRUN, "&Symbol nach Programmstart");
    GuiAppendMenu(hoptmenu, MF_STRING | (o_save ? MF_CHECKED : 0), ID_SAVE,
                  "&Einstellungen beim Beenden speichern");
    hwinmenu = GuiCreatePopupMenu();
    GuiAppendMenu(hwinmenu, MF_STRING, ID_UEBER, "\xDC" "ber&lappend\tUmschalt+F5");
    GuiAppendMenu(hwinmenu, MF_STRING, ID_NEBEN, "&Nebeneinander\tUmschalt+F4");
    GuiAppendMenu(hwinmenu, MF_STRING, ID_ANORD, "&Symbole anordnen");
    m3 = GuiCreatePopupMenu();                  /* keine Hilfedateien:  */
    GuiAppendMenu(m3, MF_STRING | MF_GRAYED, ID_HINHALT, "&Inhalt");    /* grau */
    GuiAppendMenu(m3, MF_STRING | MF_GRAYED, ID_HSUCHEN, "&Suchen...");
    GuiAppendMenu(m3, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m3, MF_STRING | MF_GRAYED, ID_HBENUTZ, "&Hilfe benutzen");
    GuiAppendMenu(m3, MF_STRING | MF_GRAYED, ID_HLERN, "&Lernprogramm");
    GuiAppendMenu(m3, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m3, MF_STRING, ID_INFO, "Inf&o...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Datei");
    GuiAppendMenu(mb, MF_POPUP, hoptmenu, "&Optionen");
    GuiAppendMenu(mb, MF_POPUP, hwinmenu, "&Fenster");
    GuiAppendMenu(mb, MF_POPUP, m3, "&Hilfe");
    {                                           /* Lage wie gespeichert  */
        short v[5], k;
        const char *p = line;
        GuiGetProfile(INI, "Settings", "Window", "", line, sizeof(line));
        for (k = 0; k < 5; k++) {
            while (*p == ' ') p++;
            v[k] = atoi_(p);
            while (*p && *p != ' ') p++;
        }
        if (!line[0] || v[2] - v[0] < 100 || v[3] - v[1] < 60) {
            v[0] = 0; v[1] = 0;
            v[2] = GuiGetSystemMetrics(SM_CXSCREEN);
            v[3] = GuiGetSystemMetrics(SM_CYSCREEN);
            v[4] = 1;
        }
        hframe = GuiCreateWindow(0, "Programme", "Programme",
                                 WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                 v[0], v[1], v[2] - v[0], v[3] - v[1], 0, mb, 0);
        GuiGetProfile(INI, "Settings", "Order", "", line, sizeof(line));
        {                                       /* von unten nach oben   */
            BYTE done[NGRP];
            for (k = 0; k < NGRP; k++) done[k] = 0;
            for (p = line; *p; ) {
                while (*p == ' ') p++;
                k = atoi_(p) - 1;
                while (*p && *p != ' ') p++;
                if (k >= 0 && k < ng && !done[k]) {
                    done[k] = 1;
                    open_grp(k);
                }
            }
            for (i = 0; i < ng; i++)
                if (!done[i])
                    open_grp(i);
        }
        GuiShowWindow(hframe, v[4] == 3 ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    }
    GuiUpdateWindow(hframe);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
