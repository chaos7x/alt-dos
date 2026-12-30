/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - NTFS pruefen und reparieren, fuer CHKDSK und AUTOCHK
 *
 * Gelesen und geaendert wird mit den Funktionen des Kernels: ntfs.c steckt ganz hier
 * drin, nur Cache und Speicher sind andere (gleich darunter). Damit laeuft auch jede
 * Reparatur ueber sein Protokoll: Faellt der Strom aus, ist sie ganz oder gar nicht
 * geschehen.
 *
 * Eine Runde: Saetze (records), was der Reihe nach daraus folgt (lists, clash, files),
 * Verzeichnisse (trees, rebuild), Dateien ohne Verzeichnis (lost), Bitmaps und Kopien
 * (maps). Nach jeder, die etwas geaendert hat, beginnt es von vorn, bis nichts mehr zu
 * tun ist: Eine Reparatur darf so stehen lassen, was erst die naechste Runde findet.
 *
 * REGEL: Vor der ersten Reparatur, die Platz belegt, traegt records in den Bitmaps nach,
 * was benutzt, aber frei gemeldet ist. Zu Unrecht Belegtes gibt erst maps frei. */
#include "chk.h"
#include "../ntfs.c"
#include "tz.h"

/* --- statt des Kernels: Seiten, Cache, Platte -------------------------------- */

#define NPAGE 256                       /* 1 MB, mit wenig Speicher weniger (npages) */
#define NHASH 64
#define AHEAD 8                         /* so viele auf einmal, wenn es der Reihe nach geht */

static struct volume vol;
static struct blkdev dev;
static struct cpage page[NPAGE], *hash[NHASH];
static struct list clean;               /* unbenutzt, die aelteste vorn */
static uint32_t npage, last;
static uint8_t *pool;
static uint32_t npages;
static uint32_t sekunde;

void *kmalloc(size_t n) { return chk_mem(n); }
void kfree(void *p) { chk_free(p); }
void *hal_p2v(uint32_t p) { return (void *)(size_t)p; }
uint32_t hal_v2p(const void *p) { return (uint32_t)(size_t)p; }
void page_free(uint32_t p) { chk_free(hal_p2v(p)); }
uint32_t page_alloc(void)
{
    void *p = chk_mem(PAGE_SIZE);
    return p ? hal_v2p(p) : NOPAGE;
}
uint32_t pmem_free_pages(void) { return 1000; }
uint32_t cache_idle(void) { return 0; }
uint32_t cache_limit(void) { return npages / 2; }
int cache_flush(struct volume *v) { (void)v; return 0; }
void cache_patch(struct volume *v, uint32_t s, const void *d) { (void)v; (void)s; (void)d; }
struct cpage *cache_peek(struct vnode *vn, uint32_t i) { (void)vn; (void)i; return 0; }
struct vnode *vnode_get(struct volume *v, const struct fsnode *n) { (void)v; (void)n; return 0; }
void vnode_put(struct vnode *vn) { (void)vn; }
void vnode_same(struct vnode *vn) { (void)vn; }
void vnode_changed(struct vnode *vn) { (void)vn; }
int vnode_peek(const struct volume *v, uint32_t id, struct fsnode *n) { (void)v; (void)id; (void)n; return 0; }
void kprintf(const char *s, ...) { (void)s; }
uint32_t now(void) { return sekunde; }
void fs_tail(struct vnode *vn, uint32_t idx, uint32_t n, uint32_t got, void *const *pg)
{ (void)vn; (void)idx; (void)n; (void)got; (void)pg; }

void cache_put(struct cpage *p)
{
    if (!--p->refs && !p->dirty)
        list_add_tail(&clean, &p->lru);
}

void cache_clean(struct cpage *p, uint8_t mask)
{
    if (p->dirty && !(p->dirty &= (uint8_t)~mask)) {
        list_del(&p->lru);
        if (!p->refs)
            list_add_tail(&clean, &p->lru);
    }
}

void cache_discard(struct volume *v)
{
    v->failed = 1;
    while (!list_empty(&v->mdirty))
        cache_clean(list_entry(v->mdirty.next, struct cpage, lru), 255);
}

static struct cpage **slot(uint32_t idx)
{
    struct cpage **h = &hash[idx % NHASH];
    while (*h && (*h)->idx != idx)
        h = &(*h)->hnext;
    return h;
}

/* n Seiten ab idx einlesen; die erste ist gehalten */
static int fetch(uint32_t idx, uint32_t n, struct cpage **out)
{
    struct cpage *p[AHEAD], **h;
    uint32_t i, j, s;
    int bad = 0;
    for (i = 0; i < n; i++) {
        if (npage < npages) {
            p[i] = &page[npage];
            p[i]->phys = hal_v2p(pool + npage++ * PAGE_SIZE);
        } else {
            if (list_empty(&clean))
                break;
            p[i] = list_entry(clean.next, struct cpage, lru);
            list_del(&p[i]->lru);
            *slot(p[i]->idx) = p[i]->hnext;
        }
        p[i]->idx = idx + i;
    }
    n = i;
    for (i = 0; i < n; i = j) {         /* was am Stueck liegt, auf einmal */
        for (j = i + 1; j < n && p[j]->phys == p[j - 1]->phys + PAGE_SIZE; j++)
            ;
        s = (idx + i) << 3;
        if (chk_read(s, vol.sectors - s < (j - i) << 3 ? vol.sectors - s : (j - i) << 3,
                     hal_p2v(p[i]->phys)))
            bad = 1;
    }
    for (i = 0; bad && i < n; i++)      /* einzeln: nur die kaputten fehlen */
        for (s = 0; s < 8 && p[i]->idx * 8 + s < vol.sectors; s++) {
            uint8_t *q = (uint8_t *)hal_p2v(p[i]->phys) + s * 512;
            if (chk_read(p[i]->idx * 8 + s, 1, q))
                memset(q, 0, 512);
        }
    for (i = 0; i < n; i++) {
        h = slot(p[i]->idx);
        p[i]->hnext = 0;
        *h = p[i];
        p[i]->refs = !i;
        p[i]->dirty = 0;
        if (i)
            list_add_tail(&clean, &p[i]->lru);
    }
    *out = p[0];
    return n ? 0 : NK_E_NOMEM;
}

const uint8_t *fs_sector(struct volume *v, struct metapos *m, uint32_t s)
{
    uint32_t idx = s >> 3, n = 1;
    struct cpage *p;
    if (s >= v->sectors) {
        m->err = NK_E_IO;
        return 0;
    }
    if (!m->pg || m->idx != idx) {
        if (m->pg)
            cache_put(m->pg);
        m->pg = 0;
        p = *slot(idx);
        if (p) {
            if (!p->refs++ && !p->dirty)
                list_del(&p->lru);
        } else {
            for (; idx == last + 1 && n < AHEAD && idx + n <= (v->sectors - 1) >> 3 &&
                        !*slot(idx + n); n++)
                ;
            m->err = fetch(idx, n, &p);
            if (m->err)
                return 0;
        }
        last = idx + n - 1;
        m->pg = p;
        m->idx = idx;
    }
    return (uint8_t *)hal_p2v(m->pg->phys) + (s & 7) * 512;
}

uint8_t *fs_sector_w(struct volume *v, struct metapos *m, uint32_t s, uint32_t n)
{
    uint8_t *p = (uint8_t *)fs_sector(v, m, s);
    if (p) {
        if (!m->pg->dirty)
            list_add_tail(&v->mdirty, &m->pg->lru);
        m->pg->dirty |= (uint8_t)(((1U << n) - 1) << (s & 7));
    }
    return p;
}

static int dev_io(uint64_t lba, uint32_t n, void *const *pg, uint32_t sec, int put)
{
    uint32_t k;
    for (; n; n -= k, sec += k, lba += k) {
        uint8_t *p = (uint8_t *)pg[sec >> 3] + (sec & 7) * 512;
        k = 8 - (sec & 7) < n ? 8 - (sec & 7) : n;
        if (put ? chk_write((uint32_t)lba, k, p) : chk_read((uint32_t)lba, k, p))
            return NK_E_IO;
    }
    return 0;
}
static int dev_read(struct blkdev *b, uint64_t l, uint32_t n, void *const *pg, uint32_t s)
{ (void)b; return dev_io(l, n, pg, s, 0); }
static int dev_write(struct blkdev *b, uint64_t l, uint32_t n, void *const *pg, uint32_t s)
{ (void)b; return dev_io(l, n, pg, s, 1); }
static int dev_flush(struct blkdev *b) { (void)b; return chk_sync() ? NK_E_IO : 0; }

/* --- Merker ------------------------------------------------------------------- */

static const struct chk *ck;
static struct ntfs *f;
static uint32_t errors, fixed, failed, aborted;

/* je Satz */
enum { S_FREE, S_FILE, S_EXT, S_BAD, S_KIND = 3, S_DIR = 4, S_LATER = 8, S_CLASH = 16,
       S_BUILD = 32, S_OK = 64, S_NAMED = 128 };
static uint8_t *st;
static uint16_t *extra;                 /* Attribute in weiteren Saetzen */
static uint32_t *nh;                    /* Pruefsumme der Namen, minus der Eintraege */
static uint32_t *sz;                    /* Dateien: Pruefsumme der Groesse; Verzeichnisse:
                                         * das darueber */
static uint32_t cap;                    /* Saetze, fuer die das alles reicht */

static uint32_t *used, *dbl;            /* Cluster: belegt, doppelt belegt */
static uint32_t nused, ndbl, nbad, nfile, ndir, sfile, sdir;    /* s: Cluster */

static int bit(const uint32_t *b, uint32_t i) { return b[i >> 5] >> (i & 31) & 1; }
static void set(uint32_t *b, uint32_t i) { b[i >> 5] |= 1UL << (i & 31); }

/* --- Meldungen ------------------------------------------------------------------- */

static void dec(uint32_t n)
{
    char b[11], *p = b + 10;
    *p = 0;
    do
        *--p = (char)('0' + n % 10);
    while (n /= 10);
    chk_out(p);
}

