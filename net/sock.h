/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TCPIP.SYS, Stufe 2a: Sockets (Puffer, UDP), Namensaufloesung (DNS),
 * Firewall-Grundregeln. Wird von tcpip.c eingebunden (gemeinsame Daten).
 *
 * Adressen sind innen 16 Byte (IPv4 als ::ffff:a.b.c.d). Jeder Socket hat
 * einen Empfangsring von 4 KB aus einem Kernelsegment (16 Bloecke).
 * Ein Datagramm im Ring: Laenge (2), Absender (16), Port (2), Daten;
 * passt es nicht mehr ans Ende, steht dort FFFFh und es geht vorn weiter.
 *
 * Firewall (docs/NETZWERK.md, ab Werk an): eingehende Datagramme nur fuer
 * verbundene Sockets von ihrer Gegenseite oder von Adressen, an die der
 * Socket in den letzten 2 Minuten gesendet hat. Geschlossene Ports
 * schweigen (keine ICMP-Antwort). Regeln je Programm folgen mit TCP.
 */

static void __far *uptr(unsigned sel, unsigned off, unsigned n);
static const char __far *ip_parse(const char __far *a, unsigned char __far *ip);

/* ---- Pufferbloecke ---------------------------------------------------- */
#define NBLK    16
#define BLK     4096u
#define TX_LOW  1024u                   /* so viel Platz meldet SEL_WRITE  */
static unsigned psel;
static unsigned blk_used;
#define BP(k)   ((unsigned char __far *)MK_FP(psel, (unsigned)(k) * BLK))

static int blk_get(void)
{
    int k;
    for (k = 0; k < NBLK; k++)
        if (!(blk_used & (1u << k))) {
            blk_used |= 1u << k;
            return k;
        }
    return -1;
}

static void blk_put(int k)
{
    if (k >= 0)
        blk_used &= ~(1u << k);
}

/* Grosse Puffer (6.10): Mit 4 KB Fenster kommt je Laufzeit im Netz hoechstens
   4 KB an - im WLAN (2-5 ms) um 1 MB/s, gleich wie schnell die Leitung ist.
   Eine Verbindung, ueber die laenger Daten laufen, bekommt deshalb ein eigenes
   64-KB-Segment: 48 KB Empfang, 16 KB Senden. Die Segmente werden bei Bedarf
   geholt und weiterverwendet (DH_KSEG kennt kein Zurueck), nur bei genug
   freiem Speicher; ohne bleibt es bei den Bloecken aus dem Pool. */
#define NBIG    6
#define BIG_RX  0xC000u
#define BIG_TX  0x4000u
#define BIG_AT  32768u                  /* erst nach so vielen Byte        */
#define BIG_KB  4096UL                  /* so viel muss verfuegbar sein    */
static unsigned big_sel[NBIG];
static unsigned char big_own[NBIG];     /* Socket + 1, 0 = frei            */

static unsigned long kb_avail(void)     /* verfuegbarer Speicher in KB     */
{
    static unsigned long v[3];
    v[2] = 0;
    return devhlp(DH_PAGES, (unsigned)v, 2, 0) ? 0 : v[2];
}

static void big_put(int i)              /* Socket i braucht es nicht mehr  */
{
    int k;
    for (k = 0; k < NBIG; k++)
        if (big_own[k] == i + 1)
            big_own[k] = 0;
}

/* Segment des Sockets i, notfalls neu -> Selektor, 0 = keins. Nur aus einem
   Aufruf des Programms (der Kernel raeumt dafuer vielleicht Speicher) */
static unsigned big_get(int i)
{
    int k, f = -1;
    for (k = NBIG - 1; k >= 0; k--) {
        if (big_own[k] == i + 1)
            return big_sel[k];
        if (!big_own[k] && (f < 0 || big_sel[k]))
            f = k;                      /* lieber ein schon geholtes       */
    }
    if (f < 0)
        return 0;
    big_own[f] = (unsigned char)(i + 1);
    if (!big_sel[f] && (kb_avail() < BIG_KB || !(big_sel[f] = devhlp(DH_KSEG, 0, 0, 0)))) {
        big_own[f] = 0;
        return 0;
    }
    return big_sel[f];
}

/* Fenster ueber 64 KB (RFC 7323, 6.10): 48 KB je Laufzeit sind bei 2 ms 24
   MB/s, im WLAN oft weniger. Laeuft noch mehr durch eine Verbindung und ist
   reichlich Speicher da, wird ihr Empfangsring hu_n Segmente gross (4, mit
   sehr viel Speicher HU_N: im WLAN sind 10 bis 20 ms Laufzeit ueblich)
   und ihr Sendering HU_TX (HU_M Segmente, sonst 2). Nur, wenn die
   Gegenseite die Skalierung kennt.                                        */
#define NHUGE   4
#define HU_N    16
#define HU_C(r) ((r) > 1 ? 4 : hu_n)    /* die weiteren kleiner: NKSEG     */
#define HU_RX(r) ((unsigned long)HU_C(r) << 16)
#define HU_M    8
#define HU_TX(r) (HU_C(r) == HU_N ? 0x80000UL : 0x20000UL)
#define HU_AT   0x40000UL               /* erst nach so vielen Byte        */
#define HU_KB   16384UL                 /* so viel muss verfuegbar sein    */
#define HU2_KB  65536UL                 /* fuer HU_N Segmente und NSEG     */
static unsigned hu_n = 4;
#define RWS     5                       /* unser Massstab: 32 Byte         */
static unsigned hu_sel[NHUGE][HU_N + HU_M];     /* hinten: Senden          */
static unsigned char hu_own[NHUGE];     /* Socket + 1, 0 = frei            */
static unsigned char ws_on, rx_more;    /* rx_more: naechster Rahmen da    */

static void hu_put(int i)
{
    int k;
    for (k = 0; k < NHUGE; k++)
        if (hu_own[k] == i + 1)
            hu_own[k] = 0;
}

/* grosse Ringe fuer Socket i -> Nummer + 1, 0 = keine (wie big_get) */
static unsigned char hu_get(int i)
{
    int k, n;
    for (k = 0; k < NHUGE; k++)
        if (hu_own[k] == i + 1)
            return (unsigned char)(k + 1);
    for (k = 0; k < NHUGE && hu_own[k]; k++)
        ;
    if (k == NHUGE)
        return 0;
    hu_own[k] = (unsigned char)(i + 1);
    for (n = 0; n < HU_N + HU_M; n++)
        if ((n < HU_C(k + 1) || n >= HU_N && n < HU_N + (HU_C(k + 1) >> 1)) && !hu_sel[k][n] && (kb_avail() < HU_KB ||
                              !(hu_sel[k][n] = devhlp(DH_KSEG, 0, 0, 0)))) {
            hu_own[k] = 0;
            return 0;
        }
    return (unsigned char)(k + 1);
}

