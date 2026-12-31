/* SPDX-License-Identifier: GPL-2.0-or-later */
/* RICHED32.DLL - RTF und Text lesen und schreiben, Zwischenablage (win32/rich/rich.h).
   Gelesen wird, was Rich Edit 1.0 darstellen kann; Unbekanntes faellt weg,
   Gruppen mit \* und Bilder ganz. */
#include "rich.h"

/* ---- Lesen ------------------------------------------------------------------------------------ */
struct gs { struct cf c; struct pf p; int skip, dest, uc, font; };  /* Zustand einer Gruppe */
enum { D_TEXT, D_FONT, D_COLOR };
struct font { int no; u8 cs, pitch; char face[LF_FACESIZE]; };
struct rd {
    struct ed *e;
    EDITSTREAM *s;                                  /* Quelle: Rueckruf ...   */
    const char *m; int mn;                          /* ... oder Speicher      */
    char *b; LONG n, i, total; int back, eof;
    struct frag f; int fmax, ps, lastc;
    struct gs *g; int ng, mg;
    struct font *fo; int nfo, fk;
    COLORREF col[256]; int ncol, cr, cg, cb, cany;
    int deff, ucskip, bullet;
};
#define BUF 4096

static int fill(struct rd *r)
{
    LONG n = 0;
    if (r->eof)
        return 0;
    if (r->m) {
        n = r->mn < BUF ? r->mn : BUF;
        rcpy(r->b, r->m, n);
        r->m += n;
        r->mn -= n;
    } else if ((r->s->dwError = r->s->pfnCallback(r->s->dwCookie, (LPBYTE)r->b, BUF, &n)) != 0)
        n = 0;
    r->i = 0;
    r->n = n;
    r->total += n;
    if (n <= 0)
        r->eof = 1;
    return n > 0;
}
static int get(struct rd *r)                        /* -1 = Ende              */
{
    if (r->back >= 0) {
        int c = r->back;
        r->back = -1;
        return c;
    }
    return r->i < r->n || fill(r) ? (u8)r->b[r->i++] : -1;
}
static void run_add(struct runs *q, int cp, int v)
{
    if (q->n && q->r[q->n - 1].v == v)
        return;
    if (q->n && q->r[q->n - 1].cp == cp) {
        q->r[q->n - 1].v = v;
        return;
    }
    if (q->n == q->max)
        q->r = rg(q->r, (q->max = q->max * 2 + 16) * sizeof(struct run));
    q->r[q->n].cp = cp;
    q->r[q->n++].v = v;
}
#define G (r->g[r->ng])
static void out(struct rd *r, const char *s, int n)
{
    if (r->f.n + n + 1 > r->fmax)
        r->f.t = rg(r->f.t, r->fmax = r->f.n + n + r->fmax / 2 + 1024);
    if (r->lastc < 0)
        r->lastc = cfadd(r->e, &G.c);
    run_add(&r->f.c, r->f.n, r->lastc);
    rcpy(r->f.t + r->f.n, s, n);
    r->f.n += n;
}
static void par(struct rd *r)
{
    out(r, "\r\n", 2);
    run_add(&r->f.p, r->ps, pfadd(r->e, &G.p));
    r->ps = r->f.n;
}
static void ch(struct rd *r, int c)
{
    char x = (char)c;
    struct gs *g = &G;
    if (r->ucskip) {
        r->ucskip--;
        return;
    }
    if (g->skip)
        return;
    if (g->dest == D_FONT) {
        struct font *f = r->fo + r->nfo - 1;
        if (!r->nfo)
            return;
        if (c == ';')
            r->fk = -1;
        else if (r->fk >= 0 && r->fk < LF_FACESIZE - 1)
            f->face[r->fk++] = x;
    } else if (g->dest == D_COLOR) {
        if (c == ';') {
            if (r->ncol < 256)
                r->col[r->ncol++] = r->cany ? RGB(r->cr, r->cg, r->cb) : 0xFFFFFFFF;
            r->cr = r->cg = r->cb = r->cany = 0;
        }
    } else
        out(r, &x, 1);
}
static void setfont(struct rd *r, int no)
{
    int i;
    G.font = no;
    for (i = 0; i < r->nfo; i++)
        if (r->fo[i].no == no) {
            ZeroMemory(G.c.face, LF_FACESIZE);
            lstrcpynA(G.c.face, r->fo[i].face, LF_FACESIZE);
            G.c.cs = r->fo[i].cs;
            G.c.pitch = r->fo[i].pitch;
        }
}
static void plain(struct rd *r)
{
    struct cf *c = &G.c;
    *c = r->e->cf[r->e->defc];
    c->eff = CFE_AUTOCOLOR;
    c->col = 0;
    c->off = 0;
    c->h = 240;                                     /* RTF: 12 Punkt          */
    setfont(r, r->deff);
}
/* Schluesselwoerter: Art und Wert */
enum { K_EFF, K_FS, K_F, K_CF, K_OFF, K_ALIGN, K_IND, K_TAB, K_CH, K_PAR, K_LINE, K_PLAIN, K_PARD, K_SKIP,
       K_FTBL, K_CTBL, K_DEFF, K_RGB, K_CSET, K_FAM, K_PITCH, K_UC, K_U, K_BIN, K_NUM, K_ULN, K_NONE };
