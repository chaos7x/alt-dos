/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: die VGA. Register, vier Ebenen zu 64 KB, Palette
 *
 * Alles liegt im Speicher der Box. Was der Schirm zeigen soll, geht mit NK_CON_IMAGE
 * hinaus: steht die Karte im Textmodus, dieselben Register und Ebenen (dann sieht
 * jeder verbogene Modus aus wie auf einer echten VGA), sonst fertige Punkte.
 *
 * Schreiben soll schnell gehen: solange ein Zugriff genau ein Byte einer Ebene trifft
 * (13h, Mode X mit einer Ebene in der Maske), zeigt A0000h direkt auf den Speicher
 * dahinter. Nur was die VGA dabei umrechnen wuerde, haelt an und wird hier nachgebildet
 * (insn.c). */
#include "box.h"

#define PL      65536UL
#define WIN     0xA0000UL

static u8 *vram;                        /* vier Ebenen; dahinter 64 KB fuer 13h */
#define lin     (vram + 4 * PL)
static u8 *old;                         /* was der Schirm schon hat */
#define OLD     (6 * PL)
static u8 fresh;                        /* neuer Modus: alles neu zeigen */
struct nk_vga vr;                       /* misc, seq, crtc, gc, attr, pal */
static u8 aidx, aff, rx[3], dw, dr, dc, scr_on = 0x20;
static u8 latch[4];
u16 crt_cur;                            /* Cursor der Karte: Zelle */

/* Was zeigt A0000h? 0 = haelt an, 1-4 = Ebene, 5 = 13h, 6 = leeren Speicher */
u8 vga_shows = 6;
#define shows vga_shows
static u8 trust;                        /* so oft in Folge war der erste Zugriff ein Schreiben */

int vga_gfx(void) { return (vr.gc[6] & 1) != 0; }

static int chain4(void) { return vr.seq[4] & 8; }
static int cga(void) { return (vr.gc[6] >> 2 & 3) == 3; }       /* B8000h: gewoehnlicher Speicher */

static u8 *seiten(u32 n)                /* leere, 0 = kein Platz */
{
    int32_t r = nk3(NK_MEM_ALLOC, 0, n, NKP_R | NKP_W);
    return r < 0 && r > -4096 ? 0 : (u8 *)r;
}
static void drop(u8 **p)
{
    if (*p)
        nk2(NK_MEM_FREE, (u32)*p, 0);
    *p = 0;
}
static int alloc(void)
{
    if (!vram)
        vram = seiten(5 * PL);
    return vram != 0;
}

static void window(u8 to)
{
    if (to == shows)
        return;
    shows = to;
    nk4(NK_VCPU, NKVC_MAP, WIN, to == 6 ? 1 : to ? (u32)vram + (to - 1U) * PL : 2, 16);
}

static u8 turn;

/* Geht das Umschalten der Ebene ohne die Box? Spiele wie DOOM tun es fuer jede
 * Spalte des Bildes; der Kernel schaltet dann selbst um, vga_sync holt es nach */
static void banks(void)
{
    unsigned i, n = 0;
    if (trust >= 16 && vram && shows && vga_gfx() && !cga() && !chain4() && vr.seq[4] & 4 &&
        !(vr.gc[5] & 0x1B) && !(vr.gc[3] & 0x1F) && vr.gc[8] == 0xFF && !(vr.gc[1] & 15))
        for (i = 0; i < (rx[0] == 2 ? 8 : 4); i++, n++) {
            struct nk_bank *b = &cpu->bank[i];
            b->port = i < 4 ? 0x3C4 : 0x3C5;
            b->size = i < 4 ? 2 : 1;
            b->val = i < 4 ? 0x100UL << i | 2 : 1UL << (i - 4);
            b->from = (u32)vram + (i & 3) * PL;
        }
    cpu->bank_at = WIN;
    cpu->bank_pages = 16;
    cpu->bank_left = 64;
    cpu->bank_n = n;
}
void vga_sync(void)
{
    unsigned i = cpu->bank_hit - 1;
    cpu->bank_hit = 0;
    if (i < 4)
        rx[0] = 2;
    vr.seq[2] = (u8)(1 << (i & 3));
    shows = (u8)((i & 3) + 1);
    if (!cpu->bank_left)
        turn = 63;                      /* remap prueft wieder einmal */
}

/* Nach jeder Aenderung an Sequenzer und Grafikregistern */
static void remap(void)
{
    static const u8 one[16] = { 0, 1, 2, 0, 3, 0, 0, 0, 4 };
    u8 p = one[vr.seq[2] & 15];
    if (!vram || cga() || !vga_gfx())
        window(6);
    else if (chain4())
        window((vr.seq[2] & 15) == 15 && !vr.gc[3] && vr.gc[8] == 0xFF && !(vr.gc[5] & 0x0B) ? 5 : 0);
    else if (!p || !(vr.seq[4] & 4) || vr.gc[5] & 0x1B || vr.gc[3] & 0x1F || vr.gc[8] != 0xFF ||
             vr.gc[1] & 1 << (p - 1))
        window(0);
    /* Gelesen wird die Ebene in gc[4]. Ist es eine andere, darf niemand lesen: das zeigt
     * der erste Zugriff. War er oft genug ein Schreiben, wird nur noch selten geprueft */
    else if ((vr.gc[4] & 3) == p - 1 || (trust >= 16 && ++turn & 63))
        window(p);
    else
        window(0);
    banks();
}

