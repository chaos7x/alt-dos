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

#define IREQ ((struct ifs_req __far *)MK_FP(req_sel, req_off))

void far_cpy(void __far *dst, const void __far *src, unsigned n);
#pragma aux far_cpy = "push ds" "mov ds,dx" "rep movsb" "pop ds" \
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
};
static struct st st_tab[NSLOT];
static struct st *S;
static unsigned dmasel;
static unsigned clock_;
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
/* 32/32-Bit-Division durch Schieben (kein __U4D) */
static unsigned long dm_rem;            /* Rest von udivmod              */
static unsigned long udivmod(unsigned long a, unsigned long b)
{
    unsigned long q = 0, r = 0;
    int i;
    for (i = 31; i >= 0; i--) {
        r = (r << 1) | ((a >> i) & 1);
        if (r >= b) {
            r -= b;
            q |= 1UL << i;
        }
    }
    dm_rem = r;
    return q;
}

static const unsigned char mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

static void to_fat(unsigned long t, unsigned short *date, unsigned short *time)
{
    unsigned long days, rem, r2;
    unsigned y = 1970, m = 0, yl, ml, h, mi;
    days = udivmod(t, 86400UL);
    rem = dm_rem;
    for (;;) {
        yl = (y & 3) ? 365 : 366;
        if (days < yl)
            break;
        days -= yl;
        y++;
    }
    for (;;) {
        ml = mdays[m] + (m == 1 && !(y & 3));
        if (days < ml)
            break;
        days -= ml;
        m++;
    }
    h = (unsigned)udivmod(rem, 3600);
    r2 = dm_rem;
    mi = (unsigned)r2 / 60;
    if (y < 1980) {
        *date = (1 << 5) | 1;
        *time = 0;
        return;
    }
    *date = (unsigned short)(((y - 1980) << 9) | ((m + 1) << 5) | ((unsigned)days + 1));
    *time = (unsigned short)((h << 11) | (mi << 5) | (((unsigned)r2 % 60) >> 1));
}

/* ---- Einhaengen -------------------------------------------------------- */
static int mount(void)
{
    unsigned k, off;
    unsigned long cpd, cps;

    S->ok = 0;
    S->nfree_ok = 0;
    S->dn_sec = 0;
    S->rd_dir = 0;
    S->nsec = 0;
    if (rd_to(16, S->fn) || le32(S->fn) != SB_MAGIC)
        return -1;
    S->root = le32(S->fn + 12);
    S->nsec = le32(S->fn + 16);
    S->bmpdir = le32(S->fn + 24);
    S->dbstart = le32(S->fn + 44);
    S->dbend = le32(S->fn + 48);
    S->dbbmp = le32(S->fn + 52);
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
static int walk(const char __far *path, int mode)
{
    unsigned long dir = S->root;
    unsigned i, k, p = 0;
    unsigned char c;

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
        if (find(dir, (unsigned char *)S->comp, k)) {
            for (c = 0, p = 0; S->comp[p]; p++)
                if (S->comp[p] == '~')
                    c = 1;
            if (!c || find_alias(dir, S->comp))
                return -1;
        }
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

    if (f->cache_clus && fs >= f->cache_pos && fs - f->cache_pos < f->cache_clus)
        return f->fsdata + (fs - f->cache_pos);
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
    unsigned done = 0, o, n;

    if (pos >= r->f.size) {
        r->result = 0;
        r->status = 0;
        return;
    }
    while (done < r->len && pos < r->f.size) {
        sec = bmap(&r->f, pos >> 9);
        if (!sec || rd(sec))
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
    unsigned i, k;
    unsigned char b;

    nb = (S->nsec + 0x3FFF) >> 14;
    S->nfree = 0;
    for (band = 0; band < nb; band++) {
        if (rd_to(S->bmpdir + (band >> 7), S->an))
            return -1;
        bm = le32(S->an + ((unsigned)band & 127) * 4);
        base = band << 14;
        for (i = 0; i < 4; i++) {
            if (rd(bm + i))
                return -1;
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

static void request(void)
{
    struct ifs_req __far *r = IREQ;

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
    if (!S->ok && mount()) {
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
        if (nth(S->ent.fnode, r->n))
            break;
        copy_name(r->de.name, S->ent.name, IFS_NAMELEN);
        make_alias((unsigned char *)S->ent.name, S->ent.nlen, S->alias);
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
        if (r->n)
            break;                      /* Setzen: Stufe 2               */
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
        r->status = 0;                  /* nur lesend: nichts zu tun     */
        break;
    case IFSM_SPACE:
        if (!S->nfree_ok && count_free())
            break;
        r->f.size = S->nfree >> 1;      /* KB                            */
        r->pos = S->nfree >= 0x800000UL ? 0xFFFFFFFFUL : S->nfree << 9;
        r->status = 0;
        break;
    }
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
