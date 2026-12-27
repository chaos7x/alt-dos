/* SPDX-License-Identifier: GPL-2.0-or-later */
/* RICHED32.DLL - Umbruch, Zeichnen, Lage und Zeichen, Seiten (win32/rich/rich.h) */
#include "rich.h"

#define TW(v, dpi) MulDiv(v, dpi, 1440)

/* ---- Schriften je Geraet, Breiten aus einer Tabelle ------------------------------------------- */
void dev_free(struct dev *d)
{
    int i;
    for (i = 0; i < d->nf; i++)
        if (d->f[i]) {
            DeleteObject(d->f[i]->h);
            rfree(d->f[i]);
        }
    rfree(d->f);
    d->f = 0;
    d->nf = 0;
}
struct fnt *fntof(struct ed *e, struct dev *d, int i)
{
    struct cf *c = &e->cf[i];
    struct fnt *f;
    LOGFONTA l;
    TEXTMETRICA tm;
    HGDIOBJ o;
    int w[256], k, h;
    if (i >= d->nf) {
        d->f = rg(d->f, (e->ncf + 8) * sizeof(*d->f));
        d->nf = e->ncf + 8;
    }
    if (d->f[i])
        return d->f[i];
    f = d->f[i] = ra(sizeof(*f));
    ZeroMemory(&l, sizeof(l));
    h = c->off ? c->h * 2 / 3 : c->h;               /* hoch- und tiefgestellt kleiner */
    l.lfHeight = -TW(h, d->dy);
    if (!l.lfHeight)
        l.lfHeight = -1;
    l.lfWeight = c->eff & CFE_BOLD ? FW_BOLD : FW_NORMAL;
    l.lfItalic = (c->eff & CFE_ITALIC) != 0;
    l.lfUnderline = (c->eff & CFE_UNDERLINE) != 0;
    l.lfStrikeOut = (c->eff & CFE_STRIKEOUT) != 0;
    l.lfCharSet = c->cs;
    l.lfPitchAndFamily = c->pitch;
    lstrcpynA(l.lfFaceName, c->face, LF_FACESIZE);
    f->h = CreateFontIndirectA(&l);
    o = SelectObject(d->dc, f->h);
    GetTextMetricsA(d->dc, &tm);
    if (!GetCharWidth32A(d->dc, 0, 255, w))
        for (k = 0; k < 256; k++)
            w[k] = tm.tmAveCharWidth;
    for (k = 0; k < 256; k++)
        f->w[k] = (short)w[k];
    SelectObject(d->dc, o);
    f->up = (short)TW(c->off, d->dy);
    f->asc = (short)(tm.tmAscent + f->up);
    f->desc = (short)(tm.tmDescent - f->up);
    return f;
}

