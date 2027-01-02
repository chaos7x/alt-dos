/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - der Netzcode (net/) auf dem Baurechner, zum Pruefen mit ASan
 *
 *   nethost [Zahl der Laeufe [Anfangszahl]]
 *
 * Beide Seiten einer TCP-Verbindung sind derselbe Stapel: sie sprechen ueber die
 * Schleife, und zwischen Senden und Empfangen sitzt ein Kabel, das Rahmen verliert,
 * vertauscht, verdoppelt und verfaelscht. Die Uhr ist nachgemacht, Threads gibt es
 * keine: wer wartet, laesst das Netz weiterlaufen. Geprueft wird, dass
 *   - jeder gesendete Rahmen in sich stimmt (Laengen, Schalter, Fenster, Summen),
 *   - alle Daten unveraendert ankommen und beide Enden sauber schliessen,
 *   - ganz zufaellige Rahmen nichts umwerfen und
 *   - danach kein Speicher fehlt. */
#include "net/net.c"

extern int printf(const char *, ...);
extern int vprintf(const char *, __builtin_va_list);
extern int atoi(const char *);
extern void *malloc(size_t), *aligned_alloc(size_t, size_t), free(void *),
    exit(int) __attribute__((noreturn));

static uint32_t zufall, pages, blocks, laute, verlust, schaden;
static uint64_t uhr;
struct thread *current;

static uint32_t rnd(void)
{
    zufall ^= zufall << 13;
    zufall ^= zufall >> 17;
    return zufall ^= zufall << 5;
}
static void __attribute__((noreturn)) fehler(const char *was)
{
    printf("FEHLER %s (Uhr %u ms)\n", was, (unsigned)net_ms);
    exit(1);
}

/* --- was der Kernel sonst stellt ---------------------------------------- */

uint32_t rnd32(void) { return rnd(); }
uint64_t hal_clock(void) { return uhr; }
static uint32_t speicher = 8000;
uint32_t pmem_total_pages(void) { return speicher; }
void *kmalloc(size_t n) { if (n > 2032) fehler("kmalloc"); blocks++; return malloc(n); }
void kfree(void *p) { if (p) blocks--, free(p); }
uint32_t page_alloc(void) { pages++; return (uint32_t)aligned_alloc(4096, 4096); }
void page_free(uint32_t p) { pages--; free((void *)p); }
void *hal_p2v(uint32_t p) { return (void *)p; }
int copy_in(void *d, uint32_t u, uint32_t n) { memcpy(d, (void *)u, n); return 0; }
int copy_out(uint32_t u, const void *s, uint32_t n) { memcpy((void *)u, s, n); return 0; }
void mutex_init(struct mutex *m) { memset(m, 0, sizeof *m); }
int mutex_lock(struct mutex *m) { if (m->o.count++) fehler("Sperre doppelt"); return 0; }
void mutex_unlock(struct mutex *m) { if (--m->o.count) fehler("Sperre frei"); }
void event_init(struct waitobj *o, int t, int set) { o->type = (uint8_t)t; o->count = set; }
void event_set(struct waitobj *o) { o->count = 1; }
void event_reset(struct waitobj *o) { o->count = 0; }
struct thread *thread_create(void (*f)(void *), void *a, int p, const char *n)
{
    (void)f; (void)a; (void)p; (void)n;
    return (struct thread *)1;
}
void kobj_put(struct kobj *k) { (void)k; }
int wait_one(struct waitobj *o, uint32_t ms) { (void)o; (void)ms; return 0; }
void kprintf(const char *f, ...)
{
    __builtin_va_list a;
    __builtin_va_start(a, f);
    if (laute)
        vprintf(f, a);
    __builtin_va_end(a);
}

/* --- das Kabel ---------------------------------------------------------- */