static const struct kw { const char *n; u8 k; WORD v; } kws[] = {
    { "b", K_EFF, CFE_BOLD }, { "i", K_EFF, CFE_ITALIC }, { "ul", K_EFF, CFE_UNDERLINE },
    { "uld", K_EFF, CFE_UNDERLINE }, { "ulw", K_EFF, CFE_UNDERLINE }, { "uldb", K_EFF, CFE_UNDERLINE },
    { "ulnone", K_ULN, 0 }, { "strike", K_EFF, CFE_STRIKEOUT }, { "protect", K_EFF, CFE_PROTECTED },
    { "fs", K_FS, 0 }, { "f", K_F, 0 }, { "cf", K_CF, 0 }, { "up", K_OFF, 1 }, { "dn", K_OFF, 2 },
    { "super", K_OFF, 3 }, { "sub", K_OFF, 4 }, { "nosupersub", K_OFF, 5 },
    { "ql", K_ALIGN, PFA_LEFT }, { "qr", K_ALIGN, PFA_RIGHT }, { "qc", K_ALIGN, PFA_CENTER },
    { "qj", K_ALIGN, PFA_LEFT }, { "fi", K_IND, 0 }, { "li", K_IND, 1 }, { "ri", K_IND, 2 }, { "tx", K_TAB, 0 },
    { "tab", K_CH, '\t' }, { "cell", K_CH, '\t' }, { "par", K_PAR, 0 }, { "row", K_PAR, 0 }, { "sect", K_PAR, 0 },
    { "page", K_PAR, 0 }, { "line", K_LINE, 0 }, { "plain", K_PLAIN, 0 }, { "pard", K_PARD, 0 },
    { "bullet", K_CH, 0x95 }, { "emdash", K_CH, 0x97 }, { "endash", K_CH, 0x96 }, { "lquote", K_CH, 0x91 },
    { "rquote", K_CH, 0x92 }, { "ldblquote", K_CH, 0x93 }, { "rdblquote", K_CH, 0x94 },
    { "emspace", K_CH, ' ' }, { "enspace", K_CH, ' ' },
    { "fonttbl", K_FTBL, 0 }, { "colortbl", K_CTBL, 0 }, { "deff", K_DEFF, 0 },
    { "red", K_RGB, 0 }, { "green", K_RGB, 1 }, { "blue", K_RGB, 2 }, { "fcharset", K_CSET, 0 },
    { "froman", K_FAM, FF_ROMAN }, { "fswiss", K_FAM, FF_SWISS }, { "fmodern", K_FAM, FF_MODERN },
    { "fscript", K_FAM, FF_SCRIPT }, { "fdecor", K_FAM, FF_DECORATIVE }, { "fprq", K_PITCH, 0 },
    { "uc", K_UC, 0 }, { "u", K_U, 0 }, { "bin", K_BIN, 0 }, { "pnlvlblt", K_NUM, 0 },
    { "stylesheet", K_SKIP, 0 }, { "info", K_SKIP, 0 }, { "pict", K_SKIP, 0 }, { "pntext", K_SKIP, 0 },
    { "header", K_SKIP, 0 }, { "footer", K_SKIP, 0 }, { "headerl", K_SKIP, 0 }, { "headerr", K_SKIP, 0 },
    { "headerf", K_SKIP, 0 }, { "footerl", K_SKIP, 0 }, { "footerr", K_SKIP, 0 }, { "footerf", K_SKIP, 0 },
    { "footnote", K_SKIP, 0 }, { "fldinst", K_SKIP, 0 }, { "objdata", K_SKIP, 0 }, { "objclass", K_SKIP, 0 },
    { "ftnsep", K_SKIP, 0 }, { "xe", K_SKIP, 0 }, { "tc", K_SKIP, 0 }, { "listtext", K_SKIP, 0 },
    { "filetbl", K_SKIP, 0 }, { "revtbl", K_SKIP, 0 }, { "nonshppict", K_SKIP, 0 },
    { 0, 0, 0 }
};
static void word(struct rd *r, const char *n, int has, int v)
{
    const struct kw *k;
    struct gs *g = &G;
    struct font *f = r->nfo ? r->fo + r->nfo - 1 : 0;
    char c;
    for (k = kws; k->n && lstrcmpA(k->n, n); k++)
        ;
    if (!k->n)
        return;
    if (k->k == K_BIN) {                            /* rohe Bytes ueberlesen  */
        while (has && v-- > 0 && get(r) >= 0)
            ;
        return;
    }
    if (g->skip && k->k != K_NUM)
        return;
    if (g->dest == D_FONT && k->k != K_F && k->k != K_CSET && k->k != K_FAM && k->k != K_PITCH && k->k != K_SKIP)
        return;
    r->lastc = -1;
    switch (k->k) {
    case K_EFF:   g->c.eff = has && !v ? g->c.eff & ~k->v : g->c.eff | k->v; break;
    case K_ULN:   g->c.eff &= ~CFE_UNDERLINE; break;
    case K_FS:    if (has && v > 0) g->c.h = v * 10; break;
    case K_F:
        if (g->dest == D_FONT) {
            if (!(r->nfo & 15))
                r->fo = rg(r->fo, (r->nfo + 16) * sizeof(*f));
            ZeroMemory(r->fo + r->nfo, sizeof(*f));
            r->fo[r->nfo++].no = v;
            r->fk = 0;
        } else
            setfont(r, v);
        break;
    case K_CF:
        g->c.eff |= CFE_AUTOCOLOR;
        g->c.col = 0;
        if (v >= 0 && v < r->ncol && r->col[v] != 0xFFFFFFFF) {
            g->c.eff &= ~CFE_AUTOCOLOR;
            g->c.col = r->col[v];
        }
        break;
    case K_OFF:
        if (!has)
            v = 6;
        g->c.off = k->v == 1 ? v * 10 : k->v == 2 ? -v * 10 : k->v == 3 ? g->c.h / 2 : k->v == 4 ? -g->c.h / 4 : 0;
        break;
    case K_ALIGN: g->p.align = k->v; break;
    case K_IND:                                     /* \li gilt fuer die Folgezeilen */
        if (k->v == 0)
            g->p.start += g->p.offs + v, g->p.offs = -v;
        else if (k->v == 1)
            g->p.start = v - g->p.offs;
        else
            g->p.right = v;
        break;
    case K_TAB:
        if (g->p.ntab < MAX_TAB_STOPS)
            g->p.tab[g->p.ntab++] = v;
        break;
    case K_CH:
        c = (char)k->v;
        ch(r, (u8)c);
        break;
    case K_PAR:   if (g->dest == D_TEXT) par(r); break;
    case K_LINE:  ch(r, '\v'); break;
    case K_PLAIN: plain(r); break;
    case K_PARD:
        ZeroMemory(&g->p, sizeof(g->p));
        g->p.align = PFA_LEFT;
        break;
    case K_SKIP:  g->skip = 1; break;
    case K_FTBL:  g->dest = D_FONT; break;
    case K_CTBL:  g->dest = D_COLOR; break;
    case K_DEFF:  r->deff = v; break;
    case K_RGB:
        *(k->v == 0 ? &r->cr : k->v == 1 ? &r->cg : &r->cb) = v;
        r->cany = 1;
        break;
    case K_CSET:  if (f) f->cs = (u8)v; break;
    case K_FAM:   if (f) f->pitch = (u8)(f->pitch & 3 | k->v); break;
    case K_PITCH: if (f) f->pitch = (u8)(f->pitch & 0xF0 | v & 3); break;
    case K_UC:    g->uc = v; break;
    case K_U: {
        WCHAR w = (WCHAR)v;
        char b[4];
        r->ucskip = 0;
        if (WideCharToMultiByte(CP_ACP, 0, &w, 1, b, sizeof(b), 0, 0) == 1)
            ch(r, (u8)b[0]);
        else
            ch(r, '?');
        r->ucskip = g->uc;
        break;
    }
    case K_NUM: {                                   /* steht in {\*\pn ...}   */
        int i;
        for (i = r->ng; i >= 0 && r->g[i].skip; i--)
            ;
        if (i >= 0)
            r->g[i].p.num = PFN_BULLET;
        break;
    }
    }
}
static int hex(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
static void rtf(struct rd *r)
{
    int c, n, neg, v, has, i;
    char w[32];
    while ((c = get(r)) >= 0) {
        if (c == '{') {
            if (r->ng + 1 >= r->mg)
                r->g = rg(r->g, (r->mg += 16) * sizeof(*r->g));
            r->g[r->ng + 1] = r->g[r->ng];
            r->ng++;
            r->ucskip = 0;
        } else if (c == '}') {
            r->ucskip = 0;
            if (r->ng == 1)             /* der letzte Absatz ohne \\par behaelt sein Format */
                r->g[0].p = r->g[1].p;
            if (r->ng)
                r->ng--;
            r->lastc = -1;
            if (!r->ng)
                break;
        } else if (c == '\r' || c == '\n' || !c)
            ;
        else if (c != '\\')
            ch(r, c);
        else {
            c = get(r);
            if ((c | 32) < 'a' || (c | 32) > 'z') {
                if (c == '\'') {
                    n = hex(get(r));
                    v = hex(get(r));
                    if (n >= 0 && v >= 0)
                        ch(r, n * 16 + v);
                } else if (c == '*')
                    G.skip = 1;
                else if (c == '~')
                    ch(r, 0xA0);
                else if (c == '_')
                    ch(r, '-');
                else if (c == '\r' || c == '\n') {
                    if (!G.skip && G.dest == D_TEXT)
                        par(r);
                } else if (c == '\\' || c == '{' || c == '}')
                    ch(r, c);
                continue;
            }
            for (i = 0; (c | 32) >= 'a' && (c | 32) <= 'z'; c = get(r))
                if (i < 31)
                    w[i++] = (char)c;
            w[i] = 0;
            v = has = neg = 0;
            if (c == '-') {
                neg = 1;
                c = get(r);
            }
            for (; c >= '0' && c <= '9'; c = get(r))
                v = v * 10 + c - '0', has = 1;
            if (c != ' ')
                r->back = c;
            word(r, w, has, neg ? -v : v);
        }
    }
}
static int is_rtf(const char *b, LONG n) { return n >= 5 && req(b, "{\\rtf", 5); }

static void cut_runs(struct runs *q, int n)         /* nichts ab n            */
{
    while (q->n > 1 && q->r[q->n - 1].cp >= n)
        q->n--;
}
static LONG load(struct ed *e, UINT how, struct rd *r)
{
    int a = 0, b = e->len, sel = (how & SFF_SELECTION) != 0;
    r->e = e;
    r->back = r->lastc = -1;
    r->b = ra(BUF);
    if (sel) {
        a = e->a < e->b ? e->a : e->b;
        b = e->a < e->b ? e->b : e->a;
    }
    fill(r);
    if ((how & 0xF) == SF_RTF || (how & 0xF) == SF_RTFNOOBJS) {
        if (is_rtf(r->b, r->n)) {
            r->g = ra((r->mg = 16) * sizeof(*r->g));
            r->g[0].uc = 1;
            r->g[0].p.align = PFA_LEFT;
            r->g[0].c = e->cf[sel ? insfmt(e, a) : e->defc];
            r->lastc = cfadd(e, &r->g[0].c);
            rtf(r);
            if (r->ng >= 0 && r->ps < r->f.n || !r->f.p.n)
                run_add(&r->f.p, r->ps, pfadd(e, &G.p));
            if (!r->f.c.n)
                run_add(&r->f.c, 0, cfadd(e, &G.c));
            if (!r->f.t)
                r->f.t = ra(1);
            if (!sel && r->f.n > 1 && r->ps == r->f.n) {      /* das letzte \\par beendet nur den Text */
                r->f.n -= 2;
                cut_runs(&r->f.c, r->f.n);
                cut_runs(&r->f.p, r->f.n);
            }
        } else {                                    /* kein RTF: Feld leer, wie 1.0 */
            if (r->s)
                r->s->dwError = (DWORD)-16;
            frag_plain(e, &r->f, "", 0, 0, 0);
        }
    } else {
        char *t = 0;
        int n = 0, cap = 0;
        do {
            if (n + r->n + 1 > cap)
                t = rg(t, cap = 2 * n + r->n + 1);
            rcpy(t + n, r->b, r->n);
            n += r->n;
        } while (fill(r));
        frag_plain(e, &r->f, t, n, sel ? insfmt(e, a) : e->defc, sel ? rget(&e->p, a) : rget(&e->p, 0));
        rfree(t);
    }
    {
        int n = r->f.n;
        replace(e, a, b, &r->f, sel);
        if (!sel) {
            undo_drop(e);
            a = 0, n = 0;
        }
        setsel(e, a + n, a + n, 0);
        changed(e);
    }
    frag_free(&r->f);
    rfree(r->b);
    rfree(r->g);
    rfree(r->fo);
    return r->total;
}
LONG stream_in(struct ed *e, UINT how, EDITSTREAM *s)
{
    struct rd *r = ra(sizeof(*r));
    LONG n;
    s->dwError = 0;
    r->s = s;
    n = load(e, how, r);
    rfree(r);
    return n;
}

LONG load_mem(struct ed *e, UINT how, const char *p, int n)
{
    struct rd *r = ra(sizeof(*r));
    LONG k;
    r->m = p;
    r->mn = n;
    k = load(e, how, r);
    rfree(r);
    return k;
}

/* ---- Schreiben -------------------------------------------------------------------------------- */
struct wr { EDITSTREAM *s; HGLOBAL g; LONG n, max; char b[512]; int k; LONG total; int err; };
static void flush(struct wr *w)
{
    LONG done = 0, i;
    if (!w->k || w->err)
        return;
    if (w->s) {
        for (i = 0; i < w->k; i += done) {
            done = 0;
            if ((w->s->dwError = w->s->pfnCallback(w->s->dwCookie, (LPBYTE)w->b + i, w->k - i, &done)) != 0 || done <= 0) {
                w->err = 1;
                break;
            }
            w->total += done;
        }
    } else {
        if (w->n + w->k + 1 > w->max)
            w->g = w->g ? GlobalReAlloc(w->g, w->max = w->n + w->k + w->max / 2 + 1024, GMEM_MOVEABLE | GMEM_ZEROINIT) :
                          GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE | GMEM_ZEROINIT, w->max = w->k + 1024);
        if (w->g) {
            rcpy((char *)GlobalLock(w->g) + w->n, w->b, w->k);
            GlobalUnlock(w->g);
            w->n += w->k;
        }
    }
    w->k = 0;
}
static void put(struct wr *w, const char *s, int n)
{
    while (n--) {
        if (w->k == sizeof(w->b))
            flush(w);
        w->b[w->k++] = *s++;
    }
}
#define PS(w, s) put(w, s, sizeof(s) - 1)
static void __cdecl pf(struct wr *w, const char *f, ...)
{
    char b[128];
    va_list a;
    va_start(a, f);
    put(w, b, wvsprintfA(b, f, a));
    va_end(a);
}
static void parout(struct wr *w, const struct pf *p)
{
    int i;
    PS(w, "\\pard");
    if (p->num == PFN_BULLET)
        pf(w, "{\\*\\pn\\pnlvlblt\\pnf0\\pnindent%d{\\pntxtb\\'b7}}", p->offs > 0 ? p->offs : 0);
    if (p->offs)
        pf(w, "\\fi%d", -p->offs);
    if (p->start + p->offs)
        pf(w, "\\li%d", p->start + p->offs);
    if (p->right)
        pf(w, "\\ri%d", p->right);
    if (p->align == PFA_RIGHT || p->align == PFA_CENTER)
        put(w, p->align == PFA_RIGHT ? "\\qr" : "\\qc", 3);
    for (i = 0; i < p->ntab; i++)
        pf(w, "\\tx%d", p->tab[i]);
}
/* Schrift und Farbe eines Formats: Nummer in den Tabellen am Anfang. Dort
   steht nur, was das Stueck braucht (use[]), jedes einmal */