/* Der Zugriff, der anhielt, ist nachgebildet */
void vga_seen(int wrote)
{
    static const u8 one[16] = { 0, 1, 2, 0, 3, 0, 0, 0, 4 };
    u8 p = one[vr.seq[2] & 15];
    if (!vram || !vga_gfx() || cga() || chain4() || !p || !(vr.seq[4] & 4) || vr.gc[5] & 0x1B ||
        vr.gc[3] & 0x1F || vr.gc[8] != 0xFF || vr.gc[1] & 1 << (p - 1))
        return;
    if (!wrote)
        trust = 0;
    else {
        if (trust < 16)
            trust++;
        window(p);
        banks();
    }
}

/* 13h legt vier Punkte hintereinander, die Ebenen je einen: Wechsel mit Inhalt */
static void reorder(int to_lin)
{
    u32 a, i;
    if (!vram)
        return;
    for (a = 0; a < PL; a += 4)
        for (i = 0; i < 4; i++)
            if (to_lin) {
                if (lin[a + i] != vram[i * PL + a])
                    lin[a + i] = vram[i * PL + a];
            } else if (vram[i * PL + a] != lin[a + i])
                vram[i * PL + a] = lin[a + i];
}

/* --- Zugriffe, wie sie die Karte rechnet; o = Stelle ab A0000h ----------- */

u8 vga_rd(u32 o)
{
    unsigned i, p = vr.gc[4] & 3;
    u8 m;
    o &= 0xFFFF;
    if (!vram)
        return 0xFF;
    if (chain4())
        return lin[o];
    if (!(vr.seq[4] & 4)) {             /* gerade und ungerade Adressen */
        p = (p & 2) | (o & 1);
        o &= ~1UL;
    }
    for (i = 0; i < 4; i++)
        latch[i] = vram[i * PL + o];
    if (!(vr.gc[5] & 8))
        return latch[p];
    for (i = 0, m = 0xFF; i < 4; i++)
        if (vr.gc[7] >> i & 1)
            m &= (u8)(latch[i] ^ (vr.gc[2] >> i & 1 ? 0 : 0xFF));
    return m;
}

/* Byte v -> was in Ebene i kommt */
static u8 mixed(unsigned i, u8 v, u8 r)
{
    u8 x, l = latch[i], m = vr.gc[8];
    switch (vr.gc[5] & 3) {
    case 1:  return l;
    case 2:  x = v >> i & 1 ? 0xFF : 0; break;
    case 3:  m &= r; x = vr.gc[0] >> i & 1 ? 0xFF : 0; break;
    default: x = vr.gc[1] >> i & 1 ? (vr.gc[0] >> i & 1 ? 0xFF : 0) : r;
    }
    switch (vr.gc[3] >> 3 & 3) {
    case 1: x &= l; break;
    case 2: x |= l; break;
    case 3: x ^= l; break;
    }
    return (u8)((x & m) | (l & ~m));
}

void vga_wr(u32 o, u8 v)
{
    unsigned i, m = vr.seq[2] & 15, k = vr.gc[3] & 7;
    u8 r = (u8)(v >> k | v << (8 - k));
    o &= 0xFFFF;
    if (!vram)
        return;
    if (chain4()) {
        if (m >> (o & 3) & 1)
            lin[o] = v;
        return;
    }
    if (!(vr.seq[4] & 4)) {
        m &= o & 1 ? 10 : 5;
        o &= ~1UL;
    }
    for (i = 0; i < 4; i++)
        if (m >> i & 1)
            vram[i * PL + o] = mixed(i, v, r);
}

