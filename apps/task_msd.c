/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MSD.EXE - Systemdiagnose (Aufbau wie MSD von MS-DOS 6):
 *
 *   MSD [/S [Datei]]
 *
 * Vollbild mit 14 Knoepfen in zwei Spalten, daneben je zwei Zeilen Kurz-
 * angabe; Buchstabe, Pfeiltasten + Eingabe oder Mausklick oeffnen ein
 * Fenster mit Einzelheiten (rollt mit Pfeilen, Bild auf/ab und Mausrad).
 * Menueleiste (Alt, F10): Bericht speichern, Startdateien ansehen, neu
 * einlesen, Schwarzweiss. /S schreibt alles als Bericht auf die Standard-
 * ausgabe bzw. in die Datei.
 * Angaben kommen nur ueber das FAPI: DosSysInfo (Prozessor, BIOS,
 * Anschluesse, IRQs), DosMemInfo, DosQFSInfo, DosDiskInfo, DosBusInfo,
 * DosDrvInfo, DosNet, DosProc, USBD.SYS (UQ_LIST), MouOpen. Ausnahme:
 * gebunden unter DOS (DOS-Box) fragt "Speicher" DOS, XMS und EMS selbst,
 * PCI-Geraete nennt das PCI-BIOS (INT 1Ah), Texte stehen im ROM, VESA INT 10h.
 */
#include "../build/version.h"
#include "fapi.h"
#include "util.h"
#define NET_NO_PTON
#include "net.h"
#include "pcinames.h"
#ifdef DRVL_DDI
#include "../include/drv.h"
#include "../include/usbddi.h"
#endif

/* cpu = 3: auf main genau der 386 (486 meldet 4), auf 5.x (ohne CPU386)
   "386 oder neuer" - der 5.x-Kernel unterscheidet den 486 nicht */
#ifdef CPU386
#include "../include/cpuname.h"
static struct cpuname cn;               /* leer: kein CPUID (386, 486)    */
#define T386  "80386"
#define T386K "80386"
#define CPUN  (cn.s[0] ? cn.s : (char *)0)
#else
#define CPUN  (char *)0
#define T386  "80386 oder neuer"
#define T386K "80386+"
#endif

/* Knoepfe: links von oben nach unten, dann rechts */
enum { P_CPU, P_MEM, P_VID, P_NET, P_OS, P_MOU, P_DEV,
       P_DRV, P_LPT, P_COM, P_GUI, P_IRQ, P_TASK, P_SYS, NB };
#define NROW    7                       /* Knoepfe je Spalte              */
#define LW      66                      /* Zeilenbreite im Fenster        */
#define NL      150
#define SW1     22                      /* Kurzangabe: Platz links/rechts */
#define SW2     12
#define MK_FP(s, o) ((void __far *)(((unsigned long)(s) << 16) | (unsigned)(o)))

#ifdef DRVL_DDI
#define ROLLT "Pfeile, Bild auf/ab oder Mausrad rollen, Eingabe oder ESC schlie\xE1t"
#define MAUSH "Klick auf einen Knopf, Mausrad rollt im Fenster"
#else                                   /* 5.x kennt kein Mausrad         */
#define ROLLT "Pfeile oder Bild auf/ab rollen, Eingabe oder ESC schlie\xE1t"
#define MAUSH "Klick auf einen Knopf"
#endif

static struct fapi_sysinfo si;
static struct fapi_drvinfo di2;
static struct fapi_meminfo mi;
static struct fapi_fsinfo fi;
static struct fapi_diskinfo di;
static struct fapi_mouevent mev;
static struct fapi_pcidev pd;
static struct fapi_pnpdev pn;
static struct fapi_res rs;
static struct fapi_netif ni;
static struct fapi_proc pr;
static char args[FAPI_ARGLEN];
static char lines[NL][LW + 1], sum[NB][2][SW1 + 1], tmp[FAPI_PATHLEN + 40];
static char drv3[SW2 + 1];              /* Laufwerke: dritte Zeile        */
static unsigned nl, nbtn, R, ptr_on, mono, lvb, quit;

/* \0 am Ende: Platz fuer die Uebersetzung (docs/MEHRSPRACHIG.md) */
static const char *const bname[NB] = {
    "Computer...", "Speicher...", "Video...", "Netzwerk...", "Betriebssystem...",
    "Maus/Tastatur...\0", "Andere Ger\x84te...",
    "Laufwerke...", "LPT-Anschl\x81sse...", "COM-Anschl\x81sse...", "Oberfl\x84" "che...",
    "IRQ-Status...", "Programme...", "Treiber..." };
static const char *const bkey = "CSVNBMALPOFQRT";   /* mit den Texten uebersetzt */

/* ---- Text bauen ------------------------------------------------------- */
static char *ap(char *d, const char *s)    /* Zeilen hoechstens LW   */
{
    char *e = d + LW;
    while (*d)
        d++;
    while (*s && d < e)
        *d++ = *s++;
    *d = 0;
    return d;
}

/* v / 10 ohne 32-Bit-Hilfsroutine, Rest in *r */
static unsigned long div10(unsigned long v, unsigned *r)
{
    unsigned long q = 0, m = 0;
    int i;
    for (i = 31; i >= 0; i--) {
        m = (m << 1) | ((v >> i) & 1);
        if (m >= 10) {
            m -= 10;
            q |= 1UL << i;
        }
    }
    *r = (unsigned)m;
    return q;
}

static void apn(char *d, unsigned long v)
{
    static char b[12];
    unsigned i = 11, r;
    b[i] = 0;
    do {
        v = div10(v, &r);
        b[--i] = (char)('0' + r);
    } while (v);
    ap(d, b + i);
}

static void aphex(char *d, unsigned v)
{
    static char b[5];
    int i;
    for (i = 3; i >= 0; i--, v >>= 4)
        b[i] = "0123456789ABCDEF"[v & 15];
    b[4] = 0;
    ap(d, b);
}

static void aphex2(char *d, unsigned v)
{
    static char b[3];
    b[0] = "0123456789ABCDEF"[(v >> 4) & 15];
    b[1] = "0123456789ABCDEF"[v & 15];
    b[2] = 0;
    ap(d, b);
}


static const char *pci_kind(unsigned c, unsigned s)
{
    switch (c) {
    case 0x00: return s == 1 ? "VGA (alt)" : "Ger\x84t (alt)";
    case 0x01: return s == 0 ? "SCSI-Controller" : s == 1 ? "IDE-Controller" :
                      s == 2 ? "Diskettencontroller" : "Massenspeicher";
    case 0x02: return "Netzwerk";
    case 0x03: return s == 0 ? "VGA-Grafik" : "Grafik";
    case 0x04: return s == 1 ? "Audio" : "Multimedia";
    case 0x05: return "Speicher";
    case 0x06: return s == 0 ? "Host-Br\x81\x63ke" : s == 1 ? "ISA-Br\x81\x63ke" :
                      s == 4 ? "PCI-PCI-Br\x81\x63ke" : s == 7 ? "CardBus" : "Br\x81\x63ke";
    case 0x07: return "Kommunikation";
    case 0x08: return "Systemger\x84t";
    case 0x0C: return s == 3 ? "USB" : s == 5 ? "SMBus" : "Serieller Bus";
    }
    return "unbekannt";
}

/* "Name:   Wert"; ein zu langer Wert (PATH) geht in Folgezeilen weiter,
   umbrochen nach ';' oder ' ' */
static char *line(const char *a, const char *b)
{
    char *l, *first = 0;
    unsigned n, k, brk;
    do {
        if (nl >= NL)
            return first ? first : lines[NL - 1];
        l = lines[nl++];
        if (!first)
            first = l;
        l[0] = 0;
        ap(l, a);
        a = "";
        for (n = slen(l); b && n < 24; n++)
            l[n] = ' ';
        if (b && slen(b) > LW - n) {        /* passt nicht: Bruchstelle  */
            for (brk = 0, k = 0; k < LW - n; k++)
                if (b[k] == ';' || b[k] == ' ')
                    brk = k + 1;
            if (!brk)
                brk = LW - n;
        } else
            brk = b ? slen(b) : 0;
        for (k = 0; k < brk; k++)
            l[n++] = *b++;
        l[n] = 0;
    } while (b && *b);
    return first;
}

/* ISA-PnP-Geraete (vom Kernel beim Start eingestellt) */
static void pnp_lines(void)
{
    char v[80];
    unsigned i, k;
    if (DosBusInfo(BUS_PNP, 0, &pn) != 0)
        return;
    line("ISA-PnP:", 0);
    for (i = 0; DosBusInfo(BUS_PNP, i, &pn) == 0 && nl < NL; i++) {
        v[0] = 0;
        ap(v, "  ");
        k = slen(v);                    /* EISA-Kennung: 3 Buchstaben    */
        v[k] = (char)('@' + ((pn.lid[0] >> 2) & 31));
        v[k + 1] = (char)('@' + (((pn.lid[0] & 3) << 3) | (pn.lid[1] >> 5)));
        v[k + 2] = (char)('@' + (pn.lid[1] & 31));
        v[k + 3] = 0;
        aphex2(v, pn.lid[2]);
        aphex2(v, pn.lid[3]);
        for (k = 0; k < 4; k++)
            if (pn.io[k]) {
                ap(v, k ? ", " : "  ");
                aphex(v, pn.io[k]);
                ap(v, "h");
            }
        for (k = 0; k < 2; k++)
            if (pn.irq[k]) {
                ap(v, ", IRQ ");
                apn(v, pn.irq[k]);
            }
        for (k = 0; k < 2; k++)
            if (pn.dma[k] < 8 && pn.dma[k] != 4) {
                ap(v, ", DMA ");
                apn(v, pn.dma[k]);
            }
        if (pn.act == 2)
            ap(v, " (BIOS)");
        line(v, 0);
    }
}

static const char *fdname(unsigned t)
{
    return t == 1 ? "5,25\" 360 KB" : t == 2 ? "5,25\" 1,2 MB" : t == 3 ? "3,5\" 720 KB" :
           t == 4 ? "3,5\" 1,44 MB" : t == 5 ? "3,5\" 2,88 MB" : "keins";
}

/* ---- Einzelheiten je Knopf -------------------------------------------- */
/* erweiterter Speicher: aus der Speicherkarte (6.0), sonst INT 15h/88h */
static unsigned long ext_kb(void)
{
    return mi.total_kb32 > si.conv_kb ? mi.total_kb32 - si.conv_kb : si.ext_kb;
}

