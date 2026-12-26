/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WSOCK32.DLL fuer Win32s auf AT-DOS 6.8 (docs/WIN32S.md "Stand WSOCK32"):
 * Windows Sockets 1.1. Die Sockets selbst gehoeren der WINSOCK der Win16-
 * Schicht (gui/wsock.c), OtSock reicht die Auftraege hinueber
 * (include/w32sock.h, gui/w32sock.c). Hier stehen die 32-Bit-Strukturen
 * (fd_set, hostent, servent, protoent), Bytefolge und Adressen als Text.
 *
 * Eigener Code nach der Spezifikation Windows Sockets 1.1; die Nummern der
 * Exporte sind festgelegt, weil Programme darueber binden. Fehler stehen
 * wie unter Windows NT dort, wo GetLastError sie liest.
 *
 * OL vor einer Funktion: Export, OL_(n) die Nummer (tools/w32exp.py --ol).
 */
#define STRICT 1
#include <stdarg.h>
#include <stddef.h>
#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include "../../include/w32sock.h"

#define OL
#define OL_(n)
typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;

#define AF_INET          2
#define SOCK_STREAM      1
#define SOL_SOCKET       0xFFFF
#define SO_LINGER        0x0080
#define FIONBIO          0x8004667EUL
#define WSAVERNOTSUPPORTED_ 10092
#define WSAHOST_NOT_FOUND_  11001
#define WSANO_DATA_      11004

typedef struct { u16 ver, high; char desc[257], stat[129]; u16 maxsock, maxudp; char *vendor; } WSAD;
typedef struct { u32 n, s[64]; } FDS;
typedef struct { long sec, usec; } TV;
typedef struct { char *name, **aliases; short type, len; char **addrs; } HOST;
typedef struct { char *name, **aliases; short port; char *proto; } SERV;
typedef struct { char *name, **aliases; short proto; } PROT;

u32 WINAPI OtSock(struct w32sk *c);

static void zero(void *d, u32 n) { while (n--) ((u8 *)d)[n] = 0; }
static void cpy(void *d, const void *s, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++)
        ((u8 *)d)[i] = ((const u8 *)s)[i];
}
static int fail(u32 e) { SetLastError(e); return -1; }
static u32 go(struct w32sk *c, u32 op, u32 s)
{
    c->op = op;
    c->s = s;
    if (OtSock(c) == SK_FEHL)
        SetLastError(c->err);
    return c->r;
}
#define NEU struct w32sk c; zero(&c, sizeof(c))

/* ---- Anmelden, Fehler, Haken ---- */
static char ds[] = "AT-DOS Windows Sockets 1.1", st[] = "Running";

OL_(115) OL int WINAPI WSAStartup(u16 ver, WSAD *d)
{
    NEU;
    if (!d)
        return WSAEFAULT;
    c.a = ver;
    if (go(&c, SK_START, 0) == SK_FEHL)
        return c.err;
    zero(d, sizeof(*d));
    d->ver = d->high = 0x0101;
    cpy(d->desc, ds, sizeof(ds));
    cpy(d->stat, st, sizeof(st));
    d->maxsock = 32;
    d->maxudp = 1472;
    return 0;
}
OL_(116) OL int WINAPI WSACleanup(void) { NEU; return go(&c, SK_CLEAN, 0); }
OL_(111) OL int WINAPI WSAGetLastError(void) { return GetLastError(); }
OL_(112) OL void WINAPI WSASetLastError(int e) { SetLastError(e); }

static FARPROC hook;
static BOOL WINAPI no_hook(void) { return FALSE; }     /* Vorgabe: warten  */
static FARPROC set_hook(FARPROC f)
{
    FARPROC o = hook ? hook : (FARPROC)no_hook;
    NEU;
    hook = f == (FARPROC)no_hook ? 0 : f;
    c.a = (u32)hook;
    go(&c, SK_HOOK, 0);
    return o;
}
OL_(109) OL FARPROC WINAPI WSASetBlockingHook(FARPROC f)
{
    if (!f) {
        SetLastError(WSAEFAULT);
        return 0;
    }
    return set_hook(f);
}
OL_(110) OL int WINAPI WSAUnhookBlockingHook(void) { set_hook(0); return 0; }
OL_(114) OL BOOL WINAPI WSAIsBlocking(void) { NEU; return go(&c, SK_BLOCK, 0); }
OL_(113) OL int WINAPI WSACancelBlockingCall(void) { NEU; return go(&c, SK_BREAK, 0); }