/* ---- Umbruch --------------------------------------------------------------------------------- */
static int nexttab(const struct pf *p, int x, int dpi)
{
    int i, t;
    for (i = 0; i < p->ntab; i++)
        if ((t = TW(p->tab[i] & 0xFFFFFF, dpi)) > x)
            return t;
    t = TW(720, dpi);
    return (x / t + 1) * t;
}
static int left_of(struct ed *e, struct dev *d, const struct pf *p, int cp)
{
    int l = p->start;
    if (cp && !begins(e, cp) || p->num)       /* Folgezeile; Punkt steht davor */
        l += p->offs;
    return l > 0 ? TW(l, d->dx) : 0;
}
/* Eine Zeile ab cp auf width Bildpunkte -> l (ohne y) */
static void wrap(struct ed *e, struct dev *d, int cp, int width, struct ln *l)
{
    const struct pf *p = &e->pf[rget(&e->p, cp)];
    const char *t = e->t;
    int left = left_of(e, d, p, cp), right = width - TW(p->right, d->dx);
    int x = left, vis = left, brk = -1, bvis = 0, i = cp, r = ridx(&e->c, cp), stop, k, asc = 0, desc = 0, soft = 1;
    struct fnt *f = 0;
    if (right < left + 8)
        right = left + 8;
    stop = cp;
    for (;; i++) {
        int w;
        if (i >= stop) {
            if (i > cp)
                r++;
            stop = r + 1 < e->c.n ? e->c.r[r + 1].cp : e->len + 1;
            f = fntof(e, d, e->c.r[r].v);
        }
        if (i >= e->len || isbr(e, i)) {
            l->next = i >= e->len ? e->len + 1 : i + isbr(e, i);
            soft = 0;
            break;
        }
        if (t[i] == '\v') {
            l->next = i + 1;
            soft = 0;
            break;
        }
        w = t[i] == '\t' ? nexttab(p, x, d->dx) - x : f->w[(u8)t[i]];
        if (x + w > right && !e->nowrap && t[i] != ' ' && i > cp) {
            if (brk > cp)
                l->next = brk, vis = bvis;
            else
                l->next = i;
            break;
        }
        x += w;
        if (t[i] != ' ')
            vis = x;
        if (t[i] == ' ' || t[i] == '\t' || t[i] == '-')
            brk = i + 1, bvis = vis;
    }
    for (k = ridx(&e->c, cp); k < e->c.n && (e->c.r[k].cp < l->next || k == ridx(&e->c, cp)); k++) {
        if (e->c.r[k].cp >= e->len && l->next > e->len && cp < e->len)
            break;                                  /* das leere Ende zaehlt nur allein */
        f = fntof(e, d, e->c.r[k].v);
        if (f->asc > asc)
            asc = f->asc;
        if (f->desc > desc)
            desc = f->desc;
    }
    k = right - vis;
    l->cp = cp;
    l->x = (short)(left + (e->nowrap || k < 0 ? 0 : p->align == PFA_RIGHT ? k : p->align == PFA_CENTER ? k / 2 : 0));
    l->w = (short)(vis - left);
    l->h = (short)(asc + desc);
    l->asc = (short)asc;
    (void)soft;
}
static int textw(struct ed *e) { return e->rc.right - e->rc.left; }

int height(struct ed *e) { return e->nl ? e->l[e->nl - 1].y + e->l[e->nl - 1].h : 0; }

/* Nach einer Aenderung [a, a + oldn) -> newn Zeichen neu umbrechen: ab dem
   Absatz davor, bis ein alter Absatzanfang wieder passt. Neu gezeichnet wird
   nur, was sich verschiebt */
void layout(struct ed *e, int a, int oldn, int newn)
{
    struct ln *o = e->l, *n = 0;
    int ps = pstart(e, a), i0, j, k = 0, max = 0, cp, y, y0, dlt = newn - oldn, dy, i;
    RECT r;
    for (i0 = 0; i0 < e->nl && o[i0].cp < ps; i0++)
        ;
    j = i0;
    y0 = y = i0 < e->nl ? o[i0].y : height(e);
    for (cp = ps; cp <= e->len;) {
        if (cp >= a + newn && cp > ps && begins(e, cp)) {
            while (j < e->nl && o[j].cp + dlt < cp)
                j++;
            if (j < e->nl && o[j].cp + dlt == cp && o[j].cp > a + oldn - (oldn == 0))
                break;
        }
        if (k == max)
            n = rg(n, (max = max * 2 + 16) * sizeof(*n));
        wrap(e, &e->d, cp, textw(e), &n[k]);
        n[k].y = y;
        y += n[k].h;
        cp = n[k++].next;
    }
    if (cp > e->len)
        j = e->nl;
    dy = j < e->nl ? y - o[j].y : 0;
    for (i = j; i < e->nl; i++) {
        o[i].cp += dlt;
        o[i].next += dlt;
        o[i].y += dy;
    }
    i = i0 + k + (e->nl - j);                       /* neue Zahl          */
    r = e->rc;
    if (i > e->ml) {
        e->ml = i + i / 8 + 32;
        e->l = rg(e->l, e->ml * sizeof(*n));
    }
    rcpy(e->l + i0 + k, e->l + j, (e->nl - j) * sizeof(*n));
    rcpy(e->l + i0, n, k * sizeof(*n));
    if (j < e->nl && !dy && i == e->nl)
        r.bottom = r.top + y - e->yoff < r.bottom ? r.top + y - e->yoff : r.bottom;
    e->nl = i;
    rfree(n);
    r.top += y0 - e->yoff > 0 ? y0 - e->yoff : 0;
    if (r.bottom > r.top)
        InvalidateRect(e->h, &r, FALSE);
    for (i = i0, y = i0 ? e->wide : 0; i < i0 + k; i++)
        if (e->l[i].x + e->l[i].w > y)
            y = e->l[i].x + e->l[i].w;
    e->wide = y;
}
void layall(struct ed *e)
{
    e->nl = 0;
    layout(e, 0, e->len, e->len);
}

