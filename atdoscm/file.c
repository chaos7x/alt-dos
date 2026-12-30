/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ATDOSCM.SYS - Dateien, Handles, Verzeichnisse, Geraetenamen.
 *
 * Die Dateiarbeit selbst macht das DEM im AT-DOS-Kernel (INT E0h 30h,
 * include/dem.h); hier stehen nur die Strukturen, die Programme sehen
 * (SFT, JFT im PSP, CDS, DTA) und die Uebersetzung der INT-21h-Aufrufe.
 * Pfade gehen kanonisch ("X:\DIR\NAME", gross, 8.3) an das DEM.
 */
#include "cm.h"

struct dem_req q;
extern u8 sys_drv;                       /* kern.c: Startlaufwerk         */

/* SFT: Kopf (Fernzeiger auf die naechste Tabelle, Zahl) + Eintraege */
extern u8 sft_area[];                   /* entry.asm (BSS)               */
extern u16 fast_table[];
struct sft *sftab;
u16 sft_head(void) { return (u16)sft_area; }

/* Geraete: Kette ab NUL wie bei MS-DOS (LoL+22h haelt eine Kopie) */
struct devh devs[NDEV];
static const struct { u16 attr; char name[9]; } devdef[NDEV] = {
    { 0x8004, "NUL     " },
    { 0x8013, "CON     " },
    { 0x8000, "AUX     " },
    { 0xA0C0, "PRN     " },
    { 0x8008, "CLOCK$  " },
    { 0xC000, "EMMXXXX0" },
    { 0x8000, "ATIN$   " },
    { 0x8000, "ATOUT$  " },
    { 0x8000, "ATERR$  " },
    { 0xA0C0, "LPT1    " },
    { 0x8000, "COM1    " },
    { 0xA0C0, "LPT2    " },
    { 0xA0C0, "LPT3    " },
    { 0x8000, "COM2    " },
    { 0x8000, "COM3    " },
    { 0x8000, "COM4    " },
    { 0x0842, "\032ATDOS  " },         /* Blockgeraet: 26 Einheiten     */
};

extern char retf_entry[], blk_strat[], blk_intr[];
static const u8 media = 0xF8;

/* ---- DEM ---------------------------------------------------------------- */
u8 crit_abort;                          /* INT 24h: Abbrechen gewaehlt   */
extern char int24_entry[];

/* kritischer Fehler wie MS-DOS: INT 24h auf dem Stapel des Programms
   (ueber dessen INT-21h-Rahmen), AL = Antwort. Ohne eigenen Handler
   (Vektor zeigt noch auf int24_entry) gibt es keinen Aufruf: -1. */
static int crit(unsigned fn, unsigned e)
{
    unsigned ah, di, a, d;
    if (!user_frame || sda[0] || (W(0, 0x24 * 4) == (u16)int24_entry &&
                                  W(0, 0x24 * 4 + 2) == kseg))
        return -1;
    /* Laufwerk: Pfadaufrufe tragen es nur im Pfad, FINDNEXT im Such-
       zustand (Byte 0) - q.drive stammt dort vom letzten Laufwerksaufruf
       (COMMAND.COM 4.0 meldete "Laufwerk @") */
    d = q.drive & 0xFF;
    if (fn == DEM_FINDNEXT)
        d = q.find[0] & 0x1F;
    else if (fn != DEM_READ && fn != DEM_WRITE && fn != DEM_CLOSE &&
             fn != DEM_SIZE && fn != DEM_LOCK && q.path[0] && q.path[1] == ':')
        d = (unsigned)((q.path[0] | 0x20) - 'a');
    ah = 0x18;                          /* Fehler/Wiederholen; Ignorieren */
    if (fn == DEM_READ || fn == DEM_WRITE)  /* nur bei Daten (MS-DOS 4.0   */
        ah |= 0x20;                     /* BUF.ASM), sonst gilt es als F */
    if (fn == DEM_WRITE)
        ah |= 1;                        /* Schreiben                     */
    /* Datenbereich bzw. FAT: Namensaufrufe scheitern bei MS-DOS schon beim
       ersten Zugriff auf das Laufwerk (gemessen mit 6.22: AH = 1Ah) */
    ah |= fn == DEM_READ || fn == DEM_WRITE ? 6 : 2;
    di = e == 0x13 ? 0 : e == 0x15 ? 2 : 0x0C;
    *(u16 *)(sda + SDA_EXTERR) = e;     /* wie MS-DOS vor INT 24h: der   */
    sda[SDA_CLASS] = e == 0x15 ? 2 : 11; /* Handler von COMMAND.COM 4.0  */
    sda[SDA_ACTION] = 5;                /* holt den Text ueber 59h (sonst */
    sda[SDA_LOCUS] = 2;                 /* Endlosschleife in SYSGETMSG)   */
    sda[0] = 1;                         /* ErrorMode                     */
    sda[2] = (u8)d;
    a = crit24((ah << 8) | d, di, kseg, (u16)&devs[DV_BLK]) & 0xFF;
    sda[0] = 0;
    return (int)a;
}

/* Lesepuffer (wie rd_cache von BOXSHELL): kleine Lesezugriffe holen 1 KB
   auf einmal - MEM von FreeDOS liest MEM.DE Byte fuer Byte, jedes Byte
   waere sonst ein Weg durch den Kernel (auf dem 386 ohne VME spuerbar).
   Jeder andere Aufruf ans DEM verwirft ihn (Schreiben, Schliessen ...). */
#define RC_SIZE 1024
static u8  rc_buf[RC_SIZE];
static int rc_s = -1;                   /* SFT-Platz, -1 = leer          */
static u32 rc_pos;                      /* Dateistelle von rc_buf[0]     */
static unsigned rc_len;

char upc(char c);

/* DEM_RENAME in ein anderes Verzeichnis? */
static int moved(void)
{
    unsigned i, a = 0, b = 0;
    for (i = 0; q.path[i]; i++)
        if (q.path[i] == '\\')
            a = i;
    for (i = 0; q.path2[i]; i++)
        if (q.path2[i] == '\\')
            b = i;
    for (i = 0; i < a && upc(q.path[i]) == upc(q.path2[i]); i++)
        ;
    return a != b || i < a;
}

unsigned dem(unsigned fn)
{
    struct rregs r;
    int a;
    if (fn != DEM_READ)
        rc_s = -1;
    for (;;) {
        q.fn = fn;
        q.err = 0;
        r.ax = 0x3000;
        r.es = kseg;
        r.di = (u16)&q;
        bint(0xE0, &r);
        if (!q.err && (fn == DEM_DELETE || fn == DEM_RMDIR ||
                       (fn == DEM_RENAME && moved())))
            lfn_gone++;
        if ((q.err != 0x13 && q.err != 0x15 && q.err != 0x1F) ||
            fn == DEM_DINFO || fn == DEM_ABSREAD || fn == DEM_ABSWRITE || fn == DEM_DLOCK || (a = crit(fn, q.err)) < 0)
            return q.err;
        if (a == 1)                     /* Wiederholen                   */
            continue;
        if (a == 0 && (fn == DEM_READ || fn == DEM_WRITE))
            return 0;                   /* Ignorieren (nur bei Daten)    */
        if (a == 0)
            a = 3;                      /* sonst Fehler wie MS-DOS: der  */
                                        /* INT-24h-Handler von Windows   */
                                        /* antwortet mit 0, wenn das     */
                                        /* Programm SetErrorMode(1) hat  */
        if (a == 2)                     /* Abbrechen: nach dem Aufruf    */
            crit_abort = 1;
        return q.err = 0x53;            /* Fehler auf INT 24h (MS-DOS)   */
    }
}

static u32 lin(u16 seg, u16 off)
{
    return ((u32)seg << 4) + off;
}

/* ---- Pfade -------------------------------------------------------------- */
char upc(char c)                 /* wie up() in kernel/dem.c      */
{
    static const u8 hi[] = { 0x81, 0x9A, 0x82, 0x90, 0x84, 0x8E, 0x86, 0x8F, 0x87, 0x80,
                             0x91, 0x92, 0x94, 0x99, 0xA4, 0xA5, 0 };
    unsigned i;
    if (c >= 'a' && c <= 'z')
        return (char)(c - 32);
    if ((u8)c >= 0x81 && (u8)c <= 0xA4)
        for (i = 0; hi[i]; i += 2)
            if (hi[i] == (u8)c)
                return (char)hi[i + 1];
    return c;
}

