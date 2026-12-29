/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern ATI Mach64 GX bis Rage XL/Mobility (PCI/AGP): 2D-Einheit.
 * Den Modus stellt die Huelle ein (6.x: das VESA-BIOS). Regeln fuer Kerne: hw.h.
 *
 * Register nach dem X.Org-Treiber xf86-video-mach64 (MIT, Copyright Marc
 * Aurele La France; atiregs.h, atimach64.c, atimach64accel.c, atichip.c) und
 * der Nachbildung in 86Box (nur gelesen); eigene Umsetzung.
 *
 * PCI-BAR 0 = Bildspeicher, Register in den letzten 1 KB der ersten 8 MB
 * (GX/CX mit 4-MB-Fenster: der ersten 4 MB). Eingeblendet wird die 4-KB-Seite,
 * an deren Ende sie liegen: k->regs zeigt auf deren Anfang. Die Einheit kennt
 * 8, 15, 16 und 32 Bit je Punkt direkt und beschneidet selbst.
 *
 * Jeder Registerwert ab 100h braucht einen Platz in der Warteschlange (16),
 * auch die Bilddaten. "Plaetze n" steht bei den Funktionen: so viele hat die
 * Huelle vorher abzuwarten (m64_room).
 */
#ifndef M64_H
#define M64_H
#include "hw.h"
#include "line.h"

#define M64_R(n)            (0xC00U + (n))
#define M64_CRTC_GEN        M64_R(0x01C)
#define M64_MEM_BUF         M64_R(0x02C)    /* ab VT-B: Lesepuffer        */
#define M64_CUR_CLR0        M64_R(0x060)
#define M64_CUR_CLR1        M64_R(0x064)
#define M64_CUR_OFFSET      M64_R(0x068)
#define M64_CUR_POSN        M64_R(0x06C)
#define M64_CUR_OFF         M64_R(0x070)
#define M64_BUS_CNTL        M64_R(0x0A0)
#define M64_GEN_TEST        M64_R(0x0D0)
#define M64_CHIP_ID         M64_R(0x0E0)
#define M64_DST_OFF_PITCH   M64_R(0x100)
#define M64_DST_Y_X         M64_R(0x10C)
#define M64_DST_HW          M64_R(0x118)    /* Breite << 16 | Hoehe, startet */
#define M64_BRES_LNTH       M64_R(0x120)    /* Punkte, startet eine Linie */
#define M64_BRES_ERR        M64_R(0x124)
#define M64_BRES_INC        M64_R(0x128)
#define M64_BRES_DEC        M64_R(0x12C)
#define M64_DST_CNTL        M64_R(0x130)
#define M64_SRC_OFF_PITCH   M64_R(0x180)
#define M64_SRC_Y_X         M64_R(0x18C)
#define M64_SRC_HW1         M64_R(0x198)
#define M64_SRC_CNTL        M64_R(0x1B4)
#define M64_SCALE_3D        M64_R(0x1FC)    /* nur 3D Rage                */
#define M64_HOST_DATA       M64_R(0x200)    /* 16 Doppelworte             */
#define M64_HOST_CNTL       M64_R(0x240)
#define M64_PAT_CNTL        M64_R(0x288)
#define M64_SC_LR           M64_R(0x2A8)    /* rechts << 16 | links, je einschl. */
#define M64_SC_TB           M64_R(0x2B4)
#define M64_DP_BKGD         M64_R(0x2C0)
#define M64_DP_FRGD         M64_R(0x2C4)
#define M64_DP_WMASK        M64_R(0x2C8)
#define M64_DP_WIDTH        M64_R(0x2D0)
#define M64_DP_MIX          M64_R(0x2D4)
#define M64_DP_SRC          M64_R(0x2D8)
#define M64_CLR_CMP         M64_R(0x308)
#define M64_FIFO_STAT       M64_R(0x310)    /* 1 Bit je belegtem Platz    */
#define M64_GUI_STAT        M64_R(0x338)    /* Bit 0 arbeitet, ab VT-B Bit
                                               16-25 freie Plaetze        */

