/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Pruefprogramm fuer Signieren und X25519 ueber den Kamm (apps/ed25519.c)
   auf dem Entwicklungsrechner:
     gcc -DCRYPTO_HOST -DED_SIGN -I apps -o et tools/edtest.c \
         apps/ed25519.c apps/sha512.c apps/crypto.c
     ./et | python3 tools/edtest.py
   Zeile: Startwert|Nachricht|Schluessel|Unterschrift|X25519 */
#include <stdio.h>
#include <stdlib.h>
#include "crypto.h"
static void hx(const u8 *p, unsigned n, char e) { while (n--) printf("%02x", *p++); putchar(e); }
int main(int argc, char **argv)
{
    static u8 seed[32], m[200], pk[32], sig[64], x[32], y[32];
    unsigned r, i, n;
    srand(argc > 1 ? atoi(argv[1]) : 1);
    for (r = 0; r < 200; r++) {
        for (i = 0; i < 32; i++)
            seed[i] = r == 0 ? 0 : r == 1 ? 255 : (u8)(rand() >> 7);
        n = r % 200;
        for (i = 0; i < n; i++)
            m[i] = (u8)(rand() >> 7);
        ed25519_pub(pk, seed);
        ed25519_sign(sig, m, n, seed, pk);
        x25519_pub(x, seed);
        x25519_base(y, seed);
        if (ed25519_verify(pk, m, n, sig) || !cr_eq(x, y, 32))
            printf("FEHLER %u\n", r);
        sig[r % 64] ^= 4;
        if (!ed25519_verify(pk, m, n, sig))
            printf("FEHLER falsche Unterschrift angenommen %u\n", r);
        sig[r % 64] ^= 4;
        hx(seed, 32, '|'); hx(m, n, '|'); hx(pk, 32, '|'); hx(sig, 64, '|'); hx(x, 32, '\n');
    }
    return 0;
}