/* in (Box) -> out "X:\A\B" (gross, 8.3, . und .. aufgeloest); 0 oder Fehler */
static int canon8(const char __far *in, char *out, unsigned *drv)
{
    const char *cp;
    unsigned d = cur_drv, o, n, e, dot, root = 2;
    char c;
    if (in[0] && in[1] == ':') {
        d = (unsigned)(upc(in[0]) - 'A');
        in += 2;
    }
    if (d >= NDRV || !drive_ok(d))
        return E_NOPATH;                /* wie MS-DOS bei Dateiaufrufen  */
    if (drv)
        *drv = d;
    rdr_d = 0xFF;
    cp = cdstab[d].path;
    if (rdr_drive(d)) {                 /* Redirector der Box (rdr.c)    */
        rdr_d = (u8)d;                  /* CDS-Text "X:\" (IFSHLP) oder */
        root = rdr_root(cp);            /* "\\SERVER\FREIGABE"          */
    }
    if (*in == '\\' || *in == '/') {
        for (o = 0; o < root; o++)
            out[o] = root == 2 ? (o ? ':' : (char)('A' + d)) : cp[o];
        out[o] = 0;
    } else {
        for (o = 0; cp[o] && o < 66; o++)
            out[o] = cp[o];
        if (out[o - 1] == '\\')
            o--;                        /* Stamm "X:\" -> "X:"           */
        out[o] = 0;
    }
    while (*in) {
        while (*in == '\\' || *in == '/')
            in++;
        if (!*in)
            break;
        if (in[0] == '.' && (in[1] == 0 || in[1] == '\\' || in[1] == '/')) {
            in++;
            continue;
        }
        if (in[0] == '.' && in[1] == '.' &&
            (in[2] == 0 || in[2] == '\\' || in[2] == '/')) {
            in += 2;
            if (o <= root)
                return E_NOPATH;        /* ueber den Stamm hinaus        */
            while (o > root && out[o - 1] != '\\')
                o--;
            if (o > root)
                o--;
            out[o] = 0;
            continue;
        }
        if (o > 114)                    /* '\' + 8.3 + 0 in 128 Byte     */
            return E_NOPATH;
        out[o++] = '\\';
        n = e = dot = 0;
        for (; (c = *in) != 0 && c != '\\' && c != '/'; in++) {
            if (c == '.') {
                if (dot)
                    continue;
                dot = 1;
                out[o++] = '.';
                continue;
            }
            if (c == ' ')
                continue;               /* "A   .TXT" = A.TXT (DOS)      */
            if ((u8)c < ' ' || c == '"' || c == '|' || c == '<' || c == '>' ||
                c == '+' || c == '=' || c == ';' || c == ',' || c == '[' || c == ']')
                return E_NOFILE;
            if (dot ? e++ < 3 : n++ < 8)
                out[o++] = upc(c);
        }
        if (dot && !e)
            o--;                        /* "NAME." -> "NAME"             */
        out[o] = 0;
    }
    if (o == root) {
        out[o] = '\\';
        out[o + 1] = 0;
    }
    return 0;
}

/* Teil laenger als 8.3 (oder mit Leerzeichen, zwei Punkten ...)? Dann
   wie Windows 95 auch in den alten Aufrufen ueber den langen Namen
   aufloesen (FreeCOM gibt DIR den per 7160h langen Pfad) */
static int is_long(const char __far *p)
{
    unsigned n = 0, e = 0, dot = 0;
    char c;
    for (;; p++) {
        c = *p;
        if (!c || c == '\\' || c == '/') {
            if (n > 8 || e > 3 || dot > 1)
                return 1;
            if (!c)
                return 0;
            n = e = dot = 0;
            continue;
        }
        if (c == '.') {
            if (n || dot)               /* "." und ".." nicht            */
                dot++;
            else if (p[1] != '.' && p[1] != '\\' && p[1] != '/' && p[1])
                return 1;               /* ".profil"                     */
            continue;
        }
        if (c == ' ' || c == '+' || c == ',' || c == ';' || c == '=' || c == '[' || c == ']')
            return 1;
        if (dot)
            e++;
        else
            n++;
    }
}

/* X:\CONFIG.SYS des Startlaufwerks gehoert dem AT-DOS-Kernel: DOS-
   Programme in der Box (Windows-SETUP traegt HIMEM, SMARTDRV usw. ein)
   bekommen statt dessen X:\DOS\MDOS\CONFIG.WIN, die niemand auswertet
   (wie CONFIG.NT bei NT; Entscheidung des Nutzers, 24.11.2026) */
void cfg_redirect(char *p)               /* auch lfn.c (716Ch u. a.)     */
{
    static const char c[] = ":\\CONFIG.SYS", w[] = ":\\DOS\\MDOS\\CONFIG.WIN";
    unsigned i;
    if (upc(p[0]) != (char)('A' + sys_drv))
        return;
    for (i = 0; c[i]; i++)
        if (upc(p[1 + i]) != c[i])
            return;
    if (p[1 + i])
        return;
    for (i = 0; w[i]; i++)
        p[1 + i] = w[i];
    p[1 + i] = 0;
}

int canon(const char __far *in, char *out, unsigned *drv)
{
    static char tmp[DEM_PATHLEN];
    int e;
    unsigned d = in[0] && in[1] == ':' ? (unsigned)(upc(in[0]) - 'A') : cur_drv;
    if (!rdr_drive(d) && is_long(in)) {
        e = lfn_canon(in, tmp);
        if (e)
            return e;
        e = canon8(tmp, out, drv);
    } else
        e = canon8(in, out, drv);
    if (!e)
        cfg_redirect(out);
    return e;
}

static u32 ext_dev;                     /* Treffer von dev_of (DV_EXT)   */

/* letzter Teil des Pfads ein Geraetename? -> DV_xx oder -1 */
/* Zeichen eines Geraetenamens: gross (die Aufrufe fuer lange Namen lassen
   die Schreibweise stehen: DJGPP oeffnet "nul", nicht "NUL"), Endung weg */
static char dev_uc(char c)
{
    return c == '.' ? 0 : c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
}

int dev_of(const char *path)
{
    const char *b = path;
    unsigned i, k;
    for (i = 0; path[i]; i++)
        if (path[i] == '\\' || path[i] == ':')
            b = path + i + 1;
    for (k = 0; k < NDEV; k++) {
        for (i = 0; i < 8; i++) {
            char c = dev_uc(b[i]);
            if (devdef[k].name[i] == ' ') {
                if (c)
                    break;
                i = 8;
                break;
            }
            if (c != devdef[k].name[i])
                break;
        }
        if (i == 8)
            return (int)k;
    }
    /* geladene Zeichentreiber (Box-CONFIG.SYS: PROTMAN$, MS2000$ ...) -
       Kette ab NUL wie MS-DOS, die eigenen Koepfe kennt devdef schon */
    {
        u32 p = *(u32 *)(lol_ptr() + 0x22);    /* NUL der LoL: NET.EXE
                                       haengt seine Treiber dort ein */
        for (k = 0; k < 64 && (u16)p != 0xFFFF; k++) {
            u16 sg = (u16)(p >> 16), o = (u16)p;
            if (sg != kseg && (W(sg, o + 4) & 0x8000)) {
                for (i = 0; i < 8; i++) {
                    char c = dev_uc(b[i]);
                    char n = (char)B(sg, o + 10 + i);
                    if (n == ' ') {
                        if (c)
                            break;
                        i = 8;
                        break;
                    }
                    if (c != n)
                        break;
                }
                if (i == 8) {
                    ext_dev = p;
                    return DV_EXT;
                }
            }
            p = ((u32)W(sg, o + 2) << 16) | W(sg, o);
        }
    }
    return -1;
}

/* Verzeichnis vor einem Geraetenamen da? "C:\NIX\NUL" gibt es wie bei
   MS-DOS nur, wenn C:\NIX da ist (IF EXIST C:\DIR\NUL in Stapeldateien);
   \DEV\ gilt immer */
int dev_dir(const char *path)
{
    unsigned i, l = 0;
    for (i = 0; path[i] && i < DEM_PATHLEN - 1; i++) {
        q.path[i] = path[i];
        if (path[i] == '\\')
            l = i;
    }
    if (l <= 2 || path[1] != ':' || RDR_PATH(path) ||
        (l == 6 && dev_uc(path[3]) == 'D' && dev_uc(path[4]) == 'E' && dev_uc(path[5]) == 'V'))
        return 1;
    q.path[l] = 0;
    return !dem(DEM_CHDIR);
}

/* Attribut des Geraets hinter SFT s (eigener oder geladener Kopf) */
u16 sft_dattr(int s)
{
    return W((u16)(sftab[s].dev >> 16), (u16)sftab[s].dev + 4);
}

/* ---- SFT und JFT -------------------------------------------------------- */
void file_init(void)
{
    unsigned k, i;
    sftab = (struct sft *)(sft_area + 6);
    *(u16 *)(sft_area + 0) = 0xFFFF;
    *(u16 *)(sft_area + 2) = 0xFFFF;
    *(u16 *)(sft_area + 4) = NSFT;
    fast_table[2] = fast_table[4] = kseg;   /* FASTOPEN: nicht geladen  */
    for (k = 0; k < NDEV; k++) {
        devs[k].next = k + 1 < NDEV ? ((u32)kseg << 16) | (u16)&devs[k + 1]
                                    : 0xFFFFFFFFUL;
        devs[k].attr = devdef[k].attr;
        devs[k].strat = devs[k].intr = (u16)retf_entry;
        for (i = 0; i < 8; i++)
            devs[k].name[i] = devdef[k].name[i];
    }
    devs[DV_BLK].strat = (u16)blk_strat;    /* direkte Treiberaufrufe   */
    devs[DV_BLK].intr = (u16)blk_intr;      /* (DEFRAG): entry.asm      */
}

/* Eintraege 0-2 gehoeren wie bei MS-DOS dauerhaft AUX, CON und PRN
   (psp_handles) */
static u8 sft_lo;

static int sft_new(void)
{
    int s;
    do
    for (s = sft_lo; s < NSFT; s++)
        if (!sftab[s].refs) {
            u8 *p = (u8 *)&sftab[s];
            unsigned i;
            for (i = 0; i < sizeof(struct sft); i++)
                p[i] = 0;
            sftab[s].refs = 1;
            return s;
        }
    while (fcb_evict(1));               /* voll: FCB weichen (sie oeffnen */
                                        /* sich bei Bedarf neu)          */
    return -1;
}

static u8 __far *jft(u16 psp)
{
    return (u8 __far *)MK_FP(W(psp, 0x36), W(psp, 0x34));
}

