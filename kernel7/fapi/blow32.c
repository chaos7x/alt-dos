/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 7.x - Blowfish fuer die Passphrase von Schluesseldateien (bcrypt,
 * apps/keyfile.c): dieselben Aufrufe wie apps/blow386.asm der 6.x, in C.
 * Die Anfangswerte (Nachkommastellen von Pi) legt tools/mkblow.py an.
 */
#pragma GCC optimize ("O2")

typedef unsigned long u32;

#define NBF     (18 + 4 * 256)

static const u32 pi_tab[NBF] = {
#include "blowpi.h"
};

static void enc(const u32 *st, u32 *b)
{
    const u32 *s = st + 18;
    u32 l = b[0], r = b[1], t;
    unsigned i;
    for (i = 0; i < 16; i++) {
        l ^= st[i];
        r ^= ((s[l >> 24] + s[256 + (l >> 16 & 255)]) ^ s[512 + (l >> 8 & 255)]) +
             s[768 + (l & 255)];
        t = l;
        l = r;
        r = t;
    }
    b[0] = r ^ st[17];
    b[1] = l ^ st[16];
}

void bf_init(u32 *st)
{
    unsigned i;
    for (i = 0; i < NBF; i++)
        st[i] = pi_tab[i];
}

void bf_enc(u32 *st, u32 *b) { enc(st, b); }

/* key und dat: je 16 Doppelworte, laufen um */
void bf_expand(u32 *st, const u32 *key, const u32 *dat)
{
    u32 b[2] = { 0, 0 };
    unsigned i;
    for (i = 0; i < 18; i++)
        st[i] ^= key[i & 15];
    for (i = 0; i < NBF; i += 2) {
        b[0] ^= dat[i & 15];
        b[1] ^= dat[(i & 15) + 1];
        enc(st, b);
        st[i] = b[0];
        st[i + 1] = b[1];
    }
}
