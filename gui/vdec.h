/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - Bilddekoder fuer Video (vdec.c) */
#define CO_RAW8   1
#define CO_RAW24  2
#define CO_RLE8   3
#define CO_CRAM8  4
#define CO_CRAM16 5
#define CO_CVID   6                     /* Cinepak, 24 Bit               */
#define CO_CVID8  7                     /* Cinepak, 8 Bit (Index/grau)   */
#define CV_NS     8                     /* Streifen mit eigenen Buechern  */
#define NBAND     16                    /* Baender des Bildpuffers        */

/* Punktwerte der Dekoder mit Farben (CRAM16, CVID) */
#define VO_DEV    0                     /* wie das Geraet (gdi_vfmt)      */
#define VO_PAL8   1                     /* naechste Farbe in pal          */
#define VO_555    2
#define VO_32     3                     /* B-G-R-0                        */

struct vdec {
    WORD  w, h, bpp, codec;
    WORD  px;                           /* Byte je Punkt im Puffer        */
    WORD  vf;                           /* Punktwerte: gdi_vfmt, sonst 0  */
    BYTE  out;                          /* VO_*                           */
    BYTE  pal[256 * 3];                 /* Farben der Punktwerte (8 Bit)  */
    WORD  stride, rpb, nband;           /* Zeilen je Band                 */
    WORD  band[NBAND];
    WORD  rowsel;                       /* Zeilenzeiger (BYTE FAR *)[h]   */
    WORD  ccs;                          /* MS Video 1: Farbspeicher (c555) */
    WORD  ntab;                         /* VO_PAL8: gemerkte Farben       */
    WORD  cvsel[CV_NS];                 /* Cinepak: (v4, v1) je Streifen  */
};
#define VROW(v, y) (((BYTE FAR * FAR *)MKFP((v)->rowsel, 0))[y])  /* 0 unten */

WORD vd_codec(const BYTE FAR *bi);      /* CO_*, 0 = kennen wir nicht     */
int  vd_alloc(struct vdec FAR *V);      /* w, h, codec, px gesetzt        */
void vd_free(struct vdec FAR *V);
void vd_devfmt(struct vdec FAR *V);     /* Punktwerte des Geraets         */
int  vd_icfmt(struct vdec FAR *V, BYTE out, const BYTE FAR *pal);
void vd_remap(struct vdec FAR *V);
void vd_frame(struct vdec FAR *V, const BYTE FAR *s, WORD n);
