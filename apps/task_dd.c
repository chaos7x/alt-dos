/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DD.EXE - blockweise kopieren, Bedienung wie dd von Linux:
 *
 *   DD if=A: of=DISK1.IMG               Diskette als Abbild
 *   DD if=ATDOS.IMG of=A:               Abbild auf eine Diskette
 *   DD if=HD0 of=MBR.BIN bs=512 count=1 erster Sektor der Platte
 *
 * if= und of= nehmen Dateien, Laufwerke (A:, D:), ganze Platten (HD0, HD1
 * ... wie in FDISK gezaehlt ab 0) und ZERO/RANDOM/NUL. Eigener Code nach der
 * Beschreibung in POSIX und der Hilfeseite, nichts aus den coreutils.
 *
 * Geschrieben wird auf Laufwerke und Platten nur mit Sperre und nach
 * Rueckfrage (-y laesst sie weg), nie auf Startlaufwerk und Startplatte:
 * von dort laedt das System nach.
 */
#include "fapi.h"
#include "util.h"

#define BUFSZ   16384u
#define K_FILE  0
#define K_DEV   1                       /* Laufwerk oder Platte          */
#define K_ZERO  2
#define K_RAND  3
#define K_NUL   4

struct n64 { unsigned long lo, hi; };

struct end {                            /* eine Seite                    */
    char name[FAPI_PATHLEN];
    unsigned char kind, sh;             /* sh: Schiebung Byte -> Sektor  */
    unsigned bs, h;                     /* Sektorgroesse, 1 bei Dateien  */
    int disk;                           /* Platte HDn, -1                */
    unsigned long total;                /* Sektoren des Geraets          */
};

static struct end in, out;
static unsigned char buf[BUFSZ], sec[2048];
static char args[FAPI_ARGLEN], w[FAPI_PATHLEN], nb[16];
static unsigned long bs = 512, cnt, skipn, seekn, errs;
static unsigned o_cnt, o_notrunc, o_noerr, o_sync, o_yes, o_none, o_prog;
static struct n64 pin, pout, left, done;
static struct n64 wrote;

static void eputs(const char *s)
{
    DosWrite(STDERR, s, slen(s));
}

static void die(const char *a, const char *b)
{
    eputs("DD: ");
    eputs(a);
    eputs(b);
    eputs("\r\n");
    DosExit(1);
}

static void usage(void)
{
    puts("Kopiert blockweise, auch Disketten und Platten (wie dd von Linux).\r\n\r\n"
         "DD [if=Quelle] [of=Ziel] [bs=n] [count=n] [skip=n] [seek=n]\r\n"
         "   [conv=notrunc,noerror,sync] [status=none|progress] [-y]\r\n\r\n"
         "  Quelle, Ziel: Datei, Laufwerk (A:), ganze Platte (HD0, HD1 ...), NUL;\r\n"
         "         nur Quelle: ZERO (Nullen), RANDOM (Zufall)\r\n"
         "  bs     Blockgr\x94\xE1" "e in Byte, auch 4K, 1M, 18b (b = 512), 63x512\r\n"
         "  count  so viele Bl\x94" "cke     skip, seek  Bl\x94" "cke in Quelle, Ziel \x81" "berspringen\r\n"
         "  notrunc  Zieldatei nicht k\x81rzen     noerror  Lesefehler: Nullen, weiter\r\n"
         "  sync   letzten Block mit Nullen f\x81llen\r\n"
         "  -y     nicht nachfragen, bevor ein Laufwerk \x81" "berschrieben wird\r\n\r\n"
         "Beispiele: DD if=A: of=DISK1.IMG     DD if=DISK1.IMG of=A:\r\n"
         "           DD if=HD0 of=MBR.BIN count=1\r\n");
}

/* ---- 64 Bit ohne Laufzeitbibliothek ---- */
static void add64(struct n64 *a, const struct n64 *b)
{
    a->lo += b->lo;
    a->hi += b->hi + (a->lo < b->lo);
}

static void addn(struct n64 *a, unsigned long n)
{
    a->lo += n;
    if (a->lo < n)
        a->hi++;
}

static void subn(struct n64 *a, unsigned long n)
{
    if (a->lo < n)
        a->hi--;
    a->lo -= n;
}

static void mul64(struct n64 *r, unsigned long a, unsigned long b)
{
    struct n64 t;
    t.lo = a;
    t.hi = 0;
    r->lo = r->hi = 0;
    for (; b; b >>= 1) {
        if (b & 1)
            add64(r, &t);
        t.hi = (t.hi << 1) | (t.lo >> 31);
        t.lo <<= 1;
    }
}

