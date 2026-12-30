/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EXFAT.IFS - exFAT fuer AT-DOS 6.6, lesend und schreibend
 *
 * CONFIG.SYS:  IFS=EXFAT.IFS
 *
 * Plattenmodul (IFS_CLASS_DISK): der Kernel bietet ihm jede Partition an,
 * die kein FAT ist (exFAT hat wie HPFS und NTFS den Typ 07h); erkannt
 * wird exFAT am Namen "EXFAT   " im Bootsektor. Nachgebaut nach der
 * Spezifikation, die Microsoft 2019 offengelegt hat ("exFAT file system
 * specification") - eigener Code.
 *
 * Aufbau: FAT mit 32-Bit-Eintraegen, Cluster-Heap, Verzeichnisse aus
 * 32-Byte-Eintraegen; eine Datei ist ein Satz aus File (85h), Stream
 * Extension (C0h: erster Cluster, Laenge, "keine FAT-Kette") und Namen
 * (C1h, je 15 UTF-16-Zeichen). Zeiten stehen schon im FAT-Format. Nur
 * 512-Byte-Sektoren, Dateien bis 4 GB (groessere werden bei 4 GB
 * abgeschnitten), Platz frei aus der Belegungs-Bitmap.
 *
 * Bauschalter (Entscheidung des Nutzers, 11.12.2026): der Schreibteil
 * wird nur mit EXFAT_RW=1 (build.sh -> -DEXFAT_RW) uebersetzt, weil
 * Microsoft-Patente darauf bis 2027/2028 laufen (docs/EXFAT-BOOT.md);
 * ohne den Schalter ist das Modul nur lesend und meldet beim Schreiben
 * "schreibgeschuetzt". Abbilder und Releases enthalten diese Fassung.
 *
 * Schreiben (11.12.2026, fuer USB-Sticks): belegt wird in der Bitmap;
 * eine Datei bleibt "ohne FAT-Kette" (zusammenhaengend), solange der
 * naechste Cluster frei ist, sonst wird die Kette in die FAT geschrieben.
 * Eintragssaetze mit SetChecksum, NameHash ueber die Grossbuchstaben der
 * Standard-Tabelle (xup; andere Tabelle -> nur lesend, ebenso zwei FATs).
 * Verzeichnissektoren, FAT und Bitmap je ein Sektor Cache, am Ende jedes
 * Auftrags zurueckgeschrieben; Groesse, erster Cluster und Zeit der Datei
 * erst beim Schliessen (wie FAT). Laengen jenseits der gueltigen Laenge
 * (ValidDataLength) werden beim ersten Schreiben mit Nullen gefuellt.
 *
 * struct ifs_file: dir_clus = erster Cluster des Verzeichnisses (Bit 31:
 * ohne FAT-Kette), dir_idx = Nummer des 85h-Eintrags darin, fsdata =
 * gueltige Laenge (mit IFS_F_TIME gehoert fsdata dem Kernel), cache_pos
 * Bits 0-23 Lese-Merker, Bit 31 Datei ohne FAT-Kette, Bit 30 gueltige
 * Laenge = Groesse, Bit 29 Satz nicht erreichbar (Verzeichnis > 2 MB).
 *
 * Gebaut mit -zu wie die Treiber: SS ist der Kernelstack, keine Adressen
 * lokaler Variablen weitergeben. Zustand je (Geraet, Startsektor) in
 * einem Platz (NSLOT); S wird nach jedem Plattenzugriff neu gesetzt.
 */
#include "../drivers/drvlib.h"
#include "../include/ifsmod.h"
#define MU_NO_TIME                      /* Zeiten stehen schon im FAT-Format */
#include "modutil.h"

#define IREQ ((struct ifs_req __far *)MK_FP(req_sel, req_off))

#define CL_END    0xFFFFFFF7UL          /* ab hier: schlecht / Ende      */
#define NSLOT     2
#define UPCASE_STD 0xE619D30DUL         /* Pruefsumme der Standard-Tabelle */
#define FL_NOFAT  0x80000000UL          /* cache_pos: Datei ohne FAT-Kette */
#define FL_FULL   0x40000000UL          /* gueltige Laenge = Groesse      */
#define FL_NOWR   0x20000000UL          /* Satz nicht ueber dir_idx       */
#define FL_IDX    0x00FFFFFFUL
#define MAXSET    19                    /* 85h + C0h + 17 x C1h (255 Z.)  */

struct cur {                            /* Stelle in einem Verzeichnis   */
    unsigned long first;                /* erster Cluster, 0 = keins     */
    unsigned long len;                  /* Laenge in Byte (ohne FAT-Kette) */
    unsigned char nofat;
    unsigned long pos;                  /* Eintrag (32 Byte)             */
    unsigned      n;                    /* Nummer des naechsten Satzes   */
    unsigned long cidx, cclus;          /* zuletzt: Cluster Nr. cidx     */
};

struct st {
    unsigned      dev;
    unsigned long start;
    unsigned char busy, ok;
    unsigned      age;
    unsigned long nsec;
    unsigned long fatoff, heap, nclus, root;
    unsigned char csh;                  /* Sektoren je Cluster = 1 << csh */
    unsigned long serial;
    char          label[12];
    unsigned long bm_first, bm_len;     /* Belegungs-Bitmap              */
    unsigned char nfree_ok;
    unsigned long nfree;                /* freie Cluster                 */
    unsigned char wok;                  /* darf geschrieben werden       */
    unsigned char vflags;               /* VolumeFlags (Bit 1 unsauber)  */
    unsigned char sec_dirty, fs_dirty, bm_dirty, err;
    unsigned long bm_no, bm_sec;        /* Bitmap: Sektor-Nr. + 1, Geraet */
    unsigned long bm_tidx, bm_tclus;
    unsigned long hint;                 /* hier weiter freie Cluster suchen */
    unsigned long now;                  /* Zeit des Auftrags (FAT-Format) */
    unsigned long gf, gclus, ghave;     /* Kette in Arbeit (grow/shrink) */
    unsigned char gn;                   /* ... ohne FAT-Kette            */
    unsigned long es_pos;               /* Satz in es: erster Eintrag    */
    unsigned      es_n;                 /* Eintraege im Satz             */
    unsigned long tpos;                 /* Satz des Zielverzeichnisses   */
    unsigned char troot;                /* Zielverzeichnis ist der Stamm */
    unsigned char mv[64];               /* MOVE: 85h + C0h der Quelle    */
    /* gefundener Eintrag */
    struct {
        unsigned short u[IFS_NAMELEN];
        unsigned       nlen;
        char           name[IFS_NAMELEN];
        unsigned char  lossy, attr, nofat;
        unsigned long  first, size, valid, mtime;
        unsigned long  dpos;            /* Nummer des 85h-Eintrags       */
        unsigned long  ncl;             /* Cluster (auch ueber 4 GB)     */
    } ent;
    struct cur    rc, fc, dc;           /* READDIR, Suchen, walk-Ziel    */
    struct cur    wc, pc;               /* Schreiben: Ziel, dessen Eltern */
    unsigned long sec_no, fs_no;        /* welche Sektoren in sec, fs    */
    unsigned long tidx, tclus;          /* Merker fuer chain_at (Lesen)  */
    unsigned long vl;                   /* gueltige Laenge (get_valid)   */
    unsigned char sec[512];             /* Verzeichnissektor             */
    unsigned char fs[512];              /* FAT-Sektor                    */
    unsigned char bm[512];              /* Bitmap-Sektor                 */
    unsigned char es[MAXSET * 32];      /* Eintragssatz                  */
    unsigned short un[IFS_NAMELEN];     /* neuer Name (UCS-2)            */
    unsigned      unl;
    char          lname[IFS_NAMELEN];   /* letzter Pfadteil              */
    unsigned      lnl;
    char          comp[IFS_NAMELEN], alias[13];
    char          np[IFS_PATHLEN];
};
static struct st st_tab[NSLOT];
static struct st *S;
static unsigned clock_;

static int rd(unsigned long sec)
{
    struct st *me = S;
    unsigned long lba = me->start + sec;
    int r;
    if (me->nsec && sec >= me->nsec)
        return -1;
    r = devhlp(DH_BLKREAD, (unsigned)(lba >> 16), me->dev, (unsigned)lba) ? -1 : 0;
    S = me;
    return r;
}

static int wr(unsigned long sec)
{
    struct st *me = S;
    unsigned long lba = me->start + sec;
    int r;
    if (!me->nsec || sec >= me->nsec)
        return -1;
    r = devhlp(DH_BLKWRITE, (unsigned)(lba >> 16), me->dev, (unsigned)lba) ? -1 : 0;
    S = me;
    if (r)
        me->err = 1;
    return r;
}

#ifdef EXFAT_RW
static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, unsigned long v)
{
    put16(p, (unsigned)v);
    put16(p + 2, (unsigned)(v >> 16));
}
#endif

