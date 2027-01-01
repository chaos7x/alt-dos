/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - PROCFS, zweiter Teil (PTEXT, PROCFS.BIN): Adressraum
 * (IOMEM, IOPORTS), PCI, USB, serielle Anschluesse, Ton, IPC, SYS, Netz und
 * weitere Angaben je Prozess. Namen, Spalten und Reihenfolge nach /proc von
 * Linux (eigener Code); nur, wozu AT-DOS die Werte hat - fehlt einer, den
 * das Format verlangt, steht dort 0.
 */
#include "procfs.h"
#include "vioint.h"
#include "ipctab.h"
#include "../include/usbddi.h"
#include "../include/net.h"
#include "../build/version.h"

extern unsigned char pci_bsz[][6];      /* bus.c: Groesse je BAR, 2^n     */
extern char protshell[];

static const char KS yes[] = "yes";
static const char KS no[] = "no";
static const char KS okay[] = "okay";
static const char KS dead[] = "dead";
static const char KS tcp[] = "TCP";
static const char KS udp[] = "UDP";

/* ---- IOMEM, IOPORTS ------------------------------------------------------ */
/* Bereiche sammeln (kst.rsc), dann nach Adresse und verschachtelt zeigen */
#define RK_TXT  0                       /* off = Text                     */
#define RK_DRV  1                       /* no = Treiber                   */
#define RK_PCI  2                       /* off = Ort (loc)                */
#define RK_BUS  3                       /* no = Bus hinter einer Bruecke  */
#define RK_DONE 0x80
static unsigned nrsc;
static void add(unsigned long a, unsigned long len, unsigned kind, unsigned no, unsigned off)
{
    struct krsc __far *r = &K->rsc[nrsc];
    if (!len || nrsc >= NKRSC)
        return;
    r->a = a;
    r->e = a + len - 1;
    if (r->e < a)
        r->e = 0xFFFFFFFFUL;
    r->kind = (unsigned char)kind;
    r->no = (unsigned char)no;
    r->off = off;
    nrsc++;
}
#define AT(n, a, l) do { static const char KS f_[] = n; add(a, l, RK_TXT, 0, (unsigned)f_); } while (0)

static void show(int io)
{
    unsigned long st[8];
    unsigned i, b, n, dep = 0;
    for (n = 0; n < nrsc && !full(); n++) {
        struct krsc __far *r, __far *q = 0;
        for (i = 0; i < nrsc; i++) {    /* kleinster Anfang, dann groesster */
            r = &K->rsc[i];
            if (!(r->kind & RK_DONE) &&
                (!q || r->a < q->a || (r->a == q->a && r->e > q->e)))
                q = r;
        }
        while (dep && st[dep - 1] < q->e)
            dep--;
        for (b = 0; b < dep; b++)
            P0("  ");
        if (io)
            PF("%04lx-%04lx : ", q->a, q->e);
        else
            PF("%08lx-%08lx : ", q->a, q->e);
        if (q->kind == RK_TXT)
            PF("%S\n", CSP(q->off));
        else if (q->kind == RK_DRV)
            PF("%s\n", drv[q->no].name);
        else if (q->kind == RK_BUS)
            PF("PCI Bus 0000:%02x\n", q->no);
        else
            PF("0000:%02x:%02x.%u\n", q->off >> 8, (q->off >> 3) & 31, q->off & 7);
        if (dep < 8)
            st[dep++] = q->e;
        q->kind |= RK_DONE;
    }
}

static void pcirsc(int io)              /* BARs und Fenster der Bruecken  */
{
    struct fapi_pcidev p;
    unsigned i, b;
    unsigned long v, w;
    for (i = 0; !pci_info(i, &p); i++) {
        unsigned cmd = (unsigned)pci_read(p.loc, 4);
        for (b = 0; b < 6; b++) {
            if (!pci_bsz[i][b])
                continue;
            v = pci_read(p.loc, 0x10 + (b << 2));
            if ((int)(v & 1) != io || !(cmd & (io ? 1 : 2)))
                continue;
            v &= io ? 0xFFFCUL : 0xFFFFFFF0UL;
            if (v)
                add(v, 1UL << pci_bsz[i][b], RK_PCI, 0, p.loc);
            if (!io && (pci_read(p.loc, 0x10 + (b << 2)) & 6) == 4)
                b++;
        }
        if (p.cls != 6 || p.sub != 4)
            continue;
        b = (unsigned)(pci_read(p.loc, 0x18) >> 8) & 0xFF;      /* Bus dahinter */
        if (io) {
            v = pci_read(p.loc, 0x1C);
            w = (v & 0xF000) | 0xFFF;
            v = (v & 0xF0) << 8;
            if (w > v && (cmd & 1))
                add(v, w - v + 1, RK_BUS, b, 0);
            continue;
        }
        v = pci_read(p.loc, 0x20);      /* Speicher, vorausladbar         */
        w = (v & 0xFFF00000UL) | 0xFFFFF;
        v = (v & 0xFFF0) << 16;
        if (w > v && (cmd & 2))
            add(v, w - v + 1, RK_BUS, b, 0);
        v = pci_read(p.loc, 0x24);
        w = (v & 0xFFF00000UL) | 0xFFFFF;
        v = (v & 0xFFF0) << 16;
        if (w > v && (cmd & 2))
            add(v, w - v + 1, RK_BUS, b, 0);
    }
}

/* ROMs von Karten: Kennung 55AAh an 2-KB-Grenzen, Laenge in 512 Byte,
   Pruefsumme 0 (sonst haelt man Text im BIOS fuer ein ROM) */
static void roms(void)
{
    static const char KS vid[] = "Video ROM";
    static const char KS adp[] = "Adapter ROM";
    unsigned short w[8];
    unsigned long a;
    unsigned n, i;
    unsigned char sum;
    unsigned char __far *p = MK_FP(SCRATCH, 0);
    for (a = 0xC0000UL; a < 0xF0000UL; ) {
        win_save(w);
        scratch_map(a, 0x7FFF);
        n = p[0] == 0x55 && p[1] == 0xAA && p[2] <= 64 ? (unsigned)p[2] << 9 : 0;
        for (i = 0, sum = 0; i < n; i++)
            sum += p[i];
        win_restore(w);
        if (n && !sum)
            add(a, n, RK_TXT, 0, a == 0xC0000UL ? (unsigned)vid : (unsigned)adp);
        else
            n = 0;
        a += n ? (n + 2047) & ~2047u : 2048;
    }
}

