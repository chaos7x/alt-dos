/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MOUSE.SYS - Maustreiber
 *
 * Wie MOUSE.COM von Microsoft sucht der Treiber selbst, was da ist: erst
 * eine PS/2-Maus am Hilfsport des Tastaturcontrollers (IRQ 12), dann die
 * serielle Microsoft-Maus (und Logitech mit dritter Taste) an COM1 und
 * COM2, zuletzt die Busmaus (InPort von Microsoft, Logitech) an 23Ch.
 * /PS2, /COM1, /COM2, /BUS legen fest, was gesucht wird; /IRQ:n den
 * Interrupt der Busmaus (sonst gesucht, Rueckfall 5).
 *
 * PS/2: Waehrend der Erkennung maskiert der Kernel die Tastatur (DevHlp
 * KbdLock), sonst holt deren Interruptroutine die Antworten des
 * Controllers aus Port 60h ab. Erst lesen: Status FFh = kein Controller;
 * dann "Hilfsport pruefen" (A9h, Antwort 00h = da), Maus zuruecksetzen
 * (FFh -> FAh AAh 00h), Vorgaben (F6h), Meldungen an (F4h) und im
 * Steuerbyte den Interrupt des Hilfsports einschalten. Pakete (3 Byte):
 *   Byte 1: Yueberl Xueberl Yvorz Xvorz 1 M R L   Byte 2: dx   Byte 3: dy
 * dy ist bei PS/2 positiv nach oben, der Kernel will es nach unten.
 *
 * Mausrad (6.8): Eine PS/2-Maus nach Art der IntelliMouse schaltet um, wenn
 * die Abtastrate nacheinander auf 200, 100 und 80 gestellt wird, und nennt
 * danach die Kennung 03h statt 00h; andere Maeuse merken nichts davon. Das
 * Paket hat dann ein viertes Byte: Rasten des Rads, -8..7, > 0 zum Benutzer
 * hin. Faellt die Maus zurueck (Schlaf), faellt das auf: Das erste Byte
 * eines Pakets (Bit 3 gesetzt, oben 00) ist als viertes unmoeglich. Seriell
 * meldet sich so eine Maus mit "MZ" und schickt immer vier Byte: im letzten
 * Bit 0-3 das Rad, Bit 4 die mittlere Taste. /NOWHEEL laesst das weg.
 *
 * Unter VMware, QEMU und Proxmox (6.10): Der Wirt nennt statt der Schritte
 * die Stelle im Bild, der Zeiger wandert frei zwischen beiden (chip/
 * vmmouse.h). Die PS/2-Pakete kuendigen dann nur an, vm_drain holt die
 * Ereignisse und meldet sie mit DH_MOUABS. Will die Sitzung vorn Schritte
 * (DOS-Box in Grafik: Spiele), sagt der Kernel das im Ergebnis, und der
 * Treiber schaltet auf die PS/2-Maus zurueck; ebenso sagt er bei
 * DH_MOUEVENT2, wenn es wieder Stellen sein duerfen. /NOVM laesst es weg.
 *
 * Erkennung, erst lesen: Ein UART (8250/16450/16550) hat im Interrupt-
 * Identifikationsregister (Basis+2) die Bits 4-5 und im Modem-Steuer-
 * register (Basis+4) die Bits 5-7 immer 0; ein freier Port liefert FFh.
 * Erst dann wird die Schnittstelle auf 1200 Baud, 7N1 gestellt und die
 * Maus per DTR/RTS zurueckgesetzt - sie antwortet mit 'M' (Logitech:
 * "M3"). DEVICE=MOUSE.SYS /COM1 bzw. /COM2 prueft nur diesen Port.
 *
 * Datenformat (3 Byte, 7 Bit): das erste hat Bit 6 gesetzt.
 *   Byte 1: 1 L R Y7 Y6 X7 X6    Byte 2: X5..X0    Byte 3: Y5..Y0
 * Logitech haengt bei gedrueckter oder losgelassener mittlerer Taste ein
 * viertes Byte an (Bit 5 = Mitte). Bewegungen sind vorzeichenbehaftet,
 * Y positiv nach unten - wie der Kernel es erwartet (DevHlp MouEvent).
 *
 * Busmaus, InPort (Microsoft, 23Ch oder 238h): Adressregister Basis+0,
 * Daten Basis+1, Kennung Basis+2 - liefert abwechselnd DEh und die
 * Version, die Erkennung liest also nur. Register 0 Status (Bit 2 links,
 * 1 Mitte, 0 rechts), 1 dx, 2 dy, 7 Modus (Bit 0-2 Takt, 1 = 30 Hz;
 * Bit 4 Interrupt im Takt; Bit 5 halten, solange gelesen wird).
 * Logitech (23Ch, ein 8255): Daten Basis+0, Kennung Basis+1 (freies
 * Register, Probe mit A5h/5Ah erst nach dem Lesen: Ports ganz FFh = nichts
 * da), Steuerung Basis+2 (80h/A0h/C0h/E0h waehlen dx/dy unten/oben,
 * Bit 4 sperrt den Interrupt), Konfiguration Basis+3 (91h). Tasten im
 * oberen Byte von dy, Bit 7-5 links/Mitte/rechts, gedrueckt = 0.
 * Beide melden sich im Takt; der IRQ (Steckbruecke) wird gefunden, indem
 * der Treiber das Anforderungsregister (IRR) des PIC mit und ohne
 * Interrupt der Karte vergleicht (maskierte IRQs stehen dort trotzdem).
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"     /* MOU_* */
#include "drvinfo.h"
#ifdef CPU386
#include "chip/vmmouse.h"
#endif

