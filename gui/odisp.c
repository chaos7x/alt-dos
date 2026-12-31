/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE2DISP.DLL eingebaut: OLE-Automatisierung von OLE 2.0
 * (16 Bit). BSTR, VARIANT, VariantChangeType mit allen Umwandlungen
 * (Var*From*), SafeArray, DispGetParam und aktive Objekte (ueber die
 * Tabelle laufender Objekte in gui/olemon.c). Benutzt von VBA, Excel 5,
 * Word 6 (WordBasic-Objekt), Graph 5 und Programmen mit Automatisierung.
 *
 * Verhalten wie Microsofts OLE2DISP.DLL aus Office 4.3c in WfW 3.11,
 * gemessen mit gui/demo/r_disp.c (tests/win16/soll/R_DISP.LOG), dazu
 * die Schnittstellen aus Wine als Landkarte (dlls/oleaut32, nur gelesen,
 * kein Code uebernommen). Eigenheiten der 16-Bit-Fassung:
 *  - BSTR: 4 Byte Laenge vor den Zeichen, ANSI, mit 0 abgeschlossen;
 *  - VariantChangeType schreibt erst die Bits der Quelle ins Ziel und
 *    dann das Ergebnis in dessen Groesse (der Rest bleibt stehen);
 *  - Zeichenketten werden nach dem Gebietsschema gelesen ("1.5" ist
 *    mit deutschem Tausenderpunkt 15, "1,5" als Datum der 1. Mai);
 *  - SAFEARRAY: rgsabound liegt bei +16 in umgekehrter Reihenfolge
 *    (rgsabound[0] = letzte Dimension), negative Indizes gelten als
 *    ungueltig.
 * Gleitkomma rechnet der Koprozessor (Befehle ueber #pragma aux, kein
 * C-Gleitkomma): Werte bleiben auf dem FPU-Stapel in erweiterter
 * Genauigkeit, gerundet wird wie Microsoft zur naechsten geraden Zahl.
 */
#include "gui.h"
#include "ole2.h"

const char __far *nls_str(DWORD lc, WORD t);    /* onls.c */
DWORD API GetUserDefaultLCID(void);
HRES  API GetRunningObjectTable(DWORD r, void FAR * FAR *pv);
HRES  API CreateItemMoniker(LPCSTR d, LPCSTR it, void FAR * FAR *pv);

typedef char FAR *BSTR;
typedef struct { WORD vt, r1, r2, r3; DWORD lo, hi; } VAR;     /* 16 Byte */
typedef struct { DWORD n; long lb; } SAB;
typedef struct {
    WORD dims, feat, cb, locks;
    DWORD hnd;
    BYTE FAR *data;
    SAB b[1];
} SA;
typedef struct { DWORD lo, hi; } Q8;            /* double, CY, int64     */

#define VT_EMPTY    0
#define VT_NULL     1
#define VT_I2       2
#define VT_I4       3
#define VT_R4       4
#define VT_R8       5
#define VT_CY       6
#define VT_DATE     7
#define VT_BSTR     8
#define VT_DISPATCH 9
#define VT_ERROR    10
#define VT_BOOL     11
#define VT_VARIANT  12
#define VT_UNKNOWN  13
#define VT_ARRAY    0x2000
#define VT_BYREF    0x4000

#define DISP_E_PARAMNOTFOUND 0x80020004UL
#define DISP_E_TYPEMISMATCH  0x80020005UL
#define DISP_E_BADVARTYPE    0x80020008UL
#define DISP_E_OVERFLOW      0x8002000AUL
#define DISP_E_BADINDEX      0x8002000BUL
#define DISP_E_ARRAYISLOCKED 0x8002000DUL
#define E_UNEXPECTED         0x8000FFFFUL
#define MK_E_UNAVAILABLE     0x800401E3UL

#define FADF_BSTR     0x0100
#define FADF_UNKNOWN  0x0200
#define FADF_DISPATCH 0x0400
#define FADF_VARIANT  0x0800

static const char __far k_od_ni[] = "OLE2DISP: nicht eingebaut: ";

/* ===================== Koprozessor =================================== */
void f_ld8(const void FAR *p);
#pragma aux f_ld8 = "fld qword ptr es:[bx]" __parm [__es __bx] __modify [];
void f_ld4(const void FAR *p);
#pragma aux f_ld4 = "fld dword ptr es:[bx]" __parm [__es __bx] __modify [];
void f_ldt(const void FAR *p);
#pragma aux f_ldt = "fld tbyte ptr es:[bx]" __parm [__es __bx] __modify [];
void f_ild2(const void FAR *p);
#pragma aux f_ild2 = "fild word ptr es:[bx]" __parm [__es __bx] __modify [];
void f_ild4(const void FAR *p);
#pragma aux f_ild4 = "fild dword ptr es:[bx]" __parm [__es __bx] __modify [];
void f_ild8(const void FAR *p);
#pragma aux f_ild8 = "fild qword ptr es:[bx]" __parm [__es __bx] __modify [];
void f_bld(const void FAR *p);
#pragma aux f_bld = "fbld tbyte ptr es:[bx]" __parm [__es __bx] __modify [];
void f_st8(void FAR *p);
#pragma aux f_st8 = "fstp qword ptr es:[bx]" "fwait" __parm [__es __bx] __modify [];
void f_st4(void FAR *p);
#pragma aux f_st4 = "fstp dword ptr es:[bx]" "fwait" __parm [__es __bx] __modify [];
void f_stt(void FAR *p);
#pragma aux f_stt = "fstp tbyte ptr es:[bx]" "fwait" __parm [__es __bx] __modify [];
void f_ist2(void FAR *p);
#pragma aux f_ist2 = "fistp word ptr es:[bx]" "fwait" __parm [__es __bx] __modify [];
void f_ist8(void FAR *p);
#pragma aux f_ist8 = "fistp qword ptr es:[bx]" "fwait" __parm [__es __bx] __modify [];
void f_bst(void FAR *p);
#pragma aux f_bst = "fbstp tbyte ptr es:[bx]" "fwait" __parm [__es __bx] __modify [];
void f_mul8(const void FAR *p);
#pragma aux f_mul8 = "fmul qword ptr es:[bx]" __parm [__es __bx] __modify [];
void f_ldcw(const void FAR *p);
#pragma aux f_ldcw = "fldcw word ptr es:[bx]" __parm [__es __bx] __modify [];
void f_stcw(void FAR *p);
#pragma aux f_stcw = "fnstcw word ptr es:[bx]" "fwait" __parm [__es __bx] __modify [];
void f_ld1(void);
#pragma aux f_ld1 = 0xD9 0xE8 __modify [];                       /* fld1     */
void f_ldz(void);
#pragma aux f_ldz = 0xD9 0xEE __modify [];                       /* fldz     */
void f_chs(void);
#pragma aux f_chs = 0xD9 0xE0 __modify [];                       /* fchs     */
void f_abs(void);
#pragma aux f_abs = 0xD9 0xE1 __modify [];                       /* fabs     */
void f_rnd(void);
#pragma aux f_rnd = 0xD9 0xFC __modify [];                       /* frndint  */
void f_pop(void);
#pragma aux f_pop = 0xDD 0xD8 __modify [];                       /* fstp st0 */
void f_dup(void);
#pragma aux f_dup = 0xD9 0xC0 __modify [];                       /* fld st0  */
void f_xch(void);
#pragma aux f_xch = 0xD9 0xC9 __modify [];                       /* fxch st1 */
void f_xtr(void);
#pragma aux f_xtr = 0xD9 0xF4 __modify [];                       /* fxtract  */
void f_mul1(void);
#pragma aux f_mul1 = 0xDC 0xC9 __modify [];                      /* fmul st1,st */
void f_sq(void);
#pragma aux f_sq = 0xD8 0xC8 __modify [];                        /* fmul st,st  */
void f_mulp(void);
#pragma aux f_mulp = 0xDE 0xC9 __modify [];                      /* fmulp st1,st */
void f_divp(void);
#pragma aux f_divp = 0xDE 0xF9 __modify [];                      /* fdivp st1,st */
void f_subp(void);
#pragma aux f_subp = 0xDE 0xE9 __modify [];                      /* fsubp st1,st */
void f_addp(void);
#pragma aux f_addp = 0xDE 0xC1 __modify [];                      /* faddp st1,st */
void f_clex(void);
#pragma aux f_clex = 0xDB 0xE2 __modify [];                      /* fnclex   */
unsigned f_tst(void);                                            /* ftst; fnstsw ax */
#pragma aux f_tst = 0xD9 0xE4 0x9B 0xDF 0xE0 __value [__ax] __modify [];
unsigned f_com1(void);                                           /* fcom st1; fnstsw ax */
#pragma aux f_com1 = 0xD8 0xD1 0x9B 0xDF 0xE0 __value [__ax] __modify [];
unsigned f_sw(void);                                             /* fnstsw ax */
#pragma aux f_sw = 0x9B 0xDF 0xE0 __value [__ax] __modify [];

#define SW_C0 0x0100
#define SW_C3 0x4000
#define SW_OE 0x0008
static const Q8 __far q_ten = { 0, 0x40240000UL };
static const Q8 __far q_e4 = { 0, 0x40C38800UL };                /* 10000    */
static const Q8 __far q_86400 = { 0, 0x40F51800UL };
static WORD fcw_old;
static const WORD __far fcw_near = 0x037F;      /* 64 Bit, naechste gerade */
static const WORD __far fcw_chop = 0x0F7F;      /* abschneiden           */

static void fpu_on(void)
{
    f_stcw(&fcw_old);
    f_ldcw(&fcw_near);
    f_clex();
}
static void fpu_off(void)
{
    f_clex();
    f_ldcw(&fcw_old);
}
static void f_trunc(void)
{
    f_ldcw(&fcw_chop);
    f_rnd();
    f_ldcw(&fcw_near);
}
/* ST0 *= 10^n, exakt bis 10^27 */
static void f_scale(short n)
{
    WORD k = n < 0 ? -n : n;
    if (!k)
        return;
    f_ld1();
    f_ld8(&q_ten);                              /* ST0 Basis, ST1 Ergebnis */
    for (;;) {
        if (k & 1)
            f_mul1();
        k >>= 1;
        if (!k)
            break;
        f_sq();
    }
    f_pop();
    if (n > 0)
        f_mulp();
    else
        f_divp();
}
static int f_zero(void) { return (f_tst() & (SW_C3 | SW_C0)) == SW_C3; }
static int f_neg(void) { return (f_tst() & (SW_C3 | SW_C0)) == SW_C0; }
/* |ST0| < 1, ST0 bleibt */
static int f_lt1(void)
{
    unsigned s;
    f_dup();
    f_abs();
    f_ld1();
    s = f_com1();                               /* 1 mit |x| vergleichen */
    f_pop();
    f_pop();
    return (s & (SW_C3 | SW_C0)) == 0;          /* 1 > |x|               */
}
static int q_indef(const Q8 FAR *q) { return !q->lo && q->hi == 0x80000000UL; }

/* ===================== Speicher fuer BSTR und Felder ================== */
/* Kleine Bloecke aus 32-KB-Segmenten (ein Selektor je Zeichenkette waere
   zu teuer: VBA legt Tausende an), groessere je ein eigenes. Kopf je
   Block ein Wort: Groesse samt Kopf, Bit 0 = belegt. */
