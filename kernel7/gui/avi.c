/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Fensterbibliothek: Videos (AVI) im eigenen Fenster
 *
 * Aufbau nach gui/avi.c der 6.x, die Dekoder sind dieselben (gui/vdec.c). Die Uhr ist
 * der gespielte Ton, ohne Ton die des Rechners. Ein Zeitgeber des Fensters dekodiert, was
 * faellig ist, und zeichnet nur das letzte Bild davon, und davon nur die Zeilen, die sich
 * geaendert haben. Den Ton liest und spielt ein eigener Thread (pcm.c). */
#include "media.h"
#include "vdec32.h"
#include "../../gui/vdec.h"
#undef WORD

#define RBMAX   0xFF00U                 /* groesstes Bild in der Datei */
#define MAXCK   (1U << 20)
#define KEY     0x80000000U
#define NONE    0xFFFFFFFFU
#define BEHIND  200                     /* ms: laenger nicht ohne Bild rechnen */
#define FCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

uint8_t *vd_block[NBAND + CV_NS + 4];

struct ck { uint32_t off, len; };       /* len mit KEY */
struct tab { struct ck *c; uint32_t n, max; };
static struct {
    int32_t file;
    struct vdec v;
    uint32_t pal[256];
    struct tab vt, at;                  /* Bilder, Tonstuecke */
    uint32_t us;                        /* je Bild */
    uint8_t *rb;                        /* Lesepuffer */
    uint32_t cur;                       /* Bild im Puffer oder NONE */
    /* Ton */
    struct nk_sndfmt f;
    uint8_t has_a;                      /* 2 = verdichtet, liest aw */
    struct wav aw;
    char path[FAPI_PATHLEN];
    struct pcm s;
    uint32_t ai, ao;                    /* Tonstueck, Stelle darin */
    /* Wiedergabe, ms */
    uint8_t play, sounding;
    uint32_t to, pos, base;             /* base: Stelle, als der Ton begann */
    uint32_t t0;                        /* Uhr des Rechners bei Stelle 0 */
    HWND win;
    uint8_t *img;                       /* wie im Fenster zu sehen */
    int iw, ih, ipx;
    uint8_t seen;                       /* war schon einmal zu sehen */
} a = { .file = -1, .cur = NONE, .s.out = -1, .aw.file = -1 };

uint16_t seg_new(uint16_t n)
{
    unsigned i;
    for (i = 1; i < sizeof vd_block / sizeof *vd_block; i++)
        if (!vd_block[i])
            return (vd_block[i] = GuiAlloc(n ? n : 0x10000)) ? (uint16_t)i : 0;
    return 0;
}
void seg_del(uint16_t s)
{
    GuiFree(vd_block[s]);
    vd_block[s] = 0;
}

/* --- Datei ----------------------------------------------------------------------- */

