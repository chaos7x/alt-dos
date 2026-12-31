/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SFTP-Dienst fuer SSHSRV.EXE (6.9), eigene Umsetzung nach
 * draft-ietf-secsh-filexfer-02 (Version 3, wie OpenSSH) mit den
 * Erweiterungen posix-rename@openssh.com und limits@openssh.com.
 *
 * Pfade: "/" listet die Laufwerke, "/C:/DOS/X.TXT" (auch "C:/..." und
 * "/c/..."), alles andere gilt ab dem Startlaufwerk. Namen gehen als UTF-8
 * hinaus und in der Codepage des Systems auf die Platte.
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "util.h"
#include "arcutil.h"
#include "tz.h"
#include "ssh.h"
#include "sshsrv.h"
#include "sshio.h"
#include "sshcfg.h"

#define P_INIT 1
#define P_VERSION 2
#define P_OPEN 3
#define P_CLOSE 4
#define P_READ 5
#define P_WRITE 6
#define P_LSTAT 7
#define P_FSTAT 8
#define P_SETSTAT 9
#define P_FSETSTAT 10
#define P_OPENDIR 11
#define P_READDIR 12
#define P_REMOVE 13
#define P_MKDIR 14
#define P_RMDIR 15
#define P_REALPATH 16
#define P_STAT 17
#define P_RENAME 18
#define P_READLINK 19
#define P_SYMLINK 20
#define P_STATUS 101
#define P_HANDLE 102
#define P_DATA 103
#define P_NAME 104
#define P_ATTRS 105
#define P_EXT 200
#define P_EXTREPLY 201

#define S_OK 0
#define S_EOF 1
#define S_NOFILE 2
#define S_PERM 3
#define S_FAIL 4
#define S_BAD 5
#define S_UNSUP 8

#define F_READ 1
#define F_WRITE 2
#define F_APPEND 4
#define F_CREAT 8
#define F_TRUNC 16
#define F_EXCL 32

#define A_SIZE 1
#define A_UIDGID 2
#define A_PERM 4
#define A_TIME 8

#define RDMAX   8160                    /* mit Kopf ein Kanalpaket        */
#define RQMAX   1200                    /* Auftrag ohne WRITE-Daten       */
#define NSH     16

#define out io_buf
typedef char out_chk[IO_BUF >= 13 + RDMAX + 64 ? 1 : -1];
static u8 rq[RQMAX];
static u8 *op;                          /* Schreibstelle in out           */
static const u8 *rp, *re;               /* Lesestelle in rq               */
static u8 bad;                          /* Auftrag kaputt                 */
static int ro;
static struct sh {
    u8 used;                            /* 0 frei, 1 Datei, 2 Verzeichnis */
    u8 app, wr, tset;
    unsigned h;
    unsigned long pos;                  /* Stelle des Handles             */
    unsigned n;                         /* Verzeichnis: naechster Eintrag */
    unsigned date, time;                /* beim Schliessen setzen         */
} sh[NSH];
static char __far *shp;                 /* ihre Pfade                     */
#define SHP(s)  (shp + (unsigned)((s) - sh) * FAPI_PATHLEN)
static char pa[FAPI_PATHLEN], pb[FAPI_PATHLEN];
static struct fapi_dirent de;

/* ---- Paket lesen und schreiben ------------------------------------------- */
static unsigned long g32(void)
{
    unsigned long v = 0;
    if (re - rp < 4)
        bad = 1;
    else {
        v = ssh_get32(rp);
        rp += 4;
    }
    return v;
}

static const u8 *gs(unsigned *n)
{
    unsigned long l = g32();
    const u8 *p = rp;
    if (bad || l > (unsigned)(re - rp)) {
        bad = 1;
        *n = 0;
        return rq;
    }
    *n = (unsigned)l;
    rp += *n;
    return p;
}

static void p32(unsigned long v)
{
    op = ssh_put32(op, v);
}

static void begin(unsigned t, unsigned long id)
{
    op = out + 4;
    *op++ = (u8)t;
    p32(id);
}

static int flush(void)
{
    unsigned n = (unsigned)(op - out);
    ssh_put32(out, n - 4);
    return ssh_write(out, n);
}

