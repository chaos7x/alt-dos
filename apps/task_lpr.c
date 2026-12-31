/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * LPR.EXE - Netzwerkdrucker ueber TCP/IP (6.9, docs/NETZWERK.md
 * "Netzwerkdrucker"):
 *
 *   LPR Ziel [-J Titel] Datei ...          drucken
 *   LPR -S Rechner [-P Schlange] Datei ... dasselbe wie bei Windows
 *   LPR -Q Ziel                            Warteschlange zeigen (LPD)
 *   LPR --serve LPTn: Ziel -E Datei        Dienst fuer NET USE LPTn: Ziel
 *
 * Ziel:  tcp://Rechner[:9100]              Daten roh an den Port
 *        lpr://Rechner[:515]/Schlange      LPD (RFC 1179)
 *        ipp://Rechner[:631]/ipp/print     IPP 1.1 ueber HTTP (RFC 8010)
 *
 * Als Dienst meldet er mit UFS_REG den Platz LPTn an (kernel/ufs.c, wie
 * SMBCLI --serve LPTn): alles, was Programme an LPTn schreiben, kommt als
 * UFSOP_WRITE. Ein Auftrag endet beim Schliessen des Handles, beim Wechsel
 * auf ein anderes oder nach PTMO Sekunden ohne Daten (DOS-Programme halten
 * LPTn offen). Einzelne Zeichen werden gesammelt.
 *
 * tcp und ipp senden gleich weiter. LPD will die Laenge vorher wissen:
 * der Auftrag kommt erst nach \DOS\SYSTEM\SPOOL\LPRn.TMP und geht am Ende
 * hinaus; klappt das nicht, bleibt er dort und wird alle PTMO Sekunden neu
 * versucht, solange lehnt der Dienst neue Daten ab.
 *
 * Der Kernel wartet auf eine Antwort hoechstens 30 s (ufs.c TMO) - jedes
 * Warten hier bleibt darunter, sonst kaeme Gedrucktes doppelt.
 * ERRORLEVEL: 0 ok, 1 Druck gescheitert, 2 Aufruf.
 */
#include "fapi.h"
#include "util.h"
#define NET_RESOLVE_FN
#include "net.h"
#include "../include/ifsmod.h"

#define PTMO    15                      /* s ohne Daten: Auftrag zu Ende  */
#define T_CONN  10000                   /* ms                             */
#define T_IO    15000
#define SMALL   64

enum { P_RAW, P_LPD, P_IPP };

static char args[FAPI_ARGLEN], url[80], w[FAPI_PATHLEN];
static char host[64], path[64], title[64], user[32], me[32], spool[FAPI_PATHLEN];
static unsigned char buf[UFS_DATA], sm[1024], ad[16];
static char tx[1024], rxb[512];
static unsigned smn;                    /* gesammelte Zeichen in sm       */
static unsigned proto, port, sock = 0xFFFF, open, seq;
static unsigned sh = 0xFFFF, pend;      /* Spooldatei; pend: wartet       */
static const char *why;                 /* letzte Stoerung                */
static struct fapi_socket so;
static struct fapi_sockio io;
static struct fapi_select sel;
static struct fapi_ufsreq rq;
static struct fapi_ufsreg rg;

static void out(const char *s) { DosWrite(STDOUT, s, slen(s)); }

/* ---- Verbindung ------------------------------------------------------- */

static unsigned sio(unsigned fn, void *b, unsigned len, unsigned fl, unsigned ms)
{
    io.h = sock;
    io.buf = (unsigned)b;
    io.len = len;
    io.flags = fl;
    io.timeout = ms;
    return DosNet(fn, &io, sizeof(io));
}

static void hang_up(void)
{
    if (sock != 0xFFFF)
        DosClose(sock);
    sock = 0xFFFF;
}

