/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE 2 Stufe 2: Querruf zwischen Win16-Tasks.
 *
 * Unter Windows 3.1 laufen Container und Server als eigene Tasks; OLE 2
 * ruft Methoden eines Objekts aus einer anderen Task ueber LRPC (Nach-
 * richten zwischen den Tasks). Hier liegen alle Win16-Tasks in einem
 * Adressraum (GUI.EXE), Zeiger gelten ueberall - nur muss eine Methode auf
 * dem Stapel der Task laufen, der das Objekt gehoert (Win16-Programme
 * setzen SS = DS voraus). Ein Stellvertreter (struct px) haelt das echte
 * Objekt und dessen Task; jede Methode legt einen Auftrag (struct xc) in
 * die Schlange der Ziel-Task und wartet, wie SendMessage an eine andere
 * Task (user.c): die Ziel-Task fuehrt ihn in GetMessage/PeekMessage oder in
 * ihrer eigenen Warteschleife aus. Auftraege schachteln sich (Server ruft
 * waehrend eines Aufrufs die Client-Site des Containers, die wieder den
 * Server ruft - SaveObject -> IPersistStorage::Save).
 *
 * Schnittstellen in einer Tabelle wie die Proxy/Stub-Beschreibung von
 * OLE 2 (Zahl der Argumentworte je Methode, Schnittstellen unter den
 * Argumenten): Zeiger auf Objekte einer anderen Task bekommen selbst einen
 * Stellvertreter, Objekte der GUI selbst (Speicher, Stroeme, IMalloc,
 * Handler) laufen in jeder Task und bleiben, wie sie sind. In-Place-
 * Schnittstellen gibt es ueber Task-Grenzen nicht: der Server bearbeitet
 * dann im eigenen Fenster (wie OLE 2 bei Containern ohne In-Place).
 *
 * Methodenfolge und Argumente nach dem OLE-2-SDK (16 Bit), nachgelesen in
 * Wine-20020228 include/wine/obj_*.h (X11-Lizenz). Code eigen; Wines
 * rpc.c/marshal.c ist dort nur Geruest.
 */
#include "gui.h"
#include "ole2.h"

#define RPC_E_SERVER_DIED 0x80010007UL
#define NXW 24                                  /* Worte: this + Argumente */

/* ---- Auftraege ---- */
struct xc {
    struct xc FAR *next;
    PUNK  o;                                    /* echtes Objekt          */
    WORD  k, nw;
    BYTE  state;                                /* 1 offen, 3 laeuft, 2 fertig */
    int   me;                                   /* Task des Rufers        */
    WORD  nr;                                   /* gegen Verwechslung     */
    DWORD res;
    WORD  w[NXW];
};
static struct xc FAR * __far xq[NWT];           /* Schlange je Task       */
                                                /* ole_xpend[]: user.c   */
static WORD __far xnr;

