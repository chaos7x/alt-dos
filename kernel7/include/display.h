/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Anzeigedienst: was Programme und DISPLAY.EXE einander sagen
 *
 * Neutral wie die native API: Fenster, Zeichnen, Eingaben, sonst nichts. Fenster
 * innerhalb von Fenstern, Menues und Knoepfe macht das Subsystem darueber
 * (prog/ui.h), der Dienst kennt dafuer nur Fenster ohne Rahmen (DW_POPUP) und
 * solche, die ein anderes sperren (DW_MODAL). Verbunden wird mit
 * NK_CONNECT("DISPLAY"); Programme nehmen prog/dsp.h.
 *
 * Auftraege sind Saetze aus struct dm und dem Rumpf, len = beides, Vielfaches
 * von 4, hoechstens DM_MAX. Ein falscher Satz beendet die Verbindung. Geantwortet
 * wird nicht, der Dienst schickt nur Ereignisse (struct de).
 *
 * Fenster haben kein Bild im Speicher: der Dienst schneidet ab, was verdeckt
 * ist, und schickt DE_EXPOSE, wenn etwas frei wird. Er fuellt es vorher mit der
 * Grundfarbe des Fensters, der Rest ist Sache des Programms. Koordinaten
 * gelten ab der linken oberen Ecke des Inhalts, Farben sind RRGGBBh.
 *
 * Fensterprogramme der 7.x laufen unveraendert auf der 6.10 (dort
 * docs/FAPI32S.md). Deshalb bleiben die Saetze DM_* und DE_* samt Groessen,
 * Rahmen (4), Titelleiste (20) und die Breiten von AT Sans, wie sie sind;
 * Neues haengt hinten an oder bekommt eine neue Nummer. Dort ist DM_TASKS
 * leer, DF_FIXED liefert nichts, DM_SET, DM_LOOK und Journal tun nichts. */
#ifndef DISPLAY_H
#define DISPLAY_H
#include <stdint.h>

#define DSP_PORT    "DISPLAY"
#define DM_MAX      2048

struct dm {
    uint16_t len;
    uint8_t op;                 /* DM_* */
    uint8_t win;                /* Nummer, vergibt das Programm */
};
#define DM_OPEN     1           /* struct dm_open, Titel */
#define DM_CLOSE    2
#define DM_TITLE    3           /* CP437 mit 0 am Ende */
#define DM_FILL     4           /* struct dm_fill */
#define DM_TEXT     5           /* struct dm_text, CP437 mit 0 am Ende */
#define DM_MONO     6           /* struct dm_mono, je Zeile (w + 7) / 8 Byte */
#define DM_IMAGE    7           /* struct dm_image, Punkte 00RRGGBBh */
#define DM_COPY     8           /* struct dm_copy; was verdeckt war, kommt als
                                 * DE_EXPOSE */
#define DM_SIZED    9           /* DE_SIZE ist verarbeitet */
#define DM_CLIP     10          /* struct dm_clip: ab jetzt nur dort zeichnen,
                                 * w = 0: wieder ueberall */
#define DM_ICON     11          /* struct dm_icon */
#define DM_STATE    12          /* uint32_t DS_* */
#define DM_END      13          /* Oberflaeche beenden: uint32_t 0 = alle anderen
                                 * bitten (DE_CLOSE), 1 = trennen; dann DE_END.
                                 * 2 = doch nicht. Von einem beliebigen Programm:
                                 * 3 = Rechner ausschalten, 4 = neu starten,
                                 * 5 = nur die Oberflaeche beenden; der
                                 * Programm-Manager bekommt es als DE_END */
#define DM_STAY     14          /* Antwort auf DE_CLOSE: es bleibt offen */
#define DM_LOOK     15          /* uint32_t: Aussehen (look.h); alle bekommen DE_LOOK */
/* Zwischenablage. Gehen auch ohne Fenster (win = 0), am besten auf einer eigenen
 * Verbindung, denn DM_GET beantwortet der Dienst mit struct dm_data und n Byte
 * mitten im Strom der Ereignisse (dsp_put_clip, dsp_get_clip). Sie haelt immer nur
 * eins, Text oder Bild: das Neue ersetzt das Alte, gleich welcher Art */
#define DM_PUT      16          /* struct dm_put und Inhalt */
#define DM_GET      17          /* uint32_t: ab welcher Stelle, uint32_t: DK_*. Ist dort
                                 * gerade das andere, kommt nichts (total 0) */

/* Bild mit hoechstens 256 Farben: struct dm_runs, n Byte Daten, auf 4 aufgefuellt
 * die Farben 00RRGGBBh. Daten: k < 80h: k + 1 Punkte folgen einzeln, sonst
 * k - 7Eh mal der Punkt dahinter; ein Lauf geht ueber das Zeilenende weiter */
