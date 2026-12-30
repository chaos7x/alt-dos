/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UHPFS.EXE /CONVERT - FAT12/16/32 in HPFS umwandeln, ohne Daten zu
 * verschieben (eingebunden in task_uhpfs.c, gestartet von CONVERT.EXE):
 *
 *   CONVERT X: /FS:HPFS  ->  CHKDSK X:, dann UHPFS X: /CONVERT
 *
 * Die Dateien bleiben, wo sie sind: jede Clusterkette wird zu HPFS-
 * Bereichen (bis 8 im Fnode, sonst bis 12 Anodes zu 40 = 480 Bereiche).
 * Nur Cluster, die auf festen Stellen des HPFS liegen (Bitmap jedes
 * 8-MB-Bands, letzter Sektor), werden vorher in freie Cluster kopiert.
 * Fnodes, Dnodes, Anodes, Verzeichnisband und die uebrigen Verwaltungs-
 * daten entstehen in Clustern, die in der FAT frei sind - die FAT selbst
 * wird bis zum Schluss nicht angeruehrt. Bricht die Umwandlung vorher
 * ab (Platz, Fehler), ist das Laufwerk unveraendert FAT. Erst ganz am
 * Ende werden die festen Stellen geschrieben: Bitmaps der Baender,
 * Bitmap-Verzeichnis, Spareblock, Superblock und zuletzt der Bootsektor
 * (Bootblock aus HPFSBOOT.BIN, wenn CONVERT ihn mitgibt), danach der
 * Partitionstyp 07h. Nur dieser letzte Schritt ist nicht abgesichert.
 *
 * Namen: lange VFAT-Namen werden (ueber Codepage 437) zu HPFS-Namen,
 * sonst der 8.3-Name (Kleinschreibung nach NT-Kennung). Lange Namen aus
 * EA DATA. SF (Saetze wie kernel/fat.c) liest die Umwandlung direkt
 * (10.12.2026; vorher erst CONVERT /LFN:VFAT - der feste Stamm von
 * FAT12/16 fasst nur 512 Eintraege, und ein Abbruch liess VFAT zurueck).
 * Die Datei selbst wird nicht uebernommen, ihre Cluster sind im HPFS frei.
 * Verzeichnisse: der Dnode-B-Baum wird von unten nach oben aus den
 * sortierten Eintraegen gebaut (wie tools/mkhpfs.py).
 */

#define CV_MAXEXT  480                  /* 12 Anodes zu 40 Bereichen     */
#define CV_MAXREC  2048                 /* Eintraege je Verzeichnis      */
#define CV_MAXGRP  256                  /* Dnodes je Ebene               */
#define CV_DCAP    (2048 - 20 - 36)     /* Platz fuer Eintraege je Dnode */

static unsigned long f_res, f_fatsz, f_root, f_rootsec, f_data, f_nclus, f_rootclus, f_end;
static unsigned f_spc, f_sh, f_type, cv_err;
static unsigned char fc[1024];
static unsigned long fc_sec = 0xFFFFFFFFUL;
static unsigned useds2[NBMSEG];         /* waehrend der Umwandlung belegt */
static unsigned long remap_c[512], remap_s[512];
static unsigned nremap;
static unsigned long cv_files, cv_dirs, cv_moved;
static unsigned char hb[8192];          /* Bootblock aus HPFSBOOT.BIN    */
static int have_hb;
static unsigned char cvlabel[12];
static unsigned long cvserial;

/* Unicode -> CP437 fuer lange VFAT-Namen (80h-FFh) */
static const unsigned short cv437u[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0
};
static const unsigned char lfnpos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };

static void cv_fail(const char *m)
{
    if (!cv_err) {
        puts(m);
        puts("\r\n");
    }
    cv_err = 1;
}

