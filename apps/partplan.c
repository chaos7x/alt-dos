/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Aufteilung aller Festplatten im Speicher: einlesen, als Zeilen zeigen,
 * aendern, schreiben (bis 24.12.2026 Teil von task_cfdisk.c, seitdem
 * gemeinsam fuer CFDISK und DISKMAN). Ohne eigene Meldungen - die Programme
 * fragen und melden selbst, eins im Textmodus, eins in der Oberflaeche.
 */
#define FAPI_NO_IMPL                    /* Hilfsroutinen stehen im Programm */
#include "fapi.h"
#include "util.h"
#include "partplan.h"

struct dsk ds[MAXDISK];
struct row rw_[MAXROW];
struct mnt mt[32];
unsigned nd, nrow, nmnt, cur;
int cd = -1;                            /* Platte in pt[]/lg[] (sel)    */
static char tb[128];

void cpy(void *d, const void *s, unsigned n)
{
    char *a = d;
    const char *b = s;
    while (n--)
        *a++ = *b++;
}

/* Groesse lesbar: "720 KB", "504 MB", "37,2 GB" -> tb2 */
char tb2[16];
char *size_str(unsigned long s)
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
        if (v < 100) {                  /* hoechstens 7 Zeichen (Spalte) */
            scat(tb2, ",", sizeof(tb2));
            scat(tb2, ns(rest, 0), sizeof(tb2));
        }
        scat(tb2, " GB", sizeof(tb2));
    }
    return tb2;
}

char *hex2(unsigned char v)
{
    static char h[3];
    h[0] = "0123456789ABCDEF"[v >> 4];
    h[1] = "0123456789ABCDEF"[v & 15];
    return h;
}

/* ---- Partitionstypen ------------------------------------------------------ */
const struct ptype types[] = {
    { 0x01, "FAT12" }, { 0x04, "FAT16 bis 32 MB" }, { 0x06, "FAT16" },
    { 0x0E, "FAT16 (LBA)" }, { 0x0B, "FAT32" }, { 0x0C, "FAT32 (LBA)" },
    { 0x07, "HPFS/NTFS/exFAT" }, { 0x83, "Linux" }, { 0x82, "Linux Swap" },
                                        /* bis hier (NPICK) in der Auswahl */
    { 0x05, "Erweitert" }, { 0x0F, "Erweitert (LBA)" }, { 0x85, "Linux erweitert" },
    { 0x0A, "OS/2 Bootmanager" }, { 0x12, "Diagnose" }, { 0x63, "Unix" },
    { 0x64, "NetWare" }, { 0x65, "NetWare" }, { 0xA5, "BSD" }, { 0xA6, "OpenBSD" },
    { 0xA9, "NetBSD" }, { 0xBE, "Solaris Start" }, { 0xBF, "Solaris" },
    { 0xEE, "GPT-Schutz" }, { 0xEF, "EFI" }
};
#define NTYPES (sizeof(types) / sizeof(types[0]))

const struct ptype gtypes[] = {
    { GT_DATA, "Daten" }, { GT_LINUX, "Linux" }, { GT_SWAP, "Linux Swap" },
    { GT_EFI, "EFI-System" }, { GT_RECOV, "Wiederherstellung" },
    { GT_MSR, "MS reserviert" }, { GT_BIOS, "BIOS-Start (GRUB)" }
};

const char *type_str(unsigned d, unsigned char t)
{
    unsigned i;
    if (ds[d].gpt) {
        for (i = 0; i < NGPICK; i++)
            if (gtypes[i].t == t)
                return gtypes[i].n;
        return "Unbekannt";
    }
    for (i = 0; i < NTYPES; i++)
        if (types[i].t == t)
            return types[i].n;
    return "Unbekannt";
}

/* ---- Platten einlesen ----------------------------------------------------- */
/* Tabelle der Platte d nach pt[]/lg[] holen bzw. von dort zuruecklegen */
void sel(unsigned d)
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
    mbr_secs = p->mbr_secs;
    raw_secs = p->raw_secs;
    gfirst = p->gfirst;
    glast = p->glast;
    gnum = p->gnum;
    gpt = p->gpt;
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
    unsigned s = (unsigned)gpt, i;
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

const char s_half[] = "unfertig";      /* UGROW wurde unterbrochen       */

