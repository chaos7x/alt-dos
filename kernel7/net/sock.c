/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Sockets hinter Handles, dazu UDP (RFC 768) und PING
 *
 * Ein Aufruf kopiert Daten des Programms nie unter net_lock: die Seite kann
 * erst von der Platte kommen muessen. Bei TCP schuetzt rlock bzw. wlock die
 * Stelle im Ring so lange; ruecken kann sie nur, wer die Sperre haelt. */
#include "net.h"

struct list socks = LIST_INIT(socks);
static struct sock *closing;
static uint16_t next_port;
static const struct ipaddr none;

#define DGRAM_MAX   1472
#define DGRAM_QUEUE 32768UL

/* --- Ring aus einzelnen Seiten ------------------------------------------ */

static int ring_copy(struct ring *r, uint32_t at, uint32_t p, uint32_t n,
                     int user, int in)
{
    while (n) {
        uint32_t o = at & (PAGE_SIZE - 1), k = PAGE_SIZE - o;
        uint32_t *pg = &r->pg[at >> PAGE_SHIFT & r->mask];
        uint8_t *m;
        int e = 0;
        if (k > n)
            k = n;
        if (!*pg) {
            uint32_t x = page_alloc();
            if (x == NOPAGE)
                return NK_E_NOMEM;
            *pg = x;
        }
        m = (uint8_t *)hal_p2v(*pg) + o;
        if (!user && in)
            memcpy(m, (const void *)p, k);
        else if (!user)
            memcpy((void *)p, m, k);
        else
            e = in ? copy_in(m, p, k) : copy_out(p, m, k);
        if (e)
            return e;
        at += k;
        p += k;
        n -= k;
    }
    return 0;
}
int ring_put(struct ring *r, uint32_t at, const void *s, uint32_t n, int user)
{
    return ring_copy(r, at, (uint32_t)s, n, user, 1);
}
int ring_get(struct ring *r, uint32_t at, void *d, uint32_t n, int user)
{
    return ring_copy(r, at, (uint32_t)d, n, user, 0);
}

/* bis to ist alles verbraucht: ganze Seiten davor zurueck */
void ring_drop(struct ring *r, uint32_t from, uint32_t to)
{
    uint32_t a = from >> PAGE_SHIFT, b = to >> PAGE_SHIFT;
    for (; (a ^ b) & r->mask; a++) {
        uint32_t *pg = &r->pg[a & r->mask];
        if (*pg)
            page_free(*pg);
        *pg = 0;
    }
}
void ring_free(struct ring *r)
{
    unsigned i;
    for (i = 0; r->pg && i <= r->mask; i++)
        if (r->pg[i])
            page_free(r->pg[i]);
    kfree(r->pg);
}
static int ring_new(struct ring *r, uint32_t n)
{
    r->mask = n - 1;
    r->pg = kmalloc(n * 4);
    if (!r->pg)
        return -1;
    memset(r->pg, 0, n * 4);
    return 0;
}

/* --- Zustand ------------------------------------------------------------ */

static uint32_t tcp_avail(const struct tcb *t)
{
    return t->rcv_nxt - t->rd - t->rxfin;
}
static uint32_t tcp_space(const struct tcb *t)
{
    return t->tmax - (t->tx_end - t->snd_una);
}

/* der erste fertige Anruf fuer s */
static struct sock *waiting(const struct sock *s)
{
    struct list *l;
    if (s->npend)
        for (l = socks.next; l != &socks; l = l->next) {
            struct sock *x = list_entry(l, struct sock, all);
            if (x->parent == s && x->t->st >= TS_EST)
                return x;
        }
    return 0;
}

