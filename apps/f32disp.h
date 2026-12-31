/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Anzeigedienst der 7.x (kernel7/include/display.h, Zweig 7.x, a71e9c00), soweit
 * ihn FAPI32W.EXE nachbildet (apps/f32dsp.c, docs/FAPI32S.md "Fenster"). Auf
 * 16 Bit abgeschrieben; Nummern und Strukturen gelten als festgeschrieben.
 */
#ifndef F32DISP_H
#define F32DISP_H
#include "f32.h"

#define DM_MAX      2048
#define DM_OPEN     1
#define DM_CLOSE    2
#define DM_TITLE    3
#define DM_FILL     4
#define DM_TEXT     5
#define DM_MONO     6
#define DM_IMAGE    7
#define DM_COPY     8
#define DM_SIZED    9
#define DM_CLIP     10
#define DM_ICON     11
#define DM_STATE    12
#define DM_PUT      16
#define DM_GET      17
#define DM_RUNS     18
#define DM_INVERT   19
#define DM_FONT     20
#define DM_PLACE    21
#define DM_TASKS    22
#define DM_ASK      26
#define DM_JOURNAL  29
#define DM_PLAY     30

#define DW_SIZEABLE 1
#define DW_PLACE    2
#define DW_POPUP    4
#define DW_MODAL    8
#define DW_SYMBOL   16
#define DW_BIG      32
#define DW_SCREEN   64

#define DC_NONE     0xFF000000UL
#define DC_ROLE     0x01000000UL
#define DF_FIXED    0
#define DF_UI       1
#define DF_BOLD     2
#define DI_OWN      (-32767 - 1)
#define DK_TEXT     0
#define DK_DIB      1
#define DM_PIECE    1024
#define RUNS_W      512
#define NCOLOR      21

#define DS_NORMAL   0
#define DS_SYMBOL   1
#define DS_BIG      2
#define DS_FRONT    3

#define DE_SCREEN   1
#define DE_EXPOSE   2
#define DE_KEY      3
#define DE_MOUSE    4
#define DE_SIZE     5
#define DE_CLOSE    6
#define DE_FOCUS    7
#define DE_PLACE    8
#define DE_LOOK     10
#define DE_COLOR    12
#define DE_CLICKS   13
#define DE_JEND     18
#define JR_BUSY     4

/* Tasten (nkapi.h) */
#define NKK_ALT     0x138
#define NKM_CTRL    0x02
#define NKM_ALT     0x04
#define NKM_ALTGR   0x08

#pragma pack(push, 1)
struct dm      { u16 len; u8 op, win; };
struct dm_open { u16 w, h; u32 ground, flags; short x, y; u8 owner, rsv[3]; };
struct dm_fill { short x, y; u16 w, h; u32 color; };
struct dm_text { short x, y; u32 fg, bg, font; };
struct dm_mono { short x, y; u16 w, h; u32 fg, bg; };
struct dm_image { short x, y; u16 w, h; };
struct dm_runs { short x, y; u16 w, h, n, colors; };
struct dm_copy { short sx, sy, dx, dy; u16 w, h; };
struct dm_clip { short x, y; u16 w, h; };
struct dm_put  { u32 total, at, kind; };
struct dm_data { u32 count, total, n; };
struct symbol  { u8 mask[128], px[512]; };
struct dm_icon { short x, y; struct symbol s; };
struct dm_set  { u32 color[NCOLOR]; u16 click_ms, near_, far_; u8 speed, swap;
                 u16 saver_s; u8 pattern[8], wall, rsv; char saver[64], wallpaper[64]; };
struct de      { u8 type, win, mods, buttons; short x, y; u16 w, h; };
#pragma pack(pop)

/* f32dsp.c; c = Nummer der Verbindung */
int  dsp_init(const char *name);        /* 0 = keine Oberflaeche             */
void dsp_end(void);                     /* vor dem Ende des Programms       */
void dsp_say(const char *text);         /* Meldung als Fenster               */
int  dsp_connect(void);                 /* -1 = keine mehr frei              */
void dsp_shut(unsigned c);
long dsp_write(unsigned c, u32 p, u32 len);
long dsp_read(unsigned c, u32 p, u32 len);
int  dsp_ready(unsigned c);             /* holt auch, was da ist             */
void dsp_wait(u32 ms);                  /* bis etwas kommt, hoechstens ms    */
#endif
