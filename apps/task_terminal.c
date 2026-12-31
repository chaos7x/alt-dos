/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TERMINAL - Terminal der Oberflaeche: COM, SSH, Telnet (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf nach dem Vorbild von Terminal aus Windows 3.1: COM1 bis
 * COM9, VT100/ANSI (vt.h, wie SSH.EXE), Modem waehlen, Text und XMODEM
 * senden und empfangen, 250 Zeilen Rueckblick, Einstellungen als .TRM.
 *
 * SSH und Telnet erledigen SSH.EXE und TELNET.EXE im Hintergrund: TERMINAL
 * startet sie losgeloest und haengt an einer Named Pipe (wterm.h). Fragen
 * nach Kennwort und Hostschluessel erscheinen dadurch im Fenster, und
 * waehrend sie rechnen oder warten, bleibt es bedienbar. Gespeicherte
 * Verbindungen stehen in TERMINAL.INI, je Name ein Abschnitt.
 *
 * Den Empfang puffert der Kernel (kernel/comirq.c). Die Hauptschleife holt
 * ab, was da ist, wertet aus und zeichnet danach einmal die geaenderten
 * Zellen; ohne Betrieb schlaeft sie. Gesendet wird nur ueber den eigenen
 * Puffer tx[], damit XON/XOFF und CTS die Oberflaeche nicht anhalten.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "acc.h"

static void bell(void);
static void hist_add(void);
#define VT_GUI
#define VT_BELL() bell()
#define VT_OFF() hist_add()
#include "vt.h"

#define CW      8                       /* Zelle                          */
#define CH      16
#define STH     18
#define HIST    250                     /* Zeilen Rueckblick              */
#define OEM_FIXED_FONT 10

#define ID_NEW   1
#define ID_OPEN  2
#define ID_SAVE  3
#define ID_SAVEAS 4
#define ID_EXIT  5
#define ID_COPY  10
#define ID_PASTE 11
#define ID_ALL   12
#define ID_CLR   13
#define ID_TERM  20
#define ID_COMM  21
#define ID_MODEM 22
#define ID_PHONE 23
#define ID_DIAL  30
#define ID_HANG  31
#define ID_BRK   32
#define ID_TSEND 40
#define ID_TRECV 41
#define ID_XSEND 42
#define ID_XRECV 43
#define ID_STOP  44
#define ID_INFO  50
#define ID_CONN  60
#define ID_RECON 61
#define ID_DISC  62
#define ID_PRINT 63
#define INI "TERMINAL.INI"

/* ---- Einstellungen ------------------------------------------------------- */
static struct {
    BYTE port;                          /* 0-8                            */
    BYTE baud, bits, par, stop2, flow;  /* flow 0 keine, 1 XON, 2 RTS/CTS */
    BYTE rows25, cs, echo, crlf, del, sound, wrap;
    BYTE type;                          /* C_*                            */
    char phone[60], init[40], dial[20], hang[20], suffix[20];
    char host[64], nport[6], user[32];  /* SSH, Telnet                    */
} cf = { 0, 6, 8, 0, 0, 1, 0, 1, 0, 0, 0, 1, 1, 0, "", "ATQ0V1E1S0=0", "ATDT", "ATH", "", "", "", "" };
#define C_COM   0
#define C_SSH   1
#define C_TEL   2
#define NET     (cf.type != C_COM)
#define FLOW    (net ? 0 : cf.flow)

static const WORD bauds[10] = { 11, 30, 60, 120, 240, 480, 960, 1920, 3840, 11520 };    /* / 10 */
static const char *const baudt[10] = { "110", "300", "600", "1200", "2400", "4800", "9600",
                                       "19200", "38400", "115200" };

static HWND hmain;
static HMENU mtrans, medit, mfile, mset, mphone;
static HFONT oem;
static WORD com;                        /* Handle, 0 = zu                 */
static BYTE net;                        /* 1 Programm startet, 2 verbunden */
static WORD npid;                       /* SSH.EXE bzw. TELNET.EXE        */
static char conn[32];                   /* gespeicherte Verbindung        */
static const char *const typet[3] = { "COM", "SSH", "Telnet" };
static WORD comerr;
static BYTE msr, running = 1;
static char file[FAPI_PATHLEN], ofile[FAPI_PATHLEN], line[300];
static VTCELL shadow[25 * 80];
static WORD hist, hist_n, hist_p;       /* Rueckblick: Segment, Zeilen, naechste */
static WORD back;                       /* so viele Zeilen ueber dem Ende */
static short ox, vw = 80, vh = 24;      /* Ausschnitt in Zellen           */
static short cur_x = -1, cur_y;
static WORD tick;

/* Sendepuffer */
static BYTE tx[2048];
static WORD txi, txn;
static BYTE xoff;
static WORD pq, pqn, pqo;               /* Eingefuegtes, das noch rausmuss: Segment, Byte, Stelle */

/* Uebertragung */
#define T_NONE  0
#define T_TSEND 1
#define T_TRECV 2
#define T_XSEND 3
#define T_XRECV 4
static BYTE tmode, xcrc, xblk, xst, xtry, xcan, xeof;
static WORD fh, xlen, xpos;
static DWORD tbytes;
static BYTE xb[1030];
static WORD tmark;                      /* Uhr der letzten Regung, s     */
static char tname[14];

/* Auswahl in Zeilen des Rueckblicks + Schirm */
static short sx0, sy0, sx1, sy1;
static BYTE sel, seldrag;

static const DWORD col[16] = {
    0x000000UL, 0x800000UL, 0x008000UL, 0x808000UL, 0x000080UL, 0x800080UL, 0x008080UL, 0xC0C0C0UL,
    0x808080UL, 0xFF0000UL, 0x00FF00UL, 0xFFFF00UL, 0x0000FFUL, 0xFF00FFUL, 0x00FFFFUL, 0xFFFFFFUL };

static void err(const char *t)
{
    GuiMessageBox(hmain, t, "Terminal", MB_OK | MB_ICONEXCLAMATION);
}
static void bell(void)
{
    if (cf.sound)
        GuiMessageBeep(0);
}

/* Sekunden, laufen bei 65535 ueber */
static WORD now(void)
{
    static WORD l, n, rest;
    WORD t = DosQTicks(), d = t - l;           /* 10 ms, laeuft ueber    */
    l = t;
    rest += d % 100;
    n += d / 100 + rest / 100;
    rest %= 100;
    return n;
}

/* ---- Bild ------------------------------------------------------------------ */
static WORD total(void) { return hist_n + vt_rows; }

/* Zeile n (0 = aelteste im Rueckblick) */
static VTCELL __far *lineptr(WORD n)
{
    if (n < hist_n)
        return (VTCELL __far *)MK_FP(hist, ((hist_p + HIST - hist_n + n) % HIST) * 160);
    return vt_scr + (n - hist_n) * 80;
}

static void hist_add(void)
{
    VTCELL __far *d = (VTCELL __far *)MK_FP(hist, hist_p * 160);
    WORD i;
    for (i = 0; i < 80; i++)
        d[i] = vt_scr[i];
    hist_p = (hist_p + 1) % HIST;
    if (hist_n < HIST)
        hist_n++;
    else {                              /* Rueckblick voll: Auswahl wandert mit */
        if (sy0) sy0--;
        if (sy1) sy1--;
    }
    if (back && back < HIST)            /* wer zurueckblaettert, bleibt stehen */
        back++;
}

/* erste gezeigte Zeile; unten, solange niemand zurueckblaettert */
static WORD first(void)
{
    WORD m = total() > (WORD)vh ? total() - vh : 0;
    return back > m ? 0 : m - back;
}

static int insel(WORD y, short x)
{
    short ya = sy0, xa = sx0, yb = sy1, xb_ = sx1;
    if (!sel)
        return 0;
    if (ya > yb || (ya == yb && xa > xb_)) {
        ya = sy1; xa = sx1; yb = sy0; xb_ = sx0;
    }
    return ((short)y > ya || ((short)y == ya && x >= xa)) && ((short)y < yb || ((short)y == yb && x < xb_));
}

/* sichtbare Zeile r zeichnen; all = 0: nur, was sich geaendert hat */
static void row(HDC dc, short r, BYTE all)
{
    static char t[81];
    WORD y = first() + r, v, a;
    VTCELL __far *p = y < total() ? lineptr(y) : 0;
    VTCELL *s = shadow + r * 80;
    short c, k, e;
    e = ox + vw < 80 ? ox + vw : 80;
    for (c = ox; c < e; ) {
        v = p ? p[c] : 0x0720;
        if (insel(y, c)) v ^= 0x7700;
        if (!all && s[c] == v) {
            c++;
            continue;
        }
        a = v & 0xFF00;
        for (k = 0; c + k < e; k++) {
            v = p ? p[c + k] : 0x0720;
            if (insel(y, c + k)) v ^= 0x7700;
            if ((v & 0xFF00) != a || (!all && s[c + k] == v && k > 0 && c + k + 1 < e && s[c + k + 1] == (p ? p[c + k + 1] : 0x0720)))
                break;
            s[c + k] = v;
            t[k] = (char)v;
            if (!t[k]) t[k] = ' ';
        }
        GuiSetTextColor(dc, col[a >> 8 & 15]);
        GuiSetBkColor(dc, col[a >> 12 & 7]);
        GuiTextOut(dc, (c - ox) * CW, r * CH, t, k);
        c += k;
    }
}

static void curs(HDC dc)                /* Schreibmarke umkehren          */
{
    RECT q;
    if (cur_x < 0)
        return;
    q.left = (cur_x - ox) * CW;
    q.right = q.left + CW;
    q.top = cur_y * CH + CH - 3;
    q.bottom = q.top + 2;
    if (q.left >= 0 && cur_x < ox + vw && cur_y >= 0 && cur_y < vh)
        GuiInvertRect(dc, &q);
}

static void bars(void)
{
    WORD m = total() > (WORD)vh ? total() - vh : 0;
    GuiSetScrollRange(hmain, SB_VERT, 0, m ? m : 1, 0);
    GuiSetScrollPos(hmain, SB_VERT, m ? first() : 1, 1);
}

static void draw(BYTE all)
{
    static WORD last_t;
    HDC dc;
    short r;
    if (GuiIsIconic(hmain))
        return;
    dc = GuiGetDC(hmain);
    GuiSelectObjectB(dc, oem);
    curs(dc);
    for (r = 0; r < vh; r++)
        row(dc, r, all);
    vt_dlo = 0xFFFF;
    vt_dhi = 0;
    cur_x = -1;
    if (vt_curon && com && !sel) {
        cur_x = vt_x;
        cur_y = (short)(hist_n + vt_y) - (short)first();
        if (cur_y < 0 || cur_y >= vh) cur_x = -1;
    }
    curs(dc);
    GuiReleaseDC(hmain, dc);
    if (last_t != total()) {
        last_t = total();
        bars();
    }
}

static char *num32(char *p, DWORD v)
{
    char b[12];
    short i = 0;
    do {
        b[i++] = (char)('0' + (WORD)(v % 10));
        v /= 10;
    } while (v);
    while (i)
        *p++ = b[--i];
    *p = 0;
    return p;
}

static void status(HDC dc0)
{
    static const char pc[3] = { 'N', 'E', 'O' };
    static char t[120];
    HDC dc = dc0 ? dc0 : GuiGetDC(hmain);
    RECT r;
    char *p;
    GuiGetClientRect(hmain, &r);
    r.top = r.bottom - STH;
    GuiFillRect(dc, &r, GuiGetStockObject(LTGRAY_BRUSH));
    GuiSelectObjectB(dc, GuiGetStockObject(BLACK_PEN));
    GuiMoveTo(dc, 0, r.top);
    GuiLineTo(dc, r.right, r.top);
    GuiSelectObjectB(dc, GuiGetStockObject(SYSTEM_FONT));
    if (NET) {
        scopy(t, typet[cf.type], sizeof(t));
        scat(t, "  ", sizeof(t));
        if (cf.type == C_SSH && cf.user[0]) {
            scat(t, cf.user, sizeof(t));
            scat(t, "@", sizeof(t));
        }
        scat(t, cf.host, 80);
        scat(t, !com ? "  getrennt" : net == 1 ? "  startet ..." : "", sizeof(t));
        goto rest;
    }
    scopy(t, "COM", 8);
    p = acc_num(t + 3, cf.port + 1, 0);
    *p++ = ' ';
    scopy(p, baudt[cf.baud], 8);
    p += slen(p);
    *p++ = ' ';
    *p++ = (char)('0' + cf.bits);
    *p++ = pc[cf.par];
    *p++ = cf.stop2 ? '2' : '1';
    *p = 0;
    if (!com)
        scat(t, comerr == FAPI_ERR_INUSE ? "  belegt (Maus oder Treiber)" :
                comerr ? "  nicht vorhanden" : "  getrennt", sizeof(t));
rest:
    if (com && tmode) {
        scat(t, tmode == T_TSEND || tmode == T_XSEND ? "  Senden: " : "  Empfang: ", sizeof(t));
        scat(t, tname, sizeof(t));
        scat(t, "  ", sizeof(t));
        num32(t + slen(t), tbytes);
        scat(t, " Byte", sizeof(t));
        if (xtry) {
            scat(t, "  Versuch ", sizeof(t));
            acc_num(t + slen(t), xtry + 1, 0);
        }
    } else if (com && !NET) {
        if (msr & 0x80) scat(t, "  Tr\xE4ger", sizeof(t));
        if (msr & 0x20) scat(t, "  bereit", sizeof(t));
    }
    if (com && xoff) scat(t, "  angehalten (XOFF)", sizeof(t));
    GuiSetBkMode(dc, TRANSPARENT);
    GuiSetTextColor(dc, 0);
    r.left += 6;
    GuiDrawTextB(dc, t, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GuiSetBkMode(dc, OPAQUE);
    if (!dc0)
        GuiReleaseDC(hmain, dc);
}

static void paint(HDC dc, const RECT *u)
{
    RECT r, q;
    short i;
    GuiGetClientRect(hmain, &r);
    GuiSelectObjectB(dc, oem);
    for (i = u->top / CH; i < vh && i * CH < u->bottom; i++)
        row(dc, i, 1);
    q = r;                                      /* Rest rechts und unten  */
    q.left = (ox + vw < 80 ? vw : 80 - ox) * CW;
    q.bottom -= STH;
    if (q.left < q.right) GuiFillRect(dc, &q, GuiGetStockObject(BLACK_BRUSH));
    q.left = 0;
    q.top = vh * CH;
    if (q.top < q.bottom) GuiFillRect(dc, &q, GuiGetStockObject(BLACK_BRUSH));
    if (cur_x >= 0 && u->top <= cur_y * CH + CH && u->bottom >= cur_y * CH)
        curs(dc);
    status(dc);
}

/* ---- Anschluss ------------------------------------------------------------- */
static void menus(void);
static void paste_end(void)
{
    if (!pq)
        return;
    DosFreeSeg(pq);
    pq = 0;
    menus();
}

static void com_close(void)
{
    paste_end();
    if (com)
        DosClose(com);                          /* SSH/TELNET endet damit */
    com = net = 0;
}

static BOOL com_set(void)
{
    static struct fapi_comcfg c;
    WORD r = DosComCtl(cf.port, &c, 0);
    if (!FAPI_FAILED(r)) {
        c.divisor = (WORD)(11520 / bauds[cf.baud]);
        if (!cf.baud) c.divisor = 1047;
        c.lcr = (BYTE)((tmode >= T_XSEND ? 3 : cf.bits - 5) | (cf.stop2 ? 4 : 0) |
                       (tmode >= T_XSEND ? 0 : cf.par == 1 ? 0x18 : cf.par == 2 ? 0x08 : 0));
        c.retry = (BYTE)(2 | (cf.flow == 2 ? 4 : 0));
#ifdef FAPI32                           /* der Kernel haelt selbst an        */
        if (cf.flow == 1 && tmode < T_XSEND) c.retry |= 8;
#endif
        r = DosComCtl(cf.port, &c, 1);
        msr = c.msr;
    }
    comerr = r;
    return !FAPI_FAILED(r);
}

/* eigene Zeile ins Fenster, Text in CP437 */
static void say(const char *t)
{
    vt_put((const BYTE *)"\r\n", vt_x ? 2 : 0);
    vt_put((const BYTE *)"\033[?437h[", 8);
    vt_put((const BYTE *)t, slen(t));
    vt_put((const BYTE *)"]\r\n\033[?437l", 11);
    draw(0);
}

/* Terminal wie frisch, was auf dem Schirm steht, bleibt */
static void vt_fresh(void)
{
    WORD y;
    vt_altscr(0);
    y = vt_y;
    vt_reset();
    vt_y = y;
    vt_awm = cf.wrap;
    vt_own = vt_st = 0;
    vt_un = vt_kn = 0;
}

static void menus(void);
static void t_end(const char *msg);
static void net_end(BYTE ok)            /* die Gegenseite ist weg         */
{
    com_close();
    txn = 0;
    if (tmode) t_end(0);
    vt_fresh();
    say(ok ? "Getrennt - Eingabetaste verbindet neu" : "SSH bzw. TELNET ist nicht gestartet - zu wenig Speicher?");
    menus();
    status(0);
}



/* SSH.EXE bzw. TELNET.EXE starten und an die Pipe haengen */
static void net_open(void)
{
    static char pn[20], cmd[128 + 80];
    static struct fapi_npstate s;
    const char *prog = cf.type == C_SSH ? "\\SSH.EXE" : "\\TELNET.EXE", *e = 0;
    WORD h, r, n, dir, no;
    com_close();
    txn = xoff = 0;
    vt_fresh();
    if (!cf.host[0])
        return;
    scopy(pn, "\\PIPE\\TERM", sizeof(pn));
    for (no = 1; no < 9; no++) {                /* freien Namen suchen    */
        acc_num(pn + 10, no, 0);
        h = DosMakeNmPipe(pn, 1 << 8);
        if (h != FAPI_ERR_INUSE)
            break;
    }
    if (FAPI_FAILED(h)) {
        err(no == 9 ? "Es sind zu viele Verbindungen offen."
                    : "Das System hat keinen Platz f\xFCr eine weitere Verbindung.");
        return;
    }
    s.mask = NPX_MODE;
    s.mode = NPM_NOWAIT;
    DosQNmPipeState(h, &s);
    DosConnectNmPipe(h);                        /* ab jetzt lauscht sie   */
    for (dir = 0; ; dir++) {
        if (!dir) {                             /* Verzeichnis der GUI ... */
            n = GuiGetWindowsDirectory(cmd, 80);
            cmd[n] = 0;
            GuiAnsiToOem(cmd, cmd);
            if (n && cmd[n - 1] == '\\') cmd[n - 1] = 0;
        } else {                                /* ... oder \DOS\COMMAND  */
            if (FAPI_FAILED(DosGetEnv("COMSPEC", cmd, 80)) || cmd[1] != ':')
                scopy(cmd, "C:", 80);
            scopy(cmd + 2, DOS_CMD, 80);
        }
        scat(cmd, prog, sizeof(cmd));
        n = slen(cmd);
        scat(cmd, " -W ", sizeof(cmd));
        scat(cmd, pn, sizeof(cmd));
        scat(cmd, " ", sizeof(cmd));
        acc_num(cmd + slen(cmd), vt_rows, 0);
        if (cf.type == C_SSH) {
            if (cf.nport[0]) {
                scat(cmd, " -p ", sizeof(cmd));
                scat(cmd, cf.nport, sizeof(cmd));
            }
            if (cf.user[0]) {
                scat(cmd, " -l ", sizeof(cmd));
                scat(cmd, cf.user, sizeof(cmd));
            }
        }
        scat(cmd, " ", sizeof(cmd));
        scat(cmd, cf.host, sizeof(cmd));
        if (cf.type == C_TEL && cf.nport[0]) {
            scat(cmd, " ", sizeof(cmd));
            scat(cmd, cf.nport, sizeof(cmd));
        }
        if (slen(cmd) - n >= FAPI_ARGLEN) {
            e = "Rechner und Benutzer sind zusammen zu lang.";
            break;
        }
        r = DosExecPgm(cmd, EXEC_DETACH | EXEC_PID);
        if (!FAPI_FAILED(r) && (r & EXEC_PIDRET)) {
            npid = r & ~EXEC_PIDRET;
            com = h;
            net = 1;
            comerr = 0;
            break;
        }
        if (r != EXEC_ERR_NOTFOUND) {
            e = r == EXEC_ERR_NOSLOT ? "Es laufen zu viele Programme." : "Zu wenig Speicher.";
            break;
        }
        if (dir) {
            e = cf.type == C_SSH ? "SSH.EXE fehlt." : "TELNET.EXE fehlt.";
            break;
        }
    }
    if (e) {
        DosClose(h);
        err(e);
    }
}

/* Haengt das Programm schon an der Pipe? -> 1 = verbunden */
static BYTE net_wait(void)
{
    static struct fapi_cwait w;
    if (net == 2)
        return 1;
    if (!DosConnectNmPipe(com)) {
        net = 2;
        status(0);
        return 1;
    }
    w.pid = npid;
    if (fapi_call(FAPI_CWAIT, (WORD)&w, CW_NOWAIT, 0) != FAPI_ERR_AGAIN)
        net_end(0);                             /* gestorben, ohne zu oeffnen */
    return 0;
}

static void com_open(void)
{
    static char nm[6] = "COM1";
    WORD h;
    if (NET) {
        net_open();
        menus();
        status(0);
        return;
    }
    com_close();
    vt_fresh();
    nm[3] = (char)('1' + cf.port);
    txn = xoff = 0;
    if (com_set()) {
        h = DosCreate(nm);
        if (FAPI_FAILED(h))
            comerr = h;
        else {
            com = h;
            com_set();                          /* mit offenem Anschluss  */
        }
    }
    status(0);
}

static void send(const BYTE *d, WORD n)
{
    while (n-- && txn < sizeof(tx)) {
        tx[(txi + txn) % sizeof(tx)] = *d++;
        txn++;
    }
}
static void sendc(BYTE c) { send(&c, 1); }
static void sends(const char *s) { send((const BYTE *)s, slen(s)); }

/* ein Stueck aus dem Sendepuffer -> 1 = etwas gesendet */
static BYTE pump_tx(void)
{
    static struct fapi_comcfg c;
    static BYTE b[64];
    WORD n, r;
    if (!txn || !com || (xoff && FLOW == 1 && tmode < T_XSEND))
        return 0;
    if (FLOW == 2 && (FAPI_FAILED(DosComCtl(cf.port, &c, 0)) || !(c.msr & 0x10)))
        return 0;
    /* langsame Leitung: kleine Stuecke, damit das Fenster lebt */
    r = net ? sizeof(b) : cf.baud < 4 ? 4 : cf.baud < 6 ? 16 : sizeof(b);
    for (n = 0; n < r && n < txn; n++)
        b[n] = tx[(txi + n) % sizeof(tx)];
    r = DosWrite(com, b, n);
    if (FAPI_FAILED(r))
        return 0;
    for (n = 0; n < r; n++)                     /* koennte ein Kennwort sein */
        b[n] = tx[(txi + n) % sizeof(tx)] = 0;
    txi = (txi + r) % sizeof(tx);
    txn -= r;
    return r != 0;
}

/* ---- Uebertragung ------------------------------------------------------------ */
static void menus(void)
{
    WORD f = tmode || pq ? MF_GRAYED : MF_ENABLED, i;
    for (i = ID_TSEND; i <= ID_XRECV; i++)
        GuiEnableMenuItem(mtrans, i, com && !(NET && i >= ID_XSEND) ? f : MF_GRAYED);
    f = NET ? MF_GRAYED : MF_ENABLED;           /* nur mit COM-Anschluss  */
    GuiEnableMenuItem(mset, ID_PHONE, f);
    GuiEnableMenuItem(mset, ID_COMM, f);
    GuiEnableMenuItem(mset, ID_MODEM, f);
    GuiEnableMenuItem(mphone, ID_DIAL, com ? f : MF_GRAYED);
    GuiEnableMenuItem(mphone, ID_HANG, com ? f : MF_GRAYED);
    GuiEnableMenuItem(mfile, ID_RECON, com || (NET && !cf.host[0]) ? MF_GRAYED : MF_ENABLED);
    GuiEnableMenuItem(mfile, ID_DISC, com ? MF_ENABLED : MF_GRAYED);
    GuiEnableMenuItem(mtrans, ID_STOP, tmode || pq ? MF_ENABLED : MF_GRAYED);
}

static void t_end(const char *msg)
{
    BYTE x = tmode >= T_XSEND;
    if (fh && FAPI_FAILED(DosClose(fh)) && (tmode == T_TRECV || tmode == T_XRECV))
        msg = "Schreiben nicht m\xF6glich - ist der Datentr\xE4ger voll?";
    fh = 0;
    tmode = T_NONE;
    xtry = 0;
    if (x)
        com_set();                              /* wieder Bits wie gewaehlt */
    menus();
    status(0);
    if (msg)
        GuiMessageBox(hmain, msg, "Terminal", MB_OK | MB_ICONINFORMATION);
}

static BOOL t_file(BYTE mode)
{
    static char f[FAPI_PATHLEN];
    const char *fl = mode == T_TSEND || mode == T_TRECV ? "Texte|*.TXT|Alle Dateien|*.*" : "Alle Dateien|*.*";
    BYTE wr = mode == T_TRECV || mode == T_XRECV;
    const char *b;
    f[0] = 0;
    if (!GuiFileDialog(hmain, wr, mode == T_TSEND ? "Text senden" : mode == T_TRECV ? "Text empfangen" :
                       mode == T_XSEND ? "Datei senden (XMODEM)" : "Datei empfangen (XMODEM)", fl, f, sizeof(f)))
        return 0;
    GuiAnsiToOem(f, ofile);
    fh = wr ? DosCreate(ofile) : DosOpen(ofile);
    if (FAPI_FAILED(fh)) {
        fh = 0;
        err(wr ? "Die Datei l\xE4\xDFt sich nicht anlegen." : "Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen.");
        return 0;
    }
    for (b = f + slen(f); b > f && b[-1] != '\\' && b[-1] != ':'; b--)
        ;
    scopy(tname, b, sizeof(tname));
    tmode = mode;
    tbytes = 0;
    xtry = xcan = xeof = 0;
    tmark = now();
    menus();
    return 1;
}

static WORD crc(const BYTE *d, WORD n)
{
    WORD c = 0, i;
    while (n--) {
        c ^= (WORD)*d++ << 8;
        for (i = 0; i < 8; i++)
            c = (c & 0x8000 ? c << 1 ^ 0x1021 : c << 1) & 0xFFFF;
    }
    return c;
}

#define SOH 1
#define STX 2
#define EOT 4
#define ACK 6
#define NAK 21
#define CAN 24

static void x_block(void)               /* Sender: Block xb schicken      */
{
    WORD i, s;
    static BYTE h[3];
    h[0] = SOH;
    h[1] = xblk;
    h[2] = (BYTE)~xblk;
    send(h, 3);
    send(xb, 128);
    if (xcrc) {
        s = crc(xb, 128);
        sendc((BYTE)(s >> 8));
        sendc((BYTE)s);
    } else {
        for (i = s = 0; i < 128; i++)
            s += xb[i];
        sendc((BYTE)s);
    }
    tmark = now();
}

static void x_abort(const char *msg);
static void x_next(void)
{
    WORD n = DosRead(fh, xb, 128);
    if (FAPI_FAILED(n)) {                       /* nicht als Ende melden  */
        x_abort("Die Datei ist nicht lesbar.");
        return;
    }
    if (!n) {
        xeof = 1;
        sendc(EOT);
        tmark = now();
        return;
    }
    xlen = n;
    while (n < 128)
        xb[n++] = 0x1A;
    xblk++;
    x_block();
}

static void x_abort(const char *msg)
{
    static const BYTE c[5] = { CAN, CAN, CAN, 8, 8 };
    txn = 0;
    send(c, 5);
    while (pump_tx())
        ;
    t_end(msg);
}

static void x_send(BYTE c)              /* Antwort der Gegenseite         */
{
    if (c == CAN) {
        if (++xcan > 1) t_end("Die Gegenstelle hat abgebrochen.");
        return;
    }
    xcan = 0;
    if (!xst) {                                 /* wartet auf den Start   */
        if (c != 'C' && c != NAK)
            return;
        xcrc = c == 'C';
        xst = 1;
        xblk = 0;
        x_next();
        status(0);
        return;
    }
    if (txn)
        return;                                 /* noch beim Senden       */
    if (c == ACK) {
        xtry = 0;
        if (xeof) {
            t_end("Die Datei ist gesendet.");
            return;
        }
        tbytes += xlen;
        x_next();
        if (!(xblk & 7)) status(0);
    } else if (c == NAK) {
        if (++xtry > 10) {
            x_abort("Zu viele Fehler auf der Leitung.");
            return;
        }
        if (xeof) sendc(EOT); else x_block();
        status(0);
    }
}

static void x_nak(void)
{
    xpos = 0;
    tmark = now();
    if (++xtry > 12) {
        x_abort(xst ? "Zu viele Fehler auf der Leitung." : "Die Gegenstelle antwortet nicht.");
        return;
    }
    if (!xst && xtry > 4) xcrc = 0;             /* kann nur die Pruefsumme */
    sendc(!xst && xcrc ? 'C' : NAK);
    status(0);
}

static void x_recv(BYTE c)
{
    WORD i, s, r;
    BYTE ok;
    tmark = now();
    if (!xpos) {
        if (c == CAN) {
            if (++xcan > 1) t_end("Die Gegenstelle hat abgebrochen.");
            return;
        }
        xcan = 0;
        if (c == EOT) {
            sendc(ACK);
            while (pump_tx())
                ;
            t_end("Die Datei ist empfangen.");
            return;
        }
        if (c != SOH && c != STX)
            return;
        xlen = c == STX ? 1024 : 128;
    }
    xb[xpos++] = c;
    if (xpos < xlen + (xcrc ? 5 : 4))
        return;
    if (xcrc)
        ok = crc(xb + 3, xlen) == ((WORD)xb[xlen + 3] << 8 | xb[xlen + 4]);
    else {
        for (i = s = 0; i < xlen; i++)
            s += xb[3 + i];
        ok = (BYTE)s == xb[xlen + 3];
    }
    if (!ok || xb[1] != (BYTE)~xb[2]) {
        x_nak();
        return;
    }
    xpos = 0;
    xst = 1;
    xtry = 0;
    if (xb[1] == (BYTE)(xblk + 1)) {
        r = DosWrite(fh, xb + 3, xlen);
        if (FAPI_FAILED(r) || r != xlen) {
            x_abort("Schreiben nicht m\xF6glich - ist der Datentr\xE4ger voll?");
            return;
        }
        xblk++;
        tbytes += xlen;
        if (!(xblk & 7)) status(0);
    } else if (xb[1] != xblk) {                 /* weder neu noch doppelt */
        x_abort("Reihenfolge der Bl\xF6" "cke gest\xF6rt.");
        return;
    }
    sendc(ACK);
}

static void t_start(BYTE mode)
{
    if (!com || tmode || pq || !t_file(mode))
        return;
    if (mode >= T_XSEND) {
        com_set();                              /* 8 Bit ohne Paritaet    */
        xst = xpos = 0;
        xblk = 0;
        xcrc = 1;
        if (mode == T_XRECV) {
            xtry = 0;
            sendc('C');
        }
    }
    tmark = now();
    status(0);
}

static void t_tick(void)                /* Fristen, Text nachlegen        */
{
    WORD d = now() - tmark, n;
    static BYTE b[128];
    if (tmode == T_TSEND) {
        if (txn < 256) {
            n = DosRead(fh, b, sizeof(b));
            if (FAPI_FAILED(n)) {
                t_end("Die Datei ist nicht lesbar.");
                return;
            }
            if (!n) {
                if (!txn) t_end(0);
                return;
            }
            tbytes += n;
            for (d = 0; d < n; d++) {           /* Zeilenende wie Eingabe */
                if (b[d] == '\n' && !cf.crlf)
                    continue;
                if (b[d] == 0x1A)
                    continue;
                sendc(b[d]);
                if (cf.echo) vt_put(b + d, 1);
            }
            status(0);
        }
    } else if (tmode == T_XRECV && d > (xst || xpos ? 10u : 3u)) {
        x_nak();
    } else if (tmode == T_XSEND && !txn && d > 60)
        x_abort("Die Gegenstelle antwortet nicht.");
}

/* ---- Empfang ------------------------------------------------------------------- */
static void show(const BYTE *b, WORD n)
{
    WORD i;
    for (i = 0; i < n; i++) {
        BYTE c = b[i], esc;
        if ((c == 0x11 || c == 0x13) && FLOW == 1) {
            esc = c == 0x13;
            if (xoff != esc) {
                xoff = esc;
                status(0);
            }
            continue;
        }
        if (!c || c == 0x7F)
            continue;
        if (cf.bits == 7 && !net)
            c &= 0x7F;
        esc = vt_st;                    /* Steuerfolgen und eigene Texte  */
        vt_byte(c);                     /* gehoeren nicht in die Datei    */
        esc |= vt_st | vt_own;
        if (c == '\r' && cf.crlf == 2)
            vt_byte('\n');
        if (tmode == T_TRECV && !esc && (c >= ' ' || c == '\r' || c == '\n' || c == '\t')) {
            static BYTE o[1];
            o[0] = c;
            if (DosWrite(fh, o, 1) != 1) {
                t_end("Schreiben nicht m\xF6glich - ist der Datentr\xE4ger voll?");
                return;
            }
            tbytes++;
        }
    }
}

static void paste_tick(void);
/* -> 1 = es war etwas los */
static BYTE pump(void)
{
    static BYTE b[512], busy;
    WORD n, i, k;
    BYTE any = 0, o = tmode;
    if (!com || busy)
        return 0;
    busy = 1;
    /* net, nicht NET: solange der Dialog offen ist, steht in cf schon die
       neue Art, und die Verbindung ist noch die alte */
    if (net && !net_wait()) {
        busy = 0;
        return 0;
    }
    for (k = 0; k < 8; k++) {
        n = DosRead(com, b, sizeof(b));
        if (net && n != FAPI_ERR_AGAIN && (!n || FAPI_FAILED(n))) {
            net_end(1);
            busy = 0;
            return 1;
        }
        if (FAPI_FAILED(n) || !n)
            break;
        any = 1;
        if (tmode < T_XSEND)
            show(b, n);
        else
            for (i = 0; i < n; i++)
                if (tmode == T_XRECV) x_recv(b[i]);
                else if (tmode == T_XSEND) x_send(b[i]);
        if (n < sizeof(b))
            break;
    }
    if (vt_kn) {                                /* Antworten (DSR, DA)    */
        send(vt_kb, vt_kn);
        vt_kn = 0;
    }
    if (tmode)
        t_tick();
    if (pq)
        paste_tick();
    if (pump_tx())
        any = 1;
    if (any && (tmode < T_XSEND || o < T_XSEND))
        draw(0);
    busy = 0;
    return any;
}

static void second(void)                /* Leitungen fuer die Statuszeile */
{
    static struct fapi_comcfg c;
    static WORD ot;
    BYTE m;
    if (net && tmode == T_TRECV && ot != (WORD)tbytes) {
        ot = (WORD)tbytes;
        status(0);
    }
    if (!com || net || FAPI_FAILED(DosComCtl(cf.port, &c, 0)))
        return;
    m = c.msr & 0xA0;
    if (m != (msr & 0xA0) || (tmode == T_TRECV && ot != (WORD)tbytes)) {
        msr = m;
        ot = (WORD)tbytes;
        status(0);
    }
}

/* ---- Fenster anpassen ------------------------------------------------------------ */
static void size(void)
{
    RECT r;
    GuiGetClientRect(hmain, &r);
    vw = r.right / CW;
    vh = (r.bottom - STH) / CH;
    if (vh > (short)vt_rows) vh = vt_rows;
    if (vh < 1) vh = 1;
    if (vw > 80) vw = 80;
    if (ox > 80 - vw) ox = 80 - vw;
    GuiSetScrollRange(hmain, SB_HORZ, 0, 80 - vw, 0);
    GuiSetScrollPos(hmain, SB_HORZ, ox, 1);
    bars();
}

static void set_rows(void)
{
    WORD y, r = cf.rows25 ? 25 : 24;
    if (r == vt_rows && vt_scr[0])
        return;
    vt_rows = r;
    vt_reset();
    for (y = 0; y < 25; y++)
        vt_clr(y, 0, 80);
}

static void fit(void)
{
    RECT w, c;
    short x = 80 * CW, y = vt_rows * CH + STH, sw = GuiGetSystemMetrics(0), sh = GuiGetSystemMetrics(1);
    GuiGetWindowRect(hmain, &w);
    GuiGetClientRect(hmain, &c);
    x += w.right - w.left - c.right;
    y += w.bottom - w.top - c.bottom;
    if (x > sw) x = sw;
    if (y > sh) y = sh;
    if (w.left + x > sw) w.left = sw - x;
    if (w.top + y > sh) w.top = sh - y;
    GuiSetWindowPos(hmain, 0, w.left, w.top, x, y, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void title(void)
{
    const char *b = file + slen(file);
    static char w[80];
    while (b > file && b[-1] != '\\' && b[-1] != ':')
        b--;
    scopy(w, "Terminal - ", sizeof(w));
    scat(w, *b ? b : conn[0] ? conn : NET && cf.host[0] ? cf.host : "Unbenannt", sizeof(w));
    GuiSetWindowText(hmain, w);
}

/* ---- Einstellungsdatei (.TRM, INI-Format) ------------------------------------------ */
static const struct { const char *key; BYTE *v; BYTE max; } nset[] = {
    { "Port", &cf.port, 8 }, { "Baud", &cf.baud, 9 }, { "Bits", &cf.bits, 8 }, { "Parity", &cf.par, 2 },
    { "Stop2", &cf.stop2, 1 }, { "Flow", &cf.flow, 2 }, { "Rows25", &cf.rows25, 1 }, { "Charset", &cf.cs, 2 },
    { "Echo", &cf.echo, 1 }, { "CRLF", &cf.crlf, 2 }, { "Delete", &cf.del, 1 }, { "Sound", &cf.sound, 1 },
    { "Wrap", &cf.wrap, 1 }, { "Type", &cf.type, 2 } };
static const struct { const char *key; char *v; WORD n; } sset[] = {
    { "Phone", cf.phone, sizeof(cf.phone) }, { "Init", cf.init, sizeof(cf.init) },
    { "Dial", cf.dial, sizeof(cf.dial) }, { "Hangup", cf.hang, sizeof(cf.hang) },
    { "Suffix", cf.suffix, sizeof(cf.suffix) },
    { "Host", cf.host, sizeof(cf.host) }, { "NetPort", cf.nport, sizeof(cf.nport) },
    { "User", cf.user, sizeof(cf.user) } };
#define NMODEM 5                        /* davon im Dialog Modem-Befehle  */
#define NN (sizeof(nset) / sizeof(nset[0]))
#define NS (sizeof(sset) / sizeof(sset[0]))

/* was in der Datei fehlt, bekommt die Vorgabe - nicht, was von der vorigen
   Datei noch dasteht ("Neu" behielt sonst deren Einstellungen) */
static void load(const char *f, const char *sec)
{
    static BYTE def[sizeof(cf)], have;
    WORD i, v;
    for (i = 0; i < sizeof(cf); i++)
        if (have) ((BYTE *)&cf)[i] = def[i]; else def[i] = ((BYTE *)&cf)[i];
    have = 1;
    for (i = 0; i < NN; i++) {
        v = GuiGetProfileInt(f, sec, nset[i].key, *nset[i].v);
        *nset[i].v = (BYTE)(v > nset[i].max ? 0 : v);
    }
    if (cf.bits != 7) cf.bits = 8;
    for (i = 0; i < NS; i++) {
        scopy(line, sset[i].v, sizeof(line));
        GuiGetProfile(f, sec, sset[i].key, line, sset[i].v, sset[i].n);
    }
}

static void store(const char *f, const char *sec)
{
    WORD i;
    static char t[6];
    for (i = 0; i < NN; i++) {
        acc_num(t, *nset[i].v, 0);
        GuiWriteProfile(f, sec, nset[i].key, t);
    }
    for (i = 0; i < NS; i++)
        GuiWriteProfile(f, sec, sset[i].key, sset[i].v);
}

static void apply(BYTE open)             /* open: (neu) verbinden          */
{
    vt_cs = cf.cs;
    vt_awm = cf.wrap;
    set_rows();
    if (open) com_open();
    menus();
    fit();
    size();
    GuiInvalidateRect(hmain, 0, 1);
}

static void open_file(const char *f)
{
    scopy(file, f, sizeof(file));
    conn[0] = 0;
    load(file, "Terminal");
    title();
    apply(1);
}

static BOOL save_file(BYTE as)
{
    static char f[FAPI_PATHLEN];
    WORD h;
    scopy(f, file, sizeof(f));
    if (!as && !f[0] && conn[0]) {              /* gespeicherte Verbindung */
        store(INI, conn);
        return 1;
    }
    if (as || !f[0]) {
        if (!GuiFileDialog(hmain, 1, "Einstellungen speichern", "Terminal|*.TRM|Alle Dateien|*.*", f, sizeof(f)))
            return 0;
    }
    GuiAnsiToOem(f, ofile);
    h = DosCreate(ofile);
    if (FAPI_FAILED(h)) {
        err("Die Datei l\xE4\xDFt sich nicht anlegen.");
        return 0;
    }
    DosClose(h);
    scopy(file, f, sizeof(file));
    conn[0] = 0;
    store(file, "Terminal");
    title();
    return 1;
}

/* ---- Dialoge ------------------------------------------------------------------------- */
static BYTE tpl[1700];
#define RB (BS_AUTORADIOBUTTON)
#define CK (BS_AUTOCHECKBOX | WS_TABSTOP)

static void radio(HWND h, WORD base, WORD n, WORD v)
{
    WORD i;
    for (i = 0; i < n; i++)
        GuiCheckDlgButton(h, base + i, i == v);
}
static BYTE rget(HWND h, WORD base, WORD n)
{
    WORD i;
    for (i = 0; i < n; i++)
        if (GuiIsDlgButtonChecked(h, base + i))
            return (BYTE)i;
    return 0;
}
static void okcancel(struct dlgb *d, short x, short y)
{
    DlgItem(d, x, y, 44, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", "OK");
    DlgItem(d, x, y + 18, 44, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
}

static long commproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD i;
    static char t[6];
    (void)lp;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < 9; i++) {
            scopy(t, "COM", 6);
            acc_num(t + 3, i + 1, 0);
            GuiSendMessageStr(GuiGetDlgItem(h, 60), CB_ADDSTRING, 0, t);
        }
        for (i = 0; i < 10; i++)
            GuiSendMessageStr(GuiGetDlgItem(h, 61), CB_ADDSTRING, 0, baudt[i]);
        GuiSendDlgItemMessage(h, 60, CB_SETCURSEL, cf.port, 0);
        GuiSendDlgItemMessage(h, 61, CB_SETCURSEL, cf.baud, 0);
        radio(h, 20, 2, cf.bits - 7);
        radio(h, 25, 3, cf.par);
        radio(h, 30, 2, cf.stop2);
        radio(h, 35, 3, cf.flow);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK) {
            cf.port = (BYTE)GuiSendDlgItemMessage(h, 60, CB_GETCURSEL, 0, 0);
            cf.baud = (BYTE)GuiSendDlgItemMessage(h, 61, CB_GETCURSEL, 0, 0);
            cf.bits = rget(h, 20, 2) + 7;
            cf.par = rget(h, 25, 3);
            cf.stop2 = rget(h, 30, 2);
            cf.flow = rget(h, 35, 3);
        }
        GuiEndDialog(h, wp == IDOK);
        return 1;
    }
    return 0;
}

static void dlg_comm(void)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 20, 20, 236, 122,
             "Daten\xFC" "bertragung");
    DlgItem(&d, 8, 9, 44, 9, 0xFFFF, SS_LEFT, "STATIC", "&Anschlu\xDF:");
    DlgItem(&d, 54, 7, 50, 90, 60, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 8, 27, 44, 9, 0xFFFF, SS_LEFT, "STATIC", "&Baud:");
    DlgItem(&d, 54, 25, 50, 90, 61, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 114, 4, 60, 38, 0xFFFF, BS_GROUPBOX, "BUTTON", "Datenbits");
    DlgItem(&d, 120, 14, 30, 11, 20, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "&7");
    DlgItem(&d, 120, 26, 30, 11, 21, RB, "BUTTON", "&8");
    DlgItem(&d, 8, 46, 78, 50, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", "Parit\xE4t");
    DlgItem(&d, 14, 57, 66, 11, 25, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "&Keine");
    DlgItem(&d, 14, 69, 66, 11, 26, RB, "BUTTON", "&Gerade");
    DlgItem(&d, 14, 81, 66, 11, 27, RB, "BUTTON", "&Ungerade");
    DlgItem(&d, 92, 46, 56, 50, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", "Stoppbits");
    DlgItem(&d, 98, 57, 40, 11, 30, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "&1");
    DlgItem(&d, 98, 69, 40, 11, 31, RB, "BUTTON", "&2");
    DlgItem(&d, 154, 46, 76, 50, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", "Protokoll");
    DlgItem(&d, 160, 57, 66, 11, 35, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "K&eines");
    DlgItem(&d, 160, 69, 66, 11, 36, RB, "BUTTON", "&Xon/Xoff");
    DlgItem(&d, 160, 81, 66, 11, 37, RB, "BUTTON", "&RTS/CTS");
    okcancel(&d, 184, 6);
    if (GuiDialogBox(tpl, d.n, hmain, commproc, 0))
        apply(1);
}

static long termproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        radio(h, 20, 2, cf.rows25);
        radio(h, 25, 3, cf.cs);
        radio(h, 30, 3, cf.crlf);
        GuiCheckDlgButton(h, 40, cf.echo);
        GuiCheckDlgButton(h, 41, cf.wrap);
        GuiCheckDlgButton(h, 42, cf.sound);
        GuiCheckDlgButton(h, 43, cf.del);
        if (NET && com)                         /* der Server kennt die Groesse schon */
            for (wp = 20; wp < 22; wp++)
                GuiEnableWindow(GuiGetDlgItem(h, wp), 0);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK) {
            cf.rows25 = rget(h, 20, 2);
            cf.cs = rget(h, 25, 3);
            cf.crlf = rget(h, 30, 3);
            cf.echo = GuiIsDlgButtonChecked(h, 40) != 0;
            cf.wrap = GuiIsDlgButtonChecked(h, 41) != 0;
            cf.sound = GuiIsDlgButtonChecked(h, 42) != 0;
            cf.del = GuiIsDlgButtonChecked(h, 43) != 0;
        }
        GuiEndDialog(h, wp == IDOK);
        return 1;
    }
    return 0;
}

