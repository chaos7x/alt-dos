/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Kundenbibliothek der Registrierungsdatenbank (apps/regcli.h). Je Aufruf
 * eine Nachricht an \PIPE\REGISTRY (DosCallNmPipe). Puffer RC_BUFSZ im
 * eigenen DS (GUI.EXE: kleiner, DGROUP ist knapp). Eigener Code.
 */
#define FAPI_NO_IMPL
#include <i86.h>
#include "fapi.h"
#include "regcli.h"

#ifndef RC_BUFSZ
#define RC_BUFSZ REG_MSGMAX
#endif

typedef unsigned char  BYTE;
typedef unsigned short WORD;
typedef unsigned long  DWORD;
#define FAR RC_FAR

#ifdef RC_SEGDS
/* GUI.EXE: Puffer in einem eigenen Segment, FAPI mit DS = Segment (der
   Gate-Zeiger steht dort wie in DGROUP bei Offset 2) - DGROUP ist voll */
#define SG_NAME 6
#define SG_CALL 24
#define SG_BUF  48
static WORD rc_seg;
static char FAR *rc_bp;
unsigned short fapi_ds(unsigned short seg, unsigned short fn, unsigned short a1,
                       unsigned short a2, unsigned short a3);
unsigned short get_ds_(void);
#pragma aux get_ds_ = "mov ax,ds" __value [__ax];
#pragma aux fapi_ds = \
    "push ds" "mov ds,si" \
    0xFF 0x1E 0x02 0x00 \
    "pop ds" \
    __parm [__si] [__ax] [__bx] [__cx] [__dx] \
    __value [__ax] \
    __modify [__ax];
#else
static char rc_b[RC_BUFSZ + 2];
static struct fapi_npcall rc_c;
static char FAR *rc_bp;                 /* zur Laufzeit (keine Relokation) */
#endif
#ifndef RC_NO_OEM
static BYTE rc_cp;                      /* 0 ANSI, 1 OEM 437, 2 OEM 850  */
#endif
static BYTE rc_dead;                    /* Dienst fehlt (gemerkt)        */
#define RQ ((struct reg_rq FAR *)rc_bp)
#define RP ((struct reg_rp FAR *)rc_bp)
#define RPD (rc_bp + sizeof(struct reg_rp))

/* ---- Zeichen ------------------------------------------------------------ */
static const WORD w1252[32] = {
    0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D, 0x017D, 0x8F,
    0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178
};
#ifndef RC_NO_OEM
static const WORD c437[128] = {
    0xC7,0xFC,0xE9,0xE2,0xE4,0xE0,0xE5,0xE7,0xEA,0xEB,0xE8,0xEF,0xEE,0xEC,0xC4,0xC5,
    0xC9,0xE6,0xC6,0xF4,0xF6,0xF2,0xFB,0xF9,0xFF,0xD6,0xDC,0xA2,0xA3,0xA5,0x20A7,0x192,
    0xE1,0xED,0xF3,0xFA,0xF1,0xD1,0xAA,0xBA,0xBF,0x2310,0xAC,0xBD,0xBC,0xA1,0xAB,0xBB,
    0x2591,0x2592,0x2593,0x2502,0x2524,0x2561,0x2562,0x2556,0x2555,0x2563,0x2551,0x2557,0x255D,0x255C,0x255B,0x2510,
    0x2514,0x2534,0x252C,0x251C,0x2500,0x253C,0x255E,0x255F,0x255A,0x2554,0x2569,0x2566,0x2560,0x2550,0x256C,0x2567,
    0x2568,0x2564,0x2565,0x2559,0x2558,0x2552,0x2553,0x256B,0x256A,0x2518,0x250C,0x2588,0x2584,0x258C,0x2590,0x2580,
    0x3B1,0xDF,0x393,0x3C0,0x3A3,0x3C3,0xB5,0x3C4,0x3A6,0x398,0x3A9,0x3B4,0x221E,0x3C6,0x3B5,0x2229,
    0x2261,0xB1,0x2265,0x2264,0x2320,0x2321,0xF7,0x2248,0xB0,0x2219,0xB7,0x221A,0x207F,0xB2,0x25A0,0xA0
};
static const WORD c850[128] = {
    0xC7,0xFC,0xE9,0xE2,0xE4,0xE0,0xE5,0xE7,0xEA,0xEB,0xE8,0xEF,0xEE,0xEC,0xC4,0xC5,
    0xC9,0xE6,0xC6,0xF4,0xF6,0xF2,0xFB,0xF9,0xFF,0xD6,0xDC,0xF8,0xA3,0xD8,0xD7,0x192,
    0xE1,0xED,0xF3,0xFA,0xF1,0xD1,0xAA,0xBA,0xBF,0xAE,0xAC,0xBD,0xBC,0xA1,0xAB,0xBB,
    0x2591,0x2592,0x2593,0x2502,0x2524,0xC1,0xC2,0xC0,0xA9,0x2563,0x2551,0x2557,0x255D,0xA2,0xA5,0x2510,
    0x2514,0x2534,0x252C,0x251C,0x2500,0x253C,0xE3,0xC3,0x255A,0x2554,0x2569,0x2566,0x2560,0x2550,0x256C,0xA4,
    0xF0,0xD0,0xCA,0xCB,0xC8,0x131,0xCD,0xCE,0xCF,0x2518,0x250C,0x2588,0x2584,0xA6,0xCC,0x2580,
    0xD3,0xDF,0xD4,0xD2,0xF5,0xD5,0xB5,0xFE,0xDE,0xDA,0xDB,0xD9,0xFD,0xDD,0xAF,0xB4,
    0xAD,0xB1,0x2017,0xBE,0xB6,0xA7,0xF7,0xB8,0xB0,0xA8,0xB7,0xB9,0xB3,0xB2,0x25A0,0xA0
};
#endif

