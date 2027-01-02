/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Unterbau der Medien-Bibliothek
 *
 * Die Dekoder sind dieselben Dateien wie in der 6.x (*.COD, codec/codec.h). Jeder ist
 * auf Adresse CODEC_BASE gelinkt; damit mehrere zugleich gehen, bekommt jeder zwei
 * Deskriptoren der LDT, deren Basis davor liegt. Sie reichen ueber alle 4 GB, und so
 * erreicht der Dekoder auch Puffer des Programms: Adresse minus Basis (cbx_ptr).
 *
 * Die Dateileser sind dagegen fest eingebunden (codec/rd/, mit GCC uebersetzt). */
#include "lib.h"
#include "med32.h"
#include "../../apps/codstr.h"
#include "../../codec/muldiv.h"

/* --- Threads und Marke ------------------------------------------------------- */

int med_thread(void (*fn)(void), void *sp, unsigned prio)
{
    int32_t t = nk4(NK_THREAD_START, fn, (char *)sp - 16, 0, prio);
    if (t < 0)
        return 0;
    nk1(NK_CLOSE, t);
    return 1;
}
void med_end(volatile unsigned char *live)
{
    __asm__ volatile("movb $0, (%0)\n1: mov %1, %%eax\n int $0xC0\n jmp 1b"
                     : : "r"(live), "i"(NK_THREAD_EXIT) : "memory");
    __builtin_unreachable();
}

unsigned med_pic(unsigned n)
{
    struct fapi_meminfo mi;
    unsigned i, a;
    n = MED_AREA(n);
    if (!FAPI_FAILED(DosMemInfo(&mi)) && mi.free_kb32 < (n >> 10) + 256)
        return FAPI_ERR_NOMEM;
    a = lib_err(nk5(NK_MEM_ALLOC, 0, n, NKP_R | NKP_W | NKP_SHARE, 0, 0));
    /* gleich belegen: dem Anzeigedienst soll hier nie der Speicher ausgehen */
    for (i = 0; !FAPI_FAILED(a) && i < n; i += 4096)
        *(volatile char *)(a + i) = 0;
    return a;
}

static const char mark[] = "MEDLIB";
unsigned med_mark(void)
{
    int32_t h = nk2(NK_PORT, mark, sizeof mark - 1);
    return h < 0 ? 0 : (unsigned)h + 1;
}
void med_unmark(unsigned m) { nk1(NK_CLOSE, m - 1); }
int med_marked(void)
{
    unsigned m = med_mark();
    if (m)
        med_unmark(m);
    return !m;
}

/* --- Dekoder ------------------------------------------------------------------ */

#define LDT0    16                      /* die davor nimmt FAPI16 */
#define NBLK    16                      /* so viele Bloecke zugleich */
static uint16_t used;

int cb_far(struct cb_ctx *c);           /* unten */
__asm__(".text\n"
    "cb_far:\n"
    "   mov 4(%esp), %eax\n"
    "   push %ebp\n push %ebx\n push %esi\n push %edi\n push %ds\n push %es\n"
    "   movzwl 4(%eax), %ebp\n"         /* dsel */
    "   mov (%eax), %edi\n"             /* csel */
    "   mov 8(%eax), %esi\n"            /* entry */
    "   mov 12(%eax), %ebx\n"           /* esp */
    "   mov 16(%eax), %eax\n"           /* arg */
    "   mov %esp, %ecx\n mov %ss, %edx\n"
    "   mov %ebp, %ss\n mov %ebx, %esp\n"
    "   push %edx\n push %ecx\n push %edi\n push %esi\n"
    "   mov %ebp, %ds\n mov %ebp, %es\n cld\n"
    "   lcall *%ss:(%esp)\n"
    "   cld\n add $8, %esp\n pop %ecx\n pop %edx\n"
    "   mov %edx, %ss\n mov %ecx, %esp\n"
    "   pop %es\n pop %ds\n pop %edi\n pop %esi\n pop %ebx\n pop %ebp\n"
    "   ret\n");

/* zwei Deskriptoren: Code und Daten, 32 Bit, 4 GB ab base */
static int window(unsigned i, uint32_t base)
{
    uint32_t d[4];
    d[0] = d[2] = base << 16 | 0xFFFF;
    d[1] = d[3] = (base >> 16 & 0xFF) | 0x00CFF200 | (base & 0xFF000000);
    d[1] |= 0x800;
    return !nk4(NK_VCPU, NKVC_LDT, LDT0 + i * 2, 2, d);
}

/* Groesse, die der Kopf verlangt, soweit sie da ist: Belegt wird erst beim Zugriff,
 * wer mehr anfasst, als es gibt, stuerzt ab. Ein Viertel bleibt den anderen */
static unsigned long room(unsigned long want, unsigned long min)
{
    struct fapi_meminfo mi;
    unsigned long l;
    if (!FAPI_FAILED(DosMemInfo(&mi))) {
        l = mi.free_kb32 - (mi.free_kb32 >> 2);
        if (l < want >> 10)
            want = l << 10;
    }
    return want < min ? 0 : want;
}