static void dlg_term(void)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 20, 16, 260, 146,
             "Terminal-Einstellungen");
    DlgItem(&d, 8, 4, 92, 38, 0xFFFF, BS_GROUPBOX, "BUTTON", "Bildschirm");
    DlgItem(&d, 14, 14, 82, 11, 20, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "2&4 Zeilen");
    DlgItem(&d, 14, 26, 82, 11, 21, RB, "BUTTON", "2&5 Zeilen");
    DlgItem(&d, 106, 4, 94, 50, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", "Zeichensatz");
    DlgItem(&d, 112, 14, 84, 11, 25, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "UTF-&8");
    DlgItem(&d, 112, 26, 84, 11, 26, RB, "BUTTON", "&IBM (CP437)");
    DlgItem(&d, 112, 38, 84, 11, 27, RB, "BUTTON", "ISO &Latin-1");
    DlgItem(&d, 8, 58, 192, 26, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", "Zeilenvorschub erg\xE4nzen");
    DlgItem(&d, 14, 69, 40, 11, 30, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "&Nein");
    DlgItem(&d, 60, 69, 64, 11, 31, RB, "BUTTON", "Beim &Senden");
    DlgItem(&d, 128, 69, 70, 11, 32, RB, "BUTTON", "Beim &Empfang");
    DlgItem(&d, 8, 92, 200, 11, 40, CK | WS_GROUP, "BUTTON", "&Eingaben selbst anzeigen (Echo)");
    DlgItem(&d, 8, 105, 200, 11, 41, CK, "BUTTON", "Lange &Zeilen umbrechen");
    DlgItem(&d, 8, 118, 200, 11, 42, CK, "BUTTON", "S&ignalton");
    DlgItem(&d, 8, 131, 240, 11, 43, CK, "BUTTON", "&R\xFC" "cktaste sendet Entf (127)");
    okcancel(&d, 208, 6);
    if (GuiDialogBox(tpl, d.n, hmain, termproc, 0))
        apply(0);
}

static long modproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD i;
    (void)lp;
    if (m == WM_INITDIALOG) {
        for (i = 1; i < NMODEM; i++) {
            GuiSendDlgItemMessage(h, 20 + i, EM_LIMITTEXT, sset[i].n - 1, 0);
            GuiSetDlgItemText(h, 20 + i, sset[i].v);
        }
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK)
            for (i = 1; i < NMODEM; i++)
                GuiGetDlgItemText(h, 20 + i, sset[i].v, sset[i].n);
        GuiEndDialog(h, wp == IDOK);
        return 1;
    }
    return 0;
}

