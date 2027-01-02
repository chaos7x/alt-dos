/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Netz: Karten, IP, Sockets (docs/KERNEL7-START.md, "Netz")
 *
 * Eine Sperre fuer alles, net_lock. Sie wird nie ueber ein Warten hinweg
 * gehalten und nie, waehrend Speicher eines Programms angefasst wird. Im
 * Interrupt meldet die Karte nur, dass etwas da ist (net_kick); die Arbeit
 * macht der Thread "Netz". Alles unter net/ und die Kartentreiber werden frei,
 * wenn es keine Karte gibt: dann ist net_on 0 und nichts springt hinein. */
#ifndef NET_H
#define NET_H

#include "proc.h"

extern struct mutex net_lock;
extern uint32_t net_ms;                 /* Uhr in ms, unter net_lock */
void net_enter(void);                   /* Sperre nehmen, Uhr stellen */
void net_leave(void);
void net_work(void);                    /* [I] der Thread soll laufen */

/* --- Karten (net.c) ----------------------------------------------------- */

#define NNETIF      4
#define ETH_HDR     14
#define ETH_MAX     1514                /* ohne Pruefsumme */

struct netif {
    char name[16];
    uint8_t mac[6];
    uint8_t irq;                        /* 0: wird abgefragt */
    uint8_t nr;
    uint16_t io;
    uint32_t win;                       /* so viel vertraegt ihr Empfangsring
                                         * auf einmal */
    /* vom Treiber, alle unter net_lock [T]: */
    void (*poll)(struct netif *n);      /* Empfangenes an eth_in, danach den
                                         * Interrupt wieder zulassen */
    uint8_t *(*txbuf)(struct netif *n); /* naechster Sendepuffer (ETH_MAX),
                                         * 0 = alle unterwegs: dann net_kick,
                                         * sobald einer frei ist */
    void (*send)(struct netif *n, uint32_t len);    /* ihn abschicken */
    void (*push)(struct netif *n);      /* 0 oder: gesammelte Rahmen melden; kommt vor
                                         * dem Freigeben von net_lock */
    uint32_t (*link)(struct netif *n);  /* NKNF_* | Mbit/s << 8 */
    void (*restart)(struct netif *n);   /* 0 oder: steht der Sender, neu aufsetzen */
    uint32_t full;                      /* net_ms, seit kein Sendepuffer frei ist */

    uint32_t rx_ok, tx_ok, rx_err, tx_err, rx_drop;
    uint32_t ip, mask, gw;              /* Bytefolge des Rechners, 0 = keine */
    uint32_t lease_end;                 /* Sekunden seit dem Start */
    uint32_t sent;                      /* net_ms */
    struct nk_netcfg cfg;
    /* Karte ohne funktionierenden Interrupt erkennen */
    uint8_t seen, miss;
};
extern struct netif *netifs[NNETIF];

uint8_t *net_txbuf(struct netif *n);    /* n->txbuf mit Aufsicht */
int  netif_add(struct netif *n);        /* [T] beim Start; -1 = zu viele */
/* so viele Rahmen holt poll hoechstens, dann sind Zeitgeber und die anderen Karten
 * dran; war es einer mehr, ruft er net_work */
#define POLL_MAX    256
void net_kick(struct netif *n);         /* [I] */
void eth_in(struct netif *n, uint8_t *f, uint32_t len);     /* aus poll */

/* Bytefolge des Netzes */
static inline uint32_t swap32(uint32_t v)
{
    __asm__("bswap %0" : "+r"(v));
    return v;
}
static inline uint16_t swap16(uint16_t v)
{
    __asm__("xchgb %b0, %h0" : "+Q"(v));
    return v;
}
#define N16(p)      swap16(*(const uint16_t *)(p))
#define N32(p)      swap32(*(const uint32_t *)(p))
#define S16(p, v)   (*(uint16_t *)(p) = swap16((uint16_t)(v)))
#define S32(p, v)   (*(uint32_t *)(p) = swap32(v))