/* q = a / d (q unter 2^32), -> Rest; d unter 2^31 */
static unsigned long div64(const struct n64 *a, unsigned long d, unsigned long *q)
{
    unsigned long r = 0, v = 0;
    int i;
    for (i = 63; i >= 0; i--) {
        r = (r << 1) | ((i > 31 ? a->hi >> (i - 32) : a->lo >> i) & 1);
        v <<= 1;
        if (r >= d) {
            r -= d;
            v |= 1;
        }
    }
    *q = v;
    return r;
}

static unsigned long shr64(const struct n64 *a, unsigned n)
{
    if (!n)
        return a->hi ? 0xFFFFFFFFUL : a->lo;
    return a->hi >> n ? 0xFFFFFFFFUL : (a->lo >> n) | (a->hi << (32 - n));
}

/* ---- Eingabe ---- */
static unsigned long numx(const char *s)        /* 4K, 18b, 63x512       */
{
    unsigned long v = 1, n;
    struct n64 t;
    const char *a = s;
    do {
        if (*s < '0' || *s > '9')
            die("keine Zahl: ", a);
        for (n = 0; *s >= '0' && *s <= '9'; s++) {
            if (n > 429496728UL)
                die("Zahl zu gro\xE1: ", a);
            n = (n << 3) + (n << 1) + (unsigned)(*s - '0');
        }
        mul64(&t, n, *s == 'b' ? 512 : up(*s) == 'K' ? 1024 : up(*s) == 'M' ? 1048576UL :
                     up(*s) == 'G' ? 1073741824UL : up(*s) == 'W' ? 2 : 1);
        if (*s == 'b' || up(*s) == 'K' || up(*s) == 'M' || up(*s) == 'G' ||
            up(*s) == 'W' || up(*s) == 'C')
            s++;
        if (!t.hi)
            mul64(&t, t.lo, v);
        if (t.hi)
            die("Zahl zu gro\xE1: ", a);
        v = t.lo;
    } while (*s++ == 'x');
    if (s[-1])
        die("keine Zahl: ", a);
    return v;
}

static const char *val(const char *a, const char *key)
{
    while (*key && up(*a) == *key)
        a++, key++;
    return *key ? 0 : a;
}

static int kword(const char **p, const char *k)      /* Wort einer Liste     */
{
    const char *s = val(*p, k);
    if (!s || (*s && *s != ','))
        return 0;
    *p = *s ? s + 1 : s;
    return 1;
}

static void dezs(unsigned long v)
{
    char *p = nb + 15;
    unsigned r;
    int i;
    *p = 0;
    do {
        for (r = 0, i = 32; i--; ) {
            r = (r << 1) | (unsigned)(v >> 31);
            v <<= 1;
            if (r >= 10) {
                r -= 10;
                v |= 1;
            }
        }
        *--p = (char)('0' + r);
    } while (v);
    eputs(p);
}

/* 64 Bit dezimal: Milliarden und Rest */
static void dez64(const struct n64 *a)
{
    unsigned long q, r;
    char z[10];
    int i;
    r = div64(a, 1000000000UL, &q);
    if (!q) {
        dezs(r);
        return;
    }
    dezs(q);
    for (i = 9; i--; ) {
        struct n64 t;
        t.lo = r;
        t.hi = 0;
        z[i] = (char)('0' + (unsigned)div64(&t, 10, &r));
    }
    z[9] = 0;
    eputs(z);
}

/* ---- Quelle und Ziel ---- */
static void end_kind(struct end *e)
{
    static struct fapi_fsinfo fi;
    static struct fapi_diskinfo di;
    const char *n = e->name;
    unsigned d;
    e->disk = -1;
    e->bs = 1;
    if (same(n, "ZERO"))
        e->kind = K_ZERO;
    else if (same(n, "RANDOM"))
        e->kind = K_RAND;
    else if (same(n, "NUL"))
        e->kind = K_NUL;
    else if (n[0] && n[1] == ':' && !n[2]) {
        d = (unsigned)(up(n[0]) - 'A');
        if (d > 25 || DosQFSInfo(d, &fi))
            die("kein solches Laufwerk: ", n);
        if (fi.flags & FSI_REMOTE)
            die("Netzlaufwerke haben keine Sektoren: ", n);
        if (fi.flags & FSI_NOMEDIA)
            die("kein Datentr\x84ger im Laufwerk ", n);
        e->kind = K_DEV;
        e->bs = fi.bsize;
        e->total = fi.sectors;
    } else if (up(n[0]) == 'H' && up(n[1]) == 'D' && n[2] >= '0' && n[2] <= '9' &&
               (!n[3] || (n[3] >= '0' && n[3] <= '9' && !n[4]))) {
        e->disk = n[2] - '0';
        if (n[3])
            e->disk = e->disk * 10 + n[3] - '0';
        if (DosDiskInfo(e->disk, &di))
            die("keine solche Platte: ", n);
        e->kind = K_DEV;
        e->bs = di.bsize;
        e->total = di.sectors;
    }
    for (e->sh = 0; e->bs >> e->sh > 1; e->sh++)
        ;
}

