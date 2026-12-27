/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Platten, Partitionen (MBR) und Laufwerksbuchstaben
 *
 * Buchstaben vorerst wie bei DOS: erst die primaeren Partitionen aller
 * Platten, dann die logischen. Die feste Tabelle im System
 * (docs/KERNEL-7X.md, "Laufwerksbuchstaben") kommt spaeter. */
#include "fs.h"
#include "nkapi.h"
#include "drivers/pci.h"

#define MAXDISK 8
#define MAXREM  6

struct volume *volumes[26];

uint32_t boot_serial;
uint8_t boot_cd;
static struct blkdev *disk[MAXDISK];
static unsigned ndisk;
static struct blkdev *rem[MAXREM];      /* Disketten- und CD-Laufwerke */
static unsigned nrem;
static struct volume *whole[MAXDISK];   /* blk_open */
static struct mutex disk_lock;          /* Partitionen; vor volume.lock */
struct boot_geo boot_geo[4];
static uint8_t geo[MAXDISK];            /* Platz in boot_geo, 4 = keiner */

void blk_add(struct blkdev *b)
{
    if (b->kind) {
        if (nrem < MAXREM)
            rem[nrem++] = b;
    } else if (ndisk < MAXDISK)
        disk[ndisk++] = b;
}

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}

static int is_fat(uint8_t t)
{
    return t == 1 || t == 4 || t == 6 || t == 0x0B || t == 0x0C || t == 0x0E;
}

/* Partition, Sektoren ab Plattenanfang */
struct part {
    uint32_t start, sectors;
    uint8_t type, spt;                  /* spt, heads: aus ihrem Ende */
    uint16_t heads;
};
#define NPART ((PAGE_SIZE - 512) / sizeof(struct part))
struct work {                           /* genau eine Seite */
    uint8_t sec[512];
    struct part p[NPART];
};
_Static_assert(sizeof(struct work) <= PAGE_SIZE, "work");

/* t: Eintrag der Partitionstabelle, seine Sektornummern zaehlen ab base */
static uint32_t take(const struct blkdev *b, struct work *w, uint32_t n,
                     uint32_t base, const uint8_t *t)
{
    struct part *p = &w->p[n];
    if (n == NPART)
        return n;
    p->start = base + rd32(t + 8);
    p->sectors = rd32(t + 12);
    p->type = t[4];
    p->heads = 255;                     /* wie das BIOS bei grossen Platten */
    p->spt = 63;
    if (t[5] && t[5] < 255 && t[6] & 63) {
        p->heads = (uint16_t)(t[5] + 1);
        p->spt = t[6] & 63;
    }
    return n + (p->sectors && p->start < b->sectors &&
                p->sectors <= b->sectors - p->start);
}

/* der erste freie Buchstabe ab i, noch nicht in volumes[] */
static struct volume *volume(struct blkdev *b, unsigned i)
{
    static const struct fsnode meta = { .id = ID_META };
    struct volume *v;

    while (i < 26 && volumes[i])
        i++;
    if (i == 26 || !(v = kmalloc(sizeof *v)))
        return 0;
    memset(v, 0, sizeof *v);
    mutex_init(&v->lock);
    v->dev = b;
    v->letter = (char)('A' + i);
    list_init(&v->dirty);
    list_init(&v->mdirty);
    list_init(&v->changed);
    v->fs = b->kind == BK_CD ? &iso_ops : &fat_ops;
    v->meta = vnode_get(v, &meta);
    if (v->meta)
        return v;
    kfree(v);
    return 0;
}

int blk_attach(struct volume *v)
{
    unsigned i = (unsigned)(v->letter - 'A');
    int r;
    mutex_lock(&disk_lock);
    r = volumes[i] ? NK_E_EXISTS : 0;
    if (!r)
        volumes[i] = v;
    mutex_unlock(&disk_lock);
    return r;
}