int hnd_sft(unsigned h)
{
    u16 p = cur_psp();
    u8 b;
    if (h >= W(p, 0x32))
        return -1;
    b = jft(p)[h];
    if (b >= NSFT || !sftab[b].refs)
        return -1;
    *(u16 *)(sda + SDA_SFT) = (u16)&sftab[b];   /* THISSFT wie MS-DOS  */
    *(u16 *)(sda + SDA_SFT + 2) = kseg;         /* (SFFromHandle)      */
    return b;
}

/* neues Handle im aktuellen PSP fuer SFT s; -1 = keins frei */
static int hnd_new(int s)
{
    u16 p = cur_psp();
    unsigned h, n = W(p, 0x32);
    u8 __far *j = jft(p);
    for (h = 0; h < n; h++)
        if (j[h] == 0xFF) {
            j[h] = (u8)s;
            sftab[s].psp = p;
            return (int)h;
        }
    return -1;
}

/* Geraet als SFT */
static int sft_dev(int d, unsigned mode)
{
    int s = sft_new();
    unsigned i;
    if (s < 0)
        return -1;
    sftab[s].mode = mode;
    sftab[s].flags = 0x80 | 0x40 | (d == DV_CON ? 0x13 : d == DV_NUL ? 0x04 :
                                    d == DV_CLOCK ? 0x08 : 0);
    sftab[s].hnd = (u16)d;
    if (d == DV_EXT) {                  /* geladener Treiber             */
        u16 sg = (u16)(ext_dev >> 16), o = (u16)ext_dev;
        sftab[s].dev = ext_dev;
        for (i = 0; i < 8; i++)
            sftab[s].name[i] = (char)B(sg, o + 10 + i);
        if (W(sg, o + 4) & 0x0800)      /* OPEN/CLOSE (13/14) gewuenscht */
            ext_io(&sftab[s], 13, 0, 0, 0, 0);
    } else {
        sftab[s].dev = ((u32)kseg << 16) | (u16)&devs[d];
        for (i = 0; i < 8; i++)
            sftab[s].name[i] = devdef[d].name[i];
    }
    for (; i < 11; i++)
        sftab[s].name[i] = ' ';
    sftab[s].psp = cur_psp();
    return s;
}

#define IS_DEV(s)   (sftab[s].flags & 0x80)
#define IS_NET(s)   ((sftab[s].flags & 0x8080) == 0x8000)

/* Name "X:\DIR\NAME.EXT" -> 11 Zeichen FCB-Form */
static void fcbname(const char *p, char *o)
{
    const char *b = p;
    unsigned i, k;
    for (i = 0; p[i]; i++)
        if (p[i] == '\\')
            b = p + i + 1;
    for (k = 0; k < 11; k++)
        o[k] = ' ';
    for (k = 0; *b && *b != '.'; b++)
        if (k < 8)
            o[k++] = *b;
    if (*b == '.')
        for (b++, k = 8; *b; b++)
            if (k < 11)
                o[k++] = *b;
}

/* Datei oder Geraet oeffnen -> SFT oder -Fehler; res = Aktion (6Ch) */
int open_path(const char *path, unsigned mode, unsigned act, unsigned attr, unsigned *res)
{
    int d = dev_of(path), s;
    unsigned i;
    if (d >= 0) {
        if (!dev_dir(path))
            return -E_NOPATH;
        if ((s = sft_dev(d, mode & 0xFF)) < 0)
            return -E_NOHANDLES;
        if (res)
            *res = 1;
        return s;
    }
    if ((s = sft_new()) < 0)
        return -E_NOHANDLES;
    if (RDR_PATH(path)) {                 /* Redirector der Box (rdr.c)    */
        if ((i = rdr_open(s, path, mode, act, attr, res)) != 0) {
            sftab[s].refs = 0;
            return -(int)i;
        }
        return s;
    }
    for (i = 0; path[i] && i < DEM_PATHLEN - 1; i++)
        q.path[i] = path[i];
    q.path[i] = 0;
    q.mode = mode;
    q.act = act;
    q.attr = attr;
    if (dem(DEM_OPEN)) {
        sftab[s].refs = 0;
        return -(int)q.err;
    }
    sftab[s].mode = mode & 0xFF;        /* Bit 7: nicht vererben (55h,   */
    sftab[s].attr = (u8)q.attr;         /* EXEC) - Windows oeffnet seine */
    sftab[s].flags = (u16)(path[0] - 'A') | (q.act == 1 ? 0x40 : 0) |  /* Module so */
                     (mode & 0x80 ? 0x1000 : 0);   /* sf_no_inherit wie MS-DOS */
    sftab[s].hnd = (u16)q.handle;
    sftab[s].time = q.time;
    sftab[s].date = q.date;
    sftab[s].size = q.size;
    sftab[s].pos = 0;
    sftab[s].psp = cur_psp();
    fcbname(path, sftab[s].name);
    if (res)
        *res = q.act;
    return s;
}

unsigned sft_close(int s)
{
    struct sft *f = &sftab[s];
    if (!f->refs)
        return 0;
    if (IS_NET(s)) {                    /* Redirector zaehlt selbst      */
        rdr_close(f);
        return 0;
    }
    if (--f->refs)
        return 0;
    if (IS_DEV(s)) {
        if (f->hnd == DV_EXT && (sft_dattr(s) & 0x0800))
            ext_io(f, 14, 0, 0, 0, 0);
        return 0;
    }
    q.handle = f->hnd;
    q.mode = f->mode;
    q.flags = (f->flags & 0x4000) ? DEM_F_TIME : 0;
    q.time = f->time;
    q.date = f->date;
    return dem(DEM_CLOSE);              /* 1Dh: Schreibfehler            */
}

/* Geschriebenes auf die Platte (68h, 0Dh; der Kernel schreibt verzoegert):
   SFT s, -1 = alles. Geraete und Netzlaufwerke haben nichts ausstehen */
unsigned dos_commit(int s)
{
    if (s >= 0 && (IS_DEV(s) || IS_NET(s)))
        return 0;
    q.handle = s < 0 ? DEM_NOHANDLE : sftab[s].hnd;
    return dem(DEM_FLUSH);
}

/* Handles eines neuen PSP: vom Elternteil erben (ohne Bit 7 im Modus),
   der erste Prozess bekommt CON, CON, CON, AUX, PRN */
void psp_handles(u16 psp, u16 parent)
{
    u8 __far *j;
    unsigned h;
    W(psp, 0x32) = 20;
    W(psp, 0x34) = 0x18;
    W(psp, 0x36) = psp;
    j = jft(psp);
    for (h = 0; h < 20; h++)
        j[h] = 0xFF;
    if (parent) {
        u8 __far *pj = jft(parent);
        unsigned n = W(parent, 0x32);
        for (h = 0; h < 20 && h < n; h++) {
            u8 b = pj[h];
            if (b < NSFT && sftab[b].refs && !(sftab[b].mode & 0x80)) {
                j[h] = b;
                sftab[b].refs++;
            }
        }
    } else {
        if (!sft_lo) {                  /* wie SYSINIT, bleiben offen    */
            sft_dev(DV_AUX, 2);
            sft_dev(DV_CON, 2);
            sft_dev(DV_PRN, 1);
            sft_lo = 3;
        }
        j[0] = j[1] = j[2] = 1;
        j[3] = 0;
        j[4] = 2;
        sftab[0].refs++;
        sftab[1].refs += 3;
        sftab[2].refs++;
    }
}

void close_all(u16 psp)
{
    u8 __far *j = jft(psp);
    unsigned h, n = W(psp, 0x32);
    for (h = 0; h < n; h++)
        if (j[h] != 0xFF) {
            if (j[h] < NSFT)
                sft_close(j[h]);
            j[h] = 0xFF;
        }
}

/* ---- Lesen und Schreiben ------------------------------------------------ */
unsigned h_read(unsigned h, u16 seg, u16 off, unsigned n, unsigned *err)
{
    int s = hnd_sft(h);
    struct sft *f;
    *err = 0;
    if (s < 0) {
        *err = E_HANDLE;
        return 0;
    }
    f = &sftab[s];
    if ((f->mode & 3) == 1) {
        *err = E_DENIED;
        return 0;
    }
    if (IS_DEV(s))
        return dev_read(f->hnd, f, seg, off, n);
    if (!n)
        return 0;
    if (IS_NET(s)) {
        unsigned c;
        *err = rdr_rw(f, 0, seg, off, n, &c);
        return c;
    }
    if (n < RC_SIZE / 2) {              /* klein: ueber den Lesepuffer    */
        unsigned i, k, c, done = 0;     /* (ganz liefern - weniger heisst */
        while (done < n) {              /* fuer Programme Dateiende)      */
            if (rc_s != s || f->pos < rc_pos || f->pos - rc_pos >= rc_len) {
                rc_s = -1;
                q.handle = f->hnd;
                q.pos = f->pos;
                q.size = f->size;
                q.buf = lin(kseg, (u16)rc_buf);
                q.count = RC_SIZE;
                if (dem(DEM_READ)) {
                    *err = q.err;
                    return done;
                }
                f->size = q.size;
                if (!q.count)
                    break;              /* Dateiende                     */
                rc_s = s;
                rc_pos = f->pos;
                rc_len = (unsigned)q.count;
            }
            k = (unsigned)(f->pos - rc_pos);
            c = rc_len - k;
            if (c > n - done)
                c = n - done;
            for (i = 0; i < c; i++)
                B(seg, off + done + i) = rc_buf[k + i];
            f->pos += c;
            done += c;
        }
        return done;
    }
    q.handle = f->hnd;
    q.pos = f->pos;
    q.size = f->size;
    q.buf = lin(seg, off);
    q.count = n;
    if (dem(DEM_READ)) {
        *err = q.err;
        return 0;
    }
    f->pos = q.pos;
    f->size = q.size;
    return (unsigned)q.count;
}

