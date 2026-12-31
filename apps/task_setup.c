/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SETUP.EXE - AT-DOS von den Setup-Disketten auf die Festplatte
 * einrichten (Ablauf wie das Setup von MS-DOS 6, eigener Entwurf):
 *
 *   SETUP [Quelle:] [/START]
 *   SETUP /HW       Hardware neu suchen, Treiberteile der CONFIG.SYS neu
 *
 * Diskette 1 ist startfaehig (System, Werkzeuge, Treiber - zugleich
 * Notfalldiskette), Diskette 2 und folgende halten den Rest (DOS-Box,
 * Packprogramme, Zeichensaetze, Demos, COMMAND.COM 4.0). Alle tragen im
 * Stamm SETUP.ID: "ATDOS n kb1 kb2 ..." (Nummer der Diskette, belegte KB
 * aller Disketten - build.sh; so viele Groessen, so viele Disketten).
 *
 * Ablauf: Ziellaufwerk suchen; fehlt eine Partition -> FDISK (startet
 * selbst neu, die AUTOEXEC.CMD der Diskette ruft SETUP /START wieder auf);
 * dann Dateisystem waehlen wie beim Setup von Windows NT (beibehalten,
 * mit FAT/FAT32/HPFS/ext2/ext3 formatieren, FAT in HPFS umwandeln; HPFS.IFS
 * und EXT.IFS liegen auf Diskette 1); dann CONFIG.SYS (Treiberteile nur mit
 * den gefundenen Treibern: PCI-Kennungen aus HW.LST, ISA probeweise, siehe
 * "Hardware-Erkennung") und AUTOEXEC.CMD
 * (ohne den SETUP-Aufruf) schreiben, SYS, Diskette 1 kopieren, die
 * weiteren anfordern und kopieren, Neustart. Ist AT-DOS schon da, bleiben
 * CONFIG.SYS und AUTOEXEC.CMD; die neuen Fassungen heissen .NEW.
 * ERRORLEVEL: 0 fertig (Neustart), 1 Fehler, 3 abgebrochen.
 * Setup-CD (6.6, wie NT/2000): im Stamm Diskette 1 (davon startet die
 * CD, boot/cdboot.asm), die weiteren Disketten in \DISK2 ... \DISKn mit
 * eigener SETUP.ID - Setup kopiert dann alles ohne Wechsel (on_cd).
 * Start von Diskette 1 (Wunsch des Nutzers, 25.12.2026: am Adaptec AHA-154x
 * und an den meisten 386/486 startet keine CD): Setup fragt, ob es von den
 * Disketten oder von der Setup-CD kopieren soll (ask_medium).
 * Zusatz-Programme (6.8, 27.12.2026, Wunsch des Nutzers: Auswahlmenue rund
 * um SETUP): liegt auf der CD \ZUSATZ\ADDONS.EXE, steht auf der Seite
 * "Setup ist bereit" der Punkt "Zusatz-Tools installieren ..." (6.9,
 * Wunsch des Nutzers, 28.12.2026: Liste nur auf Wunsch, ready_menu); er
 * ruft die Auswahl (/PICK), kopiert wird am Ende (/COPY). Ist auf
 * der Platte schon ein AT-DOS, kommt vorher ein Menue: einrichten, nur
 * Zusatz-Programme, neu starten (cd_menu).
 * SETUP /HW laeuft auf dem eingerichteten System (nach einem Kartentausch);
 * neue Treiber laedt es seit 30.12.2026 gleich selbst (load_new):
 * gleiche Erkennung, ersetzt nur, was in der CONFIG.SYS zwischen den
 * Marken steht (alte Fassung CONFIG.BAK).
 */
#include "fapi.h"
#include "util.h"
#include "cmddir.h"
#include "gptlib.h"
#include "../build/atver.h"
#define CTRY_TAB
#include "country.h"

#define A_BG    0x1F                    /* weiss auf blau               */
#define A_HI    0x1E                    /* gelb auf blau                */
#define A_BAR   0x70                    /* Statuszeile                  */
#define K_F3    0x3D00
#define K_F5    0x3F00
#define K_F6    0x4000
#define K_UP    0x4800
#define K_DOWN  0x5000

static char args[FAPI_ARGLEN], path[FAPI_PATHLEN], to[FAPI_PATHLEN], cs[FAPI_PATHLEN];
static char cs2[FAPI_PATHLEN];
static char ln[81], nb[12], idb[96];
static unsigned char buf[16896];
static struct fapi_fsinfo fi;
static struct fapi_finfo ff;
static struct fapi_drvinfo dv;
static unsigned rows = 25, src = 0xFFFF, dst, update, start_mode;
static unsigned neu, had;               /* neu gewaehlt, AT-DOS war da   */
#define NDISK 8
static unsigned long kbs[NDISK], kb_all, done_b, total_b;
static unsigned ndisk;                  /* Disketten laut SETUP.ID       */
static unsigned id_files;               /* Dateien laut SETUP.ID         */
static char id_ver[10];                 /* Version laut SETUP.ID ("6.8") */
static int quit_rc = 3;
static int want_hpfs;                   /* danach in HPFS umwandeln      */
static char lang[8];                    /* LANG=: "DE", "EN" oder ""      */
static int tgt_hpfs;                    /* Ziel ist schon HPFS           */
static void insert_disk(unsigned n);
static unsigned on_cd;                  /* Quelle ist die Setup-CD       */
static unsigned from_fd;                /* ... aber von Diskette gestartet */
static char sub[8];                     /* "DISKn\\" auf der CD, sonst "" */
static int drv_loaded(const char *name);

/* ---- Bildschirm ---- */
static void fill(int r, unsigned char a)
{
    unsigned i;
    for (i = 0; i < 80; i++)
        ln[i] = ' ';
    ln[80] = 0;
    VioWrtStrAtt(r, 0, ln, a);
}

static void at(int r, int c, const char *t)
{
    VioWrtStrAtt(r, c, t, A_BG);
}

static const char *bar_t = "";           /* steht gerade in der Leiste   */
static void bar(const char *t)          /* Tastenleiste unten           */
{
    bar_t = t;
    fill((int)rows - 1, A_BAR);
    VioWrtStrAtt((int)rows - 1, 1, t, A_BAR);
}

static void screen(const char *keys)
{
    int r;
    for (r = 0; r < (int)rows; r++)
        fill(r, A_BG);
    VioWrtStrAtt(1, 1, "AT-DOS 6 Setup", A_BG);
    for (r = 0; r < 78; r++)
        ln[r] = (char)0xCD;
    ln[78] = 0;
    VioWrtStrAtt(2, 1, ln, A_BG);
    bar(keys);
    VioSetCurPos(0xFF, 0);
}

