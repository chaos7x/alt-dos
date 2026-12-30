/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - gemeinsamer Seiten-Cache (include/fs.h)
 *
 * Treffer brauchen nur kurz gesperrte Interrupts; erst wer von der Platte
 * lesen muss, nimmt die Sperre des Laufwerks. Unveraenderte Seiten ohne
 * Benutzer duerfen jederzeit weg. Geaenderte schreibt cache_flush (Daten) oder
 * das Dateisystem selbst (seine Verwaltungsdaten, wegen der Reihenfolge). */
#include "fs.h"
#include "nkapi.h"

#define NHASH   256                     /* 1 KB; Ketten bei 32 MB: bis 32 */
#define NVHASH  32
#define RUN     16                      /* Seiten je Schreibauftrag */
#define AHEAD   8                       /* Seiten, wenn der Reihe nach */

static struct cpage *hash[NHASH];
static struct vnode *vhash[NVHASH];
static struct list lru = LIST_INIT(lru);        /* vorn die aeltesten */
static uint32_t idle, total, ndirty;
uint32_t cache_hits, cache_misses;      /* nur zur Anzeige */
static struct kcache page_cache = { .size = sizeof(struct cpage) };
static struct kcache vnode_cache = { .size = sizeof(struct vnode) };

static unsigned slot(const struct vnode *vn, uint32_t idx)
{
    return (((uint32_t)vn >> 4) ^ ((uint32_t)vn >> 12) ^ idx) % NHASH;
}
static struct vnode **vslot(const struct volume *v, uint32_t id)
{
    return &vhash[(((uint32_t)v >> 5) ^ id ^ id >> 4) % NVHASH];
}

/* --- Dateien ------------------------------------------------------------ */

struct vnode *vnode_get(struct volume *v, const struct fsnode *n)
{
    struct vnode **h = vslot(v, n->id), *vn;
    uint32_t f = hal_irq_save();

    for (vn = *h; vn; vn = vn->hnext)
        if (vn->vol == v && vn->n.id == n->id)
            break;
    if (!vn && (vn = kcache_alloc(&vnode_cache)) != 0) {
        memset(vn, 0, sizeof *vn);
        vn->vol = v;
        memcpy(&vn->n, n, sizeof *n);
        vn->ahead = n->id == ID_META ? ~0UL : 0;
        vn->hnext = *h;
        *h = vn;
    }
    if (vn)
        vn->refs++;
    hal_irq_restore(f);
    return vn;
}

void vnode_ref(struct vnode *vn)
{
    uint32_t f = hal_irq_save();
    vn->refs++;
    hal_irq_restore(f);
}

static void vnode_check(struct vnode *vn)       /* Interrupts aus */
{
    struct vnode **p;
    if (vn->refs || vn->pages)
        return;
    for (p = vslot(vn->vol, vn->n.id); *p != vn; p = &(*p)->hnext)
        ;
    *p = vn->hnext;
    kfree(vn);
}

void vnode_put(struct vnode *vn)
{
    uint32_t f = hal_irq_save();
    vn->refs--;
    vnode_check(vn);
    hal_irq_restore(f);
}

int vnode_open(const struct volume *v)
{
    uint32_t f = hal_irq_save(), i, n = 0;
    struct vnode *vn;
    for (i = 0; i < NVHASH; i++)
        for (vn = vhash[i]; vn; vn = vn->hnext)
            if (vn->vol == v)
                n += vn->opens;
    hal_irq_restore(f);
    return n != 0;
}

int vnode_left(const struct volume *v)
{
    uint32_t f = hal_irq_save(), i, n = 0;
    struct vnode *vn;
    for (i = 0; i < NVHASH; i++)
        for (vn = vhash[i]; vn; vn = vn->hnext)
            n |= vn->vol == v;
    hal_irq_restore(f);
    return (int)n;
}

/* Angaben geaendert: stehen erst nach dem naechsten commit auf der Platte */
void vnode_changed(struct vnode *vn)
{
    if (vn->changed)
        return;
    vn->changed = 1;
    vnode_ref(vn);
    list_add_tail(&vn->vol->changed, &vn->chg);
}

void vnode_same(struct vnode *vn)
{
    if (!vn->changed)
        return;
    vn->changed = 0;
    list_del(&vn->chg);
    vnode_put(vn);
}