#define DM_RUNS     18
#define DM_INVERT   19          /* struct dm_clip: jeder Punkt wird sein Gegenteil. Nur
                                 * in dem, was man gerade ganz neu gezeichnet hat */
/* Bild der Schrift: uint32_t Stelle, uint32_t DF_*; Antwort wie bei DM_GET. DF_UI und
 * DF_BOLD: 256 mal DF_UI_H Worte, Bit 15 links; DF_FIXED: 256 mal 16 Byte */
#define DM_FONT     20

/* Lage und Groesse aendern: struct dm_clip, x, y wie DE_PLACE (x = DI_OWN: bleibt),
 * w, h der Inhalt (0: bleibt). Der Dienst haelt es am Bildschirm; danach kommen
 * DE_SIZE und DE_PLACE wie nach dem Ziehen. Symbol und Vollbild merken es sich */
#define DM_PLACE    21

/* Alle Fenster ohne owner, fuer einen Task-Manager. Antwort wie bei DM_GET, Rumpf
 * uint32_t Stelle; Inhalt struct dm_task, das vorderste zuerst. Ab Stelle 0 wird die
 * Liste neu aufgestellt und jedes Programm gefragt, ob es noch antwortet */
#define DM_TASKS    22
#define DM_TASK     23          /* uint32_t key, uint32_t: DS_* wie DM_STATE oder ... */
#define DT_CLOSE    16          /* ... das Fenster bekommt DE_CLOSE */
#define DM_PONG     24          /* Antwort auf DE_PING, macht dsp_event selbst */

/* Einstellungen: struct dm_set gilt sofort und fuer alle, bis die Oberflaeche endet.
 * Aufheben muss sie, wer sie aendert (WIN.INI). DM_ASK, Rumpf uint32_t Stelle:
 * Antwort wie bei DM_GET */
#define DM_SET      25
#define DM_ASK      26

/* Tasten, die dieses Fenster immer bekommt, wer auch gerade vorn ist: n mal struct
 * dm_key (hoechstens NHOT), ersetzt die vorigen des Fensters. Alt+Tab, Alt+F4 und
 * Alt+Leertaste bleiben beim Dienst, ein Fenster mit DW_SCREEN geht vor. Wollen
 * zwei Fenster dieselbe Taste, gewinnt das erste. Dann kommt DE_HOT */
#define DM_KEYS     27
#define NHOT        64          /* fuer alle zusammen */
struct dm_key {
    uint8_t code;               /* wie h bei DE_KEY */
    uint8_t mods;               /* genau diese von Umschalt, Strg, Alt, AltGr */
    uint16_t id;
};

/* Zeiger setzen: struct dm_point, Punkt im Inhalt. Nur, wenn das Fenster vorn ist und
 * keine Taste der Maus gedrueckt; sonst geschieht nichts */
#define DM_POINT    28
struct dm_point { int16_t x, y; };

/* Eingaben aufzeichnen: uint32_t 1 = ab jetzt, 0 = Schluss; immer nur ein Programm
 * (das naechste bekommt DE_JEND JR_BUSY). Es sieht, was Maus und Tasten den Fenstern
 * aller anderen schicken: DE_JTOP, DE_JMOUSE, DE_JKEY. Ein Klick auf eines der eigenen
 * Fenster und Strg+Untbr kommen als DE_JEND JR_STOP und erreichen sonst niemanden */
#define DM_JOURNAL  29
/* Eingaben abspielen: n mal struct dm_play, hinten angehaengt, hoechstens NPLAY zugleich;
 * n = 0: Schluss. Bis dahin verfaellt, was wirklich getippt wird. Der Dienst gibt das
 * naechste erst weiter, wenn das vordere Programm wieder wartet (DE_SYNC), nach 3 s
 * trotzdem. Sind alle durch: DE_JEND JR_EMPTY, Strg+Untbr: JR_BREAK, das ist auch Schluss */
#define DM_PLAY     30
#define NPLAY       64
#define DM_SYNC     31          /* Antwort auf DE_SYNC, macht dsp_event selbst */
#define DM_VIDEO    32          /* struct dm_video, siehe dort */
#define DM_BARE     33          /* uint32_t: 1 = ab jetzt ohne Rahmen und Titel (ein Film auf
                                 * dem ganzen Schirm), 0 = wieder wie bestellt; den Platz
                                 * nennt danach DM_PLACE */
struct dm_play {
    uint32_t top;               /* Fenster (struct dm_task), 0 = das vordere */
    uint16_t wait;              /* ms nach dem vorigen */
    uint8_t what;               /* DP_* */
    uint8_t mods;               /* NKM_* */
    int16_t x, y;               /* Maus */
    uint16_t key;               /* Taste wie w bei DE_KEY; Maus: gedrueckte Tasten */
    uint8_t code, rsv;          /* Taste wie h bei DE_KEY */
};
#define DP_KEY      0           /* druecken und loslassen */
#define DP_MOUSE    1           /* x, y auf dem Bildschirm */
#define DP_WINDOW   2           /* x, y ab der Ecke von top, mit Rahmen */

