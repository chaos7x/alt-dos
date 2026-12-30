/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - HPFS, das Dateisystem von OS/2, lesen und schreiben
 *
 * Aufbau und Verfahren wie HPFS.IFS der 6.x (ifs/hpfs.c, docs/HPFS-NTFS.md), neu
 * geschrieben fuer den gemeinsamen Cache: Fnode je Datei (512 Byte) mit einem
 * Baum ihrer Bereiche, Verzeichnisse als B-Baum aus Dnodes (2 KB, liegen immer in
 * einer Seite), Belegung in Bitmaps je 8 MB (1 = frei).
 *
 * Nummer einer Datei (fsnode.id) ist der Sektor ihres Fnodes. Geschrieben wird
 * erst in commit: Daten, dann Fnodes und Bitmaps, dann Verzeichnisse, zuletzt
 * wird Geloeschtes frei (pend). Bis dahin steht im Spareblock "in Benutzung".
 * EAs bleiben, wie sie sind; Namen stehen in der Codepage des Datentraegers. */
#include "fs.h"
#include "nkapi.h"
#ifdef CONVERT
#include "conv/conv.h"
#endif

#define SB_MAGIC    0xF995E849UL
#define SP_MAGIC    0xF9911849UL
#define DNODE_MAGIC 0x77E40AAEUL
#define FNODE_MAGIC 0xF7E40AAEUL
#define ANODE_MAGIC 0x37E40AAEUL
#define CPD_MAGIC   0x494521F7UL
#define CPT_MAGIC   0x894521F7UL

/* Eintrag eines Dnodes */
#define DE_FLAGS  2
#define DE_ATTR   3                     /* 40h: Name ist nicht 8.3 */
#define DE_FNODE  4
#define DE_MTIME  8                     /* Sekunden seit 1970, Ortszeit */
#define DE_SIZE   12
#define DE_ATIME  16
#define DE_CTIME  20
#define DE_NLEN   30
#define DE_NAME   31
#define DF_FIRST  1
#define DF_DOWN   4
#define DF_LAST   8

/* Fnode und Anode: Kopf des Baums, dahinter Eintraege */
#define FN_TREE   56
#define AN_TREE   12
#define T_FREE    4
#define T_USED    5
#define FN_FLAG   54                    /* Wort: 100h Verzeichnis */
#define FN_SIZE   160

#define DN_SIZE   2048U
#define DEPTH     12
#define NPEND     32
#define NCUR      4
#define UNKNOWN   0xFFFFFFFFUL

/* readdir: hinter welchem Namen es weitergeht. Solange sich nichts geaendert hat
 * (gen), steht auch da, wo er liegt */
struct cursor {
    uint32_t dir, n, gen, dno;
    uint16_t off;
    uint8_t len;
    uint8_t name[254];
};

struct wbuf;
struct hpfs {
    struct metapos m;                   /* m.err: warum sector() 0 lieferte */
    uint32_t root, bmpdir;
    uint32_t dbstart, dbend, dbbmp;     /* Band der Dnodes und seine Bitmap */
    uint32_t nfree;                     /* Sektoren, UNKNOWN = nicht gezaehlt */
    uint32_t gen;                       /* Verzeichnisse geaendert */
    uint8_t marked, wrote, npend;
    uint8_t hurt;                       /* mittendrin gescheitert: CHKDSK noetig */
    uint8_t cp850, turn, wlen, nobig;
    uint8_t up[128];                    /* Grossbuchstaben ab 80h */
    uint8_t want[255];
    struct wbuf *w;                     /* zum Schreiben, sonst 0 */
    struct { uint32_t sec, n; } pend[NPEND];    /* n = 0: Fnode mit allem */
    struct cursor cur[NCUR];
};
_Static_assert(sizeof(struct hpfs) <= 2032, "Vorrat fuer kmalloc");

struct wbuf {                           /* genau eine Seite */
    uint32_t dn_sec;                    /* was in dn steht, 0 = nichts */
    uint32_t dir;                       /* Fnode des Verzeichnisses der Aenderung */
    int dep;                            /* descend: Weg von der Wurzel */
    struct { uint32_t dno; unsigned off; } stk[DEPTH];
    uint8_t dn[DN_SIZE];
    uint8_t tde[300];                   /* einzufuegender Eintrag */
    uint8_t fn[512], an[512];
    uint32_t rsv[6], nrsv;              /* hold: vorab belegte Dnodes */
};
_Static_assert(sizeof(struct wbuf) <= PAGE_SIZE, "wbuf");

#define HP(v) ((struct hpfs *)(v)->priv)

static uint32_t rd16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return *(const uint32_t *)p; }
static void wr16(uint8_t *p, uint32_t n) { *(uint16_t *)p = (uint16_t)n; }
static void wr32(uint8_t *p, uint32_t n) { *(uint32_t *)p = n; }

static const uint8_t *sector(struct volume *v, uint32_t s)
{
    return fs_sector(v, &HP(v)->m, s);
}
static uint8_t *sector_w(struct volume *v, uint32_t s, uint32_t n)
{
    return fs_sector_w(v, &HP(v)->m, s, n);
}

/* mit Pruefung des Kennworts am Anfang */
static const uint8_t *node(struct volume *v, uint32_t s, uint32_t magic)
{
    const uint8_t *p = sector(v, s);
    if (p && (rd32(p) != magic || !s)) {
        HP(v)->m.err = NK_E_IO;
        p = 0;
    }
    return p;
}

static uint32_t used(const uint8_t *dn) { return rd32(dn + 4); }

static const uint8_t *dnode(struct volume *v, uint32_t s)
{
    const uint8_t *p = s & 3 ? 0 : node(v, s, DNODE_MAGIC);
    if (p && rd32(p + 16) == s && used(p) >= 52 && used(p) <= DN_SIZE)
        return p;
    HP(v)->m.err = HP(v)->m.err ? HP(v)->m.err : NK_E_IO;
    return 0;
}

/* Laenge des Eintrags bei off, 0 = kaputt */
static uint32_t de_len(const uint8_t *dn, uint32_t off)
{
    uint32_t l = off + 32 <= used(dn) ? rd16(dn + off) : 0;
    return l < 32 || l & 3 || off + l > used(dn) ||
           DE_NAME + dn[off + DE_NLEN] + (dn[off + DE_FLAGS] & DF_DOWN) + 0UL > l ? 0 : l;
}
static uint32_t down(const uint8_t *de) { return rd32(de + rd16(de) - 4); }

/* --- Namen --------------------------------------------------------------- */

/* Codepage 850, wo sie von 437 abweicht (9Bh .. FEh) */
static const struct { uint8_t c; uint16_t u; } cp850[] = {
    { 0x9B, 0xF8 }, { 0x9D, 0xD8 }, { 0x9E, 0xD7 }, { 0xA9, 0xAE }, { 0xB5, 0xC1 },
    { 0xB6, 0xC2 }, { 0xB7, 0xC0 }, { 0xB8, 0xA9 }, { 0xBD, 0xA2 }, { 0xBE, 0xA5 },
    { 0xC6, 0xE3 }, { 0xC7, 0xC3 }, { 0xCF, 0xA4 }, { 0xD0, 0xF0 }, { 0xD1, 0xD0 },
    { 0xD2, 0xCA }, { 0xD3, 0xCB }, { 0xD4, 0xC8 }, { 0xD5, 0x131 }, { 0xD6, 0xCD },
    { 0xD7, 0xCE }, { 0xD8, 0xCF }, { 0xDD, 0xA6 }, { 0xDE, 0xCC }, { 0xE0, 0xD3 },
    { 0xE2, 0xD4 }, { 0xE3, 0xD2 }, { 0xE4, 0xF5 }, { 0xE5, 0xD5 }, { 0xE7, 0xFE },
    { 0xE8, 0xDE }, { 0xE9, 0xDA }, { 0xEA, 0xDB }, { 0xEB, 0xD9 }, { 0xEC, 0xFD },
    { 0xED, 0xDD }, { 0xEE, 0xAF }, { 0xEF, 0xB4 }, { 0xF0, 0xAD }, { 0xF2, 0x2017 },
    { 0xF3, 0xBE }, { 0xF4, 0xB6 }, { 0xF5, 0xA7 }, { 0xF7, 0xB8 }, { 0xF9, 0xA8 },
    { 0xFB, 0xB9 }, { 0xFC, 0xB3 },
};

static uint16_t to_uni(const struct hpfs *f, uint8_t c)
{
    uint32_t i;
    for (i = 0; f->cp850 && i < sizeof cp850 / sizeof *cp850; i++)
        if (cp850[i].c == c)
            return cp850[i].u;
    return cp437_uni(c);
}
static uint8_t from_uni(const struct hpfs *f, uint16_t u)      /* 0: gibt es nicht */
{
    uint32_t i;
    uint8_t c;
    for (i = 0; f->cp850 && i < sizeof cp850 / sizeof *cp850; i++)
        if (cp850[i].u == u)
            return cp850[i].c;
    c = uni_cp437(u);
    return to_uni(f, c) == u ? c : 0;
}

/* Name -> f->want, f->wlen; neu: er soll angelegt werden */
static int take_name(struct hpfs *f, const char *name, uint32_t len, int neu)
{
    static const char nein[] = "\"*/:<>?\\|";
    uint32_t n = 0, i;
    while (len) {
        uint16_t u = utf8_get(&name, &len);
        uint8_t c = from_uni(f, u);
        if (n == 254 || !c)
            return neu ? NK_E_ARG : NK_E_NOTFOUND;
        for (i = 0; neu && nein[i]; i++)
            if (c < ' ' || c == (uint8_t)nein[i])
                return NK_E_ARG;
        f->want[n++] = c;
    }
    f->wlen = (uint8_t)n;
    return !n || (neu && (f->want[n - 1] == '.' || f->want[n - 1] == ' ')) ? NK_E_ARG : 0;
}

static uint8_t upc(const struct hpfs *f, uint8_t c)
{
    return c > 127 ? f->up[c - 128] : c >= 'a' && c <= 'z' ? (uint8_t)(c - 32) : c;
}

