/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Ton dekodieren in einem eigenen Programm: \DOS\SYSTEM\SNDDEC.EXE
 *
 * SNDDEC ms Datei liest mit der Medien-Bibliothek (apps/medlib.h) und schreibt auf
 * Handle 1 erst struct snd_head, dann die Werte ab der Stelle ms, 16 Bit. Die Leitung
 * haelt es im Takt; ist niemand mehr dran, endet es. Rufer: gui/snddec.c */
#ifndef SNDDEC_H
#define SNDDEC_H
struct snd_head {
    uint32_t magic;                     /* SND_MAGIC */
    uint32_t rate, channels;
    uint32_t total;                     /* ms, 0 = unbekannt */
};
#define SND_MAGIC 0x31444E53            /* "SND1" */
#endif
