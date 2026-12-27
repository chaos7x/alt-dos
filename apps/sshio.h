/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Teile von SSHSRV.EXE (6.9): Eingangspuffer des Kanals, Zeichensatz,
 * SFTP-Dienst (sftpsrv.c), Bildschirm ueber SSH (sshpty.c).
 */
#ifndef SSHIO_H
#define SSHIO_H

/* Eingang: hoechstens das Fenster SSH_WIN steht aus. Entnommenes meldet
   io_get beim Kunden als frei */
extern int  io_end;                     /* 1: Kunde sendet nichts mehr,
                                           2: Kanal oder Verbindung weg   */
/* Arbeitspuffer: SFTP, Pipes und Bildschirm laufen nie zugleich           */
#define IO_BUF  (13 + 8160 + 64)
extern unsigned char io_buf[IO_BUF];
unsigned io_have(void);
int  io_wait(unsigned n);               /* bis n Byte da sind -> 0, -1    */
int  io_poll(unsigned ms);              /* Pakete holen -> 0, -1 = weg    */
void io_get(void *d, unsigned n);       /* d = 0: wegwerfen               */
int  io_peek(unsigned i);               /* Byte i, -1 = noch nicht da     */

/* Zeichensatz der Sitzung <-> UTF-8 */
extern unsigned short cs_u[256];        /* Unicode je Zeichen             */
void cs_init(void);
int  cs_from(unsigned long u);          /* -> Zeichen, -1 = gibt es nicht */
char *cs_put(char *o, unsigned c);      /* Zeichen c als UTF-8            */

int  sftp_serve(int readonly);          /* -> exit-status                 */

extern unsigned pt_rows, pt_cols;       /* Fenster des Kunden             */
extern unsigned char pt_new;            /* Groesse geaendert              */
int  pty_run(const char *cmd);          /* cmd in einer Sitzung           */
#endif
