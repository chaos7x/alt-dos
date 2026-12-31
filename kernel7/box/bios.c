/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: das BIOS (Bildschirm, Tastatur, Uhr, Ausstattung)
 *
 * Verhalten wie kernel/v86.c der 6.x, dort steht auch, welches Programm was
 * braucht. Die Vektoren zeigen auf F000:n*4, dort steht ARPL n; IRET: der
 * Prozessor haelt daran an und box/main.c ruft bios_int. */
#include "box.h"

#define VSEG    0xB800
#define COLS    80
#define ROWS    25

enum { DPT = 0x800, CFG = 0x890, FUNC = 0x880 };

u8 svc_cf, svc_zf, scr_soon;
static unsigned crow, ccol;
static u8 vhide, noblink;
static u16 seen[ROWS * COLS];           /* zuletzt gezeigt */
static u32 cur_seen = ~0U;

/* --- Bild an die Konsole ------------------------------------------------ */

void scr_update(int all)
{
    const u16 *v = (const u16 *)(void *)mp(VSEG, 0);
    unsigned r, a = ROWS, b = 0;
    u32 c;

    static u16 z[COLS];
    if (gfx_on()) {
        static u32 t0, cost;            /* hoechstens ein Viertel der Zeit fuers Bild */
        u32 t = box_us();
        if (!all && t - t0 < cost * 4)
            return;
        vga_show(all);
        t0 = box_us();
        cost = t0 - t;
        t0 = t;
        return;
    }
    scr_soon = 0;
    for (r = 0; r < ROWS; r++) {
        if (mou_cell >= 0 && (unsigned)mou_cell / COLS == r) {      /* der Mauszeiger */
            memcpy(z, v + r * COLS, sizeof z);
            z[(unsigned)mou_cell % COLS] ^= 0x7700;
            if (all || memcmp(seen + r * COLS, z, sizeof z)) {
                memcpy(seen + r * COLS, z, sizeof z);
                if (a == ROWS)
                    a = r;
                b = r + 1;
            }
            continue;
        }
        if (all || memcmp(seen + r * COLS, v + r * COLS, COLS * 2)) {
            memcpy(seen + r * COLS, v + r * COLS, COLS * 2);
            if (a == ROWS)
                a = r;
            b = r + 1;
        }
    }
    if (a < b)
        nk4(NK_CON_DRAW, con, seen + a * COLS, (b - a) * COLS, a * COLS);
    c = crt_cur | (u32)(vhide || vr.crtc[10] & 0x20 || crt_cur >= ROWS * COLS) << 16;
    if (c != cur_seen || all) {
        struct nk_coninfo i;
        cur_seen = c;
        memset(&i, 0, sizeof i);
        i.row = c >> 16 ? 0 : c / COLS;
        i.col = c >> 16 ? 0 : c % COLS;
        i.flags = c >> 16 ? NKC_HIDDEN : 0;
        nk3(NK_CON_SET, con, &i, NKC_SET_CURSOR);
    }
}

static u8 again;                        /* das Bild kam schon aus der Sitzung */

/* Nach einem Programm fuer AT-DOS: sein Bild ist jetzt unseres */
void scr_enter(void)
{
    struct nk_coninfo i;
    unsigned n = COLS * ROWS, k;
    memset(&i, 0, sizeof i);
    nk2(NK_CON_INFO, con, &i);
    k = (unsigned)nk4(NK_CON_READ, con, mp(VSEG, 0), n, 0);
    for (k = k > n ? 0 : k; k < n; k++)
        M16(VSEG, k * 2) = 0x0720;
    M8(BDA, 0x50) = (u8)i.col;
    M8(BDA, 0x51) = (u8)i.row;
    crt_cur = (u16)(i.row * COLS + i.col);
    again = 1;
}

