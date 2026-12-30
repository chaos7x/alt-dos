/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TCPDUMP.EXE - Netzverkehr mitlesen, Bedienung wie tcpdump:
 *
 *   TCPDUMP [-i n] [-c n] [-s n] [-w Datei | -r Datei] [Schalter] [Filter]
 *
 * Die Rahmen kommen aus dem Mitschnitt von TCPIP.SYS (AF_PACKET, net/sock.h),
 * -w und -r nehmen das pcap-Format (Mikrosekunden, Ethernet), das tcpdump
 * und Wireshark lesen. Eigener Code: Filter und Anzeige sind nach den
 * Handbuchseiten und den RFCs geschrieben, nichts aus tcpdump/libpcap.
 */
#include "fapi.h"
#include "util.h"
#define PROG "TCPDUMP"
#include "targ.h"
#define TI_NOIN
#include "textin.h"
#define NET_RESOLVE_FN
#include "net.h"
#include "tz.h"

typedef unsigned char u8;
typedef unsigned long u32;

#define RBSZ    8192
#define NIF_LO  99                      /* -i lo                         */
#define E_IP    0x0800
#define E_ARP   0x0806
#define E_IP6   0x86DD

static u8 rb[RBSZ], fb[2048];           /* Empfang bzw. Datei; Ausgabe -w */
static unsigned fpos, hw = 0xFFFF, hr = 0xFFFF;
static struct fapi_socket so;
static struct fapi_sockio io;
static struct fapi_netif ni;
static int o_if = -1, o_tt, o_v, o_e, o_q, o_l, o_prom = 1;
static char o_x;                        /* 'x', 'X', 'A'                 */
static u8 o_xe;                         /* doppelt: mit Ethernet-Kopf    */
static volatile int stop;
static u32 n_max, n_hit, n_all;

/* ---- laufendes Paket ---- */
static u8 *pk;                          /* Rahmen                        */
static unsigned cap, plen;              /* davon da, im Netz             */
static unsigned et, l3, l4, l4n, frag;  /* Typ, Koepfe, Laenge ab l4     */
static u8 proto, ver;
static u32 p_sec;                       /* UTC                           */
static unsigned p_cs;                   /* Hundertstel                   */
static u32 p_us;

static u8 b8(unsigned o) { return o < cap ? pk[o] : 0; }
static unsigned b16(unsigned o) { return (unsigned)b8(o) << 8 | b8(o + 1); }
static u32 b32(unsigned o) { return (u32)b16(o) << 16 | b16(o + 2); }

/* v / d ohne Laufzeitbibliothek */
static u32 dv(u32 v, unsigned d, unsigned *rem)
{
    u32 r = 0;
    int i;
    for (i = 32; i--; ) {
        r = (r << 1) | (v >> 31);
        v <<= 1;
        if (r >= d) {
            r -= d;
            v |= 1;
        }
    }
    *rem = (unsigned)r;
    return v;
}

static u32 mulu(u32 a, unsigned b)
{
    u32 r = 0;
    for (; b; b >>= 1, a <<= 1)
        if (b & 1)
            r += a;
    return r;
}

/* ---- Ausgabe ---- */
static void num0(u32 v, int w)          /* mit fuehrenden Nullen         */
{
    char t[12];
    int n = 0;
    unsigned r;
    do {
        v = dv(v, 10, &r);
        t[n++] = (char)('0' + r);
    } while (v || n < w);
    while (n)
        to_put(t[--n]);
}

static void pn(u32 v) { num0(v, 1); }

static void hx(unsigned v, int n)
{
    for (n = 4 * n - 4; n >= 0; n -= 4)
        to_put("0123456789abcdef"[(v >> n) & 15]);
}

static void hexv(unsigned v)            /* 0x.. ohne fuehrende Nullen    */
{
    int n = 1;
    while (n < 4 && v >> (4 * n))
        n++;
    to_str("0x");
    hx(v, n);
}

static void mac(unsigned o)
{
    int k;
    for (k = 0; k < 6; k++) {
        if (k)
            to_put(':');
        hx(b8(o + k), 2);
    }
}

static void adr(unsigned o, int six)
{
    static u8 a[16];
    static char t[48];
    int k;
    for (k = 0; k < 16; k++)
        a[k] = six ? b8(o + k) : k < 10 ? 0 : k < 12 ? 0xFF : b8(o + k - 12);
    to_str(net_ntop(a, t));
}

static void lenis(unsigned n)
{
    to_str(", length ");
    pn(n);
}

