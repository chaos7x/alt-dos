/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - ext2, ext3 und ext4 (Linux)
 *
 * Aufbau und Verfahren wie EXT.IFS der 6.x (ifs/ext.c, docs/EXT-SCHREIBEN.md),
 * neu geschrieben fuer den gemeinsamen Cache. Nummer einer Datei (fsnode.id) ist
 * ihr Inode; Bloecke sind hoechstens 4 KB und liegen damit in einer Seite.
 *
 * Geschrieben wird in commit: erst die Daten, dann alles Uebrige als eine
 * Transaktion ins Journal (ext3, ext4) und danach an seine Stelle. Ohne Journal
 * (ext2) kommen die Verzeichnisse danach und geloeschte Inodes zuletzt. Bloecke geloeschter und gekuerzter
 * Dateien werden erst frei, wenn das auf der Platte steht: bis dahin haengt der
 * Inode in der Waisenliste des Superblocks, wie bei Linux. Faellt der Strom aus,
 * raeumt die der naechste auf, der schreibt.
 *
 * Eine alte Kopie eines freigegebenen Metablocks darf nach einem Absturz nicht
 * ueber neue Daten zurueckkommen. Statt Widerrufe zu schreiben, wird das Journal
 * dann einmal geleert (jreset): alles darin steht schon an seiner Stelle.
 *
 * Extents, Pruefsummen und nicht eingerichtete Gruppen von ext4: ext4.h. */
#include "fs.h"
#include "nkapi.h"
#ifdef CONVERT
#include "conv/conv.h"
#endif

#define MAGIC        0xEF53
#define EXTENT_MAGIC 0xF30A
#define ROOT_INO     2
#define NONE         0xFFFFFFFFUL       /* bmap: Fehler */

/* Superblock (Byte 1024) */
#define SB_NFREE    12
#define SB_NIFREE   16
#define SB_MNT      52
#define SB_STATE    58
#define SB_COMPAT   92
#define SB_INCOMPAT 96
#define SB_ROCOMPAT 100
#define SB_LABEL    120
#define SB_JINO     0xE0
#define SB_ORPHAN   0xE8
#define INC_FILETYPE 2UL
#define INC_RECOVER  4UL
#define INC_64BIT    0x80UL
/* FILETYPE RECOVER EXTENTS 64BIT MMP FLEX_BG EA_INODE CSUM_SEED LARGEDIR
 * INLINE_DATA CASEFOLD: das laesst sich lesen */
#define INC_OK       0x2E7C6UL
#define CMP_JOURNAL  4UL
#define RO_SPARSE    1UL
#define RO_LARGE     2UL

/* Gruppe */
#define GD_BBM  0
#define GD_IBM  4
#define GD_ITAB 8
#define GD_NB   12
#define GD_NI   14
#define GD_ND   16

/* Inode */
#define I_MODE   0
#define I_SIZE   4
#define I_ATIME  8
#define I_CTIME  12
#define I_MTIME  16
#define I_DTIME  20
#define I_LINKS  26
#define I_BLOCKS 28
#define I_FLAGS  32
#define I_BLOCK  40
#define I_GEN    100
#define I_ACL    104
#define I_SIZEHI 108
#define I_XSIZE  128
#define IF_INDEX   0x1000UL
#define IF_EXTENTS 0x80000UL
#define IF_INLINE  0x10000000UL
#define S_IFMT  0xF000
#define S_IFDIR 0x4000
#define S_IFREG 0x8000
#define S_IFLNK 0xA000

/* fsnode.start */
#define N_BIG     1                     /* ab 4 GB: laesst sich nicht oeffnen */
#define N_SPECIAL 2                     /* Geraet, Pipe, Link ins Leere */

#define NHIT  4
#define NDIRP 16
#define NLATE 16
#define NFIN  12

struct ext {
    struct metapos m;                   /* m.err: warum etwas 0 lieferte */
    uint8_t sh, bshift, dshift, ishift; /* Block = 1 << sh Sektoren ... */
    uint8_t rw, jn, marked, wrote;      /* schreibbar, mit Journal, in Benutzung */
    uint8_t jempty, hsig, hturn, ndirp;
    uint32_t nblk, first, ngrp, bpg, ipg, isize, first_ino;
    uint32_t nfree, rblk;               /* freie Bloecke, davon fuer root */
    uint32_t hseed[4];
    uint32_t ib_ino, ib_flags;          /* Zeiger welches Inodes in ib stehen */
    uint32_t ib[15];
    /* zuletzt gefundene Namen: remove und rename bekommen nur die Datei, sie
     * kann aber mehrere haben, oder es war ein Link */
    struct hit { uint32_t dir, id, ino, blk, off; } hit[NHIT];
    uint32_t dirp[NDIRP];               /* ext2: Seiten mit geaenderten Verzeichnissen */
    /* ext2: geloeschte Dateien, deren Name noch auf der Platte steht. Erst wenn er
     * weg ist, darf auch der Inode als geloescht gelten */
    uint32_t late[NLATE], nlate;
    uint32_t nmeta;                     /* geaenderte Metaseiten, etwa */
    uint32_t pend;                      /* Bloecke, die mit dem naechsten commit frei werden */
    uint32_t gone;                      /* cut: freigegebene Bloecke */
    /* Journal: Bloecke 1 .. jmax-1 im Kreis, jused davon seit s_start */
    uint32_t jino, jmax, jfirst, jseq, jpos, jused;
    uint32_t jr_l, jr_p, jr_n;          /* zuletzt gesuchtes Stueck davon */
    uint8_t *jb;                        /* eine Seite: Deskriptor */
    /* ext4 */
    uint32_t uw;                        /* extent: dort liegt ein nie beschriebener Block */
    uint32_t inc, seed, jseed, jinc;    /* Startwerte der Pruefsummen; Merkmale des Journals */
    uint32_t *crc;                      /* Tabelle fuer crc32c */
    uint8_t sum, nfin, fkind[NFIN];     /* 1 = nur Gruppen, 2 = alles; welche noch fehlen */
    struct { uint32_t b, id; } fin[NFIN];
};
_Static_assert(sizeof(struct ext) <= 1016, "Vorrat fuer kmalloc");

#define EX(v) ((struct ext *)(v)->priv)

static uint32_t rd16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return *(const uint32_t *)p; }
static void wr16(uint8_t *p, uint32_t n) { *(uint16_t *)p = (uint16_t)n; }
static void wr32(uint8_t *p, uint32_t n) { *(uint32_t *)p = n; }
static uint32_t be32(const uint8_t *p) { return __builtin_bswap32(rd32(p)); }
static void put_be(uint8_t *p, uint32_t n) { wr32(p, __builtin_bswap32(n)); }

/* Block b; der Zeiger gilt bis zum naechsten Aufruf */
static const uint8_t *blk(struct volume *v, uint32_t b)
{
    struct ext *e = EX(v);
    if (b < e->nblk)
        return fs_sector(v, &e->m, b << e->sh);
    e->m.err = NK_E_IO;
    return 0;
}

/* dasselbe zum Aendern: ins Journal kommen immer ganze Bloecke */
static uint8_t *blk_w(struct volume *v, uint32_t b)
{
    struct ext *e = EX(v);
    if (!blk(v, b))
        return 0;
    if (!e->m.pg->dirty)
        e->nmeta++;
    return fs_sector_w(v, &e->m, b << e->sh, 1UL << e->sh);
}

/* Metabloecke mit Pruefsumme (ext4.h) */
enum { F_INODE = 1, F_GROUP, F_BBM, F_IBM, F_DIR, F_NODE, F_SB };
static void note(struct volume *v, uint32_t b, uint32_t kind, uint32_t id);

/* ... im Verzeichnis dir */
static uint8_t *dir_w(struct volume *v, uint32_t dir, uint32_t b)
{
    struct ext *e = EX(v);
    uint8_t *p;
    uint32_t i;
    note(v, b, F_DIR, dir);
    p = blk_w(v, b);
    for (i = 0; i < e->ndirp && e->dirp[i] != e->m.idx; i++)
        ;
    if (p && i == e->ndirp && i < NDIRP)
        e->dirp[e->ndirp++] = e->m.idx;
    return p;
}

static uint8_t *sb_w(struct volume *v)
{
    uint8_t *p;
    note(v, 1024 >> EX(v)->bshift, F_SB, 0);
    p = blk_w(v, 1024 >> EX(v)->bshift);
    return p ? p + (1024 & ((1UL << EX(v)->bshift) - 1)) : 0;
}

static uint8_t *group(struct volume *v, uint32_t g, int write)
{
    struct ext *e = EX(v);
    uint32_t b = e->first + 1 + (g << e->dshift >> e->bshift);
    uint8_t *p;
    if (write)
        note(v, b, F_GROUP, g);
    p = write ? blk_w(v, b) : (uint8_t *)blk(v, b);
    return p ? p + ((g << e->dshift) & ((1UL << e->bshift) - 1)) : 0;
}

static uint8_t *inode(struct volume *v, uint32_t ino, int write)
{
    struct ext *e = EX(v);
    uint32_t g = (ino - 1) / e->ipg, i = (ino - 1) % e->ipg, b;
    uint8_t *p;
    if (!ino || g >= e->ngrp) {
        e->m.err = NK_E_IO;
        return 0;
    }
    p = group(v, g, 0);
    if (!p)
        return 0;
    b = rd32(p + GD_ITAB) + (i << e->ishift >> e->bshift);
    if (write)
        note(v, b, F_INODE, ino);
    p = write ? blk_w(v, b) : (uint8_t *)blk(v, b);
    return p ? p + ((i << e->ishift) & ((1UL << e->bshift) - 1)) : 0;
}

/* --- Bloecke einer Datei -------------------------------------------------- */

static uint32_t extent(struct volume *v, uint32_t fb, uint32_t *run)
{
    struct ext *e = EX(v);
    const uint8_t *n = (const uint8_t *)e->ib, *x;
    uint32_t k, i, cnt, len, at, next = NONE;

    e->uw = 0;
    for (k = 0; n && k < 7; k++) {
        cnt = rd16(n + 2);
        if (rd16(n) != EXTENT_MAGIC || cnt > 340)
            break;
        /* letzter Eintrag, der nicht hinter fb anfaengt */
        for (i = 0; i < cnt && rd32(n + 12 + 12 * i) <= fb; i++)
            ;
        x = n + 12 * i;                 /* der dahinter: x + 12 */
        if (rd16(n + 6)) {
            if (!i)
                return 0;
            if (rd16(x + 8))
                break;
            if (i < cnt)
                next = rd32(x + 12);
            n = blk(v, rd32(x + 4));
            continue;
        }
        /* so lange ist das Loch */
        *run = (i < cnt ? rd32(x + 12) : next) - fb;
        if (!i)
            return 0;
        at = fb - rd32(x);
        len = rd16(x + 4);
        if (at < (len > 32768 ? len - 32768 : len)) {
            *run = (len > 32768 ? len - 32768 : len) - at;
            if (rd16(x + 6))
                break;
            if (len <= 32768)
                return rd32(x + 8) + at;
            e->uw = rd32(x + 8) + at;   /* belegt, aber noch nie geschrieben */
            return 0;
        }
        return 0;
    }
    if (n)
        e->m.err = NK_E_IO;
    return NONE;
}

static uint32_t run_in(const uint32_t *t, uint32_t i, uint32_t n, uint32_t *run)
{
    uint32_t b = t[i], k;
    for (k = 1; i + k < n && t[i + k] == (b ? b + k : 0); k++)
        ;
    *run = k;
    return b;
}

/* Bereich fb der Datei: 1 = einfach indirekt usw., *fb danach ab dort */
static uint32_t level(const struct ext *e, uint32_t *fb)
{
    uint32_t ps = e->bshift - 2U, lv;
    if (*fb < 12)
        return 0;
    *fb -= 12;
    for (lv = 1; lv < 3 && *fb >> (ps * lv); lv++)
        *fb -= 1UL << (ps * lv);
    return lv;
}

static int load_ib(struct volume *v, uint32_t ino)
{
    struct ext *e = EX(v);
    const uint8_t *p;
    if (e->ib_ino == ino)
        return 0;
    p = inode(v, ino, 0);
    if (!p)
        return e->m.err;
    memcpy(e->ib, p + I_BLOCK, 60);
    e->ib_flags = rd32(p + I_FLAGS);
    e->ib_ino = ino;
    return 0;
}

/* Block fb der Datei -> Block des Laufwerks, 0 = Luecke, NONE = Fehler;
 * *run: so viele folgen ebenso */