static int status(unsigned long id, unsigned s)
{
    static const char *const m[] = { "OK", "Ende", "Nicht gefunden", "Zugriff verweigert",
                                     "Fehler", "Auftrag kaputt", 0, 0, "Nicht vorhanden" };
    begin(P_STATUS, id);
    p32(s);
    op = ssh_putstr(op, m[s], slen(m[s]));
    op = ssh_putstr(op, "", 0);
    return flush();
}

/* FAPI-Fehler -> Status */
static unsigned st_of(unsigned r)
{
    if (!FAPI_FAILED(r))
        return S_OK;
    return r == FAPI_ERROR ? S_NOFILE :
           r == FAPI_ERR_DENIED || r == FAPI_ERR_WP || r == FAPI_ERR_INUSE ||
           r == FAPI_ERR_LOCKED ? S_PERM : S_FAIL;
}

/* ---- Pfade --------------------------------------------------------------- */
static int letter(char c)
{
    return (c | 32) >= 'a' && (c | 32) <= 'z';
}

/* Pfad des Kunden -> "C:\..." in d, "" = Liste der Laufwerke; -1 = geht
   nicht (zu lang, Zeichen gibt es hier nicht) */
static int path(const u8 *s, unsigned n, char *d)
{
    static char t[FAPI_PATHLEN];
    unsigned i, k = 0, m, abs = 0, o;
    unsigned long u;
    int c;
    for (i = 0; i < n; ) {              /* UTF-8 -> Codepage, / -> \      */
        u = s[i++];
        if (u >= 0x80) {
            m = u >= 0xF0 ? 3 : u >= 0xE0 ? 2 : u >= 0xC0 ? 1 : 0;
            if (!m)
                return -1;
            u &= 0x3F >> m;
            while (m--) {
                if (i >= n || (s[i] & 0xC0) != 0x80)
                    return -1;
                u = u << 6 | (s[i++] & 0x3F);
            }
            if (u < 0x80)
                return -1;
            /* macOS schickt Umlaute zerlegt: a + Trema                   */
            if (u == 0x308 && k) {
                static const char von[] = "aouAOUeiy";
                static const unsigned short uni[] = { 0xE4, 0xF6, 0xFC, 0xC4, 0xD6, 0xDC,
                                                      0xEB, 0xEF, 0xFF };
                for (m = 0; von[m] && von[m] != t[k - 1]; m++)
                    ;
                if (von[m] && (c = cs_from(uni[m])) > 0) {
                    t[k - 1] = (char)c;
                    continue;
                }
            }
        }
        c = cs_from(u);
        if (c < 32 || c == '*' || c == '?' || k >= sizeof(t) - 1)
            return -1;
        t[k++] = (char)(c == '/' ? '\\' : c);
    }
    t[k] = 0;
neu:
    i = 0;
    while (t[i] == '\\') {
        abs = 1;
        i++;
    }
    if (letter(t[i]) && t[i + 1] == ':') {
        d[0] = up(t[i]);
        i += 2;
    } else if (abs && letter(t[i]) && (!t[i + 1] || t[i + 1] == '\\')) {
        d[0] = up(t[i]);                /* /c/... wie bei Cygwin          */
        i++;
    } else if (abs && (!t[i] || (t[i] == '.' && t[i + 1] == '.' && !t[i + 2]))) {
        d[0] = 0;
        return 0;
    } else
        d[0] = cf_drive();
    d[1] = ':';
    o = 2;
    while (t[i]) {
        while (t[i] == '\\')
            i++;
        for (m = i; t[m] && t[m] != '\\'; m++)
            ;
        if (m == i)
            break;
        if (t[i] == '.' && m - i == 1) {
            i = m;
            continue;
        }
        if (t[i] == '.' && t[i + 1] == '.' && m - i == 2) {
            if (o <= 2 && abs) {        /* ueber das Laufwerk hinaus: der */
                if (!t[m]) {            /* Rest zaehlt ab der Liste       */
                    d[0] = 0;
                    return 0;
                }
                for (k = 0; (t[k] = t[m + k]) != 0; k++)
                    ;
                goto neu;
            }
            while (o > 2 && d[--o] != '\\')
                ;
            i = m;
            continue;
        }
        if (o + (m - i) + 1 >= FAPI_PATHLEN)
            return -1;
        d[o++] = '\\';
        while (i < m) {
            if (t[i] == ':')            /* keine Geraete, keine Stroeme   */
                return -1;
            d[o++] = t[i++];
        }
    }
    if (o == 2)
        d[o++] = '\\';
    d[o] = 0;
    return 0;
}

