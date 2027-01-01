/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SSHSRV.EXE - bedient eine SSH-Verbindung (AT-DOS 6.9)
 *
 *   SSHSRV /S Handle      von SSHD.EXE gestartet, Socket geerbt
 *
 * Schluesseltausch und Anmeldung in ssh.c (SSH_SERVER), danach je Kanal:
 *   subsystem sftp        Dateien (sftpsrv.c)
 *   shell/exec mit pty    Textsitzung (sshpty.c)
 *   shell/exec ohne pty   CMD mit Pipes als Ein- und Ausgabe, Byte fuer Byte
 * Rueckgabewert SSHX_* fuer die Bremse in SSHD. docs/SSH-SERVER.md.
 */
#include "fapi.h"
#include "util.h"
#include "ssh.h"
#include "sshsrv.h"
#include "sshcfg.h"
#include "sshio.h"
#define NET_NO_PTON
#include "net.h"

static char args[FAPI_ARGLEN];

/* ---- Eingang des Kanals ---------------------------------------------------- */
int io_end;
u8 io_buf[IO_BUF];
static u8 __far *ring;                  /* SSH_WIN Byte                   */
static unsigned rh, rn;                 /* Anfang, Fuellung               */

static void on_data(int ext, const u8 *d, unsigned n)
{
    unsigned w = rh + rn;
    (void)ext;
    if (n > SSH_WIN - rn) {             /* mehr als das Fenster erlaubt   */
        io_end = 2;
        return;
    }
    rn += n;
    while (n--)
        ring[w++ & (SSH_WIN - 1)] = *d++;
}

unsigned io_have(void)
{
    return rn;
}

int io_peek(unsigned i)
{
    return i < rn ? ring[(rh + i) & (SSH_WIN - 1)] : -1;
}

int io_poll(unsigned ms)
{
    static unsigned t0;
    int r;
    if (io_end == 2)
        return -1;
    r = ssh_poll(ms);
    if (r < 0 || !ssh_chan())
        io_end = 2;
    else if (ssh_chan() == 2 && !io_end)
        io_end = 1;
    /* Kunde ohne Abschied weg (Kabel, Schlaf)? Alle 60 s ein Paket, das
       er wegwirft - antwortet sein TCP nicht, endet die Verbindung      */
    if ((unsigned)(DosQTicks() - t0) > 6000) {
        t0 = DosQTicks();
        if (io_end < 2 && ssh_alive())
            io_end = 2;
    }
    return io_end == 2 ? -1 : 0;
}

int io_wait(unsigned n)
{
    while (rn < n)
        if (io_end || io_poll(500))
            return -1;
    return 0;
}

void io_get(void *d, unsigned n)
{
    u8 *o = d;
    unsigned i;
    if (o)
        for (i = 0; i < n; i++)
            *o++ = ring[(rh + i) & (SSH_WIN - 1)];
    rh = (rh + n) & (SSH_WIN - 1);
    rn -= n;
    if (ssh_used(n))
        io_end = 2;
}

/* ---- Kanalanfragen ---------------------------------------------------------- */
static struct { u8 want, pty; } rqs;    /* want: 1 Shell, 2 Befehl, 3 SFTP */
static char rcmd[FAPI_ARGLEN];
static u8 cf_shell, cf_sftp, cf_ro;

static int req(const char *t, const u8 *p, unsigned n)
{
    const u8 *s = p + 4;
    unsigned k = n >= 4 && ssh_get32(p) <= n - 4 ? (unsigned)ssh_get32(p) : 0xFFFF;
    unsigned i;
    int c;
    if (same(t, "window-change") && n >= 8) {
        pt_cols = (unsigned)ssh_get32(p);
        pt_rows = (unsigned)ssh_get32(p + 4);
        pt_new = 1;
        return 0;
    }
    if (rqs.want)
        return -1;                      /* laeuft schon etwas             */
    if (same(t, "pty-req") && k < 0xFFFF && n - 4 - k >= 8) {
        pt_cols = (unsigned)ssh_get32(s + k);
        pt_rows = (unsigned)ssh_get32(s + k + 4);
        if (!pt_cols || pt_cols > 1000)
            pt_cols = 80;
        if (!pt_rows || pt_rows > 1000)
            pt_rows = 24;
        rqs.pty = 1;
        return 0;
    }
    if (same(t, "shell") && cf_shell) {
        rqs.want = 1;
        return 0;
    }
    if (same(t, "exec") && cf_shell && k < 0xFFFF) {
        static char tmp[FAPI_ARGLEN * 2];
        unsigned long u;
        const u8 *q = s, *e = s + k;
        for (i = 0; q < e; ) {          /* UTF-8 -> Codepage              */
            u = *q++;
            if (u >= 0xC0) {
                for (c = u >= 0xF0 ? 3 : u >= 0xE0 ? 2 : 1, u &= 0x3F >> c; c && q < e; c--)
                    u = u << 6 | (*q++ & 0x3F);
                c = cs_from(u);
                u = c < 0 ? '?' : (unsigned)c;
            }
            if (i < sizeof(tmp) - 1 && u >= 32)
                tmp[i++] = (char)u;
        }
        tmp[i] = 0;
        if (i > FAPI_ARGLEN - 8)        /* mit "/C " in die Befehlszeile  */
            return -1;
        scopy(rcmd, tmp, sizeof(rcmd));
        rqs.want = 2;
        return 0;
    }
    if (same(t, "subsystem") && cf_sftp && k == 4 && cr_eq(s, "sftp", 4)) {
        rqs.want = 3;
        return 0;
    }
    return -1;
}