static int dial(void)                   /* 0 = verbunden                  */
{
    unsigned k, r;
    hang_up();
    if (net_lookup(host, ad)) {
        why = "Rechner nicht gefunden";
        return 1;
    }
    so.family = AF_INET6;
    so.type = SOCK_STREAM;
    sock = DosNet(NET_SOCKET, &so, sizeof(so));
    if (FAPI_FAILED(sock)) {
        sock = 0xFFFF;
        why = "Kein Netz (TCPIP.SYS fehlt) oder kein Socket frei";
        return 1;
    }
    for (k = 0; k < 16; k++)
        io.addr.a6[k] = ad[k];
    io.addr.len = sizeof(io.addr);
    io.addr.family = AF_INET6;
    io.addr.port = htons(port);
    r = sio(NET_CONNECT, 0, 0, 0, T_CONN);
    if (r) {
        why = r == FAPI_ERR_RESET ? "Drucker lehnt die Verbindung ab" : "Drucker antwortet nicht";
        hang_up();
        return 1;
    }
    sio(NET_SETOPT, 0, SO_NONBLOCK, 1, 0);
    return 0;
}

/* auf Daten (SEL_READ) bzw. Platz (SEL_WRITE) warten -> 0 = da */
static int ready(unsigned what, unsigned ms)
{
    unsigned r;
    sel.n = 1;
    sel.timeout = ms;
    sel.e[0].h = sock;
    sel.e[0].want = (unsigned char)what;
    r = DosNet(NET_SELECT, &sel, sizeof(sel));
    return r == 0 || FAPI_FAILED(r);
}

/* senden, was in T_IO geht -> Bytes; weniger als len: why gesetzt */
static unsigned put(const void *b, unsigned len)
{
    unsigned done = 0, r;
    while (done < len) {
        r = sio(NET_SEND, (char *)b + done, len - done, 0, 0);
        if (r == FAPI_ERR_AGAIN || !r) {
            if (ready(SEL_WRITE, T_IO)) {
                why = "Drucker nimmt keine Daten (Papier?)";
                break;
            }
            continue;
        }
        if (FAPI_FAILED(r)) {
            why = "Verbindung abgebrochen";
            hang_up();
            break;
        }
        done += r;
    }
    return done;
}

static int puts_all(const char *s)
{
    return put(s, slen(s)) != slen(s);
}

/* Empfangenes nach rxb -> Bytes, 0 = Ende, FFFFh = Frist/Fehler */
static unsigned get(unsigned max)
{
    unsigned r;
    do {
        if (ready(SEL_READ, T_IO))
            return 0xFFFF;
        r = sio(NET_RECV, rxb, max, 0, 0);
    } while (r == FAPI_ERR_AGAIN);
    return FAPI_FAILED(r) ? 0xFFFF : r;
}

static void num(char *d, unsigned long v)       /* Zahl anhaengen         */
{
    static const unsigned long pw[10] = {
        1000000000UL, 100000000UL, 10000000UL, 1000000UL, 100000UL,
        10000UL, 1000UL, 100UL, 10UL, 1UL
    };
    int i, st = 0;
    char c;
    while (*d)
        d++;
    for (i = 0; i < 10; i++) {
        for (c = '0'; v >= pw[i]; c++)
            v -= pw[i];
        if (c != '0' || st || i == 9) {
            *d++ = c;
            st = 1;
        }
    }
    *d = 0;
}

/* ---- LPD (RFC 1179) --------------------------------------------------- */

static int ack(void)                    /* 0 = angenommen                 */
{
    unsigned r = get(1);
    if (r == 1 && !rxb[0])
        return 0;
    why = r == 1 ? "LPD lehnt den Auftrag ab (Name der Schlange?)" : "LPD antwortet nicht";
    return 1;
}

static void lpd_name(const char *kind)  /* "cfA001RECHNER"                */
{
    char n[4];
    n[0] = (char)('0' + seq / 100 % 10);
    n[1] = (char)('0' + seq / 10 % 10);
    n[2] = (char)('0' + seq % 10);
    n[3] = 0;
    scat(tx, kind, sizeof(tx));
    scat(tx, n, sizeof(tx));
    scat(tx, me, sizeof(tx));
}

