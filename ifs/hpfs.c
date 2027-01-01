/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * HPFS.IFS - High Performance File System (OS/2 1.2) fuer AT-DOS 6.6
 *
 * CONFIG.SYS:  IFS=HPFS.IFS
 *
 * Nachladbares Dateisystem fuer Plattenpartitionen (IFS_CLASS_DISK, Typ
 * 07h): der Kernel fragt es mit IFSM_PROBE nach jeder Partition, die kein
 * FAT ist; erkannt wird HPFS am Superblock (Sektor 16, F995E849h) und am
 * Spareblock (Sektor 17). Konzept und Stufen: docs/HPFS-NTFS.md.
 *
 * Aufbau (nachgelesen in "Inside the HPFS", MSJ 9/1989, und im Linux-
 * Header fs/hpfs/hpfs.h - nur als Nachschlagewerk, eigener Code):
 * Fnode je Datei/Verzeichnis (512 Byte) mit B+-Baum der Bereiche (bis 8
 * direkt, sonst Anodes), Verzeichnisse als B-Baum aus Dnodes (2 KB, 4
 * Sektoren), Namen bis 254 Zeichen in der Codepage, verglichen ohne
 * Gross/Klein ueber die Tabelle der Codepage im Spareblock; Zeiten in
 * Sekunden seit 1970 (Ortszeit).
 *
 * Namen, die nicht 8.3 sind, bekommen fuer alte Programme und die DOS-Box
 * einen stabilen Kurznamen (Wunsch des Nutzers): bis 3 Zeichen des Namens,
 * "~", 4 Hexziffern einer Pruefsumme des langen Namens, bis 3 Zeichen der
 * Endung - z. B. "Datei mit langem Namen.text" -> "DAT~1A2B.TEX".
 *
 * Gebaut mit -zu wie die Treiber: SS ist der Kernelstack, also keine
 * Adressen lokaler Variablen weitergeben. Zustand je (Geraet, Startsektor)
 * in einem Platz (NSLOT); S zeigt auf den des laufenden Auftrags und wird
 * nach jedem Plattenzugriff neu gesetzt (Schlafpunkt).
 */
#include "../drivers/drvlib.h"
#include "../include/ifsmod.h"

/* Schaltjahr nach dem gregorianischen Kalender (2100 ist keins) */
#define SCHALT(y)  (!((y) & 3) && ((y) % 100 || !((y) % 400)))

#define IREQ ((struct ifs_req __far *)MK_FP(req_sel, req_off))

void far_cpy(void __far *dst, const void __far *src, unsigned n);
#pragma aux far_cpy = "push ds" "mov ds,dx" "shr cx,1" "rep movsw" "adc cx,cx" "rep movsb" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify [__di __si __cx];

#define SB_MAGIC    0xF995E849UL
#define SP_MAGIC    0xF9911849UL
#define DNODE_MAGIC 0x77E40AAEUL
#define FNODE_MAGIC 0xF7E40AAEUL
#define ANODE_MAGIC 0x37E40AAEUL
#define CPD_MAGIC   0x494521F7UL
#define CPT_MAGIC   0x894521F7UL

/* Dirent (Verzeichniseintrag im Dnode) */
#define DE_LEN      0           /* Wort: Laenge                        */
#define DE_FLAGS    2           /* 01 "." 04 down 08 last              */
#define DE_ATTR     3           /* DOS-Attribute, 40h nicht 8.3        */
#define DE_FNODE    4
#define DE_MTIME    8
#define DE_SIZE     12
#define DE_ATIME    16
#define DE_CTIME    20
#define DE_EASIZE   24
#define DE_NLEN     30
#define DE_NAME     31
#define DEF_FIRST   0x01
#define DEF_DOWN    0x04
#define DEF_LAST    0x08

#define NSLOT 3
#define MAXDEPTH 12             /* Tiefe des Dnode-Baums (Stapel)      */

struct st {
    unsigned      dev;          /* FFFFh = frei                        */
    unsigned long start;
    unsigned char busy, ok;
    unsigned      age;
    unsigned long nsec, root, bmpdir, dbstart, dbend, dbbmp;
    unsigned char dirty;        /* Spareblock: nicht sauber abgemeldet */
    unsigned char nfree_ok;     /* nfree gezaehlt                      */
    unsigned long nfree;        /* freie Sektoren                      */
    unsigned char up[128];      /* Grossbuchstaben 80h-FFh             */
    char          label[12];
    unsigned long serial;
    /* gefundener Eintrag (walk/find) */
    struct {
        char          name[IFS_NAMELEN];
        unsigned char nlen, attr, flags;
        unsigned long fnode, size, mtime;
        unsigned long dno;      /* Dnode, in dem er steht              */
        unsigned      off;      /* Stelle im Dnode                     */
    } ent;
    unsigned long parent;       /* Fnode des Verzeichnisses von ent    */
    /* Verzeichnis lesen (READDIR): Stand fuer den naechsten Eintrag */
    unsigned long rd_dir;       /* Fnode, 0 = keiner                   */
    unsigned      rd_n;         /* Nummer des naechsten Eintrags       */
    int           rd_sp;
    struct { unsigned long dno; unsigned off; unsigned char done; } rd_stk[MAXDEPTH];
    /* Puffer */
    unsigned long dn_sec;       /* welcher Dnode in dn steht, 0 = keiner */
    unsigned char dn[2048];
    unsigned char fn[512];
    unsigned char an[512];
    char          comp[IFS_NAMELEN], alias[13];
    char          np[IFS_PATHLEN];
    /* Schreiben (Stufe 2) */
    unsigned char err;          /* E/A-Fehler beim Schreiben           */
    unsigned char bm_dirty, bmask;
    unsigned long bm_sec, bd_sec;   /* welcher Sektor in bm bzw. bd     */
    unsigned long got;          /* alloc_run: Laenge des Bereichs      */
    unsigned char nobig;        /* alloc_more: so oft nicht suchen      */
    unsigned long curdir;       /* Verzeichnis (Fnode) der Aenderung   */
    unsigned long now;          /* Zeit des Auftrags (s seit 1970)     */
    unsigned long al_n, al_end, an_sec; /* last_ext                    */
    unsigned char al_depth;
    int           pdep;         /* descend: Weg von der Wurzel         */
    struct { unsigned long dno; unsigned off; } pstk[MAXDEPTH];
    unsigned char nrsv;         /* reserve: vorab belegte Dnodes       */
    unsigned long rsv[MAXDEPTH + 1];
    unsigned char bm[512];      /* Bitmap-Sektor                       */
    unsigned char bd[512];      /* Sektor des Bitmap-Verzeichnisses    */
    unsigned char sb[512];      /* einzelner Sektor (Zeiger "up")      */
    unsigned char tde[300];     /* einzufuegender Eintrag              */
    unsigned char sav[300];     /* MOVE: alter Eintrag                 */
    unsigned char big[2048 + 320];  /* Dnode beim Teilen               */
    char          nm[IFS_NAMELEN];  /* letzter Pfadteil (split_path)   */
    unsigned      nml;
};
static struct st st_tab[NSLOT];
static struct st *S;
static unsigned nc_gen = 1;             /* Stand der gemerkten Suchen     */
static unsigned char nc_err;            /* Lesefehler: nicht merken       */
static unsigned dmasel;
static unsigned clock_;
/* Gemerkte Suchen wie in fat.c (dn_slot): Name bis 14 Zeichen in einem
   Verzeichnis -> Eintrag, fnode 0 = gibt es nicht. Gilt bis zum naechsten
   Schreiben (nc_gen in wr, mount) */
#define NC_N 64
#define NC_L 14
static struct nc {
    struct st *vol;
    unsigned gen;
    unsigned long dir, fnode, size, mtime, dno;
    unsigned off;
    unsigned char l, nlen, attr, flags;
    char n[NC_L], name[NC_L];
} nc_tab[NC_N];
static void nc_change(void)
{
    unsigned i;
    if (++nc_gen == 0)                          /* Zaehler einmal herum  */
        for (nc_gen = 1, i = 0; i < NC_N; i++)
            nc_tab[i].vol = 0;
}
static unsigned short g_date, g_time;   /* to_fat (keine Adressen auf SS) */

static unsigned char __far *dma(void) { return MK_FP(dmasel, 0); }

static unsigned long le32(const unsigned char *p)
{
    return (p[0] | ((unsigned)p[1] << 8)) |
           ((unsigned long)(p[2] | ((unsigned)p[3] << 8)) << 16);
}

static unsigned le16(const unsigned char *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}

/* Sektor (relativ zur Partition) in den DMA-Puffer - Schlafpunkt */
static int rd(unsigned long sec)
{
    struct st *me = S;
    unsigned long lba = me->start + sec;
    int r;
    if (sec >= me->nsec && me->nsec)
        return -1;
    r = devhlp(DH_BLKREAD, (unsigned)(lba >> 16), me->dev, (unsigned)lba) ? -1 : 0;
    if (r)
        nc_err = 1;                     /* "gibt es nicht" nicht merken  */
    S = me;
    return r;
}

/* wie rd, dazu bis k weitere Sektoren voraus (BX oben) */
static int rd_n(unsigned long sec, unsigned k)
{
    struct st *me = S;
    unsigned long lba = me->start + sec;
    int r;
    if (sec >= me->nsec && me->nsec)
        return -1;
    r = devhlp(DH_BLKREAD, (unsigned)(lba >> 16), me->dev | (k << 8), (unsigned)lba) ? -1 : 0;
    if (r)
        nc_err = 1;
    S = me;
    return r;
}

/* Sektor nach p (nahe, im Platz) */
static int rd_to(unsigned long sec, unsigned char *p)
{
    if (rd(sec))
        return -1;
    far_cpy(p, dma(), 512);
    return 0;
}

static int rd_dnode(unsigned long sec)
{
    unsigned i;
    if (S->dn_sec == sec && sec)
        return 0;
    S->dn_sec = 0;
    if (sec & 3)
        return -1;
    for (i = 0; i < 4; i++)
        if (rd_to(sec + i, S->dn + i * 512))
            return -1;
    if (le32(S->dn) != DNODE_MAGIC || le32(S->dn + 16) != sec)
        return -1;
    S->dn_sec = sec;
    return 0;
}

static int rd_fnode(unsigned long sec)
{
    if (rd_to(sec, S->fn) || le32(S->fn) != FNODE_MAGIC)
        return -1;
    return 0;
}

/* ---- Namen --------------------------------------------------------------- */
static unsigned char upc(unsigned char c)
{
    if (c < 128 || c == 255)
        return c >= 'a' && c <= 'z' ? (unsigned char)(c - 32) : c;
    return S->up[c - 128];
}

/* a (Laenge la) mit b (lb) vergleichen, ohne Gross/Klein */
static int cmpn(const unsigned char *a, unsigned la, const unsigned char *b, unsigned lb)
{
    unsigned i, l = la < lb ? la : lb;
    unsigned char x, y;
    for (i = 0; i < l; i++) {
        if (a[i] == b[i])
            continue;
        x = upc(a[i]);
        y = upc(b[i]);
        if (x != y)
            return x < y ? -1 : 1;
    }
    return la < lb ? -1 : la > lb ? 1 : 0;
}

static int dos_char(unsigned char c)
{
    return c > ' ' && c != '"' && c != '*' && c != '+' && c != ',' && c != '/' &&
           c != ':' && c != ';' && c != '<' && c != '=' && c != '>' && c != '?' &&
           c != '[' && c != '\\' && c != ']' && c != '|' && c != '.';
}