/* ---- Befehl ohne Bildschirm -------------------------------------------------- */
/* Nachkommen von Task r (samt ihm) beenden, Kinder zuerst */
static void kill_tree(unsigned r)
{
    static struct fapi_proc p;
    static u8 par[96], use[96];
    unsigned n, t, k, pass, any;
    for (pass = 0; pass < 8; pass++) {
        for (n = 0; n < 96; n++) {
            if (FAPI_FAILED(DosProc(PROC_INFO, n, &p)))
                break;
            par[n] = p.parent;
            use[n] = p.state != 0 && n == r;
            if (!p.state)
                par[n] = 0xFE;
        }
        for (k = 0; k < 6; k++)
            for (t = 0; t < n; t++)
                if (par[t] < n && use[par[t]])
                    use[t] = 1;
        for (any = t = 0; t < n; t++) {
            if (!use[t])
                continue;
            any = 1;
            for (k = 0; k < n && !(use[k] && par[k] == (u8)t); k++)
                ;
            if (k == n)
                DosProc(PROC_KILL, t, &p);
        }
        if (!any)
            return;
        DosSleep(50);
    }
}

unsigned run_err;                       /* warum ein Befehl nicht startete (FAPI) */

/* Named Pipe name: h[0] unsere Seite (wartet nie), h[1] die des Kindes */
static int mkpipe(const char *what, unsigned fl, unsigned *h)
{
    static char nm[24];
    static struct fapi_npstate s;
    unsigned i;
    for (i = 0; i < 26; i++) {
        scopy(nm, "\\PIPE\\SSH", sizeof(nm));
        scat(nm, what, sizeof(nm));
        nm[10] = (char)('A' + i);
        nm[11] = 0;
        h[0] = DosMakeNmPipe(nm, fl | 1 << 8);
        if (h[0] != FAPI_ERR_INUSE)
            break;
    }
    if (FAPI_FAILED(h[0])) {
        run_err = h[0];
        return -1;
    }
    s.mask = NPX_MODE;
    s.mode = NPM_NOWAIT;
    DosQNmPipeState(h[0], &s);
    DosConnectNmPipe(h[0]);
    h[1] = DosOpen(nm);
    if (FAPI_FAILED(h[1])) {
        run_err = h[1];
        DosClose(h[0]);
        return -1;
    }
    return 0;
}


#define IOH     4096                    /* je Richtung                    */

