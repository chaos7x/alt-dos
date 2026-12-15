/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE 2.0 Stufe 1: COMPOBJ.DLL, OLE2.DLL und STORAGE.DLL als
 * eingebaute Module (docs/GUI-WIN16.md "OLE 2").
 *
 * Herkunft: Ordinalzahlen und Aufrufe der Module aus den .spec-Dateien von
 * Wine-20020228 (dlls/ole32/compobj.spec, ole2.spec, storage.spec; X11-
 * Lizenz, Uebernahme erlaubt, docs/GUI-WIN16.md "Win16 nach Wine"),
 * Versionsnummer 23.824 aus include/ole2ver.h derselben Fassung. Der Code
 * ist eigen: Wine leitet 16 Bit nur an seine 32-Bit-OLE weiter.
 *
 * Ziel der Stufe 1: Programme, die OLE 2 beim Start einrichten (TextPad
 * 3.1 laedt OLE2/COMPOBJ nach, KwikDraw 3.02 auf MFC 2.5), laufen an.
 * Echt sind: Ein-/Ausschalten, Speicher (IMalloc ueber globale Bloecke),
 * Klassenregister des Programms (CoRegisterClassObject, CoGetClassObject,
 * CoCreateInstance auf eigene Klassen), GUID-Texte, Datumsumrechnung, die
 * IIDs als Daten, OleDuplicateData/ReleaseStgMedium. Verbunddateien und
 * Speicherstroeme (Stufe 2) stehen in gui/stg.c, die Anmeldung der
 * Klassen in der Registrierung in gui/olereg.c. Einbetten, Monikers,
 * Zwischenablage und Ziehen ueber OLE melden "nicht vorhanden" mit den
 * Fehlercodes von OLE 2 - die Programme schalten diese Teile dann ab.
 *
 * Vorrang: liegt eine echte COMPOBJ.DLL im Suchweg (Office 4.x bringt
 * OLE 2 von Microsoft mit), gelten alle drei Module als nicht eingebaut
 * und der Lader nimmt die Dateien (exp_builtin/ole_native in exports.c).
 *
 * 16-Bit-OLE: API-Aufrufe sind FAR PASCAL, Methoden der Schnittstellen
 * FAR CDECL mit dem Objekt zuerst (eigene: APIC, fremde: call16c). Fehler-
 * codes wie im 16-Bit-SDK (E_NOTIMPL 80000001h, nicht 80004001h wie Win32).
 */
#include "gui.h"

#include "ole2.h"

WORD  API LoadLibrary(LPCSTR name);
void  API FreeLibrary(WORD h);

void ole_log(const char __far *s)
{
    glogfs(s, "");
}
short ole_gcmp(const void FAR *a, const void FAR *b)       /* 0: gleiche GUID */
{
    const BYTE FAR *x = (const BYTE FAR *)a, FAR *y = (const BYTE FAR *)b;
    WORD i;
    for (i = 0; i < sizeof(GUID16); i++)
        if (x[i] != y[i])
            return 1;
    return 0;
}

/* ---- IIDs als Daten (COMPOBJ 37-72, OLE2 120-161): wie Windows
   {0000xxxx-0000-0000-C000-000000000046}, die Nummer je Ordinalzahl ---- */
