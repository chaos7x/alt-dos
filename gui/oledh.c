/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE 2 Stufe 2: Standard-Handler und Bildcache (OLE2.DLL
 * OleCreateDefaultHandler, CreateDataCache, OleCreate, OleLoad, OleRun,
 * OleIsRunning, OleLockRunning, OleSetContainedObject, OleDraw).
 *
 * Ein eingebettetes Objekt ist im Container zuerst nur ein Handler: er
 * kennt die Klasse, den Speicher (IStorage) und ein Bild (Metadatei aus
 * dem Strom "\2OlePres000"), das er ohne Server zeichnet. Erst DoVerb,
 * OleRun oder Daten, die nur der Server hat, starten den Server
 * (CoCreateInstance, LocalServer ueber den Querruf in olerpc.c); dann
 * reicht der Handler die Aufrufe weiter und holt nach DoVerb, Update,
 * OnSave/OnDataChange und vor dem Speichern ein neues Bild (CF_METAFILEPICT).
 *
 * Der Handler gehoert der Task, die ihn anlegt (Container). Ruft der Server
 * seine Advise-Senke, laeuft der Code in der Task des Servers; Objekte des
 * Containers (Client-Site, Senken) ruft er daher ueber ole_tcall in dessen
 * Task.
 *
 * Verknuepfungen (OleCreateLink, OleCreateLinkToFile, OleCreateLinkFromData,
 * IOleLink): derselbe Handler, aber mit Moniker statt eigener Daten; er
 * bindet die Quelle mit BindMoniker, speichert CLSID_StdOleLink, den Strom
 * "\1Ole" ([MS-OLEDS] 2.3.3 OLEStream) und das Bild.
 *
 * Neben dem Bild des Inhalts (mf/pcf) haelt der Bildspeicher weitere
 * Eintraege, je Format und Ansicht einen (Symbol, Text ..., struct ce): Cache,
 * SetData, Draw und "\2OlePres001" ... wie OLE 2 (gemessen mit R_OL2).
 *
 * In-Place (gui/oleip.c): Anfragen nach IOleWindow, IOleInPlaceObject und
 * IOleInPlaceActiveObject beantwortet der laufende Server.
 *
 * Herkunft: Aufbau (ein Objekt mit IOleObject, IDataObject,
 * IPersistStorage, IViewObject2, IRunnableObject, IOleCache, innerem
 * IUnknown fuer Aggregation, eigener Senke zum Server) nach Wine-20020228
 * dlls/ole32/defaulthandler.c und datacache.c (X11-Lizenz) als Landkarte;
 * dort startet der Handler noch keinen Server. Format des Bildstroms nach
 * der offenen Spezifikation [MS-OLEDS] 2.3.4 OLEPresentationStream. Code
 * eigen.
 */
#include "gui.h"
#include "ole2.h"

HRES API OleRegGetUserType(const GUID16 FAR *c, DWORD form, char FAR * FAR *s);
HRES API OleRegGetMiscStatus(const GUID16 FAR *c, DWORD asp, DWORD FAR *st);
HRES API OleRegEnumVerbs(const GUID16 FAR *c, void FAR * FAR *pv);
HRES API ReadClassStg(PUNK st, GUID16 FAR *c);
BOOL API PlayMetaFile(HDC h, WORD mf);
BOOL API LPtoDP(HDC h, POINT FAR *p, short n);
short API SetMapMode(HDC h, short m);
DWORD API SetWindowOrg(HDC h, short x, short y);
DWORD API SetWindowExt(HDC h, short x, short y);
DWORD API SetViewportOrg(HDC h, short x, short y);
DWORD API SetViewportExt(HDC h, short x, short y);
short API SaveDC(HDC h);
BOOL  API RestoreDC(HDC h, short n);
BOOL  API GlobalUnlock(WORD h);
short API GetObject(HGDIOBJ o, short n, void FAR *buf);
short API GetDIBits(HDC hd, HBITMAP hb, WORD start, WORD n, void FAR *bits, void FAR *bi, WORD use);
short API StretchDIBits(HDC hd, short x, short y, short w, short h, short xs, short ys, short ws,
                        short hs, const void FAR *bits, const void FAR *bi, WORD use, DWORD rop);
short API SetStretchBltMode(HDC hd, short m);
HDC   API GetDC(HWND h);
short API ReleaseDC(HWND h, HDC d);
WORD  API OleDuplicateData(WORD h, WORD cf, WORD fl);
struct stgm { DWORD tymed; DWORD h; PUNK rel; };
void  API ReleaseStgMedium(struct stgm FAR *m);
HRES API BindMoniker(PUNK m, DWORD opt, const GUID16 FAR *iid, void FAR * FAR *pv);
HRES API CreateFileMoniker(LPCSTR fn, void FAR * FAR *pv);
HRES API CreateBindCtx(DWORD r, void FAR * FAR *pv);
HRES API MkParseDisplayName(PUNK bc, LPCSTR s, DWORD FAR *eaten, void FAR * FAR *pm);
HRES API Ole2SaveToStream(PUNK ps, PUNK st);
HRES API Ole2LoadFromStream(PUNK st, const GUID16 FAR *iid, void FAR * FAR *pv);
HRES API CreateStreamOnHGlobal(WORD h, BOOL del, void FAR * FAR *pp);
HRES API GetHGlobalFromStream(PUNK p, WORD FAR *h);
HRES API GetClassFile(LPCSTR fn, GUID16 FAR *c);
LONG API RegQueryValue(DWORD key, LPCSTR sub, LPSTR val, LONG FAR *n);
HRES API WriteClassStg(PUNK st, const GUID16 FAR *c);
WORD API RegisterClipboardFormat(LPCSTR name);
short API GetClipboardFormatName(WORD f, LPSTR s, short n);

#define OLE_E_BLANK           0x80040007UL
#define OLE_E_ADVISENOTSUPPORTED 0x80040003UL
#define DV_E_FORMATETC        0x80040064UL
#define DV_E_TYMED            0x80040069UL
#define CLASS_E_NOAGGREGATION 0x80040110UL
#define CACHE_S_FORMATETC_NOTSUPPORTED 0x00040170UL
#define CF_METAFILEPICT 3
#define TYMED_MFPICT    32
#define IID_IOLEOBJECT  0x112
#define IID_IDATAOBJECT 0x10E
#define IID_IPERSIST    0x10C
#define IID_IPERSISTFILE 0x10B
#define IID_IVIEWOBJECT 0x10D
#define IID_IVIEWOBJ2   0x127
#define IID_IRUNNABLE   0x126
#define IID_IOLECACHE   0x11E
#define IID_IOLECACHE2  0x128
#define IID_IADVSINK    0x10F
#define IID_IOLELINK    0x11D
#define IID_IMONIKER    0x00F
#define IID_IOLEWINDOW  0x114
#define IID_IOLEIPOBJ   0x113
#define IID_IOLEIPAOBJ  0x117
#define CLSID_STDOLELINK 0x300
#define CLSID_STATMF    0x315                   /* statisch: Metadatei     */
#define CLSID_STATDIB   0x316                   /* statisch: DIB           */
#define OLE_E_STATIC    0x8004000BUL
#define CF_BITMAP       2
#define CF_DIB          8
#define TYMED_HGLOBAL   1
#define TYMED_GDI       16

#define CACHE_S_SAMECACHE 0x00040171UL
#define OLE_E_NOCONNECTION 0x80040004UL
#define ADVF_NODATA     1
#define ADVF_PRIMEFIRST 2
#define ADVF_ONLYONCE   4

/* ---- weiterer Eintrag im Bildspeicher (Verbindung: Platz + 2) ---- */
struct ce {
    WORD  cf, ty;                               /* cf 0: frei; TYMED       */
    DWORD asp, advf;
    WORD  h;                                    /* Metadatei bzw. Block    */
    long  cx, cy;
};
#define NCE 6

/* ---- das Objekt ---- */
struct dh {
    void FAR *vt_un, FAR *vt_oo, FAR *vt_do, FAR *vt_ps;
    void FAR *vt_vo, FAR *vt_ro, FAR *vt_oc, FAR *vt_as;
    void FAR *vt_ol;                            /* IOleLink (Verknuepfung) */
    WORD  refs;
    BYTE  cache_only, render, srvgone, dirty, loaded;
    int   task;                                 /* Container              */
    PUNK  outer;                                /* Aggregation            */
    GUID16 clsid;
    PUNK  site, sink, vsink, stg;               /* Objekte des Containers */
    DWORD vaspect;
    PUNK  srv, srvdo, srvps;                    /* laufender Server       */
    DWORD conn, dconn;                          /* Advise, DAdvise dort   */
    WORD  mf;                                   /* Bild: Metadatei (pcf 3) */
    WORD  pcf;                                  /* oder DIB am Stueck (8)  */
    BYTE  on;                                   /* mit Cache() bestellt    */
    DWORD advf, vadvf;                          /* dabei, bei SetAdvise    */
    struct ce x[NCE];                           /* weitere Eintraege       */
    BYTE  stat;                                 /* statisches Objekt: nur Bild */
    long  cx, cy;                               /* Groesse in HIMETRIC    */
    char  hcont[40], hobj[40];
    BYTE  link;                                 /* Verknuepfung: Quelle ueber */
    PUNK  mk;                                   /* diesen Moniker          */
    DWORD upd;                                  /* OLEUPDATE_*             */
};
typedef struct dh FAR *DH;
#define O_UN 0
#define O_OO 4
#define O_DO 8
#define O_PS 12
#define O_VO 16
#define O_RO 20
#define O_OC 24
#define O_AS 28
#define O_OL 32
#define DOF(p, o) ((DH)((BYTE FAR *)(p) - (o)))
#define IF(d, o)  ((PUNK)((BYTE FAR *)(d) + (o)))

static const char __far s_run[] = "OLE: Server starten fuer ";
static const char __far s_runf[] = "OLE: Server nicht gestartet, Fehler ";
static const char __far s_pull[] = "OLE: Bild vom Server, GetData ";
static const char __far s_pullb[] = "OLE: Bild uebernommen, Bytes ";
static const char __far s_bindl[] = "OLE: Verknuepfung binden";

/* Methode eines Objekts des Containers in dessen Task: w[2..] Argumente */
static DWORD cc(DH d, PUNK o, WORD k, WORD nw, WORD FAR *w)
{
    if (!o)
        return E_INVALIDARG;
    return ole_tcall(d->task, o, k, nw, w + 2);
}
static void cc_rel(DH d, PUNK FAR *po)
{
    WORD w[2];
    if (*po) {
        PUNK o = *po;
        *po = 0;
        cc(d, o, 2, 2, w);
    }
}
static void cc_add(DH d, PUNK o)
{
    WORD w[2];
    if (o)
        cc(d, o, 1, 2, w);
}
static void s_rel(PUNK FAR *po)
{
    WORD w[2];
    if (*po) {
        PUNK o = *po;
        *po = 0;
        ole_meth(o, 2, 2, w);
    }
}
static HRES qi_of(PUNK o, WORD iid, PUNK FAR *pp)
{
    WORD w[6];
    GUID16 g;
    fmemset((void FAR *)&g, 0, sizeof(g));
    g.d1 = iid;
    g.d4[0] = 0xC0;
    g.d4[7] = 0x46;
    *pp = 0;
    w[2] = OFFOF(&g); w[3] = SELOF(&g);
    w[4] = OFFOF(pp); w[5] = SELOF(pp);
    return ole_meth(o, 0, 6, w);
}

static BYTE is_static(const GUID16 FAR *c)
{
    return ole_isiid(c, CLSID_STATMF) || ole_isiid(c, CLSID_STATDIB);
}
/* ---- Bild (Metadatei oder DIB) ---- */
static void mf_free(DH d)
{
    if (d->mf)
        GlobalFree(d->mf);
    d->mf = 0;
}
static WORD mf_copy(WORD src)                   /* Metadatei kopieren     */
{
    BYTE FAR *p = (BYTE FAR *)GlobalLock(src);
    DWORD n;
    WORD h;
    if (!p)
        return 0;
    n = *(DWORD FAR *)(p + 6) * 2;              /* METAHEADER.mtSize Worte */
    if (n < 18 || n > GlobalSize(src))
        n = GlobalSize(src);
    h = GlobalAlloc(0x2042, n);                 /* MOVEABLE|ZEROINIT|SHARE */
    if (h)
        hmemcpy((void FAR *)GlobalLock(h), p, n);
    return h;
}
/* Laenge des Bilds im Bildstrom */
static DWORD pic_len(DH d)
{
    DWORD n = GlobalSize(d->mf), m;
    if (d->pcf == CF_DIB)
        return n;
    m = *(DWORD FAR *)((BYTE FAR *)GlobalLock(d->mf) + 6) * 2;
    return m < 18 || m > n ? n : m;
}
/* DIB am Stueck (BITMAPINFOHEADER, Farben, Punkte) uebernehmen; Groesse
   in HIMETRIC aus der Aufloesung der Datei bzw. des Bildschirms (96) */
