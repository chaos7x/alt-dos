/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - Funktionen, die es gleich in Win16 gibt: Argumente nach der
 * Beschreibung in gui/w32sig.h umsetzen und die Win16-Funktion rufen.
 */
#include "w32.h"

#define L(dll)
#define X(name, fn, sig) void API fn(void);
#include "w32sig.h"
#undef L
#undef X
#define L(dll) { dll, 0, 0 },
#define X(name, fn, sig) { name, fn, sig },
static const struct w32sig __far sigs[] = {
#include "w32sig.h"
    { 0, 0, 0 }
};

const struct w32sig __far *w32_sfind(LPCSTR dll, LPCSTR name)
{
    const struct w32sig __far *t = sigs;
    for (; t->name; t++)
        if (!t->fn && !fstricmp(t->name, dll)) {
            while ((++t)->fn)
                if (!fstrcmp(t->name, name))
                    return t;
            return 0;
        }
    return 0;
}

/* Nur Worte, Doppelworte und Koordinaten, dazu hinten hoechstens ein RECT
   oder POINT als Ergebnis: w32_entry ruft die Funktion selbst -> Zahl fuer
   den Stummel (w32thk.asm, Bit 13), sonst 0 */
DWORD w32_fast(const struct w32sig __far *g)
{
    static const char __far ar[] = "wlcZ", __far re[] = "lwi1";
    DWORD m = 0;
    WORD n, r, k;
    for (r = 0; re[r] != g->sig[0]; r++)
        if (r == 3)
            return 0;
    for (n = 0; g->sig[n + 1]; n++) {
        if (n == 8)
            return 0;
        if (!g->sig[n + 2] && (g->sig[n + 1] == 'R' || g->sig[n + 1] == 'P'))
            return m << 16 | 0x2400 | (g->sig[n + 1] == 'R' ? 0x800 : 0) | r << 8 | (n + 1);
        for (k = 0; ar[k] != g->sig[n + 1]; k++)
            if (k == 3)
                return 0;
        m |= (DWORD)k << (2 * n);
    }
    return m << 16 | 0x2000 | r << 8 | n;
}

/* Fehler der Registrierung: Windows 3.1 -> Win32 */
DWORD w32_regerr(long e)
{
    static const BYTE __far t[] = { 0, 0, 2, 5, 5, 5, 14, 87, 5 };
    return e == 1 ? 1009 : e > 0 && e < 9 ? t[(WORD)e] : e;
}

#define NSTR 4
#define NOUT 4
struct sigbuf {                         /* was auf dem Stapel liegt       */
    WORD  w[40];
    char  s[NSTR][200];
    short rc[NOUT][4];
    WORD  seg[NSTR + 1];
};
DWORD __far __cdecl w32_sig(const struct w32sig __far *e, DWORD a0)
{
    const DWORD FAR *a = &a0;
    const char __far *q;
    struct sigbuf b;
    struct w32env FAR *env = ENV;
    WORD n = 0, ns = 0, nr = 0, nseg = 0, i, len = 0;
    DWORD out = 0, base = env->rbase, v;
    char FAR *op = 0;
    struct { char k; DWORD off; } ro[NOUT];
    long r;
    for (q = e->sig + 1; *q; q++) {
        v = *a++;
        switch (*q) {
        case 'w':
            b.w[n++] = LOWORD(v);
            break;
        case 'c':
            b.w[n++] = w32_co(v);
            break;
        case 'n':
            b.w[n++] = len;
            break;
        case 'l':
            b.w[n++] = HIWORD(v);
            b.w[n++] = LOWORD(v);
            break;
        case 'Z':
            b.w[n++] = 0;
            b.w[n++] = 0;
            break;
        case 'X':
            break;
        case 'i':
            env->rbase = v;
            b.w[n++] = v ? wt[cur_task].hinst : 0;
            break;
        case 's': case 't': case 'b': {
            char FAR *p;
            DWORD k;
            if (*q != 'b' && v < 0x10000UL) {
                b.w[n++] = 0;
                b.w[n++] = LOWORD(v);
                len = 0;
                break;
            }
            if (*q == 's') {
                k = w32_flen(v) + 1;
                len = k > 0xFFE0UL ? 0xFFE0 : (WORD)k;
            } else {
                k = q[1] == 'n' ? *a : 128;     /* FindExecutable         */
                if (*q == 't' && k == 0xFFFFFFFFUL)
                    k = w32_flen(v);
                len = k > 0x7FFFUL ? 0x7FFF : (WORD)k;
            }
            p = 0;
            if (len <= sizeof(b.s[0]) - 1 && ns < NSTR)
                p = b.s[ns++];
            else if (nseg < NSTR && (b.seg[nseg] = seg_new(len + 1)) != 0)
                p = MKFP(b.seg[nseg++], 0);
            if (!p)
                goto fail;
            if (*q == 's')
                w32_str(env->dsel, v, p, len);
            else if (*q == 't') {
                if (len)
                    GET(v, p, len);
                p[len] = 0;
            } else {
                p[0] = 0;
                op = p;
                out = v;
            }
            b.w[n++] = SELOF(p);
            b.w[n++] = OFFOF(p);
            break; }
        case 'r': case 'R': case 'A': case 'p': case 'P': case 'I': case 'J':
            if (!v) {
                b.w[n++] = 0;
                b.w[n++] = 0;
                break;
            }
            ro[nr].k = *q;
            ro[nr].off = v;
            b.rc[nr][0] = b.rc[nr][1] = b.rc[nr][2] = b.rc[nr][3] = 0;
            if (*q == 'r' || *q == 'A')
                w32_get("cccc", b.rc[nr], v);
            else if (*q == 'p')
                w32_get("cc", b.rc[nr], v);
            b.w[n++] = SELOF((void FAR *)b.rc[nr]);
            b.w[n++] = OFFOF((void FAR *)b.rc[nr]);
            nr++;
            break;
        case 'q':
            b.w[n++] = w32_co(*a++);
            b.w[n++] = w32_co(v);
            break;
        case 'D': case 'T': case 'E': case 'G':
            v = w32_mkproc(v, *q == 'D' ? P_WND : *q == 'T' ? P_TIMER : *q == 'E' ? P_ENUM : P_DDA);
            b.w[n++] = HIWORD(v);
            b.w[n++] = LOWORD(v);
            break;
        }
    }
    r = w32_pcall((void FAR *)e->fn, b.w, n);
    if (out && op && len)
        PUT(out, op, fstrlen(op) + 1);
    for (i = 0; i < nr; i++)
        switch (ro[i].k) {
        case 'R': case 'A': w32_put("cccc", b.rc[i], ro[i].off); break;
        case 'p': case 'P': w32_put("cc", b.rc[i], ro[i].off); break;
        case 'I': w32_put("c", b.rc[i], ro[i].off); break;
        case 'J':
            if (!r)                     /* Schluessel: nur bei Erfolg     */
                PUT(ro[i].off, b.rc[i], 4);
            break;
        }
    goto done;
fail:
    glogfs("W32: zu wenig Speicher fuer ", e->name);
    r = 0;
done:
    while (nseg)
        seg_del(b.seg[--nseg]);
    env->rbase = base;
    switch (e->sig[0]) {
    case 'w': return LOWORD(r);
    case 'i': return (long)(short)LOWORD(r);
    case 'm': return LOWORD(r) == 0xFFFFU ? 0xFFFFFFFFUL : LOWORD(r);
    case '1': return 1;
    case 'e': return w32_regerr(r);
    }
    return r;
}
