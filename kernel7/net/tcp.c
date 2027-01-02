/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - TCP (RFC 9293), rufen und angerufen werden
 *
 * Mit: Staukontrolle und schnelle Wiederholung (RFC 5681, 6582), Zeitmessung
 * (RFC 6298), Nagle nach Minshall, verzoegerte Quittungen, Schutz vor untergeschobenen
 * RST und SYN (RFC 5961), Fensterskalierung (RFC 7323). Ohne: SACK, Zeitstempel.
 * Pakete gehen ohne DF hinaus: die
 * Pfad-MTU ist Sache der Router.
 *
 * Alles unter net_lock. tcp_end gibt nie etwas frei, das macht tcp_run:
 * wer sie ruft, darf s noch anfassen. */
#include "net.h"

#define F_FIN   1
#define F_SYN   2
#define F_RST   4
#define F_PSH   8
#define F_ACK   16

#define MSS     1460
#define RTO_MIN 200
#define RTO_MAX 60000
#define DELACK  40

static uint32_t at(uint32_t ms)         /* 0 heisst "laeuft nicht" */
{
    uint32_t t = net_ms + ms;
    t += !t;
    net_at(t);
    return t;
}

static uint32_t min(uint32_t a, uint32_t b) { return a < b ? a : b; }

/* --- Senden ------------------------------------------------------------- */

/* Kopf bei b ausfuellen und abschicken; Optionen und Daten liegen schon */
static void put_seg(const struct route *r, const struct ipaddr *dst, uint8_t *b,
                    uint32_t ports, uint32_t seq, uint32_t ack, uint32_t flags,
                    uint32_t win, uint32_t hl, uint32_t len)
{
    struct ipaddr src = from_v4(r->src);
    S32(b, ports);
    S32(b + 4, seq);
    S32(b + 8, flags & F_ACK ? ack : 0);
    S32(b + 12, hl << 26 | flags << 16 | win);
    S32(b + 16, 0);
    *(uint16_t *)(b + 16) = l4_sum(&src, dst, 6, b, hl + len);
    ip_send(r, 6, hl + len, 64);
}

/* 1 = abgeschickt; 0 = Karte voll oder kein Weg */
static int seg(struct sock *s, uint32_t seq, uint32_t len, uint32_t flags)
{
    struct tcb *t = s->t;
    struct route r;
    uint32_t hl = !(flags & F_SYN) ? 20 : t->ws_ok ? 28 : 24, w, gain;
    uint8_t *b;

    if (ip_route(&s->raddr, s->only, &r) || !(b = ip_buf(&r)))
        return 0;
    if (flags & F_SYN)
        S32(b + 20, 0x02040000UL | MSS);
    if (hl == 28)
        S32(b + 24, 0x01030300UL | t->ws_me);
    if (len && ring_get(&t->tx, seq, b + hl, len, 0))
        return 0;
    /* Fenster nur in groesseren Schritten oeffnen und nie zuruecknehmen */
    gain = t->rd + t->rmax - t->adv;
    if ((int32_t)gain >= (int32_t)min(MSS, t->rmax / 2))
        t->adv += gain;
    /* sein FIN darf hinter dem zugesagten Ende liegen */
    w = BEFORE(t->adv, t->rcv_nxt) ? 0 : t->adv - t->rcv_nxt;
    put_seg(&r, &s->raddr, b, (uint32_t)s->lport << 16 | s->rport, seq,
            t->rcv_nxt, flags, flags & F_SYN ? min(t->rmax, 0xFFFF) :
            w >> t->ws_me, hl, len);
    if (flags & F_ACK) {
        t->acks = t->acknow = 0;
        t->t_ack = 0;
    }
    return 1;
}