/* Name 8.3-tauglich (ohne Ruecksicht auf Gross/Klein)? */
static int is83(const unsigned char *n, unsigned l)
{
    unsigned i, b = 0, e = 0, dot = 0;
    for (i = 0; i < l; i++) {
        if (n[i] == '.') {
            if (dot++ || !b)
                return 0;
            continue;
        }
        if (!dos_char(n[i]))
            return 0;
        if (dot)
            e++;
        else
            b++;
    }
    return b && b <= 8 && e <= 3 && !(dot && !e);
}

/* Kurzname fuer Eintrag (n, l) nach out (13 Byte): "" = Name ist 8.3 und
   gross; 8.3 mit Kleinbuchstaben -> gross; sonst XXX~HHHH.EEE */
static void make_alias(const unsigned char *n, unsigned l, char *out)
{
    unsigned i, k = 0, h = 0, ld = l, lower = 0;
    static const char hx[] = "0123456789ABCDEF";
    if (is83(n, l)) {
        for (i = 0; i < l; i++) {
            if (upc(n[i]) != n[i])
                lower = 1;
            out[i] = (char)upc(n[i]);
        }
        out[lower ? l : 0] = 0;
        return;
    }
    for (i = 0; i < l; i++) {
        h = (h << 5) + h + upc(n[i]);   /* h * 33 + c                    */
        if (n[i] == '.')
            ld = i;
    }
    for (i = 0; i < ld && k < 3; i++)
        if (dos_char(n[i]))
            out[k++] = (char)upc(n[i]);
    if (!k)
        out[k++] = '_';
    out[k++] = '~';
    for (i = 4; i--; )
        out[k++] = hx[(h >> (i * 4)) & 15];
    if (ld < l) {
        unsigned e = 0;
        for (i = ld + 1; i < l && e < 3; i++)
            if (dos_char(n[i])) {
                if (!e)
                    out[k++] = '.';
                out[k++] = (char)upc(n[i]);
                e++;
            }
    }
    out[k] = 0;
}

/* ---- Zeit: Sekunden seit 1970 (Ortszeit) <-> FAT-Datum/-Zeit ----------- */
/* 32 / 16 Bit mit DIV: Ergebnis unten, Rest oben. Das Ergebnis muss in
   16 Bit passen (Bit fuer Bit kostete jede Zeitangabe auf dem 286 ~1 ms) */
unsigned long div16(unsigned long a, unsigned b);
#pragma aux div16 = "div bx" parm [dx ax] [bx] value [dx ax] modify exact [dx ax];

static const unsigned char mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

static void to_fat(unsigned long t, unsigned short *date, unsigned short *time)
{
    unsigned long q, rem;
    unsigned days, r2;
    unsigned y = 1970, m = 0, yl, ml, h, mi;
    q = div16(t >> 7, 675);                     /* 86400 = 128 * 675     */
    days = (unsigned)q;
    rem = ((q >> 16) << 7) | ((unsigned)t & 127);
    for (;;) {
        yl = SCHALT(y) ? 366 : 365;
        if (days < yl)
            break;
        days -= yl;
        y++;
    }
    for (;;) {
        ml = mdays[m] + (m == 1 && SCHALT(y));
        if (days < ml)
            break;
        days -= ml;
        m++;
    }
    q = div16(rem, 3600);
    h = (unsigned)q;
    r2 = (unsigned)(q >> 16);
    mi = r2 / 60;
    if (y < 1980) {
        *date = (1 << 5) | 1;
        *time = 0;
        return;
    }
    *date = (unsigned short)(((y - 1980) << 9) | ((m + 1) << 5) | (days + 1));
    *time = (unsigned short)((h << 11) | (mi << 5) | ((r2 % 60) >> 1));
}

/* ---- Einhaengen -------------------------------------------------------- */
static int mount(void)
{
    unsigned k, off;
    unsigned long cpd, cps;

    nc_change();
    S->ok = 0;
    S->nfree_ok = 0;
    S->dn_sec = 0;
    S->bm_sec = 0;
    S->bd_sec = 0;
    S->bm_dirty = 0;
    S->rd_dir = 0;
    S->nsec = 0;
    if (rd_to(16, S->fn) || le32(S->fn) != SB_MAGIC)
        return -1;
    S->root = le32(S->fn + 12);
    S->nsec = le32(S->fn + 16);
    S->bmpdir = le32(S->fn + 24);
    S->dbstart = le32(S->fn + 52);
    S->dbend = le32(S->fn + 56);
    S->dbbmp = le32(S->fn + 60);
    if (rd_to(17, S->fn) || le32(S->fn) != SP_MAGIC)
        return -1;
    S->dirty = (unsigned char)(S->fn[8] & 1);
    cpd = le32(S->fn + 32);
    for (k = 0; k < 128; k++)           /* Vorgabe: Codepage 437         */
        S->up[k] = (unsigned char)(k + 128);
    S->up[0x81 - 128] = 0x9A; S->up[0x84 - 128] = 0x8E; S->up[0x94 - 128] = 0x99;
    S->up[0x82 - 128] = 0x90; S->up[0x86 - 128] = 0x8F; S->up[0x87 - 128] = 0x80;
    S->up[0x91 - 128] = 0x92; S->up[0xA4 - 128] = 0xA5;
    if (le32(S->fn + 36) && cpd && rd_to(cpd, S->fn) == 0 && le32(S->fn) == CPD_MAGIC &&
        le32(S->fn + 4)) {
        cps = le32(S->fn + 16 + 8);
        k = le16(S->fn + 16 + 12);
        if (k < 3 && rd_to(cps, S->fn) == 0 && le32(S->fn) == CPT_MAGIC &&
            (off = le16(S->fn + 20 + 2 * k)) <= 0x178)
            for (k = 0; k < 128; k++)
                S->up[k] = S->fn[off + 6 + k];
    }
    if (rd_to(0, S->fn))
        return -1;
    for (k = 0; k < 11; k++)
        S->label[k] = (char)S->fn[43 + k];
    while (k && S->label[k - 1] == ' ')
        k--;
    S->label[k] = 0;
    S->serial = le32(S->fn + 39);
    if (rd_fnode(S->root) || !(le16(S->fn + 54) & 0x100))
        return -1;
    S->ok = 1;
    return 0;
}

/* ---- Verzeichnisse ----------------------------------------------------- */
/* Fnode eines Verzeichnisses -> Wurzel-Dnode, 0 = Fehler */
static unsigned long dir_dnode(unsigned long fno)
{
    if (rd_fnode(fno) || !(le16(S->fn + 54) & 0x100))
        return 0;
    return le32(S->fn + 64 + 8);
}

static void take(unsigned char *de, unsigned long dno, unsigned off)
{
    unsigned l = de[DE_NLEN], i;
    for (i = 0; i < l; i++)
        S->ent.name[i] = (char)de[DE_NAME + i];
    S->ent.name[l] = 0;
    S->ent.nlen = (unsigned char)l;
    S->ent.attr = de[DE_ATTR];
    S->ent.flags = de[DE_FLAGS];
    S->ent.fnode = le32(de + DE_FNODE);
    S->ent.size = le32(de + DE_SIZE);
    S->ent.mtime = le32(de + DE_MTIME);
    S->ent.dno = dno;
    S->ent.off = off;
}

/* Name (n, l) im Verzeichnis mit Fnode dir suchen -> 0 = gefunden (ent) */
static int find(unsigned long dir, const unsigned char *n, unsigned l)
{
    unsigned long dno = dir_dnode(dir);
    unsigned off, ff, depth = 0;
    unsigned char *de;
    int c;

    while (dno && depth++ < 32) {
        if (rd_dnode(dno))
            return -1;
        ff = (unsigned)le32(S->dn + 4);
        if (ff > 2048)
            return -1;
        for (off = 20; off < ff; off += le16(de + DE_LEN)) {
            de = S->dn + off;
            if (le16(de) < 32 || off + le16(de) > ff)
                return -1;
            if (de[DE_FLAGS] & DEF_LAST)
                c = -1;
            else if (de[DE_FLAGS] & DEF_FIRST)
                continue;
            else
                c = cmpn(n, l, de + DE_NAME, de[DE_NLEN]);
            if (c == 0) {
                take(de, dno, off);
                return 0;
            }
            if (c < 0)
                break;
        }
        if (off >= ff || !(de[DE_FLAGS] & DEF_DOWN))
            return -1;
        dno = le32(de + le16(de) - 4);
    }
    return -1;
}

/* Verzeichnis in Baumreihenfolge: naechster Eintrag nach ent -> 0, -1 Ende */
static int next_ent(void)
{
    unsigned char *de;
    unsigned ff;
    for (;;) {
        if (S->rd_sp < 0)
            return -1;
        if (rd_dnode(S->rd_stk[S->rd_sp].dno))
            return -1;
        ff = (unsigned)le32(S->dn + 4);
        if (S->rd_stk[S->rd_sp].off >= ff || ff > 2048)
            return -1;
        de = S->dn + S->rd_stk[S->rd_sp].off;
        if (le16(de) < 32)
            return -1;
        if ((de[DE_FLAGS] & DEF_DOWN) && !S->rd_stk[S->rd_sp].done) {
            S->rd_stk[S->rd_sp].done = 1;
            if (S->rd_sp + 1 >= MAXDEPTH)
                return -1;
            S->rd_sp++;
            S->rd_stk[S->rd_sp].dno = le32(de + le16(de) - 4);
            S->rd_stk[S->rd_sp].off = 20;
            S->rd_stk[S->rd_sp].done = 0;
            continue;
        }
        if (de[DE_FLAGS] & DEF_LAST) {
            S->rd_sp--;
            continue;
        }
        S->rd_stk[S->rd_sp].off += le16(de);
        S->rd_stk[S->rd_sp].done = 0;
        if (de[DE_FLAGS] & DEF_FIRST)
            continue;
        take(de, S->rd_stk[S->rd_sp].dno, S->rd_stk[S->rd_sp].off - le16(de));
        return 0;
    }
}

/* n-ten Eintrag im Verzeichnis dir (Fnode) -> ent */
static int nth(unsigned long dir, unsigned n)
{
    if (S->rd_dir != dir || n < S->rd_n) {
        unsigned long d = dir_dnode(dir);
        if (!d)
            return -1;
        S->rd_dir = dir;
        S->rd_n = 0;
        S->rd_sp = 0;
        S->rd_stk[0].dno = d;
        S->rd_stk[0].off = 20;
        S->rd_stk[0].done = 0;
    }
    while (S->rd_n <= n) {
        if (next_ent()) {
            S->rd_dir = 0;
            return -1;
        }
        S->rd_n++;
    }
    return 0;
}

/* Kurzname im Verzeichnis suchen (alle Eintraege durchgehen) */
static int find_alias(unsigned long dir, const char *want)
{
    unsigned n, i;
    for (n = 0; nth(dir, n) == 0; n++) {
        make_alias((unsigned char *)S->ent.name, S->ent.nlen, S->alias);
        if (!S->alias[0])
            continue;
        for (i = 0; S->alias[i] && S->alias[i] == want[i]; i++)
            ;
        if (!S->alias[i] && !want[i])
            return 0;
    }
    return -1;
}

/* Pfad "\A\B" -> ent (Stamm: ent.fnode = root, Attribut Verzeichnis);
   S->np bekommt mit mode 1 die Namen vom Datentraeger, mit 2 die
   Kurznamen (NAMEPATH) */
