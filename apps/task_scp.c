/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SCP.EXE - Dateien ueber SSH kopieren (Transport apps/ssh.c):
 *   SCP [-r] [-O] [-q] [-v] [-4|-6] [-P Port] [-i Datei] Quelle... Ziel
 * Entweder die Quellen oder das Ziel liegen auf dem anderen Rechner:
 *   [Benutzer@]Rechner:Pfad    (IPv6: [fe80::1]:Pfad)
 * Ein einzelner Buchstabe vor dem Doppelpunkt ist ein Laufwerk. Pfade ohne
 * / am Anfang gelten ab dem Heimatverzeichnis. * und ? gehen auf beiden
 * Seiten im letzten Teil des Pfads.
 * Wie OpenSSH seit 9.0 laeuft das Kopieren ueber SFTP (sftpc.c). Bietet der
 * Server kein SFTP (aeltere Dropbear), oder mit -O, ueber das alte Verfahren:
 * "scp -t" bzw. "scp -f" auf dem Server.
 * ERRORLEVEL: 0 ok, 1 eine Datei scheiterte, 255 Verbindung/Anmeldung.
 */
#include "fapi.h"
#include "util.h"
#include "ssh.h"
#include "sftpc.h"

#define RPL     512                     /* fernes Pfadstueck              */
#define QMAX    0xFF00u

static char args[FAPI_ARGLEN], host[128], user[64], kfile[128];
static char dst[RPL], wrd[RPL], src[RPL], rp1[RPL], loc[FAPI_PATHLEN + 2];
static char home[RPL];                  /* Heimatverzeichnis (SFTP)       */
static int rec, old, up_;               /* -r, altes Verfahren, hinauf    */
static unsigned nsrc;

static void out(const char *s) { puts(s); }

static void err(const char *what, const char *msg)
{
    out(what);
    out(": ");
    out(msg);
    out("\r\n");
    sf_failed = 1;
}

static void quit(int rc)
{
    ssh_disconnect();
    DosExit(rc);
}

static void usage(void)
{
    out("SCP [-r] [-O] [-q] [-v] [-4|-6] [-P Port] [-i Datei] Quelle... Ziel\r\n"
        "  Ferne Seite: [Benutzer@]Rechner:Pfad   -r Verzeichnisse mit Inhalt\r\n"
        "  -O altes Verfahren ohne SFTP           -q ohne Zeile je Datei\r\n");
    DosExit(255);
}

/* ---- Argumente ---------------------------------------------------------- */
/* "[Benutzer@]Rechner:Pfad" zerlegen -> Pfad, 0 = lokal */
static char *remote(char *s, char *u, char *h)
{
    char *p, *b = s, *at = 0;
    for (p = s; *p && *p != ':' && *p != '\\' && *p != '/' && *p != '['; p++)
        if (*p == '@')
            at = p;
    if (*p == '[' && (p == s || p[-1] == '@')) {
        b = p + 1;
        while (*p && *p != ']')
            p++;
        if (!*p || p[1] != ':')
            return 0;
        *p++ = 0;
    } else {
        if (*p != ':' || p == s || p == s + 1)  /* X: ist ein Laufwerk   */
            return 0;
        if (at)
            b = at + 1;
    }
    *p++ = 0;
    u[0] = 0;
    if (at) {
        *at = 0;
        scopy(u, s, 64);
    }
    scopy(h, b, 128);
    return p;
}

/* Wort k der Pfade (ohne Schalter) nach wrd -> 0 = gibt es nicht */
static int arg_n(unsigned k)
{
    char *a;
    for (a = skip(args); *a; a = next_word(a)) {
        if (*a == '-') {
            if ((a[1] == 'P' || a[1] == 'i') && a[2] <= ' ')
                a = next_word(a);
            continue;
        }
        if (!k--) {
            word(a, wrd, sizeof(wrd));
            return 1;
        }
    }
    return 0;
}

/* ---- Namen -------------------------------------------------------------- */
/* Namen vom Server fuer hier: nie ein Weg aus dem Zielverzeichnis hinaus
   (0 = ablehnen), auf FAT verbotene Zeichen werden "_" */
static int local_name(char *n)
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

static void rjoin(char *d, const char *dir, const char *n)
{
    unsigned l;
    if (d != dir)
        scopy(d, dir, RPL);
    l = slen(d);
    if (l && d[l - 1] != '/')
        scat(d, "/", RPL);
    scat(d, n, RPL);
}

