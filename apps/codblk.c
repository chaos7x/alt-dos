/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/* codblk.c - Dekoderblock laden und rufen, siehe codblk.h */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "codblk.h"

struct codec_head cb_head;
struct codec_req __far *cb_req;
unsigned cb_insel, cb_pcmsel, cb_inlen;
unsigned long cb_in, cb_pcm;
static unsigned long work;

extern unsigned cb_csel, cb_dsel;       /* codthk.asm                        */
extern unsigned long cb_entry, cb_esp, cb_arg;
int cb_far(void);

static struct fapi_w32mem wm;
static struct fapi_sysinfo si;
static unsigned long zero;

static unsigned wmem(unsigned long off, unsigned long len, unsigned op)
{
    wm.off = off;
    wm.len = len;
    wm.op = op;
    return fapi_call(FAPI_SEGCTL, SEG_W32MEM, cb_dsel, (unsigned)&wm);
}

void cb_close(void)
{
    if (!cb_dsel)
        return;
    if (cb_insel)
        DosFreeSeg(cb_insel);
    if (cb_pcmsel)
        DosFreeSeg(cb_pcmsel);
    DosFreeSeg(cb_dsel);                /* das ganze Fenster                 */
    cb_insel = cb_pcmsel = cb_dsel = 0;
}

/* Datei nach CODEC_BASE, je Platz 64 KB in Stuecken zu 28 KB (Bit 15 der
   Laenge ist bei FAPI_READ dem Fehler vorbehalten) */
static int load(unsigned h, unsigned long len)
{
    unsigned long p, l, off;
    unsigned s, n;
    for (p = CODEC_BASE; len; p += 0x10000UL, len -= l) {
        l = len > 0x10000UL ? 0x10000UL : len;
        s = wmem(p, l, W32M_SEG);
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

unsigned cb_load(const char *file)
{
    static unsigned long len;
    unsigned long img, at;
    unsigned h, s, n, r;
    cb_close();
    h = DosOpen(file);
    if (FAPI_FAILED(h))
        return CB_NOFILE;
    r = CB_BAD;
    len = 0;
    if (DosRead(h, &cb_head, sizeof(cb_head)) < sizeof(cb_head) - 4 ||
        cb_head.magic[0] != 'A' || cb_head.magic[1] != 'T' ||
        cb_head.magic[2] != 'C' || cb_head.magic[3] != 'D' ||
        cb_head.abi >> 8 != CODEC_ABI >> 8 || cb_head.size < sizeof(cb_head) - 4 ||
        cb_head.stack > 0xF000UL || !cb_head.outmax || cb_head.outmax > 0x10000UL ||
        cb_head.inmin > 0x7000 || cb_head.work > 0x800000UL ||
        FAPI_FAILED(fapi_call(FAPI_SEEK, h, (unsigned)&len, 2)))
        goto out;
    if (cb_head.size < sizeof(cb_head) || cb_head.image < len)
        cb_head.image = len;
    img = cb_head.image;
    if (img > 0x100000UL)
        goto out;
    if (FAPI_FAILED(DosSysInfo(&si)))
        goto out;
    r = CB_NOCPU;                       /* BSWAP; mehr als 486 meldet er nicht */
    if (cb_head.cpu > 386 && si.cpu < 4)
        goto out;
    r = CB_NOFPU;
    if ((cb_head.flags & CF_FPU) && si.fpu < 2)
        goto out;
    r = CB_NOMEM;
    at = (CODEC_BASE + img + 0xFFFFUL) & 0xFFFF0000UL;  /* Stapel            */
    cb_in = at + 0x10000UL;
    cb_pcm = at + 0x20000UL;
    work = at + 0x30000UL;
    cb_inlen = CB_INLEN;
    if (cb_head.inmin > CB_INLEN / 2)
        cb_inlen = (unsigned)cb_head.inmin * 2;
    n = (unsigned)((work + cb_head.work + 0xFFFFUL) >> 16) + 1;
    s = fapi_call(FAPI_SEGCTL, SEG_W32WIN, n, 0);
    if (FAPI_FAILED(s))
        goto out;
    cb_csel = s;
    cb_dsel = s + 8;
    cb_req = (struct codec_req __far *)MK_FP(s + 16, 0);
    if (wmem(at + 0xF000UL - cb_head.stack, cb_head.stack + 0x1000, W32M_COMMIT) ||
        wmem(CODEC_BASE, img, W32M_COMMIT) ||
        (cb_head.work && wmem(work, cb_head.work, W32M_COMMIT)))
        goto bad;
    s = wmem(cb_in, (unsigned long)cb_inlen + CODEC_PAD, W32M_SEG);
    if (FAPI_FAILED(s))
        goto bad;
    cb_insel = s;
    s = wmem(cb_pcm, 0x10000UL, W32M_SEG);
    if (FAPI_FAILED(s))
        goto bad;
    cb_pcmsel = s;
    DosSeek(h, &zero);
    r = load(h, len);
    if (r)
        goto bad;
    cb_entry = cb_head.entry;
    cb_esp = at + 0xFFF0UL;
    cb_arg = (unsigned long)(n - 1) << 16;
    goto out;
bad:
    cb_close();
out:
    DosClose(h);
    return r;
}

unsigned cb_start(unsigned opt, unsigned long format, unsigned long rate,
                  unsigned chans, unsigned off, unsigned len)
{
    cb_req->work = work;
    cb_req->in = cb_in + off;
    cb_req->inlen = len;
    cb_req->out = cb_pcm;
    cb_req->opt = opt;
    cb_req->format = format;
    cb_req->rate = rate;
    cb_req->chans = chans;
    if (cb_run(CX_OPEN) == CR_OK)
        return CB_OK;
    cb_close();
    return CB_FORMAT;
}

int cb_run(unsigned fn)
{
    cb_req->fn = fn;
    return cb_far();
}

#ifdef CB_MULTI
void cb_get(struct cb_ctx *c)
{
    unsigned i;
    for (i = 0; i < sizeof(cb_head); i++)
        ((char *)&c->head)[i] = ((char *)&cb_head)[i];
    c->req = cb_req;
    c->insel = cb_insel;
    c->pcmsel = cb_pcmsel;
    c->inlen = cb_inlen;
    c->csel = cb_csel;
    c->dsel = cb_dsel;
    c->in = cb_in;
    c->pcm = cb_pcm;
    c->work = work;
    c->entry = cb_entry;
    c->esp = cb_esp;
    c->arg = cb_arg;
}
void cb_set(const struct cb_ctx *c)
{
    unsigned i;
    cb_insel = cb_pcmsel = cb_dsel = 0;
    if (!c)
        return;
    for (i = 0; i < sizeof(cb_head); i++)
        ((char *)&cb_head)[i] = ((char *)&c->head)[i];
    cb_req = c->req;
    cb_insel = c->insel;
    cb_pcmsel = c->pcmsel;
    cb_inlen = c->inlen;
    cb_csel = c->csel;
    cb_dsel = c->dsel;
    cb_in = c->in;
    cb_pcm = c->pcm;
    work = c->work;
    cb_entry = c->entry;
    cb_esp = c->esp;
    cb_arg = c->arg;
}
#endif
