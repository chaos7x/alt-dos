/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mixini.h - Lautstaerken merken (MIXER, CONTROL); Datei: include/mixini.h */
#ifndef APPS_MIXINI_H
#define APPS_MIXINI_H
#include "../include/mixini.h"

/* v[c] != MIX_NONE: Regler c so merken, die uebrigen bleiben.
   -> 0 = steht auf der Platte */
int mix_save(const unsigned char *v);

#endif
