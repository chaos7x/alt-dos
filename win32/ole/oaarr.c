/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OLEAUT32.DLL: SAFEARRAY, Hilfen fuer IDispatch, laufende Objekte und
 * Fehlerbeschreibungen (docs/WIN32S.md "Stand C1"). Laufende Objekte und
 * Fehler gelten nur in diesem Programm. Eigener Code nach der
 * veroeffentlichten Schnittstelle (oleauto.h, oaidl.h).
 */
#include "ole.h"
#include "oa.h"

#define F_AUTO      1
#define F_STATIC    2
#define F_EMBEDDED  4
#define F_FIXED     0x10
#define F_VARTYPE   0x80
#define F_BSTR      0x100
#define F_UNK       0x200
#define F_DISP      0x400
#define F_VAR       0x800

/* Groesse eines Werts; 0 = keine Art fuer einen einzelnen Wert */
u32 vt_size(u16 vt)
{
    switch (vt) {
    case T_I1: case T_UI1:
        return 1;
    case T_I2: case T_BOOL: case T_UI2:
        return 2;
    case T_R8: case T_CY: case T_DATE:
        return 8;
    case T_VAR:
        return 16;
    case T_I4: case T_R4: case T_BSTR: case T_DISP: case T_UNK: case T_ERROR: case T_UI4: case T_INT: case T_UINT:
        return 4;
    }
    return 0;
}
static void *mem(u32 n) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n ? n : 1); }

