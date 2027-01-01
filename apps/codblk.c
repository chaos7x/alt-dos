/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/* codblk.c - Dekoderblock laden und rufen, siehe codblk.h */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "codblk.h"
#include "../codec/muldiv.h"

struct cb_ctx cb_cur;
int cb_far(struct cb_ctx *c);           /* codthk.asm                        */

static struct fapi_w32mem wm;
static struct fapi_sysinfo si;
static struct fapi_meminfo mi;
static unsigned long zero;

static unsigned wmem(struct cb_ctx *c, unsigned long off, unsigned long len, unsigned op)
{
    wm.off = off;
    wm.len = len;
    wm.op = op;
    return fapi_call(FAPI_SEGCTL, SEG_W32MEM, c->dsel, (unsigned)&wm);
}

void cbx_close(struct cb_ctx *c)
{
    if (!c->dsel)
        return;
    if (c->insel)
        DosFreeSeg(c->insel);
    if (c->pcmsel)
        DosFreeSeg(c->pcmsel);
    DosFreeSeg(c->dsel);                /* das ganze Fenster                 */
    c->insel = c->pcmsel = c->dsel = 0;
}

/* Datei nach CODEC_BASE, je Platz 64 KB in Stuecken zu 28 KB (Bit 15 der
   Laenge ist bei FAPI_READ dem Fehler vorbehalten) */
static int load(struct cb_ctx *c, unsigned h, unsigned long len)
{
    unsigned long p, l, off;
    unsigned s, n;
    for (p = CODEC_BASE; len; p += 0x10000UL, len -= l) {
        l = len > 0x10000UL ? 0x10000UL : len;
        s = wmem(c, p, l, W32M_SEG);
        if (FAPI_FAILED(s))
            return CB_NOMEM;
        for (off = 0; off < l; off += n) {
            n = l - off > 0x7000 ? 0x7000 : (unsigned)(l - off);
            if (fapi_far(FAPI_READ, s, h, (unsigned)off, n) != n) {
                DosFreeSeg(s);
                return CB_BAD;
            }
        }
        DosFreeSeg(s);
    }
    return CB_OK;
}

/* Arbeitsspeicher belegen: gern so viel, wie der Kopf fuer pix Punkte nennt,
   mindestens work. Das Fenster fasst hoechstens
   512 MB, ein Auftrag weniger als 65.536 Seiten (der Kernel zaehlt in 16 Bit) */
static int workmem(struct cb_ctx *c)
{
    unsigned long l;
    for (;;) {
        l = c->wlen > 0x8000000UL ? 0x8000000UL : c->wlen;
        if (!l || (!wmem(c, c->work, l, W32M_COMMIT) &&
                   (l == c->wlen || !wmem(c, c->work + l, c->wlen - l, W32M_COMMIT))))
            return 1;
        if (c->wlen == c->head.work)
            return 0;
        c->wlen -= c->wlen >> 2 & ~0xFFFUL;
        if (c->wlen < c->head.work + 0x10000UL)
            c->wlen = c->head.work;
    }
}

