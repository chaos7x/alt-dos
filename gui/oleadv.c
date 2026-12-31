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
#define ADVF_DATAONSTOP 0x40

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
/* ---- IEnumSTATDATA ueber eine Kopie der Saetze: FORMATETC (9 Worte),
   advf, Senke, Verbindung - auch fuer den Bildspeicher (oledh.c) ---- */
struct es {
    const void __far *vt;
    WORD refs, n, pos;
    WORD r[1][15];
};
typedef struct es FAR *ES;
static HRES APIC es_qi(ES t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (!pv)
        return E_INVALIDARG;
    if (ole_isiid(r, IID_IUNKNOWN) || ole_isiid(r, 0x0105)) {
        t->refs++;
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static DWORD APIC es_add(ES t) { return ++t->refs; }
static void es_sink(ES t, WORD i, WORD k)       /* AddRef 1, Release 2    */
{
    WORD w[2];
    PUNK s = *(PUNK FAR *)&t->r[i][11];
    if (s)
        ole_meth(s, k, 2, w);
}
static DWORD APIC es_rel(ES t)
{
    WORD i;
    if (--t->refs)
        return t->refs;
    for (i = 0; i < t->n; i++)
        es_sink(t, i, 2);
    GlobalFree(SELOF(t));
    return 0;
}
static HRES APIC es_next(ES t, DWORD n, WORD FAR *p, DWORD FAR *got)
{
    DWORD k = 0;
    if (got)
        *got = 0;
    if (!p || (n != 1 && !got))
        return E_INVALIDARG;
    for (; k < n && t->pos < t->n; k++, p += 15) {
        fmemcpy(p, t->r[t->pos], 30);
        es_sink(t, t->pos++, 1);
    }
    if (got)
        *got = k;
    return k == n ? S_OK : S_FALSE;
}
static HRES APIC es_skip(ES t, DWORD n)
{
    if (n > (DWORD)(t->n - t->pos)) {
        t->pos = t->n;
        return S_FALSE;
    }
    t->pos += (WORD)n;
    return S_OK;
}
static HRES APIC es_reset(ES t) { t->pos = 0; return S_OK; }
static HRES APIC es_clone(ES t, PUNK FAR *pp)
{
    HRES r = ole_enum_adv(t->r[0], t->n, pp);
    if (!r)
        ((ES)*pp)->pos = t->pos;
    return r;
}
static void (__far * const __far vt_es[])() = {
    (void (__far *)())es_qi, (void (__far *)())es_add, (void (__far *)())es_rel,
    (void (__far *)())es_next, (void (__far *)())es_skip, (void (__far *)())es_reset,
    (void (__far *)())es_clone
};
HRES ole_enum_adv(const WORD FAR *r, WORD n, PUNK FAR *pp)
{
    WORD h, i;
    ES e;
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    if ((h = GlobalAlloc(0x2042, sizeof(struct es) + 30 * n)) == 0)
        return E_OUTOFMEMORY;
    e = (ES)GlobalLock(h);
    e->vt = (const void __far *)vt_es;
    e->refs = 1;
    e->n = n;
    if (n)
        fmemcpy(e->r[0], r, 30 * n);
    for (i = 0; i < n; i++)
        es_sink(e, i, 1);
    *pp = (PUNK)e;
    return S_OK;
}
static HRES APIC ah_enum(PUNK t, PUNK FAR *pp)
{
    AH a = (AH)t;
    WORD r[NADV][15], i, n = 0;
    for (i = 0; i < NADV; i++)
        if (a->sink[i]) {
            fmemcpy(r[n], a->fe[i], 18);
            *(DWORD FAR *)&r[n][9] = a->advf[i];
            *(PUNK FAR *)&r[n][11] = a->sink[i];
            *(DWORD FAR *)&r[n][13] = i + 1;
            n++;
        }
    return ole_enum_adv(r[0], n, pp);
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
static void da_one(AH a, int i, PUNK dobj, DWORD advf)
{
    struct stgm m;
    WORD w[6];
    WORD FAR *fe = a->fe[i];
    PUNK s = a->sink[i];
    /* DATAONSTOP (40h): nur wer das bestellt hat, hoert vom Ende */
    if ((advf & ADVF_DATAONSTOP) && !(a->advf[i] & ADVF_DATAONSTOP))
        return;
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
    const int once = (advf & (ADVF_PRIMEFIRST | ADVF_ONLYONCE)) == (ADVF_PRIMEFIRST | ADVF_ONLYONCE);
    if (conn && !once)
        *conn = 0;
    if (!sink || !fe)
        return E_INVALIDARG;
    i = ah_slot(a, sink);
    if (i < 0)
        return E_OUTOFMEMORY;
    for (j = 0; j < 9; j++)
        a->fe[i][j] = fe[j];
    a->advf[i] = advf;
    /* sofort melden und nur einmal: es bleibt keine Verbindung, deshalb
       ruehrt auch Windows *conn dann nicht an */
    if (conn && !once)
        *conn = i + 1;
    if (advf & ADVF_PRIMEFIRST) {
        a->refs++;
        da_one(a, i, dobj, 0);
        ah_rel(t);
    }
    return S_OK;
}
static HRES APIC da_change(PUNK t, PUNK dobj, DWORD res, DWORD advf)
{
    AH a = (AH)t;
    int i;
    (void)res;
    a->refs++;
    for (i = 0; i < NADV; i++)
        if (a->sink[i])
            da_one(a, i, dobj, advf);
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