/* "C:\A" -> "/C:/A" als UTF-8 ans Paket */
static void pname(const char *d)
{
    u8 *l = op;
    char *o = (char *)op + 4;
    *o++ = '/';
    for (; *d; d++)
        if (*d == '\\') {
            if (d[1] || d[-1] == ':')
                *o++ = '/';
        } else
            o = cs_put(o, (u8)*d);
    ssh_put32(l, (unsigned)(o - (char *)l) - 4);
    op = (u8 *)o;
}

/* ---- Zeiten und Angaben --------------------------------------------------- */
static int dst;

static unsigned long f2u(unsigned date, unsigned time)
{
    unsigned long t;
    if (!date)
        return 0;
    t = fat2unix(date, time);
    return t - tz_off(t - tz_off(t, &dst), &dst);
}

static void u2f(unsigned long t, unsigned *date, unsigned *time)
{
    unix2fat(t + tz_off(t, &dst), date, time);
}

static void attrs(unsigned a, unsigned long size, unsigned date, unsigned time)
{
    unsigned long t = f2u(date, time);
    p32(A_SIZE | A_UIDGID | A_PERM | A_TIME);
    p32(0);
    p32(size);
    p32(0);
    p32(0);
    p32(a & 0x10 ? 0040755U : (a & 1) || ro ? 0100444U : 0100644U);
    p32(t);
    p32(t);
}

/* wie is_dir, aber "nicht bereit" (A: ohne Diskette, CD-Laufwerk leer) ist
   kein Verzeichnis */
static int isdir(const char *p)
{
    static struct fapi_dirent e;
    unsigned r = DosFindEntry(&e, 0, p);
    if (!FAPI_FAILED(r))
        return 1;
    return r == FAPI_ERROR && is_dir(p);
}

/* Angaben zu p nach de; 0 = da. Dateien ueber ein Handle, das spart die
   Suche im Verzeichnis */
static int look(char *p, int link)
{
    static struct fapi_fhinfo fi;
    static char dir[FAPI_PATHLEN];
    unsigned h, n, r;
    char *b;
    de.name[0] = 0;
    de.date = de.time = 0;
    de.size = 0;
    if (!p[0] || !p[3]) {
        de.attr = 0x10;
        return p[0] && !isdir(p) ? -1 :
               (de.attr = 0x10, de.size = 0, de.date = 0, 0);
    }
    if (!link) {
        h = fapi_call(FAPI_OPEN, (unsigned)p, OPEN_READ | OPEN_DENYNONE, 0);
        if (!FAPI_FAILED(h)) {
            r = DosQHandType(h) != HT_FILE || fapi_call(FAPI_FHINFO, h, (unsigned)&fi, 0);
            DosClose(h);
            if (r)
                return -1;              /* Geraet: CON, NUL ...           */
            de.attr = (u8)fi.attr;
            de.size = fi.size;
            de.date = fi.date;
            de.time = fi.time;
            return 0;
        }
    }
    scopy(dir, p, sizeof(dir));
    b = base_name(dir);
    n = (unsigned)(b - dir);
    b = p + n;
    dir[n > 3 ? n - 1 : n] = 0;
    for (n = 0; !FAPI_FAILED(DosFindEntry(&de, n, dir)); n++)
        if (!(de.attr & 8) && same_full(de.name, b))
            return 0;
    de.attr = 0x10;                     /* 8.3-Name eines langen Namens   */
    de.size = 0;
    de.date = 0;
    return isdir(p) ? 0 : -1;
}

static int is_file(char *p)
{
    return !look(p, 0) && !(de.attr & 0x10);
}

/* ---- Handles -------------------------------------------------------------- */
/* Pfad des Handles nach pa */
static void hpath(struct sh *s)
{
    char __far *q = SHP(s);
    char *d = pa;
    while ((*d++ = *q++) != 0)
        ;
}

static struct sh *newh(unsigned kind, const char *p)
{
    char __far *q;
    unsigned i;
    for (i = 0; i < NSH; i++)
        if (!sh[i].used) {
            sh[i].used = (u8)kind;
            sh[i].app = sh[i].wr = sh[i].tset = 0;
            sh[i].pos = 0;
            sh[i].n = 0;
            for (q = SHP(sh + i); (*q++ = *p++) != 0; )
                ;
            return &sh[i];
        }
    return 0;
}

