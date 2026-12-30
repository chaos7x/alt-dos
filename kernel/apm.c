/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - Energieverwaltung ueber APM: Bereitschaft (Standby),
 * Schlaf (Suspend), Ereignisse des BIOS, Akkustand (KTEXT2)
 *
 * Wie DOS mit POWER.EXE ueber die Real-Mode-Schnittstelle des APM-BIOS
 * (INT 15h 53xxh, derselbe kurze Ausflug in den Real Mode wie fuer das
 * Video-BIOS, vesa.c apm_call). Verbunden wird beim ersten Abfragen
 * (5300h pruefen, 5301h verbinden, 530Eh Treiberversion 1.2/1.1, 5308h
 * Energieverwaltung an, 530Fh einkuppeln). Ab dann fragt der Kernel
 * einmal je Sekunde 530Bh ab (aus tmr_poll: Scheduler und Takt) und
 * befolgt Anforderungen des BIOS (Taste, Deckel, Zeitgeber im BIOS-
 * Setup): geht es gerade nicht (jemand mitten in einer Plattenoperation),
 * meldet er alle zwei Zehntelsekunden "in Arbeit" (5307h CX = 4, ab APM
 * 1.1), bis es geht. CONFIG.SYS APM=OFF: der Kernel ruft das APM-BIOS
 * gar nicht.
 *
 * Schlafen (do_sleep): Kernelsperre, alle Daten auf die Platten
 * (blk_flush), Treiber halten ihre Karten an (DRV_SUSPEND), Grafikbild
 * der Sitzung vorn sichern, PCI-Koepfe sichern, dann 5307h BX = 1,
 * CX = 1/2 mit den Interrupts und dem Takt des BIOS (start.asm, wie der
 * INT-13h-Rueckfall). Der Aufruf kehrt nach dem Aufwachen zurueck; dann
 * in umgekehrter Folge: PCI-Koepfe, Treiber (DRV_RESUME), Tastaturrate,
 * Bildschirm neu. PIC und PIT stellt der Ausflug selbst wieder her. Die
 * Uhr liest der Kernel ohnehin aus dem CMOS; der Takt (ticks) springt
 * um die geschlafene Zeit vor - DOS-Boxen holen dann ihre Uhr aus der
 * Echtzeituhr nach (v86.c account).
 */
#include "../include/fapi_abi.h"
#include "../include/drv.h"
#include "k2.h"                         /* KTEXT2 */
#include "ifs.h"
#include "task.h"

struct rmregs { unsigned short ax, bx, cx, dx, si, di, bp, es, ds, flags,
                intno, pic, t0, t1, pdiv; };

void __far kf_klock_enter(void);
void __far kf_klock_leave(void);
void __far kf_blk_flush(void);
void __far kf_vio_kputs(int s, const char *str);
unsigned __far kf_kbd_rate(unsigned v);

extern int klock, current, task_top, boot_session;
extern volatile unsigned long ticks;
extern unsigned char apm_none;          /* kernel.c: APM=OFF (Bit 0)      */

/* Fernaufruf der Strategieroutine: DS = Treiberdaten, ES:BX = Auftrag */
static void drv_far(unsigned cs, unsigned ip, unsigned ds, unsigned es, unsigned bx);
#pragma aux drv_far = \
    "push ds" "push bp" "push ax" "push dx" "mov bp,sp" "mov ds,si" \
    "call dword ptr ss:[bp]" "add sp,4" "pop bp" "pop ds" \
    __parm [__ax] [__dx] [__si] [__es] [__bx] \
    __modify [__ax __bx __cx __dx __si __di __es];

unsigned seglim(unsigned sel);
#pragma aux seglim = "xor cx,cx" "lsl cx,dx" __parm [__dx] __value [__cx];
unsigned segwr(unsigned sel);           /* 1 = beschreibbar               */
#pragma aux segwr = "xor ax,ax" "verw dx" "jnz short l1" "inc ax" "l1:" \
    __parm [__dx] __value [__ax];

