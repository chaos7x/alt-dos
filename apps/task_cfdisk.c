/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CFDISK.EXE - Festplatten partitionieren im Vollbild
 *
 * Bedienung nach dem Vorbild von cfdisk (util-linux, Linux): oben alle
 * Platten mit Partitionen und freiem Platz, darunter die Einzelheiten zur
 * Auswahl, unten eine Reihe Knoepfe. Aenderungen bleiben im Speicher, bis
 * "Schreiben" sie nach einer Rueckfrage auf die Platten bringt. Eigener
 * Code, von cfdisk stammt nur die Art der Bedienung; Lesen, Rechnen und
 * Schreiben der Tabellen teilt es sich mit FDISK (partlib.c).
 *
 * Nach dem Schreiben liest der Kernel die Tabelle neu ein
 * (DosRescanDisk); neue Partitionen bekommen gleich einen Buchstaben und
 * lassen sich formatieren. Geht das nicht (Startpartition geaendert,
 * Laufwerk noch in Benutzung), endet das Programm mit einem Neustart.
 */
#include "fapi.h"
#include "util.h"
#include "partlib.h"

#define MAXDISK 8
#define MAXROW  160
#define NBTN    7
#define A_NORM  0x07
#define A_HI    0x0F
#define A_INV   0x70

#define K_ENTER 13
#define K_ESC   27
#define K_TAB   9
#define K_X     0x100                   /* Sondertaste: Scancode dazu   */
#define K_UP    (K_X | 0x48)
#define K_DOWN  (K_X | 0x50)
#define K_LEFT  (K_X | 0x4B)
#define K_RIGHT (K_X | 0x4D)
#define K_HOME  (K_X | 0x47)
#define K_END   (K_X | 0x4F)
#define K_PGUP  (K_X | 0x49)
#define K_PGDN  (K_X | 0x51)
#define K_DEL   (K_X | 0x53)
#define K_INS   (K_X | 0x52)
#define K_F1    (K_X | 0x3B)
#define K_BTAB  (K_X | 0x0F)
#define K_MOUSE 0x200

/* Knoepfe; ihre Buchstaben stehen in bkey (mit den Texten uebersetzt) */
#define B_NEW   0
#define B_DEL   1
#define B_ACT   2
#define B_TYPE  3
#define B_WRITE 4
#define B_HELP  5
#define B_QUIT  6
static const char *const bname[NBTN] = {
    "  Neu   ", "L\x94schen ", " Aktiv  ", "  Typ   ", "Schreiben", " Hilfe  ", "  Ende  " };
static const char *const bkey = "NLATSHE";
static const char *const bhelp[NBTN] = {
    "Neue Partition im freien Platz anlegen",
    "Partition aus der Tabelle nehmen",
    "Von dieser Partition starten (oder nicht mehr)",
    "Partitionstyp \x84ndern (die Daten bleiben, wie sie sind)",
    "Alle \x8Enderungen auf die Festplatten schreiben",
    "Hilfe anzeigen",
    "Programm beenden, ohne zu schreiben" };

/* Partition mit dem, was der Bootsektor beim Einlesen hergab */
struct pinfo { char label[12], sys[10]; unsigned long serial; unsigned char isnew; };
struct dsk {
    struct part    pt[4], lg[MAXLOG];
    struct pinfo   pi[4], li[MAXLOG];
    unsigned       nlg, ext;
    unsigned       heads, spt, cylsz;
    unsigned long  sectors;
    char           driver[13];
    unsigned char  state;               /* DS_*                         */
    unsigned char  dirty, code;         /* geaendert; Startcode erneuern */
    unsigned       sum;                 /* Pruefsumme der Tabelle auf der Platte */
};
#define DS_OK    0
#define DS_READ  1                      /* unlesbar                     */
#define DS_GPT   2                      /* GPT: nur ansehen             */
#define DS_MANY  3                      /* zu viele logische Laufwerke  */
#define DS_FS    4                      /* Dateisystem ohne Tabelle     */

#define R_DISK   0                      /* Zeilenarten                  */
#define R_PRI    1
#define R_EXT    2
#define R_LOG    3
#define R_FREE   4                      /* frei ausserhalb der erweiterten */
#define R_LFREE  5                      /* frei in der erweiterten      */
struct row { unsigned char d, kind, idx, rsv; unsigned long start, size; };

/* eingehaengte Laufwerke, einmal je Einlesen abgefragt */
struct mnt { unsigned char disk, drive, joined; unsigned long start, size; char fs[10]; };

static struct dsk ds[MAXDISK];
static struct row rw_[MAXROW];
static struct mnt mt[32];
static unsigned nd, nrow, nmnt, cur, top, btn, rows, lrows;
static int cd = -1;                     /* Platte in pt[]/lg[] (sel)    */
static int mouse, reboot, shut_req;
static struct fapi_mouevent mev;
static unsigned char mprev;
static char ln[81], tb[128], lb[16];

/* ---- Hilfen ------------------------------------------------------------- */
static void cpy(void *d, const void *s, unsigned n)
{
    char *a = d;
    const char *b = s;
    while (n--)
        *a++ = *b++;
}

static void lclr(void)
{
    unsigned i;
    for (i = 0; i < 80; i++)
        ln[i] = ' ';
    ln[80] = 0;
}

static unsigned lput(unsigned c, const char *t)     /* -> Spalte dahinter */
{
    while (*t && c < 80)
        ln[c++] = *t++;
    return c;
}

static void lout(unsigned r, unsigned char a)
{
    VioWrtStrAtt(r, 0, ln, a);
}

static void center(unsigned r, const char *t, unsigned char a)
{
    unsigned n = slen(t);
    lclr();
    lput(n < 80 ? (80 - n) / 2 : 0, t);
    lout(r, a);
}

/* Groesse lesbar: "720 KB", "504 MB", "37,2 GB" -> tb2 */
static char tb2[16];
static char *size_str(unsigned long s)
{
    unsigned rest;
    unsigned long v;
    if (s < MB) {
        scopy(tb2, ns(s >> 1, 0), sizeof(tb2));
        scat(tb2, " KB", sizeof(tb2));
    } else if (s < 10240UL * MB) {
        scopy(tb2, ns(s >> 11, 0), sizeof(tb2));
        scat(tb2, " MB", sizeof(tb2));
    } else {
        v = s >> 21;
        rest = (unsigned)((s >> 11) & 1023) / 103;
        scopy(tb2, ns(v, 0), sizeof(tb2));
        scat(tb2, ",", sizeof(tb2));
        scat(tb2, ns(rest, 0), sizeof(tb2));
        scat(tb2, " GB", sizeof(tb2));
    }
    return tb2;
}