static struct sh *geth(unsigned kind)
{
    unsigned n;
    const u8 *p = gs(&n);
    if (n != 4 || p[0] || p[1] || p[2] || p[3] >= NSH || !sh[p[3]].used ||
        (kind && sh[p[3]].used != kind))
        return 0;
    return &sh[p[3]];
}

static int hreply(unsigned long id, struct sh *s)
{
    begin(P_HANDLE, id);
    p32(4);
    p32((unsigned)(s - sh));
    return flush();
}

static unsigned closeh(struct sh *s)
{
    static struct fapi_finfo fi;
    unsigned r = S_OK;
    if (s->used == 1) {
        /* der Kernel schreibt verzoegert: "ok" erst, wenn alles auf der
           Platte ist - die Gegenseite loescht danach vielleicht ihre Datei */
        if (s->wr && FAPI_FAILED(DosBufReset(s->h)))
            r = S_FAIL;
        if (DosClose(s->h))
            r = S_FAIL;                 /* z. B. Platte voll              */
    }
    if (s->used == 1 && s->tset) {
        fi.mask = 2;
        fi.date = s->date;
        fi.time = s->time;
        hpath(s);
        DosSetFInfo(pa, &fi);
    }
    s->used = 0;
    return r;
}

static int seek(struct sh *s, unsigned long hi, unsigned long lo)
{
    static unsigned long p;
    if (hi)
        return -1;
    if (s->pos == lo)
        return 0;
    p = lo;
    if (DosSeek(s->h, &p))
        return -1;
    s->pos = p;
    return p != lo;
}

/* ---- Auftraege ------------------------------------------------------------ */
static int do_open(unsigned long id)
{
    unsigned n, h, e;
    const u8 *p = gs(&n);
    unsigned long f = g32();
    struct sh *s;
    if (bad || path(p, n, pa) || !pa[0])
        return status(id, S_NOFILE);
    e = !look(pa, 0);
    if (e && (de.attr & 0x10))
        return status(id, S_FAIL);
    if (f & (F_WRITE | F_APPEND)) {
        if (ro)
            return status(id, S_PERM);
        if (e && (f & F_EXCL) && (f & F_CREAT))
            return status(id, S_FAIL);
        if (!e && !(f & F_CREAT))
            return status(id, S_NOFILE);
        if (!e || (f & F_TRUNC)) {
            h = DosCreate(pa);          /* DosCreate schreibt nur; lesen  */
            if (!FAPI_FAILED(h) && ((f & F_READ) || !(f & F_TRUNC))) {
                DosClose(h);            /* und schreiben: neu oeffnen     */
                h = DosOpenRW(pa);
            }
        } else
            h = DosOpenRW(pa);
    } else
        h = e ? fapi_call(FAPI_OPEN, (unsigned)pa, OPEN_READ | OPEN_DENYNONE, 0) : FAPI_ERROR;
    if (FAPI_FAILED(h))
        return status(id, h == FAPI_ERROR && e ? S_PERM : st_of(h));
    if (DosQHandType(h) != HT_FILE) {   /* CON, NUL, LPT1 ...             */
        DosClose(h);
        return status(id, S_PERM);
    }
    if (!(s = newh(1, pa))) {
        DosClose(h);
        return status(id, S_FAIL);
    }
    s->h = h;
    s->wr = (f & (F_WRITE | F_APPEND)) != 0;
    s->app = (f & F_APPEND) != 0;
    return hreply(id, s);
}

static int do_read(unsigned long id)
{
    struct sh *s = geth(1);
    unsigned long hi = g32(), lo = g32(), l = g32();
    unsigned n;
    if (!s || bad)
        return status(id, S_BAD);
    if (seek(s, hi, lo))
        return status(id, S_EOF);
    n = l > RDMAX ? RDMAX : (unsigned)l;
    n = DosRead(s->h, out + 13, n);
    if (FAPI_FAILED(n)) {
        s->pos = 0xFFFFFFFFUL;
        return status(id, S_FAIL);
    }
    if (!n)
        return status(id, S_EOF);
    s->pos += n;
    begin(P_DATA, id);
    p32(n);
    op += n;
    return flush();
}

