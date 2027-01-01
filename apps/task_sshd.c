/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SSHD.EXE - SSH-Server (AT-DOS 6.9): Anmeldung mit Kommandozeile und
 * Dateien per SFTP/SCP von Linux, macOS, Windows, docs/SSH-SERVER.md.
 *
 *   SSHD /USER Name        Benutzer anlegen oder Kennwort aendern
 *   SSHD /KEY Name Datei   oeffentlichen Schluessel (.pub) eintragen
 *   SSHD /DEL Name, /LIST, /NEWKEY
 *   SSHD /ON               Regel der Firewall und Dienst starten
 *   SSHD /OFF              Dienst beenden
 *   SSHD                   Dienst selbst (RUN=SSHD.EXE in der CONFIG.SYS)
 *
 * SSHD wartet nur auf Verbindungen und startet fuer jede SSHSRV.EXE, das
 * alles Weitere macht; so kostet der Dienst im Leerlauf wenig Speicher.
 * Bremse: wer sich mehrfach falsch anmeldet, wird nach Adresse gesperrt
 * (5 Minuten, danach je Sperre doppelt so lang, hoechstens 80).
 */
#include "fapi.h"
#include "util.h"
#define NET_NO_PTON
#include "net.h"
#include "sshsrv.h"
#include "sshcfg.h"

#define NCONN   4
#define NADR    16

static char args[FAPI_ARGLEN];
static struct fapi_sockio io;
static struct fapi_select sel;
static struct { u8 used; u8 adr; unsigned pid; } con[NCONN];
static struct {
    u8 a[16];
    u8 bad, lvl;                        /* Fehlversuche, Sperrstufe       */
    unsigned long until, seen;          /* Sekunden seit dem Start        */
} adr[NADR];
static unsigned long now;               /* Sekunden seit dem Start        */
static unsigned maxc;

/* wie in crypto.c; das ganze Modul braucht der Dienst nicht */
void cr_cpy(void *d, const void *s, unsigned n)
{
    u8 *a = d;
    const u8 *b = s;
    while (n--)
        *a++ = *b++;
}

void cr_zero(void *d, unsigned n)
{
    u8 *a = d;
    while (n--)
        *a++ = 0;
}

int cr_eq(const void *x, const void *y, unsigned n)
{
    const u8 *a = x, *b = y;
    u8 d = 0;
    while (n--)
        d |= *a++ ^ *b++;
    return d == 0;
}

static int oops(const char *a, const char *b)
{
    puts("SSHD: ");
    puts(a);
    puts(b);
    puts("\r\n");
    return 1;
}

static void help(void)
{
    puts("SSH-Server: Kommandozeile und Dateien (SFTP, SCP) \x81" "ber das Netz.\r\n\r\n"
         "SSHD /USER Name         Benutzer anlegen oder Kennwort \x84ndern\r\n"
         "SSHD /USER Name /DOMAIN dieses Konto der Dom\x84ne zulassen\r\n"
         "SSHD /KEY Name Datei    \x94" "ffentlichen Schl\x81ssel (.pub) eintragen\r\n"
         "SSHD /DEL Name          Benutzer l\x94schen\r\n"
         "SSHD /LIST              Benutzer und Fingerabdruck zeigen\r\n"
         "SSHD /NEWKEY            neuen Hostschl\x81ssel anlegen\r\n"
         "SSHD /ON                Firewall \x94" "ffnen (nur eigenes Netz) und starten\r\n"
         "SSHD /OFF               beenden\r\n\r\n"
         "Beim Start des Rechners: RUN=SSHD.EXE in der CONFIG.SYS oder\r\n"
         "Systemsteuerung, Dienste. Einstellungen: \\DOS\\SYSTEM\\SSHD.INI\r\n");
}

/* Programm aus \DOS\COMMAND mit Argumenten starten */
static unsigned run(const char *prog, const char *arg, unsigned mode)
{
    static char c[FAPI_ARGLEN + 40];
    scopy(c, "C:\\DOS\\COMMAND\\", sizeof(c));
    c[0] = cf_drive();
    scat(c, prog, sizeof(c));
    scat(c, " ", sizeof(c));
    scat(c, arg, sizeof(c));
    return DosExecPgm(c, mode);
}

