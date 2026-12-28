/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Seitendatei -> Bild -> Druckmodul
 *
 * Das Bild entsteht in Streifen von BAND Zeilen: fuer jeden laeuft die Seite einmal
 * durch, gezeichnet wird, was hineinreicht. Ein Streifen A4 mit 300 dpi braucht 40 KB
 * statt 1 MB fuer die Seite. Es gibt gleich nur Punkte, gerastert wird beim Zeichnen;
 * farbig in drei Ebenen Cyan, Magenta, Gelb.
 *
 * Drucker, die nur hoch drucken, bekommen Querseiten gedreht: Spalte x der Seite ist
 * Zeile w - 1 - x auf dem Papier (wie rot_rows in gui/print.c der 6.x). */
#include "../gui/gi.h"
#include "prn.h"
#include "render.h"

extern uint8_t *tt_block[];             /* gi.h nennt font.c nur schwach: das holt es dazu */
uint8_t **const prn_needs_font = tt_block;

short pdi_pcl(struct pdi_req *r), pdi_ps(struct pdi_req *r), pdi_dot(struct pdi_req *r);
static short (*const mod[])(struct pdi_req *) = { pdi_pcl, pdi_ps, pdi_dot };

#define BAND    128
#define OUTN    8192

static unsigned fh;
static struct pgf_head hd;
static struct prn_set set;
static struct pdi_job job;
static struct pdi_req rq;
static void *work;
static uint8_t *band, out[OUTN];
static unsigned out_at, out_n;
static uint8_t rot, planes, state, bad;
static unsigned PW, PH, bpr;              /* Bild fuer das Modul */
static unsigned y0, y1;                 /* Zeilen im Streifen */
static uint32_t page, next;             /* Stelle der Seite; hinter ihr */
static unsigned copy;
enum { RAW, START, PAGE, ROWS, ENDPAGE, END, DONE };

/* --- Datei --- */

static uint8_t rb[4096];
static uint32_t rb_at;
static unsigned rb_n;
static int rd(uint32_t at, void *p, unsigned n)
{
    uint8_t *d = p;
    while (n) {
        unsigned k;
        if (at < rb_at || at >= rb_at + rb_n) {
            unsigned long pos = at;
            rb_n = 0;
            if (DosSeek(fh, &pos))
                return 0;
            k = DosRead(fh, rb, sizeof rb);
            if (FAPI_FAILED(k) || !k)
                return 0;
            rb_at = at;
            rb_n = k;
        }
        k = rb_at + rb_n - at;
        k = k > n ? n : k;
        memcpy(d, rb + (at - rb_at), k);
        d += k;
        at += k;
        n -= k;
    }
    return 1;
}
/* 0 = Ende der Datei oder Unsinn */
static int rec(uint32_t at, struct pgf_rec *r)
{
    return rd(at, r, sizeof *r) && r->type && r->type <= PGF_END && r->len < 0x10000000 &&
           r->w >= 0 && r->h >= 0;
}
static uint32_t behind(uint32_t at, const struct pgf_rec *r)
{
    return at + sizeof *r + ((r->len + 3) & ~3U);
}

/* --- Punkte --- */

static struct rc clip;                  /* auf der Seite */

/* Raster 8 x 8: ab welcher Deckung ein Punkt gesetzt wird */
static const uint8_t bayer[8][8] = {
    { 0, 32, 8, 40, 2, 34, 10, 42 }, { 48, 16, 56, 24, 50, 18, 58, 26 },
    { 12, 44, 4, 36, 14, 46, 6, 38 }, { 60, 28, 52, 20, 62, 30, 54, 22 },
    { 3, 35, 11, 43, 1, 33, 9, 41 }, { 51, 19, 59, 27, 49, 17, 57, 25 },
    { 15, 47, 7, 39, 13, 45, 5, 37 }, { 63, 31, 55, 23, 61, 29, 53, 21 } };