void g_iomem(void)
{
    unsigned i, ty, st, ln;
    int d;
    nrsc = 0;
    for (i = 0; i < e820_n && i < E820_MAX; i++) {
        struct e820 *e = &e820_map[i];
        if (e->base_hi || (!e->len_lo && !e->len_hi))
            continue;                   /* ab 4 GB: unten                  */
        if (e->type == 1) AT("System RAM", e->base_lo, e->len_hi ? 0xFFFFFFFFUL : e->len_lo);
        else if (e->type == 3) AT("ACPI Tables", e->base_lo, e->len_lo);
        else if (e->type == 4) AT("ACPI Non-volatile Storage", e->base_lo, e->len_lo);
        else if (e->type == 5) AT("Unusable memory", e->base_lo, e->len_lo);
        else AT("Reserved", e->base_lo, e->len_lo);
    }
    if (!e820_n) {                      /* Rechner ohne E820h             */
        AT("System RAM", 0UL, (unsigned long)mem_conv_kb << 10);
        AT("System RAM", 0x100000UL, PG_LIN(mem_top_pg()) - 0x100000UL);
    }
    AT("Video RAM area", 0xA0000UL, 0x20000UL);
    roms();
    AT("System ROM", 0xF0000UL, 0x10000UL);
    pcirsc(0);
    AT("DMA buffer, FAT cache", DMABUF_LIN, 4096UL);
    AT("Kernel code 1", KCODE_LIN, kcode_size);
    AT("Kernel code 2", KCODE2_LIN, kcode2_size);
    if (k3_on) {                        /* nur mit Box (boxcode.c)        */
        AT("Kernel code 3 (DOS-Box)", PG_LIN(k3_pg), kcode3_size);
        AT("Kernel code 6 (DOS-Box)", PG_LIN(k6_pg), kcode6_size);
    }
    AT("Kernel code 4", KCODE4_LIN, kcode4_size);
    AT("Kernel code 5", KCODE5_LIN, kcode5_size);
    AT("Kernel data", KDATA_LIN, kdata_size);
    AT("PROCFS", dbase(KPROCFS_IDX), (unsigned long)gdt[KPROCFS_IDX].limit + 1);
    for (d = 0; d < NDRV; d++)          /* Treiber: Code und Daten        */
        if (drv[d].used) {
            struct desc *c = &gdt[DRVC_IDX(d)];
            add(dbase(DRVC_IDX(d)), (unsigned long)c->limit + 1, RK_DRV, d, 0);
            if (dbase(DRVC_IDX(d) + 1) != dbase(DRVC_IDX(d)))
                add(dbase(DRVC_IDX(d) + 1), (unsigned long)c[1].limit + 1, RK_DRV, d, 0);
        }
    for (i = 0; (d = res_get(i, &ty, &st, &ln)) >= 0; i++)
        if (ty == RES_MEM && d < NDRV)  /* Speicherfenster unter 1 MB     */
            add((unsigned long)st << 4, (unsigned long)ln << 4, RK_DRV, d, 0);
    show(0);
    for (i = 0; i < e820_n && i < E820_MAX; i++) {
        struct e820 *e = &e820_map[i];
        unsigned long lo = e->base_lo + e->len_lo - 1, hi;
        if (!e->base_hi || (!e->len_lo && !e->len_hi))
            continue;
        hi = e->base_hi + e->len_hi + (e->len_lo ? lo < e->base_lo : -(long)(e->base_lo == 0));
        PF("%lx%08lx-%lx%08lx : ", e->base_hi, e->base_lo, hi, lo);
        if (e->type == 1) P0("System RAM\n"); else P0("Reserved\n");
    }
}

void g_ioports(void)
{
    unsigned i, ty, st, ln;
    int d;
    nrsc = 0;
    AT("dma1", 0x00UL, 0x20UL);         /* fest auf jedem PC/AT           */
    AT("pic1", 0x20UL, 2UL);
    AT("timer0", 0x40UL, 4UL);
    AT("keyboard", 0x60UL, 1UL);
    AT("keyboard", 0x64UL, 1UL);
    AT("rtc0", 0x70UL, 2UL);
    AT("dma page reg", 0x80UL, 0x10UL);
    AT("pic2", 0xA0UL, 2UL);
    AT("dma2", 0xC0UL, 0x20UL);
    AT("fpu", 0xF0UL, 0x10UL);
    AT("vga+", 0x3C0UL, 0x20UL);
    if (blk[0].drv == -1 && nblk)
        AT("floppy", 0x3F0UL, 6UL);
    for (i = 0; i < 4; i++)
        AT("serial", bios_ports[i], bios_ports[i] ? 8UL : 0UL);
    for (; i < 7; i++)
        AT("parport", bios_ports[i], bios_ports[i] ? 3UL : 0UL);
    {
        struct fapi_pcidev p;
        if (!pci_info(0, &p))
            AT("PCI conf", 0xCF8UL, 8UL);
    }
    pcirsc(1);
    for (i = 0; (d = res_get(i, &ty, &st, &ln)) >= 0; i++)
        if (ty == RES_IO && d < NDRV)
            add(st, ln, RK_DRV, d, 0);
    show(1);
}

void g_dma(void)
{
    unsigned c, i, ty, st, ln;
    int d;
    for (c = 0; c < 8; c++) {
        if (c == 2 && nblk && blk[0].drv == -1) P0(" 2: floppy\n");
        if (c == 4) P0(" 4: cascade\n");
        for (i = 0; (d = res_get(i, &ty, &st, &ln)) >= 0; i++)
            if (ty == RES_DMA && st == c && d < NDRV)
                PF("%2u: %s\n", c, drv[d].name);
    }
}