static int cmp(const struct hpfs *f, const uint8_t *a, uint32_t la,
               const uint8_t *b, uint32_t lb)
{
    uint32_t i;
    for (i = 0; i < la && i < lb; i++)
        if (a[i] != b[i]) {
            uint8_t x = upc(f, a[i]), y = upc(f, b[i]);
            if (x != y)
                return x < y ? -1 : 1;
        }
    return la < lb ? -1 : la > lb;
}

/* Name gegen den Eintrag de, der auch Anfang oder Ende sein kann */
static int cmp_de(const struct hpfs *f, const uint8_t *n, uint32_t l, const uint8_t *de)
{
    return de[DE_FLAGS] & DF_LAST ? -1 : de[DE_FLAGS] & DF_FIRST ? 1 :
           cmp(f, n, l, de + DE_NAME, de[DE_NLEN]);
}

/* --- Verzeichnisse lesen -------------------------------------------------- */

static uint32_t fno_of(const struct vnode *vn)
{
    return vn->n.id == ID_ROOT ? HP(vn->vol)->root : vn->n.id;
}

/* Wurzel-Dnode zum Fnode eines Verzeichnisses, 0 = f->m.err */
static uint32_t dir_root(struct volume *v, uint32_t fno)
{
    const uint8_t *p = node(v, fno, FNODE_MAGIC);
    if (p && rd16(p + FN_FLAG) & 0x100)
        return rd32(p + 64 + 8);
    if (p)
        HP(v)->m.err = NK_E_IO;
    return 0;
}

/* Steht bei *dno, *off der Schlusseintrag, dann weiter oben. 1 = Ende */
static int climb(struct volume *v, uint32_t *dno, uint32_t *off)
{
    uint32_t n = 0;
    for (;;) {
        const uint8_t *p = dnode(v, *dno);
        uint32_t l, o, kind = *dno;
        if (!p || !de_len(p, *off) || ++n > 64)
            return HP(v)->m.err ? HP(v)->m.err : NK_E_IO;
        if (!(p[*off + DE_FLAGS] & DF_LAST))
            return 0;
        if (p[8] & 1)                   /* das war die Wurzel */
            return 1;
        *dno = rd32(p + 12);
        p = dnode(v, *dno);
        if (!p)
            return HP(v)->m.err;
        for (o = 20; (l = de_len(p, o)) != 0; o += l)
            if (p[o + DE_FLAGS] & DF_DOWN && down(p + o) == kind)
                break;
        if (!l)
            return NK_E_IO;
        *off = o;
    }
}

/* Der naechste Eintrag dahinter; 1 = Ende */
static int step(struct volume *v, uint32_t *dno, uint32_t *off)
{
    uint32_t n = 0, l;
    const uint8_t *p = dnode(v, *dno);
    if (!p || !(l = de_len(p, *off)))
        return HP(v)->m.err ? HP(v)->m.err : NK_E_IO;
    *off += l;
    for (;;) {                          /* links davon hinunter */
        if (!p || !de_len(p, *off) || ++n > 64)
            return HP(v)->m.err ? HP(v)->m.err : NK_E_IO;
        if (!(p[*off + DE_FLAGS] & DF_DOWN))
            return climb(v, dno, off);
        *dno = down(p + *off);
        *off = 20;
        p = dnode(v, *dno);
        if (p && p[20 + DE_FLAGS] & DF_FIRST && !(p[20 + DE_FLAGS] & DF_DOWN))
            *off += de_len(p, 20);      /* "^A^A": kein Name */
    }
}

/* Erster Eintrag >= Name im Verzeichnis: 0 = genau er, 1 = der danach,
 * 2 = keiner, sonst Fehler */
static int seek(struct volume *v, uint32_t dir, const uint8_t *n, uint32_t l,
                uint32_t *dno, uint32_t *off)
{
    struct hpfs *f = HP(v);
    uint32_t k = 0, dl, o;
    int c, r;

    f->m.err = 0;
    *dno = dir_root(v, dir);
    while (*dno) {
        const uint8_t *p = dnode(v, *dno);
        if (!p || ++k > 32)
            return f->m.err ? f->m.err : NK_E_IO;
        for (o = 20;; o += dl) {
            dl = de_len(p, o);
            if (!dl)
                return NK_E_IO;
            c = cmp_de(f, n, l, p + o);
            if (c <= 0)
                break;
        }
        *off = o;
        if (!c)
            return 0;
        if (!(p[o + DE_FLAGS] & DF_DOWN)) {
            r = climb(v, dno, off);
            return r < 0 ? r : 1 + r;
        }
        *dno = down(p + o);
    }
    return f->m.err;
}

static void to_node(struct volume *v, const uint8_t *de, struct fsnode *o)
{
    o->id = rd32(de + DE_FNODE);
    o->start = 0;
    o->attr = de[DE_ATTR] & 0x37;
    o->size = o->attr & NKA_DIR ? 0 : rd32(de + DE_SIZE);
    o->mtime = rd32(de + DE_MTIME);
    if (!list_empty(&v->changed))       /* im RAM steht Neueres */
        vnode_peek(v, o->id, o);
}

static int hpfs_lookup(struct vnode *dir, const char *name, uint32_t len,
                       struct fsnode *out)
{
    struct volume *v = dir->vol;
    struct hpfs *f = HP(v);
    uint32_t dno, off;
    int r = take_name(f, name, len, 0);
    if (!r)
        r = seek(v, fno_of(dir), f->want, f->wlen, &dno, &off);
    if (r)
        return r > 0 || r == NK_E_ARG ? NK_E_NOTFOUND : r;
    to_node(v, dnode(v, dno) + off, out);
    return 0;
}

static int hpfs_readdir(struct vnode *dir, uint32_t *pos, struct fsnode *out,
                        char *name)
{
    struct volume *v = dir->vol;
    struct hpfs *f = HP(v);
    uint32_t fno = fno_of(dir), i, dno, off;
    struct cursor *c = 0;
    const uint8_t *de;
    int r;

    f->m.err = 0;
    for (i = 0; *pos && i < NCUR; i++)
        if (f->cur[i].dir == fno && f->cur[i].n == *pos)
            c = &f->cur[i];
    if (c && c->gen == f->gen) {
        dno = c->dno;
        off = c->off;
        r = step(v, &dno, &off);
    } else if (c) {
        r = seek(v, fno, c->name, c->len, &dno, &off);
        if (!r)
            r = step(v, &dno, &off);
        else if (r > 0)
            r--;
    } else {
        /* der erste Name; kennt niemand mehr die Stelle, von dort abzaehlen */
        r = seek(v, fno, (const uint8_t *)"", 0, &dno, &off);
        r = r > 0 ? r - 1 : r;
        for (i = 0; !r && i < *pos; i++)
            r = step(v, &dno, &off);
        c = &f->cur[f->turn++ % NCUR];
    }
    if (r)
        return r > 0 ? NK_E_NOTFOUND : r;
    de = dnode(v, dno);
    if (!de)
        return f->m.err;
    de += off;
    c->dir = fno;
    c->n = ++*pos;
    c->gen = f->gen;
    c->dno = dno;
    c->off = (uint16_t)off;
    c->len = de[DE_NLEN] > 254 ? 254 : de[DE_NLEN];
#ifdef CONVERT
    if (rd32(de + 24))                  /* erweiterte Attribute */
        cv_seen |= CV_ATTR;
#endif
    memcpy(c->name, de + DE_NAME, c->len);
    to_node(v, de, out);
    for (i = 0; i < c->len; i++)
        name += utf8_put(name, to_uni(f, c->name[i]));
    *name = 0;
    return 0;
}

/* --- Dateien ------------------------------------------------------------- */

/* Sektor sec der Datei -> Sektor des Laufwerks, *run: so viele folgen dort
 * aufeinander. 0 = es gibt ihn nicht (f->m.err) */
static uint32_t map(struct volume *v, uint32_t fno, uint32_t sec, uint32_t *run)
{
    const uint8_t *h = node(v, fno, FNODE_MAGIC), *e;
    uint32_t n, i, k, max = 8;

    if (h)
        h += FN_TREE;
    for (k = 0; h && k < 10; k++) {
        n = h[T_USED];
        e = h + 8;
        if (*h & 0x80) {                /* innerer Knoten: bis Sektor, Anode */
            if (n > (max == 8 ? 12 : 60))
                break;
            for (i = 0; i < n && sec >= rd32(e + 8 * i); i++)
                ;
            if (i == n)
                break;
            h = node(v, rd32(e + 8 * i + 4), ANODE_MAGIC);
            if (h)
                h += AN_TREE;
            max = 40;
            continue;
        }
        for (i = 0; i < n && i < max; i++) {
            uint32_t at = rd32(e + 12 * i), l = rd32(e + 12 * i + 4);
            if (sec >= at && sec - at < l) {
                *run = l - (sec - at);
                return rd32(e + 12 * i + 8) + (sec - at);
            }
        }
        break;
    }
    if (h)
        HP(v)->m.err = NK_E_IO;
    return 0;
}

static int transfer(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg, int write)
{
    struct volume *v = vn->vol;
    uint32_t sec = idx << 3, end, got = 0, run, at;
    int r;

    end = vn->n.id == ID_META ? v->sectors : (vn->n.size >> 9) + ((vn->n.size & 511) != 0);
    end = end > sec ? end - sec : 0;
    if (end > n << 3)
        end = n << 3;
    while (got < end) {
        if (vn->n.id == ID_META) {
            at = sec + got;
            run = end - got;
        } else if (!(at = map(v, vn->n.id, sec + got, &run)))
            return HP(v)->m.err;
        if (run > end - got)
            run = end - got;
        if (at >= v->sectors || run > v->sectors - at)
            return NK_E_IO;
        if (write)
            HP(v)->wrote = 1;
        r = (write ? v->dev->write : v->dev->read)(v->dev, v->start + at, run, pg, got);
        if (r)
            return r;
        got += run;
    }
    return 0;
}