/* Verzeichnis dir, Name comp (k Zeichen) -> 0 = gefunden (S->ent) */
static int find_nc(unsigned long dir, unsigned k)
{
    struct nc *e = 0;
    unsigned i, h;
    int rc;
    if (k <= NC_L) {
        for (i = 0, h = (unsigned)dir; i < k; i++)
            h = (h << 1 | h >> 15) + (unsigned char)S->comp[i];
        e = &nc_tab[(h ^ h >> 6) & (NC_N - 1)];
        if (e->vol == S && e->gen == nc_gen && e->dir == dir && e->l == k) {
            for (i = 0; i < k && e->n[i] == S->comp[i]; i++)
                ;
            if (i == k) {
                if (!e->fnode)
                    return -1;
                for (i = 0; i < e->nlen; i++)
                    S->ent.name[i] = e->name[i];
                S->ent.name[i] = 0;
                S->ent.nlen = e->nlen;
                S->ent.attr = e->attr;
                S->ent.flags = e->flags;
                S->ent.fnode = e->fnode;
                S->ent.size = e->size;
                S->ent.mtime = e->mtime;
                S->ent.dno = e->dno;
                S->ent.off = e->off;
                return 0;
            }
        }
    }
    nc_err = 0;
    rc = find(dir, (unsigned char *)S->comp, k);
    if (rc) {
        for (i = h = 0; S->comp[i]; i++)
            if (S->comp[i] == '~')
                h = 1;
        if (h)
            rc = find_alias(dir, S->comp);
    }
    if (!e || nc_err || (!rc && S->ent.nlen > NC_L))
        return rc;
    for (i = 0; i < k; i++)
        e->n[i] = S->comp[i];
    e->l = (unsigned char)k;
    e->vol = S;
    e->gen = nc_gen;
    e->dir = dir;
    e->fnode = 0;
    if (!rc) {
        for (i = 0; i < S->ent.nlen; i++)
            e->name[i] = S->ent.name[i];
        e->nlen = S->ent.nlen;
        e->attr = S->ent.attr;
        e->flags = S->ent.flags;
        e->fnode = S->ent.fnode;
        e->size = S->ent.size;
        e->mtime = S->ent.mtime;
        e->dno = S->ent.dno;
        e->off = S->ent.off;
    }
    return rc;
}

static int walk(const char __far *path, int mode)
{
    unsigned long dir = S->root;
    unsigned i, k, p;

    S->ent.fnode = S->root;
    S->ent.attr = ATTR_DIR;
    S->ent.size = 0;
    S->ent.mtime = 0;
    S->ent.name[0] = 0;
    S->ent.nlen = 0;
    S->parent = S->root;
    S->np[0] = '\\';
    S->np[1] = 0;
    for (i = 0; path[i] == '\\'; i++)
        ;
    while (path[i]) {
        if (!(S->ent.attr & ATTR_DIR))
            return -1;
        for (k = 0; path[i] && path[i] != '\\' && k < IFS_NAMELEN - 1; i++)
            S->comp[k++] = path[i];
        S->comp[k] = 0;
        while (path[i] == '\\')
            i++;
        dir = S->ent.fnode;
        if (find_nc(dir, k))
            return -1;
        S->parent = dir;
        if (mode) {
            const char *nm = S->ent.name;
            if (mode == 2) {
                make_alias((unsigned char *)S->ent.name, S->ent.nlen, S->alias);
                if (S->alias[0])
                    nm = S->alias;
            }
            for (p = 0; S->np[p]; p++)
                ;
            if (p > 1)
                S->np[p++] = '\\';
            for (k = 0; nm[k] && p < IFS_PATHLEN - 1; k++)
                S->np[p++] = nm[k];
            S->np[p] = 0;
        }
    }
    return 0;
}

/* ---- Dateien lesen ------------------------------------------------------ */
/* Dateisektor fs der Datei mit Fnode fno -> Plattensektor; merkt den
   Bereich in f (fsdata Anfang auf der Platte, cache_pos Dateisektor,
   cache_clus Laenge) */
static unsigned long bmap(struct ifs_file __far *f, unsigned long fs)
{
    unsigned char *h, *e;
    unsigned i, n, depth = 0;
    unsigned long a, fsec, len;

    /* fsdata gehoert mit IFS_F_TIME dem Kernel (Datum/Uhrzeit, 5701h) */
    if (f->cache_clus && !(f->flags & IFS_F_TIME) && fs >= f->cache_pos &&
        fs - f->cache_pos < f->cache_clus) {
        S->got = f->cache_clus - (fs - f->cache_pos);
        return f->fsdata + (fs - f->cache_pos);
    }
    if (rd_fnode(f->first))
        return 0;
    h = S->fn + 56;
    e = S->fn + 64;
    for (;;) {
        n = h[5];
        if (h[0] & 0x80) {              /* innerer Knoten: Anodes        */
            for (i = 0; i < n && le32(e + 8 * i) <= fs; i++)
                ;
            if (i == n || ++depth > 8)
                return 0;
            a = le32(e + 8 * i + 4);
            if (rd_to(a, S->an) || le32(S->an) != ANODE_MAGIC)
                return 0;
            h = S->an + 12;
            e = S->an + 20;
            continue;
        }
        for (i = 0; i < n; i++) {
            fsec = le32(e + 12 * i);
            len = le32(e + 12 * i + 4);
            if (fs >= fsec && fs - fsec < len) {
                S->got = fsec + len - fs;       /* Rest des Bereichs     */
                if (f->flags & IFS_F_TIME)
                    return le32(e + 12 * i + 8) + (fs - fsec);
                f->cache_pos = fsec;
                f->cache_clus = len;
                f->fsdata = le32(e + 12 * i + 8);
                return f->fsdata + (fs - fsec);
            }
        }
        return 0;
    }
}

static void do_read(struct ifs_req __far *r)
{
    unsigned long pos = r->pos, sec;
    unsigned done = 0, o, n, k, m;

    if (pos >= r->f.size) {
        r->result = 0;
        r->status = 0;
        return;
    }
    while (done < r->len && pos < r->f.size) {
        sec = bmap(&r->f, pos >> 9);
        if (!sec)
            return;
        k = 0;                          /* so weit der Bereich reicht    */
        if (!((unsigned)(pos >> 9) & 3) || !done) {
            m = (unsigned)((r->len - done + ((unsigned)pos & 511) + 511) >> 9);
            if (m > 64)                 /* der Kernel nimmt, was Treiber */
                m = 64;                 /* und Speicher hergeben (6.10)  */
            if (r->n > m) {             /* der Reihe nach: voraus lesen  */
                m = r->n;
                if (((r->f.size - pos + 511) >> 9) < m)
                    m = (unsigned)((r->f.size - pos + 511) >> 9);
            }
            if (S->got < m)
                m = (unsigned)S->got;
            if (m)
                k = m - 1;
        }
        if (rd_n(sec, k))
            return;
        o = (unsigned)pos & 511;
        n = 512 - o;
        if (n > r->len - done)
            n = r->len - done;
        if ((unsigned long)n > r->f.size - pos)
            n = (unsigned)(r->f.size - pos);
        far_cpy(MK_FP(r->sel, r->off + done), dma() + o, n);
        done += n;
        pos += n;
    }
    r->result = done;
    r->status = 0;
}

/* ---- freier Platz -------------------------------------------------- */
static const unsigned char nbits[16] = { 0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4 };

/* freie Sektoren zaehlen (Bitmaps aller 8-MB-Baender, 1 = frei) */
static int count_free(void)
{
    unsigned long band, nb, bm, sec, base;
    unsigned __far *w;
    unsigned i, k, v, sum;
    unsigned char b;

    nb = (S->nsec + 0x3FFF) >> 14;
    S->nfree = 0;
    for (band = 0; band < nb; band++) {
        if (rd_to(S->bmpdir + (band >> 7), S->an))
            return -1;
        bm = le32(S->an + ((unsigned)band & 127) * 4);
        base = band << 14;
        for (i = 0; i < 4; i++) {
            /* die Bitmap eines ungeraden Bands und die des naechsten
               liegen nebeneinander: acht Sektoren auf einmal            */
            if (i ? rd(bm + i) : rd_n(bm, (band & 1) && band + 1 < nb ? 7 : 3))
                return -1;
            sec = base + ((unsigned long)i << 12);
            if (sec + 4096 <= S->nsec) {        /* ganzer Sektor: Worte,  */
                w = (unsigned __far *)dma();    /* fast alle 0 oder FFFFh */
                for (k = sum = 0; k < 256; k++) {
                    v = w[k];
                    if (v == 0xFFFF)
                        sum += 16;
                    else if (v)
                        sum += nbits[v & 15] + nbits[(v >> 4) & 15] +
                               nbits[(v >> 8) & 15] + nbits[v >> 12];
                }
                S->nfree += sum;
                continue;
            }
            for (k = 0; k < 512; k++) {
                sec = base + ((unsigned long)(i * 512 + k) << 3);
                if (sec >= S->nsec)
                    break;
                b = dma()[k];
                if (S->nsec - sec < 8)
                    b &= (unsigned char)((1 << (unsigned)(S->nsec - sec)) - 1);
                S->nfree += nbits[b & 15] + nbits[b >> 4];
            }
        }
    }
    S->nfree_ok = 1;
    return 0;
}

/* ==== Schreiben (Stufe 2, docs/HPFS-NTFS.md) ============================
 * Alles wird sofort geschrieben (Bitmaps am Ende jedes Auftrags, bm_flush);
 * nach jedem Auftrag ist das Dateisystem stimmig. Belegung: Bitmaps je
 * 8-MB-Band (1 = frei), Dnodes zuerst aus dem Verzeichnisband. Dnode-Baum:
 * Einfuegen mit Teilen (Mitte wandert nach oben), Loeschen mit Vorgaenger/
 * Nachfolger aus dem Blatt; ein leeres Blatt wird aufgeloest, der Trenner
 * daruber neu eingefuegt (Baum kann danach ungleich tief sein - wie bei
 * OS/2 und Linux erlaubt). Bereiche einer Datei: bis 8 im Fnode, dann ein
 * Anode-Ebene (bis 12 Anodes zu 40 Bereichen). */

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void mmove(unsigned char *d, const unsigned char *s, unsigned n)
{
    if (d < s)
        while (n--)
            *d++ = *s++;
    else
        while (n--)
            d[n] = s[n];
}

static void mset0(unsigned char *d, unsigned n)
{
    while (n--)
        *d++ = 0;
}

/* DMA-Puffer auf Sektor sec - Schlafpunkt */
static int wr(unsigned long sec)
{
    struct st *me = S;
    unsigned long lba = me->start + sec;
    int r;
    nc_change();
    if (sec >= me->nsec)
        r = -1;
    else
        r = devhlp(DH_BLKWRITE, (unsigned)(lba >> 16), me->dev, (unsigned)lba) ? -1 : 0;
    S = me;
    if (r)
        me->err = 1;
    return r;
}

static void dma_zero(void)
{
    unsigned char __far *p = dma();
    unsigned i;
    for (i = 0; i < 512; i++)
        p[i] = 0;
}

static int wr_from(unsigned long sec, const unsigned char *p)
{
    far_cpy(dma(), p, 512);
    return wr(sec);
}

static int wr_dnode(unsigned long sec)
{
    unsigned i;
    S->dn_sec = 0;                      /* scheitert es, steht dort anderes */
    for (i = 0; i < 4; i++)
        if (wr_from(sec + i, S->dn + i * 512))
            return -1;
    S->dn_sec = sec;
    return 0;
}

/* ---- Zeit ------------------------------------------------------------- */
static unsigned long mul16(unsigned long a, unsigned b)
{
    unsigned long r = 0;
    while (b) {
        if (b & 1)
            r += a;
        a <<= 1;
        b >>= 1;
    }
    return r;
}

/* FAT-Datum << 16 | Uhrzeit -> Sekunden seit 1970 */
static unsigned long from_fat(unsigned long ft)
{
    unsigned date = (unsigned)(ft >> 16), tm = (unsigned)ft;
    unsigned y = 1980 + (date >> 9), m = (date >> 5) & 15, d = date & 31, k;
    unsigned long days = 0;
    if (!date)
        return 0;
    if (m < 1 || m > 12)
        m = 1;
    if (!d)
        d = 1;
    for (k = 1970; k < y; k++)
        days += SCHALT(k) ? 366 : 365;
    for (k = 0; k + 1 < m; k++)
        days += mdays[k] + (k == 1 && SCHALT(y));
    days += d - 1;
    return (mul16(days, 43200) << 1) + mul16(tm >> 11, 3600) +
           ((tm >> 5) & 63) * 60U + (tm & 31) * 2U;
}

