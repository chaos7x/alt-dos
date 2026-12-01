/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DATEIEN - Dateiverwaltung der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Aufbau wie der Datei-Manager von Windows 3.1 (eigener Code, nur das
 * Verhalten als Vorbild): oben die Laufwerksleiste, darunter beliebig
 * viele Verzeichnisfenster (MDI, Fenster/Neues Fenster), jedes mit eigenem
 * Ordnerbaum links, Inhalt des gewaehlten Ordners rechts (Ordner zuerst,
 * dann Dateien mit Groesse und Datum) und verschiebbarer Teilung. Oeffnen (Programme starten, Texte in NOTIZEN), Kopieren,
 * Verschieben, Umbenennen, Loeschen (auch ganze Baeume), Ordner anlegen.
 * Lange Namen (FX_FLAG_LONGNAMES); Namen kommen OEM vom FAPI und werden
 * fuer die Anzeige nach ANSI umgerechnet. FX-Prozess neben GUI.EXE.
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"
#include "atgui.h"

#define NENT    600
#define POOL    14000
#define NNODE   700             /* Ordner im Baum                      */
#define TPOOL   9000
#define MAXLEV  24
#define IND     16              /* Einrueckung je Ebene                 */
#define DBH     28              /* Hoehe der Laufwerksleiste            */
#define DBW     36              /* Breite eines Laufwerksknopfs         */
#define NWIN    8               /* Verzeichnisfenster                   */
#define SPW     5               /* Breite der Teilung                   */

#define ID_CLIENT   1
#define ID_BAUM     12
#define ID_DATEIEN  13
#define ID_STATUS   14
#define ID_OEFFNEN  100
#define ID_KOPIEREN 101
#define ID_VERSCH   102
#define ID_UMBEN    103
#define ID_LOESCHEN 104
#define ID_NEUORD   105
#define ID_ENDE     106
#define ID_AKTUELL  110
#define ID_EBENE    111
#define ID_ZWEIG    112
#define ID_REDUZ    113
#define ID_INFO     120
#define ID_NEUFENST 130
#define ID_UEBER    131
#define ID_NEBEN    132
#define ID_ANORD    133
#define ID_SCHLIESS 134
#define ID_FIRST    500                 /* Fenster-Menue: Fensterliste  */

struct ent { WORD off; BYTE attr; DWORD size; WORD date, time; };
static struct ent de[NENT];             /* Ordner zuerst, dann Dateien  */
static char pool[POOL];
static WORD npool, nent, ndir;
static char path[FAPI_PATHLEN], path2[FAPI_PATHLEN], line[300], an[300];
static HWND hmain, hclient, hstat;
static HMENU hwin;
static struct fapi_dirent e;
static struct fapi_finfo fi;
static WORD op_err;
static short drv[26], ndrv;             /* Laufwerke                    */
static BYTE dkind[26];                  /* 0 Diskette 1 Platte 2 CD 3 Netz 4 Wechsel */

/* Baum: Knoten in Anzeigereihenfolge (Vorordnung), Ebene 0 = Stamm */
struct tnode { WORD off; BYTE lev, fl; };
#define TF_OPEN 1                       /* Kinder stehen dahinter       */
#define TF_LAST 2                       /* letztes Kind seiner Ebene    */
#define TF_NONE 4                       /* gelesen: keine Unterordner   */

/* Je Verzeichnisfenster: Baum (in eigenem Segment), Ordner, Teilung.
   W zeigt auf das Fenster, fuer das gerade gearbeitet wird; jede Fenster-
   prozedur setzt es und stellt es danach zurueck (Dialoge zeichnen
   andere Fenster neu). de[]/pool gehoeren immer dem aktiven Fenster. */
struct dw {
    HWND h, x_htree, x_hdat, x_lastf;
    struct tnode __far *x_tn;
    char __far *x_tp;
    WORD x_ntn, x_ntp, x_tsel, x_ttop;
    short x_tvis, x_split, x_drag;
    char x_cwd[FAPI_PATHLEN];           /* OEM                         */
};
static struct dw dws[NWIN];
static struct dw *W;
static short newslot = -1;
#define tn (W->x_tn)
#define tpool (W->x_tp)
#define ntn (W->x_ntn)
#define ntp (W->x_ntp)
#define tsel (W->x_tsel)
#define ttop (W->x_ttop)
#define tvis (W->x_tvis)
#define split (W->x_split)
#define drag (W->x_drag)
#define cwd (W->x_cwd)
#define htree (W->x_htree)
#define hdat (W->x_hdat)
#define lastf (W->x_lastf)

static short rh = 16, th = 14;
static HPEN tpen;
static HBRUSH ybrush;
static char selnm[FAPI_PATHLEN];

#define NAME(i) (pool + de[i].off)
#define TNAME(i) (tpool + tn[i].off)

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
static struct dw *wof(HWND h)
{
    short k;
    for (k = 0; k < NWIN; k++)
        if (dws[k].h && (dws[k].h == h || dws[k].x_htree == h || dws[k].x_hdat == h))
            return &dws[k];
    return 0;
}
/* aktives Verzeichnisfenster nach W, 0 = keins */
static int act(void)
{
    W = hclient ? wof((HWND)GuiSendMessage(hclient, WM_MDIGETACTIVE, 0, 0)) : 0;
    return W != 0;
}