static int hpfs_read(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    int r = transfer(vn, idx, n, pg, 0);
    if (!r) {
        uint32_t end = (vn->n.size >> 9) + ((vn->n.size & 511) != 0);
        end = vn->n.id == ID_META ? vn->vol->sectors : end;
        end = end > idx << 3 ? end - (idx << 3) : 0;
        fs_tail(vn, idx, n, end < n << 3 ? end : n << 3, pg);
    }
    return r;
}

static int hpfs_write(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    return transfer(vn, idx, n, pg, 1);
}

/* --- Belegung ------------------------------------------------------------- */

/* Sektor der Bitmap, in dem das Bit zu Sektor x steht, 0 = Fehler */
static uint32_t bm_sec(struct volume *v, uint32_t x)
{
    const uint8_t *p = sector(v, HP(v)->bmpdir + (x >> 21));
    return p ? rd32(p + (x >> 14 & 127) * 4) + (x >> 12 & 3) : 0;
}

/* n Sektoren ab x frei (fr) oder belegt eintragen */
static int set_range(struct volume *v, uint32_t x, uint32_t n, int fr)
{
    struct hpfs *f = HP(v);
    if (x >= v->sectors || n > v->sectors - x)
        return NK_E_IO;
    while (n) {
        uint32_t k = 4096 - (x & 4095), s = bm_sec(v, x), i;
        uint8_t *p = s ? sector_w(v, s, 1) : 0;
        if (!p)
            return f->m.err;
        if (k > n)
            k = n;
        for (i = x & 4095, n -= k, x += k; k; k--, i++) {
            uint8_t b = (uint8_t)(1 << (i & 7));
            if (f->nfree != UNKNOWN)
                f->nfree += (uint32_t)(fr && !(p[i >> 3] & b)) - (!fr && p[i >> 3] & b);
            p[i >> 3] = (uint8_t)(fr ? p[i >> 3] | b : p[i >> 3] & ~b);
        }
    }
    return 0;
}

/* Bereich suchen, ab hint, dann von vorn: bis want Sektoren, mindestens need am
 * Stueck, Anfang durch align teilbar. Er ist danach belegt. */
static int alloc_run(struct volume *v, uint32_t hint, uint32_t want, uint32_t align,
                     uint32_t need, uint32_t *out, uint32_t *got)
{
    uint32_t end = v->sectors, x = hint < end ? hint : 0, first = 0, len = 0, seen, s;
    const uint8_t *p = 0;
#ifdef CONVERT
    int alt = cv_busy(x, 1);
#endif

    for (seen = 0; seen <= end + need; seen++, x++) {
        if (x >= end) {
            if (len >= need)
                break;
            x = len = 0;
            p = 0;
        }
        if (!p || !(x & 4095)) {
            s = bm_sec(v, x);
            p = s ? sector(v, s) : 0;
            if (!p)
                return HP(v)->m.err;
        }
        if (!(x & 31) && !len && !rd32(p + (x >> 3 & 511))) {
            x += 31;                    /* 32 belegte auf einmal */
            seen += 31;
            continue;
        }
#ifdef CONVERT
        if (!(x & 7))
            alt = cv_busy(x, 1);
        if (alt) {
            if (len >= need)
                break;
            len = 0;
            continue;
        }
#endif
        if (p[x >> 3 & 511] >> (x & 7) & 1 && (len || !(x & (align - 1)))) {
            if (!len++)
                first = x;
            if (len == want)
                break;
        } else {
            if (len >= need)
                break;
            len = 0;
        }
    }
    if (len < need)
        return NK_E_FULL;
    *out = first;
    *got = len;
#ifdef CONVERT
    cv_mark(first, len);
#endif
    return set_range(v, first, len, 0);
}

#ifdef CONVERT
/* Sektoren fuer den Inhalt der Datei: die, in denen er schon steht */
static int alloc_data(struct volume *v, uint32_t hint, uint32_t want, uint32_t *out, uint32_t *got)
{
    uint32_t n = want, s = cv_next(&n), k = 0, b, fr = 0;
    const uint8_t *p;
    int r;
    for (; s && k < n && s + k < v->sectors; k++) {
        b = bm_sec(v, s + k);
        p = b ? sector(v, b) : 0;
        if (!p)
            return HP(v)->m.err;
        b = p[(s + k) >> 3 & 511] >> ((s + k) & 7) & 1;
        if (!k)
            fr = b;
        else if (b != fr)
            break;
    }
    if (fr) {
        *out = s;
        *got = k;
        r = set_range(v, s, k, 0);
        return r ? r : cv_got(s, k, 1);
    }
    r = alloc_run(v, hint, k ? k : n, 1, 1, out, got);
    return r ? r : cv_got(*out, *got, 0);
}
#endif

/* Dnode: zuerst aus dem Band dafuer, *out = Sektor */
static int alloc_dnode(struct volume *v, uint32_t near, uint32_t *out)
{
    struct hpfs *f = HP(v);
    uint32_t n = f->dbbmp && f->dbend > f->dbstart ? (f->dbend - f->dbstart + 1) >> 2 : 0, i, g;
    const uint8_t *p = 0;

    for (i = 0; i < n; i++) {
        if (!(i & 4095) && !(p = sector(v, f->dbbmp + (i >> 12))))
            return f->m.err;
        if (!(i & 31) && !rd32(p + (i >> 3 & 511))) {
            i += 31;
            continue;
        }
        if (p[i >> 3 & 511] >> (i & 7) & 1) {
            sector_w(v, f->dbbmp + (i >> 12), 1)[i >> 3 & 511] &= (uint8_t)~(1 << (i & 7));
            *out = f->dbstart + (i << 2);
            return 0;
        }
    }
    return alloc_run(v, near, 4, 4, 4, out, &g);
}

/* Wird mit dem naechsten commit frei. Vorher darf niemand Neues dort schreiben */
static void later(struct volume *v, uint32_t sec, uint32_t n)
{
    struct hpfs *f = HP(v);
    if (f->npend == NPEND) {            /* kommt nicht vor: room() */
        f->hurt = 1;
        return;
    }
    f->pend[f->npend].sec = sec;
    f->pend[f->npend++].n = n;
    vol_wake(v);
}

static int hpfs_commit(struct volume *v);
static int put_meta(struct volume *v, int all);

static int room(struct volume *v)       /* fuer einen Auftrag */
{
    return HP(v)->npend <= NPEND - 16 ? 0 : hpfs_commit(v);
}

static int give_back(struct volume *v, uint32_t sec, uint32_t n)
{
    struct hpfs *f = HP(v);
    uint32_t i;
    uint8_t *p;
    if (n != 4 || !f->dbbmp || sec < f->dbstart || sec > f->dbend)
        return set_range(v, sec, n, 1);
    i = (sec - f->dbstart) >> 2;
    p = sector_w(v, f->dbbmp + (i >> 12), 1);
    if (!p)
        return f->m.err;
    p[i >> 3 & 511] |= (uint8_t)(1 << (i & 7));
    return 0;
}

/* Alles unter einem Baum freigeben; der Knoten selbst bleibt unveraendert */
static int free_tree(struct volume *v, uint32_t sec, int isf, int deep)
{
    uint32_t i, n;
    int r = deep > 8 ? NK_E_IO : 0;
    for (i = 0; !r; i++) {
        const uint8_t *h = node(v, sec, isf ? FNODE_MAGIC : ANODE_MAGIC), *e;
        uint32_t a;
        if (!h)
            return HP(v)->m.err;
        h += isf ? FN_TREE : AN_TREE;
        n = h[T_USED];
        if (i >= n)
            break;
        if (*h & 0x80) {
            a = rd32(h + 8 + 8 * i + 4);
            r = free_tree(v, a, 0, deep + 1);
            if (!r)
                r = set_range(v, a, 1, 1);
        } else {
            e = h + 8 + 12 * i;
            r = set_range(v, rd32(e + 8), rd32(e + 4), 1);
        }
        if (!r && cache_ndirty() >= cache_limit())
            r = put_meta(v, 1);
    }
    return r;
}

/* Fnode mit Inhalt und EAs */
static int free_file(struct volume *v, uint32_t fno)
{
    const uint8_t *p = node(v, fno, FNODE_MAGIC);
    uint32_t el, es, an;
    int r;
    if (!p)
        return HP(v)->m.err;
    el = rd32(p + 44);
    es = rd32(p + 48);
    an = p[FN_FLAG] & 2;
    r = free_tree(v, fno, 1, 0);
    if (!r && el && es) {
        if (an) {
            r = free_tree(v, es, 0, 1);
            if (!r)
                r = set_range(v, es, 1, 1);
        } else
            r = set_range(v, es, (el + 511) >> 9, 1);
    }
    return r ? r : set_range(v, fno, 1, 1);
}

static int hpfs_space(struct volume *v, uint32_t *free_kb)
{
    struct hpfs *f = HP(v);
    uint32_t x, i, n = 0, w;
    if (f->nfree == UNKNOWN) {
        for (x = 0; x < v->sectors; x += 4096) {
            uint32_t s = bm_sec(v, x);
            const uint8_t *p = s ? sector(v, s) : 0;
            if (!p)
                return f->m.err;
            for (i = 0; i < 4096 && x + i < v->sectors; i += 32) {
                w = rd32(p + (i >> 3));
                if (v->sectors - x - i < 32)
                    w &= (1UL << (v->sectors - x - i)) - 1;
                w -= w >> 1 & 0x55555555;       /* Bits zaehlen */
                w = (w & 0x33333333) + (w >> 2 & 0x33333333);
                n += ((w + (w >> 4)) & 0x0F0F0F0F) * 0x01010101 >> 24;
            }
        }
        f->nfree = n;
    }
    *free_kb = f->nfree >> 1;
    return 0;
}

/* --- Bereiche einer Datei aendern ----------------------------------------- */

static int put_sec(struct volume *v, uint32_t s, const uint8_t *p)
{
    uint8_t *d = sector_w(v, s, 1);
    if (!d)
        return HP(v)->m.err;
    memcpy(d, p, 512);
    return 0;
}