static struct rmregs ar;
static struct drv_req pr;               /* DS, nicht Stapel               */
static unsigned char st;                /* 0 noch nicht, 1 verbunden, 2 kein APM */
static unsigned char ver;               /* 12h = 1.2                      */
static unsigned char busy;              /* apm_poll/Schlaf laeuft         */
static unsigned char obey = 1;          /* Anforderungen des BIOS befolgen */
static unsigned char pend;              /* wartende Anforderung: 1/2      */
static unsigned char slept;             /* eben selbst geschlafen: 0003h
                                           danach nur zur Kenntnis       */
static unsigned long next_poll;
static unsigned nsusp, last_s, last_ev, noresume[2];

static const char m_low[] = "\n\xFE APM: Akku fast leer.\n";
static const char m_rej[] = "\n\xFE APM: Bereitschaft/Schlaf abgelehnt (POWER EVENTS OFF).\n";

static int connect(void)
{
    if (st)
        return st == 1;
    st = 2;
    if (apm_none & 1)                   /* APM=OFF: BIOS nicht anfassen   */
        return 0;
    apm_call(&ar, 0x5300, 0, 0, 0);
    if ((ar.flags & 1) || ar.bx != 0x504D)      /* 'PM'                  */
        return 0;
    ver = (unsigned char)(((ar.ax >> 4) & 0xF0) | (ar.ax & 0x0F));
    apm_call(&ar, 0x5301, 0, 0, 0);     /* Real-Mode-Schnittstelle       */
    if ((ar.flags & 1) && (ar.ax >> 8) != 0x02) /* 02h: schon verbunden  */
        return 0;
    if (ver >= 0x11)
        apm_call(&ar, 0x530E, 0, ver >= 0x12 ? 0x0102 : 0x0101, 0);
    apm_call(&ar, 0x5308, 1, 1, 0);     /* Energieverwaltung an          */
    if (ver >= 0x11)
        apm_call(&ar, 0x530F, 1, 1, 0); /* einkuppeln                    */
    st = 1;
    return 1;
}

/* Datum/Uhrzeit (FAT-Format) -> Tage seit 1980, Sekunden des Tages */
static unsigned day_of(unsigned d)
{
    static const unsigned short cum[12] = { 0, 31, 59, 90, 120, 151, 181,
                                            212, 243, 273, 304, 334 };
    unsigned y = d >> 9, m = (d >> 5) & 15, n;
    if (m < 1 || m > 12)
        m = 1;
    n = y * 365 + (y + 3) / 4 - (y > 120) + cum[m - 1] + (d & 31);
    if (m > 2 && (y & 3) == 0 && y != 120)     /* 2100 kein Schaltjahr */
        n++;
    return n;
}

static unsigned long sec_of(unsigned t)
{
    unsigned long s = (t >> 11) * 60u + ((t >> 5) & 63);    /* Minuten  */
    return (s << 6) - (s << 2) + ((t & 31) << 1);
}

/* Auftrag an alle Geraetetreiber (nicht an IFS-Module: die deuten die
   Befehlsnummern anders; sie heissen *.IFS). noresume = Bitmaske der
   Treiber, die den Befehl nicht kennen (DRV_RESUME) */
static void drv_all(unsigned char cmd)
{
    unsigned d, k;
    if (cmd == DRV_RESUME)
        noresume[0] = noresume[1] = 0;
    for (d = 0; d < NDRV; d++) {
        if (!drv[d].used)
            continue;
        for (k = 0; drv[d].name[k] && drv[d].name[k] != '.'; k++)
            ;
        if (drv[d].name[k] == '.' && drv[d].name[k + 1] == 'I')
            continue;
        pr.cmd = cmd;
        pr.unit = 0;
        pr.status = DRV_ERR_CMD;
        drv_far(DRVC_SEL(d), drv[d].entry, DRVD_SEL(d), KDATA, (unsigned)&pr);
        if (pr.status != DRV_OK && cmd == DRV_RESUME)
            noresume[d >> 4] |= 1u << (d & 15);
    }
}