static void dlg_modem(void)
{
    struct dlgb d;
    static const char *const t[4] = { "&Einrichten:", "&W\xE4hlen:", "&Auflegen:", "&Nach der Nummer:" };
    WORD i;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 20, 20, 236, 78, "Modem-Befehle");
    for (i = 0; i < 4; i++) {
        DlgItem(&d, 8, 9 + i * 17, 70, 9, 0xFFFF, SS_LEFT, "STATIC", t[i]);
        DlgItem(&d, 80, 7 + i * 17, 98, 13, 21 + i, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    }
    okcancel(&d, 184, 6);
    GuiDialogBox(tpl, d.n, hmain, modproc, 0);
}

static BOOL dlg_phone(void)
{
    static char t[60];
    scopy(t, cf.phone, sizeof(t));
    if (!GuiInputBox(hmain, "Telefonnummer", "&W\xE4hlen:", t, sizeof(t)))
        return 0;
    scopy(cf.phone, t, sizeof(cf.phone));
    return 1;
}

/* ---- Verbindung waehlen --------------------------------------------------------------- */
/* Der Dialog arbeitet auf cf; Abbrechen stellt es wieder her */
static char ckeys[1024];                /* Namen, je mit Null             */

static void c_list(HWND h)
{
    char *k;
    WORD i, n = 0;
    GuiSendDlgItemMessage(h, 60, LB_RESETCONTENT, 0, 0);
    GuiGetProfile(INI, "Connections", 0, "", ckeys, sizeof(ckeys) - 1);
    for (k = ckeys; *k; k += slen(k) + 1)
        GuiSendMessageStr(GuiGetDlgItem(h, 60), LB_ADDSTRING, 0, k);
    n = (WORD)GuiSendDlgItemMessage(h, 60, LB_GETCOUNT, 0, 0);
    for (i = 0; i < n; i++) {                   /* sortiert: Lage suchen  */
        GuiSendMessageBuf(GuiGetDlgItem(h, 60), LB_GETTEXT, i, line, 40, 1);
        if (same_full(line, conn))
            GuiSendDlgItemMessage(h, 60, LB_SETCURSEL, i, 0);
    }
}

