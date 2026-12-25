/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OLE32.DLL - Uebersetzer zwischen den 16-Bit-Objekten von OLE 2 und denen
 * des Programms, in beide Richtungen nach einer Beschreibung.
 *
 * px: 16-Bit-Objekt fuer das Programm. Die Methodentabelle je Schnittstelle
 *     entsteht beim ersten Mal (kleine Stummel, alle rufen px_call).
 * Fuer Objekte des Programms legt gui/w32ole.c Stellvertreter an (OtWrap)
 * und ruft bei jeder Methode srv().
 *
 * Buchstaben, ein Argument des Programms je Buchstabe, wo nichts dabei steht:
 *   w WORD   l DWORD   q 64 Bit als Wert (zwei)   d SIZE als Wert (zwei)
 *   z entfaellt, 0     Zeiger, 0 erlaubt; klein hinein, gross heraus:
 *   s S Text  g G GUID  r R RECT  f F FORMATETC  y Y 8 Byte  x 16 Byte
 *   V 24 Byte hinein und heraus   Z 16 Byte ebenso   B DWORD ebenso
 *   L DWORD   W WORD/HWND   H WORD bleibt 16 Bit   K STATSTG   t MSG
 *   j O OLEINPLACEFRAMEINFO   A LOGPALETTE (immer 0)
 *   X Feld von GUIDs, Zahl im Argument davor
 *   b Daten hinein, P heraus, Laenge im naechsten Argument
 *   m M STGMEDIUM   n STGMEDIUM des Rufers, wird gefuellt   u SetData: der
 *   Empfaenger darf behalten (naechstes Argument)
 *   iXX IXX Schnittstelle XX   Q Schnittstelle nach dem letzten g
 *   E.  Next(n, Feld, Zahl) eines Aufzaehlers (drei); Art der Elemente
 * Vorn: . ohne Ergebnis bzw. unveraendert, , BOOL/WORD
 */
#include "ole.h"

#define E16_NOTIMPL 0x80000001UL

/* ---- Schnittstellen ---------------------------------------------------------- */
struct vt;
struct ifc { u8 code; const char *d; struct vt *vt; };
#define PERSIST "G"
#define OWIN "W/w"
#define UIWIN OWIN "/R/r/r/i97s"
#define IFENUM(k, c) "E" k "/l//I" c
#define VOBJ "llzzwwxxzz/llzzwA/llzL/l/lli8F/LLI8F"
#define CONT "i0EsLI0F/lI80/w"
#define CACHE "flL/l/I85/i8E/fuw"
#define SINK ".fm/.ll/.i0F/./."
static struct ifc ifs[] = {
    { 0x00, "" },
    { 0x01, "i00gQ/w" },
    { 0x0A, "qPlL/qblL//q/qql/qql/Kl" },
    { 0x0B, "slllI0C/szllI0C/slllI0B/si0BlzlI0B/lXzi0B/si0Bsl/l//lzlI0D/s/ss/syyy/g/ll/Kl" },
    { 0x0C, "PlL/blL/qlY/q/i0CqYY/l//qql/qql/Kl/I0C" },
    { 0x0D, IFENUM("S", "0D") },
    { 0x0E, "i00/i00//Z/Z/I10/si00/sI00/I81/s" },
    { 0x0F, PERSIST "//i0C/i0Cw/Y/i0Ei0FgQ/i0Ei0FgQ/i0ElzI0F/i0FwI0F/wI82/i0F/L/i0Ei0Fi0F/i0Ei0FY/I0F/"
            "i0FI0F/i0FI0F/i0Ei0FS/i0Ei0FsLI0F/L" },
    { 0x10, "li00i0FL/l/i0F/i0FI00/ly/i0FY/I82" },
    { 0x16, ".lwlz/.wll/.wll" },
    { 0x80, IFENUM("U", "80") },
    { 0x81, IFENUM("s", "81") },
    { 0x82, IFENUM("M", "82") },
    { 0x83, IFENUM("F", "83") },
    { 0x84, IFENUM("V", "84") },
    { 0x85, IFENUM("D", "85") },
    { 0x89, PERSIST "//i0C/i0Cw/Y" },
    { 0x8A, PERSIST "//i0B/i0B/i0Bw/i0B/" },
    { 0x8B, PERSIST "//sl/sw/s/S" },
    { 0x8C, PERSIST },
    { 0x8D, VOBJ },
    { 0x8E, "fM/fn/f/fF/fuw/lI83/fli8FL/l/I85" },
    { 0x8F, SINK },
    { 0x90, "i8Efli8FL/l/I85/i8Ell" },
    { 0x91, "i8FL/l/I85/i0F//" },
    { 0x92, "i98/I98/ss/l/li0F/llI0F/i8Ewl/lI8E/lti98lwr/I84///G/lS/ly/lY/i8FL/l/I85/lL/z" },
    { 0x93, OWIN "///rr/" },
    { 0x94, OWIN },
    { 0x95, UIWIN },
    { 0x96, UIWIN "/wV/www/w/s/w/tw" },
    { 0x97, OWIN "/t/w/w/ri95w/w" },
    { 0x98, "/llI0F/I9B//w/" },
    { 0x99, OWIN "////I96I95RRO/d/w////r" },
    { 0x9A, "i0EsLI0F" },
    { 0x9B, CONT },
    { 0x9C, CONT "/sli0EgQ/si0EgQ/s" },
    { 0x9D, "l/L/i0Fg/I0F/s/S/li0E//I00//i0E" },
    { 0x9E, CACHE },
    { 0xA1, "wl/l" },
    { 0xA2, "i8ElqB/lqB//i8ElqB" },
    { 0xA5, SINK "/.i0F" },
    { 0xA6, "G/i0E/,/ww/w" },
    { 0xA7, VOBJ "/llzY" },
    { 0xA8, CACHE "/i8Elz/l" },
};
#define NIFS (sizeof(ifs) / sizeof(ifs[0]))
static struct ifc *if_of(u32 code)
{
    u32 i;
    for (i = 0; i < NIFS; i++)
        if (ifs[i].code == code)
            return &ifs[i];
    return 0;
}
static const u8 tail[8] = { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 };
int iid_code(const GID *g)
{
    u32 c = g->d1, i;
    if (g->d2 || g->d3)
        return -1;
    for (i = 0; i < 8; i++)
        if (g->d4[i] != tail[i])
            return -1;
    if (c >= 0x100 && c < 0x180)
        c -= 0x80;
    else if (c >= 0x80)
        return -1;
    return if_of(c) ? (int)c : -1;
}
void iid_make(GID *g, u32 code)
{
    g->d1 = code & 0x80 ? code + 0x80 : code;
    g->d2 = g->d3 = 0;
    cpy(g->d4, tail, 8);
}
static u32 hex2(const char *s)
{
    u32 a = s[0] <= '9' ? s[0] - '0' : s[0] - 'A' + 10, b = s[1] <= '9' ? s[1] - '0' : s[1] - 'A' + 10;
    return a << 4 | b;
}

