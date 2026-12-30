/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - exFAT lesen (groessere USB-Sticks und Speicherkarten)
 *
 * Nach der Spezifikation, die Microsoft 2019 offengelegt hat; Vorlage ist
 * EXFAT.IFS der 6.x (ifs/exfat.c). Nur lesend: das Schreiben beruehrt Patente,
 * die bis 2028 laufen (Entscheidung des Nutzers, docs/EXFAT-BOOT.md).
 *
 * Ein Verzeichnis besteht aus Eintraegen zu 32 Byte, eine Datei aus einem Satz:
 * 85h Datei, C0h Lage und Laenge, C1h je 15 Zeichen des Namens. Nummer einer
 * Datei ist ihr erster Cluster; leere haben keinen, sie bekommen die Stelle
 * ihres Eintrags. */
#include "fs.h"
#include "nkapi.h"

#define NOFAT  0x80000000UL             /* fsnode.start: am Stueck, FAT gilt nicht */
#define LEER   0x80000000UL             /* fsnode.id: Datei ohne Cluster */
#define N_BIG  1                        /* fsnode.start: ab 4 GB, nicht zu oeffnen */
/* fsnode.extra: gueltige Laenge der Datei (dahinter Nullen), Laenge des
 * Verzeichnisses */

struct exfat {
    struct metapos m;
    uint32_t fat, heap, nclus, bitmap;  /* Sektoren, Cluster, Cluster */
    uint32_t free_kb;                   /* ~0 = noch nicht gezaehlt */
    uint32_t first, idx, clus;          /* zuletzt gesuchte Stelle einer Kette */
    uint8_t csh;                        /* Cluster = 1 << csh Sektoren */
};

#define XF(v) ((struct exfat *)(v)->priv)

static uint32_t rd16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return *(const uint32_t *)p; }

/* Cluster ci der Kette start; 0 = zu Ende (m.err 0) oder Fehler */
static uint32_t cluster(struct volume *v, uint32_t start, uint32_t ci)
{
    struct exfat *f = XF(v);
    uint32_t c = start & ~NOFAT, i = 0;

    f->m.err = 0;
    if (start & NOFAT)
        return ci < f->nclus && c + ci - 2 < f->nclus ? c + ci : 0;
    if (f->first == c && ci >= f->idx) {
        i = f->idx;
        c = f->clus;
    }
    for (; i < ci; i++) {
        const uint8_t *p = c - 2 < f->nclus ? fs_sector(v, &f->m, f->fat + (c >> 7)) : 0;
        if (!p)
            break;
        c = rd32(p + (c & 127) * 4);
    }
    if (i < ci || c - 2 >= f->nclus) {
        if (c < 0xFFFFFFF8UL && !f->m.err)
            f->m.err = NK_E_IO;
        return 0;
    }
    f->first = start;
    f->idx = ci;
    f->clus = c;
    return c;
}

static uint32_t csec(const struct exfat *f, uint32_t c)
{
    return f->heap + ((c - 2) << f->csh);
}

static int exfat_open(struct vnode *vn, uint32_t flags)
{
    (void)flags;
    return vn->n.start == N_BIG ? NK_E_DENIED : 0;
}

/* --- Verzeichnisse -------------------------------------------------------- */

struct walk {
    uint32_t start, end;                /* Kette, Eintraege darin */
    uint32_t pos;
};

/* Eintrag i; 0 = Ende (m.err 0) oder Fehler */
static const uint8_t *entry(struct volume *v, const struct walk *w, uint32_t i)
{
    struct exfat *f = XF(v);
    uint32_t c;
    const uint8_t *p;
    f->m.err = 0;
    c = i < w->end ? cluster(v, w->start, i >> 4 >> f->csh) : 0;
    p = c ? fs_sector(v, &f->m, csec(f, c) + (i >> 4 & ((1UL << f->csh) - 1))) : 0;
    return p ? p + (i & 15) * 32 : 0;
}