/* ---- Bytefolge, Adressen ---- */
OL_(9) OL u16 WINAPI htons(u16 v) { return (u16)(v << 8 | v >> 8); }
OL_(15) OL u16 WINAPI ntohs(u16 v) { return (u16)(v << 8 | v >> 8); }
static u32 swp(u32 v) { return v << 24 | (v & 0xFF00) << 8 | (v >> 8 & 0xFF00) | v >> 24; }
OL_(8) OL u32 WINAPI htonl(u32 v) { return swp(v); }
OL_(14) OL u32 WINAPI ntohl(u32 v) { return swp(v); }

/* a, a.b, a.b.c, a.b.c.d; Zahlen dezimal, 0 oktal, 0x hexadezimal. Der
   letzte Teil fuellt den Rest -> 1 gueltig, *r in Netzbytefolge */
static int aton(const char *s, u32 *r)
{
    u32 v[4], n = 0, i, a, x;
    for (;;) {
        u32 base = 10, any = 0;
        if (*s == '0') {
            base = 8;
            any = 1;
            if ((*++s | 32) == 'x') {
                base = 16;
                any = 0;
                s++;
            }
        }
        for (x = 0;; s++, any = 1) {
            u32 d = *s >= '0' && *s <= '9' ? *s - '0' : (*s | 32) >= 'a' && (*s | 32) <= 'f' ? (*s | 32) - 'a' + 10 : 99;
            if (d >= base)
                break;
            if (x > (0xFFFFFFFFUL - d) / base)
                return 0;
            x = x * base + d;
        }
        if (!any)
            return 0;
        v[n++] = x;
        if (*s != '.')
            break;
        if (n == 4)
            return 0;
        s++;
    }
    if (*s && *s != ' ' && !(*s >= 9 && *s <= 13))
        return 0;
    for (a = 0, i = 0; i + 1 < n; i++) {
        if (v[i] > 255)
            return 0;
        a |= v[i] << (24 - 8 * i);
    }
    if (n > 1 && v[n - 1] >> (8 * (5 - n)))
        return 0;
    *r = swp(a | v[n - 1]);
    return 1;
}
OL_(10) OL u32 WINAPI inet_addr(const char *s)
{
    u32 r;
    return s && aton(s, &r) ? r : 0xFFFFFFFFUL;
}
OL_(1100) OL u32 WINAPI inet_network(const char *s) { return swp(inet_addr(s)); }
OL_(11) OL char * WINAPI inet_ntoa(u32 a)
{
    static char b[16];
    char *p = b;
    int i;
    for (i = 0; i < 4; i++, a >>= 8) {
        u32 v = a & 255;
        if (v > 99) *p++ = (char)('0' + v / 100);
        if (v > 9) *p++ = (char)('0' + v / 10 % 10);
        *p++ = (char)('0' + v % 10);
        *p++ = '.';
    }
    p[-1] = 0;
    return b;
}

/* ---- Sockets ---- */
OL_(23) OL u32 WINAPI socket(int af, int type, int proto)
{
    NEU;
    c.a = type;
    c.b = proto;
    return go(&c, SK_SOCKET, af ? af : AF_INET);
}
OL_(3) OL int WINAPI closesocket(u32 s) { NEU; return go(&c, SK_CLOSE, s); }

