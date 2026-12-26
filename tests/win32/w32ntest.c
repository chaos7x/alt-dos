/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s (docs/WIN32S.md "Stand WSOCK32"): WSOCK32.DLL. Schreibt
 * W32NTEST.LOG ins aktuelle Verzeichnis; tests/win32/soll-n.txt ist dieselbe
 * Datei aus Wine 9.0 (vergleich.py). Zeilen mit # davor haengen vom System
 * ab.
 *
 *     W32NTEST [Adresse]       Gegenstelle, Vorgabe 10.0.2.2 (QEMU)
 *
 * Auf der Gegenstelle laeuft tests/win32/gegen.py (TCP 7701 bis 7703, UDP
 * 7701). Ohne sie enden die Verbindungen mit Fehlern.
 */
#include <windows.h>
#include <winsock.h>

static HANDLE lf;
static HWND win;
static HINSTANCE inst;
static struct sockaddr_in peer;

static void __cdecl val(const char *f, ...)
{
    char b[900];
    DWORD n;
    va_list a;
    va_start(a, f);
    wvsprintfA(b, f, a);
    va_end(a);
    lstrcatA(b, "\r\n");
    WriteFile(lf, b, lstrlenA(b), &n, 0);
}
#define E WSAGetLastError()
/* Ergebnis und Fehler; der Fehler gilt nur, wenn etwas schiefging */
static void erg(const char *n, int r)
{
    int e = E;
    char b[80];
    wsprintfA(b, "%s = %%d %%d", n);
    val(b, r, e);
}
static DWORD N(DWORD a) { return ntohl(a); }

static void zero(void *p, int n)
{
    char *q = p;
    while (n--)
        *q++ = 0;
}
static struct sockaddr *to(int port)
{
    peer.sin_port = htons((u_short)port);
    return (struct sockaddr *)&peer;
}

