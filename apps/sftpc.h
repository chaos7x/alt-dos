/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SFTP-Kunde Version 3 (draft-ietf-secsh-filexfer-02) auf apps/ssh.c, das
 * Gemeinsame von SFTP.EXE und SCP.EXE. Immer eine Anfrage unterwegs; die
 * Antwort liegt fern in sf_ib, sf_ip ist die Lesestelle.
 */
#ifndef SFTPC_H
#define SFTPC_H

#define FX_INIT     1
#define FX_VERSION  2
#define FX_OPEN     3
#define FX_CLOSE    4
#define FX_READ     5
#define FX_WRITE    6
#define FX_SETSTAT  9
#define FX_OPENDIR  11
#define FX_READDIR  12
#define FX_REMOVE   13
#define FX_MKDIR    14
#define FX_RMDIR    15
#define FX_REALPATH 16
#define FX_STAT     17
#define FX_RENAME   18
#define FX_STATUS   101
#define FX_HANDLE   102
#define FX_DATA     103
#define FX_NAME     104
#define FX_ATTRS    105

#define CHUNK       4096u
#define WCHUNK      3072u               /* put: Paket passt in den Sendepuffer */

#define S_ISDIR(m)  (((m) & 0170000UL) == 0040000UL)
#define S_ISREG(m)  (((m) & 0170000UL) == 0100000UL || !((m) & 0170000UL))

extern unsigned char __far *sf_ib;      /* Empfang (64 KB)                */
extern unsigned sf_ilen, sf_ip;         /* Fuellstand, Lesestelle         */
extern unsigned char sf_ob[CHUNK + 1024];       /* Senden / Datenstuecke  */
extern int sf_failed;                   /* 1: ein Befehl scheiterte       */
extern int sf_quiet;                    /* 1: keine Zeilen je Datei       */
extern unsigned long sf_size, sf_perm;  /* von sf_attrs                   */

/* Benutzer ergaenzen (%USER%, sonst fragen), verbinden, anmelden, Kanal
   oeffnen; user: 64 Byte. Fehler sind gemeldet -> Programmende mit 255 */
void sf_connect(const char *host, unsigned port, char *user);
int  sf_start(void);                    /* Subsystem sftp -> 0 ok, still  */
void sf_outn(unsigned long v);          /* Zahl ausgeben                  */
unsigned long sf_g32(void);
unsigned sf_gstr(char *d, unsigned max);        /* -> volle Laenge        */
void sf_attrs(void);
unsigned char *sf_head(unsigned char typ);      /* Anfrage beginnen       */
int  sf_xmit(unsigned n);               /* sf_ob[4..n) abschicken         */
unsigned char sf_reply(void);           /* Antwort -> Typ, 0 Fehler       */
/* STATUS auswerten -> Code; what != 0: Fehler melden */
unsigned long sf_status(unsigned char t, const char *what);
unsigned char sf_path(unsigned char typ, const char *p);  /* Anfrage mit Pfad */
int  sf_realpath(const char *p, char *d);       /* d: 512 Byte            */
int  sf_stat(const char *p);            /* 0 ok (sf_perm, sf_size), still */
int  sf_mkdir(const char *p, const char *what);
/* Verzeichnis: fn je Eintrag (Name, lange Zeile; sf_perm, sf_size) */
int  sf_dir(const char *dir, void (*fn)(const char *nm, const char *ln));
int  sf_match(const char *n, const char *p);    /* * und ?, genau         */
const char *sf_base(const char *p);     /* hinter dem letzten /           */
int  sf_local(char *n);                 /* Name vom Server fuer hier: 0 = ablehnen */
/* 0: Uhr stellen; sonst "n Byte in s (KB/s)" ausgeben */
void sf_time(unsigned long n);
void sf_tick(void);                     /* je Stueck, sonst fehlen 655 s  */
int  sf_lclose(unsigned h);              /* sichern, schliessen; 0 = ok     */
void sf_get(const char *rem, const char *loc);  /* rem absolut            */
void sf_put(const char *loc, const char *rem);

#endif
