/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - DDE-Server "PROGMAN" wie der Programm-Manager von Windows
 * 3.1. Setup-Programme (Office 4.3, Excel 5, Word 6 ...) legen ueber ihn
 * ihre Programmgruppen an: WM_DDE_INITIATE an alle Fenster (Anwendung und
 * Thema "PROGMAN"), dann WM_DDE_EXECUTE mit Befehlen wie
 *   [CreateGroup(Microsoft Office)][ShowGroup(Microsoft Office,1)]
 *   [AddItem(C:\EXCEL\EXCEL.EXE,"Microsoft Excel",C:\EXCEL\EXCEL.EXE,0)]
 * und WM_DDE_REQUEST "PROGMAN" (Liste der Gruppen, je Zeile eine).
 *
 * Die Shell "Programme" (apps/task_progman.c) ist ein FX-Prozess und
 * kommt an Atome und globale Bloecke der Win16-Programme nicht heran -
 * deshalb antwortet GUI.EXE selbst: die Befehle aendern ATPROG.INI der
 * Shell (Format dort: [Gruppen] n=Name|x|y|cx|cy|zustand, [Gruppe n]
 * k=Titel|Befehl|Symboldatei|Nummer), danach bekommt die laufende Shell
 * PM_RELOAD und liest neu ein. Laeuft sie nicht, liest sie es beim Start.
 *
 * Protokoll und Befehle nach der Beschreibung der DDE-Schnittstelle des
 * Programm-Managers (Windows 3.1 SDK, Wine dlls/shell32/dde.c nur zum
 * Nachlesen der Befehlsnamen); eigener Code.
 */
#include "gui.h"

#define WM_DDE_INITIATE  0x03E0
#define WM_DDE_TERMINATE 0x03E1
#define WM_DDE_ACK       0x03E4
#define WM_DDE_DATA      0x03E5
#define WM_DDE_REQUEST   0x03E6
#define WM_DDE_EXECUTE   0x03E8
#define PM_RELOAD        0x0450         /* an die Shell: neu einlesen    */

#define NGRP    20                      /* wie task_progman.c            */
#define NITEM   50
#define NAMELEN 40                      /* Gruppenname mit 0             */

WORD  API GlobalAddAtom(LPCSTR s);
WORD  API GlobalGetAtomName(WORD a, LPSTR buf, short n);
WORD  API GlobalAlloc(WORD flags, DWORD size);
DWORD API GlobalLock(WORD h);
BOOL  API GlobalUnlock(WORD h);
short API GetPrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR def,
                                  LPSTR buf, short n, LPCSTR f);
BOOL  API WritePrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR val, LPCSTR f);
HWND  API FindWindow(LPCSTR cls, LPCSTR title);
HWND  API CreateWindow(LPCSTR cname, LPCSTR title, DWORD style, short x, short y,
                       short cx, short cy, HWND parent, HMENU menu, WORD hinst, LPVOID param);
BOOL  API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);

static const char __far k_ini[] = "ATPROG.INI";
static const char __far k_grps[] = "Gruppen";
static const char __far k_pm[] = "PROGMAN";

static HWND dd_srv;                     /* Fenster des Servers           */
static WORD dd_sel;                     /* Arbeitsbereich (DGROUP voll)  */
static short dd_cur = -1;               /* Gruppe der Befehle (0..)      */
static short dd_repl = -1;              /* ReplaceItem: Platz fuer AddItem */
static BYTE dd_chg;                     /* ATPROG.INI geaendert        */

/* Arbeitsbereich: Zeile (260), Abschnitt (24), Schluessel (8), Argumente
   (8 x 128), Hilfszeile (260) */
#define LINE   ((LPSTR)MKFP(dd_sel, 0))
#define SEC    ((LPSTR)MKFP(dd_sel, 260))
#define KEY    ((LPSTR)MKFP(dd_sel, 284))
#define ARG(i) ((LPSTR)MKFP(dd_sel, 292 + (i) * 128))
#define TMP    ((LPSTR)MKFP(dd_sel, 292 + 8 * 128))
#define TB     ((LPSTR)MKFP(dd_sel, 292 + 8 * 128 + 284))
#define ENT    ((LPSTR)MKFP(dd_sel, 292 + 8 * 128 + 308))
#define DD_SIZE (292 + 8 * 128 + 308 + 260)

