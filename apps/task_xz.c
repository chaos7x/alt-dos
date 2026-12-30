/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * XZ.EXE / UNXZ.EXE / XZCAT.EXE - Dateien im .xz-Format packen und
 * entpacken, Bedienung wie xz von Linux. Eigene Umsetzung nach der
 * Formatbeschreibung (xz-file-format.txt von Lasse Collin und Igor Pavlov,
 * gemeinfrei); LZMA2 aus lzma.c und lzmaenc.c.
 *
 *   XZ [-z|-d|-t|-l] [-c] [-k] [-f] [-v] [-q] [-0..-9] [Datei...]
 *   UNXZ = XZ -d, XZCAT = XZ -dc (beide ohne den Packer uebersetzt)
 *
 * Ohne Datei: Standardeingabe -> Standardausgabe. Gelesen werden auch
 * mehrere Stroeme und Bloecke, Fuellnullen, die Filter BCJ (x86) und Delta
 * und das alte .lzma-Format; Pruefsummen CRC32, CRC64 und SHA-256.
 * Geschrieben wird ein Block mit CRC64 (wie xz, abzuschalten mit
 * --check=crc32|none).
 *
 * Woerterbuch groesser als der freie Speicher: weit zurueckliegende Stellen
 * kommen aus der Ausgabedatei selbst; geht das nicht (Pipe, -t, Filter),
 * aus einer Zwischendatei.
 */
#include "fapi.h"
#include "util.h"
#include "arcutil.h"
#include "lzma.h"
#include "lzmaenc.h"
#include "crypto.h"
#include "flist.h"

static char args[FAPI_ARGLEN], spec[FAPI_PATHLEN], dir[FAPI_PATHLEN], pat[FAPI_PATHLEN];
static char tgt[FAPI_PATHLEN], tname[FAPI_PATHLEN];
static int o_d, o_c, o_k, o_f, o_l, o_t, o_v, o_q;
#ifndef DECONLY
static int level = 6, chk = 4;
#endif
static unsigned hin, hout, errors, nfiles;
static unsigned long osize, isize;      /* entpackte, gepackte Groesse   */
static int rderr;                       /* Lesefehler in der Quelle      */
#define X_READ   -26

static void out(const char *s)
{
    if (o_c && s)                       /* Daten gehen nach STDOUT       */
        DosWrite(STDERR, s, slen(s));
    else if (s)
        puts(s);
}

static void say(const char *a, const char *b, const char *c)
{
    out(a);
    out(b);
    out(c);
}

static unsigned rd(unsigned char *b, unsigned n)
{
    unsigned r = DosRead(hin, b, n);
    if (FAPI_FAILED(r)) {
        rderr = 1;                      /* nicht mit dem Ende verwechseln */
        return 0;
    }
    return r;
}

static int wr(const unsigned char *p, unsigned n)
{
    unsigned k;
    while (n) {                         /* in Stuecken (Kernel/Pipes)    */
        k = n > 4096 ? 4096 : n;
        if (DosWrite(hout, p, k) != k)
            return 1;
        p += k;
        n -= k;
    }
    return 0;
}

static int seek(unsigned h, unsigned long p)
{
    static unsigned long sp;
    sp = p;
    return FAPI_FAILED(DosSeek(h, &sp));
}

static unsigned long get32(const unsigned char *p)
{
    return p[0] | ((unsigned)p[1] << 8) | ((unsigned long)p[2] << 16) |
           ((unsigned long)p[3] << 24);
}

/* ---- Pruefsummen --------------------------------------------------------- */
#define CK_NONE   0
#define CK_CRC32  1
#define CK_CRC64  4
#define CK_SHA256 10

struct u64 { unsigned long lo, hi; };
static struct u64 t64[256], c64;
static unsigned long c32;
static struct sha256 sha;
static int t64ok;

static void ck_init(int kind)
{
    unsigned i, k, b;
    unsigned long lo, hi;
    if (kind == CK_CRC64 && !t64ok) {
        for (i = 0; i < 256; i++) {
            lo = i;
            hi = 0;
            for (k = 0; k < 8; k++) {
                b = (unsigned)lo & 1;
                lo = (lo >> 1) | (hi << 31);
                hi >>= 1;
                if (b) {                /* C96C5795D7870F42h             */
                    lo ^= 0xD7870F42UL;
                    hi ^= 0xC96C5795UL;
                }
            }
            t64[i].lo = lo;
            t64[i].hi = hi;
        }
        t64ok = 1;
    }
    c32 = 0;
    c64.lo = c64.hi = 0xFFFFFFFFUL;
    if (kind == CK_SHA256)
        sha256_init(&sha);
}