static WORD to_u(BYTE c)
{
    if (c < 0x80)
        return c;
#ifndef RC_NO_OEM
    if (rc_cp == 1)
        return c437[c - 0x80];
    if (rc_cp == 2)
        return c850[c - 0x80];
#endif
    return c < 0xA0 ? w1252[c - 0x80] : c;
}

static BYTE from_u(WORD c)
{
    WORD i;
    if (c < 0x80)
        return (BYTE)c;
#ifndef RC_NO_OEM
    if (rc_cp) {
        const WORD *t = rc_cp == 1 ? c437 : c850;
        for (i = 0; i < 128; i++)
            if (t[i] == c)
                return (BYTE)(0x80 + i);
        return '?';
    }
#endif
    if (c >= 0xA0 && c < 0x100)
        return (BYTE)c;
    for (i = 0; i < 32; i++)
        if (w1252[i] == c)
            return (BYTE)(0x80 + i);
    return '?';
}

void rc_oem(int on)
{
#ifndef RC_NO_OEM
    WORD cp = on ? DosGetCp() : 0;
    rc_cp = !on ? 0 : cp == 850 ? 2 : 1;
#else
    (void)on;
#endif
}

/* ---- Nachrichten -------------------------------------------------------- */
static WORD rq_begin(WORD op, HKEY_T k)
{
    WORD i;
#ifdef RC_SEGDS
    if (!rc_seg) {                      /* Segment beim ersten Aufruf    */
        WORD sel = DosAllocSeg(SG_BUF + RC_BUFSZ + 16);
        const char *nm = REG_PIPE;
        if (FAPI_FAILED(sel))
            sel = 0;
        rc_seg = sel;
        if (sel) {
            char FAR *g = (char FAR *)MK_FP(sel, 0);
            for (i = 0; i < 6; i++)     /* Gate-Zeiger bei 2             */
                g[i] = ((char FAR *)MK_FP(get_ds_(), 0))[i];
            for (i = 0; nm[i]; i++)
                g[SG_NAME + i] = nm[i];
            g[SG_NAME + i] = 0;
            rc_bp = g + SG_BUF;
        }
    }
    if (!rc_seg)
        return 0;
#else
    if (!rc_bp)
        rc_bp = (char FAR *)rc_b;
#endif
    for (i = 0; i < sizeof(struct reg_rq); i++)
        rc_bp[i] = 0;
    RQ->op = op;
    RQ->key = k;
    return sizeof(struct reg_rq);
}