static WORD dib_off(const DWORD FAR *b)
{
    WORD bc = ((WORD FAR *)b)[7];               /* biBitCount             */
    DWORD nc = b[8];                            /* biClrUsed              */
    if (b[0] == 12)                             /* BITMAPCOREHEADER       */
        return 12 + (((WORD FAR *)b)[5] <= 8 ? 3 << ((WORD FAR *)b)[5] : 0);
    if (!nc && bc <= 8)
        nc = 1UL << bc;
    return (WORD)b[0] + (nc > 256 ? 256 : (WORD)nc) * 4 + (b[4] == 3 ? 12 : 0);
}
static long px_him(DWORD n, DWORD ppm)          /* Punkte -> 0,01 mm; n < 32768 */
{
    if (ppm < 100 || ppm > 40000UL)
        return (long)(n * 2540 / 96);
    return (long)(n * 10000 / ppm * 10);
}
static int dib_take(DH d, WORD h)               /* h geht an d ueber      */
{
    DWORD FAR *b = (DWORD FAR *)GlobalLock(h);
    long hh;
    if (!b || GlobalSize(h) < 40 || (b[0] != 40 && b[0] != 12))
        return 0;
    mf_free(d);
    d->mf = h;
    d->pcf = CF_DIB;
    if (b[0] == 12) {
        d->cx = px_him(((WORD FAR *)b)[2], 0);
        d->cy = px_him(((WORD FAR *)b)[3], 0);
    } else {
        hh = (long)b[2] < 0 ? -(long)b[2] : (long)b[2];
        d->cx = px_him(b[1] & 0x7FFF, b[6]);
        d->cy = px_him((DWORD)hh & 0x7FFF, b[7]);
    }
    d->dirty = 1;
    return 1;
}
static void view_changed(DH d, DWORD asp)
{
    WORD w[6];
    if (!d->vsink || asp != d->vaspect)
        return;
    w[2] = LOWORD(d->vaspect); w[3] = HIWORD(d->vaspect);
    w[4] = 0xFFFF; w[5] = 0xFFFF;               /* lindex -1              */
    cc(d, d->vsink, 4, 6, w);                   /* OnViewChange           */
    if (d->vadvf & ADVF_ONLYONCE)
        cc_rel(d, &d->vsink);
}
/* Eintrag fuer Format und Ansicht: 0 frei, 1 das Bild (mf), sonst x[n-2] */
static WORD ce_find(DH d, WORD cf, DWORD asp)
{
    WORD i;
    if (asp == 1 && cf == CF_METAFILEPICT)
        return 1;
    for (i = 0; i < NCE; i++)
        if (d->x[i].cf == cf && d->x[i].asp == asp)
            return i + 2;
    return 0;
}
static WORD ce_new(DH d, WORD cf, DWORD asp)
{
    WORD i;
    for (i = 0; i < NCE; i++)
        if (!d->x[i].cf) {
            fmemset((void FAR *)&d->x[i], 0, sizeof(struct ce));
            d->x[i].cf = cf;
            d->x[i].asp = asp;
            d->x[i].ty = cf == CF_METAFILEPICT ? TYMED_MFPICT : TYMED_HGLOBAL;
            return i + 2;
        }
    return 0;
}
static void ce_free(struct ce FAR *e)
{
    if (e->h)
        GlobalFree(e->h);
    e->h = 0;
    e->cf = 0;
}
/* Bild fuer die Ansicht asp, 0: keins */
static struct ce FAR *ce_view(DH d, DWORD asp)
{
    WORD i;
    for (i = 0; i < NCE; i++)
        if (d->x[i].asp == asp && d->x[i].h &&
            (d->x[i].cf == CF_METAFILEPICT || d->x[i].cf == CF_DIB))
            return &d->x[i];
    return 0;
}
/* METAFILEPICT (mm, xExt, yExt, hMF) uebernehmen */
static int mf_take(DH d, WORD hmfp)
{
    short FAR *mp = (short FAR *)GlobalLock(hmfp);
    WORD h;
    if (!mp || !mp[3])
        return 0;
    if (!(h = mf_copy((WORD)mp[3])))
        return 0;
    mf_free(d);
    d->mf = h;
    d->pcf = CF_METAFILEPICT;
    if (mp[1] > 0 && mp[2] > 0) {
        d->cx = mp[1];
        d->cy = mp[2];
    }
    d->dirty = 1;
    return 1;
}
/* Daten in den Eintrag e uebernehmen (kopiert) */
static int ce_take(DH d, struct ce FAR *e, struct stgm FAR *md)
{
    WORD h;
    long cx = 0, cy = 0;
    if (md->tymed != e->ty || !LOWORD(md->h))
        return 0;
    if (e->cf == CF_METAFILEPICT) {
        short FAR *mp = (short FAR *)GlobalLock(LOWORD(md->h));
        if (!mp || !mp[3])
            return 0;
        h = mf_copy((WORD)mp[3]);
        cx = mp[1];
        cy = mp[2];
    } else
        h = OleDuplicateData(LOWORD(md->h), e->cf, 0x2042);
    if (!h)
        return 0;
    if (e->h)
        GlobalFree(e->h);
    e->h = h;
    if (cx > 0 && cy > 0) {
        e->cx = cx;
        e->cy = cy;
    }
    d->dirty = 1;
    return 1;
}
static void ce_pull(DH d)                       /* weitere vom Server      */
{
    WORD i, fe[9], w[6];
    struct stgm md;
    for (i = 0; i < NCE; i++) {
        struct ce FAR *e = &d->x[i];
        if (!e->cf || (e->advf & ADVF_NODATA))
            continue;
        fe[0] = e->cf;
        fe[1] = fe[2] = 0;
        fe[3] = LOWORD(e->asp); fe[4] = HIWORD(e->asp);
        fe[5] = fe[6] = 0xFFFF;
        fe[7] = e->ty; fe[8] = 0;
        fmemset((void FAR *)&md, 0, sizeof(md));
        w[2] = OFFOF(fe); w[3] = SELOF(fe);
        w[4] = OFFOF(&md); w[5] = SELOF(&md);
        if (ole_meth(d->srvdo, 3, 6, w))
            continue;
        if (ce_take(d, e, &md))
            view_changed(d, e->asp);
        ReleaseStgMedium(&md);
    }
}
/* Bild vom laufenden Server holen */
static void cache_pull(DH d)
{
    WORD fe[9], w[6];
    struct stgm md;
    if (!d->srvdo)
        return;
    ce_pull(d);
    if (!d->render || (d->advf & ADVF_NODATA))
        return;
    fe[0] = CF_METAFILEPICT;
    fe[1] = fe[2] = 0;
    fe[3] = 1; fe[4] = 0;                       /* DVASPECT_CONTENT       */
    fe[5] = fe[6] = 0xFFFF;
    fe[7] = TYMED_MFPICT; fe[8] = 0;
    fmemset((void FAR *)&md, 0, sizeof(md));
    w[2] = OFFOF(fe); w[3] = SELOF(fe);
    w[4] = OFFOF(&md); w[5] = SELOF(&md);
    {
        DWORD r = ole_meth(d->srvdo, 3, 6, w);
        if (r) {
            glogfn(s_pull, HIWORD(r));
            return;
        }
    }
    if (md.tymed == TYMED_MFPICT && mf_take(d, LOWORD(md.h))) {
        glogfn(s_pullb, (WORD)GlobalSize(d->mf));
        view_changed(d, 1);
    } else
        glogfn(s_pull, (WORD)md.tymed);
    ReleaseStgMedium(&md);
}
static const char __far pres_name[] = "\2OlePres000";
static void pres_nm(char FAR *nm, WORD i)
{
    fstrncpy(nm, pres_name, 12);
    nm[8] = (char)('0' + i / 100);
    nm[9] = (char)('0' + i / 10 % 10);
    nm[10] = (char)('0' + i % 10);
}
static HRES pres_io(PUNK stm, WORD k, void FAR *p, DWORD n)    /* 3 lesen, 4 schreiben */
{
    WORD w[8];
    DWORD got = 0;
    HRES r;
    w[2] = OFFOF(p); w[3] = SELOF(p);
    w[4] = LOWORD(n); w[5] = HIWORD(n);
    w[6] = OFFOF(&got); w[7] = SELOF(&got);
    r = ole_meth(stm, k, 8, w);
    return r ? r : got == n ? S_OK : E_FAIL;
}
static HRES pres_put(PUNK stg, WORD no, struct ce FAR *e, DWORD n)
{
    PUNK stm = 0;
    WORD w[12];
    DWORD h[8], v[2];
    HRES r;
    char nm[80];
    pres_nm(nm, no);
    w[2] = OFFOF(nm); w[3] = SELOF(nm);
    w[4] = 0x1012; w[5] = 0;                    /* CREATE|SHARE_EXCL|RW   */
    w[6] = w[7] = w[8] = w[9] = 0;
    w[10] = OFFOF(&stm); w[11] = SELOF(&stm);
    if ((r = ole_meth(stg, 3, 12, w)) != 0 || !stm)
        return r ? r : E_FAIL;
    v[0] = 0xFFFFFFFFUL;                        /* Zwischenablageformat:  */
    v[1] = e->cf;                               /* Nummer oder Name       */
    if (e->cf >= 0xC000 && GetClipboardFormatName(e->cf, nm, sizeof(nm)) > 0) {
        v[0] = fstrlen(nm) + 1;
        r = pres_io(stm, 4, v, 4);
        if (!r)
            r = pres_io(stm, 4, nm, v[0]);
    } else
        r = pres_io(stm, 4, v, 8);
    h[0] = 4;                                   /* kein Zielgeraet        */
    h[1] = e->asp;
    h[2] = 0xFFFFFFFFUL;                        /* lindex                 */
    h[3] = e->advf;
    h[4] = 0;
    h[5] = e->cx;
    h[6] = e->cy;
    h[7] = n;
    if (!r)
        r = pres_io(stm, 4, h, sizeof(h));
    if (!r)
        r = pres_io(stm, 4, (void FAR *)GlobalLock(e->h), n);
    s_rel(&stm);
    return r;
}
/* Eintraege schreiben; ueberzaehlige Bildstroeme von frueher entfernen */
static void cache_save(DH d, PUNK stg)
{
    WORD w[4], i, no = 0;
    struct ce e;
    char nm[12];
    if (!stg)
        return;
    if (d->mf) {
        e.cf = d->pcf;
        e.asp = 1;
        e.advf = d->on ? d->advf : 2;
        e.h = d->mf;
        e.cx = d->cx;
        e.cy = d->cy;
        pres_put(stg, no++, &e, pic_len(d));
    }
    for (i = 0; i < NCE; i++)
        if (d->x[i].cf && d->x[i].h)
            pres_put(stg, no++, &d->x[i], GlobalSize(d->x[i].h));
    if (no)
        do {
            pres_nm(nm, no++);
            w[2] = OFFOF(nm); w[3] = SELOF(nm);
        } while (no < 100 && !ole_meth(stg, 12, 4, w));     /* DestroyElement */
}
/* einen Bildstrom lesen; 0: gibt es nicht */
static int pres_get(DH d, PUNK stg, WORD no)
{
    PUNK stm = 0;
    WORD w[12], hm, cf, k;
    DWORD v[2], h[8];
    struct ce FAR *e;
    char nm[80];
    pres_nm(nm, no);
    w[2] = OFFOF(nm); w[3] = SELOF(nm);
    w[4] = w[5] = 0;
    w[6] = 0x10; w[7] = 0;                      /* READ|SHARE_EXCLUSIVE   */
    w[8] = w[9] = 0;
    w[10] = OFFOF(&stm); w[11] = SELOF(&stm);
    if (ole_meth(stg, 4, 12, w) || !stm)
        return 0;
    if (pres_io(stm, 3, v, 4) || !v[0])
        goto aus;
    if (v[0] >= 0xFFFFFFFEUL) {
        if (pres_io(stm, 3, &v[1], 4))
            goto aus;
        cf = LOWORD(v[1]);
    } else {
        if (v[0] > sizeof(nm) || pres_io(stm, 3, nm, v[0]))
            goto aus;
        nm[(WORD)v[0] - 1] = 0;
        cf = RegisterClipboardFormat(nm);
    }
    if (pres_io(stm, 3, h, 4))
        goto aus;
    if (h[0] > 4) {                             /* Zielgeraet ueberspringen */
        DWORD skip = h[0] - 4;
        w[2] = LOWORD(skip); w[3] = HIWORD(skip); w[4] = w[5] = 0;
        w[6] = 1; w[7] = 0;                     /* STREAM_SEEK_CUR        */
        w[8] = w[9] = 0;
        if (ole_meth(stm, 5, 10, w))
            goto aus;
    }
    if (!cf || pres_io(stm, 3, &h[1], 28) || !h[7] || h[7] > 0x00800000UL)
        goto aus;
    if ((hm = GlobalAlloc(0x2042, h[7])) == 0)
        goto aus;
    if (pres_io(stm, 3, (void FAR *)GlobalLock(hm), h[7])) {
        GlobalFree(hm);
        goto aus;
    }
    if (h[1] == 1 && !d->mf && (cf == CF_METAFILEPICT || cf == CF_DIB)) {
        d->mf = hm;
        d->pcf = cf;
        d->cx = (long)h[5];
        d->cy = (long)h[6];
        d->advf = h[3];
        d->on = 1;
        goto aus;
    }
    if ((k = ce_find(d, cf, h[1])) == 0)
        k = ce_new(d, cf, h[1]);
    if (k < 2) {
        GlobalFree(hm);
        goto aus;
    }
    e = &d->x[k - 2];
    if (e->h)
        GlobalFree(e->h);
    e->h = hm;
    e->advf = h[3];
    e->cx = (long)h[5];
    e->cy = (long)h[6];
aus:
    s_rel(&stm);
    return 1;
}
static void cache_load(DH d, PUNK stg)
{
    WORD i;
    mf_free(d);
    for (i = 0; i < NCE; i++)
        ce_free(&d->x[i]);
    for (i = 0; i < 100 && pres_get(d, stg, i); i++)
        ;
}