static void ck_add(int kind, const unsigned char *p, unsigned n)
{
    if (kind == CK_CRC32)
        c32 = lm_crc32(c32, p, n);
    else if (kind == CK_SHA256)
        sha256_add(&sha, p, n);
    else if (kind == CK_CRC64) {
        unsigned long lo = c64.lo, hi = c64.hi;
        struct u64 *t;
        while (n--) {
            t = &t64[(unsigned char)((unsigned)lo ^ *p++)];
            lo = ((lo >> 8) | (hi << 24)) ^ t->lo;
            hi = (hi >> 8) ^ t->hi;
        }
        c64.lo = lo;
        c64.hi = hi;
    }
}

static unsigned ck_size(int kind)       /* Laenge nach der Art (Kopf)    */
{
    return !kind ? 0 : kind < 4 ? 4 : kind < 7 ? 8 : kind < 10 ? 16 : kind < 13 ? 32 : 64;
}

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static void ck_end(int kind, unsigned char *out)
{
    if (kind == CK_CRC32)
        put32(out, c32);
    else if (kind == CK_CRC64) {
        put32(out, ~c64.lo);
        put32(out + 4, ~c64.hi);
    } else if (kind == CK_SHA256)
        sha256_end(&sha, out);
}

static const unsigned char magic[6] = { 0xFD, '7', 'z', 'X', 'Z', 0 };

/* ---- packen -------------------------------------------------------------- */
#ifndef DECONLY
static unsigned char hb[48];
#define xb       ((unsigned char *)(lm_pr + LM_PR_XB))
#define XBSZ     4096

static unsigned vli(unsigned char *p, unsigned long v)
{
    unsigned n = 0;
    while (v >= 0x80) {
        p[n++] = (unsigned char)((unsigned)v | 0x80);
        v >>= 7;
    }
    p[n++] = (unsigned char)v;
    return n;
}

static int pack(void)
{
    unsigned n, k, i;
    unsigned long unp;

    rderr = 0;
    for (i = 0; i < 6; i++)
        hb[i] = magic[i];
    hb[6] = 0;
    hb[7] = (unsigned char)chk;
    put32(hb + 8, lm_crc32(0, hb + 6, 2));
    if (wr(hb, 12))
        return LM_EWRITE;
    isize = 12;
    osize = 0;
    unp = 0;
    n = rd(xb, XBSZ);
    if (n) {                            /* leere Eingabe: kein Block     */
        for (k = 12, i = (unsigned)(lme_dict >> 12); i > 1; i >>= 1)
            k++;
        hb[0] = 2;                      /* (2 + 1) * 4 Byte Kopf         */
        hb[1] = 0;                      /* ein Filter, ohne Groessen     */
        hb[2] = 0x21;                   /* LZMA2                         */
        hb[3] = 1;
        hb[4] = (unsigned char)(2 * (k - 12));
        hb[5] = hb[6] = hb[7] = 0;
        put32(hb + 8, lm_crc32(0, hb, 8));
        if (wr(hb, 12))
            return LM_EWRITE;
        lme_begin(level);
        ck_init(chk);
        do {
            ck_add(chk, xb, n);
            osize += n;
            if (lme_feed(xb, n))
                return LM_EWRITE;
        } while ((n = rd(xb, XBSZ)) != 0);
        if (lme_end())
            return LM_EWRITE;
        unp = 12 + lme_nout;
        for (k = 0; (unp + k) & 3; k++)
            hb[k] = 0;
        ck_end(chk, hb + k);
        if (wr(hb, k + ck_size(chk)))
            return LM_EWRITE;
        isize += unp + k + ck_size(chk);
        unp += ck_size(chk);
    }
    hb[0] = 0;                          /* Verzeichnis                   */
    hb[1] = unp ? 1 : 0;
    n = 2;
    if (unp) {
        n += vli(hb + n, unp);
        n += vli(hb + n, osize);
    }
    while (n & 3)
        hb[n++] = 0;
    put32(hb + n, lm_crc32(0, hb, n));
    n += 4;
    put32(hb + n + 4, (n >> 2) - 1);    /* Schluss                       */
    hb[n + 8] = 0;
    hb[n + 9] = (unsigned char)chk;
    put32(hb + n, lm_crc32(0, hb + n + 4, 6));
    hb[n + 10] = 'Y';
    hb[n + 11] = 'Z';
    isize += n + 12;
    if (rderr)
        return X_READ;
    return wr(hb, n + 12) ? LM_EWRITE : 0;
}
#endif

/* ---- entpacken: Ausgabe -------------------------------------------------- */
#define X_FMT    -20                    /* kein xz-Format                */
#define X_CRC    -21                    /* Pruefsumme falsch             */
#define X_FILT   -22                    /* unbekannter Filter            */
#define X_CHECK  -23                    /* unbekannte Pruefsummenart     */
#define X_TRAIL  -24                    /* Rest hinter den Daten         */
#define X_BIG    -25                    /* ueber 4 GB                    */

static int ckind;
static unsigned long bout, bbase;       /* Block: erzeugt (vor Filter), Anfang in hout */
static unsigned htmp = 0xFFFF, hback;

static int put_final(const unsigned char *p, unsigned n)
{
    ck_add(ckind, p, n);
    osize += n;
    return o_t ? 0 : wr(p, n);
}

