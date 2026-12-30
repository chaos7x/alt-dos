/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: INT 10h in den Grafikmodi (Zeichen, Punkte, Rollen) und die
 * Farben, wie kernel/vgagfx.c der 6.x */
#include "box.h"

extern const u8 font[256 * 16], font8[256 * 8];
enum { F8 = 0x1000, F14 = 0x1800, F16 = 0x2800, F8LO = 0xFA6E };

/* Modus, Spalten, Zeilen, Zeichenhoehe, Seite in 256 Byte, Seiten */
static const u8 geo[][6] = {
    { 4, 40, 25, 8, 0x40, 1 },    { 5, 40, 25, 8, 0x40, 1 },    { 6, 80, 25, 8, 0x40, 1 },
    { 13, 40, 25, 8, 0x20, 8 },   { 14, 80, 25, 8, 0x40, 4 },   { 15, 80, 25, 14, 0x80, 2 },
    { 16, 80, 25, 14, 0x80, 2 },  { 17, 80, 30, 16, 0xA0, 1 },  { 18, 80, 30, 16, 0xA0, 1 },
    { 19, 40, 25, 8, 0, 1 } };

static void fonts(void)                 /* erst wenn sie jemand braucht: 4 Seiten */
{
    unsigned i;
    if (M8(VBIOS, F16 + 0x41 * 16 + 8))
        return;
    memcpy(mp(VBIOS, F16), font, sizeof font);
    memcpy(mp(VBIOS, F8), font8, sizeof font8);
    memcpy(mp(VBIOS, F8LO), font8, 1024);
    for (i = 0; i < 256; i++)
        memcpy(mp(VBIOS, F14 + i * 14), font + i * 16 + 1, 14);
}
void gfx_vectors(void)
{
    M32(0, 0x1F * 4) = VBIOS << 16 | (F8 + 1024);
    M32(0, 0x43 * 4) = VBIOS << 16 | F16;
}

int gfx_on(void)
{
    u8 m = M8(BDA, 0x49);
    return m > 3 && m != 7;
}
static unsigned cols(void) { return M8(BDA, 0x4A); }
static unsigned rows(void) { return M8(BDA, 0x84) + 1u; }
static unsigned high(void) { return M8(BDA, 0x85); }

/* Grafikmodus m; 0 = kennt die VGA nicht oder kein Speicher */
int gfx_mode(unsigned m, int clear)
{
    unsigned i, k;
    for (i = 0; geo[i][0] != m; i++)
        if (i + 1 == sizeof geo / sizeof *geo)
            return 0;
    if (!vga_mode(m, clear))
        return 0;
    fonts();
    M8(BDA, 0x49) = (u8)m;
    M16(BDA, 0x4A) = geo[i][1];
    M16(BDA, 0x4C) = (u16)(geo[i][4] << 8);
    M16(BDA, 0x4E) = 0;
    for (k = 0; k < 8; k++)
        M16(BDA, 0x50 + k * 2) = 0;
    M16(BDA, 0x60) = 0;
    M8(BDA, 0x62) = 0;
    M8(BDA, 0x84) = (u8)(geo[i][2] - 1);
    M16(BDA, 0x85) = geo[i][3];
    M32(0, 0x43 * 4) = VBIOS << 16 | (geo[i][3] == 8 ? F8 : geo[i][3] == 14 ? F14 : F16);
    M32(0, 0x1F * 4) = VBIOS << 16 | (F8 + 1024);
    return 1;
}