/* ---- Lage <-> Zeichen ------------------------------------------------------------------------- */
int line_of(struct ed *e, int cp, int eol)
{
    int a = 0, b = e->nl - 1, m;
    while (a < b) {
        m = (a + b + 1) / 2;
        if (e->l[m].cp <= cp)
            a = m;
        else
            b = m - 1;
    }
    return eol && a && e->l[a].cp == cp && !begins(e, cp) ? a - 1 : a;
}
/* Zeichen der Zeile durchgehen: bis cp (x < 0) oder bis zur Lage x */
static int walk(struct ed *e, const struct ln *l, int cp, int x, int *px)
{
    const struct pf *p = &e->pf[rget(&e->p, l->cp)];
    int i = l->cp, r = ridx(&e->c, i), stop = i, w, q = l->x;
    struct fnt *f = 0;
    for (; i < l->next && i < e->len; i++) {
        if (i >= stop) {
            if (i > l->cp)
                r++;
            stop = r + 1 < e->c.n ? e->c.r[r + 1].cp : e->len + 1;
            f = fntof(e, &e->d, e->c.r[r].v);
        }
        if (px && i >= cp || isbr(e, i) || e->t[i] == '\v')
            break;
        w = e->t[i] == '\t' ? nexttab(p, q, e->d.dx) - q : f->w[(u8)e->t[i]];
        if (!px && x < q + w / 2)
            break;
        q += w;
    }
    if (px)
        *px = q;
    return i;
}
int x_of(struct ed *e, int i, int cp)
{
    int x;
    walk(e, &e->l[i], cp, 0, &x);
    return x;
}
int cp_in(struct ed *e, int i, int x) { return walk(e, &e->l[i], 0, x, 0); }
int cp_at(struct ed *e, int x, int y, int *eol)
{
    int a = 0, b = e->nl - 1, m, cp;
    x += e->xoff - e->rc.left;
    y += e->yoff - e->rc.top;
    while (a < b) {
        m = (a + b + 1) / 2;
        if (e->l[m].y <= y)
            a = m;
        else
            b = m - 1;
    }
    cp = cp_in(e, a, x);
    if (eol)
        *eol = cp == e->l[a].next && cp <= e->len && a + 1 < e->nl;
    return cp;
}

