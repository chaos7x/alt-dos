/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - Protokoll des Kernels (DMESG, KTEXT4), bis 6.7 in kernel.c.
 *
 * Alles, was der Kernel auf dem Bildschirm meldet, dazu Zeilen nur fuers
 * Protokoll (klf, DH_KLOG der Treiber), mit Zeit und Stufe wie printk von
 * Linux in einem Ring. Zeit in Sekunden seit dem Start, zwei Stellen: der
 * Takt hat 10 ms. Beginnt eine Zeile mit "<n>", ist n ihre Stufe (wie
 * Linux; auch allein als Text vor der eigentlichen Meldung).
 *
 * Der Ring waechst mit dem Speicher: 8 KB, ab 8 MB 16 KB, ab 32 MB 32 KB.
 */
#include "kern.h"
#include "mem.h"
#include "ifs.h"
#include "gpt.h"
#include "../include/fapi_abi.h"
#include "../include/drv.h"
#include "task.h"
#include "klog.h"
#include "../build/version.h"
#include "k2.h"                         /* KTEXT4, k2.h zuletzt           */
#include <stdarg.h>

unsigned klog_head, klog_len;           /* naechste Stelle, belegt        */
unsigned klog_sz = KLOG_SIZE;
static unsigned klog_seq;               /* alle Bytes je, mod 64 K (DMESG -w) */
unsigned char klog_mid;                 /* mitten in einer Zeile          */
unsigned char klog_lvl = KL_INFO;

static void kl_put(char c)
{
    char __far *r = MK_FP(subst_sel, 0);
    r[klog_head] = c;
    klog_head = (klog_head + 1) & (klog_sz - 1);
    klog_seq++;
    if (klog_len < klog_sz)
        klog_len++;
}

/* v / dv, Rest nach *r - ohne __U4D */
static unsigned long ldiv(unsigned long v, unsigned dv, unsigned *r)
{
    unsigned hi = (unsigned)(v >> 16), lo = (unsigned)v, qh = hi / dv, ql = 0, rm = hi % dv;
    _asm {
        mov dx, rm
        mov ax, lo
        mov cx, dv
        div cx
        mov ql, ax
        mov rm, dx
    }
    *r = rm;
    return ((unsigned long)qh << 16) | ql;
}

/* Ziffern von v rueckwaerts nach b -> Anzahl */
static unsigned digits(char *b, unsigned long v, unsigned hex)
{
    unsigned n = 0, r;
    do {
        if (hex) {
            r = (unsigned)v & 15;
            v >>= 4;
        } else
            v = ldiv(v, 10, &r);
        b[n++] = (char)(r < 10 ? '0' + r : 'a' + r - 10);
    } while (v);
    return n;
}

static void stamp(void)                 /* "[   12.34] "                  */
{
    char b[12];
    unsigned n, k, cs;
    unsigned long s = ldiv(get_ticks(), 100, &cs);
    kl_put(klog_lvl == KL_INFO ? '[' : (char)(0x10 | (klog_lvl & 7)));
    n = digits(b, s, 0);
    for (k = n; k < 5; k++)
        kl_put(' ');
    while (n)
        kl_put(b[--n]);
    kl_put('.');
    kl_put((char)('0' + cs / 10));
    kl_put((char)('0' + cs % 10));
    kl_put(']');
    kl_put(' ');
}

static void kl_ch(char c)
{
    if (!subst_sel || c == '\r')
        return;
    if (c == '\n') {
        kl_put('\r');
        if (klog_mid)
            klog_lvl = KL_INFO;
        klog_mid = 0;
    } else if (!klog_mid) {
        stamp();
        klog_mid = 1;
    }
    kl_put(c);
}

void __far klog(unsigned sel, unsigned off, unsigned n)
{
    const char __far *s = MK_FP(sel, off);
    if (!klog_mid && n >= 3 && s[0] == '<' && s[1] >= '0' && s[1] <= '7' && s[2] == '>') {
        klog_lvl = (unsigned char)(s[1] - '0');
        s += 3;
        n -= 3;
    }
    while (n--)
        kl_ch(*s++);
}

