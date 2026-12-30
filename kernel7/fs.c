/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - welches Dateisystem liegt auf dem Laufwerk?
 *
 * FAT ist immer da. HPFS, ext, exFAT und NTFS sind eigene Gruppen im Abbild: findet
 * der Start keine Partition damit und kann auch keine mehr kommen (USB, FORMAT
 * auf einem anderen Laufwerk als C:, das aber erst ab 4 MB), wird ihr Speicher
 * frei (fs_tidy). Neu dazu: Eintrag in kinds[], Gruppe in kernel.ld und
 * build.sh. */
#include "fs.h"
#include "nkapi.h"
#include "tz.h"
#include "conv/marke.h"

extern char __hpfs_start[], __ext_start[], __exfat_start[], __ntfs_start[], __ntfs_end[];

enum { HPFS, EXT, EXFAT, NTFS, NKIND, OTHER = NKIND };
static const struct {
    const struct fs_ops *ops;           /* liegt selbst in der Gruppe */
    const char *lo, *hi;
} kinds[NKIND] = {
    { &hpfs_ops, __hpfs_start, __ext_start },
    { &ext_ops, __ext_start, __exfat_start },
    { &exfat_ops, __exfat_start, __ntfs_start },
    { &ntfs_ops, __ntfs_start, __ntfs_end },
};
static uint8_t used, gone;              /* je Art ein Bit */

static int same(const uint8_t *p, const char *s, uint32_t n)
{
    return !memcmp(p, s, n);
}

/* n Byte ab Byte at des Laufwerks, innerhalb einer Seite. 0 oder NK_E_* */
static int peek(struct volume *v, uint32_t at, uint8_t *d, uint32_t n)
{
    struct cpage *p;
    int r;
    if (at >> 9 >= v->sectors)
        return NK_E_FORMAT;
    r = cache_get(v->meta, at >> PAGE_SHIFT, &p);
    if (r)
        return r;
    memcpy(d, (uint8_t *)hal_p2v(p->phys) + (at & (PAGE_SIZE - 1)), n);
    cache_put(p);
    return 0;
}

/* Reste eines frueheren Dateisystems bleiben oft stehen (FORMAT schreibt nur
 * seine eigenen Sektoren), deshalb zaehlt zuerst, was im Bootsektor steht. */
static int kind(struct volume *v)
{
    uint8_t b[96];
    int r = peek(v, 0, b, sizeof b);
    if (r)
        return r;
    if (same(b + 3, "EXFAT   ", 8))
        return EXFAT;
    if (same(b + 3, "NTFS    ", 8))
        return NTFS;
    if (same(b + 54, "FAT", 3) || same(b + 82, "FAT32", 5))
        return OTHER;
    r = peek(v, 1024 + 56, b, 2);
    if (!r && b[0] == 0x53 && b[1] == 0xEF)
        return EXT;
    if (!r)
        r = peek(v, 16 * 512, b, 8);
    if (!r && same(b, "\x49\xE8\x95\xF9\xC5\xE9\x53\xFA", 8))
        return HPFS;
    return r && r != NK_E_FORMAT ? r : OTHER;
}

static int m_rd(void *x, uint32_t sec, uint32_t n, void *d)
{
    struct volume *v = x;
    return v->dev->read(v->dev, v->start + sec, n, &d, 0);
}
static int m_wr(void *x, uint32_t sec, uint32_t n, const void *d)
{
    struct volume *v = x;
    void *p = (void *)((uint32_t)d & ~(PAGE_SIZE - 1));
    return v->dev->write(v->dev, v->start + sec, n, &p, ((uint32_t)d & (PAGE_SIZE - 1)) >> 9);
}
static int m_sync(void *x) { return ((struct volume *)x)->dev->flush(((struct volume *)x)->dev); }

/* CONVERT war beim Umschalten, als der Rechner ausging: fertig machen (conv/conv.c). Beginnt
 * das neue Dateisystem ein paar Sektoren spaeter und kennt die Partitionstabelle das noch
 * nicht, gilt es hier */