static void cut_slash(char *p)          /* "/" am Ende weg                */
{
    unsigned l = slen(p);
    while (l > 1 && p[l - 1] == '/')
        p[--l] = 0;
}

/* Verzeichnis hier anlegen oder benutzen -> 0 ok */
static int local_dir(const char *p)
{
    if (is_dir(p) || !FAPI_FAILED(DosMkDir(p)))
        return 0;
    err(p, "Verzeichnis kann nicht angelegt werden.");
    return -1;
}

/* ---- Hinauf: lokale Quellen ablaufen ------------------------------------ */
static void (*put_file)(const char *l, const char *name);
static int  (*put_dir)(const char *name);       /* 0 ok, hinein           */
static void (*end_dir)(void);

static int on_tree(char *p, struct fapi_dirent *e, int what, int depth)
{
    (void)e;
    if (what == WT_LEAVE) {
        end_dir();
        return 0;
    }
    if (what == WT_DIR) {
        if (depth >= 24) {              /* walk_tree geht nicht tiefer    */
            err(p, "Zu tief verschachtelt.");
            return 0;
        }
        return put_dir(base_name(p)) ? 0 : WT_DESCEND;
    }
    put_file(p, base_name(p));
    return 0;
}

static void send_one(const char *l)
{
    static char tree[FAPI_PATHLEN + 2], nm[RPL];
    unsigned n;
    if (is_dir(l)) {
        if (!rec) {
            err(l, "ist ein Verzeichnis (-r fehlt).");
            return;
        }
        abs_path(l, tree);
        n = slen(tree);
        while (n > 3 && tree[n - 1] == '\\')
            tree[--n] = 0;
        scopy(nm, base_name(tree), sizeof(nm));
        if (!put_dir(nm))
            walk_tree(tree, on_tree);
        return;
    }
    scopy(nm, base_name((char *)l), sizeof(nm));
    put_file(l, nm);
}

static void send_all(void)
{
    static struct fapi_dirent de;
    static char dir[FAPI_PATHLEN + 2], pat[FAPI_PATHLEN + 2];
    unsigned k, n, hit;
    char *b;
    for (k = 0; k < nsrc && arg_n(k); k++) {
        scopy(src, wrd, sizeof(src));
        for (b = src; *b; b++)
            if (*b == '/')
                *b = '\\';
        n = slen(src);
        if (n > 1 && src[n - 1] == '\\' && src[n - 2] != ':')
            src[n - 1] = 0;
        if (!has_wild(src)) {
            send_one(src);
            continue;
        }
        scopy(dir, src, sizeof(dir));
        b = base_name(dir);
        scopy(pat, b, sizeof(pat));
        *b = 0;
        for (n = hit = 0; DosFindEntry(&de, n, dir[0] ? dir : 0) != FAPI_ERROR; n++) {
            if ((de.attr & 8) || de.name[0] == '.' || !match(de.name, pat))
                continue;
            hit = 1;
            if ((de.attr & 0x10) && !rec)
                continue;
            join(loc, dir, de.name, sizeof(loc));
            send_one(loc);
        }
        if (!hit)
            err(src, "Keine passenden Dateien.");
    }
}

/* ---- Hinauf ueber SFTP -------------------------------------------------- */
/* dst: Ziel; tdir: es ist ein vorhandenes Verzeichnis; cur/lev: Stand */
static int tdir;
static char cur[RPL];
static unsigned lev;

static void target(const char *name)    /* -> rp1                         */
{
    if (lev)
        rjoin(rp1, cur, name);
    else if (tdir)
        rjoin(rp1, dst, name);
    else
        scopy(rp1, dst, RPL);
}

static void s_put(const char *l, const char *name)
{
    target(name);
    sf_put(l, rp1);
}

static int s_dir(const char *name)
{
    target(name);
    if (sf_stat(rp1)) {
        if (sf_mkdir(rp1, rp1))
            return -1;
    } else if (!S_ISDIR(sf_perm)) {
        err(rp1, "ist kein Verzeichnis.");
        return -1;
    }
    scopy(cur, rp1, RPL);
    lev++;
    return 0;
}

static void s_end(void)
{
    if (--lev)
        *(char *)sf_base(cur) = 0;
    cut_slash(cur);
}

