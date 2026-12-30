/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32, innen */
#ifndef LIB_H
#define LIB_H
#include <stddef.h>
#include "fapi32.h"
#include "../prog/nk.h"

uint16_t cp437_uni(uint8_t c);          /* utf.c, wie im Kernel */
uint8_t  uni_cp437(uint16_t u);
uint32_t utf8_put(char *d, uint16_t u);
uint16_t utf8_get(const char **s, uint32_t *len);
uint16_t uni_up(uint16_t u);

void    *memcpy(void *d, const void *s, size_t n);
void    *memset(void *d, int c, size_t n);
int      memcmp(const void *a, const void *b, size_t n);
unsigned lib_len(const char *s);
char     lib_up(char c);                /* CP437 */
unsigned lib_err(int32_t r);            /* NK_E_* -> FAPI_ERR_* */
/* CP437 -> UTF-8 mit 0 am Ende; Laenge, 0 = passt nicht in max */
unsigned lib_utf8(char *d, unsigned max, const char *s);
void     lib_cp437(char *d, unsigned max, const char *s, uint32_t n);
/* ganzer Pfad fuer die native API, statischer Puffer 0 oder 1; 0 = Fehler */
char    *lib_path(const char *name, int nr, unsigned *len);
void     lib_find_end(void);            /* gemerktes Verzeichnis zu */
unsigned lib_fat(uint32_t t);           /* Sekunden -> Datum << 16 | Zeit */
unsigned lib_ticks(uint64_t us);
uint32_t lib_unix(unsigned date, unsigned time);

extern char lib_cur[26][FAPI_CURDIRLEN];        /* "" = Stammverzeichnis */
extern unsigned lib_disk;               /* 0 = A: */
void     lib_env_init(const char *env, uint32_t len);
unsigned lib_env_pack(char *d);         /* Laenge fuer NK_PROC_START, 0 = zu gross */

unsigned lib_sel_extra(int32_t *h);     /* NET_SELECT: weitere Handles (bis 16) */
int32_t  lib_con(void);                 /* Handle der Konsole */
/* Strg+C: gehoert dem Programm nur, solange es einen Handler hat oder auf
 * ein Kind wartet; sonst beendet es, wer dieses gestartet hat */
extern int32_t lib_brk;                 /* Ereignis oder -1 */
int      lib_brk_hold(void);            /* anmelden, 1 = war es schon */
void     lib_brk_drop(void);
int      lib_brk_poll(void);            /* 1 = Handler lief */
void     lib_brk_call(void);

#endif
