/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Anzeigedienst: die Karten
 *
 *   mga     Matrox Millennium, Mystique, Millennium II; der Kern steht in
 *           drivers/chip/mga.h und gilt auch fuer die 6.x
 *   s3      S3 ViRGE-Familie und Trio3D/2X, Kern in drivers/chip/s3v.h
 *   trio    S3 Trio32, Trio64, V+ und V2, Kern in drivers/chip/s3t.h
 *   cl      Cirrus Logic GD5430 bis GD5480, Kern in drivers/chip/cl.h
 *   vmw     VMware SVGA II, Kern in drivers/chip/vmsvga.h
 *   bochs   Standard-VGA von QEMU und Proxmox (Bochs DISPI), auch in deren
 *           VirtIO-Karte
 *   linear  das Bild, das die UEFI-Firmware eingerichtet hat, jede Karte
 *
 * bochs, linear und vmw (bis auf Kopien) zeichnet der Prozessor. */
#include "display.h"
#include "../../drivers/chip/mga.h"
#include "../../drivers/chip/s3t.h"
#include "../../drivers/chip/cl.h"
#include "../../drivers/chip/vmsvga.h"

/* --- Bild im Speicher --------------------------------------------------- */

static uint8_t *fb;
static uint32_t pitch;

static uint32_t pix(uint32_t c)         /* RRGGBBh -> 32 Bit der Karte */
{
    return (c >> 16 & 255) << d.image.red | (c >> 8 & 255) << d.image.green |
           (c & 255) << d.image.blue;
}
static uint32_t *at(int x, int y) { return (uint32_t *)(fb + y * pitch) + x; }

static void sw_fill(const struct rect *r, uint32_t c)
{
    int y;
    c = pix(c);
    for (y = r->y0; y < r->y1; y++) {
        uint32_t *p = at(r->x0, y), n = (uint32_t)(r->x1 - r->x0);
        __asm__ volatile("rep stosl" : "+D"(p), "+c"(n) : "a"(c) : "memory");
    }
}
static void sw_invert(const struct rect *r)
{
    int y, x;
    for (y = r->y0; y < r->y1; y++) {
        uint32_t *p = at(r->x0, y);
        for (x = r->x0; x < r->x1; x++, p++)
            *p = ~*p;
    }
}
static void sw_copy(int sx, int sy, const struct rect *r)
{
    int n = r->y1 - r->y0, i;
    for (i = 0; i < n; i++) {
        int k = sy < r->y0 ? n - 1 - i : i;
        memmove(at(r->x0, r->y0 + k), at(sx, sy + k),
                (size_t)(r->x1 - r->x0) * 4);
    }
}
static void sw_mono(int x, int y, const uint8_t *bits, unsigned stride,
                    uint32_t fg, uint32_t bg, const struct rect *c)
{
    int i, k, see = bg == DC_NONE;
    fg = pix(fg);
    bg = pix(bg);
    for (k = c->y0; k < c->y1; k++) {
        const uint8_t *b = bits + (unsigned)(k - y) * stride;
        uint32_t *p = at(c->x0, k);
        for (i = c->x0 - x; i < c->x1 - x; i++, p++)
            if (b[i >> 3] << (i & 7) & 0x80)
                *p = fg;
            else if (!see)
                *p = bg;
    }
}
static void sw_image(int x, int y, const uint32_t *px, unsigned stride,
                     const struct rect *c)
{
    int i, k;
    for (k = c->y0; k < c->y1; k++) {
        const uint32_t *s = px + (unsigned)(k - y) * stride + (c->x0 - x);
        uint32_t *p = at(c->x0, k);
        for (i = c->x0; i < c->x1; i++)
            *p++ = pix(*s++);
    }
}
static void sw_idle(void) { }
static void sw_save(const struct rect *r, uint32_t *px)
{
    int y, n = r->x1 - r->x0;
    for (y = r->y0; y < r->y1; y++, px += n)
        memcpy(px, at(r->x0, y), (size_t)n * 4);
}
static void sw_put(const struct rect *r, const uint32_t *px)
{
    int y, n = r->x1 - r->x0;
    for (y = r->y0; y < r->y1; y++, px += n)
        memcpy(at(r->x0, y), px, (size_t)n * 4);
}

static int map_fb(uint32_t bar, uint32_t len)
{
    int32_t r = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, bar | NKDI_WC, 0,
                    (len + 4095) & ~4095UL);
    if (r > -4096 && r < 0)
        return -1;
    fb = (uint8_t *)r;
    return 1;
}

/* --- Bild der Firmware --------------------------------------------------- */

static int linear_begin(int w, int h, int bits)
{
    (void)w, (void)h, (void)bits;
    if (!(d.flags & NKDF_FIRMWARE))
        return 0;
    if (d.image.bits != 32)
        return -1;
    W = (int)d.image.width;
    H = (int)d.image.height;
    pitch = d.image.pitch;
    return fb ? 1 : map_fb(NKDI_IMAGE, pitch * d.image.height);
}
static void linear_end(void) { }

const struct card card_linear = {
    "Bild der Firmware", linear_begin, linear_end, sw_fill, sw_invert, sw_copy, sw_mono,
    sw_image, sw_idle, 0, 0, sw_save, sw_put, 0
};

/* --- Bochs DISPI ---------------------------------------------------------
 * BAR 2: ab 400h die Ports 3C0h-3DFh der VGA, ab 500h die Register */

static volatile uint8_t *mmio;