/* Der beste Name im Satz id nach s, *up = sein Verzeichnis. Laenge, 0 = keiner */
static uint32_t name_of(uint32_t id, char *s, uint32_t *up)
{
    uint8_t *a = 0, *p;
    uint32_t n = 0, i, k = 0;
    *s = 0;
    if (id >= f->nrec || load(&vol, id) || !(f->rec[22] & 1))
        return 0;
    while ((a = attr_next(f, a)) != 0) {
        p = a + rd16(a + 20);
        if (rd32(a) != A_NAME || a[8] || rd32(a + 16) < 66 + p[64] * 2U || (n && p[65] == 2))
            continue;
        n = p[64];
        *up = rd32(p);
        for (i = 0, k = 0; i < n; i++)
            s[k++] = (char)(uni_cp437((uint16_t)rd16(p + 66 + 2 * i)) ?: '?');
        if (p[65] != 2)
            break;
    }
    s[k] = 0;
    return k;
}

/* Pfad der Datei; liegen die Namen in anderen Saetzen, nur ihre Nummer */
static void show(uint32_t id)
{
    static char b[256];
    uint32_t weg[24], n = 0, up = 0;
    char dos[3] = { ck->drive, ':', 0 };
    if (id < R_USER && id != R_ROOT) {
        if (name_of(id, b, &up))
            chk_out(b);
        else {
            chk_out("Verwaltungsdatei ");
            dec(id);
        }
        return;
    }
    while (id != R_ROOT && n < 24 && name_of(id, b, &up)) {
        weg[n++] = id;
        id = up;
    }
    if (!n && id != R_ROOT) {
        chk_out("Datei Nr. ");
        dec(id);
        return;
    }
    chk_out(id == R_ROOT ? dos : "...");
    if (!n)
        chk_out("\\");
    while (n) {
        name_of(weg[--n], b, &up);
        chk_out("\\");
        chk_out(b);
    }
}

/* Ein Fehler in Datei id (NONE: allgemein). 1 = beheben */
static int bad(uint32_t id, const char *text)
{
    if (!errors++ && !ck->fix)
        chk_out("Fehler gefunden, Parameter F wurde nicht angegeben.\n"
                "Korrekturen werden nicht auf den Datentr\x84ger geschrieben.\n\n");
    if (id != NONE) {
        show(id);
        chk_out(": ");
    }
    chk_out(text);
    chk_out("\n");
    return ck->fix;
}

/* --- Rahmen fuer Reparaturen --------------------------------------------------------- */

static uint8_t rahmen;

/* Was cut und replace freigaben, gehoert vielleicht noch jemandem: maps entscheidet */
static void keep(void)
{
    struct pend *p;
    while ((p = f->pend) != 0) {
        f->pend = p->next;
        kfree(p);
    }
    f->npend = 0;
}

/* Vor jeder Reparatur. clus, recs: so viel Platz braucht sie (NONE: keinen, und die
 * Bitmaps stimmen vielleicht noch nicht) */
static int open_fix(uint32_t clus, uint32_t recs)
{
    int r = ntfs_prepare(&vol);
    if (r)
        return r;
    rahmen = enter(&vol);
    if (clus != NONE)
        r = ready(&vol, clus, recs);
    if (r)
        leave(&vol, rahmen, r);
    return r;
}

static int close_fix(int r)
{
    r = leave(&vol, rahmen, r);
    keep();
    if (!r && (f->nmeta > 64 || f->npg > npages / 4))
        r = ntfs_commit(&vol);
    if (r)
        failed++;
    else
        fixed++;
    return r;
}

/* --- Saetze ------------------------------------------------------------------------------ */

/* Stuecke von a (in rec) in Ordnung? Ende im Satz oder 0; *n Cluster, *real ohne Luecken */
static uint32_t runs_ok(const uint8_t *a, uint32_t *n, uint32_t *real)
{
    uint32_t o = (uint32_t)(a - f->rec) + rd16(a + 32), end = (uint32_t)(a - f->rec) + rd32(a + 4);
    uint32_t base = 0, k, lcn, was;
    int r;
    for (*n = *real = 0;; *n += k, *real += lcn == NONE ? 0 : k) {
        was = o;
        r = unpack(f, &o, end, &k, &lcn, &base);
        if (r != 1)
            break;
        if (*n + k < k)
            return 0;
    }
    return r || was >= end ? 0 : was;
}

/* Satz in rec bis zum Ende richtig? Sonst: ab welcher Stelle nicht (0 = schon der Kopf) */
#define FINE 0xFFFF
static uint32_t sound(void)
{
    uint32_t o = rd16(f->rec + 20), end = rd32(f->rec + 24), type = 0, n, real, i, nr;
    uint8_t *a, *b;
    if (o & 7 || o < rd16(f->rec + 4) + 2 * rd16(f->rec + 6) || o + 8 > end || end & 7)
        return 0;
    for (;; o += rd32(a + 4), type = rd32(a)) {
        a = f->rec + o;
        if (o + 8 > end)
            return o;
        if (rd32(a) == NONE)
            return o + 8 == end ? FINE : o;
        if (o + 24 > end || rd32(a) < type || rd32(a) & 15 || rd32(a) > 0x100)
            return o;
        /* attr_next prueft die Laengen; dafuer muss es bei a anfangen */
        n = rd32(a + 4);
        if (n < 24 || n & 7 || n > end - o || a[9] * 2U + rd16(a + 10) > n ||
            (a[8] ? n < 64 || rd16(a + 32) >= n || rd32(a + 20)
                  : rd16(a + 20) > n || rd32(a + 16) > n - rd16(a + 20)))
            return o;
        if (a[8]) {
            if (!runs_ok(a, &n, &real) || rd64(a + 24) + 1 != (uint64_t)rd32(a + 16) + n)
                return o;
        } else if (rd32(a) == A_NAME &&
                   (rd32(a + 16) < 66 || rd32(a + 16) < 66 + a[rd16(a + 20) + 64] * 2U ||
                    !a[rd16(a + 20) + 64]))
            return o;
        else if (rd32(a) == A_STD && rd32(a + 16) < 48)
            return o;
        if ((rd32(a) == A_NAME || rd32(a) == A_STD) && (a[8] || a[9]))
            return o;
        nr = rd16(a + 14);
        for (i = rd16(f->rec + 20); i < o; i += rd32(b + 4)) {
            b = f->rec + i;
            if (rd16(b + 14) == nr)
                return o;               /* Nummer doppelt */
        }
    }
}

/* Cluster des Satzes in rec eintragen; owner = die Datei */
static void claim(uint32_t owner)
{
    uint8_t *a = 0;
    uint32_t o, end, n, lcn, base, c;
    int clash = 0;
    while ((a = attr_next(f, a)) != 0) {
        if (!a[8])
            continue;
        o = (uint32_t)(a - f->rec) + rd16(a + 32);
        end = (uint32_t)(a - f->rec) + rd32(a + 4);
        for (base = 0; unpack(f, &o, end, &n, &lcn, &base) == 1;) {
            if (lcn == NONE)
                continue;
            if (owner == 8 && a[9])
                nbad += n;
            else if (owner < R_USER || rd32(a) == A_ALLOC || rd32(a) == A_BITMAP)
                sdir += n;
            else
                sfile += n;
            for (c = lcn; c < lcn + n; c++) {
                if (!bit(used, c)) {
                    set(used, c);
                    nused++;
                    continue;
                }
                if (!dbl) {
                    dbl = chk_mem((f->nclus >> 5) * 4 + 4);
                    if (!dbl)
                        continue;
                }
                ndbl += !bit(dbl, c);
                set(dbl, c);
                clash = 1;
            }
        }
    }
    if (clash && owner < cap)
        st[owner] |= S_CLASH;
}

/* Attribute einer Datei der Reihe nach, gleich in welchem Satz; a zeigt in rec, der
 * Satz ist geladen */
struct walk { uint32_t id, o, n; int list; };
static uint8_t *step(struct walk *w, int first, int *r)
{
    uint8_t *a, e[26];
    *r = 0;
    if (first) {
        w->o = w->n = 0;
        w->list = has_list(&vol, w->id, r);
        if (!*r && w->list)
            *r = list_len(&vol, w->id, &w->n);
        if (*r)
            return 0;
    }
    if (!w->list) {
        *r = load(&vol, w->id);
        a = *r ? 0 : attr_next(f, w->o ? f->rec + w->o : 0);
        w->o = a ? (uint32_t)(a - f->rec) : 0;
        return a;
    }
    if (w->o + 26 > w->n)
        return 0;
    *r = list_rw(&vol, w->id, w->o, e, 26, 0);
    if (!*r && rd16(e + 4) < 26)
        *r = NK_E_IO;
    if (!*r)
        *r = load(&vol, rd32(e + 16));
    if (*r)
        return 0;
    w->o += rd16(e + 4);
    a = by_inst(f, rd32(e), rd16(e + 24));
    if (!a)
        *r = NK_E_IO;
    return a;
}

static uint32_t mixed(uint32_t x) { x = (x ^ x >> 15) * 0x9E3779B1UL; return x ^ x >> 13; }
/* Groesse und belegter Platz einer Datei in einer Zahl */
static uint32_t size_sum(uint64_t size, uint64_t all)
{
    return mixed((uint32_t)size ^ mixed((uint32_t)(size >> 32) ^ mixed((uint32_t)all ^ mixed((uint32_t)(all >> 32)))));
}

/* Pruefsumme eines Namens (p: $FILE_NAME): Verzeichnis, Name, Art und Ausgabe der Datei */
static uint32_t name_sum(const uint8_t *p, uint32_t seq)
{
    return mixed(mixed(rd32(p) * 31 + (seq << 16 | rd16(p + 6))) + name_hash(p + 64));
}

/* Ein Attribut: wo es anfaengt, und was seine Teile zusammen haben */
struct head { uint32_t no, inst, type, vcn, real, hole, nhole; uint8_t sparse, clus, named; };