/* n gleiche Bytes ab o aufwaerts; 0 = geht nur einzeln */
int vga_fill(u32 o, u8 v, u32 n)
{
    unsigned i;
    if (!vram || o + n > PL || chain4() || !(vr.seq[4] & 4) || vr.gc[8] != 0xFF ||
        vr.gc[3] & 0x18 || (vr.gc[5] & 3) == 1 || (vr.gc[5] & 3) == 3)
        return 0;
    for (i = 0; i < 4; i++)
        if (vr.seq[2] >> i & 1)
            memset(vram + i * PL + o, mixed(i, v, (u8)(v >> (vr.gc[3] & 7) | v << (8 - (vr.gc[3] & 7)))), n);
    return 1;
}
/* n Bytes innerhalb der Karte aufwaerts, ueber die Zwischenspeicher (Schreibart 1) */
/* n Bytes aus dem Speicher des Programms, wenn die Karte nichts umrechnet */
int vga_put_n(u32 o, const u8 *s, u32 n)
{
    unsigned i;
    if (!vram || o + n > PL || chain4() || !(vr.seq[4] & 4) || vr.gc[8] != 0xFF ||
        vr.gc[3] & 0x1F || vr.gc[5] & 3 || vr.gc[1] & vr.seq[2] & 15)
        return 0;
    for (i = 0; i < 4; i++)
        if (vr.seq[2] >> i & 1)
            memcpy(vram + i * PL + o, s, n);
    return 1;
}
int vga_get_n(u32 o, u8 *d, u32 n)
{
    unsigned i;
    if (!vram || !n || o + n > PL || chain4() || !(vr.seq[4] & 4) || vr.gc[5] & 8)
        return 0;
    memcpy(d, vram + (vr.gc[4] & 3) * PL + o, n);
    for (i = 0; i < 4; i++)
        latch[i] = vram[i * PL + o + n - 1];
    return 1;
}
int vga_blt(u32 d, u32 s, u32 n)
{
    unsigned i;
    u32 k;
    if (!vram || !n || d + n > PL || s + n > PL || chain4() || !(vr.seq[4] & 4) || (vr.gc[5] & 3) != 1)
        return 0;
    for (i = 0; i < 4; i++) {
        u8 *b = vram + i * PL;
        latch[i] = b[s + n - 1];
        if (!(vr.seq[2] >> i & 1))
            continue;
        if (d <= s || d >= s + n)
            memcpy(b + d, b + s, n);
        else
            for (k = 0; k < n; k++)     /* ueberlappt: wie die CPU von vorn */
                b[d + k] = b[s + k];
    }
    return 1;
}

/* --- Register ----------------------------------------------------------- */

u8 vga_r(unsigned p)
{
    switch (p) {
    case 0x3C0: return aidx | scr_on;
    case 0x3C1: return (aidx & 31) < 21 ? vr.attr[aidx & 31] : 0;
    case 0x3C2: return 0x10;
    case 0x3C4: return rx[0];
    case 0x3C5: return (rx[0] & 7) < 5 ? vr.seq[rx[0] & 7] : 0;
    case 0x3C6: return 0xFF;
    case 0x3C7: return 0;
    case 0x3C8: return dw;
    case 0x3C9: {
        u8 v = vr.pal[dr * 3 + dc];
        if (++dc == 3)
            dc = 0, dr++;
        return v;
    }
    case 0x3CA: return 0;
    case 0x3CC: return vr.misc;
    case 0x3CE: return rx[1];
    case 0x3CF: return (rx[1] & 15) < 9 ? vr.gc[rx[1] & 15] : 0;
    case 0x3B4:
    case 0x3D4: return rx[2];
    case 0x3B5:
    case 0x3D5: return rx[2] == 14 ? crt_cur >> 8 : rx[2] == 15 ? (u8)crt_cur : rx[2] < 25 ? vr.crtc[rx[2]] : 0;
    case 0x3BA:
    case 0x3DA: {
        u32 v = (vr.misc & 0xC0) == 0xC0 ? 16683 : 14268;       /* 60 oder 70 Hz */
        u32 l = box_us() % v;
        aff = 0;
        return l > (v == 16683 ? 15254 : 12711) ? (l > (v == 16683 ? 15572 : 13093) ? 9 : 1) : l % 32 > 25;
    }
    }
    return 0xFF;
}

void vga_w(unsigned p, u8 v)
{
    u8 b;
    switch (p) {
    case 0x3C0:
        if ((aff ^= 1)) {
            aidx = v & 31;
            scr_on = v & 0x20;
        } else if (aidx < 21)
            vr.attr[aidx] = v;
        break;
    case 0x3C2: vr.misc = v; break;
    case 0x3C4:
        b = rx[0];
        rx[0] = v;
        if (trust >= 16 && (b == 2) != (v == 2))
            banks();
        break;
    case 0x3C5:
        if ((rx[0] & 7) > 4)
            break;
        b = vr.seq[rx[0] & 7];
        vr.seq[rx[0] & 7] = v;
        if ((rx[0] & 7) == 4 && (b ^ v) & 8 && vga_gfx())
            reorder(v & 8);
        if ((rx[0] & 6) && b != v)
            remap();
        break;
    case 0x3C7: dr = v; dc = 0; break;
    case 0x3C8: dw = v; dc = 0; break;
    case 0x3C9:
        vr.pal[dw * 3 + dc] = v & 63;
        if (++dc == 3)
            dc = 0, dw++;
        break;
    case 0x3CE: rx[1] = v; break;
    case 0x3CF:
        if ((rx[1] & 15) > 8)
            break;
        b = vr.gc[rx[1] & 15];
        vr.gc[rx[1] & 15] = v;
        if (b != v)
            remap();
        break;
    case 0x3B4:
    case 0x3D4: rx[2] = v; break;
    case 0x3B5:
    case 0x3D5:
        if (rx[2] == 14)
            crt_cur = (u16)((crt_cur & 0xFF) | v << 8);
        else if (rx[2] == 15)
            crt_cur = (u16)((crt_cur & 0xFF00) | v);
        else if (rx[2] < 25 && (rx[2] > 7 || !(vr.crtc[0x11] & 0x80)))
            vr.crtc[rx[2]] = v;
        break;
    }
}