static void dispi(unsigned i, uint16_t v)
{
    *(volatile uint16_t *)(mmio + 0x500 + i * 2) = v;
}

static int bochs_begin(int w, int h, int bits)
{
    int32_t r;
    (void)bits;
    if (!((d.vendor == 0x1234 && d.device == 0x1111) ||
          (d.vendor == 0x1B36 && d.device == 0x0100) ||
          (d.vendor == 0x1AF4 && d.device == 0x1050)) || !d.bar[2].size)
        return 0;
    if (!mmio) {
        r = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, 2, 0, 4096);
        if (r > -4096 && r < 0)
            return -1;
        mmio = (volatile uint8_t *)r;
        if ((*(volatile uint16_t *)(mmio + 0x500) & 0xFFF0) != 0xB0C0) {
            mmio = 0;
            return 0;
        }
    }
    if ((uint32_t)w * (uint32_t)h * 4 > d.bar[0].size)
        return -1;
    if (!fb && map_fb(0, (uint32_t)w * (uint32_t)h * 4) < 0)
        return -1;
    dispi(4, 0);
    dispi(1, (uint16_t)w);
    dispi(2, (uint16_t)h);
    dispi(3, 32);
    dispi(6, (uint16_t)w);
    dispi(8, 0);
    dispi(9, 0);
    dispi(4, 0x41);                     /* an, linear, vorher loeschen */
    mmio[0x400] = 0x20;                 /* 3C0h: Palette frei, sonst dunkel */
    W = w;
    H = h;
    pitch = (uint32_t)w * 4;
    d.image = (struct nk_image){ 0, 0, (uint32_t)w, (uint32_t)h, pitch, 32,
                                 16, 8, 0 };
    return 1;
}
static void bochs_end(void) { dispi(4, 0); }

const struct card card_bochs = {
    "Standard-VGA (Bochs)", bochs_begin, bochs_end, sw_fill, sw_invert, sw_copy, sw_mono,
    sw_image, sw_idle, 0, 0, sw_save, sw_put, 0
};

/* --- Karten mit eigener 2D-Einheit ---------------------------------------- */

static uint8_t dead;                    /* antwortet nicht mehr */

static int spin(int (*done)(void), uint32_t ms)
{
    uint64_t t;
    int i;
    for (i = 0; i < 200; i++)           /* fast immer schon da */
        if (done())
            return 1;
    for (t = now_us() + ms * 1000ULL; now_us() < t;)
        if (done())
            return 1;
    return done();
}

static uint32_t rgb565(uint32_t c)
{
    return (c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x1F);
}

/* Ist der Speicher vor len Byte da, oder spiegelt sich dort die untere
 * Haelfte? Die BAR ist immer gleich gross */
static int is_mem(unsigned bar, uint32_t len, uint32_t half)
{
    volatile uint32_t *p, *q;
    int32_t a, b;
    int ok = 1;
    len = (len - 1) & ~4095UL;
    a = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, bar, len, 4096);
    b = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, bar, len & (half - 1), 4096);
    if ((a < 0 && a > -4096) || (b < 0 && b > -4096))
        return 0;
    p = (volatile uint32_t *)a;
    q = (volatile uint32_t *)b;
    *q = 0;
    *p = 0x55AA3C96;
    if (*p != 0x55AA3C96 || *q)
        ok = 0;
    *p = 0;
    nk2(NK_MEM_FREE, a, 0);
    nk2(NK_MEM_FREE, b, 0);
    return ok;
}
/* Reicht der Speicher fuer len Byte? 2 MB hat jede Karte, die so weit kommt */
static int has_mem(unsigned bar, uint32_t len)
{
    return len <= 0x200000 || is_mem(bar, len, 0x200000);
}

/* Datenfenster: aufsteigend schreiben, dann fasst die Bruecke zusammen. Auch
 * ein Port, dann ist es nur ein Doppelwort gross */
static hwreg_t win;
static unsigned win_at, win_end;
static void out(uint32_t v)
{
    hw_wr32(win, win_at, v);
    win_at += 4;
    if (win_at == win_end)
        win_at = 0;
}
static void window(hwreg_t w, unsigned end)
{
    win = w;
    win_at = 0;
    win_end = end;
}

/* Einfarbiges Bild fuer die Karte: ganze Bytes links vom Ausschnitt weglassen;
 * liegt der Anfang danach noch vor dem Bild, die Bits schieben */
struct strip { const uint8_t *bits; unsigned sh, w; int x; };
static void strip(struct strip *s, int x, int y, const uint8_t *bits,
                  unsigned stride, const struct rect *c)
{
    unsigned skip = (unsigned)(c->x0 - x) >> 3;
    s->bits = bits + skip + (unsigned)(c->y0 - y) * stride;
    s->sh = 0;
    x += (int)(skip * 8);
    if (x < 0) {
        s->sh = (unsigned)-x;
        x = 0;
    }
    s->x = x;
    s->w = (unsigned)(c->x1 - x);
}
static void out_strip(const struct strip *s, unsigned stride, int n)
{
    const uint8_t *bits = s->bits;
    unsigned dw = (s->w + 31) / 32, sh = s->sh, i;
    for (; n; n--, bits += stride) {
        const uint8_t *b = bits;        /* liest bis zu 4 Byte zu weit */
        if (!sh)
            for (i = dw; i; i--, b += 4)
                out(*(const uint32_t *)b);
        else
            for (i = dw; i; i--, b += 4)
                out(__builtin_bswap32(__builtin_bswap32(*(const uint32_t *)b) << sh |
                                      b[4] >> (8 - sh)));
    }
}
static void out_565(const uint32_t *s, int n)
{
    uint32_t v;
    for (; n > 0; n -= 2) {
        v = rgb565(*s++);
        if (n > 1)
            v |= rgb565(*s++) << 16;
        out(v);
    }
}