/* FAT-Datum/-Zeit -> Sekunden seit 1970 (Ortszeit, wie HPFS) */
static unsigned long dos2unix(unsigned dd, unsigned tm)
{
    static const unsigned char md[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    unsigned y = 1980 + (dd >> 9), m = (dd >> 5) & 15, d = dd & 31, k;
    unsigned long days = 0;
    if (m < 1 || m > 12)
        m = 1;
    if (!d)
        d = 1;
    for (k = 1970; k < y; k++)
        days += SCHALT(k) ? 366 : 365;
    for (k = 0; k + 1 < m; k++)
        days += md[k] + (k == 1 && SCHALT(y));
    days += d - 1;
    return (mul16(days, 43200) << 1) + mul16(tm >> 11, 3600) +
           ((tm >> 5) & 63) * 60U + (tm & 31) * 2U;
}

/* ---- FAT lesen ----------------------------------------------------------- */
#define F_BAD 0x0FFFFFF7UL
#define F_EOC 0x0FFFFFF8UL

static unsigned long fat_get(unsigned long c)
{
    unsigned long off, s, v;
    unsigned o;
    if (f_type == 12)
        off = c + (c >> 1);
    else if (f_type == 16)
        off = c << 1;
    else
        off = c << 2;
    s = f_res + (off >> 9);
    o = (unsigned)off & 511;
    if (s != fc_sec) {
        if (rd_secs(s, fc, 2)) {
            cv_fail("Lesefehler in der FAT.");
            return F_BAD;
        }
        fc_sec = s;
    }
    if (f_type == 12) {
        v = rd16(fc + o);
        v = (c & 1) ? v >> 4 : v & 0xFFF;
        if (v >= 0xFF7)
            v += 0x0FFFF000UL;
    } else if (f_type == 16) {
        v = rd16(fc + o);
        if (v >= 0xFFF7)
            v += 0x0FFF0000UL;
    } else
        v = rd32(fc + o) & 0x0FFFFFFFUL;
    return v;
}

static unsigned long c2s(unsigned long c)
{
    unsigned i;
    for (i = 0; i < nremap; i++)
        if (remap_c[i] == c)
            return remap_s[i];
    return f_data + ((c - 2) << f_sh);
}

/* zweite Bitmap: Ziele verschobener Cluster (nicht "benutzt" im HPFS) */
static unsigned char __far *bm2(unsigned long s, unsigned char *mask)
{
    *mask = (unsigned char)(1 << ((unsigned)s & 7));
    return (unsigned char __far *)MK_FP(useds2[(unsigned)(s >> 19)], (unsigned)(s >> 3) & 0xFFFF);
}

/* Sektor s jetzt nicht verfuegbar? 1 = schon vergeben/fest, 2 = Cluster
   in der FAT belegt (ganzer Cluster), 0 = frei */
static int busy(unsigned long s)
{
    unsigned char m;
    if (s < f_data || getbit(s) || (*bm2(s, &m) & m))
        return 1;
    if (s >= f_end)
        return 0;
    return fat_get(((s - f_data) >> f_sh) + 2) != 0 ? 2 : 0;
}

/* cnt zusammenhaengende Sektoren ab hint (ausgerichtet); tmp = 1: nur fuer
   die Umwandlung (zweite Bitmap) -> Sektor, 0 = kein Platz */
static unsigned long cv_alloc(unsigned long cnt, unsigned long hint, unsigned align, int tmp)
{
    unsigned long s = hint, k;
    unsigned char m;
    int wrapped = 0, fb2 = 0;
    if (s < f_data)
        s = f_data;
    hint = s;
    for (;;) {
        if (cv_err)
            return 0;
        if (align > 1)
            s = (s + align - 1) & ~(unsigned long)(align - 1);
        if (wrapped && s >= hint)
            return 0;
        if (s + cnt > n - 1) {
            if (wrapped)
                return 0;
            wrapped = 1;
            s = f_data;
            continue;
        }
        for (k = 0; k < cnt && !(fb2 = busy(s + k)); k++)
            ;
        if (k == cnt) {
            for (k = 0; k < cnt; k++)
                if (tmp)
                    *bm2(s + k, &m) |= m;
                else
                    setbit(s + k);
            if (!tmp)
                nused += cnt;
            return s;
        }
        s += k + 1;
        if (fb2 == 2 && s < f_end && f_spc > 1) /* FAT-belegt: ganzer Cluster */
            s = f_data + ((((s - f_data) + f_spc - 1) >> f_sh) << f_sh);
    }
}

static unsigned long cv_one(unsigned long hint, unsigned align, unsigned cnt)
{
    unsigned long s = cv_alloc(cnt, hint, align, 0);
    if (!s)
        cv_fail("Zu wenig freier Platz f\x81r die HPFS-Verwaltungsdaten - nichts ge\x84ndert.");
    return s;
}

/* ---- Cluster auf festen Stellen verschieben --------------------------- */
static void relocate(unsigned long s)
{
    unsigned long c, v, t, k;
    unsigned i, m;
    if (s < f_data || s >= f_end)
        return;
    c = ((s - f_data) >> f_sh) + 2;
    for (i = 0; i < nremap; i++)
        if (remap_c[i] == c)
            return;
    v = fat_get(c);
    if (!v)
        return;
    if (v == F_BAD) {
        cv_fail("Ein fehlerhafter Cluster liegt an einer festen Stelle des HPFS - nicht m\x94glich.");
        return;
    }
    if (nremap >= 512) {
        cv_fail("Zu viele Cluster zu verschieben.");
        return;
    }
    t = cv_alloc(f_spc, s, 1, 1);
    if (!t) {
        cv_fail("Zu wenig freier Platz - nichts ge\x84ndert.");
        return;
    }
    for (k = 0; k < f_spc; k += m) {
        m = f_spc - k > 8 ? 8 : (unsigned)(f_spc - k);
        if (rd_secs(f_data + ((c - 2) << f_sh) + k, zb, m) || wr_secs(t + k, zb, m)) {
            cv_fail("Lese-/Schreibfehler beim Verschieben.");
            return;
        }
    }
    remap_c[nremap] = c;
    remap_s[nremap++] = t;
    cv_moved++;
}

/* Fehlerhafte Cluster der FAT: im HPFS belegt und in der Schadliste.
   -> Sektoren; w = 0 zaehlen und belegen, 1 Liste schreiben */
#define CV_NBL 64                       /* Bloecke der Liste             */
static unsigned long cv_bl[CV_NBL];

static unsigned long cv_bad(int w)
{
    unsigned long c, s, k = 0;
    unsigned i, j = 0, bl = 0;
    if (w)
        zero(bb, 2048);
    for (c = 2; c < f_nclus + 2 && !cv_err; c++) {
        if (fat_get(c) != F_BAD || cv_err)
            continue;
        s = f_data + ((c - 2) << f_sh);
        for (i = 0; i < f_spc; i++, s++) {
            if (s >= n)
                break;
            k++;
            if (!w) {
                if (!getbit(s)) {
                    setbit(s);
                    nused++;
                }
                continue;
            }
            if (j == 511) {
                wr32(bb, cv_bl[bl + 1]);
                if (wr_secs(cv_bl[bl++], bb, 4))
                    cv_err = 1;
                zero(bb, 2048);
                j = 0;
            }
            wr32(bb + 4 + 4 * j++, s);
        }
    }
    if (w && wr_secs(cv_bl[bl], bb, 4))
        cv_err = 1;
    return k;
}

/* ---- Verzeichnis lesen (Sektor fuer Sektor) ----------------------------- */
static unsigned long rd_clus, rd_sec, rd_left;
static unsigned rd_in;
static unsigned long rd_guard;

static void dir_open(unsigned long clus)
{
    rd_clus = clus;
    rd_in = 0;
    rd_guard = 0;
    if (!clus) {                        /* fester Stamm (FAT12/16)       */
        rd_sec = f_root;
        rd_left = f_rootsec;
    } else {
        rd_sec = c2s(clus);
        rd_left = f_spc;
    }
}

/* naechster Sektor nach fb -> 0, 1 = Ende */
static int dir_sec(void)
{
    if (!rd_left) {
        if (!rd_clus)
            return 1;
        rd_clus = fat_get(rd_clus);
        if (rd_clus >= F_EOC)
            return 1;
        if (rd_clus < 2 || rd_clus >= f_nclus + 2 || ++rd_guard > f_nclus) {
            cv_fail("Verzeichniskette besch\x84" "digt - zuerst CHKDSK /F.");
            return 1;
        }
        rd_sec = c2s(rd_clus);
        rd_left = f_spc;
    }
    if (rd_secs(rd_sec, fb, 1)) {
        cv_fail("Lesefehler in einem Verzeichnis.");
        return 1;
    }
    rd_sec++;
    rd_left--;
    return 0;
}

/* ---- Namen -------------------------------------------------------------- */
static unsigned short lfn[260];
static unsigned lfn_n, lfn_ok;
static unsigned char lfn_sum;

static int is_long(const unsigned char *nm, unsigned k)
{
    unsigned i, dot = 0xFFFF, b;
    for (i = 0; i < k; i++) {
        unsigned char c = nm[i];
        if (c == '.') {
            if (dot != 0xFFFF)
                return 1;
            dot = i;
        } else if (c == ' ' || c == '"' || c == '*' || c == '+' || c == ',' || c == '/' ||
                   c == ':' || c == ';' || c == '<' || c == '=' || c == '>' || c == '?' ||
                   c == '[' || c == '\\' || c == ']' || c == '|')
            return 1;
    }
    b = dot == 0xFFFF ? k : dot;
    return !b || b > 8 || (dot != 0xFFFF && k - dot - 1 > 3);
}

/* ---- lange Namen aus EA DATA. SF ----------------------------------------
   Saetze in Einheiten zu 32 Byte: 0 'L' (CP437) / 'W' (UTF-16; klein =
   schon nach VFAT uebertragen), 1 Laenge in Einheiten, 2 Startcluster des
   Verzeichnisses (0 = Stamm), 6 8.3-Name, 17 Zeichen, ab 18 der Name.
   Die Datei (bis 256 KB) liegt in bis zu vier Segmenten; je Verzeichnis
   eine Liste der Saetze (Offsets, bis 16.384) in ea_lsel. */
#define EA_NSEG 4
static unsigned ea_seg[EA_NSEG], ea_lsel, ea_ln;
static unsigned long ea_len;

static unsigned char __far *ea_p(unsigned long o)
{
    return (unsigned char __far *)MK_FP(ea_seg[(unsigned)(o >> 16)], (unsigned)o);
}

static unsigned long ea_rd32(const unsigned char __far *p)
{
    return p[2] | ((unsigned long)p[3] << 8) | ((unsigned long)p[4] << 16) |
           ((unsigned long)p[5] << 24);
}

/* EA DATA. SF im Stamm suchen und laden; 0 = keine oder geladen */
static int ea_load(void)
{
    static const unsigned char n83[11] = { 'E', 'A', ' ', 'D', 'A', 'T', 'A', ' ', 'S', 'F', ' ' };
    unsigned i, k, m;
    unsigned long c = 0, size = 0, o, sec, guard = 0;
    int found = 0;
    dir_open(f_type == 32 ? f_rootclus : 0);
    while (!found && !cv_err && !dir_sec())
        for (i = 0; i < 512 && !found; i += 32) {
            if (!fb[i])
                break;
            for (k = 0; k < 11 && fb[i + k] == n83[k]; k++)
                ;
            if (k == 11 && !(fb[i + 11] & 0x18)) {
                c = rd16(fb + i + 26);
                if (f_type == 32)
                    c |= (unsigned long)rd16(fb + i + 20) << 16;
                size = rd32(fb + i + 28);
                found = 1;
            }
        }
    if (cv_err || !found || size < 32)
        return cv_err;
    if (size > (unsigned long)EA_NSEG << 16) {
        cv_fail("EA DATA. SF ist zu gro\xE1 - zuerst CONVERT /LFN:VFAT.");
        return 1;
    }
    for (i = 0; i < EA_NSEG && ((unsigned long)i << 16) < size; i++) {
        o = size - ((unsigned long)i << 16);    /* Segmente nur so gross wie
                                                   noetig (Umwandeln beim
                                                   Neustart ohne Auslagerung) */
        if (FAPI_FAILED(ea_seg[i] = DosAllocSeg(o >= 0xFFF0UL ? 0 : ((unsigned)o + 15) & ~15U))) {
            cv_fail("Zu wenig Arbeitsspeicher f\x81r EA DATA. SF.");
            return 1;
        }
    }
    /* Liste je Verzeichnis: hoechstens ein Eintrag je 32 Byte der Datei */
    o = (size >> 5) << 2;
    if (FAPI_FAILED(ea_lsel = DosAllocSeg(o >= 0xFFF0UL ? 0 : ((unsigned)o + 15) & ~15U))) {
        cv_fail("Zu wenig Arbeitsspeicher f\x81r EA DATA. SF.");
        return 1;
    }
    for (o = 0; o < size && !cv_err; ) {
        if (c < 2 || c >= f_nclus + 2 || ++guard > f_nclus) {
            cv_fail("EA DATA. SF besch\x84" "digt - zuerst CHKDSK /F.");
            return 1;
        }
        sec = c2s(c);
        for (k = 0; k < f_spc && o < size; k++) {
            if (rd_secs(sec + k, pb, 1)) {
                cv_fail("Lesefehler in EA DATA. SF.");
                return 1;
            }
            m = size - o < 512 ? (unsigned)(size - o) : 512;
            for (i = 0; i < m; i++)
                ea_p(o + i)[0] = pb[i];
            o += m;
        }
        if (o < size)
            c = fat_get(c);
    }
    ea_len = size & ~31UL;
    return cv_err;
}

/* Saetze des Verzeichnisses dc sammeln */
static void ea_dir(unsigned long dc)
{
    unsigned long o, __far *l;
    unsigned char __far *q;
    ea_ln = 0;
    if (!ea_len)
        return;
    l = (unsigned long __far *)MK_FP(ea_lsel, 0);
    for (o = 0; o + 32 <= ea_len; o += (unsigned long)q[1] << 5) {
        q = ea_p(o);
        if (!q[1])
            break;
        if ((q[0] == 'L' || q[0] == 'l' || q[0] == 'W' || q[0] == 'w') && ea_rd32(q) == dc &&
            ea_ln < 16384)
            l[ea_ln++] = o;
    }
}

/* langer Name zum 8.3-Eintrag e aus den Saetzen -> lfn[] wie bei VFAT */
static void ea_name(const unsigned char *e, unsigned char sum)
{
    unsigned long __far *l = (unsigned long __far *)MK_FP(ea_lsel, 0), o;
    unsigned char __far *q;
    unsigned i, k, len, w;
    for (i = 0; i < ea_ln; i++) {
        q = ea_p(l[i]);
        for (k = 0; k < 11 && q[6 + k] == e[k]; k++)
            ;
        if (k < 11)
            continue;
        len = q[17];
        w = q[0] == 'W' || q[0] == 'w';
        if (!len || 18 + (unsigned long)(w ? 2 * len : len) > (unsigned long)q[1] << 5 ||
            l[i] + ((unsigned long)q[1] << 5) > ea_len)
            return;
        o = l[i] + 18;
        for (k = 0; k < len; k++)
            if (w) {
                lfn[k] = ea_p(o)[0] | ((unsigned)ea_p(o + 1)[0] << 8);
                o += 2;
            } else {
                unsigned char c = ea_p(o++)[0];
                lfn[k] = c < 0x80 ? c : cv437u[c - 0x80];
            }
        lfn_n = len;
        lfn_ok = 1;
        lfn_sum = sum;
        return;
    }
}

/* Eintrag e -> Name in out (CP437), Laenge; 0 = kein brauchbarer Name */
static unsigned ent_name(const unsigned char *e, unsigned char *out)
{
    unsigned i, k = 0, j;
    unsigned char sum = 0;
    for (i = 0; i < 11; i++)
        sum = (unsigned char)(((sum & 1) << 7) + (sum >> 1) + e[i]);
    if (lfn_ok && lfn_n && sum == lfn_sum) {
        for (i = 0; i < lfn_n; i++) {
            unsigned short u = lfn[i];
            if (u < 0x80)
                out[i] = (unsigned char)u;
            else {
                for (j = 0; j < 128 && cv437u[j] != u; j++)
                    ;
                if (j == 128)
                    break;
                out[i] = (unsigned char)(0x80 + j);
            }
        }
        if (i == lfn_n && i < 255)
            return i;
    }
    for (j = 8; j && e[j - 1] == ' '; j--)
        ;
    for (i = 0; i < j; i++) {
        unsigned char c = (i == 0 && e[0] == 5) ? 0xE5 : e[i];
        if ((e[12] & 0x08) && c >= 'A' && c <= 'Z')
            c += 32;
        out[k++] = c;
    }
    if (e[8] != ' ') {
        out[k++] = '.';
        for (j = 11; e[j - 1] == ' '; j--)
            ;
        for (i = 8; i < j; i++) {
            unsigned char c = e[i];
            if ((e[12] & 0x10) && c >= 'A' && c <= 'Z')
                c += 32;
            out[k++] = c;
        }
    }
    return k;
}

/* ---- Eintraege eines Verzeichnisses (HPFS-Form) in fernen Segmenten ---- */
static unsigned ebuf, rbuf[2];          /* Selektoren                    */
static unsigned eoff[CV_MAXREC], neoff, etop;
static unsigned char nmb[256];

static unsigned char __far *fp(unsigned sel, unsigned off)
{
    return (unsigned char __far *)MK_FP(sel, off);
}

static unsigned fupc(unsigned char c) { return upc(c); }

static int fcmp(unsigned char __far *a, unsigned char __far *b)
{
    unsigned an = a[30], bn = b[30], i, x, y;
    for (i = 0; i < an && i < bn; i++) {
        x = fupc(a[31 + i]);
        y = fupc(b[31 + i]);
        if (x != y)
            return x < y ? -1 : 1;
    }
    return an == bn ? 0 : an < bn ? -1 : 1;
}

/* Satz anlegen: Laenge = 31 + Name, auf 4 aufgerundet */
static void add_rec(const unsigned char *nm, unsigned nl, unsigned long fno, unsigned attr,
                    unsigned long size, unsigned long mt, unsigned long ct, unsigned long at)
{
    unsigned ln = (31 + nl + 3) & ~3U, i;
    unsigned char __far *r;
    if (neoff >= CV_MAXREC || (unsigned long)etop + ln > 0xFFC0UL) {  /* +36: ^A^A */
        cv_fail("Ein Verzeichnis hat zu viele Eintr\x84ge f\x81r die Umwandlung.");
        return;
    }
    r = fp(ebuf, etop);
    for (i = 0; i < ln; i++)
        r[i] = 0;
    r[0] = (unsigned char)ln;
    r[1] = (unsigned char)(ln >> 8);
    r[3] = (unsigned char)((attr & 0x37) | (is_long(nm, nl) ? 0x40 : 0));
    *(unsigned long __far *)(r + 4) = fno;
    *(unsigned long __far *)(r + 8) = mt;
    *(unsigned long __far *)(r + 12) = size;
    *(unsigned long __far *)(r + 16) = at;
    *(unsigned long __far *)(r + 20) = ct;
    r[30] = (unsigned char)nl;
    for (i = 0; i < nl; i++)
        r[31 + i] = nm[i];
    eoff[neoff++] = etop;
    etop += ln;
}

static void sort_recs(void)
{
    unsigned gap, i, j, t;
    for (gap = neoff / 2; gap; gap /= 2)
        for (i = gap; i < neoff; i++)
            for (j = i; j >= gap && fcmp(fp(ebuf, eoff[j - gap]), fp(ebuf, eoff[j])) > 0; j -= gap) {
                t = eoff[j];
                eoff[j] = eoff[j - gap];
                eoff[j - gap] = t;
            }
    for (i = 1; i < neoff; i++)
        if (fcmp(fp(ebuf, eoff[i - 1]), fp(ebuf, eoff[i])) == 0)
            cv_fail("Zwei Namen unterscheiden sich nur in Gro\xE1/Klein - nicht m\x94glich.");
}

/* ---- Dnode-Baum ---------------------------------------------------------- */
static unsigned long dn_alloc(unsigned long hint)
{
    unsigned i;
    for (i = 0; i < (unsigned)ndn; i++)
        if (dbmap[i >> 3] & (1 << (i & 7))) {
            dbmap[i >> 3] &= (unsigned char)~(1 << (i & 7));
            return dbs + ((unsigned long)i << 2);
        }
    return cv_one(hint, 4, 4);
}

static unsigned rlen(unsigned char __far *r) { return r[0] | ((unsigned)r[1] << 8); }

/* Dnode d aus den Saetzen [a, e) von sel schreiben, Schluss zeigt auf tail;
   Kinder bekommen d als Elternteil */
static void put_dnode(unsigned long d, unsigned sel, unsigned a, unsigned e,
                      unsigned long tail, unsigned long up_, int isroot)
{
    unsigned k = 20, o, ln, i;
    unsigned char __far *r;
    if (cv_err)
        return;
    zero(dn, 2048);
    cur_dn = 0xFFFFFFFFUL;
    wr32(dn, DN_MAGIC);
    dn[8] = (unsigned char)(isroot ? 1 : 0);
    wr32(dn + 12, up_);
    wr32(dn + 16, d);
    for (o = a; o < e; o += ln) {
        r = fp(sel, o);
        ln = rlen(r);
        for (i = 0; i < ln; i++)
            dn[k + i] = r[i];
        k += ln;
    }
    ln = tail ? 36 : 32;                /* Schlusseintrag                */
    wr16(dn + k, ln);
    dn[k + 2] = (unsigned char)(8 | (tail ? 4 : 0));
    dn[k + 30] = 1;
    dn[k + 31] = 0xFF;
    if (tail)
        wr32(dn + k + 32, tail);
    k += ln;
    wr32(dn + 4, k);
    if (wr_secs(d, dn, 4)) {
        cv_fail("Schreibfehler.");
        return;
    }
    /* Elternverweis der Kinder */
    for (o = 20; o < k; o += ln) {
        ln = rd16(dn + o);
        if (!(dn[o + 2] & 4))
            continue;
        if (rd_secs(rd32(dn + o + ln - 4), pb, 1)) {
            cv_fail("Lesefehler.");
            return;
        }
        wr32(pb + 12, d);
        if (wr_secs(rd32(dn + o + ln - 4), pb, 1)) {
            cv_fail("Schreibfehler.");
            return;
        }
    }
}

/* Baum aus den sortierten Saetzen (eoff) -> Wurzel-Dnode */
static unsigned long build_tree(unsigned long dfno)
{
    static unsigned ga[CV_MAXGRP], ge[CV_MAXGRP], sp_[CV_MAXGRP];
    static unsigned long nodes[CV_MAXGRP];
    unsigned src = 0, top, o, ln, used, ng, i, j, cs, nt;
    unsigned char __far *r;
    unsigned char __far *w;
    unsigned long tail = 0, t;

    /* Ebene 0: ^A^A, dann die Eintraege */
    w = fp(rbuf[0], 0);
    for (i = 0; i < 36; i++)
        w[i] = 0;
    w[0] = 36;
    w[2] = 1;
    w[3] = 0x10;
    *(unsigned long __far *)(w + 4) = dfno;
    *(unsigned long __far *)(w + 8) = now;
    *(unsigned long __far *)(w + 16) = now;
    *(unsigned long __far *)(w + 20) = now;
    w[30] = 2;
    w[31] = w[32] = 1;
    top = 36;
    for (i = 0; i < neoff; i++) {
        r = fp(ebuf, eoff[i]);
        ln = rlen(r);
        for (j = 0; j < ln; j++)
            w[top + j] = r[j];
        top += ln;
    }
    for (;;) {
        /* in Gruppen teilen; der Satz nach einer vollen Gruppe ist Trenner */
        ng = 0;
        ga[0] = 0;
        used = 0;
        for (o = 0; o < top; o += ln) {
            r = fp(rbuf[src], o);
            ln = rlen(r);
            if (used + ln > CV_DCAP && o > ga[ng]) {
                if (ng + 1 >= CV_MAXGRP) {
                    cv_fail("Verzeichnis zu gro\xE1.");
                    return 0;
                }
                if (o + ln >= top) {    /* letzter Satz: Vorgaenger trennt */
                    unsigned q = ga[ng], pq = q;
                    while (q < o) {
                        pq = q;
                        q += rlen(fp(rbuf[src], q));
                    }
                    ge[ng] = pq;
                    sp_[ng] = pq;
                    ga[++ng] = o;
                    used = ln;
                    continue;
                }
                ge[ng] = o;
                sp_[ng] = o;
                ga[++ng] = o + ln;
                used = 0;
                continue;
            }
            used += ln;
        }
        ge[ng] = top;
        ng++;
        for (i = 0; i < ng; i++) {
            nodes[i] = dn_alloc(dbs);
            if (cv_err)
                return 0;
        }
        for (i = 0; i < ng; i++) {
            if (i < ng - 1) {
                r = fp(rbuf[src], sp_[i]);
                t = (r[2] & 4) ? *(unsigned long __far *)(r + rlen(r) - 4) : 0;
            } else
                t = tail;
            put_dnode(nodes[i], rbuf[src], ga[i], ge[i], t, ng == 1 ? dfno : 0, ng == 1);
        }
        if (cv_err)
            return 0;
        if (ng == 1)
            return nodes[0];
        /* naechste Ebene: Trenner mit Zeiger auf die Gruppe links davon */
        w = fp(rbuf[src ^ 1], 0);
        nt = 0;
        for (i = 0; i + 1 < ng; i++) {
            r = fp(rbuf[src], sp_[i]);
            ln = rlen(r);
            cs = (r[2] & 4) ? ln - 4 : ln;
            for (j = 0; j < cs; j++)
                w[nt + j] = r[j];
            w[nt] = (unsigned char)(cs + 4);
            w[nt + 1] = (unsigned char)((cs + 4) >> 8);
            w[nt + 2] |= 4;
            *(unsigned long __far *)(w + nt + cs) = nodes[i];
            nt += cs + 4;
        }
        tail = nodes[ng - 1];
        top = nt;
        src ^= 1;
    }
}

/* ---- Fnodes ------------------------------------------------------------- */
static unsigned long ex_fs[CV_MAXEXT], ex_ln[CV_MAXEXT], ex_dk[CV_MAXEXT];
static unsigned nex;

static void fn_head(unsigned char *b, const unsigned char *nm, unsigned nl, unsigned long up_)
{
    unsigned i;
    zero(b, 512);
    wr32(b, FN_MAGIC);
    b[12] = (unsigned char)nl;
    for (i = 0; i < nl && i < 15; i++)
        b[13 + i] = nm[i];
    wr32(b + 28, up_);
    wr16(b + 184, 0xC4);
}

/* Bereiche der Datei ab Cluster c fuer size Bytes sammeln */
static void gather(unsigned long c, unsigned long size)
{
    unsigned long need = secs_of(size), fs = 0, s, take, k, guard = 0;
    nex = 0;
    while (need && !cv_err) {
        if (c < 2 || c >= f_nclus + 2) {
            cv_fail("Clusterkette einer Datei zu kurz - zuerst CHKDSK /F.");
            return;
        }
        s = c2s(c);
        take = need < f_spc ? need : f_spc;
        for (k = 0; k < take; k++) {
            if (getbit(s + k)) {
                cv_fail("Querverbundene Dateien - zuerst CHKDSK /F.");
                return;
            }
            setbit(s + k);
        }
        nused += take;
        if (nex && ex_fs[nex - 1] + ex_ln[nex - 1] == fs && ex_dk[nex - 1] + ex_ln[nex - 1] == s)
            ex_ln[nex - 1] += take;
        else {
            if (nex >= CV_MAXEXT) {
                cv_fail("Eine Datei ist zu zerst\x81" "ckelt (mehr als 480 Teile) - zuerst DEFRAG.");
                return;
            }
            ex_fs[nex] = fs;
            ex_ln[nex] = take;
            ex_dk[nex++] = s;
        }
        fs += take;
        need -= take;
        if (need) {
            c = fat_get(c);
            if (++guard > f_nclus)
                c = 0;
        }
    }
}

static void wr_file_fnode(unsigned long fno, const unsigned char *nm, unsigned nl,
                          unsigned long up_, unsigned long size)
{
    unsigned i, k, na, m;
    unsigned long a;
    unsigned char *b = sp;              /* sp (Spareblock) ist hier frei */
    fn_head(b, nm, nl, up_);
    wr32(b + 160, size);
    if (nex <= 8) {
        b[60] = (unsigned char)(8 - nex);
        b[61] = (unsigned char)nex;
        wr16(b + 62, 8 + 12 * nex);
        for (i = 0; i < nex; i++) {
            wr32(b + 64 + 12 * i, ex_fs[i]);
            wr32(b + 68 + 12 * i, ex_ln[i]);
            wr32(b + 72 + 12 * i, ex_dk[i]);
        }
    } else {
        na = (nex + 39) / 40;
        b[56] = 0x80;
        b[60] = (unsigned char)(12 - na);
        b[61] = (unsigned char)na;
        wr16(b + 62, 8 + 8 * na);
        for (k = 0; k < na; k++) {
            a = cv_one(fno + 1, 1, 1);
            if (cv_err)
                return;
            m = nex - k * 40 > 40 ? 40 : nex - k * 40;
            zero(pb, 512);
            wr32(pb, AN_MAGIC);
            wr32(pb + 4, a);
            wr32(pb + 8, fno);
            pb[12] = 0x20;
            pb[16] = (unsigned char)(40 - m);
            pb[17] = (unsigned char)m;
            wr16(pb + 18, 8 + 12 * m);
            for (i = 0; i < m; i++) {
                wr32(pb + 20 + 12 * i, ex_fs[k * 40 + i]);
                wr32(pb + 24 + 12 * i, ex_ln[k * 40 + i]);
                wr32(pb + 28 + 12 * i, ex_dk[k * 40 + i]);
            }
            if (wr_secs(a, pb, 1)) {
                cv_fail("Schreibfehler.");
                return;
            }
            wr32(b + 64 + 8 * k, k + 1 < na ? ex_fs[(k + 1) * 40] : 0xFFFFFFFFUL);
            wr32(b + 68 + 8 * k, a);
        }
    }
    if (wr_secs(fno, b, 1))
        cv_fail("Schreibfehler.");
}

/* ---- Baum ablaufen -------------------------------------------------------- */
struct cvdir {                          /* offenes Verzeichnis (Stapel)  */
    unsigned long clus, fno, up;
    unsigned char nl, nm[15];
};
static unsigned dstk_sel;
static unsigned ndst;

static void push_d(unsigned long clus, unsigned long fno, unsigned long up_,
                   const unsigned char *nm, unsigned nl)
{
    struct cvdir __far *p;
    unsigned i;
    if (ndst >= 0xFFF0U / sizeof(struct cvdir)) {
        cv_fail("Zu viele Verzeichnisse.");
        return;
    }
    p = (struct cvdir __far *)MK_FP(dstk_sel, ndst * sizeof(struct cvdir));
    p->clus = clus;
    p->fno = fno;
    p->up = up_;
    p->nl = (unsigned char)nl;
    for (i = 0; i < 15; i++)
        p->nm[i] = i < nl ? nm[i] : 0;
    ndst++;
}

static void conv_dir(unsigned long clus, unsigned long fno, unsigned long up_,
                     const unsigned char *dnm, unsigned dnl, int isroot)
{
    unsigned i, nl;
    unsigned long sz, c, cf, rootdn;
    unsigned char *e;

    neoff = 0;
    etop = 0;
    lfn_n = 0;
    lfn_ok = 0;
    ea_dir(isroot ? 0 : clus);          /* Saetze aus EA DATA. SF        */
    dir_open(clus);
    while (!cv_err && !dir_sec()) {
        for (i = 0; i < 512 && !cv_err; i += 32) {
            e = fb + i;
            if (!e[0])
                goto done;
            if (e[0] == 0xE5) {
                lfn_ok = 0;
                continue;
            }
            if (e[11] == 0x0F) {        /* VFAT-Teil                     */
                unsigned o = e[0] & 0x3F, j;
                if (e[0] & 0x40) {
                    lfn_ok = o >= 1 && o <= 20;
                    lfn_n = o * 13;
                    lfn_sum = e[13];
                }
                if (!lfn_ok || o < 1 || (unsigned)(o - 1) * 13 >= lfn_n || e[13] != lfn_sum) {
                    lfn_ok = 0;
                    continue;
                }
                for (j = 0; j < 13; j++) {
                    unsigned short u = rd16(e + lfnpos[j]);
                    unsigned p = (o - 1) * 13 + j;
                    if (u == 0 || u == 0xFFFF) {
                        if (p < lfn_n)
                            lfn_n = p;
                        break;
                    }
                    lfn[p] = u;
                }
                continue;
            }
            if (e[11] & 0x08) {         /* Bezeichnung                   */
                if (isroot && !cvlabel[0]) {
                    unsigned k;
                    for (k = 0; k < 11; k++)
                        cvlabel[k] = e[k];
                    for (k = 11; k && cvlabel[k - 1] == ' '; k--)
                        ;
                    cvlabel[k] = 0;
                }
                lfn_ok = 0;
                continue;
            }
            if (e[0] == '.' && (e[1] == ' ' || e[1] == '.')) {
                lfn_ok = 0;
                continue;
            }
            if (isroot && ea_len && !(e[11] & 0x10) && e[0] == 'E' && e[1] == 'A' &&
                e[2] == ' ' && e[3] == 'D' && e[8] == 'S' && e[9] == 'F' && e[10] == ' ') {
                lfn_ok = 0;             /* EA DATA. SF: nicht uebernehmen */
                lfn_n = 0;
                continue;
            }
            if (ea_ln) {                /* kein passender VFAT-Name:     */
                unsigned char sum = 0;  /* langer Name aus EA DATA. SF   */
                unsigned j;
                for (j = 0; j < 11; j++)
                    sum = (unsigned char)(((sum & 1) << 7) + (sum >> 1) + e[j]);
                if (!(lfn_ok && lfn_n && sum == lfn_sum))
                    ea_name(e, sum);
            }
            nl = ent_name(e, nmb);
            lfn_ok = 0;
            lfn_n = 0;
            if (!nl)
                continue;
            cf = rd16(e + 26);
            if (f_type == 32)
                cf |= (unsigned long)rd16(e + 20) << 16;
            sz = rd32(e + 28);
            if (e[11] & 0x10) {         /* Unterverzeichnis              */
                c = cv_one(dbs ? dbs - 8 : f_data, 1, 1);
                if (cv_err)
                    return;
                if (cf < 2 || cf >= f_nclus + 2) {
                    cv_fail("Verzeichnis ohne Cluster - zuerst CHKDSK /F.");
                    return;
                }
                push_d(cf, c, fno, nmb, nl);
                add_rec(nmb, nl, c, 0x10 | (e[11] & 0x27), 0,
                        dos2unix(rd16(e + 24), rd16(e + 22)),
                        rd16(e + 16) ? dos2unix(rd16(e + 16), rd16(e + 14)) : dos2unix(rd16(e + 24), rd16(e + 22)),
                        dos2unix(rd16(e + 24), rd16(e + 22)));
                cv_dirs++;
            } else {
                gather(cf, sz);
                if (cv_err)
                    return;
                c = cv_one(nex ? ex_dk[0] : fno, 1, 1);
                if (cv_err)
                    return;
                wr_file_fnode(c, nmb, nl, fno, sz);
                add_rec(nmb, nl, c, e[11] & 0x27, sz,
                        dos2unix(rd16(e + 24), rd16(e + 22)),
                        rd16(e + 16) ? dos2unix(rd16(e + 16), rd16(e + 14)) : dos2unix(rd16(e + 24), rd16(e + 22)),
                        rd16(e + 18) ? dos2unix(rd16(e + 18), 0) : dos2unix(rd16(e + 24), rd16(e + 22)));
                cv_files++;
            }
        }
    }
done:
    if (cv_err)
        return;
    sort_recs();
    if (cv_err)
        return;
    rootdn = build_tree(fno);
    if (cv_err)
        return;
    fn_head(fb, dnm, dnl, isroot ? fno : up_);
    wr16(fb + 54, 0x100);
    fb[60] = 7;
    fb[61] = 1;
    wr16(fb + 62, 0x14);
    wr32(fb + 64, 0xFFFFFFFFUL);
    wr32(fb + 72, rootdn);
    if (wr_secs(fno, fb, 1))
        cv_fail("Schreibfehler.");
}

/* ---- Umwandeln -------------------------------------------------------------- */
static int do_convert(void)
{
    static struct fapi_fsinfo cfi;
    unsigned long tot, l, s, nbs2, cut, nd, mid, cpdir, cpdata, uid, hotfix, spares, sdn[8];
    unsigned i, k, nbs;
    unsigned char *b = pb;

    if (DosQFSInfo(drive, &cfi) || (cfi.flags & (FSI_READONLY | FSI_REMOVABLE)) ||
        (cfi.fsname[0] != 'F' || cfi.fsname[1] != 'A' || cfi.fsname[2] != 'T')) {
        puts("Umwandeln nach HPFS geht nur f\x81r FAT-Partitionen auf Festplatten.\r\n");
        return 3;
    }
    /* Bootblock: zuerst \DOS\SYSTEM\HPFSBOOT.BIN des Ziels, sonst des
       Startlaufwerks (vor dem Sperren, solange das Ziel noch FAT ist) */
    {
        static char p[40];
        static char cs[FAPI_PATHLEN];
        unsigned h, t;
        for (t = 0; t < 2 && !have_hb; t++) {
            p[0] = (char)('A' + drive);
            if (t) {
                if (FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) || cs[1] != ':')
                    break;
                p[0] = up(cs[0]);
            }
            p[1] = 0;
            {
                const char *q = ":\\DOS\\SYSTEM\\HPFSBOOT.BIN";
                unsigned m = 1;
                while (*q)
                    p[m++] = *q++;
                p[m] = 0;
            }
            h = DosOpen(p);
            if (FAPI_FAILED(h))
                continue;
            have_hb = DosRead(h, hb, sizeof(hb)) == sizeof(hb) && hb[510] == 0x55;
            DosClose(h);
        }
    }
    if (open_vol(DRV_OPEN_LOCK))
        return 3;
    if (rd_secs(0, sb, 1) || rd16(sb + 11) != 512 || !sb[13] || (sb[13] & (sb[13] - 1)) ||
        !sb[16]) {
        puts("Kein lesbarer FAT-Bootsektor.\r\n");
        DosClose(hd);
        return 3;
    }
    f_spc = sb[13];
    for (f_sh = 0; (1U << f_sh) < f_spc; f_sh++)
        ;
    f_res = rd16(sb + 14);
    f_fatsz = rd16(sb + 22);
    if (!f_fatsz)
        f_fatsz = rd32(sb + 36);
    tot = rd16(sb + 19);
    if (!tot)
        tot = rd32(sb + 32);
    if (tot < n)
        n = tot;
    f_root = f_res + mul16(f_fatsz, sb[16]);
    f_rootsec = (rd16(sb + 17) * 32U + 511) >> 9;
    f_data = f_root + f_rootsec;
    f_nclus = (n - f_data) >> f_sh;
    f_type = f_nclus < 4085 ? 12 : f_nclus < 65525UL ? 16 : 32;
    f_rootclus = f_type == 32 ? rd32(sb + 44) : 0;
    f_end = f_data + (f_nclus << f_sh);
    cvserial = rd32(sb + (f_type == 32 ? 67 : 39));
    if (n < 2048) {
        puts("Das Laufwerk ist f\x81r HPFS zu klein.\r\n");
        DosClose(hd);
        return 3;
    }
    if (n > ((unsigned long)NBMSEG << 19) - 1) {
        puts("Das Laufwerk ist f\x81r HPFS zu gro\xE1 (h\x94" "chstens 32 GB).\r\n");
        DosClose(hd);
        return 3;
    }
    nb = (n + BAND - 1) >> 14;
    if (bm_alloc()) {
        puts("Zu wenig Arbeitsspeicher.\r\n");
        DosClose(hd);
        return 3;
    }
    for (i = 0; i < nbm; i++)
        if ((useds2[i] = bm_seg(i)) == 0) {
            puts("Zu wenig Arbeitsspeicher.\r\n");
            DosClose(hd);
            return 3;
        }
    ebuf = DosAllocSeg(0);
    rbuf[0] = DosAllocSeg(0);
    rbuf[1] = DosAllocSeg(0);
    dstk_sel = DosAllocSeg(0);
    if (FAPI_FAILED(ebuf) || FAPI_FAILED(rbuf[0]) || FAPI_FAILED(rbuf[1]) || FAPI_FAILED(dstk_sel)) {
        puts("Zu wenig Arbeitsspeicher.\r\n");
        DosClose(hd);
        return 3;
    }
    for (i = 0; i < 128; i++)
        upt[i] = (unsigned char)(0x80 + i);
    for (i = 0; i < sizeof(up437_pairs); i += 2)
        upt[up437_pairs[i] - 0x80] = up437_pairs[i + 1];
    now = unix_now();
    puts("FAT");
    put_num(f_type, 0);
    puts(" wird in HPFS umgewandelt ...\r\n");
    if (ea_load())                      /* lange Namen aus EA DATA. SF   */
        goto fail;

    /* feste Stellen: Bootblock bis Band-0-Bitmap, Bitmaps, letzter Sektor */
    for (l = 0; l < 0x18; l++)
        setbit(l);
    nused = 0x18;
    tot = n;
    cut = n = hp_cut(n);
    nb = (n + BAND - 1) >> 14;
    for (l = cut; l < tot; l++)         /* faellt weg: nichts dorthin    */
        setbit(l);
    for (l = 0; l < nb; l++) {
        s = band_loc(l);
        for (i = 0; i < 4; i++)
            if (!getbit(s + i)) {
                setbit(s + i);
                nused++;
            }
    }
    if (!getbit(n - 1)) {
        setbit(n - 1);
        nused++;
    }
    /* erst wenn alle festen Stellen vergeben sind, umziehen - sonst kaeme
       ein Cluster auf die Bitmap eines spaeteren Bands */
    n = tot;
    for (l = 0; l < nb; l++)
        for (i = 0; i < 4; i++)
            relocate(band_loc2(l, cut) + i);
    for (l = cut - 1; l < tot; l++)
        relocate(l);
    n = cut;
    nbs2 = cv_bad(0);                   /* fehlerhafte Cluster sperren   */
    if (nbs2 > 511UL * CV_NBL)
        cv_fail("Zu viele fehlerhafte Cluster f\x81r die Umwandlung.");
    if (cv_err)
        goto fail;

    /* Verwaltungsdaten in FAT-freien Clustern */
    nbs = (unsigned)((((nb << 2) + 2047) >> 11) << 2);
    bmpdir = cv_one(f_data, 4, nbs);
    hotfix = cv_one(f_data, 4, 4);
    spares = cv_one(f_data, 1, 16);
    for (l = 0, i = 0; !cv_err && (!i || l < nbs2); l += 511, i++)
        cv_bl[i] = cv_one(f_data, 4, 4);
    badlist = cv_bl[0];
    cpdir = cv_one(f_data, 1, 1);
    cpdata = cv_one(f_data, 1, 1);
    uid = cv_one(f_data, 1, 8);
    if (cv_err)
        goto fail;
    nd = udiv(n, 200);
    if (nd < 8)
        nd = 8;
    if (nd > 0x1000)
        nd = 0x1000;
    mid = (n >> 1) & ~3UL;
    for (;;) {                          /* Band zusammenhaengend, sonst kleiner */
        dbs = cv_alloc(nd << 2, mid, 4, 0);
        if (dbs || nd <= 8)
            break;
        nd >>= 1;
    }
    if (!dbs) {
        cv_fail("Kein zusammenh\x84ngender Platz f\x81r das Verzeichnisband - nichts ge\x84ndert.");
        goto fail;
    }
    ndn = nd;
    dbe = dbs + (nd << 2) - 1;
    zero(dbmap, 2048);
    for (l = 0; l < nd; l++)
        dbmap[(unsigned)(l >> 3)] |= (unsigned char)(1 << ((unsigned)l & 7));
    dbbmp = cv_one(mid, 4, 4);
    for (i = 0; i < 8; i++)
        sdn[i] = cv_one(mid, 4, 4);
    root = cv_one(dbs - 8, 1, 1);
    if (cv_err)
        goto fail;

    /* Verzeichnisse und Dateien */
    push_d(f_rootclus, root, root, (const unsigned char *)"", 0);
    {
        int first = 1;
        while (ndst && !cv_err) {
            static struct cvdir d;
            struct cvdir __far *p;
            ndst--;
            p = (struct cvdir __far *)MK_FP(dstk_sel, ndst * sizeof(struct cvdir));
            d.clus = p->clus;
            d.fno = p->fno;
            d.up = p->up;
            d.nl = p->nl;
            for (i = 0; i < 15; i++)
                d.nm[i] = p->nm[i];
            conv_dir(first && f_type != 32 ? 0 : d.clus, d.fno, d.up, d.nm, d.nl, first);
            first = 0;
        }
    }
    if (!cv_err && !all_written())
        cv_fail("Schreibfehler.");
    if (cv_err)
        goto fail;

    /* ---- ab hier wird die FAT ueberschrieben ---- */
    puts("Schreibe die Verwaltungsdaten ...\r\n");
    zero(bb, 2048);
    for (i = 0; i < 16; i++)
        wr32(bb + 64 + 4 * i, spares + i);
    if (wr_secs(hotfix, bb, 4) || zero_secs(spares, 16))
        goto werr;
    cv_bad(1);
    if (cv_err || zero_secs(uid, 8))
        goto werr;
    zero(b, 512);
    wr32(b, 0x894521F7UL);
    wr32(b + 4, 1);
    wr16(b + 20, 26);
    wr16(b + 28, 437);
    for (i = 0; i < 128; i++)
        b[32 + i] = upt[i];
    l = cp_sum(b + 26);
    wr32(b + 8, l);
    if (wr_secs(cpdata, b, 1))
        goto werr;
    zero(b, 512);
    wr32(b, 0x494521F7UL);
    wr32(b + 4, 1);
    wr16(b + 18, 437);
    wr32(b + 20, l);
    wr32(b + 24, cpdata);
    if (wr_secs(cpdir, b, 1))
        goto werr;
    if (wr_secs(dbbmp, dbmap, 4))
        goto werr;
    for (i = 0; i < 8; i++)
        if (zero_secs(sdn[i], 4))
            goto werr;
    /* Bitmaps der Baender (1 = frei): Band 0 zuletzt (liegt in der FAT) */
    for (l = nb; l-- > 0; ) {
        zero(bb, 2048);
        for (i = 0; i < (unsigned)BAND; i++) {
            s = (l << 14) + i;
            if (s < n && !getbit(s))
                bb[i >> 3] |= (unsigned char)(1 << (i & 7));
        }
        if (wr_secs(band_loc(l), bb, 4))
            goto werr;
    }
    for (k = 0; k < nbs; k += 4) {
        zero(bb, 2048);
        for (i = 0; i < 512 && ((unsigned long)k << 7) + i < nb; i++)
            wr32(bb + 4 * i, band_loc(((unsigned long)k << 7) + i));
        if (wr_secs(bmpdir + k, bb, 4))
            goto werr;
    }
    /* Spareblock (sauber), Superblock */
    zero(b, 512);
    wr32(b, SP_MAGIC);
    wr32(b + 4, 0xFA5229C5UL);
    wr32(b + 12, hotfix);
    wr32(b + 20, 16);
    wr32(b + 24, 8);
    wr32(b + 28, 8);
    wr32(b + 32, cpdir);
    wr32(b + 36, 1);
    for (i = 0; i < 8; i++)
        wr32(b + 0x68 + 4 * i, sdn[i]);
    if (wr_secs(17, b, 1))
        goto werr;
    zero(b, 512);
    wr32(b, SB_MAGIC);
    wr32(b + 4, 0xFA53E9C5UL);
    b[8] = 2;
    b[9] = 2;
    wr32(b + 12, root);
    wr32(b + 16, n);
    wr32(b + 20, nbs2);
    wr32(b + 24, bmpdir);
    wr32(b + 32, badlist);
    wr32(b + 40, now);
    wr32(b + 48, nd << 2);
    wr32(b + 52, dbs);
    wr32(b + 56, dbe);
    wr32(b + 60, dbbmp);
    for (i = 0; i < 11 && cvlabel[i]; i++)
        b[64 + i] = cvlabel[i];
    wr32(b + 96, uid);
    if (wr_secs(16, b, 1))
        goto werr;
    /* Bootblock: Sektoren 1-15, dann Sektor 0 mit dem neuen BPB */
    if (have_hb) {
        if (wr_secs(1, hb + 512, 15))
            goto werr;
    } else if (zero_secs(1, 15))
        goto werr;
    zero(b, 512);
    if (have_hb)
        for (i = 0; i < 512; i++)
            b[i] = hb[i];
    else {
        b[0] = 0xEB; b[1] = 0x3C; b[2] = 0x90;
        for (i = 0; i < sizeof(hp_nosys); i++)
            b[0x3E + i] = hp_nosys[i];
        for (i = 0; hp_msg[i]; i++)
            b[0x80 + i] = (unsigned char)hp_msg[i];
    }
    for (i = 3; i < 62; i++)
        b[i] = 0;
    for (i = 0; i < 8; i++)
        b[3 + i] = (unsigned char)ATDOS_OEM[i];
    wr16(b + 11, 512);
    b[13] = 1;
    wr16(b + 14, 1);
    if (n < 65536UL)
        wr16(b + 19, (unsigned)n);
    b[21] = 0xF8;
    wr16(b + 24, rd16(sb + 24));
    wr16(b + 26, rd16(sb + 26));
    /* Partitionsanfang vom Kernel: das FAT-BPB traegt ihn nicht immer
       (mformat ohne -H schreibt 0) */
    wr32(b + 28, cfi.hidden ? cfi.hidden : rd32(sb + 28));
    wr32(b + 32, n);
    b[36] = 0x80;
    b[38] = 0x28;
    wr32(b + 39, cvserial);
    for (i = 0, k = 0; i < 11; i++) {
        if (!cvlabel[i])
            k = 1;
        b[43 + i] = k ? ' ' : cvlabel[i];
    }
    if (!cvlabel[0])
        for (i = 0; i < 11; i++)
            b[43 + i] = (unsigned char)"NO NAME    "[i];
    for (i = 0; i < 8; i++)
        b[54 + i] = (unsigned char)"HPFS    "[i];
    b[510] = 0x55;
    b[511] = 0xAA;
    for (i = 0; i < 62; i++)
        bootcopy[i] = b[i];
    if (!all_written() || wr_secs(0, b, 1) || !all_written())
        goto werr;
    DosClose(hd);
    if (cfi.flags & FSI_GPT ? gpt_settype(cfi.disk, cfi.hidden, cfi.hidden, GT_DATA, pb)
                            : hp_ptype(rd32(b + 28)))
        puts("Hinweis: Partitionstyp konnte nicht auf 07h gesetzt werden.\r\n");
    put_num(cv_files, 0);
    puts(" Dateien und ");
    put_num(cv_dirs, 0);
    puts(" Verzeichnisse umgewandelt");
    if (cv_moved) {
        puts(", ");
        put_num(cv_moved, 0);
        puts(" Cluster verschoben");
    }
    puts(".\r\nDas Laufwerk ist jetzt HPFS");
    puts(have_hb ? " (startf\x84hig, wenn AT-DOS darauf liegt).\r\n" : ".\r\n");
    return 0;
fail:
    DosClose(hd);
    puts("Das Laufwerk wurde nicht ver\x84ndert.\r\n");
    return 3;
werr:
    DosClose(hd);
    puts("Schreibfehler w\x84hrend des letzten Schritts - das Laufwerk ist besch\x84" "digt.\r\n");
    return 3;
}