/* ---- PCI ----------------------------------------------------------------- */
static void clsname(unsigned c, unsigned s)
{
    static const struct { unsigned char c, s; char n[24]; } KS t[] = {
        { 0, 1, "VGA compatible device" }, { 1, 0, "SCSI storage controller" },
        { 1, 1, "IDE interface" }, { 1, 2, "Floppy disk controller" },
        { 1, 4, "RAID bus controller" }, { 1, 6, "SATA controller" },
        { 1, 8, "NVMe controller" }, { 1, 0xFF, "Mass storage controller" },
        { 2, 0, "Ethernet controller" }, { 2, 1, "Token ring controller" },
        { 2, 0xFF, "Network controller" }, { 3, 0, "VGA compatible" },
        { 3, 0xFF, "Display controller" }, { 4, 1, "Multimedia audio" },
        { 4, 3, "Audio device" }, { 4, 0xFF, "Multimedia controller" },
        { 5, 0xFF, "Memory controller" }, { 6, 0, "Host bridge" },
        { 6, 1, "ISA bridge" }, { 6, 2, "EISA bridge" }, { 6, 4, "PCI bridge" },
        { 6, 7, "CardBus bridge" }, { 6, 0xFF, "Bridge" },
        { 7, 0, "Serial controller" }, { 7, 1, "Parallel controller" },
        { 7, 0xFF, "Communication controller" }, { 8, 0xFF, "System peripheral" },
        { 9, 0xFF, "Input device" }, { 12, 0, "FireWire (IEEE 1394)" },
        { 12, 3, "USB Controller" }, { 12, 5, "SMBus" }, { 12, 0xFF, "Serial bus controller" },
    };
    unsigned i;
    for (i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        if (t[i].c == c && (t[i].s == s || t[i].s == 0xFF)) {
            PF("%S", CSP(t[i].n));
            return;
        }
    P0("Class ");
    PF("%02x%02x", c, s);
}

void g_pci(void)                        /* wie /proc/pci bis Linux 2.4    */
{
    struct fapi_pcidev p;
    unsigned i, b, cmd;
    unsigned long v;
    P0("PCI devices found:\n");
    for (i = 0; !pci_info(i, &p) && !full(); i++) {
        PF("  Bus %2u, device %3u, function %2u:\n    ", p.loc >> 8, (p.loc >> 3) & 31, p.loc & 7);
        clsname(p.cls, p.sub);
        PF(": PCI device %04x:%04x (rev %u).\n", p.vendor, p.device,
           (unsigned)pci_read(p.loc, 8) & 0xFF);
        if ((pci_read(p.loc, 0x3C) & 0xFF00) && p.irq && p.irq < 16)
            PF("      IRQ %u.\n", p.irq);
        cmd = (unsigned)pci_read(p.loc, 4);
        if (cmd & 4)
            PF("      Master Capable.  Latency=%u.\n", (unsigned)(pci_read(p.loc, 0x0C) >> 8) & 0xFF);
        for (b = 0; b < 6; b++) {
            if (!pci_bsz[i][b])
                continue;
            v = pci_read(p.loc, 0x10 + (b << 2));
            if (v & 1) {
                v &= 0xFFFC;
                if (v)
                    PF("      I/O at 0x%lx [0x%lx].\n", v, v + (1UL << pci_bsz[i][b]) - 1);
            } else {
                cmd = (unsigned)v & 15;
                v &= 0xFFFFFFF0UL;
                if (!v)
                    continue;
                if (cmd & 8) P0("      Prefetchable "); else P0("      Non-prefetchable ");
                PF("%u bit memory at 0x%lx [0x%lx].\n", (cmd & 6) == 4 ? 64 : 32, v,
                   v + ((1UL << pci_bsz[i][b]) - 1));
                if ((cmd & 6) == 4)
                    b++;
            }
        }
    }
}

/* Ort, Kennung, IRQ, sechs BARs und ROM, ihre Groessen, Treiber */
void g_bpci(void)
{
    struct fapi_pcidev p;
    unsigned i, b;
    int d;
    for (i = 0; !pci_info(i, &p) && !full(); i++) {
        unsigned hd = (unsigned)(pci_read(p.loc, 0x0C) >> 16) & 0x7F;
        PF("%04x\t%04x%04x\t%x", p.loc, p.vendor, p.device, p.irq == 0xFF ? 0 : p.irq);
        for (b = 0; b < 6; b++)
            PF("\t%16lx", hd == 0 || b < 2 ? pci_read(p.loc, 0x10 + (b << 2)) : 0UL);
        PF("\t%16lx", hd == 0 ? pci_read(p.loc, 0x30) : 0UL);
        for (b = 0; b < 6; b++)
            PF("\t%16lx", pci_bsz[i][b] ? 1UL << pci_bsz[i][b] : 0UL);
        PF("\t%16lx\t", 0UL);
        for (d = 0; d < NDRV && di_sel; d++)
            if (drv[d].used && DI(d)->version && DI(d)->bus == DRVB_PCI && DI(d)->pci == p.loc) {
                PF("%s", drv[d].name);
                break;
            }
        P0("\n");
    }
}

/* ---- USB, Eingabe, Anschluesse, Ton, Grafik ------------------------------ */
void g_busb(void)                       /* je Schnittstelle P: und I:     */
{
    static const char KS nm[] = "USBD.SYS";
    struct fapi_devioctl io;
    struct usb_item u;
    unsigned i, k;
    for (i = 0; ; i++) {
        for (k = 0; (io.name[k] = nm[k]) != 0; k++)
            ;
        io.fn = UQ_LIST;
        io.len = sizeof(u);
        io.buf = (unsigned)&u;          /* SS = DS im Kernel              */
        u.index = i;
        if (dev_ioctl(KDATA, (unsigned)&io))
            break;
        PF("P:  Vendor=%04x ProdID=%04x\n", u.vid, u.pid);
        PF("I:%c Cls=%02x Sub=%02x Prot=%02x", u.owned ? '*' : ' ', u.cls, u.sub, u.proto);
        if (u.owned) P0("\n\n"); else P0(" Driver=(none)\n\n");
    }
}

void g_binp(void)
{
    int d;
    P0("N: Name=\"AT keyboard\"\nP: Phys=isa0060/serio0\nH: Handlers=kbd\n\n");
    for (d = 0; d < NDRV && di_sel; d++)
        if (drv[d].used && DI(d)->version && DI(d)->cls == DRVC_INPUT)
            PF("N: Name=\"%S\"\nH: Handlers=%s\n\n", (const char __far *)DI(d)->desc, drv[d].name);
}

void g_serial(void)                     /* COM1-4; COM5-9 kommen von Treibern */
{
    unsigned i;
    P0("serinfo:1.0 driver revision:\n");
    for (i = 0; i < 4; i++) {
        if (!bios_ports[i])
            continue;
        PF("%u: uart:", i);
        if (!cm[i].sel) P0("unknown");  /* erst beim Oeffnen erkannt      */
        else if (cm[i].fifo) P0("16550A");
        else P0("16450");
        PF(" port:%08X irq:%u", bios_ports[i], i & 1 ? 3 : 4);
        if (cm[i].opens && (cm[i].mcr & 3)) {
            P0(" ");
            if (cm[i].mcr & 2) P0("RTS");
            if ((cm[i].mcr & 3) == 3) P0("|");
            if (cm[i].mcr & 1) P0("DTR");
        }
        P0("\n");
    }
    for (i = 4; i < 9; i++)
        if (comx_ok(i))
            PF("%u: uart:driver\n", i);
}

static void drvline(int d)              /* Angaben aus DRV_INFO           */
{
    struct drv_info __far *q = DI(d);
    if (q->io) PF(" at 0x%x", q->io);
    if (q->irq) PF(", irq %u", q->irq);
    if (q->dma != 0xFF) PF(", dma %u", q->dma);
}

void g_cards(void)
{
    if (aud_drv < 0) {
        P0("--- no soundcards ---\n");
        return;
    }
    PF(" 0 [%-15s]: %s", drv[aud_drv].name, drv[aud_drv].name);
    if (di_sel && DI(aud_drv)->version) {
        PF(" - %S\n                      %S", (const char __far *)DI(aud_drv)->desc,
           (const char __far *)DI(aud_drv)->desc);
        drvline(aud_drv);
    }
    P0("\n");
}

void g_fb(void)
{
    if (gfx_drv >= 0 && di_sel && DI(gfx_drv)->version)
        PF("0 %S\n", (const char __far *)DI(gfx_drv)->desc);
}

void g_rtc(void)
{
    unsigned long st = rtc_stamp();
    unsigned d = (unsigned)(st >> 16), t = (unsigned)st, f, b;
    PF("rtc_time\t: %02u:%02u:%02u\n", t >> 11, (t >> 5) & 63, (t & 31) << 1);
    PF("rtc_date\t: %u-%02u-%02u\n", 1980 + (d >> 9), (d >> 5) & 15, d & 31);
    f = irq_off();
    outb(0x70, 0x0B);
    b = inb(0x71);
    irq_restore(f);
    PF("24hr\t\t: %S\n", b & 2 ? CSP(yes) : CSP(no));
    PF("BCD\t\t: %S\n", b & 4 ? CSP(no) : CSP(yes));
    f = irq_off();
    outb(0x70, 0x0D);
    b = inb(0x71);
    irq_restore(f);
    PF("batt_status\t: %S\n", b & 0x80 ? CSP(okay) : CSP(dead));
}

/* ---- Geraete, Partitionen, Start ------------------------------------------ */
void g_devices(void)
{
    int b;
    P0("Character devices:\n  3 con\n  6 lp\n  7 nul\n  8 com\n\nBlock devices:\n");
    for (b = 0; b < nblk; b++) {
        if (!blk[b].bsize)
            continue;
        PF("%3u ", b);
        if (blk[b].drv >= 0) PF("%s\n", drv[blk[b].drv].name);
        else if (blk[b].drv == -1) P0("fd\n");
        else if (blk[b].drv == DRV_LOOP) P0("loop\n");
        else if (blk[b].drv == DRV_BIOS) P0("bios\n");
        else P0("net, proc\n");
    }
}

void g_partitions(void)                 /* Bloecke zu 1 KB                */
{
    int b, d;
    P0("major minor  #blocks  name\n\n");
    for (b = 0; b < nblk; b++) {
        if (!blk[b].bsize || blk[b].drv == DRV_UFS || !blk[b].blocks ||
            blk[b].blocks > 0xFFFFFFF0UL)       /* CD ohne Scheibe        */
            continue;
        PF("%4u %7u %10lu blk%u\n", b, 0,
           blk[b].bsize == 2048 ? blk[b].blocks << 1 : blk[b].blocks >> 1, b);
        for (d = 0; d < NVOL; d++) {
            struct volume *v = &vol[d];
            unsigned p = v->part;
            if ((!v->present && !v->used) || v->blk != b || !p)
                continue;
            if (IS_GPTPART(p))
                p = p - GPT_PART + 1;
            PF("%4u %7u %10lu blk%up%u\n", b, p,
               (v->psize ? v->psize : v->sectors) >> 1, b, p);
        }
    }
}

void g_cmdline(void)                    /* womit gestartet wurde          */
{
    PF("BOOT_IMAGE=%c:\\ATDOS.SYS", 'A' + sys_drive);
    if (boot_f5) P0(" F5");
    if (boot_f8) P0(" F8");
    PF(" init=%s\n", protshell);
}

void g_apm(void)
{
    struct fapi_power q;
    if (apm_fapi(KDATA, PWR_QUERY, (unsigned)&q, sizeof(q)) || !q.ver)
        return;
    PF(ATDOS_VER " %u.%u 0x%02x 0x%02x 0x%02x 0xff ", q.ver >> 4, q.ver & 15,
       q.flags, q.ac, q.bat);
    PF("%d%% %d min\n", q.pct == 0xFF ? -1 : q.pct, q.bat_min == 0xFFFF ? -1 : (int)q.bat_min);
}

/* freie Bloecke je Groesse (2^n Seiten), aus der Belegungs-Bitmap */
void g_buddy(void)
{
    unsigned cnt[3][11];
    static const char KS zn[3][8] = { "DMA", "Normal", "HighMem" };
    pg_t p, e, top = mem_top_pg();
    unsigned z, o, m;
    unsigned char c;
#define BMB(p)  (*(unsigned char __far *)MK_FP(MEMMAP_SEL + ((unsigned)((p) >> 19) << 3), \
                                               (unsigned)((p) >> 3)))
    for (z = 0; z < 3; z++)
        for (o = 0; o < 11; o++)
            cnt[z][o] = 0;
    for (p = 0; p < top; ) {
        c = BMB(p);
        if (c == 0xFF) {
            p = (p | 7) + 1;
            continue;
        }
        if (c & (1 << ((unsigned)p & 7))) {
            p++;
            continue;
        }
        m = 1024;                       /* laengster Block, der hier passt */
        while (m > 1 && ((unsigned)p & (m - 1) || p + m > top))
            m >>= 1;
        for (e = p + 1; e < p + m; ) {
            if (!((unsigned)e & 7) && !BMB(e))
                e += 8;
            else if (BMB(e) & (1 << ((unsigned)e & 7)))
                break;
            else
                e++;
        }
        while (p + m > e)
            m >>= 1;
        for (o = 0; !(m & (1 << o)); o++)
            ;
        z = p < 4096 ? 0 : p < MEM_LOW_PG ? 1 : 2;
        cnt[z][o]++;
        p += m;
    }
    for (z = 0; z < 3; z++) {
        for (o = m = 0; o < 11; o++)
            m |= cnt[z][o];
        if (!m)
            continue;
        PF("Node 0, zone %8S ", CSP(zn[z]));
        for (o = 0; o < 11; o++)
            PF("%6u ", cnt[z][o]);
        P0("\n");
    }
}