/* FAPI_KLOG: ab Stelle pos (von der aeltesten) bis len Bytes kopieren */
unsigned __far klog_read(unsigned usel, unsigned buf, unsigned len, unsigned pos)
{
    unsigned st, k, n = 0;
    if (!len) {
        if (pos == KLOG_SEQ)
            return klog_seq;
        if (pos == 0xFFFF)
            klog_len = klog_mid = 0;
        return klog_len;
    }
    if (pos >= klog_len)
        return 0;
    if (len > klog_len - pos)
        len = klog_len - pos;
    st = (klog_head - klog_len + pos) & (klog_sz - 1);
    while (n < len) {                   /* hoechstens zwei Stuecke       */
        k = klog_sz - st;
        if (k > len - n)
            k = len - n;
        far_copy(usel, buf + n, subst_sel, st, k);
        n += k;
        st = (st + k) & (klog_sz - 1);
    }
    return n;
}

/* eine Zeile (oder ein Stueck davon) nur ins Protokoll */
void __far klf(unsigned lvl, const char __far *f, ...)
{
    va_list ap;
    char b[12], pad;
    const char __far *s;
    unsigned w, n, lng;
    unsigned long v;
    if (!klog_mid)
        klog_lvl = (unsigned char)lvl;
    va_start(ap, f);
    for (; *f; f++) {
        if (*f != '%') {
            kl_ch(*f);
            continue;
        }
        f++;
        pad = ' ';
        if (*f == '0') { pad = '0'; f++; }
        for (w = 0; *f >= '0' && *f <= '9'; f++)
            w = w * 10 + (unsigned)(*f - '0');
        lng = 0;
        if (*f == 'l') { lng = 1; f++; }
        if (*f == 's' || *f == 'S') {
            if (*f == 's')
                s = (const char __far *)MK_FP(KDATA, (unsigned)va_arg(ap, const char *));
            else
                s = va_arg(ap, const char __far *);
            while (*s)
                kl_ch(*s++);
            continue;
        }
        if (*f == 'c') {
            kl_ch((char)va_arg(ap, int));
            continue;
        }
        if (*f != 'u' && *f != 'x') {
            kl_ch(*f);
            continue;
        }
        v = lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
        for (n = digits(b, v, *f == 'x'); w > n; w--)
            kl_ch(pad);
        while (n)
            kl_ch(b[--n]);
    }
    va_end(ap);
}

/* Auftrag an Treiber d endete mit Fehler (kernel.c drv_request): Geraet,
   Sektor, Richtung. Hoechstens 10 Zeilen in 5 Sekunden wie bei Linux,
   danach nur die Zahl der unterdrueckten. */
void __far klog_disk(int d, struct drv_req *r)
{
    static unsigned long t0;
    static unsigned n, lost;
    unsigned long now = get_ticks();
    int b;
    if ((r->cmd != DRV_READ && r->cmd != DRV_WRITE) || r->status == DRV_OK ||
        r->status == DRV_ERR_NOTREADY || r->status == DRV_ERR_CHANGED)
        return;                         /* kein Medium, gewechselt: normal */
    if (now - t0 >= 500) {
        if (lost)
            KL(KL_WARN, "I/O error: %u callbacks suppressed\n", lost);
        t0 = now;
        n = lost = 0;
    }
    if (n >= 10) {
        lost++;
        return;
    }
    n++;
    for (b = 0; b < nblk && (blk[b].drv != d || blk[b].unit != r->unit); b++)
        ;
    KL(KL_ERR, "I/O error, dev blk%u (%s unit %u), sector %lu op %c", b, drv[d].name,
       r->unit, r->lba, r->cmd == DRV_READ ? 'R' : 'W');
    KL(KL_ERR, " count %u status %u\n", r->count, r->status);
}

