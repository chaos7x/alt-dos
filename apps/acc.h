/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * acc.h - gemeinsame Hilfen der Zubehoerprogramme (acc.c)
 *
 * Datum und Uhrzeit nach WIN.INI [intl], Drucken seitenweise, Meldungen.
 */
#ifndef ACC_H
#define ACC_H

#define WM_CTLCOLOR 0x0019
#define CTLCOLOR_EDIT 1                 /* HIWORD(lParam)                 */
#define CTLCOLOR_BTN 3
#define CTLCOLOR_STATIC 6

/* Farbe fuer Knoepfe und Texte auf grauem Grund: Antwort auf WM_CTLCOLOR,
   0 = Vorgabe nehmen */
long acc_gray(WORD dc, DWORD lp);

/* Zahl anhaengen (mindestens 1 bzw. mit zwei = 2 Stellen) -> neues Ende */
char *acc_num(char *p, WORD v, int zwei);
/* Uhrzeit (Minuten seit 0 Uhr) wie WIN.INI [intl], z. B. 14:30 / 2:30 PM */
char *acc_time(char *p, WORD min);
/* Tag seit 1.1.1980 <-> Jahr, Monat, Tag; Wochentag 0 = Montag */
WORD acc_days(WORD y, WORD m, WORD d);
void acc_date(WORD day, WORD *y, WORD *m, WORD *d);
WORD acc_mdays(WORD y, WORD m);
WORD acc_wday(WORD day);
/* kurzes Datum wie [intl] sShortDate */
char *acc_sdate(char *p, WORD day);
void acc_now(WORD *day, WORD *min);

/* Zufall (Spiele), beim ersten Mal aus dem Vorrat des Kernels */
unsigned short acc_rnd(void);

/* Drucker oeffnen (meldet selbst, wenn es keinen gibt) -> 0 = keiner */
struct accpr {
    HDC dc;
    short dpix, dpiy, w, h;             /* Punkte je Zoll, Seite          */
    WORD page;
    BYTE open, err;
};
BOOL acc_popen(struct accpr *p, HWND owner, const char *title);
void acc_ppage(struct accpr *p);        /* neue Seite, wenn keine offen   */
void acc_pend(struct accpr *p);         /* Seite fertig                   */
void acc_pclose(struct accpr *p, HWND owner);   /* meldet Fehler          */
/* Schrift in Zehntelpunkt fuer das Geraet */
HFONT acc_font(const char *face, WORD pt10, short dpi, BYTE bold, BYTE ital, BYTE under);
#endif
