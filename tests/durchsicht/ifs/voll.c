/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "fapi.h"
static char p[300], q[300];
static void num(unsigned n) { char t[6]; int i = 5; t[5] = 0; do { t[--i] = '0' + n % 10; n /= 10; } while (n); puts(t + i); }
static unsigned name(char *d, const char *v, unsigned n, unsigned l)
{
    unsigned k = 0, i;
    while (v[k]) { d[k] = v[k]; k++; }
    n = (n * 37) % 1000;
    d[k++] = '0' + n / 100; d[k++] = '0' + n / 10 % 10; d[k++] = '0' + n % 10;
    for (i = 0; i < l; i++) d[k++] = 'a' + i % 26;
    d[k] = 0;
    return k;
}
void main(void)
{
    unsigned n, h, ok = 0, bad = 0, r, m, mv, x;
    for (n = 0; n < 900; n++) {
        name(p, "D:\\V\\", n, 180);
        h = DosCreate(p);
        if (h >= 0xFF00) break;
        r = DosClose(h);
    }
    puts("angelegt "); num(n); puts("\n");
    for (m = 0; m < n; m++) { name(p, "D:\\V\\", m, 180); h = DosOpen(p); if (h < 0xFF00) { ok++; DosClose(h); } else bad++; }
    puts("da "); num(ok); puts(" fehlen "); num(bad); puts("\n");
    /* Verschieben ins volle Verzeichnis */
    for (mv = m = x = 0; m < 20; m++) {
        name(p, "D:\\A\\", m, 60); name(q, "D:\\V\\", m + 300 + n, 200);
        r = DosMove(p, q);
        if (r == 0) { mv++; continue; }
        h = DosOpen(p);
        if (h < 0xFF00) DosClose(h); else x++;
    }
    puts("verschoben "); num(mv); puts(" verschwunden "); num(x); puts("\n");
    for (m = 0; m < 200; m++) { name(p, "D:\\V\\X", m, 200); if (DosMkDir(p)) break; }
    puts("Ordner "); num(m); puts("\n");
    for (m = ok = 0; m < n; m++) { name(p, "D:\\V\\", m, 180); h = DosOpen(p); if (h < 0xFF00) { ok++; DosClose(h); } }
    puts("da "); num(ok); puts("\n");
}
