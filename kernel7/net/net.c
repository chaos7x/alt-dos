/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Netz: Karten, Ethernet, ARP (RFC 826), IPv4 (RFC 791),
 * ICMP (RFC 792), Schleife
 *
 * Aufbau und Erfahrungen aus TCPIP.SYS der 6.x (net/tcpip.c), neu geschrieben:
 * Ein Paket wird im Empfangsring der Karte verarbeitet und im Sendepuffer der
 * Karte aufgebaut, dazwischen liegt keine Kopie. Noch nicht dabei: IPv6,
 * Teilstuecke (Fragmente) und die Firewall: offen ist nur, worauf ein
 * Programm wartet (NKN_LISTEN, UDP). */
#include "net.h"

struct mutex net_lock;
uint32_t net_ms;
uint8_t net_on;
struct netif *netifs[NNETIF];

static struct waitobj ev;
static struct thread *me;
static volatile uint8_t work;           /* etwas zu tun, nicht nur die Uhr */
static uint32_t next_at;                /* wann der Thread wieder laeuft */

static const uint8_t bcast[6] = { 255, 255, 255, 255, 255, 255 };

static uint32_t clock_ms(void)
{
    return (uint32_t)(hal_clock() * 1000 / HAL_CLOCK_HZ);
}

/* fuer Laufzeiten: net_ms laeuft nach 49 Tagen ueber */
static uint32_t clock_s(void) { return (uint32_t)(hal_clock() / HAL_CLOCK_HZ); }

void net_enter(void)
{
    mutex_lock(&net_lock);
    net_ms = clock_ms();
}
void net_leave(void)
{
    unsigned i;
    for (i = 0; i < NNETIF && netifs[i]; i++)
        if (netifs[i]->push)
            netifs[i]->push(netifs[i]);
    mutex_unlock(&net_lock);
}

void net_work(void)
{
    work = 1;
    event_set(&ev);
}

/* --- Pruefsummen -------------------------------------------------------- */

uint32_t net_sum(const void *p, uint32_t n, uint32_t s)
{
    const uint8_t *b = p;
    uint32_t k = n >> 2;
    if (k)
        s = hal_sum(&b, k, s);
    if (n & 2) {
        s += *(const uint16_t *)b;
        if (s < *(const uint16_t *)b)
            s++;
        b += 2;
    }
    if (n & 1 && (s += *b) < *b)
        s++;
    return s;
}

uint16_t net_fold(uint32_t s)
{
    s = (s & 0xFFFF) + (s >> 16);
    return (uint16_t)~(s + (s >> 16));
}

uint16_t l4_sum(const struct ipaddr *src, const struct ipaddr *dst,
                uint8_t proto, const void *p, uint32_t len)
{
    unsigned k = is_v4(src) ? 3 : 0;    /* IPv4 zaehlt nur die letzten vier */
    uint32_t t = swap32(len), s;
    s = net_sum(&src->w[k], (4 - k) * 4, (uint32_t)proto << 8);
    s = net_sum(&dst->w[k], (4 - k) * 4, s);
    s = net_sum(&t, 4, s);
    return net_fold(net_sum(p, len, s));
}

/* --- Schleife: 127.x und die eigene Adresse ----------------------------- */

struct lopkt {
    struct list node;
    uint32_t len;
    uint8_t f[ETH_MAX + 2];             /* f + 2: IP-Kopf auf 4 ausgerichtet */
};
static struct lopkt *lo_new;            /* wird gerade gefuellt */
static struct list lo_q = LIST_INIT(lo_q);
static uint32_t lo_n;

static uint8_t *lo_txbuf(struct netif *n)
{
    (void)n;
    if (!lo_new && lo_n < 64)
        lo_new = kmalloc(sizeof *lo_new);
    return lo_new ? lo_new->f + 2 : 0;
}
static void lo_send(struct netif *n, uint32_t len)
{
    lo_new->len = len;
    list_before(&lo_q, &lo_new->node);
    lo_new = 0;
    lo_n++;
    n->tx_ok++;
    if (current != me)
        net_work();
}
static void lo_poll(struct netif *n)
{
    uint32_t k = lo_n;                  /* Antworten erst im naechsten Lauf */
    while (k--) {
        struct lopkt *p = list_entry(lo_q.next, struct lopkt, node);
        list_del(&p->node);
        lo_n--;
        eth_in(n, p->f + 2, p->len);
        kfree(p);
    }
}
static struct netif lo = {
    .name = "Schleife", .nr = 0xFF, .win = 0xFFFFFFFFUL, .txbuf = lo_txbuf,
    .send = lo_send, .poll = lo_poll, .ip = 0x7F000001UL,
};

