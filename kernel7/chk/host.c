/* SPDX-License-Identifier: GPL-2.0-or-later
 * Pruefkerne auf dem Baurechner, fuer chktest.py (mit -m32: uhpfs.c und uext.c
 * merken sich Adressen in 32 Bit):
 *   chkhost abbild [/F] [/V] [/R]     Ergebnis wie CHKDSK; CHKBAD="100 200-207": defekte
 *                                     Sektoren, die sich nicht lesen und nicht schreiben lassen
 *   chkhost abbild hpfs|ext2|ext3|ext4 [Bezeichnung]   anlegen, FMTHID = davor */
#include <stdio.h>
#include <stdlib.h>
#include "chk.h"
#include "mini.h"

static FILE *f;
static unsigned long writes;

static int broken(uint32_t sec, uint32_t n)
{
    const char *p = getenv("CHKBAD");
    while (p && *p) {
        char *q;
        unsigned long a = strtoul(p, &q, 10), b = a;
        if (*q == '-')
            b = strtoul(q + 1, &q, 10);
        if (sec <= b && a < sec + n)
            return 1;
        p = *q ? q + 1 : q;
    }
    return 0;
}
int chk_read(uint32_t sec, uint32_t n, void *buf)
{
    if (broken(sec, n))
        return 1;
    return fseeko(f, (off_t)sec * 512, SEEK_SET) || fread(buf, 512, n, f) != n;
}
int chk_write(uint32_t sec, uint32_t n, const void *buf)
{
    static long stop = -1;
    if (broken(sec, n))
        return 1;
    if (stop < 0)                       /* Stromausfall nach so vielen */
        stop = getenv("CHKSTOP") ? atol(getenv("CHKSTOP")) : 0;
    if (stop && (long)(writes += n) > stop) {
        n -= writes - stop;             /* auch mitten in einem Auftrag */
        if (!fseeko(f, (off_t)sec * 512, SEEK_SET))
            fwrite(buf, 512, n, f);
        fclose(f);
        exit(99);
    }
    return fseeko(f, (off_t)sec * 512, SEEK_SET) || fwrite(buf, 512, n, f) != n;
}
int   chk_sync(void) { return 0; }
void  chk_out(const char *s) { fputs(s, stdout); }
int   chk_yes(void) { puts("J"); return 1; }
void *chk_mem(uint32_t n) { return calloc(1, n); }
void  chk_free(void *p) { free(p); }
unsigned DosRandom(void *b, unsigned n);
unsigned DosRandom(void *b, unsigned n) { while (n--) ((char *)b)[n] = (char)rand(); return 0; }
/* den Partitionstyp setzt nur FORMAT.EXE */
unsigned DosDiskInfo(void);
unsigned DosDiskInfo(void) { return ~0U; }
unsigned DosOpenDisk(void);
unsigned DosOpenDisk(void) { return ~0U; }
unsigned DosOpen(void);
unsigned DosOpen(void) { return ~0U; }
int gpt_settype(void);
int gpt_settype(void) { return -1; }
unsigned DosQTicks(void);
unsigned DosQTicks(void) { return 12345; }

int main(int n, char **a)
{
    struct chk c = { .drive = 'C', .stamp = 0x59960000 };
    int i, r;
    const char *l = n > 3 ? a[3] : "";
    i = n > 2 && a[2][0] != '/';
    f = fopen(a[1], c.fix || i ? "r+b" : "rb");
    fseeko(f, 0, SEEK_END);
    c.sectors = (uint32_t)(ftello(f) / 512);
    c.free_kb = getenv("CHKMEM") ? (uint32_t)atoi(getenv("CHKMEM")) : 0;
    mini_start(&c, getenv("FMTHID") ? atoi(getenv("FMTHID")) : 63);
    if (i) {
        r = *a[2] == 'h' ? fmt_hpfs(2, 1, l, 0) : fmt_ext(2, a[2][3] - '2', 1, l, 0);
        fclose(f);
        return r;
    }
    for (i = 2; i < n; i++)
        if (a[i][1] == 'F')
            c.fix = 1;
        else if (a[i][1] == 'R')
            c.fix = c.scan = 1;
        else
            c.verbose = 1;
    if (c.fix)
        f = freopen(a[1], "r+b", f);
    r = chk_any(&c);
    fclose(f);
    return r;
}