static int same_name(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* kommt b (Grossbuchstaben) in a vor? */
static int has(const char *a, const char *b)
{
    unsigned i;
    for (; *a; a++) {
        for (i = 0; b[i] && up(a[i]) == b[i]; i++)
            ;
        if (!b[i])
            return 1;
    }
    return 0;
}

struct kw { const char *k, *n; };

static const char *find_kw(const struct kw *t, const char *s)
{
    for (; t->k; t++)
        if (has(s, t->k))
            return t->n;
    return 0;
}

/* ---- Unter DOS (DOS-Box): was der Stub nicht liefert ------------------- */
#define NPCI    32
static struct fapi_pcidev pcis[NPCI];
static unsigned npci, pci_ok;           /* pci_ok: Liste ist gelesen      */

unsigned b_pci(void);                   /* PCI-BIOS da? 1 = ja            */
#pragma aux b_pci = "xor dx,dx" "mov ax,0B101h" "int 1Ah" "mov al,0" "jc q1" \
    "or ah,ah" "jnz q1" "cmp dx,4350h" "jne q1" "mov al,1" "q1:" "mov ah,0" \
    __value [__ax] __modify [__bx __cx __dx __si __di __es];
unsigned b_cfg(unsigned loc, unsigned reg);     /* Wort lesen             */
#pragma aux b_cfg = "mov ax,0B109h" "int 1Ah" "jnc r1" "mov cx,0FFFFh" "r1:" \
    __parm [__bx] [__di] __value [__cx] __modify [__ax __dx __si __es];
unsigned b_vesa(void __far *p);         /* 4Fh = ja                       */
#pragma aux b_vesa = "mov ax,4F00h" "int 10h" \
    __parm [__es __di] __value [__ax] __modify [__bx __cx __dx __si];

/* Alle Busse absuchen: das PCI-BIOS der Box nennt nur Bus 0 als letzten,
   die AGP-Karte sitzt hinter einer Bruecke - deren Bus dazunehmen */
static void pci_scan(void)
{
    struct fapi_pcidev *p;
    unsigned bus, last = 0, d, fn, loc, v, multi;

    npci = 0;
    pci_ok = 1;
    if (!b_pci())
        return;
    for (bus = 0; bus <= last; bus++)
        for (d = 0; d < 32; d++)
            for (fn = multi = 0; fn < (multi ? 8 : 1); fn++) {
                loc = bus << 8 | d << 3 | fn;
                v = b_cfg(loc, 0);
                if (!v || v == 0xFFFF)
                    continue;
                if (npci >= NPCI)
                    return;
                p = &pcis[npci++];
                p->loc = loc;
                p->vendor = v;
                p->device = b_cfg(loc, 2);
                p->progif = (unsigned char)(b_cfg(loc, 8) >> 8);
                v = b_cfg(loc, 10);
                p->sub = (unsigned char)v;
                p->cls = (unsigned char)(v >> 8);
                p->irq = (unsigned char)b_cfg(loc, 0x3C);
                v = b_cfg(loc, 14);
                if (!fn)
                    multi = v & 0x80;
                if ((v & 0x7F) == 1 && (v = b_cfg(loc, 0x18) >> 8) > last && v < 16)
                    last = v;
            }
}

/* i-tes PCI-Geraet nach pd, 0 = ok */
static unsigned pci_dev(unsigned i)
{
    if (si.kernel_kb)
        return DosBusInfo(BUS_PCI, i, &pd);
    if (!pci_ok)
        pci_scan();
    if (i >= npci)
        return 1;
    pd.loc = pcis[i].loc;
    pd.vendor = pcis[i].vendor;
    pd.device = pcis[i].device;
    pd.cls = pcis[i].cls;
    pd.sub = pcis[i].sub;
    pd.progif = pcis[i].progif;
    pd.irq = pcis[i].irq;
    return 0;
}

/* Text im ROM wie der Kernel (rom_str in kernel/k2misc.c): der laengste
   mit "BIOS", "(C)" oder "Copyright", sonst ueberwiegend Buchstaben */
static void rom_str(unsigned seg, unsigned len, char *out, unsigned max)
{
    unsigned char __far *p = MK_FP(seg, 0);
    unsigned i, s = 0, n = 0, al = 0, best = 0, bs = 0, c, kw = 0, pc = 0, bkw = 0, sp = 0, ks = 0;
    for (i = 0; i <= len - 1; i++) {
        c = i < len - 1 ? p[i] : 0;
        if (c >= 0x20 && c < 0x7F) {
            if (!n)
                s = i, al = 0, kw = 0, pc = 0, sp = 0;
            n++;
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
                al++;
            if (c == '%')
                pc = 1;
            if (c == ' ')
                sp = 1, al++;
            if (n >= 4 && p[i - 3] == 'B' && p[i - 2] == 'I' && p[i - 1] == 'O' && c == 'S' &&
                kw < 1)
                kw = 1;                     /* "BIOS" zaehlt weniger als  */
            if (n >= 4 && ((p[i - 2] == '(' && (p[i - 1] | 0x20) == 'c' && c == ')') ||
                           (p[i - 3] == 'r' && p[i - 2] == 'i' && p[i - 1] == 'g' && c == 'h'))) {
                if (kw < 2)                 /* ab hier zeigen: davor steht */
                    ks = c == ')' ? i - 2 : (i - 7 >= s ? i - 7 : s);  /* oft Muell */
                kw = 2;                     /* "(C)" / "Copyright"        */
            }
            continue;
        }
        /* Zeichensalat aussortieren: mindestens 8 Zeichen, ein Leerzeichen,
           zu drei Vierteln Buchstaben/Ziffern/Leerzeichen */
        if (n >= 8 && sp && al * 4 >= n * 3 && !pc && (kw > bkw || (kw == bkw && n > best))) {
            best = n, bs = s, bkw = kw;
            if (kw == 2 && ks > s) {        /* "(C)"/"Copyright" voran   */
                best -= ks - s;
                bs = ks;
            }
        }
        n = 0;
    }
    if (best >= max)
        best = max - 1;
    for (i = 0; i < best; i++)
        out[i] = p[bs + i];
    out[i] = 0;
}

static unsigned sysinfo(void)
{
    unsigned rc = DosSysInfo(&si);
    if (rc || si.kernel_kb)
        return rc;
    pci_ok = 0;
    rom_str(0xF000, 0xFFFF, si.bios_name, sizeof(si.bios_name));
    rom_str(0xC000, 0x0800, si.vbios_name, sizeof(si.vbios_name));
    return 0;
}

/* "2.0, 8192 KB" bzw. "nicht vorhanden" */
static void vesa_line(void)
{
    static unsigned char b[512];        /* ohne "VBE2": 256 Byte          */
    static char v[24];
    v[0] = 0;
    if (b_vesa((void __far *)b) == 0x004F && b[0] == 'V' && b[1] == 'E') {
        apn(v, b[5]);
        ap(v, ".");
        apn(v, b[4]);
        if (b[18] | b[19]) {
            ap(v, ", ");
            apn(v, (unsigned long)(b[18] | (unsigned)b[19] << 8) << 6);
            ap(v, " KB");
        }
    }
    line("VESA-BIOS:", v[0] ? v : "nicht vorhanden");
}

/* Name eines PCI-Geraets: Hersteller, Baustein, Art; ohne kind nur, wenn
   der Baustein bekannt ist, mit Art */
static void pci_text(char *d, const struct fapi_pcidev *p, int kind)
{
    int cls = 1;
    const char *v = pci_vendor(p->vendor), *c = pci_chip(p->vendor, p->device, &cls);
    if (v) {
        ap(d, v);
        ap(d, " ");
    }
    if (c)
        ap(d, c);
    if (kind && (!c || cls)) {
        if (c)
            ap(d, " ");
        ap(d, pci_kind(p->cls, p->sub));
    }
}

/* Grafikkarte: Hersteller -> *v, Rest -> Ergebnis ("" = unbekannt). Erst
   PCI/AGP, dann der Grafiktreiber, zuletzt der Text im Video-BIOS */
static const struct kw vkw[] = {
    { "TSENG", "Tseng Labs" }, { "CIRRUS", "Cirrus Logic" }, { "MATROX", "Matrox" },
    { "S3 ", "S3" }, { "TRIDENT", "Trident" }, { "ATI TECH", "ATI" }, { "ATI MACH", "ATI" },
    { "PARADISE", "Paradise" }, { "WESTERN DIG", "Western Digital" }, { "OAK TECH", "OAK" },
    { "VIDEO SEVEN", "Video Seven" }, { "HEADLAND", "Headland" }, { "CHIPS", "Chips & Technologies" },
    { "IBM", "IBM" }, { 0, 0 } };

static const char *card(const char **v)
{
    static char n[40];
    unsigned i;
    int cls = 0;
    const char *c;
    n[0] = 0;
    *v = 0;
    for (i = 0; pci_dev(i) == 0; i++)
        if (pd.cls == 3 || (pd.cls == 0 && pd.sub == 1)) {
            *v = pci_vendor(pd.vendor);
            c = pci_chip(pd.vendor, pd.device, &cls);
            if (c)
                scopy(n, c, sizeof(n));
            if (*v)
                return n;
        }
    *v = find_kw(vkw, si.vbios_name);
    return n;
}

#ifdef DRVL_DDI
/* Was der Treiber auf Platz i ueber sich sagt (DRV_INFO), 0 = nichts */
static struct drv_info *ddi(unsigned i)
{
    static struct drv_info dd;
    return DosDrvDdi(i, &dd) == 0 ? &dd : 0;
}

/* USB: die i-te Schnittstelle aller gesteckten Geraete */
static struct usb_item *usb(unsigned i)
{
    static struct fapi_devioctl io;
    static struct usb_item u;
    scopy(io.name, "USBD.SYS", sizeof(io.name));
    io.fn = UQ_LIST;
    io.len = sizeof(u);
    io.buf = (unsigned)&u;
    u.index = i;
    return i < 60 && DosDevIOCtl(&io) == 0 ? &u : 0;
}

/* HID-Geraet am USB: proto 1 = Tastatur, 2 = Maus; -> 1 von USBHID.SYS bedient */
static int usb_hid(unsigned proto)
{
    struct usb_item *u;
    unsigned i;
    for (i = 0; (u = usb(i)) != 0; i++)
        if (u->owned && u->cls == 3 && u->sub == 1 && u->proto == proto)
            return 1;
    return 0;
}

static void usb_lines(void)
{
    static char v[80];
    struct usb_item *u;
    unsigned i;
    for (i = 0; (u = usb(i)) != 0; i++) {
        if (!i)
            line("USB:", 0);
        v[0] = 0;
        ap(v, "  ");
        aphex(v, u->vid);
        ap(v, ":");
        aphex(v, u->pid);
        ap(v, "  ");
        ap(v, u->cls == 9 ? "Hub" : u->cls == 8 ? "Massenspeicher (USBSTOR.SYS)" :
              u->cls == 3 && u->sub == 1 && u->proto == 1 ? "Tastatur (USBHID.SYS)" :
              u->cls == 3 && u->sub == 1 && u->proto == 2 ? "Maus (USBHID.SYS)\0" :
              u->owned ? "Seriell-Adapter (USBSER.SYS)" : "Ger\x84t");
        if (!u->owned)
            ap(v, ", ohne Treiber");
        line(v, 0);
    }
}
#else
static int usb_hid(unsigned proto) { (void)proto; return 0; }
static void usb_lines(void) { }

/* 5.x: der Kernel kennt keine DRV_INFO, daher stehen die Texte hier (wie
   dt[] in task_sysinfo.c; neue Treiber an beiden Stellen nachtragen)     */
static const struct { const char *name, *desc; } dtx[] = {
    { "AHA154X.SYS", "Adaptec AHA-154x, BusLogic (SCSI)" },
    { "IDE.SYS", "IDE/ATAPI, MFM, RLL, ESDI" },
    { "AHCI.SYS", "AHCI (SATA)" },
    { "MPTSCSI.SYS", "LSI Logic (Fusion-MPT)" },
    { "NCR5380.SYS", "Trantor T130B (SCSI)" },
    { "MOUSE.SYS", "Maus (PS/2, seriell, Bus)" },
    { "W32.SYS", "Tseng ET4000/W32" },
    { "CIRRUS.SYS", "Cirrus Logic GD5426-5480" },
    { "EMU387.SYS", "Emulator f\x81r den Koprozessor" },
    { "SB16.SYS", "Sound Blaster, AdLib, MPU-401" },
    { "ES137X.SYS", "Ensoniq AudioPCI, SB PCI" },
    { "NE2000.SYS", "NE1000/NE2000" },
    { "WD8003.SYS", "WD8003/WD8013 (SMC)" },
    { "3C503.SYS", "3Com EtherLink II" },
    { "3C509.SYS", "3Com EtherLink III" },
    { "PCNETISA.SYS", "AMD PCnet (ISA)" },
    { "PCNET.SYS", "AMD PCnet (PCI)" },
    { "E1000.SYS", "Intel PRO/1000" },
    { "TCPIP.SYS", "TCP/IP (IPv4, IPv6)" } };
static const char *drv_text(const char *n)
{
    unsigned i;
    for (i = 0; i < sizeof(dtx) / sizeof(dtx[0]); i++)
        if (same_name(dtx[i].name, n))
            return dtx[i].desc;
    return 0;
}
#endif

/* Anschluss der Maus an MOUSE.SYS aus der Belegungsliste -> Text, "" =
   MOUSE.SYS bedient keine; *irq FFh = keiner */
static const char *mouse_port(unsigned *irq)
{
    static char v[40];
    unsigned n, mp = 0;
    *irq = 0xFF;
    v[0] = 0;
    for (n = 0; DosBusInfo(BUS_RES, n, &rs) == 0; n++)
        if (same_name(rs.owner, "MOUSE.SYS")) {
            if (rs.type == 3)
                *irq = rs.start;
            else if (rs.type == 1 && !mp)
                mp = rs.start;
        }
#ifndef DRVL_DDI                        /* ohne Belegungsliste (5.x)      */
    for (n = 0; DosDrvInfo(n, &di2) == 0; n++)
        if (di2.kind == 1 && same_name(di2.name, "MOUSE.SYS")) {
            if (si.irq_used & 0x1000)
                *irq = 12;
            else if (si.irq_used & 0x18) {
                *irq = si.irq_used & 0x10 ? 4 : 3;
                mp = *irq == 4 ? 0x3F8 : 0x2F8;
            }
        }
#endif
    if (*irq == 12)
        ap(v, "PS/2");
    else if (mp == 0x3F8 || mp == 0x2F8 || mp == 0x3E8 || mp == 0x2E8) {
        ap(v, "seriell an COM");
        apn(v, mp == 0x3F8 ? 1 : mp == 0x2F8 ? 2 : mp == 0x3E8 ? 3 : 4);
    } else if (mp) {
        ap(v, "Busmaus an ");
        aphex(v, mp);
        ap(v, "h");
    }
    return v;
}

/* "Bericht..." -> "Bericht" */
static char *bare(const char *s)
{
    static char b[24];
    unsigned n;
    scopy(b, s, sizeof(b));
    for (n = slen(b); n && b[n - 1] == '.'; n--)
        b[n - 1] = 0;
    return b;
}

static int exists(const char *p)
{
    unsigned h = DosOpen(p);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}

/* Datei des Startlaufwerks (COMSPEC) */
static char *boot_file(const char *p)
{
    static char v[FAPI_PATHLEN];
    if (FAPI_FAILED(DosGetEnv("COMSPEC", v, sizeof(v))) || v[1] != ':')
        v[0] = 'C';
    v[1] = ':';
    v[2] = 0;
    scat(v, p, sizeof(v));
    return v;
}

/* Sitzung des Programms name, FFh = laeuft nicht */
static unsigned runs(const char *name)
{
    unsigned i;
    for (i = 0; DosProc(PROC_INFO, i, &pr) == 0; i++)
        if (pr.state && pr.kind == 0 && same(pr.name, name))
            return pr.session;
    return 0xFF;
}

static void net_line(const char *a, const unsigned char *ip)
{
    static char v[48];
    unsigned k;
    for (k = 0; k < 16; k++)
        if (ip[k]) {
            if (!net_is4(ip) || ip[12] || ip[13] || ip[14] || ip[15])
                line(a, net_ntop(ip, v));
            return;
        }
}

static void net_page(void)
{
    static char v[80];
    unsigned i, k, h;
    char *l;
    for (i = 0; ; i++) {
        ni.ifc = i;
        if (DosNet(NET_IFINFO, &ni, sizeof(ni)))
            break;
        if (i)
            line("", 0);
        else {
            line("Rechnername:", ni.host[0] ? ni.host : "(keiner)");
            if (ni.domain[0])
                line("Dom\x84ne:", ni.domain);
        }
        l = line("Netzwerkkarte:", ni.name);
        if (ni.io) {
            ap(l, ", ");
            aphex(l, ni.io);
            ap(l, "h");
        }
        if (ni.irq) {
            ap(l, ", IRQ ");
            apn(l, ni.irq);
        }
        l = line("Verbindung:", ni.link & 1 ? "" : "getrennt");
        if (ni.link & 1) {
            if (ni.link >> 8) {
                apn(l, (ni.link >> 8) * 10);
                ap(l, " Mbit/s");
            } else
                ap(l, "besteht");
            if (ni.link & 2)
                ap(l, ", vollduplex");
        }
        v[0] = 0;
        for (k = 0; k < 6; k++) {
            if (k)
                ap(v, "-");
            aphex2(v, ni.mac[k]);
        }
        line("Physische Adresse:", v);
        for (k = 0; k < ni.naddr && k < NET_MAXADDR; k++) {
            h = net_is4(ni.addr[k].a);
            net_ntop(ni.addr[k].a, v);
            ap(v, "/");
            apn(v, h ? ni.addr[k].plen - 96 : ni.addr[k].plen);
            if (h)
                ap(v, ni.addr[k].kind == NA_STATIC ? " (fest)" : " (DHCP)");
            line(h ? "IPv4-Adresse:" : "IPv6-Adresse:", v);
        }
        if (!ni.naddr)
            line("IPv4-Adresse:", "(noch keine)");
        net_line("Gateway:", ni.gw4);
        net_line("DNS-Server:", ni.dns[0]);
        net_line("", ni.dns[1]);
        net_line("DHCP-Server:", ni.dhcp);
    }
    if (i)
        return;
    line("Netzwerk:", "nicht eingerichtet");
    for (i = 0; pci_dev(i) == 0; i++)
        if (pd.cls == 2) {
            v[0] = 0;
            pci_text(v, &pd, 1);
            line("Netzwerkkarte:", v);
        }
    if (si.kernel_kb)
        line("Kartentreiber und TCPIP.SYS stehen in der CONFIG.SYS (SETUP /HW).", 0);
}

/* ---- Speicherkarte unter DOS (DOS-Box, MS-DOS) -------------------------
   Nur im gebundenen Programm (Real Mode/V86, Stub): Kette der Speicher-
   bloecke, XMS und EMS wie jedes DOS-Programm selbst fragen; gelesen wird
   nur, geschrieben nichts. */
#define MAPC    11                      /* Spalte der Karte in der Zeile  */
#define MAPR    34                      /* ... der Werte                  */
#define MAPV    12                      /* Wert in seiner Spalte          */
#define M_RAM   '\xB1'
#define M_ROM   '\xDB'
#define M_NONE  '\xFA'
static char mapc[384];                  /* A000-FFFF, je 1 KB             */
static unsigned mapon;                  /* lines[] ist die Karte          */
static void (__far *xmsfn)(void);

unsigned d_psp(void);
#pragma aux d_psp = "mov ah,62h" "int 21h" __value [__bx] __modify [__ax __cx __dx __es];
unsigned d_mcb(void);                   /* erster Speicherblock           */
#pragma aux d_mcb = "mov ah,52h" "int 21h" "mov ax,es:[bx-2]" \
    __value [__ax] __modify [__bx __cx __dx __es];
unsigned d_link(void);                  /* UMBs in der Kette? 0FFh = Fehler */
#pragma aux d_link = "mov ax,5802h" "int 21h" "mov ah,0" "jnc d1" "mov al,0FFh" "d1:" \
    __value [__ax] __modify [__bx __cx __dx __es];
void d_setlink(unsigned on);
#pragma aux d_setlink = "mov ax,5803h" "int 21h" __parm [__bx] __modify [__ax __bx __cx __dx __es];
unsigned d_high(void);                  /* DOS in der HMA? (Bit 12)       */
#pragma aux d_high = "xor dx,dx" "mov ax,3306h" "int 21h" "and dx,1000h" \
    __value [__dx] __modify [__ax __bx __cx __es];
unsigned x_there(void);
#pragma aux x_there = "mov ax,4300h" "int 2Fh" "xor ah,ah" \
    __value [__ax] __modify [__bx __cx __dx __si __di __es];
void __far *x_entry(void);
#pragma aux x_entry = "mov ax,4310h" "int 2Fh" "mov dx,es" "mov ax,bx" \
    __value [__dx __ax] __modify [__bx __cx __si __di __es];
unsigned long x_call(unsigned fn);      /* DX:AX                          */
#pragma aux x_call = "call dword ptr xmsfn" \
    __parm [__ax] __value [__dx __ax] __modify [__bx __cx __si __di __es];
unsigned x_drv(void);                   /* Version des XMS-Treibers (BCD) */
#pragma aux x_drv = "mov ah,0" "call dword ptr xmsfn" \
    __value [__bx] __modify [__ax __cx __dx __si __di __es];
unsigned dpmi_ver(void);                /* 0 = kein DPMI, sonst Haupt/Neben */
#pragma aux dpmi_ver = "mov ax,1687h" "int 2Fh" "or ax,ax" "jz p1" "xor dx,dx" "p1:" \
    __value [__dx] __modify [__ax __bx __cx __si __di __es];
unsigned long e_call(unsigned fn);      /* DX = BX (Ergebnis), AX         */
#pragma aux e_call = "int 67h" "xchg dx,bx" \
    __parm [__ax] __value [__dx __ax] __modify [__bx __cx __si __di __es];
unsigned long e_pages(void);            /* DX = insgesamt, AX = frei      */
#pragma aux e_pages = "mov ah,42h" "int 67h" "mov ax,bx" \
    __value [__dx __ax] __modify [__bx __cx __si __di __es];

/* Bereich in Paragraphen eintragen (angefangene KB zaehlen mit) */
static void mark(unsigned seg, unsigned n, char c)
{
    unsigned i, e = seg + n - 1;
    if (!n)
        return;
    if (e < seg)
        e = 0xFFFF;
    for (i = seg < 0xA000 ? 0 : (seg - 0xA000) >> 6; e >= 0xA000 && i <= (e - 0xA000) >> 6; i++)
        mapc[i] = c;
}

/* C000-EFFF: ROMs an 55AA erkennen, lauter FFh ist unbelegt */
static void scan_rom(void)
{
    unsigned s, i, n;
    unsigned __far *p;

    mark(0xA000, 0x2000, M_RAM);        /* Bildspeicher                   */
    mark(0xF000, 0x1000, M_ROM);
    for (s = 0xC000; s < 0xF000; s += 0x40) {
        p = MK_FP(s, 0);
        for (i = 0; i < 512 && p[i] == 0xFFFF; i++)
            ;
        mark(s, 0x40, i < 512 ? M_RAM : M_NONE);
    }
    for (s = 0xC000; s < 0xF000; s += 0x80) {
        p = MK_FP(s, 0);
        n = *(unsigned char __far *)MK_FP(s, 2);
        if (p[0] == 0xAA55 && n) {
            mark(s, n << 5 > 0xF000 - s ? 0xF000 - s : n << 5, M_ROM);
            while (n > 4)               /* hinter dem ROM weiter          */
                n -= 4, s += 0x80;
        }
    }
}

static char *mapkb(char *s, unsigned long kb)
{
    s[0] = 0;
    apn(s, kb);
    ap(s, " KB");
    return s;
}

/* Wert rechts neben die Karte, Zeile r ab 0 */
static void mapv(unsigned r, const char *a, const char *b)
{
    char *l = lines[1 + r];
    unsigned n = slen(l);
    while (n < MAPR)
        l[n++] = ' ';
    l[n] = 0;
    ap(l, a);
    if (b) {
        for (n = slen(l); n < MAPR + MAPV; n++)
            l[n] = ' ';
        l[n] = 0;
        ap(l, b);
    }
}

/* "3.01": Haupt- und zweistellige Nebenversion */
static char *ver2(char *s, unsigned h, unsigned n)
{
    s[0] = 0;
    apn(s, h);
    ap(s, n < 10 ? ".0" : ".");
    apn(s, n);
    return s;
}

static void dos_mem(void)
{
    static char v[40];
    unsigned m, psp, link, own, siz, i, s, run = 0, conv = 0, umb = 0, ufree = 0, ubig = 0;
    unsigned long d;
    unsigned char sig;
    unsigned __far *q;
    char *l;

    scan_rom();
    psp = d_psp();
    link = d_link();
    if (link == 0)
        d_setlink(1);
    m = d_mcb();
    for (i = 0; i < 1000; i++) {
        sig = *(unsigned char __far *)MK_FP(m, 0);
        if (sig != 'M' && sig != 'Z')
            break;
        q = MK_FP(m, 1);
        own = q[0];
        siz = q[1];
        q = MK_FP(m, 8);
        if (m < 0x9FFF) {               /* eigener Platz zaehlt als frei  */
            run = own == 0 || own == psp ? run ? run + siz + 1 : siz : 0;
            if (run > conv)
                conv = run;
        } else if (own != 8 || q[0] != ('S' | 'C' << 8)) {
            if (own)                    /* "SC": ROM u. a. dazwischen     */
                mark(m + 1, siz, 'U');  /* ohne Kopf, der sonst ein KB    */
            else                        /* des freien Nachbarn faerbt     */
                mark(m, siz + 1, 'F');
            umb += siz + 1;
            if (!own) {
                ufree += siz;
                if (siz > ubig)
                    ubig = siz;
            }
        }
        if (sig == 'Z' || m + siz + 1 <= m)
            break;
        m += siz + 1;
    }
    if (link == 0)
        d_setlink(0);

    line("RAM \xB1\xB1  ROM \xDB\xDB  EMS PP  UMB belegt UU  UMB frei FF  unbelegt \xFA\xFA", 0);
    mapon = 1;
    for (i = 0; i < 24; i++) {          /* oben FC00                      */
        l = line("", 0);
        s = 0xFC00 - (i << 10);
        if (i == 0)
            ap(l, "1024K");
        else if ((i & 3) == 3) {
            ap(l, " ");
            apn(l, 1024 - 16 * (i + 1));
            ap(l, "K");
        } else
            ap(l, "     ");
        ap(l, " ");
        v[0] = 0;
        aphex(v, s);
        ap(l, v + slen(v) - 4);
    }

    mapv(0, "Konventionell", 0);
    mapv(1, "  Gesamt:", mapkb(v, si.conv_kb));
    mapkb(v, conv >> 6);
    ap(v, " (");
    apn(v, (unsigned long)conv << 4);
    ap(v, ")");
    mapv(2, "  Frei:", v);

    if (x_there() == 0x80) {
        xmsfn = (void (__far *)(void))x_entry();
        i = (unsigned)x_call(0);
        scopy(v, "Erweitert (XMS ", sizeof(v));
        apn(v, i >> 8);
        ap(v, ".");
        apn(v, (i >> 4) & 15);
        ap(v, ")");
        mapv(4, v, 0);
        d = x_call(0x0800);             /* AX groesster Block, DX Summe   */
        mapv(6, "  Frei:", mapkb(v, d >> 16));
        mapv(7, "  HMA:", d_high() ? "von DOS belegt" : "frei");
        mapv(17, "XMS-Treiber", 0);
        i = x_drv();
        mapv(18, "  Version:", ver2(v, i >> 8, ((i >> 4) & 15) * 10 + (i & 15)));
        mapv(19, "  Gr\x94\xE1ter:", mapkb(v, d & 0xFFFF));
        mapv(20, "  A20:", (unsigned)x_call(0x0700) ? "an" : "aus");
    } else
        mapv(4, "Erweitert (kein XMS)", 0);
    mapv(5, "  Gesamt:", mapkb(v, ext_kb()));

    mapv(8, "Oberer Speicher (UMB)", 0);
    mapv(9, "  Gesamt:", mapkb(v, umb >> 6));
    mapv(10, "  Frei:", mapkb(v, ufree >> 6));
    mapv(11, "  Gr\x94\xE1ter:", mapkb(v, ubig >> 6));

    q = MK_FP(*(unsigned __far *)MK_FP(0, 0x67 * 4 + 2), 10);
    if (q[0] == ('E' | 'M' << 8) && q[1] == ('M' | 'X' << 8) && q[2] == ('X' | 'X' << 8) &&
        q[3] == ('X' | '0' << 8) && !((unsigned)e_call(0x4000) & 0xFF00)) {
        i = (unsigned)e_call(0x4600);
        scopy(v, "EMS (LIM ", sizeof(v));
        apn(v, (i >> 4) & 15);
        ap(v, ".");
        apn(v, i & 15);
        ap(v, ")");
        mapv(12, v, 0);
        d = e_call(0x4100);             /* Segment des Rahmens            */
        if ((unsigned)d & 0xFF00)
            mapv(13, "  Rahmen:", "keiner");
        else {
            i = (unsigned)(d >> 16);
            mark(i, 0x1000, 'P');
            v[0] = 0;
            aphex(v, i);
            ap(v, "h");
            mapv(13, "  Rahmen:", v);
        }
        d = e_pages();
        mapv(14, "  Gesamt:", mapkb(v, (d >> 16) << 4));
        mapv(15, "  Frei:", mapkb(v, (d & 0xFFFF) << 4));
    } else
        mapv(12, "EMS nicht vorhanden", 0);

    i = dpmi_ver();
    mapv(21, i ? "DPMI" : "DPMI nicht vorhanden", 0);
    if (i)
        mapv(22, "  Version:", ver2(v, i >> 8, i & 0xFF));

    for (i = 0; i < 24; i++) {          /* zuletzt: der Rahmen ist drin   */
        l = lines[1 + i];
        mapv(i, "", 0);                 /* auffuellen                     */
        s = 23 - i;
        for (m = 0; m < 16; m++)
            l[MAPC + m] = mapc[(s << 4) + m];
        v[0] = 0;
        aphex(v, 0xA3FF + (s << 10));
        for (m = 0; m < 4; m++)
            l[MAPC + 17 + m] = v[slen(v) - 4 + m];
    }
}

static void detail(unsigned k)
{
    static char v[264];                 /* auch fuer lange PATH-Werte  */
    unsigned i, n, d;
    char *l;
    const char *p;
#ifdef DRVL_DDI
    struct drv_info *x;
#endif

    nl = mapon = 0;
    if (k == P_MEM && !si.kernel_kb) {  /* gebunden unter DOS (Stub)      */
        dos_mem();
        return;
    }
    switch (k) {
    case P_CPU:
        l = line("Prozessor:", CPUN ? CPUN : si.cpu >= 4 ? "80486 oder neuer" :
                              si.cpu == 3 ? T386 : "80286");
#ifdef CPU386
        if (cn.s[0] && !cn.marke) {
            ap(l, " (Familie ");
            apn(l, cn.fam);
            ap(l, ", Modell ");
            apn(l, cn.mod);
            ap(l, ")");
        }
#endif
        line("Koprozessor:", !si.fpu ? "keiner" : si.fpu == 1 ? "80287" :
                             si.cpu >= 4 ? "im Prozessor" :
                             si.cpu == 3 ? "80387" : "80287XL (387-Kern)");
        line("BIOS-Datum:", si.bios_date);
        v[0] = 0;
        aphex(v, si.model);
        l = line("BIOS-Modellbyte:", v + 2);
        ap(l, "h");
        line("BIOS:", si.bios_name[0] ? si.bios_name : "(kein Text gefunden)");
        v[0] = 0;
        if (si.rsv & 0x7F) {                /* APM-Version (6.0)       */
            apn(v, (si.rsv >> 4) & 7);
            ap(v, ".");
            apn(v, si.rsv & 15);
            ap(v, si.rsv & 0x80 ? " (APM=OFF: SHUTDOWN schaltet nicht aus)"
                                : " (SHUTDOWN schaltet aus)");
        } else
            ap(v, "nicht vorhanden");
        line("APM:", v);
        v[0] = 0;
        apn(v, si.uptime_s / 60);
        ap(v, " min");
        line("Laufzeit:", v);
        line("Bus:", pci_dev(0) ? "ISA (AT)" : "ISA und PCI");
        break;
    case P_MEM:
        v[0] = 0;
        apn(v, si.conv_kb);
        ap(v, " KB");
        line("Konventionell:", v);
        v[0] = 0;
        apn(v, ext_kb());
        ap(v, " KB");
        line("Erweitert (ab 1 MB):", v);
        v[0] = 0;
        apn(v, mi.total_kb32 ? mi.total_kb32 : mi.total_kb);
        ap(v, " KB");
        line("Verwaltet:", v);
        v[0] = 0;
        apn(v, mi.total_kb32 ? mi.free_kb32 : mi.free_kb);
        ap(v, " KB");
        line("Frei:", v);
        v[0] = 0;
        apn(v, si.kernel_kb);
        ap(v, " KB");
        line("Kernel:", v);
        v[0] = 0;
        apn(v, mi.apps_kb + mi.alloc_kb);
        ap(v, " KB");
        line("Programme:", v);
        line("EMS/XMS:", "nicht n\x94tig (Protected Mode)");
        break;
    case P_VID:
        line("Grafikstandard:", si.vga ? "VGA" : "keine VGA (EGA/CGA/MDA)");
        l = (char *)card(&p);
        if (p) {
            v[0] = 0;
            ap(v, p);
            if (*l)
                ap(v, " ");
            ap(v, l);
            line("Grafikkarte:", v);
        }
#ifdef DRVL_DDI
        for (i = 0; DosDrvInfo(i, &di2) == 0; i++)
            if (di2.kind == 1 && (x = ddi(i)) != 0 && x->cls == DRVC_DISPLAY) {
                l = line("Grafiktreiber:", di2.name);
                ap(l, ", ");
                ap(l, x->desc);
            }
#endif
        line("Video-BIOS:", si.vbios_name[0] ? si.vbios_name : "(kein Text gefunden)");
        v[0] = 0;
        apn(v, R);
        line("Textzeilen:", v);
        if (!si.kernel_kb) {
            vesa_line();
            break;
        }
        line("Modi (FAPI):", si.vga ? "Text 25/43/50, 13h, 12h, Mode X" : "Text 25");
        break;
    case P_OS:
        v[0] = 0;
        n = DosGetVersion();
        apn(v, n >> 8);
        ap(v, ".");
        if ((n & 0xFF) < 10)
            ap(v, "0");
        apn(v, n & 0xFF);
        if (si.kernel_kb) {
            line("Betriebssystem:", "AT-DOS " ATDOS_VER " (alternative Zeitlinie)");
            line("Stand:", "Build " ATDOS_BUILD " (" ATDOS_REV ", " ATDOS_DATE ")");
        } else
            line("Betriebssystem:", "DOS oder DOS-Box");
        line("FAPI-Version:", v);
        if (si.kernel_kb)
            line("Betriebsart:", n >= 0x0600 ? "16-Bit Protected Mode, pr\x84" "emptiv" :
                                 "16-Bit Protected Mode, kooperativ");
        if (!FAPI_FAILED(DosGetEnv("COMSPEC", v, sizeof(v))))
            line("COMSPEC:", v);
        if (!FAPI_FAILED(DosGetEnv("PATH", v, sizeof(v))))
            line("PATH:", v);
        break;
    case P_MOU:
        if (nbtn) {
            v[0] = 0;
            apn(v, nbtn);
            line("Maustasten:", v);
        }
        p = mouse_port(&d);
        if (*p) {
            l = line("Maus:\0", p);
            ap(l, ", Treiber MOUSE.SYS");
            if (d != 0xFF) {
                ap(l, ", IRQ ");
                apn(l, d);
            }
        }
        if (usb_hid(2))
            line("Maus:\0", "USB, Treiber USBHID.SYS");
        else if (!nbtn)
            line("Maus:\0", "keine (DEVICE=MOUSE.SYS in der CONFIG.SYS?)");
        else if (!*p)
            line("Maus:\0", si.kernel_kb ? "Anschluss unbekannt" : "Treiber des DOS (INT 33h)");
        if (usb_hid(1))
            line("Tastatur:", "USB, Treiber USBHID.SYS");
        else
            line("Tastatur:", "AT/PS/2, IRQ 1");
        break;
    case P_DRV:
        for (d = 0; d < 26; d++) {
            i = DosQFSInfo(d, &fi);
            if (i && DosQSubst(d, tmp))
                continue;
            v[0] = (char)('A' + d);
            v[1] = ':';
            v[2] = 0;
            l = line(v, 0);
            ap(l, "  ");
            if (i) {
                ap(l, "SUBST ");
                ap(l, tmp);
                continue;
            }
            if (d < 2 && (fi.flags & FSI_REMOVABLE))
                ap(l, "Diskette ");
            else if (fi.flags & FSI_READONLY)
                ap(l, "CD-ROM ");
            else
                ap(l, "Festplatte ");
            if ((fi.flags & FSI_NOMEDIA) ||
                ((fi.sectors == 0 || fi.sectors > 0x7FFFFFFFUL) && fi.fsname[0] == 'R' &&
                 fi.fsname[1] == 'A' && fi.fsname[2] == 'W')) {
                ap(l, "(kein Datentr\x84ger)");
                continue;
            }
            ap(l, fi.fsname);
            if (fi.sectors == 0 || fi.sectors > 0x7FFFFFFFUL)
                continue;                   /* Groesse unbekannt (CD)    */
            ap(l, ", ");
            apn(l, fi.bsize == 2048 ? fi.sectors << 1 : fi.sectors >> 1);
            ap(l, " KB");
        }
        for (d = 0; d < 2; d++)
            if (si.fdtype[d]) {
                v[0] = 0;
                ap(v, d ? "Laufwerk B: " : "Laufwerk A: ");
                ap(v, fdname(si.fdtype[d]));
                line(v, 0);
            }
        for (d = 0; d < 8 && DosDiskInfo(d, &di) == 0; d++) {
            if (!di.sectors)            /* leerer USB-Anschluss, ZIP     */
                continue;
            v[0] = 0;
            ap(v, "Platte ");
            apn(v, d + 1);
            ap(v, ": ");
            apn(v, di.sectors >> 11);
            ap(v, " MB, ");
            ap(v, di.driver);
            if (di.heads) {
                ap(v, ", BIOS ");
                apn(v, di.heads);
                ap(v, "/");
                apn(v, di.spt);
            }
            line(v, 0);
        }
        break;
    case P_NET:
        net_page();
        break;
    case P_DEV:
        usb_lines();
        for (i = 0; pci_dev(i) == 0 && nl < NL; i++) {
            if (!i)
                line("PCI/AGP:", 0);
            v[0] = 0;
            ap(v, "  ");
            aphex2(v, pd.loc >> 8);
            ap(v, ":");
            aphex2(v, (pd.loc >> 3) & 31);
            ap(v, ".");
            apn(v, pd.loc & 7);
            ap(v, "  ");
            aphex(v, pd.vendor);
            ap(v, ":");
            aphex(v, pd.device);
            ap(v, "  ");
            pci_text(v, &pd, 1);
            if (pd.irq && pd.irq < 16) {
                ap(v, ", IRQ ");
                apn(v, pd.irq);
            }
            line(v, 0);
        }
        pnp_lines();
        if (!nl)
            line("Keine PCI-, ISA-PnP- oder USB-Ger\x84te gefunden.", 0);
        break;
    case P_GUI:
        d = exists(boot_file("\\DOS\\GUI.EXE"));
        i = runs("GUI.EXE");
        if (i != 0xFF) {
            v[0] = 0;
            ap(v, "l\x84uft in Sitzung ");
            apn(v, i + 1);
        }
        line("Oberfl\x84" "che:", i != 0xFF ? v : !d ?
             "nicht installiert" : si.kernel_kb ? "installiert, l\x84uft nicht (Start mit GUI)" :
             "installiert");
        if (!d)
            break;
        line("Windows 3.10 (Win16):", exists(boot_file("\\DOS\\SYSTEM\\WIN16.DLL")) ?
             "WIN16.DLL" : "nicht installiert");
        line("Win32s:", exists(boot_file("\\DOS\\SYSTEM\\WIN32S.DLL")) ?
             "WIN32S.DLL" : "nicht installiert");
        break;
    case P_TASK:
        for (i = 0, n = 0; DosProc(PROC_INFO, i, &pr) == 0; i++) {
            if (!pr.state || pr.kind == 3)
                continue;
            if (!n++)
                line("Name", "Sitzung    Gr\x94\xE1" "e  Aufruf");
            v[0] = 0;
            if (pr.kind == 0 || pr.name[0]) {
                ap(v, "   ");
                apn(v, pr.session + 1);
                while (slen(v) < 8)
                    ap(v, " ");
            }
            for (d = pr.kb; d < 10000; d = !d ? 10 : d < 1000 ? d * 10 : 10000)
                ap(v, " ");
            apn(v, pr.kb);
            ap(v, " KB  ");
            ap(v, pr.args);
            v[LW - 24] = 0;             /* Befehlszeile nicht umbrechen  */
            line(pr.name[0] ? pr.name : "(DOS-Box)", v);
        }
        if (!n)
            line("Programme:", "unter DOS nicht feststellbar");
        break;
    case P_LPT:
    case P_COM:
        n = k == P_LPT ? 3 : 4;
        for (i = 0; i < n; i++) {
            v[0] = 0;
            ap(v, k == P_LPT ? "LPT" : "COM");
            apn(v, i + 1);
            ap(v, ":");
            l = line(v, 0);
            d = k == P_LPT ? si.lpt[i] : si.com[i];
            if (d) {
                ap(l, "  ");
                aphex(l, d);
                ap(l, "h");
            } else
                ap(l, "  nicht vorhanden");
        }
        line(k == P_LPT ? "Drucken im Hintergrund: PRINT Datei" :
                      "Serielle Maus: MOUSE.SYS /COM1 bzw. /COM2", 0);
        break;
    case P_IRQ:
        for (i = 0; i < 16; i++) {
            static const char *const use[16] = {
                "Zeitgeber (Kernel)", "Tastatur (Kernel)", "Kaskade zum 2. PIC",
                "COM2/COM4", "COM1/COM3", "LPT2 / Soundkarte", "Diskette (Kernel)",
                "LPT1", "Echtzeituhr", "umgeleitet IRQ 2", "frei/Karte",
                "frei/Karte (Adaptec)", "PS/2-Maus", "Koprozessor", "IDE prim\x84r",
                "IDE sekund\x84r" };
            v[0] = 0;
            ap(v, "IRQ ");
            if (i < 10)
                ap(v, " ");
            apn(v, i);
            l = line(v, 0);
            ap(l, "  ");
            ap(l, (si.irq_used >> i) & 1 || i == 2 || (i == 13 && si.fpu) ? "belegt  " : "frei    ");
            for (n = 0; DosBusInfo(BUS_RES, n, &rs) == 0; n++)
                if (rs.type == 3 && rs.start == i)
                    break;
            ap(l, DosBusInfo(BUS_RES, n, &rs) == 0 ? rs.owner : use[i]);
        }
        break;
    case P_SYS:
        /* DosDrvInfo statt si.drivers: dort ist nur Platz fuer sechs */
        for (i = 0, n = 0; DosDrvInfo(i, &di2) == 0; i++) {
            if (!di2.kind)
                continue;
            n++;
            v[0] = 0;
            p = di2.kind == 2 ? "Dateisystem" : "Treiber";
#ifdef DRVL_DDI
            if (di2.kind == 1 && (x = ddi(i)) != 0 && x->desc[0])
                p = x->desc;
            else if (di2.kind == 1 && di2.name[0] == 'V')
                p = "DOS-Box-Modul";    /* diese kennen DRV_INFO nicht    */
#else
            if (di2.kind == 1 && drv_text(di2.name))
                p = drv_text(di2.name);
#endif
            ap(v, p);
            for (d = 0; DosBusInfo(BUS_RES, d, &rs) == 0; d++) {
                if (rs.type > 4 || !same_name(rs.owner, di2.name) || slen(v) > 60)
                    continue;
                ap(v, ", ");
                if (rs.type == 1 || rs.type == 4) {
                    if (rs.type == 4)
                        ap(v, "Segment ");
                    aphex(v, rs.start);
                    if (rs.len > 1) {
                        ap(v, "-");
                        aphex(v, rs.start + rs.len - 1);
                    }
                    ap(v, "h");
                } else {
                    ap(v, rs.type == 2 ? "DMA " : "IRQ ");
                    apn(v, rs.start);
                }
            }
            line(di2.name, v);
        }
        if (!n)
            line("Keine Treiber geladen.", 0);
        line("Fest im Kernel:", "Diskette, Tastatur, Bildschirm, FAT12/16");
        break;
    }
}

/* ---- Kurzangaben neben den Knoepfen ----------------------------------- */
static void sm(unsigned i, unsigned l, const char *s)
{
    scat(sum[i][l], s, (i < NROW ? SW1 : SW2) + 1);
}

static void smn(unsigned i, unsigned l, unsigned long v)
{
    static char b[12];
    b[0] = 0;
    apn(b, v);
    sm(i, l, b);
}

static const struct kw bkw[] = {
    { "AWARD", "Award" }, { "AMERICAN MEGA", "AMI" }, { "AMIBIOS", "AMI" }, { "PHOENIX", "Phoenix" },
    { "SEABIOS", "SeaBIOS" }, { "MR BIOS", "MR BIOS" }, { "MICROID", "MR BIOS" },
    { "QUADTEL", "Quadtel" }, { "COMPAQ", "Compaq" }, { "IBM", "IBM" }, { 0, 0 } };

static void summary(void)
{
    unsigned i, d, n;
    const char *p, *q;

    for (i = 0; i < NB; i++)
        sum[i][0][0] = sum[i][1][0] = 0;

    p = CPUN;                           /* mit FPU knapp: ohne "Intel "  */
    if (p && slen(p) > SW1 - 5 && p[0] == 'I' && p[5] == ' ')
        p += 6;
    if (p && slen(p) > SW1 - 5) {       /* lange Namen am Wort kuerzen    */
        scopy(tmp, p, SW1 - 4);
        for (i = slen(tmp); i && tmp[i] != ' '; i--)
            ;
        if (i)
            tmp[i] = 0;
        p = tmp;
    }
    sm(P_CPU, 0, p ? p : si.cpu >= 4 ? "80486+" : si.cpu == 3 ? T386K : "80286");
    if (si.fpu)
        sm(P_CPU, 0, si.fpu == 1 ? ", 80287" : si.cpu >= 4 ? ", FPU" :
                     si.cpu == 3 ? ", 80387" : ", 80287XL");
    p = find_kw(bkw, si.bios_name);
    if (p) {
        sm(P_CPU, 1, p);
        if (!has(p, "BIOS"))
            sm(P_CPU, 1, "-BIOS");
    } else {
        sm(P_CPU, 1, "BIOS ");
        sm(P_CPU, 1, si.bios_date);
    }

    smn(P_MEM, 0, si.conv_kb);
    sm(P_MEM, 0, "K + ");
    smn(P_MEM, 0, ext_kb());
    sm(P_MEM, 0, "K");
    smn(P_MEM, 1, mi.total_kb32 ? mi.free_kb32 : mi.free_kb);
    sm(P_MEM, 1, "K frei");

    q = card(&p);
    sm(P_VID, 0, si.vga ? "VGA" : "keine VGA");
    if (p) {
        sm(P_VID, 0, ", ");
        sm(P_VID, 0, p);
        sm(P_VID, 1, q);
    }

    ni.ifc = 0;
    if (DosNet(NET_IFINFO, &ni, sizeof(ni)) == 0) {
        sm(P_NET, 0, ni.name);
        if (!(ni.link & 1))
            sm(P_NET, 0, ", getrennt");
        for (i = 0; i < ni.naddr && i < NET_MAXADDR; i++)
            if (net_is4(ni.addr[i].a)) {
                sm(P_NET, 1, net_ntop(ni.addr[i].a, tmp));
                break;
            }
        if (!sum[P_NET][1][0])
            sm(P_NET, 1, "keine Adresse");
    } else
        sm(P_NET, 0, "kein Netzwerk");

    if (si.kernel_kb) {
        sm(P_OS, 0, "AT-DOS " ATDOS_VER);
        sm(P_OS, 1, "Build " ATDOS_BUILD);
    } else
        sm(P_OS, 0, "DOS oder DOS-Box");

    p = mouse_port(&d);
    if (!nbtn)
        sm(P_MOU, 0, "keine Maus");
    else {
        if (*p || usb_hid(2)) {
            /* kurz, sonst schneidet das Feld " Tasten" ab: "COM1" */
            if (*p && p[slen(p) - 1] == 'h')
                p = "Busmaus\0\0";
            else if (slen(p) > 4)
                p += slen(p) - 4;
            sm(P_MOU, 0, *p ? p : "USB");
            sm(P_MOU, 0, ", ");
        }
        smn(P_MOU, 0, nbtn);
        sm(P_MOU, 0, " Tasten\0");
    }
    sm(P_MOU, 1, usb_hid(1) ? "USB-Tastatur" : "AT-Tastatur");

    for (n = 0; pci_dev(n) == 0; n++)
        ;
    if (n) {
        smn(P_DEV, 0, n);
        sm(P_DEV, 0, " PCI");
    }
    for (d = 0; DosBusInfo(BUS_PNP, d, &pn) == 0; d++)
        ;
    if (d) {
        if (n)
            sm(P_DEV, 0, ", ");
        smn(P_DEV, 0, d);
        sm(P_DEV, 0, " ISA-PnP");
    }
#ifdef DRVL_DDI
    for (i = 0; usb(i); i++)
        ;
    if (i) {
        d = n || d;
        smn(P_DEV, d, i);
        sm(P_DEV, d, " USB");
    }
#endif
    if (!sum[P_DEV][0][0])
        sm(P_DEV, 0, "keine");

    drv3[0] = 0;
    for (d = 0, n = 0; d < 26; d++)
        n += DosQFSInfo(d, &fi) == 0 || DosQSubst(d, tmp) == 0;
    for (d = 0, i = 0; d < 26; d++)
        if (DosQFSInfo(d, &fi) == 0 || DosQSubst(d, tmp) == 0) {
            /* bis 8 "A: B: C: D:" wie das Vorbild, darueber ohne Luecke
               (6 je Zeile), ab 13 dritte Zeile, ab 19 nur die Buchstaben */
            unsigned per = n <= 8 ? 4 : n <= 18 ? 6 : SW2;
            tmp[0] = (char)('A' + d);
            tmp[1] = n > 18 ? 0 : ':';
            tmp[2] = n > 8 ? 0 : ' ';
            tmp[3] = 0;
            if (i < 2 * per)
                sm(P_DRV, i >= per, tmp);
            else
                scat(drv3, tmp, sizeof(drv3));
            i++;
        }

    for (i = 0, d = 0; i < 3; i++)
        d += si.lpt[i] != 0;
    smn(P_LPT, 0, d);
    for (i = 0, d = 0; i < 4; i++)
        d += si.com[i] != 0;
    smn(P_COM, 0, d);

    if (!exists(boot_file("\\DOS\\GUI.EXE")))
        sm(P_GUI, 0, "keine");
    else {
        sm(P_GUI, 0, "Win 3.10");
        if (si.kernel_kb)
            sm(P_GUI, 1, runs("GUI.EXE") != 0xFF ? "aktiv" : "nicht aktiv");
    }

    if (!si.kernel_kb)                  /* unter DOS nicht feststellbar   */
        return;
    for (i = 0, d = 0; i < 16; i++)
        d += (si.irq_used >> i) & 1;
    smn(P_IRQ, 0, d);
    sm(P_IRQ, 0, " belegt");

    for (i = 0, d = 0; DosProc(PROC_INFO, i, &pr) == 0; i++)
        d += pr.state && pr.kind != 3;
    if (d) {
        smn(P_TASK, 0, d);
        sm(P_TASK, 0, " aktiv");
    }
    for (i = 0, d = 0; DosDrvInfo(i, &di2) == 0; i++)
        d += di2.kind != 0;
    smn(P_SYS, 0, d);
    sm(P_SYS, 0, " geladen");
}

static void collect(void)
{
    sysinfo();
    DosMemInfo(&mi);
    summary();
}

/* ---- Bildschirm: logischer Puffer wie in EDIT und FM ------------------ */
#define A_BG    0x1F                    /* weiss auf blau                 */
#define A_EDGE  0x17                    /* halbe Zeilen der Knoepfe       */
#define A_SHB   0x18                    /* Schatten auf blau              */
#define A_BTN   0x70
#define A_SHG   0x78                    /* Schatten unter der Knopfkante  */
#define A_KEY   0x74
#define A_SEL   0x71                    /* gewaehlter Knopf: Pfeile       */
#define A_BAR   0x70                    /* Menueleiste, Fenster, Status   */
#define A_BARS  0x0F
#define A_HOTS  0x0C
#define A_OK    0x1F                    /* Knopf im Fenster               */
#define A_SHAD  0x08                    /* Schatten eines Fensters        */
#define A_MAP   0x07                    /* Speicherkarte                  */
#define A_ROM   0x7F                    /* ... ROM: Raster, heller als das */
#define C_ROM   '\xB0'                  /* Fenstergrau, nie ganz weiss    */

/* F5: ohne Farben */
static unsigned at(unsigned a)
{
    if (!mono)
        return a;
    switch (a) {
    case A_BG:   return 0x0F;
    case A_EDGE: return 0x07;
    case A_SHB:  return 0x08;
    case A_KEY:  return 0x7F;
    case A_SEL:  return 0x70;
    case A_HOTS: return 0x0F;
    }
    return a;
}

static void show(void)
{
    VioShowBuf(0, R - 1);
}

static void put(unsigned r, unsigned c, const char *s, unsigned a, unsigned w)
{
    unsigned short __far *p = MK_FP(lvb, (r * 80 + c) * 2);
    a = at(a) << 8;
    for (; r < R && w && c < 80; w--, c++)
        *p++ = (unsigned char)(*s ? *s++ : ' ') | a;
}

static void fillc(unsigned r, unsigned c, char ch, unsigned a, unsigned w)
{
    unsigned short __far *p = MK_FP(lvb, (r * 80 + c) * 2);
    a = at(a) << 8;
    for (; r < R && w && c < 80; w--, c++)
        *p++ = (unsigned char)ch | a;
}

/* Fensterschatten: Zeichen bleiben, dunkel auf schwarz */
static void shade(unsigned r, unsigned c, unsigned w)
{
    unsigned short __far *p = MK_FP(lvb, (r * 80 + c) * 2);
    for (; r < R && w && c < 80; w--, c++, p++)
        *p = (*p & 0xFF) | (A_SHAD << 8);
}

/* ---- Tasten und Maus -------------------------------------------------- */
#define K_MOUSE 0xFFFF
#define K_UP    0x48
#define K_DOWN  0x50
#define K_LEFT  0x4B
#define K_RIGHT 0x4D
#define K_HOME  0x47
#define K_END   0x4F
#define K_PGUP  0x49
#define K_PGDN  0x51
#define K_F1    0x3B
#define K_F3    0x3D
#define K_F5    0x3F
#define K_F10   0x44

static unsigned char mprev;             /* Maustasten vorher              */
static int mdrag, wheel_n;              /* Bewegung melden; Rad: Zeilen   */

static unsigned getkey(void)
{
    unsigned k;
    show();
    for (;;) {
        if (wheel_n) {                  /* je Zeile ein Pfeil             */
            k = wheel_n < 0 ? K_UP << 8 : K_DOWN << 8;
            wheel_n += wheel_n < 0 ? 1 : -1;
            return k;
        }
        if (!nbtn || KbdPeek())
            return KbdCharIn();
        if (MouReadEvent(&mev, 0) == 0) {
            if (!ptr_on) {              /* Zeiger erst, wenn die Maus     */
                MouShowPtr(1);          /* bewegt wird (sonst steht er    */
                ptr_on = 1;             /* als Block in der Mitte)        */
            }
#ifdef DRVL_DDI                         /* 5.x kennt kein Mausrad         */
            wheel_n = mev.wheel * 3;
#endif
            if (mev.buttons != mprev || (mdrag && (mev.buttons & MOU_LEFT)))
                return K_MOUSE;
            continue;
        }
        DosSleep(30);
    }
}

/* nach K_MOUSE: linke Taste eben gedrueckt? */
static int press(void)
{
    int p = (mev.buttons & MOU_LEFT) && !(mprev & MOU_LEFT);
    mprev = mev.buttons;
    return p;
}

/* Sondertaste -> Scancode, sonst 0 */
static unsigned ext_key(unsigned k)
{
    unsigned char c = (unsigned char)k, sc = (unsigned char)(k >> 8);
    return k != K_MOUSE && KEY_EXT(c, sc) ? sc : 0;
}

/* ---- Hauptbild -------------------------------------------------------- */
#define BW      20                      /* Breite der Knoepfe             */
static int sel;

static unsigned brow(unsigned i)        /* Textzeile, Knopf +- 1 Zeile    */
{
    unsigned p = (R - 4) / NROW;        /* 25 Zeilen: alle 3, wie MSD     */
    if (p > 4)
        p = 4;
    return (R - p * NROW) / 2 + 1 + (i % NROW) * p;
}

static unsigned bcol(unsigned i) { return i < NROW ? 1 : 46; }

/* Knopf mit halben Zeilen oben und unten und Schatten; Zeichen DCh/DFh/DBh */
static void button(unsigned i)
{
    unsigned r = brow(i), c = bcol(i), n = slen(bname[i]), x = c + (BW - n) / 2, k;
    char h[2];
    fillc(r - 1, c, '\xDC', A_EDGE, BW);
    fillc(r, c, ' ', A_BTN, BW);
    fillc(r, c + BW, '\xDB', A_SHB, 1);
    fillc(r + 1, c, '\xDF', A_EDGE, 1);
    fillc(r + 1, c + 1, '\xDC', A_SHG, BW - 1);
    fillc(r + 1, c + BW, '\xDB', A_SHB, 1);
    put(r, x, bname[i], A_BTN, n);
    h[0] = bkey[i];
    for (k = 0; bname[i][k] && up(bname[i][k]) != h[0]; k++)
        ;
    if (k < n)
        fillc(r, x + k, bname[i][k], A_KEY, 1);
    if (i == (unsigned)sel) {
        fillc(r, c, '\x10', A_SEL, 1);
        fillc(r, c + BW - 1, '\x11', A_SEL, 1);
    }
    n = i < NROW ? SW1 : SW2;
    put(r, c + BW + 2, sum[i][0], A_BG, n);
    put(r + 1, c + BW + 2, sum[i][1], A_BG, n);
    if (i == P_DRV)
        put(r + 2, c + BW + 2, drv3, A_BG, n);
}

/* ---- Menueleiste (Bedienung wie in FM und EDIT) ----------------------- */
#define NMENU   3
enum { C_NONE, C_SAVE, C_AUTO, C_CONF, C_QUIT, C_READ, C_MONO, C_MEM, C_LOG, C_HELP, C_INFO };
struct item { const char *text, *key; int cmd; };   /* text 0 = Strich    */

static const struct item m_file[] = {
    { "&Bericht speichern...", "", C_SAVE },
    { 0, 0, 0 },
    { "&AUTOEXEC.CMD ansehen", "", C_AUTO },
    { "&CONFIG.SYS ansehen", "", C_CONF },
    { 0, 0, 0 },
    { "B&eenden", "F3", C_QUIT },
    { 0, 0, -1 } };
static const struct item m_util[] = {
    { "&Speicherbelegung (MEM)", "", C_MEM },
    { "&Kernelmeldungen (DMESG)", "", C_LOG },
    { 0, 0, 0 },
    { "&Neu einlesen", "Strg+R", C_READ },
    { "Sch&warzwei\xE1", "F5", C_MONO },
    { 0, 0, -1 } };
static const struct item m_help[] = {
    { "&Tasten", "F1", C_HELP },
    { "&Info \x81" "ber MSD...", "", C_INFO },
    { 0, 0, -1 } };
static const char *const mtitle[NMENU] = { "&Datei", "&Werkzeuge", "&Hilfe" };
static const struct item *const mitems[NMENU] = { m_file, m_util, m_help };
static unsigned mx, mw;                 /* Spalte, innere Breite          */

static unsigned hot_len(const char *s)
{
    unsigned n = 0;
    for (; *s; s++)
        n += *s != '&';
    return n;
}

static char hot_char(const char *s)
{
    for (; *s; s++)
        if (*s == '&')
            return up(s[1]);
    return 0;
}

static void out_hot(unsigned r, unsigned c, const char *s, unsigned a, unsigned ah)
{
    for (; *s; s++)
        if (*s == '&' && s[1])
            fillc(r, c++, *++s, ah, 1);
        else
            fillc(r, c++, *s, a, 1);
}

static unsigned menu_col(unsigned m)
{
    unsigned c = 2, i;
    for (i = 0; i < m; i++)
        c += hot_len(mtitle[i]) + 3;
    return c;
}

static unsigned bar_hit(unsigned c)     /* Menue unter Spalte c, NMENU = keins */
{
    unsigned m, x;
    for (m = 0; m < NMENU; m++) {
        x = menu_col(m);
        if (c + 1 >= x && c <= x + hot_len(mtitle[m]))
            break;
    }
    return m;
}

/* Alt+Buchstabe -> Menue, NMENU = keins; Buchstabe aus dem Titel (LANG=) */
static unsigned alt_menu(unsigned sc)
{
    static const char keys[] = "QWERTZUIOP\0\0\0\0ASDFGHJKL\0\0\0\0\0YXCVBNM";
    unsigned m = NMENU;
    if (sc >= 0x10 && sc < 0x10 + sizeof(keys) - 1 && keys[sc - 0x10])
        for (m = 0; m < NMENU && hot_char(mtitle[m]) != keys[sc - 0x10]; m++)
            ;
    return m;
}

static void draw_bar(unsigned active)
{
    unsigned m, c;
    fillc(0, 0, ' ', A_BAR, 80);
    for (m = 0; m < NMENU; m++) {
        c = menu_col(m);
        if (m == active)
            fillc(0, c - 1, ' ', A_BARS, hot_len(mtitle[m]) + 2);
        out_hot(0, c, mtitle[m], m == active ? A_BARS : A_BAR, m == active ? A_HOTS : A_KEY);
    }
}

static void status(const char *s)
{
    put(R - 1, 0, "", A_BAR, 80);
    put(R - 1, 1, s, A_BAR, 78);
}

static void draw_main(void)
{
    unsigned i;
    for (i = 1; i + 1 < R; i++)
        fillc(i, 0, ' ', A_BG, 80);
    draw_bar(NMENU);
    for (i = 0; i < NB; i++)
        button(i);
    status("ALT Men\x81, Buchstabe oder Pfeile + Eingabe Einzelheiten, F3 beendet MSD");
}

static void frame(unsigned r, unsigned c, unsigned w, char l, char m, char e)
{
    fillc(r, c, l, A_BAR, 1);
    fillc(r, c + 1, m, A_BAR, w - 2);
    fillc(r, c + w - 1, e, A_BAR, 1);
}

static unsigned draw_menu(unsigned m, unsigned cur)     /* -> Zahl der Zeilen */
{
    const struct item *it;
    unsigned n, k, kw = 0;
    mw = 0;
    for (it = mitems[m]; it->cmd >= 0; it++)
        if (it->text) {
            if ((k = hot_len(it->text)) > mw)
                mw = k;
            if ((k = slen(it->key)) > kw)
                kw = k;
        }
    mw += kw + 5;
    mx = menu_col(m) - 1;
    frame(1, mx, mw + 2, '\xDA', '\xC4', '\xBF');
    for (n = 0, it = mitems[m]; it->cmd >= 0; it++, n++) {
        if (!it->text) {
            frame(2 + n, mx, mw + 2, '\xC3', '\xC4', '\xB4');
        } else {
            frame(2 + n, mx, mw + 2, '\xB3', ' ', '\xB3');
            if (n == cur)
                fillc(2 + n, mx + 1, ' ', A_BARS, mw);
            if (it->cmd == C_MONO && mono)
                fillc(2 + n, mx + 1, '\xFB', n == cur ? A_BARS : A_BAR, 1);
            out_hot(2 + n, mx + 2, it->text, n == cur ? A_BARS : A_BAR, n == cur ? A_HOTS : A_KEY);
            k = slen(it->key);
            put(2 + n, mx + mw - k, it->key, n == cur ? A_BARS : A_BAR, k);
        }
        shade(2 + n, mx + mw + 2, 2);
    }
    frame(2 + n, mx, mw + 2, '\xC0', '\xC4', '\xD9');
    shade(2 + n, mx + mw + 2, 2);
    shade(3 + n, mx + 2, mw + 2);
    return n;
}

/* Menue m bedienen, open: aufgeklappt -> C_* */
static int menu(unsigned m, int open)
{
    const struct item *it;
    unsigned cur = 0, n = 0, k, sc, x;
    int p, rel, cmd = C_NONE;
    char c;

    mdrag = 1;
    status("Pfeile und Eingabe w\x84hlen, ESC schlie\xE1t das Men\x81");
    for (;;) {
        for (k = 1; k + 1 < R; k++)
            fillc(k, 0, ' ', A_BG, 80);
        for (k = 0; k < NB; k++)
            button(k);
        draw_bar(m);
        it = mitems[m];
        if (open)
            n = draw_menu(m, cur);
        k = getkey();
        if (k == K_MOUSE) {
            rel = !(mev.buttons & MOU_LEFT) && (mprev & MOU_LEFT);
            p = press();
            if (mev.row == 0) {
                x = bar_hit(mev.col);
                if (x < NMENU && (mev.buttons & MOU_LEFT) && (x != m || !open)) {
                    m = x;
                    cur = 0;
                    open = 1;
                } else if (p)           /* daneben oder noch einmal: zu   */
                    break;
                continue;
            }
            if (open && mev.row >= 2 && mev.row < 2 + n && mev.col > mx && mev.col <= mx + mw) {
                if (it[mev.row - 2].text) {
                    cur = mev.row - 2;
                    if (rel) {
                        cmd = it[cur].cmd;
                        break;
                    }
                }
                continue;
            }
            if (p)
                break;
            continue;
        }
        c = up((char)k);
        sc = ext_key(k);
        if (k == KEY_ALT || c == 27 || sc == K_F10)
            break;
        if (c == 13) {
            if (open) {
                cmd = it[cur].cmd;
                break;
            }
            open = 1;
        } else if (sc == K_LEFT || sc == K_RIGHT) {
            m = (m + (sc == K_LEFT ? NMENU - 1 : 1)) % NMENU;
            cur = 0;
        } else if (sc == K_UP || sc == K_DOWN) {
            if (!open)
                open = 1;
            else
                do
                    cur = (cur + (sc == K_UP ? n - 1 : 1)) % n;
                while (!it[cur].text);
        } else if (sc) {
            if ((x = alt_menu(sc)) < NMENU) {
                m = x;
                cur = 0;
                open = 1;
            }
        } else if (open) {
            for (x = 0; x < n; x++)
                if (it[x].text && hot_char(it[x].text) == c)
                    cmd = it[x].cmd;
            if (cmd != C_NONE)
                break;
        } else
            for (x = 0; x < NMENU; x++)
                if (hot_char(mtitle[x]) == c) {
                    m = x;
                    cur = 0;
                    open = 1;
                }
    }
    mdrag = 0;
    return cmd;
}

/* ---- Fenster ---------------------------------------------------------- */
#define BX      5                       /* Spalte, Breite                 */
#define BB      (LW + 4)
#define M_OK    0
#define M_YN    1
#define M_FLD   2                       /* Eingabefeld unter dem Text     */

static void push(unsigned r, unsigned c, const char *s, int on)
{
    unsigned n = slen(s);
    fillc(r, c, ' ', on ? A_OK : A_BARS, 10);
    put(r, c + (10 - n) / 2, s, on ? A_OK : A_BARS, n);
    fillc(r, c + 10, '\xDC', A_BAR, 1);
    fillc(r + 1, c + 1, '\xDF', A_BAR, 10);
}

/* Karte hellgrau auf schwarz, ROM hellgrau (C_ROM); die Muster der Legende ebenso */
static void map_put(unsigned r, unsigned c, const char *s, unsigned w)
{
    for (; w; w--, c++, s++)
        if (*s == M_ROM)
            fillc(r, c, C_ROM, A_ROM, 1);
        else
            put(r, c, s, A_MAP, 1);
}

static void map_color(unsigned r, unsigned c, unsigned n)
{
    const char *l = lines[n];
    unsigned i;
    if (n)
        map_put(r, c + MAPC, l + MAPC, 16);
    else
        for (i = 1; l[i]; i++)
            if (l[i] == l[i + 1] && l[i - 1] == ' ' && l[i] != ' ')
                map_put(r, c + i, l + i, 2);
}

/* zeigt lines[] in einem Fenster, rollt bei Bedarf -> 1 OK/Ja, 0 Nein/ESC */
static int window(const char *title, int mode, char *fld, unsigned max)
{
    static const char *const lab[3] = { "OK", "Ja\0", "Nein" };
    static const char *const hint[3] = {
        "Eingabe oder ESC schlie\xE1t das Fenster",
        "J oder N",
        "Namen eingeben, Eingabe best\x84tigt, ESC bricht ab" };
    unsigned ns = nl, h, top, first = 0, i, k, sc, n, pos, view, btn = 0, b1, b2, t0;
    char c;

    h = mode == M_FLD ? 9 : 7;          /* Rahmen, Leerzeilen, Knopf      */
    t0 = 2;
    if (mapon)                          /* Karte: C000-FFFF auf einmal    */
        h = 6, t0 = 1;
    n = mapon ? R - 2 : R - 3;
    if (ns > n - h)
        ns = n - h;
    h += ns;
    top = (R - h) / 2;
    b1 = mode == M_YN ? 28 : 35;
    b2 = 42;
    pos = mode == M_FLD ? slen(fld) : 0;
    for (;;) {
        for (i = 0; i < h; i++)
            frame(top + i, BX, BB, i == 0 ? '\xDA' : i == h - 1 ? '\xC0' : '\xB3',
                  i == 0 || i == h - 1 ? '\xC4' : ' ',
                  i == 0 ? '\xBF' : i == h - 1 ? '\xD9' : '\xB3');
        n = slen(title);
        put(top, 39 - n / 2, "", A_BAR, n + 2);
        put(top, 40 - n / 2, title, A_BAR, n);
        for (i = 0; i < ns; i++) {
            put(top + t0 + i, BX + 2, lines[first + i], A_BAR, LW);
            if (mapon)
                map_color(top + t0 + i, BX + 2, first + i);
        }
        if (nl > ns) {                  /* Rollbalken im Rahmen           */
            fillc(top + t0, BX + BB - 1, '\x1E', A_BAR, 1);
            for (i = 1; i + 1 < ns; i++)
                fillc(top + t0 + i, BX + BB - 1, '\xB0', A_BAR, 1);
            fillc(top + t0 + ns - 1, BX + BB - 1, '\x1F', A_BAR, 1);
            fillc(top + t0 + 1 + first * (ns - 3) / (nl - ns), BX + BB - 1, '\xDB', A_BAR, 1);
        }
        push(top + h - 3, b1, lab[mode == M_YN], btn == 0);
        if (mode == M_YN)
            push(top + h - 3, b2, lab[2], btn == 1);
        status(nl > ns ? ROLLT :
               hint[mode]);
        if (mode == M_FLD) {
            view = pos > LW - 1 ? pos - (LW - 1) : 0;
            put(top + 3 + ns, BX + 2, fld + view, A_OK, LW);
            VioSetCurPos(top + 3 + ns, BX + 2 + pos - view);
        }
        if (first == 0)
            for (i = 0; i < h; i++) {   /* nur dunkler, geht mehrfach     */
                if (top + 1 + i >= R - 1)
                    break;              /* Statuszeile                    */
                shade(top + 1 + i, BX + BB, 2);
                if (i == h - 1)
                    shade(top + h, BX + 2, BB);
            }
        k = getkey();
        if (k == K_MOUSE) {
            if (!press())
                continue;
            if (mev.row == top + h - 3 && mev.col >= b1 && mev.col < b1 + 10)
                k = 13, btn = 0;
            else if (mode == M_YN && mev.row == top + h - 3 && mev.col >= b2 && mev.col < b2 + 10)
                k = 13, btn = 1;
            else if (nl > ns && mev.col == BX + BB - 1 && mev.row >= top + t0 && mev.row < top + t0 + ns) {
                i = mev.row - top - t0;  /* Pfeile zeilen-, sonst seitenweise */
                k = (i == 0 ? K_UP : i == ns - 1 ? K_DOWN : i <= ns / 2 ? K_PGUP : K_PGDN) << 8;
            } else if (mode == M_OK && (mev.row < top || mev.row >= top + h ||
                       mev.col < BX || mev.col >= BX + BB))
                k = 27;                 /* daneben                        */
            else
                continue;
        }
        c = up((char)k);
        sc = ext_key(k);
        if (sc) {
            if (mode == M_FLD) {
                if (sc == K_LEFT && pos) pos--;
                else if (sc == K_RIGHT && fld[pos]) pos++;
                else if (sc == K_HOME) pos = 0;
                else if (sc == K_END) pos = slen(fld);
                else if (sc == 0x53 && fld[pos])
                    for (i = pos; fld[i]; i++)
                        fld[i] = fld[i + 1];
                continue;
            }
            if (mode == M_YN && (sc == K_LEFT || sc == K_RIGHT))
                btn = !btn;
            n = nl - ns;                /* letzte moegliche erste Zeile   */
            if (sc == K_UP && first) first--;
            else if (sc == K_DOWN && first < n) first++;
            else if (sc == K_PGUP) first = first > ns ? first - ns : 0;
            else if (sc == K_PGDN) first = first + ns < n ? first + ns : n;
            else if (sc == K_HOME) first = 0;
            else if (sc == K_END) first = n;
            else if (sc == K_F3) break;
            continue;
        }
        if (c == 27)
            break;
        if (c == 13) {
            VioSetCurPos(0xFF, 0);
            return btn == 0;
        }
        if (mode == M_FLD) {
            c = (char)k;
            n = slen(fld);
            if (c == 8 && pos) {
                for (i = --pos; fld[i]; i++)
                    fld[i] = fld[i + 1];
            } else if ((unsigned char)c >= ' ' && n < max - 1) {
                for (i = n + 1; i > pos; i--)
                    fld[i] = fld[i - 1];
                fld[pos++] = c;
            }
        } else if (mode == M_YN) {
            if (c == 9)
                btn = !btn;
            else if (c == 'J' || c == 'Y')
                return 1;
            else if (c == 'N')
                return 0;
        } else if (c == ' ')
            break;
    }
    VioSetCurPos(0xFF, 0);
    return 0;
}

static int message(const char *title, const char *a, const char *b, int mode)
{
    nl = 0;
    line(a, 0);
    if (b)
        line(b, 0);
    draw_main();
    return window(title, mode, 0, 0);
}

/* ---- Bericht ---------------------------------------------------------- */
static unsigned rep_h = STDOUT, rep_err;

static void o(const char *s)
{
    unsigned n = slen(s);
    if (n && DosWrite(rep_h, (char *)s, n) != n)
        rep_err = 1;
}

static void report(void)
{
    unsigned k, i;
    rep_err = 0;
    o("MSD - AT-DOS Systemdiagnose\r\n");
    for (k = 0; k < NB && !rep_err; k++) {
        o("\r\n---- ");
        o(bare(bname[k]));
        o(" ----\r\n");
        detail(k);
        for (i = 0; i < nl; i++) {
            o(lines[i]);
            o("\r\n");
        }
    }
}

static int report_to(const char *name)  /* -> 1 = geschrieben             */
{
    unsigned h = DosCreate(name);
    if (FAPI_FAILED(h))
        return 0;
    rep_h = h;
    report();
    if (DosClose(h))
        rep_err = 1;
    rep_h = STDOUT;
    return !rep_err;
}

static void save(void)
{
    static char name[FAPI_PATHLEN];
    if (!name[0])
        scopy(name, "BERICHT.TXT", sizeof(name));
    nl = 0;
    line("Alle Angaben in eine Textdatei schreiben:", 0);
    draw_main();
    if (!window("Bericht speichern", M_FLD, name, sizeof(name)) || !name[0])
        return;
    if (exists(name) && !message("Bericht speichern", name, "Die Datei gibt es schon. Ersetzen?", M_YN))
        return;
    message("Bericht speichern", name, report_to(name) ? "Der Bericht ist gespeichert." :
            "Die Datei l\x84\xE1t sich nicht schreiben.", M_OK);
}

/* ---- Befehle ---------------------------------------------------------- */
static void full(void)
{
    R = VioSetMode(1);
    if (FAPI_FAILED(R) || R < 25)
        R = 25;
    lvb = VioGetBuf();
    if (FAPI_FAILED(lvb) || !lvb) {
        VioSetMode(0);
        puts("Bildschirmpuffer nicht verf\x81gbar.\r\n");
        DosExit(1);
    }
    VioSetCurPos(0xFF, 0);              /* Cursor aus                     */
}

/* Befehl ueber CMD /C, danach zurueck ins Vollbild */
static void run(const char *cmd)
{
    unsigned k;
    if (FAPI_FAILED(DosGetEnv("COMSPEC", tmp, sizeof(tmp))))
        scopy(tmp, "CMD.EXE", sizeof(tmp));
    scat(tmp, " /C ", sizeof(tmp));
    scat(tmp, cmd, sizeof(tmp));
    if (ptr_on)
        MouShowPtr(0);
    ptr_on = 0;
    DosFreeSeg(lvb);
    VioSetMode(0);
    k = DosExecPgm(tmp, EXEC_SYNC);
    full();
    if (nbtn)
        MouOpen();
    if (k)
        message("MSD", "Der Befehl lie\xE1 sich nicht starten:", cmd, M_OK);
}

static void view(const char *file)
{
    static char c[40];
    const char *f = boot_file(file);
    if (!exists(f)) {
        message("MSD", "Die Datei gibt es nicht:", f, M_OK);
        return;
    }
    scopy(c, "LESS ", sizeof(c));
    scat(c, f, sizeof(c));
    run(c);
}

static void do_cmd(int cmd)
{
    switch (cmd) {
    case C_SAVE: save(); break;
    case C_AUTO: view("\\AUTOEXEC.CMD"); break;
    case C_CONF: view("\\CONFIG.SYS"); break;
    case C_QUIT: quit = 1; break;
    case C_READ: collect(); break;
    case C_MONO: mono = !mono; break;
    case C_MEM:  run("MEM /C | LESS"); break;
    case C_LOG:  run("DMESG | LESS"); break;
    case C_HELP:
        nl = 0;
        line("Buchstabe", "\x94" "ffnet den Knopf mit dem roten Buchstaben");
        line("Pfeile, Eingabe", "Knopf w\x84hlen und \x94" "ffnen");
        line("Maus\0", MAUSH);
        line("ALT, F10", "Men\x81leiste");
        line("F5", "Schwarzwei\xE1 an/aus");
        line("Strg+R", "Angaben neu einlesen");
        line("F3, ESC", "Ende");
        line("", 0);
        line("MSD /S [Datei]", "Bericht ohne Oberfl\x84" "che (Ausgabe umleitbar)");
        draw_main();
        window("Tasten", M_OK, 0, 0);
        break;
    case C_INFO:
        message("Info", "MSD - Systemdiagnose, Teil von AT-DOS " ATDOS_VER,
                "Freie Software unter der GNU GPL, Version 2 oder neuer", M_OK);
        break;
    }
}

static void open_page(unsigned k)
{
    sel = (int)k;
    draw_main();
    detail(k);
    window(bare(bname[k]), M_OK, 0, 0);
    mapon = 0;
}

static void key(unsigned k)
{
    unsigned i, sc = ext_key(k);
    char c;

    if (k == K_MOUSE) {
        if (!press())
            return;
        if (mev.row == 0) {
            if ((i = bar_hit(mev.col)) < NMENU)
                do_cmd(menu(i, 1));
            return;
        }
        for (i = 0; i < NB; i++)
            if (mev.row + 1 >= brow(i) && mev.row <= brow(i) + 1 &&
                mev.col >= bcol(i) && mev.col < bcol(i) + BW) {
                open_page(i);
                return;
            }
        return;
    }
    if (k == KEY_ALT || sc == K_F10) {
        do_cmd(menu(0, 0));
        return;
    }
    if (sc) {
        if ((i = alt_menu(sc)) < NMENU) {   /* diese Codes nur mit Alt    */
            do_cmd(menu(i, 1));
            return;
        }
        switch (sc) {
        case K_UP:    if (sel % NROW) sel--; break;
        case K_DOWN:  if (sel % NROW < NROW - 1) sel++; break;
        case K_LEFT:  if (sel >= NROW) sel -= NROW; break;
        case K_RIGHT: if (sel < NROW) sel += NROW; break;
        case K_F1:    do_cmd(C_HELP); break;
        case K_F3:    do_cmd(C_QUIT); break;
        case K_F5:    do_cmd(C_MONO); break;
        }
        return;
    }
    c = up((char)k);
    if (c == 27)
        quit = 1;
    else if (c == 9)
        sel = (sel + 1) % NB;
    else if (c == 13)
        open_page((unsigned)sel);
    else if (c == 18)                   /* Strg+R                         */
        do_cmd(C_READ);
    else
        for (i = 0; i < NB; i++)
            if (c == bkey[i]) {
                open_page(i);
                return;
            }
}

void main(void)
{
    char *a;

    DosGetArgs(args);
    a = skip(args);
    if (a[0] == '/' && a[1] == '?') {
        puts("Zeigt Angaben \x81" "ber den Rechner und das System.\r\n\r\n"
             "MSD [/S [Datei]]\r\n\r\n"
             "  /S  Bericht auf die Standardausgabe bzw. in die Datei\r\n");
        return;
    }
    if (sysinfo()) {
        puts("DosSysInfo fehlt im Kernel.\r\n");
        DosExit(1);
    }
#ifdef CPU386
    if (si.cpu >= 4)
        cpu_name(&cn, 1);
#endif
    DosMemInfo(&mi);
    if (a[0] == '/' && up(a[1]) == 'S') {
        R = VioGetRows();
        nbtn = MouOpen();
        word(skip(a + 2), tmp, sizeof(tmp));
        if (!tmp[0])
            report();
        else if (!report_to(tmp)) {
            puts("Die Datei l\x84\xE1t sich nicht schreiben.\r\n");
            DosExit(1);
        }
        return;
    }
    nbtn = MouOpen();
    full();
    collect();
    while (!quit) {
        draw_main();
        key(getkey());
    }
    if (ptr_on)
        MouShowPtr(0);
    VioSetMode(0);
}
