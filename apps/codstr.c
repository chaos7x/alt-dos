/* SPDX-License-Identifier: GPL-2.0-or-later */
/* codstr.c - Codec-Dienst, Seite der Programme, siehe codstr.h */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "codstr.h"
#include "util.h"
#include "../codec/muldiv.h"

/* ---- Welche Module gibt es ---------------------------------------------- */
struct cs_mod cs_mods[CS_NMOD];
unsigned cs_nmod;
static const char *const stock[] = {
    "READER AUDIO.RDR MP3 MP2 MPA M4A M4B MP4 AAC FLAC FLA OGG OGA",
    "DECODER MP3.COD mp3 mp2 mp1",
    "DECODER AV.COD aac alac flac vorb"
};

void cs_path(char *out, const char *file)
{
    const char *p;
    for (p = file; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':') {
            scopy(out, file, FAPI_PATHLEN);
            return;
        }
    if (FAPI_FAILED(DosGetEnv("COMSPEC", out, FAPI_PATHLEN)) || out[1] != ':')
        out[0] = 'C';
    out[1] = 0;
    scat(out, ":\\DOS\\SYSTEM\\", FAPI_PATHLEN);
    scat(out, file, FAPI_PATHLEN);
}

static const char *tok(const char *p, char *out, unsigned n)
{
    unsigned i = 0;
    while (*p == ' ' || *p == '\t')
        p++;
    for (; *p && *p != ' ' && *p != '\t'; p++)
        if (i + 1 < n)
            out[i++] = *p;
    out[i] = 0;
    while (*p == ' ' || *p == '\t')
        p++;
    return p;
}
static void add(const char *line, char own)
{
    struct cs_mod *m = &cs_mods[cs_nmod];
    char w[12];
    unsigned i;
    if (cs_nmod == CS_NMOD)
        return;
    line = tok(line, w, sizeof(w));
    m->kind = same(w, "READER") ? 'R' : same(w, "DECODER") ? 'D' : 0;
    if (!m->kind)
        return;
    line = tok(line, m->file, sizeof(m->file));
    if (!m->file[0])
        return;
    for (i = 0; i < cs_nmod; i++)       /* die erste Zeile gilt              */
        if (cs_mods[i].kind == m->kind && same(cs_mods[i].file, m->file))
            return;
    scopy(m->what, line, sizeof(m->what));
    m->own = own;
    cs_nmod++;
}
void cs_list(void)
{
    static char b[1024];
    unsigned h, n, i, a;
    cs_nmod = 0;
    cs_path(cs_mod_path, "CODECS.INI");
    h = DosOpen(cs_mod_path);
    if (!FAPI_FAILED(h)) {
        n = DosRead(h, b, sizeof(b) - 1);
        DosClose(h);
        if (FAPI_FAILED(n))
            n = 0;
        for (i = a = 0; i <= n; i++)
            if (i == n || b[i] == '\n' || b[i] == '\r') {
                b[i] = 0;
                add(b + a, 1);          /* Kommentare haben kein Schluesselwort */
                a = i + 1;
            }
    }
    for (i = 0; i < sizeof(stock) / sizeof(stock[0]); i++)
        add(stock[i], 0);
}

static int has(const char *list, const char *w)
{
    char t[16];
    while (*list) {
        list = tok(list, t, sizeof(t));
        if (same(t, w))
            return 1;
    }
    return 0;
}
static const char *ext(const char *name)
{
    const char *e = "";
    for (; *name; name++)
        if (*name == '.')
            e = name + 1;
        else if (*name == '\\' || *name == '/')
            e = "";
    return e;
}
void cs_exts(char *out, unsigned n)
{
    unsigned i;
    const char *l;
    char t[12];
    out[0] = 0;
    cs_list();
    for (i = 0; i < cs_nmod; i++)
        for (l = cs_mods[i].kind == 'R' ? cs_mods[i].what : ""; *l; ) {
            l = tok(l, t, sizeof(t));
            scat(out, out[0] ? ";*." : "*.", n);
            scat(out, t, n);
        }
}
int cs_known(const char *name)
{
    unsigned i;
    const char *e = ext(name);
    if (!*e)
        return 0;
    cs_list();
    for (i = 0; i < cs_nmod; i++)
        if (cs_mods[i].kind == 'R' && has(cs_mods[i].what, e))
            return 1;
    return 0;
}

