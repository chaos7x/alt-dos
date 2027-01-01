/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * FDISK.EXE - Festplatten partitionieren (wie MS-DOS 5/6)
 *
 *   FDISK            Menue
 *   FDISK /STATUS    Partitionen aller Platten anzeigen
 *   FDISK /MBR       Startcode des MBR erneuern (Tabelle bleibt)
 *
 * Aktiv kann auch ein logisches Laufwerk sein (12.12.2026, wie DR-DOS 7
 * und PTS-DOS): dann tragen der Eintrag der erweiterten Partition im MBR
 * und der erste Eintrag der EBR dieses Laufwerks 80h; der AT-DOS-MBR
 * (boot/mbr.asm) folgt der EBR-Kette. Fremde Bootmanager brauchen das
 * nicht, sie starten den ersten Sektor des Laufwerks direkt.
 *
 * Lesen, Rechnen und Schreiben stehen in partlib.c (auch fuer CFDISK).
 * Zugriff ueber DosOpenDisk (ganze Platte, gesperrt). Geschrieben wird
 * sofort nach jeder bestaetigten Aenderung; die Laufwerksbuchstaben
 * vergibt der Kernel beim Start, daher nach Aenderungen neu starten.
 * Aufbau wie bei MS-DOS: MBR mit bis zu vier Eintraegen, eine erweiterte
 * Partition (05h) mit einer Kette von EBRs fuer die logischen Laufwerke.
 * Erste Partition ab Spur 1, alles weitere an Zylindergrenzen. Die CHS-
 * Felder braucht nur MS-DOS/das BIOS (AT-DOS rechnet mit LBA): Geometrie
 * aus vorhandenen Eintraegen, sonst 16/63 bzw. 255/63 ueber 504 MB.
 * 32-Bit-Rechnen ohne Watcom-Hilfsroutinen (mul/div als Inline).
 *
 * 7.x (FAPI32, kernel7/): bearbeitet auch die Platte, von der das System
 * laeuft, nur das Startlaufwerk selbst nicht. Neue Partitionen bekommen
 * gleich einen Buchstaben, neu starten muss nur, wer ein Laufwerk mit
 * offenen Dateien loescht.
 */
#include "fapi.h"
#include "util.h"
#include "partlib.h"

static unsigned ndisks;
static int hd_locked;
static char args[FAPI_ARGLEN], lb[16];

#ifdef FAPI32
#define LOCK    2                       /* nur ausserhalb der Laufwerke */
static int renewed;
/* Aenderungen dem Kernel melden; geht es nicht, bleibt changed stehen */
static void renew(void)
{
    unsigned d = disk;
    if (!changed)
        return;
    close_disk();
    if (!DosRescanDisk(d)) {
        changed = 0;
        renewed = 1;
    }
    if (open_disk(d, LOCK))
        open_disk(d, 0);
}
#else
#define LOCK    1
#define renew()
#endif

/* Dateisystem der neuen Partition (Wunsch des Nutzers, 10.12.2026: Wahl
   beim Erstellen statt Frage nach grossen Platten beim Start) */
static int fs_sel;
static unsigned long fmax(void) { return fs_sel == FS_FAT ? FAT_MAX : 0xFFFFFFFFUL; }
/* ---- Bildschirm (Aufbau wie das deutsche MS-DOS-6-FDISK) --------------
   Vollbild (VioSetMode), zentrierte Ueberschriften, Eingabefelder in
   eckigen Klammern ab Spalte FC, Fehlerzeile 22, Hinweis unten. */
#define FC      66                      /* Eingabefeld                  */
#define A_HI    0x0F
static unsigned rows = 25;
static char ln[81];

static void row_out(int r, const char *t, unsigned char a)
{
    VioWrtStrAtt(r, 0, t, a);
}

static void at(int r, int c, const char *t)
{
    VioWrtStrAtt(r, c, t, 0x07);
}

static void center(int r, const char *t, unsigned char a)
{
    VioWrtStrAtt(r, (80 - (int)slen(t)) / 2, t, a);
}

/* Zeile ln aufbauen: lclr, lput(spalte, text) */
static void lclr(void)
{
    unsigned i;
    for (i = 0; i < 80; i++)
        ln[i] = ' ';
    ln[80] = 0;
}

static void lput(int c, const char *t)
{
    while (*t && c < 80)
        ln[c++] = *t++;
}

/* Text t, Zahl v und Rest r hintereinander ab Spalte c */
static void lseq(int c, const char *t, unsigned long v, const char *r)
{
    lput(c, t);
    c += (int)slen(t);
    lput(c, ns(v, 0));
    c += (int)slen(nb);
    lput(c, r);
}

static void lend(void)                  /* Leerzeichen am Ende weg      */
{
    int i = 79;
    while (i >= 0 && ln[i] == ' ')
        ln[i--] = 0;
}

static void screen(const char *title)
{
    VioCls();
    if (title)
        center(3, title, A_HI);
}

static void cur_disk(int r)
{
    lclr();
    lput(4, "Aktuelle Festplatte: ");
    lput(25, ns(disk + 1, 0));
    lend();
    at(r, 0, ln);
}

static void esc_line(const char *t)
{
    lclr();
    lput(4, "ESC");
    lput(8, t);
    lend();
    row_out((int)rows - 1, ln, 0x07);
    VioWrtStrAtt((int)rows - 1, 4, "ESC", A_HI);
}

