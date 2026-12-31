/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DISKMAN.EXE - Festplatten-Manager der Oberflaeche (6.7, 24.12.2026,
 * docs/WERKZEUGE.md "DISKMAN"): Partitionen anlegen, loeschen, aktivieren,
 * formatieren und einhaengen (Buchstabe, Ordner oder keiner).
 *
 * Oben ein Balken je Festplatte, darunter die Partitionen der gewaehlten
 * (die Fuge dazwischen laesst sich ziehen), unten die vorgemerkten Schritte: Alles wird erst gesammelt und laesst sich
 * zuruecknehmen; auf die Platten kommt es mit "Anwenden". Die Tabellen und
 * alle Regeln dazu stehen in partplan.c (gemeinsam mit CFDISK), formatiert
 * wird mit FORMAT.EXE, eingehaengt mit DosAssignDrive/DosJoin und dauerhaft
 * ueber MOUNT= in der CONFIG.SYS.
 *
 * 7.x (FAPI32): Buchstaben vergibt dort der Kernel, deshalb fehlt "Einhaengen",
 * und wachsen kann noch kein Dateisystem; dafuer kommen ext4 und NTFS dazu.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "../include/guiproto.h"
#include "partplan.h"

typedef unsigned long ul;
static char tmp[260], line[300], tx[128];
#define upc up
#define CFG_NO_PUT
#include "ctl_cfg.c"

#define TITLE "Festplatten-Manager"

/* pinfo.fmt */
#define FM_FAT   1                      /* 1 + FS_*                       */
#define FM_FAT32 2
#define FM_HPFS  3
#define FM_EXT2  4
#define FM_EXT3  5
#define FM_EXT4  6                      /* nur 7.x                        */
#define FM_NTFS  7
/* pinfo.mk: was mit dem Einhaengepunkt geschieht */
#define MK_SAME  0
#define MK_DRIVE 1                      /* ml = Laufwerk                  */
#define MK_PATH  2                      /* ml = Nummer in paths[]         */
#define MK_NONE  3
#define MK_AUTO  4                      /* MOUNT= weg, naechster freier    */

/* Menue und Knoepfe */
#define ID_RELOAD 101
#define ID_EXIT   102
#define ID_UNDO   103
#define ID_CLEAR  104
#define ID_APPLY  105
#define ID_NEW    106
#define ID_DEL    107
#define ID_ACT    108
#define ID_TYPE   109
#define ID_FMT    110
#define ID_MNT    111
#define ID_HELP   112
#define ID_ABOUT  113
#define ID_TABLE  114
#define ID_GROW   115
#define ID_STEPS  120

#ifdef FAPI32
#define NBTN 5
#else
#define NBTN 7
#endif
static HWND hmain, hbars, htab, hsteps, hbtn[NBTN];
static RECT rlab;                       /* "Vorgemerkte Schritte: n"      */
#ifdef FAPI32
static const WORD btnid[NBTN] = { ID_NEW, ID_DEL, ID_FMT, ID_UNDO, ID_APPLY };
#else
static const WORD btnid[NBTN] = { ID_NEW, ID_DEL, ID_GROW, ID_FMT, ID_MNT, ID_UNDO, ID_APPLY };
#endif
static HMENU hmenu, mpart, medit;
static HFONT hf;                        /* kleine Schrift                 */
static HCURSOR hwait, harrow, hsize;
static short barpos, tabpos;            /* erste sichtbare Platte/Zeile   */
static short barw;                      /* Hoehe von Hand, 0 = von selbst */
static short spy, spd, spl, spdrag;         /* Teiler: oben, Griff, zieht     */
static char sysdrv = 2;                 /* Startlaufwerk (0 = A:)         */

/* belegter Platz je Zeile von mt[], nach und nach ermittelt (WM_TIMER) */
static ul fr_kb[32];
static struct { char label[12]; ul serial; } mid[32];   /* Kennung dazu    */
#define FR_ASK  0xFFFFFFFFUL
#define FR_NONE 0xFFFFFFFEUL
static short fr_next;

/* Ordner zum Einhaengen (OEM, voller Pfad) */
#define NPATH 12
#define PATHN 68
static char paths[NPATH][PATHN];
static unsigned npath;

/* vorgemerkte Schritte: Platte vorher + Text, im eigenen Segment */
#define NSTEP 40
struct step { unsigned char d, npath; unsigned cur; char text[100]; struct dsk was; };
static unsigned stseg, nstep;
#ifdef FAPI32
#define STEP(i) ((struct step *)stseg + (i))
#else
#define STEP(i) ((struct step __far *)(((ul)stseg << 16) | ((i) * sizeof(struct step))))
#endif

#ifdef FAPI32
#define NFS 7
static const char *const fsn[NFS] = { "FAT", "FAT32", "HPFS", "ext2", "ext3", "ext4", "NTFS" };
static const char *const fsopt[NFS] = { "FAT", "FAT32", "HPFS", "EXT2", "EXT3", "EXT4", "NTFS" };
#else
#define NFS 5
static const char *const fsn[NFS] = { "FAT", "FAT32", "HPFS", "ext2", "ext3" };
static const char *const fsopt[NFS] = { "FAT", "FAT32", "HPFS", "EXT2", "EXT3" };
#endif
/* FM_* -> FS_* (partlib.h): NTFS hat den Typ von HPFS */
static int fs_of(int fm) { return fm == FM_NTFS ? FS_HPFS : fm > FM_EXT2 ? FS_EXT2 : fm - 1; }

/* ---- kleine Hilfen ------------------------------------------------------- */
static void add(char *d, const char *s) { scat(d, s, 300); }
static void addn(char *d, ul v) { scat(d, ns(v, 0), 300); }
static void add_oem(char *d, const char *s)
{
    static char b[FAPI_PATHLEN];
    GuiOemToAnsi(s, b);
    scat(d, b, 300);
}
static short ask(HWND h, const char *t, WORD fl) { return GuiMessageBox(h, t, TITLE, fl); }
static void warn(HWND h, const char *t) { ask(h, t, MB_OK | MB_ICONEXCLAMATION); }

/* Dateisystem einer Partition, wie es nach dem Anwenden heisst */
static const char *fs_name(struct row *r)
{
    struct part *p = row_part(r);
    struct pinfo *f = row_info(r);
    if (f->fmt)
        return fsn[f->fmt - 1];
    if (f->sys[0] && f->sys[0] != 'U')
        return f->sys;
    return f->isnew ? "leer" : type_str(r->d, p->type);
}

/* Dateisystem, wie es FORMAT anlegt: passt es zum Typ? */
static unsigned fm_of(struct row *r)
{
    struct part *p = row_part(r);
    struct pinfo *f = row_info(r);
    if (f->fmt)
        return f->fmt;
    if (same(f->sys, "ext3"))
        return FM_EXT3;
#ifdef FAPI32
    if (same(f->sys, "ext4"))
        return FM_EXT4;
    if (same(f->sys, "NTFS"))
        return FM_NTFS;
#endif
    if (p->type == 0x83)
        return FM_EXT2;
    if (p->type == 0x07 && ds[r->d].gpt && !same(f->sys, "HPFS"))
        return p->size > FAT_MAX || same(f->sys, "FAT32") ? FM_FAT32 : FM_FAT;
    if (p->type == 0x07)
        return FM_HPFS;
    return p->type == 0x0B || p->type == 0x0C ? FM_FAT32 : FM_FAT;
}

static struct mnt *row_mnt(struct row *r)
{
    return is_part(r) && !row_info(r)->isnew ? mount_of(r->d, row_part(r)) : 0;
}

/* Liegt das Startlaufwerk in der Zeile (auch: in der erweiterten)? */
static int is_sys(struct row *r)
{
    unsigned i;
    struct mnt *m;
    if (r->kind == R_EXT) {
        for (i = 0; i < nmnt; i++)
            if (mt[i].drive == (unsigned char)sysdrv && mt[i].disk == r->d &&
                mt[i].start >= r->start && mt[i].start < r->start + r->size)
                return 1;
        return 0;
    }
    m = row_mnt(r);
    return m && m->drive == (unsigned char)sysdrv;
}

/* Einhaengepunkt der Zeile an d anhaengen (ANSI), geplant oder jetzt */
static void add_mount(char *d, struct row *r)
{
    struct pinfo *f = row_info(r);
    static char b[FAPI_PATHLEN];
    switch (f->mk) {
    case MK_DRIVE:
        b[0] = (char)('A' + f->ml);
        b[1] = ':';
        b[2] = 0;
        add(d, b);
        return;
    case MK_PATH:
        add_oem(d, paths[f->ml]);
        return;
    case MK_NONE:
        add(d, "keins");
        return;
    case MK_AUTO:
        add(d, "autom.");
        return;
    }
    if (f->isnew)
        add(d, "autom.");
    else if (mount_str(r, b))
        add_oem(d, b);
    else
        add(d, row_mnt(r) ? "keins" : "-");
}

/* "Primaer 1", "Logisch 5", "Frei" */
static void add_kind(char *d, struct row *r)
{
    if (ds[r->d].gpt && is_part(r)) {
        add(d, "Partition ");
        addn(d, part_no(r));
    } else if (r->kind == R_PRI) {
        add(d, "Prim\xE4r \0");
        addn(d, r->idx + 1);
    } else if (r->kind == R_LOG) {
        add(d, "Logisch ");
        addn(d, r->idx + 5);
    } else if (r->kind == R_EXT) {
        add(d, "Erweitert ");
        addn(d, r->idx + 1);
    } else
        add(d, r->kind == R_LFREE ? "Frei (log.)" : "Freier Platz");
}

static void add_disk(char *d, unsigned n)
{
    add(d, "Festplatte ");
    addn(d, n + 1);
}

/* ---- Schritte ------------------------------------------------------------ */
static void show_steps(void)
{
    unsigned i, k;
    GuiSendMessage(hsteps, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < nstep; i++) {
        for (k = 0; k < 99 && (tx[k] = STEP(i)->text[k]) != 0; k++)
            ;
        tx[k] = 0;
        GuiSendMessageStr(hsteps, LB_ADDSTRING, 0, tx);
    }
    if (nstep)
        GuiSendMessage(hsteps, LB_SETCURSEL, nstep - 1, 0);
    GuiInvalidateRect(hmain, &rlab, 1);
}

/* vor der Aenderung: Stand der Platte d merken; 0 = zu viele */
static int step_open(unsigned d)
{
    struct step __far *s;
    unsigned i;
    char *a = (char *)&ds[d];
    if (nstep == NSTEP) {
        warn(hmain, "Es sind schon 40 Schritte vorgemerkt. Bitte erst anwenden.");
        return 0;
    }
    s = STEP(nstep);
    s->d = (unsigned char)d;
    s->npath = (unsigned char)npath;
    s->cur = cur;
    for (i = 0; i < sizeof(struct dsk); i++)
        ((char __far *)&s->was)[i] = a[i];
    return 1;
}
static void step_done(const char *t)    /* Text (ANSI) zum letzten step_open */
{
    unsigned i;
    for (i = 0; i < 99 && t[i]; i++)
        STEP(nstep)->text[i] = t[i];
    STEP(nstep)->text[i] = 0;
    nstep++;
}
static void undo(void)
{
    struct step __far *s;
    char *a;
    unsigned i;
    if (!nstep)
        return;
    s = STEP(--nstep);
    a = (char *)&ds[s->d];
    for (i = 0; i < sizeof(struct dsk); i++)
        a[i] = ((char __far *)&s->was)[i];
    npath = s->npath;
    cd = -1;
    build();
    cur = s->cur < nrow ? s->cur : 0;
}

/* ---- Auswahl ------------------------------------------------------------- */
static void fix_cur(void)               /* nie auf der Zeile der Platte   */
{
    if (cur < nrow && rw_[cur].kind == R_DISK && cur + 1 < nrow &&
        rw_[cur + 1].kind != R_DISK)
        cur++;
}
static struct row *cr(void) { return nrow ? &rw_[cur] : 0; }
static unsigned first_row(unsigned d)
{
    unsigned i;
    for (i = 0; i < nrow && rw_[i].d != d; i++)
        ;
    return i;
}
static void enable(void);
static void refresh(void);

static void select_row(unsigned i)
{
    unsigned od = nrow ? rw_[cur].d : 0;
    if (i >= nrow)
        return;
    cur = i;
    fix_cur();
    if (rw_[cur].d != od)
        tabpos = 0;
    refresh();
}
static void select_disk(unsigned d)
{
    if (d < nd)
        select_row(first_row(d));
}

/* ---- Einlesen ------------------------------------------------------------ */
static void reload(void)
{
    unsigned i, d = nrow ? rw_[cur].d : 0;
    ul st = nrow ? rw_[cur].start : 0;
    GuiSetCursor(hwait);
    nstep = npath = 0;
    load_all();
    build();
    for (i = 0; i < nrow; i++) {        /* im Cache oder Journal steht oft */
        struct mnt *m = row_mnt(&rw_[i]);       /* schon eine neuere      */
        static struct fapi_label lb;
        if (m && m->drive < 26 && !m->joined && DosLabel(m->drive, &lb, 0) == 0) {
            cpy(row_info(&rw_[i])->label, lb.label, 12);
            if (lb.serial)
                row_info(&rw_[i])->serial = lb.serial;
        }
        if (m) {
            cpy(mid[m - mt].label, row_info(&rw_[i])->label, 12);
            mid[m - mt].serial = row_info(&rw_[i])->serial;
        }
    }
    if (d < nd && nrow) {
        cur = first_row(d);
        find_row(d, st);
    } else
        cur = 0;
    fix_cur();
    for (i = 0; i < 32; i++)
        fr_kb[i] = FR_ASK;
    fr_next = 0;
    GuiSetCursor(harrow);
    show_steps();
    refresh();
}