static void numstr(LPSTR d, WORD v)
{
    char t[6];
    short n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *d++ = t[--n];
    *d = 0;
}
static WORD anum(LPCSTR s)
{
    WORD v = 0;
    while (*s == ' ') s++;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return v;
}
static void secname(short gi)
{
    fstrncpy(SEC, "Gruppe ", 24);
    numstr(SEC + 7, gi + 1);
}
static void keyname(short k) { numstr(KEY, k + 1); }

static short ini_get(LPCSTR sec, LPSTR buf)
{
    return GetPrivateProfileString(sec, KEY, "", buf, 260, k_ini);
}
static void ini_put(LPCSTR sec, LPCSTR val)
{
    WritePrivateProfileString(sec, KEY, val, k_ini);
    dd_chg = 1;
}

/* erstes Feld (bis |) einer Zeile gleich dem Namen? (ohne Gross/klein) */
static BYTE first_is(LPCSTR line, LPCSTR name)
{
    while (*name && *line && *line != '|') {
        char a = *line++, b = *name++;
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b)
            return 0;
    }
    return !*name && (!*line || *line == '|');
}

static short grp_count(void)
{
    short i;
    for (i = 0; i < NGRP; i++) {
        keyname(i);
        if (!ini_get(k_grps, LINE))
            break;
    }
    return i;
}
static short grp_find(LPCSTR name)
{
    short i, n = grp_count();
    for (i = 0; i < n; i++) {
        keyname(i);
        ini_get(k_grps, LINE);
        if (first_is(LINE, name))
            return i;
    }
    return -1;
}
static short item_count(short gi)
{
    short k;
    secname(gi);
    for (k = 0; k < NITEM; k++) {
        keyname(k);
        if (!ini_get(SEC, LINE))
            break;
    }
    return k;
}

/* Abschnitt [Gruppe from] nach [Gruppe to] (Eintraege 0..n-1) */
static void sec_copy(short from, short to)
{
    short k;
    for (k = 0; k < NITEM; k++) {
        secname(from);
        keyname(k);
        if (!ini_get(SEC, TMP))
            break;
        secname(to);
        WritePrivateProfileString(SEC, KEY, TMP, k_ini);
    }
    secname(to);
    for (; k < NITEM; k++) {                    /* Rest des Ziels leeren */
        keyname(k);
        WritePrivateProfileString(SEC, KEY, 0, k_ini);
    }
    dd_chg = 1;
}

/* Vorgaben der Shell, wenn es noch keine ATPROG.INI gibt - wie
   defaults() in apps/task_progman.c (dort aendern, hier nachziehen):
   sonst saehe die Shell nur die neue Gruppe und legte Hauptgruppe und
   Zubehoer nie an */
static const char __far *const __far dflt[] = {
    "Hauptgruppe|10|10|430|220|0",
    "Dateien|WINFILE.EXE||0", "Notizen|NOTEPAD.EXE||0",
    "Befehlszeile|CMD.EXE|PROGMAN.EXE|3", "DOS-Box|COMMAND.COM|PROGMAN.EXE|4",
    "Systemsteuerung|CONTROL.EXE||0",
    "Druck-Manager|PRINTMAN.EXE||0",
    "Ablage|CLIPBRD.EXE||0\0\0\0", 0,
    "Zubeh\xF6r|8|176|620|190|0\0\0\0\0",
    "Uhr|CLOCK.EXE||0\0\0", "Rechner|CALC.EXE||0\0\0\0",
    "Klangrecorder|SOUNDREC.EXE||0\0",
    "CD-Spieler|CDPLAYER.EXE||0", "Medienwiedergabe|MEDIA.EXE||0",
    "Filmplayer|PLAYER.EXE||0\0\0",
    "Kartei|CARDFILE.EXE||0\0\0", "Schreibprogramm|WRITE.EXE||0",
    "Paintbrush|PBRUSH.EXE||0",
    "Zeichentabelle|CHARMAP.EXE||0",
    "Terminal|TERMINAL.EXE||0", "Kalender|CALENDAR.EXE||0",
    "Nachrichten|POPUP.EXE||0",
    "Makrorecorder|RECORDER.EXE||0", "Objekt-Manager|PACKAGER.EXE||0\0", 0,
    "Verwaltung|40|140|530|205|1\0\0\0\0\0\0\0\0\0\0",
    "Festplatten-Manager|DISKMAN.EXE||0", "Ger\xE4te-Manager|DEVMGR.EXE||0",
    "CONFIG.SYS|CFGEDIT.EXE||0", "PIF-Editor|PIFEDIT.EXE||0",
    "Task-Manager|TASKMGR.EXE||0", "Diagnose|SYSINFO.EXE||0\0\0\0",
    "Registrierungs-Editor|REGEDIT.EXE||0", 0,
    "Autostart|110|250|300|110|1", 0,
    "Spiele|160|200|260|110|1", "Solit\xE4r|SOL.EXE||0\0\0",
    "Reversi|REVERSI.EXE||0", "Minesweeper|WINMINE.EXE||0", 0, 0
};
static void defaults(void)
{
    short i = 0, gi = 0, k;
    while (dflt[i]) {
        keyname(gi);
        fstrncpy(LINE, dflt[i++], 260);
        ini_put(k_grps, LINE);
        secname(gi);
        for (k = 0; dflt[i]; k++) {
            keyname(k);
            fstrncpy(LINE, dflt[i++], 260);
            ini_put(SEC, LINE);
        }
        i++;
        gi++;
    }
}

