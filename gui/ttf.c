/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - TrueType-Schriften (docs/GUI-WIN16.md "Stand: TrueType").
 * Eigener Rasterer nach der TrueType-Spezifikation (Apple/Microsoft,
 * oeffentlich): Tabellen head/hhea/maxp/OS2/cmap/loca/hmtx/glyf/name,
 * Umrisse in 26.6-Festkomma, quadratische Kurven als Strecken, Zeilen mit
 * der Nicht-Null-Regel gefuellt (Punktmitte; schmale Stellen setzen einen
 * Punkt - Ausfallschutz), keine Hinweise (Hinting), schwarzweiss.
 *
 * Schriften sucht tt_scan in WINDIR\SYSTEM, WINDIR und X:\DOS\FONTS
 * (COREFONT); die Dateien kommen nie ins Repository. Das Ergebnis merkt
 * X:\DOS\SYSTEM\FONTS.LST (siehe lst_load). Eine verwirklichte
 * Schrift (Gesicht, Pixelgroesse, Fett nachgebildet) haelt ihre Zeichen 32..255
 * (ANSI) in einem eigenen Segment, gezeichnet wird in gdi.c.
 */
#include "gui.h"
#include "ttf.h"
#include "t1.h"
#include "ttint.h"
#include "version.h"

WORD  API _lopen(LPCSTR name, WORD mode);
WORD  API _lcreat(LPCSTR name, WORD attr);
WORD  API _lwrite(WORD h, LPCSTR p, WORD n);
WORD  API f_shut(WORD h);
WORD  API f_own(WORD h);                /* krnl.c: haelt die GUI offen */
WORD  API _lread(WORD h, LPVOID p, WORD n);
DWORD API _llseek(WORD h, DWORD pos, short how);
WORD  API GetWindowsDirectory(LPSTR buf, WORD n);
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
WORD  API GetProfileInt(LPCSTR sec, LPCSTR key, short def);

/* ---- Gesichter ------------------------------------------------------ */
/* Die Tabelle waechst mit den Schriften (fc_room). Vorher war bei 48
   Schluss: mit den Schriften von Office und den Core Fonts fehlten die
   letzten aus \DOS\FONTS (Times New Roman, Verdana ...). Obergrenze: fc_n,
   fh_face (0FEh/0FFh besonders) und rfont.face sind Bytes */
#define NFACE   240
#define FC_STEP 48
struct face {
    char  fam[32];              /* Familienname (name-Tabelle ID 1)     */
    char  path[64];
    BYTE  style;                /* Bit 0 fett, Bit 1 kursiv (macStyle)  */
    BYTE  sym;                  /* cmap 3/0 (Symbol)                    */
    BYTE  pitch;                /* 1 = feste Breite (post isFixedPitch) */
    BYTE  raster;               /* 1 = Rasterschrift (.FON)             */
    WORD  wgt;                  /* .FON: dfWeight der Groessen          */
    BYTE  t1;                   /* 1 = Type 1 (.PFB/.PFA), 2 = CFF (t1.c) */
    WORD  upem;                 /* Type 1: 1/FontMatrix, sonst Geviert  */
    short ya, yd;               /* Type 1: FontBBox oben, unten; sonst
                                   Ober- und Unterlaenge (roh)          */
    short avg, mx, nul;         /* roh: mittlere und groesste Breite,
                                   Vorschub der '0' bei fester Breite   */
};
static WORD fc_sel;             /* Segment: struct face[fc_cap]         */
static WORD fc_cap;
static BYTE fc_n, fc_done;
#define FC(i)   ((struct face FAR *)MKFP(fc_sel, (i) * sizeof(struct face)))
/* Tabelle auf n Plaetze zu sz Byte vergroessern (used belegt); 0 = kein
   Speicher, die alte bleibt */
static int tab_grow(WORD *sel, WORD *cap, WORD used, WORD n, WORD sz)
{
    WORD s;
    if (n <= *cap)
        return 1;
    s = seg_new(n * sz);
    if (!s)
        return 0;
    if (*sel) {
        if (used)
            fmemcpy(MKFP(s, 0), MKFP(*sel, 0), used * sz);
        seg_del(*sel);
    }
    *sel = s;
    *cap = n;
    return 1;
}
/* Platz fuer ein weiteres Gesicht? FC()-Zeiger davor gelten nicht mehr */
static int fc_room(void)
{
    return fc_n < fc_cap ||
           (fc_n < NFACE && tab_grow(&fc_sel, &fc_cap, fc_n, fc_cap + FC_STEP, sizeof(struct face)));
}

/* ---- verwirklichte Schriften ---------------------------------------- */
/* PowerPoint 4 nutzt beim Blaettern reihum gut 30 Groessen (Folie, Drucker,
   Bildschirm): mit 8 Plaetzen wurden staendig Schriften neu eingerichtet
   und Zeichen neu gerastert (B23). Mehr als NRF_MIN nur, solange reichlich
   Hauptspeicher frei ist: 4 MB, ab 16 Plaetzen 8 MB */
#ifdef CPU386
#define NRF     32
#else
#define NRF     16              /* 5.x: rf_gid liegt dort immer im Speicher */
#endif
#define NRF_MIN 8
#define NRF_KB(i) ((i) < 16 ? 4096UL : 8192UL)
#define NCH     224             /* Zeichen 32..255                      */
#define GC_HEAD (NCH * sizeof(struct ttg))
#define GC_INIT (GC_HEAD + 0x1000u)     /* Glyphensegment am Anfang      */
struct rfont {
    BYTE  used, face, bold;     /* bold: nachgebildet                    */
    BYTE  kind;                 /* 0 TrueType/Raster, 1 Type 1           */
    BYTE  ital;                 /* kursiv nachgebildet (geschert)        */
    BYTE  mas;                  /* Masse einer Rasterschrift: ras_tab + 1 */
    WORD  xsel;                 /* Type 1: Zeichenbefehle (t1.c)         */
    WORD  ppem, sel, top;       /* Glyphensegment, erstes freies Byte    */
    WORD  selsz;                /* Groesse des Glyphensegments           */
    WORD  stamp;
    struct ttm m;
    /* aus der Datei */
    WORD  upem, nhm, ngl, locl;
    DWORD o_loca, o_glyf, o_hmtx;
};
/* Platz NRF: nur Masse, ohne Zeichen (zelle_em, tt_enummet, tt_nurmass) */
static struct rfont rf[NRF + 1];
#define zt rf[NRF]
/* Zeichen -> Glyphennummer je Platz, fern (DGROUP ist knapp) */
static WORD __far rf_gid[NRF][NCH];
#define RGID(r)      rf_gid[(r) - rf]
/* Tabelle ATwd gelesen: Vorschub ohne Rastern, die Abweichungen vom
   linearen Wert stehen (+ 128) auf dem Platz von hdmx (tt_widths) */
static BYTE __far rf_wd[NRF];
#define RWD(r)       rf_wd[(r) - rf]
/* Rasterschrift (.FON): upem = 0; statt der Zeichennummern (gid) stehen
   in gid[] die Angaben zur geladenen FNT-Ressource (im Glyphensegment ab
   GC_HEAD, dahinter die umgesetzten Zeichen) */
/* Zeichentabelle fuer alle 256 Codes: Symbolschriften belegen auch 0..31
   (Werkzeuge von PageMaker 5 auf 20..31 - lagen alle auf dem Platz des
   Leerzeichens, der Werkzeugkasten zeigte achtmal denselben Pfeil) */
#define RS_HEAD (256 * sizeof(struct ttg))
#define RS_GBASE(r)  RGID(r)[0]        /* erstes Byte fuer Zeichen     */
#define RS_VER(r)    RGID(r)[1]        /* 200h oder 300h               */
#define RS_FIRST(r)  RGID(r)[2]
#define RS_LAST(r)   RGID(r)[3]
#define RS_DEF(r)    RGID(r)[4]
#define RS_LEN(r)    RGID(r)[5]        /* Laenge der FNT-Daten         */
#define RS_LFH(r)    RGID(r)[6]        /* angefragte lfHeight          */
#define RS_HK(r)     RGID(r)[7]        /* Vergroesserung senkrecht     */
#define RS_WK(r)     RGID(r)[8]        /* waagrecht (hoechstens 5)     */
#define RS_BH(r)     RGID(r)[9]        /* Hoehe in der Datei           */
#define RS_MB(r)     RGID(r)[10]       /* fett nur in den Massen       */
#define RS_WT(r)     RGID(r)[11]       /* angefragtes Gewicht          */
WORD tt_rqwt = 400;                     /* lfWeight der Anfrage (gdi.c) */
#define IS_RASTER(r) (!(r)->upem)
#define GBASE(r)     (IS_RASTER(r) ? RS_GBASE(r) : GC_HEAD)
static WORD rf_clock;
static BYTE __far rf_hp[NRF];   /* Hinten noch nicht eingerichtet        */
static BYTE __far rf_dty[NRF];  /* 1 = neue Zeichen seit dem Sichern     */
DWORD free_kb(void);            /* user2.c                               */
static BYTE rq_ital;            /* tt_realize: kursiv nachbilden        */

/* Arbeitsspeicher fuer einen Umriss (ein Segment) */
#define NPT     1200
#define NEDGE   2400
#define W_PX    0                       /* short x[NPT]                 */
#define W_PY    (W_PX + 2 * NPT)
#define W_FL    (W_PY + 2 * NPT)        /* BYTE flags[NPT]              */
#define W_EP    (W_FL + NPT)            /* WORD end[256]                */
#define W_ED    (W_EP + 512)            /* short e[NEDGE][4]            */
#define W_BUF   (W_ED + 8 * NEDGE)      /* Rohdaten eines Glyphs        */
#define W_BUFN  8192
#define W_ROW   (W_BUF + W_BUFN)        /* Bitmap im Bau (256 Zeilen*32) */
#define W_END   (W_ROW + 8192)
static WORD ws;                         /* Arbeitssegment               */
static WORD npt, nedge;
#define PX(i)   (((short FAR *)MKFP(ws, W_PX))[i])
#define PY(i)   (((short FAR *)MKFP(ws, W_PY))[i])
#define PFL(i)  (((BYTE FAR *)MKFP(ws, W_FL))[i])
#define ED(i)   ((short FAR *)MKFP(ws, W_ED + (i) * 8))

static WORD fh = 0xFFFF;                /* offene Datei                 */
/* Kleine Stuecke (Kopffelder, Namen, loca, hmtx, einzelne Glyphen) aus
   gemerkten Abschnitten der offenen Datei. Je Zeichen wechseln sich loca,
   glyf und hmtx ab: mit nur einem Abschnitt las jedes Zeichen dreimal neu
   (Word, erster Start: 7.000 Leseaufrufe, 25.12.2026). Ein Abschnitt
   beginnt an einer durch FBUF / 2 teilbaren Stelle, ein Stueck bis FBUF / 2
   liegt also immer ganz darin */
#define FBUF    1024
#define NFB     4
static BYTE __far fb[NFB][FBUF];
static DWORD __far fb_pos[NFB];
static WORD __far fb_n[NFB];            /* 0 = nichts gemerkt            */
static BYTE __far fb_i;                 /* zuletzt gelesener Abschnitt   */
static void fb_leer(void) { WORD i; for (i = 0; i < NFB; i++) fb_n[i] = 0; }
static BYTE fh_face = 0xFF;

static WORD be16(const BYTE FAR *p) { return (WORD)p[0] << 8 | p[1]; }
static DWORD be32(const BYTE FAR *p) { return (DWORD)be16(p) << 16 | be16(p + 2); }

#define TD_MAX  64
static BYTE __far td[TD_MAX * 16];      /* Tabellenverzeichnis der offenen Datei */
static WORD td_n;
static BYTE td_ok;
static BYTE fc_lst;                     /* Gesichter aus FONTS.LST      */
static void lst_kill(void);
static void fc_weg(WORD f);
static void tfc_leer(void);
static void rf_leer(int i);
static BYTE __far fc_ref[NFACE];        /* AddFontResource darueber hinaus */
static short __far fc_da;
static BYTE tt_aus;                     /* WIN.INI [TrueType] TTEnable=0 */
static int f_open(int face)
{
    if (fh != 0xFFFF && fh_face == face)
        return 0;
    if (fh != 0xFFFF)
        f_shut(fh);
    fh = f_own(_lopen(FC(face)->path, 0));
    fh_face = fh == 0xFFFF ? 0xFF : (BYTE)face;
    fb_leer();
    td_ok = 0;                                  /* Verzeichnis neu lesen */
    if (fh == 0xFFFF && fc_lst)                 /* gemerkte Datei weg    */
        lst_kill();
    return fh == 0xFFFF ? -1 : 0;
}
static int f_rd(DWORD pos, void FAR *p, WORD n)
{
    if (n <= FBUF / 2) {
        WORD i;
        for (i = 0; i < NFB; i++)
            if (fb_n[i] && pos >= fb_pos[i] && pos + n <= fb_pos[i] + fb_n[i])
                break;
        if (i == NFB) {
            i = fb_i = (fb_i + 1) % NFB;
            fb_pos[i] = pos & ~(DWORD)(FBUF / 2 - 1);
            fb_n[i] = 0;
            if (_llseek(fh, fb_pos[i], 0) != fb_pos[i])
                return -1;
            fb_n[i] = _lread(fh, fb[i], FBUF);
            if (fb_n[i] > FBUF)                 /* Lesefehler            */
                fb_n[i] = 0;
            if (pos + n > fb_pos[i] + fb_n[i])
                return -1;
        }
        fmemcpy(p, fb[i] + (WORD)(pos - fb_pos[i]), n);
        return 0;
    }
    if (_llseek(fh, pos, 0) != pos)
        return -1;
    return _lread(fh, p, n) == n ? 0 : -1;
}
static WORD f_rd16(DWORD pos)
{
    static BYTE b[2];
    return f_rd(pos, (void FAR *)b, 2) ? 0 : be16(b);
}

/* Tabellenverzeichnis: Lage einer Tabelle, 0 = fehlt. Das Verzeichnis
   der offenen Datei wird einmal gelesen und gemerkt - vorher kostete
   jede Suche bis zu 2 x 64 Seek/Read-Aufrufe, und rf_load sucht acht
   Tabellen (PowerPoint 4 auf dem 386: Minuten je Folie) */
static DWORD tbl(const char *tag, DWORD FAR *len)
{
    WORD i;
    BYTE FAR *h;
    if (!td_ok) {
        static BYTE hd[12];
        if (f_rd(0, (void FAR *)hd, 12))
            return 0;
        td_n = be16(hd + 4);
        if (td_n > TD_MAX)
            td_n = TD_MAX;
        if (td_n && f_rd(12, (void FAR *)td, td_n * 16))
            return 0;
        td_ok = 1;
    }
    for (i = 0, h = td; i < td_n; i++, h += 16)
        if (h[0] == tag[0] && h[1] == tag[1] && h[2] == tag[2] && h[3] == tag[3]) {
            if (len)
                *len = be32(h + 12);
            return be32(h + 8);
        }
    return 0;
}

/* ---- Gesichter suchen ------------------------------------------------ */
/* Name nameID id (Microsoft UTF-16BE vor Macintosh) -> out (ANSI, n) */
static void name_id(WORD id, char FAR *out, WORD n)
{
    static BYTE r[12];
    DWORD o = tbl("name", 0), so;
    WORD c, i, k, best = 0xFFFF, bl = 0, bo = 0;
    out[0] = 0;
    if (!o)
        return;
    c = f_rd16(o + 2);
    so = o + f_rd16(o + 4);
    for (i = 0; i < c && i < 64; i++) {
        if (f_rd(o + 6 + (DWORD)i * 12, (void FAR *)r, 12))
            return;
        if (be16(r + 6) != id)
            continue;
        if (be16(r) == 3 && best != 3) {        /* Microsoft, UTF-16BE  */
            best = 3; bl = be16(r + 8); bo = be16(r + 10);
        } else if (be16(r) == 1 && best == 0xFFFF) {
            best = 1; bl = be16(r + 8); bo = be16(r + 10);
        }
    }
    if (best == 0xFFFF)
        return;
    if (bl > 126)
        bl = 126;
    if (f_rd(so + bo, MKFP(ws, W_BUF), bl))
        return;
    for (i = k = 0; i < bl && k + 1 < n; i += best == 3 ? 2 : 1) {
        BYTE ch = ((BYTE FAR *)MKFP(ws, W_BUF))[best == 3 ? i + 1 : i];
        out[k++] = (char)ch;
    }
    out[k] = 0;
}
static WORD cmap_lookup(WORD ch);
static void face_mass(struct face FAR *f);
static void face_name(struct face FAR *f) { name_id(1, f->fam, sizeof(f->fam)); }

/* Endung einer Umrissschrift: .TTF oder .OTF (OpenType mit TrueType-
   Umrissen; mit CFF-Umrissen weist add_ttf sie ab) */
static int is_ttx(LPCSTR n, WORD l)
{
    return l > 4 && (!fstricmp(n + l - 4, ".TTF") || !fstricmp(n + l - 4, ".OTF"));
}

/* Platz der Datei path: ihr alter (auch abgemeldet, fam leer) oder ein
   neuer am Ende; -1 = keiner */
static int fc_platz(LPCSTR path)
{
    WORD i;
    if (fstrlen(path) > 63)
        return -1;
    for (i = 0; i < fc_n; i++)
        if (!fstricmp(FC(i)->path, path))
            return i;
    return fc_room() ? fc_n : -1;
}
/* Gesicht i ist (wieder) da -> i */
static int fc_neu(WORD i)
{
    if (i == fc_n)
        fc_n++;
    fc_ref[i] = 0;
    tm_gen++;
    return i;
}

/* eine TTF-Datei (voller Pfad) als Gesicht aufnehmen -> Gesicht, -1. Eine
   abgemeldete wird neu gelesen: bis 30.12.2026 kam sie erst mit dem
   naechsten Start der Oberflaeche wieder */
static int add_ttf(LPCSTR path)
{
    struct face FAR *f;
    int i = fc_platz(path);
    if (i < 0)
        return -1;
    if (i < fc_n && (FC(i)->fam[0] || tt_aus))  /* schon bekannt         */
        return FC(i)->fam[0] ? i : -1;
    if (i < fc_n && fc_lst)                     /* andere Datei? FONTS.LST und */
        lst_kill();                             /* GLYPHS.DAT gelten nicht mehr */
    f = FC(i);
    fmemset((void FAR *)f, 0, sizeof(*f));
    fstrncpy(f->path, path, sizeof(f->path));
    if (fh_face == (BYTE)i)                     /* frueher gescheitert,  */
        fh_face = 0xFE;                         /* abgemeldet: neu oeffnen */
    if (f_open(i))
        return -1;
    {
        DWORD h = tbl("head", 0), c = tbl("cmap", 0), p = tbl("post", 0);
        WORD k, nt;
        if (!h || !c)
            return -1;
        if (!tbl("glyf", 0)) {                  /* OpenType mit CFF     */
            if (!tbl("CFF ", 0))
                return -1;
            f->t1 = 2;
        }
        f->style = (BYTE)(f_rd16(h + 44) & 3);
        nt = f_rd16(c + 2);
        for (k = 0; k < nt && k < 16; k++)
            if (f_rd16(c + 4 + k * 8) == 3 && f_rd16(c + 6 + k * 8) == 0)
                f->sym = 1;
        if (p)
            f->pitch = f_rd16(p + 14) || f_rd16(p + 12) ? 1 : 0;   /* isFixedPitch */
    }
    face_mass(f);
    face_name(f);
    if (!f->fam[0])
        return -1;
    return fc_neu(i);
}

static void f_done(void)
{
    if (fh != 0xFFFF) {
        f_shut(fh);
        fh = 0xFFFF;
        fh_face = 0xFF;
    }
}

/* ---- Rasterschriften (.FON) ----------------------------------------
   NE-Datei mit Ressourcen FONT (8008h), je Groesse eine im FNT-Format
   2.0/3.0 (Windows 3.x SDK: Kopf mit dfAscent 74, dfInternalLeading 76,
   dfExternalLeading 78, dfItalic 80, dfWeight 83, dfCharSet 85,
   dfPixHeight 88, dfPitchAndFamily 90, dfAvgWidth 91, dfMaxWidth 93,
   dfFirstChar 95, dfLastChar 96, dfDefaultChar 97, dfFace 105; Zeichen-
   tabelle ab 118 (2.0: Breite, Stelle je 2 Byte) bzw. 148 (3.0: Breite
   2, Stelle 4 Byte); Bitmap spaltenweise zu 8 Punkten, je dfPixHeight
   Byte). Vektorschriften (dfType Bit 0) bleiben draussen. Eigene
   Umsetzung nach der Formatbeschreibung. */
