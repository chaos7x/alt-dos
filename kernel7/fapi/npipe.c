/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Named Pipes und Anschluesse
 *
 * Eine Named Pipe ist ein Dienst des Kernels (NK_PORT) unter ihrem Namen; mit
 * dem Kunden kommen zwei Pipes. Fuer das Programm bleibt es ein Handle: beim
 * Diener das des Dienstes, beim Kunden das zum Lesen. Nachrichten (NP_MSG),
 * TRANSACT, PEEK und WAIT fehlen noch.
 *
 * COMn: die Einstellungen (DosComCtl) gelten je Anschluss, auch bevor er offen
 * ist; der Kernel merkt sie sich. */
#include "lib.h"
#define WEAK_HERE
#include "handle.h"

#define NNP     8
#define NCOM    4

static struct np {
    unsigned h;                         /* 0 = frei */
    int32_t r, w;                       /* -1 = niemand verbunden */
    uint8_t server, nowait, most;
    uint8_t len;
    char name[NK_PORTNAME];
} np[NNP];
static struct { unsigned h; uint8_t retry; } com[NCOM + 1];     /* zuletzt: Drucker */

static struct np *np_of(unsigned h)
{
    unsigned i;
    for (i = 0; i < NNP; i++)
        if (h && np[i].h == h)
            return &np[i];
    return 0;
}

/* Handle abwarten; 0, FAPI_ERR_INTR nach Strg+C, FAPI_ERR(640) nach der Frist */
static unsigned ready(int32_t h, uint32_t ms)
{
    int32_t w[2], r;
    w[0] = h;
    w[1] = lib_brk;
    r = nk4(NK_WAIT, w, lib_brk < 0 ? 1 : 2, NKW_ANY, ms);
    if (r == 1) {
        lib_brk_call();
        return FAPI_ERR_INTR;
    }
    return r < 0 ? lib_err(r) : 0;
}

/* --- Named Pipes --- */

/* "\\PIPE\\NAME" -> Laenge, 0 = keine */
static unsigned pipe_name(char *d, const char *s)
{
    static const char vorn[] = "\\PIPE\\";
    unsigned i;
    for (i = 0; vorn[i]; i++)
        if ((s[i] == '/' ? '\\' : lib_up(s[i])) != vorn[i])
            return 0;
    for (i = 0; s[i]; i++) {
        if (i == NK_PORTNAME - 1)
            return 0;
        d[i] = s[i] == '/' ? '\\' : lib_up(s[i]);
    }
    return i > 6 ? i : 0;
}

static struct np *np_free(void)
{
    unsigned i;
    for (i = 0; i < NNP && np[i].h; i++)
        ;
    if (i == NNP)
        return 0;
    memset(&np[i], 0, sizeof np[i]);
    np[i].r = np[i].w = -1;
    return &np[i];
}

unsigned DosMakeNmPipe(const char *name, unsigned flags)
{
    struct np *p = np_free();
    unsigned i, n = 0;
    int32_t h;

    if (!p)
        return FAPI_ERR(4);             /* TOO_MANY_OPEN_FILES */
    if (flags & (NP_MSG | NP_INBOUND | NP_OUTBOUND))
        return FAPI_ERR_NOSUPPORT;
    p->len = (uint8_t)pipe_name(p->name, name);
    if (!p->len)
        return FAPI_ERR_ARG;
    /* weitere Instanzen im selben Programm teilen sich den Dienst */
    for (i = 0, h = -1; i < NNP; i++)
        if (np[i].h && np[i].server && np[i].len == p->len &&
            !memcmp(np[i].name, p->name, p->len)) {
            if (np[i].most && ++n >= np[i].most)
                return FAPI_ERR_INUSE;
            h = (int32_t)np[i].h;
        }
    h = h >= 0 ? nk2(NK_DUP, h, -1) : nk2(NK_PORT, p->name, p->len);
    if (h < 0)
        return h == NK_E_EXISTS ? FAPI_ERR_INUSE : lib_err(h);
    p->server = 1;
    p->most = (uint8_t)(flags >> 8);
    p->h = lib_made(h, LIBH_NMPIPE);
    return p->h;
}

unsigned DosConnectNmPipe(unsigned h)
{
    struct np *p = np_of(h);
    int32_t e[2], r;
    unsigned k;

    if (!p || !p->server)
        return FAPI_ERR_HANDLE;
    while (p->r < 0) {
        r = nk2(NK_ACCEPT, h, e);
        if (r >= 0) {
            p->r = e[0];
            p->w = e[1];
        } else if (r != NK_E_TIMEOUT)
            return lib_err(r);
        else if (p->nowait)
            return FAPI_ERR_AGAIN;
        else if ((k = ready((int32_t)h, NK_FOREVER)) != 0)
            return k;
    }
    return 0;
}

