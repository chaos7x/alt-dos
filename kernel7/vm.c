/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Adressraum eines Prozesses
 *
 * Eine geordnete Liste von Bereichen sagt, was erlaubt ist; Speicher
 * bekommt eine Seite erst beim ersten Zugriff (vm_fault). Unveraenderte
 * Seiten eines Programmabbilds sind bei allen Prozessen dieselben, beim
 * ersten Schreiben bekommt der Prozess eine eigene Kopie. */
#include "proc.h"
#include "fs.h"

#define DOWN(x)  ((x) & ~(PAGE_SIZE - 1))
#define UP(x)    DOWN((x) + PAGE_SIZE - 1)
#define GRAIN    0x10000UL              /* Lage frei gewaehlter Bereiche */

#define reg(p) list_entry(p, struct region, node)

static struct kcache region_cache = { .size = sizeof(struct region) };

int vm_init(struct vm *vm)
{
    list_init(&vm->regions);
    mutex_init(&vm->lock);
    vm->lo = USER_LO;
    return hal_as_init(&vm->as) ? 0 : NK_E_NOMEM;
}

/* Bereich muss ganz im Programmteil liegen; Laenge auf Seiten gerundet */
static int range_ok(const struct vm *vm, uint32_t addr, uint32_t *len)
{
    if ((addr & (PAGE_SIZE - 1)) || addr < vm->lo || addr >= USER_HI ||
        !*len || *len > USER_HI - addr)
        return 0;
    *len = UP(*len);
    return *len <= USER_HI - addr;
}

/* erster Bereich, der hinter addr endet, sonst der Listenkopf */
static struct list *find(struct vm *vm, uint32_t addr)
{
    struct list *p;
    for (p = vm->regions.next; p != &vm->regions; p = p->next)
        if (reg(p)->hi > addr)
            break;
    return p;
}

static int add(struct vm *vm, uint32_t lo, uint32_t len, uint32_t prot,
               const char *src, struct vnode *vn, uint32_t pg,
               uint32_t srclen)
{
    struct list *p = find(vm, lo);
    struct region *r;

    if (p != &vm->regions && reg(p)->lo < lo + len)
        return NK_E_ARG;                /* ueberschneidet sich */
    r = kcache_alloc(&region_cache);
    if (!r)
        return NK_E_NOMEM;
    r->lo = lo;
    r->hi = lo + len;
    r->prot = prot;
    r->src = src;
    r->vn = vn;
    r->pg = pg;
    r->dev = 0;
    if (vn)
        file_use(vn, F_EXEC);
    r->srclen = srclen;
    list_before(p, &r->node);
    return 0;
}

int vm_add(struct vm *vm, uint32_t lo, uint32_t len, uint32_t prot,
           const char *src, struct vnode *vn, uint32_t pg, uint32_t srclen)
{
    int r;
    if (!range_ok(vm, lo, &len))
        return NK_E_ARG;
    mutex_lock(&vm->lock);
    r = add(vm, lo, len, prot, src, vn, pg, srclen);
    mutex_unlock(&vm->lock);
    return r;
}

static int32_t place(struct vm *vm, uint32_t addr, uint32_t len, uint32_t prot,
                     uint32_t dev, uint32_t pg)
{
    struct list *p;
    uint32_t at = addr ? addr : GRAIN;
    int r = NK_E_NOMEM;

    if ((prot & ~7UL) || !range_ok(vm, at, &len))
        return NK_E_ARG;
    mutex_lock(&vm->lock);
    if (!addr)                          /* erste Luecke, die reicht */
        for (p = vm->regions.next; p != &vm->regions; p = p->next) {
            if (reg(p)->lo >= at && reg(p)->lo - at >= len)
                break;
            at = (reg(p)->hi + GRAIN - 1) & ~(GRAIN - 1);
        }
    if (at < USER_HI && len <= USER_HI - at)
        r = add(vm, at, len, prot, 0, 0, pg, 0);
    if (!r)
        reg(find(vm, at))->dev = dev;
    mutex_unlock(&vm->lock);
    return r < 0 ? r : (int32_t)at;
}

int32_t vm_alloc(struct vm *vm, uint32_t addr, uint32_t len, uint32_t prot)
{
    return place(vm, addr, len, prot, 0, 0);
}
int32_t vm_device(struct vm *vm, uint32_t phys, uint32_t len, uint32_t dev)
{
    return place(vm, 0, len, NKP_R | NKP_W, dev, phys >> PAGE_SHIFT);
}

