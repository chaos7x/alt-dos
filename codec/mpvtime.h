/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * mpvtime.h - MPEG-1-Video: Kopfdaten und Bildnummern, gemeinsam fuer
 * Dateileser (codec/rd/mpeg.c) und Dekoder (codec/mpeg1/): Beide muessen
 * jedes Bild gleich zaehlen, sonst haelt der Film neben der Stelle an.
 *
 * Bildnummer = Platz in Zeigefolge ab dem Anfang des Films. Sie kommt aus dem
 * Zeitstempel des Bildes, ohne ihn aus der "temporal reference": in einer
 * Bildgruppe zaehlt sie die Bilder in Zeigefolge.
 */
#ifndef MPVTIME_H
#define MPVTIME_H

struct mpvt {
    cod_u32 rn, rtr;                    /* letztes Bild: Nummer, Referenz    */
    cod_u32 end;                        /* hoechste Nummer + 1               */
};
#ifndef MPV_FAR
#define MPV_FAR
#endif
static void mpv_reset(struct mpvt MPV_FAR *t, cod_u32 n)
{
    t->rn = t->end = n;
    t->rtr = 0;
}
static void mpv_gop(struct mpvt MPV_FAR *t)     /* neue Bildgruppe           */
{
    t->rn = t->end;
    t->rtr = 0;
}
/* Bild mit Referenz tr; pts != 0: seine Nummer ist n */
static cod_u32 mpv_pic(struct mpvt MPV_FAR *t, unsigned tr, int pts, cod_u32 n)
{
    cod_u32 d = (tr - t->rtr) & 1023;
    if (!pts)
        n = d < 512 ? t->rn + d : t->rn - (1024 - d);
    t->rn = n;
    t->rtr = tr;
    if ((n + 1 - t->end) & 0x80000000UL)
        ;
    else
        t->end = n + 1;
    return n;
}

/* Bildrate je Kennzahl 1..8 */
static cod_u32 mpv_fnum(unsigned c)
{
    return c == 1 ? 24000UL : c == 2 ? 24 : c == 4 ? 30000UL : c == 5 ? 30 :
           c == 6 ? 50 : c == 7 ? 60000UL : c == 8 ? 60 : 25;
}
static cod_u32 mpv_fden(unsigned c)
{
    return c == 1 || c == 4 || c == 7 ? 1001 : 1;
}
/* Punkt: Hoehe durch Breite * 10000 */
static cod_u32 mpv_aspect(unsigned c)
{
    return c == 2 ? 6735 : c == 3 ? 7031 : c == 4 ? 7615 : c == 5 ? 8055 : c == 6 ? 8437 :
           c == 7 ? 8935 : c == 8 ? 9157 : c == 9 ? 9815 : c == 10 ? 10255 : c == 11 ? 10695 :
           c == 12 ? 10950 : c == 13 ? 11575 : c == 14 ? 12015 : 10000;
}
#endif