/* Ziel-Task: offene Auftraege ausfuehren (user.c process_sent) */
void ole_xserve(int t)
{
    struct xc FAR *x, FAR *y;
    WORD nr;
    DWORD r;
    if (t < 0 || t >= NWT)
        return;
    while (ole_xpend[t]) {
        for (x = xq[t]; x && x->state != 1; x = x->next)
            ;
        if (!x) {
            ole_xpend[t] = 0;
            break;
        }
        x->state = 3;
        ole_xpend[t]--;
        nr = x->nr;
        r = ole_meth(x->o, x->k, x->nw, x->w);
        /* der Auftrag liegt auf dem Stapel des Rufers: endete der waehrend-
           dessen, steht er nicht mehr in der Schlange (ole_xtask_end) */
        for (y = xq[t]; y && (y != x || y->nr != nr); y = y->next)
            ;
        if (y) {
            y->res = r;
            y->state = 2;
        }
    }
}
static void xq_unlink(int t, struct xc FAR *x)
{
    struct xc FAR * FAR *pp;
    for (pp = &xq[t]; *pp; pp = &(*pp)->next)
        if (*pp == x) {
            *pp = x->next;
            return;
        }
}
static int alive(int t)
{
    return t >= 0 && t < NWT && wt[t].used && wt[t].state != WT_DEAD;
}
/* Methode k von o in Task t ausfuehren (w[2..nw-1] Argumente) */
static DWORD xcall(int t, PUNK o, WORD k, WORD nw, const WORD FAR *a)
{
    struct xc x;                                /* auf unserem Stapel - wir warten */
    WORD i;
    int me = cur_task;
    if (me == t)
        goto direkt;
    if (!alive(t))
        return RPC_E_SERVER_DIED;
    if (me < 0)                                 /* aus der Hauptschleife: kein */
        return RPC_E_SERVER_DIED;               /* Warten moeglich             */
    x.o = o;
    x.k = k;
    x.nw = nw;
    x.res = 0;
    x.me = me;
    x.nr = ++xnr;
    for (i = 2; i < nw; i++)
        x.w[i] = a[i - 2];
    x.state = 1;
    x.next = xq[t];
    xq[t] = (struct xc FAR *)&x;
    ole_xpend[t]++;
    while (x.state != 2) {
        if (!alive(t)) {
            if (x.state == 1 && ole_xpend[t])
                ole_xpend[t]--;
            xq_unlink(t, (struct xc FAR *)&x);
            return RPC_E_SERVER_DIED;
        }
        if (ole_xpend[me])                      /* Rueckruf an uns waehrend */
            ole_xserve(me);                     /* wir warten               */
        else
            user_sent_wait(me);                 /* gesendete Nachrichten, abgeben */
    }
    xq_unlink(t, (struct xc FAR *)&x);
    return x.res;
direkt:
    {
        WORD w[NXW];
        for (i = 2; i < nw; i++)
            w[i] = a[i - 2];
        return ole_meth(o, k, nw, w);
    }
}

/* Methode k von o in der Task t (Objekte des Containers aus dem
   Standard-Handler, gui/oledh.c - der laeuft auch in der Task des Servers,
   wenn der seine Advise-Senke ruft); a = Argumente ohne this */
DWORD ole_tcall(int t, PUNK o, WORD k, WORD nw, const WORD FAR *a)
{
    return xcall(t, o, k, nw, a);
}

/* ---- Beschreibung der Schnittstellen ----
   je Schnittstelle: Nummer (IID {0000nnnn-0000-0000-C000-000000000046}),
   Zahl der Methoden ab 3, Argumentworte je Methode (ohne this) und die
   Argumente, die Objekte sind */
#define A_IN    1                               /* Objekt hinein          */
#define A_OUT   2                               /* Zeiger auf Zeiger heraus */
#define A_OUTR  3                               /* heraus, IID im Wort iid */
#define A_MOUT  4                               /* STGMEDIUM heraus       */
#define A_MIN   5                               /* STGMEDIUM hinein       */
#define A_AOUT  6                               /* Feld von Zeigern heraus (Next) */
#define A_MLOAN 7                               /* STGMEDIUM hinein, Empfaenger
                                                   bekommt eine eigene Kopie */
struct parg { BYTE m, kind, wd; WORD iid; };    /* iid bei A_OUTR: Wort der riid */
struct ifd { WORD iid; BYTE n; const BYTE __far *nw; const struct parg __far *pa; BYTE np; };

static const BYTE __far nw_cf[] = { 6, 1 };
static const struct parg __far pa_cf[] = { { 3, A_OUTR, 4, 2 } };
/* IOleObject 3..23 */
static const BYTE __far nw_oo[] = { 2, 2, 4, 2, 4, 6, 5, 4, 11, 2, 0, 0, 2, 4, 4, 4, 4, 2,
                                    2, 4, 2 };
