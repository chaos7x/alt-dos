/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SFTP-Kunde fuer SFTP.EXE und SCP.EXE, siehe sftpc.h */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "util.h"
#include "ssh.h"
#include "sftpc.h"

unsigned char __far *sf_ib;
unsigned sf_ilen, sf_ip;
unsigned char sf_ob[CHUNK + 1024];
int sf_failed, sf_quiet;
static unsigned char hnd[256];          /* Handle des Servers             */
static unsigned hlen;
static unsigned long rid;
static int starting;

static void out(const char *s) { puts(s); }

void sf_outn(unsigned long v)         /* ohne 32-Bit-Division     */
{
    static const unsigned long p10[] = { 1000000000UL, 100000000UL, 10000000UL,
        1000000UL, 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    char b[12];
    unsigned k, n = 0;
    char d;
    for (k = 0; k < 10; k++) {
        d = '0';
        while (v >= p10[k]) {
            v -= p10[k];
            d++;
        }
        if (d != '0' || n || k == 9)
            b[n++] = d;
    }
    b[n] = 0;
    out(b);
}

static void on_data(int ext, const unsigned char *d, unsigned n)
{
    if (ext) {
        VioWrtTTY((const char *)d, n);
        return;
    }
    while (n && sf_ilen < 0xFFF0u) {
        sf_ib[sf_ilen++] = *d++;
        n--;
    }
}

unsigned long sf_g32(void)
{
    unsigned long v = (unsigned long)sf_ib[sf_ip] << 24 | (unsigned long)sf_ib[sf_ip + 1] << 16 |
                      (unsigned)sf_ib[sf_ip + 2] << 8 | sf_ib[sf_ip + 3];
    sf_ip += 4;
    return v;
}

/* Zeichenkette ins nahe d (bis max-1, mit 0) -> volle Laenge */
unsigned sf_gstr(char *d, unsigned max)
{
    unsigned n = (unsigned)sf_g32(), k;
    for (k = 0; k < n; k++)
        if (d && k < max - 1)
            d[k] = (char)sf_ib[sf_ip + k];
    if (d)
        d[n < max - 1 ? n : max - 1] = 0;
    sf_ip += n;
    return n;
}

unsigned long sf_size, sf_perm;
void sf_attrs(void)
{
    unsigned long f = sf_g32(), n;
    sf_size = 0;
    sf_perm = 0;
    if (f & 1) {
        sf_g32();
        sf_size = sf_g32();
    }
    if (f & 2) { sf_g32(); sf_g32(); }
    if (f & 4) sf_perm = sf_g32();
    if (f & 8) { sf_g32(); sf_g32(); }
    if (f & 0x80000000UL) {
        n = sf_g32();
        while (n-- && sf_ip < sf_ilen) {
            sf_gstr(0, 0);
            sf_gstr(0, 0);
        }
    }
}

/* Paket abschicken: ob[4..n) Typ + Inhalt, id wird bei Bedarf eingesetzt */
int sf_xmit(unsigned n)
{
    ssh_put32(sf_ob, n - 4);
    return ssh_write(sf_ob, n);
}

unsigned char *sf_head(unsigned char typ)
{
    sf_ob[4] = typ;
    return ssh_put32(sf_ob + 5, ++rid);
}

/* Antwort holen -> Typ, ip zeigt hinter id; 0 Fehler */
unsigned char sf_reply(void)
{
    unsigned long n;
    int ev;
    unsigned k;
    if (sf_ip) {                        /* letztes Paket entfernen        */
        n = ((unsigned long)sf_ib[0] << 24 | (unsigned long)sf_ib[1] << 16 | (unsigned)sf_ib[2] << 8 | sf_ib[3]) + 4;
        for (k = (unsigned)n; k < sf_ilen; k++)
            sf_ib[k - (unsigned)n] = sf_ib[k];
        sf_ilen -= (unsigned)n;
        sf_ip = 0;
    }
    for (;;) {
        if (sf_ilen >= 4) {
            n = (unsigned long)sf_ib[0] << 24 | (unsigned long)sf_ib[1] << 16 | (unsigned)sf_ib[2] << 8 | sf_ib[3];
            if (n > 0xFFE0u - 4) {
                out("sftp: Antwort zu gross.\r\n");
                return 0;
            }
            if (sf_ilen >= n + 4)
                break;
        }
        ev = ssh_poll(500);
        if (ev < 0 || ev == SSH_EV_CLOSE || ev == SSH_EV_EOF) {
            if (starting && ev > 0)     /* kein SFTP auf dem Server       */
                return 0;
            out("sftp: Verbindung getrennt.\r\n");
            ssh_disconnect();
            DosExit(255);
        }
    }
    sf_ip = 5;
    if (sf_ib[4] != FX_VERSION)
        sf_ip += 4;                     /* id                             */
    return sf_ib[4];
}

static const char *st_text(unsigned long c)
{
    switch ((unsigned)c) {
    case 0: return "OK";
    case 1: return "Ende der Datei";
    case 2: return "Datei oder Verzeichnis nicht gefunden";
    case 3: return "Zugriff verweigert";
    case 4: return "Fehler";
    case 5: return "Fehlerhafte Nachricht";
    case 8: return "Vom Server nicht unterst\x81tzt";
    }
    return "Fehler";
}

/* STATUS auswerten -> Code (0 ok); Meldung bei Fehler */
unsigned long sf_status(unsigned char t, const char *what)
{
    unsigned long c;
    if (t != FX_STATUS) {
        if (t)
            out("sftp: Unerwartete Antwort.\r\n");
        sf_failed = 1;
        return 4;
    }
    c = sf_g32();
    if (c && what) {
        out(what);
        out(": ");
        out(st_text(c));
        out("\r\n");
        sf_failed = 1;
    }
    return c;
}

unsigned char sf_path(unsigned char typ, const char *p)
{
    unsigned char *q = sf_head(typ);
    q = ssh_putstr(q, p, slen(p));
    if (sf_xmit((unsigned)(q - sf_ob)))
        return 0;
    return sf_reply();
}

int sf_realpath(const char *p, char *d)
{
    unsigned char t = sf_path(FX_REALPATH, p);
    if (t == FX_NAME && sf_g32() >= 1) {
        sf_gstr(d, 512);
        return 0;
    }
    sf_status(t, p);
    return -1;
}

static int get_handle(unsigned char t, const char *what)
{
    unsigned n;
    if (t != FX_HANDLE) {
        sf_status(t, what);
        return -1;
    }
    n = (unsigned)sf_g32();
    if (n > sizeof(hnd))
        return -1;
    for (hlen = 0; hlen < n; hlen++)
        hnd[hlen] = sf_ib[sf_ip + hlen];
    sf_ip += n;
    return 0;
}

static void fclose_r(const char *what)  /* what: Fehler melden            */
{
    unsigned char *q = sf_head(FX_CLOSE);
    q = ssh_putstr(q, hnd, hlen);
    if (!sf_xmit((unsigned)(q - sf_ob)))
        sf_status(sf_reply(), what);
}

int sf_match(const char *n, const char *p)
{
    const char *sn = 0, *sp = 0;
    while (*n) {
        if (*p == '*') {
            sp = ++p;
            sn = n;
        } else if (*p == '?' || *p == *n) {
            p++;
            n++;
        } else if (sp) {
            p = sp;
            n = ++sn;
        } else
            return 0;
    }
    while (*p == '*')
        p++;
    return !*p;
}

const char *sf_base(const char *p)
{
    const char *b = p;
    for (; *p; p++)
        if (*p == '/')
            b = p + 1;
    return b;
}

/* Namen vom Server fuer hier: nie ein Weg aus dem Zielverzeichnis hinaus
   (0 = ablehnen), auf FAT verbotene Zeichen werden "_" */
int sf_local(char *n)
{
    char *p;
    if (!n[0] || (n[0] == '.' && (!n[1] || (n[1] == '.' && !n[2]))))
        return 0;
    for (p = n; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ':')
            return 0;
        if ((unsigned char)*p < ' ' || *p == '*' || *p == '?' || *p == '"' ||
            *p == '<' || *p == '>' || *p == '|')
            *p = '_';
    }
    return 1;
}