/* ---- Fehlercodes: OLE 2 mit 16 Bit hat fuer die allgemeinen andere ----------- */
static const u32 e32[11] = { 0, E_NOTIMPL, E_OUTOFMEMORY, E_INVALIDARG, E_NOINTERFACE, E_POINTER, E_HANDLE,
                             E_ABORT, E_FAIL, E_ACCESSDENIED, 0x8000000AUL };
static u32 r32(u32 r) { return r > 0x80000000UL && r < 0x8000000AUL ? e32[r & 15] : r; }
static u32 r16(u32 r)
{
    u32 i;
    for (i = 1; i < 10; i++)
        if (r == e32[i])
            return 0x80000000UL | i;
    return r;
}

/* ---- Aufruf nach 16 Bit --------------------------------------------------------- */
struct fix { char k; u8 code; u16 off; u32 p, x; };
#define NFIX 16
#define LBLOB 1600
struct ctx {
    struct w32oc c;
    u8  *b;                             /* Block                          */
    u32  bn, bmax;
    BOOL pas;
    u32  nf;
    struct fix f[NFIX];
};

static u32 meth16(u32 o, u32 k)         /* ohne Argumente                 */
{
    struct w32oc c;
    c.fn = o;
    c.k = (u16)k;
    c.nw = 2;
    c.nrel = c.blen = c.ro = 0;
    return OtCall(&c);
}
static void words(struct ctx *x, const void *p, u32 n)
{
    const u16 *w = p;
    u32 i;
    if (x->c.nw + n > OC_NW)
        n = 0;                          /* kommt nicht vor                */
    for (i = 0; i < n; i++)
        x->c.w[x->c.nw + i] = x->pas ? w[n - 1 - i] : w[i];
    x->c.nw += (u16)n;
}
static u32 room(struct ctx *x, u32 n)
{
    u32 o = x->bn;
    x->bn = (o + n + 1) & ~1UL;
    clr(x->b + o, n);
    return o;
}
/* Zeiger auf n neue Byte im Block, s: Inhalt -> Lage */
static u32 ptr(struct ctx *x, const void *s, u32 n)
{
    u32 o = room(x, n), v = o;
    if (s)
        cpy(x->b + o, s, n);
    x->c.rel[x->c.nrel++] = (u16)(x->pas ? x->c.nw + 1 : x->c.nw);
    words(x, &v, 2);
    return o;
}
static struct fix *later(struct ctx *x, int k, u32 off, void *p)
{
    struct fix *f = &x->f[x->nf < NFIX - 1 ? x->nf++ : x->nf];
    f->k = (char)k;
    f->off = (u16)off;
    f->p = (u32)p;
    f->x = 0;
    f->code = 0;
    return f;
}

static char *far_str(u32 p, char *b, u32 n)     /* -> b oder neuer Block  */
{
    u32 l = OtStr(p, 0, 0) + 1;
    if (l > n)
        b = tm_alloc(l);
    if (b)
        OtStr(p, b, l);
    return b;
}
static WCHAR *far_wide(u32 p, BOOL fre)
{
    char b[260], *s;
    WCHAR *w = 0;
    if (!p)
        return 0;
    if ((s = far_str(p, b, sizeof(b))) != 0)
        w = tm_wide(s);
    if (s != b)
        tm_free(s);
    if (fre)
        OtFree(p);
    return w;
}
static u32 far_ansi(const WCHAR *w)             /* neu, IMalloc 16        */
{
    char *s;
    u32 p, n;
    if (!w || !(s = tm_ansi(w)))
        return 0;
    n = lstrlenA(s) + 1;
    if ((p = OtAlloc(n)) != 0)
        OtCopy(p, s, n, 1);
    tm_free(s);
    return p;
}