static void c_show(HWND h)              /* was zur Art passt, ist waehlbar */
{
    WORD i;
    for (i = 61; i <= 62; i++)
        GuiEnableWindow(GuiGetDlgItem(h, i), !NET);
    GuiEnableWindow(GuiGetDlgItem(h, 63), NET);
    GuiEnableWindow(GuiGetDlgItem(h, 64), NET);
    GuiEnableWindow(GuiGetDlgItem(h, 65), cf.type == C_SSH);
}

static void c_put(HWND h)
{
    radio(h, 20, 3, cf.type);
    GuiSendDlgItemMessage(h, 61, CB_SETCURSEL, cf.port, 0);
    GuiSendDlgItemMessage(h, 62, CB_SETCURSEL, cf.baud, 0);
    GuiSetDlgItemText(h, 63, cf.host);
    GuiSetDlgItemText(h, 64, cf.nport[0] ? cf.nport : cf.type == C_TEL ? "23" : "22");
    GuiSetDlgItemText(h, 65, cf.user);
    GuiSetDlgItemText(h, 66, conn);
    c_show(h);
}

static void trim(char *s)               /* Leerzeichen heraus             */
{
    char *d = s;
    for (; *s; s++)
        if (*s != ' ')
            *d++ = *s;
    *d = 0;
}