static int sa_in(struct w32sk *c, const u8 *a, int len)
{
    if (!a || len < 16)
        return fail(WSAEFAULT);
    if (*(const u16 *)a != AF_INET)
        return fail(WSAEAFNOSUPPORT);
    cpy(c->sa, a, 16);
    return 0;
}
static void sa_out(struct w32sk *c, u8 *a, int *len)
{
    if (a && len && *len >= 16) {
        cpy(a, c->sa, 16);
        *len = 16;
    }
}
OL_(2) OL int WINAPI bind(u32 s, const u8 *a, int len)
{
    NEU;
    return sa_in(&c, a, len) ? -1 : go(&c, SK_BIND, s);
}
OL_(4) OL int WINAPI connect(u32 s, const u8 *a, int len)
{
    NEU;
    return sa_in(&c, a, len) ? -1 : go(&c, SK_CONNECT, s);
}
OL_(13) OL int WINAPI listen(u32 s, int n) { NEU; c.a = n; return go(&c, SK_LISTEN, s); }
OL_(1) OL u32 WINAPI accept(u32 s, u8 *a, int *len)
{
    NEU;
    if (a && (!len || *len < 16))
        return fail(WSAEFAULT);
    if (go(&c, SK_ACCEPT, s) != SK_FEHL)
        sa_out(&c, a, len);
    return c.r;
}
OL_(22) OL int WINAPI shutdown(u32 s, int how) { NEU; c.a = how; return go(&c, SK_SHUT, s); }

static int name(u32 op, u32 s, u8 *a, int *len)
{
    NEU;
    if (!a || !len || *len < 16)
        return fail(WSAEFAULT);
    if (go(&c, op, s) == SK_FEHL)
        return -1;
    sa_out(&c, a, len);
    return 0;
}
OL_(5) OL int WINAPI getpeername(u32 s, u8 *a, int *len) { return name(SK_PEER, s, a, len); }
OL_(6) OL int WINAPI getsockname(u32 s, u8 *a, int *len) { return name(SK_NAME, s, a, len); }

/* Mehr als ein Zwischenpuffer: in Stuecken. Bleibt ein Socket mittendrin
   stehen (nicht blockierend), zaehlt, was schon weg ist. UDP geht am Stueck,
   zu lange Pakete meldet die Gegenseite */
static int is_udp(u32 s)
{
    NEU;
    c.a = SOL_SOCKET;
    c.b = 0x1008;                       /* SO_TYPE                        */
    return go(&c, SK_GETOPT, s) == 0 && c.b != SOCK_STREAM;
}
static int put(u32 s, const char *b, int n, int fl, const u8 *to, int tl)
{
    int done = 0;
    NEU;
    if (n < 0 || (n && !b))
        return fail(WSAEFAULT);
    if (to) {
        if (sa_in(&c, to, tl))
            return -1;
        c.b = 1;
    }
    c.a = fl;
    for (;;) {
        c.p = (u32)b + done;
        c.n = n - done;
        if (c.n > SK_BUF && !is_udp(s))
            c.n = SK_BUF;
        if (go(&c, SK_SEND, s) == SK_FEHL)
            return done ? done : -1;
        done += c.r;
        if (!c.r || done >= n)
            return done;
    }
}
OL_(19) OL int WINAPI send(u32 s, const char *b, int n, int fl) { return put(s, b, n, fl, 0, 0); }
OL_(20) OL int WINAPI sendto(u32 s, const char *b, int n, int fl, const u8 *to, int tl)
{
    return put(s, b, n, fl, to, tl);
}
static int get(u32 s, char *b, int n, int fl, u8 *from, int *len)
{
    NEU;
    if (n < 0 || (n && !b) || (from && (!len || *len < 16)))
        return fail(WSAEFAULT);
    c.p = (u32)b;
    c.n = n;
    c.a = fl;
    c.b = from != 0;
    if (go(&c, SK_RECV, s) == SK_FEHL)
        return -1;
    sa_out(&c, from, len);
    return c.r;
}
OL_(16) OL int WINAPI recv(u32 s, char *b, int n, int fl) { return get(s, b, n, fl, 0, 0); }
OL_(17) OL int WINAPI recvfrom(u32 s, char *b, int n, int fl, u8 *from, int *len)
{
    return get(s, b, n, fl, from, len);
}
OL_(1107) OL int WINAPI WSARecvEx(u32 s, char *b, int n, int *fl)
{
    int f = fl ? *fl : 0;
    if (fl)
        *fl = 0;
    return get(s, b, n, f, 0, 0);
}