/* Strukturen */
static void rc16(short *d, const RECT *s)
{
    d[0] = (short)s->left; d[1] = (short)s->top; d[2] = (short)s->right; d[3] = (short)s->bottom;
}
static void rc32(RECT *d, const short *s)
{
    d->left = s[0]; d->top = s[1]; d->right = s[2]; d->bottom = s[3];
}
#pragma pack(push, 1)
struct fmt16 { u16 cf; u32 ptd, aspect; long lindex; u32 tymed; };
struct msg16 { u16 h, m, w; u32 l, t; short x, y; };
#pragma pack(pop)
static void fmt_16(struct fmt16 *d, const FMT *s)
{
    d->cf = s->cf; d->ptd = 0; d->aspect = s->aspect; d->lindex = s->lindex; d->tymed = s->tymed;
}
static void fmt_32(FMT *d, const struct fmt16 *s)
{
    clr(d, sizeof(*d));
    d->cf = s->cf; d->aspect = s->aspect; d->lindex = s->lindex; d->tymed = s->tymed;
}
static void msg_16(struct msg16 *d, const MSG *s)
{
    d->h = (u16)(u32)s->hwnd; d->m = (u16)s->message; d->w = (u16)s->wParam; d->l = s->lParam;
    d->t = s->time; d->x = (short)s->pt.x; d->y = (short)s->pt.y;
}
static void msg_32(MSG *d, const struct msg16 *s)
{
    d->hwnd = (HWND)s->h; d->message = s->m; d->wParam = s->w; d->lParam = s->l;
    d->time = s->t; d->pt.x = s->x; d->pt.y = s->y;
}
static void fi_16(u16 *d, const FRMINFO *s)
{
    d[0] = 10; d[1] = (u16)s->mdi; d[2] = (u16)(u32)s->frame; d[3] = (u16)(u32)s->acc; d[4] = (u16)s->n;
}
static void fi_32(FRMINFO *d, const u16 *s)
{
    d->mdi = s[1]; d->frame = (HWND)s[2]; d->acc = (HACCEL)s[3]; d->n = s[4];
}

/* ---- Objekte -------------------------------------------------------------------- */
#define STUBN 21
struct vt { u32 n; void *m[24]; const char *d[24]; u8 code[24 * STUBN]; };
struct px { void **vt; struct ifc *t; u32 refs, o; struct px *next; };
static struct px *pxl;

static HRESULT WINAPI px_call(u32 id, u32 *a);
static u32 nargs(const char *d)
{
    u32 n = 0;
    for (; *d && *d != '/'; d++)
        switch (*d) {
        case '.': case ',': break;
        case 'q': case 'd': n += 2; break;
        case 'E': n += 3; d++; break;
        case 'i': case 'I': n++; d += 2; break;
        default: n++;
        }
    return n;
}
static struct vt *vt_make(struct ifc *t)
{
    struct vt *v = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*v));
    const char *d = t->d;
    u32 k;
    if (!v)
        return 0;
    v->n = 3;
    while (*d || (d != t->d && d[-1] == '/')) {
        v->d[v->n++] = d;
        while (*d && *d != '/')
            d++;
        if (!*d)
            break;
        d++;
    }
    for (k = 0; k < v->n; k++) {
        u8 *c = v->code + k * STUBN;
        v->m[k] = c;
        c[0] = 0x8D; c[1] = 0x4C; c[2] = 0x24; c[3] = 4;        /* lea ecx,[esp+4] */
        c[4] = 0x51;                                            /* push ecx        */
        c[5] = 0x68;                                            /* push Kennung    */
        *(u32 *)(c + 6) = (u32)t->code << 8 | k;
        c[10] = 0xE8;
        *(u32 *)(c + 11) = (u32)px_call - (u32)(c + 15);
        c[15] = 0xC2;
        *(u16 *)(c + 16) = (u16)(4 + 4 * (k == 0 ? 2 : k < 3 ? 0 : nargs(v->d[k])));
    }
    return t->vt = v;
}
static BOOL is_px(void *o)
{
    u32 i;
    void **v = *(void ***)o;
    for (i = 0; i < NIFS; i++)
        if (ifs[i].vt && v == ifs[i].vt->m)
            return TRUE;
    return FALSE;
}
/* Objekt des Programms -> 16 Bit; *tmp: danach mit meth16(, 2) freigeben */
static u32 to16(void *o, u32 code, BOOL *tmp)
{
    *tmp = FALSE;
    if (!o)
        return 0;
    if (is_px(o))
        return ((struct px *)o)->o;
    *tmp = TRUE;
    return OtWrap(o, code);
}
/* wie to16, uebergibt die Referenz des Programms */
static u32 give16(void *o, u32 code)
{
    BOOL tmp;
    u32 p;
    if (!o)
        return 0;
    p = to16(o, code, &tmp);
    if (!tmp)
        meth16(p, 1);
    RELEASE(o);
    return p;
}
/* 16-Bit-Objekt -> Programm, mit einer Referenz. own: die von p gilt als
   uebergeben */
static void *to32(u32 p, u32 code, BOOL own)
{
    struct px *x;
    struct ifc *t;
    void *o;
    if (!p)
        return 0;
    if ((o = (void *)OtUnwrap(p)) != 0) {
        ADDREF(o);
        if (own)
            meth16(p, 2);
        return o;
    }
    for (x = pxl; x; x = x->next)
        if (x->o == p && x->t->code == code) {
            x->refs++;
            if (own)
                meth16(p, 2);
            return x;
        }
    if (!(t = if_of(code)) || (!t->vt && !vt_make(t)) || !(x = tm_alloc(sizeof(*x))))
        return 0;
    x->vt = t->vt->m;
    x->t = t;
    x->refs = 1;
    x->o = p;
    x->next = pxl;
    pxl = x;
    if (!own)
        meth16(p, 1);
    return x;
}
static u32 px_release(struct px *x)
{
    struct px **q;
    u32 o = x->o;
    if (--x->refs)
        return x->refs;
    for (q = &pxl; *q; q = &(*q)->next)
        if (*q == x) {
            *q = x->next;
            break;
        }
    tm_free(x);
    meth16(o, 2);
    return 0;
}
void ol_done(void)                      /* Programm endet                 */
{
    struct px *x;
    while ((x = pxl) != 0) {
        x->refs = 1;
        px_release(x);
    }
}