/* ---- Bitmaps ------------------------------------------------------------ */
static int bm_flush(void)
{
    if (!S->bm_dirty)
        return 0;
    S->bm_dirty = 0;
    return wr_from(S->bm_sec, S->bm);
}

static int bm_load(unsigned long sec)
{
    if (S->bm_sec == sec)
        return 0;
    if (bm_flush())
        return -1;
    S->bm_sec = 0;
    if (rd_to(sec, S->bm))
        return -1;
    S->bm_sec = sec;
    return 0;
}

/* Bitmap-Byte fuer Sektor x (Maske in S->bmask), 0 = Fehler */
static unsigned char *bit_at(unsigned long x)
{
    unsigned long s;
    unsigned b = ((unsigned)(x >> 16) << 2) | ((unsigned)x >> 14);
    if (x >= S->nsec)
        return 0;
    if (S->bd_sec != S->bmpdir + (b >> 7)) {
        S->bd_sec = 0;
        if (rd_to(S->bmpdir + (b >> 7), S->bd))
            return 0;
        S->bd_sec = S->bmpdir + (b >> 7);
    }
    s = le32(S->bd + ((unsigned)b & 127) * 4) + (((unsigned)x >> 12) & 3);
    if (bm_load(s))
        return 0;
    S->bmask = (unsigned char)(1 << ((unsigned)x & 7));
    return S->bm + (((unsigned)x >> 3) & 511);
}

static int set_range(unsigned long x, unsigned long n, int fr)
{
    unsigned char *p;
    unsigned long i;
    for (i = 0; i < n; i++) {
        p = bit_at(x + i);
        if (!p)
            return -1;
        if (fr)
            *p |= S->bmask;
        else
            *p &= (unsigned char)~S->bmask;
        S->bm_dirty = 1;
    }
    if (S->nfree_ok) {
        if (fr)
            S->nfree += n;
        else
            S->nfree -= n;
    }
    return 0;
}

#define free_run(x, n) set_range(x, n, 1)

/* freien Bereich suchen, ab hint (dann von vorn): bis want Sektoren, mind.
   need am Stueck, Anfang durch align teilbar -> Anfang (0 = voll),
   Laenge in S->got; der Bereich ist danach belegt */
static unsigned long alloc_run(unsigned long hint, unsigned long want, unsigned align,
                               unsigned long need)
{
    unsigned long x, n = S->nsec, len, seen = 0;
    unsigned char *p;
    if (hint >= n)
        hint = 0;
    x = hint;
    while (seen < n + 8) {
        if (x >= n)
            x = 0;
        p = bit_at(x);
        if (!p)
            return 0;
        if (!(x & 7) && *p == 0) {      /* ganze Bytes im geladenen      */
            unsigned k = ((unsigned)x >> 3) & 511;  /* Sektor ueberspringen */
            unsigned c = 0;
            while (k < 512 && S->bm[k] == 0)
                k++, c++;
            x += (unsigned)(c << 3);
            seen += (unsigned)(c << 3);
            continue;
        }
        if ((*p & S->bmask) && !((unsigned)x & (align - 1))) {
            for (len = 1; len < want && x + len < n; len++) {
                p = bit_at(x + len);
                if (!p)
                    return 0;
                if (!(*p & S->bmask))
                    break;
            }
            if (len >= need) {
                if (set_range(x, len, 0))
                    return 0;
                S->got = len;
                return x;
            }
            x += len;
            seen += len;
            continue;
        }
        x++;
        seen++;
    }
    return 0;
}

/* Dnode (4 Sektoren): zuerst aus dem Verzeichnisband */
static unsigned long alloc_dnode(unsigned long hint)
{
    unsigned long nd = 0, i;
    unsigned char *p;
    if (S->dbend > S->dbstart && S->dbbmp)
        nd = (S->dbend - S->dbstart + 1) >> 2;
    for (i = 0; i < nd; i++) {
        if (bm_load(S->dbbmp + (i >> 12)))
            return 0;
        p = S->bm + (((unsigned)i >> 3) & 511);
        if (!(i & 7) && *p == 0 && i + 8 <= nd) {
            i += 7;
            continue;
        }
        if (*p & (1 << ((unsigned)i & 7))) {
            *p &= (unsigned char)~(1 << ((unsigned)i & 7));
            S->bm_dirty = 1;
            return S->dbstart + (i << 2);
        }
    }
    return alloc_run(hint, 4, 4, 4);
}

static int free_dnode(unsigned long d)
{
    unsigned long i;
    if (S->dn_sec == d)
        S->dn_sec = 0;
    if (d >= S->dbstart && d <= S->dbend && S->dbbmp) {
        i = (d - S->dbstart) >> 2;
        if (bm_load(S->dbbmp + (i >> 12)))
            return -1;
        S->bm[((unsigned)i >> 3) & 511] |= (unsigned char)(1 << ((unsigned)i & 7));
        S->bm_dirty = 1;
        return 0;
    }
    return free_run(d, 4);
}

/* ---- Bereiche einer Datei --------------------------------------------- */
/* Ende der Belegung (Fnode in fn): al_n Dateisektoren, al_end Sektor hinter
   dem letzten Bereich (0 = keiner), al_depth/an_sec: letzter Anode */
static int last_ext(void)
{
    unsigned char *h = S->fn + 56, *e = S->fn + 64;
    unsigned n;
    S->al_n = 0;
    S->al_end = 0;
    S->al_depth = 0;
    for (;;) {
        n = h[5];
        if (!n)
            return 0;
        if (h[0] & 0x80) {
            if (++S->al_depth > 8)
                return -1;
            S->an_sec = le32(e + 8 * (n - 1) + 4);
            if (rd_to(S->an_sec, S->an) || le32(S->an) != ANODE_MAGIC)
                return -1;
            h = S->an + 12;
            e = S->an + 20;
            continue;
        }
        e += 12 * (n - 1);
        S->al_n = le32(e) + le32(e + 4);
        S->al_end = le32(e + 8) + le32(e + 4);
        return 0;
    }
}

static void leaf_put(unsigned char *h, unsigned char *e, unsigned n, unsigned cap,
                     unsigned long fs, unsigned long len, unsigned long disk)
{
    e += 12 * n;
    put32(e, fs);
    put32(e + 4, len);
    put32(e + 8, disk);
    h[5] = (unsigned char)(n + 1);
    h[4] = (unsigned char)(cap - n - 1);
    put16(h + 6, 8 + 12 * (n + 1));
}

/* Ende des letzten Bereichs im Blatt (h, e) == (fs, disk)? -> verlaengern */
static int leaf_grow(unsigned char *h, unsigned char *e, unsigned long fs,
                     unsigned long len, unsigned long disk)
{
    unsigned n = h[5];
    if (!n)
        return 0;
    e += 12 * (n - 1);
    if (le32(e) + le32(e + 4) != fs || le32(e + 8) + le32(e + 4) != disk)
        return 0;
    put32(e + 4, le32(e + 4) + len);
    return 1;
}

static void anode_new(unsigned long a, unsigned long fno)
{
    mset0(S->an, 512);
    put32(S->an, ANODE_MAGIC);
    put32(S->an + 4, a);
    put32(S->an + 8, fno);
    S->an[12] = 0x20;                   /* Elternteil ist ein Fnode      */
    S->an[16] = 40;
    put16(S->an + 18, 8);
}

/* Bereich anhaengen (fn geladen, last_ext gelaufen); Fnode schreibt der
   Aufrufer, Anodes werden hier geschrieben */
static int add_ext(unsigned long fno, unsigned long fs, unsigned long len, unsigned long disk)
{
    unsigned char *h = S->fn + 56;
    unsigned n = h[5];
    unsigned long a;
    if (!(h[0] & 0x80)) {
        if (leaf_grow(h, S->fn + 64, fs, len, disk))
            return 0;
        if (n < 8) {
            leaf_put(h, S->fn + 64, n, 8, fs, len, disk);
            return 0;
        }
        a = alloc_run(fno, 1, 1, 1);    /* acht Bereiche in einen Anode */
        if (!a)
            return IFS_FULL;
        anode_new(a, fno);
        mmove(S->an + 20, S->fn + 64, 96);
        S->an[16] = 32;
        S->an[17] = 8;
        put16(S->an + 18, 8 + 96);
        leaf_put(S->an + 12, S->an + 20, 8, 40, fs, len, disk);
        if (wr_from(a, S->an))
            return IFS_ERR;
        mset0(S->fn + 56, 8 + 96);
        S->fn[56] = 0x80;
        S->fn[60] = 11;
        S->fn[61] = 1;
        put16(S->fn + 62, 8 + 8);
        put32(S->fn + 64, 0xFFFFFFFFUL);
        put32(S->fn + 68, a);
        S->al_depth = 1;
        S->an_sec = a;
        return 0;
    }
    if (S->al_depth != 1 || (S->an[12] & 0x80))
        return IFS_FULL;                /* tiefere Baeume: nur lesen     */
    h = S->an + 12;
    if (leaf_grow(h, S->an + 20, fs, len, disk) ||
        (h[5] < 40 && (leaf_put(h, S->an + 20, h[5], 40, fs, len, disk), 1)))
        return wr_from(S->an_sec, S->an) ? IFS_ERR : 0;
    n = S->fn[61];
    if (n >= 12)
        return IFS_FULL;
    a = alloc_run(S->an_sec, 1, 1, 1);
    if (!a)
        return IFS_FULL;
    anode_new(a, fno);
    leaf_put(S->an + 12, S->an + 20, 0, 40, fs, len, disk);
    if (wr_from(a, S->an))
        return IFS_ERR;
    S->an_sec = a;
    put32(S->fn + 64 + 8 * (n - 1), fs);    /* bisher letzter: bis fs    */
    put32(S->fn + 64 + 8 * n, 0xFFFFFFFFUL);
    put32(S->fn + 64 + 8 * n + 4, a);
    S->fn[61] = (unsigned char)(n + 1);
    S->fn[60] = (unsigned char)(12 - n - 1);
    put16(S->fn + 62, 8 + 8 * (n + 1));
    return 0;
}

/* Baum unter Knoten sec (Fnode isf = 1 oder Anode) auf keep Dateisektoren
   kuerzen und Ueberzaehliges freigeben; schneidet nur hinten ab, daher
   reicht ein Puffer je Art (der Knoten wird nach jedem Schritt neu gelesen) */
static int cut(unsigned long sec, int isf, unsigned long keep, int depth)
{
    unsigned char *p = isf ? S->fn : S->an, *h, *e;
    unsigned n, eo = isf ? 64 : 20;
    unsigned long fs, ln, dk, lo;

    if (depth > 8)
        return -1;
    for (;;) {
        if (rd_to(sec, p) || le32(p) != (isf ? FNODE_MAGIC : ANODE_MAGIC))
            return -1;
        h = p + (isf ? 56 : 12);
        n = h[5];
        if (!n)
            return 0;
        if (h[0] & 0x80) {
            e = p + eo + 8 * (n - 1);
            lo = n > 1 ? le32(e - 8) : 0;
            dk = le32(e + 4);
            if (lo < keep)
                return cut(dk, 0, keep, depth + 1);
            if (cut(dk, 0, 0, depth + 1) || free_run(dk, 1))
                return -1;
            if (rd_to(sec, p))
                return -1;
            n--;
            if (n) {
                put32(p + eo + 8 * (n - 1), 0xFFFFFFFFUL);
                h[4]++;
                h[5] = (unsigned char)n;
                put16(h + 6, 8 + 8 * n);
            } else {
                h[0] &= 0x7F;           /* leer: wieder ein Blatt         */
                h[4] = (unsigned char)(isf ? 8 : 40);
                h[5] = 0;
                put16(h + 6, 8);
            }
            mset0(p + eo + 8 * n, 8);
        } else {
            e = p + eo + 12 * (n - 1);
            fs = le32(e);
            ln = le32(e + 4);
            dk = le32(e + 8);
            if (fs + ln <= keep)
                return 0;
            if (fs < keep) {
                if (free_run(dk + (keep - fs), fs + ln - keep))
                    return -1;
                put32(e + 4, keep - fs);
            } else {
                if (free_run(dk, ln))
                    return -1;
                mset0(e, 12);
                h[4]++;
                h[5] = (unsigned char)(n - 1);
                put16(h + 6, 8 + 12 * (n - 1));
            }
        }
        if (wr_from(sec, p))
            return -1;
    }
}