static char *hex2(unsigned char v)
{
    static char h[3];
    h[0] = "0123456789ABCDEF"[v >> 4];
    h[1] = "0123456789ABCDEF"[v & 15];
    return h;
}

/* ---- Partitionstypen ------------------------------------------------------ */
static const struct { unsigned char t; const char *n; } types[] = {
    { 0x01, "FAT12" }, { 0x04, "FAT16 bis 32 MB" }, { 0x06, "FAT16" },
    { 0x0E, "FAT16 (LBA)" }, { 0x0B, "FAT32" }, { 0x0C, "FAT32 (LBA)" },
    { 0x07, "HPFS/NTFS/exFAT" }, { 0x83, "Linux" }, { 0x82, "Linux Swap" },
#define NPICK 9                         /* bis hier in der Auswahl      */
    { 0x05, "Erweitert" }, { 0x0F, "Erweitert (LBA)" }, { 0x85, "Linux erweitert" },
    { 0x0A, "OS/2 Bootmanager" }, { 0x12, "Diagnose" }, { 0x63, "Unix" },
    { 0x64, "NetWare" }, { 0x65, "NetWare" }, { 0xA5, "BSD" }, { 0xA6, "OpenBSD" },
    { 0xA9, "NetBSD" }, { 0xBE, "Solaris Start" }, { 0xBF, "Solaris" },
    { 0xEE, "GPT-Schutz" }, { 0xEF, "EFI" }
};
#define NTYPES (sizeof(types) / sizeof(types[0]))

static const char *type_str(unsigned char t)
{
    unsigned i;
    for (i = 0; i < NTYPES; i++)
        if (types[i].t == t)
            return types[i].n;
    return "Unbekannt";
}

/* ---- Platten einlesen ----------------------------------------------------- */
/* Tabelle der Platte d nach pt[]/lg[] holen bzw. von dort zuruecklegen */
static void sel(unsigned d)
{
    struct dsk *p = &ds[d];
    if (cd == (int)d)
        return;
    cpy(pt, p->pt, sizeof(pt));
    cpy(lg, p->lg, sizeof(lg));
    nlg = p->nlg;
    ext = p->ext;
    heads = p->heads;
    spt = p->spt;
    cylsz = p->cylsz;
    di.sectors = p->sectors;
    lg_more = p->state == DS_MANY;
    cd = (int)d;
}

static void put_back(void)
{
    struct dsk *p = &ds[cd];
    cpy(p->pt, pt, sizeof(pt));
    cpy(p->lg, lg, sizeof(lg));
    p->nlg = nlg;
    p->ext = ext;
}

/* Pruefsumme der Tabelle in pt[]/lg[]; leere Eintraege enthalten Reste */
static unsigned part_sum(unsigned s, const struct part *p)
{
    unsigned i;
    if (p->type)
        for (i = 0; i < sizeof(*p); i++)
            s = ((s << 1) | (s >> 15)) + ((const unsigned char *)p)[i];
    return (s << 3 | s >> 13) + 1;
}

static unsigned tab_sum(void)
{
    unsigned s = 0, i;
    for (i = 0; i < 4; i++) {
        pt[i].ebr = 0;
        s = part_sum(s, &pt[i]);
    }
    for (i = 0; i < nlg; i++)
        s = part_sum(s, &lg[i]);
    return s;
}

static int is_magic(const char *m)      /* OEM-Kennung im Bootsektor    */
{
    unsigned i;
    for (i = 0; m[i]; i++)
        if (sec[3 + i] != (unsigned char)m[i])
            return 0;
    return 1;
}

/* Bezeichnung und Dateisystem vom Datentraeger */
static void probe(struct pinfo *q, struct part *p)
{
    unsigned i;
    vol_info(p->start, q->label, q->sys);
    q->serial = vol_serial;
    q->isnew = 0;
    if (q->sys[0] != 'U' && !same(q->sys, "FAT"))       /* U: unbekannt */
        return;
    if (rw(p->start, 0) == 0) {
        if (is_magic("NTFS    ")) {
            scopy(q->sys, "NTFS", 10);
            return;
        }
        if (is_magic("EXFAT   ")) {
            scopy(q->sys, "exFAT", 10);
            return;
        }
    }
    if (q->sys[0] == 'F')
        return;
    q->sys[0] = 0;
    if (rw(p->start + 2, 0) || sec[0x38] != 0x53 || sec[0x39] != 0xEF)
        return;                         /* Superblock ab 1024: ext2/3/4 */
    scopy(q->sys, sec[0x60] & 0x40 ? "ext4" : sec[0x5C] & 4 ? "ext3" : "ext2", 10);
    for (i = 0; i < 11; i++)
        q->label[i] = (char)sec[0x78 + i];
    q->label[11] = 0;
}

static void load_mounts(void)
{
    unsigned d, i;
    struct mnt *m;
    nmnt = 0;
    for (d = 2; d < 32; d++) {
        if (DosQFSInfo(d | QFS_HIDDEN, &fsi) != 0 || !fsi.disk)
            continue;
        m = &mt[nmnt++];
        m->disk = (unsigned char)(fsi.disk - 1);
        m->drive = (unsigned char)d;
        m->joined = DosQJoin(d, tb) == 0;
        m->start = fsi.hidden;
        m->size = fsi.sectors;
        for (i = 0; i < sizeof(m->fs); i++)
            m->fs[i] = fsi.fsname[i];
    }
}

static struct mnt *mount_of(unsigned d, struct part *p)
{
    unsigned i;
    for (i = 0; i < nmnt; i++)
        if (mt[i].disk == d && mt[i].start == p->start && mt[i].size == p->size)
            return &mt[i];
    return 0;
}

static void load_one(unsigned d)
{
    struct dsk *p = &ds[d];
    unsigned i;
    p->state = DS_OK;
    p->dirty = p->code = 0;
    cd = -1;
    if (open_disk(d, 0)) {
        p->state = DS_READ;
        p->nlg = 0;
        p->ext = 4;
        for (i = 0; i < 4; i++)
            p->pt[i].type = 0;
        p->sectors = di.sectors;
        cpy(p->driver, di.driver, sizeof(p->driver));
        close_disk();
        return;
    }
    for (i = 0; i < 4; i++)
        if (pt[i].type == 0xEE)
            p->state = DS_GPT;
    if (lg_more)
        p->state = DS_MANY;
    if (nopart)
        p->state = DS_FS;
    p->sectors = di.sectors;
    p->heads = heads;
    p->spt = spt;
    p->cylsz = cylsz;
    p->sum = tab_sum();
    cpy(p->driver, di.driver, sizeof(p->driver));
    cd = (int)d;
    put_back();
    for (i = 0; i < 4; i++)
        if (pt[i].type && !is_ext(pt[i].type))
            probe(&p->pi[i], &pt[i]);
    for (i = 0; i < nlg; i++)
        probe(&p->li[i], &lg[i]);
    close_disk();
}

