/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Platten, Partitionen (MBR und GPT) und Laufwerksbuchstaben
 *
 * Buchstaben vorerst wie bei DOS: erst die primaeren Partitionen aller
 * Platten, dann die logischen. Die feste Tabelle im System
 * (docs/KERNEL-7X.md, "Laufwerksbuchstaben") kommt spaeter. */
#include "fs.h"
#include "nkapi.h"
#include "../include/gpt.h"
#include "drivers/pci.h"

/* unter 4 MB zaehlen 80 KB mehr als FORMAT ohne Neustart (fs_tidy); gezaehlt wird,
 * was der Kernel uebrig laesst: mit 4 MB rund 630, mit 3 MB 370 Seiten */
#define FMT_PAGES 500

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
static struct mutex disk_lock = MUTEX_INIT(disk_lock);  /* Partitionen; vor volume.lock */
static struct volume *lost;             /* aus volumes[] entfernt */
static volatile int pending;
uint8_t quiet;
void (*blk_bye)(void);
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

/* Partition, Sektoren ab Plattenanfang. GPT: type sagt nur die Art (GT_*) */
struct part {
    uint64_t start;
    uint32_t sectors;
    uint8_t type, spt;                  /* spt, heads: aus ihrem Ende */
    uint16_t heads;
    uint8_t gpt;                        /* aus einer GUID-Tabelle */
};
#define NPART ((PAGE_SIZE - 512) / sizeof(struct part))
struct work {                           /* genau eine Seite */
    uint8_t sec[512];
    struct part p[NPART];
};
_Static_assert(sizeof(struct work) <= PAGE_SIZE, "work");

/* t: Eintrag der Partitionstabelle, seine Sektornummern zaehlen ab base. In den Tabellen
 * sind es die Sektoren der Platte, sonst ueberall 512 Byte */
