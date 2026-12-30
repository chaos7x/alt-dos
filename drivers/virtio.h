/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 (1.0 seit 6.6) - gemeinsamer Teil der VirtIO-Treiber (VIOBLK, VIONET,
 * VIOSCSI, VIOSER, VIORNG, VIOBAL)
 *
 * Legacy-Schnittstelle der VirtIO-Spezifikation 1.0 (Abschnitt 4.1.4.8,
 * "Legacy Interfaces: A Note on PCI Device Layout"; nur gelesen, eigene
 * Umsetzung): Register im I/O-BAR 0, Warteschlange am Stueck auf 4 KB
 * ausgerichtet (Deskriptoren, verfuegbarer Ring, dahinter auf 4 KB
 * gerundet der benutzte Ring), Seitennummer 32 Bit. QEMU/Proxmox geben
 * auf dem PCI-Bus von i440fx "transitional" Geraete mit diesem Teil
 * (1AF4:1000 Netz, 1AF4:1001 Platte); reine 1.0-Geraete (1AF4:1041 ff.,
 * q35 mit PCIe-Ports) haben ihn nicht.
 *
 * Seit 6.6 auch reine 1.0-Geraete (Abschnitt 4.1.4, "Virtio Structure
 * PCI Capabilities"): gemeinsame Konfiguration, Anstoss, ISR und
 * Geraetekonfiguration liegen in einem Speicher-BAR, die PCI-Capabilities
 * (Kennung 09h) nennen BAR, Lage und Laenge. vio_bar() bevorzugt den
 * I/O-BAR (Legacy); fehlt er, blendet es die Bereiche per DH_PHYSMAP ein
 * und gibt eine kleine Nummer (1..VMOD_N) statt eines Ports zurueck. Die
 * Treiber greifen nur noch ueber vio_status/vio_isr/vio_c8..vio_w32/
 * vq_kick zu. 1.0 verlangt VIRTIO_F_VERSION_1 und FEATURES_OK; die Ringe
 * bleiben im Legacy-Aufbau, ihre drei Adressen werden einzeln gesetzt.
 *
 * Speicher der Warteschlangen per DH_DMABUF (Seiten am Stueck, unter
 * 16 MB, physische Adresse bekannt). Zugriffe ueber ferne volatile
 * Zeiger; x86 haelt die Reihenfolge der Schreibzugriffe ein.
 */
#ifndef VIRTIO_H
#define VIRTIO_H

unsigned long inl(unsigned port);
#pragma aux inl = "in eax,dx" "mov edx,eax" "shr edx,16" \
    __parm [__dx] __value [__dx __ax];
void outl(unsigned port, unsigned lo, unsigned hi);
#pragma aux outl = "push ebx" "mov bx,cx" "shl ebx,16" "mov bx,ax" \
    "mov eax,ebx" "out dx,eax" "pop ebx" \
    __parm [__dx] [__ax] [__cx] __modify [__ax];
#ifndef NETLIB_H                        /* (netlib.h hat sie schon)      */
unsigned inw(unsigned port);
#pragma aux inw = "in ax,dx" __parm [__dx] __value [__ax];
void outw(unsigned port, unsigned v);
#pragma aux outw = "out dx,ax" __parm [__dx] [__ax];
#endif

unsigned long mrd32(void __far *p);
#pragma aux mrd32 = "push ecx" "mov ecx,es:[bx]" "mov ax,cx" "shr ecx,16" \
    "mov dx,cx" "pop ecx" \
    __parm [__es __bx] __value [__dx __ax] __modify __exact [__ax __dx];
void mwr32(void __far *p, unsigned lo, unsigned hi);
#pragma aux mwr32 = "push ecx" "mov cx,dx" "shl ecx,16" "mov cx,ax" \
    "mov es:[bx],ecx" "pop ecx" \
    __parm [__es __bx] [__ax] [__dx] __modify __exact [];

#define VIO_HF      0x00                /* Merkmale des Geraets (32)      */
#define VIO_GF      0x04                /* angenommene Merkmale (32)      */
#define VIO_QA      0x08                /* Seitennummer der Schlange      */
#define VIO_QS      0x0C                /* Groesse (16, nur lesen)        */
#define VIO_QSEL    0x0E
#define VIO_QN      0x10                /* Anstoss: Nummer der Schlange   */
#define VIO_ST      0x12                /* Zustand (8)                    */
#define VIO_ISR     0x13                /* Lesen quittiert (Bit 0 Schlange,
                                           Bit 1 Konfiguration)           */
