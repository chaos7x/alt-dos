/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * LSOF.EXE - wer hat was offen? Bedienung und Spalten wie lsof von Unix,
 * eigener Code:
 *
 *   LSOF                 offene Dateien und aktuelle Verzeichnisse aller
 *                        Programme, zuletzt was dem Kernel gehoert
 *   LSOF Datei|Ordner|X: ...  nur, was diese Datei, diesen Ordner (samt
 *                        allem darunter) oder dieses Laufwerk festhaelt
 *   LSOF -p n,... | -c NAME | -i | -t | -o | --all
 *
 * Mehrere Angaben schraenken gemeinsam ein (lsof braucht dafuer -a, das
 * hier angenommen wird). Rueckgabewert 0 = etwas gefunden, 1 = nichts.
 *
 * Verglichen wird, was hinter SUBST, JOIN und MOUNT= wirklich liegt; 8.3-
 * Namen (PROGRA~1) werden dafuer nachgeschlagen. Die Daten liefert der
 * Kernel (DosProc PROC_FILES, kernel/oflist.c), PROCFS braucht es nicht.
 */
#include "fapi.h"
#include "util.h"
#define NET_NO_PTON
#include "net.h"
#define PR_NOTWO
#include "proc.h"

#define NARG    8                       /* Dateien/Ordner je Aufruf       */

static struct fapi_ofile of;
static struct fapi_sockinfo si;
static struct fapi_dirent_s de;
static char args[FAPI_ARGLEN], w[FAPI_ARGLEN];
static char want[NARG][FAPI_PATHLEN];   /* echter Pfad, gross             */
static char shown[NARG][FAPI_PATHLEN];  /* wie genannt, gross             */
static unsigned char hit[NARG];
static unsigned nwant;
static char name[FAPI_CURDIRLEN + 60];  /* Spalte NAME                    */
static char real[FAPI_CURDIRLEN], t1[FAPI_CURDIRLEN], t2[FAPI_CURDIRLEN];
static unsigned char psel[NP + 1];      /* -p; NP = Kernel                */
static int pany, only_net, terse, offs, cons;
static char cname[14];

static void usage(void)
{
    puts("Zeigt, welches Programm welche Dateien und Ordner offen h\x84lt.\r\n\r\n"
         "LSOF [-p PID[,PID...]] [-c Name] [-i] [-o] [-t] [--all] [Datei|Ordner|LW: ...]\r\n\r\n"
         "  Datei, Ordner, LW:  nur, was sie festh\x84lt (Ordner samt Inhalt)\r\n"
         "  -p      nur die genannten PIDs (siehe PS -e)\r\n"
         "  -c      nur Programme, deren Name so beginnt\r\n"
         "  -i      nur Netzverbindungen\r\n"
         "  -o      Stelle in der Datei statt der Gr\x94\xE1" "e\r\n"
         "  -t      nur die PIDs\r\n"
         "  --all   auch Bildschirm und Tastatur (CON)\r\n\r\n"
         "FD: cwd = aktuelles Verzeichnis, dir = gemerktes Verzeichnis eines anderen\r\n"
         "Laufwerks, sonst das Handle mit r (lesen), w (schreiben) oder u (beides).\r\n");
}

/* ---- Pfade --------------------------------------------------------------- */
/* "C:\\A\\..\\B" -> "C:\\B", gross; ohne '\\' am Ende */
static void norm(char *p)
{
    unsigned i, o;
    for (i = 3, o = 3; p[i]; ) {
        if (p[i] == '\\')
            i++;
        else if (p[i] == '.' && (p[i + 1] == '\\' || !p[i + 1]))
            i++;
        else if (p[i] == '.' && p[i + 1] == '.' && (p[i + 2] == '\\' || !p[i + 2])) {
            i += 2;
            if (o > 3)
                o--;
            while (o > 3 && p[o - 1] != '\\')
                o--;
        } else {
            while (p[i] && p[i] != '\\')
                p[o++] = up(p[i++]);
            if (p[i])
                p[o++] = p[i++];
        }
    }
    if (o > 3 && p[o - 1] == '\\')
        o--;
    p[o] = 0;
}