static void error(const char *t)
{
    static char tb[81];
    scopy(tb, t, sizeof(tb));           /* t darf in ln liegen          */
    lclr();
    lput(4, tb);
    lend();
    row_out(22, ln, A_HI);
}

static void wait_esc(const char *t)
{
    esc_line(t ? t : "dr\x81" "cken, um zu den FDISK-Optionen zur\x81" "ckzukehren");
    VioSetCurPos(0xFF, 0);
    while ((KbdCharIn() & 0xFF) != 27)
        ;
}

static unsigned long mb(unsigned long sectors)
{
    return sectors >> 11;
}

static unsigned pct(unsigned long part, unsigned long total)
{
    while (total > 600) {               /* 16-Bit-Rechnung              */
        total >>= 1;
        part >>= 1;
    }
    return total ? (unsigned)((unsigned)part * 100 / (unsigned)total) : 0;
}

/* Eingabefeld in Zeile r: text, Punkte bis FC, [Vorgabe]. allow: erlaubte
   Zeichen ("0123456789%" oder "JN", "*" = alle). Erste Taste ersetzt die Vorgabe.
   -> 0 und Text in lb, -1 = Esc */
static int field(int r, const char *text, const char *def, const char *allow)
{
    static char tb[81];
    unsigned n, c, i, fc, w = slen(def) ? slen(def) : 1;
    int fresh = 1;

    for (i = 0; allow[i] && allow[i] != '%'; i++)
        ;
    if (allow[i] && w < 5)
        w = 5;                          /* Groesse in MByte oder %      */
    if (allow[0] == '*')
        w = 11;                         /* Datentraegerbezeichnung      */
    scopy(tb, text, sizeof(tb));        /* text darf in ln liegen       */
    lclr();
    lput(4, tb);
    i = 4 + slen(tb);
    if (i && tb[slen(tb) - 1] == ':')   /* "Wahl ein:" - Feld gleich dahinter */
        fc = i + 1;
    else if (i + 1 >= FC)               /* langer Text: Feld dahinter   */
        fc = i + 1;
    else {                              /* sonst Punkte bis Spalte FC   */
        for (fc = FC; i < fc; i++)
            ln[i] = '.';
    }
    lput(fc, "[");
    lend();
    row_out(r, ln, 0x07);
    scopy(lb, def, sizeof(lb));
    n = slen(lb);
    for (;;) {
        for (i = 0; i < w; i++)
            nb[i] = i < n ? lb[i] : ' ';
        nb[w] = ']';
        nb[w + 1] = 0;
        VioWrtStrAtt(r, fc + 1, nb, A_HI);
        VioSetCurPos(r, fc + 1 + n);
        c = KbdCharIn() & 0xFF;
        if (c == 27)
            return -1;
        if (c == 13) {
            lb[n] = 0;
            return 0;
        }
        if (c == 8) {
            if (n)
                n--;
            fresh = 0;
            continue;
        }
        c = (unsigned char)up((char)c);
        if ((c == 'Y' || c == 'J') && allow[1] == 'N')
            c = (unsigned char)allow[0];        /* "JN", englisch "YN"     */
        for (i = 0; allow[i] && (unsigned char)allow[i] != c; i++)
            ;
        if (allow[0] == '*' ? c < ' ' : !allow[i])
            continue;
        if (fresh) {
            n = 0;
            fresh = 0;
        }
        if (n < w && n < sizeof(lb) - 1)
            lb[n++] = (char)c;
    }
}

/* J/N-Feld -> 1 J, 0 N, -1 Esc */
static int yn(int r, const char *text, int def)
{
    for (;;) {
        if (field(r, text, def ? "J" : "N", "JN") < 0)
            return -1;
        if (lb[0] && !lb[1])
            return lb[0] != 'N';
    }
}

/* Zahl aus lb; *was_pct bei "%". -1 = ungueltig */
static long numval(int *was_pct)
{
    unsigned long v = 0;
    unsigned i;
    if (was_pct)
        *was_pct = 0;
    if (!lb[0])
        return -1;
    for (i = 0; lb[i]; i++) {
        if (lb[i] == '%' && lb[i + 1] == 0 && i && was_pct) {
            *was_pct = 1;
            break;
        }
        if (lb[i] < '0' || lb[i] > '9')
            return -1;
        v = mul32(v, 10) + (lb[i] - '0');
    }
    return (long)v;
}

/* ---- Partitionsdaten --------------------------------------------------- */
static const char *type_name(unsigned char t)
{
    return t == 0x07 ? "PRI HPFS" : t == 0x83 ? "Linux" : is_fat(t) ? "PRI DOS" :
           is_ext(t) ? "EXT DOS" : "Nicht-DOS";
}

/* Tabelle der Partitionen ab Zeile r -> naechste Zeile */
static int draw_parts(int r)
{
    static char label[12], sys[10];
    unsigned i;
    char lw[3];
    int any = 0;

    at(r++, 4, "Partition   Status   Typ       Bezeichnung   MByte   System    benutzt");
    for (i = 0; i < 4; i++) {
        if (!pt[i].type)
            continue;
        any = 1;
        lclr();
        lw[0] = is_fat(pt[i].type) ? letter(pt[i].start, pt[i].size) : 0;
        lw[1] = ':';
        lw[2] = 0;
        if (lw[0])
            lput(5, lw);
        lput(8, ns(i + 1, 1));
        if (pt[i].boot == 0x80)
            lput(18, "A");
        lput(24, type_name(pt[i].type));
        if (is_fat(pt[i].type)) {
            vol_info(pt[i].start, label, sys);
            lput(34, label);
            lput(56, sys);
        }
        lput(46, ns(mb(pt[i].size), 6));
        lput(66, ns(pct(pt[i].size, di.sectors), 4));
        lput(70, "%");
        lend();
        at(r++, 0, ln);
    }
    if (!any)
        at(r++, 4, nopart ? "Ohne Partitionen, ein Dateisystem belegt den ganzen Datentr\x84ger." :
                   gpt == GPT_NONE ? "Keine Partitionen definiert" :
                                     "Festplatte mit GPT - die Partitionen zeigt CFDISK.");
    return r;
}

