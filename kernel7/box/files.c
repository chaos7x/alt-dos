/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: Dateien. Was das DEM (dem.c) vom Kernel der 6.x
 * erwartet, auf die FAPI32 gesetzt, dazu kurze Namen und INT E0h. */
#include "box.h"
#include "../../include/dem.h"

u8 dem_sec[2048];
u8 box_noshare;
int dem_lfn(void);

/* --- Kurze Namen --------------------------------------------------------
 * FAT und NTFS kennen zu langen Namen einen kurzen. Fuer alle anderen
 * Laufwerke bekommt ein Name, den DOS nicht ausdruecken kann, einen festen aus
 * seiner Pruefsumme: AB1F3C~1.TXT. Gleiche Regel wie CD-Module der 6.x: er
 * haengt nur vom langen Namen ab. */

static int sfn_ok(u8 c)
{
    static const char no[] = "\"*+,/:;<=>?[\\]|. ";
    const char *p;
    if (c < 0x20)
        return 0;
    for (p = no; *p; p++)
        if ((u8)*p == c)
            return 0;
    return 1;
}

static int is83(const char *n)
{
    unsigned i, k = 0;
    if (n[0] == '.' && (!n[1] || (n[1] == '.' && !n[2])))
        return 1;
    for (i = 0; sfn_ok((u8)n[i]); i++)
        ;
    if (!i || i > 8)
        return 0;
    if (!n[i])
        return 1;
    if (n[i++] != '.')
        return 0;
    for (; sfn_ok((u8)n[i + k]); k++)
        ;
    return k && k <= 3 && !n[i + k];
}

static void alias(const char *n, char *o)
{
    static const char hex[] = "0123456789ABCDEF";
    unsigned h = 0, i, k, dot = ~0U;
    for (i = 0; n[i]; i++) {
        h = h * 33 + (u8)lib_up(n[i]);
        if (n[i] == '.' && i)
            dot = i;
    }
    h ^= h >> 16;
    for (i = k = 0; n[i] && i < dot && k < 2; i++)
        if (sfn_ok((u8)n[i]))
            o[k++] = lib_up(n[i]);
    for (i = 12; i < 16; i -= 4)
        o[k++] = hex[h >> i & 15];
    o[k++] = '~';
    o[k++] = '1';
    if (dot != ~0U) {
        unsigned e = k;
        o[k++] = '.';
        for (i = dot + 1; n[i] && k < e + 4; i++)
            if (sfn_ok((u8)n[i]))
                o[k++] = lib_up(n[i]);
        if (k == e + 1)
            k--;
    }
    o[k] = 0;
}

/* langer Name -> kurzer; sn: der aus dem Dateisystem oder "" */
static void shorten(const char *n, const char *sn, char *o)
{
    unsigned i;
    if (*sn || is83(n)) {
        const char *s = *sn ? sn : n;
        for (i = 0; i < 12 && s[i]; i++)
            o[i] = lib_up(s[i]);
        o[i] = 0;
    } else
        alias(n, o);
}

static int ieq(const char *a, const char *b)
{
    while (*a && lib_up(*a) == lib_up(*b))
        a++, b++;
    return lib_up(*a) == lib_up(*b);
}

/* Pfad der Box fuer die FAPI: Teile mit '~', die es unter diesem Namen nicht
 * gibt, sind unsere eigenen */
static const char *real(const char *in, int nr)
{
    static char buf[2][FAPI_ARGLEN + 260];
    static struct fapi_dirent_s de;
    char *o = buf[nr];
    unsigned i, l = 0, from, r;
    char s[14], c;

    for (i = 0; in[i] && in[i] != '~'; i++)
        ;
    if (!in[i])
        return in;
    for (i = 0; ; ) {
        from = l;
        while (in[i] && in[i] != '\\' && l < sizeof buf[0] - 1)
            o[l++] = in[i++];
        o[l] = 0;
        for (r = from; o[r] && o[r] != '~'; r++)
            ;
        if (o[r] && l - from <= 12 && from > 2 && FAPI_FAILED(DosQPathInfo(o, (struct fapi_dirent *)&de))) {
            char part[13];
            unsigned k;
            memcpy(part, o + from, l - from + 1);
            c = o[from];
            o[from] = 0;
            for (k = 0; !FAPI_FAILED(DosFindEntry((struct fapi_dirent *)&de, k | FIND_SNAME, o)); k++) {
                shorten(de.name, de.sname, s);
                if (ieq(s, part))
                    break;
            }
            o[from] = c;
            if (ieq(s, part) && from + lib_len(de.name) < sizeof buf[0] - 1) {
                memcpy(o + from, de.name, lib_len(de.name) + 1);
                l = from + lib_len(de.name);
            }
        }
        if (!in[i] || l >= sizeof buf[0] - 1)
            break;
        o[l++] = in[i++];
    }
    o[l] = 0;
    return o;
}