struct dm_open {
    uint16_t w, h;              /* Inhalt */
    uint32_t ground;            /* Grundfarbe oder DC_ROLE + Nummer */
    uint32_t flags;             /* DW_* */
    int16_t x, y;               /* DW_PLACE, DW_POPUP */
    uint8_t owner;              /* DW_POPUP, DW_MODAL: Fenster desselben Programms */
    uint8_t rsv[3];
};
#define DW_SIZEABLE 1           /* Groesse aenderbar */
#define DW_PLACE    2           /* x, y: Ecke mit Rahmen am Bildschirm, sonst sucht
                                 * der Dienst einen Platz */
#define DW_POPUP    4           /* Klappmenue: ohne Rahmen, bekommt nie die Tasten;
                                 * x, y gelten im Inhalt von owner. Passt es dort
                                 * nicht hin, rueckt es, DE_PLACE nennt wohin. Ein
                                 * Klick anderswo schickt ihm DE_CLOSE */
#define DW_MODAL    8           /* Dialog: owner bekommt so lange keine Eingaben */
#define DW_SYMBOL   16          /* erscheint als Symbol ... */
#define DW_BIG      32          /* ... oder als Vollbild */
#define DW_SCREEN   64          /* ganzer Bildschirm ohne Rahmen und Mauszeiger, vor allen
                                 * anderen (Bildschirmschoner) */
struct dm_fill {
    int16_t x, y;
    uint16_t w, h;
    uint32_t color;
};
#define DC_NONE     0xFF000000UL        /* bg: durchsichtig */
#define DC_ROLE     0x01000000UL        /* dm_open.ground: Farbe n aus look.h, auch wenn
                                         * sie sich aendert */
struct dm_text {
    int16_t x, y;
    uint32_t fg, bg;
    uint32_t font;              /* DF_* */
};
#define DF_FIXED    0           /* 8 x 16 */
#define DF_UI       1           /* DF_UI_H hoch, Breiten in display/uifont.c */
#define DF_BOLD     2
#define DF_UI_H     15
struct dm_mono {
    int16_t x, y;
    uint16_t w, h;
    uint32_t fg, bg;            /* Bit 1 = fg */
};
struct dm_image {
    int16_t x, y;
    uint16_t w, h;
};
struct dm_runs {
    int16_t x, y;
    uint16_t w, h;              /* w hoechstens RUNS_W */
    uint16_t n, colors;
};
#define RUNS_W      512
struct dm_copy {
    int16_t sx, sy, dx, dy;
    uint16_t w, h;
};
struct dm_clip {
    int16_t x, y;
    uint16_t w, h;
};
struct dm_put {
    uint32_t total, at;         /* at = 0 beginnt neu; gilt, wenn alles da ist */
    uint32_t kind;              /* DK_*, wie beim ersten Stueck */
};
struct dm_data {
    uint32_t count;             /* aendert sich mit jedem neuen Inhalt */
    uint32_t total, n;
};
#define DM_PIECE    1024        /* so viel je DM_PUT und DM_GET, zuletzt der Rest */
#define DM_CLIPMAX  (1024 * 1024UL)
#define DK_TEXT     0           /* CP437, Zeilen enden mit CR LF */
#define DK_DIB      1           /* Bild wie in einer .BMP, ohne deren ersten 14 Byte */
/* Symbol, 32 x 32 mit den 16 Farben der VGA in der Folge von Windows */
struct symbol {
    uint8_t mask[128];          /* 1 = durchsichtig */
    uint8_t px[512];            /* zwei Punkte je Byte, links oben zuerst */
};
struct dm_icon {
    int16_t x, y;               /* x = DI_OWN: das Symbol des Fensters */
    struct symbol s;
};
#define DI_OWN      (-32768)
struct dm_task {
    uint32_t key;               /* des Fensters, wird nicht wiederverwendet */
    uint32_t proc;              /* Nummer des Programms (nk_procstat.id) */
    uint32_t state;             /* DS_NORMAL, DS_SYMBOL, DS_BIG, dazu DT_HUNG */
    char title[48];
};
struct dm_set {
    uint32_t color[21];         /* wie look.h, DC_NONE: die des Aussehens */
    uint16_t click_ms;          /* Doppelklick */
    uint16_t near, far;         /* Maus: ab so vielen Punkten je Meldung doppelt */
    uint8_t speed;              /* (speed 1 und 2) und vierfach (2) */
    uint8_t swap;               /* rechte Taste ist die linke */
    uint16_t saver_s;           /* so lange keine Eingabe: saver starten, 0 = nie */
    uint8_t pattern[8];         /* 8 x 8 Punkte in der Textfarbe, 0 = keins  */
    uint8_t wall;               /* Hintergrundbild: 0 = keins, 1 mittig, 2 gekachelt */
    uint8_t rsv;
    char saver[64], wallpaper[64];      /* Dateien (UTF-8), ohne Pfad aus C:\DOS */
};
#define DT_HUNG     0x100       /* antwortet seit 5 s nicht */
/* DM_VIDEO: ein Bild zeigen, das im geteilten Speicher des Programms liegt (NKP_SHARE).
 * Geht auch ueber eine zweite Verbindung, damit ein eigener Thread es schicken kann;
 * win gehoert dann einem Fenster desselben Programms. Hinter den Zeilen steht struct
 * dm_shown: key waehlt das Programm beim Anlegen (nie 0), shown setzt der Dienst auf seq,
 * sobald er das Bild nicht mehr braucht, auch wenn nichts davon zu sehen war. len 0: der
 * Dienst gibt allen Speicher dieses Programms her */
