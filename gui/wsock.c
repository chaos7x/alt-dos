/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - WINSOCK.DLL (Windows Sockets 1.1) ueber die Sockets des
 * Kernels (NKD_NET, docs/NETZWERK.md). Welche Aufrufe es gibt, steht in
 * der 16-Bit-Spec von Wine-20020228 (dlls/winsock/winsock.spec, X11-
 * Lizenz, nur nachgelesen) und der Spezifikation Windows Sockets 1.1; der
 * Code ist eigener (docs/GUI-WIN16.md "Win16 nach Wine").
 *
 * Alle Sockets stehen im Kernel nicht blockierend (SO_NONBLOCK). Ein
 * "blockierender" Aufruf eines Programms wartet hier: nachsehen, sonst an
 * die anderen Tasks abgeben (oder den Blockier-Haken des Programms rufen)
 * und wieder nachsehen - so steht die Oberflaeche nie. WSAAsyncSelect und
 * die WSAAsyncGet*-Aufrufe melden sich aus der Hauptschleife (ws_poll).
 * Der Kernel liest und schreibt Puffer nur im DS des Aufrufers: Auftrag
 * und Datenpuffer liegen zusammen in einem fernen Segment (wx).
 */
#include "gui.h"

BOOL API Yield(void);
BOOL API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
BOOL API IsWindow(HWND h);
DWORD API GetTickCount(void);

#define WSABASEERR          10000
#define WSAEINTR            10004
#define WSAEBADF            10009
#define WSAEFAULT           10014
#define WSAEINVAL           10022
#define WSAEMFILE           10024
#define WSAEWOULDBLOCK      10035
#define WSAEINPROGRESS      10036
#define WSAEALREADY         10037
#define WSAENOTSOCK         10038
#define WSAEMSGSIZE         10040
#define WSAENOPROTOOPT      10042
#define WSAEPROTONOSUPPORT  10043
#define WSAESOCKTNOSUPPORT  10044
#define WSAEOPNOTSUPP       10045
#define WSAEAFNOSUPPORT     10047
#define WSAEADDRINUSE       10048
#define WSAENETDOWN         10050
#define WSAENETUNREACH      10051
#define WSAECONNABORTED     10053
#define WSAECONNRESET       10054
#define WSAENOBUFS          10055
#define WSAEISCONN          10056
#define WSAENOTCONN         10057
#define WSAESHUTDOWN        10058
#define WSAETIMEDOUT        10060
#define WSAECONNREFUSED     10061
#define WSASYSNOTREADY      10091
#define WSAVERNOTSUPPORTED  10092
#define WSANOTINITIALISED   10093
#define WSAHOST_NOT_FOUND   11001
#define WSATRY_AGAIN        11002
#define WSANO_DATA          11004

#define FD_READ     0x01
#define FD_WRITE    0x02
#define FD_OOB      0x04
#define FD_ACCEPT   0x08
#define FD_CONNECT  0x10
#define FD_CLOSE    0x20

#define FIONREAD    0x4004667FL
#define FIONBIO     0x8004667EL
#define SIOCATMARK  0x40047307L

#define SOL_SOCKET  0xFFFF
#define SO_DEBUG        0x0001
#define SO_ACCEPTCONN   0x0002
#define SO_REUSEADDR    0x0004
#define SO_KEEPALIVE    0x0008
#define SO_DONTROUTE    0x0010
#define SO_BROADCAST_W  0x0020
#define SO_LINGER       0x0080
#define SO_OOBINLINE    0x0100
#define SO_SNDBUF       0x1001
#define SO_RCVBUF       0x1002
#define SO_ERROR        0x1007
#define SO_TYPE         0x1008
#define IPPROTO_TCP     6
#define TCP_NODELAY     1

#define INVALID_SOCKET  0xFFFFu
#define SOCKET_ERROR    (-1)

/* ---- gemeinsamer Auftragsbereich (ein Segment, DS fuer den Kernel) ---- */
#define WBUF    4096
static struct wsx {
    struct fapi_sockio  io;
    struct fapi_socket  so;
    struct fapi_select  sl;
    struct fapi_resolve rs;
    struct fapi_hostname hn;
    struct fapi_netif   nif;
    char   name[16];
    char   ln[160];                 /* HOSTS: Dateiname, Zeile          */
    char   buf[WBUF];
} wx;
#define WSEL    SELOF((void FAR *)&wx)
#define WOFF(f) OFFOF((void FAR *)&wx.f)

static WORD net(WORD fn, WORD off, WORD n)
{
    return fapi_sel(NKD_NET, WSEL, fn, off, n);
}

/* ---- Sockets der Programme ---- */
#define NWS 32
#define WF_NB       0x01            /* Programm will nicht blockierend   */
#define WF_LISTEN   0x02
#define WF_CONN     0x04            /* connect laeuft                    */
#define WF_UDP      0x08
#define WF_RDSHUT   0x10
#define WF_CLOSED   0x20            /* FD_CLOSE gemeldet                 */
#define WF_WRSENT   0x40            /* FD_WRITE gemeldet (bis WOULDBLOCK) */
#define WF_BOUND    0x80            /* bind war da                       */
static struct wsock {
    WORD  h;                        /* Handle des Kernels, 0 = frei      */
    short task;
    BYTE  fl, last;                 /* WF_*, zuletzt gemeldete Bereitschaft */
    BYTE  any;                      /* an INADDR_ANY gebunden            */
    HWND  ahwnd;                    /* WSAAsyncSelect                    */
    WORD  amsg, aev;
} ws[NWS];

/* je Task: Fehler, Anmeldungen, Blockieren */
static struct wtk {
    WORD  err;
    BYTE  up;                       /* WSAStartup-Zaehler                */
    BYTE  blk, cancel;
    void FAR *hook;                 /* WSASetBlockingHook                */
    DWORD hook32;                   /* derselbe von WSOCK32.DLL (Win32s) */
} wk[NWT + 1];
static DWORD (*__far ws_call32)(DWORD);         /* ruft ihn (w32sock.c)  */
#define WK  (&wk[cur_task + 1])
#define WP  (&wk[own_task() + 1])       /* WSAStartup: je Programm        */

static void seterr(WORD e) { WK->err = e; }

static struct wsock FAR *find(WORD s)
{
    short i;
    if (!s || s == INVALID_SOCKET)
        return 0;
    for (i = 0; i < NWS; i++)
        if (ws[i].h == s)
            return (struct wsock FAR *)&ws[i];
    return 0;
}

static WORD maperr(WORD r)
{
    switch (r) {
    case NK_E_AGAIN:    return WSAEWOULDBLOCK;
    case NK_E_RESET:    return WSAECONNRESET;
    case NK_E_TIMEOUT:  return WSAETIMEDOUT;
    case NK_E_NONET:    return WSAENETDOWN;
    case NK_E_FULL:     return WSAENOBUFS;
    case NK_E_INUSE:    return WSAEADDRINUSE;
    }
    return WSAEINVAL;
}

/* Socket gueltig und Winsock angemeldet? */
static struct wsock FAR *sk_of(WORD s)
{
    struct wsock FAR *w;
    if (!WP->up) {
        seterr(WSANOTINITIALISED);
        return 0;
    }
    if (WK->blk) {
        seterr(WSAEINPROGRESS);
        return 0;
    }
    if ((w = find(s)) == 0)
        seterr(WSAENOTSOCK);
    return w;
}

