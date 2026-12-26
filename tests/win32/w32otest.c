/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s, Stufe W4 (docs/WIN32S.md): OLE32.DLL. Schreibt W32OTEST.LOG ins
 * aktuelle Verzeichnis; tests/win32/soll-o.txt ist dieselbe Datei aus
 * Wine 9.0 (vergleich.py). Zeilen mit # davor haengen vom System ab.
 * Eigene Objekte (Klassenfabrik, Daten) gehen als 32-Bit-Objekte durch
 * das OLE 2 der 16-Bit-Schicht und kommen als dieselben zurueck.
 */
#define INITGUID
#define COBJMACROS
#include <windows.h>
#include <ole2.h>

static HANDLE lf;
static HWND win;

static void put(const char *s)
{
    DWORD n;
    WriteFile(lf, s, lstrlenA(s), &n, 0);
}
static void __cdecl val(const char *f, ...)
{
    char b[900];
    va_list a;
    va_start(a, f);
    wvsprintfA(b, f, a);
    va_end(a);
    lstrcatA(b, "\r\n");
    put(b);
}
static const char *W(const WCHAR *w)            /* Unicode -> Text        */
{
    static char b[4][300];
    static int n;
    char *p = b[n = (n + 1) & 3];
    int i;
    if (!w)
        return "(null)";
    for (i = 0; w[i] && i < 299; i++)
        p[i] = w[i] < 256 ? (char)w[i] : '?';
    p[i] = 0;
    return p;
}
static const char *G(const GUID *g)
{
    WCHAR w[40];
    w[0] = 0;
    StringFromGUID2(g, w, 40);
    return W(w);
}
static int same(const void *a, const void *b, int n)
{
    const char *p = a, *q = b;
    while (n--)
        if (*p++ != *q++)
            return 0;
    return 1;
}
static void zero(void *p, int n)
{
    char *q = p;
    while (n--)
        *q++ = 0;
}

static const CLSID CL_T = { 0x7a3c1e20, 0x5b7f, 0x11d0, { 0x9a, 0x10, 0, 0xa0, 0x24, 0x31, 0x77, 0x02 } };
static const CLSID CL_X = { 0x7a3c1e21, 0x5b7f, 0x11d0, { 0x9a, 0x10, 0, 0xa0, 0x24, 0x31, 0x77, 0x02 } };

/* ---- Kennungen, Speicher ------------------------------------------------------------ */
static void guids(void)
{
    CLSID c;
    WCHAR w[40], *s = 0;
    HRESULT r;
    r = CLSIDFromString(L"{7A3C1E20-5B7F-11D0-9A10-00A024317702}", &c);
    val("guid.lesen = %08X %d", r, same(&c, &CL_T, 16));
    r = CLSIDFromString(L"{7A3C1E20-5B7F-11D0-9A10-00A02431770}", &c);
    val("guid.kurz = %08X", r);
    r = CLSIDFromString(L"GibtEsNicht.Klasse", &c);
    val("guid.unbekannt = %08X", r);
    r = IIDFromString(L"{0000010B-0000-0000-C000-000000000046}", &c);
    val("guid.iid = %08X %d", r, same(&c, &IID_IPersistFile, 16));
    r = StringFromGUID2(&CL_T, w, 40);
    val("guid.laenge = %d %s", r, W(w));
    val("guid.zu.kurz = %d", StringFromGUID2(&CL_T, w, 38));
    r = StringFromCLSID(&CL_X, &s);
    val("guid.text = %08X %s", r, W(s));
    CoTaskMemFree(s);
    s = 0;
    r = ProgIDFromCLSID(&CL_T, &s);
    val("guid.progid = %08X", r);
    r = CLSIDFromProgID(L"Gibt.EsNicht", &c);
    val("guid.von.progid = %08X", r);
    r = CoCreateGuid(&c);
    val("guid.neu = %08X %d", r, !IsEqualGUID(&c, &GUID_NULL));
}
static void memory(void)
{
    IMalloc *m = 0;
    HRESULT r = CoGetMalloc(1, &m);
    char *p;
    val("malloc.holen = %08X", r);
    if (r)
        return;
    p = IMalloc_Alloc(m, 100);
    val("malloc.groesse = %d", (int)(IMalloc_GetSize(m, p) >= 100));
    lstrcpyA(p, "Inhalt");
    p = IMalloc_Realloc(m, p, 5000);
    val("malloc.groesser = %s", p);
    val("malloc.gehoert = %d", IMalloc_DidAlloc(m, p));
    IMalloc_Free(m, p);
    p = CoTaskMemAlloc(60000);
    val("malloc.task = %d", p != 0);
    if (p) {
        p[59999] = 1;
        p = CoTaskMemRealloc(p, 70000);
        val("malloc.task.neu = %d", p != 0 && p[59999] == 1);
        CoTaskMemFree(p);
    }
    IMalloc_Release(m);
}