#define RBR(b)  (b)                     /* Empfangspuffer (DLAB 0)      */
#define DLL(b)  (b)                     /* Teiler unten (DLAB 1)        */
#define IER(b)  ((b) + 1)
#define DLM(b)  ((b) + 1)
#define IIR(b)  ((b) + 2)
#define LCR(b)  ((b) + 3)
#define MCR(b)  ((b) + 4)
#define LSR(b)  ((b) + 5)

#define MCR_DTR  0x01
#define MCR_RTS  0x02
#define MCR_OUT2 0x08                   /* Interrupt zum PIC durchlassen */

static const unsigned com_port[2] = { 0x3F8, 0x2F8 };
static const unsigned com_irq[2]  = { 4, 3 };

#define KBC_DATA    0x60
#define KBC_STAT    0x64                /* lesen: Status, schreiben: Befehl */
#define KS_OBF      0x01                /* Byte fuer uns da             */
#define KS_IBF      0x02                /* Controller noch belegt       */
#define KS_AUX      0x20                /* Byte kommt vom Hilfsport     */

static unsigned base, irq;              /* base 0 und irq 12: PS/2      */
static unsigned char bus;               /* 1 InPort, 2 Logitech         */
static unsigned char nbtn;
static unsigned char pk[4], pn;         /* Paket im Aufbau              */
static unsigned char wheel;             /* Rad: Pakete zu vier Byte     */
static unsigned char nowheel;           /* /NOWHEEL                     */
static volatile unsigned char ack_skip;  /* DRV_RESUME: FAh der Maus kommt */
static unsigned char btn;               /* Tasten zuletzt (MOU_*)       */
static char line[128];
#ifdef CPU386
static struct vmmouse vm;               /* vm.on: der Wirt nennt Stellen */
static unsigned char vm_ok;             /* der Wirt kann es              */
static unsigned char vm_skip;           /* Rest eines PS/2-Pakets, das nur
                                           ankuendigte                   */
static unsigned vm_due, vm_bad;         /* s. vm_packet                  */
#endif

/* ---- PS/2 ---------------------------------------------------------- */
static int kbc_wait_in(void)            /* bis der Controller annimmt   */
{
    unsigned start = ticks();
    while (inp(KBC_STAT) & KS_IBF)
        if ((unsigned)(ticks() - start) > 10)
            return -1;
    return 0;
}

static int kbc_cmd(unsigned char c)
{
    if (kbc_wait_in())
        return -1;
    outp(KBC_STAT, c);
    return 0;
}

static int kbc_data(unsigned char c)
{
    if (kbc_wait_in())
        return -1;
    outp(KBC_DATA, c);
    return 0;
}

/* naechstes Byte, t Takte warten; -1 = keins */
static int kbc_read(unsigned t)
{
    unsigned start = ticks();
    while (!(inp(KBC_STAT) & KS_OBF))
        if ((unsigned)(ticks() - start) > t)
            return -1;
    return inp(KBC_DATA);
}