/* liegt p in dir (oder ist es)? -> Laenge von dir, sonst 0 */
static unsigned under(const char *p, const char *dir)
{
    unsigned i;
    for (i = 0; dir[i]; i++)
        if (up(p[i]) != up(dir[i]))
            return 0;
    return i && (dir[i - 1] == '\\' || !p[i] || p[i] == '\\') ? i : 0;
}

/* a = dir + Rest (a hoechstens FAPI_CURDIRLEN) */
static void glue(char *a, const char *dir, const char *rest)
{
    unsigned n;
    scopy(t2, dir, sizeof(t2));
    n = slen(t2);
    while (*rest == '\\')
        rest++;
    if (*rest && n && t2[n - 1] != '\\')
        scat(t2, "\\", sizeof(t2));
    scat(t2, rest, sizeof(t2));
    scopy(a, t2, FAPI_PATHLEN);
}

/* 8.3-Namen (mit ~) durch die langen ersetzen, soweit es sie gibt */
static void longify(char *p)
{
    unsigned i, a, n, tail;
    for (i = 0; p[i] && p[i] != '~'; i++)
        ;
    if (!p[i])
        return;
    for (a = 3; p[a]; a = i + 1) {
        for (i = a, n = 0; p[i] && p[i] != '\\'; i++)
            if (p[i] == '~')
                n = 1;
        if (n) {
            tail = i;
            scopy(t1, p + a, i - a + 1);        /* der eine Name          */
            scopy(t2, p, a + 1);                /* sein Verzeichnis       */
            if (a > 3)
                t2[a - 1] = 0;
            for (n = 0; !FAPI_FAILED(fapi_call(FAPI_FINDENTRY, (unsigned short)&de,
                                               n | FIND_SNAME, (unsigned short)t2)); n++)
                if (de.sname[0] && same(de.sname, t1)) {
                    if (a + slen(de.name) + slen(p + tail) >= FAPI_PATHLEN)
                        return;
                    scopy(t1, p + tail, sizeof(t1));
                    scopy(p + a, de.name, FAPI_PATHLEN - a);
                    i = a + slen(de.name);
                    scopy(p + i, t1, FAPI_PATHLEN - i);
                    break;
                }
        }
        if (!p[i])
            break;
    }
    for (i = 0; p[i]; i++)
        p[i] = up(p[i]);
}

/* was hinter SUBST, JOIN und MOUNT= liegt; eingehaengte Laufwerke ohne
   Buchstaben heissen hier '[', '\\', ... ('A' + Nummer) */
static void resolve(char *p)
{
    unsigned d, n;
    norm(p);
    if (DosQSubst((unsigned)(p[0] - 'A'), t1) == 0)
        glue(p, t1, p + 3);
    longify(p);
    for (d = 0; d < 32; d++)
        if (DosQJoin(d, t1) == 0 && (n = under(p, t1)) != 0) {
            scopy(t1, "A:\\", 4);
            t1[0] = (char)('A' + d);
            glue(p, t1, p + n);
            break;
        }
}

static void add_want(char *s)
{
    char *p;
    unsigned i;
    if (nwant == NARG) {
        puts("lsof: h\x94" "chstens 8 Dateien oder Ordner\r\n");
        DosExit(2);
    }
    for (i = 0; s[i]; i++)
        if (s[i] == '/')
            s[i] = '\\';
    p = shown[nwant];
    if (s[0] && s[1] == ':' && !s[2]) {         /* ganzes Laufwerk        */
        p[0] = up(s[0]);
        scopy(p + 1, ":\\", 3);
    } else
        abs_path(s, p);
    norm(p);
    scopy(want[nwant], p, FAPI_PATHLEN);
    resolve(want[nwant]);
    nwant++;
}

/* gehoert der Eintrag (name = sichtbarer, real = echter Pfad) dazu? */
static int wanted(void)
{
    unsigned i, r = 0;
    for (i = 0; i < nwant; i++)
        if (under(real, want[i]) || under(name, shown[i]))
            hit[i] = 1, r = 1;
    return r;
}

/* ---- Ausgabe ------------------------------------------------------------- */
static void col(const char *s, unsigned n)
{
    unsigned k = slen(s);
    puts(s);
    for (; k < n; k++)
        puts(" ");
}

static void rcol(const char *s, unsigned n)
{
    unsigned k;
    for (k = slen(s); k < n; k++)
        puts(" ");
    puts(s);
}

