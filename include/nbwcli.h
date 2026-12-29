/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * NetBIOS ueber den Dienst NETBIOS.EXE - Kundenseite (include/nbw.h),
 * einmal fuer alle Kunden: GUI.EXE (NetBIOSCall, gui/netbios.c), FAPI-
 * Programme (NetBios*, apps/nbapi.c) und die OS/2-1.x-Schicht
 * (NETAPI.DLL, os2/netapi.c). Wird als Quelltext eingebunden; vorher
 * muss der Einbinder liefern:
 *
 *   static unsigned nbw_semop(unsigned fn, unsigned long sem);
 *       FAPI_SEM fn (SEM_SET/CLEAR/WAIT/REQUEST) auf die Kennung sem,
 *       Frist ewig
 *   static unsigned nbw_getseg(void);
 *       DosGetShrSeg(NBW_NAME) -> Selektor oder FAPI-Fehler
 *   static int nbw_alive(unsigned pid);
 *       Prozess pid lebt noch (fuer freie Kundenplaetze; mit NBW_NOCLI
 *       - GUI, fester Kunde 0 - nicht noetig)
 *
 * Ablauf eines NCB: nbw_submit (Platz unter lock belegen, NCB und
 * Sendedaten ins Segment, NCB_BUFFER als 0:Versatz, st = POST), mit
 * Warten nbw_wait, dann nbw_fin (Daten und NCB zurueck, Platz frei).
 * Ohne Warten ruft der Kunde nbw_fin, sobald der Platz DONE ist
 * (Hauptschleife der GUI bzw. Helfer-Thread an sem_done).
 */
#ifndef NBWCLI_H
#define NBWCLI_H
#include "fapi_abi.h"
#include "nbw.h"
#include "nbmail.h"

/* liefert der Einbinder (oben) */
static unsigned nbw_semop(unsigned fn, unsigned long sem);
static unsigned nbw_getseg(void);
#ifndef NBW_NOCLI
static int nbw_alive(unsigned pid);
#endif

#define NBWC_RET    1
#define NBWC_BUF    4
#define NBWC_LEN    8
#define NBWC_CALL   10
#define NBWC_POST   44
#define NBWC_CPLT   49

struct nbwp {                           /* Platz aus Sicht dieses Prozesses */
    unsigned char __far *ncb;           /* NCB im Programm (0: verwaist)  */
    unsigned long  buf, buf2;           /* Puffer im Programm             */
    unsigned       l1;                  /* Laenge des ersten Puffers      */
    unsigned char  dir, two;            /* dir 1 hin, 2 zurueck; zweiter
                                           Puffer (CHAIN SEND, Mailslots) */
    int            task;                /* GUI: Win16-Task                */
};

static struct nbw_hdr __far *nbw_h;
static struct nbwp nbw_p[NBW_SLOTS];
static unsigned nbw_seq;

static void nbw_cpy(void __far *d, const void __far *s, unsigned n)
{
    unsigned char __far *a = d;
    const unsigned char __far *b = s;
    while (n--)
        *a++ = *b++;
}

static unsigned long nbw_far(void __far *p) { return (unsigned long)p; }

/* Dienst da? (Segment beim ersten Mal holen) */
static int nbw_open(void)
{
    unsigned r;
    if (nbw_h)
        return nbw_h->magic == NBW_MAGIC;
    r = nbw_getseg();
    if (r >= FAPI_ERR_FIRST)
        return 0;
    nbw_h = (struct nbw_hdr __far *)(((unsigned long)r) << 16);
    return nbw_h->magic == NBW_MAGIC;
}

static void nbw_lock(void)   { nbw_semop(SEM_REQUEST, nbw_far(&nbw_h->lock)); }
static void nbw_unlock(void) { nbw_semop(SEM_CLEAR, nbw_far(&nbw_h->lock)); }

#ifndef NBW_NOCLI                       /* GUI: fester Kunde 0          */
/* Kundenplatz 1..7 fuer Prozess pid (0 = keiner frei); gen + 1. Der
   Platz bleibt dem Prozess bis zu seinem Ende (sein Helfer-Thread wartet
   daran); dann nimmt ihn der naechste, der keinen freien findet, und
   raeumt liegengebliebene Befehle ab. */
static unsigned nbw_cli_open(unsigned pid)
{
    unsigned c, f = 0;
    nbw_lock();
    for (c = 1; c < NBW_NCLI; c++)
        if (nbw_h->c[c].pid == pid || (!f && !nbw_h->c[c].pid))
            f = c;
    if (!f)                             /* Plaetze verstorbener Prozesse  */
        for (c = 1; c < NBW_NCLI && !f; c++)
            if (!nbw_alive(nbw_h->c[c].pid))
                f = c;
    if (f) {
        if (nbw_h->c[f].pid != pid)
            for (c = 0; c < NBW_SLOTS; c++)
                if (nbw_h->s[c].cli == f && nbw_h->s[c].st != NBWS_BUSY)
                    nbw_h->s[c].st = NBWS_FREE;
        nbw_h->c[f].pid = pid;
        nbw_h->c[f].gen++;
    }
    nbw_unlock();
    return f;
}
#endif

static unsigned char nbw_dir(unsigned char __far *a)
{
    switch (a[0] & 0x7F) {
    case NBM_CMD:                       /* Mailslots, Nachrichten         */
        return a[3] == NBM_READ || a[3] == NBM_PEEK || a[3] == NBM_NAMES ? 2 : 1;
    case 0x14: case 0x17: case 0x20: case 0x22: case 0x71: case 0x72:
        return 1;                       /* SEND, CHAIN SEND, Datagramme   */
    case 0x15: case 0x16: case 0x21: case 0x23: case 0x33: case 0x34: case 0x78:
        return 2;                       /* RECEIVE, STATUS, FIND NAME     */
    }
    return 0;
}