struct dm_video {
    uint32_t addr, len;         /* ganze Seiten; len samt struct dm_shown */
    uint32_t key, seq;
    uint32_t pitch;             /* Byte je Zeile, Punkte 00RRGGBBh */
    uint16_t w, h;
    int16_t x, y;               /* dort im Inhalt, auf cx mal cy vergroessert */
    uint16_t cx, cy;
    uint32_t n;                 /* so viele struct dm_clip folgen: nur dort; 0 = nirgends */
};
struct dm_shown { uint32_t key, shown; };       /* die letzten 8 Byte von len */
#define DM_VCLIPS   32

/* DM_STATE, und so meldet es DE_PLACE */
#define DS_NORMAL   0
#define DS_SYMBOL   1
#define DS_BIG      2
#define DS_FRONT    3           /* nach vorn holen */
#define DS_NEXT     4           /* das naechste Programm, das sich verbindet,
                                 * erscheint als Symbol */

struct de {
    uint8_t type;               /* DE_* */
    uint8_t win;
    uint8_t mods;               /* NKM_* */
    uint8_t buttons;            /* 1 links, 2 rechts, 4 Mitte */
    int16_t x, y;
    uint16_t w, h;
};
#define DE_SCREEN   1           /* gleich nach dem Verbinden: w, h, x: Aussehen */
#define DE_EXPOSE   2           /* x, y, w, h neu zeichnen */
#define DE_KEY      3           /* w: Taste wie von der Konsole oder 0, h: Code
                                 * | 100h beim Loslassen */
#define DE_MOUSE    4           /* x, y, w: Rad (int16_t). Bei gedrueckter Taste
                                 * auch ausserhalb des Fensters */
#define DE_SIZE     5           /* neue Groesse w, h; danach DM_SIZED schicken */
#define DE_CLOSE    6           /* der Benutzer moechte es schliessen */
#define DE_FOCUS    7           /* w: 1 = bekommt jetzt die Tasten */
#define DE_PLACE    8           /* x, y wie bei DM_OPEN, w: DS_*, h: 0 */
#define DE_PING     11          /* bitte DM_PONG; sieht das Programm nicht */
#define DE_LOOK     10          /* x: neues Aussehen, danach DE_EXPOSE */
#define DE_COLOR    12          /* Farbe win ist jetzt w | h << 16 (DC_NONE: wie im
                                 * Aussehen); vor DE_SCREEN und DE_LOOK */
#define DE_CLICKS   13          /* w: Doppelklick in ms. Beide verarbeitet dsp_event */
#define DE_HOT      14          /* w: id aus struct dm_key, einmal je Druck */
#define DE_JTOP     15          /* was folgt, gilt diesem Fenster: w | h << 16 = key (0 =
                                 * keinem), x, y seine Ecke auf dem Bildschirm */
#define DE_JMOUSE   16          /* x, y auf dem Bildschirm, buttons, mods; w: ms seit der
                                 * vorigen Eingabe, hoechstens FFFFh */
#define DE_JKEY     17          /* w, h wie bei DE_KEY, nur gedrueckte; x: ms, ohne Vorzeichen */
#define DE_JEND     18          /* w: JR_* */
#define JR_STOP     1
#define JR_EMPTY    2
#define JR_BREAK    3
#define JR_BUSY     4
#define DE_SYNC     19          /* DM_SYNC, sobald das Programm nichts mehr zu tun hat und auf
                                 * Eingaben wartet; verarbeitet dsp_event */
#define DE_END      9           /* w: 0 = niemand mehr da, 1 = einer will bleiben,
                                 * 3, 4, 5 = jemand moechte es (DM_END) */

#endif
