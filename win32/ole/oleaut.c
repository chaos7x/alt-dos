/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OLEAUT32.DLL fuer Win32s auf AT-DOS 6.8 (docs/WIN32S.md "Stand W4"):
 * BSTR und die Grundlagen von VARIANT. Eigener Code nach der
 * veroeffentlichten Schnittstelle (oleauto.h), feste Ordinalzahlen, weil
 * Programme darueber binden. IDispatch, SAFEARRAY und Typbibliotheken
 * fehlen.
 */
#include "ole.h"

#define DISP_BADVAR 0x80020008L
#define VT_BSTR_    8
#define VT_DISP_    9
#define VT_UNK_     13
#define VT_ARRAY_   0x2000
#define VT_BYREF_   0x4000

typedef struct { u16 vt, r1, r2, r3; union { u32 l[2]; void *p; } u; } VAR;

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
    if (v->vt & VT_ARRAY_ && !(v->vt & VT_BYREF_))
        return DISP_BADVAR;
    if (v->vt == VT_BSTR_)
        SysFreeString(v->u.p);
    else if ((v->vt == VT_DISP_ || v->vt == VT_UNK_) && v->u.p)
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
    if (s->vt & VT_ARRAY_ && !(s->vt & VT_BYREF_))
        return DISP_BADVAR;
    t = *s;
    if (s->vt == VT_BSTR_ && s->u.p) {
        if ((t.u.p = mk(s->u.p, SysStringByteLen(s->u.p))) == 0)
            return E_OUTOFMEMORY;
    } else if ((s->vt == VT_DISP_ || s->vt == VT_UNK_) && s->u.p)
        ADDREF(s->u.p);
    if ((r = VariantClear(d)) < 0) {
        VariantClear(&t);
        return r;
    }
    *d = t;
    return S_OK;
}
/* Umwandeln nur in dieselbe Art, Typbibliotheken gibt es nicht */
OL_(12) OL HRESULT WINAPI VariantChangeType(VAR *d, const VAR *s, u16 fl, u16 vt)
{
    (void)fl;
    if (!d || !s)
        return E_INVALIDARG;
    return s->vt == vt ? VariantCopy(d, s) : 0x80020005L;       /* DISP_E_TYPEMISMATCH */
}
OL_(161) OL HRESULT WINAPI LoadTypeLib(const WCHAR *f, void **pv)
{
    (void)f;
    if (pv)
        *pv = 0;
    return 0x80029C4AL;                 /* TYPE_E_CANTLOADLIBRARY         */
}
OL_(170) OL u32 WINAPI OaBuildVersion(void) { return 10UL << 16 | 2134; }

BOOL WINAPI OaMain(HINSTANCE h, DWORD why, void *res)
{
    (void)res;
    if (why == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(h);
    return TRUE;
}