/* Daten stehen noch im Eingang (n Byte): stueckweise auf die Platte */
static int do_write(unsigned long id, unsigned long n)
{
    struct sh *s = geth(1);
    unsigned long hi = g32(), lo = g32(), l = g32();
    static unsigned long end;
    unsigned k, r = S_OK;
    if (!s || bad || l != n)
        r = S_BAD;
    else if (!s->wr)
        r = S_PERM;
    else if (s->app) {
        end = 0;
        if (fapi_call(FAPI_SEEK, s->h, (unsigned)&end, 2))
            r = S_FAIL;
        s->pos = end;
    } else if (seek(s, hi, lo))
        r = S_FAIL;
    while (n) {
        k = n > RDMAX ? RDMAX : (unsigned)n;
        if (io_wait(k))
            return -1;
        io_get(out, k);
        n -= k;
        if (r == S_OK) {
            if (DosWrite(s->h, out, k) != k) {
                r = S_FAIL;             /* voll                           */
                s->pos = 0xFFFFFFFFUL;
            } else
                s->pos += k;
        }
    }
    return status(id, r);
}

static int do_stat(unsigned long id, int link)
{
    unsigned n;
    const u8 *p = gs(&n);
    if (bad || path(p, n, pa) || look(pa, link))
        return status(id, S_NOFILE);
    begin(P_ATTRS, id);
    if (de.attr & DIRA_LINK && isdir(pa))
        de.attr |= 0x10;                /* Link auf ein Verzeichnis       */
    attrs(de.attr, de.size, de.date, de.time);
    return flush();
}

static int do_setstat(unsigned long id, int fh)
{
    static struct fapi_finfo fi;
    static unsigned long sz;
    struct sh *s = 0;
    unsigned n, t, r = S_OK;
    unsigned long f, v;
    const u8 *p;
    if (fh) {
        if (!(s = geth(1)))
            return status(id, S_BAD);
    } else {
        p = gs(&n);
        if (bad || path(p, n, pa) || !pa[0] || look(pa, 0))
            return status(id, S_NOFILE);
    }
    f = g32();
    if (ro)
        return status(id, S_PERM);
    if (f & A_SIZE) {
        v = g32();
        sz = g32();
        if (bad || v)
            return status(id, S_FAIL);
        n = s ? s->h : DosOpenRW(pa);
        if (FAPI_FAILED(n) || DosNewSize(n, &sz))
            r = S_FAIL;
        if (s)
            s->pos = 0xFFFFFFFFUL;
        else if (!FAPI_FAILED(n))
            DosClose(n);
    }
    if (f & A_UIDGID) {
        g32();
        g32();
    }
    fi.mask = 0;
    if (f & A_PERM) {                   /* nur das Schreibrecht zaehlt    */
        v = g32();
        if (!s && !(de.attr & 0x10)) {
            fi.attr = (de.attr & 0x26) | (v & 0200 ? 0 : 1);
            if (fi.attr != (de.attr & 0x27))
                fi.mask |= 1;
        }
    }
    if (f & A_TIME) {
        g32();
        v = g32();
        u2f(v, &n, &t);
        if (s) {
            s->date = n;
            s->time = t;
            s->tset = s->wr;
        } else {
            fi.date = n;
            fi.time = t;
            fi.mask |= 2;
        }
    }
    if (bad)
        return status(id, S_BAD);
    if (r == S_OK && fi.mask && !(de.attr & 0x10))
        r = st_of(DosSetFInfo(pa, &fi));
    return status(id, r);
}

/* Name eines Eintrags: kurz, wie "ls -l", Angaben */
static char *dn(char *o, unsigned long v, unsigned w)
{
    char t[12];
    unsigned n = (unsigned)(cf_dec(t, v) - t);
    while (w-- > n)
        *o++ = ' ';
    for (w = 0; w < n; w++)
        *o++ = t[w];
    return o;
}

static void utf(const char *s)
{
    char *o = (char *)op + 4;
    while (*s)
        o = cs_put(o, (u8)*s++);
    ssh_put32(op, (unsigned)(o - (char *)op) - 4);
    op = (u8 *)o;
}