/* Umgekehrt: Pfad mit langen Namen -> kurze Form */
void path_short(const char *in, char *o, unsigned max)
{
    static struct fapi_dirent_s de;
    static char lang[FAPI_CURDIRLEN + 260];
    unsigned i = 0, l = 0, k, from, b;
    char s[14];
    while (in[i] && l + 14 < max && i < sizeof lang - 1) {
        from = i;
        while (in[i] && in[i] != '\\')
            i++;
        memcpy(lang + from, in + from, i - from);
        lang[i] = 0;
        if (i - from && !(from == 0 && in[1] == ':') && !is83(lang + from)) {
            char c = lang[from];
            lang[from] = 0;
            alias(in + from, s);        /* falls die Suche nichts findet */
            for (k = 0; !FAPI_FAILED(DosFindEntry((struct fapi_dirent *)&de, k | FIND_SNAME,
                                                  from ? lang : ".")); k++) {
                lang[from] = c;
                b = (unsigned)ieq(de.name, lang + from);
                lang[from] = 0;
                if (b) {
                    shorten(de.name, de.sname, s);
                    break;
                }
            }
            lang[from] = c;
            memcpy(o + l, s, lib_len(s));
            l += lib_len(s);
        } else {
            memcpy(o + l, in + from, i - from);
            l += i - from;
        }
        if (in[i]) {
            lang[i] = '\\';
            o[l++] = in[i++];
        }
    }
    o[l] = 0;
}

/* --- Aufrufe des DEM ---------------------------------------------------- */

/* Die Suche fragt je Schritt den vorigen Eintrag noch einmal ab. Er liegt hier,
 * bis die Box selbst etwas aendert; sonst finge jede Suche von vorn an. */
static struct fapi_dirent_s memo;
static char memo_dir[270];
static unsigned memo_n = ~0U;

static void changed(void)
{
    memo_n = ~0U;
    lib_find_end();
}

static unsigned find(struct fapi_dirent_s *e, unsigned n, const char *dir)
{
    unsigned r, i = n & 0x3FFF;
    if (i != memo_n || !ieq(dir, memo_dir)) {
        memo_n = ~0U;
        r = DosFindEntry((struct fapi_dirent *)&memo, i | FIND_SNAME, real(dir, 0));
        if (FAPI_FAILED(r))
            return r;
        if (lib_len(dir) < sizeof memo_dir) {
            memcpy(memo_dir, dir, lib_len(dir) + 1);
            memo_n = i;
        }
    }
    e->attr = memo.attr;
    e->size = memo.size;
    e->date = memo.date;
    e->time = memo.time;
    if (dem_lfn()) {
        memcpy(e->name, memo.name, sizeof e->name);
        if (n & FIND_SNAME)
            shorten(memo.name, memo.sname, e->sname);
    } else
        shorten(memo.name, memo.sname, e->name);
    return 0;
}

static unsigned dopen(const char *p, unsigned mode)
{
    unsigned h;
    p = real(p, 0);
    h = mode & OPEN_RW ? DosOpenRW(p) : DosOpen(p);
    /* eine Datei, die schreibgeschuetzt ist, weist schon das DOS ab */
    return h;
}