static void np_drop(struct np *p)
{
    if (p->w >= 0)
        nk1(NK_CLOSE, p->w);
    if (p->r >= 0 && (p->server || p->r != (int32_t)p->h))
        nk1(NK_CLOSE, p->r);
    p->r = p->w = -1;
}

unsigned DosDisConnectNmPipe(unsigned h)
{
    struct np *p = np_of(h);
    if (!p || !p->server)
        return FAPI_ERR_HANDLE;
    np_drop(p);
    return 0;
}

unsigned DosQNmPipeState(unsigned h, struct fapi_npstate *s)
{
    struct np *p = np_of(h);
    unsigned i;
    if (!p)
        return FAPI_ERR_HANDLE;
    if (s->mask & NPX_MODE)
        p->nowait = (s->mode & NPM_NOWAIT) != 0;
    s->mode = p->nowait ? NPM_NOWAIT : 0;
    s->side = !p->server;
    s->flags = (unsigned short)(p->most << 8);
    s->state = p->r < 0 ? NPS_LISTEN : NPS_CONN;
    s->rest = 0;
    s->bufsize = 4096;
    for (i = s->inst = 0; i < NNP; i++)
        s->inst += np[i].h && np[i].server && np[i].len == p->len &&
                   !memcmp(np[i].name, p->name, p->len);
    return 0;
}

int lib_npipe_open(const char *name, unsigned *h)
{
    struct np *p;
    char n[NK_PORTNAME];
    unsigned len = pipe_name(n, name);
    int32_t e[2], r;

    if (!len)
        return 0;
    p = np_free();
    *h = FAPI_ERR(4);
    if (!p)
        return 1;
    r = nk3(NK_CONNECT, n, len, e);
    if (r < 0) {
        *h = r == NK_E_BUSY ? FAPI_ERR_INUSE : lib_err(r);
        return 1;
    }
    memcpy(p->name, n, len);
    p->len = (uint8_t)len;
    p->r = e[0];
    p->w = e[1];
    *h = p->h = lib_made(e[0], LIBH_NMPIPE);
    return 1;
}

static unsigned np_read(struct np *p, void *buf, unsigned n)
{
    unsigned r;
    if (p->r < 0)
        return FAPI_ERR(230);           /* BAD_PIPE */
    r = ready(p->r, p->nowait ? 0 : NK_FOREVER);
    if (r)
        return r == lib_err(NK_E_TIMEOUT) ? FAPI_ERR_AGAIN : r;
    return lib_err(nk5(NK_READ, p->r, NK_U(buf), n, NK_POS, NK_POS));
}

/* Ohne Warten: was passt. Die Pipe nimmt dann alles oder nichts */
static unsigned np_write(struct np *p, const void *buf, unsigned n)
{
    int32_t r;
    if (p->w < 0)
        return FAPI_ERR(230);
    if (!p->nowait)
        return lib_err(nk_write(p->w, buf, n));
    for (r = NK_E_FULL; r == NK_E_FULL && n; n /= 2)
        r = nk5(NK_WRITE, p->w, NK_U(buf), n, NK_TRY, NK_TRY);
    return r == NK_E_FULL ? 0 : lib_err(r);
}

/* womit GuiWait auf Daten wartet, beim Diener vorher auf den Kunden */
int32_t DosWaitHandle(unsigned h)
{
    struct np *p = np_of(h);
    return p && p->r >= 0 ? p->r : (int32_t)h;
}

/* --- LPTn, PRN = LPT1 --- */

static int lib_lpt(const char *name, unsigned *h)
{
    unsigned c = (unsigned)lib_up(name[0]) << 16 | (unsigned)lib_up(name[1]) << 8;
    unsigned at = 3, n = 0;
    int32_t r;
    if (!name[0] || !name[1])
        return 0;
    c |= (unsigned)lib_up(name[2]);
    if (c == ('L' << 16 | 'P' << 8 | 'T') && name[3] >= '1' && name[3] <= '9')
        n = (unsigned)(name[at++] - '1');
    else if (c != ('P' << 16 | 'R' << 8 | 'N'))
        return 0;
    if (name[at] && (name[at] != ':' || name[at + 1]))
        return 0;
    r = nk2(NK_CREATE, NKO_PARALLEL, n);
    *h = r == NK_E_NOTFOUND ? FAPI_ERR_NODRIVE : lib_made(r, LIBH_COM);
    if (r >= 0)
        com[NCOM].h = *h;
    return 1;
}

/* --- COMn --- */

