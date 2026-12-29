/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern: 2D-Einheit der 3dfx Voodoo Banshee, Voodoo3 und
 * Velocity. Dieselbe Datei fuer 6.x und 7.x (docs/TREIBERKERN.md). Regeln
 * fuer Kerne: hw.h. Kein 3D.
 *
 * Nach dem Datenbuch "Voodoo Banshee 2D" (1998), "Voodoo3" (1999) und dem
 * X.Org-Treiber xf86-video-tdfx 1.4.3 (tdfx_accel.c, Lizenz MIT, Precision
 * Insight 1998-1999: Warten, NOP vor ueberlappenden Kopien); 86Box
 * (vid_voodoo_banshee*.c) nur gelesen. Eigene Umsetzung.
 *
 * BAR 0 = Register (32 MB), BAR 1 = linearer Bildspeicher. t->r zeigt auf die
 * Seite der 2D-Register (BAR 0 + TD_2D): Zustand, Register und das Fenster
 * fuer Bilddaten liegen zusammen in 512 Byte, mehr braucht das Zeichnen
 * nicht. Zeiger und Bildausgabe stehen in der ersten Seite von BAR 0. Alle
 * Register nur mit 32 Bit ansprechen.
 *
 * Die Karte nimmt Schreibzugriffe ueber eine Warteschlange von 32 Plaetzen
 * an; der Aufrufer fragt mit tdfx_room, bevor er schreibt (Plaetze stehen bei
 * jeder Funktion). Bilddaten kosten je Doppelwort einen Platz.
 */
#ifndef TDFX_H
#define TDFX_H
#include "hw.h"
#include "line.h"

#define TD_VENDOR   0x121A
#define TD_BANSHEE  0x0003
#define TD_VOODOO3  0x0005              /* auch Velocity 100/200          */

/* erste Seite von BAR 0 */
#define TI_LFBCFG   0x0C                /* ab wann der Speicher gekachelt ist */
#define TI_PROCCFG  0x5C                /* Bildausgabe                    */
#define TI_CURADDR  0x60
#define TI_CURLOC   0x64                /* Ecke unten rechts, 64 x 64     */
#define TI_CURC0    0x68
#define TI_CURC1    0x6C
#define TI_START    0xE4
#define TI_STRIDE   0xE8
#define TV_ON       0x00000001UL        /* sonst VGA                      */
#define TV_X11      0x00000002UL        /* Zeiger nach Art von X11        */
#define TV_TILED    0x01000000UL
#define TV_CURSOR   0x08000000UL

/* 2D-Register ab BAR 0 + TD_2D */
#define TD_2D       0x100000UL
#define TD_STATUS   0x00                /* Bit 0-4 freie Plaetze          */
#define TD_CLIP0MIN 0x08
#define TD_CLIP0MAX 0x0C                /* ausschliesslich                */
#define TD_DSTBASE  0x10
#define TD_DSTFMT   0x14
#define TD_BRES0    0x28
#define TD_BRES1    0x2C
#define TD_ROP      0x30
#define TD_SRCBASE  0x34
#define TD_EXTRA    0x38
#define TD_CLIP1MIN 0x4C
#define TD_CLIP1MAX 0x50
#define TD_SRCFMT   0x54
#define TD_SRCXY    0x5C
#define TD_BACK     0x60
#define TD_FORE     0x64
#define TD_SIZE     0x68
#define TD_DSTXY    0x6C
#define TD_COMMAND  0x70
#define TD_DATA     0x80                /* bis FFh: Bilddaten             */
#define TS_BUSY     0x200               /* irgendetwas laeuft             */
#define TF_MONO     0UL                 /* Format der Quelle              */
#define TF_DWORD    0xC00000UL          /* Zeilen auf 4 Byte aufgefuellt  */
#define TC_NOP      0UL                 /* wartet auf das Vorige          */
#define TC_BLT      1UL
#define TC_HOST     3UL
#define TC_FILL     5UL
#define TC_LINE     6UL
#define TC_GO       0x100UL
#define TC_XR       0x4000UL            /* rechts nach links              */
#define TC_YU       0x8000UL            /* unten nach oben                */
#define TC_TRANS    0x10000UL
#define TC_CLIP1    0x800000UL

struct tdfx {
    HWREGS r;                           /* Seite der 2D-Register          */
    uint32_t fmt;                       /* Farbformat << 16               */
    uint16_t pitch;
    uint16_t last;                      /* Zeile des vorigen Ziels        */
    uint8_t sh;                         /* Byte je Punkt = 1 << sh        */
    uint8_t dirty;                      /* Auftrag seit dem letzten NOP   */
    uint8_t rop;                        /* Verknuepfung der Auftraege, wie
                                           im unteren Halbbyte der Raster-
                                           operation von Windows, 0Ch =
                                           setzen                         */
};

static int tdfx_known(uint16_t dev)
{
    return dev == TD_BANSHEE || dev == TD_VOODOO3;
}

