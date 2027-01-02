/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * rdfile.h - Lesen aus der Datei fuer MPEG.RDR und AVI.RDR (docs/MEDIEN.md).
 * Der Leser fragt viele kleine Stuecke hintereinander ab (Paketkopf, Paket,
 * naechster Kopf). Jedes einzeln zu holen kostet am Netzlaufwerk je einen
 * Auftrag an den Server; darum holt rdf() beim Weiterlesen 16 KB am Stueck
 * (so viel fasst ein SMB-Auftrag), nach einem Sprung nur das Verlangte.
 *
 * Mit RDSLOTS n hat der Leser n solche Stuecke zugleich und holt immer ganze: in
 * MP4 liegen Bild, Ton und Tabellen weit auseinander, und er wechselt staendig.
 * Mit einem Stueck war jedes Tonpaket von 300 Byte ein eigener Auftrag, bei 10 ms
 * Laufzeit kam das Netz auch fuer einen Film von 2 Mbit/s nicht nach.
 *
 * Mit RD_BIG liest er ausserdem nur glatte Stuecke zu 16 KB hintereinander: genau
 * dann hat SMBCLI schon die naechsten unterwegs (bis zwoelf), sonst kostet jeder
 * Zugriff eine volle Laufzeit und ein UHD-Film kommt nie nach.
 *
 * Zweimal einbinden: vor struct st (die das Feld f, struct rdfile, braucht) und
 * noch einmal hinter S und BUF; FEND nennt die Dateilaenge.
 *
 * Ueber 4 GB (RD_BIG, ab 6.10): Stellen bleiben 32 Bit, zaehlen aber ab einer
 * Grundstelle (bh:bl, 64 Bit), die rdbase() setzt; FEND ist dann das Ende von
 * dort aus. Hoeher als 4 GB ueber der Grundstelle sieht der Leser nicht, er rueckt
 * sie beim Lesen nach.
 */
#ifndef RDFILE_H
#define RDFILE_H
#define RA      16384U
#define RAGAP   8192U                   /* so weit voraus gilt als weiter    */
#ifndef RDSLOTS
#define RDSLOTS 1
#endif
struct rdfile {
    unsigned short h, pace;             /* Datei; wie in struct rdr_req      */
    u32 fp[2];                          /* fuer FAPI                         */
    u32 last;                           /* Ende des letzten Stuecks (untere
                                           Haelfte ab Dateianfang)           */
    u32 at[RDSLOTS], ah[RDSLOTS];       /* Stelle von b[i] ab Dateianfang    */
    u32 bl, bh;                         /* Grundstelle                       */
    u32 zl, zh;                         /* Dateilaenge                       */
    unsigned short n[RDSLOTS], used[RDSLOTS], tick; /* Fuellung; zuletzt gebraucht */
    u8  b[RDSLOTS][RA];
};
#else

#if defined(__linux__)
#include <unistd.h>
#include <string.h>
static unsigned rdraw(S *s, u32 pos, void *p, unsigned n)
{
    long k = pread(s->f.h, p, n, ((unsigned long long)s->f.bh << 32 | s->f.bl) + pos);
    return k < 0 ? 0 : (unsigned)k;
}
static u32 fsize(S *s)
{
    unsigned long long z = lseek(s->f.h, 0, SEEK_END);
    s->f.zl = (u32)z;
    s->f.zh = (u32)(z >> 32);
    return s->f.zh ? 0xFFFF0000UL : s->f.zl;
}
#define rdcopy(d, q, n) memcpy(d, q, n)
#elif defined(FAPI32)                   /* 7.x: mit 64-Bit-Stelle            */
static unsigned rdraw(S *s, u32 pos, void *p, unsigned n)
{
    u32 a = s->f.bl + pos, t = 0;
    int k;
    if (pos >= FEND)
        return 0;
    if (s->f.pace)
        t = DosQTicks();
    k = nk5(NK_READ, s->f.h, (u32)p, n, a, s->f.bh + (a < pos));
    if (s->f.pace && (t = DosQTicks() - t) != 0)
        DosSleep((t > 50 ? 50 : t) * 10 * s->f.pace);
    return k < 0 ? 0 : (unsigned)k;
}
static u32 fsize(S *s)
{
    struct nk_fileinfo i;
    if (nk2(NK_FILEINFO, s->f.h, &i))
        return 0;
    s->f.zl = i.size_lo;
    s->f.zh = i.size_hi;
    return s->f.zh ? 0xFFFF0000UL : s->f.zl;
}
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
#define F_SEEKL 0x78                    /* FAPI_SEEKL (6.10)                 */
static unsigned rdraw(S *s, u32 pos, void __far *p, unsigned n)
{
    unsigned i, t;
    if (pos >= FEND)
        return 0;
    s->f.fp[0] = pos + s->f.bl;
    s->f.fp[1] = s->f.bh + (s->f.fp[0] < pos);
    if (far_(s->f.fp[1] ? F_SEEKL : F_SEEK, FP_S(s), s->f.h, FP_O(s->f.fp), 0))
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
    s->f.fp[0] = s->f.fp[1] = 0;
    if (far_(F_SEEKL, FP_S(s), s->f.h, FP_O(s->f.fp), 2)) {
        s->f.fp[0] = s->f.fp[1] = 0;
        if (far_(F_SEEK, FP_S(s), s->f.h, FP_O(s->f.fp), 2))
            return 0;
    }
    s->f.zl = s->f.fp[0];
    s->f.zh = s->f.fp[1];
    return s->f.zh ? 0xFFFF0000UL : s->f.zl;
}
#endif