int lib_com_open(const char *name, unsigned *h)
{
    unsigned i = 3, n;
    int32_t r;
    if (lib_lpt(name, h))
        return 1;
    if (lib_up(name[0]) != 'C' || lib_up(name[1]) != 'O' ||
        lib_up(name[2]) != 'M' || name[3] < '1' || name[3] > '9' ||
        (name[4] && (name[4] != ':' || name[5])))
        return 0;
    n = (unsigned)(name[i] - '1');
    r = nk2(NK_CREATE, NKO_SERIAL, n);
    *h = r == NK_E_NOTFOUND ? FAPI_ERR_NODRIVE : lib_made(r, LIBH_COM);
    if (r >= 0)
        com[n].h = *h;
    return 1;
}

unsigned DosComCtl(unsigned n, struct fapi_comcfg *c, unsigned set)
{
    struct nk_serial s;
    unsigned tmp = 0;
    int32_t h, r;

    if (n >= NCOM)
        return n < 9 ? FAPI_ERR_NODRIVE : FAPI_ERR_NOSUPPORT;   /* LPT */
    if (set == 1 && !c->divisor)
        return FAPI_ERR_ARG;
    h = (int32_t)com[n].h;
    if (!h) {
        h = nk2(NK_CREATE, NKO_SERIAL, n);
        if (h < 0)
            return h == NK_E_NOTFOUND ? FAPI_ERR_NODRIVE : lib_err(h);
        tmp = 1;
    }
    memset(&s, 0, sizeof s);
    if (set == 1) {
        s.baud = 115200 / c->divisor;
        s.lcr = c->lcr & 0x3F;
        s.flow = (uint8_t)((c->retry & 4 ? NKL_CTS : 0) | (c->retry & 8 ? NKL_XON : 0));
        s.wires = NKL_DTR | NKL_RTS;
        com[n].retry = c->retry;
    } else if (set == COM_LINES)
        s.wires = c->lcr & 7;           /* COM_DTR, _RTS, _BREAK = NKL_* */
    r = nk3(NK_SERIAL, h, &s, set == 1 ? NKL_LINE | NKL_WIRES :
                              set == COM_LINES ? NKL_WIRES : 0);
    if (!r) {
        c->divisor = (unsigned short)((115200 + s.baud / 2) / s.baud);
        c->lcr = s.lcr;
        c->retry = (uint8_t)((com[n].retry & 3) | (s.flow & NKL_CTS ? 4 : 0) |
                             (s.flow & NKL_XON ? 8 : 0));
        c->lsr = s.lsr;
        c->msr = s.msr;
        c->base = s.base;
    }
    if (tmp)
        nk1(NK_CLOSE, h);
    return lib_err(r);
}

/* Lesen wie in der 6.x: hoechstens 5 s auf das erste Zeichen, dann 0. Senden
 * gibt nach 30 s ohne Fortschritt auf */
static unsigned com_io(unsigned h, const void *buf, unsigned n, int out)
{
    unsigned i, done = 0;
    uint64_t t0, t;
    int32_t r;
    nk1(NK_CLOCK, &t0);
    for (i = 0; i < NCOM && com[i].h != h; i++)
        ;
    for (;;) {
        if (!out && !(com[i].retry & 2)) {
            r = (int32_t)ready((int32_t)h, 5000);
            if ((unsigned)r == FAPI_ERR_INTR)
                return FAPI_ERR_INTR;
        }
        r = nk5(out ? NK_WRITE : NK_READ, h, NK_U(buf) + done, n - done,
                NK_TRY, NK_TRY);
        if (r < 0)
            return done ? done : lib_err(r);
        done += (unsigned)r;
        if (!out || done == n || com[i].retry & 2)
            return done;
        nk1(NK_CLOCK, &t);
        if (r)
            t0 = t;
        if (t - t0 > 30000000 && !(com[i].retry & 1))
            return done ? done : FAPI_ERR(21);          /* NOT_READY */
        if (lib_brk_poll())
            return FAPI_ERR_INTR;
        nk_sleep(10);
    }
}

unsigned lib_dev_read(unsigned h, void *buf, unsigned n)
{
    struct np *p = np_of(h);
    return p ? np_read(p, buf, n) : com_io(h, buf, n, 0);
}
unsigned lib_dev_write(unsigned h, const void *buf, unsigned n)
{
    struct np *p = np_of(h);
    return p ? np_write(p, buf, n) : com_io(h, buf, n, 1);
}
void lib_dev_close(unsigned h)
{
    struct np *p = np_of(h);
    unsigned i;
    if (p) {
        np_drop(p);
        p->h = 0;
    }
    for (i = 0; i <= NCOM; i++)
        if (com[i].h == h)
            com[i].h = 0;
}