/* ---- Felder: vor dem Kopf 16 Byte, die letzten vier halten die Art ---------------- */
static u32 cells(const SA *a)
{
    u32 n = 1, i;
    for (i = 0; i < a->dims; i++) {
        if (a->b[i].n && n > 0x7FFFFFFFUL / a->b[i].n)
            return 0xFFFFFFFFUL;
        n *= a->b[i].n;
    }
    return n;
}
OL_(36) OL HRESULT WINAPI SafeArrayAllocDescriptor(UINT dims, SA **o)
{
    u8 *p;
    if (!dims || dims > 65535U || !o)
        return E_INVALIDARG;
    if ((p = mem(16 + sizeof(SA) + (dims - 1) * sizeof(SAB))) == 0)
        return E_OUTOFMEMORY;
    *o = (SA *)(p + 16);
    (*o)->dims = (u16)dims;
    return S_OK;
}
OL_(37) OL HRESULT WINAPI SafeArrayAllocData(SA *a)
{
    u32 n;
    if (!a)
        return E_INVALIDARG;
    n = cells(a);
    if (a->size && n > 0x7FFFFFF0UL / a->size)
        return E_OUTOFMEMORY;
    return (a->data = mem(n * a->size)) != 0 ? S_OK : E_OUTOFMEMORY;
}
OL_(41) OL HRESULT WINAPI SafeArrayAllocDescriptorEx(u16 vt, UINT dims, SA **o)
{
    HRESULT r = SafeArrayAllocDescriptor(dims, o);
    if (r >= 0) {
        (*o)->size = vt_size(vt);
        (*o)->feat = F_VARTYPE | (vt == T_BSTR ? F_BSTR : vt == T_UNK ? F_UNK : vt == T_DISP ? F_DISP : vt == T_VAR ? F_VAR : 0);
        ((u32 *)*o)[-1] = vt;
    }
    return r;
}
OL_(15) OL SA * WINAPI SafeArrayCreate(u16 vt, UINT dims, const SAB *b)
{
    SA *a;
    u32 i;
    if (!b || !vt_size(vt) || SafeArrayAllocDescriptorEx(vt, dims, &a) < 0)
        return 0;
    for (i = 0; i < dims; i++)
        a->b[i] = b[dims - 1 - i];      /* gespeichert von hinten         */
    if (SafeArrayAllocData(a) < 0) {
        HeapFree(GetProcessHeap(), 0, (u8 *)a - 16);
        return 0;
    }
    return a;
}
static void drop(SA *a, u32 from, u32 n)        /* Elemente freigeben     */
{
    u8 *p = (u8 *)a->data + from * a->size;
    if (!(a->feat & (F_BSTR | F_UNK | F_DISP | F_VAR)))
        return;
    for (; n--; p += a->size)
        if (a->feat & F_BSTR)
            SysFreeString(*(WCHAR **)p);
        else if (a->feat & F_VAR)
            VariantClear((VAR *)p);
        else if (*(void **)p)
            RELEASE(*(void **)p);
}
static HRESULT dup(const SA *a, void *d, const void *s) /* ein Element    */
{
    if (a->feat & F_VAR) {
        ((VAR *)d)->vt = 0;
        return VariantCopy(d, s);
    }
    cpy(d, s, a->size);
    if (a->feat & F_BSTR) {
        if (*(void **)s && !(*(WCHAR **)d = SysAllocStringByteLen(*(char **)s, SysStringByteLen(*(WCHAR **)s))))
            return E_OUTOFMEMORY;
    } else if (a->feat & (F_UNK | F_DISP) && *(void **)s)
        ADDREF(*(void **)s);
    return S_OK;
}
OL_(39) OL HRESULT WINAPI SafeArrayDestroyData(SA *a)
{
    if (!a)
        return E_INVALIDARG;
    if (a->locks)
        return LOCKED;
    if (a->data) {
        u32 n = cells(a);
        drop(a, 0, n);
        if (a->feat & F_STATIC) {
            u8 *p = a->data;
            for (n *= a->size; n--; )
                *p++ = 0;
        } else {
            HeapFree(GetProcessHeap(), 0, a->data);
            a->data = 0;
        }
    }
    return S_OK;
}
OL_(38) OL HRESULT WINAPI SafeArrayDestroyDescriptor(SA *a)
{
    if (a) {
        if (a->locks)
            return LOCKED;
        if (!(a->feat & (F_AUTO | F_STATIC | F_EMBEDDED)))
            HeapFree(GetProcessHeap(), 0, (u8 *)a - 16);
    }
    return S_OK;
}
OL_(16) OL HRESULT WINAPI SafeArrayDestroy(SA *a)
{
    HRESULT r;
    if (!a)
        return S_OK;
    if ((r = SafeArrayDestroyData(a)) < 0)
        return r;
    return SafeArrayDestroyDescriptor(a);
}
OL_(17) OL UINT WINAPI SafeArrayGetDim(SA *a) { return a ? a->dims : 0; }
OL_(18) OL UINT WINAPI SafeArrayGetElemsize(SA *a) { return a ? a->size : 0; }
OL_(19) OL HRESULT WINAPI SafeArrayGetUBound(SA *a, UINT n, long *o)
{
    if (!a || !o)
        return E_INVALIDARG;
    if (!n || n > a->dims)
        return BADINDEX;
    *o = a->b[a->dims - n].lb + (long)a->b[a->dims - n].n - 1;
    return S_OK;
}
OL_(20) OL HRESULT WINAPI SafeArrayGetLBound(SA *a, UINT n, long *o)
{
    if (!a || !o)
        return E_INVALIDARG;
    if (!n || n > a->dims)
        return BADINDEX;
    *o = a->b[a->dims - n].lb;
    return S_OK;
}
OL_(21) OL HRESULT WINAPI SafeArrayLock(SA *a)
{
    if (!a)
        return E_INVALIDARG;
    a->locks++;
    return S_OK;
}
OL_(22) OL HRESULT WINAPI SafeArrayUnlock(SA *a)
{
    if (!a)
        return E_INVALIDARG;
    if (!a->locks)
        return E_UNEXPECTED;
    a->locks--;
    return S_OK;
}
OL_(23) OL HRESULT WINAPI SafeArrayAccessData(SA *a, void **o)
{
    if (!a || !o)
        return E_INVALIDARG;
    *o = a->data;
    return SafeArrayLock(a);
}
OL_(24) OL HRESULT WINAPI SafeArrayUnaccessData(SA *a) { return SafeArrayUnlock(a); }
OL_(148) OL HRESULT WINAPI SafeArrayPtrOfIndex(SA *a, long *ix, void **o)
{
    u32 k = 0, m = 1, i;
    if (!a || !ix || !o)
        return E_INVALIDARG;
    for (i = a->dims; i--; ix++) {
        if (*ix < a->b[i].lb || (u32)(*ix - a->b[i].lb) >= a->b[i].n)
            return BADINDEX;
        k += m * (u32)(*ix - a->b[i].lb);
        m *= a->b[i].n;
    }
    *o = (u8 *)a->data + k * a->size;
    return S_OK;
}
OL_(25) OL HRESULT WINAPI SafeArrayGetElement(SA *a, long *ix, void *v)
{
    void *p;
    HRESULT r;
    if (!v)
        return E_INVALIDARG;
    return (r = SafeArrayPtrOfIndex(a, ix, &p)) < 0 ? r : dup(a, v, p);
}
OL_(26) OL HRESULT WINAPI SafeArrayPutElement(SA *a, long *ix, void *v)
{
    u8 t[16];
    void *p;
    HRESULT r;
    if ((r = SafeArrayPtrOfIndex(a, ix, &p)) < 0)
        return r;
    if (!v)
        return E_INVALIDARG;
    if (!(a->feat & (F_VAR | F_BSTR | F_UNK | F_DISP))) {
        cpy(p, v, a->size);
        return S_OK;
    }
    /* Texte und Objekte kommen als Zeiger selbst, nicht als dessen Adresse */
    if ((r = dup(a, t, a->feat & F_VAR ? v : (void *)&v)) < 0)
        return r;
    drop(a, ((u8 *)p - (u8 *)a->data) / a->size, 1);
    cpy(p, t, a->size);
    return S_OK;
}
OL_(27) OL HRESULT WINAPI SafeArrayCopy(SA *a, SA **o)
{
    SA *n;
    u32 i, k;
    HRESULT r;
    if (!o)
        return E_INVALIDARG;
    *o = 0;
    if (!a)
        return S_OK;
    if ((r = SafeArrayAllocDescriptor(a->dims, &n)) < 0)
        return r;
    if (a->feat & F_VARTYPE)
        ((u32 *)n)[-1] = ((u32 *)a)[-1];
    n->feat = a->feat & ~(F_AUTO | F_STATIC | F_EMBEDDED | F_FIXED);
    n->size = a->size;
    for (i = 0; i < a->dims; i++)
        n->b[i] = a->b[i];
    if ((r = SafeArrayAllocData(n)) >= 0)
        for (i = 0, k = cells(a); i < k && r >= 0; i++)
            r = dup(a, (u8 *)n->data + i * a->size, (u8 *)a->data + i * a->size);
    if (r < 0)
        SafeArrayDestroy(n);
    else
        *o = n;
    return r;
}
/* nur die letzte Dimension (Index ganz rechts, b[0]) aendern */
OL_(40) OL HRESULT WINAPI SafeArrayRedim(SA *a, const SAB *b)
{
    u32 old, n, i;
    void *p;
    SAB s;
    if (!a || !b || a->feat & F_FIXED)
        return E_INVALIDARG;
    if (a->locks)
        return LOCKED;
    s = a->b[0];
    old = cells(a);
    a->b[0] = *b;
    n = cells(a);
    if (n == 0xFFFFFFFFUL || !(p = mem(n * a->size))) {
        a->b[0] = s;
        return E_OUTOFMEMORY;
    }
    i = n < old ? n : old;
    cpy(p, a->data, i * a->size);
    if (n < old)
        drop(a, n, old - n);
    if (!(a->feat & F_STATIC))
        HeapFree(GetProcessHeap(), 0, a->data);
    a->data = p;
    return S_OK;
}
OL_(77) OL HRESULT WINAPI SafeArrayGetVartype(SA *a, u16 *vt)
{
    if (!a || !vt)
        return E_INVALIDARG;
    if (a->feat & F_VARTYPE)
        *vt = (u16)((u32 *)a)[-1];
    else if (a->feat & (F_BSTR | F_UNK | F_DISP | F_VAR))
        *vt = a->feat & F_BSTR ? T_BSTR : a->feat & F_UNK ? T_UNK : a->feat & F_DISP ? T_DISP : T_VAR;
    else
        return E_INVALIDARG;
    return S_OK;
}