static int samef(struct ed *e, int a, int b) { return e->cf[a].cs == e->cf[b].cs && !lstrcmpA(e->cf[a].face, e->cf[b].face); }
static int samec(struct ed *e, int a, int b) { return e->cf[a].col == e->cf[b].col; }
static int first(struct ed *e, const u8 *use, int c, int col)
{
    int i;
    for (i = 0; i < c; i++)
        if (use[i] && (col ? !(e->cf[i].eff & CFE_AUTOCOLOR) && samec(e, i, c) : samef(e, i, c)))
            return 0;
    return use[c] && !(col && e->cf[c].eff & CFE_AUTOCOLOR);
}
static int fontno(struct ed *e, const u8 *use, int c)
{
    int i, n = 0;
    for (i = 0; i < c && !(use[i] && samef(e, i, c)); i++)
        n += first(e, use, i, 0);
    return n;
}
static int colno(struct ed *e, const u8 *use, int c)    /* 0 = automatisch    */
{
    int i, n = 1;
    if (e->cf[c].eff & CFE_AUTOCOLOR)
        return 0;
    for (i = 0; i < c && !(use[i] && !(e->cf[i].eff & CFE_AUTOCOLOR) && samec(e, i, c)); i++)
        n += first(e, use, i, 1);
    return n;
}
static void eff(struct wr *w, DWORD old, DWORD neu, DWORD bit, const char *n)
{
    if ((old ^ neu) & bit)
        pf(w, neu & bit ? "\\%s" : "\\%s0", n);
}
static void rtfout(struct ed *e, struct wr *w, int a, int b)
{
    static const char *const fam[] = { "nil", "roman", "swiss", "modern", "script", "decor" };
    int i, r, old = -1, op = -1, k;
    struct cf z, *c;
    u8 *use = ra(e->ncf);
    for (i = ridx(&e->c, a); i < e->c.n && e->c.r[i].cp < b; i++)
        use[e->c.r[i].v] = 1;
    ZeroMemory(&z, sizeof(z));
    PS(w, "{\\rtf1\\ansi\\deff0\\deftab720{\\fonttbl");
    for (i = 0; i < e->ncf; i++)
        if (first(e, use, i, 0)) {
            c = &e->cf[i];
            k = c->pitch >> 4;
            pf(w, "{\\f%d\\f%s", fontno(e, use, i), fam[k < 6 ? k : 0]);
            if (c->cs)
                pf(w, "\\fcharset%d", c->cs);
            pf(w, " %s;}", c->face);
        }
    PS(w, "}\r\n{\\colortbl ;");
    for (i = 0; i < e->ncf; i++)
        if (first(e, use, i, 1))
            pf(w, "\\red%d\\green%d\\blue%d;", GetRValue(e->cf[i].col), GetGValue(e->cf[i].col), GetBValue(e->cf[i].col));
    PS(w, "}\r\n");
    for (i = a; i < b && !w->err;) {
        k = rget(&e->p, i);
        if (k != op)
            parout(w, &e->pf[k]);
        if (op < 0)
            PS(w, "\\plain");
        r = ridx(&e->c, i);
        if (k != op || e->c.r[r].v != old) {
            c = &e->cf[e->c.r[r].v];
            if (old < 0 || fontno(e, use, old) != fontno(e, use, e->c.r[r].v))
                pf(w, "\\f%d", fontno(e, use, e->c.r[r].v));
            if (old < 0 || z.h != c->h)
                pf(w, "\\fs%d", (c->h + 5) / 10);
            if (old < 0 ? !(c->eff & CFE_AUTOCOLOR) : colno(e, use, old) != colno(e, use, e->c.r[r].v))
                pf(w, "\\cf%d", colno(e, use, e->c.r[r].v));
            eff(w, z.eff, c->eff, CFE_BOLD, "b");
            eff(w, z.eff, c->eff, CFE_ITALIC, "i");
            eff(w, z.eff, c->eff, CFE_STRIKEOUT, "strike");
            eff(w, z.eff, c->eff, CFE_PROTECTED, "protect");
            if ((z.eff ^ c->eff) & CFE_UNDERLINE)
                pf(w, c->eff & CFE_UNDERLINE ? "\\ul" : "\\ulnone");
            if (z.off != c->off)
                pf(w, c->off < 0 ? "\\dn%d" : "\\up%d", (c->off < 0 ? -c->off : c->off) / 10);
            z = *c;
            old = e->c.r[r].v;
            PS(w, " ");
        }
        op = k;
        k = r + 1 < e->c.n && e->c.r[r + 1].cp < b ? e->c.r[r + 1].cp : b;
        for (; i < k; i++) {
            u8 x = e->t[i];
            if (isbr(e, i)) {
                PS(w, "\r\n\\par ");
                i += isbr(e, i);
                break;                              /* neuer Absatz: Format pruefen */
            }
            if (x == '\t')
                PS(w, "\\tab ");
            else if (x == '\v')
                PS(w, "\\line ");
            else if (x == '\\' || x == '{' || x == '}')
                pf(w, "\\%c", x);
            else if (x >= 0x80)
                pf(w, "\\'%02x", x);
            else
                put(w, (const char *)&x, 1);
        }
    }
    PS(w, "}\r\n");
    rfree(use);
}
LONG stream_out(struct ed *e, UINT how, EDITSTREAM *s)
{
    struct wr *w = ra(sizeof(*w));
    int a = 0, b = e->len;
    LONG n;
    if (how & SFF_SELECTION) {
        a = e->a < e->b ? e->a : e->b;
        b = e->a < e->b ? e->b : e->a;
    }
    s->dwError = 0;
    w->s = s;
    if ((how & 0xF) == SF_RTF || (how & 0xF) == SF_RTFNOOBJS)
        rtfout(e, w, a, b);
    else
        for (; a < b; a++)
            put(w, e->t[a] == '\v' ? "\r\n" : e->t + a, e->t[a] == '\v' ? 2 : 1);
    flush(w);
    n = w->total;
    rfree(w);
    return n;
}