static void entry(const char *name, unsigned a, unsigned long size, unsigned date, unsigned time)
{
    static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    u8 *l;
    char *o;
    unsigned m = (date >> 5) & 15;
    utf(name);
    l = op;
    o = (char *)op + 4;
    cr_cpy(o, a & 0x10 ? "drwxr-xr-x" : a & 1 ? "-r--r--r--" : "-rw-r--r--", 10);
    cr_cpy(o + 10, "    1 dos      dos      ", 24);
    o = dn(o + 34, size, 10);
    *o++ = ' ';
    if (m < 1 || m > 12)
        m = 1;
    cr_cpy(o, mon + (m - 1) * 3, 3);
    o = dn(o + 3, date & 31, 3);
    o = dn(o, 1980 + (date >> 9), 6);
    *o++ = ' ';
    while (*name)
        o = cs_put(o, (u8)*name++);
    ssh_put32(l, (unsigned)(o - (char *)l) - 4);
    op = (u8 *)o;
    attrs(a, size, date, time);
}

static int do_readdir(unsigned long id)
{
    static struct fapi_fsinfo fi;
    struct sh *s = geth(2);
    unsigned n = 0, r;
    char dr[3];
    u8 *cnt;
    if (!s)
        return status(id, S_BAD);
    hpath(s);
    begin(P_NAME, id);
    cnt = op;
    op += 4;
    /* ein Eintrag kostet hoechstens 2 * 3 * 255 + 100 Byte               */
    while (op < out + IO_BUF - 1700) {
        if (!pa[0]) {              /* Laufwerke                      */
            if (s->n >= 26)
                break;
            r = DosQFSInfo(s->n | QFS_NOPROBE, &fi);
            dr[0] = (char)('A' + s->n++);
            dr[1] = ':';
            dr[2] = 0;
            if (FAPI_FAILED(r))
                continue;
            entry(dr, 0x10, 0, 0, 0);
            n++;
            continue;
        }
        if (FAPI_FAILED(DosFindEntry(&de, s->n, pa)))
            break;
        s->n++;
        if (de.attr & 8)
            continue;
        if (de.attr & DIRA_LINK) {
            join(pb, pa, de.name, sizeof(pb));
            if (isdir(pb))
                de.attr |= 0x10;
        }
        entry(de.name, de.attr, de.size, de.date, de.time);
        n++;
    }
    if (!n)
        return status(id, S_EOF);
    ssh_put32(cnt, n);
    return flush();
}

static int do_rename(unsigned long id, int over)
{
    unsigned n, r;
    const u8 *p = gs(&n);
    if (bad || path(p, n, pa) || !pa[0] || !pa[3])
        return status(id, S_NOFILE);
    p = gs(&n);
    if (bad || path(p, n, pb) || !pb[0] || !pb[3])
        return status(id, S_NOFILE);
    if (ro)
        return status(id, S_PERM);
    if (pa[0] != pb[0])
        return status(id, S_FAIL);      /* anderes Laufwerk: umkopieren   */
    r = DosMove(pa, pb);
    if (r == FAPI_ERR_EXIST && over && !same_full(pa, pb) && is_file(pb)) {
        r = DosDelete(pb);
        if (!FAPI_FAILED(r))
            r = DosMove(pa, pb);
    }
    return status(id, r == FAPI_ERR_EXIST ? S_FAIL : st_of(r));
}

static int do_path(unsigned long id, unsigned t)
{
    unsigned n, r;
    const u8 *p = gs(&n);
    if (bad || path(p, n, pa))
        return status(id, S_NOFILE);
    if (t == P_REALPATH) {
        begin(P_NAME, id);
        p32(1);
        pname(pa);
        p32(0);
        p32(0);
        return flush();
    }
    if (t == P_OPENDIR) {
        struct sh *s;
        if (pa[0] && !isdir(pa))
            return status(id, S_NOFILE);
        if (!(s = newh(2, pa)))
            return status(id, S_FAIL);
        return hreply(id, s);
    }
    if (t == P_READLINK) {
        static char ln[FAPI_PATHLEN];
        char *o;
        if (FAPI_FAILED(DosReadLink(pa, ln)))
            return status(id, S_FAIL);
        begin(P_NAME, id);
        p32(1);
        for (o = ln; *o; o++)
            if (*o == '\\')
                *o = '/';
        utf(ln);
        p32(0);
        p32(0);
        return flush();
    }
    if (ro)
        return status(id, S_PERM);
    if (!pa[0] || !pa[3])
        return status(id, S_FAIL);
    if (t == P_REMOVE && !look(pa, 1) && (de.attr & (0x10 | DIRA_LINK)) == 0x10)
        return status(id, S_FAIL);      /* Verzeichnis: dafuer gibt es RMDIR */
    r = t == P_REMOVE ? DosDelete(pa) : t == P_MKDIR ? DosMkDir(pa) : DosRmDir(pa);
    if (r == FAPI_ERROR && t == P_MKDIR && isdir(pa))
        r = FAPI_ERR_EXIST;
    return status(id, r == FAPI_ERR_EXIST ? S_FAIL : st_of(r));
}