/* ---- Speicher und STGMEDIUM ------------------------------------------------------ */
#define TY_HGLOBAL 1
#define TY_FILE    2
#define TY_STREAM  4
#define TY_STORAGE 8
#define TY_MFPICT  32
static u32 glob16(HGLOBAL h)
{
    u32 n = GlobalSize(h), g;
    void *p;
    if (!n || !(g = OtGlobal(OG_ALLOC, n)))
        return 0;
    if ((p = GlobalLock(h)) != 0)
        OtCopy(OtGlobal(OG_LOCK, g), p, n, 1);
    GlobalUnlock(h);
    return g;
}
static HGLOBAL glob32(u32 g)
{
    u32 n = OtGlobal(OG_SIZE, g);
    HGLOBAL h;
    void *p;
    if (!n || !(h = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE | GMEM_ZEROINIT, n)))
        return 0;
    if ((p = GlobalLock(h)) != 0)
        OtCopy(OtGlobal(OG_LOCK, g), p, n, 0);
    GlobalUnlock(h);
    return h;
}
static u32 mfp16(HGLOBAL h, BOOL dup)
{
    METAFILEPICT *p = GlobalLock(h);
    u16 w[4];
    u32 g = 0;
    if (p && (g = OtGlobal(OG_ALLOC, 8)) != 0) {
        w[0] = (u16)p->mm; w[1] = (u16)p->xExt; w[2] = (u16)p->yExt;
        w[3] = (u16)(u32)(dup ? CopyMetaFileA(p->hMF, 0) : p->hMF);
        OtCopy(OtGlobal(OG_LOCK, g), w, 8, 1);
    }
    GlobalUnlock(h);
    return g;
}
static HGLOBAL mfp32(u32 g, BOOL dup)
{
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE | GMEM_ZEROINIT, sizeof(METAFILEPICT));
    METAFILEPICT *p;
    u16 w[4];
    if (h && (p = GlobalLock(h)) != 0) {
        OtCopy(OtGlobal(OG_LOCK, g), w, 8, 0);
        p->mm = (short)w[0]; p->xExt = (short)w[1]; p->yExt = (short)w[2];
        p->hMF = (HMETAFILE)w[3];
        if (dup)
            p->hMF = CopyMetaFileA(p->hMF, 0);
        GlobalUnlock(h);
    }
    return h;
}
/* Kopie eines Mediums fuer die andere Seite. dup: das Original bleibt
   gueltig (auch die Metadatei), sonst geht sein Inhalt ueber - freizugeben
   ist dann nur noch der Rahmen (med_shell) */
static BOOL med_16(const MED *s, u32 *d, BOOL dup)
{
    BOOL tmp;
    d[0] = s->tymed;
    d[1] = d[2] = 0;
    if (!s->tymed || !s->h)
        return TRUE;
    switch (s->tymed) {
    case TY_HGLOBAL: d[1] = glob16((HGLOBAL)s->h); break;
    case TY_FILE:    d[1] = far_ansi((WCHAR *)s->h); break;
    case TY_STREAM: case TY_STORAGE:
        d[1] = to16((void *)s->h, s->tymed == TY_STREAM ? 0x0C : 0x0B, &tmp);
        if (d[1] && !tmp)
            meth16(d[1], 1);
        break;
    case TY_MFPICT:  d[1] = mfp16((HGLOBAL)s->h, dup); break;
    case 16:         d[1] = s->h; break;
    }
    return d[1] != 0;
}
static BOOL med_32(const u32 *s, MED *d, BOOL dup)
{
    d->tymed = s[0];
    d->h = 0;
    d->rel = 0;
    if (!s[0] || !s[1])
        return TRUE;
    switch (s[0]) {
    case TY_HGLOBAL: d->h = (u32)glob32(s[1]); break;
    case TY_FILE:    d->h = (u32)far_wide(s[1], FALSE); break;
    case TY_STREAM: case TY_STORAGE:
        d->h = (u32)to32(s[1], s[0] == TY_STREAM ? 0x0C : 0x0B, FALSE);
        break;
    case TY_MFPICT:  d->h = (u32)mfp32(s[1], dup); break;
    case 16:         d->h = s[1]; break;
    }
    return d->h != 0;
}
/* Kopien wieder freigeben; keep: die Metadatei gehoert jetzt dem anderen */
static void med_del16(u32 *m, BOOL keep)
{
    u16 w[4];
    if (!m[1])
        return;
    if (m[2])                           /* pUnkForRelease                 */
        meth16(m[2], 2);
    else if (m[0] == TY_FILE)
        OtFree(m[1]);
    else if (m[0] == TY_STREAM || m[0] == TY_STORAGE)
        meth16(m[1], 2);
    else if (m[0] == TY_HGLOBAL || m[0] == TY_MFPICT) {
        if (m[0] == TY_MFPICT && !keep) {
            OtCopy(OtGlobal(OG_LOCK, m[1]), w, 8, 0);
            if (w[3])
                DeleteMetaFile((HMETAFILE)w[3]);
        }
        OtGlobal(OG_FREE, m[1]);
    } else if (m[0] == 16 && !keep)
        DeleteObject((HGDIOBJ)m[1]);
    m[1] = 0;
}
static void med_del32(MED *m, BOOL keep)
{
    if (!m->h)
        return;
    if (keep && !m->rel && (m->tymed == TY_MFPICT || m->tymed == 16)) {
        if (m->tymed == TY_MFPICT)
            GlobalFree((HGLOBAL)m->h);
        m->h = 0;
    } else if (m->tymed == TY_FILE && !m->rel) {
        tm_free((void *)m->h);          /* die Datei selbst bleibt        */
        m->h = 0;
    } else
        ReleaseStgMedium(m);
}