/* Befehl an die Maus (D4h davor), Bestaetigung FAh abwarten */
static int aux_cmd(unsigned char c)
{
    if (kbc_cmd(0xD4) || kbc_data(c))
        return -1;
    return kbc_read(30) == 0xFA ? 0 : -1;
}

/* Rad einschalten (s. oben) -> 1 = die Maus hat eins */
static int ps2_wheel(void)
{
    static const unsigned char seq[] = { 200, 100, 80 };
    unsigned i;
    int id;

    if (nowheel)
        return 0;
    for (i = 0; i < sizeof(seq); i++)
        if (aux_cmd(0xF3) || aux_cmd(seq[i]))
            return 0;
    if (aux_cmd(0xF2))
        return 0;
    id = kbc_read(10);
    aux_cmd(0xF3);                      /* Rate wie nach F6h            */
    aux_cmd(100);
    return id == 3 || id == 4;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim Start */
static unsigned ps2_probe(void)
{
    int cb, r;

    if (inp(KBC_STAT) == 0xFF)
        return 0;                       /* kein Controller              */
    while (inp(KBC_STAT) & KS_OBF)      /* Reste abholen                */
        inp(KBC_DATA);
    if (kbc_cmd(0x20) || (cb = kbc_read(10)) < 0)
        return 0;                       /* Steuerbyte lesen             */
    if (kbc_cmd(0xA9) || kbc_read(10) != 0x00)
        return 0;                       /* kein Hilfsport (AT-Controller) */
    if (kbc_cmd(0xA8))                  /* Hilfsport an                 */
        return 0;
    while (kbc_read(2) >= 0)            /* Reste der Maus (nach DEVLOAD /U) */
        ;
    if (aux_cmd(0xFF) ||                /* Reset; Selbsttest bis 1 s    */
        kbc_read(100) != 0xAA) {
        kbc_cmd(0xA7);                  /* keine Maus: Hilfsport aus    */
        return 0;
    }
    kbc_read(10);                       /* Kennung 00h                  */
    if (aux_cmd(0xF6) || (wheel = (unsigned char)ps2_wheel(), aux_cmd(0xF4))) {
        kbc_cmd(0xA7);
        return 0;
    }
    /* Steuerbyte: Interrupt des Hilfsports an (Bit 1), Hilfsport nicht
       gesperrt (Bit 5 aus) */
    if (kbc_cmd(0x60) || kbc_data((unsigned char)((cb | 0x02) & ~0x20)))
        return 0;
    r = 3;                              /* L, R und M im Protokoll      */
    return (unsigned)r;
}
#pragma code_seg("_TEXT", "CODE")

#ifdef CPU386
/* Der Wirt macht nicht mehr mit: ab jetzt gewoehnliche PS/2-Maus */
static void vm_giveup(void)
{
    vmm_off(&vm);
    vm_ok = 0;
}

static void vm_start(void)
{
    vm_due = vm_bad = 0;
    if (!vmm_on(&vm))
        vm_ok = 0;
}

/* alles abholen, was wartet (IF aus) */
static void vm_drain(void)
{
    unsigned i, b;
    int r = 0;

    for (i = 0; i < 64 && (r = vmm_next(&vm)) > 0; i++) {
        vm_due++;
        vm_bad = 0;
        b = vm.buttons | ((unsigned)vm.wheel << 8);
        btn = vm.buttons;
        if (vm.rel)                     /* der Wirt hat selbst umgestellt */
            devhlp(DH_MOUEVENT2, 0 - vm.y, b, vm.x);
        else if (devhlp(DH_MOUABS, vm.y, b, vm.x) == MOUR_REL) {
            vmm_off(&vm);
            vm_skip = 1;
            return;
        }
    }
    if (r < 0) {                        /* Schlange kaputt: neu anfangen */
        vm_skip = 1;
        vm_start();
    }
}

/* Ein PS/2-Paket ist da, waehrend der Wirt Stellen nennen soll. Jedes
   Ereignis schickt eins; kommen sie laufend ohne Ereignis, benutzt der
   Wirt doch die PS/2-Maus */
static void vm_packet(void)
{
    if (vm_due)
        vm_due--;
    else if (++vm_bad >= 40)
        vm_giveup();
}
#endif

static void ps2_irq(void)
{
    unsigned char st, c;
    unsigned r;
    int dx, dy, w;

    while (((st = inp(KBC_STAT)) & (KS_OBF | KS_AUX)) == (KS_OBF | KS_AUX)) {
        c = inp(KBC_DATA);
        if (ack_skip && pn == 0 && c == 0xFA) {
            ack_skip = 0;               /* Antwort auf F4h (Aufwachen)  */
            continue;
        }
#ifdef CPU386
        if (vm.on)
            vm_drain();
#endif
        if (pn == 0 && !(c & 0x08))
            continue;                   /* Bit 3 im ersten Byte immer 1 */
        w = 0;
        if (pn == 3 && (c & 0xC8) == 0x08) {
            wheel = 0;                  /* Maus sendet wieder drei Byte */
            pk[0] = c;                  /* (das letzte Paket faellt weg) */
            pn = 1;
            continue;
        }
        pk[pn++] = c;
        if (pn < (wheel ? 4 : 3))
            continue;
        pn = 0;
#ifdef CPU386
        if (vm_skip) {
            vm_skip = 0;
            continue;
        }
        if (vm.on) {
            vm_packet();
            continue;
        }
#endif
        if (wheel)                      /* unteres Halbbyte mit Vorzeichen */
            w = (signed char)(pk[3] << 4) >> 4;
        if (pk[0] & 0xC0) {             /* Ueberlauf: Bewegung verwerfen */
            if (w)
                devhlp(DH_MOUEVENT2, 0, btn | (w << 8), 0);
            continue;
        }
        dx = pk[1] - ((pk[0] & 0x10) ? 256 : 0);
        dy = pk[2] - ((pk[0] & 0x20) ? 256 : 0);
        btn = (unsigned char)(pk[0] & 0x07);    /* L R M = MOU_*        */
        r = devhlp(DH_MOUEVENT2, (unsigned)-dy, btn | (w << 8), (unsigned)dx);
#ifdef CPU386
        if (r == MOUR_ABS && vm_ok && !btn)
            vm_start();
#endif
    }
}

#ifdef CPU386
/* Gibt es einen Wirt mit freier Maus? Der Kernel muss DH_MOUABS kennen */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim Start */
static void vm_init(const char __far *args)
{
    vm_ok = 0;
    vm_skip = 0;
    if (has_opt(args, "/NOVM") || devhlp(DH_VERSION, 0, DHV_DDI, 0) < 0x010D ||
        (!vmm_guest() && pci_find(0x15AD, 0xFFFF, 0) == 0xFFFF) || !vmm_here(&vm))
        return;
    cli();
    vm_ok = 1;
    vm_start();
    sti();
    if (vm_ok)
        dputs("  Zeiger wandert frei zwischen Wirt und AT-DOS (VMware-Maus)\n");
}
#pragma code_seg("_TEXT", "CODE")
#endif

/* ---- seriell ------------------------------------------------------- */
/* Lesen: sieht der Port wie ein UART aus? */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim Start */
static int looks_like_uart(unsigned b)
{
    unsigned char iir = inp(IIR(b)), mcr = inp(MCR(b));
    if (iir == 0xFF || mcr == 0xFF)
        return 0;
    return !(iir & 0x30) && !(mcr & 0xE0);
}
#pragma code_seg("_TEXT", "CODE")

/* Beide Schnittstellen zugleich pruefen (Maske m: Bit i = COM i+1):
   einstellen, Maus stromlos (DTR/RTS aus), dann an - eine Microsoft-Maus
   meldet sich mit 'M' (Logitech danach '3'). Frueher Port fuer Port mit
   fester Wartezeit (0,9 s beim Start); jetzt eine gemeinsame Pause und
   Schluss, sobald eine Maus geantwortet hat. -> Port-Index, Tasten in *nb;
   -1 = keine. Ports ohne Maus bekommen DTR/RTS wieder weg. */
static unsigned probe_nb;                /* Tasten der gefundenen Maus   */
static unsigned char probe_wh;           /* ... hat ein Rad ("MZ")       */
static unsigned char com_seen;           /* Bit i: an COM i+1 ist ein UART */

#pragma code_seg("ITEXT", "ICODE")   /* nur beim Start */
static int probe_all(unsigned m)
{
    unsigned start, i, b, got[2], three[2], hit = 0;
    int r = -1;
    unsigned char c;

    for (i = 0; i < 2; i++) {
        got[i] = three[i] = 0;
        if (!(m & (1u << i)) || !looks_like_uart(com_port[i])) {
            m &= ~(1u << i);
            continue;
        }
        com_seen |= (unsigned char)(1u << i);
        b = com_port[i];
        outp(IER(b), 0x00);             /* keine Interrupts             */
        outp(LCR(b), 0x80);             /* DLAB                         */
        outp(DLL(b), 96);               /* 115200 / 1200                */
        outp(DLM(b), 0);
        outp(LCR(b), 0x02);             /* 7 Bit, keine Paritaet, 1 Stopp */
        outp(MCR(b), 0x00);             /* DTR/RTS aus: Maus ohne Strom  */
    }
    if (!m)
        return -1;
    delay(15);
    for (i = 0; i < 2; i++)
        if (m & (1u << i)) {
            b = com_port[i];
            while (inp(LSR(b)) & 1)     /* Reste wegwerfen              */
                inp(RBR(b));
            outp(MCR(b), MCR_DTR | MCR_RTS);    /* an: Maus meldet sich */
        }
    start = ticks();
    /* bis 250 ms auf 'M'; danach noch 50 ms fuer die '3' (1200 Baud:
       ein Zeichen braucht ~7 ms) */
    while ((unsigned)(ticks() - start) < (hit ? hit + 5 : 25)) {
        for (i = 0; i < 2; i++) {
            if (!(m & (1u << i)) || !(inp(LSR(com_port[i])) & 1))
                continue;
            c = inp(RBR(com_port[i]));
            if (c == 'M') {
                got[i] = 1;
                if (!hit)
                    hit = ticks() - start + 1;
            } else if (got[i] == 1 && !three[i] && (c == '3' || c == 'Z'))
                three[i] = c;           /* direkt nach dem M            */
            else if (got[i])
                got[i] = 2;             /* PnP-Kennung: nicht mehr       */
        }
    }
    for (i = 0; i < 2; i++)
        if (m & (1u << i)) {
            if (r < 0 && got[i]) {
                r = (int)i;
                probe_nb = three[i] ? 3 : 2;
                probe_wh = (unsigned char)(three[i] == 'Z');
            } else
                outp(MCR(com_port[i]), 0x00);
        }
    return r;
}
#pragma code_seg("_TEXT", "CODE")

/* ---- Busmaus ------------------------------------------------------- */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim Start */
static int inport_id(unsigned b)        /* nur lesen                    */
{
    unsigned char x = inp(b + 2), y = inp(b + 2), z = inp(b + 2);
    return x == z && x != y && (x == 0xDE || y == 0xDE);
}
#pragma code_seg("_TEXT", "CODE")

static void inport_mode(unsigned char m)
{
    outp(base, 7);
    outp(base + 1, m);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim Start */
static int logi_probe(unsigned b)
{
    unsigned i;
    for (i = 0; i < 4 && inp(b + i) == 0xFF; i++)
        ;
    if (i == 4)
        return 0;                       /* nichts am Bus                */
    outp(b + 3, 0x91);                  /* 8255: Konfiguration          */
    outp(b + 1, 0xA5);
    if (inp(b + 1) != 0xA5)
        return 0;
    outp(b + 1, 0x5A);
    if (inp(b + 1) != 0x5A)
        return 0;
    outp(b + 3, 0x90);
    outp(b + 2, 0x10);                  /* Interrupt aus                */
    return 1;
}
#pragma code_seg("_TEXT", "CODE")

static void bus_irqs(int on)
{
    if (bus == 1)
        inport_mode(on ? 0x11 : 0x00);
    else
        outp(base + 2, on ? 0x00 : 0x10);
}

/* IRR beider PICs, oder-verknuepft ueber t Takte */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim Start */
static unsigned irr_scan(unsigned t)
{
    unsigned start = ticks(), r = 0;
    outp(0x20, 0x0A);                   /* OCW3: IRR lesen              */
    outp(0xA0, 0x0A);
    while ((unsigned)(ticks() - start) < t)
        r |= inp(0x20) | ((unsigned)inp(0xA0) << 8);
    return r;
}
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim Start */
static unsigned bus_find_irq(void)
{
    static const unsigned char cand[] = { 2, 3, 4, 5, 7 };
    unsigned off, on, i, n = 0, found = 0;
    off = irr_scan(10);                 /* ohne Karte                   */
    bus_irqs(1);
    on = irr_scan(10);
    bus_irqs(0);
    on &= ~off;
    for (i = 0; i < sizeof(cand); i++) {
        unsigned bit = cand[i] == 2 ? 0x200 : 1u << cand[i];  /* 2 = 9 */
        if (on & bit) {
            found = cand[i] == 2 ? 9 : cand[i];
            n++;
        }
    }
    return n == 1 ? found : 0;
}
#pragma code_seg("_TEXT", "CODE")

static void bus_irq(void)
{
    unsigned char b;
    int dx, dy;

    if (bus == 1) {
        inport_mode(0x31);              /* halten                       */
        outp(base, 1);
        dx = (signed char)inp(base + 1);
        outp(base, 2);
        dy = (signed char)inp(base + 1);
        outp(base, 0);
        b = inp(base + 1);
        inport_mode(0x11);
        b = (unsigned char)(((b & 4) ? MOU_LEFT : 0) | ((b & 2) ? MOU_MIDDLE : 0) |
                            ((b & 1) ? MOU_RIGHT : 0));
    } else {
        outp(base + 2, 0x80);
        dx = inp(base) & 0x0F;
        outp(base + 2, 0xA0);
        dx = (signed char)(dx | ((inp(base) & 0x0F) << 4));
        outp(base + 2, 0xC0);
        dy = inp(base) & 0x0F;
        outp(base + 2, 0xE0);
        b = inp(base);
        dy = (signed char)(dy | ((b & 0x0F) << 4));
        b = (unsigned char)~b;
        b = (unsigned char)(((b & 0x80) ? MOU_LEFT : 0) | ((b & 0x40) ? MOU_MIDDLE : 0) |
                            ((b & 0x20) ? MOU_RIGHT : 0));
        outp(base + 2, 0x00);           /* Interrupt wieder an          */
    }
    if (dx || dy || b != btn) {
        btn = b;
        devhlp(DH_MOUEVENT, (unsigned)dy, btn, (unsigned)dx);
    }
}

/* Busmaus suchen; -> 1 gefunden (base, bus, nbtn, irq gesetzt) */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim Start */
static int bus_probe(const char __far *args)
{
    static const unsigned char opt_irq[] = { 2, 3, 4, 5, 7, 9 };
    static const char *opt_txt[] = { "/IRQ:2", "/IRQ:3", "/IRQ:4", "/IRQ:5", "/IRQ:7", "/IRQ:9" };
    unsigned i;

    if (inport_id(0x23C))
        base = 0x23C, bus = 1;
    else if (inport_id(0x238))
        base = 0x238, bus = 1;
    else if (logi_probe(0x23C))
        base = 0x23C, bus = 2;
    else
        return 0;
    if (bus == 1) {
        outp(base, 0x80);               /* InPort zuruecksetzen         */
        inport_mode(0x00);
    }
    nbtn = bus == 1 ? 2 : 3;
    irq = 0;
    for (i = 0; i < sizeof(opt_irq); i++)
        if (has_opt(args, opt_txt[i]))
            irq = opt_irq[i];
    if (!irq)
        irq = bus_find_irq();
    if (!irq)
        irq = 5;
    return 1;
}
#pragma code_seg("_TEXT", "CODE")

/* Interrupt: Bytes abholen, Pakete zusammensetzen */
static void mou_irq(unsigned n)
{
    unsigned char c, b;
    int dx, dy;

    if (n == 12) {
        ps2_irq();
        return;
    }
    if (bus) {
        bus_irq();
        return;
    }
    while (inp(LSR(base)) & 1) {
        c = inp(RBR(base));
        if (c & 0x40) {                 /* Anfang eines Pakets          */
            pk[0] = c;
            pn = 1;
            continue;
        }
        if (pn == 0)
            continue;                   /* noch nicht synchron          */
        if (pn == 3 && wheel) {         /* Rad und mittlere Taste       */
            b = (unsigned char)((btn & ~MOU_MIDDLE) | ((c & 0x10) ? MOU_MIDDLE : 0));
            dx = (signed char)(c << 4) >> 4;
            if (b != btn || dx) {
                btn = b;
                devhlp(DH_MOUEVENT2, 0, btn | (dx << 8), 0);
            }
            pn = 0;
            continue;
        }
        if (pn == 3) {                  /* Logitech: mittlere Taste     */
            b = (unsigned char)((btn & ~MOU_MIDDLE) | ((c & 0x20) ? MOU_MIDDLE : 0));
            if (b != btn) {
                btn = b;
                devhlp(DH_MOUEVENT, 0, btn, 0);
            }
            pn = 0;
            continue;
        }
        pk[pn++] = c;
        if (pn < 3)
            continue;
        dx = (signed char)(((pk[0] & 0x03) << 6) | (pk[1] & 0x3F));
        dy = (signed char)(((pk[0] & 0x0C) << 4) | (pk[2] & 0x3F));
        btn = (unsigned char)((btn & MOU_MIDDLE) |
                              ((pk[0] & 0x20) ? MOU_LEFT : 0) |
                              ((pk[0] & 0x10) ? MOU_RIGHT : 0));
        devhlp(DH_MOUEVENT, (unsigned)dy, btn, (unsigned)dx);
        if (nbtn < 3)
            pn = 0;                     /* kein viertes Byte erwartet   */
    }
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim Start */
static void init(void)
{
    struct drv_req __far *r = REQ;
    int i, only = -1;
    char *p;

    r->units = 0;
    wheel = 0;
    nowheel = (unsigned char)has_opt(r->args, "/NOWHEEL");
    if (has_opt(r->args, "/COM1"))
        only = 0;
    else if (has_opt(r->args, "/COM2"))
        only = 1;
    else if (has_opt(r->args, "/PS2"))
        only = 2;
    else if (has_opt(r->args, "/BUS"))
        only = 3;
    base = 0;
    bus = 0;
    com_seen = 0;
    pn = 0;
    btn = 0;
    if (only < 0 || only == 2) {        /* zuerst PS/2                  */
        devhlp(DH_KBDLOCK, 0, 1, 0);
        nbtn = (unsigned char)ps2_probe();
        if (nbtn && set_irq(12, mou_irq) == 0) {
            devhlp(DH_KBDLOCK, 0, 2, 0);    /* Tastatur frei, AUX an    */
            dputs(wheel ? "  PS/2-Maus mit Rad, IRQ 12\n" :
                          "  PS/2-Maus am Tastaturcontroller, IRQ 12\n");
            devhlp(DH_MOUREG, 0, nbtn | 0x400, 12);
#ifdef CPU386
            vm_init(r->args);
#endif
            irq = 12;
            r->status = DRV_OK;
            return;
        }
        if (nbtn) {                     /* IRQ 12 belegt: Hilfsport aus */
            kbc_cmd(0xA7);
            dputs("  MOUSE.SYS: PS/2-Maus gefunden, aber IRQ 12 belegt\n");
        }
        devhlp(DH_KBDLOCK, 0, 0, 0);
        nbtn = 0;
    }
    if (only < 2) {
        i = probe_all(only < 0 ? 3 : 1u << only);
        if (i >= 0) {
            nbtn = (unsigned char)probe_nb;
            wheel = (unsigned char)(probe_wh && !nowheel);
            base = com_port[i];
            irq = com_irq[i];
        }
    }
    if (!base && (only < 0 || only == 3) && bus_probe(r->args)) {
        p = scat(line, bus == 1 ? "  Busmaus (Microsoft InPort) an " :
                                  "  Busmaus (Logitech) an ");
        p = hex(p, base, 3);
        p = scat(p, "h, IRQ ");
        p = udec(p, irq);
        if (set_irq(irq, mou_irq)) {
            scat(p, " belegt\n");
            dputs(line);
            r->status = DRV_ERR_NODEV;
            return;
        }
        scat(p, "\n");
        dputs(line);
        claim(RES_IO, base, 4);
        btn = 0;
        bus_irqs(1);
        devhlp(DH_MOUREG, 0, nbtn | (bus == 1 ? 0x300 : 0x100), irq);
        r->status = DRV_OK;
        return;
    }
    if (!base) {
        /* Welche COM-Ports da sind, gehoert zur Meldung: ohne Schnittstelle
           (abgeschaltet, Karte fehlt - neuere 86Box-Staende) hilft kein
           Umstecken der Maus. */
        p = scat(line, "  MOUSE.SYS: keine Maus gefunden");
        if (only < 2) {
            if (!com_seen)
                p = scat(p, only < 0 ? ", keine COM-Schnittstelle vorhanden" :
                                       ", COM-Schnittstelle nicht vorhanden");
            else {
                p = scat(p, ", ohne Antwort: COM");
                p = scat(p, com_seen == 3 ? "1 und COM2" : com_seen == 1 ? "1" : "2");
            }
        }
        scat(p, "\n");
        dputs(line);
        r->status = DRV_ERR_NODEV;
        return;
    }
    p = scat(line, wheel ? "  Serielle Maus mit Rad an COM" : nbtn == 3 ? "  Serielle Maus (Logitech, 3 Tasten) an COM" :
                               "  Serielle Maus (Microsoft, 2 Tasten) an COM");
    *p++ = (char)('1' + i);
    p = scat(p, ", IRQ ");
    p = udec(p, irq);
    if (set_irq(irq, mou_irq)) {
        scat(p, " belegt\n");
        dputs(line);
        r->status = DRV_ERR_NODEV;
        return;
    }
    scat(p, "\n");
    dputs(line);
    claim(RES_IO, base, 8);
    pn = 0;
    btn = 0;
    while (inp(LSR(base)) & 1)          /* 'M' usw. wegwerfen           */
        inp(RBR(base));
    outp(MCR(base), MCR_DTR | MCR_RTS | MCR_OUT2);
    outp(IER(base), 0x01);              /* Interrupt bei empfangenem Byte */
    devhlp(DH_MOUREG, 0, nbtn | 0x200, irq);
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;
    unsigned char st;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_INPUT, base || bus ? DRVB_ISA : DRVB_OTHER,
                     DRVF_IRQ | DRVF_SUSPEND | DRVF_DEINIT,
                     bus ? "Busmaus\0\0" : base ? "Serielle Maus" : "PS/2-Maus\0", base, irq, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Maus schweigt      */
        if (irq == 12 && !base && !bus) {
#ifdef CPU386
            if (vm.on)
                vmm_off(&vm);
            vm_ok = 0;
#endif
            devhlp(DH_KBDLOCK, 0, 1, 0);
            aux_cmd(0xF5);              /* Maus sendet nichts mehr        */
            kbc_cmd(0xA7);              /* Hilfsport aus                  */
            devhlp(DH_KBDLOCK, 0, 0, 0);
        } else if (bus)
            bus_irqs(0);
        else if (base) {
            outp(IER(base), 0x00);
            outp(MCR(base), 0x00);
        }
        r->status = DRV_OK;
        break;
    case DRV_SUSPEND:                   /* APM (6.6): nichts zu tun      */
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* nach dem Aufwachen wie beim Start */
        pn = 0;
        if (irq == 12 && !base && !bus) {
            /* Steuerbyte und Hilfsport stellt das BIOS her; die Maus
               selbst kann nach dem Schlaf schweigen: Senden wieder an.
               (Steuerbyte neu schreiben liess in QEMU ein Byte als
               Taste durch.) Das FAh der Maus darf nicht als erstes
               Byte eines Pakets gelten (Bit 3 gesetzt) - sonst bleiben
               alle Pakete verschoben. */
            ack_skip = 1;               /* holt meist die Interruptroutine */
            devhlp(DH_KBDLOCK, 0, 1, 0);
            if (!nowheel) {             /* Rad wieder an; mehrere Antworten: */
                st = inp(0xA1);         /* IRQ 12 solange zu             */
                outp(0xA1, st | 0x10);
                aux_cmd(0xF5);          /* erst Ruhe                     */
                wheel = (unsigned char)ps2_wheel();
                pn = 0;
                outp(0xA1, st);
            }
            aux_cmd(0xF4);
            devhlp(DH_KBDLOCK, 0, 0, 0);
            ack_skip = 0;
#ifdef CPU386
            if (vm_ok) {                /* der Wirt hat es evtl. vergessen */
                st = inp(0xA1);
                outp(0xA1, st | 0x10);
                vm_skip = 0;
                vm_start();
                outp(0xA1, st);
            }
#endif
        } else if (bus)
            bus_irqs(1);
        else if (base) {
            outp(MCR(base), MCR_DTR | MCR_RTS | MCR_OUT2);
            outp(IER(base), 0x01);
        }
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