/* Filter: bis zu drei vor LZMA2, in der Reihenfolge des Entpackens */
#define NFLT 3
struct flt {
    unsigned kind, dist, fn, st;        /* 1 BCJ x86, 2 Delta            */
    unsigned long ip;
    unsigned char hpos, hist[256], b[1024 + 8];
};
static struct flt fl[NFLT];
static unsigned nfl;

/* Nicht verschachtelt aufgerufen: jede Stufe ruft die naechste, hoechstens
   drei tief; die Puffer liegen in fl[]. */
static int flt_put(unsigned i, const unsigned char *p, unsigned n)
{
    struct flt *f = &fl[i];
    unsigned k, j;
    if (i == nfl)
        return put_final(p, n);
    while (n) {
        k = 1024 - f->fn;
        if (k > n)
            k = n;
        for (j = 0; j < k; j++)
            f->b[f->fn + j] = p[j];
        f->fn += k;
        p += k;
        n -= k;
        if (f->kind == 2) {
            delta_dec(f->b, f->fn, f->dist, f->hist, &f->hpos);
            k = f->fn;
        } else {
            if (f->fn < 1024)
                return 0;
            k = bcj_x86(f->b, f->fn, f->ip, &f->st, 0);
            f->ip += k;
        }
        if (flt_put(i + 1, f->b, k))
            return 1;
        for (j = k; j < f->fn; j++)
            f->b[j - k] = f->b[j];
        f->fn -= k;
    }
    return 0;
}

static int flt_end(void)
{
    unsigned i, k;
    for (i = 0; i < nfl; i++)
        if (fl[i].kind == 1 && fl[i].fn) {
            k = fl[i].fn;
            bcj_x86(fl[i].b, k, fl[i].ip, &fl[i].st, 0);
            fl[i].fn = 0;
            if (flt_put(i + 1, fl[i].b, k))
                return 1;
        }
    return 0;
}

static int lz_out(const unsigned char *p, unsigned n)
{
    if (htmp != 0xFFFF && DosWrite(htmp, p, n) != n)
        return 1;
    bout += n;
    return flt_put(0, p, n);
}

static int lz_back(unsigned long pos, unsigned char *b, unsigned n)
{
    int bad = seek(hback, pos + bbase) || DosRead(hback, b, n) != n;
    return seek(hback, bout + bbase) || bad;
}

/* Woerterbuch d Bytes; reicht der Speicher nicht, Rueckgriff einrichten */
static int ring(unsigned long d, unsigned long us)
{
    int rc;
    if (us != LM_UNKNOWN && d > us)
        d = us;
    if (d < 4096)
        d = 4096;
    rc = lm_ring(d);
    if (rc)
        return rc;
    lm_back = 0;
    bout = 0;
    if (lm_rsize >= d)
        return 0;
    if (!o_t && hout != STDOUT && !nfl) {   /* aus der Ausgabedatei      */
        hback = hout;
        bbase = osize;
    } else {
        if (FAPI_FAILED(DosGetEnv("TEMP", tname, sizeof(tname))) || !tname[0])
            scopy(tname, ".", sizeof(tname));
        if (tname[slen(tname) - 1] != '\\')
            scat(tname, "\\", sizeof(tname));
        scat(tname, "XZ$$$$$$.TMP", sizeof(tname));
        htmp = DosCreate(tname);
        if (!FAPI_FAILED(htmp)) {
            DosClose(htmp);
            htmp = DosOpenRW(tname);
        }
        if (FAPI_FAILED(htmp)) {
            say("xz: ", tname, ": Zwischendatei geht nicht\r\n");
            htmp = 0xFFFF;
            return LM_EWRITE;
        }
        hback = htmp;
        bbase = 0;
    }
    lm_back = lz_back;
    return 0;
}

static void ring_end(void)
{
    lm_ring_free();
    if (htmp != 0xFFFF) {
        DosClose(htmp);
        DosDelete(tname);
        htmp = 0xFFFF;
    }
}

/* ---- entpacken: Huelle --------------------------------------------------- */
static unsigned char kb[1024];
static unsigned kn;                     /* schon in kb                   */
static unsigned long icrc;              /* CRC-32 des Verzeichnisses     */

/* n Bytes nach kb; 0 = ok */
static int need(unsigned n)
{
    int c;
    for (kn = 0; kn < n; kn++) {
        if ((c = lm_getc()) < 0)
            return LM_EEOF;
        kb[kn] = (unsigned char)c;
    }
    return 0;
}

