/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE 2 Stufe 3: Zwischenablage (OLE2.DLL OleSetClipboard,
 * OleGetClipboard, OleFlushClipboard, OleIsCurrentClipboard,
 * OleQueryCreateFromData, OleCreateFromData).
 *
 * OleSetClipboard legt die Formate eines IDataObject als verzoegerte
 * Formate in die gewoehnliche Ablage (gui/clipbd.c, SetClipboardData(f, 0)).
 * Besitzer ist ein unsichtbares Fenster der Klasse "#OLECLIP" in der Task
 * des Aufrufers; fragt jemand ein Format ab (WM_RENDERFORMAT, laeuft in
 * der Task des Fragenden), holt es die Daten ueber den Querruf (ole_tcall)
 * in der Task des Objekts: HGLOBAL, Metadatei und GDI-Objekt wie sie sind,
 * IStorage ("Embedded Object", "Embed Source") als Verbunddatei auf einem
 * HGLOBAL (ILockBytes), IStream ebenso. Programme ohne OLE lesen damit
 * alles, was das Objekt als HGLOBAL anbietet (CF_TEXT ...).
 *
 * OleGetClipboard gibt der Task, die die Ablage gesetzt hat, ihr eigenes
 * Objekt zurueck (anderen Tasks ueber einen Stellvertreter); sonst ein
 * Objekt der GUI, das die gewoehnliche Ablage als IDataObject zeigt (Text
 * eines Win16-Programms ohne OLE, Ablage nach OleFlushClipboard).
 *
 * Herkunft: Ablauf nach Wine-20020228 dlls/ole32/clipboard.c (X11-Lizenz)
 * als Landkarte - dort mit eigenem Fenster "CLIPBRDWNDCLASS", verzoegerten
 * Formaten und einer Verbunddatei auf HGLOBAL fuer TYMED_ISTORAGE. Code
 * eigen; OleCreateFromData nach der Dokumentation des OLE-2-SDK.
 */
#include "gui.h"
#include "ole2.h"

BOOL  API OpenClipboard(HWND h);
BOOL  API CloseClipboard(void);
BOOL  API EmptyClipboard(void);
WORD  API SetClipboardData(WORD f, WORD h);
WORD  API GetClipboardData(WORD f);
BOOL  API IsClipboardFormatAvailable(WORD f);
WORD  API EnumClipboardFormats(WORD f);
HWND  API GetClipboardOwner(void);
WORD  API RegisterClipboardFormat(LPCSTR name);
HWND  API CreateWindow(LPCSTR cname, LPCSTR title, DWORD style, short x, short y,
                       short cx, short cy, HWND parent, HMENU menu, WORD hinst, LPVOID param);
BOOL  API IsWindow(HWND h);
BOOL  API GlobalUnlock(WORD h);
WORD  API CopyMetaFile(WORD mf, LPCSTR name);
WORD  API OleDuplicateData(WORD h, WORD cf, WORD fl);
struct stgm { DWORD tymed; DWORD h; PUNK rel; };
void  API ReleaseStgMedium(struct stgm FAR *m);
HRES API StgCreateDocfileOnILockBytes(PUNK lb, DWORD mode, DWORD r, void FAR * FAR *pp);
HRES API StgOpenStorageOnILockBytes(PUNK lb, PUNK pri, DWORD mode, void FAR *snb, DWORD r,
                                    void FAR * FAR *pp);
HRES API CreateStreamOnHGlobal(WORD h, BOOL del, void FAR * FAR *pp);
HRES API CreateILockBytesOnHGlobal(WORD h, BOOL del, void FAR * FAR *pp);
HRES API GetHGlobalFromStream(PUNK p, WORD FAR *h);
HRES API GetHGlobalFromILockBytes(PUNK p, WORD FAR *h);
HRES API OleLoad(PUNK stg, const GUID16 FAR *iid, PUNK site, void FAR * FAR *pv);

#define DV_E_FORMATETC        0x80040064UL
#define DV_E_TYMED            0x80040069UL
#define OLE_E_ADVISENOTSUPPORTED 0x80040003UL
#define DATA_S_SAMEFORMATETC  0x00040130UL
#define CF_BITMAP       2
#define CF_METAFILEPICT 3
#define CF_PALETTE      9
#define TYMED_HGLOBAL   1
#define TYMED_ISTREAM   4
#define TYMED_ISTORAGE  8
#define TYMED_GDI       16
#define TYMED_MFPICT    32
#define WM_RENDERFORMAT     0x0305
#define WM_RENDERALLFORMATS 0x0306
#define WM_DESTROYCLIPBOARD 0x0307
#define STGM_RWX        0x0012UL                /* READWRITE|SHARE_EXCLUSIVE */
#define STGM_CREATE     0x1000UL

struct fe { WORD cf; void FAR *ptd; DWORD asp; long li; DWORD tymed; };  /* FORMATETC, 18 Byte */
#define NFE 24

/* ---- Zustand: Objekt in der Ablage ---- */
static PUNK  cb_obj;                            /* IDataObject der Task cb_task */
static int   cb_task = -1;
static HWND  cb_wnd;                            /* Besitzer der Ablage       */
static HWND __far cb_tw[NWT];                   /* das Fenster je Task dafuer */
static int   cb_wtask = -1;                     /* Task des Fensters         */
static struct fe cb_fe[NFE];
static WORD  cb_n;

