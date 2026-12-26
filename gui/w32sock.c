/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - Windows Sockets fuer 32-Bit-Programme, 16-Bit-Seite
 * (docs/WIN32S.md "Stand WSOCK32"). WSOCK32.DLL (win32/sock/) kennt die
 * Strukturen des Programms und schickt Auftraege (include/w32sock.h); hier
 * rufen sie die WINSOCK der Win16-Schicht (gui/wsock.c). Sockets, Fehler,
 * Blockieren und die Nachrichten von WSAAsyncSelect sind also dieselben.
 */
#include "w32.h"
#include "w32sock.h"

struct fdset { WORD n; WORD s[64]; };
struct timeval { long sec, usec; };
struct hostent { LPSTR name; LPSTR FAR *aliases; short type, len; LPSTR FAR *addrs; };
struct servent { LPSTR name; LPSTR FAR *aliases; short port; LPSTR proto; };

WORD  API GlobalAlloc(WORD fl, DWORD n);
DWORD API GlobalLock(WORD h);
short API WSAStartup(WORD ver, void FAR *d);
short API WSACleanup(void);
short API WSAGetLastError(void);
void  API WSASetLastError(short e);
BOOL  API WSAIsBlocking(void);
short API WSACancelBlockingCall(void);
short API WSACancelAsyncRequest(WORD id);
short API WSAAsyncSelect(WORD s, HWND h, WORD m, long ev);
WORD  API ws_socket(short af, short type, short proto);
short API closesocket(WORD s);
short API ws_bind(WORD s, const BYTE FAR *a, short len);
short API ws_listen(WORD s, short n);
WORD  API ws_accept(WORD s, BYTE FAR *a, short FAR *len);
short API ws_connect(WORD s, const BYTE FAR *a, short len);
short API ws_send(WORD s, LPCSTR b, short n, short f);
short API ws_sendto(WORD s, LPCSTR b, short n, short f, const BYTE FAR *to, short tl);
short API ws_recv(WORD s, LPSTR b, short n, short f);
short API ws_recvfrom(WORD s, LPSTR b, short n, short f, BYTE FAR *from, short FAR *fl);
short API ws_shutdown(WORD s, short how);
short API getpeername(WORD s, BYTE FAR *a, short FAR *l);
short API getsockname(WORD s, BYTE FAR *a, short FAR *l);
short API ioctlsocket(WORD s, long cmd, DWORD FAR *arg);
short API getsockopt(WORD s, short lvl, short opt, LPSTR v, short FAR *len);
short API setsockopt(WORD s, short lvl, short opt, LPCSTR v, short len);
short API ws_select(short nfds, struct fdset FAR *rd, struct fdset FAR *wr, struct fdset FAR *ex,
                    const struct timeval FAR *tv);
struct hostent FAR * API gethostbyname(LPCSTR name);
struct hostent FAR * API gethostbyaddr(LPCSTR a, short len, short type);
short API gethostname(LPSTR s, short n);
struct servent FAR * API getservbyname(LPCSTR n, LPCSTR p);
struct servent FAR * API getservbyport(short port, LPCSTR p);
WORD  ws_async(HWND h, WORD m, WORD len, WORD err);
void  ws_sethook32(DWORD proc, DWORD (*call)(DWORD));

#define WSAEFAULT      10014
#define WSAEMSGSIZE    10040
#define WSAEINPROGRESS 10036
static DWORD res(WORD r) { return r == 0xFFFFu ? SK_FEHL : (DWORD)r; }

/* Zwischenpuffer des Programms. Wer wartet, laesst andere Programme laufen,
   deshalb hat jedes seinen; ein zweiter Aufruf desselben Programms (aus dem
   Blockier-Haken) wird vorher abgewiesen */
static LPSTR sk_buf(void)
{
    struct w32env FAR *e = ENV;
    if (WSAIsBlocking()) {
        WSASetLastError(WSAEINPROGRESS);
        return 0;
    }
    if (!e->skb && !(e->skb = GlobalAlloc(0x42, SK_BUF))) {
        WSASetLastError(10055);                 /* WSAENOBUFS             */
        return 0;
    }
    return (LPSTR)GlobalLock(e->skb);
}
static DWORD hook32(DWORD proc)                 /* Haken: noch mehr zu tun? */
{
    return w32_call(proc, 0, (const DWORD FAR *)0);
}

static DWORD sk_host(struct w32sk FAR *c)
{
    struct w32host h;
    struct hostent FAR *e;
    WORD i;
    GET(c->p, &h, sizeof(h));
    h.name[sizeof(h.name) - 1] = 0;
    e = c->a ? gethostbyaddr((LPCSTR)h.addr, 4, 2) : gethostbyname(h.name);
    if (!e)
        return SK_FEHL;
    fstrncpy(h.name, e->name, sizeof(h.name));
    for (i = 0; i < 4 && e->addrs[i]; i++)
        h.addr[i] = *(DWORD FAR *)e->addrs[i];
    h.n = i;
    PUT(c->p, &h, sizeof(h));
    return 0;
}
static DWORD sk_serv(struct w32sk FAR *c)
{
    struct w32host h;
    struct servent FAR *e;
    LPCSTR p;
    GET(c->p, &h, sizeof(h));
    h.name[sizeof(h.name) - 1] = 0;
    h.proto[sizeof(h.proto) - 1] = 0;
    p = c->b ? (LPCSTR)h.proto : (LPCSTR)0;
    e = h.name[0] ? getservbyname(h.name, p) : getservbyport((short)c->a, p);
    if (!e)
        return SK_FEHL;
    fstrncpy(h.name, e->name, sizeof(h.name));
    fstrncpy(h.proto, e->proto, sizeof(h.proto));
    PUT(c->p, &h, sizeof(h));
    return (WORD)e->port;
}
static DWORD sk_select(struct w32sk FAR *c)
{
    struct w32sel m;
    struct timeval t;
    struct fdset FAR *f[3];
    WORD i, r;
    GET(c->p, &m, sizeof(m));
    for (i = 0; i < 3; i++)
        f[i] = m.f[i].n == 0xFFFF ? (struct fdset FAR *)0 : (struct fdset FAR *)&m.f[i];
    t.sec = 0;
    t.usec = 0;
    if (c->a != SK_FEHL) {                      /* ms: ws_select rechnet zurueck */
        t.sec = c->a / 1000;
        t.usec = (c->a % 1000) * 1000;
    }
    r = ws_select(0, f[0], f[1], f[2], c->a == SK_FEHL ? (struct timeval FAR *)0 : (struct timeval FAR *)&t);
    if (r != 0xFFFF)
        PUT(c->p, &m, sizeof(m));
    return res(r);
}

