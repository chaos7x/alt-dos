/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE 2 Stufe 4: Moniker, Bindekontext und Tabelle der
 * laufenden Objekte (OLE2.DLL CreateFileMoniker, CreateItemMoniker,
 * CreateAntiMoniker, CreatePointerMoniker, CreateGenericComposite,
 * CreateBindCtx, GetRunningObjectTable, MkParseDisplayName, BindMoniker,
 * MonikerRelativePathTo, MonikerCommonPrefixWith, OleSaveToStream,
 * OleLoadFromStream).
 *
 * Ein Moniker benennt ein Objekt: Datei ("C:\TEXT\BRIEF.DOC"), Element in
 * einem Container ("!Tabelle1") oder eine Folge davon (zusammengesetzt,
 * "C:\X.XLS!Tabelle1!Z1S1:Z3S2"). Binden sucht zuerst in der Tabelle der
 * laufenden Objekte (ROT, eine fuer alle Tasks - Objekte anderer Tasks
 * kommen ueber den Querruf, gui/olerpc.c), sonst startet der Dateimoniker
 * den Server der Klasse der Datei (GetClassFile, CoCreateInstance,
 * IPersistFile::Load), der Elementmoniker fragt den Container links von
 * ihm (IOleItemContainer::GetObject).
 *
 * Alle Moniker sind Objekte der GUI (laufen in jeder Task). Gespeichert
 * wird wie bei OLE 2 (CLSID {00000303..}/{00000304..}/{00000309..} und die
 * Daten, Dateimoniker im Format der offenen Spezifikation [MS-OLEDS]
 * 2.3.? "FileMoniker": cAnti, ANSI-Pfad, FFFFh, DEADh, 20 Byte Rest).
 *
 * MkParseDisplayName wie OLE 2: vorn ein Dateiname (oder "@ProgID"), den
 * Rest zerlegen die Objekte selbst - jeder Moniker fragt das Objekt, das er
 * benennt, nach IParseDisplayName (Datei: laufendes Objekt aus der ROT,
 * Klassenobjekt oder die geladene Datei; Element: der Container links).
 * Kennt das Objekt die Schnittstelle nicht, gilt wie bisher: je '!' ein
 * Element. IEnumMoniker: Teile eines zusammengesetzten Monikers und die
 * Eintraege der ROT.
 *
 * Herkunft: Aufbau nach Wine-20020228 dlls/ole32/filemoniker.c,
 * itemmoniker.c, compositemoniker.c, antimoniker.c, bindctx.c und
 * moniker.c (ROT; X11-Lizenz) als Landkarte, Code eigen.
 */
#include "gui.h"
#include "ole2.h"

HRES API GetClassFile(LPCSTR fn, GUID16 FAR *c);
HRES API StgOpenStorage(LPCSTR fn, PUNK pri, DWORD mode, void FAR *snb, DWORD r, void FAR * FAR *pp);
HRES API ReadClassStm(PUNK st, GUID16 FAR *c);
HRES API WriteClassStm(PUNK st, const GUID16 FAR *c);
HRES API StgIsStorageFile(LPCSTR fn);
HRES API CoGetClassObject(const GUID16 FAR *id, DWORD ctx, void FAR *r, const GUID16 FAR *iid,
                          void FAR * FAR *pv);

#define MK_E_UNAVAILABLE      0x800401E3UL
#define MK_E_SYNTAX           0x800401E4UL
#define MK_E_NOOBJECT         0x800401E5UL
#define MK_E_NEEDGENERIC      0x800401E2UL
#define MK_E_NOTBINDABLE      0x800401E8UL
#define MK_E_NOTBOUND         0x800401E9UL
#define MK_E_CANTOPENFILE     0x800401EAUL
#define MK_E_NOINVERSE        0x800401ECUL
#define MK_E_NOPREFIX         0x800401EEUL
#define MK_S_REDUCED_TO_SELF  0x000401E2UL
#define MK_S_ME               0x000401E4UL
#define MK_S_HIM              0x000401E5UL
#define MK_S_US               0x000401E6UL
#define MK_S_MONIKERALREADYREGISTERED 0x000401E7UL
#define STG_E_READFAULT2      0x8003001EUL

#define IID_IBINDCTX     0x000E
#define IID_IMONIKER     0x000F
#define IID_IROT         0x0010
#define IID_IPERSISTSTM  0x0109
#define IID_IPERSISTFILE 0x010B
#define IID_IPERSIST     0x010C
#define IID_IOLEITEMCONT 0x011C
#define IID_IPARSEDN     0x011A
#define IID_IENUMMONIKER 0x0102

#define K_FILE  2                               /* MKSYS_* */
#define K_COMP  1
#define K_ANTI  3
#define K_ITEM  4
#define K_PTR   5
#define NPATH   260
#define NITEM   128
#define NCOMP   ((NPATH + NITEM) / 4)           /* Teile: statt der Namen  */

struct mk {
    const void __far *vt;
    WORD  refs;
    WORD  kind;
    WORD  n;                                    /* Anti: Zahl; zusammengesetzt: Teile */
    PUNK  ptr;                                  /* Zeigermoniker            */
    union {
        PUNK comp[NCOMP];
        struct {
            char a[NPATH];                      /* Pfad bzw. Trennzeichen   */
            char b[NITEM];                      /* Element                  */
        };
    };
};
typedef struct mk FAR *MK;
static const void __far *mk_vtp(void);
#define IS_MK(o) ((o) && *(const void __far * FAR *)(o) == mk_vtp())

static const char __far s_bind[] = "OLE: Moniker binden ";
static const char __far s_bindf[] = "OLE: Moniker nicht gebunden, Fehler ";