/* Bezeichnung und Dateisystem vom Datentraeger */
static void probe(struct pinfo *q, struct part *p)
{
    unsigned i;
    vol_info(p->start, q->label, q->sys);
    q->serial = vol_serial;
    q->isnew = q->fmt = q->quick = q->mk = q->ml = q->grow = 0;
    if (rw(p->start, 0) == 0 && is_magic("ATGROW1")) {  /* UGROW wurde      */
        scopy(q->sys, s_half, 10);                      /* unterbrochen     */
        return;
    }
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
    q->serial = ((unsigned long)sec[0x68] << 24) | ((unsigned long)sec[0x69] << 16) |
                ((unsigned)sec[0x6A] << 8) | sec[0x6B];     /* wie EXT.IFS */
    scopy(q->sys, sec[0x60] & 0x40 ? "ext4" : sec[0x5C] & 4 ? "ext3" : "ext2", 10);
    for (i = 0; i < 11; i++)
        q->label[i] = (char)sec[0x78 + i];
    q->label[11] = 0;
}

void load_mounts(void)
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
        m->type = fsi.ptype;
        m->start = fsi.hidden;
        m->size = fsi.sectors;
        for (i = 0; i < sizeof(m->fs); i++)
            m->fs[i] = fsi.fsname[i];
    }
}

/* p kann im Plan schon laenger sein als das eingehaengte Laufwerk */
struct mnt *mount_of(unsigned d, struct part *p)
{
    unsigned i;
    for (i = 0; i < nmnt; i++)
        if (mt[i].disk == d && mt[i].start == p->start && mt[i].size <= p->size)
            return &mt[i];
    return 0;
}