/* Name anhaengen (ANSI -> UTF-16) -> neue Laenge, 0 = zu lang */
static WORD rq_name(WORD at, const char FAR *s, WORD FAR *cnt)
{
    WORD n = 0;
    *cnt = 0;
    if (!at)
        return 0;                       /* kein Puffer (GUI ohne Segment) */
    if (s)
        while (s[n]) {
            if (at + 2 * n + 2 > RC_BUFSZ)
                return 0;
            ((WORD FAR *)(rc_bp + at))[n] = to_u((BYTE)s[n]);
            n++;
        }
    *cnt = n;
    return at + 2 * n;
}

static long st2err(DWORD st)
{
    switch (st) {
    case STATUS_SUCCESS:                return ERROR_SUCCESS;
    case STATUS_OBJECT_NAME_NOT_FOUND:  return ERROR_FILE_NOT_FOUND;
    case STATUS_NO_MORE_ENTRIES:        return ERROR_NO_MORE_ITEMS;
    case STATUS_BUFFER_OVERFLOW:
    case STATUS_BUFFER_TOO_SMALL:       return ERROR_MORE_DATA;
    case STATUS_INVALID_HANDLE:         return ERROR_INVALID_HANDLE;
    case STATUS_NO_MEMORY:              return ERROR_OUTOFMEMORY;
    case STATUS_ACCESS_DENIED:
    case STATUS_CANNOT_DELETE:          return ERROR_ACCESS_DENIED;
    case STATUS_KEY_DELETED:            return ERROR_KEY_DELETED;
    case STATUS_CHILD_MUST_BE_VOLATILE: return ERROR_CHILD_MUST_BE_VOLATILE;
    case STATUS_NOT_SUPPORTED:          return ERROR_NOT_SUPPORTED;
    case STATUS_OBJECT_NAME_COLLISION:  return ERROR_ALREADY_EXISTS;
    case STATUS_OBJECT_NAME_INVALID:    return ERROR_BADKEY;
    }
    return ERROR_INVALID_PARAMETER;
}

/* Frist, bis der Dienst wieder lauscht: ohne Dienst kehrt NPIPE_CALL
   sofort zurueck; auf dem 386 mit 4 MB muss REGSRV unter Last erst aus
   der Auslagerungsdatei zurueck (3 s reichten nicht, Office-Setup) */
#define RC_WAIT 30000u

#ifdef RC_TRACE
void rc_trace(WORD op, DWORD key, DWORD st);    /* gui/reg.c, GUITRACE=2 */
#endif

/* Dienst bei Bedarf starten wie wineserver bei Wine (Wunsch des Nutzers,
   08.12.2026: ohne Oberflaeche soll REGSRV keinen Speicher belegen):
   X:\DOS\SYSTEM\REGSRV.EXE /AUTO losgeloest, X = Laufwerk von COMSPEC.
   Arbeitsplatz hinter der Anfrage im Puffer. Die Texte stehen als
   Konstanten im Code - DGROUP von GUI.EXE darf nicht wachsen. */
static BYTE rc_tried;
#ifdef RC_SEGDS
#define RC_F(fn, a, b, c) fapi_ds(rc_seg, (fn), (a), (b), (c))
#else
#define RC_F(fn, a, b, c) fapi_call((fn), (a), (b), (c))
#endif
static int rc_start(WORD len)
{
    DWORD FAR *d;
    char FAR *w;
    WORD o, r;
    if (len + 160 > RC_BUFSZ)
        return 0;
    w = rc_bp + len;
    o = FP_OFF(rc_bp) + len;
    d = (DWORD FAR *)w;                 /* "COMSPEC"                     */
    d[0] = 1397575491UL; d[1] = 4408656UL;
    w[8] = 'C';
    r = RC_F(FAPI_GETENV, o, o + 8, 80);
    if (FAPI_FAILED(r) || w[9] != ':')
        w[8] = 'C';
    d = (DWORD FAR *)(w + 9);           /* ":\DOS\SYSTEM\REGSRV.EXE /AUTO" */
    d[0] = 1329880122UL; d[1] = 1498635347UL; d[2] = 1296389203UL;
    d[3] = 1195725404UL; d[4] = 777409107UL; d[5] = 541415493UL;
    d[6] = 1414873391UL; d[7] = 79UL;
    return !FAPI_FAILED(RC_F(FAPI_EXECPGM, o + 8, EXEC_DETACH, 0));
}