/* Wechselmedien haengt erst ein, wer sie benutzt (vol_enter): ein leeres oder
 * langsames Laufwerk haelt den Start nicht auf */
static void removable(struct blkdev *b)
{
    struct volume *v = volume(b, b->kind == BK_FLOPPY ? 0 : 2);
    if (v) {
        v->locked = VL_FREE;
        volumes[v->letter - 'A'] = v;
    }
}

static void mount(struct blkdev *b, const struct part *p)
{
    struct volume *v = volume(b, 2);
    int r;

    if (!v)
        return;
    v->start = p->start;
    v->sectors = p->sectors;
    v->ptype = p->type;
    v->heads = p->heads;
    v->spt = p->spt;
    r = v->fs->mount(v);
    /* eine leere FAT-Partition bekommt auch einen Buchstaben, fuer FORMAT;
     * eine mit fremdem Dateisystem nicht */
    if (r == NK_E_FORMAT && is_fat(p->type)) {
        v->locked = VL_FREE;
        r = 0;
    }
    if (!r) {
        volumes[v->letter - 'A'] = v;
        return;
    }
    /* Reste der Pruefung aus dem Cache holen: sie zeigen auf v */
    while (v->meta->pages && cache_reclaim())
        ;
    vnode_put(v->meta);
    kfree(v);
}

static int is_ext(uint8_t t) { return t == 5 || t == 0x0F || t == 0x85; }

/* MBR bzw. EBR bei lba nach w->sec. 1 = da ist eine Tabelle, 0 = keine */
static int table(struct blkdev *b, uint32_t lba, struct work *w)
{
    void *pg = w;
    int r = lba >= b->sectors ? NK_E_IO : b->read(b, lba, 1, &pg, 0);
    return r ? r : w->sec[510] == 0x55 && w->sec[511] == 0xAA;
}

/* Partitionen ab Platz n nach w->p: die primaeren oder die logischen. Neue
 * Anzahl oder NK_E_IO */
static int scan(struct blkdev *b, struct work *w, uint32_t n, int log)
{
    const uint8_t *t = w->sec + 446;
    uint32_t ext[4], next = 0, at, i, k;
    int r = table(b, 0, w);

    if (r <= 0)
        return r ? r : (int)n;
    for (k = i = 0; i < 4; i++, t += 16)
        if (is_ext(t[4]))
            ext[k++] = rd32(t + 8);
        else if (t[4] && !log)
            n = take(b, w, n, 0, t);
    t = w->sec + 446;
    for (i = 0; log && i < k; i++)
        for (at = ext[i], r = 0; r < 64 && table(b, at, w) == 1; r++) {
            next = is_ext(t[16 + 4]) ? rd32(t + 16 + 8) : 0;
            if (t[4] && !is_ext(t[4]))
                n = take(b, w, n, at, t);
            if (!next)
                break;
            at = ext[i] + next;
        }
    return (int)n;
}

/* Das Laufwerk, von dem gestartet wurde, ist C:, gleich an welchem Controller
 * es haengt; die davor ruecken nach (wie vol_move der 6.x). */
static void boot_first(void)
{
    struct volume *v = 0;
    unsigned i;

    for (i = 2; boot_serial && i < 26 && (v = volumes[i]) != 0; i++) {
        if ((v->dev->kind == BK_CD) != boot_cd)
            continue;
        if (boot_cd) {                  /* erst jetzt hineinsehen */
            if (vol_enter(v))
                continue;
            mutex_unlock(&v->lock);
        }
        if (v->serial == boot_serial)
            break;
    }
    if (!boot_serial || i == 26 || !v)
        return;
    for (; i > 2; i--)
        volumes[i] = volumes[i - 1];
    volumes[2] = v;
}

/* Geometrie, mit der das BIOS die Platte sieht. Welche seiner Nummern zu
 * welcher Platte gehoert, sagt nur die Groesse (wie kernel/biosdisk.c). */
