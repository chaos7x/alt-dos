/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Test R_OLE.EXE: OLE-2-Container gegen den Testserver
 * R_OLESV.EXE (docs/WIN16-TEST.md). Prueft den Querruf zwischen zwei
 * Win16-Tasks: CoCreateInstance startet den Server (LocalServer,
 * /Embedding), alle Methoden laufen in dessen Task; waehrend DoVerb ruft
 * der Server die Client-Site hier (SaveObject -> IPersistStorage::Save
 * wieder drueben), CF_TEXT und der Strom "Daten" tragen die Task des
 * Servers. Teil 3: OLE-Zwischenablage (OleSetClipboard, Liefern in eine
 * andere Task, OleFlushClipboard, OleCreateFromData). Teil 4: Moniker,
 * ROT und Binden (auch aus der Task des Servers). Teil 5: Verknuepfungen
 * (OleCreateLinkToFile, OleLoad, IOleLink, OleCreateLinkFromData). Teil 6:
 * Ziehen und Ablegen (auch auf ein Fenster von R_OLESV). Teil 7:
 * In-Place-Aktivierung (Kindfenster, gemeinsames Menue, Kuerzel). Teil 8:
 * OLE-Automatisierung ueber OLE2DISP (nur wenn vorhanden; "/8": nur Teil 8).
 * Teil 9: IEnumMoniker, IParseDisplayName, statische Objekte.
 * Protokoll R_OLE.LOG
 * (Server: R_OLESV.LOG).
 */
#include <windows.h>
#include "w16log.h"

#pragma disable_message(309)

typedef DWORD (FAR __cdecl *MF)();
#define M(o, i) ((*(MF FAR * FAR *)(o))[i])
#define REL(o)  do { if (o) M(o, 2)((void FAR *)(o)); (o) = 0; } while (0)
typedef void FAR *PU;
#define METH FAR __cdecl __loadds

typedef DWORD (FAR PASCAL *T_INIT)(PU);
typedef void  (FAR PASCAL *T_UNINIT)(void);
typedef DWORD (FAR PASCAL *T_CCI)(const void FAR *, PU, DWORD, const void FAR *, PU FAR *);
typedef DWORD (FAR PASCAL *T_CREATE)(LPCSTR, DWORD, DWORD, PU FAR *);
typedef void  (FAR PASCAL *T_RSM)(void FAR *);
typedef LONG  (FAR PASCAL *T_RSV)(DWORD, LPCSTR, DWORD, LPCSTR, DWORD);
typedef LONG  (FAR PASCAL *T_RDK)(DWORD, LPCSTR);

#define CK "CLSID\\{414F2E31-5444-5345-9ABC-DEF011223355}"
static const BYTE clsid[16] = { 0x31, 0x2E, 0x4F, 0x41, 0x44, 0x54, 0x45, 0x53,
                                0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33, 0x55 };
static BYTE iid[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46 };

static char s[160];
static char path[144];
static PU oo, ps, dob, stg;
static T_RSM prsm;

static const BYTE FAR *mkiid(WORD n)
{
    iid[0] = (BYTE)n;
    iid[1] = (BYTE)(n >> 8);
    return iid;
}
static int is_iid(const BYTE FAR *r, WORD n)
{
    WORD i;
    if (r[0] != (BYTE)n || r[1] != (BYTE)(n >> 8) || r[2] || r[3] || r[8] != 0xC0 || r[15] != 0x46)
        return 0;
    for (i = 4; i < 8; i++)
        if (r[i])
            return 0;
    for (i = 9; i < 15; i++)
        if (r[i])
            return 0;
    return 1;
}
static int same(const BYTE FAR *a, const BYTE FAR *b, WORD n)
{
    while (n--)
        if (*a++ != *b++)
            return 0;
    return 1;
}
/* Methoden des Containers muessen in seiner eigenen Task laufen */
static HTASK me;
static void wo(LPCSTR k)
{
    wsprintf(s, "%s.eigene_task", k);
    lg_yes(s, GetCurrentTask() == me);
}

/* ---- Client-Site und Advise-Senke des Containers ---- */
static struct { const void FAR *vt; WORD refs; } site, sink;
static WORD onclose, onsave, saves, shows;

static struct { const void FAR *vt; WORD refs; } ipst, ipfr;     /* Teil 7 */
static DWORD METH st_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    if (is_iid(r, 0) || is_iid(r, 0x118)) {
        *pv = t;
        site.refs++;
        return 0;
    }
    if (is_iid(r, 0x119)) {                     /* IOleInPlaceSite */
        *pv = (PU)&ipst;
        ipst.refs++;
        return 0;
    }
    *pv = 0;
    return 0x80000004UL;
}
static DWORD METH st_add(PU t) { (void)t; return ++site.refs; }
static DWORD METH st_rel(PU t) { (void)t; return --site.refs; }
static DWORD METH st_save(PU t)
{
    DWORD r;
    (void)t;
    wo("site.saveobject");
    saves++;
    r = M(ps, 7)(ps, stg, (BOOL)TRUE);          /* IPersistStorage::Save (Server) */
    lg_hex("site.save", r);
    r = M(ps, 8)(ps, (PU)0);                    /* SaveCompleted */
    lg_hex("site.savecompleted", r);
    lg_hex("site.commit", M(stg, 9)(stg, 0L));
    return r;
}
static DWORD METH st_moniker(PU t, DWORD a, DWORD w, PU FAR *pp) { (void)t; (void)a; (void)w; *pp = 0; return 0x80000001UL; }
static DWORD METH st_cont(PU t, PU FAR *pp) { (void)t; *pp = 0; return 0x80000004UL; }
static DWORD METH st_show(PU t) { (void)t; wo("site.showobject"); shows++; return 0; }
static DWORD METH st_onshow(PU t, BOOL f) { (void)t; wo("site.onshowwindow"); lg_yes("site.onshowwindow.an", f); return 0; }
static DWORD METH st_layout(PU t) { (void)t; return 0x80000001UL; }
static const MF vt_site[] = {
    (MF)st_qi, (MF)st_add, (MF)st_rel, (MF)st_save, (MF)st_moniker, (MF)st_cont,
    (MF)st_show, (MF)st_onshow, (MF)st_layout
};

static DWORD METH sk_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    if (is_iid(r, 0) || is_iid(r, 0x10F)) {
        *pv = t;
        sink.refs++;
        return 0;
    }
    *pv = 0;
    return 0x80000004UL;
}
static DWORD METH sk_add(PU t) { (void)t; return ++sink.refs; }
static DWORD METH sk_rel(PU t) { (void)t; return --sink.refs; }
static DWORD METH sk_none(PU t) { (void)t; return 0; }
static DWORD METH sk_save(PU t) { (void)t; wo("sink.onsave"); onsave++; return 0; }
static DWORD METH sk_close(PU t) { (void)t; wo("sink.onclose"); onclose++; return 0; }
static const MF vt_sink[] = {
    (MF)sk_qi, (MF)sk_add, (MF)sk_rel, (MF)sk_none, (MF)sk_none, (MF)sk_none,
    (MF)sk_save, (MF)sk_close
};

static void test(T_CCI pCCI, T_CREATE pCreate, T_RSM pRSM)
{
    DWORD r, conn = 0, got = 0;
    BYTE g[16];
    long ext[2];
    WORD fe[9], md[6];
    LPSTR p;
    PU stm = 0;
    char txt[40];

    r = pCCI((const void FAR *)clsid, (PU)0, 4L, (const void FAR *)mkiid(0x112), (PU FAR *)&oo);
    lg_hex("cocreate", r);
    if (r)
        return;
    r = M(oo, 0)(oo, (const void FAR *)mkiid(0x10A), (PU FAR *)&ps);
    lg_hex("qi.persiststorage", r);
    r = M(oo, 0)(oo, (const void FAR *)mkiid(0x10E), (PU FAR *)&dob);
    lg_hex("qi.dataobject", r);
    r = M(oo, 0)(oo, (const void FAR *)mkiid(0x10B), (PU FAR *)&stm);
    lg_hex("qi.persistfile", r);               /* bietet der Server nicht */
    stm = 0;
    if (!ps || !dob)
        return;
    lg_dir(path, "OLE1.STG");
    r = pCreate(path, 0x1012L, 0L, (PU FAR *)&stg);
    lg_hex("stgcreate", r);
    if (r)
        return;
    lg_hex("initnew", M(ps, 5)(ps, stg));
    lg_hex("setclientsite", M(oo, 3)(oo, (PU)&site));
    lg_yes("site.gehalten", site.refs > 1);
    lg_hex("sethostnames", M(oo, 5)(oo, (LPCSTR)"R_OLE", (LPCSTR)"Testdokument"));
    lg_hex("advise", M(oo, 19)(oo, (PU)&sink, (DWORD FAR *)&conn));
    lg_num("advise.conn", conn);

    lg_hex("doverb", M(oo, 11)(oo, 0L, (void FAR *)0, (PU)&site, 0L, (WORD)0, (void FAR *)0));
    lg_num("doverb.saveobject", saves);
    lg_num("doverb.showobject", shows);

    lg_hex("userclsid", M(oo, 15)(oo, (void FAR *)g));
    lg_yes("userclsid.gleich", same(g, clsid, 16));
    lg_hex("getextent", M(oo, 18)(oo, 1L, (long FAR *)ext));
    wsprintf(lg_buf, "%ld %ld", ext[0], ext[1]);
    lg_raw("getextent.wert", lg_buf);
    lg_hex("update", M(oo, 13)(oo));

    fe[0] = CF_TEXT;
    fe[1] = fe[2] = 0;                          /* ptd */
    fe[3] = 1; fe[4] = 0;                       /* DVASPECT_CONTENT */
    fe[5] = 0xFFFF; fe[6] = 0xFFFF;             /* lindex -1 */
    fe[7] = 1; fe[8] = 0;                       /* TYMED_HGLOBAL */
    r = M(dob, 3)(dob, (void FAR *)fe, (void FAR *)md);
    lg_hex("getdata", r);
    if (!r) {
        lg_num("getdata.tymed", md[0]);
        p = GlobalLock((HGLOBAL)md[2]);
        if (p) {
            lg_str("getdata.text", p);
            /* "Hallo aus Task XXXX": fremde Task? */
            lstrcpy(txt, p + 15);
            wsprintf(s, "%04X", (WORD)me);
            lg_yes("getdata.fremde_task", lstrcmp(txt, s) != 0);
            GlobalUnlock((HGLOBAL)md[2]);
        }
        pRSM((void FAR *)md);
    }
    fe[0] = CF_BITMAP;
    lg_hex("getdata.bitmap", M(dob, 3)(dob, (void FAR *)fe, (void FAR *)md));

    r = M(stg, 4)(stg, (LPCSTR)"Daten", (void FAR *)0, 0x10L, 0L, (PU FAR *)&stm);
    lg_hex("stream.open", r);
    if (!r) {
        txt[0] = 0;
        r = M(stm, 3)(stm, (void FAR *)txt, 39L, (DWORD FAR *)&got);
        txt[(WORD)got] = 0;
        lg_hex("stream.read", r);
        lg_str("stream.text", txt);
        REL(stm);
    }

    lg_hex("close", M(oo, 6)(oo, 0L));
    lg_num("close.onclose", onclose);
    REL(dob);
    REL(ps);
    REL(oo);
    lg_num("site.refs", site.refs);
    lg_num("sink.refs", sink.refs);
    REL(stg);
}

/* ---- Teil 2: Einbetten ueber den Standard-Handler ---- */
typedef DWORD (FAR PASCAL *T_OCREATE)(const void FAR *, const void FAR *, DWORD, void FAR *, PU, PU,
                                      PU FAR *);
