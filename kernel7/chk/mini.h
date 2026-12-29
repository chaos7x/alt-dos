/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MINI_H
#define MINI_H
void mini_start(const struct chk *c, uint32_t hidden);
void mini_end(void);                    /* gibt den Speicher frei */
#endif