/* ---- Sockets ---------------------------------------------------------- */
#define NSOCK   16
#define NOO     4                       /* so viele Stuecke hinter Luecken */
#define SF_BOUND    0x01                /* ausdruecklich gebunden          */
#define SF_CONN     0x02                /* Gegenseite fest (connect)       */
#define SF_NB       0x04                /* nicht blockierend               */
#define SF_BCAST    0x08                /* Rundruf erlaubt                 */
#define SF_V6ONLY   0x10
#define SF_NORD     0x20                /* shutdown lesen                  */
#define SF_NOWR     0x40                /* shutdown schreiben              */
#define NPEER   4

static struct sock {
    unsigned char  used, type, fam, flags;
    signed char    task;
    signed char    rb;                  /* Empfangsblock                   */
    unsigned       lport, rport;
    unsigned char  laddr[16], raddr[16];
    unsigned long  rh, rt, ru;          /* Ring: Kopf, Ende, belegt        */
    unsigned       rto;                 /* Vorgabefrist (ms, 0 = ewig)     */
    struct {
        unsigned char a[16];
        unsigned      port;
        unsigned long t;
    } peer[NPEER];                      /* Firewall: wem gesendet wurde    */
    unsigned char  pn;
    char           prog[13];            /* Programm (Firewall, NETSTAT)    */
    /* TCP (tcp.h) */
    unsigned char  st;                  /* TS_*                            */
    signed char    tb;                  /* Sendeblock                      */
    signed char    parent;              /* Listener, bis accept            */
    unsigned char  backlog;
    unsigned char  err;                 /* 1 Reset, 2 Frist                */
    unsigned char  rxfin;               /* FIN der Gegenseite gelesen      */
    unsigned char  ackp;                /* ACK faellig: 1 verzoegert, 2
                                           sofort, 3 am Ende des Schubs    */
    unsigned char  ackd;                /* fuer 3: Segmente seit dem ACK   */
    unsigned char  hu, hut;             /* Empfang, Senden in hu_sel[n - 1] */
    unsigned char  rws, sws;            /* Massstab: wir, Gegenseite       */
    unsigned char  retries, dupacks;
    unsigned char  finq, finsent, orphan, rtt_on;
    unsigned char  more;                /* tcp_send hat noch mehr Daten    */
    unsigned long  iss, snd_una, snd_nxt, snd_max, rcv_nxt, tx_seq, rtt_seq;
    unsigned long  snd_sml;             /* Ende des letzten kurzen Segments */
    unsigned long  snd_wnd;             /* Fenster der Gegenseite, Byte    */
    unsigned       snd_rw;              /* dasselbe, wie gemeldet          */
    unsigned       mss;
    unsigned long  cwnd, ssthresh, ca_cnt;
    unsigned long  ts, tq;              /* Sendering: Anfang, Menge        */
    unsigned       trto, srtt, rttv;    /* Takte (srtt * 8, rttv * 4)      */
    unsigned       rtt_t;
    unsigned long  tmr, ack_t, tw;      /* Wiederholung, ACK, Zeitgrenze   */
    unsigned char __far *rp, __far *tp; /* Ringe (Block oder BIG_*)        */
    unsigned long  rsz, tsz;            /* ihre Groesse                    */
    unsigned long  rcnt, tcnt;          /* Byte bis zum groesseren Ring    */
    unsigned long  wmax;                /* Fenster, das ohne Verlust geht  */
    unsigned long  adv;                 /* rechter Rand, zuletzt gemeldet  */
    struct oo {                         /* Stuecke hinter Luecken, das     */
        unsigned long s[NOO], e[NOO];   /* juengste zuerst                 */
        unsigned char n;
    } oo, so;                           /* bei uns, bei der Gegenseite     */
    unsigned char  sack, fr;            /* sie versteht SACK; Nachsenden   */
    unsigned long  rec, res;            /* laeuft bis rec, Luecken bis res
                                           sind schon noch einmal gesendet */
    unsigned long  irs, rexm;           /* erste Nummer der Gegenseite, wiederholte Segmente */
} sk[NSOCK];
#define SEV(i)  (0x200 + (i))           /* Weckereignis je Socket          */
#define SEL_EV  0x2FF                   /* Weckereignis fuer NET_SELECT    */
static unsigned char sel_n;             /* Tasks, die in SELECT warten     */

static void wake(int i)                 /* Socket i hat sich geaendert     */
{
    proc_run(SEV(i));
    if (sel_n)
        proc_run(SEL_EV);
}

static unsigned eph;                    /* naechster freie Absenderport    */

static unsigned swap16(unsigned v)
{
    return v << 8 | v >> 8;
}

static int port_used(unsigned char type, unsigned p)
{
    int i;
    for (i = 0; i < NSOCK; i++)
        if (sk[i].used && sk[i].type == type && sk[i].lport == p)
            return 1;
    return 0;
}

/* bind: eine Verbindung ohne Programm, die nur noch abgebaut wird, haelt
   den Port nicht fest (Dienst neu gestartet) */
static int port_taken(unsigned char type, unsigned p)
{
    int i;
    for (i = 0; i < NSOCK; i++)
        if (sk[i].used && sk[i].type == type && sk[i].lport == p && !sk[i].orphan)
            return 1;
    return 0;
}

static unsigned port_new(unsigned char type)
{
    unsigned k, p;
    eph = 49152 + ((unsigned)rnd32() & 0x3FFF); /* RFC 6056: zufaellig */
    for (k = 0; k < 16384; k++) {
        p = eph++;
        if (eph < 49152)
            eph = 49152;
        if (!port_used(type, p))
            return p;
    }
    return 0;
}

/* sockaddr des Programms -> Adresse (16) + Port */
static int sa_get(const struct fapi_sockaddr __far *a, unsigned char __far *ad, unsigned __far *port)
{
    if (a->family == AF_INET)
        map4(ad, a->a4);
    else if (a->family == AF_INET6)
        cpy(ad, a->a6, 16);
    else
        return -1;
    *port = swap16(a->port);
    return 0;
}

static void sa_put(struct fapi_sockaddr __far *a, int fam, const unsigned char __far *ad,
                   unsigned port)
{
    zero(a, sizeof(*a));
    if (fam == AF_INET6) {
        a->len = 28;
        a->family = AF_INET6;
        cpy(a->a6, ad, 16);
    } else {
        a->len = 16;
        a->family = AF_INET;
        cpy(a->a4, ad + 12, 4);
    }
    a->port = swap16(port);
}

static void peer_note(struct sock *s, const unsigned char __far *a16, unsigned port)
{
    int k, o = 0;
    for (k = 0; k < NPEER; k++) {
        if (eq(s->peer[k].a, a16, 16) && s->peer[k].port == port) {
            s->peer[k].t = secs;
            return;
        }
        if (s->peer[k].t < s->peer[o].t)
            o = k;
    }
    cpy(s->peer[o].a, a16, 16);
    s->peer[o].port = port;
    s->peer[o].t = secs ? secs : 1;
}