/* ---- beim Start (ITEXT, docs/INIT-SEGMENT.md) ----------------------------- */
#pragma code_seg("ITEXT", "CODE")
/* Texte in IDATA: gehen mit dem Startcode wieder weg */
#define KI(lvl, s, ...) do { static const char __based(__segname("IDATA")) f_[] = s; \
                             klf(lvl, f_, __VA_ARGS__); } while (0)

static const char __based(__segname("IDATA")) nl[] = "\n";
extern unsigned char bios_date[9], cpu_386;
extern unsigned short fpu_ok;

void __far klog_init(void)
{
    unsigned long kb = mem_ram_kb();
    klog_sz = kb >= 32000UL ? 32768u : kb >= 8000UL ? 16384u : KLOG_SIZE;
    subst_sel = kseg_alloc(klog_sz);
    if (!subst_sel) {
        klog_sz = KLOG_SIZE;
        subst_sel = kseg_alloc(klog_sz);
    }
}

#ifdef CPU386
/* CPUID, Blatt q[0] -> q[0..3]; 0 = gibt es nicht (ID-Bit in EFLAGS) */
static unsigned cpuid(unsigned long *q)
{
    unsigned ok = 0;
    _asm {
        pushad
        mov     si, q
        pushfd
        pop     eax
        mov     ecx, eax
        xor     eax, 200000h
        push    eax
        popfd
        pushfd
        pop     eax
        push    ecx
        popfd
        xor     eax, ecx
        test    eax, 200000h
        jz      kein
        mov     eax, [si]
        db      0Fh, 0A2h
        mov     [si], eax
        mov     [si+4], ebx
        mov     [si+8], ecx
        mov     [si+12], edx
        mov     ok, 1
    kein:
        popad
    }
    return ok;
}
#endif

extern unsigned char pci_bsz[][6];      /* bus.c: Groesse je BAR, 2^n     */
static void kl_nl(void)
{
    klf(KL_INFO, nl);
}

void __far sse_init(unsigned long feat);
static void cpu_line(void)
{
#ifdef CPU386
    unsigned long q[4];
    char v[13];
    unsigned i, a;
    q[0] = 0;
    if (cpu_486 && cpuid(q)) {
        for (i = 0; i < 4; i++) {       /* EBX, EDX, ECX                  */
            v[i] = ((char *)&q[1])[i];
            v[i + 4] = ((char *)&q[3])[i];
            v[i + 8] = ((char *)&q[2])[i];
        }
        v[12] = 0;
        q[0] = 1;
        cpuid(q);
        a = (unsigned)q[0];
        sse_init(q[3]);
        KI(KL_INFO, "CPU0: %s family %u model %u stepping %u", v, (a >> 8) & 15, (a >> 4) & 15, a & 15);
    } else
#endif
        KI(KL_INFO, "CPU0: 80%u86", cpu_486 ? 4 : cpu_386 ? 3 : 2);
    if (fpu_ok) KI(KL_INFO, ", FPU%c", '\n'); else KI(KL_INFO, ", no FPU%c", '\n');
}

void __far klog_boot(void)
{
    unsigned i;
    KI(KL_NOTICE, "AT-DOS version " ATDOS_VER " (" ATDOS_REV ") #" ATDOS_BUILD " " ATDOS_DATE "%c", '\n');
    if (!e820_n)
        KI(KL_INFO, "BIOS-e801: %u kB conventional, %lu kB total\n", mem_conv_kb, mem_ram_kb());
    for (i = 0; i < e820_n && i < E820_MAX; i++) {
        struct e820 *e = &e820_map[i];
        unsigned long lo = e->base_lo + e->len_lo - 1;
        if (!e->len_lo && !e->len_hi)
            continue;
        KI(KL_INFO, "BIOS-e820: [mem 0x%08lx%08lx-0x%08lx%08lx] ", e->base_hi, e->base_lo,
           e->base_hi + e->len_hi + (lo < e->base_lo) - (e->len_lo ? 0 : 1), lo);
        if (e->type == 1) KI(KL_INFO, "usable%c", '\n');
        else if (e->type == 3) KI(KL_INFO, "ACPI data%c", '\n');
        else if (e->type == 4) KI(KL_INFO, "ACPI NVS%c", '\n');
        else KI(KL_INFO, "reserved%c", '\n');
    }
    cpu_line();
    KI(KL_INFO, "Memory: %luK/%luK available (%uK kernel data)\n", mem_free_kb(), mem_ram_kb(),
       kdata_size >> 10);
    for (i = 0; bios_date[i] >= ' ' && i < 8; i++)
        ;
    if (i == 8)
        KI(KL_INFO, "DMI: BIOS date %s\n", bios_date);
    KI(KL_DEBUG, "printk: log buffer data size: %u bytes\n", klog_sz);
}