OL_(12) OL int WINAPI ioctlsocket(u32 s, u32 cmd, u32 *arg)
{
    NEU;
    if (!arg)
        return fail(WSAEFAULT);
    c.a = cmd;
    c.b = *arg;
    if (go(&c, SK_IOCTL, s) == SK_FEHL)
        return -1;
    if (cmd != FIONBIO)
        *arg = c.b;
    return 0;
}
OL_(7) OL int WINAPI getsockopt(u32 s, int lvl, int opt, char *v, int *len)
{
    NEU;
    if (!v || !len || *len < (lvl == SOL_SOCKET && opt == SO_LINGER ? 4 : 1))
        return fail(WSAEFAULT);
    c.a = lvl;
    c.b = opt;
    if (go(&c, SK_GETOPT, s) == SK_FEHL)
        return -1;
    if (*len > 4)
        *len = 4;
    cpy(v, &c.b, *len);
    return 0;
}
OL_(21) OL int WINAPI setsockopt(u32 s, int lvl, int opt, const char *v, int len)
{
    NEU;
    if (!v || len < 1)
        return fail(WSAEFAULT);
    c.a = lvl;
    c.b = opt;
    cpy(&c.n, v, len > 4 ? 4 : len);
    return go(&c, SK_SETOPT, s);
}

/* ---- select ---- */
OL_(151) OL int WINAPI __WSAFDIsSet(u32 s, FDS *f)
{
    u32 i;
    for (i = 0; i < f->n && i < 64; i++)
        if (f->s[i] == s)
            return 1;
    return 0;
}
OL_(18) OL int WINAPI select(int n, FDS *rd, FDS *wr, FDS *ex, const TV *tv)
{
    struct w32sel m;
    FDS *f[3];
    u32 i, k, any = 0;
    NEU;
    (void)n;
    f[0] = rd; f[1] = wr; f[2] = ex;
    for (i = 0; i < 3; i++) {
        m.f[i].n = 0xFFFF;
        if (!f[i])
            continue;
        m.f[i].n = (u16)(f[i]->n > 64 ? 64 : f[i]->n);
        for (k = 0; k < m.f[i].n; k++, any = 1)
            m.f[i].s[k] = f[i]->s[k] > 0xFFFE ? 0xFFFF : (u16)f[i]->s[k];
    }
    if (!any)
        return fail(WSAEINVAL);
    c.p = (u32)&m;
    c.a = SK_FEHL;
    if (tv) {
        if (tv->sec < 0 || tv->usec < 0)
            return fail(WSAEINVAL);
        c.a = tv->sec > 4000000 ? 4000000000UL : tv->sec * 1000UL + tv->usec / 1000;
    }
    if (go(&c, SK_SELECT, 0) == SK_FEHL)
        return -1;
    for (i = 0; i < 3; i++)
        if (f[i]) {
            f[i]->n = m.f[i].n;
            for (k = 0; k < m.f[i].n; k++)
                f[i]->s[k] = m.f[i].s[k];
        }
    return c.r;
}

/* ---- Namen ----
   Ergebnis in einem Block: Struktur, Zeiger, Adressen, Texte. Dieselbe
   Fassung fuellt den Puffer der WSAAsyncGet...-Aufrufe */
