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
 * Aufruf: NETBIOS [/WINS:a.b.c.d] [/Q]
 */
#include "fapi.h"
#include "util.h"
#include "net.h"

#define NBOXES      8                   /* = VDD_NTASK                    */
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
#define R_CANCEL    0x0B                /* Befehl abgebrochen (CANCEL)    */
#define R_DUPNAME   0x0D
#define R_TABFULL   0x0E
#define R_REJECT    0x12
#define R_BADNUM    0x13
#define R_NOFIND    0x14
#define R_BADNAME   0x15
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
static unsigned char nextnum[NBOXES], maxsess[NBOXES], boxon[NBOXES];

static unsigned char myip[4], wins[4], mac[6];
static unsigned h137, h138;

/* offene Befehle (RECEIVE DATAGRAM, ...): Auftrag bleibt beim Dienst,
   bis etwas ankommt oder CANCEL/RESET/DELETE NAME ihn beenden */
#define NPEND       24
static struct pend {
    unsigned char  used, box, cmd, num;
    unsigned short id;
    unsigned long  lin;                 /* NCB in der Box (CANCEL)        */
    unsigned char  ncb[NBQ_NCB];
} pd[NPEND];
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

static struct fapi_nbq q;               /* Auftrag (erster Thread)        */
static unsigned char sbuf[600];         /* Senden (erster Thread)         */
static unsigned char rbuf[600];         /* Empfangen                      */
static unsigned char rx_from[4];
static unsigned rx_port;
static unsigned char abuf[60 + 18 * 64];  /* ADAPTER STATUS / FIND NAME   */
static unsigned char tbuf[600];         /* Antworten auf Anfragen         */
static char args[128];

unsigned short ds_sel(void);
#pragma aux ds_sel = "mov ax,ds" __value [__ax];

static void say(const char *s)
{
    if (!quiet)
        DosWrite(STDOUT, s, slen(s));
}


static unsigned w16(const unsigned char *p) { return p[0] | ((unsigned)p[1] << 8); }
static unsigned b16(const unsigned char *p) { return ((unsigned)p[0] << 8) | p[1]; }
static void pb16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }

