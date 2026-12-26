/* SPDX-License-Identifier: GPL-2.0-or-later */
/* RICHED32.DLL - Text, Formate als Laeufe, Rueckgaengig (win32/rich/rich.h) */
#include "rich.h"

void *ra(UINT n) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n ? n : 1); }
void *rg(void *p, UINT n) { return p ? HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p, n) : ra(n); }
void rfree(void *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }
/* Der Text wird bei jeder Taste verschoben, daher ganze Doppelworte */
static void up(void *d, const void *s, UINT n);
#pragma aux up = "mov eax, ecx" "shr ecx, 2" "cld" "rep movsd" "mov ecx, eax" "and ecx, 3" "rep movsb" \
    parm [edi] [esi] [ecx] modify [eax ecx esi edi];
static void down(void *d, const void *s, UINT n);   /* d, s: je letztes Byte  */
#pragma aux down = "std" "mov eax, ecx" "and ecx, 3" "rep movsb" "mov ecx, eax" "shr ecx, 2" \
    "sub esi, 3" "sub edi, 3" "rep movsd" "cld" parm [edi] [esi] [ecx] modify [eax ecx esi edi];
static void clr(void *d, UINT n);
#pragma aux clr = "xor eax, eax" "cld" "rep stosb" parm [edi] [ecx] modify [eax ecx edi];
void rzero(void *p, UINT n) { clr(p, n); }
void rcpy(void *d, const void *s, UINT n)
{
    if (!n)
        return;
    if ((u8 *)d <= (u8 *)s || (u8 *)d >= (u8 *)s + n)
        up(d, s, n);
    else
        down((u8 *)d + n - 1, (u8 *)s + n - 1, n);
}
int req(const void *a, const void *b, UINT n)
{
    const u8 *x = a, *y = b;
    while (n && *x == *y)
        n--, x++, y++;
    return !n;
}

/* ---- Laeufe ---------------------------------------------------------------------------------- */
static void need(struct runs *r, int n)
{
    if (n > r->max)
        r->r = rg(r->r, (r->max = n + 16) * sizeof(struct run));
}
int ridx(const struct runs *r, int cp)
{
    int a = 0, b = r->n - 1, m;
    while (a < b) {
        m = (a + b + 1) / 2;
        if (r->r[m].cp <= cp)
            a = m;
        else
            b = m - 1;
    }
    return a;
}
int rget(const struct runs *r, int cp) { return r->r[ridx(r, cp)].v; }
static int split(struct runs *r, int cp)            /* -> Lauf, der bei cp anfaengt */
{
    int i = ridx(r, cp);
    if (r->r[i].cp == cp)
        return i;
    need(r, r->n + 1);
    rcpy(r->r + i + 2, r->r + i + 1, (r->n - i - 1) * sizeof(struct run));
    r->r[i + 1].cp = cp;
    r->r[i + 1].v = r->r[i].v;
    r->n++;
    return i + 1;
}
static void merge(struct runs *r)
{
    int i, k = 0;
    for (i = 1; i < r->n; i++)
        if (r->r[i].v != r->r[k].v)
            r->r[++k] = r->r[i];
    r->n = k + 1;
}
void rset(struct runs *r, int a, int b, int end, int v)     /* [a, b), Bereich bis end */
{
    int i, k;
    if (a >= b)
        return;
    k = b < end ? split(r, b), 1 : 0;
    i = split(r, a);
    k = k ? ridx(r, b) : r->n;
    r->r[i].v = v;
    rcpy(r->r + i + 1, r->r + k, (r->n - k) * sizeof(struct run));
    r->n -= k - i - 1;
    merge(r);
}
static void rcut(struct runs *r, int a, int b)      /* b ist hoechstens len */
{
    int i, k;
    if (a >= b)
        return;
    split(r, a);
    k = split(r, b);
    i = ridx(r, a);
    rcpy(r->r + i, r->r + k, (r->n - k) * sizeof(struct run));
    r->n -= k - i;
    for (; i < r->n; i++)
        r->r[i].cp -= b - a;
    merge(r);
}
static void rput(struct runs *r, int a, int n, const struct runs *s)
{
    int i, k;
    if (!n)
        return;
    i = split(r, a);
    need(r, r->n + s->n);
    rcpy(r->r + i + s->n, r->r + i, (r->n - i) * sizeof(struct run));
    r->n += s->n;
    for (k = 0; k < s->n; k++) {
        r->r[i + k].cp = s->r[k].cp + a;
        r->r[i + k].v = s->r[k].v;
    }
    for (k = i + s->n; k < r->n; k++)
        r->r[k].cp += n;
    merge(r);
}
static void rtake(const struct runs *r, int a, int b, struct runs *d)
{
    int i;
    d->n = 0;
    for (i = ridx(r, a); i < r->n && (r->r[i].cp < b || !d->n); i++) {
        need(d, d->n + 1);
        d->r[d->n].cp = r->r[i].cp > a ? r->r[i].cp - a : 0;
        d->r[d->n++].v = r->r[i].v;
    }
}
static void rone(struct runs *d, int v)
{
    need(d, 1);
    d->n = 1;
    d->r[0].cp = 0;
    d->r[0].v = v;
}