static void tree_init(uint8_t *h, int isf, int inner)
{
    memset(h, 0, 8);
    *h = inner ? 0x80 : 0;
    h[T_FREE] = (uint8_t)(isf ? (inner ? 12 : 8) : inner ? 60 : 40);
    wr16(h + 6, 8);
}
static void tree_count(uint8_t *h, int d)
{
    h[T_USED] = (uint8_t)(h[T_USED] + d);
    h[T_FREE] = (uint8_t)(h[T_FREE] - d);
    wr16(h + 6, 8 + h[T_USED] * (*h & 0x80 ? 8UL : 12UL));
}

/* Neuer Anode, noch leer; Inhalt baut der Rufer in an */
static int new_anode(struct volume *v, uint8_t *an, uint32_t near, uint32_t up,
                     int upf, int inner, uint32_t *out)
{
    uint32_t g;
    int r = alloc_run(v, near, 1, 1, 1, out, &g);
    if (r)
        return r;
    memset(an, 0, 512);
    wr32(an, ANODE_MAGIC);
    wr32(an + 4, *out);
    wr32(an + 8, up);
    tree_init(an + AN_TREE, 0, inner);
    an[AN_TREE] |= upf ? 0x20 : 0;
    return 0;
}

/* Bereich (Sektor fs der Datei, l lang, ab d) hinten anhaengen */
static int add_ext(struct volume *v, uint32_t fno, uint32_t fs, uint32_t l, uint32_t d)
{
    struct hpfs *f = HP(v);
    struct wbuf *w = f->w;
    uint32_t path[10], k = 0, i, a, neu = 0, limit = UNKNOWN;
    const uint8_t *q;
    uint8_t *h, *e;
    int r;

    path[0] = fno;                      /* der rechte Rand des Baums */
    for (;;) {
        q = node(v, path[k], k ? ANODE_MAGIC : FNODE_MAGIC);
        if (!q)
            return f->m.err;
        q += k ? AN_TREE : FN_TREE;
        if (!(*q & 0x80))
            break;
        if (!q[T_USED] || q[T_USED] > 60 || k == 8)
            return NK_E_IO;
        path[++k] = rd32(q + 8 + 8 * (q[T_USED] - 1) + 4);
    }
    for (;; k--) {                      /* Blatt, dann nach oben */
        uint8_t *b = k ? w->an : w->fn;
        q = sector(v, path[k]);
        if (!q)
            return f->m.err;
        memcpy(b, q, 512);
        h = b + (k ? AN_TREE : FN_TREE);
        i = h[T_USED];
        if (!neu) {                     /* Blatt */
            e = h + 8 + 12 * i;
            if (i && rd32(e - 12) + rd32(e - 8) == fs && rd32(e - 4) + rd32(e - 8) == d) {
                wr32(e - 8, rd32(e - 8) + l);
                return put_sec(v, path[k], b);
            }
            if (h[T_FREE]) {
                wr32(e, fs);
                wr32(e + 4, l);
                wr32(e + 8, d);
                tree_count(h, 1);
                return put_sec(v, path[k], b);
            }
        } else {
            e = h + 8 + 8 * i;
            if (h[T_FREE]) {
                wr32(e - 8, fs);        /* der bisher letzte reicht bis hier */
                wr32(e, limit);
                wr32(e + 4, neu);
                tree_count(h, 1);
                return put_sec(v, path[k], b);
            }
        }
        if (!k)
            break;
        /* voll: neuer Knoten daneben mit nur diesem Eintrag */
        i = *h & 0x80;
        r = new_anode(v, w->an, path[k], path[k - 1], k == 1, i != 0, &a);
        if (r)
            return r;
        h = w->an + AN_TREE;
        if (i) {
            wr32(h + 8, limit);
            wr32(h + 12, neu);
        } else {
            wr32(h + 8, fs);
            wr32(h + 12, l);
            wr32(h + 16, d);
        }
        tree_count(h, 1);
        r = put_sec(v, a, w->an);
        if (r)
            return r;
        if (i) {                        /* sein Kind haengt jetzt an ihm */
            uint8_t *c = sector_w(v, neu, 1);
            if (!c)
                return f->m.err;
            wr32(c + 8, a);
            c[AN_TREE] &= (uint8_t)~0x20;
        }
        neu = a;
    }
    /* Fnode voll: sein Inhalt zieht in einen Anode um, dann noch einmal */
    h = w->fn + FN_TREE;
    i = *h & 0x80;
    r = new_anode(v, w->an, fno, fno, 1, i != 0, &a);
    if (r)
        return r;
    memcpy(w->an + AN_TREE + 8, h + 8, 96);
    tree_count(w->an + AN_TREE, h[T_USED]);
    r = put_sec(v, a, w->an);
    for (e = h + 8; !r && i && e < h + 8 + 8 * h[T_USED]; e += 8) {
        uint8_t *c = sector_w(v, rd32(e + 4), 1);
        if (!c)
            return f->m.err;
        wr32(c + 8, a);
        c[AN_TREE] &= (uint8_t)~0x20;
    }
    memset(h, 0, 8 + 96);
    tree_init(h, 1, 1);
    wr32(h + 8, UNKNOWN);
    wr32(h + 12, a);
    tree_count(h, 1);
    if (!r)
        r = put_sec(v, fno, w->fn);
    if (!r && neu) {                    /* der schon angelegte Ast haengt daneben */
        uint8_t *c;
        memcpy(w->an, sector(v, a), 512);
        h = w->an + AN_TREE;
        e = h + 8 + 8 * h[T_USED];
        wr32(e - 8, fs);
        wr32(e, UNKNOWN);
        wr32(e + 4, neu);
        tree_count(h, 1);
        r = put_sec(v, a, w->an);
        c = r ? 0 : sector_w(v, neu, 1);
        if (!c)
            return r ? r : f->m.err;
        wr32(c + 8, a);
        c[AN_TREE] &= (uint8_t)~0x20;
        return 0;
    }
    return r ? r : add_ext(v, fno, fs, l, d);
}

/* Ende der Belegung: *n Sektoren der Datei, *end = der hinter dem letzten,
 * *deep = Tiefe des Baums */
static int last_ext(struct volume *v, uint32_t fno, uint32_t *n, uint32_t *end, uint32_t *deep)
{
    const uint8_t *h = node(v, fno, FNODE_MAGIC);
    *n = *end = *deep = 0;
    if (h)
        h += FN_TREE;
    while (h) {
        uint32_t i = h[T_USED];
        if (!i)
            return 0;
        if (i > 60 || *deep > 8)
            return NK_E_IO;
        if (!(*h & 0x80)) {
            h += 8 + 12 * (i - 1);
            *n = rd32(h) + rd32(h + 4);
            *end = rd32(h + 8) + rd32(h + 4);
            return 0;
        }
        ++*deep;
        h = node(v, rd32(h + 8 + 8 * (i - 1) + 4), ANODE_MAGIC);
        if (h)
            h += AN_TREE;
    }
    return HP(v)->m.err;
}

/* Hinten abschneiden, bis die Datei nur noch keep Sektoren belegt. Schneidet nur
 * am rechten Rand, liest den Knoten nach jedem Schritt neu. */
static int cut(struct volume *v, uint32_t sec, int isf, uint32_t keep, int deep)
{
    struct wbuf *w = HP(v)->w;
    uint8_t *b = isf ? w->fn : w->an, *h, *e;
    int r = deep > 8 ? NK_E_IO : 0;

    while (!r) {
        const uint8_t *q = node(v, sec, isf ? FNODE_MAGIC : ANODE_MAGIC);
        uint32_t n, d;
        if (!q)
            return HP(v)->m.err;
        memcpy(b, q, 512);
        h = b + (isf ? FN_TREE : AN_TREE);
        n = h[T_USED];
        if (!n)
            break;
        if (*h & 0x80) {
            e = h + 8 + 8 * (n - 1);
            d = rd32(e + 4);
            if (n > 1 ? rd32(e - 8) < keep : keep)
                return cut(v, d, 0, keep, deep + 1);
            r = free_tree(v, d, 0, deep + 1);
            if (!r)
                r = set_range(v, d, 1, 1);
            memset(e, 0, 8);
            tree_count(h, -1);
            if (n > 1)
                wr32(e - 8, UNKNOWN);
            else {
                uint8_t up = *h & 0x20;
                tree_init(h, isf, 0);
                *h |= up;
            }
        } else {
            uint32_t fs, l;
            e = h + 8 + 12 * (n - 1);
            fs = rd32(e);
            l = rd32(e + 4);
            d = rd32(e + 8);
            if (fs + l <= keep)
                break;
            if (fs < keep) {
                r = set_range(v, d + (keep - fs), fs + l - keep, 1);
                wr32(e + 4, keep - fs);
            } else {
                r = set_range(v, d, l, 1);
                memset(e, 0, 12);
                tree_count(h, -1);
            }
        }
        if (!r)
            r = put_sec(v, sec, b);
    }
    return r;
}

/* Wachsen mehrere Dateien zugleich, nehmen sie sich gegenseitig den Platz dahinter
 * weg. Hat eine schon viele Bereiche und ist der Sektor hinter ihr belegt, geht es
 * deshalb ein Stueck weiter, wo viel frei ist (wie in der 6.x). */
#define GAP 1024
#define BIG 256