/* Statisches Objekt ohne Bildstrom: der Strom "CONTENTS" ist eine
   Metadatei mit Aldus-Kopf bzw. eine .BMP-Datei */
static void cont_load(DH d, PUNK stg)
{
    static const char __far nm[] = "CONTENTS";
    PUNK stm = 0;
    WORD w[12], hm = 0, hd[11], sk, u;
    DWORD st[9], got, n;
    void FAR *p;
    int dib = ole_isiid(&d->clsid, CLSID_STATDIB);
    w[2] = OFFOF(nm); w[3] = SELOF(nm);
    w[4] = w[5] = 0;
    w[6] = 0x10; w[7] = 0;                      /* READ|SHARE_EXCLUSIVE   */
    w[8] = w[9] = 0;
    w[10] = OFFOF(&stm); w[11] = SELOF(&stm);
    if (ole_meth(stg, 4, 12, w) || !stm)
        return;
    w[2] = OFFOF(st); w[3] = SELOF(st);
    w[4] = 1; w[5] = 0;                         /* STATFLAG_NONAME        */
    sk = dib ? 14 : 22;
    if (ole_meth(stm, 12, 6, w) || st[2] <= sk + 18 || st[2] > 0x00800000UL)
        goto aus;
    n = st[2] - sk;                             /* Stat: Laenge           */
    w[2] = OFFOF(hd); w[3] = SELOF(hd);
    w[4] = sk; w[5] = 0;
    w[6] = OFFOF(&got); w[7] = SELOF(&got);
    if (ole_meth(stm, 3, 8, w) || got != sk ||
        (dib ? hd[0] != 0x4D42 : hd[0] != 0xCDD7 || hd[1] != 0x9AC6) ||
        (hm = GlobalAlloc(0x2042, n)) == 0)
        goto aus;
    p = (void FAR *)GlobalLock(hm);
    w[2] = OFFOF(p); w[3] = SELOF(p);
    w[4] = LOWORD(n); w[5] = HIWORD(n);
    w[6] = OFFOF(&got); w[7] = SELOF(&got);
    if (ole_meth(stm, 3, 8, w) || got != n || (dib && !dib_take(d, hm))) {
        GlobalFree(hm);
        goto aus;
    }
    if (!dib) {
        d->mf = hm;
        d->pcf = CF_METAFILEPICT;
        if ((u = hd[7]) != 0) {                 /* Einheiten je Zoll      */
            d->cx = (long)(short)(hd[5] - hd[3]) * 2540 / u;
            d->cy = (long)(short)(hd[6] - hd[4]) * 2540 / u;
        }
    }
aus:
    s_rel(&stm);
}

/* ---- Server starten/anhalten ---- */
static void stop(DH d)
{
    WORD w[4];
    if (!d->srv)
        return;
    if (d->conn && !d->srvgone) {
        w[2] = LOWORD(d->conn); w[3] = HIWORD(d->conn);
        ole_meth(d->srv, 20, 4, w);             /* Unadvise               */
    }
    if (d->dconn && d->srvdo && !d->srvgone) {
        w[2] = LOWORD(d->dconn); w[3] = HIWORD(d->dconn);
        ole_meth(d->srvdo, 10, 4, w);           /* DUnadvise              */
    }
    d->conn = d->dconn = 0;
    s_rel(&d->srvdo);
    s_rel(&d->srvps);
    s_rel(&d->srv);
    d->srvgone = 0;
}
/* Beim Server anmelden: IOleObject::Advise (gesichert, geschlossen,
   umbenannt) und wie der Cache von OLE 2 IDataObject::DAdvise fuer das
   Bild - Server, die beim Bearbeiten im Dokument nur OnDataChange melden
   (MFC), liessen sonst das alte Bild stehen */
static void advise(DH d)
{
    WORD fe[9], w[10];
    w[2] = OFFOF(IF(d, O_AS)); w[3] = SELOF(IF(d, O_AS));
    w[4] = OFFOF(&d->conn); w[5] = SELOF(&d->conn);
    if (ole_meth(d->srv, 19, 6, w))             /* Advise                 */
        d->conn = 0;
    d->dconn = 0;
    if (!d->srvdo)
        return;
    fe[0] = CF_METAFILEPICT;
    fe[1] = fe[2] = 0;
    fe[3] = 1; fe[4] = 0;                       /* DVASPECT_CONTENT       */
    fe[5] = fe[6] = 0xFFFF;
    fe[7] = TYMED_MFPICT; fe[8] = 0;
    w[2] = OFFOF(fe); w[3] = SELOF(fe);
    w[4] = w[5] = 0;                            /* advf: mit den Daten    */
    w[6] = OFFOF(IF(d, O_AS)); w[7] = SELOF(IF(d, O_AS));
    w[8] = OFFOF(&d->dconn); w[9] = SELOF(&d->dconn);
    if (ole_meth(d->srvdo, 9, 10, w))           /* DAdvise                */
        d->dconn = 0;
}
/* Verknuepfung: Quelle ueber den Moniker binden (laeuft sie schon, aus
   der ROT); ihr Speicher und ihre Client-Site bleiben unberuehrt */
static HRES run_link(DH d, GUID16 FAR *g)
{
    WORD w[6];
    HRES r;
    if (!d->mk)
        return 0x8004000AUL;                    /* OLE_E_CANT_BINDTOSOURCE */
    glogfs(s_bindl, "");
    r = BindMoniker(d->mk, 0, g, (void FAR * FAR *)&d->srv);
    if (r) {
        glogfn(s_runf, HIWORD(r));
        d->srv = 0;
        return r;
    }
    qi_of(d->srv, IID_IDATAOBJECT, &d->srvdo);
    if (!d->clsid.d1 && !d->clsid.d2) {
        w[2] = OFFOF(&d->clsid); w[3] = SELOF(&d->clsid);
        ole_meth(d->srv, 15, 4, w);             /* GetUserClassID         */
    }
    advise(d);
    cache_pull(d);
    return S_OK;
}
static HRES run(DH d)
{
    WORD w[8];
    GUID16 g;
    HRES r;
    if (d->srv && d->srvgone)
        stop(d);
    if (d->srv)
        return S_OK;
    if (d->cache_only)
        return OLE_E_NOTRUNNING;
    if (d->stat)
        return OLE_E_STATIC;                    /* hat keinen Server      */
    fmemset((void FAR *)&g, 0, sizeof(g));
    g.d1 = IID_IOLEOBJECT; g.d4[0] = 0xC0; g.d4[7] = 0x46;
    if (d->link)
        return run_link(d, &g);
    {
        char b[40];
        ole_gstr(&d->clsid, b);
        glogfs(s_run, b);
    }
    r = CoCreateInstance(&d->clsid, 0, 5L, &g, (void FAR * FAR *)&d->srv);   /* INPROC|LOCAL */
    if (r & 0x80000000UL) {
        glogfn(s_runf, HIWORD(r));
        d->srv = 0;
        return r;
    }
    qi_of(d->srv, IID_IPERSISTSTG, &d->srvps);
    qi_of(d->srv, IID_IDATAOBJECT, &d->srvdo);
    if (d->srvps && d->stg) {
        w[2] = OFFOF(d->stg); w[3] = SELOF(d->stg);
        ole_meth(d->srvps, d->loaded ? 6 : 5, 4, w);    /* Load / InitNew */
    }
    if (d->site) {
        w[2] = OFFOF(d->site); w[3] = SELOF(d->site);
        ole_meth(d->srv, 3, 4, w);              /* SetClientSite          */
    }
    if (d->hcont[0]) {
        w[2] = OFFOF(d->hcont); w[3] = SELOF(d->hcont);
        w[4] = OFFOF(d->hobj); w[5] = SELOF(d->hobj);
        ole_meth(d->srv, 5, 6, w);              /* SetHostNames           */
    }
    advise(d);
    cache_pull(d);
    return S_OK;
}
static int running(DH d)
{
    if (d->srv && d->srvgone)
        stop(d);
    return d->srv != 0;
}

/* ---- IUnknown (innen) und Weiterleitung ---- */
static void dh_free(DH d)
{
    stop(d);
    cc_rel(d, &d->site);
    cc_rel(d, &d->sink);
    cc_rel(d, &d->vsink);
    if (d->stg)
        s_rel(&d->stg);
    mf_free(d);
    {
        WORD i;
        for (i = 0; i < NCE; i++)
            ce_free(&d->x[i]);
    }
    if (d->mk)
        s_rel(&d->mk);
    GlobalFree(SELOF(d));
}
static HRES APIC un_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    DH d = DOF(t, O_UN);
    PUNK p = 0;
    if (ole_isiid(r, IID_IUNKNOWN))
        p = t;
    else if (!d->cache_only && ole_isiid(r, IID_IOLEOBJECT))
        p = IF(d, O_OO);
    else if (ole_isiid(r, IID_IDATAOBJECT))
        p = IF(d, O_DO);
    else if (ole_isiid(r, IID_IPERSISTSTG) || ole_isiid(r, IID_IPERSIST))
        p = IF(d, O_PS);
    else if (ole_isiid(r, IID_IVIEWOBJECT) || ole_isiid(r, IID_IVIEWOBJ2))
        p = IF(d, O_VO);
    else if (!d->cache_only && ole_isiid(r, IID_IRUNNABLE))
        p = IF(d, O_RO);
    else if (ole_isiid(r, IID_IOLECACHE) || ole_isiid(r, IID_IOLECACHE2))
        p = IF(d, O_OC);
    else if (d->link && ole_isiid(r, IID_IOLELINK))
        p = IF(d, O_OL);
    else if (!d->cache_only && running(d) && (ole_isiid(r, IID_IOLEWINDOW) ||
             ole_isiid(r, IID_IOLEIPOBJ) || ole_isiid(r, IID_IOLEIPAOBJ))) {
        WORD w[6];                              /* In-Place: der laufende */
        w[2] = OFFOF(r); w[3] = SELOF(r);       /* Server antwortet       */
        w[4] = OFFOF(pv); w[5] = SELOF(pv);
        return ole_meth(d->srv, 0, 6, w);
    }
    *pv = p;
    if (!p)
        return E_NOINTERFACE;
    d->refs++;
    return S_OK;
}
static DWORD APIC un_add(PUNK t) { return ++DOF(t, O_UN)->refs; }
static DWORD APIC un_rel(PUNK t)
{
    DH d = DOF(t, O_UN);
    if (--d->refs)
        return d->refs;
    d->refs = 1;                                /* waehrend des Abbaus    */
    dh_free(d);
    return 0;
}
/* Schnittstellen: QI/AddRef/Release ueber den aeusseren oder inneren */
static HRES fw_qi(DH d, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (d->outer) {
        WORD w[6];
        w[2] = OFFOF(r); w[3] = SELOF(r); w[4] = OFFOF(pv); w[5] = SELOF(pv);
        return ole_meth(d->outer, 0, 6, w);
    }
    return un_qi(IF(d, O_UN), r, pv);
}
static DWORD fw_add(DH d)
{
    WORD w[2];
    return d->outer ? ole_meth(d->outer, 1, 2, w) : un_add(IF(d, O_UN));
}
static DWORD fw_rel(DH d)
{
    WORD w[2];
    return d->outer ? ole_meth(d->outer, 2, 2, w) : un_rel(IF(d, O_UN));
}
#define UNK3(pre, off) \
static HRES APIC pre##_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv) \
{ return fw_qi(DOF(t, off), r, pv); } \
static DWORD APIC pre##_add(PUNK t) { return fw_add(DOF(t, off)); } \
static DWORD APIC pre##_rel(PUNK t) { return fw_rel(DOF(t, off)); }
UNK3(oo, O_OO)
UNK3(do, O_DO)
UNK3(ps, O_PS)
UNK3(vo, O_VO)
UNK3(ro, O_RO)
UNK3(oc, O_OC)
UNK3(ol, O_OL)

/* Weiterreichen an den laufenden Server: Argumente ab a, n Worte */
static HRES fwd(PUNK o, WORD k, WORD n, WORD FAR *a)
{
    WORD w[16], i;
    if (!o)
        return OLE_E_NOTRUNNING;
    for (i = 0; i < n; i++)
        w[2 + i] = a[i];
    return ole_meth(o, k, 2 + n, w);
}
#define ARGS(x) ((WORD FAR *)&(x))

/* Groesse des Bilds fuer eine Ansicht */
static HRES pic_ext(DH d, DWORD asp, long FAR *sz)
{
    struct ce FAR *e = ce_view(d, asp);
    if (asp == 1 && d->mf) {
        sz[0] = d->cx;
        sz[1] = d->cy;
    } else if (e) {
        sz[0] = e->cx;
        sz[1] = e->cy;
    } else
        return OLE_E_BLANK;
    return S_OK;
}