static void total_line(int r)
{
    lclr();
    lseq(4, "Speicherplatz auf Festplatte insgesamt: ", mb(di.sectors),
         di.sectors >> 11 > 99999UL ? " MByte" : " MByte (1 MByte = 1048576 Byte)");
    lend();
    at(r, 0, ln);
}

/* logische Laufwerke ab Zeile r -> naechste Zeile; nicht ueber Zeile
   log_lim hinaus (Festlegen der aktiven Partition) */
static int log_lim = 21;
static int draw_logs(int r)
{
    static char label[12], sys[10];
    unsigned i;
    char lw[3];

    at(r++, 4, "Lw  Bezeichnung   MByte   System    benutzt  Status");
    for (i = 0; i < nlg && r <= log_lim; i++) {
        lclr();
        lw[0] = letter(lg[i].start, lg[i].size);
        lw[1] = ':';
        lw[2] = 0;
        if (!lw[0]) {
            lw[0] = (char)('1' + i);    /* noch ohne Buchstaben: Nummer */
            lw[1] = '.';
        }
        lput(4, lw);
        vol_info(lg[i].start, label, sys);
        lput(8, label);
        lput(20, ns(mb(lg[i].size), 6));
        lput(30, is_fat(lg[i].type) ? sys : "Nicht-DOS");
        lput(40, ns(pct(lg[i].size, pt[ext].size), 4));
        lput(44, "%");
        if (lg[i].boot == 0x80 && pt[ext].boot == 0x80)
            lput(50, "A");
        lend();
        at(r++, 0, ln);
    }
    return r;
}

/* Dateisystem waehlen (eigene Seite) -> 0, -1 = Esc; Vorgabe wie
   Windows 98: FAT32 ab 512 MB freiem Platz */
static int ask_fs(const char *title, unsigned long avail)
{
    long k;
    for (;;) {
        screen(title);
        cur_disk(5);
        at(7, 4, "Welches Dateisystem soll die neue Partition erhalten?");
        at(9, 4, "1. FAT    bis 2 GB, auch f\x81r MS-DOS und Windows lesbar");
        at(10, 4, "2. FAT32  ab 512 MB, kleinere Zuordnungseinheiten (nicht f\x81r");
        at(11, 4, "          MS-DOS 6 und \x84lter, Windows 95 erst ab OSR2)");
#ifdef FAPI32
        at(12, 4, "3. HPFS oder NTFS  lange Namen, gro\xE1" "e Festplatten");
#else
        at(12, 4, "3. HPFS   lange Namen, schnell bei gro\xE1" "en Verzeichnissen (wie OS/2)");
#endif
        at(13, 4, "4. ext2   Linux-Dateisystem (ext2 oder ext3, auch unter Linux lesbar)");
#ifdef FAPI32
        at(14, 4, "Danach FORMAT x: mit /FS:HPFS, /FS:NTFS, /FS:EXT2 oder /FS:EXT3.");
#else
        at(14, 4, "Danach FORMAT (bei HPFS: FORMAT x: /FS:HPFS, ext: /FS:EXT2 oder EXT3).");
#endif
        esc_line("dr\x81" "cken, um zu den FDISK-Optionen zur\x81" "ckzukehren");
        if (field(16, "Geben Sie Ihre Wahl ein:", avail >= 512UL * MB ? "2" : "1", "1234") < 0)
            return -1;
        k = numval(0);
        if (k >= 1 && k <= 4) {
            fs_sel = (int)k - 1;
            return 0;
        }
    }
}


/* ---- Befehle ----------------------------------------------------------- */
static void write_failed(void)
{
    error("Fehler beim Schreiben der Partitionstabelle.");
}

/* Groesse erfragen (MByte oder %), r = Zeile -> Sektoren, 0 = Esc */
static unsigned long ask_size(int r, const char *text, unsigned long avail,
                              unsigned long maxs, unsigned long base)
{
    long v;
    int was_pct;
    unsigned long s;
    if (avail > maxs)
        avail = maxs;
    for (;;) {
        if (field(r, text, ns(mb(avail), 0), "0123456789%") < 0)
            return 0;
        v = numval(&was_pct);
        if (v > 0 && was_pct && v <= 100)
            s = div32(mul32(base >> 7, (unsigned)v), 100, 0) << 7;   /* % */
        else if (v > 0 && !was_pct)
            s = (unsigned long)v == (avail >> 11) ? avail :
                v > 0x1FFFFFL ? 0xFFFFFFFFUL : (unsigned long)v << 11;
        else
            s = 0;
        if (s && s <= avail)
            return s;
        if (s > avail && s - avail < MB)
            return avail;               /* Rundung                      */
        error("Unzul\x84ssige Eingabe, bitte eine g\x81ltige Gr\x94\xE1" "e eingeben.");
    }
}