/* --- Modi --------------------------------------------------------------- */

/* misc, seq 0-4, crtc 0-24, gc 0-8 (IBM VGA); die Attribute stehen darunter */
static const struct { u8 mode, at, r[40]; } tab[] = {
    { 0x03, 0, { 0x67, 3, 0, 3, 0, 2,
      0x5F, 0x4F, 0x50, 0x82, 0x55, 0x81, 0xBF, 0x1F, 0, 0x4F, 0x0D, 0x0E, 0, 0, 0, 0,
      0x9C, 0x8E, 0x8F, 0x28, 0x1F, 0x96, 0xB9, 0xA3, 0xFF, 0, 0, 0, 0, 0, 0x10, 0x0E, 0, 0xFF } },
    { 0x04, 1, { 0x63, 3, 9, 3, 0, 2,
      0x2D, 0x27, 0x28, 0x90, 0x2B, 0x80, 0xBF, 0x1F, 0, 0xC1, 0, 0, 0, 0, 0, 0,
      0x9C, 0x8E, 0x8F, 0x14, 0, 0x96, 0xB9, 0xA2, 0xFF, 0, 0, 0, 0, 0, 0x30, 0x0F, 0, 0xFF } },
    { 0x06, 2, { 0x63, 3, 1, 1, 0, 6,
      0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0, 0xC1, 0, 0, 0, 0, 0, 0,
      0x9C, 0x8E, 0x8F, 0x28, 0, 0x96, 0xB9, 0xC2, 0xFF, 0, 0, 0, 0, 0, 0, 0x0D, 0, 0xFF } },
    { 0x0D, 3, { 0x63, 3, 9, 15, 0, 6,
      0x2D, 0x27, 0x28, 0x90, 0x2B, 0x80, 0xBF, 0x1F, 0, 0xC0, 0, 0, 0, 0, 0, 0,
      0x9C, 0x8E, 0x8F, 0x14, 0, 0x96, 0xB9, 0xE3, 0xFF, 0, 0, 0, 0, 0, 0, 5, 15, 0xFF } },
    { 0x0E, 3, { 0x63, 3, 1, 15, 0, 6,
      0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0, 0xC0, 0, 0, 0, 0, 0, 0,
      0x9C, 0x8E, 0x8F, 0x28, 0, 0x96, 0xB9, 0xE3, 0xFF, 0, 0, 0, 0, 0, 0, 5, 15, 0xFF } },
    { 0x10, 0, { 0xA3, 3, 1, 15, 0, 6,
      0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0, 0x40, 0, 0, 0, 0, 0, 0,
      0x83, 0x85, 0x5D, 0x28, 0x0F, 0x63, 0xBA, 0xE3, 0xFF, 0, 0, 0, 0, 0, 0, 5, 15, 0xFF } },
    { 0x11, 4, { 0xE3, 3, 1, 15, 0, 6,
      0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0B, 0x3E, 0, 0x40, 0, 0, 0, 0, 0, 0,
      0xEA, 0x8C, 0xDF, 0x28, 0, 0xE7, 0x04, 0xC3, 0xFF, 0, 0, 0, 0, 0, 0, 5, 1, 0xFF } },
    { 0x12, 0, { 0xE3, 3, 1, 15, 0, 6,
      0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0B, 0x3E, 0, 0x40, 0, 0, 0, 0, 0, 0,
      0xEA, 0x8C, 0xDF, 0x28, 0, 0xE7, 0x04, 0xE3, 0xFF, 0, 0, 0, 0, 0, 0, 5, 15, 0xFF } },
    { 0x13, 5, { 0x63, 3, 1, 15, 0, 14,
      0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0, 0x41, 0, 0, 0, 0, 0, 0,
      0x9C, 0x8E, 0x8F, 0x28, 0x40, 0x96, 0xB9, 0xA3, 0xFF, 0, 0, 0, 0, 0, 0x40, 5, 15, 0xFF } },
};
static const u8 atr[6][16] = {
    { 0, 1, 2, 3, 4, 5, 0x14, 7, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F },
    { 0, 0x13, 0x15, 0x17, 2, 4, 6, 7, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17 },
    { 0, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17 },
    { 0, 1, 2, 3, 4, 5, 6, 7, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17 },
    { 0, 0x3F, 0, 0x3F, 0, 0x3F, 0, 0x3F, 0, 0x3F, 0, 0x3F, 0, 0x3F, 0, 0x3F },
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 },
};

static void pal3(unsigned i, unsigned r, unsigned g, unsigned b)
{
    vr.pal[i * 3] = (u8)r;
    vr.pal[i * 3 + 1] = (u8)g;
    vr.pal[i * 3 + 2] = (u8)b;
}