static void cpy32(unsigned char *d, const unsigned char *s)
{
    unsigned k;
    for (k = 0; k < 32; k++)
        d[k] = s[k];
}

#ifdef EXFAT_RW
static void dma_zero(void)
{
    unsigned char __far *p = dma();
    unsigned k;
    for (k = 0; k < 512; k++)
        p[k] = 0;
}
#endif

/* Caches zurueckschreiben (Verzeichnis-, FAT-, Bitmap-Sektor) */
static int sec_flush(void)
{
    if (!S->sec_dirty)
        return 0;
    far_cpy(dma(), S->sec, 512);
    S->sec_dirty = 0;
    if (wr(S->sec_no)) {
        S->sec_no = 0;
        return -1;
    }
    return 0;
}

static int fs_flush(void)
{
    if (!S->fs_dirty)
        return 0;
    far_cpy(dma(), S->fs, 512);
    S->fs_dirty = 0;
    if (wr(S->fs_no)) {
        S->fs_no = 0;
        return -1;
    }
    return 0;
}

static int bm_flush(void)
{
    if (!S->bm_dirty)
        return 0;
    far_cpy(dma(), S->bm, 512);
    S->bm_dirty = 0;
    if (wr(S->bm_sec)) {
        S->bm_no = 0;
        return -1;
    }
    return 0;
}

/* FAT-Sektor mit Cluster c holen -> Zeiger auf den Eintrag, 0 = Fehler */
static unsigned char *fat_ent(unsigned long c)
{
    unsigned long sec;
    if (c < 2 || c - 2 >= S->nclus)
        return 0;
    sec = S->fatoff + (c >> 7);
    if (S->fs_no != sec) {
        if (fs_flush())
            return 0;
        S->fs_no = 0;
        if (rd(sec))
            return 0;
        far_cpy(S->fs, dma(), 512);
        S->fs_no = sec;
    }
    return S->fs + 4 * ((unsigned)c & 127);
}

/* FAT-Eintrag von Cluster c (naechster Cluster), CL_END bei Fehler */
static unsigned long fat_next(unsigned long c)
{
    unsigned char *e = fat_ent(c);
    return e ? le32(e) : CL_END;
}

#ifdef EXFAT_RW
static int fat_set(unsigned long c, unsigned long v)
{
    unsigned char *e = fat_ent(c);
    if (!e) {
        S->err = 1;
        return -1;
    }
    put32(e, v);
    S->fs_dirty = 1;
    return 0;
}
#endif

static unsigned long clus_sec(unsigned long c)
{
    return S->heap + ((c - 2) << S->csh);
}

/* Cluster Nummer ci einer Kette (first, nofat); cidx/cclus merken den
   zuletzt gefundenen (im Platz, nie auf dem Stapel); 0 = gibt es nicht */
static unsigned long chain_at(unsigned long first, unsigned char nofat, unsigned long ci,
                              unsigned long *cidx, unsigned long *cclus)
{
    unsigned long c, i;
    if (first < 2)
        return 0;
    if (nofat)
        return first + ci - 2 < S->nclus ? first + ci : 0;
    if (*cclus && ci >= *cidx) {
        i = *cidx;
        c = *cclus;
    } else {
        i = 0;
        c = first;
    }
    while (i < ci) {
        c = fat_next(c);
        if (c < 2 || c >= CL_END)
            return 0;
        i++;
    }
    *cidx = i;
    *cclus = c;
    return c;
}

/* Eintrag Nummer idx (32 Byte) des Verzeichnisses c, 0 = Ende/Fehler */
static unsigned char *dent(struct cur *c, unsigned long idx)
{
    unsigned long cl, sec, si = idx >> 4;
    if (c->nofat && (idx << 5) >= c->len)
        return 0;
    cl = chain_at(c->first, c->nofat, si >> S->csh, &c->cidx, &c->cclus);
    if (!cl)
        return 0;
    sec = clus_sec(cl) + (si & ((1UL << S->csh) - 1));
    if (S->sec_no != sec) {
        if (sec_flush())
            return 0;
        S->sec_no = 0;
        if (rd(sec)) {
            S->err = 1;
            return 0;
        }
        far_cpy(S->sec, dma(), 512);
        S->sec_no = sec;
    }
    return S->sec + 32 * ((unsigned)idx & 15);
}

static void cur_start(struct cur *c, unsigned long first, unsigned char nofat,
                      unsigned long len)
{
    c->first = first;
    c->nofat = nofat;
    c->len = len;
    c->pos = 0;
    c->n = 0;
    c->cidx = 0;
    c->cclus = 0;
}

/* naechster Dateisatz in c -> 0 (ent), -1 Ende */
static int dir_next(struct cur *c)
{
    unsigned char *e;
    unsigned sc, k, j, nl;

    for (;;) {
        e = dent(c, c->pos);
        if (!e || e[0] == 0)
            return -1;
        c->pos++;
        if (e[0] != 0x85)
            continue;
        sc = e[1];
        S->ent.dpos = c->pos - 1;
        S->ent.attr = (unsigned char)(e[4] & 0x37);
        S->ent.mtime = le32(e + 12);
        if (sc < 2)
            continue;
        e = dent(c, c->pos);
        if (!e || e[0] != 0xC0)
            continue;
        S->ent.nofat = (unsigned char)((e[1] >> 1) & 1);
        nl = e[3];
        S->ent.valid = le32(e + 12) ? 0xFFFFFFFFUL : le32(e + 8);
        S->ent.first = le32(e + 20);
        S->ent.size = le32(e + 24);
        j = 9 + S->csh;
        S->ent.ncl = (S->ent.size >> j) + ((S->ent.size & ((1UL << j) - 1)) != 0);
        if (le32(e + 28)) {
            S->ent.size = 0xFFFFFFFFUL;
            S->ent.ncl += le32(e + 28) << (32 - j);
        }
        S->ent.nlen = 0;
        for (k = 0; k + 1 < sc && S->ent.nlen < nl; k++) {
            e = dent(c, c->pos + 1 + k);
            if (!e || e[0] != 0xC1)
                break;
            for (j = 0; j < 15 && S->ent.nlen < nl && S->ent.nlen < IFS_NAMELEN - 1; j++)
                S->ent.u[S->ent.nlen++] = (unsigned short)le16(e + 2 + 2 * j);
        }
        c->pos += sc;
        if (!S->ent.nlen)
            continue;
        S->ent.lossy = (unsigned char)uni_to_cp(S->ent.u, S->ent.nlen, S->ent.name);
        return 0;
    }
}