int sf_stat(const char *p)
{
    unsigned char t = sf_path(FX_STAT, p);
    if (t != FX_ATTRS) {
        sf_status(t, 0);
        return -1;
    }
    sf_attrs();
    return 0;
}

int sf_mkdir(const char *p, const char *what)
{
    unsigned char *q = sf_head(FX_MKDIR);
    q = ssh_putstr(q, p, slen(p));
    q = ssh_put32(q, 0);
    return sf_xmit((unsigned)(q - sf_ob)) || sf_status(sf_reply(), what) ? -1 : 0;
}

int sf_dir(const char *dir, void (*fn)(const char *nm, const char *ln))
{
    static char nm[256], ln[300];
    unsigned char t, *q;
    unsigned long n;
    if (get_handle(sf_path(FX_OPENDIR, dir), dir))
        return -1;
    for (;;) {
        q = sf_head(FX_READDIR);
        q = ssh_putstr(q, hnd, hlen);
        if (sf_xmit((unsigned)(q - sf_ob)))
            return -1;
        t = sf_reply();
        if (t != FX_NAME)
            break;
        n = sf_g32();                   /* Zahl glaubt man nicht blind    */
        while (n-- && sf_ip < sf_ilen) {
            sf_gstr(nm, sizeof(nm));
            sf_gstr(ln, sizeof(ln));
            sf_attrs();
            fn(nm, ln);
        }
    }
    if (sf_status(t, 0) != 1) {         /* 1 = Ende der Liste             */
        sf_ip = 9;
        sf_status(t, dir);
    }
    fclose_r(0);
    return 0;
}

