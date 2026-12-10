/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Richtlinien lesen (apps/polcli.h): RQ_OPEN mit vollem Pfad, dann
 * RQ_QUERYVAL - je eine Nachricht ueber DosCallNmPipe. Der Dienst haelt
 * keinen Zustand je Kunde, Schliessen entfaellt (include/regproto.h).
 * Puffer auf dem Stapel (DGROUP von CMD ist knapp). Eigener Code.
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "polcli.h"
#include "../include/regproto.h"

#define PBUF 300

/* Anfrage mit Name (ANSI -> UTF-16) schicken; Antwort im selben Puffer */
static int pcall(char *b, unsigned short op, unsigned long key,
                 const char *name)
{
    struct reg_rq *q = (struct reg_rq *)b;
    unsigned short *w = (unsigned short *)(b + sizeof(struct reg_rq));
    struct fapi_npcall c;
    unsigned short n = 0;
    while (name[n] && n < (PBUF - sizeof(struct reg_rq)) / 2) {
        w[n] = (unsigned char)name[n];
        n++;
    }
    q->op = op;
    q->n1 = n;
    q->n2 = 0;
    q->key = key;
    q->a = 0;
    q->b = 0;
    q->c = PBUF;
    c.ms = 2000;                        /* ohne Dienst kehrt CALL sofort */
    c.t.wbuf = (unsigned short)b;
    c.t.wn = sizeof(struct reg_rq) + n * 2;
    c.t.rbuf = (unsigned short)b;
    c.t.rn = PBUF;
    if (DosCallNmPipe(REG_PIPE, &c) || c.t.got < sizeof(struct reg_rp) ||
        ((struct reg_rp *)b)->status != STATUS_SUCCESS)
        return 1;
    return 0;
}

/* Wert lesen: Daten ab b + sizeof(reg_rp), Typ und Laenge zurueck */
static int pquery(char *b, const char *path, const char *name,
                  unsigned long *type, unsigned short *len)
{
    struct reg_rp *p = (struct reg_rp *)b;
    if (pcall(b, RQ_OPEN, 0, path) || pcall(b, RQ_QUERYVAL, p->handle, name))
        return 1;
    *type = p->a;
    *len = p->n2;
    return p->b != p->n2;               /* abgeschnitten: nicht benutzen */
}

unsigned long pol_dword(const char *path, const char *name, unsigned long def)
{
    char b[PBUF + 2];
    unsigned long t;
    unsigned short l;
    if (pquery(b, path, name, &t, &l) || t != REG_DWORD || l != 4)
        return def;
    return *(unsigned long *)(b + sizeof(struct reg_rp));
}

int pol_str(const char *path, const char *name, char *buf, unsigned n)
{
    char b[PBUF + 2];
    unsigned long t;
    unsigned short l, i;
    unsigned short *w = (unsigned short *)(b + sizeof(struct reg_rp));
    if (!n || pquery(b, path, name, &t, &l) ||
        (t != REG_SZ && t != REG_EXPAND_SZ))
        return 1;
    for (i = 0; i < l / 2 && w[i] && i + 1 < n; i++)
        buf[i] = w[i] > 255 ? '?' : (char)w[i];
    buf[i] = 0;
    return 0;
}