/* Das Programm ist fertig: was es ausgegeben hat, bekommt die Sitzung */
void scr_leave(void)
{
    unsigned r, n, last = M8(BDA, 0x51), i, k;
    if (gfx_on()) {                     /* zurueck zum Text, das Bild ist weg */
        vga_end();
        return;
    }
    if (last >= ROWS)
        last = ROWS - 1;
    if (!M8(BDA, 0x50) && last)         /* Cursor am Zeilenanfang: Zeile gehoert CMD */
        last--;
    else if (!M8(BDA, 0x50) && !again)
        return;
    if (again) {                        /* Bild gegen Bild, die unteren Zeilen */
        struct nk_coninfo ci;
        memset(&ci, 0, sizeof ci);
        nk2(NK_CON_INFO, con, &ci);
        n = M8(BDA, 0x51) < ROWS ? M8(BDA, 0x51) + 1u : ROWS;
        r = n > ci.rows ? n - ci.rows : 0;
        nk4(NK_CON_DRAW, con, seen + r * COLS, (ROWS - r) * COLS, 0);
        ci.row = n - 1 - r;
        ci.col = M8(BDA, 0x50);
        ci.flags = 0;
        nk3(NK_CON_SET, con, &ci, NKC_SET_CURSOR);
        again = 0;
        return;
    }
    for (r = 0; r <= last; r++) {
        const u16 *v = seen + r * COLS;
        for (n = COLS; n && (v[n - 1] & 0xFF) == ' ' && !(v[n - 1] >> 12); n--)
            ;
        for (i = 0; i < n; i = k) {
            char t[COLS];
            for (k = i; k < n && v[k] >> 8 == v[i] >> 8; k++)
                t[k - i] = (char)((v[k] & 0xFF) < 32 ? '.' : v[k]);
            VioWrtTTYAtt(t, k - i, v[i] >> 8 ? v[i] >> 8 : 7);
        }
        if (n < COLS)
            VioWrtTTY("\n", 1);
    }
}

static void cur_get(void)
{
    ccol = M8(BDA, 0x50) < COLS ? M8(BDA, 0x50) : COLS - 1;
    crow = M8(BDA, 0x51) < ROWS ? M8(BDA, 0x51) : ROWS - 1;
}
static void cur_put(void)
{
    if (gfx_on())
        return;
    M8(BDA, 0x50) = (u8)ccol;
    M8(BDA, 0x51) = (u8)crow;
    crt_cur = (u16)(crow * COLS + ccol);
}
static u16 *cell(unsigned r, unsigned c)
{
    return &M16(VSEG, (r * COLS + c) * 2);
}

static void scroll(int up, unsigned n, unsigned r1, unsigned c1, unsigned r2, unsigned c2, u8 attr)
{
    unsigned r, c, h;
    if (r2 >= ROWS) r2 = ROWS - 1;
    if (c2 >= COLS) c2 = COLS - 1;
    if (r1 > r2 || c1 > c2)
        return;
    h = r2 - r1 + 1;
    if (!n || n > h)
        n = h;
    for (r = 0; r < h; r++) {
        unsigned d = up ? r1 + r : r2 - r;
        if (r + n < h)
            memcpy(cell(d, c1), cell(up ? d + n : d - n, c1), (c2 - c1 + 1) * 2);
        else
            for (c = c1; c <= c2; c++)
                *cell(d, c) = (u16)(' ' | attr << 8);
    }
}
static void newline(void)
{
    if (++crow >= ROWS) {
        scroll(1, 1, 0, 0, ROWS - 1, COLS - 1, (u8)(*cell(ROWS - 1, 0) >> 8));
        crow = ROWS - 1;
    }
}
static void advance(void)
{
    if (++ccol == COLS) {
        ccol = 0;
        newline();
    }
}
static void tty(u8 ch)
{
    if (gfx_on()) {
        gfx_tty(ch);
        return;
    }
    switch (ch) {
    case 7:  return;
    case 8:  if (ccol) ccol--; return;
    case 10: newline(); return;
    case 13: ccol = 0; return;
    default:
        *cell(crow, ccol) = (u16)((*cell(crow, ccol) & 0xFF00) | ch);
        advance();
    }
}

