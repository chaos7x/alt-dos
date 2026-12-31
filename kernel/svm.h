/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.x - Modi fuer VIO_SVGA8 (FAPI_VESA, Merkliste 66), gemeinsam
 * fuer vgagfx.c (KTEXT2: Karte umstellen) und vbe12.c (KTEXT3: Liste)
 */
#ifndef SVM_H
#define SVM_H
struct svm {
    unsigned mode, w, h, pitch;
    unsigned char how;                  /* 0 Register, 1 VBE, 2 AH = 0   */
};
#define NSVM    6
extern struct svm svm[NSVM];
extern unsigned char nsvm, sv_listed, sv_chip;
extern unsigned char sv_nb[NSVM];       /* 64-KB-Baenke je Modus         */
extern unsigned sv_memkb;
#define SV_UNK  0
#define SV_NONE 1
#define SV_ET4  2
#define SV_CL   3
#define SV_VBE  4                       /* VESA 1.2 (vbe12.c), Rueckfall */
#define SV_LFB  5                       /* VESA 2.0 linear, ab 386       */
extern unsigned long sv_lfb;            /* SV_LFB: Adresse des Bildes    */
int __far sv_fbios(int k);
void __far sv_fbank(unsigned b);
int __far sv_fok(int s);
void __far sv_fprep(void);
void __far sv_ftext(void);
int __far sv_fset(int s, int t, int k);
#endif