static void pruef(const uint8_t *f, uint32_t len)
{
    const uint8_t *h = f + 14, *t = h + 20;
    uint32_t tot = N16(h + 2), hl, fl;
    if (len < 60 || len > ETH_MAX || N16(f + 12) != 0x0800 || h[0] != 0x45 || tot + 14 > len ||
        net_fold(net_sum(h, 20, 0)))
        fehler("IP-Kopf gesendet");
    if (h[9] != 6)
        return;
    hl = (t[12] >> 4) * 4U;
    fl = t[13];
    {
        struct ipaddr a = from_v4(N32(h + 12)), b = from_v4(N32(h + 16));
        if (l4_sum(&a, &b, 6, t, tot - 20))
            fehler("TCP-Summe gesendet");
    }
    if (hl < 20 || hl > tot - 20 || t[12] & 15 || fl & 0xE0 ||
        (fl & 2 && (fl & 5 || tot - 20 - hl)) || (fl & 4 && fl & 3))
        fehler("TCP-Kopf gesendet");
}

static uint32_t verl, vert, dopp, kaputt;
static void kabel(void)                 /* alles, was neu in lo_q liegt */
{
    struct list *l, *n;
    for (l = lo_q.next; l != &lo_q; l = n) {
        struct lopkt *p = list_entry(l, struct lopkt, node);
        n = l->next;
        pruef(p->f + 2, p->len);
        if (rnd() % 100 < verlust) {
            list_del(l);
            lo_n--;
            kfree(p);
            verl++;
        } else if (rnd() % 100 < verlust && n != &lo_q) {
            list_del(l);                /* hinter den naechsten */
            list_before(n->next, l);
            vert++;
        } else if (rnd() % 100 < verlust) {
            struct lopkt *q = kmalloc(sizeof *q);
            memcpy(q, p, sizeof *q);
            list_before(l, &q->node);
            lo_n++;
            dopp++;
        } else if (schaden && rnd() % 100 < schaden) {
            p->f[2 + 14 + rnd() % (p->len - 14)] ^= (uint8_t)(1 << rnd() % 8);
            kaputt++;
        }
    }
}

static void lauf(void)                  /* ein Durchgang des Netz-Threads */
{
    uint32_t d;
    net_enter();
    net_round();
    kabel();
    d = next_at - net_ms;
    net_leave();
    if (lo_n || work)
        d = rnd() % 3;                  /* Laufzeit */
    work = 0;
    uhr += hal_ms((int32_t)d > 0 ? d : 0) + 1;
}

static void leser(void);
int wait_user(struct waitobj *const *o, unsigned n, int all, uint32_t ms)
{
    uint32_t i;
    (void)n; (void)all;
    for (i = 0; !o[0]->count; i++) {
        if (!ms)
            return WAIT_TIMEOUT;
        if (i > 200000)
            fehler("wartet ewig");
        lauf();
        leser();
    }
    if (o[0]->type == WO_AUTO)
        o[0]->count = 0;
    return 0;
}
void thread_sleep(uint32_t ms) { uhr += hal_ms(ms); lauf(); }

#include "net/sock.c"
#undef F_FIN
#include "net/tcp.c"

/* --- Pruefungen --------------------------------------------------------- */

static uint32_t voll;                   /* so lange liest niemand */
static uint8_t byte(uint32_t i, uint32_t s) { return (uint8_t)((i * 0x9E3779B1UL + s) >> 24); }

static struct sock *srv_, *cl, *an;     /* Dienst, Anrufer, angenommen */
static uint32_t rn[2], faul, aus[2];    /* gelesen an/cl; 0..: so selten liest er */

static void lies(struct sock *s, unsigned k)
{
    static uint8_t b[20000];
    uint32_t i;
    int32_t r;
    if (!s || aus[k] || rnd() % (faul + 1))
        return;
    r = sock_recv(s, (uint32_t)b, 1 + rnd() % sizeof b, 0, 0);
    if (r == NK_E_TIMEOUT)
        return;
    if (r < 0)
        printf("%d, Ende %u, gelesen %u\n", (int)r, k, (unsigned)rn[k]), fehler("Lesen bricht ab");
    for (i = 0; i < (uint32_t)r; i++)
        if (b[i] != byte(rn[k] + i, k))
            fehler("Inhalt falsch");
    rn[k] += (uint32_t)r;
    if (!r)
        aus[k] = 1;
}
static void leser(void)
{
    if (voll && voll--)
        return;
    lies(an, 0);
    lies(cl, 1);
}

