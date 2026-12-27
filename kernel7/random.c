/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Zufall: Folgenummern, Absenderports, Schluessel (NK_RANDOM)
 *
 * Der Vorrat (256 Bit) wird mit dem Zeitpunkt jedes Geraete-Interrupts und,
 * wo es ihn gibt, mit RDRAND vermengt. Heraus kommt nie er selbst, sondern
 * ChaCha20 (RFC 8439) mit ihm als Schluessel; die ersten 32 Byte ersetzen ihn
 * jedes Mal. Wer den heutigen Stand sieht, kennt also frueher Geliefertes
 * nicht. Ein 486 ohne beides hat kurz nach dem Start noch wenig Zufall:
 * Programme mengen eigenen dazu (apps/rnd.c). */
#include "kern.h"
#include "hal.h"

static uint32_t pool[8] = { 0x6D2B79F5, 0x9E3779B9, 0x7F4A7C15, 0xF39CC060,
                            0x5CEDC834, 0x1082276B, 0xF3A27251, 0xF86C6A11 };
static uint32_t pos, nonce;

#define ROL(x, n) ((x) << (n) | (x) >> (32 - (n)))

void rnd_mix(uint32_t v)
{
    uint32_t f = hal_irq_save(), i = pos++ & 7;
    pool[i] = ROL(pool[i] ^ v, 7) + pool[(i + 3) & 7];
    hal_irq_restore(f);
}

#define QR(a, b, c, d) (a += b, d = ROL(d ^ a, 16), c += d, b = ROL(b ^ c, 12), \
                        a += b, d = ROL(d ^ a, 8), c += d, b = ROL(b ^ c, 7))

/* 64 Byte; die erste Haelfte wird der neue Vorrat, die zweite fuer den Rufer */
static void block(uint32_t out[8])
{
    uint32_t x[16] = { 0x61707865, 0x3320646E, 0x79622D32, 0x6B206574 }, y[16];
    uint32_t f, i;
    uint64_t t = hal_clock();

    f = hal_irq_save();
    for (i = 0; i < 8; i++)
        x[4 + i] = pool[i];
    x[12] = nonce++;
    x[13] = (uint32_t)t;
    x[14] = (uint32_t)hal_cycles();
    x[15] = hal_random();
    memcpy(y, x, sizeof y);
    for (i = 0; i < 10; i++) {
        QR(x[0], x[4], x[8], x[12]);
        QR(x[1], x[5], x[9], x[13]);
        QR(x[2], x[6], x[10], x[14]);
        QR(x[3], x[7], x[11], x[15]);
        QR(x[0], x[5], x[10], x[15]);
        QR(x[1], x[6], x[11], x[12]);
        QR(x[2], x[7], x[8], x[13]);
        QR(x[3], x[4], x[9], x[14]);
    }
    for (i = 0; i < 8; i++) {
        pool[i] = x[i] + y[i];
        out[i] = x[8 + i] + y[8 + i];
    }
    hal_irq_restore(f);
}

void rnd_get(void *d, uint32_t n)
{
    uint32_t b[8], k;
    uint8_t *p = d;
    for (; n; n -= k, p += k) {
        block(b);
        k = n < sizeof b ? n : sizeof b;
        memcpy(p, b, k);
    }
    memset(b, 0, sizeof b);
    __asm__ volatile("" : : "r"(b) : "memory");     /* nicht wegoptimieren */
}

uint32_t rnd32(void)
{
    uint32_t v;
    rnd_get(&v, sizeof v);
    return v;
}