/* ---- IDispatch ------------------------------------------------------------------- */
typedef struct { VAR *arg; long *named; UINT n, nnamed; } PARMS;
typedef HRESULT (WINAPI *INVOKE)(void *, long, const void *, LCID, u16, PARMS *, VAR *, void *, UINT *);

HRESULT disp_value(void *disp, u32 lc, VAR *o)
{
    static const GID nul;
    PARMS p;
    p.arg = 0;
    p.named = 0;
    p.n = p.nnamed = 0;
    return ((INVOKE)VT(disp, 6))(disp, 0, &nul, lc, 2, &p, o, 0, 0);
}
OL_(28) OL HRESULT WINAPI DispGetParam(PARMS *p, UINT pos, u16 vt, VAR *o, UINT *bad)
{
    UINT i;
    HRESULT r;
    if (!p || !o)
        return E_INVALIDARG;
    if (pos < p->n - p->nnamed)
        pos = p->n - 1 - pos;           /* Argumente von hinten           */
    else {
        for (i = 0; i < p->nnamed && p->named[i] != (long)pos; i++)
            ;
        if (i == p->nnamed)
            return 0x80020004L;         /* DISP_E_PARAMNOTFOUND           */
        pos = i;
    }
    o->vt = 0;
    if ((r = VariantChangeTypeEx(o, &p->arg[pos], 0, 0, vt)) < 0 && bad)
        *bad = pos;
    return r;
}
OL_(29) OL HRESULT WINAPI DispGetIDsOfNames(void *ti, WCHAR **names, UINT n, long *ids)
{
    return ti ? C4(ti, 10, names, n, ids) : E_INVALIDARG;
}
OL_(30) OL HRESULT WINAPI DispInvoke(void *obj, void *ti, long id, u16 fl, PARMS *p, VAR *o, void *ex, UINT *bad)
{
    typedef HRESULT (WINAPI *TI)(void *, void *, long, u16, PARMS *, VAR *, void *, UINT *);
    return ti ? ((TI)VT(ti, 11))(ti, obj, id, fl, p, o, ex, bad) : E_INVALIDARG;
}
OL_(31) OL HRESULT WINAPI CreateDispTypeInfo(void *d, LCID lc, void **o)
{
    (void)d; (void)lc;
    if (o)
        *o = 0;
    return E_NOTIMPL;
}
OL_(32) OL HRESULT WINAPI CreateStdDispatch(void *u, void *obj, void *ti, void **o)
{
    (void)u; (void)obj; (void)ti;
    if (o)
        *o = 0;
    return E_NOTIMPL;
}