/* ---- IOleObject ---- */
static HRES APIC oo_setsite(PUNK t, PUNK site)
{
    DH d = DOF(t, O_OO);
    cc_add(d, site);
    cc_rel(d, &d->site);
    d->site = site;
    if (running(d))
        fwd(d->srv, 3, 2, ARGS(site));
    return S_OK;
}
static HRES APIC oo_getsite(PUNK t, PUNK FAR *pp)
{
    DH d = DOF(t, O_OO);
    *pp = d->site;
    cc_add(d, d->site);
    return S_OK;
}
static HRES APIC oo_hostnames(PUNK t, LPCSTR a, LPCSTR b)
{
    DH d = DOF(t, O_OO);
    fstrncpy(d->hcont, a ? a : (LPCSTR)"", sizeof(d->hcont) - 1);
    fstrncpy(d->hobj, b ? b : (LPCSTR)"", sizeof(d->hobj) - 1);
    if (running(d))
        fwd(d->srv, 5, 4, ARGS(a));
    return S_OK;
}
static HRES APIC oo_close(PUNK t, DWORD how)
{
    DH d = DOF(t, O_OO);
    HRES r = S_OK;
    if (!running(d))
        return S_OK;
    cache_pull(d);
    if (!d->link)                               /* Verknuepfung: nur loesen */
        r = fwd(d->srv, 6, 2, ARGS(how));
    stop(d);
    return r;
}
static HRES APIC oo_setmk(PUNK t, DWORD which, PUNK mk)
{
    DH d = DOF(t, O_OO);
    (void)mk;
    return running(d) ? fwd(d->srv, 7, 4, ARGS(which)) : S_OK;
}
static HRES APIC oo_getmk(PUNK t, DWORD assign, DWORD which, PUNK FAR *pp)
{
    DH d = DOF(t, O_OO);
    WORD w[8];
    (void)assign;
    if (running(d))
        return fwd(d->srv, 8, 6, ARGS(assign));
    *pp = 0;
    if (!d->site)
        return E_FAIL;
    w[2] = LOWORD(assign); w[3] = HIWORD(assign);
    w[4] = LOWORD(which); w[5] = HIWORD(which);
    w[6] = OFFOF(pp); w[7] = SELOF(pp);
    return cc(d, d->site, 4, 8, w);             /* IOleClientSite::GetMoniker */
}
static HRES APIC oo_initdata(PUNK t, PUNK dob, BOOL cr, DWORD res)
{
    DH d = DOF(t, O_OO);
    (void)cr; (void)res;
    return running(d) ? fwd(d->srv, 9, 5, ARGS(dob)) : OLE_E_NOTRUNNING;
}
static HRES APIC oo_clipdata(PUNK t, DWORD res, PUNK FAR *pp)
{
    DH d = DOF(t, O_OO);
    (void)pp;
    if (running(d))
        return fwd(d->srv, 10, 4, ARGS(res));
    *pp = 0;
    return OLE_E_NOTRUNNING;
}
static HRES APIC oo_doverb(PUNK t, long verb, void FAR *msg, PUNK site, long li, WORD hwnd,
                           void FAR *rc)
{
    DH d = DOF(t, O_OO);
    HRES r;
    (void)msg; (void)site; (void)li; (void)hwnd; (void)rc;
    if ((r = run(d)) != S_OK)
        return r;
    r = fwd(d->srv, 11, 11, ARGS(verb));
    if (running(d))
        cache_pull(d);
    return r;
}
static HRES APIC oo_enumverbs(PUNK t, void FAR * FAR *pp)
{
    DH d = DOF(t, O_OO);
    HRES r;
    if (d->stat) {
        *pp = 0;
        return 0x80040180UL;                    /* OLEOBJ_E_NOVERBS       */
    }
    /* wie Windows 3.1 (Wine: DefaultHandler_EnumVerbs) aus der
       Registrierung, der Server nur, wenn dort nichts steht; vorher
       bekam Word vom laufenden Excel/Graph OLE_S_USEREG ohne Verben und
       schrieb "Zum Bearbeiten muessen Sie doppelklicken" statt
       "Doppelklicken zum ..." in die Statuszeile */
    if ((r = OleRegEnumVerbs(&d->clsid, pp)) == S_OK || !running(d))
        return r;
    r = fwd(d->srv, 12, 2, ARGS(pp));
    return r == 0x00040000UL ? 0x80040180UL : r;  /* OLEOBJ_E_NOVERBS */
}
static HRES APIC oo_update(PUNK t)
{
    DH d = DOF(t, O_OO);
    HRES r;
    if (!running(d))
        return d->mf ? S_OK : OLE_E_NOTRUNNING;
    r = fwd(d->srv, 13, 0, 0);
    cache_pull(d);
    return r;
}
static HRES APIC oo_uptodate(PUNK t)
{
    DH d = DOF(t, O_OO);
    return running(d) ? fwd(d->srv, 14, 0, 0) : OLE_E_NOTRUNNING;
}
static HRES APIC oo_userclsid(PUNK t, GUID16 FAR *c)
{
    DH d = DOF(t, O_OO);
    if (running(d) && !fwd(d->srv, 15, 2, ARGS(c)))
        return S_OK;
    fmemcpy((void FAR *)c, (void FAR *)&d->clsid, sizeof(GUID16));
    return S_OK;
}
/* Art eines statischen Objekts, wie sie OLE 2 in der Registrierung hat */
static HRES stat_type(DH d, char FAR * FAR *pp)
{
    static const char __far s_mf[] = "Bild (Metadatei)", __far s_dib[] = "Bild (DIB)";
    if (!pp)
        return E_INVALIDARG;
    if ((*pp = (char FAR *)ole_malloc(24)) == 0)
        return E_OUTOFMEMORY;
    fstrncpy(*pp, d->pcf == CF_DIB ? s_dib : s_mf, 24);
    return S_OK;
}
static HRES APIC oo_usertype(PUNK t, DWORD form, char FAR * FAR *pp)
{
    DH d = DOF(t, O_OO);
    HRES r;
    if (d->stat)
        return stat_type(d, pp);
    /* Registrierung zuerst wie Windows 3.1: Word zeigt in WfW bei Graph 5
       "Microsoft Graph 5.0" (Schluessel), der laufende Server sagt
       "Microsoft Graph 5.0 Diagramm" */
    if ((r = OleRegGetUserType(&d->clsid, form, pp)) == S_OK || !running(d))
        return r;
    return fwd(d->srv, 16, 4, ARGS(form));
}
static HRES APIC oo_setextent(PUNK t, DWORD asp, long FAR *sz)
{
    DH d = DOF(t, O_OO);
    (void)sz;
    return running(d) ? fwd(d->srv, 17, 4, ARGS(asp)) : OLE_E_NOTRUNNING;
}
static HRES APIC oo_getextent(PUNK t, DWORD asp, long FAR *sz)
{
    DH d = DOF(t, O_OO);
    (void)sz;
    if (running(d) && !fwd(d->srv, 18, 4, ARGS(asp)))
        return S_OK;
    return pic_ext(d, asp, sz);
}
static HRES APIC oo_advise(PUNK t, PUNK sink, DWORD FAR *conn)
{
    DH d = DOF(t, O_OO);
    if (!sink || !conn)
        return E_INVALIDARG;
    if (d->sink)
        return OLE_E_ADVISENOTSUPPORTED;        /* eine Senke reicht hier */
    cc_add(d, sink);
    d->sink = sink;
    *conn = 1;
    return S_OK;
}
static HRES APIC oo_unadvise(PUNK t, DWORD conn)
{
    DH d = DOF(t, O_OO);
    if (conn != 1 || !d->sink)
        return 0x80040004UL;                    /* OLE_E_NOCONNECTION     */
    cc_rel(d, &d->sink);
    return S_OK;
}
static HRES APIC oo_enumadv(PUNK t, PUNK FAR *pp) { (void)t; *pp = 0; return E_NOTIMPL; }
static HRES APIC oo_misc(PUNK t, DWORD asp, DWORD FAR *st)
{
    DH d = DOF(t, O_OO);
    if (running(d) && !fwd(d->srv, 22, 4, ARGS(asp)))
        return S_OK;
    if (d->stat) {                              /* RENDERINGISDEVICEINDEPENDENT, */
        *st = 0x218;                            /* CANTLINKINSIDE, STATIC  */
        return S_OK;
    }
    return OleRegGetMiscStatus(&d->clsid, asp, st);
}
static HRES APIC oo_colors(PUNK t, void FAR *lp)
{
    DH d = DOF(t, O_OO);
    return running(d) ? fwd(d->srv, 23, 2, ARGS(lp)) : OLE_E_NOTRUNNING;
}

/* ---- IDataObject: laufend vom Server, sonst das Bild ---- */
static HRES mfpict_give(WORD src, long cx, long cy, struct stgm FAR *md);
static HRES mfpict_out(DH d, WORD FAR *fe, struct stgm FAR *md)
{
    WORD h = ce_find(d, fe[0], *(DWORD FAR *)(fe + 3));
    if (h > 1 && d->x[h - 2].h && (fe[7] & d->x[h - 2].ty)) {
        struct ce FAR *e = &d->x[h - 2];
        if (e->cf == CF_METAFILEPICT)
            return mfpict_give(e->h, e->cx, e->cy, md);
        if ((h = OleDuplicateData(e->h, e->cf, 0x2042)) == 0)
            return E_OUTOFMEMORY;
        md->tymed = TYMED_HGLOBAL;
        md->h = h;
        md->rel = 0;
        return S_OK;
    }
    if (d->cache_only && !(fe[0] == CF_DIB && d->pcf == CF_DIB) && h != 1)
        return OLE_E_BLANK;
    if (fe[0] == CF_DIB && d->mf && d->pcf == CF_DIB && (fe[7] & TYMED_HGLOBAL)) {
        if ((h = OleDuplicateData(d->mf, CF_DIB, 0x2042)) == 0)
            return E_OUTOFMEMORY;
        md->tymed = TYMED_HGLOBAL;
        md->h = h;
        md->rel = 0;
        return S_OK;
    }
    if (d->mf && d->pcf != CF_METAFILEPICT)
        return DV_E_FORMATETC;
    if (fe[0] != CF_METAFILEPICT || !(fe[7] & TYMED_MFPICT) || LOWORD(*(DWORD FAR *)(fe + 3)) != 1)
        return DV_E_FORMATETC;
    if (!d->mf)
        return OLE_E_BLANK;
    return mfpict_give(d->mf, d->cx, d->cy, md);
}
static HRES mfpict_give(WORD src, long cx, long cy, struct stgm FAR *md)
{
    WORD h, mf;
    short FAR *mp;
    if (!(mf = mf_copy(src)))
        return E_OUTOFMEMORY;
    if (!(h = GlobalAlloc(0x2042, 8))) {
        GlobalFree(mf);
        return E_OUTOFMEMORY;
    }
    mp = (short FAR *)GlobalLock(h);
    mp[0] = 8;                                  /* MM_ANISOTROPIC         */
    mp[1] = (short)cx;
    mp[2] = (short)cy;
    mp[3] = (short)mf;
    md->tymed = TYMED_MFPICT;
    md->h = h;
    md->rel = 0;
    return S_OK;
}
static HRES APIC do_getdata(PUNK t, WORD FAR *fe, struct stgm FAR *md)
{
    DH d = DOF(t, O_DO);
    HRES r;
    if (running(d) && d->srvdo) {
        r = fwd(d->srvdo, 3, 4, ARGS(fe));
        if (!(r & 0x80000000UL) || fe[0] != CF_METAFILEPICT)
            return r;
    }
    return mfpict_out(d, fe, md);
}
static HRES APIC do_gethere(PUNK t, WORD FAR *fe, void FAR *md)
{
    DH d = DOF(t, O_DO);
    (void)md;
    return running(d) ? fwd(d->srvdo, 4, 4, ARGS(fe)) : OLE_E_NOTRUNNING;
}
static HRES APIC do_query(PUNK t, WORD FAR *fe)
{
    DH d = DOF(t, O_DO);
    WORD k;
    if (running(d) && d->srvdo && !fwd(d->srvdo, 5, 2, ARGS(fe)))
        return S_OK;
    k = ce_find(d, fe[0], *(DWORD FAR *)(fe + 3));
    if (k > 1 && d->x[k - 2].h && (fe[7] & d->x[k - 2].ty))
        return S_OK;
    return d->mf && fe[0] == d->pcf && (fe[7] & (d->pcf == CF_DIB ? TYMED_HGLOBAL : TYMED_MFPICT))
         ? S_OK : S_FALSE;
}
static HRES APIC do_canon(PUNK t, WORD FAR *fi, WORD FAR *fo)
{
    DH d = DOF(t, O_DO);
    (void)fo;
    return running(d) ? fwd(d->srvdo, 6, 4, ARGS(fi)) : OLE_E_NOTRUNNING;
}
static HRES APIC oc_setdata(PUNK t, WORD FAR *fe, struct stgm FAR *md, BOOL rel);
static HRES APIC do_setdata(PUNK t, WORD FAR *fe, void FAR *md, BOOL rel)
{
    DH d = DOF(t, O_DO);
    if (d->cache_only)                          /* der Bildspeicher selbst */
        return oc_setdata(IF(d, O_OC), fe, (struct stgm FAR *)md, rel);
    return running(d) ? fwd(d->srvdo, 7, 5, ARGS(fe)) : OLE_E_NOTRUNNING;
}
static HRES APIC do_enumfe(PUNK t, DWORD dir, PUNK FAR *pp)
{
    DH d = DOF(t, O_DO);
    (void)pp;
    if (running(d))
        return fwd(d->srvdo, 8, 4, ARGS(dir));
    *pp = 0;
    return OLE_E_NOTRUNNING;
}
static HRES APIC do_dadvise(PUNK t, WORD FAR *fe, DWORD advf, PUNK sink, DWORD FAR *conn)
{
    DH d = DOF(t, O_DO);
    (void)advf; (void)sink; (void)conn;
    return running(d) ? fwd(d->srvdo, 9, 8, ARGS(fe)) : OLE_E_ADVISENOTSUPPORTED;
}
static HRES APIC do_dunadvise(PUNK t, DWORD conn)
{
    DH d = DOF(t, O_DO);
    return running(d) ? fwd(d->srvdo, 10, 2, ARGS(conn)) : 0x80040004UL;
}
static HRES APIC do_enumadv(PUNK t, PUNK FAR *pp) { (void)t; *pp = 0; return OLE_E_ADVISENOTSUPPORTED; }

