/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WINFILE - Dateiverwaltung der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Vorbild ist der Datei-Manager (WINFILE) von Microsoft, dessen Quelltext
 * unter MIT-Lizenz steht (github.com/microsoft/winfile, Copyright (c)
 * Microsoft Corporation), und die erweiterte Fassung von H. Schinagl
 * (schinagl.priv.at/nt/winfile). Uebernommen sind Aufbau, Menues (Texte
 * nach lang/res_de-DE.rc), Tastenbelegung und Verhalten (Ziehen und
 * Ablegen: Strg kopiert, Alt/Umschalt verschiebt, sonst gleiches Laufwerk
 * verschieben, anderes kopieren; Strg+/ alles auswaehlen, Strg+\ nichts;
 * Ruecktaste zum Elternordner; natuerliche Sortierung, Gehe zu, Strg+K).
 * Der Code ist eigen, geschrieben fuer die 16-Bit-Oberflaeche von AT-DOS.
 *
 * Rahmen mit Laufwerksleiste und Statuszeile, darin Verzeichnisfenster
 * (MDI): Ordnerbaum links, Inhalt rechts (eigene Liste mit Symbolen,
 * Spalten, Mehrfachauswahl), verschiebbare Teilung; Suchergebnisse als
 * eigene Fenster. Lange Namen (FX_FLAG_LONGNAMES); Namen kommen OEM vom
 * FAPI und werden fuer die Anzeige nach ANSI umgerechnet.
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"
#include "mnt.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "../include/thumb.h"

/* ---- Groessen ------------------------------------------------------------- */
#define NNODE   600             /* Ordner im Baum je Fenster            */
#define TPOOL   8000
#define NENT    700             /* Eintraege der Liste je Fenster       */
#define DPOOL   20000
#define MAXLEV  24
#define NWIN    8
#define IND     16              /* Einrueckung je Ebene im Baum         */
#define DBW     38              /* Breite eines Laufwerksknopfs         */
#define SPW     5               /* Breite der Teilung                   */
#define ICW     20              /* Symbolspalte der Liste               */
#define PVH     (TH_H + 21 + th)        /* Hoehe der Filmvorschau       */
#define PV_TIMER 77
#define VK_MENU 0x12

struct tnode { WORD off; BYTE lev, fl; };
struct ent { WORD off; BYTE attr, sel; DWORD size; WORD date, time; };
#define TN_OFF  0
#define TP_OFF  (TN_OFF + NNODE * sizeof(struct tnode))
#define DE_OFF  (TP_OFF + TPOOL)
#define DP_OFF  (DE_OFF + NENT * sizeof(struct ent))
#define SEGSZ   (DP_OFF + DPOOL)
#define UPDIR   0xFF                    /* attr des Eintrags ".."       */

#define TF_OPEN 1                       /* Kinder stehen dahinter       */
#define TF_LAST 2                       /* letztes Kind seiner Ebene    */
#define TF_NONE 4                       /* gelesen: keine Unterordner   */
#define TF_SUB  8                       /* hat Unterordner (geprueft)   */
#define TF_PROBED 16

/* ---- Befehle ------------------------------------------------------------- */
enum {
    ID_CLIENT = 1, ID_BAUM = 12, ID_LISTE = 13, ID_VORSCHAU = 14,
    IDM_OPEN = 100, IDM_EDIT, IDM_MOVE, IDM_COPY, IDM_CLIPCOPY, IDM_CLIPCUT,
    IDM_PASTE, IDM_DELETE, IDM_RENAME, IDM_ATTRIBS, IDM_RUN, IDM_ASSOC,
    IDM_MAKEDIR, IDM_SEARCH, IDM_SELECT, IDM_CMDSHELL, IDM_GOTO, IDM_EXIT,
    IDM_DISKCOPY = 130, IDM_LABEL, IDM_FORMAT, IDM_DRIVES,
    IDM_EXPONE = 140, IDM_EXPSUB, IDM_EXPALL, IDM_COLLAPSE, IDM_PLUSES,
    IDM_BOTH = 150, IDM_TREEONLY, IDM_DIRONLY, IDM_SPLIT,
    IDM_VNAME, IDM_VDETAILS, IDM_VOTHER,
    IDM_BYNAME, IDM_BYTYPE, IDM_BYSIZE, IDM_BYDATE, IDM_BYFDATE, IDM_INCLUDE,
    IDM_CONFIRM = 170, IDM_DRIVEBAR, IDM_STATUSBAR, IDM_MINONRUN, IDM_SAVESET,
    IDM_SAVENOW, IDM_PREVIEW,
    IDM_NEWWIN = 180, IDM_CASCADE, IDM_TILEH, IDM_TILE, IDM_ARRANGE, IDM_REFRESH,
    IDM_CLOSEWIN,
    IDM_ABOUT = 190, IDM_SELALL, IDM_DESELALL,
    ID_FIRST = 500
};

/* ---- Einstellungen (ATFILE.INI im Windows-Verzeichnis der GUI) ---------- */
static short vmode = 1;                 /* 0 Name, 1 alle, 2 bestimmte   */
static WORD vflags = 15;                /* 1 Groesse 2 Datum 4 Zeit 8 Attr */
static short sortby;                    /* 0 Name 1 Typ 2 Groesse 3 Datum 4 Datum vorw. */
static char incl[16] = "*.*";           /* ANSI, wie eingegeben */
static char inclo[16] = "*.*";          /* dasselbe OEM, fuer match() */
static WORD iflags = 15;                /* 1 Ordner 2 Programme 4 Dokumente 8 andere 16 versteckte */
static WORD conf = 31;                  /* 1 Datei 2 Ordner loeschen 4 ersetzen 8 Maus 16 Datentraeger */
static short pvon = 1;                  /* Filmvorschau              */
static short dbar = 1, sbar = 1, minrun, saveset = 1, pluses;
static const char ini[] = "ATFILE.INI";

static void fmt_kill(WORD t)            /* FORMAT abbrechen, samt Kindern (steht vor #define kind) */
{
    struct fapi_proc q;
    WORD c;
    for (c = 0; !FAPI_FAILED(DosProc(PROC_INFO, c, &q)); c++)
        if (q.state && q.parent == t && c != t && q.kind != 3)
            fmt_kill(c);
    DosProc(PROC_KILL, t, &q);
}

/* ---- Verzeichnisfenster ----------------------------------------------------- */
struct dw {
    HWND h, x_ht, x_hl, x_hp, x_lastf;
    short x_film;                               /* Filme in der Liste    */
    WORD seg;
    struct tnode __far *x_tn;
    char __far *x_tp;
    struct ent __far *x_de;
    char __far *x_dp;
    WORD x_ntn, x_ntp, x_tsel, x_ttop;
    WORD x_nent, x_npool, x_lcur, x_lanch, x_ltop;
    short x_tvis, x_lrows, x_lcols;
    short x_split, x_drag, x_view, x_kind;      /* kind 1 = Suchergebnis */
    short x_dropi;                              /* Ziel beim Ziehen      */
    short x_ratio;                              /* Teilung in 1/64 der Breite */
    char x_cwd[FAPI_PATHLEN];                   /* OEM                   */
    char x_fs[12];                              /* Dateisystem, OEM; leer = keins */
};
static struct dw dws[NWIN];
static struct dw *W;
static short newslot = -1;
#define tn (W->x_tn)
#define tpool (W->x_tp)
#define de (W->x_de)
#define dpool (W->x_dp)
#define ntn (W->x_ntn)
#define ntp (W->x_ntp)
#define tsel (W->x_tsel)
#define ttop (W->x_ttop)
#define tvis (W->x_tvis)
#define nent (W->x_nent)
#define npool (W->x_npool)
#define lcur (W->x_lcur)
#define lanch (W->x_lanch)
#define ltop (W->x_ltop)
#define lrows (W->x_lrows)
#define lcols (W->x_lcols)
#define split (W->x_split)
#define drag (W->x_drag)
#define view (W->x_view)
#define kind (W->x_kind)
#define cwd (W->x_cwd)
#define fsys (W->x_fs)
#define htree (W->x_ht)
#define hlist (W->x_hl)
#define hprev (W->x_hp)
#define films (W->x_film)
#define lastf (W->x_lastf)
#define TNAME(i) (tpool + tn[i].off)
#define DNAME(i) (dpool + de[i].off)

static HWND hmain, hclient;
static HMENU hmenu, hwin, ctxmenu;
static short dbh = 30, sbh = 20;        /* Hoehe Laufwerks-/Statusleiste */
static short rh = 18, th = 16, cw = 8;  /* Zeile, Schrift, Zeichenbreite */
static HPEN tpen;
static HBRUSH ybrush, bbrush, hbrush;
static char path[FAPI_PATHLEN], path2[FAPI_PATHLEN], tmpn[FAPI_PATHLEN];
static char line[320], an[320];
static struct fapi_dirent e;
static struct fapi_finfo fi;
static WORD op_err, op_n;
static WORD op_skip;                            /* nicht ersetzt ("Nein")  */
static short op_stop;                           /* Abbrechen gewaehlt     */
static WORD op_mnt;                             /* eingehaengt, blieb    */
static short drv[26], ndrv;
static BYTE dkind[26];                  /* 0 Diskette 1 Platte 2 CD 3 Netz 4 Wechsel */
static BYTE tpl[1400];                  /* Dialogvorlagen                */

/* Zwischenablage der Dateien: Pfade (OEM) hintereinander */
static WORD clipseg, cliplen;
static short clipcut;

/* Ziehen und Ablegen */
static short dragging, dfrom_tree, bx, by, bdown;
static struct dw *dsrc, *dtw;           /* Quelle, Zielfenster (Markierung) */
static short drvmark = -1;              /* markiertes Laufwerk der Leiste */

static void new_window(const char *dir);