/* ---- laufende Objekte, nur in diesem Programm ----------------------------------------- */
struct act { struct act *next; u32 id; void *o; GID g; };
static struct act *act;
static u32 act_id;
OL_(33) OL HRESULT WINAPI RegisterActiveObject(void *o, const GID *g, u32 fl, u32 *id)
{
    struct act *a;
    (void)fl;
    if (!o || !g || !id)
        return E_INVALIDARG;
    if (!(a = mem(sizeof(*a))))
        return E_OUTOFMEMORY;
    a->g = *g;
    a->o = o;
    ADDREF(o);
    *id = a->id = ++act_id;
    a->next = act;
    act = a;
    return S_OK;
}
OL_(34) OL HRESULT WINAPI RevokeActiveObject(u32 id, void *res)
{
    struct act **p, *a;
    (void)res;
    for (p = &act; (a = *p) != 0; p = &a->next)
        if (a->id == id) {
            *p = a->next;
            RELEASE(a->o);
            HeapFree(GetProcessHeap(), 0, a);
            return S_OK;
        }
    return E_INVALIDARG;
}
static BOOL gleich(const GID *a, const GID *b)
{
    const u32 *p = (const u32 *)a, *q = (const u32 *)b;
    return p[0] == q[0] && p[1] == q[1] && p[2] == q[2] && p[3] == q[3];
}
OL_(35) OL HRESULT WINAPI GetActiveObject(const GID *g, void *res, void **o)
{
    struct act *a;
    (void)res;
    if (!g || !o)
        return E_INVALIDARG;
    *o = 0;
    for (a = act; a; a = a->next)
        if (gleich(&a->g, g)) {
            *o = a->o;
            ADDREF(a->o);
            return S_OK;
        }
    return 0x800401E3L;                 /* MK_E_UNAVAILABLE               */
}

