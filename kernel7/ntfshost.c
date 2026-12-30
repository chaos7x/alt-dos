/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Dateisystem auf dem Baurechner (Pruefprogramm fuer ntfstest.py, ntfsw.py)
 *
 *   ntfshost ABBILD              alles lesen: Art, Groesse, CRC-32, Zeit und Pfad
 *   ntfshost ABBILD -t           dasselbe ohne Liste, nur Tempo und Zugriffe
 *   ntfshost ABBILD -x [n [s [p]]] < AUFTRAEGE
 *                                aendern; nach n geschriebenen Sektoren (0 = nie) faellt der
 *                                Strom aus: von dem, was seit dem letzten flush kam, bleibt
 *                                eine zufaellige Auswahl (s); p = Seiten Speicher
 *
 * uebersetzt cache.c, file.c, fs.c, utf.c und ntfs.c (mit -DHOST_EXT ext.c, -DHOST_HPFS hpfs.c), wie sie im Kernel stehen; nur
 * Speicher, Sperren und Platte sind nachgemacht. Mit ASan gebaut, prueft es auch
 * beschaedigte Laufwerke: es darf Fehler melden, aber nicht danebengreifen.
 *
 * Auftraege, eine je Zeile, Felder mit Tab: W pfad stelle laenge zahl | T pfad groesse |
 * M pfad | C pfad | D pfad | R alt neu | H pfad attribute zeit | L name | S (sichern) |
 * U (aushaengen und wieder ein) | G pfad (nur oeffnen). Byte i einer Datei ist, zuletzt
 * mit zahl geschrieben, (i * 9E3779B1h + zahl * 85EBCA6Bh) >> 24. */
#include "proc.h"
#include "fs.h"
extern int printf(const char *, ...);
extern int fflush(void *);
extern int open64(const char *, int, ...);
extern long pread64(int, void *, unsigned long, long long);
extern long pwrite64(int, const void *, unsigned long, long long);
extern long read(int, void *, unsigned long);
extern long long lseek64(int, long long, int);
extern void *mmap64(void *, size_t, int, int, int, long long);
extern void *malloc(size_t);
extern void *calloc(size_t, size_t);
extern void *aligned_alloc(size_t, size_t);
extern void free(void *);
extern void exit(int);

static uint32_t reads, sectors, writes, flushes, limit, zufall, tab[256];
static uint8_t *disk, *neu;             /* Abbild; Bit je Sektor: geaendert */
static uint32_t nsec;
static int fd;
struct alt { struct alt *next; uint32_t lba; uint8_t d[512]; } *seit;

static uint32_t rnd(void) { return zufall = zufall * 1664525 + 1013904223; }

static void ende(int rc)
{
    uint32_t i;
    for (i = 0; i < nsec; i++)
        if (neu[i >> 3] >> (i & 7) & 1)
            pwrite64(fd, disk + (long)i * 512, 512, (long long)i * 512);
    printf("E %u Zugriffe, %u Sektoren gelesen, %u geschrieben, %u flush\n", (unsigned)reads,
           (unsigned)sectors, (unsigned)writes, (unsigned)flushes);
    fflush(0);
    exit(rc);
}

static void strom_weg(void)
{
    static uint8_t *fest;
    struct alt *a;
    uint32_t art = rnd() >> 16 & 3;
    fest = calloc(nsec / 8 + 1, 1);
    for (a = seit; a; a = a->next) {    /* juengste zuerst; art 0: alles kam an, 1: nichts */
#ifdef HOST_EXT
        /* Superblock von ext4: Merkmale und Pruefsumme stehen in zwei Sektoren. Auch Linux
         * verlaesst sich darauf, dass ein Schreibbefehl darueber ganz ankommt */
        if (a->lba == 2 || a->lba == 3) {
            if (a->lba == 3 && !(fest[0] & 12) && (art == 0 || (art > 1 && rnd() >> 20 & 1)))
                fest[0] |= 12;
            if (!(fest[0] & 12))
                memcpy(disk + (long)a->lba * 512, a->d, 512);
            continue;
        }
#endif
        if (fest[a->lba >> 3] >> (a->lba & 7) & 1)
            continue;
        if (art == 0 || (art > 1 && rnd() >> 20 & 1))
            fest[a->lba >> 3] |= (uint8_t)(1 << (a->lba & 7));
        else
            memcpy(disk + (long)a->lba * 512, a->d, 512);
    }
    printf("AUS\n");
    ende(3);
}

