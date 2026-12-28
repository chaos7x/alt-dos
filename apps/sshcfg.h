/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SSH-Server (6.9): Dateien in \DOS\SYSTEM, Benutzer, Kennwoerter und
 * Schluessel. Gemeinsam fuer den Dienst (task_sshd.c, task_sshsrv.c) und die
 * Verwaltung (task_sshuser.c), docs/SSH-SERVER.md.
 *
 *   SSHD.INI  Einstellungen          SSHD.KEY  geheimer Hostschluessel
 *   SSHD.USR  Benutzer, je Zeile     SSHD.PUB  oeffentlicher dazu
 *             Name:Salz:Runden:Hash  SSHD.AUT  Schluessel der Benutzer
 *             Name:* (nur mit        SSHD.LOG  Protokoll
 *             Schluesseldatei),
 *             Name:@ (Domaene, SSHDOM)
 * Der Hash steht ueber dem Kennwort in UTF-8, wie es der Kunde schickt.
 */
#ifndef SSHCFG_H
#define SSHCFG_H
#include "crypto.h"

#define CF_LINE     1200                /* RSA mit 4096 Bit: 720 Zeichen  */

#define CF_KEY      1                   /* nur mit Schluesseldatei       */
#define CF_DOM      2                   /* Kennwort prueft die Domaene    */

struct cf_user {
    char name[32];
    u8   lock;                          /* CF_KEY, CF_DOM: kein Hash hier */
    u8   salt[16], hash[32];
    unsigned long iter;
};

extern char cf_l[CF_LINE];              /* Zeile von cf_line              */

char     cf_drive(void);                /* Startlaufwerk                  */
const char *cf_path(const char *name);  /* X:\DOS\SYSTEM\name             */
unsigned cf_open(const char *name);
void     cf_reset(void);                /* Lesepuffer leeren (eigene Datei) */
int      cf_line(unsigned h);           /* naechste Zeile -> cf_l, 0 = Ende */
void     cf_done(unsigned h);           /* schliessen                     */
unsigned cf_num(const char *key, unsigned def);     /* SSHD.INI           */
char    *cf_word(char *p, char *d, unsigned max);   /* Wort -> Rest       */
int      cf_user(const char *name, struct cf_user *u);  /* 0 = gefunden   */
int      cf_parse(char *l, struct cf_user *u);
int      cf_hostkey(u8 *seed, u8 *pub); /* 0 = da                         */
int      cf_b64d(const char *s, u8 *d, unsigned max);   /* -> Laenge, -1  */
char    *cf_b64e(char *o, const u8 *d, unsigned n);
char    *cf_hex(char *o, const u8 *d, unsigned n);
char    *cf_dec(char *o, unsigned long v);
/* PBKDF2-HMAC-SHA256 (RFC 8018), ein Block; t100 > 0: so viele Takte lang
   rechnen und die Rundenzahl nach *iter schreiben */
void     cf_pbkdf2(const char *pw, const u8 *salt, unsigned long *iter, u8 *out, unsigned t100);
int      cf_pwok(const char *name, const char *pw);
int      cf_keyok(const char *name, const u8 *blob, unsigned n);
/* Zeile ins Protokoll: Zeit, a, b, c */
void     cf_log(const char *a, const char *b, const char *c);
#endif
