/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * FAPI32S.EXE - FAPI32-Programme der 7.x auf der 6.x (docs/FAPI32S.md)
 *
 * Der Kernel startet statt eines ELF-Programms diesen Wirt (PK_ELF,
 * kernel/progkind.c). Er legt ein flaches Fenster an, laedt das Programm an
 * seine Adresse und beantwortet dessen Aufrufe der nativen API (INT C0h) mit
 * der FAPI der 6.x. Programme mit Fenstern bekommen FAPI32W.EXE, dieselbe Quelle
 * mit F32W (task_fapi32w.c). Was fehlt, meldet NK_E_NOCALL.
 *
 * Alles vom Programm ist ungeprueft: Zeiger nur ueber f_in/f_out, Handles nur
 * ueber obj().
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"
#include "utf.h"
#include "codblk.h"                     /* fapi_far                          */
#include "f32.h"
#ifdef F32W
#include "f32disp.h"
#endif

typedef char chk_start[sizeof(struct nk_start) == 56 ? 1 : -1];
typedef char chk_stat[sizeof(struct nk_procstat) == 144 ? 1 : -1];
typedef char chk_vol[sizeof(struct nk_volinfo) == 84 ? 1 : -1];
typedef char chk_info[sizeof(struct fapi_xcpt_info) == 68 ? 1 : -1];

/* f32thk.asm */
extern unsigned f_dsel, f_csel;
extern struct fapi_xcpt_info f_rg, f_xi;
void f_run(void);
void f_arm(void);
unsigned f_in(void *d, u32 s, unsigned n, unsigned sel);
#pragma aux f_in __parm [__di] [__dx __ax] [__cx] [__bx] __value [__ax] __modify [];
unsigned f_out(u32 d, const void *s, unsigned n, unsigned sel);
#pragma aux f_out __parm [__dx __ax] [__si] [__cx] [__bx] __value [__ax] __modify [];

/* ---- Fenster und Speicher ------------------------------------------------
   0 .. 64 KB bleibt frei (Nullzeiger), das Programm liegt ab 400000h, danach
   NK_MEM_ALLOC, ganz oben der Stapel. Belegt wird nur, was gebraucht wird. */
#define SLOTS     512                   /* 32 MB                             */
#define WEND      ((u32)SLOTS << 16)
#define STKMAX    0x100000UL
#define STKLOW    (WEND - STKMAX)
#define MLOW      0x10000UL
#define MTOP      (STKLOW - 0x10000UL)
#define PG(x)     (((x) + 4095) & ~4095UL)
#define NREG      40

static struct { u32 at, len; } reg[NREG];       /* nach Adresse geordnet     */
static unsigned nreg;
static u32 wbase;                       /* linear, wegen cr2                 */
static u32 mbase, stk;                  /* ab hier frei; Stapel belegt ab    */
static struct fapi_w32mem wm;

static unsigned wmem(u32 off, u32 len, unsigned op)
{
    wm.off = off;
    wm.len = len;
    wm.op = op;
    return fapi_call(FAPI_SEGCTL, SEG_W32MEM, f_dsel, (unsigned)&wm);
}

static long m_alloc(u32 at, u32 len, unsigned prot)
{
    unsigned i, k;
    u32 p = mbase;
    len = PG(len);
    if (!len || len > MTOP || at & 4095)
        return NK_E_ARG;
    if (nreg == NREG)
        return NK_E_NOMEM;
    for (i = 0; i < nreg; p = (reg[i].at + reg[i].len + 0xFFFFUL) & 0xFFFF0000UL, i++)
        if (at ? at < reg[i].at : p + len <= reg[i].at)
            break;
    if (at) {
        if (at < MLOW || at > MTOP - len || (at < mbase && at + len > 0x400000UL) ||
            (i && reg[i - 1].at + reg[i - 1].len > at) || (i < nreg && at + len > reg[i].at))
            return NK_E_NOMEM;
        p = at;
    }
    if (p > MTOP - len)
        return NK_E_NOMEM;
    if (prot && (wmem(p, len, W32M_COMMIT) || (!(prot & NKP_W) && wmem(p, len, W32M_RO)))) {
        wmem(p, len, W32M_FREE);
        return NK_E_NOMEM;
    }
    for (k = nreg++; k > i; k--) {
        reg[k].at = reg[k - 1].at;
        reg[k].len = reg[k - 1].len;
    }
    reg[i].at = p;
    reg[i].len = len;
    return (long)p;
}

static int m_find(u32 at)
{
    unsigned i;
    for (i = 0; i < nreg; i++)
        if (at >= reg[i].at && at - reg[i].at < reg[i].len)
            return (int)i;
    return -1;
}

static long m_free(u32 at, u32 len)
{
    int i = m_find(at);
    if (i < 0 || at & 4095)
        return NK_E_ARG;
    if (!len) {
        if (reg[i].at != at)
            return NK_E_ARG;
        len = reg[i].len;
    }
    len = PG(len);
    if (len > reg[i].len - (at - reg[i].at))
        return NK_E_ARG;
    wmem(at, len, W32M_FREE);
    if (len == reg[i].len) {
        for (nreg--; (unsigned)i < nreg; i++) {
            reg[i].at = reg[i + 1].at;
            reg[i].len = reg[i + 1].len;
        }
    } else if (at == reg[i].at) {
        reg[i].at += len;
        reg[i].len -= len;
    } else if (at + len == reg[i].at + reg[i].len)
        reg[i].len -= len;              /* mittendrin: bleibt vorgemerkt     */
    return 0;
}

static long m_prot(u32 at, u32 len, unsigned prot)
{
    int i = m_find(at);
    len = PG(len);
    if (i < 0 || at & 4095 || !len || len > reg[i].len - (at - reg[i].at))
        return NK_E_ARG;
    if (prot && wmem(at, len, W32M_COMMIT))
        return NK_E_NOMEM;
    wmem(at, len, !prot ? W32M_NONE : prot & NKP_W ? W32M_RW : W32M_RO);
    return 0;
}

/* Stapel bis at hinunter belegen; 0 = gut */
static int grow(u32 at)
{
    u32 n;
    if (at >= stk)
        return at >= WEND;
    if (at < STKLOW + 4096)
        return 1;
    n = at & ~4095UL;
    if (n >= STKLOW + 0x4000)           /* etwas auf Vorrat                  */
        n -= 0x3000;
    if (wmem(n, stk - n, W32M_COMMIT))
        return 1;
    stk = n;
    return 0;
}

/* ---- Objekte und Handles ------------------------------------------------- */
#define O_FREE   0
#define O_FILE   1
#define O_DIR    2
#define O_CON    3
#define O_NULL   4                      /* auch Geraete der 6.x (fh)         */
#define O_PIPE   5
#define O_PROC   6
#define O_SYNC   7
#define O_BREAK  8
#define O_THR    10                     /* Thread: done = beendet            */
#define O_DSP    9                      /* Anzeigedienst: state 0 liest, 1 schreibt */

#define NOBJ     40
#define NHND     64
#define NPATH    20
#define NOH      0xFFFF

static struct obj {
    u8  kind, refs, flags, path;        /* flags: NKF_*, NKB_*, NKO_*        */
    unsigned fh;                        /* Handle der FAPI; PROC: PID        */
    u32 pos;                            /* Datei; DIR: naechster Eintrag;    */
    int rc;                             /* SYNC: Stand; PROC: Ergebnis       */
    u8  done, state;
} ob[NOBJ];
static u8 hnd[NHND];                    /* Objekt + 1                        */
static char paths[NPATH][FAPI_PATHLEN];
static u8 pused[NPATH];

static char p1[FAPI_PATHLEN], p2[FAPI_PATHLEN];
static u8 raw[NK_PATHMAX];
static u8 buf[4096];
static struct fapi_dirent_s de;
static unsigned kahead, full;
static unsigned nbrk;                   /* Zahl der NKO_BREAK                */
static volatile unsigned char brk;
#ifdef F32W
static u8 gui;                          /* Oberflaeche ist verbunden         */
#endif
static u32 filter[2] = { 0xFFFFFFFFUL, 0xFFFFFFFFUL };

#ifdef F32W
static u8 dspn[8];                      /* Handles je Verbindung zum Dienst  */
#endif