/* ---- Herunter ueber SFTP ------------------------------------------------ */
/* Liste der Arbeit, fern: je Eintrag Art ('f', 'd'), ferner Pfad, lokaler
   Pfad, beide mit 0 am Ende; Verzeichnisse haengen ihren Inhalt hinten an */
static char __far *wl;
static unsigned wn, wp;
static char ldir[FAPI_PATHLEN + 2], rdir[RPL], wpat[256];
static int hits;

static void wadd(char typ, const char *r, const char *l)
{
    unsigned need = slen(r) + slen(l) + 3, k;
    if (wn > QMAX - need && wp) {       /* Erledigtes vorn wegwerfen      */
        for (k = wp; k < wn; k++)
            wl[k - wp] = wl[k];
        wn -= wp;
        wp = 0;
    }
    if (wn > QMAX - need) {
        err(r, "Zu viele Dateien auf einmal.");
        return;
    }
    wl[wn++] = typ;
    do
        wl[wn++] = *r;
    while (*r++);
    do
        wl[wn++] = *l;
    while (*l++);
}

static void wget_s(char *d, unsigned max)
{
    unsigned k = 0;
    char c;
    do {
        c = wl[wp++];
        if (k < max)
            d[k++] = c;
    } while (c);
}

static void on_name(const char *nm, const char *ln)
{
    static char n[256];
    (void)ln;
    if (nm[0] == '.' && (!nm[1] || (nm[1] == '.' && !nm[2])))
        return;
    if (wpat[0] && (!sf_match(nm, wpat) || (nm[0] == '.' && wpat[0] != '.')))
        return;
    scopy(n, nm, sizeof(n));
    if (!local_name(n)) {
        err(nm, "Name abgelehnt.");
        return;
    }
    if (!S_ISDIR(sf_perm) && !S_ISREG(sf_perm)) {
        /* Verweise loest das OPEN auf, Geraete und Pipes nicht anfassen */
        if ((sf_perm & 0170000UL) != 0120000UL)
            return;
    } else if (S_ISDIR(sf_perm) && !rec)
        return;
    hits = 1;
    rjoin(rp1, rdir, nm);
    join(loc, ldir, n, sizeof(loc));
    wadd(S_ISDIR(sf_perm) ? 'd' : 'f', rp1, loc);
}

static void work(void)
{
    char t;
    while (wp < wn) {
        t = wl[wp++];
        wget_s(rdir, sizeof(rdir));
        wget_s(ldir, sizeof(ldir));
        if (t == 'f') {
            sf_get(rdir, ldir);
            continue;
        }
        if (!local_dir(ldir)) {
            wpat[0] = 0;
            sf_dir(rdir, on_name);
        }
    }
    wn = wp = 0;
}

static void fetch_s(const char *p, int ldst)
{
    static char n[RPL];
    if (p[0] == '~' && (!p[1] || p[1] == '/'))
        p += p[1] ? 2 : 1;
    if (*p == '/')
        scopy(rdir, p, RPL);
    else
        rjoin(rdir, home, p);
    cut_slash(rdir);
    if (has_wild(sf_base(rdir))) {
        scopy(wpat, sf_base(rdir), sizeof(wpat));
        *(char *)sf_base(rdir) = 0;
        scopy(ldir, dst, sizeof(ldir));
        hits = 0;
        sf_dir(rdir, on_name);
        if (!hits)
            err(p, "Keine passenden Dateien.");
        work();
        return;
    }
    if (sf_stat(rdir)) {
        err(p, "Nicht gefunden.");
        return;
    }
    if (S_ISDIR(sf_perm) && !rec) {
        err(p, "ist ein Verzeichnis (-r fehlt).");
        return;
    }
    if (ldst) {
        if (sf_realpath(rdir, n))       /* "." und ".." haben keinen Namen */
            return;
        scopy(src, sf_base(rdir), RPL);
        if (src[0] == '.' && (!src[1] || src[1] == '.'))
            scopy(src, sf_base(n), RPL);
        if (!local_name(src)) {
            if (n[1]) {
                err(p, "Name abgelehnt.");
                return;
            }
            scopy(loc, dst, sizeof(loc));       /* "/" selbst             */
        } else
            join(loc, dst, src, sizeof(loc));
    } else
        scopy(loc, dst, sizeof(loc));
    if (sf_stat(rdir))
        return;
    wadd(S_ISDIR(sf_perm) ? 'd' : 'f', rdir, loc);
    work();
}