/* --- IP (net.c) --------------------------------------------------------- */

/* Adressen innen wie an der nativen API, damit TCP, UDP und Sockets bei IPv6
 * bleiben, wie sie sind */
struct ipaddr { uint32_t w[4]; };       /* Bytefolge des Netzes */
static inline int ip_eq(const struct ipaddr *a, const struct ipaddr *b)
{
    return a->w[3] == b->w[3] && a->w[2] == b->w[2] && a->w[1] == b->w[1] &&
           a->w[0] == b->w[0];
}
static inline int ip_none(const struct ipaddr *a)
{
    return !(a->w[0] | a->w[1] | a->w[2] | a->w[3]);
}
static inline int is_v4(const struct ipaddr *a)
{
    return !a->w[0] && !a->w[1] && a->w[2] == 0xFFFF0000UL;
}
static inline struct ipaddr from_v4(uint32_t ip)
{
    struct ipaddr a = { { 0, 0, 0xFFFF0000UL, swap32(ip) } };
    return a;
}

struct ippkt {                          /* gerade empfangen */
    struct netif *n;
    struct ipaddr src, dst;
    uint8_t proto, ttl;
    uint8_t bcast;
    uint8_t *d;
    uint32_t len;
};

struct route {
    struct netif *n;
    uint32_t src, dst, hop;
};
/* only: nur diese Karte, auch ohne Adresse. 0 oder NK_E_NONET */
int      ip_route(const struct ipaddr *dst, struct netif *only, struct route *r);
/* Platz fuer den Inhalt des Pakets (bis IP_MAX); 0 = Karte voll. Danach gleich
 * ip_send, dazwischen nichts anderes senden */
uint8_t *ip_buf(const struct route *r);
void     ip_send(const struct route *r, uint8_t proto, uint32_t len,
                 uint8_t ttl);
#define IP_MAX      1480

/* Pruefsummen: Summe sammeln, am Ende falten; Ergebnis wie im Paket */
uint32_t net_sum(const void *p, uint32_t n, uint32_t s);
uint16_t net_fold(uint32_t s);
uint16_t l4_sum(const struct ipaddr *src, const struct ipaddr *dst,
                uint8_t proto, const void *p, uint32_t len);

/* Zeitgeber: spaetestens zu t (net_ms) laeuft net_thread wieder */
void     net_at(uint32_t t);
#define BEFORE(a, b)    ((int32_t)((a) - (b)) < 0)

/* --- Sockets (sock.c), TCP (tcp.c) -------------------------------------- */

/* n Seiten (Zweierpotenz), davon hoechstens n - 1 benutzt: so liegen Anfang und
 * Ende nie in derselben Seite. Seiten bekommt er erst mit den Daten */
struct ring {
    uint32_t *pg;                       /* physisch, 0 = noch keine; Stelle = */
    uint32_t mask;                      /* Folgenummer; n - 1 */
};
#define RING_BYTES(r)   ((r)->mask * PAGE_SIZE)

struct dgram {
    struct list node;
    uint32_t len;
    struct nk_addr from;
    uint8_t d[];
};

struct tcb {                            /* TCP, RFC 9293 */
    uint8_t st;                         /* TS_* */
    uint8_t finq, rxfin, orphan;        /* wir enden, er endete, ohne Handle */
    uint8_t retries, dup, rtt_on, recov;
    uint8_t acks, acknow, nooo;
    uint8_t ws_ok, ws_me, ws_he;        /* Fensterskalierung (RFC 7323): beide koennen
                                         * sie; unser, sein Faktor als Verschiebung */
    uint32_t snd_una, snd_nxt, snd_max, snd_wnd, wl1, wl2;
    uint32_t tx_end;                    /* hinter dem letzten Byte im Ring */
    uint32_t rcv_nxt, rd, adv;          /* rd: liest das Programm als naechstes;
                                         * adv: zugesagtes Ende */
    uint32_t rmax, tmax;                /* Fenster, Sendevorrat */
    uint32_t mss, cwnd, ssthresh, ca, recover;
    uint32_t rto, srtt, rttv, rtt_seq, rtt_t;       /* ms */
    uint32_t t_rto, t_ack, t_end;       /* net_ms, 0 = laeuft nicht */
    uint32_t fin_at;                    /* Folgenummer seines FIN, wenn has_fin */
    uint8_t has_fin, more;              /* more: sock_send bringt noch mehr */
    uint32_t small;                     /* Ende des letzten kurzen Stuecks */
    struct { uint32_t lo, hi; } ooo[4]; /* Stuecke hinter einer Luecke */
    struct ring rx, tx;
};