/* ---- Zeichnen --------------------------------------------------------------------------------- */
/* Zeile mit linkem Rand x0 und Oberkante y; a..b hervorgehoben */
static void drawln(struct ed *e, struct dev *d, HDC dc, const struct ln *l, int x0, int y, int a, int b,
                   int right)
{
    const struct pf *p = &e->pf[rget(&e->p, l->cp)];
    int i = l->cp, x = l->x, end = l->next, k, r, w, n;
    COLORREF bk = e->sysbk ? GetSysColor(COLOR_WINDOW) : e->bk, fg = GetSysColor(COLOR_WINDOWTEXT);
    int scr = d == &e->d;
    RECT q;
    if (scr) {
        SetRect(&q, x0 - 2, y, x0 + x, y + l->h);
        SetBkColor(dc, bk);
        ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &q, "", 0, 0);
    }
    SetBkMode(dc, TRANSPARENT);
    if (p->num == PFN_BULLET && (!i || begins(e, i))) {      /* Punkt         */
        struct fnt *f = fntof(e, d, rget(&e->c, i));
        int s = (f->asc + f->desc) / 5 + 1, bx = x0 + TW(p->start > 0 ? p->start : 0, d->dx) + s / 2;
        int by = y + l->asc - s - (f->asc - s) / 4;
        HGDIOBJ o = SelectObject(dc, CreateSolidBrush(fg)), pn = SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, bx, by, bx + s + 1, by + s + 1);
        SelectObject(dc, pn);
        DeleteObject(SelectObject(dc, o));
    }
    while (i < end && i < e->len && !isbr(e, i) && e->t[i] != '\v') {
        struct cf *c;
        struct fnt *f;
        int sel = i >= a && i < b;
        r = ridx(&e->c, i);
        k = r + 1 < e->c.n ? e->c.r[r + 1].cp : e->len;
        if (k > end)
            k = end;
        if (i < a && k > a)
            k = a;
        else if (sel && k > b)
            k = b;
        c = &e->cf[e->c.r[r].v];
        f = fntof(e, d, e->c.r[r].v);
        if (e->t[i] == '\t') {
            w = nexttab(p, x, d->dx) - x;
            n = 1;
        } else
            for (w = n = 0; i + n < k && n < 240 && e->t[i + n] != '\t' && !isbr(e, i + n) &&
                            e->t[i + n] != '\v'; n++)
                w += f->w[(u8)e->t[i + n]];
        SetRect(&q, x0 + x, y, x0 + x + w, y + l->h);
        SetBkColor(dc, sel ? GetSysColor(COLOR_HIGHLIGHT) : bk);
        SetTextColor(dc, sel ? GetSysColor(COLOR_HIGHLIGHTTEXT) : c->eff & CFE_AUTOCOLOR ? fg : c->col);
        if (scr)
            ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &q, "", 0, 0);
        if (e->t[i] != '\t' && x0 + x < right) {
            HGDIOBJ o = SelectObject(dc, f->h);
            SetTextAlign(dc, TA_BASELINE | TA_LEFT);
            ExtTextOutA(dc, x0 + x, y + l->asc - f->up, 0, 0, e->t + i, n, 0);
            SetTextAlign(dc, TA_TOP | TA_LEFT);
            SelectObject(dc, o);
        }
        x += w;
        i += n;
    }
    if (scr) {
        if (i >= a && i < b && i < e->len) {        /* Absatzende gewaehlt */
            SetRect(&q, x0 + x, y, x0 + x + l->h / 3, y + l->h);
            SetBkColor(dc, GetSysColor(COLOR_HIGHLIGHT));
            ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &q, "", 0, 0);
            x += l->h / 3;
        }
        SetRect(&q, x0 + x, y, right, y + l->h);
        SetBkColor(dc, bk);
        if (q.right > q.left)
            ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &q, "", 0, 0);
    }
}
void draw(struct ed *e, HDC dc, const RECT *u)
{
    RECT c, r;
    int i, y, a = e->a < e->b ? e->a : e->b, b = e->a < e->b ? e->b : e->a;
    HBRUSH br = CreateSolidBrush(e->sysbk ? GetSysColor(COLOR_WINDOW) : e->bk);
    if (e->hide || !e->focus && !(e->opt & ECO_NOHIDESEL))
        a = b = 0;
    GetClientRect(e->h, &c);
    SetRect(&r, 0, 0, c.right, e->rc.top);
    FillRect(dc, &r, br);
    SetRect(&r, 0, 0, e->rc.left, c.bottom);
    FillRect(dc, &r, br);
    SaveDC(dc);
    IntersectClipRect(dc, e->rc.left > 1 ? e->rc.left - 2 : 0, e->rc.top, c.right, c.bottom);
    for (i = 0; i < e->nl; i++) {
        y = e->rc.top + e->l[i].y - e->yoff;
        if (y + e->l[i].h <= u->top)
            continue;
        if (y >= u->bottom)
            break;
        drawln(e, &e->d, dc, &e->l[i], e->rc.left - e->xoff, y, a, b, c.right);
    }
    RestoreDC(dc, -1);
    y = e->rc.top + height(e) - e->yoff;
    SetRect(&r, 0, y, c.right, c.bottom);
    if (r.bottom > r.top)
        FillRect(dc, &r, br);
    DeleteObject(br);
}