/* Bereitschaft (SEL_*) ohne Warten */
static BYTE ready(WORD h, BYTE want)
{
    wx.sl.n = 1;
    wx.sl.timeout = 0;
    wx.sl.e[0].h = h;
    wx.sl.e[0].want = want;
    wx.sl.e[0].ready = 0;
    if (NK_FAILED(net(NET_SELECT, WOFF(sl), sizeof(wx.sl))))
        return SEL_ERR;
    return wx.sl.e[0].ready;
}

/* Vorgabe ohne eigenen Haken, wie in Windows Sockets 1.1 beschrieben: eine
   Nachricht abholen und verteilen, sonst zeichnet das Programm nicht,
   solange es wartet. WM_QUIT bleibt stehen und bricht das Warten ab */
BOOL API TranslateMessage(const MSG FAR *m);
BOOL API PeekMessage(MSG FAR *m, HWND h, WORD lo, WORD hi, WORD rem);
static BOOL def_hook(struct wtk FAR *k)
{
    MSG m;
    if (!PeekMessage(&m, 0, 0, 0, 1))           /* PM_REMOVE            */
        return 0;
    if (m.message == 0x0012) {                  /* WM_QUIT              */
        PostQuitMessage((short)m.wParam);
        k->cancel = 1;
        return 0;
    }
    TranslateMessage(&m);
    DispatchMessage(&m);
    return 1;
}
/* Blockier-Haken des Programms: ruft ihn, solange er Arbeit meldet */
static void run_hook(struct wtk FAR *k, short most)
{
    while (most-- && (k->hook ? (BOOL)call16f(k->hook, 0, 0, (const WORD FAR *)0) :
                      k->hook32 ? (BOOL)ws_call32(k->hook32) : def_hook(k)))
        ;
}
void ws_sethook32(DWORD proc, DWORD (*call)(DWORD))
{
    ws_call32 = call;
    WK->hook32 = proc;
}

/* "blockierend" warten, bis h bereit ist; 0 = gut, sonst Fehler (WSA) */
static WORD wait_for(WORD h, BYTE want)
{
    struct wtk FAR *k = WK;
    WORD r = 0;
    if (cur_task < 0)
        return ready(h, want) ? 0 : WSAEWOULDBLOCK;
    k->blk = 1;
    k->cancel = 0;
    for (;;) {
        if (ready(h, want))
            break;
        if (k->cancel) {
            r = WSAEINTR;
            break;
        }
        run_hook(k, 32);
        Yield();
    }
    k->blk = 0;
    return r;
}

static BYTE has_peer(WORD s)                    /* verbunden?           */
{
    wx.io.h = s;
    return !NK_FAILED(net(NET_GETPEER, WOFF(io), sizeof(wx.io)));
}

static void sa_in(const BYTE FAR *a, WORD len)  /* Windows -> Kernel */
{
    fmemset((void FAR *)&wx.io.addr, 0, sizeof(wx.io.addr));
    wx.io.addr.len = 16;
    wx.io.addr.family = AF_INET;
    if (a && len >= 8) {
        wx.io.addr.port = *(const WORD FAR *)(a + 2);
        fmemcpy((void FAR *)wx.io.addr.a4, a + 4, 4);
    }
}
static void sa_out(BYTE FAR *a, short FAR *len)  /* Kernel -> Windows */
{
    if (!a)
        return;
    if (len && *len < 16) {
        *len = 16;
        return;
    }
    fmemset(a, 0, 16);
    *(WORD FAR *)a = AF_INET;
    *(WORD FAR *)(a + 2) = wx.io.addr.port;
    if (wx.io.addr.family == AF_INET6) {        /* ::ffff:a.b.c.d       */
        fmemcpy(a + 4, (void FAR *)&wx.io.addr.a6[12], 4);
    } else
        fmemcpy(a + 4, (void FAR *)wx.io.addr.a4, 4);
    if (len)
        *len = 16;
}

/* ---- Bytefolge, Adressen ---- */
WORD API ws_htons(WORD v) { return (WORD)((v << 8) | (v >> 8)); }
DWORD API ws_htonl(DWORD v)
{
    return ((v & 0xFF) << 24) | ((v & 0xFF00) << 8) |
           ((v >> 8) & 0xFF00) | (v >> 24);
}

DWORD API inet_addr(LPCSTR s)
{
    DWORD r = 0;
    WORD part, n = 0;
    if (!s)
        return 0xFFFFFFFFUL;
    for (;;) {
        if (*s < '0' || *s > '9')
            return 0xFFFFFFFFUL;
        part = 0;
        while (*s >= '0' && *s <= '9') {
            part = part * 10 + (*s++ - '0');
            if (part > 255)
                return 0xFFFFFFFFUL;
        }
        r |= (DWORD)part << (8 * n);            /* Netzbytefolge im Speicher */
        if (++n == 4)
            break;
        if (*s++ != '.')
            return 0xFFFFFFFFUL;
    }
    return *s && *s != ' ' ? 0xFFFFFFFFUL : r;
}

static char ntoa_buf[18];
LPSTR API inet_ntoa(DWORD a)
{
    char FAR *p = ntoa_buf;
    short i;
    for (i = 0; i < 4; i++) {
        BYTE b = (BYTE)(a >> (8 * i));
        if (b >= 100) *p++ = (char)('0' + b / 100);
        if (b >= 10) *p++ = (char)('0' + b / 10 % 10);
        *p++ = (char)('0' + b % 10);
        *p++ = '.';
    }
    p[-1] = 0;
    return (LPSTR)ntoa_buf;
}

/* ---- Anmelden ---- */
struct wsadata {
    WORD ver, hiver;
    char desc[257], stat[129];
    WORD maxsock, maxudp;
    LPSTR vendor;
};

short API WSAStartup(WORD ver, struct wsadata FAR *d)
{
    static const char dsc[] = "AT-DOS Windows Sockets 1.1";
    if ((ver & 0xFF) < 1 || ((ver & 0xFF) == 1 && (ver >> 8) < 1))
        return WSAVERNOTSUPPORTED;
    if (d) {
        fmemset(d, 0, sizeof(*d));
        d->ver = 0x0101;
        d->hiver = 0x0101;
        fmemcpy(d->desc, (const void FAR *)dsc, sizeof(dsc));
        fmemcpy(d->stat, (const void FAR *)"Running", 8);
        d->maxsock = NWS;
        d->maxudp = 1472;
    }
    if (WP->up < 255)
        WP->up++;
    return 0;
}

static void close_task(short t)
{
    short i;
    for (i = 0; i < NWS; i++)
        if (ws[i].h && ws[i].task == t) {
            DosClose(ws[i].h);
            ws[i].h = 0;
        }
}

short API WSACleanup(void)
{
    if (!WP->up) {
        seterr(WSANOTINITIALISED);
        return SOCKET_ERROR;
    }
    if (--WP->up == 0)
        close_task(own_task());
    return 0;
}

/* Task endet: seine Sockets zu (krnl.c task_reap) */
void ws_task_end(int t)
{
    close_task((short)t);
    fmemset((void FAR *)&wk[t + 1], 0, sizeof(wk[0]));
}