/* Modus uebernehmen, den das BIOS eingestellt hat -> 1 = geht */
static int tdfx_adopt(struct tdfx HWPTR t, uint16_t w, uint16_t h, uint16_t pitch, uint8_t bpp)
{
    t->sh = bpp == 32 ? 2 : bpp == 8 ? 0 : 1;
    if ((bpp != 8 && bpp != 15 && bpp != 16 && bpp != 32) || !w || !h ||
        w > 2048 || h > 2048 || pitch < w << t->sh || pitch > 0x1FFF)
        return 0;
    /* 15 Bit gilt der Einheit als 16: sie rechnet nicht mit den Farben */
    t->fmt = t->sh == 2 ? 0x50000UL : t->sh ? 0x30000UL : 0x10000UL;
    t->pitch = pitch;
    t->rop = 0x0C;
    return 1;
}

/* freie Plaetze */
static uint16_t tdfx_room(struct tdfx HWPTR t)
{
    return (uint16_t)hm_rd32(t->r, TD_STATUS) & 0x1F;
}
/* laeuft noch etwas? Der Zustand gilt erst nach einem NOP und wenn er
   dreimal hintereinander "frei" heisst (X.Org) */
static int tdfx_busy(struct tdfx HWPTR t)
{
    uint8_t i;
    if (t->dirty) {
        if (!tdfx_room(t))
            return 1;
        hm_wr32(t->r, TD_COMMAND, TC_NOP | TC_GO);
        t->dirty = 0;
    }
    for (i = 0; i < 3; i++)
        if ((uint16_t)hm_rd32(t->r, TD_STATUS) & TS_BUSY)
            return 1;
    return 0;
}

static uint32_t tdfx_xy(uint16_t x, uint16_t y)
{
    return (uint32_t)(y & 0x1FFF) << 16 | (x & 0x1FFF);
}
static uint32_t tdfx_rop(struct tdfx HWPTR t)
{
    return (uint32_t)(uint8_t)(t->rop << 4 | t->rop) << 24;
}
static void tdfx_go(struct tdfx HWPTR t, uint32_t c)
{
    hm_wr32(t->r, TD_COMMAND, c);
    t->dirty = 1;
}

/* Ausgangszustand; 10 Plaetze */
static void tdfx_state(struct tdfx HWPTR t)
{
    hm_wr32(t->r, TD_CLIP0MIN, 0UL);
    hm_wr32(t->r, TD_CLIP0MAX, 0x0FFF0FFFUL);
    hm_wr32(t->r, TD_DSTBASE, 0UL);
    hm_wr32(t->r, TD_DSTFMT, t->fmt | t->pitch);
    hm_wr32(t->r, TD_SRCBASE, 0UL);
    hm_wr32(t->r, TD_BRES0, 0UL);       /* Linien beginnen mit der halben */
    hm_wr32(t->r, TD_BRES1, 0UL);       /* Strecke                        */
    hm_wr32(t->r, TD_ROP, 0UL);
    hm_wr32(t->r, TD_EXTRA, 0UL);       /* keine Farbausnahme             */
    tdfx_go(t, TC_NOP | TC_GO);
    t->last = 0xFFFF;
}

/* 4 Plaetze */
static void tdfx_fill(struct tdfx HWPTR t, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                      uint32_t c)
{
    hm_wr32(t->r, TD_FORE, c);
    hm_wr32(t->r, TD_SIZE, tdfx_xy(w, h));
    hm_wr32(t->r, TD_DSTXY, tdfx_xy(x, y));
    tdfx_go(t, TC_FILL | TC_GO | tdfx_rop(t));
}

/* 6 Plaetze */
static void tdfx_copy(struct tdfx HWPTR t, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                      uint16_t w, uint16_t h)
{
    uint32_t c = TC_BLT | TC_GO | tdfx_rop(t);
    if (sy < dy) {
        c |= TC_YU;
        sy += h - 1;
        dy += h - 1;
    }
    if (sy == dy && sx < dx) {
        c |= TC_XR;
        sx += w - 1;
        dx += w - 1;
    }
    /* liest die Kopie dicht ueber oder in dem, was gerade geschrieben wird,
       muss das Vorige fertig sein (X.Org) */
    if ((sy <= dy && dy - sy <= 32) || (sy <= t->last && t->last - sy <= 32))
        hm_wr32(t->r, TD_COMMAND, TC_NOP | TC_GO);
    hm_wr32(t->r, TD_SRCFMT, t->fmt | t->pitch);
    hm_wr32(t->r, TD_SRCXY, tdfx_xy(sx, sy));
    hm_wr32(t->r, TD_SIZE, tdfx_xy(w, h));
    hm_wr32(t->r, TD_DSTXY, tdfx_xy(dx, dy));
    tdfx_go(t, c);
    t->last = dy;
}