static const BYTE __far co_iid[] = {           /* COMPOBJ: Ordinalzahl -> Nummer */
    37, 0xFF, 38, 0x00, 39, 0x01, 40, 0x02, 41, 0x03, 42, 0x04, 43, 0x05,
    44, 0x06, 45, 0x07, 46, 0x08, 47, 0x09, 48, 0x0A, 49, 0x0B, 50, 0x0C,
    51, 0x0D, 52, 0x0E, 53, 0x0F, 54, 0x10, 55, 0x11, 56, 0x12, 57, 0x13,
    58, 0x14, 59, 0x15, 60, 0x16, 64, 0x17, 70, 0x18, 72, 0x19, 0
};
#define NIID 70
static GUID16 __far iids[NIID];
static BYTE iid_n;
static GUID16 FAR *iid_get(WORD num)            /* num FFFFh: GUID_NULL */
{
    WORD i;
    for (i = 0; i < iid_n; i++)
        if (num == 0xFFFF ? !iids[i].d1 && !iids[i].d4[0] :
            iids[i].d1 == num && iids[i].d4[0] == 0xC0)
            return &iids[i];
    if (iid_n >= NIID)
        return 0;
    i = iid_n++;
    fmemset((void FAR *)&iids[i], 0, sizeof(GUID16));
    if (num != 0xFFFF) {
        iids[i].d1 = num;
        iids[i].d4[0] = 0xC0;
        iids[i].d4[7] = 0x46;
    }
    return &iids[i];
}
/* exports.c: Datenexport eines OLE-Moduls -> Zeiger, sonst 0 */
void FAR *ole_data(LPCSTR mod, WORD ord)
{
    const BYTE __far *p;
    if (!fstricmp(mod, "COMPOBJ")) {
        for (p = co_iid; *p; p += 2)
            if (*p == ord)
                return iid_get(p[1] == 0xFF ? 0xFFFF : p[1]);
        return 0;
    }
    if (!fstricmp(mod, "OLE2") && ord >= 120 && ord <= 161) {
        static const BYTE __far tail[] = { 0x27, 0x28, 0x29, 0x26 };  /* 158-161 */
        return iid_get(ord <= 157 ? 0x100 + ord - 120 : 0x100 + tail[ord - 158]);
    }
    return 0;
}

/* ---- Methode eines fremden Objekts (cdecl): w[0..1] = Objekt ---- */
static WORD mw[12];
static DWORD meth(PUNK o, WORD k, WORD nw)
{
    void FAR * FAR *vt;
    void FAR *fn;
    if (!o)
        return E_INVALIDARG;
    vt = *(void FAR * FAR * FAR *)o;
    fn = vt[k];
    mw[0] = OFFOF(o); mw[1] = SELOF(o);
    return (DWORD)call16c(fn, ds_of_code(SELOF(fn), cur_task >= 0 ? wt[cur_task].hinst : 0),
                          nw, mw);
}
static void mw_ptr(WORD i, const void FAR *p) { mw[i] = OFFOF(p); mw[i + 1] = SELOF(p); }
DWORD ole_meth(PUNK o, WORD k, WORD nw, WORD FAR *w)
{
    void FAR * FAR *vt;
    void FAR *fn;
    if (!o)
        return E_INVALIDARG;
    vt = *(void FAR * FAR * FAR *)o;
    fn = vt[k];
    w[0] = OFFOF(o); w[1] = SELOF(o);
    return (DWORD)call16c(fn, ds_of_code(SELOF(fn), cur_task >= 0 ? wt[cur_task].hinst : 0),
                          nw, w);
}
int ole_isiid(const GUID16 FAR *r, WORD n)
{
    return r && r->d1 == n && !r->d2 && !r->d3 && r->d4[0] == 0xC0 && !r->d4[1]
        && !r->d4[2] && !r->d4[3] && !r->d4[4] && !r->d4[5] && !r->d4[6] && r->d4[7] == 0x46;
}

