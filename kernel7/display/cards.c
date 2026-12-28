/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Anzeigedienst: die Karten
 *
 *   mga     Matrox Millennium, Mystique, Millennium II; der Kern steht in
 *           drivers/chip/mga.h und gilt auch fuer die 6.x
 *   bochs   Standard-VGA von QEMU und Proxmox (Bochs DISPI)
 *   linear  das Bild, das die UEFI-Firmware eingerichtet hat, jede Karte
 *
 * bochs und linear zeichnet der Prozessor. */
#include "display.h"
#include "../../drivers/chip/mga.h"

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
    sw_image, sw_idle, 0, 0, sw_save, sw_put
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
          (d.vendor == 0x1B36 && d.device == 0x0100)) || !d.bar[2].size)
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
    sw_image, sw_idle, 0, 0, sw_save, sw_put
};

/* --- Matrox -------------------------------------------------------------- */

static struct mga k;
static uint8_t dead;                    /* antwortet nicht mehr */
#define FREE    MGA_ROOM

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

/* 16 Bit: 5:6:5 */
static uint32_t col(uint32_t c)
{
    return k.deep ? c & 0xFFFFFF
                  : (c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x1F);
}

/* Reicht der Speicher fuer len Byte? Ab 2 MB nachsehen: die BAR ist immer
 * gleich gross, und fehlende Baenke spiegeln oft die vorhandenen */
static int has_mem(uint32_t len)
{
    volatile uint32_t *p, *q;
    int32_t a, b;
    int ok = 1;
    if (len <= 0x200000)
        return 1;
    len = (len - 1) & ~4095UL;
    a = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, k.bar_fb, len, 4096);
    b = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, k.bar_fb, len & 0x1FFFFF, 4096);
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
    if ((uint32_t)k.pitch * k.h * (k.deep ? 4 : 2) > d.bar[k.bar_fb].size)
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
    if (!has_mem((uint32_t)k.pitch * k.h * (k.deep ? 4 : 2)))
        goto bad;
    dead = 0;
    W = k.w;
    H = k.h;
    pitch = (uint32_t)k.pitch * (k.deep ? 4 : 2);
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

/* Datenfenster: aufsteigend schreiben, dann fasst die Bruecke zusammen */
static unsigned win;
static void out(uint32_t v)
{
    hm_wr32(k.regs, win, v);
    win = win == 0x1BFC ? 0 : win + 4;
}

static void hw_mono(int x, int y, const uint8_t *bits, unsigned stride,
                    uint32_t fg, uint32_t bg, const struct rect *c)
{
    /* ganze Bytes links vom Ausschnitt weglassen; liegt der Anfang danach
     * noch vor dem Bild, die Bits schieben */
    unsigned skip = (unsigned)(c->x0 - x) >> 3, sh = 0, i, w, dw;
    int l;

    bits += skip + (unsigned)(c->y0 - y) * stride;
    x += (int)(skip * 8);
    if (x < 0) {
        sh = (unsigned)-x;
        x = 0;
    }
    w = (unsigned)(c->x1 - x);
    dw = (w + 31) / 32;
    if (!room())
        return;
    mga_mono(&k, (uint16_t)x, (uint16_t)c->y0, (uint16_t)w,
             (uint16_t)(c->y1 - c->y0), col(fg), bg == DC_NONE ? 0 : col(bg),
             bg == DC_NONE, (uint16_t)c->x0, (uint16_t)c->y0,
             (uint16_t)c->x1, (uint16_t)c->y1);
    win = 0;
    for (l = c->y0; l < c->y1; l++, bits += stride) {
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
static void hw_image(int x, int y, const uint32_t *px, unsigned stride,
                     const struct rect *c)
{
    int i, l;
    if (!room())
        return;
    mga_image(&k, (uint16_t)c->x0, (uint16_t)c->y0, (uint16_t)(c->x1 - c->x0),
              (uint16_t)(c->y1 - c->y0));
    win = 0;
    for (l = c->y0; l < c->y1; l++) {
        const uint32_t *s = px + (unsigned)(l - y) * stride + (c->x0 - x);
        for (i = c->x1 - c->x0; i > 0; i--) {
            uint32_t v = col(*s++);
            if (!k.deep && --i > 0)
                v |= col(*s++) << 16;
            out(v);
        }
    }
}

static void hw_cursor(const uint8_t *andm, const uint8_t *xorm)
{
    uint32_t end = 0x200000 - 0x400;    /* letztes KB der ersten 2 MB */
    int32_t r = 0;
    if (!k.tvp) {
        r = nk5(NK_DISPLAY, NK_U(dsp), NKDI_MAP, k.bar_fb, end & ~4095UL, 4096);
        if (r > -4096 && r < 0)
            return;
        r += (int32_t)(end & 4095);
        mga_idle();
    }
    mga_cursor(&k, andm, xorm, (uint8_t *)r, end);
    if (r)
        nk2(NK_MEM_FREE, r & ~4095, 0);
}
static void hw_curpos(int x, int y, int on)
{
    mga_curpos(&k, (int16_t)x, (int16_t)y, (uint8_t)on);
}

const struct card card_mga = {
    "Matrox", mga_open, mga_end, hw_fill, hw_invert, hw_copy, hw_mono, hw_image, mga_idle,
    hw_cursor, hw_curpos, 0, 0
};