/* ---- Programm -> 16 Bit ------------------------------------------------------------- */
static u32 elem_n16(char k)
{
    return k == 'F' ? 18 : k == 'V' ? 16 : k == 'D' ? 30 : k == 'S' ? 72 : 4;
}
static u32 elem_n32(char k)
{
    return k == 'F' ? 20 : k == 'V' ? 16 : k == 'D' ? 32 : k == 'S' ? 72 : 4;
}
/* ein Element eines Aufzaehlers, 16 Bit -> Programm (uebergeben) */
static void elem32(char k, void *p, const u8 *s)
{
    u32 v = *(u32 *)s;
    switch (k) {
    case 'U': *(void **)p = to32(v, IF_UNK, TRUE); break;
    case 'M': *(void **)p = to32(v, 0x0F, TRUE); break;
    case 's': *(WCHAR **)p = far_wide(v, TRUE); break;
    case 'F': fmt_32(p, (struct fmt16 *)s); break;
    case 'V': case 'S':
        cpy(p, s, elem_n16(k));
        if (k == 'V')
            ((WCHAR **)p)[1] = far_wide(((u32 *)s)[1], TRUE);
        else
            *(WCHAR **)p = far_wide(v, TRUE);
        break;
    case 'D':
        fmt_32(p, (struct fmt16 *)s);
        ((u32 *)p)[5] = *(u32 *)(s + 18);
        ((void **)p)[6] = to32(*(u32 *)(s + 22), 0x8F, TRUE);
        ((u32 *)p)[7] = *(u32 *)(s + 26);
        break;
    }
}

static u32 go16(struct ctx *x, const char *d, u32 *a)
{
    u32 v, o, i, r, last = 0;
    const GID *g = 0;
    BOOL tmp, raw = FALSE, half = FALSE;
    struct fix *f;
    u8 z[32];
    for (; *d && *d != '/'; d++) {
        if (*d == '.') { raw = TRUE; continue; }
        if (*d == ',') { half = TRUE; continue; }
        v = *a++;
        switch (*d) {
        case 'w': words(x, &v, 1); break;
        case 'l': words(x, &v, 2); break;
        case 'q': words(x, a++ - 1, 4); break;
        case 'd': {
            u16 s[2];
            s[0] = (u16)v; s[1] = (u16)*a++;
            words(x, s, 2);
            break;
        }
        case 'z': v = 0; words(x, &v, 2); break;
        case 'i': case 'I': case 'Q':
            i = *d == 'Q' ? iid_code(g) : hex2(d + 1);
            if (*d != 'Q')
                d += 2;
            if (d[-2] != 'i' || *d == 'Q') {
                if (!v) {               /* der Gerufene lehnt das ab      */
                    words(x, &v, 2);
                    break;
                }
                *(u32 *)v = 0;
                later(x, 'I', ptr(x, 0, 4), (void *)v)->code = (u8)i;
                break;
            }
            v = to16((void *)v, i, &tmp);
            if (tmp)
                later(x, 'i', 0, (void *)v);
            words(x, &v, 2);
            break;
        case 'E':                       /* je ein Element (en_next)       */
            o = 1;
            words(x, &o, 2);
            later(x, 'E', ptr(x, 0, elem_n16(d[1])), (void *)a[0])->code = d[1];
            ptr(x, 0, 4);
            a += 2;
            d++;
            break;
        default:                        /* Zeiger                         */
            if (!v) {
                words(x, &v, 2);
                break;
            }
            switch (*d) {
            case 's': {
                char *s = tm_ansi((WCHAR *)v);
                ptr(x, s, s ? lstrlenA(s) + 1 : 1);
                tm_free(s);
                break;
            }
            case 'g': g = (GID *)v; ptr(x, g, 16); break;
            case 'x': ptr(x, (void *)v, 16); break;
            case 'y': ptr(x, (void *)v, 8); break;
            case 'X': ptr(x, (void *)v, last * 16); break;
            case 'r': rc16((short *)z, (RECT *)v); ptr(x, z, 8); break;
            case 'f': fmt_16((struct fmt16 *)z, (FMT *)v); ptr(x, z, 18); break;
            case 't': msg_16((struct msg16 *)z, (MSG *)v); ptr(x, z, 18); break;
            case 'j': fi_16((u16 *)z, (FRMINFO *)v); ptr(x, z, 10); break;
            case 'b': ptr(x, (void *)v, *a); break;
            case 'P': later(x, 'c', ptr(x, 0, *a), (void *)v)->x = *a; break;
            case 'G': later(x, 'c', ptr(x, 0, 16), (void *)v)->x = 16; break;
            case 'Y': later(x, 'c', ptr(x, 0, 8), (void *)v)->x = 8; break;
            case 'L': *(u32 *)v = 0;    /* weiter wie B                   */
            case 'B': later(x, 'c', ptr(x, (void *)v, 4), (void *)v)->x = 4; break;
            case 'V': later(x, 'c', ptr(x, (void *)v, 24), (void *)v)->x = 24; break;
            case 'Z': later(x, 'c', ptr(x, (void *)v, 16), (void *)v)->x = 16; break;
            case 'H': later(x, 'c', ptr(x, 0, 2), (void *)v)->x = 2; break;
            case 'W': later(x, 'W', ptr(x, 0, 2), (void *)v); break;
            case 'R': later(x, 'R', ptr(x, 0, 8), (void *)v); break;
            case 'F': later(x, 'F', ptr(x, 0, 18), (void *)v); break;
            case 'K': later(x, 'K', ptr(x, 0, 72), (void *)v); break;
            case 'O': later(x, 'O', ptr(x, 0, 10), (void *)v); break;
            case 'A': *(u32 *)v = 0;
            case 'S': *(u32 *)v = 0; later(x, *d, ptr(x, 0, 4), (void *)v); break;
            case 'm': case 'n': case 'u': {
                MED *m = (MED *)v;
                u32 n[3];
                /* SetData: die Kopie darf der Empfaenger behalten, wenn er
                   das beim Original duerfte; sonst geben wir sie frei      */
                med_16(m, n, !(*d == 'u' && a[0]) || m->rel);
                f = later(x, *d, ptr(x, n, 12), m);
                f->x = *d == 'u' ? a[0] : 0;
                f->code = f->x && !m->rel;      /* Metadatei uebergeben   */
                break;
            }
            case 'M':
                clr((void *)v, sizeof(MED));
                later(x, 'M', ptr(x, 0, 12), (void *)v);
                break;
            }
        }
        last = v;
    }
    x->c.blob = (u32)x->b;
    x->c.blen = (u16)x->bn;
    x->c.ro = 0;
    r = OtCall(&x->c);
    if (half)
        r = (u16)r;
    else if (!raw)
        r = r32(r);
    for (i = 0; i < x->nf; i++) {
        u8 *q;
        BOOL ok = raw || half || (long)r >= 0;
        f = &x->f[i];
        q = x->b + f->off;
        v = *(u32 *)q;
        switch (f->k) {
        case 'i': meth16(f->p, 2); break;
        case 'c':
            if (ok || f->x == 4)
                cpy((void *)f->p, q, f->x);
            break;
        case 'W': *(u32 *)f->p = *(u16 *)q; break;
        case 'I':
            if (ok && v && !(*(void **)f->p = to32(v, f->code, TRUE)))
                r = E_NOINTERFACE;
            break;
        case 'S': if (ok) *(WCHAR **)f->p = far_wide(v, TRUE); break;
        case 'A': if (ok && v) OtFree(v); break;
        case 'E': if (ok && r == S_OK) elem32(f->code, (void *)f->p, q); break;
        case 'R': if (ok) rc32((RECT *)f->p, (short *)q); break;
        case 'F': if (ok) fmt_32((FMT *)f->p, (struct fmt16 *)q); break;
        case 'O': if (ok) fi_32((FRMINFO *)f->p, (u16 *)q); break;
        case 'K':
            if (ok) {
                cpy((void *)f->p, q, 72);
                *(WCHAR **)f->p = far_wide(v, TRUE);
            }
            break;
        case 'M':
            if (ok) {
                BOOL dup = ((u32 *)q)[2] != 0;  /* pUnkForRelease         */
                if (!med_32((u32 *)q, (MED *)f->p, dup))
                    r = E_OUTOFMEMORY;
                if (v == 16 && dup)
                    ((MED *)f->p)->rel = to32(((u32 *)q)[2], IF_UNK, TRUE);
                else
                    med_del16((u32 *)q, TRUE);
            }
            break;
        case 'n':                       /* GetDataHere: Inhalt zurueck    */
            if (ok && v == TY_HGLOBAL) {
                u32 n = OtGlobal(OG_SIZE, ((u32 *)q)[1]), k = GlobalSize((HGLOBAL)((MED *)f->p)->h);
                void *p = GlobalLock((HGLOBAL)((MED *)f->p)->h);
                if (p)
                    OtCopy(OtGlobal(OG_LOCK, ((u32 *)q)[1]), p, n < k ? n : k, 0);
                GlobalUnlock((HGLOBAL)((MED *)f->p)->h);
            }                           /* weiter: Kopie freigeben        */
        case 'm':
            med_del16((u32 *)q, v == 16);
            break;
        case 'u':
            if (!ok || !f->x)
                med_del16((u32 *)q, v == 16 || f->code);
            else
                med_del32((MED *)f->p, TRUE);
            break;
        }
    }
    return r;
}
/* Platz fuer Texte und Daten der Beschreibung d */
static u32 need(const char *d, u32 *a)
{
    u32 n = 0, last = 0;
    for (; *d && *d != '/'; d++) {
        if (*d == '.' || *d == ',')
            continue;
        if (*a) {
            if (*d == 's')
                n += lstrlenW((WCHAR *)*a) + 2;
            else if (*d == 'X')
                n += last * 16;
            else if (*d == 'b' || *d == 'P')
                n += a[1];
        }
        last = *a++;
        if (*d == 'q' || *d == 'd')
            a++;
        else if (*d == 'E')
            a += 2, d++;
        else if (*d == 'i' || *d == 'I')
            d += 2;
    }
    return n;
}
static u32 run16(u32 fn, u32 k, const char *d, u32 *a)
{
    struct ctx x;
    u32 n = need(d, a), r;
    u8 lb[400], *h = 0;
    x.b = lb;
    if (n > 60000)
        return E_INVALIDARG;
    if (n > 60 && !(x.b = h = tm_alloc(n + 400)))
        return E_OUTOFMEMORY;
    x.bn = x.nf = 0;
    x.c.fn = fn;
    x.c.k = (u16)k;
    x.c.nrel = 0;
    x.pas = fn < 0x10000;
    x.c.nw = x.pas ? 0 : 2;             /* this                           */
    r = go16(&x, d, a);
    if (h)
        tm_free(h);
    return r;
}
static const char *const nd[] = {
#define X(name, fn, sig) sig,
W32OLE_LIST
#undef X
};
HRESULT ol_call(int nr, u32 *a) { return run16(nr, 0, nd[nr], a); }