static unsigned state(struct sock *s)
{
    struct tcb *t = s->t;
    unsigned r = s->err ? NKN_CAN_ERR | NKN_CAN_READ | NKN_CAN_WRITE : 0;
    if (!t)
        return r | NKN_CAN_WRITE | (list_empty(&s->q) ? 0 : NKN_CAN_READ);
    if (t->st == TS_LISTEN)
        return r | (waiting(s) ? NKN_CAN_READ : 0);
    if (s->conn && (tcp_avail(t) || t->rxfin || t->st == TS_CLOSED))
        r |= NKN_CAN_READ;
    if (t->st >= TS_EST && !t->finq && tcp_space(t) >= t->tmax / 4)
        r |= NKN_CAN_WRITE;
    return r;
}

static void show(struct waitobj *o, int on)
{
    if (on && !o->count)
        event_set(o);
    else if (!on && o->count)
        event_reset(o);
}
void sock_wake(struct sock *s)
{
    unsigned r = state(s);
    show(&s->rd, (r & NKN_CAN_READ) != 0);
    show(&s->wr, (r & NKN_CAN_WRITE) != 0);
}

/* --- Anlegen, Schliessen ------------------------------------------------ */

struct sock *sock_make(uint32_t type)
{
    struct sock *s = kmalloc(sizeof *s);
    if (!s)
        return 0;
    memset(s, 0, sizeof *s);
    if (type == NKN_TCP) {
        s->t = kmalloc(sizeof *s->t);
        if (!s->t) {
            kfree(s);
            return 0;
        }
        memset(s->t, 0, sizeof *s->t);
        /* Empfang: 60 KB, ab 64 MB 252, ab 128 MB 1.020; Senden ab 64 MB 252 */
        if (ring_new(&s->t->rx, pmem_total_pages() < 15000 ? 16 :
                                pmem_total_pages() < 30000 ? 64 : 256) ||
            ring_new(&s->t->tx, pmem_total_pages() < 15000 ? 16 : 64)) {
            ring_free(&s->t->rx);
            kfree(s->t);
            kfree(s);
            return 0;
        }
    }
    s->k.refs = 1;
    s->k.kind = KO_SOCK;
    s->k.wo = &s->rd;
    s->type = (uint8_t)type;
    event_init(&s->rd, WO_MANUAL, 0);
    event_init(&s->wr, WO_MANUAL, 0);
    mutex_init(&s->rlock);
    mutex_init(&s->wlock);
    list_init(&s->q);
    return s;
}

struct kobj *sock_new(uint32_t type)
{
    struct sock *s = sock_make(type);
    if (!s)
        return 0;
    net_enter();
    list_add_tail(&socks, &s->all);
    net_leave();
    return &s->k;
}

/* Kommt auch aus Interrupts (kobj_put): den Rest macht der Netz-Thread */
void sock_close(struct kobj *k)
{
    struct sock *s = (struct sock *)k;
    uint32_t f = hal_irq_save();
    s->closing = closing;
    closing = s;
    hal_irq_restore(f);
    net_work();
}

void sock_free(struct sock *s)
{
    list_del(&s->all);
    if (s->parent) {
        s->parent->npend--;
        sock_wake(s->parent);
    }
    while (!list_empty(&s->q)) {
        struct dgram *d = list_entry(s->q.next, struct dgram, node);
        list_del(&d->node);
        kfree(d);
    }
    if (s->t) {
        ring_free(&s->t->rx);
        ring_free(&s->t->tx);
        kfree(s->t);
    }
    kfree(s);
}

void sock_reap(void)
{
    uint32_t f = hal_irq_save();
    struct sock *s = closing, *n;
    closing = 0;
    hal_irq_restore(f);
    for (; s; s = n) {
        n = s->closing;
        if (s->t && s->t->st == TS_LISTEN)
            tcp_unlisten(s);
        if (s->t && s->t->st != TS_CLOSED)
            tcp_close(s);               /* sendet erst zu Ende */
        else
            sock_free(s);
    }
}

/* --- Ports und Adressen ------------------------------------------------- */

/* own: ausdruecklich verlangt. Bestehende Verbindungen eines Dienstes stoeren
 * dann nicht, sonst liesse er sich nicht neu starten */