static int dev_read(struct blkdev *b, uint64_t lba, uint32_t n, void *const *pg, uint32_t sec)
{
    uint32_t i;
    reads++;
    sectors += n;
    if (lba + n > b->sectors)
        return NK_E_IO;
    for (i = 0; i < n; i++) {
        char *z = (char *)pg[(sec + i) >> 3] + ((sec + i) & 7) * 512;
        if (disk)
            memcpy(z, disk + (long)(lba + i) * 512, 512);
        else if (pread64(fd, z, 512, (long long)(lba + i) * 512) != 512)
            return NK_E_IO;
    }
    return 0;
}

static int dev_write(struct blkdev *b, uint64_t lba, uint32_t n, void *const *pg, uint32_t sec)
{
    uint32_t i;
    if (lba + n > b->sectors) {
        printf("FEHLER Schreiben hinter dem Ende\n");
        return NK_E_IO;
    }
    for (i = 0; i < n; i++) {
        uint32_t s = (uint32_t)lba + i;
        if (!disk) {                    /* zu gross fuer 32 Bit: gleich ins Abbild */
            pwrite64(fd, (char *)pg[(sec + i) >> 3] + ((sec + i) & 7) * 512, 512, (long long)s * 512);
            writes++;
            continue;
        }
        if (limit) {
            struct alt *a = malloc(sizeof *a);
            a->lba = s;
            memcpy(a->d, disk + (long)s * 512, 512);
            a->next = seit;
            seit = a;
        }
        neu[s >> 3] |= (uint8_t)(1 << (s & 7));
        memcpy(disk + (long)s * 512, (char *)pg[(sec + i) >> 3] + ((sec + i) & 7) * 512, 512);
        writes++;
#ifdef HOST_EXT
        if (s == 2)
            continue;
#endif
        if (limit && writes >= limit)
            strom_weg();
    }
    return 0;
}

static int dev_flush(struct blkdev *b)
{
    (void)b;
    flushes++;
    while (seit) {
        struct alt *a = seit;
        seit = a->next;
        free(a);
    }
    return 0;
}

/* --- der Rest des Kernels --- */