/* ---- Zeit ---- */
static u32 epoch(unsigned y, unsigned m, unsigned d)    /* Tage seit 1970 */
{
    static const unsigned md[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    u32 n = mulu(365, y - 1970) + ((y - 1969) >> 2) + md[m - 1] + d - 1;
    if (y > 2100 || (y == 2100 && m > 2))
        n--;
    return n + (m > 2 && !(y & 3) && y != 2100);
}

static u32 t_wall;                      /* UTC beim Start                */
static u32 t_run;                       /* Hundertstel seitdem           */
static unsigned t_last, t_cs0;

static void clock_init(void)
{
    static unsigned dt[2];              /* FAT-Format: Datum, Uhrzeit    */
    u32 l;
    int dst;
    DosGetDateTime(dt);
    t_last = DosQTicks();
    l = mulu(epoch((dt[0] >> 9) + 1980, (dt[0] >> 5) & 15, dt[0] & 31), 43200U) << 1;
    l += mulu(3600, dt[1] >> 11) + 60 * ((dt[1] >> 5) & 63) + 2 * (dt[1] & 31);
    t_wall = l - tz_off(l - tz_off(l, &dst), &dst);
    t_cs0 = 0;
}

static void clock_run(void)
{
    unsigned t = DosQTicks();
    t_run += t - t_last;
    t_last = t;
}

static void stamp(void)
{
    static u32 last, day;
    u32 l;
    unsigned h, m, s, r;
    int dst;
    if (o_tt == 1)
        return;
    if (o_tt == 2 || o_tt == 3) {
        if (o_tt == 2)
            pn(p_sec);
        else {                          /* Abstand zum vorigen Paket     */
            static u32 lu;
            static u8 had;
            l = had ? p_sec - last : 0;
            day = had ? p_us - lu : 0;
            if (had && p_us < lu) {
                l--;
                day += 1000000UL;
            }
            last = p_sec;
            lu = p_us;
            had = 1;
            pn(l);
            to_put('.');
            num0(day, 6);
            to_put(' ');
            return;
        }
    } else {
        l = p_sec + tz_off(p_sec, &dst);
        l = dv(l, 60, &s);
        l = dv(l, 60, &m);
        l = dv(l, 24, &h);
        if (o_tt == 4) {                /* -tttt mit Datum               */
            unsigned y = 1970, mo;
            for (;; y++) {
                u32 n = epoch(y + 1, 1, 1);
                if (l < n)
                    break;
            }
            for (mo = 12; epoch(y, mo, 1) > l; mo--)
                ;
            num0(y, 4);
            to_put('-');
            num0(mo, 2);
            to_put('-');
            num0(l - epoch(y, mo, 1) + 1, 2);
            to_put(' ');
        }
        num0(h, 2);
        to_put(':');
        num0(m, 2);
        to_put(':');
        num0(s, 2);
    }
    r = 0;
    to_put('.');
    num0(p_us, 6);
    to_put(' ');
}

/* ---- Paket zerlegen ---- */
static void parse(void)
{
    unsigned n, h;
    et = b16(12);
    l3 = 14;
    if (et == 0x8100) {
        et = b16(16);
        l3 = 18;
    }
    proto = ver = 0;
    frag = 0;
    l4 = l4n = 0;
    if (et == E_IP) {
        ver = 4;
        h = (b8(l3) & 15) << 2;
        n = b16(l3 + 2);
        proto = b8(l3 + 9);
        frag = b16(l3 + 6) & 0x1FFF;
        l4 = l3 + h;
        l4n = n > h ? n - h : 0;
    } else if (et == E_IP6) {
        ver = 6;
        n = b16(l3 + 4);
        proto = b8(l3 + 6);
        l4 = l3 + 40;
        while (proto == 0 || proto == 43 || proto == 60 || proto == 44) {
            if (proto == 44) {
                frag = b16(l4 + 2) >> 3;
                h = 8;
            } else
                h = (b8(l4 + 1) + 1) << 3;
            if (h > n || l4 + 8 > cap)
                break;
            proto = b8(l4);
            l4 += h;
            n -= h;
        }
        l4n = n;
    }
}

/* ---- Filter: Baum aus Knoten ------------------------------------------- */
#define F_AND   1
#define F_OR    2
#define F_NOT   3
#define F_ETYPE 4                       /* v1                            */
#define F_PROTO 5                       /* v1 Protokoll, v2 0/4/6        */
#define F_HOST  6                       /* a, v1 = Bits                  */
#define F_PORT  7                       /* v1..v2                        */
#define F_MAC   8
#define F_LESS  9
#define F_GREAT 10
#define F_BCAST 11
#define F_MCAST 12
#define D_SRC   1
#define D_DST   2
#define NNODE   40
static struct node {
    u8 op, dir, l, r;
    unsigned v1, v2;
    u8 a[16];
} nd[NNODE];
static unsigned nnd;
static char tok[64], *fp_;              /* Rest des Filters              */
static char ftxt[FAPI_ARGLEN];

static void bad(const char *a, const char *b)
{
    fail(a, b);
    DosExit(2);
}

static void nexttok(void)
{
    unsigned n = 0;
    while (*fp_ == ' ')
        fp_++;
    if (*fp_ == '(' || *fp_ == ')' || *fp_ == '!')
        tok[n++] = *fp_++;
    else
        while (*fp_ && *fp_ != ' ' && *fp_ != '(' && *fp_ != ')' && n < sizeof(tok) - 1)
            tok[n++] = *fp_++;
    tok[n] = 0;
}

static u8 node(u8 op)
{
    if (nnd == NNODE)
        bad("Filter zu lang", "");
    nd[nnd].op = op;
    return (u8)nnd++;
}

static u8 bin(u8 op, u8 l, u8 r)
{
    u8 n = node(op);
    nd[n].l = l;
    nd[n].r = r;
    return n;
}

static int is(const char *s) { return same(tok, s); }

static unsigned portnum(const char **p)
{
    static const struct { const char *n; unsigned p; } sv[] = {
        { "FTP", 21 }, { "SSH", 22 }, { "TELNET", 23 }, { "SMTP", 25 }, { "DOMAIN", 53 },
        { "BOOTPS", 67 }, { "BOOTPC", 68 }, { "TFTP", 69 }, { "HTTP", 80 }, { "KERBEROS", 88 },
        { "POP3", 110 }, { "NTP", 123 }, { "NETBIOS-NS", 137 }, { "IMAP", 143 }, { "LDAP", 389 },
        { "HTTPS", 443 }, { "MICROSOFT-DS", 445 }, { "IPP", 631 }
    };
    u32 v = 0;
    unsigned i;
    const char *s = *p;
    if (*s < '0' || *s > '9') {
        for (i = 0; i < sizeof(sv) / sizeof(sv[0]); i++)
            if (same(s, sv[i].n)) {
                while (*s)
                    s++;
                *p = s;
                return sv[i].p;
            }
        bad("unbekannter Port: ", s);
    }
    while (*s >= '0' && *s <= '9' && v < 100000UL)
        v = (v << 3) + (v << 1) + (unsigned)(*s++ - '0');
    if (v > 65535UL)
        bad("unbekannter Port: ", *p);
    *p = s;
    return (unsigned)v;
}

/* Art der Angabe: gilt weiter, bis eine andere kommt ("port 80 or 443") */
static u8 q_dir, q_kind;                /* 'h' 'n' 'p' 'r' 'e'           */

static u8 proto_node(int p)
{
    u8 n;
    if (p >= 0x600) {
        n = node(F_ETYPE);
        nd[n].v1 = p;
    } else {
        n = node(F_PROTO);
        nd[n].v1 = p;
        nd[n].v2 = p == 1 ? 4 : p == 58 ? 6 : 0;
    }
    return n;
}

static int proto_word(void)
{
    return is("IP") ? E_IP : is("IP6") ? E_IP6 : is("ARP") ? E_ARP : is("TCP") ? 6 :
           is("UDP") ? 17 : is("ICMP") ? 1 : is("ICMP6") ? 58 : is("IGMP") ? 2 : -1;
}

static int is_end(void)
{
    return !tok[0] || is(")") || is("AND") || is("OR") || is("&&") || is("||");
}

static u8 value_node(void)
{
    static char t[64];
    const char *s = tok;
    char *q;
    unsigned k, bits;
    u8 n;
    if (is_end())
        bad("im Filter fehlt ein Wert", "");
    if (q_kind == 'p' || q_kind == 'r') {
        n = node(F_PORT);
        scopy(t, tok, sizeof(t));
        for (q = t; q_kind == 'r' && *q && *q != '-'; q++)
            ;
        if (*q == '-')
            *q++ = 0;
        s = t;
        nd[n].v1 = nd[n].v2 = portnum(&s);
        if (q_kind == 'r') {
            s = q;
            nd[n].v2 = portnum(&s);
        }
        if (*s)
            bad("unbekannter Port: ", tok);
    } else if (q_kind == 'e') {
        n = node(F_MAC);
        for (k = 0; k < 6; k++) {
            unsigned v = 0, c, d = 0;
            for (; (c = up(*s)) != 0 && ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')); s++, d++)
                v = v << 4 | (c <= '9' ? c - '0' : c - 'A' + 10);
            if (!d || d > 2 || (k < 5 ? *s != ':' && *s != '-' : *s))
                bad("keine MAC-Adresse: ", tok);
            s++;
            nd[n].a[k] = (u8)v;
        }
    } else {
        n = node(F_HOST);
        scopy(t, tok, sizeof(t));
        for (q = t; *q && *q != '/'; q++)
            ;
        bits = 128;
        if (*q) {
            *q++ = 0;
            for (bits = 0; *q >= '0' && *q <= '9' && bits < 1000; q++)
                bits = bits * 10 + *q - '0';
        } else
            q = 0;
        if (net_lookup(t, nd[n].a))
            bad("Rechner nicht gefunden: ", t);
        if (net_is4(nd[n].a) && q)
            bits += 96;
        if (bits > 128 || (q && *q))
            bad("ung\x81ltiges Netz: ", tok);
        nd[n].v1 = bits;
    }
    nd[n].dir = q_dir;
    nexttok();
    return n;
}

static u8 expr(int lvl);

static u8 prim(void)
{
    u8 n, m;
    int p = -1, any = 0, eth = 0;
    if (is("!") || is("NOT")) {
        nexttok();
        n = prim();
        return bin(F_NOT, n, 0);
    }
    if (is("(")) {
        nexttok();
        n = expr(0);
        if (!is(")"))
            bad("im Filter fehlt )", "");
        nexttok();
        return n;
    }
    if (is("LESS") || is("GREATER")) {
        n = node(is("LESS") ? F_LESS : F_GREAT);
        nexttok();
        nd[n].v1 = (unsigned)num(tok);
        nexttok();
        return n;
    }
    if (is("ETHER")) {
        eth = 1;
        nexttok();
    } else if ((p = proto_word()) >= 0)
        nexttok();
    if (is("BROADCAST") || is("MULTICAST")) {
        n = node(is("BROADCAST") ? F_BCAST : F_MCAST);
        nexttok();
        return p < 0 ? n : bin(F_AND, proto_node(p), n);
    }
    if (is("PROTO")) {                  /* ip proto 47, ether proto 0x806 */
        nexttok();
        m = 0;
        if (eth) {
            unsigned v = 0, c;
            const char *s = tok;
            if (s[0] == '0' && up(s[1]) == 'X') {
                for (s += 2; (c = up(*s)) != 0; s++)
                    v = v << 4 | (c <= '9' ? c - '0' : c - 'A' + 10);
            } else if ((int)(v = proto_word()) == -1)
                v = (unsigned)num(tok);
            n = node(F_ETYPE);
            nd[n].v1 = v;
        } else {
            int v = proto_word();
            n = node(F_PROTO);
            nd[n].v1 = v >= 0 ? v : (unsigned)num(tok);
            nd[n].v2 = p == E_IP ? 4 : p == E_IP6 ? 6 : 0;
        }
        nexttok();
        return n;
    }
    if (is("SRC") || is("DST")) {
        any = 1;
        q_kind = 'h';
        q_dir = is("SRC") ? D_SRC : D_DST;
        nexttok();
        if (is("OR") || is("AND")) {
            char *save = fp_;
            u8 both = is("AND") ? 4 : 0;
            nexttok();
            if (is("DST") || is("SRC")) {
                q_dir = (u8)(D_SRC | D_DST | both);
                nexttok();
            } else {
                fp_ = save;
                bad("im Filter fehlt ein Wert", "");
            }
        }
    }
    if (is("HOST") || is("NET") || is("PORT") || is("PORTRANGE")) {
        if (!any)
            q_dir = D_SRC | D_DST;
        any = 1;
        q_kind = is("PORT") ? 'p' : is("PORTRANGE") ? 'r' : is("NET") ? 'n' : 'h';
        nexttok();
    }
    if (eth) {
        if (!any)
            q_dir = D_SRC | D_DST;
        q_kind = 'e';
        any = 1;
    }
    if (p >= 0 && !any && is_end())
        return proto_node(p);
    if (p >= 0 && !any) {
        q_kind = 'h';
        q_dir = D_SRC | D_DST;
    }
    n = value_node();
    return p < 0 ? n : bin(F_AND, proto_node(p), n);
}

static u8 expr(int lvl)                 /* 0 or, 1 and: bei tcpdump gleichrangig */
{
    u8 l = prim(), r;
    (void)lvl;
    for (;;) {
        if (is("AND") || is("&&")) {
            nexttok();
            r = prim();
            l = bin(F_AND, l, r);
        } else if (is("OR") || is("||")) {
            nexttok();
            r = prim();
            l = bin(F_OR, l, r);
        } else
            return l;
    }
}

static int adr_is(struct node *n, unsigned o)
{
    unsigned k, b = n->v1;
    u8 v, m;
    int six = ver == 6;
    if (net_is4(n->a) == six)
        return 0;
    for (k = 0; k < 16 && b; k++) {
        v = six ? b8(o + k) : k < 12 ? n->a[k] : b8(o + k - 12);
        m = (u8)(b >= 8 ? 0xFF : 0xFF00 >> b);
        if ((v ^ n->a[k]) & m)
            return 0;
        b -= b >= 8 ? 8 : b;
    }
    return 1;
}

static int both(struct node *n, int s, int d)
{
    if (n->dir & 4)
        return s && d;
    return ((n->dir & D_SRC) && s) || ((n->dir & D_DST) && d);
}

static int hit(u8 i)
{
    struct node *n = &nd[i];
    unsigned k, p;
    int s, d;
    switch (n->op) {
    case F_AND: return hit(n->l) && hit(n->r);
    case F_OR:  return hit(n->l) || hit(n->r);
    case F_NOT: return !hit(n->l);
    case F_ETYPE: return et == n->v1;
    case F_PROTO: return ver && proto == n->v1 && (!n->v2 || ver == n->v2);
    case F_LESS: return plen <= n->v1;
    case F_GREAT: return plen >= n->v1;
    case F_BCAST:
        for (k = 0; k < 6; k++)
            if (b8(k) != 0xFF)
                return 0;
        return 1;
    case F_MCAST: return b8(0) & 1;
    case F_MAC:
        for (s = d = 1, k = 0; k < 6; k++) {
            if (b8(k) != n->a[k])
                d = 0;
            if (b8(6 + k) != n->a[k])
                s = 0;
        }
        return both(n, s, d);
    case F_PORT:
        if ((proto != 6 && proto != 17) || !ver || frag || l4 + 4 > cap)
            return 0;
        p = b16(l4);
        s = p >= n->v1 && p <= n->v2;
        p = b16(l4 + 2);
        d = p >= n->v1 && p <= n->v2;
        return both(n, s, d);
    case F_HOST:
        if (et == E_ARP) {
            u8 v = ver;
            ver = 4;
            s = adr_is(n, l3 + 14);
            d = adr_is(n, l3 + 24);
            ver = v;
        } else if (ver == 4) {
            s = adr_is(n, l3 + 12);
            d = adr_is(n, l3 + 16);
        } else if (ver == 6) {
            s = adr_is(n, l3 + 8);
            d = adr_is(n, l3 + 24);
        } else
            return 0;
        return both(n, s, d);
    }
    return 0;
}

/* ---- Anzeige der Protokolle -------------------------------------------- */
static unsigned dn_end;                 /* Stelle hinter dem Namen       */

static void dname(unsigned base, unsigned p)
{
    unsigned l, hop = 0, n = 0, k;
    dn_end = 0;
    for (;;) {
        l = b8(p);
        if (p >= cap) {
            to_str("[|domain]");
            break;
        }
        if ((l & 0xC0) == 0xC0) {
            if (!dn_end)
                dn_end = p + 2;
            if (++hop > 10)
                break;
            p = base + ((l & 0x3F) << 8 | b8(p + 1));
            continue;
        }
        p++;
        if (!l)
            break;
        for (k = 0; k < l; k++) {
            char c = (char)b8(p + k);
            to_put((u8)c < 32 || (u8)c > 126 ? '?' : c);
        }
        to_put('.');
        n = 1;
        p += l;
    }
    if (!n)
        to_put('.');
    if (!dn_end)
        dn_end = p;
}

static void dtype(unsigned t)
{
    const char *s = t == 1 ? "A" : t == 2 ? "NS" : t == 5 ? "CNAME" : t == 6 ? "SOA" :
                    t == 12 ? "PTR" : t == 15 ? "MX" : t == 16 ? "TXT" : t == 28 ? "AAAA" :
                    t == 33 ? "SRV" : t == 65 ? "HTTPS" : t == 255 ? "ANY" : 0;
    if (s)
        to_str(s);
    else {
        to_str("Type");
        pn(t);
    }
}

static void dns(unsigned o, unsigned n)
{
    unsigned f = b16(o + 2), qd = b16(o + 4), an = b16(o + 6), p = o + 12, i, t, l, rc;
    static const char *const rcn[] = { "", " FormErr", " ServFail", " NXDomain", " NotImp", " Refused" };
    pn(b16(o));
    if (!(f & 0x8000)) {
        if (f & 0x0100)
            to_put('+');
        for (i = 0; i < qd && i < 4 && p < cap; i++) {
            to_put(' ');
            {
                unsigned q = p, c;      /* Typ steht hinter dem Namen    */
                while ((c = b8(q)) != 0 && (c & 0xC0) != 0xC0)
                    q += c + 1;
                q += c ? 2 : 1;
                dtype(b16(q));
                to_str("? ");
                dname(o, p);
                p = q + 4;
            }
        }
    } else {
        rc = f & 15;
        if (rc && rc < 6)
            to_str(rcn[rc]);
        if (f & 0x0400)
            to_put('*');
        if (!(f & 0x0080))
            to_put('-');
        to_put(' ');
        pn(an);
        to_put('/');
        pn(b16(o + 8));
        to_put('/');
        pn(b16(o + 10));
        for (i = 0; i < qd && p < cap; i++) {
            while ((l = b8(p)) != 0 && (l & 0xC0) != 0xC0)
                p += l + 1;
            p += (l ? 2 : 1) + 4;
        }
        for (i = 0; i < an && p < cap; i++) {
            to_str(i ? ", " : " ");
            while ((l = b8(p)) != 0 && (l & 0xC0) != 0xC0)
                p += l + 1;
            p += l ? 2 : 1;
            t = b16(p);
            l = b16(p + 8);
            p += 10;
            dtype(t);
            to_put(' ');
            if (t == 1)
                adr(p, 0);
            else if (t == 28)
                adr(p, 1);
            else if (t == 2 || t == 5 || t == 12)
                dname(o, p);
            else if (t == 15) {
                dname(o, p + 2);
                to_put(' ');
                pn(b16(p));
            } else if (t == 33) {
                dname(o, p + 6);
                to_put(':');
                pn(b16(p + 4));
                to_put(' ');
                pn(b16(p));
                to_put(' ');
                pn(b16(p + 2));
            }
            p += l;
        }
    }
    to_str(" (");
    pn(n);
    to_put(')');
}

static void dhcp(unsigned o, unsigned n)
{
    unsigned p, t, l, k;
    static const char *const mt[] = { "Discover", "Offer", "Request", "Decline", "ACK", "NAK",
                                      "Release", "Inform" };
    to_str("BOOTP/DHCP, ");
    to_str(b8(o) == 2 ? "Reply" : "Request from ");
    if (b8(o) != 2)
        mac(o + 28);
    lenis(n);
    if (!o_v)
        return;
    if (b32(o + 16)) {
        to_str(", Your-IP ");
        adr(o + 16, 0);
    }
    for (p = o + 240; p < cap && (t = b8(p)) != 255; p += t ? b8(p + 1) + 2 : 1) {
        l = b8(p + 1);
        if (t == 53 && b8(p + 2) >= 1 && b8(p + 2) <= 8) {
            to_str(", DHCP-Message ");
            to_str(mt[b8(p + 2) - 1]);
        } else if (t == 1 || t == 3 || t == 6 || t == 50 || t == 54) {
            to_str(t == 1 ? ", Subnet-Mask " : t == 3 ? ", Default-Gateway " :
                   t == 6 ? ", Domain-Name-Server " : t == 50 ? ", Requested-IP " : ", Server-ID ");
            for (k = 0; k + 4 <= l; k += 4) {
                if (k)
                    to_put(',');
                adr(p + 2 + k, 0);
            }
        } else if (t == 51) {
            to_str(", Lease-Time ");
            pn(b32(p + 2));
        } else if (t == 12 || t == 15) {
            to_str(t == 12 ? ", Hostname " : ", Domain-Name ");
            for (k = 0; k < l; k++)
                to_put((char)b8(p + 2 + k));
        }
    }
}

static void tcp(void)
{
    unsigned h = (b8(l4 + 12) >> 4) << 2, f = b8(l4 + 13), n, o, e, t, k;
    u32 s = b32(l4 + 4);
    if (l4 + 20 > cap) {
        to_str("[|tcp]");
        return;
    }
    n = l4n > h ? l4n - h : 0;
    if (o_q) {
        to_str("tcp ");
        pn(n);
        return;
    }
    to_str("Flags [");
    if (f & 2) to_put('S');
    if (f & 1) to_put('F');
    if (f & 8) to_put('P');
    if (f & 4) to_put('R');
    if (f & 0x20) to_put('U');
    if (f & 0x40) to_put('E');
    if (f & 0x80) to_put('W');
    if (f & 0x10)
        to_put('.');
    else if (!f)
        to_str("none");
    to_put(']');
    if (o_v) {
        to_str(", cksum 0x");
        hx(b16(l4 + 16), 4);
    }
    if (n || (f & 7)) {
        to_str(", seq ");
        pn(s);
        if (n) {
            to_put(':');
            pn(s + n);
        }
    }
    if (f & 0x10) {
        to_str(", ack ");
        pn(b32(l4 + 8));
    }
    to_str(", win ");
    pn(b16(l4 + 14));
    if (f & 0x20) {
        to_str(", urg ");
        pn(b16(l4 + 18));
    }
    if (h > 20) {
        to_str(", options [");
        for (o = l4 + 20, e = l4 + h, k = 0; o < e && o < cap; k++) {
            if (k)
                to_put(',');
            t = b8(o);
            if (t == 0) {
                to_str("eol");
                break;
            }
            if (t == 1) {
                to_str("nop");
                o++;
                continue;
            }
            if (t == 2) {
                to_str("mss ");
                pn(b16(o + 2));
            } else if (t == 3) {
                to_str("wscale ");
                pn(b8(o + 2));
            } else if (t == 4)
                to_str("sackOK");
            else if (t == 8) {
                to_str("TS val ");
                pn(b32(o + 2));
                to_str(" ecr ");
                pn(b32(o + 6));
            } else if (t == 5) {
                unsigned q, m = b8(o + 1) > 2 ? (b8(o + 1) - 2) >> 3 : 0;   /* -s! */
                to_str("sack ");
                pn(m);
                to_put(' ');
                for (q = 0; q < m; q++) {
                    to_put('{');
                    pn(b32(o + 2 + 8 * q));
                    to_put(':');
                    pn(b32(o + 6 + 8 * q));
                    to_put('}');
                }
            } else {
                to_str("unknown-");
                pn(t);
            }
            if (b8(o + 1) < 2)
                break;
            o += b8(o + 1);
        }
        to_put(']');
    }
    lenis(n);
}

static void udp(void)
{
    unsigned s = b16(l4), d = b16(l4 + 2), n = b16(l4 + 4);
    if (l4 + 8 > cap) {
        to_str("[|udp]");
        return;
    }
    n = n > 8 ? n - 8 : 0;
    if (!o_q && (s == 53 || d == 53 || s == 5353 || d == 5353) && n >= 12)
        dns(l4 + 8, n);
    else if (!o_q && (s == 67 || d == 67 || s == 68 || d == 68) && n >= 236)
        dhcp(l4 + 8, n);
    else {
        to_str("UDP, length ");
        pn(n);
    }
}

static void icmp(void)
{
    unsigned t = b8(l4), c = b8(l4 + 1), q = l4 + 8;
    to_str("ICMP ");
    if (t == 0 || t == 8) {
        to_str(t ? "echo request, id " : "echo reply, id ");
        pn(b16(l4 + 4));
        to_str(", seq ");
        pn(b16(l4 + 6));
    } else if (t == 3) {
        if (c == 3) {                   /* Port: aus dem Kopf dahinter   */
            unsigned h = (b8(q) & 15) << 2;
            adr(q + 16, 0);
            to_put(' ');
            to_str(b8(q + 9) == 17 ? "udp" : "tcp");
            to_str(" port ");
            pn(b16(q + h + 2));
            to_str(" unreachable");
        } else if (c == 4) {
            adr(q + 16, 0);
            to_str(" unreachable - need to frag (mtu ");
            pn(b16(l4 + 6));
            to_put(')');
        } else if (c == 1) {
            to_str("host ");
            adr(q + 16, 0);
            to_str(" unreachable");
        } else {
            to_str("unreachable, code ");
            pn(c);
        }
    } else if (t == 5) {
        to_str("redirect ");
        adr(q + 16, 0);
        to_str(" to host ");
        adr(l4 + 4, 0);
    } else if (t == 11)
        to_str(c ? "ip reassembly time exceeded" : "time exceeded in-transit");
    else {
        to_str("type ");
        pn(t);
    }
    lenis(l4n);
}

static void icmp6(void)
{
    unsigned t = b8(l4);
    to_str("ICMP6, ");
    if (t == 128 || t == 129) {
        to_str(t == 128 ? "echo request, id " : "echo reply, id ");
        pn(b16(l4 + 4));
        to_str(", seq ");
        pn(b16(l4 + 6));
    } else if (t == 133)
        to_str("router solicitation");
    else if (t == 134)
        to_str("router advertisement");
    else if (t == 135) {
        to_str("neighbor solicitation, who has ");
        adr(l4 + 8, 1);
    } else if (t == 136) {
        to_str("neighbor advertisement, tgt is ");
        adr(l4 + 8, 1);
    } else if (t == 143)
        to_str("multicast listener report v2");
    else if (t == 131)
        to_str("multicast listener report");
    else if (t == 1)
        to_str("destination unreachable");
    else if (t == 2) {
        to_str("packet too big, mtu ");
        pn(b16(l4 + 6));
    } else if (t == 3)
        to_str("time exceeded in-transit");
    else {
        to_str("type-");
        pn(t);
    }
    lenis(l4n);
}

static void arp(void)
{
    unsigned op = b16(l3 + 6);
    to_str("ARP, ");
    if (op == 1) {
        to_str("Request who-has ");
        adr(l3 + 24, 0);
        to_str(" tell ");
        adr(l3 + 14, 0);
    } else if (op == 2) {
        to_str("Reply ");
        adr(l3 + 14, 0);
        to_str(" is-at ");
        mac(l3 + 8);
    } else {
        to_str("op ");
        pn(op);
    }
    lenis(plen - l3);
}

static const char *prname(void)
{
    return proto == 6 ? "TCP" : proto == 17 ? "UDP" : proto == 1 ? "ICMP" : proto == 2 ? "igmp" :
           proto == 58 ? "ICMPv6" : proto == 47 ? "GRE" : proto == 50 ? "ESP" : "unknown";
}

static void ip(void)
{
    int six = ver == 6, ports = (proto == 6 || proto == 17) && !frag && l4 + 4 <= cap;
    unsigned f;
    to_str(six ? "IP6 " : "IP ");
    if (o_v && !six) {
        to_str("(tos ");
        hexv(b8(l3 + 1));
        to_str(", ttl ");
        pn(b8(l3 + 8));
        to_str(", id ");
        pn(b16(l3 + 4));
        to_str(", offset ");
        pn((u32)frag << 3);
        f = b8(l3 + 6);
        to_str(f & 0x40 ? ", flags [DF], proto " : f & 0x20 ? ", flags [+], proto " :
                                                              ", flags [none], proto ");
        to_str(prname());
        to_str(" (");
        pn(proto);
        to_str("), length ");
        pn(b16(l3 + 2));
        to_str(")\r\n    ");
    } else if (o_v) {
        to_str("(hlim ");
        pn(b8(l3 + 7));
        to_str(", next-header ");
        to_str(prname());
        to_str(" (");
        pn(proto);
        to_str(") payload length: ");
        pn(b16(l3 + 4));
        to_str(") ");
    }
    adr(six ? l3 + 8 : l3 + 12, six);
    if (ports) {
        to_put('.');
        pn(b16(l4));
    }
    to_str(" > ");
    adr(six ? l3 + 24 : l3 + 16, six);
    if (ports) {
        to_put('.');
        pn(b16(l4 + 2));
    }
    to_str(": ");
    if (frag) {
        to_str("ip-proto-");
        pn(proto);
    } else if (proto == 6)
        tcp();
    else if (proto == 17)
        udp();
    else if (proto == 1 && !six)
        icmp();
    else if (proto == 58)
        icmp6();
    else {
        to_str(proto == 2 ? "igmp" : "ip-proto-");
        if (proto != 2)
            pn(proto);
        to_put(' ');
        pn(l4n);
    }
}

static void dump(void)
{
    unsigned o, k, s = o_xe ? 0 : l3, e = cap;
    if (!o_xe && ver == 4 && l3 + b16(l3 + 2) < e)
        e = l3 + b16(l3 + 2);           /* ohne die Auffuellung          */
    if (!o_xe && ver == 6 && l3 + 40 + b16(l3 + 4) < e)
        e = l3 + 40 + b16(l3 + 4);
    if (o_x == 'A') {
        for (o = s; o < e; o++) {
            k = pk[o];
            if (k == '\n')
                to_str("\r\n");
            else if (k != '\r')
                to_put(k < 32 && k != 9 || k > 126 ? '.' : (char)k);
        }
        to_str("\r\n");
        return;
    }
    for (o = s; o < e; o += 16) {
        to_str("\t0x");
        hx(o - s, 4);
        to_str(": ");
        for (k = 0; k < 16; k++) {
            if (!(k & 1) && (o + k < e || o_x == 'X'))
                to_put(' ');
            if (o + k < e)
                hx(pk[o + k], 2);
            else if (o_x == 'X')
                to_str("  ");
        }
        if (o_x == 'X') {
            to_str("  ");
            for (k = 0; k < 16 && o + k < e; k++)
                to_put(pk[o + k] <= 32 || pk[o + k] > 126 ? '.' : (char)pk[o + k]);
        }
        to_str("\r\n");
    }
}

/* ---- pcap-Datei --------------------------------------------------------- */
static void fflush_(void)
{
    if (fpos && DosWrite(hw, fb, fpos) != fpos) {
        fail("Schreibfehler (Datentr\x84ger voll?)", "");
        DosExit(1);
    }
    fpos = 0;
}

static void fput(const void *p, unsigned n)
{
    const u8 *s = p;
    while (n--) {
        if (fpos == sizeof(fb))
            fflush_();
        fb[fpos++] = *s++;
    }
}

static void packet(void)
{
    n_all++;
    parse();
    if (nnd && !hit((u8)(nnd - 1)))
        return;
    n_hit++;
    if (hw != 0xFFFF) {
        u32 h[4];
        h[0] = p_sec;
        h[1] = p_us;
        h[2] = cap;
        h[3] = plen;
        fput(h, 16);
        fput(pk, cap);
    } else {
        stamp();
        if (o_e) {
            mac(6);
            to_str(" > ");
            mac(0);
            to_str(et == E_IP ? ", ethertype IPv4 (0x0800)" : et == E_ARP ?
                   ", ethertype ARP (0x0806)" : et == E_IP6 ? ", ethertype IPv6 (0x86dd)" :
                   ", ethertype ");
            if (et != E_IP && et != E_ARP && et != E_IP6) {
                to_str("0x");
                hx(et, 4);
            }
            lenis(plen);
            to_str(": ");
        }
        if (et == E_ARP)
            arp();
        else if (ver)
            ip();
        else {
            if (!o_e) {
                mac(6);
                to_str(" > ");
                mac(0);
                to_str(", ethertype 0x");
                hx(et, 4);
            }
            lenis(plen);
        }
        to_str("\r\n");
        if (o_x)
            dump();
        if (o_l)
            to_flush();
    }
    if (n_max && n_hit >= n_max)
        stop = 1;
}

static u32 r_u32(const u8 *p, int be)
{
    return be ? (u32)p[0] << 24 | (u32)p[1] << 16 | (unsigned)p[2] << 8 | p[3]
              : (u32)p[3] << 24 | (u32)p[2] << 16 | (unsigned)p[1] << 8 | p[0];
}

static unsigned rfull(void *b, unsigned n)
{
    unsigned g = 0, r;
    while (g < n) {
        r = DosRead(hr, (u8 *)b + g, n - g);
        if (!r || FAPI_FAILED(r))
            break;
        g += r;
    }
    return g;
}

static void from_file(void)
{
    static u8 h[24];
    int be = 0, ns = 0, ok;
    u32 m, c;
    unsigned r;
    ok = rfull(h, 24) == 24;
    m = r_u32(h, 0);
    if (m == 0xD4C3B2A1UL || m == 0x4D3CB2A1UL)
        be = 1, m = r_u32(h, 1);
    if (m == 0xA1B23C4DUL)
        ns = 1;
    if (!ok || (m != 0xA1B2C3D4UL && !ns))
        bad("keine pcap-Datei", "");
    if (r_u32(h + 20, be) != 1)
        bad("nur Ethernet-Mitschnitte", "");
    while (!stop && rfull(h, 16) == 16) {
        p_sec = r_u32(h, be);
        p_us = r_u32(h + 4, be);
        if (ns)
            p_us = dv(p_us, 1000, &r);
        c = r_u32(h + 8, be);
        plen = (unsigned)r_u32(h + 12, be);
        cap = c > RBSZ ? RBSZ : (unsigned)c;
        if (rfull(rb, cap) != cap) {
            fail("Datei endet mitten in einem Paket", "");
            break;
        }
        for (c -= cap; c; c -= r) {     /* Rest groesserer Pakete        */
            r = c > sizeof(fb) ? sizeof(fb) : (unsigned)c;
            if (rfull(fb, r) != r)
                break;
        }
        pk = rb;
        packet();
    }
}

static unsigned call(unsigned fn, unsigned what, unsigned v)
{
    io.h = so.proto;
    io.len = what;
    io.flags = v;
    return DosNet(fn, &io, sizeof(io));
}

static void on_break(unsigned sig)
{
    (void)sig;
    stop = 1;
}

static void live(unsigned snap)
{
    unsigned r, o, a;
    u32 t, k;
    struct fapi_pkt *p;
    static const u8 lo[12];
    so.family = AF_PACKET;
    so.type = SOCK_RAW;
    r = DosNet(NET_SOCKET, &so, sizeof(so));
    if (FAPI_FAILED(r)) {
        fail(r == FAPI_ERR_NONET ? "kein Netz (TCPIP.SYS fehlt)" :
             r == FAPI_ERR_INUSE ? "es l\x84uft schon ein Mitschnitt" :
                                   "kein Mitschnitt m\x94glich", "");
        DosExit(1);
    }
    so.proto = r;                       /* das Handle                    */
    if (snap)
        call(NET_SETOPT, SO_SNAPLEN, snap);
    if (o_prom)
        call(NET_SETOPT, SO_PROMISC, 1);
    clock_init();
    eputs("TCPDUMP: Mitschnitt l\x84uft, Ende mit Strg+C\r\n");
    while (!stop) {
        io.h = so.proto;
        io.buf = (unsigned)rb;
        io.len = sizeof(rb);
        io.flags = 0;
        io.timeout = 500;
        r = DosNet(NET_RECV, &io, sizeof(io));
        clock_run();
        if (r == FAPI_ERR_TIMEOUT || r == FAPI_ERR_INTR)
            continue;
        if (FAPI_FAILED(r)) {
            fail("der Mitschnitt ist abgebrochen", "");
            break;
        }
        for (o = 0; o < r && !stop; o += (sizeof(*p) + p->caplen + 1) & ~1U) {
            p = (struct fapi_pkt *)(rb + o);
            if (o_if >= 0 && (p->dir == CAP_LO ? o_if != NIF_LO : p->ifc != o_if))
                continue;
            a = t_last - (unsigned)p->ticks;    /* so alt ist der Rahmen */
            t = a < 0x8000U && t_run > a ? t_run - a : a < 0x8000U ? 0 : t_run;
            k = dv(t, 100, &p_cs);
            p_sec = t_wall + k;
            p_us = mulu(10000, p_cs);
            pk = (u8 *)(p + 1);
            cap = p->caplen;
            plen = p->len;
            if (p->dir == CAP_LO)       /* Kopf ist dort nicht ausgefuellt */
                for (a = 0; a < 12; a++)
                    pk[a] = lo[a];
            packet();
        }
        to_flush();
    }
    r = call(NET_GETOPT, SO_PKTDROP, 0);
    DosClose(so.proto);
    to_flush();
    eputs("\r\n");
    to_h = STDERR;
    pn(n_hit);
    to_str(" Pakete aufgezeichnet, ");
    pn(n_all);
    to_str(" gesehen, ");
    pn(r);
    to_str(" verloren\r\n");
    to_flush();
}

static void list(void)
{
    unsigned i, k;
    static char t[48];
    for (i = 0; ; i++) {
        ni.ifc = i;
        k = DosNet(NET_IFINFO, &ni, sizeof(ni));
        if (k == FAPI_ERR_NONET) {
            fail("kein Netz (TCPIP.SYS fehlt)", "");
            DosExit(1);
        }
        if (k)
            break;
        pn(i);
        to_str(". ");
        to_str(ni.name);
        for (k = 0; k < ni.naddr; k++) {
            to_str(k ? ", " : "  ");
            to_str(net_ntop(ni.addr[k].a, t));
        }
        to_str("\r\n");
    }
    to_str("lo. 127.0.0.1\r\n");
    to_flush();
}

static void usage(void)
{
    puts("Zeigt den Netzverkehr dieses Rechners (wie tcpdump).\r\n\r\n"
         "TCPDUMP [-i Karte] [-c n] [-w Datei | -r Datei] [Schalter] [Filter]\r\n\r\n"
         "  -D  Karten auflisten           -i  nur diese Karte (0, 1 ..., lo)\r\n"
         "  -c  nach n Paketen aufh\x94ren    -s  nur n Byte je Paket\r\n"
         "  -w  als pcap-Datei speichern   -r  pcap-Datei anzeigen\r\n"
         "  -v  ausf\x81hrlicher              -q  k\x81rzer         -e  MAC-Adressen\r\n"
         "  -x  Inhalt als Hex             -X  Hex und Text   -A  Text\r\n"
         "  -t  ohne Zeit, -tt Sekunden seit 1970, -ttt Abstand, -tttt mit Datum\r\n"
         "  -p  nur Pakete an diesen Rechner   -l  jede Zeile sofort ausgeben\r\n\r\n"
         "Filter: host, net, port, portrange, src, dst, ether host, ip, ip6, arp,\r\n"
         "  tcp, udp, icmp, icmp6, broadcast, multicast, less, greater,\r\n"
         "  verkn\x81pft mit and, or, not und Klammern\r\n\r\n"
         "Beispiele: TCPDUMP -c 20 port 53\r\n"
         "           TCPDUMP -w NETZ.CAP host 192.168.1.5 and not port 22\r\n");
}

void main(void)
{
    static char wn[FAPI_PATHLEN], rn[FAPI_PATHLEN];
    unsigned i, snap = 0, o_d = 0;
    u8 k;
    char o;

    ta_open();
    while ((o = opt_next("i:nc:w:r:vexXAs:pqDtlSUN")) != 0)
        switch (o) {
        case 'i':
            o_if = same(opt_arg, "lo") ? NIF_LO : same(opt_arg, "any") ? -1 : (int)num(opt_arg);
            break;
        case 'c': n_max = num(opt_arg); break;
        case 'w': scopy(wn, opt_arg, sizeof(wn)); break;
        case 'r': scopy(rn, opt_arg, sizeof(rn)); break;
        case 's':
            snap = (unsigned)num(opt_arg);
            if (snap > 1514)
                snap = 0;
            else if (snap && snap < 14)
                snap = 14;
            break;
        case 'v': o_v++; break;
        case 'e': o_e = 1; break;
        case 'q': o_q = 1; break;
        case 'p': o_prom = 0; break;
        case 't': o_tt++; break;
        case 'l': case 'U': o_l = 1; break;
        case 'D': o_d = 1; break;
        case 'x': case 'X': case 'A':
            o_xe = o_x == o;
            o_x = o;
            break;
        }                               /* -n -S -N: ohnehin so          */
    if (o_d) {
        list();
        return;
    }
    for (i = 0; i < nops; i++) {
        scat(ftxt, op(i), sizeof(ftxt));
        scat(ftxt, " ", sizeof(ftxt));
    }
    fp_ = ftxt;
    nexttok();
    if (tok[0]) {
        k = expr(0);
        if (tok[0])
            bad("im Filter nicht verstanden: ", tok);
        if (k != nnd - 1)
            bin(F_AND, k, k);           /* die Wurzel steht immer zuletzt */
    }
    tz_init();
    if (rn[0]) {
        hr = DosOpen(rn);
        if (FAPI_FAILED(hr)) {
            fail("Datei nicht gefunden: ", rn);
            DosExit(1);
        }
    }
    if (wn[0]) {
        static const u32 gh[6] = { 0xA1B2C3D4UL, 0x00040002UL, 0, 0, 65535UL, 1 };
        hw = DosCreate(wn);
        if (FAPI_FAILED(hw)) {
            fail("kann nicht angelegt werden: ", wn);
            DosExit(1);
        }
        fput(gh, 24);
    }
    DosSetSigHandler(on_break, SIG_BREAK);
    if (rn[0])
        from_file();
    else
        live(snap);
    to_flush();
    if (hw != 0xFFFF) {
        fflush_();
        if (FAPI_FAILED(DosClose(hw))) {
            fail("Schreibfehler (Datentr\x84ger voll?)", "");
            DosExit(1);
        }
    }
}
