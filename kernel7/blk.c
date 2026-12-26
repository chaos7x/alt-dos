/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Platten, Partitionen (MBR) und Laufwerksbuchstaben
 *
 * Buchstaben vorerst wie bei DOS: erst die primaeren Partitionen aller
 * Platten, dann die logischen. Die feste Tabelle im System
 * (docs/KERNEL-7X.md, "Laufwerksbuchstaben") kommt spaeter. */
#include "fs.h"
#include "nkapi.h"

#define MAXDISK 8

struct volume *volumes[26];
extern const char __pcidrv_start[], __pcidrv_end[];

uint32_t boot_serial;
static struct blkdev *disk[MAXDISK];
static unsigned ndisk;

void blk_add(struct blkdev *b)
{
    if (ndisk < MAXDISK)
        disk[ndisk++] = b;
}

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}

static void mount(struct blkdev *b, uint32_t start, uint32_t sectors)
{
    static const struct fsnode meta = { .id = ID_META };
    struct volume *v;
    unsigned i;

    for (i = 2; i < 26 && volumes[i]; i++)
        ;
    if (i == 26 || start >= b->sectors || sectors > b->sectors - start ||
        !(v = kmalloc(sizeof *v)))
        return;
    memset(v, 0, sizeof *v);
    mutex_init(&v->lock);
    v->dev = b;
    v->start = start;
    v->sectors = sectors;
    list_init(&v->dirty);
    list_init(&v->mdirty);
    list_init(&v->changed);
    v->fs = &fat_ops;                   /* bisher das einzige */
    v->meta = vnode_get(v, &meta);
    if (v->meta && !v->fs->mount(v)) {
        volumes[i] = v;
        return;
    }
    /* Reste der Pruefung aus dem Cache holen: sie zeigen auf v */
    if (v->meta) {
        while (v->meta->pages && cache_reclaim())
            ;
        vnode_put(v->meta);
    }
    kfree(v);
}

static int is_ext(uint8_t t) { return t == 5 || t == 0x0F || t == 0x85; }

/* MBR bzw. EBR bei lba. Zeiger auf die Tabelle in buf oder 0 */
static const uint8_t *table(struct blkdev *b, uint32_t lba, void *buf)
{
    const uint8_t *s = buf;
    if (lba >= b->sectors || b->read(b, lba, 1, &buf, 0) || s[510] != 0x55 ||
        s[511] != 0xAA)
        return 0;
    return s + 446;
}

static void logical(struct blkdev *b, uint32_t ext, void *buf)
{
    uint32_t at = ext, n;
    const uint8_t *t;

    for (n = 0; n < 64 && (t = table(b, at, buf)) != 0; n++) {
        uint32_t start = at + rd32(t + 8), len = rd32(t + 12);
        uint32_t next = is_ext(t[16 + 4]) ? rd32(t + 16 + 8) : 0;
        if (t[4] && !is_ext(t[4]) && len)
            mount(b, start, len);
        if (!next)
            break;
        at = ext + next;
    }
}

/* Das Laufwerk, von dem gestartet wurde, ist C:, gleich an welchem Controller
 * es haengt; die davor ruecken nach (wie vol_move der 6.x). */
static void boot_first(void)
{
    struct volume *v;
    unsigned i;

    for (i = 2; i < 26 && volumes[i] && volumes[i]->serial != boot_serial; i++)
        ;
    if (!boot_serial || i == 26 || !(v = volumes[i]))
        return;
    for (; i > 2; i--)
        volumes[i] = volumes[i - 1];
    volumes[2] = v;
}

void blk_init(void)
{
    uint32_t page, i, k;
    const uint8_t *t;
    void *buf;

    ide_init();
    if (!pci_init())
        hal_free_image(__pcidrv_start, __pcidrv_end);
    page = page_alloc();
    if (page == NOPAGE)
        return;
    buf = hal_p2v(page);
    for (i = 0; i < ndisk; i++)
        if ((t = table(disk[i], 0, buf)) != 0)
            for (k = 0; k < 4; k++, t += 16)
                if (t[4] && !is_ext(t[4]) && rd32(t + 12))
                    mount(disk[i], rd32(t + 8), rd32(t + 12));
    for (i = 0; i < ndisk; i++)
        for (k = 0; k < 4; k++)
            /* logical benutzt denselben Puffer: jedes Mal neu lesen */
            if ((t = table(disk[i], 0, buf)) != 0 && is_ext(t[k * 16 + 4]))
                logical(disk[i], rd32(t + k * 16 + 8), buf);
    page_free(page);
    boot_first();
    for (i = 2; i < 26 && volumes[i]; i++) {
        struct volume *v = volumes[i];
        v->letter = (char)('A' + i);
        kprintf("%c: %s, %u MB auf %s%s%s\n", v->letter, v->fs->name,
                (unsigned)(v->total_kb >> 10), v->dev->name,
                *v->label ? ", " : "", v->label);
    }
}
