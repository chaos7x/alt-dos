/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - CLOCK: Uhr mit Zeigern, Beispiel fuer ein Fenster, dessen
 * Groesse sich aendern laesst. Rechnet nur einmal je Sekunde. */
#include "dsp.h"

#define MAX     512                     /* groesstes Zifferblatt */
#define FACE    0xC0C0C0
static uint8_t bits[MAX * MAX / 8];
static int n;                           /* Kantenlaenge, Vielfaches von 8 */
static int W = 200, H = 220;

/* sin(i * 6 Grad) * 16384 fuer i = 0-15 */
static const int16_t sn[16] = { 0, 1713, 3406, 5063, 6664, 8192, 9630, 10963,
                                12176, 13255, 14189, 14968, 15582, 16026,
                                16294, 16384 };
static int sine(int i)                  /* in 1/60 der Runde */
{
    i %= 60;
    if (i < 0)
        i += 60;
    return i < 15 ? sn[i] : i < 30 ? sn[30 - i] : i < 45 ? -sn[i - 30]
                                                        : -sn[60 - i];
}
/* Richtung a in 1/3600 der Runde, Abstand r: zwischen den 60 Werten gerade */
static void at(int a, int r, int *x, int *y)
{
    int i = a / 60, f = a % 60;
    int s = sine(i) * (60 - f) + sine(i + 1) * f;
    int c = sine(i + 15) * (60 - f) + sine(i + 16) * f;
    *x = n / 2 + s / 60 * r / 16384;
    *y = n / 2 - c / 60 * r / 16384;
}
static void dot(int x, int y, int w)
{
    int i, k;
    for (k = y - w / 2; k < y - w / 2 + w; k++)
        for (i = x - w / 2; i < x - w / 2 + w; i++)
            if (i >= 0 && k >= 0 && i < n && k < n)
                bits[k * (n / 8) + (i >> 3)] |= (uint8_t)(0x80 >> (i & 7));
}
static void line(int a, int r0, int r1, int w)
{
    int x0, y0, x1, y1, dx, dy, s, i;
    at(a, r0, &x0, &y0);
    at(a, r1, &x1, &y1);
    dx = x1 - x0;
    dy = y1 - y0;
    s = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx)
                                                  : (dy < 0 ? -dy : dy);
    for (i = 0; i <= s; i++)
        dot(x0 + (s ? dx * i / s : 0), y0 + (s ? dy * i / s : 0), w);
}
static uint32_t now(void)
{
    struct nk_sysinfo i;
    nk1(NK_SYSINFO, &i);
    return i.time % 86400;
}
static void draw(uint32_t t)
{
    char s[] = "00:00:00";
    int i, r = n / 2 - 4, h = (int)(t / 3600), m = (int)(t / 60 % 60);
    memset(bits, 0, (size_t)(n * n / 8));
    for (i = 0; i < 60; i++)
        line(i * 60, i % 5 ? r - 2 : r - r / 10, r, i % 5 ? 1 : 2);
    line((h % 12) * 300 + m * 5, 0, r / 2, 5);
    line(m * 60 + (int)(t % 60), 0, r * 4 / 5, 3);
    line((int)(t % 60) * 60, 0, r * 9 / 10, 1);
    dsp_mono(1, (W - n) / 2, (H - 20 - n) / 2, (unsigned)n, (unsigned)n, bits,
             (unsigned)n / 8, 0, FACE);
    for (i = 0; i < 3; i++, t /= 60) {
        uint32_t k = i < 2 ? t % 60 : t;
        s[7 - i * 3] = (char)('0' + k % 10);
        s[6 - i * 3] = (char)('0' + k / 10);
    }
    dsp_text(1, (W - 64) / 2, H - 20, s, 0, FACE);
}
static void fit(void)
{
    n = (W < H - 20 ? W : H - 20) & ~7;
    n = n > MAX ? MAX : n < 16 ? 16 : n;
}

void _start(const char *args)
{
    struct de e;
    uint32_t t = 86400;
    uint64_t us;
    (void)args;
    dsp_start();
    fit();
    dsp_open(1, (unsigned)W, (unsigned)H, FACE, DW_SIZEABLE, "Uhr");
    for (;;) {
        int again = 0;
        nk1(NK_CLOCK, &us);
        /* alle 250 ms nachsehen reicht, die Sekunde ist nicht laenger */
        while (dsp_event(&e, again ? 0 : 250)) {
            if (e.type == DE_CLOSE)
                nk_exit(0);
            if (e.type == DE_SIZE) {
                W = e.w;
                H = e.h;
                fit();
                dsp_sized(1);
            }
            again |= e.type == DE_EXPOSE || e.type == DE_SIZE;
        }
        if (again || now() != t) {
            t = now();
            draw(t);
        }
    }
}