/* Regel der Firewall, wenn noch keine passt -> 1 = jetzt ergaenzt */
static int fire(void)
{
    static struct fapi_fwctl f;
    static char c[60];
    unsigned i, port = cf_num("Port", 22);
    for (i = 0; ; i++) {
        f.op = FW_GET;
        f.idx = i;
        if (FAPI_FAILED(DosNet(NET_FWCTL, &f, sizeof(f))) || i >= f.nrules)
            break;
        if (same(f.r.prog, "SSHD.EXE") && !(f.r.flags & (FWR_DENY | FWR_OUT)) &&
            f.r.lo <= port && f.r.hi >= port)
            return 0;
    }
    scopy(c, "ALLOW SSHD.EXE TCP ", sizeof(c));
    cf_dec(c + 19, port);
    scat(c, " FROM LOCAL", sizeof(c));
    puts("Firewall: ");
    puts(c);
    puts("\r\n");
    if (FAPI_FAILED(run("FIREWALL.EXE", c, EXEC_SYNC)) || DosQChildRC())
        return 0;
    run("FIREWALL.EXE", "SAVE", EXEC_SYNC);
    return 1;
}

/* SSHD (nicht dieser Task) und seine Helfer: finden, beenden */
static unsigned others(int kill)
{
    static struct fapi_proc p;
    unsigned t, n = 0;
    for (t = 0; t < 96; t++) {
        if (FAPI_FAILED(DosProc(PROC_INFO, t, &p)))
            break;
        if (!p.state || (p.flags & PROC_SELF) || p.kind)
            continue;
        if (same(p.name, "SSHD.EXE") || (kill && same(p.name, "SSHSRV.EXE"))) {
            n++;
            if (kill)
                DosProc(PROC_KILL, t, &p);
        }
    }
    return n;
}

static int ready(void)
{
    static struct cf_user u;
    static u8 s[32], b[32];
    int r = !cf_user(0, &u) && !cf_hostkey(s, b);
    cr_zero(s, 32);
    cr_zero(&u, sizeof(u));
    return r;
}

/* ---- Bremse ---------------------------------------------------------------- */
static unsigned adr_of(const u8 *a)
{
    unsigned i, k = 0;
    for (i = 0; i < NADR; i++)
        if (cr_eq(adr[i].a, a, 16)) {
            adr[i].seen = now;
            return i;
        }
    for (i = 1; i < NADR; i++)          /* aeltester ohne Sperre          */
        if ((adr[i].until <= now) > (adr[k].until <= now) ||
            ((adr[i].until <= now) == (adr[k].until <= now) && adr[i].seen < adr[k].seen))
            k = i;
    cr_zero(&adr[k], sizeof(adr[k]));
    cr_cpy(adr[k].a, a, 16);
    adr[k].seen = now;
    return k;
}

static void result(unsigned k, unsigned rc)
{
    static char t[48];
    if (rc == SSHX_OK) {
        adr[k].bad = adr[k].lvl = 0;
        return;
    }
    adr[k].bad += rc == SSHX_BAD ? 3 : 1;
    if (adr[k].bad < 6)
        return;
    adr[k].bad = 0;
    adr[k].until = now + (300UL << adr[k].lvl);
    if (adr[k].lvl < 4)
        adr[k].lvl++;
    cf_log(net_ntop(adr[k].a, t), " gesperrt (zu viele Fehlversuche)", "");
}

static void reap(void)
{
    static struct fapi_cwait w;
    unsigned i, r;
    for (i = 0; i < NCONN; i++) {
        if (!con[i].used)
            continue;
        w.pid = con[i].pid;
        r = fapi_call(FAPI_CWAIT, (unsigned)&w, CW_NOWAIT, 0);
        if (r == FAPI_ERR_AGAIN || r == FAPI_ERR_INTR)
            continue;
        con[i].used = 0;
        result(con[i].adr, r || w.rcab > 255 ? SSHX_NOAUTH : w.rcab);
    }
}

static void take(unsigned h)
{
    static char t[48], a[16];
    unsigned i, k, n, r;
    k = adr_of(io.addr.a6);
    /* wer gerade auflegt, macht hier noch Platz (scp mehrmals hintereinander) */
    for (r = 0; r < 15; r++) {
        reap();
        for (i = n = 0; i < NCONN; i++)
            n += con[i].used;
        if (n < maxc)
            break;
        DosSleep(100);
    }
    if (adr[k].until > now || n >= maxc) {
        if (adr[k].until <= now)
            cf_log(net_ntop(adr[k].a, t), " abgewiesen: schon genug Verbindungen (MaxConn)", "");
        DosClose(h);
        return;
    }
    for (i = 0; con[i].used; i++)
        ;
    a[0] = '/';
    a[1] = 'S';
    a[2] = ' ';
    cf_dec(a + 3, h);
    DosInheritHandle(h, 1);
    r = run("SSHSRV.EXE", a, EXEC_DETACH | EXEC_PID);
    DosClose(h);
    if (FAPI_FAILED(r) || r < EXEC_PIDRET) {
        cf_log("SSHSRV.EXE startet nicht (zu wenig Speicher?)", "", "");
        return;
    }
    con[i].used = 1;
    con[i].adr = (u8)k;
    con[i].pid = r & 0xFF;
}