static int port_used(const struct sock *me, uint32_t p, int own)
{
    struct list *l;
    for (l = socks.next; l != &socks; l = l->next) {
        struct sock *s = list_entry(l, struct sock, all);
        if (s != me && s->type == me->type && s->lport == p && !(own && s->t && s->conn))
            return 1;
    }
    return 0;
}

static int32_t bind(struct sock *s, uint32_t port)
{
    unsigned i;
    if (port) {
        if (port_used(s, port, 1))
            return NK_E_BUSY;
        s->lport = (uint16_t)port;
        return 0;
    }
    /* zufaellig: wer ihn nicht kennt, kann keine Antwort unterschieben */
    next_port = (uint16_t)rnd32();
    for (i = 0; i < 0x4000; i++, next_port++) {
        port = 0xC000 | (next_port & 0x3FFF);
        if (!port_used(s, port, 0)) {
            s->lport = (uint16_t)port;
            return 0;
        }
    }
    return NK_E_BUSY;
}

/* dieselbe Verbindung noch einmal? */
static int twice(const struct sock *me, const struct ipaddr *ip, uint32_t port)
{
    struct list *l;
    for (l = socks.next; l != &socks; l = l->next) {
        struct sock *s = list_entry(l, struct sock, all);
        if (s != me && s->t && s->t->st != TS_CLOSED && s->lport == me->lport &&
            s->rport == port && ip_eq(&s->raddr, ip))
            return 1;
    }
    return 0;
}

static struct netif *ifc_of(uint32_t ifc)
{
    return ifc && ifc <= NNETIF ? netifs[ifc - 1] : 0;
}

static void put_addr(struct nk_addr *a, const struct ipaddr *ip, uint32_t port)
{
    memset(a, 0, sizeof *a);
    memcpy(a->ip, ip, 16);
    a->port = (uint16_t)port;
}

int32_t sock_ctl(struct sock *s, uint32_t op, uint32_t user, uint32_t v)
{
    struct nk_addr a;
    struct ipaddr ip;
    struct route r;
    struct waitobj *o = &s->wr;
    int32_t e = 0;

    if (op <= NKN_CONNECT && (e = copy_in(&a, user, sizeof a)) != 0)
        return e;
    memcpy(&ip, a.ip, 16);              /* sonst unbenutzt */
    net_enter();
    switch (op) {
    case NKN_BIND:
        if (s->conn || (s->t && s->t->st) || a.ifc > NNETIF || (a.ifc && !ifc_of(a.ifc)))
            e = NK_E_ARG;
        else if (!(e = bind(s, a.port)))
            s->only = ifc_of(a.ifc);
        break;
    case NKN_CONNECT:
        if ((s->t && (s->conn || s->t->st)) || (!a.port && s->type != NKN_PING)) {
            e = NK_E_ARG;
            break;
        }
        if ((e = ip_route(&ip, s->only, &r)) != 0 ||
            (!s->lport && (e = bind(s, 0)) != 0))
            break;
        if (s->t && twice(s, &ip, a.port)) {
            e = NK_E_BUSY;
            break;
        }
        s->raddr = ip;
        s->rport = a.port;
        s->conn = 1;
        if (!s->t)
            break;
        e = tcp_connect(s);
        net_leave();
        if (!e)
            e = wait_user(&o, 1, 0, v);
        net_enter();
        if (e == WAIT_TIMEOUT || e == WAIT_KILLED) {
            e = e == WAIT_KILLED ? NK_E_INTR : NK_E_TIMEOUT;
            tcp_end(s, e);
        } else if (e >= 0)
            e = s->err;
        break;
    case NKN_SHUTDOWN:
        if (s->t && s->t->st >= TS_EST)
            tcp_fin(s);
        else
            e = NK_E_ARG;
        break;
    case NKN_LISTEN:
        if (!s->t || s->conn || !s->lport || (s->t->st && s->t->st != TS_LISTEN) || !v)
            e = NK_E_ARG;
        else {
            s->backlog = (uint8_t)(v < 8 ? v : 8);
            s->t->st = TS_LISTEN;
        }
        break;
    case NKN_LOCAL:
    case NKN_PEER:
        ip = op == NKN_PEER ? s->raddr : none;
        if (op == NKN_LOCAL && s->conn && !ip_route(&s->raddr, s->only, &r))
            ip = from_v4(r.src);
        put_addr(&a, &ip, op == NKN_PEER ? s->rport : s->lport);
        if (s->only)
            a.ifc = (uint8_t)(s->only->nr + 1);
        break;
    case NKN_STATE:
        e = (int32_t)state(s);
        break;
    default:
        e = NK_E_ARG;
    }
    net_leave();
    if (!e && (op == NKN_LOCAL || op == NKN_PEER))
        e = copy_out(user, &a, sizeof a);
    return e;
}

