/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SFTP.EXE - Dateien ueber SSH uebertragen (SFTP Version 3,
 * draft-ietf-secsh-filexfer-02, eigene Umsetzung; Transport apps/ssh.c):
 *   SFTP [-P Port] [-l Benutzer] [-i Schl.] [-b Datei] [-4|-6] [-v] [Benutzer@]Rechner
 * Befehle (wie das sftp von OpenSSH): ls [-l] [Pfad], dir, cd, pwd, lcd,
 * lpwd, get Datei [lokal], put Datei [fern], mget Muster, mput Muster,
 * rm/del, mkdir/md, rmdir/rd, rename/ren Alt Neu, chmod Modus Datei,
 * !Befehl (lokal ueber COMSPEC), help/?, bye/exit/quit.
 * -b liest die Befehle aus einer Datei (sonst Tastatur bzw. umgeleitete
 * Standardeingabe). ERRORLEVEL: 0 ok, 1 ein Befehl scheiterte, 255
 * Verbindung/Anmeldung.
 */
#include "fapi.h"
#include "util.h"
#include <i86.h>
#include "ssh.h"
#include "sftpc.h"

static char args[FAPI_ARGLEN], host[128], user[64], kfile[128], line[300];
static char rcwd[512], path[600], path2[600], lname[FAPI_PATHLEN + 2];
static unsigned scr = 0xFFFF, ilen_in, ipos_in, ieof;
static char inb[256];

static void out(const char *s) { puts(s); }

/* fernen Pfad bilden: absolut oder rcwd/arg */
static void rpath(char *d, const char *a)
{
    if (*a == '/')
        scopy(d, a, 512);
    else {
        scopy(d, rcwd, 512);
        if (slen(d) && d[slen(d) - 1] != '/')
            scat(d, "/", 512);
        scat(d, a, 512);
    }
}

/* ---- Verzeichnis -------------------------------------------------------- */
static int lng;                         /* ls -l                          */
static unsigned col;

static void show(const char *nm, const char *ln)
{
    unsigned w;
    if (lng) {
        out(ln[0] ? ln : nm);
        out("\r\n");
        return;
    }
    if (nm[0] == '.')
        return;
    w = slen(nm) + S_ISDIR(sf_perm);
    if (col && col + w > 78) {
        out("\r\n");
        col = 0;
    }
    out(nm);
    if (S_ISDIR(sf_perm))
        out("/");
    col += w;
    do
        out(" ");
    while (++col % 16 && col < 79);     /* 80 Spalten braechen selbst um  */
}

static void list(const char *dir)
{
    col = 0;
    sf_dir(dir, show);
    if (col)
        out("\r\n");
}

static void do_get(const char *rem, const char *loc)
{
    rpath(path, rem);
    sf_get(path, loc && *loc ? loc : sf_base(path));
}

static void do_put(const char *loc, const char *rem)
{
    rpath(path, rem && *rem ? rem : sf_base(base_name((char *)loc)));
    sf_put(loc, path);
}

static void mget_one(const char *n)
{
    static char rn[512];
    char *s;
    scopy(rn, path2, sizeof(rn));
    s = (char *)sf_base(rn);
    *s = 0;
    scat(rn, n, sizeof(rn));
    {   /* do_get nutzt path und ib - Namen vorher sichern */
        static char nn[256];
        scopy(nn, n, sizeof(nn));
        if (sf_local(nn))
            do_get(rn, nn);
        else {                          /* wollte aus dem Verzeichnis hinaus */
            out(n);
            out(": Name nicht erlaubt\r\n");
            sf_failed = 1;
        }
    }
}