/* ---- Zwischenablage --------------------------------------------------------------------------- */
static UINT cf_rtf(void)
{
    static UINT f;
    return f ? f : (f = RegisterClipboardFormatA("Rich Text Format"));
}
void copy(struct ed *e)
{
    int a = e->a < e->b ? e->a : e->b, b = e->a < e->b ? e->b : e->a, i;
    struct wr *w;
    if (a == b || !OpenClipboard(e->h))
        return;
    EmptyClipboard();
    w = ra(sizeof(*w));
    rtfout(e, w, a, b);
    flush(w);
    if (w->g)
        SetClipboardData(cf_rtf(), w->g);
    ZeroMemory(w, sizeof(*w));
    for (i = a; i < b; i++)
        put(w, e->t[i] == '\v' ? "\r\n" : e->t + i, e->t[i] == '\v' ? 2 : 1);
    put(w, "", 1);
    flush(w);
    if (w->g)
        SetClipboardData(CF_TEXT, w->g);
    rfree(w);
    CloseClipboard();
}
int can_paste(UINT f)
{
    if (f)
        return (f == CF_TEXT || f == cf_rtf()) && IsClipboardFormatAvailable(f);
    return IsClipboardFormatAvailable(CF_TEXT) || IsClipboardFormatAvailable(cf_rtf());
}
void paste(struct ed *e, UINT f)
{
    HGLOBAL g;
    if (!OpenClipboard(e->h))
        return;
    if (!f)
        f = IsClipboardFormatAvailable(cf_rtf()) ? cf_rtf() : CF_TEXT;
    if ((f == CF_TEXT || f == cf_rtf()) && (g = GetClipboardData(f)) != 0) {
        const char *p = GlobalLock(g);
        int n = (int)GlobalSize(g), i;
        if (p) {
            for (i = 0; i < n && p[i]; i++)
                ;
            load_mem(e, (f == CF_TEXT ? SF_TEXT : SF_RTF) | SFF_SELECTION, p, i);
            GlobalUnlock(g);
        }
    }
    CloseClipboard();
}