static BOOL c_get(HWND h)               /* 0 = Angabe fehlt               */
{
    char *p, *q;
    DWORD v = 0;
    cf.port = (BYTE)GuiSendDlgItemMessage(h, 61, CB_GETCURSEL, 0, 0);
    cf.baud = (BYTE)GuiSendDlgItemMessage(h, 62, CB_GETCURSEL, 0, 0);
    if (!NET)
        return 1;
    GuiGetDlgItemText(h, 63, line, sizeof(cf.host) + sizeof(cf.user) - 1);
    trim(line);
    GuiGetDlgItemText(h, 64, cf.nport, sizeof(cf.nport));
    trim(cf.nport);
    GuiGetDlgItemText(h, 65, cf.user, sizeof(cf.user));
    trim(cf.user);
    p = line;
    for (q = line; *q; q++)
        if (*q == '@') {                        /* benutzer@rechner       */
            *q = 0;
            scopy(cf.user, line, sizeof(cf.user));
            p = q + 1;
            break;
        }
    scopy(cf.host, p, sizeof(cf.host));
    for (q = cf.nport; *q >= '0' && *q <= '9'; q++)
        v = v * 10 + (WORD)(*q - '0');
    if (!cf.host[0] || cf.host[0] == '-' || cf.host[0] == '/' || cf.user[0] == '-') {
        GuiMessageBox(h, "Bitte den Namen oder die Adresse des Rechners angeben.", "Terminal", MB_OK | MB_ICONEXCLAMATION);
        GuiSetFocus(GuiGetDlgItem(h, 63));
        return 0;
    }
    if (*q || v > 65535UL || (cf.nport[0] && !v)) {
        GuiMessageBox(h, "Der Port ist eine Zahl von 1 bis 65535.", "Terminal", MB_OK | MB_ICONEXCLAMATION);
        GuiSetFocus(GuiGetDlgItem(h, 64));
        return 0;
    }
    if (v == (cf.type == C_SSH ? 22 : 23))
        cf.nport[0] = 0;
    return 1;
}