int vnode_peek(const struct volume *v, uint32_t id, struct fsnode *n)
{
    uint32_t f = hal_irq_save();
    struct vnode *vn;
    for (vn = *vslot(v, id); vn; vn = vn->hnext)
        if (vn->vol == v && vn->n.id == id) {
            memcpy(n, &vn->n, sizeof *n);
            break;
        }
    hal_irq_restore(f);
    return vn != 0;
}

struct vnode *vnode_find(const struct volume *v, uint32_t id)
{
    uint32_t f = hal_irq_save();
    struct vnode *vn;
    for (vn = *vslot(v, id); vn; vn = vn->hnext)
        if (vn->vol == v && vn->n.id == id) {
            vn->refs++;
            break;
        }
    hal_irq_restore(f);
    return vn;
}

void vnode_rekey(struct vnode *vn, uint32_t id)
{
    uint32_t f = hal_irq_save();
    struct vnode **p;
    for (p = vslot(vn->vol, vn->n.id); *p != vn; p = &(*p)->hnext)
        ;
    *p = vn->hnext;
    vn->n.id = id;
    p = vslot(vn->vol, id);
    vn->hnext = *p;
    *p = vn;
    hal_irq_restore(f);
}

void vnode_kill(struct vnode *vn)
{
    cache_drop(vn, 0);
    vnode_same(vn);
    vnode_put(vn);
}

/* --- Seiten ------------------------------------------------------------- */

static struct cpage *find(struct vnode *vn, uint32_t idx)
{
    uint32_t f = hal_irq_save();
    struct cpage *p;
    for (p = hash[slot(vn, idx)]; p; p = p->hnext)
        if (p->idx == idx && p->vn == vn)
            break;
    hal_irq_restore(f);
    return p;
}

static struct cpage *hold(struct vnode *vn, uint32_t idx)
{
    uint32_t f = hal_irq_save();
    struct cpage *p = find(vn, idx);
    if (p && !p->refs++ && !p->dirty) {
        list_del(&p->lru);
        idle--;
    }
    hal_irq_restore(f);
    return p;
}

void cache_put(struct cpage *p)
{
    uint32_t f = hal_irq_save();
    if (!--p->refs && !p->dirty) {
        if (p->vn) {
            list_add_tail(&lru, &p->lru);
            idle++;
        } else {                        /* cache_drop, als einer noch las */
            page_free(p->phys);
            kfree(p);
        }
    }
    hal_irq_restore(f);
}

void cache_dirty(struct cpage *p, uint8_t mask)
{
    uint32_t f = hal_irq_save();
    p->bad &= (uint8_t)~mask;           /* wird ja neu geschrieben */
    if (p->vn) {
        if (!p->dirty) {
            struct volume *v = p->vn->vol;
            list_add_tail(p->vn->n.id == ID_META ? &v->mdirty : &v->dirty,
                          &p->lru);
            ndirty++;
            vol_wake(v);
        }
        p->dirty |= mask;
    }
    hal_irq_restore(f);
}

void cache_clean(struct cpage *p, uint8_t mask)
{
    uint32_t f = hal_irq_save();
    if (p->dirty && !(p->dirty &= (uint8_t)~mask)) {
        list_del(&p->lru);
        ndirty--;
        if (!p->refs) {
            list_add_tail(&lru, &p->lru);
            idle++;
        }
    }
    hal_irq_restore(f);
}

uint32_t cache_ndirty(void) { return ndirty; }

uint32_t cache_limit(void)
{
    uint32_t n = pmem_total_pages() / 8;
    return n < 16 ? 16 : n > 512 ? 512 : n;
}

void cache_put_idx(struct vnode *vn, uint32_t idx)
{
    uint32_t f = hal_irq_save();
    cache_put(find(vn, idx));
    hal_irq_restore(f);
}

static void unhash(struct cpage *p)     /* Interrupts aus */
{
    struct cpage **h;
    for (h = &hash[slot(p->vn, p->idx)]; *h != p; h = &(*h)->hnext)
        ;
    *h = p->hnext;
    total--;
    p->vn->pages--;
}

int cache_reclaim(void)
{
    uint32_t f = hal_irq_save();
    int r = !list_empty(&lru);
    if (r) {
        struct cpage *p = list_entry(lru.next, struct cpage, lru);
        list_del(&p->lru);
        unhash(p);
        idle--;
        page_free(p->phys);
        vnode_check(p->vn);
        kfree(p);
    }
    hal_irq_restore(f);
    return r;
}

uint32_t cache_idle(void) { return idle; }
uint32_t cache_pages(void) { return total; }