/* ---- Strom "\1Ole" einer Verknuepfung ([MS-OLEDS] 2.3.3 OLEStream:
   Version 02000001h, Flags 1, Aktualisierung, 0, Groessen jeweils + 4,
   Moniker als CLSID + Daten, -1, Klasse der Quelle, Rest Zeiten) ---- */
static const char __far ole1_name[] = "\1Ole";
static HRES swr(PUNK s, const void FAR *p, DWORD n)
{
    WORD w[8];
    DWORD got = 0;
    w[2] = OFFOF(p); w[3] = SELOF(p);
    w[4] = LOWORD(n); w[5] = HIWORD(n);
    w[6] = OFFOF(&got); w[7] = SELOF(&got);
    return ole_meth(s, 4, 8, w) ? STG_E_WRITEFAULT : got == n ? S_OK : STG_E_WRITEFAULT;
}
static HRES srd(PUNK s, void FAR *p, DWORD n)
{
    WORD w[8];
    DWORD got = 0;
    w[2] = OFFOF(p); w[3] = SELOF(p);
    w[4] = LOWORD(n); w[5] = HIWORD(n);
    w[6] = OFFOF(&got); w[7] = SELOF(&got);
    return ole_meth(s, 3, 8, w) ? STG_E_READFAULT : got == n ? S_OK : STG_E_READFAULT;
}
static HRES sskip(PUNK s, DWORD n)
{
    WORD w[10];
    w[2] = LOWORD(n); w[3] = HIWORD(n); w[4] = w[5] = 0;
    w[6] = 1; w[7] = 0;                         /* STREAM_SEEK_CUR        */
    w[8] = w[9] = 0;
    return ole_meth(s, 5, 10, w);
}
static HRES ole1_write(DH d, PUNK stg)
{
    PUNK stm = 0, tmp = 0;
    DWORD h[6], pos[2], n;
    WORD w[12], hg = 0;
    BYTE z[32];
    HRES r;
    if (!d->mk)
        return E_FAIL;
    if ((r = CreateStreamOnHGlobal(0, 1, (void FAR * FAR *)&tmp)) != 0)
        return r;
    if ((r = Ole2SaveToStream(d->mk, tmp)) != 0) {
        s_rel(&tmp);
        return r;
    }
    w[2] = w[3] = w[4] = w[5] = 0;
    w[6] = 1; w[7] = 0;
    w[8] = OFFOF(pos); w[9] = SELOF(pos);
    pos[0] = pos[1] = 0;
    ole_meth(tmp, 5, 10, w);                    /* Groesse = Stelle       */
    n = pos[0];
    GetHGlobalFromStream(tmp, &hg);
    w[2] = OFFOF(ole1_name); w[3] = SELOF(ole1_name);
    w[4] = 0x1012; w[5] = 0;
    w[6] = w[7] = w[8] = w[9] = 0;
    w[10] = OFFOF(&stm); w[11] = SELOF(&stm);
    if ((r = ole_meth(stg, 3, 12, w)) != 0 || !stm) {
        s_rel(&tmp);
        return r ? r : E_FAIL;
    }
    h[0] = 0x02000001UL;
    h[1] = 1;                                   /* Verknuepfung           */
    h[2] = d->upd ? d->upd : 1;
    h[3] = 0;
    h[4] = 0;                                   /* kein ReservedMoniker   */
    h[5] = 0;                                   /* kein relativer Moniker */
    r = swr(stm, h, sizeof(h));
    n += 4;
    if (!r)
        r = swr(stm, &n, 4);
    if (!r)
        r = swr(stm, (void FAR *)GlobalLock(hg), n - 4);
    h[0] = 0xFFFFFFFFUL;
    if (!r)
        r = swr(stm, h, 4);
    if (!r)
        r = swr(stm, &d->clsid, 16);
    fmemset(z, 0, sizeof(z));
    if (!r)                                     /* Name (leer), Reserved2,  */
        r = swr(stm, z, 32);                    /* drei Zeiten              */
    s_rel(&stm);
    s_rel(&tmp);
    return r;
}
static void ole1_read(DH d, PUNK stg)
{
    PUNK stm = 0, rel = 0, abs = 0;
    DWORD h[5], n;
    WORD w[12];
    GUID16 g;
    w[2] = OFFOF(ole1_name); w[3] = SELOF(ole1_name);
    w[4] = w[5] = 0;
    w[6] = 0x10; w[7] = 0;
    w[8] = w[9] = 0;
    w[10] = OFFOF(&stm); w[11] = SELOF(&stm);
    if (ole_meth(stg, 4, 12, w) || !stm)
        return;
    if (srd(stm, h, sizeof(h)) || h[0] != 0x02000001UL || !(h[1] & 1))
        goto aus;
    d->upd = h[2];
    if (h[4] > 4 && sskip(stm, h[4] - 4))
        goto aus;
    fmemset((void FAR *)&g, 0, sizeof(g));
    g.d1 = IID_IMONIKER; g.d4[0] = 0xC0; g.d4[7] = 0x46;
    if (srd(stm, &n, 4))
        goto aus;
    if (n > 4 && Ole2LoadFromStream(stm, &g, (void FAR * FAR *)&rel))
        goto aus;
    if (srd(stm, &n, 4) || n <= 4 || Ole2LoadFromStream(stm, &g, (void FAR * FAR *)&abs))
        goto aus;
    if (d->mk)
        s_rel(&d->mk);
    d->mk = abs;                                /* relative Moniker setzen  */
    abs = 0;                                    /* einen Container voraus:  */
    d->link = 1;                                /* der absolute gilt        */
    if (!srd(stm, h, 4) && h[0] == 0xFFFFFFFFUL)
        srd(stm, &d->clsid, 16);
aus:
    if (rel)
        s_rel(&rel);
    if (abs)
        s_rel(&abs);
    s_rel(&stm);
}

/* ---- IPersistStorage ---- */
static HRES APIC ps_classid(PUNK t, GUID16 FAR *c)
{
    DH d = DOF(t, O_PS);
    if (d->link) {                              /* CLSID_StdOleLink        */
        fmemset((void FAR *)c, 0, sizeof(GUID16));
        c->d1 = CLSID_STDOLELINK; c->d4[0] = 0xC0; c->d4[7] = 0x46;
        return S_OK;
    }
    fmemcpy((void FAR *)c, (void FAR *)&d->clsid, sizeof(GUID16));
    return S_OK;
}
static HRES APIC ps_isdirty(PUNK t)
{
    DH d = DOF(t, O_PS);
    if (running(d) && d->srvps && fwd(d->srvps, 4, 0, 0) == S_OK)
        return S_OK;
    return d->dirty ? S_OK : S_FALSE;
}
static void keep_stg(DH d, PUNK stg)
{
    WORD w[2];
    if (stg)
        ole_meth(stg, 1, 2, w);
    s_rel(&d->stg);
    d->stg = stg;
}
static HRES APIC ps_initnew(PUNK t, PUNK stg)
{
    DH d = DOF(t, O_PS);
    keep_stg(d, stg);
    d->loaded = 0;
    if (running(d) && d->srvps)
        return fwd(d->srvps, 5, 2, ARGS(stg));
    return S_OK;
}
static HRES APIC ps_load(PUNK t, PUNK stg)
{
    DH d = DOF(t, O_PS);
    keep_stg(d, stg);
    d->loaded = 1;
    if (!d->cache_only) {
        GUID16 g;
        if (!ReadClassStg(stg, &g) && (g.d1 || g.d2 || g.d3)) {
            if (ole_isiid(&g, CLSID_STDOLELINK))
                ole1_read(d, stg);              /* Verknuepfung          */
            else
                fmemcpy((void FAR *)&d->clsid, (void FAR *)&g, sizeof(g));
        }
        d->stat = is_static(&d->clsid);
    }
    cache_load(d, stg);
    if (d->stat && !d->mf)
        cont_load(d, stg);
    d->dirty = 0;
    if (running(d) && d->srvps)
        return fwd(d->srvps, 6, 2, ARGS(stg));
    return S_OK;
}
static HRES APIC ps_save(PUNK t, PUNK stg, BOOL same)
{
    DH d = DOF(t, O_PS);
    HRES r = S_OK;
    WORD w[10];
    if (d->link) {                              /* Daten liegen bei der Quelle */
        if (running(d))
            cache_pull(d);
        r = ole1_write(d, stg);
        cache_save(d, stg);
        d->dirty = 0;
        return r;
    }
    if (running(d) && d->srvps) {
        cache_pull(d);
        r = fwd(d->srvps, 7, 3, ARGS(stg));
        if (r & 0x80000000UL)
            return r;
        if (same || stg == d->stg)              /* jetzt mit Inhalt: der  */
            d->loaded = 1;                      /* naechste Server laedt  */
    } else if (!same && d->stg && stg && d->stg != stg) {
        w[2] = w[3] = 0;                        /* alles kopieren          */
        w[4] = w[5] = w[6] = w[7] = 0;
        w[8] = OFFOF(stg); w[9] = SELOF(stg);
        ole_meth(d->stg, 7, 10, w);             /* CopyTo                  */
    }
    cache_save(d, stg);
    d->dirty = 0;
    return r;
}
static HRES APIC ps_done(PUNK t, PUNK stg)
{
    DH d = DOF(t, O_PS);
    if (stg) {
        keep_stg(d, stg);
        d->loaded = 1;
    }
    if (running(d) && d->srvps)
        return fwd(d->srvps, 8, 2, ARGS(stg));
    return S_OK;
}
static HRES APIC ps_handsoff(PUNK t)
{
    DH d = DOF(t, O_PS);
    s_rel(&d->stg);
    if (running(d) && d->srvps)
        return fwd(d->srvps, 9, 0, 0);
    return S_OK;
}

/* ---- IViewObject2: das Bild zeichnen ---- */
static HRES draw(DH d, DWORD asp, HDC h, const long FAR *rc)
{
    short n;
    POINT pt[2];
    WORD mf = asp == 1 ? d->mf : 0, pcf = d->pcf;
    long cx = d->cx, cy = d->cy;
    if (!mf) {
        struct ce FAR *e = ce_view(d, asp);
        if (!e)
            return OLE_E_BLANK;
        mf = e->h;
        pcf = e->cf;
        cx = e->cx;
        cy = e->cy;
    }
    /* das Rechteck gilt in logischen Einheiten des DC (Container mit
       eigener Abbildung, z. B. KwikDraw) - erst in Geraetepunkte */
    pt[0].x = (short)rc[0]; pt[0].y = (short)rc[1];
    pt[1].x = (short)rc[2]; pt[1].y = (short)rc[3];
    if (pcf == CF_DIB) {
        void FAR *b = (void FAR *)GlobalLock(mf);
        WORD o = dib_off((DWORD FAR *)b);
        long bh = *(DWORD FAR *)b == 12 ? ((WORD FAR *)b)[3] : ((long FAR *)b)[2];
        n = SetStretchBltMode(h, 3);            /* COLORONCOLOR            */
        StretchDIBits(h, pt[0].x, pt[0].y, pt[1].x - pt[0].x, pt[1].y - pt[0].y, 0, 0,
                      ((WORD FAR *)b)[2],                 /* in beiden Koepfen gleich */
                      (short)(bh < 0 ? -bh : bh), (BYTE FAR *)b + o, b, 0, 0x00CC0020UL);
        SetStretchBltMode(h, n);
        return S_OK;
    }
    LPtoDP(h, pt, 2);
    n = SaveDC(h);
    SetMapMode(h, 8);                           /* MM_ANISOTROPIC          */
    SetWindowOrg(h, 0, 0);
    SetWindowExt(h, cx > 0 && cx < 32767 ? (short)cx : 1000,
                 cy > 0 && cy < 32767 ? (short)cy : 1000);
    SetViewportOrg(h, pt[0].x, pt[0].y);
    SetViewportExt(h, pt[1].x - pt[0].x, pt[1].y - pt[0].y);
    PlayMetaFile(h, mf);
    RestoreDC(h, n);
    return S_OK;
}
static HRES APIC vo_draw(PUNK t, DWORD asp, long li, void FAR *pva, void FAR *ptd, WORD hic,
                         WORD hdc, const long FAR *rc, const long FAR *wrc, void FAR *fn, DWORD dw)
{
    (void)li; (void)pva; (void)ptd; (void)hic; (void)wrc; (void)fn; (void)dw;
    if (!rc)
        return E_INVALIDARG;
    return draw(DOF(t, O_VO), asp, (HDC)hdc, rc);
}
static HRES APIC vo_colors(PUNK t, DWORD asp, long li, void FAR *pva, void FAR *ptd, WORD hic,
                           void FAR * FAR *pp)
{
    (void)t; (void)asp; (void)li; (void)pva; (void)ptd; (void)hic;
    *pp = 0;
    return S_FALSE;
}
static HRES APIC vo_freeze(PUNK t, DWORD asp, long li, void FAR *pva, DWORD FAR *pf)
{
    (void)t; (void)asp; (void)li; (void)pva;
    *pf = 1;
    return S_OK;
}
static HRES APIC vo_unfreeze(PUNK t, DWORD f) { (void)t; (void)f; return S_OK; }
static HRES APIC vo_setadv(PUNK t, DWORD asp, DWORD advf, PUNK sink)
{
    DH d = DOF(t, O_VO);
    cc_add(d, sink);
    cc_rel(d, &d->vsink);
    d->vsink = sink;
    d->vaspect = asp;
    d->vadvf = advf;
    if (advf & ADVF_PRIMEFIRST)
        view_changed(d, asp);
    return S_OK;
}
static HRES APIC vo_getadv(PUNK t, DWORD FAR *asp, DWORD FAR *advf, PUNK FAR *pp)
{
    DH d = DOF(t, O_VO);
    if (asp)
        *asp = d->vaspect;
    if (advf)
        *advf = d->vsink ? d->vadvf : 0;
    if (pp) {
        *pp = d->vsink;
        cc_add(d, d->vsink);
    }
    return S_OK;
}
static HRES APIC vo_extent(PUNK t, DWORD asp, long li, void FAR *ptd, long FAR *sz)
{
    DH d = DOF(t, O_VO);
    (void)li; (void)ptd;
    return pic_ext(d, asp, sz);
}

