/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Schluesseldateien fuer SSH (6.9): das Format von OpenSSH ("BEGIN OPENSSH
 * PRIVATE KEY", PROTOCOL.key), nur ssh-ed25519, wahlweise mit Passphrase
 * (bcrypt-KDF, aes256-ctr, lesend auch aes256-cbc). Gemeinsam fuer SSHKEY
 * und die Kunden SSH, SFTP, SCP (apps/ssh.c).
 */
#ifndef KEYFILE_H
#define KEYFILE_H
#include "crypto.h"

#define KF_WORK     8192                /* Arbeitsspeicher des Aufrufers  */
#define KF_BLOB     51                  /* oeffentlicher Schluessel als Blob */

struct keyf {
    u8   pub[32], seed[32];
    u8   enc;                           /* 1: seed fehlt noch (kf_open)   */
    char note[80];                      /* Kommentar                      */
};

#define KF_OK       0
#define KF_NONE     1                   /* Datei nicht da                 */
#define KF_BAD      2                   /* kein OpenSSH-Schluessel, kaputt */
#define KF_TYPE     3                   /* anderer Schluessel (RSA, ECDSA) */
#define KF_PASS     4                   /* Passphrase falsch              */

/* Alle nehmen Arbeitsspeicher w (KF_WORK Byte in DGROUP) und hinterlassen
   dort nichts Geheimes. kf_open braucht w unveraendert von kf_load. */
int  kf_load(const char *path, struct keyf *k, u8 *w);
int  kf_open(struct keyf *k, const char *pass, u8 *w);
/* rounds: 0 = so viele, wie in rund 8 s gehen (4 bis 16) */
int  kf_save(const char *path, const struct keyf *k, const char *pass, unsigned rounds, u8 *w);
const char *kf_err(int r);

/* Vorgabe: %SSH_KEY% oder X:\DOS\SYSTEM\SSHID.KEY (p: 128 Byte) */
void kf_path(char *p);
void kf_pubname(char *p, unsigned max);     /* Dateiname -> .PUB daneben   */
void kf_blob(u8 *b, const u8 *pub);         /* KF_BLOB Byte                */
char *kf_b64(char *o, const u8 *d, unsigned n);     /* mit '=', -> Ende    */
void kf_kdf(const char *pass, const u8 *salt, unsigned sn, unsigned rounds, u8 *out,
            unsigned n, u8 *w);             /* bcrypt_pbkdf                */
#endif
