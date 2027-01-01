/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TCPIP.SYS, Stufe 2b: TCP nach RFC 793/1122/5681/6298 (eingebunden in
 * tcpip.c hinter sock.h). Eigene Umsetzung; Nachschlagewerke RFCs, Comer
 * „Internetworking with TCP/IP II“, lwIP (BSD) nur gelesen.
 *
 * Je Verbindung ein Empfangsring (4 KB = Fenster) und ein Sendering
 * (4 KB) aus dem Pufferpool, bei laengeren Uebertragungen 48 und 16 KB
 * (big_get in sock.h). Sendepuffer enthaelt die Daten ab tx_seq
 * (SYN/FIN belegen nur Folgenummern). Wiederholung Go-back-N ab snd_una,
 * RTO nach Jacobson/Karels in Takten, Langsamer Start und Ueberlast-
 * vermeidung (cwnd), schnelle Wiederholung nach 3 doppelten ACKs, Nagle
 * in der Fassung von Minshall (hoechstens ein kurzes Segment unterwegs),
 * verzoegertes ACK (200 ms bzw. jedes zweite Segment), TIME_WAIT 2 s.
 * Fensterskalierung mit genug Speicher (hu_get in sock.h), SACK als
 * Empfaenger (RFC 2018), keine Zeitstempel. Segmente hinter einer Luecke
 * bleiben im Ring stehen (bis NOO Stuecke, oo_s bis oo_e). Eine Luecke
 * halbiert das Fenster (wmax), weil Karten mit kleinem Puffer (NE2000) bei
 * grossen Schueben Rahmen verlieren - nicht beim grossen Fenster mit SACK.
 * Die Firewall: Verbindungen von aussen nur mit /NOFW (Regeln folgen).
 */

#define TS_CLOSED   0
#define TS_LISTEN   1
#define TS_SYNSENT  2
#define TS_SYNRCVD  3
#define TS_EST      4
#define TS_FINW1    5
#define TS_FINW2    6
#define TS_CLOSEWT  7
#define TS_CLOSING  8
#define TS_LASTACK  9
#define TS_TIMEWT   10

#define TF_FIN  0x01
#define TF_SYN  0x02
#define TF_RST  0x04
#define TF_PSH  0x08
#define TF_ACK  0x10

#define SEQ_LT(a, b)    ((long)((a) - (b)) < 0)
#define SEQ_LE(a, b)    ((long)((a) - (b)) <= 0)
#define SEQ_GT(a, b)    ((long)((a) - (b)) > 0)
#define SEQ_GE(a, b)    ((long)((a) - (b)) >= 0)
#define G32(p)  ((unsigned long)G16(p) << 16 | G16((p) + 2))
#define P32(p, v)   (P16((p), (unsigned)((v) >> 16)), P16((p) + 2, (unsigned)(v)))

#define TMSS    1460                    /* eigene MSS (MTU 1500)           */
#define RTO_MIN 20                      /* 200 ms                          */
#define RTO_MAX 6000                    /* 60 s                            */

/* Startnummer wie RFC 6528: ISN = M + F(Adressen, Ports, Geheimnis),
   M = Takt in 4-us-Schritten (10 ms = 2500 = 2048+256+128+64+4, ohne
   Multiplikation). Das Geheimnis entsteht bei der ersten Verbindung aus
   dem gesammelten Zufall. */
#define HALFMAX 4                       /* halboffene Verbindungen, alle   */
static unsigned long syn_drop;          /* deshalb verworfene SYN          */
static unsigned long isn_key;

static unsigned long isn_new(struct sock *s)
{
    unsigned long h, t = now;
    unsigned k;
    if (!isn_key)
        isn_key = rnd32() | 1;
    h = isn_key ^ ((unsigned long)s->lport << 16 | s->rport);
    for (k = 12; k < 16; k++)
        h = rotl7(h ^ s->laddr[k]) + 0x7F4A7C15UL;
    for (k = 12; k < 16; k++)
        h = rotl7(h ^ s->raddr[k]) + 0x9E3779B9UL;
    return (t << 11) + (t << 8) + (t << 7) + (t << 6) + (t << 2) + h;
}

static unsigned long rwnd(struct sock *s)       /* eigenes Fenster         */
{
    unsigned long r = s->rsz - s->ru, o;
    if (r > s->wmax) {                  /* begrenzt, aber nie zurueck      */
        o = SEQ_GT(s->adv, s->rcv_nxt) ? s->adv - s->rcv_nxt : 0;
        if (o < s->wmax)
            o = s->wmax;
        if (r > o)
            r = o;
    }
    return r;
}

/* Stelle p + n im Ring der Groesse z */
static unsigned long radd(unsigned long p, unsigned long n, unsigned long z)
{
    p += n;
    return p >= z ? p - z : p;
}

/* n Byte zwischen d und der Stelle p eines Rings der Groesse z; in = hinein.
   sg: seine Segmente (er kann ueber mehrere gehen), 0 = am Stueck ab b */
static void ring_move(const unsigned *sg, fp b, unsigned long z, unsigned long p,
                      unsigned char __far *d, unsigned n, int in)
{
    unsigned m, o;
    fp q;
    while (n) {
        o = (unsigned)p;
        m = n;
        if (z - p < m)
            m = (unsigned)(z - p);
        if (o && (unsigned)-o < m)      /* Segmentende                     */
            m = (unsigned)-o;
        q = sg ? (fp)MK_FP(sg[(unsigned)(p >> 16)], o) : b + o;
        if (in)
            cpy(q, d, m);
        else
            cpy(d, q, m);
        d += m;
        n -= m;
        p = radd(p, m, z);
    }
}

static void rx_move(struct sock *s, unsigned long p, unsigned char __far *d,
                    unsigned n, int in)
{
    ring_move(s->hu ? hu_sel[s->hu - 1] : 0, s->rp, s->rsz, p, d, n, in);
}

static void tx_move(struct sock *s, unsigned long p, unsigned char __far *d,
                    unsigned n, int in)
{
    ring_move(s->hut ? hu_sel[s->hut - 1] + HU_N : 0, s->tp, s->tsz, p, d, n, in);
}

/* groesserer Sendering (erstes Segment q, Groesse z): was noch wartet, zieht
   um - bei laufender Uebertragung wird der alte nie leer */
static void tx_grow(struct sock *s, fp q, unsigned long z, unsigned char hut)
{
    unsigned m, n = (unsigned)s->tq;    /* alter Ring: hoechstens BIG_TX   */
    m = s->tsz - s->ts < n ? (unsigned)(s->tsz - s->ts) : n;
    cpy(q, s->tp + (unsigned)s->ts, m);
    if (m < n)
        cpy(q + m, s->tp, n - m);
    s->tp = q;
    s->tsz = z;
    s->ts = 0;
    s->hut = hut;
}

/* ebenso der Empfangsring, samt den Stuecken hinter Luecken (per SACK
   zugesagt). Wer langsamer liest, als das Netz liefert, leert ihn nie      */