static void c_name(HWND h)              /* Eintrag der Liste -> line      */
{
    long i = GuiSendDlgItemMessage(h, 60, LB_GETCURSEL, 0, 0);
    line[0] = 0;
    if (i >= 0)
        GuiSendMessageBuf(GuiGetDlgItem(h, 60), LB_GETTEXT, (WORD)i, line, 40, 1);
}

static long connproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD i;
    BYTE o;
    static char t[40];
    if (m == WM_INITDIALOG) {
        for (i = 0; i < 9; i++) {
            scopy(t, "COM", 6);
            acc_num(t + 3, i + 1, 0);
            GuiSendMessageStr(GuiGetDlgItem(h, 61), CB_ADDSTRING, 0, t);
        }
        for (i = 0; i < 10; i++)
            GuiSendMessageStr(GuiGetDlgItem(h, 62), CB_ADDSTRING, 0, baudt[i]);
        GuiSendDlgItemMessage(h, 63, EM_LIMITTEXT, sizeof(cf.host) + sizeof(cf.user) - 2, 0);
        GuiSendDlgItemMessage(h, 64, EM_LIMITTEXT, 5, 0);
        GuiSendDlgItemMessage(h, 65, EM_LIMITTEXT, sizeof(cf.user) - 1, 0);
        GuiSendDlgItemMessage(h, 66, EM_LIMITTEXT, sizeof(conn) - 1, 0);
        c_list(h);
        c_put(h);
        if (NET) {
            GuiSetFocus(GuiGetDlgItem(h, 63));
            return 0;
        }
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    switch (wp) {
    case 20:
    case 21:
    case 22:
        o = cf.type;
        cf.type = (BYTE)(wp - 20);
        if (cf.type == o)
            return 1;
        GuiGetDlgItemText(h, 64, t, 8);
        if (!t[0] || same(t, "22") || same(t, "23"))
            GuiSetDlgItemText(h, 64, cf.type == C_TEL ? "23" : "22");
        if (!o != !cf.type) {                   /* passende Vorgaben      */
            cf.cs = !NET;                       /* UTF-8 bzw. CP437       */
            cf.del = NET;
            cf.echo = cf.crlf = 0;
        }
        c_show(h);
        return 1;
    case 60:
        if (HIWORD(lp) != LBN_SELCHANGE && HIWORD(lp) != LBN_DBLCLK)
            return 0;
        c_name(h);
        if (!line[0])
            return 1;
        scopy(conn, line, sizeof(conn));
        load(INI, conn);
        c_put(h);
        if (HIWORD(lp) == LBN_DBLCLK)
            GuiPostMessage(h, WM_COMMAND, IDOK, 0);
        return 1;
    case 67:                                    /* Speichern              */
        if (!c_get(h))
            return 1;
        GuiGetDlgItemText(h, 66, t, sizeof(conn));
        for (i = 0; t[i]; i++)
            if (t[i] == '=' || t[i] == '[' || t[i] == ']' || t[i] == ';') t[i] = '-';
        while (i && t[i - 1] == ' ')
            t[--i] = 0;
        if (!skip(t)[0])
            scopy(t, NET ? cf.host : "COM", sizeof(conn));
        if (same(t, "Connections"))
            t[0] = '-';
        if (!GuiWriteProfile(INI, "Connections", skip(t), "1")) {
            GuiMessageBox(h, "Die Verbindung l\xE4\xDFt sich nicht speichern.", "Terminal", MB_OK | MB_ICONEXCLAMATION);
            return 1;
        }
        scopy(conn, skip(t), sizeof(conn));
        store(INI, conn);
        GuiSetDlgItemText(h, 66, conn);
        c_list(h);
        return 1;
    case 68:                                    /* Loeschen               */
        c_name(h);
        if (!line[0])
            return 1;
        scopy(t, line, sizeof(t));
        scat(line, "\r\n\r\nDiese Verbindung l\xF6schen?", sizeof(line));
        if (GuiMessageBox(h, line, "Terminal", MB_YESNO | MB_ICONQUESTION) != IDYES)
            return 1;
        GuiWriteProfile(INI, "Connections", t, 0);
        GuiWriteProfile(INI, t, 0, 0);
        conn[0] = 0;
        GuiSetDlgItemText(h, 66, conn);
        c_list(h);
        return 1;
    case IDOK:
        if (!c_get(h))
            return 1;
        /* anderer Rechner als gespeichert: "Datei/Speichern" soll den
           Eintrag nicht still ueberschreiben */
        if (conn[0]) {
            GuiGetProfile(INI, conn, "Host", "", line, sizeof(cf.host));
            if (!same_full(line, cf.host) || GuiGetProfileInt(INI, conn, "Type", 0) != cf.type)
                conn[0] = 0;
        }
        /* fallthrough */
    case IDCANCEL:
        GuiEndDialog(h, wp == IDOK);
        return 1;
    }
    return 0;
}

