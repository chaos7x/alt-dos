/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Laufwerke umwandeln: was die Dateisysteme des Kernels sonst vom Kernel
 * bekommen. Es gibt nur einen Thread, Sperren und Interrupts fallen weg. */
#include "proc.h"
#include "fs.h"
#include "cvt.h"
#include "chk.h"

struct volume *volumes[26];
struct thread *current;
void (*blk_bye)(void);
char __ext_start[1], __hpfs_start[1], __exfat_start[1], __ntfs_start[1], __ntfs_end[1], __ext_end[1];
const struct fs_ops exfat_ops;          /* exFAT gibt es hier nicht: kind() -> mount */
static uint32_t total, clock0;
uint32_t kern_inuse;

void kern_start(const struct job *j)
{
    total = j->pages;
    clock0 = j->time;
}

#if __STDC_HOSTED__
extern void *malloc(size_t);
extern void *aligned_alloc(size_t, size_t);
extern void free(void *);
void *kmalloc(size_t n) { return n > 2032 ? 0 : malloc(n); }
void kfree(void *p) { free(p); }
static void *page_mem(void) { return aligned_alloc(4096, 4096); }
static void page_back(void *p) { free(p); }
#else
/* Seiten aus Stuecken zu 256 KB; Kleines: Groessen als Zweierpotenz, 8 Byte Kopf */
static void *pages, *small[7];          /* 32 bis 2048 */
static void *page_mem(void)
{
    void **p = pages;
    uint32_t i;
    if (!p) {
        char *c = chk_mem(64 * 4096);
        if (!c)
            return 0;
        for (i = 0; i < 64; i++, c += 4096) {
            *(void **)c = pages;
            pages = c;
        }
        p = pages;
    }
    pages = *p;
    return p;
}
static void page_back(void *p)
{
    *(void **)p = pages;
    pages = p;
}
void *kmalloc(size_t n)
{
    uint32_t k = 0, i;
    uint32_t *p;
    if (n > 2032)
        return 0;
    while ((32UL << k) < n + 8)
        k++;
    if (!small[k]) {
        char *c = page_mem();
        if (!c)
            return 0;
        for (i = 0; i < 4096; i += 32UL << k) {
            *(void **)(c + i) = small[k];
            small[k] = c + i;
        }
    }
    p = small[k];
    small[k] = *(void **)p;
    *p = k;
    return p + 2;
}
void kfree(void *q)
{
    uint32_t *p = q, k;
    if (!p)
        return;
    p -= 2;
    k = *p;
    *(void **)p = small[k];
    small[k] = p;
}
#endif
void *kcache_alloc(struct kcache *c) { return kmalloc(c->size); }

uint32_t page_alloc(void)
{
    void *p;
    while (kern_inuse >= total)
        if (!cache_reclaim())
            return NOPAGE;
    p = page_mem();
    if (!p)
        return NOPAGE;
    kern_inuse++;
    return (uint32_t)p;
}
void page_free(uint32_t p)
{
    kern_inuse--;
    page_back((void *)p);
}
uint32_t pmem_free_pages(void) { return total - kern_inuse; }
uint32_t pmem_total_pages(void) { return total; }
void *hal_p2v(uint32_t p) { return (void *)p; }
uint32_t hal_v2p(const void *p) { return (uint32_t)p; }
uint64_t hal_clock(void) { return 0; }
int  mutex_lock(struct mutex *m) { (void)m; return 0; }
void mutex_unlock(struct mutex *m) { (void)m; }
int  wait_one(struct waitobj *o, uint32_t ms) { (void)o; (void)ms; return 0; }
void hal_free_image(const void *a, const void *b) { (void)a; (void)b; }
void vol_wake(struct volume *v) { (void)v; }
uint32_t now(void) { return clock0; }
/* Meldungen der Dateisysteme gibt es hier nicht: was schiefgeht, sagt conv.c */
void kprintf(const char *fmt, ...) { (void)fmt; }