static struct obj *obj(u32 h)
{
    return h < NHND && hnd[(unsigned)h] ? &ob[hnd[(unsigned)h] - 1] : 0;
}
static struct obj *onew(unsigned kind)
{
    unsigned i;
    for (i = 0; i < NOBJ; i++)
        if (!ob[i].refs) {
            ob[i].kind = (u8)kind;
            ob[i].refs = 1;
            ob[i].flags = ob[i].done = ob[i].state = 0;
            ob[i].path = 0xFF;
            ob[i].fh = NOH;
            ob[i].pos = 0;
            ob[i].rc = 0;
            return &ob[i];
        }
    return 0;
}
static void oput(struct obj *o)
{
    if (--o->refs)
        return;
    if (o->path != 0xFF)
        pused[o->path] = 0;
    if (o->fh != NOH && o->fh > STDERR && o->kind != O_PROC && o->kind != O_DSP)
        DosClose(o->fh);
#ifdef F32W
    if (o->kind == O_DSP && !--dspn[o->fh])
        dsp_shut(o->fh);
#endif
    if (o->kind == O_BREAK && !--nbrk)
        fapi_call(FAPI_SETSIGHANDLER, 0, 0, 0);
}
static long give(struct obj *o)
{
    unsigned i;
    if (!o)
        return NK_E_NOMEM;
    for (i = 3; i < NHND; i++)
        if (!hnd[i]) {
            hnd[i] = (u8)(o - ob + 1);
            return i;
        }
    oput(o);
    return NK_E_NOMEM;
}
static int setpath(struct obj *o, const char *p)
{
    unsigned i;
    for (i = 0; i < NPATH; i++)
        if (!pused[i]) {
            pused[i] = 1;
            o->path = (u8)i;
            scopy(paths[i], p, FAPI_PATHLEN);
            return 1;
        }
    return 0;
}

/* FAPI-Fehler -> NK_E_*; allg fuer FAPI_ERROR */
static long err(unsigned r, int allg)
{
    static const signed char t[16] = {
        NK_E_IO, NK_E_INTR, NK_E_DENIED, NK_E_NOTFOUND, NK_E_RESET, NK_E_TIMEOUT,
        NK_E_TIMEOUT, NK_E_NONET, NK_E_IO, NK_E_NOMEDIA, NK_E_BUSY, NK_E_DENIED,
        NK_E_EXISTS, NK_E_FULL, NK_E_DENIED, 0 };
    if (!FAPI_FAILED(r))
        return r;
    return r == FAPI_ERROR ? allg : t[r - FAPI_ERR_FIRST];
}

