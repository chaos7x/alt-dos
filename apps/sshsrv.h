/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SSH-2-Server (apps/ssh.c mit SSH_SERVER uebersetzt, 6.9): Verbindung
 * annehmen, anmelden, ein Kanal zur Zeit. Programme: SSHD.EXE (wartet auf
 * Verbindungen) und SSHSRV.EXE (bedient eine), docs/SSH-SERVER.md.
 */
#ifndef SSHSRV_H
#define SSHSRV_H

#define SSH_USERLEN     32
#define SSH_AUTH_BAD    1               /* ssh_auth: zu viele Fehlversuche */
#define SSH_EV_OPEN     3               /* ssh_poll: Kunde oeffnet Kanal  */
#define SSH_WIN         0x8000U         /* hoechstens so viel unterwegs   */

/* Rueckgabewerte von SSHSRV fuer die Bremse in SSHD */
#define SSHX_OK         0
#define SSHX_BAD        10              /* Fehlversuche bei der Anmeldung */
#define SSHX_NOAUTH     11              /* getrennt, ohne angemeldet zu sein */

/* Kennwort bzw. Schluessel gueltig? -> 1. ssh_pw_ok = 0: kein Kennwort */
extern int (*ssh_pw_ok)(const char *user, const char *pw);
extern int (*ssh_key_ok)(const char *user, const unsigned char *blob, unsigned n);
/* Kanalanfrage (pty-req, shell, exec, subsystem ...) -> 0 angenommen */
extern int (*ssh_req)(const char *type, const unsigned char *p, unsigned n);
extern char ssh_user[SSH_USERLEN];      /* nach ssh_auth: angemeldet als  */

/* Verbindung h: Kennungen und Schluesseltausch; secs = Frist bis zum Ende
   der Anmeldung -> 0 ok */
int  ssh_accept(unsigned h, const unsigned char *seed, const unsigned char *pub, unsigned secs);
int  ssh_auth(void);                    /* 0 ok, SSH_AUTH_BAD, < 0        */
int  ssh_used(unsigned n);              /* Kanaldaten verarbeitet         */
int  ssh_chan(void);                    /* 1 = offen, 2 = Kunde sendet nichts mehr, 0 zu */
int  ssh_close(int rc);                 /* Kanal beenden, exit-status rc  */
int  ssh_alive(void);

#endif