#define VIO_CFG     0x14                /* Geraetekonfiguration (ohne MSI-X) */

#define VS_ACK      1
#define VS_DRIVER   2
#define VS_DOK      4
#define VS_FEAT     8                   /* FEATURES_OK (nur 1.0)          */
#define VS_FAILED   128

/* gemeinsame Konfiguration (1.0) */
#define MC_DFSEL    0x00
#define MC_DF       0x04
#define MC_GFSEL    0x08
#define MC_GF       0x0C
#define MC_ST       0x14
#define MC_QSEL     0x16
#define MC_QS       0x18
#define MC_QMSIX    0x1A
#define MC_QEN      0x1C
#define MC_QNOFF    0x1E
#define MC_QDESC    0x20
#define MC_QAV      0x28
#define MC_QUS      0x30

#define VMOD_N      8                   /* 1.0-Geraete je Treiber         */
static struct {
    unsigned       sel;                 /* Selektor des Bereichs          */
    unsigned       com, isr, cfg, nfy;  /* Lage darin                     */
    unsigned       mul;                 /* notify_off_multiplier          */
} vmod[VMOD_N];
static unsigned vmod_n;

#define VIO_MOD(io) ((io) && (io) <= VMOD_N)
#define VM(io)      vmod[(io) - 1]
#define VMP(io, o)  MK_FP(VM(io).sel, (o))

#define VD_NEXT     1
#define VD_WRITE    2                   /* Geraet schreibt hinein         */

#define VQ_MAX      256                 /* groessere Schlangen lehnen wir ab */

struct vq {
    unsigned       io, qn, nfy;         /* Geraet, Nummer, Anstoss (1.0)  */
    unsigned       sel;                 /* Selektor (DH_DMABUF)           */
    unsigned long  phys;
    unsigned       n;                   /* Groesse (vom Geraet)           */
    unsigned       avo, uso;            /* Lage der Ringe im Segment      */
    unsigned       last;                /* zuletzt gesehener used.idx     */
    unsigned       bytes;
};

/* Groesse der Schlange mit n Eintraegen (4 KB gerundet) */
static unsigned vq_bytes(unsigned n, unsigned *avo, unsigned *uso)
{
    unsigned a = n * 16, u;
    *avo = a;
    u = (a + 6 + 2 * n + 4095) & ~4095u;
    *uso = u;
    return (u + 6 + 8 * n + 4095) & ~4095u;
}

/* Zugriffe auf ein Geraet (Legacy: Port, 1.0: Bereich im Speicher) */
static void vio_status(unsigned io, unsigned char st)
{
    if (!VIO_MOD(io)) {
        outp(io + VIO_ST, st);
        return;
    }
    if (st & VS_DRIVER && !(st & VS_FAILED))
        st |= VS_FEAT;
    *(volatile unsigned char __far *)VMP(io, VM(io).com + MC_ST) = st;
}

unsigned char vio_isr(unsigned io)    /* Lesen quittiert           */
{
    if (!VIO_MOD(io))
        return inp(io + VIO_ISR);
    return *(volatile unsigned char __far *)VMP(io, VM(io).isr);
}

unsigned char vio_c8(unsigned io, unsigned o)
{
    if (!VIO_MOD(io))
        return inp(io + VIO_CFG + o);
    return *(volatile unsigned char __far *)VMP(io, VM(io).cfg + o);
}

unsigned vio_c16(unsigned io, unsigned o)
{
    if (!VIO_MOD(io))
        return inw(io + VIO_CFG + o);
    return *(volatile unsigned short __far *)VMP(io, VM(io).cfg + o);
}

unsigned long vio_c32(unsigned io, unsigned o)
{
    if (!VIO_MOD(io))
        return inl(io + VIO_CFG + o);
    return mrd32(VMP(io, VM(io).cfg + o));
}

void vio_w32(unsigned io, unsigned o, unsigned long v)
{
    if (!VIO_MOD(io))
        outl(io + VIO_CFG + o, (unsigned)v, (unsigned)(v >> 16));
    else
        mwr32(VMP(io, VM(io).cfg + o), (unsigned)v, (unsigned)(v >> 16));
}

/* Schlange anstossen */
static void vq_kick(struct vq *v)
{
    if (!VIO_MOD(v->io))
        outw(v->io + VIO_QN, v->qn);
    else
        *(volatile unsigned short __far *)VMP(v->io, v->nfy) = v->qn;
}