/* Der naechste Satz ab w->pos: name als UTF-8, *len seine Laenge */
static int next(struct volume *v, struct walk *w, struct fsnode *o, char *name,
                uint32_t *len)
{
    struct exfat *f = XF(v);
    const uint8_t *p;
    uint32_t at, n, k, j, nl;

    for (;;) {
        at = w->pos;
        p = entry(v, w, at);
        if (!p || !p[0])
            return p || !f->m.err ? NK_E_NOTFOUND : f->m.err;
        w->pos++;
        if (p[0] != 0x85 || p[1] < 2)
            continue;
        n = p[1];
        memset(o, 0, sizeof *o);
        o->attr = p[4] & (NKA_READONLY | NKA_HIDDEN | NKA_SYSTEM | NKA_DIR | NKA_ARCHIVE);
        o->mtime = unix_time(rd16(p + 14), rd16(p + 12));
        p = entry(v, w, at + 1);
        if (!p)
            return f->m.err ? f->m.err : NK_E_NOTFOUND;
        if (p[0] != 0xC0)
            continue;
        nl = p[3];
        o->size = rd32(p + 28) ? ~0UL : rd32(p + 24);
        o->extra = o->attr & NKA_DIR ? o->size : rd32(p + 12) ? ~0UL : rd32(p + 8);
        o->start = rd32(p + 20);
        o->id = o->start;
        if (rd32(p + 28) && !(o->attr & NKA_DIR)) {
            o->start = N_BIG;
            o->id = LEER | (at + w->start * 512);
        } else if (o->start - 2 >= f->nclus) {
            o->start = 0;
            o->id = LEER | (at + w->start * 512);
            if (o->size)
                continue;               /* Laenge ohne Inhalt: kaputt */
        } else if (p[1] & 2)
            o->start |= NOFAT;
        if (o->attr & NKA_DIR)
            o->size = 0;
        for (k = 2, *len = 0; k <= n && nl; k++) {
            p = entry(v, w, at + k);
            if (!p)
                return f->m.err ? f->m.err : NK_E_NOTFOUND;
            if (p[0] != 0xC1)
                break;
            for (j = 0; j < 15 && nl; j++, nl--)
                *len += utf8_put(name + *len, (uint16_t)rd16(p + 2 + 2 * j));
        }
        if (nl || !*len)
            continue;
        name[*len] = 0;
        w->pos = at + n + 1;
        return 0;
    }
}

static void walk_start(const struct vnode *dir, struct walk *w)
{
    w->start = dir->n.start;
    w->end = dir->n.extra >> 5;
    w->pos = 0;
}

static int same_name(const char *a, uint32_t la, const char *b, uint32_t lb)
{
    while (la && lb)
        if (uni_up(utf8_get(&a, &la)) != uni_up(utf8_get(&b, &lb)))
            return 0;
    return la == lb;
}

static int exfat_lookup(struct vnode *dir, const char *name, uint32_t len,
                        struct fsnode *out)
{
    char *t = kmalloc(FS_NAME);
    struct walk w;
    uint32_t l;
    int r;

    if (!t)
        return NK_E_NOMEM;
    walk_start(dir, &w);
    while (!(r = next(dir->vol, &w, out, t, &l)) && !same_name(t, l, name, len))
        ;
    kfree(t);
    return r;
}

static int exfat_readdir(struct vnode *dir, uint32_t *pos, struct fsnode *out,
                         char *name)
{
    struct walk w;
    uint32_t l;
    int r;
    walk_start(dir, &w);
    w.pos = *pos;
    r = next(dir->vol, &w, out, name, &l);
    *pos = w.pos;
    return r;
}

/* --- Dateien -------------------------------------------------------------- */

static int exfat_read(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    struct volume *v = vn->vol;
    struct exfat *f = XF(v);
    uint32_t s = idx << 3, len = 0, end, got = 0, run, c, o, per = 1UL << f->csh;
    int r = 0;

    if (vn->n.id == ID_META)
        end = v->sectors > s ? v->sectors - s : 0;
    else {
        len = vn->n.extra < vn->n.size ? vn->n.extra : vn->n.size;
        end = (len >> 9) + ((len & 511) != 0);
        end = end > s ? end - s : 0;
    }
    if (end > n << 3)
        end = n << 3;
    if (vn->n.id == ID_META) {
        if (end)
            r = v->dev->read(v->dev, v->start + s, end, pg, 0);
        got = end;
    } else
        while (!r && got < end) {
            c = cluster(v, vn->n.start, (s + got) >> f->csh);
            if (!c)
                return NK_E_IO;
            o = (s + got) & (per - 1);
            for (run = per - o; run < end - got; run += per)
                if (cluster(v, vn->n.start, (s + got + run) >> f->csh) !=
                    c + ((o + run) >> f->csh))
                    break;
            if (run > end - got)
                run = end - got;
            r = v->dev->read(v->dev, v->start + csec(f, c) + o, run, pg, got);
            got += run;
        }
    if (r)
        return r;
    fs_tail(vn, idx, n, got, pg);
    if (vn->n.id != ID_META && got == end && len & 511 && end && s + end == (len >> 9) + 1)
        memset((char *)pg[(end - 1) >> 3] + ((end - 1) & 7) * 512 + (len & 511), 0,
               512 - (len & 511));
    return 0;
}