/* Platz fuer das Bild des Zeigers: gleich hinter dem Schirm, 1 KB */
static uint32_t cur_at(void)
{
    return (pitch * (uint32_t)H + 1023) & ~1023UL;
}
static uint8_t *cur_map(unsigned bar)
{
    int32_t r = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, bar, cur_at() & ~4095UL, 4096);
    return r > -4096 && r < 0 ? 0 : (uint8_t *)r + (cur_at() & 4095);
}
static void cur_unmap(uint8_t *p)
{
    nk2(NK_MEM_FREE, NK_U(p) & ~4095UL, 0);
}

/* --- Matrox -------------------------------------------------------------- */

static struct mga k;
#define FREE    MGA_ROOM

static int has_room(void) { return mga_room(&k) >= FREE; }
static int is_idle(void) { return !mga_busy(&k); }
static int lock0(void) { return mga_locked(&k, 0); }
static int lock1(void) { return mga_locked(&k, 1); }

static int room(void)
{
    if (!dead && !spin(has_room, 1000))
        dead = 1;
    return !dead;
}
static void mga_idle(void)
{
    if (!dead && !spin(is_idle, 1000))
        dead = 1;
}

static uint32_t col(uint32_t c)
{
    return k.deep ? c & 0xFFFFFF : rgb565(c);
}

static int mga_open(int w, int h, int bits)
{
    unsigned i;
    int32_t r;
    if (d.vendor != 0x102B || !mga_id(&k, d.device, d.rev))
        return 0;
    if (!k.regs) {
        r = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, !k.bar_fb, 0, MGA_REGS);
        if (r > -4096 && r < 0)
            return -1;
        k.regs = (HWREGS)r;
    }
    for (i = 0; i < MGA_MODES && (mga_modes[i].w != w || mga_modes[i].h != h); i++)
        ;
    if (!mga_begin(&k, d.option, (uint8_t)i, bits == 32))
        return -1;
    W = k.w;
    H = k.h;
    pitch = (uint32_t)k.pitch * (k.deep ? 4 : 2);
    if (cur_at() + 1024 > d.bar[k.bar_fb].size)
        return -1;
    if (d.flags & NKDF_GRAPHICS)        /* ein anderer kam nicht mehr dazu */
        memcpy(&k.saved, d.keep, sizeof k - offsetof(struct mga, saved));
    else if (!k.saved)
        mga_save(&k);
    mga_set(&k, 0);
    if (!spin(lock0, 100))
        goto bad;
    mga_set(&k, 1);
    if (!spin(lock1, 100))
        goto bad;
    mga_set(&k, 2);
    if (!has_mem(k.bar_fb, k.tvp ? pitch * (uint32_t)H : cur_at() + 1024))
        goto bad;
    dead = 0;
    d.image = (struct nk_image){ k.bar_fb, 0, k.w, k.h, pitch,
                                 k.deep ? 32 : 16, 16, 8, 0 };
    memcpy(d.keep, &k.saved, sizeof k - offsetof(struct mga, saved));
    return 1;
bad:
    mga_text(&k);
    return -1;
}
_Static_assert(sizeof(struct mga) - offsetof(struct mga, saved) <=
               sizeof d.keep, "keep zu klein");

static void mga_end(void)
{
    mga_idle();
    mga_text(&k);
}

static void hw_fill(const struct rect *r, uint32_t c)
{
    if (room())
        mga_fill(&k, (uint16_t)r->x0, (uint16_t)r->y0,
                 (uint16_t)(r->x1 - r->x0), (uint16_t)(r->y1 - r->y0), col(c));
}
static void hw_invert(const struct rect *r)
{
    if (room())
        mga_invert(&k, (uint16_t)r->x0, (uint16_t)r->y0,
                   (uint16_t)(r->x1 - r->x0), (uint16_t)(r->y1 - r->y0));
}
static void hw_copy(int sx, int sy, const struct rect *r)
{
    if (room())
        mga_copy(&k, (uint16_t)sx, (uint16_t)sy, (uint16_t)r->x0,
                 (uint16_t)r->y0, (uint16_t)(r->x1 - r->x0),
                 (uint16_t)(r->y1 - r->y0));
}

static void hw_mono(int x, int y, const uint8_t *bits, unsigned stride,
                    uint32_t fg, uint32_t bg, const struct rect *c)
{
    struct strip s;
    strip(&s, x, y, bits, stride, c);
    if (!room())
        return;
    mga_mono(&k, (uint16_t)s.x, (uint16_t)c->y0, (uint16_t)s.w,
             (uint16_t)(c->y1 - c->y0), col(fg), bg == DC_NONE ? 0 : col(bg),
             bg == DC_NONE, (uint16_t)c->x0, (uint16_t)c->y0,
             (uint16_t)c->x1, (uint16_t)c->y1);
    window((hwreg_t)k.regs, 0x1C00);
    out_strip(&s, stride, c->y1 - c->y0);
}
static void hw_image(int x, int y, const uint32_t *px, unsigned stride,
                     const struct rect *c)
{
    int i, l;
    if (!room())
        return;
    mga_image(&k, (uint16_t)c->x0, (uint16_t)c->y0, (uint16_t)(c->x1 - c->x0),
              (uint16_t)(c->y1 - c->y0));
    window((hwreg_t)k.regs, 0x1C00);
    for (l = c->y0; l < c->y1; l++) {
        const uint32_t *s = px + (unsigned)(l - y) * stride + (c->x0 - x);
        if (!k.deep)
            out_565(s, c->x1 - c->x0);
        else
            for (i = c->x1 - c->x0; i > 0; i--)
                out(*s++ & 0xFFFFFF);
    }
}