short API WSAGetLastError(void) { return (short)WK->err; }
void  API WSASetLastError(short e) { WK->err = (WORD)e; }
BOOL  API WSAIsBlocking(void) { return WK->blk; }
short API WSACancelBlockingCall(void)
{
    if (!WK->blk) {
        seterr(WSAEINVAL);
        return SOCKET_ERROR;
    }
    WK->cancel = 1;
    return 0;
}
void FAR * API WSASetBlockingHook(void FAR *f)
{
    void FAR *o = WK->hook;
    WK->hook = f;
    return o;
}
short API WSAUnhookBlockingHook(void) { WK->hook = 0; return 0; }

/* ---- Sockets ---- */
WORD API ws_socket(short af, short type, short proto)
{
    short i;
    WORD r;
    if (!WP->up) {
        seterr(WSANOTINITIALISED);
        return INVALID_SOCKET;
    }
    if (af != AF_INET) {
        seterr(WSAEAFNOSUPPORT);
        return INVALID_SOCKET;
    }
    if (type != SOCK_STREAM && type != SOCK_DGRAM) {
        seterr(WSAESOCKTNOSUPPORT);
        return INVALID_SOCKET;
    }
    if (proto && proto != (type == SOCK_STREAM ? 6 : 17)) {
        seterr(WSAEPROTONOSUPPORT);
        return INVALID_SOCKET;
    }
    for (i = 0; i < NWS && ws[i].h; i++)
        ;
    if (i == NWS) {
        seterr(WSAEMFILE);
        return INVALID_SOCKET;
    }
    wx.so.family = AF_INET;
    wx.so.type = type;
    wx.so.proto = 0;
    r = net(NET_SOCKET, WOFF(so), sizeof(wx.so));
    if (NK_FAILED(r) || !r) {
        seterr(NK_FAILED(r) ? maperr(r) : WSAENOBUFS);
        return INVALID_SOCKET;
    }
    fmemset((void FAR *)&ws[i], 0, sizeof(ws[0]));
    ws[i].h = r;
    ws[i].task = (short)own_task();
    if (type == SOCK_DGRAM)
        ws[i].fl = WF_UDP;
    wx.io.h = r;
    wx.io.len = SO_NONBLOCK;
    wx.io.flags = 1;
    net(NET_SETOPT, WOFF(io), sizeof(wx.io));
    return r;
}

short API closesocket(WORD s)
{
    struct wsock FAR *w = sk_of(s);
    if (!w)
        return SOCKET_ERROR;
    DosClose(w->h);
    w->h = 0;
    return 0;
}

short API ws_bind(WORD s, const BYTE FAR *a, short len)
{
    struct wsock FAR *w = sk_of(s);
    WORD r;
    if (!w)
        return SOCKET_ERROR;
    if (!a || len < 16 || *(const WORD FAR *)a != AF_INET) {
        seterr(!a || len < 16 ? WSAEFAULT : WSAEAFNOSUPPORT);
        return SOCKET_ERROR;
    }
    sa_in(a, len);
    wx.io.h = s;
    r = net(NET_BIND, WOFF(io), sizeof(wx.io));
    if (NK_FAILED(r)) {
        seterr(r == NK_E_INUSE ? WSAEADDRINUSE : WSAEINVAL);
        return SOCKET_ERROR;
    }
    w->fl |= WF_BOUND;
    w->any = !*(const DWORD FAR *)(a + 4);
    return 0;
}

short API ws_listen(WORD s, short n)
{
    struct wsock FAR *w = sk_of(s);
    WORD r;
    if (!w)
        return SOCKET_ERROR;
    if (w->fl & WF_UDP) {
        seterr(WSAEOPNOTSUPP);
        return SOCKET_ERROR;
    }
    if (!(w->fl & WF_BOUND)) {
        seterr(WSAEINVAL);
        return SOCKET_ERROR;
    }
    wx.io.h = s;
    wx.io.len = n < 1 ? 1 : n > 5 ? 5 : n;
    r = net(NET_LISTEN, WOFF(io), sizeof(wx.io));
    if (NK_FAILED(r)) {
        seterr(maperr(r));
        return SOCKET_ERROR;
    }
    w->fl |= WF_LISTEN;
    return 0;
}

WORD API ws_accept(WORD s, BYTE FAR *a, short FAR *len)
{
    struct wsock FAR *w = sk_of(s);
    WORD r, e;
    short i;
    if (!w)
        return INVALID_SOCKET;
    if (!(w->fl & WF_LISTEN)) {
        seterr(WSAEINVAL);
        return INVALID_SOCKET;
    }
    for (i = 0; i < NWS && ws[i].h; i++)
        ;
    if (i == NWS) {
        seterr(WSAEMFILE);
        return INVALID_SOCKET;
    }
    for (;;) {
        wx.io.h = s;
        wx.io.timeout = 0;
        r = net(NET_ACCEPT, WOFF(io), sizeof(wx.io));
        if (r != NK_E_AGAIN)
            break;
        w->last &= ~SEL_READ;                   /* FD_ACCEPT neu melden */
        if (w->fl & WF_NB) {
            seterr(WSAEWOULDBLOCK);
            return INVALID_SOCKET;
        }
        if ((e = wait_for(s, SEL_READ)) != 0) {
            seterr(e);
            return INVALID_SOCKET;
        }
    }
    if (NK_FAILED(r) || !r) {
        seterr(maperr(r));
        return INVALID_SOCKET;
    }
    w->last &= ~SEL_READ;
    sa_out(a, len);
    fmemset((void FAR *)&ws[i], 0, sizeof(ws[0]));
    ws[i].h = r;
    ws[i].task = (short)own_task();
    ws[i].ahwnd = w->ahwnd;                     /* erbt WSAAsyncSelect  */
    ws[i].amsg = w->amsg;
    ws[i].aev = w->aev;
    ws[i].fl = w->fl & WF_NB;                   /* ebenso; FD_WRITE folgt */
    wx.io.h = r;
    wx.io.len = SO_NONBLOCK;
    wx.io.flags = 1;
    net(NET_SETOPT, WOFF(io), sizeof(wx.io));
    return r;
}

short API ws_connect(WORD s, const BYTE FAR *a, short len)
{
    struct wsock FAR *w = sk_of(s);
    WORD r, e;
    if (!w)
        return SOCKET_ERROR;
    if (!a || len < 16) {
        seterr(WSAEFAULT);
        return SOCKET_ERROR;
    }
    if (*(const WORD FAR *)a != AF_INET) {
        seterr(WSAEAFNOSUPPORT);
        return SOCKET_ERROR;
    }
    if (w->fl & WF_CONN) {                      /* laeuft noch? Mit FD_CONNECT
                                                   meldet es ws_one       */
        BYTE q = (w->aev & FD_CONNECT) ? 0 : ready(s, SEL_WRITE);
        if (q)
            w->fl &= ~WF_CONN;
        seterr(q & SEL_ERR ? WSAECONNREFUSED : q ? WSAEISCONN : WSAEALREADY);
        return SOCKET_ERROR;
    }
    sa_in(a, len);
    wx.io.h = s;
    wx.io.timeout = 0;
    r = net(NET_CONNECT, WOFF(io), sizeof(wx.io));
    if (r == NK_E_AGAIN) {
        w->fl |= WF_CONN;
        w->last &= ~SEL_WRITE;
        if (w->fl & WF_NB) {
            seterr(WSAEWOULDBLOCK);
            return SOCKET_ERROR;
        }
        if ((e = wait_for(s, SEL_WRITE)) != 0) {
            seterr(e);
            return SOCKET_ERROR;
        }
        w->fl &= ~WF_CONN;
        if (ready(s, 0) & SEL_ERR) {
            seterr(WSAECONNREFUSED);
            return SOCKET_ERROR;
        }
        return 0;
    }
    if (NK_FAILED(r)) {
        seterr(r == NK_E_RESET ? WSAECONNREFUSED : r == NK_E_INUSE ?
               WSAEISCONN : maperr(r));
        return SOCKET_ERROR;
    }
    return 0;
}

