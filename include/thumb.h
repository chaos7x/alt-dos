/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * thumb.h - Vorschaubild eines Films: Datei-Manager (task_winfile.c) und
 * THUMB.EXE (task_thumb.c), docs/MEDIEN.md "Vorschaubilder"
 *
 * Der Rufer legt ein gemeinsames Segment mit Namen an: vorn Platz fuer das Bild
 * (Zeilen von oben), dahinter diese Struktur. "THUMB name stelle" fuellt es
 * und setzt zuletzt state.
 *
 * In der 7.x heisst der Aufruf "THUMB datei": Struktur und Bild (24 Bit, Zeilen von
 * unten) kommen ueber die Standardausgabe, kernel7/winfile/wfprev.c liest sie.
 */
#ifndef THUMB_H
#define THUMB_H
#define TH_W 144u                       /* groesstes Bild, passt mit 32 Bit je */
#define TH_H 108u                       /* Punkt noch in ein Segment         */
#define TH_WAIT 0
#define TH_OK   1
#define TH_FAIL 2                       /* kein Bild (Format, Speicher)      */
struct thumb {
    unsigned short size;
    volatile unsigned short state;      /* TH_*                              */
    unsigned short fmt;                 /* Rufer: CVF_*                      */
    unsigned short w, h, pitch;         /* Ergebnis: das Bild                */
    unsigned short vw, vh;              /* der Film                          */
    unsigned long  ms;                  /* Laufzeit, 0 unbekannt             */
    unsigned short err;                 /* TH_FAIL: Fehler aus medlib.h      */
    unsigned short rsv[7];
    char           path[260];           /* Rufer: Datei (OEM)                */
};
#endif