static void hw_cursor(const uint8_t *andm, const uint8_t *xorm)
{
    uint8_t *p = 0;
    if (!k.tvp) {
        p = cur_map(k.bar_fb);
        if (!p)
            return;
        mga_idle();
    }
    mga_cursor(&k, andm, xorm, p, cur_at());
    if (p)
        cur_unmap(p);
}
static void hw_curpos(int x, int y, int on)
{
    mga_curpos(&k, (int16_t)x, (int16_t)y, (uint8_t)on);
}

const struct card card_mga = {
    "Matrox", mga_open, mga_end, hw_fill, hw_invert, hw_copy, hw_mono, hw_image, mga_idle,
    hw_cursor, hw_curpos, 0, 0, 0
};

/* --- S3 ViRGE und Trio3D/2X ------------------------------------------------ */

static struct s3v v;

static int s3_has_room(void) { return s3v_room(&v) >= S3V_ROOM; }
static int s3_is_idle(void) { return !s3v_busy(&v); }

static int s3_room(void)
{
    if (!dead && !spin(s3_has_room, 1000))
        dead = 1;
    return !dead;
}
static void s3_idle(void)
{
    if (!dead && !spin(s3_is_idle, 1000))
        dead = 1;
}

/* IN und OUT auf die Ports der Karte, bis sie wieder im Textmodus ist */
static int ports(int on)
{
    return nk3(NK_DISPLAY, dsp, NKDI_PORTS, on) == 0;
}

/* Das BIOS laesst das Registerfenster meist aus, dann hilft nur der Weg ueber
 * die Ports */
static uint8_t s3_crt(uint8_t i, int c)
{
    uint8_t old;
    hw_wr8(0x3D4, 0, i);
    old = hw_rd8(0x3D4, 1);
    if (c >= 0)
        hw_wr8(0x3D4, 1, (uint8_t)c);
    return old;
}
static void s3_wake(void)
{
    uint8_t o38, o39, base = (uint8_t)(d.bar[0].base >> 24);
    if (!ports(1))
        return;
    o38 = s3_crt(0x38, 0x48);
    o39 = s3_crt(0x39, 0xA5);
    if (s3_crt(0x59, -1) != base)       /* manche DX, sagt X.Org */
        s3_crt(0x59, base);
    s3_crt(0x53, s3_crt(0x53, -1) | 0x08);
    s3_crt(0x39, o39);
    s3_crt(0x38, o38);
    ports(0);
}

static int s3_open(int w, int h, int bits)
{
    unsigned i;
    int32_t r;
    if (d.vendor != 0x5333 || !s3v_id(&v, d.device))
        return 0;
    if (d.bar[0].size < S3V_BASE + S3V_REGS)
        return -1;
    if (!v.regs) {
        r = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, 0, S3V_BASE, S3V_REGS);
        if (r > -4096 && r < 0)
            return -1;
        v.regs = (HWREGS)r;
    }
    for (i = 0; i < S3V_MODES && (s3v_modes[i].w != w || s3v_modes[i].h != h); i++)
        ;
    if (!s3v_begin(&v, (uint8_t)i, bits == 32))
        return -1;
    if (!s3v_alive(&v)) {
        s3_wake();
        if (!s3v_alive(&v))
            return -1;
    }
    if (d.flags & NKDF_GRAPHICS)        /* ein anderer kam nicht mehr dazu */
        memcpy(&v.saved, d.keep, sizeof v - offsetof(struct s3v, saved));
    else
        s3v_save(&v);
    W = v.w;
    H = v.h;
    pitch = v.pitch;
    s3v_set(&v, 0);
    nk_sleep(10);
    s3v_set(&v, 1);
    dead = 0;
    s3_idle();
    if (dead || !has_mem(0, cur_at() + 1024))
        goto bad;
    d.image = (struct nk_image){ 0, 0, v.w, v.h, pitch, v.deep ? 32 : 16, 16, 8, 0 };
    if (v.deep && !fb && map_fb(0, pitch * (uint32_t)H) < 0)
        goto bad;
    memcpy(d.keep, &v.saved, sizeof v - offsetof(struct s3v, saved));
    return 1;
bad:
    s3v_text(&v);
    return -1;
}
_Static_assert(sizeof(struct s3v) - offsetof(struct s3v, saved) <=
               sizeof d.keep, "keep zu klein");

static void s3_end(void)
{
    s3_idle();
    s3v_text(&v);
}

static void s3_fill(const struct rect *r, uint32_t c)
{
    int y, n = v.lines ? 1 : r->y1 - r->y0;
    for (y = r->y0; y < r->y1 && s3_room(); y += n)
        s3v_fill(&v, (uint16_t)r->x0, (uint16_t)y, (uint16_t)(r->x1 - r->x0),
                 (uint16_t)n, v.deep ? c & 0xFFFFFF : rgb565(c));
}
static void s3_invert(const struct rect *r)
{
    int y, n = v.lines ? 1 : r->y1 - r->y0;
    for (y = r->y0; y < r->y1 && s3_room(); y += n)
        s3v_invert(&v, (uint16_t)r->x0, (uint16_t)y, (uint16_t)(r->x1 - r->x0),
                   (uint16_t)n);
}
/* Senkrecht in Streifen, so hoch wie der Weg: Quelle und Ziel ueberlappen sich
 * dann in keinem Auftrag */
