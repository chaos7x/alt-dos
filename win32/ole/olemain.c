/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OLE32.DLL - Exporte: das meiste reicht olemarsh.c an das OLE 2 der Win16-
 * Schicht weiter (P0 bis P8), dazu Start und Ende,
 * Klassen aus 32-Bit-DLLs (InprocServer32) und Meldungsfilter.
 */
#include "ole.h"

/* Name mit n DWORD-Argumenten: sie liegen hintereinander auf dem Stapel */
#define P0(f) OL u32 WINAPI f(void) { return ol_call(N_##f, 0); }
#define P1(f) OL u32 WINAPI f(u32 a) { return ol_call(N_##f, &a); }
#define P2(f) OL u32 WINAPI f(u32 a, u32 b) { u32 v[2]; v[0] = a; v[1] = b; return ol_call(N_##f, v); }
#define P3(f) OL u32 WINAPI f(u32 a, u32 b, u32 c) \
    { u32 v[3]; v[0] = a; v[1] = b; v[2] = c; return ol_call(N_##f, v); }
#define P4(f) OL u32 WINAPI f(u32 a, u32 b, u32 c, u32 d) \
    { u32 v[4]; v[0] = a; v[1] = b; v[2] = c; v[3] = d; return ol_call(N_##f, v); }
#define P5(f) OL u32 WINAPI f(u32 a, u32 b, u32 c, u32 d, u32 e) \
    { u32 v[5]; v[0] = a; v[1] = b; v[2] = c; v[3] = d; v[4] = e; return ol_call(N_##f, v); }
#define P6(f) OL u32 WINAPI f(u32 a, u32 b, u32 c, u32 d, u32 e, u32 g) \
    { u32 v[6]; v[0] = a; v[1] = b; v[2] = c; v[3] = d; v[4] = e; v[5] = g; return ol_call(N_##f, v); }
#define P7(f) OL u32 WINAPI f(u32 a, u32 b, u32 c, u32 d, u32 e, u32 g, u32 h) \
    { u32 v[7]; v[0] = a; v[1] = b; v[2] = c; v[3] = d; v[4] = e; v[5] = g; v[6] = h; return ol_call(N_##f, v); }
#define P8(f) OL u32 WINAPI f(u32 a, u32 b, u32 c, u32 d, u32 e, u32 g, u32 h, u32 i) \
    { u32 v[8]; v[0] = a; v[1] = b; v[2] = c; v[3] = d; v[4] = e; v[5] = g; v[6] = h; v[7] = i; \
      return ol_call(N_##f, v); }

P5(CoRegisterClassObject)
P1(CoRevokeClassObject)
P2(CoDisconnectObject)
P2(CLSIDFromProgID)
P2(ProgIDFromCLSID)
P2(CoGetTreatAsClass)
P2(CoTreatAsClass)
P1(CoIsOle1Class)
P2(GetClassFile)
P3(OleRegGetUserType)
P3(OleRegGetMiscStatus)
P2(OleRegEnumVerbs)
P3(OleRegEnumFormatEtc)
P1(CreateOleAdviseHolder)
P1(CreateDataAdviseHolder)
P4(CreateDataCache)
P4(OleCreateDefaultHandler)
P7(OleCreate)
P4(OleLoad)
P3(OleSave)
P1(OleRun)
P1(OleIsRunning)
P3(OleLockRunning)
P2(OleSetContainedObject)
P4(OleDraw)
P7(OleCreateLink)
P7(OleCreateLinkToFile)
P7(OleCreateFromData)
P7(OleCreateStaticFromData)
P8(OleCreateFromFile)
P7(OleCreateLinkFromData)
P1(OleQueryCreateFromData)
P1(OleQueryLinkFromData)
P1(OleSetClipboard)
P1(OleGetClipboard)
P0(OleFlushClipboard)
P1(OleIsCurrentClipboard)
P2(RegisterDragDrop)
P1(RevokeDragDrop)
P4(DoDragDrop)
P2(OleCreateMenuDescriptor)
P1(OleDestroyMenuDescriptor)
P5(OleSetMenuDescriptor)
P3(OleTranslateAccelerator)
P4(IsAccelerator)
P2(CreateBindCtx)
P2(GetRunningObjectTable)
P2(CreateFileMoniker)
P3(CreateItemMoniker)
P1(CreateAntiMoniker)
P2(CreatePointerMoniker)
P3(CreateGenericComposite)
P4(BindMoniker)
P4(MkParseDisplayName)
P4(MonikerRelativePathTo)
P3(MonikerCommonPrefixWith)
P2(OleSaveToStream)
P3(OleLoadFromStream)
P4(StgCreateDocfile)
P6(StgOpenStorage)
P1(StgIsStorageFile)
P4(StgCreateDocfileOnILockBytes)
P6(StgOpenStorageOnILockBytes)
P1(StgIsStorageILockBytes)
P4(StgSetTimes)
P2(ReadClassStg)
P2(WriteClassStg)
P3(ReadFmtUserTypeStg)
P3(WriteFmtUserTypeStg)
P1(GetConvertStg)
P2(SetConvertStg)

/* ---- Start und Ende ------------------------------------------------------------ */
static u32 inits;
OL HRESULT WINAPI CoInitialize(void *m)
{
    u32 a = 0;
    (void)m;
    ol_call(N_CoInitialize16, &a);
    return inits++ ? S_FALSE : S_OK;
}
OL void WINAPI CoUninitialize(void)
{
    if (inits) {
        inits--;
        ol_call(N_CoUninitialize16, 0);
    }
}
OL HRESULT WINAPI OleInitialize(void *m) { return CoInitialize(m); }
OL void WINAPI OleUninitialize(void) { CoUninitialize(); }
OL u32 WINAPI CoBuildVersion(void) { return 23UL << 16 | 824; }
OL u32 WINAPI OleBuildVersion(void) { return 23UL << 16 | 824; }
OL u32 WINAPI CoGetCurrentProcess(void) { return GetCurrentProcessId(); }

static void *filter;
OL HRESULT WINAPI CoRegisterMessageFilter(void *f, void **old)
{
    void *o = filter;
    if (f)
        ADDREF(f);
    filter = f;
    if (old)
        *old = o;
    else if (o)
        RELEASE(o);
    return S_OK;
}

/* ---- Halten von aussen ------------------------------------------------------------ */
/* Der erste Halt nimmt einen Verweis, der letzte Verzicht gibt ihn zurueck.
   Das OLE 2 der Win16-Schicht tut hier nichts; ein Objekt, das mit dem
   Zaehler 0 anfaengt (SIMPDND aus dem SDK), haette der Stellvertreter beim
   Durchreichen wieder freigegeben. */
struct halt { struct halt *next; void *o; u32 n; };
static struct halt *halte;
OL HRESULT WINAPI CoLockObjectExternal(void *o, BOOL lock, BOOL last)
{
    struct halt **p = &halte, *h;
    (void)last;
    if (!o)
        return E_INVALIDARG;
    while ((h = *p) != 0 && h->o != o)
        p = &h->next;
    if (lock) {
        if (h) {
            h->n++;
            return S_OK;
        }
        if ((h = HeapAlloc(GetProcessHeap(), 0, sizeof(*h))) == 0)
            return E_OUTOFMEMORY;
        h->o = o;
        h->n = 1;
        h->next = halte;
        halte = h;
        ADDREF(o);
        return S_OK;
    }
    if (h && !--h->n) {
        *p = h->next;                   /* vor Release: es kann zurueckrufen */
        HeapFree(GetProcessHeap(), 0, h);
        RELEASE(o);
    }
    return S_OK;
}
OL HRESULT WINAPI OleNoteObjectVisible(void *o, BOOL vis) { return CoLockObjectExternal(o, vis, 1); }

/* ---- Klassen ---------------------------------------------------------------------- */
typedef HRESULT (WINAPI *GCO)(const GID *, const GID *, void **);
#define NDLL 16
static HMODULE dll[NDLL];
OL HMODULE WINAPI CoLoadLibrary(const WCHAR *w, BOOL fre)
{
    char *s = tm_ansi(w);
    HMODULE h = s ? LoadLibraryA(s) : 0;
    (void)fre;
    tm_free(s);
    return h;
}
OL void WINAPI CoFreeLibrary(HMODULE h) { FreeLibrary(h); }
OL void WINAPI CoFreeUnusedLibraries(void)
{
    u32 i;
    for (i = 0; i < NDLL; i++)
        if (dll[i]) {
            FARPROC p = GetProcAddress(dll[i], "DllCanUnloadNow");
            if (p && ((HRESULT (WINAPI *)(void))p)() == S_OK) {
                FreeLibrary(dll[i]);
                dll[i] = 0;
            }
        }
}
OL void WINAPI CoFreeAllLibraries(void) { }
/* DLL-Server mit 32 Bit fuer dieses Programm */
static GCO inproc(const GID *c)
{
    static const char tl[] = "\\InprocServer32";
    char k[80], v[MAX_PATH];
    WCHAR w[40];
    LONG n = sizeof(v);
    HMODULE h;
    u32 i;
    StringFromGUID2(c, w, 40);
    lstrcpyA(k, "CLSID\\");
    for (i = 0; i < 38; i++)
        k[6 + i] = (char)w[i];
    lstrcpyA(k + 44, tl);
    if (RegQueryValueA(HKEY_CLASSES_ROOT, k, v, &n) || !v[0] || !(h = LoadLibraryA(v)))
        return 0;
    for (i = 0; i < NDLL && dll[i] && dll[i] != h; i++)
        ;
    if (i < NDLL && dll[i])
        FreeLibrary(h);                 /* schon gezaehlt                 */
    else if (i < NDLL)
        dll[i] = h;
    return (GCO)GetProcAddress(h, "DllGetClassObject");
}
OL HRESULT WINAPI CoGetClassObject(const GID *c, u32 ctx, void *srv, const GID *iid, void **pv)
{
    u32 a[5];
    GCO f;
    if (!pv || !c || !iid)
        return E_INVALIDARG;
    *pv = 0;
    if ((ctx & 1) && (f = inproc(c)) != 0)
        return f(c, iid, pv);
    a[0] = (u32)c; a[1] = ctx; a[2] = (u32)srv; a[3] = (u32)iid; a[4] = (u32)pv;
    return ol_call(N_CoGetClassObject, a);
}
OL HRESULT WINAPI CoCreateInstance(const GID *c, void *outer, u32 ctx, const GID *iid, void **pv)
{
    GID cf;
    void *f;
    HRESULT r;
    if (!pv)
        return E_POINTER;
    *pv = 0;
    iid_make(&cf, 1);                   /* IClassFactory                  */
    if ((r = CoGetClassObject(c, ctx, 0, &cf, &f)) < 0)
        return r;
    r = C4(f, 3, outer, iid, pv);
    RELEASE(f);
    return r;
}

/* ---- was dem OLE 2 der Win16-Schicht fehlt ------------------------------------------- */
OL HRESULT WINAPI OleQueryCreateStaticFromData(void *d)
{
    static const u16 cf[3] = { 3, 8, 2 }, ty[3] = { 32, 1, 16 };   /* Metadatei, DIB, Bitmap */
    FMT f;
    int i;
    for (i = 0; d && i < 3; i++) {
        f.cf = cf[i];
        f.ptd = 0;
        f.aspect = 1;
        f.lindex = -1;
        f.tymed = ty[i];
        if (C2(d, 5, &f) == S_OK)       /* QueryGetData                   */
            return S_OK;
    }
    return S_FALSE;
}
OL HGLOBAL WINAPI OleGetIconOfClass(const GID *c, WCHAR *l, BOOL t) { (void)c; (void)l; (void)t; return 0; }
OL HGLOBAL WINAPI OleGetIconOfFile(WCHAR *f, BOOL t) { (void)f; (void)t; return 0; }
OL HGLOBAL WINAPI OleMetafilePictFromIconAndLabel(HICON i, WCHAR *l, WCHAR *f, UINT n)
{
    (void)i; (void)l; (void)f; (void)n;
    return 0;
}
/* OLE 1 */
#define CONVERT10_E_OLESTREAM_GET_ 0x800401C0L
OL HRESULT WINAPI OleConvertOLESTREAMToIStorage(void *s, void *stg, void *td)
{
    (void)s; (void)stg; (void)td;
    return CONVERT10_E_OLESTREAM_GET_;
}
OL HRESULT WINAPI OleConvertIStorageToOLESTREAM(void *stg, void *s)
{
    (void)stg; (void)s;
    return E_NOTIMPL;
}

/* kleine Funktionen, die Programme fuer Windows 95 dazu importieren */
OL HRESULT WINAPI CoFileTimeNow(FILETIME *t) { GetSystemTimeAsFileTime(t); return S_OK; }
OL BOOL WINAPI IsValidInterface(void *o) { return o && !IsBadReadPtr(o, 4) && !IsBadReadPtr(*(void **)o, 12); }
OL HRESULT WINAPI OleGetAutoConvert(const GID *a, GID *b)
{
    if (b)
        *b = *a;
    return REGDB_E_KEYMISSING;
}
OL HRESULT WINAPI OleDoAutoConvert(void *stg, GID *g)
{
    (void)stg; (void)g;
    return REGDB_E_KEYMISSING;
}
OL HRESULT WINAPI OleCreateEmbeddingHelper(const GID *c, void *own, u32 fl, void *cf, const GID *i, void **o)
{
    (void)c; (void)own; (void)fl; (void)cf; (void)i;
    if (o)
        *o = 0;
    return E_NOTIMPL;
}

BOOL WINAPI OlMain(HINSTANCE h, DWORD why, void *res)
{
    (void)res;
    if (why == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        ol_init();
    } else if (why == DLL_PROCESS_DETACH)
        ol_done();
    return TRUE;
}