static char *ns(unsigned long v)        /* ohne 32-Bit-Division         */
{
    static const unsigned long p10[10] = { 1000000000UL, 100000000UL, 10000000UL,
        1000000UL, 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    unsigned i, n = 0;
    char c;
    for (i = 0; i < 10; i++) {
        for (c = '0'; v >= p10[i]; v -= p10[i])
            c++;
        if (c != '0' || n || i == 9)
            nb[n++] = c;
    }
    nb[n] = 0;
    return nb;
}

static int pre(const char *s, const char *p)    /* beginnt s mit p? */
{
    while (*p)
        if (up(*s++) != up(*p++))
            return 0;
    return 1;
}

/* a/b in Hundertsteln-Stufen: Anteil von a an b, skaliert auf m (16 Bit) */
static unsigned part(unsigned long a, unsigned long b, unsigned m)
{
    if (a > b)
        a = b;
    while (b > 600) {
        a >>= 1;
        b >>= 1;
    }
    return b ? (unsigned)a * m / (unsigned)b : 0;
}

/* Taste: EINGABE -> 13, Esc -> 27, F3 -> K_F3, sonst Zeichen gross */
static unsigned key(void)
{
    unsigned k = KbdCharIn();
    if (KEY_EXT(k & 0xFF, k >> 8))
        return k & 0xFF00;
    return (unsigned char)up((char)k);
}

/* Auswahl der Zusatz-Programme (task_addons.c) nach Abbruch weg */
static int addons;                      /* 1 = ausgewaehlt, 2 = nur das
                                           vorhandene ReelMagic auffrischen */
static int part_done;                   /* 1 = Kopieren laeuft noch      */
static void leave(void)
{
    if (addons) {
        to[0] = (char)('A' + dst);
        to[1] = 0;
        scat(to, ":\\ADDONS.SEL", sizeof(to));
        DosDelete(to);
    }
    VioSetMode(0);
    if (part_done)
        puts("Setup wurde abgebrochen, AT-DOS ist noch nicht vollst\x84ndig eingerichtet.\r\n"
             "Rufen Sie SETUP erneut auf, um es nachzuholen.\r\n");
    DosExit(quit_rc);
}

/* F3: solange erst ein Teil der Dateien kopiert ist, fragt die Leiste nach
   (der Bildschirm darueber bleibt stehen). 1 = beenden */
static int ask_quit(void)
{
    const char *old = bar_t;
    unsigned k;
    if (!part_done)
        return 1;
    bar("Setup wirklich beenden? AT-DOS ist dann unvollst\x84ndig.  J=Ja  N=Nein");
    do
        k = key();
    while (k != 'J' && k != 'Y' && k != 'N' && k != 27);
    bar(old);
    return k == 'J' || k == 'Y';
}

/* Warten auf EINGABE; F3 beendet Setup */
static void wait_enter(void)
{
    unsigned k;
    while ((k = key()) != 13)
        if (k == K_F3 && ask_quit())
            leave();
}

/* Ende auf der CD: Sekunden herunterzaehlen, dann weiter wie mit EINGABE */
static void wait_restart(int r, int c, unsigned sec)
{
    unsigned i, k;
    for (; sec; sec--) {
        at(r, c, ns(sec));
        for (i = 0; i < 10; i++) {
            while (KbdPeek()) {
                if ((k = key()) == 13)
                    return;
                if (k == K_F3)
                    leave();
            }
            DosSleep(100);
        }
    }
}

static void msg(const char *t)          /* einzelne Meldung + EINGABE   */
{
    screen("EINGABE=Weiter  F3=Setup beenden");
    at(5, 4, t);
    wait_enter();
}

/* ---- Laufwerke ---- */
static void mk(char *p, unsigned d, const char *rest)
{
    p[0] = (char)('A' + d);
    p[1] = ':';
    p[2] = '\\';
    p[3] = 0;
    scat(p, rest, FAPI_PATHLEN);
}

static int exists(const char *p)
{
    unsigned h = DosOpen(p);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}

static unsigned long num(char **pp)
{
    char *p = skip(*pp);
    unsigned long v = 0;
    while (*p >= '0' && *p <= '9')
        v = (v << 3) + (v << 1) + (unsigned)(*p++ - '0');
    *pp = p;
    return v;
}

/* SETUP.ID der Diskette in src lesen -> Nummer der Diskette, 0 = keine.
   Eigener Pfadpuffer: copy_disk ruft es mitten in walk_tree(path) */
static unsigned disk_id(void)
{
    static char ip[24];
    unsigned h, n, i;
    char *p;
    id_files = 0;
    id_ver[0] = 0;
    mk(ip, src, "");
    scat(ip, sub, sizeof(ip));
    scat(ip, "SETUP.ID", sizeof(ip));
    h = DosOpen(ip);
    if (FAPI_FAILED(h))
        return 0;
    n = DosRead(h, idb, sizeof(idb) - 1);
    DosClose(h);
    if (FAPI_FAILED(n) || n < 7)
        return 0;
    idb[n] = 0;
    if (!pre(idb, "ATDOS "))
        return 0;
    p = idb + 6;
    n = (unsigned)num(&p);
    ndisk = 0;
    kb_all = 0;
    while (ndisk < NDISK) {
        kbs[ndisk] = num(&p);
        if (!kbs[ndisk])
            break;
        kb_all += kbs[ndisk++];
    }
    while (*p && *p != 'V')             /* zweite Zeile (6.8): "V6.8 63" */
        p++;
    if (*p) {
        for (i = 0, p++; *p > ' ' && i < sizeof(id_ver) - 1; i++)
            id_ver[i] = *p++;
        id_ver[i] = 0;
        id_files = (unsigned)num(&p);
    }
    return n;
}

static int is_target(unsigned d)
{
    if (d == src || DosQFSInfo(d, &fi) || (fi.flags & FSI_REMOVABLE) || fi.bsize != 512)
        return 0;
    /* startfaehig: FAT, FAT32, HPFS, ext2/ext3 (EXT.IFS schreibend) oder
       leer (Auswahl formatiert) - nicht exFAT (Patente, Entscheidung des
       Nutzers 17.12.2026), NTFS */
    if (same(fi.fsname, "RAW"))
        return 1;
    if (same(fi.fsname, "EXT"))
        return !(fi.flags & FSI_READONLY);
    return same(fi.fsname, "FAT") || same(fi.fsname, "FAT32") || same(fi.fsname, "HPFS");
}

/* Programm von der Diskette (\DOS\COMMAND\name) mit Argumenten im Textbetrieb */
static unsigned run(const char *name, const char *a)
{
    static char cmd[FAPI_ARGLEN];
    mk(cmd, src, CMD_DIR);
    scat(cmd, name, sizeof(cmd));
    scat(cmd, " ", sizeof(cmd));
    scat(cmd, a, sizeof(cmd));
    VioSetMode(0);
    if (DosExecPgm(cmd, EXEC_SYNC) || DosQChildRC()) {
        /* Meldung des Programms lesen lassen (vom Nutzer gemeldet: FORMAT
           scheiterte, Setup schaltete sofort zurueck und fragte erneut) */
        puts("\r\nWeiter mit der EINGABETASTE ...");
        while ((KbdCharIn() & 0xFF) != 13)
            ;
        VioSetMode(1);
        return 1;
    }
    VioSetMode(1);
    return 0;
}

static int has_addons(void)             /* nur die Setup-CD hat sie     */
{
    mk(path, src, "ZUSATZ\\ADDONS.EXE");
    return on_cd && exists(path);
}

/* \ZUSATZ\ADDONS.EXE der CD mit Argumenten; -> ERRORLEVEL, 0xFFFF = fehlt */
static unsigned run_addons(const char *a)
{
    static char cmd[FAPI_ARGLEN];
    static char d[8] = " /CD=";
    unsigned rc = 0xFFFF;
    mk(cmd, src, "ZUSATZ\\ADDONS.EXE");
    if (!on_cd || !exists(cmd))
        return rc;
    d[5] = (char)('A' + src);
    scat(cmd, d, sizeof(cmd));
    scat(cmd, a, sizeof(cmd));
    VioSetMode(0);
    if (!DosExecPgm(cmd, EXEC_SYNC))
        rc = DosQChildRC();
    VioSetMode(1);
    return rc;
}

/* fuer das Ziellaufwerk: " X: /PICK /NEED=kb" oder " X: /COPY" */
static unsigned addons_for(const char *what, unsigned long kb)
{
    static char a[40];
    a[0] = ' ';
    a[1] = (char)('A' + dst);
    a[2] = ':';
    a[3] = 0;
    scat(a, what, sizeof(a));
    if (kb)
        scat(a, ns(kb), sizeof(a));
    return run_addons(a);
}

/* Setup-CD und schon ein AT-DOS auf der Platte: was soll geschehen? Ohne
   vorhandenes AT-DOS gibt es nichts zu waehlen, Setup laeuft weiter */
static void cd_menu(void)
{
    static const char *const m_txt[3] = {
        "AT-DOS einrichten oder aktualisieren",
        "Nur Zusatz-Tools installieren ...",
        "Computer neu starten"
    };
    unsigned d, i, k, sel = 0;
    if (!has_addons())
        return;
    for (d = 2; d < 26; d++) {
        mk(path, d, "ATDOS.SYS");
        if (is_target(d) && exists(path))
            break;
    }
    if (d == 26)
        return;
    for (;;) {
        screen("EINGABE=Weiter  F3=Setup beenden");
        at(5, 4, "AT-DOS ist auf diesem Computer schon eingerichtet. Was m\x94" "chten Sie tun?");
        at(7, 4, "Mit den Pfeiltasten markieren, mit der EINGABETASTE best\x84tigen.");
        do {
            for (i = 0; i < 3; i++)
                VioWrtStrAtt(9 + i, 6, m_txt[i], i == sel ? A_BAR : A_BG);
            k = key();
            if (k == K_F3)
                leave();
            if (k == K_UP && sel)
                sel--;
            if (k == K_DOWN && sel < 2)
                sel++;
        } while (k != 13);
        if (!sel)
            return;
        if (sel == 2) {
            VioSetMode(0);
            DosShutdown(1);
        }
        sel = run_addons("") ? 1 : 2;   /* danach meist Neustart        */
    }
}

/* "Setup ist bereit": von der Setup-CD aus zwei Punkte, vorgewaehlt ist
   das Einrichten - die Zusatz-Tools sieht nur, wer sie aufruft.
   1 = einrichten, 0 = Auswahl war offen, Seite neu zeichnen */
static int ready_menu(void)
{
    unsigned k, sel = 0;
    if (!has_addons()) {
        wait_enter();
        return 1;
    }
    for (;;) {
        VioWrtStrAtt(19, 6, "AT-DOS einrichten", sel ? A_BG : A_BAR);
        VioWrtStrAtt(20, 6, "Zusatz-Tools installieren ...", sel ? A_BAR : A_BG);
        k = key();
        if (k == K_F3)
            leave();
        if (k == K_UP)
            sel = 0;
        if (k == K_DOWN)
            sel = 1;
        if (k == 13)
            break;
    }
    if (!sel)
        return 1;
    k = addons_for(" /PICK /NEED=", had ? 1024 : kb_all + 64);
    if (k == 3)                         /* F3 dort                      */
        leave();
    addons = k == 0;
    return 0;
}

/* MBR ohne Startcode (21.12.2026, Entscheidung des Nutzers: mit
   Rueckfrage): liegt das Ziel als primaere Partition auf der ersten
   Platte und sind die ersten 440 Byte des MBR leer (Tabelle von einem
   anderen Werkzeug als FDISK), startet die Platte nach dem Setup nicht.
   Setup fragt und laesst FDISK /MBR den Startcode schreiben - die
   Partitionstabelle bleibt. Ist keine Partition aktiv, setzt Setup das
   Ziel aktiv (ohne Frage; eine aktive bleibt, wie sie ist). Vor dem Kopieren: noch nichts offen. */
static unsigned long act_start;
static void act_fn(unsigned i, unsigned char *e)
{
    i = i;
    if (*(unsigned long *)(e + GE_START) == act_start && !*(unsigned long *)(e + GE_START + 4))
        e[GE_ATTR] |= GA_BOOT;
}

/* dasselbe fuer eine GPT-Platte (6.7): Startmerkmal "Legacy BIOS
   Bootable" setzen, wenn keine Partition es hat -> MBR steht in buf + 512 */
static int gpt_active(void)
{
    static struct gpt g;
    static struct fapi_diskinfo di;
    unsigned h, i, act = 0;
    if (DosDiskInfo(0, &di))
        return -1;
    h = DosOpenDisk(0, DRV_OPEN_LOCK | DRV_OPEN_LBA);
    if (FAPI_FAILED(h))                 /* andere Laufwerke dort offen   */
        h = DosOpenDisk(0, DRV_OPEN_TABLE | DRV_OPEN_LBA);
    if (FAPI_FAILED(h))
        return -1;
    act_start = fi.hidden;
    if (DosRead(h, buf + 512, 512) == 512) {
        for (i = 0; i < 512; i++)
            buf[i] = buf[512 + i];
        if (gpt_open(&g, h, buf, di.sectors) == GPT_OK) {
            for (i = 0; i < g.n; i++)
                if (gpt_get(&g, i) && g.boot)
                    act = 1;
            if (!act)
                gpt_put(&g, act_fn);
        }
    }
    DosClose(h);
    return 0;
}

static void mbr_check(void)
{
    unsigned h, i, k, hit = 0, part = 0;
    unsigned char *mbr = buf + 512, *bs = buf + 1024;
    unsigned long pos;
    if (!DosQFSInfo(dst, &fi) && (fi.flags & FSI_GPT)) {
        if (fi.disk != 1 || gpt_active())
            return;
        goto code;
    }
    h = DosOpenDrive(dst, DRV_OPEN_READ);       /* Startsektor des Ziels */
    if (FAPI_FAILED(h))
        return;
    i = DosRead(h, buf, 512);
    DosClose(h);
    if (i != 512)
        return;
    h = DosOpenDisk(0, DRV_OPEN_READ | DRV_OPEN_LBA);
    if (FAPI_FAILED(h))
        return;
    pos = 0;
    if (!DosSeek(h, &pos) && DosRead(h, mbr, 512) == 512 &&
        mbr[510] == 0x55 && mbr[511] == 0xAA)
        for (i = 0; i < 4 && !hit; i++) {   /* Ziel = Partition i?      */
            part = i;
            pos = *(unsigned long *)(mbr + 446 + i * 16 + 8);
            if (!mbr[446 + i * 16 + 4] || !pos || DosSeek(h, &pos) ||
                DosRead(h, bs, 512) != 512)
                continue;           /* Startsektor gleich (ohne BPB-
                                       Feld 28, das SYS erst setzt)  */
            for (k = 0; k < 512 && (bs[k] == buf[k] || (k >= 28 && k < 32)); k++)
                ;
            hit = k == 512;
        }
    DosClose(h);
    if (!hit)
        return;                         /* nicht auf der ersten Platte  */
    for (i = 0; i < 4 && !(mbr[446 + i * 16] & 0x80); i++)
        ;
    if (i == 4) {                       /* keine aktiv: Ziel aktiv setzen */
        h = DosOpenDisk(0, DRV_OPEN_LOCK | DRV_OPEN_LBA);   /* (Entschei-  */
        if (!FAPI_FAILED(h)) {          /* dung des Nutzers 21.12.2026)  */
            pos = 0;
            if (!DosSeek(h, &pos) && DosRead(h, mbr, 512) == 512 &&
                mbr[510] == 0x55 && mbr[511] == 0xAA) {
                mbr[446 + part * 16] = 0x80;
                pos = 0;
                DosSeek(h, &pos);
                DosWrite(h, mbr, 512);
            }
            DosClose(h);
        }
    }
code:
    for (i = 0; i < 440 && !mbr[i]; i++)
        ;
    if (i < 440)
        return;                         /* Startcode vorhanden          */
    screen("J=Startcode schreiben  N=So lassen  F3=Setup beenden");
    at(5, 4, "Der Master Boot Record der ersten Festplatte hat keinen Startcode");
    at(6, 4, "(die Partitionen wurden nicht mit FDISK angelegt). So startet der");
    at(7, 4, "Computer nach dem Setup nicht von der Festplatte.");
    at(9, 4, "Soll Setup den Standard-Startcode schreiben? Die Partitionstabelle");
    at(10, 4, "bleibt unver\x84ndert.");
    for (;;) {
        i = key();
        if (i == K_F3)
            leave();
        if (i == 'N')
            return;
        if (i == 'J' || i == 'Y')
            break;
    }
    run("FDISK.EXE", "/MBR");
}

/* Platte d (ab 0) mit GPT? FDISK legt dort nichts an, das macht CFDISK */
static int is_gpt(unsigned d)
{
    unsigned h = DosOpenDisk(d, DRV_OPEN_READ | DRV_OPEN_LBA), i, r = 0;
    if (FAPI_FAILED(h))
        return 0;
    if (DosRead(h, buf, 512) == 512 && buf[510] == 0x55 && buf[511] == 0xAA)
        for (i = 0; i < 4; i++)
            r |= buf[446 + i * 16 + 4] == 0xEE;
    DosClose(h);
    return (int)r;
}

/* erste Festplatte ohne Laufwerk (leer, keine Partition) -> Nummer,
   sonst -1. Gemeldet vom Nutzer: eine frisch angelegte Platte neben einer
   schon eingerichteten wurde stillschweigend uebergangen - Setup nahm das
   vorhandene Laufwerk */
static int empty_disk(unsigned long *mb)
{
    static struct fapi_diskinfo di;
    unsigned i;
    for (i = 0; i < 8; i++) {
        if (DosDiskInfo(i, &di))
            break;
        if (di.bsize == 512 && di.sectors && !di.nvol) {
            *mb = di.sectors >> 11;
            return (int)i;
        }
    }
    return -1;
}

/* ---- ext2/ext3 (6.6): EXT.IFS liegt seit 17.12.2026 auf Diskette 1 ----
   Gibt es auf einer Platte eine Linux-Partition (83h), laedt Setup das
   Modul vor der Wahl des Ziels, damit ein ext-Laufwerk als Ziel
   erscheint. Wird mit ext formatiert (UEXT), laedt Setup es danach und
   legt es gleich in \DOS\SYSTEM des Ziels (SYS braucht es dort). */
static int has_linux(void)
{
    static struct fapi_diskinfo di;
    static struct gpt g;
    unsigned d, h, i, k, t;
    unsigned long pos, ext, ebr;
    for (d = 0; DosDiskInfo(d, &di) == 0; d++) {
        if (di.bsize != 512 || !di.sectors)
            continue;
        h = DosOpenDisk(d, DRV_OPEN_READ | DRV_OPEN_LBA);
        if (FAPI_FAILED(h))
            continue;
        ext = 0;
        for (ebr = 0, k = 0; k < 24; k++) {     /* MBR, dann EBR-Kette */
            pos = ebr;
            if (DosSeek(h, &pos) || DosRead(h, buf, 512) != 512 ||
                buf[510] != 0x55 || buf[511] != 0xAA)
                break;
            if (!k && gpt_open(&g, h, buf, di.sectors) != GPT_NONE) {
                for (i = 0; g.state != GPT_BAD && i < g.n; i++)
                    if (gpt_get(&g, i) && g.type == GT_LINUX) {
                        DosClose(h);
                        return 1;
                    }
                break;
            }
            for (i = 0; i < 4; i++) {
                t = buf[446 + i * 16 + 4];
                if (t == 0x83) {
                    DosClose(h);
                    return 1;
                }
            }
            for (i = 0, pos = 0; i < 4; i++) {
                t = buf[446 + i * 16 + 4];
                if (t == 0x05 || t == 0x0F)
                    pos = *(unsigned long *)(buf + 446 + i * 16 + 8);
            }
            if (!pos)
                break;
            if (!ext)
                ebr = ext = pos;
            else
                ebr = ext + pos;
        }
        DosClose(h);
    }
    return 0;
}

/* EXT.IFS von Diskette 1 laden -> 1, wenn es geladen ist */
static int ext_load(void)
{
    if (!drv_loaded("EXT.IFS")) {
        mk(path, src, "DOS\\SYSTEM\\EXT.IFS");
        if (exists(path))
            DosLoadDriver(path, DRVL_IFS);
    }
    return (int)drv_loaded("EXT.IFS");
}

/* Ziel ist ext: EXT.IFS laden, Laufwerk neu einlesen (nach FORMAT war
   noch kein Modul da) und \DOS\SYSTEM\EXT.IFS auf das Ziel legen */
static int ext_target(void)
{
    unsigned h;
    mk(to, dst, "DOS\\SYSTEM\\EXT.IFS");
    if (drv_loaded("EXT.IFS") && !DosQFSInfo(dst, &fi) && same(fi.fsname, "EXT") &&
        exists(to))
        return 0;
    ext_load();
    mk(path, src, "DOS\\SYSTEM\\EXT.IFS");
    h = DosOpenDrive(dst, DRV_OPEN_LOCK);       /* Schliessen liest neu */
    if (!FAPI_FAILED(h))                        /* ein (vol_reset)      */
        DosClose(h);
    h = 1;
    if (!DosQFSInfo(dst, &fi) && same(fi.fsname, "EXT")) {
        mk(to, dst, "DOS");
        DosMkDir(to);
        mk(to, dst, "DOS\\SYSTEM");
        DosMkDir(to);
        mk(to, dst, "DOS\\SYSTEM\\EXT.IFS");
        h = copy_file(path, to) != 0;
    }
    return (int)h;
}

/* ---- Dateisystem waehlen (6.6, Wunsch des Nutzers: wie das Setup von
   Windows NT) ----
   Zum Ziellaufwerk eine Liste: mit FAT, FAT32, HPFS, ext2 oder ext3
   formatieren, FAT in HPFS umwandeln (CONVERT nach dem Einrichten) oder
   das bestehende Dateisystem beibehalten. exFAT ist kein Ziel
   (Patente). Ergebnis: 0 weiter, 1 anderes Laufwerk (ESC) */
enum { P_KEEP, P_FAT, P_FAT32, P_HPFS, P_EXT2, P_EXT3, P_CONV, P_N };
static const char *const p_txt[P_N] = {
    "Bestehendes Dateisystem beibehalten (keine \x8E" "nderungen)",
    "Laufwerk mit FAT formatieren",
    "Laufwerk mit FAT32 formatieren",
    "Laufwerk mit HPFS formatieren",
    "Laufwerk mit ext2 formatieren",
    "Laufwerk mit ext3 formatieren",
    "Laufwerk in HPFS umwandeln (Daten bleiben)"
};
static const char *const p_hint[P_N] = {
    "Die Dateien auf dem Laufwerk bleiben erhalten.",
    "FAT: lesen alle DOS-Versionen; Laufwerke bis 2 GB.",
    "FAT32: gro\xE1" "e Laufwerke; lesen Windows 95 OSR2 und neuere.",
    "HPFS (wie OS/2): lange Namen, schnell bei gro\xE1" "en Verzeichnissen.",
    "ext2 (Linux): Linux liest und schreibt es.",
    "ext3 (Linux) mit Journal: nach einem Absturz schnell wieder sauber.",
    "Setup richtet auf FAT ein und wandelt danach um (zur\x81" "ck mit CONVERT)."
};
static const char p_neu[] = "Nicht formatieren (eigene Dateien bleiben)";
static const char p_neuh[] = "Setup hebt die bisherigen Einstellungen in \\DOS\\BACKUP.nnn auf.";
static const char *const p_fs[P_N] = { 0, "FAT", "FAT32", "HPFS", "EXT2", "EXT3", 0 };

/* ---- Neu einrichten (6.10/5.10) ----
   Liegt schon ein AT-DOS auf dem Ziel, fragt Setup: aktualisieren oder neu
   einrichten, dort mit oder ohne Formatieren. Ohne kommen Startdateien,
   Registry und Einstellungen der Oberflaeche nach \DOS\BACKUP.nnn, alles
   andere bleibt liegen, auch Rechnername, Domaene, Firewall und Netz-
   laufwerke (eigene Dateien in \DOS\SYSTEM) */
static char bdir[] = "DOS\\BACKUP.001";

static void bak_dir(void)               /* erster freier Name            */
{
    unsigned i;
    for (i = 1; i < 1000; i++) {
        bdir[11] = (char)('0' + i / 100);
        bdir[12] = (char)('0' + i / 10 % 10);
        bdir[13] = (char)('0' + i % 10);
        mk(path, dst, bdir);
        if (!is_dir(path))
            break;
    }
}

/* je Gruppe das Verzeichnis, dann seine Dateien und 0; 0 = Ende */
static const char *const b_list[] = {
    "", "CONFIG.SYS", "AUTOEXEC.CMD", 0,
    "DOS\\SYSTEM\\CONFIG\\", "SYSTEM.REG", "SYSTEM.NEW", "SYSTEM.ALT", "SOFTWARE.REG",
    "SOFTWARE.NEW", "SOFTWARE.ALT", "DEFAULT.REG", "DEFAULT.NEW", "DEFAULT.ALT", 0,
    "DOS\\SYSTEM\\", "MIXER.INI", "CODECS.INI", 0,
    "DOS\\", "WIN.INI", "SYSTEM.INI", "CONTROL.INI", "PROGMAN.INI", "ATPROG.INI",
    "PROGRAMM.INI", "ATFILE.INI", "DATEIEN.INI", "MIDIMAP.INI", "ATREG.REG", "REG.DAT", 0,
    0
};

/* 0 = alles gesichert; \DOS\GUI: Windows-Verzeichnis alter Installationen */
static int bak_all(void)
{
    static char from[FAPI_PATHLEN];
    const char *const *l = b_list;
    const char *d;
    unsigned gui, k;
    int r = 0;
    mk(path, dst, bdir);
    if (!is_dir(path) && DosMkDir(path))
        return -1;
    while (*l) {
        d = *l++;
        for (; *l; l++)
            for (gui = 0; gui < (same(d, "DOS\\") ? 2U : 1U); gui++) {
                mk(from, dst, d);
                mk(to, dst, bdir);
                if (gui) {
                    scat(from, "GUI\\", sizeof(from));
                    scat(to, "\\GUI", sizeof(to));
                }
                scat(from, *l, sizeof(from));
                if (!exists(from))
                    continue;
                if (gui && !is_dir(to))
                    DosMkDir(to);
                scat(to, "\\", sizeof(to));
                scat(to, *l, sizeof(to));
                k = DosMove(from, to);
                if (k)
                    r = -1;
            }
        l++;
    }
    return r;
}

/* 0 = aktualisieren, 1 = neu einrichten, 2 = anderes Laufwerk (ESC) */
static unsigned ask_neu(int more)
{
    static char dr[3] = "C:";
    static const char t[] = "Auf diesem Laufwerk ist schon ein AT-DOS eingerichtet:";
    unsigned sel = 0, k;
    screen(more ? "EINGABE=Fortsetzen  ESC=Anderes Laufwerk  F3=Setup beenden"
                : "EINGABE=Fortsetzen  F3=Setup beenden");
    dr[0] = (char)('A' + dst);
    at(4, 4, t);
    at(4, 5 + slen(t), dr);
    at(6, 4, "Was soll Setup tun? Mit den Pfeiltasten markieren, mit der");
    at(7, 4, "EINGABETASTE best\x84tigen.");
    for (;;) {
        VioWrtStrAtt(9, 6, "AT-DOS aktualisieren", sel ? A_BG : A_BAR);
        VioWrtStrAtt(10, 6, "AT-DOS neu einrichten", sel ? A_BAR : A_BG);
        fill(12, A_BG);
        fill(13, A_BG);
        if (sel) {
            at(12, 4, "Alle Einstellungen beginnen neu. Ob Setup das Laufwerk dabei");
            at(13, 4, "formatiert, w\x84hlen Sie auf der n\x84" "chsten Seite.");
        } else
            at(12, 4, "Ihre Einstellungen, Programme und Dateien bleiben erhalten.");
        k = key();
        if (k == K_F3)
            leave();
        if (k == 27 && more)
            return 2;
        if (k == K_UP || k == K_DOWN)
            sel = k == K_DOWN;
        if (k == 13)
            return sel;
    }
}

/* more: 0 ohne ESC, 1 ESC = anderes Laufwerk, 2 ESC = zurueck */
static int choose_fs(int more)
{
    static char t[80], a[32];
    unsigned char ok[P_N];
    unsigned i, n, r0, k;
    unsigned long fb[2], mb;            /* Bytes (hoechstens 4 GB), KB   */
    int raw = same(fi.fsname, "RAW"), fat = same(fi.fsname, "FAT") || same(fi.fsname, "FAT32");
    unsigned sel;

    ok[P_KEEP] = (unsigned char)!raw;
    ok[P_FAT] = fi.sectors < 4194304UL;                 /* FAT16 bis 2 GB  */
    ok[P_FAT32] = fi.sectors >= 67584UL;                /* ab etwa 33 MB   */
    ok[P_HPFS] = fi.sectors < 134217728UL;              /* bis 64 GB (UHPFS) */
    ok[P_EXT2] = ok[P_EXT3] = 1;
    ok[P_CONV] = (unsigned char)fat;
    if (raw)                            /* Vorgabe nach dem Typ aus FDISK */
        sel = fi.flags & FSI_GPT && fi.ptype == 0x07 ?  /* 07h: nur Daten */
              (fi.sectors >= 1048576UL || !ok[P_FAT] ? P_FAT32 : P_FAT) :
              fi.ptype == 0x07 && ok[P_HPFS] ? P_HPFS : fi.ptype == 0x83 ? P_EXT2 :
              (fi.ptype == 0x0B || fi.ptype == 0x0C) && ok[P_FAT32] ? P_FAT32 :
              ok[P_FAT] ? P_FAT : P_FAT32;
    else
        sel = P_KEEP;
    screen(more == 2 ? "EINGABE=Fortsetzen  ESC=Zur\x81" "ck  F3=Setup beenden" :
           more ? "EINGABE=Fortsetzen  ESC=Anderes Laufwerk  F3=Setup beenden"
                : "EINGABE=Fortsetzen  F3=Setup beenden");
    at(4, 4, "Setup richtet AT-DOS auf diesem Laufwerk ein:");
    t[0] = (char)('A' + dst);
    t[1] = ':';
    t[2] = ' ';
    t[3] = ' ';
    t[4] = 0;
    scat(t, raw ? "nicht formatiert" : fi.fsname, sizeof(t));
    while (slen(t) < 40)
        scat(t, " ", sizeof(t));
    mb = fi.sectors >> 11;
    scat(t, ns(mb), sizeof(t));
    scat(t, " MB", sizeof(t));
    if (!raw && !DosFreeSpaceKB(dst, fb)) {
        scat(t, " (", sizeof(t));
        scat(t, ns(fb[1] >> 10), sizeof(t));
        scat(t, " MB frei)", sizeof(t));
    }
    at(6, 6, t);
    at(8, 4, "W\x84hlen Sie ein Dateisystem f\x81r das Laufwerk aus der Liste. Mit den");
    at(9, 4, "Pfeiltasten markieren, mit der EINGABETASTE best\x84tigen.");
    if (more == 1)
        at(11, 4, "Mit ESC w\x84hlen Sie ein anderes Laufwerk f\x81r AT-DOS.");
    r0 = 13;
    for (;;) {
        for (i = 0, n = 0; i < P_N; i++) {
            if (!ok[i])
                continue;
            fill(r0 + n, A_BG);
            VioWrtStrAtt(r0 + n, 6, neu && i == P_KEEP ? p_neu : p_txt[i], i == sel ? A_BAR : A_BG);
            n++;
        }
        fill(r0 + n + 1, A_BG);
        at(r0 + n + 1, 4, neu && sel == P_KEEP ? p_neuh : p_hint[sel]);
        k = key();
        if (k == K_F3)
            leave();
        if (k == 27 && more)
            return 1;
        if (k == K_UP || k == K_DOWN) {
            i = sel;
            do
                i = k == K_UP ? (i ? i - 1 : P_N - 1) : (i + 1 < P_N ? i + 1 : 0);
            while (!ok[i]);
            sel = i;
        }
        if (k == 13)
            break;
    }
    want_hpfs = sel == P_CONV;
    if (sel == P_KEEP || sel == P_CONV)
        return sel == P_KEEP && same(fi.fsname, "EXT") ? (ext_target(), 0) : 0;
    screen("EINGABE=Formatieren  ESC=Zur\x81" "ck  F3=Setup beenden");
    a[0] = (char)('A' + dst);
    a[1] = ':';
    a[2] = 0;
    t[0] = 0;
    scat(t, "Setup formatiert Laufwerk ", sizeof(t));
    scat(t, a, sizeof(t));
    scat(t, " jetzt mit ", sizeof(t));
    scat(t, p_fs[sel], sizeof(t));
    scat(t, " (Schnellformatierung).", sizeof(t));
    at(5, 4, t);
    if (!raw)
        at(7, 4, "ACHTUNG: Alle Dateien auf dem Laufwerk gehen dabei verloren!");
    at(9, 4, "FORMAT fragt danach noch einmal - mit J beantworten.");
    while ((k = key()) != 13) {
        if (k == 27)
            return 1;
        if (k == K_F3)
            leave();
    }
    scat(a, " /Q /V:AT-DOS /FS:", sizeof(a));
    scat(a, p_fs[sel], sizeof(a));
    if (run("FORMAT.EXE", a))
        return 1;
    if (sel == P_EXT2 || sel == P_EXT3) {
        if (ext_target()) {
            msg("Das ext-Laufwerk lie\xE1 sich nicht einrichten (EXT.IFS).");
            return 1;
        }
    }
    return 0;
}

/* Ziellaufwerk finden, bei Bedarf FDISK, Dateisystem waehlen -> dst */
static void find_target(void)
{
    static char a[20];
    static char t[80];
    unsigned d, n;
    unsigned long mb;
    int e, gp, skip_empty = 0;
    for (;;) {
        for (d = 2; d < 26 && !is_target(d); d++)
            ;
        if (d < 26 && !skip_empty && (e = empty_disk(&mb)) >= 0) {
            gp = is_gpt((unsigned)e);
            screen(gp ? "EINGABE=CFDISK starten  F5=Ohne diese Platte weiter  F3=Setup beenden" :
                "EINGABE=FDISK starten  F6=CFDISK  F5=Ohne diese Platte weiter  F3=Setup beenden");
            t[0] = 0;
            scat(t, "Festplatte ", sizeof(t));
            scat(t, ns((unsigned long)e + 1), sizeof(t));
            scat(t, " (", sizeof(t));
            scat(t, ns(mb), sizeof(t));
            scat(t, gp ? " MB, GPT) hat noch kein Laufwerk." :
                         " MB) ist noch leer - ohne Partition.", sizeof(t));
            at(5, 4, t);
            if (gp) {
                at(7, 4, "Soll AT-DOS darauf eingerichtet werden, legen Sie mit CFDISK eine");
                at(8, 4, "Partition an (Art: Daten) und schreiben die Tabelle.");
            } else {
            at(7, 4, "Soll AT-DOS darauf eingerichtet werden, legen Sie mit FDISK eine");
            at(8, 4, "Partition an (Men\x81punkt 1; bei mehreren Platten erst mit Punkt 5");
            at(9, 4, "die Platte w\x84hlen). Danach startet der Computer neu; lassen Sie");
            at(10, 4, from_fd ? "Diskette 1 und die CD eingelegt, Setup macht dann weiter." :
                              on_cd ? "die Setup-CD im Laufwerk, Setup macht dann weiter." :
                              "die Setup-Diskette 1 im Laufwerk, Setup macht dann weiter.");
            at(12, 4, "Mehr als vier Partitionen oder GPT: F6 startet CFDISK.");
            }
            at(14, 4, "Mit F5 nimmt Setup ein schon vorhandenes Laufwerk.");
            for (;;) {
                n = key();
                if (n == 13 || n == K_F6) {
                    run(gp || n == K_F6 ? "CFDISK.EXE" : "FDISK.EXE", "");
                    break;
                }
                if (n == K_F5) {
                    skip_empty = 1;
                    break;
                }
                if (n == K_F3)
                    leave();
            }
            continue;
        }
        if (d == 26) {
            static struct fapi_diskinfo di;
            if (DosDiskInfo(0, &di)) {
                screen("F3=Setup beenden");
                at(5, 4, "Setup hat keine Festplatte gefunden. Pr\x81" "fen Sie die Verkabelung");
                at(6, 4, "und die Treiber in CONFIG.SYS (IDE.SYS, SCSI-Treiber).");
                while (key() != K_F3)
                    ;
                leave();
            }
            if (is_gpt(0)) {
                screen("EINGABE=CFDISK starten  F3=Setup beenden");
                at(5, 4, "Auf der Festplatte ist noch kein Laufwerk f\x81r AT-DOS eingerichtet.");
                at(7, 4, "Die Platte hat eine GUID-Partitionstabelle (GPT). Legen Sie mit");
                at(8, 4, "CFDISK eine Partition an (Art: Daten) und schreiben die Tabelle.");
                wait_enter();
                run("CFDISK.EXE", "");
                continue;
            }
            screen("EINGABE=FDISK starten  F3=Setup beenden");
            at(5, 4, "Auf der Festplatte ist noch kein Laufwerk f\x81r AT-DOS eingerichtet.");
            at(7, 4, "Setup startet jetzt FDISK. Legen Sie dort eine prim\x84re DOS-Partition");
            at(8, 4, "an (Men\x81punkt 1). Danach startet der Computer neu; lassen Sie die");
            at(9, 4, from_fd ? "Diskette 1 und die CD eingelegt, Setup macht dann weiter." :
                             on_cd ? "Setup-CD im Laufwerk, Setup macht dann weiter." :
                             "Setup-Diskette 1 im Laufwerk, Setup macht dann weiter.");
            if (on_cd && !from_fd) {    /* z. B. ASUS P3B-F: Platte zuerst */
                at(11, 4, "Startet dann nicht die CD (\"Kein Betriebssystem\"), stellen Sie im");
                at(12, 4, "BIOS-Setup das CD-Laufwerk in der Startreihenfolge nach vorn.");
            } else {                    /* z. B. ASUS ISA-386C: C: zuerst */
                at(11, 4, "Startet dann nicht die Diskette (\"Kein Betriebssystem\"), stellen Sie");
                at(12, 4, "im BIOS-Setup Laufwerk A: in der Startreihenfolge nach vorn.");
            }
            wait_enter();
            run("FDISK.EXE", "");
            continue;
        }
        dst = d;
        for (n = 0, d = 2; d < 26; d++)
            n += is_target(d);
        is_target(dst);
        if (n > 1) {            /* mehrere: waehlen lassen      */
            screen("EINGABE=Weiter  F3=Setup beenden");
            at(5, 4, "Auf welchem Laufwerk soll AT-DOS eingerichtet werden?");
            at(7, 4, "Laufwerk (Buchstabe):");
            for (;;) {
                a[0] = (char)('A' + dst);
                a[1] = ':';
                a[2] = 0;
                VioWrtStrAtt(7, 26, a, A_HI);
                VioSetCurPos(7, 26);
                d = key();
                if (d == 13)
                    break;
                if (d == K_F3)
                    leave();
                if (d >= 'C' && d <= 'Z' && is_target(d - 'A'))
                    dst = d - 'A';
            }
            VioSetCurPos(0xFF, 0);
            is_target(dst);
        }
        /* Dateisystem waehlen (wie Windows NT): beibehalten, formatieren
           oder umwandeln; ESC -> Laufwerk waehlen */
        mk(path, dst, "ATDOS.SYS");
        had = !same(fi.fsname, "RAW") && exists(path);
        neu = 0;
        /* laeuft das System vom Ziel, sind seine Dateien offen: nur
           aktualisieren */
        if (had && up(cs[0]) != (char)('A' + dst)) {
            d = ask_neu(n > 1);
            if (d == 2)
                continue;
            neu = d;
        }
        if (had && !neu) {
            want_hpfs = 0;
            if (same(fi.fsname, "EXT"))
                ext_target();
        } else if (choose_fs(had ? 2 : n > 1))
            continue;
        if (!is_target(dst))            /* nach FORMAT neu lesen        */
            continue;
        tgt_hpfs = same(fi.fsname, "HPFS");
        return;
    }
}

/* ---- Treiber ---- */
static int drv_loaded(const char *name)
{
    unsigned i;
    for (i = 0; DosDrvInfo(i, &dv) == 0; i++)
        if (dv.kind && same(dv.name, name))
            return 1;
    return 0;
}

/* ---- Hardware-Erkennung (seit 6.6 aus \DOS\SYSTEM\HW.LST) ----
   HW.LST erzeugt tools/mkhw.py aus tools/treiber.def: je Treiber Datei,
   Klasse, Erkennung, PCI-Kennungen. Ablauf:
   1. PCI-Geraete lesen (DosBusInfo, laedt nichts) und mit den Kennungen
      vergleichen; Plattentreiber eines Treffers gleich laden (VirtIO-
      Platte als Ziel).
   2. ISA: Treiber mit Erkennung ISA (bei SETUP /HW auch AN, soweit nicht
      geladen) probeweise laden wie DEVLOAD - der Treiber liest erst und
      bleibt nur, wenn er ein Geraet findet. Netzkarten nur, bis eine
      gefunden ist. ESC ueberspringt den Rest. Vor jedem Versuch steht der
      Name in X:\DOS\SYSTEM\SETUPHW.LOG; haengt der Rechner, laesst der
      naechste Lauf den Treiber aus (Datei loeschen = wieder versuchen).
      Treiber, die erst auf einer spaeteren Diskette liegen, probiert
      Setup nach dem Kopieren vom Ziel aus.
   3. CONFIG.SYS: zwischen "REM @TREIBER x@" und "REM @ENDE@" nur die
      gefundenen Treiber samt Erklaerung (Bloecke aus \DOS\CONFIG.TXT),
      alles andere bleibt, wie es ist. */
#define NHW     88
#define NPCI    48
enum { C_PLATTE, C_NETZ, C_PROTO, C_GRAFIK, C_TON, C_MAUS, C_USB, C_VM, C_BOX, C_IFS, C_CPU };
enum { E_AN, E_PCI, E_ISA, E_NETZ, E_HAND, E_NOFPU, E_USB };
static const char *const cls_nm[] = { "PLATTE", "NETZ", "PROTO", "GRAFIK", "TON", "MAUS",
                                      "USB", "VM", "BOX", "IFS", "CPU", 0 };
static const char *const erk_nm[] = { "AN", "PCI", "ISA", "NETZ", "HAND", "NOFPU", "USB", 0 };
#define H_HIT   1                       /* PCI-Kennung passt            */
#define H_TRIED 2                       /* ISA-Versuch gemacht          */
#define H_BAD   4                       /* hing beim letzten Lauf       */
#define H_USER  8                       /* aktive Zeile in der alten Datei */
struct hwe {
    char           name[13];
    unsigned char  cls, erk, fl;
    char          *pci;                 /* Kennungen in hwb, 0 = keine  */
    unsigned       uoff;                /* eigene Zeile in buf          */
    unsigned char  st;                  /* /NEU: Zeile bisher 2 an, 1 REM, 0 keine */
    unsigned char  sw;                  /* /NEU: aktive Zeile mit Schaltern */
    unsigned       roff;                /* /NEU: eigene REM-Zeile       */
};
static struct hwe hw[NHW];
static unsigned nhw;
static char hwb[4608];                  /* HW.LST                       */
static char tb[12288];                  /* CONFIG.TXT                   */
static unsigned pv[NPCI], pdv[NPCI];
static unsigned long pcl[NPCI];         /* Klasse << 16 | Unter << 8 | Schnittstelle */
static unsigned npci;
static struct fapi_pcidev pd;
static unsigned found_net, found_usb, isa_off, hw_mode;
static unsigned neu_mode;               /* SETUP /HW /NEU (NEWHW.EXE)    */
static struct hwe *net_pick;            /* erste gefundene Netzkarte    */
static char hw_list[240];               /* gefundene Treiber, Anzeige   */
static char bad_note[40];               /* hing beim letzten Lauf       */

static int tok_idx(const char *const *t, const char *w)
{
    int i;
    for (i = 0; t[i]; i++)
        if (same(t[i], w))
            return i;
    return -1;
}

static char *hw_word(char *p, char *out, unsigned max) /* Wort bis Leer/Ende */
{
    unsigned j = 0;
    while (*p == ' ' || *p == '\t')
        p++;
    while ((unsigned char)*p > ' ') {
        if (j < max - 1)
            out[j++] = *p;
        p++;
    }
    out[j] = 0;
    return p;
}

/* HW.LST von Laufwerk d lesen -> Zahl der Treiber (0 = keine Liste) */
static unsigned hw_read(unsigned d)
{
    static char w[16];
    unsigned h, n, i;
    int c, e;
    char *p, *q;
    nhw = 0;
    mk(path, d, "DOS\\SYSTEM\\HW.LST");
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        return 0;
    n = DosRead(h, hwb, sizeof(hwb) - 1);
    DosClose(h);
    if (FAPI_FAILED(n) || n >= sizeof(hwb) - 1)
        return 0;
    hwb[n] = 0;
    for (p = hwb; *p; p = q) {
        for (q = p; *q && *q != '\n'; q++)
            ;
        if (*q)
            *q++ = 0;
        for (i = 0; p[i]; i++)
            if (p[i] == '\r')
                p[i] = 0;
        if (*p == ';' || !*p || nhw >= NHW)
            continue;
        p = hw_word(p, hw[nhw].name, sizeof(hw[nhw].name));
        p = hw_word(p, w, sizeof(w));
        c = tok_idx(cls_nm, w);
        p = hw_word(p, w, sizeof(w));
        e = tok_idx(erk_nm, w);
        if (c < 0 || e < 0 || !hw[nhw].name[0])
            continue;                   /* unbekannt: neuere Liste      */
        hw[nhw].cls = (unsigned char)c;
        hw[nhw].erk = (unsigned char)e;
        hw[nhw].fl = 0;
        while (*p == ' ')
            p++;
        hw[nhw].pci = *p ? p : 0;
        nhw++;
    }
    return nhw;
}

static unsigned long hexv(char **pp, unsigned nd)   /* nd <= 6 Ziffern  */
{
    unsigned long v = 0;
    unsigned k;
    char c;
    for (k = 0; k < nd; k++) {
        c = up(**pp);
        if (c >= '0' && c <= '9')
            v = (v << 4) | (unsigned)(c - '0');
        else if (c >= 'A' && c <= 'F')
            v = (v << 4) | (unsigned)(c - 'A' + 10);
        else
            break;
        (*pp)++;
    }
    return v;
}

static void pci_scan(void)
{
    for (npci = 0; npci < NPCI && DosBusInfo(BUS_PCI, npci, &pd) == 0; npci++) {
        pv[npci] = pd.vendor;
        pdv[npci] = pd.device;
        pcl[npci] = (unsigned long)pd.cls << 16 | (unsigned)pd.sub << 8 | pd.progif;
    }
}

static int pci_hit(char *p)             /* passt eine Kennung?           */
{
    unsigned i, v, dv2;
    unsigned long k;
    char *s;
    while (p && *p > ' ') {
        if (up(*p) == 'K') {
            s = ++p;
            k = hexv(&p, 6);
            if (p - s == 4)             /* Klasse/Unterklasse            */
                k <<= 8;
            for (i = 0; i < npci; i++)
                if (p - s == 4 ? (pcl[i] & 0xFFFF00UL) == k : pcl[i] == k)
                    return 1;
        } else {
            v = (unsigned)hexv(&p, 4);
            if (*p == ':')
                p++;
            dv2 = (unsigned)hexv(&p, 4);
            for (i = 0; i < npci; i++)
                if (pv[i] == v && pdv[i] == dv2)
                    return 1;
        }
        while (*p && *p != ',' && *p > ' ')
            p++;
        if (*p == ',')
            p++;
    }
    return 0;
}

static int try_load(unsigned drv, const char *name)
{
    unsigned r;
    if (drv_loaded(name))
        return 1;
    mk(path, drv, "DOS\\SYSTEM\\");
    scat(path, name, sizeof(path));
    if (!exists(path))
        return 0;
    r = DosLoadDriver(path, 0);
    return !FAPI_FAILED(r) || r == FAPI_ERR_EXIST;
}

static int hw_file(unsigned drv, const char *name)  /* Datei da?    */
{
    mk(path, drv, "DOS\\SYSTEM\\");
    scat(path, name, sizeof(path));
    return exists(path);
}

static int is_dev(const struct hwe *e)  /* Treiber fuer ein Geraet       */
{
    return e->cls != C_BOX && e->cls != C_IFS && e->cls != C_PROTO;
}

static void pick_net(void)
{
    unsigned i;
    if (net_pick)
        return;
    for (i = 0; i < nhw; i++)
        if (hw[i].cls == C_NETZ && ((hw[i].fl & H_HIT) || drv_loaded(hw[i].name))) {
            net_pick = &hw[i];
            found_net = 1;
            return;
        }
}

/* 1. PCI */
static void detect(void)
{
    unsigned i;
    screen("");
    at(5, 4, "Setup liest die PCI-Ger\x84te ...");
    pci_scan();
    for (i = 0; i < nhw; i++)
        if (hw[i].pci && pci_hit(hw[i].pci)) {
            hw[i].fl |= H_HIT;
            if (hw[i].cls == C_USB)     /* Host-Treiber: dazu USBD usw.  */
                found_usb = 1;
            if (hw[i].cls == C_PLATTE && hw[i].erk == E_PCI && !hw_mode)
                try_load(src, hw[i].name);  /* Ziel kann daran haengen  */
        }
    pick_net();
}

/* Protokoll der ISA-Versuche: "AUS name" je Treiber, der hing, dazu
   waehrend eines Versuchs "TEST name" */
static void log_path(void)
{
    mk(path, dst, "DOS");
    if (!is_dir(path))
        DosMkDir(path);
    mk(path, dst, "DOS\\SYSTEM");
    if (!is_dir(path))
        DosMkDir(path);
    mk(path, dst, "DOS\\SYSTEM\\SETUPHW.LOG");
}

static void log_write(const char *cur)
{
    unsigned h, i;
    log_path();
    h = DosCreate(path);
    if (FAPI_FAILED(h))
        return;
    for (i = 0; i < nhw; i++)
        if (hw[i].fl & H_BAD) {
            DosWrite(h, "AUS ", 4);
            DosWrite(h, hw[i].name, slen(hw[i].name));
            DosWrite(h, "\r\n", 2);
        }
    if (cur) {
        DosWrite(h, "TEST ", 5);
        DosWrite(h, cur, slen(cur));
        DosWrite(h, "\r\n", 2);
    }
    DosClose(h);
}

static void log_read(void)
{
    static char w[16];
    unsigned h, n, i, t;
    char *p;
    log_path();
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        return;
    n = DosRead(h, tb, sizeof(tb) - 1);     /* tb ist hier noch frei */
    DosClose(h);
    if (FAPI_FAILED(n))
        return;
    tb[n] = 0;
    for (p = tb; *p; ) {
        p = hw_word(p, w, sizeof(w));
        t = same(w, "TEST");
        p = hw_word(p, w, sizeof(w));
        for (i = 0; i < nhw; i++)
            if (w[0] && same(hw[i].name, w)) {
                hw[i].fl |= H_BAD;
                if (t)
                    scopy(bad_note, w, sizeof(bad_note));
            }
        while (*p && *p != '\n')
            p++;
        if (*p)
            p++;
    }
}

/* Tontreiber: nur einer kann gemeldet sein, und Diskette 1 laedt SB16.SYS
   immer. Deshalb vor der Suche entladen (nicht bei einer echten Sound
   Blaster 16/AWE - die ist die beste Wahl) und wieder laden, wenn keiner
   der anderen (WSS, PAS16, ESS, GUS) seine Karte findet. */
static struct hwe *snd_off;             /* entladener Tontreiber        */

static struct hwe *snd_loaded(void)
{
    unsigned i;
    for (i = 0; i < nhw; i++)
        if (hw[i].cls == C_TON && drv_loaded(hw[i].name))
            return &hw[i];
    return 0;
}

static int snd_free(void)               /* -> 1, wenn gesucht werden kann */
{
    static char nm[64];
    struct hwe *e = snd_loaded();
    if (!e)
        return 1;
    if (e->erk != E_AN)
        return 0;                       /* schon einer gefunden          */
    fapi_call(FAPI_AUDIO, AUD_INFO, (unsigned short)nm, 0);
    nm[16] = 0;
    if (same(nm, "Sound Blaster 16") || FAPI_FAILED(DosUnloadDriver(e->name)))
        return 0;
    snd_off = e;
    return 1;
}

static void snd_back(unsigned drv)
{
    if (snd_off && !snd_loaded()) {
        try_load(drv, snd_off->name);
        snd_off->fl |= H_HIT;           /* Karte war da (eigene Schalter) */
    }
    snd_off = 0;
}

/* PC-Card-Sockel gefunden: PCMCIA.SYS hat die Karten gerade erst
   eingeblendet, also noch einmal nachsehen lassen, wer vorher nichts fand */
static void pc_cards(unsigned drv)
{
    unsigned i;
    for (i = 0; i < nhw; i++) {
        if (hw[i].fl & H_BAD)
            continue;
        if (same(hw[i].name, "IDE.SYS") ||          /* CompactFlash, ATA */
            same(hw[i].name, "AIC6360.SYS"))        /* Adaptec APA-1460  */
            try_load(drv, hw[i].name);
        else if (hw[i].cls == C_NETZ && !found_net)
            hw[i].fl &= ~H_TRIED;
    }
}

/* Treiber fuer Karten, die auch spaeter in den Sockel kommen koennen */
static int for_socket(const struct hwe *e)
{
    return (same(e->name, "IDE.SYS") || same(e->name, "AIC6360.SYS")) &&
           drv_loaded("PCMCIA.SYS");
}

/* 2. ISA probeweise von Laufwerk drv -> 1, wenn etwas gefunden wurde */
static int isa_probe(unsigned drv)
{
    unsigned i, k;
    int got = 0, any = 0;
    struct hwe *e;
    for (i = 0; i < nhw && !isa_off; i++) {
        e = &hw[i];
        if (e->fl & (H_HIT | H_TRIED | H_BAD) || !is_dev(e))
            continue;
        if (e->erk != E_ISA && !(hw_mode && e->erk == E_AN))
            continue;
        if (e->cls == C_NETZ && found_net)
            continue;
        if (drv_loaded(e->name) || !hw_file(drv, e->name))
            continue;
        if (e->cls == C_TON && !snd_free())
            continue;
        if (!any) {
            screen("ESC=ISA-Suche \x81" "berspringen");
            at(5, 4, "Setup sucht Karten am ISA-Bus (Treiber werden probeweise geladen):");
            at(9, 4, "H\x84ngt der Rechner, starten Sie neu - Setup l\x84\xE1t diesen Treiber");
            at(10, 4, "dann aus. Mit ESC \x81" "berspringen Sie die ISA-Suche.");
            any = 1;
        }
        while ((k = KbdPeek()) != 0) {
            KbdCharIn();
            if ((k & 0xFF) == 27)
                isa_off = 1;
        }
        if (isa_off)
            break;
        fill(7, A_BG);
        at(7, 6, e->name);
        e->fl |= H_TRIED;
        log_write(e->name);
        if (try_load(drv, e->name)) {
            got = 1;
            if (e->cls == C_NETZ)
                pick_net();
            if (same(e->name, "PCMCIA.SYS"))
                pc_cards(drv);
        }
        log_write(0);
    }
    snd_back(drv);
    return got;
}

/* noch keine Festplatte da: die Plattentreiber, die sonst erst isa_probe()
   nach der Wahl des Ziels probiert (AHA1740.SYS) */
static void isa_disks(unsigned drv)
{
    static struct fapi_diskinfo di;
    unsigned i;
    for (i = 0; i < nhw && DosDiskInfo(0, &di); i++)
        if (hw[i].cls == C_PLATTE && hw[i].erk == E_ISA) {
            hw[i].fl |= H_TRIED;
            if (try_load(drv, hw[i].name) && same(hw[i].name, "PCMCIA.SYS"))
                pc_cards(drv);
        }
}

/* gibt es ein HPFS-Laufwerk (Ziel oder Daten)? Dann bleibt IFS=HPFS.IFS
   aktiv; sonst nur als REM (Diskette 1 und Setup laden es fuer FORMAT) */
static int hpfs_vol(void)
{
    static struct fapi_fsinfo f2;
    unsigned d;
    for (d = 2; d < 26; d++)
        if (!DosQFSInfo(d, &f2) && same(f2.fsname, "HPFS"))
            return 1;
    return 0;
}

static int drv_on(const struct hwe *e)  /* Zustand in der CONFIG.SYS:  */
{                                       /* 2 aktiv, 1 als REM, 0 weg   */
    int ld = drv_loaded(e->name);
    if (neu_mode) {                     /* nur dazu, sonst wie bisher   */
        if ((e->fl & H_HIT) || (found_usb && e->erk == E_USB) ||
            (found_net && e->cls == C_PROTO))
            return 2;
        if (e->st == 2 && e->erk == E_PCI && !ld && !e->sw && !pci_hit(e->pci))
            return 1;                   /* Karte ausgebaut: als REM     */
        return e->st;
    }
    if (e->cls == C_USB && !found_usb && e->erk == E_USB)
        ld = 0;                         /* Setup-CD laedt USBD/USBHID   */
    if ((e->fl & H_USER) && !hw_mode)   /* Aktualisieren: eigene Wahl   */
        return 2;                       /* bleibt (Schalter wie /P:320) */
    if (e->erk == E_NOFPU) {            /* EMU387.SYS: an ohne 387       */
        static struct fapi_sysinfo si;
        DosSysInfo(&si);
        return ld || !si.fpu ? 2 : 0;   /* mit 387: Zeile weg */
    }
    switch (e->cls) {
    case C_BOX:
    case C_MAUS:                        /* Maus kommt oft spaeter dazu: */
        return 2;                       /* Zeile bleibt, sucht je Start */
    case C_IFS:
        if (same(e->name, "HPFS.IFS"))  /* Diskette 1 laedt es immer:  */
            return want_hpfs || tgt_hpfs || hpfs_vol() ? 2 : 1;  /* HPFS da? */
        return e->erk == E_AN || ld ? 2 : 1;
    case C_PROTO:
        return found_net || ld ? 2 : 0;
    case C_NETZ:
        return e == net_pick ? 2 : 0;
    }
    if (ld || for_socket(e))
        return 2;
    if (e->cls == C_USB && found_usb && !(e->fl & H_HIT) && e->erk != E_PCI)
        return e->erk == E_USB ? 2 : 1; /* USBSER.SYS nur als REM        */
    if (e->fl & H_HIT)
        return e->erk == E_HAND ? 1 : 2;
    return 0;
}

static void hw_names(void)              /* Anzeige der gefundenen       */
{
    unsigned i;
    hw_list[0] = 0;
    for (i = 0; i < nhw; i++)
        if ((is_dev(&hw[i]) || hw[i].cls == C_PROTO) && drv_on(&hw[i]) &&
            (hw[i].cls != C_USB || drv_on(&hw[i]) == 2) &&
            (!for_socket(&hw[i]) || drv_loaded(hw[i].name)) &&
            (hw[i].cls != C_MAUS || drv_loaded(hw[i].name))) {
            if (hw_list[0])
                scat(hw_list, ", ", sizeof(hw_list));
            scat(hw_list, hw[i].name, sizeof(hw_list));
        }
}

/* ---- CONFIG.SYS / AUTOEXEC.CMD ---- */
static struct hwe *hw_find(const char *name)
{
    unsigned i;
    for (i = 0; i < nhw; i++)
        if (same(hw[i].name, name))
            return &hw[i];
    return 0;
}

static unsigned line_end(const char *b, unsigned i, unsigned n)   /* mit LF */
{
    while (i < n && b[i] != '\n')
        i++;
    return i < n ? i + 1 : n;
}

static int is_blank(const char *b, unsigned s, unsigned e)
{
    for (; s < e; s++)
        if (b[s] != ' ' && b[s] != '\r' && b[s] != '\n' && b[s] != '\t')
            return 0;
    return 1;
}

/* Treiberzeile ("REM "? DEVICE=/BASEDEV=/IFS=) -> Dateiname in nm, sonst 0 */
static int cfg_drv(const char *p, char *nm)
{
    static char pn[80];                 /* mit Pfad, z. B. C:\DOS\SYSTEM\SB16.SYS */
    unsigned j;
    while (*p == ' ' || *p == '\t')
        p++;
    if (pre(p, "REM "))
        p += 4;
    while (*p == ' ')
        p++;
    if (!pre(p, "DEVICE=") && !pre(p, "DEVICEHIGH=") && !pre(p, "BASEDEV=") &&
        !pre(p, "IFS="))
        return 0;
    while (*p != '=')
        p++;
    for (p++; *p == ' '; p++)
        ;
    for (j = 0; j < sizeof(pn) - 1 && (unsigned char)p[j] > ' '; j++)
        pn[j] = p[j];
    pn[j] = 0;
    scopy(nm, base_name(pn), 16);
    if (same(nm, "EXT2.IFS"))           /* alter Name (bis 6.6), nimmt  */
        scopy(nm, "EXT.IFS", 16);       /* auch der Kernel als EXT.IFS  */
    return 1;
}

static int wr(unsigned h, const char *b, unsigned n)
{
    return n && DosWrite(h, b, n) != n ? -1 : 0;
}

static unsigned n_marks;                /* ersetzte Treiberteile        */
static unsigned nb_line;                /* 1 = RUN=NETBIOS.EXE fehlt, 2 =
                                           VNETBIOS.SYS steht aktiv da  */
static unsigned n_src;                  /* Laenge der Quelle in buf     */
static unsigned n_mig;                  /* Quelle hat keine Marken      */
/* Rest der Anfangsmarke wie in tools/mkhw.py (ANFANG) */
#define M_REST  "@ bis @ENDE@ schreibt SETUP /HW neu, alle: \\DOS\\CONFIG.TXT\r\n"

/* eigene Zeile von x, dazu weitere aktive Zeilen desselben Treibers aus den
   Treiberteilen (je Karte oder Kanal eine, z. B. AIC7XXX.SYS); ohne Marken
   (n_mig) aus der ganzen Datei. Doppelte nur einmal */
static int wr_own(unsigned h, struct hwe *x)
{
    static char nm[16];
    const char *b = (char *)buf;
    unsigned s, e, j, k, l, in = n_mig;
    int r;
    l = line_end(b, x->uoff, n_src) - x->uoff;
    r = wr(h, b + x->uoff, l);
    for (s = 0; s < n_src; s = e) {
        e = line_end(b, s, n_src);
        if (pre(b + s, "REM @TREIBER "))
            in = 1;
        else if (pre(b + s, "REM @ENDE@"))
            in = n_mig;
        for (j = s; b[j] == ' ' || b[j] == '\t'; j++)
            ;
        if (!in || j == x->uoff || pre(b + j, "REM ") || !cfg_drv(b + j, nm) || !same(nm, x->name))
            continue;
        for (k = 0; k < l && b[j + k] == b[x->uoff + k]; k++)
            ;
        if (k < l)
            r |= wr(h, b + j, e - j);
    }
    return r;
}

/* Abschnitt sec aus CONFIG.TXT (tb, tn Byte): Bloecke bis zur Leerzeile;
   Textbloecke nur vor dem ersten geschriebenen Treiber dahinter */
static int emit_sec(unsigned h, const char *sec, unsigned tn)
{
    static char nm[16], mk2[24];
    unsigned i, e, bs, ls, ps = 0, pe = 0, st;
    int r = 0, on;
    struct hwe *x;
    scopy(mk2, "REM @TREIBER ", sizeof(mk2));
    scat(mk2, sec, sizeof(mk2));
    scat(mk2, "@", sizeof(mk2));
    for (i = 0; i < tn && !pre(tb + i, mk2); i = line_end(tb, i, tn))
        ;
    if (i >= tn)
        return 0;
    i = line_end(tb, i, tn);
    while (i < tn && !pre(tb + i, "REM @ENDE@")) {
        if (is_blank(tb, i, e = line_end(tb, i, tn))) {
            i = e;
            continue;
        }
        bs = i;                         /* Block bis zur Leerzeile      */
        ls = i;
        while (i < tn && !pre(tb + i, "REM @ENDE@") &&
               !is_blank(tb, i, e = line_end(tb, i, tn))) {
            ls = i;
            i = e;
        }
        if (!cfg_drv(tb + ls, nm)) {    /* Textblock: merken            */
            ps = bs;
            pe = i;
            continue;
        }
        x = hw_find(nm);
        on = x ? drv_on(x) : (pre(tb + ls, "REM ") ? 1 : 2);
        if (nb_line && on == 2 && same(nm, "VNETBIOS.SYS"))
            nb_line = 2;
        if (!on)
            continue;
        r |= wr(h, tb + ps, pe - ps);
        ps = pe = 0;
        r |= wr(h, tb + bs, ls - bs);
        if (on == 2 && x && x->uoff != 0xFFFF) {    /* eigene Schalter  */
            r |= wr_own(h, x);
            x->uoff = 0xFFFF;           /* nur einmal                   */
            continue;
        }
        if (on == 1 && x && x->roff != 0xFFFF) {
            r |= wr(h, (char *)buf + x->roff,
                    line_end((char *)buf, x->roff, n_src) - x->roff);
            x->roff = 0xFFFF;
            continue;
        }
        st = pre(tb + ls, "REM ") ? ls + 4 : ls;
        if (on == 1)
            r |= wr(h, "REM ", 4);
        r |= wr(h, tb + st, i - st);
    }
    return r;
}

/* CONFIG.SYS von from nach to: Treiberteile neu aus CONFIG.TXT (txt).
   Ohne HW.LST/CONFIG.TXT oder Marken bleibt die Datei, wie sie ist.
   0 = ok */

/* Zeile b[s..e) woertlich in CONFIG.TXT? rem: nur REM-Zeilen */
static int in_txt(const char *b, unsigned s, unsigned e, unsigned tn, int rem)
{
    unsigned i, k, l;
    while (e > s && (b[e - 1] == '\n' || b[e - 1] == '\r' || b[e - 1] == ' '))
        e--;
    l = e - s;
    if (l < 4 || (rem && !pre(b + s, "REM ")))
        return 0;
    for (i = 0; i < tn; i = line_end(tb, i, tn)) {
        for (k = 0; k < l && tb[i + k] == b[s + k]; k++)
            ;
        if (k == l && (tb[i + l] == '\n' || tb[i + l] == '\r'))
            return 1;
    }
    return 0;
}

/* Dienst zu VNETBIOS.SYS (seit 6.7): schaltet das Aktualisieren einer
   aelteren CONFIG.SYS das Box-Modul ein und hat die Datei keine Zeile
   RUN=NETBIOS.EXE (auch nicht als REM), kommt die RUN=-Zeile gleich hinter den
   Treiberteil mit dem Modul - sonst haette die Box NetBIOS ohne Netz */
static int emit_nb(unsigned h)
{
    if (nb_line != 2)
        return 0;
    nb_line = 0;
    return wr(h, "RUN=NETBIOS.EXE\r\n", 17);
}

/* Zeile p = ("REM "?) RUN=...NETBIOS.EXE? */
static int has_nb(const char *p)
{
    if (pre(p, "REM "))
        p += 4;
    if (!pre(p, "RUN="))
        return 0;
    for (; *p && *p != '\r' && *p != '\n'; p++)
        if (pre(p, "NETBIOS.EXE"))
            return 1;
    return 0;
}

/* alle Treiberteile (Marken aus CONFIG.TXT, in deren Reihenfolge) */
static int emit_all(unsigned h, unsigned tn)
{
    static char sec[16];
    unsigned i, j;
    int r = 0;
    for (i = 0; i < tn; i = line_end(tb, i, tn)) {
        if (!pre(tb + i, "REM @TREIBER "))
            continue;
        for (j = 0; j < sizeof(sec) - 1 && tb[i + 13 + j] != '@' && tb[i + 13 + j] > ' '; j++)
            sec[j] = tb[i + 13 + j];
        sec[j] = 0;
        r |= wr(h, "REM @TREIBER ", 13);
        r |= wr(h, sec, slen(sec));
        r |= wr(h, M_REST, sizeof(M_REST) - 1);
        r |= emit_sec(h, sec, tn);
        r |= wr(h, "REM @ENDE@\r\n", 12);
        r |= emit_nb(h);
    }
    return r;
}

/* Tastatur zur englischen Fassung (Entscheidung des Nutzers, 24.12.2026):
   der Kernel startet mit der deutschen Belegung, dort sind Y und Z
   vertauscht. KEYB stellt gleich um, write_auto traegt die aktive
   Belegung in die AUTOEXEC.CMD ein. Texte englisch, denn Setup laeuft
   hier noch mit den deutschen */
static void ask_kbd(void)
{
    static const char tab[] = "UUSBGBGGRFFRIITSSPDDKNNOWSVPPL";
    static char id[4];
    unsigned k, i;
    screen("Enter=US  F3=Exit");
    at(5, 4, "Keyboard layout");
    at(7, 6, "U   United States");
    at(8, 6, "B   British");
    at(9, 6, "G   German");
    at(10, 6, "F   French");
    at(11, 6, "I   Italian");
    at(12, 6, "S   Spanish");
    at(13, 6, "D   Danish");
    at(14, 6, "N   Norwegian");
    at(15, 6, "W   Swedish");
    at(16, 6, "P   Polish");
    at(18, 4, "Please press a letter (Enter: United States).");
    for (;;) {
        k = key();
        if (k == K_F3)
            leave();
        if (k == 13)
            k = 'U';
        for (i = 0; tab[i] && (unsigned char)tab[i] != k; i += 3)
            ;
        if (tab[i])
            break;
    }
    id[0] = tab[i + 1];
    id[1] = tab[i + 2];
    run("KEYB.EXE", id);
}

/* Land einer neuen englischen Installation nach der Tastatur (fuer
   COUNTRY= und WIN.INI [intl]), 0 = Vorgabe Deutschland behalten */
static unsigned new_country(void)
{
    static const char tab[] = "USGBGRFRITSPDKNOSVPL";
    static const unsigned char cc[] = { 1, 44, 49, 33, 39, 34, 45, 47, 46, 48 };
    static char kb[8];
    unsigned i;
    if (update || !same(lang, "EN"))
        return 0;
    KbdGetLayout(kb);
    for (i = 0; i < sizeof(cc); i++)
        if (kb[0] == tab[2 * i] && kb[1] == tab[2 * i + 1])
            return cc[i] == 49 ? 0 : cc[i];
    return 0;
}

/* Sprache waehlen, solange LANG= nicht gesetzt ist. Die Texte setzt der
   Kernel beim Laden ein (docs/MEHRSPRACHIG.md): fuer Englisch startet
   Setup sich mit gleichen Argumenten neu. LANG gilt auch fuer den
   Aufrufer, F3 landet dann an einer englischen Eingabeaufforderung. */
static void ask_lang(const char *a)
{
    static char e[8] = "LANG=DE";
    static char c[FAPI_PATHLEN];
    unsigned k;
    screen("D=Deutsch  E=English  F3=Setup beenden / Exit");
    at(5, 4, "Sprache / Language");
    at(7, 6, "D   Deutsch");
    at(8, 6, "E   English");
    at(10, 4, "Bitte D oder E dr\x81" "cken (EINGABE: Deutsch).");
    at(11, 4, "Please press D or E.");
    while ((k = key()) != 13 && k != 'D' && k != 'E')
        if (k == K_F3)
            leave();
    if (k == 'E') {
        e[5] = 'E';
        e[6] = 'N';
    }
    DosSetEnv(e);
    DosSetEnvCaller(e);
    scopy(lang, e + 5, sizeof(lang));
    if (k == 'E') {
        ask_kbd();
        mk(c, src, CMD_DIR "SETUP.EXE ");
        scat(c, a, sizeof(c));
        VioSetMode(0);
        DosExecPgm(c, EXEC_REPLACE);    /* kehrt nur bei Fehler zurueck  */
        VioSetMode(1);
    }
}

/* \DOS\CONFIG.TXT auf Laufwerk d nach path; laeuft Setup auf Englisch und
   gibt es die englische Fassung (tools/mkhw.py), dann diese */
static const char *cfg_txt(unsigned d)
{
    static char l[8];
    if (!FAPI_FAILED(DosGetEnv("LANG", l, sizeof(l))) && same(l, "EN")) {
        mk(path, d, "DOS\\CONFIGEN.TXT");
        if (exists(path))
            return path;
    }
    mk(path, d, "DOS\\CONFIG.TXT");
    return path;
}

/* CONFIG.SYS von from nach to2: Treiberteile neu aus CONFIG.TXT (txt).
   user: from ist eine schon benutzte Datei - aktive Treiberzeilen dort
   gelten als eigene (Schalter bleiben, beim Aktualisieren bleiben sie
   an). Hat sie keine Marken (vor 6.6), fallen die Zeilen bekannter
   Treiber und die Erklaerungen aus CONFIG.TXT weg, die Treiberteile
   kommen an die Stelle der ersten Treiberzeile; eigene Zeilen bleiben.
   Ohne HW.LST/CONFIG.TXT bleibt die Datei, wie sie ist. 0 = ok */
static int gen_cfg(const char *from, const char *to2, unsigned txt, int user)
{
    static char sec[16], nm[16];
    unsigned h, n, tn = 0, s0, i, j, e, mig = 0, done = 0, ldone = 0;
    unsigned land = user ? 0 : new_country();
    int r = 0;
    struct hwe *x;
    if (nhw) {
        h = DosOpen(cfg_txt(txt));
        if (!FAPI_FAILED(h)) {
            tn = DosRead(h, tb, sizeof(tb) - 1);
            DosClose(h);
            if (FAPI_FAILED(tn) || tn >= sizeof(tb) - 1)
                tn = 0;
            tb[tn] = 0;
        }
    }
    h = DosOpen(from);
    if (FAPI_FAILED(h))
        return -1;
    n = DosRead(h, buf, sizeof(buf) - 1);   /* CONFIG.SYS bis 16 KB     */
    DosClose(h);
    if (FAPI_FAILED(n) || n >= sizeof(buf) - 1)
        return -1;                      /* nie abgeschnitten schreiben  */
    n_src = n;
    for (i = 0; i < nhw; i++) {
        hw[i].fl &= ~H_USER;
        hw[i].uoff = hw[i].roff = 0xFFFF;
        hw[i].st = hw[i].sw = 0;
    }
    mig = tn != 0;                      /* ohne Marken: umstellen       */
    buf[n] = 0;
    nb_line = user && !neu_mode;
    for (s0 = 0; s0 < n; s0 = line_end((char *)buf, s0, n)) {
        if (has_nb((char *)buf + s0))
            nb_line = 0;
        if (pre((char *)buf + s0, "REM @TREIBER "))
            mig = 0;
        if (user && cfg_drv((char *)buf + s0, nm) && (x = hw_find(nm)) != 0) {
            for (j = s0; buf[j] == ' ' || buf[j] == '\t'; j++)
                ;
            if (pre((char *)buf + j, "REM ")) {
                if (!x->st)
                    x->st = 1;
                if (neu_mode && x->roff == 0xFFFF &&
                    !in_txt((char *)buf, j + 4, line_end((char *)buf, j, n), tn, 0) &&
                    !in_txt((char *)buf, j, line_end((char *)buf, j, n), tn, 0))
                    x->roff = j;
            } else {
                x->st = 2;
                for (e = j; buf[e] && buf[e] != '\r' && buf[e] != '\n'; e++)
                    if (buf[e] == '/')
                        x->sw = 1;
            }
            if (!pre((char *)buf + j, "REM ") && x->uoff == 0xFFFF &&
                !in_txt((char *)buf, j, line_end((char *)buf, j, n), tn, 0)) {
                /* aktiv und anders als die Vorgabe: eigene Wahl */
                x->fl |= H_USER;
                x->uoff = j;
                if (x->cls == C_NETZ && !hw_mode && !net_pick) {
                    net_pick = x;       /* eigene Karte vor erkannter   */
                    found_net = 1;
                }
            }
        }
    }
    n_mig = mig;
    h = DosCreate(to2);
    if (FAPI_FAILED(h))
        return -1;
    for (s0 = 0; s0 < n; s0 = i) {
        i = line_end((char *)buf, s0, n);
        if (lang[0]) {                  /* gewaehlte Sprache: die erste  */
            j = pre((char *)buf + s0, "REM SET LANG=") && lang[0] != 'D' && !ldone;
            if (j || pre((char *)buf + s0, "SET LANG=")) {
                r |= wr(h, "SET LANG=", 9);     /* Zeile, sonst jede aktive */
                r |= wr(h, lang, 2);
                r |= wr(h, "\r\n", 2);
                ldone = 1;
                continue;
            }
        }
        if (land && pre((char *)buf + s0, "COUNTRY=")) {
            sec[0] = '0';
            sec[1] = (char)('0' + land / 10);
            sec[2] = (char)('0' + land % 10);
            r |= wr(h, "COUNTRY=", 8);
            r |= wr(h, sec, 3);
            r |= wr(h, "\r\n", 2);
            continue;
        }
        if (mig) {                      /* alte Datei ohne Marken       */
            if (cfg_drv((char *)buf + s0, nm) && hw_find(nm)) {
                if (!done) {
                    r |= emit_all(h, tn);
                    done = 1;
                }
                continue;
            }
            if (in_txt((char *)buf, s0, i, tn, 1))
                continue;
        }
        if (tn && pre((char *)buf + s0, "REM @TREIBER ")) {
            for (j = 0; j < sizeof(sec) - 1 && buf[s0 + 13 + j] != '@' &&
                        buf[s0 + 13 + j] > ' '; j++)
                sec[j] = buf[s0 + 13 + j];
            sec[j] = 0;
            for (e = i; e < n && !pre((char *)buf + e, "REM @ENDE@"); )
                e = line_end((char *)buf, e, n);
            if (e < n) {                /* Marke mit Ende: ersetzen     */
                n_marks++;
                r |= wr(h, (char *)buf + s0, i - s0);
                r |= emit_sec(h, sec, tn);
                for (j = i; user && j < e; j = line_end((char *)buf, j, n))
                    if (cfg_drv((char *)buf + j, nm) && !pre((char *)buf + j, "REM ") &&
                        !hw_find(nm) &&     /* Treiber, den HW.LST nicht kennt */
                        !in_txt((char *)buf, j, line_end((char *)buf, j, n), tn, 0))
                        r |= wr(h, (char *)buf + j, line_end((char *)buf, j, n) - j);
                if (nb_line == 2) {     /* erst hinter REM @ENDE@       */
                    i = line_end((char *)buf, e, n);
                    r |= wr(h, (char *)buf + e, i - e);
                    r |= emit_nb(h);
                    continue;
                }
                i = e;
                continue;
            }
        }
        r |= wr(h, (char *)buf + s0, i - s0);
    }
    if (mig && !done) {                 /* gar keine Treiberzeile       */
        r |= wr(h, "\r\n", 2);
        r |= emit_all(h, tn);
    }
    if (lang[0] && lang[0] != 'D' && !ldone) {  /* alte Datei ohne LANG */
        r |= wr(h, "\r\nSET LANG=", 11);
        r |= wr(h, lang, 2);
        r |= wr(h, "\r\n", 2);
    }
    if (mig)
        n_marks++;
    DosClose(h);
    return r;
}

/* CONFIG.SYS auf das Ziel. Neu: aus der Diskette. Aktualisieren: die
   vorhandene CONFIG.SYS behaelt alles Eigene (alte Fassung CONFIG.BAK),
   nur die Treiberteile werden neu; dazu CONFIG.NEW = frische Fassung der
   Diskette zum Vergleich (neue Schluesselwoerter). again: nach dem
   Kopieren noch einmal (Treiber spaeterer Disketten). 0 = ok */
static int write_config(int again)
{
    static char bak[FAPI_PATHLEN];
    mk(to, dst, "CONFIG.SYS");
    mk(cs2, src, "DOS\\SYSTEM\\CONFIGEN.SYS");    /* englische Erklaerungen */
    if (!same(lang, "EN") || !exists(cs2))
        mk(cs2, src, "CONFIG.SYS");
    if (!update)
        return again ? gen_cfg(to, to, dst, 1) : gen_cfg(cs2, to, src, 0);
    if (!again) {
        mk(bak, dst, "CONFIG.BAK");
        if (exists(to) && copy_file(to, bak))
            return -1;
        mk(path, dst, "CONFIG.NEW");
        scopy(bak, path, sizeof(bak));
        if (gen_cfg(cs2, bak, src, 0))
            return -1;
        if (!exists(to))
            return gen_cfg(cs2, to, src, 0);
        return gen_cfg(to, to, src, 1);
    }
    mk(bak, dst, "CONFIG.NEW");
    if (gen_cfg(bak, bak, dst, 0))
        return -1;
    return gen_cfg(to, to, dst, 1);
}

/* WIN.INI mit [intl] zum Land, wie die Laendereinstellungen der
   Systemsteuerung (a_land in ctl_win.c); ohne die Datei gelten in der
   Oberflaeche die deutschen Vorgaben (v_intl in gui/ini.c) */
static void ini_put(unsigned h, const char *k, const char *v)
{
    wr(h, k, slen(k));
    wr(h, "=", 1);
    wr(h, v, slen(v));
    wr(h, "\r\n", 2);
}
static void ini_chr(unsigned h, const char *k, char c)
{
    static char t[2];
    t[0] = c;
    ini_put(h, k, t);
}
static void write_intl(void)
{
    static const char *const nam[] = {
        "United States", "United Kingdom", "France", "Italy", "Spain",
        "Denmark", "Norway", "Sweden", "Poland" };
    static const unsigned char cc[] = { 1, 44, 33, 39, 34, 45, 47, 46, 48 };
    static const char *const part[3] = { "MMddyyyy", "ddMMyyyy", "yyyyMMdd" };
    static char t[12];
    const struct ctry *c = ctry_tab;
    unsigned land = new_country(), h, i, k, n;
    if (!land)
        return;
    mk(path, dst, "DOS\\WIN.INI");
    if (exists(path))                   /* schon eine da: gehoert dem Nutzer */
        return;
    while (c->code != land)
        if (++c == ctry_tab + CTRY_N)
            return;
    for (i = 0; cc[i] != land; i++)
        ;
    mk(cs2, dst, "DOS");
    DosMkDir(cs2);
    h = DosCreate(path);
    if (FAPI_FAILED(h))
        return;
    wr(h, "[intl]\r\n", 8);
    ini_put(h, "sLanguage", "enu");
    ini_put(h, "sCountry", nam[i]);
    t[0] = (char)('0' + land / 10);
    t[1] = (char)('0' + land % 10);
    t[2] = 0;
    ini_put(h, "iCountry", t + (land < 10));
    ini_chr(h, "iDate", (char)('0' + c->dfmt));
    ini_chr(h, "sDate", c->dsep);
    for (i = k = 0; i < 8; i++) {       /* Trenner, wo der Buchstabe wechselt */
        n = (unsigned char)part[c->dfmt][i];
        if (i && n != (unsigned char)part[c->dfmt][i - 1])
            t[k++] = c->dsep;
        t[k++] = (char)n;
    }
    t[k] = 0;
    ini_put(h, "sShortDate", t);
    ini_put(h, "sLongDate", c->dfmt == 0 ? "dddd, MMMM dd, yyyy" :
            c->dfmt == 2 ? "yyyy MMMM d" : "dddd, d MMMM yyyy");
    ini_chr(h, "iTime", (char)('1' - c->h12));
    ini_chr(h, "iTLZero", (char)('1' - c->h12));
    ini_chr(h, "sTime", c->tsep);
    ini_put(h, "s1159", c->h12 ? "AM" : "");
    ini_put(h, "s2359", c->h12 ? "PM" : "");
    ini_chr(h, "sThousand", c->th);
    ini_chr(h, "sDecimal", c->dec);
    ini_chr(h, "iDigits", '2');
    ini_chr(h, "iLzero", '1');
    ini_put(h, "sCurrency", land == 44 ? "\xA3" : land == 48 ? "zl" : c->cur);
    ini_chr(h, "iCurrency", (char)('0' + (c->cfmt & 3)));
    ini_chr(h, "iCurrDigits", '2');
    ini_chr(h, "iNegCurr", (c->cfmt & 3) == 3 ? '8' : (c->cfmt & 3) == 1 ? '5' : '1');
    ini_chr(h, "sList", c->dec == ',' ? ';' : ',');
    ini_chr(h, "iMeasure", (char)(land == 1 ? '1' : '0'));
    DosClose(h);
}

/* AUTOEXEC.CMD der Diskette nach X:\ (bei Aktualisierung AUTOEXEC.NEW),
   ohne die Zeile "SETUP /START"; vor PROMPT kommt KEYB, wenn gerade eine
   andere als die deutsche Belegung gilt. 0 = ok */
static int write_auto(void)
{
    static char kb[8];
    unsigned hi, ho, n, i, s0;
    int r = 0;
    char *p;
    KbdGetLayout(kb);
    mk(to, dst, "AUTOEXEC.CMD");
    if (update && exists(to))
        mk(to, dst, "AUTOEXEC.NEW");
    mk(path, src, "AUTOEXEC.CMD");
    hi = DosOpen(path);
    if (FAPI_FAILED(hi))
        return -1;
    n = DosRead(hi, buf, sizeof(buf) - 1);
    DosClose(hi);
    if (FAPI_FAILED(n) || n >= sizeof(buf) - 1)
        return -1;
    ho = DosCreate(to);
    if (FAPI_FAILED(ho))
        return -1;
    for (s0 = 0; s0 < n; s0 = i) {
        i = line_end((char *)buf, s0, n);
        for (p = (char *)buf + s0; *p == ' '; p++)
            ;
        if (pre(p, "PROMPT") && kb[0] && !same(kb, "GR")) {
            r |= wr(ho, "KEYB ", 5);
            r |= wr(ho, kb, slen(kb));
            r |= wr(ho, "\r\n", 2);
        }
        if (!pre(p, "SETUP /START"))    /* Aufruf der Setup-Diskette weg */
            r |= wr(ho, (char *)buf + s0, i - s0);
    }
    DosClose(ho);
    return r;
}

/* ---- Kopieren ---- */
static void progress(const char *file)
{
    unsigned i, w;
    fill(12, A_BG);
    at(12, 4, "Kopiere ");
    at(12, 12, file);
    w = part(done_b, total_b, 60);
    for (i = 0; i < 60; i++)
        ln[i] = (char)(i < w ? 0xDB : 0xB0);
    ln[60] = 0;
    VioWrtStrAtt(15, 10, ln, A_BG);
    ns(part(done_b, total_b, 100));
    scat(nb, " %  ", sizeof(nb));
    at(15, 72, nb);
}

/* root: 1 = Dateien im Stamm auslassen (die schreiben SYS/write_config),
   skip_sys: \DOS\SYSTEM hat SYS schon kopiert */
static unsigned skip_root, skip_sys;
static unsigned cur_disk, n_files;      /* Diskette, darauf gefundene Dateien */
#define NLOST 9
static char lost[NLOST][44];            /* ausgelassene Dateien          */
static unsigned n_lost, m_lost;         /* Zahl davon, nicht gefundene   */

static void copy_page(void)
{
    static char t[3];
    screen("F3=Setup beenden");
    at(5, 4, on_cd ? "Setup kopiert die Dateien von der CD, Teil" :
                     "Setup kopiert die Dateien von Diskette");
    t[0] = (char)('0' + cur_disk);
    t[1] = '.';
    t[2] = 0;
    at(5, on_cd ? 47 : 43, t);
}

/* Zwischen den Bloecken von copy_file: F3 wirkt sofort; andere Tasten
   verfallen, sonst beantworteten sie die naechste Frage */
static int copy_key(void)
{
    while (KbdPeek())
        if (key() == K_F3 && ask_quit())
            return 1;
    return 0;
}

/* Liegt noch die Diskette im Laufwerk, von der kopiert wird? Sonst anfordern */
static void same_disk(void)
{
    if (!on_cd && (disk_id() != cur_disk || !same(id_ver, ATDOS_VER)))
        insert_disk(cur_disk);
}

static int no_media(void)               /* 1 = Quelllaufwerk leer        */
{
    static struct fapi_fsinfo mi;
    return !FAPI_FAILED(DosQFSInfo(src, &mi)) && (mi.flags & FSI_NOMEDIA);
}

static int visit(char *p, struct fapi_dirent *e, int what, int depth)
{
    const char *rel = p + 3 + slen(sub);    /* hinter "A:\" (CD: "A:\DISKn\") */
    unsigned k = 0;
    if (what == WT_LEAVE)
        return 0;
    if (on_cd && what == WT_DIR && depth == 0 && !sub[0] &&
        (pre(e->name, "DISK") || same(e->name, "ZUSATZ")))
        return 0;                       /* CD: weitere Disketten spaeter */
    to[0] = (char)('A' + dst);
    to[1] = ':';
    to[2] = '\\';
    to[3] = 0;
    scat(to, rel, sizeof(to));
    if (what == WT_DIR) {
        if (!is_dir(to))
            DosMkDir(to);
        return WT_DESCEND;
    }
    n_files++;                          /* auch die uebersprungenen      */
    if (depth == 0 && skip_root)
        return 0;
    if (depth == 0 && same(e->name, "SETUP.ID"))
        return 0;
    if (skip_sys && depth == 2 && pre(rel, "DOS\\SYSTEM\\"))
        return 0;
    progress(rel);
    for (;;) {
        int r;
        ff.mask = 1;                    /* altes schreibgeschuetztes Ziel */
        ff.attr = 0;
        DosSetFInfo(to, &ff);
        r = copy_file(p, to);
        if (r == 0)
            break;
        if (r == -8)                    /* F3 (copy_key)                 */
            leave();
        screen("EINGABE=Wiederholen  ESC=\x9A" "berspringen  F3=Setup beenden");
        at(5, 4, "Fehler beim Kopieren von");
        at(6, 6, p);
        at(8, 4, r == -7 ? "Das Ziellaufwerk ist voll." :
                 r != -1 && r != -3 ? "Das Ziellaufwerk l\x84\xE1t sich nicht beschreiben." :
                 no_media() ? (on_cd ? "Im Laufwerk liegt keine CD." :
                                       "Im Laufwerk liegt keine Diskette.") :
                              "Die Datei l\x84\xE1t sich nicht lesen.");
        k = key();
        while (k != 13 && k != 27 && (k != K_F3 || !ask_quit()))
            k = key();
        if (k == K_F3)
            leave();
        same_disk();
        copy_page();
        if (k == 27) {
            if (n_lost < NLOST)
                scopy(lost[n_lost], rel, sizeof(lost[0]));
            n_lost++;
            break;
        }
        progress(rel);
    }
    if (k != 27) {
        ff.mask = 3;
        ff.attr = e->attr & 0x06;
        ff.date = e->date;
        ff.time = e->time;
        DosSetFInfo(to, &ff);
        if (depth == 2 && pre(rel, CMD_DIR))
            cmd_moved(to);              /* bis 6.9 in \DOS: gleich weg, */
    }                                   /* der Platz reicht so wie bisher */
    done_b += e->size;
    if (copy_key())
        leave();
    return 0;
}

static void copy_disk(unsigned n)       /* Diskette n (1: Stamm und      */
{                                       /* \DOS\SYSTEM hat SYS schon)    */
    unsigned want, k, lost0 = n_lost;
    unsigned long done0 = done_b;
    skip_root = skip_sys = n == 1;
    cur_disk = n;
    disk_id();
    want = id_files;
    for (;;) {
        n_files = 0;
        mk(path, src, sub);
        copy_page();
        copy_abort = copy_key;
        walk_tree(path, visit);
        copy_abort = 0;
        /* DosFindEntry meldet einen Lesefehler im Verzeichnis wie dessen
           Ende: die Zahl der Dateien zeigt, ob alles da war (28.12.2026,
           vorher fehlten sie still) */
        if (n_files >= want)
            break;
        screen("EINGABE=Wiederholen  ESC=Ohne sie weiter  F3=Setup beenden");
        at(5, 4, on_cd ? "Die Setup-CD ist nicht vollst\x84ndig lesbar." :
                         "Die Diskette ist nicht vollst\x84ndig lesbar.");
        at(7, 4, "Dateien darauf:");
        at(7, 24, ns(want));
        at(8, 4, "davon gefunden:");
        at(8, 24, ns(n_files));
        at(10, 4, "Wiederholen kopiert sie noch einmal von vorn.");
        k = key();
        while (k != 13 && k != 27 && (k != K_F3 || !ask_quit()))
            k = key();
        if (k == K_F3)
            leave();
        if (k == 27) {
            m_lost += want - n_files;
            break;
        }
        same_disk();
        n_lost = lost0;
        done_b = done0;
    }
    sub[0] = 0;
}

/* ---- Alte Symboldateien ---- */
/* Bis 17.12.2026 lagen die Symbole der eigenen GUI-Programme als .ICO in
   \DOS (davor \DOS\GUI), seitdem stecken sie im Programm. Beim
   Aktualisieren raeumt Setup sie weg (Wunsch des Nutzers, 23.12.2026) -
   aber nur, was Byte fuer Byte von uns ist: Groesse und CRC-32 jeder
   Fassung, die tools/mkicons.py je erzeugt hat. Eigene oder geaenderte
   Symbole gleichen Namens bleiben. */
#define ICO_LEN 766
static const struct { const char *name; unsigned long crc; } old_ico[] = {
    { "CALC", 0xC249E376UL }, { "CDSPIEL", 0x1C3D928EUL },
    { "CLOCK", 0xA0147F22UL }, { "CONTROL", 0x42852225UL },
    { "CPANZ", 0xA9385E34UL }, { "CPDRUCK", 0xF6368D51UL },
    { "CPFARBE", 0x38C6B3E6UL }, { "CPKLANG", 0xD0E4936CUL },
    { "CPLAND", 0x00864712UL }, { "CPMAUS", 0xB002ACB5UL },
    { "CPSCHR", 0x4B5952B1UL }, { "CPTAST", 0xEE686C61UL },
    { "CPZEIT", 0x340B7370UL }, { "DATEIEN", 0xA5F47007UL },
    { "DOS", 0x9225F447UL }, { "FENSTER", 0x96539CC1UL },
    { "GRUPPE", 0xB82A6B51UL }, { "GRUPPE", 0x2DB22D5BUL },
    { "KLANGREC", 0x217E4CE6UL }, { "MEDIA", 0x91D6ACAEUL },
    { "NOTEPAD", 0xCA8F1AD3UL }, { "NOTIZEN", 0xCA8F1AD3UL },
    { "PROGMAN", 0xFAC9DB7DUL }, { "PROGRAMM", 0xFAC9DB7DUL },
    { "RECHNER", 0xC249E376UL }, { "STANDARD", 0x35852D8DUL },
    { "SYSINFO", 0x180FDD66UL }, { "UHR", 0xA0147F22UL },
    { "WINFILE", 0xA5F47007UL },
    { 0, 0 }
};

static unsigned long ico_crc(void)      /* CRC-32 ueber buf[0..ICO_LEN)  */
{
    unsigned long c = 0xFFFFFFFFUL;
    unsigned i, k;
    for (i = 0; i < ICO_LEN; i++) {
        c ^= buf[i];
        for (k = 0; k < 8; k++)
            c = (c & 1) ? (c >> 1) ^ 0xEDB88320UL : c >> 1;
    }
    return ~c;
}

static void old_icons(void)
{
    static const char *const dirs[2] = { "DOS\\", "DOS\\GUI\\" };
    unsigned d, i, h, n;
    for (d = 0; d < 2; d++)
        for (i = 0; old_ico[i].name; i++) {
            mk(path, dst, dirs[d]);
            scat(path, old_ico[i].name, sizeof(path));
            scat(path, ".ICO", sizeof(path));
            h = DosOpen(path);
            if (FAPI_FAILED(h))
                continue;
            n = DosRead(h, buf, ICO_LEN + 1);
            DosClose(h);
            if (n == ICO_LEN && ico_crc() == old_ico[i].crc)
                DosDelete(path);
        }
}

/* ---- Alte Programmnamen ---- */
/* Seit 24.12.2026 heissen die letzten Dateien mit deutschem Namen englisch
   (Wunsch des Nutzers). Beim Aktualisieren verschwindet die alte Fassung,
   wenn die neue da ist und die alte sicher von uns stammt: Programme am
   FX-Kopf, Klaenge und HALLO.COM an der CRC-32, HALLOW am Modulnamen.
   Die Eintraege in den INI-Dateien stellt PROGMAN um (ren_ini). */
static const struct { const char *from, *to; unsigned long crc; } old_nam[] = {
    { "DOS\\DRUCKMAN.EXE", "DOS\\PRINTMAN.EXE", 0 },
    { "DOS\\KLANGREC.EXE", "DOS\\SOUNDREC.EXE", 0 },
    { "DOS\\CDSPIEL.EXE", "DOS\\CDPLAYER.EXE", 0 },
    { "DOS\\MEDIA.EXE", "DOS\\PLAYER.EXE", 0 },    /* 6.10: ersetzt      */
    { "DOS\\SCHONER.SCR", "DOS\\ATSAVER.SCR", 0 },
    { "DOS\\GLOCKE.WAV", "DOS\\BELL.WAV", 0xB849CA36UL },
    { "DOS\\HINWEIS.WAV", "DOS\\NOTICE.WAV", 0x2F3EAE95UL },
    { "DOS\\STOPP.WAV", "DOS\\STOP.WAV", 0x0CC1D6E6UL },
    { "DOS\\FRAGE.WAV", "DOS\\QUESTION.WAV", 0x4F97D158UL },
    { "DOS\\STERN.WAV", "DOS\\STAR.WAV", 0x8B8743DBUL },
    { "DOS\\ATENDE.WAV", "DOS\\ATEND.WAV", 0x379D77FFUL },
    { "DEMO\\GRAFIK.EXE", "DEMO\\GRAPHICS.EXE", 0 },
    { "DEMO\\FARBEN.EXE", "DEMO\\COLORS.EXE", 0 },
    { "DEMO\\MAUSTEST.EXE", "DEMO\\MOUSETST.EXE", 0 },
    { "DEMO\\HALLOW.EXE", "DEMO\\HELLOW.EXE", 0 },
    { "DEMO\\HALLO.COM", "DEMO\\HELLO.COM", 0xF7957D86UL },
    { "DEMO\\KLANG.WAV", "DEMO\\SOUND.WAV", 0x337F355AUL },
    /* seit 17.12.2026 (6.7) EXT; IFS=EXT2.IFS nimmt der Kernel als EXT.IFS */
    { "DOS\\SYSTEM\\EXT2.IFS", "DOS\\SYSTEM\\EXT.IFS", 0 },
    { "DOS\\SYSTEM\\UEXT2.EXE", "DOS\\SYSTEM\\UEXT.EXE", 0 },
    { 0, 0, 0 }
};

static unsigned is_ours(unsigned h, unsigned long crc)
{
    unsigned long c = 0xFFFFFFFFUL;
    unsigned i, k, n, r;
    n = DosRead(h, buf, 16384);
    if (FAPI_FAILED(n))
        return 0;
    if (crc) {
        while (n) {
            for (i = 0; i < n; i++) {
                c ^= buf[i];
                for (k = 0; k < 8; k++)
                    c = (c & 1) ? (c >> 1) ^ 0xEDB88320UL : c >> 1;
            }
            n = DosRead(h, buf, 16384);
            if (FAPI_FAILED(n))
                return 0;
        }
        return ~c == crc;
    }
    if (n < 0x40 || buf[0] != 'M' || buf[1] != 'Z')
        return 0;
    k = buf[0x3C] | ((unsigned)buf[0x3D] << 8);
    if (buf[0x3E] || buf[0x3F] || k > 16384 - 0x40 || k + 0x40 > n)
        return 0;
    if (buf[k] == 'C' && buf[k + 1] == 'H')
        return 1;                       /* FX-Kopf (include/fx.h)        */
    if (buf[k] != 'N' || buf[k + 1] != 'E')
        return 0;
    r = k + (buf[k + 0x26] | ((unsigned)buf[k + 0x27] << 8));
    if (r < k || r + 7 > n || buf[r] != 6)
        return 0;
    for (i = 0; i < 6; i++)
        if (buf[r + 1 + i] != "HALLOW"[i])
            return 0;
    return 1;
}

static void old_names(void)
{
    unsigned i, h, ok;
    for (i = 0; old_nam[i].from; i++) {
        mk(path, dst, old_nam[i].to);
        h = DosOpen(path);
        if (FAPI_FAILED(h))
            continue;
        DosClose(h);
        mk(path, dst, old_nam[i].from);
        h = DosOpen(path);
        if (FAPI_FAILED(h))
            continue;
        ok = is_ours(h, old_nam[i].crc);
        DosClose(h);
        if (ok)
            DosDelete(path);
    }
}

/* ---- Umzug nach \DOS\COMMAND (6.10) ----
   Nach dem Kopieren stellt SETUP die Dateien des Nutzers um: feste Pfade
   \DOS\NAME[.EXE] auf Programme, die jetzt in \DOS\COMMAND liegen, und
   (path = 1) eine eigene PATH-Zeile, die \DOS nennt, bekommt \DOS\COMMAND
   davor. Alles andere bleibt Zeichen fuer Zeichen. */
static int at_moved(const char *l)      /* l = "\DOS\NAME...": umgezogen? */
{
    static char n[13];
    unsigned k, dot = 0;
    char c;
    for (k = 0; (c = l[5 + k]) > ' ' && c != '\\' && c != '/' && c != '|' && c != '"' && c != ',' &&
                c != ';' && c != '<' && c != '>' && c != '&' && c != ')' && c != '%'; k++) {
        if (k == 12)
            return 0;
        dot |= c == '.';
        n[k] = c;
    }
    if (!k || c == '\\')
        return 0;
    n[k] = 0;
    mk(path, dst, CMD_DIR);
    scat(path, n, sizeof(path));
    if (!dot)
        scat(path, ".EXE", sizeof(path));
    if (!exists(path))
        return 0;
    mk(path, dst, "DOS\\");                /* liegt dort noch etwas Fremdes */
    scat(path, n, sizeof(path));
    if (!dot)
        scat(path, ".EXE", sizeof(path));
    return !exists(path);
}

/* PATH-Zeile l..e ohne \DOS\COMMAND: Stelle des Teils "[X:]\DOS", sonst 0 */
static char *path_dos(char *l, char *e)
{
    char *p, *q, *hit = 0;
    while (*l == ' ' || *l == '\t' || *l == '@')
        l++;
    if (pre(l, "SET "))
        l = skip(l + 4);
    if (!pre(l, "PATH") || (l[4] != '=' && l[4] != ' '))
        return 0;
    for (p = l + 5; p < e; p = q + 1) {
        while (p < e && (*p == ' ' || *p == '='))
            p++;
        for (q = p; q < e && *q != ';' && *q >= ' '; q++)
            if (pre(q, "\\DOS\\COMMAND"))
                return 0;
        l = p + (p[1] == ':' ? 2 : 0);
        if (!hit && pre(l, "\\DOS") && (l + 4 == q || (l[4] == '\\' && l + 5 == q)))
            hit = p;
    }
    return hit;
}

/* 1 = geaendert, 0 = nichts zu tun, -1 = Fehler (Datei bleibt, wie sie ist);
   bak: Name der Sicherung im Stamm oder 0 */
static int fix_file(const char *name, const char *bak, int path1)
{
    static char t[FAPI_PATHLEN];        /* Datei: to, Sicherung: cs2     */
    unsigned long pos = 0;
    unsigned hi, ho, n, i, e, from, cnt = 0;
    char *p, c;
    int r = 0;
    mk(to, dst, name);
    hi = DosOpen(to);
    if (FAPI_FAILED(hi))
        return 0;
    mk(t, dst, "DOS\\SYSTEM\\SETUP.TMP");
    ho = DosCreate(t);
    if (FAPI_FAILED(ho)) {
        DosClose(hi);
        return -1;
    }
    while (!r) {
        if (DosSeek(hi, &pos) || FAPI_FAILED(n = DosRead(hi, tb, sizeof(tb) - 1))) {
            r = -1;
            break;
        }
        if (!n)
            break;
        if (n == sizeof(tb) - 1) {      /* nur ganze Zeilen              */
            for (i = n; i && tb[i - 1] != '\n'; i--)
                ;
            if (i)
                n = i;
        }
        tb[n] = 0;
        pos += n;
        for (i = from = 0; i < n; i = e) {
            e = line_end(tb, i, n);
            if (path1 && (p = path_dos(tb + i, tb + e)) != 0) {
                r |= wr(ho, tb + from, (unsigned)(p - tb) - from);
                if (p[1] == ':')
                    r |= wr(ho, p, 2);
                r |= wr(ho, "\\DOS\\COMMAND;", 13);
                from = (unsigned)(p - tb);
                cnt++;
                continue;
            }
            for (; i < e; i++) {
                if (!pre(tb + i, "\\DOS\\"))
                    continue;
                c = i > 1 && tb[i - 1] == ':' ? up(tb[i - 2]) : 'C';
                if ((c != 'C' && c != (char)('A' + dst)) || !at_moved(tb + i))
                    continue;           /* anderes Laufwerk: nicht unsers */
                r |= wr(ho, tb + from, i + 5 - from);
                r |= wr(ho, "COMMAND\\", 8);
                from = i + 5;
                cnt++;
            }
        }
        r |= wr(ho, tb + from, n - from);
    }
    DosClose(hi);
    if (FAPI_FAILED(DosClose(ho)))
        r = -1;
    if (!r && cnt && bak) {
        mk(cs2, dst, bak);
        r = copy_file(to, cs2) ? -1 : 0;
    }
    if (r || !cnt) {
        DosDelete(t);
        return r;
    }
    ff.mask = 1;
    ff.attr = 0;
    DosSetFInfo(to, &ff);
    if (FAPI_FAILED(DosDelete(to)) || DosMove(t, to))
        return -1;
    return 1;
}

static int fix_paths(void)
{
    int r = fix_file("CONFIG.SYS", 0, 1);       /* CONFIG.BAK gibt es schon */
    r |= fix_file("AUTOEXEC.CMD", "AUTOEXEC.BAK", 1);
    fix_file("DOS\\ATPROG.INI", 0, 0);  /* Programm-Manager              */
    return r < 0;
}

static void insert_disk(unsigned n)
{
    static const char w_num[] = "Im Laufwerk liegt die Setup-Diskette";
    static const char w_ver[] = "Diese Setup-Diskette geh\x94rt zu einer anderen Version:";
    static char t[4], dn[3] = "A:", is[2];
    const char *why = 0;
    unsigned got = 0;
    t[0] = (char)('0' + n);
    t[1] = 0;
    if (on_cd) {                        /* CD: \DISKn, kein Wechsel     */
        scopy(sub, "DISK", sizeof(sub));
        scat(sub, t, sizeof(sub));
        scat(sub, "\\", sizeof(sub));
        if (disk_id() == n)
            return;
        sub[0] = 0;
        msg("Auf der Setup-CD fehlt ein Teil - ist es die richtige CD?");
        leave();
    }
    for (;;) {
        screen("EINGABE=Weiter  F3=Setup beenden");
        at(5, 4, "Legen Sie die Diskette");
        at(7, 8, "AT-DOS 6 Setup-Diskette");
        at(7, 32, t);
        at(9, 4, "in Laufwerk");
        dn[0] = (char)('A' + src);
        at(9, 16, dn);
        at(9, 19, "ein und dr\x81" "cken Sie die EINGABETASTE.");
        if (why)
            VioWrtStrAtt(12, 4, why, A_HI);
        if (why == w_num) {
            is[0] = (char)('0' + got);
            VioWrtStrAtt(12, 5 + slen(why), is, A_HI);
        }
        if (why == w_ver && id_ver[0])
            VioWrtStrAtt(12, 5 + slen(why), id_ver, A_HI);
        wait_enter();
        got = disk_id();
        if (got == n && same(id_ver, ATDOS_VER))
            return;
        why = no_media() ? "Im Laufwerk liegt keine Diskette." :
              !got ? "Das ist keine Setup-Diskette von AT-DOS, oder sie ist nicht lesbar." :
              !same(id_ver, ATDOS_VER) ? w_ver : w_num;
    }
}

static const char *late_found;

static void show_list(int r)            /* hw_list auf zwei Zeilen      */
{
    static char t[73];
    unsigned i, c;
    if (!hw_list[0]) {
        at(r, 6, "(nichts Besonderes - nur Standardger\x84te)");
        return;
    }
    for (i = 0; hw_list[i] && r < (int)rows - 2; r++) {
        c = 0;
        while (hw_list[i + c] && c < 72)
            c++;
        if (hw_list[i + c])             /* am Komma umbrechen           */
            while (c > 1 && hw_list[i + c - 1] != ' ')
                c--;
        scopy(t, hw_list + i, c + 1);
        at(r, 6, t);
        i += c;
    }
}

/* ---- Neue Treiber gleich laden (6.9, 30.12.2026) ----
   Nach gen_cfg: was in der neuen CONFIG.SYS (to) aktiv steht, in der alten
   nicht (hw[].st), kommt sofort dazu, wie DEVLOAD und in der Reihenfolge
   des Kernels (BASEDEV= zuerst). TCPIP.SYS, USBD.SYS und die anderen, die
   auf eine Karte warten, auch dann, wenn ihre Zeile schon da war. */
#define LN_REST   2                     /* Neustart noetig               */
#define LN_DRIVES 4                     /* neue Laufwerke                */
#define H_BACK    16                    /* Tontreiber, macht Platz       */
static unsigned ln_net;                 /* TCPIP.SYS eben geladen        */

/* aktive Treiberzeile ab buf[i]? -> Eintrag in hw[] und Anfang *s, sonst 0 */
static struct hwe *act_line(unsigned i, unsigned *s)
{
    static char nm[16];
    while (buf[i] == ' ' || buf[i] == '\t')
        i++;
    *s = i;
    return !pre((char *)buf + i, "REM ") && cfg_drv((char *)buf + i, nm) ? hw_find(nm) : 0;
}

static unsigned long drv_drives(void)   /* Laufwerke aller Treiber ab D: */
{
    unsigned long m = 0;
    unsigned i;
    for (i = 0; DosDrvInfo(i, &dv) == 0; i++)
        if (dv.kind == 1)
            m |= dv.drives;
    return m & ~7UL;
}

/* Tontreiber x: nur einer kann gemeldet sein. Steht der geladene weiter
   hinten (SB16.SYS), macht er Platz wie beim naechsten Start; er kommt
   an seiner Zeile wieder dran, falls x seine Karte nicht findet. n, i:
   Laenge und Zeile von x in buf. 0 = x laden */
static int snd_swap(unsigned i, unsigned n)
{
    struct hwe *e = snd_loaded();
    unsigned s;
    if (!e)
        return 0;
    for (; i < n; i = line_end((char *)buf, i, n))
        if (act_line(i, &s) == e) {
            if (FAPI_FAILED(DosUnloadDriver(e->name)))
                return LN_REST;
            e->fl |= H_BACK;
            return 0;
        }
    puts(e->name);
    puts(" bedient schon eine Soundkarte, mehr als einen Tontreiber gibt es nicht.\r\n");
    return 1;
}

static int load_line(unsigned i, unsigned n)    /* eine Zeile von buf    */
{
    static char l[FAPI_ARGLEN];
    static const char *const dirs[2] = { "DOS\\SYSTEM\\", "DOS\\" };
    const char *p = (char *)buf + i;
    unsigned k, j, full = 0, ifs = pre(p, "IFS="), r;
    unsigned long old = drv_drives();
    for (k = 0; i + k < n && (unsigned char)p[k] >= ' '; k++)
        putc(p[k]);
    puts("\r\n");
    while (*p != '=')
        p++;
    for (p++; *p == ' '; p++)
        ;
    if (*p == '/')                      /* DEVICEHIGH /L:...             */
        return LN_REST;
    for (k = 0; (unsigned char)p[k] > ' '; k++)
        if (p[k] == ':' || p[k] == '\\')
            full = 1;
    for (r = 0; r < 2; r++) {
        l[0] = 0;
        if (!full)
            mk(l, dst, dirs[r]);
        j = slen(l);
        scopy(l + j, p, k + 1 < sizeof(l) - j ? k + 1 : sizeof(l) - j);
        if (full || exists(l))
            break;
    }
    for (j = slen(l); (unsigned char)p[k] >= ' ' && j < sizeof(l) - 1; )
        l[j++] = p[k++];
    l[j] = 0;
    r = DosLoadDriver(l, ifs ? DRVL_IFS : 0);
    if (r == FAPI_ERR_EXIST)
        return 0;
    if (FAPI_FAILED(r))
        return LN_REST;
    if (ifs || DosDrvInfo(r, &dv) || !dv.drives)
        return 0;
    puts("  Neue Laufwerke:");
    for (k = 0; k < 26; k++)
        if (dv.drives & (1UL << k)) {
            putc(' ');
            putc((char)('A' + k));
            putc(':');
        }
    puts("\r\n");
    if (old)                            /* neue Platten kommen dann vor  */
        puts("  Beim n\x84" "chsten Start k\x94nnen sich Laufwerksbuchstaben \x84ndern.\r\n");
    return LN_DRIVES;
}

/* Dienst hinter dem Netz, beim Start ohne Karte gleich wieder zu
   Ende; laeuft er noch, geht der zweite von selbst */
static void start_nb(unsigned n)
{
    static char c[FAPI_PATHLEN];
    unsigned i, k;
    for (i = 0; i < n; i = line_end((char *)buf, i, n))
        if (!pre((char *)buf + i, "REM ") && has_nb((char *)buf + i))
            break;
    mk(c, dst, CMD_DIR "NETBIOS.EXE");
    if (i >= n || !exists(c))
        return;
    k = DosOpen("NUL");                 /* Ausgaben des Dienstes         */
    if (!FAPI_FAILED(k)) {
        DosDup2(k, 1);
        DosDup2(k, 2);
        DosClose(k);
    }
    DosExecPgm(c, EXEC_DETACH);
    DosDup2(0xFFFF, 1);
    DosDup2(0xFFFF, 2);
}

/* -> LN_REST | LN_DRIVES */
static int load_new(void)
{
    unsigned h, n, i, s, pass, net = 0, usb = 0, bad;
    int r = 0, k;
    struct hwe *x;
    h = DosOpen(to);
    if (FAPI_FAILED(h))
        return LN_REST;
    n = DosRead(h, buf, sizeof(buf) - 1);
    bad = DosBufReset(h);               /* erst auf die Platte: haengt   */
    DosClose(h);                        /* ein Treiber, bleibt die Datei */
    if (FAPI_FAILED(n) || FAPI_FAILED(bad))
        return LN_REST;
    buf[n] = 0;
    for (i = 0; i < n; i = line_end((char *)buf, i, n))
        if ((x = act_line(i, &s)) != 0 && x->st != 2) {
            net |= x->cls == C_NETZ;
            usb |= x->cls == C_USB;
        }
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < n; i = line_end((char *)buf, i, n)) {
            x = act_line(i, &s);
            if (!x || pre((char *)buf + s, "BASEDEV=") == (int)pass)
                continue;
            if (x->st == 2 && !(x->fl & H_BACK) &&
                !(net && x->erk == E_NETZ) && !(usb && x->erk == E_USB))
                continue;
            if (drv_loaded(x->name))
                continue;
            if (x->cls == C_CPU) {      /* EMU387: nur beim Start        */
                r |= LN_REST;
                continue;
            }
            if (x->cls == C_TON) {
                if ((x->fl & H_BACK) && snd_loaded())
                    continue;
                k = x->fl & H_BACK ? 0 : snd_swap(i, n);
                if (k) {
                    r |= k & LN_REST;
                    continue;
                }
            }
            k = load_line(s, n);
            if (!(x->fl & H_BACK))
                r |= k;
            if (!(k & LN_REST) && same(x->name, "TCPIP.SYS"))
                ln_net = 1;
        }
    if (net)                            /* TCPIP.SYS nimmt eine weitere  */
        start_nb(n);                    /* Karte von selbst (link_tell)  */
    return r;
}