static void s3_copy(int sx, int sy, const struct rect *r)
{
    int h = r->y1 - r->y0, up = sy < r->y0, n = up ? r->y0 - sy : sy - r->y0, y, m;
    if (v.lines)
        n = 1;
    else if (n < 4)
        n = h;
    for (y = 0; y < h && s3_room(); y += m) {
        m = h - y < n ? h - y : n;
        s3v_copy(&v, (uint16_t)sx, (uint16_t)(up ? sy + h - y - m : sy + y),
                 (uint16_t)r->x0, (uint16_t)(up ? r->y1 - y - m : r->y0 + y),
                 (uint16_t)(r->x1 - r->x0), (uint16_t)m);
    }
}
static void s3_mono(int x, int y, const uint8_t *bits, unsigned stride,
                    uint32_t fg, uint32_t bg, const struct rect *c)
{
    struct strip s;
    if (v.deep) {
        s3_idle();
        sw_mono(x, y, bits, stride, fg, bg, c);
        return;
    }
    strip(&s, x, y, bits, stride, c);
    if (!s3_room())
        return;
    s3v_mono(&v, (uint16_t)s.x, (uint16_t)c->y0, (uint16_t)s.w,
             (uint16_t)(c->y1 - c->y0), rgb565(fg), bg == DC_NONE ? 0 : rgb565(bg),
             bg == DC_NONE, (uint16_t)c->x0, (uint16_t)c->y0,
             (uint16_t)c->x1, (uint16_t)c->y1);
    window((hwreg_t)v.regs, S3V_DATA);
    out_strip(&s, stride, c->y1 - c->y0);
}
static void s3_image(int x, int y, const uint32_t *px, unsigned stride,
                     const struct rect *c)
{
    int l;
    if (v.deep) {
        s3_idle();
        sw_image(x, y, px, stride, c);
        return;
    }
    if (!s3_room())
        return;
    s3v_image(&v, (uint16_t)c->x0, (uint16_t)c->y0, (uint16_t)(c->x1 - c->x0),
              (uint16_t)(c->y1 - c->y0));
    window((hwreg_t)v.regs, S3V_DATA);
    for (l = c->y0; l < c->y1; l++)
        out_565(px + (unsigned)(l - y) * stride + (c->x0 - x), c->x1 - c->x0);
}

static void s3_cursor(const uint8_t *andm, const uint8_t *xorm)
{
    uint8_t *p = cur_map(0);
    if (!p)
        return;
    s3_idle();
    s3v_cursor(&v, andm, xorm, p, cur_at());
    cur_unmap(p);
}
static void s3_curpos(int x, int y, int on)
{
    s3v_curpos(&v, (int16_t)x, (int16_t)y, (uint8_t)(on != 0));
}

const struct card card_s3 = {
    "S3 ViRGE", s3_open, s3_end, s3_fill, s3_invert, s3_copy, s3_mono, s3_image, s3_idle,
    s3_cursor, s3_curpos, 0, 0, 0
};

/* --- S3 Trio32, Trio64, V+, V2 ---------------------------------------------- */

static struct s3t t3;

static int t3_is_idle(void) { return !s3t_busy(); }

static int t3_room(void)
{
    if (!dead && !spin(s3t_room, 1000))
        dead = 1;
    return !dead;
}
static void t3_idle(void)
{
    if (!dead && !spin(t3_is_idle, 1000))
        dead = 1;
}
/* Farben, Verknuepfung und Ausschnitt fuellen die Schlange schon fast */
static int t3_plain(uint16_t mix)
{
    if (!t3_room())
        return 0;
    s3t_plain(&t3, mix);
    return t3_room();
}

static int t3_open(int w, int h, int bits)
{
    unsigned i;
    if (d.vendor != 0x5333 || !s3t_id(&t3, d.device))
        return 0;
    if (bits == 32 || !ports(1))
        return -1;
    for (i = 0; i < S3V_MODES && (s3v_modes[i].w != w || s3v_modes[i].h != h); i++)
        ;
    if (!s3t_alive(&t3) || !s3t_begin(&t3, (uint8_t)i))
        goto off;
    if (d.flags & NKDF_GRAPHICS)        /* ein anderer kam nicht mehr dazu */
        memcpy(&t3.v.saved, d.keep, sizeof t3.v - offsetof(struct s3v, saved));
    else
        s3v_save(&t3.v);
    W = t3.v.w;
    H = t3.v.h;
    pitch = t3.v.pitch;
    s3t_set(&t3, 0);
    nk_sleep(10);
    s3t_set(&t3, 1);
    dead = 0;
    t3_idle();
    if (dead || !has_mem(0, cur_at() + 1024)) {
        s3t_text(&t3);
        goto off;
    }
    d.image = (struct nk_image){ 0, 0, t3.v.w, t3.v.h, pitch, 16, 16, 8, 0 };
    memcpy(d.keep, &t3.v.saved, sizeof t3.v - offsetof(struct s3v, saved));
    return 1;
off:
    ports(0);
    return -1;
}
static void t3_end(void)
{
    t3_idle();
    s3t_text(&t3);
}