static void int10(void)
{
    unsigned i, r, c, n;

    if (gfx_on() && gfx_int10())
        return;
    cur_get();
    switch (AH) {
    case 0x00:
        if (gfx_mode(AL & 0x7F, !(AL & 0x80)))
            break;
        if (gfx_on())
            vga_end();
        vga_mode(3, 0);
        M8(BDA, 0x49) = AL & 0x7F;
        if (gfx_on())
            M8(BDA, 0x49) = 3;          /* den kennt keine VGA */
        cur_seen = ~0U;
        M16(BDA, 0x4E) = 0;
        M8(BDA, 0x62) = 0;
        gfx_vectors();
        M16(BDA, 0x4A) = COLS;
        M16(BDA, 0x4C) = 4096;
        M8(BDA, 0x84) = ROWS - 1;
        M16(BDA, 0x85) = 16;
        M16(BDA, 0x60) = 0x0607;
        vhide = 0;
        if (!(AL & 0x80))
            scroll(1, 0, 0, 0, ROWS - 1, COLS - 1, 7);
        crow = ccol = 0;
        cur_put();
        break;
    case 0x01:
        M16(BDA, 0x60) = CX;
        vhide = (CH & 0x20) != 0;
        vr.crtc[10] = CH & 0x3F;        /* dort schalten ihn manche selbst um */
        vr.crtc[11] = CL;
        break;
    case 0x02:
        if (!BH) {
            M16(BDA, 0x50) = DX;
            crt_cur = (u16)(DH * COLS + DL);
        }
        break;
    case 0x03:
        DX = M16(BDA, 0x50);
        CX = M16(BDA, 0x60);
        break;
    case 0x06: case 0x07:
        scroll(AH == 6, AL, CH, CL, DH, DL, BH);
        break;
    case 0x08:
        AX = *cell(crow, ccol);
        break;
    case 0x09: case 0x0A:
        for (i = 0, r = crow, c = ccol; i < CX && r < ROWS; i++) {
            *cell(r, c) = (u16)((AH == 9 ? BL << 8 : *cell(r, c) & 0xFF00) | AL);
            if (++c == COLS)
                c = 0, r++;
        }
        break;
    case 0x0E:
        tty(AL);
        cur_put();
        break;
    case 0x0F:
        AL = M8(BDA, 0x49);
        AH = COLS;
        BH = 0;
        break;
    case 0x10:
        if (AL == 0x03)
            noblink = !BL;
        gfx_colour();
        break;
    case 0x11: gfx_font(); break;
    case 0x12:
        if (BL == 0x10) {
            BX = 0x0003;                /* Farbe, 256 KB */
            CX = 0x0009;
        } else if (BL >= 0x30 && BL <= 0x36)
            AL = 0x12;
        break;
    case 0x13:
        if (DH >= ROWS || DL >= COLS)
            break;
        r = crow;
        c = ccol;
        crow = DH;
        ccol = DL;
        for (i = 0, n = BP; i < CX; i++) {
            u8 ch = M8(ES, n++), a = AL & 2 ? M8(ES, n++) : BL;
            if (ch == 7 || ch == 8 || ch == 10 || ch == 13)
                tty(ch);
            else {
                *cell(crow, ccol) = (u16)(a << 8 | ch);
                advance();
            }
        }
        if (!(AL & 1)) {
            crow = r;
            ccol = c;
        }
        cur_put();
        break;
    case 0x1A:
        if (!AL) {
            AL = 0x1A;
            BX = 0x0008;                /* VGA, Farbe */
        }
        break;
    case 0x1B:
        if (BX)
            break;
        for (i = 0; i < 64; i++)
            M8(ES, DI + i) = 0;
        M16(ES, DI) = FUNC;
        M16(ES, DI + 2) = VBIOS;
        for (i = 0; i < 0x1E; i++)
            M8(ES, DI + 4 + i) = M8(BDA, 0x49 + i);
        M16(ES, DI + 0x1E) = M16(BDA, 0x63);
        M16(ES, DI + 0x20) = M16(BDA, 0x65);
        M8(ES, DI + 0x22) = (u8)(M8(BDA, 0x84) + 1);
        M16(ES, DI + 0x23) = M16(BDA, 0x85);
        M8(ES, DI + 0x25) = 8;
        M16(ES, DI + 0x27) = gfx_on() && M8(BDA, 0x49) != 0x13 ? M8(BDA, 0x49) < 6 ? 4 : 16 : gfx_on() ? 256 : 16;
        M8(ES, DI + 0x29) = 8;
        M8(ES, DI + 0x2A) = 2;
        M8(ES, DI + 0x2D) = 0x20;
        M8(ES, DI + 0x31) = 3;
        AL = 0x1B;
        break;
    case 0x1C:
        if (!AL)
            BX = 2;
        else if (AL <= 2) {
            for (i = 0; i < 0x1E + 7; i++) {
                u8 *b = &M8(BDA, i < 0x1E ? 0x49 + i : 0x84 + i - 0x1E);
                u8 *m = &M8(ES, BX + (i < 0x1E ? i : 2 + i));
                if (AL == 1)
                    *m = *b;
                else
                    *b = *m;
            }
        }
        AL = 0x1C;
        break;
    }
}

