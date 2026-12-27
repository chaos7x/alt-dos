/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Adresse der Netzkarten: DHCP (RFC 2131) oder fest
 *
 *   DHCP                          Dienst fuer alle Karten (RUN= in CONFIG.SYS)
 *   DHCP /IP:a.b.c.d/n [/GW:a.b.c.d] [/DNS:a.b.c.d[,a.b.c.d]] [/IF:n]
 *                                 feste Adresse eintragen, fertig
 *   DHCP /RENEW:n, /FREE:n        einmal, fuer IPCONFIG
 *   /NAME:x                       Rechnername fuer den Server
 *
 * Ohne Netzkarte endet er sofort. Sonst schlaeft er, bis eine Adresse
 * erneuert werden will; nachgesehen wird spaetestens alle fuenf Minuten, ohne
 * Kabel alle fuenf Sekunden. Laeuft eine ab, nimmt sie der Kernel weg. */
#include "nk.h"

#define MAXIF   4
static const uint8_t v4[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF };
static char host[32] = "ATDOS";
static struct nk_netif ni;
static struct { uint32_t next, wait; } st[MAXIF];       /* Sekunden */

static struct msg {
    uint8_t  op, htype, hlen, hops;
    uint32_t xid;
    uint16_t secs, flags;
    uint32_t ciaddr, yiaddr, siaddr, giaddr;
    uint8_t  chaddr[16], sname[64], file[128];
    uint32_t magic;
    uint8_t  opt[312];
} m;
_Static_assert(sizeof m == 552, "Aufbau");

#define MAGIC   0x63538263UL            /* 99.130.83.99, wie es daliegt */
enum { DISCOVER = 1, OFFER, REQUEST, DECLINE, ACK, NAK, RELEASE };

void *memset(void *d, int c, uint32_t n)
{
    char *p = d;
    while (n--)
        *p++ = (char)c;
    return d;
}
void *memcpy(void *d, const void *s, uint32_t n)
{
    char *p = d;
    const char *q = s;
    while (n--)
        *p++ = *q++;
    return d;
}

static uint32_t now(void)               /* Sekunden seit dem Start */
{
    uint64_t us;
    uint32_t hi, lo;
    nk1(NK_CLOCK, &us);
    hi = (uint32_t)(us >> 32);
    lo = (uint32_t)us;
    __asm__("divl %2" : "+a"(lo), "+d"(hi) : "r"(1000000));
    return lo;
}

static uint32_t swap(uint32_t v)
{
    __asm__("bswap %0" : "+r"(v));
    return v;
}

static void say(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    nk_write(1, s, n);
}
static char *dec(char *p, uint32_t v)
{
    char t[10];
    int i = 0;
    do
        t[i++] = (char)('0' + v % 10);
    while (v /= 10);
    while (i)
        *p++ = t[--i];
    return p;
}
static void show(unsigned nr, const char *was)  /* "Karte 0: 10.0.2.15 ..." */
{
    char b[40], *p;
    unsigned i;
    say("Karte ");
    *dec(b, nr) = 0;
    say(b);
    say(": ");
    for (p = b, i = 12; i < 16; i++) {
        p = dec(p, ni.cfg.ip[i]);
        *p++ = i < 15 ? '.' : 0;
    }
    if (ni.cfg.ip[12])
        say(b);
    say(was);
}

/* --- Pakete ------------------------------------------------------------- */

static uint8_t *put(uint8_t *o, unsigned code, unsigned n, const void *d)
{
    *o++ = (uint8_t)code;
    *o++ = (uint8_t)n;
    memcpy(o, d, n);
    return o + n;
}

static const uint8_t *get(unsigned code, unsigned min)
{
    const uint8_t *o = m.opt, *e = o + sizeof m.opt;
    while (o + 1 < e && *o != 255) {
        if (!*o) {
            o++;
            continue;
        }
        if (o + 2 + o[1] > e)
            break;
        if (*o == code && o[1] >= min)
            return o + 1;               /* Laenge, dahinter der Inhalt */
        o += 2 + o[1];
    }
    return 0;
}