#ifdef CPU386
static void rdmsr(unsigned n, unsigned long *q)
{
    _asm {
        pushad
        mov     si, q
        movzx   ecx, n
        db      0Fh, 32h
        mov     [si], eax
        mov     [si+4], edx
        popad
    }
}
#endif

void g_mtrr(void)                       /* ab Pentium Pro                 */
{
#ifdef CPU386
    static const char KS ty[7][16] = { "uncachable", "write-combining", "?", "?",
                                       "write-through", "write-protect", "write-back" };
    unsigned long q[4], b[2], m[2], sz;
    unsigned i, n;
    q[0] = 0;
    if (!cpu_486 || !cpuid(q) || !q[0])
        return;
    q[0] = 1;
    cpuid(q);
    if (!(q[3] & 0x1000) || !(q[3] & 0x20))     /* MTRR, MSR              */
        return;
    rdmsr(0xFE, q);
    n = (unsigned)q[0] & 0xFF;
    for (i = 0; i < n && i < 16; i++) {
        rdmsr(0x200 + (i << 1), b);
        rdmsr(0x201 + (i << 1), m);
        if (!(m[0] & 0x800))
            continue;                   /* unbenutzt                      */
        for (sz = 1; sz && !((m[0] >> 12) & sz); sz <<= 1)
            ;                           /* 4-KB-Seiten                    */
        PF("reg%02u: base=0x%01lx%08lx (%5luMB), ", i, b[1] & 15, b[0] & 0xFFFFF000UL,
           (b[0] >> 20) | (b[1] << 12));
        if (sz >= 256)
            PF("size=%5luMB", sz >> 8);
        else
            PF("size=%5luKB", sz << 2);
        PF(", count=1: %S\n", CSP(ty[((unsigned)b[0] & 0xFF) < 7 ? (unsigned)b[0] & 7 : 2]));
    }
#endif
}

/* ---- SYSVIPC, Pipes ------------------------------------------------------- */
void g_shm(void)
{
    unsigned i;
    P0("     shmid       size nattch name\n");
    for (i = 0; shr_sel && i < NSHR; i++)
        if (KSHR(i)->used)
            PF("%10u %10lu %6u %S\n", i, (unsigned long)KSHR(i)->limit + 1, KSHR(i)->refs,
               i < NSHRN ? (const char __far *)KSHR(i)->name : (const char __far *)"");
}

void g_sem(void)
{
    unsigned i, k, n;
    P0("     semid value owner opens name\n");
    for (i = 0; sem_sel && i < NSEM; i++) {
        struct ksem __far *s = KSEM(i);
        if (!s->used)
            continue;
        for (k = n = 0; k < NTASK; k++)
            n += s->opens[k];
        PF("%10u %5u %5d %5u %S\n", i, s->set, s->owner, n, (const char __far *)s->name);
    }
}

void g_msg(void)
{
    unsigned i;
    P0("     msqid  qnum owner name\n");
    for (i = 0; que_sel && i < NQUE; i++)
        if (KQUE(i)->used)
            PF("%10u %5u %5u %S\n", i, KQUE(i)->n, KQUE(i)->owner, (const char __far *)KQUE(i)->name);
}

void g_pipes(void)                      /* Named Pipes                    */
{
    unsigned i;
    P0("Nr Stand zum Diener zum Kunden Name\n");
    for (i = 0; np_sel && i < NNP; i++)
        if (KNP(i)->used)
            PF("%2u %5u %10u %10u %S\n", i, KNP(i)->state, KNP(i)->r[0].cnt, KNP(i)->r[1].cnt,
               (const char __far *)KNP(i)->name);
}

/* ---- SYS ------------------------------------------------------------------ */
void g_ostype(void) { P0("AT-DOS\n"); }
void g_osrel(void)  { P0(ATDOS_VER "\n"); }
void g_osver(void)  { P0("#" ATDOS_BUILD " " ATDOS_DATE "\n"); }
void g_pidmax(void) { PF("%u\n", ntask); }
void g_swappy(void) { PF("%u\n", swappiness); }
int w_swappy(unsigned v)                 /* segpg.c sa_soft                */
{
    if (v > 100)
        return IFS_DENIED;
    swappiness = (unsigned char)v;
    return 0;
}
void g_filemax(void) { PF("%u\n", nfiles); }
void g_shmmni(void) { PF("%u\n", NSHR); }
void g_msgmni(void) { PF("%u\n", NQUE); }
void g_shmmax(void) { PF("%lu\n", 65536UL); }

void g_filenr(void)
{
    unsigned i, n = 0;
    for (i = 0; i < nfiles; i++)
        if (files[i].refs)
            n++;
    PF("%u\t0\t%u\n", n, nfiles);
}

static int ifinfo(struct fapi_netif *n, unsigned i)     /* 1 = gibt es    */
{
    n->ifc = i;
    return !net_fapi(KDATA, NET_IFINFO, (unsigned)n, sizeof(*n));
}

static void hostdom(int dom)
{
    struct fapi_netif n;
    const char *s = dom ? n.domain : n.host;
    if (ifinfo(&n, 0) && *s) PF("%s\n", s);
    else P0("(none)\n");
}
void g_host(void)   { hostdom(0); }
void g_domain(void) { hostdom(1); }

/* ---- Netz ----------------------------------------------------------------- */
static int isv4(const unsigned char *a)         /* ::ffff:a.b.c.d         */
{
    unsigned i;
    for (i = 0; i < 10 && !a[i]; i++)
        ;
    return i == 10 && a[10] == 0xFF && a[11] == 0xFF;
}

void n_dev(void)
{
    struct fapi_netif n;
    unsigned i;
    P0("Inter-|   Receive                                                |  Transmit\n"
       " face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n");
    for (i = 0; ifinfo(&n, i); i++) {
        PF("  eth%u: %7lu %7lu %4lu %4lu    0     0          0         0 ", i,
           K->net[i & 3].rx, n.rx_ok, n.rx_err, n.rx_drop);
        PF("%8lu %7lu %4lu    0    0     0       0          0\n", K->net[i & 3].tx, n.tx_ok, n.tx_err);
    }
}