static uint32_t bmap(struct volume *v, uint32_t ino, uint32_t fb, uint32_t *run)
{
    struct ext *e = EX(v);
    uint32_t lv, b, ps = e->bshift - 2U, mask = (1UL << ps) - 1;

    *run = 1;
    if (load_ib(v, ino))
        return NONE;
    if (e->ib_flags & IF_EXTENTS)
        return extent(v, fb, run);
    lv = level(e, &fb);
    if (!lv)
        return run_in(e->ib, fb, 12, run);
    for (b = e->ib[11 + lv]; b && lv; lv--) {
        const uint32_t *t = (const uint32_t *)blk(v, b);
        if (!t)
            return NONE;
        if (lv == 1)
            return run_in(t, fb & mask, mask + 1, run);
        b = t[fb >> (ps * (lv - 1)) & mask];
    }
    *run = b ? 1 : mask + 1 - (fb & mask);
    return b;
}

static uint32_t blocks(const struct ext *e, uint32_t size)
{
    return (size >> e->bshift) + ((size & ((1UL << e->bshift) - 1)) != 0);
}
static uint32_t ino_of(const struct vnode *vn)
{
    return vn->n.id == ID_ROOT ? ROOT_INO : vn->n.id;
}

static int transfer(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg, int write)
{
    struct volume *v = vn->vol;
    struct ext *e = EX(v);
    uint32_t ps = PAGE_SHIFT - e->bshift, fb = idx << ps, end, got = 0, run, b, s, k;
    int r;

    if (vn->n.id == ID_META) {
        s = idx << 3;
        end = v->sectors > s ? v->sectors - s : 0;
        if (end > n << 3)
            end = n << 3;
        r = end ? v->dev->read(v->dev, v->start + s, end, pg, 0) : 0;
        if (!r)
            fs_tail(vn, idx, n, end, pg);
        return r;
    }
    r = load_ib(v, vn->n.id);
    if (r)
        return r;
    if (e->ib_flags & IF_INLINE) {      /* ext4: Inhalt im Inode */
        if (vn->n.size > 60)
            return NK_E_IO;
        if (!idx)
            memcpy(pg[0], e->ib, vn->n.size);
        fs_tail(vn, idx, n, 0, pg);
        if (!idx)
            memset((char *)pg[0] + vn->n.size, 0, PAGE_SIZE - vn->n.size);
        return 0;
    }
    end = blocks(e, vn->n.size);
    end = end > fb ? end - fb : 0;
    if (end > n << ps)
        end = n << ps;
    while (got < end) {
        b = bmap(v, vn->n.id, fb + got, &run);
        if (b == NONE)
            return e->m.err;
        if (run > end - got)
            run = end - got;
        s = got << e->sh;
        if (b) {
            if (b >= e->nblk || run > e->nblk - b)
                return NK_E_IO;
            if (write)
                e->wrote = 1;
            r = (write ? v->dev->write : v->dev->read)(v->dev,
                    v->start + (b << e->sh), run << e->sh, pg, s);
            if (r)
                return r;
        } else                          /* beim Schreiben: da sind nur Nullen */
            for (k = 0; !write && k < run << e->sh; k++)
                memset((char *)pg[(s + k) >> 3] + ((s + k) & 7) * 512, 0, 512);
        got += run;
    }
    if (!write)
        fs_tail(vn, idx, n, got << e->sh, pg);
    return 0;
}

static int ext_read(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    return transfer(vn, idx, n, pg, 0);
}
static int ext_write(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    return transfer(vn, idx, n, pg, 1);
}

/* --- Zeit ------------------------------------------------------------------ */

/* Zeit in ein Feld, dazu die Bits fuer nach 2038 daneben, wenn es sie gibt */
static void stamp(const struct ext *e, uint8_t *p, uint32_t off, uint32_t xoff, uint32_t u)
{
    wr32(p + off, u);
    if (e->isize > 128 && 128 + rd16(p + I_XSIZE) >= xoff + 4)
        wr32(p + xoff, u >> 31);        /* Epoche 1, sonst hiesse es 1901 */
}
static void touch(const struct ext *e, uint8_t *p, uint32_t u)
{
    stamp(e, p, I_MTIME, 0x88, u);
    stamp(e, p, I_CTIME, 0x84, u);
}

/* --- Verzeichnisse lesen ---------------------------------------------------- */

struct walk {
    uint32_t dir, nb, fb;               /* Bloecke, der aktuelle */
    uint32_t b, off, prev;              /* wo er liegt; prev = off: der erste */
};

static int walk_start(struct volume *v, struct walk *w, uint32_t dir)
{
    const uint8_t *p = inode(v, dir, 0);
    memset(w, 0, sizeof *w);
    w->dir = dir;
    if (!p)
        return EX(v)->m.err;
    if ((rd16(p) & S_IFMT) != S_IFDIR || rd32(p + I_FLAGS) & IF_INLINE)
        return NK_E_IO;
    w->nb = blocks(EX(v), rd32(p + I_SIZE));
    return 0;
}

/* Der naechste Eintrag, auch unbenutzte (Inode 0). 0: *r = 0 Ende, sonst Fehler */
static const uint8_t *walk_next(struct volume *v, struct walk *w, int *r)
{
    struct ext *e = EX(v);
    uint32_t bs = 1UL << e->bshift, l, run;
    const uint8_t *p;

    *r = 0;
    if (w->b) {
        p = blk(v, w->b);
        if (!p)
            goto kaputt;
        w->prev = w->off;
        w->off += rd16(p + w->off + 4);
        if (w->off == bs) {
            w->b = 0;
            w->fb++;
        }
    }
    while (!w->b) {
        if (w->fb >= w->nb)
            return 0;
        w->b = bmap(v, w->dir, w->fb, &run);
        w->off = w->prev = 0;
        if (w->b == NONE)
            goto kaputt;
        if (!w->b)                      /* Luecke */
            w->fb++;
    }
    p = blk(v, w->b);
    if (!p)
        goto kaputt;
    p += w->off;
    l = w->off + 8 <= bs ? rd16(p + 4) : 0;
    if (l >= 8 && !(l & 3) && w->off + l <= bs && (!rd32(p) || 8U + p[6] <= l))
        return p;
    e->m.err = NK_E_IO;
kaputt:
    w->b = 0;
    *r = e->m.err;
    return 0;
}

static int dots(const uint8_t *de)
{
    return de[8] == '.' && (de[6] == 1 || (de[6] == 2 && de[9] == '.'));
}

static int same_name(const char *a, uint32_t la, const char *b, uint32_t lb)
{
    while (la && lb)
        if (uni_up(utf8_get(&a, &la)) != uni_up(utf8_get(&b, &lb)))
            return 0;
    return la == lb;
}

/* Name im Verzeichnis: genau, bei egal auch mit anderer Gross-/Kleinschreibung.
 * h: wo er steht. 0 oder NK_E_* */
static int look(struct volume *v, uint32_t dir, const char *name, uint32_t len,
                int egal, struct hit *h)
{
    struct walk w;
    const uint8_t *p;
    int r = walk_start(v, &w, dir);

    h->ino = 0;
    while (!r && (p = walk_next(v, &w, &r)) != 0) {
        int genau;
        if (!rd32(p) || (egal && dots(p)))
            continue;
        genau = p[6] == len && !memcmp(p + 8, name, len);
        if (!genau && (!egal || h->ino || !same_name((const char *)p + 8, p[6], name, len)))
            continue;
        h->dir = dir;
        h->ino = rd32(p);
        h->blk = w.b;
        h->off = w.off;
        if (genau)
            break;
    }
    return r ? r : h->ino ? 0 : NK_E_NOTFOUND;
}

/* Text des Links hinten an s, das n Zeichen fasst. Laenge oder NK_E_* */
static int link_text(struct volume *v, uint32_t ino, char *s, uint32_t n)
{
    struct ext *e = EX(v);
    const uint8_t *p = inode(v, ino, 0);
    uint32_t l, b, run, fl;
    if (!p)
        return e->m.err;
    l = rd32(p + I_SIZE);
    fl = rd32(p + I_FLAGS);
    if (!l || l > n || l >> e->bshift)
        return NK_E_NOTFOUND;
    if (l < 60 && !(fl & IF_EXTENTS))
        memcpy(s, p + I_BLOCK, l);
    else {
        b = bmap(v, ino, 0, &run);
        p = b && b != NONE ? blk(v, b) : 0;
        if (!p)
            return NK_E_NOTFOUND;
        memcpy(s, p, l);
    }
    return (int)l;
}

static uint32_t mode(struct volume *v, uint32_t ino)
{
    const uint8_t *p = inode(v, ino, 0);
    return p ? rd16(p) & S_IFMT : 0;
}

/* Wohin zeigt der Link ino im Verzeichnis dir? *out = Inode. Absolute Links
 * gelten ab dem Stamm dieses Laufwerks. */
#define LTEXT 1000
static int follow(struct volume *v, uint32_t dir, uint32_t ino, uint32_t *out)
{
    char *t = kmalloc(LTEXT);
    uint32_t at = 0, n, l, tiefe = 0;   /* offen ist t[at .. n) */
    struct hit h;
    int r = t ? link_text(v, ino, t, LTEXT) : NK_E_NOMEM;

    n = r > 0 ? (uint32_t)r : 0;
    *out = dir;
    while (r >= 0 && at < n) {
        if (t[at] == '/') {
            if (!at++)
                *out = ROOT_INO;
            continue;
        }
        for (l = 0; at + l < n && t[at + l] != '/'; l++)
            ;
        r = look(v, *out, t + at, l, 0, &h);
        at += l;
        if (r)
            break;
        if (mode(v, h.ino) != S_IFLNK) {
            *out = h.ino;
            continue;
        }
        l = n - at;                     /* der Rest kommt hinter den neuen Text */
        if (++tiefe > 8) {
            r = NK_E_NOTFOUND;
            break;
        }
        memmove(t + LTEXT - l, t + at, l);
        r = link_text(v, h.ino, t, LTEXT - l);
        if (r < 0)
            break;
        memmove(t + r, t + LTEXT - l, l);
        n = (uint32_t)r + l;
        at = 0;
    }
    kfree(t);
    return r < 0 ? r : 0;
}

/* Angaben zum Inode; der eines Links steht fuer sein Ziel */
static int to_node(struct volume *v, uint32_t dir, uint32_t ino, struct fsnode *o)
{
    const uint8_t *p;
    uint32_t m = mode(v, ino);
    int r = 0;

    memset(o, 0, sizeof *o);
#ifdef CONVERT
    if (m == S_IFLNK) {                 /* nicht folgen: er bleibt zurueck */
        cv_seen |= CV_LINK;
        m = 0;
    }
#endif
    if (m == S_IFLNK) {
        uint32_t z;
        r = follow(v, dir, ino, &z);
        if (!r)
            ino = z;
        else if (r == NK_E_NOMEM)
            return r;
    }
    o->id = ino == ROOT_INO ? ID_ROOT : ino;
    p = inode(v, ino, 0);
    if (!p)
        return EX(v)->m.err;
    m = rd16(p);
    o->mtime = local_time(rd32(p + I_MTIME));
#ifdef CONVERT
    if (rd32(p + I_ACL) || (EX(v)->isize > 128 && rd16(p + 128) + 132U <= EX(v)->isize &&
                            rd32(p + 128 + rd16(p + 128)) == 0xEA020000UL))
        cv_seen |= CV_ATTR;
    if ((m & S_IFMT) == S_IFREG && rd16(p + I_LINKS) > 1)
        cv_seen |= CV_NAMES;
    if ((m & S_IFMT) != S_IFREG && (m & S_IFMT) != S_IFDIR && (m & S_IFMT) != S_IFLNK)
        cv_seen |= CV_SPECIAL;
#endif
    if ((m & S_IFMT) == S_IFDIR)
        o->attr = NKA_DIR;
    else if ((m & S_IFMT) == S_IFREG) {
        o->attr = NKA_ARCHIVE | (m & 0200 ? 0 : NKA_READONLY);
        o->size = rd32(p + I_SIZE);
        if (rd32(p + I_SIZEHI)) {
            o->size = ~0UL;
            o->start = N_BIG;
        }
    } else {
        o->attr = NKA_SYSTEM;
        o->start = N_SPECIAL;
    }
    if (!list_empty(&v->changed))       /* im RAM steht Neueres */
        vnode_peek(v, o->id, o);
    return 0;
}

static int ext_lookup(struct vnode *dir, const char *name, uint32_t len,
                      struct fsnode *out)
{
    struct volume *v = dir->vol;
    struct ext *e = EX(v);
    struct hit h;
    int r = look(v, ino_of(dir), name, len, 1, &h);
    if (!r)
        r = to_node(v, h.dir, h.ino, out);
    if (r)
        return r;
    h.id = out->id;
    memcpy(&e->hit[e->hturn++ % NHIT], &h, sizeof h);
    return 0;
}