/* ---- IMalloc: ein Objekt fuer alle, Bloecke aus GlobalAlloc ---- */
static HRES APIC m_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv);
static DWORD APIC m_addref(PUNK t) { (void)t; return 1; }
static DWORD APIC m_release(PUNK t) { (void)t; return 1; }
static void FAR * APIC m_alloc(PUNK t, DWORD cb)
{
    WORD h;
    (void)t;
    h = GlobalAlloc(0x0002, cb ? cb : 1);       /* GMEM_MOVEABLE         */
    return h ? (void FAR *)GlobalLock(h) : 0;
}
static void APIC m_free(PUNK t, void FAR *p)
{
    (void)t;
    if (p)
        GlobalFree(SELOF(p));
}
static void FAR * APIC m_realloc(PUNK t, void FAR *p, DWORD cb)
{
    WORD h;
    if (!p)
        return m_alloc(t, cb);
    if (!cb) {
        m_free(t, p);
        return 0;
    }
    h = GlobalReAlloc(SELOF(p), cb, 0x0002);
    return h ? (void FAR *)GlobalLock(h) : 0;
}
void FAR *ole_malloc(DWORD n) { return m_alloc(0, n); }
void ole_mfree(void FAR *p) { m_free(0, p); }
static DWORD APIC m_size(PUNK t, void FAR *p) { (void)t; return p ? GlobalSize(SELOF(p)) : 0; }
static short APIC m_did(PUNK t, void FAR *p) { (void)t; return p && !OFFOF(p) ? 1 : -1; }
static void APIC m_heapmin(PUNK t) { (void)t; }
static void (__far * const __far mvt[])() = {
    (void (__far *)())m_qi, (void (__far *)())m_addref, (void (__far *)())m_release,
    (void (__far *)())m_alloc, (void (__far *)())m_realloc, (void (__far *)())m_free,
    (void (__far *)())m_size, (void (__far *)())m_did, (void (__far *)())m_heapmin
};
static const void __far * __far mobj = (const void __far *)mvt;
static HRES APIC m_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (r && !r->d2 && !r->d3 && r->d4[0] == 0xC0 && (r->d1 == 0 || r->d1 == 2)) {
        *pv = t;                                /* IUnknown, IMalloc     */
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}

static BYTE ole_init;                           /* CoInitialize-Zaehler  */

/* ======================= COMPOBJ ===================================== */
DWORD API CoBuildVersion(void) { return 23UL << 16 | 824; }
HRES API CoInitialize(PUNK m) { (void)m; ole_init++; return ole_init > 1 ? S_FALSE : S_OK; }
void API CoUninitialize(void) { if (ole_init) ole_init--; }
HRES API CoGetMalloc(DWORD ctx, PUNK FAR *pm)
{
    (void)ctx;
    *pm = (PUNK)&mobj;
    return S_OK;
}