typedef DWORD (FAR PASCAL *T_OLOAD)(PU, const void FAR *, PU, PU FAR *);
typedef DWORD (FAR PASCAL *T_OSAVE)(PU, PU, BOOL);
typedef BOOL  (FAR PASCAL *T_ISRUN)(PU);
typedef DWORD (FAR PASCAL *T_ODRAW)(PU, DWORD, HDC, const RECT FAR *);
typedef DWORD (FAR PASCAL *T_OPEN)(LPCSTR, PU, DWORD, void FAR *, DWORD, PU FAR *);

static void draw_check(LPCSTR k, T_ODRAW pDraw, PU o)
{
    HDC sdc = GetDC(0), mdc = CreateCompatibleDC(sdc);
    HBITMAP bm = CreateCompatibleBitmap(sdc, 200, 100), old;
    RECT rc;
    old = SelectObject(mdc, bm);
    PatBlt(mdc, 0, 0, 200, 100, WHITENESS);
    SetRect(&rc, 0, 0, 200, 100);
    wsprintf(s, "%s.oledraw", k);
    lg_hex(s, pDraw(o, 1L, mdc, (const RECT FAR *)&rc));
    wsprintf(s, "%s.links", k);
    lg_hex(s, GetPixel(mdc, 50, 50) & 0xFFFFFFUL);
    wsprintf(s, "%s.rechts", k);
    lg_hex(s, GetPixel(mdc, 150, 50) & 0xFFFFFFUL);
    SelectObject(mdc, old);
    DeleteObject(bm);
    DeleteDC(mdc);
    ReleaseDC(0, sdc);
}
static void streams(LPCSTR k, PU st)
{
    PU stm = 0;
    DWORD r = M(st, 4)(st, (LPCSTR)"\2OlePres000", (void FAR *)0, 0x10L, 0L, (PU FAR *)&stm);
    wsprintf(s, "%s.olepres", k);
    lg_hex(s, r);
    REL(stm);
    r = M(st, 4)(st, (LPCSTR)"Daten", (void FAR *)0, 0x10L, 0L, (PU FAR *)&stm);
    wsprintf(s, "%s.daten", k);
    lg_hex(s, r);
    REL(stm);
}
static void teil2(HINSTANCE ho, HINSTANCE hs, T_CREATE pCreate)
{
    T_OCREATE pOC = (T_OCREATE)GetProcAddress(ho, "OleCreate");
    T_OLOAD pOL = (T_OLOAD)GetProcAddress(ho, "OleLoad");
    T_OSAVE pOS = (T_OSAVE)GetProcAddress(ho, "OleSave");
    T_ISRUN pIR = (T_ISRUN)GetProcAddress(ho, "OleIsRunning");
    T_ODRAW pDraw = (T_ODRAW)GetProcAddress(ho, "OleDraw");
    T_OPEN pOpen = (T_OPEN)GetProcAddress(hs, "StgOpenStorage");
    DWORD r, conn = 0;
    long ext[2];
    WORD fe[9], md[6];
    short FAR *mp;
    lg_group("t2.");
    lg_yes("procs", pOC && pOL && pOS && pIR && pDraw && pOpen);
    if (!(pOC && pOL && pOS && pIR && pDraw && pOpen))
        return;
    saves = shows = onclose = 0;
    lg_dir(path, "OLE2.STG");
    r = pCreate(path, 0x1012L, 0L, (PU FAR *)&stg);
    lg_hex("stgcreate", r);
    if (r)
        return;
    r = pOC((const void FAR *)clsid, (const void FAR *)mkiid(0x112), 1L, (void FAR *)0, (PU)&site,
            stg, (PU FAR *)&oo);
    lg_hex("olecreate", r);
    if (r)
        return;
    lg_yes("laeuft", pIR(oo));
    lg_hex("qi.persiststorage", M(oo, 0)(oo, (const void FAR *)mkiid(0x10A), (PU FAR *)&ps));
    lg_hex("advise", M(oo, 19)(oo, (PU)&sink, (DWORD FAR *)&conn));
    lg_hex("doverb", M(oo, 11)(oo, 0L, (void FAR *)0, (PU)&site, 0L, (WORD)0, (void FAR *)0));
    lg_num("doverb.saveobject", saves);
    draw_check("laufend", pDraw, oo);
    lg_hex("olesave", pOS(ps, stg, TRUE));
    lg_hex("close", M(oo, 6)(oo, 0L));
    lg_num("close.onclose", onclose);
    lg_yes("nach_close.laeuft", pIR(oo));
    REL(ps);
    lg_hex("unadvise", M(oo, 20)(oo, conn));
    REL(oo);
    REL(stg);

    r = pOpen(path, (PU)0, 0x12L, (void FAR *)0, 0L, (PU FAR *)&stg);
    lg_hex("stgopen", r);
    if (r)
        return;
    streams("datei", stg);
    r = pOL(stg, (const void FAR *)mkiid(0x112), (PU)&site, (PU FAR *)&oo);
    lg_hex("oleload", r);
    if (r) {
        REL(stg);
        return;
    }
    lg_yes("geladen.laeuft", pIR(oo));
    ext[0] = ext[1] = 0;
    lg_hex("getextent", M(oo, 18)(oo, 1L, (long FAR *)ext));
    wsprintf(lg_buf, "%ld %ld", ext[0], ext[1]);
    lg_raw("getextent.wert", lg_buf);
    draw_check("ohne_server", pDraw, oo);
    lg_hex("qi.dataobject", M(oo, 0)(oo, (const void FAR *)mkiid(0x10E), (PU FAR *)&dob));
    fe[0] = CF_METAFILEPICT;
    fe[1] = fe[2] = 0;
    fe[3] = 1; fe[4] = 0;
    fe[5] = 0xFFFF; fe[6] = 0xFFFF;
    fe[7] = 32; fe[8] = 0;
    r = M(dob, 3)(dob, (void FAR *)fe, (void FAR *)md);
    lg_hex("getdata.mfpict", r);
    if (!r) {
        lg_num("getdata.tymed", md[0]);
        mp = (short FAR *)GlobalLock((HGLOBAL)md[2]);
        if (mp) {
            wsprintf(lg_buf, "mm %d ext %d %d mf %s", mp[0], mp[1], mp[2], mp[3] ? (LPSTR)"ja" : (LPSTR)"nein");
            lg_raw("getdata.bild", lg_buf);
            GlobalUnlock((HGLOBAL)md[2]);
        }
        prsm((void FAR *)md);
    }
    lg_yes("nach_getdata.laeuft", pIR(oo));
    REL(dob);
    lg_hex("qi.persiststorage2", M(oo, 0)(oo, (const void FAR *)mkiid(0x10A), (PU FAR *)&ps));
    saves = 0;
    lg_hex("doverb2", M(oo, 11)(oo, 0L, (void FAR *)0, (PU)&site, 0L, (WORD)0, (void FAR *)0));
    lg_yes("doverb2.laeuft", pIR(oo));
    lg_num("doverb2.saveobject", saves);
    lg_hex("close2", M(oo, 6)(oo, 0L));
    REL(ps);
    REL(oo);
    streams("ende", stg);
    REL(stg);
    lg_num("site.refs", site.refs);
    lg_num("sink.refs", sink.refs);
}

/* ---- Teil 3: OLE-Zwischenablage ---- */
typedef DWORD (FAR PASCAL *T_SETCB)(PU);
typedef DWORD (FAR PASCAL *T_GETCB)(PU FAR *);
typedef DWORD (FAR PASCAL *T_FLUSH)(void);
typedef DWORD (FAR PASCAL *T_QCFD)(PU);
typedef DWORD (FAR PASCAL *T_CFD)(PU, const void FAR *, DWORD, void FAR *, PU, PU, PU FAR *);
static T_OPEN cpOpen;
static WORD cf_emb, cf_lnk, getdatas;
typedef DWORD (FAR PASCAL *T_FM2)(LPCSTR, PU FAR *);
typedef DWORD (FAR PASCAL *T_CSOH2)(HGLOBAL, BOOL, PU FAR *);
typedef DWORD (FAR PASCAL *T_SAVESTM2)(PU, PU);
typedef DWORD (FAR PASCAL *T_WCSTM)(PU, const void FAR *);
static T_FM2 lpFM;                              /* Teil 5: "Link Source" */
static T_CSOH2 lpCSOH;
static T_SAVESTM2 lpSave;
static T_WCSTM lpWCls;
static struct { const void FAR *vt; WORD refs; } cdo;
static struct { const void FAR *vt; WORD refs, pos; } cen;