static void mc_w64(unsigned io, unsigned o, unsigned long a)
{
    mwr32(VMP(io, VM(io).com + o), (unsigned)a, (unsigned)(a >> 16));
    mwr32(VMP(io, VM(io).com + o + 4), 0, 0);
}

/* leere Ringe beim Geraet anmelden (Speicher und Groesse stehen); fl =
   Merkmale des verfuegbaren Rings */
static void vq_attach(struct vq *v, unsigned fl)
{
    unsigned char __far *p = MK_FP(v->sel, 0);
    unsigned i;
    volatile unsigned short __far *c;

    for (i = 0; i < v->bytes; i++)
        p[i] = 0;
    ((unsigned short __far *)p)[v->avo / 2] = fl;
    v->last = 0;
    if (VIO_MOD(v->io)) {
        c = VMP(v->io, VM(v->io).com);
        c[MC_QSEL / 2] = v->qn;
        c[MC_QS / 2] = v->n;            /* gilt nach einem Reset nicht mehr */
        c[MC_QMSIX / 2] = 0xFFFF;       /* kein MSI-X: INTx               */
        mc_w64(v->io, MC_QDESC, v->phys);
        mc_w64(v->io, MC_QAV, v->phys + v->avo);
        mc_w64(v->io, MC_QUS, v->phys + v->uso);
        c[MC_QEN / 2] = 1;
        return;
    }
    outw(v->io + VIO_QSEL, v->qn);
    outl(v->io + VIO_QA, (unsigned)(v->phys >> 12), (unsigned)(v->phys >> 28));
}

/* Schlange q des Geraets an io anlegen; extra Byte dahinter fuer den
   Treiber (Koepfe, Puffer). 0 = ok, 1 = Groesse 0/zu gross, 2 = kein Speicher */
static int vq_setup(unsigned io, unsigned q, struct vq *v, unsigned extra)
{
    unsigned char __far *p;
    unsigned i, total;
    volatile unsigned short __far *c = 0;

    v->io = io;
    v->qn = q;
    if (VIO_MOD(io)) {
        c = VMP(io, VM(io).com);
        c[MC_QSEL / 2] = q;
        v->n = c[MC_QS / 2];
        if (v->n > VQ_MAX)              /* 1.0: kleiner einstellbar       */
            c[MC_QS / 2] = v->n = VQ_MAX;
        v->nfy = VM(io).nfy + c[MC_QNOFF / 2] * VM(io).mul;
    } else {
        outw(io + VIO_QSEL, q);
        v->n = inw(io + VIO_QS);
    }
    if (!v->n || v->n > VQ_MAX || (v->n & (v->n - 1)))
        return 1;
    v->bytes = vq_bytes(v->n, &v->avo, &v->uso);
    total = v->bytes + extra;
    v->sel = devhlp(DH_DMABUF, 0, total, (unsigned)&v->phys);
    if (!v->sel)
        return 2;
    p = MK_FP(v->sel, 0);
    for (i = v->bytes; i < total; i++)
        p[i] = 0;
    /* VRING_AVAIL_F_NO_INTERRUPT, bis der Treiber seine Routine hat
       (vq_irq): sonst meldet das Geraet waehrend der Probe auf einer
       geteilten, schon freigegebenen Leitung - Interruptsturm */
    vq_attach(v, 1);
    return 0;
}

/* Interrupts der Warteschlange an (nach set_irq) */
#define vq_irq(v)   (VQ_AV(v)[0] = 0)

#define VQ_D(v, i)  ((volatile unsigned long __far *)MK_FP((v)->sel, (i) * 16))
#define VQ_AV(v)    ((volatile unsigned short __far *)MK_FP((v)->sel, (v)->avo))
#define VQ_US(v)    ((volatile unsigned short __far *)MK_FP((v)->sel, (v)->uso))

/* Deskriptor i: physische Adresse a, Laenge len, Merkmale fl, Folger nx */
static void vq_desc(struct vq *v, unsigned i, unsigned long a, unsigned long len,
                    unsigned fl, unsigned nx)
{
    volatile unsigned long __far *d = VQ_D(v, i);
    d[0] = a;
    d[1] = 0;
    d[2] = len;
    ((volatile unsigned short __far *)d)[6] = fl;
    ((volatile unsigned short __far *)d)[7] = nx;
}

