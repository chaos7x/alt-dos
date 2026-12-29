/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Tseng ET4000/W32, W32i und W32p (ISA, VLB, PCI): 2D-
 * Einheit. Den Modus stellt die Huelle ein (6.x: das VESA-BIOS). Regeln fuer
 * Kerne: hw.h.
 *
 * Register nach der Nachbildung in 86Box (vid_et4000w32.c, nur gelesen) und
 * VGADOC; eigene Umsetzung.
 *
 * Mit CRTC 36h Bit 3 und GDC 6 = 64 KB bei A0000h blendet die Karte ihre MMU
 * bei B8000h ein (w32_on/w32_off, Ports): drei Fenster zu 8 KB, deren Basis in
 * den Registern 00h-0Bh steht, und in den letzten 256 Byte (BFF00h) die
 * Register. Der Kern benutzt nur Fenster 0: es zeigt entweder die letzten
 * 4 KB des Bildspeichers (Muster, Zeiger) oder nimmt Bilddaten an (13h Bit 0).
 *
 * Einheit: 80h Musteradresse, 84h Quelladresse, 88h/8Ah/8Ch Zeilenabstand - 1
 * von Muster/Quelle/Ziel, 8Fh Richtung (Bit 0 x, Bit 1 y rueckwaerts), 90h/92h
 * Umlauf von Muster/Quelle (77h = keiner, 02h = 4 Byte, eine Zeile), 98h/9Ah
 * Byte - 1 und Zeilen - 1, 9Ch Daten von der CPU (0 = keine, 1 = Farben,
 * 2 = Auswahl), 9Fh/9Eh ROP fuer Vorder- und Hintergrund, A0h Zieladresse; 31h =
 * 09h startet, 36h Bit 1/2 = beschaeftigt. Sie nimmt immer nur einen Auftrag
 * und beschneidet nicht. Bei Bilddaten startet W32 und W32i das erste Byte, W32p
 * Register 31h, dort dazu A4h/A8h Bitlage und Zeilenabstand.
 */
#ifndef W32_H
#define W32_H
#include "hw.h"
#include "line.h"

#define W32_ACL     0x0F00              /* k->acl: Seite BF000h + dies    */
/* in den letzten 4 KB des Bildspeichers */
#define W32_PG      0x1000
#define W32_PAT     0x0BF0              /* Fuellmuster                    */
#define W32_CUR     0x0C00              /* Bild des Zeigers               */

#define W32_PATCOPY 0xF0                /* ROP                            */
#define W32_PATXOR  0x5A
#define W32_SRCCOPY 0xCC
#define W32_DEST    0xAA
#define W32_ROPS(r) ((uint8_t)((r) * 0x11))        /* mit Quelle           */
#define W32_ROPP(r) ((uint8_t)(((r) & 3) * 5 | ((r) >> 2) * 0x50))  /* mit Muster */

struct w32 {
    HWREGS acl;
    HWREGS win;                         /* Fenster 0, 4 KB ab B8000h      */
    uint16_t w, h, pitch;
    uint32_t top;                       /* Stelle der letzten 4 KB        */
    uint8_t bsh;                        /* Byte je Punkt = 1 << bsh       */
    uint8_t isp;                        /* W32p                           */
    uint8_t s36, s6;                    /* w32_on                         */
    uint8_t rop;                        /* 0 = setzen, sonst verknuepfen
                                           w32_copy, _mono, _image Bild S mit
                                           D: Bit (S << 1 | D) von rop    */
    uint8_t fs, frop;                   /* Register stehen noch wie nach  */
    uint32_t fc;                        /* w32_fill mit frop und fc       */
    uint16_t mx[256];                   /* Bits fuer die Karte: 8 Punkte, */
                                        /* bei 32 Bit 4                   */
    uint8_t in[516];                    /* w32_bits: Zeile und was daraus */
    uint16_t out[260];                  /* wird; alles in einem Segment   */
};

