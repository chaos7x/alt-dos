/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/* codblk.c - Dekoderblock laden und rufen, siehe codblk.h */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "codblk.h"

struct codec_head cb_head;
struct codec_req __far *cb_req;
unsigned cb_insel, cb_pcmsel;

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

/* Datei nach CODEC_BASE, je Platz 64 KB in drei Stuecken (Bit 15 der Laenge
   ist bei FAPI_READ dem Fehler vorbehalten) */
static int load(unsigned h)
{
    unsigned i, s, n, k, off;
    for (i = 1; i < 5; i++) {
        s = wmem((unsigned long)i << 16, 0x10000UL, W32M_SEG);
        if (FAPI_FAILED(s))
            return CB_NOMEM;
        for (off = 0, k = 0; k < 3; k++) {
            n = fapi_far(FAPI_READ, s, h, off, k < 2 ? 0x7000 : 0x2000);
            if (FAPI_FAILED(n)) {
                DosFreeSeg(s);
                return CB_BAD;
            }
            off += n;                   /* voller Platz: 0                   */
            if (n < (k < 2 ? 0x7000 : 0x2000))
                break;
        }
        DosFreeSeg(s);
        if (k < 3)
            return CB_OK;
    }
    return CB_BAD;                      /* groesser als 256 KB               */
}

unsigned cb_open(const char *file, unsigned opt)
{
    unsigned h, s, n, r;
    cb_close();
    h = DosOpen(file);
    if (FAPI_FAILED(h))
        return CB_NOFILE;
    r = CB_BAD;
    if (DosRead(h, &cb_head, sizeof(cb_head)) != sizeof(cb_head) ||
        cb_head.magic[0] != 'A' || cb_head.magic[1] != 'T' ||
        cb_head.magic[2] != 'C' || cb_head.magic[3] != 'D' ||
        cb_head.abi >> 8 != CODEC_ABI >> 8 || cb_head.size < sizeof(cb_head) ||
        cb_head.stack > 0xF000UL || !cb_head.outmax || cb_head.outmax > 0x10000UL ||
        cb_head.inmin > CB_INLEN / 2 || cb_head.work > 0x100000UL)
        goto out;
    if (cb_head.flags & CF_FPU) {
        r = CB_NOFPU;
        if (FAPI_FAILED(DosSysInfo(&si)) || si.fpu < 2)
            goto out;
    }
    r = CB_NOMEM;
    n = (unsigned)((CB_WORK + cb_head.work + 0xFFFFUL) >> 16) + 1;
    s = fapi_call(FAPI_SEGCTL, SEG_W32WIN, n, 0);
    if (FAPI_FAILED(s))
        goto out;
    cb_csel = s;
    cb_dsel = s + 8;
    cb_req = (struct codec_req __far *)MK_FP(s + 16, 0);
    if (wmem(CB_STACK + 0xF000UL - cb_head.stack, cb_head.stack + 0x1000, W32M_COMMIT) ||
        (cb_head.work && wmem(CB_WORK, cb_head.work, W32M_COMMIT)))
        goto bad;
    s = wmem(CB_IN, CB_INLEN + CODEC_PAD, W32M_SEG);
    if (FAPI_FAILED(s))
        goto bad;
    cb_insel = s;
    s = wmem(CB_PCM, 0x10000UL, W32M_SEG);
    if (FAPI_FAILED(s))
        goto bad;
    cb_pcmsel = s;
    DosSeek(h, &zero);
    r = load(h);
    if (r)
        goto bad;
    cb_entry = cb_head.entry;
    cb_esp = CB_STACK + 0xFFF0UL;
    cb_arg = (unsigned long)(n - 1) << 16;
    cb_req->work = CB_WORK;
    cb_req->in = CB_IN;
    cb_req->inlen = 0;
    cb_req->out = CB_PCM;
    cb_req->opt = opt;
    r = cb_run(CX_OPEN) == CR_OK ? CB_OK : CB_BAD;
    if (r == CB_OK)
        goto out;
bad:
    cb_close();
out:
    DosClose(h);
    return r;
}

int cb_run(unsigned fn)
{
    cb_req->fn = fn;
    return cb_far();
}