/* Zahl aus kb ab *p (Ende lim) bzw. mit p == 0 aus dem Strom */
static int get_vli(unsigned *p, unsigned lim, unsigned long *v)
{
    unsigned s, b;
    unsigned char c1;
    int c;
    *v = 0;
    for (s = 0; s < 63; s += 7) {
        if (p) {
            if (*p >= lim)
                return LM_EDATA;
            b = kb[(*p)++];
        } else {
            if ((c = lm_getc()) < 0)
                return LM_EEOF;
            c1 = (unsigned char)c;
            icrc = lm_crc32(icrc, &c1, 1);
            b = (unsigned)c;
        }
        if (s < 28)
            *v |= (unsigned long)(b & 0x7F) << s;
        else if (s == 28 ? (b & 0x70) : (b & 0x7F))
            return X_BIG;
        else if (s == 28)
            *v |= (unsigned long)(b & 0x0F) << 28;
        if (!(b & 0x80))
            return 0;
    }
    return LM_EDATA;
}

static int block(unsigned hs, unsigned long *unp)
{
    unsigned i, p, nf, j;
    unsigned long cs = LM_UNKNOWN, us = LM_UNKNOWN, id, ps, d = 0, start, o0 = osize, used;
    unsigned char prop = 0, calc[32];
    static unsigned char sum[32];
    int rc;

    start = lm_pos() - 1;               /* Laengenbyte gehoert dazu      */
    hs = (hs + 1) << 2;
    kb[0] = (unsigned char)((hs >> 2) - 1);
    for (i = 1; i < hs; i++) {
        rc = lm_getc();
        if (rc < 0)
            return LM_EEOF;
        kb[i] = (unsigned char)rc;
    }
    if (lm_crc32(0, kb, hs - 4) != get32(kb + hs - 4))
        return X_CRC;
    if (kb[1] & 0x3C)
        return X_FILT;
    nf = (kb[1] & 3) + 1;
    p = 2;
    if ((kb[1] & 0x40) && (rc = get_vli(&p, hs - 4, &cs)) != 0)
        return rc;
    if ((kb[1] & 0x80) && (rc = get_vli(&p, hs - 4, &us)) != 0)
        return rc;
    nfl = nf - 1;
    for (i = 0; i < nf; i++) {
        if ((rc = get_vli(&p, hs - 4, &id)) != 0 || (rc = get_vli(&p, hs - 4, &ps)) != 0)
            return rc == X_BIG ? X_FILT : rc;
        if (ps > (unsigned long)(hs - 4 - p))
            return LM_EDATA;
        if (i == nf - 1) {
            if (id != 0x21 || ps != 1)
                return X_FILT;
            prop = kb[p];
            if (prop > 40)
                return LM_EDATA;
            d = prop == 40 ? 0xFFFFFFFFUL : (unsigned long)(2 | (prop & 1)) << (prop / 2 + 11);
        } else {
            struct flt *f = &fl[nf - 2 - i];    /* letzter zuerst        */
            f->fn = f->st = 0;
            f->ip = 0;
            f->hpos = 0;
            for (j = 0; j < 256; j++)
                f->hist[j] = 0;
            if (id == 4 && (ps == 0 || ps == 4)) {
                f->kind = 1;
                if (ps)
                    f->ip = get32(kb + p);
            } else if (id == 3 && ps == 1) {
                f->kind = 2;
                f->dist = kb[p] + 1;
            } else
                return X_FILT;
        }
        p += (unsigned)ps;
    }
    if ((rc = ring(d, us)) != 0) {
        ring_end();
        return rc;
    }
    ck_init(ckind);
    lm_write = lz_out;
    lm_keep = 1;
    rc = lm_decode(LM_LZMA2, &prop, 1, LM_UNKNOWN);
    if (!rc && flt_end())
        rc = LM_EWRITE;
    ring_end();
    if (rc)
        return rc;
    used = lm_pos() - start;
    if ((us != LM_UNKNOWN && us != osize - o0) || (cs != LM_UNKNOWN && cs != used - hs))
        return LM_EDATA;
    for (i = (unsigned)used; i & 3; i++) {
        rc = lm_getc();
        if (rc)
            return rc < 0 ? LM_EEOF : LM_EDATA;
    }
    j = ck_size(ckind);
    if ((rc = need(j)) != 0)
        return rc;
    if (j) {
        ck_end(ckind, sum);
        for (i = 0; i < j; i++) {
            calc[i & 31] = sum[i];
            if (calc[i & 31] != kb[i])
                return X_CRC;
        }
    }
    *unp = used + j;
    return 0;
}