/* ---- Hilfen ------------------------------------------------------------- */
static void fcpy(char *d, const char __far *s, WORD n)
{
    while (--n && *s)
        *d++ = *s++;
    *d = 0;
}
static WORD fslen(const char __far *s)
{
    WORD n = 0;
    while (s[n]) n++;
    return n;
}
static void two(char *d, WORD v)
{
    d[0] = (char)('0' + v / 10 % 10);
    d[1] = (char)('0' + v % 10);
}
/* Zahl mit Punkten (deutsch), ohne 32-Bit-Division */
static void fmtnum(char *d, DWORD v)
{
    static const DWORD p10[] = { 1000000000UL, 100000000UL, 10000000UL, 1000000UL,
                                 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    short i, any = 0, k = 0;
    if (v == 0xFFFFFFFFUL) {                    /* mehr sagt der Eintrag nicht */
        scopy(d, "> 4 GB", 8);
        return;
    }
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
static WORD atou(const char *s)
{
    WORD v = 0;
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    return v;
}
static char *utoa_(char *d, WORD v)
{
    char b[8];
    short n = 0;
    do b[n++] = (char)('0' + v % 10); while ((v /= 10) != 0);
    while (n) *d++ = b[--n];
    *d = 0;
    return d;
}

/* natuerlicher Vergleich ohne Gross/klein: Ziffernfolgen als Zahl
   (wie die Fassung von Schinagl: ordner3 vor ordner29) */
static int ncmp(const char __far *x, const char __far *y)
{
    while (*x && *y) {
        if (*x >= '0' && *x <= '9' && *y >= '0' && *y <= '9') {
            const char __far *a = x, __far *b = y;
            short la, lb, d = 0;
            while (*a == '0') a++;
            while (*b == '0') b++;
            for (la = 0; a[la] >= '0' && a[la] <= '9'; la++) ;
            for (lb = 0; b[lb] >= '0' && b[lb] <= '9'; lb++) ;
            if (la != lb)
                return la - lb;
            for (; la; la--, a++, b++)
                if (*a != *b && !d)
                    d = *a - *b;
            if (d)
                return d;
            x = a;
            y = b;
            continue;
        }
        if (up(*x) != up(*y))
            break;
        x++, y++;
    }
    return (int)(BYTE)up(*x) - (int)(BYTE)up(*y);
}
static int eqi(const char *a, const char *b)
{
    while (*a && up(*a) == up(*b))
        a++, b++;
    return !*a && !*b;
}
static const char __far *fext(const char __far *n)
{
    const char __far *x = n, __far *d = 0;
    for (; *x; x++)
        if (*x == '.')
            d = x + 1;
        else if (*x == '\\')
            d = 0;
    return d ? d : x;
}
/* Endung von n in der Liste "EXE COM ..." */
static short ext_is(const char *n, const char *list)
{
    const char __far *x = fext(n);
    if (!*x)
        return 0;
    while (*list) {
        const char __far *a = x;
        const char *b = list;
        while (*a && *b && *b != ' ' && up(*a) == *b)
            a++, b++;
        if (!*a && (!*b || *b == ' '))
            return 1;
        while (*list && *list != ' ')
            list++;
        while (*list == ' ')
            list++;
    }
    return 0;
}
static const char progs[] = "EXE COM BAT CMD PIF";
static const char docs[] = "TXT INI CFG LOG MAC C H ASM INC BAS PAS MD LST ME DOC SYS WRI WAV MID RMI AVI MP3 MP2 MPA M4A M4B MP4 AAC FLAC FLA OGG OGA OPUS OPU AIF AIFF AIFC WMA MPG MPEG MPE M1V DIVX MOV M4V MKV WEBM QT 3GP F4V MKA FLV TS M2TS MTS WMV ASF OGV OGM VOB M2V RM RMVB RA MXF APE MPC CRD CLP TRM CAL REC HLP";

/* Zuordnung: WIN.INI [Extensions] (Programm ^.ext), sonst eingebaut */
static int assoc(const char *file, char *cmd, WORD n)
{
    const char __far *x = fext(file);
    char ext[8], buf[100];
    short k = 0;
    while (*x && k < 7)
        ext[k++] = up(*x++);
    ext[k] = 0;
    if (!k)
        return 0;
    if (GuiGetProfile("WIN.INI", "Extensions", ext, "", buf, sizeof(buf)) > 0 && buf[0]) {
        char *p = buf;
        k = 0;
        while (*p && *p != ' ' && *p != '^' && k < (short)n - 1)
            cmd[k++] = *p++;
        cmd[k] = 0;
        return 1;
    }
    if (ext_is(file, docs)) {
        scopy(cmd, ext_is(file, "WAV MID RMI MP3 MP2 MPA M4A M4B MP4 AAC FLAC FLA OGG OGA OPUS OPU AIF AIFF AIFC WMA "
                                "MPG MPEG MPE M1V AVI DIVX MOV M4V MKV WEBM QT 3GP F4V MKA "
                                "FLV TS M2TS MTS WMV ASF OGV OGM VOB M2V RM RMVB RA MXF APE MPC") ? "PLAYER.EXE" :
                   ext_is(file, "CRD") ? "CARDFILE.EXE" :
                   ext_is(file, "CLP") ? "CLIPBRD.EXE" :
                   ext_is(file, "TRM") ? "TERMINAL.EXE" :
                   ext_is(file, "CAL") ? "CALENDAR.EXE" :
                   ext_is(file, "REC") ? "RECORDER.EXE" :
                   ext_is(file, "WRI") ? "WRITE.EXE" :
                   ext_is(file, "HLP") ? "WINHELP.EXE" : "NOTEPAD.EXE", n);
        return 1;
    }
    return 0;
}

static void busy(int on)
{
    GuiSetCursor(GuiLoadCursor(on ? IDC_WAIT : IDC_ARROW));
    GuiFlush();
}
static short msg(const char *t, WORD type)
{
    return GuiMessageBox(hmain, t, "Dateien", type);
}
static void err(const char *t)
{
    msg(t, MB_OK | MB_ICONEXCLAMATION);
}

/* ---- Fenster finden ------------------------------------------------------- */
static struct dw *wof(HWND h)
{
    short k;
    for (k = 0; k < NWIN; k++)
        if (dws[k].h && (dws[k].h == h || dws[k].x_ht == h || dws[k].x_hl == h))
            return &dws[k];
    return 0;
}
static HWND active(void)
{
    return hclient ? (HWND)GuiSendMessage(hclient, WM_MDIGETACTIVE, 0, 0) : 0;
}
/* aktives Verzeichnisfenster nach W, 0 = keins */
static int act(void)
{
    W = wof(active());
    return W != 0;
}

/* ---- Statuszeile (im Rahmen gezeichnet) ----------------------------------- */
static void status_inval(void)
{
    RECT r;
    if (!sbar)
        return;
    GuiGetClientRect(hmain, &r);
    r.top = r.bottom - sbh;
    GuiInvalidateRect(hmain, &r, 1);
}
/* KB anhaengen, ab 10 Mio. in MB (grosse Platten: sonst zu breit) */
static void add_kb(char *l, DWORD kb)
{
    short mb = kb >= 10000000UL;
    fmtnum(l + slen(l), mb ? kb >> 10 : kb);
    scat(l, mb ? " MB" : " KB", 100);
}
static void status_text(char *l, char *rt)
{
    static DWORD fr[2];
    static struct fapi_fsinfo fs;
    DWORD sum = 0;
    WORD i, n = 0;
    short d, sel;
    l[0] = rt[0] = 0;
    if (!act())
        return;
    d = up(cwd[0]) - 'A';
    if (!FAPI_FAILED(DosFreeSpaceKB(d, fr))) {
        l[0] = up(cwd[0]); l[1] = ':'; l[2] = ' '; l[3] = 0;
        add_kb(l, fr[1]);
        /* CD-Laufwerke am IDE melden keine Groesse (FFFFFFFFh) */
        if (!FAPI_FAILED(DosQFSInfo(d, &fs)) && fs.sectors && fs.sectors != 0xFFFFFFFFUL) {
            DWORD kb = fs.bsize == 2048 ? fs.sectors << 1 : fs.sectors >> 1;
            scat(l, " von ", 100);
            add_kb(l, kb);
        }
        scat(l, " frei", 100);
    }
    sel = GuiGetFocus() != htree;
    if (sel) {                                  /* Auswahl der Liste     */
        for (i = 0; i < nent; i++)
            if (de[i].sel && de[i].attr != UPDIR) { n++; sum = de[i].size > ~sum ? 0xFFFFFFFFUL : sum + de[i].size; }
        if (!n)
            sel = 0;
    }
    if (!sel) {
        for (i = 0; i < nent; i++)
            if (de[i].attr != UPDIR) { n++; sum = de[i].size > ~sum ? 0xFFFFFFFFUL : sum + de[i].size; }
        scopy(rt, "Insgesamt ", 100);
    }
    utoa_(rt + slen(rt), n);
    scat(rt, " Datei(en) (", 100);
    if (sum == 0xFFFFFFFFUL)
        scat(rt, "> 4 GB)", 100);
    else if (sum >= 10240UL) {
        fmtnum(rt + slen(rt), (sum + 1023) >> 10);
        scat(rt, " KB)", 100);
    } else {
        fmtnum(rt + slen(rt), sum);
        scat(rt, " Byte)", 100);
    }
    if (sel)
        scat(rt, " ausgew\xE4hlt", 100);
}

/* ---- Inhalt des Ordners (Liste) ------------------------------------------ */
static int ent_ok(void)
{
    if (e.name[0] == '.' && (!e.name[1] || (e.name[1] == '.' && !e.name[2])))
        return 0;
    if ((e.attr & 0x06) && !(iflags & 16))
        return 0;
    if (e.attr & 0x08)                          /* Bezeichnung           */
        return 0;
    if (e.attr & 0x10)
        return (iflags & 1) != 0;
    if (!match(e.name, inclo))
        return 0;
    if (ext_is(e.name, progs))
        return (iflags & 2) != 0;
    if (assoc(e.name, tmpn, sizeof(tmpn)))
        return (iflags & 4) != 0;
    return (iflags & 8) != 0;
}
static int ent_add(const char *name)
{
    WORD n = slen(name) + 1, k;
    if (nent >= NENT || npool + n > DPOOL)
        return 0;
    de[nent].off = npool;
    for (k = 0; k < n; k++)
        dpool[npool + k] = name[k];
    npool += n;
    de[nent].attr = e.attr;
    de[nent].sel = 0;
    de[nent].size = e.size;
    de[nent].date = e.date;
    de[nent].time = e.time;
    nent++;
    return 1;
}
static int ecmp(WORD a, WORD b)
{
    struct ent __far *x = &de[a], __far *y = &de[b];
    int r;
    if (x->attr == UPDIR) return -1;            /* ".." immer vorn       */
    if (y->attr == UPDIR) return 1;
    if ((x->attr ^ y->attr) & 0x10)             /* Ordner zuerst         */
        return (x->attr & 0x10) ? -1 : 1;
    switch (sortby) {
    case 1:
        r = ncmp(fext(DNAME(a)), fext(DNAME(b)));
        if (r) return r;
        break;
    case 2:
        if (x->size != y->size) return x->size > y->size ? -1 : 1;
        break;
    case 3:
    case 4:
        if (x->date != y->date || x->time != y->time) {
            r = x->date != y->date ? (x->date > y->date ? -1 : 1)
                                   : (x->time > y->time ? -1 : 1);
            return sortby == 3 ? r : -r;
        }
        break;
    }
    return ncmp(DNAME(a), DNAME(b));
}
static void eswap(WORD a, WORD b)
{
    BYTE __far *p = (BYTE __far *)&de[a], __far *q = (BYTE __far *)&de[b];
    WORD k;
    for (k = 0; k < sizeof(struct ent); k++) {
        BYTE t = p[k];
        p[k] = q[k];
        q[k] = t;
    }
}
static void esort(void)                 /* Shellsort                     */
{
    WORD gap, i, j;
    for (gap = nent / 2; gap; gap /= 2)
        for (i = gap; i < nent; i++)
            for (j = i; j >= gap && ecmp(j - gap, j) > 0; j -= gap)
                eswap(j - gap, j);
}

static void list_size(void);
static void pv_films(void);
static void pv_kick(void);
static void pv_hold(void);
static void layout(void);
static short startdrv(void);
static void menu_marks(void);
/* Ordner cwd einlesen (Suchfenster behalten ihre Liste) */
static void scan(void)
{
    WORD n;
    if (kind)
        return;
    nent = npool = 0;
    if (slen(cwd) > 3) {                        /* ".." wie WINFILE      */
        e.attr = UPDIR; e.size = 0; e.date = e.time = 0;
        ent_add("..");
    }
    for (n = 0; nent < NENT; n++) {
        if (FAPI_FAILED(DosFindEntry(&e, n, cwd)))
            break;
        if (ent_ok() && !ent_add(e.name))
            break;
    }
    esort();
    pv_films();
}
static void list_reload(void)
{
    scan();
    lcur = lanch = ltop = 0;
    if (nent > 1 && de[0].attr == UPDIR)
        lcur = lanch = 1;
    if (lcur < nent)
        de[lcur].sel = 1;
    list_size();
    GuiInvalidateRect(hlist, 0, 1);
    status_inval();
}
static void set_title(void)
{
    if (kind)
        return;
    GuiOemToAnsi(cwd, line);
    if (slen(line) > 3)
        scat(line, "\\", sizeof(line));
    scat(line, incl, sizeof(line));
    GuiSetWindowText(W->h, line);
}
/* voller Pfad von Eintrag i (OEM) */
static void full(char *d, WORD i)
{
    fcpy(tmpn, DNAME(i), sizeof(tmpn));
    if (kind)
        scopy(d, tmpn, FAPI_PATHLEN);
    else
        join(d, cwd, tmpn, FAPI_PATHLEN);
}
/* Elternordner von p nach d */
static void parent_of(const char *p, char *d)
{
    WORD k;
    if (d != p)
        scopy(d, p, FAPI_PATHLEN);
    k = slen(d);
    while (k > 3 && d[k - 1] != '\\')
        k--;
    if (k > 3) k--;
    d[k] = 0;
}

/* ---- Ordnerbaum ------------------------------------------------------------ */
static void tree_path(WORD i, char *d)
{
    WORD st[MAXLEV + 1], k = i;
    short n = 0;
    BYTE l = tn[i].lev;
    st[n++] = i;
    while (l > 0) {
        do k--; while (tn[k].lev >= l);
        st[n++] = k;
        l = tn[k].lev;
    }
    fcpy(d, TNAME(st[--n]), FAPI_PATHLEN);
    while (n > 0) {
        fcpy(tmpn, TNAME(st[--n]), sizeof(tmpn));
        join(d, d, tmpn, FAPI_PATHLEN);
    }
}
static WORD tree_parent(WORD i)
{
    BYTE l = tn[i].lev;
    if (!l)
        return 0;
    while (i > 0 && tn[i].lev >= l)
        i--;
    return i;
}
static void tree_last(void)
{
    BYTE seen[MAXLEV + 2];
    short i, k;
    for (k = 0; k < MAXLEV + 2; k++)
        seen[k] = 0;
    for (i = (short)ntn - 1; i >= 0; i--) {
        BYTE l = tn[i].lev;
        tn[i].fl = (BYTE)(seen[l] ? tn[i].fl & ~TF_LAST : tn[i].fl | TF_LAST);
        seen[l] = 1;
        for (k = l + 1; k < MAXLEV + 2; k++)
            seen[k] = 0;
    }
}
static void tree_gc(void)               /* Namen zusammenschieben         */
{
    WORD cur = 0, i, best, n, k;
    for (;;) {
        best = 0xFFFF;
        for (i = 0; i < ntn; i++)
            if (tn[i].off >= cur && (best == 0xFFFF || tn[i].off < tn[best].off))
                best = i;
        if (best == 0xFFFF)
            break;
        n = fslen(TNAME(best)) + 1;
        if (tn[best].off != cur) {
            for (k = 0; k < n; k++)
                tpool[cur + k] = tpool[tn[best].off + k];
            tn[best].off = cur;
        }
        cur += n;
    }
    ntp = cur;
}
static int tree_ins(WORD pos, const char *name, BYTE lev)
{
    WORD n = slen(name) + 1, k;
    if (ntp + n > TPOOL)
        tree_gc();
    if (ntn >= NNODE || ntp + n > TPOOL || lev > MAXLEV)
        return 0;
    for (k = ntn; k > pos; k--)
        tn[k] = tn[k - 1];
    tn[pos].off = ntp;
    tn[pos].lev = lev;
    tn[pos].fl = 0;
    for (k = 0; k < n; k++)
        tpool[ntp + k] = name[k];
    ntp += n;
    ntn++;
    if (tsel >= pos && ntn > 1)                 /* auch genau davor: "Alle Ebenen */
        tsel++;                                 /* einblenden" waehlte sonst den  */
                                                /* neuen Ordner (31.12.2026)      */
    return 1;
}
/* hat der Ordner p Unterordner? ("Verzweigungen kennzeichnen") */
static int has_sub(const char *p)
{
    WORD n;
    static struct fapi_dirent x;
    for (n = 0; n < 1024; n++) {
        if (FAPI_FAILED(DosFindEntry(&x, n, p)))
            return 0;
        if ((x.attr & 0x10) && !(x.attr & 0x06) && x.name[0] != '.')
            return 1;
    }
    return 0;
}
static void tree_probe(WORD i)
{
    if (!pluses || (tn[i].fl & TF_PROBED))
        return;
    tree_path(i, path2);
    tn[i].fl |= TF_PROBED | (has_sub(path2) ? TF_SUB : 0);
}
static void tree_expand(WORD i)
{
    WORD n, cnt = 0, p;
    BYTE l;
    if (tn[i].fl & TF_OPEN)
        return;
    tree_path(i, path2);
    l = tn[i].lev + 1;
    for (n = 0; ; n++) {
        if (FAPI_FAILED(DosFindEntry(&e, n, path2)))
            break;
        if (!(e.attr & 0x10) || ((e.attr & 0x06) && !(iflags & 16)))
            continue;
        if (e.name[0] == '.' && (!e.name[1] || (e.name[1] == '.' && !e.name[2])))
            continue;
        for (p = 0; p < cnt && ncmp(TNAME(i + 1 + p), e.name) < 0; p++)
            ;
        if (!tree_ins(i + 1 + p, e.name, l))
            break;
        cnt++;
    }
    tn[i].fl |= TF_OPEN | TF_PROBED;
    if (cnt)
        tn[i].fl = (BYTE)((tn[i].fl & ~TF_NONE) | TF_SUB);
    else
        tn[i].fl = (BYTE)((tn[i].fl | TF_NONE) & ~TF_SUB);
    for (p = 0; p < cnt; p++)
        tree_probe(i + 1 + p);
    tree_last();
}
static void tree_collapse(WORD i)
{
    WORD j = i + 1, k, n;
    while (j < ntn && tn[j].lev > tn[i].lev)
        j++;
    n = j - i - 1;
    for (k = j; k < ntn; k++)
        tn[k - n] = tn[k];
    ntn -= n;
    if (tsel > i && tsel < j)
        tsel = i;
    else if (tsel >= j)
        tsel -= n;
    tn[i].fl &= ~TF_OPEN;
    tree_last();
}
static void tree_scroll(void)
{
    short mx = (short)ntn - tvis;
    if (mx < 0) mx = 0;
    if ((short)ttop > mx) ttop = mx;
    GuiSetScrollRange(htree, SB_VERT, 0, mx, 0);
    GuiSetScrollPos(htree, SB_VERT, ttop, 1);
}
static void tree_show(void)
{
    if (tsel < ttop)
        ttop = tsel;
    else if ((short)tsel >= (short)ttop + tvis)
        ttop = tsel - tvis + 1;
    tree_scroll();
    GuiInvalidateRect(htree, 0, 1);
}
/* Knoten waehlen: Ordner wechseln und rechts zeigen */
static void tree_select(WORD i)
{
    tsel = i;
    tree_path(i, path);
    if (!is_dir(path))
        err("Fehler beim Lesen eines Verzeichnisses.");
    scopy(cwd, path, sizeof(cwd));
    DosChDir(path);                             /* fuer gestartete Programme */
    set_title();
    list_reload();
    tree_show();
}
static void tree_reload(WORD i)
{
    if (tn[i].fl & TF_OPEN) {
        tree_collapse(i);
        tree_expand(i);
    } else
        tn[i].fl &= ~(TF_NONE | TF_PROBED | TF_SUB);
    tree_probe(i);
}
static WORD tree_child(WORD i, const char *nm)
{
    WORD k = i + 1;
    BYTE l = tn[i].lev + 1;
    for (; k < ntn && tn[k].lev >= l; k++)
        if (tn[k].lev == l && !ncmp(TNAME(k), nm))
            return k;
    return 0xFFFF;
}
/* Knoten zum Pfad p; open: dabei aufklappen (sonst 0xFFFF, wenn zu).
   Mit open liefert ein fehlender Teil den naechsten vorhandenen Knoten. */
static WORD tree_find(const char *p, int open)
{
    static char pp[FAPI_PATHLEN];
    WORD node = 0, k;
    char *q, *s;
    if (!ntn || up(p[0]) != up(TNAME(0)[0]))
        return 0xFFFF;
    scopy(pp, p, sizeof(pp));
    s = pp + 3;
    while (*s) {
        q = s;
        while (*q && *q != '\\')
            q++;
        if (*q)
            *q++ = 0;
        if (!(tn[node].fl & TF_OPEN)) {
            if (!open)
                return 0xFFFF;
            tree_expand(node);
        }
        k = tree_child(node, s);
        if (k == 0xFFFF) {
            BYTE l;
            if (!open)
                return 0xFFFF;
            /* nicht im Baum, aber da (versteckt, eben von einem anderen
               Programm angelegt): eintragen (31.12.2026) */
            tree_path(node, path2);
            join(path2, path2, s, sizeof(path2));
            if (!is_dir(path2))
                return node;
            l = tn[node].lev + 1;
            for (k = node + 1; k < ntn && tn[k].lev >= l; k++)
                if (tn[k].lev == l && ncmp(TNAME(k), s) > 0)
                    break;
            if (!tree_ins(k, s, l))
                return node;
            tn[node].fl = (BYTE)((tn[node].fl & ~TF_NONE) | TF_SUB);
            tree_last();
        }
        node = k;
        s = q;
    }
    return node;
}
/* Dateisystem des Laufwerks fuer die Stammzeile (wie NT: "C:\ - NTFS"). Nur
   hier fragen, nicht beim Zeichnen: eine Diskette liefe jedes Mal an. */
static void fs_name(void)
{
    static struct fapi_fsinfo fs;
    static BYTE sb[512];
    static DWORD pos;
    short d = up(cwd[0]) - 'A';
    WORD h;
    fsys[0] = 0;
    if (FAPI_FAILED(DosQFSInfo(d, &fs)) || (fs.flags & FSI_NOMEDIA))
        return;
    if (eqi(fs.fsname, "RAW")) {                /* leer oder ohne Modul  */
        scopy(fsys, "unbekannt", sizeof(fsys));
        return;
    }
    scopy(fsys, fs.fsname, sizeof(fsys));
    if (!eqi(fsys, "EXT"))
        return;
    h = DosOpenDrive(d, DRV_OPEN_READ);         /* Superblock: 2, 3, 4   */
    if (FAPI_FAILED(h))
        return;
    pos = 1024;
    if (DosSeek(h, &pos) != FAPI_ERROR && DosRead(h, sb, 512) == 512 &&
        sb[0x38] == 0x53 && sb[0x39] == 0xEF) {
        fsys[3] = sb[0x60] & 0x40 ? '4' : sb[0x5C] & 4 ? '3' : '2';
        fsys[4] = 0;
    }
    DosClose(h);
}
/* Baum neu fuer cwd */
static void tree_init(void)
{
    char root[4];
    WORD node;
    fs_name();
    ntn = ntp = tsel = ttop = 0;
    root[0] = up(cwd[0]); root[1] = ':'; root[2] = '\\'; root[3] = 0;
    tree_ins(0, root, 0);
    tree_expand(0);
    scopy(path, cwd, sizeof(path));
    node = tree_find(path, 1);
    tree_select(node == 0xFFFF ? 0 : node);
    GuiInvalidateRect(hmain, 0, 1);             /* Laufwerksleiste       */
}

/* ---- Bilder ---------------------------------------------------------------- */
static void draw_folder(HDC dc, short x, short y, int open, int upa)
{
    GuiSelectObject(dc, GuiGetStockObject(BLACK_PEN));
    GuiSelectObject(dc, ybrush);
    GuiRectangle(dc, x, y - 6, x + 6, y - 3);
    if (open) {
        POINT pt[4];
        GuiRectangle(dc, x, y - 4, x + 12, y + 5);
        pt[0].x = x + 2; pt[0].y = y - 1;
        pt[1].x = x + 15; pt[1].y = y - 1;
        pt[2].x = x + 12; pt[2].y = y + 4;
        pt[3].x = x; pt[3].y = y + 4;
        GuiPolygon(dc, pt, 4);
    } else
        GuiRectangle(dc, x, y - 4, x + 14, y + 5);
    if (upa) {                                  /* ".." Pfeil nach oben  */
        GuiMoveTo(dc, x + 7, y + 3); GuiLineTo(dc, x + 7, y - 3);
        GuiMoveTo(dc, x + 4, y); GuiLineTo(dc, x + 7, y - 3);
        GuiLineTo(dc, x + 11, y + 1);
    }
}
static void draw_file(HDC dc, short x, short y, short what)
{
    GuiSelectObject(dc, GuiGetStockObject(BLACK_PEN));
    GuiSelectObject(dc, GuiGetStockObject(WHITE_BRUSH));
    if (what == 1) {                            /* Programm: Fensterchen */
        GuiRectangle(dc, x, y - 5, x + 14, y + 6);
        GuiSelectObject(dc, bbrush);
        GuiRectangle(dc, x, y - 5, x + 14, y - 2);
        return;
    }
    GuiRectangle(dc, x + 2, y - 7, x + 12, y + 7);
    if (what == 2) {                            /* Dokument: Zeilen      */
        short k;
        for (k = -4; k <= 4; k += 2) {
            GuiMoveTo(dc, x + 4, y + k);
            GuiLineTo(dc, x + 10, y + k);
        }
    }
}
static void draw_drive(HDC dc, short x, short y, BYTE dk)
{
    GuiSelectObject(dc, GuiGetStockObject(BLACK_PEN));
    GuiSelectObject(dc, GuiGetStockObject(dk == 2 ? WHITE_BRUSH : LTGRAY_BRUSH));
    if (dk == 2) {
        GuiEllipse(dc, x + 1, y - 6, x + 14, y + 7);
        GuiEllipse(dc, x + 6, y - 1, x + 9, y + 2);
        return;
    }
    if (dk == 0 || dk == 4) {
        GuiRectangle(dc, x, y - 6, x + 15, y + 7);
        GuiSelectObject(dc, GuiGetStockObject(WHITE_BRUSH));
        GuiRectangle(dc, x + 3, y - 6, x + 12, y);
        return;
    }
    GuiRectangle(dc, x, y - 3, x + 16, y + 5);
    GuiSetPixel(dc, x + 12, y + 1, RGB(0, 160, 0));
    GuiSetPixel(dc, x + 13, y + 1, RGB(0, 160, 0));
    if (dk == 3) {
        GuiMoveTo(dc, x + 8, y + 5); GuiLineTo(dc, x + 8, y + 8);
        GuiMoveTo(dc, x + 2, y + 8); GuiLineTo(dc, x + 15, y + 8);
    }
}
/* Hervorhebung: gewaehlt (mit Fokus Systemfarbe, sonst grau), Ablageziel */
static void hilite(HDC dc, RECT *r, int sel, int foc, int target)
{
    if (sel && foc) {
        GuiFillRect(dc, r, hbrush);
        GuiSetTextColor(dc, GuiGetSysColor(COLOR_HIGHLIGHTTEXT));
    } else {
        if (sel)
            GuiFillRect(dc, r, GuiGetStockObject(LTGRAY_BRUSH));
        GuiSetTextColor(dc, GuiGetSysColor(COLOR_WINDOWTEXT));
    }
    if (target) {
        GuiFrameRect(dc, r, GuiGetStockObject(BLACK_BRUSH));
        r->left++; r->top++; r->right--; r->bottom--;
        GuiFrameRect(dc, r, GuiGetStockObject(BLACK_BRUSH));
        r->left--; r->top--; r->right++; r->bottom++;
    }
}

static short lx(BYTE a) { return 4 + (a - 1) * IND + 7; }

static void tree_paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    BYTE alast[MAXLEV + 2];
    WORD i, end = ttop + tvis + 1;
    RECT r;
    int foc = GuiGetFocus() == h;
    if (end > ntn) end = ntn;
    GuiSetBkMode(dc, TRANSPARENT);
    for (i = 0; i < end; i++) {
        BYTE l = tn[i].lev, a;
        int last = (tn[i].fl & TF_LAST) != 0;
        if (i >= ttop) {
            short y = (short)(i - ttop) * rh, ym = y + rh / 2, ix = 4 + l * IND;
            GuiSelectObject(dc, tpen);
            for (a = 1; a < l; a++)
                if (!alast[a]) {
                    GuiMoveTo(dc, lx(a), y);
                    GuiLineTo(dc, lx(a), y + rh);
                }
            if (l) {
                GuiMoveTo(dc, lx(l), y);
                GuiLineTo(dc, lx(l), last ? ym + 1 : y + rh);
                GuiMoveTo(dc, lx(l), ym);
                GuiLineTo(dc, ix, ym);
                draw_folder(dc, ix, ym, i == tsel, 0);
                if (pluses && (tn[i].fl & TF_SUB)) {   /* + / - im Ordner */
                    GuiSelectObject(dc, GuiGetStockObject(BLACK_PEN));
                    GuiMoveTo(dc, ix + 4, ym + 1); GuiLineTo(dc, ix + 11, ym + 1);
                    if (!(tn[i].fl & TF_OPEN)) {
                        GuiMoveTo(dc, ix + 7, ym - 2); GuiLineTo(dc, ix + 7, ym + 5);
                    }
                }
            } else
                draw_drive(dc, ix, ym, dkind[up(cwd[0]) - 'A']);
            fcpy(line, TNAME(i), sizeof(line));
            GuiOemToAnsi(line, an);
            if (!l && fsys[0]) {                 /* Stamm: "C:\ - FAT32" */
                scopy(an + 3, " - ", 4);
                GuiOemToAnsi(fsys, an + 6);
            }
            r.left = ix + 18;
            r.top = y + 1;
            r.right = r.left + LOWORD(GuiGetTextExtent(dc, an, slen(an))) + 4;
            r.bottom = y + rh - 1;
            hilite(dc, &r, i == tsel, foc, dtw == W && W->x_dropi == -2 - (short)i);
            GuiTextOut(dc, r.left + 2, y + (rh - th) / 2, an, slen(an));
            GuiSetTextColor(dc, GuiGetSysColor(COLOR_WINDOWTEXT));
        }
        alast[l] = (BYTE)last;
    }
    GuiEndPaint(h, &ps);
}

/* ---- Liste: Aufteilung, Zeichnen, Treffer --------------------------------- */
static short colw(void) { return ICW + 16 * cw; }   /* Spalte der Namensansicht */

static void list_size(void)
{
    RECT r;
    short n;
    GuiGetClientRect(hlist, &r);
    lrows = r.bottom / rh;
    if (lrows < 1) lrows = 1;
    lcols = r.right / colw();
    if (lcols < 1) lcols = 1;
    if (vmode == 0) {                           /* Namen in Spalten      */
        n = ((short)nent + lrows - 1) / lrows - lcols;
        if (n < 0) n = 0;
        if ((short)ltop > n) ltop = n;
        GuiSetScrollRange(hlist, SB_VERT, 0, 0, 0);
        GuiSetScrollRange(hlist, SB_HORZ, 0, n, 0);
        GuiSetScrollPos(hlist, SB_HORZ, ltop, 1);
    } else {
        n = (short)nent - lrows;
        if (n < 0) n = 0;
        if ((short)ltop > n) ltop = n;
        GuiSetScrollRange(hlist, SB_HORZ, 0, 0, 0);
        GuiSetScrollRange(hlist, SB_VERT, 0, n, 0);
        GuiSetScrollPos(hlist, SB_VERT, ltop, 1);
    }
}
static void list_rect(WORD i, RECT *r)
{
    if (vmode == 0) {
        short c = (short)(i / lrows) - (short)ltop;
        r->left = c * colw();
        r->top = (short)(i % lrows) * rh;
        r->right = r->left + colw() - 2;
    } else {
        r->left = 0;
        r->top = ((short)i - (short)ltop) * rh;
        r->right = 2000;
    }
    r->bottom = r->top + rh;
}
static short list_hit(short x, short y)
{
    WORD i;
    if (y < 0 || x < 0)
        return -1;
    if (vmode == 0) {
        if (y / rh >= lrows)
            return -1;
        i = (WORD)(x / colw() + ltop) * (WORD)lrows + (WORD)(y / rh);
    } else
        i = ltop + (WORD)(y / rh);
    return i < nent ? (short)i : -1;
}
static void list_inval(WORD i)
{
    RECT r;
    if (i >= nent)
        return;
    list_rect(i, &r);
    GuiInvalidateRect(hlist, &r, 1);
}
static void list_show(void)             /* Schreibmarke sichtbar machen   */
{
    WORD o = ltop;
    if (vmode == 0) {
        short c = lcur / lrows;
        if (c < (short)ltop) ltop = c;
        else if (c >= (short)ltop + lcols) ltop = c - lcols + 1;
    } else {
        if (lcur < ltop) ltop = lcur;
        else if ((short)lcur >= (short)ltop + lrows) ltop = lcur - lrows + 1;
    }
    if (ltop != o) {
        list_size();
        GuiInvalidateRect(hlist, 0, 1);
    }
}
static void put_col(char *l, short *k, short w, const char *s, int right)
{
    short n = slen(s), i;
    if (right)
        for (i = n; i < w; i++) l[(*k)++] = ' ';
    for (i = 0; i < n && i < w; i++) l[(*k)++] = s[i];
    if (!right)
        for (; i < w; i++) l[(*k)++] = ' ';
    l[(*k)++] = ' ';
    l[*k] = 0;
}
static void list_paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    WORD i, first, last;
    RECT r;
    int foc = GuiGetFocus() == h;
    GuiSetBkMode(dc, TRANSPARENT);
    if (vmode == 0) {
        first = ltop * lrows;
        last = first + (lcols + 1) * lrows;
    } else {
        first = ltop;
        last = ltop + lrows + 1;
    }
    if (last > nent) last = nent;
    for (i = first; i < last; i++) {
        struct ent __far *x = &de[i];
        short ym, k = 0;
        list_rect(i, &r);
        ym = r.top + rh / 2;
        fcpy(line, DNAME(i), sizeof(line));
        if (x->attr == UPDIR)
            draw_folder(dc, r.left + 2, ym, 0, 1);
        else if (x->attr & 0x10)
            draw_folder(dc, r.left + 2, ym, 0, 0);
        else
            draw_file(dc, r.left + 2, ym, ext_is(line, progs) ? 1 :
                      assoc(line, tmpn, sizeof(tmpn)) ? 2 : 0);
        GuiOemToAnsi(kind ? base_name(line) : line, an);
        if (kind) {                             /* Suche: voller Pfad    */
            GuiOemToAnsi(line, an);
        }
        if (vmode == 0) {
            if (slen(an) > 15) { an[14] = '\xBB'; an[15] = 0; }
            r.left += ICW - 2;
            r.right = r.left + LOWORD(GuiGetTextExtent(dc, an, slen(an))) + 4;
            hilite(dc, &r, x->sel, foc, dtw == W && W->x_dropi == (short)i);
            GuiTextOut(dc, r.left + 2, r.top + (rh - th) / 2, an, slen(an));
        } else {
            short w = kind ? 44 : 22;
            if ((short)slen(an) > w) { an[w - 1] = '\xBB'; an[w] = 0; }
            put_col(line, &k, w, an, 0);
            if (x->attr != UPDIR) {
                WORD m = vmode == 1 ? 15 : vflags;
                if (m & 1) {
                    if (x->attr & 0x10) an[0] = 0; else fmtnum(an, x->size);
                    put_col(line, &k, 13, an, 1);
                }
                if (m & 2) {
                    an[0] = 0;
                    if (x->date) {
                        two(an, x->date & 31); an[2] = '.';
                        two(an + 3, x->date >> 5 & 15); an[5] = '.';
                        two(an + 6, (1980 + (x->date >> 9)) / 100);
                        two(an + 8, (1980 + (x->date >> 9)) % 100); an[10] = 0;
                    }
                    put_col(line, &k, 10, an, 0);
                }
                if (m & 4) {
                    two(an, x->time >> 11); an[2] = ':';
                    two(an + 3, x->time >> 5 & 63); an[5] = 0;
                    put_col(line, &k, 5, an, 0);
                }
                if (m & 8) {
                    an[0] = (x->attr & 1) ? 'r' : ' ';
                    an[1] = (x->attr & 2) ? 'h' : ' ';
                    an[2] = (x->attr & 4) ? 's' : ' ';
                    an[3] = (x->attr & 0x20) ? 'a' : ' ';
                    an[4] = 0;
                    put_col(line, &k, 4, an, 0);
                }
            }
            while (k > 0 && line[k - 1] == ' ')
                k--;
            r.left += ICW - 2;
            r.right = r.left + k * cw + 4;
            hilite(dc, &r, x->sel, foc, dtw == W && W->x_dropi == (short)i);
            GuiTextOut(dc, r.left + 2, r.top + (rh - th) / 2, line, k);
        }
        if (i == lcur && foc)
            GuiDrawFocusRect(dc, &r);
        GuiSetTextColor(dc, GuiGetSysColor(COLOR_WINDOWTEXT));
    }
    GuiEndPaint(h, &ps);
    pv_kick();                          /* jede neue Auswahl kommt hier vorbei */
}

