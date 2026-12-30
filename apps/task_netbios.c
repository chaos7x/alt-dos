/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NETBIOS.EXE - NetBIOS der DOS-Boxen ueber TCP/IP (NBT, RFC 1001/1002),
 * Dienst zu VNETBIOS.SYS (Konzept docs/NETBIOS-BOX.md, Weg A).
 *
 * Laeuft losgeloest (RUN=NETBIOS.EXE in CONFIG.SYS), meldet sich beim
 * Kernel als Dienst an (FAPI_NBQ, kernel/nbq.c) und fuehrt die NCBs der
 * Boxen aus, die das Box-Modul weiterreicht. Stufe N2b: Namensdienst
 * (UDP 137) - Namen im Netz anmelden (Rundruf, auf Wunsch WINS), gegen
 * fremde Anmeldungen verteidigen, Abfragen und Knotenstatus beantworten,
 * Namen aufloesen (eigene Boxen, LMHOSTS, WINS, Rundruf) fuer FIND NAME
 * und ADAPTER STATUS fremder Rechner. Datagramme (N2c) und Sitzungen
 * (N2d) folgen; bis dahin antwortet der Dienst darauf wie das Modul
 * ohne Dienst.
 *
 * Ein Thread: die Schleife holt abwechselnd Auftraege der Boxen (NBQ_GET
 * ohne Warten) und Pakete von UDP 137 (bis 20 ms); waehrend der Dienst
 * auf eine Antwort im Netz wartet, beantwortet er eingehende Anfragen
 * weiter. (Zwei Threads mit RAM-Semaphore liefen in QEMU, endeten in
 * 86Box aber mit #SS - einfacher und ohne Sperren ist sicherer.)
 *
 * Seit 6.9 auch Mailslots und Nachrichtendienst (NET SEND, WinPopup) in
 * apps/nbmsg.h; /NOMSG schaltet den Empfang ab, /GROUP: nennt die
 * Arbeitsgruppe (sonst SET WORKGROUP= oder USERDOMAIN).
 *
 * Aufruf: NETBIOS [/WINS:a.b.c.d] [/GROUP:Name] [/NOMSG] [/Q]
 */
#ifdef FAPI32
#include <i86.h>
#endif
#include "fapi.h"
#include "util.h"
#include "net.h"
#include "../include/nbw.h"
#include "../include/nbmail.h"

#define NBOXES      8                   /* = VDD_NTASK                    */
#ifndef FAPI32
#define MK_FP(s, o) ((void __far *)(((unsigned long)(s) << 16) | (unsigned)(o)))
#endif
#define WCLI        NBOXES              /* Kunde 8: Win16 in GUI.EXE (N2e), */
#define NCLI        (NBOXES + NBW_NCLI) /* 9..15: NetBios* der Programme */
#define WID         0x80                /* Auftrag der GUI: Bit 7 der id
                                           (Kernel: unteres Byte < 32)   */
#define NNAME       16                  /* Namen je Box                   */
#define NNM         72                  /* Namenstisch: Boxen + Rechner   */
#define HOSTBOX     0xFF                /* Name des Rechners selbst       */

/* NCB */
#define NCB_CMD     0
#define NCB_RET     1
#define NCB_LSN     2
#define NCB_NUM     3
#define NCB_BUF     4
#define NCB_LEN     8
#define NCB_CALL    10
#define NCB_NAME    26
#define NCB_LANA    48
#define NCB_CPLT    49

#define R_OK        0x00
#define R_BADLEN    0x01
#define R_BADCMD    0x03
#define R_TIMEOUT   0x05
#define R_INCOMPL   0x06
#define R_BADLSN    0x08
#define R_CLOSED    0x0A                /* Sitzung geschlossen            */
#define R_CANCEL    0x0B                /* Befehl abgebrochen (CANCEL)    */
#define R_DUPNAME   0x0D
#define R_TABFULL   0x0E
#define R_SSFULL    0x11                /* Sitzungstabelle voll           */
#define R_REJECT    0x12
#define R_BADNUM    0x13
#define R_NOFIND    0x14
#define R_BADNAME   0x15
#define R_ABORT     0x18                /* Sitzung abgebrochen            */
#define R_INUSE     0x16                /* Name woanders angemeldet       */
#define R_NAMEDEL   0x17                /* Name geloescht                 */
#define R_TOOMANY   0x22                /* zu viele Befehle offen         */
#define R_PEND      0xFFFF              /* bleibt offen (kein NBQ_DONE)   */
#define R_BADLANA   0x23
#define R_CANCELD   0x24
#define R_NETCOND   0x40

#define NS_REG      0x04
#define NS_GROUP    0x80

/* NBT */
#define T_NB        0x0020
#define T_NBSTAT    0x0021
#define OP_QUERY    0
#define OP_REG      5
#define OP_REL      6
#define OP_WACK     7
#define BC_TRIES    3                   /* Rundruf: 3 x 750 ms (Windows)  */
#define BC_WAIT     75                  /* Takte (10 ms)                  */
#define UC_TRIES    2                   /* WINS/Knotenstatus: 2 x 1,5 s   */
#define UC_WAIT     150

static struct nm {
    unsigned char n[16];
    unsigned char used, box, num, group;
} nm[NNM];
static unsigned char nextnum[NCLI], maxsess[NCLI], boxon[NCLI];

#ifdef FAPI32                           /* 7.x: ein Port fuer alle       */
#include "nbsrv.h"
#endif

static unsigned char myip[4], wins[4], mac[6];
static unsigned h137, h138;

/* offene Befehle (RECEIVE DATAGRAM, ...): Auftrag bleibt beim Dienst,
   bis etwas ankommt oder CANCEL/RESET/DELETE NAME ihn beenden */
#define NPEND       24
static struct pend {
    unsigned char  used, box, cmd, num;
    unsigned short id;
    unsigned long  lin;                 /* NCB in der Box (CANCEL)        */
    unsigned long  off;                 /* SEND einer lokalen Sitzung:
                                           schon uebergeben               */
    unsigned char  ncb[NBQ_NCB];
} pd[NPEND];

/* Sitzungen (N2d): ueber TCP 139 (h) oder zwischen zwei Boxen dieses
   Rechners (peer = Index + 1 der Gegenseite, h = NOH) */
#define NSS         16
#define NOH         0xFFFF
#define SS_OPEN     3
#define SS_DEAD     6                   /* Gegenseite weg, noch zu melden */
static struct ss {
    unsigned char  used, box, lsn, num, st, peer, inmsg;
    unsigned       h;
    unsigned long  rem;                 /* Rest der laufenden Nachricht   */
    unsigned char  rn[16];              /* Name der Gegenseite            */
} ss[NSS];
static unsigned h139 = NOH;
static unsigned char nextlsn[NCLI];
static unsigned char sreq[80];          /* Sitzungsanfrage/-antwort       */
static struct fapi_nbq dq;              /* Abschluss offener Befehle      */
static unsigned char dbuf[512];         /* Daten eines Datagramms         */
static unsigned char obuf[600];         /* Datagramm senden               */
static unsigned dgid;
static int quiet;

/* Antwort auf die laufende eigene Anfrage (rx_packet fuellt sie) */
static unsigned pq_trn, pq_got, pq_len;
static unsigned char pq_buf[600];
static unsigned char pq_from[4];
static unsigned trn = 0x4E00;

#ifndef FAPI32
static struct fapi_nbq q;               /* Auftrag (erster Thread)        */
#endif
static unsigned char sbuf[600];         /* Senden (erster Thread)         */
static unsigned char rbuf[600];         /* Empfangen                      */
static unsigned char rx_from[4];
static unsigned rx_port;
static unsigned char abuf[60 + 18 * 64];  /* ADAPTER STATUS / FIND NAME   */
static unsigned char tbuf[600];         /* Antworten auf Anfragen         */
static char args[128];

#ifndef FAPI32
unsigned short ds_sel(void);
#pragma aux ds_sel = "mov ax,ds" __value [__ax];

/* ---- Kunde GUI.EXE (N2e, include/nbw.h) -------------------------------
   Auftraege der GUI kommen nicht ueber den Kernel, sondern aus dem
   gemeinsamen Segment; ihre id hat Bit 7 (Platz im unteren Nibble), ihre
   Adressen (NCB, Puffer) sind Versaetze im Segment. Alle Zugriffe auf
   Box-Speicher laufen ueber nbq_xfer/nbq_done, die beides unterscheiden. */
static struct nbw_hdr __far *wh;
static unsigned wgen[NBW_NCLI];      /* [0] GUI, sonst c[k].gen      */

static unsigned nbq_xfer(struct fapi_nbq *r)
{
    unsigned char __far *f;
    unsigned char *d = (unsigned char *)r->off;
    unsigned k;
    if (!(r->id & WID))
        return fapi_call(FAPI_NBQ, NBQ_XFER, (unsigned)r, (unsigned)ds_sel());
    if (!wh || r->lin < NBW_ARENA || r->lin + r->len > NBW_SIZE)
        return FAPI_ERROR;
    f = (unsigned char __far *)wh + (unsigned)r->lin;
    if (r->dir)
        for (k = 0; k < r->len; k++)
            f[k] = d[k];
    else
        for (k = 0; k < r->len; k++)
            d[k] = f[k];
    return 0;
}

static void nbq_done(struct fapi_nbq *r)
{
    static struct fapi_sem sm;
    struct nbw_slot __far *sl;
    unsigned k;
    if (!(r->id & WID)) {
        fapi_call(FAPI_NBQ, NBQ_DONE, (unsigned)r, 0);
        return;
    }
    if (!wh)
        return;
    sl = &wh->s[r->id & (NBW_SLOTS - 1)];
    if (sl->st != NBWS_BUSY)
        return;                         /* GUI neu gestartet              */
    for (k = 0; k < NBQ_NCB; k++)
        sl->ncb[k] = r->ncb[k];
    sl->st = NBWS_DONE;
    if (!sl->nowait)
        sm.sem = (unsigned long)(void __far *)&sl->sem;
    else if (sl->cli && sl->cli < NBW_NCLI)
        sm.sem = (unsigned long)(void __far *)&wh->c[sl->cli].sem_done;
    else
        sm.sem = (unsigned long)(void __far *)&wh->sem_done;
    sm.ms = 0;
    DosSemClear(&sm);
}

static void box_reset(unsigned b);
static void pend_drop(unsigned b, unsigned num, unsigned rc);
static void ss_box_end(unsigned b);
static void ml_box_end(unsigned b);
static int w_alive(unsigned k);
static unsigned do_ncb(unsigned b);
static void local_pump(void);
static void fw_rule(void);

/* Kunde neu angemeldet (gen + 1): alles vergessen, was er hatte. Wird
   vor jedem Auftrag geprueft, nachdem er gewaehlt ist - der Kunde erhoeht
   gen, bevor er Auftraege stellt, die schon neu gelten. */
static void w_gen(void)
{
    unsigned k, r;
    for (k = 0; k < NBW_NCLI; k++) {
        r = k ? wh->c[k].gen : wh->gen;
        if (r == wgen[k])
            continue;
        wgen[k] = r;
        pend_drop(WCLI + k, 0, 0);
        ss_box_end(WCLI + k);
        ml_box_end(WCLI + k);
        box_reset(WCLI + k);
        boxon[WCLI + k] = 0;
    }
}

/* Kunde k (1..7): sein Programm laeuft noch? (k 0: GUI, immer ja) */
static int w_alive(unsigned k)
{
    static struct fapi_proc pi;
    if (!k || !wh)
        return 1;
    return wh->c[k].pid &&
           !fapi_call(FAPI_PROC, PROC_INFO, wh->c[k].pid - 1, (unsigned)&pi) && pi.state;
}

/* Programme, die ohne NetBiosClose endeten: Namen, Sitzungen und
   Mailslots freigeben (sonst blieben sie, bis der Platz neu vergeben ist) */
static void w_dead(void)
{
    unsigned k;
    for (k = 1; k < NBW_NCLI; k++)
        if (boxon[WCLI + k] && !w_alive(k)) {
            pend_drop(WCLI + k, 0, 0);
            ss_box_end(WCLI + k);
            ml_box_end(WCLI + k);
            box_reset(WCLI + k);
            boxon[WCLI + k] = 0;
        }
}

/* neue Auftraege der GUI und der NetBios*-Kunden ausfuehren */
static void w_poll(void)
{
    struct nbw_slot __far *sl;
    unsigned i, k, r;
    if (!wh)
        return;
    w_gen();
    for (;;) {                          /* aeltester Auftrag zuerst       */
        for (sl = 0, k = 0; k < NBW_SLOTS; k++)
            if (wh->s[k].st == NBWS_POST &&
                (!sl || (short)(wh->s[k].seq - sl->seq) < 0)) {
                sl = &wh->s[k];
                i = k;
            }
        if (!sl)
            break;
        w_gen();
        sl->st = NBWS_BUSY;
        q.id = WID | i;
        q.box = WCLI + (sl->cli < NBW_NCLI ? sl->cli : 0);
        q.flags = sl->nowait ? 0 : NBQF_WAIT;
        q.lin = (unsigned)(unsigned long)(void __far *)sl->ncb;
        for (k = 0; k < NBQ_NCB; k++)
            q.ncb[k] = sl->ncb[k];
        fw_rule();
        r = do_ncb(q.box);
        if (r != R_PEND) {
            q.ncb[NCB_RET] = (unsigned char)r;
            q.ncb[NCB_CPLT] = (unsigned char)r;
            nbq_done(&q);
        }
        local_pump();
    }
}

#endif /* FAPI32 */

static void say(const char *s)
{
    if (!quiet)
        DosWrite(STDOUT, s, slen(s));
}


static unsigned w16(const unsigned char *p) { return p[0] | ((unsigned)p[1] << 8); }
/* Adresse eines Puffers im NCB n bei o */
static unsigned long nlin(const unsigned char *n, unsigned o)
{
#ifdef FAPI32                           /* Stelle in den Daten des Auftrags */
    return (unsigned long)w16(n + o + 2) << 16 | w16(n + o);
#else
    return ((unsigned long)w16(n + o + 2) << 4) + w16(n + o);
#endif
}
static unsigned b16(const unsigned char *p) { return ((unsigned)p[0] << 8) | p[1]; }
static void pb16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }

static int same16(const unsigned char *a, const unsigned char *b)
{
    unsigned k;
    for (k = 0; k < 16 && a[k] == b[k]; k++)
        ;
    return k == 16;
}

static void xcopy16(unsigned char *d, const unsigned char *s)
{
    unsigned k;
    for (k = 0; k < 16; k++)
        d[k] = s[k];
}

static int same4(const unsigned char *a, const unsigned char *b)
{
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

/* ---- Pakete ------------------------------------------------------------ */
/* Name in NBT-Form (erste Stufe, ohne Bereich): 34 Byte */
static unsigned char *put_name(unsigned char *p, const unsigned char *n)
{
    unsigned k;
    *p++ = 32;
    for (k = 0; k < 16; k++) {
        *p++ = (unsigned char)('A' + (n[k] >> 4));
        *p++ = (unsigned char)('A' + (n[k] & 15));
    }
    *p++ = 0;
    return p;
}

/* Name aus dem Paket (bei p) -> n; Laenge im Paket, 0 = unbrauchbar */
static unsigned get_name(const unsigned char *pkt, unsigned len, unsigned off,
                         unsigned char *n)
{
    unsigned k, o = off;
    if (o < len && (pkt[o] & 0xC0) == 0xC0) {   /* Zeiger (Antworten)    */
        if (o + 2 > len)
            return 0;
        k = ((pkt[o] & 0x3F) << 8) | pkt[o + 1];
        if (k >= len || (pkt[k] & 0xC0) == 0xC0)
            return 0;                   /* nur eine Stufe                 */
        return get_name(pkt, len, k, n) ? 2 : 0;
    }
    if (o + 34 > len || pkt[o] != 32)
        return 0;
    for (k = 0; k < 16; k++) {
        unsigned char a = (unsigned char)(pkt[o + 1 + 2 * k] - 'A');
        unsigned char b = (unsigned char)(pkt[o + 2 + 2 * k] - 'A');
        if (a > 15 || b > 15)
            return 0;
        n[k] = (unsigned char)(a << 4 | b);
    }
    o += 33;
    while (o < len && pkt[o])           /* Bereich (Scope) ueberspringen */
        o += pkt[o] + 1;
    return o < len ? o + 1 - off : 0;
}

static unsigned hdr(unsigned char *p, unsigned id, unsigned f, unsigned qd,
                    unsigned an, unsigned ar)
{
    unsigned k;
    for (k = 0; k < 12; k++)
        p[k] = 0;
    pb16(p, id);
    pb16(p + 2, f);
    pb16(p + 4, qd);
    pb16(p + 6, an);
    pb16(p + 10, ar);
    return 12;
}

/* Satz: Name, Typ, Klasse IN, TTL, Daten (Flags + IPv4) */
static unsigned char *put_rr(unsigned char *p, const unsigned char *n,
                             unsigned flags, unsigned long ttl)
{
    if (n)
        p = put_name(p, n);
    else {
        *p++ = 0xC0;                    /* Zeiger auf die Frage          */
        *p++ = 12;
    }
    pb16(p, T_NB);
    pb16(p + 2, 1);
    pb16(p + 4, (unsigned)(ttl >> 16));
    pb16(p + 6, (unsigned)ttl);
    pb16(p + 8, 6);
    pb16(p + 10, flags);
    p[12] = myip[0]; p[13] = myip[1]; p[14] = myip[2]; p[15] = myip[3];
    return p + 16;
}

static void send_to(const unsigned char *ip, unsigned port, unsigned char *pkt,
                    unsigned len)
{
    struct fapi_sockio io;
    unsigned k;
    io.h = port == 138 ? h138 : h137;
    io.buf = (unsigned)pkt;
    io.len = len;
    io.flags = 0;
    io.timeout = 0;
    io.addr.len = 16;
    io.addr.family = AF_INET;
    io.addr.port = htons(port);
    for (k = 0; k < 4; k++)
        io.addr.a4[k] = ip[k];
    DosNet(NET_SENDTO, &io, sizeof(io));
}

static unsigned char bcast[4] = { 255, 255, 255, 255 };  /* -> Netz.255 */

static void rx_packet(unsigned len, const unsigned char *from, unsigned port);

static void dg_packet(unsigned len, const unsigned char *from);

/* ein Paket von h holen -> Laenge, 0 = nichts */
static unsigned rx_one(unsigned h)
{
    struct fapi_sockio io;
    unsigned r, k;
    io.h = h;
    io.buf = (unsigned)rbuf;
    io.len = sizeof(rbuf);
    io.flags = 0;
    io.timeout = 1;
    r = DosNet(NET_RECVFROM, &io, sizeof(io));
    if (FAPI_FAILED(r) || !r)
        return 0;
    for (k = 0; k < 4; k++)
        rx_from[k] = io.addr.family == AF_INET6 ? io.addr.a6[12 + k] : io.addr.a4[k];
    rx_port = ntohs(io.addr.port);
    return r;
}

/* UDP 137/138, TCP 139 und Sitzungen mit offenem RECEIVE: bis ms warten,
   Angekommenes bearbeiten (je Aufruf hoechstens NSEL_MAX Sockets) */
static struct ss *rx_ss(unsigned i);
static void ss_netrx(struct ss *s);
static void ss_accept(void);
static unsigned mc_h(unsigned i);
static void mc_rxi(unsigned i);
static void net_poll(unsigned ms)
{
    static struct fapi_select sl;
    static unsigned char who[NSEL_MAX];
    unsigned n, i, k, j = 0;
    struct ss *s;
    for (;;) {
        n = 0;
        if (!j) {
            sl.e[n].h = h137, who[n++] = 0xF0;
            sl.e[n].h = h138, who[n++] = 0xF1;
            if (h139 != NOH)
                sl.e[n].h = h139, who[n++] = 0xF2;
            for (i = 0; (k = mc_h(i)) != 0xFFFE; i++)
                if (k != NOH)
                    sl.e[n].h = k, who[n++] = (unsigned char)(0xE0 + i);
        }
        for (; j < NSS && n < NSEL_MAX; j++)
            if ((s = rx_ss(j)) != 0)
                sl.e[n].h = s->h, who[n++] = (unsigned char)j;
        if (!n)
            return;
        for (i = 0; i < n; i++) {
            sl.e[i].want = SEL_READ;
            sl.e[i].ready = 0;
        }
        sl.n = n;
        sl.timeout = who[0] == 0xF0 ? ms : 0;
        k = DosNet(NET_SELECT, &sl, sizeof(sl));
        if (!FAPI_FAILED(k) && k)
            for (i = 0; i < n; i++) {
                if (!(sl.e[i].ready & (SEL_READ | SEL_ERR)))
                    continue;
                if (who[i] == 0xF0) {
                    if ((k = rx_one(h137)) != 0)
                        rx_packet(k, rx_from, rx_port);
                } else if (who[i] == 0xF1) {
                    if ((k = rx_one(h138)) != 0)
                        dg_packet(k, rx_from);
                } else if (who[i] == 0xF2)
                    ss_accept();
                else if (who[i] >= 0xE0)
                    mc_rxi(who[i] - 0xE0);
                else if ((s = rx_ss(who[i])) != 0)
                    ss_netrx(s);
            }
        if (j >= NSS)
            return;
    }
}

/* bis zur Antwort auf pq_trn oder Ablauf von wait Takten (10 ms);
   andere Pakete werden dabei normal bearbeitet */
static void rx_until(unsigned wait)
{
    unsigned t0 = (unsigned)DosQTicks();
    while (!pq_got && (unsigned)DosQTicks() - t0 < wait)
        net_poll(20);
}

/* Anfrage senden und auf die erste Antwort warten (tries x wait Takte).
   Zwischen den Versuchen bleibt die Kennung gleich (RFC 1002).
   -> Laenge der Antwort in pq_buf, 0 = keine */
static unsigned ask(const unsigned char *ip, unsigned len, unsigned tries, unsigned wait)
{
    unsigned i, r = 0;
    pq_trn = b16(sbuf);
    pq_got = 0;
    for (i = 0; i < tries && !r; i++) {
        send_to(ip, 137, sbuf, len);
        rx_until(wait);
        if (pq_got && (pq_buf[2] & 0x78) == (OP_WACK << 3)) {
            pq_got = 0;                 /* WINS: Warte-Bestaetigung      */
            rx_until(500);
        }
        if (pq_got)
            r = pq_len;
    }
    pq_trn = 0;
    return r;
}

/* Anmelden (OP_REG) bzw. freigeben (OP_REL) im Netz. -> 0 ok, 1 Konflikt */
static int nb_reg(const unsigned char *n, int group, int op)
{
    unsigned char *p;
    unsigned len, r, f = group ? 0x8000 : 0;
    int wi = wins[0] != 0;
    if (!++trn)
        trn++;
    /* WINS (unicast, RD) zuerst, sonst Rundruf (B) */
    p = sbuf + hdr(sbuf, trn, (op << 11) | (op == OP_REG ? 0x0100 : 0) |
                   (wi ? 0 : 0x0010), 1, 0, 1);
    p = put_name(p, n);
    pb16(p, T_NB);
    pb16(p + 2, 1);
    p = put_rr(p + 4, 0, f, 300000UL);
    len = (unsigned)(p - sbuf);
    if (op == OP_REL) {
        send_to(wi ? wins : bcast, 137, sbuf, len);
        return 0;
    }
    if (wi) {
        r = ask(wins, len, UC_TRIES, UC_WAIT);
        if (r >= 4)
            return (pq_buf[3] & 15) != 0 && !group;
        /* WINS stumm: Rundruf versuchen */
        sbuf[3] |= 0x10;
        pb16(sbuf + 2, (OP_REG << 11) | 0x0110);
    }
    r = ask(bcast, len, BC_TRIES, BC_WAIT);
    /* B-Knoten: Antwort gibt es nur als Einspruch (RCODE 6 ACT_ERR) */
    return r >= 4 && (pq_buf[3] & 15) != 0 && !group;
}

/* ---- Namenstisch ------------------------------------------------------- */
static struct nm *nm_find(int box, const unsigned char *n)
{
    unsigned i;
    for (i = 0; i < NNM; i++)
        if (nm[i].used && (box < 0 || nm[i].box == (unsigned char)box) &&
            same16(nm[i].n, n))
            return &nm[i];
    return 0;
}

/* noch ein anderer Eintrag mit diesem Namen? */
static int nm_other(const struct nm *e)
{
    unsigned i;
    for (i = 0; i < NNM; i++)
        if (&nm[i] != e && nm[i].used && same16(nm[i].n, e->n))
            return 1;
    return 0;
}

static void nm_del(struct nm *e)
{
    unsigned char n[16];
    unsigned k, g;
    e->used = 0;
    g = !nm_other(e);
    for (k = 0; k < 16; k++)
        n[k] = e->n[k];
    if (g)
        nb_reg(n, e->group, OP_REL);
}

static void box_reset(unsigned b)
{
    unsigned i;
    for (i = 0; i < NNM; i++)
        if (nm[i].used && nm[i].box == (unsigned char)b)
            nm_del(&nm[i]);
    nextnum[b] = 2;
    maxsess[b] = 6;
    boxon[b] = 1;
}

static unsigned add_name(unsigned b, const unsigned char *n, int group)
{
    struct nm *e, *o;
    unsigned i, k, c, num;
    if (!n[0] || n[0] == '*')
        return R_BADNAME;
    if (nm_find(b, n))
        return R_DUPNAME;
    for (c = 0, i = 0; i < NNM; i++)
        if (nm[i].used && nm[i].box == (unsigned char)b)
            c++;
    if (c >= NNAME)
        return R_TABFULL;
    o = nm_find(-1, n);                 /* andere Box / Rechner           */
    if (o && (!o->group || !group))
        return R_INUSE;
    for (e = 0, i = 0; i < NNM; i++)
        if (!nm[i].used) {
            e = &nm[i];
            break;
        }
    if (!e)
        return R_TABFULL;
    if (!o && nb_reg(n, group, OP_REG))
        return R_INUSE;                 /* im Netz schon vergeben         */
    for (num = nextnum[b], k = 0; k < 253; k++) {
        for (i = 0; i < NNM && !(nm[i].used && nm[i].box == (unsigned char)b &&
                                 nm[i].num == num); i++)
            ;
        if (i == NNM)
            break;
        if (++num > 254)
            num = 2;
    }
    for (k = 0; k < 16; k++)
        e->n[k] = n[k];
    e->box = (unsigned char)b;
    e->num = (unsigned char)num;
    e->group = (unsigned char)(group != 0);
    e->used = 1;
    nextnum[b] = (unsigned char)(num >= 254 ? 2 : num + 1);
    q.ncb[NCB_NUM] = (unsigned char)num;
    return R_OK;
}

/* ---- Aufloesen --------------------------------------------------------- */
/* LMHOSTS wie bei Windows: "Adresse Name [#PRE ...]", gilt fuer jedes
   Suffix. Ort wie HOSTS (%ETC% bzw. X:\DOS\SYSTEM). */
static char lm_l[100];
static int lm_match(const unsigned char *n, unsigned char *ip)
{
    unsigned char a[16];
    unsigned i = 0, k, l;
    while (lm_l[i] == ' ' || lm_l[i] == '\t')
        i++;
    k = i;
    while (lm_l[i] && lm_l[i] != ' ' && lm_l[i] != '\t')
        i++;
    if (!lm_l[i])
        return 0;
    lm_l[i++] = 0;
    if (net_pton(lm_l + k, a) || !net_is4(a))
        return 0;
    while (lm_l[i] == ' ' || lm_l[i] == '\t')
        i++;
    for (l = 0; l < 15 && lm_l[i + l] && lm_l[i + l] != ' ' && lm_l[i + l] != '\t'; l++)
        if (up(lm_l[i + l]) != up(n[l]))
            return 0;
    for (k = l; k < 15; k++)
        if (n[k] != ' ')
            return 0;
    for (k = 0; k < 4; k++)
        ip[k] = a[12 + k];
    return 1;
}

static int lmhosts(const unsigned char *n, unsigned char *ip)
{
    static char buf[64];
    char path[80];
    unsigned h, r, i, ln = 0, skip = 0, end = 0;
    if (FAPI_FAILED(DosGetEnv("ETC", path, 60)) || !path[0]) {
        if (FAPI_FAILED(DosGetEnv("COMSPEC", path, 60)) || path[1] != ':')
            return 0;
        path[2] = 0;
        scat(path, "\\DOS\\SYSTEM", sizeof(path));
    }
    if (path[slen(path) - 1] != '\\')
        scat(path, "\\", sizeof(path));
    scat(path, "LMHOSTS", sizeof(path));
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        return 0;
    while (!end) {
        r = DosRead(h, buf, sizeof(buf));
        if (FAPI_FAILED(r) || r == 0) {
            buf[0] = '\n';
            r = 1;
            end = 1;
        }
        for (i = 0; i < r; i++) {
            char ch = buf[i];
            if (ch == '\r' || ch == '\n') {
                lm_l[ln] = 0;
                if (ln && lm_match(n, ip)) {
                    DosClose(h);
                    return 1;
                }
                ln = skip = 0;
            } else if (ch == '#')
                skip = 1;
            else if (!skip && ln < sizeof(lm_l) - 1)
                lm_l[ln++] = ch;
        }
    }
    DosClose(h);
    return 0;
}

/* Name -> IPv4 und Gruppe; 0 = nicht gefunden */
static int resolve(const unsigned char *n, unsigned char *ip, unsigned *grp)
{
    unsigned char *p, rn[16];
    unsigned len, r, o, k, an;
    int bc;
    *grp = 0;
    if (nm_find(-1, n)) {
        for (k = 0; k < 4; k++)
            ip[k] = myip[k];
        *grp = nm_find(-1, n)->group;
        return 1;
    }
    if (lmhosts(n, ip))
        return 1;
    for (bc = wins[0] ? 0 : 1; bc < 2; bc++) {
        if (!++trn)
            trn++;
        p = sbuf + hdr(sbuf, trn, 0x0100 | (bc ? 0x0010 : 0), 1, 0, 0);
        p = put_name(p, n);
        pb16(p, T_NB);
        pb16(p + 2, 1);
        len = (unsigned)(p + 4 - sbuf);
        r = bc ? ask(bcast, len, BC_TRIES, BC_WAIT) : ask(wins, len, UC_TRIES, UC_WAIT);
        if (r < 12 || (pq_buf[3] & 15) || !(an = b16(pq_buf + 6)))
            continue;
        o = 12;
        if (b16(pq_buf + 4))            /* Frage wiederholt? ueberspringen */
            o += get_name(pq_buf, r, o, rn) + 4;
        k = get_name(pq_buf, r, o, rn);
        if (!k)
            continue;
        o += k;
        if (o + 10 + 6 > r || b16(pq_buf + o) != T_NB)
            continue;
        o += 10;                        /* Typ, Klasse, TTL, RDLENGTH     */
        *grp = (pq_buf[o] & 0x80) != 0;
        for (k = 0; k < 4; k++)
            ip[k] = pq_buf[o + 2 + k];
        return 1;
    }
    return 0;
}

/* ---- Offene Befehle und Datagramme (N2c) ------------------------------- */
/* offenen Befehl beenden: Daten (len, 0 = keine) in seinen Puffer, Absender-
   name nach NCB_CALLNAME, Rueckgabe rc (0: 06h, wenn der Puffer zu kurz war) */
static void pend_done(struct pend *p, const unsigned char *data, unsigned len,
                      const unsigned char *src, unsigned rc)
{
    unsigned k, max = w16(p->ncb + NCB_LEN), n = len;
    dq.id = p->id;
    if (n > max)
        n = max;
    if (n && !rc) {
        dq.lin = nlin(p->ncb, NCB_BUF);
        dq.off = (unsigned)data;
        dq.len = n;
        dq.dir = 1;
        nbq_xfer(&dq);
    }
    if (!rc) {
        p->ncb[NCB_LEN] = (unsigned char)n;
        p->ncb[NCB_LEN + 1] = (unsigned char)(n >> 8);
        if (src)
            for (k = 0; k < 16; k++)
                p->ncb[NCB_CALL + k] = src[k];
        rc = n < len ? R_INCOMPL : R_OK;
    }
    p->ncb[NCB_RET] = p->ncb[NCB_CPLT] = (unsigned char)rc;
    for (k = 0; k < NBQ_NCB; k++)
        dq.ncb[k] = p->ncb[k];
    nbq_done(&dq);
    p->used = 0;
}

/* offene Befehle einer Box beenden (rc) bzw. vergessen (rc 0: Box weg);
   num 0 = alle, sonst nur die fuer diese Namensnummer */
static void pend_drop(unsigned b, unsigned num, unsigned rc)
{
    unsigned i;
    for (i = 0; i < NPEND; i++)
        if (pd[i].used && pd[i].box == (unsigned char)b &&
            (!num || pd[i].num == (unsigned char)num)) {
            if (rc)
                pend_done(&pd[i], 0, 0, 0, rc);
            pd[i].used = 0;
        }
}

static unsigned pend_add(unsigned b, unsigned cmd)
{
    unsigned i, k;
    for (i = 0; i < NPEND && pd[i].used; i++)
        ;
    if (i == NPEND)
        return R_TOOMANY;
    pd[i].used = 1;
    pd[i].box = (unsigned char)b;
    pd[i].cmd = (unsigned char)cmd;
    pd[i].num = q.ncb[NCB_NUM];
    pd[i].id = q.id;
    pd[i].lin = q.lin;
    pd[i].off = 0;
    for (k = 0; k < NBQ_NCB; k++)
        pd[i].ncb[k] = q.ncb[k];
    return R_PEND;
}

/* Datagramm an die Boxen dieses Rechners verteilen: Rundruf an alle
   offenen RECEIVE BROADCAST DATAGRAM, sonst je Box, die den Zielnamen
   hat, ein RECEIVE DATAGRAM fuer seine Nummer oder FFh */
static void ml_dgram(const unsigned char *dst, const unsigned char *d, unsigned len);
static void dg_local(int bc, const unsigned char *src, const unsigned char *dst,
                     const unsigned char *data, unsigned len)
{
    unsigned i, b;
    struct nm *e;
    if (bc) {
        for (i = 0; i < NPEND; i++)
            if (pd[i].used && pd[i].cmd == 0x23)
                pend_done(&pd[i], data, len, src, 0);
        return;
    }
    for (b = 0; b < NCLI; b++) {
        if (!(e = nm_find(b, dst)))
            continue;
        for (i = 0; i < NPEND; i++)
            if (pd[i].used && pd[i].box == (unsigned char)b && pd[i].cmd == 0x21 &&
                (pd[i].num == e->num || pd[i].num == 0xFF)) {
                pend_done(&pd[i], data, len, src, 0);
                break;
            }
    }
}

/* Datagramm von UDP 138 (RFC 1002 4.4.1): nur ganze, keine Bruchstuecke */
static void dg_packet(unsigned len, const unsigned char *from)
{
    unsigned char src[16], dst[16];
    unsigned o, k, t = rbuf[0], dl;
    if (len < 14 + 68 || t < 0x10 || t > 0x12 || same4(from, myip) ||
        (rbuf[1] & 0x01) || b16(rbuf + 12))
        return;                         /* M-Bit/Versatz: Bruchstueck     */
    o = 14;
    if (!(k = get_name(rbuf, len, o, src)))
        return;
    o += k;
    if (!(k = get_name(rbuf, len, o, dst)))
        return;
    o += k;
    dl = b16(rbuf + 10);                /* DGM_LENGTH: Namen + Daten      */
    if (dl < o - 14 || 14 + dl > len)
        dl = len - 14;
    dg_local(t == 0x12, src, dst, rbuf + o, 14 + dl - o);
    if (t != 0x12)
        ml_dgram(dst, rbuf + o, 14 + dl - o);
}

/* SEND (BROADCAST) DATAGRAM: aus der Box lesen, an eigene Boxen und ins
   Netz (eindeutige Namen ueber LMHOSTS/WINS direkt, sonst Rundruf) */
static unsigned dg_send(unsigned b, int bc)
{
    static const unsigned char star[16] = { '*' };
    unsigned char ip[4], *p, *dst = bc ? (unsigned char *)star : q.ncb + NCB_CALL;
    unsigned len = w16(q.ncb + NCB_LEN), i, grp = 0, t;
    struct nm *e = 0, *l;
    for (i = 0; i < NNM; i++)
        if (nm[i].used && nm[i].box == (unsigned char)b && nm[i].num == q.ncb[NCB_NUM])
            e = &nm[i];
    if (!e)
        return R_BADNUM;
    if (len > sizeof(dbuf))
        return R_BADLEN;
    l = bc ? 0 : nm_find(-1, dst);
    t = bc ? 0x12 : 0x11;               /* Gruppe/unbekannt: Rundruf      */
    if (!bc && !l && resolve(dst, ip, &grp) && !grp)
        t = 0x10;                       /* eindeutig, Adresse bekannt     */
    else
        for (i = 0; i < 4; i++)
            ip[i] = bcast[i];
    /* erst jetzt lesen: resolve bearbeitet nebenher Pakete (dbuf) */
    if (len) {
        q.lin = nlin(q.ncb, NCB_BUF);
        q.off = (unsigned)dbuf;
        q.len = len;
        q.dir = 0;
        if (nbq_xfer(&q))
            return R_NETCOND;
    }
    dg_local(bc, e->n, dst, dbuf, len);
    if (l && !l->group)
        return R_OK;                    /* eindeutig hier: nicht ins Netz */
    p = obuf;
    p[0] = (unsigned char)t;
    p[1] = 0x02;                        /* erstes Stueck, B-Knoten        */
    if (!++dgid)
        dgid++;
    pb16(p + 2, dgid);
    for (i = 0; i < 4; i++)
        p[4 + i] = myip[i];
    pb16(p + 8, 138);
    pb16(p + 10, 68 + len);
    pb16(p + 12, 0);
    p = put_name(p + 14, e->n);
    p = put_name(p, dst);
    for (i = 0; i < len; i++)
        p[i] = dbuf[i];
    send_to(ip, 138, obuf, (unsigned)(p + len - obuf));
    return R_OK;
}

/* CANCEL: offenen Befehl der Box (NCB bei NCB_BUFFER) beenden */
static unsigned cancel(unsigned b)
{
    unsigned long lin = nlin(q.ncb, NCB_BUF);
    unsigned i;
    for (i = 0; i < NPEND; i++)
        if (pd[i].used && pd[i].box == (unsigned char)b && pd[i].lin == lin) {
            pend_done(&pd[i], 0, 0, 0, R_CANCEL);
            return R_OK;
        }
    return R_CANCELD;                   /* schon fertig / unbekannt       */
}

static unsigned put_box(unsigned len);

/* ---- Sitzungen (N2d, RFC 1002 4.3: TCP 139) ---------------------------- */
/* Box-Speicher des Auftrags id <-> p (dir 1 = in die Box) */
static unsigned xfer(unsigned id, unsigned long lin, unsigned char *p,
                     unsigned len, unsigned dir)
{
    dq.id = id;
    dq.lin = lin;
    dq.off = (unsigned)p;
    dq.len = len;
    dq.dir = dir;
    return nbq_xfer(&dq);
}

/* offenen Befehl mit rc beenden (NCB wie in p->ncb) */
static void pend_fin(struct pend *p, unsigned rc)
{
    unsigned k;
    p->ncb[NCB_RET] = p->ncb[NCB_CPLT] = (unsigned char)rc;
    dq.id = p->id;
    for (k = 0; k < NBQ_NCB; k++)
        dq.ncb[k] = p->ncb[k];
    nbq_done(&dq);
    p->used = 0;
}

static unsigned sock_io(unsigned fn, unsigned h, unsigned char *buf,
                        unsigned len, unsigned ms)
{
    static struct fapi_sockio io;
    io.h = h;
    io.buf = (unsigned)buf;
    io.len = len;
    io.flags = 0;
    io.timeout = ms;
    return DosNet(fn, &io, sizeof(io));
}

/* genau len Byte lesen (ms je Teil) -> gelesen; 0 = Gegenseite zu */
static unsigned recv_all(unsigned h, unsigned char *p, unsigned len, unsigned ms)
{
    unsigned n = 0, r;
    while (n < len) {
        r = sock_io(NET_RECV, h, p + n, len - n, ms);
        if (FAPI_FAILED(r) || !r)
            break;
        n += r;
    }
    return n;
}

static int send_all(unsigned h, unsigned char *p, unsigned len)
{
    unsigned n = 0, r;
    while (n < len) {
        r = sock_io(NET_SEND, h, p + n, len - n, 10000);
        if (FAPI_FAILED(r) || !r)
            return 0;
        n += r;
    }
    return 1;
}

static struct ss *ss_find(unsigned b, unsigned lsn)
{
    unsigned i;
    for (i = 0; i < NSS; i++)
        if (ss[i].used && ss[i].box == (unsigned char)b && ss[i].lsn == (unsigned char)lsn)
            return &ss[i];
    return 0;
}

static unsigned ss_count(unsigned b)
{
    unsigned i, n = 0;
    for (i = 0; i < NSS; i++)
        if (ss[i].used && ss[i].box == (unsigned char)b)
            n++;
    return n;
}

/* neue Sitzung der Box b (Platz vorher pruefen) */
static struct ss *ss_new(unsigned b, unsigned num, const unsigned char *rn, unsigned h)
{
    unsigned i, k;
    struct ss *s;
    if (ss_count(b) >= maxsess[b])
        return 0;
    for (i = 0; i < NSS && ss[i].used; i++)
        ;
    if (i == NSS)
        return 0;
    s = &ss[i];
    do {                                /* LSN 1..254, frei in der Box    */
        if (++nextlsn[b] == 0 || nextlsn[b] == 0xFF)
            nextlsn[b] = 1;
    } while (ss_find(b, nextlsn[b]));
    s->used = 1;
    s->box = (unsigned char)b;
    s->lsn = nextlsn[b];
    s->num = (unsigned char)num;
    s->st = SS_OPEN;
    s->peer = 0;
    s->inmsg = 0;
    s->h = h;
    s->rem = 0;
    for (k = 0; k < 16; k++)
        s->rn[k] = rn[k];
    return s;
}

/* offener RECEIVE fuer s: erst 15h dieser Sitzung, dann 16h (Nummer/FFh) */
static struct pend *rx_pend(struct ss *s)
{
    unsigned i;
    for (i = 0; i < NPEND; i++)
        if (pd[i].used && pd[i].box == s->box && pd[i].cmd == 0x15 &&
            pd[i].ncb[NCB_LSN] == s->lsn)
            return &pd[i];
    for (i = 0; i < NPEND; i++)
        if (pd[i].used && pd[i].box == s->box && pd[i].cmd == 0x16 &&
            (pd[i].num == 0xFF || pd[i].num == s->num))
            return &pd[i];
    return 0;
}

/* Sitzung i, wenn sie auf TCP 139 liest und jemand empfangen will */
static struct ss *rx_ss(unsigned i)
{
    struct ss *s = &ss[i];
    if (!s->used || s->st != SS_OPEN || s->h == NOH || !rx_pend(s))
        return 0;
    return s;
}

/* offener SEND der Sitzung s (lokal) */
static struct pend *tx_pend(struct ss *s)
{
    unsigned i;
    for (i = 0; i < NPEND; i++)
        if (pd[i].used && pd[i].box == s->box && (pd[i].cmd == 0x14 || pd[i].cmd == 0x17) &&
            pd[i].ncb[NCB_LSN] == s->lsn)
            return &pd[i];
    return 0;
}

static void ss_free(struct ss *s)
{
    if (s->h != NOH)
        DosClose(s->h);
    s->used = 0;
}

/* offene Befehle der Sitzung s mit rc beenden (RECEIVE ANY nicht) */
static void ss_flush(struct ss *s, unsigned rc)
{
    unsigned i;
    for (i = 0; i < NPEND; i++)
        if (pd[i].used && pd[i].box == s->box && pd[i].ncb[NCB_LSN] == s->lsn &&
            (pd[i].cmd == 0x14 || pd[i].cmd == 0x15 || pd[i].cmd == 0x17))
            pend_fin(&pd[i], rc);
}

/* Gegenseite ist weg: melden (offener RECEIVE bekommt rc), dann frei;
   ohne offenen RECEIVE bleibt sie bis zum naechsten Befehl stehen */
static void ss_dead(struct ss *s, unsigned rc)
{
    struct pend *p;
    if (s->h != NOH) {
        DosClose(s->h);
        s->h = NOH;
    }
    s->peer = 0;
    s->st = SS_DEAD;
    s->inmsg = (unsigned char)rc;       /* (merkt den Grund)              */
    if ((p = rx_pend(s)) == 0) {
        ss_flush(s, rc);                /* offene SENDs (lokal)           */
        return;
    }
    p->ncb[NCB_LSN] = s->lsn;
    p->ncb[NCB_NUM] = s->num;
    ss_flush(s, rc);
    if (p->used)                        /* RECEIVE ANY                    */
        pend_fin(p, rc);
    s->used = 0;
}

/* Sitzung von hier aus beenden (HANGUP, RESET, Box weg): Gegenseite
   (lokal) erfaehrt es als 0Ah */
static void ss_hang(struct ss *s, unsigned rc)
{
    if (rc)
        ss_flush(s, rc);
    if (s->peer)
        ss_dead(&ss[s->peer - 1], R_CLOSED);
    ss_free(s);
}

/* lokale Sitzungen: offene SENDs in offene RECEIVEs der Gegenseite */
static void local_pump(void)
{
    unsigned i, k, n, max;
    unsigned long tot, o, l1;
    struct ss *r, *t;
    struct pend *ps, *pr;
    for (i = 0; i < NSS; i++) {
        r = &ss[i];
        if (!r->used || r->st != SS_OPEN || !r->peer)
            continue;
        t = &ss[r->peer - 1];
        while ((ps = tx_pend(t)) != 0 && (pr = rx_pend(r)) != 0) {
            l1 = w16(ps->ncb + NCB_LEN);
            tot = l1 + (ps->cmd == 0x17 ? w16(ps->ncb + NCB_CALL) : 0);
            max = w16(pr->ncb + NCB_LEN);
            n = tot - ps->off > max ? max : (unsigned)(tot - ps->off);
            for (o = 0; o < n; o += k) {
                k = n - (unsigned)o > sizeof(dbuf) ? sizeof(dbuf) : n - (unsigned)o;
                if (ps->off + o < l1 && ps->off + o + k > l1)
                    k = (unsigned)(l1 - ps->off - o);   /* bis Puffer 1 zu Ende */
                if (ps->off + o < l1)
                    xfer(ps->id, nlin(ps->ncb, NCB_BUF) + ps->off + o, dbuf, k, 0);
                else
                    xfer(ps->id, nlin(ps->ncb, NCB_CALL + 2) + ps->off + o - l1, dbuf, k, 0);
                xfer(pr->id, nlin(pr->ncb, NCB_BUF) + o, dbuf, k, 1);
            }
            ps->off += n;
            pr->ncb[NCB_LEN] = (unsigned char)n;
            pr->ncb[NCB_LEN + 1] = (unsigned char)(n >> 8);
            pr->ncb[NCB_LSN] = r->lsn;
            pr->ncb[NCB_NUM] = r->num;
            k = ps->off < tot ? R_INCOMPL : R_OK;
            if (ps->off >= tot)         /* erst den Sender, dann den      */
                pend_fin(ps, R_OK);     /* Empfaenger (der laeuft gleich) */
            pend_fin(pr, k);
        }
    }
}

/* Daten von TCP 139 an einen offenen RECEIVE (Socket ist lesbar) */
static void ss_netrx(struct ss *s)
{
    struct pend *p;
    unsigned char h[4];
    unsigned max, n, k, o;
    if (!s->inmsg) {
        k = recv_all(s->h, h, 4, 2000);
        if (k != 4) {
            ss_dead(s, k ? R_ABORT : R_CLOSED);
            return;
        }
        if (h[0] == 0x85)               /* SESSION KEEP ALIVE             */
            return;
        if (h[0] != 0x00) {             /* in offener Sitzung: Unsinn     */
            ss_dead(s, R_ABORT);
            return;
        }
        s->rem = ((unsigned long)(h[1] & 1) << 16) | b16(h + 2);
        s->inmsg = 1;
    }
    if ((p = rx_pend(s)) == 0)
        return;
    max = w16(p->ncb + NCB_LEN);
    n = s->rem > max ? max : (unsigned)s->rem;
    for (o = 0; o < n; o += k) {
        k = n - o > sizeof(dbuf) ? sizeof(dbuf) : n - o;
        if (recv_all(s->h, dbuf, k, 5000) != k) {
            ss_dead(s, R_ABORT);
            return;
        }
        xfer(p->id, nlin(p->ncb, NCB_BUF) + o, dbuf, k, 1);
    }
    s->rem -= n;
    if (!s->rem)
        s->inmsg = 0;
    p->ncb[NCB_LEN] = (unsigned char)n;
    p->ncb[NCB_LEN + 1] = (unsigned char)(n >> 8);
    p->ncb[NCB_LSN] = s->lsn;
    p->ncb[NCB_NUM] = s->num;
    pend_fin(p, s->rem ? R_INCOMPL : R_OK);
}

/* NBT-Sitzungskopf */
static void ss_hdr(unsigned char *p, unsigned type, unsigned long len)
{
    p[0] = (unsigned char)type;
    p[1] = (unsigned char)((len >> 16) & 1);
    pb16(p + 2, (unsigned)len);
}

/* Nachrichtendienst (nbmsg.h): Sitzung mit einem unserer NAME<03> */
static int mc_isname(const unsigned char *cn);
static int mc_new(unsigned h);

/* Anruf auf TCP 139 annehmen (Listener lesbar) */
static void ss_accept(void)
{
    static struct fapi_sockio io;
    unsigned char cn[16], rn[16];
    unsigned h, n, k, i, code;
    struct nm *e;
    struct ss *s;
    io.h = h139;
    io.timeout = 1;
    h = DosNet(NET_ACCEPT, &io, sizeof(io));
    if (FAPI_FAILED(h))
        return;
    n = recv_all(h, sreq, 4, 3000);
    code = 0x8F;                        /* unbestimmter Fehler            */
    if (n != 4 || sreq[0] != 0x81 || sreq[1] || b16(sreq + 2) < 68 ||
        b16(sreq + 2) > sizeof(sreq) - 4 ||
        recv_all(h, sreq + 4, b16(sreq + 2), 3000) != b16(sreq + 2))
        goto no;
    n = 4 + b16(sreq + 2);
    if (!(k = get_name(sreq, n, 4, cn)) || !get_name(sreq, n, 4 + k, rn))
        goto no;
    code = nm_find(-1, cn) ? 0x80 : 0x82;   /* nicht im Listen / unbekannt */
    for (i = 0; i < NPEND; i++) {
        if (!pd[i].used || pd[i].cmd != 0x11 || !same16(pd[i].ncb + NCB_NAME, cn) ||
            (pd[i].ncb[NCB_CALL] != '*' && !same16(pd[i].ncb + NCB_CALL, rn)) ||
            !(e = nm_find(pd[i].box, cn)))
            continue;
        if (!(s = ss_new(pd[i].box, e->num, rn, h))) {
            code = 0x83;                /* keine Mittel                   */
            break;
        }
        ss_hdr(sreq, 0x82, 0);
        if (!send_all(h, sreq, 4)) {
            ss_free(s);
            return;
        }
        pd[i].ncb[NCB_LSN] = s->lsn;
        for (k = 0; k < 16; k++)
            pd[i].ncb[NCB_CALL + k] = rn[k];
        pend_fin(&pd[i], R_OK);
        return;
    }
    if (mc_isname(cn)) {                /* Kurznachricht (NET SEND)       */
        code = 0x83;
        if (mc_new(h)) {
            ss_hdr(sreq, 0x82, 0);
            send_all(h, sreq, 4);       /* (Fehler merkt das Lesen)       */
            return;
        }
    }
no:
    ss_hdr(sreq, 0x83, 1);
    sreq[4] = (unsigned char)code;
    send_all(h, sreq, 5);
    DosClose(h);
}

/* CALL: lokal an eine LISTEN einer Box, sonst TCP 139 */
static unsigned ss_call(unsigned b)
{
    static struct fapi_socket so;
    static struct fapi_sockio io;
    unsigned char *n = q.ncb, ip[4];
    unsigned i, k, h, r, grp;
    struct nm *e, *t;
    struct ss *s, *s2;
    if (!(e = nm_find(b, n + NCB_NAME)))
        return R_BADNAME;
    if (ss_count(b) >= maxsess[b])
        return R_SSFULL;
    if ((t = nm_find(-1, n + NCB_CALL)) != 0) {     /* Name hier          */
        for (i = 0; i < NPEND; i++)
            if (pd[i].used && pd[i].cmd == 0x11 && t->box < NCLI &&
                pd[i].box == t->box && same16(pd[i].ncb + NCB_NAME, n + NCB_CALL) &&
                (pd[i].ncb[NCB_CALL] == '*' || same16(pd[i].ncb + NCB_CALL, n + NCB_NAME)))
                break;
        if (i == NPEND)
            return R_REJECT;            /* niemand hoert                  */
        if (!(s = ss_new(b, e->num, n + NCB_CALL, NOH)))
            return R_SSFULL;
        if (!(s2 = ss_new(t->box, t->num, n + NCB_NAME, NOH))) {
            ss_free(s);
            return R_REJECT;
        }
        s->peer = (unsigned char)(s2 - ss + 1);
        s2->peer = (unsigned char)(s - ss + 1);
        pd[i].ncb[NCB_LSN] = s2->lsn;
        for (k = 0; k < 16; k++)
            pd[i].ncb[NCB_CALL + k] = n[NCB_NAME + k];
        pend_fin(&pd[i], R_OK);
        n[NCB_LSN] = s->lsn;
        return R_OK;
    }
    if (!resolve(n + NCB_CALL, ip, &grp) || grp)
        return R_NOFIND;
    so.family = AF_INET;
    so.type = SOCK_STREAM;
    h = DosNet(NET_SOCKET, &so, sizeof(so));
    if (FAPI_FAILED(h))
        return R_SSFULL;
    io.h = h;
    io.addr.len = 16;
    io.addr.family = AF_INET;
    io.addr.port = htons(139);
    for (k = 0; k < 4; k++)
        io.addr.a4[k] = ip[k];
    io.timeout = 6000;
    r = DosNet(NET_CONNECT, &io, sizeof(io));
    if (r) {
        DosClose(h);
        return r == FAPI_ERR_RESET ? R_REJECT : R_NOFIND;
    }
    ss_hdr(sreq, 0x81, 68);
    put_name(put_name(sreq + 4, n + NCB_CALL), n + NCB_NAME);
    if (!send_all(h, sreq, 72) || recv_all(h, sreq, 4, 6000) != 4) {
        DosClose(h);
        return R_NOFIND;
    }
    if (sreq[0] != 0x82) {              /* 83h abgelehnt, 84h umleiten    */
        DosClose(h);
        return R_REJECT;
    }
    if (!(s = ss_new(b, e->num, n + NCB_CALL, h))) {
        DosClose(h);
        return R_SSFULL;
    }
    n[NCB_LSN] = s->lsn;
    return R_OK;
}

/* SEND / CHAIN SEND (chain: zweiter Puffer Laenge NCB_CALL, Adresse +2) */
static unsigned ss_send(struct ss *s, int chain)
{
    unsigned char h[4];
    unsigned long tot, o;
    unsigned l1 = w16(q.ncb + NCB_LEN), l2 = chain ? w16(q.ncb + NCB_CALL) : 0, k, b;
    if (s->peer)
        return pend_add(s->box, chain ? 0x17 : 0x14);
    tot = (unsigned long)l1 + l2;
    ss_hdr(h, 0x00, tot);
    if (!send_all(s->h, h, 4))
        goto bad;
    for (b = 0; b < 2; b++) {
        tot = b ? l2 : l1;
        for (o = 0; o < tot; o += k) {
            k = tot - o > sizeof(dbuf) ? sizeof(dbuf) : (unsigned)(tot - o);
            xfer(q.id, nlin(q.ncb, b ? NCB_CALL + 2 : NCB_BUF) + o, dbuf, k, 0);
            if (!send_all(s->h, dbuf, k))
                goto bad;
        }
    }
    return R_OK;
bad:
    ss_hang(s, R_ABORT);
    return R_ABORT;
}

/* SESSION STATUS: Kopf 4 Byte, je Sitzung 36 Byte */
static unsigned ss_status(unsigned b)
{
    unsigned char *n = q.ncb, *p;
    unsigned i, k, c;
    struct nm *e = 0;
    if (n[NCB_NAME] != '*' && !(e = nm_find(b, n + NCB_NAME)))
        return R_BADNAME;
    abuf[0] = e ? e->num : 0;
    abuf[1] = abuf[2] = abuf[3] = 0;
    for (i = 0; i < NPEND; i++)
        if (pd[i].used && pd[i].box == (unsigned char)b && (!e || pd[i].num == e->num ||
                                                         pd[i].num == 0xFF)) {
            if (pd[i].cmd == 0x21)
                abuf[2]++;
            else if (pd[i].cmd == 0x16)
                abuf[3]++;
        }
    p = abuf + 4;
    for (i = 0; i < NSS && p + 36 <= abuf + sizeof(abuf); i++) {
        if (!ss[i].used || ss[i].box != (unsigned char)b || (e && ss[i].num != e->num))
            continue;
        p[0] = ss[i].lsn;
        p[1] = ss[i].st == SS_OPEN ? 3 : 5;
        for (k = 0; k < NNM; k++)
            if (nm[k].used && nm[k].box == (unsigned char)b && nm[k].num == ss[i].num)
                break;
        for (c = 0; c < 16; c++) {
            p[2 + c] = k < NNM ? nm[k].n[c] : ' ';
            p[18 + c] = ss[i].rn[c];
        }
        p[34] = p[35] = 0;
        for (k = 0; k < NPEND; k++)
            if (pd[k].used && pd[k].box == (unsigned char)b && pd[k].ncb[NCB_LSN] == ss[i].lsn) {
                if (pd[k].cmd == 0x15)
                    p[34]++;
                else if (pd[k].cmd == 0x14 || pd[k].cmd == 0x17)
                    p[35]++;
            }
        abuf[1]++;
        p += 36;
    }
    return put_box((unsigned)(p - abuf));
}

/* alle Sitzungen der Box beenden (RESET, Box weg) */
static void ss_box_end(unsigned b)
{
    unsigned i;
    for (i = 0; i < NSS; i++)
        if (ss[i].used && ss[i].box == (unsigned char)b)
            ss_hang(&ss[i], 0);
}

/* ---- Befehle der Boxen ------------------------------------------------- */
static unsigned put_box(unsigned len)   /* abuf -> Puffer des NCB         */
{
    unsigned max = w16(q.ncb + NCB_LEN), n = len;
    if (n > max)
        n = max;
    if (n) {
        q.lin = nlin(q.ncb, NCB_BUF);
        q.off = (unsigned)abuf;
        q.len = n;
        q.dir = 1;
        nbq_xfer(&q);
    }
    q.ncb[NCB_LEN] = (unsigned char)n;
    q.ncb[NCB_LEN + 1] = (unsigned char)(n >> 8);
    return n < len ? R_INCOMPL : R_OK;
}

static unsigned astat_local(unsigned b)
{
    unsigned i, k, n;
    unsigned char *p;
    for (i = 0; i < 60; i++)
        abuf[i] = 0;
    for (i = 0; i < 6; i++)
        abuf[i] = mac[i];
    abuf[6] = 0xFF;
    abuf[7] = 0xFE;
    abuf[8] = 3;
    abuf[40] = abuf[42] = abuf[44] = 32;
    abuf[52] = maxsess[b];
    abuf[54] = 32;
    abuf[56] = 0x40;                    /* groesstes Datagramm 576        */
    abuf[57] = 0x02;
    for (p = abuf + 60, n = 0, i = 0; i < NNM; i++) {
        if (!nm[i].used || nm[i].box != (unsigned char)b)
            continue;
        for (k = 0; k < 16; k++)
            p[k] = nm[i].n[k];
        p[16] = nm[i].num;
        p[17] = (unsigned char)(NS_REG | (nm[i].group ? NS_GROUP : 0));
        p += 18;
        n++;
    }
    abuf[58] = (unsigned char)n;
    return put_box(60 + 18 * n);
}

/* Knotenstatus eines fremden Rechners -> ADAPTER STATUS (IBM-Aufbau) */
static unsigned astat_remote(const unsigned char *n)
{
    static const unsigned char star[16] = { '*' };
    unsigned char ip[4], *p, rn[16];
    unsigned grp, r, o, k, cnt, i;
    if (!resolve(n, ip, &grp))
        return R_TIMEOUT;
    if (!++trn)
        trn++;
    p = sbuf + hdr(sbuf, trn, 0, 1, 0, 0);
    p = put_name(p, star);
    pb16(p, T_NBSTAT);
    pb16(p + 2, 1);
    r = ask(ip, (unsigned)(p + 4 - sbuf), UC_TRIES, UC_WAIT);
    if (r < 12 || !b16(pq_buf + 6))
        return R_TIMEOUT;
    o = 12;
    k = get_name(pq_buf, r, o, rn);
    if (!k || o + k + 11 > r)
        return R_TIMEOUT;
    o += k + 10;
    cnt = pq_buf[o++];
    if (cnt > 64)
        cnt = 64;
    for (i = 0; i < 60; i++)
        abuf[i] = 0;
    abuf[8] = 3;
    for (p = abuf + 60, i = 0; i < cnt && o + 18 <= r; i++, o += 18) {
        for (k = 0; k < 16; k++)
            p[k] = pq_buf[o + k];
        p[16] = (unsigned char)(i + 2);
        p[17] = (unsigned char)(((pq_buf[o + 16] & 0x04) ? NS_REG : 0) |
                                ((pq_buf[o + 16] & 0x80) ? NS_GROUP : 0) |
                                ((pq_buf[o + 16] >> 3) & 0x03));
        p += 18;
    }
    if (o + 6 <= r)                     /* Statistik: Adapteradresse      */
        for (k = 0; k < 6; k++)
            abuf[k] = pq_buf[o + k];
    abuf[58] = (unsigned char)i;
    return put_box(60 + 18 * i);
}

/* FIND NAME (78h): Kopf 4 Byte + je Knoten 33 Byte; als Absender die
   IPv4-Adresse in den letzten vier Byte (Art von NetBT) */
static unsigned find_name(const unsigned char *n)
{
    unsigned char ip[4];
    unsigned grp, k;
    if (!resolve(n, ip, &grp))
        return R_NOFIND;
    for (k = 0; k < 4 + 33; k++)
        abuf[k] = 0;
    abuf[0] = 1;
    abuf[3] = (unsigned char)grp;
    abuf[4] = 33;
    abuf[6] = 0x40;
    for (k = 0; k < 4; k++) {
        abuf[4 + 3 + 2 + k] = myip[k];
        abuf[4 + 9 + 2 + k] = ip[k];
    }
    return put_box(4 + 33);
}

/* Millisekunden -> Takte zu 10 ms (ohne 32-Bit-Division) */
static unsigned long ms_ticks(unsigned long ms)
{
    unsigned long d = 10UL << 28, r = 0;
    unsigned i;
    for (i = 0; i < 29; i++, d >>= 1) {
        r <<= 1;
        if (ms >= d) {
            ms -= d;
            r |= 1;
        }
    }
    return r + 1;
}

#include "nbmsg.h"

static unsigned do_ncb(unsigned b)
{
    unsigned char *n = q.ncb;
    unsigned cmd = n[NCB_CMD] & 0x7F, k;
    struct nm *e;
    struct ss *s;
    if (cmd == 0x7F)
        return R_BADCMD;
    if (n[NCB_LANA] != 0)
        return R_BADLANA;
    if (!boxon[b])
        box_reset(b);
    switch (cmd) {
    case NBM_CMD:                       /* Mailslots, Nachrichten (6.9)   */
        return m_do(b);
    case 0x32:                          /* RESET                          */
        pend_drop(b, 0, R_CANCEL);
        ss_box_end(b);
        box_reset(b);
        if (n[NCB_LSN])
            maxsess[b] = n[NCB_LSN] > 32 ? 32 : n[NCB_LSN];
        return R_OK;
    case 0x30:                          /* ADD NAME                       */
        return add_name(b, n + NCB_NAME, 0);
    case 0x36:                          /* ADD GROUP NAME                 */
        return add_name(b, n + NCB_NAME, 1);
    case 0x31:                          /* DELETE NAME                    */
        if (!(e = nm_find(b, n + NCB_NAME)))
            return R_BADNAME;
        pend_drop(b, e->num, R_NAMEDEL);
        nm_del(e);
        return R_OK;
    case 0x33:                          /* ADAPTER STATUS                 */
        if (n[NCB_CALL] == '*')
            return astat_local(b);
        return astat_remote(n + NCB_CALL);
    case 0x34:                          /* SESSION STATUS                 */
        return ss_status(b);
    case 0x78:                          /* FIND NAME                      */
        return find_name(n + NCB_CALL);
    case 0x35:                          /* CANCEL                         */
        return cancel(b);
    case 0x20:                          /* SEND DATAGRAM                  */
        return dg_send(b, 0);
    case 0x22:                          /* SEND BROADCAST DATAGRAM        */
        return dg_send(b, 1);
    case 0x21:                          /* RECEIVE DATAGRAM               */
        if (n[NCB_NUM] != 0xFF) {
            for (k = 0; k < NNM && !(nm[k].used && nm[k].box == (unsigned char)b &&
                                     nm[k].num == n[NCB_NUM]); k++)
                ;
            if (k == NNM)
                return R_BADNUM;
        }
        return pend_add(b, cmd);
    case 0x23:                          /* RECEIVE BROADCAST DATAGRAM     */
        return pend_add(b, cmd);
    case 0x70:                          /* UNLINK                         */
        return R_OK;
    case 0x10:                          /* CALL                           */
        return ss_call(b);
    case 0x11:                          /* LISTEN                         */
        if (!nm_find(b, n + NCB_NAME))
            return R_BADNAME;
        if (ss_count(b) >= maxsess[b])
            return R_SSFULL;
        return pend_add(b, cmd);
    case 0x16:                          /* RECEIVE ANY                    */
        if (n[NCB_NUM] != 0xFF) {
            for (k = 0; k < NNM && !(nm[k].used && nm[k].box == (unsigned char)b &&
                                     nm[k].num == n[NCB_NUM]); k++)
                ;
            if (k == NNM)
                return R_BADNUM;
        }
        for (k = 0; k < NSS; k++)       /* geschlossene Sitzung melden    */
            if (ss[k].used && ss[k].box == (unsigned char)b && ss[k].st == SS_DEAD &&
                (n[NCB_NUM] == 0xFF || n[NCB_NUM] == ss[k].num)) {
                n[NCB_LSN] = ss[k].lsn;
                n[NCB_NUM] = ss[k].num;
                ss[k].used = 0;
                return ss[k].inmsg;
            }
        return pend_add(b, cmd);
    case 0x12: case 0x14: case 0x15: case 0x17: case 0x71: case 0x72:
        if ((s = ss_find(b, n[NCB_LSN])) == 0)
            return R_BADLSN;
        if (s->st == SS_DEAD) {         /* Gegenseite weg: Grund melden   */
            s->used = 0;
            return s->inmsg;
        }
        if (cmd == 0x12) {              /* HANGUP                         */
            ss_hang(s, R_CLOSED);
            return R_OK;
        }
        if (cmd == 0x15)                /* RECEIVE                        */
            return pend_add(b, cmd);
        return ss_send(s, cmd == 0x17 || cmd == 0x72);
    }
    return R_BADCMD;
}

/* ---- Empfang: UDP 137 -------------------------------------------------- */
/* Knotenstatus wie Windows: alle angemeldeten Namen + Adapteradresse. 26
   Namen: mehr passen nicht in die 576 Byte eines Pakets (und in tbuf) */
static void node_status(const unsigned char *from, unsigned port, unsigned id)
{
    static const unsigned char star[16] = { '*' };
    unsigned char *p, *cnt;
    unsigned i, j, k, c = 0;
    p = tbuf + hdr(tbuf, id, 0x8400, 0, 1, 0);
    p = put_name(p, star);
    pb16(p, T_NBSTAT);
    pb16(p + 2, 1);
    pb16(p + 4, 0);
    pb16(p + 6, 0);
    p += 10;                            /* RDLENGTH folgt                 */
    cnt = p++;
    for (i = 0; i < NNM && c < 26; i++) {
        if (!nm[i].used)
            continue;
        for (j = 0; j < i && !(nm[j].used && same16(nm[j].n, nm[i].n)); j++)
            ;
        if (j < i)
            continue;                   /* Gruppe mehrerer Boxen: einmal  */
        for (k = 0; k < 16; k++)
            p[k] = nm[i].n[k];
        p[16] = (unsigned char)(0x04 | (nm[i].group ? 0x80 : 0));  /* ACT */
        p[17] = 0;
        p += 18;
        c++;
    }
    *cnt = (unsigned char)c;
    for (k = 0; k < 46; k++)
        p[k] = 0;
    for (k = 0; k < 6; k++)
        p[k] = mac[k];
    p += 46;
    pb16(cnt - 2, (unsigned)(p - cnt));
    send_to(from, port, tbuf, (unsigned)(p - tbuf));
}

static void rx_packet(unsigned len, const unsigned char *from, unsigned port)
{
    unsigned char n[16];
    unsigned id, op, k, type;
    struct nm *e;
    if (len < 12 || same4(from, myip))
        return;                         /* eigener Rundruf                */
    id = b16(rbuf);
    op = (rbuf[2] >> 3) & 15;
    if (rbuf[2] & 0x80) {               /* Antwort                        */
        if (pq_trn && id == pq_trn && !pq_got) {
            for (k = 0; k < len && k < sizeof(pq_buf); k++)
                pq_buf[k] = rbuf[k];
            pq_len = k;
            for (k = 0; k < 4; k++)
                pq_from[k] = from[k];
            pq_got = 1;
        }
        return;
    }
    if (!b16(rbuf + 4) || !(k = get_name(rbuf, len, 12, n)) || 12 + k + 4 > len)
        return;
    type = b16(rbuf + 12 + k);
    if (op == OP_QUERY && type == T_NBSTAT) {
        if (n[0] == '*' || nm_find(-1, n))
            node_status(from, port, id);
        return;
    }
    e = nm_find(-1, n);
    k = e ? e->group : 0;
    if (!e || type != T_NB)
        return;
    if (op == OP_QUERY) {               /* positive Antwort               */
        unsigned char *p = tbuf + hdr(tbuf, id, 0x8500, 0, 1, 0);
        p = put_rr(p, n, k ? 0x8000 : 0, 300000UL);
        send_to(from, port, tbuf, (unsigned)(p - tbuf));
    } else if (op == OP_REG && !k) {    /* Einspruch: Name gehoert uns   */
        unsigned char *p = tbuf + hdr(tbuf, id, 0xAD86, 0, 1, 0);
        p = put_rr(p, n, 0, 0);
        send_to(from, port, tbuf, (unsigned)(p - tbuf));
    }
}

/* ---- Start ------------------------------------------------------------- */
static int get_if(void)                 /* -> 1, wenn IPv4 da ist          */
{
    static struct fapi_netif ni;
    unsigned i, k;
    ni.ifc = 0;
    if (DosNet(NET_IFINFO, &ni, sizeof(ni)))
        return 0;
    for (k = 0; k < 6; k++)
        mac[k] = ni.mac[k];
    for (i = 0; i < ni.naddr && i < NET_MAXADDR; i++)
        if (net_is4(ni.addr[i].a)) {
            unsigned pl = ni.addr[i].plen > 96 ? ni.addr[i].plen - 96 : 0;
            for (k = 0; k < 4; k++) {
                myip[k] = ni.addr[i].a[12 + k];
                /* Rundruf ins eigene Netz wie Windows/Samba (a.b.c.255) */
                bcast[k] = (unsigned char)(myip[k] | (pl >= 8 * (k + 1) ? 0 :
                           pl <= 8 * k ? 0xFF : 0xFF >> (pl - 8 * k)));
            }
            if (myip[0])
                break;
        }
    if (!myip[0])
        return 0;
    /* Rechnername als NAME<00> (eindeutig) */
    for (k = 0; k < 15; k++)
        abuf[k] = ' ';
    abuf[15] = 0;
    for (k = 0; k < 15 && ni.host[k]; k++)
        abuf[k] = (unsigned char)up(ni.host[k]);
    return 1;
}

/* Firewall: UDP 137/138 aus dem eigenen Netz fuer NETBIOS.EXE (Regel nur
   im Speicher; FIREWALL /LOAD loescht sie, der Dienst traegt sie alle 10 s
   wieder ein; FIREWALL SAVE nimmt sie mit) */
static void fw_rule(void)
{
    static struct fapi_fwctl fc;
    unsigned i, n, have = 0, p;
    fc.op = FW_GET;
    fc.idx = 0xFFFF;
    if (DosNet(NET_FWCTL, &fc, sizeof(fc)))
        return;
    n = fc.nrules;
    for (i = 0; i < n; i++) {
        fc.op = FW_GET;
        fc.idx = i;
        if (DosNet(NET_FWCTL, &fc, sizeof(fc)))
            break;
        if (same(fc.r.prog, "NETBIOS.EXE") && !(fc.r.flags & (FWR_DENY | FWR_OUT)))
            have |= fc.r.proto == FWP_TCP ? 2 : fc.r.proto == FWP_UDP ? 1 : 3;
    }                                   /* (auch eigene Regeln zaehlen)   */
    for (p = 1; p <= 2; p++) {
        if (have & p)
            continue;
        for (i = 0; i < sizeof(fc.r); i++)
            ((unsigned char *)&fc.r)[i] = 0;
        scopy(fc.r.prog, "NETBIOS.EXE", sizeof(fc.r.prog));
        fc.r.proto = p == 1 ? FWP_UDP : FWP_TCP;
        fc.r.lo = p == 1 ? 137 : 139;   /* Namen/Datagramme, Sitzungen   */
        fc.r.hi = p == 1 ? 138 : 139;
        fc.r.flags = FWR_LOCAL;
        fc.op = FW_ADD;
        DosNet(NET_FWCTL, &fc, sizeof(fc));
    }
}

#ifdef FAPI32
/* so lange braucht niemand nachzusehen */
static unsigned idle_ms(void)
{
    unsigned i, n = 0, ms = 60000;
    long t;
    for (i = 0; i < NMC; i++)
        if (mc[i].used)
            n++, ms = 1000;
    if (ml[0].n)
        ms = 1000;
    for (i = 0; i < NPEND; i++)
        if (pd[i].used && pd[i].cmd == NBM_CMD && pd[i].off != 0xFFFFFFFFUL) {
            t = (long)(pd[i].off - DosQTicks());
            if (t < (long)(ms / 10))
                ms = t < 0 ? 0 : (unsigned)t * 10;
        }
    for (i = 0; i < NSS; i++)
        n += rx_ss(i) != 0;
    return n > NSEL_MAX - 3 && ms > 20 ? 20 : ms;   /* passt nicht in eine Runde */
}
#endif

void main(void)
{
    static struct fapi_socket so;
    static struct fapi_sockio io;
    unsigned char hn[16], ip[16];
    char *a, w[40];
    static char grp[20];
    unsigned r, k, tries, tfw;

    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a)) {
        word(a, w, sizeof(w));
        if (w[0] == '/' && up(w[1]) == 'Q')
            quiet = 1;
        else if (w[0] == '/' && up(w[1]) == 'W' && up(w[2]) == 'I' && w[5] == ':') {
            if (net_pton(w + 6, ip) || !net_is4(ip)) {
                say("NETBIOS: WINS-Adresse ungueltig.\r\n");
                DosExit(2);
            }
            for (k = 0; k < 4; k++)
                wins[k] = ip[12 + k];
        } else if (w[0] == '/' && up(w[1]) == 'G' && up(w[2]) == 'R' && w[6] == ':')
            scopy(grp, w + 7, 16);
        else if (w[0] == '/' && up(w[1]) == 'N' && up(w[2]) == 'O')
            msg_on = 0;
        else {
            say("NETBIOS [/WINS:a.b.c.d] [/GROUP:Arbeitsgruppe] [/NOMSG] [/Q]\r\n"
                "  NetBIOS der DOS-Boxen ueber TCP/IP, Mailslots und Nachrichten (NET SEND)\r\n"
                "  /NOMSG  keine Nachrichten empfangen\r\n"
                "  (Dienst zu VNETBIOS.SYS; RUN=NETBIOS.EXE in CONFIG.SYS)\r\n");
            DosExit(2);
        }
    }

    so.family = AF_INET;
    so.type = SOCK_DGRAM;
    h137 = DosNet(NET_SOCKET, &so, sizeof(so));
    if (FAPI_FAILED(h137)) {
        say(h137 == FAPI_ERR_NONET ? "NETBIOS: kein Netz (TCPIP.SYS fehlt).\r\n"
                                   : "NETBIOS: kein Socket frei.\r\n");
        DosExit(h137 == FAPI_ERR_NONET ? 0 : 1);
    }
    io.h = h137;
    io.addr.len = 16;
    io.addr.family = AF_INET;
    io.addr.port = htons(137);
    if (DosNet(NET_BIND, &io, sizeof(io))) {
        say("NETBIOS: UDP 137 ist belegt.\r\n");
        DosExit(1);
    }
    io.h = h137;
    io.len = SO_BROADCAST;
    io.flags = 1;
    DosNet(NET_SETOPT, &io, sizeof(io));
    h138 = DosNet(NET_SOCKET, &so, sizeof(so));
    io.h = h138;
    io.addr.len = 16;
    io.addr.family = AF_INET;
    io.addr.port = htons(138);
    if (FAPI_FAILED(h138) || DosNet(NET_BIND, &io, sizeof(io))) {
        say("NETBIOS: UDP 138 ist belegt.\r\n");
        DosExit(1);
    }
    io.h = h138;
    io.len = SO_BROADCAST;
    io.flags = 1;
    DosNet(NET_SETOPT, &io, sizeof(io));
    so.type = SOCK_STREAM;              /* Sitzungen: TCP 139 (ohne geht  */
    h139 = DosNet(NET_SOCKET, &so, sizeof(so));     /* nur CALL)          */
    io.h = h139;
    io.addr.len = 16;
    io.addr.family = AF_INET;
    io.addr.port = htons(139);
    if (!FAPI_FAILED(h139) && DosNet(NET_BIND, &io, sizeof(io)) == 0) {
        io.h = h139;
        io.len = 4;
        if (DosNet(NET_LISTEN, &io, sizeof(io))) {
            DosClose(h139);
            h139 = NOH;
        }
    } else {
        if (!FAPI_FAILED(h139))
            DosClose(h139);
        h139 = NOH;
        say("NETBIOS: TCP 139 ist belegt, Sitzungen nur abgehend.\r\n");
    }
    fw_rule();

    /* auf die Adresse warten (DHCP beim Start), hoechstens 2 Minuten */
    for (tries = 0; !get_if(); tries++) {
        if (tries >= 60) {
            say("NETBIOS: keine IPv4-Adresse.\r\n");
            DosExit(1);
        }
        DosSleep(2000);
    }
    for (k = 0; k < 16; k++)
        hn[k] = abuf[k];

