/* SPDX-License-Identifier: GPL-2.0-or-later */
/* gcmtest - AES-GCM und AES-GMAC aus apps/crypto.c: gibt je Laenge Pruefsumme
   und Kennzeichen aus, gcmtest.py vergleicht mit einer fremden Fassung */
#include "apps/fapi.h"
#include "apps/crypto.h"

static u8 buf[16700];
static struct gcm g;
static const unsigned len[] = { 0, 1, 15, 16, 17, 31, 32, 33, 64, 255, 4096, 4111, 16384, 16400 };

static void hx(const u8 *p, unsigned n)
{
    static char t[3];
    for (; n; n--, p++) {
        t[0] = "0123456789abcdef"[*p >> 4];
        t[1] = "0123456789abcdef"[*p & 15];
        puts(t);
    }
}

static void fill(unsigned n, unsigned k)
{
    unsigned i;
    for (i = 0; i < n; i++)
        buf[i] = (u8)(i * 7 + (i >> 8) + k);
}

void main(void)
{
    static u8 key[32], iv[12], tag[16], h[32];
    static struct sha256 s;
    unsigned i, kl;
    for (i = 0; i < 32; i++)
        key[i] = (u8)(i * 11 + 3);
    for (i = 0; i < 12; i++)
        iv[i] = (u8)(0xF0 + i);
    for (kl = 16; kl <= 32; kl += 16)
        for (i = 0; i < sizeof(len) / sizeof(len[0]); i++) {
            gcm_keyl(&g, key, kl);
            fill(len[i] + 32, i);       /* die ersten 32 Byte sind die AAD */
            gcm_seal(&g, iv, buf, 32, buf + 32, len[i], tag);
            sha256_init(&s);
            sha256_add(&s, buf, len[i] + 32);
            sha256_end(&s, h);
            hx(h, 8);
            hx(tag, 16);
            if (gcm_open(&g, iv, buf, 32, buf + 32, len[i], tag))
                puts(" OPEN");
            fill(0, 0);
            gcm_seal(&g, iv, buf, len[i] + 32, buf, 0, tag);    /* GMAC  */
            puts(" ");
            hx(tag, 16);
            tag[3] ^= 1;
            if (!gcm_open(&g, iv, buf, len[i] + 32, buf, 0, tag))
                puts(" FALSCH");
            puts("\r\n");
        }
}