static int exfat_prepare(struct volume *v) { (void)v; return NK_E_DENIED; }
static int none(struct volume *v) { (void)v; return 0; }
static void nothing(struct volume *v) { (void)v; }

static int exfat_space(struct volume *v, uint32_t *free_kb)
{
    struct exfat *f = XF(v);
    uint32_t i, k, c, w, used = 0;

    if (f->free_kb == ~0UL) {
        for (i = 0; i < f->nclus; i += 4096) {
            const uint32_t *p;
            c = cluster(v, f->bitmap, i >> 12 >> f->csh);
            p = c ? (const uint32_t *)fs_sector(v, &f->m, csec(f, c) +
                                                (i >> 12 & ((1UL << f->csh) - 1))) : 0;
            if (!p)
                return NK_E_IO;
            for (k = 0; k < 128 && i + k * 32 < f->nclus; k++) {
                w = p[k];
                if (f->nclus - i - k * 32 < 32)
                    w &= (1UL << (f->nclus - i - k * 32)) - 1;
                for (; w; w &= w - 1)
                    used++;
            }
        }
        k = f->nclus - used;
        f->free_kb = f->csh ? k << (f->csh - 1) : k >> 1;
    }
    *free_kb = f->free_kb;
    return 0;
}

static int exfat_label(struct volume *v, const char *name)
{
    (void)v; (void)name;
    return NK_E_DENIED;
}

static int exfat_ident(struct volume *v, void *page, uint32_t *serial)
{
    int r = v->dev->read(v->dev, v->start, 1, &page, 0);
    if (!r)
        *serial = rd32((uint8_t *)page + 100);
    return r;
}

/* --- Einhaengen ------------------------------------------------------------ */

static void exfat_unmount(struct volume *v)
{
    struct exfat *f = XF(v);
    if (f->m.pg)
        cache_put(f->m.pg);
    kfree(f);
    v->priv = 0;
    if (v->root)
        vnode_put(v->root);
    v->root = 0;
}

static int exfat_mount(struct volume *v)
{
    struct fsnode n = { .id = ID_ROOT, .attr = NKA_DIR, .extra = 256UL << 20 };
    struct exfat *f = kmalloc(sizeof *f);
    const uint8_t *p;
    struct walk w;
    uint32_t i, ss;

    if (!f)
        return NK_E_NOMEM;
    memset(f, 0, sizeof *f);
    v->priv = f;
    p = fs_sector(v, &f->m, 0);
    if (!p || p[108] < 9 || p[108] > 12 || p[108] + p[109] > 25 || rd32(p + 76))
        goto nein;                      /* Sektoren zu 512 bis 4096 Byte, unter 2 TB */
    ss = p[108] - 9U;
    f->fat = rd32(p + 80) << ss;
    f->heap = rd32(p + 88) << ss;
    f->nclus = rd32(p + 92);
    n.start = rd32(p + 96);
    f->csh = (uint8_t)(p[109] + ss);
    v->serial = rd32(p + 100);
    if (n.start - 2 >= f->nclus || f->nclus >= 0x7FFFFFF0UL || f->heap >= v->sectors ||
        f->nclus > (v->sectors - f->heap) >> f->csh)
        goto nein;
    memcpy(v->type, "EXFAT", 6);
    memset(v->label, 0, sizeof v->label);
    v->total_kb = f->csh ? f->nclus << (f->csh - 1) : f->nclus >> 1;
    v->dirty_mount = 0;
    v->ro = 1;
    f->free_kb = ~0UL;
    w.start = n.start;
    w.end = 256;                        /* Name und Bitmap stehen vorn */
    for (w.pos = 0; (p = entry(v, &w, w.pos)) != 0 && p[0]; w.pos++)
        if (p[0] == 0x83 && p[1] <= 11)
            for (i = 0; i < p[1]; i++)
                v->label[i] = (char)(uni_cp437((uint16_t)rd16(p + 2 + 2 * i)) ?: '_');
        else if (p[0] == 0x81 && !f->bitmap)
            f->bitmap = rd32(p + 20);
    if (f->bitmap)
        v->root = vnode_get(v, &n);
    if (v->root)
        return 0;
nein:
    exfat_unmount(v);
    *v->type = 0;
    return NK_E_FORMAT;
}

const struct fs_ops exfat_ops = {
    .name = "EXFAT", .mount = exfat_mount, .unmount = exfat_unmount,
    .lookup = exfat_lookup, .readdir = exfat_readdir, .read = exfat_read,
    .prepare = exfat_prepare, .commit = none, .clean = nothing,
    .space = exfat_space, .label = exfat_label, .ident = exfat_ident,
    .open = exfat_open,
};