int32_t sock_accept(struct sock *s, uint32_t ms, struct kobj **k)
{
    struct waitobj *o = &s->rd;
    struct sock *x = 0;
    int32_t e;

    if (!s->t || s->t->st != TS_LISTEN)
        return NK_E_ARG;
    do {                                /* ein anderer Thread war schneller */
        e = wait_user(&o, 1, 0, ms);
        if (e < 0)
            return e == WAIT_KILLED ? NK_E_INTR : NK_E_TIMEOUT;
        net_enter();
        x = waiting(s);
        if (x) {
            x->parent = 0;
            s->npend--;
        }
        sock_wake(s);
        net_leave();
    } while (!x);
    *k = &x->k;
    return 0;
}

/* --- Senden ------------------------------------------------------------- */

/* Kopf und Inhalt in den Sendepuffer; 1 = Karte voll */
static int32_t dgram_out(struct sock *s, const struct nk_addr *to,
                         const uint8_t *d, uint32_t len)
{
    struct ipaddr dst, src;
    struct route r;
    uint8_t *b;
    int32_t e;

    memcpy(&dst, to->ip, 16);
    e = ip_route(&dst, s->only, &r);
    if (e || (!s->lport && (e = bind(s, 0)) != 0))
        return e;
    b = ip_buf(&r);
    if (!b)
        return 1;
    memcpy(b + 8, d, len);
    if (s->type == NKN_PING) {
        S32(b, 0x08000000UL);
        S16(b + 4, s->lport);
        S16(b + 6, to->port);
        *(uint16_t *)(b + 2) = net_fold(net_sum(b, len + 8, 0));
    } else {
        uint16_t c;
        S16(b, s->lport);
        S16(b + 2, to->port);
        S32(b + 4, (len + 8) << 16);
        src = from_v4(r.src);
        c = l4_sum(&src, &dst, 17, b, len + 8);
        *(uint16_t *)(b + 6) = c ? c : 0xFFFF;
    }
    ip_send(&r, s->type == NKN_PING ? 1 : 17, len + 8, to->ttl ? to->ttl : 64);
    return 0;
}

static int32_t dgram_send(struct sock *s, uint32_t buf, uint32_t len,
                          uint32_t to)
{
    struct nk_addr a;
    uint8_t *d;
    unsigned i;
    int32_t e = 0;

    if (len > DGRAM_MAX)
        return NK_E_ARG;
    if (to)
        e = copy_in(&a, to, sizeof a);
    else if (!s->conn)
        e = NK_E_ARG;
    else
        put_addr(&a, &s->raddr, s->rport);
    if (e)
        return e;
    if (!a.port && s->type == NKN_UDP)
        return NK_E_ARG;
    d = kmalloc(len + 1);
    if (!d)
        return NK_E_NOMEM;
    e = copy_in(d, buf, len);
    for (i = 0; !e; i++) {
        net_enter();
        e = dgram_out(s, &a, d, len);
        net_leave();
        if (e != 1 || i == 100)
            break;
        e = 0;
        thread_sleep(1);
    }
    kfree(d);
    return e == 1 ? NK_E_BUSY : e ? e : (int32_t)len;
}