/* Eine Karte, die drei Sekunden lang keinen Puffer frei bekommt, sendet nicht
 * mehr (Unterlauf, abgebrochen): neu aufsetzen, sonst steht das Netz bis zum
 * Neustart */
uint8_t *net_txbuf(struct netif *n)
{
    uint8_t *f = n->txbuf(n);
    if (f || !n->restart || !(n->link(n) & NKNF_LINK))  /* ohne Kabel normal */
        n->full = 0;
    else if (!n->full)
        n->full = net_ms | 1;
    else if (net_ms - n->full > 3000) {
        kprintf("%s: Karte sendet nicht mehr, Neustart\n", n->name);
        n->restart(n);
        n->full = 0;
        f = n->txbuf(n);
    }
    return f;
}

/* --- Ethernet und ARP --------------------------------------------------- */

static void eth_send(struct netif *n, uint8_t *f, const uint8_t *to,
                     uint16_t type, uint32_t len)
{
    memcpy(f, to, 6);
    memcpy(f + 6, n->mac, 6);
    S16(f + 12, type);
    for (; len < 60; len++)
        f[len] = 0;
    n->send(n, len);
    n->sent = net_ms;
    if (n->irq && !n->seen)
        net_at(net_ms + 100);           /* check_irq */
}

#define NARP    16
static struct arp {
    uint32_t ip;                        /* 0: frei */
    struct netif *n;
    uint8_t mac[6];
    uint8_t known, tries;
    uint32_t t, asked;                  /* bestaetigt, letzte Frage */
    uint8_t *wait;                      /* ein Paket, das auf die Antwort */
    uint32_t wlen;                      /* wartet (kmalloc) */
} arp[NARP];

static struct arp *arp_find(struct netif *n, uint32_t ip)
{
    unsigned i;
    for (i = 0; i < NARP; i++)
        if (arp[i].ip == ip && arp[i].n == n)
            return &arp[i];
    return 0;
}

static struct arp *arp_new(struct netif *n, uint32_t ip)
{
    struct arp *a = arp;
    unsigned i;
    for (i = 0; i < NARP && a->ip; i++)
        if (!arp[i].ip || BEFORE(arp[i].t, a->t))
            a = &arp[i];
    kfree(a->wait);
    memset(a, 0, sizeof *a);
    a->ip = ip;
    a->n = n;
    a->t = net_ms;
    return a;
}

static void arp_packet(struct netif *n, const uint8_t *to, uint16_t op,
                       uint32_t src, const uint8_t *tmac, uint32_t tip)
{
    uint8_t *f = net_txbuf(n);
    if (!f)
        return;
    S32(f + 14, 0x00010800UL);
    S32(f + 18, 0x06040000UL | op);
    memcpy(f + 22, n->mac, 6);
    S32(f + 28, src);
    memcpy(f + 32, tmac, 6);
    S32(f + 38, tip);
    eth_send(n, f, to, 0x0806, 42);
}

static void arp_ask(struct arp *a)
{
    static const uint8_t none[6];
    a->asked = net_ms;
    a->tries++;
    net_at(net_ms + 1000);
    /* ohne eigene Adresse: Probe nach RFC 5227, Absender 0 */
    arp_packet(a->n, a->known ? a->mac : bcast, 1, a->n->ip, none, a->ip);
}

static void arp_learn(struct arp *a, const uint8_t *mac)
{
    uint8_t *f, *w = a->wait;
    memcpy(a->mac, mac, 6);
    a->known = 1;
    a->tries = 0;
    a->t = net_ms;
    if (!w)
        return;
    a->wait = 0;
    f = net_txbuf(a->n);
    if (f) {
        memcpy(f + ETH_HDR, w, a->wlen);
        eth_send(a->n, f, mac, 0x0800, ETH_HDR + a->wlen);
    }
    kfree(w);
}

static void arp_in(struct netif *n, const uint8_t *f, uint32_t len)
{
    uint32_t src, dst;
    struct arp *a;
    if (len < 42 || N32(f + 14) != 0x00010800UL || N16(f + 18) != 0x0604)
        return;
    src = N32(f + 28);
    dst = N32(f + 38);
    if (!src || src == n->ip || f[22] & 1)
        return;
    a = arp_find(n, src);               /* unbestellte Antworten legen */
    if (n->ip && dst == n->ip) {        /* nichts an */
        if (!a)
            a = arp_new(n, src);
        if (N16(f + 20) == 1)
            arp_packet(n, f + 22, 2, n->ip, f + 22, src);
    }
    if (a)
        arp_learn(a, f + 22);
}

