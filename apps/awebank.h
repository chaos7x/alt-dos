/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * awebank.h - Klangbank in die AWE32/AWE64 laden (awebank.c). Dateinamen
 * in der Codepage (OEM). fapi.h vorher einbinden.
 */
#ifndef AWEBANK_H
#define AWEBANK_H

#define AWE_NOCARD  0xFFFFFFFFUL

/* Ergebnis von awe_load/awe_peek; bis AWE_E_FILE bleibt die alte Bank */
#define AWE_E_CARD      1       /* keine AWE32/64                        */
#define AWE_E_OPEN      2       /* Datei nicht gefunden                  */
#define AWE_E_TYPE      3       /* keine SoundFont-Datei                 */
#define AWE_E_SHORT     4       /* Abschnitte fehlen                     */
#define AWE_E_FILE      5       /* unvollstaendig oder zu gross          */
#define AWE_E_SAMPLE    6       /* Fehler beim Laden der Samples         */
#define AWE_E_ZONES     7       /* zu viele Zonen, kein Kernelsegment    */
#define AWE_E_PRESET    8       /* Treiber nimmt die Presets nicht       */
#define AWE_E_EMPTY     9       /* nichts spielbar                       */
#define AWE_E_STOP      10      /* prog hat abgebrochen                  */

extern struct awe_bank {
    int ver;                    /* 1 = SBK, 2 = SF2                      */
    unsigned long smpl;         /* Byte Samples in der Datei             */
    unsigned presets, zones;    /* awe_peek: nur presets (alle der Datei) */
    unsigned skipped;           /* Zonen ohne Platz                      */
    unsigned char ram_ok;       /* Samples im RAM der Karte              */
    unsigned char nofit;        /* zu wenig RAM: nur ROM-Klaenge         */
    unsigned char norom;        /* Karte ohne GM-ROM (AWE64D): deren
                                   Zonen zaehlen als skipped             */
    char name[64];              /* INAM aus der Datei                    */
} ab;

unsigned long awe_ram(void);    /* RAM der Karte in Worten, AWE_NOCARD   */
int  awe_stat(struct fapi_awestat *s);          /* 0 oder -1             */
int  awe_peek(const char *file);                /* nur ansehen -> ab     */
/* prog (oder 0) bekommt 0-100; Rueckgabe != 0 bricht ab */
int  awe_load(const char *file, int (*prog)(unsigned pct));
void awe_unload(void);
void awe_path(char *out, const char *name);     /* X:\DOS\SYSTEM\SFBANK\name,
                                                   out FAPI_PATHLEN      */
#endif