static WORD fon_h = 0xFFFF;
static WORD fon_sh, fon_n;              /* Ausrichtung, Zahl der FONT    */
static DWORD fon_rt;                    /* Stelle der Eintraege          */
/* Datei oeffnen, FONT-Ressourcen suchen -> Zahl, 0 = keine */
static WORD fon_open(LPCSTR path)
{
    BYTE FAR *b = (BYTE FAR *)MKFP(ws, W_BUF);
    WORD ne, o, cnt;
    DWORD rt;
    fon_n = 0;
    fon_h = _lopen(path, 0);
    if (fon_h == 0xFFFF)
        return 0;
    if (_lread(fon_h, b, 64) != 64 || b[0] != 'M' || b[1] != 'Z')
        return 0;
    ne = *(WORD FAR *)(b + 0x3C);
    if (_llseek(fon_h, ne, 0) != ne || _lread(fon_h, b, 64) != 64 || b[0] != 'N' || b[1] != 'E')
        return 0;
    rt = ne + *(WORD FAR *)(b + 0x24);
    if (_llseek(fon_h, rt, 0) != rt || _lread(fon_h, b, 2048) < 16)
        return 0;
    fon_sh = *(WORD FAR *)b;
    for (o = 2; o + 8 <= 2048 && *(WORD FAR *)(b + o); o += 8 + cnt * 12) {
        cnt = *(WORD FAR *)(b + o + 2);
        if (*(WORD FAR *)(b + o) == 0x8008) {
            fon_rt = rt + o + 8;
            fon_n = cnt;
            break;
        }
    }
    return fon_n;
}
static void fon_close(void)
{
    if (fon_h != 0xFFFF)
        f_shut(fon_h);
    fon_h = 0xFFFF;
}
/* Kopf (118 Byte) und Name der k-ten FONT-Ressource nach W_BUF;
   -> Stelle in der Datei, 0 = unbrauchbar */
static DWORD fon_head(WORD k, WORD FAR *len)
{
    BYTE FAR *b = (BYTE FAR *)MKFP(ws, W_BUF);
    WORD FAR *e = (WORD FAR *)MKFP(ws, W_BUF + 200);
    DWORD pos, fo, l;
    WORD v;
    if (_llseek(fon_h, fon_rt + k * 12, 0) != fon_rt + k * 12 || _lread(fon_h, e, 12) != 12)
        return 0;
    pos = (DWORD)e[0] << fon_sh;
    l = (DWORD)e[1] << fon_sh;
    *len = l > 0x8000UL ? 0x8000U : (WORD)l;
    if (_llseek(fon_h, pos, 0) != pos || _lread(fon_h, b, 118) != 118)
        return 0;
    v = *(WORD FAR *)b;
    if ((v != 0x200 && v != 0x300) || (b[66] & 1))
        return 0;                               /* Vektorschrift         */
    fo = pos + *(DWORD FAR *)(b + 105);
    b[118] = 0;
    if (_llseek(fon_h, fo, 0) == fo)
        _lread(fon_h, b + 118, 31);
    b[149] = 0;
    return pos;
}
/* .FON: je Familie und Stil ein Gesicht; fon_cnt = Zahl der Groessen
   (Rueckgabe von AddFontResource wie Windows 3.1) */
static WORD fon_cnt;
static void add_fon(LPCSTR path)
{
    BYTE FAR *b = (BYTE FAR *)MKFP(ws, W_BUF);
    WORD k, n, i, len;
    fon_cnt = 0;
    if (fstrlen(path) > 63 || !(n = fon_open(path))) {
        fon_close();
        return;
    }
    fon_cnt = n;
    for (k = 0; k < n; k++) {
        struct face FAR *f;
        BYTE st;
        WORD wgt;
        if (!fon_head(k, &len) || !b[118])
            continue;
        wgt = *(WORD FAR *)(b + 83);
        st = (BYTE)((wgt >= 600 ? 1 : 0) | (b[80] ? 2 : 0));
        for (i = 0; i < fc_n; i++)
            if (FC(i)->raster && FC(i)->style == st &&
                !fstricmp(FC(i)->path, path) && !fstricmp(FC(i)->fam, (LPCSTR)(b + 118)))
                break;
        if (i < fc_n)
            continue;
        for (i = 0; i < fc_n; i++)              /* abgemeldet: Platz wieder */
            if (FC(i)->raster && !FC(i)->fam[0] && !fstricmp(FC(i)->path, path))
                break;
        if (i == fc_n && !fc_room())
            break;
        f = FC(i);
        fmemset((void FAR *)f, 0, sizeof(*f));
        fstrncpy(f->path, path, sizeof(f->path));
        fstrncpy(f->fam, (LPCSTR)(b + 118), sizeof(f->fam));
        f->style = st;
        f->wgt = wgt;
        f->raster = 1;
        f->pitch = (b[90] & 1) ? 0 : 1;
        f->sym = b[85] == 2;
        fc_neu(i);
    }
    fon_close();
}

/* EnumFonts fuer Rasterschriften: k-te Groesse der Familie des Gesichts
   (alle Schnitte, Reihenfolge der Datei) -> LOGFONT (50 Byte) und
   TEXTMETRIC (31 Byte) wie Windows 3.1 (R_TXT Enum.*); 0 = keine mehr */
int tt_rsenum(int face, WORD k, BYTE FAR *lf, BYTE FAR *tm)
{
    BYTE FAR *b = (BYTE FAR *)MKFP(ws, W_BUF);
    WORD n, i, len, hit = 0;
    tt_scan();
    if (face < 0 || face >= fc_n || !FC(face)->raster || !(n = fon_open(FC(face)->path))) {
        fon_close();
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (!fon_head(i, &len) || fstricmp((LPCSTR)(b + 118), FC(face)->fam))
            continue;
        if (hit++ == k)
            break;
    }
    fon_close();
    if (i == n)
        return 0;
    fmemset(lf, 0, 50);
    fmemset(tm, 0, 31);
    *(short FAR *)lf = *(short FAR *)(b + 88);          /* lfHeight     */
    *(short FAR *)(lf + 2) = *(short FAR *)(b + 91);    /* lfWidth      */
    *(short FAR *)(lf + 8) = *(short FAR *)(b + 83);    /* lfWeight     */
    lf[10] = b[80]; lf[11] = b[81]; lf[12] = b[82];
    lf[13] = b[85];
    lf[14] = 1; lf[15] = 2; lf[16] = 1;                 /* STRING, STROKE, DRAFT */
    lf[17] = (BYTE)((b[90] & 0xF0) | ((b[90] & 1) ? 2 : 1));
    fstrncpy((LPSTR)(lf + 18), FC(face)->fam, 32);
    *(short FAR *)tm = *(short FAR *)(b + 88);
    *(short FAR *)(tm + 2) = *(short FAR *)(b + 74);
    *(short FAR *)(tm + 4) = *(short FAR *)(b + 88) - *(short FAR *)(b + 74);
    *(short FAR *)(tm + 6) = *(short FAR *)(b + 76);
    *(short FAR *)(tm + 8) = *(short FAR *)(b + 78);
    *(short FAR *)(tm + 10) = *(short FAR *)(b + 91);
    *(short FAR *)(tm + 12) = *(short FAR *)(b + 93);
    *(short FAR *)(tm + 14) = *(short FAR *)(b + 83);
    tm[16] = b[80]; tm[17] = b[81]; tm[18] = b[82];
    tm[19] = b[95]; tm[20] = b[96];
    tm[21] = (BYTE)(b[95] + b[97]); tm[22] = (BYTE)(b[95] + b[98]);
    tm[23] = b[90]; tm[24] = b[85];
    *(short FAR *)(tm + 27) = *(short FAR *)(b + 70);
    *(short FAR *)(tm + 29) = *(short FAR *)(b + 72);
    return 1;
}

/* Type 1: .PFB/.PFA (pfm: zugehoerige .PFM oder 0 = daneben suchen) */
#define T1I     ((struct t1info FAR *)MKFP(ws, W_ROW + 4096))
static int add_t1(LPCSTR pfb, LPCSTR pfm)
{
    struct face FAR *f;
    struct t1info FAR *fi = T1I;
    int i = fc_platz(pfb);
    if (i < 0)
        return -1;
    if (i < fc_n && FC(i)->fam[0])
        return i;
    if (t1_face(pfb, pfm, fi, (BYTE FAR *)MKFP(ws, W_BUF)))
        return -1;
    f = FC(i);
    fmemset((void FAR *)f, 0, sizeof(*f));
    fstrncpy(f->path, pfb, sizeof(f->path));
    fstrncpy(f->fam, fi->fam, sizeof(f->fam));
    f->style = fi->style & 3;
    f->pitch = fi->pitch;
    f->sym = fi->sym;
    f->t1 = 1;
    f->upem = fi->upem;
    f->ya = fi->bbox[3];
    f->yd = fi->bbox[1];
    return fc_neu(i);
}
static int is_t1(LPCSTR n, WORD l)
{
    return l > 4 && (!fstricmp(n + l - 4, ".PFB") || !fstricmp(n + l - 4, ".PFA"));
}

/* Schriftdateien eines Verzeichnisses. ff_dir setzt es, ff_next liest
   Eintrag i: -1 = Ende, 0 = keine Schrift, 1 = Schrift, 2 = ATM.INI
   (Pfad in ff_pat, Verzeichniseintrag in ff_e) */
static struct fapi_dirent ff_e;
static char ff_pat[80];
static WORD ff_n;
static void ff_dir(LPCSTR dir)
{
    for (ff_n = 0; dir[ff_n] && ff_n < 60; ff_n++)
        ff_pat[ff_n] = dir[ff_n];
    ff_pat[ff_n] = 0;
}
static int ff_next(WORD i)
{
    static const char __far atm[] = "ATM.INI";
    WORD x;
    int k = 1;
    ff_pat[ff_n] = 0;
    x = fapi_call(NK_FINDENTRY, (WORD)&ff_e, i, (WORD)ff_pat);
    if (NK_FAILED(x))
        return -1;
    x = fstrlen(ff_e.name);
    if (x < 5 || (ff_e.attr & 0x10) || ff_n + x + 2 > 63)
        return 0;
    if (!is_ttx(ff_e.name, x) && !is_t1(ff_e.name, x) && fstricmp(ff_e.name + x - 4, ".FON")) {
        if (fstricmp(ff_e.name, atm))
            return 0;
        k = 2;
    }
    ff_pat[ff_n] = '\\';
    fstrncpy(ff_pat + ff_n + 1, ff_e.name, 62 - ff_n);
    return k;
}

/* Gefundene Schriftdateien (Groesse, Datum) fuer FONTS.LST */
#define NFREC   320
#define FR_STEP 64
struct frec {
    char  path[64];
    DWORD size;
    WORD  date, time;
    WORD  seen;                 /* beim Vergleich wiedergefunden         */
};
static WORD fr_sel;             /* Segment: struct frec[fr_cap], 0 = keins */
static WORD fr_cap;
/* Merkliste von tt_find (dort erklaert) */
#define NTFC    8
static struct { char fam[32]; BYTE style, n, ras; short r; } __far tfc[NTFC];
static WORD fr_n;               /* > NFREC: zu viele, nicht merken       */
#define FR(i)   ((struct frec FAR *)MKFP(fr_sel, (i) * sizeof(struct frec)))
static void fr_add(void)
{
    if (!fr_sel || fr_n >= NFREC ||
        (fr_n >= fr_cap &&
         !tab_grow(&fr_sel, &fr_cap, fr_n, fr_cap + FR_STEP, sizeof(struct frec)))) {
        fr_n = NFREC + 1;
        return;
    }
    fmemset(FR(fr_n), 0, sizeof(struct frec));
    fstrncpy(FR(fr_n)->path, ff_pat, 64);
    FR(fr_n)->size = ff_e.size;
    FR(fr_n)->date = ff_e.date;
    FR(fr_n)->time = ff_e.time;
    fr_n++;
}
/* ff_pat/ff_e unveraendert gemerkt? */
static int fr_same(void)
{
    WORD i;
    for (i = 0; i < fr_n; i++)
        if (!FR(i)->seen && FR(i)->size == ff_e.size && FR(i)->date == ff_e.date &&
            FR(i)->time == ff_e.time && !fstricmp(FR(i)->path, ff_pat)) {
            FR(i)->seen = 1;
            return 1;
        }
    return 0;
}

static void scan_dir(LPCSTR dir)
{
    WORD i, l;
    int k;
    ff_dir(dir);
    for (i = 0; fc_room() && (k = ff_next(i)) >= 0; i++) {
        if (!k)
            continue;
        fr_add();
        if (k == 2)
            continue;
        l = fstrlen(ff_pat);
        if (!fstricmp(ff_pat + l - 4, ".FON"))
            add_fon(ff_pat);
        else if (is_t1(ff_pat, l))
            add_t1(ff_pat, 0);
        else
            add_ttf(ff_pat);
    }
    f_done();
}

/* ---- .FOT (Schriftressource von Windows 3.1) -------------------------
   NE-Datei ohne Segmente mit einer Ressource FONTDIR (Typ 7) und einer
   vom Typ 0CCh: Name der TTF-Datei (ohne Pfad = im SYSTEM-Verzeichnis
   von Windows bzw. neben der .FOT). Name -> W_BUF. */
static int fot_ttf(LPCSTR fot, char FAR *out, WORD n)
{
    BYTE FAR *b = (BYTE FAR *)MKFP(ws, W_BUF);
    WORD h, ne, rt, sh, o, cnt, k, i;
    DWORD pos;
    h = _lopen(fot, 0);
    if (h == 0xFFFF)
        return -1;
    i = 0xFFFF;
    if (_lread(h, b, 64) == 64 && b[0] == 'M' && b[1] == 'Z') {
        ne = *(WORD FAR *)(b + 0x3C);
        if (_llseek(h, ne, 0) == ne && _lread(h, b, 64) == 64 && b[0] == 'N' && b[1] == 'E') {
            rt = ne + *(WORD FAR *)(b + 0x24);
            if (_llseek(h, rt, 0) == rt && _lread(h, b, 512) > 16) {
                sh = *(WORD FAR *)b;
                for (o = 2; o + 8 <= 512 && *(WORD FAR *)(b + o); o += 8 + cnt * 12) {
                    cnt = *(WORD FAR *)(b + o + 2);
                    if (*(WORD FAR *)(b + o) == 0x80CC && cnt) {
                        pos = (DWORD)*(WORD FAR *)(b + o + 8) << sh;
                        if (_llseek(h, pos, 0) == pos && _lread(h, b, 128) == 128)
                            i = 0;
                        break;
                    }
                }
            }
        }
    }
    f_shut(h);
    if (i)
        return -1;
    b[127] = 0;
    for (k = 0; b[k] && b[k] != '\\' && b[k] != ':'; k++)
        ;
    if (b[k]) {                                 /* mit Pfad              */
        fstrncpy(out, (LPCSTR)b, n);
        return 0;
    }
    /* ohne Pfad: neben der .FOT, sonst im SYSTEM-Verzeichnis */
    for (k = i = 0; fot[k]; k++)
        if (fot[k] == '\\' || fot[k] == ':')
            i = k + 1;
    if (i + fstrlen((LPCSTR)b) + 1 > n)
        return -1;
    fmemcpy(out, fot, i);
    fstrncpy(out + i, (LPCSTR)b, n - i);
    h = _lopen(out, 0);
    if (h != 0xFFFF) {
        f_shut(h);
        return 0;
    }
    if (n < 80)
        return 0;
    {
        static char t[84];
        fstrncpy(t, (LPCSTR)b, sizeof(t));
        tt_full(t, out);                        /* SYSTEM\name           */
    }
    return 0;
}

/* Datei aus [fonts] bzw. AddFontResource: .FOT, .TTF, .OTF oder .FON
   (voller Pfad) -> Gesicht, -1 = keine Schrift */
static int add_res(LPCSTR path)
{
    static char t[80];
    WORD l = fstrlen(path);
    int r;
    if (is_ttx(path, l))
        r = add_ttf(path);
    else if (is_t1(path, l))
        r = add_t1(path, 0);
    else if (l > 4 && !fstricmp(path + l - 4, ".FON")) {
        WORD n0 = fc_n;
        add_fon(path);
        for (r = -1; n0 > 0 && r < 0; n0--)     /* auch schon bekannt     */
            if (FC(n0 - 1)->raster && !fstricmp(FC(n0 - 1)->path, path))
                r = n0 - 1;
        if (fc_n > n0 && r < 0)
            r = fc_n - 1;
    }
    else if (l > 4 && !fstricmp(path + l - 4, ".FOT") && !fot_ttf(path, t, sizeof(t)))
        r = add_ttf(t);
    else
        r = -1;
    f_done();
    return r;
}

/* [fonts] in WIN.INI: Werte, die auf .FOT/.TTF zeigen (ohne Pfad im
   SYSTEM-Verzeichnis von Windows) */
static void scan_ini(void)
{
    WORD seg = seg_new(4096), o, n;
    char FAR *k;
    static char v[80];
    if (!seg)
        return;
    k = (char FAR *)MKFP(seg, 0);
    GetProfileString("fonts", 0, "", k, 4000);
    for (o = 0; o < 4000 && k[o]; o += fstrlen(k + o) + 1) {
        GetProfileString("fonts", k + o, "", v, 64);
        n = fstrlen(v);
        if (n < 5 || (fstricmp(v + n - 4, ".FOT") && !is_ttx(v, n)))
            continue;
        tt_full(v, (char FAR *)MKFP(seg, 4000));
        add_res((LPCSTR)MKFP(seg, 4000));
    }
    seg_del(seg);
}

/* ATM.INI [Fonts]: Name=PFM,PFB (Adobe Type Manager) */
static void scan_atm(LPCSTR ini)
{
    WORD seg = seg_new(4096), o, n, c;
    char FAR *k;
    if (!seg)
        return;
    k = (char FAR *)MKFP(seg, 0);
    GetPrivateProfileString("Fonts", 0, "", k, 3600, ini);
    for (o = 0; o < 3600 && k[o]; o += fstrlen(k + o) + 1) {
        char FAR *v = (char FAR *)MKFP(seg, 3600);
        GetPrivateProfileString("Fonts", k + o, "", v, 160, ini);
        for (c = 0; v[c] && v[c] != ','; c++)
            ;
        if (!v[c])
            continue;
        v[c] = 0;
        n = fstrlen(v + c + 1);
        if (is_t1(v + c + 1, n))
            add_t1(v + c + 1, v);
    }
    seg_del(seg);
}

/* ---- Gemerkte Schriftliste X:\DOS\SYSTEM\FONTS.LST --------------------
   Die Suche (vier Verzeichnisse Eintrag fuer Eintrag, jede Schrift
   oeffnen) kostete beim ersten Programm mit TrueType-Text auf dem 286/25
   0,7 s. Datei: Kopf, Gesichter in der Reihenfolge der Suche, gefundene
   Dateien. Sie gilt, wenn [fonts] in WIN.INI und \DOS\FONTS unveraendert
   sind; die uebrigen Verzeichnisse sieht tt_idle danach im Leerlauf
   durch. Bei jeder Aenderung wird die Datei ungueltig (leer) und beim
   naechsten Start der Oberflaeche neu gesucht. */
struct lhdr {
    char  magic[6];             /* "ATFL2" - bei neuer Bedeutung zaehlen */
    WORD  fsz, fn, rsz, rn;     /* Groesse und Zahl: struct face, frec   */
    WORD  ini, sum;             /* Pruefsummen: [fonts], Inhalt          */
    char  win[64];              /* WINDIR                                */
};
static struct lhdr __far lh;
static const char __far lst_nm[] = ":\\DOS\\SYSTEM\\FONTS.LST", lst_mg[] = "ATFL2";
static BYTE ck_dir;             /* tt_idle: Verzeichnis, 0 = fertig      */
static WORD ck_i;
static void lst_name(char FAR *p)
{
    p[0] = gui_drive();
    fstrncpy(p + 1, lst_nm, 30);
}
static BYTE __far gl_on;        /* Schriftliste gilt: GLYPHS.DAT benutzen */
static void lst_kill(void)
{
    static char __far p[32];
    WORD h;
    fc_lst = gl_on = 0;
    lst_name(p);
    h = _lcreat(p, 0);
    if (h != 0xFFFF)
        f_shut(h);
}
static WORD lst_sum(WORD c, const void FAR *v, WORD n)
{
    const BYTE FAR *p = v;
    for (; n; n--)
        c = (c << 1 | c >> 15) + *p++;
    return c;
}
/* Verzeichnis k der Suche: 1 WINDIR\SYSTEM, 2 WINDIR, 3 X:\DOS\FONTS,
   4 X:\PSFONTS (Ablage von ATM) */
