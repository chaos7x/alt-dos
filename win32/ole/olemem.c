/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OLE32.DLL - was in 32 Bit bleibt: Speicher (CoTaskMem, IMalloc), Texte und
 * GUIDs, Stroeme und ILockBytes auf HGLOBAL, STGMEDIUM (win32/ole/ole.h).
 */
#include "ole.h"

void cpy(void *d, const void *s, u32 n)
{
    u8 *a = d;
    const u8 *b = s;
    while (n--)
        *a++ = *b++;
}
void clr(void *d, u32 n)
{
    u8 *a = d;
    while (n--)
        *a++ = 0;
}
int gcmp(const void *a, const void *b)
{
    const u32 *x = a, *y = b;
    return x[0] != y[0] || x[1] != y[1] || x[2] != y[2] || x[3] != y[3];
}

/* ---- Speicher --------------------------------------------------------------- */
void *tm_alloc(u32 n) { return HeapAlloc(GetProcessHeap(), 0, n); }
void tm_free(void *p)
{
    if (p)
        HeapFree(GetProcessHeap(), 0, p);
}
OL void * WINAPI CoTaskMemAlloc(u32 n) { return tm_alloc(n); }
OL void WINAPI CoTaskMemFree(void *p) { tm_free(p); }
OL void * WINAPI CoTaskMemRealloc(void *p, u32 n)
{
    if (!p)
        return tm_alloc(n);
    if (!n) {
        tm_free(p);
        return 0;
    }
    return HeapReAlloc(GetProcessHeap(), 0, p, n);
}
WCHAR *tm_wide(const char *s)
{
    int n = lstrlenA(s) + 1;
    WCHAR *w = tm_alloc(n * 2);
    if (w)
        MultiByteToWideChar(CP_ACP, 0, s, n, w, n);
    return w;
}
char *tm_ansi(const WCHAR *s)
{
    int n = lstrlenW(s) + 1;
    char *a = tm_alloc(n * 2);
    if (a)
        WideCharToMultiByte(CP_ACP, 0, s, n, a, n * 2, 0, 0);
    return a;
}

static HRESULT WINAPI m_qi(void *o, const GID *g, void **pv)
{
    int c = iid_code(g);
    *pv = 0;
    if (c != IF_UNK && !(g->d1 == 2 && !g->d2 && g->d4[0] == 0xC0))
        return E_NOINTERFACE;
    *pv = o;
    return S_OK;
}
static u32 WINAPI m_ref(void *o) { (void)o; return 1; }
static void * WINAPI m_alloc(void *o, u32 n) { (void)o; return tm_alloc(n); }
static void * WINAPI m_real(void *o, void *p, u32 n) { (void)o; return CoTaskMemRealloc(p, n); }
static void WINAPI m_free(void *o, void *p) { (void)o; tm_free(p); }
static u32 WINAPI m_size(void *o, void *p)
{
    (void)o;
    return p ? HeapSize(GetProcessHeap(), 0, p) : 0xFFFFFFFFUL;
}
static int WINAPI m_did(void *o, void *p)
{
    (void)o;
    return !p ? -1 : HeapValidate(GetProcessHeap(), 0, p) != 0;
}
static void WINAPI m_min(void *o) { (void)o; }
static void *const m_vt[] = { m_qi, m_ref, m_ref, m_alloc, m_real, m_free, m_size, m_did, m_min };
static void *const m_obj = (void *)m_vt;
OL HRESULT WINAPI CoGetMalloc(u32 ctx, void **pp)
{
    (void)ctx;
    *pp = (void *)&m_obj;
    return S_OK;
}

