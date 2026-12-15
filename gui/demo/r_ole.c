/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Test R_OLE.EXE: OLE-2-Container gegen den Testserver
 * R_OLESV.EXE (docs/WIN16-TEST.md). Prueft den Querruf zwischen zwei
 * Win16-Tasks: CoCreateInstance startet den Server (LocalServer,
 * /Embedding), alle Methoden laufen in dessen Task; waehrend DoVerb ruft
 * der Server die Client-Site hier (SaveObject -> IPersistStorage::Save
 * wieder drueben), CF_TEXT und der Strom "Daten" tragen die Task des
 * Servers. Protokoll R_OLE.LOG (Server: R_OLESV.LOG).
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

static DWORD METH st_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    if (is_iid(r, 0) || is_iid(r, 0x118)) {
        *pv = t;
        site.refs++;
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
    (void)hp; (void)cmd; (void)show;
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
        test(pCCI, pCreate, pRSM);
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
