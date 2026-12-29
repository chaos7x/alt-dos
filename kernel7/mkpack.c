/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Packt den ELF-Kernel fuer ATDOS.SYS (docs/KERNEL7-START.md "Lader").
 *
 *   mkpack kernel.elf kernel.pak
 *
 * Die Bootsektoren laden ATDOS.SYS unter 640 KB; gepackt passt mehr hinein,
 * und die Diskette liest weniger. Aufbau: ELF-Kopf (e_flags = PACK) und
 * Programmkoepfe wie im Original, dann je PT_LOAD die gepackten Daten.
 * p_offset zeigt auf sie, p_align ist ihre Laenge, p_filesz bleibt die
 * Laenge nach dem Auspacken.
 *
 * Verfahren: das Blockformat von LZ4 (eigener Code nach der Beschreibung):
 * Zeichen mit zwei Laengen (4 Bit Literale, 4 Bit Kopie - 4, 15 = weiter mit
 * Bytes bis eines unter 255), Literale, Abstand 16 Bit. Der letzte Satz hat
 * nur Literale. Der Packer sucht rueckwaerts die kuerzeste Aufteilung.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PACK  0x4B434150UL              /* "PACK" */
#define WIN   65535
#define TIEFE 512                       /* so viele Fundstellen je Stelle */

struct elf {
    uint8_t id[16];
    uint16_t type, machine;
    uint32_t ver, entry, phoff, shoff, flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};
struct phdr { uint32_t type, off, va, pa, filesz, memsz, flags, align; };

static void ende(const char *was)
{
    fprintf(stderr, "mkpack: %s\n", was);
    exit(1);
}

static uint32_t mehr(uint32_t n)        /* Zusatzbytes einer Laenge */
{
    return n < 15 ? 0 : 1 + (n - 15) / 255;
}

static uint8_t *laenge(uint8_t *o, uint32_t n)
{
    if (n < 15)
        return o;
    for (n -= 15; n >= 255; n -= 255)
        *o++ = 255;
    *o++ = (uint8_t)n;
    return o;
}

static uint32_t packen(const uint8_t *s, uint32_t n, uint8_t *out)
{
    uint32_t *len = calloc(n + 1, 4), *dist = calloc(n + 1, 4), *cost = calloc(n + 2, 4);
    uint32_t *lit = calloc(n + 2, 4);   /* Literale ab hier bis zur Kopie */
    int32_t *kopf = malloc(65536 * 4), *vor = malloc((n + 1) * 4);
    uint32_t i, k, a;
    uint8_t *o = out;

    if (!len || !dist || !cost || !lit || !kopf || !vor)
        ende("kein Speicher");
    memset(kopf, -1, 65536 * 4);
    for (i = 0; i + 4 <= n; i++) {      /* laengste Kopie je Stelle, naechste zuerst */
        uint32_t w, best = 3, t = 0;
        int32_t p;
        memcpy(&w, s + i, 4);
        w = (uint32_t)(w * 2654435761U) >> 16;
        for (p = kopf[w]; p >= 0 && i - (uint32_t)p <= WIN && t < TIEFE && best < 300; p = vor[p], t++) {
            for (k = 0; i + k < n && s[p + k] == s[i + k]; k++)
                ;
            if (k > best) {
                best = k;
                len[i] = k;
                dist[i] = i - (uint32_t)p;
            }
        }
        vor[i] = kopf[w];
        kopf[w] = (int32_t)i;
    }
    cost[n] = 1;                        /* letztes Zeichen */
    for (i = n; i-- > 0; ) {
        uint32_t best = cost[i + 1] + 1 + mehr(lit[i + 1] + 1) - mehr(lit[i + 1]), bl = 0;
        uint32_t m = len[i];
        for (k = 4; k <= m; k++) {
            uint32_t c = 3 + mehr(k - 4) + cost[i + k];
            if (k > 300 && k < m)       /* lange Kopien nur ganz */
                k = m - 1;
            if (c <= best) {
                best = c;
                bl = k;
            }
        }
        if (bl && bl != m && bl > 300)
            bl = m;
        cost[i] = best;
        len[i] = bl;
        lit[i] = bl ? 0 : lit[i + 1] + 1;
    }
    for (i = a = 0; ; ) {
        uint32_t l;
        while (i < n && !len[i])
            i++;
        l = i - a;
        k = i < n ? len[i] - 4 : 0;
        *o++ = (uint8_t)((l < 15 ? l : 15) << 4 | (k < 15 ? k : 15));
        o = laenge(o, l);
        memcpy(o, s + a, l);
        o += l;
        if (i >= n)
            break;
        *o++ = (uint8_t)dist[i];
        *o++ = (uint8_t)(dist[i] >> 8);
        o = laenge(o, k);
        i += k + 4;
        a = i;
    }
    free(len); free(dist); free(cost); free(lit); free(kopf); free(vor);
    return (uint32_t)(o - out);
}

/* wie die Lader; prueft, was packen() geliefert hat */
static uint32_t auspacken(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t max)
{
    const uint8_t *e = s + n;
    uint32_t at = 0, l, t, w;

    for (;;) {
        t = *s++;
        l = t >> 4;
        if (l == 15)
            do l += w = *s++; while (w == 255);
        if (l > max - at || l > (uint32_t)(e - s))
            ende("Literale zu lang");
        memcpy(d + at, s, l);
        at += l;
        s += l;
        if (s >= e)
            return at;
        w = s[0] | s[1] << 8;
        s += 2;
        l = t & 15;
        t = w;
        if (l == 15)
            do l += w = *s++; while (w == 255);
        l += 4;
        if (!t || t > at || l > max - at)
            ende("Kopie falsch");
        for (; l; l--, at++)
            d[at] = d[at - t];
    }
}

int main(int argc, char **argv)
{
    static uint8_t in[8 << 20], out[9 << 20], test[8 << 20];
    struct elf *e = (struct elf *)in;
    struct phdr *p;
    uint32_t n, i, at, m;
    FILE *f;

    if (argc != 3 || !(f = fopen(argv[1], "rb")))
        ende("Aufruf: mkpack kernel.elf kernel.pak");
    n = (uint32_t)fread(in, 1, sizeof in, f);
    fclose(f);
    if (n < sizeof *e || n == sizeof in || memcmp(in, "\177ELF\1\1", 6) ||
        e->phoff != sizeof *e || e->phentsize != sizeof *p ||
        e->phoff + e->phnum * sizeof *p > n)
        ende("kein passender ELF-Kernel");
    p = (struct phdr *)(in + e->phoff);
    at = e->phoff + e->phnum * (uint32_t)sizeof *p;
    for (i = 0; i < e->phnum; i++, p++) {
        if (p->type != 1 || !p->filesz) {
            p->off = p->align = 0;
            continue;
        }
        if (p->off > n || p->filesz > n - p->off)
            ende("Segment ausserhalb der Datei");
        m = packen(in + p->off, p->filesz, out + at);
        if (auspacken(out + at, m, test, p->filesz) != p->filesz ||
            memcmp(test, in + p->off, p->filesz))
            ende("Probe stimmt nicht");
        p->off = at;
        p->align = m;
        at += m;
    }
    e->flags = PACK;
    e->shoff = 0;
    e->shnum = e->shstrndx = 0;
    memcpy(out, in, e->phoff + e->phnum * sizeof *p);
    if (!(f = fopen(argv[2], "wb")) || fwrite(out, 1, at, f) != at || fclose(f))
        ende("Ausgabe");
    printf("Kernel: %u Byte, gepackt %u\n", n, at);
    return 0;
}