static void load_all(void)
{
    unsigned d;
    for (d = 0; d < nd; d++)
        load_one(d);
    load_mounts();
}

/* ---- Zeilen aufbauen --------------------------------------------------------- */
static void add_row(unsigned kind, unsigned idx, unsigned long start, unsigned long size)
{
    struct row *r;
    unsigned i = nrow, k;
    if (nrow == MAXROW)
        return;
    /* nach Anfang einsortieren; die erweiterte vor ihrem Inhalt */
    while (kind != R_DISK && i > 0 && rw_[i - 1].d == (unsigned char)cd &&
           rw_[i - 1].kind != R_DISK && rw_[i - 1].start > start)
        i--;
    for (k = nrow++; k > i; k--)
        cpy(&rw_[k], &rw_[k - 1], sizeof(rw_[0]));
    r = &rw_[i];
    r->d = (unsigned char)cd;
    r->kind = (unsigned char)kind;
    r->idx = (unsigned char)idx;
    r->start = start;
    r->size = size;
}

static void build(void)
{
    unsigned d, i;
    unsigned long pos, a, n;
    nrow = 0;
    for (d = 0; d < nd; d++) {
        sel(d);
        add_row(R_DISK, 0, 0, ds[d].sectors);
        if (ds[d].state == DS_READ)
            continue;
        for (i = 0; i < 4; i++)
            if (pt[i].type)
                add_row(is_ext(pt[i].type) && i == ext ? R_EXT : R_PRI, i, pt[i].start, pt[i].size);
        for (i = 0; i < nlg; i++)
            add_row(R_LOG, i, lg[i].start, lg[i].size);
        if (ds[d].state != DS_OK)
            continue;
        /* der Rand unter 1 MB vor der ersten Partition (Ausrichtung von
           Linux und Windows ab Vista) lohnt keine Zeile */
        for (pos = 0; (n = next_gap(0, &pos, &a)) != 0; )
            if (n >= MB)
                add_row(R_FREE, 0, a, n);
        for (pos = 0; (n = next_gap(1, &pos, &a)) != 0; )
            if (n >= MB)
                add_row(R_LFREE, 0, a, n);
    }
    if (cur >= nrow)
        cur = nrow - 1;
}

/* Auswahl auf die Zeile der Platte d setzen, die bei start beginnt */
static void find_row(unsigned d, unsigned long start)
{
    unsigned i;
    for (i = 0; i < nrow; i++)
        if (rw_[i].d == d && rw_[i].kind != R_DISK && rw_[i].start <= start)
            cur = i;
}

static struct part *row_part(struct row *r)
{
    return r->kind == R_LOG ? &ds[r->d].lg[r->idx] : &ds[r->d].pt[r->idx];
}

static struct pinfo *row_info(struct row *r)
{
    return r->kind == R_LOG ? &ds[r->d].li[r->idx] : &ds[r->d].pi[r->idx];
}

static int is_part(struct row *r)
{
    return r->kind == R_PRI || r->kind == R_LOG;
}

/* startet das BIOS von hier? logisch: auch die erweiterte ist aktiv */
static int is_active(struct row *r)
{
    struct dsk *p = &ds[r->d];
    if (r->kind == R_LOG)
        return p->lg[r->idx].boot == 0x80 && p->pt[p->ext].boot == 0x80;
    return r->kind == R_PRI && p->pt[r->idx].boot == 0x80;
}

/* Einhaengepunkt nach tb: "D:" oder "C:\DATEN"; 0 = nicht eingehaengt */
static int mount_str(struct row *r)
{
    struct mnt *m = is_part(r) ? mount_of(r->d, row_part(r)) : 0;
    if (!m)
        return 0;
    if (m->joined && DosQJoin(m->drive, tb) == 0)
        return 1;
    tb[0] = (char)('A' + m->drive);
    tb[1] = ':';
    tb[2] = 0;
    return m->drive < 26;
}

/* ---- Zeichnen ------------------------------------------------------------------ */
static int can(unsigned b)              /* Knopf fuer diese Zeile moeglich? */
{
    struct row *r = &rw_[cur];
    if (b >= B_WRITE)
        return 1;
    if (ds[r->d].state == DS_FS)
        return b == B_TYPE;                 /* neue Partitionstabelle      */
    if (ds[r->d].state != DS_OK)
        return 0;
    if (b == B_NEW)
        return r->kind == R_FREE || r->kind == R_LFREE;
    if (b == B_DEL)
        return is_part(r) || r->kind == R_EXT;
    return is_part(r);
}

static void draw_row(unsigned i)
{
    struct row *r = &rw_[i];
    struct dsk *p = &ds[r->d];
    unsigned c;
    unsigned char a = A_NORM;

    lclr();
    if (i < nrow) {
        if (i == cur)
            lput(0, ">>");
        if (r->kind == R_DISK) {
            a = A_HI;
            c = lput(3, "Festplatte ");
            c = lput(c, ns(r->d + 1U, 0));
            c = lput(c + 2, size_str(p->sectors));
            c = lput(c + 2, p->driver);
            if (p->state)
                c = lput(c + 2, p->state == DS_READ ? "nicht lesbar" :
                                p->state == DS_GPT ? "GPT, nur ansehen" :
                                p->state == DS_FS ? "ohne Partitionen" :
                                                     "zu viele Laufwerke, nur ansehen");
            if (p->dirty)
                lput(c + 2, "(ge\x84ndert)");
        } else {
            c = r->kind == R_LOG || r->kind == R_LFREE ? 6 : 4;
            if (r->kind == R_FREE || r->kind == R_LFREE)
                lput(41, "Freier Platz");
            else {
                lput(c, ns(r->kind == R_LOG ? r->idx + 5U : r->idx + 1U, 0));
                lput(41, type_str(row_part(r)->type));
            }
            if (is_active(r))
                lput(9, "A");
            lput(10, ns(r->start, 10));
            lput(21, ns(r->start + r->size - 1, 10));
            size_str(r->size);
            lput(40 - slen(tb2), tb2);
            if (is_part(r)) {
                if (mount_str(r)) {
                    tb[10] = 0;
                    lput(58, tb);
                }
                lput(69, row_info(r)->label);
            }
        }
        if (i == cur)
            a = A_INV;
    }
    lout(3 + i - top, a);
}