/* EAs ausserhalb des Fnodes (Ordner von OS/2 haben sie auch: Symbole der
   Workplace Shell) und den Fnode selbst freigeben */
static int free_ea(unsigned long fno)
{
    unsigned long es, el;
    if (rd_fnode(fno))
        return -1;
    el = le32(S->fn + 44);
    es = le32(S->fn + 48);
    if (el && es) {
        if (S->fn[54] & 2) {            /* EAs ueber einen Anode         */
            if (cut(es, 0, 0, 1) == 0)
                free_run(es, 1);
        } else
            free_run(es, (el + 511) >> 9);
    }
    return free_run(fno, 1);
}

/* Datei: Bereiche, EAs, Fnode */
static int free_fnode(unsigned long fno)
{
    return cut(fno, 1, 0, 0) || free_ea(fno) ? -1 : 0;
}

/* Fnode anlegen (Puffer fn) */
static void fnode_new(unsigned long up, const char *name, unsigned l, int dir)
{
    unsigned k;
    mset0(S->fn, 512);
    put32(S->fn, FNODE_MAGIC);
    S->fn[12] = (unsigned char)l;
    for (k = 0; k < l && k < 15; k++)
        S->fn[13 + k] = (unsigned char)name[k];
    put32(S->fn + 28, up);
    S->fn[60] = 8;                      /* leeres Blatt                  */
    put16(S->fn + 62, 8);
    if (dir) {
        put16(S->fn + 54, 0x100);
        S->fn[60] = 7;
        S->fn[61] = 1;
        put16(S->fn + 62, 8 + 12);
        put32(S->fn + 64, 0xFFFFFFFFUL);
    }
    put16(S->fn + 184, 0xC4);           /* ea_offs: EAs im Fnode ab C4h  */
}

/* ---- Verzeichniseintraege ----------------------------------------------- */
/* Eintrag nach d: Laenge */
static unsigned mk_de(unsigned char *d, const unsigned char *name, unsigned l,
                      unsigned char flags, unsigned char attr, unsigned long fno,
                      unsigned long t, unsigned long size)
{
    unsigned len = (31 + l + 3) & ~3, k;
    mset0(d, len);
    put16(d, len);
    d[DE_FLAGS] = flags;
    d[DE_ATTR] = attr;
    put32(d + DE_FNODE, fno);
    put32(d + DE_MTIME, t);
    put32(d + DE_SIZE, size);
    put32(d + DE_ATIME, t);
    put32(d + DE_CTIME, t);
    d[DE_NLEN] = (unsigned char)l;
    for (k = 0; k < l; k++)
        d[DE_NAME + k] = name[k];
    if (!(flags & (DEF_FIRST | DEF_LAST)) && !is83(name, l))
        d[DE_ATTR] |= 0x40;             /* kein 8.3-Name                 */
    return len;
}

static unsigned mk_end(unsigned char *d, unsigned long down)
{
    static const unsigned char ff = 0xFF;
    unsigned l = mk_de(d, &ff, 1, DEF_LAST, 0, 0, 0, 0);
    if (down) {
        put16(d, l + 4);
        d[DE_FLAGS] |= DEF_DOWN;
        put32(d + l, down);
        l += 4;
    }
    mset0(d + DE_MTIME, 16);
    return l;
}

/* Weg zum Namen (n, l) im Verzeichnis dir: pstk[0..pdep]; 1 = gefunden
   (pstk[pdep] zeigt auf den Eintrag), 0 = nicht da (Einfuegestelle im
   Blatt), -1 Fehler */
static int descend(unsigned long dir, const unsigned char *n, unsigned l)
{
    unsigned long dno = dir_dnode(dir);
    unsigned off, ff, k = 0, dl;
    unsigned char *de;
    int c;

    if (!dno)
        return -1;
    for (;;) {
        if (k >= MAXDEPTH || rd_dnode(dno))
            return -1;
        ff = (unsigned)le32(S->dn + 4);
        if (ff > 2048 || ff < 52)
            return -1;
        for (off = 20; ; off += dl) {
            if (off + 32 > ff)
                return -1;
            de = S->dn + off;
            dl = le16(de);
            if (dl < 32 || off + dl > ff)
                return -1;
            if (de[DE_FLAGS] & DEF_LAST)
                c = -1;
            else if (de[DE_FLAGS] & DEF_FIRST)
                c = 1;
            else
                c = cmpn(n, l, de + DE_NAME, de[DE_NLEN]);
            if (c <= 0)
                break;
        }
        S->pstk[k].dno = dno;
        S->pstk[k].off = off;
        S->pdep = k;
        if (c == 0)
            return 1;
        if (!(de[DE_FLAGS] & DEF_DOWN))
            return 0;
        dno = le32(de + dl - 4);
        k++;
    }
}

/* "up" eines Dnodes setzen (kein Stamm mehr) */
static int set_up(unsigned long d, unsigned long up)
{
    if (S->dn_sec == d)
        S->dn_sec = 0;
    if (rd_to(d, S->sb) || le32(S->sb) != DNODE_MAGIC)
        return -1;
    put32(S->sb + 12, up);
    S->sb[8] = 0;
    return wr_from(d, S->sb);
}

/* Fnode des Verzeichnisses: neuer Wurzel-Dnode */
static int set_root(unsigned long r)
{
    if (rd_fnode(S->curdir))
        return -1;
    put32(S->fn + 64 + 8, r);
    return wr_from(S->curdir, S->fn);
}

/* Eintrag mit elen Byte an pstk[k]: Dnodes fuer alle Teilungen bis zur
   Wurzel vorher belegen. Ging der Platz erst mitten im Teilen aus, hing die
   linke Haelfte an keinem Zeiger mehr, ihre Dateien waren verschwunden.
   Der Rest wird am Ende des Auftrags frei (rsv_free). Zerstoert dn */
static int reserve(int k, unsigned elen)
{
    unsigned long x;
    unsigned n = 0;
    for (;; k--) {
        if (rd_dnode(S->pstk[k].dno))
            return IFS_ERR;
        if ((unsigned)le32(S->dn + 4) + elen <= 2048)
            break;
        n++;
        if (!k) {
            n++;                        /* neue Wurzel                   */
            break;
        }
        elen = 296;                     /* laengster Trenner mit Zeiger  */
    }
    while (S->nrsv < n) {
        x = alloc_dnode(S->pstk[0].dno);
        if (!x)
            return IFS_FULL;
        S->rsv[S->nrsv++] = x;
    }
    return 0;
}

static void rsv_free(void)
{
    while (S->nrsv)
        free_dnode(S->rsv[--S->nrsv]);
}

/* Eintrag tde (Laenge elen) an pstk[k] einfuegen; volle Dnodes teilen */
static int ins_at(int k, unsigned elen)
{
    unsigned long dno, L, R, up, md;
    unsigned off, ff, t, p, l, q;
    unsigned char *b = S->big, *dn = S->dn;

    S->rd_dir = 0;
    for (;;) {
        dno = S->pstk[k].dno;
        off = S->pstk[k].off;
        if (rd_dnode(dno))
            return IFS_ERR;
        ff = (unsigned)le32(dn + 4);
        if (ff + elen <= 2048) {
            mmove(dn + off + elen, dn + off, ff - off);
            mmove(dn + off, S->tde, elen);
            put32(dn + 4, ff + elen);
            return wr_dnode(dno) ? IFS_ERR : 0;
        }
        if (!S->nrsv) {
            int e = reserve(k, elen);
            if (e)
                return e;
            if (rd_dnode(dno))
                return IFS_ERR;
        }
        /* teilen: alle Eintraege mit dem neuen in big */
        t = ff - 20 + elen;
        mmove(b, dn + 20, off - 20);
        mmove(b + off - 20, S->tde, elen);
        mmove(b + off - 20 + elen, dn + off, ff - off);
        for (p = 0; ; p += l) {
            l = le16(b + p);
            if (l < 32 || p + l >= t || (b[p + DE_FLAGS] & DEF_LAST))
                return IFS_ERR;
            if (p + l > t / 2 && !(b[p + DE_FLAGS] & DEF_FIRST))
                break;
        }
        if (S->nrsv < (k ? 1 : 2))
            return IFS_ERR;
        L = S->rsv[--S->nrsv];
        R = k ? 0 : S->rsv[--S->nrsv];
        up = k ? S->pstk[k - 1].dno : R;
        md = (b[p + DE_FLAGS] & DEF_DOWN) ? le32(b + p + l - 4) : 0;
        /* linke Haelfte -> neuer Dnode L */
        mset0(dn, 2048);
        put32(dn, DNODE_MAGIC);
        put32(dn + 12, up);
        put32(dn + 16, L);
        mmove(dn + 20, b, p);
        q = 20 + p;
        q += mk_end(dn + q, md);
        put32(dn + 4, q);
        if (wr_dnode(L))
            return IFS_ERR;
        /* rechte Haelfte bleibt in dno */
        mset0(dn, 2048);
        put32(dn, DNODE_MAGIC);
        put32(dn + 12, up);
        put32(dn + 16, dno);
        mmove(dn + 20, b + p + l, t - p - l);
        put32(dn + 4, 20 + t - p - l);
        if (wr_dnode(dno))
            return IFS_ERR;
        /* Kinder der linken Haelfte zeigen jetzt auf L */
        if (md) {
            for (q = 0; q < p; q += le16(b + q))
                if (set_up(le32(b + q + le16(b + q) - 4), L))
                    return IFS_ERR;
            if (set_up(md, L))
                return IFS_ERR;
        }
        /* Trenner mit Zeiger auf L nach oben */
        mmove(S->tde, b + p, l);
        if (md)
            elen = l;
        else {
            elen = l + 4;
            put16(S->tde, elen);
            S->tde[DE_FLAGS] |= DEF_DOWN;
        }
        put32(S->tde + elen - 4, L);
        if (k == 0) {                   /* neue Wurzel                   */
            mset0(dn, 2048);
            put32(dn, DNODE_MAGIC);
            dn[8] = 1;
            put32(dn + 12, S->curdir);
            put32(dn + 16, R);
            mmove(dn + 20, S->tde, elen);
            q = 20 + elen;
            q += mk_end(dn + q, dno);
            put32(dn + 4, q);
            if (wr_dnode(R) || set_root(R))
                return IFS_ERR;
            return 0;
        }
        k--;
    }
}

/* Dnode Q hat nur noch den Schlusseintrag (mit Zeiger auf C): C ruckt an
   seine Stelle */