static void rx_grow(struct sock *s, fp q, unsigned long z, unsigned char hu)
{
    const unsigned *sg = hu ? hu_sel[hu - 1] : 0;
    unsigned long o = 0, n = s->ru, p;
    unsigned m, k = 0;
    for (;;) {
        while (n) {                     /* alter Ring: hoechstens BIG_RX   */
            p = radd(s->rt, o, s->rsz);
            m = (unsigned)(s->rsz - p < n ? s->rsz - p : n);
            ring_move(sg, q, z, o, s->rp + (unsigned)p, m, 1);
            o += m;
            n -= m;
        }
        if (k == s->oo.n)
            break;
        o = s->ru + (s->oo.s[k] - s->rcv_nxt);
        n = s->oo.e[k] - s->oo.s[k];
        k++;
    }
    if (s->wmax >= s->rsz)              /* bisher ohne Verlust             */
        s->wmax = z;
    s->rp = q;
    s->rsz = z;
    s->rt = 0;
    s->rh = s->ru;
    s->hu = hu;
}

/* Fenster der Gegenseite, w wie im Segment */
static void snd_win(struct sock *s, unsigned w)
{
    s->snd_rw = w;
    s->snd_wnd = (unsigned long)w << s->sws;
}

/* ---- Pfad-MTU (RFC 1191, RFC 8201) ------------------------------------
   Meldet ein Router, dass ein Segment zu gross war (ICMP 3/4 bzw. ICMPv6
   Packet Too Big), wird die Segmentgroesse der Verbindung gesenkt und ab
   snd_una neu gesendet. Gemerkt wird die Grenze je Ziel 10 Minuten, damit
   neue Verbindungen gleich klein anfangen. Untergrenze 576 bzw. 1280. */
#define NPMTU   4
static struct {
    unsigned char a[16];
    unsigned      mss;                  /* 0 = frei                        */
    unsigned long t;
} pmc[NPMTU];

/* Segmentgroesse m fuer Ziel a begrenzen (eigene MSS, gemerkte Pfad-MTU) */
static unsigned mss_cap(const unsigned char __far *a, unsigned m)
{
    unsigned c = is_v4(a) ? TMSS : TMSS - 20, k;
    for (k = 0; k < NPMTU; k++)
        if (pmc[k].mss && eq(pmc[k].a, a, 16)) {
            if (secs - pmc[k].t >= 600)
                pmc[k].mss = 0;         /* abgelaufen: wieder gross probieren */
            else if (pmc[k].mss < c)
                c = pmc[k].mss;
        }
    return m > c ? c : m;
}

static void tcp_output(struct sock *s, int force);
static void tcp_timer_on(struct sock *s);

/* Fehlermeldung zu unserem Segment lp -> d:rp mit Folgenummer seq */
static void tcp_pmtu(const unsigned char __far *d, unsigned lp, unsigned rp,
                     unsigned long seq, unsigned mtu)
{
    unsigned m, k, j, o;
    struct sock *s;
    if (is_v4(d))
        m = (mtu < 576 ? 576 : mtu) - 40;
    else
        m = (mtu < 1280 ? 1280 : mtu) - 60;
    for (k = 0; k < NSOCK; k++) {
        s = &sk[k];
        if (!s->used || s->type != SOCK_STREAM || s->st < TS_SYNSENT ||
            s->lport != lp || s->rport != rp || !eq(s->raddr, d, 16) ||
            SEQ_LT(seq, s->snd_una) || SEQ_GE(seq, s->snd_max))
            continue;                   /* passt zu keinem offenen Segment:
                                           gefaelscht oder veraltet        */
        for (o = 0; o < NPMTU && !(pmc[o].mss && eq(pmc[o].a, d, 16)); o++)
            ;
        if (o == NPMTU) {               /* neuer Eintrag: frei oder aeltester */
            for (o = 0, j = 1; j < NPMTU; j++)
                if (!pmc[j].mss || (pmc[o].mss && pmc[j].t < pmc[o].t))
                    o = j;
            cpy(pmc[o].a, d, 16);
            pmc[o].mss = m;
        } else if (m < pmc[o].mss)
            pmc[o].mss = m;
        pmc[o].t = secs;
        if (m >= s->mss)
            return;
        s->mss = m;
        if (s->cwnd > 2 * m)
            s->cwnd = 2 * m;
        s->rtt_on = 0;
        if (s->st < TS_EST)
            return;
        s->snd_nxt = s->snd_una;        /* sofort kleiner neu senden       */
        if (s->finsent && SEQ_LE(s->snd_nxt, s->tx_seq + s->tq))
            s->finsent = 0;
        tcp_output(s, 1);
        tcp_timer_on(s);
        return;
    }
}

/* ein Segment senden: Daten ab Stelle doff im Sendering (relativ zu ts) */
static void tcp_seg(struct sock *s, unsigned char fl, unsigned long seq,
                    unsigned long doff, unsigned dlen)
{
    unsigned char src[16], *h = txb + L4OFF(s->raddr);
    unsigned hl = 20, cs;
    unsigned long wn = rwnd(s);
    int i = route_any(s->raddr, src);
    if (i < 0) {
        CNT((is_v4(s->raddr) ? NST_IP : NST_IP6) + NST_NOROUTE);
        return;
    }
    if (s->retries && (fl & TF_SYN) || (dlen || (fl & TF_FIN)) && SEQ_LT(seq, s->snd_max)) {
        CNT(NST_TCPRETRANS);
        s->rexm++;
    } else
        CNT(NST_TCPOUT);
    if (fl & TF_RST)
        CNT(NST_TCPOUTRST);
    if (fl & TF_SYN)                    /* Massstab nennen: von uns aus    */
        hl = (fl & TF_ACK ? s->rws : ws_on) ? 32 : 28;  /* oder als Antwort */
    else {
        wn >>= s->rws;
        if (s->sack && !dlen && !(fl & TF_RST))
            hl += s->oo.n ? 4 + 8 * (s->oo.n < 4 ? s->oo.n : 4) : 0;
    }
    P16(h, s->lport);
    P16(h + 2, s->rport);
    P32(h + 4, seq);
    P32(h + 8, fl & TF_ACK ? s->rcv_nxt : 0UL);
    h[12] = (unsigned char)(hl << 2);
    h[13] = fl;
    s->adv = s->rcv_nxt + (fl & TF_SYN ? wn : wn << s->rws);
    P16(h + 14, (unsigned)wn);
    P16(h + 16, 0);
    P16(h + 18, 0);
    if (fl & TF_SYN) {
        h[20] = 2;
        h[21] = 4;
        P16(h + 22, is_v4(s->raddr) ? TMSS : TMSS - 20);  /* IPv6: 40 Byte Kopf */
        h[24] = h[25] = 1;              /* SACK (RFC 2018)                 */
        h[26] = fl & TF_ACK && !s->sack ? 1 : 4;
        h[27] = h[26] == 1 ? 1 : 2;
        if (hl == 32) {
            h[28] = 1;
            h[29] = 3;
            h[30] = 3;
            h[31] = RWS;
        }
    } else if (hl > 20) {
        h[20] = h[21] = 1;
        h[22] = 5;
        h[23] = (unsigned char)(hl - 22);
        for (cs = 0; cs < (hl - 24) >> 3; cs++) {
            P32(h + 24 + 8 * cs, s->oo.s[cs]);
            P32(h + 28 + 8 * cs, s->oo.e[cs]);
        }
    }
    if (dlen)
        tx_move(s, radd(s->ts, doff, s->tsz), h + hl, dlen, 0);
    cs = l4sum(src, s->raddr, 6, h, hl + dlen);
    P16(h + 16, cs);
    if (fl & TF_ACK)
        s->ackp = s->ackd = 0, s->ack_t = 0;
    ip_send(i, src, s->raddr, 6, hl + dlen, 64);
}