static void draw_list(void)
{
    unsigned i;
    if (cur < top)
        top = cur;
    if (cur >= top + lrows)
        top = cur - lrows + 1;
    for (i = top; i < top + lrows; i++)
        draw_row(i);
}

/* Kasten mit den Einzelheiten (Zeilen rows-9 .. rows-4) */
static void box_line(unsigned r, const char *name, const char *val)
{
    unsigned n = slen(name);
    ln[1] = ln[78] = '\xB3';
    if (n) {
        lput(20 - n, name);
        lput(20, ":");
    }
    lput(22, val);
    ln[78] = '\xB3';
    lout(r, A_NORM);
    lclr();
}

static void detail(void)
{
    struct row *r = &rw_[cur];
    struct dsk *p = &ds[r->d];
    struct part *q;
    struct pinfo *f;
    struct mnt *m;
    unsigned y = rows - 9, i;
    unsigned long kb[2];

    lclr();
    for (i = 2; i < 78; i++)
        ln[i] = '\xC4';
    ln[1] = '\xDA';
    ln[78] = '\xBF';
    lout(y, A_NORM);
    lclr();
    if (r->kind == R_DISK) {
        scopy(tb, ns(p->sectors, 0), sizeof(tb));
        scat(tb, " Sektoren (", sizeof(tb));
        scat(tb, size_str(p->sectors), sizeof(tb));
        scat(tb, ")", sizeof(tb));
        box_line(y + 1, "Gr\x94\xE1" "e", tb);
        tb[0] = 0;
        if (p->state != DS_READ) {
            scopy(tb, ns(div32(p->sectors, p->cylsz, 0), 0), sizeof(tb));
            scat(tb, " Zylinder, ", sizeof(tb));
            scat(tb, ns(p->heads, 0), sizeof(tb));
            scat(tb, " K\x94pfe, ", sizeof(tb));
            scat(tb, ns(p->spt, 0), sizeof(tb));
            scat(tb, " Sektoren je Spur", sizeof(tb));
        }
        box_line(y + 2, "Aufteilung", tb);
        box_line(y + 3, "Treiber", p->driver);
        box_line(y + 4, "", p->state == DS_GPT ?
                 "Platten mit GPT kann AT-DOS nicht bearbeiten." :
                 p->state == DS_FS ? "Ein Dateisystem belegt alles. \"Typ\" l\x94scht alles." :
                 p->code ? "Der Startcode wird beim Schreiben erneuert." : "");
    } else if (r->kind >= R_FREE) {
        scopy(tb, ns(r->size, 0), sizeof(tb));
        scat(tb, " Sektoren", sizeof(tb));
        box_line(y + 1, "Freier Platz", tb);
        box_line(y + 2, "", r->kind == R_LFREE ?
                 "in der erweiterten Partition, f\x81r logische Laufwerke" : "");
        box_line(y + 3, "", "");
        box_line(y + 4, "", "");
    } else {
        q = row_part(r);
        f = row_info(r);
        scopy(tb, type_str(q->type), sizeof(tb));
        scat(tb, " (", sizeof(tb));
        scat(tb, hex2(q->type), sizeof(tb));
        scat(tb, "h), ", sizeof(tb));
        scat(tb, r->kind == R_LOG ? "logisches Laufwerk" : r->kind == R_EXT ?
                 "enth\x84lt die logischen Laufwerke" : "prim\x84re Partition", sizeof(tb));
        if (is_active(r))
            scat(tb, ", aktiv", sizeof(tb));
        box_line(y + 1, "Partitionstyp", tb);
        scopy(tb, ns(q->size, 0), sizeof(tb));
        scat(tb, " Sektoren", sizeof(tb));
        if (r->kind == R_EXT) {
            box_line(y + 2, "Gr\x94\xE1" "e", tb);
            box_line(y + 3, "", "");
            box_line(y + 4, "", "");
        } else {
            if (f->isnew)
                scopy(tb, "noch keins", sizeof(tb));
            else {
                scopy(tb, f->sys[0] ? f->sys : "unbekannt oder nicht formatiert", sizeof(tb));
                if (f->label[0]) {
                    scat(tb, ", Bezeichnung ", sizeof(tb));
                    scat(tb, f->label, sizeof(tb));
                }
                if (f->serial) {
                    scat(tb, ", Nummer ", sizeof(tb));
                    for (i = 4; i-- > 0; ) {
                        scat(tb, hex2((unsigned char)(f->serial >> (8 * i))), sizeof(tb));
                        if (i == 2)
                            scat(tb, "-", sizeof(tb));
                    }
                }
            }
            box_line(y + 2, "Dateisystem", tb);
            m = mount_of(r->d, q);
            if (f->isnew)
                scopy(tb, "neu, noch nicht geschrieben", sizeof(tb));
            else if (!mount_str(r))
                scopy(tb, "keiner", sizeof(tb));
            box_line(y + 3, "Einh\x84ngepunkt", tb);
            tb[0] = 0;
            if (m && !f->isnew && !m->joined && !same(m->fs, "RAW") &&
                !FAPI_FAILED(DosFreeSpaceKB(m->drive, kb))) {
                scopy(tb, size_str(kb[1] << 1), sizeof(tb));
                scat(tb, " von ", sizeof(tb));
                scat(tb, size_str(q->size), sizeof(tb));
            }
            box_line(y + 4, tb[0] ? "Frei" : "", tb);
        }
    }
    for (i = 2; i < 78; i++)
        ln[i] = '\xC4';
    ln[1] = '\xC0';
    ln[78] = '\xD9';
    lout(y + 5, A_NORM);
}

static unsigned char bcol[NBTN];        /* Spalte je Knopf, 0 = nicht da */

static void draw_btns(void)
{
    unsigned i, c = 0, w = 0;
    for (i = 0; i < NBTN; i++)
        if (can(i))
            w += slen(bname[i]) + 3;
    if (!can(btn))
        btn = B_QUIT;
    lclr();
    lout(rows - 3, A_NORM);
    c = (80 - w) / 2 + 1;
    for (i = 0; i < NBTN; i++) {
        bcol[i] = 0;
        if (!can(i))
            continue;
        bcol[i] = (unsigned char)c;
        scopy(tb, "[", sizeof(tb));
        scat(tb, bname[i], sizeof(tb));
        scat(tb, "]", sizeof(tb));
        VioWrtStrAtt(rows - 3, c, tb, i == btn ? A_INV : A_NORM);
        c += slen(tb) + 1;
    }
    center(rows - 1, bhelp[btn], A_HI);
}