/* --- Tastatur ----------------------------------------------------------- */

static unsigned kb_lo(void)
{
    unsigned a = M16(BDA, 0x80), b = M16(BDA, 0x82);
    return a >= 0x1E && b > a + 2 && b <= 0x100 ? a : 0x1E;
}
static unsigned kb_hi(void)
{
    unsigned a = M16(BDA, 0x80), b = M16(BDA, 0x82);
    return a >= 0x1E && b > a + 2 && b <= 0x100 ? b : 0x3E;
}
static unsigned kb_next(unsigned p)
{
    p += 2;
    return p >= kb_hi() ? kb_lo() : p;
}
static int kb_store(u16 k)
{
    unsigned i = M16(BDA, 0x1C), h = M16(BDA, 0x1A);
    if (i < kb_lo() || i >= kb_hi() || h < kb_lo() || h >= kb_hi())
        M16(BDA, 0x1A) = (u16)(i = h = kb_lo());
    if (kb_next(i) == h)
        return 0;
    M16(BDA, i) = k;
    M16(BDA, 0x1C) = (u16)kb_next(i);
    return 1;
}

/* Ein Programm mit eigenem INT 9 bekommt die Taste erst, wenn es an das BIOS
 * weiterreicht: so lange liegt sie hier */
static u16 held[16];
static u8 nheld;
void kb_put(u16 k)
{
    if (vec_def(9))
        kb_store(k);
    else if (nheld < 16)
        held[nheld++] = k;
}

u16 bios_shift(void)
{
    struct nk_coninfo i;
    u32 m;
    if (nk2(NK_CON_INFO, con, &i))
        return M16(BDA, 0x17);
    m = i.mods;
    M8(BDA, 0x17) = (u8)((M8(BDA, 0x17) & 0x91) | (m & (NKM_NUM | NKM_CAPS)) |
                         (m & NKM_SHIFT ? 2 : 0) | (m & NKM_CTRL ? 4 : 0) |
                         (m & (NKM_ALT | NKM_ALTGR) ? 8 : 0));
    M8(BDA, 0x18) = (u8)((M8(BDA, 0x18) & 0xF0) | (m & NKM_CTRL ? 1 : 0) |
                         (m & NKM_ALT ? 2 : 0) | (m & NKM_ALTGR ? 8 : 0));
    return M16(BDA, 0x17);
}