static uint32_t total = 256, inuse;
static struct process proc;
static struct thread thr = { .proc = &proc };
struct thread *current = &thr;
struct volume *volumes[26];
static struct volume vol;
void (*blk_bye)(void);
char __ext_start[1], __hpfs_start[1], __exfat_start[1], __ntfs_start[1], __ntfs_end[1], __ext_end[1];
#ifdef HOST_EXT                         /* dasselbe mit ext.c */
const struct fs_ops ntfs_ops, hpfs_ops, exfat_ops;
#elif defined HOST_HPFS
const struct fs_ops ntfs_ops, ext_ops, exfat_ops;
#else
const struct fs_ops ext_ops, hpfs_ops, exfat_ops;
#endif
static int roh(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{ return dev_read(vn->vol->dev, idx << 3, n << 3, pg, 0); }
static int kein(struct volume *v) { (void)v; return NK_E_FORMAT; }
const struct fs_ops fat_ops = { .name = "FAT", .mount = kein, .read = roh };

void *kmalloc(size_t n) { return n > 2032 ? 0 : malloc(n); }
void kfree(void *p) { free(p); }
void *kcache_alloc(struct kcache *c) { return malloc(c->size); }
uint32_t page_alloc(void)
{
    uint32_t p;
    while (inuse >= total)
        if (!cache_reclaim())
            return NOPAGE;
    inuse++;
    p = (uint32_t)aligned_alloc(4096, 4096);
    memset((void *)p, 0xA5, 4096);
    return p;
}
void page_free(uint32_t p) { inuse--; free((void *)p); }
uint32_t pmem_free_pages(void) { return total - inuse; }
uint32_t pmem_total_pages(void) { return total; }
void *hal_p2v(uint32_t p) { return (void *)p; }
uint32_t hal_v2p(const void *p) { return (uint32_t)p; }
uint64_t hal_clock(void) { return 0; }
uint32_t hal_rtc_time(void) { return 1924992000UL; }    /* 2031 */
void hal_rtc_set(uint32_t t) { (void)t; }
void hal_reboot(void) { exit(9); }
void hal_poweroff(void) { }
void cons_gfx_end(void) { }
int mutex_lock(struct mutex *m) { (void)m; return 0; }
void mutex_unlock(struct mutex *m) { (void)m; }
int wait_one(struct waitobj *o, uint32_t ms) { (void)o; (void)ms; return 0; }
void event_set(struct waitobj *o) { (void)o; }
void event_reset(struct waitobj *o) { (void)o; }
void thread_sleep(uint32_t ms) { (void)ms; }
struct thread *thread_create(void (*fn)(void *), void *a, int p, const char *n)
{ (void)fn; (void)a; (void)p; (void)n; return &thr; }
void kobj_put(struct kobj *k) { (void)k; }
void ufs_reap(void) { }
void hal_free_image(const void *a, const void *b) { (void)a; (void)b; }
int blk_open(const char *n, uint32_t l, uint32_t f, struct vnode **o)
{ (void)n; (void)l; (void)f; (void)o; return NK_E_ARG; }
int copy_in(void *d, uint32_t u, uint32_t n) { memcpy(d, (void *)u, n); return 0; }
int copy_out(uint32_t u, const void *s, uint32_t n) { memcpy((void *)u, s, n); return 0; }
void panic(const char *fmt, ...) { printf("PANIK %s\n", fmt); exit(9); }
extern int vprintf(const char *, __builtin_va_list);
void kprintf(const char *fmt, ...)
{
    __builtin_va_list a;
    __builtin_va_start(a, fmt);
    printf("K ");
    vprintf(fmt, a);
    __builtin_va_end(a);
}
void *memcpy(void *d, const void *s, size_t n) { return __builtin___memmove_chk(d, s, n, n); }

/* --- lesen --- */

static int quiet_run;
static uint32_t entries, budget = 200000;

static uint32_t sum(struct vnode *vn, int *r)
{
    struct cpage *p;
    uint32_t c = ~0U, i, k, n = vn->n.size ? ((vn->n.size - 1) >> 12) + 1 : 0, o;
    const uint8_t *b;
    for (o = 0; o < n && budget; o++) {
        budget--;
        *r = cache_get(vn, o, &p);
        if (*r)
            return 0;
        b = hal_p2v(p->phys);
        k = vn->n.size - (o << 12) < 4096 ? vn->n.size - (o << 12) : 4096;
        for (i = 0; !quiet_run && i < k; i++)
            c = tab[(c ^ b[i]) & 255] ^ c >> 8;
        for (; k < 4096; k++)
            if (b[k])
                *r = -99;               /* hinter dem Ende keine Nullen */
        cache_put(p);
    }
    return ~c;
}

static void walk(struct vnode *dir, char *path, uint32_t l, int depth)
{
    uint32_t pos = 0, k;
    struct fsnode a, b;
    const struct fs_ops *fs = vol.fs;
    int r;
    while (!(r = fs->readdir(dir, &pos, &a, path + l)) && budget) {
        struct vnode *vn;
        budget--;
        entries++;
        k = strlen(path + l);
        r = fs->lookup(dir, path + l, k, &b);
        if (r) {
            printf("FEHLER %d %s\n", r, path);
            continue;
        }
        vn = vnode_get(dir->vol, &b);
        if (b.attr & NKA_DIR) {
            printf("D %x %u %s\n", (unsigned)b.attr, (unsigned)b.mtime, path);
            if (depth < 12 && l + k < 2000) {
                path[l + k] = '/';
                walk(vn, path, l + k + 1, depth + 1);
                path[l + k] = 0;
            }
        } else {
            r = fs->open ? fs->open(vn, 0) : 0;
            k = r ? 0 : sum(vn, &r);
            if (r)
                printf("FEHLER %d %s\n", r, path);
            else {
                if (a.size != b.size && !(b.attr & NKA_SYSTEM))
                    printf("GROESSE %u statt %u %s\n", (unsigned)a.size, (unsigned)b.size, path);
                printf("F %u %08x %u %x %s\n", (unsigned)b.size, (unsigned)k, (unsigned)b.mtime,
                       (unsigned)b.attr, path);
            }
        }
        vnode_put(vn);
    }
    if (r != NK_E_NOTFOUND && budget) {
        path[l] = 0;
        printf("FEHLER %d Verzeichnis %s\n", r, path);
    }
}

/* --- aendern --- */

static uint32_t num(char **p)
{
    uint32_t n = 0;
    while (**p >= '0' && **p <= '9')
        n = n * 10 + (uint32_t)(*(*p)++ - '0');
    if (**p == '\t')
        ++*p;
    return n;
}
static char *feld(char **p, uint32_t *n)
{
    char *s = *p;
    while (**p && **p != '\t')
        ++*p;
    *n = (uint32_t)(*p - s);
    if (**p)
        *(*p)++ = 0;
    return s;
}

static int tun(char *z)
{
    static uint8_t b[1 << 20];
    struct vnode *vn;
    char art = *z, *p, *q;
    uint32_t n, m, at, len, seed, i, k;
    int r;

    z += 2;
    if (art == 'S')
        return vol_sync(&vol);
    if (art == 'U') {
        r = vol_sync(&vol);
        if (!r && vnode_open(&vol))
            return NK_E_BUSY;
        if (r)
            return r;
        vol.fs->clean(&vol);
        vol.fs->unmount(&vol);
        if (cache_forget(&vol))
            return NK_E_BUSY;
        return fs_mount(&vol);
    }
    if (art == 'L') {
        r = vol.fs->prepare(&vol);
        return r ? r : vol.fs->label(&vol, z);
    }
    p = feld(&z, &n);
    switch (art) {
    case 'D':
        return path_remove(p, n);
    case 'R':
        q = feld(&z, &m);
        return path_rename(p, n, q, m, 1);
    case 'M':
        r = path_open(p, n, NKF_CREATE | NKF_EXCL | NKF_DIR, &vn);
        break;
    case 'G':
    case 'H':
        r = path_open(p, n, 0, &vn);
        if (!r && art == 'H') {
            vn->n.attr = (vn->n.attr & NKA_DIR) | num(&z);
            vn->n.mtime = num(&z);
            vnode_changed(vn);
        }
        break;
    default:
        r = path_open(p, n, NKF_WRITE | NKF_CREATE, &vn);
    }
    if (r)
        return r;
    if (art == 'T')
        r = file_resize(vn, num(&z));
    if (art == 'W') {
        at = num(&z);
        len = num(&z);
        seed = num(&z) * 0x85EBCA6BUL;
        while (!r && len) {
            k = len < sizeof b ? len : sizeof b;
            for (i = 0; i < k; i++)
                b[i] = (uint8_t)(((at + i) * 0x9E3779B1UL + seed) >> 24);
            r = file_write(vn, (uint32_t)b, k, &at, 0);
            r = r == (int)k ? 0 : r < 0 ? r : NK_E_FULL;
            len -= k;
        }
    }
    file_close(vn, art == 'M' || art == 'G' || art == 'H' ? 0 : NKF_WRITE);
    return r;
}

static void auftraege(void)
{
    static char b[65536];
    uint32_t n = 0, nr = 0;
    long k;
    char *p, *e;
    while ((k = read(0, b + n, sizeof b - 1 - n)) > 0) {
        n += (uint32_t)k;
        b[n] = 0;
        for (p = b;; p = e + 1) {
            int r;
            for (e = p; *e && *e != '\n'; e++)
                ;
            if (!*e)
                break;
            *e = 0;
            nr++;
            r = tun(p);
            printf("%u %d\n", (unsigned)nr, r);
            fflush(0);
        }
        n = (uint32_t)(b + n - p);
        memmove(b, p, n);
    }
}

int main(int c, char **a)
{
    static struct blkdev d;
    static const struct fsnode meta = { .id = ID_META };
    static char path[4096];
    uint32_t i, k, f;
    int r, x = c > 2 && a[2][1] == 'x';
    for (i = 0; i < 256; i++) {
        for (f = i, k = 0; k < 8; k++)
            f = f & 1 ? f >> 1 ^ 0xEDB88320UL : f >> 1;
        tab[i] = f;
    }
    fd = open64(a[1], x ? 2 : 0);
    quiet_run = c > 2 && !x;
    nsec = (uint32_t)(lseek64(fd, 0, 2) >> 9);
    disk = nsec < 3UL << 21 ? mmap64(0, nsec * 512, 3, 2, fd, 0) : 0;
    if (disk == (void *)-1)
        disk = 0;
    neu = calloc(nsec / 8 + 1, 1);
    d.sectors = nsec;
    d.read = dev_read;
    d.write = dev_write;
    d.flush = dev_flush;
    vol.dev = &d;
    vol.sectors = nsec;
    vol.letter = 'C';
    list_init(&vol.dirty);
    list_init(&vol.mdirty);
    list_init(&vol.changed);
    vol.meta = vnode_get(&vol, &meta);
    volumes[2] = &vol;
    if (c > 5) {
        char *p = a[5];
        total = num(&p);
    }
    file_init();
    d.ro = !x;                          /* beim Lesen nicht nachspielen */
    r = fs_mount(&vol);
    if (r) {
        printf("MOUNT %d\n", r);
        return 0;
    }
    if (x) {
        char *p = c > 3 ? a[3] : "0";
        limit = num(&p);
        p = c > 4 ? a[4] : "1";
        zufall = num(&p);
        writes = 0;
        auftraege();
        r = tun((char[]){ "U\0" });
        printf("ENDE %d %u Seiten\n", r, (unsigned)inuse);
        ende(0);
    }
    r = vol.fs->space(&vol, &f);
    printf("V %s %s %u KB, frei %d %u ro%d\n", vol.type, vol.label, (unsigned)vol.total_kb, r, (unsigned)f,
           vol.ro);
    walk(vol.root, path, 0, 0);
    printf("E %u Eintraege, %u Zugriffe, %u Sektoren\n", (unsigned)entries, (unsigned)reads,
           (unsigned)sectors);
    vol.fs->unmount(&vol);
    return 0;
}