static int hpfs_extend(struct vnode *vn, uint32_t size)
{
    struct volume *v = vn->vol;
    struct hpfs *f = HP(v);
    uint32_t need = (size >> 9) + ((size & 511) != 0), n, end, deep, x, got, s;
    const uint8_t *p;
    int r;

    if (vn->end_c && vn->end_i >= need)
        return 0;
    f->m.err = 0;
    r = last_ext(v, vn->n.id, &n, &end, &deep);
    while (!r && n < need) {
        r = NK_E_FULL;
#ifdef CONVERT
        if (cv_dst)
            r = alloc_data(v, end ? end : vn->n.id + 1, need - n, &x, &got);
        else
#endif
        if (deep && end < v->sectors) {
            s = bm_sec(v, end);
            p = s ? sector(v, s) : 0;
            if (!p)
                return f->m.err;
            if (f->nobig)
                f->nobig--;             /* neulich nichts gefunden */
            else if (!(p[end >> 3 & 511] >> (end & 7) & 1)) {
                r = alloc_run(v, end + GAP, BIG, 1, BIG, &x, &got);
                if (!r && got > need - n) {
                    r = set_range(v, x + (need - n), got - (need - n), 1);
                    got = need - n;
                }
                if (r)
                    f->nobig = 100;
            }
        }
        if (r == NK_E_FULL)
            r = alloc_run(v, end ? end : vn->n.id + 1, need - n, 1, 1, &x, &got);
        if (r == NK_E_FULL && f->npend) {
            r = hpfs_commit(v);         /* Geloeschtes wird frei */
            if (!r)
                continue;
        }
        if (r)
            break;
        r = add_ext(v, vn->n.id, n, got, x);
        if (r) {
            set_range(v, x, got, 1);
            break;
        }
        n += got;
        end = x + got;
    }
    vn->end_i = n;
    vn->end_c = !r;
    if (r == NK_E_FULL)                 /* was schon belegt ist, passt nicht zur Groesse */
        cut(v, vn->n.id, 1, (vn->n.size >> 9) + ((vn->n.size & 511) != 0), 0);
    return r;
}

static int hpfs_truncate(struct vnode *vn, uint32_t size)
{
    struct volume *v = vn->vol;
    struct hpfs *f = HP(v);
    uint32_t keep = (size >> 9) + ((size & 511) != 0), i;
    uint8_t *h;
    int r = room(v);

    if (r)
        return r;
    f->m.err = 0;
    vn->end_c = 0;
    vn->n.size = size;
    vnode_changed(vn);
    if (!keep) {                        /* haeufig: gleich neu beschreiben */
        h = (uint8_t *)node(v, vn->n.id, FNODE_MAGIC);
        if (!h)
            return f->m.err;
        h += FN_TREE;
        if (!(*h & 0x80) && h[T_USED] <= 8) {
            for (i = 0; i < h[T_USED]; i++)
                later(v, rd32(h + 8 + 12 * i + 8), rd32(h + 8 + 12 * i + 4));
            sector_w(v, vn->n.id, 1);
            memset(h + 8, 0, 96);
            tree_init(h, 1, 0);
            return 0;
        }
    }
    /* erst die kleinere Groesse auf die Platte, dann den Platz */
    r = hpfs_commit(v);
    if (!r)
        r = cut(v, vn->n.id, 1, keep, 0);
    return r ? r : hpfs_commit(v);
}

/* --- Eintraege anlegen und loeschen --------------------------------------- */

static int get_dn(struct volume *v, uint32_t s)         /* -> w->dn */
{
    struct wbuf *w = HP(v)->w;
    const uint8_t *p;
    if (w->dn_sec == s && s)
        return 0;
    w->dn_sec = 0;
    p = dnode(v, s);
    if (!p)
        return HP(v)->m.err;
    memcpy(w->dn, p, DN_SIZE);
    w->dn_sec = s;
    return 0;
}

static int put_dn(struct volume *v, uint32_t s)
{
    struct hpfs *f = HP(v);
    uint8_t *p = sector_w(v, s, 4);
    if (!p)
        return f->m.err;
    memcpy(p, f->w->dn, DN_SIZE);
    f->w->dn_sec = s;
    f->gen++;
    return 0;
}

static void new_dn(uint8_t *dn, uint32_t self, uint32_t up, int root)
{
    memset(dn, 0, DN_SIZE);
    wr32(dn, DNODE_MAGIC);
    dn[8] = (uint8_t)root;
    wr32(dn + 12, up);
    wr32(dn + 16, self);
}

static void free_dn(struct volume *v, uint32_t s)
{
    if (HP(v)->w->dn_sec == s)
        HP(v)->w->dn_sec = 0;
    later(v, s, 4);
}

static int dos_char(uint8_t c)
{
    static const char nein[] = "\"*+,/:;<=>?[\\]|.";
    uint32_t i;
    for (i = 0; nein[i]; i++)
        if (c == (uint8_t)nein[i])
            return 0;
    return c > ' ';
}
static int is83(const uint8_t *n, uint32_t l)
{
    uint32_t i, b = 0, e = 0, dot = 0;
    for (i = 0; i < l; i++) {
        if (n[i] == '.') {
            if (dot++ || !b)
                return 0;
        } else if (!dos_char(n[i]))
            return 0;
        else if (dot)
            e++;
        else
            b++;
    }
    return b && b <= 8 && e <= 3 && !(dot && !e);
}

/* Eintrag nach d; Ergebnis Laenge */
static uint32_t mk_de(uint8_t *d, const uint8_t *name, uint32_t l, uint8_t flags,
                      uint32_t attr, uint32_t fno, uint32_t t)
{
    uint32_t len = (DE_NAME + l + 3) & ~3UL;
    memset(d, 0, len);
    wr16(d, len);
    d[DE_FLAGS] = flags;
    d[DE_ATTR] = (uint8_t)(attr | (!(flags & (DF_FIRST | DF_LAST)) && !is83(name, l) ? 0x40 : 0));
    wr32(d + DE_FNODE, fno);
    wr32(d + DE_MTIME, t);
    wr32(d + DE_ATIME, t);
    wr32(d + DE_CTIME, t);
    d[DE_NLEN] = (uint8_t)l;
    memcpy(d + DE_NAME, name, l);
    return len;
}
static uint32_t mk_end(uint8_t *d, uint32_t child)
{
    uint32_t l = mk_de(d, (const uint8_t *)"\xFF", 1, DF_LAST, 0, 0, 0);
    if (child) {
        d[DE_FLAGS] |= DF_DOWN;
        wr32(d + l, child);
        l += 4;
        wr16(d, l);
    }
    return l;
}

/* Weg zum Namen im Verzeichnis w->dir: stk[0..dep]; 1 = gefunden (stk[dep] zeigt
 * darauf), 0 = dort im Blatt gehoert er hin, sonst Fehler */
static int descend(struct volume *v, const uint8_t *n, uint32_t l)
{
    struct hpfs *f = HP(v);
    struct wbuf *w = f->w;
    uint32_t dno, off, dl;
    int c, k;

    f->m.err = 0;
    dno = dir_root(v, w->dir);
    for (k = 0; dno && k < DEPTH; k++) {
        const uint8_t *p = dnode(v, dno);
        if (!p)
            return f->m.err;
        for (off = 20;; off += dl) {
            dl = de_len(p, off);
            if (!dl)
                return NK_E_IO;
            c = cmp_de(f, n, l, p + off);
            if (c <= 0)
                break;
        }
        w->stk[k].dno = dno;
        w->stk[k].off = off;
        w->dep = k;
        if (!c)
            return 1;
        if (!(p[off + DE_FLAGS] & DF_DOWN))
            return 0;
        dno = down(p + off);
    }
    return f->m.err ? f->m.err : NK_E_IO;
}

static int set_up(struct volume *v, uint32_t s, uint32_t up, int root)
{
    uint8_t *p = (uint8_t *)dnode(v, s);
    if (!p)
        return HP(v)->m.err;
    sector_w(v, s, 1);
    if (HP(v)->w->dn_sec == s)
        HP(v)->w->dn_sec = 0;
    wr32(p + 12, up);
    p[8] = (uint8_t)root;
    return 0;
}

static int set_root(struct volume *v, uint32_t s)
{
    uint8_t *p = (uint8_t *)node(v, HP(v)->w->dir, FNODE_MAGIC);
    if (!p)
        return HP(v)->m.err;
    sector_w(v, HP(v)->w->dir, 1);
    wr32(p + 64 + 8, s);
    return 0;
}

/* Loeschen und Umbenennen haengen Eintraege um und koennen dabei Dnodes
 * teilen. Der Platz dafuer wird vorher belegt: ginge er erst unterwegs aus,
 * stuende ein anderer Name des Verzeichnisses nirgends mehr. need Stueck
 * muessen es sein, sonst NK_E_FULL, bevor etwas geschehen ist. */
static int hold(struct volume *v, uint32_t need)
{
    struct wbuf *w = HP(v)->w;
    uint32_t max = sizeof w->rsv / sizeof *w->rsv;
    int r = 0, mal = 0;
    if (need > max)
        need = max;
    while (!r && w->nrsv < max) {
        r = alloc_dnode(v, w->dir, &w->rsv[w->nrsv]);
        w->nrsv += !r;
        if (r == NK_E_FULL && HP(v)->npend && !mal++)
            r = hpfs_commit(v);         /* Geloeschtes wird frei */
    }
    return r == NK_E_FULL && w->nrsv >= need ? 0 : r;
}
static int unhold(struct volume *v, int r)
{
    struct wbuf *w = HP(v)->w;
    while (w->nrsv) {
        int e = give_back(v, w->rsv[--w->nrsv], 4);
        r = r ? r : e;
    }
    return r;
}

/* Laesst sich der Eintrag herausnehmen, ohne andere umzuhaengen? Nicht innen im
 * Baum, und nicht, wenn das Blatt dabei leer wird. */
static int easy(struct volume *v, uint32_t dno, uint32_t off)
{
    const uint8_t *p = dnode(v, dno);
    return p && !(p[off + DE_FLAGS] & DF_DOWN) &&
           (p[8] & 1 || used(p) - rd16(p + off) >= 20 + 2 * 32);
}