void n_inet(void)                       /* nur AT-DOS: alles lesbar       */
{
    struct fapi_netif n;
    unsigned i, k;
    for (i = 0; ifinfo(&n, i); i++) {
        PF("eth%u: %s  ", i, n.name);
        macaddr(n.mac);
        PF("  mtu %u  irq %u  io %x", n.mtu, n.irq, n.io);
        if (n.link & 1) PF("  up %u Mbit\n", n.link >> 8 == 255 ? 10000 : (n.link >> 8) * 10); else P0("  down\n");
        for (k = 0; k < n.naddr && k < NET_MAXADDR; k++) {
            P0("   inet ");
            ipaddr(n.addr[k].a);
            PF("/%u\n", isv4(n.addr[k].a) ? n.addr[k].plen - 96 : n.addr[k].plen);
        }
        if (isv4(n.gw4)) { P0("   gateway "); ipaddr(n.gw4); P0("\n"); }
        if (n.lease) { P0("   dhcp "); ipaddr(n.dhcp); PF(", lease %lu s\n", n.lease); }
    }
}

void n_inet6(void)
{
    struct fapi_netif n;
    unsigned i, k, b;
    for (i = 0; ifinfo(&n, i); i++)
        for (k = 0; k < n.naddr && k < NET_MAXADDR; k++) {
            if (isv4(n.addr[k].a))
                continue;
            for (b = 0; b < 16; b++)
                PF("%02x", n.addr[k].a[b]);
            PF(" %02x %02x %02x %02x     eth%u\n", i + 1, n.addr[k].plen,
               n.addr[k].kind == NA_LINK ? 0x20 : 0, n.addr[k].kind == NA_SLAAC ? 0 : 0x80, i);
        }
}

/* Adresse wie Linux: je 32 Bit als Zahl des Rechners (Intel: rueckwaerts) */
static void hexaddr(const unsigned char *a, unsigned from)
{
    unsigned i;
    for (i = from; i < 16; i += 4)
        PF("%02X%02X%02X%02X", a[i + 3], a[i + 2], a[i + 1], a[i]);
}

static int sock(struct fapi_sockinfo *s, unsigned i)
{
    s->idx = i;
    return !net_fapi(KDATA, NET_SOCKLIST, (unsigned)s, sizeof(*s));
}

static int tcpi(struct fapi_tcpinfo *q, unsigned i)     /* 1 = Verbindung */
{
    q->idx = i;
    q->state = 0;
    return !net_fapi(KDATA, NET_TCPINFO, (unsigned)q, sizeof(*q)) && q->state > 1;
}

static void sockhex(unsigned type, int v6)
{
    /* TS_* -> TCP-Zustand von Linux (1 verbunden ... 10 lauscht)         */
    static const unsigned char KS st[11] = { 7, 10, 2, 3, 1, 4, 5, 8, 11, 9, 6 };
    struct fapi_sockinfo s;
    struct fapi_tcpinfo q;
    unsigned i, n = 0, n1;
    if (v6) P0("  sl  local_address                         remote_address                       "
               " st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n");
    else P0("  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt"
            "   uid  timeout inode\n");
    for (i = 0; sock(&s, i); i++) {
        if (s.type != type || (s.family == AF_INET6 && !isv4(s.laddr)) != v6)
            continue;
        PF("%4u: ", n++);
        hexaddr(s.laddr, v6 ? 0 : 12);
        PF(":%04X ", s.lport);
        hexaddr(s.raddr, v6 ? 0 : 12);
        PF(":%04X %02X ", s.rport, type == SOCK_DGRAM ? 7 : s.state < 11 ? st[s.state] : 7);
        if (type == SOCK_DGRAM || !tcpi(&q, i)) {
            PF("%08lX:%08lX 00:00000000 00000000     0        0 %u\n",
               (unsigned long)s.sq, (unsigned long)s.rq, i + 1);
            continue;
        }
        /* Zeitgeber und Fristen in 1/100 s, hinten wie Linux: refcnt, Adresse,
           rto, ato, quick, cwnd (Segmente), ssthresh                     */
        PF("%08lX:%08lX %02X:%08lX %08lX     0        0 ", q.sq, q.rq, q.timer ? 1 : 0,
           (unsigned long)(q.timer / 10), (unsigned long)q.retries);
        PF("%u 1 %08x %u %u %u %lu %lu\n", i + 1, i, q.rto / 10, q.ackp ? 20 : 0, 0,
           ddiv(q.cwnd, q.mss ? q.mss : 1, &n1), ddiv(q.ssthresh, q.mss ? q.mss : 1, &n1));
    }
}
void n_tcp(void)  { sockhex(SOCK_STREAM, 0); }
void n_tcp6(void) { sockhex(SOCK_STREAM, 1); }
void n_udp(void)  { sockhex(SOCK_DGRAM, 0); }
void n_udp6(void) { sockhex(SOCK_DGRAM, 1); }

void n_sockets(void)                    /* nur AT-DOS: lesbar, mit Programm */
{
    struct fapi_sockinfo s;
    unsigned i;
    P0("Nr Art St RxQ   TxQ   Task Programm      Lokal -> Fern\n");
    for (i = 0; sock(&s, i); i++) {
        if (!s.type)
            continue;
        PF("%2u %S %2u %-5u %-5u %4u %-13s ", i, s.type == SOCK_STREAM ? CSP(tcp) : CSP(udp),
           s.state, s.rq, s.sq, s.task, s.prog);
        ipaddr(s.laddr);
        PF(":%u -> ", s.lport);
        ipaddr(s.raddr);
        PF(":%u\n", s.rport);
    }
}

/* ---- Zaehler des Stapels (SNMP, SNMP6, NETSTAT) ----------------------- */
static int nst(struct fapi_netstat *q)  /* 1 = da                         */
{
    unsigned i;
    for (i = 0; i < NST_N; i++)
        q->v[i] = 0;
    q->size = sizeof(*q);
    return !net_fapi(KDATA, NET_STATS, (unsigned)q, sizeof(*q));
}

void n_snmp(void)                       /* Felder wie Linux, was hier niemand
                                           zaehlt, ist 0                  */
{
    struct fapi_netstat q;
    struct fapi_sockinfo s;
    unsigned i, n = 0;
    unsigned long *v;
    if (!nst(&q))
        return;
    for (i = 0; sock(&s, i); i++)
        if (s.type == SOCK_STREAM && (s.state == 4 || s.state == 7))
            n++;
    v = q.v + NST_IP;
    P0("Ip: Forwarding DefaultTTL InReceives InHdrErrors InAddrErrors ForwDatagrams "
       "InUnknownProtos InDiscards InDelivers OutRequests OutDiscards OutNoRoutes "
       "ReasmTimeout ReasmReqds ReasmOKs ReasmFails FragOKs FragFails FragCreates\n");
    PF("Ip: 2 64 %lu %lu %lu 0 %lu %lu ", v[NST_IN], v[NST_HDRERR], v[NST_ADDRERR],
       v[NST_NOPROTO], q.v[NST_RXDROP]);
    PF("%lu %lu 0 %lu 10 %lu %lu %lu 0 0 0\n", v[NST_DELIVER], v[NST_OUT], v[NST_NOROUTE],
       v[NST_RASMREQ], v[NST_RASMOK], v[NST_RASMFAIL]);
    v = q.v + NST_ICMP;
    P0("Icmp: InMsgs InErrors InDestUnreachs InTimeExcds InEchos InEchoReps "
       "OutMsgs OutErrors OutDestUnreachs OutEchos OutEchoReps\n");
    PF("Icmp: %lu %lu %lu %lu %lu %lu ", v[NST_ICIN], v[NST_ICINERR], v[NST_ICINDEST],
       v[NST_ICINTIME], v[NST_ICINECHO], v[NST_ICINREP]);
    PF("%lu 0 0 %lu %lu\n", v[NST_ICOUT], v[NST_ICOUTECHO], v[NST_ICOUTREP]);
    v = q.v;
    P0("Tcp: RtoAlgorithm RtoMin RtoMax MaxConn ActiveOpens PassiveOpens AttemptFails "
       "EstabResets CurrEstab InSegs OutSegs RetransSegs InErrs OutRsts InCsumErrors\n");
    PF("Tcp: 1 200 60000 -1 %lu %lu %lu %lu %u ", v[NST_TCPACTIVE], v[NST_TCPPASSIVE],
       v[NST_TCPFAIL], v[NST_TCPRESET], n);
    PF("%lu %lu %lu %lu %lu 0\n", v[NST_TCPIN], v[NST_TCPOUT], v[NST_TCPRETRANS],
       v[NST_TCPINERR], v[NST_TCPOUTRST]);
    P0("Udp: InDatagrams NoPorts InErrors OutDatagrams RcvbufErrors SndbufErrors InCsumErrors\n");
    PF("Udp: %lu %lu %lu %lu %lu 0 0\n", v[NST_UDPIN] - v[NST_UDPNOPORT] - v[NST_UDPFULL],
       v[NST_UDPNOPORT], v[NST_UDPINERR] + v[NST_UDPFULL], v[NST_UDPOUT], v[NST_UDPFULL]);
}