/* SETUP /HW /NEU Treiber ... (von NEWHW.EXE beim Start, ohne Dialog): nur
   diese Treiber dazu, sonst bleibt die Datei, wie sie ist; danach laden.
   1 = Fehler, sonst LN_REST | LN_DRIVES */
static int neu_main(void)
{
    static char bak[FAPI_PATHLEN];
    struct hwe *x;
    static char w[16];
    char *a;
    unsigned any = 0;
    dst = src;
    if (!hw_read(dst))
        return 1;
    pci_scan();
    for (a = skip(args); *a; a = skip(next_word(a))) {
        hw_word(a, w, sizeof(w));
        if (a[0] == '/' || (x = hw_find(w)) == 0)
            continue;
        x->fl |= H_HIT;
        any = 1;
        if (x->cls == C_USB && !drv_loaded("USBD.SYS"))
            found_usb = 1;
        if (x->cls == C_NETZ && !drv_loaded("TCPIP.SYS"))
            found_net = 1;
    }
    mk(to, dst, "CONFIG.SYS");
    mk(bak, dst, "CONFIG.BAK");
    if (!any || copy_file(to, bak))
        return 1;
    if (gen_cfg(bak, to, dst, 1) || !n_marks) {
        copy_file(bak, to);             /* nie eine halbe Datei lassen  */
        return 1;
    }
    return load_new();
}