/* rev: IMA-Register ECh >> 4 */
static void w32_id(struct w32 *k, uint8_t rev)
{
    k->isp = rev == 2 || (rev >= 5 && rev <= 7);
}
/* k->mx: die Karte nimmt zuerst Bit 0 und je Byte des Bildspeichers ein Bit */
static void w32_tab(struct w32 *k)
{
    uint16_t i, o;
    uint8_t v, b, n = k->bsh == 2 ? 4 : 8, m = (uint8_t)((1 << (1 << k->bsh)) - 1);
    for (i = 0; i < 1U << n; i++) {
        o = 0;
        for (b = 0; b < n; b++) {
            v = (uint8_t)(i >> (n - 1 - b) & 1);
            if (v)
                o |= (uint16_t)m << (b << k->bsh);
        }
        k->mx[i] = o;
    }
}
/* Modus steht schon -> 1 = damit geht es */
static int w32_adopt(struct w32 *k, uint16_t w, uint16_t h, uint16_t pitch, uint8_t bpp,
                     uint16_t kb)
{
    k->bsh = bpp == 8 ? 0 : bpp == 32 ? 2 : 1;
    if ((bpp != 8 && bpp != 15 && bpp != 16 && bpp != 32) || !w || !h ||
        pitch & ((1 << k->bsh) - 1) || pitch > 4096 || w > pitch >> k->bsh ||
        kb < 256 || kb > 4096)
        return 0;
    k->w = w;
    k->h = h;
    k->pitch = pitch;
    k->top = ((uint32_t)kb << 10) - W32_PG;
    w32_tab(k);
    return hw_mul16(pitch, h) <= k->top;    /* Platz fuer Muster/Zeiger   */
}

/* ---- Ports ------------------------------------------------------------- */

/* Register zeigen -> 1, 0 = kein passender Modus (dann nichts veraendert). Die
   Indizes 3D4h und 3CEh stellt die Huelle wieder her */
static int w32_on(struct w32 *k)
{
    k->fs = 0;
    hw_wr8(0x3BF, 0, 0x03);             /* Tseng-Schluessel: erweiterte   */
    hw_wr8(0x3D8, 0, 0xA0);             /* Register frei                  */
    hw_wr8(0x3D4, 0, 0x36);
    k->s36 = hw_rd8(0x3D5, 0);
    hw_wr8(0x3CE, 0, 6);
    k->s6 = hw_rd8(0x3CF, 0);
    if ((k->s36 & 0x10) || !(k->s6 & 1))        /* linear oder Text       */
        return 0;
    if ((k->s6 & 0x0C) != 0x04)
        hw_wr8(0x3CF, 0, (k->s6 & ~0x0C) | 0x04);
    if (!(k->s36 & 0x08))
        hw_wr8(0x3D5, 0, k->s36 | 0x08);
    return 1;
}
static void w32_off(struct w32 *k)
{
    hw_wr8(0x3D4, 0, 0x36);
    hw_wr8(0x3D5, 0, k->s36);
    hw_wr8(0x3CE, 0, 6);
    hw_wr8(0x3CF, 0, k->s6);
}

/* ---- 2D-Einheit (Register gezeigt) ------------------------------------- */

static int w32_busy(struct w32 *k)
{
    return hm_rd8(k->acl, 0x36) & 6;
}
/* antwortet sie? */
static int w32_alive(struct w32 *k)
{
    uint8_t t = hm_rd8(k->acl, 0x00), v;
    hm_wr8(k->acl, 0x00, t ^ 0x50);
    v = hm_rd8(k->acl, 0x00);
    hm_wr8(k->acl, 0x00, t);
    return v == (uint8_t)(t ^ 0x50);
}
/* Grundstellung, einmal je Modus; die Einheit muss stehen. 32h Bit 0: sie haelt
   die CPU an, wenn Bilddaten schneller kommen, als sie zeichnet - ohne das
   gehen auf der echten Karte welche verloren. 34h Bit 2: Ausweg aus einer
   Verklemmung (X.Org tseng, MIT) */