static void cmd_create(LPSTR name)
{
    short n;
    if (!*name)
        return;
    name[NAMELEN - 1] = 0;
    if (!grp_count())
        defaults();
    dd_cur = grp_find(name);
    if (dd_cur >= 0)
        return;
    n = grp_count();
    if (n >= NGRP)
        return;
    /* Lage gestaffelt, Zustand normal (wie die Shell beim Anlegen) */
    fstrncpy(LINE, name, NAMELEN);
    {
        LPSTR p = LINE + fstrlen(LINE);
        *p++ = '|'; numstr(p, 30 + n * 20); p += fstrlen(p);
        *p++ = '|'; numstr(p, 30 + n * 20); p += fstrlen(p);
        *p++ = '|'; numstr(p, 360); p += fstrlen(p);
        *p++ = '|'; numstr(p, 180); p += fstrlen(p);
        *p++ = '|'; *p++ = '0'; *p = 0;
    }
    keyname(n);
    ini_put(k_grps, LINE);
    dd_cur = n;
}

static void cmd_delgrp(LPCSTR name)
{
    short gi = grp_find(name), n = grp_count(), i;
    if (gi < 0)
        return;
    for (i = gi; i + 1 < n; i++) {              /* nachruecken           */
        keyname(i + 1);
        ini_get(k_grps, TMP);
        keyname(i);
        ini_put(k_grps, TMP);
        sec_copy(i + 1, i);
    }
    keyname(n - 1);
    WritePrivateProfileString(k_grps, KEY, 0, k_ini);
    secname(n - 1);
    WritePrivateProfileString(SEC, 0, 0, k_ini);
    dd_chg = 1;
    if (dd_cur == gi) dd_cur = -1;
    else if (dd_cur > gi) dd_cur--;
}

/* Eintrag k der aktuellen Gruppe loeschen, Rest rueckt nach */
static void item_del(short k)
{
    short n = item_count(dd_cur), i;
    secname(dd_cur);
    for (i = k; i + 1 < n; i++) {
        keyname(i + 1);
        GetPrivateProfileString(SEC, KEY, "", TMP, 260, k_ini);
        keyname(i);
        WritePrivateProfileString(SEC, KEY, TMP, k_ini);
    }
    keyname(n - 1);
    WritePrivateProfileString(SEC, KEY, 0, k_ini);
    dd_chg = 1;
}
static short item_find(LPCSTR title)
{
    short k, n;
    if (dd_cur < 0)
        return -1;
    n = item_count(dd_cur);
    secname(dd_cur);
    for (k = 0; k < n; k++) {
        keyname(k);
        ini_get(SEC, LINE);
        if (first_is(LINE, title))
            return k;
    }
    return -1;
}

/* Feld mit Grenze (wie struct item der Shell), | steht als 01h (put_fld dort) */
static LPSTR put_field(LPSTR p, LPCSTR s, short max)
{
    short i;
    for (i = 0; s[i] && i < max - 1; i++)
        *p++ = s[i] == '|' ? 1 : s[i];
    return p;
}