/* einen Strom ab dem Kopf (die ersten sechs Bytes sind gelesen) */
static int stream(void)
{
    unsigned long unp, usum = 0, osum = 0, nb = 0, n, a, b, o0 = osize, start;
    unsigned i, c1;
    unsigned char z = 0;
    int c, rc;

    if ((rc = need(6)) != 0)
        return rc;
    if (lm_crc32(0, kb, 2) != get32(kb + 2))
        return X_CRC;
    if (kb[0] || (kb[1] & 0xF0))
        return X_CHECK;
    ckind = kb[1];
    if (ckind != CK_NONE && ckind != CK_CRC32 && ckind != CK_CRC64 && ckind != CK_SHA256)
        return X_CHECK;
    c1 = kb[1];
    for (;;) {
        if ((c = lm_getc()) < 0)
            return LM_EEOF;
        if (!c)
            break;
        if ((rc = block((unsigned)c, &unp)) != 0)
            return rc;
        usum += unp;
        nb++;
    }
    start = lm_pos() - 1;               /* Verzeichnis                   */
    icrc = lm_crc32(0, &z, 1);
    if ((rc = get_vli(0, 0, &n)) != 0)
        return rc;
    if (n != nb)
        return LM_EDATA;
    while (n--) {
        if ((rc = get_vli(0, 0, &a)) != 0 || (rc = get_vli(0, 0, &b)) != 0)
            return rc;
        usum -= a;
        osum += b;
    }
    if (usum || osum != osize - o0)
        return LM_EDATA;
    while ((unsigned)(lm_pos() - start) & 3) {
        if ((c = lm_getc()) != 0)
            return c < 0 ? LM_EEOF : LM_EDATA;
        icrc = lm_crc32(icrc, &z, 1);
    }
    if ((rc = need(4)) != 0)
        return rc;
    if (get32(kb) != icrc)
        return X_CRC;
    a = lm_pos() - start;               /* Laenge des Verzeichnisses     */
    if ((rc = need(12)) != 0)
        return rc;
    if (lm_crc32(0, kb + 4, 6) != get32(kb))
        return X_CRC;
    i = kb[10] == 'Y' && kb[11] == 'Z' && !kb[8] && kb[9] == c1;
    return i && get32(kb + 4) == (a >> 2) - 1 ? 0 : LM_EDATA;
}

/* altes .lzma-Format: 5 Byte Eigenschaften, 8 Byte Groesse (kb[0..5] da) */
static int alone(void)
{
    static unsigned char pp[5];
    unsigned i;
    unsigned long us, d;
    int c, rc;
    for (i = 6; i < 13; i++) {
        if ((c = lm_getc()) < 0)
            return X_FMT;
        kb[i] = (unsigned char)c;
    }
    us = get32(kb + 5);
    if (kb[0] >= 225 || (get32(kb + 9) && (get32(kb + 9) != 0xFFFFFFFFUL || us != LM_UNKNOWN)))
        return X_FMT;
    for (i = 0; i < 5; i++)
        pp[i] = kb[i];
    d = get32(pp + 1);
    nfl = 0;
    ckind = CK_NONE;
    rc = ring(d, us);
    if (!rc) {
        lm_write = lz_out;
        lm_keep = 1;
        rc = lm_decode(LM_LZMA, pp, 5, us);
        if (!rc && us != LM_UNKNOWN && bout != us)
            rc = LM_EEOF;
    }
    ring_end();
    return rc;
}

static const char *err_text(int rc)
{
    switch (rc) {
    case X_READ:    return ": Lesefehler\r\n";
    case X_FMT:     return ": kein xz-Format\r\n";
    case X_CRC:     return ": Pr\x81" "fsumme falsch\r\n";
    case X_FILT:    return ": Filter nicht unterst\x81tzt\r\n";
    case X_CHECK:   return ": Pr\x81" "fsummenart nicht unterst\x81tzt\r\n";
    case X_BIG:     return ": mehr als 4 GB\r\n";
    case LM_EMEM:   return ": nicht gen\x81gend Arbeitsspeicher\r\n";
    case LM_EWRITE: return ": Schreibfehler (Datentr\x84ger voll?)\r\n";
    case LM_EEOF:   return ": unerwartetes Ende der Daten\r\n";
    case LM_EPROP:  return ": LZMA mit lc+lp > 4 nicht unterst\x81tzt\r\n";
    }
    return ": Daten fehlerhaft\r\n";
}

/* alle Stroeme von hin nach hout; 0 = ok */
static int unpack(const char *name)
{
    unsigned i, pad;
    int c, rc;

    lm_start();
    lm_read = rd;
    rderr = 0;
    osize = 0;
    rc = need(6);
    for (i = 0; i < 6 && !rc; i++)
        if (kb[i] != magic[i])
            break;
    if (rc)
        rc = X_FMT;
    else if (i < 6)
        rc = i ? X_FMT : alone();
    else
        for (;;) {
            rc = stream();
            if (rc)
                break;
            for (pad = 0; (c = lm_getc()) == 0; pad++)
                ;                       /* Fuellnullen, je 4             */
            if (c < 0) {
                rc = pad & 3 ? LM_EDATA : 0;
                break;
            }
            kb[0] = (unsigned char)c;
            for (i = 1; i < 6 && (c = lm_getc()) >= 0; i++)
                kb[i] = (unsigned char)c;
            for (pad &= 3; !pad && i && kb[i - 1] == magic[i - 1]; i--)
                ;
            if (i) {
                rc = X_TRAIL;
                break;
            }
        }
    isize = lm_pos();
    if (rderr)
        rc = X_READ;
    if (rc == X_TRAIL) {
        say("xz: ", name, ": Rest hinter den Daten\r\n");
        return 1;
    }
    if (rc) {
        say("xz: ", name, err_text(rc));
        return 1;
    }
    return 0;
}