/* ---- Altes Verfahren: Strom vom Server ---------------------------------- */
static int rd(void)                     /* ein Byte, -1 = Ende            */
{
    int ev;
    while (sf_ip >= sf_ilen) {
        sf_ip = sf_ilen = 0;
        ev = ssh_poll(500);
        if (sf_ilen)
            break;
        if (ev < 0 || ev == SSH_EV_CLOSE || ev == SSH_EV_EOF)
            return -1;
    }
    return sf_ib[sf_ip++];
}

static int rd_line(char *d, unsigned max)       /* bis \n -> Laenge, -1   */
{
    unsigned n = 0;
    int c;
    while ((c = rd()) != '\n') {
        if (c < 0)
            return -1;
        if (n < max - 1)
            d[n++] = (char)c;
    }
    d[n] = 0;
    return (int)n;
}

static void lost(void)
{
    out("scp: Verbindung getrennt.\r\n");
    quit(255);
}

static void w1(unsigned char c)
{
    if (ssh_write(&c, 1))
        lost();
}

/* Quittung: 0 ok, 1/2 Fehlertext */
static int ack(void)
{
    static char m[256];
    int c = rd();
    if (!c)
        return 0;
    if (c < 0) {
        out("scp: Der Server hat abgebrochen (gibt es dort scp?).\r\n");
        quit(255);
    }
    if (c != 1 && c != 2)
        m[0] = (char)c;
    if (rd_line(c == 1 || c == 2 ? m : m + 1, sizeof(m) - 1) < 0)
        lost();
    out(m);
    out("\r\n");
    sf_failed = 1;
    if (c != 1)
        quit(1);
    return -1;
}

/* Befehl mit Pfad: alles ausser Buchstaben, Ziffern und . / - _ ~ * ? mit \
   schuetzen, damit die Shell dort nichts anderes tut */
static void remote_cmd(const char *opt, const char *p)
{
    unsigned char *q = sf_ob + 4;
    const char *s;
    char c;
    for (s = "scp "; *s; )
        *q++ = *s++;
    if (rec)
        for (s = "-r "; *s; )
            *q++ = *s++;
    for (s = opt; *s; )
        *q++ = *s++;
    if (*p == '-')
        *q++ = '.', *q++ = '/';
    if (!*p)
        *q++ = '.';
    for (; *p; p++) {
        c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '.' || c == '/' || c == '-' || c == '_' || c == '~' || c == '*' || c == '?'))
            *q++ = '\\';
        *q++ = c;
    }
    ssh_put32(sf_ob, (unsigned)(q - sf_ob - 4));
    sf_ilen = sf_ip = 0;
    if (ssh_request("exec", sf_ob, (unsigned)(q - sf_ob), 1)) {
        out("scp: Der Server f\x81hrt keine Befehle aus.\r\n");
        quit(255);
    }
}