/* RST ohne Socket (Firewall aus): Antwort auf ein fremdes Segment (rx_s) */
static void tcp_rst_to(int i, fp t, unsigned dlen)
{
    unsigned char *h = txb + L4OFF(rx_s), to[16], me[16];
    unsigned char fl = t[13];
    unsigned long seq = G32(t + 4), ack = G32(t + 8);
    if (fl & TF_RST)
        return;
    CNT(NST_TCPOUT);
    CNT(NST_TCPOUTRST);
    cpy(to, rx_s, 16);
    cpy(me, rx_d, 16);
    P16(h, G16(t + 2));
    P16(h + 2, G16(t));
    if (fl & TF_ACK) {
        P32(h + 4, ack);
        P32(h + 8, 0UL);
        h[13] = TF_RST;
    } else {
        P32(h + 4, 0UL);
        P32(h + 8, seq + dlen + (fl & TF_SYN ? 1 : 0) + (fl & TF_FIN ? 1 : 0));
        h[13] = TF_RST | TF_ACK;
    }
    h[12] = 5 << 4;
    P16(h + 14, 0);
    P16(h + 16, 0);
    P16(h + 18, 0);
    P16(h + 16, l4sum(me, to, 6, h, 20));
    ip_send(i, me, to, 6, 20, 64);
}

static void tcp_timer_on(struct sock *s)
{
    if (!s->tmr)
        s->tmr = now + s->trto;
}

/* Option kind mit Laenge len im Kopf t -> Stelle, 0 = nicht da */
static unsigned opt_find(fp t, unsigned hl, unsigned kind, unsigned len)
{
    unsigned p = 20, k;
    while (p < hl) {
        k = t[p];
        if (k == 0)
            break;
        if (k == 1) {
            p++;
            continue;
        }
        if (p + 1 >= hl || t[p + 1] < 2)
            break;
        if (k == kind && t[p + 1] == len && p + len <= hl)
            return p;
        p += t[p + 1];
    }
    return 0;
}

/* Stuecke hinter Luecken (fuer SACK das juengste zuerst) */
static void oo_del(struct oo *o, unsigned k)
{
    for (o->n--; k < o->n; k++) {
        o->s[k] = o->s[k + 1];
        o->e[k] = o->e[k + 1];
    }
}

static int oo_add(struct oo *o, unsigned long a, unsigned long b)    /* 0 = kein Platz */
{
    unsigned k;
    for (k = 0; k < o->n; )
        if (SEQ_GT(a, o->e[k]) || SEQ_LT(b, o->s[k]))
            k++;
        else {                          /* beruehrt es: zusammenfassen     */
            if (SEQ_LT(o->s[k], a))
                a = o->s[k];
            if (SEQ_GT(o->e[k], b))
                b = o->e[k];
            oo_del(o, k);
        }
    if (o->n == NOO)
        return 0;                       /* kommt noch einmal               */
    for (k = o->n++; k; k--) {
        o->s[k] = o->s[k - 1];
        o->e[k] = o->e[k - 1];
    }
    o->s[0] = a;
    o->e[0] = b;
    return 1;
}

/* Nachsenden nach einer Luecke, die Gegenseite nennt, was sie hat (SACK):
   snd_nxt ueber vorhandene Stuecke heben, hinter dem letzten geht es mit
   Neuem weiter (das dazwischen ist noch unterwegs). so_lim = bis zum naechsten
   vorhandenen Stueck. -> Byte, die unterwegs nicht mehr zaehlen */
static unsigned long so_lim;
static unsigned long so_skip(struct sock *s)
{
    struct oo *o = &s->so;
    unsigned long g, c;
    unsigned k, hi;
again:
    c = 0;
    hi = 0;
    so_lim = 0x7FFFFFFFUL;
    for (k = 0; k < o->n; k++) {
        if (SEQ_GE(s->snd_nxt, o->e[k])) {
            c += o->e[k] - o->s[k];
            continue;
        }
        hi = 1;
        if (SEQ_GE(s->snd_nxt, o->s[k])) {
            s->snd_nxt = o->e[k];
            goto again;
        }
        g = o->s[k] - s->snd_nxt;
        if (g < so_lim)
            so_lim = g;
    }
    if (o->n && !hi && s->fr && !s->finq && SEQ_LT(s->snd_nxt, s->snd_max)) {
        s->res = s->snd_nxt;
        s->snd_nxt = s->snd_max;
    }
    return c;
}

/* was die Gegenseite schon hat, aus der Option 5 merken; neue Luecken
   waehrend des Nachsendens gleich mit                                     */
static unsigned so_in(struct sock *s, fp t, unsigned hl)
{
    unsigned p, n;
    unsigned long a, b;
    for (n = 34; n >= 10; n -= 8)
        if ((p = opt_find(t, hl, 5, n)) != 0) {
            for (; n >= 10; n -= 8) {   /* das juengste steht vorn         */
                a = G32(t + p + n - 8);
                b = G32(t + p + n - 4);
                if (SEQ_GE(a, s->snd_una) && SEQ_GT(b, a) &&
                    SEQ_LE(b, s->snd_max) && SEQ_LE(b, s->tx_seq + s->tq)) {
                    oo_add(&s->so, a, b);
                    if (s->fr && s->snd_nxt == s->snd_max && SEQ_GT(a, s->res))
                        s->snd_nxt = s->res;
                }
            }
            return 1;
        }
    return 0;
}