#define BH_N  64
#define BH_SZ 0x8000U
static WORD bh_sel[BH_N];
static BYTE bh_n;
static void FAR *bh_alloc(DWORD n)
{
    WORD need, i, off, h, sz, nx;
    BYTE FAR *b;
    if (n > 0x2000) {
        WORD g = GlobalAlloc(0x0002, n);
        return g ? (void FAR *)GlobalLock(g) : 0;
    }
    need = ((WORD)n + 3) & ~1;
    if (need < 4)
        need = 4;
    for (i = 0;; i++) {
        if (i == bh_n) {
            WORD g;
            if (bh_n >= BH_N || !(g = GlobalAlloc(0x0002, BH_SZ)))
                return 0;
            b = (BYTE FAR *)GlobalLock(g);
            bh_sel[bh_n++] = SELOF(b);
            *(WORD FAR *)b = BH_SZ;
        }
        b = MKFP(bh_sel[i], 0);
        for (off = 0; off < BH_SZ; off += sz) {
            h = *(WORD FAR *)(b + off);
            sz = h & ~1;
            if (!sz)
                break;                          /* kaputt: Segment aus   */
            if (h & 1)
                continue;
            while ((nx = off + sz) < BH_SZ && !(*(WORD FAR *)(b + nx) & 1))
                sz += *(WORD FAR *)(b + nx);    /* freie Nachbarn        */
            *(WORD FAR *)(b + off) = sz;
            if (sz < need)
                continue;
            if (sz - need >= 8) {
                *(WORD FAR *)(b + off + need) = sz - need;
                sz = need;
            }
            *(WORD FAR *)(b + off) = sz | 1;
            return b + off + 2;
        }
    }
}
static int bh_mine(WORD sel)
{
    WORD i;
    for (i = 0; i < bh_n; i++)
        if (bh_sel[i] == sel)
            return 1;
    return 0;
}
static void bh_free(void FAR *p)
{
    if (!p)
        return;
    if (bh_mine(SELOF(p)))
        *((WORD FAR *)p - 1) &= ~1;
    else
        GlobalFree(SELOF(p));
}
/* Zeiger + Abstand ueber Kacheln (GlobalAlloc ueber 64 KB, __AHINCR 8) */
static BYTE FAR *hp(void FAR *p, DWORD off)
{
    off += OFFOF(p);
    return MKFP(SELOF(p) + (WORD)(off >> 16) * 8, (WORD)off);
}
static void hset(void FAR *d, DWORD n)          /* nullen                */
{
    DWORD k = 0;
    while (k < n) {
        BYTE FAR *q = hp(d, k);
        DWORD m = 0x10000UL - OFFOF(q);
        WORD c = (WORD)(m > n - k ? n - k : m > 0x8000U ? 0x8000U : m);
        fmemset(q, 0, c);
        k += c;
    }
}
static void hcopy(void FAR *d, void FAR *s, DWORD n)
{
    DWORD k = 0;
    while (k < n) {
        BYTE FAR *q = hp(d, k), FAR *r = hp(s, k);
        DWORD m = 0x10000UL - (OFFOF(q) > OFFOF(r) ? OFFOF(q) : OFFOF(r));
        WORD c = (WORD)(m > n - k ? n - k : m > 0x8000U ? 0x8000U : m);
        fmemcpy(q, r, c);
        k += c;
    }
}
static void FAR *bh_zalloc(DWORD n)
{
    void FAR *p = bh_alloc(n);
    if (p)
        hset(p, n);
    return p;
}

/* ===================== BSTR ========================================= */
static BSTR b_new(LPCSTR s, WORD n)
{
    BYTE FAR *p = bh_alloc((DWORD)n + 5);
    if (!p)
        return 0;
    *(DWORD FAR *)p = n;
    if (s)
        fmemcpy(p + 4, s, n);
    p[4 + n] = 0;
    return (BSTR)(p + 4);
}
BSTR API SysAllocString(LPCSTR s)
{
    return s ? b_new(s, fstrlen(s)) : 0;
}
BSTR API SysAllocStringLen(LPCSTR s, WORD n)
{
    return b_new(s, n);
}
void API SysFreeString(BSTR b)
{
    if (b)
        bh_free(b - 4);
}
WORD API SysStringLen(BSTR b)
{
    return b ? (WORD)*(DWORD FAR *)(b - 4) : 0;
}
short API SysReAllocString(BSTR FAR *pb, LPCSTR s)
{
    BSTR n = SysAllocString(s);
    if (!n && s)
        return 0;
    SysFreeString(*pb);
    *pb = n;
    return 1;
}
/* s = 0: alter Inhalt bleibt, soweit er reicht (wie Microsoft) */
short API SysReAllocStringLen(BSTR FAR *pb, LPCSTR s, WORD n)
{
    BSTR o = *pb, b = b_new(s, n);
    if (!b)
        return 0;
    if (!s && o) {
        WORD k = SysStringLen(o);
        fmemcpy(b, o, k < n ? k : n);
    }
    SysFreeString(o);
    *pb = b;
    return 1;
}

/* ===================== VARIANT ======================================= */
static const BYTE __far vt_sz[14] = { 0, 0, 2, 4, 4, 8, 8, 8, 4, 4, 4, 2, 16, 4 };
static int vt_ok(WORD vt)
{
    WORD b = vt & 0x0FFF;
    if ((vt & ~(VT_ARRAY | VT_BYREF | 0x0FFF)) || b > VT_UNKNOWN)
        return 0;
    return b != VT_VARIANT || (vt & (VT_ARRAY | VT_BYREF));
}
static void un_release(PUNK u)
{
    WORD w[2];
    if (u)
        ole_meth(u, 2, 2, w);
}
static void un_addref(PUNK u)
{
    WORD w[2];
    if (u)
        ole_meth(u, 1, 2, w);
}
HRES API SafeArrayDestroy(SA FAR *a);
HRES API SafeArrayCopy(SA FAR *a, SA FAR * FAR *po);

void API VariantInit(VAR FAR *v)
{
    v->vt = VT_EMPTY;
}
HRES API VariantClear(VAR FAR *v)
{
    if (!vt_ok(v->vt))
        return DISP_E_BADVARTYPE;
    if (!(v->vt & VT_BYREF)) {
        if (v->vt & VT_ARRAY) {
            if (v->lo) {
                HRES r = SafeArrayDestroy((SA FAR *)v->lo);
                if (r)
                    return r;
            }
        } else if (v->vt == VT_BSTR)
            SysFreeString((BSTR)v->lo);
        else if (v->vt == VT_DISPATCH || v->vt == VT_UNKNOWN)
            un_release((PUNK)v->lo);
    }
    v->vt = VT_EMPTY;
    return S_OK;
}
/* Inhalt von s nach d (d frei), Zeichenketten/Felder neu, Objekte AddRef */
static HRES v_deep(VAR FAR *d, const VAR FAR *s)
{
    fmemcpy(d, s, 16);
    if (s->vt & VT_BYREF)
        return S_OK;
    if (s->vt & VT_ARRAY) {
        if (s->lo)
            return SafeArrayCopy((SA FAR *)s->lo, (SA FAR * FAR *)&d->lo);
    } else if (s->vt == VT_BSTR) {
        if (s->lo && !(d->lo = (DWORD)b_new((BSTR)s->lo, SysStringLen((BSTR)s->lo)))) {
            d->vt = VT_EMPTY;
            return E_OUTOFMEMORY;
        }
    } else if (s->vt == VT_DISPATCH || s->vt == VT_UNKNOWN)
        un_addref((PUNK)s->lo);
    return S_OK;
}
HRES API VariantCopy(VAR FAR *d, VAR FAR *s)
{
    HRES r;
    if (!vt_ok(s->vt))
        return DISP_E_BADVARTYPE;
    if (d == s)
        return S_OK;
    if ((r = VariantClear(d)) != 0)
        return r;
    return v_deep(d, s);
}
/* VT_BYREF aufloesen: t = Kopie von s mit dem Wert statt des Zeigers */
static HRES v_deref(VAR FAR *t, const VAR FAR *s)
{
    WORD b = s->vt & ~VT_BYREF;
    void FAR *p = (void FAR *)s->lo;
    fmemcpy(t, s, 16);
    if (!(s->vt & VT_BYREF))
        return S_OK;
    if (!p)
        return E_INVALIDARG;
    if (b == VT_VARIANT) {
        fmemcpy(t, p, 16);
        return (t->vt & VT_BYREF) ? DISP_E_BADVARTYPE : S_OK;
    }
    fmemcpy(&t->lo, p, (b & VT_ARRAY) ? 4 : vt_sz[b & 0x0FFF]);
    t->vt = b;
    return S_OK;
}
HRES API VariantCopyInd(VAR FAR *d, VAR FAR *s)
{
    VAR t;
    HRES r;
    if (!vt_ok(s->vt))
        return DISP_E_BADVARTYPE;
    if (!(s->vt & VT_BYREF))
        return VariantCopy(d, s);
    if ((r = v_deref(&t, s)) != 0)
        return r;
    if ((r = VariantClear(d)) != 0)
        return r;
    return v_deep(d, &t);
}

/* ===================== Zahlen als Text ================================ */
static char nls_ch(DWORD lc, WORD t, char def)
{
    const char __far *s = nls_str(lc, t);
    return s && *s ? *s : def;
}
/* Betrag eines 64-Bit-Werts in Ziffern (rueckwaerts), Anzahl */
static WORD u64_dig(const Q8 FAR *q, char *o)
{
    WORD w[4], n = 0, i;
    DWORD r;
    w[0] = (WORD)q->lo; w[1] = (WORD)(q->lo >> 16);
    w[2] = (WORD)q->hi; w[3] = (WORD)(q->hi >> 16);
    if (w[3] & 0x8000) {                        /* Betrag                */
        for (i = 0; i < 4; i++)
            w[i] = ~w[i];
        for (i = 0; i < 4 && !++w[i]; i++)
            ;
    }
    do {
        r = 0;
        for (i = 4; i--;) {
            r = r << 16 | w[i];
            w[i] = (WORD)(r / 10);
            r %= 10;
        }
        o[n++] = (char)('0' + r);
    } while (w[0] | w[1] | w[2] | w[3]);
    return n;
}
static char cv_buf[64];
static WORD fmt_int(long v)
{
    Q8 q;
    char d[24];
    WORD n, k = 0;
    q.lo = v;
    q.hi = v < 0 ? 0xFFFFFFFFUL : 0;
    n = u64_dig(&q, d);
    if (v < 0)
        cv_buf[k++] = '-';
    while (n)
        cv_buf[k++] = d[--n];
    cv_buf[k] = 0;
    return k;
}
static WORD fmt_cy(const Q8 FAR *q, DWORD lc)
{
    char d[24];
    WORD n = u64_dig(q, d), k = 0, i, f;
    if (q->hi & 0x80000000UL)
        cv_buf[k++] = '-';
    while (n < 5)
        d[n++] = '0';
    for (i = n; i > 4;)
        cv_buf[k++] = d[--i];
    for (f = 0; f < 4 && d[f] == '0'; f++)      /* Nullen hinten weg     */
        ;
    if (f < 4) {
        cv_buf[k++] = nls_ch(lc, 0x0E, ',');
        for (i = 4; i > f;)
            cv_buf[k++] = d[--i];
    }
    cv_buf[k] = 0;
    return k;
}
/* Ziffer ab Stelle j (0 = Einer) bis 17 belegt? */
static int bcd_hi(const BYTE *b, short j)
{
    for (; j < 18; j++)
        if ((j & 1 ? b[j >> 1] >> 4 : b[j >> 1]) & 15)
            return 1;
    return 0;
}
/* ST0 (wird verbraucht) mit nd gueltigen Stellen wie OLE2DISP: bis 10^nd
   und bis nd Nachkommastellen ohne Exponent, sonst "1,5E+20" */
