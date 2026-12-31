/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SYSINFO - Diagnose in der Oberflaeche (docs/GUI-NATIV.md "Diagnose")
 *
 * Seit 6.8/5.8 nach dem Vorbild der Windows-NT-Diagnose, eigener Entwurf:
 * zehn Seiten (Version, System, Anzeige, Laufwerke, Speicher, Treiber,
 * Dienste, Ressourcen, Umgebung, Netzwerk), dazu ein Bericht ueber alles
 * als Textdatei. Zeigt nur an, aendert nichts. FX-Prozess, alles ueber die
 * FAPI; die Dienste liest svc_list.c (auch in CTLSYS).
 *
 * Eine Seite ist eine Tabelle: Zeilen im Textpuffer pool[], Spalten durch
 * Tabulator getrennt. Spalten mit Breite 0 stehen nur in den Eigenschaften
 * (Eingabe, Doppelklick) und im Bericht.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "../include/guiproto.h"
#include "../include/drv.h"
#if defined(CPU386) || defined(FAPI32)
#include "../include/cpuname.h"
#endif
#ifndef FAPI32                          /* 7.x: kernel7/build.sh gibt sie mit */
#include "../build/version.h"
#include "../build/atver.h"
#endif
#define NET_NO_PTON
#include "net.h"

static char line[300], tmp[300];

#define CTL_SMALL
#define CTL_NODLG
#define CFG_NO_PUT
#define CFG_RDONLY
#include "ctl_util.c"
#include "ctl_cfg.c"
#include "svc_list.c"

#define TITLE "AT-DOS-Diagnose\0\0\0"
#define WM_GETDLGCODE 0x0087
#ifndef WM_SETFONT
#define WM_SETFONT 0x0030
#endif

static struct fapi_sysinfo si;
static struct fapi_meminfo mi;
static struct fapi_cacheinfo ci;
static struct fapi_proc2 pr;
static struct fapi_drvinfo di;
static struct fapi_res rs;
static struct fapi_pcidev pd;
/* cpu = 3: auf main genau der 386 (486 meldet 4), auf 5.x (ohne CPU386)
   "386 oder neuer" - der 5.x-Kernel unterscheidet den 486 nicht */
#ifdef CPU386
#define T386  "80386"
#else
#define T386  "80386 oder neuer"
#endif

