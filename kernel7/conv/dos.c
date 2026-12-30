/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Laufwerke umwandeln: die FAPI-Aufrufe, die die Quellen der 6.x beim Anlegen und
 * Pruefen von HPFS und ext brauchen (wie chk/mini.c), und Platten fuer gptlib.c.
 * Handle 3 ist das Laufwerk, 4 die Datei von dos_file. */
#include <stddef.h>
#include "../fapi/fapi32.h"
#include "chk.h"
#include "cvt.h"

#define NMEM 200
static void *mem[NMEM];
static unsigned nmem;
static uint32_t pos, stamp, flen;
static const uint8_t *file;
static struct fapi_fsinfo info;

void dos_start(uint32_t sectors, uint32_t hidden, uint32_t st)
{
    info.sectors = sectors;
    info.hidden = hidden;
    stamp = st;
}
void dos_end(void)
{
    while (nmem)
        chk_free(mem[--nmem]);
}
void dos_file(const void *p, uint32_t n)
{
    file = p;
    flen = n;
}

unsigned DosQFSInfo(unsigned d, struct fapi_fsinfo *fi)
{
    (void)d;
    memcpy(fi, &info, sizeof *fi);
    return 0;
}
unsigned DosQGeometry(unsigned d, unsigned *heads, unsigned *spt)
{
    (void)d;                            /* conv.c setzt sie danach */
    *heads = 255;
    *spt = 63;
    return 0;
}
unsigned DosOpenDrive(unsigned d, unsigned mode)
{
    (void)d;
    (void)mode;
    return 3;
}
/* Handle 5: die Platte, nur fuer gptlib.c (io_table). Die Quellen der 6.x bekommen keine, den
 * Partitionstyp setzt erst conv.c am Schluss. */
unsigned DosDiskInfo(unsigned n, struct fapi_diskinfo *di)
{
    (void)n;
    if (info.sectors)
        return FAPI_ERR_NODRIVE;
    di->sectors = dos_disk_size();
    return 0;
}
unsigned DosOpenDisk(unsigned n, unsigned mode)
{
    (void)n;
    (void)mode;
    return info.sectors || dos_disk(0, 0, 0, 1) ? FAPI_ERR_NODRIVE : 5;
}
unsigned DosOpen(const char *name)
{
    (void)name;
    return file ? 4 : FAPI_ERR_NOFILE;
}
unsigned DosClose(unsigned h)
{
    return h == 5 ? (unsigned)dos_disk(0, 0, 0, 0) : 0;
}
unsigned DosSeek(unsigned h, unsigned long *p)
{
    (void)h;
    pos = *p;
    return 0;
}
unsigned DosRead(unsigned h, void *b, unsigned n)
{
    if (h == 4) {
        n = n < flen ? n : flen;
        memcpy(b, file, n);
        return n;
    }
    if (h == 5)
        return dos_disk(pos, n >> 9, b, 0) ? FAPI_ERR_READ : n;
    return h == 3 && !chk_read(pos, n >> 9, b) ? n : FAPI_ERR_READ;
}
unsigned DosWrite(unsigned h, const void *b, unsigned n)
{
    if (h == STDOUT) {
        char t[2] = { *(const char *)b, 0 };
        chk_out(t);
        return n;
    }
    if (h == 5)
        return dos_disk(pos, n >> 9, (void *)b, 1) ? FAPI_ERR_WRITE : n;
    return chk_write(pos, n >> 9, b) ? FAPI_ERR_WRITE : n;
}
unsigned DosBufReset(unsigned h)
{
    (void)h;
    return chk_sync() ? FAPI_ERR_WRITE : 0;
}
unsigned DosAllocMem(unsigned long n)
{
    void *p = nmem < NMEM ? chk_mem(n) : 0;
    if (!p)
        return FAPI_ERR_NOMEM;
    mem[nmem++] = p;
    return (unsigned)p;
}
unsigned DosGetDateTime(void *p)
{
    unsigned short *t = p;
    t[0] = (unsigned short)(stamp >> 16);
    t[1] = (unsigned short)stamp;
    return 0;
}
unsigned DosRandom(void *b, unsigned n)  /* nur fuer die Kennung */
{
    static uint32_t x;
    uint8_t *p = b;
    for (x ^= stamp ^ info.hidden; n--; *p++ = (uint8_t)(x >> 24))
        x = x * 1664525 + 1013904223;
    return 0;
}
unsigned DosQTicks(void) { return stamp * 0x9E3779B1UL >> 8; }

#if !__STDC_HOSTED__
void *memset(void *d, int c, size_t n)
{
    void *r = d;
    asm volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
    return r;
}
void *memcpy(void *d, const void *s, size_t n)
{
    void *r = d;
    size_t k = n >> 2;
    asm volatile("rep movsl" : "+D"(d), "+S"(s), "+c"(k) : : "memory");
    n &= 3;
    asm volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
    return r;
}
void *memmove(void *d, const void *s, size_t n)
{
    uint8_t *a = d;
    const uint8_t *b = s;
    if ((size_t)(a - b) >= n)
        return memcpy(d, s, n);
    while (n--)
        a[n] = b[n];
    return d;
}
int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *p = a, *q = b;
    for (; n; n--, p++, q++)
        if (*p != *q)
            return *p - *q;
    return 0;
}
size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}
#endif
