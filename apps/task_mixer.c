/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MIXER.EXE - Lautstaerke der Soundkarte zeigen und einstellen
 *
 *   MIXER                 alle Regler zeigen
 *   MIXER Regler Wert     Regler auf 0-100 setzen, z. B. MIXER MASTER 80,
 *                         und fuer den naechsten Start merken (mixini.c)
 *
 * Regler: MASTER, WAVE, FM, CD, LINE, MIC (was die Karte kennt).
 * In der 7.x stellt MIXER REC MIC|LINE ein, was aufgenommen wird.
 */
#include "fapi.h"
#include "util.h"
#include "mixini.h"

static const char *const names[6] = { "MASTER", "WAVE", "FM", "CD", "LINE", "MIC" };
static const char *const desc[6] = {
    "Gesamtlautst\x84rke", "Digitaler Ton (PLAY)", "FM-Synthese (OPL)",
    "CD-Audio", "Line-Eingang", "Mikrofon" };
static char args[FAPI_ARGLEN], w1[16], w2[16], info[64];
static unsigned char keep[MIX_N];

static void show(int c)
{
    unsigned v = AudMixer(c, 0xFFFF), i;
    if (FAPI_FAILED(v))
        return;
    puts("  ");
    puts(names[c]);
    for (i = slen(names[c]); i < 8; i++)
        putc(' ');
    put_num(v, 3, 0);
    puts(" %  ");
    for (i = 0; i < 20; i++)
        putc(i < (v + 2) / 5 ? (char)0xDB : (char)0xB0);
    puts("  ");
    puts(desc[c]);
    puts("\r\n");
}

void main(void)
{
    char *a;
    int c;
    unsigned v = 0, i;

    DosGetArgs(args);
    a = skip(args);
    if (a[0] == '/' && a[1] == '?') {
#ifdef FAPI32
        puts("Zeigt und stellt die Lautst\x84rke der Soundkarte ein.\r\n"
             "Die Werte gelten auch nach dem Neustart.\r\n\r\n"
             "MIXER [Regler Wert]\r\n"
             "MIXER REC MIC|LINE\r\n\r\n"
             "  Regler: MASTER, WAVE, FM, CD, LINE, MIC   Wert: 0-100\r\n"
             "  REC: was aufgenommen wird, Mikrofon oder Line-Eingang\r\n"
             "Beispiel: MIXER MASTER 80\r\n");
        return;
#endif
        puts("Zeigt und stellt die Lautst\x84rke der Soundkarte ein.\r\n"
             "Die Werte gelten auch nach dem Neustart.\r\n\r\n"
             "MIXER [Regler Wert]\r\n\r\n"
             "  Regler: MASTER, WAVE, FM, CD, LINE, MIC   Wert: 0-100\r\n"
             "Beispiel: MIXER MASTER 80\r\n");
        return;
    }
    if (FAPI_FAILED(AudInfo(info))) {
#ifdef FAPI32
        puts("MIXER: keine Soundkarte\r\n");
#else
        puts("MIXER: keine Soundkarte (SETUP /HW sucht den Treiber)\r\n");
#endif
        DosExit(1);
    }
    if (*a) {
        a = word(a, w1, sizeof(w1));
        word(skip(a), w2, sizeof(w2));
#ifdef FAPI32
        if (same(w1, "REC")) {
            if (!same(w2, "MIC") && !same(w2, "LINE")) {
                puts("MIXER: hinter REC geh\x94rt MIC oder LINE\r\n");
                DosExit(1);
            }
            if (FAPI_FAILED(AudMixer(AUDMIX_SOURCE, same(w2, "LINE")))) {
                puts("MIXER: diesen Eingang hat die Karte nicht\r\n");
                DosExit(1);
            }
            goto list;
        }
#endif
        for (c = 0; c < 6 && !same(w1, names[c]); c++)
            ;
        for (i = 0; w2[i] >= '0' && w2[i] <= '9'; i++)
            v = v * 10 + (w2[i] - '0');
        if (c == 6 || !w2[0] || w2[i] || v > 100) {
            puts("MIXER: Regler und Wert 0-100 angeben, z. B. MIXER MASTER 80\r\n");
            DosExit(1);
        }
        if (FAPI_FAILED(AudMixer(c, v))) {
            puts("MIXER: diesen Regler hat die Karte nicht\r\n");
            DosExit(1);
        }
        for (i = 0; i < MIX_N; i++)
            keep[i] = MIX_NONE;
        keep[c] = (unsigned char)v;
        if (mix_save(keep))             /* gilt jetzt, nur nicht dauerhaft */
            puts("MIXER: MIXER.INI nicht geschrieben, gilt bis zum Neustart\r\n");
    }
#ifdef FAPI32
list:
#endif
    puts(info);
    puts("\r\n");
    for (c = 0; c < 6; c++)
        show(c);
#ifdef FAPI32
    v = AudMixer(AUDMIX_SOURCE, 0xFFFF);
    if (!FAPI_FAILED(v))
        puts(v ? "  Aufnahme vom Line-Eingang\r\n" : "  Aufnahme vom Mikrofon\r\n");
#endif
}