static int peer_ok(struct sock *s, const unsigned char __far *a16, unsigned port)
{
    int k;
    for (k = 0; k < NPEER; k++)
        if (s->peer[k].t && secs - s->peer[k].t < 120 &&
            eq(s->peer[k].a, a16, 16) && s->peer[k].port == port)
            return 1;
    return 0;
}

/* UDP senden an d (16 Byte, beide Familien), Absenderport sport */
static int udp_tx(const unsigned char __far *d, unsigned sport, unsigned dport,
                  const void __far *data, unsigned len)
{
    unsigned char src[16], *h;
    unsigned cs;
    int i;
    if (len > (is_v4(d) ? 1472 : 1452))
        return -1;
    if ((i = route_any(d, src)) < 0) {
        CNT((is_v4(d) ? NST_IP : NST_IP6) + NST_NOROUTE);
        return -1;
    }
    CNT(NST_UDPOUT);
    h = txb + L4OFF(d);
    cpy(h + 8, data, len);
    P16(h, sport);
    P16(h + 2, dport);
    P16(h + 4, 8 + len);
    P16(h + 6, 0);
    cs = l4sum(src, d, 17, h, 8 + len);
    P16(h + 6, cs ? cs : 0xFFFF);
    return ip_send(i, src, d, 17, 8 + len, 64) < 0 ? -1 : 0;
}

/* passt Paket der Familie von rx_s zum Socket? (AF_INET nur IPv4,
   AF_INET6 beide ausser mit IPV6_V6ONLY) */
static int fam_ok(struct sock *s, const unsigned char __far *a)
{
    if (is_v4(a))
        return s->fam == AF_INET || !(s->flags & SF_V6ONLY);
    return s->fam == AF_INET6;
}

/* An 127.x gebunden: nur vom eigenen Rechner erreichbar (rx_d) */
static int lo_ok(struct sock *s)
{
    return !is_v4(s->laddr) || s->laddr[12] != 127 || rx_d[12] == 127;
}

/* Datagramm in den Ring des Sockets */
static int ring_put(struct sock *s, const unsigned char __far *src16, unsigned sport,
                    const unsigned char __far *data, unsigned n)
{
    unsigned char __far *b = BP(s->rb);
    unsigned r = (20 + n + 1) & ~1u;
    if (s->ru + r > BLK)
        return -1;
    if (s->rh + r > BLK) {              /* ans Ende passt es nicht        */
        if (s->ru + (BLK - s->rh) + r > BLK)
            return -1;
        *(unsigned __far *)(b + (unsigned)s->rh) = 0xFFFF;
        s->ru += BLK - s->rh;
        s->rh = 0;
    }
    b += (unsigned)s->rh;
    *(unsigned __far *)b = n;
    cpy(b + 2, src16, 16);
    *(unsigned __far *)(b + 18) = sport;
    cpy(b + 20, data, n);
    s->rh += r;
    if (s->rh == BLK)
        s->rh = 0;
    s->ru += r;
    return 0;
}

/* naechstes Datagramm -> Stelle im Block, -1 = keins */
static int ring_peek(struct sock *s)
{
    if (!s->ru)
        return -1;
    if (*(unsigned __far *)(BP(s->rb) + (unsigned)s->rt) == 0xFFFF) {
        s->ru -= BLK - s->rt;
        s->rt = 0;
        if (!s->ru)
            return -1;
    }
    return (int)s->rt;
}

static void ring_drop(struct sock *s)
{
    unsigned n = *(unsigned __far *)(BP(s->rb) + (unsigned)s->rt);
    unsigned r = (20 + n + 1) & ~1u;
    s->rt += r;
    if (s->rt >= BLK)
        s->rt = 0;
    s->ru -= r;
    if (!s->ru)
        s->rh = s->rt = 0;
}

/* ---- DNS-Aufloeser ---------------------------------------------------- */
#define DNS_EV  0x300
static unsigned char dns_r[512];
static unsigned dns_rlen, dns_id, dns_lport;
static unsigned char dns_cur[16];      /* gefragter Server               */
static volatile unsigned char dns_done, dns_busy;
static unsigned dns_t;                  /* Takt: letztes Lebenszeichen der Anfrage */

/* laeuft eine Anfrage? Wer mitten darin beendet wurde (Strg+C), meldet sich
   nicht mehr - nach 5 s gilt die Sperre nicht laenger */
static int dns_lock(void)
{
    if (dns_busy && (unsigned)(ticks() - dns_t) > 500)
        dns_busy = 0;
    return dns_busy;
}
static struct {
    char           n[64];
    unsigned char  a[4][16];
    unsigned char  cnt, fam;
    unsigned long  exp;
} dcache[8];
static unsigned char dc_next;

/* UDP-Datagramm u (sl Byte bis Paketende), Adressen in rx_s/rx_d */
static void udp_in(int i, fp u, unsigned sl)
{
    unsigned ul = G16(u + 4), sp = G16(u), dp = G16(u + 2), k;
    unsigned char src[16];
    struct sock *s;
    if (ul < 8 || ul > sl ||
        ((G16(u + 6) || !is_v4(rx_s)) && l4sum(rx_s, rx_d, 17, u, ul))) {
        CNT(NST_UDPINERR);              /* Pruefsumme falsch (bei IPv6 Pflicht) */
        return;
    }
    CNT(NST_UDPIN);
    if (dp == 68 && sp == 67 && is_v4(rx_s)) {
        dhcp_in(i, u + 8, ul - 8);
        return;
    }
    if (dns_busy && dp == dns_lport && sp == 53 && !dns_done && eq(rx_s, dns_cur, 16)) {
        if (ul - 8 >= 12 && G16(u + 8) == dns_id) {
            dns_rlen = ul - 8 > sizeof(dns_r) ? sizeof(dns_r) : ul - 8;
            cpy(dns_r, u + 8, dns_rlen);
            dns_done = 1;
            proc_run(DNS_EV);
        }
        return;
    }
    cpy(src, rx_s, 16);
    for (k = 0; k < NSOCK; k++) {
        s = &sk[k];
        if (!s->used || s->type != SOCK_DGRAM || s->lport != dp || (s->flags & SF_NORD) ||
            !fam_ok(s, src) || !lo_ok(s))
            continue;
        if (s->flags & SF_CONN) {
            if (s->rport != sp || !eq(s->raddr, src, 16))
                continue;
        } else if (fw_on && !peer_ok(s, src, sp) &&
                   !fw_allow(s->prog, FWP_UDP, dp, src, sp, i))
            return;                     /* niemand hat gefragt, keine Regel */
        if (ring_put(s, src, sp, u + 8, ul - 8) == 0)
            wake(k);
        else
            CNT(NST_UDPFULL);
        return;
    }
    CNT(NST_UDPNOPORT);
    fw_drop++;                          /* kein Socket: schweigen          */
}

