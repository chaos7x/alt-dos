/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Eingaben aufzeichnen und abspielen (journal.c, user.c, u16x.c) */
#ifndef JOURNAL_H
#define JOURNAL_H
/* wie struct GUIJOURNAL in apps/atgui.h (festgeschrieben) */
struct jnl_ev {
    WORD  msg;                          /* WM_MOUSEMOVE.., WM_KEYDOWN     */
    WORD  pl, ph;                       /* Maus: Stelle auf dem Schirm    */
    DWORD t;                            /* ms: Zeitpunkt; Abspielen: Pause davor */
    WORD  k;                            /* Taste wie KbdCharIn; Maustasten */
    WORD  sh;                           /* KBDSHIFT_*, JE_REL             */
    HWND  top;                          /* Hauptfenster                   */
    short ox, oy;                       /* dessen linke obere Ecke        */
};
struct jnl_em { WORD msg, pl, ph; DWORD time; };        /* EVENTMSG       */
#define JE_REL   0x8000                 /* pl/ph ab der Ecke von top      */
#define WM_JOURNAL 0x0313               /* wp:                            */
#define JN_DATA  1                      /* es gibt Aufgezeichnetes        */
#define JN_STOP  2                      /* Strg+Untbr beim Aufzeichnen    */
#define JN_EMPTY 3                      /* alles abgespielt               */
#define JN_BREAK 4                      /* Strg+Untbr: abgebrochen        */
#define J_REC  1
#define J_HOOK 2
#define J_PLAY 4
extern BYTE __far jnl_on;
extern BYTE __far dsk_in;
extern BYTE mswap, cs_on;               /* user.c */
void mouse_event(short x, short y, BYTE btn);
void key_event(WORD k);
void menu_abort(HWND h);                /* menu.c */
void jnl_mouse(short x, short y, BYTE btn);
int  jnl_key(WORD k);
void jnl_play(void);
int  jnl_hook_more(void);
int  jnl_hook_next(struct jnl_em FAR *o);
void jnl_hook_set(int on);
WORD kb_shift(WORD was);
#define ALTKEYN 0x23
extern const char __far altkey[ALTKEYN];
BYTE key_vk(WORD k, WORD sh);
BYTE vk_oem(BYTE vk, int shift, int altgr);
#endif