static void fe_set(WORD FAR *fe, WORD cf, WORD ty)
{
    fe[0] = cf; fe[1] = fe[2] = 0; fe[3] = 1; fe[4] = 0;
    fe[5] = fe[6] = 0xFFFF; fe[7] = ty; fe[8] = 0;
}
static DWORD METH cd_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    if (is_iid(r, 0) || is_iid(r, 0x10E)) {
        cdo.refs++;
        *pv = t;
        return 0;
    }
    *pv = 0;
    return 0x80000004UL;
}
static DWORD METH cd_add(PU t) { (void)t; return ++cdo.refs; }
static DWORD METH cd_rel(PU t) { (void)t; return --cdo.refs; }
static DWORD METH cd_getdata(PU t, WORD FAR *fe, WORD FAR *md)
{
    HGLOBAL h;
    LPSTR p;
    HDC dc;
    short FAR *mp;
    (void)t;
    getdatas++;
    md[4] = md[5] = 0;
    if (fe[0] == CF_TEXT && (fe[7] & 1)) {
        h = GlobalAlloc(GMEM_MOVEABLE, 32);
        p = (LPSTR)GlobalLock(h);
        wsprintf(p, "Text aus Task %04X", (WORD)me);
        GlobalUnlock(h);
        md[0] = 1; md[1] = 0; md[2] = (WORD)h; md[3] = 0;
        return 0;
    }
    if (cf_lnk && fe[0] == cf_lnk && (fe[7] & 4) && lpFM) {
        PU stm = 0, mk = 0;
        long z[2];
        lg_dir(path, "OLE2.STG");
        if (lpCSOH((HGLOBAL)0, TRUE, (PU FAR *)&stm) || lpFM(path, (PU FAR *)&mk))
            return 0x8000FFFFUL;
        lpSave(mk, stm);
        lpWCls(stm, (const void FAR *)clsid);
        REL(mk);
        z[0] = z[1] = 0;
        M(stm, 5)(stm, z[0], z[1], 0L, (void FAR *)0);
        md[0] = 4; md[1] = 0;
        *(PU FAR *)&md[2] = stm;
        return 0;
    }
    if (fe[0] == CF_METAFILEPICT && (fe[7] & 32)) {
        dc = CreateMetaFile((LPCSTR)0);
        SetWindowExt(dc, 2000, 1000);
        SelectObject(dc, GetStockObject(BLACK_BRUSH));
        Rectangle(dc, 0, 0, 1000, 1000);
        h = GlobalAlloc(GMEM_MOVEABLE, 8);
        mp = (short FAR *)GlobalLock(h);
        mp[0] = MM_ANISOTROPIC; mp[1] = 2000; mp[2] = 1000;
        mp[3] = (short)CloseMetaFile(dc);
        GlobalUnlock(h);
        md[0] = 32; md[1] = 0; md[2] = (WORD)h; md[3] = 0;
        return 0;
    }
    return 0x80040064UL;
}
/* "Embedded Object": die Verbunddatei aus Teil 2 hineinkopieren */
static DWORD METH cd_gethere(PU t, WORD FAR *fe, WORD FAR *md)
{
    PU src = 0;
    DWORD r;
    (void)t;
    if (fe[0] != cf_emb || md[0] != 8)
        return 0x80040069UL;
    lg_dir(path, "OLE2.STG");
    r = cpOpen(path, (PU)0, 0x10L, (void FAR *)0, 0L, (PU FAR *)&src);
    if (r)
        return r;
    r = M(src, 7)(src, 0L, (void FAR *)0, (void FAR *)0, *(PU FAR *)&md[2]);
    REL(src);
    return r;
}
static DWORD METH cd_query(PU t, WORD FAR *fe)
{
    (void)t;
    if ((fe[0] == CF_TEXT && (fe[7] & 1)) || (fe[0] == CF_METAFILEPICT && (fe[7] & 32))
        || (fe[0] == cf_emb && (fe[7] & 8)) || (cf_lnk && fe[0] == cf_lnk && (fe[7] & 4)))
        return 0;
    return 0x80040064UL;
}
static DWORD METH cd_notimpl(PU t) { (void)t; return 0x80000001UL; }
static DWORD METH cd_enum(PU t, DWORD dir, PU FAR *pp)
{
    (void)t;
    if (dir != 1) {
        *pp = 0;
        return 0x80000001UL;
    }
    cen.refs++;
    cen.pos = 0;
    *pp = (PU)&cen;
    return 0;
}
static DWORD METH ce_qi(PU t, const BYTE FAR *r, PU FAR *pv) { (void)r; cen.refs++; *pv = t; return 0; }
static DWORD METH ce_add(PU t) { (void)t; return ++cen.refs; }
static DWORD METH ce_rel(PU t) { (void)t; return --cen.refs; }
static DWORD METH ce_next(PU t, DWORD n, WORD FAR *fe, DWORD FAR *got)
{
    DWORD k = 0;
    (void)t;
    while (k < n && cen.pos < 3) {
        if (cen.pos == 0)
            fe_set(fe, CF_TEXT, 1);
        else if (cen.pos == 1)
            fe_set(fe, CF_METAFILEPICT, 32);
        else
            fe_set(fe, cf_emb, 8);
        fe += 9;
        cen.pos++;
        k++;
    }
    if (got)
        *got = k;
    return k == n ? 0 : 1;
}
static DWORD METH ce_skip(PU t, DWORD n) { (void)t; cen.pos += (WORD)n; return 0; }
static DWORD METH ce_reset(PU t) { (void)t; cen.pos = 0; return 0; }
static const MF vt_cdo[] = {
    (MF)cd_qi, (MF)cd_add, (MF)cd_rel, (MF)cd_getdata, (MF)cd_gethere, (MF)cd_query,
    (MF)cd_notimpl, (MF)cd_notimpl, (MF)cd_enum, (MF)cd_notimpl, (MF)cd_notimpl, (MF)cd_notimpl
};
static const MF vt_cen[] = {
    (MF)ce_qi, (MF)ce_add, (MF)ce_rel, (MF)ce_next, (MF)ce_skip, (MF)ce_reset, (MF)cd_notimpl
};

static void clip_text(LPCSTR k)
{
    HGLOBAL h;
    LPSTR p;
    BOOL op = OpenClipboard(0);
    h = GetClipboardData(CF_TEXT);
    p = h ? (LPSTR)GlobalLock(h) : 0;
    lg_raw(k, p ? p : (LPSTR)"-");
    if (p)
        GlobalUnlock(h);
    if (op)
        CloseClipboard();
}
/* Objekt aus der Ablage einfuegen (OleCreateFromData) und ohne Server zeichnen */
static void paste(LPCSTR k, T_CFD pCFD, T_CREATE pCreate, T_ISRUN pIR, T_ODRAW pDraw, PU d)
{
    PU st = 0, o = 0;
    DWORD r;
    lg_dir(path, "OLE3.STG");
    r = pCreate(path, 0x1012L, 0L, (PU FAR *)&st);
    if (r) {
        lg_hex(k, r);
        return;
    }
    r = pCFD(d, (const void FAR *)mkiid(0x112), 1L, (void FAR *)0, (PU)&site, st, (PU FAR *)&o);
    lg_hex(k, r);
    if (!r && o) {
        wsprintf(s, "%s.laeuft", k);
        lg_yes(s, pIR(o));
        draw_check(k, pDraw, o);
        REL(o);
    }
    streams(k, st);
    REL(st);
}
static void teil3(HINSTANCE ho, HINSTANCE hs, T_CREATE pCreate)
{
    T_SETCB pSet = (T_SETCB)GetProcAddress(ho, "OleSetClipboard");
    T_GETCB pGet = (T_GETCB)GetProcAddress(ho, "OleGetClipboard");
    T_FLUSH pFlush = (T_FLUSH)GetProcAddress(ho, "OleFlushClipboard");
    T_SETCB pCur = (T_SETCB)GetProcAddress(ho, "OleIsCurrentClipboard");
    T_QCFD pQ = (T_QCFD)GetProcAddress(ho, "OleQueryCreateFromData");
    T_CFD pCFD = (T_CFD)GetProcAddress(ho, "OleCreateFromData");
    T_OCREATE pOC = (T_OCREATE)GetProcAddress(ho, "OleCreate");
    T_ISRUN pIR = (T_ISRUN)GetProcAddress(ho, "OleIsRunning");
    T_ODRAW pDraw = (T_ODRAW)GetProcAddress(ho, "OleDraw");
    PU d = 0, en = 0, st = 0;
    WORD fe[9 * 8], md[6];
    DWORD r, got;
    LPSTR p;
    lg_group("t3.");
    cpOpen = (T_OPEN)GetProcAddress(hs, "StgOpenStorage");
    lg_yes("procs", pSet && pGet && pFlush && pCur && pQ && pCFD && pOC && pIR && pDraw && cpOpen);
    if (!(pSet && pGet && pFlush && pCur && pQ && pCFD && pOC && pIR && pDraw && cpOpen))
        return;
    cf_emb = RegisterClipboardFormat("Embedded Object");
    cdo.vt = (const void FAR *)vt_cdo;
    cdo.refs = 1;
    cen.vt = (const void FAR *)vt_cen;
    cen.refs = 1;
    getdatas = 0;
    lg_hex("setclipboard", pSet((PU)&cdo));
    lg_num("set.refs", cdo.refs);
    lg_num("set.getdata", getdatas);
    lg_hex("iscurrent", pCur((PU)&cdo));
    lg_yes("text.da", IsClipboardFormatAvailable(CF_TEXT));
    lg_yes("emb.da", IsClipboardFormatAvailable(cf_emb));
    clip_text("cftext");
    lg_num("cftext.getdata", getdatas);
    r = pGet((PU FAR *)&d);
    lg_hex("getclipboard", r);
    lg_yes("getclipboard.eigenes", d == (PU)&cdo);
    REL(d);
    lg_hex("querycreate", pQ((PU)&cdo));
    paste("einfuegen", pCFD, pCreate, pIR, pDraw, (PU)&cdo);

    /* andere Task: der Server liest die Ablage (Verb 1) */
    lg_dir(path, "OLE4.STG");
    r = pCreate(path, 0x1012L, 0L, (PU FAR *)&st);
    lg_hex("stgcreate", r);
    if (!r) {
        r = pOC((const void FAR *)clsid, (const void FAR *)mkiid(0x112), 1L, (void FAR *)0, (PU)&site,
                st, (PU FAR *)&oo);
        lg_hex("olecreate", r);
        if (!r) {
            lg_hex("doverb1", M(oo, 11)(oo, 1L, (void FAR *)0, (PU)&site, 0L, (WORD)0, (void FAR *)0));
            lg_hex("close", M(oo, 6)(oo, 1L));
            REL(oo);
        }
        REL(st);
    }

    lg_hex("flush", pFlush());
    lg_num("flush.refs", cdo.refs);
    lg_hex("iscurrent2", pCur((PU)&cdo));
    clip_text("cftext2");
    r = pGet((PU FAR *)&d);
    lg_hex("getclipboard2", r);
    if (!r && d) {
        lg_yes("getclipboard2.eigenes", d == (PU)&cdo);
        r = M(d, 8)(d, 1L, (PU FAR *)&en);
        lg_hex("enum", r);
        if (!r && en) {
            got = 0;
            r = M(en, 3)(en, 8L, (void FAR *)fe, (DWORD FAR *)&got);
            lg_num("enum.zahl", got);
            for (r = 0; r < got; r++)
                if (fe[9 * (WORD)r] == cf_emb)
                    lg_num("enum.emb.tymed", fe[9 * (WORD)r + 7]);
            REL(en);
        }
        fe_set(fe, CF_TEXT, 1);
        r = M(d, 3)(d, (void FAR *)fe, (void FAR *)md);
        lg_hex("getdata", r);
        if (!r && (p = (LPSTR)GlobalLock((HGLOBAL)md[2])) != 0) {
            lg_raw("getdata.text", p);
            GlobalUnlock((HGLOBAL)md[2]);
            prsm((void FAR *)md);
        }
        fe_set(fe, CF_METAFILEPICT, 32);
        r = M(d, 3)(d, (void FAR *)fe, (void FAR *)md);
        lg_hex("getdata.mfpict", r);
        if (!r)
            prsm((void FAR *)md);
        lg_hex("querycreate2", pQ(d));
        paste("einfuegen2", pCFD, pCreate, pIR, pDraw, d);
        REL(d);
    }
    lg_hex("setclipboard.null", pSet((PU)0));
    lg_num("leer.formate", CountClipboardFormats());
    lg_num("cdo.refs", cdo.refs);
    lg_num("cen.refs", cen.refs);
}

/* ---- Teil 4: Moniker und ROT ---- */
typedef DWORD (FAR PASCAL *T_FM)(LPCSTR, PU FAR *);
typedef DWORD (FAR PASCAL *T_IM)(LPCSTR, LPCSTR, PU FAR *);
typedef DWORD (FAR PASCAL *T_GC)(PU, PU, PU FAR *);
typedef DWORD (FAR PASCAL *T_BC)(DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_GROT)(DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_PARSE)(PU, LPCSTR, DWORD FAR *, PU FAR *);
typedef DWORD (FAR PASCAL *T_BIND)(PU, DWORD, const void FAR *, PU FAR *);
typedef DWORD (FAR PASCAL *T_SAVESTM)(PU, PU);
typedef DWORD (FAR PASCAL *T_LOADSTM)(PU, const void FAR *, PU FAR *);
typedef DWORD (FAR PASCAL *T_CSOH)(HGLOBAL, BOOL, PU FAR *);
typedef DWORD (FAR PASCAL *T_ANTI)(PU FAR *);
static struct { const void FAR *vt; WORD refs; } icont;
static WORD getobjs;
static DWORD METH ic_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    if (is_iid(r, 0) || is_iid(r, 0x11A) || is_iid(r, 0x11B) || is_iid(r, 0x11C)) {
        icont.refs++;
        *pv = t;
        return 0;
    }
    *pv = 0;
    return 0x80000004UL;
}
static DWORD METH ic_add(PU t) { (void)t; return ++icont.refs; }
static DWORD METH ic_rel(PU t) { (void)t; return --icont.refs; }
static DWORD METH ic_notimpl(PU t) { (void)t; return 0x80000001UL; }
static WORD parses;                             /* Teil 9: "#Name" ist ein Element */
static DWORD METH ic_parse(PU t, PU bc, LPSTR n, DWORD FAR *eaten, PU FAR *pm)
{
    typedef DWORD (FAR PASCAL *T_IM9)(LPCSTR, LPCSTR, PU FAR *);
    T_IM9 pIM = (T_IM9)GetProcAddress(GetModuleHandle("OLE2"), "CreateItemMoniker");
    (void)t; (void)bc;
    *pm = 0;
    *eaten = 0;
    if (n[0] != '#' || !pIM)
        return 0x800401E4UL;                    /* MK_E_SYNTAX            */
    parses++;
    wo("ic.parse");
    *eaten = (DWORD)lstrlen(n);
    return pIM("!", n + 1, pm);
}
static DWORD METH ic_lock(PU t, BOOL f) { (void)t; (void)f; return 0; }
static DWORD METH ic_getobj(PU t, LPSTR item, DWORD speed, PU bc, const BYTE FAR *riid, PU FAR *pv)
{
    (void)t; (void)speed; (void)bc;
    getobjs++;
    wo("ic.getobject");
    *pv = 0;
    if (lstrcmp(item, "Teil1"))
        return 0x800401E5UL;                    /* MK_E_NOOBJECT */
    return M(&cdo, 0)((PU)&cdo, riid, pv);
}
static DWORD METH ic_isrun(PU t, LPSTR item) { (void)t; return lstrcmp(item, "Teil1") ? 1 : 0; }
static const MF vt_icont[] = {
    (MF)ic_qi, (MF)ic_add, (MF)ic_rel, (MF)ic_parse, (MF)ic_notimpl, (MF)ic_lock,
    (MF)ic_getobj, (MF)ic_notimpl, (MF)ic_isrun
};

