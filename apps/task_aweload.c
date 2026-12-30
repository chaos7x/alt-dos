/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AWELOAD.EXE - Klangbank (SoundFont) fuer den Wavetable der AWE32/AWE64
 *
 *   AWELOAD [Datei]   Bank laden; ohne Datei X:\DOS\SYSTEM\SFBANK\SYNTHGM.SBK
 *                     (Rueckfall X:\DOS\SYSTEM\SYNTHGM.SBK), Name ohne Pfad
 *                     auch in X:\DOS\SYSTEM\SFBANK
 *                     (X = Startlaufwerk). SoundFont 1 (.SBK, Creative)
 *                     und SoundFont 2 (.SF2).
 *   AWELOAD /U        Bank entfernen: MIDI wieder an den MPU-401
 *
 * Lesen und Umrechnen in awebank.c (gemeinsam mit CTLAWE.EXE).
 * Die SoundFont-Dateien selbst (SYNTHGM.SBK usw.) gehoeren Creative/E-mu
 * und liegen den Treiberdisketten der Karte bei - nicht AT-DOS.
 */
#include "fapi.h"
#include "util.h"
#include "awebank.h"

static char args[FAPI_ARGLEN], file[FAPI_PATHLEN], pv[FAPI_PATHLEN];

static void fail(const char *m)
{
    puts("AWELOAD: ");
    puts(m);
    puts("\r\n");
    DosExit(1);
}

static int there(void)
{
    unsigned h = DosOpen(file);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}

void main(void)
{
    char *a;
    unsigned c;

    DosGetArgs(args);
    a = skip(args);
    if (a[0] == '/' && (a[1] == '?' )) {
        puts("AWELOAD [Datei]  Klangbank (SBK/SF2) f\x81r den Wavetable der AWE32/64 laden\r\n"
             "                 ohne Datei: \\DOS\\SYSTEM\\SFBANK\\SYNTHGM.SBK des Startlaufwerks,\r\n"
             "                 Name ohne Pfad: erst hier, dann in \\DOS\\SYSTEM\\SFBANK\r\n"
             "AWELOAD /U       Klangbank entfernen (MIDI wieder an den MPU-401)\r\n");
        return;
    }
    if (awe_ram() == AWE_NOCARD)
        fail("keine AWE32/AWE64 (EMU8000) gefunden");
    if (a[0] == '/' && (a[1] == 'U' || a[1] == 'u')) {
        awe_unload();
        puts("AWELOAD: Klangbank entfernt\r\n");
        return;
    }
    if (*a) {                           /* Name ohne Pfad: erst hier,  */
        word(a, file, sizeof(file));    /* dann in \DOS\SYSTEM\SFBANK */
        for (c = 0; file[c] && file[c] != '\\' && file[c] != ':'; c++)
            ;
        if (!there() && !file[c]) {
            scopy(pv, file, sizeof(pv));
            awe_path(file, pv);
        }
    } else {                            /* Vorgabe; alter Ort Rueckfall */
        awe_path(file, "SYNTHGM.SBK");
        if (!there()) {
            scopy(pv, file, sizeof(pv));
            file[3] = 0;
            scat(file, "DOS\\SYSTEM\\SYNTHGM.SBK", sizeof(file));
            if (!there())
                scopy(file, pv, sizeof(file));
        }
    }
    c = awe_load(file, 0);
    if (ab.nofit)
        puts("AWELOAD: zu wenig RAM auf der Karte - nur ROM-Kl\x84nge\r\n");
    switch (c) {
    case AWE_E_OPEN:
        puts("AWELOAD: ");
        puts(file);
        puts(" nicht gefunden\r\n"
             "  Die Klangbank (SYNTHGM.SBK) liegt den Treiberdisketten der Karte bei;\r\n"
             "  abgelegt wird sie in \\DOS\\SYSTEM\\SFBANK des Startlaufwerks.\r\n");
        DosExit(1);
    case AWE_E_TYPE:
        fail("keine SoundFont-Datei");
    case AWE_E_SHORT:
        fail("Datei unvollst\x84ndig");
    case AWE_E_FILE:
        fail("Datei unvollst\x84ndig oder zu gro\xE1 (Abschnitt \x81""ber 64 bzw. 256 KB)");
    case AWE_E_SAMPLE:
        fail("Fehler beim Laden der Samples");
    case AWE_E_ZONES:
        fail("zu viele Zonen oder kein Kernelsegment frei");
    case AWE_E_PRESET:
        fail("Treiber nimmt die Presets nicht");
    }
    puts("AWELOAD: ");
    puts(file);
    puts(ab.ver == 1 ? " (SoundFont 1)" : " (SoundFont 2)");
    puts("\r\n  ");
    put_num(ab.presets, 0, 0);
    puts(" Presets, ");
    put_num(ab.zones, 0, 0);
    puts(" Zonen");
    if (ab.ram_ok) {
        puts(", ");
        put_num((ab.smpl + 1023) >> 10, 0, 0);
        puts(" KB Samples im RAM der Karte");
    }
    if (ab.skipped) {
        puts(", ");
        put_num(ab.skipped, 0, 0);
        puts(ab.norom && !ab.nofit ? " Zonen fehlen (Karte ohne GM-ROM)" : " Zonen ohne Platz \x81""bergangen");
    }
    puts("\r\n");
    if (!ab.presets) {                        /* nichts spielbar: MIDI bleibt  */
        puts("  Keine Kl\x84nge geladen - MIDI geht weiter an FM bzw. MPU-401.\r\n");
        DosExit(1);
    }
}