static void cmd_additem(short na)
{
    LPCSTR cmd = ARG(0), title = ARG(1), icon = ARG(2);
    LPSTR p;
    short n, k;
    if (dd_cur < 0 || !*cmd)
        return;
    if (na < 2 || !*title) {                    /* Titel: Dateiname     */
        LPCSTR b = cmd, q;
        char e = ' ';
        if (*b == '"')                          /* "C:\X Y\PROG.EXE"     */
            e = *b++;
        for (q = b; *q && *q != e; q++)
            if (*q == '\\' || *q == ':') b = q + 1;
        for (k = 0; b[k] && b[k] != '.' && b[k] != e && k < 23; k++)
            TB[k] = b[k];
        TB[k] = 0;
        title = TB;
    }
    p = put_field(ENT, title, 40);   /* nicht LINE: item_count liest dorthin */
    *p++ = '|';
    p = put_field(p, cmd, 72);
    *p++ = '|';
    p = put_field(p, na > 2 ? icon : "", 40);
    *p++ = '|';
    numstr(p, na > 3 ? anum(ARG(3)) : 0);
    if (na > 6 && *ARG(6)) {                    /* DefDir (xPos, yPos    */
        while (*p) p++;                         /* davor uebergangen)    */
        *p++ = '|';
        p = put_field(p, ARG(6), 48);
        *p = 0;
    }
    n = item_count(dd_cur);
    if (dd_repl >= 0 && dd_repl <= n) {         /* ReplaceItem: an den  */
        for (k = n; k > dd_repl; k--) {        /* alten Platz          */
            keyname(k - 1);
            ini_get(SEC, TMP);
            keyname(k);
            ini_put(SEC, TMP);
        }
        n = dd_repl;
    } else if (n >= NITEM)
        return;
    dd_repl = -1;
    secname(dd_cur);
    keyname(n);
    ini_put(SEC, ENT);
}

/* ein Befehl "[Name(a,b,...)]": Name nach ARG(7), Argumente nach ARG(0..)
   -> Zahl der Argumente oder -1 */
static short parse(LPCSTR FAR *pp)
{
    LPCSTR p = *pp;
    short na = 0, n;
    while (*p && *p != '[') p++;
    if (!*p)
        return -1;
    p++;
    for (n = 0; *p && *p != '(' && *p != ']' && n < 127; p++)
        if (*p != ' ') ARG(7)[n++] = *p;
    ARG(7)[n] = 0;
    if (*p == '(') {
        p++;
        while (*p && *p != ')' && na < 7) {
            BYTE q = 0;
            while (*p == ' ') p++;
            n = 0;
            while (*p && (q || (*p != ',' && *p != ')'))) {
                if (*p == '"') q = (BYTE)!q;
                else if (n < 127) ARG(na)[n++] = *p;
                p++;
            }
            while (n && ARG(na)[n - 1] == ' ') n--;
            ARG(na)[n] = 0;
            na++;
            if (*p == ',') p++;
        }
        while (*p && *p != ']') p++;
    }
    if (*p == ']') p++;
    *pp = p;
    return na;
}

static BYTE is(LPCSTR a, const char *b)
{
    while (*a && *b) {
        char x = *a++, y = *b++;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y) return 0;
    }
    return !*a && !*b;
}

static BYTE execute(LPCSTR p)
{
    short na;
    BYTE ok = 1;
    while ((na = parse(&p)) >= 0) {
        LPCSTR c = ARG(7);
        if (w16_trace) glogs("DDE PROGMAN: ", c);
        if (is(c, "CREATEGROUP"))
            cmd_create(ARG(0));
        else if (is(c, "SHOWGROUP")) {
            short gi;
            ARG(0)[NAMELEN - 1] = 0;
            gi = grp_find(ARG(0));
            if (gi >= 0) dd_cur = gi;
        } else if (is(c, "DELETEGROUP"))
            ARG(0)[NAMELEN - 1] = 0, cmd_delgrp(ARG(0));
        else if (is(c, "ADDITEM"))
            cmd_additem(na);
        else if (is(c, "REPLACEITEM") || is(c, "DELETEITEM")) {
            short k;
            ARG(0)[39] = 0;                     /* so lang ist ein Titel */
            k = item_find(ARG(0));
            if (k >= 0) {
                item_del(k);
                if (is(c, "REPLACEITEM")) dd_repl = k;
            }
        } else if (is(c, "RELOAD") || is(c, "EXITPROGMAN"))
            ;                                   /* nichts zu tun         */
        else
            ok = 0;
    }
    return ok;
}

static void notify_shell(void)
{
    HWND h;
    if (!dd_chg)
        return;
    dd_chg = 0;
    h = FindWindow("Programme", 0);
    if (h)
        PostMessage(h, PM_RELOAD, 0, 0);
}

