/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster fuer native Programme */
#include "dsp.h"
#define UI_WIDTH_ONLY
#include "../display/uifont.c"

int32_t dsp_in;
static const struct look looks[NLOOK] = LOOK_TABLE;
const struct look *look = looks;
static int32_t out;
static uint8_t buf[4096];
static uint32_t used;
static struct de ev[64];
static unsigned evn, evi;

__attribute__((weak)) void *memcpy(void *a, const void *b, size_t n)
{
    void *r = a;
    uint32_t w = n >> 2;
    __asm__ volatile("rep movsl; mov %3, %%ecx; rep movsb"
                     : "+D"(a), "+S"(b), "+c"(w) : "r"(n & 3) : "memory");
    return r;
}
__attribute__((weak)) void *memset(void *a, int c, size_t n)
{
    void *r = a;
    __asm__ volatile("rep stosb" : "+D"(a), "+c"(n) : "a"(c) : "memory");
    return r;
}

void dsp_start(void)
{
    static const char t[] = "Dieses Programm braucht die Oberfl\xE4" "che: erst GUI aufrufen.\n";
    int32_t h[2];
    if (nk3(NK_CONNECT, DSP_PORT, sizeof DSP_PORT - 1, h)) {
        nk_write(1, t, sizeof t - 1);
        nk_exit(1);
    }
    dsp_in = h[0];
    out = h[1];
}
void dsp_flush(void)
{
    if (used && nk_write(out, buf, used) < 0)
        nk_exit(0);
    used = 0;
}
/* Platz fuer einen Satz mit n Byte Rumpf */
static void *rec(uint8_t op, uint8_t win, uint32_t n)
{
    struct dm *m;
    n = (n + sizeof *m + 3) & ~3UL;
    if (used + n > sizeof buf)
        dsp_flush();
    m = (struct dm *)(buf + used);
    used += n;
    m->len = (uint16_t)n;
    m->op = op;
    m->win = win;
    *(uint32_t *)((uint8_t *)m + n - 4) = n == 4 ? *(uint32_t *)m : 0;
    return m + 1;
}
static uint32_t len(const char *s, uint32_t max)
{
    uint32_t n = 0;
    while (n < max && s[n])
        n++;
    return n;
}
static void put(char *d, const char *s, uint32_t n)
{
    memcpy(d, s, n);
    d[n] = 0;
}

