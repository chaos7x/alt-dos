/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * keepcfg.h - mitgelieferte Dateien, die der Nutzer aendert: beim
 * Aktualisieren behalten, fuer SETUP und SYS (6.10, docs/SYSTEM-DATEN.md
 * "Eigene Einstellungen beim Aktualisieren").
 *
 * keep_cfg(to): to ist das Ziel "X:\DOS\...", noch nicht ueberschrieben.
 *   0  kopieren (keine solche Datei, fehlt, oder unveraendert von uns)
 *   1  nicht kopieren, die Datei gehoert dem Nutzer
 *   2  ebenso, aber to nennt jetzt NAME.NEW: dorthin die neue Fassung
 * Unveraendert heisst: CRC-32 einer je ausgelieferten Fassung. Aendert sich
 * eine dieser Dateien, kommt ihre CRC dazu, die alten bleiben stehen
 * (tools/keepcheck.py prueft es beim Bauen und nennt den Wert).
 */
#ifndef KEEPCFG_H
#define KEEPCFG_H

static const unsigned long keep_crc[] = {
    /* FIREWALL.INI */
    0xC987D68BUL, 0x1FAD1FCEUL, 0,
    /* HOSTS */
    0x16C8CFC2UL, 0,
    /* MDOS\CONFIG.SYS */
    0x5A7D784CUL, 0,
    /* MDOS\CONFIG.WIN */
    0x1A7501C3UL, 0,
    /* MDOS\DOSBOX.INI */
    0x36EBBEC8UL, 0xF9A554B2UL, 0xD1C6C51DUL, 0x2288466BUL, 0xD19E4C17UL,
    0x3904111AUL, 0x0825D7FDUL, 0x642FBE80UL, 0x2C4E5BECUL, 0x66B55BE0UL,
    0x4D9B8407UL, 0x90CAADAAUL, 0x1B832437UL, 0,
    /* LINUX.MAC */
    0xA385BE92UL, 0x29636F00UL, 0x027BFA0AUL, 0x929CFB74UL, 0x6F49552AUL,
    0x5CF6BED7UL, 0x0E9CF057UL, 0xB895704AUL, 0x787B4E4FUL, 0xF49CC80BUL,
    0x35B62DEDUL, 0xE3D5FC80UL, 0xCF4CFB8FUL, 0x43F0BC35UL, 0x02A4B851UL, 0
};
/* Reihenfolge wie keep_crc; neu = 1: neue Fassung als NAME.NEW daneben
   (die uebrigen bestehen nur aus Kommentaren) */
static const struct { const char *name; unsigned char neu; } keep_nam[] = {
    { "DOS\\SYSTEM\\FIREWALL.INI", 0 },
    { "DOS\\SYSTEM\\HOSTS", 0 },
    { "DOS\\MDOS\\CONFIG.SYS", 0 },
    { "DOS\\MDOS\\CONFIG.WIN", 0 },
    { "DOS\\MDOS\\DOSBOX.INI", 1 },
    { "DOS\\LINUX.MAC", 1 },
    { 0, 0 }
};

static int keep_cfg(char *to)
{
    static unsigned char b[512];
    unsigned long c = 0xFFFFFFFFUL;
    unsigned h, n, i, k, t, s = 0;

    for (t = 0; keep_nam[t].name && !same(keep_nam[t].name, to + 3); t++) {
        while (keep_crc[s])
            s++;
        s++;
    }
    if (!keep_nam[t].name)
        return 0;
    h = DosOpen(to);
    if (FAPI_MISSING(h))                /* gibt es noch nicht            */
        return 0;
    if (!FAPI_FAILED(h)) {
        while ((n = DosRead(h, b, sizeof(b))) != 0 && !FAPI_FAILED(n))
            for (i = 0; i < n; i++) {
                c ^= b[i];
                for (k = 0; k < 8; k++)
                    c = (c & 1) ? (c >> 1) ^ 0xEDB88320UL : c >> 1;
            }
        DosClose(h);
        for (c = ~c; !n && keep_crc[s]; s++)
            if (keep_crc[s] == c)
                return 0;
    }
    if (!keep_nam[t].neu)
        return 1;
    for (i = slen(to); to[i] != '.'; i--)
        ;
    to[i + 1] = 'N';
    to[i + 2] = 'E';
    to[i + 3] = 'W';
    return 2;
}
#endif
