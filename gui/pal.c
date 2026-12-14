/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Systempalette fuer den 256-Farben-Betrieb.
 *
 * Wie der Palettenmanager von Windows 3.x: die Grundfarben 0-15 und 255
 * (Weiss) stehen fest, die Plaetze 16-254 vergibt RealizePalette an die
 * Palette des Vordergrunds (PC_RESERVED/PC_NOCOLLAPSE immer eigener Platz,
 * sonst erst eine gleiche Farbe suchen), der Rest behaelt seine Farbe.
 * AnimatePalette schreibt reservierte Plaetze direkt in den DAC. Solange
 * nichts realisiert ist (pal_live 0), gilt die feste Palette aus gdi.c
 * (pal_def: Grundfarben, 6x6x6-Wuerfel, Grau).
 *
 * Modell large mit -zc -zt0 -zdp wie g16x.c (nichts in DGROUP).
 */
#include "gui.h"

#define NPAL 8                          /* wie gdi.c                    */
#define FREE0 (sys_pal_use == 2 ? 1 : 16)  /* SYSPAL_NOSTATIC: 1-254 */
#define FREE1 254
WORD __far sys_pal_use = 1;             /* SetSystemPaletteUse (g16x.c) */

DWORD __far sysp[256];                  /* Systempalette (RGB)          */
BYTE  __far pal_live;                   /* sysp gilt                    */
HDC   __far pal_cur;                    /* DC der laufenden Zeichnung   */
static BYTE sres[256];                  /* Platz reserviert (Animation) */
static BYTE lmap[NPAL][256];            /* logisch -> System            */
static BYTE lok[NPAL];                  /* lmap gilt                    */
static signed char pfg = -1;            /* im Vordergrund realisiert    */
static int fgt = -2;                    /* ... von diesem Task          */

static DWORD ergb(const BYTE FAR *e)
{
    return (DWORD)e[0] | ((DWORD)e[1] << 8) | ((DWORD)e[2] << 16);
}
static long cdist(DWORD a, DWORD b)
{
    int dr = (int)(a & 0xFF) - (int)(b & 0xFF);
    int dg = (int)((a >> 8) & 0xFF) - (int)((b >> 8) & 0xFF);
    int db = (int)((a >> 16) & 0xFF) - (int)((b >> 16) & 0xFF);
    return (long)dr * dr + (long)dg * dg + (long)db * db;
}
/* Platz der Systempalette fuer rgb: gleiche Farbe (zuerst nicht
   reservierte - WinG malt mit Identitaetspaletten aus PC_RESERVED-
   Eintraegen und setzt dafuer die DIB-Farben auf die animierten),
   sonst die naechste, reservierte Plaetze ausgenommen */
static BYTE near_in(const DWORD FAR *t, DWORD rgb)
{
    WORD i, best = 0, r = 256;
    long bd = 0x7FFFFFFFL, d;
    for (i = 0; i < 256; i++)
        if (t[i] == rgb) {
            if (!sres[i])
                return (BYTE)i;
            if (r == 256)
                r = i;
        }
    if (r < 256)
        return (BYTE)r;
    for (i = 0; i < 256; i++) {
        if (sres[i] && i)
            continue;
        d = cdist(rgb, t[i]);
        if (d < bd) { bd = d; best = i; }
    }
    return (BYTE)best;
}
BYTE pal_near(DWORD rgb) { return near_in(sysp, rgb & 0xFFFFFFUL); }

/* zurueck auf die feste Palette (Moduswechsel), ohne DAC */
void pal_clear(void)
{
    WORD i;
    pal_live = 0;
    pfg = -1;
    for (i = 0; i < 256; i++) {
        sysp[i] = pal_def((BYTE)i);
        sres[i] = 0;
    }
    for (i = 0; i < NPAL; i++)
        lok[i] = 0;
}

WORD pal_map(WORD j, WORD k)
{
    return j < NPAL && lok[j] ? lmap[j][k & 0xFF] : 0xFFFF;
}