/* Farben wie das BIOS: 13h, die Modi mit 200 Zeilen, die uebrigen (rgbRGB) */
void vga_palette(unsigned mode)
{
    static const u8 grey[16] = { 0, 5, 8, 11, 14, 17, 20, 24, 28, 32, 36, 40, 45, 50, 56, 63 };
    static const u8 step[9][5] = {
        { 0, 16, 31, 47, 63 }, { 31, 39, 47, 55, 63 }, { 45, 49, 54, 58, 63 },
        { 0, 7, 14, 21, 28 }, { 14, 17, 21, 24, 28 }, { 20, 22, 24, 26, 28 },
        { 0, 4, 8, 12, 16 }, { 8, 10, 12, 14, 16 }, { 11, 12, 13, 15, 16 } };
    unsigned i, k, c, d, v[3];
    memset(vr.pal, 0, sizeof vr.pal);
    if (mode != 0x13 && (mode == 3 || mode >= 0x0F)) {
        for (i = 0; i < 64; i++)
            pal3(i, (i >> 2 & 1) * 42 + (i >> 5 & 1) * 21, (i >> 1 & 1) * 42 + (i >> 4 & 1) * 21,
                 (i & 1) * 42 + (i >> 3 & 1) * 21);
        return;
    }
    for (i = 0; i < 64; i++) {
        k = mode == 0x13 ? i >> 3 & 1 : i >> 4 & 1;
        pal3(i, (i >> 2 & 1) * 42 + k * 21, (i >> 1 & 1) * ((i & 7) == 6 && !k ? 21 : 42) + k * 21,
             (i & 1) * 42 + k * 21);
    }
    if (mode != 0x13)
        return;
    for (i = 0; i < 16; i++)
        pal3(16 + i, grey[i], grey[i], grey[i]);
    for (k = 0, i = 32; k < 9; k++)
        for (c = 0; c < 24; c++, i++) {     /* Blau, Rot, Gruen und zurueck, je vier Schritte */
            static const u8 up[6] = { 0, 2, 1, 0, 2, 1 };      /* welche Farbe sich aendert */
            d = c / 4;
            v[0] = d >= 1 && d <= 2 ? step[k][4] : step[k][0];
            v[1] = d >= 3 && d <= 4 ? step[k][4] : step[k][0];
            v[2] = d == 0 || d == 5 ? step[k][4] : step[k][0];
            v[up[d]] = d & 1 ? step[k][4 - (c & 3)] : step[k][c & 3];
            pal3(i, v[0], v[1], v[2]);
        }
    for (; i < 256; i++)
        pal3(i, 0, 0, 0);
}

/* Modus m einstellen; 0 = den gibt es nicht */
int vga_mode(unsigned m, int clear)
{
    unsigned i, k = m == 5 ? 4 : m == 0x0F ? 0x10 : m == 7 || m < 3 ? 3 : m;
    for (i = 0; tab[i].mode != k; i++)
        if (i + 1 == sizeof tab / sizeof *tab)
            return 0;
    if (k != 3 && !alloc())
        return 0;
    window(6);
    memcpy(&vr, tab[i].r, sizeof tab[i].r);
    memcpy(vr.attr, atr[tab[i].at], 16);
    vr.attr[16] = k == 3 ? 0x0C : k == 0x13 ? 0x41 : 1;
    vr.attr[17] = 0;
    vr.attr[18] = k == 4 ? 3 : k == 6 ? 1 : 15;
    vr.attr[19] = k == 3 ? 8 : 0;
    vr.attr[20] = 0;
    vga_palette(k);
    if (clear && k != 3) {              /* frische Seiten sind leer */
        window(6);
        drop(&vram);
        if (!alloc())
            return 0;
        if (k == 4 || k == 6)
            memset(mp(0xB800, 0), 0, 0x4000);
    } else if (k == 3) {
        drop(&vram);
        drop(&old);
    }
    trust = 0;
    fresh = 1;
    mou_x = -1;
    remap();
    return 1;
}

/* --- Auf den Schirm ----------------------------------------------------- */

static int differ(const u8 *a, const u8 *b, unsigned n)
{
    const u32 *x = (const u32 *)(const void *)a, *y = (const u32 *)(const void *)b;
    for (; n >= 16; n -= 16, x += 4, y += 4)
        if ((x[0] ^ y[0]) | (x[1] ^ y[1]) | (x[2] ^ y[2]) | (x[3] ^ y[3]))
            return 1;
    for (; n; n -= 4)
        if (*x++ != *y++)
            return 1;
    return 0;
}

/* Lage des Bildes, aus den Registern */
static struct { u32 w, h, rep, n, pitch, start, split; u8 kind; } g;
enum { PLANES, CHAIN, CGA };