/* Fragt ein Programm nur immer wieder nach, darf es schlafen. Wer dazwischen
 * rechnet, kommt nicht auf die Zahl je Takt. */
static void idle_poll(void)
{
    static u32 t0;
    static unsigned n;
    u32 t = box_us() >> 13;             /* rund 8 ms */
    if (t != t0) {
        t0 = t;
        n = 0;
    } else if (++n > 12) {
        n = 0;
        box_sleep(10);
    }
}

static void int16(void)
{
    unsigned h;
    u16 k;
    switch (AH) {
    case 0x00: case 0x10:
    case 0x01: case 0x11:
        h = M16(BDA, 0x1A);
        if (h == M16(BDA, 0x1C) || h < kb_lo() || h >= kb_hi()) {
            if (AH & 1) {
                svc_zf = 1;
                idle_poll();
                return;
            }
            if (!dev_due())
                box_sleep(NK_FOREVER);
            cpu->eip -= 2;              /* wie das BIOS mit Interrupts warten */
            cpu->eflags |= FL_IF;
            return;
        }
        k = M16(BDA, h);
        if (AH & 1)
            svc_zf = 0;
        else
            M16(BDA, 0x1A) = (u16)kb_next(h);
        if (AH < 2 && (k & 0xFF) == 0xE0 && k >= 0x4700)
            k &= 0xFF00;
        AX = k;
        return;
    case 0x02: AL = (u8)bios_shift(); return;
    case 0x12: AX = bios_shift(); return;
    case 0x03:
        if (AL == 5)
            nk1(NK_KEYRATE, (BH & 3) << 5 | (BL & 31));
        else if (AL == 6) {
            h = (unsigned)nk1(NK_KEYRATE, -1);
            BX = (u16)((h & 0x60) << 3 | (h & 31));
        }
        return;
    case 0x05: AL = !kb_store(CX); return;
    case 0x09: AL = 0x3C; return;
    case 0x0A: BX = 0x41AB; return;
    }
}

/* --- Rest --------------------------------------------------------------- */

void bda_ticks(unsigned n)
{
    u32 t = M32(BDA, 0x6C) + n;
    if (t >= 0x1800B0) {
        t -= 0x1800B0;
        M8(BDA, 0x70) = 1;
    }
    M32(BDA, 0x6C) = t;
}

static u8 bcd(unsigned v) { return (u8)(v / 10 << 4 | v % 10); }

static void int13(void)
{
    static const u8 cyl[6] = { 39, 79, 79, 79, 79, 79 }, spt[6] = { 9, 15, 9, 18, 36, 36 };
    unsigned ty;
    if (AH == 1)
        AX = (u16)(M8(BDA, 0x41) << 8);
    else if (AH == 8 && DL < 2 && (ty = dev_flop(DL)) != 0 && ty <= 6) {
        BX = (u16)ty;                   /* fuer MSD und INSTALL-Programme */
        CX = (u16)(cyl[ty - 1] << 8 | spt[ty - 1]);
        DX = (u16)(0x100 | (dev_flop(1) ? 2 : 1));
        cpu->es = VBIOS;
        DI = DPT;
        AX = 0;
        svc_cf = 0;
        return;
    } else if (AH == 8 && DL >= 0x80) {
        CX = DX = 0;
        AH = 1;
    } else
        AH = AH == 0x15 && DL >= 0x80 ? 0 : 1;
    svc_cf = 1;
}