/* Eintrag tde an stk[k] einfuegen; volle Dnodes teilen, die Mitte wandert hoch */
static int insert(struct volume *v, int k)
{
    struct hpfs *f = HP(v);
    struct wbuf *w = f->w;
    uint8_t *dn = w->dn, *big = 0, *b;
    uint32_t page = NOPAGE, L, R, neu[DEPTH + 2], n = 0;
    int r = 0, i;

    /* Neue Dnodes vorher belegen: wird der Platz knapp, ist noch nichts geschehen */
    for (i = k; i >= 0; i--) {
        const uint8_t *q = dnode(v, w->stk[i].dno);
        if (!q)
            return f->m.err;
        if (used(q) + (i == k ? rd16(w->tde) : 292U) <= DN_SIZE)
            break;
        n++;
    }
    n += i < 0;
    for (i = 0; !r && i < (int)n; i++)
        if (w->nrsv)
            neu[i] = w->rsv[--w->nrsv];
        else
            r = alloc_dnode(v, w->stk[k].dno, &neu[i]);
    if (r) {
        for (i--; i-- > 0; )
            give_back(v, neu[i], 4);
        return r;
    }
    for (;; k--) {
        uint32_t dno = w->stk[k].dno, off = w->stk[k].off, el = rd16(w->tde), ff, t, p, l, q, md, up;
        r = get_dn(v, dno);
        if (r)
            break;
        ff = used(dn);
        if (ff + el <= DN_SIZE) {
            memmove(dn + off + el, dn + off, ff - off);
            memcpy(dn + off, w->tde, el);
            wr32(dn + 4, ff + el);
            r = put_dn(v, dno);
            break;
        }
        if (page == NOPAGE) {
            page = page_alloc();
            if (page == NOPAGE) {
                r = NK_E_NOMEM;
                break;
            }
            big = hal_p2v(page);
        }
        b = big;                        /* alle Eintraege mit dem neuen */
        t = ff - 20 + el;
        memcpy(b, dn + 20, off - 20);
        memcpy(b + off - 20, w->tde, el);
        memcpy(b + off - 20 + el, dn + off, ff - off);
        for (p = 0;; p += l) {
            l = rd16(b + p);
            if (l < 32 || p + l >= t || b[p + DE_FLAGS] & DF_LAST) {
                r = NK_E_IO;
                goto raus;
            }
            if (p + l > t / 2 && !(b[p + DE_FLAGS] & DF_FIRST))
                break;
        }
        L = neu[--n];
        R = k ? 0 : neu[--n];
        up = k ? w->stk[k - 1].dno : R;
        md = b[p + DE_FLAGS] & DF_DOWN ? down(b + p) : 0;
        new_dn(dn, L, up, 0);           /* links: neu */
        memcpy(dn + 20, b, p);
        q = 20 + p;
        q += mk_end(dn + q, md);
        wr32(dn + 4, q);
        r = put_dn(v, L);
        if (r)
            break;
        new_dn(dn, dno, up, 0);         /* rechts: bleibt, wo es war */
        memcpy(dn + 20, b + p + l, t - p - l);
        wr32(dn + 4, 20 + t - p - l);
        r = put_dn(v, dno);
        for (q = 0; !r && md && q < p; q += rd16(b + q))
            r = set_up(v, down(b + q), L, 0);
        if (!r && md)
            r = set_up(v, md, L, 0);
        if (r)
            break;
        memcpy(w->tde, b + p, l);       /* der Trenner zeigt auf links */
        if (!md) {
            l += 4;
            wr16(w->tde, l);
            w->tde[DE_FLAGS] |= DF_DOWN;
        }
        wr32(w->tde + l - 4, L);
        if (!k) {                       /* neue Wurzel */
            new_dn(dn, R, w->dir, 1);
            memcpy(dn + 20, w->tde, l);
            q = 20 + l;
            q += mk_end(dn + q, dno);
            wr32(dn + 4, q);
            r = put_dn(v, R);
            if (!r)
                r = set_root(v, R);
            break;
        }
    }
raus:
    while (n)
        give_back(v, neu[--n], 4);
    if (page != NOPAGE)
        page_free(page);
    return r;
}

/* In Q steht nur noch das Ende mit einem Zeiger auf C: C rueckt an seine Stelle */
static int collapse(struct volume *v, uint32_t Q)
{
    uint8_t *dn = HP(v)->w->dn;
    uint32_t C, G, q, l;
    int r = get_dn(v, Q);
    if (r)
        return r;
    if (!(dn[20 + DE_FLAGS] & DF_LAST) || !(dn[20 + DE_FLAGS] & DF_DOWN))
        return NK_E_IO;
    C = down(dn + 20);
    G = rd32(dn + 12);
    if (dn[8] & 1) {
        r = set_up(v, C, HP(v)->w->dir, 1);
        if (!r)
            r = set_root(v, C);
    } else {
        r = get_dn(v, G);
        if (r)
            return r;
        for (q = 20; (l = de_len(dn, q)) != 0; q += l)
            if (dn[q + DE_FLAGS] & DF_DOWN && down(dn + q) == Q)
                break;
        if (!l)
            return NK_E_IO;
        wr32(dn + q + l - 4, C);
        r = put_dn(v, G);
        if (!r)
            r = set_up(v, C, G, 0);
    }
    if (!r)
        free_dn(v, Q);
    return r;
}

/* Blatt L ist leer: aus dem Baum nehmen, den Trenner darueber neu einfuegen */
static int fix_empty(struct volume *v, uint32_t L)
{
    struct wbuf *w = HP(v)->w;
    uint8_t *dn = w->dn;
    uint32_t Q, A, q, l, prev = 0, ff;
    int r = get_dn(v, L);

    if (r)
        return r;
    Q = rd32(dn + 12);
    r = get_dn(v, Q);
    if (r)
        return r;
    for (q = 20; (l = de_len(dn, q)) != 0; q += l) {
        if (dn[q + DE_FLAGS] & DF_DOWN && down(dn + q) == L)
            break;
        prev = q;
    }
    if (!l)
        return NK_E_IO;
    ff = used(dn);
    if (!(dn[q + DE_FLAGS] & DF_LAST)) {
        memcpy(w->tde, dn + q, l - 4);
        memmove(dn + q, dn + q + l, ff - q - l);
    } else {
        if (q == 20)
            return NK_E_IO;
        l = rd16(dn + prev);
        A = down(dn + prev);
        memcpy(w->tde, dn + prev, l - 4);
        memmove(dn + prev, dn + prev + l, ff - prev - l);
        wr32(dn + prev + rd16(dn + prev) - 4, A);
    }
    ff -= l;
    wr16(w->tde, l - 4);
    w->tde[DE_FLAGS] &= (uint8_t)~DF_DOWN;
    memset(dn + ff, 0, l);
    wr32(dn + 4, ff);
    l = dn[20 + DE_FLAGS] & DF_LAST;
    r = put_dn(v, Q);
    if (r)
        return r;
    free_dn(v, L);
    if (l)
        r = collapse(v, Q);
    if (!r)
        r = descend(v, w->tde + DE_NAME, w->tde[DE_NLEN]);
    return r ? (r > 0 ? NK_E_IO : r) : insert(v, w->dep);
}

/* Eintrag stk[dep] herausnehmen (descend hat ihn gefunden) */
static int delete(struct volume *v)
{
    struct wbuf *w = HP(v)->w;
    uint8_t *dn = w->dn;
    int k = w->dep, i, r;
    uint32_t dno = w->stk[k].dno, off = w->stk[k].off, l, ff, q, po, pl, child, d;

    r = get_dn(v, dno);
    if (r)
        return r;
    l = rd16(dn + off);
    ff = used(dn);
    if (!(dn[off + DE_FLAGS] & DF_DOWN)) {
        memmove(dn + off, dn + off + l, ff - off - l);
        ff -= l;
        memset(dn + ff, 0, l);
        wr32(dn + 4, ff);
        q = k && dn[20 + DE_FLAGS] & DF_LAST;
        r = put_dn(v, dno);
        return r || !q ? r : fix_empty(v, dno);
    }
    /* innerer Knoten: der Vorgaenger, links ganz rechts unten, an seine Stelle */
    child = d = down(dn + off);
    for (i = 0;; i++) {
        r = i > DEPTH ? NK_E_IO : get_dn(v, d);
        if (r)
            return r;
        for (q = 20, po = 0; (pl = de_len(dn, q)) && !(dn[q + DE_FLAGS] & DF_LAST); q += pl)
            po = q;
        if (!pl)
            return NK_E_IO;
        if (!(dn[q + DE_FLAGS] & DF_DOWN))
            break;
        d = down(dn + q);
    }
    if (!po || dn[po + DE_FLAGS] & DF_FIRST) {
        /* links gibt es keinen Namen: der Nachfolger */
        r = get_dn(v, dno);
        if (r)
            return r;
        q = off + l;
        if (!(dn[q + DE_FLAGS] & DF_DOWN))
            return NK_E_IO;
        d = down(dn + q);
        for (i = 0;; i++) {
            r = i > DEPTH ? NK_E_IO : get_dn(v, d);
            if (r)
                return r;
            if (!(dn[20 + DE_FLAGS] & DF_DOWN))
                break;
            d = down(dn + 20);
        }
        po = 20;
        if (dn[20 + DE_FLAGS] & (DF_LAST | DF_FIRST))
            return NK_E_IO;
    }
    ff = used(dn);
    pl = rd16(dn + po);
    memcpy(w->tde, dn + po, pl);
    memmove(dn + po, dn + po + pl, ff - po - pl);
    ff -= pl;
    memset(dn + ff, 0, pl);
    wr32(dn + 4, ff);
    q = dn[20 + DE_FLAGS] & DF_LAST;    /* das Blatt ist jetzt leer */
    r = put_dn(v, d);
    if (!r)
        r = get_dn(v, dno);
    if (r)
        return r;
    wr16(w->tde, pl + 4);
    w->tde[DE_FLAGS] |= DF_DOWN;
    wr32(w->tde + pl, child);
    ff = used(dn);
    memmove(dn + off, dn + off + l, ff - off - l);
    ff -= l;
    memset(dn + ff, 0, l);
    wr32(dn + 4, ff);
    r = insert(v, k);                   /* kann ihn teilen */
    return r || !q ? r : fix_empty(v, d);
}

/* Den Eintrag zur Datei fno suchen: Name nach f->want. Der Fnode kennt nur die
 * ersten 15 Zeichen. */