/* Bitmap aus dem Speicher, Beschnitt links l bis r - 1. Danach schickt der
   Aufrufer h Zeilen zu (w Punkte, auf Doppelworte aufgefuellt) nach TD_DATA,
   hoechstens 32 Doppelworte am Stueck. mono: Bit 7 des ersten Byte ist links,
   trans: Nullen lassen das Bild stehen. 9 Plaetze */
static void tdfx_host(struct tdfx HWPTR t, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                      uint16_t l, uint16_t r, uint8_t mono, uint8_t trans,
                      uint32_t fg, uint32_t bg)
{
    if (mono) {
        hm_wr32(t->r, TD_FORE, fg);
        if (!trans)
            hm_wr32(t->r, TD_BACK, bg);
    }
    hm_wr32(t->r, TD_CLIP1MIN, l);
    hm_wr32(t->r, TD_CLIP1MAX, 0x0FFF0000UL | r);
    hm_wr32(t->r, TD_SRCFMT, (mono ? TF_MONO : t->fmt) | TF_DWORD);
    hm_wr32(t->r, TD_SRCXY, 0UL);
    hm_wr32(t->r, TD_SIZE, tdfx_xy(w, h));
    hm_wr32(t->r, TD_DSTXY, tdfx_xy(x, y));
    tdfx_go(t, TC_HOST | TC_CLIP1 | (mono && trans ? TC_TRANS : 0) | tdfx_rop(t));
}

/* Schraege Linie (line.h); 6 Plaetze -> 0 = geht so nicht.
 *
 * Die Karte bekommt nur zwei Endpunkte und beginnt immer mit der halben
 * Strecke (e = -Strecke, bei Gleichstand noch kein Schritt zur Seite); einen
 * anderen Anfang (bresError0) kennen nicht alle Nachbildungen. Eine
 * beschnittene Linie wird deshalb bis zu so einem Anfang zurueckgerechnet, von
 * dort gezeichnet und auf das Stueck beschnitten. Soll bei Gleichstand schon
 * der Schritt kommen (e = 1 - Strecke, Strecke gerade), zeichnet die Karte
 * dieselbe Linie vom anderen Ende her: dann liegt der Gleichstand auf der
 * richtigen Seite */
static int tdfx_bres(struct tdfx HWPTR t, const struct hw_line HWPTR l, uint32_t c)
{
    int16_t a = l->ad >> 1, b = l->ai >> 1, e = l->e, s = 0, m = 0;
    int16_t x0, y0, x1, y1, lo;
    uint8_t back;
    if (a > 4095)
        return 0;
    while (e != -a && e != 1 - a) {
        if (++s > a)
            return 0;
        if (e - (int16_t)l->ai > -(int16_t)l->ad)
            e -= l->ai;
        else {
            e += l->ad - l->ai;
            m++;
        }
    }
    back = e != -a && !(a & 1);
    if (s + l->n > a + 1 - back)
        return 0;
    x0 = l->fl & LN_YMAJ ? m : s;
    y0 = l->fl & LN_YMAJ ? s : m;
    x1 = (l->fl & LN_YMAJ ? b : a) - x0;
    y1 = (l->fl & LN_YMAJ ? a : b) - y0;
    x0 = l->fl & LN_LEFT ? l->x + x0 : l->x - x0;
    y0 = l->fl & LN_UP ? l->y + y0 : l->y - y0;
    x1 = l->fl & LN_LEFT ? l->x - x1 : l->x + x1;
    y1 = l->fl & LN_UP ? l->y - y1 : l->y + y1;
    if (x0 < -4096 || x0 > 4095 || x1 < -4096 || x1 > 4095 ||
        y0 < -4096 || y0 > 4095 || y1 < -4096 || y1 > 4095)
        return 0;
    if (l->fl & LN_YMAJ) {
        lo = l->fl & LN_UP ? l->y - l->n + 1 : l->y;
        hm_wr32(t->r, TD_CLIP1MIN, (uint32_t)(uint16_t)lo << 16);
        hm_wr32(t->r, TD_CLIP1MAX, (uint32_t)(uint16_t)(lo + l->n) << 16 | 0x0FFF);
    } else {
        lo = l->fl & LN_LEFT ? l->x - l->n + 1 : l->x;
        hm_wr32(t->r, TD_CLIP1MIN, (uint32_t)(uint16_t)lo);
        hm_wr32(t->r, TD_CLIP1MAX, 0x0FFF0000UL | (uint16_t)(lo + l->n));
    }
    hm_wr32(t->r, TD_FORE, c);
    hm_wr32(t->r, TD_SRCXY, back ? tdfx_xy(x1, y1) : tdfx_xy(x0, y0));
    hm_wr32(t->r, TD_DSTXY, back ? tdfx_xy(x0, y0) : tdfx_xy(x1, y1));
    tdfx_go(t, TC_LINE | TC_GO | TC_CLIP1 | tdfx_rop(t));
    return 1;
}

#endif