/* ---- GUIDs -------------------------------------------------------------------- */
static const u8 ord[] = { 3, 2, 1, 0, 0xFF, 5, 4, 0xFF, 7, 6, 0xFF, 8, 9, 0xFF, 10, 11, 12, 13, 14, 15 };
static u32 hexc(u32 v) { return v < 10 ? '0' + v : 'A' + v - 10; }
OL int WINAPI StringFromGUID2(const GID *g, WCHAR *s, int n)
{
    u32 i;
    if (n < 39)
        return 0;
    *s++ = '{';
    for (i = 0; i < sizeof(ord); i++) {
        if (ord[i] == 0xFF) {
            *s++ = '-';
            continue;
        }
        *s++ = (WCHAR)hexc(((const u8 *)g)[ord[i]] >> 4);
        *s++ = (WCHAR)hexc(((const u8 *)g)[ord[i]] & 15);
    }
    *s++ = '}';
    *s = 0;
    return 39;
}
OL HRESULT WINAPI StringFromCLSID(const GID *g, WCHAR **ps)
{
    if (!(*ps = tm_alloc(78)))
        return E_OUTOFMEMORY;
    StringFromGUID2(g, *ps, 39);
    return S_OK;
}
OL HRESULT WINAPI StringFromIID(const GID *g, WCHAR **ps) { return StringFromCLSID(g, ps); }
static int hexv(WCHAR c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
static BOOL parse(const WCHAR *s, GID *g)
{
    u32 i;
    int a, b;
    if (*s++ != '{')
        return FALSE;
    for (i = 0; i < sizeof(ord); i++) {
        if (ord[i] == 0xFF) {
            if (*s++ != '-')
                return FALSE;
            continue;
        }
        if ((a = hexv(s[0])) < 0 || (b = hexv(s[1])) < 0)
            return FALSE;
        ((u8 *)g)[ord[i]] = (u8)(a << 4 | b);
        s += 2;
    }
    return s[0] == '}' && !s[1];
}
OL HRESULT WINAPI CLSIDFromString(const WCHAR *s, GID *g)
{
    u32 a[2];
    clr(g, 16);
    if (!s)
        return S_OK;
    if (*s == '{')
        return parse(s, g) ? S_OK : CO_E_CLASSSTRING;
    a[0] = (u32)s;
    a[1] = (u32)g;
    return ol_call(N_CLSIDFromProgID, a) < 0 ? CO_E_CLASSSTRING : S_OK;
}
OL HRESULT WINAPI IIDFromString(const WCHAR *s, GID *g)
{
    clr(g, 16);
    if (!s)
        return S_OK;
    return parse(s, g) ? S_OK : lstrlenW(s) != 38 ? E_INVALIDARG : CO_E_IIDSTRING;
}
OL BOOL WINAPI IsEqualGUID(const GID *a, const GID *b) { return !gcmp(a, b); }
/* aus Uhrzeit und Zaehlern, mit den Kennbits eines zufaelligen (Art 4) */
OL HRESULT WINAPI CoCreateGuid(GID *g)
{
    static u32 seq;
    LARGE_INTEGER q;
    SYSTEMTIME t;
    GetSystemTime(&t);
    q.QuadPart = 0;
    QueryPerformanceCounter(&q);
    seq += 0x9E3779B9UL + q.LowPart;
    g->d1 = q.LowPart ^ seq << 7;
    g->d2 = (u16)(t.wMilliseconds ^ seq);
    g->d3 = (u16)((seq >> 8 & 0xFFF) | 0x4000);
    *(u32 *)g->d4 = (t.wSecond | t.wMinute << 6 | t.wHour << 12 | t.wDay << 17 | t.wMonth << 22) ^ seq << 26;
    g->d4[0] = (u8)((g->d4[0] & 0x3F) | 0x80);
    *(u32 *)(g->d4 + 4) = GetTickCount() ^ seq;
    return S_OK;
}

/* ---- Stroeme auf HGLOBAL ---------------------------------------------------------
   Block und Laenge gemeinsam fuer alle Kopien (Clone), jede mit eigener Stelle */
struct blk { u32 refs, len; HGLOBAL h; BOOL del; };
struct stm { void *const *vt; u32 refs, pos; struct blk *b; };
static void *const s_vt[], *const l_vt[];

static struct stm *s_new(struct blk *b, BOOL lb, u32 pos)
{
    struct stm *s = tm_alloc(sizeof(*s));
    if (!s)
        return 0;
    s->vt = lb ? l_vt : s_vt;
    s->refs = 1;
    s->pos = pos;
    s->b = b;
    b->refs++;
    return s;
}
static HRESULT on_glob(HGLOBAL h, BOOL del, BOOL lb, void **pp)
{
    struct blk *b;
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    if (!(b = tm_alloc(sizeof(*b))))
        return E_OUTOFMEMORY;
    b->refs = 0;
    b->del = del;
    b->h = h ? h : GlobalAlloc(GMEM_MOVEABLE | GMEM_NODISCARD | GMEM_SHARE, 0);
    b->len = h ? GlobalSize(h) : 0;
    if (!b->h || !(*pp = s_new(b, lb, 0))) {
        tm_free(b);
        return E_OUTOFMEMORY;
    }
    return S_OK;
}
OL HRESULT WINAPI CreateStreamOnHGlobal(HGLOBAL h, BOOL del, void **pp) { return on_glob(h, del, FALSE, pp); }
OL HRESULT WINAPI CreateILockBytesOnHGlobal(HGLOBAL h, BOOL del, void **pp) { return on_glob(h, del, TRUE, pp); }
static HRESULT hg(struct stm *s, void *const *vt, HGLOBAL *h)
{
    HGLOBAL k;
    if (!s || !h || s->vt != vt)
        return E_INVALIDARG;
    /* der Vorrat (size) gehoert nicht zum Inhalt: GlobalSize gilt als Laenge */
    if (s->b->len && s->b->len < GlobalSize(s->b->h) && (k = GlobalReAlloc(s->b->h, s->b->len, GMEM_MOVEABLE)) != 0)
        s->b->h = k;
    *h = s->b->h;
    return S_OK;
}
OL HRESULT WINAPI GetHGlobalFromStream(struct stm *s, HGLOBAL *h) { return hg(s, s_vt, h); }
OL HRESULT WINAPI GetHGlobalFromILockBytes(struct stm *s, HGLOBAL *h) { return hg(s, l_vt, h); }

static HRESULT WINAPI s_qi(struct stm *s, const GID *g, void **pv)
{
    int c = iid_code(g);
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (c != IF_UNK && c != (s->vt == l_vt ? 0x0A : 0x0C))
        return E_NOINTERFACE;
    s->refs++;
    *pv = s;
    return S_OK;
}
static u32 WINAPI s_add(struct stm *s) { return ++s->refs; }
static u32 WINAPI s_rel(struct stm *s)
{
    struct blk *b = s->b;
    if (--s->refs)
        return s->refs;
    if (!--b->refs) {
        if (b->del)
            GlobalFree(b->h);
        tm_free(b);
    }
    tm_free(s);
    return 0;
}
static HRESULT size(struct blk *b, u32 n)
{
    HGLOBAL h;
    if (n && (n > GlobalSize(b->h) || !b->len)) {   /* 0 verwuerfe den Block */
        /* auf Vorrat: viele kleine Schreibzugriffe */
        if (!(h = GlobalReAlloc(b->h, n > 256 ? (n + n / 8 + 255) & ~255UL : n, GMEM_MOVEABLE)))
            return STG_E_MEDIUMFULL;
        b->h = h;
    }
    b->len = n;
    return S_OK;
}
static HRESULT rd(struct blk *b, u32 pos, void *p, u32 n, u32 *got)
{
    u8 *q;
    if (pos >= b->len)
        n = 0;
    else if (n > b->len - pos)
        n = b->len - pos;
    if (n && (q = GlobalLock(b->h)) != 0) {
        cpy(p, q + pos, n);
        GlobalUnlock(b->h);
    }
    if (got)
        *got = n;
    return S_OK;
}
static HRESULT wr(struct blk *b, u32 pos, const void *p, u32 n, u32 *got)
{
    u8 *q;
    u32 old = b->len;
    if (got)
        *got = 0;
    if (!n)
        return S_OK;
    if (pos + n > b->len && size(b, pos + n))
        return STG_E_MEDIUMFULL;
    if (!(q = GlobalLock(b->h)))
        return STG_E_MEDIUMFULL;
    if (pos > old)
        clr(q + old, pos - old);
    cpy(q + pos, p, n);
    GlobalUnlock(b->h);
    if (got)
        *got = n;
    return S_OK;
}
static HRESULT WINAPI s_read(struct stm *s, void *p, u32 n, u32 *got)
{
    u32 k;
    rd(s->b, s->pos, p, n, &k);
    s->pos += k;
    if (got)
        *got = k;
    return S_OK;
}
static HRESULT WINAPI s_write(struct stm *s, const void *p, u32 n, u32 *got)
{
    HRESULT r = wr(s->b, s->pos, p, n, got);
    if (!r)
        s->pos += n;
    return r;
}
static HRESULT WINAPI s_seek(struct stm *s, u32 lo, u32 hi, u32 org, u32 *np)
{
    u32 b = org == 0 ? 0 : org == 1 ? s->pos : s->b->len, n = b + lo;
    HRESULT r = S_OK;
    if (org > 2 || (org && hi == 0xFFFFFFFFUL && lo && n > b) || (org && !hi && n < b) || (!org && hi))
        r = STG_E_INVALIDFUNCTION;
    else
        s->pos = n;
    if (np) {
        np[0] = s->pos;
        np[1] = 0;
    }
    return r;
}
static HRESULT WINAPI s_setsize(struct stm *s, u32 lo, u32 hi)
{
    u32 old = s->b->len;
    u8 *q;
    HRESULT r;
    if (hi)
        return STG_E_MEDIUMFULL;
    if ((r = size(s->b, lo)) == S_OK && lo > old && (q = GlobalLock(s->b->h)) != 0) {
        clr(q + old, lo - old);
        GlobalUnlock(s->b->h);
    }
    return r;
}
static HRESULT WINAPI s_copyto(struct stm *s, void *dst, u32 lo, u32 hi, u32 *r1, u32 *w1)
{
    u8 b[512];
    u32 n, k, a = 0, c = 0;
    HRESULT r = S_OK;
    if (!dst)
        return STG_E_INVALIDPOINTER;
    if (hi)
        lo = 0xFFFFFFFFUL;
    while (lo) {
        s_read(s, b, lo > sizeof(b) ? sizeof(b) : lo, &n);
        if (!n)
            break;
        a += n;
        k = 0;
        if ((r = C4(dst, 4, b, n, &k)) != S_OK)
            break;
        c += k;
        lo -= n;
    }
    if (r1)
        r1[0] = a, r1[1] = 0;
    if (w1)
        w1[0] = c, w1[1] = 0;
    return r;
}
static HRESULT WINAPI s_ok1(void *s, u32 a) { (void)s; (void)a; return S_OK; }
static HRESULT WINAPI s_ok0(void *s) { (void)s; return S_OK; }
static HRESULT WINAPI s_lock(void *s, u32 a, u32 b, u32 c, u32 d, u32 e)
{
    (void)s; (void)a; (void)b; (void)c; (void)d; (void)e;
    return STG_E_INVALIDFUNCTION;
}
static HRESULT WINAPI s_stat(struct stm *s, STAT *t, u32 fl)
{
    (void)fl;
    if (!t)
        return STG_E_INVALIDPOINTER;
    clr(t, sizeof(*t));
    t->type = s->vt == l_vt ? 3 : 2;    /* STGTY_LOCKBYTES, STGTY_STREAM  */
    t->size[0] = s->b->len;
    return S_OK;
}
static HRESULT WINAPI s_clone(struct stm *s, void **pp)
{
    if (!pp)
        return E_INVALIDARG;
    return (*pp = s_new(s->b, FALSE, s->pos)) != 0 ? S_OK : E_OUTOFMEMORY;
}
static void *const s_vt[] = { s_qi, s_add, s_rel, s_read, s_write, s_seek, s_setsize, s_copyto, s_ok1, s_ok0,
                              s_lock, s_lock, s_stat, s_clone };
static HRESULT WINAPI l_read(struct stm *s, u32 lo, u32 hi, void *p, u32 n, u32 *got)
{
    return rd(s->b, hi ? 0xFFFFFFFFUL : lo, p, n, got);
}
static HRESULT WINAPI l_write(struct stm *s, u32 lo, u32 hi, const void *p, u32 n, u32 *got)
{
    return hi ? STG_E_MEDIUMFULL : wr(s->b, lo, p, n, got);
}
static void *const l_vt[] = { s_qi, s_add, s_rel, l_read, l_write, s_ok0, s_setsize, s_lock, s_lock, s_stat };

OL HRESULT WINAPI WriteClassStm(void *s, const GID *g)
{
    static const GID nul;
    return !s ? E_INVALIDARG : C4(s, 4, g ? g : &nul, 16, 0);
}
OL HRESULT WINAPI ReadClassStm(void *s, GID *g)
{
    u32 n = 0;
    HRESULT r;
    if (!g)
        return E_INVALIDARG;
    clr(g, 16);
    if (!s)
        return E_INVALIDARG;
    r = C4(s, 3, g, 16, &n);
    return r < 0 ? r : n == 16 ? S_OK : STG_E_READFAULT;
}

/* ---- Daten ------------------------------------------------------------------------ */
OL void WINAPI ReleaseStgMedium(MED *m)
{
    if (!m)
        return;
    if (m->h)
        switch (m->tymed) {
        case 1:
            if (!m->rel)
                GlobalFree((HGLOBAL)m->h);
            break;
        case 2:
            if (!m->rel) {
                char *s = tm_ansi((WCHAR *)m->h);
                if (s)
                    DeleteFileA(s);
                tm_free(s);
            }
            tm_free((void *)m->h);
            break;
        case 4: case 8:
            RELEASE((void *)m->h);
            break;
        case 16:
            if (!m->rel)
                DeleteObject((HGDIOBJ)m->h);
            break;
        case 32:
            if (!m->rel) {
                METAFILEPICT *p = GlobalLock((HGLOBAL)m->h);
                if (p && p->hMF)
                    DeleteMetaFile(p->hMF);
                GlobalUnlock((HGLOBAL)m->h);
                GlobalFree((HGLOBAL)m->h);
            }
            break;
        }
    if (m->rel)
        RELEASE(m->rel);
    clr(m, sizeof(*m));
}
static HGLOBAL dup(HGLOBAL h, UINT fl)
{
    u32 n = GlobalSize(h);
    HGLOBAL d = n ? GlobalAlloc(fl ? fl : GMEM_MOVEABLE | GMEM_SHARE, n) : 0;
    void *p = d ? GlobalLock(d) : 0;
    if (p) {
        cpy(p, GlobalLock(h), n);
        GlobalUnlock(h);
        GlobalUnlock(d);
    }
    return d;
}
OL HANDLE WINAPI OleDuplicateData(HANDLE h, u16 cf, UINT fl)
{
    if (!h)
        return 0;
    if (cf == CF_BITMAP) {
        BITMAP b;
        HDC sc, a, c;
        HBITMAP n;
        HGDIOBJ x, y;
        if (!GetObjectA(h, sizeof(b), &b))
            return 0;
        sc = GetDC(0);
        a = CreateCompatibleDC(sc);
        c = CreateCompatibleDC(sc);
        ReleaseDC(0, sc);
        n = CreateBitmap(b.bmWidth, b.bmHeight, b.bmPlanes, b.bmBitsPixel, 0);
        x = SelectObject(a, h);
        y = SelectObject(c, n);
        BitBlt(c, 0, 0, b.bmWidth, b.bmHeight, a, 0, 0, SRCCOPY);
        SelectObject(a, x);
        SelectObject(c, y);
        DeleteDC(a);
        DeleteDC(c);
        return n;
    }
    if (cf == CF_PALETTE) {
        struct { WORD v, n; PALETTEENTRY e[256]; } p;
        p.v = 0x300;
        p.n = (WORD)GetPaletteEntries(h, 0, 256, p.e);
        return p.n ? CreatePalette((LOGPALETTE *)&p) : 0;
    }
    if (cf == CF_METAFILEPICT) {
        HGLOBAL d = dup(h, fl);
        METAFILEPICT *p = d ? GlobalLock(d) : 0;
        if (p) {
            p->hMF = CopyMetaFileA(p->hMF, 0);
            GlobalUnlock(d);
        }
        return d;
    }
    return dup(h, fl);
}