static void lst_dir(BYTE k, char FAR *d)
{
    static const char __far n1[] = "\\SYSTEM", n3[] = ":\\DOS\\FONTS", n4[] = ":\\PSFONTS";
    WORD n;
    if (k < 3) {
        n = GetWindowsDirectory(d, 60);
        if (k == 1)
            fstrncpy(d + n, n1, 10);
        return;
    }
    d[0] = gui_drive();
    fstrncpy(d + 1, k == 3 ? (LPCSTR)n3 : (LPCSTR)n4, 14);
}
/* Pruefsumme ueber [fonts] in WIN.INI */
static WORD lst_ini(void)
{
    static const char __far sec[] = "fonts", nix[] = "";
    char FAR *k = (char FAR *)MKFP(ws, W_BUF), FAR *v = k + 4000;
    WORD o, c = 0;
    GetProfileString(sec, 0, nix, k, 4000);
    for (o = 0; o < 4000 && k[o]; o += fstrlen(k + o) + 1) {
        GetProfileString(sec, k + o, nix, v, 64);
        c = lst_sum(c, k + o, fstrlen(k + o) + 1);
        c = lst_sum(c, v, fstrlen(v) + 1);
    }
    return c;
}
static int lst_load(WORD ini)
{
    static char __far p[80];
    WORD h, i, fb1, rb, n = 0;
    int k, ok = 0;
    if (!fr_sel)
        return 0;
    lst_name(p);
    h = _lopen(p, 0);
    if (h == 0xFFFF)
        return 0;
    if (_lread(h, &lh, sizeof(lh)) == sizeof(lh) && !fstricmp(lh.magic, lst_mg) &&
        lh.fsz == sizeof(struct face) && lh.rsz == sizeof(struct frec) &&
        lh.fn <= NFACE && lh.rn <= NFREC && lh.ini == ini &&
        tab_grow(&fc_sel, &fc_cap, 0, lh.fn, sizeof(struct face)) &&
        tab_grow(&fr_sel, &fr_cap, 0, lh.rn, sizeof(struct frec))) {
        fb1 = lh.fn * sizeof(struct face);
        rb = lh.rn * sizeof(struct frec);
        ok = (!fb1 || _lread(h, FC(0), fb1) == fb1) && (!rb || _lread(h, FR(0), rb) == rb) &&
             lst_sum(lst_sum(0, FC(0), fb1), FR(0), rb) == lh.sum;
    }
    f_shut(h);
    lst_dir(2, p);
    if (!ok || fstricmp(p, lh.win))
        return 0;
    fr_n = lh.rn;
    lst_dir(3, p);                              /* \DOS\FONTS gleich     */
    ff_dir(p);
    for (i = 0; i < fr_n; i++) {
        char FAR *q = FR(i)->path;
        char c = 0;
        if (fstrlen(q) > ff_n) {
            c = q[ff_n];
            q[ff_n] = 0;
            if (c == '\\' && !fstricmp(q, p))
                n++;
            q[ff_n] = c;
        }
    }
    for (i = 0; (k = ff_next(i)) >= 0; i++)
        if (k) {
            if (!fr_same())
                return 0;
            n--;
        }
    if (n)
        return 0;
    fc_n = (BYTE)lh.fn;
    fc_lst = gl_on = 1;
    ck_dir = 1;
    ck_i = 0;
    return 1;
}
static void lst_save(WORD ini)
{
    static char __far p[32];
    WORD h, fb1 = fc_n * sizeof(struct face), rb = fr_n * sizeof(struct frec);
    if (!fr_sel || fr_n > NFREC || fc_n >= NFACE || gui_drive() < 'C')
        return;
    fmemset(&lh, 0, sizeof(lh));
    fstrncpy(lh.magic, lst_mg, 6);
    lh.fsz = sizeof(struct face);
    lh.fn = fc_n;
    lh.rsz = sizeof(struct frec);
    lh.rn = fr_n;
    lh.ini = ini;
    lh.sum = lst_sum(lst_sum(0, FC(0), fb1), FR(0), rb);
    lst_dir(2, lh.win);
    lst_name(p);
    h = _lcreat(p, 0);
    if (h == 0xFFFF)
        return;
    fc_lst = _lwrite(h, (LPCSTR)&lh, sizeof(lh)) != sizeof(lh) ||
             (fb1 && _lwrite(h, (LPCSTR)FC(0), fb1) != fb1) ||
             (rb && _lwrite(h, (LPCSTR)FR(0), rb) != rb);
    f_shut(h);
    if (fc_lst)                                 /* Platte voll           */
        lst_kill();
    else
        gl_on = 1;
}
static void fr_free(void)
{
    if (fr_sel)
        seg_del(fr_sel);
    fr_sel = fr_cap = 0;
    ck_dir = 0;
}

/* WIN.INI [TrueType] TTEnable=0 (Systemsteuerung "Schriftarten"): die
   TrueType-Gesichter bleiben in der Liste, sind aber unsichtbar wie nach
   RemoveFontResource; Raster- und Type-1-Schriften bleiben */
static const char __far tt_sec[] = "TrueType", __far tt_en[] = "TTEnable";
static void tt_off(void)
{
    WORD n;
    if (GetProfileInt(tt_sec, tt_en, 1))
        return;
    tt_aus = 1;
    for (n = 0; n < fc_n; n++)
        if (!FC(n)->raster && FC(n)->t1 != 1)
            FC(n)->fam[0] = 0;
    ck_dir = 0;                                 /* tt_idle: nicht suchen */
}
void tt_scan(void)
{
    static char d[80];
    WORD n, ini;
    if (fc_done)
        return;
    fc_done = 1;
    tab_grow(&fc_sel, &fc_cap, 0, FC_STEP, sizeof(struct face));
    ws = seg_new(W_END);
    if (!fc_sel || !ws)
        return;
    tab_grow(&fr_sel, &fr_cap, 0, FR_STEP, sizeof(struct frec));
    ini = lst_ini();
    if (lst_load(ini)) {
        glogn("Schriften aus FONTS.LST: ", fc_n);
        tt_off();
        return;
    }
    fr_n = 0;
    scan_ini();                                 /* wie Windows: [fonts] */
    lst_dir(1, d);
    scan_dir(d);
    n = GetWindowsDirectory(d, 60);
    fstrncpy(d + n, "\\ATM.INI", 10);       /* Adobe Type Manager    */
    scan_atm(d);
    for (n = 2; n <= 4; n++) {
        lst_dir((BYTE)n, d);
        scan_dir(d);
    }
    f_done();
    lst_save(ini);
    fr_free();
    tt_off();
    glogn("Schriften gefunden: ", fc_n);        /* GUI.LOG: was geladen ist */
    for (n = 0; n < fc_n; n++)
        glogs("  ", ((struct face FAR *)MKFP(fc_sel, 0))[n].path);
}

static int f_there(LPCSTR p)
{
    WORD h = _lopen(p, 0);
    if (h == 0xFFFF)
        return 0;
    f_shut(h);
    return 1;
}
/* Leerlauf (main.c): gemerkte Liste mit den Verzeichnissen vergleichen,
   je Aufruf vier Eintraege. Neue Schriften gelten sofort, verschwundene
   fallen weg; die Reihenfolge stimmt nach der naechsten Suche wieder. */
static void gl_idle(int ende);
void tt_idle(void)
{
    static char __far d[80];
    WORD i, n, chg = 0;
    int k;
    if (!ck_dir) {
        gl_idle(0);
        return;
    }
    lst_dir(ck_dir, d);
    ff_dir(d);
    for (n = 0; n < 4; n++) {
        k = ff_next(ck_i++);
        if (k < 0) {
            ck_i = 0;
            if (++ck_dir == 3)                  /* \DOS\FONTS: lst_load  */
                ck_dir = 4;
            break;
        }
        if (k && !fr_same()) {
            chg = 1;
            if (k == 1)
                add_res(ff_pat);
        }
    }
    if (ck_dir > 4) {
        for (i = 0; i < fr_n; i++)
            if (!FR(i)->seen) {
                chg = 1;
                for (n = 0; n < fc_n; n++)      /* Datei fehlt oder neu  */
                    if (!fstricmp(FC(n)->path, FR(i)->path) && !f_there(FC(n)->path))
                        fc_weg(n);
            }
        fr_free();
    }
    if (chg) {
        tfc_leer();
        if (fc_lst)
            lst_kill();
    }
}

/* AddFontResource/RemoveFontResource (gdi.c): Name ohne Pfad im
   SYSTEM-Verzeichnis, sonst wie angegeben */
void tt_full(LPCSTR f, char FAR *out)
{
    WORD i, n;
    for (i = 0; f[i]; i++)
        if (f[i] == '\\' || f[i] == ':') {
            fstrncpy(out, f, 80);
            return;
        }
    n = GetWindowsDirectory(out, 60);
    fstrncpy(out + n, "\\SYSTEM\\", 10);
    fstrncpy(out + n + 8, f, 80 - n - 8);
}
/* Fuer AddFontResource/RemoveFontResource, Name ohne Pfad: wie Windows
   zuerst ein schon geladenes Modul dieses Dateinamens - PM5.EXE laedt die
   Symbolschriften von PageMaker 5 (ALDFONTA-F.FON) mit vollem Pfad vor,
   PM5APP nennt nur noch den Namen und startet ohne sie nicht ("Unable to
   load icon DLL for this screen"). Sonst SYSTEM-Verzeichnis, dann der
   Suchweg fuer Module (aktuelles Verzeichnis, das des Programms, PATH) */
static void tt_wo(LPCSTR f, char FAR *out)
{
    static char __far s[84];
    WORD i, m, k;
    for (i = 0; f[i]; i++)
        if (f[i] == '\\' || f[i] == ':') {
            tt_full(f, out);
            return;
        }
    for (m = 0; m < NMOD; m++)
        if (wm[m].used && SELOF(wm[m].path)) {
            k = fstrlen(wm[m].path);
            if (k > i && k < 80 && wm[m].path[k - i - 1] == '\\' &&
                !fstricmp(wm[m].path + k - i, f)) {
                fstrncpy(out, wm[m].path, 80);
                return;
            }
        }
    tt_full(f, out);
    if (!path_find(out, 0, 0) && path_find(f, s, sizeof(s)))
        full_path(s, out, 84);
}
/* Gemerkte Suchen (tt_find) und verwirklichte Groessen vergessen; f: nur
   die des Gesichts f - sein Platz kann eine neue Datei bekommen */
static void fc_weg(WORD f)
{
    WORD l;
    FC(f)->fam[0] = 0;                          /* Platz bleibt (Pfad)   */
    fc_ref[f] = 0;
    for (l = 0; l < NRF; l++)
        if (rf[l].used && rf[l].face == f)
            rf_leer(l);
    if (fh_face == (BYTE)f)
        f_done();
}
static void tfc_leer(void)
{
    WORD i;
    tm_gen++;
    for (i = 0; i < NTFC; i++)
        tfc[i].n = 0;
}
/* Wie Windows 3.1 gezaehlt (R_PR2): zweimal angemeldet, muss eine Schrift
   auch zweimal abgemeldet werden. Gezaehlt wird am ersten Gesicht der Datei */
int tt_addres(LPCSTR f)
{
    static char p[84];
    WORD l;
    int r;
    BYTE n;
    tt_scan();
    if (!fc_sel)
        return -1;
    tt_wo(f, p);
    l = fstrlen(p);
    fon_cnt = 1;
    n = fc_n;
    fc_da = 0;
    for (r = 0; r < fc_n; r++)                  /* was schon da ist      */
        if (FC(r)->fam[0])
            fc_da++;
    if ((r = add_res(p)) < 0)
        return -1;
    for (l = 0; l < fc_n; l++)
        if (FC(l)->fam[0])
            fc_da--;
    for (l = 0; l < fc_n; l++)                  /* das zaehlende Gesicht */
        if (FC(l)->fam[0] && !fstricmp(FC(l)->path, FC(r)->path))
            break;
    if (!fc_da && fc_n == n) {                  /* war schon angemeldet  */
        if (fc_ref[l] < 255)
            fc_ref[l]++;
    } else
        tfc_leer();
    l = fstrlen(p);
    return l > 4 && !fstricmp(p + l - 4, ".FON") ? fon_cnt : 1;
}
int tt_remres(LPCSTR f)
{
    static char p[84], t[80];
    WORD l, i;
    int r = -1;
    tt_scan();
    tt_wo(f, p);
    l = fstrlen(p);
    if (l > 4 && !fstricmp(p + l - 4, ".FOT")) {
        if (fot_ttf(p, t, sizeof(t)))
            return -1;
        fstrncpy(p, t, sizeof(p));
    }
    for (i = 0; i < fc_n; i++)
        if (FC(i)->fam[0] && !fstricmp(FC(i)->path, p)) {
            r = i;
            if (fc_ref[i]) {                    /* noch einmal angemeldet */
                fc_ref[i]--;
                break;
            }
            fc_weg(i);
            tfc_leer();
        }
    return r;
}

/* CreateScalableFontResource: .FOT im Aufbau von Windows 3.1 anlegen -
   MZ-Kopf, NE-Kopf ohne Segmente (Bibliothek), Ressourcen FONTDIR (Typ 7,
   ein FONTDIRENTRY mit den Massen der Schrift in Schrifteinheiten, Geraet,
   Familie, voller Name, Stil) und Typ 0CCh (Name der TTF-Datei, 128 Byte),
   nicht residenter Name "FONTRES:Familie". Aufbau nachgemessen an den
   .FOT-Dateien von Windows 3.1; Text und Code eigen. */
#define FOT_TTF  1024u                  /* Stelle der Ressource 0CCh     */
#define FOT_DIR  1152u                  /* Stelle von FONTDIR            */
static void pw(BYTE FAR *b, WORD o, WORD v) { b[o] = (BYTE)v; b[o + 1] = (BYTE)(v >> 8); }
static void pd(BYTE FAR *b, WORD o, DWORD v) { pw(b, o, (WORD)v); pw(b, o + 2, (WORD)(v >> 16)); }

int tt_mkfot(LPCSTR fot, LPCSTR ttf, LPCSTR dir)
{
    static char p[84], fam[32], full[64], sty[32];
    BYTE FAR *b;
    DWORD hd, hh, os;
    WORD i, n, o, rt, w, upem, asc, desc, avg, mx, wt, h, ln, ne = 0x80;
    BYTE ital, sym, fixed, pf;
    tt_scan();
    if (!ws || !fc_sel || !fc_room())
        return -1;
    /* TTF lesen: ueber einen freien Gesichtsplatz (f_open) */
    if (dir && dir[0]) {
        n = fstrlen(dir);
        fstrncpy(p, dir, 70);
        if (n && p[n - 1] != '\\')
            p[n++] = '\\';
        fstrncpy(p + n, ttf, 80 - n);
    } else
        fstrncpy(p, ttf, sizeof(p));
    fstrncpy(FC(fc_n)->path, p, sizeof(FC(fc_n)->path));
    FC(fc_n)->fam[0] = 0;
    if (fh_face == fc_n)                        /* frueher gescheitert: */
        fh_face = 0xFE;                         /* neu oeffnen          */
    if (f_open(fc_n))
        return -1;
    hd = tbl("head", 0); hh = tbl("hhea", 0); os = tbl("OS/2", 0);
    if (!hd || !hh) {
        f_done();
        return -1;
    }
    upem = f_rd16(hd + 18);
    ital = (BYTE)((f_rd16(hd + 44) & 2) ? 1 : 0);
    mx = f_rd16(hh + 10);
    asc = f_rd16(hh + 4); desc = (WORD)-(short)f_rd16(hh + 6);
    avg = mx / 2; wt = (f_rd16(hd + 44) & 1) ? 700 : 400;
    if (os) {
        avg = f_rd16(os + 2);
        wt = f_rd16(os + 4);
        asc = f_rd16(os + 74);
        desc = f_rd16(os + 76);
    }
    {
        DWORD po = tbl("post", 0), c = tbl("cmap", 0);
        WORD k, nt;
        fixed = (BYTE)(po && (f_rd16(po + 14) || f_rd16(po + 12)));
        sym = 0;
        nt = c ? f_rd16(c + 2) : 0;
        for (k = 0; k < nt && k < 16; k++)
            if (f_rd16(c + 4 + k * 8) == 3 && f_rd16(c + 6 + k * 8) == 0)
                sym = 1;
    }
    name_id(1, fam, sizeof(fam));
    name_id(4, full, sizeof(full));
    name_id(2, sty, sizeof(sty));
    f_done();
    if (!fam[0])
        return -1;
    /* Familie wie die .FOT von Windows 3.1: Times/Roman/Symbol FF_ROMAN,
       andere Symbolschriften FF_DONTCARE, feste Breite FF_MODERN, sonst
       FF_SWISS; dfType 2003h bei FF_ROMAN, sonst 4003h */
    pf = fixed ? 0x30 : sym ? 0x00 : 0x20;
    for (i = 0; fam[i]; i++)
        if ((fam[i] == 'T' && fam[i + 1] == 'i') || (fam[i] == 'R' && fam[i + 1] == 'o')
            || (fam[i] == 'S' && fam[i + 1] == 'y'))
            pf = 0x10;
    pf |= (BYTE)(6 | (fixed ? 0 : 1));          /* TrueType, Vektor, Breite */
    b = (BYTE FAR *)MKFP(ws, W_ROW);
    fmemset(b, 0, 1536);
    /* MZ */
    b[0] = 'M'; b[1] = 'Z'; pw(b, 2, 1); pw(b, 4, 2); pw(b, 8, 4); pw(b, 10, 15);
    pw(b, 12, 0xFFFF); pw(b, 16, 0xB8); pw(b, 24, 0x40); pw(b, 0x3C, ne);
    /* Ressourcentabelle bei NE+40h */
    rt = ne + 0x40;
    pw(b, rt, 4);                               /* Verschiebung (16 Byte) */
    o = rt + 2;
    pw(b, o, 0x8007); pw(b, o + 2, 1); o += 8;  /* FONTDIR                */
    pw(b, o, FOT_DIR >> 4); pw(b, o + 4, 0x0C50); pw(b, o + 6, 44); o += 12;
    pw(b, o, 0x80CC); pw(b, o + 2, 1); o += 8;  /* Name der TTF           */
    pw(b, o, FOT_TTF >> 4); pw(b, o + 2, 8); pw(b, o + 4, 0x0C50); pw(b, o + 6, 0x8001);
    o += 12;
    o += 2;                                     /* Ende der Typen         */
    b[o] = 7; fmemcpy(b + o + 1, "FONTDIR", 7); o += 8;
    o++;                                        /* Ende der Namen         */
    /* residente Namen: Modulname = Dateiname ohne Endung */
    pw(b, ne + 0x26, o - ne);
    for (i = n = 0; fot[i]; i++)
        if (fot[i] == '\\' || fot[i] == ':')
            n = i + 1;
    for (i = 0; fot[n + i] && fot[n + i] != '.' && i < 8; i++)
        b[o + 1 + i] = (BYTE)(fot[n + i] >= 'a' && fot[n + i] <= 'z' ? fot[n + i] - 32 : fot[n + i]);
    b[o] = (BYTE)i;
    o += i + 1 + 2 + 1;                         /* Name, Ordinal 0, Ende  */
    pw(b, ne + 0x28, o - ne);                   /* Modulverweise (keine) */
    pw(b, ne + 0x2A, o - ne);                   /* importierte Namen      */
    o++;
    pw(b, ne + 0x04, o - ne);                   /* Eintragstabelle        */
    pw(b, ne + 0x06, 2);
    o += 2;
    /* nicht residente Namen: "FONTRES:Familie" */
    pd(b, ne + 0x2C, o);
    ln = fstrlen(fam);
    b[o] = (BYTE)(8 + ln);
    fmemcpy(b + o + 1, "FONTRES:", 8);
    fmemcpy(b + o + 9, fam, ln);
    pw(b, ne + 0x20, 8 + ln + 4);
    o += 9 + ln + 2 + 1;
    /* NE-Kopf */
    b[ne] = 'N'; b[ne + 1] = 'E'; b[ne + 2] = 5; b[ne + 3] = 0x10;
    pw(b, ne + 0x0C, 0x8000);                   /* Bibliothek             */
    pw(b, ne + 0x22, 0x40); pw(b, ne + 0x24, 0x40);
    pw(b, ne + 0x32, 4); pw(b, ne + 0x34, 2);
    b[ne + 0x36] = 2;                           /* Windows                */
    pw(b, ne + 0x3E, 0x0300);
    /* Ressource 0CCh: Name der TTF-Datei, wie angegeben */
    fstrncpy((char FAR *)b + FOT_TTF, ttf, 128);
    /* FONTDIR */
    o = FOT_DIR;
    pw(b, o, 1); pw(b, o + 2, 0);
    w = o + 4;                                  /* FONTDIRENTRY           */
    pw(b, w, 0x200); pd(b, w + 2, 0x95);
    fstrncpy((char FAR *)b + w + 6, "TrueType (AT-DOS)", 60);
    pw(b, w + 66, (pf & 0xF0) == 0x10 ? 0x2003 : 0x4003);
    pw(b, w + 68, upem); pw(b, w + 70, 72); pw(b, w + 72, 72);
    pw(b, w + 74, asc); pw(b, w + 76, asc + desc > upem ? asc + desc - upem : 0);
    b[w + 80] = ital;
    pw(b, w + 83, wt); b[w + 85] = (BYTE)(sym ? 2 : 0);
    pw(b, w + 88, asc + desc); b[w + 90] = pf;
    pw(b, w + 91, avg); pw(b, w + 93, mx);
    b[w + 95] = 30; b[w + 96] = 255; b[w + 97] = 1; b[w + 98] = 2;
    pd(b, w + 109, sym ? 0xF000000BUL : 0x0000000BUL);
    h = w + 113 + 1;                            /* Geraet: leer          */
    pd(b, w + 105, h - o);                      /* dfFace ab FONTDIR     */
    ln = fstrlen(fam); fmemcpy(b + h, fam, ln); h += ln + 1;
    ln = fstrlen(full); fmemcpy(b + h, full, ln); h += ln + 1;
    ln = fstrlen(sty); fmemcpy(b + h, sty, ln); h += ln + 1;
    ln = h - FOT_DIR;
    pw(b, rt + 2 + 8 + 2, (ln + 15) >> 4);      /* Laenge FONTDIR         */
    n = h > FOT_DIR + 160 ? h : FOT_DIR + 160;
    i = _lcreat(fot, 0);
    if (i == 0xFFFF)
        return -1;
    w = _lwrite(i, (LPCSTR)b, n);
    f_shut(i);
    return w == n ? 0 : -1;
}