static const char __far k_cls[] = "#OLECLIP";
static const char __far s_set[] = "OLE: Ablage gesetzt, Formate ";
static const char __far s_rend[] = "OLE: Ablage liefert Format ";
static const char __far s_rendf[] = "OLE: Ablage liefert nicht, Format ";
static const char __far s_emb[] = "Embedded Object";
static const char __far s_src[] = "Embed Source";
static const char __far s_lnk[] = "Link Source";

static void mkiid(GUID16 FAR *g, WORD n)
{
    fmemset((void FAR *)g, 0, sizeof(GUID16));
    g->d1 = n;
    g->d4[0] = 0xC0;
    g->d4[7] = 0x46;
}
/* Methode k eines Objekts der Task cb_task; a = Argumente ohne this */
static DWORD tc(PUNK o, WORD k, WORD nw, WORD FAR *a)
{
    return ole_tcall(cb_task, o, k, nw, a);
}
static void tc_rel(PUNK o)
{
    if (o)
        tc(o, 2, 2, 0);
}
static void m_rel(PUNK o)
{
    WORD w[2];
    if (o)
        ole_meth(o, 2, 2, w);
}
static int ours(void)
{
    return cb_wnd && IsWindow(cb_wnd) && GetClipboardOwner() == cb_wnd;
}

/* Metadatei-Bild (METAFILEPICT) samt Metadatei kopieren */
static WORD dup_mfp(WORD h)
{
    WORD FAR *s, FAR *d;
    WORD n;
    if (!h || (s = (WORD FAR *)GlobalLock(h)) == 0)
        return 0;
    n = GlobalAlloc(0x2042, 8);
    if (n && (d = (WORD FAR *)GlobalLock(n)) != 0) {
        d[0] = s[0];
        d[1] = s[1];
        d[2] = s[2];
        d[3] = CopyMetaFile(s[3], 0);
        GlobalUnlock(n);
    }
    GlobalUnlock(h);
    return n;
}