static struct nk_addr adr(uint32_t ip, unsigned port)
{
    struct nk_addr a;
    struct ipaddr i = from_v4(ip);
    memset(&a, 0, sizeof a);
    memcpy(a.ip, &i, 16);
    a.port = (uint16_t)port;
    return a;
}

static void strom(uint32_t n0, uint32_t n1, uint32_t stueck)
{
    static uint8_t b[150000];
    struct nk_addr a = adr(0x7F000001, 99);
    struct kobj *k = 0;
    uint32_t sn[2] = { 0, 0 }, n[2] = { n0, n1 }, i, j, l, zu[2] = { 0, 0 };
    int32_t r;

    rn[0] = rn[1] = aus[0] = aus[1] = 0;
    srv_ = (struct sock *)sock_new(NKN_TCP);
    an = cl = 0;
    if (sock_ctl(srv_, NKN_BIND, (uint32_t)&a, 0) || sock_ctl(srv_, NKN_LISTEN, 0, 3))
        fehler("LISTEN");
    {
        struct sock *c = (struct sock *)sock_new(NKN_TCP);
        if ((r = sock_ctl(c, NKN_CONNECT, (uint32_t)&a, 60000)) != 0)
            fehler("CONNECT");
        if (sock_accept(srv_, 60000, &k))
            fehler("ACCEPT");
        an = (struct sock *)k;
        cl = c;
    }
    for (i = 0; !aus[0] || !aus[1]; i++) {
        struct sock *s;
        if (i > 400000)
            fehler("Strom steht");
        j = rnd() & 1;                  /* j: Richtung; 0 = cl an an */
        s = j ? an : cl;
        if (sn[j] < n[j]) {
            l = 1 + rnd() % stueck;
            if (l > n[j] - sn[j])
                l = n[j] - sn[j];
            if (sock_ctl(s, NKN_STATE, 0, 0) & NKN_CAN_WRITE) {
                for (r = 0; r < (int32_t)l; r++)
                    b[r] = byte(sn[j] + (uint32_t)r, j);
                if (sock_send(s, (uint32_t)b, l, 0) != (int32_t)l)
                    fehler("Senden bricht ab");
                sn[j] += l;
            }
        } else if (!zu[j]) {
            zu[j] = 1;
            if (sock_ctl(s, NKN_SHUTDOWN, 0, 0))
                fehler("SHUTDOWN");
        }
        leser();
        lauf();
    }
    if (rn[0] != n0 || rn[1] != n1)
        fehler("Laenge falsch");
    sock_close(&an->k);
    sock_close(&cl->k);
    sock_close(&srv_->k);
    an = cl = 0;
    for (i = 0; !list_empty(&socks) || lo_n; i++) {
        if (i > 20000)
            fehler("Socket bleibt");
        lauf();
    }
}

static void datagramme(uint32_t n)
{
    struct nk_addr a = adr(0x7F000001, 77);
    struct sock *s = (struct sock *)sock_new(NKN_UDP), *c = (struct sock *)sock_new(NKN_UDP);
    uint8_t b[1500];
    uint32_t i;
    sock_ctl(s, NKN_BIND, (uint32_t)&a, 0);
    for (i = 0; i < n; i++) {
        uint32_t l = rnd() % 100;
        if (sock_send(c, (uint32_t)b, l, (uint32_t)&a) != (int32_t)l)
            fehler("UDP senden");
        lauf();
        lauf();
        if (sock_recv(s, (uint32_t)b, sizeof b, 0, 5) != (int32_t)l)
            fehler("UDP kommt nicht an");
    }
    sock_close(&s->k);
    sock_close(&c->k);
    lauf();
    lauf();
}

/* beliebige Rahmen an eine Karte, halb richtig, damit sie tief hineinkommen */
static uint8_t txb[ETH_MAX];
static uint8_t *c_txbuf(struct netif *n) { (void)n; return txb; }
static void c_send(struct netif *n, uint32_t len)
{
    (void)n;
    if (len < 60 || len > ETH_MAX)
        fehler("Rahmenlaenge");
    if (N16(txb + 12) == 0x0800)
        pruef(txb, len);
}
static uint32_t c_link(struct netif *n) { (void)n; return 100UL << 8 | 3; }
static void c_poll(struct netif *n) { (void)n; }

