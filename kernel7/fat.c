/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - FAT12, FAT16 und FAT32 mit langen Namen, nur lesend
 *
 * FAT und Verzeichnisse liest es ueber den Cache des rohen Laufwerks
 * (volume.meta), Dateiinhalte direkt in deren Seiten, zusammenhaengende
 * Stuecke mit einem Auftrag. Alles laeuft unter volume.lock. */
#include "fs.h"
#include "nkapi.h"

#define NAME_MAX 255

struct fat {
    uint32_t fat, root, data;           /* Sektoren ab Laufwerksanfang */
    uint32_t root_n;                    /* Sektoren, 0 bei FAT32 */
    uint32_t nclus;                     /* Nummern 2 .. nclus + 1 */
    uint8_t shift;                      /* Sektoren je Cluster, log2 */
    uint8_t bits;
    struct cpage *pg;                   /* zuletzt benutzte Metaseite */
    uint32_t pg_idx;
    uint16_t lfn[NAME_MAX + 14];        /* gerade gelesener langer Name */
    uint16_t want[NAME_MAX + 1];        /* gesuchter, gross */
    char sfn[13];
};
_Static_assert(sizeof(struct fat) <= 1200, "Vorrat fuer kmalloc");

#define FAT(v) ((struct fat *)(v)->priv)

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p)
{
    return rd16(p) | (uint32_t)rd16(p + 2) << 16;
}

/* Sektor des Laufwerks; gilt bis zum naechsten Aufruf */
static const uint8_t *sector(struct volume *v, uint32_t s)
{
    struct fat *f = FAT(v);
    uint32_t idx = s >> 3;

    if (s >= v->sectors)
        return 0;
    if (!f->pg || f->pg_idx != idx) {
        struct cpage *p;
        if (cache_get(v->meta, idx, &p))
            return 0;
        if (f->pg)
            cache_put(f->pg);
        f->pg = p;
        f->pg_idx = idx;
    }
    return (const uint8_t *)hal_p2v(f->pg->phys) + (s & 7) * 512;
}

/* Nachfolger eines Clusters; 0 = Ende, defekt oder nicht lesbar */
static uint32_t next(struct volume *v, uint32_t c)
{
    struct fat *f = FAT(v);
    uint32_t off = f->bits == 12 ? c + (c >> 1) : c * (f->bits >> 3), n;
    const uint8_t *s = sector(v, f->fat + (off >> 9));

    if (!s)
        return 0;
    s += off & 511;
    if (f->bits == 32)
        n = rd32(s) & 0x0FFFFFFF;
    else if (f->bits == 16)
        n = rd16(s);
    else {
        n = *s;                         /* kann ueber den Sektor gehen */
        s = sector(v, f->fat + ((off + 1) >> 9));
        if (!s)
            return 0;
        n |= (uint32_t)s[(off + 1) & 511] << 8;
        n = c & 1 ? n >> 4 : n & 0xFFF;
    }
    return n >= 2 && n < f->nclus + 2 ? n : 0;
}

/* Sektor sec der Datei -> Sektor des Laufwerks. *run: so viele (bis max)
 * folgen dort aufeinander. 0 = es gibt ihn nicht. */
static uint32_t map(struct vnode *vn, uint32_t sec, uint32_t max, uint32_t *run)
{
    struct volume *v = vn->vol;
    struct fat *f = FAT(v);
    uint32_t spc = 1UL << f->shift, i = sec >> f->shift, k, c, r;

    if (vn->n.id == ID_ROOT && f->root_n) {
        *run = sec < f->root_n ? f->root_n - sec : 0;
        if (*run > max)
            *run = max;
        return *run ? f->root + sec : 0;
    }
    if (vn->pos_c && vn->pos_i <= i) {  /* weiter ab dem letzten Mal */
        k = vn->pos_i;
        c = vn->pos_c;
    } else {
        k = 0;
        c = vn->n.start;
        if (c < 2 || c >= f->nclus + 2)
            return 0;
    }
    for (; k < i; k++)
        if (k >= f->nclus || !(c = next(v, c)))
            return 0;                   /* zu kurz oder im Kreis */
    k = c;
    r = spc - (sec & (spc - 1));
    while (r < max) {
        uint32_t n = next(v, k);
        if (n != k + 1)
            break;
        k = n;
        r += spc;
    }
    vn->pos_i = i;
    vn->pos_c = c;
    *run = r < max ? r : max;
    return f->data + ((c - 2) << f->shift) + (sec & (spc - 1));
}