int32_t sock_send(struct sock *s, uint32_t buf, uint32_t len, uint32_t to)
{
    struct tcb *t = s->t;
    struct waitobj *o = &s->wr;
    uint32_t done = 0;
    int32_t e = 0;

    if (!t)
        return dgram_send(s, buf, len, to);
    if (to || !s->conn)
        return NK_E_ARG;
    while (done < len) {
        uint32_t n, at;
        if (wait_user(&o, 1, 0, WAIT_FOREVER) == WAIT_KILLED) {
            e = NK_E_INTR;
            break;
        }
        mutex_lock(&s->wlock);
        net_enter();
        e = s->err ? s->err : t->finq || t->st < TS_EST ? NK_E_PIPE : 0;
        n = tcp_space(t);
        at = t->tx_end;
        net_leave();
        if (n > len - done)
            n = len - done;
        if (!e)
            e = ring_put(&t->tx, at, (const void *)(buf + done), n, 1);
        if (!e) {
            net_enter();
            if (!t->finq)               /* sonst ist die Nummer sein FIN */
                t->tx_end += n;
            t->more = done + n < len;
            tcp_output(s);
            sock_wake(s);
            net_leave();
            done += n;
        }
        mutex_unlock(&s->wlock);
        if (e)
            break;
    }
    if (t->more && e) {                 /* abgebrochen: was da ist, geht */
        net_enter();
        t->more = 0;
        tcp_output(s);
        net_leave();
    }
    return done ? (int32_t)done : e;    /* der Fehler kommt beim naechsten */
}

/* --- Empfangen ---------------------------------------------------------- */

static int32_t dgram_get(struct sock *s, uint32_t buf, uint32_t len,
                         uint32_t from)
{
    struct dgram *d = 0;
    int32_t e;

    net_enter();
    e = s->err;                         /* einmal melden: ICMP */
    s->err = 0;
    if (!e && !list_empty(&s->q)) {
        d = list_entry(s->q.next, struct dgram, node);
        list_del(&d->node);
        s->qlen -= d->len + sizeof *d;
    }
    sock_wake(s);
    net_leave();
    if (!d)
        return e ? e : NK_E_TIMEOUT;
    if (len > d->len)
        len = d->len;
    e = copy_out(buf, d->d, len);
    if (!e && from)
        e = copy_out(from, &d->from, sizeof d->from);
    kfree(d);
    return e ? e : (int32_t)len;
}

static int32_t tcp_get(struct sock *s, uint32_t buf, uint32_t len)
{
    struct tcb *t = s->t;
    uint32_t n, at;
    int32_t e = NK_E_TIMEOUT;

    mutex_lock(&s->rlock);
    net_enter();
    n = tcp_avail(t);
    at = t->rd;
    if (!n && (t->st == TS_CLOSED || t->rxfin))
        e = s->err;                     /* 0: Ende des Stroms */
    net_leave();
    if (n > len)
        n = len;
    if (n)
        e = ring_get(&t->rx, at, (void *)buf, n, 1);
    if (n && !e) {
        net_enter();
        tcp_read(s, n);
        net_leave();
        e = (int32_t)n;
    }
    mutex_unlock(&s->rlock);
    return e;
}

int32_t sock_recv(struct sock *s, uint32_t buf, uint32_t len, uint32_t from,
                  uint32_t ms)
{
    struct waitobj *o = &s->rd;
    uint64_t end = hal_clock() + hal_ms(ms);

    if (s->t && !s->conn)
        return NK_E_ARG;
    if (s->t && !len)
        return 0;
    if (s->t && from) {
        int32_t e = sock_ctl(s, NKN_PEER, from, 0);
        if (e)
            return e;
    }
    for (;;) {
        int32_t e;
        uint32_t w = ms;
        if (ms && ms != WAIT_FOREVER) {
            uint64_t now = hal_clock();
            w = now < end ? (uint32_t)((end - now) * 1000 / HAL_CLOCK_HZ) + 1 : 0;
        }
        e = wait_user(&o, 1, 0, w);
        if (e < 0)
            return e == WAIT_KILLED ? NK_E_INTR : NK_E_TIMEOUT;
        e = s->t ? tcp_get(s, buf, len) : dgram_get(s, buf, len, from);
        if (e != NK_E_TIMEOUT)          /* ein anderer Thread war schneller */
            return e;
    }
}