/* ---- Auswahl ------------------------------------------------------------- */
static void sel_none(void)
{
    WORD i;
    for (i = 0; i < nent; i++)
        if (de[i].sel) {
            de[i].sel = 0;
            list_inval(i);
        }
}
static void sel_range(WORD a, WORD b)
{
    WORD i;
    if (a > b) { i = a; a = b; b = i; }
    for (i = 0; i < nent; i++) {
        BYTE s = (BYTE)(i >= a && i <= b && de[i].attr != UPDIR);
        if (de[i].sel != s) {
            de[i].sel = s;
            list_inval(i);
        }
    }
}
static void sel_all(int on)
{
    WORD i;
    for (i = 0; i < nent; i++)
        de[i].sel = (BYTE)(on && de[i].attr != UPDIR);
    GuiInvalidateRect(hlist, 0, 1);
    status_inval();
}
static WORD nsel(void)
{
    WORD i, n = 0;
    for (i = 0; i < nent; i++)
        if (de[i].sel && de[i].attr != UPDIR)
            n++;
    return n;
}
/* Schreibmarke auf i; Umschalt: Bereich ab Anker; Strg: nur die Marke */
static void list_move(WORD i)
{
    WORD o = lcur;
    int sh = GuiGetKeyState(VK_SHIFT) < 0, ct = GuiGetKeyState(VK_CONTROL) < 0;
    if (!nent)
        return;
    if (i >= nent)
        i = nent - 1;
    lcur = i;
    if (sh)
        sel_range(lanch, i);
    else if (!ct) {
        sel_none();
        lanch = i;
        de[i].sel = 1;
    }
    list_inval(o);
    list_inval(i);
    list_show();
    status_inval();
}

/* ---- Auswahl als Pfadliste ------------------------------------------------- */
static char sl[12288];                  /* Pfade (OEM), je mit 0           */
static WORD sln, slc;
static int get_sel(void)
{
    WORD i;
    sln = slc = 0;
    if (!W)
        return 0;
    if (GuiGetFocus() == htree || (view == 1 && !kind)) {
        if (!tsel)
            return 0;
        tree_path(tsel, sl);
        sln = slen(sl) + 1;
        slc = 1;
        return 1;
    }
    for (i = 0; i < nent; i++)
        if (de[i].sel && de[i].attr != UPDIR) {
            full(path2, i);
            if (sln + slen(path2) + 2 > sizeof(sl)) {
                /* bis 31.12.2026 blieb der Rest ohne Meldung liegen */
                sln = slc = 0;
                err("Zu viele Dateien auf einmal ausgew\xE4hlt.");
                return 0;
            }
            scopy(sl + sln, path2, sizeof(sl) - sln);
            sln += slen(path2) + 1;
            slc++;
        }
    return slc != 0;
}
static const char *sl_next(const char *p)
{
    return p + slen(p) + 1;
}
/* Kurzanzeige der Auswahl fuer Dialoge (ANSI) */
static void sel_names(char *d, WORD n)
{
    const char *p = sl;
    WORD k;
    d[0] = 0;
    for (k = 0; k < slc && slen(d) < n - 20; k++, p = sl_next(p)) {
        if (k)
            scat(d, " ", n);
        GuiOemToAnsi(base_name((char *)p), tmpn);
        scat(d, tmpn, n);
    }
    if (k < slc)
        scat(d, " ...", n);
}

/* ---- Kopieren, Verschieben, Loeschen -------------------------------------- */
static char dst_root[FAPI_PATHLEN];
static WORD src_len;
static short replace_all;
static void dst_of(const char *src, char *o)
{
    scopy(o, dst_root, FAPI_PATHLEN);
    if (src[src_len]) {
        if (slen(o) > 3)
            scat(o, "\\", FAPI_PATHLEN);
        scat(o, src + src_len + (src[src_len] == '\\'), FAPI_PATHLEN);
    }
}
static short ask_replace(const char *dst);
/* DosFindEntry kennt nur Verzeichnisse: damit kam die Frage bis 31.12.2026 nie */
static int is_file(const char *p)
{
    WORD h = DosOpen(p);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}
static void copy1(const char *src, const char *dst)
{
    if (op_stop)
        return;
    if ((conf & 4) && !replace_all && is_file(dst)) {
        short r = ask_replace(dst);
        if (r == 32) {
            op_skip++;                          /* Quelle bleibt stehen  */
            return;
        }
        if (r != IDOK && r != 31) {
            op_stop = 1;
            return;
        }
        if (r == 31)
            replace_all = 1;
    }
    if (copy_file(src, dst))
        op_err++;
    else
        op_n++;
}
static int copy_visit(char *p, struct fapi_dirent *x, int what, int depth)
{
    (void)x; (void)depth;
    if (what == WT_LEAVE)
        return 0;
    if (op_stop)
        return WT_STOP;
    dst_of(p, path2);
    if (what == WT_DIR) {
        DosMkDir(path2);
        return WT_DESCEND;
    }
    copy1(p, path2);
    return 0;
}
static int del_visit(char *p, struct fapi_dirent *x, int what, int depth)
{
    (void)depth;
    if (what == WT_DIR) {
        if (mounted(p) != 1)
            return WT_DESCEND;
        op_mnt++;                               /* Laufwerk bleibt       */
        return 0;
    }
    if (what == WT_FILE) {
        if (x->attr & 0x07) {
            fi.mask = 1;
            fi.attr = 0;
            DosSetFInfo(p, &fi);
        }
        if (FAPI_FAILED(DosDelete(p))) {
            op_err++;
            return 0;
        }
        op_n++;
        return WT_REMOVED;
    }
    if (mounted(p))
        return 0;
    if (FAPI_FAILED(DosRmDir(p))) {
        op_err++;
        return 0;
    }
    return WT_REMOVED;
}
/* der Kernel schreibt verzoegert: beim Verschieben jede Datei erst auf die
   Platte, dann die Quelle loeschen; am Ende nach Schreibfehlern fragen */
static WORD werr0;
static void copy_start(int move)
{
    copy_sync = move;
    werr0 = DosBufReset(BUFR_COUNT);
}
static void copy_end(void)
{
    if (DosBufReset(BUFR_COUNT) != werr0)
        op_err++;
}
static void copy_tree(const char *src, int isdir, const char *dst)
{
    static char sp[FAPI_PATHLEN];
    if (!isdir) {
        copy1(src, dst);
        return;
    }
    scopy(sp, src, sizeof(sp));
    src_len = slen(sp);
    scopy(dst_root, dst, sizeof(dst_root));
    DosMkDir(dst);
    walk_tree(sp, copy_visit);
}
static void remove_tree(const char *src, int isdir)
{
    static char sp[FAPI_PATHLEN];
    if (isdir && mounted(src) == 1) {           /* nie ins andere Laufwerk */
        op_mnt++;
        return;
    }
    if (!isdir || DosReadLink(src, sp) == 0) {  /* Link: nicht sein Ziel */
        if (FAPI_FAILED(DosDelete(src)))
            op_err++;
        else
            op_n++;
        return;
    }
    scopy(sp, src, sizeof(sp));
    walk_tree(sp, del_visit);
    if (!mounted(sp) && FAPI_FAILED(DosRmDir(sp)) && is_dir(sp))
        op_err++;
}
static void report(const char *what)
{
    if (op_err) {
        scopy(line, "Fehler beim ", sizeof(line));
        scat(line, what, sizeof(line));
        scat(line, ": ", sizeof(line));
        fmtnum(line + slen(line), op_err);
        scat(line, " Fehler.", sizeof(line));
        err(line);
    }
    if (op_mnt)
        err("Hier ist ein Laufwerk eingeh\xE4ngt.\nEs bleibt unver\xE4ndert.");
}

/* Ordner p hat sich geaendert: alle Fenster nachziehen */
static void dirty(const char *p)
{
    static char pp[FAPI_PATHLEN];
    struct dw *ow = W;
    short k;
    scopy(pp, p, sizeof(pp));
    for (k = 0; k < NWIN; k++) {
        WORD n;
        if (!dws[k].h || dws[k].x_kind)
            continue;
        W = &dws[k];
        if (!is_dir(cwd)) {                     /* Ordner weg: hoch      */
            parent_of(cwd, path);
            while (slen(path) > 3 && !is_dir(path))
                parent_of(path, path);
            scopy(cwd, path, sizeof(cwd));
            tree_init();
            continue;
        }
        n = tree_find(pp, 0);
        if (n != 0xFFFF) {
            tree_reload(n);
            scopy(path, cwd, sizeof(path));
            n = tree_find(path, 1);             /* Auswahl wiederfinden  */
            if (n != 0xFFFF)
                tsel = n;
            tree_show();
        }
        if (eqi(cwd, pp))
            list_reload();
    }
    W = ow;
}

/* liegt der Ordner d in p oder ist es p selbst? */
static int inside(const char *p, const char *d)
{
    while (*p && up(*p) == up(*d))
        p++, d++;
    return !*p && (!*d || *d == '\\');
}
/* einen Eintrag kopieren/verschieben; geloescht wird die Quelle nur, wenn
   von ihr alles drueben ist: "Datei ersetzen? Nein" loeschte sie bis
   31.12.2026 trotzdem */
static void leave_dir(const char *p)    /* nicht im Ordner p stehen       */
{
    static char par[FAPI_PATHLEN];
    parent_of(p, par);
    DosChDir(par);
}
static void xfer1(int move, const char *from, int isdir, const char *to)
{
    WORD e0 = op_err, s0 = op_skip;
    copy_tree(from, isdir, to);
    if (move && op_err == e0 && op_skip == s0 && !op_stop)
        remove_tree(from, isdir);
}
/* Kopieren (0) oder Verschieben (1) der Auswahl sl in den Ordner dst */
static void do_xfer(int move, const char *dst)
{
    static char from[FAPI_PATHLEN], d[FAPI_PATHLEN], to[FAPI_PATHLEN];
    const char *p = sl;
    WORD k;
    scopy(d, dst, sizeof(d));
    op_err = op_n = op_mnt = op_skip = 0;
    op_stop = 0;
    replace_all = 0;
    busy(1);
    copy_start(move);
    for (k = 0; k < slc && !op_stop; k++, p = sl_next(p)) {
        int isdir = is_dir(p);
        join(path2, d, base_name((char *)p), sizeof(path2));
        if (eqi(p, path2))
            continue;                           /* auf sich selbst       */
        if (isdir && inside(p, d)) {            /* nicht in sich hinein  */
            err("Ein Ordner l\xE4\xDFt sich nicht in sich selbst kopieren.");
            continue;
        }
        scopy(from, p, sizeof(from));
        if (move && isdir && mounted(from)) {   /* Laufwerk haengt daran */
            op_mnt++;
            continue;
        }
        if (move && isdir)
            leave_dir(from);
        if (move && up(from[0]) == up(path2[0]) && !FAPI_FAILED(DosMove(from, path2))) {
            op_n++;
            continue;
        }
        scopy(to, path2, sizeof(to));
        xfer1(move, from, isdir, to);
    }
    copy_end();
    busy(0);
    parent_of(sl, from);
    dirty(from);
    dirty(d);
    report(move ? "Verschieben" : "Kopieren");
}

/* ---- Dialoge ---------------------------------------------------------------- */
static char d1[FAPI_PATHLEN], d2[FAPI_PATHLEN];
static WORD dchk;                       /* Kontrollkaestchen 21..28 als Bits */
static short dret;

