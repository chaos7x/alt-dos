/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * vrun.c - Dateileser und Bilddekoder unter Linux (32 Bit) pruefen, dieselben
 * Quellen wie in AT-DOS (docs/MEDIEN.md):
 *   vrun DATEI yuv > x.yuv    alle Bilder als yuv420p, Liste auf stderr
 *   vrun DATEI seek [n]       n zufaellige Stellen bildgenau anspringen und mit
 *                             dem Durchlauf vergleichen
 *   vrun DATEI fuzz n         n-mal mit verfaelschten Byte (ASAN)
 *   vrun DATEI draw f B H     erstes Bild als CX_VDRAW im Format f nach stdout
 *   vrun DATEI bgr f         alle Bilder als CX_VDRAW im Format f in voller Groesse
 *   vrun DATEI info           Spuren
 *   vrun DATEI diff n         Bild n im Durchlauf und nach einem Sprung: Unterschied
 *   vrun DATEI speed          nur dekodieren
 *   vrun DATEI hetz n         n-mal springen und dabei wechselnd auslassen wie ein
 *                             zu langsamer Rechner; zaehlt Bilder, die vom
 *                             Durchlauf abweichen, auch solche, die beim
 *                             Auslassen zerfallen. WLEN=n: so viel Speicher
 * Mit -DCODFILE=... laeuft statt der eingebauten Quelle der fertige Block.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include "../../codec/reader.h"
#include "../../codec/timecode.h"

short RDRENTRY(struct rdr_req *r);
#ifndef CODFILE
unsigned codec_main(struct codec_vreq *q);
#define WORK 0x280000
#define OPT 0
#else
static struct codec_head *hd;
#ifndef WORK
#define WORK 0x6000000                  /* 96 MB: auch 1080p                 */
#endif
#ifndef OPT
#define OPT CV_SSE
#endif
static unsigned codec_main(struct codec_vreq *q)
{
    unsigned r;
    struct { unsigned o; unsigned short s; } __attribute__((packed)) p;
    p.o = hd->entry;
    __asm__ volatile("mov %%cs,%0" : "=r"(p.s));
    __asm__ volatile("lcall *%1" : "=a"(r) : "m"(p), "a"(q) :
                     "ebx", "ecx", "edx", "esi", "edi", "memory", "cc");
    return r;
}
#endif

static struct rdr_req r;
static struct rdr_track tr;
static struct codec_vreq q;
static unsigned char *work, buf[0x7000 + CODEC_PAD], head[0x2000];
static unsigned left, off, hlen;
static int vt, last, pf, deny;