/* Spooldatei (offen in h, ab Anfang) an den Drucker -> 0 */
static int lpd_send(unsigned h)
{
    static char cf[320];
    static unsigned long len, pos;
    unsigned n;

    for (len = 0; (n = DosRead(h, buf, sizeof(buf))) != 0 && !FAPI_FAILED(n); )
        len += n;
    if (n) {
        why = "Die Datei ist nicht lesbar";
        return 1;
    }
    if (!len)
        return 0;
    pos = 0;
    DosSeek(h, &pos);
    if (dial())
        return 1;
    if (++seq > 999)
        seq = 1;

    scopy(tx, "\x02", sizeof(tx));
    scat(tx, path, sizeof(tx));
    scat(tx, "\n", sizeof(tx));
    if (puts_all(tx) || ack())
        goto bad;

    /* Steuerdatei: Rechner, Benutzer, Titel, "l" = Daten unveraendert */
    tx[0] = 0;
    scat(tx, "H", sizeof(tx));
    scat(tx, me, sizeof(tx));
    scat(tx, "\nP", sizeof(tx));
    scat(tx, user, sizeof(tx));
    scat(tx, "\nJ", sizeof(tx));
    scat(tx, title, sizeof(tx));
    scat(tx, "\nl", sizeof(tx));
    lpd_name("dfA");
    scat(tx, "\nU", sizeof(tx));
    lpd_name("dfA");
    scat(tx, "\nN", sizeof(tx));
    scat(tx, title, sizeof(tx));
    scat(tx, "\n", sizeof(tx));
    scopy(cf, tx, sizeof(cf));
    scopy(tx, "\x02", sizeof(tx));
    num(tx, slen(cf));
    scat(tx, " ", sizeof(tx));
    lpd_name("cfA");
    scat(tx, "\n", sizeof(tx));
    if (puts_all(tx) || ack() || put(cf, slen(cf) + 1) != slen(cf) + 1 || ack())
        goto bad;

    scopy(tx, "\x03", sizeof(tx));
    num(tx, len);
    scat(tx, " ", sizeof(tx));
    lpd_name("dfA");
    scat(tx, "\n", sizeof(tx));
    if (puts_all(tx) || ack())
        goto bad;
    while ((n = DosRead(h, buf, sizeof(buf))) != 0 && !FAPI_FAILED(n)) {
        unsigned off = 0, tries = 0, r;
        while (off < n) {               /* Papier: geduldig, die Laenge ist */
            r = put(buf + off, n - off);        /* schon versprochen        */
            off += r;
            tries = r ? 0 : tries + 1;
            if (sock == 0xFFFF || tries == 8)
                goto bad;
        }
    }
    if (n) {                            /* nie ein halbes Blatt melden    */
        why = "Die Datei ist nicht lesbar";
        goto bad;
    }
    if (put("", 1) != 1 || ack())
        goto bad;
    hang_up();
    return 0;
bad:
    hang_up();
    return 1;
}

/* ---- IPP (RFC 8010/8011): Print-Job in HTTP-Stuecken ------------------- */

static unsigned an;                     /* Laenge in tx                   */

static void byt(unsigned v)
{
    if (an < sizeof(tx))
        tx[an++] = (char)v;
}

static void attr(unsigned tag, const char *name, const char *v1, const char *v2, const char *v3)
{
    unsigned n = slen(name), k;
    byt(tag);
    byt(0);
    byt(n);
    while (*name)
        byt(*name++);
    k = slen(v1) + slen(v2) + slen(v3);
    byt(k >> 8);
    byt(k & 0xFF);
    while (*v1) {                       /* UTF-8 erwartet, hier CP437 */  
        byt(*v1 & 0x80 ? '_' : *v1);
        v1++;
    }
    while (*v2)
        byt(*v2++);
    while (*v3)
        byt(*v3++);
}

/* ein HTTP-Stueck: Laenge hexadezimal, Daten. Halbe Stuecke gibt es nicht:
   bleibt der Drucker haengen, ist der Auftrag verloren -> 1 */
static int chunk(const void *b, unsigned n)
{
    static char l[8];
    unsigned i, k = 0;
    for (i = 0; i < 4; i++)
        l[k++] = "0123456789ABCDEF"[(n >> (12 - 4 * i)) & 15];
    l[4] = '\r';
    l[5] = '\n';
    if (put(l, 6) != 6 || put(b, n) != n || put("\r\n", 2) != 2) {
        hang_up();
        return 1;
    }
    return 0;
}