static struct cpage *page_new(struct vnode *vn, uint32_t idx)
{
    struct cpage *p = kcache_alloc(&page_cache);
    if (!p)
        return 0;
    p->phys = page_alloc();
    if (p->phys == NOPAGE) {
        kfree(p);
        return 0;
    }
    p->vn = vn;
    p->idx = idx;
    p->refs = 1;
    p->dirty = p->bad = 0;
    return p;
}

static void insert(struct cpage *p)     /* Interrupts aus */
{
    struct cpage **h = &hash[slot(p->vn, p->idx)];
    p->hnext = *h;
    *h = p;
    p->vn->pages++;
    total++;
}

/* Speicher ist aus: geaenderte Datenseiten schreiben, dann sind sie wieder
 * zurueckholbar. Unter volume.lock. */
static struct cpage *page_new_wb(struct vnode *vn, uint32_t idx)
{
    struct cpage *p = page_new(vn, idx);
    if (!p && !vn->vol->flushing && !cache_flush(vn->vol))
        p = page_new(vn, idx);
    return p;
}

/* page_new_wb hat vielleicht geschrieben und dabei die FAT gelesen, womoeglich
 * genau diese Seite. Sie ein zweites Mal anzulegen hiesse: Faellt spaeter die
 * neue aus dem Cache, gilt wieder der alte Inhalt, und Dateien verlieren ihr
 * Ende. 1 = es gibt sie schon, p ist wieder frei. */
static int raced(struct vnode *vn, uint32_t idx, struct cpage *p,
                 struct cpage **out)
{
    struct cpage *q = hold(vn, idx);
    if (!q)
        return 0;
    page_free(p->phys);
    kfree(p);
    *out = q;
    return 1;
}

int cache_zero(struct vnode *vn, uint32_t idx, struct cpage **out)
{
    struct cpage *p = hold(vn, idx);
    uint32_t f;
    if (p) {                            /* liegt schon hier */
        *out = p;
        return 0;
    }
    p = page_new_wb(vn, idx);
    if (!p)
        return NK_E_NOMEM;
    if (raced(vn, idx, p, out))
        return 0;
    memset(hal_p2v(p->phys), 0, PAGE_SIZE);
    f = hal_irq_save();
    insert(p);
    hal_irq_restore(f);
    *out = p;
    return 0;
}

/* Sektor sec des Laufwerks steht jetzt mit diesem Inhalt auf der Platte: falls
 * er im Cache liegt, auch dort. Unter volume.lock. */
void cache_patch(struct volume *v, uint32_t sec, const void *data)
{
    uint32_t f = hal_irq_save();
    struct cpage *p = find(v->meta, sec >> 3);
    if (p) {
        memcpy((char *)hal_p2v(p->phys) + ((sec & 7) << 9), data, 512);
        p->bad &= (uint8_t)~(1 << (sec & 7));
    }
    hal_irq_restore(f);
}

/* Seiten ab from weg, ob geschrieben oder nicht. Unter volume.lock. */
void cache_drop(struct vnode *vn, uint32_t from)
{
    uint32_t end = vn->n.size ? ((vn->n.size - 1) >> PAGE_SHIFT) + 1 : 0;
    vn->refs++;                         /* bis hier fertig */
    for (; from < end && vn->pages; from++) {
        uint32_t f = hal_irq_save();
        struct cpage *p = find(vn, from);
        if (p) {
            cache_clean(p, 255);
            if (!p->refs++) {
                list_del(&p->lru);
                idle--;
            }
            unhash(p);
            p->vn = 0;
            cache_put(p);
        }
        hal_irq_restore(f);
    }
    vnode_put(vn);
}

int cache_forget(struct volume *v)
{
    uint32_t i;
    int r = 0;
    for (i = 0; i < NHASH; i++) {
        uint32_t f = hal_irq_save();
        struct cpage *p, *n;
        for (p = hash[i]; p; p = n) {
            n = p->hnext;
            if (p->vn->vol != v)
                continue;
            if (p->refs || p->dirty) {
                r = 1;
                continue;
            }
            list_del(&p->lru);
            unhash(p);
            idle--;
            page_free(p->phys);
            vnode_check(p->vn);
            kfree(p);
        }
        hal_irq_restore(f);
    }
    return r;
}

uint32_t cache_lost;                    /* verlorene Seiten << 8 | Buchstabe */

