/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - gemeinsame Teile von vio.c und vgagfx.c (Grafik in KCODE2)
 */
#ifndef VIOINT_H
#define VIOINT_H

struct session {
    unsigned char used;
    unsigned char row, col;
    unsigned char rows, top;        /* 23/1 normal, 25/0 Vollbild       */
    unsigned char lines;            /* Bildschirmzeilen 25/43/50        */
    unsigned char hidecur;          /* Cursor aus (Vollbild)            */
    signed char   owner;            /* Task, der Vollbild verlangt hat  */
    unsigned char srow, scol;       /* Cursor vor dem Vollbild          */
    unsigned      save;             /* gesicherter Inhalt (Einheit), 0 = keiner */
    unsigned      unit;
    char          title[13];
    signed char   mou_owner;        /* Task mit MouOpen, -1 = keiner    */
    unsigned char mou_show;         /* Zeiger zeigen                    */
    unsigned char mq_head, mq_n;    /* Warteschlange der Mausereignisse */
    unsigned char gfx;              /* Grafikmodus (13h), 0 = Text      */
    signed char   gfx_task;         /* Task mit dem Bildspeicher-Selektor */
    unsigned      gfx_sel;          /* ... dieser Selektor (0 = keiner) */
    unsigned      gfx_save;         /* Puffer: Bild + 768 Byte Palette  */
    unsigned char gfx_plane;        /* 12h/X: gewaehlte Ebene (VioSetPlane) */
    unsigned char gfx_page;         /* Mode X: sichtbare Seite (VioSetPage);
                                       SVGA8: 1 = Programm muss neu zeichnen */
    unsigned char attr;             /* Textfarbe fuer TTY (ANSI ESC[..m) */
    unsigned char ansi;             /* ANSI-Folgen auswerten (ANSI ON)  */
    unsigned char ast, np;          /* ANSI: Zustand, Zahl der Parameter */
    unsigned char par[6];           /* ANSI: Parameter                  */
    unsigned char arow, acol;       /* ANSI: ESC[s gemerkter Cursor     */
    unsigned char gfx_dir;          /* Direktzeichnen (VIOPL_DIRECT, 6.6) */
    unsigned char gfx_lost;         /* ... beim Wegschalten mitten im Zeichnen */
    unsigned      gfx_lsel, gfx_loff;   /* ... struct fapi_gdir des Programms */
    signed char   wtask;            /* im Fenster (5.7): Wirt (CONHOST), -1 = nein */
    unsigned char wses;             /* ... Sitzung des Wirts (GUI)      */
};

/* Grafikpuffer: 13h 64 KB Bild, 12h/X vier Ebenen zu 38400 Byte; Palette dahinter */
#define PLANE12     38400U
#define MODEX       0x58            /* 320x240x256 unverkettet, 2 Seiten */
#define PAGEX       19200U          /* Mode X: Seite je Ebene (80 x 240) */
#define SVGA8       0x5F            /* 640x480x256 ueber Fenster (VIO_SVGA8) */
#define PLANAR(m)   ((m) == 0x12 || (m) == MODEX)   /* 4 Ebenen zu 38400 */
#define GFX_IMG(m)  (PLANAR(m) ? 4UL * PLANE12 : 65536UL)
#define GFX_UNITS(m) ((unsigned)((GFX_IMG(m) + 768 + MEM_UNIT - 1) / MEM_UNIT))

extern struct session ses[NTASK];
extern int fg;
extern int kfg;                         /* Sitzung mit den Tasten (fg oder Fenster) */
extern unsigned char cur_dirty, hw_lines, mou_nbtn;
extern int mx, my;
extern unsigned char hw_gfx;            /* vgagfx.c: Karte steht auf 0 Text, 12h, 13h, X */
extern unsigned char gp_drawn;          /* vgagfx.c: Grafikzeiger gezeichnet */
extern unsigned char  vga_ok;           /* start.asm, aus dem Real Mode     */

void __far redraw(void);                      /* vio.c                            */

/* vgagfx.c liegt in KCODE2: fern */
int  __far gfx_in(void);
void __far gfx_out(void);
void __far gfx_hwreset(void);
void __far gptr_update(void);
void __far gptr_remove(void);

#endif