/* Klassenregister: was ein Programm mit CoRegisterClassObject anbietet */
#define NCLS 16
static struct { GUID16 id; PUNK f; int task; } __far creg[NCLS];
HRES API CoRegisterClassObject(const GUID16 FAR *id, PUNK f, DWORD ctx, DWORD fl, DWORD FAR *reg)
{
    WORD i;
    (void)ctx; (void)fl;
    for (i = 0; i < NCLS && creg[i].f; i++)
        ;
    if (i == NCLS || !id || !f) {
        if (reg) *reg = 0;
        return E_OUTOFMEMORY;
    }
    fmemcpy((void FAR *)&creg[i].id, id, sizeof(GUID16));
    creg[i].f = f;
    creg[i].task = cur_task;
    *reg = i + 1;
    return S_OK;
}
void ole_task_end(int t)
{
    WORD i;
    for (i = 0; i < NCLS; i++)
        if (creg[i].f && creg[i].task == t)
            creg[i].f = 0;
    ole_xtask_end(t);
}
HRES API CoRevokeClassObject(DWORD reg)
{
    if (!reg || reg > NCLS || !creg[(WORD)reg - 1].f)
        return E_INVALIDARG;
    creg[(WORD)reg - 1].f = 0;
    return S_OK;
}
static int creg_find(const GUID16 FAR *id)
{
    WORD i;
    for (i = 0; i < NCLS; i++)
        if (creg[i].f && !ole_gcmp((void FAR *)&creg[i].id, id))
            return i;
    return -1;
}
LONG  API RegQueryValue(DWORD key, LPCSTR sub, LPSTR val, LONG FAR *n);
DWORD API GetProcAddress(WORD hmod, LPCSTR name);
WORD  API WinExec(LPCSTR cmd, WORD show);
DWORD API GetTickCount(void);
/* Wert von CLSID\{id}\<k> nach b (n Byte); 0: vorhanden */
static int clsid_val(const GUID16 FAR *id, const char __far *k, char FAR *b, WORD n)
{
    char kb[64];
    LONG l = n;
    WORD i;
    fstrncpy(kb, "CLSID\\", sizeof(kb));
    i = 6 + ole_gstr(id, kb + 6);
    kb[i++] = '\\';
    fstrncpy(kb + i, k, sizeof(kb) - i);
    b[0] = 0;
    return RegQueryValue(1UL, kb, b, &l) || !b[0];
}
#define CO_E_SERVER_EXEC_FAILURE 0x80080005UL
HRES API CoGetClassObject(const GUID16 FAR *id, DWORD ctx, void FAR *res, const GUID16 FAR *iid,
                          void FAR * FAR *pv)
{
    int i;
    char b[144];
    (void)res;
    if (!pv || !id)
        return E_INVALIDARG;
    *pv = 0;
    i = creg_find(id);
    /* DLL-Server: DllGetClassObject(rclsid, riid, ppv), PASCAL */
    if (i < 0 && (ctx & 1) && !clsid_val(id, "InprocServer", b, sizeof(b))) {
        WORD h = LoadLibrary(b), w[6];
        void FAR *fn;
        if (h >= 32 && (fn = (void FAR *)GetProcAddress(h, "DllGetClassObject")) != 0) {
            w[0] = OFFOF(pv); w[1] = SELOF(pv);
            w[2] = OFFOF(iid); w[3] = SELOF(iid);
            w[4] = OFFOF(id); w[5] = SELOF(id);
            return (HRES)call16c(fn, ds_of_code(SELOF(fn), 0), 6, w);
        }
        glogfs("OLE: InprocServer nicht ladbar: ", b);
    }
    /* EXE-Server: mit /Embedding starten, bis er die Klasse anmeldet */
    if (i < 0 && (ctx & 4) && cur_task >= 0 && !clsid_val(id, "LocalServer", b, sizeof(b) - 12)) {
        DWORD t0;
        WORD n = fstrlen(b);
        fstrncpy(b + n, " /Embedding", sizeof(b) - n);
        glogfs("OLE: starte ", b);
        if (WinExec(b, 1) < 32)
            return CO_E_SERVER_EXEC_FAILURE;
        t0 = GetTickCount();
        while ((i = creg_find(id)) < 0 && GetTickCount() - t0 < 30000UL)
            user_sent_wait(cur_task);
        if (i < 0)
            return CO_E_SERVER_EXEC_FAILURE;
    }
    if (i < 0)
        return REGDB_E_CLASSNOTREG;
    if (creg[i].task != cur_task)               /* Klasse einer anderen Task */
        return ole_xqi(creg[i].f, creg[i].task, iid, pv);
    mw_ptr(2, iid); mw_ptr(4, pv);
    return meth(creg[i].f, 0, 6);               /* QueryInterface        */
}
HRES API CoCreateInstance(const GUID16 FAR *id, PUNK outer, DWORD ctx, const GUID16 FAR *iid,
                          void FAR * FAR *pv)
{
    void FAR *fac = 0;
    HRES r;
    if (pv) *pv = 0;
    r = CoGetClassObject(id, ctx, 0, iid_get(1), (void FAR * FAR *)&fac);   /* IClassFactory */
    if (r & 0x80000000UL)
        return r;
    {
        WORD w[8];
        w[2] = OFFOF(outer); w[3] = SELOF(outer);
        w[4] = OFFOF(iid); w[5] = SELOF(iid);
        w[6] = OFFOF(pv); w[7] = SELOF(pv);
        r = ole_meth(fac, 3, 8, w);             /* CreateInstance        */
        ole_meth(fac, 2, 2, w);                 /* Release               */
    }
    return r;
}
HRES API CoDisconnectObject(PUNK o, DWORD r) { (void)o; (void)r; return S_OK; }
WORD API CoLoadLibrary(LPCSTR name, BOOL autofree) { (void)autofree; return LoadLibrary(name); }
void API CoFreeLibrary(WORD h) { FreeLibrary(h); }
void API CoFreeAllLibraries(void) { }
void API CoFreeUnusedLibraries(void) { }
BOOL API IsEqualGUID(const GUID16 FAR *a, const GUID16 FAR *b)
{
    return a && b && !ole_gcmp(a, b);
}

