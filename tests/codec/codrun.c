/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * codrun.c - einen Dekoderblock (*.COD) unter Linux ausfuehren, genau das
 * Abbild, das AT-DOS laedt:  gcc -m32 -no-pie -O1 -o codrun codrun.c
 *     codrun BLOCK.COD EINGABE.mp3 AUSGABE.raw [opt] [stueck] [saat]
 * opt = CO_* (1 halb, 2 mono). saat > 0: Bytes der Eingabe zufaellig verfaelschen.
 * Vor jedem Aufruf liegt der Strom neu im Puffer, dahinter und um Arbeits-
 * speicher und Ausgabe stehen Marken gegen Ueberlaeufe.
 */
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <sys/mman.h>
#include "../../codec/codec.h"

struct { unsigned off; unsigned short sel; } __attribute__((packed)) tgt;

static unsigned char stack[262144] __attribute__((aligned(16)));
void *stop = stack + sizeof stack, *ssave;

#ifdef DIREKT                           /* Quelle mit GCC uebersetzt (wie 7.x) */
int codec_main(struct codec_req *r);
#endif

static int call(struct codec_req *r)
{
    int rc;
#ifdef DIREKT
    return codec_main(r);
#endif
    __asm__ volatile("pushl %%ebx; pushl %%ebp; movl %%esp,ssave; movl stop,%%esp; lcall *tgt; movl ssave,%%esp; popl %%ebp; popl %%ebx"
                     : "=a"(rc) : "0"(r) : "ecx", "edx", "esi", "edi", "memory", "cc");
    return rc;
}

int main(int c, char **v)
{
    unsigned char *b, *w, *in, *out, *buf;
    struct codec_head *h;
    struct codec_req r;
    unsigned step = c > 5 ? atoi(v[5]) : 32768, n, frames = 0, zero = 0, i, last = 0, rate = 0, ch = 0;
    unsigned long total = 0;
    long len, pos = 0;
    int rc;
    FILE *f = fopen(v[1], "rb"), *o;
    b = mmap((void *)CODEC_BASE, 0x40000, 7, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (!f || b != (void *)CODEC_BASE) { perror("Block"); return 1; }
    n = fread(b, 1, 0x40000, f);
    fclose(f);
    mprotect(b, 0x40000, PROT_READ | PROT_EXEC);        /* schreibt nie hinein */
    h = (struct codec_head *)b;
    if (memcmp(h->magic, "ATCD", 4) || h->abi != CODEC_ABI || h->size != sizeof(*h)) { puts("kein Block"); return 1; }
    f = fopen(v[2], "rb"); fseek(f, 0, SEEK_END); len = ftell(f); rewind(f);
    buf = malloc(len + 1); fread(buf, 1, len, f); fclose(f);
    if (len > 10 && !memcmp(buf, "ID3", 3))
        pos = 10 + (buf[6] << 21 | buf[7] << 14 | buf[8] << 7 | buf[9]);
    if (c > 6 && atoi(v[6])) {
        srand(atoi(v[6]));
        for (i = 0; i < len / 300; i++)
            buf[(rand() * 32768UL + rand()) % len] = rand();
    }
    o = fopen(v[3], "wb");
    w = memalign(16, h->work + 64); out = memalign(16, h->outmax + 64); /* hinter dem Rand der Eingabe eine Seite ohne Zugriff */
    i = (step + CODEC_PAD + 4095) & ~4095;
    in = mmap(0, i + 4096, 3, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    mprotect(in + i, 4096, PROT_NONE);
    in += i - step - CODEC_PAD;
    memset(w, 0xA5, h->work + 64); memset(out, 0xA5, h->outmax + 64);
    tgt.off = h->entry;
    __asm__("mov %%cs,%0" : "=r"(tgt.sel));
    memset(stack, 0xA5, sizeof stack);
    memset(&r, 0, sizeof r);
    r.fn = CX_OPEN; r.work = w; r.out = out; r.opt = c > 4 ? atoi(v[4]) : 0;
    call(&r);
    for (;;) {
        n = len - pos < step ? len - pos : step;
        memset(in, 0, step + CODEC_PAD);
        memcpy(in, buf + pos, n);
        r.fn = CX_DECODE; r.in = in; r.inlen = n; r.opt = n == len - pos ? CD_LAST : 0;
        rc = call(&r);
        pos += r.used;
        if (r.made) { fwrite(out, 1, r.made, o); frames++; total += r.made; rate = r.rate; ch = r.chans; }
        for (i = 0; i < 64; i++)
            if (w[h->work + i] != 0xA5 || out[h->outmax + i] != 0xA5) { puts("UEBERLAUF"); return 1; }
        if (rc == CR_END || rc == CR_BAD) break;
        if (!r.used && !r.made && ++zero > 3) { printf("steht bei %ld\n", pos); return 1; }
        if (r.used || r.made) zero = 0;
    }
    fclose(o);
    for (i = 0; stack[i] == 0xA5; i++)
        ;
    printf("Stapel %u von %u; ", (unsigned)sizeof stack - i, h->stack);
    printf("%s: rc %d, %u Rahmen, %lu Byte, %u Hz, %u Kanaele, %u Fehler, Ende %ld/%ld\n", h->name, rc, frames, total, rate, ch, r.errors, pos, len);
    return 0;
}