/* DRV_INFO (6.6, DDI, docs/DDI.md): einmal nach DRV_INIT fragen und in
   einem Kernelsegment merken (NDRV Plaetze); spaeter nie mehr in den
   Treiber, der dann vielleicht gerade schlaeft. version 0 = Treiber vor
   der DDI. IFS-Module fragt kernel.c nicht. */
unsigned di_sel;                        /* auch procsys.c                */
void __far drv_info_load(int d)
{
    unsigned char __far *t;
    unsigned k;

    if (!di_sel && !(di_sel = kseg_alloc((unsigned long)NDRV * sizeof(struct drv_info))))
        return;
    t = MK_FP(di_sel, d * sizeof(struct drv_info));
    for (k = 0; k < sizeof(struct drv_info); k++)
        t[k] = 0;
    pr.cmd = DRV_INFO;
    pr.unit = 0;
    pr.status = DRV_ERR_CMD;
    pr.buf_sel = di_sel;
    pr.buf_off = d * sizeof(struct drv_info);
    pr.buf_phys = 0;
    drv_far(DRVC_SEL(d), drv[d].entry, DRVD_SEL(d), KDATA, (unsigned)&pr);
    if (pr.status != DRV_OK || (((struct drv_info __far *)t)->version >> 8) != 1)
        for (k = 0; k < sizeof(struct drv_info); k++)
            t[k] = 0;
    else
    {
        struct drv_info __far *q = (struct drv_info __far *)t;
        q->desc[sizeof(q->desc) - 1] = 0;
        KL(KL_INFO, "%s: %S", drv[d].name, (const char __far *)q->desc);     /* DMESG */
        if (q->io)
            KL(KL_INFO, " at 0x%x", q->io);
        if (q->irq)
            KL(KL_INFO, ", irq %u", q->irq);
        if (q->dma < 8)
            KL(KL_INFO, ", dma %u", q->dma);
        if (q->bus == DRVB_PCI && q->pci != 0xFFFF)
            KL(KL_INFO, ", pci 0000:%02x:%02x.%u", q->pci >> 8, (q->pci >> 3) & 31, q->pci & 7);
        KL(KL_INFO, "%c", '\n');
    }
}

/* FAPI_DRIVER DRVL_DDI: Angaben von Platz d nach usel:p (struct drv_info)
   -> 0, FAPI_ERR_NOTREADY (Treiber vor der DDI), FAPI_ERROR */
unsigned __far drv_info_user(unsigned usel, unsigned d, unsigned p)
{
    unsigned char __far *s, __far *t;
    unsigned k;

    if (d >= NDRV || !drv[d].used || !segwr(usel) ||
        (unsigned long)p + sizeof(struct drv_info) - 1 > (unsigned long)seglim(usel))
        return FAPI_ERROR;
    if (!di_sel)
        return FAPI_ERR_NOTREADY;
    s = MK_FP(di_sel, d * sizeof(struct drv_info));
    if (!((struct drv_info __far *)s)->version)
        return FAPI_ERR_NOTREADY;
    t = MK_FP(usel, p);
    for (k = 0; k < sizeof(struct drv_info); k++)
        t[k] = s[k];
    return 0;
}

/* DRV_GFX (6.6) an den Grafiktreiber (MGA.SYS): s >= 0 = Sitzung s
   steht eben im VESA-Modus mode vorn, s < 0 = das Bild geht gleich weg.
   Aus vgagfx.c (gfx_in/gfx_out), also im Kernel mit gesichertem
   SCRATCH; der Treiber wartet nicht */