/* Name der TTF-Datei zu einer .FOT (MAIN.CPL zeigt ihre Groesse) */
int tt_fotname(LPCSTR fot, char FAR *out, WORD n)
{
    static char p[84];
    int r;
    tt_scan();
    if (!ws)
        return -1;
    tt_full(fot, p);
    r = fot_ttf(p, out, n);
    return r;
}

int tt_nface(void) { tt_scan(); return fc_n; }
LPCSTR tt_facename(int i) { return i < fc_n ? FC(i)->fam : 0; }
BYTE tt_facestyle(int i) { return i < fc_n ? FC(i)->style | (FC(i)->pitch << 4) | (FC(i)->sym << 5) | (FC(i)->raster << 6) | ((FC(i)->t1 == 1) << 7) : 0; }

/* Ersatz wie Windows [FontSubstitutes]: fehlt die verlangte Familie,
   die aus WIN.INI [FontSubstitutes], sonst die freien Gegenstuecke mit
   gleichen Massen (fonts/README.txt, X:\DOS\FONTS; die Namen der
   Rasterschriften Helv/Tms Rmn/MS Sans Serif/Courier ueber ts_ras) -
   ohne die Core Fonts
   fiel sonst jeder Text auf die eingebaute Rasterschrift zurueck. Paare
   Name\0Ersatz\0, Ende \0 (FAR: DGROUP ist voll) */
static const char __far ts_tab[] =
    "Arial\0AT Sans\0Helvetica\0AT Sans\0"
    "Arial Narrow\0AT Sans\0Verdana\0AT Sans\0Tahoma\0AT Sans\0Trebuchet MS\0AT Sans\0"
    "Univers\0AT Sans\0Swiss\0AT Sans\0"
    "Times New Roman\0AT Serif\0Times\0AT Serif\0"
    "Georgia\0AT Serif\0Book Antiqua\0AT Serif\0"
    "Courier New\0AT Mono\0Andale Mono\0AT Mono\0Lucida Console\0AT Mono\0";
/* Rasterschriften von Windows (MS Sans Serif ...): nur wenn ihre .FON
   fehlt, die TrueType-Familie wie beim Schriftzuordner von Windows -
   vorher fiel Text in diesen Schriften auf die eingebaute 8x16-Schrift
   zurueck (Access-Formulare: Beschriftungen abgeschnitten) */
static const char __far ts_ras[] =
    "MS Sans Serif\0Arial\0Helv\0Arial\0Small Fonts\0Arial\0"
    "MS Serif\0Times New Roman\0Tms Rmn\0Times New Roman\0"
    "Courier\0Courier New\0";
/* ... und welche Masse gelten (ras_tab), in derselben Reihenfolge */
static const BYTE __far ts_rnr[] = { 1, 1, 4, 2, 2, 3 };
BYTE __far tt_lras;             /* tt_find: Rasterschrift ersetzt (1..4)  */
BYTE __far tt_rqras;            /* tt_realize: diese Masse verwenden      */
/* Masse der Rasterschriften von Windows 3.1 je Groesse, mit GetTextMetrics
   gemessen (auch die von GDI vergroesserten): Schrift, tmHeight, tmAscent,
   tmInternalLeading, tmAveCharWidth, tmMaxCharWidth; nachgebildet fett ist
   jedes Zeichen einen Punkt breiter. Dialoge rechnen ihre Einheiten daraus,
   mit den Massen von Arial gerieten sie zu schmal (Word "Tips und Tricks").
   Gewaehlt wird die groesste, die nicht zu hoch ist, sonst die kleinste */
static const struct { BYTE fam, h, asc, il, av, mx; } __far ras_tab[] = {
    { 1, 13, 11, 2,  5, 11 }, { 1, 16, 13, 3,  7, 14 }, { 1, 20, 16, 4,  8, 16 },
    { 1, 24, 19, 6,  9, 19 }, { 1, 26, 22, 4, 10, 22 }, { 1, 29, 23, 5, 12, 24 },
    { 1, 32, 26, 6, 14, 28 }, { 1, 37, 29, 5, 16, 32 },
    { 2, 10,  8, 2,  4,  8 }, { 2, 11,  9, 2,  5,  9 }, { 2, 13, 11, 2,  5, 11 },
    { 2, 16, 13, 3,  6, 14 }, { 2, 19, 15, 3,  8, 18 }, { 2, 20, 16, 4,  8, 16 },
    { 2, 21, 16, 3,  9, 17 }, { 2, 22, 18, 4, 10, 18 }, { 2, 26, 22, 4, 10, 22 },
    { 2, 27, 21, 3, 12, 23 }, { 2, 30, 24, 6, 12, 24 }, { 2, 32, 26, 6, 12, 28 },
    { 2, 33, 27, 6, 15, 27 }, { 2, 35, 27, 3, 16, 33 },
    { 3, 13, 11, 0,  8,  8 }, { 3, 16, 13, 0,  9,  9 }, { 3, 20, 16, 0, 12, 12 },
    { 3, 26, 22, 0, 16, 16 },
    { 4,  6,  5, 1,  3, 13 }, { 4,  8,  7, 1,  4,  7 }, { 4, 10,  8, 2,  4,  8 },
    { 4, 11,  9, 2,  5,  9 }, { 4, 12, 10, 2,  6, 26 }, { 4, 16, 14, 2,  8, 14 },
    { 4, 20, 16, 4,  8, 16 },
};
#define NRAS (sizeof(ras_tab) / sizeof(ras_tab[0]))
/* Zeile + 1 fuer Schrift fam und Hoehe lfh, 0 = groesser als alle; ras_row
   merkt die letzten Antworten, Word fragt hunderte Male dieselben zwei */
static BYTE ras_row1(BYTE fam, short lfh)
{
    BYTE i, b = 0;
    WORD w = lfh < 0 ? -lfh : lfh, v, best = 0;
    for (i = 0; i < NRAS; i++) {
        if (ras_tab[i].fam != fam)
            continue;
        v = ras_tab[i].h - (lfh < 0 ? ras_tab[i].il : 0);
        if (!b || (v <= w && v > best)) {
            b = i + 1;
            best = v;
        }
        if (i + 1 == NRAS || ras_tab[i + 1].fam != fam)
            if (w > v + 3)
                return 0;
    }
    return b;
}
static struct { short lfh; BYTE fam, row; } __far rr[4];   /* fam 0 = frei */
static BYTE ras_row(BYTE fam, short lfh)
{
    WORD k = lfh & 3;
    if (rr[k].fam != fam || rr[k].lfh != lfh) {
        rr[k].row = ras_row1(fam, lfh);
        rr[k].fam = fam; rr[k].lfh = lfh;
    }
    return rr[k].row;
}
static const char __far ts_sec[] = "FontSubstitutes", ts_ini[] = "WIN.INI";
static char __far ts_buf[34];
static const char __far *ts_skip(const char __far *t)
{
    while (*t++)
        ;
    return t;
}
static int tt_find1(LPCSTR fam, BYTE style);
/* Merkliste der letzten Suchen: GDI fragt bei jedem TextOut und jeder
   Textbreite; fuer Ersatzschriften (Arial -> AT Sans) las das jedes Mal
   WIN.INI [FontSubstitutes]. Windows liest den Abschnitt auch nur beim
   Start. Gilt, solange keine Schrift dazukommt (fc_n) */
static BYTE tfc_next;
static int tt_find2(LPCSTR fam, BYTE style);
int tt_find(LPCSTR fam, BYTE style)
{
    WORD k;
    int r;
    tt_scan();
    tt_lras = 0;
    if (!fam || fstrlen(fam) >= sizeof(tfc[0].fam))
        return tt_find2(fam, style);
    for (k = 0; k < NTFC; k++)
        if (tfc[k].n && tfc[k].n == (BYTE)(fc_n + 1) && tfc[k].style == style &&
            !fstricmp(tfc[k].fam, fam)) {
            tt_lras = tfc[k].ras;
            return tfc[k].r;
        }
    r = tt_find2(fam, style);
    k = tfc_next++ % NTFC;
    fstrncpy(tfc[k].fam, fam, sizeof(tfc[k].fam));
    tfc[k].style = style;
    tfc[k].ras = tt_lras;
    tfc[k].r = (short)r;
    tfc[k].n = (BYTE)(fc_n + 1);
    return r;
}
static int tt_find2(LPCSTR fam, BYTE style)
{
    const char __far *t;
    BYTE k = 0;
    int i = tt_find1(fam, style);
    if (i >= 0 || !fam || !fam[0])
        return i;
    if (GetPrivateProfileString(ts_sec, fam, ts_ini + 7, ts_buf, sizeof(ts_buf),
                                ts_ini) && fstricmp(ts_buf, fam)
        && (i = tt_find1(ts_buf, style)) >= 0)
        return i;
    for (t = ts_tab; *t; t = ts_skip(ts_skip(t)))
        if (!fstricmp(t, fam))
            return tt_find1(ts_skip(t), style);
    for (t = ts_ras; *t; t = ts_skip(ts_skip(t)), k++)
        if (!fstricmp(t, fam)) {
            const char __far *a = ts_skip(t), __far *u;
            tt_lras = ts_rnr[k];
            if ((i = tt_find1(a, style)) >= 0)
                return i;
            for (u = ts_tab; *u; u = ts_skip(ts_skip(u)))
                if (!fstricmp(u, a))
                    return tt_find1(ts_skip(u), style);
            return -1;
        }
    return -1;
}

/* Grundschriften von Windows 3.1, die EnumFonts auch dann meldet, wenn
   sie nur ueber den Ersatz da sind (PowerPoint 4 sucht Arial/Times New
   Roman unter den aufgezaehlten Familien; ohne sie nahm es "System" und
   meldete "Unzureichende Systemressourcen"). k-ter Name, "" = nicht
   noetig (echt vorhanden oder kein Ersatz), 0 = Ende */
static const char __far ta_tab[] = "Arial\0Times New Roman\0Courier New\0", ta_none[] = "";
LPCSTR tt_alias(int k, BYTE FAR *st)
{
    const char __far *t = ta_tab;
    int i;
    while (k-- > 0 && *t)
        t = ts_skip(t);
    if (!*t)
        return 0;
    if (tt_find1(t, 0) >= 0 || (i = tt_find(t, 0)) < 0)
        return ta_none;
    *st = tt_facestyle(i);
    return t;
}

/* Gesicht zu Familie und Wunschstil: genau passender Stil zuerst */
static int tt_find1(LPCSTR fam, BYTE style)
{
    int i, best = -1, bs = 99;
    BYTE c0;
    tt_scan();
    if (!fam)
        return -1;
    c0 = (BYTE)(fam[0] & 0xDF);         /* erst das erste Zeichen (6.9):  */
    for (i = 0; i < fc_n; i++) {        /* Word sucht je Kombinationsfeld */
        int d;                          /* in allen Schriften             */
        if ((BYTE)(FC(i)->fam[0] & 0xDF) != c0 || fstricmp(FC(i)->fam, fam))
            continue;
        d = (FC(i)->style ^ style) & 3;
        d = (d & 2) * 2 + (d & 1);              /* kursiv wiegt mehr     */
        if (d < bs) { bs = d; best = i; }
    }
    return best;
}

/* ---- Laden einer verwirklichten Schrift ------------------------------ */
/* Format 4 (Segmente endCode/startCode/idDelta/idRangeOffset), die
   Untertabelle liegt bei der Abfrage im Arbeitssegment ab W_BUF */
static WORD cmap_lookup(WORD ch)
{
    const BYTE FAR *t = MKFP(ws, W_BUF);
    WORD segx2 = be16(t + 6), i, e, s, dl, ro;
    WORD ends = 14, starts = ends + segx2 + 2;
    if ((DWORD)starts + 3 * segx2 > W_BUFN)
        return 0;
    for (i = 0; i < segx2; i += 2) {
        e = be16(t + ends + i);
        if (e < ch)
            continue;
        s = be16(t + starts + i);
        if (s > ch)
            return 0;
        dl = be16(t + starts + segx2 + i);
        ro = be16(t + starts + 2 * segx2 + i);
        if (!ro)
            return (WORD)(ch + dl);
        {
            DWORD o = (DWORD)starts + 2 * segx2 + i + ro + 2 * (ch - s);
            WORD g = o + 2 <= W_BUFN ? be16(t + (WORD)o) : 0;
            return g ? (WORD)(g + dl) : 0;
        }
    }
    return 0;
}

/* ANSI (Windows 1252) 80h..9Fh -> Unicode */
static const WORD __far a1252[32] = {
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178
};

static void pw16(BYTE FAR *b, short v) { b[0] = (BYTE)(v >> 8); b[1] = (BYTE)v; }
static short scl(struct rfont *r, short v)      /* Schrifteinheiten -> Punkte */
{
    long t = (long)v * r->ppem;
    return (short)((t >= 0 ? t + r->upem / 2 : t - r->upem / 2) / (long)r->upem);
}

/* Hoehen je Punktgroesse. Windows 3.1 nimmt sie aus der Tabelle VDMX der
   Schrift (gehintete Hoehen, Verhaeltnis 1:1 bzw. der letzte Eintrag), nur
   ohne sie gerundet - Arial mit 11 Punkten ist 14 hoch, gerundet 12. Graph
   5 waehlt danach die Teilung der Achse. Die eigenen Schriften haben dafuer
   die kleine Tabelle ATht (tools/mkfonts.py): erste Groesse, Anzahl, dann
   je Groesse die Abweichung vom gerundeten Wert (+ 8), oben im hohen, unten
   im niedrigen Halbbyte. Ergebnis immer wie in VDMX nach W_BUF: je 6 Byte
   Groesse, oben, unten (negativ); die offene Datei gehoert zu r -> Anzahl.
   nur > 0: allein diese Groesse wird gebraucht (ATht rechnet dann nur sie) */
static WORD hoehen(struct rfont *r, WORD nur)
{
    BYTE FAR *b = (BYTE FAR *)MKFP(ws, W_BUF);
    DWORD t = tbl("VDMX", 0), os;
    WORD n, i, k = 0, alt = r->ppem;
    if (t) {
        n = f_rd16(t + 4);                      /* Verhaeltnisse         */
        if (!n || n > 64)
            return 0;
        for (i = 0; i < n; i++) {               /* x, yStart, yEnd       */
            WORD x = f_rd16(t + 6 + i * 4) & 0xFF, y = f_rd16(t + 8 + i * 4);
            if (!x || (x >= y >> 8 && x <= (y & 0xFF)))
                break;
        }
        if (i == n)
            return 0;
        t += f_rd16(t + 6 + n * 4 + i * 2);
        k = f_rd16(t);
        if (!k || k > 256 || f_rd(t + 4, b, k * 6))
            return 0;
        return k;
    }
    t = tbl("ATht", 0); os = tbl("OS/2", 0);
    if (!t || !os)
        return 0;
    /* Am Stueck lesen: abwechselnd aus beiden Tabellen holte jede Groesse
       zweimal den Dateipuffer neu (286/25: 0,2 s je Schrift, Word startete
       4 s langsamer) */
    {
        const BYTE FAR *d = b + 256 * 6;        /* hinter dem Ergebnis   */
        short up, dn;
        n = f_rd16(t);
        k = n & 0xFF;
        n >>= 8;
        up = f_rd16(os + 74); dn = f_rd16(os + 76);
        if (!k || f_rd(t + 2, (void FAR *)d, k))
            return 0;
        i = 0;
        if (nur) {
            if (nur < n || nur - n >= k)
                return 0;
            i = nur - n;
            k = 1;
        }
        for (d += i, n += i, i = 0; i < k; i++, d++, b += 6) {
            r->ppem = n + i;
            pw16(b, r->ppem);
            pw16(b + 2, scl(r, up) + (*d >> 4) - 8);
            pw16(b + 4, -(scl(r, dn) + (*d & 15) - 8));
        }
    }
    r->ppem = alt;
    return k;
}

/* Untertabelle Format 4 der offenen Datei nach W_BUF: 0 = keine, 1 =
   Unicode (3/1), 2 = Symbol (3/0) */
static int cmap_get(DWORD cm)
{
    DWORD sub = 0;
    WORD nt = f_rd16(cm + 2), k, sl;
    int art = 0;
    for (k = 0; k < nt && k < 16; k++) {
        WORD pl = f_rd16(cm + 4 + k * 8), en = f_rd16(cm + 6 + k * 8);
        DWORD so = cm + ((DWORD)f_rd16(cm + 8 + k * 8) << 16 | f_rd16(cm + 10 + k * 8));
        if (f_rd16(so) != 4)
            continue;
        if (pl == 3 && en == 1) { sub = so; art = 1; }
        else if (pl == 3 && en == 0 && art != 1) { sub = so; art = 2; }
    }
    if (sub) {
        sl = f_rd16(sub + 2);
        if (sl > W_BUFN || f_rd(sub, MKFP(ws, W_BUF), sl))
            art = 0;
    }
    return art;
}
/* Rohe Masse des Gesichts aus der offenen Datei (add_ttf). Sie stehen in
   FONTS.LST: EnumFonts nennt jede Familie mit ihren Massen, und Word fragt
   beim Start zweimal alle - vorher wurde dafuer jede Schriftdatei geoeffnet
   und verwirklicht (486 DX-33, 66 Dateien: 4 s, 25.12.2026) */
static void face_mass(struct face FAR *f)
{
    DWORD h = tbl("head", 0), hh = tbl("hhea", 0), os = tbl("OS/2", 0),
          mt = tbl("hmtx", 0), cm = tbl("cmap", 0);
    WORD g, n;
    int art;
    if (!h || !hh || !os || !mt || !tbl("maxp", 0))
        return;                                 /* upem 0: rf_load liest */
    f->ya = f_rd16(os + 74);
    f->yd = f_rd16(os + 76);
    f->avg = f_rd16(os + 2);
    f->mx = f_rd16(hh + 10);
    n = f_rd16(hh + 34);
    if (f->pitch && n && (art = cmap_get(cm)) != 0 &&
        (g = cmap_lookup(art == 2 ? 0xF030 : '0')) != 0)
        f->nul = f_rd16(mt + (DWORD)(g < n ? g : n - 1) * 4);
    f->upem = f_rd16(h + 18);
}

static int rf_load(struct rfont *r, int with_cmap)
{
    DWORD h, hh, mx, os, cm, len;
    WORD k, c;
    int art;
    const struct face FAR *f = FC(r->face);
    if (!with_cmap && f->upem && f->t1 != 1) {  /* ohne die Datei        */
        r->upem = f->upem;
        r->m.asc = scl(r, f->ya);
        r->m.desc = scl(r, f->yd);
        r->m.avgw = scl(r, f->avg);
        r->m.maxw = scl(r, f->mx);
        if (r->m.desc < 0)
            r->m.desc = -r->m.desc;
        r->m.height = r->m.asc + r->m.desc;
        r->m.intlead = r->m.height - r->ppem;
        if (r->m.intlead < 0)
            r->m.intlead = 0;
        if (r->bold) {
            r->m.avgw++;
            r->m.maxw++;
        }
        return 0;
    }
    if (f_open(r->face))
        return -1;
    h = tbl("head", 0); hh = tbl("hhea", 0); mx = tbl("maxp", 0);
    cm = tbl("cmap", 0); os = tbl("OS/2", 0);
    r->o_loca = tbl("loca", 0); r->o_glyf = tbl("glyf", &len); r->o_hmtx = tbl("hmtx", 0);
    if (!h || !hh || !mx || !cm || !r->o_hmtx ||
        (FC(r->face)->t1 != 2 && (!r->o_loca || !r->o_glyf)))
        return -1;
    r->upem = f_rd16(h + 18);
    r->locl = f_rd16(h + 50);
    r->ngl = f_rd16(mx + 4);
    r->nhm = f_rd16(hh + 34);
    if (!r->upem)
        return -1;
    if (os) {
        r->m.asc = scl(r, f_rd16(os + 74));
        r->m.desc = scl(r, f_rd16(os + 76));
        r->m.avgw = scl(r, f_rd16(os + 2));
    } else {
        r->m.asc = scl(r, f_rd16(hh + 4));
        r->m.desc = -scl(r, f_rd16(hh + 6));
        r->m.avgw = r->ppem / 2;
    }
    r->m.maxw = scl(r, f_rd16(hh + 10));
    r->m.extlead = 0;                           /* Windows 3.1: immer 0, auch
                                                   mit lineGap (R_TXT)   */
    if (r->m.desc < 0)
        r->m.desc = -r->m.desc;
    if (with_cmap) {                            /* sonst nur gerundet    */
        const BYTE FAR *b = (const BYTE FAR *)MKFP(ws, W_BUF);
        for (k = hoehen(r, r->ppem); k; k--, b += 6)
            if (be16(b) == r->ppem) {
                r->m.asc = (short)be16(b + 2);
                r->m.desc = -(short)be16(b + 4);
                break;
            }
    }
    r->m.height = r->m.asc + r->m.desc;
    r->m.intlead = r->m.height - r->ppem;
    if (r->m.intlead < 0)
        r->m.intlead = 0;
    if (r->bold) {
        r->m.avgw++;
        r->m.maxw++;
    }
    if (!with_cmap)
        return 0;
    art = cmap_get(cm);
    for (c = 0; c < NCH; c++) {
        WORD ch = c + 32, u = ch;
        if (!art)
            RGID(r)[c] = 0;
        else if (art == 2)
            RGID(r)[c] = cmap_lookup(0xF000 + ch);
        else {
            if (ch >= 0x80 && ch < 0xA0)
                u = a1252[ch - 0x80];
            RGID(r)[c] = u ? cmap_lookup(u) : 0;
        }
    }
    /* feste Breite: mittlere Breite = Breite der Zelle ('0'). Unifont
       meldet in OS/2 die doppelte (CJK-)Breite 64 bei ASCII-Zellen von
       32 - Word setzt Text fester Breite nach tmAveCharWidth und lief
       doppelt so breit */
    if (FC(r->face)->pitch && RGID(r)['0' - 32]) {
        WORD g = RGID(r)['0' - 32];
        short cw = scl(r, f_rd16(r->o_hmtx + (DWORD)(g < r->nhm ? g : r->nhm - 1) * 4));
        if (r->bold)
            cw++;
        if (cw > 0 && cw < r->m.avgw)
            r->m.avgw = cw;
    }
    return 0;
}

