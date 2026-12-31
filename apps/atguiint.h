/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * atguiint.h - Innenleben von atgui.c fuer weitere Teile der Kunden-
 * bibliothek (guiclip.c). Nicht fuer Programme: die nehmen atgui.h.
 *
 * Ein Aufruf: CALL(Name), je Argument gw/gl/gfdat/gbuf in der Reihenfolge
 * des Prototyps, dann RW() bzw. gcall(). Ergebnisse aus gbuf(n) stehen
 * danach bei FP(Offset), bis zum naechsten Aufruf.
 */
#ifndef ATGUIINT_H
#define ATGUIINT_H

/* Namen mit Praefix nach aussen, damit sie keinem Programm im Weg sind */
#define slen  guii_slen
#define gb    guii_gb
#define gw    guii_gw
#define gbuf  guii_gbuf
#define gfdat guii_gfdat
#define gcall guii_gcall
#define gv    guii_gv

extern WORD guii_csel;                          /* gemeinsames Segment    */
extern WORD guii_px, guii_srv, guii_pid;        /* Vertreter, Schlange und Prozess
                                                   der Oberflaeche        */
#define gui_hook guii_hook
/* F1 und Menue "Inhalt" (guihelp.c): 1 = erledigt */
extern BOOL (*gui_hook)(HWND h, WORD m, WORD wp);
WORD  slen(const char __far *s);
void  gb(WORD fn, WORD nw, BYTE batch);         /* Rahmen beginnen        */
void  gw(WORD v);                               /* ein Wort               */
WORD  gbuf(WORD n);                             /* Platz fuer Ergebnisse  */
WORD  gfdat(const void __far *p, WORD n);       /* Daten mitnehmen        */
DWORD gcall(void);                              /* schicken, Ergebnis     */
void  gv(void);                                 /* sammeln, ohne Ergebnis */
/* gb(..., 1) nimmt den Rahmen ins Buendel, wenn dort noch so viel frei ist.
   Wer mehr Daten mitgibt, setzt es vorher und danach wieder auf 300 */
extern WORD guii_room;

#define FP(o)     ((BYTE __far *)(((DWORD)guii_csel << 16) | (WORD)(o)))
#define CALL(n)   gb(GA_##n, GA_NW_##n, 0)
#define RW()      ((WORD)gcall())

#endif