static unsigned dns_build(const char __far *name, unsigned char __far *q, unsigned qt)
{
    unsigned n = 12, l, k;
    zero(q, 12);
    P16(q, dns_id);
    P16(q + 2, 0x0100);                 /* Rekursion erwuenscht            */
    P16(q + 4, 1);
    while (*name) {
        for (l = 0; name[l] && name[l] != '.'; l++)
            ;
        if (l == 0 || l > 63 || n + l + 6 > 300)
            return 0;
        q[n++] = (unsigned char)l;
        for (k = 0; k < l; k++)
            q[n++] = (unsigned char)name[k];
        name += l;
        if (*name == '.')
            name++;
    }
    q[n++] = 0;
    P16(q + n, qt);                     /* A (1) oder AAAA (28)            */
    P16(q + n + 2, 1);                  /* IN                              */
    return n + 4;
}

static unsigned dns_skip(unsigned p)    /* Name ueberspringen              */
{
    while (p < dns_rlen) {
        unsigned c = dns_r[p];
        if (!c)
            return p + 1;
        if ((c & 0xC0) == 0xC0)
            return p + 2;
        p += c + 1;
    }
    return dns_rlen;
}

/* eine Anfrage (qt = 1 A, 28 AAAA, 33 SRV) -> 1 Antwort in dns_r,
   0 = Name unbekannt, -1 = keine Antwort/kein Server. Server: die IPv4-
   Server der Karte, dann der aus dem RA (RDNSS). */
static int dns_query(const char __far *name, unsigned qt)
{
    static unsigned char q[300];        /* Stapel ist knapp; dns_busy     */
    static unsigned char srv[3][16];
    unsigned ql, try, w, k, t0, ns = 0;
    int i;

    for (i = 0; i < NNETIF; i++)
        if (nif[i].up) {
            for (k = 0; k < 2 && ns < 3; k++)
                if (!is_zero4(nif[i].dns[k]))
                    map4(srv[ns++], nif[i].dns[k]);
            if (!is_zero16(nif[i].dns6) && nif[i].llst == 2 && ns < 3)
                cpy(srv[ns++], nif[i].dns6, 16);
        }
    if (!ns)
        return -1;
    for (try = 0; try < 4; try++) {
        dns_lport = port_new(SOCK_DGRAM);       /* Port und Kennung je   */
        dns_id = (unsigned)rnd32();             /* Anfrage zufaellig     */
        cpy(dns_cur, srv[try % ns], 16);
        if (!(ql = dns_build(name, q, qt)))
            return 0;
        dns_done = 0;
        if (udp_tx(srv[try % ns], dns_lport, 53, q, ql) < 0)
            continue;
        dns_t = ticks();
        t0 = dns_t;
        while (!dns_done && (w = ticks() - t0) < 200) {
            cli();
            if (!dns_done)
                proc_block(DNS_EV, 200 - w);
            else
                sti();
        }
        if (!dns_done)
            continue;
        if (!(dns_r[2] & 0x80))
            continue;
        if ((dns_r[3] & 15) == 3)
            return 0;                   /* NXDOMAIN                        */
        if (dns_r[3] & 15)
            continue;
        return 1;
    }
    return -1;
}

/* Gueltigkeit des Satzes ab dns_r[p]: es zaehlt die kuerzeste */
static void ttl_min(unsigned long __far *ttl, unsigned p)
{
    unsigned long t = (unsigned long)G16(dns_r + p + 4) << 16 | G16(dns_r + p + 6);
    if (t < *ttl)
        *ttl = t;
}

/* A/AAAA; -> Zahl der Adressen (in out, je 16 Byte, hoechstens max),
   0 = Name unbekannt, -1 = keine Antwort/kein Server */
static int dns_ask(const char __far *name, unsigned qt, unsigned char __far *out, int max,
                   unsigned long __far *ttl)
{
    unsigned an, p, k, rl;
    int cnt;
    if ((cnt = dns_query(name, qt)) <= 0)
        return cnt;
    an = G16(dns_r + 6);
    p = dns_skip(12) + 4;               /* Frage ueberspringen             */
    cnt = 0;
    for (k = 0; k < an && p + 10 <= dns_rlen; k++) {
        p = dns_skip(p);
        if (p + 10 > dns_rlen)
            break;
        rl = G16(dns_r + p + 8);
        if (rl > dns_rlen)
            break;
        if (G16(dns_r + p) == qt && G16(dns_r + p + 2) == 1 &&
            rl == (qt == 1 ? 4 : 16) && p + 10 + rl <= dns_rlen && cnt < max) {
            if (qt == 1)
                map4(out + 16 * cnt, dns_r + p + 10);
            else
                cpy(out + 16 * cnt, dns_r + p + 10, 16);
            cnt++;
            ttl_min(ttl, p);
        }
        p += 10 + rl;
    }
    return cnt;
}

/* Name ab dns_r[p] (mit Verweisen) als "a.b.c" -> 0 = ok */
static int dns_name(unsigned p, char *o, unsigned max)
{
    unsigned n = 0, l, hops = 0, k;
    while (p < dns_rlen) {
        l = dns_r[p];
        if ((l & 0xC0) == 0xC0) {
            if (p + 1 >= dns_rlen || ++hops > 16)
                return -1;
            p = (l & 0x3F) << 8 | dns_r[p + 1];
            continue;
        }
        if (!l) {
            o[n ? n - 1 : 0] = 0;
            return n ? 0 : -1;
        }
        if (p + 1 + l > dns_rlen || n + l + 1 >= max)
            return -1;
        for (k = 0; k < l; k++)
            o[n++] = (char)dns_r[p + 1 + k];
        o[n++] = '.';
        p += l + 1;
    }
    return -1;
}

/* SRV (RFC 2782): Ziele nach Prioritaet (kleinste zuerst), je Ziel die
   A-, sonst AAAA-Adressen -> Zahl der Adressen wie dns_ask */
static int dns_srv(const char __far *name, unsigned char __far *out, int max,
                   unsigned long __far *ttl)
{
    static char tg[4][64];
    static unsigned pr[4];
    unsigned an, p, k, rl, nt = 0, j, b;
    int cnt, r;
    if ((r = dns_query(name, 33)) <= 0)
        return r;
    an = G16(dns_r + 6);
    p = dns_skip(12) + 4;
    for (k = 0; k < an && p + 10 <= dns_rlen && nt < 4; k++) {
        p = dns_skip(p);
        if (p + 10 > dns_rlen)
            break;
        rl = G16(dns_r + p + 8);
        if (rl > dns_rlen || p + 10 + rl > dns_rlen)
            break;
        if (G16(dns_r + p) == 33 && G16(dns_r + p + 2) == 1 && rl > 6 &&
            dns_name(p + 16, tg[nt], sizeof(tg[0])) == 0 && tg[nt][0]) {
            pr[nt] = G16(dns_r + p + 10);
            ttl_min(ttl, p);
            nt++;
        }
        p += 10 + rl;
    }
    cnt = 0;
    while (nt && cnt < max) {           /* kleinste Prioritaet zuerst      */
        for (b = 0, j = 1; j < nt; j++)
            if (pr[j] < pr[b])
                b = j;
        r = dns_ask(tg[b], 1, out + 16 * cnt, 1, ttl);
        if (r <= 0)
            r = dns_ask(tg[b], 28, out + 16 * cnt, 1, ttl);
        if (r > 0)
            cnt++;
        nt--;
        cpy(tg[b], tg[nt], sizeof(tg[0]));
        pr[b] = pr[nt];
    }
    return cnt;
}

