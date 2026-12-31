/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PROGMAN - Shell der Oberflaeche ("Programme", docs/GUI-NATIV.md)
 *
 * Eigener Entwurf: Gruppen als MDI-Fenster mit Symbolen, Starten per
 * Doppelklick oder Eingabe, Gruppen und Programme anlegen, aendern,
 * loeschen, Ausfuehren, Fenster anordnen, Oberflaeche beenden. Ablage in
 * ATPROG.INI im Verzeichnis der Oberflaeche (Windows-Verzeichnis, Vorgabe X:\DOS):
 *   [Gruppen]   1=Name|x|y|cx|cy|zustand (0 normal, 1 Symbol, 2 gross) ...
 *   [Gruppe n]  1=Titel|Befehl|Symboldatei|Nummer[|Arbeitsverzeichnis|
 *               Tastenkombination|Als Symbol] ...
 * Laeuft als FX-Prozess neben GUI.EXE; Texte sind ANSI.
 * Dateinamen wie Windows 3.1 (PROGMAN, WINFILE, NOTEPAD, CLOCK, CALC,
 * 03.12.2026); Eintraege mit den alten Namen (PROGRAMM.EXE ...) nimmt
 * load() mit den neuen. Die INI hiess bis 24.12.2026 PROGRAMM.INI, GUI.EXE
 * benennt sie um (gui/ini.c; PROGMAN.INI waere die von Windows, falls
 * WINDIR dorthin zeigt).
 *
 * Seit 21.12.2026 wie der Programm-Manager von Windows 3.1 auch:
 *  - Gruppendateien (.GRP, "PMCC") von Windows 3.x uebernehmen, einzeln
 *    oder alle aus einer PROGMAN.INI ([Groups]); beim ersten Start von
 *    selbst aus PROGMAN.INI im Windows-Verzeichnis
 *  - [Restrictions] (NoRun, NoClose, NoSaveSettings, NoFileMenu,
 *    EditLevel 0-4) aus ATPROG.INI oder PROGMAN.INI
 *  - Eigenschaften mit Arbeitsverzeichnis, Tastenkombination, "Als Symbol",
 *    Durchsuchen und Anderes Symbol
 *  - Autostart-Gruppe ([Settings] Startup=, Vorgabe "Autostart"; mit
 *    gedrueckter Umschalttaste uebersprungen)
 * Aufbau der .GRP-Dateien und Verhalten nachgelesen in grpfile.c des
 * Programm-Managers von Wine/osFree Janus (LGPL-2.1-or-later, U. Schmid,
 * P. Schlaile; github.com/osfree-project/WIN16 applications/progman) -
 * eigener Code, nichts uebernommen.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "../include/guiproto.h"

#define NGRP    20                      /* auch in gui/ddeprog.c         */
#define NITEM   50                      /* wie Windows 3.1               */
#define NPOOL   192                     /* Eintraege aller Gruppen       */
#define CW      100                     /* Zelle eines Symbols            */
#define CH      76                      /* Platz fuer drei Titelzeilen   */

#define ID_NEU      100
#define ID_OEFFNEN  101
#define ID_EIGEN    102
#define ID_LOESCHEN 103
#define ID_AUSF     104
#define ID_ENDE     105
#define ID_VERSCH   106
#define ID_KOPIE    107
#define ID_IMPORT   108
#define ID_STDGRP   109
#define ID_AUTO     130                 /* Optionen                       */
#define ID_MINRUN   131
#define ID_SAVE     132
#define ID_UEBER    110
#define ID_NEBEN    111
#define ID_ANORD    112
#define ID_INFO     120
#define ID_HSUCHEN  122                 /* Hilfe                          */
#define ID_HBENUTZ  123
#define ID_HLERN    124
#define ID_CLIENT   1
#define ID_FIRST    500                 /* Fenster-Menue: Gruppen         */

struct item {
    char  title[40];                    /* wie Windows 3.1 */
    char  cmd[72];
    char  icon[40];
    char  dir[48];                      /* Arbeitsverzeichnis             */
    WORD  hot;                          /* Tastenkombination wie .GRP:    */
    BYTE  idx;                          /* unten VK, 100h Umschalt, 200h  */
    BYTE  minr;                         /* Strg, 400h Alt; Als Symbol     */
    HICON hi;
};
struct grp {
    char  name[40];
    HWND  h;
    short n, sel;
    short x, y, cx, cy, st;
    short sy;                           /* Bildlauf: Pixel nach unten     */
    short px, py;                       /* Platz als Symbol (NOPOS: keiner) */
    BYTE  ic;                           /* ist Symbol, px/py gelten      */
    BYTE  ix[NITEM];                    /* Eintraege: Plaetze in pool    */
};
#define NOPOS ((short)0x8000)
static struct grp g[NGRP];
static struct item pool[NPOOL];
#define IT(gi, k) pool[g[gi].ix[k]]
static short ng;
static HWND hframe, hclient;
static HBRUSH hsel;
static HFONT hfnt;                      /* kleine Schrift der Beschriftung */
static HGDIOBJ hsysf;                   /* zum Abwaehlen von hfnt         */
static BYTE chw[256];                   /* Zeichenbreiten von hfnt        */
static short chh = 13;                  /* Zeilenhoehe von hfnt           */
static HMENU hwinmenu;
static char windir[80];
static const char INI[] = "ATPROG.INI";
static char line[240], tmp[200];
static BYTE tpl[1100];
/* Optionen wie der Programm-Manager von Windows 3.1, [Settings] der INI:
   SaveSettings, AutoArrange, MinOnRun, Window (links oben rechts unten
   Zustand), Order (Gruppen von unten nach oben) */
static BYTE o_save = 1, o_auto = 1, o_minrun;
static HMENU hoptmenu;
static short dcomb = -1;                /* Dialog mit Gruppenliste        */
/* [Restrictions] wie Windows 3.1; EditLevel: 1 keine Gruppen anlegen,
   loeschen, umbenennen; 2 auch keine Programme; 3 Befehlszeile fest;
   4 keine Eigenschaft aenderbar */
static BYTE r_norun, r_noclose, r_nosave, r_nofile, r_edit;
static HMENU hfilemenu;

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
/* Feld anhaengen: ein '|' darin ("CMD /C DIR | MORE") steht in der INI als
   01h, sonst gerieten nach dem Neustart alle Felder dahinter durcheinander
   (31.12.2026) */