/* ---- Hilfen ------------------------------------------------------------ */
static int cmpe(WORD a, WORD b)
{
    const char *x = NAME(a), *y = NAME(b);
    while (*x && up(*x) == up(*y))
        x++, y++;
    return (int)(BYTE)up(*x) - (int)(BYTE)up(*y);
}
static void swap(WORD a, WORD b)
{
    struct ent t;
    BYTE *p = (BYTE *)&de[a], *q = (BYTE *)&de[b], *r = (BYTE *)&t;
    WORD i;
    for (i = 0; i < sizeof(t); i++) r[i] = p[i];
    for (i = 0; i < sizeof(t); i++) p[i] = q[i];
    for (i = 0; i < sizeof(t); i++) q[i] = r[i];
}
static void sort(WORD lo, WORD n)       /* Shellsort ab lo, n Eintraege */
{
    WORD gap, i, j;
    for (gap = n / 2; gap; gap /= 2)
        for (i = gap; i < n; i++)
            for (j = i; j >= gap && cmpe(lo + j - gap, lo + j) > 0; j -= gap)
                swap(lo + j - gap, lo + j);
}

/* Zahl mit Punkten (deutsch), ohne 32-Bit-Division */
static void fmtnum(char *d, DWORD v)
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
static void two(char *d, WORD v)
{
    d[0] = (char)('0' + v / 10 % 10);
    d[1] = (char)('0' + v % 10);
}