/* ---- Dateileser --------------------------------------------------------- */
typedef short (__far __pascal *RDFN)(struct rdr_req __far *);
static RDFN rfn;
static unsigned rmod, rst;              /* Modul; Segment des Zustands       */
static struct rdr_req rq;
static struct fapi_procaddr pa;

static void rd_free(void)
{
    if (rst)
        DosFreeSeg(rst);
    if (rmod)
        DosFreeModule(rmod);
    rst = rmod = 0;
}
unsigned cs_rdinfo(const char *path, struct rdr_info *ri)
{
    rd_free();
    if (FAPI_FAILED(DosLoadModule(path, &rmod))) {
        rmod = 0;
        return CS_NORDR;
    }
    pa.mod = rmod;
    pa.ord = 0;
    scopy(pa.name, RDR_ENTRY, sizeof(pa.name));
    if (!FAPI_FAILED(DosGetProcAddr(&pa))) {
        rfn = (RDFN)MK_FP(pa.sel, pa.off);
        rq.size = sizeof(rq);
        rq.fn = RD_INFO;
        rq.buf = (unsigned char __far *)ri;
        rq.bufsize = sizeof(*ri);
        if (rfn(&rq) == RDR_OK && ri->abi >> 8 == RDR_ABI >> 8)
            return 0;
    }
    rd_free();
    return CS_NORDR;
}

/* ---- Datei -------------------------------------------------------------- */
struct cs_info cs;
char cs_mod_path[FAPI_PATHLEN];
static unsigned h;                      /* 0 = keine offen                   */
static unsigned long base, drop;        /* Stelle beim Start in ms; so viele
                                           Werte noch wegwerfen              */

void cs_close(void)
{
    cs_stop();
    cb_close();
    rd_free();
    if (h)
        DosClose(h);
    h = 0;
    cs.total = cs.format = 0;
}

/* n Byte zwischen Segmenten */
void seg_copy(unsigned ds, unsigned si, unsigned es, unsigned di, unsigned n);
#pragma aux seg_copy = "push ds" "mov ds,ax" "mov es,dx" "cld" "rep movsb" "pop ds" \
    __parm [__ax] [__si] [__dx] [__di] [__cx] __modify [__es __si __di __cx];