static int bootdrv(void)
{
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", w, sizeof(w))) && w[1] == ':')
        return up(w[0]) - 'A';
    return 2;
}

static void open_dev(struct end *e, int wr)
{
    static struct fapi_fsinfo fi;
    unsigned d = (unsigned)(up(e->name[0]) - 'A');
    int b;
    struct n64 t;
    if (wr) {
        b = bootdrv();
        if (!DosQFSInfo(b, &fi) &&
            (e->disk < 0 ? (int)d == b : fi.disk && fi.disk - 1 == e->disk))
            die("davon l\x84uft AT-DOS, das wird nicht \x81" "berschrieben: ", e->name);
        if (e->bs != 512)
            die("nur lesbar: ", e->name);
        if (!o_yes) {
            eputs("Alle Daten auf ");
            eputs(e->name);
            eputs(" (");
            mul64(&t, e->total, e->bs);
            dezs(shr64(&t, 10));
            eputs(" KB) werden \x81" "berschrieben. Fortfahren (J/N)? ");
            if (!ask_yn())
                DosExit(1);
        }
    }
    e->h = e->disk < 0 ? DosOpenDrive(d, DRV_OPEN_LBA | (wr ? DRV_OPEN_LOCK : 0))
                       : DosOpenDisk(e->disk, DRV_OPEN_LBA | (wr ? DRV_OPEN_LOCK : 0));
    if (FAPI_FAILED(e->h))
        die(e->h == FAPI_ERR_INUSE ? "darauf sind noch Dateien offen: " :
            e->h == FAPI_ERR_WP ? "schreibgesch\x81tzt: " : "l\x84\xE1t sich nicht \x94" "ffnen: ",
            e->name);
}

/* n Byte ab pin; -> gelesen (weniger = Ende). Geraete: n ganze Sektoren */
static unsigned rd(unsigned n)
{
    unsigned got = 0, r, m;
    unsigned long s;
    if (in.kind == K_ZERO || in.kind == K_NUL)
        return in.kind == K_NUL ? 0 : n;        /* buf ist leer         */
    if (in.kind == K_RAND) {
        for (; got < n; got += m) {
            m = n - got > 256 ? 256 : n - got;
            DosRandom(buf + got, m);
        }
        return n;
    }
    if (in.kind == K_DEV) {
        s = shr64(&pin, in.sh);
        if (s >= in.total)
            return 0;
        if (n >> in.sh > in.total - s)
            n = (unsigned)(in.total - s) << in.sh;
    }
    while (got < n) {
        if (in.kind == K_DEV) {
            s = shr64(&pin, in.sh) + (got >> in.sh);
            DosSeek(in.h, &s);
        }
        r = DosRead(in.h, buf + got, n - got);
        if (r == FAPI_ERROR || (in.kind == K_DEV && !r)) {
            if (in.kind != K_DEV || !o_noerr) {
                eputs(o_prog ? "\r\n" : "");
                die("Lesefehler: ", in.name);
            }
            s = shr64(&pin, in.sh) + (got >> in.sh);    /* einzeln weiter */
            DosSeek(in.h, &s);
            r = DosRead(in.h, buf + got, in.bs);
            if (r != in.bs) {
                eputs("DD: Lesefehler, Sektor ");
                dezs(s);
                eputs(" mit Nullen gef\x81llt\r\n");
                errs++;
                for (m = 0; m < in.bs; m++)
                    buf[got + m] = 0;
                r = in.bs;
            }
        } else if (FAPI_FAILED(r))
            die("Lesefehler: ", in.name);
        if (!r)
            break;
        got += r;
    }
    return got;
}

static void wrerr(unsigned r)
{
    eputs(o_prog ? "\r\n" : "");
    die(r < FAPI_ERR_FIRST || r == FAPI_ERR_FULL ? "Datentr\x84ger voll: " :
        r == FAPI_ERR_WP ? "schreibgesch\x81tzt: " : "Schreibfehler: ", out.name);
}