/* Ein Stueck aus n Seiten liess sich nicht schreiben, sie stehen jetzt am Ende
 * der Liste. Der Treiber hat schon wiederholt, also einzeln: verloren geht
 * nur, was wirklich nicht auf die Platte will, das Dateisystem bleibt
 * benutzbar. Erst wenn drei Seiten nacheinander scheitern, ist es das
 * Laufwerk und nicht der Sektor. */
static int flush_single(struct volume *v, uint32_t n)
{
    int r = 0;
    if ((v->dev->release && v->dev->changed) || v->dev->kind == BK_SERVED) {
        cache_discard(v);
        return NK_E_IO;
    }
    while (n-- && !list_empty(&v->dirty)) {
        struct cpage *p;
        void *pg;
        uint32_t f = hal_irq_save();
        p = list_entry(v->dirty.prev, struct cpage, lru);
        p->refs++;
        cache_clean(p, 255);
        hal_irq_restore(f);
        pg = hal_p2v(p->phys);
        r = v->fs->write(p->vn, p->idx, 1, &pg);
        if (r && r != NK_E_IO) {
            cache_dirty(p, 255);
            cache_put(p);
            return r;
        }
        cache_put(p);
        if (!r) {
            v->badrun = 0;
            continue;
        }
        if (!v->lost)
            kprintf("%c: Daten konnten nicht geschrieben werden und gingen verloren.\n",
                    v->letter);
        v->lost++;
        cache_lost = (cache_lost & ~255UL) + 256 + (uint8_t)v->letter;
        if (++v->badrun == 3) {
            cache_discard(v);
            return NK_E_IO;
        }
    }
    return 0;
}

/* Ein zusammenhaengendes Stueck schreiben */
static int flush_run(struct volume *v)
{
    struct cpage *run[RUN], *p;
    void *pg[RUN];
    struct vnode *vn;
    uint32_t f = hal_irq_save(), n = 0, i, at;
    int r;

    p = list_entry(v->dirty.next, struct cpage, lru);
    vn = p->vn;
    at = p->idx;
    do {
        /* erst sauber, dann schreiben: wer inzwischen aendert, macht die
         * Seite wieder schmutzig */
        p->refs++;
        cache_clean(p, 255);
        run[n] = p;
        pg[n++] = hal_p2v(p->phys);
        p = find(vn, at + n);
    } while (n < RUN && p && p->dirty);
    hal_irq_restore(f);
    r = v->fs->write(vn, at, n, pg);
    for (i = 0; i < n; i++) {
        if (r)
            cache_dirty(run[i], 255);
        cache_put(run[i]);
    }
    if (r == NK_E_IO)
        r = flush_single(v, n);
    return r;
}

int cache_flush(struct volume *v)
{
    int r = 0;
    v->flushing = 1;                    /* nicht aus sich selbst heraus */
    while (!r && !list_empty(&v->dirty))
        r = flush_run(v);
    v->flushing = 0;
    return r;
}

int cache_flush_some(struct volume *v)
{
    int r;
    if (list_empty(&v->dirty))
        return 0;
    v->flushing = 1;
    r = flush_run(v);
    v->flushing = 0;
    return !r;
}

void cache_discard(struct volume *v)
{
    uint32_t f;
    if (!v->failed)
        kprintf("%c: %s, die letzten Änderungen sind verloren.\n", v->letter,
                v->dev->release && v->dev->changed ? "Abgezogen" :
                "Schreiben gescheitert. Das Laufwerk nimmt nichts mehr an");
    if (!v->failed)
        cache_lost = (cache_lost & ~255UL) + 256 + (uint8_t)v->letter;
    v->failed = 1;
    f = hal_irq_save();
    while (!list_empty(&v->dirty))
        cache_clean(list_entry(v->dirty.next, struct cpage, lru), 255);
    while (!list_empty(&v->mdirty))
        cache_clean(list_entry(v->mdirty.next, struct cpage, lru), 255);
    hal_irq_restore(f);
    while (!list_empty(&v->changed))
        vnode_same(list_entry(v->changed.next, struct vnode, chg));
}

int cache_relief(void)
{
    uint32_t i, r = 0;
    for (i = 0; i < 26; i++) {
        struct volume *v = volumes[i];
        /* bedient ein Programm das Laufwerk, braucht das vielleicht selbst
         * gerade Speicher: darauf hier nicht warten */
        if (!v || v->dev->kind == BK_SERVED || list_empty(&v->dirty))
            continue;
        mutex_lock(&v->lock);
        if (!v->flushing && !cache_flush(v))
            r = 1;
        mutex_unlock(&v->lock);
    }
    return (int)r;
}

