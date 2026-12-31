/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE 2 Stufe 2: Anmeldung der Klassen in der Registrierung
 * (HKEY_CLASSES_ROOT, gui/reg.c; Eintraege bringen die Programme als .REG
 * mit, z. B. OLE2.REG, EXCEL5.REG, "GUI /REG").
 *
 * COMPOBJ: CLSIDFromProgID, ProgIDFromCLSID, CoGetTreatAsClass,
 * CoTreatAsClass, CoIsOle1Class. OLE2: GetClassFile, OleRegGetUserType,
 * OleRegGetMiscStatus, OleRegEnumVerbs (IEnumOLEVERB).
 *
 * Herkunft: Schluessel und Verhalten nach der Dokumentation des OLE-2-SDK
 * (CLSID\{..}\ProgID, \TreatAs, \AuxUserType\n, \MiscStatus[\Aspekt],
 * \Verb\n = "Name,Menueflags,Attribute", \Ole1Class), nachgelesen in
 * Wine-20020228 dlls/ole32/compobj.c und ole2.c (X11-Lizenz). Code eigen.
 */
#include "gui.h"
#include "ole2.h"

LONG API RegOpenKey(DWORD key, LPCSTR sub, DWORD FAR *res);
LONG API RegCloseKey(DWORD key);
LONG API RegDeleteKey(DWORD key, LPCSTR sub);
LONG API RegSetValue(DWORD key, LPCSTR sub, DWORD type, LPCSTR val, DWORD n);
LONG API RegQueryValue(DWORD key, LPCSTR sub, LPSTR val, LONG FAR *n);
LONG API RegEnumKey(DWORD key, DWORD i, LPSTR buf, DWORD n);
HRES API StgIsStorageFile(LPCSTR fn);
HRES API StgOpenStorage(LPCSTR fn, PUNK pri, DWORD mode, void FAR *snb, DWORD r, void FAR * FAR *pp);
HRES API ReadClassStg(PUNK st, GUID16 FAR *c);

#define HKCR                  1UL
#define REGDB_E_KEYMISSING    0x80040152UL
#define OLEOBJ_E_NOVERBS      0x80040180UL
#define MK_E_INVALIDEXTENSION 0x800401E6UL

static char kb[160];                            /* Schluesselpfad    */
static char vb[260];                            /* Wert              */

/* "CLSID\{...}" + Anhang nach kb; gibt die Laenge ohne Anhang */
static WORD ck(const GUID16 FAR *c, const char __far *tail)
{
    WORD n;
    fstrncpy(kb, "CLSID\\", sizeof(kb));
    n = 6 + ole_gstr(c, kb + 6);
    if (tail)
        fstrncpy(kb + n, tail, sizeof(kb) - n);
    return n;
}
/* Standardwert von kb nach vb; 0: vorhanden */
static LONG qv(void)
{
    LONG n = sizeof(vb);
    vb[0] = 0;
    return RegQueryValue(HKCR, kb, vb, &n);
}
static int known(const GUID16 FAR *c)
{
    DWORD h;
    ck(c, 0);
    if (RegOpenKey(HKCR, kb, &h))
        return 0;
    RegCloseKey(h);
    return 1;
}
static char FAR *dupv(void)
{
    WORD n = fstrlen(vb) + 1;
    char FAR *s = (char FAR *)ole_malloc(n);
    if (s)
        fstrncpy(s, vb, n);
    return s;
}
static long num(const char FAR *s)
{
    long v = 0;
    int neg = 0;
    while (*s == ' ')
        s++;
    if (*s == '-') {
        neg = 1;
        s++;
    }
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    return neg ? -v : v;
}

