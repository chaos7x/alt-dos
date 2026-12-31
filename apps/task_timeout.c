/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TIMEOUT.EXE - in Stapeldateien warten, wie timeout von Windows:
 *
 *   TIMEOUT /T Sekunden [/NOBREAK]
 *
 * Zaehlt sichtbar herunter; eine Taste bricht ab (mit /NOBREAK nur
 * Strg+C). /T -1 wartet auf eine Taste.
 */
#include "fapi.h"
#include "util.h"

static char args[FAPI_ARGLEN];

void main(void)
{
    char *a, w[16];
    int have = 0, nobreak = 0, want = 0, neg = 0;
    unsigned k;
    unsigned long t = 0;

    DosGetArgs(args);
    for (a = skip(args); *a; a = skip(a)) {
        a = word(a, w, sizeof(w));
        if (want || (w[0] >= '0' && w[0] <= '9') || (w[0] == '-' && w[1] >= '0')) {
            neg = w[0] == '-';
            t = 0;
            for (k = neg; w[k] >= '0' && w[k] <= '9'; k++)
                t = (t << 3) + (t << 1) + (unsigned)(w[k] - '0');
            have = !w[k] && k > (unsigned)neg && k < 11 && t <= (neg ? 1UL : 99999UL);
            want = 0;
            continue;
        }
        if (w[0] == '/' && w[1] == '?') {
            puts("Wartet die angegebene Zeit oder bis zu einem Tastendruck.\r\n\r\n"
                 "TIMEOUT /T Sekunden [/NOBREAK]\r\n\r\n"
                 "  /T        Sekunden (-1 = auf eine Taste warten), bis 99999\r\n"
                 "  /NOBREAK  Tasten nicht beachten (nur Strg+C)\r\n");
            return;
        }
        if ((w[0] == '/' || w[0] == '-') && up(w[1]) == 'T' && !w[2]) { want = 1; continue; }
        if ((w[0] == '/' || w[0] == '-') && same(w + 1, "NOBREAK")) { nobreak = 1; continue; }
        puts("FEHLER: Ung\x81ltige Syntax. TIMEOUT /? zeigt die Bedienung.\r\n");
        DosExit(1);
    }
    if (!have) {
        puts("FEHLER: Ung\x81ltige Syntax. TIMEOUT /? zeigt die Bedienung.\r\n");
        DosExit(1);
    }
    if (neg && t) {
        puts("Dr\x81" "cken Sie eine beliebige Taste . . .");
        KbdCharIn();
        puts("\r\n");
        return;
    }
    for (;; t--) {
        puts("\rWartezeit: ");
        put_num(t, 0, 0);
        puts(nobreak ? " Sekunden, Strg+C zum Beenden . . . " :
                       " Sekunden, weiter mit beliebiger Taste . . . ");
        if (!t)
            break;
        for (k = 0; k < 10; k++) {
            DosSleep(100);
            if (!nobreak && KbdPeek()) {
                KbdCharIn();
                puts("\r\n");
                return;
            }
        }
    }
    puts("\r\n");
}
