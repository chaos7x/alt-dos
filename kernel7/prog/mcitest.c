/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MCITEST datei - Pruefprogramm: schickt jede Zeile als MCI-Befehl und zeigt die Antwort.
 * "sleep n" wartet n ms, "!datei" spielt einen Klang, "!!datei" nebenher in Schleife, "!!" still. Nicht auf den Abbildern, recui.py kopiert es sich.
 */
#include "atgui.h"

static char f[FAPI_PATHLEN], t[4096], a[256];

int main(void)
{
    unsigned h, n, i, k, e;
    DosGetArgs(f);
    for (i = 0; f[i] == ' '; i++)
        ;
    h = DosOpen(f + i);
    n = FAPI_FAILED(h) ? FAPI_ERROR : DosRead(h, t, sizeof t - 1);
    if (FAPI_FAILED(n))
        return 1;
    for (i = 0; i < n; i = k + 1) {
        for (k = i; k < n && t[k] != '\n'; k++)
            if (t[k] == '\r')
                t[k] = 0;
        t[k] = 0;
        if (!t[i])
            continue;
        puts(t + i);
        if (t[i] == 's' && t[i + 1] == 'l') {
            for (e = 0, i += 6; t[i]; i++)
                e = e * 10 + (unsigned)(t[i] - '0');
            DosSleep(e);
        } else if (t[i] == '!') {       /* Klang wie sndPlaySound, "!!": nebenher in Schleife */
            puts(GuiPlaySound(t[i + 1] == '!' ? t[i + 2] ? t + i + 2 : 0 : t + i + 1,
                              t[i + 1] == '!' ? SND_ASYNC | SND_LOOP | SND_NODEFAULT
                              : SND_SYNC | SND_NODEFAULT) ? " = ja" : " = nein");
        } else {
            a[0] = 0;
            e = (unsigned)GuiMciSend(t + i, a, sizeof a);
            puts(" = ");
            if (e) {
                GuiMciError(e, a, sizeof a);
                GuiAnsiToOem(a, a);
            }
            puts(a);
        }
        puts("\r\n");
    }
    puts("fertig\r\n");
    return 0;
}