static int find_fno(struct volume *v, uint32_t dir, uint32_t fno, uint32_t *dno, uint32_t *off)
{
    struct hpfs *f = HP(v);
    const uint8_t *p = node(v, fno, FNODE_MAGIC);
    uint32_t pl, all;
    int r = 0;

    if (!p)
        return f->m.err;
    pl = p[12] < 15 ? p[12] : 15;
    memcpy(f->want, p + 13, pl);
    for (all = 0; all < 2; all++) {     /* zur Not alle durchgehen */
        r = seek(v, dir, f->want, all ? 0 : pl, dno, off);
        for (r = r > 0 ? r - 1 : r; !r; r = step(v, dno, off)) {
            p = dnode(v, *dno);
            if (!p)
                return f->m.err;
            p += *off;
            if (rd32(p + DE_FNODE) == fno && !(p[DE_FLAGS] & DF_FIRST)) {
                f->wlen = p[DE_NLEN];
                memcpy(f->want, p + DE_NAME, f->wlen);
                return 0;
            }
            if (!all && cmp(f, f->want, pl, p + DE_NAME, p[DE_NLEN] < pl ? p[DE_NLEN] : pl))
                break;
        }
        if (r < 0)
            return r;
    }
    return NK_E_NOTFOUND;
}

/* Ab hier darf nichts mehr scheitern; tut es das doch, soll CHKDSK nachsehen */
static int must(struct volume *v, int r)
{
    if (r)
        HP(v)->hurt = 1;
    return r;
}

static void name_fnode(uint8_t *p, const struct hpfs *f, uint32_t up)
{
    memset(p + 12, 0, 16);
    p[12] = f->wlen;
    memcpy(p + 13, f->want, f->wlen < 15 ? f->wlen : 15);
    wr32(p + 28, up);
}

static int hpfs_create(struct vnode *dir, const char *name, uint32_t len,
                       uint32_t attr, struct fsnode *out)
{
    struct volume *v = dir->vol;
    struct hpfs *f = HP(v);
    struct wbuf *w = f->w;
    uint32_t fno, d = 0, g, q;
    int r = take_name(f, name, len, 1);

    if (!r)
        r = room(v);
    if (r)
        return r;
    w->dir = fno_of(dir);
    r = descend(v, f->want, f->wlen);
    if (r)
        return r > 0 ? NK_E_EXISTS : r;
    d = attr & NKA_DIR && f->dbstart > 16 ? f->dbstart - 16 : w->dir;
    r = alloc_run(v, d, 1, 1, 1, &fno, &g);
    if (r == NK_E_FULL && f->npend) {   /* Geloeschtes wird frei */
        r = hpfs_commit(v);
        if (!r)
            r = alloc_run(v, d, 1, 1, 1, &fno, &g);
    }
    d = 0;
    if (!r && attr & NKA_DIR) {
        r = alloc_dnode(v, fno, &d);
        if (r)
            set_range(v, fno, 1, 1);
    }
    if (r)
        return r;
    memset(out, 0, sizeof *out);
    out->id = fno;
    out->attr = attr;
    out->mtime = now();
    memset(w->fn, 0, 512);
    wr32(w->fn, FNODE_MAGIC);
    name_fnode(w->fn, f, w->dir);
    tree_init(w->fn + FN_TREE, 1, 0);
    wr16(w->fn + 184, 0xC4);            /* EAs im Fnode ab hier */
    if (d) {
        wr16(w->fn + FN_FLAG, 0x100);
        wr32(w->fn + 64, UNKNOWN);
        wr32(w->fn + 64 + 8, d);
        tree_count(w->fn + FN_TREE, 1);
        new_dn(w->dn, d, fno, 1);
        q = 20 + mk_de(w->dn + 20, (const uint8_t *)"\1\1", 2, DF_FIRST, NKA_DIR, fno, out->mtime);
        q += mk_end(w->dn + q, 0);
        wr32(w->dn + 4, q);
        r = put_dn(v, d);
    }
    if (!r)
        r = put_sec(v, fno, w->fn);
    if (!r) {
        mk_de(w->tde, f->want, f->wlen, 0, attr, fno, out->mtime);
        r = insert(v, w->dep);
    }
    if (r) {
        if (r != NK_E_FULL)
            must(v, r);
        set_range(v, fno, 1, 1);
        if (d)
            give_back(v, d, 4);
    }
    return r;
}

static int remove1(struct vnode *dir, struct vnode *vn)
{
    struct volume *v = dir->vol;
    struct hpfs *f = HP(v);
    uint32_t dno, off, d = 0;
    const uint8_t *p;
    int r = room(v);

    if (r)
        return r;
    f->m.err = 0;
    if (vn->n.attr & NKA_DIR) {
        d = dir_root(v, vn->n.id);
        r = d ? seek(v, vn->n.id, (const uint8_t *)"", 0, &dno, &off) : f->m.err;
        if (r != 2)
            return r < 0 ? r : NK_E_NOTEMPTY;
        p = dnode(v, d);
        if (!p || p[20 + rd16(p + 20) + DE_FLAGS] & DF_DOWN)
            return p ? NK_E_IO : f->m.err;
    }
    f->w->dir = fno_of(dir);
    r = find_fno(v, f->w->dir, vn->n.id, &dno, &off);
    if (!r)
        r = descend(v, f->want, f->wlen);
    if (r != 1)
        return r ? r : NK_E_IO;
    if (!f->w->nrsv && !easy(v, dno, off)) {
        r = hold(v, (uint32_t)f->w->dep + 2);
        if (r)
            return r;
    }
    r = must(v, delete(v));
    if (!r && d) {
        later(v, d, 4);
        later(v, vn->n.id, 1);
    } else if (!r)
        later(v, vn->n.id, 0);
    return r;
}
static int hpfs_remove(struct vnode *dir, struct vnode *vn)
{
    int r = remove1(dir, vn);
    return unhold(dir->vol, r);
}

static int rename1(struct vnode *dir, struct vnode *vn, struct vnode *dir2,
                       const char *name, uint32_t len, struct vnode *ziel)
{
    struct volume *v = dir->vol;
    struct hpfs *f = HP(v);
    struct wbuf *w = f->w;
    uint32_t dno, off, von = fno_of(dir), nach = fno_of(dir2);
    uint8_t alt[256], *p;
    const uint8_t *e;
    int r = room(v), al;

    if (!r)
        r = hpfs_commit(v);             /* der alte Eintrag stimmt jetzt */
    w->dir = nach;
    if (!r)
        r = hold(v, 4);
    if (r == NK_E_FULL) {               /* geht es auch ohne? */
        r = find_fno(v, von, vn->n.id, &dno, &off);
        al = !r && easy(v, dno, off);
        if (!r && ziel) {
            r = find_fno(v, nach, ziel->n.id, &dno, &off);
            al &= !r && easy(v, dno, off);
        } else if (!r) {
            r = take_name(f, name, len, 1);
            if (!r)
                r = descend(v, f->want, f->wlen);
            e = r ? 0 : dnode(v, w->stk[w->dep].dno);
            al &= r > 0 || (e && used(e) + ((DE_NAME + f->wlen + 3) & ~3UL) <= DN_SIZE);
            r = r > 0 ? 0 : r;          /* nur anders geschrieben, oder unten */
        }
        if (!r && !al)
            r = NK_E_FULL;
    }
    if (!r && ziel) {
        r = remove1(dir2, ziel);
        if (r)
            return r;
    }
    if (!r)
        r = find_fno(v, von, vn->n.id, &dno, &off);
    if (r)
        return r;
    al = f->wlen;
    memcpy(alt, f->want, (uint32_t)al);
    r = take_name(f, name, len, 1);
    if (r)
        return r;
    e = dnode(v, dno);
    if (!e)
        return f->m.err;
    e += off;
    if (von == nach && !cmp(f, alt, (uint32_t)al, f->want, f->wlen)) {
        p = sector_w(v, dno, 4);        /* nur anders geschrieben */
        memcpy(p + off + DE_NAME, f->want, f->wlen);
        f->gen++;
        w->dn_sec = 0;
    } else {
        uint32_t t = rd32(e + DE_ATIME);
        /* erst der neue, dann weg mit dem alten; auf die Platte kommt beides
         * zusammen */
        off = mk_de(w->tde, f->want, f->wlen, 0, e[DE_ATTR] & 0x37, vn->n.id, vn->n.mtime);
        wr32(w->tde + DE_SIZE, rd32(e + DE_SIZE));
        wr32(w->tde + DE_ATIME, t);
        memcpy(w->tde + DE_CTIME, e + DE_CTIME, 10);    /* ..EAs, Codepage */
        w->dir = nach;
        r = descend(v, f->want, f->wlen);
        if (r)
            return r > 0 ? NK_E_EXISTS : r;
        r = insert(v, w->dep);
        if (r)
            return r == NK_E_FULL ? r : must(v, r);
        w->dir = von;
        r = descend(v, alt, (uint32_t)al);
        r = must(v, r == 1 ? delete(v) : r ? r : NK_E_IO);
        if (r)
            return r;
    }
    p = sector_w(v, vn->n.id, 1);
    if (!p)
        return must(v, f->m.err);
    name_fnode(p, f, nach);
    return 0;
}
static int hpfs_rename(struct vnode *dir, struct vnode *vn, struct vnode *dir2,
                       const char *name, uint32_t len, struct vnode *ziel)
{
    int r = rename1(dir, vn, dir2, name, len, ziel);
    return unhold(dir->vol, r);
}

/* --- Auf die Platte -------------------------------------------------------- */

/* Geaenderte Metasektoren schreiben; !all: Verzeichnisse noch nicht */
static int put_meta(struct volume *v, int all)
{
    struct list *l, *n;
    int r = 0;
    for (l = v->mdirty.next; !r && l != &v->mdirty; l = n) {
        struct cpage *p = list_entry(l, struct cpage, lru);
        uint8_t *pg = hal_p2v(p->phys);
        void *q = pg;
        uint32_t m = p->dirty, i, k;
        n = l->next;
        for (i = 0; !all && i < 8; i += 4)
            if (rd32(pg + i * 512) == DNODE_MAGIC)
                m &= ~(15UL << i);
        for (i = 0; !r && i < 8; i += k) {
            for (k = 0; i + k < 8 && m >> (i + k) & 1; k++)
                ;
            if (!k) {
                k = 1;
                continue;
            }
            HP(v)->wrote = 1;
            r = v->dev->write(v->dev, v->start + (p->idx << 3) + i, k, &q, i);
            if (!r)
                cache_clean(p, (uint8_t)(((1UL << k) - 1) << i));
        }
    }
    return r;
}