/* Laengen eines Attributs; 1 = falsch, mit fix richtiggestellt */
static int lengths(uint32_t id, const struct head *h, int fix)
{
    uint8_t *a;
    uint64_t all = (uint64_t)h->vcn << (f->csh + 9), real = (uint64_t)h->real << (f->csh + 9);
    int comp, r = load(&vol, h->no);
    a = r ? 0 : by_inst(f, h->type, h->inst);
    if (!a)
        return r ? r : NK_E_IO;
    comp = rd16(a + 12) & 0x80FF && rd16(a + 32) >= 72;
    if (id == 8 || (rd64(a + 40) == all && rd64(a + 48) <= all && rd64(a + 56) <= rd64(a + 48) &&
                    (!comp || rd64(a + 64) == real)))
        return 0;
    if (!fix)
        return 1;
    wr64(a + 40, all);
    if (rd64(a + 48) > all)
        wr64(a + 48, all);
    if (rd64(a + 56) > rd64(a + 48))
        wr64(a + 56, rd64(a + 48));
    if (comp)
        wr64(a + 64, real);
    return store(&vol);
}

/* n Cluster ab vcn der Datei id bekommen eigene; Inhalt wie bisher, in Luecken Nullen */
static int renew(uint32_t id, uint32_t vcn, uint32_t n)
{
    uint32_t lcn, got, old = 0, i, k, from, cs = 1UL << f->csh;
    static uint8_t *buf;
    int r = open_fix(n > 4096 ? 4096 : n, 2);
    if (!buf)
        buf = chk_mem(PAGE_SIZE * 16);
    while (!r && n) {
        r = buf ? alloc(&vol, NONE, n > 4096 ? 4096 : n, &lcn, &got) : NK_E_NOMEM;
        for (i = 0; !r && i < got << f->csh; i += k) {
            r = seek(&vol, &f->file, id, A_DATA, vcn + (i >> f->csh));
            if (r)
                break;
            k = cs - (i & (cs - 1)) > 128 ? 128 : cs - (i & (cs - 1));
            from = f->file.lcn == NONE ? NONE :
                   ((f->file.lcn + vcn + (i >> f->csh) - f->file.vcn) << f->csh) + (i & (cs - 1));
            if (from == NONE || chk_read(from, k, buf))
                memset(buf, 0, k * 512);
            f->wrote = 1;
            if (chk_write((lcn << f->csh) + i, k, buf))
                r = NK_E_IO;
        }
        if (!r)
            r = replace(&vol, id, vcn, got, lcn, &old);
        keep();
        if (!r) {
            vcn += got;
            n -= got;
            r = n ? ready(&vol, n > 4096 ? 4096 : n, 2) : 0;
        }
    }
    return close_fix(r);
}

/* Attribut inst (type) im Satz no der Datei id entfernen; was es belegt, findet maps */
static int cut_out(uint32_t id, uint32_t no, uint32_t type, uint32_t inst)
{
    uint8_t *a;
    int r = open_fix(NONE, 0);
    if (r)
        return r;
    r = load(&vol, no);
    a = r ? 0 : by_inst(f, type, inst);
    return close_fix(a ? del_attr(&vol, id, a) : r ? r : NK_E_IO);
}

static int add_new(uint32_t id, uint32_t type, uint32_t n)
{
    uint8_t d[72];
    uint32_t i;
    int r;
    memset(d, 0, sizeof d);
    wr32(d, type);
    wr32(d + 4, 24 + n);
    wr16(d + 10, 24);
    wr32(d + 16, n);
    wr16(d + 20, 24);
    for (i = 0; type == A_STD && i < 4; i++)
        wr64(d + 24 + 8 * i, nt_time(now()));
    r = open_fix(0, 1);
    return r ? r : close_fix(add_attr(&vol, id, d));
}

/* Alle Teile von h sind bekannt. 1 = etwas war falsch und ist behoben (quiet: ist falsch) */
static int ended(uint32_t id, const struct head *h, int quiet)
{
    int r;
    if (!h->clus)
        return 0;
    r = lengths(id, h, 0);
    if (r > 0) {
        if (quiet)
            return 1;
        if (bad(id, "L\x84ngenangaben falsch")) {
            r = open_fix(NONE, 0);
            if (!r)
                r = close_fix(lengths(id, h, 1));
            return r ? r : 1;
        }
        r = 0;
    }
    if (!r && h->nhole && !h->sparse && h->type == A_DATA && !h->named && id >= R_USER) {
        if (quiet)
            return 1;
        if (bad(id, "Teile fehlen, dort stehen jetzt Nullen")) {
            r = renew(id, h->hole, h->nhole);
            return r ? r : 1;
        }
    }
    return r;
}

static int same(const uint8_t *a, const uint8_t *b, uint32_t n) { return !memcmp(a, b, n); }
static uint8_t last_name[510];          /* des letzten Attributs */

/* Datei id pruefen, soweit es sie allein betrifft, und nh, sz, st fuellen. 0 = gut oder
 * nur gemeldet, 1 = etwas war falsch: behoben, der Rufer sieht noch einmal nach; quiet:
 * nur gefunden */
static int check_file(uint32_t id, int quiet)
{
    struct walk w = { .id = id };
    struct head h = { 0 };
    uint32_t names = 0, std = 0, data = 0, root = 0, size = 0, par = 0, sum = 0;
    uint32_t seq, fl, links, n, k, lcn, base, o, end, no, inst, type, last = 0, len = 0;
    const uint8_t *p;
    uint8_t *a;
    int r, first = 1, neu;

    r = load(&vol, id);
    if (r)
        return r;
    seq = rd16(f->rec + 16);
    fl = f->rec[22];
    links = rd16(f->rec + 18);
    for (;; first = 0) {
        a = step(&w, first, &r);
        if (r)
            return r;
        neu = !a || !a[8] || !low_vcn(a) || rd32(a) != h.type || low_vcn(a) != h.vcn ||
              !h.clus || h.named != (a[9] != 0);
        if (neu && h.clus) {
            no = f->rec_no;             /* ended laedt andere Saetze */
            type = a ? rd32(a) : 0;
            inst = a ? rd16(a + 14) : 0;
            r = ended(id, &h, quiet);
            if (r)
                return r;
            h.clus = 0;
            if (a) {
                r = load(&vol, no);
                a = r ? 0 : by_inst(f, type, inst);
                if (!a)
                    return r ? r : NK_E_IO;
            }
        }
        if (!a)
            break;
        type = rd32(a);
        if (neu && low_vcn(a)) {
            if (quiet)
                return 1;
            no = f->rec_no;
            inst = rd16(a + 14);
            if (bad(id, "Teil ohne Anschlu\xE1, wird entfernt")) {
                r = cut_out(id, no, type, inst);
                return r ? r : 1;
            }
            continue;
        }
        if (neu && type == last && a[9] == len && type != A_NAME &&
            same(a + rd16(a + 10), last_name, len * 2)) {
            if (quiet)
                return 1;
            no = f->rec_no;
            inst = rd16(a + 14);
            if (bad(id, "Angabe doppelt, die zweite wird entfernt")) {
                r = cut_out(id, no, type, inst);
                return r ? r : 1;
            }
            continue;
        }
        if (neu) {
            last = type;
            len = a[9];
            memcpy(last_name, a + rd16(a + 10), len * 2);
        }
        if (neu)
            h = (struct head){ f->rec_no, rd16(a + 14), type, 0, 0, 0, 0,
                               (rd16(a + 12) & 0x80FF) != 0, a[8], a[9] != 0 };
        p = a + rd16(a + 20);
        if (type == A_STD)
            std = 1;
        else if (type == A_ROOT)
            root |= !a[8] && a[9] == 4;
        else if (type == A_NAME) {
            names++;
            sum += name_sum(p, seq);
            par = rd32(p);
        } else if (type == A_DATA && !a[9]) {
            data = 1;
            if (!a[8])
                size = size_sum(rd32(a + 16), 0) & ~1UL;
            else if (neu)
                size = size_sum(rd64(a + 48), rd64(a + (h.sparse && rd16(a + 32) >= 72 ? 64 : 40))) | 1;
        }
        if (!a[8])
            continue;
        o = (uint32_t)(a - f->rec) + rd16(a + 32);
        end = (uint32_t)(a - f->rec) + rd32(a + 4);
        for (base = 0; unpack(f, &o, end, &k, &lcn, &base) == 1; h.vcn += k)
            if (lcn != NONE)
                h.real += k;
            else if (!h.nhole) {
                h.hole = h.vcn;
                h.nhole = k;
            }
    }
    n = id < R_USER ? 1 : 0;
    if (!n && !std) {
        if (quiet)
            return 1;
        if (bad(id, "Zeiten und Attribute fehlen")) {
            r = add_new(id, A_STD, 48);
            return r ? r : 1;
        }
    }
    if (!n && (fl & 2 ? data && !root : root && !data && par != R_EXTEND)) {
        if (quiet)
            return 1;
        if (bad(id, fl & 2 ? "ist eine Datei, kein Verzeichnis" : "ist ein Verzeichnis, keine Datei")) {
            r = open_fix(NONE, 0);
            if (!r) {
                r = load(&vol, id);
                if (!r) {
                    f->rec[22] ^= 2;
                    r = store(&vol);
                }
                r = close_fix(r);
            }
            return r ? r : 1;
        }
    }
    if (!n && !data && !(fl & ~1U) && par != R_EXTEND) {
        if (quiet)
            return 1;
        if (bad(id, "Inhalt fehlt, die Datei ist jetzt leer")) {
            r = add_new(id, A_DATA, 0);
            return r ? r : 1;
        }
    }
    if (names != links && (!n || id < R_EXTEND + 1)) {
        if (quiet)
            return 1;
        if (bad(id, "Zahl der Namen falsch")) {
            r = open_fix(NONE, 0);
            if (!r) {
                r = load(&vol, id);
                if (!r) {
                    wr16(f->rec + 18, names);
                    r = store(&vol);
                }
                r = close_fix(r);
            }
            return r ? r : 1;
        }
    }
    nh[id] = sum;
    sz[id] = id == R_ROOT ? R_ROOT : fl & 2 ? par : size;
    st[id] = (uint8_t)((st[id] & ~(S_DIR | S_NAMED)) | (fl & 2 ? S_DIR : 0) | (names ? S_NAMED : 0));
    if (fl & 2 && !root)
        st[id] |= S_BUILD;
    return 0;
}