unsigned h_write(unsigned h, u16 seg, u16 off, unsigned n, unsigned *err)
{
    int s = hnd_sft(h);
    struct sft *f;
    *err = 0;
    if (s < 0) {
        *err = E_HANDLE;
        return 0;
    }
    f = &sftab[s];
    if ((f->mode & 3) == 0 && !IS_DEV(s)) {
        *err = E_DENIED;
        return 0;
    }
    if (IS_DEV(s))
        return dev_write(f->hnd, f, seg, off, n);
    if (IS_NET(s)) {
        unsigned c;
        *err = rdr_rw(f, 1, seg, off, n, &c);
        return c;
    }
    q.handle = f->hnd;
    q.pos = f->pos;
    q.size = f->size;
    q.buf = lin(seg, off);
    q.count = n;                        /* 0 = Groesse setzen            */
    if (dem(DEM_WRITE)) {
        *err = q.err;
        return 0;
    }
    f->pos = q.pos;
    f->size = q.size;
    f->flags &= ~0x4040;                /* geaendert, 5701h gilt nicht mehr */
    return (unsigned)q.count;
}

/* ---- Suche (4Eh/4Fh) ---------------------------------------------------- */
static void find_out(u16 seg, u16 off)
{
    unsigned i, k = 0;
    for (i = 0; i < 21; i++)
        B(seg, off + i) = q.find[i];
    B(seg, off + 0x15) = (u8)q.attr;
    W(seg, off + 0x16) = q.time;
    W(seg, off + 0x18) = q.date;
    D(seg, off + 0x1A) = q.size;
    for (i = 0; i < 8 && q.name[i] != ' '; i++)
        B(seg, off + 0x1E + k++) = q.name[i];
    if (q.name[8] != ' ') {
        B(seg, off + 0x1E + k++) = '.';
        for (i = 8; i < 11 && q.name[i] != ' '; i++)
            B(seg, off + 0x1E + k++) = q.name[i];
    }
    B(seg, off + 0x1E + k) = 0;
}

/* ---- 29h: Dateinamen in ein FCB ---------------------------------------- */
static int sepc(u8 c)
{
    return c == ':' || c == '.' || c == ';' || c == ',' || c == '=' || c == '+' ||
           c == ' ' || c == '\t' || c == '/' || c == '\\' || c == '"' || c == '[' || c == ']' ||
           c == '<' || c == '>' || c == '|' || c < ' ';
}

static void parse_fn(struct frame __far *f)
{
    u8 __far *s = FP(f->ds, f->si);
    u8 __far *o = FP(f->es, f->di);
    unsigned fl = AL(f), i, wild = 0;
    if (fl & 1) {
        while (*s == ' ' || *s == '\t')
            s++;
        if (*s == ':' || *s == ';' || *s == ',' || *s == '=' || *s == '+')
            s++;
    }
    while (*s == ' ' || *s == '\t')
        s++;
    if (!(fl & 2))
        o[0] = 0;
    AL(f) = 0;
    if (s[0] && s[1] == ':') {
        unsigned d = (unsigned)(upc((char)s[0]) - 'A');
        o[0] = (u8)(d + 1);
        if (!drive_ok(d))
            AL(f) = 0xFF;
        s += 2;
    }
    if (!(fl & 4))
        for (i = 1; i < 9; i++)
            o[i] = ' ';
    if (!(fl & 8))
        for (i = 9; i < 12; i++)
            o[i] = ' ';
    if (!sepc(*s) || *s == '.') {
        if (*s != '.')
            for (i = 1; i < 9; i++)
                o[i] = ' ';
        for (i = 1; !sepc(*s); s++) {
            if (*s == '*') {
                for (; i < 9; i++)
                    o[i] = '?';
                wild = 1;
                continue;
            }
            if (*s == '?')
                wild = 1;
            if (i < 9)
                o[i++] = (u8)upc((char)*s);
        }
        if (*s == '.') {
            s++;
            for (i = 9; i < 12; i++)
                o[i] = ' ';
            for (i = 9; !sepc(*s); s++) {
                if (*s == '*') {
                    for (; i < 12; i++)
                        o[i] = '?';
                    wild = 1;
                    continue;
                }
                if (*s == '?')
                    wild = 1;
                if (i < 12)
                    o[i++] = (u8)upc((char)*s);
            }
        }
    }
    if (wild && AL(f) != 0xFF)
        AL(f) = 1;
    for (i = 12; i < 16; i++)           /* Block und Satzlaenge wie MS-DOS */
        o[i] = 0;
    f->si = FP_OFF(s);
}

/* ---- Laufwerksinfo vom DEM (32 Byte, Aufbau in dem.c d_dinfo) ----------- */
static u8 dbuf[32];

static int dinfo(unsigned d)
{
    q.drive = d;
    q.buf = lin(kseg, (u16)dbuf);
    return dem(DEM_DINFO);
}

/* Info-Stufe, Seriennummer, Bezeichnung, Dateisystem (0866h, 6900h) */
static void serial_out(u16 seg, u16 off)
{
    unsigned i;
    W(seg, off) = 0;
    for (i = 0; i < 23; i++)
        B(seg, off + 2 + i) = dbuf[8 + i];
}

/* echter Bootsektor des Laufwerks d nach bsec -> 1, wenn er einen BPB mit
   512-Byte-Sektoren hat (DPB, Geraeteparameter: DEFRAG u. a. lesen FAT
   und Verzeichnisse per INT 25h an den Stellen, die dort stehen) */
extern u8 bsec[];                       /* entry.asm (DOSHDR), 512 Byte  */

static int read_bs(unsigned d)
{
    int ok;
    q.drive = d;
    q.pos = 0;
    q.count = 1;
    q.flags = 3;
    q.buf = lin(kseg, (u16)bsec);
    ok = !dem(DEM_ABSREAD) && bsec[510] == 0x55 && bsec[511] == 0xAA &&
         *(u16 *)(bsec + 11) == 512 && bsec[13] && bsec[16];
    q.flags = 0;
    return ok;
}

/* Geraeteparameter mit BPB (0860h), wie BOXSHELL */
static void params_out(u16 seg, u16 off, unsigned d)
{
    unsigned i;
    u32 cl = *(u32 *)(dbuf + 4), sec;
    u8 spc = dbuf[1], m;
    B(seg, off + 1) = dbuf[0] == 2 ? 7 : 5;
    W(seg, off + 2) = dbuf[0] >= 2 ? 0 : 1;   /* Bit 0: nicht wechselbar */
    W(seg, off + 4) = 1024;
    B(seg, off + 6) = 0;
    W(seg, off + 7) = *(u16 *)(dbuf + 2);
    B(seg, off + 9) = spc;
    W(seg, off + 10) = 1;
    B(seg, off + 12) = 2;
    W(seg, off + 13) = 512;
    W(seg, off + 15) = 0;
    B(seg, off + 17) = dbuf[31];
    W(seg, off + 18) = (u16)(cl >> 8) + 1;
    W(seg, off + 20) = dbuf[0] == 2 ? 18 : 63;     /* Diskette: 1,44 MB */
    W(seg, off + 22) = dbuf[0] == 2 ? 2 : 16;
    if (dbuf[0] == 2)
        W(seg, off + 4) = 80;
    D(seg, off + 24) = 0;
    for (sec = cl, m = spc; m > 1; m >>= 1)
        sec <<= 1;
    D(seg, off + 28) = sec;
    if (dbuf[0] != 2 && read_bs(d))     /* Platte: BPB vom Datentraeger  */
        for (i = 0; i < 25; i++)
            B(seg, off + 7 + i) = bsec[11 + i];
}

/* ---- DPB (Liste ab LoL+0, 1Fh/32h) wie MS-DOS 4.0 (DPB.INC, 21h Byte) -- */
#define DPBSZ 0x21
static u8 dpbs[NDRV][DPBSZ];
static u16 first_dpb = 0xFFFF;

void dpb_init(void)
{
    unsigned d, prev = 0xFFFF;
    for (d = NDRV; d-- > 0; ) {
        u8 *p = dpbs[d];
        if (!drive_ok(d))
            continue;
        p[0] = (u8)d;
        p[1] = (u8)d;
        *(u16 *)(p + 2) = 512;
        p[4] = 0;                       /* Sektoren je Cluster - 1      */
        p[5] = 0;
        *(u16 *)(p + 6) = 1;
        p[8] = 2;
        *(u16 *)(p + 9) = 512;
        *(u16 *)(p + 0x0B) = 64;
        *(u16 *)(p + 0x0D) = 0xFFF0;
        *(u16 *)(p + 0x0F) = 256;
        *(u16 *)(p + 0x11) = 32;
        *(u16 *)(p + 0x13) = (u16)&devs[DV_BLK];
        *(u16 *)(p + 0x15) = kseg;
        p[0x17] = d < 2 ? 0xF0 : 0xF8;
        p[0x18] = 0xFF;                 /* noch nicht benutzt            */
        *(u16 *)(p + 0x19) = prev;
        *(u16 *)(p + 0x1B) = prev == 0xFFFF ? 0xFFFF : kseg;
        *(u16 *)(p + 0x1D) = 0;
        *(u16 *)(p + 0x1F) = 0xFFFF;    /* freie Cluster unbekannt       */
        prev = (u16)p;
    }
    first_dpb = prev;
}

u16 dpb_first(void) { return first_dpb; }