static void draw_all(void)
{
    unsigned i;
    lclr();
    for (i = 0; i < rows; i++)
        if (i < 3 || i >= rows - 4)
            lout(i, A_NORM);
    center(0, "AT-DOS " ATDOS_VER " - Partitionen der Festplatten", A_HI);
    lclr();
    lput(4, "Nr.  A");
    lput(14, "Anfang");
    lput(27, "Ende");
    lput(35, "Gr\x94\xE1" "e");
    lput(41, "Typ");
    lput(58, "Laufwerk");
    lput(69, "Name");
    lout(2, A_HI);
    draw_list();
    detail();
    draw_btns();
}

/* ---- Eingabe -------------------------------------------------------------------- */
static void on_signal(unsigned s)
{
    if (s == SIG_SHUTDOWN)
        shut_req = 1;
}

static unsigned getkey(void)
{
    unsigned k;
    for (;;) {
        if (shut_req) {                 /* nichts geschrieben: verwerfen */
            close_disk();
            DosExit(0);
        }
        if (!mouse || KbdPeek()) {
            k = KbdCharIn();
            if (!k)
                continue;
            if (KEY_EXT(k & 0xFF, k >> 8))
                return K_X | (k >> 8);
            return k & 0xFF;
        }
        if (MouReadEvent(&mev, 0) == 0) {
            if (mev.buttons != mprev) {
                mprev = mev.buttons;
                if (mprev & MOU_LEFT)
                    return K_MOUSE;
            }
            continue;
        }
        DosSleep(20);
    }
}

/* Fenster mit Rahmen in der Mitte: w innen, h Zeilen innen -> px/py */
static unsigned px, py, pw;
static void popup(const char *title, unsigned w, unsigned h)
{
    unsigned r, i;
    static char s[81];
    pw = w;
    px = (78 - w) / 2;
    py = (rows - h - 2) / 2;
    for (r = 0; r < h + 2; r++) {
        for (i = 0; i < w + 2; i++)
            s[i] = r == 0 || r == h + 1 ? '\xCD' : ' ';
        s[0] = r == 0 ? '\xC9' : r == h + 1 ? '\xC8' : '\xBA';
        s[w + 1] = r == 0 ? '\xBB' : r == h + 1 ? '\xBC' : '\xBA';
        s[w + 2] = 0;
        VioWrtStrAtt(py + r, px, s, A_HI);
    }
    if (title && title[0])
        VioWrtStrAtt(py, px + (w - slen(title)) / 2 + 1, title, A_INV);
}

static void pline(unsigned r, const char *t)
{
    VioWrtStrAtt(py + 1 + r, px + 2, t, A_NORM);
}

/* Meldung, bis zu drei Zeilen; wartet auf eine Taste */
static void msg(const char *a, const char *b, const char *c)
{
    unsigned w = slen(a), h = 3;
    if (b && slen(b) > w) w = slen(b);
    if (c && slen(c) > w) w = slen(c);
    if (w < 26) w = 26;
    if (b) h++;
    if (c) h++;
    popup("", w + 2, h);
    pline(0, a);
    if (b) pline(1, b);
    if (c) pline(2, c);
    VioWrtStrAtt(py + h, px + (pw - 18) / 2 + 1, "Weiter mit EINGABE", A_HI);
    getkey();
    draw_all();
}

/* Auswahl aus n Texten -> Nummer oder -1; def = Vorgabe */
static int choose(const char *title, const char *const *t, unsigned n, unsigned def)
{
    unsigned i, w = slen(title) + 2, k, c = def;
    static char s[60];
    for (i = 0; i < n; i++)
        if (slen(t[i]) + 4 > w)
            w = slen(t[i]) + 4;
    popup(title, w, n);
    for (;;) {
        for (i = 0; i < n; i++) {
            for (k = 0; k < w; k++)
                s[k] = ' ';
            s[w] = 0;
            for (k = 0; t[i][k]; k++)
                s[2 + k] = t[i][k];
            VioWrtStrAtt(py + 1 + i, px + 1, s, i == c ? A_INV : A_NORM);
        }
        k = getkey();
        if (k == K_UP)
            c = c ? c - 1 : n - 1;
        else if (k == K_DOWN)
            c = c + 1 < n ? c + 1 : 0;
        else if (k == K_HOME)
            c = 0;
        else if (k == K_END)
            c = n - 1;
        else if (k == K_ESC)
            return -1;
        else if (k == K_ENTER)
            return (int)c;
        else if (k == K_MOUSE) {
            if (mev.row > py && mev.row <= py + n && mev.col > px && mev.col <= px + w)
                return mev.row - py - 1;
            if (mev.row < py || mev.row > py + n + 1 || mev.col < px || mev.col > px + w + 1)
                return -1;
        }
    }
}

/* Eingabe in Zeile r des Fensters hinter dem Text t, hoechstens max
   Zeichen; die erste Taste ersetzt die Vorgabe -> 0 (lb), -1 = Esc */
static int input(unsigned r, const char *t, const char *def, unsigned max)
{
    unsigned x = px + 3 + slen(t), n, k, i;
    int fresh = 1;
    static char s[16];
    pline(r, t);
    scopy(lb, def, sizeof(lb));
    n = slen(lb);
    for (;;) {
        for (i = 0; i < max + 1; i++)
            s[i] = i < n ? lb[i] : ' ';
        s[i] = 0;
        VioWrtStrAtt(py + 1 + r, x, s, A_INV);
        VioSetCurPos(py + 1 + r, x + n);
        k = getkey();
        if (k == K_ESC || k == K_ENTER) {
            VioSetCurPos(0xFF, 0);
            lb[n] = 0;
            return k == K_ESC ? -1 : 0;
        }
        if (k == 8) {
            if (n)
                n--;
            fresh = 0;
        } else if (k > ' ' && k < 0x80) {
            if (fresh)
                n = 0;
            fresh = 0;
            if (n < max)
                lb[n++] = up((char)k);
        }
    }
}

static int ask(const char *a, const char *b)    /* J/N -> 1/0           */
{
    static const char *const jn[2] = { "Nein", " Ja " };
    unsigned w = slen(a), k, c = 0, i;
    if (b && slen(b) > w)
        w = slen(b);
    popup("", w + 2, b ? 4 : 3);
    pline(0, a);
    if (b)
        pline(1, b);
    for (;;) {
        for (i = 0; i < 2; i++) {
            scopy(tb, "[ ", sizeof(tb));
            scat(tb, jn[i], sizeof(tb));
            scat(tb, " ]", sizeof(tb));
            VioWrtStrAtt(py + (b ? 4 : 3), px + pw / 2 - 9 + 11 * i, tb, i == c ? A_INV : A_NORM);
        }
        k = getkey();
        if (k == K_LEFT || k == K_RIGHT || k == K_TAB)
            c ^= 1;
        else if (k == 'j' || k == 'J' || k == 'y' || k == 'Y')
            c = 1, k = K_ENTER;
        else if (k == 'n' || k == 'N' || k == K_ESC)
            c = 0, k = K_ENTER;
        else if (k == K_MOUSE && mev.row == py + (b ? 4 : 3)) {
            c = mev.col >= px + pw / 2;
            k = K_ENTER;
        }
        if (k == K_ENTER) {
            draw_all();
            return (int)c;
        }
    }
}