/* Zeile k aus R_OLESV.LOG (der Server schreibt sein Protokoll neu, wenn
   er wieder startet) ins eigene Protokoll */
static char svb[2048];
static void sv_line(LPCSTR k)
{
    HFILE f;
    int n, i, j, kl = lstrlen(k);
    lg_dir(path, "R_OLESV.LOG");
    f = _lopen(path, 0);
    n = f == HFILE_ERROR ? 0 : _lread(f, svb, sizeof(svb) - 1);
    if (f != HFILE_ERROR)
        _lclose(f);
    if (n < 0)
        n = 0;
    svb[n] = 0;
    for (i = 0; i < n; i++)
        if ((i == 0 || svb[i - 1] == '\n') && svb[i] == '.' && same((const BYTE FAR *)svb + i + 1, (const BYTE FAR *)k, kl)) {
            for (j = i; svb[j] && svb[j] != '\r' && svb[j] != '\n'; j++)
                ;
            svb[j] = 0;
            lg_raw(k, svb + i + 2 + kl);
            return;
        }
    lg_raw(k, "-");
}

static void teil4(HINSTANCE ho, HINSTANCE hs, T_CREATE pCreate)
{
    T_FM pFM = (T_FM)GetProcAddress(ho, "CreateFileMoniker");
    T_IM pIM = (T_IM)GetProcAddress(ho, "CreateItemMoniker");
    T_GC pGC = (T_GC)GetProcAddress(ho, "CreateGenericComposite");
    T_BC pBC = (T_BC)GetProcAddress(ho, "CreateBindCtx");
    T_GROT pROT = (T_GROT)GetProcAddress(ho, "GetRunningObjectTable");
    T_PARSE pParse = (T_PARSE)GetProcAddress(ho, "MkParseDisplayName");
    T_BIND pBind = (T_BIND)GetProcAddress(ho, "BindMoniker");
    T_SAVESTM pSave = (T_SAVESTM)GetProcAddress(ho, "OleSaveToStream");
    T_LOADSTM pLoad = (T_LOADSTM)GetProcAddress(ho, "OleLoadFromStream");
    T_CSOH pCSOH = (T_CSOH)GetProcAddress(ho, "CreateStreamOnHGlobal");
    T_ANTI pAnti = (T_ANTI)GetProcAddress(ho, "CreateAntiMoniker");
    T_OCREATE pOC = (T_OCREATE)GetProcAddress(ho, "OleCreate");
    PU fm = 0, im = 0, cm = 0, pm = 0, lm = 0, am = 0, xm = 0, bc = 0, rot = 0, stm = 0, d = 0, o = 0, st = 0;
    DWORD r, eaten = 0, reg = 0, k, h1 = 0, h2 = 0;
    LPSTR nm = 0;
    char doc[160], full[170];
    WORD fe[9], md[6];
    LPSTR p;
    lg_group("t4.");
    lg_yes("procs", pFM && pIM && pGC && pBC && pROT && pParse && pBind && pSave && pLoad && pCSOH
           && pAnti && pOC);
    if (!(pFM && pIM && pGC && pBC && pROT && pParse && pBind && pSave && pLoad && pCSOH && pAnti && pOC))
        return;
    (void)hs;
    icont.vt = (const void FAR *)vt_icont;
    icont.refs = 1;
    cdo.refs = 1;
    lg_dir(doc, "R_OLE.DOC");
    lstrcpy(full, doc);
    lstrcat(full, "!Teil1");
    lg_hex("bindctx", pBC(0L, (PU FAR *)&bc));
    lg_hex("filemoniker", pFM(doc, (PU FAR *)&fm));
    lg_hex("itemmoniker", pIM("!", "Teil1", (PU FAR *)&im));
    lg_hex("composite", pGC(fm, im, (PU FAR *)&cm));
    if (!fm || !im || !cm || !bc)
        return;
    k = 0; M(fm, 22)(fm, (DWORD FAR *)&k); lg_num("mksys.datei", k);
    k = 0; M(im, 22)(im, (DWORD FAR *)&k); lg_num("mksys.element", k);
    k = 0; M(cm, 22)(cm, (DWORD FAR *)&k); lg_num("mksys.zusammen", k);
    r = M(cm, 20)(cm, bc, (PU)0, (LPSTR FAR *)&nm);
    lg_hex("displayname", r);
    lg_yes("displayname.gleich", !r && nm && !lstrcmp(nm, full));
    r = M(im, 20)(im, bc, (PU)0, (LPSTR FAR *)&nm);
    lg_raw("displayname.element", !r && nm ? nm : (LPSTR)"-");
    r = pParse(bc, full, (DWORD FAR *)&eaten, (PU FAR *)&pm);
    lg_hex("parse", r);
    lg_yes("parse.eaten.alles", eaten == (DWORD)lstrlen(full));
    if (pm) {
        lg_hex("isequal", M(cm, 13)(cm, pm));
        M(cm, 14)(cm, (DWORD FAR *)&h1);
        M(pm, 14)(pm, (DWORD FAR *)&h2);
        lg_yes("hash.gleich", h1 == h2);
        REL(pm);
    }
    lg_hex("isequal.datei_element", M(fm, 13)(fm, im));
    r = pCSOH((HGLOBAL)0, TRUE, (PU FAR *)&stm);
    lg_hex("stream", r);
    if (!r) {
        long z[2];
        lg_hex("savetostream", pSave(cm, stm));
        z[0] = z[1] = 0;
        M(stm, 5)(stm, z[0], z[1], 0L, (void FAR *)0);
        r = pLoad(stm, (const void FAR *)mkiid(0x0F), (PU FAR *)&lm);
        lg_hex("loadfromstream", r);
        if (!r) {
            lg_hex("geladen.isequal", M(cm, 13)(cm, lm));
            REL(lm);
        }
        REL(stm);
    }
    lg_hex("anti", pAnti((PU FAR *)&am));
    if (am) {
        lg_hex("anti.compose", pGC(cm, am, (PU FAR *)&xm));
        lg_yes("anti.hebt_auf", xm && M(xm, 13)(xm, fm) == 0);
        REL(xm);
        REL(am);
    }

    lg_hex("rot", pROT(0L, (PU FAR *)&rot));
    if (!rot)
        return;
    lg_hex("rot.register", M(rot, 3)(rot, 0L, (PU)&icont, fm, (DWORD FAR *)&reg));
    lg_hex("rot.isrunning", M(rot, 5)(rot, fm));
    lg_hex("isrunning.datei", M(fm, 15)(fm, bc, (PU)0, (PU)0));
    getobjs = 0;
    r = pBind(cm, 0L, (const void FAR *)mkiid(0x10E), (PU FAR *)&d);
    lg_hex("bind", r);
    lg_num("bind.getobject", getobjs);
    lg_yes("bind.eigenes", d == (PU)&cdo);
    if (!r && d) {
        fe_set(fe, CF_TEXT, 1);
        r = M(d, 3)(d, (void FAR *)fe, (void FAR *)md);
        lg_hex("bind.getdata", r);
        if (!r && (p = (LPSTR)GlobalLock((HGLOBAL)md[2])) != 0) {
            lg_raw("bind.text", p);
            GlobalUnlock((HGLOBAL)md[2]);
            prsm((void FAR *)md);
        }
        REL(d);
    }
    /* andere Task: der Server bindet denselben Namen (Verb 2) */
    lg_dir(path, "OLE4.STG");
    r = pCreate(path, 0x1012L, 0L, (PU FAR *)&st);
    if (!r) {
        r = pOC((const void FAR *)clsid, (const void FAR *)mkiid(0x112), 1L, (void FAR *)0, (PU)&site,
                st, (PU FAR *)&oo);
        lg_hex("olecreate", r);
        if (!r) {
            getobjs = 0;
            lg_hex("doverb2", M(oo, 11)(oo, 2L, (void FAR *)0, (PU)&site, 0L, (WORD)0, (void FAR *)0));
            lg_num("doverb2.getobject", getobjs);
            sv_line("sv.mon.text");             /* aus dem Protokoll des Servers */
            lg_hex("close", M(oo, 6)(oo, 1L));
            REL(oo);
        }
        REL(st);
    }
    lg_hex("rot.revoke", M(rot, 4)(rot, reg));
    lg_hex("rot.isrunning2", M(rot, 5)(rot, fm));
    r = pBind(cm, 0L, (const void FAR *)mkiid(0x10E), (PU FAR *)&d);
    lg_hex("bind.ohne_rot", r);
    REL(d);
    REL(rot);

    /* Dateimoniker auf die Verbunddatei aus Teil 2: startet den Server */
    REL(fm);
    lg_dir(path, "OLE2.STG");
    lg_hex("filemoniker2", pFM(path, (PU FAR *)&fm));
    if (fm) {
        r = pBind(fm, 0L, (const void FAR *)mkiid(0x112), (PU FAR *)&o);
        lg_hex("bind.datei", r);
        if (!r && o) {
            k = 0;
            r = M(o, 15)(o, (BYTE FAR *)full);  /* GetUserClassID */
            lg_yes("bind.datei.klasse", !r && same((const BYTE FAR *)full, clsid, 16));
            REL(o);
        }
        r = M(fm, 9)(fm, bc, (PU)0, (const void FAR *)mkiid(0x0B), (PU FAR *)&st);
        lg_hex("bindtostorage", r);
        if (!r && st) {
            streams("bindtostorage", st);
            REL(st);
        }
    }
    REL(fm);
    REL(im);
    REL(cm);
    REL(bc);
    lg_num("icont.refs", icont.refs);
    lg_num("cdo.refs", cdo.refs);
}