static const struct parg __far pa_oo[] = {
    { 3, A_IN, 0, 0x118 }, { 4, A_OUT, 0, 0x118 }, { 7, A_IN, 2, 0x0F }, { 8, A_OUT, 4, 0x0F },
    { 9, A_IN, 0, 0x10E }, { 10, A_OUT, 2, 0x10E }, { 11, A_IN, 4, 0x118 }, { 12, A_OUT, 0, 0x104 },
    { 19, A_IN, 0, 0x10F }, { 21, A_OUT, 0, 0x105 }
};
/* IDataObject 3..11 */
static const BYTE __far nw_do[] = { 4, 4, 2, 4, 5, 4, 8, 2, 2 };
static const struct parg __far pa_do[] = {
    { 3, A_MOUT, 2, 0 }, { 4, A_MIN, 2, 0 }, { 7, A_MIN, 2, 0 }, { 8, A_OUT, 2, 0x103 },
    { 9, A_IN, 4, 0x10F }, { 11, A_OUT, 0, 0x105 }
};
/* IAdviseSink 3..7, IAdviseSink2 + 8 */
static const BYTE __far nw_as[] = { 4, 4, 2, 0, 0, 2 };
static const struct parg __far pa_as[] = { { 3, A_MLOAN, 2, 0 }, { 5, A_IN, 0, 0x0F }, { 8, A_IN, 0, 0x0F } };
/* IOleClientSite 3..8 */
static const BYTE __far nw_cs[] = { 0, 6, 2, 0, 1, 0 };
static const struct parg __far pa_cs[] = { { 4, A_OUT, 4, 0x0F }, { 5, A_OUT, 0, 0x11B } };
/* IViewObject 3..8, IViewObject2 + 9 */
static const BYTE __far nw_vo[] = { 18, 10, 6, 2, 6, 6, 8 };
static const struct parg __far pa_vo[] = { { 7, A_IN, 4, 0x10F }, { 8, A_OUT, 4, 0x10F } };
/* IPersist 3, IPersistStorage 3..9, IPersistFile 3..8, IPersistStream 3..7 */
static const BYTE __far nw_pe[] = { 2 };
static const BYTE __far nw_ps[] = { 2, 0, 2, 2, 3, 2, 0 };
static const struct parg __far pa_ps[] = {
    { 5, A_IN, 0, 0x0B }, { 6, A_IN, 0, 0x0B }, { 7, A_IN, 0, 0x0B }, { 8, A_IN, 0, 0x0B }
};
static const BYTE __far nw_pf[] = { 2, 0, 4, 3, 2, 2 };
static const BYTE __far nw_pm[] = { 2, 0, 2, 3, 2 };
static const struct parg __far pa_pm[] = { { 5, A_IN, 0, 0x0C }, { 6, A_IN, 0, 0x0C } };
/* IRunnableObject 3..7 */
static const BYTE __far nw_ro[] = { 2, 2, 0, 2, 1 };
static const struct parg __far pa_ro[] = { { 4, A_IN, 0, 0x0E } };
/* IOleContainer 3..5, IOleItemContainer + 6..8 */
static const BYTE __far nw_oc[] = { 8, 4, 1, 10, 8, 2 };
static const struct parg __far pa_oc[] = {
    { 3, A_IN, 0, 0x0E }, { 3, A_OUT, 6, 0x0F }, { 4, A_OUT, 2, 0x100 },
    { 6, A_IN, 4, 0x0E }, { 6, A_OUTR, 8, 6 }, { 7, A_IN, 2, 0x0E }, { 7, A_OUTR, 6, 4 }
};
/* IDropTarget 3..6 */
static const BYTE __far nw_dt[] = { 10, 8, 0, 10 };
static const struct parg __far pa_dt[] = { { 3, A_IN, 0, 0x10E }, { 6, A_IN, 0, 0x10E } };
/* IEnum*: Next, Skip, Reset, Clone */
/* In-Place: IOleWindow 114, IOleInPlaceObject 113, -ActiveObject 117,
   -UIWindow 115, -Frame 116, -Site 119 (HWND/HMENU/BOOL je ein Wort,
   SIZE zwei, Zeiger zwei) */