HRES API CLSIDFromProgID(LPCSTR prog, GUID16 FAR *id)
{
    WORD n;
    if (!id)
        return E_INVALIDARG;
    fmemset(id, 0, sizeof(GUID16));
    if (!prog || !*prog || (n = fstrlen(prog)) > sizeof(kb) - 8)
        return CO_E_CLASSSTRING;
    fstrncpy(kb, prog, sizeof(kb));
    fstrncpy(kb + n, "\\CLSID", sizeof(kb) - n);
    if (qv() || CLSIDFromString(vb, id)) {
        fmemset(id, 0, sizeof(GUID16));
        return CO_E_CLASSSTRING;
    }
    return S_OK;
}
HRES API ProgIDFromCLSID(const GUID16 FAR *id, char FAR * FAR *ps)
{
    if (!ps)
        return E_INVALIDARG;
    *ps = 0;
    if (!id || !known(id))
        return REGDB_E_CLASSNOTREG;
    ck(id, "\\ProgID");
    if (qv() || !vb[0])
        return REGDB_E_KEYMISSING;
    return (*ps = dupv()) != 0 ? S_OK : E_OUTOFMEMORY;
}
HRES API CoGetTreatAsClass(const GUID16 FAR *a, GUID16 FAR *b)
{
    if (!a || !b)
        return E_INVALIDARG;
    fmemcpy(b, a, sizeof(GUID16));
    ck(a, "\\TreatAs");
    if (qv() || CLSIDFromString(vb, b)) {
        fmemcpy(b, a, sizeof(GUID16));
        return S_FALSE;
    }
    return S_OK;
}
HRES API CoTreatAsClass(const GUID16 FAR *a, const GUID16 FAR *b)
{
    static const GUID16 __far nul;
    if (!a)
        return E_INVALIDARG;
    if (!known(a))
        return REGDB_E_CLASSNOTREG;
    ck(a, "\\TreatAs");
    if (!b || !ole_gcmp(b, &nul) || !ole_gcmp(a, b)) {
        RegDeleteKey(HKCR, kb);
        return S_OK;
    }
    ole_gstr(b, vb);
    return RegSetValue(HKCR, kb, 1, vb, fstrlen(vb)) ? REGDB_E_READREGDB : S_OK;
}
BOOL API CoIsOle1Class(const GUID16 FAR *id)
{
    /* die Nummer selbst sagt es: {0003nnnn-0000-0000-C000-000000000046} */
    return id && HIWORD(id->d1) == 3 && !id->d2 && !id->d3 && id->d4[0] == 0xC0 && !id->d4[1]
        && !id->d4[2] && !id->d4[3] && !id->d4[4] && !id->d4[5] && !id->d4[6] && id->d4[7] == 0x46;
}
/* Verbunddatei: Klasse aus dem Stamm; sonst ueber die Endung
   (.ext -> ProgID -> CLSID), wie im OLE-2-SDK beschrieben */
HRES API GetClassFile(LPCSTR fn, GUID16 FAR *c)
{
    void FAR *st = 0;
    WORD w[4];
    HRES r;
    LPCSTR e = 0, p;
    if (!fn || !c)
        return E_INVALIDARG;
    fmemset(c, 0, sizeof(GUID16));
    if (StgIsStorageFile(fn) == S_OK) {
        r = StgOpenStorage(fn, 0, 0x40UL, 0, 0, &st);  /* READ | DENY_NONE */
        if (r)
            return r;
        r = ReadClassStg(st, c);
        ole_meth(st, 2, 2, w);
        return r;
    }
    for (p = fn; *p; p++)
        if (*p == '.')
            e = p;
        else if (*p == '\\' || *p == '/' || *p == ':')
            e = 0;
    if (!e || fstrlen(e) > 40)
        return MK_E_INVALIDEXTENSION;
    fstrncpy(kb, e, sizeof(kb));
    if (qv() || !vb[0])
        return MK_E_INVALIDEXTENSION;
    fstrncpy(kb, vb, sizeof(kb));               /* ProgID                */
    return CLSIDFromProgID(kb, c) ? MK_E_INVALIDEXTENSION : S_OK;
}

/* USERCLASSTYPE_FULL 1, _SHORT 2, _APPNAME 3: Kurzformen unter
   AuxUserType\n, sonst der volle Name (Standardwert von CLSID\{..}) */
HRES API OleRegGetUserType(const GUID16 FAR *c, DWORD form, char FAR * FAR *s)
{
    static char t[] = "\\AuxUserType\\0";
    if (!s)
        return E_INVALIDARG;
    *s = 0;
    if (!c || !known(c))
        return REGDB_E_CLASSNOTREG;
    vb[0] = 0;
    if (form > 1 && form < 10) {
        t[sizeof(t) - 2] = (char)('0' + (WORD)form);
        ck(c, t);
        qv();
    }
    if (!vb[0]) {
        ck(c, 0);
        if (qv() || !vb[0])
            return REGDB_E_READREGDB;
    }
    return (*s = dupv()) != 0 ? S_OK : E_OUTOFMEMORY;
}
HRES API OleRegGetMiscStatus(const GUID16 FAR *c, DWORD asp, DWORD FAR *st)
{
    WORD n;
    if (!st)
        return E_INVALIDARG;
    *st = 0;
    if (!c || !known(c))
        return REGDB_E_CLASSNOTREG;
    n = ck(c, "\\MiscStatus\\");
    {                                           /* Aspekt dezimal anhaengen */
        char d[12];
        WORD i = 0, j;
        DWORD v = asp;
        do {
            d[i++] = (char)('0' + (WORD)(v % 10));
            v /= 10;
        } while (v && i < sizeof(d));
        n += 12;
        for (j = 0; j < i; j++)
            kb[n + j] = d[i - 1 - j];
        kb[n + i] = 0;
    }
    if (!qv() && vb[0]) {
        *st = (DWORD)num(vb);
        return S_OK;
    }
    ck(c, "\\MiscStatus");
    if (!qv() && vb[0])
        *st = (DWORD)num(vb);
    return S_OK;
}