/* ---- Fehlerbeschreibung: IErrorInfo und ICreateErrorInfo in einem Objekt --------------- */
struct ei { void **v1, **v2; u32 refs, ctx; GID g; WCHAR *t[3]; };   /* Quelle, Text, Hilfe */
static void *err_obj;
static const GID i_ei = { 0x1CF2B120, 0x547D, 0x101B, { 0x8E, 0x65, 0x08, 0x00, 0x2B, 0x2B, 0xD1, 0x19 } };
static const GID i_cei = { 0x22F03340, 0x547D, 0x101B, { 0x8E, 0x65, 0x08, 0x00, 0x2B, 0x2B, 0xD1, 0x19 } };
static const GID i_unk = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static HRESULT WINAPI ei_qi(struct ei *e, const GID *g, void **o)
{
    if (!o)
        return E_POINTER;
    *o = gleich(g, &i_ei) || gleich(g, &i_unk) ? (void *)&e->v1 : gleich(g, &i_cei) ? (void *)&e->v2 : 0;
    if (!*o)
        return E_NOINTERFACE;
    e->refs++;
    return S_OK;
}
static u32 WINAPI ei_add(struct ei *e) { return ++e->refs; }
static u32 WINAPI ei_rel(struct ei *e)
{
    int i;
    if (--e->refs)
        return e->refs;
    for (i = 0; i < 3; i++)
        SysFreeString(e->t[i]);
    HeapFree(GetProcessHeap(), 0, e);
    return 0;
}
static HRESULT WINAPI ei_guid(struct ei *e, GID *g) { *g = e->g; return S_OK; }
static HRESULT ei_get(WCHAR *t, WCHAR **o)
{
    if (!o)
        return E_INVALIDARG;
    *o = t ? SysAllocStringByteLen((char *)t, SysStringByteLen(t)) : 0;
    return S_OK;
}
static HRESULT WINAPI ei_src(struct ei *e, WCHAR **o) { return ei_get(e->t[0], o); }
static HRESULT WINAPI ei_desc(struct ei *e, WCHAR **o) { return ei_get(e->t[1], o); }
static HRESULT WINAPI ei_help(struct ei *e, WCHAR **o) { return ei_get(e->t[2], o); }
static HRESULT WINAPI ei_ctx(struct ei *e, u32 *o) { *o = e->ctx; return S_OK; }
#define EI(p) ((struct ei *)((u8 *)(p) - 4))    /* zweite Schnittstelle   */
static HRESULT WINAPI ce_qi(void *p, const GID *g, void **o) { return ei_qi(EI(p), g, o); }
static u32 WINAPI ce_add(void *p) { return ei_add(EI(p)); }
static u32 WINAPI ce_rel(void *p) { return ei_rel(EI(p)); }
static HRESULT WINAPI ce_guid(void *p, const GID *g) { EI(p)->g = *g; return S_OK; }
static HRESULT ce_set(WCHAR **t, const WCHAR *s)
{
    SysFreeString(*t);
    *t = s ? SysAllocStringLen(s, lstrlenW(s)) : 0;
    return S_OK;
}
static HRESULT WINAPI ce_src(void *p, const WCHAR *s) { return ce_set(&EI(p)->t[0], s); }
static HRESULT WINAPI ce_desc(void *p, const WCHAR *s) { return ce_set(&EI(p)->t[1], s); }
static HRESULT WINAPI ce_help(void *p, const WCHAR *s) { return ce_set(&EI(p)->t[2], s); }
static HRESULT WINAPI ce_ctx(void *p, u32 c) { EI(p)->ctx = c; return S_OK; }
static void *vt_ei[] = { ei_qi, ei_add, ei_rel, ei_guid, ei_src, ei_desc, ei_help, ei_ctx };
static void *vt_ce[] = { ce_qi, ce_add, ce_rel, ce_guid, ce_src, ce_desc, ce_help, ce_ctx };
OL_(202) OL HRESULT WINAPI CreateErrorInfo(void **o)
{
    struct ei *e;
    if (!o)
        return E_INVALIDARG;
    if (!(e = mem(sizeof(*e))))
        return E_OUTOFMEMORY;
    e->v1 = vt_ei;
    e->v2 = vt_ce;
    e->refs = 1;
    *o = &e->v2;
    return S_OK;
}
OL_(200) OL HRESULT WINAPI GetErrorInfo(u32 r, void **o)
{
    if (r || !o)
        return E_INVALIDARG;
    *o = err_obj;
    err_obj = 0;
    return *o ? S_OK : S_FALSE;
}
OL_(201) OL HRESULT WINAPI SetErrorInfo(u32 r, void *e)
{
    if (r)
        return E_INVALIDARG;
    if (e)
        ADDREF(e);
    if (err_obj)
        RELEASE(err_obj);
    err_obj = e;
    return S_OK;
}