static unsigned ink(uint32_t c, unsigned plane)         /* 0 bis 255 */
{
    unsigned r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
    return 255 - (planes == 1 ? (r * 77 + g * 151 + b * 28) >> 8 : plane == 0 ? r : plane == 1 ? g : b);
}
static uint8_t raster(unsigned v, unsigned y)           /* acht Punkte der Zeile y */
{
    unsigned i, p = 0;
    if (v == 255)
        return 0xFF;
    for (i = 0; v && i < 8; i++)
        if (v > bayer[y & 7][i] * 4U + 1)
            p |= 0x80U >> i;
    return (uint8_t)p;
}
static uint8_t *row(unsigned plane, unsigned y) { return band + (plane * BAND + y - y0) * bpr; }

/* Zeile y des Bildes, Spalten a bis b */
static void span(unsigned y, unsigned a, unsigned b, uint32_t c)
{
    unsigned k;
    for (k = 0; k < planes; k++) {
        uint8_t *p = row(k, y), v = raster(ink(c, k), y);
        unsigned i = a >> 3, e = b >> 3;
        uint8_t m = (uint8_t)(0xFF >> (a & 7)), z = (uint8_t)~(0xFF >> (b & 7));
        if (i == e) {
            m &= z;
            p[i] = (uint8_t)((p[i] & ~m) | (v & m));
            continue;
        }
        p[i] = (uint8_t)((p[i] & ~m) | (v & m));
        if (++i < e)
            memset(p + i, v, e - i);
        if (z)
            p[e] = (uint8_t)((p[e] & ~z) | (v & z));
    }
}
/* Rechteck der Seite -> Teil des Streifens; 0 = nichts davon */
static int part(int x, int y, int w, int h, struct rc *r)
{
    struct rc s = { 0, (int)y0, (int)PW, (int)y1 };
    *r = (struct rc){ x, y, x + w, y + h };
    if (!cut(r, &clip))
        return 0;
    if (rot)
        *r = (struct rc){ r->y0, (int)PH - r->x1, r->y1, (int)PH - r->x0 };
    return cut(r, &s);
}
/* font.c zeichnet hierueber; der DC ist ohne Bedeutung */
void d_fill(struct dc *d, int x, int y, int w, int h, uint32_t c)
{
    struct rc r;
    (void)d;
    if (part(x, y, w, h, &r))
        for (; r.y0 < r.y1; r.y0++)
            span((unsigned)r.y0, (unsigned)r.x0, (unsigned)r.x1, c);
}
static void dot(int x, int y, uint32_t c)       /* Seite; muss im Streifen liegen */
{
    unsigned k, i = (unsigned)(rot ? y : x), l = (unsigned)(rot ? (int)PH - 1 - x : y);
    uint8_t m = (uint8_t)(0x80 >> (i & 7));
    for (k = 0; k < planes; k++) {
        uint8_t *p = row(k, l) + (i >> 3);
        unsigned v = ink(c, k);
        if (v == 255 || v > bayer[l & 7][i & 7] * 4U + 1)
            *p |= m;
        else
            *p &= (uint8_t)~m;
    }
}
/* Teil des Streifens zurueck auf die Seite */
static struct rc back(struct rc r)
{
    return rot ? (struct rc){ (int)PH - r.y1, r.x0, (int)PH - r.y0, r.x1 } : r;
}
void d_mono(struct dc *d, int x, int y, int w, int h, const uint8_t *b, int stride, uint32_t fg)
{
    struct rc r;
    int i, l;
    unsigned k;
    (void)d;
    if (!part(x, y, w, h, &r))
        return;
    r = back(r);
    if (rot) {
        for (l = r.y0; l < r.y1; l++) {
            const uint8_t *q = b + (l - y) * stride;
            for (i = r.x0 - x; i < r.x1 - x; i++)
                if (!q[i >> 3])
                    i |= 7;
                else if (q[i >> 3] & 0x80 >> (i & 7))
                    dot(x + i, l, fg);
        }
        return;
    }
    for (l = r.y0; l < r.y1; l++) {
        const uint8_t *q = b + (l - y) * stride;
        for (k = 0; k < planes; k++) {
            uint8_t *p = row(k, (unsigned)l), v = raster(ink(fg, k), (unsigned)l);
            for (i = (r.x0 - x) & ~7; i < r.x1 - x; i += 8) {
                unsigned m = q[i >> 3], at = (unsigned)(x + i), s;
                if (i < r.x0 - x)               /* Raender */
                    m &= 0xFFU >> (r.x0 - x - i);
                if (i + 8 > r.x1 - x)
                    m &= 0xFF00U >> (r.x1 - x - i);
                m &= 0xFF;
                if (!m)
                    continue;
                s = at & 7;                     /* auch bei x < 0 richtig */
                if (m >> s) {
                    uint8_t *o = p + ((int)at >> 3);
                    *o = (uint8_t)((*o & ~(m >> s)) | (v & (m >> s)));
                }
                if ((m = m << (8 - s) & 0xFF) != 0) {
                    uint8_t *o = p + ((int)at >> 3) + 1;
                    *o = (uint8_t)((*o & ~m) | (v & m));
                }
            }
        }
    }
}
static void picture(const struct pgf_rec *r, uint32_t at)
{
    static uint32_t pal[256];
    static uint8_t t[1024];
    uint32_t size = r->type == PGF_PIC ? 1 : 4, sw = r->fg, sh = r->bg, lo = 0, n = 0, v;
    struct rc c;
    int x, y;
    if (!part(r->x, r->y, r->w, r->h, &c) || !sw || !sh || sw > 0x4000 || sh > 0x4000 ||
        r->len < (size == 1 ? sizeof pal : 0) + sw * sh * size)
        return;
    if (size == 1) {
        if (!rd(at, pal, sizeof pal))
            return;
        at += sizeof pal;
    }
    c = back(c);
    for (y = c.y0; y < c.y1; y++) {
        uint32_t line = (uint32_t)(y - r->y) * sh / (uint32_t)r->h * sw, end = line + sw, i;
        for (x = c.x0; x < c.x1; x++) {
            i = line + (uint32_t)(x - r->x) * sw / (uint32_t)r->w;
            if (i < lo || i >= lo + n) {        /* t: Punkte lo bis lo + n */
                lo = i;
                n = end - i > sizeof t / size ? sizeof t / size : end - i;
                if (!rd(at + lo * size, t, n * size))
                    return;
            }
            if (size == 4)
                memcpy(&v, t + 4 * (i - lo), 4);
            else
                v = pal[t[i - lo]];
            dot(x, y, v);
        }
    }
}
static void mono(const struct pgf_rec *r, uint32_t at)
{
    static uint8_t t[1024];
    struct rc c;
    int y;
    if (r->a > sizeof t || r->a < (r->w + 7) / 8 || r->len < (uint32_t)r->a * (uint32_t)r->h ||
        !part(r->x, r->y, r->w, r->h, &c))
        return;
    c = back(c);
    for (y = c.y0; y < c.y1; y++)
        if (rd(at + (uint32_t)(y - r->y) * r->a, t, r->a))
            d_mono(0, r->x, y, r->w, 1, t, r->a, r->fg);
}
static void text(const struct pgf_rec *r, uint32_t at, uint32_t font)
{
    static struct dc none;
    char t[256];
    struct pgf_font f;
    struct ttspec s;
    struct rc c;
    LOGFONT lf;
    unsigned n, i, no;
    int x = r->x;
    /* was ueber die Zelle ragt, gehoert auch dazu */
    if (!font || !part(r->x - r->h, r->y - r->h, r->w + 2 * r->h, 3 * r->h, &c) ||
        !rd(font, &f, sizeof f))
        return;
    memset(&lf, 0, sizeof lf);
    f.face[31] = 0;
    s_cpy(lf.lfFaceName, f.face, sizeof lf.lfFaceName);
    lf.lfHeight = -(int)f.em;
    lf.lfWeight = f.bold ? 700 : 400;
    lf.lfItalic = f.ital;
    lf.lfUnderline = f.line & 1;
    lf.lfStrikeOut = f.line >> 1 & 1;
    if (!tt_spec(&lf, &s) || (no = tt_use(&s)) < FT)
        return;
    for (i = 0; i < r->len; i += n) {
        n = r->len - i > sizeof t ? sizeof t : r->len - i;
        if (!rd(at + i, t, n))
            return;
        tt_text(&none, x, r->y, t, (int)n, no, r->fg, r->bg);
        x += tt_width(no, t, (int)n);
    }
}
static void draw(void)
{
    struct pgf_rec r;
    uint32_t at, font = 0;
    memset(band, 0, planes * BAND * bpr);
    clip = (struct rc){ 0, 0, rot ? (int)PH : (int)PW, rot ? (int)PW : (int)PH };
    for (at = page; rec(at, &r) && r.type != PGF_ENDPAGE && r.type < PGF_END; at = behind(at, &r)) {
        uint32_t p = at + sizeof r;
        switch (r.type) {
        case PGF_FILL: d_fill(0, r.x, r.y, r.w, r.h, r.fg); break;
        case PGF_FONT: font = r.len >= sizeof(struct pgf_font) ? p : 0; break;
        case PGF_TEXT: text(&r, p, font); break;
        case PGF_MONO: mono(&r, p); break;
        case PGF_PIC: case PGF_RGB: picture(&r, p); break;
        case PGF_CLIP:
            clip = (struct rc){ 0, 0, rot ? (int)PH : (int)PW, rot ? (int)PW : (int)PH };
            if (r.w) {
                struct rc c = { r.x, r.y, r.x + r.w, r.y + r.h };
                if (!cut(&clip, &c))
                    clip = (struct rc){ 0, 0, 0, 0 };
            }
            break;
        }
    }
}