static const BYTE __far nw_ow[] = { 2, 1, 0, 0, 4, 0 };
static const BYTE __far nw_ao[] = { 2, 1, 2, 1, 1, 5, 1 };
static const struct parg __far pa_ao[] = { { 8, A_IN, 2, 0x115 } };
static const BYTE __far nw_fr[] = { 2, 1, 2, 2, 2, 4, 3, 3, 1, 2, 1, 3 };
static const struct parg __far pa_uw[] = { { 8, A_IN, 0, 0x117 } };
static const BYTE __far nw_si[] = { 2, 1, 0, 0, 0, 10, 2, 1, 0, 0, 0, 2 };
static const struct parg __far pa_si[] = { { 8, A_OUT, 0, 0x116 }, { 8, A_OUT, 2, 0x115 } };

static const BYTE __far nw_en[] = { 6, 2, 0, 2 };
static const struct parg __far pa_eu[] = { { 3, A_AOUT, 2, 0x000 }, { 6, A_OUT, 0, 0x100 } };
static const struct parg __far pa_em[] = { { 3, A_AOUT, 2, 0x00F }, { 6, A_OUT, 0, 0x102 } };
static const struct parg __far pa_ef[] = { { 6, A_OUT, 0, 0x103 } };
static const struct parg __far pa_ev[] = { { 6, A_OUT, 0, 0x104 } };
static const struct parg __far pa_ed[] = { { 6, A_OUT, 0, 0x105 } };

#define D(i, n, a, c) { i, n, a, c, sizeof(c) / sizeof(struct parg) }
#define DN(i, n, a)   { i, n, a, 0, 0 }
static const struct ifd __far ifs[] = {
    DN(0x000, 0, nw_pe),
    D(0x001, 2, nw_cf, pa_cf),
    D(0x112, 21, nw_oo, pa_oo),
    D(0x10E, 9, nw_do, pa_do),
    D(0x10F, 5, nw_as, pa_as),
    D(0x125, 6, nw_as, pa_as),
    D(0x118, 6, nw_cs, pa_cs),
    D(0x10D, 6, nw_vo, pa_vo),
    D(0x127, 7, nw_vo, pa_vo),
    DN(0x10C, 1, nw_pe),
    D(0x10A, 7, nw_ps, pa_ps),
    DN(0x10B, 6, nw_pf),
    D(0x109, 5, nw_pm, pa_pm),
    D(0x126, 5, nw_ro, pa_ro),
    D(0x11A, 1, nw_oc, pa_oc),                  /* IParseDisplayName */
    D(0x11B, 3, nw_oc, pa_oc),
    D(0x11C, 6, nw_oc, pa_oc),
    D(0x100, 4, nw_en, pa_eu),
    D(0x102, 4, nw_en, pa_em),
    D(0x103, 4, nw_en, pa_ef),
    D(0x104, 4, nw_en, pa_ev),
    D(0x105, 4, nw_en, pa_ed),
    D(0x122, 4, nw_dt, pa_dt),
    DN(0x114, 2, nw_ow),
    DN(0x113, 6, nw_ow),
    D(0x117, 7, nw_ao, pa_ao),
    D(0x115, 6, nw_fr, pa_uw),
    D(0x116, 12, nw_fr, pa_uw),
    D(0x119, 12, nw_si, pa_si),
};
#define NIFS (sizeof(ifs) / sizeof(ifs[0]))
static const struct ifd __far *ifd_of(WORD iid)
{
    WORD i;
    for (i = 0; i < NIFS; i++)
        if (ifs[i].iid == iid)
            return &ifs[i];
    return 0;
}
/* Nummer einer Standard-IID, sonst FFFFh */
static WORD iid_num(const GUID16 FAR *r)
{
    if (!r || r->d2 || r->d3 || r->d4[0] != 0xC0 || r->d4[1] || r->d4[2] || r->d4[3] || r->d4[4]
        || r->d4[5] || r->d4[6] || r->d4[7] != 0x46 || r->d1 > 0xFFFFUL)
        return 0xFFFF;
    return (WORD)r->d1;
}

