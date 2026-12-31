/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 - CONFIG.SYS beim Start: F5/F8, BASEDEV=, ISA-PnP (KTEXT4).
 *
 * Aus kernel.c herausgeloest (erstes Codesegment voll). Was hier steht,
 * laeuft nur einmal beim Start.
 *
 * F5 wie MS-DOS 6 (docs/NOTSTART.md): Notstart ohne CONFIG.SYS und
 * AUTOEXEC.CMD - nur die BASEDEV=-Zeilen (Treiber fuer das Startlaufwerk)
 * gelten, kein ISA-PnP, keine Auslagerungsdatei, CMD.EXE /P statt
 * PROTSHELL=, NOTSTART=1 in der Systemumgebung (CMD laesst dann die
 * AUTOEXEC.CMD aus, die Box liest DOSBOX.INI, ihre CONFIG.SYS und die
 * AUTOEXEC.BAT nicht).
 *
 * BASEDEV= wie OS/2: Treiber, die das System zum Starten braucht. Sie
 * kommen in einem ersten Durchgang vor allen anderen Zeilen dran, im
 * Notstart nur sie.
 */
#include "kern.h"
#include "mem.h"
#include "ifs.h"
#include "../include/fapi_abi.h"
#include "task.h"
#include "k2.h"                         /* KTEXT4, k2.h zuletzt           */
#define NLS_KTAB 3400                   /* tools/nls.py prueft den Platz  */
#pragma code_seg("ITEXT", "CODE")   /* ganze Datei nur beim Start (INIT-SEGMENT.md) */
static const char __based(__segname("IDATA")) kc_7[] = "\n\xFE F5: Notstart - ohne CONFIG.SYS und "
              "AUTOEXEC.CMD (nur BASEDEV=)\n";
static const char __based(__segname("IDATA")) kc_8[] = " - F8\n";
static const char __based(__segname("IDATA")) kc_9[] = "\n";
static const char __based(__segname("IDATA")) kc_11[] = "N\n";
static const char __based(__segname("IDATA")) kc_12[] = "J\n";
/* Texte des Startcodes liegen in IDATA (nach dem Start frei): in
   kleinen Stuecken ueber den Stapel ausgeben (Startstapel knapp) */
static const char __based(__segname("IDATA")) kc_1[] = "\xFE F5: Notstart, F8: Startdateien schrittweise";
static const char __based(__segname("IDATA")) kc_2[] = " [J,N]? ";
static const char __based(__segname("IDATA")) kc_3[] = "\xFE ISA-PnP: ";
static const char __based(__segname("IDATA")) kc_4[] = "\n";
static void kc_i(int s, const char __far *t)
{
    char b[33];
    unsigned i;
    while (*t) {
        for (i = 0; i < 32 && t[i]; i++)
            b[i] = t[i];
        b[i] = 0;
        vio_kputs(s, b);
        t += i;
    }
}


int __far kf_kbd_get(void);
int __far kf_env_set(const char *e);
extern unsigned char boot_f5;
extern int boot_session;
extern char protshell[FAPI_ARGLEN];
extern unsigned cfg_sel;

void k4_hlt(void);
#pragma aux k4_hlt = "sti" "hlt";