static void wr(unsigned n)
{
    unsigned r, i, full;
    unsigned long s;
    if (out.kind == K_NUL || !n)
        return;
    if (out.kind == K_DEV) {
        s = shr64(&pout, out.sh);
        full = n & ~(out.bs - 1);
        if (s >= out.total || (n + out.bs - 1) >> out.sh > out.total - s)
            wrerr(FAPI_ERR_FULL);
        DosSeek(out.h, &s);
        if (full && (r = DosWrite(out.h, buf, full)) != full)
            wrerr(r < FAPI_ERR_FIRST ? FAPI_ERR_WRITE : r);
        if (n > full) {                 /* Rest: Sektor lesen, einsetzen */
            s += full >> out.sh;
            DosSeek(out.h, &s);
            if (DosRead(out.h, sec, out.bs) != out.bs)
                wrerr(FAPI_ERR_WRITE);
            for (i = full; i < n; i++)
                sec[i - full] = buf[i];
            DosSeek(out.h, &s);
            if ((r = DosWrite(out.h, sec, out.bs)) != out.bs)
                wrerr(r < FAPI_ERR_FIRST ? FAPI_ERR_WRITE : r);
        }
    } else if ((r = DosWrite(out.h, buf, n)) != n)
        wrerr(r);
    addn(&wrote, n);
}

static void records(const struct n64 *n, const char *what)
{
    unsigned long q, r = div64(n, bs, &q);
    dezs(q);
    eputs(r ? "+1 " : "+0 ");
    eputs(what);
}

static void summary(unsigned long ticks)        /* Hundertstel           */
{
    unsigned long q, t;
    unsigned r;
    struct n64 k;
    records(&done, "Bl\x94" "cke gelesen\r\n");
    records(&wrote, "Bl\x94" "cke geschrieben\r\n");
    dez64(&wrote);
    eputs(" Byte kopiert, ");
    k.lo = ticks;
    k.hi = 0;
    t = div64(&k, 100, &q);
    dezs(q);
    eputs(",");
    for (r = 0; t >= 10; t -= 10)
        r++;
    dezs(r);
    eputs(" s");
    if (ticks) {                                /* KB/s                  */
        mul64(&k, shr64(&wrote, 10), 100);
        div64(&k, ticks, &q);
        eputs(", ");
        dezs(q);
        eputs(" KB/s");
    }
    eputs("\r\n");
}