static void t3_fill(const struct rect *r, uint32_t c)
{
    if (t3_plain(TM_FG))
        s3t_fill(&t3, (uint16_t)r->x0, (uint16_t)r->y0, (uint16_t)(r->x1 - r->x0),
                 (uint16_t)(r->y1 - r->y0), (uint16_t)rgb565(c));
}
static void t3_invert(const struct rect *r)
{
    if (t3_plain(TM_NOT))
        s3t_invert(&t3, (uint16_t)r->x0, (uint16_t)r->y0, (uint16_t)(r->x1 - r->x0),
                   (uint16_t)(r->y1 - r->y0));
}
static void t3_copy(int sx, int sy, const struct rect *r)
{
    if (t3_plain(TM_BLT))
        s3t_copy((uint16_t)sx, (uint16_t)sy, (uint16_t)r->x0, (uint16_t)r->y0,
                 (uint16_t)(r->x1 - r->x0), (uint16_t)(r->y1 - r->y0));
}
static void t3_mono(int x, int y, const uint8_t *bits, unsigned stride,
                    uint32_t fg, uint32_t bg, const struct rect *c)
{
    struct strip s;
    strip(&s, x, y, bits, stride, c);
    if (!t3_room())
        return;
    s3t_expand(&t3, (uint16_t)rgb565(bg), bg == DC_NONE);
    if (!t3_room())
        return;
    s3t_clip(&t3, (uint16_t)c->x0, (uint16_t)c->y0, (uint16_t)c->x1, (uint16_t)c->y1);
    t3_idle();
    if (dead)
        return;
    s3t_mono(&t3, (uint16_t)s.x, (uint16_t)c->y0, (uint16_t)s.w,
             (uint16_t)(c->y1 - c->y0), (uint16_t)rgb565(fg));
    window(S3T_DATA, 4);
    out_strip(&s, stride, c->y1 - c->y0);
}
static void t3_image(int x, int y, const uint32_t *px, unsigned stride,
                     const struct rect *c)
{
    int l;
    if (!t3_plain(TM_DATA))
        return;
    t3_idle();
    if (dead)
        return;
    s3t_image(&t3, (uint16_t)c->x0, (uint16_t)c->y0, (uint16_t)(c->x1 - c->x0),
              (uint16_t)(c->y1 - c->y0));
    window(S3T_DATA, 4);
    for (l = c->y0; l < c->y1; l++)
        out_565(px + (unsigned)(l - y) * stride + (c->x0 - x), c->x1 - c->x0);
}
static void t3_cursor(const uint8_t *andm, const uint8_t *xorm)
{
    uint8_t *p = cur_map(0);
    if (!p)
        return;
    t3_idle();
    s3v_cursor(&t3.v, andm, xorm, p, cur_at());
    cur_unmap(p);
}
static void t3_curpos(int x, int y, int on)
{
    s3v_curpos(&t3.v, (int16_t)x, (int16_t)y, (uint8_t)(on != 0));
}

const struct card card_trio = {
    "S3 Trio", t3_open, t3_end, t3_fill, t3_invert, t3_copy, t3_mono, t3_image, t3_idle,
    t3_cursor, t3_curpos, 0, 0, 0
};

/* --- Cirrus Logic GD543x, GD544x, GD5480 -------------------------------------- */

static struct cl cl;
static uint8_t *cl_mem;                 /* die letzten 4 KB der Karte */

static int cl_is_idle(void) { return !cl_busy(); }
static void cl_idle(void)
{
    if (!dead && !spin(cl_is_idle, 1000))
        dead = 1;
}
static int cl_ready(void)
{
    cl_idle();
    return !dead;
}

static int cl_open(int w, int h, int bits)
{
    unsigned i;
    int32_t r;
    if (d.vendor != 0x1013 || !cl_id(&cl, d.device))
        return 0;
    if (bits == 32 || !ports(1))
        return -1;
    for (i = 0; i < CL_MODES && (cl_modes[i].w != w || cl_modes[i].h != h); i++)
        ;
    if (!cl_alive() || !cl_begin(&cl, (uint8_t)i))
        goto off;
    if (d.flags & NKDF_GRAPHICS)        /* ein anderer kam nicht mehr dazu */
        memcpy(&cl.saved, d.keep, sizeof cl - offsetof(struct cl, saved));
    else
        cl_save(&cl);
    W = cl.w;
    H = cl.h;
    pitch = cl.pitch;
    cl_set(&cl);
    /* Muster und Zeiger liegen am wirklichen Ende */
    while (cl.kb > 1024 && !is_mem(0, (uint32_t)cl.kb << 10, (uint32_t)cl.kb << 9))
        cl.kb >>= 1;
    if (cl_top(&cl) < pitch * (uint32_t)H)
        goto bad;
    if (!fb && map_fb(0, pitch * (uint32_t)H) < 0)
        goto bad;
    r = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, 0, cl_top(&cl), 4096);
    if (r > -4096 && r < 0)
        goto bad;
    cl_mem = (uint8_t *)r;
    memset(cl_mem + CL_PAT, 0xFF, 8);
    dead = 0;
    cl_idle();
    if (dead)
        goto bad;
    d.image = (struct nk_image){ 0, 0, cl.w, cl.h, pitch, 16, 16, 8, 0 };
    memcpy(d.keep, &cl.saved, sizeof cl - offsetof(struct cl, saved));
    return 1;
bad:
    cl_text(&cl);
off:
    ports(0);
    return -1;
}
_Static_assert(sizeof(struct cl) - offsetof(struct cl, saved) <= sizeof d.keep,
               "keep zu klein");