static int ipp_begin(void)
{
    if (dial())
        return 1;
    scopy(tx, "POST ", sizeof(tx));
    scat(tx, path, sizeof(tx));
    scat(tx, " HTTP/1.1\r\nHost: ", sizeof(tx));
    scat(tx, host, sizeof(tx));
    scat(tx, ":", sizeof(tx));
    num(tx, port);
    scat(tx, "\r\nContent-Type: application/ipp\r\nTransfer-Encoding: chunked\r\n"
             "Connection: close\r\n\r\n", sizeof(tx));
    if (puts_all(tx))
        goto bad;
    an = 0;
    byt(1); byt(1);                     /* IPP 1.1                        */
    byt(0); byt(2);                     /* Print-Job                      */
    byt(0); byt(0); byt(0); byt(1);
    byt(1);                             /* operation-attributes           */
    attr(0x47, "attributes-charset", "utf-8", "", "");
    attr(0x48, "attributes-natural-language", "en", "", "");
    scopy(tx + 512, host, 80);
    scat(tx + 512, ":", 80);
    num(tx + 512, port);
    attr(0x45, "printer-uri", "ipp://", tx + 512, path);
    attr(0x42, "requesting-user-name", user, "", "");
    attr(0x42, "job-name", title, "", "");
    attr(0x49, "document-format", "application/octet-stream", "", "");
    byt(3);
    if (chunk(tx, an))
        goto bad;
    return 0;
bad:
    hang_up();
    return 1;
}

/* Ende der Daten, Antwort pruefen: HTTP 200 und IPP-Status unter 0100h */
static int ipp_end(void)
{
    static char hd[1024];
    unsigned n = 0, r, k, b;
    if (put("0\r\n\r\n", 5) != 5) {
        hang_up();
        return 1;
    }
    why = "Keine Antwort auf den IPP-Auftrag";
    for (;;) {
        r = get(sizeof(rxb));
        if (r == 0 || r == 0xFFFF)
            break;
        for (k = 0; k < r && n < sizeof(hd) - 1; k++)
            hd[n++] = rxb[k];
again:
        hd[n] = 0;
        for (b = 0; b + 3 < n && !(hd[b] == '\r' && hd[b + 1] == '\n' &&
                                   hd[b + 2] == '\r' && hd[b + 3] == '\n'); b++)
            ;
        if (b + 3 >= n)
            continue;
        b += 4;
        if (n > 9 && hd[9] == '1') {    /* 100 Continue: weiterlesen      */
            for (k = 0; b + k < n; k++)
                hd[k] = hd[b + k];
            n = k;
            goto again;
        }
        if (n < 12 || hd[9] != '2') {
            why = "Drucker lehnt den Pfad ab (HTTP-Fehler)";
            break;
        }
        for (k = 0; k + 26 < b; k++)    /* Antwort in Stuecken?           */
            if ((hd[k] == 'T' || hd[k] == 't') && up(hd[k + 9]) == 'E' && hd[k + 8] == '-' &&
                hd[k + 17] == ':' && up(hd[k + 19]) == 'C') {
                while (b < n && hd[b] != '\n')
                    b++;
                b++;
                break;
            }
        if (b + 4 > n)
            continue;
        hang_up();
        if (!hd[b + 2])
            return 0;
        why = "Drucker lehnt den IPP-Auftrag ab";
        return 1;
    }
    hang_up();
    return 1;
}

/* ---- Auftrag ---------------------------------------------------------- */

static int job_begin(void)              /* 0 = Daten koennen kommen       */
{
    if (open)
        return 0;
    if (pend) {
        why = "Der vorige Auftrag wartet noch";
        return 1;
    }
    if (proto == P_LPD) {
        sh = DosCreate(spool);
        if (FAPI_FAILED(sh)) {
            sh = 0xFFFF;
            why = "Spooldatei l\x84\xE1t sich nicht anlegen";
            return 1;
        }
    } else if (proto == P_IPP ? ipp_begin() : dial())
        return 1;
    open = 1;
    return 0;
}