/* --- Saetze und was unmittelbar daraus folgt --------------------------------------------- */

static int kind(uint32_t id) { return id < f->nrec ? st[id] & S_KIND : S_BAD; }

/* Bit i der Bitmap von $MFT, -1 = nicht lesbar */
static int in_use(uint32_t i)
{
    int r;
    const uint8_t *p = sys_sector(&vol, R_MFT, A_BITMAP, i >> 12, &r);
    return p ? p[i >> 3 & 511] >> (i & 7) & 1 : -1;
}

/* Ohne diese Datei geht nichts */
static int fatal(uint32_t id)
{
    bad(id, "besch\x84" "digt, das l\x84\xE1t sich nicht beheben");
    failed++;
    aborted = 1;
    return NK_E_FORMAT;
}

/* Attribut bei o in rec ist kaputt: Stuecke bis zum ersten falschen behalten, sonst ab
 * hier alles weg */
static void trim(uint32_t o)
{
    uint8_t *a = f->rec + o;
    uint32_t end = rd32(f->rec + 24), n = rd32(a + 4), e, p, was, base = 0, k = 0, lcn, sum = 0, lk = 0;
    int r;
    if (o + 72 <= end && n >= 72 && !(n & 7) && n <= end - o && a[8] && rd16(a + 32) < n &&
        rd16(a + 32) >= 64 && a[9] * 2U + rd16(a + 10) <= n && !rd32(a + 20) && rd32(a) != A_LIST) {
        e = o + n;
        for (was = p = o + rd16(a + 32);; sum += k) {
            uint32_t q = p;
            r = unpack(f, &p, e, &k, &lcn, &base);
            if (r != 1)
                break;
            was = q;
            lk = k;
        }
        if (p >= e) {                   /* kein Ende: das letzte weg */
            p = was;
            sum -= lk;
        }
        if ((sum || !rd32(a + 16)) && rd64(a + 24) + 1 != (uint64_t)rd32(a + 16) + sum) {
            memset(f->rec + p, 0, e - p);
            wr64(a + 24, (uint64_t)rd32(a + 16) + sum - 1);
            return;
        }
        if ((sum || !rd32(a + 16)) && f->rec[p]) {
            memset(f->rec + p, 0, e - p);
            return;
        }
    }
    wr32(a, NONE);
    wr32(a + 4, 0);
    wr32(f->rec + 24, o + 8);
}

static int records(void)
{
    uint32_t no, s, i, base;
    uint8_t *a;
    int r, u;

    for (no = 0; no < f->nrec && !vol.failed; no++) {
        r = load(&vol, no);
        if (r == NK_E_NOMEM)
            return r;
        if (r || (f->rec[22] & 1 && !(s = sound()))) {
            u = in_use(no);
            if (r && u < 0)
                return fatal(R_MFT);
            if (r && (!u || (no > R_EXTEND && no < R_USER)))
                continue;               /* so sieht auch ein nie benutzter aus */
            if (no <= R_EXTEND)
                return fatal(no);
            st[no] = S_BAD;
            if (bad(NONE, "Unlesbarer Satz in $MFT, seine Datei ist verloren")) {
                r = open_fix(NONE, 0);
                if (r)
                    return r;
                blank_rec(f, no, 1);
                r = store(&vol);
                if (!r)
                    r = set_bits(&vol, R_MFT, A_BITMAP, no, 1, 0);
                if (!close_fix(r))
                    st[no] = S_FREE;
            }
            continue;
        }
        if (!(f->rec[22] & 1))
            continue;
        for (i = 0; (s = sound()) != FINE && i < 64; i++) {
            if (no <= R_EXTEND)
                return fatal(no);
            if (!i && !bad(no, "Verwaltungsdaten besch\x84" "digt, ein Teil ist verloren"))
                break;
            if (!i && (r = open_fix(NONE, 0)) != 0)
                return r;
            r = load(&vol, no);         /* der Pfad in der Meldung lud andere */
            if (!r)
                trim(sound());
            if (!r)
                r = store(&vol);
            if (r)
                break;
        }
        if (i && close_fix(r))
            return r;
        r = load(&vol, no);
        if (r)
            return r;
        for (a = 0, s = 0; (a = attr_next(f, a)) != 0;)
            if (rd16(a + 14) >= s)
                s = rd16(a + 14) + 1;
        if ((rd16(f->rec + 40) < s || rd32(f->rec + 28) != f->rsize) &&
            bad(no, "Verwaltungsdaten widerspr\x81" "chlich")) {
            r = open_fix(NONE, 0);
            if (!r)
                r = load(&vol, no);
            if (r)
                return r;
            if (rd16(f->rec + 40) < s)
                wr16(f->rec + 40, s);
            wr32(f->rec + 28, f->rsize);
            if (close_fix(store(&vol)))
                return NK_E_IO;
        }
        base = rd32(f->rec + 32);
        if (base || rd16(f->rec + 38)) {
            st[no] = S_EXT;
            claim(base);
            continue;
        }
        st[no] |= S_FILE;
        claim(no);
        r = attr_in(f, A_LIST, NONE) ? 1 : check_file(no, 1);
        if (r == NK_E_NOMEM)
            return r;
        if (r)
            st[no] |= S_LATER;
    }
    return 0;
}

/* Bitmaps: was benutzt ist, muss belegt sein; all: und umgekehrt */
static int maps(int all)
{
    uint32_t i, k, w, x, miss = 0, over = 0, n, s;
    const uint8_t *p, *q;
    int r = 0, pass;

    for (pass = 0; pass < 2; pass++) {
        miss = over = 0;
        for (i = 0; i < f->nclus && !r; i += 4096) {
            p = sys_sector(&vol, R_BITMAP, A_DATA, i >> 12, &r);
            if (!p)
                return r == NK_E_NOMEM ? r : fatal(R_BITMAP);
            for (n = k = 0; k < 128 && i + k * 32 < f->nclus; k++) {
                w = rd32(p + k * 4);
                x = used[(i >> 5) + k];
                if (f->nclus - i - k * 32 < 32)         /* hinter dem Ende: belegt */
                    x |= ~((1UL << (f->nclus - i - k * 32)) - 1);
                for (s = x & ~w; s; s &= s - 1)
                    miss++, n++;
                for (s = all ? w & ~x : 0; s; s &= s - 1)
                    over++, n++;
            }
            if (!pass || !n)
                continue;
            r = open_fix(NONE, 0);
            if (!r) {
                r = where(&vol, &f->sys, R_BITMAP, A_DATA, i >> 12, &s);
                uint8_t *q = r ? 0 : w_sector(&vol, s);
                for (k = 0; q && k < 128 && i + k * 32 < f->nclus; k++) {
                    x = used[(i >> 5) + k];
                    if (f->nclus - i - k * 32 < 32)
                        x |= ~((1UL << (f->nclus - i - k * 32)) - 1);
                    wr32(q + k * 4, all ? x : rd32(q + k * 4) | x);
                }
                r = close_fix(q ? 0 : r ? r : f->m.err);
            }
        }
        if (pass || r || !(miss + over))
            break;
        if (miss)
            bad(NONE, "Belegte Cluster sind als frei gekennzeichnet");
        if (over)
            bad(NONE, "Cluster sind belegt, geh\x94ren aber zu keiner Datei");
        if (!ck->fix)
            break;
    }
    for (pass = 0; pass < 2 && !r; pass++) {
        miss = over = 0;
        /* auch die Bits, zu denen es noch keinen Satz gibt: beim Wachsen fehlte er sonst */
        q = attr(&vol, R_MFT, A_BITMAP, 0, &r);
        r = 0;
        n = !q || rd64(q + (q[8] ? 48 : 16)) >> 28 ? f->nrec : rd32(q + (q[8] ? 48 : 16)) * 8;
        for (i = 0; (i < f->nrec || i < n) && !r; i++) {
            int u = in_use(i), want = i < f->nrec && st[i] & S_KIND ? 1 : 0;
            if (u < 0 && i >= f->nrec)
                break;
            if (u < 0)
                return fatal(R_MFT);
            if (u == want || (!want && (!all || i < R_USER)))
                continue;
            if (want)
                miss++;
            else
                over++;
            if (!pass)
                continue;
            r = open_fix(NONE, 0);
            if (!r)
                r = close_fix(set_bits(&vol, R_MFT, A_BITMAP, i, 1, want));
        }
        if (pass || r || !(miss + over))
            break;
        if (!bad(NONE, miss ? "Benutzte S\x84tze in $MFT sind als frei gekennzeichnet"
                            : "Unbenutzte S\x84tze in $MFT sind als belegt gekennzeichnet"))
            break;
    }
    f->nfree = NONE;                    /* gezaehlt und gemerkt war der alte Stand */
    f->nspare = f->hint = f->mhint = 0;
    return r;
}

/* Weitere Saetze: gehoeren sie zu einer Datei? */
static int parts(void)
{
    uint32_t no, b, bs, n;
    uint8_t *a;
    int r;
    for (no = 0; no < f->nrec && !vol.failed; no++) {
        if (kind(no) != S_EXT)
            continue;
        r = load(&vol, no);
        if (r)
            return r;
        b = rd32(f->rec + 32);
        bs = rd16(f->rec + 38);
        for (n = 0, a = 0; (a = attr_next(f, a)) != 0; n++)
            ;
        if (kind(b) == S_FILE) {
            r = load(&vol, b);
            if (r)
                return r;
            if (rd16(f->rec + 16) == bs) {
                extra[b] = (uint16_t)(extra[b] + n);
                st[b] |= S_LATER;
                continue;
            }
        }
        if (bad(NONE, "Satz in $MFT ohne Datei")) {
            r = open_fix(NONE, 0);
            if (r || (r = close_fix(free_rec(&vol, no))) != 0)
                return r;
        }
        st[no] = S_FREE;
    }
    return 0;
}