void load_one(unsigned d)
{
    struct dsk *p = &ds[d];
    unsigned i;
    p->state = DS_OK;
    p->dirty = p->code = p->gpt = p->gfix = 0;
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
    p->gpt = gpt == GPT_OK || gpt == GPT_BIG;
    p->gfix = p->gpt && gp.fix;
    if (gpt == GPT_BAD)
        p->state = DS_BAD;
    if (nopart)
        p->state = DS_FS;
    if (lg_more)
        p->state = DS_MANY;
    if (gpt == GPT_BIG)
        p->state = DS_GPT;
    p->mbr_secs = mbr_secs;
    p->raw_secs = raw_secs;
    p->gfirst = gfirst;
    p->glast = glast;
    p->gnum = gnum;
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

void load_all(void)
{
    unsigned d;
    nd = count_disks();
    if (nd > MAXDISK)
        nd = MAXDISK;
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

void build(void)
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
void find_row(unsigned d, unsigned long start)
{
    unsigned i;
    for (i = 0; i < nrow; i++)
        if (rw_[i].d == d && rw_[i].kind != R_DISK && rw_[i].start <= start)
            cur = i;
}

struct part *row_part(struct row *r)
{
    return r->kind == R_LOG ? &ds[r->d].lg[r->idx] : &ds[r->d].pt[r->idx];
}

struct pinfo *row_info(struct row *r)
{
    return r->kind == R_LOG ? &ds[r->d].li[r->idx] : &ds[r->d].pi[r->idx];
}

unsigned part_no(struct row *r)
{
    if (ds[r->d].gpt)
        return (unsigned)row_part(r)->ebr + 1;
    return r->kind == R_LOG ? r->idx + 5U : r->idx + 1U;
}

int is_part(struct row *r)
{
    return r->kind == R_PRI || r->kind == R_LOG;
}

/* startet das BIOS von hier? logisch: auch die erweiterte ist aktiv */
int is_active(struct row *r)
{
    struct dsk *p = &ds[r->d];
    if (p->gpt)
        return r->kind == R_LOG && p->lg[r->idx].boot != 0;
    if (r->kind == R_LOG)
        return p->lg[r->idx].boot == 0x80 && p->pt[p->ext].boot == 0x80;
    return r->kind == R_PRI && p->pt[r->idx].boot == 0x80;
}

/* Einhaengepunkt nach out: "D:" oder "C:\DATEN"; 0 = nicht eingehaengt */
int mount_str(struct row *r, char *out)
{
    struct mnt *m = is_part(r) ? mount_of(r->d, row_part(r)) : 0;
    if (!m)
        return 0;
    if (m->joined && DosQJoin(m->drive, out) == 0)
        return 1;
    out[0] = (char)('A' + m->drive);
    out[1] = ':';
    out[2] = 0;
    return m->drive < 26;
}

static void clr_info(struct pinfo *f)
{
    f->label[0] = f->sys[0] = 0;
    f->serial = 0;
    f->isnew = 1;
    f->fmt = f->quick = f->mk = f->ml = f->grow = 0;
}

/* Groesse aus s: MByte, "nnn%" oder "nnG" -> Sektoren, 0 = ungueltig */
unsigned long size_val(const char *s, unsigned long avail)
{
    unsigned long v = 0, m = avail >> 11;
    unsigned i;
    for (i = 0; s[i] >= '0' && s[i] <= '9'; i++) {
        v = mul32(v, 10) + (s[i] - '0');
        if (v > 2097151UL)              /* 1 TB                         */
            return 0;
    }
    if (!i || !v)
        return 0;
    if (s[i] == '%' && !s[i + 1])
        return v > 100 ? 0 : v == 100 ? avail : div32(mul32(avail >> 7, (unsigned)v), 100, 0) << 7;
    if (s[i] == 'G' && !s[i + 1]) {
        if (v > 2047)
            return 0;
        v <<= 10;
    } else if (s[i] && !(s[i] == 'M' && !s[i + 1]))
        return 0;
    return v == m ? avail : v << 11;    /* alles: bis zum letzten Sektor */
}

/* ---- Aendern ------------------------------------------------------------- */
int plan_lock(unsigned d)               /* vor der ersten Aenderung probeweise sperren */
{
    int rc;
    if (ds[d].dirty)
        return 0;
    rc = open_disk(d, 1);
    if (rc == -2)                       /* Dateien offen (Startplatte)  */
        rc = open_disk(d, 2);
    close_disk();
    cd = -1;
    return rc;
}

static void touched(unsigned d, unsigned long start)
{
    put_back();
    ds[d].dirty = 1;
    build();
    find_row(d, start);
}

static unsigned free_slot(unsigned d)
{
    unsigned i;
    for (i = 0; i < 4 && ds[d].pt[i].type; i++)
        ;
    return i;
}

int plan_can_new(struct row *r)
{
    if (r->kind == R_LFREE || ds[r->d].gpt)
        return ds[r->d].nlg == MAXLOG ? PN_LFULL : PN_OK;
    return free_slot(r->d) == 4 ? PN_FULL : PN_OK;
}

int plan_can_log(struct row *r)
{
    struct dsk *p = &ds[r->d];
    return r->kind == R_FREE && !p->gpt && p->ext == 4 && r->size >= p->spt + p->cylsz;
}

unsigned long plan_room(struct row *r, int log, int fs)
{
    unsigned long avail = log || r->kind == R_LFREE ? r->size - ds[r->d].spt : r->size;
    return fs == FS_FAT && avail > FAT_MAX ? FAT_MAX : avail;
}

struct pinfo *plan_new(struct row *r, int log, int fs, unsigned long size)
{
    unsigned d = r->d, i, slot = free_slot(d);
    unsigned long a = r->start, room = r->size, end;
    unsigned char t;
    struct pinfo *f;
    int k;

    sel(d);
    if (gpt) {
        end = align_up(a + size);
        if (end > a + room)
            end = a + room;
        end = fat_end(fs, a, end);
        k = add_gpt(a, end - a, fat_type(fs, 0, 0));
        f = &ds[d].li[k < 0 ? 0 : k];   /* voll: plan_can_new hat gewarnt */
        clr_info(f);
        touched(d, a);
        return f;
    }
    if (r->kind == R_LFREE)
        log = 1;
    else if (log) {                     /* erweiterte ueber die Luecke  */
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
        f = &ds[d].li[k];
        a += spt;
    } else {
        pt[slot].start = a;
        pt[slot].size = end - a;
        pt[slot].boot = 0;
        pt[slot].type = t;
        f = &ds[d].pi[slot];
    }
    clr_info(f);
    touched(d, a);
    return f;
}

void plan_del(struct row *r)
{
    unsigned d = r->d, i, k = r->idx, kind = r->kind;
    unsigned long a = r->start;

    sel(d);
    if (kind == R_LOG) {
        if (!gpt && lg[k].boot == 0x80 && pt[ext].boot == 0x80)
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

int plan_own_code(struct row *r)
{
    int own;
    /* MBR: nur die erste Platte startet; GPT (alle Partitionen sind R_LOG):
       jede, das BIOS einer VM waehlt frei */
    if (r->kind != R_LOG || (r->d && !ds[r->d].gpt) || ds[r->d].code)
        return 1;
    own = open_disk(r->d, 0) == 0 && own_mbr();    /* der Startcode muss der  */
    close_disk();                               /* Kette folgen            */
    cd = -1;
    return own;
}

void plan_active(struct row *r, int on)
{
    unsigned i;
    sel(r->d);
    for (i = 0; i < 4; i++)
        pt[i].boot = 0;
    for (i = 0; i < nlg; i++)
        lg[i].boot = 0;
    if (on && r->kind == R_LOG) {
        lg[r->idx].boot = 0x80;
        if (!gpt)
            pt[ext].boot = 0x80;
    } else if (on)
        pt[r->idx].boot = 0x80;
    touched(r->d, r->start);
}

int plan_type(struct row *r, unsigned char t)
{
    struct part *p;
    sel(r->d);
    p = r->kind == R_LOG ? &lg[r->idx] : &pt[r->idx];
    if (p->type == t)
        return 0;
    p->type = t;
    touched(r->d, r->start);
    return 1;
}

/* Ende des freien Platzes direkt hinter r (sel(r->d) ist gewaehlt) */
static unsigned long grow_end(struct row *r)
{
    unsigned long end = r->start + r->size, hi, e = end, a;
    unsigned i;
    if (r->kind == R_LOG) {
        hi = gpt ? glast + 1 : pt[ext].start + pt[ext].size;
        for (i = 0; i < nlg; i++) {
            a = gpt ? lg[i].start : lg[i].ebr;
            if (a >= end && a < hi)
                hi = a;
        }
        e = gpt ? 0 : pt[ext].start + pt[ext].size;
        if (hi != e)
            e = 0;                      /* dahinter liegt noch etwas      */
    }
    if (e) {                            /* primaer oder letztes logisches */
        hi = di.sectors;
        for (i = 0; i < 4; i++)
            if (pt[i].type && pt[i].start >= e && pt[i].start < hi)
                hi = pt[i].start;
    }
    return hi < end || hi - end < MB ? end : hi;
}

unsigned long plan_grow_room(struct row *r)
{
    sel(r->d);
    return grow_end(r) - r->start;
}

void plan_grow(struct row *r, unsigned long size)
{
    unsigned long hi, end, lim;
    struct part *p;
    sel(r->d);
    hi = grow_end(r);
    end = align_up(r->start + size);    /* Zylinderende bzw. 1 MB         */
    if (end > hi)
        end = hi;
    p = r->kind == R_LOG ? &lg[r->idx] : &pt[r->idx];
    p->size = end - p->start;
    if (!gpt) {
        lim = (unsigned long)cylsz << 10;       /* CHS reicht bis hier    */
        if (p->type == 0x04 && p->size >= 65536UL)
            p->type = 0x06;
        if (end > lim && p->type == 0x06 && r->kind != R_LOG)
            p->type = 0x0E;
        if (end > lim && p->type == 0x0B)
            p->type = 0x0C;
        if (r->kind == R_LOG && end > pt[ext].start + pt[ext].size) {
            pt[ext].size = end - pt[ext].start;
            if (end > lim)
                pt[ext].type = 0x0F;
        }
    }
    touched(r->d, r->start);
}

int plan_can_table(unsigned d)
{
    unsigned i;
    if (ds[d].state != DS_OK)
        return ds[d].state == DS_BAD ||
               ds[d].state == DS_FS && ds[d].raw_secs >= 4096;
    for (i = 0; i < 4 && !ds[d].pt[i].type; i++)
        ;
    return i == 4 && !ds[d].nlg && ds[d].raw_secs >= 4096;
}

void plan_table(unsigned d, int to_gpt)
{
    struct dsk *p = &ds[d];
    unsigned i;
    cd = -1;
    for (i = 0; i < 4; i++)
        p->pt[i].type = p->pt[i].boot = 0;
    p->nlg = 0;
    p->ext = 4;
    p->state = DS_OK;
    p->gpt = (unsigned char)to_gpt;
    p->code = 1;                        /* jede hat ihren Startcode      */
    if (to_gpt) {
        p->cylsz = 2048;
        p->sectors = p->raw_secs;
        p->gfirst = 34;
        p->glast = p->raw_secs - 34;
        p->gnum = GPT_MAXENT;
    } else {
        p->cylsz = p->heads * p->spt;
        p->sectors = p->mbr_secs;
    }
    sel(d);
    touched(d, 0);
}

/* ---- Schreiben ------------------------------------------------------------ */
/* Die Platte wird benutzt (meist die, von der AT-DOS laeuft): nur die
   Laufwerke sperren, deren Partition wegfaellt oder sich aendert ->
   Zahl der Handles in lh[] oder -1 (eins davon ist in Benutzung) */
#define MAXLOCK 12
static unsigned lh[MAXLOCK];

static int is_dosfat(unsigned char t)
{
    return is_fat(t) && t != 0x07;
}

static int same_part(struct part *p, struct pinfo *f, struct mnt *m)
{
    if (!p->type || p->start != m->start)
        return 0;
    if (p->size == m->size)
        return p->type == m->type;
    return p->size > m->size && !f->isnew &&    /* verlaengert: bleibt    */
           (p->type == m->type || (!gpt && is_dosfat(p->type) && is_dosfat(m->type)));
}

static void unlock_gone(int n)
{
    while (n > 0)
        DosClose(lh[--n]);
}

/* Freier Laufwerksbuchstabe ab C: (auch kein SUBST und kein Netz) oder -1 */
int free_letter(void)
{
    int d;
    for (d = 2; d < 26 && !letter_free(d); d++)
        ;
    return d < 26 ? d : -1;
}

int letter_free(int d)
{
    return DosQFSInfo(d | QFS_HIDDEN | QFS_NOPROBE, &fsi) != 0 && DosQSubst(d, tb) != 0;
}

/* Eingehaengtes Laufwerk ansprechbar machen: nicht mehr als Ordner und mit
   Buchstaben (formatieren, sperren) -> 0 oder Fehler */
int mnt_letter(struct mnt *m)
{
    int d;
    if (m->joined) {
        if (DosJoin(m->drive, 0) != 0)
            return -1;
        m->joined = 0;
    }
    if (m->drive < 26)
        return 0;
    d = free_letter();
    if (d < 0 || DosAssignDrive(m->drive, d) != 0)
        return -1;
    m->drive = (unsigned char)d;
    return 0;
}

/* eingehaengt, aber so nicht mehr in der neuen Tabelle (pt[], lg[])? */
static int is_gone(struct mnt *m, unsigned d)
{
    unsigned k;
    if (m->disk != d)
        return 0;
    for (k = 0; k < 4; k++)
        if (same_part(&pt[k], &ds[d].pi[k], m))
            return 0;
    for (k = 0; k < nlg; k++)
        if (same_part(&lg[k], &ds[d].li[k], m))
            return 0;
    return 1;
}

static int lock_gone(unsigned d)
{
    unsigned i;
    int n = 0;
    for (i = 0; i < nmnt; i++)
        if (is_gone(&mt[i], d)) {
            if (n == MAXLOCK ||
                FAPI_FAILED(lh[n] = DosOpenDrive(mt[i].drive, DRV_OPEN_LOCK))) {
                unlock_gone(n);
                return -1;
            }
            n++;
        }
    return n;
}

static void wipe(struct part *p, struct pinfo *f)
{
    if (p->type && f->isnew)            /* wird formatiert: alte Reste weg, */
        /* sonst ohne Buchstabe */
        wipe83(p->start, f->fmt || gpt ? 0x83 : p->type);
}

int plan_write(unsigned d, int *reboot)
{
    unsigned i;
    int bad, n = 0;
    cd = -1;
    bad = open_disk(d, 0) != 0;
    i = tab_sum();
    close_disk();
    if (bad || i != ds[d].sum)
        return bad ? PW_READ : PW_FOREIGN;
    load_mounts();
    sel(d);                             /* was wegfaellt, darf nicht als  */
    for (i = 0; i < nmnt; i++)          /* Ordner haengen                 */
        if (is_gone(&mt[i], d) && mnt_letter(&mt[i]))
            return PW_INUSE;
    cd = -1;
    i = (unsigned)open_disk(d, 1);
    if (i == (unsigned)-2) {
        i = (unsigned)open_disk(d, 2);
        n = 1;
    }
    if (i) {
        close_disk();
        return i == (unsigned)-2 ? PW_BUSY : PW_READ;
    }
    if (tab_sum() != ds[d].sum) {
        close_disk();
        return PW_FOREIGN;
    }
    sel(d);
    if (n && (n = lock_gone(d)) < 0) {
        close_disk();
        return PW_INUSE;
    }
    if (ds[d].code)
        nopart = 0;                     /* neue Tabelle ist gewollt (DS_FS) */
    bad = ds[d].code && put_code();
    if (!bad)
        bad = gpt ? write_gpt() : write_ebrs() || write_mbr() || leave_gpt();
    for (i = 0; !bad && i < 4; i++)
        wipe(&pt[i], &ds[d].pi[i]);
    for (i = 0; !bad && i < nlg; i++)
        wipe(&lg[i], &ds[d].li[i]);
    close_disk();
    unlock_gone(n);
    if (DosRescanDisk(d) != 0)
        *reboot = 1;
    return bad ? PW_WRITE : PW_OK;
}