static void ws_one(struct wsock FAR *w);
/* senden/empfangen in Stuecken ueber wx.buf */
static short xfer(WORD s, BYTE FAR *b, short n, short fl, const BYTE FAR *to,
                  BYTE FAR *from, short FAR *flen, BYTE send)
{
    struct wsock FAR *w = sk_of(s);
    WORD r, e, k, done = 0;
    if (!w)
        return SOCKET_ERROR;
    if (n < 0 || (n && !b)) {
        seterr(WSAEFAULT);
        return SOCKET_ERROR;
    }
    if (!send && (w->fl & WF_RDSHUT)) {
        seterr(WSAESHUTDOWN);
        return SOCKET_ERROR;
    }
    if (send && (w->fl & WF_UDP) && (WORD)n > WBUF) {
        seterr(WSAEMSGSIZE);
        return SOCKET_ERROR;
    }
    for (;;) {
        k = (WORD)n - done;
        if (k > WBUF)
            k = WBUF;
        if (send)
            fmemcpy((void FAR *)wx.buf, b + done, k);
        if (to)
            sa_in(to, 16);
        wx.io.h = s;
        wx.io.buf = WOFF(buf);
        wx.io.len = k;
        wx.io.flags = fl & 2 ? MSG_PEEK : 0;
        wx.io.timeout = 0;
        r = net(send ? (to ? NET_SENDTO : NET_SEND) : (from ? NET_RECVFROM : NET_RECV),
                WOFF(io), sizeof(wx.io));
        if (r == NK_E_AGAIN) {
            if (send)
                w->fl &= ~WF_WRSENT, w->last &= ~SEL_WRITE;
            else
                w->last &= ~SEL_READ;           /* FD_READ neu melden   */
            if (done)
                return (short)done;
            if (w->fl & WF_NB) {
                seterr(WSAEWOULDBLOCK);
                return SOCKET_ERROR;
            }
            if ((e = wait_for(s, send ? SEL_WRITE : SEL_READ)) != 0) {
                seterr(e);
                return SOCKET_ERROR;
            }
            continue;
        }
        if (NK_FAILED(r)) {
            if (done)
                return (short)done;
            seterr(!(w->fl & WF_UDP) && r != NK_E_RESET && !has_peer(s) ? WSAENOTCONN : maperr(r));
            return SOCKET_ERROR;
        }
        if (!send) {
            w->last &= ~SEL_READ;
            fmemcpy(b, (void FAR *)wx.buf, r);
            if (from)
                sa_out(from, flen);
            /* liegt noch mehr da, folgt FD_READ sofort (Windows): wer je
               Nachricht ein Stueck liest, kaeme sonst nie nach (Monopoly) */
            if (w->aev & FD_READ)
                ws_one(w);
            return (short)r;                    /* Empfang: was da ist  */
        }
        done += r;
        if (done >= (WORD)n || (w->fl & WF_UDP))
            return (short)done;
    }
}

short API ws_send(WORD s, LPCSTR b, short n, short f)
{ return xfer(s, (BYTE FAR *)b, n, f, 0, 0, 0, 1); }
short API ws_sendto(WORD s, LPCSTR b, short n, short f, const BYTE FAR *to, short tl)
{
    if (to && tl < 16) {
        seterr(WSAEFAULT);
        return SOCKET_ERROR;
    }
    return xfer(s, (BYTE FAR *)b, n, f, to, 0, 0, 1);
}
short API ws_recv(WORD s, LPSTR b, short n, short f)
{ return xfer(s, (BYTE FAR *)b, n, f, 0, 0, 0, 0); }
short API ws_recvfrom(WORD s, LPSTR b, short n, short f, BYTE FAR *from, short FAR *fl)
{ return xfer(s, (BYTE FAR *)b, n, f, 0, from, fl, 0); }

short API ws_shutdown(WORD s, short how)
{
    struct wsock FAR *w = sk_of(s);
    if (!w)
        return SOCKET_ERROR;
    if (how < 0 || how > 2) {
        seterr(WSAEINVAL);
        return SOCKET_ERROR;
    }
    if (how != 1)
        w->fl |= WF_RDSHUT;
    if (how != 0) {
        wx.io.h = s;
        wx.io.len = 1;
        net(NET_SHUTDOWN, WOFF(io), sizeof(wx.io));
    }
    return 0;
}

static short getname(WORD s, BYTE FAR *a, short FAR *len, WORD fn)
{
    struct wsock FAR *w = sk_of(s);
    WORD r;
    if (!w)
        return SOCKET_ERROR;
    if (!a || !len) {
        seterr(WSAEFAULT);
        return SOCKET_ERROR;
    }
    wx.io.h = s;
    r = net(fn, WOFF(io), sizeof(wx.io));
    if (NK_FAILED(r)) {
        seterr(fn == NET_GETPEER ? WSAENOTCONN : WSAEINVAL);
        return SOCKET_ERROR;
    }
    sa_out(a, len);
    if (fn == NET_GETNAME && w->any && !has_peer(s))
        *(DWORD FAR *)(a + 4) = 0;              /* der Kernel nennt die Karte */
    return 0;
}
short API getpeername(WORD s, BYTE FAR *a, short FAR *l) { return getname(s, a, l, NET_GETPEER); }
short API getsockname(WORD s, BYTE FAR *a, short FAR *l) { return getname(s, a, l, NET_GETNAME); }

short API ioctlsocket(WORD s, long cmd, DWORD FAR *arg)
{
    struct wsock FAR *w = sk_of(s);
    if (!w)
        return SOCKET_ERROR;
    if (!arg) {
        seterr(WSAEFAULT);
        return SOCKET_ERROR;
    }
    if (cmd == FIONBIO) {
        if (*arg)
            w->fl |= WF_NB;
        else if (w->ahwnd && w->aev) {          /* wie Windows: mit Async nicht */
            seterr(WSAEINVAL);
            return SOCKET_ERROR;
        } else
            w->fl &= ~WF_NB;
        return 0;
    }
    if (cmd == FIONREAD) {
        WORD r;                                 /* nachsehen ohne zu nehmen */
        wx.io.h = s;
        wx.io.buf = WOFF(buf);
        wx.io.len = WBUF;
        wx.io.flags = MSG_PEEK;
        wx.io.timeout = 0;
        r = net(NET_RECV, WOFF(io), sizeof(wx.io));
        *arg = NK_FAILED(r) ? 0 : r;
        return 0;
    }
    if (cmd == SIOCATMARK) {
        *arg = 1;                               /* keine dringenden Daten */
        return 0;
    }
    seterr(WSAEINVAL);
    return SOCKET_ERROR;
}