static const char __far hexd[] = "0123456789ABCDEF";
WORD ole_gstr(const GUID16 FAR *g, char FAR *s)     /* 38 Zeichen + 0 */
{
    const BYTE FAR *b = (const BYTE FAR *)g;
    /* Reihenfolge der Bytes im Text: d1 (4, rueckwaerts), d2, d3 (je 2,
       rueckwaerts), d4[0..1], '-', d4[2..7] */
    static const BYTE __far ord[] = { 3, 2, 1, 0, 0xFF, 5, 4, 0xFF, 7, 6, 0xFF, 8, 9, 0xFF,
                                      10, 11, 12, 13, 14, 15 };
    WORD i, n = 0;
    s[n++] = '{';
    for (i = 0; i < sizeof(ord); i++) {
        if (ord[i] == 0xFF) {
            s[n++] = '-';
            continue;
        }
        s[n++] = hexd[b[ord[i]] >> 4];
        s[n++] = hexd[b[ord[i]] & 15];
    }
    s[n++] = '}';
    s[n] = 0;
    return n;
}
static short hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static HRES g_parse(LPCSTR s, GUID16 FAR *g)
{
    static const BYTE __far ord[] = { 3, 2, 1, 0, 0xFF, 5, 4, 0xFF, 7, 6, 0xFF, 8, 9, 0xFF,
                                      10, 11, 12, 13, 14, 15 };
    BYTE FAR *b = (BYTE FAR *)g;
    WORD i;
    short h, l;
    if (!s || !g)
        return E_INVALIDARG;
    if (*s++ != '{')
        return CO_E_CLASSSTRING;
    for (i = 0; i < sizeof(ord); i++) {
        if (ord[i] == 0xFF) {
            if (*s++ != '-')
                return CO_E_CLASSSTRING;
            continue;
        }
        if ((h = hexv(s[0])) < 0 || (l = hexv(s[1])) < 0)
            return CO_E_CLASSSTRING;
        b[ord[i]] = (BYTE)(h << 4 | l);
        s += 2;
    }
    return *s == '}' ? S_OK : CO_E_CLASSSTRING;
}
HRES API StringFromCLSID(const GUID16 FAR *id, char FAR * FAR *ps)
{
    char FAR *s = (char FAR *)m_alloc(0, 40);
    *ps = s;
    if (!s)
        return E_OUTOFMEMORY;
    ole_gstr(id, s);
    return S_OK;
}
HRES API CLSIDFromString(LPCSTR s, GUID16 FAR *id) { return g_parse(s, id); }
HRES API IIDFromString(LPCSTR s, GUID16 FAR *id) { return g_parse(s, id); }
short API StringFromGUID2(const GUID16 FAR *id, char FAR *s, short n)
{
    static char b[40];
    if (n < 39)
        return 0;
    ole_gstr(id, b);
    fstrncpy(s, b, n);
    return 39;
}
HRES API ResultFromScode(DWORD sc) { return sc & 0x800FFFFFUL; }
DWORD API GetScode(HRES r) { return r & 0x800FFFFFUL; }
HRES API PropagateResult(HRES r, DWORD sc) { (void)r; return sc & 0x800FFFFFUL; }
HRES API CoRegisterMessageFilter(PUNK f, PUNK FAR *old)
{
    (void)f;
    if (old) *old = 0;
    return S_OK;
}
DWORD API CoGetCurrentProcess(void) { return cur_task + 1; }
HRES API CoLockObjectExternal(PUNK o, BOOL lock, BOOL last)
{
    (void)o; (void)lock; (void)last;
    return S_OK;
}

/* FILETIME (100 ns seit 1.1.1601) <-> DOS-Datum/-Zeit: 64 Bit in vier
   Worten, Rechnung nur mit 16 x 16 Bit (keine Laufzeithilfen) */
