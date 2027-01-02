/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: DosNet auf die Sockets der native API, dazu der
 * Namensaufloeser (DNS, RFC 1035). Der laeuft hier im Programm: der Kernel
 * kennt nur Adressen. */
#include "lib.h"

static const uint8_t v4[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF };

static uint16_t swap(uint16_t v) { return (uint16_t)(v << 8 | v >> 8); }

/* SO_* gibt es nur hier: die native API bekommt die Frist je Aufruf */
static struct { int32_t h; uint16_t ms; uint8_t nonblock; } opt[8];
static unsigned slot(int32_t h, int neu)
{
    unsigned i;
    for (i = 0; i < 8; i++)
        if (opt[i].h == h || (neu && !opt[i].h))
            return i;
    return neu ? 0 : 8;
}

static void fresh(int32_t h)            /* die Nummer gab es schon einmal */
{
    if (h > 0 && slot(h, 0) < 8)
        memset(&opt[slot(h, 0)], 0, sizeof opt[0]);
}

static void from_sa(struct nk_addr *a, const struct fapi_sockaddr *s)
{
    memset(a, 0, sizeof *a);
    a->port = swap(s->port);
    if (s->family == AF_INET) {
        memcpy(a->ip, v4, 12);
        memcpy(a->ip + 12, s->a4, 4);
    } else
        memcpy(a->ip, s->a6, 16);
}
static void to_sa(struct fapi_sockaddr *s, const struct nk_addr *a, unsigned fam)
{
    memset(s, 0, sizeof *s);
    s->family = (uint8_t)fam;
    s->port = swap(a->port);
    s->len = fam == AF_INET ? 16 : 28;
    if (fam == AF_INET)
        memcpy(s->a4, a->ip + 12, 4);
    else
        memcpy(s->a6, a->ip, 16);
}

/* --- Sockets ------------------------------------------------------------ */

static unsigned recv(struct fapi_sockio *s, int from)
{
    struct nk_addr a;
    unsigned o = slot(s->h, 0);
    uint32_t ms = s->timeout ? s->timeout : NK_FOREVER;
    int32_t r;

    if (s->flags)
        return FAPI_ERR_NOSUPPORT;
    if (!s->timeout && o < 8)
        ms = opt[o].nonblock ? NK_NOWAIT : opt[o].ms ? opt[o].ms : NK_FOREVER;
    r = nk5(NK_RECVFROM, s->h, s->buf, s->len, from ? NK_U(&a) : 0, ms);
    if (r == NK_E_TIMEOUT && !ms)
        return FAPI_ERR_AGAIN;
    if (r >= 0 && from)
        to_sa(&s->addr, &a, s->addr.family == AF_INET ? AF_INET : AF_INET6);
    return lib_err(r);
}

static unsigned sockio(unsigned fn, struct fapi_sockio *s)
{
    struct nk_addr a;
    unsigned o;
    int32_t r;

    switch (fn) {
    case NET_BIND:
        from_sa(&a, &s->addr);          /* an eine Adresse binden: spaeter */
        return lib_err(nk3(NK_SOCKCTL, s->h, NKN_BIND, &a));
    case NET_CONNECT:
        from_sa(&a, &s->addr);
        return lib_err(nk4(NK_SOCKCTL, s->h, NKN_CONNECT, &a,
                           s->timeout ? s->timeout : 30000));
    case NET_LISTEN:
        return lib_err(nk4(NK_SOCKCTL, s->h, NKN_LISTEN, 0, s->len ? s->len : 1));
    case NET_ACCEPT:
        o = slot(s->h, 0);
        r = nk4(NK_SOCKCTL, s->h, NKN_ACCEPT, 0,
                s->timeout ? s->timeout : o == 8 ? NK_FOREVER :
                opt[o].nonblock ? NK_NOWAIT : opt[o].ms ? opt[o].ms : NK_FOREVER);
        if (r == NK_E_TIMEOUT && !s->timeout && o < 8 && opt[o].nonblock)
            return FAPI_ERR_AGAIN;
        if (r <= 0)
            return lib_err(r);
        fresh(r);
        if (!nk3(NK_SOCKCTL, r, NKN_PEER, &a))
            to_sa(&s->addr, &a, s->addr.family == AF_INET6 ? AF_INET6 : AF_INET);
        return lib_err(r);
    case NET_SEND:
        return lib_err(nk4(NK_SENDTO, s->h, s->buf, s->len, 0));
    case NET_SENDTO:
        from_sa(&a, &s->addr);
        return lib_err(nk4(NK_SENDTO, s->h, s->buf, s->len, &a));
    case NET_RECV:
    case NET_RECVFROM:
        return recv(s, fn == NET_RECVFROM);
    case NET_SHUTDOWN:
        return s->len ? lib_err(nk2(NK_SOCKCTL, s->h, NKN_SHUTDOWN)) : 0;
    case NET_GETNAME:
    case NET_GETPEER:
        r = nk3(NK_SOCKCTL, s->h, fn == NET_GETNAME ? NKN_LOCAL : NKN_PEER, &a);
        if (!r)
            to_sa(&s->addr, &a, s->addr.family == AF_INET ? AF_INET : AF_INET6);
        return lib_err(r);
    case NET_SETOPT:
        o = slot(s->h, 1);
        opt[o].h = s->h;
        if (s->len == SO_NONBLOCK)
            opt[o].nonblock = s->flags != 0;
        else if (s->len == SO_RCVTIMEO)
            opt[o].ms = s->flags;
        return 0;
    case NET_GETOPT:
        o = slot(s->h, 0);
        return o == 8 ? 0 : s->len == SO_NONBLOCK ? opt[o].nonblock
                          : s->len == SO_RCVTIMEO ? opt[o].ms : 0;
    }
    return FAPI_ERR_NOSUPPORT;
}