unsigned cs_open(const char *path, unsigned opt, const char *dec)
{
    static struct rdr_info ri;
    static char id[5];
    unsigned i, k, r, tmp, pass, bad = 0;
    const char *e = ext(path);
    cs_close();
    h = DosOpen(path);
    if (FAPI_FAILED(h)) {
        h = 0;
        return CS_FILE;
    }
    cs_list();
    tmp = DosAllocSeg(RD_MINBUF);
    if (FAPI_FAILED(tmp)) {
        cs_close();
        return CB_NOMEM;
    }
    /* erst die Leser mit passender Endung, dann die uebrigen */
    r = CS_UNKNOWN;
    for (pass = 0; pass < 2 && r == CS_UNKNOWN; pass++)
        for (i = 0; i < cs_nmod; i++) {
            if (cs_mods[i].kind != 'R' || !cs_mods[i].what[0] ||
                has(cs_mods[i].what, e) != !pass)
                continue;
            cs_path(cs_mod_path, cs_mods[i].file);
            if (cs_rdinfo(cs_mod_path, &ri)) {
                bad = CS_NORDR;
                continue;
            }
            rst = DosAllocSeg(ri.state);
            if (FAPI_FAILED(rst)) {
                rst = 0;
                r = CB_NOMEM;
                break;
            }
            for (k = 0; k < ri.state; k++)
                ((char __far *)MK_FP(rst, 0))[k] = 0;
            rq.fn = RD_OPEN;
            rq.file = h;
            rq.flags = pass ? 0 : RO_EXT;
            rq.state = MK_FP(rst, 0);
            rq.buf = MK_FP(tmp, 0);
            rq.bufsize = RD_MINBUF;
            k = rfn(&rq);
            if (k == RDR_OK || k == RDR_EMPTY) {
                r = k == RDR_OK ? 0 : CS_EMPTY;
                break;
            }
            rd_free();
        }
    if (r) {
        DosFreeSeg(tmp);
        cs_close();
        return r == CS_UNKNOWN && bad ? bad : r;
    }
    cs.format = rq.format;
    cs.rate = rq.rate;
    cs.chans = rq.chans;
    cs.bitrate = rq.bitrate;
    cs.total = rq.rate && rq.total ? muldiv(rq.total, 1000, rq.rate) : 0;
    cs.seek = rq.flags & RF_SEEK ? 1 : 0;
    for (i = 0; i < 4; i++)             /* Kennung ohne die Leerzeichen      */
        id[i] = ((char *)&rq.format)[i] == ' ' ? 0 : ((char *)&rq.format)[i];
    r = CS_NODEC;
    for (i = 0; i < cs_nmod; i++) {
        if (!dec && (cs_mods[i].kind != 'D' || !has(cs_mods[i].what, id)))
            continue;
        cs_path(cs_mod_path, dec ? dec : cs_mods[i].file);
        r = cb_load(cs_mod_path);
        if (!r && rq.len > cb_inlen)
            r = CB_FORMAT;
        if (!r) {
            seg_copy(tmp, rq.off, cb_insel, 0, rq.len);
            r = cb_start(opt, rq.format, rq.rate, rq.chans, 0, rq.len);
        }
        if (!r || dec)
            break;
        cb_close();
    }
    DosFreeSeg(tmp);
    if (r) {
        k = cs.format != 0;
        cs_close();
        if (k)
            cs.format = rq.format;      /* fuer die Meldung                  */
        return r;
    }
    base = drop = 0;
    cs_halt = 0;
    return 0;
}

unsigned long cs_seek(unsigned long ms)
{
    unsigned long want;
    if (!h)
        return 0;
    if (!cs.seek)
        ms = 0;                         /* nur an den Anfang                 */
    want = ms ? muldiv(ms, cs.rate, 1000) : 0;
    rq.fn = RD_SEEK;
    rq.pos = want;
    rq.buf = MK_FP(cb_insel, 0);
    rq.bufsize = cb_inlen;
    rfn(&rq);
    cb_run(CX_FLUSH);
    drop = rq.pos < want ? want - rq.pos : 0;
    base = rq.pos ? muldiv(rq.pos, 1000, cs.rate) : 0;
    return ms;
}

/* ---- Spielen: ein Thread liest und dekodiert in einen Ring im Fenster,
   ein zweiter schreibt ihn auf die Karte ---------------------------------- */
#define NRING 16
/* Plaetze 0 bis rslots - 1, einer bleibt frei; die Zeiger laufen am Ende um
   (nicht erst bei 256: rslots ist keine Zweierpotenz) */
#define RNEXT(i) ((unsigned char)((i) + 1 == rslots ? 0 : (i) + 1))
static volatile unsigned char rhead, rtail, rend, rgone;
static unsigned char rslots;            /* so viele Stuecke passen hinein    */
static unsigned rlen[NRING];
static struct fapi_audfmt rfmt[NRING];
static unsigned char wstk[2048], dstk[4096];
static struct fapi_thread wth, dth;
static struct fapi_prty wpr;
static volatile unsigned long played;   /* an den Treiber gegeben, 1/1000 s  */
static volatile long left;              /* Werte, die der Treiber noch hat   */
static volatile unsigned lt, lrate;     /* Takt dazu, Rate                   */
volatile unsigned char cs_busy, cs_result, cs_halt;
void (*cs_first)(void);
int (*cs_poll)(void);
unsigned cs_gaps;
unsigned long cs_ticks, cs_smp;

