/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * mixini.h - gemerkte Lautstaerken, X:\DOS\SYSTEM\MIXER.INI (6.9, 5.9)
 *
 * Eine Zeile je Regler, den der Nutzer einmal gestellt hat ("MASTER=80",
 * 0-100). Es schreiben MIXER und die Systemsteuerung (apps/mixini.c); der
 * Kernel (audio.c) liest die Datei beim Start und stellt die Regler, sobald
 * ein Tontreiber da ist. Beide lesen mit derselben Routine. Unbekannte
 * Zeilen werden uebergangen; erkannt werden Regler an zwei Buchstaben.
 */
#ifndef MIXINI_H
#define MIXINI_H

#define MIX_N     6                     /* AUDMIX_MASTER bis AUDMIX_MIC   */
#define MIX_NONE  0xFF                  /* nicht gemerkt                  */
#define MIX_MAX   160                   /* gelesen wird nur der Anfang    */

#ifdef MIXINI_PARSE
/* b: n Byte Text -> v[MIX_N]; Regler ohne Zeile bleiben, wie sie sind */
static void mix_parse(const char *b, unsigned n, unsigned char *v)
{
    static const char key[] = "MAWAFMCDLIMI";
    unsigned i, c, w;
    for (i = 0; i < n; i++) {
        for (c = 0; c < MIX_N; c++)
            if (i + 1 < n && (b[i] & 0xDF) == key[2 * c] &&
                (b[i + 1] & 0xDF) == key[2 * c + 1])
                break;
        while (i < n && b[i] != '=' && b[i] != '\n')
            i++;
        if (i < n && b[i] == '=' && ++i < n && b[i] >= '0' && b[i] <= '9') {
            for (w = 0; i < n && b[i] >= '0' && b[i] <= '9' && w <= 100; i++)
                w = w * 10 + (b[i] - '0');
            if (c < MIX_N && w <= 100)
                v[c] = (unsigned char)w;
        }
        while (i < n && b[i] != '\n')
            i++;
    }
}
#endif

#endif