static int name_eq(const char __far *a, const char __far *b)
{
    for (; *a && *b; a++, b++)
        if ((*a | 32) != (*b | 32))
            return 0;
    return !*a && !*b;
}

static unsigned net_resolve(struct net_call __far *c)
{
    struct fapi_resolve __far *u = uptr(c->usel, c->p, sizeof(struct fapi_resolve));
    unsigned char ip[4];
    static unsigned char out[64];       /* unter dns_busy                  */
    static char full[128];
    unsigned long ttl;
    const char __far *e;
    unsigned k, l, w, want6;
    int n, j, got = 0;                  /* got: ein Server hat geantwortet */

    if (!u || c->n < sizeof(struct fapi_resolve))
        return FAPI_ERROR;
    u->name[sizeof(u->name) - 1] = 0;
    u->count = 0;
    if ((e = ip_parse(u->name, ip)) != 0 && !*e) {     /* schon eine Adresse */
        map4(u->addr[0], ip);
        u->count = 1;
        u->ttl = 0;
        return 0;
    }
    for (k = 0; k < 8; k++)             /* Cache                           */
        if (dcache[k].cnt && dcache[k].fam == u->family && secs < dcache[k].exp &&
            name_eq(dcache[k].n, u->name)) {
            for (j = 0; j < dcache[k].cnt; j++)
                cpy(u->addr[j], dcache[k].a[j], 16);
            u->count = dcache[k].cnt;
            u->ttl = dcache[k].exp - secs;
            return 0;
        }
    for (w = 0; dns_lock() && w < 500; w++) {  /* eine Anfrage zur Zeit      */
        cli();
        if (dns_busy)
            proc_block(DNS_EV + 1, 2);
        else
            sti();
    }
    if (dns_busy)
        return FAPI_ERR_TIMEOUT;
    dns_busy = 1;
    dns_t = ticks();
    ttl = 86400UL;                      /* laenger merkt der Cache nichts */
    for (l = 0; u->name[l]; l++)
        ;
    /* ohne Punkt: erst mit dem Suffix aus DHCP */
    full[0] = 0;
    for (k = 0; k < l && u->name[k] != '.'; k++)
        ;
    if (k == l && l < sizeof(full) - 1) {
        int i;
        for (i = 0; i < NNETIF && !(nif[i].up && nif[i].domain[0]); i++)
            ;
        if (i < NNETIF) {
            cpy(full, u->name, l);
            full[l] = '.';
            for (k = 0; nif[i].domain[k] && l + 1 + k < sizeof(full) - 1; k++)
                full[l + 1 + k] = nif[i].domain[k];
            full[l + 1 + k] = 0;
        }
    }
    if (u->family == NET_FAM_SRV) {     /* _dienst._proto.domaene      */
        n = dns_srv(u->name, out, 4, &ttl);
        got = n >= 0;
        if (n < 0)
            n = 0;
        goto fertig;
    }
    /* Familie 0: AAAA zuerst, wenn es eine globale IPv6-Adresse gibt
       (RFC 6724 vereinfacht; eine ULA fd00:: zaehlt nicht - mit ihr kommt
       man nicht ins Internet), dann A; sonst nur A */
    for (k = 0; k < NNETIF && (nif[k].gast != 2 || IS_ULA(nif[k].ga)); k++)
        ;
    want6 = u->family == AF_INET6 || (u->family == 0 && k < NNETIF);
    n = 0;
    for (j = want6 ? 0 : 1; j < (u->family == AF_INET6 ? 1 : 2) && n < 4; j++) {
        int r = -1;
        if (full[0])
            r = dns_ask(full, j ? 1 : 28, out + 16 * n, 4 - n, &ttl);
        if (r <= 0)
            r = dns_ask(u->name, j ? 1 : 28, out + 16 * n, 4 - n, &ttl);
        if (r > 0)
            n += r;
        if (r >= 0)
            got = 1;
    }
fertig:
    dns_busy = 0;
    proc_run(DNS_EV + 1);
    if (!n)
        return got ? FAPI_ERROR : FAPI_ERR_TIMEOUT;
    for (j = 0; j < n; j++)
        cpy(u->addr[j], out + 16 * j, 16);
    u->count = n;
    u->ttl = ttl;
    if (l < 64) {                       /* merken (hoechstens 1 Tag)       */
        k = dc_next++ & 7;
        cpy(dcache[k].n, u->name, l + 1);
        for (j = 0; j < n; j++)
            cpy(dcache[k].a[j], out + 16 * j, 16);
        dcache[k].cnt = (unsigned char)n;
        dcache[k].fam = (unsigned char)u->family;
        dcache[k].exp = secs + (ttl > 86400UL ? 86400UL : ttl);
    }
    return 0;
}

/* ---- Socket-Aufrufe --------------------------------------------------- */
static void cap_mode(int on);

static void sk_free(int i)
{
    struct sock *s = &sk[i];
    if (!s->used)
        return;
    blk_put(s->rb);
    if (s->type == SOCK_STREAM) {
        blk_put(s->tb);
        big_put(i);
        hu_put(i);
    }
    s->used = 0;
    if (i == cap_s) {
        cap_s = -1;
        cap_mode(0);
    }
    wake(i);                   /* Wartende wecken                 */
}

static int sk_slot(void);

/* warten, bis cond() oder Frist (ms, 0 = ewig) */
static unsigned sk_wait(int i, unsigned ms, unsigned t0)
{
    unsigned lim = ms ? ms / 10 + 1 : 0, w = ticks() - t0;
    if (lim && w >= lim)
        return FAPI_ERR_TIMEOUT;
    proc_block(SEV(i), lim ? lim - w : 100);
    return 0;
}

#include "tcp.h"                        /* TCP (Stufe 2b)                  */

/* ---- Mitschnitt (AF_PACKET, TCPDUMP) ---------------------------------- */
/* Ring aus Saetzen struct fapi_pkt + Daten in einem eigenen Segment, das
   der erste Mitschnitt holt und das bleibt (Kernelsegmente gibt niemand
   zurueck). Kein Satz laeuft ueber das Ende: len FFFFh = vorn weiter. */
#define CAPSZ   32768U
static unsigned cap_sel, cap_h, cap_t, cap_u, cap_snap, cap_drop;
static unsigned char cap_prom;
static struct net_ctl nc;