#define M64_EXT_DISP        0x01000000UL    /* CRTC_GEN: Bild ohne VGA-Teil */
#define M64_GUI_EN          0x0100          /* GEN_TEST: Einheit an       */
#define M64_CUR_EN          0x80
#define M64_RB_FLUSH        0x00800000UL
#define M64_ERR_ACK         0x00A00000UL    /* Fehler von Schlange und Daten */

/* DP_SRC: Mono-Quelle << 16 | Vordergrund << 8 | Hintergrund */
#define M64_S_FILL          0x00000100UL
#define M64_S_BLIT          0x00000300UL
#define M64_S_HOST          0x00000200UL
#define M64_S_MONO          0x00020100UL
/* DP_MIX: Vordergrund << 16 | Hintergrund (3 Ziel, 5 XOR, 7 Quelle) */
#define M64_M_COPY          0x00070003UL
#define M64_M_XOR           0x00050003UL
#define M64_M_BOTH          0x00070007UL
/* Verknuepfung r: Bit (Farbe << 1 | Bild) -> Zahl der Karte */
static const uint8_t m64_mixes[16] = {
    1, 15, 14, 4, 13, 0, 5, 8, 12, 6, 3, 9, 7, 10, 11, 2
};
#define M64_MIX(r)          ((uint32_t)m64_mixes[r] << 16 | 3)
#define M64_MIX2(r)         ((uint32_t)m64_mixes[r] << 16 | m64_mixes[r])
/* DST_CNTL */
#define M64_D_XP            1
#define M64_D_YP            2
#define M64_D_YMAJ          4               /* Linie: Hauptrichtung y     */
#define M64_D_LAST          0x20            /* mit letztem Punkt          */

struct m64 {
    HWREGS regs;
    uint8_t vtb, gt;                    /* VT-B, Rage II und neuer; 3D Rage */
    uint8_t bsh, pw;                    /* Byte je Punkt = 1 << bsh; Farb-
                                           tiefe in den Registern         */
    uint16_t w, h;
    uint32_t offp;                      /* Zeilenabstand fuer *_OFF_PITCH */
};

#define m64_xy(x, y)    ((uint32_t)(uint16_t)(x) << 16 | (uint16_t)(y))

/* PCI-Kennung (zwei Buchstaben) und Fassung aus CHIP_ID (Bit 24-31). VT und 3D
   Rage gibt es in zwei Fassungen, die zweite hat Version > 0 */
static void m64_id(struct m64 *k, uint16_t dev, uint8_t rev)
{
    k->gt = dev != 0x4758 && dev != 0x4358 && dev != 0x4354 && dev != 0x4554 &&
            (dev >> 8) != 'V';
    k->vtb = (k->gt || (dev >> 8) == 'V') &&
             ((dev != 0x5654 && dev != 0x4754) || (rev & 7));
}
/* Modus steht schon -> 1 = damit geht es. Zeilenabstand in Schritten von 8
   Punkten, 10 Bit; Beschnitt beim Rage II hoechstens 4095 */