/* senden, was Fenster und Nagle erlauben; force = Fensterprobe */
static void tcp_output(struct sock *s, int force)
{
    unsigned long off, avail, inflight, wnd, have;
    unsigned n;
    unsigned char fl;

    if (s->st != TS_EST && s->st != TS_CLOSEWT && s->st != TS_FINW1 &&
        s->st != TS_CLOSING && s->st != TS_LASTACK) {
        if (s->st >= TS_EST && s->ackp == 2)    /* FINW2/TIMEWT: nichts mehr  */
            tcp_seg(s, TF_ACK, s->snd_nxt, 0, 0);  /* zu senden, aber ACKs   */
        return;                         /* (und das Fenster) schon        */
    }
    for (;;) {
        have = so_skip(s);
        off = s->snd_nxt - s->tx_seq;
        if (off > s->tq)
            off = s->tq;                /* FIN schon gesendet             */
        avail = s->tq - off;
        inflight = s->snd_nxt - s->snd_una;
        wnd = s->snd_wnd < s->cwnd + have ? s->snd_wnd : s->cwnd + have;
        if (force && !wnd)
            wnd = 1;
        if (avail) {
            n = avail < s->mss ? (unsigned)avail : s->mss;
            if (n > so_lim)
                n = (unsigned)so_lim;     /* nur die Luecke                  */
            if (inflight + n > wnd)
                n = wnd > inflight ? (unsigned)(wnd - inflight) : 0;
            if (!n) {                   /* Fenster zu: Probe per Zeitgeber */
                tcp_timer_on(s);
                break;
            }
            /* Nagle, kurzer Rest: wartet auf ein ACK, solange tcp_send noch
               mehr hat (more) oder schon ein kurzes Segment unterwegs ist -
               nicht auf volle davor: deren ACK haelt die Gegenseite bis
               40 ms zurueck, bei jedem Auftrag (COPY auf ein Netzlaufwerk
               schrieb deshalb nur 80 KB/s)                               */
            if (n < s->mss && inflight && !s->finq && n == avail && !s->fr &&
                (s->more || SEQ_GT(s->snd_sml, s->snd_una)))
                break;
            fl = TF_ACK | (n == avail ? TF_PSH : 0);
            tcp_seg(s, fl, s->snd_nxt, off, n);
            if (!s->rtt_on) {
                s->rtt_on = 1;
                s->rtt_seq = s->snd_nxt;
                s->rtt_t = (unsigned)now;
            }
            s->snd_nxt += n;
            if (n < s->mss && !s->more) /* mitten im Aufruf zaehlt nicht:  */
                s->snd_sml = s->snd_nxt;        /* sonst wartet sein Ende  */
            if (SEQ_GT(s->snd_nxt, s->snd_max))
                s->snd_max = s->snd_nxt;
            tcp_timer_on(s);
            force = 0;
            continue;
        }
        if (s->finq && !s->finsent) {
            tcp_seg(s, TF_FIN | TF_ACK, s->snd_nxt, 0, 0);
            s->snd_nxt++;
            if (SEQ_GT(s->snd_nxt, s->snd_max))
                s->snd_max = s->snd_nxt;
            s->finsent = 1;
            tcp_timer_on(s);
        }
        break;
    }
    if (s->ackp == 2)                   /* sofort faelliges ACK            */
        tcp_seg(s, TF_ACK, s->snd_nxt, 0, 0);
}

static void tcp_free_tx(struct sock *s)
{
    blk_put(s->tb);
    s->tb = -1;
}

/* TIME_WAIT ohne Handle braucht keine Puffer mehr (nur noch ACK auf ein
   wiederholtes FIN) - sonst halten kurz hintereinander geoeffnete
   Verbindungen (KINIT, DOMJOIN) 2 s lang alle 16 Bloecke fest */
static void tw_release(struct sock *s)
{
    if (!s->orphan || s->st != TS_TIMEWT)
        return;
    s->tmr = 0;
    blk_put(s->rb);
    s->rb = -1;
    blk_put(s->tb);
    s->tb = -1;
    big_put((int)(s - sk));
    hu_put((int)(s - sk));
}

/* Verbindung zu Ende: Wartende wecken; ohne Handle ganz frei */
static void tcp_closed(int k, unsigned char err)
{
    struct sock *s = &sk[k];
    if (s->st == TS_SYNSENT || s->st == TS_SYNRCVD)
        CNT(NST_TCPFAIL);
    else if (err)
        CNT(NST_TCPRESET);
    s->st = TS_CLOSED;
    if (err && !s->err)
        s->err = err;
    s->tmr = 0;
    if (s->parent >= 0) {               /* nie angenommen: ACCEPT nimmt es */
        int p = s->parent;              /* nur mit FIN, sonst bliebe es    */
        if (!s->rxfin)                  /* fuer immer belegt (Leck bei     */
            sk_free(k);                 /* gefaelschten SYN)               */
        wake(p);
        return;
    }
    if (s->orphan)
        sk_free(k);
    else
        wake(k);
}

static void rtt_sample(struct sock *s, unsigned m)
{
    int e;
    if (!m)
        m = 1;
    if (!s->srtt) {
        s->srtt = m << 3;
        s->rttv = m << 1;
    } else {
        e = (int)m - (int)(s->srtt >> 3);
        s->srtt += e;
        if (e < 0)
            e = -e;
        s->rttv += e - (s->rttv >> 2);
    }
    s->trto = (s->srtt >> 3) + s->rttv;
    if (s->trto < RTO_MIN)
        s->trto = RTO_MIN;
    if (s->trto > RTO_MAX)
        s->trto = RTO_MAX;
}

/* freier Platz (NSOCK = keiner). Sind alle belegt, macht die aelteste
   Verbindung im TIME_WAIT Platz, die schon geschlossen ist: kurz nach
   LOGON standen sonst 2 s lang alle 16 so da, und NET USE scheiterte */
static int sk_slot(void)
{
    int i, b = NSOCK;
    for (i = 0; i < NSOCK; i++) {
        if (!sk[i].used)
            return i;
        if (sk[i].type == SOCK_STREAM && sk[i].orphan && sk[i].st == TS_TIMEWT &&
            (b == NSOCK || (long)(sk[i].tw - sk[b].tw) < 0))
            b = i;
    }
    if (b < NSOCK)
        sk_free(b);
    return b;
}

static int sock_new(void)
{
    int i, a, b;
    i = sk_slot();
    if (i == NSOCK || (a = blk_get()) < 0)
        return -1;
    if ((b = blk_get()) < 0) {
        blk_put(a);
        return -1;
    }
    zero(&sk[i], sizeof(sk[i]));
    sk[i].used = 1;
    sk[i].type = SOCK_STREAM;
    sk[i].rb = (signed char)a;
    sk[i].tb = (signed char)b;
    sk[i].rp = BP(a);
    sk[i].tp = BP(b);
    sk[i].rsz = sk[i].tsz = sk[i].wmax = BLK;
    sk[i].parent = -1;
    sk[i].trto = 300;                   /* 3 s bis zur ersten Messung      */
    sk[i].mss = 536;
    sk[i].cwnd = 2 * 536;
    sk[i].ssthresh = 0x40000UL;
    return i;
}

static unsigned opt_mss(fp t, unsigned hl)
{
    unsigned p = opt_find(t, hl, 2, 4);
    if (!p)
        return 536;
    p = G16(t + p + 2);
    return p < 64 ? 64 : p;             /* winzige MSS: Flut kleiner Segmente */
}

/* Massstab aus dem SYN der Gegenseite; ohne ihn skaliert keiner */
static void opt_ws(struct sock *s, fp t, unsigned hl)
{
    unsigned p = ws_on ? opt_find(t, hl, 3, 3) : 0;
    s->rws = p ? RWS : 0;
    s->sack = opt_find(t, hl, 4, 2) ? 1 : 0;
    s->sws = p ? (t[p + 2] > 14 ? 14 : t[p + 2]) : 0;
}