static void out(struct sock *s, int probe)
{
    struct tcb *t = s->t;
    if (t->st < TS_EST)
        return;
    for (;;) {
        uint32_t off = t->snd_nxt - t->snd_una, wnd = min(t->snd_wnd, t->cwnd);
        uint32_t left = BEFORE(t->snd_nxt, t->tx_end) ? t->tx_end - t->snd_nxt : 0;
        uint32_t len, fin;

        wnd = wnd > off ? wnd - off : 0;
        if (probe && !wnd)
            wnd = 1;
        len = min(min(left, t->mss), wnd);
        fin = t->finq && len == left && !BEFORE(t->tx_end, t->snd_nxt);
        /* Nagle nach Minshall: ein kurzes Stueck wartet nur, wenn schon eines
         * unterwegs ist oder sock_send noch mehr bringt. Auf volle davor zu
         * warten kostet je Auftrag die 40 ms, um die der Server sein ACK
         * verzoegert (COPY auf ein Netzlaufwerk). */
        if (!fin && (!len || (len < t->mss && off && !probe &&
                              (len < left || t->more || BEFORE(t->snd_una, t->small)))))
            break;
        if (!seg(s, t->snd_nxt, len, F_ACK | (fin ? F_FIN : 0) |
                                     (len && len == left ? F_PSH : 0))) {
            if (!t->t_rto)
                t->t_rto = at(t->rto);
            return;                     /* tcp_run kommt wieder */
        }
        probe = 0;
        if (!t->rtt_on && !BEFORE(t->snd_nxt, t->snd_max)) {
            t->rtt_on = 1;
            t->rtt_seq = t->snd_nxt + len + fin;
            t->rtt_t = net_ms;
        }
        t->snd_nxt += len + fin;
        if (len < t->mss && !t->more)   /* mitten im Aufruf zaehlt nicht */
            t->small = t->snd_nxt;
        if (BEFORE(t->snd_max, t->snd_nxt))
            t->snd_max = t->snd_nxt;
        if (!t->t_rto)
            t->t_rto = at(t->rto);
    }
    /* Fenster zu, nichts unterwegs: nach der Frist mit einem Byte anklopfen */
    if (!t->t_rto && t->snd_una == t->snd_max && BEFORE(t->snd_una, t->tx_end))
        t->t_rto = at(t->rto);
    if (t->acknow)
        seg(s, t->snd_nxt, 0, F_ACK);
}

void tcp_output(struct sock *s) { out(s, 0); }

static void rst(struct ippkt *p, uint32_t ports, uint32_t seq, uint32_t ack,
                uint32_t flags)
{
    struct route r;
    uint8_t *b;
    if (ip_route(&p->src, 0, &r) || !(b = ip_buf(&r)))
        return;
    r.src = swap32(p->dst.w[3]);
    put_seg(&r, &p->src, b, ports, seq, ack, flags, 0, 20, 0);
}

/* das aelteste Unbestaetigte noch einmal, aber nichts, was noch nie hinausging:
 * eine Quittung hinter snd_max verwirft tcp_in */
static void resend(struct sock *s)
{
    struct tcb *t = s->t;
    int fin = BEFORE(t->tx_end, t->snd_max);    /* unser FIN war schon dabei */
    uint32_t n = (fin ? t->tx_end : t->snd_max) - t->snd_una, len = min(n, t->mss);
    t->rtt_on = 0;                      /* Karn: nicht mehr zuzuordnen */
    seg(s, t->snd_una, len, F_ACK | (len == n && fin ? F_FIN : 0));
}

/* --- Zustand ------------------------------------------------------------ */

void tcp_end(struct sock *s, int32_t err)
{
    struct tcb *t = s->t;
    t->st = TS_CLOSED;
    t->t_rto = t->t_ack = t->t_end = 0;
    if (!s->err)
        s->err = err;
    if (s->parent)                      /* den Anruf nahm noch niemand an */
        t->orphan = 1;
    sock_wake(s);
    if (t->orphan)
        net_at(net_ms);                 /* tcp_run gibt ihn frei */
}

static void syn(struct sock *s)
{
    struct tcb *t = s->t;
    seg(s, t->snd_una, 0, t->st == TS_SYNRCVD ? F_SYN | F_ACK : F_SYN);
    t->t_rto = at(t->rto);
}