/* ---- Stellvertreter ---- */
struct px {
    const void __far *vt;
    WORD  refs;
    WORD  iid;
    int   task;                                 /* Task des echten Objekts */
    PUNK  real;
    struct px FAR *next;
};
typedef struct px FAR *PX;
static PX pxl;                                  /* alle Stellvertreter     */
static const void __far *px_vtp(void);
#define IS_PX(o) (*(const void __far * FAR *)(o) == px_vtp())

const void __far * __far ole_w32vt;             /* Objekte von 32-Bit-Program-
                                                   men (gui/w32ole.c)     */
/* gehoert das Objekt der GUI selbst (laeuft in jeder Task)? */
static int neutral(PUNK o)
{
    void FAR * FAR *vt = *(void FAR * FAR * FAR *)o;
    return (const void __far *)vt != ole_w32vt && gui_code(SELOF(vt[0]));
}
static DWORD px_rel(PX p);
/* Objekt o der Task t fuer die Task `fuer` nutzbar machen. out: der
   Zeiger traegt eine Referenz (Ausgabe), sonst Eingabe - dann zaehlt
   *tmp, ob ein Stellvertreter nach dem Aufruf wieder freizugeben ist */
static PUNK wrap(PUNK o, int t, WORD iid, int fuer, int out, int FAR *tmp)
{
    PX p;
    if (tmp)
        *tmp = 0;
    if (!o || t == fuer || t < 0 || neutral(o))
        return o;
    if (IS_PX(o)) {
        p = (PX)o;
        if (p->task != fuer)                    /* Objekt einer dritten Task */
            return o;
        if (out) {                              /* zurueck zu seiner Task:   */
            WORD w2[2];                         /* Referenz auf das echte    */
            ole_meth(p->real, 1, 2, w2);
            o = p->real;
            px_rel(p);
            return o;
        }
        return p->real;
    }
    if (!ifd_of(iid)) {
        glogfn("OLE: kein Querruf fuer Schnittstelle ", iid);
        return 0;
    }
    for (p = pxl; p; p = p->next)
        if (p->real == o && p->iid == iid && p->task == t)
            break;
    if (p) {
        p->refs++;
        if (out)                                /* die mitgebrachte Referenz */
            xcall(t, o, 2, 2, 0);               /* haelt schon p             */
    } else {
        p = (PX)ole_malloc(sizeof(struct px));
        if (!p)
            return 0;
        p->vt = px_vtp();
        p->refs = 1;
        p->iid = iid;
        p->task = t;
        p->real = o;
        p->next = pxl;
        pxl = p;
        if (!out)                               /* eigene Referenz holen     */
            xcall(t, o, 1, 2, 0);
    }
    if (!out && tmp)
        *tmp = 1;
    return (PUNK)p;
}
static void unlink_px(PX p)
{
    PX FAR *pp;
    for (pp = &pxl; *pp; pp = &(*pp)->next)
        if (*pp == p) {
            *pp = p->next;
            return;
        }
}

/* Objekt eines anderen Task (aus CoGetClassObject) fuer den Aufrufer */
PUNK ole_xwrap(PUNK o, int t, const GUID16 FAR *iid)
{
    return wrap(o, t, iid_num(iid), cur_task, 1, 0);
}