/* ---- Liefern (WM_RENDERFORMAT) ---- */
static HRES get_data(struct fe FAR *f, struct stgm FAR *m)
{
    WORD a[4];
    m->tymed = 0; m->h = 0; m->rel = 0;
    a[0] = OFFOF(f); a[1] = SELOF(f); a[2] = OFFOF(m); a[3] = SELOF(m);
    return tc(cb_obj, 3, 6, a);
}
static HRES get_here(struct fe FAR *f, struct stgm FAR *m)
{
    WORD a[4];
    a[0] = OFFOF(f); a[1] = SELOF(f); a[2] = OFFOF(m); a[3] = SELOF(m);
    return tc(cb_obj, 4, 6, a);
}
/* HGLOBAL, Metadatei, GDI-Objekt */
static WORD r_get(struct fe FAR *f)
{
    struct stgm m;
    WORD h;
    if (get_data(f, &m))
        return 0;
    h = (WORD)m.h;
    if (m.rel) {                                /* gehoert weiter dem Objekt */
        if (f->tymed == TYMED_MFPICT)
            h = dup_mfp(h);
        else if (f->tymed == TYMED_HGLOBAL)
            h = OleDuplicateData(h, f->cf, 0x2042);
        else {                                  /* Bitmap, Palette           */
            WORD n = OleDuplicateData(h, f->cf, 0);
            if (n)
                h = n;
        }
        tc_rel(m.rel);
    }
    return h;
}
/* IStorage als Verbunddatei auf einem HGLOBAL */
static WORD r_stg(struct fe FAR *f)
{
    PUNK lb = 0, st = 0, src;
    struct stgm m;
    WORD h = 0, a[8];
    HRES r;
    if (CreateILockBytesOnHGlobal(0, 0, (void FAR * FAR *)&lb))
        return 0;
    if (StgCreateDocfileOnILockBytes(lb, STGM_CREATE | STGM_RWX, 0, (void FAR * FAR *)&st)) {
        m_rel(lb);
        return 0;
    }
    f->tymed = TYMED_ISTORAGE;
    m.tymed = TYMED_ISTORAGE; m.h = (DWORD)st; m.rel = 0;
    r = get_here(f, &m);
    if (r && (r = get_data(f, &m)) == 0) {     /* sonst: eigenes holen und  */
        src = (PUNK)m.h;                        /* hineinkopieren (CopyTo)   */
        a[0] = 0; a[1] = 0; a[2] = 0; a[3] = 0; a[4] = 0; a[5] = 0;
        a[6] = OFFOF(st); a[7] = SELOF(st);
        r = tc(src, 7, 10, a);
        if (m.rel)
            tc_rel(m.rel);
        else
            tc_rel(src);
    }
    if (!r) {
        WORD w[4];
        w[2] = 0; w[3] = 0;
        ole_meth(st, 9, 4, w);                  /* Commit */
    }
    m_rel(st);
    GetHGlobalFromILockBytes(lb, &h);
    m_rel(lb);
    if (r && h) {
        GlobalFree(h);
        h = 0;
    }
    return h;
}
/* IStream als HGLOBAL */
static WORD r_stm(struct fe FAR *f)
{
    PUNK sm = 0, src;
    struct stgm m;
    WORD h = 0, a[10];
    HRES r;
    if (CreateStreamOnHGlobal(0, 0, (void FAR * FAR *)&sm))
        return 0;
    f->tymed = TYMED_ISTREAM;
    m.tymed = TYMED_ISTREAM; m.h = (DWORD)sm; m.rel = 0;
    r = get_here(f, &m);
    if (r && (r = get_data(f, &m)) == 0) {
        src = (PUNK)m.h;
        a[0] = 0; a[1] = 0; a[2] = 0; a[3] = 0; a[4] = 0; a[5] = 0; a[6] = 0; a[7] = 0;
        tc(src, 5, 10, a);                      /* Seek(0, SET)              */
        a[0] = OFFOF(sm); a[1] = SELOF(sm);
        a[2] = 0xFFFF; a[3] = 0xFFFF; a[4] = 0; a[5] = 0;
        a[6] = 0; a[7] = 0; a[8] = 0; a[9] = 0;
        r = tc(src, 7, 12, a);                  /* CopyTo(sm, alles)         */
        if (m.rel)
            tc_rel(m.rel);
        else
            tc_rel(src);
    }
    GetHGlobalFromStream(sm, &h);
    m_rel(sm);
    if (r && h) {
        GlobalFree(h);
        h = 0;
    }
    return h;
}
static WORD render(WORD cf)
{
    struct fe f;
    WORD i, h = 0;
    DWORD ty;
    if (!cb_obj)
        return 0;
    for (i = 0; i < cb_n && cb_fe[i].cf != cf; i++)
        ;
    if (i == cb_n)
        return 0;
    fmemcpy((void FAR *)&f, (void FAR *)&cb_fe[i], sizeof(f));
    f.ptd = 0;
    ty = f.tymed;
    if (cf == CF_METAFILEPICT && (ty & TYMED_MFPICT))
        f.tymed = TYMED_MFPICT;
    else if ((cf == CF_BITMAP || cf == CF_PALETTE) && (ty & TYMED_GDI))
        f.tymed = TYMED_GDI;
    else if (ty & TYMED_HGLOBAL)
        f.tymed = TYMED_HGLOBAL;
    else if (ty & (TYMED_MFPICT | TYMED_GDI))
        f.tymed = ty & TYMED_MFPICT ? TYMED_MFPICT : TYMED_GDI;
    else
        f.tymed = 0;
    if (f.tymed)
        h = r_get((struct fe FAR *)&f);
    else if (ty & TYMED_ISTORAGE)
        h = r_stg((struct fe FAR *)&f);
    else if (ty & TYMED_ISTREAM)
        h = r_stm((struct fe FAR *)&f);
    if (h) {
        SetClipboardData(cf, h);
        glogfn(s_rend, cf);
    } else
        glogfn(s_rendf, cf);
    return h;
}
static void render_all(void)
{
    WORD i;
    for (i = 0; i < cb_n && cb_obj; i++)
        render(cb_fe[i].cf);
}
static void drop_obj(void)
{
    PUNK o = cb_obj;
    cb_obj = 0;
    cb_n = 0;
    tc_rel(o);
}

LONG WPROC ole_clip_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (h == cb_wnd)
        switch (m) {
        case WM_RENDERFORMAT:
            render(wp);
            return 0;
        case WM_RENDERALLFORMATS:
            render_all();
            return 0;
        case WM_DESTROYCLIPBOARD:
            drop_obj();
            return 0;
        }
    return DefWindowProc(h, m, wp, lp);
}

/* Task endet (ole2.c ole_task_end, vor dem Abbau ihrer Fenster): ihr
   Objekt ist weg, die Ablage bleibt leer bis auf Geliefertes */
void ole_clip_task_end(int t)
{
    if (t >= 0 && t < NWT)
        cb_tw[t] = 0;
    if (cb_task == t) {
        cb_obj = 0;
        cb_n = 0;
        cb_task = -1;
    }
    if (cb_wtask == t) {
        cb_wnd = 0;
        cb_wtask = -1;
    }
}

/* Formate des Objekts in cb_fe (Task des Aufrufers) */
static HRES enum_fe(PUNK d)
{
    PUNK en = 0;
    struct fe f;
    DWORD got;
    WORD w[8], i;
    HRES r;
    cb_n = 0;
    w[2] = 1; w[3] = 0;                         /* DATADIR_GET */
    w[4] = OFFOF(&en); w[5] = SELOF(&en);
    if ((r = ole_meth(d, 8, 6, w)) != 0 || !en)
        return r ? r : E_FAIL;
    for (;;) {
        got = 0;
        w[2] = 1; w[3] = 0;
        w[4] = OFFOF(&f); w[5] = SELOF(&f);
        w[6] = OFFOF(&got); w[7] = SELOF(&got);
        if (ole_meth(en, 3, 8, w) != S_OK || got != 1)
            break;
        if (f.ptd)
            ole_mfree(f.ptd);
        f.ptd = 0;
        for (i = 0; i < cb_n && cb_fe[i].cf != f.cf; i++)
            ;
        if (i < cb_n)
            cb_fe[i].tymed |= f.tymed;
        else if (cb_n < NFE)
            fmemcpy((void FAR *)&cb_fe[cb_n++], (void FAR *)&f, sizeof(f));
    }
    m_rel(en);
    return S_OK;
}