/* mget: erst alle Namen sammeln (die Liste belegt ib), dann holen */
static unsigned nsel, nn_len;           /* Namen fuer mget: eigenes Segment */
#define NAMES_MAX 0xFF00U
#define NAMES     ((char __far *)MK_FP(nsel, 0))
static char npat[256];
static int nn_full;
static void collect(const char *n, const char *ln)
{
    unsigned l = slen(n), i;
    (void)ln;
    if (!S_ISREG(sf_perm) || !sf_match(n, npat))
        return;
    if (nn_len > NAMES_MAX - l - 1) {
        if (!nn_full)
            out("Zu viele Dateien - es fehlen welche.\r\n");
        nn_full = sf_failed = 1;
        return;
    }
    for (i = 0; i <= l; i++)
        NAMES[nn_len++] = n[i];
}

static void do_mget(const char *pat)
{
    static char dir[512];
    static char one[256];
    unsigned k, i;
    nsel = DosAllocSeg(0);
    if (FAPI_FAILED(nsel) || !nsel) {
        out("Zu wenig Speicher.\r\n");
        sf_failed = 1;
        return;
    }
    nn_full = 0;
    rpath(path2, pat);
    scopy(dir, path2, sizeof(dir));
    scopy(npat, sf_base(path2), sizeof(npat));
    *(char *)sf_base(dir) = 0;
    if (!dir[0])
        scopy(dir, "/", sizeof(dir));
    nn_len = 0;
    sf_dir(dir, collect);
    if (!nn_len) {
        out("Keine passenden Dateien.\r\n");
        sf_failed = 1;
    }
    for (k = 0; k < nn_len; ) {
        for (i = 0; (one[i] = NAMES[k++]) != 0; )
            if (i < sizeof(one) - 1)
                i++;
        mget_one(one);
    }
    DosFreeSeg(nsel);
}

static void do_mput(const char *pat)
{
    static struct fapi_dirent de;
    static char dir[FAPI_PATHLEN + 2], fn[FAPI_PATHLEN + 2];
    char *b;
    unsigned n, hit = 0;
    scopy(dir, pat, sizeof(dir));
    b = base_name(dir);
    scopy(fn, b, sizeof(fn));           /* Muster                         */
    *b = 0;
    for (n = 0; !FAPI_FAILED(DosFindEntry(&de, n, dir[0] ? dir : 0)); n++) {
        if (de.attr & 0x18)
            continue;
        if (!match(de.name, fn))
            continue;
        join(lname, dir, de.name, sizeof(lname));
        do_put(lname, de.name);
        hit = 1;
    }
    if (!hit) {
        out("Keine passenden Dateien.\r\n");
        sf_failed = 1;
    }
}

/* ---- Eingabe ------------------------------------------------------------ */
static int in_byte(void)
{
    unsigned h = scr != 0xFFFF ? scr : STDIN, r;
    if (ipos_in >= ilen_in) {
        r = DosRead(h, inb, sizeof(inb));
        if (r == 0 || FAPI_FAILED(r))
            return -1;
        ilen_in = r;
        ipos_in = 0;
    }
    return (unsigned char)inb[ipos_in++];
}

static int get_line(void)
{
    unsigned n = 0, c;
    int k;
    if (scr != 0xFFFF || DosQHandType(STDIN) != HT_CONSOLE) {
        if (ieof)
            return -1;
        while ((k = in_byte()) >= 0 && k != '\n')
            if (k != '\r' && n < sizeof(line) - 1)
                line[n++] = (char)k;
        line[n] = 0;
        if (k < 0) {
            ieof = 1;
            if (!n)
                return -1;
        }
        out(line);
        out("\r\n");
        return 0;
    }
    for (;;) {
        c = KbdCharIn();
        k = c >> 8;
        c &= 0xFF;
        if (KEY_EXT(c, k))              /* Pfeil-, Funktionstaste        */
            continue;
        if (c == '\r')
            break;
        if (c == '\b') {
            if (n) {
                n--;
                VioWrtTTY("\b \b", 3);
            }
        } else if (c == 27) {
            while (n) {
                n--;
                VioWrtTTY("\b \b", 3);
            }
        } else if (c >= ' ' && n < sizeof(line) - 1) {
            line[n++] = (char)c;
            VioWrtTTY(line + n - 1, 1);
        }
    }
    line[n] = 0;
    VioWrtTTY("\r\n", 2);
    return 0;
}