static WORD fmt_real(WORD nd, DWORD lc)
{
    BYTE tb[10], bcd[10];
    char d[20];
    short e10, e2, i, k = 0, n;
    char sep = nls_ch(lc, 0x0E, ',');
    if (f_zero()) {
        f_pop();
        cv_buf[0] = '0';
        cv_buf[1] = 0;
        return 1;
    }
    if (f_neg()) {
        cv_buf[k++] = '-';
        f_abs();
    }
    f_dup();
    f_xtr();                                    /* ST0 Mantisse, ST1 Exponent */
    f_pop();
    f_ist2(&e2);
    f_stt(tb);                                  /* |x| erweitert merken  */
    e10 = (short)(((long)e2 * 1233L) >> 12);
    for (i = 0; i < 4; i++) {
        f_ldt(tb);
        f_scale(nd - 1 - e10);
        f_rnd();
        f_bst(bcd);
        if (bcd_hi(bcd, nd)) {
            e10++;                              /* zu gross              */
            continue;
        }
        if (!((nd - 1) & 1 ? bcd[(nd - 1) >> 1] >> 4 : bcd[(nd - 1) >> 1] & 15)) {
            e10--;
            continue;
        }
        break;
    }
    for (i = 0; i < (short)nd; i++)             /* d[0] hoechste Stelle  */
        d[i] = (char)('0' + ((nd - 1 - i) & 1 ? bcd[(nd - 1 - i) >> 1] >> 4
                                               : bcd[(nd - 1 - i) >> 1] & 15));
    for (n = nd; n > 1 && d[n - 1] == '0'; n--)
        ;
    if (e10 >= (short)nd || (e10 < 0 && n - e10 - 1 > (short)nd)) {
        cv_buf[k++] = d[0];
        if (n > 1) {
            cv_buf[k++] = sep;
            for (i = 1; i < n; i++)
                cv_buf[k++] = d[i];
        }
        cv_buf[k++] = 'E';
        cv_buf[k++] = e10 < 0 ? '-' : '+';
        if (e10 < 0)
            e10 = -e10;
        if (e10 >= 100)
            cv_buf[k++] = (char)('0' + e10 / 100);
        cv_buf[k++] = (char)('0' + e10 / 10 % 10);
        cv_buf[k++] = (char)('0' + e10 % 10);
    } else if (e10 >= 0) {
        for (i = 0; i <= e10; i++)
            cv_buf[k++] = i < n ? d[i] : '0';
        if (n > e10 + 1) {
            cv_buf[k++] = sep;
            for (; i < n; i++)
                cv_buf[k++] = d[i];
        }
    } else {
        cv_buf[k++] = '0';
        cv_buf[k++] = sep;
        for (i = -1; i > e10; i--)
            cv_buf[k++] = '0';
        for (i = 0; i < n; i++)
            cv_buf[k++] = d[i];
    }
    cv_buf[k] = 0;
    return k;
}