/* ---- Befehle ----------------------------------------------------------------------- */
/* Platte d darf geaendert werden? Vor der ersten Aenderung probeweise sperren */
static int editable(unsigned d)
{
    int rc;
    if (ds[d].dirty)
        return 1;
    cd = -1;
    rc = open_disk(d, 1);
    close_disk();
    cd = -1;
    if (rc == 0)
        return 1;
    if (rc == -2)
        msg("Auf dieser Festplatte sind Dateien offen, zum Beispiel die",
            "Auslagerungsdatei. Sie l\x84\xE1t sich deshalb nur ansehen;",
            "zum \x8Endern von der Setup-Diskette oder Setup-CD starten.");
    else
        msg("Die Festplatte ist nicht lesbar.", 0, 0);
    return 0;
}

static void touched(unsigned d, unsigned long start)
{
    put_back();
    ds[d].dirty = 1;
    build();
    find_row(d, start);
    draw_all();
}

static void clr_info(struct pinfo *f)
{
    f->label[0] = f->sys[0] = 0;
    f->serial = 0;
    f->isnew = 1;
}

/* Groesse aus lb: MByte, "nnn%" oder "nnG" -> Sektoren, 0 = ungueltig */
static unsigned long size_val(unsigned long avail)
{
    unsigned long v = 0, m = avail >> 11;
    unsigned i;
    for (i = 0; lb[i] >= '0' && lb[i] <= '9'; i++) {
        v = mul32(v, 10) + (lb[i] - '0');
        if (v > 2097151UL)              /* 1 TB                         */
            return 0;
    }
    if (!i || !v)
        return 0;
    if (lb[i] == '%' && !lb[i + 1])
        return v > 100 ? 0 : v == 100 ? avail : div32(mul32(avail >> 7, (unsigned)v), 100, 0) << 7;
    if (lb[i] == 'G' && !lb[i + 1]) {
        if (v > 2047)
            return 0;
        v <<= 10;
    } else if (lb[i] && !(lb[i] == 'M' && !lb[i + 1]))
        return 0;
    return v == m ? avail : v << 11;    /* alles: bis zum letzten Sektor */
}

static const char *const fsn[] = {
#ifdef CPU386
    "FAT    bis 2 GB, auch f\x81r MS-DOS und Windows",
    "FAT32  gro\xE1" "e Partitionen, ab Windows 95 OSR2",
    "HPFS   lange Namen, wie OS/2",
    "ext2   Linux (ext2 oder ext3)"
#else
    "FAT    bis 2 GB, auch f\x81r MS-DOS und Windows",
    "HPFS   lange Namen, wie OS/2"
#endif
};
static const char *const pln[] = { "Prim\x84re Partition", "Logisches Laufwerk" };

static void cmd_new(void)
{
    struct row *r = &rw_[cur];
    unsigned d = r->d, i, slot, log = r->kind == R_LFREE, mkext = 0;
    unsigned long a = r->start, avail, room = r->size, size, end;
    int fs, k;
    unsigned char t;

    if (!editable(d))
        return;
    sel(d);
    for (slot = 0; slot < 4 && pt[slot].type; slot++)
        ;
    if (!log && slot == 4) {
        msg("Alle vier Pl\x84tze der Partitionstabelle sind belegt.",
            "Weitere Laufwerke gehen nur in einer erweiterten Partition.", 0);
        return;
    }
    if (log && nlg == MAXLOG) {
        msg("Mehr logische Laufwerke sind nicht m\x94glich.", 0, 0);
        return;
    }
    if (!log && ext == 4 && room >= spt + cylsz) {
        k = choose(" Art der Partition ", pln, 2, 0);
        draw_all();
        if (k < 0)
            return;
        log = mkext = (unsigned)k;
    }
    fs = choose(" Dateisystem ", fsn, sizeof(fsn) / sizeof(fsn[0]),
#ifdef CPU386
                room >= 512UL * MB ? 1 : 0);
#else
                0);
#endif
    draw_all();
    if (fs < 0)
        return;
#ifndef CPU386
    if (fs)
        fs = FS_HPFS;
#endif
    avail = log ? room - spt : room;
    if (fs == FS_FAT && avail > FAT_MAX)
        avail = FAT_MAX;
    popup(" Gr\x94\xE1" "e ", 50, 4);
    pline(0, "MByte, GByte (z. B. 2G) oder Prozent (z. B. 50%)");
    for (;;) {
        k = input(2, "Gr\x94\xE1" "e:", ns(avail >> 11 ? avail >> 11 : 1, 0), 7);
        if (k < 0) {
            draw_all();
            return;
        }
        size = size_val(avail);
        if (size > avail && size - avail < MB)
            size = avail;
        if (size && size <= avail)
            break;
        pline(3, "Diese Gr\x94\xE1" "e ist nicht m\x94glich.");
    }
    if (mkext) {                        /* erweiterte ueber die Luecke  */
        pt[slot].start = a;
        pt[slot].size = room;
        pt[slot].boot = 0;
        pt[slot].type = ext_type(a + room);
        ext = slot;
        nlg = 0;
    }
    end = align_up((log ? a + spt : a) + size);     /* Zylinderende     */
    if (end > a + room)
        end = a + room;
    end = fat_end(fs, log ? a + spt : a, end);
    t = fat_type(fs, end - a - (log ? spt : 0), end);
    if (log) {
        k = add_logical(a, end, t);
        for (i = nlg - 1; i > (unsigned)k; i--)
            cpy(&ds[d].li[i], &ds[d].li[i - 1], sizeof(struct pinfo));
        clr_info(&ds[d].li[k]);
        a += spt;
    } else {
        pt[slot].start = a;
        pt[slot].size = end - a;
        pt[slot].boot = 0;
        pt[slot].type = t;
        clr_info(&ds[d].pi[slot]);
    }
    touched(d, a);
}