HRES API OleSetClipboard(PUNK d)
{
    WORD i, w[2];
    HWND n;
    HRES r;
    if (!d) {                                   /* leeren, wenn unser        */
        if (ours() && OpenClipboard(cb_wnd)) {
            EmptyClipboard();
            CloseClipboard();
        }
        return S_OK;
    }
    if (cur_task < 0)
        return CLIPBRD_E_CANT_OPEN;
    n = cb_tw[cur_task];
    if (!n || !IsWindow(n)) {
        n = CreateWindow(k_cls, "", 0x80000000UL, 0, 0, 0, 0, 0, 0, 0, 0);
        if (!n)
            return CLIPBRD_E_CANT_OPEN;
        cb_tw[cur_task] = n;
    }
    if (!OpenClipboard(n))                      /* das alte Objekt bleibt dann */
        return CLIPBRD_E_CANT_OPEN;
    EmptyClipboard();                           /* altes Objekt: WM_DESTROYCLIPBOARD */
    cb_wnd = n;
    cb_wtask = cur_task;
    if (cb_obj)
        drop_obj();
    ole_meth(d, 1, 2, w);
    cb_obj = d;
    cb_task = cur_task;
    r = enum_fe(d);
    if (r) {
        CloseClipboard();
        drop_obj();
        return r;
    }
    for (i = 0; i < cb_n; i++)
        SetClipboardData(cb_fe[i].cf, 0);
    CloseClipboard();
    glogfn(s_set, cb_n);
    return S_OK;
}

HRES API OleFlushClipboard(void)
{
    if (!cb_obj || !ours())
        return S_OK;
    if (!OpenClipboard(cb_wnd))
        return CLIPBRD_E_CANT_OPEN;
    render_all();
    CloseClipboard();
    drop_obj();
    return S_OK;
}

HRES API OleIsCurrentClipboard(PUNK d)
{
    return d && d == cb_obj && ours() ? S_OK : S_FALSE;
}

/* ---- die gewoehnliche Ablage als IDataObject ---- */
struct cd { const void __far *vt; WORD refs; };
typedef struct cd FAR *CD;
struct ef { const void __far *vt; WORD refs, pos, n; struct fe a[NFE]; };
typedef struct ef FAR *EF;
static const void __far *cd_vtp(void);
static const void __far *ef_vtp(void);

static DWORD guess_tymed(WORD cf)
{
    if (cf == CF_BITMAP || cf == CF_PALETTE)
        return TYMED_GDI;
    if (cf == CF_METAFILEPICT)
        return TYMED_MFPICT;
    if (cf == RegisterClipboardFormat(s_emb) || cf == RegisterClipboardFormat(s_src))
        return TYMED_ISTORAGE;
    if (cf == RegisterClipboardFormat(s_lnk))
        return TYMED_ISTREAM;
    return TYMED_HGLOBAL;
}
/* Daten eines Formats aus der Ablage (Griff gehoert der Ablage) */
static WORD clip_get(WORD cf)
{
    BOOL op;
    WORD h;
    if (!IsClipboardFormatAvailable(cf))
        return 0;
    op = OpenClipboard(0);
    h = GetClipboardData(cf);
    if (op)
        CloseClipboard();
    return h;
}
/* Verbunddatei aus einer Kopie des Ablageblocks oeffnen */
static HRES clip_stg(WORD cf, PUNK FAR *pst)
{
    PUNK lb = 0;
    WORD h = clip_get(cf), d;
    HRES r;
    *pst = 0;
    if (!h || (d = OleDuplicateData(h, cf, 0x0042)) == 0)
        return DV_E_FORMATETC;
    if ((r = CreateILockBytesOnHGlobal(d, 1, (void FAR * FAR *)&lb)) != 0) {
        GlobalFree(d);
        return r;
    }
    r = StgOpenStorageOnILockBytes(lb, 0, STGM_RWX, 0, 0, (void FAR * FAR *)pst);
    m_rel(lb);
    return r;
}