static int free_slot(void)
{
    unsigned i;
    for (i = 0; i < 4; i++)
        if (!pt[i].type)
            return (int)i;
    return -1;
}

static void create_logical(void);

static void create_primary(int extended)
{
    int slot = free_slot(), k, maxact;
    unsigned long start, avail, size, end;
    unsigned i;

    screen(extended ? "Erstellen einer erweiterten DOS-Partition"
                    : "Erstellen einer prim\x84ren DOS-Partition");
    cur_disk(5);
    if (slot < 0) {
        error("Die Partitionstabelle ist voll.");
        wait_esc(0);
        return;
    }
    if (extended && ext < 4) {
        error("Erweiterte DOS-Partition ist bereits vorhanden.");
        wait_esc(0);
        return;
    }
    avail = best_gap(0, &start);
    if (avail < cylsz) {
        error("Kein Speicherplatz zum Erstellen einer DOS-Partition vorhanden.");
        wait_esc(0);
        return;
    }
    size = 0;
    maxact = 0;
    if (!extended) {
        if (ask_fs("Erstellen einer prim\x84ren DOS-Partition", avail) < 0)
            return;
        screen("Erstellen einer prim\x84ren DOS-Partition");
        cur_disk(5);
    }
    if (!extended) {                    /* wie MS-DOS: alles und aktiv?  */
        at(7, 4, "Soll der maximal verf\x81gbare Speicherplatz f\x81r eine prim\x84re");
        k = yn(8, "DOS-Partition verwendet und diese Partition aktiviert werden (J/N)", 1);
        if (k < 0)
            return;
        if (k) {
            size = avail > fmax() ? fmax() : avail;
            maxact = 1;
        }
    }
    if (!size) {
        screen(extended ? "Erstellen einer erweiterten DOS-Partition"
                        : "Erstellen einer prim\x84ren DOS-Partition");
        cur_disk(5);
        draw_parts(7);
        total_line(14);
        lclr();
        lput(4, "Verf\x81gbarer Speicherplatz f\x81r Partition: ");
        lput(44, ns(mb(avail), 7));
        lput(52, "MByte (");
        lput(59, ns(pct(avail, di.sectors), 0));
        lput(59 + slen(nb), "%)");
        lend();
        at(15, 0, ln);
        at(17, 4, "Geben Sie die Partitionsgr\x94\xE1" "e in MByte oder Prozent des");
        size = ask_size(18, extended ? "Festplattenspeichers (%) ein, um eine erweiterte DOS-Partition"
                                     : "Festplattenspeichers (%) ein, um eine prim\x84re DOS-Partition",
                        avail, extended ? avail : fmax(), di.sectors);
        if (!size)
            return;
    }
    end = align_up(start + size);       /* auf Zylinderende             */
    if (end > start + avail)
        end = start + avail;
    if (!extended)
        end = fat_end(fs_sel, start, end);
    pt[slot].start = start;
    pt[slot].size = end - start;
    pt[slot].boot = 0;
    pt[slot].type = extended ? ext_type(end) : fat_type(fs_sel, end - start, end);
    if (maxact) {                       /* "maximal und aktiv"          */
        for (i = 0; i < 4; i++)
            pt[i].boot = 0;
        pt[slot].boot = 0x80;
    }
    if (extended) {
        ext = (unsigned)slot;
        nlg = 0;
    }
    screen(extended ? "Erstellen einer erweiterten DOS-Partition"
                    : "Erstellen einer prim\x84ren DOS-Partition");
    cur_disk(5);
    if (write_mbr() || (extended && write_ebrs())) {
        write_failed();
        wait_esc(0);
        return;
    }
    wipe83(start, pt[slot].type);
    draw_parts(7);
    error(extended ? "Erweiterte DOS-Partition erstellt"
                   : "Prim\x84re DOS-Partition erstellt");
    wait_esc("dr\x81" "cken, um fortzufahren");
    if (extended)
        create_logical();               /* wie MS-DOS gleich weiter     */
}

static void create_logical(void)
{
    unsigned long ebr, avail, size, end, pend;
    int n;
    for (;;) {
        screen("Erstellen logischer DOS-Laufwerke in der erweiterten DOS-Partition");
        if (ext == 4) {
            error("Es gibt keine erweiterte DOS-Partition.");
            wait_esc(0);
            return;
        }
        draw_logs(5);
        avail = best_gap(1, &ebr);      /* groesste Luecke wie MS-DOS   */
        pend = ebr + avail;
        lclr();
        lseq(4, "Gesamtgr\x94\xE1" "e der erweiterten DOS-Partition: ", mb(pt[ext].size),
             " MByte");
        lend();
        at(17, 0, ln);
        if (nlg == MAXLOG || !avail) {
            error("Der gesamte verf\x81gbare Speicherplatz in der erweiterten DOS-");
            at(23, 4, "Partition ist logischen Laufwerken zugeordnet.");
            wait_esc(0);
            return;
        }
        avail -= spt;                   /* eine Spur fuer den EBR       */
        if (ask_fs("Erstellen logischer DOS-Laufwerke in der erweiterten DOS-Partition",
                   avail) < 0)
            return;
        screen("Erstellen logischer DOS-Laufwerke in der erweiterten DOS-Partition");
        draw_logs(5);
        lclr();
        lseq(4, "Gesamtgr\x94\xE1" "e der erweiterten DOS-Partition: ", mb(pt[ext].size),
             " MByte");
        lend();
        at(17, 0, ln);
        lclr();
        lseq(4, "Verf\x81gbarer Speicherplatz f\x81r logische Laufwerke: ", mb(avail),
             " MByte");
        lend();
        at(18, 0, ln);
        at(20, 4, "Geben Sie die Gr\x94\xE1" "e des logischen Laufwerks in MByte oder");
        size = ask_size(21, "Prozent der erweiterten Partition (%) ein", avail, fmax(),
                        pt[ext].size);
        if (!size)
            return;
        end = align_up(ebr + spt + size);
        if (end > pend)
            end = pend;
        end = fat_end(fs_sel, ebr + spt, end);
        n = add_logical(ebr, end, fat_type(fs_sel, end - ebr - spt, end));
        if (write_ebrs()) {
            del_logical((unsigned)n);
            write_failed();
            wait_esc(0);
            return;
        }
        wipe83(lg[n].start, lg[n].type);
    }
}

