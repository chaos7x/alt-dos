/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - NTFS auf dem Baurechner lesen (Pruefprogramm fuer ntfstest.py)
 *
 *   ntfshost abbild [-t]
 *
 * uebersetzt ntfs.c, wie es im Kernel steht, und nennt je Eintrag Art, Groesse,
 * CRC-32, Zeit und Pfad; -t: nur Tempo und Zugriffe. Mit ASan gebaut, prueft es
 * auch beschaedigte Laufwerke: es darf Fehler melden, aber nicht danebengreifen. */
#include "ntfs.c"
extern int printf(const char *, ...);
extern int open64(const char *, int, ...);
extern long pread64(int, void *, unsigned long, long long);
extern long long lseek64(int, long long, int);
extern void *malloc(size_t);
extern void *aligned_alloc(size_t, size_t);
extern void free(void *);
extern void exit(int);

static int fd;
static uint32_t reads, sectors, tab[256];
/* Cache fuer die Verwaltung: wenige Seiten, damit Zeiger schnell ungueltig werden */
#define NC 6
static struct cpage slot[NC];
static uint8_t *mem[NC];
static unsigned hand;

static int dev_read(struct blkdev *b, uint64_t lba, uint32_t n, void *const *pg, uint32_t sec)
{
    uint32_t i;
    reads++;
    sectors += n;
    if (lba + n > b->sectors)
        return NK_E_IO;
    for (i = 0; i < n; i++)
        if (pread64(fd, (char *)pg[(sec + i) >> 3] + ((sec + i) & 7) * 512, 512,
                  (long long)(lba + i) * 512) != 512)
            return NK_E_IO;
    return 0;
}

const uint8_t *fs_sector(struct volume *v, struct metapos *m, uint32_t s)
{
    unsigned i;
    void *pg;
    if (s >= v->sectors) {
        m->err = NK_E_IO;
        return 0;
    }
    for (i = 0; i < NC; i++)
        if (mem[i] && slot[i].idx == s >> 3)
            return mem[i] + (s & 7) * 512;
    i = hand++ % NC;
    free(mem[i]);
    pg = mem[i] = aligned_alloc(4096, 4096);
    slot[i].idx = s >> 3;
    memset(pg, 0, 4096);
    dev_read(v->dev, s & ~7UL, v->sectors - (s & ~7UL) < 8 ? v->sectors - (s & ~7UL) : 8, &pg, 0);
    return mem[i] + (s & 7) * 512;
}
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
void cache_put(struct cpage *p) { (void)p; }
void *kmalloc(size_t n) { return n > 2032 ? 0 : malloc(n); }
void kfree(void *p) { free(p); }
uint32_t page_alloc(void) { return (uint32_t)aligned_alloc(4096, 4096); }
void page_free(uint32_t p) { free((void *)p); }
void *hal_p2v(uint32_t p) { return (void *)p; }
uint32_t hal_v2p(const void *p) { return (uint32_t)p; }
uint32_t local_time(uint32_t u) { return u; }
struct vnode *vnode_get(struct volume *v, const struct fsnode *n)
{
    struct vnode *vn = malloc(sizeof *vn);
    memset(vn, 0, sizeof *vn);
    vn->vol = v;
    vn->n = *n;
    return vn;
}
void vnode_put(struct vnode *vn) { free(vn); }

static int quiet_run;
static uint32_t entries, budget = 200000;

static uint32_t sum(struct vnode *vn, int *r)
{
    static uint8_t *b;
    void *pg[8];
    uint32_t c = ~0U, o, i, k, n = (vn->n.size + 4095) >> 12;
    if (!b)
        b = aligned_alloc(4096, 8 * 4096);
    for (k = 0; k < 8; k++)
        pg[k] = b + k * 4096;
    for (o = 0; o < n && budget; o += k) {
        k = n - o > 8 ? 8 : n - o;
        budget -= budget > k ? k : budget;
        memset(b, 0xDB, 8 * 4096);
        *r = ntfs_read(vn, o, k, pg);
        if (*r)
            return 0;
        for (i = 0; !quiet_run && i < k << 12 && (o << 12) + i < vn->n.size; i++)
            c = tab[(c ^ b[i]) & 255] ^ c >> 8;
        if (o + k == n && vn->n.size & 4095 && b[(k << 12) - 1])
            *r = -99;                   /* hinter dem Ende keine Nullen */
    }
    return ~c;
}

static void walk(struct vnode *dir, char *path, uint32_t l, int depth)
{
    uint32_t pos = 0, k;
    struct fsnode a, b;
    int r;
    while (!(r = ntfs_readdir(dir, &pos, &a, path + l)) && budget) {
        budget--;
        entries++;
        for (k = 0; path[l + k]; k++)
            ;
        r = ntfs_lookup(dir, path + l, k, &b);
        if (r) {
            printf("FEHLER %d %s\n", r, path);
            continue;
        }
        if (b.attr & NKA_DIR) {
            printf("D %x %u %s\n", (unsigned)b.attr, (unsigned)b.mtime, path);
            if (depth < 12 && l + k < 2000) {
                struct vnode *vn = vnode_get(dir->vol, &b);
                path[l + k] = '/';
                walk(vn, path, l + k + 1, depth + 1);
                path[l + k] = 0;
                vnode_put(vn);
            }
        } else {
            struct vnode *vn = vnode_get(dir->vol, &b);
            r = ntfs_open(vn, 0);
            k = r ? 0 : sum(vn, &r);
            if (r)
                printf("FEHLER %d %s\n", r, path);
            else
                printf("F %u %08x %u %x %s\n", (unsigned)b.size, (unsigned)k, (unsigned)b.mtime,
                       (unsigned)b.attr, path);
            vnode_put(vn);
        }
    }
    if (r != NK_E_NOTFOUND && budget) {
        path[l] = 0;
        printf("FEHLER %d Verzeichnis %s\n", r, path);
    }
}

int main(int c, char **a)
{
    static struct blkdev d;
    static struct volume v;
    static char path[4096];
    uint32_t i, k, f;
    int r;
    for (i = 0; i < 256; i++) {
        for (f = i, k = 0; k < 8; k++)
            f = f & 1 ? f >> 1 ^ 0xEDB88320UL : f >> 1;
        tab[i] = f;
    }
    fd = open64(a[1], 0);
    quiet_run = c > 2;
    d.sectors = (uint64_t)lseek64(fd, 0, 2) >> 9;
    d.read = dev_read;
    v.dev = &d;
    v.sectors = (uint32_t)d.sectors;
    r = ntfs_mount(&v);
    if (r) {
        printf("MOUNT %d\n", r);
        return 0;
    }
    r = ntfs_space(&v, &f);
    printf("V %s %s %u KB, frei %d %u\n", v.type, v.label, (unsigned)v.total_kb, r, (unsigned)f);
    walk(v.root, path, 0, 0);
    printf("E %u Eintraege, %u Zugriffe, %u Sektoren, $MFT in %u Stuecken\n", (unsigned)entries,
           (unsigned)reads, (unsigned)sectors, (unsigned)NT(&v)->nmft);
    ntfs_unmount(&v);
    return 0;
}