/* Nennt die Liste von id genau die Attribute, die es gibt? */
static int list_good(uint32_t id)
{
    uint32_t n, o, len, k = 0, have = 0, seq, type = 0, no;
    uint8_t e[26], x[64], *a = 0;
    int r = load(&vol, id);
    if (r)
        return r;
    seq = rd16(f->rec + 16);
    while ((a = attr_next(f, a)) != 0)
        have += rd32(a) != A_LIST;
    if (!has_list(&vol, id, &r))
        return r ? r : !extra[id];
    have += extra[id];
    r = list_len(&vol, id, &n);
    for (o = 0; !r && o < n; o += len, k++) {
        if (o + 26 > n || list_rw(&vol, id, o, e, 26, 0))
            return 0;
        len = rd16(e + 4);
        no = rd32(e + 16);
        if (len < ALIGN8(26 + e[6] * 2U) || len & 7 || len > n - o || rd32(e) < type ||
            rd16(e + 20) || rd32(e + 12) || (kind(no) != S_EXT && no != id))
            return 0;
        type = rd32(e);
        if (e[6] && e[6] <= 32 && list_rw(&vol, id, o + e[7], x, e[6] * 2U, 0))
            return 0;
        r = load(&vol, no);
        if (r)
            return r;
        if (rd16(f->rec + 16) != rd16(e + 22) ||
            (no != id && (rd32(f->rec + 32) != id || rd16(f->rec + 38) != seq)))
            return 0;
        a = by_inst(f, type, rd16(e + 24));
        if (!a || a[9] != e[6] || low_vcn(a) != rd32(e + 8) ||
            (e[6] <= 32 && memcmp(x, a + rd16(a + 10), e[6] * 2U)))
            return 0;
    }
    return r ? r : k == have;
}

/* Soll Eintrag x vor y stehen? */
static int before(const uint8_t *x, const uint8_t *y)
{
    uint32_t i;
    if (rd32(x) != rd32(y))
        return rd32(x) < rd32(y);
    for (i = 0; i < x[6] && i < y[6]; i++)
        if (rd16(x + 26 + 2 * i) != rd16(y + 26 + 2 * i))
            return rd16(x + 26 + 2 * i) < rd16(y + 26 + 2 * i);
    return x[6] != y[6] ? x[6] < y[6] : rd32(x + 8) < rd32(y + 8);
}

/* Liste von id aus den Saetzen neu aufbauen */
#define LMAX 65536
static int relist(uint32_t id)
{
    static uint8_t *l;
    uint8_t e[ALIGN8(26 + 510)], h[80], *a;
    uint32_t no, n = 0, len, o, seq, lcn, got, inst = 0, weitere = 0, i;
    struct list_pos lp;
    int r = 0;

    if (!l && !(l = chk_mem(LMAX)))
        return NK_E_NOMEM;
    for (no = id;; no++) {              /* erst der eigene, dann reihum */
        if (no == f->nrec)
            no = 0;
        if (no == id && n)
            break;
        if (no != id && kind(no) != S_EXT)
            goto weiter;
        r = load(&vol, no);
        if (r)
            return r;
        if (no != id && rd32(f->rec + 32) != id)
            goto weiter;
        weitere += no != id;
        seq = rd16(f->rec + 16);
        for (a = 0; (a = attr_next(f, a)) != 0;) {
            if (rd32(a) == A_LIST)
                continue;
            len = list_entry_of(e, a, no, seq, rd16(a + 14));
            if (n + len > LMAX)
                return NK_E_FULL;
            for (o = 0; o < n && !before(e, l + o); o += rd16(l + o + 4))
                ;
            memmove(l + o + len, l + o, n - o);
            memcpy(l + o, e, len);
            n += len;
        }
weiter:
        if (!n)
            return NK_E_IO;             /* der eigene Satz ist leer */
        if (no + 1 == id || (no + 1 == f->nrec && !id))
            break;
    }
    r = open_fix((n >> 9 >> f->csh) + 1, 0);
    if (r)
        return r;
    r = load(&vol, id);
    a = r ? 0 : attr_in(f, A_LIST, NONE);
    if (a)
        a_size(f, a, 0);
    if (r || !weitere)
        return close_fix(r ? r : store(&vol));
    memset(h, 0, sizeof h);
    wr32(h, A_LIST);
    if (space(f) >= ALIGN8(24 + n)) {
        wr32(h + 4, 24);
        wr16(h + 10, 24);
        wr16(h + 20, 24);
        a = a_insert(f, h);
        r_size(f, a, n);
        memcpy(a + 24, l, n);
        return close_fix(store(&vol));
    }
    if (space(f) < sizeof h) {
        f->rec_no = NONE;
        return close_fix(NK_E_FULL);
    }
    r = store(&vol);
    i = ((n - 1) >> 9 >> f->csh) + 1;
    if (!r)
        r = alloc(&vol, NONE, i, &lcn, &got);
    if (!r && got < i)                  /* am Stueck, sonst passt es nicht in h */
        r = NK_E_FULL;
    if (!r)
        r = load(&vol, id);
    if (r)
        return close_fix(r);
    blank(f, h, A_LIST, 0, 0);
    pack(h + 64, got, lcn, 0);
    wr32(h + 4, sizeof h);
    wr32(h + 24, got - 1);
    wr32(h + 28, 0);
    wr64(h + 40, (uint64_t)got << (f->csh + 9));
    wr32(h + 48, n);
    wr32(h + 56, n);
    inst = rd16(a_insert(f, h) + 14);
    r = store(&vol);
    a = r ? 0 : by_inst(f, A_LIST, inst);
    if (a) {
        list_start(f, &lp, a);
        r = list_get(&vol, &lp, 0, l, n, 1);
    }
    return close_fix(r);
}

/* Dateien, an denen records etwas auffiel oder die es noch nicht pruefen konnte */
static int files(void)
{
    uint32_t id, i;
    int r;
    for (id = 0; id < f->nrec && !vol.failed; id++) {
        if (kind(id) != S_FILE || !(st[id] & S_LATER))
            continue;
        r = list_good(id);
        if (r == NK_E_NOMEM)
            return r;
        if (r <= 0) {
            if (id <= R_EXTEND && r < 0)
                return fatal(id);
            if (!bad(id, "Die Liste der Attribute stimmt nicht"))
                continue;
            r = relist(id);
            if (r == NK_E_NOMEM)
                return r;
            if (r)
                continue;
        }
        for (i = 0; i < 10000 && (r = check_file(id, 0)) == 1; i++)
            ;
        if (r == NK_E_NOMEM)
            return r;
        if (r < 0) {
            bad(id, "Reparatur gescheitert");
            failed++;
        }
    }
    return 0;
}

/* Doppelt belegte Cluster: Jede Datei ausser der ersten bekommt eine Kopie davon */
static int clashes(void)
{
    struct walk w;
    uint32_t id, o, end, n, lcn, base, vcn, c, i, type, no, inst, more = 0;
    uint8_t *a;
    int r, first, plain, name;

    for (id = 0; id < R_USER; id++)
        more |= st[id] & S_CLASH;       /* Verwaltung bleibt, wo sie ist */
    for (id = more ? 0 : R_USER; id < f->nrec && !vol.failed; id++) {
        if (kind(id) != S_FILE || !(more || st[id] & S_CLASH))
            continue;
        name = 0;
nochmal:
        w.id = id;
        for (first = 1; (a = step(&w, first, &r)) != 0; first = 0) {
            if (!a[8])
                continue;
            type = rd32(a);
            no = f->rec_no;
            inst = rd16(a + 14);
            plain = type == A_DATA && !a[9] && !(rd16(a + 12) & 255);
            o = (uint32_t)(a - f->rec) + rd16(a + 32);
            end = (uint32_t)(a - f->rec) + rd32(a + 4);
            vcn = low_vcn(a);
            for (base = 0, c = i = 0; unpack(f, &o, end, &n, &lcn, &base) == 1; vcn += n) {
                if (lcn == NONE)
                    continue;
                for (c = lcn; c < lcn + n && !bit(dbl, c); c++)
                    ;
                for (i = c; i < lcn + n && bit(dbl, i); i++)
                    ;
                if (i > c)
                    break;
            }
            if (i <= c)
                continue;
            if (id < R_USER)
                continue;               /* die anderen weichen */
            if (!name++ && !bad(id, "Cluster geh\x94ren auch zu einer anderen Datei"))
                break;
            if (type == A_ALLOC || type == A_BITMAP) {
                st[id] |= S_BUILD;
                continue;
            }
            r = plain ? renew(id, vcn + (c - lcn), i - c) : cut_out(id, no, type, inst);
            if (r == NK_E_NOMEM || vol.failed)
                return r;
            if (r)
                break;
            goto nochmal;
        }
        if (r == NK_E_NOMEM)
            return r;
    }
    return 0;
}

/* --- Verzeichnisse ------------------------------------------------------------------------- */

static uint32_t *seen, nseen;           /* Bloecke eines Baums */

/* Groesse der Datei ref im Eintrag bei o (in ix) richtigstellen; das ist kein Fehler, auch
 * Windows traegt sie manchmal nicht nach */
static int right_size(uint32_t ref, uint32_t o)
{
    uint64_t size, all;
    uint8_t *a;
    int r = open_fix(NONE, 0);
    if (r)
        return r;
    a = attr(&vol, ref, A_DATA, 0, &r);
    if (a) {
        size = a[8] ? rd64(a + 48) : rd32(a + 16);
        all = !a[8] ? ALIGN8(size) : rd16(a + 12) & 0x80FF && rd16(a + 32) >= 72 ? rd64(a + 64) :
              rd64(a + 40);
        wr64(f->ix + o + 56, all);
        wr64(f->ix + o + 64, size);
        r = put_block(&vol);
    }
    r = close_fix(r == NK_E_NOTFOUND ? 0 : r);
    fixed -= !r;
    return r;
}