/* ===================== Datum ========================================= */
static long d_rd(short y, short m, short d)    /* Tage seit 1.3.0000    */
{
    long era, yoe, doy;
    y -= m <= 2;
    era = y / 400;
    yoe = y - era * 400;
    doy = (153L * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    return era * 146097L + yoe * 365 + yoe / 4 - yoe / 100 + doy;
}
#define D_EPOCH 693899L                         /* 30.12.1899            */
#define D_MIN   (-657434L)                      /* 1.1.100               */
#define D_MAX   2958465L                        /* 31.12.9999            */
static void d_civil(long s, short *py, short *pm, short *pd)
{
    long z = s + D_EPOCH, era, doe, yoe, doy, mp;
    era = z / 146097L;
    doe = z - era * 146097L;
    yoe = (doe - doe / 1460 + doe / 36524L - doe / 146096L) / 365;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    *pd = (short)(doy - (153 * mp + 2) / 5 + 1);
    *pm = (short)(mp < 10 ? mp + 3 : mp - 9);
    *py = (short)(yoe + era * 400 + (*pm <= 2));
}
static short d_mdays(short y, short m)
{
    static const BYTE __far md[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2 && !(y & 3) && (y % 100 || !(y % 400)))
        return 29;
    return md[m - 1];
}
static WORD put2(WORD k, short v, int z)
{
    if (z || v >= 10)
        cv_buf[k++] = (char)('0' + v / 10);
    cv_buf[k++] = (char)('0' + v % 10);
    return k;
}
/* ST0 (verbraucht) als Datum/Zeit; 0 bzw. Fehler */
static HRES fmt_date(DWORD lc)
{
    Q8 q;
    long day;
    DWORD sec = 0;
    short y, m, d, i, h;
    WORD k = 0;
    const char __far *pat;
    f_dup();
    f_trunc();
    f_ist8(&q);                                 /* ganze Tage            */
    if (q_indef(&q)) {                          /* weit draussen: wie MS 0 */
        f_pop();
        day = 0;
    } else {
        if ((long)q.hi != ((long)q.lo < 0 ? -1L : 0L) ||
            (long)q.lo < D_MIN || (long)q.lo > D_MAX) {
            f_pop();
            return DISP_E_TYPEMISMATCH;
        }
        day = (long)q.lo;
        f_ild8(&q);
        f_subp();                               /* Bruchteil             */
        f_abs();
        f_mul8(&q_86400);
        f_ist8(&q);
        sec = q.lo;
        if (sec >= 86400UL) {                   /* gerundet auf Mitternacht */
            sec -= 86400UL;
            day += day < 0 ? -1 : 1;
        }
    }
    if (day) {
        d_civil(day, &y, &m, &d);
        pat = nls_str(lc, 0x1F);
        for (i = 0; pat && pat[i];) {
            char c = pat[i];
            short n = 1;
            while (pat[i + n] == c)
                n++;
            if (c == 'd' && n <= 2)
                k = put2(k, d, n == 2);
            else if (c == 'M' && n <= 2)
                k = put2(k, m, n == 2);
            else if (c == 'y') {
                if (n >= 3) {
                    k = put2(k, y / 100, 1);
                    k = put2(k, y % 100, 1);
                } else
                    k = put2(k, y % 100, 1);
            } else if (c == '\'')
                n = 1;
            else {
                short j;
                for (j = 0; j < n; j++)
                    cv_buf[k++] = c;
            }
            i += n;
        }
        if (sec)
            cv_buf[k++] = ' ';
    }
    if (sec || !day) {
        int h24 = nls_ch(lc, 0x23, '1') == '1';
        char ts = nls_ch(lc, 0x1E, ':');
        h = (short)(sec / 3600);
        if (!h24 && (h % 12 == 0 ? (h = 12, 0) : h > 12 ? (h -= 12, 0) : 0))
            ;
        k = put2(k, h, h24 || nls_ch(lc, 0x25, '0') == '1');
        cv_buf[k++] = ts;
        k = put2(k, (short)(sec / 60 % 60), 1);
        cv_buf[k++] = ts;
        k = put2(k, (short)(sec % 60), 1);
        if (!h24) {
            const char __far *ap = nls_str(lc, sec >= 43200UL ? 0x29 : 0x28);
            cv_buf[k++] = ' ';
            while (ap && *ap && k < sizeof(cv_buf) - 1)
                cv_buf[k++] = *ap++;
        }
    }
    cv_buf[k] = 0;
    return S_OK;
}
static int up(char c) { return c >= 'a' && c <= 'z' ? c - 32 : (BYTE)c == 0xE4 ? 0xC4 : c; }
static int is_al(char c) { return (c | 32) >= 'a' && (c | 32) <= 'z' || (BYTE)c >= 0xC0; }
/* Wort s[0..n) mit den Monatsnamen der Sprache vergleichen (OLE 2 nimmt
   auch nur deren Namen) -> 1..12 */
static short d_month(LPCSTR s, short n, DWORD lc)
{
    short j, i;
    if (!nls_str(lc, 0x38))                     /* Sprache ohne Tabelle  */
        lc = 0x0409;
    for (j = 0; j < 24; j++) {
        const char __far *m = nls_str(lc, 0x38 + j);
        if (!m)
            continue;
        for (i = 0; i < n && m[i] && up(m[i]) == up(s[i]); i++)
            ;
        if (i == n && !m[i])
            return j % 12 + 1;
    }
    return 0;
}
/* Zeichenkette als Datum -> ST0; 0 bzw. Fehler */
static HRES parse_date(LPCSTR s, DWORD lc)
{
    long num[4];                                /* 4.: die Stunde vor AM/PM */
    BYTE nlen[4];
    short nn = 0, mon = 0, tn = 0, pm = -1, i, y, m, d;
    char tsep = 0;                              /* steht hinter h: bzw. m: */
    char dot = nls_ch(lc, 0x1D, '.');           /* Trennzeichen im Datum */
    long tv[3];
    WORD dt[2];
    long day;
    DWORD sec = 0;
    char ord = nls_ch(lc, 0x21, '1');
    if (!s)
        return DISP_E_TYPEMISMATCH;
    while (*s) {
        char c = *s;
        if (c >= '0' && c <= '9') {
            long v = 0;
            short l = 0;
            while (*s >= '0' && *s <= '9' && l < 6) {
                v = v * 10 + (*s++ - '0');
                l++;
            }
            if (*s >= '0' && *s <= '9')
                return DISP_E_TYPEMISMATCH;
            /* Zeit h:m[:s], vor oder hinter dem Datum; trennt die Sprache
               Tag und Monat nicht mit Punkt, so heisst h.m.s auch Zeit */
            if (tsep || *s == ':' || (*s == '.' && dot != '.' && s[1] >= '0' && s[1] <= '9')) {
                if (tn >= 3 || (tn && !tsep))
                    return DISP_E_TYPEMISMATCH;
                tv[tn++] = v;
                tsep = 0;
                if (*s == ':' || (*s == '.' && dot != '.' && s[1] >= '0' && s[1] <= '9')) {
                    tsep = 1;
                    s++;
                }
                continue;
            }
            if (nn >= 4)
                return DISP_E_TYPEMISMATCH;
            nlen[nn] = (BYTE)l;
            num[nn++] = v;
        } else if (tsep)
            return DISP_E_TYPEMISMATCH;
        else if (is_al(c)) {
            LPCSTR w = s;
            short n = 0, k;
            const char __far *a1 = nls_str(lc, 0x28), __far *a2 = nls_str(lc, 0x29);
            while (is_al(*s)) {
                s++;
                n++;
            }
            if ((n == 2 && up(w[0]) == 'A' && up(w[1]) == 'M') ||
                (a1 && *a1 && !fstricmp(a1, w) && fstrlen(a1) == (WORD)n))
                pm = 0;
            else if ((n == 2 && up(w[0]) == 'P' && up(w[1]) == 'M') ||
                     (a2 && *a2 && !fstricmp(a2, w) && fstrlen(a2) == (WORD)n))
                pm = 1;
            else if ((k = d_month(w, n, lc)) != 0 && !mon) {
                mon = k;
                if (*s == '.')
                    s++;
                if (nn < 4) {                   /* Platz des Monats merken */
                    nlen[nn] = 0xFF;
                    num[nn++] = k;
                }
            } else
                return DISP_E_TYPEMISMATCH;
            if (pm >= 0 && !tn && nn && nlen[nn - 1] != 0xFF) {
                tv[0] = num[--nn];              /* "3 PM": volle Stunde  */
                tn = 1;
            }
        } else if (c == ' ' || c == '.' || c == '/' || c == '-' || c == ',' || c == '\t')
            s++;
        else
            return DISP_E_TYPEMISMATCH;
    }
    if (tsep || (tn == 1 && pm < 0) || (!nn && !tn) || nn > 3)
        return DISP_E_TYPEMISMATCH;
    gui_now(dt);
    y = (short)((dt[0] >> 9) + 1980);
    if (!nn)
        day = 0;
    else {
        if (nn == 1)
            return DISP_E_TYPEMISMATCH;
        if (mon) {                              /* Tag Monat [Jahr]      */
            short mi = 0;
            long o[2];
            short k = 0;
            for (i = 0; i < nn; i++)
                if (nlen[i] == 0xFF)
                    mi = i;
                else
                    o[k++] = num[i];
            m = mon;
            if (k == 1 && o[0] <= 31)
                d = (short)o[0];
            else {
                if (k == 1)                     /* Mai 1994: der erste   */
                    d = 1;
                else if (o[0] > 31)             /* 1994 Mai 5: OLE 2 nicht */
                    return DISP_E_TYPEMISMATCH;
                else
                    d = (short)o[0];
                if (o[k - 1] > 9999)
                    return DISP_E_TYPEMISMATCH;
                y = (short)o[k - 1];            /* Jahr steht hinten     */
                if (nlen[mi == nn - 1 ? nn - 2 : nn - 1] <= 2)
                    y = -1 - y;                 /* zweistellig, unten    */
            }
        } else if (nn == 2) {
            if (num[0] > 31 || num[1] > 31)
                return DISP_E_TYPEMISMATCH;
            if (ord == '0') {
                m = (short)num[0];
                d = (short)num[1];
            } else {
                d = (short)num[0];
                m = (short)num[1];
            }
        } else {
            for (i = 0; i < 3; i++)
                if (num[i] > 9999)              /* sonst kuerzt (short)  */
                    return DISP_E_TYPEMISMATCH;
            if (num[0] > 31 || nlen[0] >= 3) {  /* J-M-T                 */
                y = (short)num[0];
                m = (short)num[1];
                d = (short)num[2];
                if (nlen[0] <= 2)
                    y = -1 - y;
            } else {
                if (ord == '0') {
                    m = (short)num[0];
                    d = (short)num[1];
                } else {
                    d = (short)num[0];
                    m = (short)num[1];
                }
                y = (short)num[2];
                if (nlen[2] <= 2)
                    y = -1 - y;
            }
        }
        if (y < 0) {
            y = -1 - y;
            y += y < 30 ? 2000 : 1900;
        }
        if (y < 100 || y > 9999 || m < 1 || m > 12 || d < 1 || d > d_mdays(y, m))
            return DISP_E_TYPEMISMATCH;
        day = d_rd(y, m, d) - D_EPOCH;
    }
    if (tn) {
        if (tn < 2)
            tv[1] = 0;
        if (tn < 3)
            tv[2] = 0;
        if (tv[0] > 24 || tv[1] > 59 || tv[2] > 59 || (tv[0] == 24 && (tv[1] || tv[2])))
            return DISP_E_TYPEMISMATCH;
        if (pm >= 0) {
            if (tv[0] > 12 || !tv[0])
                return DISP_E_TYPEMISMATCH;
            if (tv[0] == 12)
                tv[0] = 0;
            if (pm)
                tv[0] += 12;
        }
        sec = tv[0] * 3600UL + tv[1] * 60 + tv[2];
    }
    f_ild4(&sec);
    f_ld8(&q_86400);
    f_divp();
    if (day < 0)
        f_chs();
    f_ild4(&day);
    f_addp();
    return S_OK;
}

/* ===================== Zahlen lesen =================================== */
/* Zeichenkette -> ST0. cy: kein Exponent, leer = 0 (wie Microsoft) */
static HRES parse_num(LPCSTR s, DWORD lc, int cy)
{
    BYTE bcd[10];
    short nd = 0, e = 0, neg = 0, any = 0, i;
    char dec = nls_ch(lc, 0x0E, ','), th = nls_ch(lc, 0x0F, '.');
    if (!s)
        s = "";
    fmemset(bcd, 0, sizeof(bcd));
    while (*s == ' ' || *s == '\t')
        s++;
    if (!*s) {
        if (!cy)
            return DISP_E_TYPEMISMATCH;
        f_ldz();
        return S_OK;
    }
    if (*s == '&' && (up(s[1]) == 'H' || up(s[1]) == 'O')) {
        DWORD v = 0;
        short b = up(s[1]) == 'H' ? 4 : 3, n = 0;
        s += 2;
        for (;; s++, n++) {
            short x;
            if (*s >= '0' && *s <= '9')
                x = *s - '0';
            else if (b == 4 && up(*s) >= 'A' && up(*s) <= 'F')
                x = up(*s) - 'A' + 10;
            else
                break;
            if (x >= (1 << b) || (v >> (32 - b)))
                return DISP_E_OVERFLOW;
            v = v << b | x;
        }
        while (*s == ' ' || *s == '\t')
            s++;
        if (!n || *s)
            return DISP_E_TYPEMISMATCH;
        if (v <= 0xFFFFUL)
            v = (DWORD)(long)(short)v;          /* &HFFFF = -1           */
        f_ild4(&v);
        return S_OK;
    }
    if (*s == '-' || *s == '+')
        neg = *s++ == '-';
    for (;; s++) {                              /* Ganzzahlteil          */
        if (*s >= '0' && *s <= '9') {
            any = 1;
            if (!nd && *s == '0')
                continue;
            if (nd < 18) {
                i = 17 - nd++;
                bcd[i >> 1] |= (BYTE)((*s - '0') << ((i & 1) * 4));
            } else
                e++;
        } else if (*s == th && any && th != dec)
            ;
        else
            break;
    }
    if (*s == dec) {
        for (s++; *s >= '0' && *s <= '9'; s++) {
            any = 1;
            if (!nd && *s == '0') {
                e--;
                continue;
            }
            if (nd < 18) {
                i = 17 - nd++;
                bcd[i >> 1] |= (BYTE)((*s - '0') << ((i & 1) * 4));
                e--;
            }
        }
    }
    if (!any)
        return DISP_E_TYPEMISMATCH;
    if (up(*s) == 'E' || up(*s) == 'D') {
        short x = 0, xn = 0, xd = 0;
        if (cy)
            return DISP_E_TYPEMISMATCH;
        s++;
        if (*s == '-' || *s == '+')
            xn = *s++ == '-';
        for (; *s >= '0' && *s <= '9'; s++, xd++)
            if (x < 2000)
                x = x * 10 + (*s - '0');
        if (!xd)
            return DISP_E_TYPEMISMATCH;
        e += xn ? -x : x;
    }
    while (*s == ' ' || *s == '\t')
        s++;
    if (*s)
        return DISP_E_TYPEMISMATCH;
    /* bcd: Ziffern oben ausgerichtet (18 Stellen) -> nd Stellen */
    f_bld(bcd);                                 /* = Ziffern * 10^(18-nd) */
    f_scale(e - (18 - nd));
    if (neg)
        f_chs();
    return S_OK;
}

/* ===================== Umwandlung ===================================== */
static BYTE cy_wr;                              /* Ueberlauf mit Wert (CY) */
static DWORD v_lcid(DWORD lc) { return lc ? lc : GetUserDefaultLCID(); }

/* Quelle (einfacher Typ, keine Zeichenkette) -> ST0 */
static void load_src(const VAR FAR *t)
{
    switch (t->vt) {
    case VT_I2:
    case VT_BOOL:
        f_ild2(&t->lo);
        break;
    case VT_I4:
        f_ild4(&t->lo);
        break;
    case VT_R4:
        f_ld4(&t->lo);
        break;
    case VT_R8:
    case VT_DATE:
        f_ld8(&t->lo);
        break;
    case VT_CY:
        f_ild8(&t->lo);
        f_ld8(&q_e4);
        f_divp();
        break;
    default:
        f_ldz();
    }
}
/* ST0 (verbraucht) -> t als vt */
static HRES store_num(VAR FAR *t, WORD vt, int r8q)
{
    Q8 q;
    switch (vt) {
    case VT_I2:
    case VT_I4:
        f_ist8(&q);
        if ((long)q.hi != ((long)q.lo < 0 ? -1L : 0L) ||
            (vt == VT_I2 && ((long)q.lo < -32768L || (long)q.lo > 32767L)))
            return DISP_E_OVERFLOW;
        if (vt == VT_I2)
            *(short FAR *)&t->lo = (short)q.lo;
        else
            t->lo = q.lo;
        return S_OK;
    case VT_R4:
        f_clex();
        f_st4(&q);
        if (f_sw() & SW_OE)
            return DISP_E_OVERFLOW;
        t->lo = q.lo;
        return S_OK;
    case VT_R8:
    case VT_DATE:
        f_clex();
        f_st8(&q);
        if (f_sw() & SW_OE)
            return DISP_E_OVERFLOW;
        t->lo = q.lo;
        t->hi = q.hi;
        return S_OK;
    case VT_CY:
        if (r8q && !f_zero() && f_lt1()) {     /* Eigenheit wie Microsoft */
            f_pop();
            return DISP_E_OVERFLOW;
        }
        f_mul8(&q_e4);
        if (!f_zero() && f_lt1()) {
            f_pop();
            return DISP_E_OVERFLOW;
        }
        f_ist8(&q);
        if (q_indef(&q)) {
            t->lo = q.lo;
            t->hi = q.hi;
            cy_wr = 1;
            return DISP_E_OVERFLOW;
        }
        t->lo = q.lo;
        t->hi = q.hi;
        return S_OK;
    case VT_BOOL:
        *(short FAR *)&t->lo = f_zero() ? 0 : -1;
        f_pop();
        return S_OK;
    }
    f_pop();
    return DISP_E_TYPEMISMATCH;
}
static HRES conv(VAR FAR *t, WORD vt, DWORD lc, int quirk);
/* Standardeigenschaft eines IDispatch holen */
static HRES disp_value(PUNK p, VAR FAR *r)
{
    static const GUID16 __far iid_null = { 0, 0, 0, { 0 } };
    static WORD dpp[6];
    WORD w[17];
    if (!p)
        return DISP_E_TYPEMISMATCH;
    fmemset(dpp, 0, sizeof(dpp));
    r->vt = VT_EMPTY;
    w[2] = 0; w[3] = 0;                         /* DISPID_VALUE          */
    w[4] = OFFOF(&iid_null); w[5] = SELOF(&iid_null);
    w[6] = (WORD)GetUserDefaultLCID(); w[7] = 0;
    w[8] = 2;                                   /* DISPATCH_PROPERTYGET  */
    w[9] = OFFOF(dpp); w[10] = SELOF(dpp);
    w[11] = OFFOF(r); w[12] = SELOF(r);
    w[13] = w[14] = w[15] = w[16] = 0;
    return ole_meth(p, 6, 17, w);
}
static HRES conv(VAR FAR *t, WORD vt, DWORD lc, int quirk)
{
    WORD sv = t->vt;
    HRES r;
    LPCSTR s;
    lc = v_lcid(lc);
    if (sv == VT_DISPATCH) {
        VAR x;
        if ((r = disp_value((PUNK)t->lo, &x)) != 0)
            return r;
        r = conv(&x, vt, lc, 0);
        if (!r) {
            fmemcpy(&t->lo, &x.lo, 8);
            if (vt == VT_BSTR && x.vt == VT_BSTR)
                x.vt = VT_EMPTY;                /* geht an t ueber       */
        }
        VariantClear(&x);
        return r;
    }
    if (sv & (VT_ARRAY | VT_BYREF) || sv == VT_UNKNOWN || sv == VT_VARIANT)
        return DISP_E_TYPEMISMATCH;
    if (sv == vt) {
        if (sv == VT_BSTR && t->lo &&
            !(t->lo = (DWORD)b_new((BSTR)t->lo, SysStringLen((BSTR)t->lo))))
            return E_OUTOFMEMORY;
        return S_OK;
    }
    if (sv == VT_NULL || sv == VT_ERROR || vt == VT_ERROR)
        return DISP_E_TYPEMISMATCH;
    if (vt == VT_NULL || vt == VT_EMPTY)
        return S_OK;
    s = (LPCSTR)t->lo;
    if (vt == VT_BSTR) {
        BSTR b;
        WORD n = 0;
        r = S_OK;
        fpu_on();
        switch (sv) {
        case VT_EMPTY:
            cv_buf[0] = 0;
            break;
        case VT_I2:
        case VT_BOOL:
            n = fmt_int(*(short FAR *)&t->lo);
            break;
        case VT_I4:
            n = fmt_int((long)t->lo);
            break;
        case VT_R4:
        case VT_R8:
            load_src(t);
            n = fmt_real(sv == VT_R4 ? 7 : 15, lc);
            break;
        case VT_CY:
            n = fmt_cy((Q8 FAR *)&t->lo, lc);
            break;
        case VT_DATE:
            load_src(t);
            r = fmt_date(lc);
            n = fstrlen(cv_buf);
            break;
        default:
            r = DISP_E_TYPEMISMATCH;
        }
        fpu_off();
        if (r)
            return r;
        if (!(b = b_new(cv_buf, n ? n : fstrlen(cv_buf))))
            return E_OUTOFMEMORY;
        t->lo = (DWORD)b;
        return S_OK;
    }
    fpu_on();
    if (sv == VT_BSTR)
        r = vt == VT_DATE ? parse_date(s, lc) : parse_num(s, lc, vt == VT_CY);
    else {
        load_src(t);
        r = S_OK;
    }
    if (!r)
        r = store_num(t, vt, quirk && sv == VT_R8);
    fpu_off();
    return r;
}
static int vt_dest(WORD vt)
{
    if ((vt & ~(VT_ARRAY | VT_BYREF | 0x0FFF)) || (vt & 0x0FFF) > VT_UNKNOWN ||
        vt == VT_VARIANT)
        return 0;
    return 1;
}
HRES API VariantChangeTypeEx(VAR FAR *d, VAR FAR *s, DWORD lc, WORD fl, WORD vt)
{
    VAR t;
    HRES r;
    (void)fl;
    if (!vt_ok(s->vt) || !vt_dest(vt))
        return DISP_E_BADVARTYPE;
    if ((vt & (VT_ARRAY | VT_BYREF)) || vt == VT_DISPATCH || vt == VT_UNKNOWN)
        return DISP_E_TYPEMISMATCH;
    if ((r = v_deref(&t, s)) != 0)
        return r;
    if ((r = conv(&t, vt, lc, 1)) != 0)
        return r;
    if ((r = VariantClear(d)) != 0) {
        if (vt == VT_BSTR)
            SysFreeString((BSTR)t.lo);
        return r;
    }
    fmemcpy(d, &t, 16);
    d->vt = vt;
    return S_OK;
}
HRES API VariantChangeType(VAR FAR *d, VAR FAR *s, WORD fl, WORD vt)
{
    return VariantChangeTypeEx(d, s, 0, fl, vt);
}
/* Var*From*: Quelle in t, Ziel o */
static HRES vfrom(VAR FAR *t, WORD vt, DWORD lc, void FAR *o)
{
    HRES r;
    cy_wr = 0;
    r = conv(t, vt, lc, 0);
    if (!r || cy_wr)
        fmemcpy(o, &t->lo, vt_sz[vt]);
    return r;
}

/* VariantTimeToDosDateTime/DosDateTimeToVariantTime */
short API VariantTimeToDosDateTime(DWORD hi, DWORD lo, WORD FAR *pd, WORD FAR *pt)
{
    Q8 x, q;
    long day;
    DWORD sec;
    short y, m, d;
    x.lo = lo; x.hi = hi;
    fpu_on();
    f_ld8(&x);
    f_dup();
    f_trunc();
    f_ist8(&q);
    day = (long)q.lo;
    f_ild8(&q);
    f_subp();
    f_abs();
    f_mul8(&q_86400);
    f_ist8(&q);
    fpu_off();
    sec = q.lo;
    if (sec >= 86400UL) {                       /* auf Mitternacht gerundet */
        sec = 0;
        day++;
    }
    if (day < D_MIN || day > D_MAX)
        return 0;
    d_civil(day, &y, &m, &d);
    if (y < 1980 || y > 2107)
        return 0;
    *pd = (WORD)((y - 1980) << 9 | m << 5 | d);
    *pt = (WORD)((sec / 3600) << 11 | (sec / 60 % 60) << 5 | (sec % 60) / 2);
    return 1;
}
short API DosDateTimeToVariantTime(WORD dd, WORD dtm, Q8 FAR *o)
{
    long day;
    DWORD sec;
    short y = (dd >> 9) + 1980, m = (dd >> 5) & 15, d = dd & 31;
    if (m < 1 || m > 12 || d < 1 || d > d_mdays(y, m))
        return 0;
    day = d_rd(y, m, d) - D_EPOCH;
    sec = (dtm >> 11) * 3600UL + ((dtm >> 5) & 63) * 60U + (dtm & 31) * 2U;
    fpu_on();
    f_ild4(&sec);
    f_ld8(&q_86400);
    f_divp();
    f_ild4(&day);
    f_addp();
    f_st8(o);
    fpu_off();
    return 1;
}

/* ===================== SafeArray ====================================== */
static WORD sa_feat(WORD vt)
{
    return vt == VT_BSTR ? FADF_BSTR : vt == VT_VARIANT ? FADF_VARIANT :
           vt == VT_DISPATCH ? FADF_DISPATCH : vt == VT_UNKNOWN ? FADF_UNKNOWN : 0;
}
static DWORD sa_count(const SA FAR *a)
{
    DWORD n = 1;
    WORD i;
    for (i = 0; i < a->dims; i++)
        n *= a->b[i].n;
    return n;
}
/* Inhalte der Elemente ab k freigeben */
static void sa_clr(SA FAR *a, DWORD k, DWORD n)
{
    BYTE FAR *p;
    if (!a->data || !(a->feat & (FADF_BSTR | FADF_VARIANT | FADF_DISPATCH | FADF_UNKNOWN)))
        return;
    for (; k < n; k++) {
        p = hp(a->data, k * a->cb);
        if (a->feat & FADF_BSTR) {
            SysFreeString(*(BSTR FAR *)p);
            *(BSTR FAR *)p = 0;
        } else if (a->feat & FADF_VARIANT)
            VariantClear((VAR FAR *)p);
        else {
            un_release(*(PUNK FAR *)p);
            *(PUNK FAR *)p = 0;
        }
    }
}
HRES API SafeArrayAllocDescriptor(WORD dims, SA FAR * FAR *po)
{
    SA FAR *a;
    if (!po || !dims)
        return E_INVALIDARG;
    if (!(a = bh_zalloc(16 + 8 * (DWORD)dims)))
        return E_OUTOFMEMORY;
    a->dims = dims;
    *po = a;
    return S_OK;
}
HRES API SafeArrayAllocData(SA FAR *a)
{
    DWORD n;
    if (!a)
        return E_INVALIDARG;
    n = sa_count(a) * a->cb;
    if (!(a->data = bh_zalloc(n ? n : 1)))
        return E_OUTOFMEMORY;
    return S_OK;
}
SA FAR * API SafeArrayCreate(WORD vt, WORD dims, const SAB FAR *b)
{
    SA FAR *a;
    WORD i;
    if (vt < VT_I2 || vt > VT_UNKNOWN || !dims || !b ||
        SafeArrayAllocDescriptor(dims, &a))
        return 0;
    a->cb = vt_sz[vt];
    a->feat = sa_feat(vt);
    for (i = 0; i < dims; i++)
        a->b[dims - 1 - i] = b[i];
    if (SafeArrayAllocData(a)) {
        bh_free(a);
        return 0;
    }
    return a;
}
HRES API SafeArrayDestroyData(SA FAR *a)
{
    if (!a)
        return E_INVALIDARG;
    if (a->locks)
        return DISP_E_ARRAYISLOCKED;
    sa_clr(a, 0, sa_count(a));
    bh_free(a->data);
    a->data = 0;
    return S_OK;
}
HRES API SafeArrayDestroyDescriptor(SA FAR *a)
{
    if (!a)
        return E_INVALIDARG;
    if (a->locks)
        return DISP_E_ARRAYISLOCKED;
    bh_free(a);
    return S_OK;
}
HRES API SafeArrayDestroy(SA FAR *a)
{
    HRES r;
    if (!a)
        return S_OK;
    if ((r = SafeArrayDestroyData(a)) != 0)
        return r;
    return SafeArrayDestroyDescriptor(a);
}
WORD API SafeArrayGetDim(SA FAR *a) { return a ? a->dims : 0; }
WORD API SafeArrayGetElemsize(SA FAR *a) { return a ? a->cb : 0; }
HRES API SafeArrayGetUBound(SA FAR *a, WORD n, long FAR *v)
{
    if (!a || !v)
        return E_INVALIDARG;
    if (!n || n > a->dims)
        return DISP_E_BADINDEX;
    *v = a->b[a->dims - n].lb + (long)a->b[a->dims - n].n - 1;
    return S_OK;
}
HRES API SafeArrayGetLBound(SA FAR *a, WORD n, long FAR *v)
{
    if (!a || !v)
        return E_INVALIDARG;
    if (!n || n > a->dims)
        return DISP_E_BADINDEX;
    *v = a->b[a->dims - n].lb;
    return S_OK;
}
HRES API SafeArrayLock(SA FAR *a)
{
    if (!a)
        return E_INVALIDARG;
    if (a->locks == 0xFFFF)
        return E_UNEXPECTED;
    a->locks++;
    return S_OK;
}
HRES API SafeArrayUnlock(SA FAR *a)
{
    if (!a)
        return E_INVALIDARG;
    if (!a->locks)
        return E_UNEXPECTED;
    a->locks--;
    return S_OK;
}
HRES API SafeArrayAccessData(SA FAR *a, void FAR * FAR *pv)
{
    HRES r;
    if (!pv)
        return E_INVALIDARG;
    if ((r = SafeArrayLock(a)) != 0)
        return r;
    *pv = a->data;
    return S_OK;
}
HRES API SafeArrayUnaccessData(SA FAR *a) { return SafeArrayUnlock(a); }
/* Index -> Element; ix[0] gehoert zur ersten Dimension = b[dims-1] */
HRES API SafeArrayPtrOfIndex(SA FAR *a, const long FAR *ix, void FAR * FAR *pv)
{
    DWORD off = 0, mul = 1;
    WORD i;
    if (!a || !ix || !pv)
        return E_INVALIDARG;
    for (i = 0; i < a->dims; i++) {
        const SAB FAR *b = &a->b[a->dims - 1 - i];
        if (ix[i] < 0 || ix[i] < b->lb || ix[i] - b->lb >= (long)b->n)
            return DISP_E_BADINDEX;
        off += (DWORD)(ix[i] - b->lb) * mul;
        mul *= b->n;
    }
    if (!a->data)
        return E_UNEXPECTED;
    *pv = hp(a->data, off * a->cb);
    return S_OK;
}
HRES API SafeArrayGetElement(SA FAR *a, const long FAR *ix, void FAR *pv)
{
    void FAR *p;
    HRES r = SafeArrayPtrOfIndex(a, ix, &p);
    if (r)
        return r;
    if (!pv)
        return E_INVALIDARG;
    if (a->feat & FADF_BSTR) {
        BSTR s = *(BSTR FAR *)p;
        BSTR n = s ? b_new(s, SysStringLen(s)) : 0;
        if (s && !n)
            return E_OUTOFMEMORY;
        *(BSTR FAR *)pv = n;
    } else if (a->feat & FADF_VARIANT) {
        ((VAR FAR *)pv)->vt = VT_EMPTY;
        return VariantCopy((VAR FAR *)pv, (VAR FAR *)p);
    } else {
        fmemcpy(pv, p, a->cb);
        if (a->feat & (FADF_DISPATCH | FADF_UNKNOWN))
            un_addref(*(PUNK FAR *)p);
    }
    return S_OK;
}
HRES API SafeArrayPutElement(SA FAR *a, const long FAR *ix, void FAR *pv)
{
    void FAR *p;
    HRES r = SafeArrayPtrOfIndex(a, ix, &p);
    if (r)
        return r;
    if (a->feat & FADF_BSTR) {
        BSTR s = (BSTR)pv, n = s ? b_new(s, SysStringLen(s)) : 0;
        if (s && !n)
            return E_OUTOFMEMORY;
        SysFreeString(*(BSTR FAR *)p);
        *(BSTR FAR *)p = n;
    } else if (a->feat & FADF_VARIANT)
        return VariantCopy((VAR FAR *)p, (VAR FAR *)pv);
    else if (a->feat & (FADF_DISPATCH | FADF_UNKNOWN)) {
        un_addref((PUNK)pv);
        un_release(*(PUNK FAR *)p);
        *(PUNK FAR *)p = (PUNK)pv;
    } else {
        if (!pv)
            return E_INVALIDARG;
        fmemcpy(p, pv, a->cb);
    }
    return S_OK;
}
HRES API SafeArrayCopy(SA FAR *a, SA FAR * FAR *po)
{
    SA FAR *c;
    DWORD n, k;
    if (!a || !po)
        return E_INVALIDARG;
    *po = 0;
    if (SafeArrayAllocDescriptor(a->dims, &c))
        return E_OUTOFMEMORY;
    fmemcpy(c, a, 16 + 8 * a->dims);
    c->locks = 0;
    c->data = 0;
    if (a->data) {
        if (SafeArrayAllocData(c)) {
            bh_free(c);
            return E_OUTOFMEMORY;
        }
        n = sa_count(a);
        for (k = 0; k < n; k++) {
            BYTE FAR *s = hp(a->data, k * a->cb), FAR *d = hp(c->data, k * c->cb);
            if (a->feat & FADF_BSTR) {
                BSTR b = *(BSTR FAR *)s;
                *(BSTR FAR *)d = b ? b_new(b, SysStringLen(b)) : 0;
            } else if (a->feat & FADF_VARIANT)
                v_deep((VAR FAR *)d, (VAR FAR *)s);
            else {
                fmemcpy(d, s, a->cb);
                if (a->feat & (FADF_DISPATCH | FADF_UNKNOWN))
                    un_addref(*(PUNK FAR *)s);
            }
        }
    }
    *po = c;
    return S_OK;
}
/* nur die letzte Dimension (b[0]) aendert sich */
HRES API SafeArrayRedim(SA FAR *a, const SAB FAR *nb)
{
    DWORD on, nn, rest;
    BYTE FAR *d;
    if (!a || !nb)
        return E_INVALIDARG;
    if (a->locks)
        return DISP_E_ARRAYISLOCKED;
    on = sa_count(a);
    rest = a->b[0].n ? on / a->b[0].n : 0;
    if (!a->b[0].n) {
        WORD i;
        for (rest = 1, i = 1; i < a->dims; i++)
            rest *= a->b[i].n;
    }
    nn = rest * nb->n;
    if (nn < on)
        sa_clr(a, nn, on);
    if (!(d = bh_zalloc(nn * a->cb ? nn * a->cb : 1)))
        return E_OUTOFMEMORY;
    if (a->data) {
        hcopy(d, a->data, (nn < on ? nn : on) * a->cb);
        bh_free(a->data);
    }
    a->data = d;
    a->b[0] = *nb;
    return S_OK;
}

/* ===================== Dispatch-Hilfen =================================== */
typedef struct { VAR FAR *arg; long FAR *named; WORD n, nnamed; } DPAR;
HRES API DispGetParam(DPAR FAR *dp, WORD pos, WORD vt, VAR FAR *res, WORD FAR *perr)
{
    WORD i, k;
    HRES r;
    if (!dp || !res)
        return E_INVALIDARG;
    for (i = 0; i < dp->nnamed; i++)
        if (dp->named[i] == (long)pos)
            break;
    if (i < dp->nnamed)
        k = i;
    else if (pos < dp->n - dp->nnamed)
        k = dp->n - pos - 1;
    else
        return DISP_E_PARAMNOTFOUND;
    res->vt = VT_EMPTY;
    r = VariantChangeType(res, &dp->arg[k], 0, vt);
    if (r && perr)
        *perr = k;
    return r;
}
/* ---- CreateDispTypeInfo: ITypeInfo aus INTERFACEDATA (16 Bit):
   METHODDATA 22 Byte {szName, ppdata, dispid, iMeth, cc, cArgs, wFlags,
   vtReturn}, PARAMDATA 6 Byte {szName, vt}. Wie OLE 2 behaelt das
   Typobjekt nur den Zeiger auf die Beschreibung (R_DISP: ein danach
   geaenderter Name gilt), sie muss also bleiben. ---- */
typedef OD_PD PD;
typedef OD_MD MD;
typedef struct { MD FAR *md; WORD n; } IDATA;
typedef struct { const void __far *vt; WORD refs, n; MD FAR *md; } TI;
typedef TI FAR *PTI;

#define CC_CDECL  1
#define CC_PASCAL 2
#define DISPID_PROPERTYPUT  (-3L)
#define DISPATCH_PROPERTYPUT 4
#define DISP_E_MEMBERNOTFOUND 0x80020003UL
#define DISP_E_UNKNOWNNAME    0x80020006UL
#define DISP_E_NONAMEDARGS    0x80020007UL
#define DISP_E_BADPARAMCOUNT  0x8002000EUL
#define DISP_E_PARAMNOTOPTIONAL 0x8002000FUL
#define TYPE_E_ELEMENTNOTFOUND 0x8002802BUL
#define IID_ITYPEINFO  0x00020401UL
#define IID_IDISPATCH  0x00020400UL

static const char __far k_od_tim[] = "OLE2DISP: ITypeInfo nicht eingebaut: ";
static const char __far k_od_cc[] = "OLE2DISP: Aufrufart nicht eingebaut: ";

static int iid_disp(const GUID16 FAR *r, DWORD n)
{
    return r && r->d1 == n && !r->d2 && !r->d3 && r->d4[0] == 0xC0 && !r->d4[1]
        && !r->d4[2] && !r->d4[3] && !r->d4[4] && !r->d4[5] && !r->d4[6] && r->d4[7] == 0x46;
}
static void FAR *sh_alloc(DWORD n)
{
    WORD h = GlobalAlloc(0x2042, n);            /* teilbar, genullt      */
    return h ? (void FAR *)GlobalLock(h) : 0;
}

static HRES APIC ti_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (!pv)
        return E_INVALIDARG;
    if (ole_isiid(r, IID_IUNKNOWN) || iid_disp(r, IID_ITYPEINFO)) {
        ((PTI)t)->refs++;
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static DWORD APIC ti_add(PUNK t) { return ++((PTI)t)->refs; }
static DWORD APIC ti_rel(PUNK t)
{
    PTI p = (PTI)t;
    if (--p->refs)
        return p->refs;
    GlobalFree(SELOF(p));
    return 0;
}
static MD FAR *ti_find(PTI p, long id, WORD fl)
{
    WORD i;
    for (i = 0; i < p->n; i++)
        if (p->md[i].id == id && (!fl || (p->md[i].fl & fl)))
            return &p->md[i];
    return 0;
}
/* GetNames: OLE2DISP 2.0 liefert hier fuer jede Kennung 0 Namen (R_DISP) */
static HRES APIC ti_names(PUNK t, long id, BSTR FAR *nm, WORD max, WORD FAR *pc)
{
    (void)t; (void)id; (void)nm; (void)max;
    if (!pc)
        return E_INVALIDARG;
    *pc = 0;
    return S_OK;
}
static HRES APIC ti_ids(PUNK t, char FAR * FAR *nm, WORD n, long FAR *ids)
{
    PTI p = (PTI)t;
    MD FAR *m = 0;
    WORD i, j;
    HRES r = S_OK;
    if (!nm || !ids || !n)
        return E_INVALIDARG;
    for (i = 0; i < n; i++)
        ids[i] = -1L;                           /* DISPID_UNKNOWN        */
    for (i = 0; i < p->n; i++)
        if (!fstricmp(p->md[i].nm, nm[0])) {
            m = &p->md[i];
            break;
        }
    if (!m)
        return DISP_E_UNKNOWNNAME;
    ids[0] = m->id;
    for (i = 1; i < n; i++) {
        for (j = 0; j < m->na; j++)
            if (m->pd[j].nm && !fstricmp(m->pd[j].nm, nm[i]))
                break;
        if (j < m->na)
            ids[i] = j;
        else
            r = DISP_E_UNKNOWNNAME;
    }
    return r;
}
/* Wert eines Arguments in Stapelworten: 2, 4, 8 oder 16 Byte */
static WORD arg_size(WORD vt)
{
    if (vt & (VT_BYREF | VT_ARRAY))
        return 4;
    switch (vt) {
    case VT_I2: case VT_BOOL: return 2;
    case VT_R8: case VT_CY: case VT_DATE: return 8;
    case VT_VARIANT: return 16;
    }
    return 4;
}
#define NAW 64
/* Methode m von inst (cdecl ueber die vtable) mit den Argumenten aus dp
   aufrufen, wie OLE2DISP: auch fuer ITypeInfo::Invoke von gui/otlb.c */
HRES od_call(void FAR *inst, MD FAR *m, WORD fl, void FAR *dpv, void FAR *resv, WORD FAR *perr)
{
    DPAR FAR *dp = (DPAR FAR *)dpv;
    VAR FAR *res = (VAR FAR *)resv;
    VAR tv[16];
    WORD w[NAW], nw, i, j, k, npos, sz;
    void FAR * FAR *vt;
    void FAR *fn;
    DWORD rv;
    HRES r = S_OK;
    if (!inst || !dp)
        return E_INVALIDARG;
    if (m->cc != CC_CDECL) {
        glogfn(k_od_cc, m->cc);
        return E_NOTIMPL;
    }
    if (dp->n != m->na)
        return DISP_E_BADPARAMCOUNT;
    if (m->na > 16)
        return E_INVALIDARG;
    npos = dp->n - dp->nnamed;
    w[0] = OFFOF(inst); w[1] = SELOF(inst);
    nw = 2;
    for (i = 0; i < m->na; i++)
        tv[i].vt = VT_EMPTY;
    for (i = 0; i < m->na && !r; i++) {
        WORD pv = m->pd[i].vt;
        VAR FAR *s;
        for (j = 0; j < dp->nnamed; j++)
            if (dp->named[j] == (long)i || (dp->named[j] == DISPID_PROPERTYPUT
                                         && (fl & DISPATCH_PROPERTYPUT) && i == m->na - 1))
                break;
        if (j < dp->nnamed)
            k = j;
        else if ((fl & DISPATCH_PROPERTYPUT) && i == m->na - 1) {
            r = DISP_E_PARAMNOTOPTIONAL;        /* Wert nur benannt     */
            break;
        } else if (i < npos)
            k = dp->n - 1 - i;
        else {
            r = DISP_E_PARAMNOTFOUND;
            if (perr)
                *perr = i;
            break;
        }
        s = &dp->arg[k];
        sz = arg_size(pv);
        if (nw + sz / 2 > NAW) {
            r = E_INVALIDARG;
            break;
        }
        if (pv == VT_VARIANT) {
            fmemcpy(&w[nw], s, 16);
        } else if (pv & VT_BYREF) {
            if (s->vt != pv) {
                r = DISP_E_TYPEMISMATCH;        /* ohne Argumentnummer  */
                break;
            }
            w[nw] = (WORD)s->lo; w[nw + 1] = (WORD)(s->lo >> 16);
        } else {
            if ((r = VariantChangeType(&tv[i], s, 0, pv)) != 0) {
                if (perr)
                    *perr = k;
                break;
            }
            fmemcpy(&w[nw], &tv[i].lo, sz);
        }
        nw += sz / 2;
    }
    if (!r) {
        vt = *(void FAR * FAR * FAR *)inst;
        fn = vt[m->im];
        rv = (DWORD)call16c(fn, ds_of_code(SELOF(fn), cur_task >= 0 ? wt[cur_task].hinst : 0),
                            nw, w);
        if (res) {                              /* wie OLE 2: nur vt und */
            res->vt = m->vr;                    /* der Wert in seiner    */
            switch (m->vr) {                    /* Groesse, Rest bleibt  */
            case VT_EMPTY:
                break;
            case VT_I2: case VT_BOOL:
                *(WORD FAR *)&res->lo = (WORD)rv;
                break;
            case VT_R4: case VT_R8: case VT_CY: case VT_DATE: case VT_VARIANT:
                /* Microsoft C: Zeiger auf den Wert in DX:AX */
                if (rv)
                    fmemcpy(m->vr == VT_VARIANT ? (void FAR *)res : (void FAR *)&res->lo,
                            (void FAR *)rv, m->vr == VT_VARIANT ? 16 : m->vr == VT_R4 ? 4 : 8);
                break;
            default:
                res->lo = rv;
            }
        }
    }
    for (i = 0; i < m->na; i++)
        VariantClear(&tv[i]);
    return r;
}
static HRES APIC ti_inv(PUNK t, void FAR *inst, long id, WORD fl, DPAR FAR *dp, VAR FAR *res,
                        void FAR *ex, WORD FAR *perr)
{
    MD FAR *m;
    (void)ex;
    if (!inst || !dp)
        return E_INVALIDARG;
    if (!(m = ti_find((PTI)t, id, fl)))
        return DISP_E_MEMBERNOTFOUND;
    return od_call(inst, m, fl, dp, res, perr);
}
static HRES APIC ti_ni(PUNK t)
{
    (void)t;
    glogfn(k_od_tim, 0);
    return E_NOTIMPL;
}
static void APIC ti_void(PUNK t, void FAR *x) { (void)t; (void)x; }
static void (__far * const __far ti_vt[])() = {
    (void (__far *)())ti_qi, (void (__far *)())ti_add, (void (__far *)())ti_rel,
    (void (__far *)())ti_ni,    /* 3 GetTypeAttr          */
    (void (__far *)())ti_ni,    /* 4 GetTypeComp          */
    (void (__far *)())ti_ni,    /* 5 GetFuncDesc          */
    (void (__far *)())ti_ni,    /* 6 GetVarDesc           */
    (void (__far *)())ti_names, /* 7 GetNames             */
    (void (__far *)())ti_ni,    /* 8 GetRefTypeOfImplType */
    (void (__far *)())ti_ni,    /* 9 GetImplTypeFlags     */
    (void (__far *)())ti_ids,   /* 10 GetIDsOfNames       */
    (void (__far *)())ti_inv,   /* 11 Invoke              */
    (void (__far *)())ti_ni,    /* 12 GetDocumentation    */
    (void (__far *)())ti_ni,    /* 13 GetDllEntry         */
    (void (__far *)())ti_ni,    /* 14 GetRefTypeInfo      */
    (void (__far *)())ti_ni,    /* 15 AddressOfMember     */
    (void (__far *)())ti_ni,    /* 16 CreateInstance      */
    (void (__far *)())ti_ni,    /* 17 GetMops             */
    (void (__far *)())ti_ni,    /* 18 GetContainingTypeLib */
    (void (__far *)())ti_void,  /* 19 ReleaseTypeAttr     */
    (void (__far *)())ti_void,  /* 20 ReleaseFuncDesc     */
    (void (__far *)())ti_void   /* 21 ReleaseVarDesc      */
};
HRES API CreateDispTypeInfo(void FAR *idata, DWORD lc, PUNK FAR *pti)
{
    IDATA FAR *id = (IDATA FAR *)idata;
    PTI p;
    (void)lc;
    if (!pti)
        return E_INVALIDARG;
    *pti = 0;
    if (!id || (id->n && !id->md))
        return E_INVALIDARG;
    if (!(p = (PTI)sh_alloc(sizeof(TI))))
        return E_OUTOFMEMORY;
    p->vt = (const void __far *)ti_vt;
    p->refs = 1;
    p->n = id->n;
    p->md = id->md;
    *pti = (PUNK)p;
    return S_OK;
}

HRES API DispGetIDsOfNames(PUNK ti, char FAR * FAR *nm, WORD n, long FAR *ids)
{
    WORD w[8];
    if (!ti)
        return E_INVALIDARG;
    w[2] = OFFOF(nm); w[3] = SELOF(nm);
    w[4] = n;
    w[5] = OFFOF(ids); w[6] = SELOF(ids);
    return ole_meth(ti, 10, 7, w);
}
HRES API DispInvoke(void FAR *th, PUNK ti, long id, WORD fl, DPAR FAR *dp, VAR FAR *res,
                    void FAR *ex, WORD FAR *perr)
{
    WORD w[16];
    if (!ti)
        return E_INVALIDARG;
    w[2] = OFFOF(th); w[3] = SELOF(th);
    w[4] = (WORD)id; w[5] = (WORD)(id >> 16);
    w[6] = fl;
    w[7] = OFFOF(dp); w[8] = SELOF(dp);
    w[9] = OFFOF(res); w[10] = SELOF(res);
    w[11] = OFFOF(ex); w[12] = SELOF(ex);
    w[13] = OFFOF(perr); w[14] = SELOF(perr);
    return ole_meth(ti, 11, 15, w);
}

/* ---- CreateStdDispatch: IUnknown (innen) + IDispatch, aggregierbar ---- */
typedef struct {
    const void __far *vu;                       /* inneres IUnknown      */
    const void __far *vd;                       /* IDispatch             */
    WORD refs;
    PUNK outer, ti;
    void FAR *th;
} SD;
typedef SD FAR *PSD;
#define SD_OF(t) ((PSD)((BYTE FAR *)(t) - 4))

static HRES APIC su_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    PSD s = (PSD)t;
    if (!pv)
        return E_INVALIDARG;
    if (ole_isiid(r, IID_IUNKNOWN))
        *pv = (void FAR *)&s->vu;
    else if (iid_disp(r, IID_IDISPATCH))
        *pv = (void FAR *)&s->vd;
    else {
        *pv = 0;
        return E_NOINTERFACE;
    }
    if (*pv == (void FAR *)&s->vd && s->outer) {
        WORD w[2];
        ole_meth(s->outer, 1, 2, w);
    } else
        s->refs++;
    return S_OK;
}
static DWORD APIC su_add(PUNK t) { return ++((PSD)t)->refs; }
static DWORD APIC su_rel(PUNK t)
{
    PSD s = (PSD)t;
    WORD w[2];
    if (--s->refs)
        return s->refs;
    if (s->ti)
        ole_meth(s->ti, 2, 2, w);
    GlobalFree(SELOF(s));
    return 0;
}
static PUNK sd_ctl(PSD s) { return s->outer ? s->outer : (PUNK)&s->vu; }
static HRES APIC sd_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    WORD w[6];
    w[2] = OFFOF(r); w[3] = SELOF(r);
    w[4] = OFFOF(pv); w[5] = SELOF(pv);
    return ole_meth(sd_ctl(SD_OF(t)), 0, 6, w);
}
static DWORD APIC sd_add(PUNK t)
{
    WORD w[2];
    return ole_meth(sd_ctl(SD_OF(t)), 1, 2, w);
}
static DWORD APIC sd_rel(PUNK t)
{
    WORD w[2];
    return ole_meth(sd_ctl(SD_OF(t)), 2, 2, w);
}
static HRES APIC sd_cnt(PUNK t, WORD FAR *pc)
{
    (void)t;
    if (!pc)
        return E_INVALIDARG;
    *pc = 1;
    return S_OK;
}
static HRES APIC sd_gti(PUNK t, WORD i, DWORD lc, PUNK FAR *pp)
{
    PSD s = SD_OF(t);
    WORD w[2];
    (void)lc;
    if (!pp)
        return E_INVALIDARG;
    if (i)
        return DISP_E_BADINDEX;                 /* *pp bleibt (wie OLE 2) */
    *pp = 0;
    if (s->ti) {
        ole_meth(s->ti, 1, 2, w);
        *pp = s->ti;
    }
    return S_OK;
}
static HRES APIC sd_ids(PUNK t, const GUID16 FAR *r, char FAR * FAR *nm, WORD n, DWORD lc,
                        long FAR *ids)
{
    (void)r; (void)lc;
    return DispGetIDsOfNames(SD_OF(t)->ti, nm, n, ids);
}
static HRES APIC sd_inv(PUNK t, long id, const GUID16 FAR *r, DWORD lc, WORD fl, DPAR FAR *dp,
                        VAR FAR *res, void FAR *ex, WORD FAR *perr)
{
    PSD s = SD_OF(t);
    (void)r; (void)lc;
    return DispInvoke(s->th, s->ti, id, fl, dp, res, ex, perr);
}
static void (__far * const __far su_vt[])() = {
    (void (__far *)())su_qi, (void (__far *)())su_add, (void (__far *)())su_rel
};
static void (__far * const __far sd_vt[])() = {
    (void (__far *)())sd_qi, (void (__far *)())sd_add, (void (__far *)())sd_rel,
    (void (__far *)())sd_cnt, (void (__far *)())sd_gti, (void (__far *)())sd_ids,
    (void (__far *)())sd_inv
};
HRES API CreateStdDispatch(PUNK outer, void FAR *th, PUNK ti, PUNK FAR *pu)
{
    PSD s;
    WORD w[2];
    if (!pu)
        return E_INVALIDARG;
    *pu = 0;
    if (!th || !ti)
        return E_INVALIDARG;
    if (!(s = (PSD)sh_alloc(sizeof(SD))))
        return E_OUTOFMEMORY;
    s->vu = (const void __far *)su_vt;
    s->vd = (const void __far *)sd_vt;
    s->refs = 1;
    s->outer = outer;
    s->ti = ti;
    s->th = th;
    ole_meth(ti, 1, 2, w);                      /* AddRef                */
    *pu = (PUNK)&s->vu;
    return S_OK;
}
HRES API DoInvokeMethod(void)
{
    glogfn(k_od_ni, 107);
    return E_NOTIMPL;
}

