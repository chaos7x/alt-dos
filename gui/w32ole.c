/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - OLE 2 fuer 32-Bit-Programme, 16-Bit-Seite (docs/WIN32S.md
 * "Stand W4"). OLE32.DLL (win32/ole/) kennt die Schnittstellen und setzt
 * Argumente, Texte und Strukturen um; hier stehen nur die Aufrufe in das
 * eingebaute OLE 2 und die Stellvertreter der Objekte des Programms
 * (struct sx), die andere Win16-Teile wie jedes Objekt benutzen.
 *
 * Ein Stellvertreter gehoert der Task des Programms. Andere Tasks
 * erreichen ihn ueber die Querrufe (gui/olerpc.c); landet doch ein Aufruf
 * in der falschen Task (Speicher auf einem ILockBytes des Programms),
 * reicht sx_do ihn selbst hinueber.
 */
#include "w32.h"
#include "ole2.h"
#include "w32ole.h"

#define X(name, fn, sig) void API fn(void);
W32OLE_LIST
#undef X
#define X(name, fn, sig) fn,
static void (API * const __far fns[])(void) = { W32OLE_LIST };
#undef X
#define NFN (sizeof(fns) / sizeof(fns[0]))

#define RPC_E_SERVER_DIED 0x80010007UL
extern const void __far * __far ole_w32vt;      /* olerpc.c: kein Objekt der
                                                   Oberflaeche             */
/* ---- Objekte des Programms ------------------------------------------------ */
struct sx {
    const void __far *vt;
    WORD  refs, ifc;
    int   task;                         /* -1: Programm beendet           */
    DWORD o, cb;
    struct sx FAR *next;
};
typedef struct sx FAR *SX;
static SX sxl;
#define SX_NW 22                        /* Worte ohne this (olerpc.c NXW) */

static DWORD up(SX p, WORD k, WORD FAR *a)      /* Methode k im Programm  */
{
    DWORD c[3], r;
    WORD xf = ENV->xf;
    c[0] = p->o;
    c[1] = MAKELONG(k, p->ifc);
    c[2] = a ? w32_xfer(a, SX_NW * 2) : 0;
    r = a && !c[2] ? E_OUTOFMEMORY : w32_call(p->cb, 3, c);
    ENV->xf = xf;
    return r;
}
static DWORD sx_do(SX p, WORD k, WORD FAR *a)
{
    SX FAR *q;
    if (k == 1)
        return ++p->refs;
    if (k == 2 && p->refs > 1)
        return --p->refs;
    if (p->task >= 0 && p->task != cur_task)
        return ole_tcall(p->task, (PUNK)p, k, SX_NW + 2, a);
    if (k != 2) {
        DWORD r;
        if (p->task < 0)
            return RPC_E_SERVER_DIED;
        p->refs++;                      /* haelt p, solange der Ruf laeuft */
        r = up(p, k, a);
        sx_do(p, 2, 0);
        return r;
    }
    for (q = &sxl; *q; q = &(*q)->next)
        if (*q == p) {
            *q = p->next;
            break;
        }
    if (p->task >= 0)
        up(p, 2, 0);
    ole_mfree(p);
    return 0;
}
#define SXF(n) static DWORD APIC sx##n(SX p, WORD a) { return sx_do(p, n, (WORD FAR *)&a); }
SXF(0) SXF(1) SXF(2) SXF(3) SXF(4) SXF(5) SXF(6) SXF(7) SXF(8) SXF(9) SXF(10) SXF(11)
SXF(12) SXF(13) SXF(14) SXF(15) SXF(16) SXF(17) SXF(18) SXF(19) SXF(20) SXF(21) SXF(22) SXF(23)
#define FP(f) ((void (__far *)())(f))
static void (__far * const __far sx_vt[])() = {
    FP(sx0), FP(sx1), FP(sx2), FP(sx3), FP(sx4), FP(sx5), FP(sx6), FP(sx7), FP(sx8), FP(sx9),
    FP(sx10), FP(sx11), FP(sx12), FP(sx13), FP(sx14), FP(sx15), FP(sx16), FP(sx17), FP(sx18),
    FP(sx19), FP(sx20), FP(sx21), FP(sx22), FP(sx23)
};
#define SXVT ((const void __far *)sx_vt)

static DWORD cbproc(void) { return PENV->olecb; }