/* Lesen und Schreiben am Bildspeicher, den die VGA umrechnet (vga.c) */
static unsigned card(unsigned h, u32 at, unsigned n, int wr)
{
    static u8 t[1024];
    unsigned done = 0, k, r = 0;
    while (done < n) {
        k = n - done > sizeof t ? sizeof t : n - done;
        if (wr)
            mem_copy((u32)t, at + done, k);
        r = wr ? DosWrite(h, t, k) : DosRead(h, t, k);
        if (FAPI_FAILED(r) || !r)
            break;
        if (!wr)
            mem_copy(at + done, (u32)t, r);
        done += r;
        if (r < k)
            break;
    }
    return done ? done : r;
}

unsigned kf_box_fapi(unsigned fn, unsigned sel, unsigned a, unsigned b, unsigned c)
{
    switch (fn) {
    case FAPI_FINDENTRY:  return find((struct fapi_dirent_s *)a, b, (const char *)c);
    case FAPI_OPEN:       return dopen((const char *)a, b);
    case FAPI_CREATE:     changed(); return DosCreate(real((const char *)a, 0));
    case FAPI_CLOSE:      memo_n = ~0U; return DosClose(a);
    case FAPI_READ:
    case FAPI_WRITE:
        if (sel + b < 0xB0000 && sel + b + c > 0xA0000 && !vga_shows)
            return card(a, sel + b, c, fn == FAPI_WRITE);
        if (fn == FAPI_READ)
            return DosRead(a, (void *)(sel + b), c);
        return DosWrite(a, (const void *)(sel + b), c);
    case FAPI_SEEK:       return DosSeek(a, (unsigned long *)b);
    case FAPI_NEWSIZE:    return DosNewSize(a, (unsigned long *)b);
    case FAPI_BUFRESET:   return DosBufReset(a);
    case FAPI_DELETE:     changed(); return DosDelete(real((const char *)a, 0));
    case FAPI_MKDIR:      changed(); return DosMkDir(real((const char *)a, 0));
    case FAPI_RMDIR:      changed(); return DosRmDir(real((const char *)a, 0));
    case FAPI_MOVE:       changed(); return DosMove(real((const char *)a, 0), real((const char *)b, 1));
    case FAPI_SETFINFO:   changed(); return DosSetFInfo(real((const char *)a, 0), (void *)b);
    case FAPI_LABEL:      return DosLabel(a, (struct fapi_label *)b, (const char *)c);
    case FAPI_QFSINFO:    return DosQFSInfo(a, (struct fapi_fsinfo *)b);
    case FAPI_FREESPACE:  return DosFreeSpace(a, (unsigned long *)b);
    case FAPI_OPENDRIVE:  return DosOpenDrive(a, b);
    case FAPI_FILELOCK:   return 0;
    case FAPI_GETENV:     return DosGetEnv((const char *)a, (char *)b, c);
    case FAPI_NET:        return DosNet(a, (void *)b, c);
    }
    return FAPI_ERR_NOSUPPORT;
}

/* what 1: Zeit, 2: Attribute einer offenen Datei */
int kf_hmeta(unsigned h, unsigned what, unsigned attr, unsigned date, unsigned time)
{
    struct nk_fileinfo i;
    memset(&i, 0, sizeof i);
    i.attr = attr & (NKA_READONLY | NKA_HIDDEN | NKA_SYSTEM | NKA_ARCHIVE);
    i.mtime = lib_unix(date, time);
    changed();
    return nk3(NK_SETINFO, h, &i, what == 2 ? NKI_ATTR : NKI_TIME) ? -1 : 0;
}

unsigned long kf_hfirst(unsigned h) { (void)h; return 0; }
int  fat_geom(int d, unsigned *spc, unsigned long *cl)
{
    (void)d; (void)spc; (void)cl;
    return -1;
}
void vol_reset(int d) { (void)d; }
int  ufs_unc(int d, char *out, unsigned max) { (void)d; (void)out; (void)max; return -1; }

static int is_cd(unsigned d)
{
    struct nk_volinfo v;
    return d < 26 && !nk2(NK_VOLINFO, 'A' + d, &v) && v.flags & NKV_CD;
}
unsigned long cd_size(int d);
unsigned long kf_cd_blocks(int d) { return is_cd((unsigned)d) ? cd_size(d) : 0; }
unsigned long cd_size(int d)
{
    struct nk_volinfo v;
    return nk2(NK_VOLINFO, 'A' + d, &v) || v.flags & NKV_NOMEDIA ? 0 : v.sectors_lo >> 2;
}