static int collapse(unsigned long Q)
{
    unsigned long C, G;
    unsigned q, ff, l;
    unsigned char *dn = S->dn;
    if (rd_dnode(Q))
        return -1;
    l = le16(dn + 20);
    if (!(dn[20 + DE_FLAGS] & DEF_LAST) || !(dn[20 + DE_FLAGS] & DEF_DOWN))
        return -1;
    C = le32(dn + 20 + l - 4);
    G = le32(dn + 12);
    if (dn[8] & 1) {                    /* Q war die Wurzel              */
        if (rd_to(C, S->sb))
            return -1;
        S->sb[8] = 1;
        put32(S->sb + 12, S->curdir);
        if (wr_from(C, S->sb) || set_root(C))
            return -1;
    } else {
        if (rd_dnode(G))
            return -1;
        ff = (unsigned)le32(dn + 4);
        for (q = 20; q < ff; q += l) {
            l = le16(dn + q);
            if (l < 32)
                return -1;
            if ((dn[q + DE_FLAGS] & DEF_DOWN) && le32(dn + q + l - 4) == Q)
                break;
        }
        if (q >= ff)
            return -1;
        put32(dn + q + l - 4, C);
        if (wr_dnode(G) || set_up(C, G))
            return -1;
    }
    return free_dnode(Q);
}

/* Blatt L ist leer (nur Schlusseintrag): aus dem Baum nehmen, den Trenner
   daruber herausloesen und neu einfuegen */
static int fix_empty(unsigned long L)
{
    unsigned long Q, A;
    unsigned q, prev = 0, ff, l;
    unsigned char *dn = S->dn;
    int k;

    if (rd_to(L, S->sb))
        return IFS_ERR;
    Q = le32(S->sb + 12);
    if (rd_dnode(Q))
        return IFS_ERR;
    ff = (unsigned)le32(dn + 4);
    for (q = 20; q < ff; q += l) {
        l = le16(dn + q);
        if (l < 32)
            return IFS_ERR;
        if ((dn[q + DE_FLAGS] & DEF_DOWN) && le32(dn + q + l - 4) == L)
            break;
        if (dn[q + DE_FLAGS] & DEF_LAST)
            return IFS_ERR;
        prev = q;
    }
    if (q >= ff)
        return IFS_ERR;
    if (!(dn[q + DE_FLAGS] & DEF_LAST)) {
        mmove(S->tde, dn + q, l - 4);
        mmove(dn + q, dn + q + l, ff - q - l);
        ff -= l;
    } else {
        if (q == 20)
            return IFS_ERR;
        l = le16(dn + prev);
        A = le32(dn + prev + l - 4);
        mmove(S->tde, dn + prev, l - 4);
        mmove(dn + prev, dn + prev + l, ff - prev - l);
        ff -= l;
        put32(dn + prev + le16(dn + prev) - 4, A);
    }
    put16(S->tde, l - 4);
    S->tde[DE_FLAGS] &= (unsigned char)~DEF_DOWN;
    mset0(dn + ff, 2048 - ff);
    put32(dn + 4, ff);
    if (wr_dnode(Q) || free_dnode(L))
        return IFS_ERR;
    if ((dn[20 + DE_FLAGS] & DEF_LAST) && collapse(Q))
        return IFS_ERR;
    k = descend(S->curdir, S->tde + DE_NAME, S->tde[DE_NLEN]);
    if (k != 0)
        return IFS_ERR;
    return ins_at(S->pdep, le16(S->tde));
}

/* Eintrag pstk[pdep] (descend == 1) aus dem Verzeichnis curdir nehmen */
static int del_at(void)
{
    int k = S->pdep, i;
    unsigned off = S->pstk[k].off, l, ff, q, po, pl, ff0;
    unsigned long dno = S->pstk[k].dno, child, d;
    unsigned char *dn = S->dn;

    S->rd_dir = 0;
    if (rd_dnode(dno))
        return IFS_ERR;
    l = le16(dn + off);
    ff = (unsigned)le32(dn + 4);
    if (!(dn[off + DE_FLAGS] & DEF_DOWN)) {
        mmove(dn + off, dn + off + l, ff - off - l);
        ff -= l;
        mset0(dn + ff, l);
        put32(dn + 4, ff);
        if (wr_dnode(dno))
            return IFS_ERR;
        if (k && (dn[20 + DE_FLAGS] & DEF_LAST))
            return fix_empty(dno);
        return 0;
    }
    ff0 = ff;
    /* innerer Knoten: Vorgaenger (rechts unten links) an seine Stelle */
    child = le32(dn + off + l - 4);
    d = child;
    for (i = 0; ; i++) {
        if (i > MAXDEPTH || rd_dnode(d))
            return IFS_ERR;
        ff = (unsigned)le32(dn + 4);
        for (q = 20, po = 0; q < ff && !(dn[q + DE_FLAGS] & DEF_LAST); q += le16(dn + q)) {
            if (le16(dn + q) < 32)
                return IFS_ERR;
            po = q;
        }
        if (q >= ff)
            return IFS_ERR;
        if (dn[q + DE_FLAGS] & DEF_DOWN) {
            d = le32(dn + q + le16(dn + q) - 4);
            continue;
        }
        break;
    }
    if (!po || (dn[po + DE_FLAGS] & DEF_FIRST)) {
        /* nur "^A^A" links: Nachfolger (links unten im rechten Nachbarn) */
        if (rd_dnode(dno))
            return IFS_ERR;
        q = off + l;
        if (!(dn[q + DE_FLAGS] & DEF_DOWN))
            return IFS_ERR;
        d = le32(dn + q + le16(dn + q) - 4);
        for (i = 0; ; i++) {
            if (i > MAXDEPTH || rd_dnode(d))
                return IFS_ERR;
            if (!(dn[20 + DE_FLAGS] & DEF_DOWN))
                break;
            d = le32(dn + 20 + le16(dn + 20) - 4);
        }
        po = 20;
        if (dn[20 + DE_FLAGS] & (DEF_LAST | DEF_FIRST))
            return IFS_ERR;
        ff = (unsigned)le32(dn + 4);
    }
    pl = le16(dn + po);
    if (ff0 - l + pl + 4 > 2048) {      /* teilt sich: Platz vorher holen */
        i = reserve(k, pl + 4 - l);
        if (i)
            return i;
        if (rd_dnode(d))
            return IFS_ERR;
    }
    mmove(S->tde, dn + po, pl);
    mmove(dn + po, dn + po + pl, ff - po - pl);
    ff -= pl;
    mset0(dn + ff, pl);
    put32(dn + 4, ff);
    if (wr_dnode(d))
        return IFS_ERR;
    q = (dn[20 + DE_FLAGS] & DEF_LAST) != 0;    /* Blatt jetzt leer      */
    put16(S->tde, pl + 4);
    S->tde[DE_FLAGS] |= DEF_DOWN;
    put32(S->tde + pl, child);
    /* alten Eintrag ersetzen (Knoten kann sich dabei teilen) */
    if (rd_dnode(dno))
        return IFS_ERR;
    ff = (unsigned)le32(dn + 4);
    mmove(dn + off, dn + off + l, ff - off - l);
    ff -= l;
    mset0(dn + ff, l);
    put32(dn + 4, ff);
    if (ins_at(k, pl + 4))
        return IFS_ERR;
    return q ? fix_empty(d) : 0;
}

/* Eintrag der Datei mit Fnode fno im Verzeichnis dir suchen (ent);
   der Fnode kennt die ersten 15 Zeichen des Namens */
static int find_fno(unsigned long dir, unsigned long fno)
{
    unsigned long dno;
    unsigned pl, k, off, ff, dl, n;
    unsigned char *de;
    int c, sp = -1;

    if (rd_fnode(fno))
        return -1;
    pl = S->fn[12] < 15 ? S->fn[12] : 15;
    for (k = 0; k < pl; k++)
        S->comp[k] = (char)S->fn[13 + k];
    S->rd_dir = 0;
    dno = dir_dnode(dir);
    while (dno) {
        if (++sp >= MAXDEPTH || rd_dnode(dno))
            return -1;
        ff = (unsigned)le32(S->dn + 4);
        for (off = 20; ; off += dl) {
            de = S->dn + off;
            dl = le16(de);
            if (dl < 32 || off + dl > ff)
                return -1;
            if (de[DE_FLAGS] & DEF_LAST)
                c = -1;
            else if (de[DE_FLAGS] & DEF_FIRST)
                c = 1;
            else
                c = cmpn((unsigned char *)S->comp, pl, de + DE_NAME, de[DE_NLEN]);
            if (c <= 0)
                break;
        }
        S->rd_stk[sp].dno = dno;
        S->rd_stk[sp].off = off;
        S->rd_stk[sp].done = 1;
        if (!(de[DE_FLAGS] & DEF_DOWN)) {
            S->rd_stk[sp].done = 0;
            break;
        }
        dno = le32(de + dl - 4);
    }
    S->rd_sp = sp;
    for (n = 0; n < 20000 && next_ent() == 0; n++) {
        if (S->ent.fnode == fno)
            return 0;
        if (cmpn((unsigned char *)S->comp, pl, (unsigned char *)S->ent.name,
                 S->ent.nlen < pl ? S->ent.nlen : pl))
            break;
    }
    /* Rueckfall: alles durchgehen */
    for (n = 0; nth(dir, n) == 0; n++)
        if (S->ent.fnode == fno)
            return 0;
    return -1;
}

/* Pfad -> Verzeichnis (curdir) und letzter Teil (nm, nml) */
static int split_path(const char __far *path, const char __far *orig)
{
    unsigned i, last = 0, k;
    unsigned char c;
    for (i = 0; path[i]; i++)
        if (path[i] == '\\')
            last = i + 1;
    for (k = 0; path[last + k]; k++) {
        c = (unsigned char)path[last + k];
        if (k >= 254 || c < ' ' || c == '"' || c == '*' || c == '/' || c == ':' ||
            c == '<' || c == '>' || c == '?' || c == '|')
            return -1;
        S->nm[k] = (char)c;
    }
    S->nm[k] = 0;
    S->nml = k;
    /* Originalschreibung vom Kernel, wenn sie zum Pfad passt */
    for (i = 0; i < k && orig[i] && upc((unsigned char)orig[i]) == upc((unsigned char)S->nm[i]); i++)
        ;
    if (i == k && !orig[i])
        for (i = 0; i < k; i++)
            S->nm[i] = orig[i];
    while (k && S->nm[k - 1] == '.')
        k--;
    if (!k || S->nm[S->nml - 1] == ' ')
        return -1;
    for (i = 0; i + 1 < last && i < sizeof(S->big) - 1; i++)
        S->big[i] = (unsigned char)path[i];
    S->big[i] = 0;
    if (walk((char __far *)S->big, 0) || !(S->ent.attr & ATTR_DIR))
        return -1;
    S->curdir = S->ent.fnode;
    return 0;
}

/* Eintrag (pstk[pdep]) mit neuer Groesse/Zeit/Attribut schreiben */
static int de_update(unsigned long size, unsigned long t, int attr)
{
    unsigned char *de;
    if (rd_dnode(S->pstk[S->pdep].dno))
        return -1;
    de = S->dn + S->pstk[S->pdep].off;
    if (size != 0xFFFFFFFFUL)
        put32(de + DE_SIZE, size);
    if (t)
        put32(de + DE_MTIME, t);
    if (attr >= 0)
        de[DE_ATTR] = (unsigned char)((de[DE_ATTR] & 0x50) | (attr & 0x27));
    return wr_dnode(S->pstk[S->pdep].dno);
}

/* gefundenen Eintrag (find_fno/next_ent: ent.dno, ent.off) als pstk */
static void ent_pos(void)
{
    S->pdep = 0;
    S->pstk[0].dno = S->ent.dno;
    S->pstk[0].off = S->ent.off;
}

/* Platz fuer die naechsten want Sektoren einer Datei (last_ext gelaufen).
   Wachsen mehrere Dateien zugleich, nehmen sie sich gegenseitig den Platz
   dahinter weg: jedes Schreiben wurde ein eigener Bereich, und nach 480
   (12 Anodes zu 40) hiess es "voll" (24.12.2026, COPY neben drei XCOPY).
   Hat eine Datei schon mehr als acht Bereiche und ist der Sektor hinter
   ihr belegt, geht es darum BIG_GAP weiter, wo mindestens BIG_RUN frei
   sind; dort ist sie erst einmal allein. */