unsigned cbx_load(struct cb_ctx *c, const char *file)
{
    static unsigned long len;
    unsigned long img, at, l;
    unsigned h, s, n, r;
    cbx_close(c);
    h = DosOpen(file);
    if (FAPI_FAILED(h))
        return CB_NOFILE;
    r = CB_BAD;
    len = 0;
    if (DosRead(h, &c->head, sizeof(c->head)) < CODEC_HEADMIN ||
        c->head.magic[0] != 'A' || c->head.magic[1] != 'T' ||
        c->head.magic[2] != 'C' || c->head.magic[3] != 'D' ||
        c->head.abi >> 8 != CODEC_ABI >> 8 || c->head.size < CODEC_HEADMIN ||
        c->head.stack > 0xF000UL || (!c->head.outmax && !(c->head.flags & CF_VIDEO)) || c->head.outmax > 0x10000UL ||
        c->head.inmin > 0x7000 || c->head.work > 0x2000000UL ||
        FAPI_FAILED(fapi_call(FAPI_SEEK, h, (unsigned)&len, 2)))
        goto out;
    if (c->head.size < CODEC_HEADMIN + 4 || c->head.image < len)
        c->head.image = len;
    c->wlen = c->head.work;
    if (c->head.size >= CODEC_HEADPIX && c->head.wpix)
        c->wlen += muldiv(c->pix ? c->pix : 720UL * 576, c->head.wpix, 1);
    img = c->head.image;
    if (img > 0x400000UL)
        goto out;
    if (FAPI_FAILED(DosSysInfo(&si)))
        goto out;
    r = CB_NOCPU;                       /* BSWAP; mehr als 486 meldet er nicht */
    if (c->head.cpu > 386 && si.cpu < 4)
        goto out;
    r = CB_NOFPU;
    if ((c->head.flags & CF_FPU) && si.fpu < 2)
        goto out;
    c->sse = si.fpu > 2;
    r = CB_NOMEM;
    at = (CODEC_BASE + img + 0xFFFFUL) & 0xFFFF0000UL;  /* Stapel            */
    c->in = at + 0x10000UL;
    c->pcm = at + 0x20000UL;
    c->work = at + 0x30000UL;
    c->inlen = CB_INLEN;
    if (c->head.inmin > CB_INLEN / 2)
        c->inlen = (unsigned)c->head.inmin * 2;
    if (c->wlen > 0x17F00000UL)         /* so viel belegen zwei Auftraege    */
        c->wlen = 0x17F00000UL;
    /* ueber 64 MB (UHD) nur, was wirklich frei ist: ausgelagert nuetzt es nichts */
    if (c->wlen > 0x3C00000UL && !FAPI_FAILED(fapi_call(FAPI_MEMINFO, (unsigned)&mi, sizeof(mi), 0))) {
        l = (mi.free_kb32 - (mi.free_kb32 >> 2)) << 10;
        if (mi.free_kb32 < 0x80000UL && c->wlen > l)
            c->wlen = l < 0x3C00000UL ? 0x3C00000UL : l & ~0xFFFUL;
    }
    n = (unsigned)((c->work + c->wlen + 0xFFFFUL) >> 16) + 1;
    s = fapi_call(FAPI_SEGCTL, SEG_W32WIN, n, 0);
    if (FAPI_FAILED(s))
        goto out;
    c->csel = s;
    c->dsel = s + 8;
    c->req = (struct codec_req __far *)MK_FP(s + 16, 0);
    if (wmem(c, at + 0xF000UL - c->head.stack, c->head.stack + 0x1000, W32M_COMMIT) ||
        wmem(c, CODEC_BASE, img, W32M_COMMIT) ||
        !workmem(c))
        goto bad;
    s = wmem(c, c->in, (unsigned long)c->inlen + CODEC_PAD, W32M_SEG);
    if (FAPI_FAILED(s))
        goto bad;
    c->insel = s;
    s = wmem(c, c->pcm, 0x10000UL, W32M_SEG);
    if (FAPI_FAILED(s))
        goto bad;
    c->pcmsel = s;
    DosSeek(h, &zero);
    r = load(c, h, len);
    if (r)
        goto bad;
    c->entry = c->head.entry;
    c->esp = at + 0xFFF0UL;
    c->arg = (unsigned long)(n - 1) << 16;
    goto out;
bad:
    cbx_close(c);
out:
    DosClose(h);
    return r;
}

unsigned cbx_start(struct cb_ctx *c, unsigned opt, unsigned long format, unsigned long rate,
                  unsigned chans, unsigned off, unsigned len)
{
    c->req->work = c->work;
    c->req->in = c->in + off;
    c->req->inlen = len;
    c->req->out = c->pcm;
    c->req->opt = opt;
    c->req->format = format;
    c->req->rate = rate;
    c->req->chans = chans;
    if (cbx_run(c, CX_OPEN) == CR_OK)
        return CB_OK;
    cbx_close(c);
    return CB_FORMAT;
}

int cbx_run(struct cb_ctx *c, unsigned fn)
{
    c->req->fn = fn;
    return cb_far(c);
}

#ifdef CB_MULTI
static void cpy(char *d, const char *s)
{
    unsigned i;
    for (i = 0; i < sizeof(struct cb_ctx); i++)
        d[i] = s ? s[i] : 0;
}
void cb_get(struct cb_ctx *c)
{
    cpy((char *)c, (const char *)&cb_cur);
}
void cb_set(const struct cb_ctx *c)
{
    cpy((char *)&cb_cur, (const char *)c);
}
#endif