/* TCP-Segment t (tl Byte), Adressen in rx_s/rx_d */
static void tcp_in(int i, fp t, unsigned tl)
{
    unsigned thl, dlen, sp, dp, k, n, w;
    unsigned long room, u;
    unsigned long seq, ack;
    unsigned char fl, src[16];
    fp d;                               /* Daten                          */
    struct sock *s = 0;
    int si = -1, c;

    CNT(NST_TCPIN);
    if (tl < 20 || l4sum(rx_s, rx_d, 6, t, tl) ||
        (thl = (t[12] >> 4) * 4) < 20 || thl > tl) {
        CNT(NST_TCPINERR);
        return;
    }
    sp = G16(t);
    dp = G16(t + 2);
    seq = G32(t + 4);
    ack = G32(t + 8);
    fl = t[13];
    w = G16(t + 14);
    dlen = tl - thl;
    d = t + thl;
    cpy(src, rx_s, 16);

    for (k = 0; k < NSOCK; k++)         /* Verbindung                      */
        if (sk[k].used && sk[k].type == SOCK_STREAM && sk[k].st > TS_LISTEN &&
            sk[k].lport == dp && sk[k].rport == sp && eq(sk[k].raddr, src, 16)) {
            si = k;
            break;
        }
    if (si < 0 && (fl & (TF_SYN | TF_ACK | TF_RST)) == TF_SYN)
        for (k = 0; k < NSOCK; k++)     /* Listener                        */
            if (sk[k].used && sk[k].type == SOCK_STREAM && sk[k].st == TS_LISTEN &&
                sk[k].lport == dp && fam_ok(&sk[k], src) && lo_ok(&sk[k])) {
                si = k;
                break;
            }
    if (si < 0) {                       /* niemand: Firewall schweigt      */
        if (fw_on && !own16(src))
            fw_drop++;
        else
            tcp_rst_to(i, t, dlen);
        return;
    }
    s = &sk[si];

    if (s->st == TS_LISTEN) {           /* neue Verbindung                 */
        if (!fw_allow(s->prog, FWP_TCP, dp, src, sp, i))
            return;                     /* Lauschen allein oeffnet nichts  */
        for (k = n = c = 0; k < NSOCK; k++) {
            if (sk[k].used && sk[k].parent == si)
                n++;
            if (sk[k].used && sk[k].type == SOCK_STREAM && sk[k].st == TS_SYNRCVD)
                c++;
        }
        if (c >= HALFMAX) {             /* halboffen ueber alle: SYN-Flut. */
            unsigned r = (unsigned)rnd32() % c;      /* Einen zufaellig    */
            syn_drop++;                 /* opfern (wie ein SYN-Cache), sonst */
            for (k = 0; k < NSOCK; k++) /* sperren vier gefaelschte SYN    */
                if (sk[k].used && sk[k].type == SOCK_STREAM &&   /* den Port */
                    sk[k].st == TS_SYNRCVD && !r--) {           /* minutenlang */
                    if (sk[k].parent == si)
                        n--;
                    sk_free(k);
                    break;
                }
        }
        if (n >= s->backlog || (c = sock_new()) < 0)
            return;                     /* voll: Gegenseite versucht es neu */
        s = &sk[c];
        s->fam = sk[si].fam;
        s->task = sk[si].task;
        cpy(s->prog, sk[si].prog, 13);
        s->lport = dp;
        cpy(s->laddr, sk[si].laddr, 16);
        cpy(s->raddr, src, 16);
        s->rport = sp;
        s->parent = (signed char)si;
        CNT(NST_TCPPASSIVE);
        s->irs = s->rcv_nxt = seq + 1;
        s->mss = mss_cap(src, opt_mss(t, thl));
        s->cwnd = 2 * s->mss;
        opt_ws(s, t, thl);
        s->snd_wnd = s->snd_rw = w;     /* im SYN nie skaliert             */
        s->iss = isn_new(s);
        s->snd_una = s->snd_sml = s->iss;
        s->tx_seq = s->iss + 1;
        s->st = TS_SYNRCVD;
        tcp_seg(s, TF_SYN | TF_ACK, s->iss, 0, 0);
        s->snd_nxt = s->snd_max = s->iss + 1;
        tcp_timer_on(s);
        return;
    }

    if (s->st == TS_SYNSENT) {
        if ((fl & TF_ACK) && ack != s->iss + 1) {
            if (!(fl & TF_RST))
                tcp_rst_to(i, t, dlen);
            return;
        }
        if (fl & TF_RST) {
            if (fl & TF_ACK)
                tcp_closed(si, 1);      /* abgelehnt                       */
            return;
        }
        if (!(fl & TF_SYN) || !(fl & TF_ACK))
            return;
        s->irs = s->rcv_nxt = seq + 1;
        s->snd_una = ack;
        opt_ws(s, t, thl);
        s->snd_wnd = s->snd_rw = w;
        s->mss = mss_cap(src, opt_mss(t, thl));
        s->cwnd = 2 * s->mss;
        s->st = TS_EST;
        s->tmr = 0;
        s->retries = 0;
        if (s->rtt_on) {
            rtt_sample(s, (unsigned)now - s->rtt_t);
            s->rtt_on = 0;
        }
        tcp_seg(s, TF_ACK, s->snd_nxt, 0, 0);
        wake(si);
        tcp_output(s, 0);
        return;
    }

    /* synchronisierte Zustaende */
    if (fl & TF_RST) {                  /* RFC 5961: nur genau an rcv_nxt */
        if (seq == s->rcv_nxt)
            tcp_closed(si, 1);
        else if (SEQ_GE(seq, s->rcv_nxt) && SEQ_LE(seq, s->rcv_nxt + rwnd(s)))
            tcp_seg(s, TF_ACK, s->snd_nxt, 0, 0);       /* Challenge-ACK   */
        return;
    }
    if (fl & TF_SYN) {                  /* SYN mitten drin: nur ACK        */
        tcp_seg(s, TF_ACK, s->snd_nxt, 0, 0);
        return;
    }
    if (!(fl & TF_ACK))
        return;
    if (SEQ_LT(seq, s->rcv_nxt)) {      /* schon Gesehenes vorn abschneiden */
        unsigned long skip = s->rcv_nxt - seq;
        if (skip >= dlen + ((fl & TF_FIN) ? 1 : 0)) {
            s->ackp = 2;                /* Wiederholung: ACK erneut        */
            if (dlen)
                CNT(NST_TCPDUP);
            tcp_output(s, 0);
            return;
        }
        d += (unsigned)skip;
        dlen -= (unsigned)skip;
        seq = s->rcv_nxt;
    }

    if (s->st == TS_SYNRCVD) {
        if (ack != s->iss + 1)
            return;
        s->snd_una = ack;
        snd_win(s, w);
        s->st = TS_EST;
        s->tmr = 0;
        s->retries = 0;
        if (s->parent >= 0)
            wake(s->parent);
    }

    /* Unmoegliches (RFC 793, 5961): ein ACK fuer nie Gesendetes oder laengst
       Vergangenes, Daten hinter unserem Fenster (1 mehr: FIN der Gegenseite) */
    if (ack - s->snd_una + 0x100000UL > s->snd_max - s->snd_una + 0x100000UL ||
        seq - s->rcv_nxt > s->rsz - s->ru + 1) {
        s->ackp = 2;
        tcp_output(s, 0);
        return;
    }

    /* ACK verarbeiten */
    k = s->sack && thl > 20 && (fl & TF_ACK) && so_in(s, t, thl);
    if (SEQ_GT(ack, s->snd_una) && SEQ_LE(ack, s->snd_max)) {
        unsigned long acked = ack - s->snd_una;
        if (SEQ_GT(ack, s->tx_seq)) {
            unsigned long d = ack - s->tx_seq;
            if (d > s->tq) {            /* der Rest ist das FIN: bestaetigt, */
                d = s->tq;              /* auch wenn es gerade wiederholt  */
                s->finsent = 1;         /* werden sollte                   */
            }
            s->ts = radd(s->ts, d, s->tsz);
            s->tq -= d;
            s->tx_seq += d;
        }
        s->snd_una = ack;
        for (k = 0; k < s->so.n; )      /* Luecke davor ist zu             */
            if (SEQ_GE(ack, s->so.e[k]) || SEQ_GE(ack, s->so.s[k]))
                oo_del(&s->so, k);
            else
                k++;
        if (s->fr && SEQ_GE(ack, s->rec))
            s->fr = 0;
        if (SEQ_LT(s->snd_nxt, s->snd_una))
            s->snd_nxt = s->snd_una;
        if (SEQ_LT(s->snd_sml, ack))
            s->snd_sml = ack;           /* nachziehen (Umlauf der Nummern) */
        if (s->rtt_on && SEQ_GE(ack, s->rtt_seq)) {
            rtt_sample(s, (unsigned)now - s->rtt_t);
            s->rtt_on = 0;
        }
        if (s->fr && s->cwnd >= s->ssthresh)
            ;                           /* waehrend des Nachsendens nicht  */
        else if (s->cwnd < s->ssthresh) /* langsamer Start                 */
            s->cwnd += acked;           /* wie Linux: ein ACK fuer viele   */
        else if ((s->ca_cnt += acked) >= s->cwnd) {
            s->ca_cnt -= s->cwnd;
            s->cwnd += s->mss;
        }
        if (s->cwnd > (s->hut ? HU_TX(s->hut) : 32768UL))
            s->cwnd = s->hut ? HU_TX(s->hut) : 32768UL;
        s->retries = 0;
        s->dupacks = 0;
        s->tmr = s->snd_una == s->snd_max ? 0 : now + s->trto;
        wake(si);                       /* Platz im Sendepuffer            */
    } else if (ack == s->snd_una && !dlen && s->snd_max != s->snd_una &&
               (k || w == s->snd_rw) && !(fl & TF_FIN)) {
        if (++s->dupacks >= 3 && !s->fr) {  /* schnelle Wiederholung       */
            CNT(NST_TCPFASTRET);
            s->fr = 1;                  /* je Fenster nur einmal           */
            s->rec = s->snd_max;
            s->res = s->snd_una;
            u = (s->snd_max - s->snd_una) >> 1;
            u += u >> 2;                /* auf 5/8, Cubic nimmt 0,7        */
            s->ssthresh = u > 2 * s->mss ? u : 2 * s->mss;
            s->cwnd = s->ssthresh;
            s->snd_nxt = s->snd_una;
            s->finsent = 0;
            s->rtt_on = 0;
        }
    }
    if (SEQ_GE(ack, s->snd_una)) {
        if (!w) {                       /* Fenster zu, aber die Gegenseite */
            if (!s->orphan)             /* lebt: nicht aufgeben (RFC 1122) */
                s->retries = 0;
        } else if (!s->snd_wnd && s->st >= TS_EST && s->snd_max != s->snd_una) {
            s->snd_nxt = s->snd_una;    /* wieder offen: die Probe hat sie */
            if (s->finsent && SEQ_LE(s->snd_nxt, s->tx_seq + s->tq))
                s->finsent = 0;         /* verworfen, also neu und gleich, */
            s->dupacks = 0;             /* nicht erst nach der (bis 60 s   */
            s->rtt_on = 0;              /* gewachsenen) Frist              */
            s->trto = s->srtt ? (s->srtt >> 3) + s->rttv : 300;
            if (s->trto < RTO_MIN)
                s->trto = RTO_MIN;
            s->tmr = now + s->trto;
        }
        snd_win(s, w);
    }

    if (s->finsent && s->snd_una == s->snd_max) {   /* unser FIN ist da  */
        if (s->st == TS_FINW1)
            s->st = TS_FINW2, s->tw = s->orphan ? now + 6000 : 0;
        else if (s->st == TS_CLOSING)
            s->st = TS_TIMEWT, s->tw = now + 200, tw_release(s);
        else if (s->st == TS_LASTACK) {
            tcp_closed(si, 0);
            return;
        }
    }

    /* Daten und FIN */
    if ((dlen || (fl & TF_FIN)) &&
        (s->st == TS_EST || s->st == TS_FINW1 || s->st == TS_FINW2)) {
        if (seq != s->rcv_nxt) {        /* Luecke: ACK fuer das Erwartete  */
            unsigned long o = seq - s->rcv_nxt;
            s->ackp = 2;
            room = s->rsz - s->ru;
            if (o < room && dlen && !s->orphan) {   /* Daten aufheben      */
                n = room - o < dlen ? (unsigned)(room - o) : dlen;
                if (!s->oo.n) {
                    if (s->sack && s->hu && HU_C(s->hu) == HU_N)
                        ;               /* Ring gross, SACK fuellt gezielt */
                    else if (s->hu && s->wmax <= 0x20000UL)
                        s->wmax = 0x10000UL;    /* im WLAN zu wenig, wenn */
                    else if (s->wmax > 2 * BLK) /* noch kleiner           */
                        s->wmax >>= 1;
                    else
                        s->wmax = BLK;
                }
                if (oo_add(&s->oo, seq, seq + n)) {
                    CNT(NST_TCPOOO);
                    rx_move(s, radd(s->rh, o, s->rsz), d, n, 1);
                }
            }
        } else {
            room = s->rsz - s->ru;
            n = dlen < room ? dlen : (unsigned)room;
            if (s->orphan)
                n = dlen;               /* niemand liest mehr: verwerfen   */
            else if (n) {
                rx_move(s, s->rh, d, n, 1);
                s->rh = radd(s->rh, n, s->rsz);
                s->ru += n;
                s->rcnt += n;
                if (s->wmax < s->rsz)   /* geht gut: langsam wieder mehr   */
                    s->wmax += n >> 3;
            }
            s->rcv_nxt += n;
            if (n)                      /* jedes zweite sofort; liegt der */
                s->ackp = !s->ackp ? 1 :        /* naechste Rahmen schon  */
                          rx_more && ++s->ackd < (s->hu ? 44 : 14) ? 3 : 2;
            if (!s->ack_t)
                s->ack_t = now + 20;
            for (k = 0; k < s->oo.n; )
                if (SEQ_GE(s->rcv_nxt, s->oo.s[k])) {
                    u = s->oo.e[k];
                    if (SEQ_GT(u, s->rcv_nxt) && !s->orphan) {  /* Luecke  */
                        s->rh = radd(s->rh, u - s->rcv_nxt, s->rsz); /* zu */
                        s->ru += u - s->rcv_nxt;
                        s->rcv_nxt = u;
                    }
                    oo_del(&s->oo, k);
                    s->ackp = 2;
                    k = 0;              /* die naechste kann angrenzen     */
                } else
                    k++;
            if ((fl & TF_FIN) && s->rcv_nxt == seq + dlen) {
                s->rcv_nxt++;
                s->rxfin = 1;
                s->ackp = 2;
                if (s->st == TS_EST)
                    s->st = TS_CLOSEWT;
                else if (s->st == TS_FINW1)
                    s->st = TS_CLOSING;
                else {
                    s->st = TS_TIMEWT;
                    s->tw = now + 200;
                    tw_release(s);
                }
            }
            if (n < dlen)
                s->ackp = 2;            /* Fenster voll                    */
            wake(si);
        }
    }
    tcp_output(s, 0);
}