/* *pos ist die Stelle im Verzeichnis, an der es weitergeht. Der Eintrag dort
 * kann inzwischen im vorigen aufgegangen sein, deshalb ab dem Blockanfang. */
static int ext_readdir(struct vnode *dir, uint32_t *pos, struct fsnode *out,
                       char *name)
{
    struct volume *v = dir->vol;
    struct ext *e = EX(v);
    struct walk w;
    const uint8_t *p;
    const char *q;
    uint32_t l, ino;
    int r = walk_start(v, &w, ino_of(dir));

    w.fb = *pos >> e->bshift;
    while (!r && (p = walk_next(v, &w, &r)) != 0) {
        uint32_t at = (w.fb << e->bshift) + w.off;
        ino = rd32(p);
        if (at < *pos || !ino || dots(p))
            continue;
        *pos = at + rd16(p + 4);
        for (l = p[6], q = (const char *)p + 8; l; )
            name += utf8_put(name, utf8_get(&q, &l));
        *name = 0;
        return to_node(v, w.dir, ino, out);
    }
    return r ? r : NK_E_NOTFOUND;
}

static int ext_open(struct vnode *vn, uint32_t flags)
{
    (void)flags;
    return vn->n.start ? NK_E_DENIED : 0;
}

#include "ext4.h"

/* --- Belegung ---------------------------------------------------------------- */

static int count(struct volume *v, uint32_t g, uint32_t field, int d)
{
    struct ext *e = EX(v);
    uint8_t *p = group(v, g, 1);
    if (!p)
        return e->m.err;
    wr16(p + field, rd16(p + field) + (uint32_t)d);
    if (field == GD_ND)
        return 0;
    p = sb_w(v);
    if (!p)
        return e->m.err;
    field = field == GD_NB ? SB_NFREE : SB_NIFREE;
    wr32(p + field, rd32(p + field) + (uint32_t)d);
    if (field == SB_NFREE)
        e->nfree += (uint32_t)d;
    return 0;
}

static uint32_t clear_bit(const uint8_t *p, uint32_t i, uint32_t end)
{
    while (i < end) {
        if (p[i >> 3] == 0xFF)
            i = (i | 7) + 1;
        else if (p[i >> 3] >> (i & 7) & 1)
            i++;
        else
            return i;
    }
    return end;
}

#ifdef CONVERT
#define INPLACE 0x80000000UL            /* in want: genau dort, auch wo Altes steht */
#endif
/* bis zu want Bloecke am Stueck, moeglichst ab goal */
static int alloc(struct volume *v, uint32_t goal, uint32_t want, uint32_t *out, uint32_t *got)
{
    struct ext *e = EX(v);
    uint32_t g, k, i, j, n, end, bm;
    const uint8_t *p;
    uint8_t *q;

    if (e->nfree <= e->rblk)
        return NK_E_FULL;
#ifdef CONVERT
    if ((want & ~INPLACE) > e->nfree - e->rblk)
#else
    if (want > e->nfree - e->rblk)
#endif
        want = e->nfree - e->rblk;
    if (goal < e->first || goal >= e->nblk)
        goal = e->first;
    g = (goal - e->first) / e->bpg;
    i = (goal - e->first) % e->bpg;
    for (k = 0; k <= e->ngrp; k++, i = 0, g = g + 1 < e->ngrp ? g + 1 : 0) {
        p = group(v, g, 0);
        if (!p)
            return e->m.err;
        if (!rd16(p + GD_NB))
            continue;
        bm = rd32(p + GD_BBM);
        if (e->sum && rd16(p + GD_FLAGS) & GF_BLK_UNINIT && init_blocks(v, g))
            return e->m.err;
        end = e->nblk - e->first - g * e->bpg;
        if (end > e->bpg)
            end = e->bpg;
        p = blk(v, bm);
        if (!p)
            return e->m.err;
        if (i < end && p[i >> 3] >> (i & 7) & 1) {      /* dort nicht: wo mehr frei ist */
            for (j = (i | 7) + 1; j < end && p[j >> 3]; j += 8)
                ;
            i = j < end ? j : clear_bit(p, i, end);
        } else
            i = clear_bit(p, i, end);
#ifdef CONVERT
        while (i < end && !(want & INPLACE) && cv_busy((e->first + g * e->bpg + i) << e->sh, 1UL << e->sh))
            i = clear_bit(p, i + 1, end);
#endif
        if (i >= end)
            continue;
        note(v, bm, F_BBM, g);
        q = blk_w(v, bm);
#ifdef CONVERT
        for (n = 0; n < (want & ~INPLACE) && i + n < end && !(q[(i + n) >> 3] >> ((i + n) & 7) & 1) &&
                    (!n || want & INPLACE ||
                     !cv_busy((e->first + g * e->bpg + i + n) << e->sh, 1UL << e->sh)); n++)
            q[(i + n) >> 3] |= (uint8_t)(1 << ((i + n) & 7));
        cv_mark((e->first + g * e->bpg + i) << e->sh, n << e->sh);
#else
        for (n = 0; n < want && i + n < end && !(q[(i + n) >> 3] >> ((i + n) & 7) & 1); n++)
            q[(i + n) >> 3] |= (uint8_t)(1 << ((i + n) & 7));
#endif
        *out = e->first + g * e->bpg + i;
        *got = n;
        return count(v, g, GD_NB, -(int)n);
    }
    return NK_E_FULL;
}

/* n Bloecke ab b frei. meta: was der Cache davon weiss, darf nicht mehr auf die
 * Platte, der Block gehoert gleich vielleicht einer Datei */
static int release(struct volume *v, uint32_t b, uint32_t n, int meta)
{
    struct ext *e = EX(v);
    int r = 0;

    if (meta)
        unnote(e, b);
    if (meta && blk(v, b))
        cache_clean(e->m.pg, (uint8_t)(((1U << (1U << e->sh)) - 1) << ((b << e->sh) & 7)));
    if (b <= e->first || b >= e->nblk || n > e->nblk - b)
        return NK_E_IO;
    while (!r && n) {
        uint32_t g = (b - e->first) / e->bpg, i = (b - e->first) % e->bpg, k, c = 0;
        uint8_t *p = group(v, g, 0);
        if (p) {
            uint32_t bm = rd32(p + GD_BBM);
            note(v, bm, F_BBM, g);
            p = blk_w(v, bm);
        }
        if (!p)
            return e->m.err;
        for (k = 0; k < n && i < e->bpg; k++, i++) {
            c += p[i >> 3] >> (i & 7) & 1;
            p[i >> 3] &= (uint8_t)~(1 << (i & 7));
        }
        b += k;
        n -= k;
        r = count(v, g, GD_NB, (int)c);
    }
    return r;
}

/* Inode belegen, moeglichst in der Gruppe des Verzeichnisses */
static int new_inode(struct volume *v, uint32_t dir, uint32_t *out)
{
    struct ext *e = EX(v);
    uint32_t g = (dir - 1) / e->ipg, k, i, bm;
    const uint8_t *p;

    for (k = 0; k < e->ngrp; k++, g = g + 1 < e->ngrp ? g + 1 : 0) {
        p = group(v, g, 0);
        if (!p)
            return e->m.err;
        if (!rd16(p + GD_NI))
            continue;
        bm = rd32(p + GD_IBM);
        i = e->sum ? rd16(p + GD_FLAGS) : 0;
        if ((i & GF_INO_UNINIT && init_inodes(v, g)) || (i & GF_BLK_UNINIT && init_blocks(v, g)))
            return e->m.err;
        p = blk(v, bm);
        if (!p)
            return e->m.err;
        i = clear_bit(p, g ? 0 : e->first_ino - 1, e->ipg);
        if (i == e->ipg)
            continue;
        note(v, bm, F_IBM, g);
        blk_w(v, bm)[i >> 3] |= (uint8_t)(1 << (i & 7));
        if (e->sum) {                   /* so viele hinten waren noch nie benutzt */
            uint8_t *q = group(v, g, 1);
            if (!q)
                return e->m.err;
            if (rd16(q + GD_UNUSED) > e->ipg - i - 1)
                wr16(q + GD_UNUSED, e->ipg - i - 1);
        }
        *out = g * e->ipg + i + 1;
        return count(v, g, GD_NI, -1);
    }
    return NK_E_FULL;
}

static int free_inode(struct volume *v, uint32_t ino)
{
    struct ext *e = EX(v);
    uint32_t g = (ino - 1) / e->ipg, i = (ino - 1) % e->ipg;
    uint8_t *p = inode(v, ino, 1);
    int dir, r;

    if (!p)
        return e->m.err;
    dir = (rd16(p) & S_IFMT) == S_IFDIR;
    wr32(p + I_DTIME, utc_time(now()));
    wr16(p + I_LINKS, 0);
    wr32(p + I_SIZE, 0);
    wr32(p + I_SIZEHI, 0);
    p = group(v, g, 0);
    if (p) {
        uint32_t bm = rd32(p + GD_IBM);
        note(v, bm, F_IBM, g);
        p = blk_w(v, bm);
    }
    if (!p)
        return e->m.err;
    p[i >> 3] &= (uint8_t)~(1 << (i & 7));
    r = count(v, g, GD_NI, 1);
    return r || !dir ? r : count(v, g, GD_ND, -1);
}

static int ext_space(struct volume *v, uint32_t *free_kb)
{
    struct ext *e = EX(v);
    uint32_t n = e->nfree + e->pend;
    *free_kb = n > e->rblk ? (n - e->rblk) << (e->bshift - 10) : 0;
    return 0;
}

static int add_blocks(struct volume *v, uint32_t ino, int n)
{
    uint8_t *p = inode(v, ino, 1);
    if (!p)
        return EX(v)->m.err;
    if (rd32(p + I_FLAGS) & (IF_EXTENTS | IF_HUGE)) {   /* da kann es ueber 2 TB gehen */
        uint64_t c = rd32(p + I_BLOCKS) | (uint64_t)rd16(p + 116) << 32;
        c += rd32(p + I_FLAGS) & IF_HUGE ? (uint64_t)(int64_t)n : (uint64_t)(int64_t)n << EX(v)->sh;
        wr32(p + I_BLOCKS, (uint32_t)c);
        wr16(p + 116, (uint32_t)(c >> 32));
        return 0;
    }
    wr32(p + I_BLOCKS, rd32(p + I_BLOCKS) + ((uint32_t)n << EX(v)->sh));
    return 0;
}

/* --- Belegen und Freigeben von Dateibloecken -------------------------------- */

/* n Bloecke der Datei ab fb liegen jetzt ab b; legt Zeigerbloecke an */
static int point(struct volume *v, uint32_t ino, uint32_t fb, uint32_t b, uint32_t n)
{
    struct ext *e = EX(v);
    uint32_t ps = e->bshift - 2U, mask = (1UL << ps) - 1;
    int r = 0;

    while (n) {
        uint32_t x = fb, lv = level(e, &x), slot = lv ? 11 + lv : x, in = 0, i, c, neu, g;
        uint32_t *t;
        for (;; lv--) {                 /* Zeiger slot im Inode oder in Block in */
            t = in ? (uint32_t *)blk_w(v, in) : (uint32_t *)inode(v, ino, 1);
            if (!t)
                return e->m.err;
            if (!in)
                t += I_BLOCK / 4;
            if (!lv)
                break;
            c = t[slot];
            if (!c) {
                r = alloc(v, b, 1, &neu, &g);
                if (r)
                    return r;
                t = (uint32_t *)blk_w(v, neu);
                if (!t)
                    return e->m.err;
                memset(t, 0, 1UL << e->bshift);
                t = in ? (uint32_t *)blk_w(v, in) : (uint32_t *)inode(v, ino, 1);
                if (!t)
                    return e->m.err;
                if (!in)
                    t += I_BLOCK / 4;
                t[slot] = c = neu;
                e->ib_ino = 0;
                r = add_blocks(v, ino, 1);
                if (r)
                    return r;
            }
            in = c;
            slot = x >> (ps * (lv - 1)) & mask;
        }
        for (i = 0; n && slot + i <= (in ? mask : 11); i++, n--)
            t[slot + i] = b++;
        fb += i;
        e->ib_ino = 0;
        r = add_blocks(v, ino, (int)i);
        if (r)
            return r;
    }
    return 0;
}

#ifdef CONVERT
static int release(struct volume *v, uint32_t b, uint32_t n, int meta);