/* --- Ankommendes -------------------------------------------------------- */

static struct sock *find(uint32_t type, const struct ippkt *p, uint32_t lport,
                         uint32_t rport)
{
    struct list *l;
    for (l = socks.next; l != &socks; l = l->next) {
        struct sock *s = list_entry(l, struct sock, all);
        if (s->type == type && s->lport == lport &&
            (!s->only || s->only == p->n) &&
            (type == NKN_PING || !s->conn ||
             (s->rport == rport && ip_eq(&s->raddr, &p->src))))
            return s;
    }
    return 0;
}

static void queue(struct sock *s, const struct ippkt *p, uint32_t port,
                  uint32_t typecode, const uint8_t *b, uint32_t len)
{
    struct dgram *d;
    if (s->qlen + len > DGRAM_QUEUE || s->qlen > DGRAM_QUEUE ||
        !(d = kmalloc(sizeof *d + len))) {
        p->n->rx_drop++;
        return;
    }
    put_addr(&d->from, &p->src, port);
    d->from.ttl = p->ttl;
    d->from.ifc = p->n->nr == 0xFF ? 0 : (uint8_t)(p->n->nr + 1);
    d->from.type = (uint8_t)(typecode >> 8);
    d->from.code = (uint8_t)typecode;
    d->len = len;
    memcpy(d->d, b, len);
    list_add_tail(&s->q, &d->node);
    s->qlen += len + sizeof *d;
    sock_wake(s);
}

void udp_in(struct ippkt *p)
{
    struct sock *s;
    uint32_t len;
    if (p->len < 8 || (len = N16(p->d + 4)) < 8 || len > p->len)
        return;
    if (*(uint16_t *)(p->d + 6) && l4_sum(&p->src, &p->dst, 17, p->d, len)) {
        p->n->rx_err++;
        return;
    }
    s = find(NKN_UDP, p, N16(p->d + 2), N16(p->d));
    if (s)
        queue(s, p, N16(p->d), 0, p->d + 8, len - 8);
}

void ping_in(struct ippkt *p)
{
    struct sock *s = find(NKN_PING, p, N16(p->d + 4), 0);
    if (s)
        queue(s, p, N16(p->d + 6), 0, p->d + 8, p->len - 8);
}

/* Unerreichbar, abgelaufen: hinten steht der Anfang unseres Pakets */
void icmp_err(struct ippkt *p)
{
    const uint8_t *h = p->d + 8, *b;
    uint32_t hl, tc = N16(p->d);
    struct list *l;

    if (p->len < 36 || h[0] >> 4 != 4)
        return;
    hl = (h[0] & 15U) * 4;
    if (hl < 20 || p->len < 8 + hl + 8)
        return;
    b = h + hl;
    for (l = socks.next; l != &socks; l = l->next) {
        struct sock *s = list_entry(l, struct sock, all);
        if (h[9] == 1 && s->type == NKN_PING && b[0] == 8 &&
            s->lport == N16(b + 4)) {
            queue(s, p, N16(b + 6), tc, p->d, 0);
            return;
        }
        if (tc >> 8 != 3 || !s->conn || s->lport != N16(b) ||
            s->rport != N16(b + 2) || s->raddr.w[3] != *(const uint32_t *)(h + 16))
            continue;
        if (h[9] == 17 && s->type == NKN_UDP) {
            s->err = NK_E_RESET;
            sock_wake(s);
        } else if (h[9] == 6 && s->t && s->t->st == TS_SYNSENT &&
                   N32(b + 4) == s->t->snd_una)
            tcp_end(s, (tc & 0xFF) == 3 ? NK_E_RESET : NK_E_NONET);
    }
}
