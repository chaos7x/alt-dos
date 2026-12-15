/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE 2: Benachrichtigungshalter fuer Server (OLE2.DLL
 * CreateOleAdviseHolder 38, CreateDataAdviseHolder 39). Ein Server wie
 * Excel 5 legt damit die Senken ab, die ihm IOleObject::Advise und
 * IDataObject::DAdvise bringen, und laesst sie ueber SendOnSave/
 * SendOnClose/SendOnDataChange benachrichtigen - ohne die Halter
 * scheitern beide Advise mit E_OUTOFMEMORY, und Word 6 lehnt dann die
 * In-Place-Aktivierung ab (CanInPlaceActivate S_FALSE).
 *
 * Verhalten nachgelesen in wine-20020228 dlls/ole32/oleobj.c (LGPL,
 * OleAdviseHolderImpl, DataAdviseHolder): Verbindung = Platz + 1,
 * ADVF_PRIMEFIRST meldet gleich, ADVF_ONLYONCE loest nach der ersten
 * Meldung, ADVF_NODATA meldet ohne Daten. Hier neu geschrieben fuer 16
 * Bit: Methoden cdecl mit dem Objekt vorn, Senken anderer Tasks kommen
 * als Stellvertreter aus olerpc.c, Speicher teilbar (GlobalAlloc 2042h).
 */
#include "gui.h"
#include "ole2.h"

#define NADV            16
#define IID_IDATAADVH   0x0110
#define IID_IOLEADVH    0x0111
#define OLE_E_NOCONNECTION 0x80040004UL
#define ADVF_NODATA     1
#define ADVF_PRIMEFIRST 2
#define ADVF_ONLYONCE   4

struct stgm { DWORD tymed; DWORD h; PUNK rel; };
void API ReleaseStgMedium(struct stgm FAR *m);

struct ah {
    const void __far *vt;
    WORD refs, iid;
    PUNK sink[NADV];
    WORD fe[NADV][9];                           /* FORMATETC (18 Byte)     */
    DWORD advf[NADV];
};
typedef struct ah FAR *AH;