static int32_t send(int32_t h, unsigned type, uint32_t xid, uint32_t ip,
                    uint32_t server, uint32_t to)
{
    static const uint8_t want[] = { 1, 3, 6, 15, 51, 54, 58 };
    struct nk_addr a;
    uint8_t t = (uint8_t)type, *o = m.opt;
    uint8_t id[7];
    unsigned n;

    memset(&m, 0, sizeof m);
    m.op = 1;
    m.htype = 1;
    m.hlen = 6;
    m.xid = xid;
    memcpy(m.chaddr, ni.mac, 6);
    m.magic = MAGIC;
    o = put(o, 53, 1, &t);
    id[0] = 1;
    memcpy(id + 1, ni.mac, 6);
    o = put(o, 61, 7, id);
    if (type == RELEASE || (type == REQUEST && !server))
        m.ciaddr = ip;                  /* die Adresse gilt noch */
    else if (ip)
        o = put(o, 50, 4, &ip);
    if (server)
        o = put(o, 54, 4, &server);
    for (n = 0; host[n]; n++)
        ;
    if (type != RELEASE) {
        o = put(o, 12, n, host);
        o = put(o, 55, sizeof want, want);
    }
    *o = 255;
    memset(&a, 0, sizeof a);
    memcpy(a.ip, v4, 12);
    memcpy(a.ip + 12, &to, 4);
    a.port = 67;
    return nk4(NK_SENDTO, h, &m, sizeof m, &a);
}

/* Antwort der Art type (oder NAK) bis zur Frist; ihre Art, 0 = keine */
static unsigned answer(int32_t h, uint32_t xid, unsigned type, uint32_t ms)
{
    uint64_t t, end;
    int32_t r;
    nk1(NK_CLOCK, &t);
    end = t + ms * 1000ULL;
    for (;;) {
        const uint8_t *o;
        nk1(NK_CLOCK, &t);
        if (t >= end)
            return 0;
        memset(&m, 0, sizeof m);
        r = nk5(NK_RECVFROM, NK_U(h), NK_U(&m), sizeof m, 0,
                (uint32_t)(end - t) / 1000 + 1);
        if (r < 244 || m.op != 2 || m.xid != xid || m.magic != MAGIC)
            continue;
        o = get(53, 1);
        if (o && (o[1] == type || (type == ACK && o[1] == NAK)))
            return o[1];
    }
}

static int32_t sock(unsigned nr)
{
    struct nk_addr a;
    int32_t h = nk1(NK_SOCKET, NKN_UDP), r;
    memset(&a, 0, sizeof a);
    a.port = 68;
    a.ifc = (uint8_t)(nr + 1);
    r = h < 0 ? h : nk3(NK_SOCKCTL, h, NKN_BIND, &a);
    if (h >= 0 && r) {
        nk1(NK_CLOSE, h);
        return r;                       /* gerade ein anderer DHCP */
    }
    return h;
}

static void take(unsigned nr)           /* ACK eintragen */
{
    struct nk_netcfg *c = &ni.cfg;
    const uint8_t *o;
    unsigned i, n;

    memset(c, 0, sizeof *c);
    memcpy(c->ip, v4, 12);
    memcpy(c->ip + 12, &m.yiaddr, 4);
    c->kind = NKN_DHCP;
    c->plen = 96 + 24;
    o = get(1, 4);
    if (o)
        for (c->plen = 96, i = 0; i < 32 && o[1 + i / 8] >> (7 - i % 8) & 1; i++)
            c->plen++;
    o = get(3, 4);
    if (o) {
        memcpy(c->gw, v4, 12);
        memcpy(c->gw + 12, o + 1, 4);
    }
    o = get(6, 4);
    for (i = 0; o && i < 2 && i * 4 + 4 <= o[0]; i++) {
        memcpy(c->dns[i], v4, 12);
        memcpy(c->dns[i] + 12, o + 1 + i * 4, 4);
    }
    o = get(54, 4);
    if (o) {
        memcpy(c->dhcp, v4, 12);
        memcpy(c->dhcp + 12, o + 1, 4);
    }
    o = get(15, 1);
    if (o) {
        n = o[0] < sizeof c->domain ? o[0] : sizeof c->domain - 1;
        memcpy(c->domain, o + 1, n);
    }
    o = get(51, 4);
    memcpy(&i, o ? o + 1 : (const uint8_t *)"\0\1\x51\x80", 4);
    c->lease = i ? swap(i) : 60;
    if (c->lease == 0xFFFFFFFFUL)
        c->lease = 0;                   /* fuer immer */
    nk2(NK_NETSET, nr, c);
}