static void geometry(void)
{
    u32 v = vr.crtc[0x12] | (vr.crtc[7] & 2) << 7 | (vr.crtc[7] & 0x40) << 3;
    u32 wide = (vr.crtc[1] + 1U) * 8;
    g.kind = cga() ? CGA : chain4() ? CHAIN : PLANES;
    g.rep = ((vr.crtc[9] & 31) + 1U) << (vr.crtc[9] >> 7);
    if (g.kind == CGA)                  /* zwei Zeilen je Zeile, Bit 13 der Adresse */
        g.rep = vr.crtc[9] & 0x80 ? 2 : 1;
    g.h = (v + 1) / g.rep;
    if (g.h > 600)
        g.h = 600;
    g.w = vr.gc[5] & 0x40 ? wide / 2 : wide;
    if (g.w > 800)
        g.w = 800;
    if (g.kind == CHAIN && g.h > 480)
        g.h = 480;
    g.pitch = vr.crtc[0x13] * 2U;
    g.start = vr.crtc[0x0C] << 8 | vr.crtc[0x0D];
    g.n = g.w / (vr.gc[5] & 0x40 ? 4 : 8);
    if (g.kind == CHAIN) {
        g.pitch *= 4;
        g.start *= 4;
        g.n = g.w;
    } else if (g.kind == CGA) {
        g.pitch = 80;
        g.start = (g.start * 2) & 0x1FFF;
        g.n = 80;
    }
    g.n = (g.n + 3) & ~3UL;
    v = vr.crtc[0x18] | (vr.crtc[7] & 0x10) << 4 | (vr.crtc[9] & 0x40) << 3;
    g.split = v / g.rep;
}

static u32 row(u32 y)                   /* Stelle der Zeile y */
{
    if (g.kind == CGA)
        return ((g.start + (y >> 1) * 80) & 0x1FFF) + (y & 1) * 0x2000;
    if (y > g.split)
        return ((y - g.split - 1) * g.pitch) & 0xFFFF;
    return (g.start + y * g.pitch) & 0xFFFF;
}

/* Zeiger der Maus: 16 x 16, erst UND, dann XOR */
s16 mou_x = -1, mou_y;                  /* Punkte, -1 = keiner */
u16 mou_and[16], mou_xor[16];
s16 mou_hx, mou_hy;

/* Quelle fuer Zeile y, Ebene p (13h, CGA: 0), n Bytes ab a; mit Mauszeiger eine Kopie */
static const u8 *source(u32 y, u32 a, unsigned p)
{
    static u8 t[800 + 8];
    const u8 *s = g.kind == CGA ? mp(0xB800, a) : g.kind == CHAIN ? lin + a : vram + p * PL + a;
    int dy = (int)y - (mou_y - mou_hy), x, i;
    u32 n = g.n;
    if (mou_x < 0 || dy < 0 || dy > 15)
        return s;
    if (a + n > PL)
        return s;
    memcpy(t, s, n);
    for (i = 0; i < 16; i++) {
        int k = mou_and[dy] >> (15 - i) & 1, o = mou_xor[dy] >> (15 - i) & 1;
        x = mou_x - mou_hx + i;
        if (x < 0 || x >= (int)g.w)
            continue;
        if (g.kind == CHAIN)
            t[x] = (u8)((k ? t[x] : 0) ^ (o ? 15 : 0));
        else if (g.kind == CGA && !(vr.gc[5] & 0x20)) {
            u8 b = (u8)(0x80 >> (x & 7));
            t[x >> 3] = (u8)((k ? t[x >> 3] : t[x >> 3] & ~b) ^ (o ? b : 0));
        } else if (g.kind == CGA) {
            u8 b = (u8)(0xC0 >> (x & 3) * 2);
            t[x >> 2] = (u8)((k ? t[x >> 2] : t[x >> 2] & ~b) ^ (o ? b : 0));
        } else if (vr.gc[5] & 0x40) {
            if ((x & 3) == (int)p)
                t[x >> 2] = (u8)((k ? t[x >> 2] : 0) ^ (o ? 15 : 0));
        } else {
            u8 b = (u8)(0x80 >> (x & 7));
            t[x >> 3] = (u8)((k ? t[x >> 3] : t[x >> 3] & ~b) ^ (o ? b : 0));
        }
    }
    return t;
}

/* Eine Zeile ab s (die Ebenen je PL dahinter) als Punkte, Farbnummern der Palette */
static void pixels(const u8 *s, u8 *d)
{
    u32 x, i;
    u8 c[16], pan = vr.attr[19] & 7;
    for (i = 0; i < 16; i++)
        c[i] = (u8)(vr.attr[16] & 0x80 ? (vr.attr[i] & 15) | (vr.attr[20] & 15) << 4
                                       : (vr.attr[i] & 63) | (vr.attr[20] & 12) << 4);
    if (g.kind == CHAIN)
        memcpy(d, s, g.w);
    else if (g.kind == CGA && vr.gc[5] & 0x20)
        for (x = 0; x < g.w; x++)
            d[x] = c[s[x >> 2] >> (6 - (x & 3) * 2) & 3];
    else if (g.kind == CGA)
        for (x = 0; x < g.w; x++)
            d[x] = c[s[x >> 3] >> (7 - (x & 7)) & 1];
    else if (vr.gc[5] & 0x40)
        for (x = 0; x < g.w; x++)
            d[x] = s[(x & 3) * PL + (x >> 2)];
    else {
        u8 en = vr.attr[18] & 15;
        for (x = 0; x < g.w; x += 8, s++) {
            u32 b0 = s[0], b1 = s[PL], b2 = s[2 * PL], b3 = s[3 * PL];
            for (i = 0; i < 8; i++)
                d[x + i] = c[((b0 >> (7 - i) & 1) | (b1 >> (7 - i) & 1) << 1 |
                              (b2 >> (7 - i) & 1) << 2 | (b3 >> (7 - i) & 1) << 3) & en];
        }
        if (pan && g.w > pan)
            memcpy(d, d + pan, g.w - pan);
    }
}