static short ext_is(const char *n, const char *list)
{
    const char *x = n + slen(n);
    while (x > n && x[-1] != '.' && x[-1] != '\\')
        x--;
    if (x == n || x[-1] != '.')
        return 0;
    while (*list) {
        const char *a = x, *b = list;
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

/* ---- Baeume kopieren, loeschen (walk_tree) ------------------------------- */
static char dst_root[FAPI_PATHLEN];
static WORD src_len;

static void dst_of(const char *src, char *o)
{
    scopy(o, dst_root, FAPI_PATHLEN);
    if (src[src_len]) {
        if (slen(o) > 3)
            scat(o, "\\", FAPI_PATHLEN);
        scat(o, src + src_len + (src[src_len] == '\\'), FAPI_PATHLEN);
    }
}
static int copy_visit(char *p, struct fapi_dirent *x, int what, int depth)
{
    (void)x; (void)depth;
    if (what == WT_LEAVE)
        return 0;
    dst_of(p, path2);
    if (what == WT_DIR) {
        DosMkDir(path2);
        return WT_DESCEND;
    }
    if (copy_file(p, path2))
        op_err++;
    return 0;
}
static int del_visit(char *p, struct fapi_dirent *x, int what, int depth)
{
    (void)depth;
    if (what == WT_DIR)
        return WT_DESCEND;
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
        return WT_REMOVED;
    }
    if (FAPI_FAILED(DosRmDir(p))) {
        op_err++;
        return 0;
    }
    return WT_REMOVED;
}
static void copy_tree(const char *src, int isdir, const char *dst)
{
    static char sp[FAPI_PATHLEN];
    if (!isdir) {
        if (copy_file(src, dst))
            op_err++;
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
    if (!isdir) {
        if (FAPI_FAILED(DosDelete(src)))
            op_err++;
        return;
    }
    scopy(sp, src, sizeof(sp));
    walk_tree(sp, del_visit);
}

static void busy(int on)
{
    GuiSetCursor(GuiLoadCursor(on ? IDC_WAIT : IDC_ARROW));
    GuiFlush();
}

static void report(const char *what)
{
    if (op_err) {
        scopy(line, what, sizeof(line));
        scat(line, ": ", sizeof(line));
        fmtnum(line + slen(line), op_err);
        scat(line, " Fehler.", sizeof(line));
        GuiMessageBox(hmain, line, "Dateien", MB_OK | MB_ICONEXCLAMATION);
    }
}


static void status(void)
{
    static DWORD fr[2];
    DWORD sum = 0;
    WORD i, nf = nent - ndir;
    if (W->h != (HWND)GuiSendMessage(hclient, WM_MDIGETACTIVE, 0, 0))
        return;
    for (i = ndir; i < nent; i++)
        sum += de[i].size;
    fmtnum(line, nf);
    scat(line, nf == 1 ? " Datei, " : " Dateien, ", sizeof(line));
    fmtnum(line + slen(line), (sum + 1023) >> 10);
    scat(line, " KB", sizeof(line));
    if (!FAPI_FAILED(DosFreeSpaceKB(up(cwd[0]) - 'A', fr))) {
        scat(line, "   \xB7   frei: ", sizeof(line));
        fmtnum(line + slen(line), fr[1]);
        scat(line, " KB", sizeof(line));
    }
    GuiSetWindowText(hstat, line);
}

static int ncmp(const char __far *x, const char __far *y)
{
    while (*x && up(*x) == up(*y))
        x++, y++;
    return (int)(BYTE)up(*x) - (int)(BYTE)up(*y);
}

/* ---- Inhalt des Ordners (rechts) ----------------------------------------- */
static int add(WORD i)
{
    WORD n = slen(e.name) + 1;
    if (nent >= NENT || npool + n > POOL)
        return 0;
    de[i].off = npool;
    scopy(pool + npool, e.name, n);
    npool += n;
    de[i].attr = e.attr;
    de[i].size = e.size;
    de[i].date = e.date;
    de[i].time = e.time;
    return 1;
}

static WORD lpad(WORD k, WORD to)
{
    while (k < to) line[k++] = ' ';
    line[k] = 0;
    return k;
}

static void fill(void)
{
    WORD i, k;
    GuiSendMessage(hdat, LB_RESETCONTENT, 0, 0);
    if (slen(cwd) > 3)
        GuiSendMessageStr(hdat, LB_ADDSTRING, 0, "[..]");
    for (i = 0; i < nent; i++) {
        /* Name 20 Stellen, Groesse 11, Datum, Zeit (feste Schrift) */
        line[0] = '[';
        GuiOemToAnsi(NAME(i), an);
        k = slen(an);
        if (k > 18) {
            an[17] = '\xBB';
            an[18] = 0;
        }
        if (i < ndir) {
            scopy(line + 1, an, sizeof(line) - 1);
            scat(line, "]", sizeof(line));
            k = lpad(slen(line), 20);
            scat(line, "   <Ordner>", sizeof(line));
            k = slen(line);
        } else {
            scopy(line, an, sizeof(line));
            k = lpad(slen(line), 20);
            fmtnum(an, de[i].size);
            k = lpad(k, 20 + 11 - (short)slen(an));
            scat(line, an, sizeof(line));
            k = slen(line);
        }
        line[k++] = ' '; line[k++] = ' ';
        two(line + k, de[i].date & 31); k += 2; line[k++] = '.';
        two(line + k, de[i].date >> 5 & 15); k += 2; line[k++] = '.';
        two(line + k, (1980 + (de[i].date >> 9)) / 100); k += 2;
        two(line + k, (1980 + (de[i].date >> 9)) % 100); k += 2;
        line[k++] = ' ';
        two(line + k, de[i].time >> 11); k += 2; line[k++] = ':';
        two(line + k, de[i].time >> 5 & 63); k += 2;
        line[k] = 0;
        GuiSendMessageStr(hdat, LB_ADDSTRING, 0, line);
    }
    GuiSendMessage(hdat, LB_SETCURSEL, 0, 0);
    GuiOemToAnsi(cwd, line);
    if (slen(line) > 3)
        scat(line, "\\", sizeof(line));
    scat(line, "*.*", sizeof(line));
    GuiSetWindowText(W->h, line);
    status();
}

/* Ordner cwd nach de[] (ohne Anzeige) */
static void scan(void)
{
    WORD n, i, nd = 0;
    nent = npool = 0;
    /* Ordner vorn einsortieren, Dateien hinten anhaengen */
    for (n = 0; nent < NENT; n++) {
        if (FAPI_FAILED(DosFindEntry(&e, n, cwd)))
            break;
        if (e.attr & 0x06)                      /* versteckt, System    */
            continue;
        if (e.name[0] == '.' && (!e.name[1] || (e.name[1] == '.' && !e.name[2])))
            continue;
        if (e.attr & 0x10) {
            for (i = nent; i > nd; i--)          /* Platz vorn schaffen   */
                swap(i, i - 1);
            if (!add(nd)) {
                for (i = nd; i < nent; i++)      /* zurueck               */
                    swap(i, i + 1);
                break;
            }
            nd++;
        } else if (!add(nent))
            break;
        nent++;
    }
    ndir = nd;
    sort(0, ndir);
    sort(ndir, nent - ndir);
}

static void read_dir(void)
{
    scan();
    fill();
}

/* Index in de[] der Auswahl rechts, -2 = [..], -1 = keine */
static short list_sel(void)
{
    short s = (short)GuiSendMessage(hdat, LB_GETCURSEL, 0, 0);
    if (s < 0)
        return -1;
    if (slen(cwd) > 3) {
        if (s == 0)
            return -2;
        s--;
    }
    return s < (short)nent ? s : -1;
}

static void full(char *d, WORD i)
{
    join(d, cwd, NAME(i), FAPI_PATHLEN);
}

/* ---- Ordnerbaum (links) -------------------------------------------------- */
/* Pfad des Knotens i (OEM) */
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
        fcpy(selnm, TNAME(st[--n]), sizeof(selnm));
        join(d, d, selnm, FAPI_PATHLEN);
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

/* Merker "letztes Kind" neu: von hinten, je Ebene gesehen ja/nein */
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

/* Namenspuffer zusammenschieben (zugeklappte Zweige lassen Luecken) */
static void tree_gc(void)
{
    WORD cur = 0, i, best, n;
    for (;;) {
        best = 0xFFFF;
        for (i = 0; i < ntn; i++)
            if (tn[i].off >= cur && (best == 0xFFFF || tn[i].off < tn[best].off))
                best = i;
        if (best == 0xFFFF)
            break;
        n = fslen(TNAME(best)) + 1;
        if (tn[best].off != cur) {
            WORD k;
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
    if (tsel >= pos && tsel + 1 < ntn && pos <= tsel && tsel != pos)
        tsel++;
    return 1;
}

/* Unterordner von i lesen und sortiert dahinter einfuegen */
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
        if (!(e.attr & 0x10) || (e.attr & 0x06))
            continue;
        if (e.name[0] == '.' && (!e.name[1] || (e.name[1] == '.' && !e.name[2])))
            continue;
        for (p = 0; p < cnt && ncmp(TNAME(i + 1 + p), e.name) < 0; p++)
            ;
        if (!tree_ins(i + 1 + p, e.name, l))
            break;
        cnt++;
    }
    tn[i].fl |= TF_OPEN;
    if (cnt)
        tn[i].fl &= ~TF_NONE;
    else
        tn[i].fl |= TF_NONE;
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
        GuiMessageBox(hmain, "Der Ordner l\xE4\xDFt sich nicht \xF6" "ffnen.", "Dateien",
                      MB_OK | MB_ICONEXCLAMATION);
    scopy(cwd, path, sizeof(cwd));
    DosChDir(path);                             /* fuer gestartete Programme */
    read_dir();
    tree_show();
}

/* Kinder eines Knotens neu lesen (nach Aenderungen), offen bleibt offen */
static void tree_reload(WORD i)
{
    if (tn[i].fl & TF_OPEN) {
        tree_collapse(i);
        tree_expand(i);
    } else
        tn[i].fl &= ~TF_NONE;
}

/* Kind von i mit Namen nm (ohne Gross/klein), sonst 0xFFFF */
static WORD tree_child(WORD i, const char *nm)
{
    WORD k = i + 1;
    BYTE l = tn[i].lev + 1;
    for (; k < ntn && tn[k].lev >= l; k++)
        if (tn[k].lev == l && !ncmp(TNAME(k), nm))
            return k;
    return 0xFFFF;
}

/* Baum neu fuer cwd: Stamm offen, Weg zum Ordner offen */
static void tree_init(void)
{
    WORD node = 0, k;
    char *p, *q;
    char root[4];
    GuiInvalidateRect(hmain, 0, 1);             /* Laufwerksleiste       */
    ntn = ntp = tsel = ttop = 0;
    root[0] = cwd[0]; root[1] = ':'; root[2] = '\\'; root[3] = 0;
    tree_ins(0, root, 0);
    tree_expand(0);
    scopy(path, cwd, sizeof(path));
    p = path + 3;
    while (*p) {
        q = p;
        while (*q && *q != '\\')
            q++;
        if (*q)
            *q++ = 0;
        tree_expand(node);
        k = tree_child(node, p);
        if (k == 0xFFFF)
            break;
        node = k;
        p = q;
    }
    tree_select(node);
}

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
        return;
    }
    if (i != tsel)
        tree_select(i);
}

