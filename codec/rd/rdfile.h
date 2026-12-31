/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * rdfile.h - Lesen aus der Datei fuer MPEG.RDR und AVI.RDR (docs/MEDIEN.md).
 * Der Leser fragt viele kleine Stuecke hintereinander ab (Paketkopf, Paket,
 * naechster Kopf). Jedes einzeln zu holen kostet am Netzlaufwerk je einen
 * Auftrag an den Server; darum holt rdf() beim Weiterlesen 16 KB am Stueck
 * (so viel fasst ein SMB-Auftrag), nach einem Sprung nur das Verlangte.
 *
 * Zweimal einbinden: vor struct st (die das Feld f, struct rdfile, braucht) und
 * noch einmal hinter S und BUF; FEND nennt die Dateilaenge.
 */
#ifndef RDFILE_H
#define RDFILE_H
#define RA      16384U
#define RAGAP   8192U                   /* so weit voraus gilt als weiter    */
struct rdfile {
    unsigned short h, pace;             /* Datei; wie in struct rdr_req      */
    u32 fp;                             /* fuer FAPI                         */
    u32 last;                           /* Ende des letzten Stuecks          */
    u32 at;                             /* Stelle von b[0]                   */
    unsigned short n;
    u8  b[RA];
};
#else

#if defined(__linux__)
#include <unistd.h>
#include <string.h>
static unsigned rdraw(S *s, u32 pos, void *p, unsigned n)
{
    long k = pread(s->f.h, p, n, pos);
    return k < 0 ? 0 : (unsigned)k;
}
static u32 fsize(S *s) { return (u32)lseek(s->f.h, 0, SEEK_END); }
#define rdcopy(d, q, n) memcpy(d, q, n)
#else
static unsigned far_(unsigned fn, unsigned sel, unsigned a1, unsigned a2, unsigned a3);
#pragma aux far_ = "push ds" "mov ds,si" \
    0x9A 0x00 0x00 0x23 0x00 "pop ds" \
    __parm [__ax] [__si] [__bx] [__cx] [__dx] __value [__ax] __modify [__bx __cx __dx __si];
static void rdcopy(void __far *d, void __far *q, unsigned n);
#pragma aux rdcopy = "push ds" "mov ds,dx" "cld" "shr cx,1" "rep movsw" \
    "adc cx,cx" "rep movsb" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify [__si __di __cx];
#define FP_S(p) ((unsigned)((unsigned long)(void __far *)(p) >> 16))
#define FP_O(p) ((unsigned)(unsigned long)(void __far *)(p))
#define F_SLEEP 0x04                    /* FAPI_SLEEP, FAPI_READ, FAPI_SEEK, */
#define F_READ  0x0F                    /* FAPI_QTICKS (fapi_abi.h)          */
#define F_SEEK  0x2C
#define F_TICKS 0x50
static unsigned rdraw(S *s, u32 pos, void __far *p, unsigned n)
{
    unsigned i, t;
    s->f.fp = pos;
    if (pos >= FEND || far_(F_SEEK, FP_S(&s->f.fp), s->f.h, FP_O(&s->f.fp), 0))
        return 0;
    if (s->f.pace)
        t = far_(F_TICKS, FP_S(s), 0, 0, 0);
    i = far_(F_READ, FP_S(p), s->f.h, FP_O(p), n);
    if (s->f.pace && (t = far_(F_TICKS, FP_S(s), 0, 0, 0) - t) != 0)
        far_(F_SLEEP, FP_S(s), (t > 50 ? 50 : t) * 10 * s->f.pace, 0, 0);
    return i > n ? 0 : i;
}
static u32 fsize(S *s)
{
    s->f.fp = 0;
    return far_(F_SEEK, FP_S(&s->f.fp), s->f.h, FP_O(&s->f.fp), 2) ? 0 : s->f.fp;
}
#endif

static unsigned rdf(S *s, u32 pos, BUF *p, unsigned n)
{
    unsigned got = 0, k, o;
    while (got < n) {
        if (pos >= s->f.at && pos - s->f.at < s->f.n) {
            o = (unsigned)(pos - s->f.at);
            k = s->f.n - o;
            if (k > n - got)
                k = n - got;
            rdcopy(p + got, s->f.b + o, k);
        } else if (pos - s->f.last < RAGAP && n - got < RA) {
            s->f.at = pos & ~511UL;     /* bis zur naechsten 16-KB-Grenze    */
            k = RA - ((unsigned)s->f.at & RA - 1);
            s->f.n = (unsigned short)rdraw(s, s->f.at, s->f.b, k);
            if (pos - s->f.at >= s->f.n)
                break;
            continue;
        } else {
            k = rdraw(s, pos, p + got, n - got);
            pos += k;
            got += k;
            break;
        }
        pos += k;
        got += k;
    }
    s->f.last = pos;
    return got;
}
#endif
