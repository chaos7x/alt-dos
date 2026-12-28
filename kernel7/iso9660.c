/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - ISO 9660: CDs und DVDs, nur lesen
 *
 * Nach ECMA-119. Lange Namen aus dem Joliet-Baum, sonst aus Rock Ridge (NM,
 * auch ueber Fortsetzungen, verlegte Verzeichnisse); gibt es beides nicht, die
 * kurzen von ISO 9660. Verhalten wie ISO9660.IFS der 6.x, neu geschrieben.
 * Verzeichnisse liest es ueber v->meta aus dem gemeinsamen Cache. Eine Datei
 * liegt am Stueck: ihre Stelle steht im Eintrag, mehr ist nie nachzusehen.
 * Ton-CDs: cdaudio.c. Noch nicht: mehrere Sitzungen, Dateien in mehreren Stuecken. */
#include "cd.h"

struct iso {
    uint32_t pvd;                       /* Block mit der Beschreibung */
    uint8_t joliet, rock;
    uint8_t skip;                       /* Rock Ridge: davor je Eintrag */
    uint32_t rlen, nlen;
    uint8_t raw[256];                   /* Name aus Rock Ridge, Byte */
    char name[FS_NAME];                 /* fuer lookup, UTF-8 */
};
#define ISO(v) ((struct iso *)(v)->priv)

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}

/* Block (2 KB) aus dem Cache; danach cache_put(*p) */
static const uint8_t *block(struct volume *v, uint32_t b, struct cpage **p, int *r)
{
    *r = b >= v->sectors >> 2 ? NK_E_IO : cache_get(v->meta, b >> 1, p);
    return *r ? 0 : (const uint8_t *)hal_p2v((*p)->phys) + (b & 1) * 2048;
}

/* --- Verzeichnisse ------------------------------------------------------ */

static void add(struct iso *f, char *name, uint16_t u)
{
    if (f->nlen < FS_NAME - 4)
        f->nlen += utf8_put(name + f->nlen, u < ' ' ? '_' : u);
}

/* Byte sind meist UTF-8, auf aelteren CDs Latin-1 */
static void add_bytes(struct iso *f, char *name, const uint8_t *s, uint32_t n)
{
    const char *q = (const char *)s;
    uint32_t k = n;
    int utf = 1;
    while (k)
        utf &= utf8_get(&q, &k) != 0xFFFD;
    for (q = (const char *)s; n;)
        if (utf)
            add(f, name, utf8_get(&q, &n));
        else {
            add(f, name, (uint8_t)*q++);
            n--;
        }
}

/* Rock Ridge: n Byte ab p, was fuer uns ist, nach f und out. 1 = auslassen */
static int rock(struct volume *v, const uint8_t *p, uint32_t n, struct fsnode *out)
{
    struct iso *f = ISO(v);
    struct cpage *pg = 0, *alt;
    unsigned mal;
    int r, weg = 0;

    f->rlen = 0;
    for (mal = 0; mal < 8; mal++) {
        uint32_t cb = 0, co = 0, cn = 0, l;
        for (; n >= 4 && (l = p[2]) >= 4 && l <= n; p += l, n -= l) {
            if (p[0] == 'N' && p[1] == 'M' && l > 5 && !(p[4] & 6)) {
                l -= 5;
                if (l > sizeof f->raw - f->rlen)
                    l = sizeof f->raw - f->rlen;
                memcpy(f->raw + f->rlen, p + 5, l);
                f->rlen += l;
                l = p[2];
            } else if (p[0] == 'C' && p[1] == 'E' && l >= 28) {
                cb = rd32(p + 4);
                co = rd32(p + 12);
                cn = rd32(p + 20);
            } else if (p[0] == 'C' && p[1] == 'L' && l >= 12) {
                out->start = rd32(p + 4);       /* hierher gehoert es */
                out->attr |= NKA_DIR;
                out->size = 0;
            } else if (p[0] == 'R' && p[1] == 'E')
                weg = 1;                        /* dort liegt es nur */
            else if (p[0] == 'S' && p[1] == 'T')
                break;
        }
        if (!cn || co >= 2048 || cn > 2048 - co)
            break;
        alt = pg;
        p = block(v, cb, &pg, &r);
        if (alt)
            cache_put(alt);
        if (!p)
            return weg;
        p += co;
        n = cn;
    }
    if (pg)
        cache_put(pg);
    return weg;
}