static void help(void)
{
    out("ls [-l] [Pfad]   Inhalt (dir = ls -l)    cd Pfad    pwd\r\n"
        "lcd Pfad         lokales Verzeichnis     lpwd\r\n"
        "get Datei [lokal]   put Datei [fern]     mget Muster   mput Muster\r\n"
        "rm Datei   mkdir Verz.   rmdir Verz.   rename Alt Neu   chmod Modus Datei\r\n"
        "!Befehl          lokaler Befehl          bye, exit, quit: Ende\r\n");
}

static int is(const char *w, const char *a, const char *b)
{
    return same(w, a) || (b && same(w, b));
}

static void run_local(const char *c)
{
    static char cl[FAPI_PATHLEN + FAPI_ARGLEN];
    if (FAPI_FAILED(DosGetEnv("COMSPEC", cl, FAPI_PATHLEN)) || !cl[0])
        scopy(cl, "CMD.EXE", sizeof(cl));
    scat(cl, " /C ", sizeof(cl));
    scat(cl, c, sizeof(cl));
    DosExecPgm(cl, EXEC_SYNC);
}

static void command(void)
{
    static char w[32], a1[300], a2[300];
    unsigned char t;
    unsigned char *q;
    char *p = skip(line);
    unsigned long mode;
    if (!*p)
        return;
    if (*p == '!') {
        run_local(p + 1);
        return;
    }
    p = word(p, w, sizeof(w));
    p = skip(p);
    p = word(p, a1, sizeof(a1));
    p = skip(p);
    word(p, a2, sizeof(a2));
    if (is(w, "bye", "exit") || is(w, "quit", 0)) {
        ssh_disconnect();
        DosExit(sf_failed);
    } else if (is(w, "help", "?"))
        help();
    else if (is(w, "pwd", 0)) {
        out("Fernes Verzeichnis: ");
        out(rcwd);
        out("\r\n");
    } else if (is(w, "lpwd", 0)) {
        DosQCurDir(lname);
        out("Lokales Verzeichnis: ");
        out(lname);
        out("\r\n");
    } else if (is(w, "lcd", 0)) {
        if (FAPI_FAILED(DosChDir(a1))) {
            out("Verzeichnis nicht gefunden.\r\n");
            sf_failed = 1;
        }
    } else if (is(w, "cd", 0)) {
        rpath(path, a1[0] ? a1 : ".");
        if (!sf_realpath(path, path2)) {
            t = sf_path(FX_STAT, path2);
            if (t == FX_ATTRS) {
                sf_attrs();
                if ((sf_perm & 0170000UL) == 0040000UL || !sf_perm)
                    scopy(rcwd, path2, sizeof(rcwd));
                else {
                    out("Kein Verzeichnis.\r\n");
                    sf_failed = 1;
                }
            } else
                sf_status(t, a1);
        }
    } else if (is(w, "ls", "dir")) {
        lng = same(w, "dir");
        if (same(a1, "-l")) {
            lng = 1;
            scopy(a1, a2, sizeof(a1));
        }
        rpath(path2, a1[0] ? a1 : ".");
        list(path2);
    } else if (is(w, "get", 0) && a1[0])
        do_get(a1, a2);
    else if (is(w, "put", 0) && a1[0])
        do_put(a1, a2);
    else if (is(w, "mget", 0) && a1[0])
        do_mget(a1);
    else if (is(w, "mput", 0) && a1[0])
        do_mput(a1);
    else if (is(w, "rm", "del") && a1[0]) {
        rpath(path, a1);
        sf_status(sf_path(FX_REMOVE, path), a1);
    } else if (is(w, "rmdir", "rd") && a1[0]) {
        rpath(path, a1);
        sf_status(sf_path(FX_RMDIR, path), a1);
    } else if (is(w, "mkdir", "md") && a1[0]) {
        rpath(path, a1);
        sf_mkdir(path, a1);
    } else if (is(w, "rename", "ren") && a1[0] && a2[0]) {
        rpath(path, a1);
        rpath(path2, a2);
        q = sf_head(FX_RENAME);
        q = ssh_putstr(q, path, slen(path));
        q = ssh_putstr(q, path2, slen(path2));
        if (!sf_xmit((unsigned)(q - sf_ob)))
            sf_status(sf_reply(), a1);
    } else if (is(w, "chmod", 0) && a1[0] && a2[0]) {
        for (mode = 0, p = a1; *p >= '0' && *p <= '7'; p++)
            mode = mode * 8 + (*p - '0');
        rpath(path, a2);
        q = sf_head(FX_SETSTAT);
        q = ssh_putstr(q, path, slen(path));
        q = ssh_put32(q, 4);
        q = ssh_put32(q, mode);
        if (!sf_xmit((unsigned)(q - sf_ob)))
            sf_status(sf_reply(), a2);
    } else {
        out("Unbekannter Befehl oder Angabe fehlt (help zeigt die Befehle).\r\n");
        sf_failed = 1;
    }
}