static void int15(void)
{
    svc_cf = 0;
    switch (AH) {
    case 0x86: {
        u32 t = box_us(), us = (u32)CX << 16 | DX;
        while (box_us() - t < us)
            box_sleep((us - (box_us() - t)) / 1000 + 1);
        break;
    }
    case 0x88: AX = 0; break;
    case 0xC0: cpu->es = VBIOS; BX = CFG; AH = 0; break;
    case 0x90: case 0x91: AH = 0; break;
    case 0x24:
        if (AL < 2)
            a20_set(AL);
        else if (AL == 2)
            AL = (u8)a20_get();
        else if (AL == 3)
            BX = 0;
        AH = 0;
        break;
    case 0x4F: svc_cf = 0xFF; break;
    case 0xC2: {                        /* Maus des PS/2-BIOS */
        int cf;
        if (vdd_int(0x15, &cf)) {
            svc_cf = (u8)cf;
            break;
        }
    }
        /* fallthrough */
    default:   AH = 0x86; svc_cf = 1;
    }
}

static void int1a(void)
{
    u32 t = fat_now();
    if (AH == 0 || AH == 2)
        idle_poll();
    svc_cf = 0;
    switch (AH) {
    case 0:
        dev_time();
        DX = M16(BDA, 0x6C);
        CX = M16(BDA, 0x6E);
        AL = M8(BDA, 0x70);
        M8(BDA, 0x70) = 0;
        break;
    case 1:
        M16(BDA, 0x6C) = DX;
        M16(BDA, 0x6E) = CX;
        break;
    case 2:
        CH = bcd(t >> 11 & 31);
        CL = bcd(t >> 5 & 63);
        DH = bcd((t & 31) * 2);
        DL = 0;
        break;
    case 4:
        CX = (u16)(bcd((1980 + (t >> 25)) / 100) << 8 | bcd((1980 + (t >> 25)) % 100));
        DH = bcd(t >> 21 & 15);
        DL = bcd(t >> 16 & 31);
        break;
    default:
        svc_cf = 1;
    }
}

void bios_int(unsigned n)
{
    unsigned i;
    switch (n) {
    case 0x08:
        bda_ticks(1);
        dev_eoi(0);
        break;
    case 0x09:
        port_in(0x60);
        M8(BDA, 0x96) = (u8)((M8(BDA, 0x96) & ~2) | 0x10 | (kbd_last == 0xE0 ? 2 : 0));
        bios_shift();
        for (i = 0; i < nheld; i++)
            kb_store(held[i]);
        nheld = 0;
        dev_eoi(1);
        break;
    case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x0E: case 0x0F:
        dev_eoi(n - 8);
        break;
    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
        dev_eoi(n - 0x70 + 8);
        break;
    case 0x10: int10(); break;
    case 0x11: AX = M16(BDA, 0x10); break;
    case 0x12: AX = M16(BDA, 0x13); break;
    case 0x13: int13(); break;
    case 0x14:
        if (!vdd_int(0x14, 0))
            AH = 0x80;
        break;
    case 0x15: int15(); break;
    case 0x16: int16(); break;
    case 0x17:
        if (!vdd_int(0x17, 0))
            AH = 0x30;
        break;
    case 0x18: case 0x19: case 0x20: box_exit(0);
    case 0x1A: int1a(); break;
    case 0x28: box_sleep(10); break;
    case 0x29:
        cur_get();
        tty(AL);
        cur_put();
        break;
    case 0x2F:
        if (AX == 0x1680) {
            box_sleep(10);
            AL = 0;
        } else
            mem_2f();
        break;
    case 0x33: {                        /* fragt es nur ab, darf es schlafen */
        static u32 was;
        int ask = AX == 3;
        u32 now;
        if (AX == 9) {
            mou_form((const u16 *)(const void *)mp(ES, DX), (s16)BX, (s16)CX);
            break;
        }
        vdd_int(0x33, 0);
        now = BX ^ (u32)CX << 8 ^ (u32)DX << 20;
        if (ask && now == was)
            idle_poll();
        was = now;
        break;
    }
    case 0x21:                          /* bis das DOS steht */
        if (AH == 0x4C)
            box_exit(AL);
        if (AH == 9 || AH == 2) {
            cur_get();
            for (i = DX; AH == 2 || M8(DS, i) != '$'; i++) {
                tty(AH == 2 ? DL : M8(DS, i));
                if (AH == 2)
                    break;
            }
            cur_put();
        } else if (AH == 0x25) {
            M16(0, AL * 4) = DX;
            M16(0, AL * 4 + 2) = DS;
        } else if (AH == 0x35) {
            BX = M16(0, AL * 4);
            cpu->es = M16(0, AL * 4 + 2);
        } else if (AH == 0x30)
            AX = 6;
        break;
    }
}