/* ---- Verbunddateien ------------------------------------------------------------------- */
static void listing(const char *n, IStorage *s)
{
    IEnumSTATSTG *e = 0;
    STATSTG t;
    ULONG k;
    char b[400];
    HRESULT r = IStorage_EnumElements(s, 0, 0, 0, &e);
    b[0] = 0;
    if (!r) {
        while (IEnumSTATSTG_Next(e, 1, &t, &k) == S_OK) {
            /* \1CompObj: Wine haengt den leeren Unicode-Teil an (16 Byte) */
            wsprintfA(b + lstrlenA(b), " %s:%d:%d", W(t.pwcsName + (t.pwcsName[0] < 32)), t.type,
                      t.type == STGTY_STREAM && t.pwcsName[0] >= 32 ? t.cbSize.LowPart : 0);
            CoTaskMemFree(t.pwcsName);
        }
        IEnumSTATSTG_Release(e);
    }
    val("%s = %08X%s", n, r, b);
}
static void storage(void)
{
    IStorage *s = 0, *u = 0, *v = 0;
    IStream *t = 0, *q = 0;
    HRESULT r;
    ULONG n;
    LARGE_INTEGER o;
    ULARGE_INTEGER z, y;
    STATSTG st;
    CLSID c;
    CLIPFORMAT cf = 0, own = (CLIPFORMAT)RegisterClipboardFormatA("OTEST Daten");
    WCHAR *w = 0;
    char b[64];
    static char big[5000];
    int i;

    DeleteFileA("OTEST.STG");
    r = StgCreateDocfile(L"OTEST.STG", STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, &s);
    val("stg.anlegen = %08X", r);
    if (r)
        return;
    r = IStorage_CreateStream(s, L"Zeile", STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, 0, &t);
    val("stg.strom = %08X", r);
    r = IStream_Write(t, "Hallo Welt", 10, &n);
    val("strom.schreiben = %08X %d", r, n);
    o.HighPart = 0; o.LowPart = 6;
    r = IStream_Seek(t, o, STREAM_SEEK_SET, &z);
    val("strom.stelle = %08X %d", r, z.LowPart);
    zero(b, sizeof(b));
    r = IStream_Read(t, b, 20, &n);
    val("strom.lesen = %08X %d %s", r, n, b);
    r = IStream_Read(t, b, 20, &n);
    val("strom.ende = %08X %d", r, n);
    o.HighPart = -1; o.LowPart = (DWORD)-4;
    r = IStream_Seek(t, o, STREAM_SEEK_END, &z);
    val("strom.vom.ende = %08X %d", r, z.LowPart);
    z.HighPart = 0; z.LowPart = 5;
    r = IStream_SetSize(t, z);
    zero(&st, sizeof(st));
    val("strom.kuerzen = %08X", r);
    r = IStream_Stat(t, &st, STATFLAG_DEFAULT);
    val("strom.stat = %08X %s %d %d", r, W(st.pwcsName), st.type, st.cbSize.LowPart);
    CoTaskMemFree(st.pwcsName);
    val("strom.frei = %d", IStream_Release(t));

    r = IStorage_CreateStorage(s, L"Unter", STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, 0, &u);
    val("stg.unter = %08X", r);
    r = IStorage_CreateStream(u, L"Gross", STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, 0, &t);
    for (i = 0; i < 5000; i++)
        big[i] = (char)(i * 7);
    r = IStream_Write(t, big, 5000, &n);
    val("strom.gross = %08X %d", r, n);
    IStream_Release(t);
    r = WriteClassStg(u, &CL_T);
    val("stg.klasse = %08X", r);
    r = WriteFmtUserTypeStg(u, own, L"Pruefobjekt");
    val("stg.art = %08X", r);
    r = IStorage_Commit(u, 0);
    val("stg.commit = %08X", r);
    listing("stg.liste.unter", u);
    IStorage_Release(u);
    listing("stg.liste", s);
    r = IStorage_OpenStream(s, L"Fehlt", 0, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, &t);
    val("stg.fehlt = %08X", r);
    r = IStorage_RenameElement(s, L"Zeile", L"Neu");
    val("stg.umbenennen = %08X", r);
    r = IStorage_CreateStorage(s, L"Kopie", STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, 0, &v);
    r = IStorage_OpenStorage(s, L"Unter", 0, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, 0, &u);
    val("stg.oeffnen = %08X", r);
    r = IStorage_CopyTo(u, 0, 0, 0, v);
    val("stg.kopieren = %08X", r);
    zero(&c, sizeof(c));
    r = ReadClassStg(v, &c);
    val("stg.kopie.klasse = %08X %s", r, G(&c));
    r = ReadFmtUserTypeStg(v, &cf, &w);
    val("stg.kopie.art = %08X %d %s", r, cf == own, W(w));
    CoTaskMemFree(w);
    IStorage_Release(u);
    IStorage_Release(v);
    r = IStorage_DestroyElement(s, L"Unter");
    val("stg.loeschen = %08X", r);
    listing("stg.liste.danach", s);
    IStorage_Commit(s, 0);
    val("stg.frei = %d", IStorage_Release(s));

    val("stg.datei = %08X", StgIsStorageFile(L"OTEST.STG"));
    r = StgOpenStorage(L"OTEST.STG", 0, STGM_READ | STGM_SHARE_DENY_WRITE, 0, 0, &s);
    val("stg.wieder = %08X", r);
    if (!r) {
        listing("stg.wieder.liste", s);
        r = IStorage_OpenStorage(s, L"Kopie", 0, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, 0, &u);
        r = IStorage_OpenStream(u, L"Gross", 0, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, &t);
        for (i = 0; i < 5000; i++)
            big[i] = 0;
        r = IStream_Read(t, big, 5000, &n);
        for (i = 0; i < 5000 && big[i] == (char)(i * 7); i++)
            ;
        val("stg.wieder.inhalt = %08X %d %d", r, n, i);
        /* Kopie von Strom zu Strom */
        r = CreateStreamOnHGlobal(0, TRUE, &q);
        o.HighPart = 0; o.LowPart = 100;
        IStream_Seek(t, o, STREAM_SEEK_SET, 0);
        z.HighPart = 0; z.LowPart = 1000;
        r = IStream_CopyTo(t, q, z, &y, &z);
        val("strom.copyto = %08X %d %d", r, y.LowPart, z.LowPart);
        IStream_Release(q);
        r = IStream_Write(t, "x", 1, &n);
        val("strom.nur.lesen = %08X", r);
        IStream_Release(t);
        IStorage_Release(u);
        r = IStorage_DestroyElement(s, L"Neu");
        val("stg.nur.lesen = %08X", r);
        IStorage_Release(s);
    }
    r = StgOpenStorage(L"GIBTSN.STG", 0, STGM_READ | STGM_SHARE_DENY_WRITE, 0, 0, &s);
    val("stg.keine.datei = %08X", r);

    /* mit Ruecknahme (STGM_TRANSACTED) */
    r = StgOpenStorage(L"OTEST.STG", 0, STGM_TRANSACTED | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, 0, &s);
    val("stg.trans = %08X", r);
    if (!r) {
        r = IStorage_DestroyElement(s, L"Neu");
        listing("stg.trans.vorher", s);
        r = IStorage_Revert(s);
        val("stg.trans.zurueck = %08X", r);
        listing("stg.trans.nachher", s);
        IStorage_Release(s);
    }
    DeleteFileA("OTEST.STG");
}
static void global_stream(void)
{
    IStream *t = 0;
    ILockBytes *l = 0;
    IStorage *s = 0;
    HGLOBAL h = 0, h2 = 0;
    ULONG n;
    ULARGE_INTEGER z;
    LARGE_INTEGER o;
    char b[20];
    HRESULT r;
    h = GlobalAlloc(GMEM_MOVEABLE, 0);
    r = CreateStreamOnHGlobal(h, FALSE, &t);
    val("global.strom = %08X", r);
    r = IStream_Write(t, "abcdef", 6, &n);
    r = GetHGlobalFromStream(t, &h2);
    val("global.griff = %08X %d", r, h2 == h);
    o.HighPart = 0; o.LowPart = 2;
    IStream_Seek(t, o, STREAM_SEEK_SET, &z);
    zero(b, sizeof(b));
    IStream_Read(t, b, 3, &n);
    val("global.lesen = %d %s", n, b);
    val("global.frei = %d", IStream_Release(t));
    if (GlobalLock(h)) {
        val("global.block = %d", same(GlobalLock(h), "abcdef", 6));
        GlobalUnlock(h);
    }
    r = CreateILockBytesOnHGlobal(0, TRUE, &l);
    val("lock.anlegen = %08X", r);
    r = StgCreateDocfileOnILockBytes(l, STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, &s);
    val("lock.stg = %08X", r);
    if (!r) {
        r = IStorage_CreateStream(s, L"A", STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, 0, &t);
        IStream_Write(t, "12345", 5, &n);
        IStream_Release(t);
        IStorage_Commit(s, 0);
        listing("lock.liste", s);
        IStorage_Release(s);
        val("lock.ist = %08X", StgIsStorageILockBytes(l));
    }
    ILockBytes_Release(l);
}