short API getsockopt(WORD s, short lvl, short opt, LPSTR v, short FAR *len)
{
    struct wsock FAR *w = sk_of(s);
    WORD val = 0;
    if (!w)
        return SOCKET_ERROR;
    if (!v || !len || *len < 2) {
        seterr(WSAEFAULT);
        return SOCKET_ERROR;
    }
    if (lvl == (short)SOL_SOCKET) {
        switch ((WORD)opt) {
        case SO_ACCEPTCONN: val = (w->fl & WF_LISTEN) != 0; break;
        case SO_TYPE:       val = (w->fl & WF_UDP) ? SOCK_DGRAM : SOCK_STREAM; break;
        case SO_SNDBUF:
        case SO_RCVBUF:     val = 4096; break;
        case SO_ERROR:
            if (ready(s, 0) & SEL_ERR)
                val = (w->fl & WF_CONN) ? WSAECONNREFUSED : WSAECONNRESET;
            break;
        case SO_LINGER:
            if (*len >= 4) {
                *(DWORD FAR *)v = 0;
                *len = 4;
                return 0;
            }
            break;
        case SO_BROADCAST_W: case SO_REUSEADDR: case SO_KEEPALIVE:
        case SO_DEBUG: case SO_DONTROUTE: case SO_OOBINLINE:
            break;
        default:
            seterr(WSAENOPROTOOPT);
            return SOCKET_ERROR;
        }
    } else if (lvl != IPPROTO_TCP || opt != TCP_NODELAY) {
        seterr(WSAENOPROTOOPT);
        return SOCKET_ERROR;
    }
    if (*len >= 4)
        *(DWORD FAR *)v = val, *len = 4;
    else
        *(WORD FAR *)v = val, *len = 2;
    return 0;
}

short API setsockopt(WORD s, short lvl, short opt, LPCSTR v, short len)
{
    struct wsock FAR *w = sk_of(s);
    if (!w)
        return SOCKET_ERROR;
    if (lvl == (short)SOL_SOCKET && (WORD)opt == SO_BROADCAST_W) {
        wx.io.h = s;
        wx.io.len = SO_BROADCAST;
        wx.io.flags = v && len > 0 && *v;
        net(NET_SETOPT, WOFF(io), sizeof(wx.io));
        return 0;
    }
    if (lvl == (short)SOL_SOCKET || (lvl == IPPROTO_TCP && opt == TCP_NODELAY))
        return 0;                               /* angenommen, ohne Wirkung */
    seterr(WSAENOPROTOOPT);
    return SOCKET_ERROR;
}

/* ---- select ---- */
struct fdset { WORD n; WORD s[64]; };
struct timeval { long sec, usec; };

static BYTE fd_has(struct fdset FAR *f, WORD s)
{
    WORD i;
    if (f)
        for (i = 0; i < f->n && i < 64; i++)
            if (f->s[i] == s)
                return 1;
    return 0;
}

short API __WSAFDIsSet(WORD s, struct fdset FAR *f) { return fd_has(f, s); }

short API ws_select(short nfds, struct fdset FAR *rd, struct fdset FAR *wr,
                    struct fdset FAR *ex, const struct timeval FAR *tv)
{
    static struct fdset or, ow, oe;             /* Ergebnis             */
    struct wtk FAR *k = WK;
    DWORD t0 = GetTickCount(), lim = 0xFFFFFFFFUL;
    WORD i, cnt;
    (void)nfds;
    if (!WP->up) {
        seterr(WSANOTINITIALISED);
        return SOCKET_ERROR;
    }
    if (k->blk) {                               /* aus dem Blockier-Haken */
        seterr(WSAEINPROGRESS);
        return SOCKET_ERROR;
    }
    if (tv)
        lim = (DWORD)tv->sec * 1000UL + (DWORD)tv->usec / 1000UL;
    for (i = 0; i < 3; i++) {                   /* alle Sockets gueltig? */
        struct fdset FAR *f = i == 0 ? rd : i == 1 ? wr : ex;
        WORD j;
        if (f)
            for (j = 0; j < f->n && j < 64; j++)
                if (!find(f->s[j])) {
                    seterr(WSAENOTSOCK);
                    return SOCKET_ERROR;
                }
    }
    k->blk = 1;
    k->cancel = 0;
    for (;;) {
        or.n = ow.n = oe.n = 0;
        for (i = 0; i < 3; i++) {
            struct fdset FAR *f = i == 0 ? rd : i == 1 ? wr : ex;
            WORD j;
            BYTE want = i == 0 ? SEL_READ : i == 1 ? SEL_WRITE : 0, r;
            if (!f)
                continue;
            for (j = 0; j < f->n && j < 64; j++) {
                r = ready(f->s[j], want);
                if (i == 0 && (r & (SEL_READ | SEL_ERR)))
                    or.s[or.n++] = f->s[j];
                else if (i == 1 && (r & SEL_WRITE))
                    ow.s[ow.n++] = f->s[j];
                else if (i == 2 && (r & SEL_ERR)) {
                    struct wsock FAR *w = find(f->s[j]);
                    if (w && (w->fl & WF_CONN))     /* connect gescheitert */
                        oe.s[oe.n++] = f->s[j];
                }
            }
        }
        cnt = or.n + ow.n + oe.n;
        if (cnt || cur_task < 0 || k->cancel ||
            GetTickCount() - t0 >= lim)
            break;
        run_hook(k, 1);
        Yield();
    }
    k->blk = 0;
    if (k->cancel && !cnt) {
        seterr(WSAEINTR);
        return SOCKET_ERROR;
    }
    if (rd) fmemcpy(rd, (void FAR *)&or, 2 + 2 * or.n);
    if (wr) fmemcpy(wr, (void FAR *)&ow, 2 + 2 * ow.n);
    if (ex) fmemcpy(ex, (void FAR *)&oe, 2 + 2 * oe.n);
    return (short)cnt;
}

/* ---- Namen ---- */
short API gethostname(LPSTR s, short n);
struct hostent {
    LPSTR name;
    LPSTR FAR *aliases;
    short type, len;
    LPSTR FAR *addrs;
};
static struct hostdata {
    struct hostent h;
    LPSTR alias0;
    LPSTR al[5];
    BYTE  ad[4][4];
    char  nm[128];
} hd;

static struct hostent FAR *mkhost(LPCSTR name, WORD n)
{
    WORD i;
    fstrncpy(hd.nm, name, sizeof(hd.nm));
    hd.h.name = hd.nm;
    hd.alias0 = 0;
    hd.h.aliases = (LPSTR FAR *)&hd.alias0;
    hd.h.type = AF_INET;
    hd.h.len = 4;
    for (i = 0; i < n; i++)
        hd.al[i] = (LPSTR)hd.ad[i];
    hd.al[n] = 0;
    hd.h.addrs = hd.al;
    return (struct hostent FAR *)&hd.h;
}

/* Eigener Name: Adressen der Karten. Programme fragen so nach der eigenen
   Adresse (gethostname + gethostbyname), der DNS kennt sie oft nicht */
static WORD own_addr(LPCSTR name)
{
    WORD i, k, n = 0;
    char me[64];
    if (gethostname(me, sizeof(me)) || fstricmp(name, me))
        return 0;
    for (i = 0; i < 4 && n < 4; i++) {
        wx.nif.ifc = i;
        if (NK_FAILED(net(NET_IFINFO, WOFF(nif), sizeof(wx.nif))))
            break;
        for (k = 0; k < wx.nif.naddr && k < NET_MAXADDR && n < 4; k++) {
            const BYTE FAR *a = wx.nif.addr[k].a;
            if (!a[9] && a[10] == 0xFF && a[11] == 0xFF)
                fmemcpy((void FAR *)hd.ad[n++], a + 12, 4);
        }
    }
    return n;
}