static void add_num(char *o, unsigned long v)
{
    pr_num(o + slen(o), v, 0);
}

static void add_addr(const unsigned char *a, unsigned fam, unsigned port)
{
    unsigned i;
    int four = net_is4(a);
    for (i = 0; i < 16 && !a[i]; i++)
        ;
    if (i == 16)
        scat(name, "*", sizeof(name));
    else {
        if (!four)
            scat(name, "[", sizeof(name));
        net_ntop(a, name + slen(name));
        if (!four)
            scat(name, "]", sizeof(name));
    }
    scat(name, ":", sizeof(name));
    if (port)
        add_num(name, port);
    else
        scat(name, "*", sizeof(name));
    (void)fam;
}

/* Spalte NAME und TYPE; real = echter Pfad oder "" */
static const char *describe(void)
{
    const char *ty = "CHR";
    char d[4];

    real[0] = name[0] = 0;
    d[0] = (char)('A' + of.drive);
    d[1] = ':';
    d[2] = '\\';
    d[3] = 0;
    switch (of.kind) {
    case OFK_FILE:
    case OFK_DIR:
        glue(real, d, of.path);
        scopy(name, real, sizeof(name));
        if (DosQJoin(of.drive, t1) == 0)        /* unter seinem Ordner    */
            glue(name, t1, of.path);
        else if (of.drive >= 26)
            name[0] = '-';
        if (of.kind == OFK_DIR || nwant)
            resolve(real);
        return of.kind == OFK_DIR ? "DIR" : "REG";
    case OFK_DRIVE:
        if (of.flags & OFF_DISK) {
            scopy(name, "Platte ", sizeof(name));
            add_num(name, of.drive);
        } else {
            scopy(real, d, sizeof(real));
            d[2] = 0;
            scopy(name, d, sizeof(name));
        }
        if (of.flags & OFF_LOCK)
            scat(name, " (gesperrt)", sizeof(name));
        return "BLK";
    case OFK_CON:
        scopy(name, "CON", sizeof(name));
        break;
    case OFK_NUL:
        scopy(name, "NUL", sizeof(name));
        break;
    case OFK_LPT:
    case OFK_COM:
        scopy(name, of.kind == OFK_LPT ? "LPT" : "COM", sizeof(name));
        add_num(name, of.drive + 1U);
        break;
    case OFK_PIPER:
    case OFK_PIPEW:
    case OFK_NPIPE:
        ty = "FIFO";
        if (of.kind != OFK_NPIPE) {
            scopy(name, "Pipe ", sizeof(name));
            add_num(name, of.id);
            break;
        }
        scopy(name, of.path, sizeof(name));
        scat(name, of.flags & OFF_SERVER ? " (Server)" : " (Client)", sizeof(name));
        break;
    case OFK_SOCK:
        ty = "sock";
        si.idx = of.id;
        if (DosNet(NET_SOCKLIST, &si, sizeof(si)) || !si.type)
            break;
        ty = si.family == AF_INET6 ? "IPv6" : "IPv4";
        scopy(name, si.type == SOCK_STREAM ? "TCP " : "UDP ", sizeof(name));
        add_addr(si.laddr, si.family, si.lport);
        if (si.rport) {
            scat(name, "->", sizeof(name));
            add_addr(si.raddr, si.family, si.rport);
        }
        if (si.type == SOCK_STREAM && si.state == 1)
            scat(name, " (LISTEN)", sizeof(name));
        else if (si.type == SOCK_STREAM && si.state == 4)
            scat(name, " (ESTABLISHED)", sizeof(name));
        break;
    }
    return ty;
}

static void show(const char *ty)
{
    static int head;
    char b[16], *o = b;
    if (!head) {
        puts("COMMAND       PID  FD   TYPE  ");
        puts(offs ? "   OFFSET" : "     SIZE");
        puts("  NAME\r\n");
        head = 1;
    }
    col(of.pid == OFL_KERNEL ? "Kernel" : pt[of.pid].p.name, 13);
    if (of.pid == OFL_KERNEL)
        scopy(b, "-", sizeof(b));
    else
        pr_num(b, of.pid, 0);
    rcol(b, 4);
    puts(" ");
    if (of.fd == OFD_CWD)
        scopy(b, "cwd", sizeof(b));
    else if (of.fd == OFD_DCWD)
        scopy(b, "dir", sizeof(b));
    else if (of.fd == OFD_NONE)
        scopy(b, "-", sizeof(b));
    else {
        o = pr_num(b, of.fd, 0);
        *o++ = of.kind == OFK_FILE ? (of.flags & OFF_WRITE ? 'u' : 'r') :
               of.kind == OFK_PIPER ? 'r' : of.kind == OFK_PIPEW ? 'w' : 'u';
        *o = 0;
    }
    rcol(b, 4);
    puts("  ");
    col(ty, 6);
    b[0] = 0;
    if (of.kind == OFK_FILE)
        pr_num(b, offs ? of.pos : of.size, 0);
    rcol(b, 9);
    puts("  ");
    puts(name);
    puts("\r\n");
}