/* TCPIP.SYS kam erst nach der AUTOEXEC.CMD: deren Zeilen "HOSTNAME /LOAD"
   und "FIREWALL /LOAD" liefen ins Leere, also noch einmal - sonst stuende
   das Netz bis zum naechsten Start ohne die eigenen Regeln da */
static void net_auto(void)
{
    static char c[FAPI_ARGLEN];
    unsigned h, n, i, k, j;
    mk(path, dst, "AUTOEXEC.CMD");
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        return;
    n = DosRead(h, buf, sizeof(buf) - 1);
    DosClose(h);
    if (FAPI_FAILED(n))
        return;
    buf[n] = 0;
    for (i = 0; i < n; i = line_end((char *)buf, i, n)) {
        for (k = i; buf[k] == ' ' || buf[k] == '@'; k++)
            ;
        if (!pre((char *)buf + k, "HOSTNAME /LOAD") && !pre((char *)buf + k, "FIREWALL /LOAD"))
            continue;
        mk(c, dst, "CMD.EXE /C ");
        for (j = slen(c); buf[k] >= ' ' && j < sizeof(c) - 1; )
            c[j++] = (char)buf[k++];
        c[j] = 0;
        DosExecPgm(c, EXEC_SYNC);
    }
}

/* SETUP /HW: auf dem eingerichteten System neu suchen */
static void hw_main(void)
{
    static char bak[FAPI_PATHLEN];
    unsigned k;
    dst = src;
    k = VioSetMode(1);
    if (!FAPI_FAILED(k) && k >= 25)
        rows = k;
    if (!hw_read(dst)) {
        msg("\\DOS\\SYSTEM\\HW.LST fehlt - Setup kann die Hardware nicht suchen.");
        leave();
    }
    detect();
    log_read();
    isa_probe(dst);
    hw_names();
    screen("EINGABE=CONFIG.SYS schreiben  F3=Abbrechen");
    at(4, 4, "Gefundene Treiber:");
    show_list(5);
    at(9, 4, "Setup schreibt die Treiberteile der CONFIG.SYS neu (zwischen");
    at(10, 4, "REM @TREIBER und REM @ENDE@); alles andere bleibt. Die bisherige");
    at(11, 4, "Fassung hei\xE1t danach CONFIG.BAK.");
    if (bad_note[0]) {
        at(13, 4, "Beim letzten Lauf hing:");
        at(13, 28, bad_note);
        at(14, 4, "Er bleibt aus (\\DOS\\SYSTEM\\SETUPHW.LOG l\x94schen = neu versuchen).");
    }
    wait_enter();
    mk(to, dst, "CONFIG.SYS");
    mk(bak, dst, "CONFIG.BAK");
    k = copy_file(to, bak) != 0;
    if (k || gen_cfg(bak, to, dst, 1)) {
        if (!k)
            copy_file(bak, to);         /* nie eine halbe Datei lassen  */
        msg("CONFIG.SYS konnte nicht geschrieben werden.");
        leave();
    }
    quit_rc = 0;
    if (!n_marks) {
        screen("EINGABE=Weiter");
        at(5, 4, "\\DOS\\CONFIG.TXT fehlt oder ist zu gro\xE1 - die CONFIG.SYS bleibt");
        at(6, 4, "unver\x84ndert.");
        wait_enter();
        leave();
    }
    VioSetMode(0);                      /* Meldungen der Treiber zeigen  */
    puts("CONFIG.SYS ist neu geschrieben (vorher: CONFIG.BAK).\r\n");
    k = load_new();
    if (ln_net)
        net_auto();
    if (!(k & LN_REST)) {
        puts("Alle Treiber sind geladen, ein Neustart ist nicht n\x94tig.\r\n");
        return;
    }
    puts("Nicht alles l\x84\xE1t sich im Betrieb laden. Jetzt neu starten (J/N)? ");
    do {
        k = key();
    } while (k != 'J' && k != 'Y' && k != 'N' && k != 27);
    puts(k == 'N' || k == 27 ? "N\r\n" : "J\r\n");
    if (k != 'N' && k != 27)
        DosShutdown(1);
}