static void q_mul(WORD q[4], WORD m, WORD a)
{
    WORD i;
    DWORD c = a;
    for (i = 0; i < 4; i++) {
        c += (DWORD)q[i] * m;
        q[i] = LOWORD(c);
        c >>= 16;
    }
}
static WORD q_div(WORD q[4], WORD d)            /* -> Rest */
{
    short i;
    DWORD r = 0;
    for (i = 3; i >= 0; i--) {
        r = r << 16 | q[i];
        q[i] = (WORD)(r / d);
        r %= d;
    }
    return (WORD)r;
}
static BYTE leap(WORD y) { return !(y & 3) && (y % 100 || !(y % 400)); }
static const WORD __far mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
BOOL API CoDosDateTimeToFileTime(WORD date, WORD time, DWORD FAR *ft)
{
    static WORD q[4];
    WORD y = 1980 + (date >> 9), m = (date >> 5) & 15, d = date & 31, i;
    DWORD days = 0;
    if (m < 1 || m > 12 || d < 1)
        return 0;
    for (i = 1601; i < y; i++)
        days += 365 + leap(i);
    for (i = 1; i < m; i++)
        days += mdays[i - 1] + (i == 2 && leap(y));
    days += d - 1;
    q[0] = LOWORD(days); q[1] = HIWORD(days); q[2] = q[3] = 0;
    q_mul(q, 24, time >> 11);
    q_mul(q, 60, (time >> 5) & 63);
    q_mul(q, 60, (time & 31) * 2);
    q_mul(q, 10000, 0);
    q_mul(q, 1000, 0);
    ft[0] = MAKELONG(q[0], q[1]);
    ft[1] = MAKELONG(q[2], q[3]);
    return 1;
}
BOOL API CoFileTimeToDosDateTime(const DWORD FAR *ft, WORD FAR *date, WORD FAR *time)
{
    static WORD q[4];
    WORD s, mi, h, y = 1601, m = 0, dl;
    DWORD days;
    q[0] = LOWORD(ft[0]); q[1] = HIWORD(ft[0]); q[2] = LOWORD(ft[1]); q[3] = HIWORD(ft[1]);
    q_div(q, 10000);
    q_div(q, 1000);
    s = q_div(q, 60);
    mi = q_div(q, 60);
    h = q_div(q, 24);
    days = MAKELONG(q[0], q[1]);
    while (days >= (DWORD)(365 + leap(y))) {
        days -= 365 + leap(y);
        y++;
    }
    while ((dl = mdays[m] + (m == 1 && leap(y))) <= days) {
        days -= dl;
        m++;
    }
    if (y < 1980 || y > 2107)
        return 0;
    *date = (y - 1980) << 9 | (m + 1) << 5 | ((WORD)days + 1);
    *time = h << 11 | mi << 5 | s / 2;
    return 1;
}
HRES API CoFileTimeNow(DWORD FAR *ft)
{
    static WORD dt[2];                          /* DS (SS != DS)         */
    DosGetDateTime(dt);
    CoDosDateTimeToFileTime(dt[0], dt[1], ft);
    return S_OK;
}

/* ========================= OLE2 ====================================== */
DWORD API OleBuildVersion(void) { return 23UL << 16 | 824; }
HRES API OleInitialize(PUNK m) { return CoInitialize(m); }
void API OleUninitialize(void) { CoUninitialize(); }