/* Methode eines px. a: Argumente mit this */
#define BULK 0x8000UL
static HRESULT WINAPI px_call(u32 id, u32 *a)
{
    struct px *x = (struct px *)a[0];
    u32 k = id & 0xFF, r, n, m, done = 0, got, b[6];
    const char *d;
    int c;
    if (k == 0) {
        void **pv = (void **)a[2];
        if (!pv)
            return E_POINTER;
        *pv = 0;
        if ((c = iid_code((GID *)a[1])) < 0)
            return E_NOINTERFACE;
        if (c == x->t->code) {
            x->refs++;
            *pv = x;
            return S_OK;
        }
        return run16(x->o, 0, "gQ", a + 1);
    }
    if (k == 1)
        return ++x->refs;
    if (k == 2)
        return px_release(x);
    d = x->t->vt->d[k];
    x->refs++;                          /* darf waehrend des Aufrufs nicht
                                           verschwinden                   */
    if (d[0] == 'E') {                  /* Next                           */
        u32 en = elem_n32(d[1]);
        r = S_OK;
        for (n = 0; n < a[1]; n++) {
            b[0] = 1;
            b[1] = a[2] + n * en;
            b[2] = 0;
            if ((r = run16(x->o, k, d, b)) != S_OK)
                break;
        }
        if (a[3])
            *(u32 *)a[3] = n;
        goto out;
    }
    n = x->t->code == 0x0C && k < 5 ? a[2] : x->t->code == 0x0A && k < 5 ? a[4] : 0;
    if (n > BULK) {                     /* Read, Write, ReadAt, WriteAt   */
        BOOL at = x->t->code == 0x0A;
        u32 *pg = (u32 *)a[at ? 5 : 3], p = a[at ? 3 : 1];
        do {
            m = n - done > BULK ? BULK : n - done;
            got = 0;
            b[0] = a[1] + done;
            b[1] = a[2] + (b[0] < done);
            b[at ? 2 : 0] = p + done;
            b[at ? 3 : 1] = m;
            b[at ? 4 : 2] = (u32)&got;
            r = run16(x->o, k, d, b);
            done += got;
        } while ((long)r >= 0 && got == m && done < n);
        if (pg)
            *pg = done;
        goto out;
    }
    r = run16(x->o, k, d, a + 1);
out:
    px_release(x);
    return r;
}