static void unfug(struct netif *n, uint32_t runden)
{
    struct nk_addr a = adr(0, 99), u = adr(0, 77), z = adr(0x0A000002, 80);
    struct sock *s = (struct sock *)sock_new(NKN_TCP), *d = (struct sock *)sock_new(NKN_UDP),
                *v = (struct sock *)sock_new(NKN_TCP);
    sock_ctl(s, NKN_BIND, (uint32_t)&a, 0);
    sock_ctl(s, NKN_LISTEN, 0, 8);
    sock_ctl(d, NKN_BIND, (uint32_t)&u, 0);
    sock_ctl(d, NKN_CONNECT, (uint32_t)&z, 0);
    while (runden--) {
        uint32_t len = 42 + rnd() % (rnd() & 1 ? 60 : ETH_MAX - 41), i, l;
        uint8_t *f = malloc(len), *h = f + 14, *t = h + 20;
        struct ippkt p;
        for (i = 0; i < len; i++)
            f[i] = (uint8_t)(rnd() >> 9);
        S16(f + 12, rnd() % 8 ? 0x0800 : 0x0806);
        if (N16(f + 12) == 0x0806) {
            if (rnd() & 7) {
                S32(f + 14, 0x00010800UL);
                S32(f + 18, 0x06040000UL | (1 + (rnd() & 1)));
                S32(f + 28, 0x0A000002 + rnd() % 40);
                S32(f + 38, 0x0A000001);
            }
        } else if (rnd() & 15) {
            h[0] = rnd() % 8 ? 0x45 : (uint8_t)(0x40 | (rnd() & 15));
            S16(h + 2, rnd() & 7 ? len - 14 : rnd());
            S16(h + 6, rnd() & 15 ? 0 : rnd());
            h[9] = rnd() & 3 ? 6 : rnd() & 1 ? 17 : 1;
            S32(h + 12, 0x0A000002 + rnd() % 3);
            S32(h + 16, 0x0A000001);
            l = len - 34;
            if (h[9] == 6 && l >= 20) {
                struct list *e;
                S16(t, 1024 + rnd() % 3);
                S16(t + 2, 99);
                t[12] = (uint8_t)(rnd() & 3 ? 0x50 : rnd() & 0xF0);
                t[13] = (uint8_t)(rnd() & 1 ? 2 : rnd() & 31);
                /* eine Verbindung treffen: Nummern in ihrer Naehe */
                for (e = socks.next; e != &socks && rnd() & 7; e = e->next) {
                    struct sock *x = list_entry(e, struct sock, all);
                    if (!x->t || !x->conn || rnd() & 1)
                        continue;
                    S16(t, x->rport);
                    S16(t + 2, x->lport);
                    S32(h + 12, swap32(x->raddr.w[3]));
                    S32(t + 4, (rnd() & 7 ? x->t->rcv_nxt : x->t->adv) + (rnd() & 1 ? 0 : rnd() % 70000 - 3000));
                    S32(t + 8, x->t->snd_una + (rnd() & 1) + (rnd() & 3 ? 0 : rnd() % 3000));
                    t[13] = (uint8_t)(rnd() & 7 ? 16 | (rnd() & 9) : rnd() & 31);
                    break;
                }
                *(uint16_t *)(t + 16) = 0;
                p.src = from_v4(N32(h + 12));
                p.dst = from_v4(N32(h + 16));
                *(uint16_t *)(t + 16) = l4_sum(&p.src, &p.dst, 6, t, l);
            } else if (h[9] == 17) {
                S16(t + 2, rnd() & 1 ? 77 : 99);
                S16(t + 4, rnd() & 3 ? l : rnd());
                S16(t + 6, 0);
            } else if (h[9] == 1) {
                t[0] = (uint8_t)(rnd() & 1 ? 3 : rnd() & 15);
                S16(t + 2, 0);
                *(uint16_t *)(t + 2) = net_fold(net_sum(t, l, 0));
            }
            S16(h + 10, 0);
            if ((h[0] & 15U) * 4 <= len - 14)
                *(uint16_t *)(h + 10) = net_fold(net_sum(h, (h[0] & 15U) * 4, 0));
        }
        net_enter();
        eth_in(n, f, len);
        net_leave();
        free(f);
        if (!(rnd() & 15)) {
            uint8_t b[3000];
            struct kobj *k;
            while (!sock_accept(s, 0, &k)) {
                struct sock *x = (struct sock *)k;
                if (rnd() & 1 && sock_ctl(x, NKN_STATE, 0, 0) & NKN_CAN_WRITE)
                    sock_send(x, (uint32_t)b, rnd() % sizeof b, 0);
                sock_recv(x, (uint32_t)b, sizeof b, 0, 0);
                if (rnd() & 1)
                    sock_ctl(x, NKN_SHUTDOWN, 0, 0);
                sock_close(k);
            }
            sock_recv(d, (uint32_t)b, sizeof b, 0, 0);
            lauf();
        }
    }
    sock_close(&s->k);
    sock_close(&d->k);
    sock_close(&v->k);
}