/* ein Programm kann dabei noch auf anderes warten: ist es so weit, kommt 0 */
__attribute__((weak)) unsigned lib_sel_extra(int32_t *h) { (void)h; return 0; }

static unsigned sock_select(struct fapi_select *s)
{
    int32_t h[NSEL_MAX + 16], r;
    unsigned i, n, k, ready, end = DosQTicks() + s->timeout / 10;

    if (!s->n || s->n > NSEL_MAX)
        return FAPI_ERR_ARG;
    for (;;) {
        for (i = n = k = ready = 0; i < s->n; i++) {
            r = nk2(NK_SOCKCTL, s->e[i].h, NKN_STATE);
            if (r < 0)
                return lib_err(r);
            s->e[i].ready = (uint8_t)(r & (s->e[i].want | SEL_ERR));
            ready += s->e[i].ready != 0;
            if (s->e[i].want & SEL_READ)
                h[n++] = s->e[i].h;
            k |= s->e[i].want & SEL_WRITE;
        }
        if (ready || !s->timeout ||
            (s->timeout != 0xFFFF && (int)(DosQTicks() - end) >= 0))
            return ready;
        /* auf Platz zum Senden gibt es kein Ereignis: kurz nachsehen */
        i = n;
        n += lib_sel_extra(h + n);
        r = nk4(NK_WAIT, h, n, NKW_ANY, k ? 10 : s->timeout == 0xFFFF ? NK_FOREVER
                : (end - DosQTicks()) * 10 + 1);
        if (r >= (int32_t)i && r < (int32_t)n)
            return 0;
    }
}

/* --- PING --------------------------------------------------------------- */

static unsigned ping(struct fapi_ping *p)
{
    static uint8_t b[1472];
    struct nk_addr a;
    uint64_t t0, t, end;
    unsigned i;
    int32_t h, r;

    if (p->len > sizeof b)
        return FAPI_ERR_ARG;
    h = nk1(NK_SOCKET, NKN_PING);
    if (h < 0)
        return lib_err(h);
    for (i = 0; i < p->len; i++)
        b[i] = (uint8_t)('a' + i % 23);
    memset(&a, 0, sizeof a);
    memcpy(a.ip, p->addr, 16);
    a.port = p->seq;
    a.ttl = (uint8_t)p->ttl_out;
    nk1(NK_CLOCK, &t0);
    r = nk4(NK_SENDTO, h, b, p->len, &a);
    end = t0 + p->timeout * 1000ULL;
    while (r >= 0) {
        nk1(NK_CLOCK, &t);
        r = t >= end ? NK_E_TIMEOUT
            : nk5(NK_RECVFROM, NK_U(h), NK_U(b), sizeof b, NK_U(&a),
                  (uint32_t)(end - t) / 1000 + 1);
        if (r < 0 || a.port != p->seq)
            continue;                   /* verspaetete Antwort auf vorige */
        nk1(NK_CLOCK, &t);
        p->rtt = (uint16_t)((uint32_t)(t - t0) / 1000);
        p->ttl = a.ttl;
        p->type = a.type;
        p->code = a.code;
        memcpy(p->from, a.ip, 16);
        break;
    }
    nk1(NK_CLOSE, h);
    return r < 0 ? lib_err(r) : 0;
}

/* --- Karten ------------------------------------------------------------- */

static void host_name(char *d)
{
    if (FAPI_FAILED(DosGetEnv("HOSTNAME", d, 32)) || !*d)
        memcpy(d, "ATDOS", 6);
}