static void timewait(struct sock *s)
{
    s->t->st = TS_TIMEWT;
    s->t->t_rto = 0;
    s->t->t_end = at(2000);             /* statt 2 MSL: der Port ist zufaellig */
}

/* Faktor zum Fenster, oder das Fenster passend dazu, dass es keinen gibt */
static void fit(struct tcb *t)
{
    if (!t->ws_ok) {
        t->rmax = min(t->rmax, 61440);
        t->ws_me = t->ws_he = 0;
    }
    while (t->rmax >> t->ws_me > 0xFFFF)
        t->ws_me++;
}

/* erstes Paket: SYN, vom Angerufenen mit ACK */
static void start(struct sock *s, const struct netif *n, uint8_t st)
{
    struct tcb *t = s->t;
    t->rmax = min(RING_BYTES(&t->rx), n->win);
    t->tmax = min(RING_BYTES(&t->tx), t->tx.mask > 15 ? 0x40000 : 32768);
    if (pmem_total_pages() < 2048)
        t->rmax = t->tmax = min(t->rmax, 16384);
    if (st == TS_SYNSENT)               /* wir bieten sie an */
        t->ws_ok = 1;
    fit(t);
    t->cwnd = 3 * MSS;
    t->ssthresh = 0x40000;
    t->rto = 1000;
    t->snd_una = t->snd_nxt = rnd32();
    t->snd_max = t->tx_end = t->snd_una + 1;
    t->st = st;
    t->adv = t->rd + (st == TS_SYNRCVD ? min(t->rmax, 0xFFFF) : 0);
    syn(s);
    t->rtt_t = net_ms;
}

int32_t tcp_connect(struct sock *s)
{
    struct route r;
    int32_t e = ip_route(&s->raddr, s->only, &r);

    if (e) {
        s->conn = 0;
        return e;
    }
    start(s, r.n, TS_SYNSENT);
    return 0;
}

void tcp_read(struct sock *s, uint32_t n)
{
    struct tcb *t = s->t;
    ring_drop(&t->rx, t->rd, t->rd + n);
    t->rd += n;
    if (t->rd + t->rmax - t->adv >= t->rmax / 4 && !t->rxfin &&
        t->st != TS_CLOSED) {
        t->acknow = 1;                  /* wieder Platz */
        tcp_output(s);
    }
    sock_wake(s);
}

void tcp_fin(struct sock *s)
{
    struct tcb *t = s->t;
    if (t->finq)
        return;
    t->finq = 1;
    t->st = t->st == TS_CLOSEWT ? TS_LASTACK : TS_FINW1;
    tcp_output(s);
    sock_wake(s);
}

void tcp_close(struct sock *s)
{
    struct tcb *t = s->t;
    t->orphan = 1;
    if (t->st == TS_SYNSENT || t->rcv_nxt - t->rd - t->rxfin) {
        if (t->st != TS_SYNSENT)        /* er soll wissen, dass etwas fehlt */
            seg(s, t->snd_nxt, 0, F_ACK | F_RST);
        tcp_end(s, 0);
        return;
    }
    tcp_fin(s);
    if (t->st != TS_TIMEWT)
        t->t_end = at(60000);
}

/* --- Empfangen ---------------------------------------------------------- */

static void rtt(struct tcb *t, uint32_t m)
{
    if (!t->srtt) {
        t->srtt = m << 3;               /* mal 8 bzw. 4, wie bei Jacobson */
        t->rttv = m << 1;
    } else {
        int32_t d = (int32_t)(m - (t->srtt >> 3));
        t->srtt += (uint32_t)d;
        if (d < 0)
            d = -d;
        t->rttv += (uint32_t)(d - (int32_t)(t->rttv >> 2));
    }
    t->srtt += !t->srtt;
}
static void set_rto(struct tcb *t)
{
    if (t->srtt) {
        t->rto = (t->srtt >> 3) + t->rttv;
        if (t->rto < RTO_MIN)
            t->rto = RTO_MIN;
        if (t->rto > RTO_MAX)
            t->rto = RTO_MAX;
    }
}