static unsigned call(unsigned fn)
{
    q.fn = fn;
    q.size = sizeof(q);
    q.work = work;
    return codec_main(&q);
}
static int fuzz;
static int vopen(void)
{
    memset(&q, 0, sizeof(q));
    q.in = head;
    q.inlen = hlen;
    q.format = tr.format;
    q.width = tr.width;
    q.height = tr.height;
    q.wlen = getenv("WLEN") ? strtoul(getenv("WLEN"), 0, 0) : WORK;
    q.opt = OPT | (tr.flags & RT_PACKET ? 0 : CV_STREAM) | (tr.flags & RT_BMIH ? CV_BPP : 0) | (tr.flags & RT_DTS ? CV_DTS : 0) | CV_ROT(tr.rot & 3);
    if (call(CX_VOPEN) != CR_OK) {
        if (fuzz)
            return 0;
        exit(printf("CX_VOPEN\n"));
    }
    left = last = 0;
    return 1;
}
static int ropen(int f)
{
    int i;
    static char *st;
    free(st);
    st = calloc(1, 65536);
    memset(&r, 0, sizeof(r));
    r.size = sizeof(r);
    r.buf = buf;
    r.bufsize = 0x7000;
    r.fn = RD_INFO;
    RDRENTRY(&r);
    if (((struct rdr_info *)buf)->state > 65280)
        exit(printf("Zustand %u\n", ((struct rdr_info *)buf)->state));
    r.fn = RD_OPEN;
    r.state = st;
    r.file = f;
    r.flags = RO_EXT;
    i = RDRENTRY(&r);
    if (i)
        return i;
    vt = -1;
    for (i = 0; i < r.ntracks; i++) {
        r.fn = RD_TRACK;
        r.track = i;
        if (RDRENTRY(&r))
            return -1;
        if (((struct rdr_track *)buf)->kind == RK_VIDEO && vt < 0) {
            vt = i;
            tr = *(struct rdr_track *)buf;
            hlen = r.len;
            memcpy(head, buf + r.off, hlen);
        }
    }
    r.mask = vt >= 0 ? 1 << vt : 0;
    return vt < 0 ? -2 : 0;
}
/* naechstes Bild, 0 = Ende */
static int eat(void);
static int ahead;                       /* AHEAD=n: bis n Bilder auf Vorrat  */
static int next(unsigned opt, unsigned want)
{
    unsigned rc;
    int i = ahead ? rand() % (ahead + 1) : 0;
    while (i) {
        q.opt = CV_AHEAD;
        rc = call(CX_VDECODE);
        if (q.made)
            exit(fprintf(stderr, "CV_AHEAD liefert ein Bild\n"));
        if (rc == CR_OK)
            i--;
        else if (!eat() || rc == CR_END || rc == CR_BAD)
            break;
    }
    for (;;) {
        q.opt = opt;
        q.pts.lo = want;
        q.pts.hi = 0;
        rc = call(CX_VDECODE);
        if (rc == CR_END || rc == CR_BAD)
            return 0;
        if (rc == CR_OK) {
            if (q.made)
                return 1;
            continue;
        }
        if (last && !left)
            exit(fprintf(stderr, "will mehr trotz Ende\n"));
        eat();
    }
}
/* ein Stueck geben: 0 = am Ende oder kein Platz */
static int eat(void)
{
    if (last && !left)
        return 0;
    if (!left) {
        r.fn = RD_NEXT;
        memset(buf, 0, sizeof(buf));
        RDRENTRY(&r);
        pf = r.pflags;
        left = r.len;
        off = 0;
        if (pf & CP_LAST)
            last = 1;
    }
    q.in = buf + off;
    q.inlen = left;
    q.opt = off ? pf & ~(CP_PTS | CP_GAP) : pf;
    q.pts = r.pts;
    call(CX_VFEED);
    off += q.used;
    left -= q.used;
    return q.used || !q.inlen;
}
static unsigned sum(void)
{
    unsigned h = 5381, i, x, y, w, c;
    if (q.layout >= CVL_RGB) {
        static unsigned d[4096];        /* mit den Farben der Tabelle        */
        struct codec_vreq k = q;
        for (y = 0; y < k.height; y++) {
            q.dw = k.width;
            q.dh = k.height;
            q.dfmt = 32;
            q.dpitch = q.outlen = q.dw * 4;
            q.y0 = y;
            q.rows = 1;
            q.out = (void *)d;
            call(CX_VDRAW);
            for (x = 0; x < k.width; x++)
                h = h * 33 ^ d[x];
        }
        q = k;
        return h;
    }
    for (i = 0; i < 3; i++) {
        w = i ? (q.width + 1) / 2 : q.width;
        c = i ? (q.height + 1) / 2 : q.height;
        for (y = 0; y < c; y++)
            for (x = 0; x < w; x++)
                h = h * 33 ^ q.plane[i][y * q.pitch[i] + x];
    }
    return h;
}
/* Helligkeit jedes vierten Punkts aus dem Durchlauf, fuer hetz: wer auslaesst,
   verzichtet auf den Kantenfilter, aber ein zerfallenes Bild faellt auf */