signed char gfx_drv = -1;
void __far gfx_note(int s, unsigned mode, unsigned w, unsigned h,
                    unsigned pitch, unsigned bpp)
{
    int d = gfx_drv;
    if (d < 0 || !drv[d].used)
        return;
    pr.cmd = DRV_GFX;
    pr.unit = (unsigned char)(s >= 0);
    pr.count = (unsigned char)(s + 1);
    pr.status = DRV_ERR_CMD;
    pr.lba = mode;
    pr.blocks[0] = ((unsigned long)h << 16) | w;
    pr.blocks[1] = ((unsigned long)bpp << 16) | pitch;
    drv_far(DRVC_SEL(d), drv[d].entry, DRVD_SEL(d), KDATA, (unsigned)&pr);
}

void __far aud_mixset(void);            /* audio.c                        */

/* nach dem Aufwachen (auch nach einem Schlaf, den das BIOS allein
   veranlasst hat: Ereignis 0003h/0004h) */
static void wake_up(void)
{
    pci_pm(1);
    drv_all(DRV_RESUME);
    aud_mixset();                       /* Lautstaerken (audio.c)         */
    kf_kbd_rate(kf_kbd_rate(0xFFFFu));  /* Rate neu an die Tastatur       */
    vio_pm(1);
}

/* Bereitschaft (1) oder Schlaf (2); -> 0 oder FAPI_ERR_NOTREADY */
static unsigned do_sleep(unsigned state)
{
    unsigned long a, b, s;
    unsigned f, ok;

    kf_klock_enter();                   /* niemand sonst im Kernel        */
    KL(KL_INFO, "PM: suspend entry (%u)\n", state);
    kf_blk_flush();                     /* alles auf die Platten          */
    drv_all(DRV_SUSPEND);
    vio_pm(0);
    pci_pm(0);
    a = rtc_stamp();
    apm_call(&ar, 0x5307, 1, state, 1); /* kehrt nach dem Aufwachen zurueck */
    ok = !(ar.flags & 1);
    b = rtc_stamp();
    wake_up();
    if (ok) {
        s = 0;
        if ((unsigned)(b >> 16) != (unsigned)(a >> 16)) {   /* neuer Tag  */
            f = day_of((unsigned)(b >> 16)) - day_of((unsigned)(a >> 16));
            for (; f; f--)
                s += 86400UL;
        }
        s += sec_of((unsigned)b);
        a = sec_of((unsigned)a);
        s = s > a ? s - a : 0;
        last_s = s > 0xFFFFUL ? 0xFFFF : (unsigned)s;
        nsusp++;
        slept = 1;
        if (s > 1) {                    /* Takt vor: Fristen, Boxen-Uhr   */
            s = (s << 6) + (s << 5) + (s << 2);     /* * 100              */
            f = irq_off();
            ticks += s;
            irq_restore(f);
        }
    }
    KL(ok ? KL_INFO : KL_ERR, "PM: suspend exit, %u s\n", ok ? last_s : 0);
    kf_klock_leave();
    return ok ? 0 : FAPI_ERR_NOTREADY;
}

static int task_in_op(void)
{
    int t;
    for (t = 0; t < task_top; t++)
        if (task[t].state != T_FREE && (klock == t ||
            (task[t].lock_depth && !task[t].lk_quiet)))
            return 1;
    return 0;
}

/* einmal je Sekunde (mit wartender Anforderung fuenfmal): Ereignisse
   des BIOS abholen und befolgen. Aus tmr_poll - also auch aus dem Takt,
   ohne Kernelsperre: Fenster sichern */