/* kleine Bilder: Ordner (offen fuer die Auswahl), Laufwerk */
static void draw_folder(HDC dc, short x, short y, int open)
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
}

static void draw_drive(HDC dc, short x, short y, BYTE kind)
{
    GuiSelectObject(dc, GuiGetStockObject(BLACK_PEN));
    GuiSelectObject(dc, GuiGetStockObject(kind == 2 ? WHITE_BRUSH : LTGRAY_BRUSH));
    if (kind == 2) {                            /* CD: Scheibe             */
        GuiEllipse(dc, x + 1, y - 6, x + 14, y + 7);
        GuiEllipse(dc, x + 6, y - 1, x + 9, y + 2);
        return;
    }
    if (kind == 0 || kind == 4) {               /* Diskette, Wechselplatte */
        GuiRectangle(dc, x, y - 6, x + 15, y + 7);
        GuiSelectObject(dc, GuiGetStockObject(WHITE_BRUSH));
        GuiRectangle(dc, x + 3, y - 6, x + 12, y);
        return;
    }
    GuiRectangle(dc, x, y - 3, x + 16, y + 5);  /* Platte                  */
    GuiSetPixel(dc, x + 12, y + 1, RGB(0, 160, 0));
    GuiSetPixel(dc, x + 13, y + 1, RGB(0, 160, 0));
    if (kind == 3) {                            /* Netz: Kabel darunter    */
        GuiMoveTo(dc, x + 8, y + 5);
        GuiLineTo(dc, x + 8, y + 8);
        GuiMoveTo(dc, x + 2, y + 8);
        GuiLineTo(dc, x + 15, y + 8);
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
            }
            if (l)
                draw_folder(dc, ix, ym, i == tsel);
            else
                draw_drive(dc, ix, ym, dkind[up(cwd[0]) - 'A']);
            fcpy(line, TNAME(i), sizeof(line));
            GuiOemToAnsi(line, an);
            if (!l)
                an[2] = 0;                       /* Stamm: "C:"          */
            r.left = ix + 18;
            r.top = y + 1;
            r.right = r.left + LOWORD(GuiGetTextExtent(dc, an, slen(an))) + 4;
            r.bottom = y + rh - 1;
            if (i == tsel) {
                if (foc) {
                    HBRUSH b = GuiCreateSolidBrush(GuiGetSysColor(COLOR_HIGHLIGHT));
                    GuiFillRect(dc, &r, b);
                    GuiDeleteObject(b);
                    GuiSetTextColor(dc, GuiGetSysColor(COLOR_HIGHLIGHTTEXT));
                } else
                    GuiFrameRect(dc, &r, GuiGetStockObject(GRAY_BRUSH));
            }
            GuiTextOut(dc, r.left + 2, y + (rh - th) / 2, an, slen(an));
            if (i == tsel && foc)
                GuiSetTextColor(dc, GuiGetSysColor(COLOR_WINDOWTEXT));
        }
        alast[l] = (BYTE)last;
    }
    GuiEndPaint(h, &ps);
}

static long treeproc2(HWND h, WORD m, WORD wp, DWORD lp)
{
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
        lastf = h;                              /* nach Dialogen zurueck */
    case WM_KILLFOCUS:
        GuiInvalidateRect(h, 0, 1);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        WORD i = ttop + (WORD)((short)HIWORD(lp) / rh);
        GuiSetFocus(h);
        if (i >= ntn)
            return 0;
        if (m == WM_LBUTTONDBLCLK) {
            tsel = i;
            tree_key(VK_RETURN);
        } else if (i != tsel)
            tree_select(i);
        return 0;
    }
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
    W = ow;
    return r;
}