static int m64_adopt(struct m64 *k, uint16_t w, uint16_t h, uint16_t pitch, uint8_t bpp)
{
    uint8_t b = bpp == 8 ? 0 : bpp == 32 ? 2 : 1;
    if ((bpp != 8 && bpp != 15 && bpp != 16 && bpp != 32) || !w || !h ||
        pitch & ((8 << b) - 1) || w > pitch >> b || pitch >> b > 8184 ||
        w > 4096 || h > 4096)
        return 0;
    k->w = w;
    k->h = h;
    k->bsh = b;
    k->pw = bpp == 8 ? 2 : bpp == 15 ? 3 : bpp == 16 ? 4 : 6;
    k->offp = (uint32_t)(pitch >> b >> 3) << 22;
    return 1;
}
/* Ist dieser Modus an? Schaltet dabei die Einheit ein */
static int m64_mode(struct m64 *k)
{
    uint32_t v = hm_rd32(k->regs, M64_CRTC_GEN);
    if (v == 0xFFFFFFFFUL || !(v & M64_EXT_DISP) || (((uint16_t)v >> 8) & 7) != k->pw)
        return 0;
    v = hm_rd32(k->regs, M64_GEN_TEST);
    if (!((uint16_t)v & M64_GUI_EN))
        hm_wr32(k->regs, M64_GEN_TEST, v | M64_GUI_EN);
    return 1;
}
/* freie Plaetze, hoechstens 16 */
static uint16_t m64_room(struct m64 *k)
{
    uint16_t v, n;
    if (k->vtb) {
        v = (uint16_t)(hm_rd32(k->regs, M64_GUI_STAT) >> 16) & 0x3FF;
        return v > 16 ? 16 : v;
    }
    v = (uint16_t)hm_rd32(k->regs, M64_FIFO_STAT);
    for (n = 16; v; v &= v - 1)
        n--;
    return n;
}
static int m64_busy(struct m64 *k)
{
    return m64_room(k) < 16 || ((uint16_t)hm_rd32(k->regs, M64_GUI_STAT) & 1);
}
/* Einheit steht: ab VT-B laese die CPU sonst veraltete Punkte aus dem
   Lesepuffer (X.Org) */
static void m64_flush(struct m64 *k)
{
    if (k->vtb)
        hm_wr32(k->regs, M64_MEM_BUF, hm_rd32(k->regs, M64_MEM_BUF) | M64_RB_FLUSH);
}
/* haengt: zuruecksetzen. Ein Fehler der Schlange oder der Bilddaten hielte sie
   danach weiter an, bis er quittiert ist (Verfahren wie Linux atyfb) */
static void m64_reset(struct m64 *k)
{
    uint32_t v = hm_rd32(k->regs, M64_GEN_TEST);
    hm_wr32(k->regs, M64_GEN_TEST, v & ~(uint32_t)M64_GUI_EN);
    hm_wr32(k->regs, M64_GEN_TEST, v | M64_GUI_EN);
    hm_wr32(k->regs, M64_BUS_CNTL, hm_rd32(k->regs, M64_BUS_CNTL) | M64_ERR_ACK);
}

/* was fuer alle Auftraege gleich ist. Plaetze 11 */
static void m64_state(struct m64 *k)
{
    hm_wr32(k->regs, M64_DST_OFF_PITCH, k->offp);
    hm_wr32(k->regs, M64_SRC_OFF_PITCH, k->offp);
    hm_wr32(k->regs, M64_SRC_CNTL, 0UL);
    hm_wr32(k->regs, M64_HOST_CNTL, 0UL);
    hm_wr32(k->regs, M64_PAT_CNTL, 0UL);
    hm_wr32(k->regs, M64_SC_LR, m64_xy(k->w - 1, 0));
    hm_wr32(k->regs, M64_SC_TB, m64_xy(k->h - 1, 0));
    hm_wr32(k->regs, M64_DP_WMASK, 0xFFFFFFFFUL);
    hm_wr32(k->regs, M64_CLR_CMP, 0UL);
    hm_wr32(k->regs, M64_DST_CNTL, (uint32_t)(M64_D_XP | M64_D_YP));
    if (k->gt)
        hm_wr32(k->regs, M64_SCALE_3D, 0UL);
}
/* Quelle, Verknuepfung, Breite der Bilddaten (0 = 1 Bit je Punkt). Plaetze 3 */
static void m64_op(struct m64 *k, uint32_t src, uint32_t mix, uint8_t host)
{
    hm_wr32(k->regs, M64_DP_WIDTH, m64_xy(host, (uint16_t)k->pw << 8 | k->pw));
    hm_wr32(k->regs, M64_DP_SRC, src);
    hm_wr32(k->regs, M64_DP_MIX, mix);
}
/* Plaetze 3, nach m64_op(M64_S_FILL, ...) */
static void m64_rect(struct m64 *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint32_t c)
{
    hm_wr32(k->regs, M64_DP_FRGD, c);
    hm_wr32(k->regs, M64_DST_Y_X, m64_xy(x, y));
    hm_wr32(k->regs, M64_DST_HW, m64_xy(w, h));
}
/* Richtung M64_D_* (Plaetze 1), dann Kopien, Ecke je nach Richtung (Plaetze 4).
   Ab VT-B beginnt die Einheit eine Kopie manchmal, bevor die vorige ganz im
   Speicher steht: die Huelle wartet danach (X.Org) */