static void geometry(void)
{
    uint32_t i, k, used = 0;
    for (i = 0; i < ndisk; i++) {
        uint32_t best = 4, min = ~0UL;
        for (k = 0; k < 4; k++) {
            const struct boot_geo *g = &boot_geo[k];
            uint32_t cyl = (g->last_head + 1UL) * g->spt, cap = cyl * g->cyls;
            uint32_t rest = disk[i]->sectors - cap;
            if (!cyl || used >> k & 1 || cap > disk[i]->sectors ||
                (rest > cyl * 4 && g->cyls < 1023) || rest >= min)
                continue;
            min = rest;
            best = k;
        }
        geo[i] = (uint8_t)best;
        used |= 1UL << best;
    }
}

uint32_t blk_nr(const struct blkdev *b)
{
    uint32_t i = 0;
    while (i < ndisk && disk[i] != b)
        i++;
    return i < ndisk ? i : ~0UL;
}

int blk_info(uint32_t nr, struct nk_diskinfo *d)
{
    uint32_t i;
    if (nr >= ndisk)
        return NK_E_NOTFOUND;
    memset(d, 0, sizeof *d);
    d->sectors_lo = disk[nr]->sectors;
    memcpy(d->name, disk[nr]->name, sizeof d->name);
    d->flags = disk[nr]->ro ? NKDF_READONLY : 0;
    for (i = 0; i < 26; i++) {
        const struct volume *v = volumes[i];
        if (v && v->dev == disk[nr]) {
            d->volumes++;
            if (i == 2)
                d->flags |= NKDF_SYSTEM;
        }
    }
    if (geo[nr] < 4) {
        const struct boot_geo *g = &boot_geo[geo[nr]];
        d->cyls = g->cyls;
        d->heads = (uint16_t)(g->last_head + 1);
        d->spt = g->spt;
    }
    return 0;
}

int blk_open(const char *name, uint32_t len, uint32_t flags, struct vnode **out)
{
    static const struct fsnode meta = { .id = ID_META };
    uint32_t n = len == 2 ? (uint32_t)(name[1] - '0') : ~0UL;
    struct volume *d;
    int r = 0;

    if (n >= ndisk)
        return NK_E_NOTFOUND;
    if (flags & NKF_WRITE && disk[n]->ro)
        return NK_E_DENIED;
    vol_sync(0);                        /* gelesen wird am Cache vorbei */
    mutex_lock(&disk_lock);
    d = whole[n];
    if (!d && (d = kmalloc(sizeof *d)) != 0) {
        memset(d, 0, sizeof *d);
        d->dev = disk[n];
        d->sectors = disk[n]->sectors;
        d->meta = vnode_get(d, &meta);
        if (d->meta)
            whole[n] = d;               /* bleibt bis zum naechsten Start */
        else {
            kfree(d);
            d = 0;
        }
    }
    if (!d)
        r = NK_E_NOMEM;
    else if (flags & NKF_WRITE && d->locked == VL_LOCKED)
        r = NK_E_BUSY;
    if (!r) {
        if (flags & NKF_WRITE)
            d->locked = VL_LOCKED;      /* bis file_close */
        file_use(d->meta, flags);
        *out = d->meta;
    }
    mutex_unlock(&disk_lock);
    return r;
}

/* Die Partition, die v noch entspricht. Kuerzer darf sie nur werden, wenn dort
 * nichts eingehaengt ist. */
static struct part *still(const struct volume *v, struct work *w, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (w->p[i].start == v->start &&
            (w->p[i].sectors >= v->sectors || v->locked == VL_FREE))
            return &w->p[i];
    return 0;
}