/* -> Rueckgabewert, -1 = nicht gestartet */
static int pipe_run(const char *cmd)
{
    static struct fapi_cwait w;
    static struct fapi_nppeek pk;
    unsigned hi[2], ho[2], old[3], i, r, k, pid, pos = 0, len = 0, busy, idle = 0;
    int rc = -1, dead = 0;
    if (mkpipe("I", NP_OUTBOUND, hi))
        return -1;
    if (mkpipe("O", NP_INBOUND, ho)) {
        DosClose(hi[0]);
        DosClose(hi[1]);
        return -1;
    }
    for (i = 0; i < 3; i++) {
        old[i] = DosDup(i);
        DosDup2(i ? ho[1] : hi[1], i);
    }
    r = DosExecPgm(cmd, EXEC_DETACH | EXEC_PID);
    for (i = 0; i < 3; i++) {
        if (!FAPI_FAILED(old[i])) {
            DosDup2(old[i], i);
            DosClose(old[i]);
        } else
            DosClose(i);
    }
    DosClose(hi[1]);
    DosClose(ho[1]);
    pid = r & 0xFF;
    if (r < EXEC_PIDRET || FAPI_FAILED(r)) {
        run_err = r;
        dead = 2;
    }
    while (dead < 2 && io_end < 2) {
        busy = 0;
        if (pos >= len && rn && hi[0]) {
            len = rn > IOH ? IOH : rn;
            io_get(io_buf, len);
            pos = 0;
        }
        if (pos < len && hi[0]) {       /* Eingabe weiterreichen          */
            r = DosWrite(hi[0], io_buf + pos, len - pos);
            if (FAPI_FAILED(r))
                pos = len;              /* das Programm liest nicht mehr  */
            else if (r) {
                pos += r;
                busy = 1;
            }
        } else if (io_end && !rn && hi[0]) {
            DosClose(hi[0]);            /* Ende der Eingabe               */
            hi[0] = 0;
        }
        for (k = 0; k < 8; k++) {       /* Ausgabe holen                  */
            pk.buf = (unsigned)io_buf;
            pk.n = 0;
            r = DosRead(ho[0], io_buf + IOH, IOH);
            if (!r || FAPI_FAILED(r)) {
                if (dead)
                    dead = 2;           /* alles gelesen                  */
                break;
            }
            busy = 1;
            if (ssh_write(io_buf + IOH, r)) {
                io_end = 2;
                break;
            }
        }
        if (!dead) {
            w.pid = pid;
            r = fapi_call(FAPI_CWAIT, (unsigned)&w, CW_NOWAIT, 0);
            if (r != FAPI_ERR_AGAIN && r != FAPI_ERR_INTR) {
                rc = r ? 0 : w.rcab & 0xFF;
                dead = 1;
                continue;
            }
        }
        idle = busy ? 0 : idle < 50 ? idle + 1 : idle;
        if (dead < 2)
            io_poll(busy ? 1 : idle < 10 ? 10 : 50);
    }
    if (!dead)
        kill_tree(pid - 1);
    if (hi[0])
        DosClose(hi[0]);
    DosClose(ho[0]);
    return rc;
}

/* ---- Hauptteil ---------------------------------------------------------------- */
static char who[48];                    /* Adresse der Gegenseite         */

static void to_log(const char *s, unsigned n, int own)
{
    static char l[100];                 /* Meldungen von ssh.c            */
    static unsigned k;
    (void)own;
    while (n--) {
        if (*s == '\n' || k >= sizeof(l) - 1) {
            l[k] = 0;
            if (k && !same(l, "ssh: Server trennt: disconnected by user") &&
                !same(l, "ssh: Verbindung getrennt."))      /* das Uebliche */
                cf_log(who, " ", l);
            k = 0;
        }
        if (*s != '\n' && *s != '\r')
            l[k++] = *s;
        s++;
    }
}

/* Kennwort eines Domaenenkontos: SSHDOM fragt den DC (Kerberos). Als eigenes
   Programm belegt das nur waehrend der Anmeldung Speicher; das Kennwort geht
   durch eine Pipe, nie ueber die Befehlszeile */
static int dom_ok(const char *u, const char *pw)
{
    static char c[] = "C:\\DOS\\COMMAND\\SSHDOM.EXE";
    static struct fapi_cwait w;
    unsigned hi[2], old, r, n;
    if (!*pw || mkpipe("I", NP_OUTBOUND, hi))
        return 0;
    c[0] = cf_drive();
    old = DosDup(STDIN);
    DosDup2(hi[1], STDIN);
    r = DosExecPgm(c, EXEC_DETACH | EXEC_PID);
    if (!FAPI_FAILED(old)) {
        DosDup2(old, STDIN);
        DosClose(old);
    } else
        DosClose(STDIN);
    DosClose(hi[1]);
    if (r < EXEC_PIDRET || FAPI_FAILED(r)) {
        DosClose(hi[0]);
        cf_log(who, " SSHDOM.EXE startet nicht (zu wenig Speicher?)", "");
        return 0;
    }
    w.pid = r & 0xFF;
    DosWrite(hi[0], u, slen(u));
    DosWrite(hi[0], "\n", 1);
    DosWrite(hi[0], pw, slen(pw));
    DosWrite(hi[0], "\n", 1);
    for (n = 0; n < 600; n++) {         /* hoechstens eine Minute         */
        r = fapi_call(FAPI_CWAIT, (unsigned)&w, CW_NOWAIT, 0);
        if (r != FAPI_ERR_AGAIN && r != FAPI_ERR_INTR)
            break;
        DosSleep(100);
    }
    if (n == 600) {
        kill_tree(w.pid - 1);
        r = 1;
    }
    DosClose(hi[0]);
    return !r && !w.rcab;
}

static int pw_ok(const char *u, const char *pw)
{
    static unsigned n;
    static struct cf_user cu;
    int r = !cf_user(u, &cu) && cu.lock == CF_DOM ? dom_ok(u, pw) : cf_pwok(u, pw);
    cr_zero(&cu, sizeof(cu));
    if (!r) {
        cf_log(who, " Kennwort abgelehnt: ", u);
        DosSleep(1000 * ++n);
    }
    return r;
}