static void cap_put(int i, const void __far *f, unsigned len, unsigned dir)
{
    struct fapi_pkt __far *r;
    unsigned c = len < cap_snap ? len : cap_snap, n = (sizeof(*r) + c + 1) & ~1U;
    unsigned end = CAPSZ - cap_h;
    if (n > end) {                      /* passt nicht mehr ans Ende       */
        if (cap_u + end + n > CAPSZ) {
            cap_drop++;
            return;
        }
        if (end)
            *(unsigned __far *)MK_FP(cap_sel, cap_h) = 0xFFFF;
        cap_u += end;
        cap_h = 0;
    }
    if (cap_u + n > CAPSZ) {
        cap_drop++;
        return;
    }
    r = MK_FP(cap_sel, cap_h);
    r->len = len;
    r->caplen = c;
    r->ticks = now;
    r->ifc = (unsigned char)i;
    r->dir = (unsigned char)dir;
    r->rsv = 0;
    cpy(r + 1, f, c);
    cap_h += n;
    if (cap_h == CAPSZ)
        cap_h = 0;
    cap_u += n;
    wake(cap_s);
}

static void cap_mode(int on)            /* Karten: alle Rahmen an/aus      */
{
    int i;
    if (on == cap_prom)
        return;
    cap_prom = (unsigned char)on;
    for (i = 0; i < NNETIF; i++)
        if (nif[i].up) {
            nc.ifc = i;
            nc.cmd = NC_PROMISC;
            nc.arg = on;
            devhlp(DH_NETCTL, 0, (unsigned)&nc, 0);
        }
}

/* so viele ganze Saetze, wie in den Puffer passen */
static unsigned cap_recv(int i, unsigned usel, unsigned buf, unsigned len, unsigned ms)
{
    struct fapi_pkt __far *r;
    unsigned char __far *d;
    unsigned n, got = 0, t0 = ticks(), w;
    if (!(d = uptr(usel, buf, len ? len : 1)))
        return FAPI_ERROR;
    if (!ms)
        ms = sk[i].rto;
    while (!cap_u) {
        if (sk[i].flags & SF_NB)
            return FAPI_ERR_AGAIN;
        cli();
        if (cap_u)
            sti();
        else if ((w = sk_wait(i, ms, t0)) != 0) {
            sti();
            return w;
        }
        if (cap_s != i)
            return FAPI_ERR_RESET;
    }
    while (cap_u) {
        r = MK_FP(cap_sel, cap_t);
        if (r->len == 0xFFFF) {         /* vorn weiter                     */
            cap_u -= CAPSZ - cap_t;
            cap_t = 0;
            continue;
        }
        n = (sizeof(*r) + r->caplen + 1) & ~1U;
        if (n > len - got)
            break;
        cpy(d + got, r, n);
        got += n;
        cap_u -= n;
        cap_t += n;
        if (cap_t == CAPSZ)
            cap_t = 0;
    }
    return got ? got : FAPI_ERROR;      /* Puffer kleiner als ein Satz     */
}

static unsigned sk_recv(int i, unsigned usel, unsigned buf, unsigned len, unsigned flags,
                        unsigned ms, struct fapi_sockaddr __far *from)
{
    struct sock *s = &sk[i];
    unsigned char __far *b;
    unsigned char __far *dst;
    unsigned n, t0 = ticks(), r;
    int at;

    if (!(dst = uptr(usel, buf, len ? len : 1)))
        return FAPI_ERROR;
    if (!ms)
        ms = s->rto;
    for (;;) {
        if (!s->used)
            return FAPI_ERR_RESET;
        if ((at = ring_peek(s)) >= 0)
            break;
        if (s->flags & (SF_NB | SF_NORD))
            return s->flags & SF_NORD ? 0 : FAPI_ERR_AGAIN;
        cli();
        if (ring_peek(s) < 0) {
            if ((r = sk_wait(i, ms, t0)) != 0) {
                sti();
                return r;
            }
        } else
            sti();
    }
    b = BP(s->rb) + at;
    n = *(unsigned __far *)b;
    if (n > len)
        n = len;                        /* Rest des Datagramms geht verloren */
    cpy(dst, b + 20, n);
    if (from)
        sa_put(from, s->fam, b + 2, *(unsigned __far *)(b + 18));
    if (!(flags & MSG_PEEK))
        ring_drop(s);
    return n;
}

static unsigned sk_send(int i, const unsigned char __far *d16, unsigned dport,
                        unsigned usel, unsigned buf, unsigned len)
{
    struct sock *s = &sk[i];
    const unsigned char __far *src;
    if (s->flags & SF_NOWR)
        return FAPI_ERR_RESET;
    if (!(src = uptr(usel, buf, len ? len : 1)))
        return FAPI_ERROR;
    if (!fam_ok(s, d16))
        return FAPI_ERROR;              /* IPv6-Ziel fuer AF_INET usw.     */
    if (len > (is_v4(d16) ? 1472 : 1452))
        return FAPI_ERROR;
    if (is_v4(d16) && d16[12] == 255 && d16[13] == 255 && d16[14] == 255 &&
        d16[15] == 255 && !(s->flags & SF_BCAST))
        return FAPI_ERR_DENIED;
    if (!fw_out(s->prog, FWP_UDP, dport, d16))
        return FAPI_ERR_DENIED;         /* Firewall ausgehend              */
    if (!s->lport && !(s->lport = port_new(SOCK_DGRAM)))
        return FAPI_ERR_FULL;
    peer_note(s, d16, dport);
    if (udp_tx(d16, s->lport, dport, src, len) < 0)
        return FAPI_ERR_NONET;
    return len;
}