#define NRUN    64
static struct nk_vgarun run[NRUN];
static u32 nrun;
static struct nk_picture im;
static struct nk_vga sent;

static int32_t push(u32 kind)
{
    im.kind = kind;
    im.run = run;
    im.nrun = nrun;
    im.vga = &vr;
    nrun = 0;
    return nk2(NK_CON_IMAGE, con, &im);
}

/* Was sich geaendert hat, auf den Schirm; -1 = er zeigt gerade etwas anderes */
int vga_show(int all)
{
    static int32_t was;
    static u32 pal[256];
    static u8 *px;
    int32_t now;
    u32 y, i, np, from = 0, cnt = 0;
    int recol;

    if (!vram)
        return -1;
    now = push(0);
    if (now <= 0)
        return was = 0, -1;
    np = g.kind;
    geometry();
    if (now != was || fresh || np != g.kind)
        all = 1;
    if (all) {                          /* der Schirm ist gleich leer */
        drop(&old);
        old = seiten(OLD);
        if (!old)
            return -1;
        fresh = 0;
    }
    was = now;
    recol = all || memcmp(&vr.pal, &sent.pal, sizeof vr.pal) || memcmp(vr.attr, sent.attr, sizeof vr.attr);
    if (memcmp(vr.seq, sent.seq, sizeof vr.seq + sizeof vr.crtc) && (now & 15) == NKCI_PIXELS)
        recol = 1;
    np = g.kind == PLANES ? 4 : 1;
    if (all && (now & 15) == NKCI_VGA) {        /* dunkel, bis das Bild da ist */
        u8 s1 = vr.seq[1];
        vr.seq[1] |= 0x20;
        push(NKCI_NEW);
        vr.seq[1] = s1;
    }
    if ((now & 15) == NKCI_PIXELS) {
        if (recol) {
            for (i = 0; i < 256; i++) {
                const u8 *p = &vr.pal[i * 3];
                pal[i] = (u32)(p[0] << 2 | p[0] >> 4) << 16 | (u32)(p[1] << 2 | p[1] >> 4) << 8 |
                         (u32)(p[2] << 2 | p[2] >> 4);
            }
        }
        if (!px) {
            px = seiten(800 * 16);
            if (!px)
                return -1;
        }
        im.colour = pal;
        im.width = g.w;
        im.height = g.h;
        im.pitch = 800;
        im.bits = px;
    }
    for (y = 0; y < g.h; y++) {
        u32 a = row(y), n = g.n, diff = 0, at = a + (g.kind == CHAIN ? 4 * PL : 0);
        if (a + n > PL)
            n = PL - a;
        if ((now & 15) == NKCI_PIXELS)
            at = y * g.n;
        for (i = 0; i < np; i++) {
            const u8 *s = source(y, a, i);
            u8 *o = old + i * PL + at;
            if (!differ(s, o, n))
                continue;
            memcpy(o, s, n);
            diff = 1;
            if ((now & 15) == NKCI_VGA) {
                struct nk_vgarun *r = nrun >= np ? &run[nrun - np] : 0;
                u8 how = (u8)(g.kind == CGA ? NKCI_B800 : g.kind == CHAIN ? NKCI_CHAIN : i);
                if (r && r->how == how && r->off + r->len == a && r->len + n < 0x4000) {
                    r->len = (u16)(r->len + n);
                    continue;
                }
                if (nrun == NRUN)
                    push(NKCI_RUNS);
                run[nrun].src = o;
                run[nrun].off = (u16)a;
                run[nrun].len = (u16)n;
                run[nrun++].how = how;
            }
        }
        if ((now & 15) != NKCI_PIXELS)
            continue;
        if (diff || recol) {
            if (!cnt)
                from = y;
            pixels(old + at, px + cnt * 800);
            cnt++;
        }
        if (cnt && (cnt == 16 || !(diff || recol) || y + 1 == g.h)) {
            im.first = from;
            im.lines = cnt;
            push(NKCI_PIXELS);
            cnt = 0;
        }
    }
    if ((now & 15) == NKCI_VGA && (nrun || all || memcmp(&vr, &sent, sizeof vr))) {
        u8 s1 = vr.seq[1];
        vr.seq[1] = (u8)(s1 | (scr_on ? 0 : 0x20));
        push(NKCI_VGA);
        vr.seq[1] = s1;
    }
    memcpy(&sent, &vr, sizeof vr);
    return 0;
}