void main(void)
{
    const char *v;
    char *p;
    unsigned n, r, t0, t1, tp, unit;
    unsigned long ticks = 0, rem, q;
    struct n64 size;

    DosGetArgs(args);
    p = skip(args);
    if (p[0] == '/' && p[1] == '?') {
        usage();
        DosExit(0);
    }
    while (*p) {
        p = word(p, w, sizeof(w));
        if ((v = val(w, "IF=")) != 0)
            scopy(in.name, v, sizeof(in.name));
        else if ((v = val(w, "OF=")) != 0)
            scopy(out.name, v, sizeof(out.name));
        else if ((v = val(w, "BS=")) != 0)
            bs = numx(v);
        else if ((v = val(w, "COUNT=")) != 0) {
            cnt = numx(v);
            o_cnt = 1;
        } else if ((v = val(w, "SKIP=")) != 0)
            skipn = numx(v);
        else if ((v = val(w, "SEEK=")) != 0)
            seekn = numx(v);
        else if ((v = val(w, "CONV=")) != 0) {
            while (*v)
                if (kword(&v, "NOTRUNC"))
                    o_notrunc = 1;
                else if (kword(&v, "NOERROR"))
                    o_noerr = 1;
                else if (kword(&v, "SYNC"))
                    o_sync = 1;
                else if (!kword(&v, "FSYNC") && !kword(&v, "FDATASYNC"))
                    die("unbekannt: ", w);      /* gesichert wird immer  */
        } else if ((v = val(w, "STATUS=")) != 0) {
            if (kword(&v, "NONE"))
                o_none = 1;
            else if (kword(&v, "PROGRESS"))
                o_prog = 1;
            else if (!kword(&v, "NOXFER"))
                die("unbekannt: ", w);
        } else if (w[0] == '-' && up(w[1]) == 'Y' && !w[2])
            o_yes = 1;
        else {
            if (!same(w, "--help"))
                eputs("DD: unbekannt: "), eputs(w), eputs("\r\n\r\n");
            usage();
            DosExit(same(w, "--help") ? 0 : 2);
        }
    }
    if (!bs || bs > 0x40000000UL)
        die("Blockgr\x94\xE1" "e ung\x81ltig", "");
    if (!in.name[0] && !out.name[0]) {          /* sonst wartet es stumm */
        usage();
        DosExit(2);
    }
    end_kind(&in);
    end_kind(&out);
    if (out.kind == K_ZERO || out.kind == K_RAND)
        die("nur als Quelle: ", out.name);
    mul64(&pin, bs, skipn);
    mul64(&pout, bs, seekn);
    mul64(&left, bs, cnt);
    if ((unsigned)pin.lo & (in.bs - 1))
        die("skip trifft keinen Sektoranfang: ", in.name);
    if ((unsigned)pout.lo & (out.bs - 1))
        die("seek trifft keinen Sektoranfang: ", out.name);

    /* Quelle zuerst: scheitert sie, bleibt das Ziel, wie es ist */
    if (in.kind == K_DEV)
        open_dev(&in, 0);
    else if (in.kind == K_FILE) {
        in.h = in.name[0] && !same(in.name, "-") ? DosOpen(in.name) : STDIN;
        if (FAPI_FAILED(in.h))
            die("Datei nicht gefunden: ", in.name);
        if (skipn) {
            if (pin.hi)
                die("skip hinter dem Ende: ", in.name);
            size.lo = 0;
            if (in.h != STDIN && !fapi_call(FAPI_SEEK, in.h, (unsigned short)&size.lo, 2)) {
                if (pin.lo > size.lo)
                    die("skip hinter dem Ende: ", in.name);
                DosSeek(in.h, &pin.lo);
            } else
                for (rem = pin.lo; rem; rem -= r) {     /* Pipe: ueberlesen */
                    r = DosRead(in.h, buf, rem > BUFSZ ? BUFSZ : (unsigned)rem);
                    if (!r || FAPI_FAILED(r))
                        break;
                }
        }
    }
    if (out.kind == K_DEV)
        open_dev(&out, 1);
    else if (out.kind == K_FILE) {
        if (out.name[0] && !same(out.name, "-")) {
            out.h = FAPI_ERROR;
            if (o_notrunc || seekn)
                out.h = DosOpenRW(out.name);
            if (FAPI_FAILED(out.h))
                out.h = DosCreate(out.name);
            if (FAPI_FAILED(out.h))
                die("kann nicht angelegt werden: ", out.name);
            if (seekn) {
                if (pout.hi)
                    die("seek zu gro\xE1 f\x81r eine Datei", "");
                size.lo = 0;
                fapi_call(FAPI_SEEK, out.h, (unsigned short)&size.lo, 2);
                if ((size.lo < pout.lo || !o_notrunc) && FAPI_FAILED(DosNewSize(out.h, &pout.lo)))
                    wrerr(FAPI_ERR_FULL);
                DosSeek(out.h, &pout.lo);
            }
        } else {
            out.h = STDOUT;
            o_prog = 0;
        }
    }

    unit = in.bs > out.bs ? in.bs : out.bs;     /* Bloecke bleiben ganze Sektoren */
    t0 = tp = DosQTicks();
    for (;;) {
        n = BUFSZ;
        if (o_cnt) {
            if (!left.hi && !left.lo)
                break;
            if (!left.hi && left.lo < n)
                n = (unsigned)left.lo;
        }
        r = rd((n + unit - 1) & ~(unit - 1));
        if (r > n)
            r = n;                              /* Rest des Sektors weg  */
        if (!r)
            break;
        addn(&done, r);
        addn(&pin, r);
        wr(r);
        addn(&pout, r);
        if (o_cnt)
            subn(&left, r);
        t1 = DosQTicks();
        ticks += t1 - t0;
        t0 = t1;
        if (o_prog && t1 - tp >= 100) {
            tp = t1;
            eputs("\r");
            dezs(shr64(&wrote, 10));
            eputs(" KB");
        }
        if (r < n)
            break;
    }
    if (o_sync && (rem = div64(&done, bs, &q)) != 0) {
        for (n = 0; n < BUFSZ; n++)
            buf[n] = 0;
        for (rem = bs - rem; rem; rem -= n) {
            n = rem > BUFSZ ? BUFSZ : (unsigned)rem;
            wr(n);
            addn(&pout, n);
        }
    }
    if (out.kind == K_DEV) {
        if (FAPI_FAILED(DosWrite(out.h, buf, 0)))   /* 0 Byte = sichern  */
            wrerr(FAPI_ERR_WRITE);
        DosClose(out.h);
        if (out.disk >= 0)
            DosRescanDisk(out.disk);
    } else if (out.kind == K_FILE && out.h != STDOUT && FAPI_FAILED(r = DosClose(out.h)))
        wrerr(r);
    t1 = DosQTicks();
    ticks += t1 - t0;
    if (o_prog)
        eputs("\r");
    if (!o_none)
        summary(ticks);
    if (errs)
        DosExit(1);
}