void __far apm_poll(void)
{
    unsigned short w[8];
    unsigned k, e, now = 0;

    if (busy || st == 2 || ticks < next_poll)
        return;
    next_poll = ticks + (pend ? 20 : 100);
    busy = 1;
    win_save(w);
    if (connect()) {
        for (k = 0; k < 8; k++) {
            apm_call(&ar, 0x530B, 0, 0, 0);
            if (ar.flags & 1)           /* 80h: keine Ereignisse          */
                break;
            e = ar.bx;
            last_ev = e;
            if (e == 0x0001 || e == 0x0009)     /* Bereitschaft          */
                pend = pend == 2 ? 2 : 1;
            if (e == 0x0002 || e == 0x000A)                     /* Schlaf  */
                pend = 2;
            if (e == 0x0008) {          /* kritisch: sofort, ohne Fragen  */
                pend = 2;
                now = 1;
            }
            if (e == 0x0003 || e == 0x0004 || e == 0x000B) {    /* wach   */
                if (!slept)             /* das BIOS schlief allein        */
                    wake_up();
                slept = 0;
            }
            if (e == 0x0005)
                kf_vio_kputs(boot_session, m_low);
        }
        if (pend && !obey && !now) {
            apm_call(&ar, 0x5307, 1, 5, 0);     /* ablehnen               */
            kf_vio_kputs(boot_session, m_rej);
            pend = 0;
        } else if (pend && current >= 0 && klock < 0 && (now || !task_in_op())) {
            k = pend;
            pend = 0;
            do_sleep(k);
        } else if (pend && ver >= 0x11)
            apm_call(&ar, 0x5307, 1, 4, 0);     /* in Arbeit: spaeter     */
    }
    win_restore(w);
    busy = 0;
}

/* FAPI_POWER: BX = PWR_*, CX = Puffer, DX = Groesse */
unsigned __far apm_fapi(unsigned usel, unsigned fn, unsigned p, unsigned n)
{
    struct fapi_power __far *o;
    unsigned short w[8];
    unsigned r;

    if (fn > PWR_EVENTS)
        return FAPI_ERROR;
    if (busy)
        return FAPI_ERR_INUSE;
    busy = 1;
    win_save(w);
    connect();
    win_restore(w);
    r = 0;
    if (fn == PWR_QUERY) {
        if (n > sizeof(*o) || !n || !segwr(usel) ||
            (unsigned long)p + n - 1 > (unsigned long)seglim(usel))
            r = FAPI_ERROR;
        else {
            static struct fapi_power q;
            unsigned i;
            for (i = 0; i < sizeof(q); i++)
                ((unsigned char *)&q)[i] = 0;
            q.ver = st == 1 ? ver : 0;
            q.flags = (unsigned char)((st == 1 ? PWRF_CONN : 0) |
                                      ((apm_none & 1) ? PWRF_OFF : 0) |
                                      (obey ? PWRF_EVENTS : 0) | (pend ? PWRF_PEND : 0));
            q.ac = q.bat = q.pct = 0xFF;
            q.bat_min = 0xFFFF;
            if (st == 1) {
                win_save(w);
                apm_call(&ar, 0x530A, 1, 0, 0);
                win_restore(w);
                if (!(ar.flags & 1)) {
                    q.ac = (unsigned char)(ar.bx >> 8);
                    q.bat = (unsigned char)ar.bx;
                    q.pct = (unsigned char)ar.cx;
                    q.bat_min = ar.dx == 0xFFFF ? 0xFFFF :
                                (ar.dx & 0x8000) ? ar.dx & 0x7FFF : (ar.dx & 0x7FFF) / 60;
                }
            }
            q.nsusp = nsusp;
            q.last_s = last_s;
            q.last_ev = last_ev;
            q.noresume = noresume[0];
            q.noresume2 = (unsigned char)noresume[1];
            o = MK_FP(usel, p);
            for (i = 0; i < n; i++)
                ((unsigned char __far *)o)[i] = ((unsigned char *)&q)[i];
        }
    } else if (fn == PWR_EVENTS)
        obey = (unsigned char)(p != 0);
    else if (st != 1)
        r = FAPI_ERR_DENIED;
    else
        r = do_sleep(fn);
    busy = 0;
    return r;
}

/* ---- Treiberaufruf (FAPI_DEVIOCTL, 6.6) ---------------------------------
   Steht hier, weil apm.c schon Treiber ruft (drv_far). Das Programm nennt
   den Treiber beim Namen; der Treiber bekommt DRV_IOCTL mit seinem Puffer
   als Fernzeiger (LDT des Programms ist geladen) und wartet nicht. */
static struct drv_ioc dq;               /* DS, nicht Stapel               */