static char upc(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

/* Uebersetzte Kerneltexte (nls/en/kernel_*.po, docs/MEHRSPRACHIG.md): die
   Tabelle traegt tools/nls.py nach dem Linken ein, sie wird mit IDATA nach
   dem Start frei. Je Sprache {Kuerzel, Laenge}, darin {1 = DGROUP,
   2 = IDATA; Laenge; Stelle; Bytes}, Ende mit Kuerzel 0 */
const unsigned char __based(__segname("IDATA")) nls_ktab[NLS_KTAB] = "NLS-KTAB";
void __far cfg_lang(unsigned lang)
{
    unsigned p = (unsigned)nls_ktab, e, n, i, off;
    #define K8(o)  (*(unsigned char __far *)MK_FP(KIDATA, o))
    #define K16(o) (*(unsigned __far *)MK_FP(KIDATA, o))
    while (lang && K16(p)) {
        e = p + 4 + K16(p + 2);
        if (K16(p) == lang)
            for (p += 4; p < e; p += 4 + n) {
                char __far *d;
                n = K8(p + 1);
                off = K16(p + 2);
                d = MK_FP(K8(p) == 1 ? KDATA : KIDATA, off);
                for (i = 0; i < n; i++)
                    d[i] = K8(p + 4 + i);
            }
        p = e;
    }
}

/* Eine Sekunde Zeit fuer F5/F8 (wie "MS-DOS wird gestartet ..."); vor
   dem Kernel getippt hat start.asm schon gemerkt */
void __far cfg_wait(void)
{
    unsigned long t = get_ticks() + 100;
    int k;
    kc_i(boot_session, kc_1);
    while (!boot_f5 && !boot_f8 && get_ticks() < t)
        if ((k = kf_kbd_get()) == 0x4200)
            boot_f8 = 1;
        else if (k == 0x3F00)
            boot_f5 = 1;
        else
            k4_hlt();
    kc_i(boot_session, boot_f5 ? (const char __far *)kc_7 : boot_f8 ? (const char __far *)kc_8 : (const char __far *)kc_9);
    if (boot_f5)
        kf_env_set("NOTSTART=1");
}

/* F8 (wie MS-DOS 6): jede Zeile bestaetigen. J/Eingabe = ausfuehren,
   N = uebergehen, Esc = Rest ohne Fragen. boot_f8: 0 aus, 1 fragen,
   2 fragen vorbei (Esc), CMD bekommt /STEP */
static int cfg_ask(const char *l)
{
    int k;
    vio_kputs(boot_session, l);
    kc_i(boot_session, kc_2);
    do {
        while ((k = kf_kbd_get()) < 0)
            k4_hlt();
        k &= 0xFF;
    } while (k != 'j' && k != 'J' && k != 'y' && k != 'Y' && k != 'n' &&
             k != 'N' && k != '\r' && k != 27);
    if (k == 27)
        boot_f8 = 2;
    k = k == 'n' || k == 'N';
    kc_i(boot_session, k ? (const char __far *)kc_11 : (const char __far *)kc_12);
    return !k;
}

/* =/PCI:vvvv:dddd[,...] (start.asm no_pci): keins davon da? Dann bleibt
   die Zeile weg, ohne Meldung */
static int cfg_nopci(const char *l)
{
    unsigned v = 0, ven = 0;
    for (; *l && *l != '='; l++)
        ;
    if (!*l || l[1] != '/' || upc(l[2]) != 'P' || upc(l[3]) != 'C' || l[5] != ':')
        return 0;
    for (l += 6; ; l++)
        if (*l == ':') {
            ven = v;
            v = 0;
        } else if (*l == ',' || *l == ' ' || !*l) {
            if (pci_find(ven, v, 0) != 0xFFFF)
                return 0;
            if (*l != ',')
                return 1;
            v = 0;
        } else
            v = (v << 4) | (*l <= '9' ? *l - '0' : upc(*l) - 'A' + 10);
}

/* Zeile in diesem Durchgang uebergehen? Durchgang 0 = nur BASEDEV=,
   1 = alles andere (im Notstart gar nicht); F8 fragt hier */
int __far cfg_skip(const char *l, int pass)
{
    static const char bd[] = "BASEDEV";
    unsigned i;
    int b;
    for (i = 0; i < 7 && upc(l[i]) == bd[i]; i++)
        ;
    while (i == 7 && (l[i] == ' ' || l[i] == '\t'))
        i++;
    b = i >= 7 && l[i] == '=';
    if (b != !pass || (pass && boot_f5) || cfg_nopci(l))
        return 1;
    return boot_f8 == 1 && !cfg_ask(l);
}

/* F8 noch an: CMD fragt auch AUTOEXEC.CMD zeilenweise (nur CMD kennt
   /STEP - eine andere PROTSHELL= bekommt es nicht) */
void __far cfg_step(void)
{
    static const char st[] = " /STEP";
    unsigned i = 0, k;
    char *p = protshell;
    while (p[i] && p[i] != ' ')
        i++;
    if (i >= 4 && upc(p[i - 1]) == 'E' && p[i - 4] == '.')
        i -= 4;
    if (boot_f8 != 1 || i < 3 || upc(p[i - 3]) != 'C' ||
        upc(p[i - 2]) != 'M' || upc(p[i - 1]) != 'D' ||
        (i > 3 && p[i - 4] != '\\' && p[i - 4] != ':'))
        return;
    while (p[i])
        i++;
    if (i + 7 < FAPI_ARGLEN)
        for (k = 0; k < sizeof(st); k++)
            p[i + k] = st[k];
}

/* ISA-PnP vor den Treibern; PNP=OFF in CONFIG.SYS (vorab gesucht, die
   Zeile darf irgendwo stehen) schaltet es ab, ebenso der Notstart */
void __far cfg_pnp(int size)
{
    char m[80];                         /* Stapel: DGROUP ist knapp      */
    const char __far *c = MK_FP(cfg_sel, 0);
    unsigned p = 0, n, i;
    if (boot_f5)
        return;
    while (size > 0 && p + 7 <= (unsigned)size) {
        if ((p == 0 || c[p - 1] == '\n') && (c[p] | 32) == 'p' &&
            (c[p + 1] | 32) == 'n' && (c[p + 2] | 32) == 'p') {
            for (i = p + 3; i < (unsigned)size && c[i] == ' '; i++)
                ;
            if (i + 2 < (unsigned)size && c[i] == '=') {
                while (++i < (unsigned)size && c[i] == ' ')
                    ;
                if (i + 1 < (unsigned)size && (c[i] | 32) == 'o' && (c[i + 1] | 32) == 'f')
                    return;
            }
        }
        p++;
    }
    n = pnp_init();
    for (i = 0; i < n; i++) {
        pnp_line(i, m);
        kc_i(boot_session, kc_3);
        vio_kputs(boot_session, m);
        kc_i(boot_session, kc_4);
    }
}

/* IFS=-Wert mit dem alten Modulnamen EXT2.IFS (bis 17.12.2026; das Modul
   kann ext2, ext3 und lesend ext4 und heisst seitdem EXT.IFS, wie bei
   Linux ein Treiber fuer alle): Namen an Ort und Stelle kuerzen, damit
   bestehende CONFIG.SYS-Dateien weiter starten */
void __far cfg_ifsalias(char *v)
{
    static const char __based(__segname("IDATA")) nm[] = "EXT2.IFS";
    unsigned b = 0, e, k;
    for (e = 0; v[e] && v[e] != ' ' && v[e] != '\t'; e++)
        if (v[e] == '\\' || v[e] == ':')
            b = e + 1;
    if (e - b != 8)
        return;
    for (k = 0; k < 8 && upc(v[b + k]) == nm[k]; k++)
        ;
    if (k < 8)
        return;
    for (k = b + 3; v[k]; k++)
        v[k] = v[k + 1];
}

/* Aktive Zeile IFS=...HPFS.IFS (vorab gesucht wie PNP=)? -> 1 und der
   Wert (Pfad) in out. config_sys laedt das Modul dann vor den DEVICE=-
   Zeilen wie beim Start von HPFS: so bekommen HPFS-Partitionen ihre
   Buchstaben in der Reihenfolge der Platten, nicht erst hinter allen
   FAT-Laufwerken (vom Nutzer gemeldet, 17.12.2026: Setup-Diskette, HPFS
   auf SCSI-Einheit 0 fehlte, FAT auf Einheit 1 wurde C:). Im Notstart
   und mit F8 (Zeile einzeln bestaetigen) nicht. [MENU]-Abschnitte
   beachtet die Suche nicht. */
int __far cfg_hpfs_line(int size, char *out, unsigned max)
{
    static const char __based(__segname("IDATA")) nm[] = "HPFS.IFS";
    const char __far *c = MK_FP(cfg_sel, 0);
    unsigned p = 0, i, b, e, k;
    if (boot_f5 || boot_f8 == 1)
        return 0;
    while (size > 0 && p + 4 <= (unsigned)size) {
        if ((p == 0 || c[p - 1] == '\n') && (c[p] | 32) == 'i' &&
            (c[p + 1] | 32) == 'f' && (c[p + 2] | 32) == 's') {
            for (i = p + 3; i < (unsigned)size && (c[i] == ' ' || c[i] == '\t'); i++)
                ;
            if (i < (unsigned)size && c[i] == '=') {
                while (++i < (unsigned)size && (c[i] == ' ' || c[i] == '\t'))
                    ;
                for (b = e = i; e < (unsigned)size && c[e] > ' '; e++)
                    if (c[e] == '\\' || c[e] == ':')
                        b = e + 1;      /* Anfang des Dateinamens       */
                for (k = 0; k < 8 && b + k < e && upc(c[b + k]) == nm[k]; k++)
                    ;
                if (k == 8 && b + 8 == e && e - i < max) {
                    for (k = 0; i + k < e; k++)
                        out[k] = c[i + k];
                    out[k] = 0;
                    return 1;
                }
            }
        }
        p++;
    }
    return 0;
}

/* ---- PROCFS (procfs.c) anlegen ------------------------------------------ */
#define IDTX    static const char __based(__segname("IDATA"))
extern unsigned env_sel, prof_sel, prof_buf, kptext_size;
extern unsigned long k3_id;             /* start.asm, build.sh traegt ein */
extern signed char pfs_drive;
extern int sys_drive;
extern struct ifs_driver pfs_driver;
pg_t __far kf_mem_get(unsigned pages);
IDTX key[] = "PROCFS=";
IDTX pkey[] = "PROFILE=";
IDTX kc_13[] = "\xFE PROCFS.BIN fehlt oder passt nicht zur ATDOS.SYS\n";
IDTX kc_14[] = "\\DOS\\SYSTEM\\PROCFS.BIN";

/* Der Code von PROCFS steht nicht in ATDOS.SYS, sondern in PROCFS.BIN aus
   demselben Linklauf (build.sh: "ATPF", Kennung k3_id wie BOXCODE.BIN,
   Groesse, 6 Byte frei, Code): ohne PROCFS= kostet er weder Platz auf
   Diskette 1 noch Speicher. -> 0 = geladen, KPROCFS gilt */
static int pfs_load(void)
{
    struct { char sig[4]; unsigned long id; unsigned size; unsigned rsv[3]; } h;
    struct ifs_file fi;
    char nm[24];
    unsigned i, k, n;
    pg_t pg;
    for (i = 0; (nm[i] = kc_14[i]) != 0; i++)
        ;
    if (ifs_open(sys_drive, nm, &fi))
        return -1;
    n = kptext_size;
    if (ifs_read(&fi, 0, KDATA, (unsigned)&h, sizeof(h)) != sizeof(h) ||
        h.sig[0] != 'A' || h.sig[1] != 'T' || h.sig[2] != 'P' || h.sig[3] != 'F' ||
        h.id != k3_id || h.size != n || !(pg = kf_mem_get((n + 4095U) >> 12))) {
        ifs_close(&fi);
        return -1;
    }
    for (i = 0; i < n; i += k) {
        k = n - i > 16384 ? 16384 : n - i;
        scratch_map(PG_LIN(pg) + i, k - 1);
        if (ifs_read(&fi, 16UL + i, SCRATCH, 0, k) != (int)k) {
            mem_free(pg, (n + 4095U) >> 12);
            ifs_close(&fi);
            return -1;
        }
    }
    ifs_close(&fi);
    set_desc(KPROCFS_IDX, PG_LIN(pg), n - 1, 0x9A);
    return 0;
}

/* Beim Start (kmain): Laufwerk anlegen. SET PROCFS=X: oder OFF in der
   Systemumgebung (CONFIG.SYS). SET PROCFS=Y:\PFAD: ohne Buchstaben auf
   dem verdeckten Platz VOL_HID; dann -> Laufwerk Y und in path der
   kanonische Pfad ("\\PROC", gross, hoechstens max - 1 Zeichen) - das
   Einhaengen (JOIN) macht kmain. Sonst -1. */
int __far procfs_boot(char *path, unsigned max)
{
    const char __far *e = MK_FP(env_sel, 0);    /* Systemumgebung */
    unsigned i = 0, n;
    int d = -1, b, h = -1;              /* ab Werk aus                     */
    if (env_sel)                        /* SET PROFILE=ON: Stichproben     */
        for (i = 0; e[i]; ) {
            unsigned k;
            for (k = 0; pkey[k] && e[i + k] == pkey[k]; k++)
                ;
            if (!pkey[k] && e[i + k] && (prof_buf = kseg_alloc(PROF_SZ)) != 0) {
                unsigned char __far *q = MK_FP(prof_buf, 0);
                for (k = 0; k < PROF_SZ; k++)
                    q[k] = 0;
                prof_sel = prof_buf;
                break;
            }
            while (e[i++])
                ;
        }
    i = 0;
    if (env_sel)
        while (e[i]) {
            unsigned k;
            for (k = 0; key[k] && e[i + k] == key[k]; k++)
                ;
            if (!key[k]) {
                char c = e[i + k];
                if (c >= 'a' && c <= 'z')
                    c -= 32;
                if (c >= 'C' && c <= 'Z')
                    d = c - 'A';
                break;
            }
            while (e[i++])
                ;
        }
    if (d < 0 || (e[i + 7 + 1] && e[i + 7 + 1] != ':'))
        return -1;
    e += i + 7 + 2;                     /* hinter "X:"                     */
    if (e[-1] && *e == '\\') {           /* Pfad: Verzeichnis auf X:        */
        for (n = 0; e[n] && e[n] != ' ' && n + 1 < max; n++) {
            char c = e[n];
            if (c >= 'a' && c <= 'z')
                c -= 32;
            path[n] = c == '/' ? '\\' : c;
        }
        if (e[n] && e[n] != ' ')
            return -1;                  /* zu lang                         */
        while (n > 1 && path[n - 1] == '\\')
            n--;
        path[n] = 0;
        if (n < 2 || !vol[d].used)
            return -1;                  /* Stamm, kein Laufwerk            */
        h = d;
        d = VOL_HID;
    } else if (e[-1] && *e && *e != ' ')
        return -1;
    if (vol[d].used || vol[d].present)
        return -1;
    for (b = 2; b < nblk && blk[b].bsize; b++)
        ;
    if (b >= NBLK)
        return -1;
    if (pfs_load()) {
        klog_lvl = KL_ERR;
        kc_i(boot_session, kc_13);
        return -1;
    }
    if (!(kst_sel = kseg_alloc(sizeof(struct kst))))
        return -1;
    ((struct kst __far *)MK_FP(kst_sel, 0))->lcnt = 500;
    if (b == nblk)
        nblk++;
    blk[b].drv = DRV_UFS;
    blk[b].bsize = 512;
    blk[b].blocks = 0;
    blk[b].rem = blk[b].grp = 0;
    vol[d].blk = b;
    vol[d].start = 0;
    vol[d].drv = &pfs_driver;
    vol[d].mod = -1;
    vol[d].locked = 0;
    vol[d].present = 1;
    vol[d].used = 1;
    pfs_drive = (signed char)d;
    return h;
}