/* freier Platz fuer eine verwirklichte Schrift (der aelteste) */
static int gl_keep(WORD i);
/* Zuletzt gewaehlte Schriften je Font-Griff (gdi.c font_tt_): Word waehlt je
   Textstueck dieselben wenigen, jedes Mal liefen Namenssuche und die Suche
   nach der Groesse. Ungueltig (tm_gen), sobald ein Platz neu vergeben wird,
   ein Font-Griff entsteht oder sich die Schriftliste aendert. a, b:
   Massstab der Hoehe (0, 0 = MM_TEXT), p: Seite eines Druckers oder 0 -
   Word misst jedes Textstueck am Drucker und zeichnet in Speicher-DCs,
   auf dem 486 DX-33 kostete das Suchen 10 ms je Taste (25.12.2026) */
#define NTMM 32
#define TMM_K(f, a, p) ((((f) >> 2) ^ ((p) >> 1) ^ (WORD)(a)) & (NTMM - 1))
WORD __far tm_gen;
static struct { WORD f, gen, p; short a, b, r; } __far tmm[NTMM];
BYTE __far tt_nurmass;          /* tt_realize: Masse genuegen, kein Platz */
int tt_memo(WORD f, short a, short b, WORD p)
{
    WORD k = TMM_K(f, a, p);
    if (tmm[k].f != f || tmm[k].gen != tm_gen || tmm[k].p != p ||
        tmm[k].a != a || tmm[k].b != b)
        return -1;
    rf[tmm[k].r].stamp = ++rf_clock;
    return tmm[k].r;
}
void tt_memo_set(WORD f, short a, short b, WORD p, int r)
{
    WORD k = TMM_K(f, a, p);
    if (r == NRF)                               /* tt_nurmass            */
        return;
    tmm[k].f = f; tmm[k].gen = tm_gen; tmm[k].r = r;
    tmm[k].a = a; tmm[k].b = b; tmm[k].p = p;
}
static void rf_leer(int i)              /* Platz i freigeben             */
{
    rf_hp[i] = rf_dty[i] = 0;
    if (rf[i].sel)
        seg_del(rf[i].sel);
    if (rf[i].xsel) {
        if (rf[i].kind)
            t1_free(rf[i].xsel);
        seg_del(rf[i].xsel);
    }
    fmemset((void FAR *)&rf[i], 0, sizeof(rf[i]));
}
static int rf_slot(void)
{
    int i, old = -1;
    tm_gen++;
    for (i = 0; i < NRF; i++) {
        if (!rf[i].used) {
            if (i < NRF_MIN || free_kb() >= NRF_KB(i))
                old = i;
            break;
        }
    }
    if (old < 0)
        for (old = i = 0; i < NRF; i++)
            if (rf[i].used && rf[i].stamp < rf[old].stamp)
                old = i;
    if (rf[old].used)                           /* neue Zeichen sichern */
        gl_keep(old);
    rf_leer(old);               /* auch Reste eines gescheiterten Ladens */
    return old;
}

/* Rasterschrift: Groesse wie Windows 3.1 (gemessen, R_TXT Metrik.*):
   lfHeight > 0 vergleicht die Zelle, < 0 das Zeichen ohne internen
   Abstand, 0 wie -16 (12 Punkt). Jede Groesse der Datei wird ganzzahlig
   vergroessert, Faktor = verlangt / Hoehe gerundet (x,5 ab), 1 bis 8;
   davon gilt die groesste, die nicht hoeher ist als verlangt, sonst die
   kleinste. Waagrecht hoechstens fuenffach. Gleich hohe Groessen
   (alle Schnitte der Familie) entscheidet das Gewicht: Abstand zum
   verlangten, 150 weniger, wenn nachgebildet wird (verlangt mindestens
   200 mehr als die Datei); bei Gleichstand die erste. Nachgebildet fett
   auf einer schon fetten Datei (>= 700) aendert wie bei Windows 3.1 nur
   die Masse (R_TXT Metrik.RTProp.10.900). */
static int rs_realize(int face, short lfh, BYTE bold)
{
    struct face FAR *f = FC(face);
    BYTE FAR *b = (BYTE FAR *)MKFP(ws, W_BUF);
    WORD n, k, len, best = 0xFFFF, bh = 0, sm = 0xFFFF, smh = 0xFFFF, h, blen = 0, smlen = 0;
    WORD want = lfh > 0 ? lfh : lfh < 0 ? -lfh : 16, hb, kf, bk = 1, smk = 1, fw;
    short bp = 0x7FFF, smp = 0x7FFF, pen;
    DWORD pos, bpos = 0, smpos = 0;
    struct rfont *r;
    int i;
    for (i = 0; i < NRF; i++)                   /* gleiche Anfrage: ohne Datei */
        if (rf[i].used && rf[i].face == face && rf[i].ital == rq_ital &&
            IS_RASTER(&rf[i]) && RS_LFH(&rf[i]) == (WORD)lfh && RS_WT(&rf[i]) == tt_rqwt) {
            rf[i].stamp = ++rf_clock;
            return i;
        }
    if (!(n = fon_open(f->path))) {
        fon_close();
        return -1;
    }
    for (k = 0; k < n; k++) {
        if (!(pos = fon_head(k, &len)) || fstricmp((LPCSTR)(b + 118), f->fam) ||
            (b[80] ? 2 : 0) != (f->style & 2))
            continue;
        fw = *(WORD FAR *)(b + 83);
        pen = (short)(tt_rqwt > fw ? tt_rqwt - fw : fw - tt_rqwt);
        if (tt_rqwt >= fw + 200)
            pen -= 150;
        hb = *(WORD FAR *)(b + 88);
        if (lfh <= 0)
            hb -= *(WORD FAR *)(b + 76);        /* ohne internen Abstand */
        if (!hb)
            hb = 1;
        kf = (2 * want + hb - 1) / (2 * hb);
        if (kf < 1) kf = 1;
        if (kf > 8) kf = 8;
        h = hb * kf;
        if (h <= want && (best == 0xFFFF || h > bh || (h == bh && pen < bp))) {
            best = k; bh = h; bpos = pos; blen = len; bk = kf; bp = pen;
        }
        if (h > want && (h < smh || (h == smh && pen < smp))) {
            sm = k; smh = h; smpos = pos; smlen = len; smk = kf; smp = pen;
        }
    }
    if (best == 0xFFFF) {
        best = sm; bpos = smpos; blen = smlen; bk = smk;
    }
    if (best == 0xFFFF || blen < 118) {
        fon_close();
        return -1;
    }
    for (i = 0; i < NRF; i++)                   /* schon da (gleiche Stelle) */
        if (rf[i].used && rf[i].face == face && rf[i].ital == rq_ital &&
            IS_RASTER(&rf[i]) && rf[i].ppem == (WORD)(bpos >> 4) &&
            RS_LFH(&rf[i]) == (WORD)lfh && RS_WT(&rf[i]) == tt_rqwt) {
            rf[i].stamp = ++rf_clock;
            fon_close();
            return i;
        }
    i = rf_slot();
    r = &rf[i];
    r->face = (BYTE)face; r->bold = bold; r->ital = rq_ital; r->ppem = (WORD)(bpos >> 4);
    r->sel = seg_new(0xC000u);
    r->selsz = 0xC000u;
    if (!r->sel || _llseek(fon_h, bpos, 0) != bpos ||
        _lread(fon_h, MKFP(r->sel, RS_HEAD), blen) < 118) {
        rf_leer(i);
        fon_close();
        return -1;
    }
    fon_close();
    b = (BYTE FAR *)MKFP(r->sel, RS_HEAD);
    fmemset(MKFP(r->sel, 0), 0, RS_HEAD);
    fw = *(WORD FAR *)(b + 83);                 /* fett nachbilden?      */
    bold = tt_rqwt >= fw + 200;
    RS_MB(r) = bold && fw >= 700;
    if (RS_MB(r))
        bold = 0;
    r->bold = bold;
    RS_WT(r) = tt_rqwt;
    RS_VER(r) = *(WORD FAR *)b;
    RS_FIRST(r) = b[95]; RS_LAST(r) = b[96]; RS_DEF(r) = b[97];
    RS_LEN(r) = blen;
    RS_LFH(r) = (WORD)lfh;
    RS_HK(r) = bk;
    RS_WK(r) = bk > 5 ? 5 : bk;
    RS_GBASE(r) = RS_HEAD + ((blen + 1) & ~1u);
    r->top = RS_GBASE(r);
    RS_BH(r) = *(WORD FAR *)(b + 88);
    r->m.height = RS_BH(r) * bk;
    r->m.asc = *(WORD FAR *)(b + 74) * bk;
    r->m.desc = r->m.height - r->m.asc;
    r->m.intlead = *(WORD FAR *)(b + 76) * bk;
    r->m.extlead = *(WORD FAR *)(b + 78) * bk;
    r->m.avgw = *(WORD FAR *)(b + 91) * RS_WK(r) + bold + RS_MB(r);
    r->m.maxw = *(WORD FAR *)(b + 93) * RS_WK(r) + bold + RS_MB(r);
    r->used = 1;
    r->stamp = ++rf_clock;
    return i;
}

/* Zeichen einer Rasterschrift: Spalten zu 8 Punkten -> Zeilen */
static const BYTE FAR *rs_glyph(struct rfont *r, struct ttg FAR *g, BYTE ch)
{
    BYTE FAR *f = (BYTE FAR *)MKFP(r->sel, RS_HEAD);
    WORD c = ch, w, h = r->m.height, bh = RS_BH(r), hk = RS_HK(r), wk = RS_WK(r);
    WORD pitch, cols, k, y, sz, x, w0;
    DWORD off;
    BYTE FAR *d;
    if (c < RS_FIRST(r) || c > RS_LAST(r))
        c = RS_FIRST(r) + RS_DEF(r);
    c -= RS_FIRST(r);
    if (RS_VER(r) == 0x300) {
        w = *(WORD FAR *)(f + 148 + c * 6);
        off = *(DWORD FAR *)(f + 150 + c * 6);
    } else {
        w = *(WORD FAR *)(f + 118 + c * 4);
        off = *(WORD FAR *)(f + 120 + c * 4);
    }
    cols = (w + 7) >> 3;
    w0 = w;
    w *= wk;                                    /* vergroessert          */
    g->ok = 1;
    g->adv = (BYTE)(w + r->bold > 255 ? 255 : w + r->bold);
    g->xo = 0;
    g->yo = -r->m.asc;
    if (!w || off + (DWORD)cols * bh > RS_LEN(r) || w + r->bold > 255 || h > 255) {
        g->w = g->h = 0;
        g->off = 0;
        return (const BYTE FAR *)MKFP(r->sel, 0);
    }
    {
        BYTE ad = g->adv;
        w += r->bold + (r->ital ? (h - 1) / 2 : 0); /* kursiv: breiter   */
        if (w > 255)
            w = 255;
        pitch = (w + 7) >> 3;
        sz = pitch * h;
        if ((DWORD)r->top + sz > 0xC000u) {     /* voll: Zeichen verwerfen */
            fmemset(MKFP(r->sel, 0), 0, RS_HEAD);
            r->top = RS_GBASE(r);
            g->adv = ad; g->ok = 1; g->xo = 0; g->yo = -r->m.asc;
        }
    }
    d = (BYTE FAR *)MKFP(r->sel, r->top);
    fmemset(d, 0, sz);
    if (hk == 1 && wk == 1)
        for (k = 0; k < cols; k++)
            for (y = 0; y < h; y++)
                d[y * pitch + k] = f[(WORD)off + k * h + y];
    else                                        /* Punkt fuer Punkt      */
        for (y = 0; y < h; y++)
            for (x = 0; x < w0 * wk; x++)
                if (f[(WORD)off + (x / wk >> 3) * bh + y / hk] & (0x80 >> (x / wk & 7)))
                    d[y * pitch + (x >> 3)] |= (BYTE)(0x80 >> (x & 7));
    if (r->bold)                                /* fett nachbilden        */
        for (y = 0; y < h; y++) {
            BYTE carry = 0;
            for (k = 0; k < pitch; k++) {
                BYTE v = d[y * pitch + k], nv = (BYTE)(v >> 1 | carry);
                carry = (BYTE)(v << 7);
                d[y * pitch + k] = v | nv;
            }
        }
    if (r->ital)                                /* kursiv: Zeilen nach   */
        for (y = 0; y < h; y++) {               /* rechts, oben am meisten */
            WORD sh = (h - 1 - y) / 2, bs = sh >> 3, bt = sh & 7;   /* wie Windows 3.1 */
            BYTE FAR *row = d + y * pitch;
            for (k = pitch; k-- > 0; ) {
                BYTE v = 0;
                if (k >= bs) {
                    v = (BYTE)(row[k - bs] >> bt);
                    if (bt && k > bs)
                        v |= (BYTE)(row[k - bs - 1] << (8 - bt));
                }
                row[k] = v;
            }
        }
    g->off = r->top;
    g->w = (BYTE)w; g->h = (BYTE)h;
    r->top += sz;
    return d;
}

/* Type 1: Groesse wie TrueType (Zelle ueber die FontBBox) */
static int t1_realize(int face, short lfh, BYTE bold)
{
    struct face FAR *f = FC(face);
    struct t1info FAR *fi = T1I;
    struct rfont *r;
    WORD ppem, a = f->ya - f->yd;
    int i;
    if (lfh == 0)
        lfh = -13;
    if (lfh < 0)
        ppem = -lfh;
    else
        ppem = (WORD)(a ? ((long)lfh * f->upem + a / 2) / a : lfh);
    if (ppem < 4) ppem = 4;
    if (ppem > 200) ppem = 200;
    for (i = 0; i < NRF; i++)
        if (rf[i].used && rf[i].face == face && rf[i].ppem == ppem && rf[i].bold == bold && rf[i].ital == rq_ital &&
            rf[i].kind == 1) {
            rf[i].stamp = ++rf_clock;
            return i;
        }
    i = rf_slot();
    r = &rf[i];
    r->face = (BYTE)face; r->ppem = ppem; r->bold = bold; r->ital = rq_ital; r->kind = 1;
    r->upem = f->upem;
    r->xsel = seg_new(T1_XSIZE);
    r->sel = seg_new(0xC000u);
    r->selsz = 0xC000u;
    if (!r->xsel || !r->sel ||
        t1_load(f->path, r->xsel, (WORD FAR *)RGID(r), fi, (BYTE FAR *)MKFP(ws, W_BUF))) {
        rf_leer(i);
        return -1;
    }
    t1_setglyphs(r->xsel, (const WORD FAR *)RGID(r));
    fmemset(MKFP(r->sel, 0), 0, GC_HEAD);
    r->top = GC_HEAD;
    r->m.asc = scl(r, f->ya);
    r->m.desc = -scl(r, f->yd);
    if (r->m.desc < 0)
        r->m.desc = -r->m.desc;
    r->m.height = r->m.asc + r->m.desc;
    r->m.intlead = r->m.height - ppem;
    if (r->m.intlead < 0)
        r->m.intlead = 0;
    r->m.extlead = 0;
    r->m.maxw = scl(r, fi->bbox[2] - fi->bbox[0]) + bold;
    nedge = 0;                                  /* Breite des x         */
    r->m.avgw = (short)((t1_glyph(r->xsel, RGID(r)['x' - 32], ppem, r->upem) + 32) >> 6) + bold;
    nedge = 0;
    if (r->m.avgw <= bold)
        r->m.avgw = ppem / 2;
    r->used = 1;
    r->stamp = ++rf_clock;
    return i;
}

/* Tabelle ATwd der eigenen Schriften (tools/mkfonts.py): Vorschub der
   gehinteten Zeichen je Groesse als Abweichung vom gerundeten linearen
   Wert, nur wo es eine gibt. Ohne sie musste die Oberflaeche fuer die
   Breiten jedes Zeichen hinten und rastern - WRITE fragt beim ersten
   Tastendruck alle 224 ab, auf dem 286 rund 10 s (23.12.2026).
   Aufbau (Motorola-Folge): Version 1, Anzahl, je Eintrag ppem (0 = jede
   Groesse), Lage, Laenge; die Daten zaehlen ab Glyphe 0: Bits 7-2 so
   viele ohne Abweichung, Bits 1-0: 0 = -1, 1 = +1, 2 = naechstes Byte
   (mit Vorzeichen), 3 = keine, weiter hinter den uebersprungenen */
static void tt_widths(struct rfont *r)
{
    static BYTE __far rec[256], __far dif[1024];
    DWORD t = tbl("ATwd", 0);
    BYTE FAR *w;
    WORD n, i, k, len, o, g = 0;
    if (!t || !r->xsel || f_rd16(t) != 1 || r->ngl > sizeof(dif))
        return;
    n = f_rd16(t + 2);
    for (i = 0; i < n; i++) {
        k = f_rd16(t + 4 + i * 6);
        if (!k || k == r->ppem)
            break;
    }
    if (i == n)
        return;
    o = f_rd16(t + 6 + i * 6); len = f_rd16(t + 8 + i * 6);
    if (len > sizeof(rec) || (len && f_rd(t + o, rec, len)))
        return;
    fmemset(dif, 128, sizeof(dif));
    for (i = 0; i < len; i++) {
        BYTE b = rec[i];
        g += b >> 2;
        if ((b & 3) == 3)
            continue;
        if (g >= r->ngl)
            return;
        dif[g++] = (BYTE)((b & 3) == 0 ? 127 : (b & 3) == 1 ? 129 : rec[++i] + 128);
    }
    w = ti_hdmx(r->xsel);
    for (k = 0; k < 224; k++)
        w[k] = RGID(r)[k] < r->ngl ? dif[RGID(r)[k]] : 128;
    RWD(r) = 1;
}

/* TrueType-Hinting einrichten (ttint.c): fpgm, prep, cvt, maxp, hdmx.
   Scheitert etwas, bleibt die Schrift ungehintet (xsel = 0). */
static void tt_hint(struct rfont *r)
{
    DWORD fp, pp, cv, mx, hd, lf = 0, lp = 0, lc = 0, hl;
    WORD k, np, a[4];
    DWORD need;
    RWD(r) = 0;
    if (f_open(r->face))
        return;
    fp = tbl("fpgm", &lf); pp = tbl("prep", &lp); cv = tbl("cvt ", &lc);
    mx = tbl("maxp", 0);
    if (!mx || lf > 0x4000 || lp > 0x4000 || lc > 0x4000)
        return;
    np = f_rd16(mx + 6) > f_rd16(mx + 10) ? f_rd16(mx + 6) : f_rd16(mx + 10);
    for (k = 0; k < 4; k++)                     /* Zwielicht, Speicher, FDEF, IDEF */
        a[k] = f_rd16(mx + 16 + 2 * k);
    if (!fp) lf = 0;
    if (!pp) lp = 0;
    if (!cv) lc = 0;
    /* gleich in der richtigen Groesse: vorher je Schrift 64 KB geholt,
       geloescht und danach gekuerzt */
    need = ti_size((WORD)lf, (WORD)lp, (WORD)(lc / 2), np, a[0], a[1], a[2], a[3],
                   f_rd16(mx + 24)) + 0x100;
    if (need > 0xFFF0UL)
        return;
    r->xsel = seg_new((WORD)((need + 15) & ~15UL));
    if (!r->xsel)
        return;
    if (ti_layout(r->xsel, (WORD)lf, (WORD)lp, (WORD)(lc / 2), np,
                  a[0], a[1], a[2], a[3], f_rd16(mx + 24)) ||
        (lf && f_rd(fp, ti_fpgm(r->xsel), (WORD)lf)) ||
        (lp && f_rd(pp, ti_prep(r->xsel), (WORD)lp)) ||
        (lc && f_rd(cv, ti_cvtraw(r->xsel), (WORD)lc)) ||
        ti_init(r->xsel, r->ppem, r->upem)) {
        seg_del(r->xsel);
        r->xsel = 0;
        return;
    }
    if ((hd = tbl("hdmx", &hl)) != 0 && f_rd16(hd) == 0) {  /* Breiten   */
        WORD nr = f_rd16(hd + 2), i;
        DWORD rs = (DWORD)f_rd16(hd + 4) << 16 | f_rd16(hd + 6), rec = hd + 8;
        BYTE FAR *w = ti_hdmx(r->xsel);
        for (i = 0; i < nr && rs; i++, rec += rs) {
            static BYTE pb[2];
            if (f_rd(rec, (void FAR *)pb, 2) || pb[0] != r->ppem)
                continue;
            for (k = 0; k < 224; k++)
                if (RGID(r)[k] && !f_rd(rec + 2 + RGID(r)[k], (void FAR *)pb, 1))
                    w[k] = pb[0];
            break;
        }
    } else
        tt_widths(r);
}