/* Bereich fuer n Byte (erste Luecke, unter lock) -> Versatz, 0 = keiner */
static unsigned nbw_alloc(unsigned i, unsigned n)
{
    unsigned o = NBW_ARENA, j, moved;
    struct nbw_slot __far *t;
    do {
        moved = 0;
        for (j = 0; j < NBW_SLOTS; j++) {
            t = &nbw_h->s[j];
            if (j != i && t->st != NBWS_FREE && t->al &&
                o < t->ao + t->al && t->ao < (unsigned long)o + n) {
                o = t->ao + t->al;
                moved = 1;
            }
        }
    } while (moved);
    if ((unsigned long)o + n > NBW_SIZE)
        return 0;
    nbw_h->s[i].ao = o;
    nbw_h->s[i].al = n;
    return o;
}

/* NCB a von Kunde cli abschicken -> 0 (Platz in *slot) oder Fehlercode
   des NCB (01h Puffer zu gross, 22h kein Platz frei) */
static unsigned char nbw_submit(unsigned cli, unsigned char __far *a, unsigned __far *slot)
{
    struct nbw_slot __far *sl;
    struct nbwp *p;
    unsigned i, j, len = 0, l2 = 0, o = 0;
    unsigned char cmd = a[0] & 0x7F;
    nbw_lock();
    for (i = 0; i < NBW_SLOTS && nbw_h->s[i].st != NBWS_FREE; i++)
        ;
    if (i == NBW_SLOTS) {
        nbw_unlock();
        return 0x22;
    }
    sl = &nbw_h->s[i];
    p = &nbw_p[i];
    sl->al = 0;
    nbw_cpy(sl->ncb, a, 64);
    p->ncb = a;
    p->dir = nbw_dir(a);
    p->two = cmd == 0x17 || cmd == 0x72 || (cmd == NBM_CMD && p->dir == 1);
    p->buf = *(unsigned long __far *)(a + NBWC_BUF);
    if (p->dir)
        len = *(unsigned __far *)(a + NBWC_LEN);
    if (p->two) {                       /* zweiter Puffer: Laenge, Adresse */
        l2 = *(unsigned __far *)(a + NBWC_CALL);
        p->buf2 = *(unsigned long __far *)(a + NBWC_CALL + 2);
    }
    p->l1 = len;
    if (cmd == 0x35) {                  /* CANCEL: Platz des Ziel-NCB     */
        *(unsigned long __far *)(sl->ncb + NBWC_BUF) = 0;
        for (j = 0; j < NBW_SLOTS; j++)
            if (j != i && nbw_h->s[j].st != NBWS_FREE && nbw_h->s[j].cli == cli &&
                nbw_p[j].ncb && nbw_far(nbw_p[j].ncb) == p->buf)
                *(unsigned long __far *)(sl->ncb + NBWC_BUF) =
                    (unsigned)nbw_far(nbw_h->s[j].ncb);
    } else if (p->dir) {
        if ((unsigned long)len + l2 > NBW_SIZE - NBW_ARENA ||
            ((len || l2) && (o = nbw_alloc(i, len + l2)) == 0)) {
            nbw_unlock();
            return 0x01;
        }
        if (!o)
            o = NBW_ARENA;
        if (p->dir == 1) {
            if (len)
                nbw_cpy((unsigned char __far *)nbw_h + o, (void __far *)p->buf, len);
            if (l2)
                nbw_cpy((unsigned char __far *)nbw_h + o + len, (void __far *)p->buf2, l2);
        }
        *(unsigned long __far *)(sl->ncb + NBWC_BUF) = o;
        if (l2)
            *(unsigned long __far *)(sl->ncb + NBWC_CALL + 2) = o + len;
    }
    sl->cli = (unsigned char)cli;
    sl->nowait = (a[0] & 0x80) != 0;
    sl->seq = ++nbw_seq;
    if (!sl->nowait)
        nbw_semop(SEM_SET, nbw_far(&sl->sem));
    sl->st = NBWS_POST;
    nbw_unlock();
    *slot = i;
    return 0;
}

static void nbw_wait(unsigned i)
{
    nbw_semop(SEM_WAIT, nbw_far(&nbw_h->s[i].sem));
}

/* Platz i fertig: Daten und NCB ins Programm, Platz frei -> Ergebnis.
   *ncb = NCB im Programm (0, wenn verwaist) */
static unsigned char nbw_fin(unsigned i, unsigned char __far * __far *ncb)
{
    struct nbw_slot __far *sl = &nbw_h->s[i];
    struct nbwp *p = &nbw_p[i];
    unsigned char __far *a = p->ncb;
    unsigned char r = sl->ncb[NBWC_RET];
    unsigned n;
    if (a) {
        if (p->dir == 2 && sl->al && !(r && r != 6)) {
            n = *(unsigned __far *)(sl->ncb + NBWC_LEN);
            if (n > p->l1)
                n = p->l1;
            nbw_cpy((void __far *)p->buf, (unsigned char __far *)nbw_h + sl->ao, n);
        }
        nbw_cpy(a, sl->ncb, 64);
        *(unsigned long __far *)(a + NBWC_BUF) = p->buf;
        if (p->two)
            *(unsigned long __far *)(a + NBWC_CALL + 2) = p->buf2;
    }
    p->ncb = 0;
    nbw_lock();
    sl->al = 0;
    sl->st = NBWS_FREE;
    nbw_unlock();
    *ncb = a;
    return r;
}

#endif