/* ---- Formate, jedes nur einmal --------------------------------------------------------------- */
int cfadd(struct ed *e, const struct cf *c)
{
    struct cf x;
    int i;
    ZeroMemory(&x, sizeof(x));                      /* hinter dem Namen nur Nullen */
    x = *c;
    ZeroMemory(x.face, sizeof(x.face));
    lstrcpynA(x.face, c->face, sizeof(x.face));
    for (i = 0; i < e->ncf; i++)
        if (req(&e->cf[i], &x, sizeof(x)))
            return i;
    if (!(e->ncf & 15))
        e->cf = rg(e->cf, (e->ncf + 16) * sizeof(x));
    e->cf[e->ncf] = x;
    return e->ncf++;
}
int pfadd(struct ed *e, const struct pf *p)
{
    int i;
    for (i = 0; i < e->npf; i++)
        if (req(&e->pf[i], p, sizeof(*p)))
            return i;
    if (!(e->npf & 15))
        e->pf = rg(e->pf, (e->npf + 16) * sizeof(*p));
    e->pf[e->npf] = *p;
    return e->npf++;
}
void cfmix(struct cf *d, const CHARFORMATA *c)
{
    DWORD m = c->dwMask, k = m & (CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_PROTECTED);
    d->eff = (d->eff & ~k) | (c->dwEffects & k);
    if (m & CFM_SIZE)
        d->h = c->yHeight > 1638 * 20 ? 1638 * 20 : c->yHeight < 20 ? 20 : c->yHeight;
    if (m & CFM_OFFSET)
        d->off = c->yOffset;
    if (m & CFM_COLOR) {
        d->eff = (d->eff & ~CFE_AUTOCOLOR) | (c->dwEffects & CFE_AUTOCOLOR);
        d->col = c->dwEffects & CFE_AUTOCOLOR ? 0 : c->crTextColor;
    }
    if (m & CFM_FACE) {
        lstrcpynA(d->face, c->szFaceName, sizeof(d->face));
        d->pitch = c->bPitchAndFamily;
        d->cs = c->bCharSet;
    }
    if (m & CFM_CHARSET)
        d->cs = c->bCharSet;
}

/* ---- Text ------------------------------------------------------------------------------------ */
int isbr(struct ed *e, int cp)
{
    const char *t = e->t + cp;
    if (cp >= e->len || *t != '\r')
        return cp < e->len && *t == '\n';
    return t[1] == '\n' ? 2 : t[1] == '\r' && t[2] == '\n' ? 3 : 1;
}
int begins(struct ed *e, int cp)
{
    return cp > 0 && (e->t[cp - 1] == '\n' || e->t[cp - 1] == '\r' && isbr(e, cp - 1) == 1);
}
int snap(struct ed *e, int cp)
{
    if (cp < 0)
        return 0;
    if (cp > e->len)
        return e->len;
    while (cp && cp < e->len && isbr(e, cp) && e->t[cp - 1] == '\r' && !begins(e, cp))
        cp--;
    return cp;
}
int pstart(struct ed *e, int cp)
{
    if (cp > e->len)
        cp = e->len;
    while (cp && !begins(e, cp))
        cp--;
    return cp;
}
int pend(struct ed *e, int cp)
{
    while (cp < e->len && !isbr(e, cp))
        cp++;
    return cp < e->len ? cp + isbr(e, cp) : cp + 1;
}
void frag_free(struct frag *f)
{
    rfree(f->t);
    rfree(f->c.r);
    rfree(f->p.r);
    ZeroMemory(f, sizeof(*f));
}
/* Text ohne Format; ein einzeiliges Feld nimmt nur die erste Zeile */
void frag_plain(struct ed *e, struct frag *f, const char *s, int n, int cf, int pf)
{
    int i, one = !(e->st & ES_MULTILINE);
    ZeroMemory(f, sizeof(*f));
    for (i = 0; i < n && s[i] && !(one && (s[i] == '\r' || s[i] == '\n')); i++)
        ;
    f->t = ra(i + 1);
    f->n = i;
    rcpy(f->t, s, i);
    rone(&f->c, cf);
    rone(&f->p, pf);
}
static void take(struct ed *e, int a, int b, struct frag *f)
{
    ZeroMemory(f, sizeof(*f));
    f->n = b - a;
    f->t = ra(f->n + 1);
    rcpy(f->t, e->t + a, f->n);
    rtake(&e->c, a, b, &f->c);
    rtake(&e->p, a, b, &f->p);
}
void undo_drop(struct ed *e)
{
    frag_free(&e->un);
    e->unok = e->untyp = 0;
}
int insfmt(struct ed *e, int cp)
{
    if (e->ins >= 0)
        return e->ins;
    return rget(&e->c, cp && !begins(e, cp) ? cp - 1 : cp);
}
/* [a, b) durch f ersetzen; f bleibt dem Aufrufer. undo 0 = nicht merken,
   1 = eigener Schritt, 2 = Tippen (haengt sich an den vorigen Schritt) */
