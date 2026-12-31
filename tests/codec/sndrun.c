/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * sndrun.c - Tonspur eines Films: Dateileser und Tonblock (codec/avv/sndblk.c)
 * unter Linux, wie apps/medlib.c es tut (docs/CODEC-AVV.md):
 *     gcc -m32 -no-pie -w -O1 -o sndrun sndrun.c ../../codec/rd/ts.c
 *     sndrun BLOCK FILM AUSGABE.raw [saat [ms]]
 * saat > 0 verfaelscht, was in den Dekoder geht; ms springt vorher dorthin.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/mman.h>
#include "../../codec/reader.h"

short RDRENTRY(struct rdr_req *r);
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
#define INLEN 0xA000
static unsigned char rb[RD_MINBUF];
int main(int c, char **v)
{
    FILE *f = fopen(v[1], "rb"), *o = fopen(v[3], "wb");
    struct codec_head *h = (void *)CODEC_BASE;
    struct codec_req r;
    struct rdr_req q;
    struct rdr_track t;
    unsigned char *in, *w, *out;
    unsigned i, n = 0, eof = 0, part = 0, seed = c > 4 ? atoi(v[4]) : 0, idle = 0;
    unsigned long total = 0;
    int rc;
    mmap((void *)CODEC_BASE, 0x400000, 7, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    fread((void *)CODEC_BASE, 1, 0x400000, f);
    if (h->image > 0x400000) { printf("zu gross: %u\n", h->image); return 1; }
    srand(seed);
    in = mmap(0, INLEN + 8192, 3, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    mprotect(in + INLEN + 4096, 4096, PROT_NONE);
    in += 4096 - CODEC_PAD;
    w = memalign(4096, h->work + 64);
    out = memalign(16, h->outmax + 64);
    memset(w, 0xA5, h->work + 64); memset(out, 0xA5, h->outmax + 64); memset(stack, 0xA5, sizeof stack);
    tgt.off = h->entry; __asm__("mov %%cs,%0" : "=r"(tgt.sel));
    memset(&q, 0, sizeof q);
    q.size = sizeof q; q.file = open(v[2], O_RDONLY); q.state = calloc(1, 65536); q.buf = rb; q.bufsize = sizeof rb;
    q.fn = RD_OPEN;
    if ((rc = RDRENTRY(&q)) != 0) { printf("Leser: %d\n", rc); return 2; }
    for (i = 0; i < q.ntracks; i++) {
        q.fn = RD_TRACK; q.track = i; RDRENTRY(&q);
        memcpy(&t, rb, sizeof t);
        if (t.kind == RK_AUDIO) break;
    }
    if (i == q.ntracks) { printf("kein Ton\n"); return 2; }
    printf("%.4s %u Hz %u Kan Kopf %u %s ", (char *)&t.format, t.rate, t.chans, q.len, t.flags & RT_PACKET ? "Pakete" : "Strom");
    memset(&r, 0, sizeof r);
    r.fn = CX_OPEN; r.work = w; r.out = out; r.in = in; r.inlen = q.len;
    memcpy(in, rb + q.off, q.len);
    r.format = t.format; r.rate = t.rate; r.chans = t.chans;
    if ((rc = call(&r)) != 0) { printf("CX_OPEN: %d\n", rc); return 3; }
    if (c > 5) {
        q.fn = RD_SEEKT; q.track = i; q.pts.lo = (unsigned long long)atoi(v[5]) * t.rate / 1000; q.pts.hi = 0;
        RDRENTRY(&q); r.fn = CX_FLUSH; call(&r);
        printf("Stelle %u ", q.pts.lo);
    }
    r.fn = CX_DECODE;
    q.mask = 1 << i;
    for (;;) {
        while (!eof && (t.flags & RT_PACKET ? !n : n < h->inmin)) {
            q.fn = RD_NEXT; q.buf = rb; q.bufsize = INLEN - n > sizeof rb ? sizeof rb : INLEN - n;
            RDRENTRY(&q);
            if (!q.len) { eof = 1; break; }
            memcpy(in + n, rb, q.len); part = !(q.pflags & CP_END);
            if (seed && !(rand() % 5)) in[n + rand() % q.len] = rand();
            if (seed && !(rand() % 50)) q.len = 1 + rand() % q.len;
            n += q.len;
        }
        memset(in + n, 0, CODEC_PAD);
        r.in = in; r.inlen = n; r.opt = eof ? CD_LAST : part && t.flags & RT_PACKET ? CD_PART : 0;
        rc = call(&r);
        if (r.used > n) { printf("used %u von %u\n", r.used, n); return 4; }
        n -= r.used; memmove(in, in + r.used, n);
        fwrite(out, 1, r.made, o); total += r.made;
        if (rc == CR_END || rc == CR_BAD) break;
        if (!r.used && !r.made) { if (rc == CR_MORE && n && !eof && !(t.flags & RT_PACKET)) continue; if (++idle > 8) { printf("bleibt stehen "); break; } if (rc == CR_MORE && n) n--; } else idle = 0;
    }
    for (i = 0; i < sizeof stack && stack[i] == 0xA5; i++) ;
    for (n = 0; n < 64; n++) if (w[h->work + n] != 0xA5 || out[h->outmax + n] != 0xA5) { printf("UEBERLAUF\n"); return 5; }
    r.fn = 99; call(&r);
    printf("-> %u Hz %u Kan %.2f s, Fehler %u, Stapel %u, Speicher %u KB, Ende %d\n", r.rate, r.chans,
           r.rate ? total / 2.0 / (r.chans ? r.chans : 1) / r.rate : 0, r.errors, (unsigned)sizeof stack - i, r.made >> 10, rc);
    return 0;
}