/* naechstes Wort in wx.ln ab *i -> Anfang oder 0; endet mit 0 */
static LPSTR hosts_word(WORD FAR *i)
{
    WORD k = *i, a;
    while (wx.ln[k] == ' ' || wx.ln[k] == '\t')
        k++;
    a = k;
    while (wx.ln[k] && wx.ln[k] != ' ' && wx.ln[k] != '\t')
        k++;
    if (wx.ln[k])
        wx.ln[k++] = 0;
    *i = k;
    return k > a && wx.ln[a] ? (LPSTR)wx.ln + a : 0;
}

/* Eine Zeile "Adresse Name [Name ...]": Adresse nach hd.ad[n]. name: 1,
   wenn sie den Namen nennt; name 0: 1, wenn sie die Adresse in hd.ad[0]
   nennt, der erste Name steht dann in out */
static WORD hosts_line(LPCSTR name, WORD n, LPSTR out)
{
    WORD i = 0;
    LPSTR w = hosts_word(&i);
    DWORD a;
    if (!w || (a = inet_addr(w)) == 0xFFFFFFFFUL)       /* leer, IPv6    */
        return 0;
    if (!name) {
        if (a != *(DWORD FAR *)hd.ad[0] || (w = hosts_word(&i)) == 0)
            return 0;
        fstrncpy(out, w, 64);
        return 1;
    }
    while ((w = hosts_word(&i)) != 0)
        if (!fstricmp(w, name)) {
            fmemcpy((void FAR *)hd.ad[n], (void FAR *)&a, 4);
            return 1;
        }
    return 0;
}

/* HOSTS wie bei den Netzbefehlen (apps/net.h): %ETC%\HOSTS, sonst
   X:\DOS\SYSTEM\HOSTS (X = Laufwerk von COMSPEC) -> Zahl der Treffer */
static WORD hosts(LPCSTR name, LPSTR out)
{
    WORD h, r, i, k = 0, n = 0;
    BYTE skip = 0;
    fmemcpy((void FAR *)wx.name, (const void FAR *)"ETC", 4);
    r = fapi_sel(FAPI_GETENV, WSEL, WOFF(name), WOFF(ln), 128);
    if (NK_FAILED(r) || !wx.ln[0]) {
        fmemcpy((void FAR *)wx.name, (const void FAR *)"COMSPEC", 8);
        r = fapi_sel(FAPI_GETENV, WSEL, WOFF(name), WOFF(ln), 128);
        if (NK_FAILED(r) || wx.ln[1] != ':')
            return 0;
        fmemcpy((void FAR *)(wx.ln + 2), (const void FAR *)"\\DOS\\SYSTEM", 12);
    }
    k = fstrlen(wx.ln);
    if (wx.ln[k - 1] != '\\')
        wx.ln[k++] = '\\';
    fmemcpy((void FAR *)(wx.ln + k), (const void FAR *)"HOSTS", 6);
    h = fapi_sel(NK_OPEN, WSEL, WOFF(ln), 0, 0);
    if (NK_FAILED(h))
        return 0;
    k = 0;
    do {
        r = fapi_sel(NK_READ, WSEL, h, WOFF(buf), WBUF);
        if (NK_FAILED(r) || !r) {
            r = 0;
            wx.buf[0] = '\n';           /* letzte Zeile ohne Zeilenende */
        }
        for (i = 0; i < (r ? r : 1) && n < (name ? 4 : 1); i++) {
            char c = wx.buf[i];
            if (c == '\r' || c == '\n') {
                wx.ln[k] = 0;
                n += hosts_line(name, n, out);
                k = skip = 0;
            } else if (c == '#')
                skip = 1;
            else if (!skip && k < sizeof(wx.ln) - 1)
                wx.ln[k++] = c;
        }
    } while (r && n < (name ? 4 : 1));
    fapi_sel(NK_CLOSE, WSEL, h, 0, 0);
    return n;
}

/* Namen aufloesen -> Zahl der IPv4-Adressen in hd.ad: eigener Name, HOSTS,
   localhost, DNS */
static WORD resolve(LPCSTR name)
{
    WORD r, i, n = 0;
    DWORD a = inet_addr(name);
    if (a != 0xFFFFFFFFUL) {
        fmemcpy((void FAR *)hd.ad[0], (void FAR *)&a, 4);
        return 1;
    }
    if ((n = own_addr(name)) != 0 || (n = hosts(name, 0)) != 0)
        return n;
    if (!fstricmp(name, "localhost")) {
        *(DWORD FAR *)hd.ad[0] = 0x0100007FUL;
        return 1;
    }
    fstrncpy(wx.rs.name, name, sizeof(wx.rs.name));
    wx.rs.family = AF_INET;
    wx.rs.count = 0;
    r = net(NET_RESOLVE, WOFF(rs), sizeof(wx.rs));
    if (NK_FAILED(r))
        return 0;
    for (i = 0; i < wx.rs.count && i < 4; i++) {
        const BYTE FAR *p = wx.rs.addr[i];
        if (p[10] == 0xFF && p[11] == 0xFF)     /* ::ffff:a.b.c.d       */
            p += 12;
        fmemcpy((void FAR *)hd.ad[n++], p, 4);
    }
    return n;
}

struct hostent FAR * API gethostbyname(LPCSTR name)
{
    WORD n;
    if (!WP->up) {
        seterr(WSANOTINITIALISED);
        return 0;
    }
    if (!name || !*name) {
        seterr(WSAEFAULT);
        return 0;
    }
    if ((n = resolve(name)) == 0) {
        seterr(WSAHOST_NOT_FOUND);
        return 0;
    }
    return mkhost(name, n);
}

struct hostent FAR * API gethostbyaddr(LPCSTR a, short len, short type)
{
    char nm[64];
    if (!WP->up) {
        seterr(WSANOTINITIALISED);
        return 0;
    }
    if (!a || len < 4 || type != AF_INET) {
        seterr(WSAEFAULT);
        return 0;
    }
    /* HOSTS und localhost; das DNS fragt der Stapel nicht rueckwaerts,
       sonst ist der Name die Zahlenadresse */
    fmemcpy((void FAR *)hd.ad[0], a, 4);
    if (hosts(0, nm))
        return mkhost(nm, 1);
    if (*(DWORD FAR *)hd.ad[0] == 0x0100007FUL)
        return mkhost("localhost", 1);
    return mkhost(inet_ntoa(*(const DWORD FAR *)a), 1);
}

short API gethostname(LPSTR s, short n)
{
    WORD r;
    if (!s || n < 1) {
        seterr(WSAEFAULT);
        return SOCKET_ERROR;
    }
    fmemcpy((void FAR *)wx.name, (const void FAR *)"COMPUTERNAME", 13);
    r = fapi_sel(FAPI_GETENV, WSEL, WOFF(name), WOFF(buf), 64);
    if (NK_FAILED(r) || !wx.buf[0])
        fmemcpy((void FAR *)wx.buf, (const void FAR *)"atdos", 6);
    if (fstrlen(wx.buf) >= (WORD)n) {
        seterr(WSAEFAULT);
        return SOCKET_ERROR;
    }
    fstrncpy(s, wx.buf, n);
    return 0;
}