void n_snmp6(void)
{
    static const char KS nm[19][22] = {
        "Ip6InReceives", "Ip6InHdrErrors", "Ip6InAddrErrors", "Ip6InUnknownProtos",
        "Ip6InDelivers", "Ip6OutRequests", "Ip6OutNoRoutes", "Ip6ReasmReqds",
        "Ip6ReasmOKs", "Ip6ReasmFails", "Icmp6InMsgs", "Icmp6InErrors",
        "Icmp6InDestUnreachs", "Icmp6InTimeExcds", "Icmp6InEchos", "Icmp6InEchoReplies",
        "Icmp6OutMsgs", "Icmp6OutEchos", "Icmp6OutEchoReplies" };
    struct fapi_netstat q;
    unsigned i;
    if (!nst(&q))
        return;
    for (i = 0; i < 19; i++)
        PF("%-32S\t%lu\n", CSP(nm[i]), q.v[i < 10 ? NST_IP6 + i : NST_ICMP6 + i - 10]);
}

void n_netstat(void)
{
    struct fapi_netstat q;
    unsigned long *v = q.v;
    if (!nst(&q))
        return;
    P0("TcpExt: DelayedACKs DelayedACKLost TCPFastRetrans TCPTimeouts TCPOFOQueue "
       "TCPWinProbe TCPReqQFullDrop\n");
    PF("TcpExt: %lu %lu %lu %lu ", v[NST_TCPDELACK], v[NST_TCPDUP], v[NST_TCPFASTRET],
       v[NST_TCPTIMEOUT]);
    PF("%lu %lu %lu\n", v[NST_TCPOOO], v[NST_TCPPROBE], v[NST_TCPSYNDROP]);
    P0("AtDos: FirewallDrops RxRingDrops\n");      /* hat Linux nicht    */
    PF("AtDos: %lu %lu\n", v[NST_FWDROP], v[NST_RXDROP]);
}

void n_tcpinfo(void)                    /* wie ss -ti, Fenster in Byte     */
{
    struct fapi_sockinfo s;
    struct fapi_tcpinfo q;
    unsigned i;
    for (i = 0; sock(&s, i); i++) {
        if (s.type != SOCK_STREAM || !tcpi(&q, i))
            continue;
        ipaddr(s.laddr);
        PF(":%u -> ", s.lport);
        ipaddr(s.raddr);
        PF(":%u %s (%u)\n", s.rport, s.prog, s.task);
        PF("\tstate:%u wscale:%u,%u rto:%u rtt:%u/%u mss:%u", q.state, q.sws, q.rws, q.rto,
           q.rtt, q.rttvar, q.mss);
        PF(" cwnd:%lu ssthresh:%lu unacked:%lu\n", q.cwnd, q.ssthresh, q.unacked);
        PF("\trcv_wnd:%lu snd_wnd:%lu rcvbuf:%lu sndbuf:%lu rcvq:%lu sndq:%lu\n", q.rwnd, q.swnd,
           q.rbuf, q.sbuf, q.rq, q.sq);
        PF("\tbytes_received:%lu bytes_acked:%lu retrans:%u/%lu dupacks:%u\n", q.rx, q.tx,
           q.retries, q.retrans, q.dupacks);
    }
}

/* ---- FS\\CIFS: Netzlaufwerke (Zaehler aus kernel/ufs.c) --------------- */
static int mnt(unsigned i)              /* 1 = belegt, Kopfzeile           */
{
    struct uslot *u = &ufs_slot[i];
    if (u->task < 0)
        return 0;
    PF("%u) %s  ", i + 1, u->name);
    if (u->drive & 0x80) PF("LPT%u:\n", (u->drive & 3) + 1); else PF("%c:\n", 'A' + u->drive);
    return 1;
}

void g_cifs(void)
{
    unsigned i, k, n, f;
    P0("Display Internal CIFS Data Structures for Debugging\n"
       "---------------------------------------------------\n"
       "CIFS Version " ATDOS_VER "\nShares:\n");
    for (i = 0; i < NUFS; i++) {
        if (!mnt(i))
            continue;
        f = K->ufs[i].info;
        PF("\tServer task: %u  Block size: %u  Dialect: ", (unsigned)ufs_slot[i].task, UFS_DATA);
        if (f >> 4)                     /* 0311h -> 3.1.1                  */
            PF("%x.%x.%x\n", f >> 12, (f >> 8) & 15, (f >> 4) & 15);
        else
            P0("unknown (no request yet)\n");
        P0("\tSigned: ");
        if (!(f & UFSI_SIGN)) P0("no"); else if (f & UFSI_GMAC) P0("AES-GMAC"); else P0("yes");
        P0("  Encrypted: ");
        if (f & UFSI_ENCR) P0("yes"); else P0("no");
        for (k = n = 0; k < nfiles; k++)
            if (files[k].refs && files[k].kind == OF_FILE && files[k].f.drive == ufs_slot[i].drive)
                n++;
        PF("  Reconnects: %lu\n\tOpen files: %u  Unwritten data: ", K->ufs[i].recon, n);
        if (ufs_slot[i].lazy & 1) P0("yes\n"); else P0("no\n");
    }
}

void g_cifsst(void)
{
    static const char KS nm[KUFS_OP][10] = { "", "Opens", "Reads", "QueryDirs", "Stats", "Creates",
        "Writes", "Closes", "Deletes", "Mkdirs", "Rmdirs", "Renames", "Space", "SetInfos",
        "Labels", "Names", "Truncates", "Locks", "", "Flushes" };
    unsigned i, k, r;
    unsigned long n, t;
    for (i = 0; i < NUFS; i++) {
        struct kufs __far *q = &K->ufs[i];
        if (!mnt(i))
            continue;
        for (k = 0, n = 0; k < KUFS_OP; k++)
            n += q->op[k];
        t = ddiv(q->tk, 100, &r);
        PF("Requests: %lu  Waited: %lu.%02u s", n, t, r);
        PF("  Longest: %u.%02u s  Served from read-ahead: %lu\n", q->max / 100, q->max % 100, q->hit);
        PF("Bytes read: %lu  Bytes written: %lu\n", q->rd, q->wr);
        for (k = 1; k < KUFS_OP; k++)
            if (q->op[k])
                PF("%S: %lu total %lu failed\n", CSP(nm[k]), q->op[k], q->bad[k]);
    }
}

void n_sockstat(void)
{
    struct fapi_sockinfo s;
    unsigned i, t = 0, tw = 0, u = 0;
    for (i = 0; sock(&s, i); i++)
        if (s.type == SOCK_DGRAM)
            u++;
        else if (s.type == SOCK_STREAM) {
            t++;
            if (s.state == 10)
                tw++;
        }
    PF("sockets: used %u\nTCP: inuse %u orphan 0 tw %u alloc %u mem 0\nUDP: inuse %u mem 0\n",
       t + u, t - tw, tw, t, u);
}

