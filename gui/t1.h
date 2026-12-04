/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - Type-1-Schriften (gui/t1.c) */
#ifndef T1_H
#define T1_H
struct t1info {                 /* aus dem Klartextteil bzw. der PFM    */
    char  fam[32];
    BYTE  style, pitch, sym;    /* Bit 0 fett, Bit 1 kursiv             */
    WORD  upem;                 /* 1/FontMatrix                         */
    short bbox[4];              /* FontBBox xmin ymin xmax ymax         */
    BYTE  nm;                   /* Multiple Master: Zahl der Master     */
    long  wv[16];               /* WeightVector (16.16)                 */
};
#define NDS 8                   /* Datensegmente je Schrift (64 KB)     */
struct t1x {                    /* Kopf im Segment einer Schrift        */
    short leniv;
    WORD  nsub, dtop;
    BYTE  sym, open, flex, inseac;
    WORD  ex[18];               /* Akzente fuer seac, ' `               */
    WORD  glyph[224];           /* = gid der Schrift (seac)             */
    long  st[48];
    WORD  sp, pp, fn;
    WORD  ng, nl[4];            /* CFF: Zahl der Unterprogramme         */
    BYTE  fdn[3], cfd;          /* CFF: Font-DICTs (CID), aktuelles     */
    BYTE  gfd[224];             /* CFF: Font-DICT je Zeichen            */
    WORD  dsel[NDS];            /* Datensegmente (dalloc)               */
    BYTE  dk;
    WORD  nstem;
    BYTE  wdone;
    BYTE  nm;                   /* Multiple Master                      */
    long  wv[16];
    long  ps[8];
    long  cx, cy, sx, sy, ox, oy, wx, sbx, f0x, f0y;
    long  fx[8], fy[8];
    /* Ausrichtung (senkrecht): Blue Zones, waagerechte Stiele, Abbildung */
    short bl[24];               /* BlueValues (0..13), OtherBlues (14..) */
    BYTE  nbl, nob;
    WORD  bsc;                  /* BlueScale * 1e5                      */
    BYTE  ns, hdirty, hn;
    long  sby;
    long  sl[16], sh[16];       /* Stiele unten/oben (Einheiten * 64)   */
    long  ho[32], hh[32];       /* Kanten: Pixel 26.6 vorher/nachher    */
    short pcx, pcy, psx, psy;   /* Pixel des Punkts/Starts (Hint-Austausch) */
    BYTE  sidx[16], sa[16];     /* CFF: Nummer des Stiels, aktiv (hintmask) */
    short fbl[3][24];           /* CFF: Blue Zones je Font-DICT (CID)   */
    BYTE  fnbl[3], fnob[3];
    WORD  fbsc[3];
};
#define T1_NSUB  1600             /* Unterprogramme (Type 1)              */
#define T1_XSIZE (sizeof(struct t1x) + 2 * T1_NSUB + 224 * 24)   /* Kopfsegment */
int  t1_face(LPCSTR pfb, LPCSTR pfm, struct t1info FAR *fi, BYTE FAR *wk);
int  t1_load(LPCSTR pfb, WORD xs, WORD FAR *gid, struct t1info FAR *fi, BYTE FAR *wk);
void t1_free(WORD xs);           /* Datensegmente freigeben  */
void t1_setglyphs(WORD xs, const WORD FAR *gid);
WORD t1_stdglyph(WORD xs, WORD c);
long t1_glyph(WORD xs, WORD off, WORD ppem, WORD upem);
int  cff_load(LPCSTR path, DWORD cff, WORD xs, const WORD FAR *gids, BYTE FAR *wk);
void cff_glyph(WORD xs, WORD c, WORD ppem, WORD upem);
void tt_edge(short x0, short y0, short x1, short y1);   /* ttf.c */
#endif