struct servent { LPSTR name; LPSTR FAR *aliases; short port; LPSTR proto; };
struct protoent { LPSTR name; LPSTR FAR *aliases; short proto; };
static const struct { char n[8]; WORD p; BYTE udp; } svc[] = {
    { "echo", 7, 2 }, { "discard", 9, 2 }, { "daytime", 13, 2 },
    { "ftp-data", 20, 0 }, { "ftp", 21, 0 }, { "ssh", 22, 0 },
    { "telnet", 23, 0 }, { "smtp", 25, 0 }, { "time", 37, 2 },
    { "whois", 43, 0 }, { "domain", 53, 2 }, { "bootps", 67, 1 },
    { "bootpc", 68, 1 }, { "tftp", 69, 1 }, { "gopher", 70, 0 },
    { "finger", 79, 0 }, { "http", 80, 0 }, { "www", 80, 0 },
    { "pop3", 110, 0 }, { "sunrpc", 111, 2 }, { "nntp", 119, 0 },
    { "ntp", 123, 1 }, { "netbios", 139, 0 }, { "imap", 143, 0 },
    { "snmp", 161, 1 }, { "irc", 194, 0 }, { "ldap", 389, 0 },
    { "https", 443, 0 }, { "printer", 515, 0 }, { "", 0, 0 }
};
static struct { struct servent s; LPSTR al0; char nm[12], pr[4]; } sv;
static struct { struct protoent p; LPSTR al0; char nm[8]; } pv;

static struct servent FAR *mksvc(short i, BYTE udp)
{
    fstrncpy(sv.nm, (LPCSTR)svc[i].n, sizeof(sv.nm));
    fmemcpy((void FAR *)sv.pr, (const void FAR *)(udp ? "udp" : "tcp"), 4);
    sv.s.name = sv.nm;
    sv.al0 = 0;
    sv.s.aliases = (LPSTR FAR *)&sv.al0;
    sv.s.port = (short)ws_htons(svc[i].p);
    sv.s.proto = sv.pr;
    return (struct servent FAR *)&sv.s;
}
static BYTE want_udp(LPCSTR p) { return p && (p[0] | 32) == 'u'; }
static BYTE svc_ok(short i, LPCSTR p)
{
    if (!p)
        return 1;
    return want_udp(p) ? svc[i].udp != 0 : svc[i].udp != 1;
}

struct servent FAR * API getservbyname(LPCSTR n, LPCSTR p)
{
    short i;
    if (n)
        for (i = 0; svc[i].p; i++)
            if (!fstricmp((LPCSTR)svc[i].n, n) && svc_ok(i, p))
                return mksvc(i, (BYTE)(p ? want_udp(p) : svc[i].udp == 1));
    seterr(WSANO_DATA);
    return 0;
}
struct servent FAR * API getservbyport(short port, LPCSTR p)
{
    short i;
    WORD h = ws_htons((WORD)port);
    for (i = 0; svc[i].p; i++)
        if (svc[i].p == h && svc_ok(i, p))
            return mksvc(i, (BYTE)(p ? want_udp(p) : svc[i].udp == 1));
    seterr(WSANO_DATA);
    return 0;
}

static const struct { char n[6]; BYTE p; } prt[] = {
    { "ip", 0 }, { "icmp", 1 }, { "tcp", 6 }, { "udp", 17 }, { "", 255 }
};
static struct protoent FAR *mkproto(short i)
{
    fstrncpy(pv.nm, (LPCSTR)prt[i].n, sizeof(pv.nm));
    pv.p.name = pv.nm;
    pv.al0 = 0;
    pv.p.aliases = (LPSTR FAR *)&pv.al0;
    pv.p.proto = prt[i].p;
    return (struct protoent FAR *)&pv.p;
}
struct protoent FAR * API getprotobyname(LPCSTR n)
{
    short i;
    if (n)
        for (i = 0; prt[i].p != 255; i++)
            if (!fstricmp((LPCSTR)prt[i].n, n))
                return mkproto(i);
    seterr(WSANO_DATA);
    return 0;
}
struct protoent FAR * API getprotobynumber(short p)
{
    short i;
    for (i = 0; prt[i].p != 255; i++)
        if (prt[i].p == p)
            return mkproto(i);
    seterr(WSANO_DATA);
    return 0;
}

/* ---- asynchron ---- */
/* Auftraege WSAAsyncGet*: werden gleich erledigt (der Kernel fragt DNS mit
   Frist), die Nachricht kommt aus der Hauptschleife - erst nachdem der
   Aufrufer die Kennung bekommen hat. */
#define NAS 8
static struct asq {
    BYTE  used;
    HWND  hwnd;
    WORD  msg, id;
    WORD  err, len;
} as[NAS];
static WORD as_id = 0x100;

static WORD async_put(HWND h, WORD m, LPSTR buf, short blen, const void FAR *src,
                      WORD slen, WORD err)
{
    short i;
    if (!WP->up) {
        seterr(WSANOTINITIALISED);
        return 0;
    }
    for (i = 0; i < NAS && as[i].used; i++)
        ;
    if (i == NAS) {
        seterr(WSAENOBUFS);
        return 0;
    }
    if (!err) {
        if (slen > (WORD)blen)
            err = WSAENOBUFS;
        else if (src)                           /* 0: steht schon in buf */
            fmemcpy(buf, src, slen);
    }
    as[i].used = 1;
    as[i].hwnd = h;
    as[i].msg = m;
    as[i].id = as_id++;
    if (as_id == 0)
        as_id = 0x100;
    as[i].err = err;
    as[i].len = slen;
    return as[i].id;
}

/* Antwort, deren Puffer WSOCK32.DLL schon gefuellt hat */
WORD ws_async(HWND h, WORD m, WORD len, WORD err)
{
    return async_put(h, m, 0, (short)0x7FFF, 0, len, err);
}

/* hostent mit Zeigern in den Puffer des Programms umbauen */
static WORD host_into(LPSTR buf, short blen, struct hostent FAR *h, WORD FAR *len)
{
    struct hostent FAR *d = (struct hostent FAR *)buf;
    LPSTR FAR *al;
    LPSTR p;
    WORD n, i, nl = fstrlen(h->name) + 1, need;
    for (n = 0; h->addrs[n]; n++)
        ;
    need = sizeof(*d) + 4 + 4 * (n + 1) + 4 * n + nl;
    *len = need;
    if (need > (WORD)blen)
        return WSAENOBUFS;
    d->type = h->type;
    d->len = h->len;
    al = (LPSTR FAR *)(buf + sizeof(*d));
    al[0] = 0;
    d->aliases = al;
    d->addrs = al + 1;
    p = (LPSTR)(al + 2 + n);
    for (i = 0; i < n; i++, p += 4) {
        fmemcpy(p, h->addrs[i], 4);
        d->addrs[i] = p;
    }
    d->addrs[n] = 0;
    fmemcpy(p, h->name, nl);
    d->name = p;
    return 0;
}