/* Baum iname von dir abgehen. count: Eintraege von nh abziehen, sonst Eintraege suchen,
 * deren Datei nicht stimmt. 0 = gut, 1 = kaputt */
static int walk(uint32_t dir, int count)
{
    uint32_t b[DEPTH], at[DEPTH], d = 0, leaf = NONE, o, n, ref, seq, k, nb = 0, want, room = 0;
    const uint8_t *e;
    uint8_t *a;
    int r, genau, c, down, any = 0;

    r = load(&vol, dir);
    if (r)
        return r;
    seq = rd16(f->rec + 16);
    a = attr(&vol, dir, A_ROOT, 0, &r);
    if (a && !a[8])
        room = rd32(a + 16) - 16;       /* so lang ist die Wurzel */
    a = attr(&vol, dir, A_ALLOC, 0, &r);
    if (a && a[8])
        nb = (uint32_t)(rd64(a + 48) / f->isize);
    if (r == NK_E_NOMEM)
        return r;
    if (nb > nseen) {
        chk_free(seen);
        nseen = (nb | 32767) + 1;
        seen = chk_mem(nseen >> 3);
        if (!seen)
            return nseen = 0, NK_E_NOMEM;
    }
    if (nb)
        memset(seen, 0, ((nb + 31) >> 5) * 4);
    b[0] = 0;
    at[0] = NONE;
    for (;;) {
        r = block(&vol, dir, b[d]);
        if (r)
            return r == NK_E_NOMEM ? r : 1;
        if (b[d] && at[d] == NONE && (rd32(f->ix + 20) || rd32(f->ix + 16) != ((b[d] - 1) * (f->isize >> 9)) >> f->vsh))
            return 1;                   /* der Block haelt sich fuer einen anderen */
        if (at[d] == NONE && (rd32(f->ix + (b[d] ? 32 : 24)) != (b[d] ? f->isize - 24 : room) ||
                              f->ix_end & 7))
            return 1;
        o = at[d] == NONE ? f->ix_lo : at[d] & ~1UL;
        down = at[d] == NONE || !(at[d] & 1);   /* 1: der Block darunter ist erledigt */
        e = entry(f, o);
        if (!e || (e[12] & E_SUB) != (f->ix[b[d] ? 36 : 28] & 1))
            return 1;
        if (e[12] & E_SUB && down) {
            k = below(f, e);
            if (!k || k > nb || bit(seen, k - 1) || d + 1 == DEPTH)
                return 1;
            set(seen, k - 1);
            at[d] = o | 1;
            b[++d] = k;
            at[d] = NONE;
            continue;
        }
        if (!(e[12] & E_SUB) && leaf != d) {
            if (leaf != NONE)
                return 1;               /* Blaetter in verschiedener Tiefe */
            leaf = d;
        }
        if (e[12] & E_LAST) {
            if (o + rd16(e + 8) != f->ix_end || (o == f->ix_lo && d && !(e[12] & E_SUB)))
                return 1;
            if (!d--)
                break;
            continue;                   /* oben weiter mit dem Eintrag dazu */
        }
        n = rd16(e + 10);
        if (!f->iname && (n < 66 + e[80] * 2U || 16 + n + (e[12] & E_SUB ? 8U : 0) > rd16(e + 8) || rd32(e + 16) != dir || rd16(e + 22) != seq || !e[80]))
            return 1;
        if (any) {
            c = compare(&vol, e, &genau);
            if (c > 0 || (!c && genau >= 0))
                return 1;
        }
        any = 1;
        key_of(f, e);
        if (!f->iname) {
            ref = rd32(e);
            if (rd16(e + 4) || kind(ref) != S_FILE || !(rd32(e + 72) & 0x10000000UL) != !(st[ref] & S_DIR))
                return 1;
            if (!count) {
                if (nh[ref])
                    return 1;
            } else {
                nh[ref] -= name_sum(e + 16, rd16(e + 6));
                want = sz[ref];
                if (ck->fix && ref >= R_USER && !(st[ref] & S_DIR) &&
                    want != (want & 1 ? size_sum(rd64(e + 64), rd64(e + 56)) | 1
                                      : size_sum(rd64(e + 64), 0) & ~1UL)) {
                    r = right_size(ref, o);
                    if (r)
                        return r;
                }
            }
        }
        at[d] = o + rd16(f->ix + o + 8);
    }
    /* die Bitmap: genau die benutzten Bloecke */
    a = attr(&vol, dir, A_BITMAP, 0, &r);
    if (r == NK_E_NOMEM)
        return r;
    n = a ? rd32(a + (a[8] ? 48 : 16)) * 8 : 0;
    if (nb && n < nb)
        return 1;
    for (k = 0; k < n; k++) {
        const uint8_t *p;
        if (a[8]) {
            p = sys_sector(&vol, dir, A_BITMAP, k >> 12, &r);
            if (!p)
                return r == NK_E_NOMEM ? r : 1;
            c = p[k >> 3 & 511];
        } else
            c = a[rd16(a + 20) + (k >> 3)];
        if ((c >> (k & 7) & 1) != (k < nb && bit(seen, k)))
            return 1;
        if (a[8])                       /* sys_sector laedt vielleicht einen anderen Satz */
            a = attr(&vol, dir, A_BITMAP, 0, &r);
        if (!a)
            return 1;
    }
    return 0;
}

/* Name bei a in rec gehoert der Datei id: entfernen, im Verzeichnis steht er nicht */
static int drop_name(uint32_t id, uint32_t no, uint32_t inst)
{
    int r = cut_out(id, no, A_NAME, inst);
    if (r)
        return r;
    r = open_fix(NONE, 0);
    if (r)
        return r;
    r = load(&vol, id);
    if (!r) {
        wr16(f->rec + 18, rd16(f->rec + 18) - 1);
        r = store(&vol);
    }
    return close_fix(r);
}

static int trees(void)
{
    struct walk w;
    uint32_t id, par, no, inst, wrong = 0;
    uint8_t *a;
    int r, first;

    f->iname = I_NAMES;
    for (id = 0; id < f->nrec && !vol.failed; id++) {
        if (kind(id) != S_FILE || !(st[id] & S_DIR) || st[id] & S_BUILD)
            continue;
        r = walk(id, 1);
        if (r < 0)
            return r;
        if (r)
            st[id] |= S_BUILD;
    }
    for (id = 0; id < f->nrec && !vol.failed; id++) {
        if (kind(id) != S_FILE || !nh[id])
            continue;
        wrong = 1;
        w.id = id;
        for (first = 1; (a = step(&w, first, &r)) != 0; first = 0) {
            if (rd32(a) != A_NAME)
                continue;
            par = rd32(a + rd16(a + 20));
            if (kind(par) == S_FILE && st[par] & S_DIR) {
                st[par] |= S_BUILD;
                continue;
            }
            no = f->rec_no;
            inst = rd16(a + 14);
            if (bad(id, "Das Verzeichnis dazu gibt es nicht")) {
                r = drop_name(id, no, inst);
                if (r)
                    return r;
                first = 2;              /* von vorn */
                w.o = 0;
                w.list = has_list(&vol, id, &r);
                if (!r && w.list)
                    r = list_len(&vol, id, &w.n);
                if (r)
                    return r;
            }
        }
        if (r)
            return r;
    }
    for (id = 0; wrong && id < f->nrec && !vol.failed; id++) {
        if (kind(id) != S_FILE || !(st[id] & S_DIR) || st[id] & S_BUILD)
            continue;
        r = walk(id, 0);
        if (r < 0)
            return r;
        if (r)
            st[id] |= S_BUILD;
    }
    return 0;
}

/* Verzeichnis id leeren */
static int empty(uint32_t id)
{
    struct walk w = { .id = id };
    uint8_t *a, d[80];
    int r, first;
    r = open_fix(0, 2);
    if (r)
        return r;
weiter:
    for (first = 1; (a = step(&w, first, &r)) != 0; first = 0)
        if ((rd32(a) == A_ROOT || rd32(a) == A_ALLOC || rd32(a) == A_BITMAP) && a[9] == 4) {
            r = del_attr(&vol, id, a);
            if (r)
                return close_fix(r);
            goto weiter;
        }
    f->ix_dir = f->file.id = f->sys.id = NONE;
    f->gen++;
    if (r)
        return close_fix(r);
    memset(d, 0, sizeof d);
    wr32(d, A_ROOT);
    wr32(d + 4, 80);
    d[9] = 4;
    wr16(d + 10, 24);
    wr32(d + 16, 48);
    wr16(d + 20, 32);
    memcpy(d + 24, iname[I_NAMES].s, 8);
    wr32(d + 32, A_NAME);
    wr32(d + 36, 1);
    wr32(d + 40, f->isize);
    d[44] = (uint8_t)(f->isize >> 9 >> f->vsh);
    wr32(d + 48, 16);
    wr32(d + 52, 32);
    wr32(d + 56, 32);
    wr16(d + 72, 16);
    d[76] = E_LAST;
    return close_fix(add_attr(&vol, id, d));
}

/* Den Namen in img + NENT (nur der Teil aus $FILE_NAME) wieder eintragen */
static int enter_name(uint32_t id, uint32_t n)
{
    uint8_t *e = f->img + NENT, *a, *p;
    uint32_t dir = rd32(e + 16), fa = 0, i, seq, isdir;
    int r = load(&vol, dir);
    if (r)
        return r;
    wr16(e + 22, rd16(f->rec + 16));
    r = load(&vol, id);
    if (r)
        return r;
    seq = rd16(f->rec + 16);
    isdir = f->rec[22] & 2;
    a = attr(&vol, id, A_STD, 0, &r);
    if (a && !a[8]) {
        p = a + rd16(a + 20);
        for (i = 0; i < 4; i++)
            wr64(e + 24 + 8 * i, rd64(p + 8 * i));
        fa = rd32(p + 32) & 0xFFFF;
    }
    wr32(e + 72, (rd32(e + 72) & 0x20000000UL) | fa | (isdir ? 0x10000000UL : 0));
    wr32(e, id);
    wr32(e + 4, seq << 16);
    wr32(e + 8, n << 16 | ALIGN8(16 + n));
    wr32(e + 12, 0);
    return insert(&vol, dir);
}

