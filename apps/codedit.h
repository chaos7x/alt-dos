/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * codedit.h - Liste der Dateileser und Dekoder aendern (6.9, docs/CODEC.md
 * "Codec-Dienst"): gemeinsam fuer CODECS.EXE und CTLCODEC.EXE. Arbeitet auf
 * cs_mods (codstr.h, vorher cs_list); ce_save schreibt
 * \DOS\SYSTEM\CODECS.INI und, wenn REGSRV laeuft, denselben Wert in die
 * Registry (REGSRV fuehrt beide zusammen).
 */
#ifndef CODEDIT_H
#define CODEDIT_H
#include "codstr.h"

#define CE_OK       0
#define CE_OPEN     1                   /* Datei nicht gefunden (ce_path)    */
#define CE_TYPE     2                   /* weder Dateileser noch Dekoder     */
#define CE_FULL     3
#define CE_WRITE    4                   /* CODECS.INI nicht geschrieben      */
#define CE_REG      5                   /* Registry nicht geschrieben        */
#define CE_NAME     6                   /* Name leer oder zu lang            */

struct ce_info {
    char     kind;                      /* 'R', 'D'                          */
    char     name[33];                  /* wie das Modul sich nennt          */
    char     what[CS_WHAT];                /* Endungen bzw. Kennungen           */
    unsigned cpu, fpu;                  /* mindestens; braucht Koprozessor   */
};
extern char ce_path[FAPI_PATHLEN];      /* zuletzt angefasste Datei          */
int      ce_probe(const char *file, struct ce_info *ci);    /* Modul fragen  */
unsigned ce_find(const char *file);     /* Platz oder cs_nmod                */
void     ce_cut(unsigned i);
void     ce_off(unsigned i);
int      ce_add(const char *file, const char *what);        /* what leer = laut Modul;
                                           steht danach vorn                 */
int      ce_save(void);
#define CES_OFF     0
#define CES_MISSING 1
#define CES_OWN     2
#define CES_STOCK   3
int      ce_state(unsigned i);
#endif