static int fat_read(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    struct volume *v = vn->vol;
    uint32_t sec = idx << 3, end, got = 0, run, at, tail;
    int r;

    if (vn->n.id == ID_META)
        end = v->sectors;
    else {
        end = vn->n.size >> 9;
        if (vn->n.size & 511)
            end++;
    }
    end = end > sec ? end - sec : 0;
    if (end > n << 3)
        end = n << 3;
    while (got < end) {
        if (vn->n.id == ID_META) {
            at = sec + got;
            run = end - got;
        } else if (!(at = map(vn, sec + got, end - got, &run)))
            return NK_E_IO;
        if (at >= v->sectors || run > v->sectors - at)
            return NK_E_IO;
        r = v->dev->read(v->dev, v->start + at, run, pg, got);
        if (r)
            return r;
        got += run;
    }
    /* hinter dem Ende stehen Nullen, nicht der Rest des Sektors */
    tail = got << 9;
    if (vn->n.id != ID_META && vn->n.size < (idx << PAGE_SHIFT) + tail)
        tail = vn->n.size - (idx << PAGE_SHIFT);
    while (tail < n << PAGE_SHIFT) {
        uint32_t o = tail & (PAGE_SIZE - 1);
        memset((char *)pg[tail >> PAGE_SHIFT] + o, 0, PAGE_SIZE - o);
        tail += PAGE_SIZE - o;
    }
    return 0;
}

/* --- Verzeichnisse ------------------------------------------------------ */

static uint32_t unix_time(uint32_t d, uint32_t t)
{
    static const uint16_t tage[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243,
                                     273, 304, 334 };
    uint32_t y = d >> 9, m = (d >> 5 & 15) - 1, n;  /* seit 1980 */
    if (m > 11)
        return 0;
    n = 3652 + y * 365 + (y + 3) / 4 + tage[m] + (d & 31) - 1;
    if (m > 1 && !(y & 3) && y != 120)
        n++;
    if (y > 120)                        /* 2100 ist kein Schaltjahr */
        n--;
    return n * 86400 + (t >> 11) * 3600 + (t >> 5 & 63) * 60 + (t & 31) * 2;
}

/* Naechster Eintrag ab *pos (zu 32 Byte). Langer Name in f->lfn (Laenge in
 * *ln, 0 = keiner), kurzer in f->sfn. NK_E_NOTFOUND am Ende. */
static int entry(struct vnode *dir, uint32_t *pos, struct fsnode *o,
                 uint32_t *ln)
{
    static const uint8_t platz[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24,
                                       28, 30 };
    struct volume *v = dir->vol;
    struct fat *f = FAT(v);
    uint32_t soll = 0, sum = 0, len = 0, s = 0, run, i;

    for (; *pos < 65536; ++*pos) {      /* mehr erlaubt FAT nicht */
        const uint8_t *e;
        if (!s || !(*pos & 15)) {
            s = map(dir, *pos >> 4, 1, &run);
            if (!s)
                return NK_E_NOTFOUND;
        }
        e = sector(v, s);
        if (!e)
            return NK_E_IO;
        e += (*pos & 15) * 32;
        if (!e[0])
            return NK_E_NOTFOUND;
        if (e[0] == 0xE5) {
            soll = 0;
            continue;
        }
        if ((e[11] & 0x3F) == 0x0F) {   /* Teil eines langen Namens */
            uint32_t nr = e[0] & 0x3F;
            if (e[0] & 0x40) {
                soll = nr && nr <= 20 ? nr : 0;
                sum = e[13];
                len = nr * 13;
            }
            if (!soll || nr != soll || e[13] != sum) {
                soll = 0;
                continue;
            }
            for (i = 0; i < 13; i++) {
                uint32_t k = (nr - 1) * 13 + i;
                f->lfn[k] = rd16(e + platz[i]);
                if (!f->lfn[k] && k < len)
                    len = k;
            }
            soll = nr - 1 ? nr - 1 : 0x100;     /* 100h: vollstaendig */
            continue;
        }
        if (e[11] & 8 || e[0] == '.') { /* Bezeichnung, "." und ".." */
            soll = 0;
            continue;
        }
        *ln = 0;
        if (soll == 0x100 && len && len <= NAME_MAX) {
            uint8_t c = 0;
            for (i = 0; i < 11; i++)
                c = (uint8_t)((c >> 1 | c << 7) + e[i]);
            if (c == sum)
                *ln = len;
        }
        {
            char *p = f->sfn;
            int punkt = 0;
            for (i = 0; i < 11; i++) {
                uint8_t c = e[i];
                if (c == ' ')
                    continue;
                if (i >= 8 && !punkt++)
                    *p++ = '.';
                if (!i && c == 5)       /* steht fuer E5h */
                    c = 0xE5;
                /* NT: klein geschriebene Teile stehen in Byte 12 */
                if (e[12] & (i < 8 ? 8 : 16) && c >= 'A' && c <= 'Z')
                    c |= 0x20;
                *p++ = (char)c;
            }
            *p = 0;
        }
        o->id = s << 4 | (*pos & 15);
        o->start = rd16(e + 26);
        if (f->bits == 32)
            o->start |= (uint32_t)rd16(e + 20) << 16;
        o->attr = e[11] & 0x37;         /* NKA_* wie auf FAT */
        o->size = o->attr & NKA_DIR ? 0 : rd32(e + 28);
        o->mtime = unix_time(rd16(e + 24), rd16(e + 22));
        ++*pos;
        return 0;
    }
    return NK_E_NOTFOUND;
}

