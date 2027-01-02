/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Vorschaubilder von Filmen in WINFILE, siehe wfprev.c */
#ifndef WFPREV_H
#define WFPREV_H
void PrevInit(void);                                    /* Fensterklasse */
void PrevScan(HWND mdi, LPXDTA *list, unsigned n);      /* Verzeichnis neu gelesen */
void PrevKick(HWND mdi);                                /* Auswahl hat gewechselt */
void PrevHold(void);                                    /* gleich startet ein Programm */
void PrevOption(void);                                  /* bPreview hat gewechselt */
int  PrevPlace(HWND mdi, int w, int h);                 /* hinlegen, Ergebnis seine Hoehe */
#endif