/* je Takt ein Laufwerk nach dem freien Platz fragen */
static void free_tick(void)
{
    ul v[2];
    if (fr_next >= (short)nmnt)
        return;
    fr_kb[fr_next] = FR_NONE;
    if (mt[fr_next].drive < 26 && !mt[fr_next].joined && mt[fr_next].fs[0] != 'U') {
        v[1] = 0;
        if (!FAPI_FAILED(DosFreeSpaceKB(mt[fr_next].drive, v)))
            fr_kb[fr_next] = v[1];
    }
    fr_next++;
    GuiInvalidateRect(htab, 0, 0);
    GuiInvalidateRect(hbars, 0, 0);
}
static ul free_of(struct row *r)        /* KB oder FR_*                   */
{
    struct mnt *m = row_mnt(r);
    if (!m || row_info(r)->fmt)
        return FR_NONE;
    /* vorgemerktes Verlaengern: der neue Platz ist frei                  */
    return fr_kb[m - mt] < FR_NONE ? fr_kb[m - mt] + ((r->size - m->size) >> 1) : fr_kb[m - mt];
}

/* ---- Zeichnen ------------------------------------------------------------ */
static void fill(HDC dc, short l, short t, short r, short b, DWORD c)
{
    RECT q;
    HBRUSH br = GuiCreateSolidBrush(c);
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    GuiFillRect(dc, &q, br);
    GuiDeleteObject(br);
}
static void text(HDC dc, short l, short t, short r, short b, const char *s, WORD fl)
{
    RECT q;
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    if (r > l)
        GuiDrawTextB(dc, s, slen(s), &q, fl | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
}
static void frame(HDC dc, short l, short t, short r, short b)
{
    RECT q;
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    GuiFrameRect(dc, &q, GuiGetStockObject(BLACK_BRUSH));
}

/* Farbe je Dateisystem, alle in der 16er-Palette */
static DWORD fs_color(struct row *r)
{
    const char *s;
    if (!is_part(r))
        return r->kind == R_EXT ? RGB(0, 255, 255) : RGB(192, 192, 192);
    s = fs_name(r);
    if (s[0] == 'F' && s[3] == '3')
        return RGB(0, 128, 0);
    if (s[0] == 'F')
        return RGB(0, 0, 255);
    if (same(s, "HPFS"))
        return RGB(128, 0, 128);
    if (s[0] == 'e' && s[1] == 'x')
        return RGB(128, 128, 0);
    if (s[0] == 'L' || s[0] == 'l')
        return RGB(128, 128, 128);
    return RGB(0, 128, 128);
}

/* a * b / c mit b als Bildpunkte */
static short scale(ul a, unsigned w, ul c)
{
    while (c > 0xFFFFUL) {
        c >>= 1;
        a >>= 1;
    }
    return c ? (short)div32(mul32(a, w), (unsigned)c, 0) : 0;
}

#define BARH  52                        /* Hoehe je Platte, mindestens    */
#define BARHX 120                       /* ... und hoechstens             */
#define BARX  104                       /* Balken beginnt hier            */
#define NSEG  40
static struct { unsigned row; short x, w; } sg[NSEG];
static unsigned nsg;

/* Aufteilung des Balkens der Platte d auf w Bildpunkte -> sg[] */
static void segs(unsigned d, unsigned w)
{
    unsigned i, mn, left;
    ul total = 0;
    short x = 0;
    nsg = 0;
    for (i = first_row(d); i < nrow && rw_[i].d == d; i++)
        if (rw_[i].kind != R_DISK && rw_[i].kind != R_EXT && nsg < NSEG) {
            sg[nsg++].row = i;
            total += rw_[i].size;
        }
    if (!nsg)
        return;
    mn = 56;
    if (mn * nsg > w)
        mn = w / nsg;
    left = w - mn * nsg;
    for (i = 0; i < nsg; i++) {
        sg[i].x = x;
        sg[i].w = mn + scale(rw_[sg[i].row].size, left, total);
        if (i == nsg - 1)
            sg[i].w = (short)w - x;
        x += sg[i].w;
    }
}

static void draw_seg(HDC dc, struct row *r, short l, short t, short rr, short b, int on)
{
    ul fk;
    short u;
    DWORD c = fs_color(r);
    if (is_part(r)) {
        fill(dc, l, t, rr, t + 6, c);
        fill(dc, l, t + 6, rr, b, RGB(255, 255, 255));
        fk = free_of(r);
        if (fk < FR_NONE && (fk << 1) < r->size) {      /* belegt: grau   */
            u = scale(r->size - (fk << 1), rr - l - 2, r->size);
            fill(dc, l + 1, t + 6, l + 1 + u, b - 1, RGB(192, 192, 192));
        }
    } else
        fill(dc, l, t, rr, b, c);
    frame(dc, l, t, rr, b);
    if (on) {
        frame(dc, l + 1, t + 1, rr - 1, b - 1);
        frame(dc, l + 2, t + 2, rr - 2, b - 2);
    }
    tx[0] = 0;
    if (is_part(r)) {
        struct pinfo *f = row_info(r);
        add_mount(tx, r);
        if (tx[0] && tx[1] != ':')      /* "keins", "autom.": hier nichts */
            tx[0] = 0;
        if (f->label[0]) {
            if (tx[0])
                add(tx, " ");
            add_oem(tx, f->label);
        }
        if (!tx[0])
            add_kind(tx, r);
    } else
        add(tx, "Frei");
    t += is_part(r) ? 6 : 3;
    text(dc, l + 5, t, rr - 3, t + 16, tx, DT_LEFT);
    scopy(tx, size_str(r->size), sizeof(tx));
    if (is_part(r)) {
        add(tx, " ");
        add(tx, fs_name(r));
    }
    text(dc, l + 5, t + 15, rr - 3, t + 31, tx, DT_LEFT);
}

static const char *disk_size(unsigned d)        /* "2048 MB, GPT"          */
{
    static char s[20];
    scopy(s, size_str(ds[d].sectors), sizeof(s));
    if (ds[d].gpt)
        scat(s, ", GPT", sizeof(s));
    return s;
}

static DWORD c_face = RGB(192, 192, 192);        /* COLOR_BTNFACE        */
static short barh = BARH;                /* ... zurzeit (Teiler)           */
static void draw_bar(HDC dc, unsigned d, short y, short w)
{
    unsigned i, a, b;
    unsigned cu = nrow ? cur : 0;
    short x0 = BARX, bw = w - BARX - 6;
    int here = nrow && rw_[cu].d == d;
    fill(dc, 0, y, w, y + barh, c_face);
    fill(dc, 4, y + 3, BARX - 4, y + barh - 3, here ? RGB(0, 0, 128) : RGB(255, 255, 255));
    frame(dc, 4, y + 3, BARX - 4, y + barh - 3);
    GuiSetTextColor(dc, here ? RGB(255, 255, 255) : RGB(0, 0, 0));
    tx[0] = 0;
    add_disk(tx, d);
    text(dc, 9, y + 4, BARX - 6, y + 19, tx, DT_LEFT);
    text(dc, 9, y + 18, BARX - 6, y + 33, disk_size(d), DT_LEFT);
    text(dc, 9, y + 32, BARX - 6, y + 47, ds[d].dirty ? "ge\xE4ndert" :
         ds[d].state == DS_BAD ? "GPT defekt" : ds[d].driver, DT_LEFT);
    GuiSetTextColor(dc, RGB(0, 0, 0));
    if (bw < 40)
        return;
    segs(d, bw);
    if (!nsg) {
        fill(dc, x0, y + 3, x0 + bw, y + barh - 3, RGB(255, 255, 255));
        frame(dc, x0, y + 3, x0 + bw, y + barh - 3);
        text(dc, x0 + 6, y + 3, x0 + bw, y + barh - 3,
             ds[d].state == DS_READ ? "nicht lesbar" :
             ds[d].state == DS_FS ? "ohne Partitionen, ein Dateisystem belegt alles" : "voll belegt", DT_LEFT);
        return;
    }
    for (a = 0; a < nsg && !ds[d].gpt; a++)     /* erweiterte: Rahmen darum */
        if (rw_[sg[a].row].kind == R_LOG || rw_[sg[a].row].kind == R_LFREE) {
            for (b = a; b + 1 < nsg && (rw_[sg[b + 1].row].kind == R_LOG ||
                                        rw_[sg[b + 1].row].kind == R_LFREE); b++)
                ;
            fill(dc, x0 + sg[a].x, y + 1, x0 + sg[b].x + sg[b].w, y + barh - 1,
                 RGB(0, 255, 255));
            if (rw_[cu].kind == R_EXT && here)
                frame(dc, x0 + sg[a].x, y + 1, x0 + sg[b].x + sg[b].w, y + barh - 1);
            break;
        }
    for (i = 0; i < nsg; i++) {
        short in = ds[d].gpt ? 0 : rw_[sg[i].row].kind == R_LOG || rw_[sg[i].row].kind == R_LFREE ? 2 : 0;
        draw_seg(dc, &rw_[sg[i].row], x0 + sg[i].x + in, y + 3 + in,
                 x0 + sg[i].x + sg[i].w - (in ? 2 : 0), y + barh - 3 - in, sg[i].row == cu);
    }
}

static short vis(HWND h, short rowh, short head)        /* sichtbare Zeilen */
{
    RECT r;
    GuiGetClientRect(h, &r);
    return r.bottom > head + rowh ? (r.bottom - head) / rowh : 1;
}
static short scroll(HWND h, short *pos, short n, short v, WORD wp, DWORD lp)
{
    short p = *pos, mx = n > v ? n - v : 0;
    switch (wp) {
    case SB_LINEUP: p--; break;
    case SB_LINEDOWN: p++; break;
    case SB_PAGEUP: p -= v; break;
    case SB_PAGEDOWN: p += v; break;
    case SB_THUMBPOSITION:
    case SB_THUMBTRACK: p = (short)LOWORD(lp); break;
    case SB_TOP: p = 0; break;
    case SB_BOTTOM: p = mx; break;
    }
    if (p > mx) p = mx;
    if (p < 0) p = 0;
    if (p == *pos)
        return 0;
    *pos = p;
    GuiSetScrollPos(h, SB_VERT, p, 1);
    GuiInvalidateRect(h, 0, 0);
    return 1;
}

static long barsproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT r;
    HDC dc;
    short i, y, x;
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiGetClientRect(h, &r);
        GuiSelectObject(dc, hf);
        GuiSetBkMode(dc, TRANSPARENT);
        for (i = barpos, y = 0; y < r.bottom && i < (short)nd; i++, y += barh)
            draw_bar(dc, i, y, r.right);
        if (y < r.bottom)
            fill(dc, 0, y, r.right, r.bottom, c_face);
        if (!nd)
            text(dc, 8, 4, r.right, 24, "Keine Festplatte gefunden.", DT_LEFT);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_VSCROLL:
        scroll(h, &barpos, nd, vis(h, barh, 0), wp, lp);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        GuiSetFocus(htab);
        GuiGetClientRect(h, &r);
        i = barpos + (short)HIWORD(lp) / barh;
        if (i >= (short)nd)
            return 0;
        x = (short)LOWORD(lp) - BARX;
        if (x < 0)
            select_disk(i);
        else {
            segs(i, r.right - BARX - 6);
            for (y = nsg - 1; y > 0 && x < sg[y].x; y--)
                ;
            select_row(nsg ? sg[y].row : first_row(i));
        }
        if (m != WM_LBUTTONDOWN)
            GuiPostMessage(hmain, WM_USER + (m == WM_RBUTTONDOWN ? 1 : 2), h, lp);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

/* ---- Liste der Partitionen ------------------------------------------------ */
#define ROWH 17
#define HEADH 18
static const char *const colh[] = { "Partition", "Dateisystem", "Bezeichnung", "Laufwerk",
                                    "Gr\xF6\xDF" "e", "Frei", "Zustand" };
static const unsigned char colw[] = { 15, 15, 16, 14, 11, 11, 18 };     /* Prozent */

static void cell(short c, struct row *r)        /* -> tx                  */
{
    struct pinfo *f = is_part(r) ? row_info(r) : 0;
    ul k;
    tx[0] = 0;
    switch (c) {
    case 0:
        add_kind(tx, r);
        return;
    case 4:
        add(tx, size_str(r->size));
        return;
    }
    if (!f)
        return;
    switch (c) {
    case 1:
        add(tx, fs_name(r));
        return;
    case 2:
        add_oem(tx, f->label);
        return;
    case 3:
        add_mount(tx, r);
        return;
    case 5:
        k = free_of(r);
        if (k == FR_ASK)
            add(tx, "...");
        else if (k != FR_NONE)
            add(tx, size_str(k << 1));
        return;
    case 6:
        if (f->isnew)
            add(tx, f->fmt ? "neu, formatieren" : "neu");
        else if (f->fmt)
            add(tx, "formatieren");
        else if (f->mk)
            add(tx, "umh\xE4ngen");
        else if (is_sys(r))
            add(tx, "System");
        if (is_active(r))
            add(tx, tx[0] ? ", aktiv" : "aktiv");
    }
}

static long tabproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT r;
    HDC dc;
    short i, y, x, c, w;
    unsigned a = nrow ? first_row(rw_[cur].d) + 1 : 0, n = 0;
    while (nrow && a + n < nrow && rw_[a + n].d == rw_[cur].d)
        n++;
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiGetClientRect(h, &r);
        GuiSelectObject(dc, hf);
        GuiSetBkMode(dc, TRANSPARENT);
        fill(dc, 0, 0, r.right, HEADH, c_face);
        for (i = -1, y = 0; y < r.bottom; i++, y += i ? ROWH : HEADH) {
            unsigned k = a + tabpos + i;
            int on = i >= 0 && k < a + n && k == cur;
            if (i >= 0)
                fill(dc, 0, y, r.right, y + ROWH, on ? RGB(0, 0, 128) : RGB(255, 255, 255));
            GuiSetTextColor(dc, on ? RGB(255, 255, 255) : RGB(0, 0, 0));
            for (c = 0, x = 0; c < 7; c++, x += w) {
                w = (short)((unsigned)r.right * colw[c] / 100);
                if (i < 0) {
                    text(dc, x + 6, y, x + w - 2, y + HEADH, colh[c], DT_LEFT);
                    if (c)
                        fill(dc, x, 2, x + 1, HEADH - 2, RGB(128, 128, 128));
                } else if (k < a + n) {
                    short in = !c && !ds[rw_[k].d].gpt && (rw_[k].kind == R_LOG || rw_[k].kind == R_LFREE) ? 10 : 0;
                    cell(c, &rw_[k]);
                    if (!c)
                        fill(dc, 4 + in, y + 4, 12 + in, y + ROWH - 4, fs_color(&rw_[k]));
                    text(dc, x + 6 + (c ? 0 : 10 + in), y, x + w - 2, y + ROWH, tx, DT_LEFT);
                }
            }
            if (i < 0)
                fill(dc, 0, HEADH - 1, r.right, HEADH, RGB(0, 0, 0));
        }
        GuiEndPaint(h, &ps);
        return 0;
    case WM_VSCROLL:
        scroll(h, &tabpos, n, vis(h, ROWH, HEADH), wp, lp);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        GuiSetFocus(h);
        y = (short)HIWORD(lp);
        if (y >= HEADH) {
            i = tabpos + (y - HEADH) / ROWH;
            if (i < (short)n) {
                select_row(a + i);
                if (m != WM_LBUTTONDOWN)
                    GuiPostMessage(hmain, WM_USER + (m == WM_RBUTTONDOWN ? 1 : 2), h, lp);
            }
        }
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static void ranges(void)
{
    short v;
    unsigned a, n = 0, d;
    v = vis(hbars, barh, 0);
    if (nrow) {
        d = rw_[cur].d;
        if ((short)d < barpos) barpos = d;
        if ((short)d >= barpos + v) barpos = d - v + 1;
        if (barpos && barpos > (short)nd - v)   /* Bereich ist gewachsen  */
            barpos = (short)nd > v ? nd - v : 0;
        a = first_row(d) + 1;
        while (a + n < nrow && rw_[a + n].d == d)
            n++;
    }
    GuiSetScrollRange(hbars, SB_VERT, 0, (short)nd > v ? nd - v : 0, 0);
    GuiSetScrollPos(hbars, SB_VERT, barpos, 1);
    v = vis(htab, ROWH, HEADH);
    if (n && cur >= a) {
        if ((short)(cur - a) < tabpos) tabpos = cur - a;
        if ((short)(cur - a) >= tabpos + v) tabpos = cur - a - v + 1;
    }
    GuiSetScrollRange(htab, SB_VERT, 0, (short)n > v ? n - v : 0, 0);
    GuiSetScrollPos(htab, SB_VERT, tabpos, 1);
}
static void refresh(void)
{
    ranges();
    GuiInvalidateRect(hbars, 0, 0);
    GuiInvalidateRect(htab, 0, 0);
    enable();
}

/* ---- Was geht mit der Zeile? ---------------------------------------------- */
static int can(WORD id)
{
    struct row *r = cr();
    int ok;
    if (id == ID_UNDO || id == ID_CLEAR || id == ID_APPLY)
        return nstep != 0;
    if (!r)
        return 0;
    ok = ds[r->d].state == DS_OK;
    if (id == ID_TABLE)
        return plan_can_table(r->d);
    switch (id) {
    case ID_NEW: return ok && (r->kind == R_FREE || r->kind == R_LFREE);
    case ID_DEL: return ok && (is_part(r) || r->kind == R_EXT) && !is_sys(r);
    case ID_ACT: return ok && is_part(r);
#ifndef FAPI32
    case ID_GROW: return ok && is_part(r) && !row_info(r)->isnew && !row_info(r)->fmt &&
                         !row_info(r)->grow;
#endif
    case ID_TYPE: return ok && is_part(r) && !is_sys(r);
    case ID_FMT: return is_part(r) && !is_sys(r) && (row_info(r)->isnew || row_mnt(r) || ok);
#ifndef FAPI32
    case ID_MNT: return is_part(r) && !is_sys(r) &&
                        (row_info(r)->isnew ? row_info(r)->fmt : row_mnt(r) != 0);
#endif
#ifdef FAPI32
    case ID_GROW: case ID_MNT: return 0;
#endif
    }
    return 1;
}
static void enable(void)
{
#ifdef FAPI32
    static const WORD pm[] = { ID_NEW, ID_DEL, ID_ACT, ID_TYPE, ID_FMT, ID_TABLE };
#else
    static const WORD pm[] = { ID_NEW, ID_DEL, ID_GROW, ID_ACT, ID_TYPE, ID_FMT, ID_MNT, ID_TABLE };
#endif
    static const WORD em[] = { ID_UNDO, ID_CLEAR, ID_APPLY };
    short i;
    struct row *r = cr();
    for (i = 0; i < NBTN; i++)
        GuiEnableWindow(hbtn[i], can(btnid[i]));
    for (i = 0; i < (short)(sizeof(pm) / sizeof(pm[0])); i++)
        GuiEnableMenuItem(mpart, pm[i], can(pm[i]) ? MF_ENABLED : MF_GRAYED);
    for (i = 0; i < 3; i++)
        GuiEnableMenuItem(medit, em[i], can(em[i]) ? MF_ENABLED : MF_GRAYED);
    GuiCheckMenuItem(mpart, ID_ACT, r && is_active(r) ? MF_CHECKED : MF_UNCHECKED);
}

/* ---- Dialoge -------------------------------------------------------------- */
static BYTE tpl[1600];
#define DS_STYLE (WS_POPUP | WS_CAPTION | WS_SYSMENU)
#define LBL(x, y, w, t) DlgItem(&d, x, y, w, 10, 0xFFFF, SS_LEFT, "STATIC", t)

static void center(HWND h)
{
    RECT r, o;
    GuiGetWindowRect(h, &r);
    GuiGetWindowRect(hmain, &o);
    GuiSetWindowPos(h, 0, o.left + ((o.right - o.left - (r.right - r.left)) >> 1),
                    o.top + 60, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}
static void okcancel(struct dlgb *d, short y, short w)
{
    DlgItem(d, w / 2 - 54, y, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(d, w / 2 + 4, y, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON",
            "Abbrechen");
}

/* gemeinsamer Dialog fuer Neu (alles), Formatieren und Einhaengen */
#define P_NEW 1
#define P_FMT 2
#ifdef FAPI32
#define P_MNT 0                         /* den Buchstaben vergibt der Kernel */
#else
#define P_MNT 4
#endif
static BYTE parts;
static struct row dr;                   /* Zeile, um die es geht          */
static BYTE dv_log, dv_fm, dv_quick, dv_mk, dv_ml;
static ul dv_size;
static char dv_lbl[12], dv_path[PATHN];
#define CV_AUTO 0xF0
#define CV_NONE 0xF1
#define CV_PATH 0xF2
static BYTE cv[28];                     /* Werte der Laufwerksliste       */
static short ncv;

#define I_PRI 20
#define I_LOG 21
#define I_SIZE 22
#define I_MAX 23
#define I_FS 24
#define I_DOFMT 25
#define I_QUICK 26
#define I_LBL 27
#define I_MNT 28
#define I_PATH 29

static short sel_of(HWND h, short id) { return (short)GuiSendDlgItemMessage(h, id, CB_GETCURSEL, 0, 0); }

/* Hat eine andere Partition den Buchstaben im Plan? */
static int letter_planned(int l)
{
    unsigned i;
    for (i = 0; i < nrow; i++)
        if (is_part(&rw_[i]) && !(rw_[i].d == dr.d && rw_[i].start == dr.start) &&
            row_info(&rw_[i])->mk == MK_DRIVE && row_info(&rw_[i])->ml == l)
            return 1;
    return 0;
}
/* ... und wird der jetzige Besitzer ihn los? */
static int letter_leaves(int l)
{
    unsigned i;
    struct mnt *m;
    for (i = 0; i < nrow; i++)
        if (is_part(&rw_[i]) && (m = row_mnt(&rw_[i])) != 0 && m->drive == l)
            return row_info(&rw_[i])->mk > MK_SAME && l != sysdrv;
    return 0;
}

static void add_cv(HWND c, BYTE v, const char *t)
{
    cv[ncv++] = v;
    GuiSendMessageStr(c, CB_ADDSTRING, 0, t);
}
static void fill_mnt(HWND h)
{
    HWND c = GuiGetDlgItem(h, I_MNT);
    struct mnt *m = row_mnt(&dr);
    short i, s = 0;
    char b[4];
    ncv = 0;
    add_cv(c, CV_AUTO, "Automatisch");
    add_cv(c, CV_NONE, "Kein Laufwerk");
    add_cv(c, CV_PATH, "Als Ordner:");
    for (i = 2; i < 25; i++)
        if ((letter_free(i) || (m && m->drive == i) || letter_leaves(i)) && !letter_planned(i)) {
            b[0] = (char)('A' + i); b[1] = ':'; b[2] = 0;
            add_cv(c, (BYTE)i, b);
        }
    if (dv_mk == MK_SAME && !(parts & P_NEW) && m) {    /* wie es jetzt ist */
        if (m->joined || m->drive >= 26) {
            dv_mk = mount_str(&dr, dv_path) ? MK_PATH : MK_NONE;
        } else {
            dv_mk = MK_DRIVE;
            dv_ml = m->drive;
        }
    }
    for (i = 0; i < ncv; i++)
        if ((dv_mk == MK_DRIVE && cv[i] == dv_ml) || (dv_mk == MK_NONE && cv[i] == CV_NONE) ||
            (dv_mk == MK_PATH && cv[i] == CV_PATH))
            s = i;
    GuiSendMessage(c, CB_SETCURSEL, s, 0);
    GuiOemToAnsi(dv_path, line);
    GuiSetDlgItemText(h, I_PATH, line);
}
static void dlg_state(HWND h)           /* was ist bedienbar?             */
{
    int f = parts & P_NEW ? GuiIsDlgButtonChecked(h, I_DOFMT) == 1 : 1;
    if (parts & P_FMT) {
        GuiEnableWindow(GuiGetDlgItem(h, I_QUICK), f);
        GuiEnableWindow(GuiGetDlgItem(h, I_LBL), f);
    }
    if (parts & P_MNT) {
        GuiEnableWindow(GuiGetDlgItem(h, I_MNT), f);
        GuiEnableWindow(GuiGetDlgItem(h, I_PATH), f && cv[sel_of(h, I_MNT)] == CV_PATH);
    }
}
static void show_max(HWND h)            /* Groesse zur Wahl passend         */
{
    ul mx = plan_room(&dr, dv_log, fs_of(sel_of(h, I_FS) + 1));
    scopy(line, "MB, h\xF6" "chstens ", sizeof(line));
    addn(line, mx >> 11);
    GuiSetDlgItemText(h, I_MAX, line);
    GuiGetDlgItemText(h, I_SIZE, tmp, 12);
    if (!tmp[0] || size_val(tmp, 0xFFFFFFFFUL) > mx || size_val(tmp, 0xFFFFFFFFUL) == dv_size)
        GuiSetDlgItemText(h, I_SIZE, ns(mx >> 11, 0));
    dv_size = (mx >> 11) << 11;         /* der eigene Vorschlag           */
}
static int bad_field(HWND h, short id, const char *t)
{
    warn(h, t);
    GuiSetFocus(GuiGetDlgItem(h, id));
    return 0;
}

/* Felder -> dv_*; 0 = etwas stimmt nicht (gemeldet) */
static int take(HWND h)
{
    unsigned i, n;
    ul mx;
    if (parts & P_FMT) {
        dv_fm = (BYTE)(sel_of(h, I_FS) + 1);
        dv_quick = GuiIsDlgButtonChecked(h, I_QUICK) == 1;
        GuiGetDlgItemText(h, I_LBL, tmp, 12);
        GuiAnsiToOem(tmp, dv_lbl);
        for (n = slen(dv_lbl); n && dv_lbl[n - 1] == ' '; )
            dv_lbl[--n] = 0;
        for (i = 0; dv_lbl[i]; i++) {
            const char *q = "*?/\\|.,;:+=<>[]()&^\"";
            if (dv_fm <= FM_HPFS)
                dv_lbl[i] = up(dv_lbl[i]);
            for (; *q; q++)
                if (dv_lbl[i] == *q || (unsigned char)dv_lbl[i] < ' ')
                    return bad_field(h, I_LBL, "Die Bezeichnung enth\xE4lt ein ung\xFCltiges Zeichen.");
        }
    }
    if (parts & P_NEW) {
        int fs = fs_of(dv_fm);
        GuiGetDlgItemText(h, I_SIZE, tmp, 12);
        for (i = 0; tmp[i]; i++)
            tmp[i] = up(tmp[i]);
        mx = plan_room(&dr, dv_log, fs);
        dv_size = size_val(tmp, mx);
        if (dv_size > mx && dv_size - mx < MB)
            dv_size = mx;               /* "2G" bei FAT                   */
        if (!dv_size || dv_size > mx)
            return bad_field(h, I_SIZE, "Die Gr\xF6\xDF" "e passt nicht. Erlaubt sind MB (500), GB (2G) oder ein Anteil (50%).");
        if (dv_fm == FM_FAT32 && dv_size < 33UL * MB)
            return bad_field(h, I_SIZE, "FAT32 braucht mindestens 33 MB. F\xFCr kleinere Partitionen bitte FAT nehmen.");
        if (GuiIsDlgButtonChecked(h, I_DOFMT) != 1) {
            dv_quick = 2;               /* nur anlegen                    */
            dv_mk = MK_SAME;
            return 1;
        }
    }
    if (parts & P_MNT) {
        BYTE v = cv[sel_of(h, I_MNT)];
        dv_mk = v == CV_AUTO ? MK_AUTO : v == CV_NONE ? MK_NONE : v == CV_PATH ? MK_PATH : MK_DRIVE;
        dv_ml = v;
        if (dv_mk == MK_PATH) {
            GuiGetDlgItemText(h, I_PATH, tmp, PATHN);
            GuiAnsiToOem(tmp, dv_path);
            for (i = 0; dv_path[i]; i++) {
                dv_path[i] = up(dv_path[i] == '/' ? '\\' : dv_path[i]);
                if (dv_path[i] == ' ' || dv_path[i] == ',')
                    i = 0x7FFF - 1;
                if (i > PATHN)
                    break;
            }
            if (i > PATHN || i < 4 || dv_path[1] != ':' || dv_path[2] != '\\' ||
                dv_path[i - 1] == '\\')
                return bad_field(h, I_PATH, "Bitte einen Ordner mit Laufwerk angeben, zum Beispiel C:\\DATEN. Leerzeichen und Kommas gehen nicht.");
            i = (unsigned)(dv_path[0] - 'A');
            if (i > 24 || DosQFSInfo(i, &fsi) != 0 || (row_mnt(&dr) && row_mnt(&dr)->drive == i))
                return bad_field(h, I_PATH, "Das Laufwerk f\xFCr den Ordner gibt es nicht.");
        }
    }
    return 1;
}

static long partproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    switch (m) {
    case WM_INITDIALOG:
        center(h);
        if (parts & P_FMT) {
            for (i = 0; i < NFS; i++)
                GuiSendMessageStr(GuiGetDlgItem(h, I_FS), CB_ADDSTRING, 0, fsn[i]);
            GuiSendDlgItemMessage(h, I_FS, CB_SETCURSEL, dv_fm - 1, 0);
            GuiCheckDlgButton(h, I_QUICK, dv_quick);
            GuiSendDlgItemMessage(h, I_LBL, EM_LIMITTEXT, 11, 0);
            GuiOemToAnsi(dv_lbl, line);
            GuiSetDlgItemText(h, I_LBL, line);
        }
        if (parts & P_MNT) {
            GuiSendDlgItemMessage(h, I_PATH, EM_LIMITTEXT, PATHN - 1, 0);
            fill_mnt(h);
        }
        if (parts & P_NEW) {
            GuiSendDlgItemMessage(h, I_SIZE, EM_LIMITTEXT, 9, 0);
            GuiCheckDlgButton(h, I_DOFMT, 1);
            if (!ds[dr.d].gpt) {
                GuiCheckDlgButton(h, dv_log ? I_LOG : I_PRI, 1);
                GuiEnableWindow(GuiGetDlgItem(h, I_LOG), dr.kind == R_LFREE || plan_can_log(&dr));
                GuiEnableWindow(GuiGetDlgItem(h, I_PRI), dr.kind != R_LFREE);
            }
            dv_size = 0;
            show_max(h);
        }
        dlg_state(h);
        if (parts & P_NEW) {
            GuiSetFocus(GuiGetDlgItem(h, I_SIZE));
            GuiSendDlgItemMessage(h, I_SIZE, EM_SETSEL, 0, 0x7FFF0000UL);
            return 0;
        }
        return 1;
    case WM_COMMAND:
        switch (wp) {
        case I_PRI:
        case I_LOG:
            dv_log = GuiIsDlgButtonChecked(h, I_LOG) == 1;
            show_max(h);
            break;
        case I_FS:
            if (HIWORD(lp) == CBN_SELCHANGE && (parts & P_NEW))
                show_max(h);
            break;
        case I_DOFMT:
            dlg_state(h);
            break;
        case I_MNT:
            if (HIWORD(lp) == CBN_SELCHANGE)
                dlg_state(h);
            break;
        case IDOK:
            if (take(h))
                GuiEndDialog(h, 1);
            break;
        case IDCANCEL:
            GuiEndDialog(h, 0);
            break;
        }
        return 1;
    }
    return 0;
}

static short part_dialog(const char *title, BYTE what)
{
    struct dlgb d;
    short y = 24, gpt = what & P_NEW && ds[dr.d].gpt ? 15 : 0;  /* GPT: Zeile "Art" entfaellt */
    parts = what;
    DlgBegin(&d, tpl, sizeof(tpl), DS_STYLE, -1, -1, 220,
             28 + (what & P_NEW ? 46 - gpt : 0) + (what & P_FMT ? 48 : 0) + (what & P_MNT ? 38 : 0) + 18,
             title);
    tx[0] = 0;
    add_disk(tx, dr.d);
    add(tx, ", ");
    add_kind(tx, &dr);
    add(tx, ", ");
    add(tx, size_str(dr.size));
    LBL(8, 8, 204, tx);
    if (what & P_NEW) {
        if (!gpt) {
            LBL(8, y, 50, "Art:");
            DlgItem(&d, 62, y, 50, 10, I_PRI, BS_AUTORADIOBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON",
                    "&Prim\xE4r\0");
            DlgItem(&d, 116, y, 50, 10, I_LOG, BS_AUTORADIOBUTTON, "BUTTON", "&Logisch");
        }
        y -= gpt;
        DlgItem(&d, 8, y + 17, 52, 10, 0xFFFF, SS_LEFT | WS_GROUP, "STATIC", "&Gr\xF6\xDF" "e:");
        DlgItem(&d, 62, y + 15, 46, 12, I_SIZE, ES_LEFT | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP,
                "EDIT", "");
        DlgItem(&d, 112, y + 17, 100, 10, I_MAX, SS_LEFT, "STATIC", "");
        DlgItem(&d, 62, y + 31, 100, 10, I_DOFMT, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
                "&Formatieren");
        y += 46;
    }
    if (what & P_FMT) {
        LBL(8, y + 2, 52, "&Dateisystem:");
        DlgItem(&d, 62, y, 60, 74, I_FS, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
        LBL(8, y + 19, 52, "&Bezeichnung:");
        DlgItem(&d, 62, y + 17, 80, 12, I_LBL, ES_LEFT | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP,
                "EDIT", "");
        DlgItem(&d, 62, y + 33, 150, 10, I_QUICK, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
                "&Schnellformatierung");
        y += 48;
    }
    if (what & P_MNT) {
        LBL(8, y + 2, 52, "Lauf&werk:");
        DlgItem(&d, 62, y, 80, 90, I_MNT, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
        LBL(8, y + 19, 52, "&Ordner:");
        DlgItem(&d, 62, y + 17, 150, 12, I_PATH, ES_LEFT | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP,
                "EDIT", "");
        y += 38;
    }
    okcancel(&d, y + 4, 220);
    return GuiDialogBox(tpl, d.n, hmain, partproc, 0);
}

/* Partitionstyp */
static short dv_type;
static const struct ptype *tlist(short *n)      /* Auswahl fuer die Platte */
{
    *n = ds[dr.d].gpt ? NGPICK : NPICK;
    return ds[dr.d].gpt ? gtypes : types;
}
static long typeproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i, n;
    const struct ptype *tl = tlist(&n);
    switch (m) {
    case WM_INITDIALOG:
        center(h);
        for (i = 0; i < n; i++) {
            line[0] = 0;
            if (tl == types) {
                scopy(line, hex2(tl[i].t), sizeof(line));
                add(line, "  ");
            }
            add(line, tl[i].n);
            GuiSendMessageStr(GuiGetDlgItem(h, 20), LB_ADDSTRING, 0, line);
        }
        GuiSendDlgItemMessage(h, 20, LB_SETCURSEL, dv_type < 0 ? 0 : dv_type, 0);
        GuiSetFocus(GuiGetDlgItem(h, 20));
        return 0;
    case WM_COMMAND:
        if (wp == IDCANCEL)
            GuiEndDialog(h, 0);
        else if (wp == IDOK || (wp == 20 && HIWORD(lp) == LBN_DBLCLK)) {
            dv_type = (short)GuiSendDlgItemMessage(h, 20, LB_GETCURSEL, 0, 0);
            GuiEndDialog(h, dv_type >= 0);
        }
        return 1;
    }
    return 0;
}

/* ---- Befehle -------------------------------------------------------------- */
/* Darf die Tabelle der Platte geaendert werden? (meldet) */
static int lock_ok(unsigned d)
{
    int rc = plan_lock(d);
    if (rc == 0)
        return 1;
    warn(hmain, rc == -2 ? "Die Festplatte ist von einem anderen Programm gesperrt."
                         : "Die Festplatte ist nicht lesbar.");
    return 0;
}

static void part_text(const char *a)    /* a + "Logisch 5 auf Festplatte 2" -> line */
{
    scopy(line, a, sizeof(line));
    add_kind(line, &dr);
    add(line, " auf ");
    add_disk(line, dr.d);
}
static void add_fmt(struct pinfo *f)
{
    add(line, fsn[f->fmt - 1]);
    if (f->label[0]) {
        add(line, " \"");
        add_oem(line, f->label);
        add(line, "\"");
    }
}
/* dv_mk/dv_ml/dv_path nach f; 0 = zu viele Ordner */
static int set_mount(struct pinfo *f)
{
    if (dv_mk == MK_PATH) {
        if (npath == NPATH) {
            warn(hmain, "Es sind schon zu viele Ordner vorgemerkt. Bitte erst anwenden.");
            return 0;
        }
        scopy(paths[npath], dv_path, PATHN);
        dv_ml = (BYTE)npath++;
    }
    f->mk = dv_mk;
    f->ml = dv_ml;
    return 1;
}
static void clear_dv(void)
{
    dv_mk = MK_SAME;
    dv_ml = dv_log = 0;
    dv_quick = 1;
    dv_path[0] = dv_lbl[0] = 0;
}

static void do_new(void)
{
    struct row *r = cr();
    struct pinfo *f;
    int e = plan_can_new(r);
    if (e) {
        warn(hmain, e == PN_FULL ? "Die Platte hat schon vier prim\xE4re Partitionen. Eine erweiterte Partition nimmt weitere logische Laufwerke auf."
                                 : "Mehr als 24 logische Laufwerke oder GPT-Partitionen gehen nicht.");
        return;
    }
    if (!lock_ok(r->d))
        return;
    dr = *r;
    clear_dv();
    dv_log = dr.kind == R_LFREE;
    dv_fm = dr.size > FAT_MAX ? FM_FAT32 : FM_FAT;
    if (!part_dialog("Neue Partition", P_NEW | P_FMT | P_MNT) || !step_open(dr.d))
        return;
    f = plan_new(&dr, dv_log, fs_of(dv_fm), dv_size);
    dr = rw_[cur];
    part_text("Anlegen: ");
    add(line, ", ");
    add(line, size_str(dr.size));
    if (dv_quick != 2) {
        f->fmt = dv_fm;
        f->quick = dv_quick;
        scopy(f->label, dv_lbl, sizeof(f->label));
        if (dv_mk == MK_AUTO)
            dv_mk = MK_SAME;
        set_mount(f);
        add(line, ", ");
        add_fmt(f);
        if (f->mk) {
            add(line, f->mk == MK_PATH ? ", als Ordner " : ", Laufwerk ");
            add_mount(line, &dr);
        }
    }
    step_done(line);
}

static void do_del(void)
{
    struct row *r = cr();
    if (!lock_ok(r->d) || !step_open(r->d))
        return;
    dr = *r;
    part_text("L\xF6schen: ");
    if (is_part(&dr)) {
        add(line, " (");
        add(line, fs_name(&dr));
        add(line, ", ");
        add(line, size_str(dr.size));
        add(line, ")");
    } else
        add(line, " mit allen logischen Laufwerken");
    plan_del(&dr);
    step_done(line);
}

#ifndef FAPI32
/* ---- Verlaengern --------------------------------------------------------- */
/* Groesse des Dateisystems (Sektoren, 0 = kennt AT-DOS nicht) und wie weit
   es in seiner jetzigen Art wachsen kann */
static ul g32(unsigned o)
{
    return *(ul *)(sec + o);
}
static BYTE limfix;                     /* bei lim ist Schluss: FAT12, und FAT16 mit
                                           512-Byte-Clustern kann nicht FAT32 werden */
static ul fs_size(struct row *r, ul *lim)
{
    struct pinfo *f = row_info(r);
    ul st = r->start, n = 0, a;
    unsigned rem, k;
    *lim = 0xFFFFFFFFUL;
    limfix = 0;
    if (open_disk(r->d, 0))
        ;
    else if (f->sys[0] == 'F' && f->sys[1] == 'A') {
        if (rw(st, 0) == 0 && sec[13]) {
            n = *(unsigned *)(sec + 0x13);
            if (!n)
                n = g32(0x20);
            k = *(unsigned *)(sec + 0x16);      /* Sektoren je FAT, FAT32: 0 */
            if (k && n) {
                a = *(unsigned *)(sec + 0x0E) + (*(unsigned *)(sec + 0x11) >> 4);
                limfix = div32(n - a - k - k, sec[13], &rem) < 4085;
                *lim = mul32(limfix ? 4084 : 65524UL, sec[13]) + a + (limfix ? 24 : 512);
                limfix |= sec[13] == 1;
            }
        }
    } else if (same(f->sys, "HPFS")) {
        if (rw(st + 16, 0) == 0)
            n = g32(0x10);
    } else if (same(f->sys, "ext2") || same(f->sys, "ext3")) {
        if (rw(st + 2, 0) == 0 && sec[0x18] < 3)
            n = g32(4) << (1 + sec[0x18]);
    }
    close_disk();
    cd = -1;
    return n;
}

static ul gr_max, gr_min;               /* Grenzen im Dialog              */
static long growproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    (void)lp;
    switch (m) {
    case WM_INITDIALOG:
        center(h);
        GuiSendDlgItemMessage(h, I_SIZE, EM_LIMITTEXT, 9, 0);
        GuiSetDlgItemText(h, I_SIZE, ns(gr_max >> 11, 0));
        GuiSetFocus(GuiGetDlgItem(h, I_SIZE));
        GuiSendDlgItemMessage(h, I_SIZE, EM_SETSEL, 0, 0x7FFF0000UL);
        return 0;
    case WM_COMMAND:
        if (wp == IDCANCEL)
            GuiEndDialog(h, 0);
        else if (wp == IDOK) {
            GuiGetDlgItemText(h, I_SIZE, tmp, 12);
            for (i = 0; tmp[i]; i++)
                tmp[i] = up(tmp[i]);
            dv_size = size_val(tmp, gr_max);
            if (dv_size >> 11 == gr_max >> 11)
                dv_size = gr_max;       /* bis zum letzten Sektor         */
            if (dv_size > gr_max || dv_size < gr_min + MB)
                bad_field(h, I_SIZE, "Die Gr\xF6\xDF" "e passt nicht. Sie muss gr\xF6\xDF" "er sein als jetzt und h\xF6" "chstens so gro\xDF wie angegeben.");
            else
                GuiEndDialog(h, 1);
        }
        return 1;
    }
    return 0;
}

static void do_grow(void)
{
    struct row *r = cr();
    struct pinfo *f = row_info(r);
    struct dlgb d;
    ul fs, lim, room;
    BYTE how = GR_FS;
    int broken = same(f->sys, s_half);
    dr = *r;
    fs = broken ? dr.size : fs_size(&dr, &lim);
    if (!fs || !row_mnt(&dr)) {
        warn(hmain, fs ? "Diese Partition ist nicht als Laufwerk eingeh\xE4ngt. F\xFCr HPFS, ext2 und ext3 muss die Zeile IFS= in der CONFIG.SYS stehen."
                       : "Verl\xE4ngern geht nur mit FAT, FAT32, HPFS, ext2 und ext3.");
        return;
    }
    if (broken) {
        if (ask(hmain, "Das Vergr\xF6\xDF" "ern dieses Dateisystems wurde unterbrochen. Soll es jetzt zu Ende gef\xFChrt werden?",
                MB_YESNO | MB_ICONQUESTION) != IDYES || !step_open(dr.d))
            return;
        f->grow = GR_FS;
        part_text("Vergr\xF6\xDF" "ern beenden: ");
        step_done(line);
        return;
    }
    room = plan_grow_room(&dr);
    if (limfix && lim < fs + MB && room > dr.size) {
        warn(hmain, "Dieses kleine FAT-Laufwerk ist schon so gro\xDF, wie es werden kann.");
        return;
    }
    if (limfix && room > lim)
        room = lim < dr.size + MB ? dr.size : lim;
    if (room == dr.size) {              /* nur das Dateisystem ist kleiner */
        if (dr.size < fs + MB || (limfix && lim < fs + MB)) {
            warn(hmain, "Direkt hinter dieser Partition ist kein freier Platz. Verl\xE4ngern geht nur nach hinten, die Daten werden nicht verschoben.");
            return;
        }
        scopy(line, "Dahinter ist kein Platz frei, aber das Dateisystem nutzt erst ", sizeof(line));
        add(line, size_str(fs));
        add(line, " von ");
        add(line, size_str(dr.size));
        add(line, ". Soll es die ganze Partition f\xFCllen?");
        if (ask(hmain, line, MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        dv_size = dr.size;
    } else {
        if (!lock_ok(dr.d))
            return;
        gr_max = room;
        gr_min = dr.size;
        DlgBegin(&d, tpl, sizeof(tpl), DS_STYLE, -1, -1, 220, 82, "Partition verl\xE4ngern");
        part_text("");
        LBL(8, 8, 204, line);
        scopy(line, "Jetzt: ", sizeof(line));
        add(line, size_str(dr.size));
        add(line, ", ");
        add(line, fs_name(&dr));
        LBL(8, 22, 204, line);
        LBL(8, 40, 52, "Neue &Gr\xF6\xDF" "e:");
        DlgItem(&d, 62, 38, 46, 12, I_SIZE, ES_LEFT | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP,
                "EDIT", "");
        scopy(line, "MB, h\xF6" "chstens ", sizeof(line));
        addn(line, room >> 11);
        LBL(112, 40, 100, line);
        okcancel(&d, 60, 220);
        if (!GuiDialogBox(tpl, d.n, hmain, growproc, 0))
            return;
    }
    if (!limfix && dv_size > lim && dv_size - lim >= MB) {
        scopy(line, "FAT reicht hier nur bis ", sizeof(line));
        add(line, size_str(lim));
        add(line, ". Soll das Laufwerk dabei in FAT32 umgewandelt werden? Die Daten bleiben erhalten, aber MS-DOS bis 6.22 liest es danach nicht mehr.");
        if (ask(hmain, line, MB_YESNO | MB_ICONQUESTION) != IDYES) {
            if (lim < fs + MB)
                return;
            dv_size = lim > dr.size ? lim : dr.size;
        } else
            how = GR_FAT32;
    }
    if (!step_open(dr.d))
        return;
    f->grow = how;
    if (dv_size > dr.size)
        plan_grow(&dr, dv_size);
    part_text("Verl\xE4ngern: ");
    add(line, " von ");
    add(line, size_str(dr.size > fs && dv_size == dr.size ? fs : dr.size));
    add(line, " auf ");
    add(line, size_str(cr()->size));
    if (how == GR_FAT32)
        add(line, ", FAT32");
    step_done(line);
}

#endif

static void do_act(void)
{
    struct row *r = cr();
    int on = !is_active(r);
    if (!lock_ok(r->d) || !step_open(r->d))
        return;
    dr = *r;
    if (on && !plan_own_code(r)) {
        if (ask(hmain, "Von einem logischen Laufwerk oder einer GPT-Platte startet der Rechner nur mit dem Startcode von AT-DOS. Soll er den vorhandenen Startcode (MBR) ersetzen?",
                MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        ds[r->d].code = 1;
    }
    part_text(on ? "Aktiv setzen: " : "Nicht mehr aktiv: ");
    plan_active(&dr, on);
    step_done(line);
}

static void do_type(void)
{
    struct row *r = cr();
    struct dlgb d;
    unsigned char t = row_part(r)->type;
    const struct ptype *tl;
    if (!lock_ok(r->d))
        return;
    dr = *r;
    tl = tlist(&dv_type);
    for (dv_type--; dv_type >= 0 && tl[dv_type].t != t; dv_type--)
        ;
    DlgBegin(&d, tpl, sizeof(tpl), DS_STYLE, -1, -1, 170, 134, "Partitionstyp");
    LBL(8, 6, 154, "Der Typ sagt nur, was in der Partition");
    LBL(8, 15, 154, "liegt. Die Daten bleiben unver\xE4ndert.");
    DlgItem(&d, 8, 28, 154, 82, 20, LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP, "LISTBOX", "");
    okcancel(&d, 114, 170);
    if (!GuiDialogBox(tpl, d.n, hmain, typeproc, 0) || !step_open(dr.d))
        return;
    if (!plan_type(&dr, tl[dv_type].t))
        return;
    part_text("Typ \xE4ndern: ");
    add(line, ", ");
    add(line, tl[dv_type].n);
    step_done(line);
}

/* leere Platte: MBR oder GPT (auch, wenn eine GPT ganz beschaedigt ist) */
static void do_table(void)
{
    unsigned d = cr()->d;
    int fs = ds[d].state == DS_FS;
    int to = ds[d].state == DS_BAD || !fs && !ds[d].gpt;
    if (!lock_ok(d))
        return;
    if (ask(hmain, fs ? "Eine Partitionstabelle anlegen? Alle Dateien auf diesem Datentr\xE4ger gehen beim Anwenden verloren." : to ? "Eine neue GPT-Tabelle anlegen? Sie nimmt bis zu 24 gleichrangige Partitionen auf. MS-DOS und Windows bis ME lesen sie nicht."
                      : "Wieder eine MBR-Tabelle anlegen? Sie nimmt vier prim\xE4re Partitionen auf, eine davon als erweiterte.",
            MB_YESNO | MB_ICONQUESTION) != IDYES || !step_open(d))
        return;
    plan_table(d, to);
    fix_cur();
    scopy(line, "Tabelle: ", sizeof(line));
    add_disk(line, d);
    add(line, to ? " bekommt eine GPT" : " bekommt einen MBR");
    step_done(line);
}

static void do_fmt(void)
{
    struct row *r = cr();
    struct part *p = row_part(r);
    struct pinfo *f = row_info(r);
    int fs, nw = f->isnew;
    unsigned char t;
    dr = *r;
    clear_dv();
    dv_fm = (BYTE)fm_of(&dr);
    dv_quick = f->fmt ? f->quick : 1;
    scopy(dv_lbl, f->label, sizeof(dv_lbl));
    if (!part_dialog("Formatieren", P_FMT))
        return;
    if (dv_fm == FM_FAT && dr.size > FAT_MAX) {
        warn(hmain, "FAT reicht nur bis 2 GB. Bitte FAT32, HPFS oder ext2/ext3 nehmen.");
        return;
    }
    if (dv_fm == FM_FAT32 && dr.size < 33UL * MB) {
        warn(hmain, "FAT32 braucht mindestens 33 MB.");
        return;
    }
    fs = fs_of(dv_fm);
    t = fat_type(fs, dr.size, dr.start + dr.size);
    /* anderes Dateisystem, anderer Typ in der Tabelle */
    if (dv_fm != fm_of(&dr) && t != p->type) {
        if (ds[dr.d].state != DS_OK) {
            warn(hmain, "Die Tabelle dieser Festplatte l\xE4\xDFt sich nicht \xE4ndern, deshalb geht nur das bisherige Dateisystem.");
            return;
        }
        if (!lock_ok(dr.d) || !step_open(dr.d))
            return;
        plan_type(&dr, t);
    } else if (!step_open(dr.d))
        return;
    r = cr();
    f = row_info(r);
    f->isnew = (unsigned char)nw;
    f->fmt = dv_fm;
    f->grow = 0;                        /* gleich neu angelegt            */
    f->quick = dv_quick;
    scopy(f->label, dv_lbl, sizeof(f->label));
    part_text("Formatieren: ");
    add(line, ", ");
    add_fmt(f);
    step_done(line);
}

#ifndef FAPI32
static void do_mnt(void)
{
    struct row *r = cr();
    struct pinfo *f = row_info(r);
    dr = *r;
    clear_dv();
    dv_mk = f->mk;
    dv_ml = f->ml;
    if (f->mk == MK_PATH)
        scopy(dv_path, paths[f->ml], PATHN);
    if (!part_dialog("Einh\xE4ngen", P_MNT) || !step_open(dr.d) || !set_mount(f))
        return;
    part_text("Einh\xE4ngen: ");
    add(line, dv_mk == MK_PATH ? ", als Ordner " : ", Laufwerk ");
    add_mount(line, &dr);
    step_done(line);
}
#endif

/* ---- Anwenden ------------------------------------------------------------- */
#define NJOB 32
struct job {
    unsigned char d, fmt, quick, mk, ml, ok, grow;
    unsigned long start, size, oser;    /* oser: Nummer vor dem Formatieren */
    char label[12], olabel[12];         /* neu bzw. bisher auf der Platte */
    char nlabel[12];                    /* Kennung danach (ident), fuer   */
    unsigned long nser;                 /* MOUNT=                         */
};
static struct job jb[NJOB];
static unsigned njb;
static unsigned a_n;                    /* laufender Auftrag              */
static BYTE a_st, a_err, a_boot, a_late;  /* a_late: waechst beim Neustart */
#define A_WRITE 0
#define A_FSTART 1
#define A_FWAIT 2
#define A_MOUNT 3
#define A_CONF 4
#define A_DONE 5

/* Ausgabe von FORMAT: der Thread liest die Pipe, der Dialog holt ab */
static char stk[768];
static char rd1[4];
static volatile unsigned rbh, rbt;
static char rb[256];
static unsigned rdh;
static volatile unsigned char rd_end;
static unsigned fpid;
static char last[80];                   /* letzte Zeile (OEM)             */
static char cur_l[80];
static unsigned ncl;

#ifdef FAPI32
static void reader(void *arg)
#else
static void reader(void)
#endif
{
#ifdef FAPI32
    (void)arg;
    GuiLeave();                         /* sonst steht das Fenster        */
#endif
    while (DosRead(rdh, rd1, 1) == 1) {
        while (((rbh + 1) & 255) == rbt)
            DosSleep(50);
        rb[rbh] = rd1[0];
        rbh = (rbh + 1) & 255;
    }
    rd_end = 1;
#ifdef FAPI32
    GuiEnter();
#else
    DosExitThread(0);
#endif
}

static int run_line(void);
/* FORMAT fuer das Laufwerk drv starten, 0 = laeuft */
static int start_format(int drv, struct job *j)
{
    unsigned r;
    scopy(line, "C:\\DOS\\" CMD_SUB "FORMAT.EXE ", sizeof(line));
    line[0] = (char)('A' + sysdrv);
    r = slen(line);
    line[r++] = (char)('A' + drv);
    line[r++] = ':';
    line[r] = 0;
    add(line, " /BACKUP /FS:");
    add(line, fsopt[j->fmt - 1]);
    if (j->quick)
        add(line, " /Q");
    if (j->label[0]) {                  /* sonst fragt FORMAT danach; mit */
        add(line, " /V:");              /* Leerzeichen setzt sie DosLabel */
        add(line, j->label);
        for (r = slen(line) - slen(j->label); line[r]; r++)
            if (line[r] == ' ')
                line[r] = '_';
    }
    return run_line();
}

#ifndef FAPI32
/* CONVERT /GROW fuer das Laufwerk drv: 0 = laeuft, 1 = vorgemerkt, weil es
   benutzt wird (Startlaufwerk) - CMD.EXE /P fuehrt es beim Neustart aus */
static int start_grow(int drv, struct job *j)
{
    unsigned h = DosOpenDrive(drv, DRV_OPEN_LOCK), r;
    static char p[16];
    int late = FAPI_FAILED(h);
    if (!late)
        DosClose(h);
    line[0] = 0;
    if (!late) {
        scopy(line, "C:\\DOS\\" CMD_SUB "CONVERT.EXE ", sizeof(line));
        line[0] = (char)('A' + sysdrv);
    }
    r = slen(line);
    line[r++] = (char)('A' + drv);
    line[r++] = ':';
    line[r] = 0;
    if (late)
        add(line, " /CONVERT");
    if (j->grow == GR_FAT32)
        add(line, " /FS:FAT32");
    add(line, " /GROW");
    if (!late) {
        add(line, " /AUTO");
        return run_line();
    }
    add(line, "\r\n");
    scopy(p, "C:\\AUTOCHK.LST", sizeof(p));
    p[0] = (char)('A' + sysdrv);
    h = DosAppend(p);
    if (FAPI_FAILED(h))
        return -1;
    r = DosWrite(h, line, slen(line));
    DosClose(h);
    return r == slen(line) ? 1 : -1;
}

#endif

static int run_line(void)               /* line, Ausgabe in die Pipe      */
{
    static unsigned hh[2];
#ifndef FAPI32
    struct fapi_thread t;
#endif
    unsigned old, r;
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
    rdh = hh[0];
    rbh = rbt = ncl = 0;
    rd_end = 0;
    last[0] = 0;
#ifdef FAPI32
    if (GuiThread(reader, 0, 0))
        rd_end = 1;
#else
    t.ip = (unsigned)reader;
    t.cs = 0;
    t.sp = (unsigned)&stk[sizeof(stk)];
    t.ss = t.ds = 0;
    if (FAPI_FAILED(DosCreateThread(&t)))
        rd_end = 1;
#endif
    return 0;
}

static void job_text(struct job *j, const char *a)
{
    unsigned i;
    scopy(line, a, sizeof(line));
    add_disk(line, j->d);
    for (i = 0; i < nrow; i++)
        if (rw_[i].d == j->d && is_part(&rw_[i]) && rw_[i].start == j->start) {
            add(line, ", ");
            add_kind(line, &rw_[i]);
            break;
        }
}
static void log_line(HWND h, const char *s)
{
    HWND l = GuiGetDlgItem(h, 20);
    long n = GuiSendMessageStr(l, LB_ADDSTRING, 0, s);
    GuiSendMessage(l, LB_SETCURSEL, (WORD)n, 0);
}
static void log_err(HWND h, const char *a, unsigned rc)
{
    scat(line, a, sizeof(line));
    if (rc == FAPI_ERR_INUSE)
        add(line, " (in Benutzung)");
    log_line(h, line);
    a_err = 1;
}

static struct mnt *job_mnt(struct job *j)
{
    unsigned i;
    for (i = 0; i < nmnt; i++)
        if (mt[i].disk == j->d && mt[i].start == j->start && mt[i].size == j->size)
            return &mt[i];
    return 0;
}

/* Bezeichnung und Nummer merken, solange das Laufwerk einen Buchstaben hat */
static void ident(struct job *j, struct mnt *m)
{
    static struct fapi_label lb;
    if (DosLabel(m->drive, &lb, 0) == 0) {
        cpy(j->nlabel, lb.label, 12);
        j->nser = lb.serial;
    }
}

#ifndef FAPI32
/* Auftrag j einhaengen, 0 = ok */
static unsigned mount_job(struct job *j)
{
    struct mnt *m, *o;
    unsigned rc = 0, i;
    int f;
    load_mounts();
    m = job_mnt(j);
    if (!m)
        return FAPI_ERROR;
    if (m->joined && (rc = DosJoin(m->drive, 0)) != 0)
        return rc;
    m->joined = 0;
    if (mnt_letter(m)) {
        if (j->mk != MK_NONE)
            return FAPI_ERROR;
    } else
        ident(j, m);
    switch (j->mk) {
    case MK_NONE:
        return DosAssignDrive(m->drive, ASSIGN_NONE);
    case MK_DRIVE:
        if (m->drive == j->ml)
            return 0;
        for (i = 0; i < nmnt; i++) {    /* ein anderer Auftrag gibt ihn ab */
            o = &mt[i];
            if (o != m && o->drive == j->ml && o->drive != (unsigned char)sysdrv) {
                f = free_letter();
                if (f < 0 || (rc = DosAssignDrive(o->drive, f)) != 0)
                    return f < 0 ? FAPI_ERROR : rc;
            }
        }
        return DosAssignDrive(m->drive, j->ml);
    case MK_PATH:
        DosMkDir(paths[j->ml]);         /* gibt es ihn schon: gut         */
        return DosJoin(m->drive, paths[j->ml]);
    }
    return 0;
}

static void ser_str(char *o, ul s)      /* XXXX-XXXX                      */
{
    o[0] = 0;
    scat(o, hex2((unsigned char)(s >> 24)), 10);
    scat(o, hex2((unsigned char)(s >> 16)), 10);
    scat(o, "-", 10);
    scat(o, hex2((unsigned char)(s >> 8)), 10);
    scat(o, hex2((unsigned char)s), 10);
}
/* MOUNT=-Zeile zu Bezeichnung/Nummer -> Ziel (Stelle), *s..*e die Zeile */
static WORD find_mount(const char *lb, ul ser, WORD *s, WORD *e)
{
    WORD i, z, v, k;
    char sn[12];
    const char *w;
    int n;
    ser_str(sn, ser);
    for (i = 0; i < cfg_n; i = cfg_next(z)) {
        z = cfg_eol(i);
        if ((v = cfg_kw(i, z, "MOUNT")) == 0)
            continue;
        while (v < z && CFGB[v] == ' ')
            v++;
        for (n = 0; n < 2; n++) {
            w = n ? sn : lb;
            if (n ? !ser : !lb[0])
                continue;
            for (k = v; *w && k < z && up(CFGB[k]) == up(*w); k++, w++)
                ;
            if (*w)
                continue;
            while (k < z && CFGB[k] == ' ')
                k++;
            if (k < z && CFGB[k] == ',') {
                *s = i;
                *e = z;
                return k + 1;
            }
        }
    }
    return 0;
}

/* MOUNT=-Zeilen der CONFIG.SYS auf den neuen Stand; 0 = ok, 1 = zu viele,
   2 = CONFIG.SYS nicht geschrieben */
static short save_config(void)
{
    static char mb[128], tgt[80];
    struct job *j;
    WORD s, e, v, i, cnt, at;
    unsigned k, n;
    short bad = 0, twin;

    if (!cfg_load())
        return 2;
    for (k = 0; k < njb; k++) {
        j = &jb[k];
        if (!j->ok)
            continue;
        tgt[0] = 0;
        while ((v = find_mount(j->olabel, j->oser, &s, &e)) != 0) {
            while (v < e && CFGB[v] == ' ')
                v++;
            for (n = 0; v < e && n < sizeof(tgt) - 1; )
                tgt[n++] = CFGB[v++];
            tgt[n] = 0;
            cfg_repl(s, cfg_next(e), "");
        }
        if (j->mk == MK_DRIVE) {
            tgt[0] = (char)('A' + j->ml);
            tgt[1] = ':';
            tgt[2] = 0;
        } else if (j->mk == MK_PATH)
            scopy(tgt, paths[j->ml], sizeof(tgt));
        else if (j->mk == MK_NONE)
            scopy(tgt, "-", sizeof(tgt));
        else if (j->mk == MK_AUTO)
            tgt[0] = 0;
        if (!tgt[0])
            continue;
        /* Bezeichnung, wenn sie eindeutig ist, sonst die Nummer */
        twin = !j->nlabel[0];
        for (n = 0; j->nlabel[n]; n++)
            if (j->nlabel[n] == ',')
                twin = 1;
        for (n = 0; n < nrow; n++)
            if (is_part(&rw_[n]) && !(rw_[n].d == j->d && rw_[n].start == j->start) &&
                same_full(row_info(&rw_[n])->label, j->nlabel))
                twin = 1;
        scopy(mb, "MOUNT=", sizeof(mb));
        if (!twin)
            scat(mb, j->nlabel, sizeof(mb));
        else if (j->nser)
            ser_str(mb + 6, j->nser);
        else {
            bad = 3;
            continue;
        }
        scat(mb, ",", sizeof(mb));
        scat(mb, tgt, sizeof(mb));
        /* hinter die letzte Zeile (auch Beispiel) mit MOUNT= */
        at = cnt = 0;
        for (i = 0; i < cfg_n; i = cfg_next(e)) {
            e = cfg_eol(i);
            v = i;
            if (e - i > 4 && up(CFGB[i]) == 'R' && up(CFGB[i + 1]) == 'E' &&
                up(CFGB[i + 2]) == 'M' && CFGB[i + 3] == ' ')
                v = i + 4;
            if (cfg_kw(v, e, "MOUNT")) {
                at = cfg_next(e);
                cnt += v == i;
            }
        }
        if (cnt >= 9) {
            bad = 1;
            continue;
        }
        if (!at)
            at = cfg_n;
        if (at && CFGB[at - 1] != '\n') {
            cfg_repl(at, at, "\r\n");
            at += 2;
        }
        scat(mb, "\r\n", sizeof(mb));
        cfg_repl(at, at, mb);
    }
    return cfg_save() ? 2 : bad;
}

#endif

static void jobs_make(void)
{
    unsigned i;
    struct pinfo *f;
    struct job *j;
    njb = 0;
    for (i = 0; i < nrow && njb < NJOB; i++) {
        if (!is_part(&rw_[i]))
            continue;
        f = row_info(&rw_[i]);
        if (!f->fmt && !f->mk && !f->grow)
            continue;
        j = &jb[njb++];
        j->d = rw_[i].d;
        j->fmt = f->fmt;
        j->grow = f->grow;
        j->quick = f->quick;
        j->mk = f->mk;
        j->ml = f->ml;
        j->ok = !f->fmt;
        j->start = row_part(&rw_[i])->start;
        j->size = row_part(&rw_[i])->size;
        j->oser = f->serial;
        cpy(j->label, f->label, 12);
        cpy(j->nlabel, f->label, 12);
        j->nser = f->fmt ? 0 : f->serial;
        j->olabel[0] = 0;
        if (!f->isnew) {                /* Kennung in MOUNT= bisher       */
            struct mnt *m = row_mnt(&rw_[i]);
            if (m) {
                cpy(j->olabel, mid[m - mt].label, 12);
                j->oser = mid[m - mt].serial;
            }
            /* Zum Formatieren bekommt das Laufwerk einen Buchstaben -
               danach soll es wieder dort haengen, wo es war */
            if (m && (j->fmt || j->grow) && j->mk == MK_SAME && m->drive >= 26 && !m->joined)
                j->mk = MK_NONE;
            else if (m && (j->fmt || j->grow) && j->mk == MK_SAME && m->joined && npath < NPATH &&
                     DosQJoin(m->drive, line) == 0) {
                scopy(paths[npath], line, PATHN);
                j->mk = MK_PATH;
                j->ml = (unsigned char)npath++;
            }
        }
    }
#ifndef FAPI32
    for (i = 0; i < nmnt && njb < NJOB; i++) {  /* geloeschte: MOUNT= weg  */
        unsigned k;
        if (!ds[mt[i].disk].dirty)
            continue;
        for (k = 0; k < nrow && !(is_part(&rw_[k]) && row_mnt(&rw_[k]) == &mt[i]); k++)
            ;
        if (k < nrow)
            continue;
        j = &jb[njb++];
        j->d = mt[i].disk;
        j->fmt = j->grow = 0;
        j->mk = MK_AUTO;
        j->ok = 1;
        j->size = 0;                    /* nichts einzuhaengen             */
        cpy(j->olabel, mid[i].label, 12);
        j->oser = mid[i].serial;
    }
#endif
}

static void bar(HWND h, unsigned pct)   /* Fortschritt im Dialog          */
{
    RECT r;
    HDC dc;
    HWND b = GuiGetDlgItem(h, 22);
    GuiGetClientRect(b, &r);
    dc = GuiGetDC(b);
    fill(dc, 0, 0, scale(pct, r.right, 100), r.bottom, RGB(0, 0, 128));
    fill(dc, scale(pct, r.right, 100), 0, r.right, r.bottom, RGB(255, 255, 255));
    GuiReleaseDC(b, dc);
}

/* Ausgabe von FORMAT abholen: letzte Zeile zeigen, Prozent in den Balken */
static void drain(HWND h)
{
    unsigned v, i, ch = 0;
    char c;
    while (rbt != rbh) {
        c = rb[rbt];
        rbt = (rbt + 1) & 255;
        if (c == '\r' || c == '\n') {
            if (ncl) {
                cur_l[ncl] = 0;
                scopy(last, cur_l, sizeof(last));
                ch = 1;
            }
            ncl = 0;
        } else if (ncl < sizeof(cur_l) - 1)
            cur_l[ncl++] = c;
    }
    if (ncl) {
        cur_l[ncl] = 0;
        scopy(last, cur_l, sizeof(last));
        ch = 1;
    }
    if (!ch)
        return;
    GuiOemToAnsi(last, tx);
    for (i = v = 0; tx[i]; i++)         /* hinter der Frage nach der      */
        if (tx[i] == '?')               /* Bezeichnung                    */
            v = i + 1;
    GuiSetDlgItemText(h, 21, skip(tx + v));
    for (i = 0; last[i] == ' '; i++)
        ;
    for (v = 0; last[i] >= '0' && last[i] <= '9' && v < 1000; i++)
        v = v * 10 + (last[i] - '0');
    if (v && v <= 100 && last[i] == ' ' && up(last[i + 1]) == 'P')
        bar(h, v);
}

static void finish_dlg(HWND h)
{
    a_st = A_DONE;
    GuiKillTimer(h, 1);
    GuiSetDlgItemText(h, 21, a_err ? "Fertig, aber nicht alles hat geklappt." :
                             a_boot ? "Die neue Aufteilung gilt erst nach einem Neustart." :
                             a_late ? "Fertig. Der Rest folgt beim n\xE4" "chsten Neustart." : "Fertig.");
    bar(h, 100);
    GuiEnableWindow(GuiGetDlgItem(h, IDOK), 1);
    GuiSetFocus(GuiGetDlgItem(h, IDOK));
    GuiMessageBeep(a_err ? MB_ICONEXCLAMATION : MB_OK);
}

static void apply_tick(HWND h)
{
    static const char *const we[] = { 0, ": gesperrt, nicht geschrieben",
        ": nicht lesbar, nicht geschrieben", ": inzwischen von einem anderen Programm ge\xE4ndert",
        ": Schreibfehler", ": ein wegfallendes Laufwerk ist in Benutzung, nicht geschrieben" };
    static struct fapi_cwait cw;
    struct job *j;
    struct mnt *m;
    unsigned d;
    int e, rb1 = 0;

    switch (a_st) {
    case A_WRITE:
        for (d = 0; d < nd; d++) {
            if (!ds[d].dirty)
                continue;
            line[0] = 0;
            add_disk(line, d);
            e = plan_write(d, &rb1);
            if (e) {
                log_err(h, we[e], 0);
                for (a_n = 0; a_n < njb; a_n++)
                    if (jb[a_n].d == d)
                        jb[a_n].fmt = jb[a_n].grow = jb[a_n].mk = jb[a_n].ok = 0;
            } else {
                add(line, ": Partitionstabelle geschrieben");
                log_line(h, line);
            }
        }
        if (rb1) {
            a_boot = 1;
            finish_dlg(h);
            return;
        }
        a_n = 0;
        a_st = A_FSTART;
        return;
    case A_FSTART:
        for (; a_n < njb && !jb[a_n].fmt && !jb[a_n].grow; a_n++)
            ;
        if (a_n == njb) {
            a_n = 0;
            a_st = A_MOUNT;
            return;
        }
        j = &jb[a_n];
        bar(h, 0);
        job_text(j, j->grow ? "Dateisystem w\xE4" "chst: " : "Formatieren: ");
        log_line(h, line);
        load_mounts();
        m = job_mnt(j);
        if (!m || mnt_letter(m)) {
            log_err(h, m ? ": kein freier Laufwerksbuchstabe" : ": kein Laufwerk", 0);
            a_n++;
#ifndef FAPI32
        } else if (j->grow) {
            e = start_grow(m->drive, j);
            if (e == 0) {
                a_st = A_FWAIT;
                return;
            }
            if (e < 0)
                log_err(h, ": CONVERT.EXE l\xE4sst sich nicht starten", 0);
            else {
                log_line(h, "Das Laufwerk wird gerade benutzt und w\xE4" "chst beim n\xE4" "chsten Neustart.");
                a_late = 1;
            }
            a_n++;
#endif
        } else if (start_format(m->drive, j)) {
            log_err(h, ": FORMAT.EXE l\xE4\xDFt sich nicht starten", 0);
            a_n++;
        } else
            a_st = A_FWAIT;
        return;
    case A_FWAIT:
        drain(h);
        cw.pid = fpid;
        if (!rd_end || rbt != rbh)
            return;
#ifdef FAPI32
        d = DosCWait(&cw, CW_NOWAIT);
#else
        d = fapi_call(FAPI_CWAIT, (unsigned short)&cw, CW_NOWAIT, 0);
#endif
        if (d == FAPI_ERR_AGAIN)        /* liefert das Ende nur einmal    */
            return;
        DosClose(rdh);
        j = &jb[a_n++];
        if (cw.rcab == 1 && !d && j->grow)      /* war schon so gross       */
            cw.rcab = 0;
        if (d || cw.rcab) {
            job_text(j, "Fehler: ");
            add(line, ": ");
            add_oem(line, last);
            log_line(h, line);
            a_err = 1;
            if (!j->grow)
                j->mk = 0;
        } else if (j->grow) {
            load_mounts();
            m = job_mnt(j);
            if (m)
                ident(j, m);
        } else {
            static struct fapi_label lb;
            j->ok = 1;
            load_mounts();
            m = job_mnt(j);
            if (m && j->label[0] && DosLabel(m->drive, &lb, 0) == 0 && !same_full(lb.label, j->label))
                DosLabel(m->drive, &lb, j->label);      /* mit Leerzeichen */
#ifdef FAPI32
            /* Der Kernel hat den Teil fuer HPFS, NTFS und ext beim Start
               weggelassen; beim naechsten ist er da (kernel7/fs.c) */
            if (!m || DosLabel(m->drive, &lb, 0) != 0) {
                log_line(h, "Formatiert, benutzbar nach einem Neustart.");
                a_late = 1;
            } else
                ident(j, m);
#else
            if (!m || DosLabel(m->drive, &lb, 0) != 0) {
                scopy(line, "Formatiert, aber nicht lesbar", sizeof(line));
                if (j->fmt >= FM_HPFS)
                    add(line, j->fmt == FM_HPFS ? ": IFS=HPFS.IFS fehlt in der CONFIG.SYS"
                                                : ": IFS=EXT.IFS fehlt in der CONFIG.SYS");
                log_line(h, line);
                a_err = 1;
            } else
                ident(j, m);
#endif
        }
        a_st = A_FSTART;
        return;
#ifdef FAPI32
    case A_MOUNT:
        finish_dlg(h);
    }
#else
    case A_MOUNT:
        for (; a_n < njb && !(jb[a_n].mk && jb[a_n].ok && jb[a_n].size); a_n++)
            ;
        if (a_n == njb) {
            a_st = A_CONF;
            return;
        }
        j = &jb[a_n++];
        d = mount_job(j);
        job_text(j, "Einh\xE4ngen: ");
        if (d) {
            log_err(h, d == FAPI_ERR_EXIST ? ": Buchstabe belegt" :
                       d == FAPI_ERR_FULL ? ": mehr als drei ohne Laufwerk gehen nicht" : ": geht nicht", d);
            if (d == FAPI_ERR_INUSE)
                log_line(h, "Es gilt ab dem n\xE4" "chsten Start.");
            else
                j->ok = 0;
        } else
            log_line(h, line);
        return;
    case A_CONF:
        if (njb && (e = save_config()) != 0) {
            log_line(h, e == 1 ? "CONFIG.SYS: mehr als neun Zeilen MOUNT= gehen nicht" :
                        e == 3 ? "Einh\xE4ngen gilt nur bis zum Neustart: keine Bezeichnung oder Nummer" :
                                 "CONFIG.SYS nicht geschrieben - Einh\xE4ngen gilt nur bis zum Neustart");
            a_err = 1;
        }
        finish_dlg(h);
    }
#endif
}

static long applyproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    switch (m) {
    case WM_INITDIALOG:
        center(h);
        GuiEnableWindow(GuiGetDlgItem(h, IDOK), 0);
        GuiSendDlgItemMessage(h, 20, WM_SETFONT, hf, 0);
        GuiSetTimer(h, 1, 100);
        return 1;
    case WM_TIMER:
        apply_tick(h);
        return 1;
    case WM_COMMAND:
        if ((wp == IDOK || wp == IDCANCEL) && a_st == A_DONE)
            GuiEndDialog(h, 1);
        return 1;
    }
    return 0;
}

static void do_apply(void)
{
    struct dlgb d;
    unsigned i, n;
    scopy(line, "Vorgemerkte Schritte jetzt ausf\xFChren: ", sizeof(line));
    addn(line, nstep);
    for (i = n = 0; i < nrow; i++)
        if (is_part(&rw_[i]) && row_info(&rw_[i])->grow)
            n++;
    add(line, n == nstep ? "\n\nDie Daten bleiben erhalten. Eine Sicherung ist trotzdem ratsam, und der Rechner sollte dabei nicht ausgeschaltet werden."
                         : "\n\nDaten in gel\xF6schten, ge\xE4nderten und formatierten Partitionen gehen verloren.");
    if (ask(hmain, line, MB_YESNO | MB_ICONEXCLAMATION | 0x100) != IDYES)
        return;
    jobs_make();
    a_st = A_WRITE;
    a_err = a_boot = a_late = 0;
    a_n = 0;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION, -1, -1, 250, 132, "Anwenden");
    DlgItem(&d, 8, 6, 234, 72, 20, WS_BORDER | WS_VSCROLL, "LISTBOX", "");
    DlgItem(&d, 8, 82, 234, 10, 21, SS_LEFT, "STATIC", "Bitte warten...");
    DlgItem(&d, 8, 95, 234, 10, 22, SS_LEFT | WS_BORDER, "STATIC", "");
    DlgItem(&d, 100, 112, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "Schlie\xDF" "en");
    GuiDialogBox(tpl, d.n, hmain, applyproc, 0);
    reload();
    if (a_boot && ask(hmain, "Die neue Aufteilung gilt erst nach einem Neustart. Formatieren und Einh\xE4ngen geht danach.\n\nJetzt neu starten?",
                      MB_YESNO | MB_ICONQUESTION) == IDYES)
        GuiExitWindowsRc(EW_REBOOTSYSTEM);
#ifndef FAPI32
    else if (a_late && !a_boot && ask(hmain, "Ein benutztes Laufwerk w\xE4" "chst erst beim Neustart. Bis dahin l\xE4uft alles weiter wie bisher.\n\nJetzt neu starten?",
                           MB_YESNO | MB_ICONQUESTION) == IDYES)
        GuiExitWindowsRc(EW_REBOOTSYSTEM);
#endif
}

/* ---- Hauptfenster --------------------------------------------------------- */
static int may_drop(void)               /* Vorgemerktes verwerfen?        */
{
    return !nstep || ask(hmain, "Die vorgemerkten Schritte verwerfen?",
                         MB_YESNO | MB_ICONQUESTION) == IDYES;
}
static void command(WORD id)
{
    if (((id >= ID_UNDO && id <= ID_MNT) || id == ID_TABLE) && !can(id)) {
        GuiMessageBeep(0);
        return;
    }
    switch (id) {
    case ID_RELOAD:
        if (may_drop())
            reload();
        break;
    case ID_EXIT:
        GuiPostMessage(hmain, WM_CLOSE, 0, 0);
        return;
    case ID_UNDO:
        undo();
        break;
    case ID_CLEAR:
        if (may_drop())
            while (nstep)
                undo();
        break;
    case ID_APPLY: do_apply(); break;
    case ID_NEW: do_new(); break;
    case ID_DEL: do_del(); break;
#ifndef FAPI32
    case ID_GROW: do_grow(); break;
    case ID_MNT: do_mnt(); break;
#endif
    case ID_ACT: do_act(); break;
    case ID_TYPE: do_type(); break;
    case ID_TABLE: do_table(); break;
    case ID_FMT: do_fmt(); break;
    case ID_HELP: GuiHelp(hmain, HLP_DISKMAN); return;  /* Fokus bleibt bei der Hilfe */
    default:
        return;
    }
    fix_cur();
    show_steps();
    refresh();
    GuiSetFocus(htab);
}

/* Zwischen Balken und Liste liegt ein Teiler (6.9). Passen nicht alle
   Platten hinein, rastet er auf ganze ein; ist mehr Platz, werden die
   Balken hoeher. Die Hoehe steht als [Diskman] Bars= in der WIN.INI. */
#define BARY 34                         /* Balken beginnen hier           */
#define SPH  6                          /* Hoehe des Teilers              */
#define STH  58                         /* vorgemerkte Schritte           */
static short edge = 2;                  /* Rahmen des Fensters hbars      */
static void split_layout(short bh, short pull)  /* bh 0: was die Platten brauchen */
{
    static short last;
    RECT r, c;
    short n = nd ? nd : 1, mx, i;
    GuiGetClientRect(hmain, &r);
    mx = r.bottom - BARY - SPH - STH - 26 - HEADH - (bh ? 1 : 4) * ROWH;
    if (!bh)
        bh = (n > 4 ? 4 : n) * BARH;
    if (bh > mx) bh = mx;
    if (bh < BARH) bh = BARH;
    barh = BARH;
    if (bh >= n * BARH) {
        barh = bh / n;
        if (barh > BARHX) barh = BARHX;
        bh = barh * n;
    } else
        bh = bh / BARH * BARH;
    if (pull) {                         /* nur zeichnen, was sich aendert */
        barw = bh;
        if (bh == last)
            return;
    }
    last = bh;
    for (i = 0; i < 2; i++) {
        GuiMoveWindow(hbars, 6, BARY, r.right - 12, bh + edge, 1);
        spy = BARY + bh + edge;
        GuiGetClientRect(hbars, &c);
        if (c.bottom >= bh)
            break;
        edge += bh - c.bottom;          /* sonst passt die letzte nicht   */
    }
    GuiMoveWindow(htab, 6, spy + SPH, r.right - 12, r.bottom - spy - SPH - STH - 22, 1);
}
static int on_split(short y) { return y >= spy && y < spy + SPH; }
static void split_drag(short y)
{
    short bh = y - spd - BARY - edge, all = (nd ? nd : 1) * BARH;
    if (bh < all) {                     /* naechste ganze Platte          */
        bh += BARH / 2;
        if (bh > all) bh = all;
    }
    split_layout(bh < BARH ? BARH : bh, 1);
    ranges();
}

static void layout(void)
{
    RECT r;
    short i, x, sh = STH;
    GuiGetClientRect(hmain, &r);
    for (i = 0, x = 6; i < NBTN; i++, x += 85)
        GuiMoveWindow(hbtn[i], x, 5, 82, 24, 1);
    split_layout(barw, 0);
    rlab.left = 6;
    rlab.top = r.bottom - sh - 18;
    rlab.right = r.right - 6;
    rlab.bottom = rlab.top + 16;
    GuiMoveWindow(hsteps, 6, r.bottom - sh - 1, r.right - 12, sh - 4, 1);
}

static HWND button(HWND h, const char *t, WORD id)
{
    HWND b = GuiCreateWindow(0, "BUTTON", t, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                             0, 0, 10, 10, h, id, 0);
    GuiSendMessage(b, WM_SETFONT, hf, 0);
    return b;
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static PAINTSTRUCT ps;
    POINT p;
    struct row *r;
    HDC dc;
    short x;
    if (m == WM_CREATE || m == WM_SYSCOLORCHANGE)
        c_face = GuiGetSysColor(COLOR_BTNFACE);
    switch (m) {
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiSelectObject(dc, hf);
        GuiSetBkMode(dc, TRANSPARENT);
        scopy(line, "Vorgemerkte Schritte: ", sizeof(line));
        if (nstep)
            addn(line, nstep);
        else
            add(line, "keine");
        text(dc, rlab.left, rlab.top, rlab.right, rlab.bottom, line, DT_LEFT);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_CREATE:
        hmain = h;
        hbtn[0] = button(h, "&Neu...", ID_NEW);
        hbtn[1] = button(h, "&L\xF6schen", ID_DEL);
        x = 2;                          /* Reihenfolge wie btnid[]        */
#ifndef FAPI32
        hbtn[x++] = button(h, "&Verl\xE4ngern...", ID_GROW);
#endif
        hbtn[x++] = button(h, "&Formatieren...", ID_FMT);
#ifndef FAPI32
        hbtn[x++] = button(h, "&Einh\xE4ngen...", ID_MNT);
#endif
        hbtn[x++] = button(h, "&R\xFC" "ckg\xE4ngig", ID_UNDO);
        hbtn[x] = button(h, "&Anwenden...", ID_APPLY);
        hbars = GuiCreateWindow(0, "DmBalken", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL,
                                0, 0, 10, 10, h, 1, 0);
        htab = GuiCreateWindow(0, "DmTabelle", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL,
                               0, 0, 10, 10, h, 2, 0);
        hsteps = GuiCreateWindow(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL,
                                 0, 0, 10, 10, h, ID_STEPS, 0);
        GuiSendMessage(hsteps, WM_SETFONT, hf, 0);
        return 0;
    case WM_SIZE:
        if (hsteps && wp != 1) {
            layout();
            ranges();
        }
        return 0;
    case WM_SETCURSOR:
        if (wp != h || LOWORD(lp) != 1)
            break;
        GuiGetCursorPos(&p);
        GuiScreenToClient(h, &p);
        if (!spdrag && !on_split(p.y))
            break;
        GuiSetCursor(hsize);
        return 1;
    case WM_LBUTTONDOWN:                /* Teiler ziehen                  */
        if (on_split((short)HIWORD(lp))) {
            spdrag = 1;
            spl = (short)HIWORD(lp);
            spd = spl - spy;
            GuiSetCapture(h);
            GuiSetCursor(hsize);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (spdrag && (short)HIWORD(lp) != spl) {
            spl = (short)HIWORD(lp);
            split_drag(spl);
        }
        return 0;
    case WM_LBUTTONUP:
        if (spdrag) {
            spdrag = 0;
            GuiReleaseCapture();
            if (barw)
                GuiWriteProfile("WIN.INI", "Diskman", "Bars", ns(barw, 0));
        }
        return 0;
    case WM_SETFOCUS:
        if (htab)
            GuiSetFocus(htab);
        return 0;
    case WM_TIMER:
        free_tick();
        return 0;
    case WM_COMMAND:
        command(wp);
        return 0;
    case WM_USER + 1:                   /* rechte Taste                   */
        p.x = (short)LOWORD(lp);
        p.y = (short)HIWORD(lp);
        GuiClientToScreen((HWND)wp, &p);
        GuiTrackPopupMenu(mpart, 0, p.x, p.y, h);
        return 0;
    case WM_USER + 2:                   /* Doppelklick, Eingabetaste      */
        r = cr();
        if (r && is_part(r))
            command(can(ID_MNT) ? ID_MNT : ID_FMT);
        else
            command(ID_NEW);
        return 0;
    case WM_QUERYENDSESSION:
        return may_drop();
    case WM_CLOSE:
        if (may_drop())
            GuiDestroyWindow(h);
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static void menus(void)
{
    HMENU m;
    hmenu = GuiCreateMenu();
    m = GuiCreatePopupMenu();
    GuiAppendMenu(m, MF_STRING, ID_RELOAD, "&Neu einlesen\tF5");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_EXIT, "&Beenden");
    GuiAppendMenu(hmenu, MF_POPUP, m, "&Datentr\xE4ger");
    medit = GuiCreatePopupMenu();
    GuiAppendMenu(medit, MF_STRING, ID_UNDO, "&R\xFC" "ckg\xE4ngig\tStrg+Z");
    GuiAppendMenu(medit, MF_STRING, ID_CLEAR, "Alles &verwerfen");
    GuiAppendMenu(medit, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(medit, MF_STRING, ID_APPLY, "&Anwenden...");
    GuiAppendMenu(hmenu, MF_POPUP, medit, "&Bearbeiten");
    mpart = GuiCreatePopupMenu();
    GuiAppendMenu(mpart, MF_STRING, ID_NEW, "&Neu...\tEinfg");
    GuiAppendMenu(mpart, MF_STRING, ID_DEL, "&L\xF6schen\tEntf");
#ifndef FAPI32
    GuiAppendMenu(mpart, MF_STRING, ID_GROW, "&Verl\xE4ngern...");
#endif
    GuiAppendMenu(mpart, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(mpart, MF_STRING, ID_FMT, "&Formatieren...");
#ifndef FAPI32
    GuiAppendMenu(mpart, MF_STRING, ID_MNT, "&Einh\xE4ngen...");
#endif
    GuiAppendMenu(mpart, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(mpart, MF_STRING, ID_ACT, "&Aktiv (startet)");
    GuiAppendMenu(mpart, MF_STRING, ID_TYPE, "&Typ \xE4ndern...");
    GuiAppendMenu(mpart, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(mpart, MF_STRING, ID_TABLE, "&MBR/GPT wechseln...");
    GuiAppendMenu(hmenu, MF_POPUP, mpart, "&Partition");
    m = GuiCreatePopupMenu();
    GuiAppendMenu(m, MF_STRING, ID_HELP, "&Inhalt\tF1");
    GuiAppendMenu(hmenu, MF_POPUP, m, "&Hilfe");
}

static int key(WORD k)                  /* 1 = erledigt                   */
{
    int ctrl = GuiGetKeyState(VK_CONTROL) < 0;
    unsigned d;
    if (!nrow)
        return 0;
    d = rw_[cur].d;
    switch (k) {
    case VK_F1: command(ID_HELP); return 1;
    case VK_F5: command(ID_RELOAD); return 1;
    case 'Z':
        if (!ctrl)
            return 0;
        command(ID_UNDO);
        return 1;
    case VK_TAB:
        select_disk(GuiGetKeyState(VK_SHIFT) < 0 ? (d ? d - 1 : nd - 1) : (d + 1) % nd);
        return 1;
    case VK_UP:
        if (cur > first_row(d) + 1)
            select_row(cur - 1);
        return 1;
    case VK_DOWN:
        if (cur + 1 < nrow && rw_[cur + 1].d == d)
            select_row(cur + 1);
        return 1;
    case VK_HOME:
        select_row(first_row(d));
        return 1;
    case VK_END:
        while (cur + 1 < nrow && rw_[cur + 1].d == d)
            cur++;
        select_row(cur);
        return 1;
    case 0x2D: command(ID_NEW); return 1;           /* Einfg              */
    case VK_DELETE: command(ID_DEL); return 1;
    case VK_RETURN: GuiSendMessage(hmain, WM_USER + 2, 0, 0); return 1;
    }
    return 0;
}

/* Alt + unterstrichener Buchstabe eines Knopfs (steht im Knopftext, der
   auch uebersetzt sein kann) */
static int alt_key(WORD k)
{
    short i, j;
    for (i = 0; i < NBTN; i++) {
        GuiGetWindowText(hbtn[i], tx, 32);
        for (j = 0; tx[j]; j++)
            if (tx[j] == '&' && (WORD)up(tx[j + 1]) == k) {
                command(btnid[i]);
                return 1;
            }
    }
    return 0;
}

void main(void)
{
    static LOGFONT lf;
    static MSG mg;
    if (!GuiInit("DISKMAN")) {
        puts("DISKMAN l\x84uft nur in der Oberfl\x84" "che (GUI); in der Befehlszeile: CFDISK\r\n");
        DosExit(1);
    }
    stseg = DosAllocSeg(NSTEP * sizeof(struct step));
    if (FAPI_FAILED(stseg)) {
        ask(0, "Zu wenig Arbeitsspeicher.", MB_OK | MB_ICONHAND);
        DosExit(1);
    }
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", tmp, sizeof(tmp))) && tmp[1] == ':')
        sysdrv = (char)(up(tmp[0]) - 'A');
    lf.lfHeight = -11;
    lf.lfWeight = FW_NORMAL;
    lf.lfPitchAndFamily = 0x22;
    scopy(lf.lfFaceName, "Helv", sizeof(lf.lfFaceName));
    hf = GuiCreateFontIndirect(&lf);
    hwait = GuiLoadCursor(IDC_WAIT);
    harrow = GuiLoadCursor(IDC_ARROW);
    hsize = GuiLoadCursor(32645);       /* IDC_SIZENS                     */
    barw = GuiGetProfileInt("WIN.INI", "Diskman", "Bars", 0);
    if (barw < 0 || barw > 2000)
        barw = 0;
    GuiRegisterClass("DiskMan", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("DmBalken", barsproc, CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS, 0, 0, 0);
    GuiRegisterClass("DmTabelle", tabproc, CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS, 0, 0, 0);
    menus();
    hmain = GuiCreateWindow(0, "DiskMan", TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            12, 16, 612, 430, 0, hmenu, 0);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    reload();
    layout();
    refresh();
    GuiSetTimer(hmain, 1, 200);
    GuiSetFocus(htab);
    while (GuiGetMessage(&mg, 0, 0, 0)) {
        if (mg.message == WM_KEYDOWN && key(mg.wParam))
            continue;
        if (mg.message == WM_SYSCHAR && alt_key((WORD)up((char)mg.wParam)))
            continue;
        GuiTranslateMessage(&mg);
        GuiDispatchMessage(&mg);
    }
    GuiDeleteObject(hf);
    GuiTerm();
    DosExit(0);
}