/* ---- Disketten oder CD ---- */
/* Setup-CD in einem CD-Laufwerk suchen: src, ndisk und kb_all gelten danach
   fuer die CD. Die Version muss zur Diskette passen (Bezeichnung
   "ATDOS_6_7", build.sh) - sonst kaeme z. B. ein System fuer den 386 auf
   einen 286. Ergebnis CD_*, ohne CD_OK bleibt alles, wie es war */
enum { CD_NODRV, CD_NONE, CD_OTHER, CD_OK };
static int find_cd(void)
{
    static struct fapi_label lb;
    static char want[] = "ATDOS_" ATDOS_VER;
    unsigned d, i, old = src;
    int r = CD_NODRV;
    for (i = 0; want[i]; i++)
        if (want[i] == '.')
            want[i] = '_';
    for (d = 2; d < 26; d++) {
        if (DosQFSInfo(d, &fi) || fi.bsize != 2048)
            continue;
        if (r == CD_NODRV)
            r = CD_NONE;
        if (fi.flags & FSI_NOMEDIA)
            continue;
        src = d;
        if (disk_id() != 1)
            continue;
        mk(path, src, "DISK2\\SETUP.ID");
        if (exists(path)) {
            lb.label[0] = 0;
            if (!DosLabel(d, &lb, 0) && same_full(lb.label, want))
                return CD_OK;
            r = CD_OTHER;
        }
    }
    src = old;
    disk_id();
    return r;
}

