/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.10 - virtuelle VGA der DOS-Box: Register auf dem Schatten und
 * Grafik im Fenster der Oberflaeche (KTEXT6, docs/DOSBOX.md "Grafik im
 * Fenster")
 *
 * Eine Box, die hinten auf dem Schatten laeuft (v86.c "Virtuelle VGA,
 * Stufe 2"), sieht statt der Karte die Registerkopie im Puffer ihrer
 * Sitzung. Bis 6.9 entstand der Schatten nur beim Wegschalten von der
 * Karte. Laeuft die Box im Fenster (CONHOST), stellt vga_int10 die Modi
 * 13h und 4-6 jetzt ohne die Karte ein: Register und Farben wie das BIOS,
 * leerer Schatten. Zeichen, Punkte und Rollen macht gfx_int10 selbst: ein
 * Video-BIOS merkt sich den Modus teils in eigenen Variablen (SeaVGABIOS)
 * und weiss von diesem nichts. Was nur den BIOS-Datenbereich betrifft
 * (Cursor, Zeichensatz, Auskuenfte), bleibt beim BIOS im V86-Modus, seine
 * Portzugriffe landen hier. Alles andere (EGA, Mode X, SVGA) geht wie bisher
 * ins Vollbild.
 *
 * CONHOST fragt mit vga_gwin (VW_GSTAT), welche Seiten des Schattens seit
 * dem letzten Mal beschrieben wurden: die CPU merkt es im Dirty-Bit der
 * Seitentabelle, die Box selbst kostet das nichts.
 */
#include "kern.h"
#include "mem.h"
#include "../include/fapi_abi.h"
#include "../include/vdd.h"
#include "v86int.h"
#include "vioint.h"
#include "k2.h"                         /* KTEXT6, k2.h zuletzt           */

#define BDA   0x40
#define PTE_D 0x40UL
#define AL  (*(unsigned char *)&f->eax)
#define AH  (*((unsigned char *)&f->eax + 1))
#define AX  (*(unsigned short *)&f->eax)
#define BL  (*(unsigned char *)&f->ebx)
#define BH  (*((unsigned char *)&f->ebx + 1))
#define BX  (*(unsigned short *)&f->ebx)
#define CL  (*(unsigned char *)&f->ecx)
#define CH  (*((unsigned char *)&f->ecx + 1))
#define CX  (*(unsigned short *)&f->ecx)
#define DH  (*((unsigned char *)&f->edx + 1))
#define DX  (*(unsigned short *)&f->edx)
#define DL  (*(unsigned char *)&f->edx)
#define ST_SEQ    0                     /* RAW_ST: Index Sequenzer        */
#define ST_GC     1                     /* Index Grafik                   */
#define ST_AFF    2                     /* Attribut: Flipflop             */
#define ST_AIDX   3                     /*   und Index                    */
#define ST_WI     4                     /* DAC schreiben: Farbe           */
#define ST_WC     5                     /*   Anteil                       */
#define ST_RI     6                     /* DAC lesen                      */
#define ST_RC     7
#define ST_CRTC   8                     /* Index CRTC (RAW_CRTC)          */
#define RAW_GEN   0x349                 /* zaehlt Aenderungen an Registern
                                           und Farben (vga_gwin)          */

extern unsigned char vga_raw[NBOX], vga_bgk[NBOX], vga_wt[NBOX], tgl[NBOX];
extern signed char box_ses[NBOX];
extern pg_t pt_box[NBOX];
extern unsigned short vga_font8a[2], vga_font8b[2];
extern volatile unsigned long ticks;
unsigned long __far vio_raw_buf(int s);         /* vgagfx.c               */

#define vga_wait(t)     v86_vga(VG_WAIT, (t), 0)
#define vga_plmap(t)    v86_vga(VG_PLMAP, (t), 0)
#define vga_svmap(t, k) v86_vga(VG_SVMAP, (t), (k))
#define idle_poll(t, k) v86_vga(VG_IDLE, (t), (k))

/* Registerkopie im Puffer der Sitzung (SCRATCH) */
static unsigned char __far *vga_vr(int t)
{
    unsigned long b = vio_raw_buf(box_ses[t]);
    if (!b)
        return 0;
    scratch_map(b + RAW_REGS, 1023);
    return MK_FP(SCRATCH, 0);
}

/* Speicher der Box (sie laeuft gerade) ueber das Fenster VWIN, wie v86.c:
   Basis roh, set_desc naehme den Alias auf den echten Speicher */
static unsigned char __far *vp(unsigned seg, unsigned off)
{
    struct desc *d = &gdt[VWIN_IDX];
    unsigned long b = (unsigned long)seg << 4;
    d->limit = 0xFFFF;
    d->base_lo = (unsigned short)b;
    d->base_hi = (unsigned char)(b >> 16);
    d->access = ACC_KDATA;
    d->rsv = 0;
    return MK_FP(VWIN, off);
}
#define rd8(s, o)     (*vp((s), (o)))
#define wr8(s, o, v)  (*vp((s), (o)) = (unsigned char)(v))
static void wr16(unsigned seg, unsigned off, unsigned v)
{
    *(unsigned __far *)vp(seg, off) = v;
}

/* ---- Modi 13h und 4-6 ohne Karte ----------------------------------------
   Registersaetze der VGA (wie vgagfx.c: Misc, Sequenzer, CRTC, Grafik,
   Attribut) */
static const unsigned char m13[61] = { 0x63,
    0x03, 0x01, 0x0F, 0x00, 0x0E,
    0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x9C, 0x8E, 0x8F, 0x28, 0x40, 0x96, 0xB9, 0xA3, 0xFF,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F, 0xFF,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
    0x0C, 0x0D, 0x0E, 0x0F, 0x41, 0x00, 0x0F, 0x00, 0x00 };
static const unsigned char m04[61] = { 0x63,
    0x03, 0x09, 0x03, 0x00, 0x02,
    0x2D, 0x27, 0x28, 0x90, 0x2B, 0x80, 0xBF, 0x1F, 0x00, 0xC1, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x9C, 0x8E, 0x8F, 0x14, 0x00, 0x96, 0xB9, 0xA2, 0xFF,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x0F, 0x0F, 0xFF,
    0x00, 0x13, 0x15, 0x17, 0x02, 0x04, 0x06, 0x07, 0x10, 0x11, 0x12, 0x13,
    0x14, 0x15, 0x16, 0x17, 0x01, 0x00, 0x03, 0x00, 0x00 };
static const unsigned char m06[61] = { 0x63,
    0x03, 0x01, 0x01, 0x00, 0x06,
    0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0xC1, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x9C, 0x8E, 0x8F, 0x28, 0x00, 0x96, 0xB9, 0xC2, 0xFF,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0D, 0x0F, 0xFF,
    0x00, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17,
    0x17, 0x17, 0x17, 0x17, 0x01, 0x00, 0x01, 0x00, 0x00 };

/* Farbe c (Bit 0 blau, 1 gruen, 2 rot, 3 hell) der 16 CGA-Farben */
static void cga_col(unsigned char __far *q, unsigned c)
{
    unsigned i, h = c & 8 ? 21 : 0;
    for (i = 0; i < 3; i++)             /* Rot, Gruen, Blau               */
        q[i] = (unsigned char)((c >> (2 - i) & 1 ? 42 : 0) + h);
    if (c == 6)
        q[1] = 21;                      /* Braun                          */
}

/* Farbtabelle wie das BIOS: 13h 16 Farben, 16 Graustufen, 9 Kreise zu 24
   Farbtoenen; CGA die 16 Farben, hell bei Bit 4 */
static void dac_def(unsigned char __far *q, unsigned m)
{
    static const unsigned char gray[16] = { 0, 5, 8, 11, 14, 17, 20, 24, 28, 32,
                                            36, 40, 45, 50, 56, 63 };
    static const unsigned char lev[9][5] = {    /* dunkelster .. hellster Anteil */
        { 0, 16, 31, 47, 63 }, { 31, 39, 47, 55, 63 }, { 45, 49, 54, 58, 63 },
        { 0, 7, 14, 21, 28 }, { 14, 17, 21, 24, 28 }, { 20, 22, 24, 26, 28 },
        { 0, 4, 8, 12, 16 }, { 8, 10, 12, 14, 16 }, { 11, 12, 13, 15, 16 } };
    unsigned i, k, g, r, c;
    if (m != 0x13) {
        for (i = 0; i < 64; i++, q += 3)
            cga_col(q, (i & 7) | (i & 16 ? 8 : 0));
        for (i = 0; i < 192 * 3; i++)
            q[i] = 0;
        return;
    }
    for (i = 0; i < 16; i++, q += 3)
        cga_col(q, i);
    for (i = 0; i < 16; i++, q += 3)
        q[0] = q[1] = q[2] = gray[i];
    for (k = 0; k < 9; k++)
        for (i = 0; i < 24; i++, q += 3) {
            /* blau -> magenta -> rot -> gelb -> gruen -> cyan, je 4 Schritte:
               ein Anteil steht auf voll, einer auf null, einer wandert */
            g = i >> 2;
            r = i & 3;
            c = g & 1 ? 4 - r : r;      /* wandernder Anteil              */
            q[0] = lev[k][g == 0 ? c : g < 3 ? 4 : g == 3 ? c : 0];
            q[1] = lev[k][g < 2 ? 0 : g == 2 ? c : g < 5 ? 4 : c];
            q[2] = lev[k][g == 0 ? 4 : g == 1 ? c : g < 4 ? 0 : g == 4 ? c : 4];
        }
    for (i = 0; i < 8 * 3; i++)
        q[i] = 0;
}

/* n Worte ab linear a leeren */
static void wipe(unsigned long a, unsigned w)
{
    scratch_map(a, 0xFFFF);
    zero_seg(SCRATCH, w);
}

/* INT 10h/00h einer Box im Fenster: Modus m (4-6, 13h) auf dem Schatten
   einstellen; keep: Bild behalten (AL Bit 7). 0 = geht nicht (kein
   Speicher fuer den Puffer) */
static int set_mode(int t, unsigned m, int keep)
{
    unsigned char __far *q;
    const unsigned char *r = m == 0x13 ? m13 : m == 6 ? m06 : m04;
    unsigned long b;
    unsigned i, k = m == 0x13 ? 1 : 3, fl;
    int s = box_ses[t], neu = !vga_raw[t];
    if (neu && v86_vga(VG_ENTER, t, 0))
        return 0;
    if ((b = vio_raw_buf(s)) == 0)
        return 0;
    if (neu)                            /* Ebenen: gehen mit auf die Karte */
        for (i = 0; i < 4; i++)
            wipe(b + ((unsigned long)i << 16), 0x8000);
    if (neu || !keep || vga_bgk[t] != (unsigned char)k)
        wipe(b + RAW_LIN, 0x8000);
    fl = irq_off();
    q = vga_vr(t);
    for (i = 0; i < 61; i++)
        q[i] = r[i];
    q[RAW_KIND] = (unsigned char)k;
    q[RAW_ALLOW] = (unsigned char)k;
    for (i = 0; i < 9; i++)
        q[RAW_ST + i] = 0;
    q[RAW_GEN]++;
    *(unsigned __far *)(q + RAW_VMODE) = 0;
    dac_def(q + 64, m);
    ses[s].gfx_plane = 0;               /* der Puffer gilt                */
    ses[s].vmode = m;
    irq_restore(fl);
    /* BIOS-Datenbereich und Zeichensatz wie nach dem echten INT 10h */
    wr8(BDA, 0x49, m);
    wr16(BDA, 0x4A, m == 6 ? 80 : 40);
    wr16(BDA, 0x4C, m == 0x13 ? 0x2000 : 0x4000);
    wr16(BDA, 0x4E, 0);
    for (i = 0x50; i < 0x60; i += 2)
        wr16(BDA, i, 0);
    wr8(BDA, 0x62, 0);
    wr16(BDA, 0x63, 0x3D4);
    wr8(BDA, 0x65, m == 4 ? 0x2A : m == 5 ? 0x2E : m == 6 ? 0x1E : 0x29);
    wr8(BDA, 0x66, m == 6 ? 0x3F : 0x30);
    wr8(BDA, 0x84, 24);
    wr16(BDA, 0x85, 8);
    wr16(0, 0x43 * 4, vga_font8a[0]);
    wr16(0, 0x43 * 4 + 2, vga_font8a[1]);
    wr16(0, 0x1F * 4, vga_font8b[0]);
    wr16(0, 0x1F * 4 + 2, vga_font8b[1]);
    v86_vga(VG_MAP, t, k);
    return 1;
}

/* INT 10h einer Box, die hinten auf dem Schatten laeuft: Modus abfragen
   und Palette/Attribute (1000h-1017h) gehen an die gesicherte Register-
   kopie, statt die Box bis vorn anhalten -> 1 = erledigt */
static int vga_bgint(struct v86_frame *f, int t)
{
    unsigned char __far *q;
    unsigned i, n, es = (unsigned)f->r.es, dx = DX, fl;
    if (AH == 0x0F) {                           /* Modus aus dem BDA     */
        AL = (unsigned char)rd8(BDA, 0x49);
        AH = (unsigned char)rd8(BDA, 0x4A);
        BH = (unsigned char)rd8(BDA, 0x62);
        return 1;
    }
    if (vga_bgk[t] == 4) {                      /* SVGA: nur das Fenster */
        if (AX != 0x4F05 || BH > 1 || BL > 1)
            return 0;
        fl = irq_off();
        if (!(q = vga_vr(t)) || *(unsigned long __far *)(q + RAW_SVPHYS)) {
            irq_restore(fl);
            return 0;
        }
        if (BL && !q[RAW_SVSPLIT]) {            /* kein Fenster B: wie das */
            irq_restore(fl);                    /* BIOS ablehnen           */
            AX = 0x014F;
            return 1;
        }
        if (BH)
            DX = *(unsigned __far *)(q + RAW_SVBANK + 2 * BL);
        else
            *(unsigned __far *)(q + RAW_SVBANK + 2 * BL) = dx;
        irq_restore(fl);
        if (!BH)
            vga_svmap(t, 1);                    /* Fenster neu einblenden */
        AX = 0x004F;
        return 1;
    }
    if (AH != 0x10 || !(q = vga_vr(t)))
        return 0;
    q[RAW_GEN]++;
    switch (AL) {
    case 0x00:                                  /* Attribut BL = BH      */
        if (BL < 21)
            q[40 + BL] = BH;
        return 1;
    case 0x01:                                  /* Rand                  */
        q[40 + 0x11] = BH;
        return 1;
    case 0x02:                                  /* 16 Attribute + Rand   */
        for (i = 0; i < 17; i++)
            q[40 + (i < 16 ? i : 0x11)] = (unsigned char)rd8(es, dx + i);
        return 1;
    case 0x07:
        BH = BL < 21 ? q[40 + BL] : 0;
        return 1;
    case 0x08:
        BH = q[40 + 0x11];
        return 1;
    case 0x10:                                  /* eine DAC-Farbe        */
        i = 64 + (BX & 0xFF) * 3;
        q[i] = (unsigned char)(DH & 63);
        q[i + 1] = (unsigned char)(CH & 63);
        q[i + 2] = (unsigned char)(CL & 63);
        return 1;
    case 0x12: case 0x17:                       /* Block setzen/lesen    */
        for (n = 0; n < CX && (BX & 0xFF) + n < 256; n++)
            for (i = 0; i < 3; i++) {
                unsigned o = 64 + ((BX & 0xFF) + n) * 3 + i;
                if (AL == 0x12)
                    q[o] = (unsigned char)(rd8(es, dx + n * 3 + i) & 63);
                else
                    wr8(es, dx + n * 3 + i, q[o]);  /* (VWIN, nicht SCRATCH) */
            }
        return 1;
    case 0x15:                                  /* eine DAC-Farbe lesen  */
        i = 64 + BL * 3;
        DH = q[i];
        CH = q[i + 1];
        CL = q[i + 2];
        return 1;
    }
    return 0;
}

/* ---- Zeichen, Punkte, Rollen in 13h und CGA -----------------------------
   Geschrieben wird ueber die Adressen der Box (VWIN): so merkt die CPU die
   Seiten fuer das Fenster selbst */
static unsigned g_m, g_h, g_cb, g_cols; /* Modus, Zeichenhoehe, Bytes je
                                           Zelle und Zeile, Spalten       */
static void g_get(void)
{
    g_m = rd8(BDA, 0x49);
    g_h = rd8(BDA, 0x85);
    if (!g_h || g_h > 32)
        g_h = 8;
    g_cb = g_m == 0x13 ? 8 : g_m == 6 ? 1 : 2;
    g_cols = g_m == 6 ? 80 : 40;
}
static unsigned char __far *g_win(void)
{
    return vp(g_m == 0x13 ? 0xA000 : 0xB800, 0);
}
static unsigned g_line(unsigned y)      /* Anfang der Bildzeile y         */
{
    return g_m == 0x13 ? y * 320 : (y >> 1) * 80 + (y & 1 ? 0x2000 : 0);
}
static void g_char(unsigned row, unsigned col, unsigned ch, unsigned a)
{
    static unsigned char g[32];
    unsigned char __far *p;
    unsigned i, k, o, v, n = 0x43 * 4;
    if (col >= g_cols || (row + 1) * g_h > 200)
        return;
    if (g_m != 0x13 && ch >= 128) {     /* obere Haelfte: INT 1Fh         */
        ch -= 128;
        n = 0x1F * 4;
    }
    o = *(unsigned __far *)vp(0, n);
    k = *(unsigned __far *)vp(0, n + 2);
    p = vp(k, o + ch * g_h);
    for (i = 0; i < g_h; i++)
        g[i] = p[i];
    p = g_win();
    for (i = 0; i < g_h; i++) {
        o = g_line(row * g_h + i) + col * g_cb;
        if (g_m == 0x13) {
            for (k = 0; k < 8; k++)
                p[o + k] = (unsigned char)(g[i] & (0x80 >> k) ? a : 0);
            continue;
        }
        v = g[i];
        if (g_m != 6) {                 /* jedes Bit doppelt, dann Farbe  */
            for (k = v, v = n = 0; n < 8; n++)
                if (k & (1 << n))
                    v |= (a & 3) << (n * 2);
            v = v << 8 | v >> 8;        /* linkes Byte zuerst             */
        } else if (!(a & 1))
            v = 0;
        for (k = 0; k < g_cb; k++, v >>= 8)
            p[o + k] = (unsigned char)(a & 0x80 ? p[o + k] ^ v : v);
    }
}
/* Zeilen r0..r1, Spalten c0..c1 um n rollen (0 = leeren), Farbe a; dn 1 =
   nach unten */
static void g_scroll(unsigned r0, unsigned c0, unsigned r1, unsigned c1,
                     unsigned n, unsigned a, int dn)
{
    unsigned char __far *p = g_win();
    unsigned i, k, h, w, x, o, q, top = r0 * g_h;
    if (c1 >= g_cols)
        c1 = g_cols - 1;
    if ((r1 + 1) * g_h > 200)
        r1 = 200 / g_h - 1;
    if (r0 > r1 || c0 > c1)
        return;
    h = (r1 - r0 + 1) * g_h;
    w = (c1 - c0 + 1) * g_cb;
    x = c0 * g_cb;
    n *= g_h;
    if (!n || n > h)
        n = h;
    if (g_m != 0x13)
        a = g_m == 6 ? (a & 1 ? 0xFF : 0) : (a & 3) * 0x55;
    for (i = 0; i < h; i++) {
        k = dn ? h - 1 - i : i;
        o = g_line(top + k) + x;
        if (i < h - n) {
            q = g_line(dn ? top + k - n : top + k + n) + x;
            for (k = 0; k < w; k++)
                p[o + k] = p[q + k];
        } else
            for (k = 0; k < w; k++)
                p[o + k] = (unsigned char)a;
    }
}
/* ein Zeichen wie INT 10h/0Eh an der Stelle *pos (Zeile << 8 | Spalte) */
static void g_tty(unsigned *pos, unsigned ch, unsigned a)
{
    unsigned r = *pos >> 8, c = *pos & 0xFF, last = 200 / g_h - 1;
    if (ch == 13)
        c = 0;
    else if (ch == 10)
        r++;
    else if (ch == 8) {
        if (c)
            c--;
    } else if (ch != 7) {
        g_char(r, c, ch, a);
        if (++c >= g_cols) {
            c = 0;
            r++;
        }
    }
    if (r > last) {
        r = last;
        g_scroll(0, 0, last, g_cols - 1, 1, 0, 0);
    }
    *pos = r << 8 | c;
}
static int gfx_int10(struct v86_frame *f, int t)
{
    unsigned char __far *q;
    unsigned i, n, pos, a = BL, x = CX, y = DX, es, fl;
    g_get();
    pos = *(unsigned __far *)vp(BDA, 0x50);     /* Seite 0                */
    switch (AH) {
    case 0x06: case 0x07:
        g_scroll(CH, CL, DH, DL, AL, BH, AH == 7);
        return 1;
    case 0x08:                          /* Zeichen lesen: nicht erkannt   */
        AX = 0;
        return 1;
    case 0x09: case 0x0A:
        for (n = CX, i = pos & 0xFF; n && i < g_cols; n--, i++)
            g_char(pos >> 8, i, AL, a);
        return 1;
    case 0x0B:                          /* CGA: Hintergrund, Palette      */
        if (g_m == 0x13)
            return 1;
        fl = irq_off();
        if ((q = vga_vr(t)) != 0) {
            if (!BH) {
                q[40] = (unsigned char)((a & 7) | (a & 8) << 1);
                for (i = 41; i < 44; i++)
                    q[i] = (unsigned char)((q[i] & 0xEF) | (a & 0x10));
            } else
                for (i = 41; i < 44; i++)
                    q[i] = (unsigned char)((q[i] & 0xFE) | (a & 1));
            q[RAW_GEN]++;
        }
        irq_restore(fl);
        return 1;
    case 0x0C: case 0x0D:
        if (y >= 200 || x >= (g_m == 6 ? 640 : 320))
            return 1;
        n = g_m == 0x13 ? 0 : g_m == 6 ? 7 - (x & 7) : (3 - (x & 3)) << 1;
        i = g_line(y) + (g_m == 0x13 ? x : g_m == 6 ? x >> 3 : x >> 2);
        q = g_win() + i;
        a = g_m == 0x13 ? 0xFF : g_m == 6 ? 1 : 3;
        if (AH == 0x0D)
            AL = (unsigned char)(*q >> n & a);
        else if (g_m != 0x13 && (AL & 0x80))
            *q ^= (unsigned char)((AL & a) << n);
        else
            *q = (unsigned char)((*q & ~(a << n)) | (AL & a) << n);
        return 1;
    case 0x0E:
        if (AL == 7)                    /* der Piepton kommt vom BIOS     */
            return 0;
        g_tty(&pos, AL, a);
        wr16(BDA, 0x50, pos);
        return 1;
    case 0x13:                          /* Zeichenkette                   */
        es = (unsigned)f->r.es;
        pos = DX;
        for (n = CX, i = (unsigned)f->ebp; n; n--) {
            x = rd8(es, i);
            i++;
            if (AL & 2) {
                a = rd8(es, i);
                i++;
            }
            g_tty(&pos, x, a);
        }
        if (AL & 1)
            wr16(BDA, 0x50, pos);
        return 1;
    }
    return 0;
}

/* INT 10h einer Box (v86.c vga_want, nur VGA, nicht fuer Textmodi):
   0 = wie bisher weiter (auf der Karte), 1 = das Video-BIOS rufen, 2 =
   erledigt, 3 = VBE-Auskunft ueber den Kernel (vbe_box) */
int __far vga_int10(struct v86_frame *f, int t)
{
    int s = box_ses[t], win = s >= 0 && s != fg && ses[s].wtask >= 0;
    unsigned m = AL & 0x7F;
    if (AH == 0x00)
        return win && (m == 0x13 || (m >= 4 && m <= 6)) && vga_bgk[t] != 4 &&
               (!vga_raw[t] || vga_bgk[t]) && set_mode(t, m, AL & 0x80) ? 2 : 0;
    if (!vga_raw[t] || !vga_bgk[t])
        return 0;
    if (vga_bgint(f, t))
        return 2;
    if (!win || !(vga_bgk[t] & 1))
        return 0;
    if (AH == 0x4F) {
        if (AL <= 1)
            return 3;
        if (AL == 2)                            /* SVGA: Vollbild        */
            return 0;
        if (AL == 3) {
            BX = rd8(BDA, 0x49);
            AX = 0x004F;
        } else
            AX = 0x014F;                        /* nicht in diesem Modus */
        return 2;
    }
    if (gfx_int10(f, t))
        return 2;
    if (AH == 0x11 && AL < 0x20)                /* Zeichensatz laden     */
        return 0;
    if (AH > 0x1C)
        return 2;                               /* kennt das BIOS nicht  */
    if (AH >= 0x10) {                           /* stellt Farben um      */
        unsigned fl = irq_off();
        unsigned char __far *q = vga_vr(t);
        if (q)
            q[RAW_GEN]++;
        irq_restore(fl);
    }
    return 1;                                   /* BIOS auf dem Schatten */
}

/* Strahlruecklauf: 70-mal je Sekunde einmal gemeldet, im Mittel genau (aus
   dem 100-Hz-Takt). Vorher kippte das Bit bei jeder Abfrage, Spiele, die
   darauf warten, liefen hinten viel zu schnell */
static unsigned rtk[NBOX];
static unsigned char rac[NBOX];
static int retrace(int t)
{
    unsigned n = (unsigned)ticks - rtk[t], a;
    rtk[t] += n;
    a = rac[t] + (n > 20 ? 20 : n) * 7;
    rac[t] = (unsigned char)(a < 10 ? a : a % 10);
    return a >= 10;
}

/* VGA-Ports einer Box, die hinten auf dem Schatten laeuft: Lesen und
   Schreiben gehen an die gesicherte Registerkopie. Was die Abbildung
   aendern wuerde, wartet bis vorn und geht dann an die Karte. */
static int vga_simple(unsigned char __far *q, unsigned i, unsigned v)
{
    switch (i) {
    case 1: case 3: return v == 0;              /* Set/Reset, Drehen     */
    case 5: return !(v & 0x0B) && !((v ^ q[36]) & 0x10);
    case 6: return v == q[37];                  /* Speicherabbildung     */
    case 8: return v == 0xFF;                   /* Bitmaske              */
    }
    return 1;
}

unsigned char __far vga_pin(int t, unsigned p)
{
    unsigned char __far *q = vga_vr(t), __far *st, v;
    if (!q)
        return 0xFF;
    st = q + RAW_ST;
    switch (p) {
    case 0x3C0: return st[ST_AIDX];
    case 0x3C1: return (st[ST_AIDX] & 0x1F) < 21 ? q[40 + (st[ST_AIDX] & 0x1F)] : 0;
    case 0x3C4: return st[ST_SEQ];
    case 0x3C5: return st[ST_SEQ] < 5 ? q[1 + st[ST_SEQ]] : 0xFF;
    case 0x3C8: return st[ST_WI];
    case 0x3C9:
        v = q[64 + st[ST_RI] * 3 + st[ST_RC]];
        if (++st[ST_RC] == 3) {
            st[ST_RC] = 0;
            st[ST_RI]++;
        }
        return v;
    case 0x3CC: return q[0];
    case 0x3CE: return st[ST_GC];
    case 0x3CF: return st[ST_GC] < 9 ? q[31 + st[ST_GC]] : 0xFF;
    case 0x3D4: return st[ST_CRTC];
    case 0x3D5: return st[ST_CRTC] < 25 ? q[6 + st[ST_CRTC]] : 0xFF;
    case 0x3DA:
        st[ST_AFF] = 0;
        idle_poll(t, 1);
        if (vga_bgk[t] == 2 || vga_bgk[t] == 4) {
            tgl[t] ^= 0x09;
            return (unsigned char)(tgl[t] & 0x09);
        }
        if (retrace(t))
            return 0x09;
        tgl[t] ^= 0x01;
        return (unsigned char)(tgl[t] & 0x01);
    }
    return 0xFF;
}

void __far vga_pout(int t, unsigned p, unsigned char v)
{
    unsigned char __far *q = vga_vr(t), __far *st;
    unsigned i;
    if (!q)
        return;
    st = q + RAW_ST;
    if (p != 0x3C4 && p != 0x3CE && p != 0x3D4)
        q[RAW_GEN]++;
    switch (p) {
    case 0x3C0:
        if (!st[ST_AFF])
            st[ST_AIDX] = v;
        else if ((st[ST_AIDX] & 0x1F) < 21)
            q[40 + (st[ST_AIDX] & 0x1F)] = v;
        st[ST_AFF] ^= 1;
        return;
    case 0x3C2: q[0] = v; return;
    case 0x3C4: st[ST_SEQ] = v; return;
    case 0x3C5:
        i = st[ST_SEQ];
        if (i == 4 && ((v ^ q[5]) & 0x0C)) {    /* Chain-4/Odd-Even      */
            vga_wait(t);
            outb(0x3C4, i);
            outb(0x3C5, v);
        } else if (i < 5) {
            q[1 + i] = v;
            if (i == 2 && vga_bgk[t] == 2)
                vga_plmap(t);                   /* andere Ebene          */
        }
        return;
    case 0x3C7: st[ST_RI] = v; st[ST_RC] = 0; return;
    case 0x3C8: st[ST_WI] = v; st[ST_WC] = 0; return;
    case 0x3C9:
        q[64 + st[ST_WI] * 3 + st[ST_WC]] = (unsigned char)(v & 0x3F);
        if (++st[ST_WC] == 3) {
            st[ST_WC] = 0;
            st[ST_WI]++;
        }
        return;
    case 0x3CE: st[ST_GC] = v; return;
    case 0x3CF:
        i = st[ST_GC];
        if (vga_bgk[t] == 2 && i < 9 && i != 6) {   /* planar: neu einblenden */
            q[31 + i] = v;
            vga_plmap(t);
            return;
        }
        if (i < 9 && !vga_simple(q, i, v)) {
            vga_wait(t);
            outb(0x3CE, i);
            outb(0x3CF, v);
        } else if (i < 9)
            q[31 + i] = v;
        return;
    case 0x3D4: st[ST_CRTC] = v; return;
    case 0x3D5:
        if (st[ST_CRTC] < 25)
            q[6 + st[ST_CRTC]] = v;
        return;
    }
}

/* ---- Auskunft fuer das Fenster (vio.c VW_GSTAT) ------------------------
   kind: 1 = 13h, 3 = CGA, VWS_FULL = braucht das Vollbild, 0 = gerade
   nichts zu zeichnen; pages: seit dem letzten Mal beschriebene Seiten des
   Schattens (4 KB je Bit). Der Rufer ist ein anderer Task als die Box:
   ihre geaenderte Seitentabelle laedt der Taskwechsel mit CR3. */
void __far vga_gwin(int t, struct fapi_viogst __far *v)
{
    unsigned short w[8];
    unsigned char __far *q;
    unsigned i, n, a, k, p = 0, fl;
    unsigned long e;
    v->kind = v->gen = 0;
    v->pages = 0;
    if (t < 0 || t >= NBOX || !vga_raw[t] || !pt_box[t])
        return;
    fl = irq_off();
    win_save(w);
    k = vga_bgk[t];
    q = vga_vr(t);
    if (!k && q)                        /* gerade vom Vollbild zurueck und */
        k = q[RAW_KIND];                /* im BIOS wartend: Bild ist da   */
    if (vga_wt[t] || k == 2 || k == 4 || (k == 3 && q && !(q[37] & 1)))
        v->kind = VWS_FULL;             /* 40 Spalten Text: auch          */
    else if (k && q && q[RAW_KIND] == k) {
        v->kind = (unsigned char)k;
        v->gen = q[RAW_GEN];
        a = k == 1 ? 0xA0 : 0xB8;
        n = k == 1 ? 16 : 8;
        scratch_map(PG_LIN(pt_box[t]), 4095);
        for (i = 0; i < n; i++) {
            e = *(unsigned long __far *)MK_FP(SCRATCH, (a + i) * 4);
            if (e & PTE_D) {
                p |= 1 << i;
                *(unsigned long __far *)MK_FP(SCRATCH, (a + i) * 4) = e & ~PTE_D;
            }
        }
        v->pages = p;
    }
    win_restore(w);
    irq_restore(fl);
}