/* Ist Block b frei? 1, 0 oder NK_E_* */
static int is_free(struct volume *v, uint32_t b)
{
    struct ext *e = EX(v);
    uint32_t g = (b - e->first) / e->bpg;
    const uint8_t *p = b < e->first || b >= e->nblk ? 0 : group(v, g, 0);
    if (!p)
        return b < e->first || b >= e->nblk ? 0 : e->m.err;
    if (e->sum && rd16(p + GD_FLAGS) & GF_BLK_UNINIT && init_blocks(v, g))
        return e->m.err;
    p = group(v, g, 0);
    p = p ? blk(v, rd32(p + GD_BBM)) : 0;
    b = (b - e->first) % e->bpg;
    return p ? !(p[b >> 3] >> (b & 7) & 1) : e->m.err;
}

/* Bloecke fuer den Inhalt der Datei: die, in denen er schon steht */
static int alloc_data(struct volume *v, uint32_t goal, uint32_t want, uint32_t *out, uint32_t *got)
{
    struct ext *e = EX(v);
    uint32_t n = want, s = cv_next(&n);
    int r = s ? is_free(v, s >> e->sh) : 0;
    if (r < 0)
        return r;
    if (r) {
        r = alloc(v, s >> e->sh, n | INPLACE, out, got);
        return r ? r : *out != s >> e->sh ? NK_E_IO : cv_got(s, *got, 1);
    }
    r = alloc(v, goal, s ? 1 : n, out, got);
    return r ? r : cv_got(*out << e->sh, *got, 0);
}
#endif

/* Alle Luecken von Block fb bis end belegen */
static int fill(struct volume *v, uint32_t ino, uint32_t fb, uint32_t end)
{
    struct ext *e = EX(v);
    uint32_t b, run, got, goal = 0;
    int r = 0;

    if (fb && fb < end) {
        goal = bmap(v, ino, fb - 1, &run);
        goal = goal && goal != NONE ? goal + 1 : 0;
    }
    if (!goal)
        goal = e->first + (ino - 1) / e->ipg * e->bpg;
    while (!r && fb < end) {
        b = bmap(v, ino, fb, &run);
        if (b == NONE)
            return e->m.err;
        if (run > end - fb)
            run = end - fb;
        if (!b && e->ib_flags & IF_EXTENTS && e->uw) {
            b = e->uw;
            if (run > 32768)
                run = 32768;
            r = x_point(v, ino, fb, b, run);
        } else if (!b) {
#ifdef CONVERT
            if (cv_dst)
                r = alloc_data(v, goal, run < 32768 ? run : 32768, &b, &got);
            else
#endif
            r = alloc(v, goal, run < 32768 ? run : 32768, &b, &got);
            if (!r) {
                r = e->ib_flags & IF_EXTENTS ? x_point(v, ino, fb, b, got) : point(v, ino, fb, b, got);
                if (r == NK_E_FULL)     /* wie weit point kam, sieht man an bmap */
                    for (; got; got--, b++, fb++)
                        if (!bmap(v, ino, fb, &run))
                            release(v, b, 1, 0);
            }
            run = got;
        }
        goal = b + run;
        fb += run;
    }
    return r;
}

static int tx(struct volume *v);

/* Zeigerblock b der Stufe lv (1 = zeigt auf Daten), der bei Block at der Datei
 * anfaengt: alles ab keep frei. ganz: er wird es danach auch */
static int cut(struct volume *v, uint32_t ino, uint32_t b, uint32_t lv, uint32_t at,
               uint32_t keep, int waise)
{
    struct ext *e = EX(v);
    uint32_t ps = e->bshift - 2U, i = 1UL << ps, per = 1UL << (ps * (lv - 1));
    uint32_t c, rb = 0, rn = 0;
    int r = 0, ganz = at >= keep;

    while (!r && i--) {
        const uint32_t *t = (const uint32_t *)blk(v, b);
        uint32_t fb = at + i * per;
        if (!t)
            return e->m.err;
        c = t[i];
        if (fb + per <= keep)
            break;
        if (!c)
            continue;
        if (lv > 1) {
            r = cut(v, ino, c, lv - 1, fb, keep, waise);
            if (r || fb < keep)
                continue;
            ((uint32_t *)blk_w(v, b))[i] = 0;
            r = release(v, c, 1, 1);
            e->gone++;
            if (!r && waise)
                r = must_tx(v);
            continue;
        }
        if (!ganz)
            ((uint32_t *)blk_w(v, b))[i] = 0;
        if (rn && c + 1 == rb) {
            rb--;
            rn++;
        } else {
            if (rn)
                r = release(v, rb, rn, 0);
            rb = c;
            rn = 1;
        }
        e->gone++;
    }
    return r || !rn ? r : release(v, rb, rn, 0);
}

static int settle(struct volume *v, uint32_t ino)       /* i_blocks nach cut */
{
    int r = add_blocks(v, ino, -(int)EX(v)->gone);
    EX(v)->gone = 0;
    return r;
}

/* Bloecke ab keep frei. waise: der Inode steht in der Waisenliste, zwischendurch
 * darf auf die Platte */
static int shrink(struct volume *v, uint32_t ino, uint32_t keep, int waise)
{
    struct ext *e = EX(v);
    uint32_t ps = e->bshift - 2U, at[4] = { 0, 12, 12 + (1UL << ps), 0 }, i, b;
    uint8_t *p;
    int r = 0;

    at[3] = at[2] + (1UL << (2 * ps));
    p = inode(v, ino, 0);
    if (!p)
        return e->m.err;
    if ((rd16(p) & S_IFMT) == S_IFLNK && !rd32(p + I_BLOCKS))
        return 0;                       /* da steht der Text des Links */
    if (rd32(p + I_FLAGS) & IF_EXTENTS)
        return x_shrink(v, ino, keep, waise);
    e->ib_ino = 0;
    e->gone = 0;
    for (i = 3; !r && i; i--) {
        p = inode(v, ino, 0);
        if (!p)
            return e->m.err;
        b = rd32(p + I_BLOCK + 4 * (11 + i));
        if (!b)
            continue;
        r = cut(v, ino, b, i, at[i], keep, waise);
        if (r || at[i] < keep)
            continue;
        p = inode(v, ino, 1);
        if (!p)
            return e->m.err;
        wr32(p + I_BLOCK + 4 * (11 + i), 0);
        r = release(v, b, 1, 1);
        e->gone++;
    }
    for (i = keep; !r && i < 12; i++) {
        p = inode(v, ino, 1);
        if (!p)
            return e->m.err;
        b = rd32(p + I_BLOCK + 4 * i);
        wr32(p + I_BLOCK + 4 * i, 0);
        if (b) {
            r = release(v, b, 1, 0);
            e->gone++;
        }
    }
    return r ? r : settle(v, ino);
}

/* --- Waisen ------------------------------------------------------------------- */

static int orphan(struct volume *v, uint32_t ino)
{
    uint8_t *p = sb_w(v);
    uint32_t next;
    if (!p)
        return EX(v)->m.err;
    next = rd32(p + SB_ORPHAN);
    wr32(p + SB_ORPHAN, ino);
    p = inode(v, ino, 1);
    if (!p)
        return EX(v)->m.err;
    wr32(p + I_DTIME, next);
    vol_wake(v);
    return 0;
}

static int jreset(struct volume *v);

static int reap(struct volume *v)
{
    struct ext *e = EX(v);
    uint32_t ino, next, links, acl;
    uint64_t big;
    int r = 0, meta = 0;

    for (;;) {
        uint8_t *p = (uint8_t *)fs_sector(v, &e->m, 2);
        if (!p)
            return e->m.err;
        ino = rd32(p + SB_ORPHAN);
        if (!ino)
            break;
        p = inode(v, ino, 0);
        if (!p)
            return e->m.err;
        next = rd32(p + I_DTIME);
        links = rd16(p + I_LINKS);
        acl = rd32(p + I_ACL);
        meta |= (rd16(p) & S_IFMT) != S_IFREG ||
                (rd32(p + I_FLAGS) & IF_EXTENTS ? rd16(p + I_BLOCK + 6) : rd32(p + I_BLOCK + 48) ||
                 rd32(p + I_BLOCK + 52) || rd32(p + I_BLOCK + 56));
        big = (rd32(p + I_SIZE) | (uint64_t)rd32(p + I_SIZEHI) << 32) + (1UL << e->bshift) - 1;
        big >>= e->bshift;
        r = shrink(v, ino, !links ? 0 : big < NONE ? (uint32_t)big : NONE, 1);
        if (!r && !links && acl) {      /* Rechte in einem eigenen Block, auch geteilt */
            p = blk_w(v, acl);
            if (!p)
                return e->m.err;
            if (rd32(p + 4) > 1)
                sum_xattr(e, p, acl, rd32(p + 4) - 1);
            else {
                meta = 1;
                r = release(v, acl, 1, 1);
            }
        }
        if (!r && links) {
            p = inode(v, ino, 1);
            if (!p)
                return e->m.err;
            wr32(p + I_DTIME, 0);
        } else if (!r)
            r = free_inode(v, ino);
        p = r ? 0 : sb_w(v);
        if (!p)
            return r ? r : e->m.err;
        wr32(p + SB_ORPHAN, next);
        r = must_tx(v);
        if (r)
            return r;
    }
    e->pend = 0;
    if (!list_empty(&v->mdirty))
        r = tx(v);
    return r || !meta ? r : jreset(v);
}

/* --- Auf die Platte: Journal ---------------------------------------------------- */

#define JBD_MAGIC 0xC03B3998UL
#define JI_REVOKE 1UL
#define JI_64BIT  2UL
#define JI_CSUM2  8UL
#define JI_CSUM3  0x10UL

static int barrier(struct volume *v)
{
    int r = EX(v)->wrote ? v->dev->flush(v->dev) : 0;
    EX(v)->wrote = 0;
    return r;
}

/* n Sektoren aus der Seite pg ab Sektor o darin */
static int raw(struct volume *v, uint32_t s, uint32_t n, void *pg, uint32_t o)
{
    EX(v)->wrote = 1;
    return v->dev->write(v->dev, v->start + s, n, &pg, o);
}

/* Block pos des Journals auf der Platte, 0 = Fehler */
static uint32_t jmap(struct volume *v, uint32_t pos)
{
    struct ext *e = EX(v);
    uint32_t b, run;
    if (pos - e->jr_l < e->jr_n)
        return e->jr_p + (pos - e->jr_l);
    b = bmap(v, e->jino, pos, &run);
    if (!b || b == NONE)
        return 0;
    e->jr_l = pos;
    e->jr_p = b;
    e->jr_n = run;
    return b;
}

/* Journal-Superblock: ab start gilt es, 0 = leer. Am Journal vorbei */
static int jsb(struct volume *v, uint32_t start)
{
    struct ext *e = EX(v);
    uint32_t b = jmap(v, 0);
    uint8_t *p = b ? (uint8_t *)blk(v, b) : 0;
    if (!p)
        return NK_E_IO;
    put_be(p + 0x18, e->jseq);
    put_be(p + 0x1C, start);
    if (e->jinc & JI_CSUM3)
        put_be(p + 0xFC, crc_hole(e, ~0UL, p, 1024, 0xFC, 4));
    e->jempty = !start;
    e->jused = 0;
    return raw(v, b << e->sh, 1, hal_p2v(e->m.pg->phys), (b << e->sh) & 7);
}

/* Alles im Journal steht an seiner Stelle, es ist leer */
static int jreset(struct volume *v)
{
    int r = 0;
    if (EX(v)->jn && !EX(v)->jempty) {
        r = barrier(v);
        if (!r)
            r = jsb(v, 0);
        if (!r)
            r = barrier(v);
    }
    return r;
}

/* Geaenderte Metabloecke an ihre Stelle, hoechstens max; dirs: auch die
 * Verzeichnisse, 2 = nur die Seite nur */
static int place(struct volume *v, uint32_t max, int dirs, uint32_t nur)
{
    struct ext *e = EX(v);
    struct list *l, *n;
    int r = 0;
    for (l = v->mdirty.next; !r && max && l != &v->mdirty; l = n) {
        struct cpage *p = list_entry(l, struct cpage, lru);
        void *pg = hal_p2v(p->phys);
        uint32_t m = p->dirty, i, k, bn = 1UL << e->sh, s = p->idx << 3;
        n = l->next;
        if (dirs == 2 && p->idx != nur)
            continue;
        for (i = 0; !dirs && i < e->ndirp; i++)
            if (e->dirp[i] == p->idx)
                break;
        if (!dirs && i < e->ndirp)
            continue;
        for (i = 0; !r && max && i < 8; i += k ? k : bn) {
            for (k = 0; max && i + k < 8 && m >> (i + k) & 1; k += bn)
                max--;
            if (!k)
                continue;
            r = raw(v, s + i, k, pg, i);
            if (!r)
                cache_clean(p, (uint8_t)(((1UL << k) - 1) << i));
        }
    }
    return r;
}