/* ---- Teil 5: Verknuepfungen ---- */
typedef DWORD (FAR PASCAL *T_CLTF)(LPCSTR, const void FAR *, DWORD, void FAR *, PU, PU, PU FAR *);
typedef DWORD (FAR PASCAL *T_CLFD)(PU, const void FAR *, DWORD, void FAR *, PU, PU, PU FAR *);
typedef DWORD (FAR PASCAL *T_QLFD)(PU);
typedef DWORD (FAR PASCAL *T_RCS)(PU, BYTE FAR *);
static void link_check(LPCSTR k, PU o)
{
    PU ol = 0;
    LPSTR nm = 0;
    DWORD u = 0;
    wsprintf(s, "%s.qi.olelink", k);
    lg_hex(s, M(o, 0)(o, (const void FAR *)mkiid(0x11D), (PU FAR *)&ol));
    if (!ol)
        return;
    M(ol, 4)(ol, (DWORD FAR *)&u);
    wsprintf(s, "%s.updateoptions", k);
    lg_num(s, u);
    wsprintf(s, "%s.quellname", k);
    lg_yes(s, M(ol, 8)(ol, (LPSTR FAR *)&nm) == 0 && nm && !lstrcmpi(nm, path));
    REL(ol);
}
static void teil5(HINSTANCE ho, HINSTANCE hs, T_CREATE pCreate)
{
    T_CLTF pCLTF = (T_CLTF)GetProcAddress(ho, "OleCreateLinkToFile");
    T_CLFD pCLFD = (T_CLFD)GetProcAddress(ho, "OleCreateLinkFromData");
    T_QLFD pQLFD = (T_QLFD)GetProcAddress(ho, "OleQueryLinkFromData");
    T_OLOAD pOL = (T_OLOAD)GetProcAddress(ho, "OleLoad");
    T_OSAVE pOS = (T_OSAVE)GetProcAddress(ho, "OleSave");
    T_ISRUN pIR = (T_ISRUN)GetProcAddress(ho, "OleIsRunning");
    T_ODRAW pDraw = (T_ODRAW)GetProcAddress(ho, "OleDraw");
    T_RCS pRCS = (T_RCS)GetProcAddress(ho, "ReadClassStg");
    T_OPEN pOpen = (T_OPEN)GetProcAddress(hs, "StgOpenStorage");
    PU st = 0, o = 0, ps = 0, ol = 0;
    BYTE c[16];
    char lnk[160];
    DWORD r;
    lg_group("t5.");
    lpFM = (T_FM2)GetProcAddress(ho, "CreateFileMoniker");
    lpCSOH = (T_CSOH2)GetProcAddress(ho, "CreateStreamOnHGlobal");
    lpSave = (T_SAVESTM2)GetProcAddress(ho, "OleSaveToStream");
    lpWCls = (T_WCSTM)GetProcAddress(ho, "WriteClassStm");
    lg_yes("procs", pCLTF && pCLFD && pQLFD && pOL && pOS && pIR && pDraw && pRCS && pOpen && lpFM
           && lpCSOH && lpSave && lpWCls);
    if (!(pCLTF && pCLFD && pQLFD && pOL && pOS && pIR && pDraw && pRCS && pOpen && lpFM && lpCSOH
          && lpSave && lpWCls))
        return;
    lg_dir(lnk, "OLE5.STG");
    if ((r = pCreate(lnk, 0x1012L, 0L, (PU FAR *)&st)) != 0) {
        lg_hex("stgcreate", r);
        return;
    }
    lg_dir(path, "OLE2.STG");
    r = pCLTF(path, (const void FAR *)mkiid(0x112), 1L, (void FAR *)0, (PU)&site, st, (PU FAR *)&o);
    lg_hex("createlinktofile", r);
    if (!r && o) {
        lg_yes("laeuft", pIR(o));
        draw_check("gebunden", pDraw, o);
        link_check("neu", o);
        lg_hex("qi.persiststorage", M(o, 0)(o, (const void FAR *)mkiid(0x10A), (PU FAR *)&ps));
        lg_hex("olesave", pOS(ps, st, TRUE));
        REL(ps);
        lg_hex("close", M(o, 6)(o, 0L));
        lg_yes("nach_close.laeuft", pIR(o));
        REL(o);
    }
    lg_hex("readclassstg", pRCS(st, c));
    lg_yes("klasse.stdolelink", c[0] == 0 && c[1] == 3 && c[8] == 0xC0 && c[15] == 0x46);
    {
        PU stm = 0;
        lg_hex("strom.ole1", M(st, 4)(st, (LPCSTR)"\1Ole", (void FAR *)0, 0x10L, 0L, (PU FAR *)&stm));
        REL(stm);
    }
    streams("datei", st);
    REL(st);

    r = pOpen(lnk, (PU)0, 0x12L, (void FAR *)0, 0L, (PU FAR *)&st);
    lg_hex("stgopen", r);
    if (r)
        return;
    r = pOL(st, (const void FAR *)mkiid(0x112), (PU)&site, (PU FAR *)&o);
    lg_hex("oleload", r);
    if (!r && o) {
        lg_yes("geladen.laeuft", pIR(o));
        link_check("geladen", o);
        draw_check("ohne_quelle", pDraw, o);
        if (!M(o, 0)(o, (const void FAR *)mkiid(0x11D), (PU FAR *)&ol)) {
            lg_hex("update", M(ol, 13)(ol, (PU)0));
            lg_yes("update.laeuft", pIR(o));
            lg_hex("unbindsource", M(ol, 12)(ol));
            lg_yes("unbind.laeuft", pIR(o));
            REL(ol);
        }
        REL(o);
    }
    REL(st);

    cf_lnk = RegisterClipboardFormat("Link Source");
    lg_hex("querylink", pQLFD((PU)&cdo));
    lg_dir(lnk, "OLE6.STG");
    if (!pCreate(lnk, 0x1012L, 0L, (PU FAR *)&st)) {
        r = pCLFD((PU)&cdo, (const void FAR *)mkiid(0x112), 1L, (void FAR *)0, (PU)&site, st,
                  (PU FAR *)&o);
        lg_hex("createlinkfromdata", r);
        if (!r && o) {
            link_check("ausdaten", o);
            draw_check("ausdaten", pDraw, o);
            lg_hex("ausdaten.close", M(o, 6)(o, 0L));
            REL(o);
        }
        REL(st);
    }
    cf_lnk = 0;
    lg_num("site.refs", site.refs);
    lg_num("cdo.refs", cdo.refs);
}

/* ---- Teil 9: Aufzaehler der Moniker, IParseDisplayName, statische Objekte ---- */
static WORD sd_cf;                              /* was die Quelle liefert  */
static struct { const void FAR *vt; WORD refs; } sdo;
static DWORD METH sd_add(PU t) { (void)t; return ++sdo.refs; }
static DWORD METH sd_rel(PU t) { (void)t; return --sdo.refs; }
static DWORD METH sd_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    *pv = 0;
    if (!is_iid(r, 0) && !is_iid(r, 0x10E))
        return 0x80000004UL;
    sdo.refs++;
    *pv = t;
    return 0;
}
/* 4 x 2 Punkte, links schwarz, rechts weiss */
static DWORD METH sd_getdata(PU t, WORD FAR *fe, WORD FAR *md)
{
    static const WORD row[2] = { 0x3030, 0x3030 };
    HGLOBAL h;
    LPBITMAPINFOHEADER b;
    DWORD FAR *q;
    (void)t;
    if (fe[0] != sd_cf)
        return 0x80040064UL;
    if (sd_cf == CF_METAFILEPICT)
        return cd_getdata(t, fe, md);
    md[1] = md[3] = md[4] = md[5] = 0;
    if (sd_cf == CF_BITMAP) {
        md[0] = 16;
        md[2] = (WORD)CreateBitmap(4, 2, 1, 1, (LPSTR)row);
        return 0;
    }
    h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 56);
    b = (LPBITMAPINFOHEADER)GlobalLock(h);
    b->biSize = 40; b->biWidth = 4; b->biHeight = 2; b->biPlanes = 1; b->biBitCount = 1;
    b->biXPelsPerMeter = b->biYPelsPerMeter = 1000;
    q = (DWORD FAR *)(b + 1);
    q[1] = 0x00FFFFFFUL;
    q[2] = q[3] = 0x30;
    GlobalUnlock(h);
    md[0] = 1;
    md[2] = (WORD)h;
    return 0;
}
static DWORD METH sd_no(PU t) { (void)t; return 0x80000001UL; }
static DWORD METH sd_query(PU t, WORD FAR *fe) { (void)t; return fe[0] == sd_cf ? 0L : 1L; }
static const MF vt_sdo[] = {
    (MF)sd_qi, (MF)sd_add, (MF)sd_rel, (MF)sd_getdata, (MF)sd_no, (MF)sd_query,
    (MF)sd_no, (MF)sd_no, (MF)sd_no, (MF)sd_no, (MF)sd_no, (MF)sd_no
};