/* DPB des Laufwerks d mit Werten vom DEM */
static u8 *dpb_of(unsigned d)
{
    u8 *p = dpbs[d];
    u8 s, sh;
    if (!drive_ok(d) || p[2] == 0 && p[3] == 0)
        return 0;
    q.drive = d;
    q.buf = lin(kseg, (u16)dbuf);
    if (!dem(DEM_DINFO)) {
        s = dbuf[1] ? dbuf[1] : 1;
        for (sh = 0; (1 << sh) < s; sh++)
            ;
        *(u16 *)(p + 2) = *(u16 *)(dbuf + 2);
        p[4] = (u8)(s - 1);
        p[5] = sh;
        *(u16 *)(p + 0x0D) = (u16)(*(u32 *)(dbuf + 4) > 0xFFEEUL ? 0xFFEF :
                                    *(u32 *)(dbuf + 4) + 1);
        p[0x17] = dbuf[31];
        /* FAT12/16: Aufbau aus dem echten Bootsektor */
        if (read_bs(d) && *(u16 *)(bsec + 22)) {
            u16 res = *(u16 *)(bsec + 14), spf = *(u16 *)(bsec + 22);
            u16 root = *(u16 *)(bsec + 17), dir, first;
            u32 tot = *(u16 *)(bsec + 19) ? *(u16 *)(bsec + 19) : *(u32 *)(bsec + 32);
            u8 nf = bsec[16];
            dir = res + nf * spf;
            first = dir + ((root + 15) >> 4);
            tot = tot > first ? tot - first : 0;
            for (s = bsec[13]; s > 1; s >>= 1)
                tot >>= 1;
            *(u16 *)(p + 6) = res;
            p[8] = nf;
            *(u16 *)(p + 9) = root;
            *(u16 *)(p + 0x0B) = first;
            *(u16 *)(p + 0x0D) = (u16)(tot > 0xFFEEUL ? 0xFFEF : tot + 1);
            *(u16 *)(p + 0x0F) = spf;
            *(u16 *)(p + 0x11) = dir;
            p[0x17] = bsec[21];
        }
    }
    p[0x18] = 0;
    return p;
}

/* ---- 53h: DPB aus BPB (MS-DOS 4.0 MISC.ASM $SETDPB) -------------------- */
void set_dpb(u16 bs, u16 bo, u16 ds, u16 dof)
{
    u16 bps = W(bs, bo), root, dirs, spf, first;
    u8 spc = B(bs, bo + 2), sh = 0, nf = B(bs, bo + 5);
    u32 tot;
    W(ds, dof + 2) = bps;
    if (!nf) {                          /* kein FAT-Dateisystem          */
        B(ds, dof + 8) = 0;
        W(ds, dof + 0x0D) = bps + 1;    /* wie MS-DOS (AX = Sektorgroesse) */
    } else {
        B(ds, dof + 4) = (u8)(spc - 1);
        while (spc && !(spc & 1)) {
            sh++;
            spc >>= 1;
        }
        B(ds, dof + 5) = sh;
        W(ds, dof + 6) = W(bs, bo + 3);
        B(ds, dof + 8) = nf;
        root = W(bs, bo + 6);
        W(ds, dof + 9) = root;
        dirs = bps >= 32 ? (root + (bps >> 5) - 1) / (bps >> 5) : 0;
        B(ds, dof + 0x17) = B(bs, bo + 0x0A);
        spf = W(bs, bo + 0x0B);
        W(ds, dof + 0x0F) = spf;
        first = W(bs, bo + 3) + nf * spf;
        W(ds, dof + 0x11) = first;
        first += dirs;
        W(ds, dof + 0x0B) = first;
        tot = W(bs, bo + 8) ? W(bs, bo + 8) : D(bs, bo + 0x15);
        tot = tot > first ? tot - first : 0;
        for (spc = sh; spc; spc--)
            tot >>= 1;
        W(ds, dof + 0x0D) = (u16)tot + 1;
    }
    W(ds, dof + 0x1D) = 0;
    W(ds, dof + 0x1F) = 0xFFFF;
}

/* ---- 26h: Handles nur kopieren (alte Art, ohne Zaehler wie MS-DOS) ----- */
void psp_jcopy(u16 n, u16 c)
{
    u8 __far *s = jft(c);
    unsigned i;
    for (i = 0; i < 20; i++)
        B(n, 0x18 + i) = s[i];
}

/* 4406h: Zeichen da? */
static int in_ready(unsigned d)
{
    struct rregs r;
    if (d == DV_CON)
        return con_ready();
    if (d == DV_PRN || d == DV_LPT1 || d == DV_LPT2 || d == DV_LPT3 || d == DV_CLOCK)
        return 0;
    if (d == DV_AUX || d == DV_COM1 || (d >= DV_COM2 && d <= DV_COM4)) {
        r.ax = 0x0300;
        r.dx = d >= DV_COM2 ? d - DV_COM2 + 1 : 0;
        bint(0x14, &r);
        return (r.ax & 0x8100) == 0x0100;
    }
    return 1;
}

/* 440Dh Kategorie 08h: diese Unterfunktionen gibt es (4411h fragt danach) */
static int gen_ok(unsigned c)
{
    return c == 0x46 || c == 0x47 || c == 0x60 || c == 0x66 || c == 0x67;
}

/* ---- 44h IOCTL ---------------------------------------------------------- */
static void ioctl_fn(struct frame __far *f)
{
    int s;
    unsigned d;
    switch (AL(f)) {
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x06: case 0x07:
    case 0x0A: case 0x0C: case 0x10:
        if ((s = hnd_sft(f->bx)) < 0) {
            set_err(f, E_HANDLE);
            return;
        }
        switch (AL(f)) {
        case 0x00:
            f->dx = sftab[s].flags & 0xFF;
            if (IS_DEV(s))
                f->dx |= sft_dattr(s) & 0xFF00;
            f->ax = f->dx;                  /* MS-DOS 6.22: AX = DX       */
            break;
        case 0x01:
            if (DH(f))
                set_err(f, 0x0D);       /* ungueltige Daten              */
            else if (!IS_DEV(s))
                set_err(f, E_FUNC);
            else
                sftab[s].flags = (sftab[s].flags & ~0x20) | (DL(f) & 0x20);
            break;
        case 0x06:
            if (IS_DEV(s))
                AL(f) = in_ready(sftab[s].hnd) ? 0xFF : 0;
            else
                AL(f) = sftab[s].pos < sftab[s].size ? 0xFF : 0;
            break;
        case 0x07:                      /* Anschluss nicht da: 00h       */
            d = sftab[s].hnd;
            AL(f) = IS_DEV(s) &&
                    ((d >= DV_LPT2 && d <= DV_LPT3 && !W(0x40, 0x0A + 2 * (d - DV_LPT2))) ||
                     (d >= DV_COM2 && d <= DV_COM4 && !W(0x40, 0x02 + 2 * (d - DV_COM2))))
                    ? 0 : 0xFF;
            break;
        case 0x0A:                      /* Handle fern? lokal: Flags     */
            f->dx = sftab[s].flags;
            break;
        case 0x02:                      /* EMMXXXX0 u. a.: nichts        */
        case 0x03:
            if (!IS_DEV(s) || !(sft_dattr(s) & 0x4000)) {
                set_err(f, E_FUNC);
                return;
            }
            if (sftab[s].hnd == DV_EXT) {   /* IOCTL-Lesen/-Schreiben 3/12 */
                u16 st;                     /* (PROTMAN$ der NDIS-Treiber) */
                unsigned n = ext_io(&sftab[s], AL(f) == 2 ? 3 : 12,
                                    f->ds, f->dx, f->cx, &st);
                if (st & 0x8000) {
                    set_err(f, 0x13 + (st & 0xFF));
                    return;
                }
                f->ax = n;
                break;
            }
            f->ax = 0;
            break;
        default:
            set_err(f, E_FUNC);
        }
        break;
    case 0x08: case 0x09: case 0x0D: case 0x0E: case 0x0F: case 0x11:
        if (AL(f) == 0x0D && (CH(f) == 0x08 || CH(f) == 0x48) && CL(f) == 0x71) {
            lfn_fclus(f);               /* erster Cluster (MS-DOS 7)     */
            break;
        }
        if (AL(f) == 0x0D && (CH(f) == 0x08 || CH(f) == 0x48) &&
            (CL(f) == 0x4B || CL(f) == 0x6B)) {
            f->ax = 0;                  /* physisch sperren: bestaetigt  */
            break;
        }
        d = BL(f) ? BL(f) - 1 : cur_drv;
        if (!drive_ok(d)) {
            set_err(f, E_DRIVE);
            return;
        }
        if (AL(f) == 0x0D && (CH(f) == 0x08 || CH(f) == 0x48) &&
            (CL(f) == 0x4A || CL(f) == 0x6A || CL(f) == 0x6C || CL(f) == 0x70)) {
            dlock_fn(f, d);             /* Laufwerkssperre (MS-DOS 7)    */
            break;
        }
        if (AL(f) == 0x0E || AL(f) == 0x0F) {
            /* nur ein Buchstabe; B: ohne eigenes Laufwerk ist das
               Phantom von A: (440Eh meldet dann den aktuellen: A:) */
            AL(f) = d == 1 && !(drives_lo & 2) ? 1 : 0;
            break;
        }
        if (AL(f) == 0x09) {            /* lokal, Attribute wie MS-DOS;  */
            struct rregs r;             /* CD fern wie unter MSCDEX      */
            r.ax = 0x200B;
            r.cx = d;
            bint(0xE0, &r);
            f->dx = r.ax == 0x5AD8 || net_drive(d) || rdr_drive(d) ? 0x1000 : 0x08C2;
            break;
        }
        if (net_drive(d) || rdr_drive(d)) {     /* NET USE: wie MS-DOS mit */
            set_err(f, E_FUNC);         /* (MSD: 4408h scheitert -> fern) */
            break;
        }
        if (AL(f) == 0x11) {            /* 440Dh-Unterfunktion da?       */
            if (CH(f) == 0x08 && gen_ok(CL(f)))
                f->ax = 0;
            else
                set_err(f, E_DENIED);
            break;
        }
        if (AL(f) == 0x08 && d < 2) {   /* Diskette: wechselbar, ohne    */
            f->ax = 0;                  /* sie anzufassen (wie MS-DOS;   */
            break;                      /* Windows fragt beim Start alle */
        }                               /* Laufwerke, je ~0,3 s)         */
        dbuf[0] = 0;
        if (dinfo(d)) {                 /* CD, kein Medium               */
            if (dbuf[0] == 3 && AL(f) == 0x08) {
                f->ax = 0;              /* leere Wechselplatte (ZIP):    */
                break;                  /* wechselbar wie MS-DOS         */
            }
            if (d < 2) {                /* leere Diskette: Laufwerk wie  */
                dbuf[0] = 2;            /* MS-DOS ohne Medium (1,44 MB)  */
                dbuf[1] = 1;
                *(u16 *)(dbuf + 2) = 512;
                *(u32 *)(dbuf + 4) = 2847;
                dbuf[31] = 0xF0;
                if (AL(f) == 0x08)
                    f->ax = 0;
                else if (AL(f) == 0x0D && CH(f) == 0x08 && CL(f) == 0x60)
                    params_out(f->ds, f->dx, d);
                else
                    set_err(f, 0x15);
                break;
            }
            if (AL(f) == 0x08)
                f->ax = 1;
            else
                set_err(f, AL(f) == 0x0D ? E_FUNC : 0x15);
            break;
        }
        if (AL(f) == 0x08)
            f->ax = dbuf[0] >= 2 ? 0 : 1;   /* Diskette, Wechselplatte */
        else if (AL(f) == 0x0D && CH(f) == 0x08 && CL(f) == 0x66)
            serial_out(f->ds, f->dx);
        else if (AL(f) == 0x0D && CH(f) == 0x08 && CL(f) == 0x60)
            params_out(f->ds, f->dx, d);
        else if (AL(f) == 0x0D && CH(f) == 0x08 && CL(f) == 0x46)
            set_err(f, E_DENIED);
        else if (AL(f) == 0x0D && CH(f) == 0x08 && CL(f) == 0x67) {
            B(f->ds, f->dx + 1) = 1;    /* Zugriff erlaubt (DEFRAG)      */
            f->ax = 0;
        } else if (AL(f) == 0x0D && CH(f) == 0x08 && CL(f) == 0x47)
            f->ax = 0;                  /* Zugriff setzen: immer erlaubt */
        else                            /* unbekannt: 05h wie MS-DOS     */
            set_err(f, CH(f) == 0x08 ? E_DENIED : E_FUNC);
        break;
    case 0x0B:
        break;
    default:
        set_err(f, E_FUNC);
    }
}