static void menu_create(void)
{
    long k;
    for (;;) {
        screen("Erstellen einer DOS-Partition oder eines logischen DOS-Laufwerks");
        cur_disk(5);
        at(7, 4, "W\x84hlen Sie eine der folgenden Optionen:");
        at(9, 4, "1. Erstellen einer prim\x84ren DOS-Partition");
        at(10, 4, "2. Erstellen einer erweiterten DOS-Partition");
        at(11, 4, "3. Erstellen logischer DOS-Laufwerke in der erweiterten DOS-Partition");
        esc_line("dr\x81" "cken, um zu den FDISK-Optionen zur\x81" "ckzukehren");
        if (field(14, "Geben Sie Ihre Wahl ein:", "1", "123") < 0)
            return;
        k = numval(0);
        if (k == 1) { create_primary(0); return; }
        if (k == 2) { create_primary(1); return; }
        if (k == 3) { create_logical(); return; }
    }
}

/* davon startet AT-DOS: FAT, HPFS und ext2/ext3 (SYS) */
static int can_boot(unsigned char t) { return is_fat(t) || t == 0x83; }

static char lw_msg[] = "?:";
static void menu_active(void)
{
    long k;
    unsigned i, l = MAXLOG;
    int r, own;
    char c;
    for (;;) {
        screen("Festlegen der aktiven Partition");
        cur_disk(5);
        r = draw_parts(7);
        if (ext < 4 && nlg) {           /* logische Laufwerke: per Buchstabe */
            log_lim = 19;
            r = draw_logs(r + 1);
            log_lim = 21;
        }
        total_line(r < 14 ? 14 : r + 1);
        esc_line("dr\x81" "cken, um zu den FDISK-Optionen zur\x81" "ckzukehren");
        if (field(r < 14 ? 16 : r + 2,
                  ext < 4 && nlg ? "Partition (Nummer) oder logisches Laufwerk (Buchstabe) aktivieren"
                                 : "Geben Sie die Nummer der Partition ein, die aktiviert werden soll",
                  "", "1234CDEFGHIJKLMNOPQRSTUVWXYZ") < 0)
            return;
        c = lb[0];
        if (!c || lb[1]) {
            error("Unzul\x84ssige Eingabe.");
            continue;
        }
        if (c >= 'C') {                 /* logisches Laufwerk           */
            for (l = 0; l < nlg && letter(lg[l].start, lg[l].size) != c; l++)
                ;
            if (l == nlg || ext == 4) {
                error("Unzul\x84ssige Eingabe.");
                continue;
            }
            if (!can_boot(lg[l].type)) {
                error("Nur DOS-Laufwerke k\x94nnen aktiviert werden.");
                wait_esc(0);
                return;
            }
            own = own_mbr();
            if (!own && disk == 0) {    /* fremder oder alter Startcode */
                k = yn(r < 14 ? 18 : r + 4,
                       "Startcode des MBR durch den von AT-DOS ersetzen (J/N)", 1);
                if (k < 0)
                    return;
                if (k && put_code()) {
                    write_failed();
                    wait_esc(0);
                    return;
                }
            }
            for (i = 0; i < 4; i++)
                pt[i].boot = (unsigned char)(i == ext ? 0x80 : 0);
            for (i = 0; i < nlg; i++)
                lg[i].boot = (unsigned char)(i == l ? 0x80 : 0);
        } else {
            k = c - '0';
            if (k < 1 || k > 4 || !pt[k - 1].type) {
                error("Unzul\x84ssige Eingabe.");
                continue;
            }
            if (!can_boot(pt[k - 1].type)) {
                error("Nur prim\x84re DOS-Partitionen k\x94nnen aktiviert werden.");
                wait_esc(0);
                return;
            }
            for (i = 0; i < 4; i++)
                pt[i].boot = (unsigned char)(i == (unsigned)(k - 1) ? 0x80 : 0);
            for (i = 0; i < nlg; i++)   /* Kennungen in den EBRs weg    */
                lg[i].boot = 0;
        }
        if (write_mbr() || write_ebrs())
            write_failed();
        else {
            lclr();
            if (c >= 'C') {
                lw_msg[0] = c;
                lput(4, "Logisches Laufwerk ");
                lput(23, lw_msg);
                lput(26, "wurde aktiviert.");
            } else {
                lput(4, "Partition ");
                lput(14, ns((unsigned long)k, 0));
                lput(16, "wurde aktiviert.");
            }
            lend();
            error(ln + 4);
        }
        wait_esc(0);
        return;
    }
}

/* Bezeichnungen vergleichen, auch mit Leerzeichen darin (same() hoert
   dort auf) */
