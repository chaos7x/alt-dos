/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ressourcen, wie rc.py sie ablegt: Name oder Nummer, Inhalt wie bei Win16 */
#ifndef WIN_H
#define WIN_H
#include <stdint.h>
enum { W_STR = 1, W_BMP, W_MENU, W_DLG, W_ACC };
struct w_res { int kind, id; const char *name; const uint8_t *data; };
extern const struct w_res w_res[];
#endif
