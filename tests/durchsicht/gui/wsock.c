/* SPDX-License-Identifier: GPL-2.0-or-later */
/* wsock.c - Windows Sockets ohne Gegenstelle, alles auf dem eigenen Rechner:
 * nicht blockierend verbinden, abgelehnte Verbindung, Annehmen mit Ereignissen,
 * UDP mit grossem Puffer und leerem Paket, Warten mit laufenden Zeitgebern.
 * Sollwerte stehen hinter dem Namen (Windows Sockets 1.1). NETZ=1 prog.sh */
#include "w16log.h"
#include <winsock.h>
#define EV (WM_USER + 5)
static int tick, zeichne; static char ev[200];
static SOCKET ls, as;
static void nr(char *t, long v) { char b[12]; wsprintf(b, "%ld ", v); if (lstrlen(t) < 180) lstrcat(t, b); }
LRESULT FAR PASCAL __export Wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_TIMER) { tick++; return 0; }
    if (m == WM_PAINT) zeichne++;
    if (m == EV) {
        lstrcat(ev, w == ls ? "L" : w == as ? "A" : "C"); nr(ev, WSAGETSELECTEVENT(l));
        if (WSAGETSELECTERROR(l)) nr(ev, WSAGETSELECTERROR(l));
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}
static void pump(int ms)
{
    DWORD t = GetTickCount(); MSG m;
    while (GetTickCount() - t < ms) if (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) DispatchMessage(&m);
}
static struct sockaddr_in ad(u_long ip, int port)
{
    static struct sockaddr_in a;
    a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = ip; return a;
}
static void ergebnis(LPCSTR k, int r) { lg_num(k, r == SOCKET_ERROR ? -(long)WSAGetLastError() : r); }
int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmdl, int show)
{
    static WNDCLASS wc; static WSADATA d; static char b[8000], me[64]; static struct sockaddr_in a, f;
    HWND h; SOCKET c, u, v; int n; u_long ip, eins = 1; fd_set r, w, x; struct timeval tv; struct hostent FAR *he;
    lg_open(hi, "PROG");
    wc.lpfnWndProc = Wp; wc.hInstance = hi; wc.lpszClassName = "Ws"; RegisterClass(&wc);
    h = CreateWindow("Ws", "Ws", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, 0, 0, hi, 0);
    lg_num("startup=0", WSAStartup(0x101, &d));
    gethostname(me, 64); he = gethostbyname(me);
    ip = he ? *(u_long FAR *)he->h_addr : 0; lg_str("adresse", inet_ntoa(*(struct in_addr *)&ip));
    /* 1. abgelehnt: nichts hoert auf 4001 */
    c = socket(AF_INET, SOCK_STREAM, 0); ioctlsocket(c, FIONBIO, &eins); a = ad(ip, 4001);
    ergebnis("abgelehnt.connect=-10035", connect(c, (struct sockaddr FAR *)&a, 16));
    tv.tv_sec = 3; tv.tv_usec = 0; FD_ZERO(&w); FD_SET(c, &w); FD_ZERO(&x); FD_SET(c, &x);
    ergebnis("abgelehnt.select=1", select(0, 0, &w, &x, &tv)); lg_num("abgelehnt.except=1", FD_ISSET(c, &x));
    n = 4; ip = 0; getsockopt(c, SOL_SOCKET, SO_ERROR, (char FAR *)&ip, &n); lg_num("abgelehnt.SO_ERROR=10061", ip);
    ergebnis("abgelehnt.nochmal=-10061", connect(c, (struct sockaddr FAR *)&a, 16));
    closesocket(c); ip = he ? *(u_long FAR *)he->h_addr : 0;
    /* 2. annehmen: Horcher mit Ereignissen, Kunde nicht blockierend */
    ls = socket(AF_INET, SOCK_STREAM, 0); a = ad(0, 4002);
    ergebnis("bind=0", bind(ls, (struct sockaddr FAR *)&a, 16)); ergebnis("listen=0", listen(ls, 2));
    WSAAsyncSelect(ls, h, EV, FD_ACCEPT | FD_READ | FD_WRITE | FD_CLOSE);
    c = socket(AF_INET, SOCK_STREAM, 0); ioctlsocket(c, FIONBIO, &eins); a = ad(ip, 4002);
    ergebnis("connect=-10035", connect(c, (struct sockaddr FAR *)&a, 16)); pump(800);
    lg_str("ereignisse=L8", ev); ev[0] = 0;
    ergebnis("connect.fertig=-10056", connect(c, (struct sockaddr FAR *)&a, 16));
    n = 16; as = accept(ls, (struct sockaddr FAR *)&f, &n); lg_yes("accept=ja", as != INVALID_SOCKET); pump(400);
    lg_str("ereignisse=A2", ev); ev[0] = 0;
    ergebnis("angenommen.leer=-10035", recv(as, b, 10, 0));
    ergebnis("send=5", send(c, "Hallo", 5, 0)); pump(400); lg_str("ereignisse=A1", ev); ev[0] = 0;
    ergebnis("recv=5", recv(as, b, 8000, 0)); ergebnis("zurueck=3", send(as, "ABC", 3, 0)); pump(200);
    ergebnis("recv=3", recv(c, b, 8000, 0));
    /* 3. warten: Zeitgeber und Zeichnen laufen weiter */
    ShowWindow(h, SW_SHOW); InvalidateRect(h, 0, 1); SetTimer(h, 1, 55, 0); tick = 0; zeichne = 0;
    tv.tv_sec = 1; FD_ZERO(&r); FD_SET(c, &r);
    ergebnis("warten.select=0", select(0, &r, 0, 0, &tv)); lg_yes("warten.zeitgeber=ja", tick > 5); lg_yes("warten.gezeichnet=ja", zeichne > 0);
    KillTimer(h, 1);
    closesocket(c); pump(500); lg_str("ereignisse=A32", ev); ev[0] = 0; closesocket(as); closesocket(ls); ls = as = 0;
    /* 4. UDP */
    u = socket(AF_INET, SOCK_DGRAM, 0); a = ad(0, 4003); ergebnis("udp.bind=0", bind(u, (struct sockaddr FAR *)&a, 16));
    v = socket(AF_INET, SOCK_DGRAM, 0); a = ad(ip, 4003); WSAAsyncSelect(u, h, EV, FD_READ | FD_CLOSE);
    ergebnis("udp.sendto=4", sendto(v, "Paket", 4, 0, (struct sockaddr FAR *)&a, 16)); pump(400);
    lg_str("ereignisse=C1", ev); ev[0] = 0; n = 16;
    ergebnis("udp.recvfrom=4", recvfrom(u, b, 8000, 0, (struct sockaddr FAR *)&f, &n));
    ergebnis("udp.leer=0", sendto(v, "", 0, 0, (struct sockaddr FAR *)&a, 16)); pump(400);
    lg_str("ereignisse=C1", ev); ev[0] = 0;
    ergebnis("udp.zu.gross=-10040", sendto(v, b, 8000, 0, (struct sockaddr FAR *)&a, 16));
    lg_num("cleanup=0", WSACleanup()); lg_num("cleanup.2=-1", WSACleanup());
    lg_note("Ende"); lg_close(); DestroyWindow(h);
    return 0;
}