/* ---- Verteiler fuer Datei- und Verzeichnisaufrufe ----------------------- */
static char p1[128], p2[128];

static void cpy(char *d, const char *s)
{
    while ((*d++ = *s++) != 0)
        ;
}

static int path_arg(struct frame __far *f, u16 seg, u16 off, char *out)
{
    unsigned e = B(seg, off) || AH(f) == 0x4E || AH(f) == 0x60 ? canon(FP(seg, off), out, 0) :
                 AH(f) == 0x3D || AH(f) == 0x6C ? E_NOFILE : E_NOPATH;  /* leerer Name */
    if (e) {
        set_err(f, e);
        return 0;
    }
    return 1;
}

/* Dateiname endet auf '\': kein Dateiname (03h) */
static int file_arg(struct frame __far *f, u16 seg, u16 off, char *out)
{
    unsigned i;
    if (!path_arg(f, seg, off, out))
        return 0;
    for (i = 0; B(seg, off + i); i++)
        ;
    if (B(seg, off + i - 1) == '\\' || B(seg, off + i - 1) == '/') {
        set_err(f, E_NOPATH);
        return 0;
    }
    return 1;
}

static int wild(const char *p)
{
    for (; *p; p++)
        if (*p == '*' || *p == '?')
            return 1;
    return 0;
}

void do_open(struct frame __far *f, const char *path, unsigned mode,
                    unsigned act, unsigned attr, int ext)
{
    unsigned res, i;
    int s, h;
    if (attr & 0x08) {                  /* Datentraegerbezeichnung (MS-  */
        for (i = 0; path[i] && i < DEM_PATHLEN - 1; i++)   /* DOS-BACKUP:  */
            q.path[i] = path[i];        /* DosSetFsInfo = 13h + 3Ch 08h) */
        q.path[i] = 0;
        if (dem(DEM_LABEL)) {
            set_err(f, E_DENIED);
            return;
        }
        s = sft_dev(DV_NUL, mode & 0xFF);   /* Handle zum Schliessen     */
        res = 2;
    } else
        s = open_path(path, mode, act, attr, &res);
    if (s < 0) {
        set_err(f, (unsigned)-s);
        return;
    }
    if ((h = hnd_new(s)) < 0) {
        sft_close(s);
        set_err(f, E_NOHANDLES);
        return;
    }
    f->ax = (u16)h;
    if (ext)
        f->cx = res;
}

/* 60h: kanonischer Name wie MS-DOS: Geraete ohne Verzeichnis "C:/NUL",
   '*' als Fragezeichen, '\' am Ende bleibt */
static void truename(struct frame __far *f)
{
    u8 __far *s = FP(f->ds, f->si);
    unsigned i, l = 0, n, k, dir = 0, w = 0;
    char *b;
    for (i = 0; s[i]; i++) {
        if (s[i] == '\\' || s[i] == '/')
            dir = i + 1;
        if (s[i] == '*')
            w = 1;
    }
    if (!i || (i == 2 && s[1] == ':')) {
        set_err(f, E_NOFILE);
        return;
    }
    if (!path_arg(f, f->ds, f->si, p1))
        return;
    for (n = 0; p1[n]; n++)
        if (p1[n] == '\\')
            l = n;
    b = p1 + l + 1;
    if (p1[1] == ':' && dev_of(p1) >= 0 &&
        (!dir || (l == 6 && p1[3] == 'D' && p1[4] == 'E' && p1[5] == 'V'))) {
        p1[2] = '/';
        for (i = 0; (p1[3 + i] = b[i]) != 0; i++)
            ;
        n = 3 + i;
    } else if (w) {                     /* "X*.?" -> "X???????.?"        */
        cpy(p2, b);
        n = l + 1;
        for (i = k = 0; p2[i] && p2[i] != '.'; i++)
            for (; k < 8; k++) {
                p1[n++] = p2[i] == '*' ? '?' : p2[i];
                if (p2[i] != '*') {
                    k++;
                    break;
                }
            }
        if (p2[i] == '.') {
            p1[n++] = '.';
            for (i++, k = 0; p2[i]; i++)
                for (; k < 3; k++) {
                    p1[n++] = p2[i] == '*' ? '?' : p2[i];
                    if (p2[i] != '*') {
                        k++;
                        break;
                    }
                }
        }
        p1[n] = 0;
    } else if (dir == i && i && p1[n - 1] != '\\') {
        p1[n++] = '\\';
        p1[n] = 0;
    }
    for (i = 0; i <= n; i++)
        B(f->es, f->di + i) = (u8)p1[i];
}

