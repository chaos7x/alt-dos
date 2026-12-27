/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - TrueType-Rasterer (gui/ttf.c) */
#ifndef TTF_H
#define TTF_H
struct ttm {                    /* Masse einer verwirklichten Schrift   */
    short height, asc, desc, intlead, extlead, avgw, maxw;
};
struct ttg {                    /* ein Zeichen im Speicher              */
    WORD  off;                  /* Bitmap im Segment der Schrift        */
    BYTE  w, h;                 /* Punkte; Zeilen zu (w+7)/8 Bytes      */
    short xo, yo;               /* links oben relativ zu Stift/Grundlinie */
    BYTE  adv, ok;
};
void  tt_scan(void);
extern WORD __far tm_gen;       /* erhoeht: gemerkte Font-Griffe ungueltig */
int   tt_memo(WORD f, short a, short b, WORD p);  /* Schrift zum Font-Griff, -1 nicht gemerkt */
void  tt_memo_set(WORD f, short a, short b, WORD p, int r);
void  tt_idle(void);            /* gemerkte Schriftliste pruefen (Leerlauf) */
void  tt_end(void);             /* Ende: Zeichen sichern (GLYPHS.DAT) */
extern BYTE __far tt_nurmass;   /* 1: tt_realize richtet nur die Masse ein (EnumFonts) */
int   tt_nface(void);
LPCSTR tt_facename(int i);
BYTE  tt_facestyle(int i);      /* Bit 0 fett, 1 kursiv, 4 feste Breite, 5 Symbol */
int   tt_find(LPCSTR fam, BYTE style);
LPCSTR tt_alias(int k, BYTE FAR *st);              /* Grundschrift ueber Ersatz */          /* -> Gesicht oder -1   */
void  tt_enummet(int face, WORD ppem, short FAR *tm);
int   tt_realize(int face, short lfh, BYTE bold);   /* Bit 0 fett, 1 kursiv nachbilden -> Schrift, -1 */
const struct ttm FAR *tt_metrics(int rf);
const BYTE FAR *tt_glyph(int rf, BYTE ch, const struct ttg FAR * FAR *g);
WORD  tt_adv(int rf, BYTE ch);
WORD  tt_sum(int rf, LPCSTR s, WORD n);         /* Summe der Vorschuebe  */
/* Zeichentabelle (Eintrag TT_IX(ch), gueltig nur mit .ok), 0 = Raster-
   schrift: nur ueber tt_glyph */
const struct ttg FAR *tt_tab(int rf);
#define TT_IX(ch) ((ch) < 32 ? 0 : (ch) - 32)
extern BYTE __far tt_lras, __far tt_rqras;  /* ersetzte Rasterschrift: Masse     */
BYTE  tt_ismas(int i);
extern WORD tt_rqwt;            /* lfWeight der Anfrage (Rasterschriften) */
short tt_overhang(int rf);
BYTE  tt_synth(int rf);         /* Raster: Bit 0 fett, 1 kursiv nachgebildet */      /* Rasterschrift: nachgebildeter Ueberhang */
int   tt_rsinfo(int rf, BYTE FAR *tm, LPCSTR FAR *face);  /* Rasterschrift: TEXTMETRIC */
int   tt_rsenum(int face, WORD k, BYTE FAR *lf, BYTE FAR *tm);   /* EnumFonts: k-te Groesse */
void  tt_abc(int rf, BYTE ch, short FAR *abc);       /* GetCharABCWidths      */
WORD  tt_file(int i);           /* offener Griff der Datei, FFFFh = keine     */
DWORD tt_table(DWORD tag, DWORD FAR *len);           /* danach: Lage, 0 = fehlt */
WORD  tt_gid(int i, BYTE ch);
WORD  tt_ppem(int i);
DWORD tt_umriss(int ri, BYTE ch, WORD fmt, short FAR *gm, DWORD n, BYTE FAR *buf, const WORD FAR *mat);
void  tt_full(LPCSTR f, char FAR *out);   /* ohne Pfad: SYSTEM */
int   tt_addres(LPCSTR f);      /* AddFontResource -> Zahl der Schriften, -1 */
int   tt_remres(LPCSTR f);
int   tt_fotname(LPCSTR fot, char FAR *out, WORD n);
int   tt_mkfot(LPCSTR fot, LPCSTR ttf, LPCSTR dir);   /* CreateScalableFontResource */
#endif
