/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - Type-1-Schriften (gui/t1.c) */
#ifndef T1_H
#define T1_H
struct t1info {                 /* aus dem Klartextteil bzw. der PFM    */
    char  fam[32];
    BYTE  style, pitch, sym;    /* Bit 0 fett, Bit 1 kursiv             */
    WORD  upem;                 /* 1/FontMatrix                         */
    short bbox[4];              /* FontBBox xmin ymin xmax ymax         */
};
struct t1x {                    /* Kopf im Segment einer Schrift        */
    short leniv;
    WORD  nsub, dtop;
    BYTE  sym, open, flex, inseac;
    WORD  ex[18];               /* Akzente fuer seac, ' `               */
    WORD  glyph[224];           /* = gid der Schrift (seac)             */
    long  st[48];
    WORD  sp, pp, fn;
    WORD  gtab, ltab, ng, nl;   /* CFF: Unterprogramme global, lokal    */
    WORD  nstem;
    BYTE  wdone;
    long  ps[8];
    long  cx, cy, sx, sy, ox, oy, wx, sbx, f0x, f0y;
    long  fx[8], fy[8];
};
int  t1_face(LPCSTR pfb, LPCSTR pfm, struct t1info FAR *fi, BYTE FAR *wk);
int  t1_load(LPCSTR pfb, WORD xs, WORD FAR *gid, struct t1info FAR *fi, BYTE FAR *wk);
void t1_setglyphs(WORD xs, const WORD FAR *gid);
WORD t1_stdglyph(WORD xs, WORD c);
long t1_glyph(WORD xs, WORD off, WORD ppem, WORD upem);
int  cff_load(LPCSTR path, DWORD cff, WORD xs, const WORD FAR *gids, BYTE FAR *wk);
void cff_glyph(WORD xs, WORD c, WORD ppem, WORD upem);
void tt_edge(short x0, short y0, short x1, short y1);   /* ttf.c */
#endif