static void w32_init(struct w32 *k)
{
    hm_wr8(k->acl, 0x35, 0x0E);
    hm_wr8(k->acl, 0x34, 0x04);
    hm_wr8(k->acl, 0x35, 0);
    hm_wr8(k->acl, 0x9D, 0);
    hm_wr8(k->acl, 0x32, 0x01);
}
/* Fenster 0 zeigt die letzten 4 KB. Nur, wenn die Einheit steht */
static void w32_win(struct w32 *k)
{
    hm_wr8(k->acl, 0x13, 0);
    hm_wr32(k->acl, 0x00, k->top);
}
static uint32_t w32_at(struct w32 *k, uint16_t x, uint16_t y)
{
    return hw_mul16(y, k->pitch) + ((uint32_t)x << k->bsh);
}
/* Farbe in das Muster nr (0, 1), vorher w32_win */
static void w32_col(struct w32 *k, uint8_t nr, uint32_t c)
{
    if (!k->bsh) {
        c &= 0xFF;
        c |= c << 8;
    }
    if (k->bsh < 2)
        c = (c & 0xFFFFUL) | c << 16;
    hm_wr32(k->win, W32_PAT + (nr << 2), c);
}
/* data: 9Ch; pat/src: Umlauf. Die Einheit muss stehen; bei data != 0 gehen
   danach die Daten zeilenweise ab dem Anfang nach k->win */
static void w32_run(struct w32 *k, uint8_t dir, uint8_t data, uint8_t pw, uint8_t sw,
                    uint8_t rop, uint8_t bg, uint32_t pat, uint32_t src, uint32_t dst,
                    uint16_t bytes, uint16_t rows)
{
    HWREGS a = k->acl;
    uint16_t n = k->pitch - 1;
    uint8_t isp = k->isp;
    k->fs = 0;
    hm_wr8(a, 0x30, 0);
    hm_wr32(a, 0x80, pat);
    hm_wr32(a, 0x84, src);
    hm_wr16(a, 0x88, n);
    hm_wr16(a, 0x8A, n);
    hm_wr16(a, 0x8C, n);
    hm_wr8(a, 0x8E, 0);            /* Zaehler in Byte                */
    hm_wr8(a, 0x8F, dir);
    hm_wr8(a, 0x90, pw);
    hm_wr8(a, 0x92, sw);
    hm_wr16(a, 0x98, bytes - 1);
    hm_wr16(a, 0x9A, rows - 1);
    hm_wr8(a, 0x9C, data);
    hm_wr8(a, 0x9D, 0);
    hm_wr8(a, 0x9E, bg);
    hm_wr8(a, 0x9F, rop);
    if (data && isp) {               /* Bitlage am Zeilenanfang immer 0 */
        hm_wr32(a, 0xA4, 0UL);
        hm_wr16(a, 0xA8, 0x0FFF);
    }
    hm_wr32(a, 0xA0, dst);
    if (!data || isp)
        hm_wr8(a, 0x31, 0x09);     /* los                            */
    if (data) {                         /* Fenster 0 nimmt jetzt Daten;   */
        hm_wr32(a, 0x00, dst);     /* W32 und W32i starten damit     */
        hm_wr8(a, 0x13, 1);
    }
}
/* Die Karte behaelt ihre Register: fuer die naechste Flaeche genuegen
   Farbe, Groesse und Ziel (auf ISA kostet jeder Zugriff, X.Org tseng macht es
   ebenso). Wer die Register zwischendurch selbst schreibt, setzt k->fs = 0 */