void dsp_open(uint8_t win, unsigned w, unsigned h, uint32_t ground,
              uint32_t flags, const char *title)
{
    dsp_open_at(win, w, h, ground, flags, title, 0, 0, 0);
}
void dsp_open_at(uint8_t win, unsigned w, unsigned h, uint32_t ground,
                 uint32_t flags, const char *title, int x, int y, uint8_t owner)
{
    uint32_t n = len(title, 64);
    struct dm_open *o;
    /* der letzte Byte des Satzes muss 0 sein: die Auffuellung ist es */
    o = rec(DM_OPEN, win, sizeof *o + n + 1);
    *o = (struct dm_open){ (uint16_t)w, (uint16_t)h, ground, flags, (int16_t)x,
                           (int16_t)y, owner, { 0 } };
    put((char *)(o + 1), title, n);
    if (&dsp_about && !(flags & (DW_POPUP | DW_MODAL)))
        dsp_icon(win, DI_OWN, 0, dsp_about.sym);
}
void dsp_close(uint8_t win) { rec(DM_CLOSE, win, 0); }
void dsp_sized(uint8_t win) { rec(DM_SIZED, win, 0); }
void dsp_title(uint8_t win, const char *s)
{
    uint32_t n = len(s, 64);
    put(rec(DM_TITLE, win, n + 1), s, n);
}
void dsp_fill(uint8_t win, int x, int y, unsigned w, unsigned h, uint32_t c)
{
    struct dm_fill *o = rec(DM_FILL, win, sizeof *o);
    *o = (struct dm_fill){ (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h, c };
}
void dsp_text(uint8_t win, int x, int y, const char *s, uint32_t fg, uint32_t bg)
{
    dsp_label(win, x, y, s, fg, bg, DF_FIXED);
}
int dsp_width(const char *s, unsigned font)
{
    int n = 0;
    for (; *s; s++)
        n += font == DF_FIXED ? 8 : ui_width[font - 1][(uint8_t)*s];
    return n;
}
void dsp_clip(uint8_t win, int x, int y, unsigned w, unsigned h)
{
    struct dm_clip *o = rec(DM_CLIP, win, sizeof *o);
    *o = (struct dm_clip){ (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h };
}
void dsp_icon(uint8_t win, int x, int y, const struct symbol *s)
{
    struct dm_icon *o = rec(DM_ICON, win, sizeof *o);
    o->x = (int16_t)x;
    o->y = (int16_t)y;
    memcpy(&o->s, s, sizeof *s);
}
void dsp_state(uint8_t win, uint32_t ds) { *(uint32_t *)rec(DM_STATE, win, 4) = ds; }
void dsp_end(uint8_t win, uint32_t force) { *(uint32_t *)rec(DM_END, win, 4) = force; }
void dsp_stay(uint8_t win) { rec(DM_STAY, win, 0); }
void dsp_look(uint32_t n) { *(uint32_t *)rec(DM_LOOK, 0, 4) = n; }

static int all(int32_t h, void *b, uint32_t n)  /* genau n Byte lesen */
{
    uint32_t i = 0;
    while (i < n) {
        int32_t r = nk5(NK_READ, NK_U(h), NK_U((uint8_t *)b + i), n - i, NK_POS, NK_POS);
        if (r <= 0)
            return 0;
        i += (uint32_t)r;
    }
    return 1;
}
/* eigene Verbindung: dort kommen ausser DE_SCREEN keine Ereignisse */
static int line_open(int32_t *h)
{
    struct de e;
    if (nk3(NK_CONNECT, DSP_PORT, sizeof DSP_PORT - 1, h))
        return 0;
    if (all(h[0], &e, sizeof e))
        return 1;
    nk1(NK_CLOSE, h[0]);
    nk1(NK_CLOSE, h[1]);
    return 0;
}
static int ask(int32_t *h, uint32_t at, struct dm_data *d)
{
    struct { struct dm m; uint32_t at; } q = { { sizeof q, DM_GET, 0 }, at };
    return nk_write(h[1], &q, sizeof q) == sizeof q && all(h[0], d, sizeof *d);
}
int dsp_put_text(const char *s, uint32_t n)
{
    struct { struct dm m; struct dm_put p; uint8_t b[DM_PIECE]; } q;
    struct dm_data d;
    int32_t h[2];
    uint32_t at = 0, k, r = 0;
    char c[DM_PIECE];
    if (n > DM_CLIPMAX || !line_open(h))
        return 0;
    do {
        k = n - at < DM_PIECE ? n - at : DM_PIECE;
        q.m = (struct dm){ (uint16_t)((sizeof q - DM_PIECE + k + 3) & ~3UL), DM_PUT, 0 };
        q.p = (struct dm_put){ n, at };
        memcpy(q.b, s + at, k);
        if (nk_write(h[1], &q, q.m.len) != q.m.len)
            break;
        at += k;
    } while (at < n);
    /* die Antwort heisst: es ist angekommen */
    if (at == n && ask(h, 0, &d) && all(h[0], c, d.n))
        r = d.total == n;
    nk1(NK_CLOSE, h[0]);
    nk1(NK_CLOSE, h[1]);
    return (int)r;
}
uint32_t dsp_get_text(char *d, uint32_t max)
{
    struct dm_data a;
    uint32_t at = 0, count = 0, n = 0;
    int32_t h[2];
    char c[DM_PIECE];
    if (!line_open(h))
        return 0;
    while (ask(h, at, &a) && a.n <= DM_PIECE && all(h[0], c, a.n)) {
        if (at && a.count != count) {   /* gerade kam etwas Neues: von vorn */
            at = 0;
            continue;
        }
        count = a.count;
        n = a.total;
        if (!d || at >= n || at >= max)
            break;
        memcpy(d + at, c, a.n < max - at ? a.n : max - at);
        at += a.n;
        if (at >= n)
            break;
    }
    nk1(NK_CLOSE, h[0]);
    nk1(NK_CLOSE, h[1]);
    return d && n > max ? max : n;
}

void dsp_label(uint8_t win, int x, int y, const char *s, uint32_t fg, uint32_t bg,
               unsigned font)
{
    uint32_t n = len(s, 1024);
    struct dm_text *o = rec(DM_TEXT, win, sizeof *o + n + 1);
    *o = (struct dm_text){ (int16_t)x, (int16_t)y, fg, bg, font };
    put((char *)(o + 1), s, n);
}
void dsp_mono(uint8_t win, int x, int y, unsigned w, unsigned h,
              const uint8_t *bits, unsigned stride, uint32_t fg, uint32_t bg)
{
    unsigned b = (w + 7) / 8, i, k;
    for (; h; h -= k, y += (int)k) {
        struct dm_mono *o;
        uint8_t *p;
        k = (DM_MAX - sizeof(struct dm) - sizeof *o) / b;
        if (!k)
            return;
        if (k > h)
            k = h;
        o = rec(DM_MONO, win, sizeof *o + k * b);
        *o = (struct dm_mono){ (int16_t)x, (int16_t)y, (uint16_t)w,
                               (uint16_t)k, fg, bg };
        for (p = (uint8_t *)(o + 1), i = 0; i < k; i++, p += b, bits += stride)
            memcpy(p, bits, b);
    }
}
void dsp_image(uint8_t win, int x, int y, unsigned w, unsigned h,
               const uint32_t *px, unsigned stride)
{
    unsigned i, k, max = (DM_MAX - sizeof(struct dm) - sizeof(struct dm_image)) / 4;
    for (; w > max; w -= max, px += max, x += (int)max)
        dsp_image(win, x, y, max, h, px, stride);
    for (; h && w; h -= k, y += (int)k) {
        struct dm_image *o;
        uint32_t *p;
        k = max / w < h ? max / w : h;
        o = rec(DM_IMAGE, win, sizeof *o + k * w * 4);
        *o = (struct dm_image){ (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)k };
        for (p = (uint32_t *)(o + 1), i = 0; i < k; i++, p += w, px += stride)
            memcpy(p, px, w * 4);
    }
}
void dsp_copy(uint8_t win, int sx, int sy, int dx, int dy, unsigned w, unsigned h)
{
    struct dm_copy *o = rec(DM_COPY, win, sizeof *o);
    *o = (struct dm_copy){ (int16_t)sx, (int16_t)sy, (int16_t)dx, (int16_t)dy,
                           (uint16_t)w, (uint16_t)h };
}

int dsp_more(void) { return evi != evn; }

int dsp_event(struct de *e, uint32_t ms)
{
    int32_t n;
    if (evi == evn) {
        dsp_flush();
        n = nk_wait1(dsp_in, ms);
        if (n == NK_E_TIMEOUT)
            return 0;
        n = nk5(NK_READ, NK_U(dsp_in), NK_U(ev), sizeof ev, NK_POS, NK_POS);
        if (n <= 0)
            nk_exit(0);
        /* der Dienst schreibt ganze Saetze, aber am Ende der Pipe kann das
         * Lesen mitten in einem aufhoeren */
        while (n % sizeof *ev) {
            int32_t r = nk5(NK_READ, NK_U(dsp_in), NK_U((uint8_t *)ev + n),
                            sizeof *ev - n % sizeof *ev, NK_POS, NK_POS);
            if (r <= 0)
                nk_exit(0);
            n += r;
        }
        evn = (unsigned)n / sizeof *ev;
        evi = 0;
    }
    *e = ev[evi++];
    if ((e->type == DE_SCREEN || e->type == DE_LOOK) && (uint16_t)e->x < NLOOK)
        look = &looks[e->x];
    return 1;
}