/* --- Druckmodul --- */

static int call(unsigned cmd)           /* 1 = dasselbe noch einmal (PDI_MORE) */
{
    short r;
    rq.cmd = (uint16_t)cmd;
    rq.size = sizeof rq;
    rq.dev = set.d->dev;
    rq.work = work;
    rq.job = &job;
    rq.out = out + out_n;
    rq.outmax = (uint16_t)(OUTN - out_n);
    rq.outn = 0;
    r = mod[set.d->mod](&rq);
    out_n += rq.outn;
    if (r != PDI_OK && r != PDI_MORE)
        bad = 1;
    return r == PDI_MORE;
}
static void start(void)
{
    struct pdi_info i;
    unsigned k;
    prn_load(&set, hd.printer);
    set.orient = hd.orient;
    set.paper = hd.paper;
    set.dpi = hd.dpi;
    set.color = hd.color;
    set.copies = hd.copies ? hd.copies : 1;
    prn_geom(&set);
    tt_ansi = hd.ansi != 0;
    memset(&i, 0, sizeof i);
    memset(&rq, 0, sizeof rq);
    rq.cmd = PDI_INFO;
    rq.size = sizeof rq;
    rq.dev = set.d->dev;
    rq.out = (uint8_t *)&i;
    rq.outmax = sizeof i;
    mod[set.d->mod](&rq);
    rot = set.orient == 2 && set.d->caps & PDC_PORTRAIT;
    if (rot) {                          /* das Modul sieht ein Hochformat */
        set.orient = 1;
        k = set.pw; set.pw = set.ph; set.ph = k;
        k = set.ox; set.ox = set.oy; set.oy = k;
        k = set.w; set.w = set.h; set.h = k;
    }
    PW = set.w;
    PH = set.h;
    bpr = (PW + 7) >> 3;
    planes = set.color ? 3 : 1;
    job = (struct pdi_job){ .size = sizeof job, .dpi = (uint16_t)set.dpi,
        .paper = (uint16_t)set.paper, .orient = (uint16_t)set.orient,
        .copies = (uint16_t)set.copies, .color = (uint16_t)set.color,
        .pw = (uint16_t)set.pw, .ph = (uint16_t)set.ph, .ox = (uint16_t)set.ox,
        .oy = (uint16_t)set.oy, .w = (uint16_t)PW, .h = (uint16_t)PH, .port = 1 };
    s_cpy(job.title, hd.title, sizeof job.title);
    GuiFree(work);
    GuiFree(band);
    work = GuiAlloc(i.work);
    band = GuiAlloc(planes * BAND * bpr);
    bad = !work || !band;
}
/* einen Schritt weiter; danach steht etwas in out oder state ist DONE */
static void step(void)
{
    struct pgf_rec r;
    unsigned k;
    switch (state) {
    case START:
        start();
        next = hd.size;
        copy = 1;
        if (!bad)
            call(PDI_START);
        state = PAGE;
        break;
    case PAGE:                          /* noch einmal dieselbe oder die naechste */
        if (set.d->caps & PDC_COPIES || copy >= set.copies || !page) {
            copy = 1;
            page = next;
            while (rec(page, &r) && r.type != PGF_PAGE && r.type != PGF_END)
                page = behind(page, &r);
            if (!rec(page, &r) || r.type == PGF_END) {
                state = END;
                break;
            }
            page = behind(page, &r);
            for (next = page; rec(next, &r) && r.type != PGF_ENDPAGE && r.type != PGF_END;)
                next = behind(next, &r);
        } else
            copy++;
        call(PDI_PAGE);
        y0 = y1 = 0;
        rq.n = 0;
        state = ROWS;
        break;
    case ROWS:
        if (rq.y + rq.n >= y1) {        /* Streifen ausgegeben */
            y0 = y1;
            if (y0 >= PH) {
                state = ENDPAGE;
                break;
            }
            y1 = y0 + BAND > PH ? PH : y0 + BAND;
            draw();
            rq.y = (uint16_t)y0;
            rq.n = 0;
        }
        rq.y = (uint16_t)(rq.y + rq.n);
        rq.n = 1;
        rq.bpr = (uint16_t)bpr;
        rq.planes = planes;
        for (k = 0; k < planes; k++)
            rq.row[k] = row(k, rq.y);
        if (call(PDI_ROWS))
            rq.n = 0;                   /* sie kommt noch einmal */
        break;
    case ENDPAGE:
        if (!call(PDI_ENDPAGE))
            state = PAGE;
        break;
    case END:
        call(PDI_END);
        state = DONE;
        break;
    }
    if (bad)
        state = DONE;
}