/* ---- ohne Netz -------------------------------------------------------------- */
static void grund(void)
{
    static const char *ad[] = { "1.2.3.4", "255.255.255.255", "10.1", "10.1.2", "0x7f.1", "010.0.0.1", "300.1.1.1",
                                "1.2.3.4.5", "", "abc", "1.2.3.", "0x1020304", "1.2.3.4 x", "1.2.3.4x", "1..2" };
    struct servent *s;
    struct protoent *p;
    struct hostent *h;
    struct sockaddr_in a;
    SOCKET k;
    fd_set f;
    int i, l, v;
    u_long u;
    WSADATA w;

    WSASetLastError(0);
    k = socket(AF_INET, SOCK_STREAM, 0);
    val("vorher.socket = %d %d", k == INVALID_SOCKET, E);
    erg("vorher.cleanup", WSACleanup());
    val("start.0 = %d", WSAStartup(0, &w));
    val("start.null = %d", WSAStartup(0x0101, 0));
    i = WSAStartup(0x0101, &w);
    val("start = %d %04X", i, w.wVersion);
    val("# %s, %s, %d Sockets, UDP %d, hoechste %04X", w.szDescription, w.szSystemStatus, w.iMaxSockets,
        w.iMaxUdpDg, w.wHighVersion);
    val("start.zwei = %d", WSAStartup(0x0101, &w));
    val("ende.zwei = %d", WSACleanup());
    WSASetLastError(1234);
    val("fehler = %d %d", E, GetLastError());

    val("htons = %04X %04X", htons(0x1234), ntohs(0x1234));
    val("htonl = %08X %08X", htonl(0x12345678), ntohl(0x12345678));
    for (i = 0; i < sizeof(ad) / sizeof(ad[0]); i++)
        val("inet_addr.%d = %08X", i, N(inet_addr(ad[i])));
    a.sin_addr.s_addr = htonl(0xC0A80A07);
    val("inet_ntoa = %s", inet_ntoa(a.sin_addr));
    a.sin_addr.s_addr = htonl(0x00FF6409);
    val("inet_ntoa.2 = %s", inet_ntoa(a.sin_addr));

    s = getservbyname("http", "tcp");
    val("serv.http = %s %d %s", s ? s->s_name : "-", s ? ntohs(s->s_port) : 0, s ? s->s_proto : "-");
    s = getservbyname("telnet", 0);
    val("serv.telnet = %s %d %s", s ? s->s_name : "-", s ? ntohs(s->s_port) : 0, s ? s->s_proto : "-");
    s = getservbyport(htons(21), "tcp");
    val("serv.21 = %s %d %s", s ? s->s_name : "-", s ? ntohs(s->s_port) : 0, s ? s->s_proto : "-");
    s = getservbyname("gibtsnicht", "tcp");
    val("serv.fehlt = %d %d", s != 0, E);
    p = getprotobyname("tcp");
    val("prot.tcp = %s %d", p ? p->p_name : "-", p ? p->p_proto : -1);
    p = getprotobynumber(17);
    val("prot.17 = %s %d", p ? p->p_name : "-", p ? p->p_proto : -1);
    p = getprotobyname("gibtsnicht");
    val("prot.fehlt = %d %d", p != 0, E);
    h = gethostbyname("10.1.2.3");
    val("host.zahl = %s %d %d %08X %d %d", h ? h->h_name : "-", h ? h->h_addrtype : 0, h ? h->h_length : 0,
        h ? N(*(DWORD *)h->h_addr) : 0, h ? h->h_addr_list[1] != 0 : 0, h ? h->h_aliases[0] != 0 : 0);

    k = socket(99, SOCK_STREAM, 0);
    val("socket.familie = %d %d", k == INVALID_SOCKET, E);
    k = socket(AF_INET, 99, 0);
    val("socket.art = %d %d", k == INVALID_SOCKET, E);
    erg("close.falsch", closesocket(0x7000));
    erg("send.falsch", send(0x7000, "x", 1, 0));

    k = socket(AF_INET, SOCK_STREAM, 0);
    val("socket = %d", k != INVALID_SOCKET);
    l = 4; v = 0;
    i = getsockopt(k, SOL_SOCKET, SO_TYPE, (char *)&v, &l);
    val("opt.type = %d %d %d", i, v, l);
    l = 4; v = 77;
    i = getsockopt(k, SOL_SOCKET, SO_ERROR, (char *)&v, &l);
    val("opt.error = %d %d %d", i, v, l);
    l = 4;
    erg("opt.falsch", getsockopt(k, SOL_SOCKET, 0x7777, (char *)&v, &l));
    v = 1;
    val("opt.keep = %d", setsockopt(k, SOL_SOCKET, SO_KEEPALIVE, (char *)&v, 4));
    val("opt.nodelay = %d", setsockopt(k, IPPROTO_TCP, TCP_NODELAY, (char *)&v, 4));
    erg("recv.lose", recv(k, (char *)&v, 4, 0));
    l = 16;
    erg("peer.lose", getpeername(k, (struct sockaddr *)&a, &l));
    erg("listen.lose", listen(k, 1));
    u = 1;
    val("fionbio = %d", ioctlsocket(k, FIONBIO, &u));
    val("ioctl.falsch = %d", ioctlsocket(k, 0x1234, &u));
    zero(&a, sizeof(a));
    a.sin_family = AF_INET;
    erg("bind.kurz", bind(k, (struct sockaddr *)&a, 8));
    a.sin_port = htons(7755);
    val("bind = %d", bind(k, (struct sockaddr *)&a, 16));
    l = 16;
    i = getsockname(k, (struct sockaddr *)&a, &l);
    val("name = %d %d %d %08X %d", i, a.sin_family, ntohs(a.sin_port), N(a.sin_addr.s_addr), l);
    val("listen = %d", listen(k, 2));
    l = 16;
    erg("accept.leer", accept(k, (struct sockaddr *)&a, &l) == INVALID_SOCKET);
    FD_ZERO(&f);
    FD_SET(k, &f);
    val("fdset = %d %d %d", f.fd_count, FD_ISSET(k, &f) != 0, FD_ISSET(k + 1, &f) != 0);
    {
        struct timeval t = { 0, 200000 };
        DWORD z = GetTickCount();
        i = select(0, &f, 0, 0, &t);
        z = GetTickCount() - z;
        val("select.frist = %d %d %d", i, f.fd_count, z >= 100 && z < 1500);
    }
    erg("select.leer", select(0, 0, 0, 0, 0));
    val("close = %d", closesocket(k));
    erg("close.zwei", closesocket(k));
    val("blockiert = %d", WSAIsBlocking());
}

