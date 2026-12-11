/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EXFAT.IFS - exFAT fuer AT-DOS 6.6, nur lesend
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
    /* gefundener Eintrag */
    struct {
        unsigned short u[IFS_NAMELEN];
        unsigned       nlen;
        char           name[IFS_NAMELEN];
        unsigned char  lossy, attr, nofat;
        unsigned long  first, size, valid, mtime;
    } ent;
    struct cur    rc, fc, dc;           /* READDIR, Suchen, walk-Ziel    */
    unsigned long sec_no, fs_no;        /* welche Sektoren in sec, fs    */
    unsigned long tidx, tclus;          /* Merker fuer chain_at (Lesen)  */
    unsigned char sec[512];             /* Verzeichnissektor             */
    unsigned char fs[512];              /* FAT-Sektor                    */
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

/* FAT-Eintrag von Cluster c (naechster Cluster), CL_END bei Fehler */
static unsigned long fat_next(unsigned long c)
{
    unsigned long sec;
    if (c < 2 || c - 2 >= S->nclus)
        return CL_END;
    sec = S->fatoff + (c >> 7);
    if (S->fs_no != sec) {
        S->fs_no = 0;
        if (rd(sec))
            return CL_END;
        far_cpy(S->fs, dma(), 512);
        S->fs_no = sec;
    }
    return le32(S->fs + 4 * ((unsigned)c & 127));
}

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
        S->sec_no = 0;
        if (rd(sec))
            return 0;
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
        S->ent.size = le32(e + 28) ? 0xFFFFFFFFUL : le32(e + 24);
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
    unsigned k;
    static const char sig[] = "EXFAT   ";

    S->ok = 0;
    S->nsec = 0;
    S->sec_no = S->fs_no = 0;
    S->nfree_ok = 0;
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
    if (S->root < 2 || S->root - 2 >= S->nclus)
        return -1;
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
        }
        if (S->dc.pos > 256)
            break;
    }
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

    if (!S->bm_first)
        return -1;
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

/* ---- Dateien lesen ------------------------------------------------------ */
static void do_read(struct ifs_req __far *r)
{
    struct ifs_file __far *f = &r->f;
    unsigned long pos = r->pos, ci, cl;
    unsigned done = 0, o, n, k;
    unsigned char __far *d;

    while (done < r->len && pos < f->size) {
        o = (unsigned)pos & 511;
        n = 512 - o;
        if (n > r->len - done)
            n = r->len - done;
        if ((unsigned long)n > f->size - pos)
            n = (unsigned)(f->size - pos);
        d = MK_FP(r->sel, r->off + done);
        if (pos >= f->fsdata) {             /* hinter der gueltigen Laenge */
            for (k = 0; k < n; k++)
                d[k] = 0;
        } else {
            ci = pos >> (9 + S->csh);
            S->tidx = f->cache_pos;
            S->tclus = f->cache_clus;
            cl = chain_at(f->first, (unsigned char)f->dir_clus, ci, &S->tidx, &S->tclus);
            if (!cl)
                return;
            f->cache_pos = S->tidx;
            f->cache_clus = S->tclus;
            if (rd(clus_sec(cl) + ((pos >> 9) & ((1UL << S->csh) - 1))))
                return;
            far_cpy(d, dma() + o, n);
            if ((unsigned long)n > f->fsdata - pos)     /* Rest Nullen     */
                for (k = (unsigned)(f->fsdata - pos); k < n; k++)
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
            r->result = 0;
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
        r->f.dir_clus = S->ent.nofat;       /* zusammenhaengend         */
        r->f.cache_clus = 0;
        r->f.cache_pos = 0;
        r->f.dir_idx = 0;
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
        if (S->ent.name[0] == '.' && S->ent.nlen <= 2)
            S->alias[0] = 0;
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
        dputs("  exFAT f\x81r Plattenpartitionen, nur lesend\n");
        return;
    }
    request();
}