static HRES no_obj(void FAR * FAR *pv, const char __far *what)
{
    if (pv) *pv = 0;
    if (w16_trace)
        ole_log(what);
    return E_NOTIMPL;
}
HRES API OleQueryLinkFromData(PUNK d) { (void)d; return S_FALSE; }
HRES API OleQueryCreateFromData(PUNK d) { (void)d; return S_FALSE; }
HRES API OleCreateFromData(PUNK d, const GUID16 FAR *i, DWORD r, void FAR *f, PUNK cs, PUNK st,
                           void FAR * FAR *pv)
{ (void)d; (void)i; (void)r; (void)f; (void)cs; (void)st; return no_obj(pv, "OLE2: OleCreateFromData"); }
HRES API OleCreateLinkFromData(PUNK d, const GUID16 FAR *i, DWORD r, void FAR *f, PUNK cs, PUNK st,
                               void FAR * FAR *pv)
{ (void)d; (void)i; (void)r; (void)f; (void)cs; (void)st; return no_obj(pv, "OLE2: OleCreateLinkFromData"); }
HRES API OleCreateStaticFromData(PUNK d, const GUID16 FAR *i, DWORD r, void FAR *f, PUNK cs, PUNK st,
                                 void FAR * FAR *pv)
{ (void)d; (void)i; (void)r; (void)f; (void)cs; (void)st; return no_obj(pv, "OLE2: OleCreateStaticFromData"); }
HRES API Ole2Create(const GUID16 FAR *c, const GUID16 FAR *i, DWORD r, void FAR *f, PUNK cs, PUNK st,
                   void FAR * FAR *pv)
{ (void)c; (void)i; (void)r; (void)f; (void)cs; (void)st; return no_obj(pv, "OLE2: OleCreate"); }
HRES API Ole2CreateFromFile(const GUID16 FAR *c, LPCSTR fn, const GUID16 FAR *i, DWORD r, void FAR *f,
                           PUNK cs, PUNK st, void FAR * FAR *pv)
{ (void)c; (void)fn; (void)i; (void)r; (void)f; (void)cs; (void)st; return no_obj(pv, "OLE2: OleCreateFromFile"); }
HRES API OleCreateLinkToFile(LPCSTR fn, const GUID16 FAR *i, DWORD r, void FAR *f, PUNK cs, PUNK st,
                             void FAR * FAR *pv)
{ (void)fn; (void)i; (void)r; (void)f; (void)cs; (void)st; return no_obj(pv, "OLE2: OleCreateLinkToFile"); }
HRES API OleLoad(PUNK st, const GUID16 FAR *i, PUNK cs, void FAR * FAR *pv)
{ (void)st; (void)i; (void)cs; return no_obj(pv, "OLE2: OleLoad"); }
HRES API OleRun(PUNK o) { (void)o; return S_OK; }
BOOL API OleIsRunning(PUNK o) { (void)o; return 0; }
HRES API OleLockRunning(PUNK o, BOOL l, BOOL c) { (void)o; (void)l; (void)c; return S_OK; }
HRES API MkParseDisplayName(PUNK bc, LPCSTR s, DWORD FAR *eaten, void FAR * FAR *pm)
{ (void)bc; (void)s; if (eaten) *eaten = 0; return no_obj(pm, "OLE2: MkParseDisplayName"); }
HRES API Ole2SaveToStream(PUNK ps, PUNK st) { (void)ps; (void)st; return E_NOTIMPL; }
HRES API CreateBindCtx(DWORD r, void FAR * FAR *pv) { (void)r; return no_obj(pv, "OLE2: CreateBindCtx"); }
HRES API CreateItemMoniker(LPCSTR d, LPCSTR it, void FAR * FAR *pv) { (void)d; (void)it; return no_obj(pv, "OLE2: CreateItemMoniker"); }
HRES API CreateFileMoniker(LPCSTR fn, void FAR * FAR *pv) { (void)fn; return no_obj(pv, "OLE2: CreateFileMoniker"); }
HRES API CreateGenericComposite(PUNK a, PUNK b, void FAR * FAR *pv) { (void)a; (void)b; return no_obj(pv, "OLE2: CreateGenericComposite"); }
HRES API GetRunningObjectTable(DWORD r, void FAR * FAR *pv) { (void)r; return no_obj(pv, "OLE2: GetRunningObjectTable"); }