/* Kette ab Kopf h in den verfuegbaren Ring (ohne Anstoss) */
static void vq_put(struct vq *v, unsigned h)
{
    volatile unsigned short __far *av = VQ_AV(v);
    unsigned k = av[1];
    av[2 + (k & (v->n - 1))] = h;
    av[1] = k + 1;
}

/* Neues im benutzten Ring? -> Kopf der fertigen Kette, Laenge in *len;
   0xFFFF = nichts */
static unsigned vq_get(struct vq *v, unsigned long *len)
{
    volatile unsigned short __far *us = VQ_US(v);
    volatile unsigned long __far *e;
    unsigned h;
    if (us[1] == v->last)
        return 0xFFFF;
    e = (volatile unsigned long __far *)(us + 2) + 2 * (v->last & (v->n - 1));
    h = (unsigned)e[0];
    *len = e[1];
    v->last++;
    return h;
}

/* Geraet zuruecksetzen und erkennen lassen, Merkmale aushandeln (die
   unteren 32 Bit; 1.0: dazu VERSION_1 = Bit 32, FEATURES_OK) */
static unsigned long vio_begin(unsigned io, unsigned long want)
{
    unsigned long hf;
    volatile unsigned char __far *st;
    unsigned t0;

    if (!VIO_MOD(io)) {
        outp(io + VIO_ST, 0);
        outp(io + VIO_ST, VS_ACK);
        outp(io + VIO_ST, VS_ACK | VS_DRIVER);
        hf = inl(io + VIO_HF) & want;
        outl(io + VIO_GF, (unsigned)hf, (unsigned)(hf >> 16));
        return hf;
    }
    st = VMP(io, VM(io).com + MC_ST);
    *st = 0;
    t0 = ticks();                       /* Ruecksetzen abwarten           */
    while (*st && (unsigned)(ticks() - t0) < 50)
        ;
    *st = VS_ACK;
    *st = VS_ACK | VS_DRIVER;
    mwr32(VMP(io, VM(io).com + MC_DFSEL), 0, 0);
    hf = mrd32(VMP(io, VM(io).com + MC_DF)) & want;
    mwr32(VMP(io, VM(io).com + MC_GFSEL), 0, 0);
    mwr32(VMP(io, VM(io).com + MC_GF), (unsigned)hf, (unsigned)(hf >> 16));
    mwr32(VMP(io, VM(io).com + MC_GFSEL), 1, 0);
    mwr32(VMP(io, VM(io).com + MC_GF), 1, 0);    /* VIRTIO_F_VERSION_1  */
    *st = VS_ACK | VS_DRIVER | VS_FEAT;
    if (!(*st & VS_FEAT))
        *st = VS_FAILED;                /* Geraet lehnt ab               */
    return hf;
}

#ifdef VIO_RESTART                     /* VIOBLK, VIOSCSI                */
/* Frist um: der Auftrag liegt noch beim Geraet. Er darf dort nicht bleiben -
   er schriebe spaeter in den Puffer eines anderen, und seine Meldung gaelte
   als die des naechsten Auftrags. Nur ein Reset nimmt ihn zurueck (der Wirt
   beendet dabei, was schon laeuft). want = Merkmale wie bei vio_begin; der
   Treiber setzt danach seine Geraetekonfiguration und VS_DOK */
static void vio_restart(struct vq *v, unsigned long want)
{
    unsigned fl = VQ_AV(v)[0];
    vio_begin(v->io, want);
    vq_attach(v, fl);
}
#endif

/* Legacy- (lid) oder 1.0-Geraet (mid), n-tes insgesamt -> loc, FFFFh */
static unsigned vio_find(unsigned lid, unsigned mid, unsigned n)
{
    unsigned k, loc;
    for (k = 0; (loc = pci_find(0x1AF4, lid, k)) != 0xFFFF; k++)
        if (k == n)
            return loc;
    return pci_find(0x1AF4, mid, n - k);
}