static uint32_t jnext(struct ext *e)
{
    uint32_t p = e->jpos;
    e->jpos = p + 1 < e->jmax ? p + 1 : e->jfirst;
    e->jused++;
    return p;
}

static void jhead(struct ext *e, uint32_t kind)
{
    memset(e->jb, 0, 1UL << e->bshift);
    put_be(e->jb, JBD_MAGIC);
    put_be(e->jb + 4, kind);
    put_be(e->jb + 8, e->jseq);
}

/* Alle geaenderten Metabloecke als Transaktion. Passen sie nicht auf einmal ins
 * Journal, werden es mehrere, jede fuer sich stimmt. */
static int tx(struct volume *v)
{
    struct ext *e = EX(v);
    uint32_t bs = 1UL << e->bshift, bn = 1UL << e->sh, max, n, k, i, b, need;
    uint32_t sum = e->jinc & JI_CSUM3, tsz = sum ? 16 : e->jinc & JI_64BIT ? 12 : 8;
    uint32_t tags = (bs - 28 - (sum ? 4 : 0)) / tsz, sseq;
    struct list *l;
    uint8_t *tag;
    int r = 0;

    seal(v);
    if (!e->jn) {
        r = place(v, NONE, 0, 0);
        if (!r)
            r = barrier(v);
        for (i = 0; !r && i < e->ndirp; i++)
            r = place(v, NONE, 2, e->dirp[i]);  /* der Reihe nach, siehe ext_rename */
        if (!r)
            r = barrier(v);
    }
    max = e->jmax / 2;
    while (!r && !list_empty(&v->mdirty)) {
        n = 0;
        for (l = v->mdirty.next; n < max && l != &v->mdirty; l = l->next)
            for (i = 0; n < max && i < 8; i += bn)
                n += list_entry(l, struct cpage, lru)->dirty >> i & 1;
        need = n + n / tags + 2;
        if (e->jempty)
            r = jsb(v, e->jpos);
        else if (e->jused + need > e->jmax - e->jfirst) {
            r = barrier(v);             /* das Bisherige wird ueberschrieben */
            if (!r)
                r = jsb(v, e->jpos);
            if (!r)
                r = barrier(v);
        }
        i = __builtin_bswap32(e->jseq);
        sseq = sum ? crc32c(e, e->jseed, &i, 4) : 0;
        for (k = 0, tag = 0, l = v->mdirty.next; !r && k < n; l = l->next) {
            struct cpage *p = list_entry(l, struct cpage, lru);
            uint8_t *pg = hal_p2v(p->phys);
            for (i = 0; !r && k < n && i < 8; i += bn) {
                uint32_t esc;
                if (!(p->dirty >> i & 1))
                    continue;
                if (!tag) {             /* Deskriptor: welche Bloecke folgen */
                    uint32_t j, left = n - k < tags ? n - k : tags, dp = e->jpos, kk = 0;
                    struct list *ll = l;
                    uint32_t ii = i;
                    jhead(e, 1);
                    tag = e->jb + 12;
                    for (j = 0; j < left; ll = ll->next, ii = 0) {
                        struct cpage *q = list_entry(ll, struct cpage, lru);
                        for (; j < left && ii < 8; ii += bn) {
                            if (!(q->dirty >> ii & 1))
                                continue;
                            put_be(tag, ((q->idx << 3) + ii) >> e->sh);
                            const uint8_t *qp = (uint8_t *)hal_p2v(q->phys) + ii * 512;
                            esc = be32(qp) == JBD_MAGIC;
                            put_be(tag + 4, esc | (kk ? 2 : 0) | (j + 1 == left ? 8 : 0));
                            if (sum)    /* so, wie der Block im Journal steht */
                                put_be(tag + 12, esc ? crc_hole(e, sseq, qp, bs, 0, 4) :
                                                       crc32c(e, sseq, qp, bs));
                            tag += tsz + (kk++ ? 0 : 16);       /* hinter dem ersten die UUID: 0 */
                            j++;
                        }
                    }
                    if (sum)
                        put_be(e->jb + bs - 4, crc32c(e, e->jseed, e->jb, bs));
                    b = jmap(v, dp);
                    r = b ? raw(v, b << e->sh, bn, e->jb, 0) : NK_E_IO;
                    jnext(e);
                    tag = e->jb;
                    need = left;        /* so viele bis zum naechsten */
                }
                b = r ? 0 : jmap(v, jnext(e));
                if (!b) {
                    r = r ? r : NK_E_IO;
                    break;
                }
                esc = be32(pg + i * 512) == JBD_MAGIC;
                if (esc)
                    wr32(pg + i * 512, 0);
                r = raw(v, b << e->sh, bn, pg, i);
                if (esc)
                    put_be(pg + i * 512, JBD_MAGIC);
                k++;
                if (!--need)
                    tag = 0;
            }
        }
        if (!r)
            r = barrier(v);
        if (r)
            break;
        jhead(e, 2);                    /* ab hier gilt sie */
        if (sum)
            put_be(e->jb + 16, crc32c(e, e->jseed, e->jb, bs));
        b = jmap(v, jnext(e));
        r = b ? raw(v, b << e->sh, bn, e->jb, 0) : NK_E_IO;
        if (!r)
            r = barrier(v);
        e->jseq++;
        if (!r)
            r = place(v, n, 1, 0);
    }
    e->nmeta = e->ndirp = 0;
    return r;
}

/* Wartet viel? */
static int much(const struct ext *e)
{
    uint32_t lim = e->jn ? e->jmax >> (5 - e->sh) : 128;       /* ein Viertel */
    return e->nmeta >= (lim < 4 ? 4 : lim > 128 ? 128 : lim) || e->ndirp > NDIRP / 2 ||
           e->nlate > NLATE / 2;
}
static int must_tx(struct volume *v)
{
    return much(EX(v)) ? tx(v) : 0;
}

static int put_inode(struct volume *v, const struct fsnode *n)
{
    struct ext *e = EX(v);
    uint8_t *p = inode(v, n->id == ID_ROOT ? ROOT_INO : n->id, 1), *s;
    uint32_t m;
    if (!p)
        return e->m.err;
    m = rd16(p);
    if ((m & S_IFMT) == S_IFREG) {
        wr32(p + I_SIZE, n->size);
        if (n->attr & NKA_READONLY)
            m &= ~0222U;
        else if (!(m & 0200))
            m |= 0200 | (m & 040 ? 020 : 0);
        wr16(p, m);
    }
    touch(e, p, utc_time(n->mtime));
    if (n->size >> 31 && (m & S_IFMT) == S_IFREG) {
        s = sb_w(v);
        if (!s)
            return e->m.err;
        wr32(s + SB_ROCOMPAT, rd32(s + SB_ROCOMPAT) | RO_LARGE);
    }
    return 0;
}

static int ext_commit(struct volume *v)
{
    struct ext *e = EX(v);
    int r;

    if (v->failed)
        return NK_E_IO;
    if (!e->marked)
        return 0;
    r = cache_flush(v);
    while (!r && !list_empty(&v->changed)) {
        struct vnode *vn = list_entry(v->changed.next, struct vnode, chg);
        r = put_inode(v, &vn->n);
        if (!r)
            vnode_same(vn);
    }
    if (!r && !list_empty(&v->mdirty)) {
        r = tx(v);
        while (!r && e->nlate) {
            uint32_t ino = e->late[--e->nlate];
            uint8_t *p = inode(v, ino, 1);
            if (p)
                wr16(p + I_LINKS, 0);
            r = p ? orphan(v, ino) : e->m.err;
        }
        if (!r)
            r = reap(v);
    } else if (!r)
        r = barrier(v);
    if (r == NK_E_IO)
        cache_discard(v);
    return r;
}

/* Den Superblock allein aendern, am Journal vorbei */
static int state(struct volume *v, int busy)
{
    uint8_t *p = sb_w(v);
    int r;
    if (!p)
        return EX(v)->m.err;
    if (EX(v)->jn)
        wr32(p + SB_INCOMPAT, busy ? rd32(p + SB_INCOMPAT) | INC_RECOVER
                                   : rd32(p + SB_INCOMPAT) & ~INC_RECOVER);
    else
        wr16(p + SB_STATE, busy ? rd16(p + SB_STATE) & ~1U : rd16(p + SB_STATE) | 1);
    if (busy)
        wr16(p + SB_MNT, rd16(p + SB_MNT) + 1);
    wr32(p + 44 + (busy ? 0 : 4), utc_time(now()));  /* eingehaengt, geschrieben */
    seal(v);
    r = place(v, NONE, 1, 0);
    return r ? r : barrier(v);
}

static int ext_prepare(struct volume *v)
{
    struct ext *e = EX(v);
    uint32_t page;
    int r;

    if (v->failed)
        return NK_E_IO;
    if (v->dev->ro || !e->rw)
        return NK_E_DENIED;
    if (e->marked)
        return much(e) ? ext_commit(v) : 0;
    if (e->jn && !e->jb) {
        page = page_alloc();
        if (page == NOPAGE)
            return NK_E_NOMEM;
        e->jb = hal_p2v(page);
    }
    r = state(v, 1);
    if (!r) {
        e->marked = 1;
        r = reap(v);                    /* Reste eines Stromausfalls */
    }
    if (r == NK_E_IO)
        cache_discard(v);
    return r;
}

static void drop_buf(struct ext *e)
{
    if (e->jb)
        page_free(hal_v2p(e->jb));
    e->jb = 0;
    e->nfin = 0;
}

static void ext_clean(struct volume *v)
{
    struct ext *e = EX(v);
    if (!e->marked || v->failed || ext_commit(v) || v->lost || jreset(v) || state(v, 0))
        return;
    e->marked = 0;
    drop_buf(e);
}

/* --- Dateien aendern -------------------------------------------------------------- */

/* Gleich werden etwa n Bloecke gebraucht: reicht es erst mit denen, die noch
 * zurueckgestellt sind? */
static int room(struct volume *v, uint32_t n)
{
    struct ext *e = EX(v);
    return e->pend && e->nfree < e->rblk + n + (n >> 7) + 8 ? ext_commit(v) : 0;
}

static int ext_extend(struct vnode *vn, uint32_t size)
{
    struct volume *v = vn->vol;
    struct ext *e = EX(v);
    uint32_t old = blocks(e, vn->n.size), end = blocks(e, size);
    int r;

    if (vn->end_c && vn->end_i >= end)
        return 0;
    r = room(v, end - old);
    if (r)
        return r;
    /* geschrieben wird die ganze Seite, in der die Datei bisher endete */
    r = fill(v, vn->n.id, vn->n.size >> PAGE_SHIFT << (PAGE_SHIFT - e->bshift), end);
    if (r == NK_E_FULL) {
        vn->end_c = 0;
        shrink(v, vn->n.id, old, 0);
    } else {
        vn->end_i = end;
        vn->end_c = !r;
    }
    return r;
}

static int ext_fill(struct vnode *vn, uint32_t at, uint32_t end)
{
    struct ext *e = EX(vn->vol);
    uint32_t ps = PAGE_SHIFT - e->bshift, b = ((end - 1) >> PAGE_SHIFT) + 1, max;
    int r;
    b = b << ps;
    max = blocks(e, vn->n.size);
    r = room(vn->vol, b - (at >> e->bshift));
    return r ? r : fill(vn->vol, vn->n.id, at >> PAGE_SHIFT << ps, b < max ? b : max);
}

/* Die Bloecke der Datei an einen neuen, namenlosen Inode haengen: sie ist sofort
 * leer, frei werden sie mit dem naechsten commit */
static int empty(struct volume *v, uint32_t ino)
{
    struct ext *e = EX(v);
    uint32_t c, acl;
    uint8_t *p, t[I_XSIZE];
    int r = new_inode(v, ino, &c);

    if (r)
        return r;
    p = inode(v, ino, 1);
    if (!p)
        return e->m.err;
    memcpy(t, p, sizeof t);
    acl = rd32(t + I_ACL) ? 1UL << e->sh : 0;
    memset(p + I_BLOCK, 0, 60);
    if (rd32(t + I_FLAGS) & IF_EXTENTS)
        x_head(p + I_BLOCK, 0, 4, 0);
    e->pend += rd32(t + I_FLAGS) & IF_HUGE ? rd32(t + I_BLOCKS) : (rd32(t + I_BLOCKS) - acl) >> e->sh;
    wr32(p + I_BLOCKS, acl);
    wr32(p + I_SIZE, 0);
    e->ib_ino = 0;
    p = inode(v, c, 1);
    if (!p)
        return e->m.err;
    memset(p, 0, e->isize);
    memcpy(p, t, sizeof t);
    wr32(p + I_BLOCKS, rd32(t + I_BLOCKS) - acl);
    wr32(p + I_ACL, 0);
    wr16(p + I_LINKS, 0);
    return orphan(v, c);
}