/* Schreiber: oeffnet die Karte selbst (sie gehoert dem Thread) */
static void ringer(void)
{
    static struct fapi_audfmt cur;
    static long full;
    static unsigned long smp, ms0;      /* Werte seit dem Formatwechsel      */
    unsigned k, n, on = 0, dry = 0;
    left = full = 0;
    ms0 = smp = 0;
    lt = DosQTicks();
    wpr.scope = PRTYS_THREAD;
    wpr.cls = PRTYC_TIMECRITICAL;
    wpr.id = 0xFFFF;
    DosSetPrty(&wpr);
    while (!cs_halt) {
        n = DosQTicks();
        k = n - lt;
        if (on)
            left -= (long)k * (cur.rate / 100);
        lt = n;
        if (rhead == rtail && rend)
            break;
        /* Ein leerer Ring allein ist noch keine Pause (der Puffer des Treibers
           fasst je nach Format mehr), ein voller keine Entwarnung: rechnet
           der andere Thread, kommt dieser hier nur alle 50 ms dran */
        if (on && !dry && left + (long)(cur.rate / 100) < 0) {
            dry = 1;
            cs_gaps++;
        }
        if (rhead == rtail) {
            DosSleep(10);
            continue;
        }
        k = rtail;
        if (!on || rfmt[k].rate != cur.rate || rfmt[k].channels != cur.channels) {
            if (on) {
                AudDrain();
                AudClose();
            }
            cur.rate = rfmt[k].rate;
            cur.channels = rfmt[k].channels;
            cur.bits = 16;
            on = !FAPI_FAILED(AudOpen(&cur));
            left = full = 0;
            ms0 = played;
            smp = 0;
            lrate = cur.rate;
            lt = DosQTicks();
            if (!on) {
                rgone = 2;              /* belegt oder Format unmoeglich     */
                break;
            }
        }
        dry = 0;
        if (FAPI_FAILED(fapi_far(FAPI_AUDIO, cb_pcmsel, AUD_WRITE,
                                 k * (unsigned)cb_head.outmax, rlen[k]))) {
            rgone = 2;
            break;
        }
        if (left < 0)
            left = 0;
        left += rlen[k] >> cur.channels;
        smp += rlen[k] >> cur.channels;
        played = ms0 + muldiv(smp, 1000, cur.rate);
        n = DosQTicks();
        if (n - lt >= 2) {              /* gewartet: Puffer ist voll         */
            left -= (long)(n - lt) * (cur.rate / 100);
            lt = n;
            if (!full)
                full = left;
            if (left > full >> 1)       /* gleicht nur Gangunterschiede aus:
                                           nach einer Pause wartet der Treiber
                                           auch mit fast leerem Puffer       */
                left = full;
        }
        rtail = RNEXT(rtail);
    }
    if (on) {
        if (!cs_halt && !rgone)
            AudDrain();
        AudClose();
    }
    left = 0;
    rgone |= 1;
    DosExitThread(0);
}

unsigned long cs_where(void)
{
    unsigned long p, q;
    long l;
    do {                                /* zwei Worte: der Schreiber kann
                                           dazwischen kommen                 */
        p = played;
        l = left;
        q = lrate ? (unsigned)(DosQTicks() - lt) : 0;
    } while (p != played || l != left);
    q = muldiv(q, lrate, 100);
    q = l > (long)q ? muldiv(l - q, 1000, lrate) : 0;
    p = base + (p > q ? p - q : 0);
    return cs.total && p > cs.total ? cs.total : p;
}

static int ring_start(void)
{
    wth.ip = (unsigned)ringer;
    wth.sp = (unsigned)&wstk[sizeof(wstk)];
    return !FAPI_FAILED(DosCreateThread(&wth));
}