/* --- fuer PRINT --- */

void src_open(unsigned h)
{
    unsigned long pos = 0;
    fh = h;
    rb_n = out_n = out_at = bad = 0;
    page = 0;
    state = RAW;
    if (rd(0, &hd, sizeof hd) && !memcmp(hd.magic, PGF_MAGIC, sizeof hd.magic) &&
        hd.size >= sizeof hd) {
        hd.printer[31] = hd.title[63] = 0;
        state = START;
    }
    DosSeek(h, &pos);
}
unsigned src_read(unsigned h, void *b, unsigned n)
{
    if (state == RAW)
        return DosRead(h, b, n);
    if (out_at == out_n) {
        out_at = out_n = 0;
        while (state != DONE && out_n < OUTN - PDI_OUTMIN)
            step();
    }
    n = n < out_n - out_at ? n : out_n - out_at;
    memcpy(b, out + out_at, n);
    out_at += n;
    return n;
}
unsigned long src_done(unsigned long sent) { return state == RAW ? sent : page; }
unsigned src_abort(void *b, unsigned n)
{
    if (state == RAW)
        return 0;
    if (state != DONE) {                /* angefangene Befehle zu Ende, dann Schluss */
        if (out_n > OUTN - PDI_OUTMIN) {
            memcpy(out, out + out_at, out_n - out_at);
            out_n -= out_at;
            out_at = 0;
        }
        if (work && out_n <= OUTN - PDI_OUTMIN)
            call(PDI_END);
        state = DONE;
    }
    n = n < out_n - out_at ? n : out_n - out_at;
    memcpy(b, out + out_at, n);
    out_at += n;
    return n;
}