void vga_end(void) { nk2(NK_CON_IMAGE, con, 0); }

/* --- fuer das BIOS (bios10.c) ------------------------------------------- */

u32 vga_at;                             /* Anfang der Seite */

void vga_attr(unsigned i, u8 v)
{
    if (i < 21)
        vr.attr[i] = v;
}
u8 vga_attr_get(unsigned i) { return i < 21 ? vr.attr[i] : 0; }
void vga_dac(unsigned i, u8 *c, int set)
{
    unsigned k;
    for (k = 0; k < 3; k++)
        if (set)
            vr.pal[i * 3 + k] = c[k] & 63;
        else
            c[k] = vr.pal[i * 3 + k];
}

/* Ein Punkt; x, y muessen passen */
static u8 *cga_at(unsigned x, unsigned y, unsigned two)
{
    return mp(0xB800, (y >> 1) * 80 + (y & 1) * 0x2000 + (x >> (two ? 2 : 3)));
}
void vga_put(unsigned x, unsigned y, unsigned c, int xorit)
{
    unsigned m = M8(BDA, 0x49), i;
    u32 a;
    if (!vram)
        return;
    if (m == 4 || m == 5) {
        u8 *b = cga_at(x, y, 1), s = (u8)(6 - (x & 3) * 2);
        *b = (u8)(xorit ? *b ^ (c & 3) << s : (*b & ~(3 << s)) | (c & 3) << s);
    } else if (m == 6) {
        u8 *b = cga_at(x, y, 0), s = (u8)(7 - (x & 7));
        *b = (u8)(xorit ? *b ^ (c & 1) << s : (*b & ~(1 << s)) | (c & 1) << s);
    } else if (m == 0x13) {
        a = (y * 320 + x) & 0xFFFF;
        if (chain4())
            lin[a] = (u8)(xorit ? lin[a] ^ c : c);
    } else {
        a = (vga_at + y * M16(BDA, 0x4A) + (x >> 3)) & 0xFFFF;
        for (i = 0; i < 4; i++) {
            u8 *b = vram + i * PL + a, s = (u8)(7 - (x & 7));
            *b = (u8)(xorit ? *b ^ (c >> i & 1) << s : (*b & ~(1 << s)) | (c >> i & 1) << s);
        }
    }
}
unsigned vga_get(unsigned x, unsigned y)
{
    unsigned m = M8(BDA, 0x49), i, c = 0;
    u32 a;
    if (!vram)
        return 0;
    if (m == 4 || m == 5)
        return *cga_at(x, y, 1) >> (6 - (x & 3) * 2) & 3;
    if (m == 6)
        return *cga_at(x, y, 0) >> (7 - (x & 7)) & 1;
    if (m == 0x13)
        return lin[(y * 320 + x) & 0xFFFF];
    a = (vga_at + y * M16(BDA, 0x4A) + (x >> 3)) & 0xFFFF;
    for (i = 0; i < 4; i++)
        c |= (vram[i * PL + a] >> (7 - (x & 7)) & 1U) << i;
    return c;
}
/* Acht Punkte in Zeichenspalte c */
void vga_line8(unsigned c, unsigned y, unsigned bits, unsigned fg, unsigned bg, int xorit)
{
    unsigned m = M8(BDA, 0x49), i;
    if (!vram)
        return;
    if (m == 0x13 || m == 4 || m == 5)
        for (i = 0; i < 8; i++)
            vga_put(c * 8 + i, y, bits >> (7 - i) & 1 ? fg : xorit ? 0 : bg, xorit);
    else if (m == 6) {
        u8 *b = cga_at(c * 8, y, 0), v = (u8)((fg & 1 ? bits : 0) | (bg & 1 && !xorit ? ~bits : 0));
        *b = (u8)(xorit ? *b ^ v : v);
    } else
        for (i = 0; i < 4; i++) {
            u8 *b = vram + i * PL + ((vga_at + y * M16(BDA, 0x4A) + c) & 0xFFFF);
            u8 v = (u8)((fg >> i & 1 ? bits : 0) | (bg >> i & 1 && !xorit ? ~bits : 0));
            *b = (u8)(xorit ? *b ^ v : v);
        }
}
/* Eine Punktzeile, n Zeichen ab Spalte x, von Zeile s nach d */
void vga_move(unsigned x, unsigned d, unsigned s, unsigned n)
{
    unsigned m = M8(BDA, 0x49), i, w = M16(BDA, 0x4A);
    if (!vram)
        return;
    if (m == 4 || m == 5)
        memcpy(cga_at(x * 8, d, 1), cga_at(x * 8, s, 1), n * 2);
    else if (m == 6)
        memcpy(cga_at(x * 8, d, 0), cga_at(x * 8, s, 0), n);
    else if (m == 0x13)
        memcpy(lin + d * 320 + x * 8, lin + s * 320 + x * 8, n * 8);
    else
        for (i = 0; i < 4; i++) {
            u8 *b = vram + i * PL + vga_at + x;
            memcpy(b + d * w, b + s * w, n);
        }
}
