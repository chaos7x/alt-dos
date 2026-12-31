/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * cmddir.h - Umzug der Textprogramme nach \DOS\COMMAND (6.10,
 * docs/SYSTEM-DATEN.md "Textprogramme"), fuer SETUP und SYS.
 *
 * cmd_moved(neu): neu ist eben nach X:\DOS\COMMAND\NAME kopiert - die alte
 * Fassung X:\DOS\NAME loeschen, sonst laegen beide da (und beim
 * Aktualisieren reichte der Platz nicht). Nur, was sicher von uns ist: ein
 * FX-Programm bzw. eine Stapeldatei gleichen Inhalts. In \DOS kann auch ein
 * MS-DOS mit FORMAT.COM, MEM.EXE usw. liegen, das bleibt.
 */
#ifndef CMDDIR_H
#define CMDDIR_H
#define CMD_DIR "DOS\\COMMAND\\"        /* hinter "X:\"                  */

static void cmd_moved(const char *neu)
{
    static char p[FAPI_PATHLEN];
    static unsigned char a[64], b[64];
    static struct fapi_finfo at;
    unsigned long pos;
    unsigned h, h2, i, n, ours = 0;

    p[0] = neu[0];
    p[1] = 0;
    scat(p, ":\\DOS\\", sizeof(p));
    scat(p, neu + 3 + sizeof(CMD_DIR) - 1, sizeof(p));
    h = DosOpen(p);
    if (FAPI_FAILED(h))
        return;
    n = DosRead(h, a, sizeof(a));
    if (match(p, "*.CMD")) {
        h2 = DosOpen(neu);
        if (!FAPI_FAILED(h2)) {
            for (ours = 1; ours; n = DosRead(h, a, sizeof(a))) {
                if (FAPI_FAILED(n) || DosRead(h2, b, sizeof(b)) != n)
                    ours = 0;
                else if (!n)
                    break;
                for (i = 0; ours && i < n; i++)
                    ours = a[i] == b[i];
            }
            DosClose(h2);
        }
    } else if (n == sizeof(a) && a[0] == 'M' && a[1] == 'Z') {
        pos = a[0x3C] | ((unsigned)a[0x3D] << 8);
        if (!a[0x3E] && !a[0x3F] && !FAPI_FAILED(DosSeek(h, &pos)) && DosRead(h, a, 2) == 2)
            ours = a[0] == 'C' && a[1] == 'H';      /* include/fx.h      */
    }
    DosClose(h);
    if (!ours)
        return;
    at.mask = 1;                        /* Schreibschutz weg             */
    at.attr = 0;
    DosSetFInfo(p, &at);
    DosDelete(p);
}
#endif