static unsigned ifinfo(struct fapi_netif *f)
{
    static struct nk_netif k;
    uint32_t mbit;
    unsigned nr = f->ifc;
    int32_t r = nk2(NK_NETINFO, nr, &k);

    if (r)                              /* wie die 6.x hinter der letzten */
        return r == NK_E_NONET ? FAPI_ERR_NONET : FAPI_ERROR;
    memset(f, 0, sizeof *f);
    f->ifc = (uint16_t)nr;
    memcpy(f->name, k.name, sizeof f->name - 1);
    memcpy(f->mac, k.mac, 6);
    f->mtu = k.mtu;
    f->irq = (uint16_t)k.irq;
    f->io = (uint16_t)k.io;
    mbit = k.mbit / 10;
    f->link = (uint16_t)((k.flags & 3) | (mbit > 255 ? 255 : mbit) << 8);
    if (k.cfg.plen && !memcmp(k.cfg.ip, v4, 12) &&
        (k.cfg.ip[12] | k.cfg.ip[13] | k.cfg.ip[14] | k.cfg.ip[15])) {
        f->naddr = 1;
        memcpy(f->addr[0].a, k.cfg.ip, 16);
        f->addr[0].plen = k.cfg.plen;
        f->addr[0].kind = k.cfg.kind == NKN_FIXED ? NA_STATIC : NA_DHCP;
    }
    memcpy(f->gw4, k.cfg.gw, 16);
    memcpy(f->dns, k.cfg.dns, 32);
    memcpy(f->dhcp, k.cfg.dhcp, 16);
    f->lease = k.cfg.lease;
    f->rx_ok = k.rx_ok;
    f->tx_ok = k.tx_ok;
    f->rx_err = k.rx_err;
    f->tx_err = k.tx_err;
    f->rx_drop = k.rx_drop;
    host_name(f->host);
    memcpy(f->domain, k.cfg.domain, sizeof f->domain - 1);
    return 0;
}

/* erneuern oder freigeben macht DHCP.EXE, das hier nur gerufen wird */
static unsigned dhcp(const struct fapi_netcmd *c)
{
    static struct nk_netif k;
    char s[80];
    unsigned n;
    int32_t r = nk2(NK_NETINFO, c->ifc, &k);
    if (r)
        return lib_err(r);
    if (k.cfg.kind == NKN_FIXED)
        return FAPI_ERR_DENIED;
    if (FAPI_FAILED(DosGetEnv("COMSPEC", s, sizeof s)) || s[1] != ':')
        s[0] = 'C';
    memcpy(s + 1, ":\\DOS\\DHCP.EXE ", 16);
    n = c->arg ? 6 : 7;
    memcpy(s + 16, c->arg ? "/FREE:" : "/RENEW:", n);
    s[16 + n] = (char)('0' + c->ifc);
    s[17 + n] = 0;
    r = (int32_t)DosExecPgm(s, EXEC_SYNC);
    return FAPI_FAILED(r) ? (unsigned)r : 0;
}

/* --- Namen -------------------------------------------------------------- */

static uint8_t msg[512];
static unsigned mlen;

static unsigned w16(unsigned p) { return (unsigned)msg[p] << 8 | msg[p + 1]; }

/* Frage bauen; 0 = kein gueltiger Name. suffix: Domaene der Karte oder "" */
static unsigned question(const char *name, const char *suffix, uint16_t id)
{
    const char *s = name;
    unsigned p = 12, l = 0, at = 12, two = 0;
    memset(msg, 0, 12);
    msg[0] = (uint8_t)(id >> 8);
    msg[1] = (uint8_t)id;
    msg[2] = 1;                         /* bitte ganz aufloesen */
    msg[5] = 1;
    p++;
    for (;;) {
        if (!*s || *s == '.') {
            if (!l && !(!*s && p > 13))
                return 0;
            msg[at] = (uint8_t)l;
            if (l) {
                at = p++;
                l = 0;
            }
            if (!*s && !two && *suffix) {
                two = 1;
                s = suffix;
                continue;
            }
            if (!*s)
                break;
            s++;
            continue;
        }
        if (++l > 63 || p > 270)
            return 0;
        msg[p++] = (uint8_t)*s++;
    }
    msg[at] = 0;
    msg[p++] = 0;
    msg[p++] = 1;                       /* A */
    msg[p++] = 0;
    msg[p++] = 1;                       /* IN */
    return p;
}

static unsigned skip_name(unsigned p)
{
    while (p < mlen) {
        if (msg[p] >= 0xC0)
            return p + 2;
        if (!msg[p])
            return p + 1;
        p += msg[p] + 1U;
    }
    return mlen;
}