static int ext_truncate(struct vnode *vn, uint32_t size)
{
    struct volume *v = vn->vol;
    uint32_t old = blocks(EX(v), vn->n.size);
    int r;

    vn->end_c = 0;
    vn->n.size = size;
    vnode_changed(vn);
    if (blocks(EX(v), size) == old)
        return 0;
    r = size ? NK_E_FULL : empty(v, vn->n.id);
    if (r != NK_E_FULL)
        return r;
    /* ein Teil bleibt: der Inode selbst kommt in die Liste, reap kuerzt ihn */
    r = orphan(v, vn->n.id);
    return r ? r : ext_commit(v);
}

/* --- Namen -------------------------------------------------------------------------- */

static int good_name(const char *name, uint32_t len)
{
    static const char nein[] = "\"*/:<>?\\|";
    uint32_t i, n = len;
    const char *q = name;
    if (!len || len > 255 || name[len - 1] == '.' || name[len - 1] == ' ')
        return NK_E_ARG;
    while (n) {
        uint16_t u = utf8_get(&q, &n);
        for (i = 0; nein[i]; i++)
            if (u < ' ' || u == 0xFFFD || u == (uint8_t)nein[i])
                return NK_E_ARG;
    }
    return 0;
}

static uint32_t rol(uint32_t x, int s) { return x << s | x >> (32 - s); }

/* Name -> n Woerter, wie es der Index von Linux rechnet */
static void hash_words(const struct ext *e, const uint8_t *p, uint32_t len, uint32_t *x, int n)
{
    uint32_t pad = (len | len << 8) * 0x10001, val = pad, i;
    if (len > (uint32_t)n * 4)
        len = (uint32_t)n * 4;
    for (i = 0; i < len; i++) {
        val = (uint32_t)(e->hsig ? (int)(int8_t)p[i] : (int)p[i]) + (val << 8);
        if ((i & 3) == 3) {
            *x++ = val;
            val = pad;
            n--;
        }
    }
    if (--n >= 0)
        *x++ = val;
    while (--n >= 0)
        *x++ = pad;
}

static void half_md4(uint32_t *s, const uint32_t *x)
{
    static const uint8_t ord[3][8] = {
        { 0, 1, 2, 3, 4, 5, 6, 7 }, { 1, 3, 5, 7, 0, 2, 4, 6 }, { 3, 7, 2, 6, 1, 5, 0, 4 }
    }, rot[3][4] = { { 3, 7, 11, 19 }, { 3, 5, 9, 13 }, { 3, 9, 11, 15 } };
    static const uint32_t add[3] = { 0, 0x5A827999, 0x6ED9EBA1 };
    uint32_t t[4], r, i;
    memcpy(t, s, 16);
    for (r = 0; r < 3; r++)
        for (i = 0; i < 8; i++) {
            uint32_t *a = &t[(4 - i) & 3], b = t[(5 - i) & 3], c = t[(6 - i) & 3], d = t[(7 - i) & 3];
            uint32_t f = !r ? d ^ (b & (c ^ d)) : r == 1 ? (b & c) + ((b ^ c) & d) : b ^ c ^ d;
            *a = rol(*a + f + x[ord[r][i]] + add[r], rot[r][i & 3]);
        }
    for (i = 0; i < 4; i++)
        s[i] += t[i];
}

static void tea(uint32_t *s, const uint32_t *x)
{
    uint32_t sum = 0, a = s[0], b = s[1], n;
    for (n = 0; n < 16; n++) {
        sum += 0x9E3779B9;
        a += ((b << 4) + x[0]) ^ (b + sum) ^ ((b >> 5) + x[1]);
        b += ((a << 4) + x[2]) ^ (a + sum) ^ ((a >> 5) + x[3]);
    }
    s[0] += a;
    s[1] += b;
}

static uint32_t hash_name(const struct ext *e, const char *name, uint32_t len, uint32_t ver)
{
    static const uint32_t start[4] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476 };
    const uint8_t *p = (const uint8_t *)name;
    uint32_t s[4], x[8], h, h0 = 0x12A3FE2D, h1 = 0x37ABE8F9;
    int n = ver == 1 ? 32 : 16, l = (int)len;

    memcpy(s, e->hseed[0] | e->hseed[1] | e->hseed[2] | e->hseed[3] ? e->hseed : start, 16);
    if (!ver) {
        for (; l > 0; l--, p++) {
            h = h1 + (h0 ^ (uint32_t)((e->hsig ? (int)(int8_t)*p : (int)*p) * 7152373));
            if (h & 0x80000000UL)
                h -= 0x7FFFFFFF;
            h1 = h0;
            h0 = h;
        }
        h = h0 << 1;
    } else {
        do {
            hash_words(e, p, (uint32_t)l, x, n / 4);
            if (ver == 1)
                half_md4(s, x);
            else
                tea(s, x);
            l -= n;
            p += n;
        } while (l > 0);
        h = s[ver == 1];
    }
    h &= ~1UL;
    return h == 0xFFFFFFFEUL ? 0xFFFFFFFCUL : h;
}

/* In welchen Block des Verzeichnisses mit Index gehoert der Name? NONE = der
 * Index ist nicht zu gebrauchen */
static uint32_t leaf(struct volume *v, uint32_t dir, const char *name, uint32_t len)
{
    struct ext *e = EX(v);
    uint32_t b, run, h, lv, lvs, i, cnt, at = 32, lb;
    const uint8_t *p;

    b = bmap(v, dir, 0, &run);
    p = b && b != NONE ? blk(v, b) : 0;
    if (!p || rd32(p + 24) || p[28] > 2 || p[29] != 8 || p[30] > 2)
        return NONE;
    lvs = p[30];
    h = hash_name(e, name, len, p[28]);
    for (lv = 0;; lv++) {
        cnt = rd16(p + at + 2);
        if (!cnt || cnt > rd16(p + at) || at + 8 * cnt > 1UL << e->bshift)
            return NONE;
        for (i = 1; i < cnt && rd32(p + at + 8 * i) <= h; i++)
            ;
        lb = rd32(p + at + 8 * (i - 1) + 4) & 0x0FFFFFFF;
        if (lv == lvs)
            return lb;
        b = bmap(v, dir, lb, &run);
        p = b && b != NONE ? blk(v, b) : 0;
        if (!p)
            return NONE;
        at = 8;
    }
}

static void put_de(uint8_t *p, uint32_t ino, uint32_t rl, const char *name, uint32_t len, uint8_t ft)
{
    wr32(p, ino);
    wr16(p + 4, rl);
    p[6] = (uint8_t)len;
    p[7] = ft;
    memcpy(p + 8, name, len);
}

/* Platz im Block, den w gerade beginnt? 1 = eingetragen, 0 = nein */
static int squeeze(struct volume *v, struct walk *w, uint32_t blocks, uint32_t ino,
                   const char *name, uint32_t len, uint8_t ft)
{
    uint32_t need = (8 + len + 3) & ~3UL, have, l, fb = w->fb;
    const uint8_t *p;
    uint8_t *q;
    int r = 0;
    while ((p = walk_next(v, w, &r)) != 0 && w->fb - fb < blocks) {
        l = rd16(p + 4);
        have = rd32(p) ? (8U + p[6] + 3) & ~3UL : 0;
        if (l < have + need || (!w->off ? 0 : p[7] == 0xDE && w->off + 12 == 1UL << EX(v)->bshift && !have))
            continue;                   /* 0xDE: da steht die Pruefsumme */
        q = dir_w(v, w->dir, w->b);
        if (!q)
            return EX(v)->m.err;
        q += w->off;
        if (have)
            wr16(q + 4, have);
        put_de(q + have, ino, l - have, name, len, ft);
        return 1;
    }
    return r;
}

/* Neuer Block eines Verzeichnisses, leer: so viel davon ist fuer Namen da */
static uint32_t tail(const struct ext *e, uint8_t *p)
{
    uint32_t bs = 1UL << e->bshift;
    if (e->sum < 2)
        return bs;
    wr32(p + bs - 12, 0);
    wr32(p + bs - 8, 0xDE00000CUL);
    return bs - 12;
}

/* Den Index aufgeben: seine Bloecke werden leere Namensbloecke. Mit Pruefsummen muss
 * jeder hinten Platz dafuer haben, ohne genuegt es, dass sie schon so aussehen */
static int no_index(struct volume *v, uint32_t dir, uint32_t nb)
{
    struct ext *e = EX(v);
    uint32_t fb, b, run, bs = 1UL << e->bshift, o;
    uint8_t *p;
    for (fb = 0; fb < nb; fb++) {
        b = bmap(v, dir, fb, &run);
        if (!b)
            continue;
        p = b != NONE ? (uint8_t *)blk(v, b) : 0;
        if (!p)
            return e->m.err;
        if (fb && (rd32(p) || rd16(p + 4) != bs))
            continue;
        p = dir_w(v, dir, b);
        if (!p)
            return e->m.err;
        o = fb ? 0 : 12;
        memset(p + o + (fb ? 8 : 12), 0, bs - o - (fb ? 8 : 12));
        wr16(p + o + 4, tail(e, p) - o);
    }
    return 0;
}

static int dir_touch(struct volume *v, uint32_t dir, int links)
{
    uint8_t *p = inode(v, dir, 1);
    if (!p)
        return EX(v)->m.err;
    touch(EX(v), p, utc_time(now()));
    if (rd16(p + I_LINKS) > 1)          /* 1: ext4 zaehlt nicht mehr mit */
        wr16(p + I_LINKS, rd16(p + I_LINKS) + (uint32_t)links);
    return 0;
}

static int dir_add(struct volume *v, uint32_t dir, uint32_t ino, const char *name,
                   uint32_t len, uint8_t ft)
{
    struct ext *e = EX(v);
    struct walk w;
    uint32_t nb, lb, b, run;
    uint8_t *p;
    int r = walk_start(v, &w, dir);

    if (r)
        return r;
    nb = w.nb;
    p = inode(v, dir, 0);
    if (!p)
        return e->m.err;
    if (rd32(p + I_FLAGS) & IF_INDEX) {
        lb = leaf(v, dir, name, len);
        if (lb < nb) {
            w.fb = lb;
            r = squeeze(v, &w, 1, ino, name, len, ft);
            if (r)
                return r < 0 ? r : dir_touch(v, dir, 0);
        }
        /* Block voll: den Index aufgeben. Linux liest das Verzeichnis dann der
         * Reihe nach, e2fsck -D baut ihn neu */
        p = inode(v, dir, 1);
        if (!p)
            return e->m.err;
        wr32(p + I_FLAGS, rd32(p + I_FLAGS) & ~IF_INDEX);
        r = e->sum > 1 ? no_index(v, dir, nb) : 0;
        if (!r)
            r = walk_start(v, &w, dir);
        if (r)
            return r;
    }
    r = squeeze(v, &w, NONE, ino, name, len, ft);
    if (r)
        return r < 0 ? r : dir_touch(v, dir, 0);
    r = fill(v, dir, nb, nb + 1);       /* noch ein Block */
    if (r) {
        if (r == NK_E_FULL)
            shrink(v, dir, nb, 0);
        return r;
    }
    b = bmap(v, dir, nb, &run);
    p = b && b != NONE ? dir_w(v, dir, b) : 0;
    if (!p)
        return e->m.err;
    memset(p, 0, 1UL << e->bshift);
    put_de(p, ino, tail(e, p), name, len, ft);
    p = inode(v, dir, 1);
    if (!p)
        return e->m.err;
    wr32(p + I_SIZE, (nb + 1) << e->bshift);
    return dir_touch(v, dir, 0);
}

/* Eintrag bei h austragen: er geht im vorigen auf */
static int dir_del(struct volume *v, const struct hit *h)
{
    uint8_t *p = dir_w(v, h->dir, h->blk);
    uint32_t o = 0, l;
    if (!p)
        return EX(v)->m.err;
    if (!h->off) {
        wr32(p, 0);
        return dir_touch(v, h->dir, 0);
    }
    while ((l = rd16(p + o + 4)) >= 8 && o + l < h->off)
        o += l;
    if (o + l != h->off)
        return NK_E_IO;
    wr16(p + o + 4, l + rd16(p + h->off + 4));
    return dir_touch(v, h->dir, 0);
}