static HRES APIC cd_qi(CD t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (ole_isiid(r, 0) || ole_isiid(r, 0x10E)) {
        t->refs++;
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static DWORD APIC cd_add(CD t) { return ++t->refs; }
static DWORD APIC cd_rel(CD t)
{
    if (--t->refs)
        return t->refs;
    ole_mfree(t);
    return 0;
}
static HRES APIC cd_getdata(CD t, struct fe FAR *f, struct stgm FAR *m)
{
    WORD h, cf = f->cf;
    PUNK p = 0;
    m->tymed = 0; m->h = 0; m->rel = 0;
    if (!IsClipboardFormatAvailable(cf))
        return DV_E_FORMATETC;
    if ((f->tymed & TYMED_HGLOBAL) && guess_tymed(cf) == TYMED_HGLOBAL) {
        h = clip_get(cf);
        if (!h || (h = OleDuplicateData(h, cf, 0x2042)) == 0)
            return DV_E_FORMATETC;
        m->tymed = TYMED_HGLOBAL;
        m->h = h;
        return S_OK;
    }
    if (f->tymed & (TYMED_MFPICT | TYMED_GDI)) {  /* Griff der Ablage: wir  */
        DWORD ty = guess_tymed(cf);             /* halten ihn ueber rel      */
        if (!(f->tymed & ty) || (h = clip_get(cf)) == 0)
            return DV_E_TYMED;
        m->tymed = ty;
        m->h = h;
        m->rel = t;
        t->refs++;
        return S_OK;
    }
    if (f->tymed & TYMED_ISTORAGE) {
        HRES r = clip_stg(cf, &p);
        if (r)
            return r;
        m->tymed = TYMED_ISTORAGE;
        m->h = (DWORD)p;
        return S_OK;
    }
    if (f->tymed & TYMED_ISTREAM) {
        h = clip_get(cf);
        if (!h || (h = OleDuplicateData(h, cf, 0x0042)) == 0)
            return DV_E_FORMATETC;
        if (CreateStreamOnHGlobal(h, 1, (void FAR * FAR *)&p)) {
            GlobalFree(h);
            return E_OUTOFMEMORY;
        }
        m->tymed = TYMED_ISTREAM;
        m->h = (DWORD)p;
        return S_OK;
    }
    return DV_E_TYMED;
}
static HRES APIC cd_gethere(CD t, struct fe FAR *f, struct stgm FAR *m)
{
    PUNK p = 0;
    WORD w[10];
    HRES r;
    (void)t;
    if (m->tymed != TYMED_ISTORAGE || !(f->tymed & TYMED_ISTORAGE) || !m->h)
        return DV_E_TYMED;
    if ((r = clip_stg(f->cf, &p)) != 0)
        return r;
    w[2] = 0; w[3] = 0; w[4] = 0; w[5] = 0; w[6] = 0; w[7] = 0;
    w[8] = OFFOF(m->h); w[9] = SELOF(m->h);
    r = ole_meth(p, 7, 10, w);                  /* CopyTo */
    m_rel(p);
    return r;
}
static HRES APIC cd_query(CD t, struct fe FAR *f)
{
    (void)t;
    if (!f || !IsClipboardFormatAvailable(f->cf))
        return DV_E_FORMATETC;
    return f->tymed & guess_tymed(f->cf) ? S_OK : DV_E_TYMED;
}
static HRES APIC cd_canon(CD t, struct fe FAR *a, struct fe FAR *b)
{
    (void)t;
    fmemcpy((void FAR *)b, (void FAR *)a, sizeof(struct fe));
    b->ptd = 0;
    return DATA_S_SAMEFORMATETC;
}
static HRES APIC cd_setdata(CD t, struct fe FAR *f, void FAR *m, BOOL rel)
{
    (void)t; (void)f; (void)m; (void)rel;
    return E_NOTIMPL;
}
static HRES APIC cd_enum(CD t, DWORD dir, PUNK FAR *pp)
{
    EF e;
    WORD cf = 0;
    BOOL op;
    (void)t;
    *pp = 0;
    if (dir != 1)
        return E_NOTIMPL;
    if ((e = (EF)ole_malloc(sizeof(struct ef))) == 0)
        return E_OUTOFMEMORY;
    e->vt = ef_vtp();
    e->refs = 1;
    e->pos = 0;
    e->n = 0;
    op = OpenClipboard(0);
    while ((cf = EnumClipboardFormats(cf)) != 0 && e->n < NFE) {
        struct fe FAR *f = &e->a[e->n++];
        f->cf = cf;
        f->ptd = 0;
        f->asp = 1;                             /* DVASPECT_CONTENT */
        f->li = -1;
        f->tymed = guess_tymed(cf);
    }
    if (op)
        CloseClipboard();
    *pp = (PUNK)e;
    return S_OK;
}
static HRES APIC cd_dadv(CD t, void FAR *f, DWORD a, PUNK s, DWORD FAR *c)
{
    (void)t; (void)f; (void)a; (void)s; (void)c;
    return OLE_E_ADVISENOTSUPPORTED;
}
static HRES APIC cd_dunadv(CD t, DWORD c) { (void)t; (void)c; return OLE_E_ADVISENOTSUPPORTED; }
static HRES APIC cd_enumadv(CD t, PUNK FAR *pp) { (void)t; *pp = 0; return OLE_E_ADVISENOTSUPPORTED; }

static HRES APIC ef_qi(EF t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (ole_isiid(r, 0) || ole_isiid(r, 0x103)) {
        t->refs++;
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static DWORD APIC ef_add(EF t) { return ++t->refs; }
static DWORD APIC ef_rel(EF t)
{
    if (--t->refs)
        return t->refs;
    ole_mfree(t);
    return 0;
}
static HRES APIC ef_next(EF t, DWORD n, struct fe FAR *a, DWORD FAR *got)
{
    DWORD k = 0;
    while (k < n && t->pos < t->n) {
        fmemcpy((void FAR *)&a[(WORD)k], (void FAR *)&t->a[t->pos++], sizeof(struct fe));
        k++;
    }
    if (got)
        *got = k;
    return k == n ? S_OK : S_FALSE;
}
static HRES APIC ef_skip(EF t, DWORD n)
{
    while (n && t->pos < t->n) {
        t->pos++;
        n--;
    }
    return n ? S_FALSE : S_OK;
}
static HRES APIC ef_reset(EF t) { t->pos = 0; return S_OK; }
static HRES APIC ef_clone(EF t, PUNK FAR *pp)
{
    EF e = (EF)ole_malloc(sizeof(struct ef));
    *pp = 0;
    if (!e)
        return E_OUTOFMEMORY;
    fmemcpy((void FAR *)e, (void FAR *)t, sizeof(struct ef));
    e->refs = 1;
    *pp = (PUNK)e;
    return S_OK;
}

#define FP(f) ((void (__far *)())(f))
static void (__far * const __far vt_cd[])() = {
    FP(cd_qi), FP(cd_add), FP(cd_rel), FP(cd_getdata), FP(cd_gethere), FP(cd_query),
    FP(cd_canon), FP(cd_setdata), FP(cd_enum), FP(cd_dadv), FP(cd_dunadv), FP(cd_enumadv)
};
static void (__far * const __far vt_ef[])() = {
    FP(ef_qi), FP(ef_add), FP(ef_rel), FP(ef_next), FP(ef_skip), FP(ef_reset), FP(ef_clone)
};
static const void __far *cd_vtp(void) { return (const void __far *)vt_cd; }
static const void __far *ef_vtp(void) { return (const void __far *)vt_ef; }

HRES API OleGetClipboard(void FAR * FAR *pv)
{
    CD c;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (cb_obj && ours()) {                     /* Objekt in der Ablage      */
        GUID16 g;
        tc(cb_obj, 1, 2, 0);                    /* AddRef in seiner Task     */
        if (cb_task == cur_task) {
            *pv = cb_obj;
            return S_OK;
        }
        mkiid((GUID16 FAR *)&g, 0x10E);
        *pv = ole_xwrap(cb_obj, cb_task, (GUID16 FAR *)&g);
        return *pv ? S_OK : E_OUTOFMEMORY;
    }
    if ((c = (CD)ole_malloc(sizeof(struct cd))) == 0)
        return E_OUTOFMEMORY;
    c->vt = cd_vtp();
    c->refs = 1;
    *pv = c;
    return S_OK;
}

/* ---- Einfuegen eines Objekts ---- */
/* Format mit eingebettetem Objekt (IStorage): "Embed Source" vor
   "Embedded Object"; 0 = keins */
static WORD emb_cf(PUNK d)
{
    struct fe f;
    WORD w[4], k;
    for (k = 0; k < 2; k++) {
        f.cf = RegisterClipboardFormat(k ? s_emb : s_src);
        f.ptd = 0;
        f.asp = 1;
        f.li = -1;
        f.tymed = TYMED_ISTORAGE;
        w[2] = OFFOF(&f); w[3] = SELOF(&f);
        if (ole_meth(d, 5, 4, w) == S_OK)
            return f.cf;
    }
    return 0;
}

/* einbettbar? sonst wenigstens ein Bild fuer ein statisches Objekt */
WORD ole_statcf(PUNK dob, WORD want);           /* oledh.c                 */
void ole_pic_from(PUNK o, PUNK dob);
HRES API OleQueryCreateFromData(PUNK d)
{
    if (!d)
        return S_FALSE;
    return emb_cf(d) ? S_OK : ole_statcf(d, 0) ? 0x00040001UL : S_FALSE;  /* OLE_S_STATIC */
}

/* Objekt aus der Ablage (oder beim Ziehen) in den Speicher des Containers
   kopieren und laden; das Bild nimmt der Handler aus dem mitgebrachten
   Bildstrom, sonst aus der Metadatei daneben (ein Server legt seinen
   Speicher ohne Bildstrom ab, z. B. der Objekt-Manager) */
HRES API OleCreateFromData(PUNK d, const GUID16 FAR *iid, DWORD render, void FAR *fe, PUNK cs,
                           PUNK st, void FAR * FAR *pv)
{
    struct fe f;
    struct stgm m;
    WORD w[10];
    HRES r;
    (void)fe;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (!d || !st)
        return E_INVALIDARG;
    if ((f.cf = emb_cf(d)) == 0)
        return DV_E_FORMATETC;
    f.ptd = 0; f.asp = 1; f.li = -1; f.tymed = TYMED_ISTORAGE;
    m.tymed = TYMED_ISTORAGE; m.h = (DWORD)st; m.rel = 0;
    w[2] = OFFOF(&f); w[3] = SELOF(&f); w[4] = OFFOF(&m); w[5] = SELOF(&m);
    r = ole_meth(d, 4, 6, w);                   /* GetDataHere */
    if (r) {
        w[4] = OFFOF(&m); w[5] = SELOF(&m);
        if ((r = ole_meth(d, 3, 6, w)) != 0)    /* GetData + CopyTo */
            return r;
        if (m.tymed != TYMED_ISTORAGE || !m.h) {
            ReleaseStgMedium((struct stgm FAR *)&m);
            return DV_E_TYMED;
        }
        w[2] = 0; w[3] = 0; w[4] = 0; w[5] = 0; w[6] = 0; w[7] = 0;
        w[8] = OFFOF(st); w[9] = SELOF(st);
        r = ole_meth((PUNK)m.h, 7, 10, w);
        ReleaseStgMedium((struct stgm FAR *)&m);
        if (r)
            return r;
    }
    if ((r = OleLoad(st, iid, cs, pv)) == S_OK && (render == 1 || render == 2))
        ole_pic_from((PUNK)*pv, d);
    return r;
}

/* ---- Ziehen und Ablegen (RegisterDragDrop, RevokeDragDrop, DoDragDrop) ----
   Ziele stehen je Fenster in einer Tabelle fuer alle Tasks. DoDragDrop
   laeuft in der Task der Quelle: ein unsichtbares Fenster ("#OLECLIP",
   nicht cb_wnd) haelt die Maus (SetCapture), je Nachricht fragt die
   Schleife IDropSource::QueryContinueDrag und GiveFeedback und ruft das
   Ziel unter der Maus (DragEnter/DragOver/DragLeave/Drop). Ziele anderer
   Tasks ruft sie ueber einen Stellvertreter des Querrufs (IDropTarget,
   das IDataObject reist als Stellvertreter mit). Ablauf nach
   Wine-20020228 dlls/ole32/ole2.c (OLEDD_*, X11-Lizenz) als Landkarte. */
BOOL  API GetMessage(MSG FAR *m, HWND h, WORD lo, WORD hi);
BOOL  API TranslateMessage(const MSG FAR *m);
HWND  API SetCapture(HWND h);
void  API ReleaseCapture(void);
short API GetKeyState(short vk);
void  API GetCursorPos(POINT FAR *p);
HWND  API WindowFromPoint(POINT p);
WORD  API SetCursor(WORD c);
WORD  API LoadCursor(WORD hinst, LPCSTR id);

#define DRAGDROP_S_DROP          0x00040100UL
#define DRAGDROP_S_CANCEL2       0x00040101UL
#define DRAGDROP_S_USEDEFCURSORS 0x00040102UL
#define DRAGDROP_E_NOTREGISTERED 0x80040100UL
#define DRAGDROP_E_ALREADYREG    0x80040101UL
#define DRAGDROP_E_INVALIDHWND   0x80040102UL
#define IID_IDROPTARGET 0x122
#define NDT 32

static struct { HWND h; PUNK t; int task; } dt[NDT];
static const char __far s_drop[] = "OLE: Ablegen, Wirkung ";

static short dt_find(HWND h)
{
    short i;
    for (i = 0; i < NDT; i++)
        if (dt[i].t && dt[i].h == h)
            return i;
    return -1;
}
HRES API RegisterDragDrop(HWND h, PUNK t)
{
    short i;
    WORD w[2];
    if (!h || !IsWindow(h))
        return DRAGDROP_E_INVALIDHWND;
    if (!t)
        return E_INVALIDARG;
    if (dt_find(h) >= 0)
        return DRAGDROP_E_ALREADYREG;
    for (i = 0; i < NDT && dt[i].t; i++)
        ;
    if (i == NDT)
        return E_OUTOFMEMORY;
    ole_meth(t, 1, 2, w);
    dt[i].h = h;
    dt[i].t = t;
    dt[i].task = cur_task;
    return S_OK;
}
HRES API RevokeDragDrop(HWND h)
{
    short i = dt_find(h);
    PUNK t;
    if (i < 0)
        return DRAGDROP_E_NOTREGISTERED;
    t = dt[i].t;
    dt[i].t = 0;
    ole_tcall(dt[i].task, t, 2, 2, 0);
    return S_OK;
}
void ole_drag_task_end(int t)
{
    short i;
    for (i = 0; i < NDT; i++)
        if (dt[i].t && dt[i].task == t)
            dt[i].t = 0;
}

/* Ziel unter dem Punkt: Fenster und seine Eltern; -1 = keins */
static short dt_at(POINT p)
{
    HWND h = WindowFromPoint(p);
    short i;
    while (h) {
        if ((i = dt_find(h)) >= 0 && IsWindow(h))
            return i;
        h = GetParent(h);
    }
    return -1;
}
/* Zeiger auf das Ziel fuer diese Task (eigene Referenz, ggf. Stellvertreter) */
static PUNK dt_ptr(short i)
{
    GUID16 g;
    ole_tcall(dt[i].task, dt[i].t, 1, 2, 0);
    if (dt[i].task == cur_task)
        return dt[i].t;
    mkiid((GUID16 FAR *)&g, IID_IDROPTARGET);
    return ole_xwrap(dt[i].t, dt[i].task, (GUID16 FAR *)&g);
}
static DWORD keys(void)
{
    DWORD k = 0;
    if (GetKeyState(1) < 0) k |= 1;             /* MK_LBUTTON */
    if (GetKeyState(2) < 0) k |= 2;             /* MK_RBUTTON */
    if (GetKeyState(0x10) < 0) k |= 4;          /* MK_SHIFT   */
    if (GetKeyState(0x11) < 0) k |= 8;          /* MK_CONTROL */
    if (GetKeyState(4) < 0) k |= 0x10;          /* MK_MBUTTON */
    return k;
}
/* DragEnter (3) bzw. Drop (6): Daten, Tasten, Punkt, Wirkung */
static HRES dt_call4(PUNK t, WORD k, PUNK d, DWORD ks, POINT p, DWORD FAR *eff)
{
    WORD w[12];
    w[2] = OFFOF(d); w[3] = SELOF(d);
    w[4] = LOWORD(ks); w[5] = HIWORD(ks);
    w[6] = p.x; w[7] = p.x < 0 ? 0xFFFF : 0;
    w[8] = p.y; w[9] = p.y < 0 ? 0xFFFF : 0;
    w[10] = OFFOF(eff); w[11] = SELOF(eff);
    return ole_meth(t, k, 12, w);
}
static HRES dt_over(PUNK t, DWORD ks, POINT p, DWORD FAR *eff)
{
    WORD w[10];
    w[2] = LOWORD(ks); w[3] = HIWORD(ks);
    w[4] = p.x; w[5] = p.x < 0 ? 0xFFFF : 0;
    w[6] = p.y; w[7] = p.y < 0 ? 0xFFFF : 0;
    w[8] = OFFOF(eff); w[9] = SELOF(eff);
    return ole_meth(t, 4, 10, w);
}
static void dt_leave(PUNK FAR *pt)
{
    WORD w[2];
    if (*pt) {
        ole_meth(*pt, 5, 2, w);                 /* DragLeave */
        m_rel(*pt);
        *pt = 0;
    }
}

HRES API DoDragDrop(PUNK d, PUNK src, DWORD ok, DWORD FAR *peff)
{
    HWND tw, oldcap;
    PUNK cur = 0;
    short ci = -1, i;
    DWORD eff = 0, ks;
    POINT p;
    MSG m;
    WORD w[6];
    HRES r = S_OK;
    if (peff)
        *peff = 0;
    if (!d || !src || !peff)
        return E_INVALIDARG;
    tw = CreateWindow(k_cls, "", 0x80000000UL, 0, 0, 0, 0, 0, 0, 0, 0);
    if (!tw)
        return E_OUTOFMEMORY;
    oldcap = SetCapture(tw);
    for (;;) {
        ks = keys();
        w[2] = GetKeyState(0x1B) < 0;           /* Esc */
        w[3] = LOWORD(ks); w[4] = HIWORD(ks);
        r = ole_meth(src, 3, 5, w);             /* QueryContinueDrag */
        if (r == DRAGDROP_S_DROP || r == DRAGDROP_S_CANCEL2 || (r & 0x80000000UL))
            break;
        GetCursorPos(&p);
        i = dt_at(p);
        if (i != ci) {                          /* anderes Ziel          */
            dt_leave(&cur);
            ci = i;
            eff = 0;
            if (i >= 0 && (cur = dt_ptr(i)) != 0) {
                eff = ok;
                if (dt_call4(cur, 3, d, ks, p, &eff))
                    eff = 0;
            }
        } else if (cur) {
            eff = ok;
            if (dt_over(cur, ks, p, &eff))
                eff = 0;
        }
        eff &= ok | 0x80000000UL;               /* SCROLL bleibt         */
        w[2] = LOWORD(eff); w[3] = HIWORD(eff);
        if (ole_meth(src, 4, 4, w) == DRAGDROP_S_USEDEFCURSORS) {
            WORD c = LoadCursor(0, (LPCSTR)MKFP(0, (eff & 7) ? 32512 : 32648));
            SetCursor(c ? c : LoadCursor(0, (LPCSTR)MKFP(0, 32512)));
        }
        if (!GetMessage(&m, 0, 0, 0)) {         /* WM_QUIT: weiterreichen */
            PostQuitMessage((short)m.wParam);
            r = DRAGDROP_S_CANCEL2;
            break;
        }
        /* Tasten und Maus sind nur Anlass zum Fragen; WM_COMMAND, WM_TIMER,
           WM_*SCROLL dazwischen (0111h bis 0115h) bekommt ihr Fenster */
        if (!((m.message >= 0x0100 && m.message <= 0x0109) ||
              (m.message >= 0x0200 && m.message <= 0x020F))) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
    }
    if (r == DRAGDROP_S_DROP && cur && (eff & 7)) {
        GetCursorPos(&p);
        eff = ok;
        if (dt_call4(cur, 6, d, keys(), p, &eff))
            eff = 0;
        m_rel(cur);
        cur = 0;
        *peff = eff & ok;
        glogfn(s_drop, (WORD)*peff);
    } else {
        dt_leave(&cur);
        if (r == DRAGDROP_S_DROP)
            *peff = 0;
        else if (!(r & 0x80000000UL))
            r = DRAGDROP_S_CANCEL2;
    }
    ReleaseCapture();
    if (oldcap && IsWindow(oldcap))
        SetCapture(oldcap);
    DestroyWindow(tw);
    return r;
}
