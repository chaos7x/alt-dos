/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Systempalette fuer den 256-Farben-Betrieb.
 *
 * Wie der Palettenmanager von Windows 3.1 (gemessen, R_PAL8.LOG): nach
 * aussen (Windows-Plaetze w) 20 feste Farben an 0-9 und 246-255, freie
 * Plaetze 10-245 (SYSPAL_NOSTATIC: 1-254). Die Karte (Plaetze h) behaelt
 * den Aufbau aus gdi.c (pal_def: Grundfarben 0-15, 6x6x6-Wuerfel ab 16,
 * Grau, die vier Zusatzfarben 251-254, 255 Weiss); pal_w2h/pal_h2w bilden beides
 * aufeinander ab (Entscheidung des Nutzers, 14.12.2026: Windows-Plaetze,
 * der Wuerfel bleibt in den freien Plaetzen, bis eine Palette sie nimmt).
 * Die Karte hat zwei Weiss (15 und 255, UND-Masken brauchen 255), daher
 * fehlt ein freier Platz: Windows-Platz 245 bleibt Weiss.
 * RealizePalette vergibt freie Plaetze in Windows-Reihenfolge, im Vorder-
 * und im Hintergrund (PC_RESERVED/PC_NOCOLLAPSE immer eigener Platz,
 * sonst erst eine gleiche Farbe suchen); belegte Plaetze bleiben belegt,
 * auch wenn die Palette geloescht wird. Reicht es im Vordergrund nicht,
 * faengt die Vergabe von vorn an (der Vordergrund hat Vorrang), im
 * Hintergrund gilt dann die naechste Farbe. Rueckgabe wie Windows: Zahl
 * der Eintraege, deren Platz sich geaendert hat. AnimatePalette schreibt
 * reservierte Plaetze direkt in den DAC. Solange nichts realisiert ist
 * (pal_live 0), gilt die feste Palette.
 *
 * Modell large mit -zc -zt0 -zdp wie g16x.c (nichts in DGROUP).
 */
#include "gui.h"

#define NPAL 64                         /* wie gdi.c                    */
#define WFREE0 (sys_pal_use == 2 ? 1 : 10)  /* freie Windows-Plaetze     */
#define WFREE1 (sys_pal_use == 2 ? 254 : 245)
WORD __far sys_pal_use = 1;             /* SetSystemPaletteUse (g16x.c) */

DWORD __far sysp[256];                  /* Systempalette (RGB, Plaetze h) */
BYTE  __far pal_live;                   /* sysp gilt                    */
BYTE  __far pal_syschg;                 /* letztes Realisieren aenderte den DAC */
HDC   __far pal_cur;                    /* DC der laufenden Zeichnung   */
static BYTE sres[256];                  /* reserviert (Animation) fuer Palette n-1 */
static BYTE sused[256];                 /* freier Platz vergeben        */
static WORD lm_sel;                     /* logisch -> System (h), NPAL x 256 */
#define lmap(j) ((BYTE FAR *)MKFP(lm_sel, (j) << 8))
static BYTE lok[NPAL];                  /* lmap gilt                    */
static signed char pfg = -1;            /* im Vordergrund realisiert    */
static int fgt = -2;                    /* ... von diesem Task          */
/* letztes Realisieren aenderte nichts: dasselbe noch einmal aendert auch
   nichts (Filme und Spiele rufen RealizePalette je Bild, und die Suche
   geht je Eintrag ueber 256 Plaetze). pal_touch: Eintraege geaendert */
static struct { BYTE ok, bg; WORD j, n; } __far rz;
int desk_slot(void);                    /* user2.c */
void desk_to(BYTE to);
WORD __far pal_gen = 1;                 /* Stand der Paletten (GetNearestPaletteIndex) */
void pal_touch(void) { rz.ok = 0; pal_gen++; }

/* Windows-Platz <-> Platz der Karte: 0-7 gleich, 8/9 -> 251/252,
   10-244 -> 16-250, 245 -> 255, 246/247 -> 253/254, 248-255 -> 8-15 */