/* -> angenommene Bytes */
static unsigned job_data(const void *b, unsigned n)
{
    unsigned r;
    if (proto == P_LPD) {
        r = DosWrite(sh, b, n);
        if (FAPI_FAILED(r) || r != n) {
            why = "Platte voll";
            return FAPI_FAILED(r) ? 0 : r;
        }
        return n;
    }
    if (proto == P_IPP)
        r = chunk(b, n) ? 0 : n;
    else
        r = put(b, n);
    if (sock == 0xFFFF)                 /* Verbindung weg: Auftrag auch   */
        open = 0;
    return r;
}

/* wartenden LPD-Auftrag schicken -> 0 = weg */
static int spool_out(void)
{
    unsigned r, h = DosOpen(spool);
    if (FAPI_FAILED(h)) {
        pend = 0;
        return 0;
    }
    r = lpd_send(h);
    DosClose(h);
    if (r)
        return 1;
    DosDelete(spool);
    pend = 0;
    return 0;
}

static int job_end(void)                /* 0 = gedruckt                   */
{
    unsigned r, k;
    if (!open)
        return 0;
    open = 0;
    if (proto == P_LPD) {
        r = DosClose(sh);
        sh = 0xFFFF;
        if (FAPI_FAILED(r)) {
            why = "Platte voll";
            DosDelete(spool);
            return 1;
        }
        pend = 1;
        return spool_out();
    }
    if (proto == P_IPP)
        return ipp_end();
    /* roh: Senderichtung schliessen und warten, bis der Drucker alles hat
       und seinerseits schliesst - manche verwerfen sonst den Rest */
    sio(NET_SHUTDOWN, 0, 1, 0, 0);
    for (k = 0; k < 64; k++) {
        r = get(sizeof(rxb));
        if (r == 0 || r == 0xFFFF)
            break;
    }
    hang_up();
    return 0;
}

/* ---- Dienst fuer NET USE ---------------------------------------------- */

/* Gesammeltes hinaus -> 0 */
static int small_out(void)
{
    unsigned r, k;
    if (!smn)
        return 0;
    if (job_begin())
        return 1;
    r = job_data(sm, smn);
    for (k = r; k < smn; k++)
        sm[k - r] = sm[k];
    smn -= r;
    return smn != 0;
}

static void serve(void)
{
    static unsigned long key;
    unsigned idle = 0, n;
    int end;

    for (;;) {
        rq.n = smn ? 1 : PTMO;
        if (fapi_call(FAPI_UFS, open || pend || smn ? UFS_GETT : UFS_GET, (unsigned)&rq,
                      (unsigned)buf))
            break;
        if (rq.op == UFSOP_IDLE) {
            if (smn) {
                small_out();
                idle = 0;
            } else if (open) {
                if (++idle)             /* PTMO s nichts: Ende            */
                    job_end();
            } else if (pend)
                spool_out();
            continue;
        }
        if (rq.op == UFSOP_QUIT) {
            if (!small_out())
                job_end();
            break;
        }
        idle = 0;
        end = 0;
        rq.status = 0;
        if (rq.op == UFSOP_WRITE) {
            n = rq.len;
            rq.len = 0;
            if ((open || smn) && key != rq.h) {
                if (small_out() || job_end())   /* anderes Programm       */
                    rq.status = IFS_ERR;
            }
            if (!rq.status) {
                key = rq.h;
                if (n <= SMALL && smn + n <= sizeof(sm) && !(pend && !open)) {
                    for (rq.len = 0; rq.len < n; rq.len++)
                        sm[smn++] = buf[rq.len];
                } else if (small_out() || job_begin() || (rq.len = job_data(buf, n)) == 0)
                    rq.status = IFS_ERR;
            }
        } else {
            rq.len = 0;
            end = rq.op == UFSOP_CLOSE && (open || smn) && key == rq.h;
        }
        fapi_call(FAPI_UFS, UFS_PUT, (unsigned)&rq, 0);
        if (end && !small_out())        /* das Programm wartet nicht mit  */
            job_end();
    }
    if (sh != 0xFFFF)
        DosClose(sh);
    hang_up();
    DosExit(0);
}

/* ---- Aufruf ----------------------------------------------------------- */

static int pre(const char *s, const char *k)    /* beginnt s mit k?       */
{
    while (*k)
        if (up(*s++) != *k++)
            return 0;
    return 1;
}