/* ---- Gemerkte Zeichen X:\DOS\SYSTEM\GLYPHS.DAT -------------------------
   Hinten und Rastern der TrueType-Zeichen kostete auf dem 286/25 beim
   Start von Word nach jedem Start der Oberflaeche rund 5 s. Datei: Kopf
   und Verzeichnis (4 KB), dann je verwirklichter Schrift ein Fach zu 16 KB
   (Glyphennummern, Glyphensegment). Sie gilt fuer genau diese Schriftliste
   (Pruefsumme von FONTS.LST) und diesen Rasterer (ATDOS_TTSUM aus
   build.sh: Pruefsumme seiner Quellen, nicht mehr der Bau); jedes Fach hat eine eigene
   Pruefsumme, ein halb geschriebenes faellt damit weg. Geschrieben wird
   im Leerlauf, 5 s nach dem letzten neuen Zeichen, und am Ende (gl_idle). Das Hinten
   wird erst eingerichtet, wenn ein Zeichen fehlt (rf_hp) */
#define GL_N    32
#define GL_DIR  4096
#define GL_SLOT 16384u
struct glh { char magic[6]; WORD sum, esz, n, uhr; char bau[40]; };
struct gle {
    WORD top, sum, stamp;       /* top 0 = Fach frei                     */
    BYTE wd;
    struct rfont r;
};
static WORD __far gl_dir;       /* Segment: glh, gle[GL_N]; 1 = aus      */
static WORD __far gl_neu;       /* letztes neues Zeichen (GetTickCount)  */
static const char __far gl_nm[] = ":\\DOS\\SYSTEM\\GLYPHS.DAT", gl_mg[] = "ATGL1",
    gl_bau[] = ATDOS_TTSUM;
#define GLH      ((struct glh FAR *)MKFP(gl_dir, 0))
#define GLE(i)   ((struct gle FAR *)MKFP(gl_dir, sizeof(struct glh) + (i) * sizeof(struct gle)))
static WORD gl_file(WORD neu)
{
    static char __far p[32];
    p[0] = gui_drive();
    fstrncpy(p + 1, gl_nm, 30);
    return neu ? _lcreat(p, 0) : _lopen(p, 2);
}
/* Verzeichnis holen bzw. leer anlegen -> 1 = benutzbar */
static int gl_use(void)
{
    WORD h;
    if (!gl_on || gl_dir == 1 || gui_drive() < 'C')
        return 0;
    if (!gl_dir) {
        gl_dir = seg_new(sizeof(struct glh) + GL_N * sizeof(struct gle));
        if (!gl_dir)
            return 0;
        h = gl_file(0);
        if (h != 0xFFFF) {
            _lread(h, GLH, sizeof(struct glh) + GL_N * sizeof(struct gle));
            f_shut(h);
        }
        GLH->magic[5] = GLH->bau[39] = 0;
        if (fstricmp(GLH->magic, gl_mg) || GLH->sum != lh.sum || GLH->n > GL_N ||
            GLH->esz != sizeof(struct gle) || fstricmp(GLH->bau, gl_bau)) {
            fmemset(GLH, 0, sizeof(struct glh) + GL_N * sizeof(struct gle));
            fstrncpy(GLH->magic, gl_mg, 6);
            fstrncpy(GLH->bau, gl_bau, 40);
            GLH->sum = lh.sum;
            GLH->esz = sizeof(struct gle);
        }
    }
    return 1;
}
static struct gle FAR *gl_find(const struct rfont *r, WORD FAR *k)
{
    WORD i;
    struct gle FAR *e;
    for (i = 0; i < GLH->n; i++) {
        e = GLE(i);
        if (e->top && e->r.face == r->face && e->r.ppem == r->ppem &&
            e->r.bold == r->bold && e->r.ital == r->ital && e->r.mas == r->mas) {
            *k = i;
            return e;
        }
    }
    return 0;
}
/* Schrift r (Gesicht, Groesse, Stil gesetzt) aus der Datei -> 1 */
static int gl_load(struct rfont *r)
{
    struct gle FAR *e;
    WORD k, h, sz, s;
    if (!gl_use() || (e = gl_find(r, &k)) == 0)
        return 0;
    sz = (e->top + 0x1FFFu) & 0xF000u;          /* wie gc_room           */
    s = seg_new(sz);
    if (!s)
        return 0;
    h = gl_file(0);
    if (h == 0xFFFF || _llseek(h, GL_DIR + (DWORD)k * GL_SLOT, 0) == 0xFFFFFFFFUL ||
        _lread(h, RGID(r), NCH * 2) != NCH * 2 || _lread(h, MKFP(s, 0), e->top) != e->top ||
        lst_sum(lst_sum(0, RGID(r), NCH * 2), MKFP(s, 0), e->top) != e->sum) {
        if (h != 0xFFFF)
            f_shut(h);
        seg_del(s);
        e->top = 0;
        return 0;
    }
    f_shut(h);
    fmemcpy(r, &e->r, sizeof(*r));
    r->sel = s;
    r->selsz = sz;
    r->xsel = 0;
    r->used = 1;
    RWD(r) = e->wd;
    rf_hp[r - rf] = 1;
    rf_dty[r - rf] = 0;
    e->stamp = ++GLH->uhr;
    return 1;
}
/* Schrift r sichern -> 0 = Platte voll */
static int gl_save(struct rfont *r)
{
    struct gle FAR *e;
    WORD k, i, h, n, neu;
    DWORD pos;
    e = gl_find(r, &k);
    if (!e) {                                   /* freies, neues, aeltestes */
        for (k = 0; k < GLH->n && GLE(k)->top; k++)
            ;
        if (k == GL_N)
            for (k = 0, i = 1; i < GL_N; i++)
                if (GLE(i)->stamp < GLE(k)->stamp)
                    k = i;
        e = GLE(k);
    }
    neu = k >= GLH->n;
    e->top = r->top;
    e->wd = RWD(r);
    e->sum = lst_sum(lst_sum(0, RGID(r), NCH * 2), MKFP(r->sel, 0), r->top);
    fmemcpy(&e->r, r, sizeof(*r));
    e->stamp = ++GLH->uhr;
    if (neu)
        GLH->n = k + 1;
    h = GLH->n == 1 && neu ? 0xFFFF : gl_file(0);
    if (h == 0xFFFF) {                          /* neue Datei            */
        h = gl_file(1);
        if (h == 0xFFFF)
            return 0;
        if (_lwrite(h, (LPCSTR)MKFP(ws, 0), GL_DIR) != GL_DIR)
            goto voll;
    }
    pos = GL_DIR + (DWORD)k * GL_SLOT;
    if (_llseek(h, pos, 0) != pos || _lwrite(h, (LPCSTR)RGID(r), NCH * 2) != NCH * 2 ||
        _lwrite(h, (LPCSTR)MKFP(r->sel, 0), r->top) != r->top)
        goto voll;
    if (neu)                                    /* Fach ganz belegen     */
        for (i = GL_SLOT - NCH * 2 - r->top; i; i -= n) {
            n = i < r->selsz ? i : r->selsz;
            if (_lwrite(h, (LPCSTR)MKFP(r->sel, 0), n) != n)
                goto voll;
        }
    n = sizeof(struct glh) + GL_N * sizeof(struct gle);
    if (_llseek(h, 0, 0) != 0 || _lwrite(h, (LPCSTR)GLH, n) != n)
        goto voll;
    f_shut(h);
    return 1;
voll:
    f_shut(h);
    return 0;
}
/* Platz i sichern, wenn neue Zeichen dazukamen -> 1 = geschrieben */
static int gl_keep(WORD i)
{
    struct rfont *r = &rf[i];
    BYTE neu = rf_dty[i];
    rf_dty[i] = 0;
    /* nur gehintete Umrissschriften der Liste */
    if (!neu || !r->used || r->kind || IS_RASTER(r) || !r->xsel || r->face >= lh.fn ||
        r->top > GL_SLOT - NCH * 2 || !gl_use())
        return 0;
    if (!gl_save(r)) {                          /* leeren, nicht mehr    */
        i = gl_file(1);
        if (i != 0xFFFF)
            f_shut(i);
        seg_del(gl_dir);
        gl_dir = 1;
    }
    return 1;
}
static void gl_idle(int ende)
{
    WORD i;
    if (!ende && (WORD)GetTickCount() - gl_neu < 5000)
        return;
    for (i = 0; i < NRF; i++)                   /* je Runde eine         */
        if (gl_keep(i) && !ende)
            return;
}
/* Ende der Oberflaeche: was noch nicht gesichert ist */
void tt_end(void) { gl_idle(1); }
/* neues Zeichen in Platz i gemerkt */
static void gl_mark(WORD i)
{
    rf_dty[i] = 1;
    gl_neu = (WORD)GetTickCount();
}

/* Zellenhoehe -> em. Mit Hoehentabelle wie Windows 3.1: von unten die erste
   Groesse, die genau passt, sonst die letzte, bevor es zu hoch wird; ohne
   (oder darunter) ueber das Verhaeltnis winAscent + winDescent. Gemerkt je
   Gesicht und Hoehe, die Programme fragen staendig dieselben */
static struct { WORD face, lfh, ppem; } __far zh[32];   /* face + 1      */
static int rf_mass(int face, WORD ppem)
{
    fmemset((void FAR *)&zt, 0, sizeof(zt));
    zt.face = (BYTE)face; zt.ppem = ppem;
    return rf_load(&zt, 0);
}
static WORD zelle_em(int face, WORD lfh)
{
    WORD z = (face * 7 + lfh) & 31, n, i, p = 0;
    long a;
    if (zh[z].face == face + 1 && zh[z].lfh == lfh)
        return zh[z].ppem;
    {
        const BYTE FAR *b = (const BYTE FAR *)MKFP(ws, W_BUF);
        if (rf_mass(face, 1000))
            return 0;
        a = zt.m.asc + zt.m.desc;
        if (f_open(face))
            return 0;
        for (n = hoehen(&zt, 0), i = 0; i < n; i++, b += 6) {
            WORD h = be16(b + 2) - be16(b + 4);
            if (h > lfh)
                break;
            p = be16(b);
            if (h == lfh)
                break;
        }
        if (i == n)                             /* hoeher als die Tabelle */
            p = 0;
    }
    if (!p)
        p = (WORD)(a ? ((long)lfh * 1000 + a / 2) / a : lfh);
    zh[z].face = face + 1; zh[z].lfh = lfh; zh[z].ppem = p;
    return p;
}

/* Masse, wie EnumFonts sie nennt: nur gerundet, ohne Hoehentabelle (R_PRN
   "Schrift.Drucker") -> tmHeight, tmAscent, tmDescent, tmInternalLeading */
void tt_enummet(int face, WORD ppem, short FAR *tm)
{
    if (face < 0 || face >= fc_n || FC(face)->raster || FC(face)->t1 == 1 || rf_mass(face, ppem))
        return;
    tm[0] = zt.m.height; tm[1] = zt.m.asc; tm[2] = zt.m.desc; tm[3] = zt.m.intlead;
}

/* Pixelgroesse aus lfHeight: > 0 Zellenhoehe, < 0 Zeichenhoehe (em) */
int tt_realize(int face, short lfh, BYTE bold)
{
    int i, old = 0;
    WORD ppem;
    BYTE mas = 0;
    struct rfont *r;
    rq_ital = (BYTE)(bold >> 1 & 1);            /* Bit 1: kursiv nachbilden */
    bold &= 1;
    if (face < 0 || face >= fc_n)
        return -1;
    if (FC(face)->raster)
        return rs_realize(face, lfh, bold);
    if (FC(face)->t1 == 1)
        return t1_realize(face, lfh, bold);
    if (lfh == 0)
        lfh = -13;                              /* wie 10 Punkt          */
    if (tt_rqras && (mas = ras_row(tt_rqras, lfh)) != 0) {
        /* Rasterschrift ersetzt: Groesse und Masse wie Windows, fett aus dem
           normalen Schnitt nachgebildet */
        ppem = ras_tab[mas - 1].h - ras_tab[mas - 1].il;
        if (tt_rqras == 3)                      /* Courier: nach Breite  */
            ppem = ras_tab[mas - 1].av * 5 / 3;
        if (FC(face)->style & 1) {
            static int __far nf, __far nr;      /* gemerkt (6.9): Word    */
            static WORD __far nn;               /* fragt je Leiste        */
            if (nf != face + 1 || nn != tm_gen) {       /* dutzendfach    */
                nf = face + 1; nn = tm_gen;
                nr = tt_find1(FC(face)->fam, FC(face)->style & 2);
            }
            face = nr;
            bold = 1;
        }
    } else if (lfh < 0)
        ppem = -lfh;
    else {
        ppem = zelle_em(face, lfh);
        if (!ppem)
            return -1;
    }
    if (ppem < 4) ppem = 4;
    if (ppem > 200) ppem = 200;
    for (i = 0; i < NRF; i++)
        if (rf[i].used && rf[i].face == face && rf[i].ppem == ppem && rf[i].bold == bold && rf[i].ital == rq_ital && rf[i].mas == mas &&
            !IS_RASTER(&rf[i]) && rf[i].kind != 1) {
            rf[i].stamp = ++rf_clock;
            return i;
        }
    if (tt_nurmass && !mas && FC(face)->upem) {
        /* EnumFonts: ein Platz je Familie verdraengte die benutzten
           Schriften samt ihren gerasterten Zeichen */
        fmemset((void FAR *)&zt, 0, sizeof(zt));
        zt.face = (BYTE)face; zt.ppem = ppem; zt.bold = bold;
        if (!rf_load(&zt, 0)) {
            short cw = scl(&zt, FC(face)->nul);
            if (FC(face)->pitch && FC(face)->nul) {     /* wie rf_load   */
                if (bold)
                    cw++;
                if (cw > 0 && cw < zt.m.avgw)
                    zt.m.avgw = cw;
            }
            return NRF;
        }
    }
    old = rf_slot();
    r = &rf[old];
    r->face = (BYTE)face; r->ppem = ppem; r->bold = bold; r->ital = rq_ital; r->mas = mas;
    if (!FC(face)->t1 && gl_load(r)) {
        r->stamp = ++rf_clock;
        return old;
    }
    if (rf_load(r, 1))
        return -1;
    if (mas--) {
        r->m.height = ras_tab[mas].h; r->m.asc = ras_tab[mas].asc;
        r->m.desc = r->m.height - r->m.asc;
        r->m.intlead = ras_tab[mas].il;
        r->m.avgw = ras_tab[mas].av + bold; r->m.maxw = ras_tab[mas].mx + bold;
    }
    r->sel = seg_new(GC_INIT);                  /* waechst mit gc_room   */
    r->selsz = GC_INIT;
    if (!r->sel)
        return -1;
    /* Hinten erst beim ersten Zeichen: Word richtet beim Start 20 Schriften
       mit 100 Punkten nur fuer die Masse ein, je Schrift liefen fpgm und
       prep */
    rf_hp[old] = !FC(face)->t1;
    if (FC(face)->t1 == 2) {                    /* CFF-Umrisse laden     */
        DWORD co;
        r->kind = 2;
        r->xsel = seg_new(T1_XSIZE);
        if (f_open(face) || !(co = tbl("CFF ", 0)) || !r->xsel ||
            cff_load(FC(face)->path, co, r->xsel, (const WORD FAR *)RGID(r),
                     (BYTE FAR *)MKFP(ws, W_BUF))) {
            seg_del(r->sel);
            if (r->xsel) { t1_free(r->xsel); seg_del(r->xsel); }
            r->sel = r->xsel = 0;
            return -1;
        }
    }
    fmemset(MKFP(r->sel, 0), 0, GC_HEAD);
    r->top = GC_HEAD;
    r->used = 1;
    r->stamp = ++rf_clock;
    return old;
}

/* Masse einer Rasterschrift (ras_tab)? */
BYTE tt_ismas(int i) { return rf[i].mas; }
/* Umrisse fuer Win32 (w32gdi.dll): Datei, Pixelgroesse, nachgebildet fett/kursiv;
   0 = keine TrueType-Umrisse */
int tt_quelle(int i, WORD FAR *o)
{
    struct rfont *r = &rf[i];
    if (IS_RASTER(r) || FC(r->face)->t1)
        return 0;
    o[0] = r->ppem;
    o[1] = r->bold | r->ital << 1;
    tt_full(FC(r->face)->path, (char FAR *)(o + 2));
    return 1;
}
const struct ttm FAR *tt_metrics(int i) { return (const struct ttm FAR *)&rf[i].m; }

/* Rasterschrift: Ueberhang nachgebildeter Schnitte wie Windows 3.1 -
   fett 1, kursiv (Hoehe - 1) / 2 (R_TXT Metrik.*); sonst 0 */
short tt_overhang(int i)
{
    struct rfont *r = &rf[i];
    if (!IS_RASTER(r))
        return 0;
    return r->bold + (r->ital ? (r->m.height - 1) / 2 : 0);
}
/* Rasterschrift: Bit 0 fett, Bit 1 kursiv nachgebildet */
BYTE tt_synth(int i)
{
    struct rfont *r = &rf[i];
    return IS_RASTER(r) ? (BYTE)(r->bold | (r->ital << 1)) : 0;
}
/* TEXTMETRIC-Felder einer Rasterschrift aus dem Kopf der Datei (Gewicht,
   Zeichenbereich, Ersatz- und Trennzeichen, Abstand/Familie roh,
   Zeichensatz, Ueberhang, Seitenverhaeltnis mit Vergroesserung) und den
   Namen; 0 = keine Rasterschrift */
int tt_rsinfo(int i, BYTE FAR *tm, LPCSTR FAR *face)
{
    struct rfont *r = &rf[i];
    const BYTE FAR *b;
    if (!IS_RASTER(r))
        return 0;
    b = (const BYTE FAR *)MKFP(r->sel, RS_HEAD);
    *(short FAR *)(tm + 14) = *(const short FAR *)(b + 83) + (r->bold || RS_MB(r) ? 300 : 0);
    tm[19] = b[95]; tm[20] = b[96];
    tm[21] = (BYTE)(b[95] + b[97]); tm[22] = (BYTE)(b[95] + b[98]);
    tm[23] = b[90]; tm[24] = b[85];
    *(short FAR *)(tm + 25) = tt_overhang(i) + RS_MB(r);
    *(short FAR *)(tm + 27) = *(const short FAR *)(b + 70) * RS_HK(r);
    *(short FAR *)(tm + 29) = *(const short FAR *)(b + 72) * RS_WK(r);
    if (tm[17]) tm[17] = 0xFF;                  /* wie Windows: FFh       */
    if (tm[18]) tm[18] = 0xFF;
    *face = FC(r->face)->fam;
    return 1;
}

/* ---- Umriss lesen ---------------------------------------------------- */
static DWORD glyph_at(struct rfont *r, WORD g, WORD FAR *len)
{
    static BYTE b[8];
    DWORD a, e;
    if (g >= r->ngl)
        return 0;
    if (r->locl) {
        if (f_rd(r->o_loca + (DWORD)g * 4, (void FAR *)b, 8))
            return 0;
        a = be32(b); e = be32(b + 4);
    } else {
        if (f_rd(r->o_loca + (DWORD)g * 2, (void FAR *)b, 4))
            return 0;
        a = (DWORD)be16(b) * 2; e = (DWORD)be16(b + 2) * 2;
    }
    *len = e > a ? (WORD)(e - a > W_BUFN ? W_BUFN : e - a) : 0;
    return r->o_glyf + a;
}

/* Schrifteinheiten -> 26.6 (gerundet) */
static long sc26(struct rfont *r, long v)
{
    long t = v * r->ppem * 64;
    if (!r->kind && r->xsel)                    /* gehintet: wie FreeType */
        return ti_scale(r->xsel, v);
    return (t >= 0 ? t + r->upem / 2 : t - r->upem / 2) / (long)r->upem;
}
static WORD hm_adv(struct rfont *r, WORD g)
{
    return f_rd16(r->o_hmtx + (DWORD)(g < r->nhm ? g : r->nhm - 1) * 4);
}
static short hm_lsb(struct rfont *r, WORD g)
{
    return (short)(g < r->nhm ? f_rd16(r->o_hmtx + (DWORD)g * 4 + 2) :
                   f_rd16(r->o_hmtx + (DWORD)r->nhm * 4 + (DWORD)(g - r->nhm) * 2));
}