static void st_look(LPCSTR k, PU o, T_ODRAW pDraw)  /* Bild und Eigenschaften */
{
    char key[40];
    BYTE g[16];
    HDC dc, m;
    HBITMAP b, ob;
    RECT rc;
    long ext[2];
    DWORD v = 0;
    PU x = 0;
    LPSTR ut = 0;
    int i;
    char pic[12];
    wsprintf(key, "%s.klasse", k);
    M(o, 15)(o, (BYTE FAR *)g);
    lg_bytes(key, g, 16);
    wsprintf(key, "%s.groesse", k);
    if (!M(o, 18)(o, 1L, (long FAR *)ext)) {
        wsprintf(lg_buf, "%ld %ld", ext[0], ext[1]);
        lg_raw(key, lg_buf);
    }
    wsprintf(key, "%s.status", k);
    M(o, 22)(o, 1L, (DWORD FAR *)&v);
    lg_hex(key, v);
    wsprintf(key, "%s.verben", k);
    lg_hex(key, M(o, 12)(o, (PU FAR *)&x));
    wsprintf(key, "%s.doverb", k);
    lg_hex(key, M(o, 11)(o, 0L, (void FAR *)0, (PU)&site, 0L, (WORD)0, (void FAR *)0));
    wsprintf(key, "%s.art", k);
    if (!M(o, 16)(o, 1L, (LPSTR FAR *)&ut) && ut)
        lg_raw(key, ut);
    dc = GetDC(0);
    m = CreateCompatibleDC(dc);
    b = CreateCompatibleBitmap(dc, 40, 20);
    ReleaseDC(0, dc);
    ob = SelectObject(m, b);
    rc.left = rc.top = 0; rc.right = 40; rc.bottom = 20;
    FillRect(m, &rc, GetStockObject(GRAY_BRUSH));
    wsprintf(key, "%s.draw", k);
    lg_hex(key, pDraw(o, 1L, m, (const RECT FAR *)&rc));
    for (i = 0; i < 4; i++) {
        COLORREF c = GetPixel(m, 5 + i * 10, 10);
        pic[i] = c == 0 ? '#' : c == 0xFFFFFFUL ? '.' : 'x';
    }
    pic[4] = 0;
    wsprintf(key, "%s.bild", k);
    lg_raw(key, pic);
    SelectObject(m, ob);
    DeleteObject(b);
    DeleteDC(m);
}
static void em_list(LPCSTR k, PU e, PU bc)      /* Moniker eines Aufzaehlers */
{
    PU m = 0;
    DWORD got = 0;
    LPSTR nm;
    int i, n;
    lg_buf[0] = 0;
    n = 0;
    for (i = 0; i < 8 && !M(e, 3)(e, 1L, (PU FAR *)&m, (DWORD FAR *)&got) && m; i++) {
        nm = 0;
        M(m, 20)(m, bc, (PU)0, (LPSTR FAR *)&nm);
        if (nm && n + lstrlen(nm) < 200) {
            LPSTR q = nm + lstrlen(nm);         /* nur der Dateiname       */
            while (q > nm && q[-1] != '\\')
                q--;
            n += wsprintf(lg_buf + n, "%s ", q);
        }
        REL(m);
    }
    lg_raw(k, lg_buf[0] ? lg_buf : (LPSTR)"-");
}
static void teil9(HINSTANCE ho, HINSTANCE hs, T_CREATE pCreate)
{
    static const WORD fmt[3] = { CF_METAFILEPICT, CF_DIB, CF_BITMAP };
    static const char __far * const kn[3] = { "mf", "dib", "bmp" };
    T_FM pFM = (T_FM)GetProcAddress(ho, "CreateFileMoniker");
    T_IM pIM = (T_IM)GetProcAddress(ho, "CreateItemMoniker");
    T_GC pGC = (T_GC)GetProcAddress(ho, "CreateGenericComposite");
    T_BC pBC = (T_BC)GetProcAddress(ho, "CreateBindCtx");
    T_GROT pROT = (T_GROT)GetProcAddress(ho, "GetRunningObjectTable");
    T_PARSE pParse = (T_PARSE)GetProcAddress(ho, "MkParseDisplayName");
    T_CFD pStat = (T_CFD)GetProcAddress(ho, "OleCreateStaticFromData");
    T_QCFD pQ = (T_QCFD)GetProcAddress(ho, "OleQueryCreateFromData");
    T_OLOAD pLoad = (T_OLOAD)GetProcAddress(ho, "OleLoad");
    T_OSAVE pSave = (T_OSAVE)GetProcAddress(ho, "OleSave");
    T_ODRAW pDraw = (T_ODRAW)GetProcAddress(ho, "OleDraw");
    PU fm = 0, im = 0, i2 = 0, cm = 0, c2 = 0, e = 0, e2 = 0, bc = 0, rot = 0, pm = 0, st = 0, o = 0, p = 0;
    DWORD r, reg = 0, eaten = 0;
    char doc[160], full[180], key[24];
    WORD fe[9];
    HFILE f;
    int i;
    (void)hs;
    lg_group("t9.");
    lg_yes("procs", pFM && pIM && pGC && pBC && pROT && pParse && pStat && pQ && pLoad && pSave && pDraw);
    if (!(pFM && pIM && pGC && pBC && pROT && pParse && pStat && pQ && pLoad && pSave && pDraw))
        return;
    icont.vt = (const void FAR *)vt_icont;
    icont.refs = 1;
    lg_dir(doc, "R_OLE9.DOC");
    f = _lcreat(doc, 0);
    if (f != HFILE_ERROR)
        _lclose(f);
    pBC(0L, (PU FAR *)&bc);
    pFM(doc, (PU FAR *)&fm);
    pIM("!", "Teil1", (PU FAR *)&im);
    pIM("!", "Zelle", (PU FAR *)&i2);
    pGC(fm, im, (PU FAR *)&c2);
    pGC(c2, i2, (PU FAR *)&cm);
    if (!bc || !fm || !im || !i2 || !cm)
        return;
    /* Aufzaehler: vorwaerts, rueckwaerts, Reset/Skip/Clone */
    lg_hex("enum", M(cm, 12)(cm, TRUE, (PU FAR *)&e));
    if (e) {
        em_list("enum.vor", e, bc);
        lg_hex("enum.ende", M(e, 3)(e, 1L, (PU FAR *)&p, (DWORD FAR *)&eaten));
        lg_hex("enum.reset", M(e, 5)(e));
        lg_hex("enum.skip", M(e, 4)(e, 1L));
        lg_hex("enum.clone", M(e, 6)(e, (PU FAR *)&e2));
        if (e2)
            em_list("enum.clone.rest", e2, bc);
        REL(e2);
        lg_hex("enum.skip_zu_weit", M(e, 4)(e, 9L));
        REL(e);
    }
    M(cm, 12)(cm, FALSE, (PU FAR *)&e);
    if (e)
        em_list("enum.zurueck", e, bc);
    REL(e);
    lg_hex("enum.einfach", M(fm, 12)(fm, TRUE, (PU FAR *)&e));
    lg_yes("enum.einfach.null", !e);
    REL(e);
    /* laufende Objekte; das Dokument uebersetzt "#Name" selbst */
    pROT(0L, (PU FAR *)&rot);
    if (rot) {
        lg_hex("rot.register", M(rot, 3)(rot, 0L, (PU)&icont, fm, (DWORD FAR *)&reg));
        lg_hex("rot.enum", M(rot, 9)(rot, (PU FAR *)&e));
        if (e)
            em_list("rot.liste", e, bc);
        REL(e);
        lstrcpy(full, doc);
        lstrcat(full, "#Zelle");
        eaten = 0;
        parses = 0;
        r = pParse(bc, full, (DWORD FAR *)&eaten, (PU FAR *)&pm);
        lg_hex("parse.dokument", r);
        lg_num("parse.aufrufe", parses);
        lg_num("parse.rest", (long)lstrlen(full) - (long)eaten);
        if (pm) {
            REL(c2);
            pGC(fm, i2, (PU FAR *)&c2);
            lg_hex("parse.gleich", M(pm, 13)(pm, c2));
            REL(pm);
        }
        lstrcpy(full, doc);
        lstrcat(full, "?weg");
        lg_yes("parse.fehler", pParse(bc, full, (DWORD FAR *)&eaten, (PU FAR *)&pm) != 0 && !pm);
        lg_hex("rot.revoke", M(rot, 4)(rot, reg));
        REL(rot);
    }
    REL(c2); REL(cm); REL(i2); REL(im); REL(fm); REL(bc);
    lg_num("icont.refs", icont.refs);
    /* statische Objekte aus Metadatei, DIB und Bitmap */
    sdo.vt = (const void FAR *)vt_sdo;
    sdo.refs = 1;
    sd_cf = CF_TEXT;
    lg_hex("static.query_text", pQ((PU)&sdo));
    lg_dir(path, "OLE9.STG");
    for (i = 0; i < 3; i++) {
        sd_cf = fmt[i];
        wsprintf(key, "%s.query", (LPSTR)kn[i]);
        lg_hex(key, pQ((PU)&sdo));
        if (pCreate(path, 0x1012L, 0L, (PU FAR *)&st))
            continue;
        fe_set(fe, fmt[i], fmt[i] == CF_DIB ? 1 : fmt[i] == CF_BITMAP ? 16 : 32);
        r = pStat((PU)&sdo, (const void FAR *)mkiid(0x112), i == 1 ? 2L : 1L, i == 1 ? (void FAR *)fe : (void FAR *)0,
                  (PU)&site, st, (PU FAR *)&o);
        wsprintf(key, "%s.create", (LPSTR)kn[i]);
        lg_hex(key, r);
        if (!r && o) {
            st_look((LPSTR)kn[i], o, pDraw);
            M(o, 0)(o, (const void FAR *)mkiid(0x10A), (PU FAR *)&p);
            wsprintf(key, "%s.save", (LPSTR)kn[i]);
            lg_hex(key, p ? pSave(p, st, TRUE) : 1L);
            if (p)
                M(p, 8)(p, (PU)0);
            REL(p);
            M(o, 6)(o, 1L);
            REL(o);
            wsprintf(key, "%s.load", (LPSTR)kn[i]);
            r = pLoad(st, (const void FAR *)mkiid(0x112), (PU)&site, (PU FAR *)&o);
            lg_hex(key, r);
            wsprintf(key, "%s2", (LPSTR)kn[i]);
            if (!r && o)
                st_look(key, o, pDraw);
            REL(o);
        }
        REL(st);
    }
    lg_hex("static.render0", pStat((PU)&sdo, (const void FAR *)mkiid(0x112), 0L, (void FAR *)0, (PU)&site, (PU)&sdo, (PU FAR *)&o));
    lg_num("sdo.refs", sdo.refs);
    lg_num("site.refs", site.refs);
}

/* ---- Teil 6: Ziehen und Ablegen ---- */
typedef DWORD (FAR PASCAL *T_RDD)(HWND, PU);
typedef DWORD (FAR PASCAL *T_REVDD)(HWND);
typedef DWORD (FAR PASCAL *T_DODD)(PU, PU, DWORD, DWORD FAR *);
static struct { const void FAR *vt; WORD refs; } ddt, dsrc;
static WORD dd_enter, dd_over, dd_leave, dd_drop, dd_step, dd_end, dd_fb;
static short dd_x, dd_y;
static DWORD dd_eff;
static HWND dd_a;
static DWORD METH tg_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    if (is_iid(r, 0) || is_iid(r, 0x122)) {
        ddt.refs++;
        *pv = t;
        return 0;
    }
    *pv = 0;
    return 0x80000004UL;
}
static DWORD METH tg_add(PU t) { (void)t; return ++ddt.refs; }
static DWORD METH tg_rel(PU t) { (void)t; return --ddt.refs; }
static DWORD METH tg_enter(PU t, PU d, DWORD ks, long x, long y, DWORD FAR *eff)
{
    (void)t; (void)d; (void)ks;
    dd_enter++;
    lg_yes("ziel.enter.punkt", x == dd_x && y == dd_y);
    *eff &= 1;                                  /* DROPEFFECT_COPY */
    return 0;
}
static DWORD METH tg_over(PU t, DWORD ks, long x, long y, DWORD FAR *eff)
{
    (void)t; (void)ks; (void)x; (void)y;
    dd_over++;
    *eff &= 1;
    return 0;
}
static DWORD METH tg_leave(PU t) { (void)t; dd_leave++; return 0; }
static DWORD METH tg_drop(PU t, PU d, DWORD ks, long x, long y, DWORD FAR *eff)
{
    WORD fe[9], md[6];
    LPSTR p;
    (void)t; (void)ks; (void)x; (void)y;
    dd_drop++;
    fe_set(fe, CF_TEXT, 1);
    if (!M(d, 3)(d, (void FAR *)fe, (void FAR *)md) && (p = (LPSTR)GlobalLock((HGLOBAL)md[2])) != 0) {
        lg_raw("ziel.drop.text", p);
        GlobalUnlock((HGLOBAL)md[2]);
        prsm((void FAR *)md);
    }
    *eff &= 1;
    return 0;
}
static const MF vt_ddt[] = {
    (MF)tg_qi, (MF)tg_add, (MF)tg_rel, (MF)tg_enter, (MF)tg_over, (MF)tg_leave, (MF)tg_drop
};
static DWORD METH sr_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    if (is_iid(r, 0) || is_iid(r, 0x121)) {
        dsrc.refs++;
        *pv = t;
        return 0;
    }
    *pv = 0;
    return 0x80000004UL;
}
static DWORD METH sr_add(PU t) { (void)t; return ++dsrc.refs; }
static DWORD METH sr_rel(PU t) { (void)t; return --dsrc.refs; }
/* gesteuert: erst Maus auf den Zielpunkt, dann zwei Runden, dann Ende */
static DWORD METH sr_query(PU t, BOOL esc, DWORD ks)
{
    (void)t; (void)esc; (void)ks;
    if (dd_step == 0)
        SetCursorPos(dd_x, dd_y);
    if (dd_step++ < 3) {
        PostMessage(dd_a, WM_NULL, 0, 0);       /* naechste Runde */
        return 0;
    }
    return dd_end ? 0x00040100UL : 0x00040101UL;    /* DROP / CANCEL */
}
static DWORD METH sr_feedback(PU t, DWORD eff)
{
    (void)t;
    dd_fb++;
    dd_eff = eff;
    return 0x00040102UL;                        /* USEDEFAULTCURSORS */
}
static const MF vt_dsrc[] = { (MF)sr_qi, (MF)sr_add, (MF)sr_rel, (MF)sr_query, (MF)sr_feedback };