/* Liste der Gruppen (WM_DDE_REQUEST "PROGMAN") als DDEDATA */
static WORD group_list(void)
{
    short i, n;
    WORD len = 4, hd;
    LPSTR d;
    /* noch keine ATPROG.INI: Vorgaben der Shell anlegen und melden -
       der Programm-Manager hat immer Gruppen; bei leerer Liste gibt das
       CorelDRAW-5-Setup auf ("Could not start communication with
       Program Manager") */
    if (!grp_count()) {
        defaults();
        dd_chg = 1;
    }
    n = grp_count();
    for (i = 0; i < n; i++) {
        keyname(i);
        ini_get(k_grps, LINE);
        { LPSTR b = LINE; while (*b && *b != '|') b++; len += (WORD)(b - LINE) + 2; }
    }
    hd = GlobalAlloc(0x2002, len + 1);          /* MOVEABLE | DDESHARE   */
    if (!hd)
        return 0;
    d = (LPSTR)GlobalLock(hd);
    *(WORD FAR *)d = 0x3000;                    /* fResponse | fRelease  */
    *(WORD FAR *)(d + 2) = 1;                   /* CF_TEXT               */
    d += 4;
    for (i = 0; i < n; i++) {
        LPSTR b;
        keyname(i);
        ini_get(k_grps, LINE);
        for (b = LINE; *b && *b != '|'; )
            *d++ = *b++;
        *d++ = '\r'; *d++ = '\n';
    }
    *d = 0;
    GlobalUnlock(hd);
    return hd;
}

/* ---- Kunde: ein Dokument an das laufende Programm geben (ShellExecute,
   Programm-Manager), wie SHELL.DLL ueber shell\open\ddeexec: INITIATE,
   EXECUTE "[open(...)]", auf das ACK hin TERMINATE. Ohne Warten - Excel
   bestaetigt erst, wenn seine Rueckfrage beantwortet ist; den Rest
   erledigt die Fensterprozedur. Je Auftrag ein Fenster der Klasse
   #DDEPROG (nicht dd_srv) ---- */
BOOL  API DestroyWindow(HWND h);
BOOL  API BringWindowToTop(HWND h);
WORD  API GlobalFree(WORD h);
WORD  API GlobalDeleteAtom(WORD a);
static HWND dd_ini, dd_peer;            /* INITIATE laeuft / Gegenstelle */

static LONG cli_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (m == WM_DDE_ACK && dd_ini == h) {       /* Antwort auf INITIATE  */
        if (LOWORD(lp)) GlobalDeleteAtom(LOWORD(lp));
        if (HIWORD(lp)) GlobalDeleteAtom(HIWORD(lp));
        if (!dd_peer)
            dd_peer = wp;
        else                                    /* nur der erste zaehlt  */
            PostMessage(wp, WM_DDE_TERMINATE, h, 0);
        return 0;
    }
    if (m == WM_DDE_ACK) {                      /* Befehl ausgefuehrt    */
        if (HIWORD(lp)) GlobalFree(HIWORD(lp));
        if (!PostMessage(wp, WM_DDE_TERMINATE, h, 0))
            DestroyWindow(h);
        return 0;
    }
    if (m == WM_DDE_TERMINATE) {
        if (dd_ini != h)
            DestroyWindow(h);
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}

/* Hauptfenster des Programms nach vorn (dd_peer selbst ist meist ein
   unsichtbares Fenster), verkleinert: wieder oeffnen */
BOOL  API IsIconic(HWND h);
BOOL  API ShowWindow(HWND h, short cmd);
HWND  API GetLastActivePopup(HWND h);
static void to_front(HWND h)
{
    struct wnd FAR *w = wptr(h);
    short i;
    int t = w ? w->task : -1;
    for (i = 0; i < ww_top && t >= 0; i++)
        if (ww[i].used && ww[i].task == t && ww[i].visible && !ww[i].owner &&
            !(ww[i].style & 0x40000000UL)) {
            h = HW(i);
            if (IsIconic(h))
                ShowWindow(h, 9);               /* SW_RESTORE            */
            BringWindowToTop(GetLastActivePopup(h));
            break;
        }
}