static void take_ack(struct sock *s, uint32_t seq, uint32_t ack, uint32_t win,
                     uint32_t len)
{
    struct tcb *t = s->t;
    uint32_t n = ack - t->snd_una, old = t->snd_wnd;

    if (BEFORE(t->wl1, seq) || (t->wl1 == seq && !BEFORE(ack, t->wl2))) {
        t->snd_wnd = win;
        t->wl1 = seq;
        t->wl2 = ack;
    }
    if (BEFORE(ack, t->snd_una))
        return;
    t->retries = 0;                     /* er lebt */
    if (!n && !old && t->snd_wnd && t->snd_una != t->snd_max) {
        /* Fenster wieder offen: was am geschlossenen verworfen wurde, gleich noch
         * einmal, nicht erst nach der lang gewordenen Frist */
        set_rto(t);
        t->snd_nxt = t->snd_una;
        t->dup = 0;
        t->rtt_on = 0;
        t->t_rto = 0;
        return;
    }
    if (!n) {
        if (len || t->snd_una == t->snd_max || win != old || !win)
            return;
        if (++t->dup < 3)
            return;
        if (!t->recov) {
            t->recov = 1;
            t->recover = t->snd_max;
            t->ssthresh = (t->snd_max - t->snd_una) / 2;
            if (t->ssthresh < 2 * t->mss)
                t->ssthresh = 2 * t->mss;
            t->cwnd = t->ssthresh + 3 * t->mss;
            resend(s);
        } else
            t->cwnd += t->mss;
        return;
    }
    t->dup = 0;
    if (t->rtt_on && !BEFORE(ack, t->rtt_seq)) {
        rtt(t, net_ms - t->rtt_t);
        t->rtt_on = 0;
    }
    set_rto(t);
    ring_drop(&t->tx, t->snd_una, BEFORE(t->tx_end, ack) ? t->tx_end : ack);
    t->snd_una = ack;
    if (BEFORE(t->snd_nxt, ack))
        t->snd_nxt = ack;
    if (BEFORE(t->small, ack))
        t->small = ack;
    if (t->recov && BEFORE(ack, t->recover)) {
        resend(s);                      /* die naechste Luecke */
        t->cwnd = (t->cwnd > n ? t->cwnd - n : 0) + t->mss;
    } else if (t->recov) {
        t->recov = 0;
        t->cwnd = t->ssthresh;
    } else if (t->cwnd < t->ssthresh)
        t->cwnd += min(n, 2 * t->mss);
    else if ((t->ca += n) >= t->cwnd) {
        t->ca -= t->cwnd;
        t->cwnd += t->mss;
    }
    if (t->cwnd > 0x40000)
        t->cwnd = 0x40000;
    t->t_rto = ack == t->snd_max ? 0 : at(t->rto);
    if (t->finq && ack == t->tx_end + 1) {      /* unser FIN ist da */
        if (t->st == TS_FINW1)
            t->st = TS_FINW2;
        else if (t->st == TS_CLOSING)
            timewait(s);
        else if (t->st == TS_LASTACK)
            tcp_end(s, 0);
    }
}

/* Stueck hinter einer Luecke vermerken; 0 = kein Platz, verwerfen */
static int note_gap(struct tcb *t, uint32_t lo, uint32_t hi)
{
    unsigned i;
    for (i = 0; i < t->nooo;) {
        if (BEFORE(hi, t->ooo[i].lo) || BEFORE(t->ooo[i].hi, lo)) {
            i++;
            continue;
        }
        if (BEFORE(t->ooo[i].lo, lo))   /* beruehrt sich: zusammenlegen */
            lo = t->ooo[i].lo;
        if (BEFORE(hi, t->ooo[i].hi))
            hi = t->ooo[i].hi;
        t->ooo[i] = t->ooo[--t->nooo];
    }
    if (t->nooo == 4)
        return 0;
    t->ooo[t->nooo].lo = lo;
    t->ooo[t->nooo++].hi = hi;
    return 1;
}

