/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - Universal Thunk, 16-Bit-Seite (win32/k32ut.c). Die 16-Bit-DLL
 * des Programms arbeitet auf Kopien: Selektoren auf das Fenster verweigert
 * der Kernel (docs/WIN32S.md). Zurueck geht nur, was sich geaendert hat -
 * ein Rueckruf in das Programm kann nebenbei andere Teile desselben Blocks
 * schreiben.
 */
#include "w32.h"

WORD  API LoadLibrary(LPCSTR name);
void  API FreeLibrary(WORD h);
DWORD API GetProcAddress(WORD h, LPCSTR name);

struct utc {                            /* ein laufender Aufruf           */
    WORD prev;
    struct w32ut a;
    WORD d[W32UT_NREG], s[W32UT_NREG];  /* Kopie, Stand davor             */
    DWORD fp[W32UT_NVAR], fl[W32UT_NVAR];       /* Zeiger 16 / 32 Bit     */
};
#define CTX(s) ((struct utc FAR *)MKFP(s, 0))

/* Adresse im Fenster -> Zeiger in die Kopien, 0 */
static DWORD fp_of(struct utc FAR *c, DWORD off)
{
    WORD i;
    for (i = 0; i < (WORD)c->a.nreg; i++)
        if (off >= c->a.r[i].off && off - c->a.r[i].off < c->a.r[i].len)
            return MAKELONG(LOWORD(off - c->a.r[i].off), c->d[i]);
    return 0;
}
/* aus dem Fenster holen, dann die Zeiger der Liste umsetzen */
static void ut_in(struct utc FAR *c)
{
    WORD i;
    DWORD FAR *v;
    for (i = 0; i < (WORD)c->a.nreg; i++) {
        GET(c->a.r[i].off, MKFP(c->s[i], 0), (WORD)c->a.r[i].len);
        fmemcpy(MKFP(c->d[i], 0), MKFP(c->s[i], 0), (WORD)c->a.r[i].len);
    }
    for (i = 0; i < (WORD)c->a.nvar; i++)
        if ((v = (DWORD FAR *)fp_of(c, c->a.var[i])) != 0) {
            c->fl[i] = *v;
            *v = c->fp[i] = fp_of(c, *v);
        }
}
static void ut_out(struct utc FAR *c)
{
    WORD i, k, n, o;
    BYTE FAR *d, FAR *s;
    DWORD FAR *v;
    for (i = 0; i < (WORD)c->a.nvar; i++)
        if ((v = (DWORD FAR *)fp_of(c, c->a.var[i])) != 0 && *v == c->fp[i])
            *v = c->fl[i];
    for (i = 0; i < (WORD)c->a.nreg; i++) {
        d = MKFP(c->d[i], 0);
        s = MKFP(c->s[i], 0);
        n = (WORD)c->a.r[i].len;
        for (k = 0; k < n; k++) {
            while (k + 1 < n && *(WORD FAR *)(d + k) == *(WORD FAR *)(s + k))
                k += 2;
            if (k >= n || d[k] == s[k])
                continue;
            for (o = k; k < n && d[k] != s[k]; k++)
                ;
            PUT(c->a.r[i].off + o, d + o, k - o);
        }
    }
}
static void ut_free(WORD g)
{
    struct utc FAR *c = CTX(g);
    WORD i;
    for (i = 0; i < W32UT_NREG; i++) {
        if (c->d[i]) seg_del(c->d[i]);
        if (c->s[i]) seg_del(c->s[i]);
    }
    seg_del(g);
}
static WORD ut_new(DWORD u)
{
    WORD g = seg_new(sizeof(struct utc)), i;
    struct utc FAR *c;
    if (!g)
        return 0;
    c = CTX(g);
    fmemset(c, 0, sizeof(*c));
    GET(u, &c->a, sizeof(c->a));
    for (i = 0; i < (WORD)c->a.nreg; i++)
        if (!(c->d[i] = seg_new((WORD)c->a.r[i].len)) || !(c->s[i] = seg_new((WORD)c->a.r[i].len))) {
            ut_free(g);
            return 0;
        }
    return g;
}
/* fn(a, b) der DLL mit den Kopien rufen */
static DWORD ut_run(WORD g, DWORD fn, DWORD a, DWORD b)
{
    struct utc FAR *c = CTX(g);
    WORD w[4];
    DWORD r;
    ut_in(c);
    c->prev = ENV->utc;
    ENV->utc = g;
    w[0] = HIWORD(a); w[1] = LOWORD(a);
    w[2] = HIWORD(b); w[3] = LOWORD(b);
    r = w32_pcall((void FAR *)fn, w, 4);
    ENV->utc = c->prev;
    ut_out(c);
    ut_free(g);
    return r;
}