static void put_fld(char *d, const char *s)
{
    for (d += slen(d); *s; s++)
        *d++ = *s == '|' ? 1 : *s;
    *d = 0;
}
/* naechstes Feld bis '|' -> d, Zeiger dahinter */
static const char *field(const char *s, char *d, short n)
{
    while (*s && *s != '|') {
        if (n > 1) { *d++ = *s == 1 ? '|' : *s; n--; }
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
    "CPSCHR", "CONTROL.EXE", "8", "CPDRUCK", "CONTROL.EXE", "9",
    /* Namen der ersten Fassungen (bis 03.12.2026) */
    "DATEIEN", "WINFILE.EXE", "0", "NOTIZEN", "NOTEPAD.EXE", "0",
    "RECHNER", "CALC.EXE", "0", "UHR", "CLOCK.EXE", "0",
    "PROGRAMM", "PROGMAN.EXE", "0",
    /* bis 24.12.2026 */
    "KLANGREC", "SOUNDREC.EXE", "0", "CDSPIEL", "CDPLAYER.EXE", "0", 0 };

/* Symbol idx aus Datei f (ohne Pfad: im Windows-Verzeichnis, sonst suchen
   wie beim Laden - bei alten Installationen ist es \DOS\GUI, die Programme
   liegen aber in \DOS) */
static HICON icon_file(const char *f, short idx)
{
    HICON h;
    if (f[1] == ':' || f[0] == '\\')
        scpy(tmp, f, sizeof(tmp));
    else {
        scpy(tmp, windir, sizeof(tmp));
        scat(tmp, "\\");
        scat(tmp, f);
        h = GuiExtractIcon(tmp, idx);
        return h > 1 ? h : GuiExtractIcon(f, idx);
    }
    return GuiExtractIcon(tmp, idx);
}

/* "NAME.ICO" ohne die Datei: Symbol aus dem Programm (Tabelle oben, sonst
   NAME.EXE); mit Pfad nur in \DOS und \DOS\GUI, wo unsere .ICO lagen -
   SETUP loescht sie beim Aktualisieren */
static HICON icon_old(const char *f)
{
    char n[13];
    short i, k;
    const char *s = f[0] && f[1] == ':' ? f + 2 : f;
    for (i = k = 0; s[i]; i++)
        if (s[i] == '\\')
            k = i + 1;
    if (k == 5 || k == 9) {
        scpy(n, s, k + 1);
        if (!ieq(n, k == 5 ? "\\DOS\\" : "\\DOS\\GUI\\"))
            return 0;
    } else if (k || s != f)
        return 0;
    f = s + k;
    i -= k;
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
    if (h <= 1)                         /* aus dem Programm, bei einem    */
        h = GuiCmdIcon(it->cmd);        /* Dokument dem zugeordneten      */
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
        struct item *it = &IT(gi, i);
        num(key, i + 1);
        line[0] = 0;
        put_fld(line, it->title);
        scat(line, "|"); put_fld(line, it->cmd);
        scat(line, "|"); put_fld(line, it->icon);
        scat(line, "|"); num(line + slen(line), it->idx);
        if (it->dir[0] || it->hot || it->minr) {
            scat(line, "|"); put_fld(line, it->dir);
            scat(line, "|"); num(line + slen(line), (short)it->hot);
            scat(line, "|"); num(line + slen(line), it->minr);
        }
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
/* Platz des Gruppensymbols merken bzw. wieder einnehmen: ptMin von Windows
   3.1. Die Oberflaeche gibt einem neuen Symbol den ersten freien Platz; bis
   31.12.2026 blieb es dabei, eine eigene Anordnung war nach dem Neustart
   der Oberflaeche und nach Oeffnen und Verkleinern verloren */
static void ico_pos(short gi, short *x, short *y)
{
    RECT r;
    POINT pt;
    GuiGetWindowRect(g[gi].h, &r);
    pt.x = r.left; pt.y = r.top;
    GuiScreenToClient(hclient, &pt);
    *x = pt.x; *y = pt.y;
}
static void ico_note(short gi)
{
    struct grp *p = &g[gi];
    if (p->h && p->ic && GuiIsIconic(p->h))
        ico_pos(gi, &p->px, &p->py);
}
static void ico_place(short gi)         /* gerade Symbol geworden        */
{
    struct grp *p = &g[gi];
    RECT r;
    short i, x, y;
    p->ic = 1;
    if (p->px != NOPOS) {
        GuiGetWindowRect(p->h, &r);
        r.right -= r.left; r.bottom -= r.top;
        for (i = 0; i < ng; i++) {      /* liegt dort schon eins?        */
            if (i == gi || !g[i].h || !g[i].ic || !GuiIsIconic(g[i].h))
                continue;
            ico_pos(i, &x, &y);
            x -= p->px; y -= p->py;
            if (x < 0) x = -x;
            if (y < 0) y = -y;
            if (x < r.right / 2 && y < r.bottom / 2)
                break;
        }
        if (i == ng)
            GuiMoveWindow(p->h, p->px, p->py, r.right, r.bottom, 1);
    }
    ico_note(gi);
}
/* nach dem Start: liegt ein Symbol ausserhalb (kleinere Aufloesung, INI
   von Hand), alle anordnen - die Reihenfolge bleibt */
static void ico_check(void)
{
    RECT r;
    short i, x, y;
    GuiGetClientRect(hclient, &r);
    for (i = 0; i < ng; i++) {
        if (!g[i].h || !GuiIsIconic(g[i].h))
            continue;
        ico_pos(i, &x, &y);
        if (x < -32 || y < -16 || x > r.right - 32 || y > r.bottom - 32) {
            GuiSendMessage(hclient, WM_MDIICONARRANGE, 0, 0);
            return;
        }
    }
}
static void put_geo(const char *name, struct grp *p, short st)  /* -> line */
{
    line[0] = 0;
    put_fld(line, name);
    scat(line, "|"); num(line + slen(line), p->x);
    scat(line, "|"); num(line + slen(line), p->y);
    scat(line, "|"); num(line + slen(line), p->cx);
    scat(line, "|"); num(line + slen(line), p->cy);
    scat(line, "|"); num(line + slen(line), st);
    if (p->px != NOPOS) {
        scat(line, "|"); num(line + slen(line), p->px);
        scat(line, "|"); num(line + slen(line), p->py);
    }
}
static void save_list(void)
{
    char key[6];
    short i;
    GuiWriteProfile(INI, "Gruppen", 0, 0);
    for (i = 0; i < ng; i++) {
        struct grp *p = &g[i];
        grp_rect(i);
        ico_note(i);
        if (p->h)                       /* noch nicht offen: wie geladen */
            p->st = GuiIsIconic(p->h) ? 1 : GuiIsZoomed(p->h) ? 2 : 0;
        num(key, i + 1);
        put_geo(p->name, p, p->st);
        GuiWriteProfile(INI, "Gruppen", key, line);
    }
}

/* freier Platz fuer den naechsten Eintrag der Gruppe, 0 = voll; er gehoert
   ihr erst, wenn der Rufer n erhoeht */
static struct item *it_slot(short gi)
{
    static BYTE used[NPOOL];
    short i, k;
    if (g[gi].n >= NITEM)
        return 0;
    for (i = 0; i < NPOOL; i++)
        used[i] = 0;
    for (i = 0; i < ng; i++)
        for (k = 0; k < g[i].n; k++)
            used[g[i].ix[k]] = 1;
    for (i = 0; i < NPOOL; i++)
        if (!used[i]) {
            g[gi].ix[g[gi].n] = (BYTE)i;
            return &pool[i];
        }
    return 0;
}

static void add_item(short gi, const char *t, const char *c, const char *ic, short idx)
{
    struct item *it = it_slot(gi);
    if (!it)
        return;
    g[gi].n++;
    scpy(it->title, t, sizeof(it->title));
    scpy(it->cmd, c, sizeof(it->cmd));
    scpy(it->icon, ic, sizeof(it->icon));
    it->idx = (BYTE)idx;
    it->dir[0] = 0;
    it->hot = 0;
    it->minr = 0;
    it->hi = 0;
}

/* Standardgruppen: def_grp/def_item legen nur an, was fehlt - beim ersten
   Start alles, bei Datei/"Standardgruppen wiederherstellen" (24.12.2026)
   den Rest; eigene Gruppen und Eintraege bleiben, wie sie sind */
static short imp_g, imp_i, imp_full;    /* neu: Gruppen, Programme; kein Platz */
static short find_grp(const char *name);
static short same_cmd(const char *a, const char *b);
static short def_grp(const char *name, short x, short y, short cx, short cy, short st)
{
    short gi = find_grp(name);
    if (gi >= 0)
        return gi;
    if (ng >= NGRP) {
        imp_full = 1;
        return -1;
    }
    gi = ng++;
    scpy(g[gi].name, name, sizeof(g[gi].name));
    g[gi].x = x; g[gi].y = y; g[gi].cx = cx; g[gi].cy = cy;
    g[gi].st = st;
    g[gi].px = NOPOS;
    g[gi].n = 0;
    g[gi].h = 0;
    imp_g++;
    return gi;
}
static void def_item(short gi, const char *t, const char *c, const char *ic, short idx)
{
    short k;
    if (gi < 0)
        return;
    for (k = 0; k < g[gi].n; k++)
        if (same_cmd(IT(gi, k).cmd, c))
            return;
    if (!it_slot(gi)) {
        imp_full = 1;
        return;
    }
    add_item(gi, t, c, ic, idx);
    imp_i++;
}

static void defaults(void)
{
    short gi;
    imp_g = imp_i = imp_full = 0;
    gi = def_grp("Hauptgruppe", 10, 10, 430, 220, 0);
    /* Symbole aus dem Programm (leer), CMD und DOS-Box aus PROGMAN.EXE */
    def_item(gi, "Dateien", "WINFILE.EXE", "", 0);
    def_item(gi, "Notizen", "NOTEPAD.EXE", "", 0);
    def_item(gi, "Befehlszeile", "CMD.EXE", "PROGMAN.EXE", 3);
    def_item(gi, "DOS-Box", "COMMAND.COM", "PROGMAN.EXE", 4);
    def_item(gi, "Systemsteuerung", "CONTROL.EXE", "", 0);
    def_item(gi, "Druck-Manager", "PRINTMAN.EXE", "", 0);
    def_item(gi, "Ablage\0\0\0", "CLIPBRD.EXE", "", 0);
    gi = def_grp("Zubeh\xF6r\0\0\0\0", 8, 176, 620, 190, 0);
    def_item(gi, "Uhr\0\0", "CLOCK.EXE", "", 0);
    def_item(gi, "Rechner\0\0\0", "CALC.EXE", "", 0);
    def_item(gi, "Klangrecorder\0", "SOUNDREC.EXE", "", 0);
    def_item(gi, "CD-Spieler", "CDPLAYER.EXE", "", 0);
    def_item(gi, "Medienplayer", "PLAYER.EXE", "", 0);
    def_item(gi, "Kartei\0\0", "CARDFILE.EXE", "", 0);      /* osFree */
    def_item(gi, "Schreibprogramm", "WRITE.EXE", "", 0);
    def_item(gi, "Paintbrush", "PBRUSH.EXE", "", 0);
    def_item(gi, "Zeichentabelle", "CHARMAP.EXE", "", 0);
    def_item(gi, "Terminal", "TERMINAL.EXE", "", 0);
    def_item(gi, "Kalender", "CALENDAR.EXE", "", 0);
    def_item(gi, "Nachrichten", "POPUP.EXE", "", 0);
    def_item(gi, "Makrorecorder", "RECORDER.EXE", "", 0);
    def_item(gi, "Objekt-Manager\0", "PACKAGER.EXE", "", 0);
    /* wie Windows NT 3.51 (Wunsch des Nutzers, 25.12.2026; bis dahin lagen
       Systeminfo und Festplatten-Manager in der Hauptgruppe) */
    gi = def_grp("Verwaltung\0\0\0\0\0\0\0\0\0\0", 40, 140, 530, 205, 1);
    def_item(gi, "Festplatten-Manager", "DISKMAN.EXE", "", 0);
    def_item(gi, "Ger\xE4te-Manager", "DEVMGR.EXE", "", 0);
    def_item(gi, "CONFIG.SYS", "CFGEDIT.EXE", "", 0);
    def_item(gi, "PIF-Editor", "PIFEDIT.EXE", "", 0);
    def_item(gi, "Task-Manager", "TASKMGR.EXE", "", 0);
    def_item(gi, "Diagnose\0\0\0", "SYSINFO.EXE", "", 0);
    def_item(gi, "Registrierungs-Editor", "REGEDIT.EXE", "", 0);
    /* Autostart leer wie Windows 3.1 */
    def_grp("Autostart", 110, 250, 300, 110, 1);
    gi = def_grp("Spiele", 160, 200, 260, 110, 1);
    def_item(gi, "Solit\xE4r\0\0", "SOL.EXE", "", 0);
    def_item(gi, "Reversi", "REVERSI.EXE", "", 0);
    def_item(gi, "Minesweeper", "WINMINE.EXE", "", 0);
    for (gi = 0; gi < ng; gi++)
        save_grp(gi);
}

/* alte Dateinamen der eigenen Programme (bis 03.12.2026, die letzten vier
   und die Klaenge bis 24.12.2026), je alt, neu */
static const char *const ren_prg[] = {
    "PROGRAMM", "PROGMAN", "DATEIEN", "WINFILE", "NOTIZEN", "NOTEPAD",
    "UHR", "CLOCK", "RECHNER", "CALC", "DRUCKMAN", "PRINTMAN",
    "KLANGREC", "SOUNDREC", "CDSPIEL", "CDPLAYER", "SCHONER", "ATSAVER",
    "MEDIA", "PLAYER", 0 };             /* 31.12.2026: ersetzt, nicht umbenannt */
static const char *const ren_wav[] = {
    "GLOCKE", "bell", "HINWEIS", "notice", "STOPP", "stop",
    "FRAGE", "question", "STERN", "star", "ATENDE", "atend", 0 };

/* s beginnt mit einem alten Namen, ohne Pfad oder im Windows-Verzeichnis
   -> ersetzt, 1. Mit ren_chk nur, wenn die alte Datei fehlt: liegt sie
   noch da, ist sie vom Nutzer (SETUP loescht nur unsere) */
static BYTE ren_chk;
static short f_exists(const char *p);
static short renamed(const char *const *tab, char *s, short n)
{
    short k, l;
    char c;
    l = slen(windir);
    for (k = 0; k < l && upc(s[k]) == upc(windir[k]); k++)
        ;
    if (l && k == l && s[l] == '\\') {
        s += l + 1;
        n -= l + 1;
    }
    for (; *tab; tab += 2) {
        const char *o = tab[0];
        l = slen(o);
        for (k = 0; k < l && upc(s[k]) == o[k]; k++)
            ;
        if (k == l && s[l] == '.') {
            if (ren_chk) {
                for (k = l; s[k] && s[k] != ',' && s[k] != ' '; k++)
                    ;
                c = s[k];
                s[k] = 0;
                scpy(tmp, windir, sizeof(tmp));
                scat(tmp, "\\");
                scat(tmp, s);
                s[k] = c;
                if (f_exists(tmp))
                    return 0;
            }
            scpy(tmp, s + l, sizeof(tmp));
            scpy(s, tab[1], n);
            scpy(s + slen(s), tmp, n - slen(s));
            return 1;
        }
    }
    return 0;
}

/* Einmal nach der Umbenennung (Merker Settings/Names): Eintraege in WIN.INI
   und SYSTEM.INI, die noch die alten Namen nennen - SETUP raeumt die alten
   Dateien beim Aktualisieren weg */
static void ren_sec(const char *sec, const char *const *tab)
{
    static char keys[512];
    short o;
    GuiGetProfile("WIN.INI", sec, 0, "", keys, sizeof(keys) - 1);
    for (o = 0; keys[o]; o += slen(keys + o) + 1) {
        GuiGetProfile("WIN.INI", sec, keys + o, "", line, sizeof(line));
        if (renamed(tab, line, sizeof(line)))
            GuiWriteProfile("WIN.INI", sec, keys + o, line);
    }
}
static void ren_ini(void)
{
    if (GuiGetProfileInt_(INI, "Settings", "Names", 0) >= 2)
        return;
    ren_chk = 1;
    ren_sec("sounds", ren_wav);
    ren_sec("Extensions", ren_prg);
    GuiGetProfile("SYSTEM.INI", "boot", "SCRNSAVE.EXE", "", line, sizeof(line));
    if (renamed(ren_prg, line, sizeof(line)))
        GuiWriteProfile("SYSTEM.INI", "boot", "SCRNSAVE.EXE", line);
    ren_chk = 0;
    GuiWriteProfile(INI, "Settings", "Names", "2");
}

/* der Medienplayer, gleich in welchem Verzeichnis */
static short is_player(const char *s)
{
    short n = slen(s);
    return n >= 10 && ieq(s + n - 10, "PLAYER.EXE") &&
           (n == 10 || s[n - 11] == '\\' || s[n - 11] == ':');
}
static void load(void)
{
    char key[6], sec[20], f[16];
    const char *s;
    BYTE med;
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
        s = field(s, f, sizeof(f)); g[i].st = atoi_(f);
        s = field(s, f, sizeof(f)); g[i].px = f[0] ? atoi_(f) : NOPOS;
        field(s, f, sizeof(f)); g[i].py = atoi_(f);
        secname(sec, i);
        g[i].n = 0;
        ng++;
        med = 0;
        for (k = 0; k < NITEM; k++) {
            struct item *it = it_slot(i);
            if (!it)
                break;
            num(key, k + 1);
            if (!GuiGetProfile(INI, sec, key, "", line, sizeof(line)))
                break;
            s = field(line, it->title, sizeof(it->title));
            s = field(s, it->cmd, sizeof(it->cmd));
            s = field(s, it->icon, sizeof(it->icon));
            if (renamed(ren_prg, it->cmd, sizeof(it->cmd)) && is_player(it->cmd)) {
                med = 1;                /* der Player hat die Medienwiedergabe
                                           ersetzt und steht nur einmal da   */
                if (ieq(it->title, "Medienwiedergabe"))
                    scpy(it->title, "Medienplayer", sizeof(it->title));
            } else if (med && is_player(it->cmd))
                continue;
            renamed(ren_prg, it->icon, sizeof(it->icon));
            s = field(s, f, sizeof(f));
            it->idx = (BYTE)atoi_(f);
            s = field(s, it->dir, sizeof(it->dir));
            s = field(s, f, sizeof(f));
            it->hot = (WORD)atoi_(f);
            field(s, f, sizeof(f));
            it->minr = (BYTE)(atoi_(f) != 0);
            it->hi = 0;
            g[i].n++;
        }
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

/* Auswahl in den sichtbaren Teil der Gruppe rollen (auch neue Symbole) */
static void show_sel(short gi)
{
    HWND h = g[gi].h;
    RECT r, cr;
    if (!h || g[gi].sel < 0 || GuiIsIconic(h))
        return;
    cell(h, g[gi].sel, &r);
    GuiGetClientRect(h, &cr);
    if (r.top < 4)
        set_sy(h, gi, g[gi].sy + r.top - 4);
    else if (r.bottom > cr.bottom)
        set_sy(h, gi, g[gi].sy + r.bottom - cr.bottom);
}
/* Gruppe neu zeichnen (Inhalt geaendert): Leiste nachziehen */
static void grp_inval(short gi)
{
    if (g[gi].sel < 0 && g[gi].n)       /* war leer: Eingabetaste und     */
        g[gi].sel = 0;                  /* Eigenschaften gehen gleich     */
    if (!g[gi].h)
        return;
    sb_upd(g[gi].h, gi);
    GuiInvalidateRect(g[gi].h, 0, 1);
}

/* Arbeitsverzeichnis: das eingetragene, sonst wie der Programm-Manager von
   Windows das des Programms, wenn die Befehlszeile einen Pfad nennt - das
   Hauptsetup von Visual Basic 4.0 (Ausfuehren: D:\SETUP.EXE) ruft
   SETUP\SETUP16.EXE relativ dazu auf (27.12.2026).
   Eine Eingabeaufforderung beginnt im Stamm des Startlaufwerks: ohne
   Verzeichnis bliebe das des zuletzt gestarteten Programms stehen, nach
   Office also C:\WIN16APP\MSOFFICE (vom Nutzer gemeldet, 28.12.2026) */
static short is_shell(const char *cmd)
{
    char n[14];
    short i, k = 0;
    char e = ' ';
    if (*cmd == '"')                    /* "C:\X Y\PROG.EXE"             */
        e = *cmd++;
    for (i = 0; cmd[i] && cmd[i] != e; i++) {
        if (cmd[i] == '\\' || cmd[i] == ':')
            k = 0;
        else if (k < sizeof(n) - 1)
            n[k++] = cmd[i];
    }
    n[k] = 0;
    return ieq(n, "CMD.EXE") || ieq(n, "CMD") || ieq(n, "COMMAND.COM") ||
           ieq(n, "COMMAND") || ieq(n, "COMMAND4.COM");
}
static const char *start_dir(struct item *it)
{
    static char d[80];
    short k, e = -1;
    const char *c = it->cmd;
    char q = ' ';
    if (*c == '"')
        q = *c++;
    if (it->dir[0])
        return it->dir;
    if (is_shell(it->cmd)) {
        if (FAPI_FAILED(DosGetEnv("COMSPEC", d, sizeof(d))) || !d[0] || d[1] != ':')
            d[0] = 'C';
        scpy(d + 1, ":\\", sizeof(d) - 1);
        return d;
    }
    for (k = 0; c[k] && c[k] != q && k < sizeof(d) - 1; k++) {
        d[k] = c[k];
        if (d[k] == '\\')
            e = k;
    }
    if (e < 0)
        return "";
    if (!e || d[e - 1] == ':')                  /* Stamm: "\", "D:\"    */
        e++;
    d[e] = 0;
    return d;
}
static short vname(char *o, const char *c);
static void start(struct item *it)
{
    WORD r;
    vname(tmp, it->cmd);
    if (ends_with(tmp, ".CMD")) {              /* Stapeldatei von CMD   */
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
    r = GuiExecDir(line, it->minr ? SW_SHOWMINIMIZED : SW_SHOWNORMAL, start_dir(it));
    if (r == 31)                                /* Dokument, kein Programm */
        GuiMessageBox(hframe, "Diesem Dateityp ist keine Anwendung zugeordnet.\n"
                      "In \"Dateien\" legt Datei/Zuordnen eine fest.", it->cmd,
                      MB_OK | MB_ICONEXCLAMATION);
    else if (r < 32) {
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

/* Breite eines Titelstuecks aus der Tabelle: GuiGetTextExtent wartet auf
   die Oberflaeche und leert dabei jedesmal das Buendel - auf dem 486DX-33
   sah man die Gruppe dadurch Symbol fuer Symbol entstehen (vom Nutzer
   gemeldet, 25.12.2026) */
static short text_w(const char *s, short n)
{
    short w = 0;
    while (n-- > 0)
        w += chw[(BYTE)*s++];
    return w;
}
static void load_widths(void)
{
    TEXTMETRIC tm;
    short *w = (short *)tpl, i;
    HDC dc = GuiGetDC(0);
    HGDIOBJ of = hfnt ? GuiSelectObject(dc, hfnt) : 0;
    GuiGetTextMetrics(dc, &tm);
    GuiGetCharWidth(dc, 0, 255, w);
    if (of)
        GuiSelectObject(dc, of);
    GuiReleaseDC(0, dc);
    for (i = 0; i < 256; i++)
        chw[i] = (BYTE)w[i];
    chh = tm.tmHeight;
}

/* Titel in Zeilen fuer die Breite wmax nach tmp: an Leerzeichen, sonst
   hinter einem Bindestrich, sonst an der Zeichengrenze - wie Windows 3.1
   die Symboltitel umbricht ("Medien-Wiedergabe", vom Nutzer gemeldet,
   17.12.2026: wurde abgeschnitten) */
static void wrap_title(const char *s, short wmax)
{
    short n = slen(s), a = 0, o = 0, e, best;
    while (a < n && o < (short)sizeof(tmp) - 2) {
        best = -1;
        for (e = a + 1; e <= n; e++)
            if (e == n || s[e] == ' ' || s[e - 1] == '-') {
                if (text_w(s + a, e - a) > wmax)
                    break;
                best = e;
            }
        if (best < 0)                           /* kein Umbruch passt */
            for (best = a + 1; best < n &&
                 text_w(s + a, best + 1 - a) <= wmax; best++)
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

/* Alles, was auf eine Antwort der Oberflaeche wartet (Fokus, Farbe, Symbole
   von der Platte), steht vor GuiBeginPaint - danach nur noch Aufrufe im
   Buendel: der Hintergrund und die Symbole erscheinen zusammen */
static void grp_paint(HWND h, short gi)
{
    PAINTSTRUCT ps;
    HDC dc;
    struct grp *p = &g[gi];
    short i, c;
    HWND foc = GuiGetFocus();
    DWORD hl = GuiGetSysColor(COLOR_HIGHLIGHTTEXT);
    RECT r, t;
    GuiGetClientRect(h, &r);
    c = r.right / CW;
    if (c < 1)
        c = 1;
    for (i = 0; i < p->n; i++) {
        cell_c(c, i, &t, p->sy);
        if (!IT(gi, i).hi && t.bottom > 0 && t.top < r.bottom)
            IT(gi, i).hi = icon_for(&IT(gi, i));
    }
    dc = GuiBeginPaint(h, &ps);
    if (hfnt)
        GuiSelectObjectB(dc, hfnt);
    GuiSetBkMode(dc, TRANSPARENT);
    for (i = 0; i < p->n; i++) {
        struct item *it = &IT(gi, i);
        cell_c(c, i, &r, p->sy);
        if (r.right <= ps.rcPaint.left || r.left >= ps.rcPaint.right ||
            r.bottom <= ps.rcPaint.top || r.top >= ps.rcPaint.bottom)
            continue;                   /* nicht im neuen Bereich        */
        if (!it->hi)
            it->hi = icon_for(it);
        GuiDrawIcon(dc, r.left + (CW - 32) / 2, r.top + 2, it->hi);
        t.left = r.left + 2; t.right = r.right - 2;
        t.top = r.top + 36; t.bottom = r.bottom;
        wrap_title(it->title, t.right - t.left);
        if (i == p->sel && foc == h) {
            RECT m;
            short tw = 0, a = 0, e, w, nl = 0;  /* breiteste Zeile, Zeilen */
            for (e = 0; ; e++)
                if (!tmp[e] || tmp[e] == '\n') {
                    w = text_w(tmp + a, e - a);
                    if (w > tw) tw = w;
                    nl++;
                    if (!tmp[e]) break;
                    a = e + 1;
                }
            if (tw > t.right - t.left)
                tw = t.right - t.left;
            m.left = r.left + (CW - tw) / 2 - 2;
            m.right = m.left + tw + 4;
            if (m.left < t.left) { m.left = t.left; m.right = t.right; }
            m.top = t.top;              /* so hoch wie der Text          */
            m.bottom = t.top + nl * chh;
            if (m.bottom < t.top + 16) m.bottom = t.top + 18;
            GuiFillRect(dc, &m, hsel);
            GuiSetTextColor(dc, hl);
        } else
            GuiSetTextColor(dc, RGB(0, 0, 0));
        GuiDrawTextB(dc, tmp, -1, &t, DT_CENTER | DT_NOPREFIX);
    }
    if (hfnt)
        GuiSelectObjectB(dc, hsysf);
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

/* gewaehltes Programm; -1 = keins oder die Gruppe ist ein Symbol: dann
   gelten Oeffnen, Eigenschaften und Loeschen der Gruppe wie bei Windows
   3.1, nicht einem Programm, das man nicht sieht (31.12.2026) */
static short sel_of(short gi)
{
    short s = g[gi].sel;
    return s >= g[gi].n || GuiIsIconic(g[gi].h) ? -1 : s;
}

static HMENU hitem, hfree;              /* rechte Taste: Symbol, daneben  */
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
    case WM_RBUTTONDOWN:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        i = hit(h, gi, (short)LOWORD(lp), (short)HIWORD(lp));
        if (i >= 0 && i != g[gi].sel) {
            inv_item(h, g[gi].sel);
            g[gi].sel = i;
            inv_item(h, i);
        }
        if (m == WM_LBUTTONDBLCLK && i >= 0)
            start(&IT(gi, i));
        break;
    case WM_CONTEXTMENU: {              /* Symbol bzw. freie Flaeche      */
        POINT p;
        p.x = LOWORD(lp);
        p.y = HIWORD(lp);
        GuiScreenToClient(h, &p);
        if (!r_nofile)
            GuiTrackPopupMenu(hit(h, gi, p.x, p.y) >= 0 ? hitem : hfree, 2,
                              LOWORD(lp), HIWORD(lp), hframe);
        return 0;
    }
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
        if (GuiIsIconic(h)) {                   /* Gruppe als Symbol      */
            if (wp == VK_RETURN)
                GuiShowWindow(h, SW_RESTORE);
            else if (wp == VK_DELETE)
                GuiPostMessage(hframe, WM_COMMAND, ID_LOESCHEN, 0);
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
            if (s >= 0) start(&IT(gi, s));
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
        show_sel(gi);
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
        if (gi >= 0)                            /* beim Verkleinern kommt */
            ico_note(gi);                       /* erst WM_MOVE: ic noch 0 */
        break;
    case WM_SIZE:
        grp_rect(gi);
        if (gi >= 0) {
            if (!GuiIsIconic(h))
                g[gi].ic = 0;
            else if (!g[gi].ic)
                ico_place(gi);
        }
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
    p->ic = 0;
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

/* Tastenkombination als Text ("Strg+Alt+N", "Keine") und zurueck */
static void hot_text(WORD k, char *d)
{
    BYTE vk = (BYTE)k;
    d[0] = 0;
    if (!vk) {
        scpy(d, "Keine", 8);
        return;
    }
    if (k & 0x200) scat(d, "Strg+");
    if (k & 0x400) scat(d, "Alt+");
    if (k & 0x100) scat(d, "Umschalt+");
    d += slen(d);
    if (vk >= 0x70 && vk <= 0x7B) {             /* F1..F12               */
        *d++ = 'F';
        num(d, vk - 0x6F);
    } else {
        d[0] = (char)vk;
        d[1] = 0;
    }
}
/* -> Schluessel, 0 = keine, 0xFFFF = ungueltig */
static WORD hot_parse(const char *s)
{
    WORD m = 0;
    char t[12];
    short n;
    while (*s == ' ') s++;
    if (!*s || ieq(s, "Keine") || ieq(s, "Keins"))
        return 0;
    for (;;) {
        for (n = 0; *s && *s != '+' && n < 11; s++)
            if (*s != ' ') t[n++] = *s;
        t[n] = 0;
        if (*s != '+')
            break;
        s++;
        if (ieq(t, "Strg") || ieq(t, "Ctrl")) m |= 0x200;
        else if (ieq(t, "Alt")) m |= 0x400;
        else if (ieq(t, "Umschalt") || ieq(t, "Shift") || ieq(t, "Umsch")) m |= 0x100;
        else return 0xFFFF;
    }
    if (n == 1) {
        char c = (char)upc(t[0]);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            return (m & 0x600) ? m | (BYTE)c : 0xFFFF;
    }
    if (n >= 2 && upc(t[0]) == 'F') {
        short f = atoi_(t + 1);
        if (f >= 1 && f <= 12)
            return m | (0x6F + f);
    }
    return 0xFFFF;
}

/* Eigenschaften eines Programms: wie Windows 3.1 Beschreibung, Befehlszeile,
   Arbeitsverzeichnis, Tastenkombination, Als Symbol, Durchsuchen, Anderes
   Symbol (eigenes Fenster mit Vorschau) */
static char d4[48], d5[24];             /* Arbeitsverzeichnis, Taste     */
static BYTE dmin, didx;                 /* Als Symbol, Symbolnummer      */
static HICON dhi;                       /* Vorschau                      */

static void prev_icon(HWND h, short id, const char *f, short idx)
{
    HICON n = 0;
    if (f[0])
        n = icon_file(f, idx);
        if (n <= 1)
            n = icon_old(f);
    if (n <= 1)
        n = 0;
    GuiSendDlgItemMessage(h, id, 0x0400, n ? n : GuiLoadIcon(IDI_APPLICATION), 0);
    if (dhi)                            /* STM_SETICON                   */
        GuiDestroyIcon(dhi);
    dhi = n;
}

static const char FILT_PRG[] = "Programme (*.EXE)|*.EXE|Stapeldateien (*.CMD)|*.CMD|"
                               "Alle Dateien (*.*)|*.*";
static const char FILT_ICO[] = "Programme (*.EXE)|*.EXE|Bibliotheken (*.DLL)|*.DLL|"
                               "Symbole (*.ICO)|*.ICO|Alle Dateien (*.*)|*.*";

/* Anderes Symbol: Datei (11), Durchsuchen (30), < (32) > (33), Bild (40),
   Nummer (41) */
static long iproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiSetDlgItemText(h, 11, d3);
        dhi = 0;
        prev_icon(h, 40, d3, didx);
        num(tmp, didx);
        GuiSetDlgItemText(h, 41, tmp);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (wp == 30) {
        GuiGetDlgItemText(h, 11, tmp, sizeof(d3));
        if (GuiFileDialog(h, GFD_SHORTNAME, "Durchsuchen", FILT_ICO, tmp, sizeof(d3)) && tmp[0]) {
            GuiSetDlgItemText(h, 11, tmp);
            wp = 34;                            /* neu: ab Nummer 0      */
        } else
            return 1;
    }
    if (wp == 32 || wp == 33 || wp == 34) {
        short n = wp == 34 ? 0 : (short)didx + (wp == 33 ? 1 : -1);
        GuiGetDlgItemText(h, 11, d3, sizeof(d3));
        if (n < 0)
            return 1;
        if (wp == 33 && d3[0]) {                /* nicht hinter das letzte */
            HICON t = icon_file(d3, n);
            if (t <= 1)
                return 1;
            GuiDestroyIcon(t);
        }
        didx = (BYTE)n;
        prev_icon(h, 40, d3, didx);
        num(tmp, didx);
        GuiSetDlgItemText(h, 41, tmp);
        return 1;
    }
    if (wp == IDOK || wp == IDCANCEL) {
        if (wp == IDOK)
            GuiGetDlgItemText(h, 11, d3, sizeof(d3));
        if (dhi)
            GuiDestroyIcon(dhi);
        dhi = 0;
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static short dlg_symbol(HWND owner)
{
    struct dlgb d;
    BYTE oi = didx;
    char of[40];
    scpy(of, d3, sizeof(of));
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 60, 50, 216, 92,
             "Anderes Symbol");
    DlgItem(&d, 8, 10, 46, 10, 0xFFFF, SS_LEFT, "STATIC", "&Dateiname:");
    DlgItem(&d, 56, 8, 152, 12, 11, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 30, 46, 10, 0xFFFF, SS_LEFT, "STATIC", "Symbol:");
    DlgItem(&d, 56, 26, 20, 20, 40, SS_ICON, "STATIC", "");
    DlgItem(&d, 86, 30, 20, 10, 41, SS_LEFT, "STATIC", "0");
    DlgItem(&d, 110, 28, 18, 14, 32, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "<");
    DlgItem(&d, 130, 28, 18, 14, 33, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", ">");
    DlgItem(&d, 152, 28, 56, 14, 30, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "D&urchsuchen...");
    okcancel(&d, 70, 216);
    if (GuiDialogBox(tpl, d.n, owner, iproc, 0) == IDOK)
        return 1;
    scpy(d3, of, sizeof(d3));                   /* zurueck wie vorher    */
    didx = oi;
    return 0;
}

/* gemeldete Windows-Version (Win32-Programme): Eintrag je Dateiname, gelesen
   von GetVersion in KERNEL32.DLL (docs/WIN32S.md) */
static const char VKEY[] = "HKEY_LOCAL_MACHINE\\SOFTWARE\\AT-DOS\\Windows-Version";
/* Win16-Programm in getrenntem Speicherbereich wie bei NT (6.9): Eintrag je
   Dateiname, gelesen beim Start von GUI.EXE (gui/split.c xw_want) */
static const char SKEY[] = "HKEY_LOCAL_MACHINE\\SOFTWARE\\AT-DOS\\Separate-Process";
static BYTE dw95, dsep;                 /* angekreuzt beim Oeffnen       */
static BYTE dnot16;                     /* sicher kein Win16-Programm    */
static BYTE dnot32;                     /* sicher kein Win32-Programm    */
static BYTE dfapi;                      /* FAPI: immer im eigenen Bereich */
static short vname(char *o, const char *c)      /* Befehlszeile -> NAME.EXE */
{
    short k = 0, j;
    char e = ' ';
    if (*c == '"')
        e = *c++;
    for (; *c && *c != e; c++)
        if (*c == '\\' || *c == ':')
            k = 0;
        else if (k < 39)
            o[k++] = *c >= 'a' && *c <= 'z' ? *c - 32 : *c;
    o[k] = 0;
    for (j = 0; j < k; j++)             /* "WINWORD" -> WINWORD.EXE      */
        if (o[j] == '.')
            return k;
    if (k && k < 36) {
        scpy(o + k, ".EXE", 5);
        k += 4;
    }
    return k;
}

/* meldet KERNEL32.DLL dem Programm Windows 95? Eintrag, sonst nach dem Kopf
   der Datei (Subsystem ab 4.0) */
static short is95(const char *cmd, const char *dir)
{
    char p[128], e = ' ';
    BYTE b[64];
    DWORD v, set;
    WORD h;
    short k, i, r = 0;
    dnot16 = dnot32 = dfapi = 0;
    if (!vname(p, cmd))
        return 0;
    set = GuiRegGetDword(VKEY, p, 0xFFFFFFFFUL);
    if (*cmd == '"')
        e = *cmd++;
    for (;;) {                          /* im Arbeitsverzeichnis, dann \DOS */
        k = 0;
        if (cmd[0] != '\\' && cmd[0] && cmd[1] != ':')
            for (; dir[k] && k < 48; k++)
                p[k] = dir[k];
        if (k && p[k - 1] != '\\')
            p[k++] = '\\';
        for (i = 0; cmd[i] && cmd[i] != e && k < (short)sizeof(p) - 1; i++)
            p[k++] = cmd[i];
        p[k] = 0;
        GuiAnsiToOem(p, p);
        h = DosOpen(p);
        if (!FAPI_FAILED(h) || dir == windir)
            break;
        dir = windir;
    }
    if (FAPI_FAILED(h))
        return set != 0xFFFFFFFFUL && set >= 0x400;
    dnot16 = dnot32 = 1;
    if (DosRead(h, b, 64) == 64 && b[0] == 'M' && b[1] == 'Z') {
        v = *(DWORD *)(b + 60);
        if (!FAPI_FAILED(DosSeek(h, &v)) && DosRead(h, b, 64) == 64) {
            if (b[0] == 'N' && b[1] == 'E' && b[54] == 2)
                dnot16 = 0;             /* NE fuer Windows                */
            dfapi = b[0] == 'C' && b[1] == 'H';     /* include/fx.h      */
            if (b[0] == 'P' && b[1] == 'E' && !b[2]) {
                dnot32 = 0;
                if (DosRead(h, b, 12) == 12)
                    r = b[8] >= 4;      /* MajorSubsystemVersion          */
            }
        }
    }
    DosClose(h);
    return set != 0xFFFFFFFFUL ? set >= 0x400 : r;
}

/* Haken 24/25 nach dem Programm in d2 (Verzeichnis d4). Ein FAPI-Programm
   laeuft immer im eigenen Bereich: 25 grau und gesetzt, nur Anzeige - dsep
   ist gleich dem Haken, OK schreibt also nichts in die Registry */
static void haken(HWND h)
{
    dw95 = (BYTE)is95(d2, d4);
    GuiCheckDlgButton(h, 24, dw95);
    GuiEnableWindow(GuiGetDlgItem(h, 24), !dnot32);
    dsep = (BYTE)(dfapi || (vname(tmp, d2) && GuiRegGetDword(SKEY, tmp, 0)));
    GuiCheckDlgButton(h, 25, dsep);
    GuiEnableWindow(GuiGetDlgItem(h, 25), !dnot16);
}

/* Eigenschaften: Beschreibung 11, Befehlszeile 12, Arbeitsverzeichnis 15,
   Taste 16, Als Symbol 23, Windows 95 24, getrennt 25, Durchsuchen 30, Anderes Symbol 31, Bild 40 */
static long pproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (m == WM_INITDIALOG) {
        GuiSetDlgItemText(h, 11, d1);
        GuiSetDlgItemText(h, 12, d2);
        GuiSetDlgItemText(h, 15, d4);
        GuiSetDlgItemText(h, 16, d5);
        GuiCheckDlgButton(h, 23, dmin);
        haken(h);
        dhi = 0;
        {                                       /* Vorschau wie im Fenster */
            struct item t;
            scpy(t.icon, d3, sizeof(t.icon));
            scpy(t.cmd, d2, sizeof(t.cmd));
            t.idx = didx;
            dhi = icon_for(&t);
            GuiSendDlgItemMessage(h, 40, 0x0400, dhi, 0);
        }
        if (r_edit >= 3) {                      /* Befehlszeile fest     */
            GuiEnableWindow(GuiGetDlgItem(h, 12), 0);
            GuiEnableWindow(GuiGetDlgItem(h, 30), 0);
        }
        if (r_edit >= 4) {
            short k;
            static const short ids[] = { 11, 15, 16, 23, 24, 25, 31, 0 };
            for (k = 0; ids[k]; k++)
                GuiEnableWindow(GuiGetDlgItem(h, ids[k]), 0);
        }
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (wp == 12 && (WORD)(lp >> 16) == 0x0200) {   /* EN_KILLFOCUS: andere */
        short k;                                    /* Befehlszeile         */
        GuiGetDlgItemText(h, 12, tmp, sizeof(d2));
        for (k = 0; tmp[k] && tmp[k] == d2[k]; k++)
            ;
        if (tmp[k] != d2[k]) {
            scpy(d2, tmp, sizeof(d2));
            GuiGetDlgItemText(h, 15, d4, sizeof(d4));
            haken(h);
        }
        return 1;
    }
    if (wp == 30) {                             /* Durchsuchen           */
        GuiGetDlgItemText(h, 12, tmp, sizeof(d2));
        if (GuiFileDialog(h, GFD_SHORTNAME, "Durchsuchen", FILT_PRG, tmp, sizeof(d2)) && tmp[0]) {
            GuiSetDlgItemText(h, 12, tmp);
            GuiSetFocus(GuiGetDlgItem(h, 12));
        }
        return 1;
    }
    if (wp == 31) {                             /* Anderes Symbol        */
        GuiGetDlgItemText(h, 12, d2, sizeof(d2));
        if (!d3[0]) {                           /* Vorgabe: das Programm */
            short i;
            const char *c = d2;
            char q = ' ';
            if (*c == '"')
                q = *c++;
            for (i = 0; c[i] && c[i] != q && i < (short)sizeof(d3) - 1; i++)
                d3[i] = c[i];
            d3[i] = 0;
            didx = 0;
        }
        if (dhi)
            GuiDestroyIcon(dhi);
        dhi = 0;
        dlg_symbol(h);
        {
            struct item t;
            scpy(t.icon, d3, sizeof(t.icon));
            scpy(t.cmd, d2, sizeof(t.cmd));
            t.idx = didx;
            dhi = icon_for(&t);
            GuiSendDlgItemMessage(h, 40, 0x0400, dhi, 0);
        }
        return 1;
    }
    if (wp == IDOK) {
        GuiGetDlgItemText(h, 16, d5, sizeof(d5));
        if (hot_parse(d5) == 0xFFFF) {
            GuiMessageBox(h, "Die Tastenkombination ist ung\xFCltig. M\xF6glich sind\n"
                          "Strg+Alt+Taste, Strg+Umschalt+Taste, Strg+Alt+Umschalt+Taste\n"
                          "(Taste A-Z, 0-9 oder F1-F12) oder \"Keine\".",
                          "Eigenschaften", MB_OK | MB_ICONEXCLAMATION);
            GuiSetFocus(GuiGetDlgItem(h, 16));
            return 1;
        }
        GuiGetDlgItemText(h, 11, d1, sizeof(d1));
        GuiGetDlgItemText(h, 12, d2, sizeof(d2));
        GuiGetDlgItemText(h, 15, d4, sizeof(d4));
        {
            BYTE n = (BYTE)(GuiIsDlgButtonChecked(h, 24) != 0);
            if (n != dw95 && vname(tmp, d2))
                GuiRegSetDword(VKEY, tmp, n ? 0x400 : 0);
            n = (BYTE)(GuiIsDlgButtonChecked(h, 25) != 0);
            if (n != dsep && vname(tmp, d2))
                GuiRegSetDword(SKEY, tmp, n);
        }
        dmin = (BYTE)(GuiIsDlgButtonChecked(h, 23) != 0);
    }
    if (wp == IDOK || wp == IDCANCEL) {
        if (dhi)
            GuiDestroyIcon(dhi);
        dhi = 0;
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static short dlg_item(const char *title)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 36, 40, 278, 130, title);
    DlgItem(&d, 8, 10, 76, 10, 0xFFFF, SS_LEFT, "STATIC", "&Beschreibung:");
    DlgItem(&d, 86, 8, 110, 12, 11, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 26, 76, 10, 0xFFFF, SS_LEFT, "STATIC", "B&efehlszeile:");
    DlgItem(&d, 86, 24, 110, 12, 12, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 42, 76, 10, 0xFFFF, SS_LEFT, "STATIC", "&Arbeitsverzeichnis:");
    DlgItem(&d, 86, 40, 110, 12, 15, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 58, 76, 10, 0xFFFF, SS_LEFT, "STATIC", "&Tastenkombination:");
    DlgItem(&d, 86, 56, 110, 12, 16, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 86, 74, 100, 12, 23, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON", "Als &Symbol");
    DlgItem(&d, 86, 86, 100, 12, 24, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON", "Meldet &Windows 95");
    DlgItem(&d, 86, 98, 180, 12, 25, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON", "In &getrenntem Speicherbereich");
    DlgItem(&d, 12, 78, 20, 20, 40, SS_ICON, "STATIC", "");
    DlgItem(&d, 204, 8, 66, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 204, 26, 66, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    DlgItem(&d, 204, 44, 66, 14, 30, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "D&urchsuchen...");
    DlgItem(&d, 204, 62, 66, 14, 31, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Anderes S&ymbol...");
    DlgItem(&d, 8, 114, 262, 10, 0xFFFF, SS_LEFT, "STATIC",
            "Tastenkombination z. B. Strg+Alt+N; Arbeitsverzeichnis leer = keins");
    return GuiDialogBox(tpl, d.n, hframe, pproc, 0);
}

/* Ausfuehren wie Windows 3.1: Befehlszeile 11 (OK erst, wenn etwas darin
   steht), Als Symbol 23, Durchsuchen 30 */
static long rproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (m == WM_INITDIALOG) {
        GuiEnableWindow(GuiGetDlgItem(h, IDOK), 0);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (wp == 11 && HIWORD(lp) == EN_CHANGE) {
        GuiGetDlgItemText(h, 11, tmp, sizeof(d1));
        GuiEnableWindow(GuiGetDlgItem(h, IDOK), tmp[0] != 0);
        return 1;
    }
    if (wp == 30) {                             /* Durchsuchen           */
        GuiGetDlgItemText(h, 11, tmp, sizeof(d1));
        if (GuiFileDialog(h, GFD_SHORTNAME, "Durchsuchen", FILT_PRG, tmp, sizeof(d1)) && tmp[0]) {
            GuiSetDlgItemText(h, 11, tmp);
            GuiEnableWindow(GuiGetDlgItem(h, IDOK), 1);
            GuiSetFocus(GuiGetDlgItem(h, 11));
        }
        return 1;
    }
    if (wp == IDOK) {
        GuiGetDlgItemText(h, 11, d1, sizeof(d1));
        if (!d1[0])                             /* Eingabe ohne Text     */
            return 1;
        dmin = (BYTE)(GuiIsDlgButtonChecked(h, 23) != 0);
    }
    if (wp == IDOK || wp == IDCANCEL) {
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static short dlg_run(void)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 36, 40, 246, 68,
             "Ausf\xFChren");
    DlgItem(&d, 8, 10, 150, 10, 0xFFFF, SS_LEFT, "STATIC", "&Befehlszeile:");
    DlgItem(&d, 8, 22, 150, 12, 11, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 42, 150, 12, 23, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON", "Als &Symbol");
    DlgItem(&d, 172, 8, 66, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 172, 26, 66, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    DlgItem(&d, 172, 44, 66, 14, 30, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "D&urchsuchen...");
    return GuiDialogBox(tpl, d.n, hframe, rproc, 0);
}

/* Dialogfelder aus einem Eintrag bzw. zurueck */
static void dlg_from(struct item *it)
{
    scpy(d1, it->title, sizeof(d1));
    scpy(d2, it->cmd, sizeof(d2));
    scpy(d3, it->icon, sizeof(d3));
    scpy(d4, it->dir, sizeof(d4));
    hot_text(it->hot, d5);
    dmin = it->minr;
    didx = it->idx;
}
static void dlg_to(struct item *it)
{
    scpy(it->title, d1[0] ? d1 : d2, sizeof(it->title));
    scpy(it->cmd, d2, sizeof(it->cmd));
    scpy(it->icon, d3, sizeof(it->icon));
    it->idx = didx;
    scpy(it->dir, d4, sizeof(it->dir));
    it->hot = hot_parse(d5);
    if (it->hot == 0xFFFF)
        it->hot = 0;
    it->minr = dmin;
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

/* Tastenkombinationen aller Eintraege bei der Oberflaeche anmelden
   (WM_HOTKEY, wp = Gruppe * NITEM + Eintrag + 1) */
static void hk_all(void)
{
    short i, k;
    if (!hframe)
        return;
    GuiSetHotKey(hframe, 0xFFFF, 0);
    for (i = 0; i < ng; i++)
        for (k = 0; k < g[i].n; k++)
            if (IT(i, k).hot)
                GuiSetHotKey(hframe, (WORD)(i * NITEM + k + 1), IT(i, k).hot);
}

static short denied(void)
{
    GuiMessageBox(hframe, "Diese Funktion ist vom Systemverwalter gesperrt.",
                  "Programme", MB_OK | MB_ICONINFORMATION);
    return 1;
}

static WORD rl_gen;                     /* zaehlt mit: ein Dialog, der dabei
                                           offen war, kennt nur den alten Stand */
static void cmd_neu(void)
{
    short gi = active_grp();
    WORD gen = rl_gen;                  /* Setup legt gerade Gruppen an? */
    dsel = gi >= 0 ? 1 : 0;
    d1[0] = d2[0] = d3[0] = 0;
    if (dlg_neu() != IDOK || gen != rl_gen)
        return;
    if (dsel == 0 && r_edit >= 1) {
        denied();
        return;
    }
    if (dsel == 1 && r_edit >= 2) {
        denied();
        return;
    }
    if (dsel == 0) {
        if (ng >= NGRP) {
            GuiMessageBox(hframe, "Es gibt schon zu viele Gruppen.", "Programme", MB_OK);
            return;
        }
        d1[0] = 0;
        if (dlg_field("Neue Gruppe", "&Name der Gruppe:") != IDOK || !d1[0] || ng >= NGRP)
            return;
        gi = ng++;
        scpy(g[gi].name, d1, sizeof(g[gi].name));
        g[gi].n = 0;
        g[gi].x = (short)0x8000; g[gi].y = (short)0x8000;
        g[gi].cx = (short)0x8000; g[gi].cy = (short)0x8000;
        g[gi].px = NOPOS;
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
    if (!it_slot(gi)) {
        GuiMessageBox(hframe, "Die Gruppe ist voll.", "Programme", MB_OK);
        return;
    }
    d1[0] = d2[0] = d3[0] = d4[0] = 0;
    scpy(d5, "Keine", sizeof(d5));
    dmin = 0;
    didx = 0;
    if (dlg_item("Neues Programm") != IDOK || !d2[0] || gen != rl_gen)
        return;
    add_item(gi, "", "", "", 0);
    dlg_to(&IT(gi, g[gi].n - 1));
    g[gi].sel = g[gi].n - 1;
    save_grp(gi);
    grp_inval(gi);
    show_sel(gi);
    hk_all();
}

static void cmd_eigen(void)
{
    short gi = active_grp(), s;
    WORD gen = rl_gen;
    struct item *it;
    if (gi < 0)
        return;
    s = sel_of(gi);
    if (s < 0) {                                /* Gruppe umbenennen     */
        if (r_edit >= 1) {
            denied();
            return;
        }
        scpy(d1, g[gi].name, sizeof(d1));
        if (dlg_field("Gruppe", "&Name der Gruppe:") == IDOK && d1[0] && gen == rl_gen) {
            scpy(g[gi].name, d1, sizeof(g[gi].name));
            GuiSetWindowText(g[gi].h, d1);
            save_list();
        }
        return;
    }
    it = &IT(gi, s);
    dlg_from(it);
    if (dlg_item("Programmeigenschaften") != IDOK || !d2[0] || r_edit >= 4 || gen != rl_gen)
        return;
    if (r_edit >= 3)                            /* Befehlszeile fest     */
        scpy(d2, it->cmd, sizeof(d2));
    dlg_to(it);
    if (it->hi)
        GuiDestroyIcon(it->hi);
    it->hi = 0;
    save_grp(gi);
    grp_inval(gi);
    hk_all();
}

static void cmd_loeschen(void)
{
    short gi = active_grp(), s, i;
    WORD gen = rl_gen;
    if (gi < 0)
        return;
    s = sel_of(gi);
    if (s >= 0 ? r_edit >= 2 : r_edit >= 1) {
        denied();
        return;
    }
    if (s >= 0) {
        scpy(tmp, "Programm \"", sizeof(tmp));
        scat(tmp, IT(gi, s).title);
        scat(tmp, "\" l\xF6schen?");
        if (GuiMessageBox(hframe, tmp, "L\xF6schen", MB_YESNO | MB_ICONQUESTION) != IDYES ||
            gen != rl_gen)
            return;
        if (IT(gi, s).hi)
            GuiDestroyIcon(IT(gi, s).hi);
        for (i = s; i < g[gi].n - 1; i++)
            g[gi].ix[i] = g[gi].ix[i + 1];
        g[gi].n--;
        if (g[gi].sel >= g[gi].n)
            g[gi].sel = g[gi].n - 1;
        save_grp(gi);
        grp_inval(gi);
        hk_all();
        return;
    }
    scpy(tmp, "Gruppe \"", sizeof(tmp));
    scat(tmp, g[gi].name);
    scat(tmp, "\" mit allen Eintr\xE4gen l\xF6schen?");
    if (GuiMessageBox(hframe, tmp, "L\xF6schen", MB_YESNO | MB_ICONQUESTION) != IDYES ||
            gen != rl_gen)
        return;
    GuiSendMessage(hclient, WM_MDIDESTROY, g[gi].h, 0);
    for (i = 0; i < g[gi].n; i++)               /* Symbole freigeben     */
        if (IT(gi, i).hi)
            GuiDestroyIcon(IT(gi, i).hi);
    for (i = gi; i < ng - 1; i++) {
        bcpy(&g[i], &g[i + 1], sizeof(struct grp));
        save_grp(i);
    }
    ng--;
    secname(tmp, ng);
    GuiWriteProfile(INI, tmp, 0, 0);
    save_list();
    hk_all();
}

/* Programm in eine andere Gruppe verschieben (F7) oder kopieren (F8),
   Aufbau wie beim Programm-Manager: Programm, Aus Gruppe, In Gruppe */
static void cmd_movecopy(short copy)
{
    struct dlgb d;
    short gi = active_grp(), s, to;
    WORD gen = rl_gen;
    if (gi < 0 || (s = sel_of(gi)) < 0)
        return;
    if (r_edit >= 2) {
        denied();
        return;
    }
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 50, 50, 220, 84,
             copy ? "Programm kopieren" : "Programm verschieben");
    scpy(tmp, copy ? "Programm kopieren: " : "Programm verschieben: ", sizeof(tmp));
    scat(tmp, IT(gi, s).title);
    DlgItem(&d, 8, 6, 204, 10, 0xFFFF, SS_LEFT, "STATIC", tmp);
    scpy(line, "Aus Gruppe: ", sizeof(line));
    scat(line, g[gi].name);
    DlgItem(&d, 8, 18, 204, 10, 0xFFFF, SS_LEFT, "STATIC", line);
    DlgItem(&d, 8, 34, 56, 10, 0xFFFF, SS_LEFT, "STATIC", "&In Gruppe:");
    DlgItem(&d, 66, 32, 146, 70, 14, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    okcancel(&d, 62, 220);
    d1[0] = d2[0] = d3[0] = 0;
    dcomb = gi;
    if (GuiDialogBox(tpl, d.n, hframe, dproc, 0) != IDOK || gen != rl_gen) {
        dcomb = -1;
        return;
    }
    to = dcomb;
    dcomb = -1;
    if (to < 0 || to >= ng || (to == gi && !copy))
        return;
    if (!it_slot(to)) {
        GuiMessageBox(hframe, "Die Gruppe ist voll.", "Programme", MB_OK);
        return;
    }
    bcpy(&IT(to, g[to].n), &IT(gi, s), sizeof(struct item));
    IT(to, g[to].n).hi = 0;
    g[to].n++;
    save_grp(to);
    grp_inval(to);
    if (!copy) {
        short i;
        if (IT(gi, s).hi)
            GuiDestroyIcon(IT(gi, s).hi);
        for (i = s; i < g[gi].n - 1; i++)
            g[gi].ix[i] = g[gi].ix[i + 1];
        g[gi].n--;
        if (g[gi].sel >= g[gi].n)
            g[gi].sel = g[gi].n - 1;
        save_grp(gi);
        grp_inval(gi);
    }
    hk_all();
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
    if (r_nosave)
        return;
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
    if (dlg_run() != IDOK)
        return;
    scpy(it.cmd, d1, sizeof(it.cmd));
    it.dir[0] = 0;
    it.minr = dmin;
    start(&it);
}

/* PM_RELOAD: Gruppen neu aus ATPROG.INI - der DDE-Server der Oberflaeche
   (gui/ddeprog.c) hat sie geaendert (Setup-Programme legen so ihre
   Programmgruppen an, wie beim Programm-Manager von Windows) */
#define PM_RELOAD 0x0450
static void reload(void)
{
    short i, k;
    const char *s;
    static char nm[40];
    char key[6], st[8];
    rl_gen++;
    /* verschobene Gruppen behalten ihre Lage, auch wenn sie noch nicht
       gesichert ist (31.12.2026) */
    for (i = 0; i < ng; i++) {
        grp_rect(i);
        ico_note(i);
    }
    for (k = 0; k < NGRP; k++) {
        num(key, k + 1);
        if (!GuiGetProfile(INI, "Gruppen", key, "", line, sizeof(line)))
            break;
        s = field(line, nm, sizeof(nm));
        if ((i = find_grp(nm)) < 0 || !g[i].h)
            continue;
        s = field(s, st, 8); s = field(s, st, 8);
        s = field(s, st, 8); s = field(s, st, 8);
        field(s, st, 8);                        /* Zustand bleibt        */
        put_geo(g[i].name, &g[i], atoi_(st));
        GuiWriteProfile(INI, "Gruppen", key, line);
    }
    for (i = 0; i < ng; i++) {
        for (k = 0; k < g[i].n; k++)
            if (IT(i, k).hi) {
                GuiDestroyIcon(IT(i, k).hi);
                IT(i, k).hi = 0;
            }
        if (g[i].h)
            GuiSendMessage(hclient, WM_MDIDESTROY, g[i].h, 0);
        g[i].h = 0;
    }
    load();
    for (i = 0; i < ng; i++)
        open_grp(i);
    hk_all();
}

/* ---- Gruppendateien von Windows 3.x (.GRP) ----------------------------
   Aufbau (Programm-Manager 3.0/3.1, alle Zahlen Intel-Wort):
     0 "PMCC"  4 Pruefsumme  6 cbGroup (Beginn der Kennungen)  8 nCmdShow
     10 rcNormal (4)  18 ptMin (2)  22 pName  24 cx/cyIcon, Format, frei
     32 cItems  34 rgiItems[cItems] (0 = leerer Platz)
   Eintrag: 0 pt (2)  4 iIcon  6 cbHeader  8 cbAND  10 cbXOR  12 pHeader
     14 pAND  16 pXOR  18 pName  20 pCommand  22 pIconPath
   Kennungen ab cbGroup: wID, wItem, cb (mit Kopf), Daten - 8000h "PMCC",
     8101h Arbeitsverzeichnis, 8102h Tastenkombination, 8103h Als Symbol,
     FFFFh Ende. Die eingebetteten Symbolbilder brauchen wir nicht: das
     Symbol kommt wie sonst aus Datei und Nummer. */
static WORD gh;                         /* offene .GRP-Datei             */
static DWORD gsize;
static char gdir[80];                   /* Verzeichnis der Quelle (ANSI) */

static short grd(WORD off, void *buf, WORD n)
{
    unsigned long pos = off;
    if ((DWORD)off + n > gsize)
        return 0;
    if (FAPI_FAILED(DosSeek(gh, &pos)) || pos != off)
        return 0;
    return DosRead(gh, buf, n) == n;
}
static WORD gw16(const BYTE *b, short i) { return b[i] | ((WORD)b[i + 1] << 8); }
/* Zeichenkette bei off (bis 0) nach d */
static void grd_str(WORD off, char *d, short n)
{
    short i;
    d[0] = 0;
    if (!off)
        return;
    for (i = 0; i < n - 1; i++) {
        BYTE b[16];
        short k, m = n - 1 - i < 16 ? n - 1 - i : 16;
        if ((DWORD)off + i + m > gsize)
            m = (short)(gsize - off - i);
        if (m <= 0 || !grd(off + i, b, m))
            break;
        for (k = 0; k < m; k++, i++) {
            d[i] = b[k];
            if (!b[k])
                return;
        }
        i--;
    }
    d[n - 1] = 0;
}

/* gibt es die Datei (ANSI-Pfad)? */
static short f_exists(const char *a)
{
    static char o[90];
    WORD h;
    GuiAnsiToOem(a, o);
    h = DosOpen(o);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}
/* "WRITE.EXE /x" ohne Pfad: liegt die Datei im Verzeichnis der Quelle
   (dem Windows-Verzeichnis), den Pfad davorsetzen - sonst faende sie
   AT-DOS nicht */
static void fix_path(char *s, short n)
{
    short i, k;
    for (i = 0; s[i] && s[i] != ' '; i++)
        if (s[i] == '\\' || s[i] == ':')
            return;
    if (!i || !gdir[0] || slen(gdir) + 1 + slen(s) >= n || ieq(gdir, windir))
        return;                         /* eigenes Verzeichnis: findet sich */
    scpy(line, gdir, sizeof(line));
    scat(line, "\\");
    k = slen(line);
    scpy(line + k, s, i + 1);
    if (!ends_with(line, ".EXE") && !ends_with(line, ".COM") && !ends_with(line, ".PIF")
        && !ends_with(line, ".BAT") && !ends_with(line, ".CMD") && !ends_with(line, ".ICO")
        && !ends_with(line, ".DLL"))
        return;                         /* Dokument: dort sucht Windows  */
    if (!f_exists(line))
        return;
    scat(line, s + i);
    scpy(s, line, n);
}

/* gleiche Befehlszeile ohne Pfad ("WINFILE.EXE" = "C:\\DOS\\WINFILE.EXE") */
static short same_cmd(const char *a, const char *b)
{
    short i, x = 0, y = 0;
    for (i = 0; a[i] && a[i] != ' '; i++)
        if (a[i] == '\\' || a[i] == ':') x = i + 1;
    for (i = 0; b[i] && b[i] != ' '; i++)
        if (b[i] == '\\' || b[i] == ':') y = i + 1;
    return ieq(a + x, b + y);
}

static short find_grp(const char *name)
{
    short i;
    for (i = 0; i < ng; i++)
        if (ieq(g[i].name, name))
            return i;
    return -1;
}

/* eine .GRP-Datei (ANSI-Pfad) -> 1 = uebernommen */
static short imp_grp(const char *path)
{
    static BYTE hd[36];
    static BYTE id[24];
    static BYTE map[64];                /* Platz in der Datei -> Eintrag */
    static char nm[40];
    WORD n, i, k, cb, off;
    short gi, neu = 0;
    unsigned long sz = 0xFFFFFFFFUL;
    GuiAnsiToOem(path, line);
    gh = DosOpen(line);
    if (FAPI_FAILED(gh))
        return 0;
    gsize = 0xFFFFUL;
    if (!FAPI_FAILED(DosSeek(gh, &sz)))         /* ans Ende: Groesse     */
        gsize = sz > 0xFFFFUL ? 0xFFFFUL : sz;
    if (!grd(0, hd, 34) || hd[0] != 'P' || hd[1] != 'M' || hd[2] != 'C' || hd[3] != 'C')
        goto aus;
    grd_str(gw16(hd, 22), nm, sizeof(g[0].name));
    if (!nm[0])
        goto aus;
    n = gw16(hd, 32);
    if (n > 64)
        n = 64;
    if ((gi = find_grp(nm)) < 0) {
        if (ng >= NGRP) {
            imp_full = 1;
            goto aus;
        }
        gi = ng++;
        neu = 1;
        scpy(g[gi].name, nm, sizeof(g[gi].name));
        g[gi].n = 0;
        g[gi].x = (short)0x8000; g[gi].y = (short)0x8000;
        g[gi].cx = (short)0x8000; g[gi].cy = (short)0x8000;
        g[gi].px = NOPOS;                       /* Windows: andere Masse */
        k = gw16(hd, 8);                        /* nCmdShow              */
        g[gi].st = k == SW_SHOWMINIMIZED || k == 6 || k == 7;
        g[gi].h = 0;
        imp_g++;
    }
    for (i = 0; i < 64; i++)
        map[i] = 0xFF;
    for (i = 0; i < n; i++) {
        struct item *it;
        BYTE w[2];
        if (!grd(34 + 2 * i, w, 2) || !(off = gw16(w, 0)) || !grd(off, id, 24))
            continue;
        if ((it = it_slot(gi)) == 0) {
            imp_full = 1;
            break;
        }
        grd_str(gw16(id, 18), it->title, sizeof(it->title));
        grd_str(gw16(id, 20), it->cmd, sizeof(it->cmd));
        grd_str(gw16(id, 22), it->icon, sizeof(it->icon));
        if (!it->cmd[0])
            continue;
        fix_path(it->cmd, sizeof(it->cmd));
        fix_path(it->icon, sizeof(it->icon));
        it->idx = (BYTE)gw16(id, 4);
        it->dir[0] = 0;
        it->hot = 0;
        it->minr = 0;
        it->hi = 0;
        if (!neu) {                             /* zusammenfuehren: gleiche */
            for (k = 0; k < (WORD)g[gi].n; k++)  /* Befehlszeile nicht doppelt */
                if (same_cmd(IT(gi, k).cmd, it->cmd))
                    break;
            if (k < (WORD)g[gi].n)
                continue;
        }
        if (!it->title[0])
            scpy(it->title, it->cmd, sizeof(it->title));
        map[i] = (BYTE)g[gi].n++;
        imp_i++;
    }
    /* Kennungen: Arbeitsverzeichnis, Taste, Als Symbol */
    for (off = gw16(hd, 6), k = 0; off && k < 400; k++) {
        BYTE t[8];
        struct item *it;
        if (!grd(off, t, 6))
            break;
        i = gw16(t, 0);
        cb = gw16(t, 4);
        if (i == 0xFFFF || cb < 6)
            break;
        n = gw16(t, 2);
        it = n < 64 && map[n] != 0xFF ? &IT(gi, map[n)] : 0;
        if (it && i == 0x8101)
            grd_str(off + 6, it->dir, sizeof(it->dir));
        else if (it && i == 0x8102 && cb >= 8 && grd(off + 6, t + 6, 2))
            it->hot = gw16(t, 6);
        else if (it && i == 0x8103)
            it->minr = 1;
        if ((DWORD)off + cb > 0xFFFFUL)
            break;
        off += cb;
    }
    save_grp(gi);
    if (g[gi].h)
        grp_inval(gi);
aus:
    DosClose(gh);
    return 1;
}

/* Verzeichnis aus einem Pfad (ANSI) nach gdir */
static void set_gdir(const char *p)
{
    short i, e = 0;
    for (i = 0; p[i]; i++)
        if (p[i] == '\\')
            e = i;
    scpy(gdir, p, e + 1 < (short)sizeof(gdir) ? e + 1 : sizeof(gdir));
}

/* alle Gruppen einer PROGMAN.INI ([Groups] Group1=...) oder eine .GRP */
static void imp_file(const char *path)
{
    static char ini[80], gp[80];
    char key[10];
    short i, nl = 0;
    imp_g = imp_i = imp_full = 0;
    set_gdir(path);
    if (ends_with(path, ".GRP"))
        imp_grp(path);
    else {
        scpy(ini, path, sizeof(ini));
        for (i = 1; i <= 40; i++) {
            scpy(key, "Group", sizeof(key));
            num(key + 5, i);
            if (!GuiGetProfile(ini, "Groups", key, "", gp, sizeof(gp)) || !gp[0])
                continue;
            if (gp[1] != ':' && gp[0] != '\\') {        /* relativ: neben  */
                scpy(line, gdir, sizeof(line));        /* der INI          */
                scat(line, "\\");
                scat(line, gp);
                scpy(gp, line, sizeof(gp));
            }
            imp_grp(gp);
            nl++;
        }
        (void)nl;
    }
    save_list();
}

static void open_new(void)
{
    short i;
    for (i = 0; i < ng; i++)
        if (!g[i].h)
            open_grp(i);
    hk_all();
}

static void cmd_import(void)
{
    static const char filt[] = "Programm-Manager (PROGMAN.INI)|PROGMAN.INI|"
                               "Gruppendateien (*.GRP)|*.GRP|Alle Dateien (*.*)|*.*";
    if (r_edit >= 1) {
        denied();
        return;
    }
    scpy(tmp, "C:\\WINDOWS\\PROGMAN.INI", sizeof(tmp));
    if (!GuiFileDialog(hframe, GFD_SHORTNAME, "Windows-Gruppen \xFC" "bernehmen", filt, tmp, 80) || !tmp[0])
        return;
    imp_file(tmp);
    open_new();
    scpy(line, "\xDC" "bernommen: ", sizeof(line));
    num(line + slen(line), imp_g);
    scat(line, " neue Gruppe(n), ");
    num(line + slen(line), imp_i);
    scat(line, " Programm(e).");
    if (imp_full)
        scat(line, "\nF\xFCr den Rest ist kein Platz (20 Gruppen, 192 Programme).");
    GuiMessageBox(hframe, line, "Programme", MB_OK | MB_ICONINFORMATION);
}

/* Datei/Standardgruppen wiederherstellen: fehlende Gruppen und Programme
   der Grundausstattung ergaenzen, alles andere bleibt */
static void cmd_stdgrp(void)
{
    short i;
    if (r_edit >= 1) {
        denied();
        return;
    }
    defaults();
    save_list();
    for (i = 0; i < ng; i++)
        if (g[i].h) {
            if (g[i].sel < 0 && g[i].n)
                g[i].sel = 0;
            grp_inval(i);
        }
    open_new();
    if (!imp_g && !imp_i && !imp_full)
        scpy(line, "Die Standardgruppen sind vollst\xE4ndig.", sizeof(line));
    else {
        scpy(line, "Erg\xE4nzt: ", sizeof(line));
        num(line + slen(line), imp_g);
        scat(line, " neue Gruppe(n), ");
        num(line + slen(line), imp_i);
        scat(line, " Programm(e).");
        if (imp_full)
            scat(line, "\nF\xFCr den Rest ist kein Platz (20 Gruppen, 192 Programme).");
    }
    GuiMessageBox(hframe, line, "Programme", MB_OK | MB_ICONINFORMATION);
}

/* [Restrictions]: aus ATPROG.INI, sonst PROGMAN.INI (wie Windows) */
static BYTE restr(const char *key)
{
    short v = GuiGetProfileInt_(INI, "Restrictions", key, -1);
    if (v < 0)
        v = GuiGetProfileInt_("PROGMAN.INI", "Restrictions", key, 0);
    return (BYTE)(v < 0 ? 0 : v > 9 ? 9 : v);
}

/* Autostart-Gruppe: alle Eintraege starten (Umschalttaste: nicht) */
static void autostart(void)
{
    short gi, k;
    char nm[40];
    GuiGetProfile(INI, "Settings", "Startup", "Autostart", nm, sizeof(nm));
    /* angelegt vielleicht unter einer anderen Sprache (LANG=) */
    if ((gi = find_grp(nm)) < 0 && (gi = find_grp("AUTOSTART")) < 0)
        gi = find_grp("STARTUP");
    if (gi < 0 || GuiGetKeyState(VK_SHIFT) < 0)
        return;
    for (k = 0; k < g[gi].n; k++) {
        BYTE m = o_minrun;
        o_minrun = 0;                   /* Shell bleibt offen            */
        start(&IT(gi, k));
        o_minrun = m;
    }
}

/* Strg+Alt+Taste: laeuft das Programm schon (Modulname wie der Dateiname),
   nach vorn holen, sonst starten - wie Windows 3.1 */
static void hotkey(WORD id)
{
    static struct gtask t;
    short gi = (short)((id - 1) / NITEM), k = (short)((id - 1) % NITEM), i, b = 0, e;
    struct item *it;
    char mn[9], q = ' ';
    if (!id || gi >= ng || k >= g[gi].n)
        return;
    it = &IT(gi, k);
    if (it->cmd[0] == '"')
        q = '"', b = 1;
    for (i = b; it->cmd[i] && it->cmd[i] != q; i++)
        if (it->cmd[i] == '\\' || it->cmd[i] == ':')
            b = i + 1;
    for (e = b; it->cmd[e] && it->cmd[e] != q && it->cmd[e] != '.' && e - b < 8; e++)
        mn[e - b] = it->cmd[e];
    mn[e - b] = 0;
    for (i = 0; i < 64 && GuiTaskInfo(i, &t); i++)
        if (t.used && t.main && ieq(t.name, mn)) {
            if (GuiIsIconic(t.main))
                GuiShowWindow(t.main, 9);       /* SW_RESTORE            */
            GuiSetActiveWindow(t.main);
            GuiBringWindowToTop(t.main);
            return;
        }
    start(it);
}

/* ---- Rahmen ---------------------------------------------------------------- */
static long frameproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short gi;
    switch (m) {
    case PM_RELOAD:
        reload();
        return 0;
    case WM_HOTKEY:
        hotkey(wp);
        return 0;
    case WM_CREATE:
        hclient = GuiCreateMDIClient(h, hwinmenu, ID_FIRST, ID_CLIENT);
        return 0;
    case WM_CONTEXTMENU:                /* zwischen den Gruppen           */
        if (wp == hclient)
            GuiTrackPopupMenu(hwinmenu, 2, LOWORD(lp), HIWORD(lp), h);
        return 0;
    case WM_COMMAND:
        switch (wp) {
        case ID_NEU: cmd_neu(); return 0;
        case ID_OEFFNEN:
            gi = active_grp();
            if (gi >= 0 && GuiIsIconic(g[gi].h))
                GuiShowWindow(g[gi].h, SW_RESTORE);
            else if (gi >= 0 && sel_of(gi) >= 0)
                start(&IT(gi, g[gi].sel));
            return 0;
        case ID_EIGEN: cmd_eigen(); return 0;
        case ID_LOESCHEN: cmd_loeschen(); return 0;
        case ID_AUSF: if (!r_norun) cmd_ausf(); return 0;
        case ID_IMPORT: cmd_import(); return 0;
        case ID_STDGRP: cmd_stdgrp(); return 0;
        case ID_VERSCH: cmd_movecopy(0); return 0;
        case ID_KOPIE: cmd_movecopy(1); return 0;
        case ID_ENDE:                           /* mit Umschalt: nur die */
            if (r_noclose && GuiGetKeyState(VK_SHIFT) >= 0)
                return 0;
            if (GuiGetKeyState(VK_SHIFT) < 0) { /* Einstellungen sichern */
                save_settings();
                return 0;
            }
            GuiPostMessage(h, WM_CLOSE, 0, 0);
            return 0;
        case ID_AUTO:
        case ID_MINRUN:
        case ID_SAVE: {
            BYTE *o;
            if (wp == ID_SAVE && r_nosave)
                return 0;
            o = wp == ID_AUTO ? &o_auto : wp == ID_MINRUN ? &o_minrun : &o_save;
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
        case ID_HSUCHEN:
            GuiWinHelp(h, "ATDOSDE.HLP", HELP_PARTIALKEY, 0);
            return 0;
        case ID_HBENUTZ: GuiHelp(h, HLP_WINHELP); return 0;
        case ID_INFO:
            GuiAbout(h, "Programm-Manager",
                     "Doppelklick oder Eingabe startet ein Programm,\n"
                     "Datei/Neu legt Gruppen und Programme an.", 0);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (r_noclose)                          /* [Restrictions] NoClose */
            return 0;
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
    {                                   /* erster Start: Gruppen von     */
        short first;                    /* Windows aus PROGMAN.INI im    */
        GuiGetProfile(INI, "Gruppen", "1", "", line, sizeof(line)); /* WINDIR */
        first = !line[0];
        load();
        ren_ini();
        if (first) {
            scpy(tmp, windir, sizeof(tmp));
            scat(tmp, "\\PROGMAN.INI");
            scpy(line, tmp, sizeof(line));
            if (f_exists(line))
                imp_file(line);
        }
    }
    r_norun = restr("NoRun");
    r_noclose = restr("NoClose");
    r_nosave = restr("NoSaveSettings");
    r_nofile = restr("NoFileMenu");
    r_edit = restr("EditLevel");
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
        hsysf = GuiGetStockObject(SYSTEM_FONT);
        load_widths();
    }
    /* Symbole fuer den minimierten Zustand wie beim Programm-Manager von
       Windows 3.1: Gruppen als Fenster mit kleinen Programmsymbolen
       (Symbol 1 aus PROGMAN.EXE), der Rahmen mit Symbol 0 - vorher das leere
       Fenster IDI_APPLICATION (vom Nutzer gemeldet, 17.12.2026) */
    GuiRegisterClass("PROGRAMME", frameproc, 0, GuiGetStockObject(LTGRAY_BRUSH),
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
    GuiAppendMenu(m1, MF_STRING | (r_norun ? MF_GRAYED : 0), ID_AUSF, "&Ausf\xFChren...");
    GuiAppendMenu(m1, MF_STRING | (r_edit ? MF_GRAYED : 0), ID_IMPORT,
                  "&Windows-Gruppen \xFC" "bernehmen...");
    GuiAppendMenu(m1, MF_STRING | (r_edit ? MF_GRAYED : 0), ID_STDGRP,
                  "&Standardgruppen wiederherstellen");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING | (r_noclose ? MF_GRAYED : 0), ID_ENDE,
                  "Oberfl\xE4" "che &beenden...");
    hitem = GuiCreatePopupMenu();               /* Kontextmenues          */
    GuiAppendMenu(hitem, MF_STRING, ID_OEFFNEN, "\xD6&ffnen\tEingabetaste");
    GuiAppendMenu(hitem, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(hitem, MF_STRING, ID_VERSCH, "&Verschieben...\tF7");
    GuiAppendMenu(hitem, MF_STRING, ID_KOPIE, "&Kopieren...\tF8");
    GuiAppendMenu(hitem, MF_STRING, ID_LOESCHEN, "&L\xF6schen\tEntf");
    GuiAppendMenu(hitem, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(hitem, MF_STRING, ID_EIGEN, "&Eigenschaften...\tAlt+Eingabetaste");
    hfree = GuiCreatePopupMenu();
    GuiAppendMenu(hfree, MF_STRING, ID_NEU, "&Neu...");
    GuiAppendMenu(hfree, MF_STRING | (r_norun ? MF_GRAYED : 0), ID_AUSF, "&Ausf\xFChren...");
    if (r_edit >= 2) {                          /* [Restrictions] EditLevel */
        GuiEnableMenuItem(hitem, ID_VERSCH, MF_GRAYED);
        GuiEnableMenuItem(hitem, ID_KOPIE, MF_GRAYED);
        GuiEnableMenuItem(m1, ID_VERSCH, MF_GRAYED);
        GuiEnableMenuItem(m1, ID_KOPIE, MF_GRAYED);
    }
    hoptmenu = GuiCreatePopupMenu();
    GuiAppendMenu(hoptmenu, MF_STRING | (o_auto ? MF_CHECKED : 0), ID_AUTO, "&Automatisch anordnen");
    GuiAppendMenu(hoptmenu, MF_STRING | (o_minrun ? MF_CHECKED : 0), ID_MINRUN, "&Symbol nach Programmstart");
    GuiAppendMenu(hoptmenu, MF_STRING | (o_save && !r_nosave ? MF_CHECKED : 0) |
                  (r_nosave ? MF_GRAYED : 0), ID_SAVE,
                  "&Einstellungen beim Beenden speichern");
    hwinmenu = GuiCreatePopupMenu();
    GuiAppendMenu(hwinmenu, MF_STRING, ID_UEBER, "\xDC" "ber&lappend\tUmschalt+F5");
    GuiAppendMenu(hwinmenu, MF_STRING, ID_NEBEN, "&Nebeneinander\tUmschalt+F4");
    GuiAppendMenu(hwinmenu, MF_STRING, ID_ANORD, "&Symbole anordnen");
    m3 = GuiCreatePopupMenu();  
    GuiHelpMenu(m3, HLP_PROGMAN, 1);
    GuiAppendMenu(m3, MF_STRING, ID_HSUCHEN, "&Suchen...");
    GuiAppendMenu(m3, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m3, MF_STRING, ID_HBENUTZ, "&Hilfe benutzen");
    GuiAppendMenu(m3, MF_STRING | MF_GRAYED, ID_HLERN, "&Lernprogramm");
    GuiAppendMenu(m3, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m3, MF_STRING, ID_INFO, "Inf&o...");
    hfilemenu = m1;
    if (!r_nofile)                              /* [Restrictions] NoFileMenu */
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
        hframe = GuiCreateWindow(0, "PROGRAMME", "Programme",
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
        ico_check();
    }
    /* alles zeichnen, bevor der Autostart Programme laedt: GuiUpdateWindow
       meint wie UpdateWindow nur das Fenster selbst. Der Grund des MDI-
       Fensters kam sonst erst aus GuiRun - bis das Programm geladen war,
       stand der Rahmen leer da (vom Nutzer gemeldet, 30.12.2026) */
    GuiUpdateWindow(hframe);
    GuiUpdateWindow(hclient);
    for (i = 0; i < ng; i++)
        if (g[i].h)
            GuiUpdateWindow(g[i].h);
    hk_all();
    autostart();
    GuiRun();
    GuiTerm();
    DosExit(0);
}
