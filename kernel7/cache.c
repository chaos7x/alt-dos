/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - gemeinsamer Seiten-Cache (include/fs.h)
 *
 * Treffer brauchen nur kurz gesperrte Interrupts; erst wer von der Platte
 * lesen muss, nimmt die Sperre des Laufwerks. Bisher wird nur gelesen, jede
 * Seite ohne Benutzer darf also jederzeit weg. */
#include "fs.h"
#include "nkapi.h"

#define NHASH   256                     /* 1 KB; Ketten bei 32 MB: bis 32 */
#define NVHASH  32
#define AHEAD   8                       /* Seiten, wenn der Reihe nach */

static struct cpage *hash[NHASH];
static struct vnode *vhash[NVHASH];
static struct list lru = LIST_INIT(lru);        /* vorn die aeltesten */
static uint32_t idle, total;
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
    if (p && !p->refs++) {
        list_del(&p->lru);
        idle--;
    }
    hal_irq_restore(f);
    return p;
}

void cache_put(struct cpage *p)
{
    uint32_t f = hal_irq_save();
    if (!--p->refs) {
        list_add_tail(&lru, &p->lru);
        idle++;
    }
    hal_irq_restore(f);
}

void cache_put_idx(struct vnode *vn, uint32_t idx)
{
    uint32_t f = hal_irq_save();
    cache_put(find(vn, idx));
    hal_irq_restore(f);
}

int cache_reclaim(void)
{
    uint32_t f = hal_irq_save();
    int r = !list_empty(&lru);
    if (r) {
        struct cpage *p = list_entry(lru.next, struct cpage, lru), **h;
        list_del(&p->lru);
        for (h = &hash[slot(p->vn, p->idx)]; *h != p; h = &(*h)->hnext)
            ;
        *h = p->hnext;
        idle--;
        total--;
        page_free(p->phys);
        p->vn->pages--;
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
    return p;
}

/* unter der Sperre des Laufwerks: nur hier kommen Seiten dazu */
static int load(struct vnode *vn, uint32_t idx, struct cpage **out)
{
    struct cpage *p[AHEAD];
    void *v[AHEAD];
    uint32_t n = 1, i, f, end;
    int r;

    if (vn->n.id != ID_META && idx == vn->ahead) {
        end = (vn->n.size + PAGE_SIZE - 1) >> PAGE_SHIFT;
        n = end - idx < AHEAD ? end - idx : AHEAD;
    }
    for (i = 0; i < n; i++) {
        /* vn haelt der Rufer: die Seiten koennen es nicht ueberleben */
        if ((i && find(vn, idx + i)) || !(p[i] = page_new(vn, idx + i)))
            break;
        v[i] = hal_p2v(p[i]->phys);
    }
    n = i;
    if (!n)
        return NK_E_NOMEM;
    r = vn->vol->fs->read(vn, idx, n, v);
    if (r && n > 1) {                   /* gelesen werden muss nur die erste */
        while (n > 1) {
            page_free(p[--n]->phys);
            kfree(p[n]);
        }
        r = vn->vol->fs->read(vn, idx, 1, v);
    }
    if (r) {
        for (i = 0; i < n; i++) {
            page_free(p[i]->phys);
            kfree(p[i]);
        }
        return r;
    }
    f = hal_irq_save();
    for (i = 0; i < n; i++) {
        struct cpage **h = &hash[slot(vn, idx + i)];
        p[i]->hnext = *h;
        *h = p[i];
        vn->pages++;
        total++;
        if (i)
            cache_put(p[i]);
    }
    vn->ahead = idx + n;
    hal_irq_restore(f);
    *out = p[0];
    return 0;
}

int cache_get(struct vnode *vn, uint32_t idx, struct cpage **out)
{
    int r = 0;
    *out = hold(vn, idx);
    if (*out)
        return 0;
    mutex_lock(&vn->vol->lock);
    *out = hold(vn, idx);               /* war ein anderer schneller? */
    if (!*out)
        r = load(vn, idx, out);
    mutex_unlock(&vn->vol->lock);
    return r;
}

/* --- Pfade -------------------------------------------------------------- */

static int is_sep(char c) { return c == '\\' || c == '/'; }

int path_open(const char *path, uint32_t len, struct vnode **out)
{
    struct volume *v;
    struct vnode *vn;
    struct fsnode n;
    uint32_t i;
    int r = 0;

    if (len < 2 || path[1] != ':' || (len > 2 && !is_sep(path[2])))
        return NK_E_ARG;
    i = (uint32_t)((path[0] | 0x20) - 'a');
    if (i >= 26 || !(v = volumes[i]))
        return NK_E_NOTFOUND;
    vn = v->root;
    vnode_ref(vn);
    mutex_lock(&v->lock);
    for (i = 2; !r;) {
        uint32_t from;
        while (i < len && is_sep(path[i]))
            i++;
        if (i == len)
            break;
        for (from = i; i < len && !is_sep(path[i]); i++)
            ;
        r = vn->n.attr & NKA_DIR ? v->fs->lookup(vn, path + from, i - from, &n)
                                 : NK_E_NOTFOUND;
        vnode_put(vn);
        vn = 0;
        if (!r && !(vn = vnode_get(v, &n)))
            r = NK_E_NOMEM;
    }
    mutex_unlock(&v->lock);
    *out = vn;
    return r;
}