/* ---- Verbindung ------------------------------------------------------------- */
static DWORD summe(DWORD x, const char *b, int n)
{
    while (n-- > 0)
        x = (x << 5) + x + (unsigned char)*b++;
    return x;
}
static int hooks;
static BOOL CALLBACK haken(void) { hooks++; return FALSE; }

static char gross[40000];
static void tcp(void)
{
    SOCKET k;
    struct sockaddr_in a;
    char b[600];
    int i, l, n, m;
    u_long u;
    DWORD x;
    fd_set r, w, e;
    struct timeval t = { 10, 0 };
    FARPROC alt;

    k = socket(PF_INET, SOCK_STREAM, IPPROTO_TCP);
    i = connect(k, to(7701), 16);
    val("tcp.connect = %d %d", i, i ? E : 0);
    l = 16;
    i = getpeername(k, (struct sockaddr *)&a, &l);
    val("tcp.peer = %d %d %d", i, ntohs(a.sin_port), a.sin_addr.s_addr == peer.sin_addr.s_addr);
    erg("tcp.nochmal", connect(k, to(7701), 16));
    val("tcp.send = %d", send(k, "Hallo Welt", 10, 0));
    for (n = 0; n < 10 && (i = recv(k, b + n, 10 - n, 0)) > 0; n += i)
        ;
    b[n] = 0;
    val("tcp.recv = %d %s", n, b);
    send(k, "abcdef", 6, 0);
    FD_ZERO(&r);
    FD_SET(k, &r);
    i = select(0, &r, 0, 0, &t);
    val("tcp.select = %d %d", i, FD_ISSET(k, &r) != 0);
    i = recv(k, b, 3, MSG_PEEK);
    val("tcp.peek = %d %c%c%c", i, b[0], b[1], b[2]);
    i = ioctlsocket(k, FIONREAD, &u);
    val("tcp.fionread = %d %d", i, u);
    i = recv(k, b, 600, 0);
    b[i < 0 ? 0 : i] = 0;
    val("tcp.rest = %d %s", i, b);
    u = 1;
    ioctlsocket(k, FIONBIO, &u);
    erg("tcp.wouldblock", recv(k, b, 10, 0));
    u = 0;
    ioctlsocket(k, FIONBIO, &u);
    alt = WSASetBlockingHook((FARPROC)haken);
    val("haken.alt = %d", alt != 0);
    send(k, "!warte", 6, 0);            /* antwortet erst nach 0,5 s      */
    for (n = 0; n < 6 && (i = recv(k, b + n, 6 - n, 0)) > 0; n += i)
        ;
    val("haken = %d", n);
    val("# Haken %d-mal gerufen", hooks);
    WSAUnhookBlockingHook();
    val("tcp.shutdown = %d", shutdown(k, 1));
    val("tcp.ende = %d", recv(k, b, 10, 0));
    val("tcp.close = %d", closesocket(k));

    /* 40.000 Byte hin und zurueck ueber die Pruefsumme der Gegenstelle */
    for (i = 0; i < sizeof(gross); i++)
        gross[i] = (char)(i * 7 + (i >> 8));
    k = socket(PF_INET, SOCK_STREAM, 0);
    connect(k, to(7702), 16);
    val("gross.send = %d", send(k, gross, sizeof(gross), 0));
    shutdown(k, 1);
    zero(b, sizeof(b));
    for (n = 0; (i = recv(k, b + n, 100 - n, 0)) > 0; n += i)
        ;
    val("gross.hin = %d", lstrcmpA(b, (wsprintfA(b + 200, "%u %08X", sizeof(gross), summe(0, gross, sizeof(gross))),
                                       b + 200)));
    closesocket(k);
    k = socket(PF_INET, SOCK_STREAM, 0);
    connect(k, to(7703), 16);
    for (n = 0, x = 0, m = 0; (i = recv(k, gross, 30000, 0)) > 0; n += i, m = i > m ? i : m)
        x = summe(x, gross, i);
    val("gross.her = %d %08X", n, x);
    val("# groesstes Stueck %d", m);
    closesocket(k);

    /* abgelehnt: gleich und ohne zu warten */
    k = socket(PF_INET, SOCK_STREAM, 0);
    i = connect(k, to(7799), 16);
    val("abgelehnt = %d %d", i, E);
    closesocket(k);
    k = socket(PF_INET, SOCK_STREAM, 0);
    u = 1;
    ioctlsocket(k, FIONBIO, &u);
    i = connect(k, to(7701), 16);
    val("nb.connect = %d %d", i, E);
    FD_ZERO(&w); FD_SET(k, &w);
    FD_ZERO(&e); FD_SET(k, &e);
    i = select(0, 0, &w, &e, &t);
    val("nb.fertig = %d %d %d", i, FD_ISSET(k, &w) != 0, FD_ISSET(k, &e) != 0);
    closesocket(k);
    k = socket(PF_INET, SOCK_STREAM, 0);
    ioctlsocket(k, FIONBIO, &u);
    connect(k, to(7799), 16);
    FD_ZERO(&w); FD_SET(k, &w);
    FD_ZERO(&e); FD_SET(k, &e);
    i = select(0, 0, &w, &e, &t);
    val("nb.abgelehnt = %d %d %d", i, FD_ISSET(k, &w) != 0, FD_ISSET(k, &e) != 0);
    closesocket(k);
}
static void udp(void)
{
    SOCKET k = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a;
    char b[100];
    int i, l;
    i = sendto(k, "Paket", 5, 0, to(7701), 16);
    val("udp.sendto = %d", i);
    l = 16;
    zero(b, sizeof(b));
    i = recvfrom(k, b, sizeof(b), 0, (struct sockaddr *)&a, &l);
    val("udp.recvfrom = %d %s %d %d %d", i, b, ntohs(a.sin_port), a.sin_addr.s_addr == peer.sin_addr.s_addr, l);
    val("udp.connect = %d", connect(k, to(7701), 16));
    val("udp.send = %d", send(k, "zwei", 4, 0));
    zero(b, sizeof(b));
    i = recv(k, b, sizeof(b), 0);
    val("udp.recv = %d %s", i, b);
    erg("udp.listen", listen(k, 1));
    closesocket(k);
}

