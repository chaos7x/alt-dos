/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster fuer native Programme */
#include "dsp.h"
#define UI_WIDTH_ONLY
#include "../display/uifont.c"

int32_t dsp_in;
static const struct look looks[NLOOK] = LOOK_TABLE;
static struct look mine;                /* mit den einzeln geaenderten Farben */
static uint32_t own_color[NCOLOR], style;
const struct look *look = looks;
unsigned dsp_click = 400;
static void mix(void)
{
    unsigned i;
    memcpy(&mine, &looks[style], sizeof mine);
    for (i = 0; i < NCOLOR; i++)
        if (own_color[i] != DC_NONE)
            mine.color[i] = own_color[i];
}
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
    for (style = 0; style < NCOLOR; style++)
        own_color[style] = DC_NONE;
    style = 0;
    mix();
    look = &mine;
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
void dsp_bare(uint8_t win, uint32_t on) { *(uint32_t *)rec(DM_BARE, win, 4) = on; }
void dsp_state(uint8_t win, uint32_t ds) { *(uint32_t *)rec(DM_STATE, win, 4) = ds; }
void dsp_end(uint8_t win, uint32_t force) { *(uint32_t *)rec(DM_END, win, 4) = force; }
void dsp_stay(uint8_t win) { rec(DM_STAY, win, 0); }
void dsp_keys(uint8_t win, const struct dm_key *k, unsigned n)
{
    n = n > NHOT ? NHOT : n;
    memcpy(rec(DM_KEYS, win, n * sizeof *k), k, n * sizeof *k);
}
void dsp_point(uint8_t win, int x, int y)
{
    *(struct dm_point *)rec(DM_POINT, win, sizeof(struct dm_point)) = (struct dm_point){ (int16_t)x, (int16_t)y };
}
void dsp_journal(uint8_t win, uint32_t on) { *(uint32_t *)rec(DM_JOURNAL, win, 4) = on; }
void dsp_play(uint8_t win, const struct dm_play *p, unsigned n)
{
    memcpy(rec(DM_PLAY, win, n * sizeof *p), p, n * sizeof *p);
}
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
    while (all(h[0], &e, sizeof e))     /* davor DE_COLOR und DE_CLICKS */
        if (e.type == DE_SCREEN)
            return 1;
    nk1(NK_CLOSE, h[0]);
    nk1(NK_CLOSE, h[1]);
    return 0;
}
int dsp_line(int32_t *h) { return line_open(h); }
void dsp_send(const struct dm *m)
{
    memcpy(rec(m->op, m->win, m->len - sizeof *m), m + 1, m->len - sizeof *m);
}
static int ask(int32_t *h, uint8_t op, uint32_t at, uint32_t kind, struct dm_data *d)
{
    struct { struct dm m; uint32_t at, kind; } q = { { sizeof q, op, 0 }, at, kind };
    return nk_write(h[1], &q, sizeof q) == sizeof q && all(h[0], d, sizeof *d);
}
int dsp_put_clip(unsigned kind, const char *s, uint32_t n)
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
        q.p = (struct dm_put){ n, at, kind };
        memcpy(q.b, s + at, k);
        if (nk_write(h[1], &q, q.m.len) != q.m.len)
            break;
        at += k;
    } while (at < n);
    /* die Antwort heisst: es ist angekommen */
    if (at == n && ask(h, DM_GET, 0, kind, &d) && all(h[0], c, d.n))
        r = d.total == n;
    nk1(NK_CLOSE, h[0]);
    nk1(NK_CLOSE, h[1]);
    return (int)r;
}
uint32_t dsp_get_clip(unsigned kind, char *d, uint32_t max)
{
    struct dm_data a;
    uint32_t at = 0, count = 0, n = 0;
    int32_t h[2];
    char c[DM_PIECE];
    if (!line_open(h))
        return 0;
    while (ask(h, DM_GET, at, kind, &a) && a.n <= DM_PIECE && all(h[0], c, a.n)) {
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
int dsp_font(unsigned font, void *d)
{
    struct { struct dm m; uint32_t at, font; } q = { { sizeof q, DM_FONT, 0 }, 0, font };
    struct dm_data a;
    uint32_t max = font == DF_FIXED ? 256 * 16 : 256 * DF_UI_H * 2;
    int32_t h[2];
    if (!line_open(h))
        return 0;
    while (q.at < max && nk_write(h[1], &q, sizeof q) == sizeof q && all(h[0], &a, sizeof a) &&
           a.n && a.n <= max - q.at && all(h[0], (uint8_t *)d + q.at, a.n))
        q.at += a.n;
    nk1(NK_CLOSE, h[0]);
    nk1(NK_CLOSE, h[1]);
    return q.at == max;
}
unsigned dsp_tasks(struct dm_task *t, unsigned max)
{
    struct { struct dm m; uint32_t at; } q = { { sizeof q, DM_TASKS, 0 }, 0 };
    struct dm_data a;
    int32_t h[2];
    uint32_t room = max * sizeof *t;
    if (!line_open(h))
        return 0;
    while (q.at < room && nk_write(h[1], &q, sizeof q) == sizeof q &&
           all(h[0], &a, sizeof a) && a.n) {
        char c[DM_PIECE];
        if (a.n > sizeof c || !all(h[0], c, a.n))
            break;
        memcpy((char *)t + q.at, c, a.n < room - q.at ? a.n : room - q.at);
        q.at += a.n;
        if (q.at >= a.total)
            break;
    }
    nk1(NK_CLOSE, h[0]);
    nk1(NK_CLOSE, h[1]);
    return (q.at < room ? q.at : room) / sizeof *t;
}
void dsp_task(uint32_t key, uint32_t what)
{
    uint32_t *o = rec(DM_TASK, 0, 8);
    o[0] = key;
    o[1] = what;
}
int dsp_ask(struct dm_set *s)
{
    struct dm_data d;
    int32_t h[2];
    int ok;
    if (!line_open(h))
        return 0;
    ok = ask(h, DM_ASK, 0, 0, &d) && d.n == sizeof *s && all(h[0], s, sizeof *s);
    nk1(NK_CLOSE, h[0]);
    nk1(NK_CLOSE, h[1]);
    return ok;
}
/* Ueber eine eigene Leitung und mit Antwort: wer danach fragt, sieht es schon */
void dsp_set(const struct dm_set *s)
{
    struct { struct dm m; struct dm_set s; } q = { { sizeof q, DM_SET, 0 }, *s };
    struct dm_set now;
    struct dm_data d;
    int32_t h[2];
    if (!line_open(h))
        return;
    if (nk_write(h[1], &q, sizeof q) == sizeof q && ask(h, DM_ASK, 0, 0, &d) &&
        d.n == sizeof now)
        all(h[0], &now, sizeof now);
    nk1(NK_CLOSE, h[0]);
    nk1(NK_CLOSE, h[1]);
}
const struct look *dsp_plain(void) { return &looks[style]; }
void dsp_place(uint8_t win, int x, int y, unsigned w, unsigned h)
{
    struct dm_clip *o = rec(DM_PLACE, win, sizeof *o);
    *o = (struct dm_clip){ (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h };
}
void dsp_invert(uint8_t win, int x, int y, unsigned w, unsigned h)
{
    struct dm_clip *o = rec(DM_INVERT, win, sizeof *o);
    *o = (struct dm_clip){ (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h };
}
void dsp_runs(uint8_t win, int x, int y, unsigned w, unsigned h,
              const uint8_t *px, unsigned stride, const uint32_t *pal)
{
    static uint8_t name[256];           /* Farbe -> Nummer im Satz + 1 */
    static uint8_t d[DM_MAX];
    static uint32_t col[256];
    const unsigned max = DM_MAX - sizeof(struct dm) - sizeof(struct dm_runs) - 4;
    for (; w > RUNS_W; w -= RUNS_W, px += RUNS_W, x += RUNS_W)
        dsp_runs(win, x, y, RUNS_W, h, px, stride, pal);
    while (h && w) {
        struct dm_runs *o;
        unsigned n = 0, nc = 0, rows = 0, k, last = ~0U, lit = ~0U;
        memset(name, 0, sizeof name);
        /* last: Stelle des offenen Laufs, lit: der offenen Einzelpunkte */
        for (; rows < h; rows++, px += stride) {
            unsigned fresh = 0;
            /* genau zaehlen nur, wenn es knapp werden kann */
            if (n + w + w / 64 + 4 + (nc + (w < 256 ? w : 256)) * 4 > max || nc + w > 255) {
                uint8_t seen[32];
                memset(seen, 0, sizeof seen);
                for (k = 0; k < w; k++)
                    if (!name[px[k]] && !(seen[px[k] >> 3] >> (px[k] & 7) & 1)) {
                        seen[px[k] >> 3] |= (uint8_t)(1 << (px[k] & 7));
                        fresh++;
                    }
                if (n + w + w / 64 + 4 + (nc + fresh) * 4 > max || nc + fresh > 255)
                    break;
            }
            for (k = 0; k < w;) {
                unsigned c = px[k], r = 1, i;
                while (k + r < w && px[k + r] == c)
                    r++;
                if (!name[c]) {
                    col[nc] = pal[c];
                    name[c] = (uint8_t)++nc;
                }
                i = name[c] - 1U;
                k += r;
                if (last != ~0U && d[last + 1] == i)
                    while (r && d[last] < 0xFF)
                        d[last]++, r--;
                while (r) {
                    if (r > 2 || (r == 2 && lit == ~0U)) {
                        unsigned t = r > 129 ? 129 : r;
                        last = n;
                        d[n++] = (uint8_t)(t + 0x7E);
                        d[n++] = (uint8_t)i;
                        lit = ~0U;
                        r -= t;
                    } else {
                        if (lit == ~0U || d[lit] == 0x7F) {
                            lit = n;
                            d[n++] = 0xFF;
                        }
                        d[lit]++;
                        d[n++] = (uint8_t)i;
                        last = ~0U;
                        r--;
                    }
                }
            }
        }
        if (!rows) {                    /* eine Zeile mit zu vielen Farben: teilen */
            dsp_runs(win, x, y, w / 2, 1, px, stride, pal);
            dsp_runs(win, x + (int)(w / 2), y, w - w / 2, 1, px + w / 2, stride, pal);
            px += stride;
            y++;
            h--;
            continue;
        }
        k = (n + 3) & ~3U;
        o = rec(DM_RUNS, win, sizeof *o + k + nc * 4);
        *o = (struct dm_runs){ (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)rows, (uint16_t)n,
                               (uint16_t)nc };
        memcpy(o + 1, d, n);
        memcpy((uint8_t *)(o + 1) + k, col, nc * 4);
        y += (int)rows;
        h -= rows;
    }
}
void dsp_copy(uint8_t win, int sx, int sy, int dx, int dy, unsigned w, unsigned h)
{
    struct dm_copy *o = rec(DM_COPY, win, sizeof *o);
    *o = (struct dm_copy){ (int16_t)sx, (int16_t)sy, (int16_t)dx, (int16_t)dy,
                           (uint16_t)w, (uint16_t)h };
}

int dsp_more(void) { return evi != evn; }

static uint8_t owe;                     /* DE_SYNC ist unbeantwortet */
void dsp_idle(void)
{
    if (owe && evi == evn) {
        owe = 0;
        rec(DM_SYNC, 0, 0);
        dsp_flush();
    }
}

int dsp_event(struct de *e, uint32_t ms)
{
    int32_t n;
again:
    if (evi == evn) {
        if (ms)
            dsp_idle();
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
    if (e->type == DE_PING) {           /* gleich hinaus, das Programm rechnet vielleicht */
        rec(DM_PONG, 0, 0);
        dsp_flush();
        goto again;
    }
    if (e->type == DE_SYNC) {
        owe = 1;
        goto again;
    }
    if (e->type == DE_COLOR) {          /* DE_LOOK folgt */
        if (e->win < NCOLOR)
            own_color[e->win] = e->w | (uint32_t)e->h << 16;
        goto again;
    }
    if (e->type == DE_CLICKS) {
        dsp_click = e->w;
        goto again;
    }
    if ((e->type == DE_SCREEN || e->type == DE_LOOK) && (uint16_t)e->x < NLOOK) {
        style = (uint16_t)e->x;
        mix();
    }
    return 1;
}