/* Naechster Eintrag ab *pos (Byte im Verzeichnis); name fasst FS_NAME */
static int entry(struct vnode *dir, uint32_t *pos, struct fsnode *out, char *name)
{
    struct volume *v = dir->vol;
    struct iso *f = ISO(v);
    struct cpage *p;
    const uint8_t *b, *e;
    uint32_t o, i, l;
    int r;

    if (!dir->end_i) {                  /* Laenge: aus seinem "." */
        b = block(v, dir->n.start, &p, &r);
        if (!b)
            return r;
        dir->end_i = rd32(b + 10);
        l = b[0];
        cache_put(p);
        if (l < 34 || !dir->end_i)
            return NK_E_IO;
    }
    while (*pos < dir->end_i) {
        b = block(v, dir->n.start + (*pos >> 11), &p, &r);
        if (!b)
            return r;
        for (o = *pos & 2047; o < 2048 - 33; o += l) {
            e = b + o;
            l = e[0];
            if (l < 34 || l > 2048 - o || 33U + e[32] > l)
                break;                  /* der Rest ist Fuellung */
            *pos = (*pos & ~2047UL) + o + l;
            if ((e[32] == 1 && e[33] <= 1) || e[25] & 4)
                continue;               /* "." und "..", zugeordnete Datei */
            out->id = (dir->n.start + ((*pos - 1) >> 11)) << 6 | o >> 5;
            out->start = rd32(e + 2) + e[1];
            out->attr = NKA_READONLY | (e[25] & 1 ? NKA_HIDDEN : 0) |
                        (e[25] & 2 ? NKA_DIR : 0);
            out->size = e[25] & 2 ? 0 : rd32(e + 10);
            out->mtime = unix_time((e[18] < 80 ? 0 : (e[18] - 80UL) << 9) |
                                   (uint32_t)e[19] << 5 | e[20],
                                   (uint32_t)e[21] << 11 | (uint32_t)e[22] << 5 |
                                   e[23] >> 1);
            f->nlen = f->rlen = 0;
            i = 33U + e[32] + !(e[32] & 1) + f->skip;
            if (f->rock && i < l && rock(v, e + i, l - i, out))
                continue;
            if (f->rlen)
                add_bytes(f, name, f->raw, f->rlen);
            else {
                for (i = 0; i < e[32]; i++) {
                    uint16_t u = e[33 + i];
                    if (f->joliet) {
                        if (++i == e[32])
                            break;
                        u = (uint16_t)(u << 8 | e[33 + i]);
                    }
                    if (u == ';')       /* Versionsnummer */
                        break;
                    add(f, name, u);
                }
                if (f->nlen > 1 && name[f->nlen - 1] == '.')
                    f->nlen--;          /* "README." */
            }
            name[f->nlen] = 0;
            cache_put(p);
            return 0;
        }
        cache_put(p);
        *pos = (*pos | 2047) + 1;
    }
    return NK_E_NOTFOUND;
}

static int iso_lookup(struct vnode *dir, const char *name, uint32_t len,
                      struct fsnode *out)
{
    struct iso *f = ISO(dir->vol);
    uint32_t pos = 0;
    int r;

    while (!(r = entry(dir, &pos, out, f->name))) {
        const char *a = f->name, *b = name;
        uint32_t n = f->nlen, m = len;
        int gleich = 1;
        while (gleich && n && m)
            gleich = uni_up(utf8_get(&a, &n)) == uni_up(utf8_get(&b, &m));
        if (gleich && !n && !m)
            break;
    }
    return r;
}

static int iso_readdir(struct vnode *dir, uint32_t *pos, struct fsnode *out,
                       char *name)
{
    return entry(dir, pos, out, name);
}

/* --- Dateien ------------------------------------------------------------ */

static int iso_read(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    struct volume *v = vn->vol;
    uint32_t at = idx << 3, end = v->sectors, k, o;
    int r = 0;

    if (vn->n.id != ID_META)            /* ganze Bloecke, dahinter Nullen */
        end = ((vn->n.size + 2047UL) >> 11) << 2;
    if (vn->n.size > 0xFFFFF800UL)
        end = 0x200000UL << 2;
    k = end > at ? end - at : 0;
    if (k > n << 3)
        k = n << 3;
    if (vn->n.id != ID_META) {
        if (vn->n.start >= v->sectors >> 2)
            return NK_E_IO;
        at += vn->n.start << 2;
    }
    if (at > v->sectors || k > v->sectors - at)
        return NK_E_IO;
    if (k)
        r = v->dev->read(v->dev, at, k, pg, 0);
    if (r)
        return r;
    o = k << 9;
    if (vn->n.id != ID_META && vn->n.size - (idx << PAGE_SHIFT) < o)
        o = vn->n.size - (idx << PAGE_SHIFT);
    for (; o < n << PAGE_SHIFT; o = (o | (PAGE_SIZE - 1)) + 1)
        memset((char *)pg[o >> PAGE_SHIFT] + (o & (PAGE_SIZE - 1)), 0,
               PAGE_SIZE - (o & (PAGE_SIZE - 1)));
    return 0;
}