void bios_init(unsigned kb)
{
    static const u8 dpt[] = { 0xAF, 2, 0x25, 2, 0x12, 0x1B, 0xFF, 0x6C, 0xF6, 0x0F, 8 };
    static const u8 cfg[] = { 8, 0, 0xFC, 0, 1, 0x60, 0x40, 0, 0, 0 };
    static const u8 fun[] = { 0xFF, 0xE0, 0x0F, 0, 0, 0, 0, 7, 2, 8, 0xFF, 0x0E, 0, 0, 0x3F, 0 };
    static const u8 rst[] = { 0xEA, 0x64, 0, 0, 0xF0, '1', '2', '/', '3', '0', '/', '2', '6', 0, 0xFC, 0 };
    u32 t = fat_now();
    unsigned i;

    for (i = 0; i < 256; i++) {
        M32(0, i * 4) = VBIOS << 16 | (i == 8 ? 0x400 : i * 4);
        M32(VBIOS, i * 4) = 0x90CF0063 | i << 8;        /* ARPL i; IRET; NOP */
    }
    M32(VBIOS, 0x2A * 4) = 0xCF;
    M32(VBIOS, 0x400) = 0x1CCD0863;     /* ARPL 8; INT 1Ch; IRET */
    M32(VBIOS, 0x404) = 0xCF;
    M32(VBIOS, XMS_STUB) = 0x90CBE163;
    M32(VBIOS, EMS_RET) = 0x90CBE663;
    M32(VBIOS, CB_RET) = 0x9090E763;
    if (ems_frame) {                    /* sonst meldet MEM einen EMS-Fehler */
        memcpy(mp(VBIOS, 0x60A), "EMMXXXX0", 8);
        M32(VBIOS, 0x620) = 0x90CF6763;
        M32(0, 0x67 * 4) = 0xF0600020;
    }
    memcpy(mp(VBIOS, DPT), dpt, sizeof dpt);
    memcpy(mp(VBIOS, CFG), cfg, sizeof cfg);
    memcpy(mp(VBIOS, FUNC), fun, sizeof fun);
    memcpy(mp(VBIOS, 0xFFF0), rst, sizeof rst);
    gfx_vectors();
    M32(0, 0x1E * 4) = VBIOS << 16 | DPT;
    M16(BDA, 0x10) = 0x0021 | 2;
    M16(BDA, 0x13) = (u16)kb;
    M16(BDA, 0x1A) = M16(BDA, 0x1C) = M16(BDA, 0x80) = 0x1E;
    M16(BDA, 0x82) = 0x3E;
    M8(BDA, 0x49) = 3;
    M16(BDA, 0x4A) = COLS;
    M16(BDA, 0x4C) = 4096;
    M16(BDA, 0x60) = 0x0607;
    M16(BDA, 0x63) = 0x3D4;
    M8(BDA, 0x65) = 0x29;
    M8(BDA, 0x84) = ROWS - 1;
    M16(BDA, 0x85) = 16;
    M8(BDA, 0x87) = 0x60;
    M8(BDA, 0x88) = 9;
    M8(BDA, 0x89) = 0x11;
    M8(BDA, 0x8A) = 8;
    M8(BDA, 0x96) = 0x10;
    M32(BDA, 0x6C) = (u32)(((t >> 11 & 31) * 3600 + (t >> 5 & 63) * 60 + (t & 31) * 2) * 1000ULL / 54925);
    scroll(1, 0, 0, 0, ROWS - 1, COLS - 1, 7);
}
