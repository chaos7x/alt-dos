/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * codfuzz.c - fertige Dekoderbloecke (*.COD) mit verfaelschten Filmen unter
 * Linux (32 Bit): jeder Lauf ein eigener Prozess, Arbeitsspeicher, Stapel,
 * Ausgabe und Eingabe so gross wie in AT-DOS und dahinter gesperrt.
 *     gcc -m32 -no-pie -w -O1 -o cf codfuzz.c ../../codec/rd/avi.c
 *     cf BLOCK FILM v|a AB ANZAHL
 * Jede zweite Saat verfaelscht die Datei, die anderen nur, was in den Dekoder
 * geht. Gemeldet wird Saat, Ursache und Stelle im Block (je Stelle einmal).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include "../../codec/codec.h"
#include "../../codec/reader.h"
short RDRENTRY(struct rdr_req *r);
#define MAXW 0x10000000u

static struct { unsigned off; unsigned short sel; } __attribute__((packed)) tgt;
static unsigned char *stk, *work, *in, rb[RD_MINBUF + CODEC_PAD], head[0x7000];
static void *stop, *ssave;
static struct codec_head *h;
static struct rdr_req r;
static struct rdr_track t;
static unsigned hlen, seed, wlen, *shm;

static int call(void *q)
{
    int rc;
    __asm__("pushl %%ebx; pushl %%esi; pushl %%edi; pushl %%ebp; movl %%esp,%1; movl %2,%%esp; lcall *%3; movl %1,%%esp;"
            "popl %%ebp; popl %%edi; popl %%esi; popl %%ebx"
            : "=a"(rc), "+m"(ssave) : "m"(stop), "m"(tgt), "a"(q) : "ecx", "edx", "memory", "cc");
    return rc;
}
/* n Byte, das Ende (auf al gerundet) genau vor einer gesperrten Seite */
static unsigned char *room(unsigned n, unsigned al)
{
    unsigned m = (n + 4095) & ~4095u;
    unsigned char *p = mmap(0, m + 8192, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED)
        _exit(99);
    mprotect(p + 4096, m, PROT_READ | PROT_WRITE);
    return p + 4096 + ((m - n) & ~(al - 1));
}
static void sig(int s, siginfo_t *i, void *v)
{
    ucontext_t *u = v;
    shm[0] = s;
    shm[1] = u->uc_mcontext.gregs[REG_EIP];
    shm[2] = s == SIGALRM ? 0 : (unsigned)i->si_addr;
    shm[3] = (unsigned char *)shm[2] >= stk - 8192 && (unsigned char *)shm[2] < stk;
    _exit(9);
}
static int rd(unsigned fn) { r.fn = fn; return RDRENTRY(&r); }
static void dirt(unsigned char *p, unsigned n)
{
    unsigned k;
    if (!seed || seed & 1 || !n || rand() % 4)
        return;
    for (k = 1 + rand() % 4; k--; )
        p[rand() % 3 ? rand() % n : rand() % (n < 64 ? n : 64)] = rand() % 3 ? rand() : rand() & 1 ? 0 : 255;
}
static void video(void)
{
    static struct codec_vreq q;
    unsigned i, last, left, off, pf, n, rc, runde;
    unsigned char *out;
    memset(&q, 0, sizeof q);
#define VC(f) (q.fn = (f), q.size = sizeof q, q.work = work, call(&q))
    dirt(head, hlen);
    q.in = in + CODEC_PAD; q.inlen = hlen;
    memcpy(q.in, head, hlen);
    q.format = t.format; q.width = t.width; q.height = t.height; q.wlen = wlen;
    q.opt = CV_SSE | (t.flags & RT_PACKET ? 0 : CV_STREAM) | (t.flags & RT_BMIH ? CV_BPP : 0) |
            (t.flags & RT_DTS ? CV_DTS : 0) | CV_ROT(t.rot & 3);
    if (VC(CX_VOPEN) != CR_OK)
        return;
    for (runde = 0; runde < 3; runde++) {
        last = left = off = pf = 0;
        for (n = i = 0; n < 40 && i < 4000; i++) {
            q.opt = rand() % 8 ? 0 : (unsigned[]){ 0, CV_SKIPB, CV_SKIPREF, CV_CATCH, CV_SKIPBI, CV_AHEAD }[rand() % (h->flags & CF_AHEAD ? 6 : 5)];
            q.pts.lo = r.pts.lo; q.pts.hi = 0;
            rc = VC(CX_VDECODE);
            if (rc == CR_END || rc == CR_BAD)
                break;
            if (rc == CR_OK && q.made) {
                n++;
                if (n % 3 == 1) {       /* wie der Player: in Streifen, auch anders gross */
                    static const unsigned char fm[] = { 8, 15, 16, 24, 32 };
                    struct codec_vreq k = q;
                    unsigned b, y;
                    q.dfmt = fm[rand() % 5];
                    b = q.dfmt == 8 ? 1 : q.dfmt < 24 ? 2 : q.dfmt / 8;
                    q.dw = rand() & 1 ? k.width : 1 + rand() % 1152;
                    q.dh = rand() & 1 ? k.height : 1 + rand() % 864;
                    if (q.dw && q.dh && q.dw <= 4096 && q.dh <= 4096) {
                        q.dpitch = (q.dw * b + 3) & ~3;
                        q.rows = q.dh < 16 ? q.dh : 16;
                        out = room(q.dpitch * q.rows, 4);
                        q.outlen = q.dpitch * q.rows;
                        for (y = 0; y + q.rows <= q.dh && y < 64; y += q.rows) {
                            q.y0 = y; q.out = out; VC(CX_VDRAW);
                        }
                        q.y0 = q.dh - q.rows; q.out = out; VC(CX_VDRAW);
                        munmap((void *)(((unsigned)out & ~4095) - 4096), ((q.outlen + 4095) & ~4095) + 8192);
                    }
                    q = k;
                }
                continue;
            }
            if (rc == CR_OK && !(q.opt & CV_AHEAD))
                continue;
            if (last && !left)
                break;
            if (!left) {
                r.bufsize = RD_MINBUF;
                if (rd(RD_NEXT)) r.len = 0;
                pf = r.pflags; left = r.len; off = 0;
                if (pf & CP_LAST || !left) last = 1, pf |= CP_LAST;
                dirt(rb, left);
            }
            memcpy(in + CODEC_PAD, rb + off, left);
            memset(in + CODEC_PAD + left, 0, CODEC_PAD);
            q.in = in + CODEC_PAD; q.inlen = left;
            q.opt = off ? pf & ~CP_PTS : pf; q.pts = r.pts;
            VC(CX_VFEED);
            if (q.used > left) { shm[0] = 100; _exit(9); }
            off += q.used; left -= q.used;
        }
        if (i == 4000 && !seed) fprintf(stderr, "4000 Aufrufe, %u Bilder\n", n);
        if (!seed) fprintf(stderr, "%u Bilder e%u ", n, q.errors);
        r.pts.lo = t.total.lo ? rand() % t.total.lo : 0; r.pts.hi = 0;
        rd(RD_SEEKT);
        VC(CX_VFLUSH);
    }
}
static void audio(void)
{
    static struct codec_req q;
    unsigned n = 0, eof = 0, part = 0, i, idle = 0, runde, made = 0, inl = h->inmin > RD_MINBUF ? h->inmin + RD_MINBUF : 0xA000;
    int rc;
    unsigned char *a = in + CODEC_PAD;
    memset(&q, 0, sizeof q);
    dirt(head, hlen);
    memcpy(a, head, hlen);
    q.fn = CX_OPEN; q.work = work; q.out = room(h->outmax, 16); q.in = a; q.inlen = hlen;
    q.format = t.format; q.rate = t.rate; q.chans = t.chans; q.opt = seed % 5 == 4 ? rand() & 3 : 0;
    if (call(&q))
        return;
    for (runde = 0; runde < 3; runde++) {
        for (i = 0; i < 400; i++) {
            while (!eof && (t.flags & RT_PACKET ? !n : n < h->inmin)) {
                r.bufsize = inl - n > RD_MINBUF ? RD_MINBUF : inl - n;
                if (rd(RD_NEXT) || !r.len) { eof = 1; break; }
                dirt(rb, r.len);
                memcpy(a + n, rb, r.len);
                part = !(r.pflags & CP_END);
                if (seed && !(seed & 1) && !(rand() % 50)) r.len = 1 + rand() % r.len;
                n += r.len;
            }
            memset(a + n, 0, CODEC_PAD);
            q.fn = CX_DECODE; q.in = a; q.inlen = n; q.opt = eof ? CD_LAST : part && t.flags & RT_PACKET ? CD_PART : 0;
            rc = call(&q);
            if (q.used > n) { shm[0] = 100; _exit(9); }
            if (q.made > h->outmax) { shm[0] = 101; _exit(9); }
            made += q.made;
            n -= q.used; memmove(a, a + q.used, n);
            if (rc == CR_END || rc == CR_BAD) break;
            if (!q.used && !q.made) { if (++idle > 8) break; if (rc == CR_MORE && n) n--; } else idle = 0;
        }
        if (!seed) fprintf(stderr, "%u Byte Ton e%u ", made, q.errors);
        n = eof = idle = 0;
        r.pts.lo = t.total.lo ? rand() % t.total.lo : 0; r.pts.hi = 0;
        rd(RD_SEEKT);
        q.fn = CX_FLUSH; call(&q);
    }
}
static void lauf(const char *film, int kind)
{
    static stack_t ss;
    struct sigaction sa;
    unsigned char *d;
    unsigned len, k, i;
    int f = open(film, O_RDONLY), m;
    srand(seed);
    ss.ss_sp = malloc(65536); ss.ss_size = 65536; ss.ss_flags = 0;
    sigaltstack(&ss, 0);
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = sig; sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); sigaction(SIGFPE, &sa, 0);
    sigaction(SIGILL, &sa, 0); sigaction(SIGALRM, &sa, 0); sigaction(SIGTRAP, &sa, 0);
    if (seed & 1) {
        len = lseek(f, 0, SEEK_END);
        d = malloc(len); pread(f, d, len, 0);
        for (k = 1 + rand() % (seed & 2 ? 8 : 300); k--; )
            d[(seed & 4 ? rand() % 4096 : rand()) % len] = rand();
        f = memfd_create("x", 0);
        write(f, d, seed & 8 ? 1 + rand() % len : len);
    }
    memset(&r, 0, sizeof r);
    r.size = sizeof r; r.buf = rb; r.bufsize = RD_MINBUF; r.file = f; r.flags = RO_EXT;
    r.state = calloc(1, 65536);
    alarm(20);
    if (rd(RD_OPEN)) return;
    for (i = 0; i < r.ntracks; i++) {
        r.track = i;
        if (rd(RD_TRACK)) return;
        t = *(struct rdr_track *)rb;
        if (t.kind == kind) break;
    }
    if (i == r.ntracks) { if (!seed) fprintf(stderr, "Spur fehlt\n"); return; }
    hlen = r.len; memcpy(head, rb + r.off, hlen);
    r.mask = 1UL << i;
    h = (void *)CODEC_BASE;
    wlen = h->work;
    if (kind == RK_VIDEO && h->size > CODEC_HEADMORE && h->wpix) {
        unsigned long long z = h->work + (unsigned long long)h->wpix * t.width * t.height;
        wlen = z > MAXW ? MAXW : z;     /* so wie apps/medlib.c              */
        if (wlen < h->work + 0x100000) wlen = h->work + 0x100000;
    }
    work = room(wlen, 16);
    stk = room(h->stack, 16); stop = stk + (h->stack & ~15);
    in = room(0x10000 + RD_MINBUF + 2 * CODEC_PAD, 16);
    tgt.off = h->entry;
    __asm__("mov %%cs,%0" : "=r"(tgt.sel));
    kind == RK_VIDEO ? video() : audio();
}
int main(int c, char **v)
{
    unsigned a = atoi(v[4]), n = atoi(v[5]), i, k, ns = 0, bad = 0;
    static unsigned seen[256];
    int f = open(v[1], O_RDONLY), st;
    struct codec_head kh;
    read(f, &kh, sizeof kh);
    i = kh.size > CODEC_HEADMIN && kh.image ? kh.image : lseek(f, 0, SEEK_END);
    if (mmap((void *)CODEC_BASE, (i + 4095) & ~4095, 7, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED)
        return 2;
    pread(f, (void *)CODEC_BASE, i, 0);
    shm = mmap(0, 4096, 3, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    for (i = a; i < a + n; i++) {
        seed = i;
        memset(shm, 0, 64);
        if (!fork()) { lauf(v[2], v[3][0] == 'v' ? RK_VIDEO : RK_AUDIO); _exit(0); }
        wait(&st);
        if (!st) continue;
        bad++;
        for (k = 0; k < ns && seen[k] != shm[1]; k++) ;
        if (k < ns || ns == 256) continue;
        seen[ns++] = shm[1];
        printf("%s %s Saat %u: Signal %u bei %06X (Zugriff %08X%s) st %X\n", v[1], v[2], i, shm[0],
               shm[1] - (unsigned)CODEC_BASE, shm[2], shm[3] ? ", STAPEL VOLL" : "", st);
        fflush(stdout);
    }
    printf("%s %s %s: %u von %u Laeufen mit Fehler, %u Stellen\n", v[1], v[2], v[3], bad, n, ns);
    return bad != 0;
}