static HRES APIC ah_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    AH a = (AH)t;
    if (!pv)
        return E_INVALIDARG;
    if (ole_isiid(r, IID_IUNKNOWN) || ole_isiid(r, a->iid)) {
        a->refs++;
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static DWORD APIC ah_add(PUNK t) { return ++((AH)t)->refs; }
static void sink_rel(PUNK s)
{
    WORD w[2];
    ole_meth(s, 2, 2, w);
}
static DWORD APIC ah_rel(PUNK t)
{
    AH a = (AH)t;
    int i;
    if (--a->refs)
        return a->refs;
    for (i = 0; i < NADV; i++)
        if (a->sink[i]) {
            PUNK s = a->sink[i];
            a->sink[i] = 0;
            sink_rel(s);
        }
    GlobalFree(SELOF(a));
    return 0;
}
static int ah_slot(AH a, PUNK sink)
{
    WORD w[2];
    int i;
    for (i = 0; i < NADV; i++)
        if (!a->sink[i]) {
            ole_meth(sink, 1, 2, w);            /* AddRef */
            a->sink[i] = sink;
            return i;
        }
    return -1;
}
static HRES APIC ah_unadvise(PUNK t, DWORD conn)
{
    AH a = (AH)t;
    PUNK s;
    if (conn < 1 || conn > NADV || !a->sink[(WORD)conn - 1])
        return OLE_E_NOCONNECTION;
    s = a->sink[(WORD)conn - 1];
    a->sink[(WORD)conn - 1] = 0;
    sink_rel(s);
    return S_OK;
}
static HRES APIC ah_enum(PUNK t, PUNK FAR *pp)
{
    (void)t;
    if (pp)
        *pp = 0;
    return E_NOTIMPL;
}

/* IOleAdviseHolder: Advise, Unadvise, EnumAdvise, SendOnRename,
   SendOnSave, SendOnClose */
static HRES APIC oa_advise(PUNK t, PUNK sink, DWORD FAR *conn)
{
    int i;
    if (conn)
        *conn = 0;
    if (!sink || !conn)
        return E_INVALIDARG;
    i = ah_slot((AH)t, sink);
    if (i < 0)
        return E_OUTOFMEMORY;
    *conn = i + 1;
    return S_OK;
}
static void oa_send(AH a, WORD k, PUNK mk)
{
    WORD w[4];
    int i;
    a->refs++;                                  /* Senke koennte loesen   */
    for (i = 0; i < NADV; i++)
        if (a->sink[i]) {
            w[2] = OFFOF(mk);
            w[3] = SELOF(mk);
            ole_meth(a->sink[i], k, k == 5 ? 4 : 2, w);
        }
    ah_rel((PUNK)a);
}
static HRES APIC oa_rename(PUNK t, PUNK mk) { oa_send((AH)t, 5, mk); return S_OK; }
static HRES APIC oa_save(PUNK t) { oa_send((AH)t, 6, 0); return S_OK; }
static HRES APIC oa_close(PUNK t) { oa_send((AH)t, 7, 0); return S_OK; }

/* IDataAdviseHolder: Advise(pDataObj, pFetc, advf, pSink, pdwConn),
   Unadvise, EnumAdvise, SendOnDataChange(pDataObj, dwReserved, advf) */
static void da_one(AH a, int i, PUNK dobj)
{
    struct stgm m;
    WORD w[6];
    WORD FAR *fe = a->fe[i];
    PUNK s = a->sink[i];
    m.tymed = 0;
    m.h = 0;
    m.rel = 0;
    if (!(a->advf[i] & ADVF_NODATA) && dobj) {
        w[2] = OFFOF(fe); w[3] = SELOF(fe);
        w[4] = OFFOF(&m); w[5] = SELOF(&m);
        if (ole_meth(dobj, 3, 6, w) & 0x80000000UL) {   /* GetData */
            m.tymed = 0;
            m.h = 0;
            m.rel = 0;
        }
    }
    w[2] = OFFOF(fe); w[3] = SELOF(fe);
    w[4] = OFFOF(&m); w[5] = SELOF(&m);
    ole_meth(s, 3, 6, w);                       /* OnDataChange */
    if (m.tymed)
        ReleaseStgMedium(&m);
    if (a->advf[i] & ADVF_ONLYONCE)
        ah_unadvise((PUNK)a, i + 1);
}
static HRES APIC da_advise(PUNK t, PUNK dobj, WORD FAR *fe, DWORD advf, PUNK sink,
                           DWORD FAR *conn)
{
    AH a = (AH)t;
    int i, j;
    if (conn)
        *conn = 0;
    if (!sink || !fe)
        return E_INVALIDARG;
    i = ah_slot(a, sink);
    if (i < 0)
        return E_OUTOFMEMORY;
    for (j = 0; j < 9; j++)
        a->fe[i][j] = fe[j];
    a->advf[i] = advf;
    if (conn)
        *conn = i + 1;
    if (advf & ADVF_PRIMEFIRST) {
        a->refs++;
        da_one(a, i, dobj);
        ah_rel(t);
    }
    return S_OK;
}
static HRES APIC da_change(PUNK t, PUNK dobj, DWORD res, DWORD advf)
{
    AH a = (AH)t;
    int i;
    (void)res; (void)advf;
    a->refs++;
    for (i = 0; i < NADV; i++)
        if (a->sink[i])
            da_one(a, i, dobj);
    ah_rel(t);
    return S_OK;
}

#define FP(f) ((void (__far *)())(f))
static void (__far * const __far vt_oa[])() = {
    FP(ah_qi), FP(ah_add), FP(ah_rel), FP(oa_advise), FP(ah_unadvise), FP(ah_enum),
    FP(oa_rename), FP(oa_save), FP(oa_close)
};
static void (__far * const __far vt_da[])() = {
    FP(ah_qi), FP(ah_add), FP(ah_rel), FP(da_advise), FP(ah_unadvise), FP(ah_enum),
    FP(da_change)
};

static HRES ah_new(void FAR * FAR *pv, const void __far *vt, WORD iid)
{
    WORD h;
    AH a;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    h = GlobalAlloc(0x2042, sizeof(struct ah));
    if (!h)
        return E_OUTOFMEMORY;
    a = (AH)GlobalLock(h);
    a->vt = vt;
    a->refs = 1;
    a->iid = iid;
    *pv = a;
    return S_OK;
}
HRES API CreateOleAdviseHolder(void FAR * FAR *pv)
{
    return ah_new(pv, (const void __far *)vt_oa, IID_IOLEADVH);
}
HRES API CreateDataAdviseHolder(void FAR * FAR *pv)
{
    return ah_new(pv, (const void __far *)vt_da, IID_IDATAADVH);
}