static u32 page(unsigned p)
{
    return M8(BDA, 0x49) >= 13 && M8(BDA, 0x49) < 19 ? (p & 7) * (u32)M16(BDA, 0x4C) : 0;
}
static const u8 *shape(unsigned c)
{
    unsigned v = 0x43;
    if (c > 127 && M8(BDA, 0x49) < 7)
        v = 0x1F, c -= 128;
    return mp(M16(0, v * 4 + 2), M16(0, v * 4) + c * high());
}
static void glyph(unsigned r, unsigned c, unsigned ch, unsigned col, unsigned bg)
{
    const u8 *s = shape(ch);
    unsigned y, h = high(), m = M8(BDA, 0x49);
    int x = m != 0x13 && col & 0x80;
    for (y = 0; y < h; y++)
        vga_line8(c, r * h + y, s[y], col & (m == 0x13 ? 255 : 15), bg, x);
}
void gfx_scroll(int up, unsigned n, unsigned r1, unsigned c1, unsigned r2, unsigned c2, unsigned bg)
{
    unsigned h, r, y, c, fh = high();
    if (r2 >= rows()) r2 = rows() - 1;
    if (c2 >= cols()) c2 = cols() - 1;
    if (r1 > r2 || c1 > c2)
        return;
    h = r2 - r1 + 1;
    if (!n || n > h)
        n = h;
    for (r = 0; r < h; r++) {
        unsigned d = up ? r1 + r : r2 - r;
        for (y = 0; y < fh; y++)
            if (r + n < h)
                vga_move(c1, d * fh + y, (up ? d + n : d - n) * fh + y, c2 - c1 + 1);
            else
                for (c = c1; c <= c2; c++)
                    vga_line8(c, d * fh + y, 0, 0, bg, 0);
    }
}
static void tty_g(unsigned p, u8 ch, unsigned col)
{
    unsigned c = M8(BDA, 0x50 + p * 2), r = M8(BDA, 0x51 + p * 2);
    switch (ch) {
    case 7:  break;
    case 8:  c -= c != 0; break;
    case 10: r++; break;
    case 13: c = 0; break;
    default:
        glyph(r, c, ch, col, 0);
        if (++c >= cols())
            c = 0, r++;
    }
    if (r >= rows()) {
        gfx_scroll(1, 1, 0, 0, rows() - 1, cols() - 1, 0);
        r = rows() - 1;
    }
    M8(BDA, 0x50 + p * 2) = (u8)c;
    M8(BDA, 0x51 + p * 2) = (u8)r;
}
void gfx_tty(u8 ch) { tty_g(0, ch, 7); }

static void show_page(unsigned p)
{
    u32 a = page(p);
    M8(BDA, 0x62) = (u8)p;
    M16(BDA, 0x4E) = (u16)a;
    vga_w(0x3D4, 12);
    vga_w(0x3D5, (u8)(a >> 8));
    vga_w(0x3D4, 13);
    vga_w(0x3D5, (u8)a);
}

/* INT 10h im Grafikmodus; 0 = nicht hier */
int gfx_int10(void)
{
    unsigned p = BH & 7, r, c, i, n, y, h;

    switch (AH) {
    case 0x01: M16(BDA, 0x60) = CX; return 1;
    case 0x02: M16(BDA, 0x50 + p * 2) = DX; return 1;
    case 0x03: DX = M16(BDA, 0x50 + p * 2); CX = M16(BDA, 0x60); return 1;
    case 0x05: show_page(AL & 7); return 1;
    case 0x06: case 0x07:
        vga_at = page(M8(BDA, 0x62));
        gfx_scroll(AH == 6, AL, CH, CL, DH, DL, BH);
        break;
    case 0x08:
        vga_at = page(p);
        r = M8(BDA, 0x51 + p * 2);
        c = M8(BDA, 0x50 + p * 2);
        h = high();
        for (i = 0; i < 256; i++) {
            const u8 *s = shape(i);
            for (y = 0; y < h; y++) {
                unsigned b = 0;
                for (n = 0; n < 8; n++)
                    b = b << 1 | (vga_get(c * 8 + n, r * h + y) != 0);
                if (b != s[y])
                    break;
            }
            if (y == h)
                break;
        }
        AL = (u8)i;                     /* 0 = keins davon */
        AH = 0;
        break;
    case 0x09: case 0x0A:
        i = M8(BDA, 0x49) == 0x13;
        vga_at = i ? 0 : page(p);
        r = M8(BDA, 0x51 + (i ? 0 : p) * 2);
        c = M8(BDA, 0x50 + (i ? 0 : p) * 2);
        for (n = CX; n && r < rows(); n--) {
            glyph(r, c, AL, BL, i ? BH : 0);
            if (++c >= cols())
                c = 0, r++;
        }
        break;
    case 0x0B:
        if (M8(BDA, 0x49) == 4 || M8(BDA, 0x49) == 5) {
            static const u8 set[2][3] = { { 2, 4, 6 }, { 3, 5, 7 } };
            if (BH)
                M8(BDA, 0x66) = (u8)((M8(BDA, 0x66) & ~0x20) | (BL & 1) << 5);
            else
                M8(BDA, 0x66) = (u8)((M8(BDA, 0x66) & 0x20) | (BL & 0x1F));
            i = M8(BDA, 0x66);
            vga_attr(0, (u8)((i & 7) | (i & 8) << 1));
            for (n = 0; n < 3; n++)
                vga_attr(n + 1, (u8)(set[i >> 5 & 1][n] | (i & 0x10)));
        } else if (!BH)
            vga_attr(17, BL);
        return 1;
    case 0x0C:
        vga_at = page(p);
        if (CX < cols() * 8 && DX < rows() * high())
            vga_put(CX, DX, AL & (M8(BDA, 0x49) == 0x13 ? 255 : 15), M8(BDA, 0x49) != 0x13 && AL & 0x80);
        break;
    case 0x0D:
        vga_at = page(p);
        AL = CX < cols() * 8 && DX < rows() * high() ? (u8)vga_get(CX, DX) : 0;
        break;
    case 0x0E:
        vga_at = page(M8(BDA, 0x62));
        tty_g(M8(BDA, 0x62), AL, BL);
        break;
    case 0x0F:
        AL = M8(BDA, 0x49);
        AH = (u8)cols();
        BH = M8(BDA, 0x62);
        return 1;
    case 0x13:
        vga_at = page(p);
        i = M16(BDA, 0x50 + p * 2);
        M16(BDA, 0x50 + p * 2) = DX;
        for (n = 0, c = BP; n < CX; n++) {
            u8 ch = M8(ES, c++);
            tty_g(p, ch, AL & 2 ? M8(ES, c++) : BL);
        }
        if (!(AL & 1))
            M16(BDA, 0x50 + p * 2) = (u16)i;
        break;
    default:
        return 0;
    }
    vga_at = 0;
    return 1;
}