/* QueryInterface auf o in Task t, Ergebnis fuer den Aufrufer */
HRES ole_xqi(PUNK o, int t, const GUID16 FAR *iid, void FAR * FAR *pv)
{
    WORD a[4];
    DWORD r;
    WORD n = iid_num(iid);
    *pv = 0;
    a[0] = OFFOF(iid); a[1] = SELOF(iid); a[2] = OFFOF(pv); a[3] = SELOF(pv);
    if (t == cur_task || t < 0)
        return xcall(cur_task, o, 0, 6, a);
    if (n == 0xFFFF || !ifd_of(n))
        return E_NOINTERFACE;
    r = xcall(t, o, 0, 6, a);
    if (r & 0x80000000UL)
        return r;
    *pv = wrap(*pv, t, n, cur_task, 1, 0);
    return *pv ? S_OK : E_NOINTERFACE;
}

#define FARG(a, i) ((void FAR *)MAKELONG((a)[i], (a)[(i) + 1]))
/* STGMEDIUM: tymed DWORD, Handle/Zeiger DWORD, pUnkForRelease */
static int med_wrap(WORD FAR *m, int t, int fuer, int out, PUNK FAR *tl, int nt)
{
    DWORD ty;
    PUNK o;
    int tmp;
    if (!m)
        return nt;
    ty = MAKELONG(m[0], m[1]);
    if (ty == 4 || ty == 8) {                   /* TYMED_ISTREAM/ISTORAGE */
        o = wrap((PUNK)MAKELONG(m[2], m[3]), t, ty == 4 ? 0x0C : 0x0B, fuer, out, &tmp);
        m[2] = OFFOF(o);
        m[3] = SELOF(o);
        if (tmp && nt < 8)
            tl[nt++] = o;
    }
    if (m[4] || m[5]) {
        o = wrap((PUNK)MAKELONG(m[4], m[5]), t, 0, fuer, out, &tmp);
        m[4] = OFFOF(o);
        m[5] = SELOF(o);
        if (tmp && nt < 8)
            tl[nt++] = o;
    }
    return nt;
}

/* Leihgaben: OnDataChange bekommt wie unter OLE 2 (LRPC kopiert die
   Daten in den anderen Prozess) eine eigene Kopie von HGLOBAL bzw.
   METAFILEPICT samt Metadatei, die der Querruf danach freigibt. Word 6
   gibt die Metadatei aus OnDataChange selbst frei - GlobalFree tilgt
   dann den Eintrag (ole_unloan). Vorher teilten sich Excel und Word
   denselben Block: Word gab ihn frei, Excels ReleaseStgMedium danach
   noch einmal, und traf, was inzwischen dort lag (Bitmap, Strom ->
   Schutzverletzung nach Esc bei Excel In-Place in Word) */
#define NLN 8
static WORD __far ln[NLN];
static BYTE __far nln;
void ole_unloan(WORD h)
{
    BYTE i;
    for (i = 0; i < nln; i++)
        if (ln[i] && (ln[i] | 7) == (h | 7))
            ln[i] = 0;
}
static WORD ln_dup(WORD h)
{
    DWORD n;
    WORD d;
    if (!h || nln >= NLN || (n = GlobalSize(h)) == 0 || (d = GlobalAlloc(0x2042, n)) == 0)
        return 0;
    hmemcpy((void FAR *)GlobalLock(d), (void FAR *)GlobalLock(h), n);
    ln[nln++] = d;
    return d;
}
static void med_loan(const WORD FAR *m, WORD FAR *c)
{
    WORD i, d, FAR *mp;
    for (i = 0; i < 6; i++)
        c[i] = m[i];
    if (m[4] || m[5] || m[1])                   /* pUnkForRelease: teilen */
        return;
    if (m[0] == 1 && (d = ln_dup(m[2])) != 0)   /* TYMED_HGLOBAL          */
        c[2] = d;
    else if (m[0] == 32 && (d = ln_dup(m[2])) != 0) {   /* TYMED_MFPICT   */
        c[2] = d;
        mp = (WORD FAR *)GlobalLock(d);
        if (mp[3] && (i = ln_dup(mp[3])) != 0)
            mp[3] = i;
        else
            mp[3] = 0;
    }
}

