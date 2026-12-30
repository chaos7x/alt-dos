/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * avtab.c - Tabellen von libavcodec, die sich in Millisekunden rechnen lassen,
 * nicht in der Datei mitschleppen (150 KB): Sinusfenster (AAC, WMA), i^(4/3)
 * (AAC), Fenster von Vorbis. avblk.c ruft tab_init vor avcodec_open2. Steht
 * im Linklauf vor der Bibliothek ("-z muldefs"), ohne deren Kopfdateien, weil
 * die Felder dort "const" heissen.
 */
double sin(double), exp2(double), log2(double);
#define T(n) float ff_sine_##n[n] __attribute__((aligned(32)));
T(32) T(64) T(128) T(256) T(512) T(1024) T(2048)
/* 4096 und 8192 braucht keiner unserer Dekoder */
float *const ff_sine_windows[14] = { 0, 0, 0, 0, 0, ff_sine_32, ff_sine_64, ff_sine_128,
    ff_sine_256, ff_sine_512, ff_sine_1024, ff_sine_2048 };
void ff_init_ff_sine_windows(int i) { }
#ifndef NOAAC
float ff_cbrt_tab[8192];
#endif
#ifndef NOVORBIS
static float vw[8160] __attribute__((aligned(16)));    /* 32, 64 .. 4096     */
const float *const ff_vorbis_vwin[8] = { vw, vw + 32, vw + 96, vw + 224, vw + 480,
    vw + 992, vw + 2016, vw + 4064 };
#endif
#define PI2 1.57079632679489661923

/* art: 1 Sinusfenster, 2 i^(4/3), 4 Vorbis */
void tab_init(int art)
{
    int i, k, n;
    double x;
    if (art & 1)
        for (k = 5; k < 12; k++)
            for (n = 1 << k, i = 0; i < n; i++)
                ff_sine_windows[k][i] = sin((i + 0.5) * PI2 / n);
#ifndef NOAAC
    if (art & 2)
        for (i = 1; i < 8192; i++)
            ff_cbrt_tab[i] = exp2(log2(i) * 4 / 3);
#endif
#ifndef NOVORBIS
    if (art & 4)
        for (k = 0; k < 8; k++)
            for (n = 32 << k, i = 0; i < n; i++) {
                x = sin((i + 0.5) * PI2 / n);
                ((float *)ff_vorbis_vwin[k])[i] = sin(x * x * PI2);
            }
#endif
}
