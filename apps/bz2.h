/* SPDX-License-Identifier: GPL-2.0-or-later AND bzip2-1.0.6 */
/*
 * bzip2-Format packen (bz2enc.c) und entpacken (bz2.c) - Kern von BZIP2,
 * BUNZIP2, BZCAT und TAR -j.
 *
 * GEAENDERTE FASSUNG von libbzip2 1.0.8, Copyright (C) 1996-2019 Julian
 * Seward <jseward@acm.org>, Lizenz in LICENSES/bzip2-1.0.6.txt. Verfahren
 * und Ausgabe sind die des Originals, der Aufbau ist fuer AT-DOS neu:
 * Tabellen in 64-KB-Segmenten, Ein-/Ausgabe ueber Rueckrufe, Entpacken in
 * drei Speicherstufen (docs/WERKZEUGE.md "bzip2").
 */
#ifndef BZ2_H
#define BZ2_H

typedef unsigned char  bu8;
typedef unsigned short bu16;
typedef unsigned long  bu32;            /* 32 Bit                        */
typedef long           bi32;

#define BZ_OK      0
#define BZ_EDATA  -1                    /* Daten kaputt (auch CRC)      */
#define BZ_EEOF   -2                    /* Daten zu kurz                */
#define BZ_EWRITE -3                    /* bz_write meldete Fehler      */
#define BZ_EMEM   -4                    /* kein Speicher                */
#define BZ_EMAGIC -5                    /* kein bzip2-Format            */

extern unsigned (*bz_read)(bu8 *buf, unsigned n);       /* 0 = Ende     */
extern int      (*bz_write)(const bu8 *p, unsigned n);  /* 0 = ok       */
extern bu32 bz_nin, bz_nout;            /* gelesene/geschriebene Bytes  */

/* Entpacken: alle Glieder aus bz_read. small != 0: von Anfang an 2,5
   statt 4 Byte je Zeichen. *rest = 1: hinter den Daten lag Fremdes */
int  bz_unpack(int small, int *rest);

/* Packen: level 1-9 (Blockgroesse 100-900 KB), 0 = so gross, wie der freie
   Speicher es ohne Auslagern erlaubt. bz_blk: tatsaechliche Blockgroesse */
int  bz_open(int level);
int  bz_feed(const bu8 *p, unsigned n);
int  bz_end(void);                      /* Rest und Schluss schreiben   */
void bz_close(void);                    /* Speicher freigeben           */
extern bu32 bz_blk;

/* ---- nur fuer bz2.c und bz2enc.c ---------------------------------------- */
/* Arbeitsbereich in DGROUP, BZ_WORK Byte: legt das Programm an (TAR nimmt
   das Fenster von flate.c, beide laufen nie zugleich) */
#define BZ_WORK 32768U
extern bu8 bz_work[];

#define BZ_ALPHA    258
#define BZ_GROUPS   6
#define BZ_GSIZE    50
#define BZ_MAXSEL   18002U              /* 2 + 900000 / BZ_GSIZE        */
#define BZ_SEGS     56                  /* 900.034 x 4 Byte             */

#define bz_crctab ((bu32 *)bz_work)     /* beide Arbeitsbereiche: vorn   */
void bz_crcinit(void);
int  bz_grow(unsigned *tab, unsigned k);        /* Segment k holen      */
void bz_drop(unsigned *tab, unsigned n);        /* n Plaetze freigeben  */
bu32 bz_freekb(void);                           /* frei ohne Auslagern  */
bu32 bz_100k(unsigned k);                       /* k * 100000           */

/* Element i eines Felds in Segmenten: Fernzeiger. tab = nahe Tabelle der
   Selektoren, i in Elementen zu 1, 2 oder 4 Byte. 286-Befehle */
bu8  __far *bz_p8(const unsigned *tab, bu32 i);
bu16 __far *bz_p16(const unsigned *tab, bu32 i);
bu32 __far *bz_p32(const unsigned *tab, bu32 i);
#pragma aux bz_p8 = \
    "add dx,dx" "mov bx,dx" "mov dx,[bx+si]" \
    __parm [__si] [__dx __ax] __value [__dx __ax] __modify [__bx];
#pragma aux bz_p16 = \
    "add ax,ax" "adc dx,dx" "add dx,dx" "mov bx,dx" "mov dx,[bx+si]" \
    __parm [__si] [__dx __ax] __value [__dx __ax] __modify [__bx];
#pragma aux bz_p32 = \
    "add ax,ax" "adc dx,dx" "add ax,ax" "adc dx,dx" \
    "add dx,dx" "mov bx,dx" "mov dx,[bx+si]" \
    __parm [__si] [__dx __ax] __value [__dx __ax] __modify [__bx];

#endif
