/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * regedit.h - gemeinsamer Kern von REGEDIT.EXE (docs/REGEDIT.md):
 * sichtbarer Schluesselbaum, Werte des gewaehlten Schluessels, Umwandlung
 * der Daten in Text und zurueck. Textmodus (task_regedit.c) und Fenster
 * (regedit_g.c) zeigen denselben Kern an. Zeichen der Texte: OEM im
 * Textmodus, ANSI in der Oberflaeche (rc_oem).
 */
#ifndef REGEDIT_H
#define REGEDIT_H
#include "regcli.h"

#define RE_FAR __far

/* Knoten des sichtbaren Baums (aufgeklappte Schluessel) */
#define RN_OPEN   1                     /* aufgeklappt                    */
#define RN_KIDS   2                     /* hat Unterschluessel            */
#define RN_LINK   4                     /* Verweis (REG_LINK)             */
#define RN_VOL    8                     /* fluechtig                      */
struct rn {
    unsigned short name;                /* Stelle im Namenspool           */
    unsigned char  depth, fl;
};
#define NROOT     5
#define RE_NNODE  8000
#define RE_NVAL   1024
#define RE_PATH   600                   /* voller Pfad eines Schluessels  */
#define RE_NAME   260

extern struct rn RE_FAR *re_node;
extern char RE_FAR *re_npool;
extern unsigned re_nn;                  /* Zahl der sichtbaren Knoten     */

/* Werte des gewaehlten Schluessels; Eintrag 0 ist immer der Standardwert
   (wie NT: "(Standard)", auch wenn er fehlt) */
struct rv_ {
    unsigned short name, text;          /* Stellen im Wertepool           */
    unsigned long  type, len;
    unsigned char  set;                 /* 0: Standardwert fehlt          */
};
extern struct rv_ RE_FAR *re_val;
extern char RE_FAR *re_vpool;
extern unsigned re_nv;
extern unsigned short re_dsel;          /* Daten eines Werts (64 KB)      */
#define RE_DATA ((unsigned char RE_FAR *)MK_FP(re_dsel, 0))
extern unsigned short re_esel;          /* Text zum Bearbeiten (32 KB)    */
#define RE_EDIT ((char RE_FAR *)MK_FP(re_esel, 0))
#define RE_EMAX 32000u

extern const char *const re_tname[12];  /* REG_SZ ...                     */
extern int re_gui;                      /* 1: Oberflaeche                 */

int      re_init(void);                 /* Speicher, Wurzeln -> 0 = ok    */
void     re_roots(void);
int      re_expand(unsigned i);         /* -> 0 ok, sonst Win32-Fehler    */
void     re_collapse(unsigned i);
unsigned re_parent(unsigned i);         /* 0xFFFF bei Wurzeln             */
void     re_path(unsigned i, char *buf);            /* voller Pfad        */
long     re_open(unsigned i, unsigned long opt, HKEY_T *h);
unsigned re_goto(const char *path);     /* aufklappen bis dorthin -> Knoten */
void     re_reload(unsigned i);         /* Kinder von i neu einlesen      */
long     re_vload(unsigned i);          /* Werte von Knoten i             */
void     re_fname(char RE_FAR *s, char *d, unsigned max);
const char RE_FAR *re_nm(unsigned i);   /* Name eines Knotens             */
const char RE_FAR *re_vn(unsigned v);   /* Name eines Werts ("" = Std.)   */
const char RE_FAR *re_vt(unsigned v);   /* Daten als kurzer Text          */
void     re_type(unsigned long t, char *d);
/* Daten <-> Text zum Bearbeiten: REG_SZ/EXPAND_SZ eine Zeile, MULTI_SZ eine
   Zeile je Eintrag, DWORD/QWORD Zahl (0x.. hex, sonst dezimal), sonst
   Hexbytes. dlen: Laenge in RE_DATA. */
unsigned re_d2t(unsigned long t, unsigned dlen, char RE_FAR *out, unsigned max);
long     re_t2d(unsigned long t, const char RE_FAR *in, unsigned *dlen);   /* -> 0 ok */
int      re_fits(unsigned long t, unsigned dlen);   /* passt nach RE_EDIT */
int      re_lines(void);                /* RE_EDIT hat mehrere Zeilen     */
long     re_load_val(unsigned node, const char *vname, unsigned long *t, unsigned *dlen);
long     re_store_val(unsigned node, const char *vname, unsigned long t, unsigned dlen);
long     re_del_key(unsigned i);        /* samt Unterschluesseln          */
long     re_ren_val(unsigned node, const char *old, const char *nw);
void     re_newname(unsigned node, int key, char *buf);  /* "Neuer Schluessel #n" */
int      re_vfind(const char *vname);   /* Wert nach Name -> Index, -1    */

/* Suchen ab Knoten/Wert: Schluessel, Wertnamen, Zeichenketten. Rueckruf
   fuer Abbruch. -> 1 gefunden (Pfad in path, Wert in vname, "" = Schluessel),
   0 nicht gefunden, -1 abgebrochen */
int re_search(const char *what, const char *from, const char *fromval,
              char *path, char *vname, int (*brk)(void));

/* Kommandozeile und Richtlinie */
int  re_policy(void);                   /* DisableRegistryTools           */
int  re_cmdline(char *args);            /* -> -1 nichts gemacht, sonst Rueckgabewert */

/* Oberflaeche (regedit_g.c) */
int  re_gui_main(const char *start);
#endif