BYTE pal_w2h(BYTE w)
{
    if (w < 8) return w;
    if (w == 8) return 251;
    if (w == 9) return 252;
    if (w <= 244) return (BYTE)(w + 6);
    if (w == 245) return 255;
    if (w == 246) return 253;
    if (w == 247) return 254;
    return (BYTE)(w - 240);
}
BYTE pal_h2w(BYTE h)
{
    if (h < 8) return h;
    if (h < 16) return (BYTE)(h + 240);
    if (h <= 250) return (BYTE)(h - 6);
    if (h == 251) return 8;
    if (h == 252) return 9;
    if (h == 253) return 246;
    if (h == 254) return 247;
    return 245;
}
/* fester Platz (nach der Einstellung SetSystemPaletteUse) */
static BYTE is_stat(WORD h)
{
    BYTE w = pal_h2w((BYTE)h);
    if (h == 255)                       /* bleibt Weiss (UND-Masken): der */
        return 1;                       /* letzte freie Platz 245 fehlt   */
    return w < WFREE0 || w > WFREE1;
}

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
    rz.ok = 0;
    pal_live = 0;
    pfg = -1;
    for (i = 0; i < 256; i++) {
        sysp[i] = pal_def((BYTE)i);
        sres[i] = 0;
        sused[i] = 0;
    }
    for (i = 0; i < NPAL; i++)
        lok[i] = 0;
}

WORD pal_map(WORD j, WORD k)
{
    return j < NPAL && lok[j] ? lmap(j)[k & 0xFF] : 0xFFFF;
}

/* Palette j (n Eintraege e) realisieren; Zahl der Eintraege, deren Platz
   sich geaendert hat (Windows 3.1) */
WORD pal_realize(WORD j, BYTE FAR *e, WORD n, BYTE bg)
{
    static DWORD ns[256];
    static BYTE nres[256], nused[256], nmap[256], st[256];
    WORD k, s, w, chg = 0, lo = 256, hi = 0, pass = 0, w0, w1;
    BYTE own;
    if (j >= NPAL || (!lm_sel && !(lm_sel = seg_new(NPAL * 256))))
        return 0;
    if (n > 256)
        n = 256;
    if (rz.ok && rz.j == j && rz.n == n && rz.bg == bg) {
        if (!bg)
            fgt = cur_task;
        pal_syschg = 0;
        return 0;
    }
    if (!pal_live)
        pal_clear();
    /* PC_RESERVED-Eintraege behalten ihre Plaetze wie unter Windows, solange
       sie noch dieser Palette gehoeren, auch im Hintergrund: Winfract und
       die Kurzuebersicht von PowerPoint 4 waehlen ihre Palette so. Letztere
       bekam bei jedem Realisieren neue Plaetze, bis alle belegt waren (alles
       schwarz), und jede Aenderung schickte WM_PALETTECHANGED (31.12.2026) */
    own = lok[j];
    w0 = WFREE0;
    w1 = WFREE1;
    for (s = 0; s < 256; s++)
        st[s] = is_stat(s);
again:
    for (s = 0; s < 256; s++) {
        ns[s] = sysp[s];
        nres[s] = pass ? 0 : sres[s];
        nused[s] = pass || st[s] ? 0 : sused[s];
    }
    w = w0;
    for (k = 0; k < n; k++) {
        BYTE f = e[k * 4 + 3];
        DWORD c = ergb(e + k * 4);
        if (f & 2) {                    /* PC_EXPLICIT: Windows-Platz   */
            nmap[k] = pal_w2h(e[k * 4]);
            continue;
        }
        if (own && (f & 1) && !pass && sres[s = lmap(j)[k]] == (BYTE)(j + 1)) {
            nmap[k] = (BYTE)s;
            ns[s] = c;                  /* SetPaletteEntries seitdem     */
            continue;
        }
        if (!(f & 5)) {                 /* gleiche Farbe schon belegt?  */
            for (s = 0; s < 256; s++)
                if ((st[s] || nused[s]) && !nres[s] && ns[s] == c)
                    break;
            if (s < 256) {
                nmap[k] = (BYTE)s;
                continue;
            }
        }
        while (w <= w1 && (nused[pal_w2h((BYTE)w)] || st[pal_w2h((BYTE)w)]))
            w++;
        if (w > w1) {
            long bd = 0x7FFFFFFFL, d;
            WORD b = 0;
            if (!bg && !pass) {         /* Vordergrund: von vorn        */
                pass = 1;
                goto again;
            }
            for (s = 0; s < 256; s++)   /* naechste belegte Farbe       */
                if ((st[s] || nused[s]) && !nres[s] && (d = cdist(c, ns[s])) < bd) {
                    bd = d; b = s;
                }
            nmap[k] = (BYTE)b;
            continue;
        }
        s = pal_w2h((BYTE)w);
        ns[s] = c;
        nused[s] = 1;
        nres[s] = f & 1 ? (BYTE)(j + 1) : 0;
        nmap[k] = (BYTE)s;
    }
    /* Der Desktop zieht um, bevor sein Platz eine andere Farbe bekommt:
       auf den letzten freien, sonst (oder wenn es dann eine naehere gibt)
       auf den Platz, den rgb2c danach waehlt; der wird vorab geladen    */
    if ((k = desk_slot()) < 256 && ns[k] != sysp[k]) {
        DWORD c = GetSysColor(1) & 0xFFFFFFUL;
        long bd = 0x7FFFFFFFL, d;
        WORD b = 0;
        pal_live = 1;                   /* gdi_dac liest sonst pal_def   */
        for (s = 0; s < 256; s++)
            if (!nres[s] && (d = cdist(c, ns[s])) < bd) {
                bd = d; b = s;
            }
        if (cdist(c, sysp[k]) < bd)
            for (w = w1; w >= w0; w--) {
                s = pal_w2h((BYTE)w);
                if (!st[s] && !nused[s] && !nres[s]) {
                    ns[s] = sysp[k];
                    b = s;
                    break;
                }
            }
        if (ns[b] != sysp[b]) {
            sysp[b] = ns[b];
            gdi_dac(b, 1);
        }
        desk_to((BYTE)b);
    }
    for (k = 0; k < n; k++) {
        if (!lok[j] || lmap(j)[k] != nmap[k])
            chg++;
        lmap(j)[k] = nmap[k];
    }
    for (s = 0; s < 256; s++) {
        sres[s] = nres[s];
        sused[s] = nused[s];
        if (ns[s] != sysp[s]) {
            sysp[s] = ns[s];
            if (s < lo) lo = s;
            hi = s;
        }
    }
    lok[j] = 1;
    if (!bg) {
        pfg = (signed char)j;
        fgt = cur_task;
    }
    pal_live = 1;
    pal_syschg = lo < 256;
    if (lo < 256)
        gdi_dac(lo, hi - lo + 1);
    rz.ok = !chg && !pal_syschg;
    rz.j = j;
    rz.n = n;
    rz.bg = bg;
    return chg;
}