static void m64_dir(struct m64 *k, uint8_t d)
{
    hm_wr32(k->regs, M64_DST_CNTL, (uint32_t)d);
}
static void m64_blit(struct m64 *k, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                     uint16_t w, uint16_t h)
{
    hm_wr32(k->regs, M64_SRC_Y_X, m64_xy(sx, sy));
    hm_wr32(k->regs, M64_SRC_HW1, m64_xy(w, h));
    hm_wr32(k->regs, M64_DST_Y_X, m64_xy(dx, dy));
    hm_wr32(k->regs, M64_DST_HW, m64_xy(w, h));
}
/* schraege Linie ganz im Bild (line.h), davor m64_op; 8 Plaetze */
static void m64_bres(struct m64 *k, const struct hw_line HWPTR l, uint32_t c)
{
    hm_wr32(k->regs, M64_DP_FRGD, c);
    m64_dir(k, M64_D_LAST | (l->fl & LN_YMAJ ? M64_D_YMAJ : 0) |
               (l->fl & LN_LEFT ? 0 : M64_D_XP) | (l->fl & LN_UP ? 0 : M64_D_YP));
    hm_wr32(k->regs, M64_DST_Y_X, m64_xy(l->x, l->y));
    hm_wr32(k->regs, M64_BRES_ERR, (uint32_t)((int32_t)l->e + l->ai - 1));
    hm_wr32(k->regs, M64_BRES_INC, l->ai);
    hm_wr32(k->regs, M64_BRES_DEC, (uint32_t)((int32_t)l->ai - l->ad));
    hm_wr32(k->regs, M64_BRES_LNTH, l->n);
    m64_dir(k, M64_D_XP | M64_D_YP);
}
/* Farben einfarbiger Bilddaten. Plaetze 2 */
static void m64_cols(struct m64 *k, uint32_t fg, uint32_t bg)
{
    hm_wr32(k->regs, M64_DP_FRGD, fg);
    hm_wr32(k->regs, M64_DP_BKGD, bg);
}
/* Bild der Groesse w x h (eine Zeile fuellt ganze Doppelworte), sichtbar nur l
   bis r - 1; danach die Daten mit m64_data und m64_clip. Plaetze 3 */
static void m64_image(struct m64 *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                      uint16_t l, uint16_t r)
{
    hm_wr32(k->regs, M64_SC_LR, m64_xy(r - 1, l));
    hm_wr32(k->regs, M64_DST_Y_X, m64_xy(x, y));
    hm_wr32(k->regs, M64_DST_HW, m64_xy(w, h));
}
/* n Doppelworte auf einmal, hoechstens m64_step; Plaetze n */
static uint16_t m64_step(struct m64 *k)
{
    return k->vtb ? 16 : 8;
}
static void m64_data(struct m64 *k, const uint8_t HWPTR s, uint16_t n)
{
    hm_outs32(k->regs + M64_HOST_DATA, s, n);
}
/* Beschnitt wieder ganzes Bild. Plaetze 1 */
static void m64_clip(struct m64 *k)
{
    hm_wr32(k->regs, M64_SC_LR, m64_xy(k->w - 1, 0));
}

#endif