#ifdef FAPI32
    nb_port = nk2(NK_PORT, NB_PORT, sizeof NB_PORT - 1);
    r = nb_port < 0 ? FAPI_ERR_INUSE : 0;
#else
    r = fapi_call(FAPI_NBQ, NBQ_REG, (unsigned)&q, 0);
#endif
    if (r) {
        say(r == FAPI_ERR_INUSE ? "NETBIOS: Dienst laeuft schon.\r\n"
                                : "NETBIOS: Kernel ohne NetBIOS-Bruecke.\r\n");
        DosExit(1);
    }
    /* Rechnername im Netz anmelden (Konflikt: ohne ihn weiter) */
    if (hn[0] != ' ' && !nb_reg(hn, 0, OP_REG)) {
        for (k = 0; k < 16; k++)
            nm[0].n[k] = hn[k];
        nm[0].box = HOSTBOX;
        nm[0].num = 1;
        nm[0].used = 1;
    }
    if (!grp[0] && (FAPI_FAILED(DosGetEnv("WORKGROUP", grp, 16)) || !grp[0]) &&
        FAPI_FAILED(DosGetEnv("USERDOMAIN", grp, 16)))
        grp[0] = 0;
    msg_init(hn, grp);
    for (k = 0; k < 12; k++)
        ip[k] = (unsigned char)(k < 10 ? 0 : 0xFF);
    for (k = 0; k < 4; k++)
        ip[12 + k] = myip[k];
    net_ntop(ip, w);
    say("NETBIOS: Dienst laeuft auf ");
    say(w);
    say(nm[0].used ? ", Rechnername angemeldet.\r\n" : ", Rechnername nicht angemeldet.\r\n");

