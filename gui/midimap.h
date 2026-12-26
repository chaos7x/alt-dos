/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - Tabellen des MIDI-Mappers (midimap.c liest, mmmidi.c spielt) */
#ifndef MIDIMAP_H
#define MIDIMAP_H
#define MM_NAME 32
#define MM_NPM  8                       /* Klangtabellen je Einstellung  */
#define MM_NKM  8                       /* Tastentabellen je Einstellung */
struct midimap {
    BYTE used;                          /* 1 Anschluss | 2 FM            */
    BYTE npm, nkm;
    BYTE dev[16], ch[16], pm[16];       /* je Quellkanal; pm FFh = keine */
    BYTE cvol[16], cprog[16];           /* Stand des Programms           */
    BYTE avol[16];                      /* Lautstaerke des Klangs, gilt  */
    char pn[MM_NPM][MM_NAME], kn[MM_NKM][MM_NAME];
    BYTE prog[MM_NPM][128], vol[MM_NPM][128], key[MM_NPM][128];
    BYTE km[MM_NKM][128];
    char tmp[MM_NAME];
    char path[128];
};
WORD mm_mapload(void);
#endif