unsigned cbx_load(struct cb_ctx *c, const char *file)
{
    struct fapi_sysinfo si;
    struct nk_fileinfo fi;
    unsigned long img, at;
    unsigned h, r, a, i;
    cbx_close(c);
    h = DosOpen(file);
    if (FAPI_FAILED(h))
        return CB_NOFILE;
    r = CB_BAD;
    if (nk2(NK_FILEINFO, h, &fi) || fi.size_hi || fi.size_lo > 0x400000 ||
        nk5(NK_READ, h, NK_U(&c->head), sizeof c->head, 0, 0) < CODEC_HEADMIN ||
        memcmp(c->head.magic, "ATCD", 4) || c->head.abi >> 8 != CODEC_ABI >> 8 ||
        c->head.size < CODEC_HEADMIN || c->head.stack > 0xF000 ||
        (!c->head.outmax && !(c->head.flags & CF_VIDEO)) || c->head.outmax > 0x10000 ||
        c->head.inmin > 0x7000 || c->head.work > 0x2000000)
        goto out;
    if (c->head.size < CODEC_HEADMIN + 4 || c->head.image < fi.size_lo)
        c->head.image = fi.size_lo;
    img = c->head.image;
    if (img > 0x400000)
        goto out;
    c->wlen = c->head.work;
    if (c->head.size >= CODEC_HEADPIX && c->head.wpix)
        c->wlen += muldiv(c->pix ? c->pix : 720UL * 576, c->head.wpix, 1);
    if (c->wlen > 0x17F00000)
        c->wlen = 0x17F00000;
    if (FAPI_FAILED(DosSysInfo(&si)))
        goto out;
    r = CB_NOFPU;
    if ((c->head.flags & CF_FPU) && si.fpu < 2)
        goto out;
    c->sse = si.fpu > 2;
    r = CB_NOMEM;
    /* Aufteilung wie in der 6.x: Block, Stapel, Eingabe, Ton, Arbeitsspeicher */
    at = (CODEC_BASE + img + 0xFFFF) & 0xFFFF0000;
    c->in = at + 0x10000;
    c->pcm = at + 0x20000;
    c->work = at + 0x30000;
    c->inlen = CB_INLEN;
    if (c->head.inmin > CB_INLEN / 2)
        c->inlen = c->head.inmin * 2;
    c->wlen = room(c->wlen, c->head.work);
    for (i = 0; i < NBLK && used >> i & 1; i++)
        ;
    if (i == NBLK || (!c->wlen && c->head.work))
        goto out;
    a = DosAllocMem(c->work + c->wlen - CODEC_BASE + 4096);
    if (FAPI_FAILED(a))
        goto out;
    c->base = a - CODEC_BASE;
    if (!window(i, c->base)) {
        DosFreeMem(a);
        goto out;
    }
    used |= (uint16_t)(1u << i);
    c->csel = (LDT0 + i * 2) << 3 | 7;
    c->dsel = c->csel + 8;
    c->req = (struct codec_req *)&c->room;
    memset(&c->room, 0, sizeof c->room);
    c->insel = c->base + c->in;
    c->pcmsel = c->base + c->pcm;
    c->entry = c->head.entry;
    c->esp = at + 0xFFF0;
    c->arg = cbx_ptr(c, c->req);
    r = CB_BAD;
    if (nk5(NK_READ, h, a, fi.size_lo, 0, 0) == (int32_t)fi.size_lo)
        r = CB_OK;
    else
        cbx_close(c);
out:
    DosClose(h);
    return r;
}

void cbx_close(struct cb_ctx *c)
{
    static const uint32_t none[4];
    unsigned i = (c->csel >> 3) - LDT0;
    if (!c->dsel)
        return;
    nk4(NK_VCPU, NKVC_LDT, i + LDT0, 2, none);
    used &= (uint16_t)~(1u << i / 2);
    DosFreeMem(c->base + CODEC_BASE);
    c->insel = c->pcmsel = c->dsel = 0;
}

int cbx_run(struct cb_ctx *c, unsigned fn)
{
    c->req->fn = fn;
    return cb_far(c);
}

unsigned cbx_start(struct cb_ctx *c, unsigned opt, unsigned long format, unsigned long rate,
                   unsigned chans, unsigned off, unsigned len)
{
    c->req->work = (cod_ptr)c->work;
    c->req->in = (cod_ptr)(c->in + off);
    c->req->inlen = len;
    c->req->out = (cod_ptr)c->pcm;
    c->req->opt = opt;
    c->req->format = format;
    c->req->rate = rate;
    c->req->chans = chans;
    if (cbx_run(c, CX_OPEN) == CR_OK)
        return CB_OK;
    cbx_close(c);
    return CB_FORMAT;
}

/* --- Dateileser ----------------------------------------------------------------- */

#define READERS(x) x(mp4, MP4) x(mkv, MKV) x(asf, ASF) x(ogv, OGV) x(audio, AUDIO) x(ts, TS) \
    x(mpeg, MPEG) x(flv, FLV) x(mxf, MXF) x(rm, RM) x(apempc, APEMPC) x(avi, AVI)
#define PROTO(f, n) short rdr_##f(struct rdr_req *r);
READERS(PROTO)
static const struct { char name[12]; RDFN fn; } readers[] = {
#define ENTRY(f, n) { #n ".RDR", rdr_##f },
    READERS(ENTRY)
};

unsigned cs_rdload(struct cs_rdr *d, const char *path, struct rdr_info *ri)
{
    struct rdr_req rq;
    const char *p, *n = path;
    unsigned i, k;
    d->mod = 0;
    for (p = path; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            n = p + 1;
    for (i = 0; i < sizeof readers / sizeof *readers; i++) {
        for (k = 0; n[k] && lib_up(n[k]) == readers[i].name[k]; k++)
            ;
        if (n[k] || readers[i].name[k])
            continue;
        memset(&rq, 0, sizeof rq);
        rq.size = sizeof rq;
        rq.fn = RD_INFO;
        rq.buf = (unsigned char *)ri;
        rq.bufsize = sizeof *ri;
        d->fn = readers[i].fn;
        if (d->fn(&rq) != RDR_OK)
            break;
        d->mod = i + 1;
        return 0;
    }
    return CS_NORDR;
}
void cs_rdfree(struct cs_rdr *d) { d->mod = 0; }