static int starts(const char *s, const char *p)
{
    while (*p && up(*s) == up(*p))
        s++, p++;
    return !*p;
}

static void pids(const char *s)
{
    unsigned v, n;
    while (*s) {
        for (v = 0, n = 0; *s >= '0' && *s <= '9'; s++, n++)
            v = v * 10 + (unsigned)(*s - '0');
        if (n && v < NP)
            psel[v] = 1;
        if (!n)
            s++;                        /* Trenner (Komma)                */
    }
    pany = 1;
}

void main(void)
{
    char *a;
    unsigned self = NP, found = 0, last = 0xFFFF, i;
    int next = 0;                       /* 'p', 'c': Wert folgt           */
    const char *ty;

    DosGetArgs(args);
    for (a = skip(args); *a; ) {
        a = word(a, w, sizeof(w));
        if (next == 'p')
            pids(w);
        else if (next == 'c')
            scopy(cname, w, sizeof(cname));
        if (next) {
            next = 0;
            continue;
        }
        if ((w[0] == '/' || w[0] == '-') && (w[1] == '?' || w[1] == 'h') && !w[2]) {
            usage();
            return;
        }
        if (same(w, "--all"))
            cons = 1;
        else if (w[0] == '+' && up(w[1]) == 'D' && !w[2])
            ;                           /* +D Ordner: gilt hier immer     */
        else if (w[0] == '-') {
            if (w[1] == 'p' || w[1] == 'c') {
                if (!w[2])
                    next = w[1];
                else if (w[1] == 'p')
                    pids(w + 2);
                else
                    scopy(cname, w + 2, sizeof(cname));
                continue;
            }
            for (i = 1; w[i]; i++)
                if (w[i] == 'i')
                    only_net = 1;
                else if (w[i] == 't')
                    terse = 1;
                else if (w[i] == 'o')
                    offs = 1;
                else if (w[i] != 'a' && w[i] != 'n' && w[i] != 'P') {
                    puts("lsof: unbekannter Schalter ");
                    puts(w);
                    puts("\r\n");
                    DosExit(2);
                }
            if (i == 1) {
                usage();
                DosExit(2);
            }
        } else
            add_want(w);
    }
    if (next) {
        usage();
        DosExit(2);
    }
    pr_read();
    for (i = 0; i < NP; i++)
        if (pu[i] && (pt[i].p.flags & PROC_SELF))
            self = i;
    of.next = 0;
    while (DosProc(PROC_FILES, OFL_ALL, &of) == 0) {
        i = of.pid == OFL_KERNEL ? NP : of.pid;
        if (i < NP && !pu[i])
            continue;                   /* eben erst gestartet            */
        if (pany ? !psel[i] : i == self)
            continue;                   /* sich selbst nur auf Wunsch     */
        if (cname[0] && (i == NP || !starts(pt[i].p.name, cname)))
            continue;
        if (only_net && of.kind != OFK_SOCK)
            continue;
        if (of.kind == OFK_CON && !cons)
            continue;
        ty = describe();
        if (nwant && !wanted())
            continue;
        found = 1;
        if (!terse)
            show(ty);
        else if (i < NP && i != last) {
            last = i;
            name[0] = 0;
            add_num(name, i);
            puts(name);
            puts("\r\n");
        }
    }
    if (!terse) {
        for (i = 0; i < nwant; i++)
            if (!hit[i]) {
                puts(shown[i]);
                puts(" - von keinem Programm offen\r\n");
            }
        if (!found && !nwant)
            puts("Nichts offen.\r\n");
    }
    DosExit(found ? 0 : 1);
}