static int same16(const unsigned char *a, const unsigned char *b)
{
    unsigned k;
    for (k = 0; k < 16 && a[k] == b[k]; k++)
        ;
    return k == 16;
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

/* UDP 137 und 138: bis ms warten, Angekommenes bearbeiten */
static void net_poll(unsigned ms)
{
    static struct fapi_select sl;
    unsigned n;
    sl.n = 2;
    sl.timeout = ms;
    sl.e[0].h = h137;
    sl.e[1].h = h138;
    sl.e[0].want = sl.e[1].want = SEL_READ;
    sl.e[0].ready = sl.e[1].ready = 0;
    n = DosNet(NET_SELECT, &sl, sizeof(sl));
    if (FAPI_FAILED(n) || !n)
        return;
    if ((sl.e[0].ready & SEL_READ) && (n = rx_one(h137)) != 0)
        rx_packet(n, rx_from, rx_port);
    if ((sl.e[1].ready & SEL_READ) && (n = rx_one(h138)) != 0)
        dg_packet(n, rx_from);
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
        dq.lin = ((unsigned long)w16(p->ncb + NCB_BUF + 2) << 4) + w16(p->ncb + NCB_BUF);
        dq.off = (unsigned)data;
        dq.len = n;
        dq.dir = 1;
        fapi_call(FAPI_NBQ, NBQ_XFER, (unsigned)&dq, (unsigned)ds_sel());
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
    fapi_call(FAPI_NBQ, NBQ_DONE, (unsigned)&dq, 0);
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
    for (k = 0; k < NBQ_NCB; k++)
        pd[i].ncb[k] = q.ncb[k];
    return R_PEND;
}

/* Datagramm an die Boxen dieses Rechners verteilen: Rundruf an alle
   offenen RECEIVE BROADCAST DATAGRAM, sonst je Box, die den Zielnamen
   hat, ein RECEIVE DATAGRAM fuer seine Nummer oder FFh */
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
    for (b = 0; b < NBOXES; b++) {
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
    if (len) {
        q.lin = ((unsigned long)w16(q.ncb + NCB_BUF + 2) << 4) + w16(q.ncb + NCB_BUF);
        q.off = (unsigned)dbuf;
        q.len = len;
        q.dir = 0;
        if (fapi_call(FAPI_NBQ, NBQ_XFER, (unsigned)&q, (unsigned)ds_sel()))
            return R_NETCOND;
    }
    dg_local(bc, e->n, dst, dbuf, len);
    l = bc ? 0 : nm_find(-1, dst);
    if (l && !l->group)
        return R_OK;                    /* eindeutig hier: nicht ins Netz */
    t = bc ? 0x12 : 0x11;               /* Gruppe/unbekannt: Rundruf      */
    if (!bc && !l && resolve(dst, ip, &grp) && !grp)
        t = 0x10;                       /* eindeutig, Adresse bekannt     */
    else
        for (i = 0; i < 4; i++)
            ip[i] = bcast[i];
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
    unsigned long lin = ((unsigned long)w16(q.ncb + NCB_BUF + 2) << 4) + w16(q.ncb + NCB_BUF);
    unsigned i;
    for (i = 0; i < NPEND; i++)
        if (pd[i].used && pd[i].box == (unsigned char)b && pd[i].lin == lin) {
            pend_done(&pd[i], 0, 0, 0, R_CANCEL);
            return R_OK;
        }
    return R_CANCELD;                   /* schon fertig / unbekannt       */
}

/* ---- Befehle der Boxen ------------------------------------------------- */
static unsigned put_box(unsigned len)   /* abuf -> Puffer des NCB         */
{
    unsigned max = w16(q.ncb + NCB_LEN), n = len;
    if (n > max)
        n = max;
    if (n) {
        q.lin = ((unsigned long)w16(q.ncb + NCB_BUF + 2) << 4) + w16(q.ncb + NCB_BUF);
        q.off = (unsigned)abuf;
        q.len = n;
        q.dir = 1;
        fapi_call(FAPI_NBQ, NBQ_XFER, (unsigned)&q, (unsigned)ds_sel());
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

static unsigned do_ncb(unsigned b)
{
    unsigned char *n = q.ncb;
    unsigned cmd = n[NCB_CMD] & 0x7F, k;
    unsigned char ip[4];
    struct nm *e;
    if (cmd == 0x7F)
        return R_BADCMD;
    if (n[NCB_LANA] != 0)
        return R_BADLANA;
    if (!boxon[b])
        box_reset(b);
    switch (cmd) {
    case 0x32:                          /* RESET                          */
        pend_drop(b, 0, R_CANCEL);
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
    case 0x34:                          /* SESSION STATUS (N2d)           */
        if (n[NCB_NAME] == '*')
            e = 0;
        else if (!(e = nm_find(b, n + NCB_NAME)))
            return R_BADNAME;
        if (w16(n + NCB_LEN) < 4)
            return R_INCOMPL;
        abuf[0] = e ? e->num : 0;
        abuf[1] = abuf[2] = abuf[3] = 0;
        return put_box(4);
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
    case 0x10:                          /* CALL: Sitzungen erst mit N2d   */
        return resolve(n + NCB_CALL, ip, &k) ? R_REJECT : R_NOFIND;
    case 0x12: case 0x14: case 0x15: case 0x17: case 0x71: case 0x72:
        return R_BADLSN;
    case 0x11: case 0x16:               /* LISTEN, RECEIVE ANY (N2d)      */
        return R_NETCOND;
    }
    return R_BADCMD;
}

/* ---- Empfang: UDP 137 -------------------------------------------------- */
/* Knotenstatus wie Windows: alle angemeldeten Namen + Adapteradresse */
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
    for (i = 0; i < NNM && c < 30; i++) {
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
    unsigned i, n;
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
            return;                     /* schon da (auch eigene Regel)  */
    }
    for (i = 0; i < sizeof(fc.r); i++)
        ((unsigned char *)&fc.r)[i] = 0;
    scopy(fc.r.prog, "NETBIOS.EXE", sizeof(fc.r.prog));
    fc.r.proto = FWP_UDP;
    fc.r.lo = 137;
    fc.r.hi = 138;
    fc.r.flags = FWR_LOCAL;
    fc.op = FW_ADD;
    DosNet(NET_FWCTL, &fc, sizeof(fc));
}

void main(void)
{
    static struct fapi_socket so;
    static struct fapi_sockio io;
    unsigned char hn[16], ip[16];
    char *a, w[40];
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
        } else {
            say("NETBIOS [/WINS:a.b.c.d] [/Q]  - NetBIOS der DOS-Boxen ueber TCP/IP\r\n"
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

    r = fapi_call(FAPI_NBQ, NBQ_REG, (unsigned)&q, 0);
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
    for (k = 0; k < 12; k++)
        ip[k] = (unsigned char)(k < 10 ? 0 : 0xFF);
    for (k = 0; k < 4; k++)
        ip[12 + k] = myip[k];
    net_ntop(ip, w);
    say("NETBIOS: Dienst laeuft auf ");
    say(w);
    say(nm[0].used ? ", Rechnername angemeldet.\r\n" : ", Rechnername nicht angemeldet.\r\n");

    tfw = (unsigned)DosQTicks();
    for (;;) {
        q.timeout = 0;
        r = fapi_call(FAPI_NBQ, NBQ_GET, (unsigned)&q, 0);
        if (FAPI_FAILED(r)) {
            net_poll(20);
            if ((unsigned)DosQTicks() - tfw >= 1000) {
                fw_rule();              /* FIREWALL /LOAD (AUTOEXEC.CMD)  */
                tfw = (unsigned)DosQTicks();    /* setzt Regeln zurueck */
            }
            continue;
        }
        if (q.box >= NBOXES)
            continue;
        if (q.flags & NBQF_GONE) {      /* Box endet: Namen freigeben     */
            pend_drop(q.box, 0, 0);
            box_reset(q.box);
            boxon[q.box] = 0;
            continue;
        }
        fw_rule();
        r = do_ncb(q.box);
        if (r == R_PEND)
            continue;                   /* bleibt offen (pd[])            */
        q.ncb[NCB_RET] = (unsigned char)r;
        q.ncb[NCB_CPLT] = (unsigned char)r;
        fapi_call(FAPI_NBQ, NBQ_DONE, (unsigned)&q, 0);
    }
}