/* cmd an den Server app|topic: 1 = abgeschickt, 0 = keiner da */
int dde_exec(LPCSTR app, LPCSTR topic, LPCSTR cmd)
{
    WORD aa, at, hc = 0, n = fstrlen(cmd) + 1;
    HWND h;
    short i;
    struct wnd FAR *w;
    if (dd_ini || cur_task < 0)
        return 0;
    h = CreateWindow("#DDEPROG", "", 0x80000000UL, 0, 0, 0, 0, 0, 0, 0, 0);
    if ((w = wptr(h)) == 0)
        return 0;
    w->task = -1;                               /* gehoert der GUI       */
    aa = GlobalAddAtom(app);
    at = GlobalAddAtom(topic);
    dd_ini = h;
    dd_peer = 0;
    /* nur Win16-Programme: die eigenen (FX) kennen keine Atome, und der
       Aufrufer steckt gerade selbst in einem Aufruf */
    for (i = 0; i < ww_top && !dd_peer; i++)
        if (ww[i].used && !(ww[i].style & 0x40000000UL) && !ww[i].internal &&
            ww[i].task >= 0 && !px_is(ww[i].task))
            send_msg(HW(i), WM_DDE_INITIATE, h, MAKELONG(aa, at));
    if (!dd_peer)
        ddeml_initiate(h, MAKELONG(aa, at));
    dd_ini = 0;
    GlobalDeleteAtom(aa);
    GlobalDeleteAtom(at);
    if (dd_peer && (hc = GlobalAlloc(0x2002, n)) != 0) {
        fstrncpy((LPSTR)GlobalLock(hc), cmd, n);
        GlobalUnlock(hc);
        if (PostMessage(dd_peer, WM_DDE_EXECUTE, h, MAKELONG(0, hc))) {
            to_front(dd_peer);
            return 1;
        }
        GlobalFree(hc);
    }
    DestroyWindow(h);
    return 0;
}

LONG WPROC ddeprog_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (h != dd_srv)
        return cli_proc(h, m, wp, lp);
    switch (m) {
    case WM_DDE_EXECUTE: {
        WORD hc = HIWORD(lp);
        LPCSTR p = (LPCSTR)GlobalLock(hc);
        BYTE ok = p ? execute(p) : 0;
        GlobalUnlock(hc);
        notify_shell();
        PostMessage(wp, WM_DDE_ACK, h, MAKELONG(ok ? 0x8000 : 0, hc));
        return 0;
    }
    case WM_DDE_REQUEST: {
        WORD a = HIWORD(lp), hd = 0;
        GlobalGetAtomName(a, TMP, 32);
        if (LOWORD(lp) == 1 && (is(TMP, "PROGMAN") || is(TMP, "Groups")))
            hd = group_list();
        if (hd)
            PostMessage(wp, WM_DDE_DATA, h, MAKELONG(hd, a));
        else
            PostMessage(wp, WM_DDE_ACK, h, MAKELONG(0, a));
        return 0;
    }
    case WM_DDE_TERMINATE:
        notify_shell();
        dd_cur = -1;
        dd_repl = -1;
        PostMessage(wp, WM_DDE_TERMINATE, h, 0);
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}

/* WM_DDE_INITIATE an alle (SendMessage HWND_BROADCAST, user.c): bei
   Anwendung "PROGMAN" (oder leer) und Thema "PROGMAN" (oder leer) mit
   WM_DDE_ACK antworten - nicht, wenn ein echter Programm-Manager
   (Klasse "Progman") laeuft */
void ddeprog_initiate(HWND client, DWORD lp)
{
    WORD aa = LOWORD(lp), at = HIWORD(lp);
    struct wnd FAR *w;
    if (FindWindow("Progman", 0))
        return;
    if (!dd_sel && (dd_sel = seg_new(DD_SIZE)) == 0)
        return;
    if (aa) {
        GlobalGetAtomName(aa, TMP, 32);
        if (!is(TMP, "PROGMAN"))
            return;
    }
    if (at) {
        GlobalGetAtomName(at, TMP, 32);
        if (!is(TMP, "PROGMAN"))
            return;
    }
    if (!dd_srv || !wptr(dd_srv)) {
        dd_srv = CreateWindow("#DDEPROG", "", 0x80000000UL, 0, 0, 0, 0, 0, 0, 0, 0);
        w = wptr(dd_srv);
        if (!w) {
            dd_srv = 0;
            return;
        }
        w->task = -1;                           /* gehoert der GUI       */
    }
    dd_cur = -1;
    dd_repl = -1;
    send_msg(client, 0x03E4, dd_srv,            /* WM_DDE_ACK            */
             MAKELONG(GlobalAddAtom(k_pm), GlobalAddAtom(k_pm)));
}