/* ---- Dateien ------------------------------------------------------------- */
static int exists(const char *n)
{
    unsigned h = DosOpen(n);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}

static int no_overwrite(void)
{
    if (o_f || !exists(tgt))
        return 0;
    say("xz: ", tgt, " existiert bereits; nicht \x81" "berschrieben (-f)\r\n");
    errors++;
    return 1;
}

/* Datei anlegen, lesbar (Woerterbuch aus der Ausgabe) */
static unsigned create_rw(const char *n)
{
    unsigned h = DosCreate(n);
    if (FAPI_FAILED(h))
        return h;
    DosClose(h);
    return DosOpenRW(n);
}

static void finish(const char *path, unsigned date, unsigned time)
{
    static struct fapi_finfo fi;
    fi.mask = 2;
    fi.date = date;
    fi.time = time;
    DosSetFInfo(tgt, &fi);
    if (o_v) {
        say(path, ":\t", 0);
        put_ratio(osize, isize);
        say(" -- ", o_k ? "erzeugt " : "ersetzt durch ", tgt);
        puts("\r\n");
    }
    if (!o_k)
        DosDelete(path);
}

#ifndef DECONLY
/* NAME.EXT.xz, sonst (8.3) letztes Zeichen der Endung -> x, wie GZIP */
static unsigned create_xz(const char *from)
{
    unsigned h, k, i, dot = 0xFFFF;
    scopy(tgt, from, sizeof(tgt));
    scat(tgt, ".xz", sizeof(tgt));
    if (no_overwrite())
        return 0xFFFE;
    h = create_rw(tgt);
    if (!FAPI_FAILED(h))
        return h;
    scopy(tgt, from, sizeof(tgt));
    k = slen(tgt);
    for (i = 0; i < k; i++)
        if (tgt[i] == '.')
            dot = i;
        else if (tgt[i] == '\\')
            dot = 0xFFFF;
    if (dot == 0xFFFF)
        scat(tgt, ".xz", sizeof(tgt));
    else {
        if (k - dot - 1 >= 3)
            tgt[dot + 2] = 0;
        scat(tgt, "xz", sizeof(tgt));   /* .TXT -> .TXZ                  */
    }
    if (no_overwrite())
        return 0xFFFE;
    return create_rw(tgt);
}

static void compress_file(const char *path, unsigned date, unsigned time)
{
    int rc;
    unsigned k = slen(path);

    if (!o_c && k > 4 && (same(path + k - 3, ".XZ") || same(path + k - 4, ".TXZ"))) {
        if (!o_q)
            say("xz: ", path, " hat schon die Endung .xz -- unver\x84ndert\r\n");
        return;
    }
    hin = DosOpen(path);
    if (FAPI_FAILED(hin)) {
        say("xz: ", path, ": nicht gefunden\r\n");
        errors++;
        return;
    }
    hout = o_c ? STDOUT : create_xz(path);
    if (FAPI_FAILED(hout)) {
        if (hout != 0xFFFE) {
            say("xz: ", tgt, ": kann nicht angelegt werden\r\n");
            errors++;
        }
        DosClose(hin);
        return;
    }
    rc = pack();
    DosClose(hin);
    if (!o_c && end_file(hout, !o_k) && !rc)
        rc = LM_EWRITE;
    if (rc) {
        if (!o_c)
            DosDelete(tgt);
        say("xz: ", path, err_text(rc));
        errors++;
        return;
    }
    if (!o_c)
        finish(path, date, time);
}
#endif

/* Name ohne Endung: .xz .lzma; .txz/.tlz -> .tar; .TXZ einer 8.3-Datei
   laesst sich nicht von TAR unterscheiden (wie bei xz fuer DOS) */
static int strip_name(const char *in)
{
    unsigned k;
    scopy(tgt, in, sizeof(tgt));
    k = slen(tgt);
    if (k > 3 && same(tgt + k - 3, ".XZ"))
        tgt[k - 3] = 0;
    else if (k > 5 && same(tgt + k - 5, ".LZMA"))
        tgt[k - 5] = 0;
    else if (k > 4 && (same(tgt + k - 4, ".TXZ") || same(tgt + k - 4, ".TLZ")))
        scopy(tgt + k - 4, ".tar", 5);
    else
        return 0;
    return 1;
}

static void decompress_file(const char *path, unsigned date, unsigned time)
{
    int rc;

    if (!o_c && !o_t) {
        if (!strip_name(path)) {
            if (!o_q)
                say("xz: ", path, ": unbekannte Endung -- \x81" "bergangen\r\n");
            errors++;
            return;
        }
        if (no_overwrite())
            return;
    }
    hin = DosOpen(path);
    if (FAPI_FAILED(hin)) {
        say("xz: ", path, ": nicht gefunden\r\n");
        errors++;
        return;
    }
    hout = STDOUT;
    if (!o_c && !o_t) {
        hout = create_rw(tgt);
        if (FAPI_FAILED(hout)) {
            say("xz: ", tgt, ": kann nicht angelegt werden\r\n");
            DosClose(hin);
            errors++;
            return;
        }
    }
    rc = unpack(path);
    DosClose(hin);
    if (rc)
        errors++;
    if (o_t) {
        if (!rc && o_v)
            say(path, ":\tOK\r\n", 0);
        return;
    }
    if (o_c)
        return;
    if (end_file(hout, !o_k) && !rc) {
        say("xz: ", path, err_text(LM_EWRITE));
        errors++;
        rc = 1;
    }
    if (rc)
        DosDelete(tgt);
    else
        finish(path, date, time);
}