/* ---- Nachrichten ------------------------------------------------------------ */
#define WM_S (WM_USER + 7)
#define WM_H (WM_USER + 8)
static SOCKET ak;
static int seen, err, id, ok, got;
static char ab[MAXGETHOSTSTRUCT];
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    char b[100];
    if (m == WM_S && w == (WPARAM)ak) {
        int ev = WSAGETSELECTEVENT(l);
        seen |= ev;
        if (WSAGETSELECTERROR(l))
            err = WSAGETSELECTERROR(l);
        if (ev == FD_READ)
            got += recv(ak, b, sizeof(b), 0);
        return 0;
    }
    if (m == WM_H) {
        ok = (int)w == id;
        err = WSAGETASYNCERROR(l);
        got = WSAGETASYNCBUFLEN(l);
        seen = 1;
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}
static void pump(int until, DWORD ms)
{
    DWORD t = GetTickCount();
    MSG m;
    while ((seen & until) != until && GetTickCount() - t < ms) {
        while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE))
            DispatchMessageA(&m);
        Sleep(10);
    }
}
static void async(void)
{
    struct hostent *h = (struct hostent *)ab;
    struct servent *s = (struct servent *)ab;
    int i;
    char b[8];
    seen = err = got = 0;
    ak = socket(PF_INET, SOCK_STREAM, 0);
    val("async.select = %d", WSAAsyncSelect(ak, win, WM_S, FD_CONNECT | FD_READ | FD_WRITE | FD_CLOSE));
    i = connect(ak, to(7701), 16);
    val("async.connect = %d %d", i, E);
    pump(FD_CONNECT | FD_WRITE, 10000);
    val("async.verbunden = %02X %d", seen, err);
    send(ak, "zurueck", 7, 0);
    pump(FD_READ, 10000);
    val("async.gelesen = %02X %d", seen, got);
    shutdown(ak, 1);
    pump(FD_CLOSE, 10000);
    val("async.zu = %02X %d", seen, err);
    val("async.recv = %d", recv(ak, b, 8, 0));
    closesocket(ak);
    seen = err = 0;
    ak = socket(PF_INET, SOCK_STREAM, 0);
    WSAAsyncSelect(ak, win, WM_S, FD_CONNECT);
    connect(ak, to(7799), 16);
    pump(FD_CONNECT, 10000);
    val("async.abgelehnt = %02X %d", seen, err);
    closesocket(ak);

    seen = 0;
    id = (int)WSAAsyncGetHostByName(win, WM_H, "10.9.8.7", ab, sizeof(ab));
    pump(1, 10000);
    val("asyname = %d %d %d %s %08X %d", id != 0, ok, err, seen && !err ? h->h_name : "-",
        seen && !err ? N(*(DWORD *)h->h_addr) : 0, (char *)h->h_name > ab && h->h_name < ab + sizeof(ab));
    seen = 0;
    id = (int)WSAAsyncGetHostByName(win, WM_H, "10.9.8.7", ab, 10);
    pump(1, 10000);
    val("asyname.klein = %d %d %d", ok, err, got > 10);
    seen = 0;
    id = (int)WSAAsyncGetServByName(win, WM_H, "ftp", "tcp", ab, sizeof(ab));
    pump(1, 10000);
    val("asyserv = %d %d %s %d", ok, err, seen && !err ? s->s_name : "-", seen && !err ? ntohs(s->s_port) : 0);
}
static void eigen(void)
{
    char b[100];
    struct hostent *h;
    int i = gethostname(b, sizeof(b));
    val("hostname = %d", i);
    h = gethostbyname(b);
    val("eigene.adresse = %d", h != 0);
    val("# %s %s", b, h ? inet_ntoa(*(struct in_addr *)h->h_addr) : "-");
    h = gethostbyname("");
    val("eigene.leer = %d", h != 0);
    erg("hostname.kurz", gethostname(b, 1));
}

