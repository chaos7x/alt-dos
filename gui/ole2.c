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
 * Klassen in der Registrierung in gui/olereg.c, Einbetten in gui/oledh.c,
 * Zwischenablage in gui/oleclip.c, Moniker in gui/olemon.c, Verknuepfungen
 * in gui/oledh.c, Ziehen und Ablegen in gui/oleclip.c, das gemeinsame
 * Menue der In-Place-Aktivierung in gui/oleip.c. Was fehlt, meldet
 * "nicht vorhanden" mit den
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
void FAR *odisp_data(int typelib, WORD ord);    /* odisp.c */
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
    if (!fstricmp(mod, "OLE2DISP"))
        return odisp_data(0, ord);
    if (!fstricmp(mod, "TYPELIB"))
        return odisp_data(1, ord);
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

static BYTE ole_init[NWT];                      /* CoInitialize-Zaehler je Task */

/* ======================= COMPOBJ ===================================== */
DWORD API CoBuildVersion(void) { return 23UL << 16 | 824; }
/* je Task wie OLE 2: S_FALSE nur, wenn dieselbe Task schon eingerichtet
   hat (Excel 5 meldet sonst "OLE nicht moeglich", wenn Word schon laeuft) */
HRES API CoInitialize(PUNK m)
{
    (void)m;
    if (cur_task < 0 || cur_task >= NWT)
        return S_OK;
    return ++ole_init[cur_task] > 1 ? S_FALSE : S_OK;
}
void API CoUninitialize(void)
{
    if (cur_task >= 0 && cur_task < NWT && ole_init[cur_task])
        ole_init[cur_task]--;
}
HRES API CoGetMalloc(DWORD ctx, PUNK FAR *pm)
{
    (void)ctx;
    *pm = (PUNK)&mobj;
    return S_OK;
}