int fat_abssec(int d, unsigned long lba, unsigned long *total)
{
    struct nk_volinfo v;
    unsigned long p = lba;
    unsigned h, n;
    if (nk2(NK_VOLINFO, 'A' + d, &v) || v.flags & (NKV_NOMEDIA | NKV_CD | NKV_SERVED))
        return -1;
    *total = v.sectors_lo;
    if (lba >= *total)
        return -2;
    h = DosOpenDrive((unsigned)d, DRV_OPEN_LBA);
    if (FAPI_FAILED(h))
        return -1;
    n = DosSeek(h, &p);
    if (!FAPI_FAILED(n))
        n = DosRead(h, dem_sec, 512);
    DosClose(h);
    return n == 512 ? 0 : -3;
}

/* --- INT E0h ------------------------------------------------------------ */

static u32 drives(void)
{
    struct nk_volinfo v;
    u32 m = 0;
    unsigned i;
    for (i = 0; i < 26; i++)
        if (!nk2(NK_VOLINFO, 'A' + i, &v))
            m |= 1UL << i;
    return m;
}

static void put_str(const char *s, unsigned max)
{
    unsigned i;
    for (i = 0; s[i] && i < max; i++)
        M8(ES, DI + i) = (u8)s[i];
    M8(ES, DI + i) = 0;
}

int mscdex(void)                        /* AL, CX wie INT 2Fh 15xxh; -1 = nein */
{
    unsigned i, n = 0;
    u32 m = drives();
    switch (AL) {
    case 0x00:
        CX = 0;
        for (i = 26; i--; )
            if (m >> i & 1 && is_cd(i)) {
                n++;
                CX = (u16)i;
            }
        BX = (u16)n;
        return 0;
    case 0x0B:
        AX = is_cd(CX) ? 0x5AD8 : 0;
        BX = 0xADAD;
        return 0;
    case 0x0C:
        BX = 0x0217;
        return 0;
    case 0x0D:
        for (i = 0; i < 26; i++)
            if (m >> i & 1 && is_cd(i))
                M8(ES, BX + n++) = (u8)i;
        return 0;
    }
    return -1;
}

static void e0_dem(void)
{
    static struct dem_req q;
    u8 *p = mp(ES, DI);
    unsigned n = 594;                   /* so gross ist sie in der Box */
    memcpy(&q, p, n);
    q.path[DEM_PATHLEN - 1] = q.path2[DEM_PATHLEN - 1] = 0;
    dem_call(0, &q);
    if (q.fn != DEM_LPATH && q.fn != DEM_LFIND && q.fn != DEM_NETINFO)
        n -= 2 * DEM_PATHLEN;
    memcpy(p, &q, n);
}
_Static_assert(__builtin_offsetof(struct dem_req, path2) + DEM_PATHLEN == 594, "dem_req");

/* Ein Programm fuer AT-DOS aus der Box heraus (ATDOSCM, exec.c): DS:DX = Pfad,
 * DS:DI = Verzeichnis, ES:BX = Befehlszeile wie im PSP, DS:SI = je Handle 0 bis 2
 * DEM-Handle (FFFFh = CON, FFFEh = NUL) und Stelle, 6 Byte. Ergebnis BX = 4B4Fh, CX = DOS-Fehler, AX = Rueckgabewert */