/* Ziel zerlegen -> 0 = ok */
static int target(const char *s)
{
    unsigned n;
    scopy(url, s, sizeof(url));
    if (pre(s, "TCP://"))
        proto = P_RAW, port = 9100;
    else if (pre(s, "LPR://") || pre(s, "LPD://"))
        proto = P_LPD, port = 515;
    else if (pre(s, "IPP://"))
        proto = P_IPP, port = 631;
    else
        return 1;
    s += 6;
    if (*s == '[') {                    /* IPv6                           */
        for (s++, n = 0; *s && *s != ']'; s++)
            if (n < sizeof(host) - 1)
                host[n++] = *s;
        if (*s)
            s++;
    } else
        for (n = 0; *s && *s != ':' && *s != '/'; s++)
            if (n < sizeof(host) - 1)
                host[n++] = *s;
    host[n] = 0;
    if (*s == ':')
        for (port = 0, s++; *s >= '0' && *s <= '9'; s++)
            port = port * 10 + (*s - '0');
    if (*s && *s != '/')
        return 1;
    if (proto == P_IPP)
        scopy(path, *s && s[1] ? s : "/ipp/print", sizeof(path));
    else
        scopy(path, *s && s[1] ? s + 1 : "lp", sizeof(path));
    return !host[0] || !port;
}

static void usage(void)
{
    out("Druckt auf einem Netzwerkdrucker (TCP/IP).\r\n\r\n"
        "LPR Ziel [-J Titel] Datei ...\r\n"
        "LPR -S Rechner [-P Schlange] [-J Titel] Datei ...\r\n"
        "LPR -Q Ziel   zeigt die Warteschlange (nur lpr:)\r\n\r\n"
        "Ziel:  tcp://Rechner[:9100]           Daten roh an den Port\r\n"
        "       lpr://Rechner[:515]/Schlange   LPR/LPD\r\n"
        "       ipp://Rechner[:631]/ipp/print  IPP, unverschl\x81sselt\r\n\r\n"
        "Als Drucker f\x81r alle Programme: NET USE LPT2: tcp://Rechner\r\n"
        "Der Drucker mu\xE1 die Daten verstehen (PCL, PostScript, Text).\r\n");
    DosExit(2);
}

static void fail(const char *m)
{
    static char a[48];
    out("LPR: ");
    out(m);
    if (ad[0] || ad[1] || ad[10] || ad[15]) {
        net_ntop(ad, a);
        out(" (");
        out(a);
        out(")");
    }
    out(".\r\n");
    DosExit(1);
}

static void names(void)                 /* Benutzer, Rechner, Spooldatei  */
{
    static struct fapi_hostname hn;
    if (FAPI_FAILED(DosGetEnv("USERNAME", user, sizeof(user))) || !user[0])
        scopy(user, "atdos", sizeof(user));
    if (!DosNet(NET_HOSTNAME, &hn, sizeof(hn)) && hn.name[0])
        scopy(me, hn.name, sizeof(me));
    else
        scopy(me, "atdos", sizeof(me));
    if (FAPI_FAILED(DosGetEnv("COMSPEC", spool, sizeof(spool))) || spool[1] != ':')
        scopy(spool, "C:", sizeof(spool));
    spool[2] = 0;
    scat(spool, "\\DOS\\SYSTEM\\SPOOL", sizeof(spool));
    DosMkDir(spool);
    scat(spool, "\\LPR0.TMP", sizeof(spool));
}

static void queue(void)                 /* LPR -Q                         */
{
    unsigned r;
    if (proto != P_LPD)
        fail("Die Warteschlange zeigt nur lpr:");
    if (dial())
        fail(why);
    scopy(tx, "\x04", sizeof(tx));
    scat(tx, path, sizeof(tx));
    scat(tx, "\n", sizeof(tx));
    if (puts_all(tx))
        fail(why);
    while ((r = get(sizeof(rxb))) != 0 && r != 0xFFFF)
        DosWrite(STDOUT, rxb, r);
    hang_up();
    DosExit(0);
}