/* Unter welchem Namen in dir hat der Rufer vn eben gefunden? */
static int where(struct volume *v, uint32_t dir, const struct vnode *vn, struct hit *out)
{
    struct ext *e = EX(v);
    struct walk w;
    const uint8_t *p;
    uint32_t i;
    int r;

    for (i = 1; i <= NHIT; i++) {
        const struct hit *h = &e->hit[(e->hturn - i) % NHIT];
        if (h->ino && h->dir == dir && h->id == vn->n.id) {
            memcpy(out, h, sizeof *h);
            p = blk(v, h->blk);
            if (p && rd32(p + h->off) == h->ino)
                return 0;
        }
    }
    r = walk_start(v, &w, dir);
    while (!r && (p = walk_next(v, &w, &r)) != 0)
        if (rd32(p) == vn->n.id) {
            out->dir = dir;
            out->id = out->ino = vn->n.id;
            out->blk = w.b;
            out->off = w.off;
            return 0;
        }
    return r ? r : NK_E_NOTFOUND;
}

static void forget_hits(struct ext *e)
{
    memset(e->hit, 0, sizeof e->hit);
}

static int ext_create(struct vnode *dir, const char *name, uint32_t len,
                      uint32_t attr, struct fsnode *out)
{
    struct volume *v = dir->vol;
    struct ext *e = EX(v);
    uint32_t up = ino_of(dir), ino, b = 0, g, u = utc_time(now());
    int r = good_name(name, len), isdir = (attr & NKA_DIR) != 0;
    uint8_t *p;

    if (!r)
        r = room(v, 2);
    if (r)
        return r;
    p = inode(v, up, 0);
    if (!p)
        return e->m.err;
    if (isdir && rd16(p + I_LINKS) >= 65000)
        return NK_E_FULL;
    r = new_inode(v, up, &ino);
    if (r)
        return r;
    if (isdir) {
        r = alloc(v, e->first + (ino - 1) / e->ipg * e->bpg, 1, &b, &g);
        if (!r)
            r = count(v, (ino - 1) / e->ipg, GD_ND, 1);
    }
    p = r ? 0 : inode(v, ino, 1);
    if (p) {
        g = rd32(p + I_GEN);
        memset(p, 0, e->isize);
        wr16(p, isdir ? S_IFDIR | 0755 : S_IFREG | 0644);
        wr16(p + I_LINKS, isdir ? 2 : 1);
        wr32(p + I_GEN, g + 1);
        if (e->isize >= 160) {
            wr16(p + I_XSIZE, 32);
            stamp(e, p, 0x90, 0x94, u);
        }
        stamp(e, p, I_ATIME, 0x8C, u);
        touch(e, p, u);
        if (!isdir && e->inc & INC_EXTENTS) {
            wr32(p + I_FLAGS, IF_EXTENTS);
            x_head(p + I_BLOCK, 0, 4, 0);
        }
        if (isdir) {
            wr32(p + I_SIZE, 1UL << e->bshift);
            wr32(p + I_BLOCKS, 1UL << e->sh);
            if (e->inc & INC_EXTENTS) {
                wr32(p + I_FLAGS, IF_EXTENTS);
                x_head(p + I_BLOCK, 1, 4, 0);
                x_put(p + I_BLOCK + 12, 0, 1, b);
            } else
                wr32(p + I_BLOCK, b);
            p = dir_w(v, ino, b);
            if (p) {
                memset(p, 0, 1UL << e->bshift);
                put_de(p, ino, 12, ".", 1, 2);
                put_de(p + 12, up, tail(e, p) - 12, "..", 2, 2);
            }
        }
    }
    e->ib_ino = 0;
    if (!r)
        r = !p ? e->m.err : dir_add(v, up, ino, name, len, isdir ? 2 : 1);
    if (!r && isdir)
        r = dir_touch(v, up, 1);
    if (r) {                            /* voll: als waere nichts gewesen */
        if (b)
            release(v, b, 1, 1);
        p = inode(v, ino, 1);
        if (p && !b)
            wr16(p, 0);
        free_inode(v, ino);
        return r;
    }
    memset(out, 0, sizeof *out);
    out->id = ino;
    out->attr = attr;
    out->mtime = now();
    return 0;
}

/* vn aus dir austragen. neu: unter seinem Namen steht jetzt dieser Inode */
static int drop(struct vnode *dir, struct vnode *vn, uint32_t neu,
                const char *name, uint32_t len, uint8_t ft)
{
    struct volume *v = dir->vol;
    struct ext *e = EX(v);
    uint32_t up = ino_of(dir), m, links;
    struct hit h;
    struct walk w;
    const uint8_t *p;
    uint8_t *q;
    int r;

    r = where(v, up, vn, &h);
    if (r)
        return r;
    m = mode(v, h.ino);
    p = inode(v, h.ino, 0);
    if (!p)
        return e->m.err;
    links = rd16(p + I_LINKS);
    if (m == S_IFDIR) {
        r = walk_start(v, &w, h.ino);
        while (!r && (p = walk_next(v, &w, &r)) != 0)
            if (rd32(p) && !dots(p))
                r = NK_E_NOTEMPTY;
        links = 1;
    } else if (h.ino != vn->n.id || links > 1)
        r = ext_commit(v);              /* die Datei selbst bleibt: der Rufer vergisst, */
    if (r)                              /* was von ihr noch zu schreiben waere */
        return r;
    q = neu ? dir_w(v, up, h.blk) : 0;
    if (q) {
        q += h.off;
        wr32(q, neu);
        if (q[6] == len)                /* sonst bleibt die alte Schreibweise */
            memcpy(q + 8, name, len);
        q[7] = ft;
        r = dir_touch(v, up, 0);
    } else
        r = neu ? e->m.err : dir_del(v, &h);
    if (!r && m == S_IFDIR)
        r = dir_touch(v, up, -1);
    q = r ? 0 : inode(v, h.ino, 1);
    if (!q)
        return r ? r : e->m.err;
    if (links <= 1)
        e->pend += rd32(q + I_FLAGS) & IF_HUGE ? rd32(q + I_BLOCKS) : rd32(q + I_BLOCKS) >> e->sh;
    forget_hits(e);
    if (links <= 1 && !e->jn && e->nlate < NLATE) {
        e->late[e->nlate++] = h.ino;
        return 0;
    }
    wr16(q + I_LINKS, links ? links - 1 : 0);
    stamp(e, q, I_CTIME, 0x84, utc_time(now()));
    return links > 1 ? 0 : orphan(v, h.ino);
}

static int ext_remove(struct vnode *dir, struct vnode *vn)
{
    return drop(dir, vn, 0, 0, 0, 0);
}

static int ext_rename(struct vnode *dir, struct vnode *vn, struct vnode *dir2,
                      const char *name, uint32_t len, struct vnode *ziel)
{
    struct volume *v = dir->vol;
    struct ext *e = EX(v);
    uint32_t von = ino_of(dir), nach = ino_of(dir2), b, run;
    struct hit h, g;
    const uint8_t *p;
    uint8_t *q, ft;
    int r = good_name(name, len), isdir;

    if (!r)
        r = where(v, von, vn, &h);
    if (r)
        return r;
    if (!ziel && !look(v, nach, name, len, 0, &g))
        return 0;                       /* heisst schon so */
    p = blk(v, h.blk);
    if (!p)
        return e->m.err;
    ft = p[h.off + 7];
    isdir = mode(v, h.ino) == S_IFDIR;
    r = ziel ? drop(dir2, ziel, h.ino, name, len, ft)
             : dir_add(v, nach, h.ino, name, len, ft);
    if (!r)
        r = dir_del(v, &h);
    /* ohne Journal: der alte Name verschwindet erst, wenn der neue da ist */
    for (b = 0; b + 1 < e->ndirp; b++)
        if (e->dirp[b] == h.blk << e->sh >> 3) {
            memmove(&e->dirp[b], &e->dirp[b + 1], (e->ndirp - b - 1) * 4);
            e->dirp[e->ndirp - 1] = h.blk << e->sh >> 3;
            break;
        }
    if (!r && isdir && von != nach) {
        b = bmap(v, h.ino, 0, &run);
        q = b && b != NONE ? dir_w(v, h.ino, b) : 0;
        if (!q)
            return e->m.err;
        wr32(q + rd16(q + 4), nach);    /* ".." steht hinter "." */
        r = dir_touch(v, von, -1);
        if (!r)
            r = dir_touch(v, nach, 1);
    }
    forget_hits(e);
    return r;
}

static int ext_label(struct volume *v, const char *name)
{
    uint8_t *p = sb_w(v);
    uint32_t i, k;
    char t[40];
    if (!p)
        return EX(v)->m.err;
    memset(v->label, 0, sizeof v->label);
    for (i = k = 0; i < 11 && name[i]; i++) {
        v->label[i] = name[i];
        k += utf8_put(t + k, cp437_uni((uint8_t)name[i]));
        if (k > 16)
            break;
        memcpy(p + SB_LABEL, t, k);
        memset(p + SB_LABEL + k, 0, 16 - k);
    }
    if (!i)
        memset(p + SB_LABEL, 0, 16);
    return 0;
}

static int ext_ident(struct volume *v, void *page, uint32_t *serial)
{
    int r = v->dev->read(v->dev, v->start + 2, 1, &page, 0);
    if (!r)
        *serial = be32((uint8_t *)page + 104);
    return r;
}

/* --- Journal nachspielen ---------------------------------------------------------- */

/* Beim Einhaengen, wenn needs_recovery gesetzt ist, auch bei ext4 (Verfahren wie
 * j_replay in ifs/ext.c): Ende suchen, Widerrufe sammeln, Bloecke zurueckschreiben.
 * Was async_commit oder fast_commit benutzt, bleibt, wie es ist: dann nur lesend. */
#define RVPAGE    (PAGE_SIZE / 8)
#define NRVPAGE   16

struct replay {
    uint32_t start, seq, end, inc, tsz;
    uint32_t nrv, rv[NRVPAGE];          /* Seiten mit { Block, Folge } */
};

static int revoked(const struct replay *j, uint32_t b, uint32_t seq)
{
    uint32_t i;
    for (i = 0; i < j->nrv; i++) {
        const uint32_t *t = (uint32_t *)hal_p2v(j->rv[i / RVPAGE]) + i % RVPAGE * 2;
        if (t[0] == b && t[1] >= seq)
            return 1;
    }
    return 0;
}

static int revoke(struct replay *j, uint32_t b, uint32_t seq)
{
    uint32_t i = j->nrv, *t;
    if (revoked(j, b, seq))
        return 0;
    if (i == RVPAGE * NRVPAGE)
        return NK_E_NOMEM;
    if (!(i % RVPAGE) && (j->rv[i / RVPAGE] = page_alloc()) == NOPAGE)
        return NK_E_NOMEM;
    t = (uint32_t *)hal_p2v(j->rv[i / RVPAGE]) + i % RVPAGE * 2;
    t[0] = b;
    t[1] = seq;
    j->nrv++;
    return 0;
}

/* Block b des Journals nach Block ziel */
static int copy_back(struct volume *v, uint32_t b, uint32_t ziel, int esc)
{
    struct ext *e = EX(v);
    uint8_t *p = (uint8_t *)blk(v, b);
    uint32_t i;
    int r;
    if (!p)
        return e->m.err;
    if (esc)
        put_be(p, JBD_MAGIC);
    r = raw(v, ziel << e->sh, 1UL << e->sh, hal_p2v(e->m.pg->phys), (b << e->sh) & 7);
    for (i = 0; !r && i < 1UL << e->sh; i++)
        cache_patch(v, (ziel << e->sh) + i, p + i * 512);
    return r;
}

static int replay_pass(struct volume *v, struct replay *j, int pass)
{
    struct ext *e = EX(v);
    uint32_t pos = j->start, seq = j->seq, bs = 1UL << e->bshift, guard, b, db, off, hb, fl, n;
    const uint8_t *d;
    int r = 0;

    for (guard = 0; guard < e->jmax && !(pass && seq >= j->end); guard++) {
        db = jmap(v, pos);
        d = db ? blk(v, db) : 0;
        if (!d)
            return NK_E_IO;
        if (be32(d) != JBD_MAGIC || be32(d + 8) != seq)
            break;
        n = be32(d + 4);
        if (n == 2)
            seq++;
        else if (n == 5 && pass == 1) {
            n = be32(d + 12);
            for (off = 16; !r && off + 4 <= n && n <= bs; off += j->inc & JI_64BIT ? 8 : 4)
                r = revoke(j, be32(d + off + (j->inc & JI_64BIT ? 4 : 0)), seq);
        } else if (n == 1)
            for (off = 12;;) {
                d = blk(v, db);
                if (!d || off + j->tsz > bs)
                    return NK_E_IO;
                hb = be32(d + off);
                fl = j->inc & JI_CSUM3 ? be32(d + off + 4) : (uint32_t)d[off + 6] << 8 | d[off + 7];
                if (j->inc & JI_64BIT && be32(d + off + 8))
                    return NK_E_IO;
                pos = pos + 1 < e->jmax ? pos + 1 : e->jfirst;
                if (pass == 2 && !revoked(j, hb, seq)) {
                    b = jmap(v, pos);
                    if (!b || hb >= e->nblk)
                        return NK_E_IO;
                    r = copy_back(v, b, hb, fl & 1);
                }
                off += j->tsz + (fl & 2 ? 0 : 16);
                if (r || fl & 8)
                    break;
            }
        else if (n != 5)
            break;
        if (r)
            return r;
        pos = pos + 1 < e->jmax ? pos + 1 : e->jfirst;
    }
    if (!pass)
        j->end = seq;
    return 0;
}