static long call(WORD len)
{
#ifdef RC_SEGDS
    struct fapi_npcall FAR *c;
#else
    struct fapi_npcall *c = &rc_c;
#endif
#ifdef RC_SEGDS
    WORD op, op2;
    DWORD key;
#endif
    WORD tries = 0;
    if (rc_dead || !len)
        return ERROR_SERVICE_NOT_ACTIVE;
again:
#ifdef RC_SEGDS
    op = RQ->op;                        /* Antwort liegt im selben Puffer */
    key = RQ->key;
    c = (struct fapi_npcall FAR *)MK_FP(rc_seg, SG_CALL);
    c->ms = RC_WAIT;
    c->t.wbuf = SG_BUF;
    c->t.wn = len;
    c->t.rbuf = SG_BUF;
    c->t.rn = RC_BUFSZ;
    if ((op2 = fapi_ds(rc_seg, FAPI_NPIPE, NPIPE_CALL, SG_NAME, SG_CALL)) != 0 ||
        c->t.got < sizeof(struct reg_rp)) {
#else
    c->ms = RC_WAIT;
    c->t.wbuf = (unsigned)rc_b;
    c->t.wn = len;
    c->t.rbuf = (unsigned)rc_b;
    c->t.rn = RC_BUFSZ;
    if (DosCallNmPipe(REG_PIPE, c) || c->t.got < sizeof(struct reg_rp)) {
#endif
        if (!rc_tried) {                /* einmal: Dienst starten        */
            rc_tried = 1;
            if (rc_start(len))
                tries = 60;             /* bis 15 s, bis die Pipe steht  */
        }
        if (tries) {
            tries--;
            DosSleep(250);
            goto again;
        }
        rc_dead = 1;                    /* nicht jedes Mal 3 s warten    */
#ifdef RC_TRACE
        rc_trace(op | 0x8000, key, ((DWORD)op2 << 16) | c->t.got);
#endif
        return ERROR_SERVICE_NOT_ACTIVE;
    }
#ifdef RC_TRACE
    rc_trace(op, key, RP->status);
#endif
    return st2err(RP->status);
}

#ifndef RC_SEGDS
/* Dienst nicht eigens starten (HOSTNAME, docs/REGISTRY.md Stufe 3: ohne
   Oberflaeche soll REGSRV keinen Speicher belegen) */
void rc_nostart(void)
{
    rc_tried = 1;
}
#endif

int rc_avail(void)
{
    rc_dead = 0;
    return call(rq_begin(RQ_PING, 0)) == ERROR_SUCCESS;
}

long rc_open(HKEY_T k, const char FAR *sub, DWORD opt, HKEY_T FAR *res)
{
    WORD n, at = rq_name(rq_begin(RQ_OPEN, k), sub, &n);
    long e;
    if (!at && n)
        return ERROR_INVALID_PARAMETER;
    RQ->n1 = n;
    RQ->a = opt;
    e = call(at ? at : sizeof(struct reg_rq));
    if (!e)
        *res = RP->handle;
    return e;
}

long rc_create(HKEY_T k, const char FAR *sub, const char FAR *cls, DWORD opt,
               HKEY_T FAR *res, DWORD FAR *disp)
{
    WORD n1, n2, at = rq_name(rq_begin(RQ_CREATE, k), sub, &n1);
    long e;
    if (!at)
        at = sizeof(struct reg_rq);
    at = rq_name(at, cls, &n2);
    if (!at)
        return ERROR_INVALID_PARAMETER;
    RQ->n1 = n1;
    RQ->n2 = n2;
    RQ->a = opt;
    e = call(at);
    if (!e) {
        *res = RP->handle;
        if (disp)
            *disp = RP->a;
    }
    return e;
}

long rc_close(HKEY_T k) { (void)k; return ERROR_SUCCESS; }

/* RC_ANSI (GUI): Texte sind beim Rufer ANSI, der Dienst speichert UTF-16.
   sh = 1: zwei Byte hier sind eines dort */
#ifdef RC_ANSI
#define SHIFT(t) ((t) == REG_SZ || (t) == REG_EXPAND_SZ || (t) == REG_MULTI_SZ ? 1 : 0)
#else
#define SHIFT(t) 0
#endif
static void put_data(BYTE FAR *d, DWORD pos, const BYTE FAR *q, WORD n, BYTE sh)
{
    WORD i, o = (WORD)(pos >> sh);
    if (!sh)
        for (i = 0; i < n; i++)
            d[o + i] = q[i];
    else
        for (i = 0; i + 1 < n; i += 2)
            d[o++] = from_u(*(const WORD FAR *)(q + i));
}

long rc_query(HKEY_T k, const char FAR *name, DWORD FAR *type, BYTE FAR *data, DWORD FAR *len)
{
    WORD n, at0 = rq_name(rq_begin(RQ_QUERYVAL, k), name, &n);
    BYTE sh;
    DWORD pos = 0, total, cap = len ? *len : 0;
    long e;
    if (!at0)
        at0 = sizeof(struct reg_rq);
    for (;;) {
        rq_name(rq_begin(RQ_QUERYVAL, k), name, &n);
        RQ->n1 = n;
        RQ->a = pos;
        RQ->c = RC_BUFSZ;
        if ((e = call(at0)) != 0)
            return e;
        if (type)
            *type = RP->a;
        total = RP->b;
        sh = SHIFT(RP->a);
        if (!data || !len)
            break;
        if (total >> sh > cap) {
            *len = total >> sh;
            return ERROR_MORE_DATA;
        }
        put_data(data, pos, RPD, RP->n2, sh);
        pos += RP->n2;
        if (pos >= total || !RP->n2)
            break;
    }
    if (len)
        *len = total >> sh;
    return ERROR_SUCCESS;
}

long rc_set(HKEY_T k, const char FAR *name, DWORD type, const BYTE FAR *data, DWORD len)
{
    WORD n, at, i, l;
    BYTE sh = SHIFT(type);
    DWORD pos = 0;
    long e;
    len <<= sh;
    if (len > 65000UL)
        return ERROR_OUTOFMEMORY;
    do {
        at = rq_name(rq_begin(RQ_SETVAL, k), name, &n);
        if (!at && n)
            return ERROR_INVALID_PARAMETER;
        if (!at)
            at = sizeof(struct reg_rq);
        l = (WORD)(len - pos);
        if (l > RC_BUFSZ - at)
            l = RC_BUFSZ - at;
        if (l > REG_CHUNK)
            l = REG_CHUNK;
        if (sh)
            for (i = 0, l &= ~1u; i < l; i += 2)
                *(WORD FAR *)(rc_bp + at + i) = to_u(data[(WORD)(pos >> 1) + i / 2]);
        else
            for (i = 0; i < l; i++)
                rc_bp[at + i] = data[(WORD)pos + i];
        RQ->n1 = n;
        RQ->n2 = l;
        RQ->a = pos;
        RQ->b = type;
        RQ->c = len;
        if ((e = call(at + l)) != 0)
            return e;
        pos += l;
    } while (pos < len);
    return ERROR_SUCCESS;
}

long rc_delval(HKEY_T k, const char FAR *name)
{
    WORD n, at = rq_name(rq_begin(RQ_DELVAL, k), name, &n);
    if (!at)
        at = sizeof(struct reg_rq);
    RQ->n1 = n;
    return call(at);
}

#ifndef RC_NO_RENAME
/* Schluessel umbenennen (wie NtRenameKey; Verweise selbst, nicht das Ziel) */
long rc_rename(HKEY_T k, const char FAR *sub, const char FAR *nname)
{
    HKEY_T h;
    WORD at, n;
    long e = rc_open(k, sub, REG_OPTION_OPEN_LINK, &h);
    if (e)
        return e;
    at = rq_begin(RQ_RENAME, h);
    if (!(at = rq_name(at, nname, &n)))
        return ERROR_INVALID_PARAMETER;
    RQ->n1 = n;
    return call(at);
}
#endif

long rc_delkey(HKEY_T k, const char FAR *sub)
{
    HKEY_T h;
    long e = rc_open(k, sub, REG_OPTION_OPEN_LINK, &h);
    if (e)
        return e;
    rq_begin(RQ_DELKEY, h);
    return call(sizeof(struct reg_rq));
}

/* Name aus der Antwort (n1 Zeichen ab RPD+off) nach ANSI */
static long take_name(WORD off, char FAR *name, DWORD n)
{
    WORD i, m = RP->n1;
    if (!name)
        return ERROR_SUCCESS;
    if (m + 1 > n)
        return ERROR_MORE_DATA;
    for (i = 0; i < m; i++)
        name[i] = (char)from_u(((WORD FAR *)(RPD + off))[i]);
    name[m] = 0;
    return ERROR_SUCCESS;
}

#ifndef RC_NO_RENAME
DWORD rc_kflags;                        /* letzter ENUMKEY: 2 fluechtig,
                                           4 Verweis, 100h Unterschluessel */
#endif
long rc_enumkey(HKEY_T k, DWORD i, char FAR *name, DWORD n, DWORD FAR *ft)
{
    long e;
    rq_begin(RQ_ENUMKEY, k);
    RQ->a = i;
    if ((e = call(sizeof(struct reg_rq))) != 0)
        return e;
#ifndef RC_NO_RENAME
    rc_kflags = (RP->a & 6) | (RP->b ? 0x100 : 0);
#endif
    if (ft) {
        ft[0] = RP->time_lo;
        ft[1] = RP->time_hi;
    }
    return take_name(0, name, n);
}

long rc_enumval(HKEY_T k, DWORD i, char FAR *name, DWORD FAR *nlen, DWORD FAR *type,
                BYTE FAR *data, DWORD FAR *dlen)
{
    long e;
    DWORD pos = 0, total, cap = dlen ? *dlen : 0;
    WORD nb;
    BYTE sh;
    for (;;) {
        rq_begin(RQ_ENUMVAL, k);
        RQ->a = i;
        RQ->b = pos;
        RQ->c = RC_BUFSZ;
        if ((e = call(sizeof(struct reg_rq))) != 0)
            return e;
        nb = 2 * RP->n1;
        if (pos == 0) {
            if (nlen) {
                if ((e = take_name(0, name, *nlen)) != 0)
                    return e;
                *nlen = RP->n1;
            }
            if (type)
                *type = RP->a;
        }
        total = RP->b;
        sh = SHIFT(RP->a);
        if (!data || !dlen)
            break;
        if (total >> sh > cap) {
            *dlen = total >> sh;
            return ERROR_MORE_DATA;
        }
        put_data(data, pos, RPD + nb, RP->n2, sh);
        pos += RP->n2;
        if (pos >= total || !RP->n2)
            break;
    }
    if (dlen)
        *dlen = total >> sh;
    return ERROR_SUCCESS;
}

long rc_info(HKEY_T k, struct rc_info FAR *ri)
{
    long e;
    struct reg_keyinfo FAR *ki = (struct reg_keyinfo FAR *)RPD;
    rq_begin(RQ_QUERYKEY, k);
    if ((e = call(sizeof(struct reg_rq))) != 0)
        return e;
    ri->nsub = ki->nsub;
    ri->maxsub = ki->maxsub;
    ri->maxclass = ki->maxclass;
    ri->nval = ki->nval;
    ri->maxvname = ki->maxvname;
    ri->maxvdata = ki->maxvdata;
    ri->time_lo = RP->time_lo;
    ri->time_hi = RP->time_hi;
    ri->flags = RP->a;
    return ERROR_SUCCESS;
}

long rc_flush(void)
{
    rq_begin(RQ_FLUSH, 0);
    return call(sizeof(struct reg_rq));
}

/* Dateipfade gehen als Bytes (Codepage des Systems), nicht umgesetzt */
static WORD rq_path(WORD at, const char FAR *p, WORD FAR *cnt)
{
    WORD n = 0;
    while (p[n] && at + 2 * n + 2 <= RC_BUFSZ) {
        ((WORD FAR *)(rc_bp + at))[n] = (BYTE)p[n];
        n++;
    }
    *cnt = n;
    return at + 2 * n;
}

long rc_import(const char FAR *path, DWORD FAR *nkeys)
{
    WORD n, at = rq_path(rq_begin(RQ_IMPORT, 0), path, &n);
    long e;
    RQ->n1 = n;
    e = call(at);
    if (!e && nkeys)
        *nkeys = RP->a;
    return e;
}

long rc_export(HKEY_T k, const char FAR *path)
{
    WORD n, at = rq_path(rq_begin(RQ_EXPORT, k), path, &n);
    RQ->n1 = n;
    return call(at);
}

/* ---- Pfade ---------------------------------------------------------------- */
#ifndef RC_SEGDS
int rc_root(const char FAR *p, HKEY_T FAR *root, const char FAR * FAR *rest)
{
    static const char *nm[] = {
        "HKEY_CLASSES_ROOT", "HKCR", "HKEY_CURRENT_USER", "HKCU",
        "HKEY_LOCAL_MACHINE", "HKLM", "HKEY_USERS", "HKU",
        "HKEY_CURRENT_CONFIG", "HKCC", 0
    };
    static const DWORD hk[] = {
        HKEY_CLASSES_ROOT, HKEY_CLASSES_ROOT, HKEY_CURRENT_USER, HKEY_CURRENT_USER,
        HKEY_LOCAL_MACHINE, HKEY_LOCAL_MACHINE, HKEY_USERS, HKEY_USERS,
        HKEY_CURRENT_CONFIG, HKEY_CURRENT_CONFIG
    };
    WORD i, j;
    while (*p == ' ' || *p == '\\')
        p++;
    for (i = 0; nm[i]; i++) {
        for (j = 0; nm[i][j]; j++) {
            char c = p[j];
            if (c >= 'a' && c <= 'z')
                c -= 32;
            if (c != nm[i][j])
                break;
        }
        if (!nm[i][j] && (!p[j] || p[j] == '\\')) {
            *root = hk[i];
            p += j;
            while (*p == '\\')
                p++;
            *rest = p;
            return 0;
        }
    }
    return -1;
}

#endif

/* voller Pfad: der Dienst loest den Hauptschluessel selbst auf (key 0) */
static long open_path(const char FAR *path, int mk, HKEY_T FAR *h)
{
    return mk ? rc_create(0, path, 0, 0, h, 0) : rc_open(0, path, 0, h);
}

DWORD rc_get_dword(const char FAR *path, const char FAR *name, DWORD def)
{
    HKEY_T h;
    DWORD v, t, l = 4;
    if (open_path(path, 0, &h) || rc_query(h, name, &t, (BYTE FAR *)&v, &l) ||
        t != REG_DWORD || l != 4)
        return def;
    return v;
}

long rc_set_dword(const char FAR *path, const char FAR *name, DWORD v)
{
    HKEY_T h;
    long e = open_path(path, 1, &h);
    return e ? e : rc_set(h, name, REG_DWORD, (const BYTE FAR *)&v, 4);
}

#ifndef RC_NO_STR
/* REG_SZ als ANSI: die Bibliothek setzt UTF-16 <-> ANSI um */
long rc_get_str(const char FAR *path, const char FAR *name, char FAR *buf, unsigned n)
{
    HKEY_T h;
    DWORD t, l;
    long e;
    WORD i;
    static WORD w[256];
    if ((e = open_path(path, 0, &h)) != 0)
        return e;
    l = sizeof(w);
    if ((e = rc_query(h, name, &t, (BYTE FAR *)w, &l)) != 0)
        return e;
    if (t != REG_SZ && t != REG_EXPAND_SZ)
        return ERROR_INVALID_PARAMETER;
    for (i = 0; i < l / 2 && w[i] && i + 1 < n; i++)
        buf[i] = (char)from_u(w[i]);
    buf[i] = 0;
    return ERROR_SUCCESS;
}

long rc_set_str(const char FAR *path, const char FAR *name, const char FAR *s)
{
    HKEY_T h;
    long e;
    WORD i;
    static WORD w[256];
    if ((e = open_path(path, 1, &h)) != 0)
        return e;
    for (i = 0; s[i] && i < 255; i++)
        w[i] = to_u((BYTE)s[i]);
    w[i] = 0;
    return rc_set(h, name, REG_SZ, (const BYTE FAR *)w, 2 * i + 2);
}

#endif

/* REG_SZ eines offenen Schluessels als ANSI (GUI: Win16 RegQueryValue) */
long rc_get_sz(HKEY_T h, const char FAR *name, char FAR *buf, DWORD FAR *n)
{
    DWORD t, l = 0, pos = 0, total, cap = *n;
    long e;
    WORD i, w;
    do {
        WORD k, at0 = rq_name(rq_begin(RQ_QUERYVAL, h), name, &k);
        if (!at0)
            at0 = sizeof(struct reg_rq);
        RQ->n1 = k;
        RQ->a = pos;
        RQ->c = RC_BUFSZ;
        if ((e = call(at0)) != 0)
            return e;
        t = RP->a;
        total = RP->b;
        if (t != REG_SZ && t != REG_EXPAND_SZ)
            return ERROR_INVALID_PARAMETER;
        for (i = 0; i + 1 < RP->n2; i += 2) {
            w = ((WORD FAR *)RPD)[i / 2];
            if (!w)
                break;
            if (l + 1 < cap)
                buf[(WORD)l] = (char)from_u(w);
            l++;
        }
        pos += RP->n2;
        if (i + 1 < RP->n2)
            break;                      /* Null erreicht                 */
    } while (pos < total && RP->n2);
    if (cap)
        buf[(WORD)(l < cap ? l : cap - 1)] = 0;
    *n = l + 1;
    return l + 1 > cap ? ERROR_MORE_DATA : ERROR_SUCCESS;
}

/* REG_SZ als ANSI setzen; Daten gehen in Stuecken (UTF-16 im Puffer) */
long rc_set_sz(HKEY_T h, const char FAR *name, const char FAR *s, DWORD n)
{
    WORD k, at, i, l, cnt;
    DWORD pos = 0, len;
    long e;
    if (n == (DWORD)-1L)
        for (n = 0; s[(WORD)n]; n++)
            ;
    len = 2 * n + 2;
    if (len > 65000UL)
        return ERROR_OUTOFMEMORY;
    do {
        at = rq_name(rq_begin(RQ_SETVAL, h), name, &k);
        if (!at && k)
            return ERROR_INVALID_PARAMETER;
        if (!at)
            at = sizeof(struct reg_rq);
        cnt = (WORD)(len - pos);
        if (cnt > RC_BUFSZ - at)
            cnt = RC_BUFSZ - at;
        if (cnt > REG_CHUNK)
            cnt = REG_CHUNK;
        cnt &= ~1u;
        for (i = 0, l = (WORD)(pos / 2); i < cnt; i += 2, l++)
            *(WORD FAR *)(rc_bp + at + i) = l < n ? to_u((BYTE)s[l]) : 0;
        RQ->n1 = k;
        RQ->n2 = cnt;
        RQ->a = pos;
        RQ->b = REG_SZ;
        RQ->c = len;
        if ((e = call(at + cnt)) != 0)
            return e;
        pos += cnt;
    } while (pos < len);
    return ERROR_SUCCESS;
}

/* fuer REG.EXE: UTF-16 <-> Codepage */
WORD rc_to_u(BYTE c) { return to_u(c); }
BYTE rc_from_u(WORD c) { return from_u(c); }