static int barrier(struct volume *v)
{
    int r = HP(v)->wrote ? v->dev->flush(v->dev) : 0;
    HP(v)->wrote = 0;
    return r;
}

static int put_node(struct volume *v, const struct fsnode *n)
{
    struct hpfs *f = HP(v);
    uint32_t dno, off;
    const uint8_t *q = node(v, n->id, FNODE_MAGIC);
    uint8_t *p;
    int r = q ? find_fno(v, rd32(q + 28), n->id, &dno, &off) : f->m.err;
    if (r == NK_E_NOTFOUND)             /* nach einem Stromausfall mitten im */
        f->hurt = 1;                    /* Verschieben: CHKDSK gleicht es an */
    else if (r)
        return r;
    else {
        p = sector_w(v, dno, 4);
        if (!p)
            return f->m.err;
        f->w->dn_sec = f->w->nrsv = 0;
        p += off;
        p[DE_ATTR] = (uint8_t)((p[DE_ATTR] & 0x50) | (n->attr & 0x27));
        wr32(p + DE_MTIME, n->mtime);
        if (!(n->attr & NKA_DIR))
            wr32(p + DE_SIZE, n->size);
    }
    if (n->attr & NKA_DIR)
        return 0;
    p = sector_w(v, n->id, 1);
    if (!p)
        return f->m.err;
    wr32(p + FN_SIZE, n->size);
    return 0;
}

static int hpfs_commit(struct volume *v)
{
    struct hpfs *f = HP(v);
    int r;

    if (v->failed)
        return NK_E_IO;
    f->m.err = 0;
    r = cache_flush(v);
    while (!r && !list_empty(&v->changed)) {
        struct vnode *vn = list_entry(v->changed.next, struct vnode, chg);
        r = vn->n.id == ID_ROOT ? 0 : put_node(v, &vn->n);
        if (!r)
            vnode_same(vn);
    }
    if (!r)
        r = put_meta(v, 0);
    if (!r && !list_empty(&v->mdirty))
        r = barrier(v);
    if (!r)
        r = put_meta(v, 1);
    if (!r)
        r = barrier(v);
    if (!r && f->npend) {
        while (!r && f->npend) {
            uint32_t s = f->pend[f->npend - 1].sec, n = f->pend[f->npend - 1].n;
            f->npend--;                 /* nach einem Fehler nicht noch einmal */
            r = must(v, n ? give_back(v, s, n) : free_file(v, s));
        }
        if (!r)
            r = put_meta(v, 1);
        if (!r)
            r = barrier(v);
    }
    if (r == NK_E_IO)
        cache_discard(v);
    return r;
}

/* "in Benutzung" im Spareblock */
static int mark(struct volume *v, int clean)
{
    uint8_t *p;
    int r;
    p = sector_w(v, 17, 1);
    if (!p)
        return HP(v)->m.err;
    p[8] = (uint8_t)(clean ? p[8] & ~1 : p[8] | 1);
    r = put_meta(v, 1);
    return r ? r : barrier(v);
}

static int hpfs_prepare(struct volume *v)
{
    struct hpfs *f = HP(v);
    uint32_t page;
    int r = v->failed ? NK_E_IO : v->dev->ro || v->ro ? NK_E_DENIED : 0;
    if (r || f->marked)
        return r;
    if (!f->w) {
        page = page_alloc();
        if (page == NOPAGE)
            return NK_E_NOMEM;
        f->w = hal_p2v(page);
        f->w->dn_sec = f->w->nrsv = 0;
    }
    r = mark(v, 0);
    if (!r)
        f->marked = 1;
    else if (r == NK_E_IO)
        cache_discard(v);
    return r;
}

static void drop_buf(struct hpfs *f)
{
    if (f->w)
        page_free(hal_v2p(f->w));
    f->w = 0;
}

static void hpfs_clean(struct volume *v)
{
    struct hpfs *f = HP(v);
    if (!f->marked || v->failed || hpfs_commit(v) || v->lost || f->hurt || mark(v, 1))
        return;
    f->marked = 0;
    drop_buf(f);
}

static int hpfs_label(struct volume *v, const char *name)
{
    struct hpfs *f = HP(v);
    uint8_t *p = sector_w(v, 0, 1);
    uint32_t i;
    if (!p)
        return f->m.err;
    memset(p + 43, ' ', 11);
    memset(v->label, 0, sizeof v->label);
    for (i = 0; i < 11 && name[i]; i++)
        p[43 + i] = (uint8_t)(v->label[i] = (char)upc(f, (uint8_t)name[i]));
    return 0;
}

static int hpfs_ident(struct volume *v, void *page, uint32_t *serial)
{
    int r = v->dev->read(v->dev, v->start, 1, &page, 0);
    if (!r)
        *serial = rd32((uint8_t *)page + 39);
    return r;
}

/* --- Einhaengen ------------------------------------------------------------ */

static void hpfs_unmount(struct volume *v)
{
    struct hpfs *f = HP(v);
    if (f->m.pg)
        cache_put(f->m.pg);
    drop_buf(f);
    kfree(f);
    v->priv = 0;
    if (v->root)
        vnode_put(v->root);
    v->root = 0;
}

/* Grossbuchstaben und Codepage aus der ersten Tabelle des Datentraegers */
static void codepage(struct volume *v, uint32_t dir)
{
    /* 80h-A5h wie Codepage 437, falls es keine gibt */
    static const uint8_t gross[][2] = {
        { 0x81, 0x9A }, { 0x82, 0x90 }, { 0x84, 0x8E }, { 0x86, 0x8F }, { 0x87, 0x80 },
        { 0x91, 0x92 }, { 0x94, 0x99 }, { 0xA4, 0xA5 }
    };
    struct hpfs *f = HP(v);
    const uint8_t *p;
    uint32_t i, s;
    for (i = 0; i < 128; i++)
        f->up[i] = (uint8_t)(i + 128);
    for (i = 0; i < sizeof gross / 2; i++)
        f->up[gross[i][0] - 128] = gross[i][1];
    p = dir ? node(v, dir, CPD_MAGIC) : 0;
    if (!p || !rd32(p + 4))
        return;
    f->cp850 = rd16(p + 16 + 2) == 850;
    s = rd32(p + 16 + 8);
    i = rd16(p + 16 + 12);
    p = i < 3 ? node(v, s, CPT_MAGIC) : 0;
    if (p && (i = rd16(p + 20 + 2 * i)) <= 0x178)
        memcpy(f->up, p + i + 6, 128);
}

static int hpfs_mount(struct volume *v)
{
    struct fsnode n = { .id = ID_ROOT, .attr = NKA_DIR };
    struct hpfs *f = kmalloc(sizeof *f);
    const uint8_t *p;
    uint32_t cp, i, nsec;

    if (!f)
        return NK_E_NOMEM;
    memset(f, 0, sizeof *f);
    v->priv = f;
    f->nfree = UNKNOWN;
    p = node(v, 16, SB_MAGIC);
    if (!p)
        goto nein;
    f->root = rd32(p + 12);
    nsec = rd32(p + 16);
    f->bmpdir = rd32(p + 24);
    f->dbstart = rd32(p + 52);
    f->dbend = rd32(p + 56);
    f->dbbmp = rd32(p + 60);
    if (!nsec || nsec > v->sectors)
        goto nein;
    p = node(v, 17, SP_MAGIC);
    if (!p)
        goto nein;
    v->dirty_mount = v->ro = p[8] & 1;  /* erst CHKDSK, die Bitmaps koennen luegen */
    cp = rd32(p + 36) ? rd32(p + 32) : 0;
    codepage(v, cp);
    p = sector(v, 0);
    if (!p)
        goto nein;
    memset(v->label, 0, sizeof v->label);
    memcpy(v->label, p + 43, 11);
    for (i = 11; i && (v->label[i - 1] == ' ' || !v->label[i - 1]); i--)
        v->label[i - 1] = 0;
    v->serial = rd32(p + 39);
    if (!dir_root(v, f->root))
        goto nein;
    v->sectors = nsec;
    v->total_kb = nsec >> 1;
    memcpy(v->type, "HPFS", 5);
    v->root = vnode_get(v, &n);
    if (v->root)
        return 0;
nein:
    hpfs_unmount(v);
    *v->type = 0;
    return f->m.err ? f->m.err == NK_E_IO ? NK_E_FORMAT : f->m.err : NK_E_NOMEM;
}

const struct fs_ops hpfs_ops = {
    .name = "HPFS", .mount = hpfs_mount, .unmount = hpfs_unmount,
    .lookup = hpfs_lookup, .readdir = hpfs_readdir, .read = hpfs_read,
    .prepare = hpfs_prepare, .write = hpfs_write, .extend = hpfs_extend,
    .truncate = hpfs_truncate, .create = hpfs_create, .remove = hpfs_remove,
    .rename = hpfs_rename, .commit = hpfs_commit, .clean = hpfs_clean,
    .space = hpfs_space, .label = hpfs_label, .ident = hpfs_ident,
};

#ifdef CONVERT
static int cv_hpfs_used(struct volume *v)
{
    uint32_t x, i, s;
    const uint8_t *p = 0;
    for (x = 0; x < v->sectors; x += 8) {
        if (!(x & 4095)) {
            s = bm_sec(v, x);
            p = s ? sector(v, s) : 0;
            if (!p)
                return HP(v)->m.err;
        }
        for (i = 0; i < 8 && p[x >> 3 & 511] != 0xFF; i++)
            if (!(p[x >> 3 & 511] >> i & 1)) {
                cv_used(x, 8);
                break;
            }
    }
    return 0;
}
static uint32_t cv_hpfs_map(struct vnode *vn, uint32_t sec, uint32_t *run)
{
    HP(vn->vol)->m.err = 0;
    return map(vn->vol, vn->n.id, sec, run);
}
static uint32_t cv_hpfs_unit(struct volume *v, uint32_t *base)
{
    (void)v;
    *base = 0;
    return 1;
}
const struct cv_ops hpfs_cv = { cv_hpfs_used, cv_hpfs_map, cv_hpfs_unit };
#endif