static void neigh(int v6)
{
    struct fapi_neigh a;
    unsigned i, k, w;
    for (i = 0; ; i++) {
        a.idx = i;
        if (net_fapi(KDATA, NET_NEIGH, (unsigned)&a, sizeof(a)))
            break;
        if (!a.state || isv4(a.ip) == v6)
            continue;
        if (v6) {
            ipaddr(a.ip);
            P0(" ");
        } else {
            for (k = 12, w = 3; k < 16; k++)
                w += a.ip[k] >= 100 ? 3 : a.ip[k] >= 10 ? 2 : 1;
            ipaddr(a.ip);
            for (; w < 17; w++)
                ch(' ');
        }
        PF("0x1         0x%u         ", a.state == 2 ? 2 : 0);
        macaddr(a.mac);
        PF("     *        eth%u\n", a.ifc);
    }
}
void n_arp(void)
{
    P0("IP address       HW type     Flags       HW address            Mask     Device\n");
    neigh(0);
}
void n_ndisc(void)                      /* nur AT-DOS: Nachbarn mit IPv6   */
{
    P0("IPv6 address     HW type     Flags       HW address            Mask     Device\n");
    neigh(1);
}

void n_route(void)
{
    struct fapi_netif n;
    unsigned char m[16];
    unsigned i, k, b, l;
    P0("Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n");
    for (i = 0; ifinfo(&n, i); i++) {
        if (isv4(n.gw4)) {
            PF("eth%u\t00000000\t", i);
            hexaddr(n.gw4, 12);
            P0("\t0003\t0\t0\t0\t00000000\t0\t0\t0\n");
        }
        for (k = 0; k < n.naddr && k < NET_MAXADDR; k++) {
            if (!isv4(n.addr[k].a))
                continue;
            for (b = 0, l = n.addr[k].plen; b < 16; b++) {
                m[b] = l >= 8 ? 0xFF : (unsigned char)(0xFF00u >> l);
                l -= l >= 8 ? 8 : l;
                n.addr[k].a[b] &= m[b];
            }
            PF("eth%u\t", i);
            hexaddr(n.addr[k].a, 12);
            P0("\t00000000\t0001\t0\t0\t0\t");
            hexaddr(m, 12);
            P0("\t0\t0\t0\n");
        }
    }
}

void n_pnp(void)                        /* Namensserver, wie resolv.conf   */
{
    struct fapi_netif n;
    unsigned k;
    if (!ifinfo(&n, 0))
        return;
    if (n.lease) P0("#PROTO: DHCP\n"); else P0("#MANUAL\n");
    if (n.domain[0])
        PF("domain %s\n", n.domain);
    for (k = 0; k < 2; k++) {
        unsigned i;
        for (i = 0; i < 16 && !n.dns[k][i]; i++)
            ;
        if (i == 16)
            continue;
        P0("nameserver ");
        ipaddr(n.dns[k]);
        P0("\n");
    }
}

/* ---- je Prozess ----------------------------------------------------------- */
void p_comm(int t) { PF("%s\n", task[t].name); }
void p_root(int t) { PF("%c:\\\n", 'A' + task[PR(t)].drive); }

/* 52 Felder in einer Zeile (man 5 proc); was es hier nicht gibt, ist 0 */
void p_stat(int t)
{
    struct task *p = &task[t];
    struct pmem m;
    unsigned i, n = 0;
    pmem(PR(t), &m);
    for (i = 0; i < NTASK; i++)
        if (task[i].state != T_FREE && PR(i) == PR(t))
            n++;
    PF("%d (%s) %c %d %u %d 0 -1 0 0 0 0 0 ", t, p->name, statech(t), p->parent, PR(t), p->session);
    PF("%lu 0 0 0 %u 0 %u 0 %lu %lu %lu ", p->cpu, p->prty, n, TBORN(t), m.sz << 12, m.in);
    PF("4294967295 0 0 0 0 0 %u 0 0 %u 0 0 0 17 0 0 0 0 0 0 0 0 0 0 0 0 0 %u\n",
       p->sig_pending, p->sig_mask, p->rc);
}

void p_statm(int t)                     /* in Seiten: gesamt, im RAM, geteilt */
{
    struct pmem m;
    pmem(t, &m);
    PF("%lu %lu %lu 0 0 %lu 0\n", m.sz, m.in, m.shr, m.sz);
}

static void lim(const char __far *n, unsigned v, const char __far *u)
{
    PF("%-25S %-20u %-20u %-10S\n", n, v, v, u);
}
#define LIM(n, v, u) do { static const char KS n_[] = n; static const char KS u_[] = u; \
    lim(CSP(n_), v, CSP(u_)); } while (0)
void p_limits(int t)
{
    (void)t;
    P0("Limit                     Soft Limit           Hard Limit           Units     \n");
    LIM("Max processes", ntask, "processes");
    LIM("Max open files", nfiles, "files");
    LIM("Max segments", NLDT_MAX, "segments");
    LIM("Max segment size", 65535u, "bytes");
}

void p_wchan(int t)                     /* worauf er wartet, 0 = auf nichts */
{
    struct task *p = &task[t];
    unsigned d = (unsigned)(p->block_id >> 16);
    if (p->state == T_WAIT) P0("do_wait");
    else if (p->state == T_BLOCK) {
        if (d < NDRV && drv[d].used) PF("%s", drv[d].name); else P0("kernel");
        PF(":%04x", (unsigned)p->block_id);
    } else if (p->want_lock) P0("klock");
    else if (p->state == T_READY && t != current && p->wake > get_ticks()) P0("sleep");
    else P0("0");
    P0("\n");
}

/* ---- Abgleich mit Linux (6.10, 01.01.2027) ------------------------------- */
unsigned __far ne_modname(int t, unsigned h, char *buf);    /* neload.c */
static const char KS cflag[3][2] = { "C", "w", " " };   /* vorn, im Fenster */
static const char KS cmode[2][10] = { " graphics", " lines" };
static const char KS fwt[8][6] = { "ALLOW", "DENY", "in ", "out", "tcp", "udp", "icmp", "any" };

void p_exe(int t)                       /* voller Pfad, Box: nur der Name */
{
    char buf[IFS_PATHLEN];
    if (!task[t].v86 && !ne_modname(PR(t), 0, buf)) PF("%s\n", buf);
    else PF("%s\n", task[t].name);
}

/* Linux zaehlt geschriebene Bytes beim Aendern des Caches, hier zaehlt, wer
   den Auftrag an den Treiber ausloest */
static void iosum(int t, int all)
{
    struct kpio s;
    struct kpio __far *q;
    int i;
    s.rchar = s.wchar = s.syscr = s.syscw = s.rdsec = s.wrsec = 0;
    for (i = 0; i < NTASK; i++) {
        if (i != t && (!all || task[i].state == T_FREE || PR(i) != PR(t)))
            continue;
        q = &K->io[i];
        s.rchar += q->rchar;
        s.wchar += q->wchar;
        s.syscr += q->syscr;
        s.syscw += q->syscw;
        s.rdsec += q->rdsec;
        s.wrsec += q->wrsec;
    }
    PF("rchar: %lu\nwchar: %lu\nsyscr: %lu\nsyscw: %lu\n", s.rchar, s.wchar, s.syscr, s.syscw);
    PF("read_bytes: %lu\nwrite_bytes: %lu\ncancelled_write_bytes: 0\n", s.rdsec << 9, s.wrsec << 9);
}
void p_io(int t)  { iosum(t, 1); }
void p_tio(int t) { iosum(t, 0); }

void p_sched(int t)                     /* ns gerechnet, ns gewartet (zaehlt
                                           niemand), Zeitscheiben         */
{
    if (task[t].cpu) PF("%lu0000000", task[t].cpu);     /* Takt 10 ms     */
    else P0("0");
    PF(" 0 %lu\n", K->io[t].vol + K->io[t].invol);
}