DWORD __far __cdecl w32_UtReg(DWORD u)
{
    WORD g = ut_new(u), lib;
    struct utc FAR *c;
    DWORD init = 0, fn, a[2], b;
    char s[260];
    if (!g)
        return 0;
    c = CTX(g);
    lib = LoadLibrary(w32_text(c->a.dll, s, sizeof(s)));
    if (lib < 32) {
        glogfs("W32: UTRegister, nicht geladen: ", s);
        ut_free(g);
        return 0;
    }
    fn = GetProcAddress(lib, w32_text(c->a.proc, s, sizeof(s)));
    if (fn && c->a.init)
        init = GetProcAddress(lib, w32_text(c->a.init, s, sizeof(s)));
    if (!fn || (c->a.init && !init)) {
        glogfs("W32: UTRegister, Funktion fehlt: ", s);
        FreeLibrary(lib);
        ut_free(g);
        return 0;
    }
    a[0] = lib;
    a[1] = fn;
    b = fp_of(c, c->a.buf);
    fn = w32_mkproc(c->a.cb, P_UT);
    if (!init)
        ut_free(g);
    else if (!ut_run(g, init, fn, b)) { /* UTInit sagt nein               */
        FreeLibrary(lib);
        return 0;
    }
    PUT(u, a, 8);                       /* lib, fn                        */
    return 1;
}
DWORD __far __cdecl w32_UtCall(DWORD u)
{
    WORD g = ut_new(u);
    struct utc FAR *c;
    if (!g)
        return 0;
    c = CTX(g);
    return ut_run(g, c->a.fn, fp_of(c, c->a.buf), c->a.user);
}
DWORD __far __cdecl w32_UtFree(DWORD lib)
{
    FreeLibrary(LOWORD(lib));
    return 1;
}

/* ---- Rueckruf der DLL ins Programm ------------------------------------------- */
extern WORD lsl_(WORD sel);
#pragma aux lsl_ = "lsl ax, ax" __parm [__ax] __value [__ax];
struct frm { DWORD p, flat; WORD n; };  /* Speicher der DLL, Kopie im Fenster */
#define NFRM 4
static DWORD flat_of(struct utc FAR *c, DWORD p, struct frm FAR *f, WORD FAR *nf)
{
    WORD i, n;
    if (!SELOF(p))
        return p;
    if (SELOF(p) == SELOF(ENV))
        return ENV->flat + OFFOF(p);
    if (c)
        for (i = 0; i < (WORD)c->a.nreg; i++)
            if (c->d[i] == SELOF(p))
                return c->a.r[i].off + OFFOF(p);
    for (i = 0; i < *nf; i++)
        if (SELOF(f[i].p) == SELOF(p) && OFFOF(p) >= OFFOF(f[i].p) && OFFOF(p) - OFFOF(f[i].p) < f[i].n)
            return f[i].flat + (OFFOF(p) - OFFOF(f[i].p));
    if (i == NFRM)
        return 0;
    n = lsl_(SELOF(p)) - OFFOF(p);
    n = n >= 0x3FFF ? 0x4000 : n + 1;
    f[i].p = p;
    f[i].n = n;
    if ((f[i].flat = w32_xfer((void FAR *)p, n)) != 0)
        ++*nf;
    return f[i].flat;
}
DWORD __far __pascal __loadds W32_UP(DWORD buf, DWORD user, DWORD list, DWORD proc)
{
    struct utc FAR *c = ENV->utc ? CTX(ENV->utc) : 0;
    struct frm f[NFRM];
    DWORD a[2], old[W32UT_NVAR], neu[W32UT_NVAR], r;
    DWORD FAR * FAR *l = (DWORD FAR * FAR *)list;
    WORD nf = 0, n = 0, i, xf = ENV->xf, utc = ENV->utc;
    if (l)
        for (; n < W32UT_NVAR && l[n]; n++) {
            old[n] = *l[n];
            *l[n] = neu[n] = flat_of(c, *l[n], f, &nf);
        }
    a[0] = flat_of(c, buf, f, &nf);
    a[1] = user;
    if (c)
        ut_out(c);
    r = w32_call(proc, 2, a);
    ENV->utc = utc;                     /* eine Ausnahme dazwischen       */
    if (c)
        ut_in(c);
    for (i = 0; i < nf; i++)
        GET(f[i].flat, (void FAR *)f[i].p, f[i].n);
    while (n--)
        if (*l[n] == neu[n])
            *l[n] = old[n];
    ENV->xf = xf;
    return r;
}