static void take_data(struct sock *s, uint32_t seq, const uint8_t *d,
                      uint32_t len, uint32_t fin)
{
    struct tcb *t = s->t;
    uint32_t n = t->rcv_nxt - seq;      /* vorn schon da */
    unsigned i;

    if (BEFORE(seq, t->rcv_nxt)) {
        if (n > len) {                  /* alles alt */
            t->acknow = 1;
            return;
        }
        t->acknow = 1;
        seq += n;
        d += n;
        len -= n;
    }
    if (BEFORE(t->adv, seq + len)) {    /* hinten zu viel */
        len = t->adv - seq;
        fin = 0;
        t->acknow = 1;
    }
    if (fin && !t->has_fin) {
        t->has_fin = 1;
        t->fin_at = seq + len;
    }
    if (seq != t->rcv_nxt) {
        if (len && !ring_put(&t->rx, seq, d, len, 0))
            note_gap(t, seq, seq + len);
        seg(s, t->snd_nxt, 0, F_ACK);   /* jedes zaehlt: dreimal dieselbe */
        return;                         /* heisst "schick es noch einmal" */
    }
    if (len) {
        if (ring_put(&t->rx, seq, d, len, 0)) {
            t->has_fin = 0;             /* kein Speicher: kommt wieder */
            return;
        }
        t->rcv_nxt += len;
        t->acks++;
        for (i = 0; i < t->nooo;) {
            if (BEFORE(t->rcv_nxt, t->ooo[i].lo)) {
                i++;
                continue;
            }
            if (BEFORE(t->rcv_nxt, t->ooo[i].hi))
                t->rcv_nxt = t->ooo[i].hi;
            t->ooo[i] = t->ooo[--t->nooo];
            t->acknow = 1;
            i = 0;
        }
        if (!t->t_ack)
            t->t_ack = at(DELACK);
    }
    if (t->has_fin && t->rcv_nxt == t->fin_at && !t->rxfin) {
        t->rcv_nxt++;
        t->rxfin = 1;
        t->acknow = 1;
        if (t->st == TS_EST)
            t->st = TS_CLOSEWT;
        else if (t->st == TS_FINW1)
            t->st = TS_CLOSING;
        else if (t->st == TS_FINW2)
            timewait(s);
    }
}

/* Optionen im SYN der Gegenseite */
static void options(struct tcb *t, const struct ippkt *p, uint32_t hl)
{
    uint32_t i, m = 536;
    t->ws_ok = 0;
    for (i = 20; i + 1 < hl && p->d[i]; i += p->d[i] == 1 ? 1 : p->d[i + 1]) {
        if (p->d[i] == 1)
            continue;
        if (p->d[i + 1] < 2)
            break;
        if (p->d[i] == 2 && p->d[i + 1] == 4 && i + 4 <= hl)
            m = N16(p->d + i + 2);
        if (p->d[i] == 3 && p->d[i + 1] == 3 && i + 3 <= hl) {
            t->ws_ok = 1;
            t->ws_he = p->d[i + 2] > 14 ? 14 : p->d[i + 2];
        }
    }
    t->mss = m < 88 ? 88 : min(m, MSS);
}

/* Beide Seiten kennen ihre Nummern */
static void established(struct sock *s, struct ippkt *p, uint32_t seq, uint32_t ack)
{
    struct tcb *t = s->t;
    t->cwnd = 3 * t->mss;
    if (!t->retries)
        rtt(t, net_ms - t->rtt_t);
    set_rto(t);
    t->retries = 0;
    t->snd_una = t->snd_nxt = t->snd_max = t->small = ack;
    t->snd_wnd = N16(p->d + 14);
    t->wl1 = seq;
    t->wl2 = ack;
    t->t_rto = 0;
    t->st = TS_EST;
}

/* Ein Anruf: gehoert der Port einem Dienst, der noch Platz hat? Wer nur
 * anklopft und nicht antwortet, wird nach 15 s vergessen (timeout) */