/* STGMEDIUM: tymed (DWORD), Handle/Zeiger (DWORD), pUnkForRelease */
struct stgm { DWORD tymed; DWORD h; PUNK rel; };
void API ReleaseStgMedium(struct stgm FAR *m)
{
    if (!m)
        return;
    if (m->rel)
        meth(m->rel, 2, 2);                     /* Release               */
    else if (m->tymed == 1 && LOWORD(m->h))     /* TYMED_HGLOBAL         */
        GlobalFree(LOWORD(m->h));
    else if (m->tymed == 2 && m->h)             /* TYMED_FILE: Name      */
        m_free(0, (void FAR *)m->h);
    else if ((m->tymed == 4 || m->tymed == 8) && m->h)  /* IStream/IStorage */
        meth((PUNK)m->h, 2, 2);
    m->tymed = 0;
    m->h = 0;
}
HRES API DoDragDrop(PUNK d, PUNK s, DWORD ok, DWORD FAR *eff)
{
    (void)d; (void)s; (void)ok;
    if (eff) *eff = 0;
    return DRAGDROP_S_CANCEL;
}
HRES API RegisterDragDrop(HWND h, PUNK t) { (void)h; (void)t; return S_OK; }
HRES API RevokeDragDrop(HWND h) { (void)h; return S_OK; }
HRES API CreateOleAdviseHolder(void FAR * FAR *pv) { return no_obj(pv, "OLE2: CreateOleAdviseHolder"); }
HRES API CreateDataAdviseHolder(void FAR * FAR *pv) { return no_obj(pv, "OLE2: CreateDataAdviseHolder"); }
WORD API OleCreateMenuDescriptor(WORD menu, void FAR *w) { (void)menu; (void)w; return 0; }
HRES API OleSetMenuDescriptor(WORD hm, HWND fr, HWND act, PUNK f, PUNK a)
{ (void)hm; (void)fr; (void)act; (void)f; (void)a; return S_OK; }
HRES API OleDestroyMenuDescriptor(WORD hm) { (void)hm; return S_OK; }
HRES API OleSetClipboard(PUNK d) { (void)d; return CLIPBRD_E_CANT_OPEN; }
HRES API OleGetClipboard(void FAR * FAR *pv) { return no_obj(pv, "OLE2: OleGetClipboard"); }
HRES API OleFlushClipboard(void) { return S_OK; }
HRES API OleIsCurrentClipboard(PUNK d) { (void)d; return S_FALSE; }
/* Kopie eines Datenblocks (Metadatei-/Bitmap-Formate gibt es hier nur
   als globale Bloecke; GDI-Griffe werden nicht kopiert -> 0) */
WORD API OleDuplicateData(WORD h, WORD cf, WORD fl)
{
    DWORD n;
    WORD d;
    if (!h || cf == 2 || cf == 9)               /* CF_BITMAP, CF_PALETTE */
        return 0;
    n = GlobalSize(h);
    if (!n || (d = GlobalAlloc(fl ? fl : 0x0002, n)) == 0)
        return 0;
    hmemcpy((void FAR *)GlobalLock(d), (void FAR *)GlobalLock(h), n);
    return d;
}
WORD API OleGetIconOfClass(const GUID16 FAR *c, LPCSTR l, BOOL tl) { (void)c; (void)l; (void)tl; return 0; }
WORD API OleGetIconOfFile(LPCSTR f, BOOL tl) { (void)f; (void)tl; return 0; }
WORD API OleMetaFilePictFromIconAndLabel(WORD ic, LPCSTR l, LPCSTR f, WORD i)
{ (void)ic; (void)l; (void)f; (void)i; return 0; }
HRES API OleSetContainedObject(PUNK o, BOOL c) { (void)o; (void)c; return S_OK; }
HRES API OleTranslateAccelerator(PUNK f, void FAR *fi, MSG FAR *m) { (void)f; (void)fi; (void)m; return S_FALSE; }
BOOL API IsAccelerator(WORD ha, short n, MSG FAR *m, WORD FAR *cmd) { (void)ha; (void)n; (void)m; if (cmd) *cmd = 0; return 0; }

/* STORAGE, Verbunddateien und Speicherstroeme: gui/stg.c;
   Anmeldung der Klassen (ProgID, TreatAs, OleReg*): gui/olereg.c */