/* Klassenregister: was ein Programm mit CoRegisterClassObject anbietet */
#define NCLS 16
static const char __far s_creg[] = "OLE: Klasse angemeldet ";
static struct { GUID16 id; PUNK f; int task; } __far creg[NCLS];
HRES API CoRegisterClassObject(const GUID16 FAR *id, PUNK f, DWORD ctx, DWORD fl, DWORD FAR *reg)
{
    WORD i;
    /* im eigenen Prozess immer mehrfach: SINGLEUSE lehnt OLE ab */
    if (ctx == 1 && !fl) {
        if (reg) *reg = 0;
        return E_INVALIDARG;
    }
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
    {
        WORD w[2];
        char g[40];
        ole_meth(f, 1, 2, w);                   /* wie OLE 2: AddRef      */
        ole_gstr(id, g);
        glogfs(s_creg, g);
    }
    return S_OK;
}
void ole_task_end(int t)
{
    WORD i;
    if (t >= 0 && t < NWT)
        ole_init[t] = 0;
    for (i = 0; i < NCLS; i++)
        if (creg[i].f && creg[i].task == t)
            creg[i].f = 0;
    ole_clip_task_end(t);
    ole_drag_task_end(t);
    ole_mon_task_end(t);
    ole_ip_task_end(t);
    ole_xtask_end(t);
    ole_stg_task_end(t);
}
HRES API CoRevokeClassObject(DWORD reg)
{
    if (!reg || reg > NCLS || !creg[(WORD)reg - 1].f)
        return E_INVALIDARG;
    {
        PUNK f = creg[(WORD)reg - 1].f;
        WORD w[2];
        creg[(WORD)reg - 1].f = 0;
        if (creg[(WORD)reg - 1].task == cur_task)
            ole_meth(f, 2, 2, w);               /* Release                */
    }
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
HRES API CoGetTreatAsClass(const GUID16 FAR *id, GUID16 FAR *neu);  /* olereg.c */
#define CO_E_SERVER_EXEC_FAILURE 0x80080005UL
/* lebt noch eine Task mit dieser Instanz? */
static int inst_alive(WORD hi)
{
    int k;
    for (k = 0; k < NWT; k++)
        if (wt[k].used && wt[k].hinst == hi)
            return 1;
    return 0;
}
HRES API CoGetClassObject(const GUID16 FAR *id, DWORD ctx, void FAR *res, const GUID16 FAR *iid,
                          void FAR * FAR *pv)
{
    int i;
    char b[144];
    GUID16 neu;
    (void)res;
    if (!pv || !id)
        return E_INVALIDARG;
    *pv = 0;
    if (CoGetTreatAsClass(id, &neu) == S_OK)    /* "Behandeln als"       */
        id = &neu;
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
        WORD hi, n = fstrlen(b);
        fstrncpy(b + n, " /Embedding", sizeof(b) - n);
        glogfs("OLE: starte ", b);
        if ((hi = WinExec(b, 1)) < 32)
            return CO_E_SERVER_EXEC_FAILURE;
        /* warten, solange der Server lebt (Excel 5 braucht auf langsamen
           Rechnern lange bis CoRegisterClassObject), hoechstens 3 min */
        t0 = GetTickCount();
        while ((i = creg_find(id)) < 0 && GetTickCount() - t0 < 180000UL && inst_alive(hi))
            user_sent_wait(cur_task);
        if (i < 0)
            glogfn("OLE: Server meldet keine Klasse, Zeit (16 ms) ", (WORD)((GetTickCount() - t0) >> 4));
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
/* wie OLE 2: auch eine ProgID ist gueltig ("Excel.Sheet.5" - Word 6
   reicht beim Einfuegen eines Objekts den Namen aus der Liste weiter) */
HRES API CLSIDFromProgID(LPCSTR prog, GUID16 FAR *id);
HRES API CLSIDFromString(LPCSTR s, GUID16 FAR *id)
{
    static BYTE tief;                           /* ProgID -> CLSID nur einmal */
    HRES r = g_parse(s, id);
    if (r == CO_E_CLASSSTRING && s && *s != '{' && !tief) {
        tief = 1;
        r = CLSIDFromProgID(s, id);
        tief = 0;
    }
    return r;
}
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
    WORD dt[2];
    gui_now(dt);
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
HRES API OleCreateStaticFromData(PUNK d, const GUID16 FAR *i, DWORD r, void FAR *f, PUNK cs, PUNK st,
                                 void FAR * FAR *pv)
{ (void)d; (void)i; (void)r; (void)f; (void)cs; (void)st; return no_obj(pv, "OLE2: OleCreateStaticFromData"); }
/* STGMEDIUM: tymed (DWORD), Handle/Zeiger (DWORD), pUnkForRelease */
struct stgm { DWORD tymed; DWORD h; PUNK rel; };
WORD API OpenFile(LPCSTR name, BYTE FAR *of, WORD st);
BOOL API DeleteObject(HGDIOBJ o);
void API ReleaseStgMedium(struct stgm FAR *m)
{
    if (!m)
        return;
    if (m->tymed == 4 || m->tymed == 8) {       /* IStream/IStorage: immer */
        if (m->h)
            meth((PUNK)m->h, 2, 2);
        if (m->rel)
            meth(m->rel, 2, 2);
    } else if (m->rel)
        meth(m->rel, 2, 2);                     /* Release               */
    else if (m->tymed == 1 && LOWORD(m->h))     /* TYMED_HGLOBAL         */
        GlobalFree(LOWORD(m->h));
    else if (m->tymed == 2 && m->h) {           /* TYMED_FILE: Datei, Name */
        static BYTE __far of[136];
        OpenFile((LPCSTR)m->h, of, 0x0200);     /* OF_DELETE             */
        m_free(0, (void FAR *)m->h);
    } else if (m->tymed == 16 && LOWORD(m->h))  /* TYMED_GDI             */
        DeleteObject(LOWORD(m->h));
    else if (m->tymed == 32 && LOWORD(m->h)) {    /* TYMED_MFPICT: Bild + Block */
        short FAR *mp = (short FAR *)GlobalLock(LOWORD(m->h));
        if (mp && mp[3])
            GlobalFree((WORD)mp[3]);
        GlobalFree(LOWORD(m->h));
    }
    m->tymed = 0;
    m->h = 0;
    m->rel = 0;
}
short   API GetObject(HGDIOBJ o, short n, void FAR *buf);
WORD    API GetPaletteEntries(WORD h, WORD i, WORD n, void FAR *p);
HGDIOBJ API CreatePalette(const void FAR *lp);
HGDIOBJ API CreateBitmap(short w, short h, WORD pl, WORD bpp, const void FAR *bits);
LONG    API GetBitmapBits(HGDIOBJ h, LONG n, void FAR *p);
LONG    API SetBitmapBits(HGDIOBJ h, DWORD n, const void FAR *p);
HGDIOBJ API CopyMetaFile(HGDIOBJ h, LPCSTR fn);
static WORD bmp_dup(WORD h)
{
    short b[7];                                 /* BITMAP                */
    DWORD n;
    WORD d, m;
    if (GetObject(h, 14, b) != 14)
        return 0;
    d = CreateBitmap(b[1], b[2], ((BYTE FAR *)&b[4])[0], ((BYTE FAR *)&b[4])[1], 0);
    n = (DWORD)(WORD)b[3] * (WORD)b[2] * ((BYTE FAR *)&b[4])[0];
    if (d && (m = GlobalAlloc(0x0002, n)) != 0) {
        void FAR *p = (void FAR *)GlobalLock(m);
        GetBitmapBits(h, n, p);
        SetBitmapBits(d, n, p);
        GlobalFree(m);
        return d;
    }
    if (d)
        DeleteObject(d);
    return 0;
}
static WORD pal_dup(WORD h)
{
    WORD n = 0, m, d;
    WORD FAR *p;
    if (GetObject(h, 2, &n) != 2 || !n || n > 256)
        return 0;
    if ((m = GlobalAlloc(0x0042, 4 + n * 4)) == 0)
        return 0;
    p = (WORD FAR *)GlobalLock(m);
    p[0] = 0x300;
    p[1] = n;
    GetPaletteEntries(h, 0, n, p + 2);
    d = CreatePalette(p);
    GlobalFree(m);
    return d;
}
/* Kopie eines Datenblocks; Bitmaps und Paletten als GDI-Objekt, bei
   CF_METAFILEPICT auch die Metadatei selbst */
WORD API OleDuplicateData(WORD h, WORD cf, WORD fl)
{
    DWORD n;
    WORD d;
    if (!h)
        return 0;
    if (cf == 2)
        return bmp_dup(h);
    if (cf == 9)
        return pal_dup(h);
    n = GlobalSize(h);
    if (!n || (d = GlobalAlloc(fl ? fl : 0x0002, n)) == 0)
        return 0;
    hmemcpy((void FAR *)GlobalLock(d), (void FAR *)GlobalLock(h), n);
    if (cf == 3) {
        WORD FAR *mp = (WORD FAR *)GlobalLock(d);
        if (mp[3] && (mp[3] = CopyMetaFile(mp[3], 0)) == 0) {
            GlobalFree(d);
            return 0;
        }
    }
    return d;
}
WORD API OleGetIconOfClass(const GUID16 FAR *c, LPCSTR l, BOOL tl) { (void)c; (void)l; (void)tl; return 0; }
WORD API OleGetIconOfFile(LPCSTR f, BOOL tl) { (void)f; (void)tl; return 0; }
WORD API OleMetaFilePictFromIconAndLabel(WORD ic, LPCSTR l, LPCSTR f, WORD i)
{ (void)ic; (void)l; (void)f; (void)i; return 0; }

/* STORAGE, Verbunddateien und Speicherstroeme: gui/stg.c;
   Anmeldung der Klassen (ProgID, TreatAs, OleReg*): gui/olereg.c */