/* ===================== aktive Objekte ===================================== */
/* wie OLE 2: Elementmoniker "!" + Klassenkennung in der Tabelle laufender
   Objekte (gui/olemon.c) */
static HRES ao_get(const GUID16 FAR *cl, PUNK FAR *rot, PUNK FAR *mk)
{
    char s[40];
    HRES r;
    if (!cl)
        return E_INVALIDARG;
    ole_gstr(cl, s);
    if ((r = GetRunningObjectTable(0, (void FAR * FAR *)rot)) != 0)
        return r;
    return CreateItemMoniker("!", s, (void FAR * FAR *)mk);
}
HRES API RegisterActiveObject(PUNK u, const GUID16 FAR *cl, void FAR *res, DWORD FAR *reg)
{
    PUNK rot, mk;
    WORD w[10];
    HRES r;
    (void)res;
    if (!u || !reg)
        return E_INVALIDARG;
    if ((r = ao_get(cl, &rot, &mk)) != 0)
        return r;
    w[2] = 0; w[3] = 0;                         /* grfFlags              */
    w[4] = OFFOF(u); w[5] = SELOF(u);
    w[6] = OFFOF(mk); w[7] = SELOF(mk);
    w[8] = OFFOF(reg); w[9] = SELOF(reg);
    r = ole_meth(rot, 3, 10, w);
    un_release(mk);
    return r;
}
HRES API RevokeActiveObject(DWORD reg, void FAR *res)
{
    PUNK rot;
    WORD w[4];
    (void)res;
    if (GetRunningObjectTable(0, (void FAR * FAR *)&rot))
        return E_FAIL;
    w[2] = (WORD)reg; w[3] = (WORD)(reg >> 16);
    return ole_meth(rot, 4, 4, w);
}
HRES API GetActiveObject(const GUID16 FAR *cl, void FAR *res, PUNK FAR *pu)
{
    PUNK rot, mk;
    WORD w[6];
    HRES r;
    (void)res;
    if (!pu)
        return E_INVALIDARG;
    *pu = 0;
    if ((r = ao_get(cl, &rot, &mk)) != 0)
        return r;
    w[2] = OFFOF(mk); w[3] = SELOF(mk);
    w[4] = OFFOF(pu); w[5] = SELOF(pu);
    r = ole_meth(rot, 6, 6, w);
    un_release(mk);
    return r ? MK_E_UNAVAILABLE : S_OK;
}