/* ---- 16 Bit -> Programm ------------------------------------------------------------- */
union arg { u32 v; GID g; RECT r; FMT f; MED m; MSG t; FRMINFO j; STAT k; u8 b[32]; };
struct sf { char k; u8 code; u32 p, x; union arg u; };
static void get(u32 p, void *d, u32 n) { OtCopy(p, d, n, 0); }
static void set(u32 p, const void *s, u32 n) { OtCopy(p, (void *)s, n, 1); }

/* Element des Programms -> 16 Bit (uebergeben) */
static void elem16(char k, u8 *d, u32 *s)
{
    switch (k) {
    case 'U': *(u32 *)d = give16((void *)*s, IF_UNK); break;
    case 'M': *(u32 *)d = give16((void *)*s, 0x0F); break;
    case 's': *(u32 *)d = far_ansi((WCHAR *)*s); tm_free((void *)*s); break;
    case 'F': fmt_16((struct fmt16 *)d, (FMT *)s); tm_free(((FMT *)s)->ptd); break;
    case 'V': case 'S':
        cpy(d, s, elem_n16(k));
        if (k == 'V')
            d += 4, s++;
        *(u32 *)d = far_ansi((WCHAR *)*s);
        tm_free((void *)*s);
        break;
    case 'D':
        fmt_16((struct fmt16 *)d, (FMT *)s);
        *(u32 *)(d + 18) = s[5];
        *(u32 *)(d + 22) = give16((void *)s[6], 0x8F);
        *(u32 *)(d + 26) = s[7];
        break;
    }
}
u32 __cdecl ol_stdcall(void *fn, u32 n, const u32 *a);
/* eax = fn(a[0] .. a[n-1]) */
#pragma aux ol_stdcall = \
    "push ebp" "mov ebp,esp" \
    "L1: dec ecx" "js L2" "push dword ptr [edx+ecx*4]" "jmp L1" \
    "L2: call eax" "mov esp,ebp" "pop ebp" \
    __parm [__eax] [__ecx] [__edx] __value [__eax] __modify [__ecx __edx];