static DWORD sk_do(struct w32sk FAR *c)
{
    WORD s = c->s > 0xFFFE ? 0xFFFF : (WORD)c->s, n, r;
    short l = 16;
    LPSTR b;
    switch ((WORD)c->op) {
    case SK_START:
        r = WSAStartup((WORD)c->a, (void FAR *)0);
        if (r)
            WSASetLastError(r);
        return r ? SK_FEHL : 0;
    case SK_CLEAN:
        return res((WORD)WSACleanup());
    case SK_SOCKET:
        return res(ws_socket(w32_co(c->s), w32_co(c->a), w32_co(c->b)));
    case SK_CLOSE:
        return res((WORD)closesocket(s));
    case SK_BIND:
        return res((WORD)ws_bind(s, c->sa, 16));
    case SK_LISTEN:
        return res((WORD)ws_listen(s, w32_co(c->a)));
    case SK_ACCEPT:
        return res(ws_accept(s, c->sa, (short FAR *)&l));
    case SK_CONNECT:
        return res((WORD)ws_connect(s, c->sa, 16));
    case SK_SEND:
        if (c->n > SK_BUF) {
            WSASetLastError(WSAEMSGSIZE);
            return SK_FEHL;
        }
        if (!(b = sk_buf()))
            return SK_FEHL;
        n = (WORD)c->n;
        if (n)
            GET(c->p, b, n);
        r = c->b ? ws_sendto(s, b, n, (short)c->a, c->sa, 16) : ws_send(s, b, n, (short)c->a);
        return res(r);
    case SK_RECV:
        if (!(b = sk_buf()))
            return SK_FEHL;
        n = c->n > SK_BUF ? SK_BUF : (WORD)c->n;
        r = c->b ? ws_recvfrom(s, b, n, (short)c->a, c->sa, (short FAR *)&l) : ws_recv(s, b, n, (short)c->a);
        if (r != 0xFFFF && r)
            PUT(c->p, b, r);
        return res(r);
    case SK_SHUT:
        return res((WORD)ws_shutdown(s, w32_co(c->a)));
    case SK_PEER:
        return res((WORD)getpeername(s, c->sa, (short FAR *)&l));
    case SK_NAME:
        return res((WORD)getsockname(s, c->sa, (short FAR *)&l));
    case SK_IOCTL:
        return res((WORD)ioctlsocket(s, c->a, (DWORD FAR *)&c->b));
    case SK_GETOPT: {
        DWORD v = 0;
        l = 4;
        r = getsockopt(s, (short)c->a, (short)c->b, (LPSTR)&v, (short FAR *)&l);
        c->b = v;
        return res(r);
    }
    case SK_SETOPT:
        return res((WORD)setsockopt(s, (short)c->a, (short)c->b, (LPCSTR)&c->n, 4));
    case SK_SELECT:
        return sk_select(c);
    case SK_HOST:
        return sk_host(c);
    case SK_HNAME: {
        char nm[128];
        n = c->n > sizeof(nm) ? sizeof(nm) : (WORD)c->n;
        if (gethostname(nm, n))
            return SK_FEHL;
        PUT(c->p, nm, fstrlen(nm) + 1);
        return 0;
    }
    case SK_SERV:
        return sk_serv(c);
    case SK_ASYNC:
        s = c->n > 0xFFFE ? 0xFFFF : (WORD)c->n;
        return res((WORD)WSAAsyncSelect(s, LOWORD(c->s), LOWORD(c->a), c->b));
    case SK_POST:
        r = ws_async(LOWORD(c->s), LOWORD(c->a), LOWORD(c->n), LOWORD(c->b));
        return r ? r : SK_FEHL;
    case SK_CANCEL:
        return res((WORD)WSACancelAsyncRequest(LOWORD(c->a)));
    case SK_BLOCK:
        return WSAIsBlocking();
    case SK_BREAK:
        return res((WORD)WSACancelBlockingCall());
    case SK_HOOK:
        ws_sethook32(c->a, hook32);
        return 0;
    }
    WSASetLastError(WSAEFAULT);
    return SK_FEHL;
}

static DWORD __far __cdecl o_Sock(DWORD p)
{
    struct w32sk c;
    GET(p, &c, sizeof(c));
    c.err = 0;
    c.r = sk_do((struct w32sk FAR *)&c);
    if (c.r == SK_FEHL)
        c.err = (WORD)WSAGetLastError();
    PUT(p, &c, sizeof(c));
    return c.r;
}
#define F(name, fn, n) { name, (W32FN)fn, n }
const struct w32imp __far w32_socktab[] = {
    F("OtSock", o_Sock, 1),
    { 0, 0, 0 }
};