/* ---- Seiten ----------------------------------------------------------------------------------- */
LONG format_range(struct ed *e, int render, FORMATRANGE *f)
{
    int dx, dy, w, bot, y, cp, end, wrapold = e->nowrap, hx, hy, meta;
    struct ln l;
    if (!f) {
        dev_free(&e->pr);
        e->pr.dx = 0;
        return 0;
    }
    dx = GetDeviceCaps(f->hdcTarget ? f->hdcTarget : f->hdc, LOGPIXELSX);
    dy = GetDeviceCaps(f->hdcTarget ? f->hdcTarget : f->hdc, LOGPIXELSY);
    if (dx != e->pr.dx || dy != e->pr.dy)
        dev_free(&e->pr);
    e->pr.dx = dx;
    e->pr.dy = dy;
    e->pr.dc = f->hdcTarget ? f->hdcTarget : f->hdc;
    hx = GetDeviceCaps(f->hdc, LOGPIXELSX);
    hy = GetDeviceCaps(f->hdc, LOGPIXELSY);
    meta = GetDeviceCaps(f->hdc, TECHNOLOGY) == DT_METAFILE;
    if (meta || hx <= 0 || hy <= 0)     /* Metadatei: keine eigene Dichte */
        hx = dx, hy = dy;
    if (render) {
        /* gerechnet wird in Punkten des Ziels, der DC zum Malen kann
           groeber sein (Seitenansicht von MFC): umrechnen lassen          */
        SaveDC(f->hdc);
        if (meta) {
            /* wer die Metadatei abspielt, setzt nur Abbildungsart und
               Viewport: die Flaeche in Punkten steht im Bild (Objekt von
               WordPad in einem Dokument)                                 */
            SetWindowOrgEx(f->hdc, TW(f->rc.left, dx), TW(f->rc.top, dy), 0);
            SetWindowExtEx(f->hdc, TW(f->rc.right - f->rc.left, dx), TW(f->rc.bottom - f->rc.top, dy), 0);
        }
        if (hx != dx || hy != dy) {
            if (GetMapMode(f->hdc) == MM_TEXT) {
                SetMapMode(f->hdc, MM_ANISOTROPIC);
                SetWindowExtEx(f->hdc, dx, dy, 0);
                SetViewportExtEx(f->hdc, hx, hy, 0);
            } else
                ScaleWindowExtEx(f->hdc, dx, hx, dy, hy, 0);
        }
    }
    w = TW(f->rc.right - f->rc.left, dx);
    y = TW(f->rc.top, dy);
    bot = TW(f->rc.bottom, dy);
    cp = snap(e, f->chrg.cpMin);
    end = f->chrg.cpMax < 0 || f->chrg.cpMax > e->len ? e->len : f->chrg.cpMax;
    e->nowrap = 0;
    while (cp < end) {
        wrap(e, &e->pr, cp, w, &l);
        if (y + l.h > bot && y > TW(f->rc.top, dy))
            break;
        if (l.next > end)
            l.next = end;
        if (render)
            drawln(e, &e->pr, f->hdc, &l, TW(f->rc.left, dx), y, 0, 0, 32000);
        y += l.h;
        cp = l.next;
    }
    if (render)
        RestoreDC(f->hdc, -1);
    e->nowrap = wrapold;
    /* passt der ganze Text, liest der Aufrufer ab, wie hoch er ist (MFC) */
    if (cp >= end)
        f->rc.bottom = y * 1440 / dy;
    return cp > e->len ? e->len : cp;
}