static void arp_run(void)
{
    unsigned i;
    for (i = 0; i < NARP; i++) {
        struct arp *a = &arp[i];
        if (!a->ip || !a->tries)
            continue;
        if (BEFORE(net_ms, a->asked + 1000))
            net_at(a->asked + 1000);
        else if (a->tries < 3)
            arp_ask(a);
        else {                          /* niemand da oder nicht mehr */
            kfree(a->wait);
            memset(a, 0, sizeof *a);
        }
    }
}

/* --- IPv4 --------------------------------------------------------------- */

static int is_bcast(const struct netif *n, uint32_t ip)
{
    return ip == 0xFFFFFFFFUL ||
           (n->ip && n->mask < 0xFFFFFFFEUL && ip == (n->ip | ~n->mask));
}

static int is_own(uint32_t ip)
{
    unsigned i;
    if (ip >> 24 == 127)
        return 1;
    for (i = 0; i < NNETIF && netifs[i]; i++)
        if (ip && netifs[i]->ip == ip)
            return 1;
    return 0;
}

int ip_route(const struct ipaddr *to, struct netif *only, struct route *r)
{
    uint32_t dst = swap32(to->w[3]);
    struct netif *n;
    unsigned i;

    if (!is_v4(to) || !dst)
        return NK_E_NONET;
    r->dst = r->hop = dst;
    r->n = only;
    if (is_own(dst)) {
        r->n = &lo;
        r->src = dst;
        return 0;
    }
    for (i = 0; !r->n && i < NNETIF && (n = netifs[i]) != 0; i++)
        if (n->ip && (dst == 0xFFFFFFFFUL || !((dst ^ n->ip) & n->mask)))
            r->n = n;
    for (i = 0; !r->n && i < NNETIF && (n = netifs[i]) != 0; i++)
        if (n->ip && n->gw)
            r->n = n;
    n = r->n;
    if (!n)
        return NK_E_NONET;
    r->src = n->ip;
    if (dst != 0xFFFFFFFFUL && (!n->ip || (dst ^ n->ip) & n->mask))
        r->hop = n->gw;
    return r->hop ? 0 : NK_E_NONET;
}

uint8_t *ip_buf(const struct route *r)
{
    uint8_t *f = net_txbuf(r->n);
    return f ? f + ETH_HDR + 20 : 0;
}

void ip_send(const struct route *r, uint8_t proto, uint32_t len, uint8_t ttl)
{
    static uint16_t id;
    struct netif *n = r->n;
    uint8_t *f = net_txbuf(n), *h = f + ETH_HDR; /* derselbe wie bei ip_buf */
    struct arp *a;

    len += 20;
    S32(h, 0x45000000UL | len);
    S32(h + 4, (uint32_t)++id << 16);
    S32(h + 8, (uint32_t)ttl << 24 | (uint32_t)proto << 16);
    S32(h + 12, r->src);
    S32(h + 16, r->dst);
    *(uint16_t *)(h + 10) = net_fold(net_sum(h, 20, 0));
    if (n == &lo || is_bcast(n, r->hop)) {
        eth_send(n, f, bcast, 0x0800, ETH_HDR + len);
        return;
    }
    a = arp_find(n, r->hop);
    if (!a)
        a = arp_new(n, r->hop);
    if (a->known) {
        /* nach 5 Minuten nebenher nachfragen, ob es ihn noch gibt */
        uint8_t mac[6];
        int old = !a->tries && net_ms - a->t > 300000;
        memcpy(mac, a->mac, 6);
        eth_send(n, f, mac, 0x0800, ETH_HDR + len);
        if (old)
            arp_ask(a);
        return;
    }
    kfree(a->wait);                     /* nur das neueste */
    a->wait = kmalloc(len);
    if (a->wait) {
        memcpy(a->wait, h, len);
        a->wlen = len;
    }
    if (!a->tries)
        arp_ask(a);
}

