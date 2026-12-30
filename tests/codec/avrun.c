/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * avrun.c - Dateileser (codec/rd/audio.c) und einen Block (AV.COD, MP3.COD)
 * unter Linux ausfuehren, wie apps/codstr.c es tut:
 *     gcc -m32 -no-pie -O1 -o avrun avrun.c && avrun AV.COD LIED AUSGABE.raw [saat [stelle]]
 * saat > 0 verfaelscht die Datei, stelle (Werte) springt vorher dorthin.
 * Nennt Stapel und Speicherbedarf.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "../../codec/codec.h"
#include "../../codec/rd/audio.c"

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
#undef S
int main(int c, char **v)
{
    FILE *f = fopen(v[1], "rb"), *o;
    struct codec_head *h = (void *)CODEC_BASE;
    struct codec_req r;
    unsigned char *in, *w, *out;
    unsigned char *song; unsigned long slen;
    struct rdr_req q; struct st *st = calloc(1, sizeof *st + 64);
    unsigned long total = 0, n = 0, i, pk = 0, zero = 0, pos, m;
    int rc, eof = 0;
    if (mmap((void *)CODEC_BASE, 0x200000, 7, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != (void *)CODEC_BASE) { perror("mmap"); return 1; }
    fread((void *)CODEC_BASE, 1, 0x200000, f); fclose(f);
    f = fopen(v[2], "rb"); fseek(f, 0, SEEK_END); slen = ftell(f); rewind(f);
    song = malloc(slen); fread(song, 1, slen, f); fclose(f);
    if (c > 4 && atoi(v[4])) {
        srand(atoi(v[4]));
        for (i = 0; i < 1 + slen / 3000; i++) song[rand() % slen] = rand();
    }
    f = tmpfile(); fwrite(song, 1, slen, f); fflush(f);
    o = fopen(v[3], "wb");
    in = mmap(0, INLEN + 8192, 3, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    mprotect(in + INLEN + 4096, 4096, PROT_NONE);
    in += 4096 - CODEC_PAD;
    w = memalign(4096, h->work + 64); out = memalign(16, h->outmax + 64);
    memset(w, 0xA5, h->work + 64); memset(out, 0xA5, h->outmax + 64); memset(stack, 0xA5, sizeof stack);
    tgt.off = h->entry; __asm__("mov %%cs,%0" : "=r"(tgt.sel));
    memset(&r, 0, sizeof r);
    memset((char *)st + sizeof *st, 0xA5, 64);
    memset(&q, 0, sizeof q);
    q.size = sizeof q; q.fn = RD_OPEN; q.file = fileno(f); q.state = st; q.buf = in; q.bufsize = INLEN; q.flags = RO_EXT;
    rc = RDRENTRY(&q);
    if (rc) { printf("Leser: %d\n", rc); return 2; }
    printf("[%u Hz, %u Werte, %u Bit/s] ", q.rate, q.total, q.bitrate);
    r.fn = CX_OPEN; r.work = w; r.out = out; r.in = in + q.off; r.inlen = q.len;
    r.format = q.format; r.rate = q.rate; r.chans = q.chans;
    rc = call(&r);
    if (rc) { printf("CX_OPEN: %d (%.4s)\n", rc, (char *)&q.format); return 3; }
    if (c > 5) {
        q.fn = RD_SEEK; q.pos = atol(v[5]); RDRENTRY(&q); r.fn = CX_FLUSH; call(&r);
        printf("Stelle %u ", q.pos);
    }
    q.fn = RD_NEXT; pos = 0;
    r.fn = CX_DECODE; r.in = in; n = 0;
    for (;;) {
        if (!eof && ((q.flags & RF_PACKET) ? !n : n < h->inmin)) {
            q.buf = in + n; q.bufsize = INLEN - n; RDRENTRY(&q); pk++;
            n += q.len; if (!q.len) eof = 1;
        }
        memset(in + n, 0, CODEC_PAD);
        r.inlen = n; r.opt = eof ? CD_LAST : 0;
        rc = call(&r);
        if (q.flags & RF_PACKET) { if (r.used) n = 0; } else { n -= r.used; memmove(in, in + r.used, n); pos += r.used; }
        fwrite(out, 1, r.made, o); total += r.made;
        for (i = 0; i < 64; i++) if (w[h->work + i] != 0xA5 || out[h->outmax + i] != 0xA5) { puts("UEBERLAUF"); return 1; }
        for (i = 0; i < 64; i++) if (((unsigned char *)(st + 1))[i] != 0xA5) { puts("UEBERLAUF Leser"); return 1; }
        if (rc == CR_END || rc == CR_BAD || (c > 5 && total > 2000000)) break;
        if (r.used || r.made) zero = 0; else if (++zero > 3) { printf("steht bei %lu\n", pos); return 1; }
    }
    for (i = 0; i < sizeof stack && stack[i] == 0xA5; i++) ;
    m = r.errors; r.fn = 99; call(&r);
    printf("%.4s: rc %d, %lu Byte Ton, %u Hz, %u Kanaele, %lu Fehler, Stapel %lu, Speicher %u KB, Block %u KB\n",
           (char *)&q.format, rc, total, r.rate, r.chans, m, (unsigned long)sizeof stack - i, r.made >> 10, h->image >> 10);
    fclose(o);
    return 0;
}
