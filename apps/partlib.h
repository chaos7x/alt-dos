/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Partitionstabellen lesen, aendern, schreiben - gemeinsamer Teil von
 * FDISK und CFDISK (partlib.c). Es gibt genau eine Platte "in Arbeit"
 * (open_disk); ihre Tabelle steht in pt[], lg[] und ext.
 */
#ifndef PARTLIB_H
#define PARTLIB_H
#include "gptlib.h"

#define MAXLOG  24                      /* wie der Kernel (mount_disk)  */
#define MB      2048UL                  /* Sektoren je MB               */
#define FAT_MAX 4194080UL               /* 2 GB: groesstes FAT16 mit 65524 Zuordnungseinheiten */

struct part {
    unsigned char boot, type;
    unsigned long start, size;
    unsigned long ebr;                  /* logisch: Sektor seines EBR   */
};

/* GPT-Platte (6.7, gpt = 1): pt[] ist leer, alle Partitionen stehen in
   lg[], ebr ist dann der Platz in der Tabelle, type ein GT_*, boot 80h das
   Merkmal "Legacy BIOS Bootable" */
extern struct part pt[4];               /* MBR                          */
extern struct part lg[MAXLOG];          /* logische Laufwerke           */
extern int nopart;                      /* Dateisystem ueber das ganze Medium, keine
                                           Tabelle (Stick): pt[] leer, nichts schreiben,
                                           bis der Benutzer eine neue Tabelle will */
extern int gpt;                         /* GPT_* der Platte in Arbeit    */
extern struct gpt gp;                   /* ihre Tabelle auf der Platte   */
extern unsigned long gfirst, glast;     /* GPT: nutzbare Sektoren        */
extern unsigned gnum;                   /* GPT: Plaetze in der Tabelle   */
extern unsigned long mbr_secs, raw_secs;    /* ganze Zylinder; alle Sektoren */
extern unsigned nlg, ext;               /* ext: Eintrag der erweiterten, 4 = keine */
extern int lg_more;                     /* mehr als MAXLOG: nie schreiben */
extern unsigned char sec[512];
extern struct fapi_diskinfo di;
extern struct fapi_fsinfo fsi;
extern unsigned disk, hd;               /* hd: Handle, 0 = zu           */
extern int changed;                     /* etwas geschrieben           */
extern int hd_lock_state;               /* 1 = gesperrt (schreibbar)    */
extern unsigned heads, spt, cylsz;
extern unsigned long vol_serial;        /* von vol_info, 0 = keine      */
extern char nb[12];                     /* Ergebnis von ns()            */

/* Dateisystem einer neuen Partition */
#define FS_FAT   0
#define FS_FAT32 1
#define FS_HPFS  2
#define FS_EXT2  3

unsigned long div32(unsigned long x, unsigned d, unsigned *rem);
unsigned long mul32(unsigned long a, unsigned b);
char *ns(unsigned long v, int w);       /* Zahl rechtsbuendig -> nb     */

int is_fat(unsigned char t);            /* nutzt AT-DOS selbst (FAT, HPFS) */
int is_ext(unsigned char t);
unsigned char fat_type(int fs, unsigned long size, unsigned long end);
unsigned char ext_type(unsigned long end);

/* lock: 1 = Platte sperren, 2 = nur Tabellen und freien Platz schreiben,
   waehrend ihre Laufwerke benutzt werden (DRV_OPEN_TABLE) */
unsigned count_disks(void);             /* ohne leere USB-Anschluesse      */
int open_disk(unsigned n, int lock);    /* 0, -1 keine, -2 belegt, -3 unlesbar */
void close_disk(void);
int rw(unsigned long lba, int write);   /* Sektor <-> sec, 0 = ok       */
int load_disk(void);
int write_mbr(void);
int write_ebrs(void);
int write_gpt(void);                    /* GPT, legt sie bei Bedarf an  */
int leave_gpt(void);                    /* nach write_mbr: Koepfe weg   */
void wipe83(unsigned long start, unsigned char type);
int own_mbr(void);                      /* Startcode ist der von AT-DOS */
int put_code(void);                     /* Startcode erneuern, 0 = ok   */

void vol_info(unsigned long start, char *label, char *sys);  /* 12, 10 Byte */
char letter(unsigned long start, unsigned long size);

unsigned long align_up(unsigned long lba);
unsigned long fat_end(int fs, unsigned long start, unsigned long end);
/* naechste freie Luecke ab *pos (0 = von vorn), log: in der erweiterten
   Partition -> Laenge (0 = keine mehr), Anfang in *start; *pos rueckt vor */
unsigned long next_gap(int log, unsigned long *pos, unsigned long *start);
unsigned long best_gap(int log, unsigned long *start);
/* logisches Laufwerk mit EBR an e bis ausschliesslich end eintragen ->
   Nummer in lg[], -1 = voll */
int add_logical(unsigned long e, unsigned long end, unsigned char type);
/* GPT: Partition ab a, Groesse n eintragen -> Nummer in lg[], -1 = voll */
int add_gpt(unsigned long a, unsigned long n, unsigned char type);
void del_logical(unsigned n);

#endif