/* ===================== IIDs als Daten ===================================== */
static GUID16 __far od_iid[7];
/* OLE2DISP 33/34, TYPELIB 5-9: {000204xx-0000-0000-C000-000000000046} */
void FAR *odisp_data(int typelib, WORD ord)
{
    static const BYTE __far dsp[2] = { 0x00, 0x04 };
    static const BYTE __far tlb[5] = { 0x05, 0x06, 0x03, 0x01, 0x02 };
    WORD n, i;
    if (!typelib && ord >= 33 && ord <= 34)
        n = dsp[ord - 33], i = ord - 33;
    else if (typelib && ord >= 5 && ord <= 9)
        n = tlb[ord - 5], i = ord - 3;
    else
        return 0;
    od_iid[i].d1 = 0x00020400UL | n;
    od_iid[i].d2 = od_iid[i].d3 = 0;
    fmemset(od_iid[i].d4, 0, 8);
    od_iid[i].d4[0] = 0xC0;
    od_iid[i].d4[7] = 0x46;
    return &od_iid[i];
}

/* ===================== Var*From* ========================================= */
/* erzeugt aus der Tabelle der Exporte (Ordinalzahlen 43-106) */
HRES API VarI2FromI4(long v, void FAR *o)
{
    VAR t;
    t.vt = 3; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 2, 0, o);
}
HRES API VarI2FromR4(DWORD v, void FAR *o)
{
    VAR t;
    t.vt = 4; t.hi = 0;
    t.lo = v;
    return vfrom(&t, 2, 0, o);
}
HRES API VarI2FromR8(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 5; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 2, 0, o);
}
HRES API VarI2FromCy(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 6; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 2, 0, o);
}
HRES API VarI2FromDate(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 7; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 2, 0, o);
}
HRES API VarI2FromStr(LPSTR v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 8; t.hi = 0;
    t.lo = (DWORD)v; (void)fl;
    return vfrom(&t, 2, lc, o);
}
HRES API VarI2FromDisp(PUNK v, DWORD lc, void FAR *o)
{
    VAR t;
    t.vt = 9; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 2, lc, o);
}
HRES API VarI2FromBool(short v, void FAR *o)
{
    VAR t;
    t.vt = 11; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 2, 0, o);
}
HRES API VarI4FromI2(short v, void FAR *o)
{
    VAR t;
    t.vt = 2; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 3, 0, o);
}
HRES API VarI4FromR4(DWORD v, void FAR *o)
{
    VAR t;
    t.vt = 4; t.hi = 0;
    t.lo = v;
    return vfrom(&t, 3, 0, o);
}
HRES API VarI4FromR8(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 5; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 3, 0, o);
}
HRES API VarI4FromCy(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 6; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 3, 0, o);
}
HRES API VarI4FromDate(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 7; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 3, 0, o);
}
HRES API VarI4FromStr(LPSTR v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 8; t.hi = 0;
    t.lo = (DWORD)v; (void)fl;
    return vfrom(&t, 3, lc, o);
}
HRES API VarI4FromDisp(PUNK v, DWORD lc, void FAR *o)
{
    VAR t;
    t.vt = 9; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 3, lc, o);
}
HRES API VarI4FromBool(short v, void FAR *o)
{
    VAR t;
    t.vt = 11; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 3, 0, o);
}
HRES API VarR4FromI2(short v, void FAR *o)
{
    VAR t;
    t.vt = 2; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 4, 0, o);
}
HRES API VarR4FromI4(long v, void FAR *o)
{
    VAR t;
    t.vt = 3; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 4, 0, o);
}
HRES API VarR4FromR8(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 5; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 4, 0, o);
}
HRES API VarR4FromCy(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 6; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 4, 0, o);
}
HRES API VarR4FromDate(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 7; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 4, 0, o);
}
HRES API VarR4FromStr(LPSTR v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 8; t.hi = 0;
    t.lo = (DWORD)v; (void)fl;
    return vfrom(&t, 4, lc, o);
}
HRES API VarR4FromDisp(PUNK v, DWORD lc, void FAR *o)
{
    VAR t;
    t.vt = 9; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 4, lc, o);
}
HRES API VarR4FromBool(short v, void FAR *o)
{
    VAR t;
    t.vt = 11; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 4, 0, o);
}
HRES API VarR8FromI2(short v, void FAR *o)
{
    VAR t;
    t.vt = 2; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 5, 0, o);
}
HRES API VarR8FromI4(long v, void FAR *o)
{
    VAR t;
    t.vt = 3; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 5, 0, o);
}
HRES API VarR8FromR4(DWORD v, void FAR *o)
{
    VAR t;
    t.vt = 4; t.hi = 0;
    t.lo = v;
    return vfrom(&t, 5, 0, o);
}
HRES API VarR8FromCy(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 6; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 5, 0, o);
}
HRES API VarR8FromDate(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 7; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 5, 0, o);
}
HRES API VarR8FromStr(LPSTR v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 8; t.hi = 0;
    t.lo = (DWORD)v; (void)fl;
    return vfrom(&t, 5, lc, o);
}
HRES API VarR8FromDisp(PUNK v, DWORD lc, void FAR *o)
{
    VAR t;
    t.vt = 9; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 5, lc, o);
}
HRES API VarR8FromBool(short v, void FAR *o)
{
    VAR t;
    t.vt = 11; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 5, 0, o);
}
HRES API VarDateFromI2(short v, void FAR *o)
{
    VAR t;
    t.vt = 2; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 7, 0, o);
}
HRES API VarDateFromI4(long v, void FAR *o)
{
    VAR t;
    t.vt = 3; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 7, 0, o);
}
HRES API VarDateFromR4(DWORD v, void FAR *o)
{
    VAR t;
    t.vt = 4; t.hi = 0;
    t.lo = v;
    return vfrom(&t, 7, 0, o);
}
HRES API VarDateFromR8(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 5; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 7, 0, o);
}
HRES API VarDateFromCy(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 6; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 7, 0, o);
}
HRES API VarDateFromStr(LPSTR v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 8; t.hi = 0;
    t.lo = (DWORD)v; (void)fl;
    return vfrom(&t, 7, lc, o);
}
HRES API VarDateFromDisp(PUNK v, DWORD lc, void FAR *o)
{
    VAR t;
    t.vt = 9; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 7, lc, o);
}
HRES API VarDateFromBool(short v, void FAR *o)
{
    VAR t;
    t.vt = 11; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 7, 0, o);
}
HRES API VarCyFromI2(short v, void FAR *o)
{
    VAR t;
    t.vt = 2; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 6, 0, o);
}
HRES API VarCyFromI4(long v, void FAR *o)
{
    VAR t;
    t.vt = 3; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 6, 0, o);
}
HRES API VarCyFromR4(DWORD v, void FAR *o)
{
    VAR t;
    t.vt = 4; t.hi = 0;
    t.lo = v;
    return vfrom(&t, 6, 0, o);
}
HRES API VarCyFromR8(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 5; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 6, 0, o);
}
HRES API VarCyFromDate(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 7; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 6, 0, o);
}
HRES API VarCyFromStr(LPSTR v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 8; t.hi = 0;
    t.lo = (DWORD)v; (void)fl;
    return vfrom(&t, 6, lc, o);
}
HRES API VarCyFromDisp(PUNK v, DWORD lc, void FAR *o)
{
    VAR t;
    t.vt = 9; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 6, lc, o);
}
HRES API VarCyFromBool(short v, void FAR *o)
{
    VAR t;
    t.vt = 11; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 6, 0, o);
}
HRES API VarBstrFromI2(short v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 2; t.hi = 0;
    t.lo = (DWORD)(long)v; (void)fl;
    return vfrom(&t, 8, lc, o);
}
HRES API VarBstrFromI4(long v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 3; t.hi = 0;
    t.lo = (DWORD)v; (void)fl;
    return vfrom(&t, 8, lc, o);
}
HRES API VarBstrFromR4(DWORD v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 4; t.hi = 0;
    t.lo = v; (void)fl;
    return vfrom(&t, 8, lc, o);
}
HRES API VarBstrFromR8(DWORD hi, DWORD lo, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 5; t.hi = 0;
    t.lo = lo; t.hi = hi; (void)fl;
    return vfrom(&t, 8, lc, o);
}
HRES API VarBstrFromCy(DWORD hi, DWORD lo, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 6; t.hi = 0;
    t.lo = lo; t.hi = hi; (void)fl;
    return vfrom(&t, 8, lc, o);
}
HRES API VarBstrFromDate(DWORD hi, DWORD lo, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 7; t.hi = 0;
    t.lo = lo; t.hi = hi; (void)fl;
    return vfrom(&t, 8, lc, o);
}
HRES API VarBstrFromDisp(PUNK v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 9; t.hi = 0;
    t.lo = (DWORD)v; (void)fl;
    return vfrom(&t, 8, lc, o);
}
HRES API VarBstrFromBool(short v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 11; t.hi = 0;
    t.lo = (DWORD)(long)v; (void)fl;
    return vfrom(&t, 8, lc, o);
}
HRES API VarBoolFromI2(short v, void FAR *o)
{
    VAR t;
    t.vt = 2; t.hi = 0;
    t.lo = (DWORD)(long)v;
    return vfrom(&t, 11, 0, o);
}
HRES API VarBoolFromI4(long v, void FAR *o)
{
    VAR t;
    t.vt = 3; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 11, 0, o);
}
HRES API VarBoolFromR4(DWORD v, void FAR *o)
{
    VAR t;
    t.vt = 4; t.hi = 0;
    t.lo = v;
    return vfrom(&t, 11, 0, o);
}
HRES API VarBoolFromR8(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 5; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 11, 0, o);
}
HRES API VarBoolFromDate(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 7; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 11, 0, o);
}
HRES API VarBoolFromCy(DWORD hi, DWORD lo, void FAR *o)
{
    VAR t;
    t.vt = 6; t.hi = 0;
    t.lo = lo; t.hi = hi;
    return vfrom(&t, 11, 0, o);
}
HRES API VarBoolFromStr(LPSTR v, DWORD lc, DWORD fl, void FAR *o)
{
    VAR t;
    t.vt = 8; t.hi = 0;
    t.lo = (DWORD)v; (void)fl;
    return vfrom(&t, 11, lc, o);
}
HRES API VarBoolFromDisp(PUNK v, DWORD lc, void FAR *o)
{
    VAR t;
    t.vt = 9; t.hi = 0;
    t.lo = (DWORD)v;
    return vfrom(&t, 11, lc, o);
}