int blk_rescan(struct volume *d)
{
    uint32_t page = page_alloc(), i;
    struct blkdev *b = d->dev;
    struct work *w = hal_p2v(page);
    struct volume *v;
    struct part *p;
    int n, k, r = 0;

    if (page == NOPAGE)
        return NK_E_NOMEM;
    mutex_lock(&disk_lock);
    n = scan(b, w, 0, 0);
    if (n >= 0)
        n = scan(b, w, (uint32_t)n, 1);
    if (n < 0)
        r = n;
    for (i = 0; !r && i < 26; i++)      /* erst nur pruefen */
        if ((v = volumes[i]) != 0 && v->dev == b && !still(v, w, n))
            r = i == 2 ? NK_E_DENIED :
                v->locked == VL_LOCKED || vnode_open(v) ? NK_E_BUSY : 0;
    for (i = 0; !r && i < 26; i++) {
        if (!(v = volumes[i]) || v->dev != b)
            continue;
        mutex_lock(&v->lock);
        p = still(v, w, n);
        if (p) {
            if (v->locked == VL_FREE)
                cache_forget(v);
            v->sectors = p->sectors;
            v->ptype = p->type;
            v->heads = p->heads;
            v->spt = p->spt;
            p->type = 0;                /* hat schon einen Buchstaben */
        } else {
            r = v->locked == VL_LOCKED || vnode_open(v) ? NK_E_BUSY
                                                         : vol_remove(v);
            /* v selbst bleibt stehen: ein anderer Thread kann es gerade aus
             * volumes[] geholt haben und auf die Sperre warten */
            if (!r)
                volumes[i] = 0;
        }
        mutex_unlock(&v->lock);
    }
    for (k = 0; !r && k < n; k++)
        if (w->p[k].type)
            mount(b, &w->p[k]);
    mutex_unlock(&disk_lock);
    page_free(page);
    return r;
}

/* Was kein Geraet gefunden hat, gibt seinen Speicher her */
static void pci_drivers(int used)
{
    extern char __ahci_start[], __virtio_start[], __scsi_start[], __x54x_start[],
        __ncr_start[], __aic_start[], __net_start[], __net_end[];
    static const struct { int bit; const char *lo, *hi; } grp[] = {
        { PU_AHCI, __ahci_start, __virtio_start },
        { PU_VIRTIO, __virtio_start, __scsi_start },
        { PU_SCSI, __scsi_start, __x54x_start },
        { PU_X54X, __x54x_start, __ncr_start },
        { PU_NCR, __ncr_start, __aic_start },
        { PU_AIC, __aic_start, __net_start },
        { PU_NET, __net_start, __net_end },
    };
    unsigned i;
    for (i = 0; i < sizeof grp / sizeof *grp; i++)
        if (!(used & grp[i].bit))
            hal_free_image(grp[i].lo, grp[i].hi);
}

void blk_init(void)
{
    uint32_t page, i;
    struct work *w;
    int log, k, n, used;

    mutex_init(&disk_lock);
    floppy_init();
    ide_init();
    used = pci_init();
    if (aha_init())
        used |= PU_SCSI | PU_X54X;
    if (aic_eisa())
        used |= PU_SCSI | PU_AIC;
    pci_drivers(used);
    geometry();
    page = page_alloc();
    if (page == NOPAGE)
        return;
    w = hal_p2v(page);
    for (log = 0; log < 2; log++)
        for (i = 0; i < ndisk; i++)
            for (n = scan(disk[i], w, 0, log), k = 0; k < n; k++)
                mount(disk[i], &w->p[k]);
    page_free(page);
    for (i = 0; i < nrem; i++)
        removable(rem[i]);
    boot_first();
    for (i = 0; i < 26; i++) {
        struct volume *v = volumes[i];
        if (!v)
            continue;
        v->letter = (char)('A' + i);
        if (v->locked && v->dev->kind) {
            kprintf("%c: %s\n", v->letter, v->dev->name);
            continue;
        }
        kprintf("%c: %s, %u MB auf %s%s%s\n", v->letter,
                *v->type ? v->type : "nicht formatiert",
                (unsigned)((*v->type ? v->total_kb : v->sectors >> 1) >> 10),
                v->dev->name,
                *v->label ? ", " : "", v->label);
    }
}