static void cmd_del(void)
{
    struct row *r = &rw_[cur];
    unsigned d = r->d, i, k = r->idx, kind = r->kind;
    unsigned long a = r->start;

    if (kind == R_EXT && ds[d].nlg &&
        !ask("Die erweiterte Partition mit allen logischen Laufwerken l\x94schen?", 0))
        return;
    if (!editable(d))
        return;
    sel(d);
    if (kind == R_LOG) {
        if (lg[k].boot == 0x80 && pt[ext].boot == 0x80)
            pt[ext].boot = 0;           /* das aktive ist weg           */
        del_logical(k);
        for (i = k; i < nlg; i++)
            cpy(&ds[d].li[i], &ds[d].li[i + 1], sizeof(struct pinfo));
    } else {
        pt[k].type = pt[k].boot = 0;
        if (kind == R_EXT) {
            ext = 4;
            nlg = 0;
        }
    }
    touched(d, a);
}

static void cmd_active(void)
{
    struct row *r = &rw_[cur];
    unsigned d = r->d, k = r->idx, i, on = !is_active(r);
    int own;

    if (on && !is_fat(row_part(r)->type) && row_part(r)->type != 0x83 &&
        row_part(r)->type != 0x0A && r->kind == R_LOG) {
        msg("Von diesem Laufwerk kann AT-DOS nicht starten.", 0, 0);
        return;
    }
    if (!editable(d))
        return;
    if (on && r->kind == R_LOG && d == 0 && !ds[d].code) {
        cd = -1;                        /* der Startcode muss der Kette */
        own = open_disk(d, 0) == 0 && own_mbr();        /* folgen       */
        close_disk();
        if (!own && ask("Logische Laufwerke startet nur der Startcode von AT-DOS.",
                        "Den Startcode der Festplatte beim Schreiben ersetzen?"))
            ds[d].code = 1;
    }
    sel(d);
    for (i = 0; i < 4; i++)
        pt[i].boot = 0;
    for (i = 0; i < nlg; i++)
        lg[i].boot = 0;
    if (on && r->kind == R_LOG)
        lg[k].boot = pt[ext].boot = 0x80;
    else if (on)
        pt[k].boot = 0x80;
    touched(d, r->start);
}

static void cmd_type(void)
{
    struct row *r = &rw_[cur];
    unsigned d = r->d, i, v, def = 0;
    static const char *t[NPICK + 1];
    struct part *p;
    int k;

    if (!editable(d))
        return;
    if (ds[d].state == DS_FS) {             /* Dateisystem ohne Tabelle    */
        if (ask("Neue Partitionstabelle anlegen? Alle Dateien auf diesem",
                "Datentr\x84ger gehen beim Schreiben verloren.")) {
            ds[d].state = DS_OK;
            ds[d].code = 1;
            sel(d);
            touched(d, 0);
        }
        return;
    }
    for (i = 0; i < NPICK; i++) {
        t[i] = types[i].n;
        if (types[i].t == row_part(r)->type)
            def = i;
    }
    t[NPICK] = "Andere Nummer";
    k = choose(" Partitionstyp ", t, NPICK + 1, def);
    draw_all();
    if (k < 0)
        return;
    if (k < NPICK)
        v = types[k].t;
    else {
        popup(" Partitionstyp ", 40, 3);
        for (;;) {
            if (input(0, "Nummer (hexadezimal):", hex2(row_part(r)->type), 2) < 0) {
                draw_all();
                return;
            }
            for (v = i = 0; lb[i]; i++)
                if (lb[i] >= '0' && lb[i] <= '9')
                    v = (v << 4) + (lb[i] - '0');
                else if (lb[i] >= 'A' && lb[i] <= 'F')
                    v = (v << 4) + (lb[i] - 'A' + 10);
                else
                    break;
            /* erweiterte und GPT entstehen nicht durch Umbenennen */
            if (v && !lb[i] && !is_ext((unsigned char)v) && v != 0xEE)
                break;
            pline(2, "Diese Nummer ist nicht m\x94glich.");
        }
    }
    sel(d);
    p = r->kind == R_LOG ? &lg[r->idx] : &pt[r->idx];
    if (p->type == v) {
        draw_all();
        return;
    }
    p->type = (unsigned char)v;
    touched(d, r->start);
}

/* Platte d schreiben -> 0; sonst Text der Ursache. "Neu einlesen" meldet
   reboot, wenn der Kernel dafuer einen Neustart braucht */
static const char *write_disk(unsigned d)
{
    unsigned i;
    int bad;
    cd = -1;
    i = (unsigned)open_disk(d, 1);
    if (i) {
        close_disk();
        return i == (unsigned)-2 ? "Darauf sind inzwischen Dateien offen."
                                 : "Die Festplatte ist nicht lesbar.";
    }
    if (tab_sum() != ds[d].sum) {
        close_disk();
        return "Ein anderes Programm hat die Tabelle ge\x84ndert.";
    }
    sel(d);
    if (ds[d].code)
        nopart = 0;                     /* neue Tabelle ist gewollt     */
    bad = ds[d].code && put_code();
    if (!bad)
        bad = write_ebrs() || write_mbr();
    for (i = 0; !bad && i < 4; i++)
        if (pt[i].type && ds[d].pi[i].isnew)
            wipe83(pt[i].start, pt[i].type);
    for (i = 0; !bad && i < nlg; i++)
        if (ds[d].li[i].isnew)
            wipe83(lg[i].start, lg[i].type);
    close_disk();
    if (DosRescanDisk(d) != 0)
        reboot = 1;
    return bad ? "Fehler beim Schreiben." : 0;
}

static const char *const ja = "JA\0";

static void cmd_write(void)
{
    unsigned d, i, n = 0, act;
    const char *e;
    static char t[40];

    for (d = 0; d < nd; d++)
        n += ds[d].dirty;
    if (!n) {
        msg("Es gibt nichts zu schreiben.", 0, 0);
        return;
    }
    popup(" Schreiben ", 66, 7);
    scopy(t, n > 1 ? "Geschrieben werden Festplatte " : "Geschrieben wird Festplatte ", sizeof(t));
    for (d = 0; d < nd; d++)
        if (ds[d].dirty) {
            if (t[slen(t) - 1] != ' ')
                scat(t, ", ", sizeof(t));
            scat(t, ns(d + 1U, 0), sizeof(t));
        }
    pline(0, t);
    pline(1, "Daten in gel\x94schten und ge\x84nderten Partitionen gehen verloren.");
    for (act = 0, i = 0; i < 4; i++)
        act |= ds[0].pt[i].type && ds[0].pt[i].boot == 0x80;
    if (!act && ds[0].dirty)
        pline(3, "Achtung: Auf Festplatte 1 ist keine Partition aktiv.");
    scopy(t, "Zum Schreiben ", sizeof(t));
    scat(t, ja, sizeof(t));
    scat(t, " eingeben:", sizeof(t));
    i = input(5, t, "", 4) == 0 && same(lb, ja);
    draw_all();
    if (!i)
        return;
    for (d = 0; d < nd; d++) {
        if (!ds[d].dirty)
            continue;
        e = write_disk(d);
        scopy(t, "Festplatte ", sizeof(t));
        scat(t, ns(d + 1U, 0), sizeof(t));
        if (e) {
            scat(t, " nicht geschrieben:", sizeof(t));
            msg(t, e, 0);
        } else
            load_one(d);
    }
    load_mounts();
    build();
    draw_all();
    for (n = 0, d = 0; d < nd; d++)
        n += ds[d].dirty;
    if (n)
        return;
    if (reboot)
        msg("Geschrieben. Die \x8Enderungen gelten erst nach einem Neustart,",
            "weil ein ge\x84ndertes Laufwerk noch benutzt wird. Er folgt beim",
            "Beenden dieses Programms.");
    else
        msg("Geschrieben. Die neue Aufteilung gilt sofort.",
            "Neue Partitionen jetzt mit FORMAT formatieren.", 0);
}