static DWORD drag(LPCSTR k, T_DODD pDo, short x, short y, WORD drop)
{
    DWORD r, eff = 0;
    dd_enter = dd_over = dd_leave = dd_drop = dd_step = dd_fb = 0;
    dd_x = x; dd_y = y; dd_end = drop;
    SetCursorPos(70, 340);                      /* ueber der Quelle */
    r = pDo((PU)&cdo, (PU)&dsrc, 3L, (DWORD FAR *)&eff);
    wsprintf(s, "%s", k);
    lg_hex(s, r);
    wsprintf(s, "%s.wirkung", k);
    lg_num(s, eff);
    wsprintf(lg_buf, "enter %u over %u leave %u drop %u feedback %u letzte %lu", dd_enter, dd_over,
             dd_leave, dd_drop, dd_fb, dd_eff);
    wsprintf(s, "%s.ziel", k);
    lg_raw(s, lg_buf);
    return r;
}
static void teil6(HINSTANCE hi, HINSTANCE ho, HINSTANCE hs, T_CREATE pCreate)
{
    T_RDD pReg = (T_RDD)GetProcAddress(ho, "RegisterDragDrop");
    T_REVDD pRev = (T_REVDD)GetProcAddress(ho, "RevokeDragDrop");
    T_DODD pDo = (T_DODD)GetProcAddress(ho, "DoDragDrop");
    T_OCREATE pOC = (T_OCREATE)GetProcAddress(ho, "OleCreate");
    WNDCLASS wc;
    HWND hb;
    PU st = 0;
    DWORD r;
    (void)hs;
    lg_group("t6.");
    lg_yes("procs", pReg && pRev && pDo && pOC);
    if (!(pReg && pRev && pDo && pOC))
        return;
    wc.style = 0; wc.cbClsExtra = 0; wc.cbWndExtra = 0; wc.hIcon = 0; wc.hCursor = 0;
    wc.lpszMenuName = 0;
    wc.lpfnWndProc = DefWindowProc;
    wc.hInstance = hi;
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    wc.lpszClassName = "R_OLEDD";
    RegisterClass(&wc);
    dd_a = CreateWindow("R_OLEDD", "Quelle", WS_POPUP | WS_BORDER | WS_VISIBLE, 20, 300, 100, 80,
                        0, 0, hi, 0);
    hb = CreateWindow("R_OLEDD", "Ziel", WS_POPUP | WS_BORDER | WS_VISIBLE, 160, 300, 100, 80,
                      0, 0, hi, 0);
    lg_yes("fenster", dd_a && hb);
    ddt.vt = (const void FAR *)vt_ddt;
    ddt.refs = 1;
    dsrc.vt = (const void FAR *)vt_dsrc;
    dsrc.refs = 1;
    cdo.refs = 1;
    lg_hex("register", pReg(hb, (PU)&ddt));
    lg_hex("register.doppelt", pReg(hb, (PU)&ddt));
    drag("ablegen", pDo, 200, 340, 1);
    drag("abbrechen", pDo, 200, 340, 0);
    drag("daneben", pDo, 500, 440, 1);
    lg_hex("revoke", pRev(hb));
    lg_hex("revoke.nochmal", pRev(hb));
    lg_num("ziel.refs", ddt.refs);

    /* andere Task: R_OLESV meldet ein Ziel an (Verb 3) */
    lg_dir(path, "OLE4.STG");
    r = pCreate(path, 0x1012L, 0L, (PU FAR *)&st);
    if (!r) {
        r = pOC((const void FAR *)clsid, (const void FAR *)mkiid(0x112), 1L, (void FAR *)0, (PU)&site,
                st, (PU FAR *)&oo);
        lg_hex("olecreate", r);
        if (!r) {
            lg_hex("doverb3", M(oo, 11)(oo, 3L, (void FAR *)0, (PU)&site, 0L, (WORD)0, (void FAR *)0));
            drag("fremd", pDo, 340, 340, 1);
            sv_line("sv.dd.text");
            lg_hex("close", M(oo, 6)(oo, 1L));
            REL(oo);
        }
        REL(st);
    }
    lg_num("quelle.refs", dsrc.refs);
    lg_num("cdo.refs", cdo.refs);
    DestroyWindow(hb);
    DestroyWindow(dd_a);
}

/* ---- Teil 7: In-Place-Aktivierung ----
   Rahmenfenster mit Menue Datei/Container und Kuerzel F5; der Server
   (Verb -5) legt sein Fenster hinein, teilt das Menue und reicht F5 per
   OleTranslateAccelerator an den Rahmen */
typedef DWORD (FAR PASCAL *T_SMD)(WORD, HWND, HWND, PU, PU);
typedef BOOL  (FAR PASCAL *T_ISACC)(HGLOBAL, int, MSG FAR *, WORD FAR *);
static T_SMD pSetMD;
static HWND ipF;
static HMENU ipmenu, ipfile, ipcont;
static HGLOBAL ipacc;
static PU ipao;
static WORD ip_ccmd, ip_last, ip_ta, ip_ta_id, ip_uia, ip_uid, ip_ipa, ip_ipd;
long FAR PASCAL __export ipf_wnd(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_COMMAND) {
        ip_ccmd++;
        ip_last = wp;
    }
    return DefWindowProc(h, m, wp, lp);
}
static DWORD METH ip_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    if (is_iid(r, 0) || is_iid(r, 0x114) || (t == (PU)&ipst && is_iid(r, 0x119)) ||
        (t == (PU)&ipfr && (is_iid(r, 0x115) || is_iid(r, 0x116)))) {
        *pv = t;
        ((WORD FAR *)t)[2]++;
        return 0;
    }
    *pv = 0;
    return 0x80000004UL;
}
static DWORD METH ip_add(PU t) { return ++((WORD FAR *)t)[2]; }
static DWORD METH ip_rel(PU t) { return --((WORD FAR *)t)[2]; }
static DWORD METH ip_ok(PU t) { (void)t; return 0; }
static DWORD METH ip_okb(PU t, BOOL f) { (void)t; (void)f; return 0; }
static DWORD METH ip_getwnd(PU t, HWND FAR *h) { (void)t; *h = ipF; return 0; }
static DWORD METH is_can(PU t) { (void)t; wo("site.caninplaceactivate"); return 0; }
static DWORD METH is_ipa(PU t) { (void)t; ip_ipa++; return 0; }
static DWORD METH is_uia(PU t) { (void)t; ip_uia++; return 0; }
static DWORD METH is_ctx(PU t, PU FAR *f, PU FAR *d, RECT FAR *pos, RECT FAR *clip, WORD FAR *fi)
{
    (void)t;
    wo("site.getwindowcontext");
    *f = (PU)&ipfr;
    ipfr.refs++;
    *d = 0;
    SetRect(pos, 10, 10, 110, 60);
    GetClientRect(ipF, clip);
    fi[1] = 0;
    fi[2] = ipF;
    fi[3] = ipacc;
    fi[4] = 1;
    return 0;
}
static DWORD METH is_scroll(PU t, int cx, int cy) { (void)t; (void)cx; (void)cy; return 0; }
static DWORD METH is_uid(PU t, BOOL f) { (void)t; (void)f; ip_uid++; return 0; }
static DWORD METH is_ipd(PU t) { (void)t; ip_ipd++; return 0; }
static DWORD METH is_posrect(PU t, RECT FAR *r) { (void)t; (void)r; return 0; }
static const MF vt_ipst[] = {
    (MF)ip_qi, (MF)ip_add, (MF)ip_rel, (MF)ip_getwnd, (MF)ip_okb, (MF)is_can, (MF)is_ipa,
    (MF)is_uia, (MF)is_ctx, (MF)is_scroll, (MF)is_uid, (MF)is_ipd, (MF)ip_ok, (MF)ip_ok,
    (MF)is_posrect
};
static DWORD METH fr_border(PU t, RECT FAR *r) { (void)t; GetClientRect(ipF, r); return 0; }
static DWORD METH fr_space(PU t, RECT FAR *r) { (void)t; (void)r; return 0; }
static DWORD METH fr_active(PU t, PU ao, LPCSTR name)
{
    (void)t;
    REL(ipao);
    ipao = ao;
    if (ao) {
        M(ao, 1)(ao);
        wo("frame.setactiveobject");
        lg_str("frame.setactiveobject.name", name ? name : (LPCSTR)"-");
    }
    return 0;
}
static DWORD METH fr_insert(PU t, HMENU hm, long FAR *w)
{
    (void)t;
    wo("frame.insertmenus");
    AppendMenu(hm, MF_POPUP, (UINT)ipfile, "Datei");
    AppendMenu(hm, MF_POPUP, (UINT)ipcont, "Container");
    w[0] = 1;
    w[2] = 1;
    w[4] = 0;
    return 0;
}
static DWORD METH fr_setmenu(PU t, HMENU hm, WORD hom, HWND act)
{
    DWORD r;
    (void)t;
    r = pSetMD(hom, ipF, act, (PU)&ipfr, ipao);
    SetMenu(ipF, hm ? hm : ipmenu);
    lg_hex(hm ? "frame.setmenu.setmenudescriptor" : "frame.setmenu0.setmenudescriptor", r);
    return 0;
}
static DWORD METH fr_remove(PU t, HMENU hm)
{
    int i;
    HMENU p;
    (void)t;
    for (i = GetMenuItemCount(hm) - 1; i >= 0; i--)
        if ((p = GetSubMenu(hm, i)) == ipfile || p == ipcont)
            RemoveMenu(hm, i, MF_BYPOSITION);
    return 0;
}
static DWORD METH fr_status(PU t, LPCSTR s1) { (void)t; lg_str("frame.statustext", s1); return 0; }
static DWORD METH fr_ta(PU t, MSG FAR *m, WORD id)
{
    (void)t; (void)m;
    wo("frame.translateaccelerator");
    ip_ta++;
    ip_ta_id = id;
    return 0;
}
static const MF vt_ipfr[] = {
    (MF)ip_qi, (MF)ip_add, (MF)ip_rel, (MF)ip_getwnd, (MF)ip_okb, (MF)fr_border, (MF)fr_space,
    (MF)fr_space, (MF)fr_active, (MF)fr_insert, (MF)fr_setmenu, (MF)fr_remove, (MF)fr_status,
    (MF)ip_okb, (MF)fr_ta
};
static void pump(void)
{
    MSG m;
    while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
}
static void teil7(HINSTANCE hi, HINSTANCE ho, T_CREATE pCreate)
{
    T_OCREATE pOC = (T_OCREATE)GetProcAddress(ho, "OleCreate");
    T_ISACC pIsAcc = (T_ISACC)GetProcAddress(ho, "IsAccelerator");
    WNDCLASS wc;
    BYTE FAR *ap;
    MSG km;
    WORD cmd;
    HMENU hm;
    HWND kid = 0, h2 = 0;
    RECT rc, rc2;
    POINT pt;
    PU st = 0, ipo = 0;
    DWORD r;
    lg_group("t7.");
    pSetMD = (T_SMD)GetProcAddress(ho, "OleSetMenuDescriptor");
    lg_yes("procs", pOC && pIsAcc && pSetMD);
    if (!(pOC && pIsAcc && pSetMD))
        return;
    ipst.vt = (const void FAR *)vt_ipst;
    ipst.refs = 1;
    ipfr.vt = (const void FAR *)vt_ipfr;
    ipfr.refs = 1;
    wc.style = 0; wc.cbClsExtra = 0; wc.cbWndExtra = 0; wc.hIcon = 0; wc.hCursor = 0;
    wc.lpszMenuName = 0;
    wc.lpfnWndProc = ipf_wnd;
    wc.hInstance = hi;
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    wc.lpszClassName = "R_OLEIPF";
    RegisterClass(&wc);
    ipmenu = CreateMenu();
    ipfile = CreatePopupMenu();
    AppendMenu(ipfile, MF_STRING, 100, "Neu");
    ipcont = CreatePopupMenu();
    AppendMenu(ipcont, MF_STRING, 101, "Optionen");
    AppendMenu(ipmenu, MF_POPUP, (UINT)ipfile, "Datei");
    AppendMenu(ipmenu, MF_POPUP, (UINT)ipcont, "Container");
    ipF = CreateWindow("R_OLEIPF", "Container", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 400, 250,
                       0, ipmenu, hi, 0);
    lg_yes("rahmen", ipF != 0);
    ipacc = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE, 5);
    ap = (BYTE FAR *)GlobalLock(ipacc);
    ap[0] = 0x01 | 0x80;                        /* FVIRTKEY, letzter */
    *(WORD FAR *)(ap + 1) = VK_F5;
    *(WORD FAR *)(ap + 3) = 300;
    GlobalUnlock(ipacc);
    km.hwnd = ipF; km.message = WM_KEYDOWN; km.wParam = VK_F5; km.lParam = 1; km.time = 0;
    km.pt.x = km.pt.y = 0;
    lg_yes("isaccel.f5", pIsAcc(ipacc, 1, &km, &cmd));
    lg_num("isaccel.f5.cmd", cmd);
    km.wParam = VK_F6;
    lg_yes("isaccel.f6", pIsAcc(ipacc, 1, &km, &cmd));
    km.message = WM_CHAR;
    km.wParam = VK_F5;
    lg_yes("isaccel.char", pIsAcc(ipacc, 1, &km, &cmd));

    lg_dir(path, "OLE7.STG");
    r = pCreate(path, 0x1012L, 0L, (PU FAR *)&st);
    lg_hex("stgcreate", r);
    if (!r) {
        r = pOC((const void FAR *)clsid, (const void FAR *)mkiid(0x112), 1L, (void FAR *)0, (PU)&site,
                st, (PU FAR *)&oo);
        lg_hex("olecreate", r);
    }
    if (!r) {
        SetRect(&rc, 10, 10, 110, 60);
        lg_hex("doverb", M(oo, 11)(oo, -5L, (void FAR *)0, (PU)&site, 0L, (WORD)ipF, (void FAR *)&rc));
        lg_num("site.oninplaceactivate", ip_ipa);
        lg_num("site.onuiactivate", ip_uia);
        hm = GetMenu(ipF);
        lg_yes("menu.gemeinsam", hm && hm != ipmenu);
        lg_num("menu.punkte", GetMenuItemCount(hm));
        GetMenuString(hm, 1, s, sizeof(s), MF_BYPOSITION);
        lg_str("menu.punkt1", s);
        kid = GetWindow(ipF, GW_CHILD);
        lg_yes("kind", kid != 0);
        lg_yes("kind.fremde_task", kid && GetWindowTask(kid) != me);
        lg_num("frame.ta", ip_ta);
        lg_num("frame.ta.id", ip_ta_id);
        sv_line("sv.ip.ota.f5");
        sv_line("sv.ip.ota.f6");
        sv_line("sv.ip.breite0");
        sv_line("sv.ip.fi.accel");
        r = M(oo, 0)(oo, (const void FAR *)mkiid(0x113), (PU FAR *)&ipo);
        lg_hex("qi.inplaceobject", r);
        if (!r) {
            lg_hex("ipo.getwindow", M(ipo, 3)(ipo, (HWND FAR *)&h2));
            lg_yes("ipo.getwindow.kind", h2 == kid);
            /* Menue: Popup des Servers -> Befehl geht an sein Fenster */
            ip_ccmd = 0;
            SendMessage(ipF, WM_INITMENU, (WPARAM)hm, 0L);
            SendMessage(ipF, WM_INITMENUPOPUP, (WPARAM)GetSubMenu(hm, 1), MAKELONG(1, 0));
            PostMessage(ipF, WM_COMMAND, 200, 0L);
            pump();
            sv_line("sv.ip.initmenupopup.eigenes");
            sv_line("sv.ip.cmd1");
            sv_line("sv.ip.cmd.task");
            lg_num("rahmen.cmd.server", ip_ccmd);
            /* Popup des Containers -> bleibt hier */
            SendMessage(ipF, WM_INITMENUPOPUP, (WPARAM)ipfile, MAKELONG(0, 0));
            PostMessage(ipF, WM_COMMAND, 100, 0L);
            pump();
            lg_num("rahmen.cmd", ip_ccmd);
            lg_num("rahmen.cmd.id", ip_last);
            /* WM_MENUSELECT auf dem Popup des Servers */
            SendMessage(ipF, WM_MENUSELECT, (WPARAM)GetSubMenu(hm, 1), MAKELONG(MF_POPUP, hm));
            PostMessage(ipF, WM_COMMAND, 200, 0L);
            pump();
            sv_line("sv.ip.cmd2");
            lg_num("rahmen.cmd.2", ip_ccmd);
            /* Kuerzel (lParam HIWORD 1) bleibt beim Rahmen */
            PostMessage(ipF, WM_COMMAND, 300, MAKELONG(0, 1));
            pump();
            lg_num("rahmen.cmd.kuerzel", ip_last);
            SetRect(&rc2, 30, 20, 130, 70);
            lg_hex("ipo.setobjectrects", M(ipo, 7)(ipo, (RECT FAR *)&rc2, (RECT FAR *)&rc2));
            GetWindowRect(kid, &rc);
            pt.x = rc.left;
            pt.y = rc.top;
            ScreenToClient(ipF, &pt);
            lg_num("kind.x", pt.x);
            lg_num("kind.y", pt.y);
            lg_hex("ipo.uideactivate", M(ipo, 6)(ipo));
            lg_num("site.onuideactivate", ip_uid);
            lg_yes("menu.zurueck", GetMenu(ipF) == ipmenu);
            lg_num("menu.datei.punkte", GetMenuItemCount(ipfile));
            lg_yes("activeobject.los", ipao == 0);
            PostMessage(ipF, WM_COMMAND, 200, 0L);
            pump();
            lg_num("rahmen.cmd.nachher", ip_last);
            lg_hex("ipo.inplacedeactivate", M(ipo, 5)(ipo));
            lg_num("site.oninplacedeactivate", ip_ipd);
            lg_yes("kind.weg", !IsWindow(kid));
            REL(ipo);
        }
        REL(ipao);
        lg_hex("close", M(oo, 6)(oo, 1L));
        REL(oo);
    }
    REL(st);
    lg_num("site.refs", ipst.refs);
    lg_num("frame.refs", ipfr.refs);
    DestroyWindow(ipF);
    GlobalFree(ipacc);
}