static void cat(char *d, const char *s)
{
    d += slen(d);
    while ((*d++ = *s++) != 0)
        ;
}
static void fmtnum(char *d, DWORD v)    /* mit Punkten, ohne 32-Bit-Division */
{
    static const DWORD p10[] = { 1000000000UL, 100000000UL, 10000000UL, 1000000UL,
                                 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    short i, any = 0, k = 0;
    for (i = 0; i < 10; i++) {
        char c = '0';
        while (v >= p10[i]) { v -= p10[i]; c++; }
        if (c != '0' || any || i == 9) {
            if (any && (10 - i) % 3 == 0)
                d[k++] = '.';
            d[k++] = c;
            any = 1;
        }
    }
    d[k] = 0;
}
#if defined(CPU386) || defined(FAPI32)
static void catn(char *d, DWORD v)
{
    fmtnum(d + slen(d), v);
}
static struct cpuname cn;               /* include/cpuname.h */
#endif

/* ---- Tabelle der Seite --------------------------------------------------- */
#define POOL  16000
#define NROW  300
#define NCOL  10
static char pool[POOL], big[640];
static WORD pn, ro[NROW], rh[NROW];     /* Ende, Zeilenanfang, Pruefsumme */
static BYTE rk[NROW];                   /* 1 = Ueberschrift               */
static short nrow, pg, cur, top;

#ifdef FAPI32                           /* 7.x: dazu die Seite "Geraete"  */
#define DEVPAGE(...) __VA_ARGS__,
#define WX(a, b) (b)                    /* das Fenster ist hier breiter   */
enum { P_VER, P_SYS, P_DEV, P_DISP, P_DRV, P_MEM, P_DD, P_SVC, P_RES, P_ENV, P_NET, NPG };
#else
#define DEVPAGE(...)
#define WX(a, b) (a)
enum { P_VER, P_SYS, P_DISP, P_DRV, P_MEM, P_DD, P_SVC, P_RES, P_ENV, P_NET, NPG };
#endif
#define TROW ((NPG + 1) / 2)            /* Reiter je Reihe                */
static const char *const pname[NPG] = { "Version", "System", DEVPAGE("Ger\xE4te") "Anzeige", "Laufwerke", "Speicher",
                                        "Treiber", "Dienste\0", "Ressourcen", "Umgebung\0\0\0", "Netzwerk" };
/* Kopfzeile ("" = keine: Name und Wert) und Breiten in Punkten */
static const char *const phead[NPG] = { "", "",
    DEVPAGE("Ger\xE4t\tArt\tTreiber\tIRQ\tAnschluss\tDMA\tAdressen\tKennung\tBezeichnung") "",
    "Laufwerk\tArt\tDateisystem\tBezeichnung\tGr\xF6\xDF" "e\tFrei\tNummer\tTreiber\tZustand", "",
#ifdef FAPI32
    "Treiber\tArt\tBeschreibung\tRessourcen\tLaufwerke",
#else
    "Datei\tArt\tBeschreibung\tRessourcen\tLaufwerke",
#endif
    "Dienst\tZustand\tStart\tBefehl\tBeschreibung",
    "Ressource\tGer\xE4t\tTreiber", "Variable\tWert", "" };
static const short pwid[NPG][NCOL] = {
    { 150, 330 }, { 150, 330 }, DEVPAGE({ 216, 114, 70, 28, 122 }) { 150, 330 }, { 58, WX(96, 150), 74, 92, 76, 76 }, { 190, 290 },
    { 96, 90, 190, WX(110, 174) }, { 140, 76, 80, 180 }, { 110, 230, 130 }, { 130, 350 }, { WX(150, 176), 330 } };

static void ch(char c)
{
    if (pn < POOL - 1)
        pool[pn++] = c;
}
static void S(const char *s)
{
    for (; *s; s++)
        ch(*s);
}
static void O(const char *s)            /* Text in der Codepage           */
{
    static char a[300];
    char *p;
    scpy(a, s, sizeof(a));
    GuiOemToAnsi(a, a);
    for (p = a; *p; p++)
        ch((BYTE)*p < ' ' ? ' ' : *p);
}
static void T(void) { ch('\t'); }
static void N(DWORD v)
{
    static char b[16];
    fmtnum(b, v);
    S(b);
}
static void X(WORD v, short n)          /* n Hexstellen                   */
{
    static const char hx[] = "0123456789ABCDEF";
    while (n--)
        ch(hx[(v >> (n << 2)) & 15]);
}
static void row(void)                   /* neue Zeile, die alte endet     */
{
    if (nrow && pn < POOL)
        pool[pn++] = 0;
    if (pn >= POOL - 1 || nrow == NROW) {       /* voll: letzte Zeile neu */
        pn = ro[--nrow];
    }
    rk[nrow] = 0;
    ro[nrow++] = pn;
}
static void sec(const char *s) { row(); rk[nrow - 1] = 1; S(s); }
static void K(const char *s) { row(); S(s); T(); }      /* Name, dann Wert */
static void KB(DWORD kb)                /* ab 10 MB in MB                 */
{
    if (kb >= 10240UL) {
        N(kb >> 10);
        S(" MB");
    } else {
        N(kb);
        S(" KB");
    }
}
static void kkb(const char *s, DWORD kb)
{
    K(s);
    N(kb);
    S(" KB");
}
static WORD pct(DWORD a, DWORD b)       /* a von b in Prozent             */
{
    while (b > 600UL) {
        a >>= 1;
        b >>= 1;
    }
    return b ? (WORD)a * 100 / (WORD)b : 0;
}
/* Zeilen ab f nach dem Text ordnen */
static void sortrows(short f)
{
    short i, j;
    WORD v;
    const char *a, *b;
    pool[pn] = 0;
    for (i = f + 1; i < nrow; i++) {
        v = ro[i];
        for (j = i; j > f; j--) {
            for (a = pool + ro[j - 1], b = pool + v; *a && upc(*a) == upc(*b); a++, b++)
                ;
            if (upc(*a) <= upc(*b))
                break;
            ro[j] = ro[j - 1];
        }
        ro[j] = v;
    }
}

/* ---- Seiten -------------------------------------------------------------- */
static char sysdrv;
static void env(const char *name, const char *none)
{
    if (FAPI_FAILED(DosGetEnv(name, tmp, sizeof(tmp))) || !tmp[0])
        S(none);
    else
        O(tmp);
}
static void p_ver(void)
{
    WORD i, n = 0, th = 0, box = 0, min = 0;
    DWORD sec = 0;
    K("Betriebssystem");
    S("AT-DOS " ATDOS_VER);
    K("Build");
    S(ATDOS_BUILD " (" ATDOS_REV ", " ATDOS_DATE ")");
    K("FAPI-Version");
    i = DosGetVersion();
    N(i >> 8);
    ch('.');
    if ((i & 0xFF) < 10)
        ch('0');
    N(i & 0xFF);                        /* 6.10 -> 6.100 (Neben * 10)     */
    K("Betriebsart");
#ifdef FAPI32
    S("32 Bit, Protected Mode mit Seitenverwaltung, pr\xE4" "emptiv");
#elif defined(CPU386)
    S("16 Bit, Protected Mode mit Seitenverwaltung, pr\xE4" "emptiv");
#else
    S("16 Bit, Protected Mode");
#endif
    K("Startlaufwerk");
    ch(sysdrv);
    ch(':');
    K("Systemverzeichnis");
    ch(sysdrv);
    S(":\\DOS\\SYSTEM");
    K("Rechnername");
    env("COMPUTERNAME", "ATDOS");
    K("Benutzer");
    env("USERNAME", "nicht angemeldet");
#ifdef CPU386
    K("Sprache\0");
    S("Deutsch");
#endif
    K("Codepage\0");
    i = DosGetCp();
    num(tmp, i);
    S(tmp);
    for (i = 0; i < 96; i++) {
        if (FAPI_FAILED(DosProc(PROC_INFO2, i, &pr)))
            break;
        if (!pr.p.state)
            continue;
        if (pr.p.kind == 3)
            th++;
        else
            n++;
        if (pr.p.kind == 1 || pr.p.kind == 2)   /* laufend, geparkt       */
            box++;
        if (pr.p.flags & PROC_SELF)
            sec = pr.now;
    }
    K("Laufende Programme");
    N(n);
    if (box) {
        S(", davon DOS-Boxen: ");
        N(box);
    }
    if (th) {
        S(", weitere Threads: ");
        N(th);
    }
    while (sec >= 6000UL) {             /* Takte -> Minuten               */
        sec -= 6000UL;
        min++;
    }
    K("Laufzeit");
    if (min >= 60) {
        N(min / 60);
        S(" Std. ");
    }
    N(min % 60);
    S(" Min.");
}

static const char *const fdt[] = { "", "5,25 Zoll, 360 KB", "5,25 Zoll, 1,2 MB", "3,5 Zoll, 720 KB",
                                   "3,5 Zoll, 1,44 MB", "3,5 Zoll, 2,88 MB" };
static void p_sys(void)
{
    static char b[160];
    static struct fapi_pnpdev np;
    short i, n;
    int fe = 0;
    K("Prozessor");
    b[0] = 0;
#if defined(CPU386) || defined(FAPI32)
    if (si.cpu >= 4 && cpu_name(&cn, 0)) {
        cat(b, cn.s);
        if (!cn.marke) {
            cat(b, " (Familie ");
            catn(b, cn.fam);
            cat(b, ", Modell ");
            catn(b, cn.mod);
            cat(b, ")");
        }
        fe = cn.fpu;
        S(b);
    } else
#endif
        S(si.cpu >= 4 ? "80486 oder neuer" : si.cpu >= 3 ? T386 : "80286");
    K("Koprozessor");
    /* ab dem 486 sitzt die FPU im Prozessor (486DX) - nur 486SX + 487 nicht */
    S(fe ? "im Prozessor" : b[0] ? (si.fpu ? "vorhanden" : "keiner") :
      si.fpu == 0 ? "keiner" : si.cpu >= 4 ? "im Prozessor" : si.fpu == 1 ? "80287" :
      si.cpu < 3 ? "80287XL" : "80387");
#ifdef FAPI32
    if (!si.bios_date[0])               /* UEFI                          */
        K("Firmware");
    else
#endif
    K("BIOS");
    si.bios_name[63] = 0;
    /* SeaBIOS (QEMU, Proxmox): die erste Kette mit "BIOS" im ROM ist dort
       eine Fehlermeldung des Startcodes                                  */
    if (si.bios_name[0] == 'I' && si.bios_name[1] == 'n' && si.bios_name[2] == 'v')
        O("SeaBIOS");
    else
        O(si.bios_name);
#ifdef FAPI32
    if (!si.bios_date[0])
        goto pci;
#endif
    K("BIOS-Datum");
    si.bios_date[8] = 0;
    S(si.bios_date);
    K("BIOS-Modellbyte");
    X(si.model, 2);
    ch('h');
#ifdef CPU386
    K("Energieverwaltung (APM)");
    if (si.rsv & 0x7F) {
        N((si.rsv >> 4) & 7);
        ch('.');
        N(si.rsv & 15);
        if (si.rsv & 0x80)
            S(" (abgeschaltet)");
    } else
        S("keine");
#endif
#ifdef FAPI32
pci:
#endif
    for (n = 0; !DosBusInfo(BUS_PCI, n, &pd); n++)
        ;
    K("PCI-Bus");
    if (n) {
        S("vorhanden, Ger\xE4te: ");
        N(n);
    } else
        S("keiner");
#ifdef FAPI32
    (void)np;
#else
    for (n = 0; !DosBusInfo(BUS_PNP, n, &np); n++)
        ;
    K("ISA-PnP-Ger\xE4te");
    if (n)
        N(n);
    else
        S("keine");
#endif
    for (i = 0; i < 4; i++)
        if (si.com[i]) {
            row();
            S("Serieller Anschluss COM");
            N(i + 1);
            T();
            S("Port ");
            X(si.com[i], 3);
            ch('h');
        }
    for (i = 0; i < 3; i++)
        if (si.lpt[i]) {
            row();
            S("Druckeranschluss LPT");
            N(i + 1);
            T();
            S("Port ");
            X(si.lpt[i], 3);
            ch('h');
        }
    for (i = 0; i < 2; i++)
        if (si.fdtype[i] && si.fdtype[i] < 6) {
            row();
            S("Diskettenlaufwerk ");
            ch((char)('A' + i));
            ch(':');
            T();
            S(fdt[si.fdtype[i]]);
        }
}

#ifdef DRVL_DDI
static struct drv_info dd;
static short drv_ddi(WORD i) { return di.kind == 1 && !DosDrvDdi(i, &dd); }
#else
/* 5.x: der Kernel kennt keine DRV_INFO - Art und Text der Treiber der
   286-Linie (tools/treiber.def) stehen hier                              */
static const struct { const char *name, *art, *desc; } dt[] = {
    { "AHA154X.SYS", "Laufwerke", "Adaptec AHA-154x, BusLogic (SCSI)" },
    { "IDE.SYS", "Laufwerke", "IDE/ATAPI, MFM, RLL, ESDI" },
    { "NCR5380.SYS", "Laufwerke", "NCR 5380/53C400 (SCSI)" },
    { "MOUSE.SYS", "Eingabe", "Maus (PS/2, seriell, Bus)" },
    { "W32.SYS", "Grafik", "Tseng ET4000/W32" },
    { "CIRRUS.SYS", "Grafik", "Cirrus Logic GD5426-5480" },
    { "EMU387.SYS", "System", "Emulator f\xFCr den Koprozessor" },
    { "SB16.SYS", "Klang", "Sound Blaster, AdLib, MPU-401" },
    { "WSS.SYS", "Klang", "Windows Sound System" },
    { "PAS16.SYS", "Klang", "Pro Audio Spectrum" },
    { "ESS.SYS", "Klang", "ESS AudioDrive" },
    { "GUS.SYS", "Klang", "Gravis Ultrasound" },
    { "NE2000.SYS", "Netzwerk", "NE1000/NE2000" },
    { "WD8003.SYS", "Netzwerk", "WD8003/WD8013 (SMC)" },
    { "3C503.SYS", "Netzwerk", "3Com EtherLink II" },
    { "3C509.SYS", "Netzwerk", "3Com EtherLink III" },
    { "PCNETISA.SYS", "Netzwerk", "AMD PCnet (ISA)" },
    { "TCPIP.SYS", "Netzwerk", "TCP/IP (IPv4, IPv6)" },
    { "ISO9660.IFS", "Dateisystem", "CD-ROM (ISO 9660, Joliet)" },
    { "HPFS.IFS", "Dateisystem", "HPFS (OS/2)" } };
static short dt_find(const char *n)
{
    short i;
    for (i = 0; i < (short)(sizeof(dt) / sizeof(dt[0])); i++)
        if (s_eq(dt[i].name, n))
            return i;
    return -1;
}
#endif
static short is_gfx(WORD i)             /* Grafiktreiber?                 */
{
#ifdef DRVL_DDI
    return drv_ddi(i) && dd.cls == DRVC_DISPLAY;
#else
    (void)i;
    return s_eq(di.name, "W32.SYS") || s_eq(di.name, "CIRRUS.SYS");
#endif
}
#ifdef FAPI32
static void drives(DWORD m);
static void rline(BYTE ty, WORD a, WORD n, const char *s, short nr, const char *drv);
#include "../kernel7/prog/sysdev.c"
#endif
static void p_disp(void)
{
#ifndef FAPI32
    static struct fapi_vesamode vm;
    short bp = GuiGetDeviceCaps(0, 12);         /* BITSPIXEL              */
#endif
    short n;
    WORD i;
    K("Aufl\xF6sung\0");
    N(GuiGetSystemMetrics(SM_CXSCREEN));
    S(" x ");
    N(GuiGetSystemMetrics(SM_CYSCREEN));
    S(" Punkte");
#ifndef FAPI32                          /* 7.x: weiss nur der Anzeigedienst */
    K("Farben");
    S(bp >= 32 ? "True Color (32 Bit)" : bp >= 24 ? "True Color (24 Bit)" :
      bp >= 16 ? "High Color (16 Bit)" : bp >= 8 ? "256 Farben" : "16 Farben");
#endif
    K("Grafiktreiber");
    for (i = n = 0; !DosDrvInfo(i, &di); i++) {
        if (!di.kind || !is_gfx(i))
            continue;
        if (n++)
            S(", ");
        S(di.name);
#ifdef DRVL_DDI
        if (dd.desc[0]) {
            S(" (");
            O(dd.desc);
            ch(')');
        }
#endif
    }
    if (!n)
        S("keiner, Standard-VGA bzw. VESA");
    K("Video-BIOS");
    si.vbios_name[63] = 0;
    if (si.vbios_name[0])
        O(si.vbios_name);
    else
        S("ohne Kennung");
#ifndef FAPI32
    K("VESA-BIOS");
    if (!FAPI_FAILED(VioVesa(VESA_MODE, 0, &vm)) && vm.version) {
        N(vm.version >> 8);
        ch('.');
        N(vm.version & 15);
        K("Bildspeicher");
        N(vm.mem_kb);
        S(" KB");
    } else
        S("keins");
#endif
    for (i = 0; !DosBusInfo(BUS_PCI, i, &pd); i++)
        if (pd.cls == 3) {
            K("PCI-Grafikkarte");
#ifdef FAPI32
            dev_pci(pd.loc);
#endif
            X(pd.vendor, 4);
            ch(':');
            X(pd.device, 4);
        }
}

static void p_drv(void)
{
    static struct fapi_fsinfo fi;
    static struct fapi_label lb;
    static struct fapi_diskinfo dk;
    static DWORD fr[2];
    short d, media, cd, flop;
    WORD i, k;
    for (d = 0; d < 26; d++) {
        if (DosQFSInfo(d | QFS_NOPROBE, &fi)) {
            if (DosQSubst(d, tmp))
                continue;
            row();                      /* SUBST: gehoert zu einem Pfad   */
            ch((char)('A' + d));
            S(":\tSUBST\t\t");
            O(tmp);
            continue;
        }
        row();
        ch((char)('A' + d));
        ch(':');
        T();
        flop = d < 2 && (fi.flags & FSI_REMOVABLE);
        cd = fi.bsize == 2048;
        S(fi.flags & FSI_REMOTE ? "Netzlaufwerk" : flop ? "Diskette" : cd ? "CD-ROM" :
          fi.flags & (FSI_REMDISK | FSI_REMOVABLE) ? "Wechselplatte" :
          !DosQSubst(d, tmp) ? "SUBST" : "Festplatte");
        T();
        /* Disketten nicht anfassen: das Laufwerk liefe jedes Mal an      */
        media = !(fi.flags & FSI_NOMEDIA) && !flop;
        if (media)
            O(fi.fsname);
        T();
        lb.serial = 0;
        if (media && !DosLabel(d, &lb, 0)) {
            lb.label[11] = 0;
            O(lb.label);
        }
        T();
        if (flop) {                     /* "3,5 Zoll, 1,44 MB" -> hinten  */
            const char *p = si.fdtype[d] < 6 ? fdt[si.fdtype[d]] : "";
            while (*p && (p[0] != ',' || p[1] != ' '))
                p++;
            if (*p)
                S(p + 2);
        } else if (media && fi.sectors && fi.sectors < 0x7FFFFFFFUL)
            KB(cd ? fi.sectors << 1 : fi.sectors >> 1);
        T();
        if (media && !cd && !FAPI_FAILED(DosFreeSpaceKB(d, fr)))
            KB(fr[1]);
        T();
        if (lb.serial) {
            X((WORD)(lb.serial >> 16), 4);
            ch('-');
            X((WORD)lb.serial, 4);
        }
        T();
        for (i = 0; !DosDrvInfo(i, &di); i++)
            if (di.kind == 1 && ((di.drives >> d) & 1))
                S(di.name);
#ifndef FAPI32                          /* dort steht er unter den Treibern */
        if (flop)
            S("Kernel");
#endif
        T();
        S(flop ? "nicht gepr\xFC" "ft" : !media ? "kein Datentr\xE4ger" :
          fi.flags & FSI_READONLY ? "nur lesen" :
          fi.flags & FSI_DIRTY ? "nicht sauber abgemeldet" : "in Ordnung");
    }
    sec("Physische Platten");
    for (i = 0; i < 16 && !DosDiskInfo(i, &dk); i++) {
        row();
        S("Platte ");
        N(i + 1);
#ifdef FAPI32
        T();
        disk_model(dk.driver);
        S("\t\t");
#else
        S("\tFestplatte\t\t");
#endif
        S(dk.driver);
        T();
        KB(dk.sectors >> (dk.bsize == 2048 ? 0 : 1));
        S("\t\t\t");
        S(dk.driver);
        T();
        if (dk.heads) {
            S("BIOS-Geometrie: K\xF6pfe ");
            N(dk.heads);
            S(", Sektoren ");
            N(dk.spt);
        }
    }
    k = i;
    if (!k) {
        row();
        S("keine");
    }
}

#ifdef CPU386
/* Speicherfehler, die der Chipsatz gefunden hat (ECC.SYS). Ohne Treiber
   nur eine Zeile, wenn der Chipsatz ECC ueberhaupt kann */
static void p_ecc(void)
{
    static struct fapi_devioctl io = { "ECC.SYS", ECC_QUERY };
    static struct fapi_ecc ec;
    short i;
    WORD d, min = 0;
    io.len = sizeof(ec);
    io.buf = (WORD)&ec;
    if (DosDevIOCtl(&io)) {
        for (i = 0; !DosBusInfo(BUS_PCI, i, &pd); i++) {
            d = pd.device & 0xFFFD;     /* 440BX/GX mit und ohne AGP      */
            if (pd.vendor == 0x8086 && (d == 0x7190 || d == 0x71A0)) {
                sec("Speicherfehler (ECC)");
                K("Fehlerkorrektur");
                S("nicht \xFC" "berwacht (ECC.SYS nicht geladen)");
                break;
            }
        }
        return;
    }
    sec("Speicherfehler (ECC)");
    K("Fehlerkorrektur");
    S(ec.mode == 1 ? "aus, Fehler werden nur erkannt" : "aktiv");
    K("Korrigierte Fehler");
    N(ec.corr);
    K("Nicht korrigierbare Fehler");
    N(ec.uncorr);
    if (!ec.corr && !ec.uncorr)
        return;
    K("Letzter Fehler vor");
    if (ec.age < 60)
        S("weniger als 1 Minute");
    else {
        while (ec.age >= 60 && min < 0xFFFF) {
            ec.age -= 60;
            min++;
        }
        if (min >= 60) {
            N(min / 60);
            S(" Std. ");
        }
        N(min % 60);
        S(" Minuten");
    }
    if (ec.addr != 0xFFFFFFFFUL) {
        S(", Adresse ");
        X((WORD)(ec.addr >> 16), 4);
        X((WORD)ec.addr, 4);
        ch('h');
    }
    for (i = 0; i < 8; i++)             /* welcher Riegel ist es?         */
        if (ec.bank[i]) {
            row();
            S("Speicherbank ");
            N(i);
            T();
            S("Fehler: ");
            N(ec.bank[i]);
        }
}
#endif

static void p_mem(void)
{
    DWORD av, a;
    static const struct { const char *n; WORD off; } part[] = {
#define F(f) (WORD)&((struct fapi_meminfo *)0)->f
        { "Treiber und Dateisysteme", F(drv_kb) }, { "Kernel-Tabellen", F(ktab_kb) },
        { "Taskverwaltung", F(task_kb) }, { "Sitzungen (Bildschirm)", F(ses_kb) },
        { "Seitentabellen", F(pgt_kb) }, { "DLLs", F(dll_kb) }, { "DOS-Boxen", F(box_kb) },
        { "Gemeinsame Segmente", F(shr_kb) } };
    short i;
    DosMemInfo(&mi);
    ci.kb = ci.max_kb = ci.min_kb = 0;
    DosCacheInfo(&ci);
    sec("Arbeitsspeicher");
    kkb("Insgesamt", mi.total_kb32);
    kkb("Frei", mi.free_kb32);
    /* der Cache waechst in den freien Speicher und gibt ihn bei Bedarf
       zurueck (MEM: "Verfuegbar") */
    av = mi.free_kb32;
    if (ci.max_kb > ci.min_kb && ci.kb > ci.min_kb)
        av += ci.kb - ci.min_kb;
    kkb("Verf\xFCgbar (frei und Cache)", av);
    if (av <= mi.total_kb32) {
        S(" (");
        N(pct(av, mi.total_kb32));
        S(" %)");
    }
#ifndef FAPI32
    kkb("Unter 640 KB frei", mi.conv_free_kb);
#endif
#ifdef CPU386
    p_ecc();
#endif
    sec("Belegt durch");
    kkb("Kernel", si.kernel_kb);
    for (i = 0; i < sizeof(part) / sizeof(part[0]); i++) {
        a = *(DWORD *)((char *)&mi + part[i].off);
        if (a)
            kkb(part[i].n, a);
    }
    kkb("Programme", mi.apps_kb);
    kkb("Daten der Programme", mi.alloc_kb);
    sec("Auslagerungsdatei");
    if (mi.swap_kb) {
        kkb("Gr\xF6\xDF" "e", mi.swap_kb);
        kkb("Belegt", mi.swapped_kb);
        S(" (");
        N(pct(mi.swapped_kb, mi.swap_kb));
        S(" %)");
    } else {
        K("Gr\xF6\xDF" "e");
        S("keine");
    }
    sec("Platten-Cache");
    if (!ci.kb) {
        K("Gr\xF6\xDF" "e");
        S("keiner");
        return;
    }
    kkb("Gr\xF6\xDF" "e", ci.kb);
    if (ci.max_kb > ci.min_kb) {
        S(" (");
        N(ci.min_kb);
        S(" bis ");
        N(ci.max_kb);
        S(" KB)");
    }
    K("Treffer beim Lesen");
    N(pct(ci.hits, ci.hits + ci.misses));
    S(" %");
    K("Verz\xF6gertes Schreiben");
    if (ci.delay_s) {
        N(ci.delay_s);
        S(" s");
    } else
        S("aus");
}

static void resname(BYTE ty, WORD a, WORD n)
{
    if (ty != 1) {
        S(ty == 2 ? "DMA " : "IRQ ");
        N(a);
        return;
    }
    X(a, a > 0xFFF ? 4 : 3);
    if (n > 1) {
        ch('-');
        X(a + n - 1, a > 0xFFF ? 4 : 3);
    }
    ch('h');
}
static void drives(DWORD m)
{
    short i;
    for (i = 0; i < 26; i++)
        if ((m >> i) & 1) {
            ch((char)('A' + i));
            S(": ");
        }
}
static struct fapi_netif ni;
#ifndef DRVL_DDI
/* 5.x: der Kernel merkt sich nur, welche IRQs belegt sind. Zuordnen laesst
   sich, was feste Leitungen hat (PS/2-Maus, IDE) und was TCPIP.SYS ueber
   die Netzkarte sagt                                                     */
static struct { BYTE ty; WORD a, n; WORD d; } rx[8];
static short rx_n;
static void rx_add(BYTE ty, WORD a, WORD n, WORD d)
{
    if (rx_n == 8 || (ty == 3 && !((si.irq_used >> a) & 1)))
        return;
    rx[rx_n].ty = ty;
    rx[rx_n].a = a;
    rx[rx_n].n = n;
    rx[rx_n++].d = d;
}
static void rx_load(void)
{
    WORD i;
    short net = 0, t;
    rx_n = 0;
    for (i = 0; !DosDrvInfo(i, &di); i++) {
        if (di.kind != 1)
            continue;
        if (s_eq(di.name, "IDE.SYS")) {
            rx_add(3, 14, 1, i);
            rx_add(3, 15, 1, i);
        } else if (s_eq(di.name, "MOUSE.SYS"))
            rx_add(3, 12, 1, i);
        else if ((t = dt_find(di.name)) >= 0 && s_eq(dt[t].art, "Netzwerk") &&
                 !s_eq(di.name, "TCPIP.SYS")) {
            ni.ifc = net++;             /* Karten in Ladereihenfolge      */
            if (DosNet(NET_IFINFO, &ni, sizeof(ni)))
                continue;
            if (ni.irq && ni.irq < 16)
                rx_add(3, ni.irq, 1, i);
            if (ni.io)
                rx_add(1, ni.io, s_eq(di.name, "3C509.SYS") ? 16 : 32, i);
        }
    }
}
#endif
static void p_dd(void)
{
    WORD i, k, n = 0;
    short r;
    BYTE ty;
#ifndef DRVL_DDI
    rx_load();
#endif
    for (i = 0; !DosDrvInfo(i, &di); i++) {
        if (!di.kind)
            continue;
        n++;
        row();
        S(di.name);
        T();
#ifdef DRVL_DDI
        r = drv_ddi(i);
        /* Box-Module (V*.SYS) kennen DRV_INFO nicht                       */
        S(di.kind == 2 ? "Dateisystem" : !r ? (di.name[0] == 'V' ? "DOS-Box" : "System") : dd.cls == DRVC_DISK ? "Laufwerke" :
          dd.cls == DRVC_NET ? "Netzwerk" : dd.cls == DRVC_DISPLAY ? "Grafik" :
          dd.cls == DRVC_AUDIO ? "Klang" : dd.cls == DRVC_INPUT ? "Eingabe" :
          dd.cls == DRVC_SERIAL || dd.cls == DRVC_PRINTER ? "Anschl\xFCsse" : "System");
        T();
        if (r)
            O(dd.desc);
#else
        r = dt_find(di.name);
        S(r >= 0 ? dt[r].art : di.kind == 2 ? "Dateisystem" : di.drives ? "Laufwerke" : "System");
        T();
        if (r >= 0)
            S(dt[r].desc);
#endif
        T();
        r = 0;
        for (ty = 3; ty; ty--)          /* IRQ, DMA, Ports                */
            for (k = 0; !DosBusInfo(BUS_RES, k, &rs); k++)
                if (rs.type == ty && s_eq(rs.owner, di.name)) {
                    if (r++)
                        S(", ");
                    resname(rs.type, rs.start, rs.len);
                }
#ifndef DRVL_DDI
        for (k = 0; k < rx_n; k++)
            if (rx[k].d == i) {
                if (r++)
                    S(", ");
                resname(rx[k].ty, rx[k].a, rx[k].n);
            }
#endif
        T();
        drives(di.drives);
    }
    if (n)
        sortrows(0);
    else {
        row();
        S("keine");
    }
}

static short svc_ok;
static void p_svc(BOOL neu)
{
    short i;
    if (neu) {                          /* CONFIG.SYS nur beim Aufschlagen */
        svc_ok = cfg_load();
        if (svc_ok)
            sv_load();
        cfg_free();
    }
    for (i = 0; svc_ok && i < sv_n; i++) {
        row();
        if (sv[i].def >= 0)
            S(sv_def[sv[i].def].name);
        else
            O(sv[i].prog);
        T();
        S(sv_pid(i) ? "gestartet" : "beendet");
        T();
        S(sv[i].an ? "automatisch" : "manuell");
        T();
        O(sv[i].cmd);
        T();
        S(sv[i].def >= 0 ? sv_def[sv[i].def].info : "Eintrag RUN= in der CONFIG.SYS.");
    }
    if (!nrow) {
        row();
        S("keine");
    }
}

/* was jeder AT hat und der Kernel selbst bedient */
static const struct { BYTE ty; WORD a, n; const char *s; } at[] = {
    { 3, 0, 1, "Systemzeitgeber" }, { 3, 1, 1, "Tastatur" }, { 3, 2, 1, "Zweiter Interruptcontroller" },
    { 3, 8, 1, "Echtzeituhr\0\0\0\0" }, { 2, 4, 1, "Erster DMA-Controller" },
    { 1, 0x00, 0x10, "DMA-Controller" }, { 1, 0x20, 2, "Interruptcontroller\0" },
    { 1, 0x40, 4, "Systemzeitgeber" }, { 1, 0x60, 1, "Tastatur" },
    { 1, 0x61, 1, "Systemlautsprecher" }, { 1, 0x64, 1, "Tastatur" },
    { 1, 0x70, 2, "Echtzeituhr (CMOS)\0\0\0\0" }, { 1, 0x80, 0x10, "DMA-Controller" },
    { 1, 0xA0, 2, "Interruptcontroller\0" }, { 1, 0xC0, 0x20, "DMA-Controller" },
    { 1, 0x3C0, 0x20, "Grafikkarte" } };
static BYTE r_ty;
static short r_n;
static WORD r_lo, r_hi;                 /* gesuchter Bereich              */
static void rline(BYTE ty, WORD a, WORD n, const char *s, short nr, const char *drv)
{
    if (ty != r_ty || a < r_lo || a > r_hi)
        return;
    r_n++;
    row();
    resname(ty, a, n);
    T();
    S(s);
    if (nr)
        N(nr);
    T();
    S(drv);
}
/* alle Eintraege der Art r_ty mit Anfang r_lo..r_hi */
static void rscan(void)
{
    WORD i, k;
    for (i = 0; i < sizeof(at) / sizeof(at[0]); i++)
#ifdef FAPI32
        if (!s_eq(at[i].s, "Tastatur")) /* steht unter den Geraeten       */
#endif
        if (at[i].a != 0x3C0 || si.vga)
            rline(at[i].ty, at[i].a, at[i].n, at[i].s, 0, "Kernel");
    if (si.fpu) {
        rline(3, 13, 1, "Koprozessor", 0, "Kernel");
        rline(1, 0xF0, 0x10, "Koprozessor", 0, "Kernel");
    }
#ifdef FAPI32
    (void)k;
    dev_scan();
#else
    if (si.fdtype[0] || si.fdtype[1]) {
        rline(3, 6, 1, "Diskettencontroller", 0, "Kernel");
        rline(2, 2, 1, "Diskettencontroller", 0, "Kernel");
        rline(1, 0x3F0, 6, "Diskettencontroller", 0, "Kernel");
        rline(1, 0x3F7, 1, "Diskettencontroller", 0, "Kernel");
    }
    for (i = 0; i < 4; i++)
        if ((si.com[i] & 0xFEFF) == 0x2E8 || (si.com[i] & 0xFEFF) == 0x2F8)
            rline(3, si.com[i] & 0x100 ? 4 : 3, 1, "Serieller Anschluss COM", i + 1, "Kernel");
    for (i = 0; i < 4; i++)
        rline(1, si.com[i] ? si.com[i] : 0xFFFF, 8, "Serieller Anschluss COM", i + 1, "Kernel");
    for (i = 0; i < 3; i++)
        rline(1, si.lpt[i] ? si.lpt[i] : 0xFFFF, 3, "Druckeranschluss LPT", i + 1, "Kernel");
    for (k = 0; !DosBusInfo(BUS_RES, k, &rs); k++) {
        if (rs.type != r_ty || rs.start < r_lo || rs.start > r_hi)
            continue;
        tmp[0] = 0;
#ifdef DRVL_DDI
        for (i = 0; !DosDrvInfo(i, &di); i++)
            if (di.kind && s_eq(di.name, rs.owner)) {
                if (drv_ddi(i)) {
                    scpy(tmp, dd.desc, 33);
                    GuiOemToAnsi(tmp, tmp);
                }
                break;
            }
#endif
        rline(rs.type, rs.start, rs.len, tmp, 0, rs.owner);
    }
#ifndef DRVL_DDI
    for (k = 0; k < rx_n; k++)
        if (!DosDrvInfo(rx[k].d, &di))
            rline(rx[k].ty, rx[k].a, rx[k].n, dt[dt_find(di.name)].desc, 0, di.name);
#endif
#endif                                  /* FAPI32                         */
}
static void p_res(void)
{
    short i, f;
#ifndef DRVL_DDI
    rx_load();
#endif
    sec("Interrupts (IRQ)");
    r_ty = 3;
    for (i = 0; i < 16; i++) {
        r_lo = r_hi = i;
        r_n = 0;
        rscan();
        if (!r_n) {
            row();
            resname(3, i, 1);
            T();
            S((si.irq_used >> i) & 1 ? "belegt" : "frei");
        }
    }
    sec("Direkter Speicherzugriff (DMA)");
    r_ty = 2;
    for (i = 0; i < 8; i++) {
        r_lo = r_hi = i;
        r_n = 0;
        rscan();
        if (!r_n) {
            row();
            resname(2, i, 1);
            S("\tfrei");
        }
    }
    sec("Ein-/Ausgabe (Ports)");
    r_ty = 1;                           /* erst ISA (3 Stellen), dann PCI */
    f = nrow;
    r_lo = 0;
    r_hi = 0xFFF;
    rscan();
    sortrows(f);
    f = nrow;
    r_lo = 0x1000;
    r_hi = 0xFFFE;
    rscan();
    if (nrow > f)
        sortrows(f);
#ifndef FAPI32                          /* 7.x: Seite "Geraete"          */
    for (i = 0; !DosBusInfo(BUS_PCI, i, &pd); i++) {
        if (!i)
            sec("PCI-Ger\xE4te (Bus:Ger\xE4t.Funktion)");
        row();
        num(tmp, pd.loc >> 8);
        S(tmp);
        ch(':');
        num(tmp, (pd.loc >> 3) & 31);
        S(tmp);
        ch('.');
        num(tmp, pd.loc & 7);
        S(tmp);
        T();
        S(pd.cls == 1 ? "Laufwerke" : pd.cls == 2 ? "Netzwerk" : pd.cls == 3 ? "Grafikkarte" :
          pd.cls == 4 ? "Klang" : pd.cls == 6 ? "Br\xFC" "cke" : pd.cls == 7 ? "Anschl\xFCsse" :
          pd.cls == 0x0C && pd.sub == 3 ? "USB" : "System");
        if (pd.irq && pd.irq < 16) {
            S(", IRQ ");
            N(pd.irq);
        }
        S("\tKennung ");
        X(pd.vendor, 4);
        ch(':');
        X(pd.device, 4);
    }
#endif
}

static void p_env(void)
{
    WORD i;
    char *p;
    for (i = 0; !FAPI_FAILED(DosEnvEntry(i, line, sizeof(line))); i++) {
        for (p = line; *p && *p != '='; p++)
            ;
        row();
        if (*p)
            *p++ = 0;
        O(line);
        T();
        O(p);
    }
    if (nrow)
        sortrows(0);
}

static short nul16(const BYTE *a)
{
    short i;
    for (i = 0; i < 16 && !a[i]; i++)
        ;
    return i == 16;
}
static void ip(const char *s, const BYTE *a)
{
    static char ts[48];
    if (nul16(a))
        return;
    K(s);
    S(net_ntop((unsigned char *)a, ts));
}
static void p_net(void)
{
    static struct fapi_fwctl fw;
    short n, k, on = 0;
    sec("Rechner");
    K("Rechnername");
    env("COMPUTERNAME", "ATDOS");
    K("Dom\xE4ne");
    env("USERDOMAIN", "keine Anmeldung");
    K("Benutzer");
    env("USERNAME", "nicht angemeldet");
    K("Anmeldeserver");
    env("LOGONSERVER", "-");
    for (n = 0; n < 8; n++) {
        ni.ifc = n;
        if (DosNet(NET_IFINFO, &ni, sizeof(ni)))
            break;
        on = 1;
        ni.name[11] = 0;
        row();
        rk[nrow - 1] = 1;
        S("Karte ");
        N(n);
        S(": ");
        S(ni.name);
        K("Verbindung");
        if (ni.link & 1) {
            N((ni.link >> 8) * 10);
            S(ni.link & 2 ? " Mbit/s, vollduplex\0" : " Mbit/s, halbduplex\0");
        } else
            S("getrennt");
        K("Physische Adresse (MAC)");
        for (k = 0; k < 6; k++) {
            if (k)
                ch('-');
            X(ni.mac[k], 2);
        }
        for (k = 0; k < (short)ni.naddr && k < NET_MAXADDR; k++) {
            ip("Adresse", ni.addr[k].a);
            ch('/');
            N(net_is4(ni.addr[k].a) ? ni.addr[k].plen - 96 : ni.addr[k].plen);
            S(ni.addr[k].kind == NA_STATIC ? " (fest)\0\0" : ni.addr[k].kind == NA_DHCP ? " (DHCP)" :
              ni.addr[k].kind == NA_LINK ? " (nur lokal)" : " (automatisch)");
        }
        if (!ni.naddr) {
            K("Adresse");
            S("noch keine");
        }
        ip("Gateway", ni.gw4);
        ip("Gateway (IPv6)", ni.gw6);
        ip("DNS-Server", ni.dns[0]);
        ip("DNS-Server", ni.dns[1]);
        ip("DHCP-Server", ni.dhcp);
        ni.domain[31] = 0;
        if (ni.domain[0]) {
            K("DNS-Dom\xE4ne");
            O(ni.domain);
        }
        K("IRQ, Port, MTU");
        if (ni.irq) {
            num(tmp, ni.irq);
            S(tmp);
        } else                          /* Abfragebetrieb                 */
            ch('-');
        S(", ");
        X(ni.io, 4);
        S("h, ");
        num(tmp, ni.mtu);
        S(tmp);
        K("Pakete empfangen, gesendet");
        N(ni.rx_ok);
        S(", ");
        N(ni.tx_ok);
        K("Fehler, verworfen");
        N(ni.rx_err + ni.tx_err);
        S(", ");
        N(ni.rx_drop);
    }
    if (!on) {
        sec("Netzwerkkarte");
        K("Zustand");
#ifdef FAPI32
        S("keine");
#else
        S("keine, oder TCPIP.SYS ist nicht geladen");
#endif
        return;
    }
    fw.op = FW_GET;
    fw.idx = 0xFFFF;
    if (!FAPI_FAILED(DosNet(NET_FWCTL, &fw, sizeof(fw)))) {
        sec("Firewall");
        K("Zustand");
        S(fw.on ? "ein" : "aus");
        K("Regeln");
        N(fw.nrules);
        K("Abgewiesene Pakete");
        N(fw.drop);
    }
}

static void build(short p, BOOL neu)
{
    pn = nrow = 0;
    switch (p) {
    case P_VER: p_ver(); break;
    case P_SYS: p_sys(); break;
#ifdef FAPI32
    case P_DEV: p_dev(); break;
#endif
    case P_DISP: p_disp(); break;
    case P_DRV: p_drv(); break;
    case P_MEM: p_mem(); break;
    case P_DD: p_dd(); break;
    case P_SVC: p_svc(neu); break;
    case P_RES: p_res(); break;
    case P_ENV: p_env(); break;
    case P_NET: p_net(); break;
    }
    pool[pn] = 0;
}
/* naechste Spalte ab p -> o (gekuerzt auf n), Stelle hinter dem Tabulator */
static const char *cell(const char *p, char *o, short n)
{
    while (*p && *p != '\t') {
        if (n > 1) {
            *o++ = *p;
            n--;
        }
        p++;
    }
    *o = 0;
    return *p ? p + 1 : p;
}
static WORD hash(const char *p)
{
    WORD h = 1;
    while (*p)
        h = (h << 5) + h + (BYTE)*p++;
    return h;
}

/* ---- Bericht ------------------------------------------------------------- */
static WORD rf;
static short rbad;
static void out(const char *s)          /* ANSI -> Codepage               */
{
    static char o[640];
    WORD n;
    scpy(o, s, sizeof(o));
    GuiAnsiToOem(o, o);
    n = slen(o);
    if (n && DosWrite(rf, o, n) != n)
        rbad = 1;
}
static void out_row(const char *p, const BYTE *w)       /* Spalten auffuellen */
{
    static char c[400];
    short i, k, n = 2;
    big[0] = big[1] = ' ';
    for (i = 0; *p && i < NCOL; i++) {
        p = cell(p, c, sizeof(c));
        for (k = 0; c[k] && n < (short)sizeof(big) - 4; k++)
            big[n++] = c[k];
        k = k > w[i] ? 2 : w[i] - k + 2;        /* laenger als 40         */
        for (; *p && k > 0 && n < (short)sizeof(big) - 4; k--)
            big[n++] = ' ';
    }
    while (n && big[n - 1] == ' ')
        n--;
    big[n++] = '\r';
    big[n++] = '\n';
    big[n] = 0;
    out(big);
}
static void widths(const char *p, BYTE *w)
{
    short i, k;
    for (i = 0; *p && i < NCOL; i++) {
        for (k = 0; *p && *p != '\t'; p++)
            k++;
        if (*p)
            p++;
        if (k > 40)
            k = 40;
        if (k > w[i])
            w[i] = (BYTE)k;
    }
}
static short report(const char *file)
{
    static BYTE w[NCOL];
    short p, i;
    rf = DosCreate(file);
    if (FAPI_FAILED(rf))
        return 0;
    rbad = 0;
    out(TITLE);
    out("\r\n");
    for (p = 0; p < NPG && !rbad; p++) {
        build(p, 1);
        out("\r\n[");
        out(pname[p]);
        out("]\r\n");
        for (i = 0; i < NCOL; i++)
            w[i] = 0;
        widths(phead[p], w);
        for (i = 0; i < nrow; i++)
            if (!rk[i])
                widths(pool + ro[i], w);
        if (phead[p][0])
            out_row(phead[p], w);
        for (i = 0; i < nrow; i++) {
            if (!rk[i]) {
                out_row(pool + ro[i], w);
                continue;
            }
            out(i ? "\r\n " : " ");
            out(pool + ro[i]);
            out("\r\n");
        }
    }
    if (FAPI_FAILED(DosClose(rf)))
        rbad = 1;
    return !rbad;
}

/* ---- Fenster ------------------------------------------------------------- */
#define ID_LIST  10
#define ID_PROPS 11
#define ID_SCAN  12
#define ID_REP   13
#define ID_CLOSE 14
#define ROWH 16
#define HEADH 18
#define TABY 6
#define TABH 20
#define PAGEY (TABY + 2 * TABH)
#define BOTH 38                         /* Knopfzeile                     */
#define C_WHITE RGB(255, 255, 255)
static DWORD c_face = RGB(192, 192, 192);        /* COLOR_BTNFACE        */
#define C_LGRAY c_face
#define C_GRAY  RGB(128, 128, 128)
#define C_BLACK RGB(0, 0, 0)
static HWND hmain, hlist, hbtn[4];
static HFONT hf, hfb;
static short front;                     /* Reiterreihe, die vorn liegt    */

static void fill(HDC dc, short l, short t, short r, short b, DWORD c)
{
    RECT q;
    HBRUSH br;
    if (r <= l || b <= t)
        return;
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    br = GuiCreateSolidBrush(c);
    GuiFillRect(dc, &q, br);
    GuiDeleteObject(br);
}
static void text(HDC dc, short l, short t, short r, short b, const char *s, WORD fl)
{
    RECT q;
    if (r <= l)
        return;
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    GuiDrawTextB(dc, s, -1, &q, fl | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
}
static short headh(void) { return phead[pg][0] ? HEADH : 0; }
static short vis(void)                  /* ganze Zeilen im Fenster        */
{
    RECT r;
    short n;
    GuiGetClientRect(hlist, &r);
    n = (r.bottom - headh()) / ROWH;
    return n < 1 ? 1 : n;
}
static void inv(short i)
{
    RECT r;
    GuiGetClientRect(hlist, &r);
    r.top = headh() + (i - top) * ROWH;
    r.bottom = r.top + ROWH;
    if (i >= top)
        GuiInvalidateRect(hlist, &r, 0);
}
static void bar(void)
{
    short m = nrow - vis();
    GuiSetScrollRange(hlist, SB_VERT, 0, m < 0 ? 0 : m, 0);
    GuiSetScrollPos(hlist, SB_VERT, top, 1);
}
static void scroll_to(short t)
{
    short m = nrow - vis();
    if (t > m)
        t = m;
    if (t < 0)
        t = 0;
    if (t == top)
        return;
    top = t;
    GuiSetScrollPos(hlist, SB_VERT, top, 1);
    GuiInvalidateRect(hlist, 0, 0);
}
static void sel(short i)
{
    short v = vis();
    if (i >= nrow)
        i = nrow - 1;
    if (i < 0)
        i = 0;
    if (i != cur) {
        inv(cur);
        cur = i;
        inv(cur);
    }
    if (cur < top)
        scroll_to(cur);
    else if (cur >= top + v)
        scroll_to(cur - v + 1);
}
static void sums(void)
{
    short i;
    for (i = 0; i < nrow; i++)
        rh[i] = hash(pool + ro[i]);
}
static void go(short p)                 /* Seite aufschlagen              */
{
    RECT r;
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    pg = p;
    front = p / TROW;
    top = 0;
    build(pg, 1);
    cur = nrow > 1 && rk[0];            /* nicht auf der Ueberschrift     */
    sums();
    bar();
    GuiGetClientRect(hmain, &r);
    r.bottom = PAGEY + 2;
    GuiInvalidateRect(hmain, &r, 0);
    GuiInvalidateRect(hlist, 0, 0);
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
}
static void refresh(BOOL neu)           /* nur geaenderte Zeilen neu      */
{
    short on = nrow, i;
    build(pg, neu);
    for (i = 0; i < nrow; i++)
        if (i >= on || rh[i] != hash(pool + ro[i]))
            inv(i);
    sums();
    if (nrow != on) {
        if (cur >= nrow)
            cur = nrow ? nrow - 1 : 0;
        if (top > cur)
            top = cur;
        bar();
        GuiInvalidateRect(hlist, 0, 0);
    }
}

static void props(void)
{
    static char c[300];
    const char *p, *h = phead[pg];
    short n = 0;
    if (cur >= nrow || rk[cur])
        return;
    big[0] = 0;
    for (p = pool + ro[cur]; *p; n++) {
        h = cell(h, tmp, 40);
        p = cell(p, c, sizeof(c));
        if (!c[0] || slen(big) + slen(c) > (short)sizeof(big) - 60)
            continue;
        if (phead[pg][0]) {
            cat(big, tmp);
            cat(big, ": ");
        }
        cat(big, c);
        cat(big, !n && !phead[pg][0] ? ":\n" : "\n");
    }
    GuiMessageBox(hmain, big, pname[pg], MB_OK | MB_ICONINFORMATION);
}
static void save_report(void)
{
    static char f[130], o[130];
    short ok;
    scpy(f, "SYSINFO.TXT", sizeof(f));
    if (!GuiFileDialog(hmain, 1, "Bericht speichern", "Textdateien (*.TXT)|*.TXT|Alle Dateien (*.*)|*.*",
                       f, sizeof(f)) || !f[0])
        return;
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    GuiAnsiToOem(f, o);                 /* der Dialog liefert ANSI       */
    ok = report(o);
    build(pg, 1);
    sums();
    GuiInvalidateRect(hlist, 0, 0);
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
    if (!ok) {
        GuiMessageBox(hmain, "Der Bericht l\xE4\xDFt sich nicht speichern.", TITLE,
                      MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    if (GuiMessageBox(hmain, "Der Bericht ist gespeichert. Jetzt ansehen?", TITLE,
                      MB_YESNO | MB_ICONQUESTION) == IDYES) {
        scpy(line, "NOTEPAD.EXE ", sizeof(line));
        scat(line, f);
        GuiAnsiToOem(line, line);
        GuiWinExec(line, SW_SHOWNORMAL);
    }
}
static void command(WORD id)
{
    switch (id) {
    case ID_PROPS: props(); break;
    case ID_SCAN: refresh(1); break;
    case ID_REP: save_report(); break;
    case ID_CLOSE: case IDCANCEL: GuiPostMessage(hmain, WM_CLOSE, 0, 0); return;
    default: return;
    }
    GuiSetFocus(hlist);
}

/* Spalte i: linker Rand; die letzte sichtbare reicht bis zum Rand */
static void draw_cells(HDC dc, const char *p, short y, short h, short w, BOOL head)
{
    static char c[300];
    short i, x = 0, r;
    for (i = 0; i < NCOL && pwid[pg][i]; i++) {
        p = cell(p, c, sizeof(c));
        r = i == NCOL - 1 || !pwid[pg][i + 1] ? w : x + pwid[pg][i];
        if (head) {
            fill(dc, x, y, r, y + 1, C_WHITE);
            fill(dc, x, y, x + 1, y + h - 1, C_WHITE);
            fill(dc, r - 1, y, r, y + h, C_GRAY);
        }
        if (c[0])
            text(dc, x + 4, y, r - 3, y + h, c, DT_LEFT);
        x = r;
    }
}
static void draw_row(HDC dc, short i, short y, short w, BOOL foc)
{
    BOOL on = i == cur && foc;
    RECT r;
    fill(dc, 0, y, w, y + ROWH, on ? GuiGetSysColor(COLOR_HIGHLIGHT) : C_WHITE);
    GuiSetTextColor(dc, on ? GuiGetSysColor(COLOR_HIGHLIGHTTEXT) : C_BLACK);
    if (rk[i]) {
        GuiSelectObjectB(dc, hfb);
        text(dc, 4, y, w, y + ROWH, pool + ro[i], DT_LEFT);
        GuiSelectObjectB(dc, hf);
    } else
        draw_cells(dc, pool + ro[i], y, ROWH, w, 0);
    if (i == cur && !foc) {
        r.left = 0; r.top = y; r.right = w; r.bottom = y + ROWH;
        GuiSetTextColor(dc, C_BLACK);
        GuiDrawFocusRect(dc, &r);
    }
}
static long listproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static PAINTSTRUCT ps;
    RECT r;
    HDC dc;
    short i, y, t;
    switch (m) {
    case WM_GETDLGCODE:
        return 1;                       /* DLGC_WANTARROWS                */
    case WM_ERASEBKGND:
        return 1;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        inv(cur);
        return 0;
    case WM_SIZE:
        if (hlist) {
            t = nrow - vis();
            if (top > t)
                top = t < 0 ? 0 : t;
            bar();
            GuiInvalidateRect(h, 0, 0);
        }
        return 0;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiGetClientRect(h, &r);
        GuiSelectObject(dc, hf);
        GuiSetBkMode(dc, TRANSPARENT);
        t = headh();
        if (t && ps.rcPaint.top < t) {
            fill(dc, 0, 0, r.right, t, C_LGRAY);
            GuiSetTextColor(dc, C_BLACK);
            draw_cells(dc, phead[pg], 0, t - 1, r.right, 1);
            fill(dc, 0, t - 1, r.right, t, C_BLACK);
        }
        for (i = top, y = t; y < r.bottom && i < nrow; i++, y += ROWH)
            if (y + ROWH > ps.rcPaint.top && y < ps.rcPaint.bottom)
                draw_row(dc, i, y, r.right, GuiGetFocus() == h);
        if (y < ps.rcPaint.bottom)
            fill(dc, 0, y, r.right, r.bottom, C_WHITE);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_VSCROLL:
        i = vis();
        switch (wp) {
        case SB_LINEUP: scroll_to(top - 1); break;
        case SB_LINEDOWN: scroll_to(top + 1); break;
        case SB_PAGEUP: scroll_to(top - i + 1); break;
        case SB_PAGEDOWN: scroll_to(top + i - 1); break;
        case SB_THUMBPOSITION: case SB_THUMBTRACK: scroll_to((short)LOWORD(lp)); break;
        case SB_TOP: scroll_to(0); break;
        case SB_BOTTOM: scroll_to(nrow); break;
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        GuiSetFocus(h);
        y = (short)HIWORD(lp) - headh();
        i = top + y / ROWH;
        if (y < 0 || i >= nrow)
            return 0;
        sel(i);
        if (m == WM_LBUTTONDBLCLK)
            GuiPostMessage(hmain, WM_COMMAND, ID_PROPS, 0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
/* Tasten vor IsDialogMessage -> 1 = erledigt */
static BOOL key(WORD k)
{
    short v = vis();
    if (k == VK_F5) {
        command(ID_SCAN);
        return 1;
    }
    if (k == VK_TAB && GuiGetKeyState(VK_CONTROL) < 0) {
        go((pg + (GuiGetKeyState(VK_SHIFT) < 0 ? NPG - 1 : 1)) % NPG);
        return 1;
    }
    if (GuiGetFocus() != hlist)
        return 0;
    switch (k) {
    case VK_LEFT: go((pg + NPG - 1) % NPG); break;
    case VK_RIGHT: go((pg + 1) % NPG); break;
    case VK_UP: sel(cur - 1); break;
    case VK_DOWN: sel(cur + 1); break;
    case VK_PRIOR: sel(cur - v + 1); break;
    case VK_NEXT: sel(cur + v - 1); break;
    case VK_HOME: sel(0); break;
    case VK_END: sel(nrow - 1); break;
    case VK_RETURN: props(); break;
    default: return 0;
    }
    return 1;
}

/* Reiter: zwei Reihen, die der offenen Seite liegt vorn */
static void tab_rect(short i, short w, RECT *r)
{
    short tw = (w - 12) / TROW;
    r->left = 6 + i % TROW * tw;
    r->right = r->left + tw;
    r->top = TABY + (i / TROW == front ? TABH : 0);
    r->bottom = r->top + TABH;
}
static void draw_tab(HDC dc, short i, short w)
{
    RECT q;
    short on = i == pg, l, t, r, b;
    tab_rect(i, w, &q);
    l = q.left - (on ? 2 : 0);
    r = q.right + (on ? 2 : 0);
    t = q.top + (on ? 0 : 2);
    b = q.bottom + on;
    fill(dc, l, t, r, b, C_LGRAY);
    fill(dc, l, t + 2, l + 1, b, C_WHITE);
    fill(dc, l + 1, t + 1, l + 2, t + 2, C_WHITE);
    fill(dc, l + 2, t, r - 2, t + 1, C_WHITE);
    fill(dc, r - 2, t + 1, r - 1, t + 2, C_BLACK);
    fill(dc, r - 1, t + 2, r, q.bottom, C_BLACK);
    fill(dc, r - 2, t + 2, r - 1, q.bottom, C_GRAY);
    text(dc, q.left, q.top + 1, q.right, q.bottom, pname[i], DT_CENTER);
}
static void layout(short w, short h)
{
    static const short bw[4] = { 96, 88, 72, 76 };
    short i, x = w - 6;
    GuiMoveWindow(hlist, 14, PAGEY + 8, w - 28, h - PAGEY - BOTH - 16, 1);
    for (i = 3; i >= 0; i--) {
        x -= bw[i];
        GuiMoveWindow(hbtn[i], x, h - BOTH + 6, bw[i], 24, 1);
        x -= 6;
    }
}
static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static PAINTSTRUCT ps;
    RECT r, q;
    HDC dc;
    short i, x, y;
    if (m == WM_CREATE || m == WM_SYSCOLORCHANGE)
        c_face = GuiGetSysColor(COLOR_BTNFACE);
    switch (m) {
    case WM_TIMER:                      /* was sich von selbst aendert;   */
        if (!GuiIsIconic(h) && (pg == P_VER || pg == P_MEM || pg == P_SVC || pg == P_NET
#ifdef FAPI32
                              || pg == P_DEV            /* USB: an- und abstecken */
#endif
                              ))
            refresh(0);                 /* als Symbol sieht man nichts    */
        return 0;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiGetClientRect(h, &r);
        GuiSelectObject(dc, hf);
        GuiSetBkMode(dc, TRANSPARENT);
        GuiSetTextColor(dc, C_BLACK);
        if (ps.rcPaint.top < PAGEY)
            fill(dc, 0, 0, r.right, PAGEY, C_LGRAY);
        y = r.bottom - BOTH;
        fill(dc, 6, PAGEY, r.right - 6, PAGEY + 1, C_WHITE);
        fill(dc, 6, PAGEY, 7, y, C_WHITE);
        fill(dc, 6, y - 1, r.right - 6, y, C_BLACK);
        fill(dc, r.right - 7, PAGEY, r.right - 6, y, C_BLACK);
        fill(dc, 7, y - 2, r.right - 7, y - 1, C_GRAY);
        fill(dc, r.right - 8, PAGEY + 1, r.right - 7, y - 1, C_GRAY);
        fill(dc, 12, PAGEY + 6, r.right - 13, PAGEY + 7, C_GRAY);
        fill(dc, 12, PAGEY + 6, 13, y - 7, C_GRAY);
        fill(dc, 12, y - 7, r.right - 12, y - 6, C_WHITE);
        fill(dc, r.right - 13, PAGEY + 6, r.right - 12, y - 6, C_WHITE);
        if (ps.rcPaint.top < PAGEY + 2) {
            for (x = 0; x < 2; x++)     /* hintere Reihe zuerst           */
                for (i = 0; i < NPG; i++)
                    if (i != pg && (i / TROW == front) == x)
                        draw_tab(dc, i, r.right);
            draw_tab(dc, pg, r.right);
        }
        GuiEndPaint(h, &ps);
        return 0;
    case WM_SIZE:
        if (hlist && wp != 1) {
            layout((short)LOWORD(lp), (short)HIWORD(lp));
            GuiInvalidateRect(h, 0, 1);
        }
        return 0;
    case WM_SETFOCUS:
        if (hlist)
            GuiSetFocus(hlist);
        return 0;
    case WM_LBUTTONDOWN:
        GuiGetClientRect(h, &r);
        x = (short)LOWORD(lp);
        y = (short)HIWORD(lp);
        for (i = 0; i < NPG; i++) {
            tab_rect(i, r.right, &q);
            if (x >= q.left && x < q.right && y >= q.top && y < q.bottom) {
                if (i != pg)
                    go(i);
                GuiSetFocus(hlist);
                break;
            }
        }
        return 0;
    case WM_COMMAND:
        command(wp);
        return 0;
    case WM_CLOSE:
        GuiDestroyWindow(h);
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    static const char *const bt[4] = { "&Eigenschaften...", "&Aktualisieren", "&Bericht...",
                                       "&Schlie\xDF" "en" };
    static LOGFONT lf;
    static MSG mg;
    short i, w = WX(540, 604), sw;
    if (!GuiInit("SYSINFO")) {
        puts("SYSINFO l\x84uft nur in der Oberfl\x84" "che (GUI); in der Befehlszeile: MSD\r\n");
        DosExit(1);
    }
    sysdrv = 'C';
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", tmp, sizeof(tmp))) && tmp[1] == ':')
        sysdrv = (char)upc(tmp[0]);
    /* nur einmal: der Kernel sucht dafuer das ganze BIOS-ROM ab, auf dem
       386DX/40 0,2 s (vom Nutzer gemeldet) */
    DosSysInfo(&si);
    lf.lfHeight = -11;
    lf.lfWeight = FW_NORMAL;
    lf.lfPitchAndFamily = 0x22;
    scpy(lf.lfFaceName, "Helv", sizeof(lf.lfFaceName));
    hf = GuiCreateFontIndirect(&lf);
    lf.lfWeight = 700;
    hfb = GuiCreateFontIndirect(&lf);
    GuiRegisterClass("SysInfo", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("SiListe", listproc, CS_DBLCLKS, 0, 0, 0);
    sw = GuiGetSystemMetrics(SM_CXSCREEN);
    if (w > sw)
        w = sw;
    hmain = GuiCreateWindow(0, "SysInfo", TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            sw > 600 ? 40 : 0, 24, w, 400, 0, 0, 0);
    build(0, 1);
    sums();
    hlist = GuiCreateWindow(0, "SiListe", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP,
                            14, PAGEY + 8, 100, 100, hmain, ID_LIST, 0);
    for (i = 0; i < 4; i++)
        hbtn[i] = GuiCreateWindow(0, "BUTTON", bt[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                                  BS_PUSHBUTTON, 0, 0, 10, 10, hmain, ID_PROPS + i, 0);
    for (i = 0; i < 4; i++)
        GuiSendMessage(hbtn[i], WM_SETFONT, hf, 0);
    {
        RECT r;
        GuiGetClientRect(hmain, &r);
        layout(r.right, r.bottom);
    }
    bar();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hlist);
    GuiSetTimer(hmain, 1, 2000);
    GuiHelpKey(HLP_SYSINFO);
    while (GuiGetMessage(&mg, 0, 0, 0)) {
        if (mg.message == WM_KEYDOWN && key(mg.wParam))
            continue;
        if (GuiIsDialogMessage(hmain, &mg))
            continue;
        GuiTranslateMessage(&mg);
        GuiDispatchMessage(&mg);
    }
    GuiDeleteObject(hf);
    GuiDeleteObject(hfb);
    GuiTerm();
    DosExit(0);
}