static void ask_medium(void)
{
    static const char *const m_txt[2] = {
        "Von den Setup-Disketten",
        "Von der Setup-CD (ohne Diskettenwechsel)"
    };
    unsigned sel, i, k, fd = src;
    int r = find_cd();
    sel = r == CD_OK;                   /* CD liegt schon ein: Vorgabe  */
    src = fd;
    for (;;) {
        screen("EINGABE=Weiter  F3=Setup beenden");
        at(5, 4, "Von welchem Medium soll Setup AT-DOS einrichten?");
        at(7, 4, "Mit den Pfeiltasten markieren, mit der EINGABETASTE best\x84tigen.");
        at(12, 4, r == CD_OK ? "Die Setup-CD liegt im Laufwerk." :
                  r == CD_OTHER ? "Die CD im Laufwerk geh\x94rt zu einer anderen Version von AT-DOS." :
                  r == CD_NONE ? "Es liegt noch keine Setup-CD im CD-Laufwerk." :
                                 "Setup hat kein CD-Laufwerk gefunden.");
        do {
            for (i = 0; i < 2; i++)
                VioWrtStrAtt(9 + i, 6, m_txt[i], i == sel ? A_BAR : A_BG);
            k = key();
            if (k == K_F3)
                leave();
            if (k == K_UP || k == K_DOWN)
                sel = !sel;
        } while (k != 13);
        if (!sel) {
            disk_id();                  /* Zahlen der Diskette          */
            return;
        }
        r = find_cd();                  /* neu lesen: CD eben eingelegt */
        if (r == CD_OK) {
            on_cd = from_fd = 1;
            return;
        }
        if (r != CD_NODRV) {
            screen("EINGABE=Weiter  ESC=Zur\x81" "ck  F3=Setup beenden");
            at(5, 4, "Legen Sie die Setup-CD in das CD-Laufwerk und dr\x81" "cken Sie die");
            at(6, 4, "EINGABETASTE. Die Diskette 1 bleibt in ihrem Laufwerk.");
            if (r == CD_OTHER)
                at(8, 4, "Die CD im Laufwerk geh\x94rt zu einer anderen Version von AT-DOS.");
            while ((k = key()) != 13 && k != 27)
                if (k == K_F3)
                    leave();
            r = find_cd();
            if (r == CD_OK && k == 13) {
                on_cd = from_fd = 1;
                return;
            }
            src = fd;
        }
    }
}