/* ---- der eigene Rechner: localhost, 127.0.0.1, accept ------------------------ */
static void selbst(const char *n, u_long ziel, u_long gebunden)
{
    static char b[6000], c[6000];
    struct sockaddr_in a, p;
    SOCKET l, k, s;
    int i, g, e;
    char t[60];
    u_long an = 1;
#define V(x) (wsprintfA(t, "%s." x, n), t)
    zero(&a, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(7711);
    a.sin_addr.s_addr = gebunden;
    l = socket(AF_INET, SOCK_STREAM, 0);
    val(V("bind = %d"), bind(l, (struct sockaddr *)&a, 16));
    val(V("listen = %d"), listen(l, 2));
    seen = err = 0;
    ak = l;
    val(V("async = %d"), WSAAsyncSelect(l, win, WM_S, FD_ACCEPT));
    k = socket(AF_INET, SOCK_STREAM, 0);
    a.sin_addr.s_addr = ziel;
    WSASetLastError(0);
    erg(V("connect"), connect(k, (struct sockaddr *)&a, 16));
    pump(FD_ACCEPT, 5000);
    val(V("gemeldet = %02X %d"), seen, err);
    i = 16;
    s = accept(l, (struct sockaddr *)&p, &i);
    val(V("accept = %d %d"), s != INVALID_SOCKET, i);
    WSAAsyncSelect(s, win, 0, 0);
    ioctlsocket(s, FIONBIO, (an = 0, &an));
    val(V("absender = %d"), p.sin_addr.s_addr == ziel);
    i = 16;
    getsockname(k, (struct sockaddr *)&a, &i);
    val(V("name = %d %d"), a.sin_addr.s_addr == ziel, a.sin_port == p.sin_port);
    i = 16;
    getsockname(s, (struct sockaddr *)&a, &i);
    val(V("name.2 = %d %d"), a.sin_addr.s_addr == ziel, ntohs(a.sin_port));
    for (i = 0; i < sizeof(b); i++)
        b[i] = (char)(i * 7 + (i >> 8));
    for (i = e = 0; i < 20; i++) {              /* hin und zurueck         */
        if (send(k, b, sizeof(b), 0) != sizeof(b))
            e++;
        for (g = 0; g < sizeof(c); g += an) {
            int r = recv(s, c + g, sizeof(c) - g, 0);
            if (r <= 0)
                break;
            an = r;
        }
        while (g && c[g - 1] == b[g - 1])
            g--;
        e += g;
        send(s, b + i, 100, 0);
        if (recv(k, c, 100, 0) != 100 || c[99] != b[i + 99])
            e++;
    }
    val(V("daten = %d Fehler"), e);
    val(V("shutdown = %d"), shutdown(k, 1));
    val(V("ende = %d"), recv(s, c, 10, 0));
    closesocket(s);
    val(V("ende.2 = %d"), recv(k, c, 10, 0));
    closesocket(k);
    closesocket(l);
    a.sin_port = htons(7719);
    a.sin_addr.s_addr = ziel;
    k = socket(AF_INET, SOCK_STREAM, 0);
    erg(V("abgelehnt"), connect(k, (struct sockaddr *)&a, 16));
    closesocket(k);

    k = socket(AF_INET, SOCK_DGRAM, 0);
    s = socket(AF_INET, SOCK_DGRAM, 0);
    a.sin_port = htons(7712);
    a.sin_addr.s_addr = gebunden;
    val(V("udp.bind = %d"), bind(s, (struct sockaddr *)&a, 16));
    a.sin_addr.s_addr = ziel;
    val(V("udp.sendto = %d"), sendto(k, "Paket", 5, 0, (struct sockaddr *)&a, 16));
    i = 16;
    zero(c, 10);
    g = recvfrom(s, c, 100, 0, (struct sockaddr *)&p, &i);
    val(V("udp.recvfrom = %d %s %d"), g, c, p.sin_addr.s_addr == ziel);
    closesocket(k);
    closesocket(s);
}

static void lokal(void)
{
    char b[100];
    u_long a = inet_addr("127.0.0.1");
    struct hostent *h = gethostbyname("localhost");
    val("localhost = %s", h ? inet_ntoa(*(struct in_addr *)h->h_addr) : "-");
    h = gethostbyname("LocalHost");
    val("localhost.2 = %s", h ? inet_ntoa(*(struct in_addr *)h->h_addr) : "-");
    h = gethostbyaddr((char *)&a, 4, AF_INET);
    val("127.0.0.1 = %s", h ? h->h_name : "-");
    selbst("lo", a, a);
    selbst("lo.any", a, 0);
    gethostname(b, sizeof(b));
    if ((h = gethostbyname(b)) != 0) {
        a = *(u_long *)h->h_addr;
        selbst("ich", a, 0);
    }
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASSA c;
    (void)hp; (void)show;
    inst = hi;
    zero(&c, sizeof(c));
    lf = CreateFileA("W32NTEST.LOG", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    c.lpfnWndProc = proc;
    c.hInstance = GetModuleHandleA(0);
    c.lpszClassName = "W32N";
    RegisterClassA(&c);
    win = CreateWindowExA(0, "W32N", "WSOCK32", WS_OVERLAPPEDWINDOW, 20, 20, 400, 300, 0, 0, c.hInstance, 0);
    ShowWindow(win, SW_SHOW);
    peer.sin_family = AF_INET;
    peer.sin_addr.s_addr = inet_addr(cmd && *cmd ? cmd : "10.0.2.2");
    grund();
    eigen();
    lokal();
    tcp();
    udp();
    async();
    val("ende.eins = %d", WSACleanup());
    erg("ende", WSACleanup());
    CloseHandle(lf);
    DestroyWindow(win);
    return 0;
}