static void cl_end(void)
{
    cl_idle();
    cl_text(&cl);
}

static void c_fill(const struct rect *r, uint32_t c)
{
    if (cl_ready())
        cl_fill(&cl, (uint16_t)r->x0, (uint16_t)r->y0, (uint16_t)(r->x1 - r->x0),
                (uint16_t)(r->y1 - r->y0), (uint16_t)rgb565(c));
}
static void c_invert(const struct rect *r)
{
    if (cl_ready())
        cl_invert(&cl, (uint16_t)r->x0, (uint16_t)r->y0, (uint16_t)(r->x1 - r->x0),
                  (uint16_t)(r->y1 - r->y0));
}
static void c_copy(int sx, int sy, const struct rect *r)
{
    if (cl_ready())
        cl_copy(&cl, (uint16_t)sx, (uint16_t)sy, (uint16_t)r->x0, (uint16_t)r->y0,
                (uint16_t)(r->x1 - r->x0), (uint16_t)(r->y1 - r->y0));
}
/* vier Byte eines einfarbigen Bildes, sh Bits nach links geschoben */
static uint32_t bits32(const uint8_t *b, unsigned sh)
{
    uint32_t v = *(const uint32_t *)b;
    return !sh ? v : __builtin_bswap32(__builtin_bswap32(v) << sh | b[4] >> (8 - sh));
}
/* Die Einheit beschneidet nicht, und die Zeilen folgen ohne Luecke */
static void c_mono(int x, int y, const uint8_t *bits, unsigned stride,
                   uint32_t fg, uint32_t bg, const struct rect *c)
{
    unsigned skip = (unsigned)(c->x0 - x), sh = skip & 7, n, have = 0;
    unsigned bytes = (unsigned)(c->x1 - c->x0 + 7) >> 3;
    uint32_t v = 0;                     /* have Bits, die noch warten */
    if (!cl_ready())
        return;
    cl_mono(&cl, (uint16_t)c->x0, (uint16_t)c->y0, (uint16_t)(c->x1 - c->x0),
            (uint16_t)(c->y1 - c->y0), (uint16_t)rgb565(fg), (uint16_t)rgb565(bg),
            bg == DC_NONE);
    window((hwreg_t)cl_mem + CL_BITS, CL_CUR - CL_BITS);
    bits += (skip >> 3) + (unsigned)(c->y0 - y) * stride;
    for (n = (unsigned)(c->y1 - c->y0); n; n--, bits += stride) {
        const uint8_t *b = bits;
        unsigned left = bytes;
        for (; left >= 4; left -= 4, b += 4) {
            uint32_t w = bits32(b, sh);
            out(v | w << have);
            v = have ? w >> (32 - have) : 0;
        }
        if (left) {
            uint32_t w = bits32(b, sh) & ((1UL << left * 8) - 1);
            v |= w << have;
            have += left * 8;
            if (have >= 32) {
                out(v);
                have -= 32;
                v = have ? w >> (left * 8 - have) : 0;
            }
        }
    }
    if (have)
        out(v);
}
/* gleich in den Bildspeicher: die Einheit naehme dieselben Daten */
static void c_image(int x, int y, const uint32_t *px, unsigned stride,
                    const struct rect *c)
{
    int l;
    if (!cl_ready())
        return;
    for (l = c->y0; l < c->y1; l++) {
        const uint32_t *s = px + (unsigned)(l - y) * stride + (c->x0 - x);
        uint16_t *p = (uint16_t *)(fb + (unsigned)l * pitch) + c->x0;
        int n = c->x1 - c->x0;
        if (NK_U(p) & 2) {
            *p++ = (uint16_t)rgb565(*s++);
            n--;
        }
        for (; n > 1; n -= 2, p += 2, s += 2)
            *(uint32_t __attribute__((may_alias)) *)p = rgb565(s[0]) | rgb565(s[1]) << 16;
        if (n)
            *p = (uint16_t)rgb565(*s);
    }
}
static void c_shape(void)
{
    if (cl_ready())
        cl_shape(&cl, cl_mem + CL_CUR);
}
static void c_cursor(const uint8_t *andm, const uint8_t *xorm)
{
    cl_cursor(&cl, andm, xorm);
    c_shape();
}
static void c_curpos(int x, int y, int on)
{
    if (on && cl_curshift(&cl, (int16_t)x, (int16_t)y))
        c_shape();
    cl_curpos(&cl, (int16_t)x, (int16_t)y, (uint8_t)(on != 0));
}

const struct card card_cl = {
    "Cirrus Logic", cl_open, cl_end, c_fill, c_invert, c_copy, c_mono, c_image, cl_idle,
    c_cursor, c_curpos, 0, 0, 0
};

/* --- VMware SVGA II (Fusion, Workstation, ESXi; QEMU -vga vmware) -------------
 * Text und Bilder kann sie nicht, der Bildspeicher einer VM ist so schnell wie
 * jeder andere: der Prozessor zeichnet, die Karte kopiert und zeigt die Maus.
 * Ohne traces (QEMU) zeigt sie nur, was ihr vw_flush meldet; auch wenn eine
 * andere Sitzung vorn ist und der Kernel in das Bild schreibt. */

static struct vmsvga vw;
static struct rect vw_new;              /* seit der letzten Meldung bemalt */