static int rebuild(void)
{
    struct walk w;
    uint32_t id, n, no, inst, any = 0, par;
    uint8_t *a, *p;
    int r, first;

    for (id = 0; id < f->nrec && !vol.failed; id++)
        if (kind(id) == S_FILE && st[id] & S_BUILD) {
            if (!(st[id] & S_DIR)) {
                st[id] &= (uint8_t)~S_BUILD;
                continue;
            }
            if (!bad(id, "Verzeichnis besch\x84" "digt, wird neu aufgebaut"))
                continue;
            any = 1;
            r = empty(id);
            if (r)
                return r;
        }
    for (id = 0; any && id < f->nrec && !vol.failed; id++) {
        if (kind(id) != S_FILE)
            continue;
nochmal:
        w.id = id;
        for (first = 1; (a = step(&w, first, &r)) != 0; first = 0) {
            if (rd32(a) != A_NAME)
                continue;
            p = a + rd16(a + 20);
            par = rd32(p);
            n = 66 + p[64] * 2U;
            if (kind(par) != S_FILE || !(st[par] & S_BUILD))
                continue;
            no = f->rec_no;
            inst = rd16(a + 14);
            memset(f->img + NENT, 0, ALIGN8(16 + n));
            memcpy(f->img + NENT + 16, p, n);
            r = open_fix(MARGIN, 2);
            if (r)
                return r;
            r = load(&vol, par);
            par = rd16(f->rec + 16);
            if (!r)
                r = load(&vol, no);
            a = r ? 0 : by_inst(f, A_NAME, inst);
            if (a && rd32(a + rd16(a + 20) + 4) != par << 16) {     /* Ausgabe des Verzeichnisses */
                wr32(a + rd16(a + 20) + 4, par << 16);
                r = store(&vol);
            }
            if (!r)
                r = enter_name(id, n);
            if (r == NK_E_EXISTS) {
                f->touched = 0;
                close_fix(0);
                bad(id, "Der Name kommt zweimal vor");
                r = drop_name(id, no, inst);
                if (r)
                    return r;
                goto nochmal;
            }
            r = close_fix(r);
            if (r)
                return r;
        }
        if (r)
            return r;
    }
    return 0;
}

/* --- Dateien ohne Verzeichnis ------------------------------------------------------------------ */

static uint32_t found, nfound, ndfound;

static void number(char *s, uint32_t n)
{
    for (s += 3; n; n /= 10)
        *s-- += (char)(n % 10);
}

/* Datei id kommt nach FOUND.000 */
static int rescue(uint32_t id)
{
    static struct vnode root;
    struct fsnode n;
    char name[] = "FOUND.000", file[] = "FILE0000.CHK", dirn[] = "DIR00000.CHK", *s;
    uint32_t i, seq, isdir;
    int r;

    for (i = 0; !found && i < 1000; i++) {
        root.vol = &vol;
        root.n.id = ID_ROOT;
        name[6] = (char)('0' + i / 100);
        name[7] = (char)('0' + i / 10 % 10);
        name[8] = (char)('0' + i % 10);
        r = find(&vol, R_ROOT, name, 9, &seq, &isdir);
        if (!r)
            continue;
        if (r != NK_E_NOTFOUND)
            return r;
        r = open_fix(NONE, 0);
        if (!r)
            r = close_fix(create1(&root, name, 9, NKA_DIR, &n));
        if (r)
            return r;
        found = n.id;
    }
    if (!found)
        return NK_E_EXISTS;
    r = open_fix(MARGIN, 3);
    if (r)
        return r;
    r = load(&vol, id);
    if (r)
        return close_fix(r);
    seq = rd16(f->rec + 16);
    isdir = f->rec[22] & 2;
    s = isdir ? dirn : file;
    number(s + 4, isdir ? ndfound++ : nfound++);
    set_key(f, s, 12);
    r = make_entry(&vol, found, id, seq, nt_time(now()), isdir ? 0x10000000UL : 0);
    if (r >= 0)
        r = add_name(&vol, id);
    if (!r)
        r = insert(&vol, found);
    return close_fix(r);
}

/* Der erste Name von id verschwindet, auch aus dem Verzeichnis */
static int unhook(uint32_t id)
{
    uint32_t dir;
    uint8_t *a, *p;
    int r = open_fix(0, 0);
    if (r)
        return r;
    a = attr(&vol, id, A_NAME, 0, &r);
    if (!a)
        return close_fix(r);
    p = a + rd16(a + 20);
    dir = rd32(p);
    key_name(f, p);
    r = del_attr(&vol, id, a);
    if (!r)
        r = erase(&vol, dir);
    if (!r)
        r = load(&vol, id);
    if (!r) {
        wr16(f->rec + 18, rd16(f->rec + 18) - 1);
        r = store(&vol);
    }
    return close_fix(r);
}

static int lost(void)
{
    uint32_t id, x, i;
    int r;

    st[R_ROOT] |= S_OK;
    for (id = 0; id < f->nrec && !vol.failed; id++) {
        if (kind(id) != S_FILE || id < R_USER)
            continue;
        if (!(st[id] & S_NAMED)) {
            if (!(st[id] & S_DIR) && !sz[id]) {
                if (bad(id, "Leere Datei ohne Namen, wird gel\x94scht")) {
                    r = open_fix(NONE, 0);
                    if (!r)
                        r = close_fix(destroy(&vol, id));
                    if (r)
                        return r;
                }
                continue;
            }
            if (bad(id, "In keinem Verzeichnis, jetzt in \\FOUND.000")) {
                r = rescue(id);
                if (r == NK_E_NOMEM || vol.failed)
                    return r;
            }
            continue;
        }
        if (!(st[id] & S_DIR))
            continue;
        /* Kommt man von hier zum Stamm? */
        for (x = id, i = 0; kind(x) == S_FILE && st[x] & S_DIR && !(st[x] & S_OK) && i <= f->nrec; i++)
            x = sz[x];
        if (i > f->nrec) {              /* im Kreis: x gehoert dazu */
            if (bad(x, "Verzeichnis liegt in sich selbst, jetzt in \\FOUND.000")) {
                r = unhook(x);
                if (!r)
                    r = rescue(x);
                if (r)
                    return r;
            }
        } else if (kind(x) != S_FILE)
            continue;                   /* der Name faellt weg, danach oben */
        for (x = id; kind(x) == S_FILE && !(st[x] & S_OK); x = sz[x])
            st[x] |= S_OK;
    }
    return 0;
}

/* --- Kopien ------------------------------------------------------------------------------------- */


static int boot_ok(const uint8_t *b)
{
    uint32_t k = rd16(b + 11);
    return same(b + 3, (const uint8_t *)"NTFS    ", 8) && b[510] == 0x55 && b[511] == 0xAA &&
           k >= 512 && k <= 4096 && !(k & (k - 1)) && b[13] && !rd32(b + 0x34) && rd32(b + 0x30);
}

/* Kopie des Bootsektors: hinter dem Laufwerk, bei NT 3.51 in der Mitte. Ihr Sektor, 0 =
 * keine */
static uint32_t boot_copy(uint8_t *b)
{
    uint32_t i, s;
    if (!chk_read(vol.sectors - 8, 1, b) && boot_ok(b) && rd16(b + 11) == 4096)
        return vol.sectors - 8;         /* Platte mit Sektoren zu 4 KB */
    for (i = 0; i <= 8; i = i ? i * 2 : 1) {
        s = !i ? vol.sectors - 1 : (vol.sectors - 1) / i / 2 * i;
        if (!chk_read(s, 1, b) && boot_ok(b))
            return s;
    }
    return 0;
}

/* Sektor aendern, bevor das Laufwerk eingehaengt ist; ohne /F nur im Cache */
static int patch(uint32_t s, const uint8_t *d)
{
    static struct metapos pin[10];
    static uint32_t n;
    uint8_t *p = n < 10 ? (uint8_t *)fs_sector(&vol, &pin[n++], s) : 0;
    if (!p)
        return -1;
    memcpy(p, d, 512);
    return ck->fix ? chk_write(s, 1, d) : 0;
}

/* Bootsektor und die ersten vier Saetze, notfalls aus ihren Kopien: Ohne sie geht nichts */
static int first_aid(void)
{
    static uint8_t b[512], m[2][PAGE_SIZE], t[PAGE_SIZE];
    uint32_t s, csh = 0, rs, at[2], i, k;
    if (chk_read(0, 1, b) || !boot_ok(b)) {
        if (!boot_copy(b)) {
            chk_out("Der Bootsektor ist besch\x84" "digt, eine Kopie gibt es nicht.\n");
            return 3;
        }
        bad(NONE, "Der Bootsektor ist besch\x84" "digt und wird durch seine Kopie ersetzt");
        if (patch(0, b))
            return 3;
        fixed += ck->fix;
    }
    s = (b[13] > 0x80 ? 1UL << (256 - b[13] > 16 ? 16 : 256 - b[13]) : b[13]) * (rd16(b + 11) >> 9);
    while (s >> csh > 1)
        csh++;
    rs = size_of(b[0x40], csh);
    if (rs < 1024 || rs > PAGE_SIZE || rd32(b + 0x30) >= vol.sectors >> csh ||
        rd32(b + 0x38) >= vol.sectors >> csh)
        return 0;                       /* das meldet begin */
    for (i = 0; i < 4; i++) {
        at[0] = (rd32(b + 0x30) << csh) + i * (rs >> 9);
        at[1] = (rd32(b + 0x38) << csh) + i * (rs >> 9);
        if (chk_read(at[0], rs >> 9, m[0]))
            m[0][0] = 0;
        memcpy(t, m[0], rs);
        if (!fixup(t, rs, 0x454C4946UL))
            continue;
        if (chk_read(at[1], rs >> 9, m[1]))
            continue;
        memcpy(t, m[1], rs);
        if (fixup(t, rs, 0x454C4946UL))
            continue;
        bad(NONE, "Ein Satz am Anfang von $MFT ist unlesbar und wird durch seine Kopie ersetzt");
        for (k = 0; k < rs >> 9; k++)
            if (!same(m[0] + k * 512, m[1] + k * 512, 512) && patch(at[0] + k, m[1] + k * 512))
                return 3;
        fixed += ck->fix;
    }
    return 0;
}

