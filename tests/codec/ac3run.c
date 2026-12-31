/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ac3run.c - AV.COD unter Linux mit einem AC-3-Strom fuettern, wie medlib.c
 * den Ton eines Films: Stuecke ohne Ruecksicht auf Rahmengrenzen.
 *     ac3run AV.COD STROM.ac3 AUSGABE.raw [saat]
 * saat > 0 verfaelscht den Strom und beginnt mitten darin (docs/CODEC-AV.md).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <sys/mman.h>
#include "../../codec/codec.h"

struct { unsigned off; unsigned short sel; } __attribute__((packed)) tgt;
static unsigned char stack[65536] __attribute__((aligned(16)));
void *stop = stack + sizeof stack, *ssave;
static int call(struct codec_req *r)
{
    int rc;
    __asm__("pushl %%ebx; pushl %%esi; pushl %%edi; pushl %%ebp; movl %%esp,ssave; movl stop,%%esp; lcall *tgt; movl ssave,%%esp; popl %%ebp; popl %%edi; popl %%esi; popl %%ebx"
            : "=a"(rc) : "a"(r) : "ecx", "edx", "memory", "cc");
    return rc;
}

int main(int c, char **v)
{
    struct codec_head *h = (void *)CODEC_BASE;
    struct codec_req r;
    unsigned char *in, *w, *out, *s;
    unsigned long len, at = 0, total = 0;
    unsigned have = 0, need, i, saat = c > 4 ? atoi(v[4]) : 0, still = 0;
    FILE *f = fopen(v[1], "rb"), *o = fopen(v[3], "wb");
    int rc = 0;
    if (mmap(h, 0x200000, 7, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != (void *)h)
        return 1;
    fread(h, 1, 0x200000, f);
    fclose(f);
    f = fopen(v[2], "rb");
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    rewind(f);
    s = malloc(len);
    fread(s, 1, len, f);
    if (saat) {
        srand(saat);
        at = rand() % 5000;
        for (i = 0; i < 1 + len / 3000; i++)
            s[rand() % len] = rand();
    }
    need = h->inmin;
    in = memalign(4096, 2 * need + 4096 + CODEC_PAD);
    w = memalign(4096, h->work + 64);
    out = memalign(16, h->outmax + 64);
    memset(w, 0xA5, h->work + 64);
    memset(out, 0xA5, h->outmax + 64);
    memset(stack, 0xA5, sizeof stack);
    tgt.off = h->entry;
    __asm__("mov %%cs,%0" : "=r"(tgt.sel));
    memset(&r, 0, sizeof r);
    memset(in, 0, 18);
    r.fn = CX_OPEN;
    r.work = w;
    r.out = out;
    r.in = in;
    r.inlen = 18;
    r.format = CODEC_ID('a','c','3',' ');
    r.rate = 48000;
    r.chans = 2;
    if ((rc = call(&r)) != 0)
        return printf("CX_OPEN %d\n", rc), 3;
    r.fn = CX_DECODE;
    for (;;) {
        while (have < need && at < len) {
            i = 1 + (at * 7919 + 13) % 1900;
            if (i > len - at)
                i = (unsigned)(len - at);
            memcpy(in + have, s + at, i);
            have += i;
            at += i;
        }
        memset(in + have, 0, CODEC_PAD);
        r.in = in;
        r.inlen = have;
        r.opt = at >= len ? CD_LAST : 0;
        rc = call(&r);
        if (r.used > have)
            return printf("used %u\n", (unsigned)r.used), 9;
        have -= r.used;
        memmove(in, in + r.used, have);
        fwrite(out, 1, r.made, o);
        total += r.made;
        for (i = 0; i < 64; i++)
            if (w[h->work + i] != 0xA5 || out[h->outmax + i] != 0xA5)
                return puts("UEBERLAUF"), 9;
        if (rc == CR_END || rc == CR_BAD)
            break;
        if (r.used || r.made)
            still = 0;
        else if (++still > 3)
            return printf("steht bei %lu, noch %u\n", at, have), 9;
    }
    for (i = 0; i < sizeof stack && stack[i] == 0xA5; i++)
        ;
    printf("rc %d, %lu Byte Ton, %u Hz, %u Kanaele, %u Fehler, Stapel %u\n", rc, total,
           (unsigned)r.rate, (unsigned)r.chans, (unsigned)r.errors, (unsigned)sizeof stack - i);
    fclose(o);
    return 0;
}