/* ---- Verbinden ---------------------------------------------------------- */
void sf_connect(const char *host, unsigned port, char *user)
{
    unsigned k, c, sel;
    if (!user[0] && (FAPI_FAILED(DosGetEnv("USER", user, 64)) || !user[0])) {
        ssh_out("Benutzer: ");
        k = 0;
        for (;;) {
            c = KbdCharIn() & 0xFF;
            if (c == '\r')
                break;
            if (c == 27 || c == 3)
                DosExit(255);
            if (c == '\b' && k) {
                k--;
                ssh_out("\b \b");
            } else if (c > ' ' && k < 63) {
                user[k++] = (char)c;
                VioWrtTTY(user + k - 1, 1);
            }
        }
        user[k] = 0;
        ssh_out("\r\n");
    }
    sel = DosAllocSeg(0);
    if (FAPI_FAILED(sel)) {
        ssh_out("Zu wenig Speicher.\r\n");
        DosExit(255);
    }
    sf_ib = (unsigned char __far *)((unsigned long)sel << 16);
    ssh_data = on_data;
    if (ssh_connect(host, port) || ssh_login(user) || ssh_session()) {
        ssh_disconnect();
        DosExit(255);
    }
}

int sf_start(void)
{
    unsigned char *q = ssh_putstr(sf_ob, "sftp", 4);
    int r = -1;
    if (ssh_request("subsystem", sf_ob, (unsigned)(q - sf_ob), 1))
        return -1;
    sf_ob[4] = FX_INIT;
    ssh_put32(sf_ob + 5, 3);
    starting = 1;
    if (!sf_xmit(9) && sf_reply() == FX_VERSION)
        r = 0;
    starting = 0;
    return r;
}

/* ---- Uebertragen -------------------------------------------------------- */
/* "n Byte in s,z s (r KB/s)" - ohne 32-Bit-Division */
static unsigned long tsum;              /* 10 ms                          */
static unsigned tlast;                  /* laeuft nach 655 s um           */
static unsigned long udv(unsigned long n, unsigned long d)
{
    unsigned long q = 0, r = 0;
    int b;
    if (!d)
        return 0;
    for (b = 31; b >= 0; b--) {
        r = r << 1 | (n >> b & 1);
        if (r >= d) {
            r -= d;
            q |= 1UL << b;
        }
    }
    return q;
}

void sf_tick(void)
{
    unsigned t = DosQTicks();
    tsum += (unsigned)(t - tlast);
    tlast = t;
}

/* Geschriebenes auf die Platte und schliessen: != 0 = etwas ging verloren
   (der Kernel schreibt verzoegert) */
int sf_lclose(unsigned h)
{
    int bad = FAPI_FAILED(DosBufReset(h));
    return DosClose(h) || bad;
}