static unsigned sk_call(struct net_call __far *c)
{
    struct fapi_sockio __far *u;
    struct sock *s;
    unsigned char a[16];
    unsigned port, i = c->sock;

    if (c->fn == NET_SOCKET) {
        struct fapi_socket __far *q = uptr(c->usel, c->p, sizeof(struct fapi_socket));
        int b;
        if (q && q->family == AF_PACKET && q->type == SOCK_RAW) {
            if (cap_s >= 0)
                return FAPI_ERR_INUSE;
            i = sk_slot();
            if (i == NSOCK || (!cap_sel && !(cap_sel = devhlp(DH_KSEG, 0, CAPSZ, 0))))
                return FAPI_ERR_FULL;
            s = &sk[i];
            zero(s, sizeof(*s));
            s->used = 1;
            s->type = SOCK_RAW;
            s->fam = AF_PACKET;
            s->task = (signed char)c->task;
            cpy(s->prog, c->prog, 13);
            s->prog[12] = 0;
            s->rb = s->tb = s->parent = -1;
            cap_h = cap_t = cap_u = cap_drop = 0;
            cap_snap = 1514;
            cap_s = i;
            return i;
        }
        if (!q || (q->family != AF_INET && q->family != AF_INET6))
            return FAPI_ERROR;
        if (q->type == SOCK_STREAM) {
            if ((b = sock_new()) < 0)
                return FAPI_ERR_FULL;
            sk[b].fam = (unsigned char)q->family;
            sk[b].task = (signed char)c->task;
            cpy(sk[b].prog, c->prog, 13);
            sk[b].prog[12] = 0;
            return b;
        }
        if (q->type != SOCK_DGRAM)
            return FAPI_ERROR;
        i = sk_slot();
        if (i == NSOCK || (b = blk_get()) < 0)
            return FAPI_ERR_FULL;
        s = &sk[i];
        zero(s, sizeof(*s));
        s->used = 1;
        s->type = (unsigned char)q->type;
        s->fam = (unsigned char)q->family;
        s->task = (signed char)c->task;
        cpy(s->prog, c->prog, 13);
        s->prog[12] = 0;
        s->rb = (signed char)b;
        s->tb = s->parent = -1;
        return i;
    }
    if (i >= NSOCK || !sk[i].used)
        return FAPI_ERROR;
    s = &sk[i];
    switch (c->fn) {
    case NETK_CLOSE:
        if (s->type == SOCK_STREAM)
            tcp_close(i);
        else
            sk_free(i);
        return 0;
    case NETK_READ:
        if (s->type == SOCK_RAW)
            return cap_recv(i, c->usel, c->p, c->n, 0);
        if (s->type == SOCK_STREAM)
            return tcp_recv(i, c->usel, c->p, c->n, 0, 0);
        return sk_recv(i, c->usel, c->p, c->n, 0, 0, 0);
    case NETK_WRITE:
        if (s->type == SOCK_STREAM)
            return tcp_send(i, c->usel, c->p, c->n);
        if (!(s->flags & SF_CONN))
            return FAPI_ERROR;
        return sk_send(i, s->raddr, s->rport, c->usel, c->p, c->n);
    }
    if (!(u = uptr(c->usel, c->p, sizeof(struct fapi_sockio))) || c->n < sizeof(struct fapi_sockio))
        return FAPI_ERROR;
    if (s->type == SOCK_RAW)
        switch (c->fn) {
        case NET_RECV:
            return cap_recv(i, c->usel, u->buf, u->len, u->timeout);
        case NET_SETOPT:
            if (u->len == SO_PROMISC) {
                cap_mode(u->flags != 0);
                return 0;
            }
            if (u->len == SO_SNAPLEN) {
                if (u->flags < 14 || u->flags > 1514)
                    return FAPI_ERROR;
                cap_snap = u->flags;
                return 0;
            }
            break;
        case NET_GETOPT:
            if (u->len == SO_PKTDROP)
                return cap_drop;
            if (u->len == SO_PROMISC)
                return cap_prom;
            if (u->len == SO_SNAPLEN)
                return cap_snap;
            break;
        default:
            return FAPI_ERROR;
        }
    if (c->fn <= NET_CONNECT && s->type == SOCK_STREAM && s->st != TS_CLOSED)
        return FAPI_ERR_INUSE;          /* BIND, CONNECT: schon in Betrieb */
    switch (c->fn) {
    case NET_BIND:
        if (sa_get(&u->addr, a, &port))
            return FAPI_ERROR;
        if (!port && !(port = port_new(s->type)))
            return FAPI_ERR_FULL;
        if (port_taken(s->type, port) && s->lport != port)
            return FAPI_ERR_INUSE;
        s->lport = port;
        cpy(s->laddr, a, 16);
        s->flags |= SF_BOUND;
        return 0;
    case NET_CONNECT:
        if (sa_get(&u->addr, s->raddr, &s->rport) || !fam_ok(s, s->raddr))
            return FAPI_ERROR;
        if (s->type == SOCK_STREAM)
            return tcp_connect(i, u->timeout);
        if (!s->lport && !(s->lport = port_new(s->type)))
            return FAPI_ERR_FULL;
        s->flags |= SF_CONN;
        return 0;
    case NET_LISTEN:
        if (s->type != SOCK_STREAM || s->st != TS_CLOSED)
            return FAPI_ERROR;
        if (!s->lport && !(s->lport = port_new(SOCK_STREAM)))
            return FAPI_ERR_FULL;
        s->backlog = (unsigned char)(u->len && u->len < 8 ? u->len : 4);
        tcp_free_tx(s);                 /* Listener sendet nichts          */
        s->st = TS_LISTEN;
        return 0;
    case NET_ACCEPT:
        if (s->type != SOCK_STREAM)
            return FAPI_ERROR;
        return tcp_accept(i, u->timeout, &u->addr);
    }
    if (s->type == SOCK_STREAM)
        switch (c->fn) {
        case NET_SEND:
        case NET_SENDTO:
            return tcp_send(i, c->usel, u->buf, u->len);
        case NET_RECV:
            return tcp_recv(i, c->usel, u->buf, u->len, u->flags, u->timeout);
        case NET_RECVFROM:
            sa_put(&u->addr, s->fam, s->raddr, s->rport);
            return tcp_recv(i, c->usel, u->buf, u->len, u->flags, u->timeout);
        case NET_SHUTDOWN:
            if (u->len != 0) {
                s->flags |= SF_NOWR;
                tcp_fin(s);
            }
            if (u->len != 1)
                s->flags |= SF_NORD;
            wake(i);
            return 0;
        case NET_GETPEER:
            if (s->st < TS_SYNRCVD)
                return FAPI_ERROR;
            sa_put(&u->addr, s->fam, s->raddr, s->rport);
            return 0;
        }
    switch (c->fn) {
    case NET_SEND:
        if (!(s->flags & SF_CONN))
            return FAPI_ERROR;
        return sk_send(i, s->raddr, s->rport, c->usel, u->buf, u->len);
    case NET_SENDTO:
        if (sa_get(&u->addr, a, &port))
            return FAPI_ERROR;
        return sk_send(i, a, port, c->usel, u->buf, u->len);
    case NET_RECV:
        return sk_recv(i, c->usel, u->buf, u->len, u->flags, u->timeout, 0);
    case NET_RECVFROM:
        return sk_recv(i, c->usel, u->buf, u->len, u->flags, u->timeout, &u->addr);
    case NET_GETNAME:
        if ((is_zero16(s->laddr) || (is_v4(s->laddr) && is_zero4(s->laddr + 12))) &&
            (s->rport ? route_any(s->raddr, a) >= 0 : 0)) {
            sa_put(&u->addr, s->fam, a, s->lport);  /* Adresse der Karte   */
            return 0;
        }
        if (is_zero4(s->laddr + 12) && is_v4(s->laddr))
            for (port = 0; port < NNETIF; port++)
                if (nif[port].up && !is_zero4(nif[port].ip)) {
                    map4(a, nif[port].ip);
                    sa_put(&u->addr, s->fam, a, s->lport);
                    return 0;
                }
        sa_put(&u->addr, s->fam, s->laddr, s->lport);
        return 0;
    case NET_GETPEER:
        if (!(s->flags & SF_CONN))
            return FAPI_ERROR;
        sa_put(&u->addr, s->fam, s->raddr, s->rport);
        return 0;
    case NET_SHUTDOWN:
        s->flags |= u->len == 0 ? SF_NORD : u->len == 1 ? SF_NOWR : SF_NORD | SF_NOWR;
        wake(i);
        return 0;
    case NET_SETOPT:
    case NET_GETOPT: {
        static const unsigned char bit[5] = { 0, SF_NB, 0, SF_BCAST, SF_V6ONLY };
        if (u->len == SO_RCVTIMEO) {
            if (c->fn == NET_SETOPT)
                s->rto = u->flags;
            return s->rto;
        }
        if (u->len < 1 || u->len > 4 || !bit[u->len])
            return FAPI_ERROR;
        if (c->fn == NET_SETOPT) {
            if (u->flags)
                s->flags |= bit[u->len];
            else
                s->flags &= ~bit[u->len];
        }
        return (s->flags & bit[u->len]) != 0;
    }
    }
    return FAPI_ERROR;                  /* LISTEN/ACCEPT: nur TCP          */
}