WORD API WSAAsyncGetHostByName(HWND h, WORD m, LPCSTR name, LPSTR buf, short bl)
{
    struct hostent FAR *e = gethostbyname(name);
    WORD len = 0, err;
    if (!e)
        return async_put(h, m, buf, bl, 0, 0, WSAHOST_NOT_FOUND);
    err = host_into(buf, bl, e, (WORD FAR *)&len);
    return async_put(h, m, buf, bl, 0, len, err);
}
WORD API WSAAsyncGetHostByAddr(HWND h, WORD m, LPCSTR a, short al, short t,
                               LPSTR buf, short bl)
{
    struct hostent FAR *e = gethostbyaddr(a, al, t);
    WORD len = 0, err;
    if (!e)
        return async_put(h, m, buf, bl, 0, 0, WSAHOST_NOT_FOUND);
    err = host_into(buf, bl, e, (WORD FAR *)&len);
    return async_put(h, m, buf, bl, 0, len, err);
}
WORD API WSAAsyncGetServByName(HWND h, WORD m, LPCSTR n, LPCSTR p, LPSTR buf, short bl)
{
    struct servent FAR *e = getservbyname(n, p);
    struct servent FAR *d = (struct servent FAR *)buf;
    WORD need = sizeof(*d) + 4 + 12 + 4;
    if (!e)
        return async_put(h, m, buf, bl, 0, 0, WSANO_DATA);
    if (need <= (WORD)bl) {
        LPSTR q = buf + sizeof(*d);
        *(DWORD FAR *)q = 0;
        d->aliases = (LPSTR FAR *)q;
        fmemcpy(q + 4, (void FAR *)sv.nm, 12);
        fmemcpy(q + 16, (void FAR *)sv.pr, 4);
        d->name = q + 4;
        d->proto = q + 16;
        d->port = e->port;
    }
    return async_put(h, m, buf, bl, 0, need, need > (WORD)bl ? WSAENOBUFS : 0);
}
WORD API WSAAsyncGetServByPort(HWND h, WORD m, short port, LPCSTR p, LPSTR buf, short bl)
{
    struct servent FAR *e = getservbyport(port, p);
    if (!e)
        return async_put(h, m, buf, bl, 0, 0, WSANO_DATA);
    return WSAAsyncGetServByName(h, m, sv.nm, sv.pr, buf, bl);
}
static WORD async_proto(HWND h, WORD m, struct protoent FAR *e, LPSTR buf, short bl)
{
    struct protoent FAR *d = (struct protoent FAR *)buf;
    WORD need = sizeof(*d) + 4 + 8;
    if (!e)
        return async_put(h, m, buf, bl, 0, 0, WSANO_DATA);
    if (need <= (WORD)bl) {
        LPSTR q = buf + sizeof(*d);
        *(DWORD FAR *)q = 0;
        d->aliases = (LPSTR FAR *)q;
        fmemcpy(q + 4, (void FAR *)pv.nm, 8);
        d->name = q + 4;
        d->proto = e->proto;
    }
    return async_put(h, m, buf, bl, 0, need, need > (WORD)bl ? WSAENOBUFS : 0);
}
WORD API WSAAsyncGetProtoByName(HWND h, WORD m, LPCSTR n, LPSTR buf, short bl)
{ return async_proto(h, m, getprotobyname(n), buf, bl); }
WORD API WSAAsyncGetProtoByNumber(HWND h, WORD m, short p, LPSTR buf, short bl)
{ return async_proto(h, m, getprotobynumber(p), buf, bl); }

short API WSACancelAsyncRequest(WORD id)
{
    short i;
    for (i = 0; i < NAS; i++)
        if (as[i].used && as[i].id == id) {
            as[i].used = 0;
            return 0;
        }
    seterr(WSAEINVAL);
    return SOCKET_ERROR;
}

short API WSAAsyncSelect(WORD s, HWND h, WORD m, long ev)
{
    struct wsock FAR *w = sk_of(s);
    if (!w)
        return SOCKET_ERROR;
    if (ev && !IsWindow(h)) {
        seterr(WSAEINVAL);
        return SOCKET_ERROR;
    }
    w->ahwnd = h;
    w->amsg = m;
    w->aev = (WORD)ev;
    w->fl &= ~(WF_CLOSED | WF_WRSENT);
    w->last = 0;
    if (ev)
        w->fl |= WF_NB;                         /* wie Windows: nicht blockierend */
    return 0;
}

#define WSAMAKESELECTREPLY(ev, err)  ((DWORD)(err) << 16 | (ev))

/* WSAAsyncSelect: was an diesem Socket neu ist, als Nachricht einreihen */
static void ws_one(struct wsock FAR *w)
{
    BYTE r, nw;
    WORD ev;
    if (!w->h || !w->aev || !w->ahwnd)
        return;
    if (!IsWindow(w->ahwnd)) {
        w->aev = 0;
        return;
    }
    r = ready(w->h, SEL_READ | SEL_WRITE);
    nw = (BYTE)(r & ~w->last);              /* neu bereit           */
    w->last = r;
    ev = 0;
    if (w->fl & WF_CONN) {                  /* connect fertig?      */
        if (r & SEL_ERR) {
            w->fl &= ~WF_CONN;
            if (w->aev & FD_CONNECT)
                PostMessage(w->ahwnd, w->amsg, w->h,
                            WSAMAKESELECTREPLY(FD_CONNECT, WSAECONNREFUSED));
            return;
        }
        if (r & SEL_WRITE) {
            w->fl &= ~WF_CONN;
            w->fl |= WF_WRSENT;
            ev |= FD_CONNECT | FD_WRITE;
        }
    } else if ((nw & SEL_WRITE) && !(w->fl & (WF_WRSENT | WF_LISTEN))) {
        w->fl |= WF_WRSENT;
        ev |= FD_WRITE;
    }
    if (nw & SEL_READ) {
        if (w->fl & WF_LISTEN)
            ev |= FD_ACCEPT;
        else {
            /* Daten oder Ende? Ende: RECV liefert 0 */
            WORD k;
            wx.io.h = w->h;
            wx.io.buf = WOFF(buf);
            wx.io.len = 1;
            wx.io.flags = MSG_PEEK;
            wx.io.timeout = 0;
            k = net(NET_RECV, WOFF(io), sizeof(wx.io));
            if ((k == 0 && !(w->fl & WF_UDP)) || (r & SEL_ERR)) {
                if (!(w->fl & WF_CLOSED)) {
                    w->fl |= WF_CLOSED;
                    ev |= FD_CLOSE;
                }
            } else
                ev |= FD_READ;
        }
    }
    for (ev &= w->aev; ev; ev &= ev - 1) {  /* je Ereignis eine Nachricht */
        WORD b = ev & (WORD)(~ev + 1);
        PostMessage(w->ahwnd, w->amsg, w->h,
                    WSAMAKESELECTREPLY(b, b == FD_CLOSE && (r & SEL_ERR) ?
                                       WSAECONNRESET : 0));
    }
}

/* Hauptschleife: Async-Antworten und WSAAsyncSelect melden */
void ws_poll(void)
{
    short i;
    for (i = 0; i < NAS; i++)
        if (as[i].used) {
            as[i].used = 0;
            PostMessage(as[i].hwnd, as[i].msg, as[i].id,
                        (DWORD)as[i].err << 16 | as[i].len);
        }
    for (i = 0; i < NWS; i++)
        ws_one((struct wsock FAR *)&ws[i]);
}

/* Erweiterung von Windows NT (WSARecvEx): wie recv */
short API WSARecvEx(WORD s, LPSTR b, short n, short FAR *fl)
{
    if (fl)
        *fl = 0;
    return xfer(s, (BYTE FAR *)b, n, 0, 0, 0, 0, 0);
}