static void one_channel(void)
{
    static char cmd[FAPI_ARGLEN + 80], cs[80];
    int rc = 0;
    if (rqs.want == 3) {
        rc = sftp_serve(cf_ro);
    } else {
        if (FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) || !cs[0])
            scopy(cs, "CMD.EXE", sizeof(cs));
        scopy(cmd, cs, sizeof(cmd));
        if (rqs.want == 2) {
            scat(cmd, " /C ", sizeof(cmd));
            scat(cmd, rcmd, sizeof(cmd));
        }
        rc = rqs.pty ? pty_run(cmd) : pipe_run(cmd);
        if (rc < 0) {
            unsigned k;
            static char m[80];          /* 65533 = kein Platz (FAPI_ERR_*) */
            scopy(m, "SSHD: Der Befehl l\xC3\xA4sst sich nicht starten (Fehler ", sizeof(m));
            k = slen(m);
            cf_dec(m + k, run_err);
            cf_log(who, " Befehl startet nicht, Fehler ", m + k);
            scat(m, ").\r\n", sizeof(m));
            if (io_end < 2)
                ssh_write((const u8 *)m, slen(m));
            rc = 127;
        }
    }
    ssh_done(rc);
}

static int serve(unsigned h)
{
    static struct fapi_sockio io;
    static u8 seed[32], pub[32];
    static char e[48];
    unsigned sel, i;
    int r;
    io.h = h;
    if (!DosNet(NET_GETPEER, &io, sizeof(io)))
        net_ntop(io.addr.a6, who);
    ssh_tout = to_log;
    if (cf_hostkey(seed, pub)) {
        cf_log(who, " kein Hostschl\x81ssel", "");
        return SSHX_OK;
    }
    cf_shell = cf_num("Shell", 1) != 0;
    cf_sftp = cf_num("Sftp", 1) != 0;
    cf_ro = cf_num("ReadOnly", 0) != 0;
    if (cf_ro)
        cf_shell = 0;                   /* sonst waere es keines          */
    if (cf_num("Password", 1))
        ssh_pw_ok = pw_ok;
    ssh_key_ok = cf_keyok;
    ssh_req = req;
    ssh_data = on_data;
    if (ssh_accept(h, seed, pub, cf_num("Grace", 120)))
        return SSHX_NOAUTH;
    r = ssh_auth();
    if (r) {
        cf_log(who, " Anmeldung gescheitert: ", ssh_user);
        return r == SSH_AUTH_BAD ? SSHX_BAD : SSHX_NOAUTH;
    }
    cf_log(who, " angemeldet: ", ssh_user);
    sel = DosAllocSeg(SSH_WIN);
    if (FAPI_FAILED(sel))
        return SSHX_OK;
    ring = (u8 __far *)((unsigned long)sel << 16);
    cs_init();
    e[0] = (char)('A' + (cf_drive() - 'A'));
    e[1] = ':';
    e[2] = '\\';
    e[3] = 0;
    DosSelectDisk((unsigned)(e[0] - 'A'));
    DosChDir(e);
    scopy(e, "SSH_USER=", sizeof(e));
    scat(e, ssh_user, sizeof(e));
    DosSetEnv(e);
    scopy(e, "SSH_CLIENT=", sizeof(e));
    scat(e, who, sizeof(e));
    DosSetEnv(e);
    for (i = 0;;) {                     /* Kanal um Kanal                 */
        r = ssh_poll(1000);
        if (r < 0)
            break;
        if (r == SSH_EV_OPEN || r == SSH_EV_CLOSE) {
            rqs.want = rqs.pty = 0;
            rh = rn = 0;
            io_end = 0;
            i = 0;
        }
        if (rqs.want && ssh_chan()) {
            one_channel();
            rqs.want = rqs.pty = 0;
            i = 0;
        } else if (++i > 600) {         /* 10 Minuten ohne Auftrag        */
            break;
        }
    }
    cf_log(who, " getrennt: ", ssh_user);
    return SSHX_OK;
}

void main(void)
{
    char *p;
    unsigned h = 0;
    int r;
    DosGetArgs(args);
    p = skip(args);
    if (p[0] == '/' && up(p[1]) == 'S' && p[2] == ' ') {
        for (p = skip(p + 2); *p >= '0' && *p <= '9'; p++)
            h = h * 10 + *p - '0';
        r = serve(h);
        ssh_disconnect();
        DosClose(h);
        DosExit(r);
    }
    puts("Teil des SSH-Servers, siehe SSHD /?\r\n");
    DosExit(2);
}