void replace(struct ed *e, int a, int b, struct frag *f, int un)
{
    int n = f->n, keep = rget(&e->p, a), inpar = pstart(e, a) != a, q;
    if (un == 2 && e->unok && e->untyp && a == b && a == e->unb)
        e->unb += n;                                /* weitergetippt      */
    else if (un) {
        undo_drop(e);
        take(e, a, b, &e->un);
        e->una = a;
        e->unb = a + n;
        e->unok = 1;
        e->untyp = un == 2;
    } else
        undo_drop(e);
    if (e->len - (b - a) + n + 1 > e->max) {
        e->max = e->len - (b - a) + n + 1;
        e->max += e->max / 8 + 256;
        e->t = rg(e->t, e->max);
    }
    rcpy(e->t + a + n, e->t + b, e->len - b);
    rcpy(e->t + a, f->t, n);
    rcut(&e->c, a, b);
    rcut(&e->p, a, b);
    rput(&e->c, a, n, &f->c);
    rput(&e->p, a, n, &f->p);
    e->len += n - (b - a);
    e->t[e->len] = 0;
    /* Ein Absatz hat ueberall sein eigenes Format: der angefangene behaelt
       seines, der hinter dem Einschub nimmt das seines Anfangs */
    if (inpar)
        rset(&e->p, a, pend(e, a), e->len + 1, keep);
    q = pstart(e, a + n);
    rset(&e->p, q, pend(e, a + n), e->len + 1, rget(&e->p, q));
    layout(e, a, b - a, n);
}
void undo(struct ed *e)
{
    struct frag f;
    int a = e->una, b = e->unb;
    if (!e->unok)
        return;
    f = e->un;
    ZeroMemory(&e->un, sizeof(e->un));
    e->unok = 0;
    replace(e, a, b, &f, 1);
    setsel(e, a + f.n, a + f.n, 0);
    frag_free(&f);
    e->untyp = 0;
}

/* ---- Formate setzen --------------------------------------------------------------------------- */
static void keep_fmt(struct ed *e, int a, int b)
{
    if (b > e->len)
        b = e->len;
    undo_drop(e);
    take(e, a, b, &e->un);
    e->una = a;
    e->unb = b;
    e->unok = 1;
}
void setchars(struct ed *e, int a, int b, const CHARFORMATA *c, int un)
{
    int i, x, y;
    struct cf f;
    if (un)
        keep_fmt(e, a, b);
    for (x = a; x < b; x = y) {
        i = ridx(&e->c, x);
        y = i + 1 < e->c.n && e->c.r[i + 1].cp < b ? e->c.r[i + 1].cp : b;
        f = e->cf[e->c.r[i].v];
        cfmix(&f, c);
        rset(&e->c, x, y, e->len + 1, cfadd(e, &f));
    }
    if (b > e->len)
        b = e->len;
    layout(e, a, b - a, b - a);
}
void setparas(struct ed *e, int a, int b, const PARAFORMAT *p, int un)
{
    DWORD m = p->dwMask;
    int x, y, i;
    a = pstart(e, a);
    y = pend(e, b > a && b <= e->len && begins(e, b) ? b - 1 : b);
    if (un)
        keep_fmt(e, a, y);
    for (x = a; x < y; x = pend(e, x)) {
        struct pf f = e->pf[rget(&e->p, x)];
        if (m & PFM_NUMBERING)
            f.num = p->wNumbering;
        if (m & PFM_ALIGNMENT)
            f.align = p->wAlignment;
        if ((m & (PFM_OFFSETINDENT & ~PFM_STARTINDENT)) == (PFM_OFFSETINDENT & ~PFM_STARTINDENT) &&
            !(m & PFM_STARTINDENT)) {
            f.start += p->dxStartIndent;            /* dazu, nicht statt  */
            if (f.start < 0)
                f.start = 0;
        }
        if (m & PFM_STARTINDENT)
            f.start = p->dxStartIndent;
        if (m & PFM_RIGHTINDENT)
            f.right = p->dxRightIndent;
        if (m & PFM_OFFSET)
            f.offs = p->dxOffset;
        if (m & PFM_TABSTOPS) {
            f.ntab = p->cTabCount < 0 ? 0 : p->cTabCount > MAX_TAB_STOPS ? MAX_TAB_STOPS : p->cTabCount;
            for (i = 0; i < MAX_TAB_STOPS; i++)
                f.tab[i] = i < f.ntab ? p->rgxTabs[i] : 0;
        }
        rset(&e->p, x, pend(e, x), e->len + 1, pfadd(e, &f));
    }
    if (y > e->len)
        y = e->len;
    layout(e, a, y - a, y - a);
}