static int same_label(const char *a, const char *b)
{
    while (*a && up(*a) == up(*b))
        a++, b++;
    return !*a && !*b;
}

/* Bezeichnung zur Bestaetigung (wie MS-DOS), danach J/N */
static int sure(int r, unsigned long start)
{
    static char label[12], sys[10];
    vol_info(start, label, sys);
    if (label[0]) {
        if (field(r++, "Geben Sie die Datentr\x84gerbezeichnung ein", "",
                  "*") < 0)
            return 0;
        if (!same_label(lb, label)) {
            error("Datentr\x84gerbezeichnung stimmt nicht \x81" "berein.");
            wait_esc(0);
            return 0;
        }
    }
    return yn(r, "Sind Sie sicher (J/N)", 0) == 1;
}

static void delete_part(int kind)       /* 1 primaer, 2 erweitert, 4 Nicht-DOS */
{
    long k;
    unsigned i;
    screen(kind == 1 ? "L\x94schen der prim\x84ren DOS-Partition" :
           kind == 2 ? "L\x94schen der erweiterten DOS-Partition" :
                       "L\x94schen einer Nicht-DOS-Partition");
    cur_disk(5);
    draw_parts(7);
    total_line(14);
    esc_line("dr\x81" "cken, um zu den FDISK-Optionen zur\x81" "ckzukehren");
    if (kind == 2) {
        if (ext == 4) {
            error("Es gibt keine erweiterte DOS-Partition.");
            wait_esc(0);
            return;
        }
        if (nlg) {
            error("Zuerst die logischen Laufwerke in der erweiterten Partition l\x94schen.");
            wait_esc(0);
            return;
        }
        at(16, 4, "ACHTUNG! Die Daten in der gel\x94schten erweiterten DOS-Partition");
        at(17, 4, "gehen verloren.");
        if (yn(18, "M\x94" "chten Sie fortfahren (J/N)", 0) != 1)
            return;
        i = ext;
    } else {
        at(16, 4, kind == 1 ? "ACHTUNG! Die Daten in der gel\x94schten prim\x84ren DOS-Partition"
                            : "ACHTUNG! Die Daten in der gel\x94schten Nicht-DOS-Partition");
        at(17, 4, "gehen verloren.");
        if (field(18, kind == 1 ? "Welche prim\x84re Partition m\x94" "chten Sie l\x94schen"
                                : "Welche Nicht-DOS-Partition m\x94" "chten Sie l\x94schen",
                  "", "1234") < 0)
            return;
        k = numval(0);
        if (k < 1 || k > 4 || !pt[k - 1].type ||
            (kind == 1 && !is_fat(pt[k - 1].type)) ||
            (kind == 4 && (is_fat(pt[k - 1].type) || is_ext(pt[k - 1].type)))) {
            error("Unzul\x84ssige Eingabe.");
            wait_esc(0);
            return;
        }
        i = (unsigned)k - 1;
#ifdef FAPI32
        if (letter(pt[i].start, pt[i].size) == 'C') {
            error("Das Startlaufwerk kann nicht gel\x94scht werden.");
            wait_esc(0);
            return;
        }
#endif
        if (!(kind == 1 ? sure(19, pt[i].start) : yn(19, "Sind Sie sicher (J/N)", 0) == 1))
            return;
    }
    pt[i].type = 0;
    pt[i].boot = 0;
    if (i == ext)
        ext = 4;
    if (write_mbr())
        write_failed();
    else
        error(kind == 2 ? "Erweiterte DOS-Partition gel\x94scht" : "Partition gel\x94scht");
    wait_esc(0);
}

static void delete_logical(void)
{
    long k;
    unsigned n;
    char c;
    screen("L\x94schen logischer DOS-Laufwerke in der erweiterten DOS-Partition");
    if (!nlg) {
        error("Keine logischen DOS-Laufwerke definiert.");
        wait_esc(0);
        return;
    }
    draw_logs(5);
    esc_line("dr\x81" "cken, um zu den FDISK-Optionen zur\x81" "ckzukehren");
    at(17, 4, "ACHTUNG! Die Daten im gel\x94schten logischen DOS-Laufwerk gehen verloren.");
    if (field(18, "Welches Laufwerk (Buchstabe oder Nummer) m\x94" "chten Sie l\x94schen", "",
              "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") < 0)
        return;
    k = -1;
    c = lb[0];
    if (c >= '1' && c <= '9' && !lb[1])
        k = c - '1';
    else if (c >= 'C' && c <= 'Z' && !lb[1])
        for (n = 0; n < nlg; n++)
            if (letter(lg[n].start, lg[n].size) == c)
                k = (long)n;
    if (k < 0 || k >= (long)nlg) {
        error("Unzul\x84ssige Eingabe.");
        wait_esc(0);
        return;
    }
#ifdef FAPI32
    if (letter(lg[k].start, lg[k].size) == 'C') {
        error("Das Startlaufwerk kann nicht gel\x94scht werden.");
        wait_esc(0);
        return;
    }
#endif
    if (!sure(19, lg[k].start))
        return;
    del_logical((unsigned)k);
    if (write_ebrs())
        write_failed();
    else
        error("Logisches DOS-Laufwerk gel\x94scht");
    wait_esc(0);
}