/* ---- Einhaengen -------------------------------------------------------- */
static int mount(void)
{
    unsigned char __far *p;
    unsigned char *e;
    unsigned k, up;
    static const char sig[] = "EXFAT   ";

    S->ok = 0;
    S->nsec = 0;
    S->sec_no = S->fs_no = 0;
    S->bm_no = 0;
    S->bm_tidx = S->bm_tclus = 0;
    S->sec_dirty = S->fs_dirty = S->bm_dirty = 0;
    S->nfree_ok = 0;
    S->wok = 0;
    S->hint = 2;
    S->rc.first = S->fc.first = 0;
    S->bm_first = 0;
    if (rd(0))
        return -1;
    p = dma();
    for (k = 0; k < 8; k++)
        if (p[3 + k] != sig[k])
            return -1;
    if (p[108] != 9 || p[109] > 16 || le32f(p + 76))
        return -1;                      /* nur 512er-Sektoren, < 2 TB    */
    S->nsec = le32f(p + 72);
    S->fatoff = le32f(p + 80);
    S->heap = le32f(p + 88);
    S->nclus = le32f(p + 92);
    S->root = le32f(p + 96);
    S->serial = le32f(p + 100);
    S->csh = p[109];
    S->vflags = p[106];
    k = p[110];                         /* Zahl der FATs                 */
    if (S->root < 2 || S->root - 2 >= S->nclus)
        return -1;
    S->wok = k == 1 && S->nclus < 0x7FFFFFF0UL && S->csh <= 16;
    up = 0;                             /* Grossbuchstaben-Tabelle gesehen */
    S->label[0] = 0;
    cur_start(&S->dc, S->root, 0, 0);   /* Stamm: Bezeichnung, Bitmap    */
    while ((e = dent(&S->dc, S->dc.pos)) != 0 && e[0]) {
        S->dc.pos++;
        if (e[0] == 0x83 && e[1] <= 11) {
            for (k = 0; k < e[1]; k++) {
                unsigned char c = uni2cp(le16(e + 2 + 2 * k));
                S->label[k] = (char)(c ? upcp(c) : '_');
            }
            S->label[k] = 0;
        } else if (e[0] == 0x81 && !S->bm_first) {
            S->bm_first = le32(e + 20);
            S->bm_len = le32(e + 24);
        } else if (e[0] == 0x82)
            up = le32(e + 4) == UPCASE_STD;
        if (S->dc.pos > 256)
            break;
    }
    if (!up || !S->bm_first)
        S->wok = 0;
#ifndef EXFAT_RW
    S->wok = 0;                         /* ohne EXFAT_RW nur lesend      */
#endif
    S->ok = 1;
    return 0;
}

/* ---- freier Platz: Nullbits der Bitmap zaehlen ------------------------- */
static const unsigned char nbits[16] = { 0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4 };

static int count_free(void)
{
    unsigned long used = 0, bits = 0, si, cl;
    unsigned i, b;
    unsigned char __far *p;
    unsigned long nsec = (S->nclus + 4095) >> 12;   /* 4096 Bits je Sektor */

    if (!S->bm_first || bm_flush())
        return -1;
    S->bm_no = 0;
    S->tidx = S->tclus = 0;
    for (si = 0; si < nsec; si++) {
        cl = chain_at(S->bm_first, 0, si >> S->csh, &S->tidx, &S->tclus);
        if (!cl || rd(clus_sec(cl) + (si & ((1UL << S->csh) - 1))))
            return -1;
        p = dma();
        for (i = 0; i < 512 && bits < S->nclus; i++) {
            b = p[i];
            if (S->nclus - bits < 8)
                b &= (1u << (unsigned)(S->nclus - bits)) - 1;
            used += nbits[b & 15] + nbits[b >> 4];
            bits += 8;
        }
    }
    S->nfree = S->nclus - used;
    S->nfree_ok = 1;
    return 0;
}

/* ---- Pfade -------------------------------------------------------------- */
static int find(struct cur *dir, const char *n, unsigned l, int alias)
{
    cur_start(&S->fc, dir->first, dir->nofat, dir->len);
    while (dir_next(&S->fc) == 0) {
        if (alias) {
            unsigned i;
            make_alias((unsigned char *)S->ent.name, S->ent.nlen, S->ent.u, S->alias);
            if (!S->alias[0])
                continue;
            for (i = 0; S->alias[i] && S->alias[i] == n[i]; i++)
                ;
            if (!S->alias[i] && !n[i])
                return 0;
        } else if (name_eq(n, l, S->ent.u, S->ent.nlen) ||
                   (S->ent.lossy && cp_eq(n, l, S->ent.name, S->ent.nlen)))
            return 0;
    }
    return -1;
}

