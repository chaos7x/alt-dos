/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - die paar FAPI-Aufrufe, die uhpfs.c und uext.c brauchen, auf
 * der Schnittstelle der Huelle: fuer AUTOCHK, das ohne FAPI32 auskommt, und
 * den Baurechner. Das Laufwerk hat die Huelle schon offen. */
#include "../fapi/fapi32.h"
#include "chk.h"
#include "mini.h"

#define NMEM 200                        /* mehr Segmente brauchen sie nie */
static void *mem[NMEM];
static unsigned nmem;
static uint32_t pos, stamp;
static struct fapi_fsinfo info;

void mini_start(const struct chk *c, uint32_t hidden)
{
    info.sectors = c->sectors;
    info.hidden = hidden;
    stamp = c->stamp;
}
void mini_end(void)
{
    while (nmem)
        chk_free(mem[--nmem]);
}

unsigned DosQFSInfo(unsigned d, struct fapi_fsinfo *fi)
{
    (void)d;
    memcpy(fi, &info, sizeof *fi);
    return 0;
}
unsigned DosOpenDrive(unsigned d, unsigned mode)
{
    (void)d;
    (void)mode;
    return 3;
}
unsigned DosClose(unsigned h) { return h != 3; }
unsigned DosSeek(unsigned h, unsigned long *p)
{
    (void)h;
    pos = *p;
    return 0;
}
unsigned DosRead(unsigned h, void *b, unsigned n)
{
    return h == 3 && !chk_read(pos, n >> 9, b) ? n : FAPI_ERR_READ;
}
unsigned DosWrite(unsigned h, const void *b, unsigned n)
{
    if (h == STDOUT) {                  /* immer ein Zeichen (putc) */
        char t[2] = { *(const char *)b, 0 };
        chk_out(t);
        return n;
    }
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
