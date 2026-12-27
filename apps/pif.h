/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * pif.h - PIF-Dateien (Programminformation fuer DOS-Programme) lesen und
 * schreiben: PIFEDIT, CONHOST, CMD (docs/DOSBOX.md "PIF-Dateien")
 *
 * Format von Windows 3.x: 171h Byte Kopf, dahinter eine Kette benannter
 * Abschnitte. AT-DOS liest den Kopf und "WINDOWS 386 3.0" und haengt fuer
 * das, was Windows nicht kennt, den Abschnitt "AT-DOS BOX" an (Windows
 * uebergeht ihn). Texte sind OEM.
 */
#ifndef PIF_H
#define PIF_H

#define PIF_MAX   1024                  /* groesste Datei                 */
#define PIF_NOLIM 0xFFFF                /* kb/ems/xms: keine Grenze       */
#define PIF_XLEN  128                   /* eigener Abschnitt mit 0        */
#define PIF_BOXLEN 240                  /* pif_box                        */

#define PF_FULL   0x01                  /* Vollbild                       */
#define PF_EXIT   0x02                  /* Fenster am Ende schliessen     */
#define PF_ACTIVE 0x04                  /* ohne Rueckfrage schliessbar    */
#define PF_IDLE   0x08                  /* Leerlauf erkennen              */
#define PF_386    0x80                  /* Abschnitt "WINDOWS 386" da     */

struct pif {
    char title[31], prog[64], dir[65], par[65];
    unsigned short kb, ems, xms;        /* KB                             */
    unsigned char fl;                   /* PF_*                           */
    char x[PIF_XLEN];                   /* weitere Schluessel der DOSBOX.INI,
                                           durch Leerzeichen getrennt     */
};

void pif_new(struct pif *p);
/* Datei lesen -> Laenge in b (PIF_MAX), 0 = fehlt, 1 = keine PIF-Datei */
unsigned pif_load(const char *path, unsigned char *b, struct pif *p);
/* Datei bauen: n > 1 = b haelt die alte, deren uebrige Angaben bleiben
   -> neue Laenge, 0 = passt nicht */
unsigned pif_build(const struct pif *p, unsigned char *b, unsigned n);
/* Wert fuer SET BOXINI= (d: PIF_BOXLEN) */
void pif_box(const struct pif *p, char *d);
void pif_home(const char *path, struct pif *p);  /* Programm neben der PIF-Datei */
/* Endet der Name auf .PIF? */
int pif_name(const char *s);
#endif
