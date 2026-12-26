/* SPDX-License-Identifier: GPL-2.0-or-later
 * Pruefkern auf dem Baurechner, fuer chktest.py:
 *   chkhost abbild [/F] [/V]          Ergebnis wie CHKDSK */
#include <stdio.h>
#include <stdlib.h>
#include "chk.h"

static FILE *f;
static unsigned long writes;

int chk_read(uint32_t sec, uint32_t n, void *buf)
{
    return fseek(f, (long)sec * 512, SEEK_SET) || fread(buf, 512, n, f) != n;
}
int chk_write(uint32_t sec, const void *buf)
{
    static long stop = -1;
    if (stop < 0)                       /* Stromausfall nach so vielen */
        stop = getenv("CHKSTOP") ? atol(getenv("CHKSTOP")) : 0;
    if (stop && (long)++writes > stop) {
        fclose(f);
        exit(99);
    }
    return fseek(f, (long)sec * 512, SEEK_SET) || fwrite(buf, 512, 1, f) != 1;
}
int   chk_sync(void) { return 0; }
void  chk_out(const char *s) { fputs(s, stdout); }
int   chk_yes(void) { puts("J"); return 1; }
void *chk_mem(uint32_t n) { return calloc(1, n); }
void  chk_free(void *p) { free(p); }

int main(int n, char **a)
{
    struct chk c = { .drive = 'C', .stamp = 0x59960000 };
    int i, r;
    for (i = 2; i < n; i++)
        if (a[i][1] == 'F')
            c.fix = 1;
        else
            c.verbose = 1;
    f = fopen(a[1], c.fix ? "r+b" : "rb");
    fseek(f, 0, SEEK_END);
    c.sectors = (uint32_t)(ftell(f) / 512);
    r = chk_fat(&c);
    fclose(f);
    return r;
}
