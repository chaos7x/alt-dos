/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Laufwerke umwandeln auf dem Baurechner, fuer convtest.py
 *
 *   convhost ABBILD ART [-noea] [-v] [-stop=n[,s]] [-hidden=n]
 *       ART: FAT, FAT12, FAT16, FAT32, NTFS, HPFS, EXT2, EXT3, EXT4. Mit -stop faellt nach
 *       n geschriebenen Sektoren der Strom aus: was seit dem letzten sync kam, ist zum Teil weg
 *       (Zufall s); Ende mit 99
 *   convhost ABBILD -liste       Art, Groesse, CRC-32, Zeit, Attribute und Pfad
 *   convhost ABBILD -weiter      wie der Kernel, wenn er die Marke findet
 *
 * Jeder Schritt (io_run) laeuft als eigener Prozess, damit die Pruefkerne frische
 * Variablen haben; was bleibt, liegt in einem gemeinsamen Bereich. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include "cvt.h"
#include "marke.h"

struct chk;
void *chk_mem(uint32_t n) { return calloc(1, n); }
void chk_free(void *p) { free(p); }

#define ARENA (512UL << 20)
static struct shared {
    uint32_t used, writes, reads, limit, zufall, base;
    uint32_t nold;                      /* Aenderungen seit dem letzten sync, fuer -stop */
    struct { uint32_t sec; uint8_t d[512]; } old[4096];
} *sh;
static uint8_t *arena;
static int fd, crash;

static uint32_t rnd(void) { return sh->zufall = sh->zufall * 1664525 + 1013904223; }

static void strom_weg(void)
{
    uint32_t art = rnd() >> 16 & 3, i;
    /* juengste zuerst zuruecknehmen: bleiben darf alles, nichts oder eine Auswahl. Der
     * Rueckweg geht ueber die Fassung davor, darum nie zwei Fassungen mischen */
    for (i = sh->nold; i--;) {
        uint32_t k;
        if (art == 0)
            break;
        if (art > 1 && rnd() >> 20 & 1) {
            for (k = i; k--;)           /* diese bleibt: aeltere Staende derselben vergessen */
                if (sh->old[k].sec == sh->old[i].sec)
                    sh->old[k].sec = ~0U;
            continue;
        }
        if (sh->old[i].sec != ~0U && pwrite(fd, sh->old[i].d, 512, (off_t)sh->old[i].sec * 512) != 512)
            exit(1);
    }
    printf("AUS\n");
    fflush(0);
    _exit(99);
}

int io_read(uint32_t s, uint32_t n, void *b)
{
    sh->reads += n;
    return pread(fd, b, (size_t)n * 512, (off_t)s * 512) != (ssize_t)n * 512;
}
int io_write(uint32_t s, uint32_t n, const void *b)
{
    const uint8_t *d = b;
    if (!sh->limit) {
        sh->writes += n;
        return pwrite(fd, b, (size_t)n * 512, (off_t)s * 512) != (ssize_t)n * 512;
    }
    for (; n; n--, s++, d += 512) {
        if (sh->nold == 4096) {         /* so viel haelt keine Platte im Speicher */
            memmove(sh->old, sh->old + 2048, 2048 * sizeof *sh->old);
            sh->nold = 2048;
        }
        sh->old[sh->nold].sec = s;
        if (pread(fd, sh->old[sh->nold++].d, 512, (off_t)s * 512) != 512 ||
            pwrite(fd, d, 512, (off_t)s * 512) != 512)
            return -1;
        if (++sh->writes >= sh->limit)
            strom_weg();
    }
    return 0;
}
int io_sync(void) { sh->nold = 0; return 0; }
void io_out(const char *s)
{
    fputs(s, stdout);
}
void *io_mem(uint32_t n)
{
    void *p = arena + sh->used;
    n = (n + 4095) & ~4095U;
    if (n > ARENA - sh->used)
        return 0;
    sh->used += n;
    return p;
}
int io_run(int (*fn)(void))
{
    int st;
    pid_t p;
    fflush(0);
    p = fork();
    if (!p) {
        int r = fn();
        fflush(0);
        _exit(r < 0 ? 100 - r : r);     /* NK_E_* sind klein */
    }
    waitpid(p, &st, 0);
    if (!WIFEXITED(st)) {
        printf("ABSTURZ %x\n", st);
        exit(98);
    }
    st = WEXITSTATUS(st);
    if (st == 99)
        exit(99);
    return st > 100 ? 100 - st : st;
}
int io_table(uint32_t start, uint32_t nstart, uint8_t type)
{
    printf("Partition %u -> %u, Art %02x\n", start, nstart, type);
    return 0;
}