/* Am Ende: Kopien wie das Original? */
static int copies(void)
{
    static uint8_t b[512], c[512];
    uint32_t i, k, s, alle, diff = 0;
    const uint8_t *p;
    int r = 0;

    for (i = 0; i < f->nmirr && !r; i++) {
        for (k = 0, diff = 0; k < 1UL << f->rsh; k++) {
            p = fs_sector(&vol, &f->m, rec_sec(f, i, k));
            if (!p)
                return f->m.err;
            memcpy(b, p, 512);
            p = fs_sector(&vol, &f->m, (f->mirr << f->csh) + (i << f->rsh) + k);
            if (!p)
                return f->m.err;
            diff |= !same(b, p, 512);
        }
        if (!diff || !bad(NONE, "Die Kopie von $MFT weicht ab"))
            continue;
        r = open_fix(NONE, 0);
        if (!r) {
            r = load(&vol, i);
            r = close_fix(r ? r : store(&vol));
        }
    }
    /* welche Kopie des Bootsektors es gibt, haengt davon ab, wer formatiert hat */
    p = r ? 0 : fs_sector(&vol, &f->m, 0);
    if (!p)
        return r ? r : f->m.err;
    memcpy(b, p, 512);
    alle = rd32(b + 0x28) * (rd16(b + 11) >> 9);
    for (s = boot_copy(c) ? 0 : 1; !s && !same(b, c, 512);)
        s = 1;
    if (s && !rd32(b + 0x2C) && alle < vol.sectors &&
        bad(NONE, "Die Kopie des Bootsektors weicht ab")) {
        if (chk_write(vol.sectors - (rd16(b + 11) == 4096 ? 8 : 1), 1, b))
            r = NK_E_IO;
        fixed += !r;
    }
    return r;
}

/* --- Ablauf ------------------------------------------------------------------------------------------ */

/* Merker fuer eine Runde, 0 = zu wenig Speicher */
static int room_for(void)
{
    uint32_t n = f->nrec;
    if (n > cap) {
        chk_free(st);
        chk_free(extra);
        chk_free(nh);
        chk_free(sz);
        cap = n + 1024;
        st = chk_mem(cap);
        extra = chk_mem(cap * 2);
        nh = chk_mem(cap * 4);
        sz = chk_mem(cap * 4);
    }
    if (!used)
        used = chk_mem((f->nclus >> 5) * 4 + 4);
    if (!st || !extra || !nh || !sz || !used)
        return 0;
    memset(st, 0, n);
    memset(extra, 0, n * 2);
    memset(nh, 0, n * 4);
    memset(sz, 0, n * 4);
    memset(used, 0, (f->nclus >> 5) * 4 + 4);
    chk_free(dbl);
    dbl = 0;
    nused = ndbl = nbad = nfile = ndir = sfile = sdir = 0;
    return 1;
}

/* Die Tabelle, nach der alles sortiert ist */
static int upcase_ok(void)
{
    const uint8_t *p;
    uint32_t i;
    int r;
    uint8_t *a = attr(&vol, R_UPCASE, A_DATA, 0, &r);
    if (!a || !a[8] || rd32(a + 48) != 131072)
        return 0;
    p = sys_sector(&vol, R_UPCASE, A_DATA, 0, &r);
    for (i = 0; p && i < 128; i++)
        if (rd16(p + 2 * i) != upper(&vol, i))
            return 0;
    return p != 0;
}

static int round_(void)
{
    uint32_t was = fixed;
    int r;
    if (!room_for())
        return NK_E_NOMEM;
    r = records();
    if (!r)
        r = maps(0);
    if (!r)
        r = parts();
    if (!r)
        r = files();
    if (!r && dbl)
        r = clashes();
    if (!r)
        r = trees();
    if (!r)
        r = rebuild();
    if (!r && (fixed == was || !ck->fix))
        r = lost();
    if (!r && ck->fix)
        r = ntfs_commit(&vol);
    if (!r && (fixed == was || !ck->fix)) {
        r = maps(1);
        if (!r)
            r = copies();
        fixed = r || !ck->fix ? fixed : was;    /* danach muss niemand noch einmal suchen */
    }
    return r;
}

static void summary(void)
{
    uint32_t i, s = f->csh + 9;
    for (i = R_USER; i < f->nrec; i++)
        if (kind(i) == S_FILE) {
            if (st[i] & S_DIR)
                ndir++;
            else
                nfile++;
        }
    if (ck->verbose)
        for (i = R_USER; i < f->nrec; i++)
            if (kind(i) == S_FILE) {
                show(i);
                chk_out("\n");
            }
    chk_out("\n");
    chk_num((uint64_t)f->nclus << s, " Byte Speicherplatz insgesamt\n");
    chk_num((uint64_t)sfile << s, " Byte in ");
    dec(nfile);
    chk_out(" Dateien\n");
    chk_num((uint64_t)sdir << s, " Byte in ");
    dec(ndir);
    chk_out(" Verzeichnissen und der Verwaltung\n");
    if (nbad)
        chk_num((uint64_t)nbad << s, " Byte in fehlerhaften Clustern\n");
    chk_num((uint64_t)(f->nclus - nused) << s, " Byte verf\x81gbar\n");
}

int chk_ntfs(const struct chk *c)
{
    uint32_t was, fl = 0, i;
    uint8_t *a;
    int r, w;

    ck = c;
    vol.dev = &dev;
    vol.sectors = c->sectors;
    vol.letter = c->drive;
    list_init(&vol.dirty);
    list_init(&vol.mdirty);
    list_init(&vol.changed);
    list_init(&clean);
    dev.read = dev_read;
    dev.write = dev_write;
    dev.flush = dev_flush;
    dev.sectors = c->sectors;
    dev.ro = !c->fix;
    last = NONE - 1;
    sekunde = unix_time(c->stamp >> 16, c->stamp & 0xFFFF);
    npages = c->free_kb / 16;           /* ein Viertel */
    npages = !c->free_kb || npages > NPAGE ? NPAGE : npages < 40 ? 40 : npages;
    pool = chk_mem(npages * PAGE_SIZE);
    if (!pool) {
        chk_out("Zu wenig Arbeitsspeicher f\x81r die Pr\x81" "fung.\n");
        return 3;
    }
    r = first_aid();
    if (r)
        return r;
    r = begin(&vol);
    f = NT(&vol);
    w = r ? W_MEM : writable(&vol);
    if (r || !f->nmirr || !f->nrec || w == W_MEM) {
        chk_out(r == NK_E_NOMEM || (!r && w == W_MEM) ? "Zu wenig Arbeitsspeicher f\x81r die Pr\x81" "fung.\n"
                : "Die Verwaltung ($MFT) ist so besch\x84" "digt, da\xE1 AT-DOS nichts mehr findet.\n");
        return 3;
    }
    if (w == W_SLEEP && c->fix) {
        chk_out("Windows ist im Ruhezustand oder mit Schnellstart beendet und macht dort weiter, wo\n"
                "es war. Deshalb \x84ndert CHKDSK nichts. Bitte Windows erst ganz herunterfahren.\n");
        return 3;
    }
    if (w == W_LOG)
        chk_out("Windows hat das Laufwerk nicht ordnungsgem\x84\xE1 abgemeldet.\n");
    if (c->fix) {
        f->rw = 1;
        vol.ro = 0;
    }
    a = attr(&vol, R_VOLUME, A_VOLINFO, 0, &r);
    if (a)
        fl = rd16(a + rd16(a + 20) + 10);
    if (!upcase_ok()) {
        chk_out("Die Tabelle der Gro\xE1" "buchstaben ($UpCase) ist besch\x84" "digt, das l\x84\xE1t sich nicht\n"
                "beheben.\n");
        return 3;
    }
    for (i = 0; i < 20; i++) {
        was = fixed;
        failed = 0;                     /* zaehlt nur, was am Ende bleibt */
        r = round_();
        if (r || vol.failed || !c->fix || fixed == was)
            break;
    }
    if (r == NK_E_NOMEM)
        chk_out("Zu wenig Arbeitsspeicher f\x81r die Pr\x81" "fung.\n");
    else if (vol.failed)
        chk_out("Schreiben gescheitert, die Pr\x81" "fung wurde abgebrochen.\n");
    else if (r && !aborted)
        chk_out("Die Pr\x81" "fung wurde abgebrochen.\n");
    if (c->fix && !vol.failed && (f->marked || f->mine || w == W_LOG || fl & 0xC001)) {
        if (!f->marked && ntfs_prepare(&vol))
            failed++;
        else {
            a = attr(&vol, R_VOLUME, A_VOLINFO, 0, &w);
            if (a && fl & 0xC000) {
                a += rd16(a + 20) + 10;
                wr16(a, rd16(a) & 0x3FFF);
                store(&vol);
            }
            ntfs_clean(&vol);
            if (f->marked)
                r = NK_E_IO;
        }
    }
    if (!errors && !r)
        chk_out("Keine Fehler gefunden.\n");
    if (!r)
        summary();
    if (r || !c->fix)
        return r || errors ? 3 : 0;
    if (failed)
        chk_out("Nicht alle Fehler konnten behoben werden.\n");
    return failed ? 3 : errors ? 1 : 0;
}