static DWORD __far __cdecl o_Init(DWORD cb)
{
    PENV->olecb = cb;
    ole_w32vt = SXVT;
    return 1;
}
static DWORD __far __cdecl o_Wrap(DWORD o, DWORD ifc)
{
    SX p;
    for (p = sxl; p; p = p->next)
        if (p->o == o && p->ifc == LOWORD(ifc) && p->task == cur_task) {
            p->refs++;
            return (DWORD)p;
        }
    if (!(p = (SX)ole_malloc(sizeof(struct sx))))
        return 0;
    p->vt = SXVT;
    p->refs = 1;
    p->ifc = LOWORD(ifc);
    p->task = cur_task;
    p->o = o;
    p->cb = cbproc();
    p->next = sxl;
    sxl = p;
    up(p, 1, 0);
    return (DWORD)p;
}
static DWORD __far __cdecl o_Unwrap(DWORD p)
{
    SX q;
    for (q = sxl; q; q = q->next)       /* nicht einfach hineinsehen: was
                                           ein Win16-Programm nennt, kann
                                           falsch sein                    */
        if ((DWORD)q == p)
            return q->task == cur_task ? q->o : 0;
    return 0;
}
/* Task endet (w32_end) */
void w32_ole_end(int t)
{
    SX p;
    for (p = sxl; p; p = p->next)
        if (p->task == t)
            p->task = -1;
}

/* ---- Aufrufe ---------------------------------------------------------------- */
static DWORD __far __cdecl o_Call(DWORD pc)
{
    struct w32oc c;
    BYTE lb[600];
    BYTE FAR *b = lb;
    WORD i, h = 0, n;
    DWORD r;
    GET(pc, &c, sizeof(c));
    if (c.nw > OC_NW || c.nrel > OC_NREL || (c.fn < 0x10000UL && c.fn >= NFN))
        return E_INVALIDARG;
    if (c.blen > sizeof(lb)) {
        if (!(h = GlobalAlloc(0x2, c.blen)))
            return E_OUTOFMEMORY;
        b = (BYTE FAR *)GlobalLock(h);
    }
    if (c.blen)
        GET(c.blob, b, c.blen);
    for (i = 0; i < c.nrel; i++) {
        n = c.rel[i];
        if (n & 0x8000) {
            n &= 0x7FFF;
            *(WORD FAR *)(b + n) += OFFOF(b);
            *(WORD FAR *)(b + n + 2) = SELOF(b);
        } else {
            c.w[n] += OFFOF(b);
            c.w[c.fn < 0x10000UL ? n - 1 : n + 1] = SELOF(b);
        }
    }
    if (c.fn < 0x10000UL)
        r = w32_pcall((void FAR *)fns[(WORD)c.fn], c.w, c.nw);
    else
        r = ole_meth((PUNK)c.fn, c.k, c.nw, c.w);
    if (w16_trace && HIWORD(r) >= 0x8000 && HIWORD(r) < 0x8010) {
        static const char __far s_f[] = "W32 OLE: Funktion/Objekt ",
            __far s_k[] = "  Methode ", __far s_r[] = "  Fehler ";
        glogfn(s_f, c.fn < 0x10000UL ? (WORD)c.fn : HIWORD(c.fn));
        glogfn(s_k, c.k);
        glogfn(s_r, HIWORD(r));
        glogfn(s_r, LOWORD(r));
    }
    if (c.blen && !c.ro)
        PUT(c.blob, b, c.blen);
    if (h)
        GlobalFree(h);
    return r;
}
static DWORD __far __cdecl o_Copy(DWORD p, DWORD off, DWORD n, DWORD out)
{
    WORD s = SELOF(p), o = OFFOF(p), m;
    for (; n; n -= m, off += m) {       /* Kacheln, __AHINCR 8            */
        m = n > 0x4000UL ? 0x4000 : (WORD)n;
        if (o && m > 0U - o)
            m = 0U - o;
        w32_cpy(ENV->dsel, off, MKFP(s, o), m, !out);
        if (!(o += m))
            s += 8;
    }
    return 1;
}
static DWORD __far __cdecl o_Str(DWORD p, DWORD off, DWORD n)
{
    WORD l = fstrlen((LPCSTR)p);
    if (!n)
        return l;
    if (l >= (WORD)n)
        l = (WORD)n - 1;
    PUT(off, (void FAR *)p, l);
    n = 0;
    PUT(off + l, &n, 1);
    return l;
}
static DWORD __far __cdecl o_Alloc(DWORD n) { return (DWORD)ole_malloc(n); }
static DWORD __far __cdecl o_Free(DWORD p) { ole_mfree((void FAR *)p); return 0; }
static DWORD __far __cdecl o_Global(DWORD op, DWORD v)
{
    switch ((WORD)op) {
    case OG_ALLOC: return GlobalAlloc(0x2042, v);
    case OG_LOCK:  return GlobalLock(LOWORD(v));
    case OG_SIZE:  return GlobalSize(LOWORD(v));
    }
    return GlobalFree(LOWORD(v));
}
#define F(name, fn, n) { name, (W32FN)fn, n }
const struct w32imp __far w32_oletab[] = {
    F("OtInit", o_Init, 1),
    F("OtCall", o_Call, 1),
    F("OtCopy", o_Copy, 4),
    F("OtStr", o_Str, 3),
    F("OtAlloc", o_Alloc, 1),
    F("OtFree", o_Free, 1),
    F("OtWrap", o_Wrap, 2),
    F("OtUnwrap", o_Unwrap, 1),
    F("OtGlobal", o_Global, 2),
    { 0, 0, 0 }
};