static void print(char *name)
{
    unsigned h, n, r, tries, own = !title[0];
    unsigned off;
    h = DosOpen(name);
    if (FAPI_FAILED(h)) {
        out(name);
        out(": ");
        fail("Datei nicht gefunden");
    }
    if (own)
        scopy(title, base_name(name), sizeof(title));
    if (proto == P_LPD) {               /* die Datei selbst ist der Spooler */
        if (lpd_send(h))
            fail(why);
    } else {
        if (job_begin())
            fail(why);
        while ((n = DosRead(h, buf, sizeof(buf))) != 0 && !FAPI_FAILED(n))
            for (off = 0, tries = 0; off < n; off += r) {
                r = job_data(buf + off, n - off);
                if (!open || (!r && ++tries == 8))      /* 2 min nichts  */
                    fail(why);
                if (r)
                    tries = 0;
            }
        if (n) {                        /* IPP: ohne Schluss = verworfen  */
            hang_up();
            fail("Die Datei ist nicht lesbar");
        }
        if (job_end())
            fail(why);
    }
    DosClose(h);
    out(name);
    out(" -> ");
    out(url);
    out("\r\n");
    if (own)
        title[0] = 0;
}

void main(void)
{
    static char sfile[FAPI_PATHLEN], srv_h[64], srv_q[40];
    char *a;
    unsigned lpt = 0, q = 0, any = 0, k, h;

    DosGetArgs(args);
    names();
    for (a = skip(args); *a; a = next_word(a)) {
        word(a, w, sizeof(w));
        if (same(w, "--serve")) {
            a = next_word(a);
            word(a, w, sizeof(w));
            if (!pre(w, "LPT") || w[3] < '1' || w[3] > '3')
                usage();
            lpt = w[3] - '0';
            continue;
        }
        if ((w[0] == '-' || w[0] == '/') && w[1] && !w[2]) {
            k = up(w[1]);
            if (k == 'Q') {
                q = 1;
                continue;
            }
            if (k != 'S' && k != 'P' && k != 'J' && k != 'E')
                usage();
            a = next_word(a);
            word(a, w, sizeof(w));
            if (!w[0])
                usage();
            if (k == 'S')
                scopy(srv_h, w, sizeof(srv_h));
            else if (k == 'P')
                scopy(srv_q, w, sizeof(srv_q));
            else if (k == 'J')
                scopy(title, w, sizeof(title));
            else
                scopy(sfile, w, sizeof(sfile));
            if (srv_h[0]) {
                scopy(tx, "lpr://", sizeof(tx));
                scat(tx, srv_h, sizeof(tx));
                scat(tx, "/", sizeof(tx));
                scat(tx, srv_q, sizeof(tx));
                if (target(tx))
                    usage();
            }
            continue;
        }
        if (!url[0]) {
            if (target(w))
                usage();
            continue;
        }
        if (lpt || q)
            usage();
        print(w);
        any = 1;
    }
    if (!url[0])
        usage();
    if (q)
        queue();
    if (!lpt) {
        if (!any)
            usage();
        DosExit(0);
    }

    /* Dienst: nicht verbinden (der Drucker darf aus sein), nur den Namen
       pruefen; Meldung fuer NET in sfile, leer = angemeldet */
    DosClose(STDIN);
    DosClose(STDOUT);
    DosClose(STDERR);
    spool[slen(spool) - 5] = (char)('0' + lpt);
    if (!title[0])
        scopy(title, "AT-DOS", sizeof(title));
    why = 0;
    if (net_lookup(host, ad))
        why = "!Rechner nicht gefunden.";
    else {
        rg.drive = UFS_LPT + lpt - 1;
        scopy(rg.name, url, sizeof(rg.name));
        k = fapi_call(FAPI_UFS, UFS_REG, (unsigned)&rg, 0);
        if (k)
            why = k == FAPI_ERR_EXIST ? "!Drucker ist schon umgeleitet."
                                      : "!Kein Platz f\x81r eine weitere Netzverbindung.";
    }
    if (sfile[0]) {
        h = DosCreate(sfile);
        if (!FAPI_FAILED(h)) {
            if (why)
                DosWrite(h, why, slen(why));
            DosClose(h);
        }
    }
    if (why)
        DosExit(1);
    h = DosOpen(spool);                 /* vom letzten Mal liegen geblieben */
    if (!FAPI_FAILED(h)) {
        DosClose(h);
        pend = 1;
    }
    serve();
}