void sf_time(unsigned long n)
{
    unsigned long t;
    if (!n) {
        tlast = DosQTicks();
        tsum = 0;
        return;
    }
    sf_tick();
    t = tsum;
    sf_outn(n);
    out(" Byte in ");
    sf_outn(udv(t, 100));
    out(",");
    sf_outn(udv(t, 10) - (udv(t, 100) << 3) - (udv(t, 100) << 1));
    out(" s");
    if (t >= 10) {
        n = udv(n, t);                  /* Byte je 10 ms              */
        out(" (");
        sf_outn(((n << 6) + (n << 5) + (n << 2)) >> 10);
        out(" KB/s)");
    }
    out("\r\n");
}

void sf_get(const char *rem, const char *loc)
{
    unsigned char *q, t;
    unsigned long off = 0;
    unsigned h, n, k;
    q = sf_head(FX_OPEN);
    q = ssh_putstr(q, rem, slen(rem));
    q = ssh_put32(q, 1);                /* READ                           */
    q = ssh_put32(q, 0);
    if (sf_xmit((unsigned)(q - sf_ob)) || get_handle(sf_reply(), rem))
        return;
    h = DosCreate(loc);
    if (FAPI_FAILED(h)) {
        out(loc);
        out(": Datei kann nicht angelegt werden.\r\n");
        sf_failed = 1;
        fclose_r(0);
        return;
    }
    if (!sf_quiet) {
        out("Hole ");
        out(rem);
        out(" -> ");
        out(loc);
        out("\r\n");
    }
    sf_time(0);
    for (;;) {
        q = sf_head(FX_READ);
        q = ssh_putstr(q, hnd, hlen);
        q = ssh_put32(q, 0);
        q = ssh_put32(q, off);
        q = ssh_put32(q, CHUNK);
        if (sf_xmit((unsigned)(q - sf_ob)))
            break;
        t = sf_reply();
        if (t != FX_DATA) {
            if (sf_status(t, 0) != 1) { /* 1 = Dateiende                  */
                sf_ip = 9;
                sf_status(t, rem);
            }
            break;
        }
        n = (unsigned)sf_g32();
        if (n > CHUNK)
            n = CHUNK;
        for (k = 0; k < n; k++)
            sf_ob[k] = sf_ib[sf_ip + k];
        if (DosWrite(h, sf_ob, n) != n) {
            out("Schreibfehler (Platte voll?).\r\n");
            sf_failed = 1;
            break;
        }
        off += n;
        sf_tick();
    }
    fclose_r(0);
    if (sf_lclose(h)) {
        out(loc);
        out(": Schreibfehler, die Datei ist unvollst\x84ndig.\r\n");
        sf_failed = 1;
    } else if (!sf_quiet)
        sf_time(off);
}

void sf_put(const char *loc, const char *rem)
{
    unsigned char *q;
    unsigned long off = 0;
    unsigned h, n, hd;
    h = DosOpen(loc);
    if (FAPI_FAILED(h)) {
        out(loc);
        out(": Datei nicht gefunden.\r\n");
        sf_failed = 1;
        return;
    }
    q = sf_head(FX_OPEN);
    q = ssh_putstr(q, rem, slen(rem));
    q = ssh_put32(q, 2 | 8 | 0x10);     /* WRITE CREAT TRUNC              */
    q = ssh_put32(q, 0);
    if (sf_xmit((unsigned)(q - sf_ob)) || get_handle(sf_reply(), rem)) {
        DosClose(h);
        return;
    }
    if (!sf_quiet) {
        out("Sende ");
        out(loc);
        out(" -> ");
        out(rem);
        out("\r\n");
    }
    hd = 4 + 1 + 4 + 4 + hlen + 8 + 4;
    sf_time(0);
    for (;;) {
        n = DosRead(h, sf_ob + hd, WCHUNK);
        if (FAPI_FAILED(n)) {
            out("Lesefehler.\r\n");
            sf_failed = 1;
            break;
        }
        if (!n)
            break;
        q = sf_head(FX_WRITE);
        q = ssh_putstr(q, hnd, hlen);
        q = ssh_put32(q, 0);
        q = ssh_put32(q, off);
        ssh_put32(q, n);
        if (sf_xmit(hd + n) || sf_status(sf_reply(), rem))
            break;
        off += n;
        sf_tick();
    }
    DosClose(h);
    fclose_r(rem);
    if (!sf_quiet)
        sf_time(off);
}