static int resume(struct volume *v)
{
    const struct marke_io io = { m_rd, m_wr, m_sync, v };
    uint32_t pg[3], i;
    int r = NK_E_NOMEM;
    struct marke *m;
    uint8_t *sec;
    for (i = 0; i < 3; i++)
        pg[i] = page_alloc();
    if (pg[0] != NOPAGE && pg[1] != NOPAGE && pg[2] != NOPAGE) {
        sec = hal_p2v(pg[0]);
        m = (struct marke *)(sec + MARKE_AT);
        r = m_rd(v, 0, 1, sec);
        if (!r && (!marke_ok(sec) || (v->dev->ro && !m->phase)))
            r = NK_E_FORMAT;
        if (!r && !m->phase) {
            kprintf("Laufwerk %c: Umwandeln wird fortgesetzt\n", v->letter);
            r = marke_run(&io, sec, hal_p2v(pg[1]), hal_p2v(pg[2])) ? NK_E_IO : 0;
        }
        if (!r) {
            v->start += m->shift;
            v->sectors = m->sectors;
            cache_forget(v);
        }
    }
    for (i = 0; i < 3; i++)
        if (pg[i] != NOPAGE)
            page_free(pg[i]);
    return r;
}

int fs_mount(struct volume *v)
{
    int k;
    char b[8];
    v->ro = 0;
    if (v->dev->kind == BK_CD)
        return v->fs->mount(v);
    v->fs = &fat_ops;                   /* gilt auch, wenn nichts daraus wird */
    if (!peek(v, 3, (uint8_t *)b, 8) && same((uint8_t *)b, MARKE_NAME, 8)) {
        k = resume(v);
        if (k)
            return k;
    }
    k = kind(v);
    if (k < 0)
        return k;
    if (k == OTHER)
        return v->fs->mount(v);
    if (gone >> k & 1)
        return NK_E_FORMAT;
    used |= (uint8_t)(1 << k);
    v->fs = kinds[k].ops;
    k = v->fs->mount(v);
    if (k)
        v->fs = &fat_ops;
    return k;
}

/* Leer im Sinn von FORMAT: mit FDISK angelegt und noch nie formatiert. HPFS
 * (07h) kein Bootsektor, ext (83h) auch kein Superblock; wie mod_rawok der 6.x */
int fs_blank(struct volume *v)
{
    static const uint8_t at[] = { 0, 2, 128 };
    uint8_t b[512];
    uint32_t i, k;
    if (v->ptype == 0x07)
        return !peek(v, 510, b, 2) && (b[0] != 0x55 || b[1] != 0xAA);
    if (v->ptype != 0x83)
        return 0;
    for (k = 0; k < sizeof at; k++) {
        if (peek(v, at[k] * 512u, b, 512))
            return 0;
        for (i = 0; i < 512; i++)
            if (b[i])
                return 0;
    }
    return 1;
}

/* fmt: es gibt noch Platz, den FORMAT mit HPFS, ext oder NTFS anlegen kann */
void fs_tidy(int fmt)
{
    uint32_t i;
    for (i = 0; i < NKIND; i++)
        if (!(used >> i & 1) && !(fmt && i != EXFAT)) {
            gone |= (uint8_t)(1 << i);
            hal_free_image(kinds[i].lo, kinds[i].hi);
        }
}

const uint8_t *fs_sector(struct volume *v, struct metapos *m, uint32_t s)
{
    uint32_t idx = s >> 3;
    if (s >= v->sectors) {
        m->err = NK_E_IO;
        return 0;
    }
    if (!m->pg || m->idx != idx) {
        struct cpage *p;
        int r = cache_get(v->meta, idx, &p);
        if (r) {
            m->err = r;
            return 0;
        }
        if (m->pg)
            cache_put(m->pg);
        m->pg = p;
        m->idx = idx;
    }
    return (const uint8_t *)hal_p2v(m->pg->phys) + (s & 7) * 512;
}

uint8_t *fs_sector_w(struct volume *v, struct metapos *m, uint32_t s, uint32_t n)
{
    uint8_t *p = (uint8_t *)fs_sector(v, m, s);
    if (p)
        cache_dirty(m->pg, (uint8_t)(((1U << n) - 1) << (s & 7)));
    return p;
}

/* Gelesen sind got Sektoren ab Seite idx: hinter dem Dateiende stehen Nullen,
 * nicht der Rest des Sektors */
void fs_tail(struct vnode *vn, uint32_t idx, uint32_t n, uint32_t got, void *const *pg)
{
    uint32_t tail = got << 9;
    if (vn->n.id != ID_META && vn->n.size < (idx << PAGE_SHIFT) + tail)
        tail = vn->n.size - (idx << PAGE_SHIFT);
    while (tail < n << PAGE_SHIFT) {
        uint32_t o = tail & (PAGE_SIZE - 1);
        memset((char *)pg[tail >> PAGE_SHIFT] + o, 0, PAGE_SIZE - o);
        tail += PAGE_SIZE - o;
    }
}
