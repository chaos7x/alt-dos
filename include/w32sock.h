/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s (6.8): Grenze zwischen WSOCK32.DLL (win32/sock/, 32 Bit) und der
 * WINSOCK der Win16-Schicht (gui/w32sock.c, gui/wsock.c) - docs/WIN32S.md
 * "Stand WSOCK32". Beide Seiten binden diese Datei ein.
 *
 * Eine Funktion, OtSock(struct w32sk *): Eingaben und Ergebnis stehen im
 * Auftrag, Puffer des Programms nur als Adresse im Fenster.
 */
#ifndef W32SOCK_H
#define W32SOCK_H

struct w32sk {
    unsigned long  op;                  /* SK_*                           */
    unsigned long  s;                   /* Socket                         */
    unsigned long  a, b;                /* Zahlen, siehe SK_*             */
    unsigned long  p, n;                /* Puffer im Fenster, Laenge      */
    unsigned char  sa[16];              /* sockaddr_in hinein, heraus     */
    unsigned long  r;                   /* Ergebnis, SK_FEHL = Fehler     */
    unsigned long  err;                 /* WSAE... dazu                   */
};
#define SK_FEHL 0xFFFFFFFFUL

#define SK_START    0                   /* a = Version                    */
#define SK_CLEAN    1
#define SK_SOCKET   2                   /* s = Familie, a = Art, b = Protokoll */
#define SK_CLOSE    3
#define SK_BIND     4                   /* sa                             */
#define SK_LISTEN   5                   /* a = Warteschlange              */
#define SK_ACCEPT   6                   /* -> Socket, sa                  */
#define SK_CONNECT  7                   /* sa                             */
#define SK_SEND     8                   /* p, n <= SK_BUF, a = Merkmale,
                                           b = 1: Ziel in sa              */
#define SK_RECV     9                   /* p, n, a; b = 1: Absender in sa */
#define SK_SHUT     10                  /* a                              */
#define SK_PEER     11                  /* -> sa                          */
#define SK_NAME     12                  /* -> sa                          */
#define SK_IOCTL    13                  /* a = Befehl, b = Wert -> b      */
#define SK_GETOPT   14                  /* a = Ebene, b = Option -> b     */
#define SK_SETOPT   15                  /* a, b, n = Wert                 */
#define SK_SELECT   16                  /* p = struct w32sel, a = ms oder
                                           SK_FEHL (ohne Frist) -> Anzahl */
#define SK_HOST     17                  /* p = struct w32host, name;
                                           a = 1: nach addr[0] suchen     */
#define SK_HNAME    18                  /* p, n: eigener Name             */
#define SK_SERV     19                  /* p = struct w32host: name, proto
                                           bzw. name leer, a = Port;
                                           b = 1: proto gilt -> r = Port  */
#define SK_ASYNC    20                  /* s = Fenster, a = Nachricht,
                                           b = Ereignisse; n = Socket     */
#define SK_POST     21                  /* s = Fenster, a = Nachricht, n =
                                           Laenge, b = Fehler -> Kennung  */
#define SK_CANCEL   22                  /* a = Kennung                    */
#define SK_BLOCK    23                  /* laeuft ein blockierender Aufruf? */
#define SK_BREAK    24                  /* ihn abbrechen                  */
#define SK_HOOK     25                  /* a = Prozedur, 0 = keine        */

#define SK_BUF      4096                /* hoechstens je Stueck           */

struct w32sel {                         /* n = FFFFh: Menge fehlt         */
    struct { unsigned short n, s[64]; } f[3];
};
struct w32host {
    char  name[128], proto[8];
    unsigned long n, addr[4];
};
#endif