/* Bereich bei addr teilen, falls er darueber hinweggeht */
static int split(struct vm *vm, uint32_t addr)
{
    struct list *p = find(vm, addr);
    struct region *r, *n;

    if (p == &vm->regions || reg(p)->lo >= addr)
        return 0;
    r = reg(p);
    n = kcache_alloc(&region_cache);
    if (!n)
        return NK_E_NOMEM;
    memcpy(n, r, sizeof *n);
    n->lo = r->hi = addr;
    if (n->dev)
        n->pg += (addr - r->lo) >> PAGE_SHIFT;
    if (n->src || n->vn) {
        uint32_t d = addr - r->lo;
        if (n->src)
            n->src += d;
        else
            file_use(n->vn, F_EXEC);
        n->pg += d >> PAGE_SHIFT;
        n->srclen = n->srclen > d ? n->srclen - d : 0;
        if (r->srclen > d)
            r->srclen = d;
    }
    list_add_head(&r->node, &n->node);  /* hinter r */
    return 0;
}

/* Bereich samt seinen Seiten */
static void drop(struct vm *vm, struct region *r)
{
    uint32_t lo = r->lo, hi = r->hi;
    while ((lo = hal_as_next(&vm->as, lo, hi)) < hi) {
        unsigned fl;
        uint32_t phys = hal_as_get(&vm->as, lo, &fl);
        hal_as_clear(&vm->as, lo);
        if (!(fl & HP_SHARED))
            page_free(phys);
        else if (r->vn)
            cache_put_idx(r->vn, r->pg + ((lo - r->lo) >> PAGE_SHIFT));
        lo += PAGE_SIZE;
    }
    if (r->vn)
        file_close(r->vn, F_EXEC);
    list_del(&r->node);
    kfree(r);
}

/* [lo, hi) vollstaendig belegt? Luecken sind ein Fehler des Rufers. */
static int covered(struct vm *vm, uint32_t lo, uint32_t hi)
{
    struct list *p;
    for (p = find(vm, lo); lo < hi; p = p->next) {
        if (p == &vm->regions || reg(p)->lo > lo)
            return 0;
        lo = reg(p)->hi;
    }
    return 1;
}

int vm_free(struct vm *vm, uint32_t addr, uint32_t len)
{
    struct list *p, *next;
    int r = NK_E_ARG;

    if (!len) {                         /* so gross, wie er angelegt wurde */
        mutex_lock(&vm->lock);
        p = find(vm, addr);
        if (p != &vm->regions && reg(p)->lo == addr)
            len = reg(p)->hi - addr;
        mutex_unlock(&vm->lock);
    }
    if (!range_ok(vm, addr, &len))
        return r;
    mutex_lock(&vm->lock);
    if (covered(vm, addr, addr + len) && !(r = split(vm, addr)) &&
        !(r = split(vm, addr + len))) {
        for (p = find(vm, addr); p != &vm->regions && reg(p)->lo < addr + len;
             p = next) {
            next = p->next;
            drop(vm, reg(p));
        }
        hal_as_trim(&vm->as, addr, addr + len);
    }
    mutex_unlock(&vm->lock);
    return r;
}

int vm_protect(struct vm *vm, uint32_t addr, uint32_t len, uint32_t prot)
{
    struct list *p;
    uint32_t a;
    int r = NK_E_ARG;

    if ((prot & ~7UL) || !range_ok(vm, addr, &len))
        return r;
    mutex_lock(&vm->lock);
    if (covered(vm, addr, addr + len) && !(r = split(vm, addr)) &&
        !(r = split(vm, addr + len))) {
        for (p = find(vm, addr); p != &vm->regions && reg(p)->lo < addr + len;
             p = p->next)
            if (!reg(p)->dev)           /* Register bleiben, wie sie sind */
                reg(p)->prot = prot;
        /* nur wegnehmen; was dazukommt, traegt vm_fault nach */
        for (a = addr; (a = hal_as_next(&vm->as, a, addr + len)) < addr + len;
             a += PAGE_SIZE) {
            unsigned fl;
            uint32_t phys = hal_as_get(&vm->as, a, &fl);
            if (reg(find(vm, a))->dev)
                continue;
            if (!(prot & NKP_W))
                fl &= ~HP_W;
            if (!prot)
                fl |= HP_HIDDEN;
            hal_as_map(&vm->as, a, phys, fl);   /* Tabelle ist da */
        }
    }
    mutex_unlock(&vm->lock);
    return r;
}

/* belegte Seiten nach Art; Abbild und erster Stapel stehen fest */
void vm_count(struct vm *vm, struct nk_procstat *s)
{
    struct list *p;
    mutex_lock(&vm->lock);
    for (p = vm->regions.next; p != &vm->regions; p = p->next) {
        struct region *r = reg(p);
        uint32_t a, *own = r->src || r->vn ? &s->data_pages :
                           r->hi == USER_HI ? &s->stack_pages : &s->alloc_pages;
        if (r->vn) {
            s->file = r->vn->n.id;
            s->volume = r->vn->vol->letter;
        }
        for (a = r->lo; (a = hal_as_next(&vm->as, a, r->hi)) < r->hi;
             a += PAGE_SIZE) {
            unsigned fl;
            hal_as_get(&vm->as, a, &fl);
            if (!r->dev)
                ++*(fl & HP_SHARED ? &s->code_pages : own);
        }
    }
    mutex_unlock(&vm->lock);
}