static BOOL dlg_conn(void)
{
    static BYTE old[sizeof(cf)];
    static char oc[sizeof(conn)];
    struct dlgb d;
    WORD i;
    for (i = 0; i < sizeof(cf); i++)
        old[i] = ((BYTE *)&cf)[i];
    scopy(oc, conn, sizeof(oc));
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 16, 14, 286, 148, "Verbindung");
    DlgItem(&d, 6, 4, 100, 9, 0xFFFF, SS_LEFT, "STATIC", "&Gespeichert:");
    DlgItem(&d, 6, 14, 100, 92, 60, LBS_STANDARD | WS_TABSTOP, "LISTBOX", "");
    DlgItem(&d, 6, 111, 24, 9, 0xFFFF, SS_LEFT, "STATIC", "Na&me:");
    DlgItem(&d, 32, 109, 74, 13, 66, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 6, 127, 48, 14, 67, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Speichern");
    DlgItem(&d, 58, 127, 48, 14, 68, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&L\xF6schen");
    DlgItem(&d, 114, 4, 166, 28, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", "Verbinden \xFC" "ber");
    DlgItem(&d, 120, 16, 66, 11, 20, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "&COM-Anschlu\xDF");
    DlgItem(&d, 192, 16, 34, 11, 21, RB, "BUTTON", "SS&H");
    DlgItem(&d, 230, 16, 44, 11, 22, RB, "BUTTON", "&Telnet");
    DlgItem(&d, 114, 41, 42, 9, 0xFFFF, SS_LEFT | WS_GROUP, "STATIC", "&Rechner:");
    DlgItem(&d, 158, 39, 122, 13, 63, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 114, 58, 42, 9, 0xFFFF, SS_LEFT, "STATIC", "&Port:");
    DlgItem(&d, 158, 56, 32, 13, 64, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 114, 75, 42, 9, 0xFFFF, SS_LEFT, "STATIC", "&Benutzer:");
    DlgItem(&d, 158, 73, 122, 13, 65, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 114, 98, 42, 9, 0xFFFF, SS_LEFT, "STATIC", "S&eriell:");
    DlgItem(&d, 158, 96, 48, 80, 61, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 212, 98, 20, 9, 0xFFFF, SS_LEFT, "STATIC", "Ba&ud:");
    DlgItem(&d, 234, 96, 46, 80, 62, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 170, 127, 52, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", "&Verbinden");
    DlgItem(&d, 228, 127, 52, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    if (GuiDialogBox(tpl, d.n, hmain, connproc, 0) > 0)
        return 1;
    for (i = 0; i < sizeof(cf); i++)
        ((BYTE *)&cf)[i] = old[i];
    scopy(conn, oc, sizeof(conn));
    return 0;
}

static BOOL quit_ok(void);
static void connect(void)
{
    if (quit_ok() && dlg_conn()) {
        if (tmode) t_end(0);
        file[0] = 0;
        title();
        apply(1);
    }
}

/* ---- Zwischenablage ------------------------------------------------------------------- */
static void copy(void)
{
    short ya = sy0, xa = sx0, yb = sy1, xb_ = sx1, y, x, n;
    WORD k = 0, seg;
    VTCELL __far *p;
    char __far *d;
    if (!sel)
        return;
    if (ya > yb || (ya == yb && xa > xb_)) {
        ya = sy1; xa = sx1; yb = sy0; xb_ = sx0;
    }
    seg = DosAllocSeg((WORD)(yb - ya + 1) * 82 + 1);
    if (FAPI_FAILED(seg))
        return;
    d = (char __far *)MK_FP(seg, 0);
    for (y = ya; y <= yb; y++) {
        p = lineptr(y);
        n = y == yb ? xb_ : 80;
        for (x = n; x > (y == ya ? xa : 0) && (BYTE)p[x - 1] == ' '; x--)
            ;
        n = x;
        for (x = y == ya ? xa : 0; x < n; x++)
            d[k++] = (char)p[x];
        if (y < yb) {
            d[k++] = '\r';
            d[k++] = '\n';
        }
    }
    d[k++] = 0;
    if (GuiOpenClipboard(hmain)) {
        GuiEmptyClipboard();
        GuiSetClipboardData(CF_OEMTEXT, d, k);
        GuiCloseClipboard();
    }
    DosFreeSeg(seg);
}

#ifdef FAPI32                           /* 7.x: Auswahl oder alles drucken */
#include "../kernel7/print/prn.h"
static short pr_y, pr_e;
static int pr_next(char *b, int max)
{
    VTCELL __far *p;
    short x, n;
    if (pr_y > pr_e)
        return -1;
    p = lineptr(pr_y++);
    for (n = 80; n && ((BYTE)p[n - 1] == ' ' || !(BYTE)p[n - 1]); n--)
        ;
    n = n < max ? n : max;
    for (x = 0; x < n; x++)
        b[x] = (BYTE)p[x] ? (char)p[x] : ' ';
    return n;
}
static void print(void)
{
    VTCELL __far *p;
    short x;
    pr_y = sel ? (sy0 < sy1 ? sy0 : sy1) : 0;
    pr_e = sel ? (sy0 < sy1 ? sy1 : sy0) : total() - 1;
    for (; pr_e > pr_y; pr_e--) {       /* leere am Ende nicht            */
        p = lineptr(pr_e);
        for (x = 0; x < 80 && ((BYTE)p[x] == ' ' || !(BYTE)p[x]); x++)
            ;
        if (x < 80)
            break;
    }
    if (!prn_text(NET && cf.host[0] ? cf.host : "Terminal", 0, pr_next))
        err("Drucken geht nicht: Kein Drucker am Anschluss oder kein Platz auf der Platte.");
}
#endif

static BYTE to_line(BYTE a)             /* ANSI-Zeichen -> Gegenseite, in vt_kb */
{
    static char s[2], o[2];
    s[0] = (char)a;
    vt_kn = 0;
    if (a < 0x80 || cf.cs == 2) {
        vt_kb[0] = a;
        vt_kn = 1;
        return 1;
    }
    GuiAnsiToOem(s, o);
    if (cf.cs == 1) {
        vt_kb[0] = (BYTE)o[0];
        vt_kn = 1;
    } else
        vt_key((BYTE)o[0] | 0x100);
    return 1;
}

static void key_out(void)               /* vt_kb senden, ggf. anzeigen    */
{
    WORD n = vt_kn;
    static BYTE k[64];
    WORD i;
    for (i = 0; i < n; i++)
        k[i] = vt_kb[i];
    vt_kn = 0;
    if (!com)
        return;
    send(k, n);
    if (n && k[n - 1] == '\r' && cf.crlf == 1) {
        sendc('\n');
        k[n++] = '\n';
    }
    if (cf.echo && k[0] != 27) {
        vt_put(k, n);
        if (k[n - 1] == '\r') vt_byte('\n');
        draw(0);
    }
}

/* Das Eingefuegte wartet in einem eigenen Segment und geht stueckweise
   hinaus, damit auch bei angehaltener Leitung (XOFF, CTS) nichts verloren
   geht und das Fenster lebt; Esc bzw. "Beenden" bricht ab */
static void paste_tick(void)
{
    BYTE __far *p = (BYTE __far *)MK_FP(pq, 0);
    WORD k;
    for (k = 0; k < 128 && txn < 256; k++) {
        if (pqo >= pqn || !p[pqo]) {
            paste_end();
            return;
        }
        if (p[pqo] != '\n') {
            to_line(p[pqo]);
            key_out();
        }
        pqo++;
    }
}

static void paste(void)
{
    static char b[512];
    DWORD len;
    WORD n, i;
    BYTE __far *p;
    const char *e = 0;
    if (!com || pq || (tmode && tmode != T_TRECV) || !GuiOpenClipboard(hmain))
        return;
    len = GuiGetClipboardSize(CF_TEXT);
    if (len > 60000UL)
        e = "Der Text ist zu lang (h\xF6" "chstens 60.000 Zeichen).";
    else if (len) {
        pq = DosAllocSeg((WORD)len);
        if (FAPI_FAILED(pq)) {
            pq = 0;
            e = "Zu wenig Speicher.";
        }
        p = (BYTE __far *)MK_FP(pq, 0);
        for (pqn = pqo = 0; pq && pqn < (WORD)len; pqn += n) {
            n = GuiGetClipboardData(CF_TEXT, pqn, b, sizeof(b));
            if (!n)
                break;
            if (n > (WORD)len - pqn)
                n = (WORD)len - pqn;
            for (i = 0; i < n; i++)
                p[pqn + i] = b[i];
        }
    }
    GuiCloseClipboard();
    menus();
    if (e)
        err(e);
}

/* ---- Eingaben ------------------------------------------------------------------------- */
static void bottom(void)
{
    if (back || sel) {
        back = 0;
        sel = 0;
        bars();
        draw(0);
    }
}

static BOOL key(WORD vk)
{
    static const BYTE vks[] = { VK_UP, VK_DOWN, VK_RIGHT, VK_LEFT, VK_HOME, VK_END, 0x2D, VK_DELETE,
                                VK_PRIOR, VK_NEXT };
    static const BYTE scs[] = { 0x48, 0x50, 0x4D, 0x4B, 0x47, 0x4F, 0x52, 0x53, 0x49, 0x51 };
    WORD i;
    BYTE sh = GuiGetKeyState(VK_SHIFT) < 0, ct = GuiGetKeyState(VK_CONTROL) < 0;
    if (sh && (vk == VK_PRIOR || vk == VK_NEXT)) {
        GuiSendMessage(hmain, WM_VSCROLL, vk == VK_PRIOR ? SB_PAGEUP : SB_PAGEDOWN, 0);
        return 1;
    }
    if (vk == 0x2D && (sh || ct)) {
        GuiPostMessage(hmain, WM_COMMAND, sh ? ID_PASTE : ID_COPY, 0);
        return 1;
    }
    for (i = 0; i < sizeof(vks); i++)
        if (vk == vks[i]) {
            vt_key((WORD)scs[i] << 8);
            break;
        }
    if (vk >= VK_F1 && vk < VK_F1 + 10)
        vt_key((WORD)(0x3B + vk - VK_F1) << 8);
    if (!vt_kn)
        return 0;
    bottom();
    key_out();
    return 1;
}

static void vscroll(WORD code, WORD pos)
{
    WORD m = total() > (WORD)vh ? total() - vh : 0, f = first();
    switch (code) {
    case SB_LINEUP: if (f) f--; break;
    case SB_LINEDOWN: if (f < m) f++; break;
    case SB_PAGEUP: f = f > (WORD)vh ? f - vh + 1 : 0; break;
    case SB_PAGEDOWN: f = f + vh - 1 > m ? m : f + vh - 1; break;
    case SB_THUMBPOSITION:
    case SB_THUMBTRACK: f = pos > m ? m : pos; break;
    default: return;
    }
    back = m - f;
    GuiSetScrollPos(hmain, SB_VERT, m ? f : 1, 1);
    draw(0);
}

static void mpos(DWORD lp, short *x, short *y)
{
    short a = ((short)LOWORD(lp) + CW / 2) / CW + ox, b = (short)HIWORD(lp) / CH;
    if ((short)HIWORD(lp) < 0) b = 0;
    if (b >= vh) b = vh - 1;
    if (a < 0) a = 0;
    if (a > 80) a = 80;
    *x = a;
    *y = (short)first() + b;
}

static BOOL quit_ok(void)
{
    if (net == 2 && !tmode)
        return GuiMessageBox(hmain, "Die Verbindung trennen?", "Terminal", MB_YESNO | MB_ICONQUESTION) == IDYES;
    return !tmode || GuiMessageBox(hmain, "Die \xDC" "bertragung abbrechen?", "Terminal",
                                   MB_YESNO | MB_ICONQUESTION) == IDYES;
}

static void command(WORD id)
{
    static char f[FAPI_PATHLEN];
    switch (id) {
    case ID_NEW:
        if (tmode || !quit_ok()) return;
        com_close();
        file[0] = conn[0] = 0;
        load("WIN.INI", "Terminal");
        title();
        apply(0);
        connect();
        break;
    case ID_CONN: connect(); break;
    case ID_RECON: if (!com) com_open(); menus(); break;
    case ID_DISC:
        if (!com || (tmode && !quit_ok())) break;
        if (tmode) t_end(0);
        if (NET) net_end(1);
        else {
            com_close();
            comerr = 0;
            menus();
            status(0);
            draw(0);
        }
        break;
    case ID_OPEN:
        f[0] = 0;
        if (!tmode && quit_ok() && GuiFileDialog(hmain, 0, "\xD6" "ffnen", "Terminal|*.TRM|Alle Dateien|*.*", f, sizeof(f)))
            open_file(f);
        break;
    case ID_SAVE: save_file(0); break;
    case ID_SAVEAS: save_file(1); break;
#ifdef FAPI32
    case ID_PRINT: print(); break;
#endif
    case ID_EXIT: GuiPostMessage(hmain, WM_CLOSE, 0, 0); break;
    case ID_COPY: copy(); break;
    case ID_PASTE: bottom(); paste(); break;
    case ID_ALL:
        sx0 = sy0 = 0;
        sx1 = 80;
        sy1 = total() - 1;
        sel = 1;
        draw(0);
        break;
    case ID_CLR:
        hist_n = back = 0;
        vt_reset();
        for (id = 0; id < vt_rows; id++)
            vt_clr(id, 0, 80);
        vt_awm = cf.wrap;
        sel = 0;
        bars();
        draw(0);
        break;
    case ID_TERM: if (!tmode) dlg_term(); break;
    case ID_COMM: if (!tmode) dlg_comm(); break;
    case ID_MODEM: dlg_modem(); break;
    case ID_PHONE: dlg_phone(); break;
    case ID_DIAL:
        if (!com || tmode || (!cf.phone[0] && !dlg_phone()) || !cf.phone[0])
            return;
        if (cf.init[0]) {
            sends(cf.init);
            sendc('\r');
            while (pump_tx())
                ;
            DosSleep(600);
        }
        sends(cf.dial);
        sends(cf.phone);
        sends(cf.suffix);
        sendc('\r');
        break;
    case ID_HANG:
        if (!com || tmode)
            return;
        DosSleep(1100);                         /* Pause vor und nach +++ */
        sends("+++");
        while (pump_tx())
            ;
        DosSleep(1100);
        sends(cf.hang);
        sendc('\r');
        break;
    case ID_TSEND: t_start(T_TSEND); break;
    case ID_TRECV: t_start(T_TRECV); break;
    case ID_XSEND: t_start(T_XSEND); break;
    case ID_XRECV: t_start(T_XRECV); break;
    case ID_STOP:
        if (pq) { txn = 0; paste_end(); }
        else if (tmode >= T_XSEND) x_abort(0);
        else if (tmode) { txn = 0; t_end(0); }
        break;
    case ID_INFO:
        GuiAbout(hmain, "Terminal", "COM, SSH, Telnet, VT100, XMODEM", GuiExtractIcon("TERMINAL.EXE", 0));
        break;
    }
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        paint(dc, &ps.rcPaint);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_SIZE:
        if (h == hmain && !GuiIsIconic(h)) {
            size();
            GuiInvalidateRect(h, 0, 1);
        }
        return 0;
    case WM_TIMER:                              /* auch, wenn ein Dialog offen ist */
        pump();
        if (++tick % 4 == 0) second();
        return 0;
    case WM_KEYDOWN:
        if ((tmode || pq) && wp == VK_ESCAPE) {
            command(ID_STOP);
            return 0;
        }
        if (key(wp))
            return 0;
        break;
    case WM_CHAR:
        if (tmode && tmode != T_TRECV)
            return 0;
        bottom();
        if (!com) {                             /* getrennt               */
            if (NET && wp == '\r') command(ID_RECON);
            return 0;
        }
        if (wp == 8 && cf.del) wp = 0x7F;
        to_line((BYTE)wp);
        key_out();
        return 0;
    case WM_VSCROLL:
        vscroll(wp, LOWORD(lp));
        return 0;
    case WM_HSCROLL: {
        short x = ox;
        if (wp == SB_LINEUP) x--;
        else if (wp == SB_LINEDOWN) x++;
        else if (wp == SB_PAGEUP) x -= 20;
        else if (wp == SB_PAGEDOWN) x += 20;
        else if (wp == SB_THUMBPOSITION || wp == SB_THUMBTRACK) x = (short)LOWORD(lp);
        if (x > 80 - vw) x = 80 - vw;
        if (x < 0) x = 0;
        if (x != ox) {
            ox = x;
            GuiSetScrollPos(h, SB_HORZ, ox, 1);
            GuiInvalidateRect(h, 0, 0);
        }
        return 0;
    }
    case WM_CONTEXTMENU:
        GuiContextMenu(h, 1, lp);
        return 0;
    case WM_LBUTTONDOWN:
        mpos(lp, &sx0, &sy0);
        sx1 = sx0;
        sy1 = sy0;
        if (sel) {
            sel = 0;
            draw(0);
        }
        seldrag = 1;
        GuiSetCapture(h);
        return 0;
    case WM_MOUSEMOVE:
        if (seldrag) {
            short x, y;
            mpos(lp, &x, &y);
            if (x != sx1 || y != sy1) {
                sx1 = x;
                sy1 = y;
                sel = sx0 != sx1 || sy0 != sy1;
                draw(0);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (seldrag) {
            seldrag = 0;
            GuiReleaseCapture();
        }
        return 0;
    case WM_INITMENUPOPUP:
        if (wp == medit) {
            GuiEnableMenuItem(medit, ID_COPY, sel ? MF_ENABLED : MF_GRAYED);
            GuiEnableMenuItem(medit, ID_PASTE, com && !pq && (!tmode || tmode == T_TRECV) && GuiIsClipboardFormatAvailable(CF_TEXT) ? MF_ENABLED : MF_GRAYED);
        }
        return 0;
    case WM_COMMAND:
        command(wp);
        return 0;
    case WM_QUERYENDSESSION:
        return net == 2 || quit_ok();           /* SSH haelt das Ende nicht auf */
    case WM_CLOSE:
        if (!quit_ok())
            return 0;
        if (tmode) command(ID_STOP);
        break;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        if (!file[0]) store("WIN.INI", "Terminal");         /* naechstes Mal wie zuletzt */
        com_close();
        running = 0;
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static HMENU popup(HMENU mb, const char *name)
{
    HMENU m = GuiCreatePopupMenu();
    GuiAppendMenu(mb, MF_POPUP, m, name);
    return m;
}
#define MI(m, id, t) GuiAppendMenu(m, MF_STRING, id, t)
#define MS(m) GuiAppendMenu(m, MF_SEPARATOR, 0, 0)

void main(void)
{
    static char args[FAPI_ARGLEN], a1[128];
    HMENU mb, m;
    MSG msg;
    WORD idle = 0;
    if (!GuiInit("TERMINAL")) {
        puts("TERMINAL l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    hist = DosAllocSeg(HIST * 160U);
    vt_sel = DosAllocSeg(25 * 160);
    if (FAPI_FAILED(hist) || FAPI_FAILED(vt_sel)) {
        err("Zu wenig Speicher.");
        DosExit(1);
    }
    vt_scr = (VTCELL __far *)MK_FP(vt_sel, 0);
    load("WIN.INI", "Terminal");
    DosGetArgs(args);
    if (*skip(args) == '"')
        word(skip(args), a1, sizeof(a1));
    else                                /* ein Name, auch mit Leerzeichen */
        scopy(a1, skip(args), sizeof(a1));
    vt_rows = 0;
    set_rows();
    oem = GuiGetStockObject(OEM_FIXED_FONT);
    GuiRegisterClass("Terminal", mainproc, 0, 0, 0, 0);
    mb = GuiCreateMenu();
    m = mfile = popup(mb, "&Datei");
    MI(m, ID_CONN, "&Verbindung...");
    MI(m, ID_RECON, "Ne&u verbinden");
    MI(m, ID_DISC, "&Trennen");
    MS(m);
    MI(m, ID_NEW, "&Neu");
    MI(m, ID_OPEN, "&\xD6" "ffnen...");
    MI(m, ID_SAVE, "&Speichern");
    MI(m, ID_SAVEAS, "Speichern unte&r...");
#ifdef FAPI32
    MI(m, ID_PRINT, "&Drucken");
#endif
    MS(m);
    MI(m, ID_EXIT, "&Beenden");
    m = medit = popup(mb, "&Bearbeiten");
    MI(m, ID_COPY, "&Kopieren\tStrg+Einfg");
    MI(m, ID_PASTE, "&Einf\xFCgen\tUmschalt+Einfg");
    MI(m, ID_ALL, "&Alles markieren");
    MS(m);
    MI(m, ID_CLR, "&Bildschirm l\xF6schen");
    m = mset = popup(mb, "&Einstellungen");
    MI(m, ID_PHONE, "Telefon&nummer...");
    MI(m, ID_TERM, "&Terminal...");
    MI(m, ID_COMM, "&Daten\xFC" "bertragung...");
    MI(m, ID_MODEM, "&Modem-Befehle...");
    m = mphone = popup(mb, "&Telefon");
    MI(m, ID_DIAL, "&W\xE4hlen");
    MI(m, ID_HANG, "&Auflegen");
    m = mtrans = popup(mb, "&\xDC" "bertragung");
    MI(m, ID_TSEND, "Text &senden...");
    MI(m, ID_TRECV, "Text &empfangen...");
    MS(m);
    MI(m, ID_XSEND, "&Datei senden (XMODEM)...");
    MI(m, ID_XRECV, "Datei e&mpfangen (XMODEM)...");
    MS(m);
    MI(m, ID_STOP, "&Beenden\tEsc");
    m = popup(mb, "&Hilfe");
    GuiHelpMenu(m, HLP_TERMINAL, 0);
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    MI(m, ID_INFO, "I&nfo...");
    hmain = GuiCreateWindow(0, "Terminal", "Terminal", WS_OVERLAPPEDWINDOW | WS_VSCROLL | WS_HSCROLL,
                            0, 0, 640, 470, 0, mb, 0);
    if (a1[0]) {
        GuiOemToAnsi(a1, line);
        open_file(line);
    } else {
        title();
        apply(0);
    }
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetTimer(hmain, 1, 250);
    if (!a1[0])
        connect();
    while (running) {
        if (GuiPeekMessage(&msg, 0, 0, 0, 1)) {
            if (msg.message == WM_QUIT)
                break;
            GuiTranslateMessage(&msg);
            GuiDispatchMessage(&msg);
            idle = 0;
        } else if (!com) {
            if (!GuiGetMessage(&msg, 0, 0, 0))
                break;
            GuiTranslateMessage(&msg);
            GuiDispatchMessage(&msg);
        } else if (pump())
            idle = 0;
        else {
            if (idle < 200) idle++;             /* ruhig: seltener nachsehen */
            GuiFlush();
#ifdef FAPI32                           /* aufwachen, wenn etwas kommt       */
            {
                long w = DosWaitHandle(com);
                GuiWait(&w, 1, txn || tmode || pq ? 10 : net == 1 ? 100 : 60000, 1);
            }
#else
            DosSleep(tmode >= T_XSEND ? 10 : idle < 100 ? 20 : 50);
#endif
        }
    }
    GuiTerm();
    DosExit(0);
}