/* Glyphe nach Punkten (Konturenden in W_EP), am eigenen Ursprung (26.6,
   y nach unten). Wie FreeType: Phantompunkte des zuletzt geladenen
   Teils in ph[] (Ursprung, Vorschub); Komponenten werden erst nach dem
   Laden um ihren Versatz verschoben (je Ebene gerundet), USE_MY_METRICS
   uebernimmt deren Phantompunkte, verschoben wird die fertige Glyphe
   erst in tt_glyph um ph[0] */
static long ph[2];
static BYTE ph_ok;
static int add_simple(struct rfont *r, WORD g, WORD FAR *nc, WORD depth)
{
    WORD len, nct, i, n, ninst, p;
    BYTE FAR *b = MKFP(ws, W_BUF), fl = 0;
    WORD FAR *ep = MKFP(ws, W_EP);
    DWORD at = glyph_at(r, g, &len);
    short v;
    WORD base = npt;
    BYTE hint = (BYTE)(!r->kind && r->xsel);
    ph_ok = 0;
    if (!at || len < 10 || depth > 8)
        return 0;
    if (f_rd(at, b, len))
        return -1;
    nct = be16(b);
    if (nct & 0x8000u) {                        /* zusammengesetzt       */
        WORD o = 10, f, cg, cnt = 0, nc0 = *nc, k;
        long own0, own1;
        BYTE own_ok = 1;
        own0 = sc26(r, (long)(short)be16(b + 2) - hm_lsb(r, g));
        own1 = sc26(r, (long)(short)be16(b + 2) - hm_lsb(r, g) + hm_adv(r, g));
        do {
            short a1, a2, m[4];
            WORD cb = npt;
            long ox, oy;
            f = be16(b + o); cg = be16(b + o + 2); o += 4;
            if (f & 1) { a1 = (short)be16(b + o); a2 = (short)be16(b + o + 2); o += 4; }
            else if (f & 2) { a1 = (signed char)b[o]; a2 = (signed char)b[o + 1]; o += 2; }
            else { a1 = b[o]; a2 = b[o + 1]; o += 2; }   /* Punktnummern */
            m[0] = m[3] = 0x4000;               /* 2.14: xx, yx, xy, yy  */
            m[1] = m[2] = 0;
            if (f & 8) {                        /* WE_HAVE_A_SCALE       */
                m[0] = m[3] = (short)be16(b + o); o += 2;
            } else if (f & 0x40) {              /* X_AND_Y_SCALE         */
                m[0] = (short)be16(b + o); m[3] = (short)be16(b + o + 2); o += 4;
            } else if (f & 0x80) {              /* TWO_BY_TWO            */
                for (k = 0; k < 4; k++)
                    m[k] = (short)be16(b + o + 2 * k);
                o += 8;
            }
            if (add_simple(r, cg, nc, depth + 1) < 0)
                return -1;
            if (f & 0xC8)                       /* y zeigt hier nach unten */
                for (k = cb; k < npt; k++) {
                    long x = PX(k), y = PY(k);
                    PX(k) = (short)((x * m[0] - y * m[2] + 0x2000) >> 14);
                    PY(k) = (short)((y * m[3] - x * m[1] + 0x2000) >> 14);
                }
            if (f & 0x200) {                    /* USE_MY_METRICS        */
                own0 = ph[0]; own1 = ph[1]; own_ok = ph_ok;
            }
            /* Versatz: Werte (skaliert, mit ROUND_XY_TO_GRID gerundet)
               oder Punkt a1 der bisherigen auf Punkt a2 der neuen */
            if (f & 2) {
                ox = sc26(r, a1);
                oy = -sc26(r, a2);
                if ((f & 4) && hint) { ox = (ox + 32) & ~63L; oy = (oy + 32) & ~63L; }
            } else if (base + (WORD)a1 < cb && cb + (WORD)a2 < npt) {
                ox = (long)PX(base + a1) - PX(cb + a2);
                oy = (long)PY(base + a1) - PY(cb + a2);
            } else
                ox = oy = 0;
            for (k = cb; k < npt; k++) {
                PX(k) += (short)ox;
                PY(k) += (short)oy;
            }
            /* der Puffer gehoert jetzt der Komponente: neu lesen */
            if (f_rd(at, b, len))
                return -1;
        } while ((f & 0x20) && ++cnt < 64 && o + 4 <= len);
        ph[0] = own0; ph[1] = own1; ph_ok = own_ok;
        /* Befehle der zusammengesetzten Glyphe (WE_HAVE_INSTRUCTIONS) */
        if ((f & 0x100) && hint && npt > base && o + 2 <= len &&
            o + 2 + be16(b + o) <= len) {
            WORD FAR *re = (WORD FAR *)MKFP(ws, W_ROW);
            WORD np = npt - base;
            for (k = 0; k < *nc - nc0; k++)
                re[k] = ep[nc0 + k] - base;
            for (k = 0; k < np; k++)            /* y nach oben           */
                PY(base + k) = -PY(base + k);
            ti_comp(r->xsel, &PX(base), &PY(base), &PFL(base), np, re, *nc - nc0,
                    b + o + 2, be16(b + o), (long FAR *)ph);
            for (k = 0; k < np; k++)
                PY(base + k) = -PY(base + k);
            ph_ok = 1;
        }
        return 0;
    }
    if (*nc + nct > 255)
        return 0;
    for (i = 0; i < nct; i++)
        ep[*nc + i] = base + be16(b + 10 + i * 2);
    n = nct ? be16(b + 10 + (nct - 1) * 2) + 1 : 0;
    if (base + n > NPT)
        return 0;
    p = 10 + nct * 2;
    ninst = be16(b + p);
    p += 2 + ninst;
    for (i = 0; i < n; ) {                      /* Merker                */
        BYTE rep = 0;
        fl = b[p++];
        if (fl & 8)
            rep = b[p++];
        PFL(base + i++) = fl;
        while (rep-- && i < n)
            PFL(base + i++) = fl;
    }
    v = 0;
    for (i = 0; i < n; i++) {                   /* x                     */
        fl = PFL(base + i);
        if (fl & 2) { v += (fl & 16) ? b[p] : -(short)b[p]; p++; }
        else if (!(fl & 16)) { v += (short)be16(b + p); p += 2; }
        PX(base + i) = v;
    }
    v = 0;
    for (i = 0; i < n; i++) {                   /* y                     */
        fl = PFL(base + i);
        if (fl & 4) { v += (fl & 32) ? b[p] : -(short)b[p]; p++; }
        else if (!(fl & 32)) { v += (short)be16(b + p); p += 2; }
        PY(base + i) = v;
    }
    if (hint && n) {                            /* TrueType-Hinting      */
        WORD FAR *re = (WORD FAR *)MKFP(ws, W_ROW);     /* Konturenden ab 0 */
        for (i = 0; i < nct; i++)
            re[i] = be16(b + 10 + i * 2);
        ti_glyph(r->xsel, &PX(base), &PY(base), &PFL(base), n, re, nct,
                 b + 12 + nct * 2, ninst, hm_lsb(r, g), hm_adv(r, g),
                 (short)be16(b + 2), (long FAR *)ph);
        for (i = 0; i < n; i++)                 /* y nach unten          */
            PY(base + i) = -PY(base + i);
    } else {
        for (i = 0; i < n; i++) {               /* 26.6, y nach unten    */
            PX(base + i) = (short)sc26(r, PX(base + i));
            PY(base + i) = -(short)sc26(r, PY(base + i));
        }
        ph[0] = sc26(r, (long)(short)be16(b + 2) - hm_lsb(r, g));
        ph[1] = sc26(r, (long)(short)be16(b + 2) - hm_lsb(r, g) + hm_adv(r, g));
    }
    ph_ok = 1;
    npt = base + n;
    *nc += nct;
    return 0;
}

static void edge(short x0, short y0, short x1, short y1)
{
    short FAR *e;
    if ((y0 == y1 && x0 == x1) || nedge >= NEDGE)
        return;                         /* waagerechte bleiben: Spalten */
    e = ED(nedge++);
    e[0] = x0; e[1] = y0; e[2] = x1; e[3] = y1;
}
void tt_edge(short x0, short y0, short x1, short y1) { edge(x0, y0, x1, y1); }
/* a * x + b * c + d * y (2.12) -> ganz, zur Null hin abgeschnitten; die
   Gewichte sind hoechstens 4096, also reichen 16x16-Bit-Produkte */
long ml16(short a, short b);
#pragma aux ml16 = "imul dx" parm [ax] [dx] value [dx ax] modify exact [ax dx];
static short qpt(short a, short x, short b, short c, short d, short y)
{
    long v = ml16(a, x) + ml16(b, c) + ml16(d, y);
    /* >> 12 aus den Haelften: der 286 schiebt 32 Bit nur bitweise */
    if (v < 0) {
        v = -v;
        return -(short)((HIWORD(v) << 4) | (LOWORD(v) >> 12));
    }
    return (short)((HIWORD(v) << 4) | (LOWORD(v) >> 12));
}
/* Gewichte der Teilpunkte i/n einer Kurve, je Teilung einmal gerechnet */
static short qw[12 * 3];
static BYTE qw_n;
static void quad(short x0, short y0, short cx, short cy, short x1, short y1)
{
    short n, i, dx = x1 - x0, dy = y1 - y0, px = x0, py = y0, *q;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    n = (dx + dy) / 128 + 2;                    /* etwa alle 2 Punkte    */
    if (n > 12) n = 12;
    if (n != qw_n) {
        qw_n = (BYTE)n;
        for (q = qw, i = 1; i <= n; i++) {
            short t = i * 64 / n, u = 64 - t;
            *q++ = u * u; *q++ = 2 * u * t; *q++ = t * t;
        }
    }
    for (q = qw, i = 1; i < n; i++, q += 3) {
        short x = qpt(q[0], x0, q[1], cx, q[2], x1);
        short y = qpt(q[0], y0, q[1], cy, q[2], y1);
        edge(px, py, x, y);
        px = x; py = y;
    }
    edge(px, py, x1, y1);                       /* i = n: genau das Ende */
}

/* Konturen -> Kanten (Punkte ohne Kurvenmerker: Mittelpunkte einfuegen) */
static void outline(WORD nc)
{
    WORD FAR *ep = MKFP(ws, W_EP);
    WORD c, s = 0;
    nedge = 0;
    for (c = 0; c < nc; c++) {
        WORD e = ep[c], i, n = e - s + 1, k, st;
        short sx, sy, lx, ly;
        if (e < s || e >= npt) { s = e + 1; continue; }
        /* Anfang auf einem Punkt der Kurve */
        for (st = 0; st < n && !(PFL(s + st) & 1); st++)
            ;
        if (st == n) {                          /* nur Kontrollpunkte    */
            sx = (PX(s) + PX(s + 1)) / 2; sy = (PY(s) + PY(s + 1)) / 2;
            st = 0;
        } else {
            sx = PX(s + st); sy = PY(s + st);
        }
        lx = sx; ly = sy;
        for (k = 1; k <= n; k++) {
            i = s + (st + k) % n;
            if (PFL(i) & 1) {
                edge(lx, ly, PX(i), PY(i));
                lx = PX(i); ly = PY(i);
            } else {
                WORD j = s + (st + k + 1) % n;
                short nx, ny;
                if (PFL(j) & 1) { nx = PX(j); ny = PY(j); k++; }
                else { nx = (PX(i) + PX(j)) / 2; ny = (PY(i) + PY(j)) / 2; }
                if (k > n) { nx = sx; ny = sy; }
                quad(lx, ly, PX(i), PY(i), nx, ny);
                lx = nx; ly = ny;
            }
        }
        if (lx != sx || ly != sy)
            edge(lx, ly, sx, sy);
        s = e + 1;
    }
}

/* a * b / c mit 32-Bit-Zwischenwert; |a| < |c|, das Ergebnis passt also
   in 16 Bit */
short md16(short a, short b, short c);
#pragma aux md16 = "imul dx" "idiv bx" parm [ax] [dx] [bx] value [ax] modify exact [ax dx];
/* Schnittpunkte der Kanten mit den Zeilenmitten (v = 0) bzw. Spalten-
   mitten (v = 1). Jede Kante traegt sich einmal in die Listen der Zeilen
   ein, die sie kreuzt - vorher suchte jede Zeile alle Kanten ab (286:
   28 % der Zeit beim Rastern). Listen in W_BUF (die Rohdaten sind dann
   verbraucht): WORD kopf[256], dahinter {Lage, Richtung, naechster}.
   Voll (sehr grosse Zeichen): hits sucht wie frueher selbst. */
#define KR_N    ((W_BUFN - 512) / 6)
static short xs[64];
static signed char ds[64];
static BYTE kr_ok;
static void cross(BYTE v, short o, WORD n)
{
    WORD FAR *kopf = MKFP(ws, W_BUF);
    short FAR *k = MKFP(ws, W_BUF + 512);
    short FAR *e = ED(nedge);
    WORD i, m = 0;
    fmemset(kopf, 0, 512);
    kr_ok = 0;
    for (i = nedge; i; i--) {           /* von hinten: Liste in Reihenfolge */
        short pa, pb, qa, qb, r, r1, c, d = 1;
        e -= 4;
        if (v) { pa = e[0]; pb = e[2]; }
        else { pa = e[1]; pb = e[3]; }
        r = (pa + 31) >> 6;                     /* erste Mitte >= pa     */
        r1 = (pb + 31) >> 6;                    /* erste Mitte >= pb     */
        if (r == r1)                            /* trifft keine Mitte    */
            continue;
        if (r > r1) { c = r; r = r1; r1 = c; d = -1; }
        r -= o; r1 -= o;
        if (v) { qa = e[1]; qb = e[3]; }
        else { qa = e[0]; qb = e[2]; }
        if (r < 0) r = 0;
        if (r1 > (short)n) r1 = (short)n;
        for (c = (o + r) * 64 + 32; r < r1; r++, c += 64) {
            if (m >= KR_N)
                return;
            k[0] = (short)(qa + md16(c - pa, qb - qa, pb - pa));
            k[1] = d;
            k[2] = (short)kopf[r];
            kopf[r] = ++m;
            k += 3;
        }
    }
    kr_ok = 1;
}
/* Schnittpunkte der Zeile/Spalte r (Mitte c) sortiert nach xs/ds -> Zahl */
static WORD hits(BYTE v, WORD r, short c)
{
    short FAR *e = ED(0);
    WORD n = 0, i, k, m = kr_ok ? ((WORD FAR *)MKFP(ws, W_BUF))[r] : 0;
    for (i = 0; n < 64; i++, e += 4) {
        short x;
        signed char d;
        if (kr_ok) {
            short FAR *q;
            if (!m)
                break;
            q = (short FAR *)MKFP(ws, W_BUF + 512 - 6) + m * 3;
            x = q[0];
            d = (signed char)q[1];
            m = (WORD)q[2];
        } else {
            short pa, pb;
            if (i >= nedge)
                break;
            pa = e[1 - v]; pb = e[3 - v];
            if ((pa > c) == (pb > c))
                continue;
            d = pa > c ? -1 : 1;
            x = (short)(e[v] + md16(c - pa, e[2 + v] - e[v], pb - pa));
        }
        for (k = n; k > 0 && xs[k - 1] > x; k--) {      /* sortieren     */
            xs[k] = xs[k - 1]; ds[k] = ds[k - 1];
        }
        xs[k] = x;
        ds[k] = d;
        n++;
    }
    return n;
}
/* Zeilen fuellen -> Bitmap in W_ROW (pitch Bytes je Zeile) */
static void fill(short x0, short y0, WORD w, WORD h, WORD pitch)
{
    BYTE FAR *bm = MKFP(ws, W_ROW), FAR *zl = bm;
    WORD r, k, n;
    fmemset(bm, 0, pitch * h);
    cross(0, y0, h);
    for (r = 0; r < h; r++, zl += pitch) {
        short wind = 0;
        n = hits(0, r, (y0 + (short)r) * 64 + 32);
        for (k = 0; k + 1 < n; k++) {
            short a, b, pa, pb, p;
            wind += ds[k];
            if (!wind)
                continue;
            a = xs[k] - x0 * 64; b = xs[k + 1] - x0 * 64;
            pa = (a + 31) >> 6; pb = (b + 31) >> 6;     /* Mitten in [a,b) */
            if (pa >= pb && b > a)                      /* Ausfallschutz   */
                pa = (a + b) / 128, pb = pa + 1;
            if (pa < 0) pa = 0;
            if (pb > (short)w) pb = (short)w;
            if (pa < pb) {                      /* Stueck in ganzen Bytes */
                BYTE FAR *q = zl + ((WORD)pa >> 3);
                BYTE m0 = 0xFF >> (pa & 7), m1 = 0xFF << (7 - ((pb - 1) & 7));
                p = ((WORD)(pb - 1) >> 3) - ((WORD)pa >> 3);
                if (!p)
                    *q |= m0 & m1;
                else {
                    *q++ |= m0;
                    while (--p)
                        *q++ = 0xFF;
                    *q |= m1;
                }
            }
        }
    }
    /* Spalten: duenne waagerechte Striche (Querstrich des e) nicht
       ausfallen lassen - nur Stuecke ohne Zeilenmitte setzen */
    cross(1, x0, w);
    for (r = 0; r < w; r++) {
        short wind = 0;
        n = hits(1, r, (x0 + (short)r) * 64 + 32);
        for (k = 0; k + 1 < n; k++) {
            short a, b, q;
            wind += ds[k];
            if (!wind)
                continue;
            a = xs[k] - y0 * 64; b = xs[k + 1] - y0 * 64;
            if (b <= a || ((a + 31) >> 6) < ((b + 31) >> 6))
                continue;                               /* trifft eine Mitte */
            q = (a + b) >> 7;
            if (q >= 0 && q < (short)h)
                bm[q * pitch + (r >> 3)] |= 0x80 >> (r & 7);
        }
    }
}

/* Platz fuer sz Byte im Glyphensegment; es waechst in 4-KB-Schritten bis
   48 KB (vorher je Schrift fest 48 KB - bei acht Plaetzen zu viel fuer
   4 MB). 0 = voll */
static int gc_room(struct rfont *r, WORD sz)
{
    DWORD need = (DWORD)r->top + sz, n;
    if (need <= r->selsz)
        return 1;
    if (need > 0xC000u)
        return 0;
    n = (need + 0x1FFFu) & ~0xFFFUL;
    if (n > 0xC000u)
        n = 0xC000u;
    if (NK_FAILED(fapi_call(NK_SEGCTL, SEG_REALLOC, r->sel, (WORD)n)))
        return 0;
    r->selsz = (WORD)n;
    return 1;
}

/* ---- Glyphe holen (aus dem Speicher oder neu gerastert) -------------- */
#define TT_LINADV 48
#define TT_ADVOK (-32000)               /* yo ohne ok: nur adv gilt     */
/* tt_adv: nur der Vorschub ist gefragt. Ab TT_NURADV Punkten je em wird
   dann gehintet, aber kein Bild gebaut: Word misst beim Start alle Zeichen
   der Druckerschrift (10 Punkt bei 300 dpi = 42), die Bilder brauchte nie
   jemand, und die Schrift passte damit nicht in ihr Fach in GLYPHS.DAT -
   486 DX-33: 1,5 s bei jedem Start der Oberflaeche. Darunter lohnt es
   nicht, dort wird das Zeichen meist gleich gezeichnet */
#define TT_NURADV 32
static BYTE __far g_nuradv;
/* Vorschub ohne die 'fette' Spalte aus der Datei, 0 = nur ueber das
   Zeichen selbst zu haben (B31). hdmx nennt ihn fertig; ab der Groesse in
   LTSH ist der gehintete Vorschub der gerundete lineare. Zusammengesetzte
   Zeichen nehmen ihn von dem Teil mit USE_MY_METRICS, dessen Schwelle gilt
   auch - die eigene in LTSH stimmt dort nicht (nachgerechnet gegen hdmx,
   neun Schriften von Microsoft). Word misst beim Oeffnen einer Datei ganze
   Zeichensaetze der Druckerschrift, bisher wurde dafuer jedes gehintet */
static BYTE lt_adv(struct rfont *r, WORD c)
{
    static BYTE b[4];
    BYTE FAR *w = ti_hdmx(r->xsel) + c;
    WORD g, k, len, f;
    DWORD t, at;
    long v;
    if (RWD(r))
        return 0;
    if (*w || r->ppem >= TT_LINADV)
        return *w;
    g = RGID(r)[c];
    if (!g || f_open(r->face) || (t = tbl("LTSH", 0)) == 0)
        return 0;
    if ((at = glyph_at(r, g, &len)) != 0 && len > 14 && (f_rd16(at) & 0x8000u)) {
        at += 10;
        for (k = 0; ; k++) {
            if (k == 8 || f_rd(at, (void FAR *)b, 4))
                return 0;
            f = be16(b);
            if (f & 0x200)
                break;
            if (!(f & 0x20))
                return 0;
            at += 4 + (f & 1 ? 4 : 2) + (f & 8 ? 2 : f & 0x40 ? 4 : f & 0x80 ? 8 : 0);
        }
        g = be16(b + 2);
    }
    if (g >= f_rd16(t + 2) || f_rd(t + 4 + g, (void FAR *)b, 1) || !b[0] || b[0] > r->ppem)
        return 0;
    v = (sc26(r, hm_adv(r, g)) + 32) >> 6;
    if (v > 0 && v < 256)
        *w = (BYTE)v;
    return *w;
}
/* Zeichen c (ab 0 = 32) einer TrueType-Schrift: Punkte in PX/PY (26.6, y
   nach unten, Ursprung 0), Konturen, Vorschub -> 0 */