/* INT 10h, AH = 10h: Farben, in jedem Modus */
static void grey(unsigned i)
{
    u8 c[3], v;
    vga_dac(i, c, 0);
    v = (u8)((c[0] * 77 + c[1] * 151 + c[2] * 28 + 128) >> 8);
    c[0] = c[1] = c[2] = v;
    vga_dac(i, c, 1);
}
void gfx_colour(void)
{
    unsigned i;
    u8 c[3];
    switch (AL) {
    case 0x00: vga_attr(BL, BH); break;
    case 0x01: vga_attr(17, BH); break;
    case 0x02:
        for (i = 0; i < 17; i++)
            vga_attr(i == 16 ? 17 : i, M8(ES, DX + i));
        break;
    case 0x07: BH = vga_attr_get(BL); break;
    case 0x08: BH = vga_attr_get(17); break;
    case 0x09:
        for (i = 0; i < 17; i++)
            M8(ES, DX + i) = vga_attr_get(i == 16 ? 17 : i);
        break;
    case 0x10:
        c[0] = DH; c[1] = CH; c[2] = CL;
        vga_dac(BX & 255, c, 1);
        break;
    case 0x12:
        for (i = 0; i < CX && i < 256; i++) {
            memcpy(c, mp(ES, DX + i * 3), 3);
            vga_dac((BX + i) & 255, c, 1);
        }
        break;
    case 0x13:
        i = vga_attr_get(16);
        if (!BL)
            vga_attr(16, (u8)((i & 0x7F) | (BH & 1) << 7));
        else
            vga_attr(20, (u8)(i & 0x80 ? BH : BH << 2));
        break;
    case 0x15:
        vga_dac(BL, c, 0);
        DH = c[0]; CH = c[1]; CL = c[2];
        break;
    case 0x17:
        for (i = 0; i < CX && i < 256; i++) {
            vga_dac((BX + i) & 255, c, 0);
            memcpy(mp(ES, DX + i * 3), c, 3);
        }
        break;
    case 0x1A:
        i = vga_attr_get(16) >> 7;
        BL = (u8)i;
        BH = (u8)(i ? vga_attr_get(20) : vga_attr_get(20) >> 2);
        break;
    case 0x1B:
        for (i = 0; i < CX && i < 256; i++)
            grey((BX + i) & 255);
        break;
    }
}

/* AH = 11h: Zeichensaetze. Eigene im Textmodus zeigt die Konsole nicht */
void gfx_font(void)
{
    fonts();
    if (AL == 0x30) {
        static const u16 at[8] = { 0, 0, F14, F8, F8 + 1024, F14, F16, F16 };
        CX = (u16)high();
        DL = (u8)(rows() - 1);
        if (BH < 2) {
            BP = M16(0, (BH ? 0x43 : 0x1F) * 4);
            cpu->es = M16(0, (BH ? 0x43 : 0x1F) * 4 + 2);
        } else if (BH < 8) {
            BP = at[BH];
            cpu->es = VBIOS;
        }
    } else if (AL == 0x20) {
        M16(0, 0x7C) = BP;
        M16(0, 0x7E) = ES;
    } else if (AL >= 0x21 && AL <= 0x24 && gfx_on()) {
        static const u8 fh[] = { 14, 8, 16 };
        unsigned h = AL == 0x21 ? CX : fh[AL - 0x22];
        if (AL == 0x21)
            M32(0, 0x43 * 4) = (u32)ES << 16 | BP;
        else
            M32(0, 0x43 * 4) = VBIOS << 16 | (AL == 0x22 ? F14 : AL == 0x23 ? F8 : F16);
        M16(BDA, 0x85) = (u16)h;
        M8(BDA, 0x84) = (u8)((BL == 1 ? 14 : BL == 2 ? 25 : BL == 3 ? 43 : DL ? DL : 25) - 1);
    }
}
