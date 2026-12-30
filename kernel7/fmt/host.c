/* SPDX-License-Identifier: GPL-2.0-or-later
 * mkfat.c und mkntfs.c auf dem Baurechner, fuer fmttest.py:
 *   fmthost abbild bits [Bezeichnung]     legt FAT an, bits 64: NTFS; FMTBAD="s s ..." nennt
 *   Sektoren, die sich nicht lesen lassen, FMTSTOP bricht nach n Auftraegen ab,
 *   FMTFLOPPY: Aufbau wie auf Disketten */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mkfat.h"

uint8_t fmt_buf[FMT_BUF * 512];
static FILE *f;
static unsigned long bad[64], nbad, stop, writes;

int fmt_read(uint32_t s, uint32_t n, void *buf)
{
    unsigned i;
    for (i = 0; i < nbad; i++)
        if (bad[i] >= s && bad[i] < (unsigned long)s + n)
            return -1;
    return fseeko(f, (off_t)s * 512, SEEK_SET) || fread(buf, 512, n, f) != n;
}
int fmt_write(uint32_t s, uint32_t n, const void *buf)
{
    if (stop && ++writes > stop) {
        fclose(f);
        exit(99);
    }
    return fseeko(f, (off_t)s * 512, SEEK_SET) || fwrite(buf, 512, n, f) != n;
}
int  fmt_sync(void) { return 0; }
void fmt_progress(unsigned p) { (void)p; }

int main(int n, char **a)
{
    static struct fmt m;
    const char *e;
    char *p;
    long long size;
    f = fopen(a[1], "r+b");
    fseeko(f, 0, SEEK_END);
    size = ftello(f);
    m.sectors = (uint32_t)(size / 512);
    m.floppy = getenv("FMTFLOPPY") != 0;
    m.hidden = m.floppy ? 0 : 63;
    m.spc = getenv("FMTSPC") ? (uint32_t)atoi(getenv("FMTSPC")) : 0;     /* nur NTFS */
    while (getenv("FMTSS") && 512 << m.ss < atoi(getenv("FMTSS")))
        m.ss++;
    if (m.ss)
        m.hidden = 2048;
    m.heads = 16;
    m.spt = 63;
    m.bits = (uint8_t)atoi(a[2]);
    m.serial = 0x12345678;
    m.stamp = 0x59960000;
    if (n > 3)
        strncpy(m.label, a[3], 11);
    if (getenv("FMTSTOP"))
        stop = strtoul(getenv("FMTSTOP"), 0, 10);
    for (p = getenv("FMTBAD"); p && *p && nbad < 64;)
        bad[nbad++] = strtoul(p, &p, 10);
    m.quick = !nbad && size > 1L << 28;
    e = m.bits == 64 ? ntfs_plan(&m) : fmt_plan(&m);
    if (!e)
        e = m.bits == 64 ? fmt_ntfs(&m) : fmt_fat(&m);
    printf("%u %u %u %u %s", m.bits, m.spc, m.nclus, m.bad, e ? e : "ok\n");
    fclose(f);
    return e != 0;
}
