/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Pruefprogramm NBW16.EXE fuer NetBIOSCall (KERNEL.103,
 * Stufe N2e, docs/NETBIOS-BOX.md): RESET, ADD NAME, Datagramm an einen
 * eigenen Namen mit RECEIVE DATAGRAM ohne Warten und POST, Sitzung
 * zwischen zwei eigenen Namen (LISTEN ohne Warten, CALL, SEND, RECEIVE,
 * CHAIN SEND, SESSION STATUS, HANGUP), CANCEL, ADAPTER STATUS, FIND NAME.
 * Braucht den Dienst NETBIOS.EXE (RUN= in CONFIG.SYS, TCP/IP).
 * NBW16 NAME ruft zusaetzlich NAME (z. B. eine DOS-Box mit NBTEST) an,
 * NBW16 /X beendet danach die Oberflaeche (ExitWindows, fuer Testlaeufe).
 * Schreibt NBW16.TXT ins aktuelle Verzeichnis (Zeilen "OK ..."/"FEHLER
 * ...") und beendet sich selbst. Ohne Laufzeitbibliothek wie HELLOW.
 */
#include <windows.h>

void FAR PASCAL NetBIOSCall(void);
static BYTE nbc(BYTE FAR *n);
#pragma aux nbc = "mov es, dx" "call far ptr NetBIOSCall" parm [dx bx] value [al] modify [es];

/* POST: ES:BX = NCB, AL = Ergebnis (gerufen aus der Hauptschleife der GUI) */
static BYTE FAR *post_ncb;
static int post_n;
static BYTE post_al;
static void __far __loadds post(BYTE FAR *n, WORD ax);
#pragma aux post parm [es bx] [ax];
static void __far __loadds post(BYTE FAR *n, WORD ax)
{
    post_ncb = n;
    post_al = (BYTE)ax;
    post_n++;
}

static HFILE lf = HFILE_ERROR;
static char buf[256];
static int bad;

static void out(LPCSTR s)
{
    if (lf != HFILE_ERROR)
        _lwrite(lf, s, lstrlen(s));
}
static void res(LPCSTR what, int ok, long v)
{
    wsprintf(buf, "%s %s (%ld)\r\n", (LPSTR)(ok ? "OK" : "FEHLER"), what, v);
    out(buf);
    if (!ok)
        bad++;
}
static void pump(DWORD ms)
{
    MSG m;
    DWORD t = GetTickCount();
    while (GetTickCount() - t < ms) {
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        Yield();
    }
}

/* NCB als Bytes (64): Felder wie IBM NetBIOS */
#define N_CMD   0
#define N_RET   1
#define N_LSN   2
#define N_NUM   3
#define N_BUF   4
#define N_LEN   8
#define N_CALL  10
#define N_NAME  26
#define N_RTO   42
#define N_STO   43
#define N_POST  44
#define N_LANA  48
#define N_CPLT  49

static BYTE n1[64], n2[64], n3[64];
static char d1[128], d2[128], d3[64];
static BYTE ab[600];

static void nclear(BYTE *n)
{
    int i;
    for (i = 0; i < 64; i++)
        n[i] = 0;
}
static void nname(BYTE *n, int off, LPCSTR s)
{
    int i;
    for (i = 0; i < 16; i++)
        n[off + i] = ' ';
    for (i = 0; s[i] && i < 15; i++)
        n[off + i] = s[i];
}
static void nbuf(BYTE *n, void FAR *p, WORD len)
{
    *(void FAR * FAR *)(n + N_BUF) = p;
    *(WORD *)(n + N_LEN) = len;
}
static WORD nlen(BYTE *n) { return *(WORD *)(n + N_LEN); }

/* auf Abschluss ohne Warten warten (Nachrichten bearbeiten) */
static int await(BYTE *n, DWORD ms)
{
    DWORD t = GetTickCount();
    while (n[N_CPLT] == 0xFF && GetTickCount() - t < ms)
        pump(20);
    return n[N_CPLT] != 0xFF;
}

static BYTE cmd(BYTE *n, BYTE c)
{
    n[N_CMD] = c;
    return nbc((BYTE FAR *)n);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cl, int show)
{
    BYTE r, numa, numb, lsa, lsb;
    int i, pn, ex = 0;
    (void)hi; (void)hp; (void)show;
    while (cl && *cl == ' ')
        cl++;
    if (cl && cl[0] == '/' && (cl[1] == 'X' || cl[1] == 'x')) {
        ex = 1;
        for (cl += 2; *cl == ' '; cl++)
            ;
    }
    lf = _lcreat("NBW16.TXT", 0);
    out("NBW16 - NetBIOSCall (N2e)\r\n");

    nclear(n1);
    n1[N_LSN] = 8;                      /* Sitzungen */
    n1[N_NUM] = 8;
    r = cmd(n1, 0x32);                  /* RESET */
    res("RESET", r == 0 && n1[N_RET] == 0, r);
    if (r == 0xFB) {
        out("Dienst NETBIOS.EXE fehlt - Ende\r\n");
        goto ende;
    }

    nclear(n1);
    nname(n1, N_NAME, "WIN16-A");
    r = cmd(n1, 0x30);                  /* ADD NAME */
    numa = n1[N_NUM];
    res("ADD NAME WIN16-A", r == 0 && numa >= 2, numa);
    nclear(n1);
    nname(n1, N_NAME, "WIN16-B");
    r = cmd(n1, 0x30);
    numb = n1[N_NUM];
    res("ADD NAME WIN16-B", r == 0 && numb > numa, numb);
    nclear(n1);
    nname(n1, N_NAME, "WIN16-A");
    r = cmd(n1, 0x30);
    res("ADD NAME doppelt -> 0D", r == 0x0D, r);

    /* Datagramm: RECEIVE DATAGRAM ohne Warten mit POST, SEND DATAGRAM */
    nclear(n2);
    n2[N_NUM] = numb;
    nbuf(n2, d2, sizeof(d2));
    *(void (__far * FAR *)(void))(n2 + N_POST) = (void (__far *)(void))post;
    pn = post_n;
    r = cmd(n2, 0x21 | 0x80);
    res("RECEIVE DATAGRAM ohne Warten -> 0, FFh", r == 0 && n2[N_CPLT] == 0xFF, r);
    nclear(n1);
    n1[N_NUM] = numa;
    nname(n1, N_CALL, "WIN16-B");
    lstrcpy(d1, "DATAGRAMM VON WIN16-A");
    nbuf(n1, d1, lstrlen(d1));
    r = cmd(n1, 0x20);
    res("SEND DATAGRAM", r == 0, r);
    await(n2, 3000);
    d2[nlen(n2) < sizeof(d2) ? nlen(n2) : 0] = 0;
    res("Datagramm angekommen", n2[N_CPLT] == 0 && lstrcmp(d2, d1) == 0, n2[N_CPLT]);
    res("Absender WIN16-A", n2[N_CALL] == 'W' && n2[N_CALL + 6] == 'A', n2[N_CALL + 6]);
    res("POST einmal", post_n == pn + 1, post_n - pn);
    res("POST ES:BX = NCB, AL", post_ncb == (BYTE FAR *)n2 && post_al == 0, post_al);

    /* CANCEL eines offenen RECEIVE DATAGRAM */
    nclear(n2);
    n2[N_NUM] = numb;
    nbuf(n2, d2, sizeof(d2));
    cmd(n2, 0x21 | 0x80);
    nclear(n1);
    nbuf(n1, n2, 0);
    r = cmd(n1, 0x35);                  /* CANCEL */
    await(n2, 1000);
    res("CANCEL", r == 0, r);
    res("abgebrochener Befehl -> 0B", n2[N_CPLT] == 0x0B, n2[N_CPLT]);

    /* Sitzung zwischen den eigenen Namen */
    nclear(n2);
    nname(n2, N_NAME, "WIN16-B");
    nname(n2, N_CALL, "*");
    n2[N_RTO] = n2[N_STO] = 20;
    r = cmd(n2, 0x11 | 0x80);           /* LISTEN ohne Warten */
    res("LISTEN ohne Warten", r == 0, r);
    nclear(n1);
    nname(n1, N_NAME, "WIN16-A");
    nname(n1, N_CALL, "WIN16-B");
    n1[N_RTO] = n1[N_STO] = 20;
    r = cmd(n1, 0x10);                  /* CALL */
    lsa = n1[N_LSN];
    res("CALL WIN16-B", r == 0 && lsa, lsa);
    await(n2, 2000);
    lsb = n2[N_LSN];
    res("LISTEN fertig", n2[N_CPLT] == 0 && lsb, n2[N_CPLT]);
    res("LISTEN: Anrufer WIN16-A", n2[N_CALL + 6] == 'A', n2[N_CALL + 6]);

    nclear(n2);
    n2[N_LSN] = lsb;
    nbuf(n2, d2, sizeof(d2));
    r = cmd(n2, 0x15 | 0x80);           /* RECEIVE ohne Warten */
    nclear(n1);
    n1[N_LSN] = lsa;
    lstrcpy(d1, "HALLO AUS WIN16");
    nbuf(n1, d1, lstrlen(d1));
    r = cmd(n1, 0x14);                  /* SEND */
    res("SEND", r == 0, r);
    await(n2, 2000);
    d2[nlen(n2) < sizeof(d2) ? nlen(n2) : 0] = 0;
    res("RECEIVE Daten", n2[N_CPLT] == 0 && lstrcmp(d2, d1) == 0, nlen(n2));

    /* CHAIN SEND: zwei Puffer, Empfaenger mit Warten (Sender zuerst) */
    nclear(n1);
    n1[N_LSN] = lsa;
    lstrcpy(d1, "TEIL1-");
    lstrcpy(d3, "TEIL2");
    nbuf(n1, d1, 6);
    *(WORD *)(n1 + N_CALL) = 5;
    *(void FAR * FAR *)(n1 + N_CALL + 2) = (void FAR *)d3;
    r = cmd(n1, 0x17 | 0x80);           /* CHAIN SEND ohne Warten */
    nclear(n2);
    n2[N_LSN] = lsb;
    nbuf(n2, d2, sizeof(d2));
    r = cmd(n2, 0x15);                  /* RECEIVE mit Warten */
    d2[nlen(n2) < sizeof(d2) ? nlen(n2) : 0] = 0;
    res("CHAIN SEND -> RECEIVE", r == 0 && lstrcmp(d2, "TEIL1-TEIL2") == 0, nlen(n2));
    await(n1, 2000);
    res("CHAIN SEND fertig", n1[N_CPLT] == 0, n1[N_CPLT]);

    nclear(n3);
    nname(n3, N_NAME, "WIN16-A");
    nbuf(n3, ab, sizeof(ab));
    r = cmd(n3, 0x34);                  /* SESSION STATUS */
    res("SESSION STATUS: 1 Sitzung", r == 0 && ab[1] == 1 && ab[4] == lsa, ab[1]);

    nclear(n2);
    n2[N_LSN] = lsb;
    nbuf(n2, d2, sizeof(d2));
    cmd(n2, 0x15 | 0x80);               /* RECEIVE, dann HANGUP der anderen */
    nclear(n1);
    n1[N_LSN] = lsa;
    r = cmd(n1, 0x12);                  /* HANGUP */
    res("HANGUP", r == 0, r);
    await(n2, 2000);
    res("Gegenseite -> 0A", n2[N_CPLT] == 0x0A, n2[N_CPLT]);

    /* ADAPTER STATUS und FIND NAME */
    nclear(n3);
    nname(n3, N_CALL, "*");
    nbuf(n3, ab, sizeof(ab));
    r = cmd(n3, 0x33);
    res("ADAPTER STATUS", (r == 0 || r == 6) && nlen(n3) >= 60, nlen(n3));
    for (i = 0, pn = 0; i < ab[58] && i < 30; i++)
        if (ab[60 + i * 18 + 6] == 'A' && ab[60 + i * 18] == 'W')
            pn = 1;
    res("ADAPTER STATUS nennt WIN16-A", pn, ab[58]);
    nclear(n3);
    nname(n3, N_CALL, "WIN16-B");
    nbuf(n3, ab, sizeof(ab));
    r = cmd(n3, 0x78);
    res("FIND NAME WIN16-B", r == 0 && nlen(n3) >= 4, nlen(n3));

    /* Gegenstelle auf Wunsch: NBW16 NAME (z. B. DOS-Box mit NBTEST) */
    if (cl && *cl) {
        nclear(n1);
        nname(n1, N_NAME, "WIN16-A");
        nname(n1, N_CALL, cl);
        n1[N_RTO] = n1[N_STO] = 20;
        r = cmd(n1, 0x10);
        wsprintf(d3, "CALL %s", cl);
        res(d3, r == 0, r);
        if (r == 0) {
            lsa = n1[N_LSN];
            nclear(n1);
            n1[N_LSN] = lsa;
            r = cmd(n1, 0x12);
            res("HANGUP Gegenstelle", r == 0, r);
        }
    }

    nclear(n1);
    nname(n1, N_NAME, "WIN16-B");
    r = cmd(n1, 0x31);                  /* DELETE NAME */
    res("DELETE NAME", r == 0, r);
ende:
    wsprintf(buf, "Ende: %d Fehler\r\n", bad);
    out(buf);
    if (lf != HFILE_ERROR)
        _lclose(lf);
    if (ex)
        ExitWindows(0, 0);
    return 0;
}