/* Seite des Abbilds, off Byte hinter r->lo; bei Dateien gehalten (*cp) */
static int image_page(struct region *r, uint32_t off, uint32_t *phys,
                      struct cpage **cp)
{
    int rc;
    *cp = 0;
    if (r->src) {
        *phys = hal_v2p(r->src + off);
        return 0;
    }
    rc = cache_get(r->vn, r->pg + (off >> PAGE_SHIFT), cp);
    if (!rc)
        *phys = (*cp)->phys;
    return rc;
}

int vm_fault(struct vm *vm, uint32_t addr, int write)
{
    struct list *p;
    struct region *r;
    struct cpage *cp = 0;               /* hier geholt, noch abzugeben */
    uint32_t page = DOWN(addr), phys, off, neu, n = 0;
    unsigned fl;
    char *v;
    int rc = NK_E_PTR;

    mutex_lock(&vm->lock);
    p = find(vm, addr);
    if (p == &vm->regions || reg(p)->lo > addr)
        goto out;
    r = reg(p);
    if (!r->prot || (write && !(r->prot & NKP_W)))
        goto out;
    off = page - r->lo;
    if (r->dev) {
        rc = hal_as_map(&vm->as, page, (r->pg << PAGE_SHIFT) + off,
                        HP_W | HP_SHARED | r->dev) ? 0 : NK_E_NOMEM;
        goto out;
    }
    phys = hal_as_get(&vm->as, page, &fl);
    if (phys == NOPAGE) {
        fl = 0;
        if (off < r->srclen) {
            rc = image_page(r, off, &phys, &cp);
            if (rc)
                goto out;
        }
        rc = NK_E_NOMEM;
        /* Seite des Abbilds unveraendert zeigen, solange keiner schreibt.
         * Bei Code darf das Ende der Seite auch Fremdes aus derselben Datei
         * enthalten, beschreibbare Seiten brauchen dort Nullen. */
        if (off < r->srclen && !write &&
            (!(r->prot & NKP_W) || r->srclen - off >= PAGE_SIZE)) {
            if (hal_as_map(&vm->as, page, phys, HP_SHARED)) {
                rc = 0;
                cp = 0;                 /* haelt jetzt die Abbildung */
            }
            goto out;
        }
    } else if (!(fl & HP_SHARED) || !write) {
        /* eigene Seite, Rechte kamen dazu (oder ein anderer Thread war
         * schneller): nur eintragen */
        fl &= ~HP_HIDDEN;
        if ((r->prot & NKP_W) && !(fl & HP_SHARED))
            fl |= HP_W;
        hal_as_map(&vm->as, page, phys, fl);
        rc = 0;
        goto out;
    }
    /* neue eigene Seite: Kopie oder Nullen */
    rc = NK_E_NOMEM;
    neu = page_alloc();
    if (neu == NOPAGE && cache_relief())
        neu = page_alloc();             /* Geaendertes ist geschrieben */
    if (neu == NOPAGE)
        goto out;
    v = hal_p2v(neu);
    if (off < r->srclen) {
        n = r->srclen - off < PAGE_SIZE ? r->srclen - off : PAGE_SIZE;
        memcpy(v, hal_p2v(phys), n);
    }
    memset(v + n, 0, PAGE_SIZE - n);
    if (!hal_as_map(&vm->as, page, neu, r->prot & NKP_W ? HP_W : 0)) {
        page_free(neu);
        goto out;
    }
    if (fl & HP_SHARED && r->vn)        /* die gezeigte ist abgeloest */
        cache_put_idx(r->vn, r->pg + (off >> PAGE_SHIFT));
    rc = 0;
out:
    if (cp)
        cache_put(cp);
    mutex_unlock(&vm->lock);
    return rc;
}

void vm_destroy(struct vm *vm)          /* nur noch vm_count kann kommen */
{
    mutex_lock(&vm->lock);
    while (!list_empty(&vm->regions))
        drop(vm, reg(vm->regions.next));
    mutex_unlock(&vm->lock);
    hal_as_free(&vm->as);
}

/* --- Zugriff auf das laufende Programm ---------------------------------- */

static int user_ok(uint32_t a, uint32_t n)
{
    return a >= current->proc->vm.lo && a < USER_HI && n <= USER_HI - a;
}

int copy_in(void *d, uint32_t user, uint32_t n)
{
    return !n || (user_ok(user, n) && !hal_ucopy(d, (void *)user, n))
           ? 0 : NK_E_PTR;
}

int copy_out(uint32_t user, const void *s, uint32_t n)
{
    return !n || (user_ok(user, n) && !hal_ucopy((void *)user, s, n))
           ? 0 : NK_E_PTR;
}