static unsigned sio(unsigned fn, unsigned h, unsigned len, unsigned ms)
{
    io.h = h;
    io.len = len;
    io.flags = 0;
    io.timeout = ms;
    return DosNet(fn, &io, sizeof(io));
}

static int serve(int quiet)
{
    static struct fapi_socket so;
    unsigned h, c, port = cf_num("Port", 22), t0, t, wait;
    if (!ready())
        return oops("Es gibt noch keinen Benutzer. Anlegen: ", "SSHD /USER Name");
    maxc = cf_num("MaxConn", 3);
    if (maxc < 1 || maxc > NCONN)
        maxc = 3;
    so.family = AF_INET6;
    so.type = SOCK_STREAM;
    h = DosNet(NET_SOCKET, &so, sizeof(so));
    if (FAPI_FAILED(h))
        return oops("Kein Netz (TCPIP.SYS fehlt).", "");
    cr_zero(&io.addr, sizeof(io.addr));
    io.addr.len = 28;
    io.addr.family = AF_INET6;
    io.addr.port = htons(port);
    if (sio(NET_BIND, h, 0, 0) || sio(NET_LISTEN, h, 2, 0))
        return oops("Der Port ist belegt - l\x84uft SSHD schon?", "");
    if (!quiet) {
        puts("SSHD wartet auf Port ");
        put_num(port, 0, 0);
        puts(" (Strg+C beendet) ...\r\n");
    }
    cf_log("SSHD gestartet", "", "");
    t0 = DosQTicks();
    for (;;) {
        for (c = wait = 0; c < NCONN; c++)
            wait |= con[c].used;
        sel.n = 1;
        sel.timeout = wait ? 1000 : 10000;
        sel.e[0].h = h;
        sel.e[0].want = SEL_READ;
        sel.e[0].ready = 0;
        c = DosNet(NET_SELECT, &sel, sizeof(sel));
        for (t = DosQTicks(); (unsigned)(t - t0) >= 100; t0 += 100)
            now++;
        reap();
        if (c >= 0xFFF0) {
            DosSleep(1000);
            continue;
        }
        if (!(sel.e[0].ready & SEL_READ))
            continue;
        c = sio(NET_ACCEPT, h, 0, 100);
        if (!FAPI_FAILED(c))
            take(c);
    }
}

void main(void)
{
    static char w[16];
    char *p;
    int k;
    DosGetArgs(args);
    p = skip(args);
    word(p, w, sizeof(w));
    if (!w[0])
        DosExit(serve(0));
    if (same(w, "/Q"))
        DosExit(serve(1));
    if (same(w, "/ON")) {
        if (!ready())
            DosExit(oops("Es gibt noch keinen Benutzer. Anlegen: ", "SSHD /USER Name"));
        k = fire();                     /* auch, wenn der Dienst schon    */
        if (others(0)) {                /* laeuft (RUN=): fehlte die Regel */
            oops("L\x84uft schon.", "");
            DosExit(!k);
        }
        if (run("SSHD.EXE", "/Q", EXEC_DETACH) != 0)
            DosExit(oops("Der Dienst startet nicht.", ""));
        DosSleep(1500);
        if (!others(0))
            DosExit(oops("Der Dienst hat sich beendet (Netz? Port belegt?).", ""));
        puts("Der SSH-Server l\x84uft. Bei jedem Start: RUN=SSHD.EXE in der CONFIG.SYS\r\n"
             "oder Systemsteuerung, Dienste.\r\n");
        DosExit(0);
    }
    if (same(w, "/OFF")) {
        if (!others(1))
            DosExit(oops("L\x84uft nicht.", ""));
        puts("Der SSH-Server ist beendet.\r\n");
        DosExit(0);
    }
    if (same(w, "/USER") || same(w, "/KEY") || same(w, "/DEL") || same(w, "/LIST") ||
        same(w, "/NEWKEY")) {
        if (FAPI_FAILED(run("SSHUSER.EXE", p, EXEC_SYNC)))
            DosExit(oops("SSHUSER.EXE fehlt.", ""));
        DosExit(DosQChildRC());
    }
    help();
    DosExit(same(w, "/?") || same(w, "-?") ? 0 : 2);
}