/* Palette j (n Eintraege e) realisieren; Zahl der geaenderten Plaetze */
WORD pal_realize(WORD j, BYTE FAR *e, WORD n, BYTE bg)
{
    static DWORD ns[256];
    static BYTE nres[256], used[256];
    WORD k, s, nxt = FREE0, chg = 0, lo = 256, hi = 0;
    if (j >= NPAL)
        return 0;
    if (n > 256)
        n = 256;
    if (!pal_live)
        pal_clear();
    if (bg) {                           /* Hintergrund: nur abbilden    */
        /* haelt die Palette die Systempalette schon (zuletzt im
           Vordergrund realisiert), behalten ihre PC_RESERVED-Eintraege
           ihre Plaetze wie unter Windows - Winfract waehlt die Palette
           zum Farbrotieren als Hintergrund und ruft danach
           AnimatePalette; vorher landeten die Eintraege auf den festen
           Farben und das Bild wurde grau */
        BYTE own = (signed char)j == pfg && lok[j];
        for (k = 0; k < n; k++) {
            BYTE f = e[k * 4 + 3];
            if (f & 2)
                lmap[j][k] = e[k * 4];
            else if (!(own && (f & 1) && sres[lmap[j][k]]))
                lmap[j][k] = near_in(sysp, ergb(e + k * 4));
        }
        lok[j] = 1;
        return 0;
    }
    for (s = 0; s < 256; s++) {
        ns[s] = sysp[s];
        nres[s] = 0;
        used[s] = (BYTE)(s < FREE0 || s > FREE1);
    }
    for (k = 0; k < n; k++) {
        BYTE f = e[k * 4 + 3];
        DWORD c = ergb(e + k * 4);
        if (f & 2) {                    /* PC_EXPLICIT: Hardware-Nummer */
            lmap[j][k] = e[k * 4];
            continue;
        }
        if (!(f & 5)) {                 /* gleiche Farbe schon belegt?  */
            for (s = 0; s < 256; s++)
                if (used[s] && !nres[s] && ns[s] == c)
                    break;
            if (s < 256) {
                lmap[j][k] = (BYTE)s;
                continue;
            }
        }
        while (nxt <= FREE1 && used[nxt])
            nxt++;
        if (nxt > FREE1) {              /* voll: naechste belegte Farbe */
            long bd = 0x7FFFFFFFL, d;
            WORD b = 0;
            for (s = 0; s < 256; s++)
                if (used[s] && !nres[s] && (d = cdist(c, ns[s])) < bd) {
                    bd = d; b = s;
                }
            lmap[j][k] = (BYTE)b;
            continue;
        }
        ns[nxt] = c;
        used[nxt] = 1;
        nres[nxt] = (BYTE)(f & 1);
        lmap[j][k] = (BYTE)nxt;
    }
    for (s = 0; s < 256; s++) {
        sres[s] = nres[s];
        if (ns[s] != sysp[s]) {
            sysp[s] = ns[s];
            chg++;
            if (s < lo) lo = s;
            hi = s;
        }
    }
    lok[j] = 1;
    pfg = (signed char)j;
    fgt = cur_task;
    pal_live = 1;
    gdi_dac(lo < 256 ? lo : 0, lo < 256 ? hi - lo + 1 : 0);
    return chg;
}

/* AnimatePalette: Eintraege start..start+n-1 von Palette j mit PC_RESERVED
   aus q uebernehmen; ist sie realisiert (dev), sofort in den DAC */
void pal_anim(WORD j, BYTE FAR *e, WORD start, WORD n, const BYTE FAR *q, BYTE dev)
{
    WORD k, s, lo = 256, hi = 0;
    for (k = 0; k < n; k++) {
        BYTE FAR *o = e + (start + k) * 4;
        if (!(o[3] & 1))                /* PC_RESERVED                  */
            continue;
        o[0] = q[k * 4]; o[1] = q[k * 4 + 1]; o[2] = q[k * 4 + 2];
        if (!dev || j >= NPAL || (signed char)j != pfg || !lok[j])
            continue;
        s = lmap[j][start + k];
        if (!sres[s])
            continue;
        sysp[s] = ergb(o);
        if (s < lo) lo = s;
        if (s > hi) hi = s;
    }
    if (lo < 256)
        gdi_dac(lo, hi - lo + 1);
}

/* Palette j geloescht: war sie im Vordergrund, feste Palette zurueck.
   1 = Systempalette geaendert (alles neu zeichnen) */
int pal_drop(WORD j)
{
    if (j >= NPAL)
        return 0;
    lok[j] = 0;
    if ((signed char)j != pfg)
        return 0;
    pal_clear();
    gdi_dac(0, 256);
    return 1;
}

/* Task endet (krnl.c task_reap): hatte er die Systempalette, zurueck auf
   die feste und SYSPAL_STATIC */
void pal_task_end(int t)
{
    if (t != fgt)
        return;
    fgt = -2;
    sys_pal_use = 1;
    if (pfg < 0)
        return;
    pal_clear();
    gdi_dac(0, 256);
    user_palchg(0);
}