/* Ende eines Schubs von Rahmen: aufgeschobene ACKs */
static void tcp_acks(void)
{
    int k;
    for (k = 0; k < NSOCK; k++)
        if (sk[k].used && sk[k].type == SOCK_STREAM && sk[k].ackp == 3) {
            sk[k].ackp = 2;
            tcp_output(&sk[k], 0);
        }
}

/* je Takt: Wiederholung, verzoegertes ACK, Zeitgrenzen */
static void tcp_tick(void)
{
    int k;
    struct sock *s;
    unsigned long n;
    for (k = 0; k < NSOCK; k++) {
        s = &sk[k];
        if (!s->used || s->type != SOCK_STREAM || s->st <= TS_LISTEN)
            continue;
        if ((s->st == TS_TIMEWT || s->st == TS_FINW2) && s->tw && now >= s->tw) {
            tcp_closed(k, 0);
            continue;
        }
        if (s->ackp && s->ack_t && now >= s->ack_t) {
            s->ack_t = 0;
            CNT(NST_TCPDELACK);
            tcp_seg(s, TF_ACK, s->snd_nxt, 0, 0);
        }
        if (!s->tmr || now < s->tmr)
            continue;
        s->tmr = 0;
        if (++s->retries > (s->st == TS_SYNRCVD ? 3 : s->st < TS_EST ? 6 : 10)) {
            if (s->st >= TS_EST)
                tcp_seg(s, TF_RST | TF_ACK, s->snd_nxt, 0, 0);
            tcp_closed(k, 2);           /* Gegenseite antwortet nicht      */
            continue;
        }
        nst[s->st >= TS_EST && !s->snd_wnd ? NST_TCPPROBE : NST_TCPTIMEOUT]++;
        s->trto = s->trto < RTO_MAX / 2 ? s->trto << 1 : RTO_MAX;
        s->rtt_on = 0;
        if (s->st == TS_SYNSENT) {
            tcp_seg(s, TF_SYN, s->iss, 0, 0);
            tcp_timer_on(s);
            continue;
        }
        if (s->st == TS_SYNRCVD) {
            tcp_seg(s, TF_SYN | TF_ACK, s->iss, 0, 0);
            tcp_timer_on(s);
            continue;
        }
        n = (s->snd_max - s->snd_una) >> 1;
        s->ssthresh = n > 2 * s->mss ? n : 2 * s->mss;
        s->cwnd = s->mss;
        s->fr = 0;
        if (s->retries > 1)             /* vielleicht doch verworfen       */
            s->so.n = 0;
        s->snd_nxt = s->snd_una;        /* Go-back-N                       */
        if (s->finsent && SEQ_LE(s->snd_nxt, s->tx_seq + s->tq))
            s->finsent = 0;
        tcp_output(s, 1);
        tcp_timer_on(s);
    }
}