int main(int argc, char **argv)
{
    static struct netif karte = { .name = "Kabel", .mac = { 2, 0, 0, 0, 0, 1 }, .win = 60000,
        .poll = c_poll, .txbuf = c_txbuf, .send = c_send, .link = c_link };
    uint32_t n = argc > 1 ? (uint32_t)atoi(argv[1]) : 60, i, j, b0;
    struct nk_netcfg c;
    struct ipaddr ip = from_v4(0x0A000001);

    zufall = argc > 2 ? (uint32_t)atoi(argv[2]) * 2 + 1 : 4711;
    uhr = hal_ms(0xFFFFF000UL);         /* die Uhr in ms laeuft gleich ueber */
    netif_add(&karte);
    memset(&c, 0, sizeof c);
    memcpy(c.ip, &ip, 16);
    c.plen = 120;
    net_set(0, (uint32_t)&c);
    for (i = 0; i < 3; i++)
        lauf();
    b0 = blocks;
    datagramme(3000);
    for (i = 0; i < 20; i++) {          /* genau ein Fenster voll, dann das Ende */
        voll = 2000;
        speicher = i & 1 ? 8000 : 40000;
        strom(speicher == 8000 ? 61440 : 255 * 4096, 0, 9000);
    }
    for (i = 0; i < n; i++) {
        static const uint32_t ram[] = { 1000, 8000, 16384, 65536 };
        uint32_t g = rnd() % 4 ? 200000 : 2000000;
        speicher = ram[rnd() & 3];
        verlust = i % 4 ? rnd() % 12 : 0;
        schaden = i % 8 == 7 ? 3 : 0;
        faul = rnd() % 3 ? 0 : rnd() % 60;
        if (faul)
            g = 200000;
        strom(rnd() % g, rnd() % 3 ? rnd() % 3000 : rnd() % g, i % 3 ? 5000 : i % 2 ? 100 : 140000);
        if (pages || blocks != b0)
            fehler("Speicher fehlt nach Strom");
    }
    verlust = 5;
    unfug(&karte, n * 3000);
    for (i = 0; i < 10000 && (!list_empty(&socks) || lo_n); i++)
        lauf();
    for (j = i = 0; i < NARP; i++)
        j += arp[i].wait != 0;
    if (!list_empty(&socks) || pages || blocks != b0 + j)
        printf("Sockets %d, Seiten %u, Stuecke %d\n", !list_empty(&socks), (unsigned)pages,
               (int)(blocks - b0 - j)), fehler("Speicher fehlt nach Unfug");

    printf("%u Stroeme, %u verloren, %u vertauscht, %u doppelt, %u verfaelscht, %u Zufallsrahmen\n",
           (unsigned)n, (unsigned)verl, (unsigned)vert, (unsigned)dopp, (unsigned)kaputt,
           (unsigned)n * 3000);
    return 0;
}