static unsigned hdr(const char *mode, unsigned long size, const char *name)
{
    static const unsigned long p10[] = { 1000000000UL, 100000000UL, 10000000UL,
        1000000UL, 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    unsigned n = 0, k, f = 0;
    char d;
    while (*mode)
        sf_ob[n++] = *mode++;
    for (k = 0; k < 10; k++) {
        for (d = '0'; size >= p10[k]; d++)
            size -= p10[k];
        if (d != '0' || f || k == 9) {
            sf_ob[n++] = d;
            f = 1;
        }
    }
    sf_ob[n++] = ' ';
    while (*name)
        sf_ob[n++] = *name++;
    sf_ob[n++] = '\n';
    return n;
}

static void o_put(const char *l, const char *name)
{
    unsigned long left, len = 0;
    unsigned h, n;
    h = DosOpen(l);
    if (FAPI_FAILED(h)) {
        err(l, "Datei nicht gefunden.");
        return;
    }
    fapi_call(FAPI_SEEK, h, (unsigned short)&len, 2);
    left = 0;
    DosSeek(h, &left);
    left = len;
    if (ssh_write(sf_ob, hdr("C0644 ", left, name)))
        lost();
    if (ack()) {
        DosClose(h);
        return;
    }
    if (!sf_quiet) {
        out("Sende ");
        out(l);
        out("\r\n");
    }
    sf_time(0);
    while (left) {
        n = left > CHUNK ? CHUNK : (unsigned)left;
        n = DosRead(h, sf_ob, n);
        if (FAPI_FAILED(n) || !n) {     /* Laenge ist zugesagt            */
            err(l, "Lesefehler.");
            quit(1);
        }
        if (ssh_write(sf_ob, n))
            lost();
        left -= n;
        sf_tick();
    }
    DosClose(h);
    w1(0);
    if (!ack() && !sf_quiet)
        sf_time(len);
}

static int o_dir(const char *name)
{
    if (ssh_write(sf_ob, hdr("D0755 ", 0, name)))
        lost();
    return ack();
}

static void o_end(void)
{
    if (ssh_write((const unsigned char *)"E\n", 2))
        lost();
    ack();
}

/* Dateien des Servers annehmen; ldst: dst ist ein Verzeichnis */
static void sink(const char *p, int ldst)
{
    static char m[300];
    char *n, *q;
    unsigned long left;
    unsigned h, k, r, depth = 0;
    int c, bad;
    scopy(ldir, dst, sizeof(ldir));
    for (;;) {
        w1(0);                          /* weiter                         */
next:   c = rd();
        if (c < 0)
            break;
        if (c == 1 || c == 2) {
            if (rd_line(m, sizeof(m)) < 0)
                break;
            out(m);
            out("\r\n");
            sf_failed = 1;
            if (c == 2)
                break;
            goto next;                  /* keine Quittung                 */
        }
        if (rd_line(m, sizeof(m)) < 0)
            break;
        if (c == 'T')                   /* Zeiten                         */
            continue;
        if (c == 'E') {
            if (!depth)
                goto proto;
            depth--;
            q = base_name(ldir);
            if (q > ldir && q[-1] == '\\' && q > ldir + 1 && q[-2] != ':')
                q--;
            *q = 0;
            if (!depth && !ldst)
                scopy(ldir, dst, sizeof(ldir));
            continue;
        }
        if (c != 'C' && c != 'D')
            goto proto;
        n = m;                          /* Rechte Laenge Name             */
        while (*n && *n != ' ')
            n++;
        n = skip(n);
        for (left = 0; *n >= '0' && *n <= '9'; n++)
            left = (left << 3) + (left << 1) + (*n - '0');
        if (*n++ != ' ')
            goto proto;
        /* nur, was verlangt war (ein fremder Server koennte anderes
           schicken) */
        q = (char *)sf_base(p);
        if (!depth && *q && *q != '.' && *q != '~' && !sf_match(n, q))
            goto proto;
        if (!local_name(n) || (c == 'D' && !rec))
            goto proto;
        if (depth || ldst)
            join(loc, ldir, n, sizeof(loc));
        else
            scopy(loc, dst, sizeof(loc));
        if (c == 'D') {
            if (local_dir(loc))
                quit(1);
            scopy(ldir, loc, sizeof(ldir));
            depth++;
            continue;
        }
        h = DosCreate(loc);
        bad = FAPI_FAILED(h);
        if (bad)
            err(loc, "Datei kann nicht angelegt werden.");
        else if (!sf_quiet) {
            out("Hole ");
            out(n);
            out(" -> ");
            out(loc);
            out("\r\n");
        }
        sf_time(0);
        w1(0);
        sf_size = left;
        while (left) {                  /* immer ganze 4 KB schreiben     */
            r = left > CHUNK ? CHUNK : (unsigned)left;
            for (k = 0; k < r; k++) {
                if ((c = rd()) < 0)
                    lost();
                sf_ob[k] = (unsigned char)c;
            }
            left -= r;
            sf_tick();
            if (!bad && DosWrite(h, sf_ob, r) != r) {
                err(loc, "Schreibfehler (Platte voll?).");
                bad = 1;
            }
        }
        if (!FAPI_FAILED(h) && sf_lclose(h) && !bad) {
            err(loc, "Schreibfehler, die Datei ist unvollst\x84ndig.");
            bad = 1;
        }
        if (!ack() && !bad && !sf_quiet)
            sf_time(sf_size);
    }
    return;
proto:
    out("scp: Unerwartete Antwort des Servers.\r\n");
    quit(255);
}

/* neuer Kanal fuer den naechsten Befehl */
static void again(void)
{
    if (ssh_close() || ssh_session())
        quit(255);
}

/* ---- Hauptprogramm ------------------------------------------------------ */
void main(void)
{
    static char h2[128], u2[64];
    char *a, *p;
    unsigned port = 22, k, sel;
    int ldst;

    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a)) {
        if (*a != '-') {
            nsrc++;
            continue;
        }
        if (a[1] == 'P' && a[2] <= ' ') {
            a = next_word(a);
            for (port = 0, p = a; *p >= '0' && *p <= '9'; p++)
                port = port * 10 + (*p - '0');
            if (!port)
                usage();
            continue;
        }
        if (a[1] == 'i' && a[2] <= ' ') {
            a = next_word(a);
            word(a, kfile, sizeof(kfile));
            ssh_keyfile = kfile;
            continue;
        }
        for (p = a + 1; *p > ' '; p++)
            if (*p == 'r') rec = 1;
            else if (*p == 'O') old = 1;
            else if (*p == 'q') sf_quiet = 1;
            else if (*p == 'v') ssh_verbose = 1;
            else if (*p == '4') ssh_fam = AF_INET;
            else if (*p == '6') ssh_fam = AF_INET6;
            else if (*p == 'p') out("scp: -p geht nicht, die Dateien bekommen die Zeit von jetzt.\r\n");
            else usage();
    }
    if (nsrc < 2)
        usage();
    nsrc--;
    arg_n(nsrc);
    p = remote(wrd, user, host);
    if (p) {
        up_ = 1;
        scopy(dst, p, sizeof(dst));
    } else
        scopy(dst, wrd, sizeof(dst));
    for (k = 0; k < nsrc; k++) {
        arg_n(k);
        p = remote(wrd, u2, h2);
        if (up_ ? p != 0 : p == 0) {
            out(up_ ? "scp: Von Rechner zu Rechner geht nicht.\r\n"
                    : "scp: Quelle und Ziel liegen beide hier (COPY, XCOPY).\r\n");
            DosExit(255);
        }
        if (up_)
            continue;
        if (!k) {
            scopy(host, h2, sizeof(host));
            scopy(user, u2, sizeof(user));
        } else if (!same(host, h2) || !same(user, u2)) {
            out("scp: Alle Quellen m\x81ssen auf demselben Rechner liegen.\r\n");
            DosExit(255);
        }
        if (has_wild(sf_base(p)))
            hits = 1;
    }
    ldst = !up_ && is_dir(dst);
    if (!up_ && !ldst && (nsrc > 1 || hits)) {
        err(dst, "ist kein Verzeichnis.");
        DosExit(255);
    }
    if (!up_) {
        sel = DosAllocSeg(0);
        if (FAPI_FAILED(sel)) {
            out("Zu wenig Speicher.\r\n");
            DosExit(255);
        }
        wl = (char __far *)((unsigned long)sel << 16);
    }
    sf_connect(host, port, user);
    if (!old && sf_start()) {
        if (ssh_verbose)
            out("Kein SFTP auf dem Server, altes Verfahren.\r\n");
        old = 1;
        again();
    }
    if (old) {
        if (up_) {
            remote_cmd(nsrc > 1 ? "-d -t " : "-t ", dst);
            ack();
            put_file = o_put;
            put_dir = o_dir;
            end_dir = o_end;
            send_all();
        } else
            for (k = 0; k < nsrc; k++) {
                if (k)
                    again();
                arg_n(k);
                p = remote(wrd, u2, h2);
                remote_cmd("-f ", p);
                sink(p, ldst);
            }
        quit(sf_failed);
    }
    if (sf_realpath(".", home))
        scopy(home, "/", sizeof(home));
    if (up_) {
        p = dst;
        if (p[0] == '~' && (!p[1] || p[1] == '/'))
            p += p[1] ? 2 : 1;
        if (*p == '/')
            scopy(rp1, p, RPL);
        else
            rjoin(rp1, home, p);
        k = slen(rp1);
        scopy(dst, rp1, sizeof(dst));
        cut_slash(dst);
        tdir = !sf_stat(dst) && S_ISDIR(sf_perm);
        arg_n(0);
        if (!tdir && (nsrc > 1 || has_wild(wrd) || (rp1[k - 1] == '/' && !rec))) {
            err(dst, "ist kein Verzeichnis.");
            quit(1);
        }
        put_file = s_put;
        put_dir = s_dir;
        end_dir = s_end;
        send_all();
    } else
        for (k = 0; k < nsrc; k++) {
            arg_n(k);
            p = remote(wrd, u2, h2);
            fetch_s(p, ldst);
        }
    quit(sf_failed);
}