/* ---- IRunnableObject ---- */
static HRES APIC ro_class(PUNK t, GUID16 FAR *c)
{
    fmemcpy((void FAR *)c, (void FAR *)&DOF(t, O_RO)->clsid, sizeof(GUID16));
    return S_OK;
}
static HRES APIC ro_run(PUNK t, PUNK bc) { (void)bc; return run(DOF(t, O_RO)); }
static BOOL APIC ro_isrun(PUNK t) { return running(DOF(t, O_RO)); }
static HRES APIC ro_lock(PUNK t, BOOL l, BOOL c) { (void)t; (void)l; (void)c; return S_OK; }
static HRES APIC ro_contained(PUNK t, BOOL c) { (void)t; (void)c; return S_OK; }

/* ---- IOleCache(2) ---- */
static HRES APIC oc_cache(PUNK t, WORD FAR *fe, DWORD advf, DWORD FAR *conn)
{
    DH d = DOF(t, O_OC);
    WORD k;
    DWORD asp;
    if (conn)
        *conn = 0;
    /* Bitmaps als GDI-Griff und eigene Medien haelt der Speicher nicht */
    if (!fe || !fe[0] || !(fe[7] & (fe[0] == CF_METAFILEPICT ? TYMED_MFPICT : TYMED_HGLOBAL)))
        return CACHE_S_FORMATETC_NOTSUPPORTED;
    asp = *(DWORD FAR *)(fe + 3);
    k = ce_find(d, fe[0], asp);
    if (k > 1 || (k == 1 && d->on)) {
        if (conn)
            *conn = k;
        return CACHE_S_SAMECACHE;
    }
    if (k == 1) {
        d->render = d->on = 1;
        d->advf = advf;
    } else {
        if ((k = ce_new(d, fe[0], asp)) == 0)
            return E_OUTOFMEMORY;
        d->x[k - 2].advf = advf;
    }
    if (conn)
        *conn = k;
    d->dirty = 1;
    if (running(d))
        cache_pull(d);
    return S_OK;
}
static HRES APIC oc_uncache(PUNK t, DWORD conn)
{
    DH d = DOF(t, O_OC);
    if (conn == 1 && (d->on || d->mf)) {
        d->render = d->on = 0;
        mf_free(d);
    } else if (conn > 1 && conn < NCE + 2 && d->x[(WORD)conn - 2].cf)
        ce_free(&d->x[(WORD)conn - 2]);
    else
        return OLE_E_NOCONNECTION;
    d->dirty = 1;
    return S_OK;
}
static HRES APIC oc_enum(PUNK t, PUNK FAR *pp)
{
    DH d = DOF(t, O_OC);
    WORD r[NCE + 1][15], i, n = 0;
    fmemset((void FAR *)r, 0, sizeof(r));
    for (i = 0; i <= NCE; i++) {
        struct ce FAR *e = &d->x[i - 1];
        if (i ? !e->cf : !d->on && !d->mf)
            continue;
        r[n][0] = i ? e->cf : d->pcf;
        *(DWORD FAR *)&r[n][3] = i ? e->asp : 1;
        r[n][5] = r[n][6] = 0xFFFF;
        r[n][7] = i ? e->ty : d->pcf == CF_DIB ? TYMED_HGLOBAL : TYMED_MFPICT;
        *(DWORD FAR *)&r[n][9] = i ? e->advf : d->advf;
        r[n][13] = i + 1;
        n++;
    }
    return ole_enum_adv(r[0], n, pp);
}
static HRES APIC oc_init(PUNK t, PUNK dob)
{
    DH d = DOF(t, O_OC);
    PUNK keep = d->srvdo;
    d->srvdo = dob;
    cache_pull(d);
    d->srvdo = keep;
    return S_OK;
}
static HRES APIC oc_setdata(PUNK t, WORD FAR *fe, struct stgm FAR *md, BOOL rel)
{
    DH d = DOF(t, O_OC);
    WORD k;
    DWORD asp;
    if (!fe || !md)
        return E_INVALIDARG;
    asp = *(DWORD FAR *)(fe + 3);
    if ((k = ce_find(d, fe[0], asp)) == 0)
        return OLE_E_BLANK;
    if (md->tymed != (fe[0] == CF_METAFILEPICT ? TYMED_MFPICT : TYMED_HGLOBAL))
        return DV_E_FORMATETC;
    if (k == 1 ? !mf_take(d, LOWORD(md->h)) : !ce_take(d, &d->x[k - 2], md))
        return E_OUTOFMEMORY;
    if (rel)
        ReleaseStgMedium(md);
    view_changed(d, asp);
    return S_OK;
}
/* IOleCache2::UpdateCache, 10h: nur, wenn noch kein Bild da ist */
static HRES APIC oc_update(PUNK t, PUNK dob, DWORD fl, void FAR *res)
{
    DH d = DOF(t, O_OC);
    (void)res;
    if ((fl & 0x10) && d->mf)
        return S_OK;
    if (dob)
        return oc_init(t, dob);
    if (!running(d))
        return OLE_E_NOTRUNNING;
    cache_pull(d);
    return S_OK;
}
/* DiscardCache: 0 vorher sichern; 1 verwerfen, der Stand im Speicher gilt */
static HRES APIC oc_discard(PUNK t, DWORD opt)
{
    DH d = DOF(t, O_OC);
    if (!d->stg)
        return OLE_E_NOTRUNNING;
    if (opt)
        cache_load(d, d->stg);
    else if (d->dirty)
        cache_save(d, d->stg);
    return S_OK;
}