/* ---- -l: aus dem Verzeichnis am Ende ------------------------------------- */
static unsigned long tot_c, tot_u;

static int list_streams(unsigned long size, unsigned long *us, unsigned *ns, unsigned long *nb)
{
    unsigned long p = size, il, n, a, b, data, st;
    int rc;
    *us = *nb = 0;
    *ns = 0;
    while (p) {
        lm_start();
        if (p < 32 || (p & 3) || seek(hin, p - 12))
            return X_FMT;
        lm_read = rd;
        if ((rc = need(12)) != 0)
            return rc;
        if (!kb[8] && !kb[9] && !kb[10] && !kb[11]) {
            p -= 4;                     /* Fuellnullen, auch am Ende     */
            continue;
        }
        if (kb[10] != 'Y' || kb[11] != 'Z' || lm_crc32(0, kb + 4, 6) != get32(kb))
            return X_FMT;
        il = get32(kb + 4);
        if (il > (p >> 2))
            return LM_EDATA;
        il = (il + 1) << 2;
        if (il + 24 > p)
            return LM_EDATA;
        lm_start();
        if (seek(hin, p - 12 - il) || lm_getc() != 0)
            return LM_EDATA;
        if ((rc = get_vli(0, 0, &n)) != 0)
            return rc;
        data = 0;
        *nb += n;
        while (n--) {
            if ((rc = get_vli(0, 0, &a)) != 0 || (rc = get_vli(0, 0, &b)) != 0)
                return rc;
            data += (a + 3) & ~3UL;
            *us += b;
        }
        st = data + il + 24;
        if (st > p)
            return LM_EDATA;
        p -= st;
        ++*ns;
    }
    return *ns ? 0 : X_FMT;
}

static void list_file(const char *path, unsigned long size)
{
    unsigned long us, nb;
    unsigned ns;
    int rc;

    hin = DosOpen(path);
    if (FAPI_FAILED(hin)) {
        say("xz: ", path, ": nicht gefunden\r\n");
        errors++;
        return;
    }
    rc = list_streams(size, &us, &ns, &nb);
    DosClose(hin);
    if (rc) {
        say("xz: ", path, err_text(rc));
        errors++;
        return;
    }
    if (!nfiles++)
        puts("Str\x94me  Bl\x94" "cke     gepackt     entpackt  Ersparnis  Name\r\n");
    put_num(ns, 6, 0);
    put_num(nb, 8, 0);
    put_num(size, 12, 0);
    put_num(us, 13, 0);
    puts("     ");
    put_ratio(us, size);
    say("  ", path, "\r\n");
    tot_c += size;
    tot_u += us;
}

static void one(const char *path, struct fapi_dirent *e)
{
    if (o_l)
        list_file(path, e->size);
    else if (o_d)
        decompress_file(path, e->date, e->time);
#ifndef DECONLY
    else
        compress_file(path, e->date, e->time);
#endif
}

/* ---- Hauptprogramm ------------------------------------------------------- */
static void usage(void)
{
#ifndef DECONLY
    puts("Packt Dateien im xz-Format (Endung .xz) bzw. entpackt sie.\r\n\r\n"
         "XZ [Optionen] [Datei...]    UNXZ = XZ -d    XZCAT = XZ -dc\r\n\r\n"
         "  -d  entpacken (auch .lzma) -c  auf die Standardausgabe\r\n"
         "  -k  Quelle behalten        -f  vorhandenes Ziel \x81" "berschreiben\r\n"
         "  -l  Inhalt auflisten       -t  pr\x81" "fen\r\n"
         "  -v  ausf\x81hrlich            -q  still\r\n"
         "  -0  schnell ... -9  am kleinsten (Vorgabe -6)\r\n"
         "  --check=crc64|crc32|none   Pr\x81" "fsumme (Vorgabe crc64)\r\n\r\n"
         "Ohne Datei: Standardeingabe -> Standardausgabe.\r\n");
#else
    puts("Entpackt Dateien im xz-Format (.xz, .txz, auch .lzma).\r\n\r\n"
         "UNXZ [Optionen] [Datei...]    XZCAT [Datei...] (Standardausgabe)\r\n\r\n"
         "  -c  auf die Standardausgabe\r\n"
         "  -k  Quelle behalten        -f  vorhandenes Ziel \x81" "berschreiben\r\n"
         "  -l  Inhalt auflisten       -t  pr\x81" "fen\r\n"
         "  -v  ausf\x81hrlich            -q  still\r\n\r\n"
         "Ohne Datei: Standardeingabe -> Standardausgabe.\r\n");
#endif
}