static void menu_delete(void)
{
    long k;
    for (;;) {
        screen("L\x94schen einer DOS-Partition oder eines logischen DOS-Laufwerks");
        cur_disk(5);
        at(7, 4, "W\x84hlen Sie eine der folgenden Optionen:");
        at(9, 4, "1. L\x94schen der prim\x84ren DOS-Partition");
        at(10, 4, "2. L\x94schen der erweiterten DOS-Partition");
        at(11, 4, "3. L\x94schen logischer DOS-Laufwerke in der erweiterten DOS-Partition");
        at(12, 4, "4. L\x94schen einer Nicht-DOS-Partition");
        esc_line("dr\x81" "cken, um zu den FDISK-Optionen zur\x81" "ckzukehren");
        if (field(15, "Geben Sie Ihre Wahl ein:", "", "1234") < 0)
            return;
        k = numval(0);
        if (k == 3) { delete_logical(); return; }
        if (k >= 1 && k <= 4) { delete_part((int)k); return; }
    }
}

static void show_data(void)
{
    screen("Anzeigen der Partitionierungsdaten");
    cur_disk(5);
    draw_parts(7);
    total_line(14);
    esc_line("dr\x81" "cken, um zu den FDISK-Optionen zur\x81" "ckzukehren");
    if (ext < 4 && nlg) {
        at(16, 4, "Die erweiterte DOS-Partition enth\x84lt logische DOS-Laufwerke.");
        if (yn(17, "Sollen die Daten der logischen Laufwerke angezeigt werden (J/N)", 1) != 1)
            return;
        screen("Anzeigen der Daten der logischen DOS-Laufwerke");
        draw_logs(5);
        lclr();
        lseq(4, "Gesamtgr\x94\xE1" "e der erweiterten DOS-Partition: ", mb(pt[ext].size),
             " MByte (1 MByte = 1048576 Byte)");
        lend();
        at(17, 0, ln);
    }
    wait_esc(0);
}

/* Uebersicht aller Platten (Wechseln, /STATUS); out: Zeile ausgeben */
static void overview(void (*out)(void))
{
    unsigned n, i, cur = disk;
    unsigned long used;
    char lw[3];

    for (n = 0; n < ndisks; n++) {
        if (open_disk(n, 0))
            continue;
        for (used = 0, i = 0; i < 4; i++)
            if (pt[i].type)
                used += pt[i].size;
        if (gpt == GPT_OK)              /* GPT: alle stehen in lg[]      */
            for (i = 0; i < nlg; i++)
                used += lg[i].size;
        if (nopart)                     /* ein Dateisystem belegt alles  */
            used = di.sectors;
        lclr();
        lput(4, ns(n + 1, 1));
        lput(18, ns(mb(di.sectors), 6));
        lput(28, ns(mb(di.sectors > used ? di.sectors - used : 0), 6));
        lput(37, ns(pct(used, di.sectors), 4));
        lput(41, "%");
        lend();
        out();
        for (i = 0; i < 4; i++)         /* Laufwerke darauf             */
            if (pt[i].type && !is_ext(pt[i].type) && (lw[0] = letter(pt[i].start, pt[i].size)) != 0) {
                lw[1] = ':';
                lw[2] = 0;
                lclr();
                lput(12, lw);
                lput(18, ns(mb(pt[i].size), 6));
                lend();
                out();
            }
        for (i = 0; i < nlg; i++)
            if ((lw[0] = letter(lg[i].start, lg[i].size)) != 0) {
                lw[1] = ':';
                lw[2] = 0;
                lclr();
                lput(12, lw);
                lput(18, ns(mb(lg[i].size), 6));
                lend();
                out();
            }
    }
    disk = cur;
}

static int ov_row;
static void out_screen(void)
{
    at(ov_row++, 0, ln);
}

static void out_text(void)
{
    puts(ln);
    puts("\r\n");
}

static void change_disk(void)
{
    long k;
    unsigned cur = disk;
    screen("Wechseln der aktuellen Festplatte");
    at(5, 4, "Festpl.   Lw   MByte    frei  benutzt");
    ov_row = 6;
    overview(out_screen);
    at(20, 4, "(1 MByte = 1048576 Byte)");
    esc_line("dr\x81" "cken, um zu den FDISK-Optionen zur\x81" "ckzukehren");
    for (;;) {
        lclr();
        lput(0, "Geben Sie die Nummer der Festplatte ein (1-");
        lput(43, ns(ndisks, 0));
        lput(43 + slen(nb), ")");
        lend();
        if (field(21, ln, "", "123456789") < 0)
            break;
        k = numval(0);
        if (k >= 1 && k <= (long)ndisks) {
            cur = (unsigned)k - 1;
            break;
        }
        lclr();
        lput(0, "Unzul\x84ssige Eingabe, bitte 1-");
        lput(29, ns(ndisks, 0));
        lput(29 + slen(nb), " eingeben.");
        lend();
        error(ln);
    }
    if (open_disk(cur, LOCK))
        open_disk(cur, 0);              /* belegt: nur anzeigen         */
}