static unsigned rdf(S *s, u32 pos, BUF *p, unsigned n)
{
    unsigned got = 0, k, o, i;
#if RDSLOTS > 1
    unsigned j;
#endif
    u32 a;
    while (got < n) {
        a = pos + s->f.bl;
        for (i = 0; i < RDSLOTS; i++)
            if (a - s->f.at[i] < s->f.n[i] &&
                s->f.bh + (a < pos) == s->f.ah[i] + (a < s->f.at[i]))
                break;
        if (i < RDSLOTS) {
            o = (unsigned)(a - s->f.at[i]);
            k = s->f.n[i] - o;
            if (k > n - got)
                k = n - got;
            rdcopy(p + got, s->f.b[i] + o, k);
            s->f.used[i] = ++s->f.tick;
#ifdef RD_BIG
        } else if (n - got >= RA && !((unsigned)pos & RA - 1)) {
            k = rdraw(s, pos, p + got, RA);     /* ganzes Stueck ohne Umweg   */
            if (!k)
                break;
        } else {
#else
        } else if (a - s->f.last < RAGAP && n - got < RA) {
#endif
            i = 0;
#if RDSLOTS > 1
            for (j = 1; j < RDSLOTS; j++)        /* am laengsten unbenutzt */
                if ((unsigned short)(s->f.tick - s->f.used[j]) > (unsigned short)(s->f.tick - s->f.used[i]))
                    i = j;
#endif
            o = (unsigned)pos & 511;    /* bis zur naechsten 16-KB-Grenze (die
                                           Grundstelle ist durch 64 KB teilbar) */
#ifdef RD_BIG                           /* ganzes Stueck: das Paket davor oder der
                                           Kopf der Tabelle wird auch gebraucht */
            o = (unsigned)pos & RA - 1;
#endif
            s->f.at[i] = a - o;
            s->f.ah[i] = s->f.bh + (a < pos);
            s->f.used[i] = ++s->f.tick;
            k = RA - ((unsigned)s->f.at[i] & RA - 1);
            s->f.n[i] = (unsigned short)rdraw(s, pos - o, s->f.b[i], k);
            if (o >= s->f.n[i])
                break;
            continue;
#ifndef RD_BIG
        } else {
            k = rdraw(s, pos, p + got, n - got);
            pos += k;
            got += k;
            break;
#endif
        }
        pos += k;
        got += k;
    }
    s->f.last = pos + s->f.bl;
    return got;
}
#ifdef RD_BIG
/* Grundstelle (durch 64 KB teilbar) setzen: FEND zieht mit, Stellen der Rufer
   nicht */
static void rdbase(S *s, u32 lo, u32 hi)
{
    u32 d, e;
    s->f.bl = lo;
    s->f.bh = hi;
    d = s->f.zl - lo;
    e = s->f.zh - hi - (s->f.zl < lo);
    FEND = e >> 31 ? 0 : e || d > 0xFFFF0000UL ? 0xFFFF0000UL : d;
}
/* Grundstelle fuer die Stelle hi:lo waehlen -> Stelle von dort aus */
static u32 rdgo(S *s, u32 lo, u32 hi)
{
    if (!hi && lo < 0x40000000UL) {
        rdbase(s, 0, 0);
        return lo;
    }
    rdbase(s, lo & 0xFFFF0000UL, hi);
    return lo & 0xFFFF;
}
/* beim Weiterlesen: um so viel nachgerueckt (0 = noch nicht noetig) */
static u32 rdroll(S *s, u32 pos)
{
    if (pos < 0x80000000UL)
        return 0;
    pos &= 0xFFFF0000UL;
    rdbase(s, s->f.bl + pos, s->f.bh + (s->f.bl + pos < pos));
    return pos;
}
#endif
#endif
