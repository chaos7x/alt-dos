/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - TrueType-Bytecode-Interpreter (gui/ttint.c) */
#ifndef TTINT_H
#define TTINT_H
/* Speicher einer Schrift einteilen (Groessen aus maxp und den Tabellen);
   0 = passt in ein Segment, -1 = zu gross (dann ohne Hinting) */
DWORD ti_size(WORD nfpgm, WORD nprep, WORD ncvt, WORD maxpts,
              WORD maxtw, WORD maxstor, WORD maxfdef, WORD maxidef, WORD maxstack);
int  ti_layout(WORD xs, WORD nfpgm, WORD nprep, WORD ncvt, WORD maxpts,
               WORD maxtw, WORD maxstor, WORD maxfdef, WORD maxidef, WORD maxstack);
BYTE FAR *ti_fpgm(WORD xs);     /* dorthin fpgm lesen                   */
BYTE FAR *ti_prep(WORD xs);     /* dorthin prep lesen                   */
BYTE FAR *ti_cvtraw(WORD xs);   /* dorthin cvt (FWORD, big endian) lesen */
BYTE FAR *ti_hdmx(WORD xs);     /* Breiten der Zeichen 32..255 (0 = keine) */
/* CVT skalieren, fpgm und prep ausfuehren; 0 = gut, -1 = ohne Hinting,
   1 = prep schaltet die Glyphenbefehle ab (dann auch ohne Hinting) */
int  ti_init(WORD xs, WORD ppem, WORD upem);
/* eine einfache Glyphe: x/y in Schrifteinheiten (y nach oben) rein,
   26.6 (y nach oben) raus, unverschoben; ends[] Konturenden ab 0;
   lsb/adv/xmin in Schrifteinheiten; pp[0]/pp[1] bekommen die gehinteten
   Phantompunkte (Ursprung, Vorschub; 26.6). 0 = gehintet, -1 = Fehler */
int  ti_glyph(WORD xs, short FAR *x, short FAR *y, BYTE FAR *fl, WORD n,
              WORD FAR *ends, WORD nc, BYTE FAR *ins, WORD ni,
              short lsb, WORD adv, short xmin, long FAR *pp);
/* zusammengesetzte Glyphe: x/y = gehintete Komponenten (26.6, y nach
   oben), pp[] = Phantompunkte (rein und raus), sonst wie oben */
int  ti_comp(WORD xs, short FAR *x, short FAR *y, BYTE FAR *fl, WORD n,
             WORD FAR *ends, WORD nc, BYTE FAR *ins, WORD ni, long FAR *pp);
/* Schrifteinheiten -> 26.6 wie beim Hinten (FT_MulFix, 16.16-Massstab) */
long ti_scale(WORD xs, long v);
#endif