void p_smaps(int t)
{
    struct pmem m;
    pmem(t, &m);
    PF("Rss:            %8lu kB\nShared:         %8lu kB\nAnonymous:      %8lu kB\nSwap:           %8lu kB\n",
       m.in << 2, m.shr << 2, m.in << 2, m.out << 2);
}

void p_childr(int t)
{
    int i;
    for (i = 0; i < NTASK; i++)
        if (alive(i) && task[i].parent == t)
            PF("%d ", i);
    P0("\n");
}

void g_consoles(void)                   /* Sitzungen: Zeilen, vorn, Titel */
{
    int i;
    for (i = 0; i < NSES; i++) {
        struct session *s = &ses[i];
        if (!s->used)
            continue;
        PF("con%-3d -WU (E%S%S  ) 3:%-2d ", i, i == fg ? CSP(cflag[0]) : CSP(cflag[2]),
           s->wtask >= 0 ? CSP(cflag[1]) : CSP(cflag[2]), i);
        PF("%2u%S %s\n", s->lines, s->gfx || s->vmode ? CSP(cmode[0]) : CSP(cmode[1]), s->title);
    }
}

void g_ttydrv(void)
{
    unsigned i;
    P0("console              CON         3 0-");
    PF("%u console\n", NSES - 1);
    for (i = 0; i < 4; i++)
        if (bios_ports[i])
            PF("serial               COM%u        8 %u serial\n", i + 1, i);
    for (i = 4; i < 9; i++)
        if (comx_ok(i))
            PF("driver               COM%u        8 %u serial\n", i + 1, i);
}

void g_cdinfo(void)                     /* eine Zeile je Laufwerk statt Spalten */
{
    int b, d, n = 0;
    P0("CD-ROM information\n\n");
    for (b = 0; b < nblk; b++) {
        if (blk[b].bsize != 2048 || blk[b].drv < 0)
            continue;
        PF("drive name:\t\tblk%d\ndrive:\t\t\t", b);
        for (d = 0; d < NDRIVE; d++)
            if ((vol[d].present || vol[d].used) && vol[d].blk == b)
                PF("%c: ", 'A' + d);
        PF("\ndriver:\t\t\t%s, unit %u\nmedium:\t\t\t", drv[blk[b].drv].name, blk[b].unit);
        for (d = 0; d < NVOL; d++)
            if (vol[d].used && vol[d].blk == b)
                break;
        if (d < NVOL) P0("mounted\n\n"); else P0("not read\n\n");
        n++;
    }
    if (!n) P0("no drives\n");
}

/* Werte, die in net/ feststehen (ip.h TTL, sock.h eph) */
void g_ttl(void)   { P0("64\n"); }
void g_zero(void)  { P0("0\n"); }
void g_ports(void) { P0("49152\t65535\n"); }

/* aus dem Zufallspool, dazu Zeit und Zaehler (der Pool aendert sich nur mit
   Interrupts), verruehrt. Jede Zahl ist die Summe aus acht Zwischenstaenden:
   ein einzelner verriete das Poolwort, das gerade dazukam, und aus dem Pool
   entstehen Schluessel (SSH, TLS) */
static void mkid(unsigned long __far *v)
{
    unsigned long x = get_ticks() ^ (++K->ser << 16);
    unsigned i;
    for (i = 0; i < 4; i++)
        v[i] = 0;
    for (i = 0; i < 40; i++) {
        x ^= ent_pool[i & 7];
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        x += (i & 7) + 0x9E3779B9UL;
        if (i >= 8)
            v[i & 3] += x;
    }
    v[1] = (v[1] & 0xFFFF0FFFUL) | 0x4000;      /* Version 4, zufaellig   */
    v[2] = (v[2] & 0x3FFFFFFFUL) | 0x80000000UL;
}
static void putid(unsigned long __far *v)
{
    PF("%08lx-%04x-%04x-", v[0], (unsigned)(v[1] >> 16), (unsigned)v[1]);
    PF("%04x-%04x%08lx\n", (unsigned)(v[2] >> 16), (unsigned)v[2], v[3]);
}
void g_bootid(void)
{
    if (!K->bootid[2])
        mkid(K->bootid);
    putid(K->bootid);
}
void g_uuid(void)                       /* je Lesen neu (je Fenster eine) */
{
    unsigned long v[4];
    mkid(v);
    putid(v);
}

static void hex16(const unsigned char *a, unsigned plen)    /* ab plen 0  */
{
    unsigned b, l = plen;
    for (b = 0; b < 16; b++) {
        PF("%02x", a[b] & (l >= 8 ? 0xFF : (0xFF00u >> l) & 0xFF));
        l -= l >= 8 ? 8 : l;
    }
}

/* Ziel, Laenge, Quelle, Laenge, naechster Halt, Metrik, refs, use, Flags */
void n_route6(void)
{
    struct fapi_netif n;
    unsigned char z[16];
    unsigned i, k;
    for (k = 0; k < 16; k++)
        z[k] = 0;
    for (i = 0; ifinfo(&n, i); i++) {
        for (k = 0; k < n.naddr && k < NET_MAXADDR; k++) {
            if (isv4(n.addr[k].a))
                continue;
            hex16(n.addr[k].a, n.addr[k].plen);
            PF(" %02x ", n.addr[k].plen);
            hex16(z, 0);
            P0(" 00 ");
            hex16(z, 0);
            PF(" 00000100 00000001 00000000 00000001     eth%u\n", i);
        }
        for (k = 0; k < 16 && !n.gw6[k]; k++)
            ;
        if (k == 16)
            continue;
        hex16(z, 0);
        P0(" 00 ");
        hex16(z, 0);
        P0(" 00 ");
        hex16(n.gw6, 128);
        PF(" 00000400 00000001 00000000 00000003     eth%u\n", i);
    }
}

void n_sockst6(void)
{
    struct fapi_sockinfo s;
    unsigned i, t = 0, u = 0;
    for (i = 0; sock(&s, i); i++) {
        if (s.family != AF_INET6 || isv4(s.laddr))
            continue;
        if (s.type == SOCK_DGRAM) u++;
        else if (s.type == SOCK_STREAM) t++;
    }
    PF("TCP6: inuse %u\nUDP6: inuse %u\n", t, u);
}

void n_fw(void)                         /* nur AT-DOS: wie FIREWALL       */
{
    struct fapi_fwctl w;
    unsigned i, k;
    for (i = 0; ; i++) {
        w.op = FW_GET;
        w.idx = i;
        if (net_fapi(KDATA, NET_FWCTL, (unsigned)&w, sizeof(w)))
            return;
        if (!i) {
            PF("firewall: %S  log: %S  outbound default: %S\n", w.on ? CSP(yes) : CSP(no),
               w.log ? CSP(yes) : CSP(no), w.opol ? CSP(fwt[1]) : CSP(fwt[0]));
            PF("dropped: %lu  passed by rule: %lu  rules: %u of %u\n", w.drop, w.pass,
               w.nrules, w.maxrules);
            P0("Nr Dir Action Hits       Program       Proto Ports       Net\n");
        }
        if (i >= w.nrules)
            return;
        PF("%2u %S %-6S %-10lu %-13s ", i, w.r.flags & FWR_OUT ? CSP(fwt[3]) : CSP(fwt[2]),
           w.r.flags & FWR_DENY ? CSP(fwt[1]) : CSP(fwt[0]), w.r.hits, w.r.prog);
        PF("%-5S ", w.r.proto == FWP_TCP ? CSP(fwt[4]) : w.r.proto == FWP_UDP ? CSP(fwt[5]) :
           w.r.proto == FWP_ICMP ? CSP(fwt[6]) : CSP(fwt[7]));
        PF("%5u-%-5u ", w.r.lo, w.r.hi);
        if (w.r.flags & FWR_LOCAL) P0("local");
        else if (!w.r.plen) P0("any");
        else {
            ipaddr(w.r.net);
            k = isv4(w.r.net) ? w.r.plen - 96 : w.r.plen;
            PF("/%u", k);
        }
        if (w.r.flags & FWR_GPO) P0(" (policy)");
        P0("\n");
    }
}