static uint32_t take(const struct blkdev *b, struct work *w, uint32_t n,
                     uint32_t base, const uint8_t *t)
{
    struct part *p = &w->p[n];
    if (n == NPART)
        return n;
    p->start = base + ((uint64_t)rd32(t + 8) << b->ss);
    p->sectors = rd32(t + 12) << b->ss >> b->ss == rd32(t + 12) ? rd32(t + 12) << b->ss : 0;
    p->type = t[4];
    p->gpt = 0;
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
    b->vols++;
    v->letter = (char)('A' + i);
    list_init(&v->dirty);
    list_init(&v->mdirty);
    list_init(&v->changed);
    v->fs = b->kind == BK_CD ? &iso_ops : &fat_ops;
    v->meta = vnode_get(v, &meta);
    if (v->meta)
        return v;
    b->vols--;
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
static struct volume *removable(struct blkdev *b)
{
    struct volume *v = volume(b, b->kind == BK_FLOPPY ? 0 : 2);
    if (v) {
        v->locked = VL_FREE;
        volumes[v->letter - 'A'] = v;
    }
    return v;
}

/* v ist nicht oder nicht mehr eingehaengt und steht nicht in volumes[] */
static void drop(struct volume *v)
{
    /* Reste der Pruefung aus dem Cache holen: sie zeigen auf v */
    cache_forget(v);
    vnode_put(v->meta);
    v->dev->vols--;
    kfree(v);
}

/* 0 = kein Laufwerk daraus geworden */
static struct volume *mount(struct blkdev *b, const struct part *p)
{
    struct volume *v = volume(b, 2);
    int r;

    if (!v)
        return 0;
    v->start = p->start;
    v->sectors = p->sectors;
    v->ptype = p->type;
    v->gpt = p->gpt;
    v->heads = p->heads;
    v->spt = p->spt;
    r = fs_mount(v);
    /* Die EFI-Systempartition gehoert der Firmware und den Ladern, wie bei NT
     * ohne Buchstaben - ausser, AT-DOS wohnt dort oder es ist ein Stick */
    if (!r && p->type == GT_EFI && !b->release && v->serial != boot_serial) {
        v->fs->unmount(v);
        r = NK_E_NOTFOUND;
    }
    /* eine leere Partition bekommt auch einen Buchstaben, fuer FORMAT; eine
     * mit fremdem Dateisystem nicht */
    if (r == NK_E_FORMAT && (is_fat(p->type) || fs_blank(v))) {
        v->locked = VL_FREE;
        r = 0;
    }
    if (!r) {
        volumes[v->letter - 'A'] = v;
        return v;
    }
    drop(v);
    return 0;
}

static int is_ext(uint8_t t) { return t == 5 || t == 0x0F || t == 0x85; }

/* MBR bzw. EBR bei lba nach w->sec. 1 = da ist eine Tabelle, 0 = keine */
static int table(struct blkdev *b, uint32_t lba, struct work *w)
{
    void *pg = w;
    int r = lba >= b->sectors ? NK_E_IO : b->read(b, lba, 1, &pg, 0);
    return r ? r : w->sec[510] == 0x55 && w->sec[511] == 0xAA;
}

/* CRC-32 (Polynom EDB88320h) in Halbbyte-Schritten */
static uint32_t crc(uint32_t c, const uint8_t *p, uint32_t n)
{
    static const uint32_t t[16] = {
        0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC,
        0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
        0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C
    };
    while (n--) {
        c ^= *p++;
        c = t[c & 15] ^ c >> 4;
        c = t[c & 15] ^ c >> 4;
    }
    return c;
}

static uint64_t rd64(const uint8_t *p)
{
    return rd32(p) | (uint64_t)rd32(p + 4) << 32;
}

/* GUID-Tabelle, deren Kopf in Sektor lba steht: ihre Partitionen ab Platz n
 * nach w->p. Neue Anzahl oder -1: Kopf oder Eintraege passen nicht zu ihren
 * Pruefsummen (Regeln wie kernel/gpt.c) */
static int gpt(struct blkdev *b, struct work *w, uint32_t n, uint64_t lba)
{
    static const uint8_t kind[GPT_NKIND][17] = { GPT_KINDS };
    static const uint8_t none[16];
    uint8_t *s = w->sec;
    uint32_t want, num, es, i, k, c = ~0UL;
    uint64_t at, start, end;
    void *pg = w;

    if (lba >= b->sectors || b->read(b, lba, 1, &pg, 0) ||
        memcmp(s, "EFI PART", 8))
        return -1;
    k = rd32(s + GH_SIZE);
    want = rd32(s + GH_CRC);
    memset(s + GH_CRC, 0, 4);
    if (k < 92 || k > 512 || ~crc(~0UL, s, k) != want || rd64(s + GH_MY) << b->ss != lba)
        return -1;
    at = rd64(s + GH_ENT) << b->ss;
    num = rd32(s + GH_NUM);
    es = rd32(s + GH_ESIZE);
    want = rd32(s + GH_ECRC);
    if (!num || num > 1024 || (es != 128 && es != 256 && es != 512) ||
        at >= b->sectors || num * es / 512 > b->sectors - at)
        return -1;
    for (i = 0; i < num; i++) {
        const uint8_t *e = s + i * es % 512;
        struct part *p = &w->p[n];
        if (e == s && b->read(b, at + i * es / 512, 1, &pg, 0))
            return -1;
        c = crc(c, e, es);
        if (n == NPART || !memcmp(e, none, 16))
            continue;
        start = rd64(e + GE_START) << b->ss;
        end = ((rd64(e + GE_END) + 1) << b->ss) - 1;
        if (start < 2 || end < start || end >= b->sectors)
            continue;
        p->type = GT_OTHER;
        p->gpt = 1;
        for (k = 0; k < GPT_NKIND; k++)
            if (!memcmp(e, kind[k] + 1, 16))
                p->type = kind[k][0];
        end -= start;
        p->start = start;
        p->sectors = end >> 32 || !~(uint32_t)end ? ~0UL : (uint32_t)end + 1;
        p->heads = 255;
        p->spt = 63;
        n++;
    }
    return ~c == want ? (int)n : -1;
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
    for (i = 0; i < 4; i++)             /* auch neben anderen, wie Linux */
        if (t[i * 16 + 4] == GPT_PROT) {
            if (log)
                return (int)n;
            if ((r = gpt(b, w, n, 1UL << b->ss)) >= 0 ||
                (r = gpt(b, w, n, b->sectors - (1UL << b->ss))) >= 0)
                return r;
            kprintf("%s: GUID-Tabelle beschädigt\n", b->name);
            if (table(b, 0, w) != 1)
                return (int)n;
            break;
        }
    for (k = i = 0; i < 4; i++, t += 16)
        if (is_ext(t[4]))
            ext[k++] = rd32(t + 8) << b->ss;
        else if (t[4] && !log)
            n = take(b, w, n, 0, t);
    t = w->sec + 446;
    for (i = 0; log && i < k; i++)
        for (at = ext[i], r = 0; r < 64 && table(b, at, w) == 1; r++) {
            next = is_ext(t[16 + 4]) ? rd32(t + 16 + 8) << b->ss : 0;
            if (t[4] && !is_ext(t[4]))
                n = take(b, w, n, at, t);
            if (!next)
                break;
            at = ext[i] + next;
        }
    return (int)n;
}

/* Alle Partitionen nach w->p. Sticks sind oft ohne Tabelle formatiert: dann
 * steht in Sektor 0 der Bootsektor des Dateisystems, oder noch gar nichts */
static int parts(struct blkdev *b, struct work *w)
{
    const uint8_t *s = w->sec;
    int n = b->release ? table(b, 0, w) : 1;
    if (n < 0)
        return n;
    if (!n || (b->release && (s[0] == 0xEB || s[0] == 0xE9) && !s[11] &&
               s[12] == 2U << b->ss && s[13] && s[16] - 1U < 2 && s[21] >= 0xF0) ||
        (b->release && (!memcmp(s + 3, "EXFAT   ", 8) || !memcmp(s + 3, "NTFS    ", 8) ||
         !memcmp(s + 54, "HPFS", 4)))) {
        w->p[0].start = 0;
        w->p[0].sectors = b->sectors >> 32 ? ~0UL : (uint32_t)b->sectors;
        w->p[0].type = 0x0C;
        w->p[0].gpt = 0;
        w->p[0].spt = 63;
        w->p[0].heads = 255;
        return 1;
    }
    n = scan(b, w, 0, 0);
    return n < 0 ? n : scan(b, w, (uint32_t)n, 1);
}

static void show(const struct volume *v)
{
    if (v->locked && v->dev->kind) {
        kprintf("%c: %s\n", v->letter, v->dev->name);
        return;
    }
    kprintf("%c: %s, %u MB auf %s%s%s%s\n", v->letter,
            *v->type ? v->type : "nicht formatiert",
            (unsigned)((*v->type ? v->total_kb : v->sectors >> 1) >> 10),
            v->dev->name, *v->label ? ", " : "", v->label,
            v->ro ? v->dirty_mount ? ", nur lesend (nicht sauber abgemeldet)"
                                   : ", nur lesend" : "");
}

/* --- Kommen und Gehen (USB) --------------------------------------------- */

static int gone_io(struct blkdev *b, uint64_t lba, uint32_t n, void *const *pg,
                   uint32_t sec)
{
    (void)b, (void)lba, (void)n, (void)pg, (void)sec;
    return NK_E_IO;
}
static int gone_flush(struct blkdev *b) { (void)b; return 0; }

static struct blkdev nodev = {          /* wo v->dev danach hinzeigt */
    .read = gone_io, .write = gone_io, .flush = gone_flush,
    .name = "abgezogen", .ro = 1,
};

/* v steht nirgends mehr, aber ein anderer Thread kann es gerade geholt haben
 * und auf seine Sperre warten, und Programme haben Dateien offen */
static void lose(struct volume *v)      /* unter disk_lock */
{
    v->since = hal_clock();
    v->old = lost;
    lost = v;
}

/* Hat noch jemand etwas von v? Sonst das Geraet loslassen */
static void let_go(struct volume *v)
{
    struct blkdev *b = v->dev;
    if (vnode_open(v))
        return;
    if (v->fs && v->priv)
        v->fs->unmount(v);
    if (cache_forget(v))                /* liest noch */
        return;
    if (v->meta)
        vnode_put(v->meta);
    v->meta = 0;
    if (vnode_left(v))
        return;
    v->dev = &nodev;
    v->since = hal_clock();
    if (!--b->vols && b->release && blk_nr(b) == ~0UL)
        b->release(b);
}

static void tidy(void)                  /* unter disk_lock */
{
    struct volume **p = &lost, *v;
    while ((v = *p) != 0) {
        mutex_lock(&v->lock);
        if (v->dev != &nodev)
            let_go(v);
        mutex_unlock(&v->lock);
        if (v->dev == &nodev && hal_clock() - v->since > hal_ms(60000)) {
            *p = v->old;
            kfree(v);
        } else
            p = &v->old;
    }
}

void blk_tidy(void)
{
    if (!lost)
        return;
    mutex_lock(&disk_lock);
    tidy();
    mutex_unlock(&disk_lock);
}

void blk_hold(struct blkdev *b, int d)
{
    mutex_lock(&disk_lock);
    b->vols = (uint16_t)(b->vols + d);
    if (!b->vols && b->release && b->changed && b->kind)
        b->release(b);
    mutex_unlock(&disk_lock);
}

void blk_pending(int d)
{
    uint32_t f = hal_irq_save();
    pending += d;
    hal_irq_restore(f);
}

void blk_plug(struct blkdev *b, const char *what)
{
    uint32_t page = page_alloc(), i;
    struct work *w = hal_p2v(page);
    struct volume *v;
    int n = 0, k;

    mutex_lock(&disk_lock);
    if (!quiet && b->kind)
        kprintf("%s: %s\n", b->name, what);
    else if (!quiet)
        kprintf("%s: %s, %u MB%s\n", b->name, what,
                (unsigned)(b->sectors >> 11), b->ro ? ", nur lesbar" : "");
    if (b->kind) {
        v = removable(b);
        if (v && !quiet)
            show(v);
        goto raus;
    }
    for (i = 0; i < ndisk && disk[i]; i++)
        ;
    if (i == MAXDISK || page == NOPAGE)
        goto raus;
    disk[i] = b;
    geo[i] = 4;
    ndisk += i == ndisk;
    n = parts(b, w);
    for (k = 0; k < n; k++) {
        v = mount(b, &w->p[k]);
        if (v && !quiet)
            show(v);
    }
raus:
    mutex_unlock(&disk_lock);
    if (page != NOPAGE)
        page_free(page);
}

void blk_unplug(struct blkdev *b)
{
    struct volume *v;
    uint32_t i;

    mutex_lock(&disk_lock);
    b->vols++;                          /* bleibt, bis wir fertig sind */
    for (i = 0; i < 26; i++) {
        if (!(v = volumes[i]) || v->dev != b)
            continue;
        volumes[i] = 0;
        mutex_lock(&v->lock);
        if (!list_empty(&v->dirty) || !list_empty(&v->mdirty) ||
            !list_empty(&v->changed))
            cache_discard(v);           /* sagt es auch */
        v->failed = 1;
        v->locked = VL_GONE;
        mutex_unlock(&v->lock);
        lose(v);
    }
    dev_drop(b->dev);
    b->dev = 0;
    i = blk_nr(b);
    if (i < ndisk) {
        disk[i] = 0;
        if (whole[i])
            lose(whole[i]);
        whole[i] = 0;
        while (ndisk && !disk[ndisk - 1])
            ndisk--;
    }
    tidy();
    if (!--b->vols)
        b->release(b);
    mutex_unlock(&disk_lock);
}

/* Auf Wunsch abmelden. Erst wenn auf keiner Partition mehr etwas offen und alles
 * geschrieben ist, geht der erste Buchstabe weg; bei einem Fehler bleiben alle. Die
 * Platte selbst nimmt danach der Thread des Treibers mit blk_unplug heraus. */
int blk_eject(struct volume *v)
{
    struct blkdev *b;
    struct volume *w[26];
    uint32_t i, n = 0, k;
    int r = 0;

    mutex_lock(&disk_lock);
    for (i = 0; i < 26 && volumes[i] != v; i++)
        ;
    b = i < 26 ? v->dev : 0;
    if (!b || b->changed)
        r = NK_E_NOTFOUND;
    else if (!b->eject)
        r = NK_E_DENIED;
    for (i = 0; !r && i < 26; i++) {
        if (!volumes[i] || volumes[i]->dev != b)
            continue;
        w[n] = volumes[i];
        mutex_lock(&w[n]->lock);
        if (w[n]->locked == VL_LOCKED || vnode_open(w[n]))
            r = NK_E_BUSY;
        n++;
    }
    if (!r) {
        i = blk_nr(b);                  /* FDISK und der Festplatten-Manager */
        if (i < MAXDISK && whole[i] && vnode_open(whole[i]))
            r = NK_E_BUSY;
    }
    for (k = 0; !r && k < n; k++)
        if (!w[k]->locked && !w[k]->failed)     /* sonst ist nichts zu retten */
            r = w[k]->fs->commit(w[k]);
    for (k = 0; !r && k < n; k++)
        if (!w[k]->locked && !w[k]->failed)
            w[k]->fs->clean(w[k]);
    if (!r)
        b->flush(b);
    for (k = 0; k < n; k++) {
        if (!r) {
            volumes[w[k]->letter - 'A'] = 0;
            w[k]->failed = 1;
            w[k]->locked = VL_GONE;
        }
        mutex_unlock(&w[k]->lock);
        if (!r)
            lose(w[k]);
    }
    if (!r)
        b->eject(b);                    /* blk_unplug wartet auf disk_lock: b lebt noch */
    mutex_unlock(&disk_lock);
    return r;
}

/* Liegt AT-DOS darauf oder nur sein Kernel? */
static int has_system(struct volume *v)
{
    struct fsnode n;
    int r;
    mutex_lock(&v->lock);
    r = v->root ? v->fs->lookup(v->root, "CMD.EXE", 7, &n) : NK_E_NOTFOUND;
    mutex_unlock(&v->lock);
    return !r;
}

/* --- Start --------------------------------------------------------------- */

/* Das Laufwerk, von dem gestartet wurde, ist C:, gleich an welchem Controller
 * es haengt; die davor ruecken nach (wie vol_move der 6.x). 0 = nicht da */
static int boot_first(void)
{
    struct volume *v = 0;
    unsigned i, k;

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
        return 0;
    /* UEFI liest nur FAT: fuer HPFS und ext legt SETUP eine kleine EFI-
     * Partition an, darin nur Lader und Kernel. Das System liegt daneben. */
    if (v->ptype == GT_EFI && !has_system(v))
        for (k = 2; k < 26 && volumes[k]; k++)
            if (volumes[k]->dev == v->dev && volumes[k]->locked != VL_FREE &&
                has_system(volumes[k])) {
                v->fs->unmount(v);
                drop(v);
                for (; i < 25; i++)
                    volumes[i] = volumes[i + 1];
                volumes[25] = 0;
                i = k - (k > i);        /* seine Stelle nach dem Nachruecken */
                v = volumes[i];
                boot_serial = v->serial;
                break;
            }
    for (; i > 2; i--)
        volumes[i] = volumes[i - 1];
    volumes[2] = v;
    for (i = 2; i < 26; i++)
        if (volumes[i])
            volumes[i]->letter = (char)('A' + i);
    return 1;
}

/* Geometrie, mit der das BIOS die Platte sieht. Welche seiner Nummern zu
 * welcher Platte gehoert, sagt nur die Groesse (wie kernel/biosdisk.c). */
static void geometry(void)
{
    uint32_t i, k, used = 0;
    for (i = 0; i < ndisk; i++) {
        uint32_t best = 4;
        uint64_t min = ~0ULL;
        for (k = 0; k < 4; k++) {
            const struct boot_geo *g = &boot_geo[k];
            uint32_t cyl = (g->last_head + 1UL) * g->spt, cap = cyl * g->cyls;
            uint64_t rest = disk[i]->sectors - cap;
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

uint32_t blk_vols(const struct dev *d)
{
    uint32_t i, m = 0;
    mutex_lock(&disk_lock);
    for (i = 0; i < 26; i++)
        if (volumes[i] && volumes[i]->dev->dev == d)
            m |= 1UL << i;
    mutex_unlock(&disk_lock);
    return m;
}

int blk_info(uint32_t nr, struct nk_diskinfo *d)
{
    uint32_t i;
    if (nr >= ndisk)
        return NK_E_NOTFOUND;
    memset(d, 0, sizeof *d);
    if (!disk[nr]) {                    /* dahinter kommen noch welche */
        memcpy(d->name, nodev.name, sizeof d->name);
        return 0;
    }
    d->sectors_lo = (uint32_t)disk[nr]->sectors;
    d->sectors_hi = (uint32_t)(disk[nr]->sectors >> 32);
    memcpy(d->name, disk[nr]->name, sizeof d->name);
    d->flags = disk[nr]->ro ? NKDF_READONLY : 0;
    d->sector = (uint16_t)(512U << disk[nr]->ss);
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
    int r;

    vol_sync(0);                        /* gelesen wird am Cache vorbei */
    mutex_lock(&disk_lock);
    r = n >= ndisk || !disk[n] ? NK_E_NOTFOUND :
        flags & NKF_WRITE && disk[n]->ro ? NK_E_DENIED : 0;
    if (r) {
        mutex_unlock(&disk_lock);
        return r;
    }
    d = whole[n];
    if (!d && (d = kmalloc(sizeof *d)) != 0) {
        memset(d, 0, sizeof *d);
        d->dev = disk[n];
        d->meta = vnode_get(d, &meta);
        if (d->meta) {
            whole[n] = d;               /* bleibt, solange es b gibt */
            d->dev->vols++;
        } else {
            kfree(d);
            d = 0;
        }
    }
    if (!d)
        r = NK_E_NOMEM;
    else if (flags & NKF_WRITE && d->locked == VL_LOCKED)
        r = NK_E_BUSY;
    if (!r) {
        if (flags & NKF_WRITE) {
            d->locked = VL_LOCKED;      /* bis file_close */
            d->dev->quiet++;
        }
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
    n = parts(b, w);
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
            v->gpt = p->gpt;
            v->heads = p->heads;
            v->spt = p->spt;
            p->type = 0;                /* hat schon einen Buchstaben */
        } else {
            r = v->locked == VL_LOCKED || vnode_open(v) ? NK_E_BUSY
                                                         : vol_remove(v);
            if (!r) {
                volumes[i] = 0;
                lose(v);
            }
        }
        mutex_unlock(&v->lock);
    }
    for (k = 0; !r && k < n; k++)
        if (w->p[k].type)
            mount(b, &w->p[k]);
    tidy();
    mutex_unlock(&disk_lock);
    page_free(page);
    return r;
}

/* Was kein Geraet gefunden hat, gibt seinen Speicher her */
static void pci_drivers(int used)
{
    extern char __ahci_start[], __nvme_start[], __virtio_start[],
        __scsi_start[], __x54x_start[], __ncr_start[], __aic_start[], __net_start[], __usb_start[],
        __tul_start[], __pcn_start[], __rhi_start[], __epi_start[], __dpm_start[], __e1k_start[], __vmx_start[], __ne2k_start[], __el3_start[], __wd_start[], __el2_start[],
        __uhci_start[], __ohci_start[], __ehci_start[], __xhci_start[],
        __xhci_end[], __disp_start[],
        __snd_start[], __sb_start[], __isa_start[], __ac97_start[], __es_start[], __hda_start[], __cd_start[], __cd_end[];
    static const struct { int bit; const char *lo, *hi; } grp[] = {
        { PU_AHCI, __ahci_start, __nvme_start },
        { PU_NVME, __nvme_start, __virtio_start },
        { PU_VIRTIO, __virtio_start, __scsi_start },
        { PU_SCSI, __scsi_start, __x54x_start },
        { PU_X54X, __x54x_start, __ncr_start },
        { PU_NCR, __ncr_start, __aic_start },
        { PU_AIC, __aic_start, __net_start },
        { PU_NET, __net_start, __tul_start },
        { PU_TUL, __tul_start, __pcn_start },
        { PU_PCN, __pcn_start, __rhi_start },
        { PU_RHI, __rhi_start, __epi_start },
        { PU_EPI, __epi_start, __dpm_start },
        { PU_DPM, __dpm_start, __e1k_start },
        { PU_E1K, __e1k_start, __vmx_start },
        { PU_VMX, __vmx_start, __ne2k_start },
        { PU_NE, __ne2k_start, __el3_start },
        { PU_EL3, __el3_start, __wd_start },
        { PU_WD, __wd_start, __el2_start },
        { PU_EL2, __el2_start, __usb_start },
        { PU_USB, __usb_start, __uhci_start },
        { PU_UHCI, __uhci_start, __ohci_start },
        { PU_OHCI, __ohci_start, __ehci_start },
        { PU_EHCI, __ehci_start, __xhci_start },
        { PU_XHCI, __xhci_start, __xhci_end },
        { PU_DISP, __disp_start, __snd_start },
        { PU_SND, __snd_start, __sb_start },
        { PU_SB, __sb_start, __isa_start },
        { PU_ISND, __isa_start, __ac97_start },
        { PU_AC97, __ac97_start, __es_start },
        { PU_ES, __es_start, __hda_start },
        { PU_HDA, __hda_start, __cd_start },
        { PU_CD, __cd_start, __cd_end },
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
    uint64_t end;

    mutex_lock(&disk_lock);             /* USB meldet erst danach an */
    floppy_init();
    ide_init();
    used = pci_init();
    if (aha_init())
        used |= PU_SCSI | PU_X54X;
    if (aic_eisa())
        used |= PU_SCSI | PU_AIC;
    if (!(used & PU_NET)) {             /* ISA-Netzkarte: die erste gilt */
        if (wd_isa())                   /* erst die, die nur gelesen werden */
            used |= PU_NET | PU_WD;
        else if (el2_isa())
            used |= PU_NET | PU_EL2;
        else if (el3_isa())
            used |= PU_NET | PU_EL3;
        else if (ne_isa())
            used |= PU_NET | PU_NE;
    }
    isa_ports();
    if (disp_init())
        used |= PU_DISP;
    if (!snd_there)                     /* keine gefunden oder keine, die geht */
        used &= ~(PU_SND | PU_AC97 | PU_ES | PU_HDA);
    i = sb_init(!(used & PU_X54X));
    if (i)
        used |= PU_SND | PU_SB | (i == 2 ? PU_ISND : 0);
    for (i = 0; i < nrem; i++)
        if (rem[i]->kind == BK_CD)
            used |= PU_CD;
    if (used & PU_USB)                  /* da kann noch eins kommen */
        used |= PU_CD;
    pci_drivers(used);
    if (used & PU_USB)
        usb_start();
    geometry();
    page = page_alloc();
    if (page == NOPAGE)
        panic("Kein Speicher für die Laufwerke");
    w = hal_p2v(page);
    for (log = 0; log < 2; log++)
        for (i = 0; i < ndisk; i++)
            for (n = scan(disk[i], w, 0, log), k = 0; k < n; k++)
                mount(disk[i], &w->p[k]);
    page_free(page);
    if (!(used & PU_USB))               /* sonst kommt vielleicht ein Stick */
        fs_tidy(boot_cd || ((ndisk > 1 || volumes[3]) &&
                            pmem_total_pages() >= FMT_PAGES));
    for (i = 0; i < nrem; i++)
        removable(rem[i]);
    n = boot_first();
    for (i = 0; i < 26; i++)
        if (volumes[i])
            show(volumes[i]);
    /* Tastatur und Sticks kurz abwarten, damit F5 und AUTOEXEC.CMD sie haben.
     * Ist das Startlaufwerk nicht dabei, ist es vielleicht einer: dann laenger */
    log = !n && boot_serial;
    end = hal_clock() + hal_ms(log ? 15000 : 2000);
    while (pending && hal_clock() < end) {
        mutex_unlock(&disk_lock);
        thread_sleep(10);
        mutex_lock(&disk_lock);
        if (log && boot_first()) {      /* die uebrigen Sticks noch kurz */
            kprintf("Gestartet von %s, das ist C:\n", volumes[2]->dev->name);
            log = 0;
            end = hal_clock() + hal_ms(2000);
        }
    }
    mutex_unlock(&disk_lock);
}