/* Journal des Laufwerks oeffnen: 0, oder es ist keins, mit dem sich etwas
 * anfangen laesst */
static int journal(struct volume *v, uint32_t jino, struct replay *j)
{
    struct ext *e = EX(v);
    const uint8_t *p;
    uint32_t b;

    e->jino = jino;
    e->jr_n = 0;
    b = jino ? jmap(v, 0) : 0;
    p = b ? blk(v, b) : 0;
    if (!p || be32(p) != JBD_MAGIC || (be32(p + 4) != 3 && be32(p + 4) != 4) ||
        be32(p + 12) != 1UL << e->bshift)
        return NK_E_FORMAT;
    e->jmax = be32(p + 0x10);
    e->jfirst = be32(p + 0x14);
    e->jseq = j->seq = be32(p + 0x18);
    j->start = be32(p + 0x1C);
    j->inc = be32(p + 4) == 4 ? be32(p + 0x28) : 0;
    e->jinc = j->inc;
    if (j->inc & (JI_CSUM2 | JI_CSUM3)) {
        if (sum_table(e))
            return NK_E_NOMEM;
        e->jseed = crc32c(e, ~0UL, p + 0x30, 16);
    }
    j->tsz = j->inc & JI_CSUM3 ? 16 : (j->inc & JI_64BIT ? 12U : 8U) + (j->inc & JI_CSUM2 ? 2 : 0);
    e->jpos = e->jfirst;
    e->jempty = 1;
    return !e->jfirst || e->jfirst + 64 > e->jmax ||
           j->inc & ~(JI_REVOKE | JI_64BIT | JI_CSUM2 | JI_CSUM3) ? NK_E_FORMAT : 0;
}

static int replay(struct volume *v, uint32_t jino)
{
    struct ext *e = EX(v);
    struct replay *j = kmalloc(sizeof *j);
    uint32_t i, b;
    uint8_t *p;
    int r;

    if (!j)
        return NK_E_NOMEM;
    memset(j, 0, sizeof *j);
    r = sum_table(e);
    if (!r)
        r = journal(v, jino, j);
    j->end = j->seq;
    for (i = 0; !r && j->start && i < 3; i++)
        r = replay_pass(v, j, (int)i);
    for (i = 0; i * RVPAGE < j->nrv; i++)
        page_free(j->rv[i]);
    if (!r)
        r = barrier(v);
    b = r ? 0 : jmap(v, 0);
    p = b ? (uint8_t *)blk(v, b) : 0;
    if (p) {                            /* es ist jetzt leer */
        put_be(p + 0x18, j->end + 1);
        put_be(p + 0x1C, 0);
        if (j->inc & (JI_CSUM2 | JI_CSUM3)) {
            put_be(p + 0xFC, 0);
            put_be(p + 0xFC, crc32c(e, ~0UL, p, 1024));
        }
        r = raw(v, b << e->sh, 2, hal_p2v(e->m.pg->phys), (b << e->sh) & 7);
        if (!r)
            r = barrier(v);
        p = r ? 0 : (uint8_t *)fs_sector(v, &e->m, 2);
    }
    if (p) {
        wr32(p + SB_INCOMPAT, rd32(p + SB_INCOMPAT) & ~INC_RECOVER);
        if (rd32(p + SB_ROCOMPAT) & 0x400)
            wr32(p + 0x3FC, crc32c(e, ~0UL, p, 0x3FC));
        r = raw(v, 2, 2, hal_p2v(e->m.pg->phys), 2);
        if (!r)
            r = barrier(v);
    } else if (!r)
        r = NK_E_IO;
    kfree(j);
    return r;
}

/* --- Einhaengen --------------------------------------------------------------------- */

static void ext_unmount(struct volume *v)
{
    struct ext *e = EX(v);
    if (e->m.pg)
        cache_put(e->m.pg);
    drop_buf(e);
    kfree(e->crc);
    kfree(e);
    v->priv = 0;
    if (v->root)
        vnode_put(v->root);
    v->root = 0;
}

/* Superblock -> e. Laesst sich das lesen? */
static int super(struct volume *v, uint32_t *inc)
{
    struct ext *e = EX(v);
    const uint8_t *p = fs_sector(v, &e->m, 2);
    uint32_t lb, k, ds;

    if (!p)
        return e->m.err;
    lb = rd32(p + 24);
    if (rd16(p + 56) != MAGIC || lb > 2)
        return NK_E_FORMAT;
    e->bshift = (uint8_t)(10 + lb);
    e->sh = (uint8_t)(1 + lb);
    e->nblk = rd32(p + 4);
    e->rblk = rd32(p + 8);
    e->nfree = rd32(p + SB_NFREE);
    e->first = rd32(p + 20);
    e->bpg = rd32(p + 32);
    e->ipg = rd32(p + 40);
    k = rd32(p + 76);                   /* Revision 0 kennt keine Merkmale */
    *inc = k ? rd32(p + SB_INCOMPAT) : 0;
    e->isize = k ? rd16(p + 88) : 128;
    e->first_ino = k ? rd32(p + 84) : 11;
    memcpy(e->hseed, p + 0xEC, 16);
    e->hsig = !(p[0x160] & 2);
    ds = *inc & INC_64BIT ? rd16(p + 254) : 32;
    e->dshift = ds == 64 ? 6 : 5;
    for (k = 7; k < 13 && 1UL << k != e->isize; k++)
        ;
    e->ishift = (uint8_t)k;
    if (*inc & ~INC_OK || !e->ipg || !e->bpg || e->bpg > 8UL << e->bshift ||
        k == 13 || (ds != 32 && ds != 64) || e->nblk <= e->first ||
        e->nblk > v->sectors >> e->sh || (*inc & INC_64BIT && rd32(p + 0x150)))
        return NK_E_FORMAT;
    e->ngrp = (e->nblk - e->first - 1) / e->bpg + 1;
    return 0;
}

static int ext_mount(struct volume *v)
{
    struct fsnode n = { .id = ID_ROOT, .attr = NKA_DIR };
    struct ext *e = kmalloc(sizeof *e);
    struct replay j;
    const uint8_t *p;
    const char *q;
    uint32_t inc, cmp, jino, i, l;
    int r;

    if (!e)
        return NK_E_NOMEM;
    memset(e, 0, sizeof *e);
    v->priv = e;
    r = super(v, &inc);
    if (r)
        goto nein;
    p = fs_sector(v, &e->m, 2);
    cmp = rd32(p + SB_COMPAT);
    jino = rd32(p + SB_JINO);
    if (inc & INC_RECOVER && cmp & CMP_JOURNAL && !v->dev->ro) {
        r = replay(v, jino);
        kprintf("%c: Journal %s\n", v->letter,
                r ? "nicht nachgespielt, mit Linux e2fsck prüfen" : "nachgespielt");
        if (!r)
            r = super(v, &inc);
        else if (r == NK_E_FORMAT)
            r = 0;
        p = r ? 0 : fs_sector(v, &e->m, 2);
        if (!p)
            goto nein;
    }
    memcpy(v->type, inc & ~(INC_FILETYPE | INC_RECOVER) ||
                    rd32(p + SB_ROCOMPAT) & ~(RO_SPARSE | RO_LARGE) ? "EXT4" :
                    cmp & CMP_JOURNAL ? "EXT3" : "EXT2", 5);
    memset(v->label, 0, sizeof v->label);
    for (l = 0; l < 16 && p[SB_LABEL + l]; l++)
        ;
    for (i = 0, q = (const char *)p + SB_LABEL; i < 11 && l; i++)
        v->label[i] = (char)(uni_cp437(utf8_get(&q, &l)) ?: '_');
    v->serial = be32(p + 104);
    v->total_kb = e->nblk << (e->bshift - 10);
    i = rd16(p + SB_STATE);
    v->dirty_mount = i & 2 || !(cmp & CMP_JOURNAL || i & 1);
    e->inc = inc;
    i = rd32(p + SB_ROCOMPAT);
    e->rw = !(inc & (INC_RECOVER | INC_NOWR)) && !(i & ~RO_WR) && !v->dirty_mount && !(rd16(p + SB_STATE) & 2);
    if (i & RO_SUM) {
        r = sum_table(e);
        if (r)
            goto nein;
        e->sum = 2;
        e->seed = crc32c(e, ~0UL, p + 104, 16);
    } else if (i & RO_GDSUM) {
        e->sum = 1;
        e->seed = crc16(0xFFFF, p + 104, 16);
    }
    if (inc & INC_SEED) {
        p = fs_sector(v, &e->m, 3);
        if (!p)
            goto nein;
        e->seed = rd32(p + 0x70);
    }
    if (e->rw && cmp & CMP_JOURNAL) {
        e->jn = 1;
        e->rw = !journal(v, jino, &j) && !j.start && !(j.inc & JI_CSUM2);
    }
    v->ro = !e->rw;
    r = mode(v, ROOT_INO) == S_IFDIR ? 0 : NK_E_FORMAT;
    if (!r)
        v->root = vnode_get(v, &n);
    if (v->root)
        return 0;
nein:
    ext_unmount(v);
    *v->type = 0;
    return r == NK_E_IO || !r ? NK_E_FORMAT : r;
}

const struct fs_ops ext_ops = {
    .name = "EXT", .mount = ext_mount, .unmount = ext_unmount,
    .lookup = ext_lookup, .readdir = ext_readdir, .read = ext_read,
    .prepare = ext_prepare, .write = ext_write, .extend = ext_extend,
    .truncate = ext_truncate, .create = ext_create, .remove = ext_remove,
    .rename = ext_rename, .commit = ext_commit, .clean = ext_clean,
    .space = ext_space, .label = ext_label, .ident = ext_ident,
    .open = ext_open, .fill = ext_fill,
};

#ifdef CONVERT
static void cv_blocks(struct ext *e, uint32_t b, uint32_t n) { cv_used(b << e->sh, n << e->sh); }

static int cv_ext_used(struct volume *v)
{
    struct ext *e = EX(v);
    uint32_t g, i, n, end, first, rsv = 0, at[3];
    const uint8_t *p;
    int s;
    cv_used(0, 8);
    for (g = 0; g < e->ngrp; g++) {
        first = e->first + g * e->bpg;
        end = e->nblk - first < e->bpg ? e->nblk - first : e->bpg;
        s = has_super(v, g, &rsv);
        p = s < 0 ? 0 : group(v, g, 0);
        if (!p)
            return e->m.err;
        at[0] = rd32(p + GD_BBM);
        at[1] = rd32(p + GD_IBM);
        at[2] = rd32(p + GD_ITAB);
        /* noch ohne Bitmap: nur die Verwaltung ist belegt */
        if (e->sum && rd16(p + GD_FLAGS) & GF_BLK_UNINIT) {
            if (s)
                cv_blocks(e, first, 1 + (((e->ngrp << e->dshift) + (1UL << e->bshift) - 1) >> e->bshift) + rsv);
            cv_blocks(e, at[0], 1);
            cv_blocks(e, at[1], 1);
            cv_blocks(e, at[2], (e->ipg << e->ishift) >> e->bshift);
            continue;
        }
        p = blk(v, at[0]);
        if (!p)
            return e->m.err;
        for (i = 0; i < end; i += n) {
            for (n = 0; i + n < end && p[(i + n) >> 3] >> ((i + n) & 7) & 1; n++)
                ;
            if (n)
                cv_blocks(e, first + i, n);
            n += !n;
        }
    }
    return 0;
}
static uint32_t cv_ext_map(struct vnode *vn, uint32_t sec, uint32_t *run)
{
    struct ext *e = EX(vn->vol);
    uint32_t b, in = sec & ((1UL << e->sh) - 1);
    e->m.err = 0;
    b = bmap(vn->vol, vn->n.id, sec >> e->sh, run);
    if (b == NONE || !b)
        return 0;
    *run = (*run << e->sh) - in;
    return (b << e->sh) + in;
}
static uint32_t cv_ext_unit(struct volume *v, uint32_t *base)
{
    *base = 0;
    return 1UL << EX(v)->sh;
}
const struct cv_ops ext_cv = { cv_ext_used, cv_ext_map, cv_ext_unit };
#endif