static char dupc(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

unsigned __far dev_ioctl(unsigned usel, unsigned p)
{
    struct fapi_devioctl __far *o = MK_FP(usel, p);
    unsigned d, k;

    if (!segwr(usel) || (unsigned long)p + sizeof(*o) - 1 > (unsigned long)seglim(usel))
        return FAPI_ERROR;
    if (o->len && (unsigned long)o->buf + o->len - 1 > (unsigned long)seglim(usel))
        return FAPI_ERROR;
    /* Grafik-DDI (docs/DDI.md): fester Name fuer den angemeldeten
       Grafiktreiber (DH_GFXREG) - wer es ist, muss das Programm nicht
       wissen */
    for (k = 0; k < 8 && dupc(o->name[k]) == "DISPLAY$"[k]; k++)
        ;
    if (k == 8 && !o->name[8]) {
        if (gfx_drv < 0)
            return FAPI_ERROR;
        d = (unsigned)gfx_drv;
        goto call;
    }
    for (d = 0; d < NDRV; d++) {
        if (!drv[d].used)
            continue;
        for (k = 0; k < 12 && o->name[k] && dupc(o->name[k]) == dupc(drv[d].name[k]); k++)
            ;
        if ((k == 12 || !o->name[k]) && (!drv[d].name[k] || drv[d].name[k] == '.'))
            break;
    }
    if (d < NDRV) {                     /* IFS-Module haben eine andere   */
        for (k = 0; drv[d].name[k] && drv[d].name[k] != '.'; k++)
            ;                           /* Anforderung                    */
        if (drv[d].name[k] == '.' && drv[d].name[k + 1] == 'I')
            d = NDRV;
    }
    if (d == NDRV)
        return FAPI_ERROR;
call:
    dq.cmd = DRV_IOCTL;
    dq.fn = o->fn;
    dq.status = DRV_ERR_CMD;
    dq.len = o->len;
    dq.off = o->buf;
    dq.sel = usel;
    drv_far(DRVC_SEL(d), drv[d].entry, DRVD_SEL(d), KDATA, (unsigned)&dq);
    o->len = dq.len;
    return dq.status == DRV_OK ? 0 : dq.status == DRV_ERR_NOTREADY ? FAPI_ERR_NOTREADY
                                                                  : FAPI_ERROR;
}

/* DH_ENTROPY (6.6): Bytes eines Treibers (VIORNG.SYS) in den Pool von
   FAPI_RANDOM mischen - wie ENTMIX in start.asm drehen und verknuepfen */
void __far ent_feed(unsigned sel, unsigned off, unsigned n)
{
    unsigned char __far *p = MK_FP(sel, off);
    unsigned i, k;
    unsigned long v;

    if (n > 256)
        n = 256;
    for (i = 0; i < n; i++) {
        k = (ent_i++) & 7;
        v = ent_pool[k];
        v = (v << 7) | (v >> 25);
        ent_pool[k] = (v ^ p[i]) + 0x9E3779B9UL;
    }
}

unsigned long __far kf_mem_avail_kb(void);     /* k2thunk.c */

/* DH_PAGES (6.6): einzelne Seiten fuer den Balloon (VIOBAL.SYS) wie
   jede Anforderung (mem_alloc: ab 1 MB, fehlt eine, gibt der Platten-
   Cache ab). Nie aus dem konventionellen Speicher - der bleibt fuer den
   Notfall frei; die Reserve haelt der Treiber selbst ein. */
unsigned __far drv_pages(unsigned op, unsigned sel, unsigned off)
{
    unsigned long __far *v = MK_FP(sel, off);
    pg_t p;
    unsigned k;

    switch (op) {
    case 0:                             /* der Cache gibt zuerst seine    */
        for (k = 0; k < 256; k++) {     /* letzten (tiefsten) Seiten ab:  */
            if ((p = mem_alloc(1)) == 0 || p >= 0x100)
                break;                  /* weiterfordern, bis eine ueber  */
            mem_free(p, 1);             /* 1 MB frei wird                 */
            p = 0;
            if (!kf_reclaim(1))
                break;
        }
        v[0] = p;
        return p == 0;
    case 1:
        if (!v[0] || v[0] >= mem_top_pg() || !mem_used(v[0]))
            return 1;                   /* keine belegte Seite            */
        mem_free(v[0], 1);
        return 0;
    case 2:
        v[0] = mem_ram_kb();
        v[1] = mem_free_kb();
        v[2] = kf_mem_avail_kb();       /* Thunk: liegt im ersten Segment */
        return 0;
    case 3: {                           /* 6.9: Seite beschreiben         */
        unsigned d = (unsigned)v[1], n = (unsigned)(v[1] >> 16);
        unsigned short w[8];
        if (!v[0] || v[0] >= mem_top_pg() || !mem_used(v[0]) || d > 4096 || n > 4096 - d)
            return 1;
        if (n) {
            win_save(w);
            scratch2_map(PG_LIN(v[0]), 4095);
            far_copy(SCRATCH2, d, (unsigned)(v[2] >> 16), (unsigned)v[2], n);
            win_restore(w);
        }
        return 0;
    }
    }
    return 1;
}

/* DH_SETIRQ/DH_UNSETIRQ (6.6 hierher): bis zu drei Routinen je IRQ
   (start.asm irq_common ruft alle), damit PCI-Geraete verschiedener
   Treiber eine Leitung teilen koennen (QEMU/Proxmox: VirtIO-Platte,
   -SCSI und -Netz oft alle an IRQ 10/11, pegelgesteuert - ohne Teilen
   quittiert niemand das zweite Geraet: Interruptsturm). Teilen nur, wenn
   jeder Beteiligte es mit Bit 8 in BX anmeldet. */
extern unsigned short irq_hoff[48], irq_hcs[48], irq_hds[48];
static unsigned irq_shr;                /* Bit je IRQ: teilbar           */

unsigned __far irq_set(int d, unsigned irq, unsigned off)
{
    unsigned share = irq & 0x100, k, f;

    irq &= 0xFF;
    /* 0 Takt, 1 Tastatur, 2 Kaskade, 6 Diskette gehoeren dem Kernel */
    if (d < 0 || irq > 15 || irq < 3 || irq == 6)
        return 1;
    for (k = 0; k < 3 && irq_hcs[(k << 4) + irq]; k++)
        if (irq_hcs[(k << 4) + irq] == DRVC_SEL(d))
            return 1;
    if (k == 3 || (k && !(share && (irq_shr & (1u << irq)))))
        return 1;
    if (!k) {
        res_claim(d, RES_IRQ, irq, 1);
        irq_shr = share ? irq_shr | (1u << irq) : irq_shr & ~(1u << irq);
    }
    f = irq_off();
    irq_hoff[(k << 4) + irq] = off;
    irq_hds[(k << 4) + irq] = DRVD_SEL(d);
    irq_hcs[(k << 4) + irq] = DRVC_SEL(d);
    irq_restore(f);
    return 0;
}

unsigned __far irq_unset(int d, unsigned irq)
{
    unsigned k, f;

    if (d < 0 || irq > 15)
        return 1;
    for (k = 0; k < 3 && irq_hcs[(k << 4) + irq] != DRVC_SEL(d); k++)
        ;
    if (k == 3)
        return 1;
    f = irq_off();
    for (; k < 2; k++) {                /* Rest nachruecken               */
        irq_hoff[(k << 4) + irq] = irq_hoff[((k + 1) << 4) + irq];
        irq_hds[(k << 4) + irq] = irq_hds[((k + 1) << 4) + irq];
        irq_hcs[(k << 4) + irq] = irq_hcs[((k + 1) << 4) + irq];
    }
    irq_hcs[32 + irq] = 0;
    irq_restore(f);
    res_free(d, RES_IRQ, irq);
    return irq_hcs[irq] ? 2 : 0;
}