void file_fn(struct frame __far *f)
{
    unsigned e, n, d;
    int s, h;
    switch (AH(f)) {
    case 0x36:                          /* freier Platz                  */
        d = DL(f) ? DL(f) - 1 : cur_drv;
        if (!drive_ok(d)) {
            set_err(f, E_DRIVE);        /* 59h meldet 0Fh wie MS-DOS     */
            f->fl &= ~FL_CF;
            f->ax = 0xFFFF;
            return;
        }
        if (rdr_drive(d)) {             /* Redirector (rdr.c)            */
            struct rregs r;
            if ((e = rdr_space(d, &r)) != 0) {
                set_err(f, e);
                f->fl &= ~FL_CF;
                f->ax = 0xFFFF;
                return;
            }
            f->ax = r.ax;
            f->bx = r.bx;
            f->cx = r.cx;
            f->dx = r.dx;
            return;
        }
        q.drive = d;
        if (dem(DEM_SPACE)) {
            set_err(f, q.err ? q.err : E_DRIVE);
            f->fl &= ~FL_CF;
            f->ax = 0xFFFF;
            return;
        }
        f->ax = (u16)q.count;
        f->bx = (u16)q.pos;
        f->cx = q.attr;
        f->dx = (u16)q.size;
        return;
    case 0x1B: case 0x1C:
        d = AH(f) == 0x1C && DL(f) ? DL(f) - 1 : cur_drv;
        if (!drive_ok(d) || (q.drive = d, dem(DEM_SPACE))) {
            AL(f) = 0xFF;
            return;
        }
        AL(f) = (u8)q.count;
        f->cx = q.attr;
        f->dx = (u16)q.size;
        f->ds = kseg;
        f->bx = (u16)&media;
        return;
    case 0x39: case 0x3A: case 0x3B:
        if (!path_arg(f, f->ds, f->dx, p1))
            return;
        for (n = 0; p1[n]; n++)
            ;
        if (AH(f) == 0x3B && n > 66) {  /* passt nicht in die CDS: nicht */
            set_err(f, E_NOPATH);       /* abschneiden                   */
            return;
        }
        if (RDR_PATH(p1)) {               /* Redirector: 1103h/1101h/1105h */
            struct rregs r;
            d = rdr_d;
            if (AH(f) == 0x3A) {
                for (n = 0; p1[n] && p1[n] == cdstab[d].path[n]; n++)
                    ;
                if (!p1[n] && !cdstab[d].path[n]) {
                    set_err(f, E_CURDIR);
                    return;
                }
            }
            e = rdr_path(AH(f) == 0x39 ? 0x1103 : AH(f) == 0x3A ? 0x1101 : 0x1105,
                         p1, 0, 0, &r);
            if (e) {
                set_err(f, e);
                return;
            }
            if (AH(f) == 0x3B) {        /* wie MS-DOS: Pfad in die CDS,  */
                for (n = 0; p1[n] && n < 66; n++)   /* ohne Backslash am */
                    cdstab[d].path[n] = p1[n];      /* Ende             */
                if (n > rdr_root(p1) && cdstab[d].path[n - 1] == '\\')
                    n--;
                cdstab[d].path[n] = 0;
                cdstab[d].bsoff = rdr_root(cdstab[d].path);
            }
            return;
        }
        if (!p1[3] && AH(f) != 0x3B) {  /* Stamm anlegen/loeschen: 05h   */
            set_err(f, E_DENIED);
            return;
        }
        cpy(q.path, p1);
        if (AH(f) == 0x3B) {
            if (p1[3] && dem(DEM_CHDIR)) {
                set_err(f, E_NOPATH);
                return;
            }
            d = (unsigned)(p1[0] - 'A');
            for (n = 0; p1[n] && n < 66; n++)
                cdstab[d].path[n] = p1[n];
            cdstab[d].path[n] = 0;
            return;
        }
        if (AH(f) == 0x3A) {            /* aktuelles Verzeichnis: 10h   */
            d = (unsigned)(p1[0] - 'A');
            for (n = 0; p1[n] && p1[n] == cdstab[d].path[n]; n++)
                ;
            if (!p1[n] && !cdstab[d].path[n]) {
                set_err(f, E_CURDIR);
                return;
            }
        }
        if (dem(AH(f) == 0x39 ? DEM_MKDIR : DEM_RMDIR))
            set_err(f, q.err);
        return;
    case 0x47:                          /* aktuelles Verzeichnis         */
        d = DL(f) ? DL(f) - 1 : cur_drv;
        if (!drive_ok(d)) {
            set_err(f, E_DRIVE);
            return;
        }
        q.drive = d;                    /* Medium pruefen wie MS-DOS     */
        q.path[0] = 0;
        if (!net_drive(d) && !rdr_drive(d) && dem(DEM_MEDIA)) {  /* (PATH.ASM: */
            set_err(f, q.err);          /* "utilities using GetCurrentDir */
            return;                     /* to do media check", WINFILE)  */
        }
        e = rdr_drive(d) ? rdr_root(cdstab[d].path) : cdstab[d].bsoff;
        n = 0;
        if (e < 64 && cdstab[d].path[e])
            for (; cdstab[d].path[e + 1 + n] && e + 1 + n < 67; n++)
                B(f->ds, f->si + n) = (u8)cdstab[d].path[e + 1 + n];
        B(f->ds, f->si + n) = 0;
        f->ax = 0x0100;
        return;
    case 0x3C: case 0x5B: case 0x5A:
        if (AH(f) == 0x5A) {            /* Name aus der Uhr bilden       */
            u8 __far *p = FP(f->ds, f->dx);
            struct rregs r;
            unsigned k, i, l;
            for (l = 0; p[l]; l++)
                ;
            if (l && p[l - 1] != '\\' && p[l - 1] != ':')
                p[l++] = '\\';
            for (k = 0; k < 100; k++) {
                u16 v;
                r.ax = 0;
                bint(0x1A, &r);
                v = r.dx + k * 7919u;
                for (i = 0; i < 8; i++, v = (u16)((v >> 4) | (v << 12)))
                    p[l + i] = (u8)("0123456789ABCDEF"[v & 15]);
                p[l + 8] = 0;
                if (!path_arg(f, f->ds, f->dx, p1))
                    return;
                do_open(f, p1, 2, DEM_ACT_NEW, CL(f), 0);
                if (!(f->fl & FL_CF) || f->ax != 0x50)
                    return;
                f->fl &= ~FL_CF;
            }
            return;
        }
        if (!file_arg(f, f->ds, f->dx, p1))
            return;
        do_open(f, p1, 2, AH(f) == 0x3C ? DEM_ACT_CREATE : DEM_ACT_NEW, CL(f), 0);
        return;
    case 0x3D:
        if ((AL(f) & 0x0F) > 2 || (AL(f) & 0x70) > 0x40) {
            set_err(f, E_ACCESS);
            return;
        }
        if (!file_arg(f, f->ds, f->dx, p1))
            return;
        do_open(f, p1, AL(f), DEM_ACT_OPEN, 0, 0);
        return;
    case 0x6C:
        if (!DL(f) || (DL(f) & 0x0F) > 2 || (DL(f) & 0xF0) > 0x10) {
            set_err(f, E_FUNC);
            return;
        }
        if ((BL(f) & 0x0F) > 2 || (BL(f) & 0x70) > 0x40) {
            set_err(f, E_ACCESS);
            return;
        }
        if (!file_arg(f, f->ds, f->si, p1))
            return;
        do_open(f, p1, f->bx & 0xFF, DL(f), f->cx, 1);
        return;
    case 0x3E:
        if ((s = hnd_sft(f->bx)) < 0) {
            set_err(f, E_HANDLE);
            return;
        }
        jft(cur_psp())[f->bx] = 0xFF;
        if (sft_close(s) == 0x1D)       /* Handle ist zu, Daten verloren */
            set_err(f, 0x1D);
        return;
    case 0x3F:
        n = h_read(f->bx, f->ds, f->dx, f->cx, &e);
        if (e)
            set_err(f, e);
        else
            f->ax = n;
        return;
    case 0x40:
        n = h_write(f->bx, f->ds, f->dx, f->cx, &e);
        if (e)
            set_err(f, e);
        else
            f->ax = n;
        return;
    case 0x41:
        if (!file_arg(f, f->ds, f->dx, p1))
            return;
        if (!srv_call && wild(p1)) {    /* Platzhalter nur ueber 5D00h  */
            set_err(f, E_NOPATH);
            return;
        }
        if (dev_of(p1) >= 0) {          /* Geraet                        */
            set_err(f, dev_dir(p1) ? E_DENIED : E_NOPATH);
            return;
        }
        if (RDR_PATH(p1)) {
            struct rregs r;
            if ((e = rdr_path(0x1113, p1, 0, 0, &r)) != 0)
                set_err(f, e);
            return;
        }
        cpy(q.path, p1);
        if (dem(DEM_DELETE))
            set_err(f, q.err);
        return;
    case 0x42: {
        u32 p;
        if ((s = hnd_sft(f->bx)) < 0) {
            set_err(f, E_HANDLE);
            return;
        }
        p = ((u32)f->cx << 16) | f->dx;
        if (AL(f) == 1)
            p += sftab[s].pos;
        else if (AL(f) == 2 && IS_NET(s) && !(sftab[s].mode & 0x8000) &&
                 ((sftab[s].mode & 0x70) == 0x40 || (sftab[s].mode & 0x70) == 0x30)) {
            /* Redirector: 1121h wie MS-DOS $LSEEK nur bei "deny none" und
               "deny read" (andere sehen die Groesse sonst nicht); sonst
               wie lokal ueber die Groesse in der SFT - MS Client 3.0
               setzt nach 1121h die Position spaeter noch einmal (COPY von
               X: las danach nichts mehr) */
            if ((e = rdr_seekend(&sftab[s], p, &p)) != 0) {
                set_err(f, e);
                return;
            }
        } else if (AL(f) == 2) {
            if (!IS_DEV(s) && !IS_NET(s)) { /* Groesse frisch (andere Handles) */
                q.handle = sftab[s].hnd;
                q.size = sftab[s].size;
                if (!dem(DEM_SIZE))
                    sftab[s].size = q.size;
            }
            p += sftab[s].size;
        } else if (AL(f) != 0) {
            set_err(f, E_FUNC);
            return;
        }
        sftab[s].pos = IS_DEV(s) ? 0 : p;
        f->ax = (u16)sftab[s].pos;
        f->dx = (u16)(sftab[s].pos >> 16);
        return;
    }
    case 0x43:
        if (!path_arg(f, f->ds, f->dx, p1))
            return;
        if (dev_of(p1) >= 0) {          /* Geraete haben kein Attribut   */
            set_err(f, dev_dir(p1) ? E_NOFILE : E_NOPATH);
            return;
        }
        if (RDR_PATH(p1) && AL(f) <= 1) { /* 110Fh / 110Eh                 */
            struct rregs r;
            if ((e = rdr_path(AL(f) ? 0x110E : 0x110F, p1, 0, f->cx, &r)) != 0)
                set_err(f, e);
            else if (!AL(f))
                f->cx = r.ax;
            return;
        }
        cpy(q.path, p1);
        if (AL(f) == 0) {
            if (dem(DEM_GETATTR))
                set_err(f, q.err);
            else
                f->ax = f->cx = q.attr;     /* AX wie MS-DOS             */
        } else if (AL(f) == 1) {
            if (f->cx & 0xD8) {         /* Verzeichnis, Bezeichnung ...  */
                set_err(f, E_DENIED);
                return;
            }
            q.attr = f->cx;
            if (dem(DEM_SETATTR))
                set_err(f, q.err);
        } else
            set_err(f, E_FUNC);
        return;
    case 0x44:
        ioctl_fn(f);
        return;
    case 0x45:
        if ((s = hnd_sft(f->bx)) < 0) {
            set_err(f, E_HANDLE);
            return;
        }
        if ((h = hnd_new(s)) < 0) {
            set_err(f, E_NOHANDLES);
            return;
        }
        sftab[s].refs++;
        f->ax = (u16)h;
        return;
    case 0x46:
        if ((s = hnd_sft(f->bx)) < 0 || f->cx >= W(cur_psp(), 0x32)) {
            set_err(f, E_HANDLE);
            return;
        }
        if (f->bx == f->cx) {           /* auf sich selbst: MS-DOS       */
            jft(cur_psp())[f->bx] = 0xFF;   /* schliesst es und meldet 06h */
            sft_close(s);
            set_err(f, E_HANDLE);
            return;
        }
        if ((h = hnd_sft(f->cx)) >= 0)
            sft_close(h);
        jft(cur_psp())[f->cx] = (u8)s;
        sftab[s].refs++;
        return;
    case 0x4E:
        if (!path_arg(f, f->ds, f->dx, p1))
            return;
        if (RDR_PATH(p1)) {               /* 111Bh                         */
            if ((e = rdr_find(1, p1, f->cx, 0, 0)) != 0)
                set_err(f, e);
            else
                find_out(dta_seg, dta_off);
            return;
        }
        if (dev_of(p1) >= 0) {          /* Geraet: Attribut 40h, ein     */
            struct frame t;             /* Treffer (IF EXIST C:\DIR\NUL) */
            if (!dev_dir(p1)) {
                set_err(f, E_NOPATH);
                return;
            }
            fcbname(p1, (char *)q.name);
            q.name[8] = ' ';            /* "NUL.TXT" -> "NUL"            */
            for (n = 0; n < 21; n++)
                q.find[n] = 0;
            q.find[0] = 0x7F;           /* 4Fh: keine weiteren           */
            t.ax = 0x2A00;
            datetime_fn((struct frame __far *)&t);
            q.date = ((t.cx - 1980) << 9) | ((t.dx >> 8) << 5) | (t.dx & 0xFF);
            t.ax = 0x2C00;
            datetime_fn((struct frame __far *)&t);
            q.time = (t.cx & 0xFF00) << 3 | (t.cx & 0xFF) << 5 | t.dx >> 9;
            q.attr = 0x40;
            q.size = 0;
            find_out(dta_seg, dta_off);
            return;
        }
        cpy(q.path, p1);
        q.attr = f->cx;
        if (dem(DEM_FINDFIRST)) {
            set_err(f, q.err);
            return;
        }
        q.find[0] &= 0x7F;              /* Bit 7 nur im Netz (4Fh unten) */
        find_out(dta_seg, dta_off);
        return;
    case 0x4F:
        if (B(dta_seg, dta_off) & 0x80) {       /* Suche im Netz (111Ch) */
            if ((e = rdr_find(0, 0, 0, dta_seg, dta_off)) != 0)
                set_err(f, e);
            else
                find_out(dta_seg, dta_off);
            return;
        }
        if (B(dta_seg, dta_off) == 0x7F) {
            set_err(f, E_NOMORE);
            return;
        }
        for (n = 0; n < 21; n++)
            q.find[n] = B(dta_seg, dta_off + n);
        if (dem(DEM_FINDNEXT)) {
            set_err(f, q.err);
            return;
        }
        q.find[0] &= 0x7F;              /* bleibt eine lokale Suche      */
        find_out(dta_seg, dta_off);
        return;
    case 0x56:
        if (!path_arg(f, f->ds, f->dx, p1) || !path_arg(f, f->es, f->di, p2))
            return;
        if (RDR_PATH(p1) || RDR_PATH(p2)) {
            struct rregs r;
            if (!RDR_PATH(p1) || !RDR_PATH(p2))
                set_err(f, 0x11);       /* nicht dasselbe Geraet         */
            else if ((e = rdr_path(0x1111, p1, p2, 0, &r)) != 0)
                set_err(f, e);
            return;
        }
        if (!srv_call && (wild(p1) || wild(p2))) {
            set_err(f, E_NOPATH);
            return;
        }
        if (p1[0] != p2[0]) {           /* anderes Laufwerk              */
            set_err(f, 0x11);
            return;
        }
        cpy(q.path, p1);
        cpy(q.path2, p2);
        if (dem(DEM_RENAME))
            set_err(f, q.err);
        return;
    case 0x57:
        if ((s = hnd_sft(f->bx)) < 0) {
            set_err(f, E_HANDLE);
            return;
        }
        if (AL(f) == 0) {
            f->cx = sftab[s].time;
            f->dx = sftab[s].date;
        } else if (AL(f) == 1) {
            sftab[s].time = f->cx;
            sftab[s].date = f->dx;
            /* wie MS-DOS $FILE_TIMES: "kein Datum beim Schliessen" setzen
               und "unveraendert" loeschen (Redirectoren lesen die Bits) */
            sftab[s].flags = (sftab[s].flags & ~0x40) | 0x4000;
        } else if (AL(f) == 2 || AL(f) == 3) {
            /* erweiterte Attribute (DOS 4.0): wie dessen EXTATTR.ASM eine
               leere Liste - COMMAND.COM 4.0 fragt so die Codepage einer
               Datei (TYPE, COPY) */
            if (f->cx == 1) {
                set_err(f, E_NOMEM);
                return;
            }
            if (f->cx)
                W(f->es, f->di) = 0;
            f->cx = 2;
        } else if (AL(f) != 4)          /* setzen: ohne Wirkung          */
            set_err(f, E_FUNC);
        return;
    case 0x5C:
        if ((s = hnd_sft(f->bx)) < 0) {
            set_err(f, E_HANDLE);
            return;
        }
        if (IS_DEV(s))
            return;
        if (IS_NET(s)) {
            if ((e = rdr_lock(&sftab[s], AL(f), ((u32)f->cx << 16) | f->dx,
                              ((u32)f->si << 16) | f->di)) != 0)
                set_err(f, e);
            return;
        }
        q.handle = sftab[s].hnd;
        q.pos = ((u32)f->cx << 16) | f->dx;
        q.count = ((u32)f->si << 16) | f->di;
        q.flags = AL(f) ? DEM_F_UNLOCK : 0;
        if (dem(DEM_LOCK))
            set_err(f, q.err);
        return;
    case 0x60:
        truename(f);
        return;
    case 0x67: {                        /* Zahl der Handles              */
        u16 p = cur_psp(), seg;
        unsigned k, old = W(p, 0x32);
        u8 __far *o = jft(p);
        n = f->bx;
        if (n <= 20) {
            if (n < old) {
                for (k = n; k < old; k++)
                    if (o[k] != 0xFF) {
                        set_err(f, E_NOHANDLES);
                        return;
                    }
            }
            if (W(p, 0x36) != p || W(p, 0x34) != 0x18) {
                for (k = 0; k < 20; k++)
                    B(p, 0x18 + k) = k < old ? o[k] : 0xFF;
                seg = W(p, 0x34) ? 0 : W(p, 0x36);
                W(p, 0x34) = 0x18;
                W(p, 0x36) = p;
                if (seg)                /* Tabelle von 67h wieder frei   */
                    mem_free(seg);
            }
            W(p, 0x32) = 20;            /* so viele hat der PSP          */
            return;
        }
        if (n <= old)
            return;
        seg = mem_alloc((n + 15) >> 4, p, 0);
        if (!seg) {
            set_err(f, E_NOMEM);
            return;
        }
        for (k = 0; k < n; k++)
            B(seg, k) = k < old ? o[k] : 0xFF;
        k = W(p, 0x34) ? 0 : W(p, 0x36);
        W(p, 0x32) = n;
        W(p, 0x34) = 0;
        W(p, 0x36) = seg;
        if (k)                          /* vergroessert: alte Tabelle frei */
            mem_free(k);
        return;
    }
    case 0x29:
        parse_fn(f);
        return;
    case 0x69:                          /* Seriennummer 00 lesen, 01 setzen */
        d = BL(f) ? BL(f) - 1 : cur_drv;
        if (!drive_ok(d) || dinfo(d)) {
            set_err(f, E_DRIVE);
            return;
        }
        if (AL(f) == 0) {
            serial_out(f->ds, f->dx);
            f->ax = 0;
        } else
            set_err(f, E_DENIED);
        return;
    case 0x0F: case 0x10: case 0x11: case 0x12: case 0x13: case 0x14:
    case 0x15: case 0x16: case 0x17: case 0x21: case 0x22: case 0x23:
    case 0x24: case 0x27: case 0x28:
        fcb_fn(f);
        return;
    case 0x32: case 0x1F: {
        u8 *p;
        d = AH(f) == 0x32 && DL(f) ? DL(f) - 1 : cur_drv;
        if (d >= NDRV || (p = dpb_of(d)) == 0) {
            AL(f) = 0xFF;
            return;
        }
        f->ds = kseg;
        f->bx = (u16)p;
        AL(f) = 0;
        return;
    }
    case 0x73:
        abs7305(f);
        return;
    case 0x71:                          /* lange Namen (lfn.c)           */
        lfn_fn(f);
        return;
    default:
        set_err(f, E_FUNC);
        return;
    }
}