static long dproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short k;
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiSetDlgItemText(h, 11, d1);
        GuiSetDlgItemText(h, 12, d2);
        for (k = 0; k < 8; k++)
            GuiCheckDlgButton(h, 21 + k, (dchk >> k) & 1);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL || wp == 31 || wp == 32)) {
        if (wp != IDCANCEL) {
            GuiGetDlgItemText(h, 11, d1, sizeof(d1));
            GuiGetDlgItemText(h, 12, d2, sizeof(d2));
            dchk = 0;
            for (k = 0; k < 8; k++)
                if (GuiIsDlgButtonChecked(h, 21 + k))
                    dchk |= 1 << k;
        }
        dret = wp;
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}
static struct dlgb db;
static void dlg(const char *title, short w, short hgt)
{
    DlgBegin(&db, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 40, 40, w, hgt, title);
}
static void dstatic(short x, short y, short w, const char *t)
{
    DlgItem(&db, x, y, w, 10, 0xFFFF, SS_LEFT, "STATIC", t);
}
static void dedit(short x, short y, short w, short id)
{
    DlgItem(&db, x, y, w, 12, id, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
}
static void dcheck(short x, short y, short w, short id, const char *t)
{
    DlgItem(&db, x, y, w, 11, id, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON", t);
}
static short dbuttons(short y, short w, const char *ok)
{
    DlgItem(&db, w / 2 - 54, y, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", ok);
    DlgItem(&db, w / 2 + 4, y, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON",
            "Abbrechen");
    return GuiDialogBox(tpl, db.n, hmain, dproc, 0);
}
/* "Datei ersetzen?" -> IDOK, 31 = alle weiteren auch, 32 = nein, sonst
   abbrechen. Bis 31.12.2026 hiess Abbrechen (auch Esc) "alle ersetzen" */
static short ask_replace(const char *dst)
{
    GuiOemToAnsi(dst, an);
    d1[0] = d2[0] = 0;
    dlg("Datei ersetzen?", 232, 46);
    dstatic(8, 8, 216, an);
    DlgItem(&db, 8, 26, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "&Ja\0");
    DlgItem(&db, 63, 26, 50, 14, 31, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Alle");
    DlgItem(&db, 118, 26, 50, 14, 32, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Nein");
    DlgItem(&db, 173, 26, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    return GuiDialogBox(tpl, db.n, hmain, dproc, 0);
}
/* ein Feld: Vorgabe/Ergebnis d1 (ANSI); info: Zeile darueber */
static int ask(const char *title, const char *label, const char *info)
{
    short o = info ? 16 : 0;
    dlg(title, 240, 62 + o);
    if (info)
        dstatic(8, 6, 224, info);
    dstatic(8, 8 + o, 224, label);
    dedit(8, 20 + o, 224, 11);
    return dbuttons(42 + o, 240, "OK") == IDOK;
}

/* Kopieren/Verschieben (Von/Nach wie WINFILE) */
static void cmd_xfer(int move)
{
    if (!get_sel())
        return;
    GuiOemToAnsi(cwd, line);
    scopy(an, "Aktuelles Verzeichnis: ", sizeof(an));
    scat(an, line, sizeof(an));
    sel_names(d2, 200);
    scopy(d1, line, sizeof(d1));
    dlg(move ? "Verschieben" : "Kopieren", 260, 90);
    dstatic(8, 6, 244, an);
    dstatic(8, 22, 30, "Von:\0");
    DlgItem(&db, 40, 20, 212, 12, 12, ES_AUTOHSCROLL | ES_READONLY | WS_BORDER, "EDIT", "");
    dstatic(8, 40, 30, "&Nach:");
    dedit(40, 38, 212, 11);
    if (dbuttons(64, 260, move ? "Verschieben" : "Kopieren") != IDOK || !d1[0])
        return;
    GuiAnsiToOem(d1, line);
    if (abs_path(line, path)) {
        err("Ung\xFCltiges Ziel.");
        return;
    }
    if (!is_dir(path)) {                        /* neuer Name (ein Eintrag) */
        static char par[FAPI_PATHLEN];
        int isdir;
        if (slc != 1) {
            err("Das Ziel ist kein Verzeichnis.");
            return;
        }
        op_err = op_n = op_mnt = op_skip = 0;
        op_stop = 0;
        replace_all = 0;
        isdir = is_dir(sl);
        if (eqi(sl, path))                      /* auf sich selbst       */
            return;
        if (isdir && inside(sl, path)) {
            err("Ein Ordner l\xE4\xDFt sich nicht in sich selbst kopieren.");
            return;
        }
        busy(1);
        copy_start(move);
        if (move && isdir)
            leave_dir(sl);
        if (move && isdir && mounted(sl))
            op_mnt++;                           /* Laufwerk haengt daran */
        else if (!(move && up(sl[0]) == up(path[0]) && !FAPI_FAILED(DosMove(sl, path)))) {
            scopy(par, path, sizeof(par));
            xfer1(move, sl, isdir, par);
        }
        copy_end();
        busy(0);
        parent_of(sl, par);
        dirty(par);
        parent_of(path, par);
        dirty(par);
        report(move ? "Verschieben" : "Kopieren");
        return;
    }
    do_xfer(move, path);
}

static void cmd_delete(void)
{
    static char par[FAPI_PATHLEN];
    const char *p;
    WORD k;
    if (!get_sel())
        return;
    if (conf & 1) {
        sel_names(an, 200);
        scopy(line, "L\xF6schen: ", sizeof(line));
        scat(line, an, sizeof(line));
        if (slc > 1) {
            scat(line, "\n\n(", sizeof(line));
            utoa_(line + slen(line), slc);
            scat(line, " Eintr\xE4ge)", sizeof(line));
        }
        if (msg(line, MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
            return;
    }
    op_err = op_n = op_mnt = 0;
    p = sl;
    parent_of(sl, par);
    for (k = 0; k < slc; k++, p = sl_next(p)) {
        int isdir = is_dir(p);
        if (isdir && (conf & 2)) {
            GuiOemToAnsi(p, an);
            scopy(line, "Verzeichnis mit allem Inhalt l\xF6schen?\n\n", sizeof(line));
            scat(line, an, sizeof(line));
            if (msg(line, MB_YESNO | MB_ICONQUESTION) != IDYES)
                continue;
        }
        if (isdir)                              /* nicht im Ordner stehen */
            DosChDir(par);
        busy(1);
        remove_tree(p, isdir);
        busy(0);
    }
    dirty(par);
    report("L\xF6schen");
}

/* Eingabe -> voller Pfad in path: ein Name gilt im Ordner dir, ein Pfad
   mit Laufwerk oder \ gilt, wie er ist (26.12.2026) */
static void in_dir(const char *dir, char *in)
{
    if (base_name(in) == in || abs_path(in, path))
        join(path, dir, in, sizeof(path));
}
static void cmd_rename(void)
{
    static char par[FAPI_PATHLEN];
    if (!get_sel())
        return;
    if (slc != 1) {
        err("Bitte nur einen Eintrag ausw\xE4hlen.");
        return;
    }
    GuiOemToAnsi(base_name(sl), d1);
    GuiOemToAnsi(sl, line);
    scopy(an, "Von: \0", sizeof(an));
    scat(an, line, sizeof(an));
    if (!ask("Umbenennen", "&Nach:", an) || !d1[0])
        return;
    GuiAnsiToOem(d1, line);
    parent_of(sl, par);
    in_dir(par, line);
    if (FAPI_FAILED(DosMove(sl, path)))
        err("Fehler beim Umbenennen einer Datei.");
    dirty(par);
}

static void cmd_mkdir(void)
{
    if (!W || kind)
        return;
    d1[0] = 0;
    GuiOemToAnsi(cwd, line);
    scopy(an, "Aktuelles Verzeichnis: ", sizeof(an));
    scat(an, line, sizeof(an));
    if (!ask("Verzeichnis erstellen", "&Name:", an) || !d1[0])
        return;
    GuiAnsiToOem(d1, line);
    in_dir(cwd, line);
    if (FAPI_FAILED(DosMkDir(path)))
        err("Das Verzeichnis lie\xDF sich nicht erstellen.");
    dirty(cwd);
    if (tsel < ntn) {                           /* neuen Ordner zeigen   */
        tree_expand(tsel);
        tree_show();
    }
}

static void cmd_attribs(void)
{
    static char par[FAPI_PATHLEN];
    const char *p;
    WORD k, i = 0xFFFF;
    if (!get_sel())
        return;
    for (k = 0; k < nent && GuiGetFocus() != htree; k++)
        if (de[k].sel && de[k].attr != UPDIR) { i = k; break; }
    if (slc == 1 && i != 0xFFFF) {
        GuiOemToAnsi(sl, line);
        scopy(an, line, sizeof(an));
        scat(an, "   ", sizeof(an));
        fmtnum(an + slen(an), de[i].size);
        scat(an, " Byte", sizeof(an));
    } else
        sel_names(an, 200);
    dchk = 0;
    if (i != 0xFFFF)
        dchk = (de[i].attr & 1 ? 1 : 0) | (de[i].attr & 0x20 ? 2 : 0) |
               (de[i].attr & 2 ? 4 : 0) | (de[i].attr & 4 ? 8 : 0);
    dlg("Eigenschaften", 260, 100);
    dstatic(8, 6, 244, an);
    DlgItem(&db, 8, 20, 244, 44, 0xFFFF, BS_GROUPBOX, "BUTTON", "Attribute");
    dcheck(16, 32, 110, 21, "&Schreibgesch\xFCtzt");
    dcheck(16, 46, 110, 22, "&Archiv");
    dcheck(136, 32, 110, 23, "&Versteckt");
    dcheck(136, 46, 110, 24, "S&ystem");
    if (dbuttons(76, 260, "OK") != IDOK)
        return;
    p = sl;
    op_err = 0;
    for (k = 0; k < slc; k++, p = sl_next(p)) {
        fi.mask = 1;
        fi.attr = (dchk & 1 ? 1 : 0) | (dchk & 2 ? 0x20 : 0) | (dchk & 4 ? 2 : 0) |
                  (dchk & 8 ? 4 : 0);
        if (is_dir(p))
            fi.attr |= 0x10;
        if (FAPI_FAILED(DosSetFInfo(p, &fi)))
            op_err++;
    }
    parent_of(sl, par);
    dirty(par);
    report("Setzen der Attribute");
}

/* Programm starten (ANSI-Befehlszeile); nennt sie einen Pfad, wird wie beim
   Datei-Manager von Windows das Verzeichnis des Programms das aktuelle
   (Setups rufen SETUP\XYZ.EXE relativ dazu auf, 27.12.2026) */
static void run(const char *cmd)
{
    static char rdir[FAPI_PATHLEN];
    WORD k, e = 0;
    const char *c = cmd;
    char q = ' ';
    if (*c == '"')                              /* "C:\X Y\PROG.EXE"    */
        q = *c++;
    for (k = 0; c[k] && c[k] != q && k < sizeof(rdir) - 1; k++) {
        rdir[k] = c[k];
        if (c[k] == '\\')                      /* Stamm behaelt den \   */
            e = !k || rdir[k - 1] == ':' ? k + 1 : k;
    }
    rdir[e] = 0;
    if (GuiExecDir(cmd, SW_SHOWNORMAL, rdir) < 32)
        err("Das Programm lie\xDF sich nicht starten.");
    else if (minrun)
        GuiShowWindow(hmain, SW_MINIMIZE);
}
/* Datei p (OEM) oeffnen; arg: weitere Datei (Ablegen auf ein Programm) */
static void open_file(const char *p, const char *arg)
{
    pv_hold();
    if (ext_is(p, progs)) {
        int q = 0;                              /* Leerzeichen im Pfad   */
        const char *s;
        for (s = p; *s; s++)
            if (*s == ' ')
                q = 1;
        line[0] = 0;
        if (ext_is(p, "CMD"))
            scopy(line, "CMD.EXE /C ", sizeof(line));
        if (q)
            scat(line, "\"", sizeof(line));
        scat(line, p, sizeof(line));
        if (q)
            scat(line, "\"", sizeof(line));
        if (arg) {
            scat(line, " ", sizeof(line));
            scat(line, arg, sizeof(line));
        }
    } else if (assoc(p, line, sizeof(line))) {
        scat(line, " ", sizeof(line));
        scat(line, p, sizeof(line));
    } else {
        err("Diesem Dateityp ist keine Anwendung zugeordnet.\n"
            "Datei/Zuordnen legt eine fest.");
        return;
    }
    GuiOemToAnsi(line, an);
    run(an);
}
static void list_open(void)
{
    WORD i = lcur;
    if (i >= nent)
        return;
    if (de[i].attr == UPDIR) {
        if (tsel)
            tree_select(tree_parent(tsel));
        return;
    }
    full(path, i);
    if (de[i].attr & 0x10) {
        if (kind) {                             /* Suchergebnis: neues Fenster */
            DosSelectDisk(up(path[0]) - 'A');
            new_window(path);
            return;
        }
        i = tree_find(path, 1);
        if (i != 0xFFFF)
            tree_select(i);
        return;
    }
    open_file(path, 0);
}
static void cmd_edit(void)
{
    WORD i = lcur;
    if (!W || i >= nent || (de[i].attr & 0x10))
        return;
    full(path, i);
    scopy(line, "NOTEPAD.EXE ", sizeof(line));
    scat(line, path, sizeof(line));
    GuiOemToAnsi(line, an);
    run(an);
}
static void cmd_run(void)
{
    d1[0] = 0;
    if (W && lcur < nent && !(de[lcur].attr & 0x10)) {
        full(path, lcur);
        GuiOemToAnsi(path, d1);
    }
    if (!ask("Ausf\xFChren", "&Befehlszeile:", 0) || !d1[0])
        return;
    run(d1);
}
static void cmd_assoc(void)
{
    char ext[8];
    const char __far *x;
    short k = 0;
    if (!W || lcur >= nent || (de[lcur].attr & 0x10)) {
        err("Bitte eine Datei ausw\xE4hlen.");
        return;
    }
    x = fext(DNAME(lcur));
    while (*x && k < 7)
        ext[k++] = up(*x++);
    ext[k] = 0;
    if (!k) {
        err("Die Datei hat keine Erweiterung.");
        return;
    }
    d1[0] = 0;
    if (GuiGetProfile("WIN.INI", "Extensions", ext, "", line, sizeof(line)) > 0) {
        char *p = line;
        while (*p && *p != ' ' && *p != '^') p++;
        *p = 0;
        scopy(d1, line, sizeof(d1));
    }
    scopy(an, "Dateien mit der Erweiterung ", sizeof(an));
    scat(an, ext, sizeof(an));
    if (!ask("Zuordnen", "&Zuordnen zu (leer = keine Zuordnung):", an))
        return;
    if (d1[0]) {
        scopy(line, d1, sizeof(line));
        scat(line, " ^.", sizeof(line));
        scat(line, ext, sizeof(line));
        GuiWriteProfile("WIN.INI", "Extensions", ext, line);
    } else
        GuiWriteProfile("WIN.INI", "Extensions", ext, 0);
    GuiInvalidateRect(hlist, 0, 1);
}
/* Muster ohne Punkt gilt fuer jede Endung, wie bei DIR ("brief*" fand
   sonst BRIEF.TXT nicht, 26.12.2026) */
static void anyext(char *p, unsigned max)
{
    const char *q;
    for (q = p; *q; q++)
        if (*q == '.')
            return;
    scat(p, ".*", max);
}
/* Dateien auswaehlen nach Muster (Dialog wiederholt bis Schliessen) */
static void cmd_select(void)
{
    WORD i;
    if (!W)
        return;
    scopy(d1, "*.*", sizeof(d1));
    for (;;) {
        dret = 0;
        dlg("Dateien ausw\xE4hlen", 230, 64);
        dstatic(8, 8, 150, "&Datei(en):");
        dedit(8, 20, 156, 11);
        DlgItem(&db, 172, 6, 50, 14, 31, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "&Ausw\xE4hlen");
        DlgItem(&db, 172, 24, 50, 14, 32, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "A&bw\xE4hlen");
        DlgItem(&db, 172, 42, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON",
                "Schlie\xDF" "en");
        GuiDialogBox(tpl, db.n, hmain, dproc, 0);
        if (dret != 31 && dret != 32)
            break;
        GuiAnsiToOem(d1, line);
        anyext(line, sizeof(line));
        for (i = 0; i < nent; i++) {
            if (de[i].attr == UPDIR)
                continue;
            fcpy(an, DNAME(i), sizeof(an));
            if (match(base_name(an), line))
                de[i].sel = (BYTE)(dret == 31);
        }
        GuiInvalidateRect(hlist, 0, 1);
        GuiUpdateWindow(hlist);
        status_inval();
    }
}

/* ---- Suchen ------------------------------------------------------------------ */
static char spat[64];
static short sdeep;
static struct dw *sw;
static int search_visit(char *p, struct fapi_dirent *x, int what, int depth)
{
    struct dw *ow = W;
    WORD k;
    (void)depth;
    if (what == WT_LEAVE)
        return 0;
    if (match(x->name, spat)) {
        W = sw;
        e.attr = x->attr; e.size = x->size; e.date = x->date; e.time = x->time;
        k = ent_add(p);
        W = ow;
        if (!k)
            return WT_STOP;
    }
    return what == WT_DIR && sdeep ? WT_DESCEND : 0;
}
static void cmd_search(void)
{
    static char start[FAPI_PATHLEN];
    if (!W)
        return;
    scopy(d1, "*.*", sizeof(d1));
    GuiOemToAnsi(cwd, d2);
    dchk = 1;
    dlg("Suchen", 240, 88);
    dstatic(8, 8, 60, "&Suchen nach:");
    dedit(70, 6, 162, 11);
    dstatic(8, 26, 60, "&Beginnen in:");
    dedit(70, 24, 162, 12);
    dcheck(8, 44, 220, 21, "&Alle Unterverzeichnisse durchsuchen");
    if (dbuttons(64, 240, "OK") != IDOK || !d1[0])
        return;
    d1[sizeof(spat) - 3] = 0;                   /* Platz fuer anyext     */
    GuiAnsiToOem(d1, spat);
    anyext(spat, sizeof(spat));
    GuiAnsiToOem(d2, line);
    if (abs_path(line, start) || !is_dir(start)) {
        err("Der Startordner ist ung\xFCltig.");
        return;
    }
    sdeep = dchk & 1;
    newslot = -2;                               /* new_window: Suchfenster */
    new_window(start);
    if (!W || !kind)
        return;
    sw = W;
    busy(1);
    walk_tree(start, search_visit);
    busy(0);
    W = sw;
    esort();
    if (!nent) {
        GuiSendMessage(hclient, WM_MDIDESTROY, W->h, 0);
        msg("Es wurden keine entsprechenden Dateien gefunden.", MB_OK | MB_ICONINFORMATION);
        return;
    }
    scopy(line, "Suchergebnis: ", sizeof(line));
    GuiOemToAnsi(start, an);
    scat(line, an, sizeof(line));
    if (slen(an) > 3)
        scat(line, "\\", sizeof(line));
    scat(line, d1, sizeof(line));
    GuiSetWindowText(W->h, line);
    lcur = lanch = 0;
    de[0].sel = 1;
    list_size();
    GuiInvalidateRect(hlist, 0, 1);
    status_inval();
}
static void cmd_goto(void)
{
    WORD n;
    if (!W)
        return;
    GuiOemToAnsi(cwd, d1);
    if (!ask("Gehe ins Verzeichnis", "&Verzeichnis:", 0) || !d1[0])
        return;
    GuiAnsiToOem(d1, line);
    if (abs_path(line, path) || !is_dir(path)) {
        err("Dieses Verzeichnis gibt es nicht.");
        return;
    }
    if (kind) {
        DosSelectDisk(up(path[0]) - 'A');
        new_window(path);
        return;
    }
    if (up(path[0]) != up(cwd[0])) {
        DosSelectDisk(up(path[0]) - 'A');
        scopy(cwd, path, sizeof(cwd));
        tree_init();
        return;
    }
    n = tree_find(path, 1);
    if (n != 0xFFFF)
        tree_select(n);
}

/* ---- Zwischenablage ------------------------------------------------------- */
static void cmd_clip(int cut)
{
    static char txt[512];
    const char *p;
    WORD k;
    char __far *c;
    if (!get_sel())
        return;
    if (!clipseg) {
        WORD s = DosAllocSeg(sizeof(sl));
        if (FAPI_FAILED(s))
            return;
        clipseg = s;
    }
    c = MK_FP(clipseg, 0);
    for (k = 0; k < sln; k++)
        c[k] = sl[k];
    cliplen = sln;
    clipcut = cut;
    p = sl;
    txt[0] = 0;
    for (k = 0; k < slc; k++, p = sl_next(p)) {     /* Text: Pfade je Zeile */
        if (slen(txt) + slen(p) + 3 > sizeof(txt))
            break;
        scat(txt, p, sizeof(txt));
        scat(txt, "\r\n", sizeof(txt));
    }
    DosClipPut(0, txt, slen(txt));
}
static void cmd_paste(void)
{
    char __far *c;
    WORD k;
    if (!W || kind || !clipseg || !cliplen)
        return;
    c = MK_FP(clipseg, 0);
    sln = cliplen;
    slc = 0;
    for (k = 0; k < cliplen; k++) {
        sl[k] = c[k];
        if (!sl[k]) slc++;
    }
    scopy(path, cwd, sizeof(path));
    if (GuiGetFocus() == htree && tsel < ntn)
        tree_path(tsel, path);
    do_xfer(clipcut, path);
    if (clipcut)
        cliplen = 0;
}

/* ---- Datentraeger ----------------------------------------------------------- */
static void cmd_label(void)
{
    static struct fapi_label lb;
    short d;
    if (!W)
        return;
    d = up(cwd[0]) - 'A';
    d1[0] = 0;
    if (!DosLabel(d, &lb, 0))
        GuiOemToAnsi(lb.label, d1);
    if (!ask("Datentr\xE4ger benennen", "&Bezeichnung:", 0))
        return;
    GuiAnsiToOem(d1, line);
    if (DosLabel(d, &lb, line))
        err("Fehler beim Benennen des Datentr\xE4gers.");
    GuiInvalidateRect(hmain, 0, 1);
}
static void cmd_diskcopy(void)
{
    if (!W)
        return;
    scopy(d1, "A: A:", sizeof(d1));
    if (!ask("Datentr\xE4ger kopieren", "&Quell- und Ziellaufwerk:", 0) || !d1[0])
        return;
    if ((conf & 16) && msg("Der Zieldatentr\xE4ger wird \xFC" "berschrieben. Fortfahren?",
                           MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
        return;
    scopy(line, "CMD.EXE /C DISKCOPY ", sizeof(line));  /* eigene Sitzung, mit PAUSE */
    scat(line, d1, sizeof(line));
    scat(line, " & PAUSE", sizeof(line));
    run(line);
}

/* ---- Laufwerke ------------------------------------------------------------- */
static void drives(void)
{
    static struct fapi_fsinfo fs;
    short d;
    ndrv = 0;
    for (d = 0; d < 26; d++) {
        if (FAPI_FAILED(DosQFSInfo(d, &fs)))
            continue;
        drv[ndrv++] = d;
        dkind[d] = d < 2 ? 0 : fs.bsize == 2048 ? 2 : (fs.flags & 0x20) ? 3
                 : (fs.flags & (FSI_REMOVABLE | 0x10)) ? 4 : 1;
    }
}
/* ---- Datentraeger formatieren (6.9) -------------------------------------------
 * Aufbau wie "Datentraeger formatieren" von Windows NT: Laufwerk, Speicher-
 * kapazitaet, Bezeichnung, QuickFormat; bei Platten dazu das Dateisystem.
 * FORMAT.EXE arbeitet losgeloest, ein Thread liest seine Ausgabe aus einer
 * Pipe, das Fortschrittsfenster holt sie ab (wie DISKMAN). */
#define F_DRV   41
#define F_CAP   42
#define F_LBL   43
#define F_FS    44
#define F_QUICK 45
#define F_SYS   46
#define F_HELP  47
#define F_TEXT  48
#define F_BAR   49
static const char *const ffs[] = { "FAT", "FAT32", "HPFS", "EXT2", "EXT3" };
static const WORD fcap[] = { 2880, 1440, 1200, 720, 360 };
/* je CMOS-Typ (0-5), was Laufwerk und FORMAT koennen: Bit n = fcap[n] */
static const BYTE fcan[] = { 0, 0x10, 0x14, 0x08, 0x0A, 0x0B };
static struct fapi_sysinfo fsi;
static struct {
    short drv, cap, quick, sys;         /* drv -1 = noch nichts gewaehlt  */
    WORD fs;                            /* Platz in ffs, 0xFFFF Diskette  */
    char lbl[12];                       /* OEM                            */
} ff = { -1 };
static short fdl[26], nfdl;             /* Laufwerke der Liste            */
static BYTE fcl[5], fsl[5];             /* Plaetze in fcap/ffs je Zeile   */
static WORD ffl;                        /* FSI_* des gewaehlten Laufwerks */

static short startdrv(void)
{
    static char cs[FAPI_PATHLEN];
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) && cs[1] == ':')
        return up(cs[0]) - 'A';
    return 2;
}
static int same_fs(const char *a, WORD i)
{
    return eqi(a, ffs[i]) || (i == 3 && eqi(a, "EXT"));
}
static void fmt_drive(HWND h, short d)  /* Listen zum Laufwerk fuellen    */
{
    static struct fapi_fsinfo fs;
    static char s[24];
    HWND c = GuiGetDlgItem(h, F_CAP), f = GuiGetDlgItem(h, F_FS);
    WORD i, n = 0, sel = 0;
    int flop, raw, lin;
    GuiSendMessage(c, CB_RESETCONTENT, 0, 0);
    GuiSendMessage(f, CB_RESETCONTENT, 0, 0);
    if (FAPI_FAILED(DosQFSInfo(d | QFS_NOPROBE, &fs)))
        fs.fsname[0] = 0;
    ffl = fs.flags;
    flop = (fs.flags & FSI_REMOVABLE) != 0;
    if (flop) {
        WORD t = d < 2 ? fsi.fdtype[d] : 0;
        for (i = 0; i < 5; i++) {
            if (!(fcan[t > 5 ? 5 : t] & (1 << i)))
                continue;
            fcl[n++] = (BYTE)i;
            if (i < 3) {                        /* "1,44 MB"             */
                scopy(s, i == 0 ? "2,88 MB" : i == 1 ? "1,44 MB" : "1,2 MB", sizeof(s));
            } else {
                utoa_(s, fcap[i]);
                scat(s, " KB", sizeof(s));
            }
            GuiSendMessageStr(c, CB_ADDSTRING, 0, s);
            if (d == ff.drv && ff.cap == (short)fcap[i])
                sel = n - 1;
        }
        if (!n)
            GuiSendMessageStr(c, CB_ADDSTRING, 0, "Standard");
        GuiSendMessageStr(f, CB_ADDSTRING, 0, "FAT");
        GuiSendMessage(f, CB_SETCURSEL, 0, 0);
    } else {
        fmtnum(s, fs.sectors >= 20480UL ? fs.sectors >> 11 : fs.sectors >> 1);
        scat(s, fs.sectors >= 20480UL ? " MB" : " KB", sizeof(s));
        GuiSendMessageStr(c, CB_ADDSTRING, 0, s);
        raw = eqi(fs.fsname, "RAW");
        /* FAT in einer Partition vom Typ HPFS oder Linux haengt der Kernel
           beim naechsten Start nicht ein (blkmnt.c); den Typ aendert der
           Festplatten-Manager. HPFS und ext setzen ihn selbst. */
        lin = !(fs.flags & FSI_GPT) && (fs.ptype == 0x07 || fs.ptype == 0x83);
        for (i = 0; i < 5; i++) {
            if ((i < 2 && lin) || (i == 0 && fs.sectors >= 4194304UL) ||
                (i == 1 && fs.sectors < 67584UL))
                continue;
            fsl[n++] = (BYTE)i;
            GuiSendMessageStr(f, CB_ADDSTRING, 0, ffs[i]);
        }
        for (i = n; i-- > 0; )                  /* Vorgabe: wie bisher,  */
            if (d == ff.drv && ff.fs != 0xFFFF ? fsl[i] == (BYTE)ff.fs :  /* leer nach Typ */
                raw ? fsl[i] == (fs.flags & FSI_GPT ? (fs.sectors >= 1048576UL) :
                                 fs.ptype == 0x07 ? 2 : fs.ptype == 0x83 ? 3 :
                                 fs.ptype == 0x0B || fs.ptype == 0x0C) :
                same_fs(fs.fsname, fsl[i]))
                sel = i;
        GuiSendMessage(f, CB_SETCURSEL, sel, 0);
        sel = 0;
    }
    GuiSendMessage(c, CB_SETCURSEL, sel, 0);
    GuiEnableWindow(c, flop && n > 1);
    GuiEnableWindow(f, !flop);
    c = GuiGetDlgItem(h, F_SYS);                /* \DOS\SYSTEM der Platte */
    GuiEnableWindow(c, d >= 2);                 /* passt auf keine Diskette */
    if (d < 2)
        GuiCheckDlgButton(h, F_SYS, 0);
}
static long fmtproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD i, k;
    if (m == WM_INITDIALOG) {
        static char s[16];
        k = 0;
        for (i = 0; i < (WORD)nfdl; i++) {
            scopy(s, "Laufwerk ", sizeof(s));
            scat(s, "?:", sizeof(s));
            s[slen(s) - 2] = (char)('A' + fdl[i]);
            GuiSendMessageStr(GuiGetDlgItem(h, F_DRV), CB_ADDSTRING, 0, s);
            if (fdl[i] == ff.drv)
                k = i;
        }
        GuiSendDlgItemMessage(h, F_DRV, CB_SETCURSEL, k, 0);
        GuiSendDlgItemMessage(h, F_LBL, EM_LIMITTEXT, 11, 0);
        GuiCheckDlgButton(h, F_QUICK, ff.quick);
        GuiCheckDlgButton(h, F_SYS, ff.sys);
        fmt_drive(h, fdl[k]);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (wp == F_DRV && HIWORD(lp) == CBN_SELCHANGE) {
        k = (WORD)GuiSendDlgItemMessage(h, F_DRV, CB_GETCURSEL, 0, 0);
        if (k < (WORD)nfdl)
            fmt_drive(h, fdl[k]);
        return 1;
    }
    if (wp == F_HELP) {
        GuiHelp(h, HLP_WF_DISK);
        return 1;
    }
    if (wp == IDOK) {
        k = (WORD)GuiSendDlgItemMessage(h, F_DRV, CB_GETCURSEL, 0, 0);
        if (k >= (WORD)nfdl)
            return 1;
        ff.drv = fdl[k];
        ff.cap = 0;
        ff.fs = 0xFFFF;
        if (ffl & FSI_REMOVABLE) {
            k = (WORD)GuiSendDlgItemMessage(h, F_CAP, CB_GETCURSEL, 0, 0);
            if (k < 5 && ff.drv < 2 && fsi.fdtype[ff.drv])
                ff.cap = fcap[fcl[k]];
        } else {
            k = (WORD)GuiSendDlgItemMessage(h, F_FS, CB_GETCURSEL, 0, 0);
            if (k >= 5)
                return 1;
            ff.fs = fsl[k];
        }
        ff.quick = GuiIsDlgButtonChecked(h, F_QUICK) != 0;
        ff.sys = GuiIsDlgButtonChecked(h, F_SYS) != 0;
        GuiGetDlgItemText(h, F_LBL, d1, sizeof(d1));
        GuiAnsiToOem(d1, line);
        for (i = k = 0; line[i] && k < 11; i++)
            if (line[i] != '"')
                ff.lbl[k++] = line[i];
        ff.lbl[k] = 0;
    }
    if (wp == IDOK || wp == IDCANCEL) {
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static char fstk[768], frd[4], frb[256], flast[80], fcur[80];
static volatile WORD frh, frt;
static volatile BYTE frend;
static WORD fpipe, fpid, fncl, fpct;
static short fstop, frc;                /* frc: 0 laeuft, 1 gut, 2 Fehler */

static void freader(void)
{
    while (DosRead(fpipe, frd, 1) == 1) {
        while (((frh + 1) & 255) == frt)
            DosSleep(50);
        frb[frh] = frd[0];
        frh = (frh + 1) & 255;
    }
    frend = 1;
    DosExitThread(0);
}
static int fmt_start(void)              /* 0 = laeuft                     */
{
    static WORD hh[2];
    static struct fapi_thread t;
    WORD old, r;
    scopy(line, "C:\\DOS\\COMMAND\\FORMAT.EXE ?: /BACKUP", sizeof(line));
    line[0] = (char)('A' + startdrv());
    line[26] = (char)('A' + ff.drv);
    if (ff.cap) {
        scat(line, " /F:", sizeof(line));
        utoa_(line + slen(line), ff.cap);
    }
    if (ff.fs != 0xFFFF) {
        scat(line, " /FS:", sizeof(line));
        scat(line, ffs[ff.fs], sizeof(line));
    }
    if (ff.quick)
        scat(line, " /Q", sizeof(line));
    if (ff.sys)
        scat(line, " /S", sizeof(line));
    if (ff.lbl[0]) {
        scat(line, " /V:\"", sizeof(line));
        scat(line, ff.lbl, sizeof(line));
        scat(line, "\"", sizeof(line));
    }
    if (FAPI_FAILED(DosPipe(hh)))
        return -1;
    old = DosDup(1);
    DosDup2(hh[1], 1);
    r = DosExecPgm(line, EXEC_DETACH | EXEC_PID);
    if (!FAPI_FAILED(old)) {
        DosDup2(old, 1);
        DosClose(old);
    }
    DosClose(hh[1]);
    if (FAPI_FAILED(r) || !(r & EXEC_PIDRET)) {
        DosClose(hh[0]);
        return -1;
    }
    fpid = r & ~EXEC_PIDRET;
    fpipe = hh[0];
    frh = frt = fncl = fpct = 0;
    frend = 0;
    flast[0] = 0;
    fstop = frc = 0;
    t.ip = (WORD)freader;
    t.cs = 0;
    t.sp = (WORD)&fstk[sizeof(fstk)];
    t.ss = t.ds = 0;
    if (FAPI_FAILED(DosCreateThread(&t)))
        frend = 1;
    return 0;
}
static void fmt_bar(HWND h)
{
    HWND b = GuiGetDlgItem(h, F_BAR);
    RECT r;
    short w, x;
    HDC dc;
    GuiGetClientRect(b, &r);
    w = r.right;
    x = (short)((WORD)w * fpct / 100);      /* w < 655: 16 Bit genuegen  */
    dc = GuiGetDC(b);
    r.right = x;
    GuiFillRect(dc, &r, hbrush);
    r.left = x;
    r.right = w;
    GuiFillRect(dc, &r, GuiGetStockObject(WHITE_BRUSH));
    GuiReleaseDC(b, dc);
}
static void fmt_drain(HWND h)           /* letzte Zeile und Prozentwert   */
{
    WORD v, i;
    int ch = 0;
    char c;
    while (frt != frh) {
        c = frb[frt];
        frt = (frt + 1) & 255;
        if (c == '\r' || c == '\n') {
            if (fncl) {
                fcur[fncl] = 0;
                scopy(flast, fcur, sizeof(flast));
                ch = 1;
            }
            fncl = 0;
        } else if (c == ' ' && fncl && fcur[fncl - 1] == '?')
            fncl = 0;                           /* Frage ohne Zeilenende */
        else if (fncl < sizeof(fcur) - 1)
            fcur[fncl++] = c;
    }
    if (!ch)
        return;
    GuiOemToAnsi(flast, an);
    GuiSetDlgItemText(h, F_TEXT, skip(an));
    for (i = 0; flast[i] == ' '; i++)
        ;
    for (v = 0; flast[i] >= '0' && flast[i] <= '9' && v < 1000; i++)
        v = v * 10 + (flast[i] - '0');
    if (i && v <= 100 && flast[i] == ' ' && up(flast[i + 1]) == 'P') {
        fpct = v;
        fmt_bar(h);
    }
}
static long runproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static struct fapi_cwait cw;
    static WORD n;
    WORD r;
    (void)lp;
    switch (m) {
    case WM_INITDIALOG:
        n = 0;
        GuiSetTimer(h, 1, 100);
        return 1;
    case WM_TIMER:
        fmt_drain(h);
        if (++n % 10 == 1)                      /* war etwas darueber?   */
            fmt_bar(h);
        if (!frend || frt != frh)
            return 1;
        cw.pid = fpid;
        r = fapi_call(FAPI_CWAIT, (WORD)&cw, CW_NOWAIT, 0);
        if (r == FAPI_ERR_AGAIN)
            return 1;
        DosClose(fpipe);
        frc = r || cw.rcab ? 2 : 1;
        GuiKillTimer(h, 1);
        GuiEndDialog(h, 1);
        return 1;
    case WM_COMMAND:
        if (wp == IDCANCEL && !fstop) {
            fstop = 1;
            GuiEnableWindow(GuiGetDlgItem(h, IDCANCEL), 0);
            fmt_kill(fpid - 1);         /* PID = Platz + 1      */
        }
        return 1;
    }
    return 0;
}
/* Fenster auf dem formatierten Laufwerk: Stamm neu lesen */
static void fmt_shown(short d)
{
    struct dw *ow = W;
    short k;
    for (k = 0; k < NWIN; k++) {
        if (!dws[k].h || dws[k].x_kind || up(dws[k].x_cwd[0]) - 'A' != d)
            continue;
        W = &dws[k];
        cwd[3] = 0;                             /* "A:\"                 */
        tree_init();
    }
    W = ow;
    drives();
    GuiInvalidateRect(hmain, 0, 1);
}
static void cmd_format(void)
{
    static struct fapi_fsinfo fs;
    static char dn[8];
    short k, d, sd = startdrv();
    DosSysInfo(&fsi);
    for (;;) {
        nfdl = 0;
        for (k = 0; k < ndrv; k++) {            /* kein Netz, keine CD,  */
            d = drv[k];                         /* nicht das Startlaufwerk */
            if (d != sd && !FAPI_FAILED(DosQFSInfo(d | QFS_NOPROBE, &fs)) && fs.bsize == 512 &&
                !(fs.flags & (FSI_REMOTE | FSI_READONLY)))
                fdl[nfdl++] = d;
        }
        if (!nfdl) {
            err("Kein Laufwerk, das sich formatieren l\xE4\xDFt.");
            return;
        }
        dlg("Datentr\xE4ger formatieren", 212, 114);
        dstatic(6, 8, 64, "&Datentr\xE4ger in:");
        DlgItem(&db, 74, 6, 74, 90, F_DRV, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
        dstatic(6, 24, 68, "&Speicherkapazit\xE4t:");
        DlgItem(&db, 74, 22, 74, 60, F_CAP, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
        DlgItem(&db, 6, 39, 142, 70, 0xFFFF, BS_GROUPBOX, "BUTTON", "Optionen");
        dstatic(12, 52, 50, "&Bezeichnung:");
        dedit(66, 50, 76, F_LBL);
        dstatic(12, 67, 50, "Da&teisystem:");
        DlgItem(&db, 66, 65, 76, 66, F_FS, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
        dcheck(12, 81, 130, F_QUICK, "Quick&Format");
        dcheck(12, 94, 130, F_SYS, "S&ystemdateien \xFC" "bertragen");
        DlgItem(&db, 156, 6, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
        DlgItem(&db, 156, 23, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
        DlgItem(&db, 156, 43, 50, 14, F_HELP, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Hilfe");
        if (GuiDialogBox(tpl, db.n, hmain, fmtproc, 0) != IDOK)
            return;
        scopy(dn, "?:", sizeof(dn));
        dn[0] = (char)('A' + ff.drv);
        /* Platten immer nachfragen: FORMAT tut es mit /BACKUP nicht mehr */
        if ((conf & 16) || !(ffl & FSI_REMOVABLE)) {
            scopy(line, "Beim Formatieren gehen ALLE Daten auf dem Datentr\xE4ger verloren.\n\nLaufwerk ",
                  sizeof(line));
            scat(line, dn, sizeof(line));
            scat(line, " jetzt formatieren?", sizeof(line));
            if (msg(line, MB_YESNO | MB_ICONEXCLAMATION | 0x100) != IDYES)      /* Nein */
                return;
        }
        if (fmt_start()) {
            err("FORMAT.EXE l\xE4\xDFt sich nicht starten.");
            return;
        }
        dlg("Formatieren", 190, 60);
        DlgItem(&db, 8, 8, 174, 10, F_TEXT, SS_LEFT, "STATIC", "Bitte warten...");
        DlgItem(&db, 8, 24, 174, 10, F_BAR, SS_LEFT | WS_BORDER, "STATIC", "");
        DlgItem(&db, 70, 41, 50, 14, IDCANCEL, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
        GuiDialogBox(tpl, db.n, hmain, runproc, 0);
        fmt_shown(ff.drv);
        if (fstop) {
            err("Das Formatieren wurde abgebrochen. Der Datentr\xE4ger ist so nicht verwendbar.");
            return;
        }
        if (frc == 2) {
            scopy(line, "Der Datentr\xE4ger wurde nicht formatiert.\n\n", sizeof(line));
            GuiOemToAnsi(flast, an);
            scat(line, skip(an), sizeof(line));
            err(line);
            return;
        }
        if (!(ffl & FSI_REMOVABLE)) {
            msg("Das Formatieren ist abgeschlossen.", MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (msg("Das Formatieren ist abgeschlossen.\n\nWeitere Diskette formatieren?",
                MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
    }
}
static void set_drive(short d)
{
    static struct fapi_fsinfo fs;
    if (!W)
        return;
    if (!FAPI_FAILED(DosQFSInfo(d, &fs)) && (fs.flags & FSI_NOMEDIA)) {
        err("Laufwerk nicht bereit - kein Datentr\xE4ger eingelegt.");
        return;
    }
    if (!FAPI_FAILED(DosQFSInfo(d, &fs)) && fs.bsize == 2048 && !fs.sectors) {
        err("Keine Dateien auf dieser CD (Audio-CD?). Abspielen mit dem CD-Spieler "
            "oder dem Medienplayer.");
        return;
    }
    if (FAPI_FAILED(DosSelectDisk(d))) {
        err("Fehler beim Ausw\xE4hlen des Laufwerks.");
        return;
    }
    if (kind) {                                 /* Suchfenster: neues Fenster */
        DosQCurDir(path2);
        new_window(path2);
        return;
    }
    DosQCurDir(cwd);
    tree_init();
}
static void cmd_drives(void)
{
    short k;
    an[0] = 0;
    scopy(an, "Vorhanden:", sizeof(an));
    for (k = 0; k < ndrv; k++) {
        char s[4];
        s[0] = ' '; s[1] = (char)('A' + drv[k]); s[2] = ':'; s[3] = 0;
        scat(an, s, sizeof(an));
    }
    d1[0] = 0;
    if (!ask("Laufwerk ausw\xE4hlen", "&Laufwerk:", an) || !d1[0])
        return;
    if (act())
        set_drive(up(d1[0]) - 'A');
}
static void drive_paint(HDC dc)
{
    static struct fapi_label lb;
    struct dw *ow = W;
    short k, x, cdrv = -1;
    RECT r;
    char s[2];
    if (act())
        cdrv = up(cwd[0]) - 'A';
    W = ow;
    GuiSetBkMode(dc, TRANSPARENT);
    for (k = 0; k < ndrv; k++) {
        x = 4 + k * DBW;
        r.left = x; r.top = 4; r.right = x + DBW - 3; r.bottom = dbh - 4;
        if (drv[k] == cdrv) {
            GuiFillRect(dc, &r, GuiGetStockObject(WHITE_BRUSH));
            GuiFrameRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
        }
        if (drv[k] == drvmark)
            hilite(dc, &r, 0, 0, 1);
        draw_drive(dc, x + 3, dbh / 2, dkind[drv[k]]);
        s[0] = (char)('a' + drv[k]);
        s[1] = 0;
        GuiTextOut(dc, x + 23, (dbh - th) / 2, s, 1);
    }
    if (cdrv >= 0) {                            /* Bezeichnung dahinter  */
        line[0] = (char)('A' + cdrv); line[1] = ':'; line[2] = ' '; line[3] = 0;
        if (!DosLabel(cdrv, &lb, 0) && lb.label[0]) {
            scat(line, "[", sizeof(line));
            GuiOemToAnsi(lb.label, an);
            scat(line, an, sizeof(line));
            scat(line, "]", sizeof(line));
        }
        GuiTextOut(dc, 10 + ndrv * DBW, (dbh - th) / 2, line, slen(line));
    }
}
static void drivebar_inval(void)
{
    RECT r;
    GuiGetClientRect(hmain, &r);
    r.bottom = dbh;
    GuiInvalidateRect(hmain, &r, 1);
}

/* ---- Ziehen und Ablegen ----------------------------------------------------- */
/* Ziel unter dem Bildschirmpunkt p: Fenster *tw und Stelle *ti
   (>= 0 Listeneintrag, -1 Liste allgemein, -2-n Baumknoten n),
   Laufwerk der Leiste: *tw = 0, *ti = -100-d. Nichts: *tw = 0, -1000. */
static void drop_at(POINT p, struct dw **tw, short *ti)
{
    struct dw *ow = W;
    short k;
    HWND c;
    RECT r;
    POINT q;
    *tw = 0;
    *ti = -1000;
    q = p;
    GuiScreenToClient(hmain, &q);
    GuiGetClientRect(hmain, &r);
    if (dbar && q.y >= 0 && q.y < dbh && q.x >= 4 && q.x < r.right) {
        k = (q.x - 4) / DBW;
        if (k < ndrv)
            *ti = -100 - drv[k];
        return;
    }
    /* von oben nach unten: ein verdecktes Fenster ist kein Ziel (bis
       31.12.2026 gewann das zuerst geoeffnete) */
    for (c = GuiGetWindow(hclient, 5); c; c = GuiGetWindow(c, 2)) {
        struct dw *d = wof(c);
        GuiGetWindowRect(c, &r);
        if (!GuiIsWindowVisible(c) || p.x < r.left || p.x >= r.right || p.y < r.top ||
            p.y >= r.bottom)
            continue;
        if (!d || GuiIsIconic(c))
            break;
        W = d;
        if (view != 2 && !kind) {
            GuiGetWindowRect(htree, &r);
            if (p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom) {
                WORD n;
                q = p;
                GuiScreenToClient(htree, &q);
                n = ttop + (WORD)(q.y / rh);
                if (q.y >= 0 && n < ntn) {
                    *tw = d;
                    *ti = -2 - (short)n;
                }
                break;
            }
        }
        if (view != 1 || kind) {
            GuiGetWindowRect(hlist, &r);
            if (p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom) {
                short i;
                q = p;
                GuiScreenToClient(hlist, &q);
                i = list_hit(q.x, q.y);
                if (i >= 0 && !(de[i].attr & 0x10)) {   /* Datei: nur Programme */
                    fcpy(line, DNAME(i), sizeof(line));
                    if (!ext_is(line, progs))
                        i = -1;
                }
                if (kind && i < 0)              /* Suchfenster ist kein Ziel */
                    break;
                *tw = d;
                *ti = i;
                break;
            }
        }
        break;
    }
    W = ow;
}
static void drop_inval(struct dw *d)
{
    struct dw *ow = W;
    W = d;
    if (d->x_dropi <= -2 && d->x_dropi > -1000)
        GuiInvalidateRect(htree, 0, 1);
    else if (d->x_dropi > -1000)
        GuiInvalidateRect(hlist, 0, 1);
    W = ow;
}
static void drop_mark(struct dw *tw, short ti)
{
    short dm = !tw && ti <= -100 && ti > -1000 ? -100 - ti : -1;
    if (tw == dtw && (!tw || tw->x_dropi == ti) && dm == drvmark)
        return;
    if (dtw) {                                  /* alte Markierung weg   */
        drop_inval(dtw);
        dtw->x_dropi = -1000;
    }
    dtw = tw;
    if (tw) {
        tw->x_dropi = ti;
        drop_inval(tw);
    }
    if (dm != drvmark) {
        drvmark = dm;
        drivebar_inval();
    }
}
static void drag_move(void)
{
    POINT p;
    struct dw *tw;
    short ti;
    GuiGetCursorPos(&p);
    drop_at(p, &tw, &ti);
    if (tw == dsrc && !dfrom_tree && ti == -1)   /* eigene Liste: nichts */
        tw = 0, ti = -1000;
    if ((tw || ti == -1000) && GuiDropFiles(0, 0))   /* fremdes Fenster davor */
        tw = 0, ti = -1000;
    drop_mark(tw, ti);
}
static void drag_end(void)
{
    static char dst[FAPI_PATHLEN], par[FAPI_PATHLEN];
    struct dw *tw, *ow = W;
    POINT p;
    short ti, op;
    int ctrl = GuiGetKeyState(VK_CONTROL) < 0;
    int mv = GuiGetKeyState(VK_SHIFT) < 0 || GuiGetKeyState(VK_MENU) < 0;
    GuiGetCursorPos(&p);
    drop_at(p, &tw, &ti);
    drop_mark(0, -1000);
    dragging = 0;
    W = dsrc;
    if (!W || !W->h)
        goto out;
    if (dfrom_tree) {                           /* Quelle: Ordner im Baum */
        if (!tsel)
            goto out;
        tree_path(tsel, sl);
        sln = slen(sl) + 1;
        slc = 1;
    } else if (!get_sel())
        goto out;
    if (GuiDropFiles(sl, sln))                  /* anderes Programm      */
        goto out;
    if (!tw && ti <= -100 && ti > -1000) {      /* Laufwerk: dessen Ordner */
        short d = -100 - ti, c = DosQCurDisk();
        if (FAPI_FAILED(DosSelectDisk(d)) || FAPI_FAILED(DosQCurDir(dst))) {
            DosSelectDisk(c);
            goto out;
        }
        DosSelectDisk(c);
        DosChDir(cwd);
    } else if (tw) {
        W = tw;
        if (ti <= -2)
            tree_path((WORD)(-2 - ti), dst);
        else if (ti >= 0 && de[ti].attr == UPDIR)
            parent_of(cwd, dst);
        else if (ti >= 0 && (de[ti].attr & 0x10))
            full(dst, ti);
        else if (ti >= 0) {                     /* Ablegen auf ein Programm */
            full(par, ti);
            W = dsrc;
            open_file(par, sl);
            goto out;
        } else
            scopy(dst, cwd, sizeof(dst));
        W = dsrc;
    } else
        goto out;
    parent_of(sl, par);
    if (eqi(par, dst) || eqi(sl, dst))          /* schon dort            */
        goto out;
    op = ctrl ? 0 : mv ? 1 : up(sl[0]) == up(dst[0]);
    if (conf & 8) {
        sel_names(an, 160);
        scopy(line, op ? "Sollen die folgenden Dateien verschoben werden?\n\n"
                       : "Sollen die folgenden Dateien kopiert werden?\n\n", sizeof(line));
        scat(line, an, sizeof(line));
        scat(line, "\n\nnach ", sizeof(line));
        GuiOemToAnsi(dst, an);
        scat(line, an, sizeof(line));
        if (GuiMessageBox(hmain, line, "Mausaktion best\xE4tigen",
                          MB_YESNO | MB_ICONQUESTION) != IDYES)
            goto out;
    }
    do_xfer(op, dst);
out:
    W = ow;
    if (W && !W->h)
        W = 0;
}

/* ---- Fensterprozeduren: Baum ---------------------------------------------- */
static void tree_key(WORD vk)
{
    WORD i = tsel;
    switch (vk) {
    case VK_UP: if (i > 0) i--; break;
    case VK_DOWN: if (i + 1 < ntn) i++; break;
    case VK_HOME: i = 0; break;
    case VK_END: i = ntn - 1; break;
    case VK_PRIOR: i = i > (WORD)tvis ? i - tvis : 0; break;
    case VK_NEXT: i += tvis; if (i >= ntn) i = ntn - 1; break;
    case VK_ADD:
        tree_expand(i);
        tree_show();
        return;
    case VK_RIGHT:
        if (!(tn[i].fl & TF_OPEN)) {
            tree_expand(i);
            tree_show();
            return;
        }
        if (i + 1 < ntn && tn[i + 1].lev > tn[i].lev)
            i++;
        break;
    case VK_SUBTRACT:
        if (tn[i].fl & TF_OPEN) {
            tree_collapse(i);
            tree_show();
        }
        return;
    case VK_LEFT:
        if ((tn[i].fl & TF_OPEN) && i) {
            tree_collapse(i);
            tree_show();
            return;
        }
        i = tree_parent(i);
        break;
    case VK_RETURN:
        if (tn[i].fl & TF_OPEN)
            tree_collapse(i);
        else
            tree_expand(i);
        tree_show();
        return;
    default:
        if (vk >= 'A' && vk <= 'Z' && GuiGetKeyState(VK_CONTROL) >= 0) {
            WORD k;                             /* naechster mit Buchstabe */
            for (k = 1; k < ntn; k++) {
                WORD j = (i + k) % ntn;
                if (j && up(TNAME(j)[0]) == (char)vk) {
                    i = j;
                    break;
                }
            }
            break;
        }
        return;
    }
    if (i != tsel)
        tree_select(i);
}

static long treeproc2(HWND h, WORD m, WORD wp, DWORD lp)
{
    short x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    switch (m) {
    case WM_PAINT:
        tree_paint(h);
        return 0;
    case WM_SIZE:
        tvis = HIWORD(lp) / rh;
        if (tvis < 1) tvis = 1;
        tree_scroll();
        return 0;
    case WM_SETFOCUS:
        lastf = h;
    case WM_KILLFOCUS:
        GuiInvalidateRect(h, 0, 1);
        status_inval();
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        WORD i = ttop + (WORD)(y / rh);
        GuiSetFocus(h);
        if (y < 0 || i >= ntn)
            return 0;
        if (m == WM_LBUTTONDBLCLK) {
            tsel = i;
            tree_key(VK_RETURN);
            return 0;
        }
        if (i != tsel)
            tree_select(i);
        bx = x; by = y; bdown = 1;
        GuiSetCapture(h);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (bdown && !dragging && tsel &&
            (x - bx > 4 || bx - x > 4 || y - by > 4 || by - y > 4)) {
            dragging = 1;
            dfrom_tree = 1;
            dsrc = W;
        }
        if (dragging)
            drag_move();
        return 0;
    case WM_LBUTTONUP:
        if (bdown) {
            bdown = 0;
            GuiReleaseCapture();
            if (dragging)
                drag_end();
        }
        return 0;
    case WM_KEYDOWN:
        tree_key(wp);
        return 0;
    case WM_VSCROLL: {
        short t = (short)ttop;
        switch (wp) {
        case SB_LINEUP: t--; break;
        case SB_LINEDOWN: t++; break;
        case SB_PAGEUP: t -= tvis; break;
        case SB_PAGEDOWN: t += tvis; break;
        case SB_THUMBPOSITION:
        case SB_THUMBTRACK: t = (short)LOWORD(lp); break;
        case SB_TOP: t = 0; break;
        case SB_BOTTOM: t = (short)ntn; break;
        default: return 0;
        }
        if (t > (short)ntn - tvis) t = (short)ntn - tvis;
        if (t < 0) t = 0;
        if ((WORD)t != ttop) {
            ttop = t;
            tree_scroll();
            GuiInvalidateRect(h, 0, 1);
        }
        return 0;
    }
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
static long treeproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct dw *ow = W;
    long r;
    W = wof(h);
    r = W ? treeproc2(h, m, wp, lp) : GuiDefWindowProc(h, m, wp, lp);
    if (ow && !ow->h) ow = 0;
    W = ow;
    return r;
}

/* ---- Fensterprozeduren: Liste ------------------------------------------- */
static void list_key(WORD vk)
{
    WORD pg = vmode ? lrows : lrows * lcols;
    int ctrl = GuiGetKeyState(VK_CONTROL) < 0;
    if (!nent)
        return;
    switch (vk) {
    case VK_UP: if (lcur) list_move(lcur - 1); return;
    case VK_DOWN: list_move(lcur + 1); return;
    case VK_LEFT: if (vmode == 0 && lcur >= (WORD)lrows) list_move(lcur - lrows); return;
    case VK_RIGHT: if (vmode == 0) list_move(lcur + lrows); return;
    case VK_HOME: list_move(0); return;
    case VK_END: list_move(nent - 1); return;
    case VK_PRIOR: list_move(lcur > pg ? lcur - pg : 0); return;
    case VK_NEXT: list_move(lcur + pg); return;
    case VK_RETURN: list_open(); return;
    case ' ':
        if (lcur < nent && de[lcur].attr != UPDIR) {     /* Strg+Leertaste */
            de[lcur].sel ^= 1;
            lanch = lcur;
            list_inval(lcur);
            status_inval();
        }
        return;
    case 0xBF: case 0x6F:                       /* Strg+/ alles          */
        if (ctrl) sel_all(1);
        return;
    case 0xDC: case 0xDB:                       /* Strg+\ nichts         */
        if (ctrl) sel_all(0);
        return;
    case '7':                                   /* deutsch: / = Umschalt+7,
                                                   \ = AltGr+ß (0xDB)     */
        if (ctrl && GuiGetKeyState(VK_SHIFT) < 0) {
            sel_all(1);
            return;
        }
        break;
    }
    if (!ctrl && ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))) {
        WORD k;                                 /* naechster mit Buchstabe */
        for (k = 1; k <= nent; k++) {
            WORD j = (lcur + k) % nent;
            fcpy(tmpn, DNAME(j), sizeof(tmpn));
            if (up(base_name(tmpn)[0]) == (char)vk) {
                list_move(j);
                return;
            }
        }
    }
}

static long listproc2(HWND h, WORD m, WORD wp, DWORD lp)
{
    short x = (short)LOWORD(lp), y = (short)HIWORD(lp), i;
    switch (m) {
    case WM_PAINT:
        list_paint(h);
        return 0;
    case WM_SIZE:
        list_size();
        GuiInvalidateRect(h, 0, 1);
        return 0;
    case WM_SETFOCUS:
        lastf = h;
    case WM_KILLFOCUS:
        GuiInvalidateRect(h, 0, 1);
        status_inval();
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
        GuiSetFocus(h);
        i = list_hit(x, y);
        if (i < 0) {
            if (m == WM_LBUTTONDOWN && GuiGetKeyState(VK_CONTROL) >= 0) {
                sel_none();
                status_inval();
            }
            return 0;
        }
        if (m == WM_LBUTTONDOWN && GuiGetKeyState(VK_CONTROL) < 0) {
            if (de[i].attr != UPDIR)
                de[i].sel ^= 1;
            list_inval(lcur);
            lcur = lanch = i;
            list_inval(i);
        } else if (m == WM_LBUTTONDOWN && GuiGetKeyState(VK_SHIFT) < 0) {
            list_inval(lcur);
            lcur = i;
            sel_range(lanch, i);
        } else if (!de[i].sel) {
            sel_none();
            list_inval(lcur);
            lcur = lanch = i;
            de[i].sel = 1;
            list_inval(i);
        } else {
            list_inval(lcur);
            lcur = i;
            list_inval(i);
        }
        status_inval();
        if (m == WM_RBUTTONDOWN) {              /* Kontextmenue          */
            POINT p;
            p.x = x; p.y = y;
            GuiClientToScreen(h, &p);
            GuiTrackPopupMenu(ctxmenu, 0, p.x, p.y, hmain);
            return 0;
        }
        bx = x; by = y; bdown = 1;
        GuiSetCapture(h);
        return 0;
    case WM_LBUTTONDBLCLK:
        i = list_hit(x, y);
        if (i >= 0) {
            lcur = i;
            list_open();
        }
        return 0;
    case WM_MOUSEMOVE:
        if (bdown && !dragging && nsel() &&
            (x - bx > 4 || bx - x > 4 || y - by > 4 || by - y > 4)) {
            dragging = 1;
            dfrom_tree = 0;
            dsrc = W;
        }
        if (dragging)
            drag_move();
        return 0;
    case WM_LBUTTONUP:
        if (bdown) {
            bdown = 0;
            GuiReleaseCapture();
            if (dragging)
                drag_end();
            else if (GuiGetKeyState(VK_CONTROL) >= 0 && GuiGetKeyState(VK_SHIFT) >= 0) {
                i = list_hit(x, y);             /* Klick ohne Ziehen: nur er */
                if (i >= 0 && nsel() > 1) {
                    sel_none();
                    if (de[i].attr != UPDIR)
                        de[i].sel = 1;
                    lanch = i;
                    list_inval(i);
                    status_inval();
                }
            }
        }
        return 0;
    case WM_KEYDOWN:
        list_key(wp);
        return 0;
    case WM_VSCROLL:
    case WM_HSCROLL: {
        short t = (short)ltop, pg = vmode ? lrows : lcols;
        short mx = vmode ? (short)nent - lrows : ((short)nent + lrows - 1) / lrows - lcols;
        switch (wp) {
        case SB_LINEUP: t--; break;
        case SB_LINEDOWN: t++; break;
        case SB_PAGEUP: t -= pg; break;
        case SB_PAGEDOWN: t += pg; break;
        case SB_THUMBPOSITION:
        case SB_THUMBTRACK: t = (short)LOWORD(lp); break;
        case SB_TOP: t = 0; break;
        case SB_BOTTOM: t = mx; break;
        default: return 0;
        }
        if (t > mx) t = mx;
        if (t < 0) t = 0;
        if ((WORD)t != ltop) {
            ltop = t;
            list_size();
            GuiInvalidateRect(h, 0, 1);
        }
        return 0;
    }
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
static long listproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct dw *ow = W;
    long r;
    W = wof(h);
    r = W ? listproc2(h, m, wp, lp) : GuiDefWindowProc(h, m, wp, lp);
    if (ow && !ow->h) ow = 0;
    W = ow;
    return r;
}

/* ---- Verzeichnisfenster (MDI-Kinder) -------------------------------------- */
/* ---- Vorschaubilder von Filmen (docs/MEDIEN.md) ----------------------------
   Das Bild holt THUMB.EXE im Hintergrund; hier wird nur gewartet, gezeichnet
   und die letzten Bilder aufgehoben. Der Zeitgeber laeuft nur, solange
   etwas zu tun ist. */
static const char pvext[] = "MPG MPEG MPE M1V DAT AVI DIVX MP4 MOV M4V MKV WEBM QT 3GP F4V "
                            "FLV TS M2TS MTS WMV ASF OGV OGM VOB M2V RM RMVB RA MXF";
static struct pvent {
    WORD seg, off, fmt, used;                   /* seg 0 = leer          */
    WORD date, time;
    DWORD size;
    char path[FAPI_PATHLEN];
} pve[8];
static WORD pvpid, pvold, pvuse;          /* THUMB: PID, 0 = keins; beendetes */
static struct pvent *pvjob;
static short pvnew;                             /* Auswahl hat gewechselt */
static short pvsel;                             /* ... seit dem letzten pv_tick */
#define PVT(p) ((struct thumb __far *)MK_FP((p)->seg, (p)->off))

static void pv_films(void)
{
    WORD i;
    short n = 0;
    for (i = 0; i < nent && !n; i++)
        if (!(de[i].attr & 0x10)) {
            fcpy(tmpn, DNAME(i), sizeof(tmpn));
            n = ext_is(tmpn, pvext);
        }
    if (n != films) {
        films = n;
        if (hprev)
            layout();
    }
}
static void pv_kick(void)
{
    if (!pvon || !films || pvnew || wof(active()) != W)
        return;
    pvnew = pvsel = 1;
    GuiSetTimer(hmain, PV_TIMER, 400);          /* erst, wenn er verweilt */
}
/* ausgewaehlter Film des Fensters W -> path2, sonst 0 */
static int pv_sel(void)
{
    if (!pvon || !films || kind || view || lcur >= nent || (de[lcur].attr & 0x10))
        return 0;
    full(path2, lcur);
    return ext_is(path2, pvext);
}
static struct pvent *pv_find(void)              /* Bild zu path2         */
{
    short i;
    WORD k;
    for (i = 0; i < 8; i++) {
        struct pvent *p = &pve[i];
        if (!p->seg || p->size != de[lcur].size || p->date != de[lcur].date ||
            p->time != de[lcur].time || p->fmt != GuiVideoFormat(&k))
            continue;
        for (k = 0; path2[k] && path2[k] == p->path[k]; k++)
            ;
        if (path2[k] == p->path[k])
            return p;
    }
    return 0;
}
static void pv_free(struct pvent *p)
{
    if (p->seg)
        DosFreeSeg(p->seg);
    p->seg = 0;
}
static int pv_lives(WORD pid)                   /* laeuft dieses THUMB?  */
{
    struct fapi_proc q;
    return pid && !FAPI_FAILED(DosProc(PROC_INFO, pid - 1, &q)) && q.state &&
           q.name[0] == 'T' && q.name[1] == 'H' && q.name[2] == 'U';
}
static void pv_stop(void)                       /* THUMB beenden         */
{
    struct fapi_proc q;
    if (!pvpid)
        return;
    if (pv_lives(pvpid)) {
        DosProc(PROC_KILL, pvpid - 1, &q);
        pvold = pvpid;                          /* geht erst nach seinem */
    }                                           /* laufenden Aufruf      */
    pvpid = 0;
    if (pvjob)
        pv_free(pvjob);
    pvjob = 0;
}
/* gleich startet ein Programm: es soll das Laufwerk fuer sich haben, die
   Vorschau beginnt spaeter noch einmal */
static void pv_hold(void)
{
    if (!pvjob)
        return;
    pv_stop();
    pvnew = 1;
    GuiSetTimer(hmain, PV_TIMER, 3000);
}
static void pv_start(void)                      /* fuer path2            */
{
    struct pvent *p = &pve[0];
    struct thumb __far *t;
    WORD i, id, fmt = GuiVideoFormat(&id);
    char nm[24], cmd[48];
    if (!fmt)
        return;
    for (i = 0; i < 8; i++) {                   /* leer oder am laengsten nicht gebraucht */
        if (!pve[i].seg) {
            p = &pve[i];
            break;
        }
        if (pvuse - pve[i].used > pvuse - p->used)
            p = &pve[i];
    }
    pv_free(p);
    p->off = ((TH_W * ((fmt + 7) >> 3) + 3) & ~3U) * TH_H;
    scopy(nm, "\\SHAREMEM\\WFV", sizeof(nm));
    utoa_(nm + 13, DosQTicks());                /* eigener Name je Auftrag */
    p->seg = DosAllocShrSeg(p->off + sizeof(struct thumb), nm);
    if (FAPI_FAILED(p->seg)) {
        p->seg = 0;
        return;
    }
    t = PVT(p);
    t->size = sizeof(struct thumb);
    t->fmt = fmt;
    for (i = 0; path2[i]; i++)
        t->path[i] = p->path[i] = path2[i];
    p->path[i] = 0;
    p->fmt = fmt;
    p->size = de[lcur].size;
    p->date = de[lcur].date;
    p->time = de[lcur].time;
    p->used = ++pvuse;
    scopy(cmd, "C:\\DOS\\SYSTEM\\THUMB.EXE ", sizeof(cmd));
    cmd[0] = (char)('A' + startdrv());
    scat(cmd, nm + 10, sizeof(cmd));
    scat(cmd, " ", sizeof(cmd));
    utoa_(cmd + slen(cmd), p->off);
    i = DosExecPgm(cmd, EXEC_DETACH | EXEC_PID);
    if (FAPI_FAILED(i) || !(i & EXEC_PIDRET)) {
        t->state = TH_FAIL;
        return;
    }
    pvpid = i & ~EXEC_PIDRET;
    pvjob = p;
}
static void pv_tick(void)
{
    struct dw *w = wof(active());
    struct pvent *p;
    int want;
    if (!w) {
        GuiKillTimer(hmain, PV_TIMER);
        pvnew = 0;
        pv_stop();
        return;
    }
    W = w;
    want = pv_sel();
    p = want ? pv_find() : 0;
    if (pvjob) {
        if (PVT(pvjob)->state == TH_WAIT &&
            !pv_lives(pvpid) &&
            PVT(pvjob)->state == TH_WAIT)       /* nicht gerade eben fertig */
            PVT(pvjob)->state = TH_FAIL;        /* ohne Ergebnis zu Ende */
        if (PVT(pvjob)->state != TH_WAIT) {
            pvpid = 0;
            pvjob = 0;
            pvnew = 1;
        } else if (p != pvjob)
            pv_stop();                          /* inzwischen woanders   */
    }
    if (p && pvsel && PVT(p)->state == TH_FAIL) {
        pv_free(p);                             /* neu ausgewaehlt: noch ein  */
        p = 0;                                  /* Versuch                    */
    }
    pvsel = 0;
    if (want && !p && pv_lives(pvold)) {        /* nie zwei nebeneinander: am */
        pvnew = 1;                              /* Netzlaufwerk teilen sie    */
        GuiSetTimer(hmain, PV_TIMER, 200);      /* sich jeden Auftrag         */
        return;
    }
    pvold = 0;
    if (want && !p) {
        pv_start();
        pvnew = 1;
    } else if (p)
        p->used = ++pvuse;
    if (pvnew)
        GuiInvalidateRect(hprev, 0, 1);
    pvnew = 0;
    if (pvjob)
        GuiSetTimer(hmain, PV_TIMER, 200);
    else
        GuiKillTimer(hmain, PV_TIMER);
}
static void pv_end(void)
{
    short i;
    pv_stop();
    for (i = 0; i < 8; i++)
        pv_free(&pve[i]);
}
static void pv_toggle(void)
{
    struct dw *ow = W;
    short k;
    pvon = !pvon;
    if (!pvon)
        pv_end();
    for (k = 0; k < NWIN; k++)
        if (dws[k].h) {
            W = &dws[k];
            layout();
            pv_kick();
        }
    W = ow;
    menu_marks();
}
static void pv_paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    struct pvent *p;
    struct thumb __far *t;
    GUIVIDEO v;
    RECT r;
    POINT f;
    WORD s;
    short n;
    if (pv_sel()) {
        p = pv_find();
        GuiGetClientRect(h, &r);
        GuiSetBkMode(dc, TRANSPARENT);
        an[0] = 0;
        if (!p || PVT(p)->state == TH_WAIT) {
            if (p == pvjob && wof(active()) == W)
                scopy(an, "Vorschau...", sizeof(an));
        } else if (PVT(p)->state != TH_OK) {
            scopy(an, "Keine Vorschau", sizeof(an));
            if (PVT(p)->err) {                  /* Grund: medlib.h, codstr.h  */
                scat(an, " (", sizeof(an));
                utoa_(an + slen(an), PVT(p)->err);
                scat(an, ")", sizeof(an));
            }
        } else {
            t = PVT(p);
            f.x = (r.right - (short)t->w) / 2;
            f.y = 5 + (TH_H - (short)t->h) / 2;
            s = p->seg;
            if (GuiVideoOpen(&v, h, t->w, t->h, t->fmt, t->pitch, t->h, 1, 1, &s, 1)) {
                GuiVideoRect(&v, f.x, f.y, t->w, t->h);
                GuiVideoPaint(&v, dc);
                GuiVideoClose(&v);
            }
            utoa_(an, t->vw);
            scat(an, "\xD7", sizeof(an));
            utoa_(an + slen(an), t->vh);
            if (t->ms) {
                DWORD x = t->ms;                /* ohne 32-Bit-Division  */
                WORD sec = 0, min = 0;
                while (x >= 60000UL) { x -= 60000UL; min++; }
                while (x >= 1000) { x -= 1000; sec++; }
                scat(an, "  ", sizeof(an));
                utoa_(an + slen(an), min);
                n = slen(an);
                an[n] = ':';
                two(an + n + 1, sec);
                an[n + 3] = 0;
            }
        }
        n = (short)LOWORD(GuiGetTextExtent(dc, an, slen(an)));
        GuiTextOut(dc, n < r.right ? (r.right - n) / 2 : 2, 5 + TH_H + 4, an, slen(an));
    }
    GuiEndPaint(h, &ps);
}
static long pvproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct dw *ow = W;
    if (m == WM_PAINT && (W = wof(GuiGetParent(h))) != 0) {
        pv_paint(h);
        W = ow;
        return 0;
    }
    W = ow;
    return GuiDefWindowProc(h, m, wp, lp);
}

static void layout(void)
{
    RECT r;
    short ph;
    GuiGetClientRect(W->h, &r);
    if (kind || view == 2) {
        GuiShowWindow(htree, SW_HIDE);
        GuiShowWindow(hprev, SW_HIDE);
        GuiMoveWindow(hlist, 0, 0, r.right, r.bottom, 1);
        GuiShowWindow(hlist, SW_SHOW);
        return;
    }
    if (view == 1) {
        GuiShowWindow(hlist, SW_HIDE);
        GuiShowWindow(hprev, SW_HIDE);
        GuiMoveWindow(htree, 0, 0, r.right, r.bottom, 1);
        GuiShowWindow(htree, SW_SHOW);
        return;
    }
    if (W->x_ratio > 0 && r.right > 0)          /* Teilung waechst mit    */
        split = (short)((WORD)W->x_ratio * (WORD)r.right / 64);
    if (split > r.right - 30) split = r.right - 30;
    if (split < 20) split = 20;
    ph = pvon && films && r.bottom > PVH + 80 && split >= 80 ? PVH : 0;
    GuiMoveWindow(htree, 0, 0, split, r.bottom - ph, 1);
    if (ph)
        GuiMoveWindow(hprev, 0, r.bottom - ph, split, ph, 1);
    GuiShowWindow(hprev, ph ? SW_SHOW : SW_HIDE);
    GuiMoveWindow(hlist, split + SPW, 0, r.right - split - SPW, r.bottom, 1);
    GuiShowWindow(htree, SW_SHOW);
    GuiShowWindow(hlist, SW_SHOW);
}
static long dirproc2(HWND h, WORD m, WORD wp, DWORD lp)
{
    short x = (short)LOWORD(lp);
    switch (m) {
    case WM_SIZE:
        if (htree)
            layout();
        break;
    case WM_SETFOCUS:
        if (htree) {
            HWND f = lastf;
            if (!f || (f == htree && (kind || view == 2)) || (f == hlist && view == 1 && !kind))
                f = kind || view == 2 ? hlist : htree;
            GuiSetFocus(f);
        }
        return 0;
    case WM_MDIACTIVATE:
        if (wp && htree) {                      /* wird aktiv            */
            DosSelectDisk(up(cwd[0]) - 'A');
            if (!kind)
                DosChDir(cwd);
            GuiInvalidateRect(hmain, 0, 1);
        }
        break;
    case WM_LBUTTONDOWN:                        /* Teilung ziehen        */
        if (drag == 2) {                        /* "Teilen": Klick setzt  */
            drag = 0;
            GuiReleaseCapture();
            return 0;
        }
        if (view == 0 && !kind && x >= split - 2 && x < split + SPW + 2) {
            drag = 1;
            GuiSetCapture(h);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (drag && x != split) {
            RECT r;
            GuiGetClientRect(h, &r);
            if (x < 20) x = 20;
            if (r.right > 40 && x > r.right - 30) x = r.right - 30;
            W->x_ratio = r.right > 0 ? (short)((WORD)x * 64 / (WORD)r.right) : 0;
            split = x;
            layout();
            split = x;
        }
        return 0;
    case WM_LBUTTONUP:
        if (drag == 1) {
            drag = 0;
            GuiReleaseCapture();
        }
        return 0;
    case WM_DESTROY:
        if (W->seg)
            DosFreeSeg(W->seg);
        W->seg = 0;
        W->h = 0;
        if (dsrc == W) dsrc = 0;
        if (dtw == W) dtw = 0;
        status_inval();
        break;
    }
    return GuiDefMDIChildProc(h, m, wp, lp);
}
static long dirproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct dw *ow = W;
    long r;
    W = wof(h);
    if (!W && newslot >= 0 && !dws[newslot].h) {   /* waehrend des Anlegens */
        dws[newslot].h = h;
        W = &dws[newslot];
    }
    r = W ? dirproc2(h, m, wp, lp) : GuiDefMDIChildProc(h, m, wp, lp);
    if (ow && !ow->h)
        ow = 0;
    W = ow;
    return r;
}

/* neues Verzeichnisfenster fuer Ordner dir (OEM); newslot -2: Suchfenster.
   npx..: Lage aus der INI (fuer das naechste Fenster) */
static short npx = -1, npy, npcx, npcy, npsplit = 180, npview;
static void new_window(const char *dir)
{
    short k, srch = newslot == -2;
    WORD seg;
    struct dw *d;
    RECT r;
    newslot = -1;
    for (k = 0; k < NWIN && dws[k].h; k++)
        ;
    if (k >= NWIN) {
        err("Es sind schon zu viele Fenster offen.");
        return;
    }
    seg = DosAllocSeg(SEGSZ);
    if (FAPI_FAILED(seg)) {
        err("Zu wenig Speicher f\xFCr ein weiteres Fenster.");
        return;
    }
    d = &dws[k];
    d->seg = seg;
    d->x_tn = MK_FP(seg, TN_OFF);
    d->x_tp = MK_FP(seg, TP_OFF);
    d->x_de = MK_FP(seg, DE_OFF);
    d->x_dp = MK_FP(seg, DP_OFF);
    d->x_ht = d->x_hl = d->x_hp = d->x_lastf = 0;
    d->x_film = 0;
    d->x_ntn = d->x_ntp = d->x_tsel = d->x_ttop = 0;
    d->x_nent = d->x_npool = d->x_lcur = d->x_lanch = d->x_ltop = 0;
    d->x_tvis = d->x_lrows = d->x_lcols = 1;
    d->x_split = npsplit;
    d->x_drag = 0;
    d->x_view = srch ? 2 : npview;
    d->x_kind = srch;
    d->x_dropi = -1000;
    d->x_ratio = 0;
    scopy(d->x_cwd, dir, sizeof(d->x_cwd));
    GuiOemToAnsi(dir, an);
    d->h = 0;
    newslot = k;
    W = d;
    GuiGetClientRect(hclient, &r);
    if (npx >= 0)
        GuiMDICreate(hclient, "DFenster", an, npx, npy, npcx, npcy, 0, 0);
    else if (k == 0 && !dws[1].h)                /* erstes fuellt den Rahmen */
        GuiMDICreate(hclient, "DFenster", an, 0, 0, r.right, r.bottom, 0, 0);
    else
        GuiMDICreate(hclient, "DFenster", an, 8 + k * 24, 6 + k * 24,
                     r.right * 3 / 4, r.bottom * 3 / 4, 0, 0);
    npx = -1;
    npsplit = 180;
    npview = 0;
    newslot = -1;
    if (!d->h) {
        DosFreeSeg(seg);
        d->seg = 0;
        W = 0;
        return;
    }
    W = d;
    GuiGetClientRect(d->h, &r);
    if (r.right > 40)
        d->x_ratio = (short)((WORD)(split < r.right ? split : r.right / 3) * 64 / (WORD)r.right);
    htree = GuiCreateWindow(0, "DBaum", 0, WS_CHILD | WS_BORDER | WS_VSCROLL,
                            0, 0, 180, 200, d->h, ID_BAUM, 0);
    hlist = GuiCreateWindow(0, "DListe", 0, WS_CHILD | WS_BORDER | WS_VSCROLL | WS_HSCROLL,
                            185, 0, 300, 200, d->h, ID_LISTE, 0);
    hprev = GuiCreateWindow(0, "DVorschau", 0, WS_CHILD | WS_BORDER,
                            0, 200, 180, 100, d->h, ID_VORSCHAU, 0);
    layout();
    if (srch) {
        GuiSetFocus(hlist);
        return;
    }
    tree_init();
    GuiSetFocus(view == 2 ? hlist : htree);
}
static void close_win(void)
{
    HWND a = active();
    if (a)
        GuiSendMessage(hclient, WM_MDIDESTROY, a, 0);
    GuiInvalidateRect(hmain, 0, 1);
}

/* ---- Einstellungen ---------------------------------------------------------- */
static void chk(WORD id, int on)
{
    GuiCheckMenuItem(hmenu, id, on ? MF_CHECKED : MF_UNCHECKED);
}
static void menu_marks(void)
{
    struct dw *ow = W;
    short k;
    int a = act();
    for (k = 0; k < 3; k++)
        chk(IDM_BOTH + k, a && !kind && view == k);
    for (k = 0; k < 3; k++)
        chk(IDM_VNAME + k, vmode == k);
    for (k = 0; k < 5; k++)
        chk(IDM_BYNAME + k, sortby == k);
    chk(IDM_DRIVEBAR, dbar);
    chk(IDM_STATUSBAR, sbar);
    chk(IDM_PREVIEW, pvon);
    chk(IDM_MINONRUN, minrun);
    chk(IDM_SAVESET, saveset);
    chk(IDM_PLUSES, pluses);
    W = ow;
}
/* alle Fenster neu lesen (reread) oder nur neu sortieren und zeichnen */
static void redo_all(int reread)
{
    struct dw *ow = W;
    short k;
    for (k = 0; k < NWIN; k++) {
        if (!dws[k].h)
            continue;
        W = &dws[k];
        if (reread && !kind)
            list_reload();
        else {                                  /* Marke wandert mit     */
            WORD o = lcur < nent ? de[lcur].off : 0xFFFF;
            WORD a = lanch < nent ? de[lanch].off : 0xFFFF, i;
            esort();
            for (i = 0; i < nent; i++) {
                if (de[i].off == o) lcur = i;
                if (de[i].off == a) lanch = i;
            }
        }
        list_size();
        if (nent)
            list_show();
        GuiInvalidateRect(hlist, 0, 1);
        GuiInvalidateRect(htree, 0, 1);
    }
    W = ow;
    menu_marks();
    status_inval();
}
static void frame_layout(void)
{
    RECT r;
    GuiGetClientRect(hmain, &r);
    dbh = dbar ? 30 : 0;
    sbh = sbar ? 20 : 0;
    GuiMoveWindow(hclient, 0, dbh, r.right, r.bottom - dbh - sbh, 1);
    GuiInvalidateRect(hmain, 0, 1);
}
static void iset(const char *k, WORD v)
{
    char b[8];
    utoa_(b, v);
    GuiWriteProfile(ini, "Einstellungen", k, b);
}
static WORD iget(const char *k, WORD def)
{
    return GuiGetProfileInt(ini, "Einstellungen", k, def);
}
static void save_settings(void)
{
    short k, n = 0;
    RECT r;
    char key[6], *p;
    iset("Ansicht", vmode); iset("Angaben", vflags); iset("Sortierung", sortby);
    iset("Typen", iflags); iset("Bestaetigen", conf); iset("Laufwerkleiste", dbar);
    iset("Statusleiste", sbar); iset("Symbol", minrun); iset("Speichern", saveset);
    iset("Kennzeichnen", pluses); iset("Filmvorschau", pvon);
    GuiWriteProfile(ini, "Einstellungen", "Muster", incl);
    if (!GuiIsIconic(hmain)) {
        GuiGetWindowRect(hmain, &r);
        p = utoa_(line, r.left < 0 ? 0 : r.left); *p++ = ' ';
        p = utoa_(p, r.top < 0 ? 0 : r.top); *p++ = ' ';
        p = utoa_(p, r.right - r.left); *p++ = ' ';
        utoa_(p, r.bottom - r.top);
        GuiWriteProfile(ini, "Einstellungen", "Rahmen", line);
    }
    for (k = 0; k < NWIN; k++) {
        struct dw *d = &dws[k];
        POINT a, b;
        if (!d->h || d->x_kind)
            continue;
        GuiGetWindowRect(d->h, &r);
        a.x = r.left; a.y = r.top; b.x = r.right; b.y = r.bottom;
        GuiScreenToClient(hclient, &a);
        GuiScreenToClient(hclient, &b);
        p = utoa_(line, a.x < 0 ? 0 : a.x); *p++ = ' ';
        p = utoa_(p, a.y < 0 ? 0 : a.y); *p++ = ' ';
        p = utoa_(p, b.x - a.x); *p++ = ' ';
        p = utoa_(p, b.y - a.y); *p++ = ' ';
        p = utoa_(p, d->x_split); *p++ = ' ';
        p = utoa_(p, d->x_view); *p++ = ' ';
        GuiOemToAnsi(d->x_cwd, p);
        n++;
        key[0] = 'F'; utoa_(key + 1, n);
        GuiWriteProfile(ini, "Fenster", key, line);
    }
    for (k = n + 1; k <= NWIN; k++) {
        key[0] = 'F'; utoa_(key + 1, k);
        GuiWriteProfile(ini, "Fenster", key, 0);
    }
}
static void load_settings(void)
{
    vmode = iget("Ansicht", 1); vflags = iget("Angaben", 15); sortby = iget("Sortierung", 0);
    iflags = iget("Typen", 15); conf = iget("Bestaetigen", 31); dbar = iget("Laufwerkleiste", 1);
    sbar = iget("Statusleiste", 1); minrun = iget("Symbol", 0); saveset = iget("Speichern", 1);
    pluses = iget("Kennzeichnen", 0); pvon = iget("Filmvorschau", 1);
    if (vmode > 2) vmode = 1;
    if (sortby > 4) sortby = 0;
    GuiGetProfile(ini, "Einstellungen", "Muster", "*.*", incl, sizeof(incl));
    if (!incl[0]) scopy(incl, "*.*", sizeof(incl));
    GuiAnsiToOem(incl, inclo);
}
/* Fenster aus der INI -> Anzahl */
static short load_windows(void)
{
    short k, n = 0;
    char key[6];
    for (k = 1; k <= NWIN; k++) {
        char *p;
        short v[6], i;
        key[0] = 'F'; utoa_(key + 1, k);
        if (GuiGetProfile(ini, "Fenster", key, "", line, sizeof(line)) <= 0 || !line[0])
            break;
        p = line;
        for (i = 0; i < 6; i++) {
            v[i] = (short)atou(p);
            while (*p && *p != ' ') p++;
            while (*p == ' ') p++;
        }
        GuiAnsiToOem(p, path);
        if (!path[0] || !is_dir(path))
            continue;
        npx = v[0]; npy = v[1]; npcx = v[2]; npcy = v[3];
        npsplit = v[4]; npview = v[5] > 2 ? 0 : v[5];
        if (npcx < 60 || npcy < 40) npx = -1;
        DosSelectDisk(up(path[0]) - 'A');
        new_window(path);
        n++;
    }
    return n;
}
static void dlg_vother(void)
{
    dchk = vflags;
    dlg("Bestimmte Dateiangaben", 200, 92);
    dcheck(10, 8, 180, 21, "&Gr\xF6\xDF" "e");
    dcheck(10, 22, 180, 22, "Letztes &\xC4nderungsdatum");
    dcheck(10, 36, 180, 23, "Letzte \xC4nderungs&zeit");
    dcheck(10, 50, 180, 24, "Datei&attribute");
    if (dbuttons(70, 200, "OK") != IDOK)
        return;
    vflags = dchk & 15;
    vmode = 2;
    redo_all(0);
}
static void dlg_include(void)
{
    struct dw *ow = W;
    short k;
    scopy(d1, incl, sizeof(d1));
    dchk = iflags;
    dlg("Angaben ausw\xE4hlen", 220, 124);
    dstatic(8, 8, 40, "&Name:");
    dedit(50, 6, 162, 11);
    DlgItem(&db, 8, 24, 204, 74, 0xFFFF, BS_GROUPBOX, "BUTTON", "Dateitypen");
    dcheck(16, 36, 180, 21, "&Verzeichnisse");
    dcheck(16, 48, 180, 22, "&Programme");
    dcheck(16, 60, 180, 23, "&Dokumente");
    dcheck(16, 72, 180, 24, "&Andere Dateien");
    dcheck(16, 84, 190, 25, "Versteckte/Systemdateien &zeigen");
    if (dbuttons(104, 220, "OK") != IDOK)
        return;
    if (d1[0])
        scopy(incl, d1, sizeof(incl));
    GuiAnsiToOem(incl, inclo);
    iflags = dchk & 31;
    for (k = 0; k < NWIN; k++)
        if (dws[k].h && !dws[k].x_kind) {
            W = &dws[k];
            set_title();
        }
    W = ow;
    redo_all(1);
}
static void dlg_confirm(void)
{
    dchk = conf;
    dlg("Best\xE4tigen", 200, 106);
    dcheck(10, 8, 180, 21, "&Datei l\xF6schen");
    dcheck(10, 22, 180, 22, "&Verzeichnis l\xF6schen");
    dcheck(10, 36, 180, 23, "Datei &ersetzen");
    dcheck(10, 50, 180, 24, "&Mausaktion");
    dcheck(10, 64, 180, 25, "Datentr\xE4ger&befehle");
    if (dbuttons(84, 200, "OK") != IDOK)
        return;
    conf = dchk & 31;
}

/* ---- Rahmen ---------------------------------------------------------------- */
static void frame_paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    RECT r;
    GuiGetClientRect(h, &r);
    if (dbar)
        drive_paint(dc);
    if (sbar) {
        static char l[100], rt[100];
        struct dw *ow = W;
        RECT s;
        short m, w;
        status_text(l, rt);
        W = ow;
        s.left = 0; s.right = r.right; s.top = r.bottom - sbh; s.bottom = r.bottom;
        GuiFillRect(dc, &s, GuiGetStockObject(LTGRAY_BRUSH));
        GuiSelectObject(dc, tpen);
        GuiMoveTo(dc, 0, r.bottom - sbh); GuiLineTo(dc, r.right, r.bottom - sbh);
        m = r.right / 2;                        /* Mitte, oder wo links endet */
        w = (short)LOWORD(GuiGetTextExtent(dc, l, slen(l))) + 12;
        if (m < w)
            m = w;
        GuiMoveTo(dc, m, r.bottom - sbh); GuiLineTo(dc, m, r.bottom);
        GuiSetBkMode(dc, TRANSPARENT);
        GuiTextOut(dc, 6, r.bottom - sbh + (sbh - th) / 2, l, slen(l));
        GuiTextOut(dc, m + 6, r.bottom - sbh + (sbh - th) / 2, rt, slen(rt));
    }
    GuiEndPaint(h, &ps);
}
static void frame_cmd(HWND h, WORD id)
{
    act();
    switch (id) {
    case IDM_OPEN:
        if (W) {
            if (GuiGetFocus() == htree) tree_key(VK_RETURN);
            else list_open();
        }
        return;
    case IDM_EDIT: cmd_edit(); return;
    case IDM_MOVE: cmd_xfer(1); return;
    case IDM_COPY: cmd_xfer(0); return;
    case IDM_CLIPCOPY: cmd_clip(0); return;
    case IDM_CLIPCUT: cmd_clip(1); return;
    case IDM_PASTE: cmd_paste(); return;
    case IDM_DELETE: cmd_delete(); return;
    case IDM_RENAME: cmd_rename(); return;
    case IDM_ATTRIBS: cmd_attribs(); return;
    case IDM_RUN: cmd_run(); return;
    case IDM_ASSOC: cmd_assoc(); return;
    case IDM_MAKEDIR: cmd_mkdir(); return;
    case IDM_SEARCH: cmd_search(); return;
    case IDM_SELECT: cmd_select(); return;
    case IDM_CMDSHELL: run("CMD.EXE"); return;
    case IDM_GOTO: cmd_goto(); return;
    case IDM_EXIT: GuiPostMessage(h, WM_CLOSE, 0, 0); return;
    case IDM_DISKCOPY: cmd_diskcopy(); return;
    case IDM_LABEL: cmd_label(); return;
    case IDM_FORMAT: cmd_format(); return;
    case IDM_DRIVES: cmd_drives(); return;
    case IDM_EXPONE:
        if (W && !kind) { tree_expand(tsel); tree_show(); }
        return;
    case IDM_EXPSUB:
    case IDM_EXPALL:
        if (W && !kind) {
            WORD i = id == IDM_EXPALL ? 0 : tsel, j;
            BYTE l = tn[i].lev;
            busy(1);
            for (j = i; j < ntn && (j == i || tn[j].lev > l); j++)
                tree_expand(j);
            busy(0);
            tree_show();
        }
        return;
    case IDM_COLLAPSE:
        if (W && !kind && (tn[tsel].fl & TF_OPEN)) {
            tree_collapse(tsel);
            tree_show();
        }
        return;
    case IDM_PLUSES: {
        struct dw *ow = W;
        short k;
        pluses = !pluses;
        for (k = 0; k < NWIN; k++)
            if (dws[k].h && !dws[k].x_kind) {
                WORD i;
                W = &dws[k];
                for (i = 0; i < ntn; i++) {
                    tn[i].fl &= ~TF_PROBED;
                    if (!(tn[i].fl & TF_OPEN))
                        tn[i].fl &= ~TF_SUB;
                    tree_probe(i);
                }
            }
        W = ow;
        redo_all(0);
        return;
    }
    case IDM_BOTH:
    case IDM_TREEONLY:
    case IDM_DIRONLY:
        if (W && !kind) {
            view = id - IDM_BOTH;
            layout();
            GuiSetFocus(view == 2 ? hlist : htree);
            menu_marks();
        }
        return;
    case IDM_SPLIT:
        if (W && !kind) {
            view = 0;
            layout();
            drag = 2;                           /* folgt der Maus bis Klick */
            GuiSetCapture(W->h);
        }
        return;
    case IDM_VNAME: vmode = 0; redo_all(0); return;
    case IDM_VDETAILS: vmode = 1; redo_all(0); return;
    case IDM_VOTHER: dlg_vother(); return;
    case IDM_BYNAME: case IDM_BYTYPE: case IDM_BYSIZE: case IDM_BYDATE: case IDM_BYFDATE:
        sortby = id - IDM_BYNAME;
        redo_all(0);
        return;
    case IDM_INCLUDE: dlg_include(); return;
    case IDM_CONFIRM: dlg_confirm(); return;
    case IDM_DRIVEBAR: dbar = !dbar; frame_layout(); menu_marks(); return;
    case IDM_STATUSBAR: sbar = !sbar; frame_layout(); menu_marks(); return;
    case IDM_PREVIEW: pv_toggle(); return;
    case IDM_MINONRUN: minrun = !minrun; menu_marks(); return;
    case IDM_SAVESET: saveset = !saveset; menu_marks(); return;
    case IDM_SAVENOW: save_settings(); return;
    case IDM_NEWWIN:
        if (W && !kind)
            scopy(path2, cwd, sizeof(path2));
        else
            DosQCurDir(path2);
        new_window(path2);
        return;
    case IDM_CLOSEWIN: close_win(); return;
    case IDM_CASCADE: GuiSendMessage(hclient, WM_MDICASCADE, 0, 0); return;
    case IDM_TILEH:
    case IDM_TILE: GuiSendMessage(hclient, WM_MDITILE, 0, 0); return;
    case IDM_ARRANGE: GuiSendMessage(hclient, WM_MDIICONARRANGE, 0, 0); return;
    case IDM_REFRESH:
        drives();
        GuiInvalidateRect(h, 0, 1);
        if (W && !kind) {
            tree_path(tsel, path);
            scopy(cwd, path, sizeof(cwd));
            tree_init();
        }
        return;
    case IDM_SELALL: if (W) sel_all(1); return;
    case IDM_DESELALL: if (W) sel_all(0); return;
    case IDM_ABOUT:
        msg("Dateien - Datei-Manager der AT-DOS-Oberfl\xE4" "che\n\n"
            "Nach dem Vorbild des Datei-Managers von Microsoft\n"
            "(Quelltext unter MIT-Lizenz) und der Fassung\n"
            "von H. Schinagl. Eigener Code, GPL-2.0-or-later.",
            MB_OK | MB_ICONINFORMATION);
        return;
    }
}
static long frameproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    struct dw *ow = W;
    switch (m) {
    case WM_CREATE:
        hclient = GuiCreateMDIClient(h, hwin, ID_FIRST, ID_CLIENT);
        return 0;
    case WM_SIZE:
        frame_layout();
        return 0;
    case WM_PAINT:
        frame_paint(h);
        return 0;
    case WM_LBUTTONDOWN:
        if (dbar && y < dbh && act()) {         /* Laufwerksleiste       */
            short k = (x - 4) / DBW;
            if (x >= 4 && k < ndrv && drv[k] != up(cwd[0]) - 'A')
                set_drive(drv[k]);
        }
        W = ow;
        return 0;
    case WM_LBUTTONDBLCLK:                      /* neues Fenster fuer Laufwerk */
        if (dbar && y < dbh) {
            short k = (x - 4) / DBW;
            if (x >= 4 && k < ndrv) {
                DosSelectDisk(drv[k]);
                DosQCurDir(path2);
                new_window(path2);
            }
        }
        W = ow;
        return 0;
    case WM_INITMENUPOPUP:
        menu_marks();
        break;
    case WM_TIMER:
        if (wp == PV_TIMER) {
            pv_tick();
            W = ow;
            return 0;
        }
        break;
    case WM_COMMAND:
        if (wp >= IDM_OPEN && wp < ID_FIRST) {
            frame_cmd(h, wp);
            if (ow && !ow->h) ow = 0;
            W = ow;
            return 0;
        }
        break;
    case WM_CLOSE:
        if (saveset)
            save_settings();
        GuiDestroyWindow(h);
        return 0;
    case WM_DESTROY:
        pv_end();
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefFrameProc(h, hclient, m, wp, lp);
}

static void ap(HMENU m, WORD id, const char *t)
{
    GuiAppendMenu(m, id ? MF_STRING : MF_SEPARATOR, id, t);
}
static void make_menus(void)
{
    HMENU m;
    /* Menues nach WINFILE (lang/res_de-DE.rc, MIT) */
    hmenu = GuiCreateMenu();
    m = GuiCreatePopupMenu();
    ap(m, IDM_OPEN, "\xD6&" "ffnen\tEingabetaste");
    ap(m, IDM_EDIT, "Bearbeiten\tF12");
    ap(m, IDM_MOVE, "&Verschieben...\tF7");
    ap(m, IDM_COPY, "&Kopieren...\tF8");
    ap(m, IDM_CLIPCOPY, "&In Zwischenablage\tStrg+C");
    ap(m, IDM_CLIPCUT, "Ausschneiden in Zwischenablage\tStrg+X");
    ap(m, IDM_PASTE, "&Einf\xFCgen\tStrg+V");
    ap(m, IDM_DELETE, "&L\xF6schen...\tEntf");
    ap(m, IDM_RENAME, "&Umbenennen...\tF2");
    ap(m, IDM_ATTRIBS, "Ei&genschaften...\tAlt+Eingabetaste");
    ap(m, 0, 0);
    ap(m, IDM_RUN, "&Ausf\xFChren...");
    ap(m, IDM_ASSOC, "Zuord&nen...");
    ap(m, 0, 0);
    ap(m, IDM_MAKEDIR, "Ver&zeichnis erstellen...\tUmsch+Strg+N");
    ap(m, IDM_SEARCH, "&Suchen...\tStrg+F");
    ap(m, IDM_SELECT, "Dateien aus&w\xE4hlen...");
    ap(m, IDM_CMDSHELL, "&Cmd Shell\tStrg+K");
    ap(m, IDM_GOTO, "&Gehe ins Verzeichnis...\tStrg+G");
    ap(m, 0, 0);
    ap(m, IDM_EXIT, "&Beenden");
    GuiAppendMenu(hmenu, MF_POPUP, m, "&Datei");
    m = GuiCreatePopupMenu();
    ap(m, IDM_DISKCOPY, "Datentr\xE4ger &kopieren...");
    ap(m, IDM_LABEL, "Datentr\xE4ger &benennen...");
    ap(m, 0, 0);
    ap(m, IDM_FORMAT, "Datentr\xE4ger &formatieren...");
    ap(m, 0, 0);
    ap(m, IDM_DRIVES, "Laufwerk aus&w\xE4hlen...");
    GuiAppendMenu(hmenu, MF_POPUP, m, "Da&tentr\xE4ger");
    m = GuiCreatePopupMenu();
    ap(m, IDM_EXPONE, "&N\xE4" "chste Ebene einblenden\t+");
    ap(m, IDM_EXPSUB, "&Zweig einblenden\t*");
    ap(m, IDM_EXPALL, "Alle &Ebenen einblenden\tStrg+*");
    ap(m, IDM_COLLAPSE, "Zweig &ausblenden\t-");
    ap(m, 0, 0);
    ap(m, IDM_PLUSES, "&Verzweigungen kennzeichnen");
    GuiAppendMenu(hmenu, MF_POPUP, m, "&Verzeichnisse");
    m = GuiCreatePopupMenu();
    ap(m, IDM_BOTH, "Struktur &und Verzeichnis");
    ap(m, IDM_TREEONLY, "Nur &Struktur");
    ap(m, IDM_DIRONLY, "Nur &Verzeichnis");
    ap(m, 0, 0);
    ap(m, IDM_SPLIT, "Tei&len");
    ap(m, 0, 0);
    ap(m, IDM_VNAME, "&Name");
    ap(m, IDM_VDETAILS, "Alle &Dateiangaben");
    ap(m, IDM_VOTHER, "&Bestimmte Dateiangaben...");
    ap(m, 0, 0);
    ap(m, IDM_BYNAME, "Nach N&ame");
    ap(m, IDM_BYTYPE, "Nach &Typ");
    ap(m, IDM_BYSIZE, "Nach &Gr\xF6\xDF" "e");
    ap(m, IDM_BYDATE, "Nach Datu&m");
    ap(m, IDM_BYFDATE, "Nach Datum v&orw\xE4rts");
    ap(m, 0, 0);
    ap(m, IDM_INCLUDE, "Angaben aus&w\xE4hlen...");
    GuiAppendMenu(hmenu, MF_POPUP, m, "&Ansicht");
    m = GuiCreatePopupMenu();
    ap(m, IDM_CONFIRM, "&Best\xE4tigen...");
    ap(m, 0, 0);
    ap(m, IDM_DRIVEBAR, "Lauf&werkleiste");
    ap(m, IDM_STATUSBAR, "Status&leiste");
    ap(m, IDM_PREVIEW, "&Filmvorschau");
    ap(m, 0, 0);
    ap(m, IDM_MINONRUN, "&Symbol nach Programmstart");
    ap(m, IDM_SAVESET, "&Einstellungen beim Beenden speichern");
    ap(m, 0, 0);
    ap(m, IDM_SAVENOW, "Einstellungen jetzt speicher&n");
    GuiAppendMenu(hmenu, MF_POPUP, m, "&Optionen");
    m = GuiCreatePopupMenu();
    ap(m, IDM_NEWWIN, "Neues &Fenster\tStrg+Umschalt+Eingabe");
    ap(m, IDM_CLOSEWIN, "S&chlie\xDF" "en\tStrg+F4");
    ap(m, IDM_CASCADE, "\xDC" "ber&lappend\tUmschalt+F5");
    ap(m, IDM_TILEH, "&Untereinander");
    ap(m, IDM_TILE, "&Nebeneinander\tUmschalt+F4");
    ap(m, IDM_ARRANGE, "&Symbole anordnen");
    ap(m, IDM_REFRESH, "&Aktualisieren\tF5");
    GuiAppendMenu(hmenu, MF_POPUP, m, "&Fenster");
    hwin = m;
    m = GuiCreatePopupMenu();
    GuiHelpMenu(m, HLP_WINFILE, 1);
    ap(m, 0, 0);
    ap(m, IDM_ABOUT, "&\xDC" "ber Dateien");
    GuiAppendMenu(hmenu, MF_POPUP, m, "&Hilfe");
    ctxmenu = GuiCreatePopupMenu();             /* Kontextmenue (Schinagl) */
    ap(ctxmenu, IDM_OPEN, "\xD6" "ffnen\tEingabe");
    ap(ctxmenu, IDM_EDIT, "Bearbeiten\tF12");
    ap(ctxmenu, IDM_MOVE, "&Verschieben...\tF7");
    ap(ctxmenu, IDM_COPY, "&Kopieren...\tF8");
    ap(ctxmenu, IDM_CLIPCOPY, "&In Zwischenablage\tStrg+C");
    ap(ctxmenu, IDM_CLIPCUT, "Aus&schneiden\tStrg+X");
    ap(ctxmenu, IDM_PASTE, "&Einf\xFCgen\tStrg+V");
    ap(ctxmenu, IDM_DELETE, "&L\xF6schen...\tEntf");
    ap(ctxmenu, IDM_RENAME, "&Umbenennen...\tF2");
    ap(ctxmenu, IDM_ATTRIBS, "Ei&genschaften...\tAlt+Eingabe");
}

/* Tasten des Rahmens (Beschleuniger wie WINFILE) -> Befehl, 0 = keiner */
static WORD accel(WORD k, int ctrl, int shift, int alt)
{
    if (alt)
        return k == VK_RETURN ? IDM_ATTRIBS : 0;
    if (ctrl && shift && k == 'N') return IDM_MAKEDIR;
    if (ctrl && shift && k == VK_RETURN) return IDM_NEWWIN;
    if (ctrl && k == VK_F4) return IDM_CLOSEWIN;
    if (shift && k == VK_F5) return IDM_CASCADE;
    if (shift && k == VK_F4) return IDM_TILE;
    if (ctrl) {
        switch (k) {
        case 'C': return IDM_CLIPCOPY;
        case 'X': return IDM_CLIPCUT;
        case 'V': return IDM_PASTE;
        case 'F': return IDM_SEARCH;
        case 'G': return IDM_GOTO;
        case 'K': return IDM_CMDSHELL;
        case 0x6A: return IDM_EXPALL;           /* Strg+* (Zahlenblock)  */
        }
        return 0;
    }
    switch (k) {
    case VK_F5: return IDM_REFRESH;
    case VK_F7: return IDM_MOVE;
    case VK_F8: return IDM_COPY;
    case VK_F2: return IDM_RENAME;
    case 0x7B: return IDM_EDIT;                 /* F12                   */
    case VK_DELETE: return IDM_DELETE;
    case 0x6A: return IDM_EXPSUB;               /* *                     */
    }
    return 0;
}

void main(void)
{
    MSG mg;
    static char args[FAPI_ARGLEN];
    static TEXTMETRIC tm;
    char *a;
    HDC dc;
    if (!GuiInit("DATEIEN")) {
        puts("DATEIEN l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    DosGetArgs(args);
    a = skip(args);
    if (*a == '"') {                            /* "C:\EIGENE DATEIEN"   */
        short k = 0;
        for (a++; a[k] && a[k] != '"'; k++)
            ;
        a[k] = 0;
    }
    if (*a) {                                   /* Verzeichnis als Argument */
        if (a[1] == ':')
            DosSelectDisk(up(a[0]) - 'A');
        DosChDir(a);
    }
    load_settings();
    GuiRegisterClass("Dateien", frameproc, CS_DBLCLKS, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("DFenster", dirproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("DBaum", treeproc, CS_DBLCLKS, GuiGetStockObject(WHITE_BRUSH), 0, 0);
    GuiRegisterClass("DVorschau", pvproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("DListe", listproc, CS_DBLCLKS, GuiGetStockObject(WHITE_BRUSH), 0, 0);
    tpen = GuiCreatePen(0, 1, RGB(128, 128, 128));
    ybrush = GuiCreateSolidBrush(RGB(255, 255, 0));
    bbrush = GuiCreateSolidBrush(RGB(0, 0, 128));
    hbrush = GuiCreateSolidBrush(GuiGetSysColor(COLOR_HIGHLIGHT));
    dc = GuiGetDC(0);
    GuiGetTextMetrics(dc, &tm);
    GuiReleaseDC(0, dc);
    th = tm.tmHeight;
    cw = tm.tmAveCharWidth > 0 ? tm.tmAveCharWidth : 8;
    rh = th + 3 > 18 ? th + 3 : 18;
    make_menus();
    drives();
    {
        short v[4], i;
        char *p = line;
        v[0] = 10; v[1] = 20; v[2] = 620; v[3] = 420;
        if (GuiGetProfile(ini, "Einstellungen", "Rahmen", "", line, sizeof(line)) > 0 && line[0])
            for (i = 0; i < 4; i++) {
                v[i] = (short)atou(p);
                while (*p && *p != ' ') p++;
                while (*p == ' ') p++;
            }
        if (v[2] < 200 || v[3] < 150) { v[2] = 620; v[3] = 420; }
        hmain = GuiCreateWindow(0, "Dateien", "Dateien", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                v[0], v[1], v[2], v[3], 0, hmenu, 0);
    }
    frame_layout();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    if (*a || !load_windows()) {
        DosQCurDir(path2);
        new_window(path2);
    }
    menu_marks();
    GuiUpdateWindow(hmain);
    while (GuiGetMessage(&mg, 0, 0, 0)) {
        if (mg.message == WM_KEYDOWN || mg.message == WM_SYSKEYDOWN) {
            WORD k = mg.wParam, cmd;
            int ctrl = GuiGetKeyState(VK_CONTROL) < 0, shift = GuiGetKeyState(VK_SHIFT) < 0;
            int alt = mg.message == WM_SYSKEYDOWN;
            if ((k == VK_F6 || k == VK_TAB) && ctrl) {
                GuiSendMessage(hclient, WM_MDINEXT, 0, 0);
                continue;
            }
            if (ctrl && k >= 'A' && k <= 'Z' &&
                (alt || !(k == 'C' || k == 'X' || k == 'V' || k == 'F' || k == 'G' ||
                          k == 'K' || (shift && k == 'N')))) {
                short i;                        /* Strg(+Alt)+Buchstabe: Laufwerk */
                if (act())
                    for (i = 0; i < ndrv; i++)
                        if (drv[i] == k - 'A' && drv[i] != up(cwd[0]) - 'A')
                            set_drive(drv[i]);
                continue;
            }
            cmd = accel(k, ctrl, shift, alt);
            if (cmd) {
                GuiSendMessage(hmain, WM_COMMAND, cmd, 0);
                continue;
            }
            if (!alt && act()) {
                HWND f = GuiGetFocus();
                if (k == VK_TAB && !kind && view == 0 && (f == htree || f == hlist)) {
                    GuiSetFocus(f == htree ? hlist : htree);
                    continue;
                }
                if (k == VK_BACK && !kind && tsel && (f == htree || f == hlist)) {
                    tree_select(tree_parent(tsel));
                    continue;
                }
            }
        }
        /* Strg+Alt+Buchstabe war oben schon das Laufwerk: das Zeichen dazu
           oeffnete sonst noch das Menue (Strg+Alt+D: "Datei"). Bit 26 =
           Strg, setzt die Oberflaeche */
        if (mg.message == WM_SYSCHAR && (HIWORD(mg.lParam) & 0x0400))
            continue;
        GuiTranslateMessage(&mg);
        GuiDispatchMessage(&mg);
    }
    GuiTerm();
    DosExit(0);
}