/* Seite idx des Laufwerks Sektor fuer Sektor; *bad: was nicht geht */
static int pieces(struct volume *v, uint32_t idx, void *pg, uint8_t *bad)
{
    uint32_t i, s = idx << 3;
    if (v->dev->kind != BK_DISK && v->dev->kind != BK_FLOPPY)
        return NK_E_IO;
    for (i = 0; i < 8 && !v->dev->changed; i++)
        if (s + i >= v->sectors)
            memset((char *)pg + (i << 9), 0, 512);
        else if (v->dev->read(v->dev, v->start + s + i, 1, &pg, i)) {
            memset((char *)pg + (i << 9), 0, 512);
            *bad |= (uint8_t)(1 << i);
        }
    return v->dev->changed ? NK_E_IO : 0;
}

/* unter der Sperre des Laufwerks: nur hier kommen Seiten dazu */
static int load(struct vnode *vn, uint32_t idx, struct cpage **out, int single)
{
    struct blkdev *b = vn->vol->dev;
    struct cpage *p[AHEAD];
    void *v[AHEAD];
    uint32_t n = 1, i, f, end;
    int r;

    end = vn->n.id == ID_META ? ((vn->vol->sectors - 1) >> 3) + 1 :
          vn->n.size ? ((vn->n.size - 1) >> PAGE_SHIFT) + 1 : 0;
    if (idx >= end)
        return NK_E_NOTFOUND;           /* inzwischen gekuerzt */
    if (idx == vn->ahead)
        n = end - idx < AHEAD ? end - idx : AHEAD;
    for (i = 0; i < n; i++) {
        /* vn haelt der Rufer: die Seiten koennen es nicht ueberleben */
        if ((i && find(vn, idx + i)) ||
            !(p[i] = i ? page_new(vn, idx + i) : page_new_wb(vn, idx)))
            break;
        v[i] = hal_p2v(p[i]->phys);
    }
    n = i;
    if (!n)
        return NK_E_NOMEM;
    if (raced(vn, idx, p[0], out)) {
        while (n > 1) {
            page_free(p[--n]->phys);
            kfree(p[n]);
        }
        return 0;
    }
    b->quiet += n > 1 || single;        /* der letzte Versuch meldet es genau */
    r = vn->vol->fs->read(vn, idx, n, v);
    b->quiet -= n > 1 || single;
    if (r && n > 1) {                   /* gelesen werden muss nur die erste */
        while (n > 1) {
            page_free(p[--n]->phys);
            kfree(p[n]);
        }
        b->quiet += single;
        r = vn->vol->fs->read(vn, idx, 1, v);
        b->quiet -= single;
    }
    if (r == NK_E_IO && single)
        r = pieces(vn->vol, idx, v[0], &p[0]->bad);
    if (r) {
        for (i = 0; i < n; i++) {
            page_free(p[i]->phys);
            kfree(p[i]);
        }
        return r;
    }
    f = hal_irq_save();
    for (i = 0; i < n; i++) {
        insert(p[i]);
        if (i)
            cache_put(p[i]);
    }
    vn->ahead = idx + n;
    hal_irq_restore(f);
    *out = p[0];
    return 0;
}

struct cpage *cache_peek(struct vnode *vn, uint32_t idx)
{
    return hold(vn, idx);
}

static int get(struct vnode *vn, uint32_t idx, struct cpage **out, int single)
{
    int r = 0;
    *out = hold(vn, idx);
    if (*out) {
        cache_hits++;
        return 0;
    }
    cache_misses++;
    mutex_lock(&vn->vol->lock);
    *out = hold(vn, idx);               /* war ein anderer schneller? */
    if (!*out)
        r = load(vn, idx, out, single);
    mutex_unlock(&vn->vol->lock);
    return r;
}

int cache_get(struct vnode *vn, uint32_t idx, struct cpage **out)
{
    int r = get(vn, idx, out, 0);
    if (!r && (*out)->bad) {
        cache_put(*out);
        r = NK_E_IO;
    }
    return r;
}

int cache_sector(struct volume *v, uint32_t sec, struct cpage **out)
{
    int r = get(v->meta, sec >> 3, out, 1);
    if (!r && (*out)->bad >> (sec & 7) & 1) {
        cache_put(*out);
        r = NK_E_IO;
    }
    return r;
}