/* ---- Zeit ---------------------------------------------------------------- */
static const u8 tage[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
static unsigned mlen(unsigned m, unsigned y)
{
    return tage[m] + (m == 1 && !(y & 3) && y != 2100);
}
static unsigned ylen(unsigned y) { return y & 3 || y == 2100 ? 365 : 366; }

static u32 zeit(unsigned d, unsigned t) /* FAT -> Sekunden seit 1970         */
{
    unsigned y = 1980 + (d >> 9), m = (d >> 5 & 15) - 1, i, n = (d & 31) - 1;
    if (m > 11 || n > 30)
        return 0;
    for (i = 1970; i < y; i++)
        n += ylen(i);
    for (i = 0; i < m; i++)
        n += mlen(i, y);
    return n * 86400UL + (t >> 11) * 3600UL + (t >> 5 & 63) * 60 + (t & 31) * 2;
}
static void fatzeit(u32 s, unsigned short *dt)
{
    unsigned n = (unsigned)(s / 86400UL), y, m;
    u32 r = s % 86400UL;
    for (y = 1970; n >= ylen(y); y++)
        n -= ylen(y);
    for (m = 0; n >= mlen(m, y); m++)
        n -= mlen(m, y);
    dt[0] = y < 1980 ? 0x21 : (y - 1980) << 9 | (m + 1) << 5 | (n + 1);
    y = (unsigned)(r >> 1);             /* halbe Minuten passen in 16 Bit    */
    dt[1] = y / 1800 << 11 | y / 30 % 60 << 5 | y % 30;
}
static void us(u32 t, u32 *q)           /* Takte zu 10 ms -> Mikrosekunden   */
{
    u32 a = (t & 0xFFFF) * 10000UL, b = (t >> 16) * 10000UL;
    q[0] = a + (b << 16);
    q[1] = (b >> 16) + (q[0] < a);
}

/* ---- Pfade --------------------------------------------------------------- */
static long getpath(u32 s, u32 n, char *d)
{
    if (!n || n > NK_PATHMAX)
        return NK_E_ARG;
    if (f_in(raw, s, (unsigned)n, 0))
        return NK_E_PTR;
    utf_437(d, FAPI_PATHLEN, raw, (unsigned)n);
    if (d[1] != ':')
        return NK_E_NOTFOUND;
    if (!d[2])
        scopy(d + 2, "\\", 2);
    return 0;
}

/* steht p fuer ein Verzeichnis? (Das eigene aktuelle ist immer ein Stamm.) */
static int isdir(char *p)
{
    char root[4];
    if ((p[2] == '\\' || p[2] == '/') && !p[3])
        return 1;
    if (!FAPI_FAILED(DosFindEntry(&de, 0, p)))
        return 1;
    if (FAPI_FAILED(DosChDir(p)))
        return 0;
    root[0] = p[0]; root[1] = ':'; root[2] = '\\'; root[3] = 0;
    DosChDir(root);
    return 1;
}

static int dot(const char *n) { return n[0] == '.' && (!n[1] || (n[1] == '.' && !n[2])); }

/* Eintrag zu p im uebergeordneten Verzeichnis -> de; 0 = gefunden */
static int lookup(char *p)
{
    unsigned i, n = 0;
    char *b = p, c;
    for (i = 0; p[i]; i++)
        if (p[i] == '\\' || p[i] == '/')
            b = p + i + 1;
    if (!*b)
        return 1;
    scopy(p2, p, sizeof(p2));
    p2[b - p > 3 ? b - p - 1 : 3] = 0;
    for (;; n++) {
        if (FAPI_FAILED(DosFindEntry(&de, n | FIND_SNAME | FIND_LNAME, p2)))
            return 1;
        for (i = 0; (c = up(b[i])) == up(de.name[i]) && c; i++)
            ;
        if (!c && !de.name[i])
            return 0;
        for (i = 0; (c = up(b[i])) == up(de.sname[i]) && c; i++)
            ;
        if (!c && !de.sname[i])
            return 0;
    }
}

/* ---- Dateien ------------------------------------------------------------- */
static long n_open(u32 s, u32 n, unsigned f)
{
    struct obj *o;
    unsigned h;
    u32 null = 0;
    long r;
    if (f & NKF_VOLUME)
        return NK_E_DENIED;             /* Plattenwerkzeuge: die der 6.x     */
    if ((f & (NKF_TRUNC | NKF_APPEND) && !(f & NKF_WRITE)) || (f & NKF_DIR && f & NKF_WRITE))
        return NK_E_ARG;
    r = getpath(s, n, p1);
    if (r)
        return r;
    if (f & NKF_DIR) {
        if (f & NKF_CREATE) {
            h = DosMkDir(p1);
            if (FAPI_FAILED(h) && (h != FAPI_ERR_EXIST || f & NKF_EXCL))
                return err(h, NK_E_NOTFOUND);
        }
        h = FAPI_ERROR;
    } else {
        if (f & NKF_EXCL && f & NKF_CREATE) {
            h = DosOpen(p1);
            if (!FAPI_FAILED(h))
                DosClose(h);
            if (h != FAPI_ERROR || isdir(p1))
                return FAPI_FAILED(h) && h != FAPI_ERROR && h != FAPI_ERR_INUSE ?
                       err(h, 0) : NK_E_EXISTS;
        }
        h = !(f & NKF_WRITE) && !(f & NKF_CREATE) ? DosOpen(p1) :
            f & NKF_CREATE ? (f & NKF_TRUNC ? DosCreate(p1) : DosAppend(p1)) : DosOpenRW(p1);
    }
    if (FAPI_FAILED(h)) {
        if (h != FAPI_ERROR && !(h == FAPI_ERR_DENIED && f & NKF_CREATE))
            return err(h, 0);
        if (!isdir(p1))
            return h == FAPI_ERROR ? NK_E_NOTFOUND : NK_E_DENIED;
        if (f & NKF_WRITE)
            return NK_E_DENIED;
        o = onew(O_DIR);
    } else {
        if (f & NKF_TRUNC && !(f & NKF_CREATE))
            DosNewSize(h, &null);
        DosSeek(h, &null);
        o = onew(DosQHandType(h) == HT_FILE ? O_FILE : O_NULL);
        if (o)
            o->fh = h;
        else
            DosClose(h);
    }
    if (o && !setpath(o, p1)) {
        oput(o);
        o = 0;
    }
    if (o)
        o->flags = (u8)f;
    return give(o);
}

/* len Byte zwischen Handle und Programm: kleine Stuecke ueber buf, grosse
   direkt im Fenster. wr = schreiben */
static long io(struct obj *o, u32 p, u32 len, int wr)
{
    u32 done = 0;
    unsigned n, r, s;
    while (done < len) {
        if (len - done >= 0x3000 && !wmem(p + done, len - done, W32M_TEST) &&
            !FAPI_FAILED(s = wmem(p + done, len - done > 0x7000 ? 0x7000 : len - done, W32M_SEG))) {
            n = len - done > 0x7000 ? 0x7000 : (unsigned)(len - done);
            r = fapi_far(wr ? FAPI_WRITE : FAPI_READ, s, o->fh, 0, n);
            DosFreeSeg(s);
        } else {
            n = len - done > sizeof(buf) ? sizeof(buf) : (unsigned)(len - done);
            if (wr && f_in(buf, p + done, n, 0))
                return done ? (long)done : NK_E_PTR;
            r = wr ? DosWrite(o->fh, buf, n) : DosRead(o->fh, buf, n);
            if (!wr && !FAPI_FAILED(r) && r && f_out(p + done, buf, r, 0))
                return done ? (long)done : NK_E_PTR;
        }
        if (FAPI_FAILED(r))
            return done ? (long)done : err(r, o->kind == O_PIPE && wr ? NK_E_PIPE : NK_E_IO);
        done += r;
        if (r < n || (o->kind == O_PIPE && !wr))
            break;
    }
    return (long)done;
}

/* teilt o die Stelle mit einem anderen Programm (0 bis 2, geerbt oder
   vererbt)? Dann gilt die der FAPI */
static void where(struct obj *o)
{
    u32 n = 0;
    if (o->state && !fapi_call(FAPI_SEEK, o->fh, (unsigned)&n, 1))
        o->pos = n;
}

/* Datei ab der genannten Stelle, -1 = ab dem Dateizeiger */
static long fio(struct obj *o, const u32 *a, int wr)
{
    u32 alt, at;
    long r;
    where(o);
    alt = o->pos;
    if (wr && !(o->flags & NKF_WRITE))
        return NK_E_DENIED;
    if (a[3] != NK_POS || a[4] != NK_POS) {
        if (a[4])
            return wr ? NK_E_FULL : 0;
        at = a[3];
        DosSeek(o->fh, &at);
        r = at != a[3] && !wr ? 0 : io(o, a[1], a[2], wr);
        DosSeek(o->fh, &alt);
        return r;
    }
    if (wr && o->flags & NKF_APPEND) {
        alt = 0xFFFFFFFFUL;
        DosSeek(o->fh, &alt);
        o->pos = alt;
    }
    r = io(o, a[1], a[2], wr);
    if (r > 0)
        o->pos += (u32)r;
    return r;
}

static void fillinfo(struct nk_fileinfo *i, u32 size, unsigned attr, unsigned d, unsigned t)
{
    i->size_lo = attr & 0x10 ? 0 : size;
    i->attr = attr & 0x37;
    i->mtime = zeit(d, t);
}

static long n_fileinfo(struct obj *o, u32 to)
{
    struct nk_fileinfo i;
    struct fapi_fhinfo fh;
    unsigned k;
    for (k = 0; k < sizeof(i); k++)
        ((char *)&i)[k] = 0;
    switch (o->kind) {
    case O_FILE:
        if (fapi_call(FAPI_FHINFO, o->fh, (unsigned)&fh, 0))
            return NK_E_IO;
        fillinfo(&i, fh.size, fh.attr, fh.date, fh.time);
        where(o);
        i.pos_lo = o->pos;
        break;
    case O_DIR:
        i.attr = 0x10;
        if (!lookup(paths[o->path]))
            fillinfo(&i, 0, de.attr | 0x10, de.date, de.time);
        break;
    case O_CON:  i.kind = NKH_CONSOLE; break;
    case O_PIPE: i.kind = NKH_PIPE; break;
    case O_NULL: i.kind = NKH_NULL; break;
    default:     return NK_E_HANDLE;
    }
    return f_out(to, &i, sizeof(i), 0) ? NK_E_PTR : 0;
}

static long n_setinfo(struct obj *o, u32 from, unsigned w)
{
    struct nk_fileinfo i;
    struct fapi_fhinfo fh;
    struct fapi_finfo fi;
    unsigned r = 0;
    if (f_in(&i, from, sizeof(i), 0))
        return NK_E_PTR;
    if (o->kind != O_FILE && o->kind != O_DIR)
        return NK_E_HANDLE;
    if (w & NKI_SIZE) {
        if (!(o->flags & NKF_WRITE))
            return NK_E_DENIED;
        r = DosNewSize(o->fh, &i.size_lo);
        if (FAPI_FAILED(r))
            return err(r, NK_E_FULL);
    }
    if (w & NKI_POS && o->kind == O_FILE) {
        DosSeek(o->fh, &i.pos_lo);
        o->pos = i.pos_lo;
    } else if (w & NKI_POS)
        o->pos = i.pos_lo;
    if (!(w & (NKI_ATTR | NKI_TIME)))
        return 0;
    fi.mask = (w & NKI_ATTR ? 1 : 0) | (w & NKI_TIME ? 2 : 0);
    fi.attr = (unsigned)i.attr & 0x27;
    fatzeit(i.mtime, &fi.date);
    if (o->flags & NKF_WRITE) {
        fh.mask = fi.mask;
        fh.attr = fi.attr;
        fh.date = fi.date;
        fh.time = fi.time;
        r = fapi_call(FAPI_FHINFO, o->fh, (unsigned)&fh, 1);
    } else {                            /* die FAPI will die Datei zu haben  */
        if (o->path == 0xFF)
            return NK_E_DENIED;
        if (o->kind == O_FILE)
            DosClose(o->fh);
        r = DosSetFInfo(paths[o->path], &fi);
        if (o->kind == O_FILE) {
            o->fh = DosOpen(paths[o->path]);
            if (FAPI_FAILED(o->fh))
                o->fh = NOH;
            else
                DosSeek(o->fh, &o->pos);
        }
    }
    return err(r, NK_E_DENIED);
}

static long n_readdir(struct obj *o, u32 to)
{
    static char u[768];
    struct nk_fileinfo i;
    unsigned n, k;
    if (o->kind != O_DIR)
        return NK_E_HANDLE;
    do {
        n = DosFindEntry(&de, (unsigned)o->pos | FIND_SNAME | FIND_LNAME, paths[o->path]);
        if (FAPI_FAILED(n))
            return err(n, NK_E_NOTFOUND);
        o->pos++;
    } while (dot(de.name));
    for (k = 0; k < sizeof(i); k++)
        ((char *)&i)[k] = 0;
    fillinfo(&i, de.size, de.attr, de.date, de.time);
    utf_from(de.name, u, sizeof(u) - 14);
    n = slen(u);
    ((u32 *)raw)[0] = n;
    k = n + 1;
    if (de.sname[0] && !same(de.sname, de.name))
        scopy(u + k, de.sname, 13);
    else
        u[k] = 0;
    k += slen(u + k) + 1;
    return f_out(to, &i, sizeof(i), 0) || f_out(to + sizeof(i), raw, 4, 0) ||
           f_out(to + sizeof(i) + 4, u, k, 0) ? NK_E_PTR : 0;
}

static long n_remove(u32 s, u32 n)
{
    unsigned r;
    long e = getpath(s, n, p1);
    if (e)
        return e;
    r = DosDelete(p1);
    if (r == FAPI_ERROR && isdir(p1)) {
        r = DosRmDir(p1);
        return r == FAPI_ERR_DENIED ? NK_E_NOTEMPTY : err(r, NK_E_NOTFOUND);
    }
    return err(r, NK_E_NOTFOUND);
}

static long n_rename(const u32 *a)
{
    unsigned r;
    long e = getpath(a[2], a[3], p2);
    if (!e)
        e = getpath(a[0], a[1], p1);
    if (e)
        return e;
    if (up(p1[0]) != up(p2[0]))
        return NK_E_VOLUME;
    r = DosMove(p1, p2);
    if (r == FAPI_ERR_EXIST && a[4] & 1) {
        DosDelete(p2);
        r = DosMove(p1, p2);
    }
    return err(r, NK_E_NOTFOUND);
}

static long n_volinfo(unsigned d, u32 to)
{
    static struct nk_volinfo v;
    struct fapi_fsinfo fi;
    struct fapi_label l;
    struct { u32 b, kb, cl; unsigned short spc; } g;
    unsigned k;
    d = (d | 0x20) - 'a';
    if (d > 25 || FAPI_FAILED(DosQFSInfo(d, &fi)))
        return NK_E_NOTFOUND;
    for (k = 0; k < sizeof(v); k++)
        ((char *)&v)[k] = 0;
    v.disk = fi.disk ? fi.disk - 1 : 0xFFFFFFFFUL;
    v.start_lo = fi.hidden;
    v.sectors_lo = fi.bsize == 2048 ? fi.sectors << 2 : fi.sectors;
    v.total_kb = v.sectors_lo >> 1;
    v.type = fi.ptype;
    v.flags = (fi.flags & FSI_DIRTY ? NKV_DIRTY : 0) | (fi.flags & FSI_GPT ? NKV_GPT : 0) |
              (fi.flags & FSI_READONLY ? NKV_FSRO : 0) | (fi.flags & FSI_REMOTE ? NKV_SERVED : 0) |
              (fi.bsize == 2048 ? NKV_CD : fi.flags & FSI_REMOVABLE && !(fi.flags & FSI_REMDISK) ? NKV_FLOPPY : 0);
    if (fi.flags & FSI_NOMEDIA)
        v.flags |= NKV_NOMEDIA;
    else if (same(fi.fsname, "RAW"))
        v.flags |= NKV_RAW;
    else {
        scopy(v.fs, fi.fsname, sizeof(v.fs));
        g.cl = 0;
        g.spc = 0;
        if (!FAPI_FAILED(DosFreeSpaceGeo(d, &g))) {
            v.free_kb = g.kb;
            if (g.spc) {
                v.total_kb = g.cl * g.spc >> 1;
                if (same(v.fs, "FAT"))
                    scopy(v.fs, g.cl < 4085 ? "FAT12" : g.cl < 65525UL ? "FAT16" : "FAT32", 8);
            }
        } else if (!FAPI_FAILED(DosFreeSpaceKB(d, &g)))
            v.free_kb = g.kb;
        if (!FAPI_FAILED(DosLabel(d, &l, 0))) {
            utf_from(l.label, v.label, sizeof(v.label));
            v.serial = l.serial;
        }
    }
    return f_out(to, &v, sizeof(v), 0) ? NK_E_PTR : 0;
}

/* ---- Konsole ------------------------------------------------------------- */
static void onbrk(unsigned sig)
{
    if (sig == SIG_BREAK)
        brk = 1;
}

static unsigned nkkey(unsigned k)       /* Taste der 6.x -> NK_READ          */
{
    unsigned char c = (unsigned char)k, s = (unsigned char)(k >> 8);
    return KEY_EXT(c, s) ? 0x100 | s : c;
}

static int hascon(void) { return KbdPeek() != FAPI_ERR_NOCON; }

static long con_read(u32 to, u32 len)
{
    unsigned k[16], n = 0, m = len >= 32 ? 16 : (unsigned)len / 2;
    if (!m)
        return NK_E_ARG;
    while (!kahead) {
        kahead = KbdCharIn();
        if (kahead == FAPI_ERR_NOCON) {
            kahead = 0;
            return 0;
        }
    }
    do {
        k[n++] = nkkey(kahead);
        kahead = n < m && KbdPeek() ? KbdCharIn() : 0;
    } while (kahead);
    return f_out(to, k, n * 2, 0) ? NK_E_PTR : n * 2;
}

static unsigned vbuf;                   /* Selektor aus VioGetBuf            */
static unsigned vsel(void)
{
    if (!vbuf) {
        vbuf = VioGetBuf();
        if (FAPI_FAILED(vbuf))
            vbuf = 0;
    }
    return vbuf;
}
static unsigned curpos(void) { return fapi_call(FAPI_VIOSETCURPOS, 0xFFFE, 0, 0); }

/* n Zeichen in Farbe a: schreiben wie sonst, dann je Stueck ohne Steuer-
   zeichen die Zellen vor der Schreibstelle faerben */
static void colour(const u8 *s, unsigned n, unsigned a)
{
    unsigned i, k, p;
    unsigned char __far *v = vsel() ? MK_FP(vbuf, 0) : 0;
    for (; n; s += i, n -= i) {
        for (i = 0; i < n && i < 80 && s[i] >= 32; i++)
            ;
        if (!i) {
            VioWrtTTY(s, 1);
            i = 1;
            continue;
        }
        VioWrtTTY(s, i);
        p = curpos() & 0x7FFF;
        p = (p >> 8) * 80 + (p & 255);
        if (!v || p < i)
            continue;
        for (k = p - i; k < p; k++)
            v[k * 2 + 1] = (unsigned char)a;
        VioShowBuf((p - i) / 80, (p - 1) / 80);
    }
}

static long con_write(const u32 *a)
{
    u32 done;
    unsigned n, i, j;
    for (done = 0; done < a[2]; done += n) {
        n = a[2] - done > sizeof(buf) ? sizeof(buf) : (unsigned)(a[2] - done);
        if (f_in(buf, a[1] + done, n, 0))
            return done ? (long)done : NK_E_PTR;
        if (a[4] == NK_COLOR) {
            colour(buf, n, (unsigned)a[3] & 255);
            continue;
        }
        for (i = j = 0; i <= n; i++)    /* Seitenvorschub loescht das Bild   */
            if (i == n || buf[i] == 12) {
                if (i > j)
                    VioWrtTTY(buf + j, i - j);
                if (i < n)
                    VioCls();
                j = i + 1;
            }
    }
    return (long)done;
}

static long con_info(u32 to)
{
    static struct nk_coninfo c;
    unsigned p = curpos();
    c.cols = 80;
    c.rows = VioGetRows();
    c.row = p >> 8 & 0x7F;
    c.col = p & 255;
    c.flags = NKC_FRONT | (p & 0x8000 ? NKC_HIDDEN : 0) | (full ? NKC_FULL : 0);
    c.mods = KbdShift() & 0x6F;
    return f_out(to, &c, sizeof(c), 0) ? NK_E_PTR : 0;
}

static long con_set(u32 from, unsigned w)
{
    struct nk_coninfo c;
    if (f_in(&c, from, sizeof(c), 0))
        return NK_E_PTR;
    if (w & NKC_SET_FULL && c.flags & ~(u32)(NKC_FULL | NKC_HIDDEN))
        return NK_E_ARG;                /* Rohtasten, Maus: nicht hier       */
    if (w & NKC_SET_FULL && full != ((unsigned)c.flags & NKC_FULL)) {
        full = (unsigned)c.flags & NKC_FULL;
        VioSetMode(full);
    }
    if (w & NKC_SET_CURSOR) {
        if (c.flags & NKC_HIDDEN)
            VioSetCurPos(0xFF, 0);
        else if (c.row < VioGetRows() && c.col < 80)
            VioSetCurPos((unsigned)c.row, (unsigned)c.col);
    }
    if (w & NKC_SET_TITLE) {
        c.title[31] = 0;
        fapi_call(FAPI_SETTITLE, (unsigned)c.title, 0, 0);
    }
    return 0;
}

static long con_cells(const u32 *a, int wr)
{
    unsigned rows = VioGetRows() * 80, n, at;
    if (!vsel())
        return NK_E_NOMEM;
    if (a[3] >= rows || !a[2])
        return 0;
    at = (unsigned)a[3];
    n = a[2] > rows - at ? rows - at : (unsigned)a[2];
    if (!wr)
        return f_out(a[1], (void *)(at * 2), n * 2, vbuf) ? NK_E_PTR : n;
    if (f_in((void *)(at * 2), a[1], n * 2, vbuf))
        return NK_E_PTR;
    VioShowBuf(at / 80, (at + n - 1) / 80);
    return 0;
}

/* ---- Programme ----------------------------------------------------------- */
static int procdone(struct obj *o, int wait)
{
    struct fapi_cwait w;
    static struct fapi_proc p;
    unsigned r;
    if (o->done)
        return 1;
    if (o->state) {                     /* eigenes Kind mit FAPI_CWAIT       */
        w.pid = o->fh;
        r = fapi_call(FAPI_CWAIT, (unsigned)&w, wait ? 0 : CW_NOWAIT, 0);
        if (r == FAPI_ERR_AGAIN || r == FAPI_ERR_INTR)
            return 0;
        o->rc = r ? 0x1FF : (int)w.rcab;
    } else {
        if (!FAPI_FAILED(DosProc(PROC_INFO, o->fh - 1, &p)) && p.state)
            return 0;
        o->rc = 0;                      /* den Wert merkt sich niemand       */
    }
    o->done = 1;
    return 1;
}

static void quit(unsigned rc)
{
    unsigned i;
    for (i = 0; i < NOBJ; i++)          /* NKB_TIED: endet mit diesem        */
        if (ob[i].refs && ob[i].kind == O_PROC && ob[i].flags & NKB_TIED && !procdone(&ob[i], 0))
            DosProc(PROC_KILL, ob[i].fh - 1, 0);
#ifdef F32W
    dsp_end();
#endif
    DosExit(rc);
}

static long n_start(u32 at)
{
    static struct nk_start s;
    static char cmd[FAPI_PATHLEN + NK_ARGMAX + 4], env[FAPI_ENVSIZE];
    static char dir[26][2];             /* betretene Laufwerke               */
    unsigned n, k, i, r, m, alt = DosQCurDisk(), disk = alt, chg = 0;
    struct obj *o, *q;
    u32 e, end;
    long x;
    if (f_in(&s, at, sizeof(s), 0))
        return NK_E_PTR;
    if (s.args_len > NK_ARGMAX || s.env_len > NK_ENVMAX)
        return NK_E_ARG;
    x = getpath(s.name, s.name_len, p1);
    if (x)
        return x;
    if (s.args_len && f_in(raw, s.args, (unsigned)s.args_len, 0))
        return NK_E_PTR;
    cmd[0] = '"';
    scopy(cmd + 1, p1, FAPI_PATHLEN);
    scat(cmd, "\" ", sizeof(cmd));
    n = slen(cmd);
    utf_437(cmd + n, NK_ARGMAX, raw, (unsigned)s.args_len);
    if (slen(cmd + n) >= FAPI_ARGLEN)
        return NK_E_ARG;                /* Grenze der 6.x                    */
    for (i = 0; i < 26; i++)
        dir[i][0] = 0;
    /* Umgebung: "=C:=C:\DIR" sind Verzeichnisse, "=:=C" das Laufwerk */
    k = 0;
    for (e = s.env, end = s.env + s.env_len; e < end; e += n + 1) {
        m = end - e > sizeof(raw) - 1 ? sizeof(raw) - 1 : (unsigned)(end - e);
        if (f_in(raw, e, m, 0))
            return NK_E_PTR;
        raw[m] = 0;
        n = slen((char *)raw);
        if (raw[0] == '=') {
            if (raw[1] == ':' && raw[2] == '=')
                disk = up(raw[3]) - 'A';
            else if (up(raw[1]) >= 'A' && up(raw[1]) <= 'Z' && raw[2] == ':' && raw[3] == '=') {
                utf_437(p2, sizeof(p2), raw + 4, n - 4);
                DosChDir(p2);
                dir[up(raw[1]) - 'A'][0] = 1;
            }
            continue;
        }
        if (!n)
            continue;
        utf_437(env + k, sizeof(env) - 1 - k, raw, n);
        k += slen(env + k) + 1;
        if (k >= sizeof(env) - 1) {
            x = NK_E_NOMEM;
            goto weg;
        }
    }
    if (!k)
        env[k++] = 0;
    env[k] = 0;
    DosSelectDisk(disk);
    m = s.flags & NKB_NOCONSOLE ? EXEC_DETACH : s.flags & NKB_CONSOLE ? EXEC_ASYNC : EXEC_BG;
    for (i = 0; i < 3; i++) {           /* Standard-Handles des Kindes       */
        q = s.std[i] == -1 ? 0 : obj((u32)s.std[i]);
        r = !q || q->kind == O_CON ? NOH : q->fh;
        if (q && q->kind == O_NULL && q->fh == NOH)
            r = DosOpenRW("NUL");
        if (r == i || (r == NOH && DosQHandType(i) == HT_CONSOLE))
            continue;
        for (n = 0; n < NOBJ; n++)      /* wer den Platz noch braucht, zieht um */
            if (ob[n].refs && ob[n].fh == i && ob[n].kind != O_PROC) {
                k = DosDup(i);
                ob[n].fh = FAPI_FAILED(k) ? NOH : k;
            }
        if (q && q->kind == O_FILE)
            q->state = 1;
        DosDup2(r, i);
        chg |= 1 << i;
        if (r != NOH && q->fh == NOH)
            DosClose(r);
    }
    o = onew(O_PROC);
    if (!o) {
        x = NK_E_NOMEM;
        goto std;
    }
    r = DosExecPgmEnv(cmd, m | EXEC_PID, env);
    if (r & EXEC_PIDRET && !FAPI_FAILED(r)) {
        o->fh = r & 0xFF;
        o->state = m != EXEC_ASYNC;
        o->flags = (u8)s.flags;
        x = give(o);
    } else {
        o->refs = 0;
        x = r == EXEC_ERR_NOTFOUND ? NK_E_NOTFOUND : r == EXEC_ERR_FORMAT || r == EXEC_ERR_DLL ||
            r == EXEC_ERR_BOX ? NK_E_FORMAT : r == EXEC_ERR_ENV ? NK_E_ARG : NK_E_NOMEM;
    }
std:
    for (i = 0; i < 3; i++)             /* und wieder die eigenen            */
        if (chg & 1 << i) {
            q = obj(i);
            DosDup2(q && q->fh != NOH && q->fh > STDERR ? q->fh : NOH, i);
        }
weg:
    for (i = 0; i < 26; i++)            /* nichts bleibt durch uns belegt    */
        if (dir[i][0]) {
            p2[0] = (char)('A' + i);
            scopy(p2 + 1, ":\\", 3);
            DosChDir(p2);
        }
    DosSelectDisk(alt);
    return x;
}

static long n_procnext(u32 id, u32 to)
{
    static struct nk_procstat s;
    static struct fapi_proc3 p;
    unsigned i, k;
    for (i = (unsigned)id; ; i++) {
        if (FAPI_FAILED(DosProc(PROC_INFO3, i, &p)))
            return NK_E_NOTFOUND;
        if (p.p2.p.state && p.p2.p.kind != 3)
            break;
    }
    for (k = 0; k < sizeof(s); k++)
        ((char *)&s)[k] = 0;
    s.id = i + 1;
    s.parent = p.p2.p.parent == 0xFF ? 0 : p.p2.p.parent + 1;
    s.threads = 1;
    s.code_pages = p.code_kb + 3 >> 2;
    s.data_pages = p.data_kb + 3 >> 2;
    s.alloc_pages = p.alloc_kb + 3 >> 2;
    s.file = p.shared ? 0 : i + 1;
    s.volume = i + 1;
    s.session = p.p2.p.session + 1;
    s.flags = (p.p2.p.flags & PROC_SELF ? NKQ_SELF : 0) | (p.p2.p.flags & PROC_PROT ? NKQ_FIXED : 0) |
              (p.p2.p.state == 1 ? NKQ_READY : 0);
    us(p.p2.cpu, &s.cpu_lo);
    us(p.p2.age, &s.age_lo);
    scopy(s.name, p.p2.p.name, sizeof(s.name));
    utf_from(p.p2.p.args, s.args, sizeof(s.args));
    return f_out(to, &s, sizeof(s), 0) ? NK_E_PTR : 0;
}

/* ---- Warten -------------------------------------------------------------- */
static int ready(struct obj *o)
{
    switch (o->kind) {
    case O_CON:   return kahead || KbdPeek();
    case O_BREAK: return brk;
    case O_PROC:  return procdone(o, 0);
    case O_SYNC:  return o->rc > 0;
    case O_THR:   return o->done;
    case O_PIPE:  return 1;             /* fragen kann man die Pipe nicht    */
#ifdef F32W
    case O_DSP:   return o->state || dsp_ready(o->fh);
#endif
    }
    return -1;
}
static void taken(struct obj *o)
{
    if (o->kind == O_BREAK)
        brk = 0;
    else if (o->kind == O_SYNC && o->flags != NKO_EVENT)
        o->rc = o->flags == NKO_EVENT_AUTO ? 0 : o->rc - 1;
}

/* ---- Threads -------------------------------------------------------------
   Gewechselt wird nur bei Aufrufen: dann stehen alle Register in f_rg. Wer
   warten muss, macht den Aufruf spaeter noch einmal (AGAIN), so lange laufen
   die anderen. Einer, der nur rechnet, haelt sie also auf. */
#define NTHR     8
#define AGAIN    0x7FFFFFFEL
static struct thr {
    u8  used, wait;                     /* wait: der Aufruf ist wiederholt   */
    struct obj *o;
    unsigned t0;                        /* NK_WAIT: seit, noch so lange      */
    u32 left;
    struct fapi_xcpt_info rg;
} thr[NTHR];
static unsigned cur, nthr = 1, idle, turn;

static void regs(struct fapi_xcpt_info *d, const struct fapi_xcpt_info *s)
{
    unsigned i;
    for (i = 0; i < sizeof(*d) / 2; i++)
        ((unsigned *)d)[i] = ((const unsigned *)s)[i];
}
static void t_next(void)                /* weiter mit dem naechsten          */
{
    if (!cur || thr[cur].used)
        regs(&thr[cur].rg, &f_rg);
    do
        cur = (cur + 1) % NTHR;
    while (cur && !thr[cur].used);
    regs(&f_rg, &thr[cur].rg);
    turn = 0;
}
static long t_start(const u32 *a)
{
    unsigned i;
    struct obj *o;
    struct thr *t;
    u32 fr[4];
    long h;
    if (a[0] < 0x400000UL || a[0] >= WEND || !a[3])
        return NK_E_ARG;
    for (i = 1; i < NTHR && thr[i].used; i++)
        ;
    o = i < NTHR ? onew(O_THR) : 0;
    if (!o)
        return NK_E_NOMEM;
    fr[0] = fr[2] = fr[3] = 0;
    fr[1] = a[2];
    t = &thr[i];
    regs(&t->rg, &f_rg);
    t->rg.eip = a[0];
    t->rg.esp = (a[1] & ~3UL) - sizeof(fr);
    t->rg.eflags = 0x202;
    if (f_out(t->rg.esp, fr, sizeof(fr), 0)) {
        oput(o);
        return NK_E_PTR;
    }
    h = give(o);
    if (h < 0)
        return h;
    o->refs++;                          /* bis er endet                      */
    t->o = o;
    t->used = 1;
    t->wait = 0;
    nthr++;
    return h;
}
static void t_exit(void)
{
    if (!cur)                           /* der erste geht: alle (7.x: der letzte) */
        quit(0);
    thr[cur].o->done = 1;
    oput(thr[cur].o);
    thr[cur].used = 0;
    nthr--;
    idle = 0;
}

static long n_wait(const u32 *a)
{
    static long h[64];
    unsigned n = (unsigned)a[1], i, k, con = 0, proc = 0, other = 0, step = 10, t0, t;
#ifdef F32W
    unsigned dsp = 0;
#endif
    struct obj *o, *pr = 0;
    u32 left = a[3];
    int r;
    if (a[1] > 64 || a[2] > 1)
        return NK_E_ARG;
    if (n && f_in(h, a[0], n * 4, 0))
        return NK_E_PTR;
    for (i = 0; i < n; i++) {
        if (!(o = obj((u32)h[i])))
            return NK_E_HANDLE;
        if (o->kind == O_CON)
            con++;
        else if (o->kind == O_PROC) {
            proc++;
            pr = o;
#ifdef F32W
        } else if (o->kind == O_DSP) {
            dsp++;
            other++;
#endif
        } else if (o->kind != O_BREAK)
            other++;
    }
    t0 = DosQTicks();
    for (;;) {
        for (i = k = 0; i < n; i++) {
            r = ready(obj((u32)h[i]));
            if (r < 0)
                return NK_E_HANDLE;
            if (r && !a[2]) {
                taken(obj((u32)h[i]));
                return i;
            }
            k += r;
        }
        if (n && k == n) {
            for (i = 0; i < n; i++)
                taken(obj((u32)h[i]));
            return 0;
        }
        if (nthr > 1) {
            struct thr *th = &thr[cur];
            t = DosQTicks();
            if (!th->wait) {
                th->wait = 1;
                th->t0 = t;
                th->left = left;
            } else if (left != NK_FOREVER) {
                th->left = th->left > (u32)(t - th->t0) * 10 ? th->left - (u32)(t - th->t0) * 10 : 0;
                th->t0 = t;
            }
            if (th->left)
                return AGAIN;
            left = 0;
        }
        if (!left)
            return n ? NK_E_TIMEOUT : 0;
        if (left == NK_FOREVER && !a[2] && !other && proc == 1 && !con && pr->state) {
            procdone(pr, 1);            /* schlaeft bis zum Ende oder Strg+C */
            continue;
        }
        if (left == NK_FOREVER && !a[2] && !other && !proc && con) {
            kahead = KbdCharIn();       /* 0 = Strg+C                        */
            if (kahead == FAPI_ERR_NOCON)
                return NK_E_INTR;
            continue;
        }
        if (!n && left > 0xE000UL)
            step = 0xE000;
        else if (!n)
            step = (unsigned)left;
#ifdef F32W
        /* nur Fenster: schlafen, bis die Oberflaeche etwas schickt */
        if (dsp)
            dsp_wait(n == dsp ? left : left < step ? left : (u32)step);
        else
#endif
        DosSleep(left < step ? (unsigned)left : step);
        if (step < 50)
            step += 10;
        if (left != NK_FOREVER) {
            t = DosQTicks();
            left = left > (u32)(t - t0) * 10 ? left - (u32)(t - t0) * 10 : 0;
            t0 = t;
        }
    }
}

/* ---- Sonstiges ----------------------------------------------------------- */
static long n_create(u32 what, u32 v)
{
    struct obj *o;
    if (what <= NKO_MUTEX) {
        o = onew(O_SYNC);
        if (o) {
            o->flags = (u8)what;
            o->rc = what == NKO_MUTEX ? 1 : (int)v;
        }
        return give(o);
    }
    if (what == NKO_NULL)
        return give(onew(O_NULL));
    if (what == NKO_CONSOLE && v)       /* neue Sitzung: legt erst EXEC an   */
        return v <= 2 ? give(onew(O_CON)) : NK_E_NOTFOUND;
    if (what == NKO_CONSOLE)
        return hascon() ? give(onew(O_CON)) : NK_E_NOTFOUND;
    if (what == NKO_BREAK) {
        if (!hascon())
            return NK_E_NOTFOUND;
        o = onew(O_BREAK);
        if (o && !nbrk++) {
            brk = 0;
            DosSetSigHandler(onbrk, SIG_BREAK);
        }
        return give(o);
    }
    return NK_E_NOTFOUND;               /* Ton, Bildschirm, Anschluesse      */
}

static long n_sysinfo(u32 to)
{
    static struct nk_sysinfo s;
    static struct fapi_meminfo m;
    struct fapi_cacheinfo c;
    unsigned short dt[2];
    if (FAPI_FAILED(DosMemInfo(&m)))
        return NK_E_IO;
    s.free_pages = m.free_kb32 >> 2;
    s.total_pages = m.total_kb32 >> 2;
    s.kernel_pages = m.kernel_kb + m.drv_kb >> 2;
    s.stack_pages = m.task_kb >> 2;
    if (!DosCacheInfo(&c)) {
        s.cache_pages = c.kb >> 2;
        s.cache_hits = c.hits;
        s.cache_misses = c.misses;
        s.dirty_pages = c.dirty >> 3;
    }
    s.object_pages = m.ktab_kb >> 2;
    s.table_pages = m.pgt_kb >> 2;
    s.low_kb = m.conv_kb;
    DosGetDateTime(dt);
    s.time = zeit(dt[0], dt[1]);
    return f_out(to, &s, sizeof(s), 0) ? NK_E_PTR : 0;
}

static long n_dup(u32 h, u32 to)
{
    struct obj *o = obj(h);
    if (!o)
        return NK_E_HANDLE;
    if (to == NK_POS) {
        o->refs++;
        return give(o);
    }
    if (to >= 3)
        return NK_E_ARG;
    o->refs++;
    if (hnd[(unsigned)to])
        oput(&ob[hnd[(unsigned)to] - 1]);
    hnd[(unsigned)to] = (u8)(o - ob + 1);
    return (long)to;
}

#ifdef F32W
static long n_connect(const u32 *a)
{
    static char n[8];
    struct obj *o;
    long q[2];
    int c, i;
    if (a[1] != 7)
        return NK_E_NOTFOUND;
    if (f_in(n, a[0], 7, 0))
        return NK_E_PTR;
    n[7] = 0;
    if (!same(n, "DISPLAY"))
        return NK_E_NOTFOUND;
    c = dsp_connect();
    if (c < 0)
        return NK_E_BUSY;
    for (i = 0; i < 2; i++) {
        o = onew(O_DSP);
        if (o) {
            o->fh = c;
            o->state = (u8)i;
            dspn[c]++;
        }
        q[i] = give(o);
    }
    if (q[0] >= 0 && q[1] >= 0)
        return f_out(a[2], q, 8, 0) ? NK_E_PTR : 0;
    if (q[0] >= 0) {
        oput(obj((u32)q[0]));
        hnd[(unsigned)q[0]] = 0;
    }
    return NK_E_NOMEM;
}
#endif

static long nk(unsigned nr, const u32 *a)
{
    struct obj *o = obj(a[0]);
    unsigned hh[2], r;
    unsigned short dt[2];
    long q[2];
    if (nr < 64 && !(filter[nr >> 5] >> (nr & 31) & 1))
        return NK_E_DENIED;
    switch (nr) {
    case NK_EXIT:
        quit((unsigned)a[0] & 255);
    case NK_WRITE:
        if (!o)
            return NK_E_HANDLE;
        if (a[2] > 0x7FFFFFFFUL)
            return NK_E_ARG;
        if (o->kind == O_CON)
            return con_write(a);
        if (o->kind == O_FILE)
            return fio(o, a, 1);
        if (o->kind == O_NULL && o->fh == NOH)
            return (long)a[2];
#ifdef F32W
        if (o->kind == O_DSP)
            return o->state ? dsp_write(o->fh, a[1], a[2]) : NK_E_HANDLE;
#endif
        return o->kind == O_PIPE || o->kind == O_NULL ? io(o, a[1], a[2], 1) : NK_E_HANDLE;
    case NK_READ:
        if (!o)
            return NK_E_HANDLE;
        if (a[2] > 0x7FFFFFFFUL)
            return NK_E_ARG;
        if (o->kind == O_CON)
            return con_read(a[1], a[2]);
        if (o->kind == O_FILE)
            return fio(o, a, 0);
        if (o->kind == O_NULL && o->fh == NOH)
            return 0;
#ifdef F32W
        if (o->kind == O_DSP)
            return o->state ? NK_E_HANDLE : dsp_read(o->fh, a[1], a[2]);
#endif
        return o->kind == O_PIPE || o->kind == O_NULL ? io(o, a[1], a[2], 0) : NK_E_HANDLE;
    case NK_CLOSE:
        if (!o)
            return NK_E_HANDLE;
        hnd[(unsigned)a[0]] = 0;
        r = 0;
        if (o->kind == O_FILE && o->refs == 1 && o->fh != NOH && o->fh > STDERR) {
            r = DosClose(o->fh);        /* meldet Schreibfehler              */
            o->fh = NOH;
        }
        oput(o);
        return err(r, NK_E_IO);
    case NK_CREATE:      return n_create(a[0], a[1]);
    case NK_SIGNAL:
        if (!o || o->kind != O_SYNC)
            return NK_E_HANDLE;
        o->rc = o->flags == NKO_SEM ? o->rc + (int)a[1] : 1;
        return 0;
    case NK_RESET:
        if (!o || o->kind != O_SYNC || o->flags > NKO_EVENT_AUTO)
            return NK_E_HANDLE;
        o->rc = 0;
        return 0;
    case NK_WAIT:        return n_wait(a);
    case NK_PROC_START:  return n_start(a[0]);
    case NK_PROC_KILL:
        if (!o || o->kind != O_PROC)
            return NK_E_HANDLE;
        if (procdone(o, 0))
            return 0;
        return err(DosProc(PROC_KILL, o->fh - 1, 0), NK_E_NOTFOUND);
    case NK_PROC_INFO: {
        struct nk_procinfo i;
        if (!o || o->kind != O_PROC)
            return NK_E_HANDLE;
        i.fault = i.fault_addr = i.fault_ip = 0;
        i.state = !procdone(o, 0) ? NKS_RUN : o->rc & 0x100 ? NKS_KILLED : NKS_EXIT;
        i.rc = o->done ? o->rc & 255 : 0;
        return f_out(a[1], &i, sizeof(i), 0) ? NK_E_PTR : 0;
    }
    case NK_THREAD_START: return t_start(a);
    case NK_YIELD:
        DosYield();
        turn = 99;
        return 0;
    case NK_MEM_ALLOC:   return m_alloc(a[0], a[1], (unsigned)a[2]);
    case NK_MEM_FREE:    return m_free(a[0], a[1]);
    case NK_MEM_PROTECT: return m_prot(a[0], a[1], (unsigned)a[2]);
    case NK_CLOCK: {
        static struct fapi_proc2 p;
        u32 t[2];
        DosProc(PROC_INFO2, 0, &p);     /* der Takt steht bei jedem Platz    */
        us(p.now, t);
        return f_out(a[0], t, 8, 0) ? NK_E_PTR : 0;
    }
    case NK_FILTER:
        filter[0] &= a[0];
        filter[1] &= a[1];
        return 0;
    case NK_SYSINFO:     return n_sysinfo(a[0]);
    case NK_OPEN:        return n_open(a[0], a[1], (unsigned)a[2]);
    case NK_READDIR:     return o ? n_readdir(o, a[1]) : NK_E_HANDLE;
    case NK_FILEINFO:    return o ? n_fileinfo(o, a[1]) : NK_E_HANDLE;
    case NK_VOLINFO:     return n_volinfo((unsigned)a[0] & 255, a[1]);
    case NK_REMOVE:      return n_remove(a[0], a[1]);
    case NK_RENAME:      return n_rename(a);
    case NK_SETINFO:     return o ? n_setinfo(o, a[1], (unsigned)a[2]) : NK_E_HANDLE;
    case NK_SYNC:
        if (a[0] != NK_POS && (!o || o->kind != O_FILE))
            return NK_E_HANDLE;
        return err(DosBufReset(a[0] == NK_POS ? BUFR_ALL : o->fh), NK_E_IO);
    case NK_PIPE:
        if (FAPI_FAILED(DosPipe(hh)))
            return NK_E_NOMEM;
        for (r = 0; r < 2; r++) {
            o = onew(O_PIPE);
            if (o)
                o->fh = hh[r];
            else
                DosClose(hh[r]);
            q[r] = give(o);
        }
        return f_out(a[0], q, 8, 0) ? NK_E_PTR : q[0] < 0 || q[1] < 0 ? NK_E_NOMEM : 0;
    case NK_DUP:         return n_dup(a[0], a[1]);
    case NK_SETTIME:
        fatzeit(a[0], dt);
        return err(DosSetDateTime(dt), NK_E_ARG);
    case NK_SHUTDOWN:    DosShutdown((unsigned)a[0]); return 0;
    case NK_PROC_NEXT:   return n_procnext(a[0], a[1]);
    case NK_PROC_OPEN: {
        static struct fapi_proc p;
        if (!a[0] || a[0] > 255 || FAPI_FAILED(DosProc(PROC_INFO, (unsigned)a[0] - 1, &p)) || !p.state)
            return NK_E_NOTFOUND;
        o = onew(O_PROC);
        if (o)
            o->fh = (unsigned)a[0];
        return give(o);
    }
    case NK_VOLSET: {
        static struct nk_volinfo v;
        struct fapi_label l;
        char t[12];
        r = ((unsigned)a[0] | 0x20) - 'a';
        if (f_in(&v, a[1], sizeof(v), 0))
            return NK_E_PTR;
        v.label[35] = 0;
        utf_437(t, sizeof(t), v.label, slen(v.label));
        return r > 25 ? NK_E_NOTFOUND : err(DosLabel(r, &l, t), NK_E_DENIED);
    }
    case NK_DISKINFO: {
        static struct nk_diskinfo d;
        struct fapi_diskinfo i;
        if (a[0] > 255 || FAPI_FAILED(fapi_call(FAPI_DISKINFO, (unsigned)a[0], (unsigned)&i, 0)))
            return NK_E_NOTFOUND;
        d.sectors_lo = i.sectors;
        scopy(d.name, i.driver, sizeof(d.name));
        d.volumes = i.nvol;
        d.heads = i.heads;
        d.spt = i.spt;
        d.sector = i.bsize;
        return f_out(a[1], &d, sizeof(d), 0) ? NK_E_PTR : 0;
    }
#ifdef F32W
    case NK_CONNECT:     return n_connect(a);
#else
    case NK_CONNECT:     return NK_E_NOTFOUND;  /* Dienste der 7.x gibt es nicht */
#endif
    case NK_KEYRATE:     return KbdRate(a[0] > 0x7F ? 0xFFFF : (unsigned)a[0]);
    case NK_CON_INFO:
    case NK_CON_SET:
    case NK_CON_DRAW:
    case NK_CON_READ:
        if (!o || o->kind != O_CON)
            return NK_E_HANDLE;
        return nr == NK_CON_INFO ? con_info(a[1]) : nr == NK_CON_SET ? con_set(a[1], (unsigned)a[2]) :
               con_cells(a, nr == NK_CON_DRAW);
    }
    return NK_E_NOCALL;
}

/* ---- Ausnahmen des Programms --------------------------------------------- */
static char msg[80];                    /* Meldung samt Zahlen               */
static void hex(u32 v)
{
    char t[9];
    unsigned i;
    for (i = 8; i--; v >>= 4)
        t[i] = "0123456789ABCDEF"[(unsigned)v & 15];
    t[8] = 0;
    scat(msg, t, sizeof(msg));
}
static void say(const char *s)
{
#ifdef F32W
    if (gui) {
        dsp_say(s);
        return;
    }
#endif
    puts(s);
    puts("\r\n");
}

/* BSWAP gibt es erst ab dem 486; sonst enthalten die Programme nichts Neueres */
static int bswap(void)
{
    static u32 * const r[8] = { &f_rg.eax, &f_rg.ecx, &f_rg.edx, &f_rg.ebx,
                                &f_rg.esp, &f_rg.ebp, &f_rg.esi, &f_rg.edi };
    unsigned char op[2], *p, t;
    if (f_in(op, f_rg.eip, 2, 0) || op[0] != 0x0F || (op[1] & 0xF8) != 0xC8)
        return 0;
    p = (unsigned char *)r[op[1] & 7];
    t = p[0]; p[0] = p[3]; p[3] = t;
    t = p[1]; p[1] = p[2]; p[2] = t;
    f_rg.eip += 2;
    return 1;
}

void f32_main(void)                     /* aus f32thk.asm, Register in f_rg  */
{
    u32 a[5];
    long r;
    unsigned i;
    f_rg.cr2 -= wbase;
    if (cur || !grow(f_rg.esp - 64)) {
        if ((f_rg.vec == 13 || f_rg.vec == 11) && f_rg.err == NK_INT * 8 + 2) {
            a[0] = f_rg.ebx;
            a[1] = f_rg.ecx;
            a[2] = f_rg.edx;
            a[3] = f_rg.esi;
            a[4] = f_rg.edi;
            if (f_rg.eax == NK_THREAD_EXIT) {
                t_exit();
                t_next();
                return;
            }
            r = f_rg.eax > 0xFFFF ? NK_E_NOCALL : nk((unsigned)f_rg.eax, a);
            if (r == AGAIN) {
                if (++idle >= nthr) {   /* alle warten                       */
                    idle = 0;
#ifdef F32W
                    dsp_wait(50);
#else
                    DosSleep(20);
#endif
                }
                t_next();
                return;
            }
            f_rg.eip += 2;
            f_rg.eax = (u32)r;
            thr[cur].wait = 0;
            idle = 0;
            if (nthr > 1 && ++turn > 4)
                t_next();
            return;
        }
        if (f_rg.vec == 14 && f_rg.cr2 < stk && f_rg.cr2 >= STKLOW &&
            f_rg.cr2 + 64 >= f_rg.esp && !grow(f_rg.cr2))
            return;
        if (f_rg.vec == 14 && f_rg.cr2 >= stk && f_rg.cr2 < WEND && f_rg.esp - 64 <= f_rg.cr2)
            return;                     /* grow oben hat sie gerade belegt   */
        if (f_rg.vec == 6 && bswap())
            return;
    }
    scopy(msg, "Programm abgebrochen: Ausnahme ", sizeof(msg));
    i = slen(msg);
    if (f_rg.vec > 9)
        msg[i++] = (char)('0' + f_rg.vec / 10);
    msg[i++] = (char)('0' + f_rg.vec % 10);
    msg[i] = 0;
    scat(msg, " bei ", sizeof(msg));
    hex(f_rg.eip);
    if (f_rg.vec == 14) {
        scat(msg, ", Adresse ", sizeof(msg));
        hex(f_rg.cr2);
    }
    say(msg);
    quit(255);
}

/* ---- Laden --------------------------------------------------------------- */
#pragma pack(push, 1)
static struct { u8 id[16]; u16 type, mach; u32 ver, entry, phoff, shoff, flags;
                u16 ehsize, phsize, phnum, shsize, shnum, shstr; } eh;
static struct { u32 type, off, va, pa, fsz, msz, flags, align; } ph[16];
#ifndef F32W
static struct { u32 name, type, flags, addr, off, size, link, info, align, ent; } sh;
#endif
#pragma pack(pop)

static int rd(unsigned h, u32 at, void *d, unsigned n)
{
    return !FAPI_FAILED(DosSeek(h, &at)) && DosRead(h, d, n) == n;
}

/* n Byte der Datei ab off nach va */
static int part(unsigned h, u32 off, u32 va, u32 n)
{
    unsigned s, k;
    if (FAPI_FAILED(DosSeek(h, &off)))
        return 0;
    for (; n; va += k, n -= k) {
        k = n > 0x7000 ? 0x7000 : (unsigned)n;
        s = wmem(va, k, W32M_SEG);
        if (FAPI_FAILED(s) || fapi_far(FAPI_READ, s, h, 0, k) != k)
            return 0;
        DosFreeSeg(s);
    }
    return 1;
}

static void raus(const char *was)
{
    say(was);
    DosExit(255);
}

#ifndef F32W
/* Fensterprogramm? Abschnitt .atdos: "ATS1", dann 1 (kernel7/mksym.py) */
static int fenster(unsigned h)
{
    static u32 k[2], str;
    static char n[8];
    unsigned i;
    if (eh.shsize != sizeof(sh) || eh.shstr >= eh.shnum ||
        !rd(h, eh.shoff + (u32)eh.shstr * sizeof(sh), &sh, sizeof(sh)))
        return 0;
    str = sh.off;
    for (i = 1; i < eh.shnum; i++)
        if (rd(h, eh.shoff + (u32)i * sizeof(sh), &sh, sizeof(sh)) &&
            rd(h, str + sh.name, n, 7) && same(n, ".atdos") && rd(h, sh.off, k, 8))
            return k[0] == 0x31535441UL && k[1] == 1;
    return 0;
}
#else
/* Verbindung unter dem Namen des Programms (in p1) */
static void verbinden(void)
{
    char n[10], *b = p1, *p;
    unsigned i;
    for (p = p1; *p; p++)
        if (*p == '\\')
            b = p + 1;
    for (i = 0; i < 8 && b[i] && b[i] != '.'; i++)
        n[i] = b[i];
    n[i] = 0;
    gui = dsp_init(n);
    if (!gui)
        raus("Dieses Programm braucht die Oberfl\x84" "che.");
}
#endif

static void load(void)
{
    unsigned h, i, s;
    u32 end = 0x400000UL, z;
    fapi_call(FAPI_MODULE, MODULE_NAME, 0, (unsigned)p1);
#ifdef F32W
    verbinden();
#endif
    h = DosOpen(p1);
    if (FAPI_FAILED(h) || DosRead(h, &eh, sizeof(eh)) != sizeof(eh))
        raus("Lesefehler.");
    if (eh.id[0] != 0x7F)               /* FAPI32S selbst aufgerufen         */
        raus("FAPI32S startet Programme der 7.x von selbst.");
    if (!eh.phnum ||
        eh.phnum > 16 || eh.phsize != sizeof(ph[0]) || !rd(h, eh.phoff, ph, eh.phnum * sizeof(ph[0])))
        raus("Kein FAPI32-Programm.");
    for (i = 0; i < eh.phnum; i++) {
        if (ph[i].type == 2 || ph[i].type == 3)
            ph[i].msz = WEND, ph[i].type = 1;   /* dynamisch gelinkt: fremd  */
        if (ph[i].type != 1 || !ph[i].msz)
            continue;
        if (ph[i].fsz > ph[i].msz || ph[i].msz > MTOP || ph[i].va < 0x400000UL ||
            ph[i].va > MTOP - ph[i].msz)
            raus("Kein FAPI32-Programm.");
        z = PG(ph[i].va + ph[i].msz);
        if (z > end)
            end = z;
    }
#ifndef F32W
    if (fenster(h))
        raus("Dieses Programm braucht FAPI32W.EXE.");
#endif
    s = fapi_call(FAPI_SEGCTL, SEG_W32WIN, SLOTS, 0);
    if (FAPI_FAILED(s))
        raus("Zu wenig Speicher.");
    f_csel = s;
    f_dsel = s + 8;
    for (i = 0; i < eh.phnum; i++) {
        if (ph[i].type != 1 || !ph[i].msz)
            continue;
        if (wmem(ph[i].va, ph[i].msz, W32M_COMMIT))
            raus("Zu wenig Speicher.");
        if (!part(h, ph[i].off, ph[i].va, ph[i].fsz))
            raus("Lesefehler.");
        if (!(ph[i].flags & 2))
            wmem(ph[i].va, ph[i].msz, W32M_RO);
    }
    DosClose(h);
    mbase = end + 0xFFFFUL & 0xFFFF0000UL;
    stk = WEND - 0x10000UL;             /* der letzte Platz ist schon belegt */
    f_arm();
    f_in(raw, 0, 1, 0);                 /* geht schief und nennt so den Anfang */
    wbase = f_xi.cr2;
}

/* Argumente und Umgebung auf den Stapel, Register fuer _start */
static void params(void)
{
    static char u[NK_ENVMAX], t[FAPI_ENVSIZE];
    unsigned i, k = 0, n;
    u32 fr[4], sp;
    char *p;
#define ZU(s) { if (k + 3 * slen(s) + 1 > sizeof(u)) break; utf_from(s, u + k, sizeof(u) - k); k += slen(u + k) + 1; }
    for (i = 0; !FAPI_FAILED(n = DosEnvEntry(i, t, sizeof(t))); i++)
        ZU(t);
    for (i = 0; i < 26; i++) {
        t[0] = '='; t[1] = (char)('A' + i); t[2] = ':'; t[3] = '=';
        if (FAPI_FAILED(DosQCurDirD(i, t + 4)) || !t[4 + 3])
            continue;
        ZU(t);
        t[7] = 0;
        DosChDir(t + 4);                /* sonst bliebe es durch uns belegt  */
    }
    t[0] = '='; t[1] = ':'; t[2] = '='; t[3] = (char)('A' + DosQCurDisk()); t[4] = 0;
    do ZU(t) while (0);
    DosGetArgs(t);
    for (p = t; *p == ' '; p++)
        ;
    utf_from(p, (char *)raw, sizeof(raw));
    n = slen((char *)raw) + 1;
    sp = WEND - (n + k + 3 & ~3);
    f_out(sp, raw, n, 0);
    f_out(sp + n, u, k, 0);
    fr[0] = 0;
    fr[1] = sp;
    fr[2] = sp + n;
    fr[3] = k;
    f_out(sp - 16, fr, 16, 0);
    f_rg.esp = sp - 16;
    f_rg.eip = eh.entry;
    f_rg.eflags = 0x202;
    f_rg.cs = f_csel;
    f_rg.ds = f_rg.es = f_dsel;
}

void main(void)
{
    unsigned i, t;
    load();
    for (i = 0; i < 3; i++) {
        struct obj *o;
        t = DosQHandType(i);
        if (FAPI_FAILED(t))
            continue;
        o = onew(t == HT_CONSOLE ? O_CON : t == HT_FILE ? O_FILE : t == HT_PIPE ? O_PIPE : O_NULL);
        hnd[i] = (u8)(o - ob + 1);
        if (t == HT_CONSOLE)
            continue;
        o->fh = i;
        o->flags = i ? NKF_WRITE : 0;
        o->state = t == HT_FILE;
    }
    params();
    f_run();
}