/* Teil 8: OLE-Automatisierung (OLE2DISP, nur wenn vorhanden):
   RegisterActiveObject/GetActiveObject/RevokeActiveObject - CorelDRAW 5
   meldet sich so als Automatisierungsserver an */
typedef DWORD (FAR PASCAL *T_RAO)(PU, const void FAR *, DWORD, DWORD FAR *);
typedef DWORD (FAR PASCAL *T_GAO)(const void FAR *, void FAR *, PU FAR *);
typedef DWORD (FAR PASCAL *T_RVK)(DWORD, void FAR *);
static void teil8(void)
{
    HINSTANCE hd;
    T_RAO pR;
    T_GAO pG;
    T_RVK pV;
    DWORD dw = 0, hr;
    PU p = 0;
    lg_group("OLE.Auto");
    hd = LoadLibrary("OLE2DISP.DLL");
    if (hd < 32) {
        lg_note("OLE2DISP fehlt");
        return;
    }
    pR = (T_RAO)GetProcAddress(hd, "REGISTERACTIVEOBJECT");
    pG = (T_GAO)GetProcAddress(hd, "GETACTIVEOBJECT");
    pV = (T_RVK)GetProcAddress(hd, "REVOKEACTIVEOBJECT");
    lg_yes("procs", pR && pG && pV);
    if (pR && pG && pV) {
        lg_hex("get.vorher", pG(clsid, 0, &p));
        if (p) REL(p);
        hr = pR((PU)&sink, clsid, 0L, &dw);
        lg_hex("register", hr);
        lg_yes("register.dw", dw != 0);
        hr = pG(clsid, 0, &p);
        lg_hex("get", hr);
        lg_yes("get.obj", p == (PU)&sink);
        if (p) REL(p);
        lg_hex("revoke", pV(dw, 0));
        lg_hex("get.nachher", pG(clsid, 0, &p));
        if (p) REL(p);
    }
    FreeLibrary(hd);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    HINSTANCE hc, ho, hs, hsh;
    T_INIT pInit;
    T_UNINIT pUninit;
    T_CCI pCCI;
    T_CREATE pCreate;
    T_RSM pRSM;
    T_RSV pSet;
    T_RDK pDel;
    (void)hp; (void)show;
    lg_open(hi, "R_OLE");
    me = GetCurrentTask();
    site.vt = (const void FAR *)vt_site;
    site.refs = 1;
    sink.vt = (const void FAR *)vt_sink;
    sink.refs = 1;
    hc = LoadLibrary("COMPOBJ.DLL");
    ho = LoadLibrary("OLE2.DLL");
    hs = LoadLibrary("STORAGE.DLL");
    hsh = LoadLibrary("SHELL.DLL");
    lg_yes("dlls", hc >= 32 && ho >= 32 && hs >= 32 && hsh >= 32);
    if (hc < 32 || ho < 32 || hs < 32 || hsh < 32) {
        lg_close();
        return 0;
    }
    pInit = (T_INIT)GetProcAddress(hc, "CoInitialize");
    pUninit = (T_UNINIT)GetProcAddress(hc, "CoUninitialize");
    pCCI = (T_CCI)GetProcAddress(hc, "CoCreateInstance");
    pCreate = (T_CREATE)GetProcAddress(hs, "StgCreateDocfile");
    pRSM = (T_RSM)GetProcAddress(ho, "ReleaseStgMedium");
    pSet = (T_RSV)GetProcAddress(hsh, "RegSetValue");
    pDel = (T_RDK)GetProcAddress(hsh, "RegDeleteKey");
    lg_yes("procs", pInit && pUninit && pCCI && pCreate && pRSM && pSet && pDel);
    if (pInit && pUninit && pCCI && pCreate && pRSM && pSet && pDel) {
        lg_hex("coinit", pInit((PU)0));
        pSet(1L, CK, 1L, "R_OLE Testserver", 16L);
        lg_dir(path, "R_OLESV.EXE");
        pSet(1L, CK "\\LocalServer", 1L, path, (DWORD)lstrlen(path));
        prsm = pRSM;
        if (cmd && (cmd[0] == '8' || (cmd[0] && cmd[1] == '8'))) {  /* nur Teil 8 */
            T_INIT pOI = (T_INIT)GetProcAddress(ho, "OleInitialize");
            lg_hex("oleinit", pOI ? pOI((PU)0) : 1);
            teil8();
            lg_close();
            return 0;
        }
        test(pCCI, pCreate, pRSM);
        teil2(ho, hs, pCreate);
        teil3(ho, hs, pCreate);
        teil4(ho, hs, pCreate);
        teil5(ho, hs, pCreate);
        teil9(ho, hs, pCreate);
        teil6(hi, ho, hs, pCreate);
        teil7(hi, ho, pCreate);
        teil8();
        lg_group("");
        lg_hex("regdel", pDel(1L, CK));
        pUninit();
    }
    FreeLibrary(hsh);
    FreeLibrary(hs);
    FreeLibrary(ho);
    FreeLibrary(hc);
    lg_note("ende");
    lg_close();
    return 0;
}