/* --- Einhaengen --------------------------------------------------------- */

/* Uhrzeit der Erstellung und Groesse: daran erkennt der Kernel die Start-CD
 * wieder (loader.asm, mkiso.py) */
static uint32_t iso_serial(const uint8_t *pvd)
{
    return rd32(pvd + 821) ^ rd32(pvd + 80);
}

static int iso_ident(struct volume *v, void *page, uint32_t *serial)
{
    int r = v->dev->read(v->dev, ISO(v)->pvd << 2, 4, &page, 0);
    if (!r)
        *serial = iso_serial(page);
    return r;
}

static void iso_unmount(struct volume *v)
{
    kfree(v->priv);
    v->priv = 0;
    vnode_put(v->root);
    v->root = 0;
}

static int iso_mount(struct volume *v)
{
    struct fsnode n = { .id = ID_ROOT, .attr = NKA_DIR | NKA_READONLY };
    struct iso *f;
    struct cpage *p;
    const uint8_t *b;
    uint32_t i, k;
    int r = cdda_mount(v);

    if (!r || r == NK_E_NOMEM)
        return r;
    r = 0;
    f = kmalloc(sizeof *f);
    if (!f)
        return NK_E_NOMEM;
    memset(f, 0, sizeof *f);
    v->priv = f;
    for (i = 16; i < 64 && (b = block(v, i, &p, &r)) != 0; i++) {
        k = memcmp(b + 1, "CD001", 5) ? 255 : b[0];
        if (k == 1 && !f->pvd) {
            f->pvd = i;
            if (!f->joliet)
                n.start = rd32(b + 158) + b[157];
            memcpy(v->label, b + 40, 11);
            for (k = 11; k && (v->label[k - 1] == ' ' || !v->label[k - 1]); k--)
                v->label[k - 1] = 0;
            v->serial = iso_serial(b);
            k = 1;
        } else if (k == 2 && b[88] == '%' && b[89] == '/' &&
                   (b[90] == '@' || b[90] == 'C' || b[90] == 'E')) {
            n.start = rd32(b + 158) + b[157];
            f->joliet = 1;
        }
        cache_put(p);
        if (k == 255)
            break;
    }
    if (!r && !f->pvd)
        r = NK_E_FORMAT;
    if (!r && !f->joliet && (b = block(v, n.start, &p, &r)) != 0) {
        /* "." des Stamms traegt die Kennung von Rock Ridge */
        if (b[0] >= 34 + 7 && b[34] == 'S' && b[35] == 'P' && b[38] == 0xBE &&
            b[39] == 0xEF) {
            f->rock = 1;
            f->skip = b[40];
        }
        cache_put(p);
    }
    v->total_kb = v->sectors >> 1;
    memcpy(v->type, "ISO9660", 8);
    if (!r && !(v->root = vnode_get(v, &n)))
        r = NK_E_NOMEM;
    if (r) {
        *v->type = 0;
        v->priv = 0;
        kfree(f);
    }
    return r;
}

/* --- es bleibt, wie es ist ---------------------------------------------- */

static int none(struct volume *v) { (void)v; return 0; }
static void iso_clean(struct volume *v) { (void)v; }
static int iso_prepare(struct volume *v) { (void)v; return NK_E_DENIED; }
static int iso_label(struct volume *v, const char *n)
{
    (void)v, (void)n;
    return NK_E_DENIED;
}
static int iso_space(struct volume *v, uint32_t *free_kb)
{
    (void)v;
    *free_kb = 0;
    return 0;
}

/* Alles, was vorher prepare braucht, ruft niemand */
const struct fs_ops iso_ops = {
    .name = "ISO9660", .mount = iso_mount, .unmount = iso_unmount,
    .lookup = iso_lookup, .readdir = iso_readdir, .read = iso_read,
    .prepare = iso_prepare, .commit = none, .clean = iso_clean,
    .space = iso_space, .label = iso_label, .ident = iso_ident,
};
