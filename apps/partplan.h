/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Aufteilung aller Festplatten im Speicher - gemeinsamer Teil von CFDISK
 * und DISKMAN (partplan.c). Beide zeigen dieselben Zeilen und aendern sie
 * mit denselben Befehlen; auf die Platten kommt erst mit plan_write etwas.
 * Tabellen lesen und schreiben: partlib.h.
 */
#ifndef PARTPLAN_H
#define PARTPLAN_H
#include "partlib.h"

#ifdef FAPI32                           /* 7.x: Buchstaben vergibt der Kernel */
#define DosAssignDrive(d, n) ((void)(n), FAPI_ERR_NOSUPPORT)
#define DosJoin(d, p)        ((void)(p), FAPI_ERR_NOSUPPORT)
#endif

#define MAXDISK 8
#define MAXROW  160

/* Partition mit dem, was der Bootsektor beim Einlesen hergab; dahinter, was
   DISKMAN nach dem Schreiben noch damit vorhat (CFDISK: immer 0) */
struct pinfo {
    char label[12], sys[10];
    unsigned long serial;
    unsigned char isnew;
    unsigned char fmt, quick;           /* formatieren: 0 = nein, 1 + FS_*  */
    unsigned char mk, ml;               /* einhaengen (MK_* in task_diskman.c) */
    unsigned char grow;                 /* verlaengert: GR_*              */
};
#define GR_FS    1                      /* Dateisystem waechst mit       */
#define GR_FAT32 2                      /* und wird dabei FAT32           */
struct dsk {
    struct part    pt[4], lg[MAXLOG];
    struct pinfo   pi[4], li[MAXLOG];
    unsigned       nlg, ext;
    unsigned       heads, spt, cylsz;
    unsigned long  sectors;             /* nutzbar: MBR ganze Zylinder   */
    unsigned long  mbr_secs, raw_secs, gfirst, glast;
    unsigned       gnum;
    unsigned char  gpt;                 /* 1: GPT, alle Partitionen in lg[] */
    unsigned char  gfix;                /* 1: hintere Kopie fehlt oder liegt
                                           falsch (Platte vergroessert)  */
    char           driver[13];
    unsigned char  state;               /* DS_*                         */
    unsigned char  dirty, code;         /* geaendert; Startcode erneuern */
    unsigned       sum;                 /* Pruefsumme der Tabelle auf der Platte */
};
#define DS_OK    0
#define DS_READ  1                      /* unlesbar                     */
#define DS_GPT   2                      /* GPT ueber 2 TB oder das Plattenende
                                           hinaus: nur ansehen           */
#define DS_MANY  3                      /* zu viele logische Laufwerke  */
#define DS_BAD   4                      /* GPT in beiden Kopien beschaedigt */
#define DS_FS    5                      /* keine Tabelle, ein Dateisystem ueber alles */

#define R_DISK   0                      /* Zeilenarten                  */
#define R_PRI    1
#define R_EXT    2
#define R_LOG    3
#define R_FREE   4                      /* frei ausserhalb der erweiterten */
#define R_LFREE  5                      /* frei in der erweiterten      */
struct row { unsigned char d, kind, idx, rsv; unsigned long start, size; };
/* eingehaengte Laufwerke, einmal je Einlesen abgefragt */
struct mnt { unsigned char disk, drive, joined, type; unsigned long start, size; char fs[10]; };

extern struct dsk ds[MAXDISK];
extern struct row rw_[MAXROW];
extern struct mnt mt[32];
extern unsigned nd, nrow, nmnt, cur;    /* cur: gewaehlte Zeile          */
extern int cd;                          /* Platte in pt[]/lg[], -1 = keine */
extern char tb2[16];                    /* Ergebnis von size_str          */

void cpy(void *d, const void *s, unsigned n);
char *size_str(unsigned long s);        /* "720 KB", "504 MB", "37,2 GB" -> tb2 */
char *hex2(unsigned char v);

struct ptype { unsigned char t; const char *n; };
extern const struct ptype types[];
extern const char s_half[];             /* pinfo.sys: Vergroessern unterbrochen */
#define NPICK 9                         /* so viele stehen zur Auswahl    */
extern const struct ptype gtypes[];     /* dasselbe fuer GPT-Platten      */
#define NGPICK 7
const char *type_str(unsigned d, unsigned char t);

void sel(unsigned d);                   /* Tabelle der Platte d -> pt[], lg[] */
void load_mounts(void);
int letter_free(int d);
int free_letter(void);                  /* erster freier Buchstabe oder -1 */
int mnt_letter(struct mnt *m);          /* als Ordner/verdeckt -> Buchstabe */
struct mnt *mount_of(unsigned d, struct part *p);
void load_one(unsigned d);
void load_all(void);                    /* zaehlt auch die Platten (nd)   */

void build(void);                       /* Zeilen neu aufbauen            */
void find_row(unsigned d, unsigned long start);
struct part *row_part(struct row *r);
struct pinfo *row_info(struct row *r);
unsigned part_no(struct row *r);        /* Nummer in der Tabelle          */
int is_part(struct row *r);
int is_active(struct row *r);
int mount_str(struct row *r, char *out);   /* "D:" oder "C:\\DATEN"; 0 = nicht */

/* Groesse aus s: MByte, "nnn%" oder "nnG" -> Sektoren, 0 = ungueltig */
unsigned long size_val(const char *s, unsigned long avail);

/* Aendern (nur im Speicher), alle auf die Zeile cur */
int plan_lock(unsigned d);              /* Platte aenderbar? 0, -2 belegt, sonst unlesbar */
#define PN_OK    0
#define PN_FULL  1                      /* vier Eintraege belegt          */
#define PN_LFULL 2                      /* MAXLOG logische Laufwerke      */
int plan_can_new(struct row *r);        /* PN_*                           */
int plan_can_log(struct row *r);        /* primaer oder logisch waehlbar? */
unsigned long plan_room(struct row *r, int log, int fs);   /* groesste Partition */
/* neue Partition im freien Platz der Zeile -> ihr pinfo; Auswahl darauf */
struct pinfo *plan_new(struct row *r, int log, int fs, unsigned long size);
void plan_del(struct row *r);
int plan_own_code(struct row *r);       /* 0: logisches Laufwerk braucht put_code */
void plan_active(struct row *r, int on);
int plan_type(struct row *r, unsigned char t);  /* 0 = war schon so        */
/* Verlaengern: Platz direkt dahinter, der Anfang bleibt. Ein logisches
   Laufwerk am Ende der erweiterten Partition nimmt sie mit. */
unsigned long plan_grow_room(struct row *r);    /* groesste Groesse, sonst r->size */
void plan_grow(struct row *r, unsigned long size);
/* Art der Tabelle wechseln (MBR <-> GPT): nur ohne Partitionen oder bei
   beschaedigter GPT */
int plan_can_table(unsigned d);
void plan_table(unsigned d, int to_gpt);

#define PW_OK     0
#define PW_BUSY   1                     /* Dateien offen                  */
#define PW_READ   2                     /* nicht lesbar                   */
#define PW_FOREIGN 3                    /* anderes Programm war schneller */
#define PW_WRITE  4                     /* Schreibfehler                  */
#define PW_INUSE  5                     /* wegfallendes Laufwerk benutzt  */
int plan_write(unsigned d, int *reboot);    /* *reboot = 1: Neustart noetig */

#endif