static int punkte(struct rfont *r, WORD c, WORD FAR *nc, WORD FAR *advo)
{
    WORD i, gid, adv;
    *nc = 0;
    if (f_open(r->face))
        return -1;
    gid = RGID(r)[c];
    /* Vorschub aus hmtx */
    adv = f_rd16(r->o_hmtx + (DWORD)(gid < r->nhm ? gid : r->nhm - 1) * 4);
    adv = (WORD)scl(r, (short)adv) + r->bold;
    npt = 0;
    if (gid && add_simple(r, gid, nc, 0) < 0)
        *nc = 0;
    if (gid && ph_ok) {                         /* Ursprung auf pp1      */
        for (i = 0; i < npt; i++)
            PX(i) -= (short)ph[0];
    }
    if (r->xsel) {                              /* gehintet: hdmx/pp2    */
        BYTE hw = lt_adv(r, c);
        if (hw)
            adv = hw + r->bold;
        else if (gid && ph_ok)
            adv = (WORD)((ph[1] - ph[0] + 32) >> 6) + r->bold;
    }
    *advo = adv;
    return 0;
}
static void schraeg(void)                       /* kursiv nachbilden     */
{
    WORD i;
    for (i = 0; i < npt; i++)
        PX(i) += (short)(((long)-PY(i) * 54) >> 8);
}
static void dicker(WORD h, WORD pitch)          /* fett nachbilden       */
{
    BYTE FAR *bm = MKFP(ws, W_ROW);
    WORD rr, k;
    for (rr = 0; rr < h; rr++) {
        BYTE carry = 0;
        for (k = 0; k < pitch; k++) {
            BYTE v = bm[rr * pitch + k], nv = (BYTE)(v >> 1 | carry);
            carry = (BYTE)(v << 7);
            bm[rr * pitch + k] = v | nv;
        }
    }
}
/* Rahmen der Punkte in ganzen Bildpunkten (l, o, r, u) -> 0 = leer. Wie
   Windows zaehlt ein Bildpunkt, wenn seine Mitte darin liegt */
static int rahmen(short *q)
{
    short a = 32767, b = 32767, c = -32768, d = -32768;
    WORD i;
    for (i = 0; i < npt; i++) {
        if (PX(i) < a) a = PX(i);
        if (PX(i) > c) c = PX(i);
        if (PY(i) < b) b = PY(i);
        if (PY(i) > d) d = PY(i);
    }
    if (c <= a)
        return 0;
    q[0] = (a + 31) >> 6; q[1] = (b + 31) >> 6;
    q[2] = (c + 32) >> 6; q[3] = (d + 32) >> 6;
    if (q[2] <= q[0]) { q[0] = (a + c) >> 7; q[2] = q[0] + 1; }     /* duenn */
    if (q[3] <= q[1]) { q[1] = (b + d) >> 7; q[3] = q[1] + 1; }
    return 1;
}
const BYTE FAR *tt_glyph(int ri, BYTE ch, const struct ttg FAR * FAR *gout)
{
    struct rfont *r = &rf[ri];
    struct ttg FAR *g;
    WORD c, nc = 0, i, gid;
    short xmin = 32767, ymin = 32767, xmax = -32768, ymax = -32768;
    WORD w, h, pitch, sz, adv;
    if (IS_RASTER(r) && (ch < RS_FIRST(r) || ch > RS_LAST(r)) &&
        RS_FIRST(r) + RS_DEF(r) >= 32)          /* Ersatzzeichen der Datei */
        ch = (BYTE)(RS_FIRST(r) + RS_DEF(r));
    c = IS_RASTER(r) ? ch : ch < 32 ? 0 : ch - 32;
    g = (struct ttg FAR *)MKFP(r->sel, c * sizeof(struct ttg));
    *gout = g;
    if (g->ok)
        return (const BYTE FAR *)MKFP(r->sel, g->off);
    if (IS_RASTER(r))
        return rs_glyph(r, g, ch);
    gl_mark(ri);
    if (rf_hp[ri]) {                            /* aus GLYPHS.DAT        */
        rf_hp[ri] = 0;
        tt_hint(r);
    }
    if (r->kind) {                              /* Type 1, CFF (t1.c)    */
        nedge = 0;
        if (r->kind == 1)
            adv = (WORD)((t1_glyph(r->xsel, RGID(r)[c], r->ppem, r->upem) + 32) >> 6) + r->bold;
        else {
            if (f_open(r->face))
                return 0;
            gid = RGID(r)[c];
            adv = f_rd16(r->o_hmtx + (DWORD)(gid < r->nhm ? gid : r->nhm - 1) * 4);
            adv = (WORD)scl(r, (short)adv) + r->bold;
            cff_glyph(r->xsel, c, r->ppem, r->upem);
        }
        if (r->ital)                            /* kursiv: scheren       */
            for (i = 0; i < nedge; i++) {
                short FAR *e = ED(i);
                e[0] += (short)(((long)-e[1] * 54) >> 8);
                e[2] += (short)(((long)-e[3] * 54) >> 8);
            }
        for (i = 0; i < nedge; i++) {
            short FAR *e = ED(i);
            WORD k;
            for (k = 0; k < 4; k += 2) {
                if (e[k] < xmin) xmin = e[k];
                if (e[k] > xmax) xmax = e[k];
                if (e[k + 1] < ymin) ymin = e[k + 1];
                if (e[k + 1] > ymax) ymax = e[k + 1];
            }
        }
    } else {
    if (punkte(r, c, &nc, &adv))
        return 0;
    if (g_nuradv) {
        g->adv = (BYTE)(adv > 255 ? 255 : adv);
        g->yo = TT_ADVOK;
        return 0;
    }
    if (nc && r->ital)
        schraeg();
    if (nc)
        outline(nc);
    else
        nedge = 0;
    for (i = 0; i < npt; i++) {
        if (PX(i) < xmin) xmin = PX(i);
        if (PX(i) > xmax) xmax = PX(i);
        if (PY(i) < ymin) ymin = PY(i);
        if (PY(i) > ymax) ymax = PY(i);
    }
    }
    g->adv = (BYTE)(adv > 255 ? 255 : adv);
    g->ok = 1;
    if (!nedge || xmax <= xmin) {
        g->w = g->h = 0;
        g->off = 0;
        g->yo = 0;                              /* evtl. noch TT_ADVOK   */
        return (const BYTE FAR *)MKFP(r->sel, 0);
    }
    xmin >>= 6; ymin >>= 6;                     /* ganze Punkte (abrunden) */
    xmax = (xmax + 63) >> 6; ymax = (ymax + 63) >> 6;
    w = xmax - xmin + r->bold;
    h = ymax - ymin;
    if (w > 255) w = 255;
    if (h > 255) h = 255;
    pitch = (w + 7) >> 3;
    fill(xmin, ymin, w, h, pitch);
    if (r->bold)
        dicker(h, pitch);
    sz = pitch * h;
    if (!gc_room(r, sz)) {                      /* voll: alles verwerfen  */
        fmemset(MKFP(r->sel, 0), 0, GC_HEAD);
        r->top = GC_HEAD;
        g->adv = (BYTE)(adv > 255 ? 255 : adv);
        g->ok = 1;
        if (!gc_room(r, sz)) {                  /* waechst nicht: leer    */
            g->w = g->h = 0;
            g->off = 0;
            return (const BYTE FAR *)MKFP(r->sel, 0);
        }
    }
    fmemcpy(MKFP(r->sel, r->top), MKFP(ws, W_ROW), sz);
    g->off = r->top;
    r->top += sz;
    g->w = (BYTE)w; g->h = (BYTE)h;
    g->xo = xmin;
    g->yo = ymin;
    return (const BYTE FAR *)MKFP(r->sel, g->off);
}

/* Vorschub eines Zeichens (GetCharWidth, GetTextExtent). Ab TT_LINADV
   Punkten je em ohne Rastern: hdmx, sonst linear wie ungehintet -
   PowerPoint 4 misst Text in Groessen bis 183 Punkte je em und liess
   dafuer jede Glyphe hinten und rastern (auf dem 386 Minuten je Folie;
   Windows 3.1 rechnet in diesen Groessen ebenfalls linear). Mit der
   Tabelle ATwd in jeder Groesse, fuer die sie Angaben hat (tt_widths) */
WORD tt_adv(int ri, BYTE ch)
{
    struct rfont *r = &rf[ri];
    const struct ttg FAR *g;
    struct ttg FAR *gs;
    WORD c = ch < 32 ? 0 : ch - 32, gid, adv;
    BYTE lin;
    if (IS_RASTER(r)) {
        tt_glyph(ri, ch, &g);
        return g->adv;
    }
    g = gs = (struct ttg FAR *)MKFP(r->sel, c * sizeof(struct ttg));
    /* gerastert oder gemerkt (B23): PowerPoint und Word messen ganze
       Absaetze mit der Druckerschrift, jede Breite kam sonst neu aus der
       Datei */
    if (g->ok || g->yo == TT_ADVOK)
        return g->adv;
    gl_mark(ri);
    if (rf_hp[ri]) {
        rf_hp[ri] = 0;
        tt_hint(r);
    }
    lin = (BYTE)(!r->kind && r->xsel && lt_adv(r, c));
    if (!r->kind &&
        (lin || r->ppem >= TT_LINADV || (r->xsel && RWD(r))) && !f_open(r->face)) {
        gid = RGID(r)[c];
        if (r->xsel && !RWD(r) && ti_hdmx(r->xsel)[c])
            adv = ti_hdmx(r->xsel)[c] + r->bold;
        else {
            adv = f_rd16(r->o_hmtx + (DWORD)(gid < r->nhm ? gid : r->nhm - 1) * 4);
            adv = (WORD)scl(r, (short)adv) + r->bold;
            if (r->xsel && RWD(r))
                adv += (WORD)ti_hdmx(r->xsel)[c] - 128;
        }
        if (adv > 255)
            adv = 255;
        gs->adv = (BYTE)adv;            /* ok bleibt 0: noch kein Bild   */
        gs->yo = TT_ADVOK;
        return adv;
    }
    g_nuradv = (BYTE)(!r->kind && r->ppem >= TT_NURADV);
    tt_glyph(ri, ch, &g);
    g_nuradv = 0;
    return g->adv;
}
const struct ttg FAR *tt_tab(int ri)
{
    return IS_RASTER(&rf[ri]) ? 0 : (const struct ttg FAR *)MKFP(rf[ri].sel, 0);
}
WORD tt_sum(int ri, LPCSTR s, WORD n)
{
    const struct ttg FAR *t = tt_tab(ri), FAR *g;
    WORD w = 0;
    for (; n; n--, s++)
        if (t && (g = t + TT_IX((BYTE)*s))->ok)
            w += g->adv;
        else {
            w += tt_adv(ri, (BYTE)*s);
            t = tt_tab(ri);
        }
    return w;
}

/* ---- Umrisse und Daten fuer Programme (g16y.c, 6.8) ------------------- */
static int leer(const BYTE FAR *b, BYTE m, WORD h, WORD p)   /* Spalte leer? */
{
    for (; h; h--, b += p)
        if (*b & m)
            return 0;
    return 1;
}
/* A, B, C eines Zeichens: Luft links, Bild, Luft rechts. Grosse Schriften
   (Drucker) nur aus den Punkten, ohne das Bild zu bauen */
void tt_abc(int ri, BYTE ch, short FAR *abc)
{
    struct rfont *r = &rf[ri];
    const struct ttg FAR *g;
    WORD c = TT_IX(ch), nc, adv;
    static short q[4];
    abc[0] = abc[1] = 0;
    abc[2] = tt_adv(ri, ch);
    if (!IS_RASTER(r) && !r->kind && r->ppem >= TT_NURADV &&
        !((const struct ttg FAR *)MKFP(r->sel, c * sizeof(struct ttg)))->ok) {
        if (punkte(r, c, &nc, &adv) || !nc)
            return;
        if (r->ital)
            schraeg();
        if (!rahmen(q))
            return;
        abc[0] = q[0];
        abc[1] = q[2] - q[0] + r->bold;
    } else {
        const BYTE FAR *b = tt_glyph(ri, ch, &g);
        if (g->w) {                             /* ohne leere Randspalten */
            WORD l = 0, w = g->w, p = (g->w + 7) >> 3;
            while (l + 1 < w && leer(b + (l >> 3), (BYTE)(0x80 >> (l & 7)), g->h, p))
                l++;
            while (w > l + 1 && leer(b + ((w - 1) >> 3), (BYTE)(0x80 >> ((w - 1) & 7)), g->h, p))
                w--;
            abc[0] = g->xo + l;
            abc[1] = w - l;
        }
    }
    abc[2] -= abc[0] + abc[1];
}
/* Datei einer TrueType-Schrift: offener Griff, FFFFh = keine. Er gehoert
   dem Rasterer: nur lesen, nicht schliessen */
WORD tt_file(int i)
{
    struct rfont *r = &rf[i];
    return IS_RASTER(r) || FC(r->face)->t1 == 1 || f_open(r->face) ? 0xFFFF : fh;
}
/* Tabelle tag (erstes Zeichen im niedrigsten Byte) nach tt_file */
DWORD tt_table(DWORD tag, DWORD FAR *len)
{
    static char t[4];
    t[0] = (char)LOWORD(tag); t[1] = (char)(LOWORD(tag) >> 8);
    t[2] = (char)HIWORD(tag); t[3] = (char)(HIWORD(tag) >> 8);
    return tbl(t, len);
}
WORD tt_gid(int i, BYTE ch) { return rf[i].kind ? 0 : RGID(&rf[i])[TT_IX(ch)]; }
WORD tt_ppem(int i) { return rf[i].ppem; }
/* Punkt nach FIXED m (fract, ganz): a * v */
static short fxm(const WORD FAR *m, short v)
{
    return (short)m[1] * v + (short)(((long)v * (long)(m[0] >> 1)) >> 15);
}
static BYTE FAR *nz_p;                          /* Ziel der Umrisse, 0 = nur zaehlen */
static WORD nz_n;
static void nz(WORD v)
{
    if (nz_p)
        *(WORD FAR *)(nz_p + nz_n) = v;
    nz_n += 2;
}
static void nz_pt(short x, short y)             /* POINTFX, y nach oben  */
{
    y = -y;
    nz((WORD)(x & 63) << 10); nz(x >> 6);
    nz((WORD)(y & 63) << 10); nz(y >> 6);
}
/* TTPOLYGONHEADER und TTPOLYCURVE je Kontur: 1 = Strecken, 2 = Kurven (so
   viele Stuetzpunkte wie in der Schrift, dann der Endpunkt) */
static WORD nz_umriss(WORD nc, BYTE FAR *out)
{
    WORD FAR *ep = MKFP(ws, W_EP);
    WORD c, s = 0;
    nz_p = out;
    nz_n = 0;
    for (c = 0; c < nc; c++) {
        WORD e = ep[c], n = e - s + 1, k, h0 = nz_n, hc = 0, art = 0, cnt = 0, erst;
        short sx, sy;
        if (e < s || e >= npt) { s = e + 1; continue; }
        erst = 1;
        if (PFL(s) & 1) { sx = PX(s); sy = PY(s); }
        else if (PFL(e) & 1) { sx = PX(e); sy = PY(e); erst = 0; n--; }
        else { sx = (PX(s) + PX(e)) / 2; sy = (PY(s) + PY(e)) / 2; erst = 0; }
        nz(0); nz(0); nz(24); nz(0);            /* Laenge, TT_POLYGON_TYPE */
        nz_pt(sx, sy);
        for (k = erst; k <= n; k++) {
            int ende = k == n, on = ende || (PFL(s + k) & 1);
            WORD w;
            if (ende && art != 2)               /* gerade zurueck: ohne Punkt */
                break;
            /* Kurve endet mit einem Punkt auf ihr; Strecken laufen weiter */
            w = art == 2 ? 2 : on ? 1 : 2;
            if (w != art) {
                if (art && nz_p)
                    *(WORD FAR *)(nz_p + hc) = cnt;
                nz(w);
                hc = nz_n;
                nz(0);
                art = w;
                cnt = 0;
            }
            if (ende)
                nz_pt(sx, sy);
            else
                nz_pt(PX(s + k), PY(s + k));
            cnt++;
            if (art == 2 && on) {               /* Kurve fertig          */
                if (nz_p)
                    *(WORD FAR *)(nz_p + hc) = cnt;
                art = 0;
            }
        }
        if (art && nz_p)
            *(WORD FAR *)(nz_p + hc) = cnt;
        if (nz_p)
            *(WORD FAR *)(nz_p + h0) = nz_n - h0;
        s = e + 1;
    }
    return nz_n;
}
/* GetGlyphOutline: fmt 0 nur Masse, 1 Bitmap (Zeilen auf 4 Byte), 2 Umriss;
   gm = GLYPHMETRICS, mat = MAT2 -> Laenge bzw. -1. Mit Matrix ohne
   Hinting, Bitmaps bis 255 x 255 Punkte */
DWORD tt_umriss(int ri, BYTE ch, WORD fmt, short FAR *gm, DWORD n, BYTE FAR *buf,
                const WORD FAR *mat)
{
    struct rfont *r = &rf[ri];
    static short q[4];
    WORD nc = 0, adv, i, w, h, p, x;
    int gleich = !mat || (mat[1] == 1 && !mat[0] && !mat[2] && !mat[3] && !mat[4] && !mat[5] &&
                          mat[7] == 1 && !mat[6]);
    short ax, ay = 0;
    if (IS_RASTER(r) || fmt > 2)
        return 0xFFFFFFFFUL;
    if (r->kind) {                              /* Type 1: nur das Bild  */
        const struct ttg FAR *g;
        const BYTE FAR *b;
        if (!gleich || fmt == 2)
            return 0xFFFFFFFFUL;
        b = tt_glyph(ri, ch, &g);
        gm[0] = g->w; gm[1] = g->h; gm[2] = g->xo; gm[3] = -g->yo; gm[4] = g->adv; gm[5] = 0;
        if (!g->w)
            gm[1] = gm[2] = gm[3] = 0;
        if (!fmt || !g->w)
            return 0;
        w = (g->w + 7) >> 3; p = (w + 3) & ~3;
        if (buf && n) {
            if (n < (DWORD)p * g->h)
                return 0xFFFFFFFFUL;
            fmemset(buf, 0, p * g->h);
            for (i = 0; i < g->h; i++)
                fmemcpy(buf + i * p, b + i * w, w);
        }
        return p * g->h;
    }
    if (rf_hp[ri]) {                            /* aus GLYPHS.DAT        */
        rf_hp[ri] = 0;
        tt_hint(r);
    }
    x = r->xsel;
    if (!gleich)
        r->xsel = 0;
    i = punkte(r, TT_IX(ch), &nc, &adv);
    r->xsel = x;
    if (i)
        return 0xFFFFFFFFUL;
    if (r->ital)
        schraeg();
    ax = adv;
    if (!gleich) {
        long v = sc26(r, hm_adv(r, RGID(r)[TT_IX(ch)]));
        for (i = 0; i < npt; i++) {
            short px = PX(i), py = -PY(i);
            PX(i) = fxm(mat, px) + fxm(mat + 4, py);
            PY(i) = -(fxm(mat + 2, px) + fxm(mat + 6, py));
        }
        ax = (fxm(mat, (short)v) + 32) >> 6;
        ay = (fxm(mat + 2, (short)v) + 32) >> 6;
    }
    gm[0] = gm[1] = gm[2] = gm[3] = 0;
    gm[4] = ax; gm[5] = ay;
    if (!nc || !rahmen(q))
        return 0;
    w = q[2] - q[0] + r->bold; h = q[3] - q[1];
    gm[0] = w; gm[1] = h; gm[2] = q[0]; gm[3] = -q[1];
    if (!fmt)
        return 0;
    if (fmt == 2) {
        i = nz_umriss(nc, 0);
        if (buf && n) {
            if (n < i)
                return 0xFFFFFFFFUL;
            nz_umriss(nc, buf);
        }
        return i;
    }
    if (w > 255 || h > 255)
        return 0xFFFFFFFFUL;
    p = ((w + 31) >> 5) << 2;
    if (buf && n) {
        if (n < (DWORD)p * h)
            return 0xFFFFFFFFUL;
        outline(nc);
        fill(q[0], q[1], w, h, p);
        if (r->bold)
            dicker(h, p);
        fmemcpy(buf, MKFP(ws, W_ROW), p * h);
    }
    return p * h;
}