static uint32_t le(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static int add(struct tab *t, uint32_t off, uint32_t len)
{
    if (t->n == t->max) {
        uint32_t m = t->max ? t->max * 2 : 512;
        struct ck *c = m > MAXCK ? 0 : GuiRealloc(t->c, m * sizeof *c);
        if (!c)
            return 0;
        t->c = c;
        t->max = m;
    }
    t->c[t->n++] = (struct ck){ off, len };
    return 1;
}
/* Kopf (LIST hdrl) in b; vs, as: Nummern der Stroeme. bi: BITMAPINFO */
static int header(const uint8_t *b, uint32_t n, int *vs, int *as, uint8_t *bi, uint32_t nbi)
{
    uint32_t p = 4, q, e, id, sz, us = 0;
    int k = 0;
    *vs = *as = -1;
    for (; n >= 8 && p <= n - 8; p += 8 + sz + (sz & 1)) {
        id = le(b + p);
        sz = le(b + p + 4);
        if (sz > n - p - 8)
            sz = n - p - 8;
        if (id == FCC('a','v','i','h') && sz >= 4)
            us = le(b + p + 8);
        if (id != FCC('L','I','S','T') || sz < 4 || le(b + p + 8) != FCC('s','t','r','l'))
            continue;
        {
            const uint8_t *sh = 0, *sf = 0;
            uint32_t nh = 0, nf = 0, c;
            for (q = p + 12, e = p + 8 + sz; q + 8 <= e; q += 8 + c + (c & 1)) {
                c = le(b + q + 4);
                if (c > e - q - 8)
                    c = e - q - 8;
                if (le(b + q) == FCC('s','t','r','h'))
                    sh = b + q + 8, nh = c;
                else if (le(b + q) == FCC('s','t','r','f'))
                    sf = b + q + 8, nf = c;
            }
            if (sh && nh >= 36 && sf) {
                if (le(sh) == FCC('v','i','d','s') && *vs < 0 && nf >= 40) {
                    uint32_t sc = le(sh + 20), rt = le(sh + 24);
                    *vs = k;
                    memcpy(bi, sf, nf < nbi ? nf : nbi);
                    if (rt && sc && sc <= 4294)
                        a.us = sc * 1000000U / rt;
                } else if (le(sh) == FCC('a','u','d','s') && *as < 0 && nf >= 16) {
                    *as = k;
                    a.f = (struct nk_sndfmt){ le(sf + 4), sf[2], sf[14], 0 };
                    a.has_a = sf[0] == 1 && !sf[1] && (sf[2] == 1 || sf[2] == 2) &&
                              (sf[14] == 8 || sf[14] == 16) ? 1 : 2;
                }
            }
            k++;
        }
    }
    if (!a.us)
        a.us = us ? us : 66667;
    if (a.us < 1000)
        a.us = 1000;
    return *vs >= 0;
}
/* "00dc": Bild, "01wb": Ton -> 1, 2 oder 0 */
static int kind(uint32_t id, int vs, int as)
{
    int s = (int)(id & 255) * 10 + (int)(id >> 8 & 255) - '0' * 11;
    uint32_t t = id >> 16;
    return s == vs && (t == 0x6364 || t == 0x6264) ? 1 : s == as && t == 0x6277 ? 2 : 0;
}
/* idx1: Stellen ab "movi" oder ab dem Anfang der Datei */
static void index1(uint32_t at, uint32_t sz, uint32_t movi, int vs, int as)
{
    uint32_t base = NONE, k, n;
    const uint8_t *e;
    for (sz /= 16; sz; sz -= n, at += n * 16) {
        n = sz < RBMAX / 16 ? sz : RBMAX / 16;
        if (!file_at(a.file, at, a.rb, n * 16))
            return;
        for (k = 0, e = a.rb; k < n; k++, e += 16) {
            uint32_t len = le(e + 12) & ~KEY;
            int t = kind(le(e), vs, as);
            if (base == NONE) {        /* dort nachsehen: nach einem Fuellstueck liegt auch die
                                 * erste Stelle ab "movi" hinter movi */
                uint32_t id = 0;
                base = le(e + 8) < movi ? movi : 0;
                if (!base && !(file_at(a.file, le(e + 8), &id, 4) && id == le(e)) &&
                    file_at(a.file, movi + le(e + 8), &id, 4) && id == le(e))
                    base = movi;
            }
            if (t && !add(t == 1 ? &a.vt : &a.at, le(e + 8) + base + 8,
                          len | (t == 1 && (le(e + 4) & 16) ? KEY : 0)))
                return;
        }
    }
}
/* ohne idx1: selbst suchen, auch in LIST rec */
static void scan(uint32_t p, uint32_t end, int vs, int as)
{
    uint32_t h[2];
    while (p < end && end - p >= 8 && file_at(a.file, p, h, 8)) {
        int t = kind(h[0], vs, as);
        if (h[0] == FCC('L','I','S','T')) {
            p += 12;
            continue;
        }
        if (h[1] > end - p - 8 ||
            (t && !add(t == 1 ? &a.vt : &a.at, p + 8, h[1] | (t == 1 && !a.vt.n ? KEY : 0))))
            return;
        p += 8 + h[1] + (h[1] & 1);
    }
}

/* --- Bilder ------------------------------------------------------------------------ */

static uint32_t f2ms(uint32_t f) { return f / 1000 * a.us + (f % 1000 * a.us + 500) / 1000; }
static uint32_t ms2f(uint32_t ms) { return ms / a.us * 1000 + ms % a.us * 1000 / a.us; }

static void decode(uint32_t i)
{
    uint32_t off = a.vt.c[i].off, len = a.vt.c[i].len & ~KEY, y, x;
    unsigned w = a.v.w, ls = (w * 3 + 3) & ~3U;
    if (!len)                           /* leer: das Bild bleibt */
        return;
    if (a.v.codec == CO_RAW24) {
        for (y = 0; len / ls >= a.v.h && y < a.v.h && file_at(a.file, off + y * ls, a.rb, ls); y++) {
            uint32_t *o = (uint32_t *)VROW(&a.v, y);
            const uint8_t *p = a.rb;
            for (x = 0; x < w; x++, p += 3)
                o[x] = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16;
        }
    } else if (a.v.codec == CO_RAW8) {
        for (y = 0; len / a.v.stride >= a.v.h && y < a.v.h; y++)
            if (!file_at(a.file, off + y * a.v.stride, VROW(&a.v, y), a.v.stride))
                return;
    } else if (len <= RBMAX && file_at(a.file, off, a.rb, len))
        vd_frame(&a.v, a.rb, (uint16_t)len);
}
static int is_key(uint32_t i)
{
    return !i || a.v.codec == CO_RAW8 || a.v.codec == CO_RAW24 || (a.vt.c[i].len & KEY);
}
/* Bild f in den Puffer, hoechstens ms lang rechnen (0 = egal) */
static void load(uint32_t f, uint32_t ms)
{
    uint32_t k, t = ms_now();
    for (k = f; !is_key(k); k--)
        ;
    if (a.cur != NONE && a.cur <= f && k <= a.cur)
        k = a.cur + 1;
    for (; k <= f; k++) {
        decode(k);
        a.cur = k;
        if (ms && ms_now() - t > ms)
            return;
    }
}
/* Die geaenderten Zeilen zeigen. a.img ist das Bild, das im Fenster steht, in
 * der Groesse des Videos: im Vollbild waeren es sonst drei MB. Gestreckt wird
 * zeilenweise beim Zeichnen. */
static void show(HDC dc, int y, int w, int h, const uint8_t *q)
{
    if (a.v.px == 1)
        d_pic(DCP(dc), 0, y, w, h, q, w, a.pal);
    else
        d_true(DCP(dc), 0, y, w, h, (const uint32_t *)(const void *)q);
}
static void draw(HDC dc, int all)
{
    static uint32_t line[2048];
    static uint16_t col[2048];
    RECT r;
    int w, h, vw = a.v.w, vh = a.v.h, x, y, i, y0 = -1, px = a.v.px == 1 ? 1 : 4, n = vw * px;
    if (a.cur == NONE)
        return;
    GuiGetClientRect(a.win, &r);
    w = r.right < 2048 ? r.right : 2048;
    h = r.bottom < 2048 ? r.bottom : 2048;
    if (w <= 0 || h <= 0)
        return;
    if (!a.img) {
        a.img = GuiAlloc((unsigned)(n * vh));
        if (!a.img)
            return;
        all = 1;
    }
    if (w != a.iw || h != a.ih)
        all = 1;
    a.iw = w;
    a.ih = h;
    if (w != vw)
        for (x = 0; x < w; x++)
            col[x] = (uint16_t)(x * vw / w);
    for (y = 0; y <= vh; y++) {
        const uint8_t *q = 0;
        uint8_t *o = a.img + y * n;
        int new = 0;
        if (y < vh) {
            q = VROW(&a.v, vh - 1 - y);
            new = all || memcmp(o, q, (unsigned)n);
            if (new)
                memcpy(o, q, (unsigned)n);
        }
        if (w == vw && h == vh) {       /* benachbarte Zeilen zusammen */
            if (new && y0 < 0)
                y0 = y;
            if (!new && y0 >= 0) {
                show(dc, y0, w, y - y0, a.img + y0 * n);
                y0 = -1;
            }
        } else if (new) {               /* alle i mit i * vh / h == y */
            if (w != vw) {
                if (px == 1)
                    for (x = 0; x < w; x++)
                        ((uint8_t *)line)[x] = o[col[x]];
                else
                    for (x = 0; x < w; x++)
                        line[x] = ((const uint32_t *)(const void *)o)[col[x]];
                o = (uint8_t *)line;
            }
            for (i = (y * h + vh - 1) / vh; i < h && i * vh / h == y; i++)
                show(dc, i, w, 1, o);
        }
    }
}
static void update(void)
{
    HDC dc;
    if (!a.win || !GuiIsWindowVisible(a.win) || GuiIsIconic(a.win))
        return;
    dc = GuiGetDC(a.win);
    if (dc) {
        draw(dc, 0);
        GuiReleaseDC(a.win, dc);
    }
}

/* --- Wiedergabe ----------------------------------------------------------------------- */

static uint32_t sound(void *who, uint8_t *b, uint32_t n)
{
    uint32_t got = 0, k;
    int32_t r;
    (void)who;
    while (got < n && a.ai < a.at.n) {
        k = (a.at.c[a.ai].len & ~KEY) - a.ao;
        if (k > n - got)
            k = n - got;
        r = k ? nk5(NK_READ, NK_U(a.file), NK_U(b + got), k, a.at.c[a.ai].off + a.ao, 0) : 0;
        if (k && r <= 0)
            break;
        a.ao += (uint32_t)r;
        got += (uint32_t)r;
        if (a.ao == (a.at.c[a.ai].len & ~KEY)) {
            a.ai++;
            a.ao = 0;
        }
    }
    return got;
}
/* Ton ab ms; 0 = keiner */
static int sound_at(uint32_t ms)
{
    if (a.has_a == 2) {
        if (!(a.aw.dec ? dec_seek(&a.aw, ms) : dec_open(&a.aw, a.path, ms)))
            return 0;
        a.aw.len = ~0U;
        return !pcm_open(&a.s, &a.aw.f) && pcm_start(&a.s, wav_fill, &a.aw);
    }
    unsigned al = a.f.channels * (a.f.bits / 8U);
    uint32_t bps = a.f.rate * al, b = (ms / 1000 * bps) + ms % 1000 * bps / 1000;
    b -= b % al;
    for (a.ai = 0; a.ai < a.at.n && b >= (a.at.c[a.ai].len & ~KEY); a.ai++)
        b -= a.at.c[a.ai].len & ~KEY;
    a.ao = b;
    return a.has_a && a.ai < a.at.n && !pcm_open(&a.s, &a.f) && pcm_start(&a.s, sound, 0);
}
static uint32_t clock_now(void)
{
    uint32_t t;
    if (a.sounding) {
        int on = a.s.busy;
        t = pcm_heard(&a.s);
        t = a.base + t / a.s.bps * 1000 + t % a.s.bps * 1000 / a.s.bps;
        if (on)
            return t;
        a.sounding = 0;                 /* der Ton ist kuerzer als das Bild */
        a.t0 = ms_now() - t;
    }
    return ms_now() - a.t0;
}
uint32_t av_length(void) { return a.vt.n ? f2ms(a.vt.n) : 0; }
uint32_t av_us(void) { return a.us; }
HWND av_window(void) { return a.win; }
int av_playing(void) { return a.play; }
uint32_t av_where(void)
{
    uint32_t t = a.play ? clock_now() : a.pos;
    return a.play && t > a.to ? a.to : t;
}
void av_show(uint32_t ms)
{
    uint32_t f = ms2f(ms), was = a.cur;
    if (!a.vt.n)
        return;
    a.pos = ms;
    load(f < a.vt.n ? f : a.vt.n - 1, a.play ? BEHIND : 0);
    if (a.cur != was)                   /* der Zeitgeber laeuft schneller als die Bilder */
        update();
}
void av_halt(void)
{
    if (!a.play)
        return;
    a.pos = av_where();
    a.play = 0;
    a.sounding = 0;
    pcm_stop(&a.s);
    dec_rest(&a.aw);
    if (a.win)
        GuiKillTimer(a.win, 1);
}
void av_tick(void)
{
    uint32_t t;
    if (!a.play)
        return;
    t = av_where();
    if (t >= a.to) {
        av_halt();
        a.pos = a.to;
    }
    av_show(t);
}
unsigned av_play(uint32_t from, uint32_t to)
{
    av_halt();
    if (!a.vt.n)
        return MCIERR_INVALID_FILE;
    a.to = to < av_length() ? to : av_length();
    av_show(from < a.to ? from : a.to);
    if (!GuiIsWindowVisible(a.win) || !a.seen) {
        GuiShowWindow(a.win, SW_SHOWNORMAL);
        GuiUpdateWindow(a.win);
        a.seen = 1;
    }
    a.base = a.pos;
    a.sounding = (uint8_t)sound_at(a.pos);
    a.t0 = ms_now() - a.pos;            /* ein Dekoder braucht erst Anlauf */
    a.play = 1;
    GuiSetTimer(a.win, 1, (WORD)(a.us / 2000 < 10 ? 10 : a.us / 2000 > 100 ? 100 : a.us / 2000));
    return 0;
}

static long proc(HWND h, WORD msg, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    switch (msg) {
    case WM_TIMER:
        av_tick();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        if (a.cur == NONE && a.vt.n)
            load(ms2f(a.pos) < a.vt.n ? ms2f(a.pos) : a.vt.n - 1, 0);
        draw(dc, 1);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_SIZE:
        GuiInvalidateRect(h, 0, 0);
        break;
    case WM_CLOSE:                      /* wie Windows 3.1: anhalten und verbergen */
        av_halt();
        GuiShowWindow(h, SW_HIDE);
        return 0;
    case WM_DESTROY:
        av_halt();
        a.win = 0;
        break;
    }
    return GuiDefWindowProc(h, msg, wp, lp);
}

void av_close(void)
{
    av_halt();
    if (a.win)
        GuiDestroyWindow(a.win);
    if (a.file >= 0)
        nk1(NK_CLOSE, a.file);
    vd_free(&a.v);
    GuiFree(a.vt.c);
    GuiFree(a.at.c);
    GuiFree(a.rb);
    GuiFree(a.img);
    memset(&a.v, 0, sizeof a.v);
    memset(&a.vt, 0, sizeof a.vt);
    memset(&a.at, 0, sizeof a.at);
    a.rb = a.img = 0;
    a.file = -1;
    a.cur = NONE;
    a.us = a.pos = 0;
    a.has_a = a.seen = a.aw.dec = 0;
}
static unsigned parse(void)
{
    uint32_t h[3], at = 12, movi = 0, mend = 0, ip = 0, isz = 0, i;
    uint8_t bi[40 + 1024] = { 0 };
    int vs = -1, as = -1;
    if (!file_at(a.file, 0, h, 12) || h[0] != FCC('R','I','F','F') || h[2] != FCC('A','V','I',' '))
        return MCIERR_INVALID_FILE;
    while (file_at(a.file, at, h, 8)) {
        if (h[0] == FCC('L','I','S','T') && file_at(a.file, at + 8, &h[2], 4)) {
            if (h[2] == FCC('h','d','r','l')) {
                uint32_t n = h[1] < RBMAX ? h[1] : RBMAX;
                if (!file_at(a.file, at + 8, a.rb, n) || !header(a.rb, n, &vs, &as, bi, sizeof bi))
                    return MCIERR_INVALID_FILE;
            } else if (h[2] == FCC('m','o','v','i')) {
                movi = at + 8;
                mend = h[1] < 0x7FFFFFFF - at - 8 ? at + 8 + h[1] : 0x7FFFFFFF;
            }
        } else if (h[0] == FCC('i','d','x','1'))
            ip = at + 8, isz = h[1];
        if (h[1] > 0x7FFFFFFF - at - 9)
            break;
        at += 8 + h[1] + (h[1] & 1);
    }
    if (vs < 0 || !movi)
        return MCIERR_INVALID_FILE;
    if (ip)
        index1(ip, isz, movi, vs, as);
    if (!a.vt.n)
        scan(movi + 4, mend, vs, as);
    if (!a.vt.n)
        return MCIERR_INVALID_FILE;
    a.vt.c[0].len |= KEY;
    a.v.codec = vd_codec(bi);
    if (!a.v.codec)
        return MCIERR_AVI_NOCODEC;
    if (le(bi + 4) > 4096 || le(bi + 8) > 4096)
        return MCIERR_INVALID_FILE;
    a.v.w = (uint16_t)le(bi + 4);
    a.v.h = (uint16_t)le(bi + 8);
    a.v.px = 1;
    if (a.v.codec == CO_RAW24 || a.v.codec == CO_CRAM16 || a.v.codec == CO_CVID)
        vd_icfmt(&a.v, VO_32, 0);
    for (i = 0; i < 256; i++)
        a.pal[i] = le(bi + 40 + i * 4) & 0xFFFFFF;
    return vd_alloc(&a.v) ? 0 : MCIERR_OUT_OF_MEMORY;
}
unsigned av_open(const char *path, const char *title)
{
    static uint8_t reg;
    unsigned r = DosOpen(path);
    RECT q = { 0, 0, 0, 0 };
    if (FAPI_FAILED(r))
        return MCIERR_FILE_NOT_FOUND;
    a.file = (int32_t)r;
    s_cpy(a.path, path, sizeof a.path);
    a.rb = GuiAlloc(RBMAX);
    r = a.rb ? parse() : MCIERR_OUT_OF_MEMORY;
    if (!r) {
        if (!reg)
            reg = GuiRegisterClass("AVIWnd", proc, 0, GuiGetStockObject(BLACK_BRUSH), 0, 0) != 0;
        a.win = GuiCreateWindow(0, "AVIWnd", title, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, 0,
                                200, 200, 0, 0, 0);
        if (a.win) {                    /* so gross, dass das Bild hineinpasst */
            GuiGetClientRect(a.win, &q);
            GuiSetWindowPos(a.win, 0, 0, 0, 200 - q.right + a.v.w, 200 - q.bottom + a.v.h,
                            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        r = MCIERR_OUT_OF_MEMORY;
    }
    av_close();
    return r;
}