static void main_menu(void)
{
    unsigned i, act;
    screen(0);
    center(1, "AT-DOS Version " ATDOS_VER, 0x07);
    center(2, "Festplatten-Setup-Programm", 0x07);
    center(4, "FDISK-Optionen", A_HI);
    cur_disk(6);
    at(8, 4, "W\x84hlen Sie eine der folgenden Optionen:");
    at(10, 4, "1. Erstellen einer DOS-Partition oder eines logischen DOS-Laufwerks");
    at(11, 4, "2. Festlegen der aktiven Partition");
    at(12, 4, "3. L\x94schen einer Partition oder eines logischen DOS-Laufwerks");
    at(13, 4, "4. Anzeigen der Partitionierungsdaten");
    if (ndisks > 1)
        at(14, 4, "5. Wechseln der aktuellen Festplatte");
    for (act = 0, i = 0; i < 4; i++)
        if (pt[i].type && pt[i].boot == 0x80)
            act = 1;
    if (ext < 4 && pt[ext].boot == 0x80) {   /* erweitert aktiv: ein    */
        act = 0;                        /* logisches Laufwerk muss es sein */
        for (i = 0; i < nlg; i++)
            if (lg[i].boot == 0x80)
                act = 1;
    }
    if (gpt == GPT_OK || gpt == GPT_BIG)
        for (i = 0; i < nlg; i++)
            act |= lg[i].boot;
    if (!act && disk == 0) {
        error("ACHTUNG! Keine Partition ist aktiv - Festplatte 1 kann nicht gestartet");
        at(23, 4, "werden, bis eine Partition aktiviert wurde.");
    }
    if (!hd_locked)
        at(16, 4, "(Festplatte wird benutzt - nur Anzeige m\x94glich)");
    else if (gpt == GPT_OK || gpt == GPT_BIG)
        at(16, 4, "(Festplatte mit GPT - bitte mit CFDISK bearbeiten)");
    esc_line("dr\x81" "cken, um FDISK zu beenden");
}

void main(void)
{
    char *a;
    long k;
    int rc;

    DosGetArgs(args);
    a = skip(args);
    if (*a && !same(a, "/STATUS") && !same(a, "/MBR")) {        /* auch /? */
        puts("Richtet Partitionen auf Festplatten ein (Vollbild).\r\n\r\n"
             "FDISK [/STATUS | /MBR]\r\n\r\n"
             "  /STATUS  zeigt die Aufteilung der Festplatten an.\r\n"
             "  /MBR     erneuert den Startcode der ersten Festplatte.\r\n");
        DosExit(same(a, "/?") ? 0 : 1);
    }
    ndisks = count_disks();
    if (!ndisks) {
        puts("Keine Festplatte gefunden.\r\n");
        DosExit(1);
    }
    if (same(a, "/STATUS")) {           /* wie MS-DOS: Uebersicht als Text */
        puts("\r\n                Festplattenspeicher \x81" "bersicht\r\n\r\n"
             "    Festpl.   Lw   MByte    frei  benutzt\r\n");
        overview(out_text);
        puts("\r\n    (1 MByte = 1048576 Byte)\r\n");
        if (hd)
            DosClose(hd);
        return;
    }
    if (same(a, "/MBR")) {              /* Startcode erneuern           */
        if (open_disk(0, LOCK) && open_disk(0, 2)) {    /* 2: Platte in Gebrauch */
            puts("Die erste Festplatte ist nicht verf\x81gbar.\r\n");
            DosExit(1);
        }
        puts(nopart || put_code() ? "Fehler beim Schreiben.\r\n"
                      : "Startcode der ersten Festplatte erneuert.\r\n");
        DosClose(hd);
        return;
    }
    rc = open_disk(0, LOCK);
    if (rc == -2)
        rc = open_disk(0, 0);           /* belegt: nur anzeigen         */
    if (rc) {
        puts("Die Festplatte ist nicht lesbar.\r\n");
        DosExit(1);
    }
    k = VioSetMode(1);
    if (!FAPI_FAILED(k) && k >= 25)
        rows = (unsigned)k;
    for (;;) {
        hd_locked = hd_lock_state;
        main_menu();
        if (field(18, "Geben Sie Ihre Wahl ein:", "1", ndisks > 1 ? "12345" : "1234") < 0)
            break;
        k = numval(0);
        if (!hd_locked && k >= 1 && k <= 3) {
            error("Die Festplatte wird gerade benutzt (offene Dateien).");
            wait_esc(0);
            continue;
        }
        if (k >= 1 && k <= 3 && (gpt == GPT_OK || gpt == GPT_BIG)) {
            error("Festplatte mit GPT: bitte mit CFDISK bearbeiten.");
            wait_esc(0);
            continue;
        }
        if (k >= 1 && k <= 3 && nopart) {
            error("Datentr\x84ger ohne Partitionen: Neu aufteilen kann ihn CFDISK.");
            wait_esc(0);
            continue;
        }
        switch ((int)k) {
        case 1: menu_create(); break;
        case 2: menu_active(); break;
        case 3: menu_delete(); break;
        case 4: show_data(); break;
        case 5: if (ndisks > 1) change_disk(); break;
        }
        renew();
    }
    DosClose(hd);
    if (changed) {                      /* wie MS-DOS: Neustart          */
        screen(0);
        at(10, 4, "Sie M\x9A" "SSEN das System neu starten, damit die \x8E" "nderungen wirksam");
        at(11, 4, "werden. Alle Laufwerke, die Sie erstellt oder ge\x84ndert haben, m\x81ssen");
        at(12, 4, "nach dem Neustart formatiert werden.");
        wait_esc("dr\x81" "cken, um das System neu zu starten");
        DosShutdown(1);
    }
#ifdef FAPI32
    if (renewed) {
        screen(0);
        at(10, 4, "Die \x8E" "nderungen sind wirksam. Neue Laufwerke m\x81ssen noch mit FORMAT");
        at(11, 4, "formatiert werden, ein startf\x84higes mit FORMAT x: /S.");
        wait_esc("dr\x81" "cken, um FDISK zu beenden");
    }
#endif
    VioSetMode(0);
}