/* Am Ende: was beim Kopieren uebersprungen wurde */
static void lost_page(void)
{
    unsigned i;
    screen("EINGABE=Weiter");
    at(4, 4, "Diese Dateien fehlen, weil sie sich nicht kopieren lie\xE1" "en:");
    for (i = 0; i < n_lost && i < NLOST; i++)
        at(6 + i, 6, lost[i]);
    if (n_lost > NLOST) {
        at(6 + i, 6, "weitere:");
        at(6 + i++, 15, ns(n_lost - NLOST));
    }
    if (m_lost) {
        at(6 + i, 6, "nicht gefundene Dateien:");
        at(6 + i++, 31, ns(m_lost));
    }
    at(7 + i, 4, "Rufen Sie SETUP mit guten Disketten erneut auf, um sie nachzuholen.");
    while (key() != 13)
        ;
}

void main(void)
{
    char *a;
    unsigned k, nd;
    unsigned long fr;
    static unsigned long fb[2];         /* Bytes (hoechstens 4 GB), KB   */

    DosGetArgs(args);
    for (a = skip(args); *a; a = skip(next_word(a))) {
        if (a[0] == '/' && a[1] == '?') {
            puts("Richtet AT-DOS von den Setup-Disketten auf der Festplatte ein.\r\n\r\n"
                 "SETUP [Quelle:]\r\n"
                 "SETUP /HW\r\n\r\n"
                 "  Quelle  Laufwerk mit der Setup-Diskette 1 (Vorgabe: Startlaufwerk)\r\n"
                 "  /HW     Hardware neu suchen (nach einem Kartentausch) und die\r\n"
                 "          Treiberteile der CONFIG.SYS neu schreiben und laden\r\n");
            return;
        }
        if (a[0] == '/' && pre(a, "/START"))
            start_mode = 1;
        else if (a[0] == '/' && pre(a, "/HW"))
            hw_mode = 1;
        else if (a[0] == '/' && pre(a, "/NEU"))
            neu_mode = 1;
        else if (a[1] == ':')
            src = (unsigned)(up(a[0]) - 'A');
    }
    if (src == 0xFFFF) {
        src = 0;
        if (!FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) && cs[1] == ':')
            src = (unsigned)(up(cs[0]) - 'A');
    }
    if (neu_mode)
        DosExit(neu_main());
    if (hw_mode) {
        hw_main();
        return;
    }
    if (disk_id() != 1) {
        puts("SETUP l\x84uft nur von der AT-DOS-Setup-Diskette 1 (SETUP.ID fehlt).\r\n");
        DosExit(1);
    }
    mk(path, src, "DISK2\\SETUP.ID");
    on_cd = exists(path);
    if (FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) || cs[1] != ':')
        cs[0] = cs[1] = 0;
    from_fd = on_cd && (cs[0] == 'A' || cs[0] == 'B');   /* A:, SETUP D: */
    if (FAPI_FAILED(DosGetEnv("LANG", lang, sizeof(lang))))
        lang[0] = 0;
    k = VioSetMode(1);
    if (!FAPI_FAILED(k) && k >= 25)
        rows = k;
    if (!lang[0])
        ask_lang(args);

    screen(start_mode ? "EINGABE=Weiter  F3=Zur Eingabeaufforderung"
                      : "EINGABE=Weiter  F3=Setup beenden");
    at(4, 4, "Willkommen bei AT-DOS!");
    at(6, 4, "Setup richtet AT-DOS 6 auf der Festplatte Ihres Computers ein. Ist");
    at(7, 4, "schon ein AT-DOS darauf, k\x94nnen Sie es aktualisieren oder neu");
    at(8, 4, "einrichten.");
    if (on_cd) {
        at(10, 4, "Alle Dateien liegen auf der Setup-CD. Mit F3 kommen Sie zur");
        at(11, 4, "Eingabeaufforderung (FDISK, FORMAT, CHKDSK, EDIT, ...).");
    } else {
        at(10, 4, "Sie brauchen alle   Setup-Disketten oder Diskette 1 und die Setup-");
        {
            static char nd[2];
            nd[0] = (char)('0' + ndisk);    /* Zahl aus SETUP.ID          */
            at(10, 22, nd);
        }
        at(11, 4, "CD. Diskette 1 ist zugleich eine Notfalldiskette: mit F3 kommen Sie");
        at(12, 4, "zur Eingabeaufforderung (FDISK, FORMAT, CHKDSK, EDIT, ...).");
    }
    at(14, 4, "Weiter mit der EINGABETASTE.");
    wait_enter();

    hw_read(src);
    detect();                           /* vor find_target: VirtIO-Platte */
    isa_disks(src);
    if (!on_cd && src < 2)              /* erst jetzt: CD an PCI-Karte  */
        ask_medium();
    /* HPFS.IFS von Diskette 1: HPFS-Partitionen aus FDISK formatieren
       (UHPFS) und darauf einrichten oder aktualisieren */
    if (!drv_loaded("HPFS.IFS")) {
        mk(path, src, "DOS\\SYSTEM\\HPFS.IFS");
        if (exists(path))               /* Notstart (F5): ohne CONFIG.SYS */
            DosLoadDriver(path, DRVL_IFS);
    }
    if (has_linux())                    /* ext-Partition: EXT.IFS laden */
        ext_load();
    cd_menu();
    find_target();
    if (nhw) {
        log_read();
        isa_probe(src);
    }
    hw_names();
    mk(path, dst, "ATDOS.SYS");
    had = exists(path);                 /* nach FORMAT nicht mehr        */
    neu = neu && had;
    update = had && !neu;
    if (neu)
        bak_dir();
    fb[1] = 0;
    DosFreeSpaceKB(dst, fb);
    fr = fb[1];
    if (!had && fr < kb_all + 64) {
        screen("F3=Setup beenden");
        at(5, 4, "Auf dem Ziellaufwerk ist nicht genug Platz frei.");
        at(7, 4, "Ben\x94tigt (KB):");
        at(7, 20, ns(kb_all + 64));
        at(8, 4, "Frei (KB):");
        at(8, 20, ns(fr));
        while (key() != K_F3)
            ;
        leave();
    }
    /* ReelMagic auf der Platte: der Treiber muss zum neuen Kernel passen */
    if (had && has_addons())
        addons = addons_for(" /KEEP", 0) ? 0 : 2;
    do {
        screen(has_addons() ? "EINGABE=Weiter  F3=Setup beenden"
                            : "EINGABE=Einrichten  F3=Setup beenden");
        at(5, 4, "Setup ist bereit:");
        mk(path, dst, "");
        path[2] = 0;
        at(7, 6, "Ziellaufwerk:");
        at(7, 21, path);
        mk(path, dst, bdir);
        at(7, 24, "(");
        at(7, 25, fi.fsname);
        at(7, 25 + slen(fi.fsname), ",");
        at(7, 27 + slen(fi.fsname), ns(fr >> 10));
        at(7, 27 + slen(fi.fsname) + slen(nb), " MB frei)");
        at(8, 6, update ? "Vorhandenes AT-DOS wird aktualisiert: in CONFIG.SYS bleibt alles"
                        : "AT-DOS wird neu eingerichtet.");
        if (neu) {
            static const char t[] = "Bisherige Einstellungen kommen nach";
            at(9, 6, t);
            at(9, 7 + slen(t), path + 2);
        }
        if (update)
            at(9, 6, "Eigene, nur die Treiber werden neu (alte Fassung CONFIG.BAK).");
        at(11, 4, "CONFIG.SYS bekommt nur die Treiber, die ein Ger\x84t gefunden haben");
        at(12, 4, "(alle mit Erkl\x84rung in \\DOS\\CONFIG.TXT). Erkannt:");
        show_list(13);
        if (bad_note[0]) {
            at(21, 4, "Beim letzten Lauf hing");
            at(21, 27, bad_note);
            at(21, 28 + slen(bad_note), "- diesmal ausgelassen.");
        }
        if (want_hpfs)                  /* Auswahl: danach umwandeln    */
            at(17, 4, "Danach wandelt Setup das Laufwerk in HPFS um (CONVERT).");
        if (addons)
            at(18, 4, addons == 2 ? "ReelMagic ist schon da und wird mit aktualisiert."
                                  : "Dazu kommen die ausgew\x84hlten Zusatz-Tools.");
    } while (!ready_menu());
    mbr_check();

    quit_rc = 1;
    screen("");
    at(5, 4, "Setup schreibt CONFIG.SYS und AUTOEXEC.CMD und \x81" "bertr\x84gt das System ...");
    if (neu && bak_all()) {
        msg("Die bisherigen Einstellungen lie\xE1" "en sich nicht alle sichern.");
        leave();
    }
    if (write_config(0) || write_auto()) {
        msg("CONFIG.SYS/AUTOEXEC.CMD konnten nicht geschrieben werden.");
        leave();
    }
    write_intl();
    {
        static char sa[16];
        sa[0] = (char)('A' + src);
        sa[1] = ':';
        sa[2] = ' ';
        sa[3] = (char)('A' + dst);
        sa[4] = ':';
        sa[5] = 0;
        scat(sa, " /SETUP", sizeof(sa));    /* BOXCODE.BIN kommt noch   */
        if (run("SYS.EXE", sa)) {
            msg("SYS ist fehlgeschlagen - das Ziellaufwerk ist nicht startf\x84hig.");
            leave();
        }
    }
    total_b = kb_all << 10;
    done_b = 0;
    part_done = 1;                      /* ab hier fragt F3 nach         */
    copy_disk(1);
    for (k = 2, nd = ndisk; k <= nd; k++) {   /* disk_id setzt ndisk neu */
        insert_disk(k);
        copy_disk(k);
    }
    part_done = 0;
    if (had) {
        old_icons();                    /* Symbole stecken im Programm   */
        old_names();
    }
    if (nhw && isa_probe(dst)) {        /* Treiber spaeterer Disketten  */
        late_found = net_pick ? net_pick->name : "";
        if (write_config(1)) {
            msg("CONFIG.SYS konnte nicht geschrieben werden.");
            leave();
        }
    }
    if (update && fix_paths())          /* \DOS\COMMAND: Pfade, PATH    */
        msg("CONFIG.SYS/AUTOEXEC.CMD konnten nicht geschrieben werden.");
    if (addons) {                       /* nach der letzten CONFIG.SYS  */
        addons = 0;
        if (addons_for(" /COPY", 0))
            msg("Nicht alle Zusatz-Tools lie\xE1" "en sich einrichten.");
    }
    if (want_hpfs) {                    /* CONVERT vom Ziel aus: Werkzeuge */
        static char cv[FAPI_ARGLEN];    /* und CONFIG.SYS des Ziels     */
        screen("");
        at(5, 4, "Setup wandelt das Ziellaufwerk in HPFS um ...");
        scopy(cv, "COMSPEC=", sizeof(cv));
        mk(path, dst, "CMD.EXE");
        scat(cv, path, sizeof(cv));
        DosSetEnv(cv);
        mk(cv, dst, CMD_DIR "CONVERT.EXE ");
        path[0] = (char)('A' + dst);
        path[1] = ':';
        path[2] = 0;
        scat(cv, path, sizeof(cv));
        scat(cv, " /FS:HPFS /AUTO", sizeof(cv));
        VioSetMode(0);
        DosExecPgm(cv, EXEC_SYNC);
        VioSetMode(1);
        k = DosQChildRC();
        scopy(cv, "COMSPEC=", sizeof(cv));
        scat(cv, cs, sizeof(cv));
        if (cs[1] == ':')
            DosSetEnv(cv);
        if (k)
            msg("Die Umwandlung in HPFS ist fehlgeschlagen - AT-DOS bleibt auf FAT.");
    }

    if (n_lost || m_lost)
        lost_page();
    quit_rc = n_lost || m_lost ? 1 : 0;
    DosBufReset(BUFR_COUNT);            /* vor der Fertigmeldung: wer    */
                                        /* jetzt abschaltet, verliert nichts */
    screen("EINGABE=Neu starten  F3=Zur Eingabeaufforderung");
    at(5, 4, n_lost || m_lost ? "AT-DOS ist eingerichtet, aber nicht vollst\x84ndig."
                              : "AT-DOS ist eingerichtet.");
    if (late_found) {
        at(10, 4, "Nach dem Kopieren erkannt und in CONFIG.SYS eingetragen:");
        hw_names();
        show_list(11);
    }
    if (on_cd && !from_fd) {            /* cdboot.asm fragt 5 s nach     */
        at(7, 4, "Der Computer startet in   Sekunden neu (EINGABE: sofort).");
        at(8, 4, "Die CD kann im Laufwerk bleiben: ohne Tastendruck startet AT-DOS");
        at(9, 4, "danach von der Festplatte.");
        wait_restart(7, 28, 5);
    } else {
        at(7, 4, "Entfernen Sie die Diskette aus dem Laufwerk und dr\x81" "cken Sie die");
        at(8, 4, "EINGABETASTE, um den Computer von der Festplatte neu zu starten.");
        wait_enter();
    }
    VioSetMode(0);
    DosShutdown(1);
}