static void host_exec(void)
{
    static char line[FAPI_PATHLEN + 140];
    unsigned i, l, n, r, h, save[3];
    const u16 *t = (const u16 *)(void *)mp(DS, SI);
    unsigned long pos;

    line[0] = '"';
    r = lib_len(real((const char *)mp(DS, DX), 0));
    memcpy(line + 1, real((const char *)mp(DS, DX), 0), r);
    l = r + 1;
    line[l++] = '"';
    n = M8(ES, BX);
    for (i = 0; i < n && i < 127 && M8(ES, BX + 1 + i) != 13; i++)
        line[l++] = (char)M8(ES, BX + 1 + i);
    line[l] = 0;
    BX = 0x4B4F;
    CX = 0;

    changed();
    DosSelectDisk((unsigned)(M8(DS, DI) - 'A'));
    DosChDir(real((const char *)mp(DS, DI), 0));
    scr_update(1);
    box_full(0);
    scr_leave();
    for (i = 0; i < 3; i++) {
        save[i] = 0xFFFF;
        n = t[i * 3];
        if (n == 0xFFFF)
            continue;
        if (n == 0xFFFE)
            h = i ? DosCreate("NUL") : DosOpen("NUL");
        else {
            h = dem_host(n);
            pos = t[i * 3 + 1] | (u32)t[i * 3 + 2] << 16;
            if (h != 0xFFFF)
                DosSeek(h, &pos);
        }
        if (FAPI_FAILED(h))
            continue;
        save[i] = DosDup(i);
        DosDup2(h, i);
        if (n == 0xFFFE)
            DosClose(h);
    }
    r = DosExecPgm(line, EXEC_SYNC);
    AX = (u16)DosQChildRC();
    if (r)
        CX = r == EXEC_ERR_NOMEM ? 8 : 11;
    for (i = 0; i < 3; i++)
        if (!FAPI_FAILED(save[i])) {
            DosDup2(save[i], i);
            DosClose(save[i]);
        }
    scr_enter();
    box_full(1);
    scr_update(1);
}

void box_call(void)
{
    static char t[270];
    static u8 cm;
    unsigned i, r, n;
    u32 m;

    switch (AH) {
    case 0x00:
        for (i = 0; box_args[i] && i < 120; i++)
            M8(ES, DI + i) = (u8)box_args[i];
        CX = (u16)i;
        vdd_prog();
        return;
    case 0x01:
    case 0x15:                          /* Programm fertig */
        box_exit(AL);
    case 0x12:
        m = drives();
        AX = (u16)m;
        DX = (u16)(m >> 16);
        return;
    case 0x13:
        AX = sys_drive;
        return;
    case 0x14:
        DosQCurDir(t);
        path_short(t, t + 0, sizeof t);
        put_str(t, 127);
        return;
    case 0x1B:
        AX = DX;
        svc_zf = 1;
        if (AX == 0x1680) {
            box_sleep(10);
            AL = 0;
            svc_zf = 0;
        } else
            svc_zf = (u8)mem_2f();
        return;
    case 0x16:                          /* DOSBOX.INI, gelesen von BOXSHELL */
        xms_kb = BX > 63424 ? 63424 : BX;
        xms_fresh();
        return;
    case 0x17:
        ems_kb = BX > 32768 ? 32768 : BX;
        return;
    case 0x18:
        box_noshare = !(BX & 64);
        return;
    case 0x1D:
        AL = (u8)box_redir;
        return;
    case 0x1E:
        i = AL < 3 ? AL : 1;
        for (n = 0; n < CX; n += r) {
            r = i ? DosWrite(i, mp(ES, DI) + n, CX - n) : DosRead(0, mp(ES, DI), CX);
            if (FAPI_FAILED(r) || !r)
                break;
            if (!i) {
                n = r;
                break;
            }
        }
        AX = (u16)n;
        return;
    case 0x20:
        AH = 0x15;                      /* AX kommt als 20xxh */
        r = (unsigned)mscdex();
        svc_zf = (int)r >= 0;
        if ((int)r >= 0)
            svc_cf = r > 0;
        return;
    case 0x22:
        put_str("ATDOSCM", 12);
        return;
    case 0x30:
        e0_dem();
        return;
    case 0x31:
        if (AL == 1)
            cm = 1;
        if (cm)
            AX = 0x4D43;
        return;
    case 0x32:
        if (FAPI_FAILED(DosGetEnv("BOXINI", t, sizeof t)))
            t[0] = 0;
        put_str(t, sizeof t);
        AX = (u16)lib_len(t);
        return;
    case 0x35:
        host_exec();
        return;
    case 0x10:
    case 0x21:
        svc_zf = 0;
        svc_cf = 1;
        return;
    case 0x25:                          /* DPMI_MEMORY_LIMIT + 1 */
        dpmi_mb = BX == 0xFFFF ? 1025 : BX;
        return;
    case 0x23: case 0x33: case 0x34:
        AX = 0xFFFF;
        return;
    }
}