/* ---- Aufrufe der Programme -------------------------------------------- */
static unsigned tcp_connect(int k, unsigned ms)
{
    struct sock *s = &sk[k];
    unsigned t0 = ticks(), r;
    if (!fw_out(s->prog, FWP_TCP, s->rport, s->raddr))
        return FAPI_ERR_DENIED;         /* Firewall ausgehend              */
    {
        unsigned char src[16];
        if (route_any(s->raddr, src) < 0)
            return FAPI_ERR_NONET;
    }
    if (!s->lport && !(s->lport = port_new(SOCK_STREAM)))
        return FAPI_ERR_FULL;
    CNT(NST_TCPACTIVE);
    s->rexm = 0;
    s->err = s->retries = s->rxfin = 0; /* zweiter Versuch am selben Socket */
    s->trto = 300;
    s->iss = isn_new(s);
    s->snd_una = s->snd_sml = s->iss;
    s->snd_nxt = s->snd_max = s->iss + 1;
    s->tx_seq = s->iss + 1;
    s->snd_wnd = 1;
    s->st = TS_SYNSENT;
    s->rtt_on = 1;
    s->rtt_t = (unsigned)ticks();
    tcp_seg(s, TF_SYN, s->iss, 0, 0);
    tcp_timer_on(s);
    if (s->flags & SF_NB)
        return FAPI_ERR_AGAIN;
    if (!ms)
        ms = 30000;
    for (;;) {
        if (s->st == TS_EST || s->st == TS_CLOSEWT)
            return 0;
        if (s->st == TS_CLOSED)
            return s->err == 2 ? FAPI_ERR_TIMEOUT : FAPI_ERR_RESET;
        cli();
        if (s->st == TS_SYNSENT) {
            if ((r = sk_wait(k, ms, t0)) != 0) {
                sti();
                s->st = TS_CLOSED;
                s->tmr = 0;
                return r;
            }
        } else
            sti();
    }
}

static unsigned tcp_accept(int k, unsigned ms, struct fapi_sockaddr __far *from)
{
    unsigned t0 = ticks(), r;
    int c;
    if (sk[k].st != TS_LISTEN)
        return FAPI_ERROR;
    if (!ms)
        ms = sk[k].rto;
    for (;;) {
        if (!sk[k].used || sk[k].st != TS_LISTEN)
            return FAPI_ERR_RESET;
        for (c = 0; c < NSOCK; c++)
            if (sk[c].used && sk[c].parent == k &&
                (sk[c].st >= TS_EST || (sk[c].st == TS_CLOSED && sk[c].rxfin)))
                break;
        if (c < NSOCK)
            break;
        if (sk[k].flags & SF_NB)
            return FAPI_ERR_AGAIN;
        cli();
        if ((r = sk_wait(k, ms, t0)) != 0) {
            sti();
            return r;
        }
    }
    sk[c].parent = -1;
    if (from)
        sa_put(from, sk[c].fam, sk[c].raddr, sk[c].rport);
    return c;
}