static u32 WINAPI srv(void *o, u32 id, u16 *w)
{
    struct ifc *t = if_of(id >> 16);
    u32 k = id & 0xFFFF, a[16], n = 1, nf = 0, i, r, v;
    const char *d;
    struct sf *fs, *f;
    const GID *g = 0;
    BOOL raw = FALSE, half = FALSE, ok;
    if (k == 1)
        return ADDREF(o);
    if (k == 2)
        return RELEASE(o);
    if (!t || (!t->vt && !vt_make(t)) || k >= t->vt->n)
        return E16_NOTIMPL;
    d = k ? t->vt->d[k] : "gQ";
    if (!(fs = tm_alloc(9 * sizeof(*fs))))
        return r16(E_OUTOFMEMORY);
    clr(fs, 9 * sizeof(*fs));
    a[0] = (u32)o;
    if (d[0] == 'E') {                  /* Next                           */
        u32 cnt = *(u32 *)w, p = *(u32 *)(w + 2), pg = *(u32 *)(w + 4), got, en = elem_n16(d[1]);
        u8 e[72];
        r = S_OK;
        for (i = 0; i < cnt; i++) {
            got = 0;
            clr(&fs[0].u, sizeof(fs[0].u));
            if ((r = C4(o, k, 1, &fs[0].u, &got)) != S_OK)
                break;
            clr(e, sizeof(e));
            elem16(d[1], e, (u32 *)&fs[0].u);
            set(p + i * en, e, en);
        }
        if (pg)
            set(pg, &i, 4);
        tm_free(fs);
        return r16(r);
    }
    for (; *d && *d != '/'; d++) {
        if (*d == '.') { raw = TRUE; continue; }
        if (*d == ',') { half = TRUE; continue; }
        v = *(u32 *)w;
        f = &fs[nf];
        f->p = v;
        f->k = *d;
        switch (*d) {
        case 'w': a[n++] = (u16)v; w++; continue;
        case 'l': a[n++] = v; w += 2; continue;
        case 'q': a[n++] = v; a[n++] = *(u32 *)(w + 2); w += 4; continue;
        case 'd': a[n++] = (long)(short)w[0]; a[n++] = (long)(short)w[1]; w += 2; continue;
        case 'z': a[n++] = 0; w += 2; continue;
        }
        w += 2;
        if (*d == 'i' || *d == 'I') {
            f->code = (u8)hex2(d + 1);
            d += 2;
        } else if (*d == 'Q') {
            int c = g ? iid_code(g) : -1;
            if (c < 0) {
                if (v)
                    set(v, &f->u.v, 4); /* 0                              */
                r = E_NOINTERFACE;
                raw = FALSE;
                goto done;
            }
            f->code = (u8)c;
            f->k = 'I';
        }
        if (!v) {
            a[n++] = 0;
            continue;
        }
        nf++;
        a[n] = (u32)&f->u;
        switch (f->k) {
        case 'i': a[n] = f->u.v = (u32)to32(v, f->code, FALSE); break;
        case 's': a[n] = f->u.v = (u32)far_wide(v, FALSE); break;
        case 'g': get(v, &f->u, 16); g = &f->u.g; break;
        case 'x': get(v, &f->u, 16); break;
        case 'y': get(v, &f->u, 8); break;
        case 'X':
            f->x = a[n - 1] * 16;
            a[n] = f->u.v = (u32)tm_alloc(f->x + 4);
            get(v, (void *)a[n], f->x);
            break;
        case 'r': { short s[4]; get(v, s, 8); rc32(&f->u.r, s); break; }
        case 'f': { struct fmt16 s; get(v, &s, 18); fmt_32(&f->u.f, &s); break; }
        case 't': { struct msg16 s; get(v, &s, 18); msg_32(&f->u.t, &s); break; }
        case 'j': { u16 s[5]; get(v, s, 10); f->u.j.cb = sizeof(FRMINFO); fi_32(&f->u.j, s); break; }
        case 'O': f->u.j.cb = sizeof(FRMINFO); break;
        case 'b': case 'P':
            f->x = *(u32 *)w;
            if (!(a[n] = f->u.v = (u32)tm_alloc(f->x + 4))) {
                nf--;
                r = E_OUTOFMEMORY;
                goto done;
            }
            if (f->k == 'b')
                get(v, (void *)a[n], f->x);
            break;
        case 'B': get(v, &f->u, 4); f->x = 4; break;
        case 'L': f->x = 4; break;
        case 'G': f->x = 16; break;
        case 'Y': f->x = 8; break;
        case 'V': get(v, &f->u, 24); f->x = 24; break;
        case 'Z': get(v, &f->u, 16); f->x = 16; break;
        case 'm': case 'n': case 'u': {
            u32 m[3];
            get(v, m, 12);
            f->x = f->k == 'u' ? *w : 0;
            f->code = f->x && !m[2];
            med_32(m, &f->u.m, !f->code);
            break;
        }
        }
        n++;
    }
    r = ol_stdcall(VT(o, k), n, a);
    ok = raw || half || (long)r >= 0;
    if (0) {
done:
        ok = FALSE;
    }
    for (i = 0; i < nf; i++) {
        f = &fs[i];
        v = f->p;
        switch (f->k) {
        case 'i': if (f->u.v) RELEASE((void *)f->u.v); break;
        case 's': case 'X': case 'b': tm_free((void *)f->u.v); break;
        case 'P':
            if (ok)
                set(v, (void *)f->u.v, f->x);
            tm_free((void *)f->u.v);
            break;
        case 'I':
            if (!ok)
                f->u.v = 0;
            else if (f->u.v && !(f->u.v = give16((void *)f->u.v, f->code)))
                r = E_OUTOFMEMORY;
            set(v, &f->u.v, 4);
            break;
        case 'S': {
            WCHAR *s = (WCHAR *)f->u.v;
            f->u.v = ok ? far_ansi(s) : 0;
            if (ok)
                tm_free(s);
            set(v, &f->u.v, 4);
            break;
        }
        case 'A':
            if (ok)
                tm_free((void *)f->u.v);
            f->u.v = 0;
            set(v, &f->u.v, 4);
            break;
        case 'L': case 'B': case 'G': case 'Y': case 'V': case 'Z': set(v, &f->u, f->x); break;
        case 'W': case 'H': set(v, &f->u, 2); break;
        case 'R': { short s[4]; if (ok) { rc16(s, &f->u.r); set(v, s, 8); } break; }
        case 'F': { struct fmt16 s; if (ok) { fmt_16(&s, &f->u.f); set(v, &s, 18); } break; }
        case 'O': { u16 s[5]; if (ok) { fi_16(s, &f->u.j); set(v, s, 10); } break; }
        case 'K':
            if (ok) {
                WCHAR *s = f->u.k.name;
                *(u32 *)&f->u.k = far_ansi(s);
                tm_free(s);
                set(v, &f->u.k, 72);
            }
            break;
        case 'M': {
            u32 m[3];
            if (ok) {
                BOOL dup = f->u.m.rel != 0;
                if (!med_16(&f->u.m, m, dup))
                    r = E_OUTOFMEMORY;
                if (m[0] == 16 && dup)
                    m[2] = give16(f->u.m.rel, IF_UNK);
                else
                    med_del32(&f->u.m, TRUE);
                set(v, m, 12);
            }
            break;
        }
        case 'n': {
            u32 m[3];
            get(v, m, 12);
            if (ok && m[0] == TY_HGLOBAL && m[1]) {
                u32 x = OtGlobal(OG_SIZE, m[1]), y = GlobalSize((HGLOBAL)f->u.m.h);
                void *p = GlobalLock((HGLOBAL)f->u.m.h);
                if (p)
                    set(OtGlobal(OG_LOCK, m[1]), p, x < y ? x : y);
                GlobalUnlock((HGLOBAL)f->u.m.h);
            }
            med_del32(&f->u.m, m[0] == 16);
            break;
        }
        case 'm': med_del32(&f->u.m, f->u.m.tymed == 16); break;
        case 'u':
            if (!ok || !f->x)
                med_del32(&f->u.m, f->u.m.tymed == 16 || f->code);
            else {
                u32 m[3];
                get(v, m, 12);
                med_del16(m, TRUE);
            }
            break;
        }
    }
    tm_free(fs);
    return raw ? r : half ? r != 0 : r16(r);
}
void ol_init(void) { OtInit(srv); }