struct sock {
    struct kobj k;                      /* muss vorn stehen */
    struct list all;
    struct waitobj rd, wr;
    struct mutex rlock, wlock;          /* ein Leser, ein Schreiber; vor
                                         * net_lock */
    uint8_t type;                       /* NKN_* */
    uint8_t conn;
    uint16_t lport, rport;
    struct ipaddr raddr;
    struct netif *only;
    struct sock *closing;               /* sock_reap */
    struct sock *parent;                /* Anruf, den noch niemand annahm: fuer
                                         * diesen Socket */
    uint8_t backlog, npend;             /* so viele duerfen, so viele warten */
    int32_t err;                        /* NK_E_*, bleibt */
    struct list q;                      /* struct dgram */
    uint32_t qlen;
    struct tcb *t;                      /* nur TCP */
};
extern struct list socks;

void     sock_wake(struct sock *s);     /* rd und wr nachstellen */
void     sock_free(struct sock *s);
struct sock *sock_make(uint32_t type);  /* noch nicht in der Liste */
void     sock_reap(void);               /* geschlossene Handles */
void     udp_in(struct ippkt *p);
void     icmp_err(struct ippkt *p);
void     ping_in(struct ippkt *p);

int      ring_put(struct ring *r, uint32_t at, const void *s, uint32_t n,
                  int user);            /* 0 oder NK_E_* */
int      ring_get(struct ring *r, uint32_t at, void *d, uint32_t n, int user);
void     ring_drop(struct ring *r, uint32_t from, uint32_t to);
void     ring_free(struct ring *r);

enum { TS_CLOSED, TS_LISTEN, TS_SYNSENT, TS_SYNRCVD, TS_EST, TS_FINW1, TS_FINW2, TS_CLOSEWT,
       TS_CLOSING, TS_LASTACK, TS_TIMEWT };
void     tcp_in(struct ippkt *p);
int32_t  tcp_connect(struct sock *s);   /* nur anstossen */
void     tcp_output(struct sock *s);
void     tcp_read(struct sock *s, uint32_t n);      /* n Byte gelesen */
void     tcp_fin(struct sock *s);
void     tcp_close(struct sock *s);     /* Handle weg */
void     tcp_unlisten(struct sock *s);  /* wartende Anrufe abweisen */
void     tcp_end(struct sock *s, int32_t err);
void     tcp_run(void);                 /* ACKs, Zeitgeber, Aufgeschobenes */

/* --- fuer kobj.c und syscall.c; nur wenn net_on --- */
extern uint8_t net_on;
void     sock_close(struct kobj *k);    /* [I] letzter Verweis */
struct kobj *sock_new(uint32_t type);
int32_t  sock_ctl(struct sock *s, uint32_t op, uint32_t addr, uint32_t v);
int32_t  sock_accept(struct sock *s, uint32_t ms, struct kobj **k);
int32_t  sock_send(struct sock *s, uint32_t buf, uint32_t len, uint32_t to);
int32_t  sock_recv(struct sock *s, uint32_t buf, uint32_t len, uint32_t from,
                   uint32_t ms);
int32_t  net_info(uint32_t nr, uint32_t user);
int32_t  net_set(uint32_t nr, uint32_t user);

#endif