static void icmp_in(struct ippkt *p)
{
    struct route r;
    uint8_t *b;

    if (p->len < 8 || net_fold(net_sum(p->d, p->len, 0)))
        return;
    switch (p->d[0]) {
    case 0:
        ping_in(p);
        break;
    case 3: case 11:
        icmp_err(p);
        break;
    case 8:                             /* PING an uns */
        if (p->bcast || p->len > IP_MAX || ip_route(&p->src, 0, &r) ||
            !(b = ip_buf(&r)))
            break;
        r.src = swap32(p->dst.w[3]);
        memcpy(b, p->d, p->len);
        S32(b, 0);
        *(uint16_t *)(b + 2) = net_fold(net_sum(b, p->len, 0));
        ip_send(&r, 1, p->len, 64);
    }
}

static void ip_in(struct netif *n, uint8_t *h, uint32_t len)
{
    struct ippkt p;
    uint32_t hl, tot, src, dst;

    if (len < 20 || h[0] >> 4 != 4)
        return;
    hl = (h[0] & 15U) * 4;
    tot = N16(h + 2);
    if (hl < 20 || tot < hl || tot > len || net_fold(net_sum(h, hl, 0))) {
        n->rx_err++;
        return;
    }
    if (N16(h + 6) & 0x3FFF) {          /* Teilstueck */
        n->rx_drop++;
        return;
    }
    src = N32(h + 12);
    dst = N32(h + 16);
    p.bcast = (uint8_t)is_bcast(n, dst);
    if (n != &lo) {
        /* niemand von aussen heisst wie wir; ohne Adresse (DHCP) nehmen wir,
         * was an unsere MAC-Adresse ging */
        if (is_own(src) || is_bcast(n, src) || src >> 28 == 14 ||
            (!p.bcast && (n->ip ? dst != n->ip
                                : dst >> 28 == 14 || dst >> 24 == 127)))
            return;
    }
    p.n = n;
    p.src = from_v4(src);
    p.dst = from_v4(dst);
    p.proto = h[9];
    p.ttl = h[8];
    p.d = h + hl;
    p.len = tot - hl;
    if (p.proto == 6 && !p.bcast)
        tcp_in(&p);
    else if (p.proto == 17)
        udp_in(&p);
    else if (p.proto == 1)
        icmp_in(&p);
}

void eth_in(struct netif *n, uint8_t *f, uint32_t len)
{
    n->rx_ok++;
    if (len < ETH_HDR)
        return;
    if (N16(f + 12) == 0x0800)
        ip_in(n, f + ETH_HDR, len - ETH_HDR);
    else if (N16(f + 12) == 0x0806 && n != &lo)
        arp_in(n, f, len);
}

/* --- Der Thread --------------------------------------------------------- */

void net_kick(struct netif *n)
{
    n->seen = 1;
    net_work();
}

void net_at(uint32_t t)
{
    if (BEFORE(t, next_at)) {
        next_at = t;
        if (current != me)
            event_set(&ev);             /* frueher, als er schlaeft */
    }
}

/* Kommt von einer Karte nie ein Interrupt, obwohl sie etwas hat (UEFI-Rechner
 * leiten INTx nicht immer an den 8259A), wird sie abgefragt */
static void check_irq(struct netif *n, uint32_t before)
{
    if (!n->irq) {
        net_at(net_ms + 10);
        return;
    }
    if (n->seen)
        return;
    if (n->rx_ok != before && ++n->miss == 3) {
        kprintf("%s: Interrupt bleibt aus, Abfrage statt Interrupt\n", n->name);
        n->irq = 0;
    }
    if (net_ms - n->sent < 3000)        /* sonst schlafen: ungefragt kommt */
        net_at(net_ms + 100);           /* selten etwas */
}

static void net_round(void)             /* ein Durchgang, unter net_lock */
{
    unsigned i;
    next_at = net_ms + 60000;           /* haelt net_ms vergleichbar */
    for (i = 0; i < NNETIF && netifs[i]; i++) {
        uint32_t before = netifs[i]->rx_ok;
        netifs[i]->poll(netifs[i]);
        check_irq(netifs[i], before);
        if (netifs[i]->ip && netifs[i]->cfg.lease &&
            !BEFORE(clock_s(), netifs[i]->lease_end)) {
            netifs[i]->ip = 0;          /* abgelaufen, niemand erneuert */
            memset(&netifs[i]->cfg.ip, 0, 16);
        }
    }
    lo_poll(&lo);
    sock_reap();
    arp_run();
    tcp_run();
    if (lo_n)
        net_at(net_ms);
}