static int do_ext(unsigned long id)
{
    unsigned n;
    const u8 *p = gs(&n);
    if (n == 24 && cr_eq(p, "posix-rename@openssh.com", 24))
        return do_rename(id, 1);
    if (n == 18 && cr_eq(p, "limits@openssh.com", 18)) {
        begin(P_EXTREPLY, id);
        p32(0);
        p32(34000UL);                   /* Paket, lesen, schreiben, Handles */
        p32(0);
        p32(RDMAX);
        p32(0);
        p32(32768UL);
        p32(0);
        p32(NSH);
        return flush();
    }
    return status(id, S_UNSUP);
}

static void ext(const char *a, const char *b)
{
    op = ssh_putstr(op, a, slen(a));
    op = ssh_putstr(op, b, slen(b));
}

int sftp_serve(int readonly)
{
    unsigned long l, id, wn;
    unsigned t, n, i;
    int r, rc = 0;
    struct sh *s;
    ro = readonly;
    n = DosAllocSeg(NSH * FAPI_PATHLEN);
    if (FAPI_FAILED(n))
        return 1;
    shp = (char __far *)((unsigned long)n << 16);
    tz_init();
    for (i = 0; i < NSH; i++)
        sh[i].used = 0;
    for (;;) {
        if (io_wait(5)) {
            rc = io_have() ? 1 : 0;
            break;
        }
        io_get(rq, 5);
        l = ssh_get32(rq);
        t = rq[4];
        rc = 1;
        if (!l)
            break;
        l--;
        wn = 0;
        n = (unsigned)l;
        if (t == P_WRITE) {             /* Kopf: id, Handle(4), Ort, Laenge */
            if (l < 24)
                break;
            wn = l - 24;
            n = 24;
        } else if (l > RQMAX) {
            while (l) {                 /* viel zu lang: wegwerfen        */
                n = l > 1024 ? 1024 : (unsigned)l;
                if (io_wait(n))
                    break;
                io_get(rq, n);
                l -= n;
            }
            break;
        }
        if (io_wait(n))
            break;
        io_get(rq, n);
        rp = rq;
        re = rq + n;
        bad = 0;
        if (t == P_INIT) {
            op = out + 4;
            *op++ = P_VERSION;
            p32(3);
            ext("posix-rename@openssh.com", "1");
            ext("limits@openssh.com", "1");
            if (flush())
                break;
            continue;
        }
        id = g32();
        switch (t) {
        case P_OPEN: r = do_open(id); break;
        case P_CLOSE:
            s = geth(0);
            r = status(id, s ? closeh(s) : S_BAD);
            break;
        case P_READ: r = do_read(id); break;
        case P_WRITE: r = do_write(id, wn); break;
        case P_LSTAT: r = do_stat(id, 1); break;
        case P_STAT: r = do_stat(id, 0); break;
        case P_FSTAT:
            s = geth(1);
            if (s) {
                static struct fapi_fhinfo fi;
                fapi_call(FAPI_FHINFO, s->h, (unsigned)&fi, 0);
                begin(P_ATTRS, id);
                attrs(fi.attr, fi.size, fi.date, fi.time);
                r = flush();
            } else
                r = status(id, S_BAD);
            break;
        case P_SETSTAT: r = do_setstat(id, 0); break;
        case P_FSETSTAT: de.attr = 0x10; r = do_setstat(id, 1); break;
        case P_OPENDIR: case P_REMOVE: case P_MKDIR: case P_RMDIR: case P_REALPATH:
        case P_READLINK:
            r = do_path(id, t);
            break;
        case P_READDIR: r = do_readdir(id); break;
        case P_RENAME: r = do_rename(id, 0); break;
        case P_EXT: r = do_ext(id); break;
        default: r = status(id, S_UNSUP);
        }
        if (r)
            break;
    }
    for (i = 0; i < NSH; i++)
        if (sh[i].used)
            closeh(&sh[i]);
    DosFreeSeg((unsigned)((unsigned long)shp >> 16));
    return rc;
}