static unsigned char *seen[20000];
static unsigned small(unsigned t, int put)
{
    unsigned x, y, n = 0, su = 0;
    if (t >= 20000 || !(put || seen[t]))
        return 0;
    if (put && !seen[t])
        seen[t] = malloc((q.width / 4 + 1) * (q.height / 3 + 1));
    for (y = 0; y < q.height; y += 3)   /* beide Halbbilder                  */
        for (x = 0; x < q.width; x += 4, n++)
            if (put)
                seen[t][n] = q.plane[0][y * q.pitch[0] + x];
            else
                su += abs(seen[t][n] - q.plane[0][y * q.pitch[0] + x]);
    return put ? 0 : su * 10 / n;
}
int main(int ac, char **av)
{
    int f = open(av[1], O_RDONLY), rc, i, n;
    const char *m = av[2];
    static unsigned crc[200000], there[200000];
    unsigned y, cnt = 0;
    ahead = getenv("AHEAD") ? atoi(getenv("AHEAD")) : 0;
    work = mmap(0, WORK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
#ifdef CODFILE
    {
        int g = open(getenv("COD") ? getenv("COD") : CODFILE, O_RDONLY);     /* Block */
        hd = mmap((void *)CODEC_BASE, 0x400000, 7, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
        if (g < 0 || hd == MAP_FAILED || read(g, hd, 0x400000) < 100)
            return printf("Block fehlt\n");
        if (hd->work > WORK)
            return printf("work\n");
    }
#endif
    if (!strcmp(m, "fuzz")) {
        char *d;
        fuzz = 1;
        unsigned len = lseek(f, 0, SEEK_END), k;
        d = malloc(len);
        for (n = 0; n < atoi(av[3]); n++) {
            srand(n);
            pread(f, d, len, 0);
            k = 1 + rand() % 300;
            while (k--)
                d[(n & 1 ? rand() % 4096 : rand()) % len] = rand();
            i = memfd_create("x", 0);
            k = n & 2 ? rand() % len : len;
            if (write(i, d, k) < 0)
                return 1;
            fprintf(stderr, "\r%d ", n);
            if (!ropen(i) && vopen()) {
                for (k = 0; k < 60 && next(0, 0); k++)
                    ;
                r.fn = RD_SEEKT;
                r.track = vt;
                r.pts.lo = rand() % (tr.total.lo + 1);
                RDRENTRY(&r);
                call(CX_VFLUSH);
                left = last = 0;
                next(CV_CATCH, r.pts.lo);
            }
            close(i);
        }
        return 0;
    }
    if ((rc = ropen(f)) != 0)
        return printf("oeffnen: %d\n", rc);
    if (!strcmp(m, "info")) {
        for (i = 0; i < r.ntracks; i++) {
            struct rdr_track *t = (void *)buf;
            r.fn = RD_TRACK;
            r.track = i;
            RDRENTRY(&r);
            printf("%d: Art %d %.4s id %02X %u/%u laenge %u rate %u kan %u %ux%u bps %u bild %u/%u tc %08X/%u punkt %u/%u\n",
                   i, t->kind, (char *)&t->format, t->id, t->tnum, t->tden, t->total.lo, t->rate,
                   t->chans, t->width, t->height, t->bitrate, t->fnum, t->fden, t->tcode,
                   t->tcflags, t->anum, t->aden);
        }
        return 0;
    }
    vopen();
    if (!strcmp(m, "speed")) {
        while (next(0, 0))
            cnt++;
        printf("%u Bilder", cnt);
#ifdef CODFILE
        call(99);
        printf(", Speicher %u KB", q.made >> 10);
#endif
        return puts(""), 0;
    }
    if (!strcmp(m, "draw")) {
        unsigned char *o;
        int F = atoi(av[3]), B = F == 8 ? 1 : F == 24 ? 3 : F == 32 ? 4 : 2;
        next(CV_CATCH, 20);
        q.dw = atoi(av[4]);
        q.dh = atoi(av[5]);
        q.dfmt = F;
        q.dpitch = q.dw * B;
        o = calloc(q.dpitch, q.dh);
        for (y = 0; y < q.dh; y += 32) {
            q.y0 = y;
            q.rows = q.dh - y < 32 ? q.dh - y : 32;
            q.out = o + y * q.dpitch;
            q.outlen = q.rows * q.dpitch;
            if (call(CX_VDRAW))
                return fprintf(stderr, "draw\n");
        }
        fwrite(o, q.dpitch, q.dh, stdout);
        return 0;
    }
    if (!strcmp(m, "bgr")) {
        unsigned char *o;
        int F = atoi(av[3]), B = F == 8 ? 1 : F == 24 ? 3 : F == 32 ? 4 : 2;
        while (next(0, 0)) {
            q.dw = q.width;
            q.dh = q.height;
            q.dfmt = F;
            q.dpitch = q.dw * B;
            q.y0 = 0;
            q.rows = q.dh;
            q.outlen = q.dpitch * q.dh;
            q.out = o = malloc(q.outlen);
            if (call(CX_VDRAW))
                return fprintf(stderr, "draw\n");
            fwrite(o, q.dpitch, q.dh, stdout);
            free(o);
        }
        return 0;
    }
    if (!strcmp(m, "diff")) {           /* wie weit liegt der Sprung auf Bild n daneben? */
        unsigned t = atoi(av[3]), d, mx = 0, su = 0;
        unsigned char *k;
        while (next(0, 0) && q.pts.lo != t)
            ;
        k = malloc(q.pitch[0] * q.height);
        memcpy(k, q.plane[0], q.pitch[0] * q.height);
        r.fn = RD_SEEKT;
        r.track = vt;
        r.pts.lo = t;
        r.pts.hi = 0;
        RDRENTRY(&r);
        printf("Leser: ab %u, ", r.pts.lo);
        call(CX_VFLUSH);
        left = last = 0;
        next(CV_CATCH, t);
        for (y = 0; y < q.height; y++)
            for (i = 0; i < q.width; i++) {
                d = abs(k[y * q.pitch[0] + i] - q.plane[0][y * q.pitch[0] + i]);
                su += d;
                mx = d > mx ? d : mx;
            }
        printf("Bild %u statt %u, max %u, Summe %u\n", q.pts.lo, t, mx, su);
        return 0;
    }
    while (next(0, 0)) {
        if (cnt < 200000 && q.pts.lo < 200000)
            crc[q.pts.lo] = sum(), there[q.pts.lo] = 1;
        if (!strcmp(m, "hetz") && q.layout < CVL_RGB)
            small(q.pts.lo, 1);
        cnt++;
        if (!strcmp(m, "yuv")) {
            if (q.layout == CVL_CONV)   /* 4:1:0, 10 Bit ...: keine 4:2:0-Ebenen */
                return fprintf(stderr, "nicht 4:2:0, bgr nehmen\n");
            fprintf(stderr, "%u %c %02u:%02u:%02u:%02u f%u e%u\n", q.pts.lo, "?IPB"[q.type],
                    q.tcode >> 24, q.tcode >> 16 & 255, q.tcode >> 8 & 255, q.tcode & 255,
                    q.tcflags, q.errors);
            for (i = 0; i < 3; i++)
                for (y = 0; y < (i ? (q.height + 1) / 2 : q.height); y++)
                    fwrite(q.plane[i] + y * q.pitch[i], 1, i ? (q.width + 1) / 2 : q.width, stdout);
        }
    }
    if (!strcmp(m, "hetz")) {
        static const unsigned op[] = { 0, CV_SKIPB, CV_SKIPBI | CV_SKIPB, CV_SKIPREF | CV_SKIPB };
        unsigned t, k, bad = 0, all = 0, o = 0, nl = 0, lo = 0, lp = 0, vz = 0;
        for (i = 0; i < atoi(av[3]); i++) {
            /* der Sprung trifft den Dekoder auch mitten in der Arbeit */
            for (k = i ? rand() % 24 : 0; k; k--) {
                q.opt = rand() & 1 ? CV_AHEAD : op[rand() & 3] | (rand() & 3 ? 0 : CV_CATCH);
                q.pts.lo = t;
                q.pts.hi = 0;
                if (call(CX_VDECODE) == CR_MORE)
                    eat();
            }
            r.fn = RD_SEEKT;
            r.track = vt;
            r.pts.lo = t = rand() % cnt;
            r.pts.hi = 0;
            RDRENTRY(&r);
            call(CX_VFLUSH);
            left = last = 0;
            for (k = 0; k < 80 && next(k ? o : rand() & 1 ? CV_CATCH : CV_SKIPB, t); k++) {
                all++;
                if (sum() != crc[q.pts.lo]) {
                    y = q.layout < CVL_RGB ? small(q.pts.lo, 0) : 0;
                    /* heil, aber um hoechstens drei verzaehlt (Bild ohne Zeit) */
                    for (n = -3; y > 20 && n < 4; n++)
                        if ((int)q.pts.lo + n >= 0 && q.pts.lo + n < 20000 && seen[q.pts.lo + n] &&
                            !small(q.pts.lo + n, 0))
                            y = 1, vz++;
                    if (y == 1)
                        ;
                    else if (y > 20) {
                        printf("Bild %u %c zerfallen (Abweichung %u), Auslassen %X\n", q.pts.lo, "?IPB"[q.type], y / 10, o);
                        bad++;
                    } else if (o & (CV_SKIPB | CV_SKIPBI | CV_SKIPREF))
                        nl++;           /* ohne Kantenfilter: gewollt        */
                    else {
                        if (!bad++ || getenv("VIEL"))
                            printf("Bild %u %c nach Sprung auf %u (%u.), zuletzt ausgelassen %X bei %u\n",
                                   q.pts.lo, "?IPB"[q.type], t, k, lo, lp);
                    }
                }
                if (o)
                    lo = o, lp = q.pts.lo;
                if (rand() % 8 == 0)
                    o = op[rand() & 3];
                /* wie keyskip in apps/medlib.c: Daten bis zum naechsten I-Bild weg,
                   der Dekoder erfaehrt es mit dem ersten Stueck danach */
                if (!last && !(tr.flags & RT_PACKET) && q.pts.lo + 100 < cnt && rand() % 30 == 0) {
                    do                  /* medlib laesst nur aus, wenn er hungert */
                        q.opt = 0;
                    while (call(CX_VDECODE) == CR_OK);
                    do {
                        last = 0;
                        r.fn = RD_NEXT;
                        RDRENTRY(&r);
                    } while (r.len && (r.pflags & (CP_KEY | CP_START)) != (CP_KEY | CP_START));
                    if (r.len) {
                        pf = r.pflags | CP_GAP;
                        left = r.len;
                        off = 0;
                        if (getenv("VIEL"))
                            printf("Luecke nach Bild %u, weiter bei %u\n", lp = q.pts.lo, r.pts.lo);
                        q.pts.lo = q.pts.hi = 0;
                        q.opt = CV_SKIPREF;
                        if (call(CX_VDECODE) == CR_OK && q.made)
                            nl++;
                        o = 0;
                    } else
                        left = 0;       /* eat meldet das Ende               */
                }
            }
            if (k < 80 && !last) {      /* der Dekoder hoert mitten im Film auf */
                printf("Ende zu frueh: Sprung auf %u, nach %u Bildern, e%u\n", t, k, q.errors);
                bad++;
            }
        }
        printf("%u Bilder, %u falsch, %u beim Auslassen anders, %u verzaehlt, e%u\n", all, bad, nl, vz, q.errors);
        return bad != 0;
    }
    if (strcmp(m, "seek"))
        return 0;
    n = ac > 3 ? atoi(av[3]) : 60;
    printf("%u Bilder, Leser sagt %u\n", cnt, tr.total.lo);
    for (i = rc = 0; i < n; i++) {
        unsigned t = i == 0 ? 0 : i == 1 ? cnt - 1 : rand() % cnt, k;
        r.fn = RD_SEEKT;
        r.track = vt;
        r.pts.lo = t;
        r.pts.hi = 0;
        if (RDRENTRY(&r)) {
            printf("RD_SEEKT\n");
            return 1;
        }
        k = r.pts.lo;
        while (!there[t])               /* leeres Stueck: das naechste Bild  */
            t++;
        call(CX_VFLUSH);
        left = last = 0;
        if (!next(CV_CATCH, t) || q.pts.lo != t || sum() != crc[t]) {
            printf("Bild %u: ab %u kam %u, %s\n", t, k, q.pts.lo,
                   sum() == crc[t] ? "gleich" : "ANDERS");
            rc = 1;
        }
        for (k = 1; !rc && k <= 40 && t + k < cnt; k++)     /* und weiter */
            if (!next(0, 0) || sum() != crc[q.pts.lo]) {
                printf("Bild %u nach Sprung auf %u: ANDERS\n", q.pts.lo, t);
                rc = 1;
            }
    }
    printf(rc ? "FEHLER\n" : "%d Spruenge gut\n", n);
    return rc;
}