static void w32_fill(struct w32 *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                     uint32_t c, uint8_t rop)
{
    HWREGS a = k->acl;
    if (k->fs && k->frop == rop) {
        if (k->fc != c)
            w32_col(k, 0, k->fc = c);
        hm_wr16(a, 0x98, (w << k->bsh) - 1);
        hm_wr16(a, 0x9A, h - 1);
        hm_wr32(a, 0xA0, w32_at(k, x, y));
        hm_wr8(a, 0x31, 0x09);
        return;
    }
    w32_win(k);
    w32_col(k, 0, c);
    w32_run(k, 0, 0, 0x02, 0x77, rop, rop, k->top + W32_PAT, 0, w32_at(k, x, y),
            w << k->bsh, h);
    k->fs = 1;
    k->fc = c;
    k->frop = rop;
}
static uint8_t w32_src(struct w32 *k)
{
    return k->rop ? W32_ROPS(k->rop) : W32_SRCCOPY;
}
static void w32_copy(struct w32 *k, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                     uint16_t w, uint16_t h)
{
    uint8_t dir = sy < dy ? 2 : sy == dy && sx < dx ? 1 : 0;
    uint16_t n = w << k->bsh;
    uint32_t s, d;
    if (dir == 2) {                     /* nach unten: von unten          */
        sy += h - 1;
        dy += h - 1;
    }
    s = w32_at(k, sx, sy);
    d = w32_at(k, dx, dy);
    if (dir == 1) {                     /* nach rechts in der Zeile       */
        s += n - 1;
        d += n - 1;
    }
    w32_run(k, dir, 0, 0x77, 0x77, w32_src(k), w32_src(k), s, s, d, n, h);
}
/* Schraege Linie ganz im Bild (line.h) -> 0 = geht nicht: nur der W32p kann es,
   Strecken bis 2047 Punkte (Register zu 12 Bit) und Zeilen bis 4096 Byte.
   8Fh Bit 7 = Linie, 5 = Abweichung aus AAh, 2 = Hauptrichtung x; AC/AEh
   Strecken; die Zaehler gelten je Richtung, der der Nebenrichtung ist offen.
   Nach links beginnt ein Punkt mit seinem letzten Byte (X.Org tseng) */
static int w32_bres(struct w32 *k, const struct hw_line HWPTR l, uint32_t c, uint8_t rop)
{
    HWREGS a = k->acl;
    uint8_t b = (uint8_t)((1 << k->bsh) - 1), v = l->fl & LN_LEFT ? b : 0;
    uint16_t p = k->pitch - 1, n = l->n - 1;
    if (!k->isp || l->ad > 4095 || (l->fl & LN_YMAJ ? n > 0xFFE : n > 0xFFE >> k->bsh))
        return 0;
    k->fs = 0;
    w32_win(k);
    w32_col(k, 0, c);
    hm_wr8(a, 0x30, 0);
    hm_wr32(a, 0x80, k->top + W32_PAT + v);
    hm_wr32(a, 0x84, 0UL);
    hm_wr16(a, 0x88, p);
    hm_wr16(a, 0x8A, p);
    hm_wr16(a, 0x8C, p);
    hm_wr8(a, 0x8E, b << 4);            /* zaehlt in Punkten              */
    hm_wr8(a, 0x8F, 0xA0 | (l->fl & LN_YMAJ ? 0 : 4) | (l->fl & LN_UP ? 2 : 0) |
                    (l->fl & LN_LEFT ? 1 : 0));
    hm_wr8(a, 0x90, 0x02);
    hm_wr8(a, 0x92, 0x77);
    hm_wr16(a, 0x98, l->fl & LN_YMAJ ? 0xFFF : n << k->bsh);
    hm_wr16(a, 0x9A, l->fl & LN_YMAJ ? n : 0xFFF);
    hm_wr8(a, 0x9C, 0);
    hm_wr8(a, 0x9D, 0);
    hm_wr8(a, 0x9E, rop);
    hm_wr8(a, 0x9F, rop);
    hm_wr16(a, 0xAA, (uint16_t)(l->e + (int16_t)l->ad));
    hm_wr32(a, 0xAC, (uint32_t)l->ad << 16 | l->ai);
    hm_wr32(a, 0xA0, w32_at(k, l->x, l->y) + v);
    hm_wr8(a, 0x31, 0x09);
    return 1;
}
/* Einfarbig, 1 = fg; danach je Zeile w32_bits. Je Byte des Bildspeichers waehlt
   ein Bit das Muster fg oder bg */