static void vw_dirty(const struct rect *r)
{
    if (vw.traces)
        return;
    if (vw_new.x0 >= vw_new.x1) {
        vw_new = *r;
        return;
    }
    if (r->x0 < vw_new.x0) vw_new.x0 = r->x0;
    if (r->y0 < vw_new.y0) vw_new.y0 = r->y0;
    if (r->x1 > vw_new.x1) vw_new.x1 = r->x1;
    if (r->y1 > vw_new.y1) vw_new.y1 = r->y1;
}
static int vw_done(void) { return !vms_busy(&vw); }
static void vw_idle(void)
{
    if (!dead && !spin(vw_done, 1000))
        dead = 1;
}
static int vw_room(void)
{
    if (vms_room(&vw, VMS_ROOM))
        return 1;
    vms_kick(&vw);
    vw_idle();
    return vms_room(&vw, VMS_ROOM);
}
static uint32_t vw_flush(int shown)
{
    if (vw.traces)
        return NK_FOREVER;
    if (!shown)
        vw_new = (struct rect){ 0, 0, (int16_t)W, (int16_t)H };
    if (vw_new.x0 < vw_new.x1 && vw_room()) {
        vms_upd(&vw, (uint16_t)vw_new.x0, (uint16_t)vw_new.y0,
                (uint16_t)(vw_new.x1 - vw_new.x0), (uint16_t)(vw_new.y1 - vw_new.y0));
        vms_kick(&vw);
        vw_new.x1 = vw_new.x0;
    }
    return shown ? NK_FOREVER : 100;
}

static int vw_try(int w, int h, int cursor)
{
    int32_t r;
    if (d.vendor != 0x15AD || d.device != 0x0405)
        return 0;
    if (d.bar[0].size || !d.bar[0].base || (uint32_t)w * (uint32_t)h * 4 > d.bar[1].size ||
        d.bar[2].size < VMS_RING || !ports(1))
        return -1;
    vw.io = d.bar[0].base;
    if (!vw.f) {
        r = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, 2, 0, VMS_RING);
        if (r > -4096 && r < 0)
            goto off;
        vw.f = (HWREGS)r;
    }
    if (!vms_id(&vw))
        goto off;
    if (cursor && !(vw.caps & VMS_CAP_CURSOR)) {
        ports(0);
        return 0;                       /* gleich card_vmw0 */
    }
    if ((!fb && map_fb(1, d.bar[1].size < 0x1000000 ? d.bar[1].size :
                                          0x1000000) < 0))
        goto off;
    pitch = (uint32_t)w * 4;
    dead = 0;
    if (!vms_enter(&vw, (uint16_t)w, (uint16_t)h, (uint16_t)pitch, 32))
        goto off;
    vw.was = 0;                         /* davor war Text, auch wenn ein
                                           anderer nicht mehr dazu kam */
    W = w;
    H = h;
    d.image = (struct nk_image){ 1, 0, (uint32_t)w, (uint32_t)h, pitch, 32, 16, 8, 0 };
    vw_new = (struct rect){ 0, 0, (int16_t)w, (int16_t)h };
    return 1;
off:
    ports(0);
    return -1;
}
static int vw_open(int w, int h, int bits) { (void)bits; return vw_try(w, h, 1); }
static int vw_open0(int w, int h, int bits) { (void)bits; return vw_try(w, h, 0); }
static void vw_end(void)
{
    vw_idle();
    vms_leave(&vw);
}

static void vw_fill(const struct rect *r, uint32_t c) { sw_fill(r, c); vw_dirty(r); }
static void vw_invert(const struct rect *r) { sw_invert(r); vw_dirty(r); }
static void vw_copy(int sx, int sy, const struct rect *r)
{
    /* die CPU zeichnet gleich weiter: warten */
    if (!(vw.caps & VMS_CAP_COPY) || !vms_live(&vw) || dead || !vw_room()) {
        sw_copy(sx, sy, r);
        vw_dirty(r);
        return;
    }
    vms_blit(&vw, (uint16_t)sx, (uint16_t)sy, (uint16_t)r->x0, (uint16_t)r->y0,
             (uint16_t)(r->x1 - r->x0), (uint16_t)(r->y1 - r->y0));
    vms_kick(&vw);
    vw_idle();
}
static void vw_mono(int x, int y, const uint8_t *bits, unsigned stride,
                    uint32_t fg, uint32_t bg, const struct rect *c)
{
    sw_mono(x, y, bits, stride, fg, bg, c);
    vw_dirty(c);
}
static void vw_image(int x, int y, const uint32_t *px, unsigned stride,
                     const struct rect *c)
{
    sw_image(x, y, px, stride, c);
    vw_dirty(c);
}
static void vw_put(const struct rect *r, const uint32_t *px) { sw_put(r, px); vw_dirty(r); }

static void vw_cursor(const uint8_t *andm, const uint8_t *xorm)
{
    if (!vw_room())
        return;
    vms_cursor(&vw, andm, xorm, 0, 0);
    vms_kick(&vw);
}
static void vw_curpos(int x, int y, int on)
{
    vms_curpos(&vw, (uint16_t)x, (uint16_t)y, (uint8_t)(on != 0));
}

const struct card card_vmw = {
    "VMware SVGA II", vw_open, vw_end, vw_fill, vw_invert, vw_copy, vw_mono, vw_image,
    vw_idle, vw_cursor, vw_curpos, 0, 0, vw_flush
};
const struct card card_vmw0 = {         /* ohne Zeiger in der Karte */
    "VMware SVGA II", vw_open0, vw_end, vw_fill, vw_invert, vw_copy, vw_mono, vw_image,
    vw_idle, 0, 0, sw_save, vw_put, vw_flush
};