static int sk_any(void)                 /* noch Sockets offen?             */
{
    int i;
    for (i = 0; i < NSOCK; i++)
        if (sk[i].used)
            return 1;
    return 0;
}

/* NETSTAT: Platz idx beschreiben (frei: type 0) */
static unsigned sk_list(struct net_call __far *c)
{
    struct fapi_sockinfo __far *u = uptr(c->usel, c->p, sizeof(struct fapi_sockinfo));
    struct sock *s;
    if (!u || c->n < sizeof(struct fapi_sockinfo))
        return FAPI_ERROR;
    if (u->idx >= NSOCK)
        return FAPI_ERROR;
    s = &sk[u->idx];
    zero((unsigned char __far *)u + 2, sizeof(struct fapi_sockinfo) - 2);
    if (!s->used)
        return 0;
    u->type = s->type;
    u->state = s->type == SOCK_STREAM ? s->st : 0;
    u->family = s->fam;
    u->task = (unsigned char)s->task;
    u->lport = s->lport;
    u->rport = s->rport;
    cpy(u->laddr, s->laddr, 16);
    cpy(u->raddr, s->raddr, 16);
    if ((is_zero16(u->laddr) || (is_v4(u->laddr) && is_zero4(u->laddr + 12))) &&
        s->rport && !is_zero16(s->raddr)) {
        unsigned char a[16];            /* verbunden: Adresse der Karte    */
        if (route_any(s->raddr, a) >= 0)
            cpy(u->laddr, a, 16);
    }
    cpy(u->prog, s->prog, 13);
    u->rq = s->ru > 0xFFFFUL ? 0xFFFF : (unsigned)s->ru;
    u->sq = s->type != SOCK_STREAM ? 0 : s->tq > 0xFFFFUL ? 0xFFFF : (unsigned)s->tq;
    return 0;
}

/* NET_TCPINFO: Fenster, Laufzeit und Wiederholungen einer Verbindung */
static unsigned tk_ms(unsigned t)       /* Takte -> ms                     */
{
    return t > 6553 ? 65530U : t * 10;
}

static unsigned sk_tcpinfo(struct net_call __far *c)
{
    struct fapi_tcpinfo __far *u = uptr(c->usel, c->p, sizeof(struct fapi_tcpinfo));
    struct sock *s;
    if (!u || c->n < sizeof(struct fapi_tcpinfo) || u->idx >= NSOCK)
        return FAPI_ERROR;
    s = &sk[u->idx];
    zero((unsigned char __far *)u + 2, sizeof(struct fapi_tcpinfo) - 2);
    if (!s->used || s->type != SOCK_STREAM)
        return 0;
    u->state = s->st;
    if (s->st <= TS_LISTEN)
        return 0;
    u->retries = s->retries;
    u->rws = s->rws;
    u->sws = s->sws;
    u->dupacks = s->dupacks;
    u->ackp = s->ackp;
    u->mss = s->mss;
    u->rtt = tk_ms(s->srtt) >> 3;
    u->rttvar = tk_ms(s->rttv) >> 2;
    u->rto = tk_ms(s->trto);
    u->timer = s->tmr > now ? tk_ms((unsigned)(s->tmr - now)) : 0;
    u->rwnd = rwnd(s);
    u->swnd = s->snd_wnd;
    u->cwnd = s->cwnd;
    u->ssthresh = s->ssthresh;
    u->rbuf = s->rsz;
    u->sbuf = s->tsz;
    u->rq = s->ru;
    u->sq = s->tq;
    u->unacked = s->snd_max - s->snd_una;
    if (s->st >= TS_EST) {
        u->rx = s->rcv_nxt - s->irs;
        u->tx = s->snd_una - s->iss - 1;
    }
    u->retrans = s->rexm;
    return 0;
}

/* NET_SELECT: Bereitschaft von Socket i (SEL_*) */
static unsigned char sk_ready(int i)
{
    struct sock *s = &sk[i];
    unsigned char r = 0;
    int c;
    if (i < 0 || i >= NSOCK || !s->used)
        return SEL_ERR;
    if (s->type == SOCK_RAW)
        return cap_u ? SEL_READ : 0;
    if (s->type == SOCK_DGRAM)
        return (s->ru ? SEL_READ : 0) | SEL_WRITE;
    if (s->st == TS_LISTEN) {
        for (c = 0; c < NSOCK; c++)
            if (sk[c].used && sk[c].parent == i &&
                (sk[c].st >= TS_EST || (sk[c].st == TS_CLOSED && sk[c].rxfin)))
                return SEL_READ;
        return 0;
    }
    if (s->ru || s->rxfin || (s->flags & SF_NORD))
        r |= SEL_READ;
    if ((s->st == TS_EST || s->st == TS_CLOSEWT) && s->tq <= s->tsz - TX_LOW && !(s->flags & SF_NOWR))
        r |= SEL_WRITE;
    if (s->err || (s->st == TS_CLOSED && s->rport))
        r |= SEL_ERR | SEL_READ;
    return r;
}

/* Der Kernel hat die Handles schon in Socketnummern uebersetzt (Kopie auf
   seinem Stapel) und legt ready zurueck. */
static unsigned sk_select(struct net_call __far *c)
{
    struct fapi_select __far *u = uptr(c->usel, c->p, sizeof(struct fapi_select));
    unsigned k, n, t0 = ticks(), lim, w;
    if (!u || u->n == 0 || u->n > NSEL_MAX)
        return FAPI_ERROR;
    lim = u->timeout == 0xFFFF ? 0 : u->timeout / 10 + 1;
    for (;;) {
        cli();
        for (k = n = 0; k < u->n; k++) {
            u->e[k].ready = sk_ready(u->e[k].h) & (u->e[k].want | SEL_ERR);
            if (u->e[k].ready)
                n++;
        }
        if (n || u->timeout == 0) {
            sti();
            return n;
        }
        w = ticks() - t0;
        if (lim && w >= lim) {
            sti();
            return 0;
        }
        sel_n++;
        proc_block(SEL_EV, lim ? lim - w : 100);
        sel_n--;
    }
}