/* AnimatePalette: Eintraege start..start+n-1 von Palette j mit PC_RESERVED
   aus q uebernehmen; ist sie realisiert (dev), sofort in den DAC */
void pal_anim(WORD j, BYTE FAR *e, WORD start, WORD n, const BYTE FAR *q, BYTE dev)
{
    WORD k, s, lo = 256, hi = 0;
    rz.ok = 0;
    for (k = 0; k < n; k++) {
        BYTE FAR *o = e + (start + k) * 4;
        if (!(o[3] & 1))                /* PC_RESERVED                  */
            continue;
        o[0] = q[k * 4]; o[1] = q[k * 4 + 1]; o[2] = q[k * 4 + 2];
        if (!dev || j >= NPAL || !lok[j])
            continue;
        s = lmap(j)[start + k];
        if (!sres[s])
            continue;
        sysp[s] = ergb(o);
        if (s < lo) lo = s;
        if (s > hi) hi = s;
    }
    if (lo < 256)
        gdi_dac(lo, hi - lo + 1);
}

/* Palette j geloescht: ihre Plaetze bleiben belegt (Windows 3.1, R_PAL8
   Anim.Sys.vorn); 1 = alles neu zeichnen */
int pal_drop(WORD j)
{
    if (j >= NPAL)
        return 0;
    rz.ok = 0;
    lok[j] = 0;
    if ((signed char)j == pfg)
        pfg = -1;
    return 0;
}

/* SetSystemPaletteUse: zurueck auf SYSPAL_STATIC stellt die festen
   Farben wieder her (freie Plaetze behalten ihre Farben) */
void pal_setuse(WORD u)
{
    WORD s, o = sys_pal_use;
    sys_pal_use = u;
    rz.ok = 0;
    if (u != 1 || o == 1 || !pal_live)
        return;
    for (s = 0; s < 256; s++)
        if (is_stat(s)) {
            sysp[s] = pal_def((BYTE)s);
            sres[s] = 0;
            sused[s] = 0;
        }
    gdi_dac(0, 256);
}

/* Task endet (krnl.c task_reap): hatte er die Systempalette, zurueck auf
   die feste und SYSPAL_STATIC */
void pal_task_end(int t)
{
    if (t != fgt)
        return;
    fgt = -2;
    sys_pal_use = 1;
    if (!pal_live)
        return;
    pal_clear();
    gdi_dac(0, 256);
    user_palchg(0);
}