static void w32_mono(struct w32 *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                     uint32_t fg, uint32_t bg, uint8_t trans)
{
    w32_win(k);
    w32_col(k, 0, fg);
    w32_col(k, 1, bg);
    w32_run(k, 0, 2, 0x02, 0x02, k->rop ? W32_ROPP(k->rop) : W32_PATCOPY,
            trans ? W32_DEST : w32_src(k),
            k->top + W32_PAT, k->top + W32_PAT + 4, w32_at(k, x, y), w << k->bsh, h);
}
/* w Punkte ab Bit o der Zeile s (st Byte, links = Bit 7). Erst in den Speicher
   von k holen: so bleibt es bei einem Segment, das spart in Ring 3 viel */
static void w32_bits(struct w32 *k, const uint8_t HWPTR s, uint16_t st, uint16_t o, uint16_t w)
{
    HWREGS d = k->win;
    const uint8_t *q = k->in;
    uint16_t *z = k->out;
    uint8_t sh = (uint8_t)(o & 7), v;
    uint16_t n = (w + 7) >> 3, m = ((w << k->bsh) + 7) >> 3, i;
    o >>= 3;
    st -= o;
    i = sh && n < st ? n + 1 : n;
    k->in[n] = 0;
    hm_copy((HWMEM)k->in, (const HWMEM)(s + o), i);
    if (k->bsh == 2) {
        for (i = 0; i < n; i++) {
            v = q[i];
            if (sh)
                v = (uint8_t)(v << sh | q[i + 1] >> (8 - sh));
            *z++ = k->mx[v >> 4];
            *z++ = k->mx[v & 15];
        }
    } else if (k->bsh) {
        if (sh)
            for (i = 0; i < n; i++)
                *z++ = k->mx[(uint8_t)(q[i] << sh | q[i + 1] >> (8 - sh))];
        else
            for (i = 0; i < n; i++)
                *z++ = k->mx[q[i]];
    } else {
        uint8_t *y = (uint8_t *)z;
        for (i = 0; i < n; i++) {
            v = q[i];
            if (sh)
                v = (uint8_t)(v << sh | q[i + 1] >> (8 - sh));
            *y++ = (uint8_t)k->mx[v];
        }
    }
    hm_outs32(d, k->out, m >> 2);
    q = (const uint8_t *)k->out;
    for (i = m & ~3; i < m; i++)
        hm_wr8(d, i, q[i]);
}
/* Farbbild; danach je Zeile w32_line mit w Punkten */
static void w32_image(struct w32 *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    w32_run(k, 0, 1, 0x77, 0x77, w32_src(k), w32_src(k), k->top + W32_PAT,
            k->top + W32_PAT, w32_at(k, x, y), w << k->bsh, h);
}
static void w32_line(struct w32 *k, const uint8_t HWPTR s, uint16_t w)
{
    uint16_t n = w << k->bsh, i = n & ~3;
    hm_outs32(k->win, s, n >> 2);
    for (; i < n; i++)
        hm_wr8(k->win, i, s[i]);
}
/* ein Auftrag wartet noch auf Daten: Fuellbyte schicken. Danach, wenn er immer
   noch haengt, w32_stop */
static void w32_feed(struct w32 *k)
{
    hm_wr8(k->win, 0, 0);
}
static void w32_stop(struct w32 *k)
{
    k->fs = 0;
    hm_wr8(k->acl, 0x30, 0x10);
    hm_wr8(k->acl, 0x30, 0);
    hm_wr8(k->acl, 0x13, 0);
}

#endif