static void mkiid(GUID16 FAR *g, WORD n)
{
    fmemset((void FAR *)g, 0, sizeof(GUID16));
    g->d1 = n;
    g->d4[0] = 0xC0;
    g->d4[7] = 0x46;
}
static void m_add(PUNK o)
{
    WORD w[2];
    if (o)
        ole_meth(o, 1, 2, w);
}
static void m_rel(PUNK o)
{
    WORD w[2];
    if (o)
        ole_meth(o, 2, 2, w);
}
static char up1(char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static char FAR *sdup(LPCSTR s)
{
    WORD n = fstrlen(s) + 1;
    char FAR *d = (char FAR *)ole_malloc(n);
    if (d)
        fmemcpy(d, s, n);
    return d;
}
/* Anzeigename eines (beliebigen) Monikers; 0 = keiner. Freigeben mit ole_mfree */
static char FAR *dname(PUNK m, PUNK bc)
{
    char FAR *s = 0;
    WORD w[8];
    w[2] = OFFOF(bc); w[3] = SELOF(bc);
    w[4] = 0; w[5] = 0;
    w[6] = OFFOF(&s); w[7] = SELOF(&s);
    if (ole_meth(m, 20, 8, w))
        return 0;
    return s;
}
static WORD mksys(PUNK m)
{
    DWORD k = 0;
    WORD w[4];
    w[2] = OFFOF(&k); w[3] = SELOF(&k);
    if (ole_meth(m, 22, 4, w))
        return 0;
    return (WORD)k;
}

/* ---- Bindekontext ---- */
#define NBOUND 16
#define NPARAM 8
struct bc {
    const void __far *vt;
    WORD  refs;
    DWORD opt[4];                               /* BIND_OPTS               */
    PUNK  bound[NBOUND];
    WORD  nb;
    char FAR *pkey[NPARAM];
    PUNK  pval[NPARAM];
};
typedef struct bc FAR *BC;
static const void __far *bc_vtp(void);

static HRES APIC bc_qi(BC t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (ole_isiid(r, 0) || ole_isiid(r, IID_IBINDCTX)) {
        t->refs++;
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static DWORD APIC bc_add(BC t) { return ++t->refs; }
static HRES APIC bc_relall(BC t)
{
    WORD i;
    for (i = 0; i < t->nb; i++)
        m_rel(t->bound[i]);
    t->nb = 0;
    return S_OK;
}
static DWORD APIC bc_rel(BC t)
{
    WORD i;
    if (--t->refs)
        return t->refs;
    bc_relall(t);
    for (i = 0; i < NPARAM; i++)
        if (t->pkey[i]) {
            ole_mfree(t->pkey[i]);
            m_rel(t->pval[i]);
        }
    ole_mfree(t);
    return 0;
}
static HRES APIC bc_regbound(BC t, PUNK o)
{
    if (!o)
        return E_INVALIDARG;
    if (t->nb == NBOUND)
        return E_OUTOFMEMORY;
    m_add(o);
    t->bound[t->nb++] = o;
    return S_OK;
}
static HRES APIC bc_revbound(BC t, PUNK o)
{
    WORD i;
    for (i = 0; i < t->nb; i++)
        if (t->bound[i] == o) {
            fmemmove(&t->bound[i], &t->bound[i + 1], (t->nb - i - 1) * sizeof(PUNK));
            t->nb--;
            m_rel(o);
            return S_OK;
        }
    return MK_E_NOTBOUND;
}
static HRES APIC bc_setopt(BC t, DWORD FAR *o)
{
    WORD n;
    if (!o)
        return E_INVALIDARG;
    n = o[0] > 16 ? 16 : (WORD)o[0];
    fmemcpy(t->opt, o, n);
    t->opt[0] = 16;
    return S_OK;
}
static HRES APIC bc_getopt(BC t, DWORD FAR *o)
{
    WORD n;
    if (!o)
        return E_INVALIDARG;
    n = o[0] > 16 || o[0] < 4 ? 16 : (WORD)o[0];
    fmemcpy(o, t->opt, n);
    o[0] = n;
    return S_OK;
}
static PUNK rot_obj(void);
static HRES APIC bc_rot(BC t, void FAR * FAR *pp)
{
    (void)t;
    *pp = rot_obj();
    return S_OK;
}
static short pfind(BC t, LPCSTR k)
{
    short i;
    for (i = 0; i < NPARAM; i++)
        if (t->pkey[i] && !fstrcmp(t->pkey[i], k))
            return i;
    return -1;
}
static HRES APIC bc_regparam(BC t, LPCSTR k, PUNK o)
{
    short i = pfind(t, k);
    if (!k || !o)
        return E_INVALIDARG;
    if (i < 0) {
        for (i = 0; i < NPARAM && t->pkey[i]; i++)
            ;
        if (i == NPARAM || (t->pkey[i] = sdup(k)) == 0)
            return E_OUTOFMEMORY;
    } else
        m_rel(t->pval[i]);
    m_add(o);
    t->pval[i] = o;
    return S_OK;
}
static HRES APIC bc_getparam(BC t, LPCSTR k, PUNK FAR *pp)
{
    short i = pfind(t, k);
    *pp = 0;
    if (i < 0)
        return E_FAIL;
    m_add(t->pval[i]);
    *pp = t->pval[i];
    return S_OK;
}
static HRES APIC bc_enumparam(BC t, PUNK FAR *pp) { (void)t; *pp = 0; return E_NOTIMPL; }
static HRES APIC bc_revparam(BC t, LPCSTR k)
{
    short i = pfind(t, k);
    if (i < 0)
        return E_FAIL;
    ole_mfree(t->pkey[i]);
    t->pkey[i] = 0;
    m_rel(t->pval[i]);
    t->pval[i] = 0;
    return S_OK;
}

HRES API CreateBindCtx(DWORD r, void FAR * FAR *pv)
{
    BC b;
    (void)r;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if ((b = (BC)ole_malloc(sizeof(struct bc))) == 0)
        return E_OUTOFMEMORY;
    fmemset(b, 0, sizeof(struct bc));
    b->vt = bc_vtp();
    b->refs = 1;
    b->opt[0] = 16;
    b->opt[2] = 2;                              /* READWRITE (Vorgabe von OLE) */
    *pv = b;
    return S_OK;
}
static DWORD bc_mode(PUNK b)
{
    DWORD o[4];
    WORD w[4];
    o[0] = 16; o[2] = 2;
    if (b) {
        w[2] = OFFOF(o); w[3] = SELOF(o);
        ole_meth(b, 7, 4, w);
    }
    return o[2];
}
static void bc_bound(PUNK b, PUNK o)
{
    WORD w[4];
    if (b && o) {
        w[2] = OFFOF(o); w[3] = SELOF(o);
        ole_meth(b, 3, 4, w);
    }
}

/* ---- Tabelle der laufenden Objekte (eine fuer alle Tasks) ---- */
#define NROT 32
static struct rot {
    PUNK  o;                                    /* Objekt in Task t         */
    int   t;
    char FAR *name;                             /* Anzeigename des Monikers */
    PUNK  mk;                                   /* eigener Moniker, sonst 0 */
    DWORD ft[2];
} rt[NROT];
static const void __far *rot_vtp(void);
static const void __far * __far rot_one;        /* das Objekt: nur die vtbl */

static PUNK rot_obj(void)
{
    rot_one = rot_vtp();
    return (PUNK)&rot_one;
}
static short rot_find(PUNK m)
{
    PUNK b = 0;
    char FAR *s;
    short i, r = -1;
    CreateBindCtx(0, (void FAR * FAR *)&b);
    s = dname(m, b);
    m_rel(b);
    if (!s)
        return -1;
    for (i = 0; i < NROT; i++)
        if (rt[i].o && !fstricmp(rt[i].name, s)) {
            r = i;
            break;
        }
    ole_mfree(s);
    return r;
}
static HRES APIC rot_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (ole_isiid(r, 0) || ole_isiid(r, IID_IROT)) {
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static DWORD APIC rot_one1(PUNK t) { (void)t; return 1; }
static PUNK mk_own(PUNK m);
static HRES APIC rot_reg(PUNK t, DWORD fl, PUNK o, PUNK m, DWORD FAR *pd)
{
    PUNK b = 0;
    short i, j;
    char FAR *s;
    (void)t; (void)fl;
    if (pd)
        *pd = 0;
    if (!o || !m)
        return E_INVALIDARG;
    for (i = 0; i < NROT && rt[i].o; i++)
        ;
    if (i == NROT)
        return E_OUTOFMEMORY;
    CreateBindCtx(0, (void FAR * FAR *)&b);
    s = dname(m, b);
    m_rel(b);
    if (!s)
        return E_INVALIDARG;
    j = -1;
    {
        short k;
        for (k = 0; k < NROT; k++)
            if (rt[k].o && !fstricmp(rt[k].name, s))
                j = k;
    }
    m_add(o);
    rt[i].o = o;
    rt[i].t = cur_task;
    rt[i].name = s;
    rt[i].mk = mk_own(m);
    CoFileTimeNow(rt[i].ft);
    if (pd)
        *pd = i + 1;
    return j >= 0 ? MK_S_MONIKERALREADYREGISTERED : S_OK;
}
static void rot_drop(short i)
{
    PUNK o = rt[i].o;
    rt[i].o = 0;
    ole_mfree(rt[i].name);
    rt[i].name = 0;
    m_rel(rt[i].mk);
    rt[i].mk = 0;
    ole_tcall(rt[i].t, o, 2, 2, 0);
}
static HRES APIC rot_rev(PUNK t, DWORD d)
{
    (void)t;
    if (!d || d > NROT || !rt[(WORD)d - 1].o)
        return E_INVALIDARG;
    rot_drop((short)d - 1);
    return S_OK;
}
static HRES APIC rot_isrun(PUNK t, PUNK m)
{
    (void)t;
    return m && rot_find(m) >= 0 ? S_OK : S_FALSE;
}
static HRES rot_get(PUNK m, PUNK FAR *pp)
{
    short i = m ? rot_find(m) : -1;
    GUID16 g;
    *pp = 0;
    if (i < 0)
        return MK_E_UNAVAILABLE;
    ole_tcall(rt[i].t, rt[i].o, 1, 2, 0);
    if (rt[i].t == cur_task) {
        *pp = rt[i].o;
        return S_OK;
    }
    mkiid((GUID16 FAR *)&g, 0);
    *pp = ole_xwrap(rt[i].o, rt[i].t, (GUID16 FAR *)&g);
    return *pp ? S_OK : E_OUTOFMEMORY;
}
static HRES APIC rot_getobj(PUNK t, PUNK m, PUNK FAR *pp)
{
    (void)t;
    return rot_get(m, pp);
}
static HRES APIC rot_note(PUNK t, DWORD d, DWORD FAR *ft)
{
    (void)t;
    if (!d || d > NROT || !rt[(WORD)d - 1].o || !ft)
        return E_INVALIDARG;
    rt[(WORD)d - 1].ft[0] = ft[0];
    rt[(WORD)d - 1].ft[1] = ft[1];
    return S_OK;
}
static HRES APIC rot_time(PUNK t, PUNK m, DWORD FAR *ft)
{
    short i = m ? rot_find(m) : -1;
    (void)t;
    if (i < 0 || !ft)
        return MK_E_UNAVAILABLE;
    ft[0] = rt[i].ft[0];
    ft[1] = rt[i].ft[1];
    return S_OK;
}
static HRES APIC rot_enum(PUNK t, PUNK FAR *pp);

HRES API GetRunningObjectTable(DWORD r, void FAR * FAR *pv)
{
    (void)r;
    if (!pv)
        return E_INVALIDARG;
    *pv = rot_obj();
    return S_OK;
}
/* Task endet: ihre Eintraege sind weg (ole2.c ole_task_end) */
void ole_mon_task_end(int t)
{
    short i;
    for (i = 0; i < NROT; i++)
        if (rt[i].o && rt[i].t == t) {
            rt[i].o = 0;
            ole_mfree(rt[i].name);
            rt[i].name = 0;
            m_rel(rt[i].mk);
            rt[i].mk = 0;
        }
}

/* ---- Moniker ---- */
static MK mk_new(WORD kind)
{
    MK m = (MK)ole_malloc(sizeof(struct mk));
    if (m) {
        fmemset(m, 0, sizeof(struct mk));
        m->vt = mk_vtp();
        m->refs = 1;
        m->kind = kind;
    }
    return m;
}
static HRES mk_out(MK m, void FAR * FAR *pv)
{
    *pv = m;
    return m ? S_OK : E_OUTOFMEMORY;
}
static WORD clsid_of(WORD kind)
{
    return kind == K_FILE ? 0x303 : kind == K_ITEM ? 0x304 : kind == K_ANTI ? 0x305
         : kind == K_PTR ? 0x306 : 0x309;
}

static HRES APIC mk_qi(MK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (ole_isiid(r, 0) || ole_isiid(r, IID_IMONIKER) || ole_isiid(r, IID_IPERSISTSTM)
        || ole_isiid(r, IID_IPERSIST)) {
        t->refs++;
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static DWORD APIC mk_add(MK t) { return ++t->refs; }
static DWORD APIC mk_rel(MK t)
{
    WORD i;
    if (--t->refs)
        return t->refs;
    for (i = 0; t->kind == K_COMP && i < t->n; i++)
        m_rel(t->comp[i]);
    if (t->kind == K_PTR)
        m_rel(t->ptr);
    ole_mfree(t);
    return 0;
}
static HRES APIC mk_class(MK t, GUID16 FAR *c)
{
    if (!c)
        return E_INVALIDARG;
    mkiid(c, clsid_of(t->kind));
    return S_OK;
}
static HRES APIC mk_dirty(MK t) { (void)t; return S_FALSE; }

/* Strom lesen/schreiben (IStream Read 3, Write 4) */
static HRES sio(PUNK s, WORD k, void FAR *p, WORD n)
{
    DWORD got = 0;
    WORD w[8];
    HRES r;
    w[2] = OFFOF(p); w[3] = SELOF(p);
    w[4] = n; w[5] = 0;
    w[6] = OFFOF(&got); w[7] = SELOF(&got);
    r = ole_meth(s, k, 8, w);
    if (!r && got != n)
        r = k == 3 ? STG_E_READFAULT2 : STG_E_WRITEFAULT;
    return r;
}
static HRES s_str(PUNK s, LPCSTR p)
{
    DWORD n = fstrlen(p) + 1;
    HRES r = sio(s, 4, &n, 4);
    return r ? r : sio(s, 4, (void FAR *)p, (WORD)n);
}
static HRES l_str(PUNK s, char FAR *p, WORD max)
{
    DWORD n;
    HRES r = sio(s, 3, &n, 4);
    if (r)
        return r;
    if (!n || n > max)
        return STG_E_READFAULT2;
    r = sio(s, 3, p, (WORD)n);
    p[(WORD)n - 1] = 0;
    return r;
}
static HRES skip(PUNK s, DWORD n)
{
    char buf[32];
    HRES r = 0;
    while (n && !r) {
        WORD k = n > 32 ? 32 : (WORD)n;
        r = sio(s, 3, buf, k);
        n -= k;
    }
    return r;
}
HRES API Ole2SaveToStream(PUNK ps, PUNK st);
HRES API Ole2LoadFromStream(PUNK st, const GUID16 FAR *iid, void FAR * FAR *pv);

/* Laenge der "..\" am Anfang */
static WORD f_dots(LPCSTR p)
{
    WORD i = 0;
    while (p[i] == '.' && p[i + 1] == '.' && p[i + 2] == '\\')
        i += 3;
    return i;
}
static HRES APIC mk_load(MK t, PUNK s)
{
    WORD i, ca;
    DWORD n, tot;
    BYTE tail[20];
    HRES r;
    if (!s)
        return E_INVALIDARG;
    switch (t->kind) {
    case K_FILE:
        if ((r = sio(s, 3, &ca, 2)) != 0 || (r = l_str(s, t->a, NPATH)) != 0)
            return r;
        if ((r = sio(s, 3, tail, 4)) != 0 || (r = sio(s, 3, tail, 20)) != 0)
            return r;
        tot = *(DWORD FAR *)&tail[16];          /* Unicode-Teil (Win32)     */
        t->n = ca;
        return tot ? skip(s, tot) : S_OK;
    case K_ITEM:
        if ((r = l_str(s, t->a, 8)) != 0)
            return r;
        return l_str(s, t->b, NITEM);
    case K_ANTI:
        if ((r = sio(s, 3, &n, 4)) != 0)
            return r;
        t->n = (WORD)n;
        return S_OK;
    case K_COMP:
        if ((r = sio(s, 3, &n, 4)) != 0)
            return r;
        if (n < 2 || n > NCOMP || t->n)
            return STG_E_READFAULT2;
        for (i = 0; i < (WORD)n; i++) {
            GUID16 g;
            mkiid((GUID16 FAR *)&g, IID_IMONIKER);
            if ((r = Ole2LoadFromStream(s, (GUID16 FAR *)&g, (void FAR * FAR *)&t->comp[i])) != 0)
                return r;
            t->n = i + 1;
        }
        return S_OK;
    }
    return E_NOTIMPL;
}
static HRES APIC mk_save(MK t, PUNK s, BOOL clr)
{
    WORD i, ca, ff[2];
    DWORD n;
    BYTE z[20];
    HRES r;
    (void)clr;
    if (!s)
        return E_INVALIDARG;
    switch (t->kind) {
    case K_FILE:
        ca = f_dots(t->a) / 3;                  /* so viele "..\" vorn       */
        if ((r = sio(s, 4, &ca, 2)) != 0 || (r = s_str(s, t->a)) != 0)
            return r;
        ff[0] = 0xFFFF; ff[1] = 0xDEAD;
        fmemset(z, 0, sizeof(z));
        if ((r = sio(s, 4, ff, 4)) != 0)
            return r;
        return sio(s, 4, z, 20);
    case K_ITEM:
        if ((r = s_str(s, t->a)) != 0)
            return r;
        return s_str(s, t->b);
    case K_ANTI:
        n = t->n;
        return sio(s, 4, &n, 4);
    case K_COMP:
        n = t->n;
        if ((r = sio(s, 4, &n, 4)) != 0)
            return r;
        for (i = 0; i < t->n; i++)
            if ((r = Ole2SaveToStream(t->comp[i], s)) != 0)
                return r;
        return S_OK;
    }
    return E_NOTIMPL;
}
static HRES APIC mk_sizemax(MK t, DWORD FAR *sz)
{
    if (!sz)
        return E_INVALIDARG;
    sz[1] = 0;
    sz[0] = t->kind == K_FILE ? 32UL + fstrlen(t->a) : t->kind == K_ITEM
          ? 10UL + fstrlen(t->a) + fstrlen(t->b) : t->kind == K_COMP ? 4UL + t->n * (16UL + 300) : 4;
    return S_OK;
}

HRES API CreateGenericComposite(PUNK a, PUNK b, void FAR * FAR *pv);
static HRES APIC mk_bind(MK t, PUNK bc, PUNK left, const GUID16 FAR *iid, void FAR * FAR *pv);

/* zusammengesetzt aus Teilen i..j-1 (j - i >= 1); Teil allein = Teil */
static HRES part(MK t, WORD i, WORD j, PUNK FAR *pp)
{
    MK m;
    WORD k;
    if (j - i == 1) {
        m_add(t->comp[i]);
        *pp = t->comp[i];
        return S_OK;
    }
    if ((m = mk_new(K_COMP)) == 0)
        return E_OUTOFMEMORY;
    for (k = i; k < j; k++) {
        m_add(t->comp[k]);
        m->comp[m->n++] = t->comp[k];
    }
    *pp = m;
    return S_OK;
}

static HRES APIC mk_bind(MK t, PUNK bc, PUNK left, const GUID16 FAR *iid, void FAR * FAR *pv)
{
    PUNK o = 0, l2 = 0, rest = 0, last;
    GUID16 c;
    WORD w[12];
    HRES r;
    *pv = 0;
    if (!left && t->kind != K_ITEM && t->kind != K_PTR && rot_get((PUNK)t, &o) == S_OK) {
        w[2] = OFFOF(iid); w[3] = SELOF(iid);   /* laeuft schon             */
        w[4] = OFFOF(pv); w[5] = SELOF(pv);
        r = ole_meth(o, 0, 6, w);
        m_rel(o);
        return r;
    }
    switch (t->kind) {
    case K_PTR:
        w[2] = OFFOF(iid); w[3] = SELOF(iid);
        w[4] = OFFOF(pv); w[5] = SELOF(pv);
        return ole_meth(t->ptr, 0, 6, w);
    case K_FILE:
        glogfs(s_bind, t->a);
        if ((r = GetClassFile(t->a, &c)) != 0)
            return MK_E_CANTOPENFILE;
        {
            GUID16 g;
            mkiid((GUID16 FAR *)&g, IID_IPERSISTFILE);
            r = CoCreateInstance(&c, 0, 5L, (GUID16 FAR *)&g, (void FAR * FAR *)&o);
        }
        if (r) {
            glogfn(s_bindf, (WORD)(r >> 16));
            return r;
        }
        w[2] = OFFOF(t->a); w[3] = SELOF(t->a);
        *(DWORD FAR *)&w[4] = bc_mode(bc);
        r = ole_meth(o, 5, 6, w);               /* IPersistFile::Load       */
        if (!r) {
            w[2] = OFFOF(iid); w[3] = SELOF(iid);
            w[4] = OFFOF(pv); w[5] = SELOF(pv);
            r = ole_meth(o, 0, 6, w);
            if (!r)
                bc_bound(bc, (PUNK)*pv);
        }
        m_rel(o);
        return r;
    case K_ITEM:
        if (!left)
            return E_INVALIDARG;
        w[2] = OFFOF(bc); w[3] = SELOF(bc);     /* Container links binden   */
        w[4] = 0; w[5] = 0;
        mkiid(&c, IID_IOLEITEMCONT);
        w[6] = OFFOF(&c); w[7] = SELOF(&c);
        w[8] = OFFOF(&o); w[9] = SELOF(&o);
        if ((r = ole_meth(left, 8, 10, w)) != 0)
            return r;
        w[2] = OFFOF(t->b); w[3] = SELOF(t->b);
        w[4] = 1; w[5] = 0;                     /* BINDSPEED_INDEFINITE     */
        w[6] = OFFOF(bc); w[7] = SELOF(bc);
        w[8] = OFFOF(iid); w[9] = SELOF(iid);
        w[10] = OFFOF(pv); w[11] = SELOF(pv);
        r = ole_meth(o, 6, 12, w);              /* IOleItemContainer::GetObject */
        m_rel(o);
        return r;
    case K_COMP:
        last = t->comp[t->n - 1];
        if ((r = part(t, 0, t->n - 1, &rest)) != 0)
            return r;
        if (left) {
            r = CreateGenericComposite(left, rest, (void FAR * FAR *)&l2);
            m_rel(rest);
            if (r)
                return r;
        } else
            l2 = rest;
        w[2] = OFFOF(bc); w[3] = SELOF(bc);
        w[4] = OFFOF(l2); w[5] = SELOF(l2);
        w[6] = OFFOF(iid); w[7] = SELOF(iid);
        w[8] = OFFOF(pv); w[9] = SELOF(pv);
        r = ole_meth(last, 8, 10, w);
        m_rel(l2);
        return r;
    }
    return MK_E_NOTBINDABLE;
}
static HRES APIC mk_bindstg(MK t, PUNK bc, PUNK left, const GUID16 FAR *iid, void FAR * FAR *pv)
{
    PUNK o = 0;
    GUID16 c;
    WORD w[10];
    HRES r;
    *pv = 0;
    if (t->kind == K_FILE && ole_isiid(iid, IID_ISTORAGE)) {
        DWORD md = bc_mode(bc);
        if (!(md & 0x70))
            md |= 0x10;                         /* SHARE_EXCLUSIVE          */
        return StgOpenStorage(t->a, 0, md, 0, 0, pv);
    }
    if (t->kind == K_ITEM && left) {
        w[2] = OFFOF(bc); w[3] = SELOF(bc);
        w[4] = 0; w[5] = 0;
        mkiid(&c, IID_IOLEITEMCONT);
        w[6] = OFFOF(&c); w[7] = SELOF(&c);
        w[8] = OFFOF(&o); w[9] = SELOF(&o);
        if ((r = ole_meth(left, 8, 10, w)) != 0)
            return r;
        w[2] = OFFOF(t->b); w[3] = SELOF(t->b);
        w[4] = OFFOF(bc); w[5] = SELOF(bc);
        w[6] = OFFOF(iid); w[7] = SELOF(iid);
        w[8] = OFFOF(pv); w[9] = SELOF(pv);
        r = ole_meth(o, 7, 10, w);              /* GetObjectStorage */
        m_rel(o);
        return r;
    }
    return mk_bind(t, bc, left, iid, pv);
}
static HRES APIC mk_reduce(MK t, PUNK bc, DWORD how, PUNK FAR *pl, PUNK FAR *pp)
{
    (void)bc; (void)how; (void)pl;
    t->refs++;
    *pp = (PUNK)t;
    return MK_S_REDUCED_TO_SELF;
}
static HRES APIC mk_compose(MK t, PUNK right, BOOL only, PUNK FAR *pp)
{
    *pp = 0;
    if (!right)
        return E_INVALIDARG;
    /* Anti hebt auf, zwei Dateinamen werden einer: das kann der Moniker
       selbst, alles andere braucht einen Verbund */
    if (only && (t->kind == K_COMP || mksys(right) != K_ANTI)
        && (t->kind != K_FILE || mksys(right) != K_FILE))
        return MK_E_NEEDGENERIC;
    return CreateGenericComposite((PUNK)t, right, (void FAR * FAR *)pp);
}
/* ---- IEnumMoniker ---- */
struct em {
    const void __far *vt;
    WORD refs, n, pos;
    PUNK m[1];                                  /* je eine Referenz, so viele wie noetig */
};
typedef struct em FAR *EM;
static const void __far *em_vtp(void);
static EM em_new(WORD n)
{
    EM e = (EM)ole_malloc(sizeof(struct em) + n * 4);
    if (e) {
        fmemset(e, 0, sizeof(struct em) + n * 4);
        e->vt = em_vtp();
        e->refs = 1;
    }
    return e;
}
static HRES APIC em_qi(EM t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    if (!pv)
        return E_INVALIDARG;
    if (ole_isiid(r, 0) || ole_isiid(r, IID_IENUMMONIKER)) {
        t->refs++;
        *pv = t;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static DWORD APIC em_add(EM t) { return ++t->refs; }
static DWORD APIC em_rel(EM t)
{
    WORD i;
    if (--t->refs)
        return t->refs;
    for (i = 0; i < t->n; i++)
        m_rel(t->m[i]);
    ole_mfree(t);
    return 0;
}
static HRES APIC em_next(EM t, DWORD n, PUNK FAR *a, DWORD FAR *got)
{
    DWORD k = 0;
    if (got)
        *got = 0;
    if (!a || (n != 1 && !got))
        return E_INVALIDARG;
    while (k < n && t->pos < t->n) {
        m_add(t->m[t->pos]);
        a[(WORD)k++] = t->m[t->pos++];
    }
    if (got)
        *got = k;
    return k == n ? S_OK : S_FALSE;
}
static HRES APIC em_skip(EM t, DWORD n)
{
    if (n > (DWORD)(t->n - t->pos)) {
        t->pos = t->n;
        return S_FALSE;
    }
    t->pos += (WORD)n;
    return S_OK;
}
static HRES APIC em_reset(EM t) { t->pos = 0; return S_OK; }
static HRES APIC em_clone(EM t, PUNK FAR *pp)
{
    EM e;
    WORD i;
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    if ((e = em_new(t->n)) == 0)
        return E_OUTOFMEMORY;
    for (i = 0; i < t->n; i++) {
        m_add(t->m[i]);
        e->m[i] = t->m[i];
    }
    e->n = t->n;
    e->pos = t->pos;
    *pp = (PUNK)e;
    return S_OK;
}
static HRES APIC mk_enum(MK t, BOOL fwd, PUNK FAR *pp)
{
    EM e;
    WORD i;
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    if (t->kind != K_COMP)                      /* einfach: S_OK ohne Aufzaehler */
        return S_OK;
    if ((e = em_new(t->n)) == 0)
        return E_OUTOFMEMORY;
    for (i = 0; i < t->n; i++) {
        PUNK c = t->comp[fwd ? i : t->n - 1 - i];
        m_add(c);
        e->m[e->n++] = c;
    }
    *pp = (PUNK)e;
    return S_OK;
}
/* unveraenderliche eigene Moniker darf die ROT behalten; fremde (und
   Zeigermoniker: halten ein Objekt) nur als Namen */
static PUNK mk_own(PUNK m)
{
    WORD i;
    if (!IS_MK(m) || ((MK)m)->kind == K_PTR)
        return 0;
    for (i = 0; ((MK)m)->kind == K_COMP && i < ((MK)m)->n; i++)
        if (!IS_MK(((MK)m)->comp[i]) || ((MK)((MK)m)->comp[i])->kind == K_PTR)
            return 0;
    m_add(m);
    return m;
}
/* Kopie im Speicher der laufenden Task (die ROT ueberlebt keine Task,
   der Aufzaehler schon) */
static MK mk_dup(MK s)
{
    MK d = mk_new(s->kind);
    WORD i;
    if (!d)
        return 0;
    if (s->kind != K_COMP) {
        fmemcpy(d->a, s->a, NPATH);
        fmemcpy(d->b, s->b, NITEM);
        d->n = s->n;
        return d;
    }
    for (i = 0; i < s->n; i++) {
        if ((d->comp[i] = (PUNK)mk_dup((MK)s->comp[i])) == 0) {
            mk_rel(d);
            return 0;
        }
        d->n = i + 1;
    }
    return d;
}
static HRES split_name(LPCSTR s, WORD FAR *used, PUNK FAR *pm);
static HRES APIC rot_enum(PUNK t, PUNK FAR *pp)
{
    EM e;
    short i;
    (void)t;
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    if ((e = em_new(NROT)) == 0)
        return E_OUTOFMEMORY;
    for (i = 0; i < NROT; i++) {
        PUNK m = 0;
        WORD n;
        if (!rt[i].o)
            continue;
        if (rt[i].mk)
            m = (PUNK)mk_dup((MK)rt[i].mk);
        else if (split_name(rt[i].name, &n, &m))
            continue;                           /* Name keiner Datei       */
        if (!m) {
            em_rel(e);
            return E_OUTOFMEMORY;
        }
        e->m[e->n++] = m;
    }
    *pp = (PUNK)e;
    return S_OK;
}
static HRES APIC mk_dname(MK t, PUNK bc, PUNK left, char FAR * FAR *pp);
static HRES APIC mk_equal(MK t, PUNK o)
{
    PUNK b = 0;
    char FAR *x, FAR *y;
    HRES r = S_FALSE;
    if (!o)
        return E_INVALIDARG;
    if (o == (PUNK)t)
        return S_OK;
    if (mksys(o) != t->kind)
        return S_FALSE;
    if (t->kind == K_PTR)
        return IS_MK(o) && ((MK)o)->ptr == t->ptr ? S_OK : S_FALSE;
    CreateBindCtx(0, (void FAR * FAR *)&b);
    x = dname((PUNK)t, b);
    y = dname(o, b);
    m_rel(b);
    if (x && y && !fstricmp(x, y))
        r = S_OK;
    if (x)
        ole_mfree(x);
    if (y)
        ole_mfree(y);
    return r;
}
static HRES APIC mk_hash(MK t, DWORD FAR *h)
{
    char FAR *s = 0;
    DWORD v = t->kind;
    WORD i;
    mk_dname(t, 0, 0, &s);
    for (i = 0; s && s[i]; i++)
        v = v * 31 + (BYTE)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    if (s)
        ole_mfree(s);
    *h = v;
    return S_OK;
}
static HRES APIC mk_isrun(MK t, PUNK bc, PUNK left, PUNK newly)
{
    PUNK m = 0;
    HRES r;
    (void)bc;
    if (newly) {
        WORD w[4];
        w[2] = OFFOF(t); w[3] = SELOF(t);
        if (ole_meth(newly, 13, 4, w) == S_OK)
            return S_OK;
    }
    if (!left)
        return rot_find((PUNK)t) >= 0 ? S_OK : S_FALSE;
    if (CreateGenericComposite(left, (PUNK)t, (void FAR * FAR *)&m))
        return S_FALSE;
    r = rot_find(m) >= 0 ? S_OK : S_FALSE;
    m_rel(m);
    return r;
}
static HRES APIC mk_time(MK t, PUNK bc, PUNK left, DWORD FAR *ft)
{
    short i;
    (void)bc; (void)left;
    i = rot_find((PUNK)t);
    if (i < 0)
        return MK_E_UNAVAILABLE;
    ft[0] = rt[i].ft[0];
    ft[1] = rt[i].ft[1];
    return S_OK;
}
HRES API CreateFileMoniker(LPCSTR fn, void FAR * FAR *pv);
/* n Teile auf einmal aufheben */
static MK anti_n(WORD n)
{
    MK m = mk_new(K_ANTI);
    if (m)
        m->n = n;
    return m;
}
static HRES APIC mk_inverse(MK t, PUNK FAR *pp)
{
    *pp = 0;
    if (t->kind == K_ANTI || (t->kind == K_COMP && mksys(t->comp[0]) == K_ANTI))
        return MK_E_NOINVERSE;
    return mk_out(anti_n(t->kind == K_COMP ? t->n : 1), (void FAR * FAR *)pp);
}
/* Gemeinsamer Anfang zweier Pfade bis zu einer Verzeichnisgrenze (Zahl der
   Zeichen, 0 = nichts gemeinsam); bei \\server\freigabe zaehlt erst, was
   die Freigabe einschliesst */
static WORD f_common(LPCSTR a, LPCSTR b)
{
    WORD i, k = 0, n = a[0] == '\\' && a[1] == '\\' ? 4 : 1;
    for (i = 0; ; i++) {
        if ((!a[i] || a[i] == '\\') && (!b[i] || b[i] == '\\') && !(n && --n) && i)
            k = i;
        if (!a[i] || !b[i] || up1(a[i]) != up1(b[i]))
            return k;
    }
}
/* Zahl der Teile in einem Restpfad; FFFFh, wenn ".." darin steht */
static WORD f_up(LPCSTR p)
{
    WORD n = 0;
    while (*p) {
        while (*p == '\\')
            p++;
        if (!*p)
            break;
        if (p[0] == '.' && p[1] == '.' && (!p[2] || p[2] == '\\'))
            return 0xFFFF;
        n++;
        while (*p && *p != '\\')
            p++;
    }
    return n;
}
static HRES f_prefix(MK a, MK b, PUNK FAR *pp)
{
    WORD c = f_common(a->a, b->a), ua, ub;
    MK m;
    if (!c)
        return MK_E_NOPREFIX;
    ua = f_up(a->a + c);
    ub = f_up(b->a + c);
    if (!ua || !ub) {
        m = ua ? b : a;
        m->refs++;
        *pp = (PUNK)m;
        return ua ? MK_S_HIM : ub ? MK_S_ME : MK_S_US;
    }
    if ((m = mk_new(K_FILE)) != 0)
        fmemcpy(m->a, a->a, c);
    return mk_out(m, (void FAR * FAR *)pp);
}
static HRES him(PUNK o, PUNK FAR *pp)           /* absolut: der andere selbst */
{
    *pp = o;
    m_add(o);
    return MK_S_HIM;
}
static HRES f_relpath(MK a, MK b, PUNK FAR *pp)
{
    WORD c = f_common(a->a, b->a), u, n = 0;
    LPCSTR q = b->a + c;
    MK m;
    u = c ? f_up(a->a + c) : 0xFFFF;
    while (*q == '\\')
        q++;
    if (u >= NPATH / 3 || u * 3 + fstrlen(q) >= NPATH)
        return him((PUNK)b, pp);
    if ((m = mk_new(K_FILE)) != 0) {
        for (; u; u--, n += 3)
            fmemcpy(m->a + n, "..\\", 3);
        fstrncpy(m->a + n, q, NPATH - n);
    }
    return mk_out(m, (void FAR * FAR *)pp);
}
/* Teile eines Monikers (ein einfacher ist sein eigener einziger) */
static WORD parts(PUNK FAR *m, PUNK FAR * FAR *v)
{
    if (IS_MK(*m) && ((MK)*m)->kind == K_COMP) {
        *v = ((MK)*m)->comp;
        return ((MK)*m)->n;
    }
    *v = m;
    return 1;
}
static int is_file(PUNK m) { return IS_MK(m) && ((MK)m)->kind == K_FILE; }
/* Zahl der gleichen Teile am Anfang */
static WORD same_parts(PUNK FAR *a, WORD na, PUNK FAR *b, WORD nb)
{
    WORD k, w[4];
    for (k = 0; k < na && k < nb; k++) {
        w[2] = OFFOF(b[k]); w[3] = SELOF(b[k]);
        if (ole_meth(a[k], 13, 4, w) != S_OK)
            break;
    }
    return k;
}
static HRES APIC mk_prefix(MK t, PUNK o, PUNK FAR *pp)
{
    PUNK a = (PUNK)t, b = o;
    PUNK FAR *va, FAR *vb;
    WORD na, nb, k;
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    if (!o)
        return E_INVALIDARG;
    if (is_file(a) && is_file(b))
        return f_prefix(t, (MK)o, pp);
    na = parts((PUNK FAR *)&a, (PUNK FAR * FAR *)&va);
    nb = parts((PUNK FAR *)&b, (PUNK FAR * FAR *)&vb);
    k = same_parts(va, na, vb, nb);
    if (k == na || k == nb) {
        *pp = k == na ? a : b;
        m_add(*pp);
        /* zwei gleiche Verbunde: S_OK statt MK_S_US, so misst man es */
        return k < nb ? MK_S_ME : k < na ? MK_S_HIM : t->kind == K_COMP ? S_OK : MK_S_US;
    }
    /* schon der Dateiname trennt sich: gemeinsames Verzeichnis */
    if (!k && is_file(va[0]) && is_file(vb[0])) {
        HRES r = f_prefix((MK)va[0], (MK)vb[0], pp);
        return r & 0x80000000UL ? r : S_OK;
    }
    return MK_E_NOPREFIX;
}
static HRES APIC mk_relpath(MK t, PUNK o, PUNK FAR *pp)
{
    PUNK a = (PUNK)t, b = o, rel = 0;
    PUNK FAR *va, FAR *vb;
    WORD na, nb, k, i;
    MK m;
    HRES r = S_OK;
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    if (!o)
        return E_INVALIDARG;
    if (t->kind != K_FILE && t->kind != K_COMP)
        return MK_E_NOTBINDABLE;                /* kein eigener Weg         */
    if (is_file(a) && is_file(b))
        return f_relpath(t, (MK)o, pp);
    na = parts((PUNK FAR *)&a, (PUNK FAR * FAR *)&va);
    nb = parts((PUNK FAR *)&b, (PUNK FAR * FAR *)&vb);
    k = same_parts(va, na, vb, nb);
    if (k == na && k == nb)
        return S_FALSE;
    if (!k) {
        if (!is_file(va[0]) || !is_file(vb[0]))
            return him(o, pp);
        r = f_relpath((MK)va[0], (MK)vb[0], (PUNK FAR *)&rel);
        if (r) {                                /* anderes Laufwerk         */
            m_rel(rel);
            return r == MK_S_HIM ? him(o, pp) : r;
        }
        k = 1;
    } else if (k < na && k < nb)
        r = S_FALSE;                            /* so misst man es          */
    if ((m = mk_new(K_COMP)) == 0) {
        m_rel(rel);
        return E_OUTOFMEMORY;
    }
    if (k < na && (m->comp[m->n] = (PUNK)anti_n(na - k)) != 0)
        m->n++;
    if (rel)
        m->comp[m->n++] = rel;
    for (i = k; i < nb && m->n < NCOMP; i++) {
        m_add(vb[i]);
        m->comp[m->n++] = vb[i];
    }
    if (i < nb) {
        mk_rel(m);
        return him(o, pp);
    }
    if (m->n == 1) {                            /* ein Teil steht fuer sich */
        *pp = m->comp[0];
        m_add(*pp);
        mk_rel(m);
    } else
        *pp = (PUNK)m;
    return r;
}
static HRES APIC mk_dname(MK t, PUNK bc, PUNK left, char FAR * FAR *pp)
{
    char buf[NPATH + NITEM + 8];
    WORD i, n = 0;
    (void)left;
    *pp = 0;
    switch (t->kind) {
    case K_FILE:
        fstrncpy(buf, t->a, sizeof(buf));
        break;
    case K_ITEM:
        fstrncpy(buf, t->a, sizeof(buf));
        n = fstrlen(buf);
        fstrncpy(buf + n, t->b, sizeof(buf) - n);
        break;
    case K_ANTI:
        for (i = 0; i < t->n && n < sizeof(buf) - 4; i++) {
            fmemcpy(buf + n, "..\\", 3);
            n += 3;
        }
        buf[n] = 0;
        break;
    case K_COMP:                                /* Laenge steht nicht fest  */
        for (i = 0; i < t->n; i++) {
            char FAR *s = dname(t->comp[i], bc), FAR *q;
            WORD k = s ? fstrlen(s) : 0;
            q = s ? (char FAR *)ole_malloc(n + k + 1) : 0;
            if (q) {
                if (n)
                    fmemcpy(q, *pp, n);
                fmemcpy(q + n, s, k + 1);
            }
            ole_mfree(*pp);
            *pp = q;
            ole_mfree(s);
            if (!q)
                return s ? E_OUTOFMEMORY : MK_E_UNAVAILABLE;
            n += k;
        }
        return S_OK;
    default:
        return E_NOTIMPL;
    }
    *pp = sdup(buf);
    return *pp ? S_OK : E_OUTOFMEMORY;
}
/* IParseDisplayName::ParseDisplayName des Objekts o; gibt o frei */
static HRES ask_parse(PUNK o, PUNK bc, LPCSTR s, DWORD FAR *eaten, PUNK FAR *pp)
{
    WORD w[10];
    HRES r;
    w[2] = OFFOF(bc); w[3] = SELOF(bc);
    w[4] = OFFOF(s); w[5] = SELOF(s);
    w[6] = OFFOF(eaten); w[7] = SELOF(eaten);
    w[8] = OFFOF(pp); w[9] = SELOF(pp);
    r = ole_meth(o, 3, 10, w);
    m_rel(o);
    if (!r && (!*pp || !*eaten || *eaten > (DWORD)fstrlen(s))) {
        m_rel(*pp);                             /* Erfolg ohne Moniker     */
        r = MK_E_SYNTAX;
    }
    if (r)
        *pp = 0;
    return r;
}
/* Rest eines Namens zerlegen: das Objekt dieses Monikers fragen. Nicht
   zustaendig (keine Schnittstelle) = MK_E_NOTBINDABLE bzw. E_NOINTERFACE,
   MkParseDisplayName nimmt dann Elemente */
static HRES APIC mk_parse(MK t, PUNK bc, PUNK left, LPCSTR s, DWORD FAR *eaten, PUNK FAR *pp)
{
    PUNK o = 0, rest = 0, l2;
    GUID16 g, c;
    WORD w[14];
    HRES r;
    if (!pp || !eaten || !s)
        return E_INVALIDARG;
    *eaten = 0;
    *pp = 0;
    mkiid((GUID16 FAR *)&g, IID_IPARSEDN);
    switch (t->kind) {
    case K_FILE:
        /* laeuft das Dokument, weiss es selbst am besten Bescheid; sonst
           das Klassenobjekt, zuletzt die geladene Datei */
        if (!left && rot_get((PUNK)t, &o) != S_OK) {
            o = 0;
            if (GetClassFile(t->a, (GUID16 FAR *)&c))
                return MK_E_NOTBINDABLE;
            if (CoGetClassObject((GUID16 FAR *)&c, 5L, 0, (GUID16 FAR *)&g, (void FAR * FAR *)&o) == S_OK && o)
                return ask_parse(o, bc, s, eaten, pp);
            o = 0;
        } else
            m_rel(o);
        o = 0;
        break;
    case K_COMP:                                /* der letzte Teil, links der Rest */
        if ((r = part(t, 0, t->n - 1, &rest)) != 0)
            return r;
        if (left) {
            r = CreateGenericComposite(left, rest, (void FAR * FAR *)&l2);
            m_rel(rest);
            if (r)
                return r;
        } else
            l2 = rest;
        w[2] = OFFOF(bc); w[3] = SELOF(bc);
        w[4] = OFFOF(l2); w[5] = SELOF(l2);
        w[6] = OFFOF(s); w[7] = SELOF(s);
        w[8] = OFFOF(eaten); w[9] = SELOF(eaten);
        w[10] = OFFOF(pp); w[11] = SELOF(pp);
        r = ole_meth(t->comp[t->n - 1], 21, 12, w);
        m_rel(l2);
        return r;
    case K_ANTI:
        return MK_E_NOTBINDABLE;
    }
    if ((r = mk_bind(t, bc, left, (GUID16 FAR *)&g, (void FAR * FAR *)&o)) != 0)
        return r;
    return o ? ask_parse(o, bc, s, eaten, pp) : E_NOINTERFACE;
}
static HRES APIC mk_sys(MK t, DWORD FAR *k)
{
    *k = t->kind;
    return S_OK;
}

HRES API CreateFileMoniker(LPCSTR fn, void FAR * FAR *pv)
{
    MK m;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (!fn)
        return E_INVALIDARG;
    if ((m = mk_new(K_FILE)) != 0)
        fstrncpy(m->a, fn, NPATH);
    return mk_out(m, pv);
}
HRES API CreateItemMoniker(LPCSTR d, LPCSTR it, void FAR * FAR *pv)
{
    MK m;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (!it)
        return E_INVALIDARG;
    if ((m = mk_new(K_ITEM)) != 0) {
        fstrncpy(m->a, d ? d : "", 8);
        fstrncpy(m->b, it, NITEM);
    }
    return mk_out(m, pv);
}
HRES API CreateAntiMoniker(void FAR * FAR *pv)
{
    MK m;
    if (!pv)
        return E_INVALIDARG;
    if ((m = mk_new(K_ANTI)) != 0)
        m->n = 1;
    return mk_out(m, pv);
}
HRES API CreatePointerMoniker(PUNK o, void FAR * FAR *pv)
{
    MK m;
    if (!pv)
        return E_INVALIDARG;
    if ((m = mk_new(K_PTR)) != 0) {
        m_add(o);
        m->ptr = o;
    }
    return mk_out(m, pv);
}
/* Zwei Dateinamen zu einem: jedes "..\" rechts nimmt links einen Teil weg.
   Geht es nicht auf (Laufwerk erreicht, zu lang), bleiben es zwei Teile. */
static MK f_join(MK a, MK b)
{
    WORD n = fstrlen(a->a), k;
    LPCSTR q = b->a;
    MK m;
    if (n && a->a[n - 1] == '\\' && f_dots(a->a) != n)
        n--;
    while (n && f_dots(q)) {
        for (k = n; k && a->a[k - 1] != '\\'; k--)
            ;
        if (a->a[n - 1] == ':' || (n - k == 2 && a->a[k] == '.' && a->a[k + 1] == '.')
            || n == k || k == 1)                /* "\\A": Stamm bleibt */
            return 0;
        n = k ? k - 1 : 0;
        q += 3;
    }
    if (n + 1 + fstrlen(q) >= NPATH || (m = mk_new(K_FILE)) == 0)
        return 0;
    fmemcpy(m->a, a->a, n);
    if (n && *q && m->a[n - 1] != '\\')
        m->a[n++] = '\\';
    fstrncpy(m->a + n, q, NPATH - n);
    return m;
}
/* Teile von x (zusammengesetzt: seine Teile, sonst x) anhaengen */
static int add_parts(MK m, PUNK x)
{
    WORD i, k;
    PUNK l;
    MK j;
    if (IS_MK(x) && ((MK)x)->kind == K_COMP) {
        for (i = 0; i < ((MK)x)->n; i++)
            if (!add_parts(m, ((MK)x)->comp[i]))
                return 0;
        return 1;
    }
    if (mksys(x) == K_ANTI) {                   /* hebt die letzten auf     */
        k = IS_MK(x) ? ((MK)x)->n : 1;
        while (k && m->n && mksys(m->comp[m->n - 1]) != K_ANTI) {
            m_rel(m->comp[--m->n]);
            k--;
        }
        if (!k)
            return 1;
        l = m->n ? m->comp[m->n - 1] : 0;
        if (l && !IS_MK(l))
            return m->n < NCOMP && (m->comp[m->n] = (PUNK)anti_n(k)) != 0 && ++m->n;
        if ((j = anti_n(l ? ((MK)l)->n + k : k)) == 0)
            return 0;
        if (l)
            m_rel(m->comp[--m->n]);
        m->comp[m->n++] = (PUNK)j;
        return 1;
    }
    if (m->n && is_file(x) && is_file(m->comp[m->n - 1])
        && (j = f_join((MK)m->comp[m->n - 1], (MK)x)) != 0) {
        m_rel(m->comp[m->n - 1]);
        m->comp[m->n - 1] = (PUNK)j;
        return 1;
    }
    if (m->n == NCOMP)
        return 0;
    m_add(x);
    m->comp[m->n++] = x;
    return 1;
}
HRES API CreateGenericComposite(PUNK a, PUNK b, void FAR * FAR *pv)
{
    MK m;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (!a || !b) {
        *pv = a ? a : b;
        m_add((PUNK)*pv);
        return S_OK;
    }
    if ((m = mk_new(K_COMP)) == 0)
        return E_OUTOFMEMORY;
    if (!add_parts(m, a) || !add_parts(m, b)) {
        mk_rel(m);
        return E_OUTOFMEMORY;
    }
    if (m->n < 2) {                             /* hoechstens ein Teil uebrig */
        *pv = m->n ? m->comp[0] : 0;
        if (*pv)
            m_add((PUNK)*pv);
        mk_rel(m);
        return S_OK;
    }
    *pv = m;
    return S_OK;
}

HRES API BindMoniker(PUNK m, DWORD opt, const GUID16 FAR *iid, void FAR * FAR *pv)
{
    PUNK b = 0;
    WORD w[10];
    HRES r;
    (void)opt;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (!m)
        return E_INVALIDARG;
    if ((r = CreateBindCtx(0, (void FAR * FAR *)&b)) != 0)
        return r;
    w[2] = OFFOF(b); w[3] = SELOF(b);
    w[4] = 0; w[5] = 0;
    w[6] = OFFOF(iid); w[7] = SELOF(iid);
    w[8] = OFFOF(pv); w[9] = SELOF(pv);
    r = ole_meth(m, 8, 10, w);
    m_rel(b);
    return r;
}

/* Elemente "!Name!Name" an cur anhaengen (cur geht in das Ergebnis ueber);
   *used += gelesene Zeichen */
static HRES add_items(PUNK FAR *cur, LPCSTR s, WORD FAR *used)
{
    char buf[NITEM];
    PUNK it, nx;
    WORD i = 0, k;
    HRES r = S_OK;
    while (s[i] == '!') {
        WORD a = i++;
        for (k = 0; s[i] && s[i] != '!' && k < NITEM - 1; )
            buf[k++] = s[i++];
        buf[k] = 0;
        it = nx = 0;
        r = s[i] && s[i] != '!' ? MK_E_SYNTAX   /* zu lang                 */
          : CreateItemMoniker("!", buf, (void FAR * FAR *)&it);
        if (!r) {
            r = CreateGenericComposite(*cur, it, (void FAR * FAR *)&nx);
            m_rel(it);
        }
        if (r) {
            i = a;
            break;
        }
        m_rel(*cur);
        *cur = nx;
    }
    *used += i;
    return r ? r : s[i] ? MK_E_SYNTAX : S_OK;
}
static int file_there(LPCSTR fn)                 /* gibt es die Datei?      */
{
    return !(StgIsStorageFile(fn) & 0x80000000UL);
}
/* Dateiname vorn: der laengste, den es gibt (Datei oder in der ROT), bis
   zu einem Trennzeichen; sonst alles bis zum ersten '!' */
static HRES file_part(LPCSTR s, WORD FAR *used, PUNK FAR *pm)
{
    char buf[NPATH];
    WORD i, n = 0;
    BYTE c;
    PUNK m = 0;
    *pm = 0;
    if (!s[0] || s[0] == '!')
        return MK_E_SYNTAX;
    for (i = 0; i < NPATH; i++) {
        c = (BYTE)s[i];
        if (i && (!c || c == '!' || c == '#' || c == '/' || c == '?' || c == '[' || c == '|' ||
                  c == ',' || c == ';' || c == ' ')) {
            buf[i] = 0;
            if (!n && (!c || c == '!'))
                n = i;                          /* Vorgabe: bis zum ersten */
            CreateFileMoniker(buf, (void FAR * FAR *)&m);
            if (m && (rot_find(m) >= 0 || file_there(buf)))
                n = i;                          /* der laengste gilt       */
            m_rel(m);
            m = 0;
            if (!s[i])
                break;
        }
        buf[i] = s[i];
    }
    if (!n)
        return MK_E_SYNTAX;
    fmemcpy(buf, s, n);
    buf[n] = 0;
    *used = n;
    return CreateFileMoniker(buf, (void FAR * FAR *)pm);
}
/* Name nur nach der Schreibweise zerlegen, ohne die Objekte zu fragen */
static HRES split_name(LPCSTR s, WORD FAR *used, PUNK FAR *pm)
{
    HRES r = file_part(s, used, pm);
    if (!r && (r = add_items(pm, s + *used, used)) != 0) {
        m_rel(*pm);
        *pm = 0;
    }
    return r;
}
/* "@ProgID..." : das Klassenobjekt zerlegt den ganzen Namen */
static HRES prog_part(LPCSTR s, PUNK bc, WORD FAR *used, PUNK FAR *pm)
{
    char id[40];
    GUID16 c, g;
    PUNK o = 0;
    DWORD e = 0;
    WORD i;
    HRES r;
    for (i = 0; i < sizeof(id) - 1 && s[i + 1] && s[i + 1] != '!' && s[i + 1] != ':'; i++)
        id[i] = s[i + 1];
    id[i] = 0;
    if (!i || CLSIDFromString(id, (GUID16 FAR *)&c))
        return MK_E_SYNTAX;
    mkiid((GUID16 FAR *)&g, IID_IPARSEDN);
    if ((r = CoGetClassObject((GUID16 FAR *)&c, 5L, 0, (GUID16 FAR *)&g, (void FAR * FAR *)&o)) != 0)
        return r;
    r = ask_parse(o, bc, s, (DWORD FAR *)&e, pm);
    *used = (WORD)e;
    return r;
}
HRES API MkParseDisplayName(PUNK bc, LPCSTR s, DWORD FAR *eaten, void FAR * FAR *pm)
{
    PUNK cur = 0, nx, x, b = bc;
    WORD i = 0, w[12];
    DWORD e;
    HRES r;
    if (eaten)
        *eaten = 0;
    if (!pm)
        return E_INVALIDARG;
    *pm = 0;
    if (!s || !s[0])
        return MK_E_SYNTAX;
    if (!b && (r = CreateBindCtx(0, (void FAR * FAR *)&b)) != 0)
        return r;
    r = s[0] == '@' ? prog_part(s, b, &i, &cur) : file_part(s, &i, &cur);
    while (!r && s[i]) {
        LPCSTR q = s + i;
        nx = x = 0;
        e = 0;
        w[2] = OFFOF(b); w[3] = SELOF(b);
        w[4] = 0; w[5] = 0;
        w[6] = OFFOF(q); w[7] = SELOF(q);
        w[8] = OFFOF(&e); w[9] = SELOF(&e);
        w[10] = OFFOF(&nx); w[11] = SELOF(&nx);
        if (ole_meth(cur, 21, 12, w) || !nx) {  /* Objekt kann es nicht    */
            r = add_items(&cur, q, &i);
            break;
        }
        r = CreateGenericComposite(cur, nx, (void FAR * FAR *)&x);
        m_rel(nx);
        if (r)
            break;
        m_rel(cur);
        cur = x;
        i += (WORD)e;
    }
    if (!bc)
        m_rel(b);
    if (eaten)
        *eaten = i;
    if (r) {
        m_rel(cur);
        return r;
    }
    *pm = cur;
    return S_OK;
}

HRES API MonikerRelativePathTo(PUNK a, PUNK b, void FAR * FAR *pp, BOOL dummy)
{
    (void)a; (void)dummy;
    if (!pp)
        return E_INVALIDARG;
    *pp = b;
    m_add(b);
    return MK_S_HIM;
}
HRES API MonikerCommonPrefixWith(PUNK a, PUNK b, void FAR * FAR *pp)
{
    WORD w[6];
    if (!pp || !a || !b)
        return E_INVALIDARG;
    *pp = 0;
    /* nur fuer Verbunde gedacht: zwei einfache verschiedene haben fuer sie
       nichts gemeinsam */
    if (mksys(a) != K_COMP && mksys(b) != K_COMP) {
        w[2] = OFFOF(b); w[3] = SELOF(b);
        if (ole_meth(a, 13, 4, w) != S_OK)
            return MK_E_NOPREFIX;
    }
    w[2] = OFFOF(b); w[3] = SELOF(b);
    w[4] = OFFOF(pp); w[5] = SELOF(pp);
    return ole_meth(a, 18, 6, w);
}

/* IPersistStream-Objekt: CLSID, dann seine Daten */
HRES API Ole2SaveToStream(PUNK ps, PUNK st)
{
    GUID16 c;
    WORD w[5];
    HRES r;
    if (!ps || !st)
        return E_INVALIDARG;
    w[2] = OFFOF(&c); w[3] = SELOF(&c);
    if ((r = ole_meth(ps, 3, 4, w)) != 0)
        return r;
    if ((r = WriteClassStm(st, &c)) != 0)
        return r;
    w[2] = OFFOF(st); w[3] = SELOF(st);
    w[4] = 1;
    return ole_meth(ps, 6, 5, w);
}
HRES API Ole2LoadFromStream(PUNK st, const GUID16 FAR *iid, void FAR * FAR *pv)
{
    GUID16 c, g;
    PUNK o = 0;
    WORD w[6];
    HRES r;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if ((r = ReadClassStm(st, &c)) != 0)
        return r;
    if (!c.d2 && !c.d3 && c.d4[0] == 0xC0 && c.d4[7] == 0x46
        && (c.d1 == 0x303 || c.d1 == 0x304 || c.d1 == 0x305 || c.d1 == 0x309))
        o = mk_new(c.d1 == 0x303 ? K_FILE : c.d1 == 0x304 ? K_ITEM : c.d1 == 0x305 ? K_ANTI : K_COMP);
    else {
        mkiid((GUID16 FAR *)&g, IID_IPERSISTSTM);
        if ((r = CoCreateInstance(&c, 0, 7L, (GUID16 FAR *)&g, (void FAR * FAR *)&o)) != 0)
            return r;
    }
    if (!o)
        return E_OUTOFMEMORY;
    w[2] = OFFOF(st); w[3] = SELOF(st);
    r = ole_meth(o, 5, 4, w);                   /* Load */
    if (!r) {
        w[2] = OFFOF(iid); w[3] = SELOF(iid);
        w[4] = OFFOF(pv); w[5] = SELOF(pv);
        r = ole_meth(o, 0, 6, w);
    }
    m_rel(o);
    return r;
}

#define FP(f) ((void (__far *)())(f))
static void (__far * const __far vt_bc[])() = {
    FP(bc_qi), FP(bc_add), FP(bc_rel), FP(bc_regbound), FP(bc_revbound), FP(bc_relall),
    FP(bc_setopt), FP(bc_getopt), FP(bc_rot), FP(bc_regparam), FP(bc_getparam),
    FP(bc_enumparam), FP(bc_revparam)
};
static void (__far * const __far vt_rot[])() = {
    FP(rot_qi), FP(rot_one1), FP(rot_one1), FP(rot_reg), FP(rot_rev), FP(rot_isrun),
    FP(rot_getobj), FP(rot_note), FP(rot_time), FP(rot_enum)
};
static void (__far * const __far vt_mk[])() = {
    FP(mk_qi), FP(mk_add), FP(mk_rel), FP(mk_class), FP(mk_dirty), FP(mk_load), FP(mk_save),
    FP(mk_sizemax), FP(mk_bind), FP(mk_bindstg), FP(mk_reduce), FP(mk_compose), FP(mk_enum),
    FP(mk_equal), FP(mk_hash), FP(mk_isrun), FP(mk_time), FP(mk_inverse), FP(mk_prefix),
    FP(mk_relpath), FP(mk_dname), FP(mk_parse), FP(mk_sys)
};
static void (__far * const __far vt_em[])() = {
    FP(em_qi), FP(em_add), FP(em_rel), FP(em_next), FP(em_skip), FP(em_reset), FP(em_clone)
};
static const void __far *em_vtp(void) { return (const void __far *)vt_em; }
static const void __far *bc_vtp(void) { return (const void __far *)vt_bc; }
static const void __far *rot_vtp(void) { return (const void __far *)vt_rot; }
static const void __far *mk_vtp(void) { return (const void __far *)vt_mk; }