static unsigned tcp_put(int k, unsigned usel, unsigned buf, unsigned len)
{
    struct sock *s = &sk[k];
    const unsigned char __far *src;
    unsigned done = 0, n, t0 = ticks(), r;
    if (!len)
        return 0;
    if (!(src = uptr(usel, buf, len)))
        return FAPI_ERROR;
    while (done < len) {
        if (s->st != TS_EST && s->st != TS_CLOSEWT)
            return done ? done : (s->err == 2 ? FAPI_ERR_TIMEOUT : FAPI_ERR_RESET);
        if (s->finq || (s->flags & SF_NOWR))
            return done ? done : FAPI_ERR_RESET;
        if (s->tcnt >= BIG_AT && s->tsz == BLK) {
            r = big_get(k);             /* kann warten: danach neu pruefen */
            if (r && s->st >= TS_EST)
                tx_grow(s, MK_FP(r, BIG_RX), BIG_TX, 0);
            s->tcnt = 0;                /* sonst erst spaeter noch einmal  */
            continue;
        }
        if (s->tcnt >= HU_AT && s->tsz == BIG_TX && s->rws) {
            r = hu_get(k);
            if (r && s->st >= TS_EST)
                tx_grow(s, MK_FP(hu_sel[r - 1][HU_N], 0), HU_TX(r), (unsigned char)r);
            s->tcnt = 0;
            continue;
        }
        n = s->tsz - s->tq > 0xFFFFUL ? 0xFFFF : (unsigned)(s->tsz - s->tq);
        /* nicht blockierend: kurze Stuecke ganz oder gar nicht. Programme
           fuer Windows rechnen nicht mit einem halben Satz (Monopoly) */
        if (!n || ((s->flags & SF_NB) && !done && len <= TX_LOW && n < len)) {
            if (s->flags & SF_NB)
                return done ? done : FAPI_ERR_AGAIN;
            cli();
            if (s->tq == s->tsz) {
                if ((r = sk_wait(k, 0, t0)) != 0) {
                    sti();
                    return done ? done : r;
                }
            } else
                sti();
            continue;
        }
        if (n > len - done)
            n = len - done;
        tx_move(s, radd(s->ts, s->tq, s->tsz), (fp)src + done, n, 1);
        s->tq += n;
        s->tcnt += n;
        done += n;
        s->more = done < len;
        tcp_output(s, 0);
    }
    return done;
}

static unsigned tcp_send(int k, unsigned usel, unsigned buf, unsigned len)
{
    unsigned r = tcp_put(k, usel, buf, len);
    if (sk[k].more) {                   /* abgebrochen: was da ist, geht   */
        sk[k].more = 0;
        tcp_output(&sk[k], 0);
    }
    return r;
}

static unsigned tcp_recv(int k, unsigned usel, unsigned buf, unsigned len, unsigned flags,
                         unsigned ms)
{
    struct sock *s = &sk[k];
    unsigned char __far *dst;
    unsigned n, t0 = ticks(), r;
    unsigned long old;
    if (!len)
        return 0;
    if (!(dst = uptr(usel, buf, len)))
        return FAPI_ERROR;
    if (!ms)
        ms = s->rto;
    for (;;) {
        if (s->ru)
            break;
        if (s->rxfin || (s->flags & SF_NORD))
            return 0;                   /* Gegenseite hat geschlossen      */
        if (s->st == TS_CLOSED || s->st == TS_SYNSENT || s->st == TS_LISTEN)
            return s->err == 2 ? FAPI_ERR_TIMEOUT : s->err ? FAPI_ERR_RESET : FAPI_ERROR;
        if (s->flags & SF_NB)
            return FAPI_ERR_AGAIN;
        cli();
        if (!s->ru && !s->rxfin && s->st != TS_CLOSED) {
            if ((r = sk_wait(k, ms, t0)) != 0) {
                sti();
                return r;
            }
        } else
            sti();
    }
    old = rwnd(s);
    n = s->ru < len ? (unsigned)s->ru : len;
    rx_move(s, s->rt, dst, n, 0);
    if (!(flags & MSG_PEEK)) {
        s->rt = radd(s->rt, n, s->rsz);
        s->ru -= n;
        if (s->rcnt >= BIG_AT && s->rsz == BLK && s->st == TS_EST) {
            r = big_get(k);             /* kann warten: danach neu pruefen */
            if (r && s->st == TS_EST)
                rx_grow(s, MK_FP(r, 0), BIG_RX, 0);
            s->rcnt = 0;
        } else if (s->rcnt >= HU_AT && s->rsz == BIG_RX && s->rws && s->st == TS_EST) {
            r = hu_get(k);              /* noch groesser                   */
            if (r && s->st == TS_EST)
                rx_grow(s, MK_FP(hu_sel[r - 1][0], 0), HU_RX(r), (unsigned char)r);
            s->rcnt = 0;
        }
        /* Fenster melden: wieder offen, oder seit dem letzten Mal um 12 KB
           (grosser Ring: ein Achtel) gewachsen, sonst wartet die Gegenseite
           auf das naechste ACK. In einer VM kostet jedes Senden um 30 us  */
        if (s->st >= TS_EST && ((old < s->mss && rwnd(s) >= s->mss) ||
            (s->rsz != BLK && (long)(s->rcv_nxt + rwnd(s) - s->adv) >=
                                 (s->hu ? (long)(s->rsz >> 3) : 12288L)))) {
            s->ackp = 2;                /* Fenster wieder offen melden     */
            tcp_output(s, 0);
        }
    }
    return n;
}

/* Handle geschlossen oder SHUTDOWN schreiben: FIN hinter die Daten */
static void tcp_fin(struct sock *s)
{
    if (s->st == TS_EST)
        s->st = TS_FINW1;
    else if (s->st == TS_CLOSEWT)
        s->st = TS_LASTACK;
    else
        return;
    s->finq = 1;
    tcp_output(s, 0);
}

static void tcp_close(int k)
{
    struct sock *s = &sk[k];
    int c;
    if (s->st == TS_LISTEN) {           /* nicht angenommene mit RST weg   */
        for (c = 0; c < NSOCK; c++)
            if (sk[c].used && sk[c].parent == k) {
                if (sk[c].st >= TS_SYNRCVD)
                    tcp_seg(&sk[c], TF_RST | TF_ACK, sk[c].snd_nxt, 0, 0);
                sk_free(c);
            }
        sk_free(k);
        return;
    }
    if (s->st == TS_CLOSED || s->st == TS_SYNSENT || s->st == TS_SYNRCVD) {
        if (s->st == TS_SYNRCVD)
            tcp_seg(s, TF_RST | TF_ACK, s->snd_nxt, 0, 0);
        sk_free(k);
        return;
    }
    s->orphan = 1;
    if (s->ru && (s->st == TS_EST || s->st == TS_CLOSEWT)) {
        tcp_seg(s, TF_RST | TF_ACK, s->snd_nxt, 0, 0);  /* Ungelesenes: Abbruch */
        sk_free(k);
        return;
    }
    if (s->st == TS_EST || s->st == TS_CLOSEWT)
        tcp_fin(s);
    if (s->st == TS_FINW2 || s->st == TS_FINW1)
        s->tw = now + 6000;
    tw_release(s);
}