/* ---- Moniker -------------------------------------------------------------------------- */
static void name(const char *n, IMoniker *m, IBindCtx *bc)
{
    WCHAR *w = 0;
    DWORD k = 99;
    HRESULT r = IMoniker_GetDisplayName(m, bc, 0, &w);
    IMoniker_IsSystemMoniker(m, &k);
    val("%s = %08X %s art %d", n, r, W(w), k);
    CoTaskMemFree(w);
}
static void monikers(void)
{
    IMoniker *f = 0, *i = 0, *c = 0, *a = 0, *x = 0, *g = 0;
    IBindCtx *bc = 0;
    IRunningObjectTable *rot = 0;
    IUnknown *u = 0;
    IStream *t = 0;
    DWORD reg = 0;
    HRESULT r;
    BIND_OPTS bo;
    r = CreateBindCtx(0, &bc);
    val("mon.bindctx = %08X", r);
    bo.cbStruct = sizeof(bo);
    r = IBindCtx_GetBindOptions(bc, &bo);
    val("mon.optionen = %08X %d %d %d", r, bo.grfFlags, bo.grfMode, bo.dwTickCountDeadline);
    r = CreateFileMoniker(L"C:\\TEXTE\\BRIEF.DOC", &f);
    val("mon.datei = %08X", r);
    name("mon.datei.name", f, bc);
    r = CreateItemMoniker(L"!", L"Tabelle1", &i);
    name("mon.teil.name", i, bc);
    r = IMoniker_ComposeWith(f, i, FALSE, &c);
    val("mon.zusammen = %08X", r);
    name("mon.zusammen.name", c, bc);
    CreateFileMoniker(L"C:\\TEXTE\\BRIEF.DOC", &g);
    val("mon.gleich = %08X %08X", IMoniker_IsEqual(f, g), IMoniker_IsEqual(f, i));
    r = CreateAntiMoniker(&a);
    name("mon.anti", a, bc);
    r = IMoniker_ComposeWith(c, a, FALSE, &x);
    name("mon.ohne.teil", x, bc);
    IMoniker_Release(x);
    r = GetRunningObjectTable(0, &rot);
    val("rot.holen = %08X", r);
    r = IMoniker_IsRunning(f, bc, 0, 0);
    val("rot.vorher = %08X", r);
    CreateStreamOnHGlobal(0, TRUE, &t);
    r = IRunningObjectTable_Register(rot, 0, (IUnknown *)t, f, &reg);
    val("rot.eintragen = %08X %d", r, reg != 0);
    val("rot.laeuft = %08X", IRunningObjectTable_IsRunning(rot, g));
    r = IRunningObjectTable_GetObject(rot, g, &u);
    val("rot.objekt = %08X %d", r, u != 0);
    if (u)
        IUnknown_Release(u);
    val("rot.austragen = %08X", IRunningObjectTable_Revoke(rot, reg));
    val("rot.danach = %08X", IRunningObjectTable_IsRunning(rot, g));
    IRunningObjectTable_Release(rot);
    IStream_Release(t);
    IMoniker_Release(a);
    IMoniker_Release(g);
    IMoniker_Release(c);
    IMoniker_Release(i);
    val("mon.frei = %d", IMoniker_Release(f));
    val("bindctx.frei = %d", IBindCtx_Release(bc));
}