/* ---- eigene Senke beim Server (laeuft in dessen Task) ---- */
static HRES APIC as_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (ole_isiid(r, IID_IUNKNOWN) || ole_isiid(r, IID_IADVSINK)) {
        DOF(t, O_AS)->refs++;
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static DWORD APIC as_add(PUNK t) { return ++DOF(t, O_AS)->refs; }
static DWORD APIC as_rel(PUNK t) { return un_rel(IF(DOF(t, O_AS), O_UN)); }
static void APIC as_data(PUNK t, WORD FAR *fe, struct stgm FAR *md)
{
    DH d = DOF(t, O_AS);
    if (d->render && fe && md && fe[0] == CF_METAFILEPICT && md->tymed == TYMED_MFPICT &&
        *(DWORD FAR *)(fe + 3) == 1 && mf_take(d, LOWORD(md->h)))
        view_changed(d, 1);
}
static void APIC as_view(PUNK t, DWORD asp, long li)
{
    DH d = DOF(t, O_AS);
    (void)li;
    view_changed(d, asp);
}
static void APIC as_rename(PUNK t, PUNK mk)
{
    DH d = DOF(t, O_AS);
    WORD w[4];
    if (d->sink) {
        w[2] = OFFOF(mk); w[3] = SELOF(mk);
        cc(d, d->sink, 5, 4, w);
    }
}
static void APIC as_save(PUNK t)
{
    DH d = DOF(t, O_AS);
    WORD w[2];
    cache_pull(d);
    if (d->sink)
        cc(d, d->sink, 6, 2, w);
}
static void APIC as_close(PUNK t)
{
    DH d = DOF(t, O_AS);
    WORD w[2];
    d->srvgone = 1;                             /* Abbau beim naechsten Aufruf */
    if (d->sink)
        cc(d, d->sink, 7, 2, w);
}

/* ---- IOleLink ---- */
static HRES APIC ol_setupd(PUNK t, DWORD u) { DOF(t, O_OL)->upd = u; return S_OK; }
static HRES APIC ol_getupd(PUNK t, DWORD FAR *u)
{
    DH d = DOF(t, O_OL);
    *u = d->upd ? d->upd : 1;                   /* OLEUPDATE_ALWAYS       */
    return S_OK;
}
static HRES APIC ol_setmk(PUNK t, PUNK mk, const GUID16 FAR *c)
{
    DH d = DOF(t, O_OL);
    WORD w[2];
    stop(d);
    if (mk)
        ole_meth(mk, 1, 2, w);
    if (d->mk)
        s_rel(&d->mk);
    d->mk = mk;
    if (c)
        fmemcpy((void FAR *)&d->clsid, (void FAR *)c, sizeof(GUID16));
    d->dirty = 1;
    return S_OK;
}
static HRES APIC ol_getmk(PUNK t, PUNK FAR *pp)
{
    DH d = DOF(t, O_OL);
    WORD w[2];
    *pp = d->mk;
    if (!d->mk)
        return 0x800401E3UL;                    /* MK_E_UNAVAILABLE       */
    ole_meth(d->mk, 1, 2, w);
    return S_OK;
}
static HRES APIC ol_setdn(PUNK t, LPCSTR s)
{
    PUNK bc = 0, mk = 0;
    DWORD n = 0;
    HRES r;
    CreateBindCtx(0, (void FAR * FAR *)&bc);
    r = MkParseDisplayName(bc, s, &n, (void FAR * FAR *)&mk);
    if (bc)
        s_rel(&bc);
    if (r)
        return r;
    r = ol_setmk(t, mk, 0);
    s_rel(&mk);
    return r;
}
static HRES APIC ol_getdn(PUNK t, char FAR * FAR *pp)
{
    DH d = DOF(t, O_OL);
    PUNK bc = 0;
    WORD w[8];
    HRES r;
    *pp = 0;
    if (!d->mk)
        return 0x800401E3UL;
    CreateBindCtx(0, (void FAR * FAR *)&bc);
    w[2] = OFFOF(bc); w[3] = SELOF(bc);
    w[4] = w[5] = 0;
    w[6] = OFFOF(pp); w[7] = SELOF(pp);
    r = ole_meth(d->mk, 20, 8, w);
    if (bc)
        s_rel(&bc);
    return r;
}
static HRES APIC ol_bind(PUNK t, DWORD fl, PUNK bc)
{
    (void)fl; (void)bc;
    return run(DOF(t, O_OL));
}
static HRES APIC ol_bindifrun(PUNK t)
{
    DH d = DOF(t, O_OL);
    PUNK bc = 0;
    WORD w[8];
    HRES r;
    if (!d->mk || running(d))
        return S_OK;
    CreateBindCtx(0, (void FAR * FAR *)&bc);
    w[2] = OFFOF(bc); w[3] = SELOF(bc);
    w[4] = w[5] = w[6] = w[7] = 0;
    r = ole_meth(d->mk, 15, 8, w);              /* IMoniker::IsRunning    */
    if (bc)
        s_rel(&bc);
    return r == S_OK ? run(d) : S_OK;
}
static HRES APIC ol_getbound(PUNK t, PUNK FAR *pp)
{
    DH d = DOF(t, O_OL);
    WORD w[2];
    *pp = 0;
    if (!running(d))
        return E_FAIL;
    ole_meth(d->srv, 1, 2, w);
    *pp = d->srv;
    return S_OK;
}
static HRES APIC ol_unbind(PUNK t) { stop(DOF(t, O_OL)); return S_OK; }
static HRES APIC ol_update(PUNK t, PUNK bc)
{
    DH d = DOF(t, O_OL);
    HRES r;
    (void)bc;
    if (running(d)) {
        cache_pull(d);
        return S_OK;
    }
    r = run(d);
    return r;
}

#define FP(f) ((void (__far *)())(f))
static void (__far * const __far vt_un[])() = { FP(un_qi), FP(un_add), FP(un_rel) };
static void (__far * const __far vt_oo[])() = {
    FP(oo_qi), FP(oo_add), FP(oo_rel), FP(oo_setsite), FP(oo_getsite), FP(oo_hostnames),
    FP(oo_close), FP(oo_setmk), FP(oo_getmk), FP(oo_initdata), FP(oo_clipdata), FP(oo_doverb),
    FP(oo_enumverbs), FP(oo_update), FP(oo_uptodate), FP(oo_userclsid), FP(oo_usertype),
    FP(oo_setextent), FP(oo_getextent), FP(oo_advise), FP(oo_unadvise), FP(oo_enumadv),
    FP(oo_misc), FP(oo_colors)
};
static void (__far * const __far vt_do[])() = {
    FP(do_qi), FP(do_add), FP(do_rel), FP(do_getdata), FP(do_gethere), FP(do_query),
    FP(do_canon), FP(do_setdata), FP(do_enumfe), FP(do_dadvise), FP(do_dunadvise), FP(do_enumadv)
};
static void (__far * const __far vt_ps[])() = {
    FP(ps_qi), FP(ps_add), FP(ps_rel), FP(ps_classid), FP(ps_isdirty), FP(ps_initnew),
    FP(ps_load), FP(ps_save), FP(ps_done), FP(ps_handsoff)
};
static void (__far * const __far vt_vo[])() = {
    FP(vo_qi), FP(vo_add), FP(vo_rel), FP(vo_draw), FP(vo_colors), FP(vo_freeze),
    FP(vo_unfreeze), FP(vo_setadv), FP(vo_getadv), FP(vo_extent)
};
static void (__far * const __far vt_ro[])() = {
    FP(ro_qi), FP(ro_add), FP(ro_rel), FP(ro_class), FP(ro_run), FP(ro_isrun), FP(ro_lock),
    FP(ro_contained)
};
static void (__far * const __far vt_oc[])() = {
    FP(oc_qi), FP(oc_add), FP(oc_rel), FP(oc_cache), FP(oc_uncache), FP(oc_enum), FP(oc_init),
    FP(oc_setdata), FP(oc_update), FP(oc_discard)
};
static void (__far * const __far vt_ol[])() = {
    FP(ol_qi), FP(ol_add), FP(ol_rel), FP(ol_setupd), FP(ol_getupd), FP(ol_setmk), FP(ol_getmk),
    FP(ol_setdn), FP(ol_getdn), FP(ol_bind), FP(ol_bindifrun), FP(ol_getbound), FP(ol_unbind),
    FP(ol_update)
};
static void (__far * const __far vt_as[])() = {
    FP(as_qi), FP(as_add), FP(as_rel), FP(as_data), FP(as_view), FP(as_rename), FP(as_save),
    FP(as_close)
};

static DH dh_new(const GUID16 FAR *c, PUNK outer, int cache_only)
{
    WORD h = GlobalAlloc(0x2042, sizeof(struct dh));
    DH d;
    if (!h)
        return 0;
    d = (DH)GlobalLock(h);
    d->vt_un = (void FAR *)vt_un;
    d->vt_oo = (void FAR *)vt_oo;
    d->vt_do = (void FAR *)vt_do;
    d->vt_ps = (void FAR *)vt_ps;
    d->vt_vo = (void FAR *)vt_vo;
    d->vt_ro = (void FAR *)vt_ro;
    d->vt_oc = (void FAR *)vt_oc;
    d->vt_as = (void FAR *)vt_as;
    d->vt_ol = (void FAR *)vt_ol;
    d->refs = 0;
    d->cache_only = (BYTE)cache_only;
    d->render = 1;
    d->task = cur_task;
    d->outer = outer;
    d->pcf = CF_METAFILEPICT;
    d->advf = 2;
    if (c)
        fmemcpy((void FAR *)&d->clsid, (void FAR *)c, sizeof(GUID16));
    d->stat = !cache_only && is_static(&d->clsid);
    return d;
}
static HRES dh_give(DH d, PUNK outer, const GUID16 FAR *iid, void FAR * FAR *pv)
{
    HRES r;
    if (outer) {                                /* Aggregation: innerer IUnknown */
        if (!ole_isiid(iid, IID_IUNKNOWN)) {
            dh_free(d);
            return E_INVALIDARG;
        }
        d->refs = 1;
        *pv = IF(d, O_UN);
        return S_OK;
    }
    d->refs = 1;
    r = un_qi(IF(d, O_UN), iid, pv);
    un_rel(IF(d, O_UN));
    return r;
}

/* ---- Einsprungpunkte (OLE2) ---- */
HRES API OleCreateDefaultHandler(const GUID16 FAR *c, PUNK outer, const GUID16 FAR *iid,
                                 void FAR * FAR *pv)
{
    DH d;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (!(d = dh_new(c, outer, 0)))
        return E_OUTOFMEMORY;
    return dh_give(d, outer, iid, pv);
}
HRES API CreateDataCache(PUNK outer, const GUID16 FAR *c, const GUID16 FAR *iid,
                         void FAR * FAR *pv)
{
    DH d;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (!(d = dh_new(c, outer, 1)))
        return E_OUTOFMEMORY;
    return dh_give(d, outer, iid, pv);
}

/* OleCreate: Handler, InitNew, Client-Site, Server starten */
HRES API Ole2Create(const GUID16 FAR *c, const GUID16 FAR *iid, DWORD render, WORD FAR *fe,
                    PUNK site, PUNK stg, void FAR * FAR *pv)
{
    PUNK oo = 0, ps = 0;
    WORD w[6];
    HRES r;
    if (!pv || !stg)
        return E_INVALIDARG;
    *pv = 0;
    {
        GUID16 g;
        fmemset((void FAR *)&g, 0, sizeof(g));
        g.d1 = IID_IOLEOBJECT; g.d4[0] = 0xC0; g.d4[7] = 0x46;
        if ((r = OleCreateDefaultHandler(c, 0, &g, (void FAR * FAR *)&oo)) != S_OK)
            return r;
    }
    {
        DH d = DOF(oo, O_OO);
        d->render = render == 1 || (render == 2 && fe && fe[0] == CF_METAFILEPICT);
    }
    if (!qi_of(oo, IID_IPERSISTSTG, &ps)) {
        w[2] = OFFOF(stg); w[3] = SELOF(stg);
        r = ole_meth(ps, 5, 4, w);              /* InitNew                */
        s_rel(&ps);
    }
    if (site) {
        w[2] = OFFOF(site); w[3] = SELOF(site);
        ole_meth(oo, 3, 4, w);                  /* SetClientSite          */
    }
    r = run(DOF(oo, O_OO));
    if (r & 0x80000000UL) {
        s_rel(&oo);
        return r;
    }
    w[2] = OFFOF(iid); w[3] = SELOF(iid);
    w[4] = OFFOF(pv); w[5] = SELOF(pv);
    r = ole_meth(oo, 0, 6, w);
    s_rel(&oo);
    return r;
}
/* OleLoad: Klasse aus dem Speicher, Handler, Client-Site, Load */
HRES API OleLoad(PUNK stg, const GUID16 FAR *iid, PUNK site, void FAR * FAR *pv)
{
    GUID16 c, g;
    PUNK oo = 0, ps = 0;
    WORD w[6];
    HRES r;
    if (!pv || !stg)
        return E_INVALIDARG;
    *pv = 0;
    if ((r = ReadClassStg(stg, &c)) & 0x80000000UL)
        return r;
    fmemset((void FAR *)&g, 0, sizeof(g));
    g.d1 = IID_IOLEOBJECT; g.d4[0] = 0xC0; g.d4[7] = 0x46;
    if ((r = OleCreateDefaultHandler(&c, 0, &g, (void FAR * FAR *)&oo)) != S_OK)
        return r;
    if (site) {
        w[2] = OFFOF(site); w[3] = SELOF(site);
        ole_meth(oo, 3, 4, w);
    }
    if (!qi_of(oo, IID_IPERSISTSTG, &ps)) {
        w[2] = OFFOF(stg); w[3] = SELOF(stg);
        ole_meth(ps, 6, 4, w);                  /* Load                   */
        s_rel(&ps);
    }
    w[2] = OFFOF(iid); w[3] = SELOF(iid);
    w[4] = OFFOF(pv); w[5] = SELOF(pv);
    r = ole_meth(oo, 0, 6, w);
    s_rel(&oo);
    return r;
}
/* noch kein Bild im Handler: das aus den Daten nehmen (InitCache) */
void ole_pic_from(PUNK o, PUNK dob)
{
    PUNK oc = 0, oo = 0;
    WORD w[6];
    long e[2];
    if (qi_of(o, IID_IOLEOBJECT, &oo))
        return;
    w[2] = 1; w[3] = 0;                         /* DVASPECT_CONTENT       */
    w[4] = OFFOF(e); w[5] = SELOF(e);
    if (ole_meth(oo, 18, 6, w) && !qi_of(o, IID_IOLECACHE, &oc)) {
        w[2] = OFFOF(dob); w[3] = SELOF(dob);
        ole_meth(oc, 6, 4, w);
        s_rel(&oc);
    }
    s_rel(&oo);
}
HRES API OleRun(PUNK o)
{
    PUNK ro = 0;
    WORD w[4];
    HRES r;
    if (!o)
        return E_INVALIDARG;
    if (qi_of(o, IID_IRUNNABLE, &ro))
        return S_OK;
    w[2] = w[3] = 0;
    r = ole_meth(ro, 4, 4, w);
    s_rel(&ro);
    return r;
}
/* OleCreateFromFile: der Server laedt die Datei (IPersistFile) und legt
   sein Dokument in den Speicher des Containers; danach wie OleLoad, das
   Bild holt der laufende Server. Kein Server fuer die Datei: Paket des
   Objekt-Managers (gui/packager/), wie unter Windows */
static int has_server(const GUID16 FAR *c)
{
    static const char __far k_sv[3][16] = { "\\LocalServer", "\\LocalServer32", "\\InprocServer" };
    static char __far kb[64], __far b[8];
    LONG n;
    WORD i, k;
    fstrncpy(kb, "CLSID\\", sizeof(kb));
    i = 6 + ole_gstr(c, kb + 6);
    for (k = 0; k < 3; k++) {
        fstrncpy(kb + i, k_sv[k], sizeof(kb) - i);
        b[0] = 0;
        n = sizeof(b);
        if (!RegQueryValue(1UL, kb, b, &n) && b[0])
            return 1;
    }
    return 0;
}
HRES API Ole2CreateFromFile(const GUID16 FAR *c, LPCSTR fn, const GUID16 FAR *iid, DWORD render,
                            WORD FAR *fe, PUNK site, PUNK stg, void FAR * FAR *pv)
{
    GUID16 k, g;
    PUNK pf = 0, ps = 0;
    WORD w[6];
    HRES r;
    (void)c; (void)fe;                          /* Klasse nennt die Datei */
    if (!pv || !fn || !stg)
        return E_INVALIDARG;
    *pv = 0;
    if ((GetClassFile(fn, &k) & 0x80000000UL) || !has_server(&k)) {
        fmemset((void FAR *)&k, 0, sizeof(k));
        k.d1 = 0x3000C; k.d4[0] = 0xC0; k.d4[7] = 0x46;
    }
    fmemset((void FAR *)&g, 0, sizeof(g));
    g.d1 = IID_IPERSISTFILE; g.d4[0] = 0xC0; g.d4[7] = 0x46;
    if ((r = CoCreateInstance(&k, 0, 5L, &g, (void FAR * FAR *)&pf)) & 0x80000000UL)
        return r;
    w[2] = OFFOF(fn); w[3] = SELOF(fn);
    w[4] = 0x20; w[5] = 0;                      /* READ | DENY_WRITE      */
    r = ole_meth(pf, 5, 6, w);                  /* IPersistFile::Load     */
    if (!(r & 0x80000000UL) && !(r = qi_of(pf, IID_IPERSISTSTG, &ps))) {
        WriteClassStg(stg, &k);
        w[2] = OFFOF(stg); w[3] = SELOF(stg);
        w[4] = 0;                               /* fSameAsLoad            */
        r = ole_meth(ps, 7, 5, w);              /* Save                   */
        w[2] = w[3] = 0;
        ole_meth(ps, 8, 4, w);                  /* SaveCompleted          */
        s_rel(&ps);
    }
    s_rel(&pf);
    if (r & 0x80000000UL)
        return r;
    if ((r = OleLoad(stg, iid, site, pv)) & 0x80000000UL)
        return r;
    if (render == 1 || render == 2)             /* DRAW, FORMAT: Bild     */
        OleRun((PUNK)*pv);
    return S_OK;
}
BOOL API OleIsRunning(PUNK o)
{
    PUNK ro = 0;
    WORD w[2];
    BOOL r;
    if (!o || qi_of(o, IID_IRUNNABLE, &ro))
        return 1;
    r = (BOOL)ole_meth(ro, 5, 2, w);
    s_rel(&ro);
    return r;
}
HRES API OleLockRunning(PUNK o, BOOL l, BOOL c)
{
    PUNK ro = 0;
    WORD w[4];
    HRES r;
    if (!o || qi_of(o, IID_IRUNNABLE, &ro))
        return S_OK;
    w[2] = l; w[3] = c;
    r = ole_meth(ro, 6, 4, w);
    s_rel(&ro);
    return r;
}
/* OleNoteObjectVisible (OLE2.87): wie CoLockObjectExternal(o, sichtbar,
   TRUE) - WordArt 2 ruft es beim Zeigen; Verhalten nach der Doku zu
   OLE 2.01 und Wine (spaeter als 20020228, nur gelesen) */
HRES API CoLockObjectExternal(PUNK o, BOOL lock, BOOL last);
HRES API OleNoteObjectVisible(PUNK o, BOOL vis)
{
    return CoLockObjectExternal(o, vis, 1);
}
/* GetConvertStg (OLE2.82): Bit 4 (Umwandeln) im Strom "\1Ole" -> S_OK,
   sonst und ohne Strom S_FALSE */
HRES API GetConvertStg(PUNK stg)
{
    PUNK stm = 0;
    DWORD h[2];
    WORD w[12];
    HRES r = S_FALSE;
    if (!stg)
        return E_INVALIDARG;
    w[2] = OFFOF(ole1_name); w[3] = SELOF(ole1_name);
    w[4] = w[5] = 0;
    w[6] = 0x10; w[7] = 0;                      /* STGM_SHARE_EXCLUSIVE  */
    w[8] = w[9] = 0;
    w[10] = OFFOF(&stm); w[11] = SELOF(&stm);
    if (ole_meth(stg, 4, 12, w) || !stm)
        return S_FALSE;
    if (!srd(stm, h, sizeof(h)) && (h[1] & 4))
        r = S_OK;
    s_rel(&stm);
    return r;
}
/* Umwandlung OLE 1 <-> OLE 2 (OLE2.61/62/70/71) und OleRegEnumFormatEtc
   (OLE2.91): nur fuer OLE-1-Partner; eingetragen, damit Programme, die
   sie importieren (WordArt 2, Excel 5), nicht beim Aufruf enden.
   Ergebnis wie ein Strom ohne OLE-1-Daten. */
#define CONVERT10_E_OLESTREAM_FMT 0x800401C2UL
HRES API OleConvertIStorageToOLESTREAM(PUNK stg, void FAR *os)
{
    (void)stg; (void)os;
    return CONVERT10_E_OLESTREAM_FMT;
}
HRES API OleConvertOLESTREAMToIStorage(void FAR *os, PUNK stg, const void FAR *td)
{
    (void)os; (void)stg; (void)td;
    return CONVERT10_E_OLESTREAM_FMT;
}
HRES API OleConvertIStorageToOLESTREAMEx(PUNK stg, WORD cf, long cx, long cy, DWORD sz,
                                         void FAR *med, void FAR *os)
{
    (void)stg; (void)cf; (void)cx; (void)cy; (void)sz; (void)med; (void)os;
    return CONVERT10_E_OLESTREAM_FMT;
}
HRES API OleConvertOLESTREAMToIStorageEx(void FAR *os, PUNK stg, WORD FAR *cf, long FAR *cx,
                                         long FAR *cy, DWORD FAR *sz, void FAR *med)
{
    (void)os; (void)stg; (void)cf; (void)cx; (void)cy; (void)sz; (void)med;
    return CONVERT10_E_OLESTREAM_FMT;
}
HRES API OleRegEnumFormatEtc(const GUID16 FAR *c, DWORD dir, void FAR * FAR *pp)
{
    (void)c; (void)dir;
    if (pp)
        *pp = 0;
    return E_NOTIMPL;
}
HRES API OleSetContainedObject(PUNK o, BOOL c)
{
    PUNK ro = 0;
    WORD w[3];
    HRES r;
    if (!o || qi_of(o, IID_IRUNNABLE, &ro))
        return S_OK;
    w[2] = c;
    r = ole_meth(ro, 7, 3, w);
    s_rel(&ro);
    return r;
}
/* OleDraw: IViewObject::Draw mit RECTL aus dem RECT */
HRES API Ole2Draw(PUNK o, DWORD asp, WORD hdc, const RECT FAR *rc)
{
    PUNK vo = 0;
    long rl[4];
    WORD w[20];
    HRES r;
    if (!o || !rc)
        return E_INVALIDARG;
    if (qi_of(o, IID_IVIEWOBJECT, &vo))
        return 0x80040140UL;                    /* VIEW_E_DRAW             */
    rl[0] = rc->left; rl[1] = rc->top; rl[2] = rc->right; rl[3] = rc->bottom;
    fmemset((void FAR *)w, 0, sizeof(w));
    w[2] = LOWORD(asp); w[3] = HIWORD(asp);
    w[4] = w[5] = 0xFFFF;                       /* lindex -1               */
    w[11] = hdc;
    w[12] = OFFOF(rl); w[13] = SELOF(rl);
    r = ole_meth(vo, 3, 20, w);
    s_rel(&vo);
    return r;
}

/* ---- Verknuepfungen (OleCreateLink ...) ---- */
/* Handler als Verknuepfung auf den Moniker; bindet die Quelle sofort
   (Bild fuer den Container) */
HRES API OleCreateLink(PUNK mk, const GUID16 FAR *iid, DWORD render, WORD FAR *fe, PUNK site,
                       PUNK stg, void FAR * FAR *pv)
{
    PUNK oo = 0, ps = 0, bc = 0;
    WORD w[8];
    GUID16 g;
    DH d;
    HRES r;
    if (!pv || !mk || !stg)
        return E_INVALIDARG;
    *pv = 0;
    fmemset((void FAR *)&g, 0, sizeof(g));
    g.d1 = IID_IOLEOBJECT; g.d4[0] = 0xC0; g.d4[7] = 0x46;
    if ((r = OleCreateDefaultHandler(0, 0, &g, (void FAR * FAR *)&oo)) != S_OK)
        return r;
    d = DOF(oo, O_OO);
    d->link = 1;
    d->upd = 1;
    d->render = render == 1 || (render == 2 && fe && fe[0] == CF_METAFILEPICT);
    ole_meth(mk, 1, 2, w);
    d->mk = mk;
    {                                           /* Klasse der Datei, falls  */
        char FAR *s = 0;                        /* es eine ist              */
        CreateBindCtx(0, (void FAR * FAR *)&bc);
        w[2] = OFFOF(bc); w[3] = SELOF(bc);
        w[4] = w[5] = 0;
        w[6] = OFFOF(&s); w[7] = SELOF(&s);
        if (!ole_meth(mk, 20, 8, w) && s) {
            char fn[260];
            WORD i;
            for (i = 0; s[i] && s[i] != '!' && i < sizeof(fn) - 1; i++)
                fn[i] = s[i];
            fn[i] = 0;
            GetClassFile(fn, &d->clsid);
            ole_mfree(s);
        }
        if (bc)
            s_rel(&bc);
    }
    if (!qi_of(oo, IID_IPERSISTSTG, &ps)) {
        w[2] = OFFOF(stg); w[3] = SELOF(stg);
        ole_meth(ps, 5, 4, w);                  /* InitNew                */
        s_rel(&ps);
    }
    if (site) {
        w[2] = OFFOF(site); w[3] = SELOF(site);
        ole_meth(oo, 3, 4, w);                  /* SetClientSite          */
    }
    r = run(d);
    if (r & 0x80000000UL) {
        s_rel(&oo);
        return r;
    }
    d->dirty = 1;
    w[2] = OFFOF(iid); w[3] = SELOF(iid);
    w[4] = OFFOF(pv); w[5] = SELOF(pv);
    r = ole_meth(oo, 0, 6, w);
    s_rel(&oo);
    return r;
}
HRES API OleCreateLinkToFile(LPCSTR fn, const GUID16 FAR *iid, DWORD render, WORD FAR *fe,
                             PUNK site, PUNK stg, void FAR * FAR *pv)
{
    PUNK mk = 0;
    HRES r;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if ((r = CreateFileMoniker(fn, (void FAR * FAR *)&mk)) != 0)
        return r;
    r = OleCreateLink(mk, iid, render, fe, site, stg, pv);
    s_rel(&mk);
    return r;
}
static const char __far s_lnksrc[] = "Link Source";
/* "Link Source" (IStream: Moniker, dann Klasse) aus einem IDataObject */
static HRES link_src(PUNK dob, PUNK FAR *pmk, int query)
{
    WORD fe[9], w[6];
    struct stgm md;
    GUID16 g;
    HRES r;
    fe[0] = RegisterClipboardFormat(s_lnksrc);
    fe[1] = fe[2] = 0;
    fe[3] = 1; fe[4] = 0;
    fe[5] = fe[6] = 0xFFFF;
    fe[7] = 4; fe[8] = 0;                       /* TYMED_ISTREAM          */
    w[2] = OFFOF(fe); w[3] = SELOF(fe);
    if (query)
        return ole_meth(dob, 5, 4, w) == S_OK ? S_OK : S_FALSE;
    fmemset((void FAR *)&md, 0, sizeof(md));
    w[4] = OFFOF(&md); w[5] = SELOF(&md);
    if ((r = ole_meth(dob, 3, 6, w)) != 0)
        return r;
    if (md.tymed != 4 || !md.h) {
        ReleaseStgMedium(&md);
        return 0x80040069UL;                    /* DV_E_TYMED             */
    }
    {
        WORD s[10];                             /* an den Anfang          */
        fmemset((void FAR *)s, 0, sizeof(s));
        ole_meth((PUNK)md.h, 5, 10, s);
    }
    fmemset((void FAR *)&g, 0, sizeof(g));
    g.d1 = IID_IMONIKER; g.d4[0] = 0xC0; g.d4[7] = 0x46;
    r = Ole2LoadFromStream((PUNK)md.h, &g, (void FAR * FAR *)pmk);
    ReleaseStgMedium(&md);
    return r;
}
HRES API OleQueryLinkFromData(PUNK d)
{
    return d ? link_src(d, 0, 1) : S_FALSE;
}
HRES API OleCreateLinkFromData(PUNK dob, const GUID16 FAR *iid, DWORD render, WORD FAR *fe,
                               PUNK site, PUNK stg, void FAR * FAR *pv)
{
    PUNK mk = 0;
    HRES r;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (!dob)
        return E_INVALIDARG;
    if ((r = link_src(dob, &mk, 0)) != 0)
        return r;
    r = OleCreateLink(mk, iid, render, fe, site, stg, pv);
    s_rel(&mk);
    return r;
}

/* ---- Statische Objekte (OLE2.88): nur ein Bild, kein Server ----
   Klasse {00000315-...} (Metadatei) bzw. {00000316-...} (DIB), das Bild
   liegt im Bildstrom "\2OlePres000". CF_BITMAP wird ein DIB. */
WORD bmp_dib(HBITMAP hb);                       /* clipbd.c               */
static void stat_fe(WORD FAR *fe, WORD cf)
{
    fe[0] = cf;
    fe[1] = fe[2] = 0;
    fe[3] = 1; fe[4] = 0;                       /* DVASPECT_CONTENT        */
    fe[5] = fe[6] = 0xFFFF;
    fe[7] = cf == CF_METAFILEPICT ? TYMED_MFPICT : cf == CF_DIB ? TYMED_HGLOBAL : TYMED_GDI;
    fe[8] = 0;
}
/* Welches Bild hat die Quelle (nur eines bestimmten Formats: want)? */
WORD ole_statcf(PUNK dob, WORD want)
{
    static const BYTE __far cf[3] = { CF_METAFILEPICT, CF_DIB, CF_BITMAP };
    WORD fe[9], w[4], i;
    for (i = 0; i < 3; i++) {
        if (want && cf[i] != want)
            continue;
        stat_fe(fe, cf[i]);
        w[2] = OFFOF(fe); w[3] = SELOF(fe);
        if (ole_meth(dob, 5, 4, w) == S_OK)     /* QueryGetData            */
            return cf[i];
    }
    return 0;
}
HRES API OleCreateStaticFromData(PUNK dob, const GUID16 FAR *iid, DWORD render, WORD FAR *fe,
                                 PUNK site, PUNK stg, void FAR * FAR *pv)
{
    GUID16 c, g;
    PUNK oo = 0, ps = 0;
    WORD f[9], w[6], cf, h;
    struct stgm md;
    HRES r;
    DH d;
    int ok = 0;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    /* OLERENDER_NONE und _ASIS sind hier nicht erlaubt (SDK) */
    if (!dob || !stg || (render != 1 && !(render == 2 && fe)))
        return E_INVALIDARG;
    if ((cf = ole_statcf(dob, render == 2 ? fe[0] : 0)) == 0)
        return DV_E_FORMATETC;
    fmemset((void FAR *)&md, 0, sizeof(md));
    stat_fe(f, cf);
    w[2] = OFFOF(f); w[3] = SELOF(f);
    w[4] = OFFOF(&md); w[5] = SELOF(&md);
    if ((r = ole_meth(dob, 3, 6, w)) & 0x80000000UL)
        return r;
    fmemset((void FAR *)&g, 0, sizeof(g));
    g.d4[0] = 0xC0; g.d4[7] = 0x46;
    fmemcpy((void FAR *)&c, (void FAR *)&g, sizeof(g));
    c.d1 = cf == CF_METAFILEPICT ? CLSID_STATMF : CLSID_STATDIB;
    g.d1 = IID_IOLEOBJECT;
    if ((r = OleCreateDefaultHandler(&c, 0, &g, (void FAR * FAR *)&oo)) == S_OK) {
        d = DOF(oo, O_OO);
        if (cf == CF_METAFILEPICT)
            ok = md.tymed == TYMED_MFPICT && mf_take(d, LOWORD(md.h));
        else {
            h = cf == CF_BITMAP ? (md.tymed == TYMED_GDI ? bmp_dib(LOWORD(md.h)) : 0)
              : md.tymed == TYMED_HGLOBAL ? OleDuplicateData(LOWORD(md.h), CF_DIB, 0x2042) : 0;
            if (h && !(ok = dib_take(d, h)))
                GlobalFree(h);
        }
        if (!ok)
            r = DV_E_TYMED;
    }
    ReleaseStgMedium(&md);
    if (r == S_OK) {
        WriteClassStg(stg, &c);
        if (!qi_of(oo, IID_IPERSISTSTG, &ps)) {
            w[2] = OFFOF(stg); w[3] = SELOF(stg);
            r = ole_meth(ps, 5, 4, w);          /* InitNew                 */
            s_rel(&ps);
        }
        cache_save(d, stg);                     /* Speicher gleich stimmig */
        if (site) {
            w[2] = OFFOF(site); w[3] = SELOF(site);
            ole_meth(oo, 3, 4, w);              /* SetClientSite           */
        }
        w[2] = OFFOF(iid); w[3] = SELOF(iid);
        w[4] = OFFOF(pv); w[5] = SELOF(pv);
        r = ole_meth(oo, 0, 6, w);
    }
    s_rel(&oo);
    return r;
}