/* eine Frage an die Server; 0, FAPI_ERROR = gibt es nicht, sonst Fehler */
static unsigned ask(struct fapi_resolve *q, const char *suffix,
                    uint8_t srv[4][16], unsigned ns)
{
    unsigned try, n, an, p, e = FAPI_ERR_TIMEOUT;
    uint8_t frage[300];
    uint16_t id;

    /* ein einzelner Server: vier Versuche, unterwegs kann etwas verlorengehen */
    for (try = 0; try < (ns > 1 ? ns * 2 : 4); try++) {
        struct nk_addr a;
        uint64_t t, end;
        int32_t h, r;
        nk2(NK_RANDOM, &id, sizeof id);
        n = question(q->name, suffix, id);
        if (!n)
            return FAPI_ERROR;
        memcpy(frage, msg, n);
        memset(&a, 0, sizeof a);
        memcpy(a.ip, srv[try % ns], 16);
        a.port = 53;
        h = nk1(NK_SOCKET, NKN_UDP);
        if (h < 0)
            return lib_err(h);
        r = nk4(NK_SOCKCTL, h, NKN_CONNECT, &a, 0);
        if (!r)
            r = nk4(NK_SENDTO, h, msg, n, 0);
        nk1(NK_CLOCK, &t);
        end = t + 2000000;
        while (r >= 0) {
            nk1(NK_CLOCK, &t);
            r = t >= end ? NK_E_TIMEOUT
                : nk5(NK_RECVFROM, NK_U(h), NK_U(msg), sizeof msg, 0,
                      (uint32_t)(end - t) / 1000 + 1);
            /* nur die Antwort auf genau diese Frage */
            if (r < (int32_t)n || w16(0) != id || !(msg[2] & 0x80) ||
                memcmp(msg + 12, frage + 12, n - 12))
                continue;
            mlen = (unsigned)r;
            break;
        }
        nk1(NK_CLOSE, h);
        if (r < 0) {
            e = lib_err(r);
            continue;
        }
        if ((msg[3] & 15) == 3)
            return FAPI_ERROR;
        if (msg[3] & 15)
            continue;                   /* er kann nicht: der naechste */
        q->count = 0;
        q->ttl = 0xFFFFFFFFUL;
        for (an = w16(6), p = n; an && p + 10 < mlen; an--) {
            unsigned l;
            p = skip_name(p);
            if (p + 10 > mlen)
                break;
            l = w16(p + 8);
            /* CNAME-Kette: der Aufloeser legt ihre Adressen bei */
            if (w16(p) == 1 && w16(p + 2) == 1 && l == 4 && p + 14 <= mlen &&
                q->count < 4) {
                uint32_t ttl = (uint32_t)w16(p + 4) << 16 | w16(p + 6);
                memcpy(q->addr[q->count], v4, 12);
                memcpy(q->addr[q->count++] + 12, msg + p + 10, 4);
                if (ttl < q->ttl)
                    q->ttl = ttl;
            }
            p += 10 + l;
        }
        return q->count ? 0 : FAPI_ERROR;
    }
    return e;
}

static unsigned resolve(struct fapi_resolve *q)
{
    static struct nk_netif k;
    uint8_t srv[4][16];
    char dom[64] = "";
    unsigned i, j, ns = 0, dot = 0, r;

    if (q->family == NET_FAM_SRV)
        return FAPI_ERR_NOSUPPORT;
    if (q->family == AF_INET6)
        return FAPI_ERROR;
    for (i = 0; !(j = (unsigned)nk2(NK_NETINFO, i, &k)); i++) {
        for (j = 0; j < 2 && ns < 4; j++)
            if (k.cfg.dns[j][12])
                memcpy(srv[ns++], k.cfg.dns[j], 16);
        if (!*dom)
            memcpy(dom, k.cfg.domain, sizeof dom);
    }
    if (!ns)
        return FAPI_ERR_NONET;
    q->name[sizeof q->name - 1] = 0;
    for (i = 0; q->name[i]; i++)
        dot |= q->name[i] == '.';
    r = !dot && *dom ? ask(q, dom, srv, ns) : FAPI_ERROR;
    return r == FAPI_ERROR ? ask(q, "", srv, ns) : r;
}

unsigned DosNet(unsigned fn, void *p, unsigned n)
{
    int32_t h;
    (void)n;
    switch (fn) {
    case NET_IFINFO:  return ifinfo(p);
    case NET_PING:    return ping(p);
    case NET_DHCP:    return dhcp(p);
    case NET_RESOLVE: return resolve(p);
    case NET_SELECT:  return sock_select(p);
    case NET_SOCKET:
        h = nk1(NK_SOCKET, ((struct fapi_socket *)p)->type == SOCK_STREAM
                           ? NKN_TCP : NKN_UDP);
        fresh(h);
        return lib_err(h);
    }
    return fn >= NET_BIND && fn <= NET_GETOPT ? sockio(fn, p)
                                              : FAPI_ERR_NOSUPPORT;
}
