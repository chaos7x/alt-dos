/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern S3 Trio32, Trio64, Trio64V+ und Trio64V2: Modus, 2D-
 * Einheit, Mauszeiger. Regeln fuer Kerne: hw.h.
 *
 * CRTC, Sichern des Textmodus und Zeiger teilt er sich mit s3v.h; hier stehen
 * nur, was anders ist, und die 2D-Einheit (Nachfahre der 8514/A). Alle Register
 * laufen ueber Ports, denn erst der V+ zeigt sie vollstaendig im Speicher:
 * wer ausserhalb des Kernels laeuft, braucht 3C0h-3DFh und xxE8h-xxEBh.
 *
 * Nachgelesen, eigene Umsetzung: X.Org-Treiber s3 (MIT: s3_driver.c,
 * s3_Trio64DAC.c, s3_accel.c).
 *
 * Nur 16 Bit je Punkt.
 *
 * Ablauf der Huelle, "warten" heisst: mit Frist wiederholen
 *   s3t_id, s3t_alive, s3t_begin
 *   s3v_save; s3t_set(0), 10 ms Pause, s3t_set(1)   ... am Ende s3t_text
 *   vor jedem Aufruf der 2D-Einheit warten auf s3t_room()
 *   vor eigenen Zugriffen auf den Bildspeicher warten auf !s3t_busy()
 */
#ifndef S3T_H
#define S3T_H
#include "s3v.h"

#define S3T_DATA    0xE2E8              /* Bilddaten, 32 Bit              */

#define T_SUBSYS    0x42E8
#define T_ADVFUNC   0x4AE8
#define T_Y         0x82E8
#define T_X         0x86E8
#define T_DY        0x8AE8
#define T_DX        0x8EE8
#define T_WIDTH     0x96E8
#define T_CMD       0x9AE8              /* lesen: Zustand                 */
#define T_BG        0xA2E8
#define T_FG        0xA6E8
#define T_WRMASK    0xAAE8
#define T_BGMIX     0xB6E8
#define T_FGMIX     0xBAE8
#define T_MULTI     0xBEE8              /* Bit 12-15: welches             */

/* CMD */
#define TC_RECT     0x4000
#define TC_BLT      0xC000
#define TC_DATA     0x1500              /* Daten vom Prozessor: 32 Bit,
                                           Zeilen zu ganzen Doppelworten  */
#define TC_YP       0x0080
#define TC_XP       0x0020
#define TC_MONO     0x0002
#define TC_DRAW     0x0011
/* MIX: woher und wie verknuepft */
#define TM_BG       0x0007
#define TM_FG       0x0027
#define TM_DATA     0x0047
#define TM_BLT      0x0067
#define TM_NOT      0x0020              /* nicht Ziel                     */
#define TM_KEEP     0x0003              /* Ziel bleibt                    */

struct s3t {
    struct s3v v;                       /* muss vorn stehen               */
    uint16_t kb;                        /* Bildspeicher                   */
    uint16_t fg, bg, fmix, bmix, pix;   /* zuletzt gesetzt                */
    uint16_t cx0, cy0, cx1, cy1;
};

static int s3t_id(struct s3t *k, uint16_t dev)
{
    k->v.kind = dev == 0x8810 || dev == 0x8811 || dev == S3T_V2 ? S3V_TRIO : 0;
    k->v.dev = dev;
    return k->v.kind != 0;
}

/* wie s3v_alive; der Trio32 meldet sich am PCI-Bus auch als Trio64 */
static int s3t_alive(struct s3t *k)
{
    if (s3v_alive(&k->v))
        return 1;
    if (k->v.dev != 0x8811)
        return 0;
    k->v.dev = 0x8810;
    return s3v_alive(&k->v);
}

/* Groesse des Bildspeichers in KB, 0 = unbekannt */
static uint16_t s3t_mem(struct s3t *k)
{
    uint8_t v = s3v_rd(&k->v, S3V_CRT, 0x36) >> 5;
    return v == 0 ? 4096 : v == 2 ? 3072 : v == 4 ? 2048 : v == 6 ? 1024 :
           v == 7 ? 512 : 0;
}

/* Modus nr aus s3v_modes vormerken -> 1, 0 = kann die Karte nicht. Mit 1 MB
   und beim Trio32 ist der Weg zum Speicher nur halb so breit */
static int s3t_begin(struct s3t *k, uint8_t nr)
{
    k->kb = s3t_mem(k);
    if (nr >= S3V_MODES || s3v_modes[nr].mhz > (k->v.dev == 0x8810 ? 57 : 95))
        return 0;
    k->v.mode = nr;
    k->v.deep = k->v.lines = 0;
    k->v.w = s3v_modes[nr].w;
    k->v.h = s3v_modes[nr].h;
    k->v.pitch = k->v.w << 1;
    /* dahinter 1 KB fuer den Zeiger */
    return (uint16_t)(hw_mul16(k->v.pitch, k->v.h) >> 10) + 2 <= k->kb;
}

static void s3t_wr(uint16_t port, uint16_t v)
{
    hw_wr16(port, 0, v);
}