int gpt_settype(void) { return -1; }
int dos_disk(uint32_t s, uint32_t n, void *b, int w) { (void)s; (void)n; (void)b; (void)w; return -1; }
uint32_t dos_disk_size(void) { return 0; }

static int w_rd(void *x, uint32_t s, uint32_t n, void *d) { (void)x; return io_read(s, n, d); }
static int w_wr(void *x, uint32_t s, uint32_t n, const void *d) { (void)x; return io_write(s, n, d); }
static int w_sync(void *x) { (void)x; return io_sync(); }

int cv_list(struct job *j);
int main(int n, char **a)
{
    static const char *const art[] = { "FAT", "NTFS", "HPFS", "EXT2", "EXT3", "EXT4" };
    struct job j = { .drive = 'C', .hidden = 63, .heads = 255, .spt = 63, .pages = 1024 };
    int i, r;
    fd = open(a[1], O_RDWR);
    sh = mmap(0, sizeof *sh, 3, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    arena = mmap(0, ARENA, 3, MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (fd < 0 || sh == MAP_FAILED || arena == MAP_FAILED || n < 3)
        return 97;
    j.sectors = (uint32_t)(lseek(fd, 0, SEEK_END) / 512);
    j.time = 1924992000;
    j.stamp = 0x65210000;
    sh->zufall = 1;
    for (i = 3; i < n; i++) {
        char *p;
        if (!strcmp(a[i], "-noea"))
            j.noea = 1;
        else if (!strcmp(a[i], "-v"))
            j.verbose = 1;
        else if (!strncmp(a[i], "-hidden=", 8))
            j.hidden = strtoul(a[i] + 8, 0, 10);
        else if (!strncmp(a[i], "-pages=", 7))
            j.pages = strtoul(a[i] + 7, 0, 10);
        else if (!strncmp(a[i], "-stop=", 6)) {
            sh->limit = strtoul(a[i] + 6, &p, 10);
            if (*p)
                sh->zufall = strtoul(p + 1, 0, 10);
            crash = 1;
        }
    }
    if (!strcmp(a[2], "-liste"))
        return cv_list(&j);
    if (!strcmp(a[2], "-weiter")) {
        static uint8_t sec[512] __attribute__((aligned(4))), b[4096];
        static struct liste l;
        const struct marke_io io = { w_rd, w_wr, w_sync, 0 };
        if (io_read(0, 1, sec) || !marke_ok(sec)) {
            printf("KEINE\n");
            return 0;
        }
        r = marke_run(&io, sec, &l, b);
        printf("MARKE %d %u\n", r, ((struct marke *)(sec + MARKE_AT))->shift);
        return r;
    }
    for (i = 0; i < 6 && strcmp(a[2], art[i]); i++)
        ;
    if (i == 6) {
        i = 0;
        j.bits = (uint8_t)atoi(a[2] + 3);
    }
    j.kind = (uint8_t)i;
    r = cv_main(&j);
    printf("ENDE %d, %u gelesen, %u geschrieben, Speicher %u KB\n", r, sh->reads, sh->writes, sh->used >> 10);
    return r;
}