static DWORD px_do(PX p, WORD k, WORD FAR *a)
{
    const struct ifd __far *d = ifd_of(p->iid);
    WORD nw, i, w[NXW], lm[6];
    int me = cur_task, nt = 0, tmp;
    BYTE lb = nln;
    PUNK tl[8];
    DWORD r;
    if (k == 0) {                               /* QueryInterface        */
        GUID16 FAR *riid = (GUID16 FAR *)FARG(a, 0);
        void FAR * FAR *pv = (void FAR * FAR *)FARG(a, 2);
        WORD n = iid_num(riid);
        if (!pv)
            return E_INVALIDARG;
        *pv = 0;
        if (n == p->iid) {
            p->refs++;
            *pv = p;
            return S_OK;
        }
        if (n == 0xFFFF || !ifd_of(n))          /* eigene: nicht ueber     */
            return E_NOINTERFACE;               /* Task-Grenzen            */
        r = xcall(p->task, p->real, 0, 6, a);
        if (r & 0x80000000UL)
            return r;
        *pv = wrap(*pv, p->task, n, me, 1, 0);
        return *pv ? S_OK : E_NOINTERFACE;
    }
    if (k == 1)
        return ++p->refs;
    if (k == 2)
        return px_rel(p);
    if (!d || k - 3 >= d->n)
        return E_NOTIMPL;
    p->refs++;                                  /* der Ruf selbst haelt den
                                                   Stellvertreter: das Pro-
                                                   gramm darf ihn waehrend
                                                   des Rufs freigeben      */
    nw = 2 + d->nw[k - 3];
    for (i = 0; i + 2 < nw; i++)
        w[i] = a[i];
    for (i = 0; i < d->np; i++) {               /* Objekte hinein */
        const struct parg __far *q = &d->pa[i];
        if (q->m != k)
            continue;
        if (q->kind == A_IN) {
            PUNK o = wrap((PUNK)FARG(w, q->wd), me, q->iid, p->task, 0, &tmp);
            w[q->wd] = OFFOF(o);
            w[q->wd + 1] = SELOF(o);
            if (tmp && nt < 8)
                tl[nt++] = o;
        } else if (q->kind == A_MIN && FARG(w, q->wd)) {
            fmemcpy(lm, FARG(w, q->wd), sizeof(lm));    /* das Medium des Rufers */
            w[q->wd] = OFFOF((WORD FAR *)lm);           /* behaelt seine Zeiger  */
            w[q->wd + 1] = SELOF((WORD FAR *)lm);
            nt = med_wrap(lm, me, p->task, 0, tl, nt);
        } else if (q->kind == A_MLOAN && FARG(w, q->wd)) {
            med_loan((WORD FAR *)FARG(w, q->wd), lm);
            w[q->wd] = OFFOF((WORD FAR *)lm);
            w[q->wd + 1] = SELOF((WORD FAR *)lm);
            nt = med_wrap(lm, me, p->task, 0, tl, nt);
        }
    }
    r = xcall(p->task, p->real, k, nw, w);
    while (nln > lb)                            /* Leihgaben zurueck      */
        if (ln[--nln])
            GlobalFree(ln[nln]);
    if (w16_trace) {                            /* GUITRACE: jeder Querruf */
        static const char __far s_x[] = "OLE-Querruf Schnittstelle ",
            __far s_k[] = "  Methode ", __far s_r[] = "  Ergebnis (oben) ";
        glogfn(s_x, p->iid);
        glogfn(s_k, k);
        glogfn(s_r, HIWORD(r));
    }
    while (nt)                                  /* Stellvertreter der Eingaben */
        px_rel((PX)tl[--nt]);
    if (r & 0x80000000UL) {
        px_rel(p);
        return r;
    }
    for (i = 0; i < d->np; i++) {               /* Objekte heraus */
        const struct parg __far *q = &d->pa[i];
        void FAR * FAR *pv;
        if (q->m != k)
            continue;
        pv = (void FAR * FAR *)FARG(w, q->wd);
        if (q->kind == A_OUT && pv)
            *pv = wrap(*pv, p->task, q->iid, me, 1, 0);
        else if (q->kind == A_OUTR && pv)
            *pv = wrap(*pv, p->task, iid_num((GUID16 FAR *)FARG(w, q->iid)), me, 1, 0);
        else if (q->kind == A_MOUT)
            med_wrap((WORD FAR *)pv, p->task, me, 1, tl, 0);
        else if (q->kind == A_AOUT && pv) {     /* Next(celt, rgelt, pceltFetched) */
            DWORD n = MAKELONG(w[0], w[1]), FAR *got = (DWORD FAR *)FARG(w, 4);
            WORD j;
            if (got)
                n = *got;
            for (j = 0; j < (WORD)n && j < 64; j++)
                pv[j] = wrap(pv[j], p->task, p->iid == 0x102 ? 0x0F : 0x000, me, 1, 0);
        }
    }
    px_rel(p);
    return r;
}