static void usage(void)
{
    VioWrtTTY("SFTP [-P Port] [-l Benutzer] [-i Schl.] [-b Datei] [-4|-6] [-v] [Benutzer@]Rechner\r\n", 86);
    DosExit(255);
}

void main(void)
{
    char *a, *at;
    unsigned port = 22;

    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a)) {
        if (*a == '-' && a[1] == '4' && a[2] <= ' ') ssh_fam = AF_INET;
        else if (*a == '-' && a[1] == '6' && a[2] <= ' ') ssh_fam = AF_INET6;
        else if (*a == '-' && a[1] == 'v' && a[2] <= ' ') ssh_verbose = 1;
        else if (*a == '-' && (a[1] == 'P' || a[1] == 'p') && a[2] <= ' ') {
            a = next_word(a);
            for (port = 0; *a >= '0' && *a <= '9'; a++)
                port = port * 10 + (*a - '0');
            if (!port)
                usage();
        } else if (*a == '-' && a[1] == 'l' && a[2] <= ' ') {
            a = next_word(a);
            word(a, user, sizeof(user));
        } else if (*a == '-' && a[1] == 'i' && a[2] <= ' ') {
            a = next_word(a);
            word(a, kfile, sizeof(kfile));
            ssh_keyfile = kfile;
        } else if (*a == '-' && a[1] == 'b' && a[2] <= ' ') {
            a = next_word(a);
            word(a, lname, sizeof(lname));
            scr = DosOpen(lname);
            if (FAPI_FAILED(scr)) {
                VioWrtTTY("Befehlsdatei nicht gefunden.\r\n", 30);
                DosExit(255);
            }
        } else if (*a == '-' || *a == '/')
            usage();
        else if (!host[0]) {
            word(a, host, sizeof(host));
            for (at = host; *at && *at != '@'; at++)
                ;
            if (*at) {
                *at = 0;
                scopy(user, host, sizeof(user));
                scopy(host, at + 1, sizeof(host));
            }
        } else
            usage();
    }
    if (!host[0])
        usage();
    sf_connect(host, port, user);
    if (sf_start()) {
        ssh_out("sftp: Der Server bietet kein SFTP an.\r\n");
        ssh_disconnect();
        DosExit(255);
    }
    if (sf_realpath(".", rcwd))
        scopy(rcwd, "/", sizeof(rcwd));
    out("Verbunden mit ");
    out(host);
    out(". help zeigt die Befehle.\r\n");
    for (;;) {
        out("sftp> ");
        if (get_line() < 0)
            break;
        command();
    }
    ssh_disconnect();
    DosExit(sf_failed);
}