/* Karte nr (ni ist aktuell): erneuern, sonst neu holen. 0 = hat eine */
static int lease(unsigned nr)
{
    uint32_t xid, ip = 0, srv = 0, w;
    unsigned i, r = 0;
    int32_t h = sock(nr);
    const uint8_t *o;

    if (h < 0)
        return -1;
    nk2(NK_RANDOM, &xid, sizeof xid);
    if (ni.cfg.kind == NKN_DHCP && ni.cfg.ip[12]) {
        memcpy(&ip, ni.cfg.ip + 12, 4);
        memcpy(&srv, ni.cfg.dhcp + 12, 4);
        for (i = 0; i < 2 && !r; i++)   /* erst sein Server, dann jeder */
            if (send(h, REQUEST, xid, ip, 0, i ? 0xFFFFFFFFUL : srv) >= 0)
                r = answer(h, xid, ACK, 2000);
        if (!r) {                       /* alte gilt weiter */
            nk1(NK_CLOSE, h);
            return -1;
        }
        if (r == NAK) {
            memset(&ni.cfg, 0, sizeof ni.cfg);
            ni.cfg.kind = NKN_DHCP;
            nk2(NK_NETSET, nr, &ni.cfg);
        }
    }
    for (i = 0, w = 1000; r != ACK && i < 4; i++, w *= 2) {
        if (send(h, DISCOVER, xid, 0, 0, 0xFFFFFFFFUL) < 0)
            break;
        if (answer(h, xid, OFFER, w) != OFFER)
            continue;
        o = get(54, 4);
        if (!o)
            continue;
        memcpy(&srv, o + 1, 4);
        ip = m.yiaddr;
        if (send(h, REQUEST, xid, ip, srv, 0xFFFFFFFFUL) >= 0)
            r = answer(h, xid, ACK, 2000);
    }
    if (r == ACK && m.yiaddr)
        take(nr);
    nk1(NK_CLOSE, h);
    return r == ACK ? 0 : -1;
}

static void release(unsigned nr)
{
    uint32_t xid, ip, srv;
    int32_t h;
    if (ni.cfg.kind == NKN_DHCP && ni.cfg.ip[12] && (h = sock(nr)) >= 0) {
        nk2(NK_RANDOM, &xid, sizeof xid);
        memcpy(&ip, ni.cfg.ip + 12, 4);
        memcpy(&srv, ni.cfg.dhcp + 12, 4);
        send(h, RELEASE, xid, ip, srv, srv);
        nk_sleep(50);                   /* erst muss er weg sein */
        nk1(NK_CLOSE, h);
    }
    memset(&ni.cfg, 0, sizeof ni.cfg);
    ni.cfg.kind = NKN_DHCP;
    ni.cfg.rsv = 1;                     /* freigegeben: Dienst laesst sie */
    nk2(NK_NETSET, nr, &ni.cfg);
}

/* --- Dienst ------------------------------------------------------------- */

static uint32_t look(unsigned nr)       /* Sekunden bis zum naechsten Mal */
{
    uint32_t t = now();
    if (ni.cfg.kind == NKN_FIXED || ni.cfg.rsv)
        return 300;
    if (!(ni.flags & NKNF_LINK))
        return 5;
    if (ni.cfg.ip[12]) {
        uint32_t half;
        if (!st[nr].next || !ni.cfg.lease)
            st[nr].next = t + ni.cfg.lease / 2;     /* holte ein anderer */
        if (!ni.cfg.lease)
            return 300;
        half = st[nr].next > t ? st[nr].next - t : 0;
        if (half)
            return half < 300 ? half : 300;
    }
    if (!lease(nr)) {
        st[nr].wait = 0;
        st[nr].next = now() + ni.cfg.lease / 2;
        return ni.cfg.lease && ni.cfg.lease < 600 ? ni.cfg.lease / 2 + 1 : 300;
    }
    st[nr].wait = !st[nr].wait ? 8 : st[nr].wait < 256 ? st[nr].wait * 2 : 300;
    return st[nr].wait;
}