static int opt(char *a)
{
    static char w[24];
    if (a[1] == '-') {
        word(a + 2, w, sizeof(w));
        if (same(w, "decompress") || same(w, "uncompress")) o_d = 1;
        else if (same(w, "stdout") || same(w, "to-stdout")) o_c = 1;
        else if (same(w, "keep")) o_k = 1;
        else if (same(w, "force")) o_f = 1;
        else if (same(w, "list")) o_l = 1;
        else if (same(w, "test")) o_t = 1;
        else if (same(w, "verbose")) o_v = 1;
        else if (same(w, "quiet")) o_q = 1;
        else if (same(w, "help")) { usage(); DosExit(0); }
#ifndef DECONLY
        else if (same(w, "compress")) o_d = 0;
        else if (same(w, "fast")) level = 0;
        else if (same(w, "best")) level = 9;
        else if (same(w, "check=crc64")) chk = CK_CRC64;
        else if (same(w, "check=crc32")) chk = CK_CRC32;
        else if (same(w, "check=none")) chk = CK_NONE;
#endif
        else return 0;
        return 1;
    }
    for (a++; *a && *a != ' '; a++) {
        switch (*a) {
#ifndef DECONLY
        case 'z': o_d = 0; break;
#endif
        case 'd': case 'D': o_d = 1; break;
        case 'c': case 'C': o_c = 1; break;
        case 'k': case 'K': o_k = 1; break;
        case 'f': case 'F': o_f = 1; break;
        case 'l': case 'L': o_l = 1; break;
        case 't': o_t = 1; break;
        case 'v': case 'V': o_v = 1; break;
        case 'q': case 'Q': o_q = 1; break;
        case 'e': break;                /* "extreme": keine eigene Stufe */
        case 'h': case 'H': case '?': usage(); DosExit(0);
        default:
            if (*a < '0' || *a > '9')
                return 0;
#ifndef DECONLY
            level = *a - '0';
#endif
        }
    }
    return 1;
}

static int is_opt(const char *a)
{
    return (a[0] == '-' && a[1] && a[1] != ' ') || (a[0] == '/' && a[1] == '?');
}

void main(void)
{
    char *a, *b;
    int any = 0, more;

#ifdef DECONLY
    o_d = 1;
#endif
#ifdef XZCAT
    o_c = 1;
#endif
    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a))
        if (is_opt(a) && !opt(a)) {
            word(a, spec, sizeof(spec));
            say("xz: unbekannte Option ", spec, " (-h zeigt die Optionen)\r\n");
            DosExit(1);
        }
    if (o_l || o_t)
        o_d = 1;
#ifndef DECONLY
    if (!o_d) {
        lme_write = wr;
        lme_lzma2 = 1;
        if (lme_open(level)) {
            puts("xz: nicht gen\x81gend Arbeitsspeicher\r\n");
            DosExit(1);
        }
    }
#endif
    for (a = skip(args); *a; a = next_word(a)) {
        if (is_opt(a) || (a[0] == '-' && (!a[1] || a[1] == ' ')))
            continue;
        any = 1;
        word(a, spec, sizeof(spec));
        abs_path(spec, dir);
        b = base_name(dir);
        scopy(pat, b, sizeof(pat));
        *b = 0;
        if (slen(dir) > 3)
            dir[slen(dir) - 1] = 0;
        if (!list_each(dir, pat, one, &more) && !more) {
            say("xz: ", spec, ": nicht gefunden\r\n");
            errors++;
        }
        if (more) {
            say("xz: ", spec, ": zu viele Dateien, den Rest noch einmal aufrufen\r\n");
            errors++;
        }
    }
    if (!any) {                         /* Filter                        */
        hin = STDIN;
        hout = STDOUT;
        o_c = !o_t;
        if (o_l) {
            puts("xz: -l braucht einen Dateinamen\r\n");
            DosExit(1);
        }
        if (o_d) {
            if (unpack("Standardeingabe"))
                errors++;
        }
#ifndef DECONLY
        else {
            int rc;
            if (!o_f && DosQHandType(STDOUT) == HT_CONSOLE) {
                puts("xz: gepackte Daten nicht auf den Bildschirm (-f erzwingt; Hilfe: -h)\r\n");
                DosExit(1);
            }
            rc = pack();
            if (rc) {
                say("xz: ", "Standardeingabe", err_text(rc));
                errors++;
            }
        }
#endif
    }
    if (o_l && nfiles > 1) {
        put_num(tot_c, 26, 0);
        put_num(tot_u, 13, 0);
        puts("     ");
        put_ratio(tot_u, tot_c);
        puts("  (zusammen)\r\n");
    }
#ifndef DECONLY
    if (!o_d)
        lme_close();
#endif
    DosExit(errors ? 1 : 0);
}