#define BIG_GAP     1024
#define BIG_RUN     256
static unsigned long alloc_more(unsigned long fno, unsigned long want)
{
    unsigned long x, n;
    unsigned char *p;
    if (S->al_end && S->al_depth) {
        if (S->nobig)
            S->nobig--;                 /* neulich nichts gefunden       */
        else if ((p = bit_at(S->al_end)) == 0 || !(*p & S->bmask)) {
            n = want > BIG_RUN ? want : BIG_RUN;
            x = alloc_run(S->al_end + BIG_GAP, n, 1, BIG_RUN);
            if (x) {
                if (S->got > want) {
                    if (free_run(x + want, S->got - want))
                        return 0;
                    S->got = want;
                }
                return x;
            }
            S->nobig = 100;
        }
    }
    return alloc_run(S->al_end ? S->al_end : fno + 1, want, 1, 1);
}

static void do_write(struct ifs_req __far *r)
{
    unsigned long pos = r->pos, end, need, x, sec, lim, got;
    unsigned done = 0, o, n;
    int e = 0;

    r->result = (unsigned short)IFS_ERR;
    if (!(r->f.flags & IFS_F_WRITE) || pos > r->f.size)
        return;
    if (!r->len) {
        r->result = 0;
        r->status = 0;
        return;
    }
    end = pos + r->len;
    need = (end + 511) >> 9;
    if (rd_fnode(r->f.first) || last_ext())
        return;
    if (need > S->al_n) {
        while (S->al_n < need) {
            x = alloc_more(r->f.first, need - S->al_n);
            if (!x) {
                e = IFS_FULL;
                break;
            }
            got = S->got;               /* add_ext kann fuer einen Anode */
            e = add_ext(r->f.first, S->al_n, got, x);   /* S->got aendern */
            if (e) {
                free_run(x, got);
                break;
            }
            S->al_n += got;
            S->al_end = x + got;
        }
        r->f.cache_clus = 0;
        if (wr_from(r->f.first, S->fn))
            return;
    }
    lim = S->al_n << 9;
    if (end > lim)
        end = lim;
    while (pos < end) {
        sec = bmap(&r->f, pos >> 9);
        if (!sec)
            break;
        o = (unsigned)pos & 511;
        n = 512 - o;
        if ((unsigned long)n > end - pos)
            n = (unsigned)(end - pos);
        if (o || n < 512) {
            if ((pos & ~511UL) < r->f.size) {
                if (rd(sec))
                    break;
            } else
                dma_zero();
        }
        far_cpy(dma() + o, MK_FP(r->sel, r->off + done), n);
        if (wr(sec))
            break;
        done += n;
        pos += n;
    }
    if (pos > r->f.size) {
        if (rd_fnode(r->f.first))
            return;
        put32(S->fn + 160, pos);
        if (wr_from(r->f.first, S->fn))
            return;
        r->f.size = pos;
        r->f.flags |= IFS_F_DIRTY;
    }
    if (done) {
        r->result = done;
        r->status = 0;
    } else if (e)
        r->result = (unsigned short)e;
}

static int do_create(struct ifs_req __far *r)
{
    unsigned long fno;
    unsigned l;
    unsigned char a;
    int k;

    if (split_path(r->path, r->de.name))
        return IFS_ERR;
    k = descend(S->curdir, (unsigned char *)S->nm, S->nml);
    if (k == 0) {                       /* Kurzname einer langen Datei?  */
        for (l = 0; l < S->nml && S->nm[l] != '~'; l++)
            ;
        if (l < S->nml && find_alias(S->curdir, S->nm) == 0)
            k = descend(S->curdir, (unsigned char *)S->ent.name, S->ent.nlen);
    }
    if (k < 0)
        return IFS_ERR;
    if (k == 1) {                       /* vorhanden: auf 0 kuerzen      */
        a = S->dn[S->pstk[S->pdep].off + DE_ATTR];
        if (a & (ATTR_DIR | ATTR_RO | ATTR_SYSTEM | ATTR_HIDDEN))
            return IFS_DENIED;
        fno = le32(S->dn + S->pstk[S->pdep].off + DE_FNODE);
        if (cut(fno, 1, 0, 0) || rd_fnode(fno))
            return IFS_ERR;
        put32(S->fn + 160, 0);
        if (wr_from(fno, S->fn) || de_update(0, S->now, (a & 0x27) | 0x20))
            return IFS_ERR;
    } else {
        fno = alloc_run(S->curdir, 1, 1, 1);
        if (!fno)
            return IFS_FULL;
        fnode_new(S->curdir, S->nm, S->nml, 0);
        if (wr_from(fno, S->fn))
            return IFS_ERR;
        l = mk_de(S->tde, (unsigned char *)S->nm, S->nml, 0, 0x20, fno, S->now, 0);
        k = ins_at(S->pdep, l);
        if (k) {
            free_run(fno, 1);
            return k;
        }
    }
    r->f.attr = 0x20;
    r->f.first = fno;
    r->f.size = 0;
    r->f.cache_clus = 0;
    r->f.cache_pos = 0;
    r->f.fsdata = 0;
    r->f.dir_clus = S->curdir;
    r->f.dir_idx = 0;
    r->f.flags = IFS_F_WRITE;
    return 0;
}

/* IFSM_PREALLOC: Platz bis r->pos am Stueck belegen, wenn es einen
   passenden freien Lauf gibt (sonst nichts - do_write belegt wie immer) */
static int do_prealloc(struct ifs_req __far *r)
{
    unsigned long need = (r->pos + 511) >> 9, x, got;
    if (!(r->f.flags & IFS_F_WRITE) || rd_fnode(r->f.first) || last_ext())
        return IFS_ERR;
    if (need <= S->al_n)
        return 0;
    x = alloc_run(S->al_end ? S->al_end : r->f.first + 1, need - S->al_n, 1, need - S->al_n);
    if (!x)
        return 0;
    got = S->got;
    if (add_ext(r->f.first, S->al_n, got, x)) {
        free_run(x, got);
        return 0;
    }
    r->f.cache_clus = 0;
    return wr_from(r->f.first, S->fn) ? IFS_ERR : 0;
}

static int do_close(struct ifs_req __far *r)
{
    unsigned char fl = r->f.flags;
    unsigned long t = 0;
    int a = -1;

    if (!(fl & (IFS_F_DIRTY | IFS_F_TIME | IFS_F_ATTR)))
        return 0;
    if (find_fno(r->f.dir_clus, r->f.first))
        return IFS_ERR;
    ent_pos();
    if (fl & IFS_F_DIRTY) {
        t = S->now;
        a = (S->ent.attr & 0x27) | 0x20;
    }
    if (fl & IFS_F_TIME)
        t = from_fat(r->f.fsdata);
    if (fl & IFS_F_ATTR)
        a = r->f.attr & 0x27;
    if (de_update((fl & IFS_F_DIRTY) ? r->f.size : 0xFFFFFFFFUL, t, a))
        return IFS_ERR;
    r->f.flags &= (unsigned char)~(IFS_F_DIRTY | IFS_F_TIME | IFS_F_ATTR);
    return 0;
}

static int do_truncate(struct ifs_req __far *r)
{
    unsigned long keep = (r->pos + 511) >> 9;
    if (!(r->f.flags & IFS_F_WRITE) || r->pos > r->f.size)
        return IFS_ERR;
    if (cut(r->f.first, 1, keep, 0) || rd_fnode(r->f.first))
        return IFS_ERR;
    put32(S->fn + 160, r->pos);
    if (wr_from(r->f.first, S->fn))
        return IFS_ERR;
    r->f.size = r->pos;
    r->f.flags |= IFS_F_DIRTY;
    r->f.cache_clus = 0;
    return 0;
}

static int do_remove(const char __far *path)
{
    unsigned long fno;
    int k;
    if (walk(path, 0) || S->ent.fnode == S->root || (S->ent.attr & ATTR_DIR))
        return IFS_ERR;
    if (S->ent.attr & ATTR_RO)
        return IFS_DENIED;
    fno = S->ent.fnode;
    S->curdir = S->parent;
    if (descend(S->curdir, (unsigned char *)S->ent.name, S->ent.nlen) != 1)
        return IFS_ERR;
    k = del_at();
    if (k)
        return k;
    return free_fnode(fno) ? IFS_ERR : 0;
}

static int do_mkdir(struct ifs_req __far *r, const char __far *path)
{
    static const unsigned char dd[2] = { 1, 1 };
    unsigned long fno, d;
    unsigned q;
    int k;

    if (split_path(path, r->de.name))
        return IFS_ERR;
    k = descend(S->curdir, (unsigned char *)S->nm, S->nml);
    if (k)
        return k > 0 ? IFS_EXIST : IFS_ERR;
    fno = alloc_run(S->dbstart > 16 ? S->dbstart - 16 : S->curdir, 1, 1, 1);
    if (!fno)
        return IFS_FULL;
    d = alloc_dnode(fno);
    if (!d) {
        free_run(fno, 1);
        return IFS_FULL;
    }
    mset0(S->dn, 2048);
    put32(S->dn, DNODE_MAGIC);
    S->dn[8] = 1;
    put32(S->dn + 12, fno);
    put32(S->dn + 16, d);
    q = 20 + mk_de(S->dn + 20, dd, 2, DEF_FIRST, ATTR_DIR, fno, S->now, 0);
    q += mk_end(S->dn + q, 0);
    put32(S->dn + 4, q);
    if (wr_dnode(d))
        return IFS_ERR;
    fnode_new(S->curdir, S->nm, S->nml, 1);
    put32(S->fn + 64 + 8, d);
    if (wr_from(fno, S->fn))
        return IFS_ERR;
    q = mk_de(S->tde, (unsigned char *)S->nm, S->nml, 0, ATTR_DIR, fno, S->now, 0);
    k = ins_at(S->pdep, q);
    if (k == IFS_FULL) {
        free_dnode(d);
        free_run(fno, 1);
    }
    return k;
}

static int do_rmdir(const char __far *path)
{
    unsigned long fno, d;
    unsigned l;
    int k;
    unsigned char *dn = S->dn;

    if (walk(path, 0) || S->ent.fnode == S->root || !(S->ent.attr & ATTR_DIR))
        return IFS_ERR;
    fno = S->ent.fnode;
    S->curdir = S->parent;
    d = dir_dnode(fno);
    if (!d || rd_dnode(d))
        return IFS_ERR;
    l = le16(dn + 20);
    if (!(dn[20 + DE_FLAGS] & DEF_FIRST) || (dn[20 + DE_FLAGS] & DEF_DOWN) ||
        !(dn[20 + l + DE_FLAGS] & DEF_LAST) || (dn[20 + l + DE_FLAGS] & DEF_DOWN))
        return IFS_DENIED;              /* nicht leer                    */
    if (descend(S->curdir, (unsigned char *)S->ent.name, S->ent.nlen) != 1)
        return IFS_ERR;
    k = del_at();
    if (k)
        return k;
    if (free_dnode(d) || free_ea(fno))
        return IFS_ERR;
    return 0;
}