/* ---- eigene Klasse: Fabrik und Datenobjekt -------------------------------------------- */
struct dob { IDataObjectVtbl *vt; LONG refs; int gets, mf; };
static int alive;

static HRESULT STDMETHODCALLTYPE d_qi(IDataObject *t, REFIID r, void **pv)
{
    if (IsEqualGUID(r, &IID_IUnknown) || IsEqualGUID(r, &IID_IDataObject)) {
        *pv = t;
        ((struct dob *)t)->refs++;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE d_add(IDataObject *t) { return ++((struct dob *)t)->refs; }
static ULONG STDMETHODCALLTYPE d_rel(IDataObject *t)
{
    LONG n = --((struct dob *)t)->refs;
    if (!n) {
        alive--;
        HeapFree(GetProcessHeap(), 0, t);
    }
    return n;
}
static HRESULT STDMETHODCALLTYPE d_get(IDataObject *t, FORMATETC *f, STGMEDIUM *m)
{
    static const char s[] = "Text aus dem Objekt";
    ((struct dob *)t)->gets++;
    m->pUnkForRelease = 0;
    if (f->cfFormat == CF_TEXT && (f->tymed & TYMED_HGLOBAL)) {
        m->tymed = TYMED_HGLOBAL;
        m->hGlobal = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, sizeof(s));
        lstrcpyA(GlobalLock(m->hGlobal), s);
        GlobalUnlock(m->hGlobal);
        return S_OK;
    }
    if (f->cfFormat == CF_METAFILEPICT && (f->tymed & TYMED_MFPICT)) {
        METAFILEPICT *p;
        HDC h = CreateMetaFileA(0);
        Rectangle(h, 1, 2, 30, 40);
        m->tymed = TYMED_MFPICT;
        m->hGlobal = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, sizeof(METAFILEPICT));
        p = GlobalLock(m->hGlobal);
        p->mm = MM_ANISOTROPIC;
        p->xExt = 1000;
        p->yExt = 500;
        p->hMF = CloseMetaFile(h);
        GlobalUnlock(m->hGlobal);
        return S_OK;
    }
    return DV_E_FORMATETC;
}
static HRESULT STDMETHODCALLTYPE d_here(IDataObject *t, FORMATETC *f, STGMEDIUM *m)
{
    (void)t; (void)f; (void)m;
    return E_NOTIMPL;
}
static HRESULT STDMETHODCALLTYPE d_query(IDataObject *t, FORMATETC *f)
{
    (void)t;
    return f->cfFormat == CF_TEXT || f->cfFormat == CF_METAFILEPICT ? S_OK : DV_E_FORMATETC;
}
static HRESULT STDMETHODCALLTYPE d_canon(IDataObject *t, FORMATETC *f, FORMATETC *g)
{
    (void)t; (void)f;
    g->ptd = 0;
    return DATA_S_SAMEFORMATETC;
}
static HRESULT STDMETHODCALLTYPE d_set(IDataObject *t, FORMATETC *f, STGMEDIUM *m, BOOL rel)
{
    (void)t; (void)f; (void)m; (void)rel;
    return E_NOTIMPL;
}
struct fen { IEnumFORMATETCVtbl *vt; LONG refs; ULONG at; };
static HRESULT STDMETHODCALLTYPE e_qi(IEnumFORMATETC *t, REFIID r, void **pv)
{
    if (IsEqualGUID(r, &IID_IUnknown) || IsEqualGUID(r, &IID_IEnumFORMATETC)) {
        *pv = t;
        ((struct fen *)t)->refs++;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE e_add(IEnumFORMATETC *t) { return ++((struct fen *)t)->refs; }
static ULONG STDMETHODCALLTYPE e_rel(IEnumFORMATETC *t)
{
    LONG n = --((struct fen *)t)->refs;
    if (!n) {
        alive--;
        HeapFree(GetProcessHeap(), 0, t);
    }
    return n;
}
static HRESULT STDMETHODCALLTYPE e_next(IEnumFORMATETC *t, ULONG n, FORMATETC *f, ULONG *got)
{
    struct fen *e = (struct fen *)t;
    ULONG k = 0;
    for (; k < n && e->at < 2; k++, e->at++, f++) {
        f->cfFormat = e->at ? CF_METAFILEPICT : CF_TEXT;
        f->ptd = 0;
        f->dwAspect = DVASPECT_CONTENT;
        f->lindex = -1;
        f->tymed = e->at ? TYMED_MFPICT : TYMED_HGLOBAL;
    }
    if (got)
        *got = k;
    return k == n ? S_OK : S_FALSE;
}
static HRESULT STDMETHODCALLTYPE e_skip(IEnumFORMATETC *t, ULONG n)
{
    ((struct fen *)t)->at += n;
    return ((struct fen *)t)->at > 2 ? S_FALSE : S_OK;
}
static HRESULT STDMETHODCALLTYPE e_reset(IEnumFORMATETC *t)
{
    ((struct fen *)t)->at = 0;
    return S_OK;
}
static IEnumFORMATETC *fen_new(ULONG at);
static HRESULT STDMETHODCALLTYPE e_clone(IEnumFORMATETC *t, IEnumFORMATETC **p)
{
    *p = fen_new(((struct fen *)t)->at);
    return S_OK;
}
static IEnumFORMATETCVtbl fen_vt = { e_qi, e_add, e_rel, e_next, e_skip, e_reset, e_clone };
static IEnumFORMATETC *fen_new(ULONG at)
{
    struct fen *e = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*e));
    e->vt = &fen_vt;
    e->refs = 1;
    e->at = at;
    alive++;
    return (IEnumFORMATETC *)e;
}
static HRESULT STDMETHODCALLTYPE d_enum(IDataObject *t, DWORD dir, IEnumFORMATETC **p)
{
    (void)t;
    *p = 0;
    if (dir != DATADIR_GET)
        return E_NOTIMPL;
    *p = fen_new(0);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE d_adv(IDataObject *t, FORMATETC *f, DWORD a, IAdviseSink *s, DWORD *c)
{
    (void)t; (void)f; (void)a; (void)s; (void)c;
    return OLE_E_ADVISENOTSUPPORTED;
}
static HRESULT STDMETHODCALLTYPE d_unadv(IDataObject *t, DWORD c)
{
    (void)t; (void)c;
    return OLE_E_ADVISENOTSUPPORTED;
}
static HRESULT STDMETHODCALLTYPE d_enadv(IDataObject *t, IEnumSTATDATA **p)
{
    (void)t; (void)p;
    return OLE_E_ADVISENOTSUPPORTED;
}
static IDataObjectVtbl dob_vt = { d_qi, d_add, d_rel, d_get, d_here, d_query, d_canon, d_set, d_enum,
                                  d_adv, d_unadv, d_enadv };
static IDataObject *dob_new(void)
{
    struct dob *d = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*d));
    d->vt = &dob_vt;
    d->refs = 1;
    alive++;
    return (IDataObject *)d;
}
static HRESULT STDMETHODCALLTYPE f_qi(IClassFactory *t, REFIID r, void **pv)
{
    if (IsEqualGUID(r, &IID_IUnknown) || IsEqualGUID(r, &IID_IClassFactory)) {
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE f_add(IClassFactory *t) { (void)t; return 2; }
static ULONG STDMETHODCALLTYPE f_rel(IClassFactory *t) { (void)t; return 1; }
static HRESULT STDMETHODCALLTYPE f_make(IClassFactory *t, IUnknown *o, REFIID r, void **pv)
{
    IDataObject *d;
    HRESULT h;
    (void)t;
    *pv = 0;
    if (o)
        return CLASS_E_NOAGGREGATION;
    d = dob_new();
    h = IDataObject_QueryInterface(d, r, pv);
    IDataObject_Release(d);
    return h;
}
static HRESULT STDMETHODCALLTYPE f_lock(IClassFactory *t, BOOL l) { (void)t; (void)l; return S_OK; }
static IClassFactoryVtbl fac_vt = { f_qi, f_add, f_rel, f_make, f_lock };
static struct { IClassFactoryVtbl *vt; } fac = { &fac_vt };

static void show_data(const char *n, IDataObject *d)
{
    FORMATETC f;
    STGMEDIUM m;
    HRESULT r;
    IEnumFORMATETC *e = 0;
    ULONG k;
    char b[100];
    f.cfFormat = CF_TEXT; f.ptd = 0; f.dwAspect = DVASPECT_CONTENT; f.lindex = -1; f.tymed = TYMED_HGLOBAL;
    val("%s.fragen = %08X", n, IDataObject_QueryGetData(d, &f));
    zero(&m, sizeof(m));
    r = IDataObject_GetData(d, &f, &m);
    val("%s.text = %08X %d %s", n, r, m.tymed, r ? "" : (char *)GlobalLock(m.hGlobal));
    if (!r) {
        GlobalUnlock(m.hGlobal);
        ReleaseStgMedium(&m);
        val("%s.nachher = %d", n, m.tymed);
    }
    f.cfFormat = CF_METAFILEPICT; f.tymed = TYMED_MFPICT;
    zero(&m, sizeof(m));
    r = IDataObject_GetData(d, &f, &m);
    if (!r) {
        METAFILEPICT *p = GlobalLock(m.hMetaFilePict);
        val("%s.bild = %08X %d %d %d %d %d", n, r, m.tymed, p->mm, p->xExt, p->yExt,
            GetMetaFileBitsEx(p->hMF, 0, 0));
        GlobalUnlock(m.hMetaFilePict);
        ReleaseStgMedium(&m);
    } else
        val("%s.bild = %08X", n, r);
    f.cfFormat = CF_SYLK; f.tymed = TYMED_HGLOBAL;
    val("%s.sylk = %08X", n, IDataObject_GetData(d, &f, &m));
    r = IDataObject_EnumFormatEtc(d, DATADIR_GET, &e);
    b[0] = 0;
    if (!r) {
        while (IEnumFORMATETC_Next(e, 1, &f, &k) == S_OK)
            if (f.cfFormat < 0xC000)
                wsprintfA(b + lstrlenA(b), " %d:%d", f.cfFormat, f.tymed);
        IEnumFORMATETC_Release(e);
    }
    val("%s.arten = %08X%s", n, r, b);
}
static void objects(void)
{
    IClassFactory *cf = 0;
    IDataObject *d = 0;
    IUnknown *u = 0, *u2 = 0;
    IPersist *p = (IPersist *)1;
    DWORD reg = 0;
    HRESULT r;
    r = CoRegisterClassObject(&CL_T, (IUnknown *)&fac, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &reg);
    val("klasse.anmelden = %08X %d", r, reg != 0);
    r = CoGetClassObject(&CL_T, CLSCTX_INPROC_SERVER, 0, &IID_IClassFactory, (void **)&cf);
    val("klasse.holen = %08X %d", r, cf == (void *)&fac);
    if (cf)
        IClassFactory_Release(cf);
    r = CoCreateInstance(&CL_T, 0, CLSCTX_INPROC_SERVER, &IID_IDataObject, (void **)&d);
    val("objekt.anlegen = %08X %d", r, alive);
    if (d) {
        r = IDataObject_QueryInterface(d, &IID_IPersist, (void **)&p);
        val("objekt.fehlt = %08X %d", r, p == 0);
        IDataObject_QueryInterface(d, &IID_IUnknown, (void **)&u);
        IDataObject_QueryInterface(d, &IID_IUnknown, (void **)&u2);
        val("objekt.dasselbe = %d", u == u2);
        IUnknown_Release(u);
        IUnknown_Release(u2);
        show_data("objekt", d);
        val("objekt.frei = %d %d", IDataObject_Release(d), alive);
    }
    val("klasse.abmelden = %08X", CoRevokeClassObject(reg));
    r = CoCreateInstance(&CL_X, 0, CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER, &IID_IUnknown, (void **)&u);
    val("klasse.unbekannt = %08X %d", r, u == 0);
}

/* ---- Zwischenablage ------------------------------------------------------------------- */
static void clipboard(void)
{
    IDataObject *d = dob_new(), *e = 0;
    HRESULT r;
    HGLOBAL h;
    r = OleSetClipboard(d);
    val("ablage.setzen = %08X", r);
    val("ablage.aktuell = %08X", OleIsCurrentClipboard(d));
    r = OleGetClipboard(&e);
    val("ablage.holen = %08X", r);
    if (e) {
        show_data("ablage", e);
        IDataObject_Release(e);
    }
    val("ablage.leeren = %08X", OleFlushClipboard());
    val("ablage.danach = %08X", OleIsCurrentClipboard(d));
    val("ablage.objekt.frei = %d", IDataObject_Release(d));
    OpenClipboard(win);
    val("ablage.arten = %d %d %d", IsClipboardFormatAvailable(CF_TEXT) != 0,
        IsClipboardFormatAvailable(CF_METAFILEPICT) != 0, IsClipboardFormatAvailable(CF_SYLK) != 0);
    if ((h = GetClipboardData(CF_TEXT)) != 0) {
        val("ablage.text = %s", (char *)GlobalLock(h));
        GlobalUnlock(h);
    }
    if ((h = GetClipboardData(CF_METAFILEPICT)) != 0) {
        METAFILEPICT *p = GlobalLock(h);
        val("ablage.bild = %d %d %d %d", p->mm, p->xExt, p->yExt, GetMetaFileBitsEx(p->hMF, 0, 0));
        GlobalUnlock(h);
    }
    EmptyClipboard();
    /* dasselbe ohne OLE */
    {
        HDC m = CreateMetaFileA(0);
        METAFILEPICT *p;
        Ellipse(m, 5, 5, 50, 60);
        h = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, sizeof(METAFILEPICT));
        p = GlobalLock(h);
        p->mm = MM_ISOTROPIC;
        p->xExt = -300;
        p->yExt = 200;
        p->hMF = CloseMetaFile(m);
        GlobalUnlock(h);
        val("ablage.roh.setzen = %d", SetClipboardData(CF_METAFILEPICT, h) != 0);
    }
    CloseClipboard();
    OpenClipboard(win);
    if ((h = GetClipboardData(CF_METAFILEPICT)) != 0) {
        METAFILEPICT *p = GlobalLock(h);
        val("ablage.roh.holen = %d %d %d %d", p->mm, p->xExt, p->yExt, GetMetaFileBitsEx(p->hMF, 0, 0));
        GlobalUnlock(h);
    }
    EmptyClipboard();
    CloseClipboard();
}

/* ---- Ziehen, Bild-Zwischenspeicher ---------------------------------------------------- */
static HRESULT STDMETHODCALLTYPE t_qi(IDropTarget *t, REFIID r, void **pv)
{
    if (IsEqualGUID(r, &IID_IUnknown) || IsEqualGUID(r, &IID_IDropTarget)) {
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE t_add(IDropTarget *t) { (void)t; return 2; }
static ULONG STDMETHODCALLTYPE t_rel(IDropTarget *t) { (void)t; return 1; }
static HRESULT STDMETHODCALLTYPE t_enter(IDropTarget *t, IDataObject *d, DWORD k, POINTL p, DWORD *e)
{
    (void)t; (void)d; (void)k; (void)p; (void)e;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE t_over(IDropTarget *t, DWORD k, POINTL p, DWORD *e)
{
    (void)t; (void)k; (void)p; (void)e;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE t_leave(IDropTarget *t) { (void)t; return S_OK; }
static IDropTargetVtbl tgt_vt = { t_qi, t_add, t_rel, t_enter, t_over, t_leave, t_enter };
static struct { IDropTargetVtbl *vt; } tgt = { &tgt_vt };

/* statisches Objekt aus dem Bild des Datenobjekts, sichern und wieder laden */
static void static_look(const char *n, IOleObject *o)
{
    CLSID c;
    SIZEL z = { 0, 0 };
    DWORD st = 0;
    HRESULT r = IOleObject_GetUserClassID(o, &c);
    val("%s.klasse = %08X %s", n, r, G(&c));
    r = IOleObject_GetExtent(o, DVASPECT_CONTENT, &z);
    val("%s.groesse = %08X %d %d", n, r, z.cx, z.cy);
    r = IOleObject_GetMiscStatus(o, DVASPECT_CONTENT, &st);
    val("%s.statisch = %d", n, (st & OLEMISC_STATIC) != 0);
}
static void statics(void)
{
    IDataObject *d = dob_new();
    IStorage *s = 0;
    IOleObject *o = 0;
    IPersistStorage *p = 0;
    HRESULT r;
    HRESULT (WINAPI *ask)(IDataObject *) = (HRESULT (WINAPI *)(IDataObject *))
        GetProcAddress(GetModuleHandleA("OLE32.DLL"), "OleQueryCreateStaticFromData");
    val("statisch.fragen = %08X", ask ? ask(d) : -1);     /* fehlt bei Watcom */
    r = StgCreateDocfile(L"OTEST2.STG", STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, &s);
    if (r)
        return;
    r = OleCreateStaticFromData(d, &IID_IOleObject, OLERENDER_DRAW, 0, 0, s, (void **)&o);
    val("statisch.anlegen = %08X %d", r, o != 0);
    if (o) {
        static_look("statisch", o);
        r = IOleObject_QueryInterface(o, &IID_IPersistStorage, (void **)&p);
        if (!r) {
            val("statisch.sichern = %08X", OleSave(p, s, TRUE));
            IPersistStorage_SaveCompleted(p, 0);
            IPersistStorage_Release(p);
        }
        IOleObject_Release(o);
        o = 0;
        r = OleLoad(s, &IID_IOleObject, 0, (void **)&o);
        val("statisch.laden = %08X %d", r, o != 0);
        if (o) {
            static_look("statisch.geladen", o);
            IOleObject_Release(o);
        }
    }
    IStorage_Release(s);
    DeleteFileA("OTEST2.STG");
    val("statisch.objekt.frei = %d", IDataObject_Release(d));
}
static void misc(void)
{
    IOleAdviseHolder *a = 0;
    IDataAdviseHolder *b = 0;
    IUnknown *u = 0;
    IPersistStorage *ps = 0;
    IOleCache *oc = 0;
    IViewObject *vo = 0;
    HRESULT r;
    val("ziehen.anmelden = %08X", RegisterDragDrop(win, (IDropTarget *)&tgt));
    val("ziehen.doppelt = %08X", RegisterDragDrop(win, (IDropTarget *)&tgt));
    val("ziehen.abmelden = %08X", RevokeDragDrop(win));
    val("ziehen.nochmal = %08X", RevokeDragDrop(win));
    r = CreateOleAdviseHolder(&a);
    val("advise.ole = %08X", r);
    if (a)
        val("advise.ole.frei = %d", IOleAdviseHolder_Release(a));
    r = CreateDataAdviseHolder(&b);
    val("advise.daten = %08X", r);
    if (b)
        val("advise.daten.frei = %d", IDataAdviseHolder_Release(b));
    r = CreateDataCache(0, &CL_T, &IID_IUnknown, (void **)&u);
    val("cache.anlegen = %08X", r);
    if (u) {
        r = IUnknown_QueryInterface(u, &IID_IPersistStorage, (void **)&ps);
        val("cache.speicher = %08X", r);
        if (ps)
            IPersistStorage_Release(ps);
        r = IUnknown_QueryInterface(u, &IID_IOleCache, (void **)&oc);
        val("cache.oc = %08X", r);
        if (oc)
            IOleCache_Release(oc);
        r = IUnknown_QueryInterface(u, &IID_IViewObject, (void **)&vo);
        val("cache.bild = %08X", r);
        if (vo)
            IViewObject_Release(vo);
        val("cache.frei = %d", IUnknown_Release(u));
    }
    val("reg.klasse = %08X", OleRegGetMiscStatus(&CL_X, DVASPECT_CONTENT, (DWORD *)&r));
    val("ole.build = %d", HIWORD(OleBuildVersion()));
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASSA c;
    HRESULT r;
    (void)hi; (void)hp; (void)cmd; (void)show;
    zero(&c, sizeof(c));
    lf = CreateFileA("W32OTEST.LOG", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    c.lpfnWndProc = DefWindowProcA;
    c.hInstance = GetModuleHandleA(0);
    c.lpszClassName = "W32O";
    RegisterClassA(&c);
    win = CreateWindowExA(0, "W32O", "OLE32", WS_OVERLAPPEDWINDOW, 20, 20, 400, 300, 0, 0, c.hInstance, 0);
    ShowWindow(win, SW_SHOW);
    r = OleInitialize(0);
    val("start = %08X", r);
    r = OleInitialize(0);
    val("start.doppelt = %08X", r);
    OleUninitialize();
    guids();
    memory();
    storage();
    global_stream();
    monikers();
    objects();
    clipboard();
    statics();
    misc();
    OleUninitialize();
    val("objekte.uebrig = %d", alive);
    val("ende");
    CloseHandle(lf);
    return 0;
}
