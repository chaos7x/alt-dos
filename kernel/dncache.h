/* SPDX-License-Identifier: GPL-2.0-or-later */
/* gemerkte Suchen in FAT-Verzeichnissen (dncache.c, fat.c lookup_name) */
#ifndef DNCACHE_H
#define DNCACHE_H
#define DN_N 128                        /* 2,8 KB                         */
struct dnc {
    char          n[11];                /* "NAME    EXT"                  */
    unsigned char drv;                  /* Laufwerk + 1, 0 = frei         */
    unsigned long dc;                   /* erster Cluster des Verzeichnisses */
    unsigned long gen;                  /* dn_gen beim Suchen             */
    unsigned      idx;                  /* Eintrag, FFFFh = gibt es nicht */
};
extern unsigned long dn_gen;
extern unsigned dn_off;
/* -> 0 unbekannt, 1 Eintrag *idx, 2 gibt es nicht */
int __far dn_get(unsigned sel, int d, unsigned long dc, const char *n11, unsigned *idx);
void __far dn_put(unsigned sel, int d, unsigned long dc, const char *n11,
                  unsigned idx, unsigned long gen);
/* Sprungindex der zuletzt kreuz und quer gelesenen Dateien (vorn im
   Segment von fat_ksel), skx_n = 0: keiner gueltig */
#define SKX_F    4                      /* Dateien                        */
#define SKX_N    256                    /* Merkpunkte je Datei            */
#define SKX_SIZE (SKX_F * SKX_N * 4U)
extern unsigned char skx_n;
void __far skx_seek(unsigned sel, int d, struct ifs_file __far *f, unsigned long pos,
                    unsigned sh, unsigned long *c, unsigned long *cpos);
unsigned __far skx_step(int d, struct ifs_file __far *f, unsigned long cpos,
                        unsigned sh, unsigned k);
void __far skx_note(unsigned sel, int d, struct ifs_file __far *f, unsigned long c,
                    unsigned long cpos, unsigned sh);
#endif