/* ---- Laufwerke ----------------------------------------------------------- */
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

static void set_drive(short d)
{
    if (FAPI_FAILED(DosSelectDisk(d))) {
        GuiMessageBox(hmain, "Laufwerk nicht bereit.", "Dateien", MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    DosQCurDir(path);                          /* leere Diskette?       */
    if (FAPI_FAILED(DosFindEntry(&e, 0, 0)) && dkind[d] != 1 && dkind[d] != 3) {
        static struct fapi_fsinfo fs;
        if (!FAPI_FAILED(DosQFSInfo(d, &fs)) && (fs.flags & FSI_NOMEDIA)) {
            GuiMessageBox(hmain, "Laufwerk nicht bereit - kein Datentr\xE4ger eingelegt.",
                          "Dateien", MB_OK | MB_ICONEXCLAMATION);
            DosSelectDisk(up(cwd[0]) - 'A');
            return;
        }
    }
    DosQCurDir(cwd);
    tree_init();
}

static void drive_paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    short k, x, cdrv = -1;
    RECT r;
    char s[2];
    struct dw *ow = W;
    if (act())
        cdrv = up(cwd[0]) - 'A';
    W = ow;
    GuiSetBkMode(dc, TRANSPARENT);
    for (k = 0; k < ndrv; k++) {
        x = 4 + k * DBW;
        r.left = x; r.top = 3; r.right = x + DBW - 3; r.bottom = DBH - 3;
        if (drv[k] == cdrv) {
            GuiFillRect(dc, &r, GuiGetStockObject(WHITE_BRUSH));
            GuiFrameRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
        }
        draw_drive(dc, x + 2, DBH / 2, dkind[drv[k]]);
        s[0] = (char)('a' + drv[k]);
        s[1] = 0;
        GuiTextOut(dc, x + 21, (DBH - th) / 2, s, 1);
    }
    GuiEndPaint(h, &ps);
}

/* ---- Auswahl fuer die Befehle ---------------------------------------------- */
/* Pfad und Name der Auswahl (Fokus Baum oder Liste) -> 0 keine */
static int get_sel(char *p, const char **nm, int *isdir, int *intree)
{
    short i;
    if (!W)
        return 0;
    *intree = GuiGetFocus() == htree;
    if (*intree) {
        if (!tsel)
            return 0;
        tree_path(tsel, p);
        fcpy(selnm, TNAME(tsel), sizeof(selnm));
        *nm = selnm;
        *isdir = 1;
        return 1;
    }
    i = list_sel();
    if (i < 0)
        return 0;
    full(p, i);
    *nm = NAME(i);
    *isdir = (de[i].attr & 0x10) != 0;
    return 1;
}

/* Nach Aenderungen: Baum am betroffenen Knoten und Liste neu */
static void refresh(int intree)
{
    WORD n = intree ? tree_parent(tsel) : tsel;
    if (intree)
        tsel = n;
    tree_reload(n);
    tree_select(n);
}

static void open_sel(void)
{
    short i = list_sel();
    if (i == -2) {
        if (tsel)
            tree_select(tree_parent(tsel));
        return;
    }
    if (i < 0)
        return;
    if (de[i].attr & 0x10) {
        WORD k;
        scopy(an, NAME(i), sizeof(an));
        tree_expand(tsel);
        k = tree_child(tsel, an);
        if (k != 0xFFFF)
            tree_select(k);
        else {                                  /* Baum voll: nur wechseln */
            join(cwd, cwd, an, sizeof(cwd));
            read_dir();
        }
        return;
    }
    full(path, i);
    if (ext_is(path, "EXE COM BAT CMD"))
        scopy(line, path, sizeof(line));
    else if (ext_is(path, "TXT INI CFG LOG MAC C H ASM INC BAS PAS MD LST ME DOC SYS")) {
        scopy(line, "NOTIZEN.EXE ", sizeof(line));
        scat(line, path, sizeof(line));
    } else {
        GuiMessageBox(hmain, "F\xFCr diese Dateiart ist kein Programm zugeordnet.",
                      "Dateien", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (ext_is(path, "CMD")) {
        scopy(path2, "CMD.EXE /C ", sizeof(path2));
        scat(path2, line, sizeof(path2));
        scopy(line, path2, sizeof(line));
    }
    GuiOemToAnsi(line, an);
    if (GuiWinExec(an, SW_SHOWNORMAL) < 32)
        GuiMessageBox(hmain, "Das Programm lie\xDF sich nicht starten.", "Dateien",
                      MB_OK | MB_ICONEXCLAMATION);
}

/* Kopieren/Verschieben: Ziel abfragen (Verzeichnis oder neuer Name) */
static void copy_move(int move)
{
    const char *nm;
    int isdir, intree;
    if (!get_sel(path, &nm, &isdir, &intree))
        return;
    scopy(line, nm, sizeof(line));              /* nm zeigt in Puffer   */
    GuiOemToAnsi(cwd, an);
    if (!GuiInputBox(hmain, move ? "Verschieben" : "Kopieren",
                     move ? "Verschieben nach:" : "Kopieren nach:", an, 200) || !an[0])
        return;
    GuiAnsiToOem(an, path2);
    scopy(an, path2, sizeof(an));
    if (abs_path(an, path2)) {
        GuiMessageBox(hmain, "Ung\xFCltiges Ziel.", "Dateien", MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    if (is_dir(path2))                          /* ins Verzeichnis       */
        join(path2, path2, line, sizeof(path2));
    {
        WORD k = 0;
        while (path[k] && up(path[k]) == up(path2[k]))
            k++;
        if (!path[k] && !path2[k])
            return;                             /* auf sich selbst       */
    }
    op_err = 0;
    busy(1);
    if (move && up(path[0]) == up(path2[0]) && !FAPI_FAILED(DosMove(path, path2)))
        ;                                       /* gleiches Laufwerk     */
    else {
        copy_tree(path, isdir, path2);
        if (move && !op_err)
            remove_tree(path, isdir);
    }
    busy(0);
    refresh(intree && move);
    report(move ? "Verschieben" : "Kopieren");
}

static void rename_sel(void)
{
    const char *nm;
    int isdir, intree;
    if (!get_sel(path, &nm, &isdir, &intree))
        return;
    GuiOemToAnsi(nm, an);
    if (!GuiInputBox(hmain, "Umbenennen", "Neuer Name:", an, 200) || !an[0])
        return;
    GuiAnsiToOem(an, line);
    scopy(path2, path, sizeof(path2));          /* Ordner der Auswahl    */
    {
        WORD k = slen(path2);
        while (k > 3 && path2[k - 1] != '\\')
            k--;
        path2[k] = 0;
    }
    join(path2, path2, line, sizeof(path2));
    if (FAPI_FAILED(DosMove(path, path2)))
        GuiMessageBox(hmain, "Umbenennen nicht m\xF6glich.", "Dateien", MB_OK | MB_ICONEXCLAMATION);
    refresh(intree);
}

static void delete_sel(void)
{
    const char *nm;
    int isdir, intree;
    if (!get_sel(path, &nm, &isdir, &intree))
        return;
    GuiOemToAnsi(nm, an);
    scopy(line, isdir ? "Ordner \"" : "Datei \"", sizeof(line));
    scat(line, an, sizeof(line));
    scat(line, isdir ? "\" mit allem Inhalt l\xF6schen?" : "\" l\xF6schen?", sizeof(line));
    if (GuiMessageBox(hmain, line, "L\xF6schen", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    if (intree) {                               /* nicht im Ordner stehen */
        tree_path(tree_parent(tsel), path2);
        DosChDir(path2);
    }
    op_err = 0;
    busy(1);
    remove_tree(path, isdir);
    busy(0);
    refresh(intree);
    report("L\xF6schen");
}

static void mkdir_(void)
{
    if (!W)
        return;
    an[0] = 0;
    if (!GuiInputBox(hmain, "Ordner anlegen", "Name des neuen Ordners:", an, 200) || !an[0])
        return;
    GuiAnsiToOem(an, line);
    join(path, cwd, line, sizeof(path));
    if (FAPI_FAILED(DosMkDir(path)))
        GuiMessageBox(hmain, "Der Ordner lie\xDF sich nicht anlegen.", "Dateien",
                      MB_OK | MB_ICONEXCLAMATION);
    tree_reload(tsel);
    tree_expand(tsel);                          /* neuen Ordner zeigen   */
    tree_select(tsel);
}

/* ---- Verzeichnisfenster (MDI-Kinder) -------------------------------------- */
static void layout(void)
{
    RECT r;
    GuiGetClientRect(W->h, &r);
    if (split > r.right - 60) split = r.right - 60;
    if (split < 40) split = 40;
    GuiMoveWindow(htree, 0, 0, split, r.bottom, 1);
    GuiMoveWindow(hdat, split + SPW, 0, r.right - split - SPW, r.bottom, 1);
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
        if (htree)
            GuiSetFocus(lastf ? lastf : htree);
        return 0;
    case WM_MDIACTIVATE:
        if (wp && htree) {                      /* wird aktiv            */
            scan();                             /* de[] gehoert ihm      */
            status();
            DosSelectDisk(up(cwd[0]) - 'A');
            DosChDir(cwd);
            GuiInvalidateRect(hmain, 0, 1);
        }
        break;
    case WM_LBUTTONDOWN:                        /* Teilung ziehen        */
        if (x >= split - 2 && x < split + SPW + 2) {
            drag = 1;
            GuiSetCapture(h);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (drag && x != split) {
            split = x;
            layout();
        }
        return 0;
    case WM_LBUTTONUP:
        if (drag) {
            drag = 0;
            GuiReleaseCapture();
        }
        return 0;
    case WM_COMMAND:
        if (wp == ID_DATEIEN) {
            if (HIWORD(lp) == LBN_DBLCLK)
                open_sel();
            else if (HIWORD(lp) == LBN_SETFOCUS)
                lastf = hdat;
            return 0;
        }
        break;
    case WM_DESTROY:
        if (W->x_tn)
            DosFreeSeg(FP_SEG(W->x_tn));
        W->x_tn = 0;
        W->h = 0;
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
    if (ow && !ow->h)                           /* eben geschlossen      */
        ow = 0;
    W = ow;
    return r;
}

/* neues Verzeichnisfenster fuer Ordner dir (OEM) */
static void new_window(const char *dir)
{
    short k;
    WORD seg;
    struct dw *d;
    for (k = 0; k < NWIN && dws[k].h; k++)
        ;
    if (k >= NWIN) {
        GuiMessageBox(hmain, "Es sind schon zu viele Fenster offen.", "Dateien",
                      MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    seg = DosAllocSeg(NNODE * sizeof(struct tnode) + TPOOL);
    if (FAPI_FAILED(seg)) {
        GuiMessageBox(hmain, "Zu wenig Speicher f\xFCr ein weiteres Fenster.", "Dateien",
                      MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    d = &dws[k];
    d->x_tn = MK_FP(seg, 0);
    d->x_tp = MK_FP(seg, NNODE * sizeof(struct tnode));
    d->x_htree = d->x_hdat = d->x_lastf = 0;
    d->x_ntn = d->x_ntp = d->x_tsel = d->x_ttop = 0;
    d->x_tvis = 1;
    d->x_split = 180;
    d->x_drag = 0;
    scopy(d->x_cwd, dir, sizeof(d->x_cwd));
    newslot = k;
    GuiOemToAnsi(dir, an);
    d->h = 0;
    W = d;
    {
        RECT r;                                 /* erstes fuellt den Rahmen */
        GuiGetClientRect(hclient, &r);
        if (k == 0 && !dws[1].h)
            GuiMDICreate(hclient, "DFenster", an, 0, 0, r.right, r.bottom, 0, 0);
        else
            GuiMDICreate(hclient, "DFenster", an, 8 + k * 24, 6 + k * 24,
                         r.right * 3 / 4, r.bottom * 3 / 4, 0, 0);
    }
    newslot = -1;
    if (!d->h) {
        DosFreeSeg(seg);
        d->x_tn = 0;
        W = 0;
        return;
    }
    htree = GuiCreateWindow(0, "DBaum", 0, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL,
                            0, 0, 180, 200, d->h, ID_BAUM, 0);
    hdat = GuiCreateWindow(0, "LISTBOX", 0, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER |
                           WS_VSCROLL | LBS_NOTIFY, 185, 0, 300, 200, d->h, ID_DATEIEN, 0);
    layout();
    tree_init();
    GuiSetFocus(htree);
}

static void close_win(void)
{
    HWND a = (HWND)GuiSendMessage(hclient, WM_MDIGETACTIVE, 0, 0);
    if (a)
        GuiSendMessage(hclient, WM_MDIDESTROY, a, 0);
    if (!act()) {                               /* keins mehr offen      */
        GuiSetWindowText(hstat, "");
        GuiInvalidateRect(hmain, 0, 1);
    }
}

/* ---- Rahmen ---------------------------------------------------------------- */
static long frameproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    switch (m) {
    case WM_CREATE:
        hclient = GuiCreateMDIClient(h, hwin, ID_FIRST, ID_CLIENT);
        hstat = GuiCreateWindow(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_LEFT,
                                6, 240, 300, 18, h, ID_STATUS, 0);
        return 0;
    case WM_SIZE:
        GuiMoveWindow(hclient, 0, DBH, x, y - DBH - 22, 1);
        GuiMoveWindow(hstat, 6, y - 20, x - 12, 18, 1);
        return 0;
    case WM_PAINT:
        drive_paint(h);
        return 0;
    case WM_LBUTTONDOWN:
        if (y < DBH && act()) {                 /* Laufwerksleiste       */
            short k = (x - 4) / DBW;
            if (x >= 4 && k < ndrv && drv[k] != up(cwd[0]) - 'A')
                set_drive(drv[k]);
        }
        return 0;
    case WM_COMMAND:
        if (wp >= ID_OEFFNEN && wp <= ID_INFO && wp != ID_ENDE && wp != ID_INFO
            && wp != ID_AKTUELL && !act())
            return 0;                           /* kein Fenster offen    */
        switch (wp) {
        case ID_OEFFNEN:
            if (GuiGetFocus() == htree)
                tree_key(VK_RETURN);
            else
                open_sel();
            return 0;
        case ID_KOPIEREN: copy_move(0); return 0;
        case ID_VERSCH: copy_move(1); return 0;
        case ID_UMBEN: rename_sel(); return 0;
        case ID_LOESCHEN: delete_sel(); return 0;
        case ID_NEUORD: mkdir_(); return 0;
        case ID_AKTUELL:
            drives();
            GuiInvalidateRect(h, 0, 1);
            if (act())
                tree_init();
            return 0;
        case ID_EBENE: tree_expand(tsel); tree_show(); return 0;
        case ID_ZWEIG: {                        /* ganzer Zweig offen     */
            WORD i = tsel, j;
            BYTE l = tn[i].lev;
            for (j = i; j < ntn && (j == i || tn[j].lev > l); j++)
                tree_expand(j);
            tree_show();
            return 0;
        }
        case ID_REDUZ:
            if (tn[tsel].fl & TF_OPEN)
                tree_collapse(tsel);
            tree_show();
            return 0;
        case ID_NEUFENST:
            if (act())
                scopy(path2, cwd, sizeof(path2));
            else
                DosQCurDir(path2);
            new_window(path2);
            return 0;
        case ID_UEBER: GuiSendMessage(hclient, WM_MDICASCADE, 0, 0); return 0;
        case ID_NEBEN: GuiSendMessage(hclient, WM_MDITILE, 0, 0); return 0;
        case ID_ANORD: GuiSendMessage(hclient, WM_MDIICONARRANGE, 0, 0); return 0;
        case ID_SCHLIESS: close_win(); return 0;
        case ID_ENDE: GuiDestroyWindow(h); return 0;
        case ID_INFO:
            GuiMessageBox(h, "Dateien - Dateiverwaltung der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Je Fenster links der Ordnerbaum, rechts der Inhalt.\n"
                          "Tab wechselt, + und - klappen auf und zu,\n"
                          "Strg+Buchstabe w\xE4hlt das Laufwerk,\n"
                          "Fenster/Neues Fenster \xF6" "ffnet ein weiteres.", "Info",
                          MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        break;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefFrameProc(h, hclient, m, wp, lp);
}

void main(void)
{
    HMENU mb, m1, m2, m3, m4, m5;
    MSG msg;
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
    if (*a) {                                   /* Verzeichnis als Argument */
        if (a[1] == ':')
            DosSelectDisk(up(a[0]) - 'A');
        DosChDir(a);
    }
    GuiRegisterClass("Dateien", frameproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("DFenster", dirproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("DBaum", treeproc, CS_DBLCLKS, GuiGetStockObject(WHITE_BRUSH), 0, 0);
    tpen = GuiCreatePen(0, 1, RGB(128, 128, 128));
    ybrush = GuiCreateSolidBrush(RGB(255, 255, 0));
    dc = GuiGetDC(0);
    GuiGetTextMetrics(dc, &tm);
    GuiReleaseDC(0, dc);
    th = tm.tmHeight;
    rh = th + 3 > 18 ? th + 3 : 18;
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_OEFFNEN, "\xD6&ffnen\tEingabe");
    GuiAppendMenu(m1, MF_STRING, ID_VERSCH, "&Verschieben...\tF7");
    GuiAppendMenu(m1, MF_STRING, ID_KOPIEREN, "&Kopieren...\tF8");
    GuiAppendMenu(m1, MF_STRING, ID_LOESCHEN, "&L\xF6schen...\tEntf");
    GuiAppendMenu(m1, MF_STRING, ID_UMBEN, "&Umbenennen...");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_NEUORD, "Ver&zeichnis erstellen...");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "&Beenden");
    m2 = GuiCreatePopupMenu();
    GuiAppendMenu(m2, MF_STRING, ID_EBENE, "&Eine Ebene erweitern\t+");
    GuiAppendMenu(m2, MF_STRING, ID_ZWEIG, "&Zweig erweitern");
    GuiAppendMenu(m2, MF_STRING, ID_REDUZ, "Zweig &reduzieren\t-");
    m3 = GuiCreatePopupMenu();
    GuiAppendMenu(m3, MF_STRING, ID_AKTUELL, "&Aktualisieren\tF5");
    m5 = GuiCreatePopupMenu();
    GuiAppendMenu(m5, MF_STRING, ID_NEUFENST, "&Neues Fenster");
    GuiAppendMenu(m5, MF_STRING, ID_SCHLIESS, "&Schlie\xDF" "en\tStrg+F4");
    GuiAppendMenu(m5, MF_STRING, ID_UEBER, "\xDC&" "berlappend\tUmschalt+F5");
    GuiAppendMenu(m5, MF_STRING, ID_NEBEN, "&Nebeneinander\tUmschalt+F4");
    GuiAppendMenu(m5, MF_STRING, ID_ANORD, "Symbole &anordnen");
    m4 = GuiCreatePopupMenu();
    GuiAppendMenu(m4, MF_STRING, ID_INFO, "&Info...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Datei");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Verzeichnisstruktur");
    GuiAppendMenu(mb, MF_POPUP, m3, "&Ansicht");
    GuiAppendMenu(mb, MF_POPUP, m5, "&Fenster");
    GuiAppendMenu(mb, MF_POPUP, m4, "&Hilfe");
    drives();
    hwin = m5;
    hmain = GuiCreateWindow(0, "Dateien", "Dateien", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            10, 20, 620, 420, 0, mb, 0);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    DosQCurDir(path2);
    new_window(path2);
    GuiUpdateWindow(hmain);
    while (GuiGetMessage(&msg, 0, 0, 0)) {
        if (msg.message == WM_KEYDOWN) {
            WORD k = msg.wParam;
            int ctrl = GuiGetKeyState(VK_CONTROL) < 0, shift = GuiGetKeyState(VK_SHIFT) < 0;
            if ((k == VK_F6 || k == VK_TAB) && ctrl) {
                GuiSendMessage(hclient, WM_MDINEXT, 0, 0);
                continue;
            }
            if (ctrl && k == VK_F4) {                 /* Fenster schliessen */
                close_win();
                continue;
            }
            if (shift && (k == VK_F5 || k == VK_F4)) {
                GuiSendMessage(hclient, k == VK_F5 ? WM_MDICASCADE : WM_MDITILE, 0, 0);
                continue;
            }
            if (k == VK_F5) { GuiSendMessage(hmain, WM_COMMAND, ID_AKTUELL, 0); continue; }
            if (act()) {
                HWND f = GuiGetFocus();
                if (k == VK_DELETE) { delete_sel(); continue; }
                if (k == VK_F7) { copy_move(1); continue; }
                if (k == VK_F8) { copy_move(0); continue; }
                if (k == VK_TAB) {
                    GuiSetFocus(f == htree ? hdat : htree);
                    continue;
                }
                if (k == VK_RETURN && f == hdat) { open_sel(); continue; }
                if (k == VK_BACK && tsel) { tree_select(tree_parent(tsel)); continue; }
                if (k >= 'A' && k <= 'Z' && ctrl) {
                    short i;
                    for (i = 0; i < ndrv; i++)
                        if (drv[i] == k - 'A' && drv[i] != up(cwd[0]) - 'A')
                            set_drive(drv[i]);
                    continue;
                }
            }
        }
        GuiTranslateMessage(&msg);
        GuiDispatchMessage(&msg);
    }
    GuiTerm();
    DosExit(0);
}