/* Grafikmodus in zwei Schritten, dazwischen rastet die PLL ein */
static void s3t_set(struct s3t *t, uint8_t step)
{
    struct s3v *k = &t->v;
    const struct s3v_mode *m = &s3v_modes[k->mode];
    uint8_t v2 = k->dev == S3T_V2, c = v2 && k->mode == 0 ? 2 : 0;
    uint8_t slow = t->kb < 2048 || k->dev == 0x8810;
    uint16_t i;

    if (step == 0) {
        s3v_unlock(k);
        s3v_wr(k, S3V_SEQ, 1, 0x21);
        s3v_or(k, 0x40, 0x01);          /* 2D-Einheit zugaenglich         */
        s3v_wr(k, S3V_CRT, 0x53, s3v_rd(k, S3V_CRT, 0x53) & ~0x18);
        s3v_wr(k, S3V_CRT, 0x67, s3v_rd(k, S3V_CRT, 0x67) & ~0x0C);
        s3v_wr(k, S3V_CRT, 0x66, s3v_rd(k, S3V_CRT, 0x66) | 0x80);
        s3v_wr(k, S3V_CRT, 0x31, 0x8D);
        s3v_wr(k, S3V_CRT, 0x32, 0);
        s3v_wr(k, S3V_CRT, 0x33, v2 ? 0x08 : 0x28);
        s3v_wr(k, S3V_CRT, 0x34, 0x10);
        s3v_wr(k, S3V_CRT, 0x3A, 0xB5);
        s3v_wr(k, S3V_CRT, 0x42, s3v_rd(k, S3V_CRT, 0x42) & ~0x20);
        s3v_wr(k, S3V_CRT, 0x43, 0x09);
        s3v_wr(k, S3V_CRT, 0x44, 0);
        s3v_wr(k, S3V_CRT, 0x45, 0);
        s3v_wr(k, S3V_CRT, 0x50, (s3v_rd(k, S3V_CRT, 0x50) & 0x0E) | 0x10 |
                                 (k->w == 640 ? 0x40 : k->w == 800 ? 0x80 :
                                  k->w == 1280 ? 0xC0 : 0));
        s3v_wr(k, S3V_CRT, 0x55, (s3v_rd(k, S3V_CRT, 0x55) & 0x08) | 0x40);
        /* linearer Bildspeicher, dort, wo ihn das BIOS hingelegt hat */
        s3v_wr(k, S3V_CRT, 0x58, (s3v_rd(k, S3V_CRT, 0x58) & 0x80) | 0x13);

        s3v_out(k, 0x3C2, m->pos ? 0x2F : 0xEF);
        s3v_crtc(k, m);
        /* wie viele Zugriffe die 2D-Einheit am Stueck bekommt: gerechnet nach
           X.Org fuer 50 MHz Speichertakt */
        i = slow ? k->w == 640 ? 3 : 0 : k->w >= 1024 ? 2 : k->w == 800 ? 13 : 24;
        s3v_wr(k, S3V_CRT, 0x54, (uint8_t)(i << 3));
        s3v_wr(k, S3V_CRT, 0x60, i ? 0xFF : 0x10);
        i = (k->pitch >> (slow ? 2 : 3)) + 1;
        s3v_wr(k, S3V_CRT, 0x61, (s3v_rd(k, S3V_CRT, 0x61) & 0x60) | 0x80 |
                                 (uint8_t)(i >> 8));
        s3v_wr(k, S3V_CRT, 0x62, (uint8_t)i);

        s3v_wr(k, S3V_SEQ, 0x12, m->n[c]);
        s3v_wr(k, S3V_SEQ, 0x13, m->m[c]);
        s3v_wr(k, S3V_SEQ, 0x18, s3v_rd(k, S3V_SEQ, 0x18) & ~0x80);
        s3v_load(k, s3v_rd(k, S3V_SEQ, 0x15) & ~0x10);
        s3v_wr(k, S3V_CRT, 0x67, 0x50);
        return;
    }
    s3t_wr(T_ADVFUNC, k->w == 1024 ? 0x0007 : 0x0003);
    s3t_wr(T_SUBSYS, 0x9000);           /* zuruecksetzen                  */
    s3t_wr(T_SUBSYS, 0x5000);
    s3t_wr(T_MULTI, 0xE000);            /* 16 Bit breite Register         */
    s3t_wr(T_MULTI, 0xD000);
    s3t_wr(T_WRMASK, 0xFFFF);
    t->fg = t->bg = 0;
    s3t_wr(T_FG, 0);
    s3t_wr(T_BG, 0);
    t->fmix = t->bmix = t->pix = 0xFFFF;
    t->cx0 = t->cy0 = t->cx1 = t->cy1 = 0xFFFF;
    k->cur = 0;
    s3v_wr(k, S3V_SEQ, 1, 0x01);        /* hell                           */
}

static void s3t_text(struct s3t *t)
{
    if (t->v.saved) {
        s3v_unlock(&t->v);
        s3v_or(&t->v, 0x40, 0x01);
        s3t_wr(T_ADVFUNC, 0);
    }
    s3v_text(&t->v);
}