static void net_thread(void *arg)
{
    uint32_t busy = 0;                  /* net_ms, seit er nicht mehr schlief */
    (void)arg;
    me = current;
    for (;;) {
        uint32_t wait;
        mutex_lock(&net_lock);
        wait = next_at - clock_ms();
        mutex_unlock(&net_lock);
        if ((int32_t)wait > 0 && !work) {
            wait_one(&ev, wait);
            busy = clock_ms();
            continue;                   /* die Frist kann neu sein */
        }
        if (clock_ms() - busy > 50) {   /* kommt schneller, als er schafft: die */
            thread_sleep(1);            /* Programme sollen trotzdem laufen */
            busy = clock_ms();
        }
        work = 0;
        net_enter();
        net_round();
        net_leave();
    }
}

int netif_add(struct netif *n)
{
    unsigned i;
    uint32_t l;
    struct thread *t;

    if (!net_on) {
        mutex_init(&net_lock);
        event_init(&ev, WO_AUTO, 0);
        t = thread_create(net_thread, 0, PRIO_HIGH, "Netz");
        if (!t)
            return -1;
        thread_put(t);
        net_ms = next_at = clock_ms();
        net_on = 1;
    }
    mutex_lock(&net_lock);
    for (i = 0; i < NNETIF && netifs[i]; i++)
        ;
    if (i < NNETIF) {
        n->nr = (uint8_t)i;
        netifs[i] = n;
        l = n->link(n);
        kprintf("%s: Karte %u, %02x-%02x-%02x-%02x-%02x-%02x, ", n->name, i,
                n->mac[0], n->mac[1], n->mac[2], n->mac[3], n->mac[4],
                n->mac[5]);
        if (n->irq)
            kprintf("IRQ %u, ", n->irq);
        kprintf(l & NKNF_LINK ? "%u Mbit/s\n" : "kein Kabel\n",
                (unsigned)(l >> 8));
        net_work();
    }
    mutex_unlock(&net_lock);
    return i < NNETIF ? 0 : -1;
}

/* --- NK_NETINFO, NK_NETSET ---------------------------------------------- */

int32_t net_info(uint32_t nr, uint32_t user)
{
    struct nk_netif i;
    struct netif *n;
    uint32_t l, now = clock_s();

    if (nr >= NNETIF || !netifs[nr])
        return NK_E_NOTFOUND;
    n = netifs[nr];
    memset(&i, 0, sizeof i);
    mutex_lock(&net_lock);
    memcpy(i.name, n->name, sizeof i.name);
    memcpy(i.mac, n->mac, 6);
    i.mtu = 1500;
    i.irq = n->irq;
    i.io = n->io;
    l = n->link(n);
    i.mbit = l >> 8;
    i.flags = l & 0xFF;
    i.rx_ok = n->rx_ok;
    i.tx_ok = n->tx_ok;
    i.rx_err = n->rx_err;
    i.tx_err = n->tx_err;
    i.rx_drop = n->rx_drop;
    i.cfg = n->cfg;
    if (i.cfg.lease)
        i.cfg.lease = BEFORE(now, n->lease_end) ? n->lease_end - now : 0;
    mutex_unlock(&net_lock);
    return copy_out(user, &i, sizeof i);
}

int32_t net_set(uint32_t nr, uint32_t user)
{
    struct nk_netcfg c;
    struct ipaddr ip, gw;
    struct netif *n;
    uint32_t a;
    unsigned i;
    int32_t r = copy_in(&c, user, sizeof c);

    if (r)
        return r;
    if (nr >= NNETIF || !netifs[nr])
        return NK_E_NOTFOUND;
    n = netifs[nr];
    memcpy(&ip, c.ip, 16);
    memcpy(&gw, c.gw, 16);
    a = is_v4(&ip) ? swap32(ip.w[3]) : 0;
    if (a && (c.plen < 97 || c.plen > 128 || a >> 28 >= 14 || a >> 24 == 127))
        return NK_E_ARG;
    c.domain[sizeof c.domain - 1] = 0;
    if (c.lease > 0x3FFFFFFF)           /* 34 Jahre, sonst irrt BEFORE */
        c.lease = 0x3FFFFFFF;
    mutex_lock(&net_lock);
    for (i = 0; i < NARP; i++)
        if (arp[i].n == n) {            /* anderes Netz, andere Nachbarn */
            kfree(arp[i].wait);
            memset(&arp[i], 0, sizeof arp[i]);
        }
    n->ip = a;
    n->mask = a ? 0xFFFFFFFFUL << (128 - c.plen) : 0;
    n->gw = is_v4(&gw) ? swap32(gw.w[3]) : 0;
    n->cfg = c;
    n->lease_end = clock_s() + c.lease;
    mutex_unlock(&net_lock);
    return 0;
}