#define OBJ 512
static u32 obj_h[OBJ / 4], obj_s[OBJ / 4], obj_p[OBJ / 4];
static char *str(char **p, const char *s)
{
    char *r = *p;
    while ((*(*p)++ = *s++) != 0)
        ;
    return r;
}
static u32 mk_host(void *o, const struct w32host *w)
{
    HOST *h = o;
    char **v = (char **)(h + 1), *p = (char *)(v + 2 + w->n);
    u32 i;
    h->aliases = v;
    v[0] = 0;
    h->addrs = v + 1;
    for (i = 0; i < w->n; i++, p += 4) {
        *(u32 *)p = w->addr[i];
        h->addrs[i] = p;
    }
    h->addrs[i] = 0;
    h->type = AF_INET;
    h->len = 4;
    h->name = str(&p, w->name);
    return p - (char *)o;
}
static u32 mk_serv(void *o, const struct w32host *w, u16 port)
{
    SERV *h = o;
    char **v = (char **)(h + 1), *p = (char *)(v + 1);
    h->aliases = v;
    v[0] = 0;
    h->port = (short)port;
    h->name = str(&p, w->name);
    h->proto = str(&p, w->proto);
    return p - (char *)o;
}
static void cut(char *d, const char *s, u32 n)
{
    while (n-- > 1 && *s)
        *d++ = *s++;
    *d = 0;
}
/* -> Laenge des Ergebnisses in o, 0 = Fehler (steht in GetLastError) */
static u32 by_name(void *o, const char *nm)
{
    struct w32host w;
    NEU;
    zero(&w, sizeof(w));
    if (nm && *nm)
        cut(w.name, nm, sizeof(w.name));
    else {                              /* ohne Namen: der eigene Rechner */
        c.p = (u32)w.name;
        c.n = sizeof(w.name);
        if (go(&c, SK_HNAME, 0) == SK_FEHL)
            return 0;
    }
    c.p = (u32)&w;
    return go(&c, SK_HOST, 0) == SK_FEHL ? 0 : mk_host(o, &w);
}
static u32 by_addr(void *o, const u32 *a, int len, int type)
{
    struct w32host w;
    NEU;
    if (!a || len < 4) {
        SetLastError(WSAEFAULT);
        return 0;
    }
    if (type != AF_INET) {
        SetLastError(WSAEAFNOSUPPORT);
        return 0;
    }
    c.p = (u32)&w;                      /* der Kernel fragt nicht rueckwaerts:
                                           Name = Adresse als Text        */
    zero(&w, sizeof(w));
    cpy(w.name, inet_ntoa(*a), 16);
    return go(&c, SK_HOST, 0) == SK_FEHL ? 0 : mk_host(o, &w);
}
static u32 serv(void *o, const char *nm, int port, const char *pr)
{
    struct w32host w;
    NEU;
    zero(&w, sizeof(w));
    if (nm)
        cut(w.name, nm, sizeof(w.name));
    if (pr)
        cut(w.proto, pr, sizeof(w.proto));
    c.p = (u32)&w;
    c.a = port;
    c.b = pr != 0;
    return go(&c, SK_SERV, 0) == SK_FEHL ? 0 : mk_serv(o, &w, (u16)c.r);
}
static const struct { char n[5]; u8 p; } prt[] = {
    { "ip", 0 }, { "icmp", 1 }, { "tcp", 6 }, { "udp", 17 }
};
static u32 prot(void *o, const char *nm, int nr)
{
    PROT *h = o;
    char **v = (char **)(h + 1), *p = (char *)(v + 1);
    int i;
    for (i = 0; i < 4; i++)
        if (nm ? !lstrcmpiA(nm, prt[i].n) : prt[i].p == nr) {
            h->aliases = v;
            v[0] = 0;
            h->proto = prt[i].p;
            h->name = str(&p, prt[i].n);
            return p - (char *)o;
        }
    SetLastError(WSANO_DATA_);
    return 0;
}
OL_(52) OL HOST * WINAPI gethostbyname(const char *n) { return by_name(obj_h, n) ? (HOST *)obj_h : 0; }
OL_(51) OL HOST * WINAPI gethostbyaddr(const char *a, int len, int type)
{
    return by_addr(obj_h, (const u32 *)a, len, type) ? (HOST *)obj_h : 0;
}
OL_(55) OL SERV * WINAPI getservbyname(const char *n, const char *p)
{
    if (!n) {
        SetLastError(WSAEFAULT);
        return 0;
    }
    return serv(obj_s, n, 0, p) ? (SERV *)obj_s : 0;
}
OL_(56) OL SERV * WINAPI getservbyport(int port, const char *p)
{
    return serv(obj_s, 0, port, p) ? (SERV *)obj_s : 0;
}
OL_(53) OL PROT * WINAPI getprotobyname(const char *n)
{
    if (!n) {
        SetLastError(WSAEFAULT);
        return 0;
    }
    return prot(obj_p, n, 0) ? (PROT *)obj_p : 0;
}
OL_(54) OL PROT * WINAPI getprotobynumber(int n) { return prot(obj_p, 0, n) ? (PROT *)obj_p : 0; }
OL_(57) OL int WINAPI gethostname(char *b, int n)
{
    NEU;
    if (!b || n < 1)
        return fail(WSAEFAULT);
    c.p = (u32)b;
    c.n = n;
    return go(&c, SK_HNAME, 0);
}

