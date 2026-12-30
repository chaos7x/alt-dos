/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - CHKDSK /R: die Oberflaeche lesen, fuer alle Pruefkerne */
#include "chk.h"

#define CHUNK   128U                    /* 64 KB */

static void percent(uint32_t p)
{
    char t[] = "\r    Prozent gepr\x81" "ft";
    unsigned i = 4;
    do
        t[--i] = (char)('0' + p % 10);
    while (p /= 10);
    chk_out(t);
}

void chk_scan(uint32_t from, uint32_t end, uint32_t step, void (*bad)(uint32_t sec, uint32_t n))
{
    uint32_t s, n, k, m, pct = 0, one = (end - from) / 100 + 1;
    uint8_t *b = chk_mem(CHUNK * 512);

    if (!b) {
        chk_out("Zu wenig Arbeitsspeicher f\x81r die Suche nach defekten Sektoren.\n");
        return;
    }
    chk_out("Suche nach defekten Sektoren:\n");
    percent(0);
    for (s = from; s < end; s += n) {
        n = end - s < CHUNK ? end - s : CHUNK;
        if (chk_read(s, n, b))
            for (k = 0; k < n; k += m) {        /* eingrenzen */
                m = n - k < step ? n - k : step;
                if (m == n || chk_read(s + k, m, b))
                    bad(s + k, m);
            }
        if ((s + n - from) / one > pct) {
            pct = (s + n - from) / one;
            percent(pct);
        }
    }
    chk_out("\r100 Prozent gepr\x81" "ft\n");
    chk_free(b);
}