static int called(struct ippkt *p, uint32_t seq, uint32_t hl)
{
    struct list *l;
    struct route r;
    struct sock *s, *x;
    struct tcb *t;

    for (l = socks.next; l != &socks; l = l->next) {
        s = list_entry(l, struct sock, all);
        if (s->t && s->t->st == TS_LISTEN && s->lport == N16(p->d + 2) &&
            (!s->only || s->only == p->n))
            break;
    }
    if (l == &socks)
        return 0;
    if (p->bcast || s->npend >= s->backlog || ip_route(&p->src, s->only, &r) ||
        !(x = sock_make(NKN_TCP)))
        return 1;                       /* still: er versucht es wieder */
    x->only = s->only;
    x->lport = s->lport;
    x->raddr = p->src;
    x->rport = N16(p->d);
    x->conn = 1;
    x->parent = s;
    s->npend++;
    list_add_tail(&socks, &x->all);
    t = x->t;
    t->rcv_nxt = t->rd = seq + 1;
    options(t, p, hl);
    start(x, r.n, TS_SYNRCVD);
    return 1;
}

void tcp_unlisten(struct sock *s)
{
    struct list *l;
    s->t->st = TS_CLOSED;
    for (l = socks.next; l != &socks; l = l->next) {
        struct sock *x = list_entry(l, struct sock, all);
        if (x->parent != s)
            continue;
        if (x->t->st != TS_CLOSED) {
            seg(x, x->t->snd_nxt, 0, F_ACK | F_RST);
            tcp_end(x, 0);
        }
        x->parent = 0;
    }
}

static void synsent(struct sock *s, struct ippkt *p, uint32_t seq, uint32_t ack,
                    uint32_t flags, uint32_t hl)
{
    struct tcb *t = s->t;

    if (!(flags & F_ACK) || ack != t->snd_una + 1) {
        if (flags & F_ACK && !(flags & F_RST))
            rst(p, (uint32_t)s->lport << 16 | s->rport, ack, 0, F_RST);
        return;
    }
    if (flags & F_RST) {
        tcp_end(s, NK_E_RESET);
        return;
    }
    if (!(flags & F_SYN))
        return;
    options(t, p, hl);
    fit(t);
    established(s, p, seq, ack);
    t->rcv_nxt = t->rd = seq + 1;
    t->adv = t->rcv_nxt + min(t->rmax, 0xFFFF);
    t->acknow = 1;
    tcp_output(s);
    sock_wake(s);
}