/* ---- IEnumOLEVERB: Unterschluessel von CLSID\{..}\Verb der Reihe nach.
   OLEVERB (16 Bit): lVerb, lpszVerbName (Task-IMalloc, der Rufer gibt
   ihn frei), fuFlags, grfAttribs - 16 Byte ---- */
struct ev {
    const void __far *vt;
    WORD refs;
    WORD pos;
    GUID16 cls;
};
typedef struct ev FAR *EV;
static HRES APIC v_qi(EV o, const GUID16 FAR *r, void FAR * FAR *pv);
static DWORD APIC v_addref(EV o) { return ++o->refs; }
static DWORD APIC v_release(EV o)
{
    if (--o->refs)
        return o->refs;
    ole_mfree(o);
    return 0;
}
static HRES APIC v_next(EV o, DWORD celt, BYTE FAR *rg, DWORD FAR *got)
{
    DWORD k = 0, h;
    static char nm[16];
    WORD n;
    char FAR *a, FAR *b;
    if (got)
        *got = 0;
    ck(&o->cls, "\\Verb");
    if (RegOpenKey(HKCR, kb, &h))
        return S_FALSE;
    while (k < celt && !RegEnumKey(h, o->pos, nm, sizeof(nm))) {
        LONG l = sizeof(vb);
        o->pos++;
        vb[0] = 0;
        if (RegQueryValue(h, nm, vb, &l))
            continue;
        for (a = vb; *a && *a != ','; a++)
            ;
        b = a;
        if (*b == ',')
            for (b++; *b && *b != ','; b++)
                ;
        n = a - vb;
        *(long FAR *)rg = num(nm);
        *(DWORD FAR *)(rg + 8) = *a ? (DWORD)num(a + 1) : 0;
        *(DWORD FAR *)(rg + 12) = *b ? (DWORD)num(b + 1) : 0;
        *a = 0;
        if ((*(char FAR * FAR *)(rg + 4) = (char FAR *)ole_malloc(n + 1)) != 0)
            fstrncpy(*(char FAR * FAR *)(rg + 4), vb, n + 1);
        rg += 16;
        k++;
    }
    RegCloseKey(h);
    if (got)
        *got = k;
    return k == celt ? S_OK : S_FALSE;
}
static HRES APIC v_skip(EV o, DWORD celt)
{
    DWORD h;
    static char nm[16];
    ck(&o->cls, "\\Verb");
    if (RegOpenKey(HKCR, kb, &h))
        return S_FALSE;
    while (celt && !RegEnumKey(h, o->pos, nm, sizeof(nm))) {
        o->pos++;
        celt--;
    }
    RegCloseKey(h);
    return celt ? S_FALSE : S_OK;
}
static HRES APIC v_reset(EV o) { o->pos = 0; return S_OK; }
static HRES APIC v_clone(EV o, void FAR * FAR *pp);
#define FP(f) ((void (__far *)())(f))
static void (__far * const __far verb_vt[])() = {
    FP(v_qi), FP(v_addref), FP(v_release), FP(v_next), FP(v_skip), FP(v_reset), FP(v_clone)
};
static EV v_new(const GUID16 FAR *c, WORD pos)
{
    EV o = (EV)ole_malloc(sizeof(struct ev));
    if (!o)
        return 0;
    o->vt = (const void __far *)verb_vt;
    o->refs = 1;
    o->pos = pos;
    fmemcpy(&o->cls, c, sizeof(GUID16));
    return o;
}
static HRES APIC v_qi(EV o, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (!pv)
        return E_INVALIDARG;
    if (ole_isiid(r, IID_IUNKNOWN) || ole_isiid(r, 0x0104)) {  /* IEnumOLEVERB */
        o->refs++;
        *pv = o;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static HRES APIC v_clone(EV o, void FAR * FAR *pp)
{
    if (!pp)
        return E_INVALIDARG;
    return (*pp = v_new(&o->cls, o->pos)) != 0 ? S_OK : E_OUTOFMEMORY;
}
HRES API OleRegEnumVerbs(const GUID16 FAR *c, void FAR * FAR *pv)
{
    DWORD h;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (!c || !known(c))
        return REGDB_E_CLASSNOTREG;
    ck(c, "\\Verb");
    if (RegOpenKey(HKCR, kb, &h))
        return OLEOBJ_E_NOVERBS;
    if (RegEnumKey(h, 0, vb, 16)) {
        RegCloseKey(h);
        return OLEOBJ_E_NOVERBS;
    }
    RegCloseKey(h);
    return (*pv = v_new(c, 0)) != 0 ? S_OK : E_OUTOFMEMORY;
}