static void help(void)
{
    popup(" Hilfe ", 66, 16);
    pline(0, "Oben stehen alle Festplatten mit ihren Partitionen und dem");
    pline(1, "freien Platz, darunter die Einzelheiten zur gew\x84hlten Zeile.");
    pline(3, "Pfeil auf/ab     Zeile w\x84hlen");
    pline(4, "Pfeil links/re.  Befehl w\x84hlen, EINGABE f\x81hrt ihn aus");
    pline(5, "Buchstabe        Befehl sofort ausf\x81hren:");
    pline(6, "  N Neu   L L\x94schen   A Aktiv   T Typ   S Schreiben   E Ende");
    pline(8, "Bis zum Schreiben \x84ndert sich auf den Festplatten nichts. Danach");
    pline(9, "bekommen neue Partitionen einen Laufwerksbuchstaben und m\x81ssen");
    pline(10, "mit FORMAT formatiert werden. Unver\x84nderte Partitionen behalten");
    pline(11, "ihre Daten.");
    pline(13, "Logische Laufwerke liegen in der erweiterten Partition; CFDISK");
    pline(14, "legt sie beim ersten logischen Laufwerk selbst an.");
    getkey();
    draw_all();
}

static int cmd_quit(void)               /* 1 = beenden                  */
{
    unsigned d, n = 0;
    for (d = 0; d < nd; d++)
        n += ds[d].dirty;
    if (n && !ask("Die \x8Enderungen sind noch nicht geschrieben.",
                  "Trotzdem beenden und sie verwerfen?"))
        return 0;
    if (reboot) {
        msg("Der Computer startet jetzt neu.", 0, 0);
        DosShutdown(1);
    }
    return 1;
}

static int run(unsigned b)              /* 1 = beenden                  */
{
    if (!can(b))
        return 0;
    btn = b;
    draw_btns();
    switch (b) {
    case B_NEW:   cmd_new(); break;
    case B_DEL:   cmd_del(); break;
    case B_ACT:   cmd_active(); break;
    case B_TYPE:  cmd_type(); break;
    case B_WRITE: cmd_write(); break;
    case B_HELP:  help(); break;
    case B_QUIT:  return cmd_quit();
    }
    return 0;
}

static void move_to(unsigned n)
{
    unsigned o = cur;
    if (n >= nrow)
        n = nrow - 1;
    if (n == o)
        return;
    cur = n;
    if (cur < top || cur >= top + lrows)
        draw_list();
    else {
        draw_row(o);
        draw_row(cur);
    }
    if (can(B_NEW))                     /* freier Platz: "Neu" vorgeben  */
        btn = B_NEW;
    detail();
    draw_btns();
}

void main(void)
{
    unsigned k, i;

    DosGetArgs(tb);
    if (*skip(tb)) {
        puts("Teilt Festplatten in Partitionen auf (Vollbild).\r\n\r\n"
             "CFDISK\r\n\r\n"
             "Geschrieben wird erst nach \"Schreiben\" und einer R\x81" "ckfrage.\r\n");
        return;
    }
    for (nd = 0; nd < MAXDISK && DosDiskInfo(nd, &di) == 0; nd++)
        ;
    if (!nd) {
        puts("Keine Festplatte gefunden.\r\n");
        DosExit(1);
    }
    k = VioSetMode(1);
    rows = !FAPI_FAILED(k) && k >= 25 ? k : 25;
    lrows = rows - 12;
    VioCls();
    VioSetCurPos(0xFF, 0);
    center(rows / 2, "Festplatten werden gelesen ...", A_NORM);
    load_all();
    build();
    cur = nrow > 1;
    lclr();
    lout(rows / 2, A_NORM);
    if (MouOpen()) {
        mouse = 1;
        MouShowPtr(1);
    }
    DosSetSigHandler(on_signal, SIG_BREAK | SIG_SHUTDOWN);
    btn = B_NEW;
    draw_all();
    for (;;) {
        k = getkey();
        if (k == K_UP) {
            if (cur)
                move_to(cur - 1);
        } else if (k == K_DOWN)
            move_to(cur + 1);
        else if (k == K_HOME)
            move_to(0);
        else if (k == K_END)
            move_to(nrow - 1);
        else if (k == K_PGUP)
            move_to(cur > lrows ? cur - lrows : 0);
        else if (k == K_PGDN)
            move_to(cur + lrows);
        else if (k == K_RIGHT || k == K_TAB) {
            do
                btn = btn + 1 < NBTN ? btn + 1 : 0;
            while (!can(btn));
            draw_btns();
        } else if (k == K_LEFT || k == K_BTAB) {
            do
                btn = btn ? btn - 1 : NBTN - 1;
            while (!can(btn));
            draw_btns();
        } else if (k == K_ENTER) {
            if (run(btn))
                break;
        } else if (k == K_ESC) {
            if (run(B_QUIT))
                break;
        } else if (k == K_DEL)
            run(B_DEL);
        else if (k == K_INS)
            run(B_NEW);
        else if (k == K_F1 || k == '?')
            run(B_HELP);
        else if (k == K_MOUSE) {
            if (mev.row >= 3 && mev.row < 3 + lrows && top + mev.row - 3 < nrow)
                move_to(top + mev.row - 3);
            else if (mev.row == rows - 3) {
                for (i = 0; i < NBTN; i++)
                    if (bcol[i] && mev.col >= bcol[i] && mev.col < bcol[i] + slen(bname[i]) + 2)
                        break;
                if (i < NBTN && run(i))
                    break;
            }
        } else if (k > ' ' && k < 0x80) {
            for (i = 0; bkey[i] && bkey[i] != up((char)k); i++)
                ;
            if (bkey[i] && run(i))
                break;
        }
    }
    close_disk();
    VioSetMode(0);
}