unsigned cs_run(int measure)
{
    unsigned have = 0, off = 0, eof = 0, k, i, t, th = 0, shown = 0, w;
    int rc;
    rslots = (unsigned char)(0x10000UL / cb_head.outmax);
    if (rslots > NRING)
        rslots = NRING;
    if (!h || rslots < 2)
        return CSR_NONE;
    rhead = rtail = rend = rgone = 0;
    cs_gaps = 0;
    cs_ticks = cs_smp = 0;
    left = 0;
    played = 0;
    lrate = 0;
    t = DosQTicks();
    for (;;) {
        if (cs_poll && cs_poll())
            cs_halt = 1;
        if (cs_halt || (rgone & 2))
            break;
        if (!eof && (rq.flags & RF_PACKET ? !have : have < (unsigned)cb_head.inmin)) {
            cs_ticks += (unsigned)(DosQTicks() - t);
            if (have)                   /* Rest nach vorn                    */
                seg_copy(cb_insel, off, cb_insel, 0, have);
            off = 0;
            rq.fn = RD_NEXT;
            rq.buf = MK_FP(cb_insel, have);
            rq.bufsize = cb_inlen - have;
            /* Strom: hoechstens 16 KB, der Ring haelt nur 0,3 s vor */
            if (!(rq.flags & RF_PACKET) && rq.bufsize > 0x4000)
                rq.bufsize = 0x4000;
            rfn(&rq);
            have += rq.len;
            if (!rq.len || (rq.flags & RF_PACKET)) {
                eof = !rq.len;
                for (i = 0; i < CODEC_PAD; i++)
                    ((char __far *)MK_FP(cb_insel, have))[i] = 0;
            }
            t = DosQTicks();
            if (!eof && have < (unsigned)cb_head.inmin && !(rq.flags & RF_PACKET))
                continue;               /* Rest der Datei: noch einmal       */
        }
        if (!measure && RNEXT(rhead) == rtail) {
            cs_ticks += (unsigned)(DosQTicks() - t);
            DosSleep(10);
            t = DosQTicks();
            continue;
        }
        w = measure ? 0 : rhead;
        cb_req->in = cb_in + off;
        cb_req->inlen = have;
        cb_req->out = cb_pcm + w * (unsigned)cb_head.outmax;
        cb_req->opt = eof ? CD_LAST : 0;
        rc = cb_run(CX_DECODE);
        off += (unsigned)cb_req->used;
        have -= (unsigned)cb_req->used;
        if (cb_req->made) {
            k = (unsigned)cb_req->made;
            i = (unsigned)cb_req->chans;
            if (drop) {                 /* vor der gewuenschten Stelle       */
                unsigned long n = muldiv(k >> i, cs.rate, cb_req->rate);
                shown = 1;
                if (n <= drop) {
                    drop -= n;
                    base += muldiv(n, 1000, cs.rate);
                    goto next;
                }
                drop = 0;
            }
            rlen[w] = k;
            rfmt[w].rate = (unsigned)cb_req->rate;
            rfmt[w].channels = (unsigned char)i;
            cs_smp += k >> i;
            if (!shown && cs_first)
                cs_first();
            shown = 1;
            if (!measure) {
                rhead = RNEXT(rhead);
                if (!th && RNEXT(rhead) == rtail) {     /* erst fuellen      */
                    th = 1;
                    if (!ring_start())
                        return CSR_MEM;
                }
            }
        }
    next:
        if (rc == CR_END || rc == CR_BAD)
            break;
        if (rc == CR_MORE && have >= (unsigned)cb_head.inmin && !cb_req->used) {
            off++;                      /* darf nicht vorkommen              */
            have--;
        }
    }
    cs_ticks += (unsigned)(DosQTicks() - t);
    rend = 1;
    if (!th && rhead && !cs_halt) {     /* kuerzer als der Ring              */
        th = 1;
        if (!ring_start())
            return CSR_MEM;
    }
    while (th && !(rgone & 1))
        DosSleep(10);
    return cs_halt ? CSR_STOP : rgone & 2 ? CSR_NOAUD : shown ? CSR_END : CSR_NONE;
}

static void runner(void)
{
    cs_result = (unsigned char)cs_run(0);
    cs_busy = 0;
    DosExitThread(0);
}
unsigned cs_go(void)
{
    cs_stop();
    cs_halt = 0;
    cs_busy = 1;
    dth.ip = (unsigned)runner;
    dth.sp = (unsigned)&dstk[sizeof(dstk)];
    if (!FAPI_FAILED(DosCreateThread(&dth)))
        return 0;
    cs_busy = 0;
    return CSR_MEM;
}
void cs_stop(void)
{
    cs_halt = 1;
    while (cs_busy)
        DosSleep(10);
}