/* 1.0: Capabilities lesen, Bereiche einblenden -> Nummer, 0 = nein */
static unsigned vio_modern(unsigned loc)
{
    unsigned cap, n, typ, bar = 0xFF, i;
    unsigned long off[5], len[5], lo = 0xFFFFFFFFUL, hi = 0, b, bh;
    unsigned char have = 0;

    if (vmod_n >= VMOD_N || !(pci_rd(loc, 0x04) & 0x00100000UL))
        return 0;                       /* keine Capability-Liste         */
    for (cap = (unsigned)pci_rd(loc, 0x34) & 0xFC, n = 0; cap && n < 48;
         cap = (unsigned)(pci_rd(loc, cap) >> 8) & 0xFC, n++) {
        b = pci_rd(loc, cap);
        if ((b & 0xFF) != 0x09)
            continue;                   /* nur Herstellerkennung          */
        typ = (unsigned)(b >> 24) & 0xFF;
        if (typ < 1 || typ > 4 || (have & (1 << typ)))
            continue;
        i = (unsigned)pci_rd(loc, cap + 4) & 0xFF;
        if (bar != 0xFF && i != bar)
            return 0;                   /* alles in einem BAR erwartet    */
        bar = i;
        off[typ] = pci_rd(loc, cap + 8);
        len[typ] = pci_rd(loc, cap + 12);
        if (typ == 2)
            VM(vmod_n + 1).mul = (unsigned)pci_rd(loc, cap + 16);
        if (off[typ] < lo)
            lo = off[typ];
        if (off[typ] + len[typ] > hi)
            hi = off[typ] + len[typ];
        have |= (unsigned char)(1 << typ);
    }
    if (have != 0x1E || bar > 5 || hi - lo > 0x10000UL)
        return 0;
    b = pci_rd(loc, 0x10 + bar * 4);
    bh = (b & 7) == 4 ? pci_rd(loc, 0x14 + bar * 4) : 0;
    if ((b & 1) || bh)
        return 0;                       /* I/O-BAR oder ueber 4 GB        */
    pci_wr(loc, 0x04, (unsigned)pci_rd(loc, 0x04) | 0x0006, 2);
    b = (b & 0xFFFFFFF0UL) + lo;
    i = devhlp(DH_PHYSMAP, (unsigned)(b >> 16), (unsigned)(hi - lo), (unsigned)b);
    if (!i)
        return 0;
    n = ++vmod_n;
    VM(n).sel = i;
    VM(n).com = (unsigned)(off[1] - lo);
    VM(n).nfy = (unsigned)(off[2] - lo);
    VM(n).isr = (unsigned)(off[3] - lo);
    VM(n).cfg = (unsigned)(off[4] - lo);
    return n;
}

/* Geraet an loc oeffnen: I/O-BAR 0 (Legacy, Befehlsregister I/O +
   Busmaster) -> Port, sonst 1.0 ueber Capabilities -> 1..VMOD_N;
   0 = keins */
static unsigned vio_bar(unsigned loc)
{
    unsigned long v = pci_rd(loc, 0x10);
    if (claim(RES_PCI, loc, 1) == 1)
        return 0;                       /* Treiber doppelt geladen        */
    if (!(v & 1) || (v & 0xFFFC) < 0x100)
        return vio_modern(loc);
    pci_wr(loc, 0x04, (unsigned)pci_rd(loc, 0x04) | 0x0005, 2);
    return (unsigned)v & 0xFFFC;
}

/* Meldung: ") an C040h" (Legacy) bzw. ", VirtIO 1.0)" */
static char *vio_where(char *p, unsigned io)
{
    if (VIO_MOD(io))
        return scat(p, ", VirtIO 1.0)");
    p = scat(p, ") an ");
    p = hex(p, io, 4);
    return scat(p, "h");
}

#ifdef VIO_ACK
/* Treiber ohne eigene Interruptarbeit (VIOSER, VIOBAL): die Ringe melden
   sich nicht (NO_INTERRUPT), Konfigurationsaenderungen (neues Ballonziel,
   Port dazu) aber schon. Teilt sich die Leitung mit VIOBLK o. ae.
   (pegelgesteuert), muss jemand das ISR lesen, sonst Interruptsturm -
   daher geteilt anmelden und nur quittieren. */
static unsigned ack_io, ack_irq;

static void v_ack(unsigned n)
{
    if (n == ack_irq)
        vio_isr(ack_io);                /* Lesen quittiert                */
}

static void vio_ackirq(unsigned loc, unsigned io)
{
    unsigned q = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
    ack_io = io;
    if (q && q < 16 && !set_irq(q | IRQ_SHARE, v_ack))
        ack_irq = q;
}

static void vio_unack(void)
{
    if (ack_irq)
        unset_irq(ack_irq);
    ack_irq = 0;
}
#endif

#endif