static int do_move(struct ifs_req __far *r)
{
    unsigned long fno, sdir, ddir, up;
    unsigned l, k2;
    int k;
    unsigned char *s = S->sav;

    if (walk(r->path, 0) || S->ent.fnode == S->root)
        return IFS_ERR;
    fno = S->ent.fnode;
    sdir = S->parent;
    if (rd_dnode(S->ent.dno))
        return IFS_ERR;
    l = le16(S->dn + S->ent.off);
    if (l > sizeof(S->sav))
        return IFS_ERR;
    mmove(s, S->dn + S->ent.off, l);
    if (split_path(r->path2, r->de.name))
        return IFS_ERR;
    ddir = S->curdir;
    if (s[DE_ATTR] & ATTR_DIR)          /* nicht in sich selbst          */
        for (up = ddir, k2 = 0; up != S->root; k2++) {
            if (up == fno || k2 > 64)
                return IFS_DENIED;
            if (rd_fnode(up))
                return IFS_ERR;
            up = le32(S->fn + 28);
        }
    k = descend(ddir, (unsigned char *)S->nm, S->nml);
    if (k < 0)
        return IFS_ERR;
    if (k == 1 && le32(S->dn + S->pstk[S->pdep].off + DE_FNODE) != fno)
        return IFS_EXIST;
    S->curdir = sdir;
    if (descend(sdir, s + DE_NAME, s[DE_NLEN]) != 1)
        return IFS_ERR;
    k = del_at();
    if (k)
        return k;
    S->curdir = ddir;
    l = mk_de(S->tde, (unsigned char *)S->nm, S->nml, 0, s[DE_ATTR] & 0x37, fno,
              le32(s + DE_MTIME), le32(s + DE_SIZE));
    mmove(S->tde + DE_ATIME, s + DE_ATIME, 14);     /* atime..Codepage   */
    if (descend(ddir, (unsigned char *)S->nm, S->nml) != 0)
        return IFS_ERR;
    k = ins_at(S->pdep, l);
    if (k) {                            /* kein Platz: Eintrag zurueck   */
        rsv_free();
        l = le16(s);
        if (s[DE_FLAGS] & DEF_DOWN) {
            l -= 4;
            put16(s, l);
            s[DE_FLAGS] &= (unsigned char)~DEF_DOWN;
        }
        mmove(S->tde, s, l);
        S->curdir = sdir;
        if (k == IFS_FULL && descend(sdir, s + DE_NAME, s[DE_NLEN]) == 0)
            ins_at(S->pdep, l);
        return k;
    }
    if (rd_fnode(fno))
        return IFS_ERR;
    mset0(S->fn + 12, 16);
    S->fn[12] = (unsigned char)S->nml;
    for (l = 0; l < S->nml && l < 15; l++)
        S->fn[13 + l] = (unsigned char)S->nm[l];
    put32(S->fn + 28, ddir);
    return wr_from(fno, S->fn) ? IFS_ERR : 0;
}

static int do_setinfo(struct ifs_req __far *r)
{
    if (walk(r->path, 0) || S->ent.fnode == S->root)
        return IFS_ERR;
    S->curdir = S->parent;
    if (descend(S->curdir, (unsigned char *)S->ent.name, S->ent.nlen) != 1)
        return IFS_ERR;
    return de_update(0xFFFFFFFFUL,
                     (r->n & 2) ? from_fat(((unsigned long)r->de.date << 16) | r->de.time) : 0,
                     (r->n & 1) ? r->f.attr : -1) ? IFS_ERR : 0;
}

static int do_label(struct ifs_req __far *r)
{
    unsigned k;
    unsigned char c;
    if (rd_to(0, S->sb))
        return IFS_ERR;
    for (k = 0; k < 11; k++) {
        c = (unsigned char)r->de.name[k];
        if (!c) {
            for (; k < 11; k++)
                S->sb[43 + k] = ' ';
            break;
        }
        S->sb[43 + k] = upc(c);
    }
    if (wr_from(0, S->sb))
        return IFS_ERR;
    for (k = 0; k < 11; k++)
        S->label[k] = (char)S->sb[43 + k];
    while (k && S->label[k - 1] == ' ')
        k--;
    S->label[k] = 0;
    return 0;
}

static int do_state(unsigned on)
{
    if (rd_to(17, S->sb) || le32(S->sb) != SP_MAGIC)
        return IFS_ERR;
    if (on)
        S->sb[8] |= 1;
    else
        S->sb[8] &= (unsigned char)~1;
    S->dirty = (unsigned char)(S->sb[8] & 1);
    return wr_from(17, S->sb) ? IFS_ERR : 0;
}

static void do_bmap(struct ifs_req __far *r)
{
    unsigned long need = (r->f.size + 511) >> 9, u = 0, s, nl = 0, ln;
    unsigned n = 0, k;
    r->f.cache_clus = 0;
    while (u < need) {
        s = bmap(&r->f, u);
        if (!s)
            return;
        ln = S->got ? S->got : 1;
        if (!n || S->start + s != nl) {
            if (n < r->n) {
                k = r->off + n * 8;
                *(unsigned long __far *)MK_FP(r->sel, k) = u;
                *(unsigned long __far *)MK_FP(r->sel, k + 4) = S->start + s;
            }
            if (n < 0x7FFF)
                n++;
        }
        if (ln > need - u)
            ln = need - u;
        u += ln;
        nl = S->start + s + ln;
    }
    r->result = n;
    r->status = 0;
}

/* ---- Auftraege ------------------------------------------------------ */
static struct st *slot(unsigned dev, unsigned long start)
{
    struct st *best = 0;
    unsigned k;
    for (k = 0; k < NSLOT; k++)
        if (st_tab[k].dev == dev && st_tab[k].start == start) {
            st_tab[k].age = ++clock_;
            return st_tab[k].busy ? 0 : &st_tab[k];
        }
    for (k = 0; k < NSLOT; k++)
        if (!st_tab[k].busy && (!best || st_tab[k].dev == 0xFFFF ||
                                (best->dev != 0xFFFF && st_tab[k].age < best->age)))
            best = &st_tab[k];
    if (best) {
        best->dev = dev;
        best->start = start;
        best->ok = 0;
        best->age = ++clock_;
    }
    return best;
}

static void copy_name(char __far *d, const char *s, unsigned max)
{
    unsigned k;
    for (k = 0; s[k] && k < max - 1; k++)
        d[k] = s[k];
    d[k] = 0;
}

/* schreibende Auftraege -> 0 oder IFS_*; WRITE setzt status selbst */
static int write_cmd(struct ifs_req __far *r)
{
    switch (r->cmd) {
    case IFSM_CREATE:
        return do_create(r);
    case IFSM_WRITE:
        do_write(r);
        return r->status ? (int)r->result : 0;
    case IFSM_CLOSE:
        return do_close(r);
    case IFSM_REMOVE:
        return do_remove(r->path);
    case IFSM_MKDIR:
        return do_mkdir(r, r->path);
    case IFSM_RMDIR:
        return do_rmdir(r->path);
    case IFSM_MOVE:
        return do_move(r);
    case IFSM_SETINFO:
        return do_setinfo(r);
    case IFSM_TRUNCATE:
        return do_truncate(r);
    case IFSM_PREALLOC:
        return do_prealloc(r);
    }
    return IFS_ERR;
}

static void request(void)
{
    struct ifs_req __far *r = IREQ;
    int k;

    r->status = 1;
    if (r->start == 0)                  /* nur Partitionen               */
        return;
    S = slot(r->dev, r->start);
    if (!S)
        return;
    S->busy = 1;
    if (r->cmd == IFSM_PROBE) {
        S->nsec = 0;
        if (mount() == 0) {
            r->result = S->dirty;
            r->status = 0;
        }
        S->busy = 0;
        return;
    }
    if (r->cmd == IFSM_MOUNT && r->n == 1)
        S->ok = 0;                      /* nach CHKDSK/FORMAT neu lesen  */
    if (!S->ok && mount()) {
        S->busy = 0;
        return;
    }
    S->err = 0;
    S->nrsv = 0;
    if (r->cmd >= IFSM_CREATE && r->cmd != IFSM_SPACE && r->cmd != IFSM_BMAP &&
        r->cmd != IFSM_STATE && r->cmd != IFSM_READ) {
        S->now = from_fat(r->ftime);
        k = write_cmd(r);
        rsv_free();
        if (bm_flush() || S->err)
            k = IFS_ERR;
        S->err = 0;
        if (k)
            r->result = (unsigned short)k;
        else if (r->cmd != IFSM_WRITE)
            r->status = 0;
        S->busy = 0;
        return;
    }
    switch (r->cmd) {
    case IFSM_MOUNT:
        r->status = 0;
        break;
    case IFSM_OPEN:
        if (walk(r->path, 0) || (S->ent.attr & ATTR_DIR) || S->ent.fnode == S->root)
            break;
        r->f.attr = (unsigned char)(S->ent.attr & 0x27);
        r->f.first = S->ent.fnode;
        r->f.size = S->ent.size;
        r->f.cache_clus = 0;
        r->f.cache_pos = 0;
        r->f.fsdata = 0;
        r->f.dir_clus = S->parent;
        r->f.dir_idx = 0;
        r->status = 0;
        break;
    case IFSM_READ:
        do_read(r);
        break;
    case IFSM_READDIR:
        if (walk(r->path, 0) || !(S->ent.attr & ATTR_DIR))
            break;
        if (S->ent.fnode != S->root && r->n < 2) {
            /* "." und ".." wie bei FAT (alte Programme erwarten sie) */
            S->ent.name[0] = S->ent.name[1] = '.';
            S->ent.name[r->n + 1] = 0;
            S->ent.nlen = (unsigned char)(r->n + 1);
            S->ent.attr = ATTR_DIR;
        } else if (nth(S->ent.fnode, S->ent.fnode != S->root ? r->n - 2 : r->n))
            break;
        copy_name(r->de.name, S->ent.name, IFS_NAMELEN);
        make_alias((unsigned char *)S->ent.name, S->ent.nlen, S->alias);
        if (S->ent.name[0] == '.' &&
            (S->ent.nlen == 1 || (S->ent.nlen == 2 && S->ent.name[1] == '.')))
            S->alias[0] = 0;            /* "." und "..", nicht ".profile" */
        copy_name(r->de.sname, S->alias, 13);
        r->de.attr = (unsigned char)(S->ent.attr & 0x37);
        r->de.size = (S->ent.attr & ATTR_DIR) ? 0 : S->ent.size;
        to_fat(S->ent.mtime, &g_date, &g_time);
        r->de.date = g_date;
        r->de.time = g_time;
        r->status = 0;
        break;
    case IFSM_ISDIR:
        if (walk(r->path, 0) == 0 && (S->ent.attr & ATTR_DIR))
            r->status = 0;
        break;
    case IFSM_LABEL:
        if (r->n) {
            k = do_label(r);
            if (k)
                r->result = (unsigned short)k;
            else
                r->status = 0;
            break;
        }
        copy_name(r->de.name, S->label, 12);
        r->de.size = S->serial;
        r->status = 0;
        break;
    case IFSM_NAMEPATH:
        if (walk(r->path, r->n ? 2 : 1))
            break;
        copy_name(r->path, S->np, IFS_PATHLEN);
        r->status = 0;
        break;
    case IFSM_STATE:
        if (do_state(r->n) == 0)
            r->status = 0;
        break;
    case IFSM_BMAP:
        do_bmap(r);
        break;
    case IFSM_SPACE:
        if (!S->nfree_ok && count_free())
            break;
        r->f.size = S->nfree >> 1;      /* KB                            */
        r->pos = S->nfree >= 0x800000UL ? 0xFFFFFFFFUL : S->nfree << 9;
        r->status = 0;
        break;
    }
    bm_flush();
    S->busy = 0;
}

void strategy(void)
{
    struct drv_req __far *r = REQ;
    unsigned k;

    if (r->cmd == DRV_INIT) {
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        dmasel = r->buf_sel;
        for (k = 0; k < NSLOT; k++)
            st_tab[k].dev = 0xFFFF;
        r->units = IFS_CLASS_DISK;
        r->status = DRV_OK;
        dputs("  HPFS (High Performance File System) f\x81r Plattenpartitionen\n");
        return;
    }
    request();
}