static int fat_lookup(struct vnode *dir, const char *name, uint32_t len,
                      struct fsnode *out)
{
    struct fat *f = FAT(dir->vol);
    uint32_t n = 0, pos = 0, ln, i;
    int r;

    while (len) {
        if (n == NAME_MAX)
            return NK_E_NOTFOUND;
        f->want[n++] = uni_up(utf8_get(&name, &len));
    }
    while (!(r = entry(dir, &pos, out, &ln))) {
        for (i = 0; i < ln && i < n && uni_up(f->lfn[i]) == f->want[i]; i++)
            ;
        if (ln && i == n && i == ln)
            break;
        for (i = 0; f->sfn[i] && i < n &&
                    uni_up(cp437_uni((uint8_t)f->sfn[i])) == f->want[i]; i++)
            ;
        if (i == n && !f->sfn[i])
            break;
    }
    return r;
}

static int fat_readdir(struct vnode *dir, uint32_t *pos, struct fsnode *out,
                       char *name)
{
    struct fat *f = FAT(dir->vol);
    uint32_t ln, i;
    int r = entry(dir, pos, out, &ln);

    if (r)
        return r;
    if (ln)
        for (i = 0; i < ln; i++)
            name += utf8_put(name, f->lfn[i]);
    else
        for (i = 0; f->sfn[i]; i++)
            name += utf8_put(name, cp437_uni((uint8_t)f->sfn[i]));
    *name = 0;
    return 0;
}

/* --- Einhaengen --------------------------------------------------------- */

static int fat_mount(struct volume *v)
{
    struct fsnode n = { .id = ID_ROOT, .attr = NKA_DIR };
    struct fat *f = kmalloc(sizeof *f);
    const uint8_t *b;
    uint32_t spc, res, nfat, rootent, total, per, i;

    if (!f)
        return NK_E_NOMEM;
    memset(f, 0, sizeof *f);
    v->priv = f;
    b = sector(v, 0);
    if (!b)
        goto nein;
    spc = b[13];
    res = rd16(b + 14);
    nfat = b[16];
    rootent = rd16(b + 17);
    total = rd16(b + 19) ? rd16(b + 19) : rd32(b + 32);
    per = rd16(b + 22) ? rd16(b + 22) : rd32(b + 36);
    if (b[510] != 0x55 || b[511] != 0xAA || rd16(b + 11) != 512 || !spc ||
        (spc & (spc - 1)) || !res || !nfat || nfat > 2 || !per ||
        total > v->sectors || per > total / nfat)
        goto nein;
    f->shift = (uint8_t)__builtin_ctzl(spc);
    f->fat = res;
    f->root = res + nfat * per;
    f->root_n = (rootent * 32 + 511) >> 9;
    f->data = f->root + f->root_n;
    if (f->data >= total)
        goto nein;
    f->nclus = (total - f->data) >> f->shift;
    f->bits = f->nclus < 4085 ? 12 : f->nclus < 65525 ? 16 : 32;
    if ((f->bits == 32) != (rootent == 0))
        goto nein;
    /* so viele Nummern, wie die FAT wirklich fasst */
    i = f->bits == 12 ? per * 512 / 3 * 2 : f->bits == 16 ? per << 8 : per << 7;
    if (f->nclus + 2 > i)
        goto nein;
    i = f->bits == 32 ? 71 : 43;        /* Bezeichnung */
    if (b[i - 5] == 0x29) {
        memcpy(v->label, b + i, 11);
        for (i = 11; i && (v->label[i - 1] == ' ' || !v->label[i - 1]); i--)
            v->label[i - 1] = 0;
        if (!memcmp(v->label, "NO NAME", 8))
            *v->label = 0;
    }
    if (f->bits == 32)
        n.start = rd32(b + 44) & 0x0FFFFFFF;
    v->total_kb = (f->nclus << f->shift) >> 1;
    v->root = vnode_get(v, &n);
    if (v->root)
        return 0;
nein:
    if (f->pg)
        cache_put(f->pg);
    kfree(f);
    return NK_E_FORMAT;
}

const struct fs_ops fat_ops = {
    .name = "FAT", .mount = fat_mount, .lookup = fat_lookup,
    .readdir = fat_readdir, .read = fat_read,
};
