/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OLEAUT32.DLL fuer Win32s auf AT-DOS 6.8 (docs/WIN32S.md "Stand W4"):
 * BSTR und die Grundlagen von VARIANT. Eigener Code nach der
 * veroeffentlichten Schnittstelle (oleauto.h), feste Ordinalzahlen, weil
 * Programme darueber binden. Umwandeln in oavar.c, SAFEARRAY und
 * IDispatch-Hilfen in oaarr.c; Typbibliotheken fehlen.
 */
#include "ole.h"

#include "oa.h"

void cpy(void *d, const void *s, u32 n)
{
    while (n--)
        ((u8 *)d)[n] = ((const u8 *)s)[n];
}
/* BSTR: 4 Byte Laenge davor, Null dahinter */
static WCHAR *mk(const void *s, u32 n)
{
    u8 *p;
    if (n > 0x7FFFFF00UL || (p = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n + 8)) == 0)
        return 0;
    *(u32 *)p = n;
    if (s)
        cpy(p + 4, s, n);
    return (WCHAR *)(p + 4);
}
OL_(4) OL WCHAR * WINAPI SysAllocStringLen(const WCHAR *s, UINT n) { return n > 0x3FFFFF00U ? 0 : mk(s, n * 2); }
OL_(2) OL WCHAR * WINAPI SysAllocString(const WCHAR *s) { return s ? mk(s, lstrlenW(s) * 2) : 0; }
OL_(150) OL WCHAR * WINAPI SysAllocStringByteLen(const char *s, UINT n) { return mk(s, n); }
OL_(6) OL void WINAPI SysFreeString(WCHAR *b)
{
    if (b)
        HeapFree(GetProcessHeap(), 0, (u8 *)b - 4);
}
OL_(149) OL UINT WINAPI SysStringByteLen(WCHAR *b) { return b ? ((u32 *)b)[-1] : 0; }
OL_(7) OL UINT WINAPI SysStringLen(WCHAR *b) { return b ? ((u32 *)b)[-1] / 2 : 0; }
OL_(5) OL int WINAPI SysReAllocStringLen(WCHAR **pb, const WCHAR *s, UINT n)
{
    WCHAR *b;
    if (!pb || (b = SysAllocStringLen(s, n)) == 0)
        return FALSE;
    SysFreeString(*pb);
    *pb = b;
    return TRUE;
}
OL_(3) OL int WINAPI SysReAllocString(WCHAR **pb, const WCHAR *s)
{
    return s ? SysReAllocStringLen(pb, s, lstrlenW(s)) : FALSE;
}

/* ---- VARIANT ------------------------------------------------------------------- */
OL_(8) OL void WINAPI VariantInit(VAR *v) { v->vt = 0; }
OL_(9) OL HRESULT WINAPI VariantClear(VAR *v)
{
    if (!v)
        return E_INVALIDARG;
    if (!(v->vt & (T_ARRAY | T_BYREF)) && v->vt && v->vt != T_NULL && !vt_size(v->vt))
        return BADTYPE;
    if (v->vt & T_ARRAY && !(v->vt & T_BYREF)) {
        HRESULT r = v->u.p ? SafeArrayDestroy(v->u.p) : S_OK;
        if (r < 0)
            return r;
    } else if (v->vt == T_BSTR)
        SysFreeString(v->u.p);
    else if ((v->vt == T_DISP || v->vt == T_UNK) && v->u.p)
        RELEASE(v->u.p);
    v->vt = 0;
    return S_OK;
}
OL_(10) OL HRESULT WINAPI VariantCopy(VAR *d, const VAR *s)
{
    VAR t;
    HRESULT r;
    if (!d || !s)
        return E_INVALIDARG;
    if (d == s)
        return S_OK;
    if (!(s->vt & (T_ARRAY | T_BYREF)) && s->vt && s->vt != T_NULL && !vt_size(s->vt))
        return BADTYPE;
    t = *s;
    if (s->vt & T_ARRAY && !(s->vt & T_BYREF)) {
        if (s->u.p && (r = SafeArrayCopy(s->u.p, (SA **)&t.u.p)) < 0)
            return r;
    } else if (s->vt == T_BSTR && s->u.p) {
        if ((t.u.p = mk(s->u.p, SysStringByteLen(s->u.p))) == 0)
            return E_OUTOFMEMORY;
    } else if ((s->vt == T_DISP || s->vt == T_UNK) && s->u.p)
        ADDREF(s->u.p);
    if ((r = VariantClear(d)) < 0) {
        VariantClear(&t);
        return r;
    }
    *d = t;
    return S_OK;
}
/* wie VariantCopy, aber BYREF wird zum Wert */
OL_(11) OL HRESULT WINAPI VariantCopyInd(VAR *d, const VAR *s)
{
    VAR t, v;
    u16 vt;
    HRESULT r;
    if (!d || !s)
        return E_INVALIDARG;
    if (!(s->vt & T_BYREF))
        return VariantCopy(d, s);
    vt = s->vt & ~T_BYREF;
    if (!s->u.p)
        return E_INVALIDARG;
    t.vt = vt;
    t.r1 = t.r2 = t.r3 = 0;
    t.u.l[0] = t.u.l[1] = 0;
    if (vt == T_VAR) {                  /* Variant hinter Variant         */
        t = *(VAR *)s->u.p;
        if (t.vt == (T_VAR | T_BYREF))
            return E_INVALIDARG;
        if (t.vt & T_BYREF) {
            v = t;
            t.vt = 0;
            if ((r = VariantCopyInd(&t, &v)) < 0)
                return r;
            if ((r = VariantClear(d)) >= 0)
                *d = t;
            return r;
        }
    } else if (vt & T_ARRAY)
        t.u.p = *(void **)s->u.p;
    else if (!vt_size(vt))
        return E_INVALIDARG;
    else
        cpy(&t.u, s->u.p, vt_size(vt));
    v.vt = 0;
    if ((r = VariantCopy(&v, &t)) >= 0 && (r = VariantClear(d)) >= 0)
        *d = v;
    return r;
}
OL_(161) OL HRESULT WINAPI LoadTypeLib(const WCHAR *f, void **pv)
{
    (void)f;
    if (pv)
        *pv = 0;
    return 0x80029C4AL;                 /* TYPE_E_CANTLOADLIBRARY         */
}
OL_(162) OL HRESULT WINAPI LoadRegTypeLib(const void *g, u16 hi, u16 lo, LCID lc, void **pv)
{
    (void)g; (void)hi; (void)lo; (void)lc;
    if (pv)
        *pv = 0;
    return 0x8002801DL;                 /* TYPE_E_LIBNOTREGISTERED        */
}
OL_(163) OL HRESULT WINAPI RegisterTypeLib(void *t, const WCHAR *f, const WCHAR *h)
{
    (void)t; (void)f; (void)h;
    return E_NOTIMPL;
}
OL_(164) OL HRESULT WINAPI QueryPathOfRegTypeLib(const void *g, u16 hi, u16 lo, LCID lc, WCHAR **p)
{
    (void)g; (void)hi; (void)lo; (void)lc; (void)p;
    return 0x8002801DL;
}
OL_(170) OL u32 WINAPI OaBuildVersion(void) { return 10UL << 16 | 2134; }

BOOL WINAPI OaMain(HINSTANCE h, DWORD why, void *res)
{
    (void)res;
    if (why == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(h);
    return TRUE;
}