/* ---- 2D-Einheit ------------------------------------------------------ */

/* 1 = acht Auftraege haben Platz, mehr schreibt hier keine Funktion */
static int s3t_room(void)
{
    return !(hw_rd16(T_CMD, 0) & 0xFF);
}
static int s3t_busy(void)
{
    return (hw_rd16(T_CMD, 0) & 0x02FF) != 0;
}

/* Farben und Verknuepfung */
static void s3t_mix(struct s3t *t, uint16_t fmix, uint16_t bmix, uint16_t pix)
{
    if (fmix != t->fmix)
        s3t_wr(T_FGMIX, t->fmix = fmix);
    if (bmix != t->bmix)
        s3t_wr(T_BGMIX, t->bmix = bmix);
    if (pix != t->pix)
        s3t_wr(T_MULTI, 0xA000 | (t->pix = pix));
}
static void s3t_clip(struct s3t *t, uint16_t x0, uint16_t y0, uint16_t x1,
                     uint16_t y1)
{
    if (y0 != t->cy0)
        s3t_wr(T_MULTI, 0x1000 | (t->cy0 = y0));
    if (x0 != t->cx0)
        s3t_wr(T_MULTI, 0x2000 | (t->cx0 = x0));
    if (y1 != t->cy1)
        s3t_wr(T_MULTI, 0x3000 | ((t->cy1 = y1) - 1));
    if (x1 != t->cx1)
        s3t_wr(T_MULTI, 0x4000 | ((t->cx1 = x1) - 1));
}

/* Vorbereiten: Farben (bg nur fuer s3t_mono), Ausschnitt = ganzes Bild.
   Danach wieder auf Platz warten */
static void s3t_plain(struct s3t *t, uint16_t mix)
{
    s3t_mix(t, mix, t->bmix, 0);
    s3t_clip(t, 0, 0, t->v.w, t->v.h);
}
static void s3t_expand(struct s3t *t, uint16_t bg, uint8_t trans)
{
    s3t_mix(t, TM_FG, trans ? TM_KEEP : TM_BG, 0x80);
    if (!trans && bg != t->bg)
        s3t_wr(T_BG, t->bg = bg);
}

/* Rechtecke liegen immer ganz im Bild und sind nie leer */
static void s3t_rect(struct s3t *t, uint16_t x, uint16_t y, uint16_t w,
                     uint16_t h, uint16_t fg, uint16_t cmd)
{
    if (fg != t->fg)
        s3t_wr(T_FG, t->fg = fg);
    s3t_wr(T_X, x);
    s3t_wr(T_Y, y);
    s3t_wr(T_WIDTH, w - 1);
    s3t_wr(T_MULTI, h - 1);
    s3t_wr(T_CMD, TC_RECT | TC_XP | TC_YP | TC_DRAW | cmd);
}
/* nach s3t_plain(TM_FG) */
static void s3t_fill(struct s3t *t, uint16_t x, uint16_t y, uint16_t w,
                     uint16_t h, uint16_t c)
{
    s3t_rect(t, x, y, w, h, c, 0);
}
/* nach s3t_plain(TM_NOT): jeder Punkt wird sein Gegenteil */
static void s3t_invert(struct s3t *t, uint16_t x, uint16_t y, uint16_t w,
                       uint16_t h)
{
    s3t_rect(t, x, y, w, h, t->fg, 0);
}
/* nach s3t_plain(TM_BLT) */
static void s3t_copy(uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                     uint16_t w, uint16_t h)
{
    uint8_t up = sy < dy, back = sy == dy && sx < dx;
    w--;
    h--;
    if (up) {                           /* nach unten: von unten          */
        sy += h;
        dy += h;
    }
    if (back) {                         /* nach rechts: von rechts        */
        sx += w;
        dx += w;
    }
    s3t_wr(T_X, sx);
    s3t_wr(T_Y, sy);
    s3t_wr(T_DX, dx);
    s3t_wr(T_DY, dy);
    s3t_wr(T_WIDTH, w);
    s3t_wr(T_MULTI, h);
    s3t_wr(T_CMD, TC_BLT | TC_DRAW | (back ? 0 : TC_XP) | (up ? 0 : TC_YP));
}
/* nach s3t_expand und s3t_clip, die Einheit muss ruhen: einfarbiges Bild,
   1 = fg. Danach je Zeile (w + 31) / 32 Doppelworte an S3T_DATA, Punkt 0 im
   Bit 7 des ersten Bytes */
static void s3t_mono(struct s3t *t, uint16_t x, uint16_t y, uint16_t w,
                     uint16_t h, uint16_t fg)
{
    s3t_rect(t, x, y, w, h, fg, TC_DATA | TC_MONO);
}
/* nach s3t_plain(TM_DATA), die Einheit muss ruhen: Farbbild, je Zeile auf
   ganze Doppelworte aufgefuellt an S3T_DATA */
static void s3t_image(struct s3t *t, uint16_t x, uint16_t y, uint16_t w,
                      uint16_t h)
{
    s3t_rect(t, x, y, w, h, t->fg, TC_DATA);
}

#endif