/* Pfad -> ent; S->dc = Verzeichnis, in dem ent steht. mode wie HPFS.IFS */
static int walk(const char __far *path, int mode)
{
    unsigned i, k, p;
    int tilde;

    S->ent.attr = ATTR_DIR;
    S->ent.first = S->root;
    S->ent.nofat = 0;
    S->ent.size = 0;
    S->ent.mtime = 0;
    S->ent.nlen = 0;
    S->ent.name[0] = 0;
    S->ent.dpos = 0xFFFFFFFFUL;
    S->np[0] = '\\';
    S->np[1] = 0;
    for (i = 0; path[i] == '\\'; i++)
        ;
    while (path[i]) {
        if (!(S->ent.attr & ATTR_DIR))
            return -1;
        tilde = 0;
        for (k = 0; path[i] && path[i] != '\\' && k < IFS_NAMELEN - 1; i++) {
            if (path[i] == '~')
                tilde = 1;
            S->comp[k++] = path[i];
        }
        S->comp[k] = 0;
        while (path[i] == '\\')
            i++;
        cur_start(&S->dc, S->ent.first, S->ent.nofat,
                  S->ent.first == S->root ? 0 : S->ent.size);
        if (find(&S->dc, S->comp, k, 0) && (!tilde || find(&S->dc, S->comp, k, 1)))
            return -1;
        if (mode) {
            const char *nm = S->ent.name;
            if (mode == 2) {
                make_alias((unsigned char *)S->ent.name, S->ent.nlen, S->ent.u, S->alias);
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

/* n-ter Satz im Verzeichnis ent (nach walk) -> ent; "." und ".." wie FAT */
static int nth(unsigned n)
{
    unsigned long first = S->ent.first, len = S->ent.size;
    unsigned char nofat = S->ent.nofat;
    int sub = first != S->root;

    if (sub && n < 2) {
        S->ent.u[0] = S->ent.u[1] = '.';
        S->ent.name[0] = S->ent.name[1] = '.';
        S->ent.name[n + 1] = 0;
        S->ent.nlen = n + 1;
        S->ent.attr = ATTR_DIR;
        S->ent.size = 0;
        S->ent.lossy = 0;
        return 0;
    }
    if (sub)
        n -= 2;
    else
        len = 0;
    if (S->rc.first != first || n < S->rc.n)
        cur_start(&S->rc, first, nofat, len);
    while (S->rc.n <= n) {
        if (dir_next(&S->rc)) {
            S->rc.first = 0;
            return -1;
        }
        S->rc.n++;
    }
    return 0;
}

/* ---- Datei: Cluster, gueltige Laenge ----------------------------------- */
#ifdef EXFAT_RW
static unsigned long nclus_of(unsigned long bytes)
{
    unsigned sh = 9 + S->csh;
    return (bytes >> sh) + ((bytes & ((1UL << sh) - 1)) != 0);
}
#endif

/* Cluster der Datei f, in dem pos liegt (Lese-Merker in cache_pos/_clus) */
static unsigned long fclus(struct ifs_file __far *f, unsigned long pos)
{
    unsigned long cl;
    S->tidx = f->cache_pos & FL_IDX;
    S->tclus = f->cache_clus;
    cl = chain_at(f->first, (f->cache_pos & FL_NOFAT) != 0, pos >> (9 + S->csh),
                  &S->tidx, &S->tclus);
    if (cl && !(f->cache_pos & FL_NOFAT)) {
        f->cache_pos = (f->cache_pos & ~FL_IDX) | (S->tidx & FL_IDX);
        f->cache_clus = S->tclus;
    }
    return cl;
}

/* Satz der Datei f nach es (Ort aus dir_clus/dir_idx) */
static int es_load(struct cur *c, unsigned long pos);
static int f_locate(struct ifs_file __far *f)
{
    if (f->cache_pos & FL_NOWR)
        return IFS_ERR;
    cur_start(&S->wc, f->dir_clus & 0x7FFFFFFFUL, (unsigned char)(f->dir_clus >> 31),
              0xFFFFFFFFUL);
    return es_load(&S->wc, f->dir_idx);
}

/* gueltige Laenge der Datei -> S->vl */
static int get_valid(struct ifs_file __far *f)
{
    if (f->cache_pos & FL_FULL)
        S->vl = f->size;
    else if (!(f->flags & IFS_F_TIME))
        S->vl = f->fsdata;
    else {                              /* fsdata ist jetzt die Zeit     */
        if (f_locate(f))
            return -1;
        S->vl = le32(S->es + 32 + 12) ? 0xFFFFFFFFUL : le32(S->es + 32 + 8);
    }
    if (S->vl > f->size)
        S->vl = f->size;
    return 0;
}

#ifdef EXFAT_RW                         /* Schreiben nur mit EXFAT_RW=1 */
/* ---- Belegungs-Bitmap ----------------------------------------------------- */
/* Bit von Cluster c -> Zeiger auf das Byte, S->bmask; 0 = Fehler */
static unsigned bmask;
static unsigned char *bm_at(unsigned long c)
{
    unsigned long b = c - 2, si = b >> 12, cl;
    if (c < 2 || b >= S->nclus)
        return 0;
    if (S->bm_no != si + 1) {
        if (bm_flush())
            return 0;
        S->bm_no = 0;
        cl = chain_at(S->bm_first, 0, si >> S->csh, &S->bm_tidx, &S->bm_tclus);
        if (!cl)
            return 0;
        S->bm_sec = clus_sec(cl) + (si & ((1UL << S->csh) - 1));
        if (rd(S->bm_sec))
            return 0;
        far_cpy(S->bm, dma(), 512);
        S->bm_no = si + 1;
    }
    bmask = 1u << ((unsigned)b & 7);
    return S->bm + (((unsigned)b >> 3) & 511);
}

static int bm_mark(unsigned long c, int on)
{
    unsigned char *p = bm_at(c);
    if (!p) {
        S->err = 1;
        return -1;
    }
    if (on)
        *p |= (unsigned char)bmask;
    else
        *p &= (unsigned char)~bmask;
    S->bm_dirty = 1;
    if (S->nfree_ok)
        S->nfree += on ? -1L : 1L;
    if (!on && c < S->hint)
        S->hint = c;
    return 0;
}

/* freien Cluster suchen, ab from, dann von vorn; 0 = voll */
static unsigned long find_free(unsigned long from)
{
    unsigned long b, end = S->nclus, beg;
    unsigned char *p;
    int pass;

    beg = from >= 2 && from - 2 < S->nclus ? from - 2 : 0;
    for (pass = 0; pass < 2; pass++) {
        b = pass ? 0 : beg;
        while (b < end) {
            p = bm_at(b + 2);
            if (!p)
                return 0;
            if (!((unsigned)b & 7) && *p == 0xFF) {
                b += 8;
                continue;
            }
            if (!(*p & bmask))
                return b + 2;
            b++;
        }
        end = beg;
    }
    return 0;
}

/* Kette gf/gn von have auf need Cluster verlaengern (ghave = erreicht,
   gclus = letzter neuer Cluster) */
static int grow(unsigned long have, unsigned long need)
{
    unsigned long last = 0, c, i;
    unsigned char *p;

    S->ghave = have;
    if (have) {
        S->tidx = S->tclus = 0;
        last = chain_at(S->gf, S->gn, have - 1, &S->tidx, &S->tclus);
        if (!last)
            return IFS_ERR;
    }
    while (S->ghave < need) {
        if (!S->ghave) {
            c = find_free(S->hint);
            if (!c)
                return IFS_FULL;
            S->gf = c;
            S->gn = 1;
        } else {
            c = last + 1;
            p = c - 2 < S->nclus ? bm_at(c) : 0;
            if (!p || (*p & bmask)) {
                c = find_free(last);
                if (!c)
                    return IFS_FULL;
                if (S->gn) {            /* nicht mehr zusammenhaengend:  */
                    for (i = 0; i + 1 < S->ghave; i++)  /* Kette in die FAT */
                        if (fat_set(S->gf + i, S->gf + i + 1))
                            return IFS_ERR;
                    S->gn = 0;
                }
            }
            if (!S->gn && fat_set(last, c))
                return IFS_ERR;
        }
        if (bm_mark(c, 1) || (!S->gn && fat_set(c, 0xFFFFFFFFUL)))
            return IFS_ERR;
        S->gclus = last = c;
        S->ghave++;
        S->hint = c + 1;
    }
    return 0;
}

/* Kette gf/gn von have auf keep Cluster kuerzen */
static int shrink(unsigned long keep, unsigned long have)
{
    unsigned long c, n, i;

    if (keep >= have || !S->gf)
        return 0;
    if (S->gn) {
        for (i = keep; i < have; i++)
            if (bm_mark(S->gf + i, 0))
                return IFS_ERR;
    } else {
        n = S->gf;
        if (keep) {
            S->tidx = S->tclus = 0;
            c = chain_at(S->gf, 0, keep - 1, &S->tidx, &S->tclus);
            if (!c)
                return IFS_ERR;
            n = fat_next(c);
            if (fat_set(c, 0xFFFFFFFFUL))
                return IFS_ERR;
        }
        for (i = keep; i < have && n >= 2 && n < CL_END; i++) {
            c = n;
            n = fat_next(c);
            if (bm_mark(c, 0))
                return IFS_ERR;
        }
    }
    if (!keep) {
        S->gf = 0;
        S->gn = 0;
    }
    return 0;
}

static int zero_clus(unsigned long c)
{
    unsigned long sec = clus_sec(c), k;
    if (sec_flush())
        return -1;
    S->sec_no = 0;                      /* koennte ein alter Sektor sein */
    for (k = 0; k < (1UL << S->csh); k++) {
        dma_zero();
        if (wr(sec + k))
            return -1;
    }
    return 0;
}

/* ---- Eintragssaetze ------------------------------------------------------- */
/* Grossbuchstaben wie die Standard-Tabelle (fuer NameHash): uniup mit
   den Abweichungen bei Zeichen, die in DOS-Codepages vorkommen */
static unsigned xup(unsigned u)
{
    static const unsigned short gr[] = {   /* 3ACh..3AFh, 3CAh..3CEh   */
        0x386, 0x388, 0x389, 0x38A, 0x3AA, 0x3AB, 0x38C, 0x38E, 0x38F };
    if (u == 0x131 || u == 0x149)
        return u;
    if (u == 0x192)
        return 0x191;
    if (u == 0x3C2)
        return 0x3A3;
    if (u >= 0x3AC && u <= 0x3AF)
        return gr[u - 0x3AC];
    if (u >= 0x3CA && u <= 0x3CE)
        return gr[u - 0x3CA + 4];
    return uniup(u);
}

#endif /* EXFAT_RW */

static int es_load(struct cur *c, unsigned long pos)
{
    unsigned char *e;
    unsigned k, n;

    e = dent(c, pos);
    if (!e || e[0] != 0x85 || e[1] < 2 || e[1] >= MAXSET)
        return IFS_ERR;
    n = e[1] + 1;
    for (k = 0; k < n; k++) {
        e = dent(c, pos + k);
        if (!e || (k && (e[0] & 0xC0) != 0xC0))
            return IFS_ERR;
        cpy32(S->es + 32 * k, e);
    }
    if (S->es[32] != 0xC0)
        return IFS_ERR;
    S->es_n = n;
    S->es_pos = pos;
    return 0;
}

#ifdef EXFAT_RW
/* es nach c ab es_pos schreiben (sum: SetChecksum neu) */
static int es_store(struct cur *c, int sum)
{
    unsigned char *e;
    unsigned k, i, n = S->es_n * 32, cs = 0;

    if (sum) {
        for (i = 0; i < n; i++)
            if (i != 2 && i != 3)
                cs = ((cs & 1) ? 0x8000U : 0) + (cs >> 1) + S->es[i];
        put16(S->es + 2, cs);
    }
    for (k = 0; k < S->es_n; k++) {
        e = dent(c, S->es_pos + k);
        if (!e) {
            S->err = 1;
            return IFS_ERR;
        }
        cpy32(e, S->es + 32 * k);
        S->sec_dirty = 1;
    }
    return 0;
}

/* Strom-Eintrag (C0h) im Satz setzen */
static void es_stream(unsigned long first, unsigned char nofat, unsigned long valid,
                      unsigned long size)
{
    unsigned char *e = S->es + 32;
    e[1] = (unsigned char)(first ? (nofat ? 3 : 1) : 1);
    put32(e + 8, valid);
    put32(e + 12, 0);
    put32(e + 20, first);
    put32(e + 24, size);
    put32(e + 28, 0);
}

/* neuer Satz aus un/unl; Zeiten = jetzt */
static void es_new(unsigned attr)
{
    unsigned char *e;
    unsigned n = 2 + (S->unl + 14) / 15, k, j, i, h = 0, c;

    for (k = 0; k < n * 32; k++)
        S->es[k] = 0;
    S->es_n = n;
    S->es[0] = 0x85;
    S->es[1] = (unsigned char)(n - 1);
    put16(S->es + 4, attr);
    put32(S->es + 8, S->now);
    put32(S->es + 12, S->now);
    put32(S->es + 16, S->now);
    e = S->es + 32;
    e[0] = 0xC0;
    e[3] = (unsigned char)S->unl;
    for (i = 0; i < S->unl; i++) {
        c = xup(S->un[i]);
        h = ((h & 1) ? 0x8000U : 0) + (h >> 1) + (c & 0xFF);
        h = ((h & 1) ? 0x8000U : 0) + (h >> 1) + (c >> 8);
    }
    put16(e + 4, h);
    es_stream(0, 0, 0, 0);
    for (i = 0, k = 2; k < n; k++) {
        e = S->es + 32 * k;
        e[0] = 0xC1;
        for (j = 0; j < 15 && i < S->unl; j++, i++)
            put16(e + 2 + 2 * j, S->un[i]);
    }
}

/* Verzeichnis wc um einen Cluster verlaengern; Eintrag im Elternteil
   (pc, tpos) nachfuehren */
static int dir_grow(void)
{
    unsigned long have, c;
    int k;

    S->gf = S->wc.first;
    S->gn = S->wc.nofat;
    if (S->troot) {                     /* Stamm: Kette zaehlen          */
        for (have = 1, c = S->root; have < S->nclus; have++) {
            c = fat_next(c);
            if (c < 2 || c >= CL_END)
                break;
        }
        S->gn = 0;
    } else
        have = S->wc.len >> (9 + S->csh);
    k = grow(have, have + 1);
    if (k)
        return k;
    if (zero_clus(S->gclus))
        return IFS_ERR;
    cur_start(&S->wc, S->gf, S->gn, S->troot ? 0 : (have + 1) << (9 + S->csh));
    if (S->troot)
        return 0;
    if (es_load(&S->pc, S->tpos))
        return IFS_ERR;
    es_stream(S->wc.first, S->wc.nofat, S->wc.len, S->wc.len);
    return es_store(&S->pc, 1);
}

/* Platz fuer n Eintraege in wc -> es_pos */
static int es_place(unsigned n)
{
    unsigned long pos = 0, run = 0, beg = 0;
    unsigned char *e;
    int k;

    for (;;) {
        e = dent(&S->wc, pos);
        if (!e) {
            if (S->err)
                return IFS_ERR;
            if (!run)
                beg = pos;
            k = dir_grow();             /* neuer Cluster: lauter Nullen  */
            if (k)
                return k;
            run += 16UL << S->csh;
            pos += 16UL << S->csh;
            if (run >= n) {
                S->es_pos = beg;
                return 0;
            }
            continue;
        }
        if (e[0] & 0x80)
            run = 0;
        else {
            if (!run)
                beg = pos;
            if (++run >= n) {
                S->es_pos = beg;
                return 0;
            }
        }
        pos++;
    }
}

/* letzter Teil von p -> lname (Originalschreibung aus orig, wenn gleich),
   p endet danach beim Elternverzeichnis; un/unl = Name in UCS-2 */
static int split_last(char __far *p, const char __far *orig)
{
    unsigned i, l = 0, k;
    unsigned u;

    for (i = 0; p[i]; i++)
        if (p[i] == '\\')
            l = i;
    if (p[l] != '\\' || !p[l + 1])
        return IFS_ERR;
    for (k = 0; p[l + 1 + k] && k < IFS_NAMELEN - 1; k++)
        S->lname[k] = p[l + 1 + k];
    S->lname[k] = 0;
    S->lnl = k;
    p[l] = 0;
    for (i = 0; orig[i] && i < IFS_NAMELEN - 1; i++)
        S->comp[i] = orig[i];
    if (i == k && cp_eq(S->comp, i, S->lname, k))
        for (i = 0; i < k; i++)
            S->lname[i] = S->comp[i];
    if (k > 255 || (S->lname[0] == '.' && (k == 1 || (k == 2 && S->lname[1] == '.'))))
        return IFS_ERR;
    for (i = 0; i < k; i++) {
        u = cp2uni((unsigned char)S->lname[i]);
        if (u < ' ' || u == '"' || u == '*' || u == '/' || u == ':' || u == '<' ||
            u == '>' || u == '?' || u == '\\' || u == '|')
            return IFS_ERR;
        S->un[i] = (unsigned short)u;
    }
    S->unl = k;
    return 0;
}

/* Elternverzeichnis (p, nach split_last) -> wc, pc/tpos; dann lname darin
   suchen -> 0 gefunden (ent), 1 nicht da, < 0 Fehler */
static int open_parent(const char __far *p)
{
    unsigned i;
    int tilde = 0;

    if (walk(p, 0) || !(S->ent.attr & ATTR_DIR))
        return IFS_ERR;
    S->troot = S->ent.first == S->root;
    cur_start(&S->wc, S->ent.first, S->ent.nofat, S->troot ? 0 : S->ent.size);
    cur_start(&S->pc, S->dc.first, S->dc.nofat, S->dc.len);
    S->tpos = S->ent.dpos;
    if (!S->troot && S->tpos == 0xFFFFFFFFUL)
        return IFS_ERR;
    for (i = 0; i < S->lnl; i++)
        if (S->lname[i] == '~')
            tilde = 1;
    if (find(&S->wc, S->lname, S->lnl, 0) == 0 ||
        (tilde && find(&S->wc, S->lname, S->lnl, 1) == 0))
        return 0;
    return S->err ? IFS_ERR : 1;
}

static void f_fill(struct ifs_file __far *f, unsigned long first, unsigned char nofat)
{
    f->attr = 0x20;
    f->first = first;
    f->size = 0;
    f->cache_clus = 0;
    f->cache_pos = FL_FULL | (nofat ? FL_NOFAT : 0) |
                   (S->es_pos > 0xFFFFUL ? FL_NOWR : 0);
    f->fsdata = 0;
    f->dir_clus = S->wc.first | (S->wc.nofat ? 0x80000000UL : 0);
    f->dir_idx = (unsigned)S->es_pos;
    f->flags = IFS_F_WRITE;
}

/* ---- schreibende Auftraege ------------------------------------------------ */
static int do_create(struct ifs_req __far *r, int dir)
{
    unsigned long c = 0;
    int k;

    if (split_last(r->path, r->de.name))
        return IFS_ERR;
    k = open_parent(r->path);
    if (k < 0)
        return k;
    if (k == 0) {                       /* gibt es schon                 */
        if (dir)
            return IFS_EXIST;
        if (S->ent.attr & (ATTR_DIR | ATTR_RO | ATTR_SYSTEM | ATTR_HIDDEN))
            return IFS_DENIED;
        S->gf = S->ent.first;
        S->gn = S->ent.nofat;
        if (shrink(0, S->ent.ncl) || es_load(&S->wc, S->ent.dpos))
            return IFS_ERR;
        S->es[4] |= 0x20;
        put32(S->es + 12, S->now);
        es_stream(0, 0, 0, 0);
        if (es_store(&S->wc, 1))
            return IFS_ERR;
        f_fill(&r->f, 0, 0);
        r->f.attr = (unsigned char)((S->es[4] & 0x27) | 0x20);
        return 0;
    }
    if (dir) {                          /* ein leerer Cluster            */
        S->gf = 0;
        S->gn = 0;
        k = grow(0, 1);
        if (k)
            return k;
        c = S->gclus;
        if (zero_clus(c))
            return IFS_ERR;
    }
    k = es_place(2 + (S->unl + 14) / 15);
    if (k == 0 && !dir && S->es_pos > 0xFFFFUL)
        k = IFS_FULL;
    if (k) {
        if (c)
            bm_mark(c, 0);
        return k;
    }
    es_new(dir ? ATTR_DIR : 0x20);
    if (dir)
        es_stream(c, 1, 512UL << S->csh, 512UL << S->csh);
    if (es_store(&S->wc, 1))
        return IFS_ERR;
    if (!dir)
        f_fill(&r->f, 0, 0);
    return 0;
}

/* [a, b) der Datei f mit Nullen fuellen (innerhalb der Belegung) */
static int zero_range(struct ifs_file __far *f, unsigned long a, unsigned long b)
{
    unsigned long cl, sec;
    unsigned o;

    while (a < b) {
        cl = fclus(f, a);
        if (!cl)
            return IFS_ERR;
        sec = clus_sec(cl) + ((a >> 9) & ((1UL << S->csh) - 1));
        o = (unsigned)a & 511;
        if (o) {
            if (rd(sec))
                return IFS_ERR;
            {
                unsigned char __far *p = dma();
                unsigned k;
                for (k = o; k < 512 && a + (k - o) < b; k++)
                    p[k] = 0;
            }
        } else if (b - a < 512) {
            if (rd(sec))
                return IFS_ERR;
            {
                unsigned char __far *p = dma();
                unsigned k;
                for (k = 0; k < (unsigned)(b - a); k++)
                    p[k] = 0;
            }
        } else
            dma_zero();
        if (wr(sec))
            return IFS_ERR;
        a = (a | 511) + 1;
    }
    return 0;
}

/* gf/gn aus der Datei; nachher zurueck (Lese-Merker verwerfen) */
static void g_from(struct ifs_file __far *f)
{
    S->gf = f->first;
    S->gn = (unsigned char)((f->cache_pos & FL_NOFAT) != 0);
}

static void g_to(struct ifs_file __far *f)
{
    f->first = S->gf;
    f->cache_pos &= ~(FL_NOFAT | FL_IDX);
    if (S->gn && S->gf)
        f->cache_pos |= FL_NOFAT;
    f->cache_clus = 0;
}

/* gueltige Laenge = Groesse herstellen (Rest mit Nullen) */
static int make_full(struct ifs_file __far *f)
{
    if (f->cache_pos & FL_FULL)
        return 0;
    if (get_valid(f) || zero_range(f, S->vl, f->size))
        return IFS_ERR;
    f->cache_pos |= FL_FULL;
    return 0;
}

static void do_write(struct ifs_req __far *r)
{
    struct ifs_file __far *f = &r->f;
    unsigned long pos = r->pos, end, have, need, lim, sec, cl, cend;
    unsigned done = 0, o, n;
    int e = 0;

    r->result = (unsigned short)IFS_ERR;
    if (!(f->flags & IFS_F_WRITE) || (f->cache_pos & FL_NOWR))
        return;
    if (!r->len) {
        r->result = 0;
        r->status = 0;
        return;
    }
    end = pos + r->len;
    if (end < pos || make_full(f))
        return;
    have = nclus_of(f->size);
    need = nclus_of(end);
    lim = have << (9 + S->csh);
    if (have && !lim)
        lim = 0xFFFFFFFFUL;             /* genau 4 GB                    */
    if (need > have) {
        g_from(f);
        e = grow(have, need);
        g_to(f);
        lim = S->ghave << (9 + S->csh);
        if (S->ghave > have && !lim)
            lim = 0xFFFFFFFFUL;         /* genau 4 GB                    */
        if (e && S->err)
            return;
    }
    if (end > lim)
        end = lim;
    if (pos > f->size && pos < end) {   /* Luecke hinter dem Ende        */
        if (zero_range(f, f->size, pos))
            return;
        f->size = pos;
    }
    cend = f->size;
    while (pos < end) {
        cl = fclus(f, pos);
        if (!cl)
            break;
        sec = clus_sec(cl) + ((pos >> 9) & ((1UL << S->csh) - 1));
        o = (unsigned)pos & 511;
        n = 512 - o;
        if ((unsigned long)n > end - pos)
            n = (unsigned)(end - pos);
        if (o || n < 512) {
            if ((pos & ~511UL) < cend) {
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
    if (pos > f->size)
        f->size = pos;
    f->flags |= IFS_F_DIRTY;
    if (done) {
        r->result = done;
        r->status = 0;
    } else if (e)
        r->result = (unsigned short)e;
}

/* IFSM_PREALLOC: S->hint auf einen freien Lauf fuer r->pos Byte stellen -
   grow nimmt dann den ersten freien Cluster ab hint und haengt hinten an,
   die Datei bleibt ohne FAT-Kette (18.12.2026). Kein Lauf: nichts */
static int do_prealloc(struct ifs_req __far *r)
{
    unsigned long k = (r->pos + (512UL << S->csh) - 1) >> (9 + S->csh), b, n, run = 0, beg = 0;
    unsigned char *p;

    b = S->hint >= 2 && S->hint - 2 < S->nclus ? S->hint - 2 : 0;
    for (n = 0; n < S->nclus + k; n++, b++) {
        if (b >= S->nclus) {
            b = 0;
            run = 0;
        }
        p = bm_at(b + 2);
        if (!p)
            return 0;
        if (*p & bmask) {
            run = 0;
            continue;
        }
        if (!run++)
            beg = b;
        if (run >= k) {
            S->hint = beg + 2;
            return 0;
        }
    }
    return 0;
}

static int do_close(struct ifs_req __far *r)
{
    struct ifs_file __far *f = &r->f;
    unsigned char fl = f->flags, *e;

    if (!(fl & (IFS_F_DIRTY | IFS_F_TIME | IFS_F_ATTR)))
        return 0;
    if (fl & IFS_F_DIRTY) {             /* gueltige Laenge vor f_locate  */
        if (!(f->cache_pos & FL_FULL) && get_valid(f))
            return IFS_ERR;
        if (f->cache_pos & FL_FULL)
            S->vl = f->size;
    }
    if (f_locate(f))
        return IFS_ERR;
    e = S->es;
    if (fl & IFS_F_DIRTY) {
        e[4] |= 0x20;
        put32(e + 12, S->now);
        put32(e + 16, S->now);
        es_stream(f->first, (unsigned char)((f->cache_pos & FL_NOFAT) != 0), S->vl,
                  f->size);
    }
    if (fl & IFS_F_TIME)
        put32(e + 12, f->fsdata);
    if (fl & IFS_F_ATTR)
        e[4] = (unsigned char)((e[4] & ATTR_DIR) | (f->attr & 0x27));
    return es_store(&S->wc, 1);
}

static int do_truncate(struct ifs_req __far *r)
{
    struct ifs_file __far *f = &r->f;
    int k;

    if (!(f->flags & IFS_F_WRITE) || r->pos > f->size || (f->cache_pos & FL_NOWR))
        return IFS_ERR;
    if (!(f->cache_pos & FL_FULL)) {    /* nur bis pos auffuellen        */
        if (get_valid(f) || (S->vl < r->pos && zero_range(f, S->vl, r->pos)))
            return IFS_ERR;
        f->cache_pos |= FL_FULL;
    }
    g_from(f);
    k = shrink(nclus_of(r->pos), nclus_of(f->size));
    g_to(f);
    if (k)
        return k;
    f->size = r->pos;
    f->flags |= IFS_F_DIRTY;
    return 0;
}

/* Satz des gefundenen Eintrags (ent in dc) loeschen, Cluster frei */
static int del_ent(void)
{
    unsigned k;
    cur_start(&S->wc, S->dc.first, S->dc.nofat, S->dc.len);
    S->gf = S->ent.first;
    S->gn = S->ent.nofat;
    if (es_load(&S->wc, S->ent.dpos) || shrink(0, S->ent.ncl))
        return IFS_ERR;
    for (k = 0; k < S->es_n; k++)
        S->es[32 * k] &= 0x7F;
    return es_store(&S->wc, 0);
}

static int do_remove(struct ifs_req __far *r, int dir)
{
    if (walk(r->path, 0) || S->ent.dpos == 0xFFFFFFFFUL)
        return IFS_ERR;
    if (!(S->ent.attr & ATTR_DIR) != !dir)
        return IFS_ERR;
    if (!dir && (S->ent.attr & ATTR_RO))
        return IFS_DENIED;
    if (dir) {                          /* leer? (dir_next aendert ent)  */
        unsigned long f = S->ent.first, sz = S->ent.size, dp = S->ent.dpos, nc = S->ent.ncl;
        unsigned char nf = S->ent.nofat, at = S->ent.attr;
        cur_start(&S->fc, f, nf, sz);
        if (dir_next(&S->fc) == 0)
            return IFS_DENIED;
        S->ent.first = f;
        S->ent.size = sz;
        S->ent.dpos = dp;
        S->ent.ncl = nc;
        S->ent.nofat = nf;
        S->ent.attr = at;
    }
    return del_ent();
}

static int do_move(struct ifs_req __far *r)
{
    unsigned long sf, slen, spos;
    unsigned char snf, *e;
    unsigned i;
    int k;

    for (i = 0; r->path[i] && r->path[i] == r->path2[i]; i++)
        ;                               /* nicht in sich selbst          */
    if (!r->path[i] && r->path2[i] == '\\')
        return IFS_DENIED;
    if (walk(r->path, 0) || S->ent.dpos == 0xFFFFFFFFUL)
        return IFS_ERR;
    sf = S->dc.first;
    snf = S->dc.nofat;
    slen = S->dc.len;
    spos = S->ent.dpos;
    cur_start(&S->wc, sf, snf, slen);
    if (es_load(&S->wc, spos))
        return IFS_ERR;
    for (i = 0; i < 64; i++)
        S->mv[i] = S->es[i];
    if (split_last(r->path2, r->de.name))
        return IFS_ERR;
    k = open_parent(r->path2);
    if (k < 0)
        return k;
    if (k == 0 && !(S->wc.first == sf && S->ent.dpos == spos))
        return IFS_EXIST;               /* (nur Gross/Klein: derselbe)   */
    k = es_place(2 + (S->unl + 14) / 15);
    if (k)
        return k;
    es_new(0);
    e = S->es;
    for (i = 4; i < 32; i++)            /* Attribut und Zeiten           */
        e[i] = S->mv[i];
    e[32 + 1] = S->mv[32 + 1];
    for (i = 8; i < 32; i++)            /* Laengen, erster Cluster       */
        e[32 + i] = S->mv[32 + i];
    if (es_store(&S->wc, 1))
        return IFS_ERR;
    cur_start(&S->wc, sf, snf, slen);   /* alten Satz loeschen           */
    if (es_load(&S->wc, spos))
        return IFS_ERR;
    for (i = 0; i < S->es_n; i++)
        S->es[32 * i] &= 0x7F;
    return es_store(&S->wc, 0);
}

static int do_setinfo(struct ifs_req __far *r)
{
    if (walk(r->path, 0) || S->ent.dpos == 0xFFFFFFFFUL)
        return IFS_ERR;
    cur_start(&S->wc, S->dc.first, S->dc.nofat, S->dc.len);
    if (es_load(&S->wc, S->ent.dpos))
        return IFS_ERR;
    if (r->n & 1)
        S->es[4] = (unsigned char)((S->es[4] & ATTR_DIR) | (r->f.attr & 0x27));
    if (r->n & 2)
        put32(S->es + 12, ((unsigned long)r->de.date << 16) | r->de.time);
    return es_store(&S->wc, 1);
}

/* VolumeFlags Bit 1 ("unsauber") setzen/loeschen */
static int do_state(unsigned on)
{
    unsigned char __far *p;
    if (rd(0))
        return -1;
    p = dma();
    if (on)
        p[106] |= 2;
    else
        p[106] &= (unsigned char)~2;
    S->vflags = p[106];
    return wr(0);
}

static int write_cmd(struct ifs_req __far *r)
{
    switch (r->cmd) {
    case IFSM_CREATE:
        return do_create(r, 0);
    case IFSM_WRITE:
        do_write(r);
        return r->status ? (int)r->result : 0;
    case IFSM_CLOSE:
        return do_close(r);
    case IFSM_REMOVE:
        return do_remove(r, 0);
    case IFSM_MKDIR:
        return do_create(r, 1);
    case IFSM_RMDIR:
        return do_remove(r, 1);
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

#endif /* EXFAT_RW */

/* ---- Dateien lesen ------------------------------------------------------ */
/* Plattenbereiche der Datei (Auslagerungsdatei, Loop, Panik-Abzug; wie
   ifs_bmap in fat.c): je 8 Byte Stelle in der Datei und Sektor auf dem
   Geraet, in 512-Byte-Einheiten, bis zur Groesse (nicht nur bis zur
   gueltigen Laenge - wer roh schreibt, liest auch roh). Nur Lesen der
   Kette, daher auch im Bau ohne EXFAT_RW (17.12.2026). */
static void do_bmap(struct ifs_req __far *r)
{
    unsigned sh = 9 + S->csh;
    unsigned long ncl = (r->f.size >> sh) + ((r->f.size & ((1UL << sh) - 1)) != 0);
    unsigned long i, cl, sec, nl = 0;
    unsigned n = 0, k;
    r->f.cache_clus = 0;
    r->f.cache_pos &= ~FL_IDX;
    for (i = 0; i < ncl; i++) {
        if ((cl = fclus(&r->f, i << sh)) == 0)
            return;
        sec = clus_sec(cl);
        if (!n || sec != nl) {
            if (n < r->n) {
                k = r->off + n * 8;
                *(unsigned long __far *)MK_FP(r->sel, k) = i << S->csh;
                *(unsigned long __far *)MK_FP(r->sel, k + 4) = S->start + sec;
            }
            if (n < 0x7FFF)
                n++;
        }
        nl = sec + (1UL << S->csh);
    }
    r->result = n;
    r->status = 0;
}

static void do_read(struct ifs_req __far *r)
{
    struct ifs_file __far *f = &r->f;
    unsigned long pos = r->pos, cl;
    unsigned done = 0, o, n, k;
    unsigned char __far *d;

    if (get_valid(f))
        return;
    while (done < r->len && pos < f->size) {
        o = (unsigned)pos & 511;
        n = 512 - o;
        if (n > r->len - done)
            n = r->len - done;
        if ((unsigned long)n > f->size - pos)
            n = (unsigned)(f->size - pos);
        d = MK_FP(r->sel, r->off + done);
        if (pos >= S->vl) {                 /* hinter der gueltigen Laenge */
            for (k = 0; k < n; k++)
                d[k] = 0;
        } else {
            cl = fclus(f, pos);
            if (!cl)
                return;
            if (rd(clus_sec(cl) + ((pos >> 9) & ((1UL << S->csh) - 1))))
                return;
            far_cpy(d, dma() + o, n);
            if ((unsigned long)n > S->vl - pos)         /* Rest Nullen     */
                for (k = (unsigned)(S->vl - pos); k < n; k++)
                    d[k] = 0;
        }
        done += n;
        pos += n;
    }
    r->result = done;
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

static void request(void)
{
    struct ifs_req __far *r = IREQ;
    unsigned n;

    r->status = 1;
    if (r->start == 0)
        return;
    S = slot(r->dev, r->start);
    if (!S)
        return;
    S->busy = 1;
    cp_fetch();
    if (r->cmd == IFSM_PROBE) {
        if (mount() == 0) {
            r->result = (S->vflags >> 1) & 1;
            r->status = 0;
        }
        S->busy = 0;
        return;
    }
    if (r->cmd == IFSM_MOUNT && r->n == 1)
        S->ok = 0;
    if (!S->ok && mount()) {
        S->busy = 0;
        return;
    }
    S->err = 0;
    if (r->cmd >= IFSM_CREATE && r->cmd != IFSM_SPACE && r->cmd != IFSM_BMAP &&
        r->cmd != IFSM_STATE) {
        int k;
        if (r->cmd == IFSM_CLOSE && !(r->f.flags & (IFS_F_DIRTY | IFS_F_TIME | IFS_F_ATTR))) {
            r->status = 0;              /* nur gelesen                   */
            S->busy = 0;
            return;
        }
        if (!S->wok) {
            r->result = (unsigned short)IFS_WP;
            S->busy = 0;
            return;
        }
#ifdef EXFAT_RW
        S->now = r->ftime;
        k = write_cmd(r);
#else
        k = IFS_WP;                     /* nicht erreicht: wok ist 0     */
#endif
        if (sec_flush() | fs_flush() | bm_flush() || S->err)
            k = IFS_ERR;
        S->rc.first = 0;                /* READDIR-Merker neu aufsetzen  */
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
        if (walk(r->path, 0) || (S->ent.attr & ATTR_DIR))
            break;
        r->f.attr = S->ent.attr;
        r->f.first = S->ent.first;
        r->f.size = S->ent.size;
        r->f.fsdata = S->ent.valid;         /* gueltige Laenge          */
        r->f.dir_clus = S->dc.first | (S->dc.nofat ? 0x80000000UL : 0);
        r->f.dir_idx = (unsigned)S->ent.dpos;
        r->f.cache_clus = 0;
        r->f.cache_pos = (S->ent.nofat ? FL_NOFAT : 0) |
                         (S->ent.dpos > 0xFFFFUL || S->ent.size == 0xFFFFFFFFUL ?
                          FL_NOWR : 0) |  /* ueber 4 GB: nur lesen      */
                         (S->ent.valid >= S->ent.size ? FL_FULL : 0);
        r->status = 0;
        break;
    case IFSM_READ:
        do_read(r);
        break;
    case IFSM_READDIR:
        if (walk(r->path, 0) || !(S->ent.attr & ATTR_DIR) || nth(r->n))
            break;
        copy_name(r->de.name, S->ent.name, IFS_NAMELEN);
        make_alias((unsigned char *)S->ent.name, S->ent.nlen, S->ent.u, S->alias);
        if (S->ent.name[0] == '.' &&
            (S->ent.nlen == 1 || (S->ent.nlen == 2 && S->ent.name[1] == '.')))
            S->alias[0] = 0;                /* nicht ".a"                */
        copy_name(r->de.sname, S->alias, 13);
        r->de.attr = S->ent.attr;
        r->de.size = (S->ent.attr & ATTR_DIR) ? 0 : S->ent.size;
        r->de.date = (unsigned short)(S->ent.mtime >> 16);
        r->de.time = (unsigned short)S->ent.mtime;
        if (S->ent.lossy) {
            n = S->ent.nlen;
            devhlp(DH_UNINOTE, n, (unsigned)S->ent.name, (unsigned)S->ent.u);
        }
        r->status = 0;
        break;
    case IFSM_ISDIR:
        if (walk(r->path, 0) == 0 && (S->ent.attr & ATTR_DIR))
            r->status = 0;
        break;
    case IFSM_LABEL:
        if (r->n)
            break;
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
    case IFSM_BMAP:
        do_bmap(r);
        break;
    case IFSM_STATE:
#ifdef EXFAT_RW
        if (S->wok && do_state(r->n) == 0)
            r->status = 0;
#endif
        break;
    case IFSM_SPACE:
        if (!S->nfree_ok && count_free())
            break;
        r->f.size = S->csh >= 1 ? S->nfree << (S->csh - 1) : S->nfree >> 1;
        r->pos = (S->nfree >> (23 - S->csh)) ? 0xFFFFFFFFUL : S->nfree << (9 + S->csh);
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
        dputs("  exFAT f\x81r Plattenpartitionen und USB-Sticks");
#ifndef EXFAT_RW
        dputs(" (nur lesend)");
#endif
        dputs("\n");
        return;
    }
    request();
}