/* ---- asynchron ---- */
/* Fenster und Nachricht wie Win16. Die Antwort wird gleich geholt und in den
   Puffer des Programms gelegt; Zeiger darin gelten fuer den Puffer, deshalb
   erst dort zusammengesetzt. Die Nachricht kommt aus der Hauptschleife der
   Oberflaeche, also immer nach der Rueckkehr */
static HANDLE answer(HWND h, UINT m, u32 *o, u32 len, char *buf, int bl)
{
    u32 i, d;
    NEU;
    if (!len)
        c.b = GetLastError();
    else if (!buf || (int)len > bl)
        c.b = WSAENOBUFS;
    else {
        d = (u32)buf - (u32)o;                  /* Zeiger verschieben     */
        for (i = 0; i < len / 4; i++)
            if (o[i] >= (u32)o && o[i] < (u32)o + len)
                o[i] += d;
        cpy(buf, o, len);
    }
    c.a = m;
    c.n = len;
    return (HANDLE)(go(&c, SK_POST, (u32)h) == SK_FEHL ? 0 : c.r);
}
#define ASY(call) { u32 o[OBJ / 4]; u32 n; zero(o, sizeof(o)); n = call; return answer(h, m, o, n, b, l); }
OL_(103) OL HANDLE WINAPI WSAAsyncGetHostByName(HWND h, UINT m, const char *n1, char *b, int l)
ASY(by_name(o, n1))
OL_(102) OL HANDLE WINAPI WSAAsyncGetHostByAddr(HWND h, UINT m, const char *a, int al, int t, char *b, int l)
ASY(by_addr(o, (const u32 *)a, al, t))
OL_(107) OL HANDLE WINAPI WSAAsyncGetServByName(HWND h, UINT m, const char *n1, const char *p, char *b, int l)
ASY(serv(o, n1, 0, p))
OL_(106) OL HANDLE WINAPI WSAAsyncGetServByPort(HWND h, UINT m, int port, const char *p, char *b, int l)
ASY(serv(o, 0, port, p))
OL_(105) OL HANDLE WINAPI WSAAsyncGetProtoByName(HWND h, UINT m, const char *n1, char *b, int l)
ASY(prot(o, n1 ? n1 : "", 0))
OL_(104) OL HANDLE WINAPI WSAAsyncGetProtoByNumber(HWND h, UINT m, int nr, char *b, int l)
ASY(prot(o, 0, nr))
OL_(108) OL int WINAPI WSACancelAsyncRequest(HANDLE h) { NEU; c.a = (u32)h; return go(&c, SK_CANCEL, 0); }
OL_(101) OL int WINAPI WSAAsyncSelect(u32 s, HWND h, UINT m, long ev)
{
    NEU;
    c.a = m;
    c.b = ev;
    c.n = s;
    return go(&c, SK_ASYNC, (u32)h);
}

/* ---- Erweiterungen von Windows NT: melden, dass es sie nicht gibt ---- */
OL_(1101) OL void * WINAPI getnetbyname(const char *n) { (void)n; SetLastError(WSANO_DATA_); return 0; }
OL_(1140) OL BOOL WINAPI TransmitFile(u32 s, HANDLE f, u32 n, u32 k, void *o, void *b, u32 fl)
{
    (void)s; (void)f; (void)n; (void)k; (void)o; (void)b; (void)fl;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}
OL_(1141) OL BOOL WINAPI AcceptEx(u32 s, u32 a, void *b, u32 n, u32 l, u32 r, u32 *k, void *o)
{
    (void)s; (void)a; (void)b; (void)n; (void)l; (void)r; (void)k; (void)o;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

BOOL WINAPI SkMain(HINSTANCE h, DWORD why, void *res)
{
    (void)res;
    if (why == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(h);
    return TRUE;
}