#ifdef FAPI32
    (void)tfw;
    for (;;) {                          /* schlaeft, bis etwas ist        */
        w_poll();
        ml_pump();
        pop_poll();
        mc_tick();
        nb_open = 1;
        net_poll(idle_ms());
        nb_open = 0;
    }
#else
    /* Win16-Programme (NetBIOSCall in GUI.EXE): gemeinsames Segment */
    r = DosAllocShrSeg(NBW_SIZE, NBW_NAME);
    if (!FAPI_FAILED(r)) {
        wh = (struct nbw_hdr __far *)MK_FP(r, 0);
        wgen[0] = wh->gen;
        for (k = 1; k < NBW_NCLI; k++)
            wgen[k] = wh->c[k].gen;
        wh->magic = NBW_MAGIC;
    }

    tfw = (unsigned)DosQTicks();
    for (;;) {
        w_poll();
        q.timeout = 0;
        r = fapi_call(FAPI_NBQ, NBQ_GET, (unsigned)&q, 0);
        if (FAPI_FAILED(r)) {
            net_poll(20);
            ml_pump();
            pop_poll();
            if ((unsigned)DosQTicks() - tfw >= 1000) {
                fw_rule();              /* FIREWALL /LOAD (AUTOEXEC.CMD)  */
                w_dead();
                mc_tick();
                tfw = (unsigned)DosQTicks();    /* setzt Regeln zurueck */
            }
            continue;
        }
        if (q.box >= NBOXES)
            continue;
        if (q.flags & NBQF_GONE) {      /* Box endet: Namen freigeben     */
            pend_drop(q.box, 0, 0);
            ss_box_end(q.box);
            ml_box_end(q.box);
            box_reset(q.box);
            boxon[q.box] = 0;
            continue;
        }
        fw_rule();
        r = do_ncb(q.box);
        if (r != R_PEND) {              /* sonst bleibt er offen (pd[])   */
            q.ncb[NCB_RET] = (unsigned char)r;
            q.ncb[NCB_CPLT] = (unsigned char)r;
            nbq_done(&q);
        }
        local_pump();
    }
#endif
}