/* je PCI-Geraet eine Zeile, mit grossem Ring auch die BARs */
void __far klog_pci(void)
{
    struct fapi_pcidev p;
    unsigned i, b, sz;
    unsigned long v;
    for (i = 0; !pci_info(i, &p); i++) {
        KI(KL_INFO, "pci 0000:%02x:%02x.%u: [%04x:%04x]", p.loc >> 8, (p.loc >> 3) & 31, p.loc & 7,
           p.vendor, p.device);
        KI(KL_INFO, " class 0x%02x%02x%02x", p.cls, p.sub, p.progif);
        if (p.irq && p.irq < 16)
            KI(KL_INFO, " irq %u", p.irq);
        kl_nl();
        for (b = 0; b < 6 && klog_sz > KLOG_SIZE; b++) {
            if (!(sz = pci_bsz[i][b]))
                continue;
            v = pci_read(p.loc, 0x10 + (b << 2));
            KI(KL_INFO, "pci 0000:%02x:%02x.%u: reg 0x%02x: ", p.loc >> 8, (p.loc >> 3) & 31,
               p.loc & 7, 0x10 + (b << 2));
            if (v & 1)
                KI(KL_INFO, "[io 0x%04lx-0x%04lx]\n", v & 0xFFFC, (v & 0xFFFC) + (1UL << sz) - 1);
            else {
                KI(KL_INFO, "[mem 0x%08lx-0x%08lx", v & 0xFFFFFFF0UL,
                   (v & 0xFFFFFFF0UL) + ((1UL << sz) - 1));
                if (v & 8) KI(KL_INFO, " pref]%c", '\n'); else KI(KL_INFO, "]%c", '\n');
                if ((v & 6) == 4)
                    b++;
            }
        }
    }
}

/* am Ende von CONFIG.SYS: Platten, Partitionen, Laufwerke */
void __far klog_vols(void)
{
    int b, d;
    for (b = 0; b < nblk; b++) {
        if (!blk[b].bsize || blk[b].drv < 0)
            continue;
        KI(KL_NOTICE, "blk%u: %s unit %u", b, drv[blk[b].drv].name, blk[b].unit);
        if (blk[b].blocks < 0xFFFFFFF0UL)
            KI(KL_NOTICE, ", %lu %u-byte logical blocks: (%lu MB)", blk[b].blocks,
               blk[b].bsize, blk[b].blocks >> (blk[b].bsize == 2048 ? 9 : 11));
        if (blk[b].rem)
            KI(KL_NOTICE, " removable%c", '\n');
        else
            kl_nl();
    }
    for (d = 0; d < NDRIVE; d++) {
        struct volume *v = &vol[d];
        if (!v->used || v->blk < 0 || !v->drv)
            continue;
        KI(KL_INFO, "%c: blk%u", 'A' + d, v->blk);
        if (v->part)
            KI(KL_INFO, "p%u", IS_GPTPART(v->part) ? v->part - GPT_PART + 1 : v->part);
        KI(KL_INFO, " %s, sector %lu", v->drv == &mod_driver ? drv[v->mod].name : v->fat16 == 2 ? "FAT32" : v->fat16 ? "FAT16" : "FAT12", v->start);
        if (v->was_dirty)
            KI(KL_INFO, ", not cleanly unmounted%c", '\n');
        else
            kl_nl();
    }
}