static void serve(void)
{
    unsigned nr;
    for (;;) {
        uint32_t w = 300, x;
        for (nr = 0; nr < MAXIF && !nk2(NK_NETINFO, nr, &ni); nr++) {
            x = look(nr);
            if (x < w)
                w = x;
        }
        nk_sleep((w ? w : 1) * 1000);
    }
}

/* --- Aufruf ------------------------------------------------------------- */

static const char *addr(const char *s, uint8_t *a)      /* 0 = keine */
{
    unsigned i, v;
    for (i = 0; i < 4; i++) {
        if (*s < '0' || *s > '9')
            return 0;
        for (v = 0; *s >= '0' && *s <= '9'; s++)
            if ((v = v * 10 + (unsigned)(*s - '0')) > 255)
                return 0;
        a[12 + i] = (uint8_t)v;
        if (i < 3 && *s++ != '.')
            return 0;
    }
    memcpy(a, v4, 12);
    return s;
}

static int is(const char **s, const char *w)
{
    const char *p = *s;
    for (; *w; w++, p++)
        if (*p != *w && *p - 32 != *w)
            return 0;
    *s = p;
    return 1;
}

static unsigned num(const char **s)
{
    unsigned v = 0;
    while (**s >= '0' && **s <= '9')
        v = v * 10 + (unsigned)(*(*s)++ - '0');
    return v;
}

static void __attribute__((noreturn)) bad(void)
{
    say("DHCP [/NAME:x]\n"
        "DHCP /IP:a.b.c.d/n [/GW:a.b.c.d] [/DNS:a.b.c.d[,a.b.c.d]] [/IF:Karte]\n"
        "Ohne Angabe holt und erneuert es Adressen vom DHCP-Server.\n");
    nk_exit(1);
}

void _start(const char *s)
{
    struct nk_netcfg c;
    unsigned nr = 0, cmd = 0, i;
    int32_t r;

    memset(&c, 0, sizeof c);
    while (*s) {
        if (*s == ' ' || *s == '\t') {
            s++;
            continue;
        }
        if (is(&s, "/IP:")) {
            s = addr(s, c.ip);
            if (!s)
                bad();
            c.plen = 96 + 24;
            if (*s == '/') {
                s++;
                i = num(&s);
                if (!i || i > 32)
                    bad();
                c.plen = (uint8_t)(96 + i);
            }
            cmd = 1;
        } else if (is(&s, "/GW:"))
            s = addr(s, c.gw);
        else if (is(&s, "/DNS:")) {
            s = addr(s, c.dns[0]);
            if (s && *s == ',')
                s = addr(s + 1, c.dns[1]);
        } else if (is(&s, "/IF:"))
            nr = num(&s);
        else if (is(&s, "/NAME:")) {
            for (i = 0; *s && *s != ' '; s++)
                if (i < sizeof host - 1)
                    host[i++] = *s;
            host[i] = 0;
        } else if (is(&s, "/RENEW:")) {
            cmd = 2;
            nr = num(&s);
        } else if (is(&s, "/FREE:")) {
            cmd = 3;
            nr = num(&s);
        } else
            bad();
        if (!s || (*s && *s != ' '))
            bad();
    }
    r = nk2(NK_NETINFO, nr, &ni);
    if (r) {
        if (cmd)
            say(r == NK_E_NONET ? "Keine Netzkarte.\n" : "Diese Karte gibt es nicht.\n");
        nk_exit(cmd != 0);
    }
    if (!cmd)
        serve();
    if (cmd == 1) {
        c.kind = NKN_FIXED;
        r = nk2(NK_NETSET, nr, &c);
        if (r)
            say("Die Adresse geht nicht.\n");
        nk2(NK_NETINFO, nr, &ni);
        if (!r)
            show(nr, " (fest)\n");
        nk_exit(r != 0);
    }
    if (cmd == 3)
        release(nr);
    else if (lease(nr)) {
        show(nr, " - kein DHCP-Server antwortet\n");
        nk_exit(1);
    }
    nk_exit(0);
}