void tcp_in(struct ippkt *p)
{
    const uint8_t *h = p->d;
    uint32_t hl, len, seq, ack, flags, fin;
    struct sock *s = 0;
    struct list *l;
    struct tcb *t;

    if (p->len < 20 || (hl = (h[12] >> 4) * 4U) < 20 || hl > p->len ||
        l4_sum(&p->src, &p->dst, 6, h, p->len)) {
        p->n->rx_err++;
        return;
    }
    len = p->len - hl;
    seq = N32(h + 4);
    ack = N32(h + 8);
    flags = h[13];
    fin = flags & F_FIN;
    for (l = socks.next; l != &socks; l = l->next) {
        struct sock *x = list_entry(l, struct sock, all);
        if (x->t && x->t->st != TS_CLOSED && x->lport == N16(h + 2) &&
            x->rport == N16(h) && ip_eq(&x->raddr, &p->src)) {
            s = x;
            break;
        }
    }
    if (!s) {
        uint32_t ports = (uint32_t)N16(h + 2) << 16 | N16(h);
        if (flags & F_RST || ((flags & (F_SYN | F_ACK | F_FIN)) == F_SYN && called(p, seq, hl)))
            return;
        if (flags & F_ACK)
            rst(p, ports, ack, 0, F_RST);
        else
            rst(p, ports, 0, seq + len + (flags & F_SYN ? 1 : 0) + fin,
                F_RST | F_ACK);
        return;
    }
    t = s->t;
    if (t->st == TS_SYNSENT) {
        synsent(s, p, seq, ack, flags, hl);
        return;
    }
    if (flags & F_RST) {
        /* beide haben alles gesagt, nur unser letztes Paket fehlt ihm oder ihm
         * seins: kein Fehler (RFC 9293, 3.10.7.4) */
        if (seq == t->rcv_nxt)
            tcp_end(s, t->st >= TS_CLOSING ? 0 : NK_E_RESET);
        else if (!BEFORE(seq, t->rcv_nxt) && BEFORE(seq, t->adv))
            seg(s, t->snd_nxt, 0, F_ACK);       /* RFC 5961: nachfragen */
        return;
    }
    if (t->st == TS_SYNRCVD && (flags & (F_SYN | F_ACK)) == F_SYN && seq + 1 == t->rcv_nxt) {
        syn(s);                         /* unsere Antwort ging verloren */
        return;
    }
    if (t->st == TS_SYNRCVD && flags & F_ACK && ack != t->snd_una + 1) {
        rst(p, (uint32_t)s->lport << 16 | s->rport, ack, 0, F_RST);
        return;
    }
    if (flags & F_SYN || !(flags & F_ACK) || BEFORE(t->adv, seq) ||
        BEFORE(t->snd_max, ack)) {
        if (flags & (F_SYN | F_ACK))
            seg(s, t->snd_nxt, 0, F_ACK);
        return;
    }
    if (t->st == TS_SYNRCVD) {
        established(s, p, seq, ack);
        sock_wake(s->parent);
    }
    take_ack(s, seq, ack, (uint32_t)N16(h + 14) << t->ws_he, len + fin);
    if (t->st == TS_CLOSED)
        return;
    if (len && t->orphan && !BEFORE(seq + len, t->rcv_nxt + 1)) {
        seg(s, t->snd_nxt, 0, F_ACK | F_RST);   /* das liest niemand mehr */
        tcp_end(s, 0);
        return;
    }
    if (t->rxfin) {
        if (len || fin || seq != t->rcv_nxt)
            t->acknow = 1;              /* sein FIN kam noch einmal */
    } else if (len || fin || seq != t->rcv_nxt)
        take_data(s, seq, h + hl, len, fin);
    tcp_output(s);
    sock_wake(s);
}

/* --- Zeitgeber ---------------------------------------------------------- */

static int due(uint32_t t)
{
    if (!t)
        return 0;
    if (!BEFORE(net_ms, t))
        return 1;
    net_at(t);
    return 0;
}

static void timeout(struct sock *s)
{
    struct tcb *t = s->t;
    int probe = t->snd_una == t->snd_max || !t->snd_wnd;

    t->t_rto = 0;
    if (++t->retries > (t->st == TS_SYNSENT ? 5 : t->st == TS_SYNRCVD ? 3 : 9)) {
        tcp_end(s, NK_E_TIMEOUT);
        return;
    }
    t->rto = min(t->rto * 2, RTO_MAX);
    t->rtt_on = 0;
    if (t->st < TS_EST) {
        syn(s);
        return;
    }
    if (!probe) {
        t->ssthresh = (t->snd_max - t->snd_una) / 2;
        if (t->ssthresh < 2 * t->mss)
            t->ssthresh = 2 * t->mss;
        t->cwnd = t->mss;
        t->recov = t->dup = 0;
    }
    t->snd_nxt = t->snd_una;            /* alles ab hier noch einmal */
    out(s, probe);
}

void tcp_run(void)
{
    struct list *l, *n;
    for (l = socks.next; l != &socks; l = n) {
        struct sock *s = list_entry(l, struct sock, all);
        struct tcb *t = s->t;
        n = l->next;
        if (!t)
            continue;
        if (t->st != TS_CLOSED && due(t->t_end))
            tcp_end(s, 0);
        if (t->st != TS_CLOSED && due(t->t_rto))
            timeout(s);
        if (t->st == TS_CLOSED) {
            if (t->orphan)
                sock_free(s);
            continue;
        }
        /* Quittung fuer alles, was in einem Schwung kam */
        if (t->acks >= 2 || due(t->t_ack))
            t->acknow = 1;
        tcp_output(s);
    }
}