static DWORD px_rel(PX p)
{
    if (--p->refs)
        return p->refs;
    unlink_px(p);
    if (p->task >= 0)
        xcall(p->task, p->real, 2, 2, 0);
    ole_mfree(p);
    return 0;
}

/* 24 Methoden-Einspruenge: Argumente liegen hinter this auf dem Stapel */
#define PXF(n) static DWORD APIC px##n(PX p, WORD a) { return px_do(p, n, (WORD FAR *)&a); }
PXF(0) PXF(1) PXF(2) PXF(3) PXF(4) PXF(5) PXF(6) PXF(7) PXF(8) PXF(9) PXF(10) PXF(11)
PXF(12) PXF(13) PXF(14) PXF(15) PXF(16) PXF(17) PXF(18) PXF(19) PXF(20) PXF(21) PXF(22) PXF(23)
#define FP(f) ((void (__far *)())(f))
static void (__far * const __far px_vt[])() = {
    FP(px0), FP(px1), FP(px2), FP(px3), FP(px4), FP(px5), FP(px6), FP(px7), FP(px8), FP(px9),
    FP(px10), FP(px11), FP(px12), FP(px13), FP(px14), FP(px15), FP(px16), FP(px17), FP(px18),
    FP(px19), FP(px20), FP(px21), FP(px22), FP(px23)
};
static const void __far *px_vtp(void) { return (const void __far *)px_vt; }

/* Task endet: ihre Auftraege und Stellvertreter auf ihre Objekte gelten
   nicht mehr (Aufrufe melden RPC_E_SERVER_DIED, Release gibt nur frei) */
void ole_xtask_end(int t)
{
    PX p;
    struct xc FAR *x, FAR * FAR *pp;
    int i;
    if (t < 0 || t >= NWT)
        return;
    /* wer auf sie wartet, bekommt seine Antwort; ihr Platz kann gleich
       wieder vergeben sein, dann merkte er es sonst nie */
    for (x = xq[t]; x; x = x->next) {
        x->res = RPC_E_SERVER_DIED;
        x->state = 2;
    }
    /* ihre eigenen Auftraege an andere liegen auf ihrem Stapel */
    for (i = 0; i < NWT; i++)
        for (pp = &xq[i]; i != t && *pp; )
            if ((x = *pp)->me == t) {
                if (x->state == 1 && ole_xpend[i])
                    ole_xpend[i]--;
                *pp = x->next;
            } else
                pp = &x->next;
    xq[t] = 0;
    ole_xpend[t] = 0;
    for (p = pxl; p; p = p->next)
        if (p->task == t)
            p->task = -1;
}
