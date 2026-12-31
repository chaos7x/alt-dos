/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Drucken (docs/GUI-WIN16.md "Drucken").
 *
 * Ein eingebauter Drucker "AT-DOS Laserdrucker" (Treibername ATPCL): der
 * Druckerkontext ist ein Speicher-DC mit einer einfarbigen Bitmap in der
 * Groesse des bedruckbaren Bereichs (A4 bei 300 dpi ~1 MB, in Streifen wie
 * die 256-Farben-Bitmaps, gdi.c). Alle Zeichenaufrufe gehen wie bei einer
 * Bitmap; EndPage (bzw. NEWFRAME) schickt die Seite als PCL-Rasterbild
 * (HP LaserJet, Verdichtung 2 = TIFF PackBits) an den Anschluss: LPTn ueber
 * den Kernel (also auch ein Netzdrucker per NET USE LPT1), FILE: und eine
 * Ausgabedatei aus DOCINFO. Es gibt kein Spoolen: gedruckt wird waehrend
 * des Aufrufs, zwischendurch ruft EndPage die Abbruchroutine (SetAbortProc).
 *
 * Schnittstelle wie Windows 3.1: CreateDC/CreateIC mit beliebigem Treiber-
 * namen ausser DISPLAY, DEVMODE (Format 3.1, 68 Byte), Escape (STARTDOC,
 * NEWFRAME, NEXTBAND, ENDDOC, ABORTDOC, SETABORTPROC, QUERYESCSUPPORT,
 * GETPHYSPAGESIZE, GETPRINTINGOFFSET, GETSCALINGFACTOR, SETCOPYCOUNT,
 * PASSTHROUGH, GETTECHNOLOGY ...), StartDoc/StartPage/EndPage/EndDoc/
 * AbortDoc/SetAbortProc/ResetDC und COMMDLG PrintDlg mit den Dialogen
 * "Drucken" und "Druckereinrichtung" (Vorlagen in gui/res/commdlg.rc).
 *
 * Einstellungen in der WIN.INI wie die Druckertreiber von Windows: Abschnitt
 * "[AT-DOS Laserdrucker,LPT1]" mit Orientation (1/2), PaperSize (9 = A4,
 * 1 = Letter), Resolution (75/150/300), Copies.
 *
 * Stufe 2 (6.6): zweites Geraet "AT-DOS Farbdrucker" (gleicher Treiber,
 * PCL 5c wie HP Color LaserJet/DeskJet: Seite in den Farben der GUI,
 * Ausgabe als drei Ebenen Cyan/Magenta/Gelb, gerastert); gewaehlt wird
 * ueber den Geraetenamen (CreateDC, DEVMODE, Druckereinrichtung).
 *
 * Stufe 3 (6.6): drittes Geraet "AT-DOS PostScript-Drucker": dieselbe
 * Seitenbitmap, ausgegeben als PostScript Level 2 (DSC 3.0) - einfarbig
 * als imagemask, farbig (Color=1 bzw. dmColor) als DeviceRGB-Bild mit
 * 1 Bit je Kanal; Daten RunLengthDecode (= PackBits) unter ASCII85.
 * PASSTHROUGH/POSTSCRIPT_DATA/POSTSCRIPT_PASSTHROUGH gehen roh in die
 * Seite, im Koordinatensystem wie bei PSCRIPT.DRV (Geraetepunkte, oben
 * links, y nach unten).
 *
 * Stufe 3b (6.6): Spooler wie der Druck-Manager von Windows 3.1 - geht
 * ein Auftrag an LPTn/COMn, schreibt der Treiber ihn nach
 * \DOS\SYSTEM\SPOOL\~SPLnnnn.TMP und reiht ihn bei EndDoc mit
 * "PRINT /D:LPTn /N:"Titel" Datei" in die Schlange von PRINT ein; das
 * Programm ist sofort wieder frei. Abschalten: WIN.INI [windows]
 * Spooler=no (Systemsteuerung, Seite "Drucker"). Anzeige und Steuerung
 * im Druck-Manager PRINTMAN.EXE.
 *
 * Druck-DDI 1.0 (17.12.2026, docs/DDI.md, include/pdi.h): die Sprache des
 * Druckers steckt nicht mehr hier, sondern in Druckmodulen (*.PDR in
 * \DOS\SYSTEM, gui/pdi.c sucht und laedt sie): PCL.PDR (Laser- und
 * Farbdrucker), PS.PDR (PostScript). Die Geraeteliste kommt aus PDI_INFO;
 * hier bleiben Seitenbitmap, Einstellungen, Dialoge, Anschluss und
 * Spooler. Die Seite geht Zeile fuer Zeile an das Modul (PDI_ROWS, 1 =
 * Punkt), das Modul schreibt in ob.
 *
 * Druck-DDI 1.1 (26.12.2026, 6.8): Nadeldrucker (DOTMATRX.PDR). Aufloesungen
 * stehen je Geraet in pdv[].res, Endlospapier (40) bei PDC_FANFOLD,
 * Querseiten dreht page_rot (PDC_PORTRAIT), Kopien wiederholt page_end
 * ohne PDC_COPIES, und ein Modul darf mit PDI_MORE mehr ausgeben, als in
 * den Puffer passt.
 *
 * Modell large mit -zc -zt0 -zdp wie k16x.c (nichts in DGROUP).
 */
#include "gui.h"
#include "ttf.h"
#include "pdev.h"

#define fstrcpy(d, s) fstrncpy(d, s, 0xFFFF)
#define fstrcat_(d, s) fstrncpy((d) + fstrlen(d), s, 0xFFFF)

HDC   API CreateCompatibleDC(HDC h);
BOOL  API DeleteDC(HDC h);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL  API DeleteObject(HGDIOBJ o);
HGDIOBJ API GetStockObject(short i);
HBITMAP API CreateBitmap(short w, short h, BYTE planes, BYTE bpp, const void FAR *bits);
HFONT API CreateFont(short h, short w, short e, short o, short wt, BYTE it, BYTE ul,
                     BYTE so, BYTE cs, BYTE op, BYTE cp, BYTE q, BYTE pf, LPCSTR face);
HDC   dc_get(HWND h, int client, int paint);
WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
DWORD API GlobalSize(WORD h);
WORD  API _lcreat(LPCSTR name, WORD attr);
WORD  API _lwrite(WORD h, LPCSTR p, WORD n);
WORD  API f_shut(WORD h);
WORD  f_share(LPCSTR name, WORD mode, WORD how, WORD FAR *e);
WORD  API f_own(WORD h);                /* krnl.c: haelt die GUI offen */
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
WORD  API GetProfileInt(LPCSTR sec, LPCSTR key, short def);
BOOL  API WriteProfileString(LPCSTR sec, LPCSTR key, LPCSTR val);
WORD  API GetWindowsDirectory(LPSTR buf, WORD n);
HWND  API GetDlgItem(HWND d, short id);
HWND  API GetFocus(void);
HWND  API SetFocus(HWND h);
BOOL  API SetDlgItemText(HWND d, short id, LPCSTR s);
void  API SetDlgItemInt(HWND d, short id, WORD v, BOOL sgn);
WORD  API GetDlgItemInt(HWND d, short id, BOOL FAR *ok, BOOL sgn);
void  API CheckRadioButton(HWND d, short a, short b, short c);
BOOL  API CheckDlgButton(HWND d, short id, WORD c);
WORD  API IsDlgButtonChecked(HWND d, short id);
BOOL  API EndDialog(HWND h, short r);
BOOL  API EnableWindow(HWND h, BOOL on);
BOOL  API ShowWindow(HWND h, short cmd);
short API MessageBox(HWND h, LPCSTR text, LPCSTR cap, WORD fl);
WORD  fx_detach(LPCSTR cmd);                            /* gsrv.c */
WORD  API _lopen(LPCSTR name, WORD mode);
WORD  API _lread(WORD h, LPVOID p, WORD n);
void f_unlink(LPCSTR p);                        /* krnl.c: ohne WIN16.DLL */
void f_mkdir(LPCSTR p);
#define DeleteFile(p)           f_unlink(p)
#define CreateDirectory(p, sa)  f_mkdir(p)
BOOL  cd_hook(DWORD hook, WORD hinst, HWND d, WORD m, WORD wp, DWORD lp, IDLGPROC self);

#define DEVNAME  "AT-DOS Laserdrucker"     /* Vorgabe ohne WIN.INI    */
#define DCAPS(d) pdv[d].caps
#define DRVNAME  "ATPCL"

/* ---- Einstellungen (DEVMODE-Teil) ---------------------------------- */
struct pset {
    short orient;               /* 1 hoch, 2 quer                       */
    short paper;                /* 9 A4, 1 Letter, 40 endlos 8 1/2 x 12 */
    short dpi;                  /* eine aus pdv[].res                   */
    short copies;
    short dev;                  /* Geraet (pdv, gui/pdi.c)               */
    short color;                /* Seite farbig (PDC_COLOR immer, PDC_COLOROPT: Color=1) */
    char  prt[8];               /* Anschluss "LPT1:" (WIN.INI [devices]) */
};
static struct pset defs;        /* Standarddrucker aus der WIN.INI       */
static short defdev;            /* Standarddrucker (pdv)                 */
static char sec[48];            /* "[AT-DOS Laserdrucker,LPT1]"         */
static char tmp[96];

static void sec_make(short dev, LPCSTR p)
{
    short k;
    fstrcpy(sec, pdv[dev].name);
    fstrcat_(sec, ",");
    k = fstrlen(sec);
    while (*p && *p != ':' && k < (short)sizeof(sec) - 1)
        sec[k++] = *p++;
    sec[k] = 0;
}
/* Geraetename -> Nummer (unbekannt: -1) */
static short dev_of(LPCSTR n)
{
    short i;
    if (n && n[0])
        for (i = 0; i < pdv_n; i++)
            if (!fstricmp(n, pdv[i].name))
                return i;
    return -1;
}
/* Anschluss hinter dem Komma von "ATPCL,LPT1:" (sonst LPT1:) */
static void port_of(LPCSTR v, LPSTR out)
{
    while (*v && *v != ',')
        v++;
    fstrncpy(out, *v && v[1] ? v + 1 : "LPT1:", 8);
}
/* Aufloesung, die das Geraet kann (sonst seine Vorgabe) */
static short dpi_fit(short dev, short dpi)
{
    WORD i;
    for (i = 0; pdv[dev].res[i]; i++)
        if (pdv[dev].res[i] == (WORD)dpi)
            return dpi;
    return pdv[dev].defdpi;
}
static WORD nres(short dev)
{
    WORD i = 0;
    while (pdv[dev].res[i])
        i++;
    return i;
}
/* Papier: Liste je Geraet, Masse in 1/300 Zoll. Endlospapier mit 12 Zoll
   (DMPAPER_FANFOLD_STD_GERMAN) nur, wo das Geraet es kennt */
static const struct { short id; WORD w, h; } __far pap[3] = {
    { 9, 2480, 3508 }, { 1, 2550, 3300 }, { 40, 2550, 3600 } };
static const char __far *pap_name(WORD i)
{
    return i == 0 ? "A4 210 x 297 mm" : i == 1 ? "Letter 8 1/2 x 11 Zoll" :
                    "Endlos 8 1/2 x 12 Zoll";
}
static WORD npap(short dev) { return DCAPS(dev) & PDC_FANFOLD ? 3 : 2; }
static WORD pap_ix(short dev, short id)
{
    WORD i;
    for (i = 0; i < npap(dev); i++)
        if (pap[i].id == id)
            return i;
    return 0;
}
/* Einstellungen eines Geraets: Anschluss aus [devices], Rest aus seinem
   Abschnitt [Name,LPTn] wie die Druckertreiber von Windows */
static void dev_port(short dev, LPSTR out)
{
    static char pv[32];
    GetProfileString("devices", pdv[dev].name, DRVNAME ",LPT1:", pv, sizeof(pv));
    port_of(pv, out);
}
static void set_load(struct pset FAR *s, short dev)
{
    dev_port(dev, s->prt);
    sec_make(dev, s->prt);
    s->dev = dev;
    s->orient = GetProfileInt(sec, "Orientation", 1);
    s->paper = GetProfileInt(sec, "PaperSize", 9);
    s->dpi = GetProfileInt(sec, "Resolution", pdv[dev].defdpi);
    s->copies = 1;
    s->color = (DCAPS(dev) & PDC_COLOR) ||
               ((DCAPS(dev) & PDC_COLOROPT) && GetProfileInt(sec, "Color", 0));
    if (s->orient != 2) s->orient = 1;
    s->paper = pap[pap_ix(dev, s->paper)].id;
    s->dpi = dpi_fit(dev, s->dpi);
}
/* Standarddrucker aus [windows] device=Name,Treiber,Anschluss - bei jedem
   Druck neu gelesen: die Systemsteuerung kann ihn inzwischen umgestellt
   haben (Windows schickt dafuer WM_WININICHANGE) */
static void def_load(void)
{
    short i;
    char p[8];
    pdi_scan();
    GetProfileString("windows", "device", DEVNAME "," DRVNAME ",LPT1:", tmp, sizeof(tmp));
    for (i = 0; tmp[i] && tmp[i] != ','; i++)
        ;
    port_of(tmp + i + (tmp[i] == ','), p);      /* hinter dem Treiber    */
    tmp[i] = 0;
    defdev = dev_of(tmp);
    if (defdev < 0)                             /* sonst der Laserdrucker */
        defdev = dev_of(DEVNAME);
    if (defdev < 0)
        defdev = 0;
    set_load(&defs, defdev);
    fstrncpy(defs.prt, p, sizeof(defs.prt));
}
static char up(char c) { return (char)(c >= 'a' && c <= 'z' ? c - 32 : c); }
static void numtxt(LPSTR b, WORD v)
{
    char t[6];
    short n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n)
        *b++ = t[--n];
    *b = 0;
}
static void set_save(const struct pset FAR *s)
{
    sec_make(s->dev, s->prt);
    numtxt(tmp, s->orient);
    WriteProfileString(sec, "Orientation", tmp);
    numtxt(tmp, s->paper);
    WriteProfileString(sec, "PaperSize", tmp);
    numtxt(tmp, s->dpi);
    WriteProfileString(sec, "Resolution", tmp);
    if (DCAPS(s->dev) & PDC_COLOROPT)
        WriteProfileString(sec, "Color", s->color ? "1" : "0");
}
#define def_save() set_save(&defs)
/* DEVMODE (Windows 3.1, 68 Byte) -> Einstellungen */
#define DM_SIZE 68
static void dm_take(struct pset FAR *s, const BYTE FAR *dm)
{
    DWORD f;
    short od = s->dev;
    if (!dm || *(const WORD FAR *)(dm + 36) < 54)
        return;
    f = *(const DWORD FAR *)(dm + 40);
    if (dev_of((LPCSTR)dm) >= 0)                /* dmDeviceName          */
        s->dev = dev_of((LPCSTR)dm);
    if (!(DCAPS(s->dev) & PDC_COLOROPT))       /* Farbe nur dort frei   */
        s->color = (DCAPS(s->dev) & PDC_COLOR) != 0;
    else if ((f & 0x800) && *(const WORD FAR *)(dm + 36) >= 62)
        s->color = *(const short FAR *)(dm + 60) == 2;
    else if (!(DCAPS(od) & PDC_COLOROPT))
        s->color = 0;
    if ((f & 1) && *(const short FAR *)(dm + 44) >= 1 && *(const short FAR *)(dm + 44) <= 2)
        s->orient = *(const short FAR *)(dm + 44);
    if (f & 2) {
        short q = *(const short FAR *)(dm + 46);
        if (pap[pap_ix(s->dev, q)].id == q)
            s->paper = q;
    }
    s->paper = pap[pap_ix(s->dev, s->paper)].id;
    if ((f & 0x100) && *(const WORD FAR *)(dm + 36) >= 56 && *(const short FAR *)(dm + 54) >= 1 && *(const short FAR *)(dm + 54) <= 99)
        s->copies = *(const short FAR *)(dm + 54);
    if ((f & 0x400) && *(const WORD FAR *)(dm + 36) >= 60) {
        short q = *(const short FAR *)(dm + 58);
        WORD n = nres(s->dev);
        if (q > 0) {
            if (dpi_fit(s->dev, q) == q)
                s->dpi = q;
        } else if (q >= -4 && q < 0)            /* DMRES_DRAFT .. HIGH   */
            s->dpi = pdv[s->dev].res[q == -1 ? n - 1 : q == -2 ? n / 2 :
                                     q == -3 ? (n - 1) / 2 : 0];
    }
    s->dpi = dpi_fit(s->dev, s->dpi);
}
static void dm_fill(BYTE FAR *dm, const struct pset FAR *s)
{
    fmemset(dm, 0, DM_SIZE);
    fstrncpy((LPSTR)dm, pdv[s->dev].name, 32);
    *(WORD FAR *)(dm + 32) = 0x030A;            /* dmSpecVersion         */
    *(WORD FAR *)(dm + 34) = 0x0100;
    *(WORD FAR *)(dm + 36) = DM_SIZE;
    *(DWORD FAR *)(dm + 40) = 0x0001UL | 0x0002 | 0x0100 | 0x0200 | 0x0400 | 0x0800 | 0x2000;
    *(short FAR *)(dm + 44) = s->orient;
    *(short FAR *)(dm + 46) = s->paper;
    *(short FAR *)(dm + 52) = 100;              /* dmScale               */
    *(short FAR *)(dm + 54) = s->copies;
    *(short FAR *)(dm + 56) = 7;                /* DMBIN_AUTO            */
    *(short FAR *)(dm + 58) = s->dpi;
    *(short FAR *)(dm + 60) = s->color ? 2 : 1; /* DMCOLOR_COLOR/MONO    */
    *(short FAR *)(dm + 62) = 1;
    *(short FAR *)(dm + 64) = s->dpi;
    *(short FAR *)(dm + 66) = 1;                /* DMTT_BITMAP           */
}

/* ---- Druckerkontexte ------------------------------------------------ */
#define NPR 12                  /* Word haelt drei, Windows gibt reichlich */
#define OBUF 8192               /* >= 2 * PDI_OUTMIN                     */
static struct prn {
    HDC   dc;                   /* 0 = frei                              */
    HGDIOBJ bm, obm, font;
    BYTE  ic;                   /* nur Auskunft (CreateIC)               */
    BYTE  color;                /* Farbdrucker: Seite in GUI-Farben      */
    BYTE  doc, page, band, err;
    BYTE  fresh;                /* page nur vorbereitet (StartDoc, NEWFRAME):
                                   bis StartPage geht ResetDC noch       */
    BYTE  task;                 /* Programm + 1                          */
    BYTE  sp;                   /* StartPage (bzw. StartDoc) seit EndPage */
    BYTE  ps;                   /* PostScript (PDC_PS): Escapes          */
    BYTE  ctld;                 /* Ausgabe an LPT/COM (Modul: Strg+D)    */
    BYTE  jdev;                 /* Geraet des laufenden Auftrags         */
    WORD  wsel;                 /* Arbeitsbereich des Moduls (Selektor)  */
    BYTE  spool;                /* Auftrag geht in eine Spooldatei       */
    BYTE  lz;                   /* Datei erst beim ersten Schreiben anlegen (Name in spf) */
    char  port[8];              /* dahin dann (LPT1)                     */
    char  spf[64];              /* Spooldatei                            */
    struct pset s;
    WORD  pw, ph, ox, oy;       /* Papier, Rand links/oben (Punkte)      */
    WORD  w, h;                 /* bedruckbar                            */
    WORD  fh;                   /* Ausgabe, 0xFFFF = zu                  */
    WORD  on;                   /* Bytes in ob                           */
    WORD  npage;
    DWORD abortp;
    char  out[80];              /* Anschluss oder Datei                  */
    char  title[40];            /* Dokumentname (DOCINFO, %%Title)       */
} pr[NPR];
static BYTE FAR *ob;            /* Ausgabepuffer (seg_new, mit dem ersten Auftrag) */
static struct prn *obp;         /* wessen Bytes darin stehen (ob_take)   */
static BYTE rb[680];            /* eine Zeile (300 dpi Letter quer: 413 Byte) */
static BYTE rb2[680], rb3[680]; /* Farbe: Magenta, Gelb                  */

static struct prn *pdc(HDC h)
{
    short i;
    if (!h)
        return 0;
    for (i = 0; i < NPR; i++)
        if (pr[i].dc == h)
            return &pr[i];
    return 0;
}
static struct prn *pbm(HGDIOBJ b)
{
    short i;
    if (!b)
        return 0;
    for (i = 0; i < NPR; i++)
        if (pr[i].dc && pr[i].bm == b)
            return &pr[i];
    return 0;
}

/* Masse aus den Einstellungen: Papier in Punkten, Rand 1/4 Zoll seitlich
   (linker Rand der logischen PCL-Seite), 1/6 Zoll oben und unten */
static void geom(struct prn *p)
{
    WORD d = p->s.dpi;
    WORD i = pap_ix(p->s.dev, p->s.paper), a = pap[i].w, b = pap[i].h;
    p->pw = (WORD)((DWORD)a * d / 300);
    p->ph = (WORD)((DWORD)b * d / 300);
    if (p->s.orient == 2) {
        WORD t = p->pw; p->pw = p->ph; p->ph = t;
    }
    p->ox = d / 4;
    p->oy = d / 6;
    if (p->s.orient == 2 && (DCAPS(p->s.dev) & PDC_PORTRAIT)) {
        p->ox = d / 6;                  /* gedreht: Raender des Blatts   */
        p->oy = d / 4;
    }
    p->w = p->pw - 2 * p->ox;
    p->h = p->ph - 2 * p->oy;
}

/* Seitenbitmap anlegen (Auskunft: 8x8); scheitert sie am Speicher,
   dann in der naechstkleineren Aufloesung */
static int page_new(struct prn *p)
{
    HGDIOBJ b;
    WORD i;
    for (;;) {
        geom(p);
        b = p->ic ? CreateBitmap(8, 8, 1, 1, 0) :
            p->color ? gdi_pagebm(p->w, p->h) : CreateBitmap(p->w, p->h, 1, 1, 0);
        if (b)
            break;
        for (i = 0; pdv[p->s.dev].res[i] && pdv[p->s.dev].res[i] >= (WORD)p->s.dpi; i++)
            ;
        if (!pdv[p->s.dev].res[i])
            break;
        p->s.dpi = pdv[p->s.dev].res[i];
    }
    if (!b)
        return 0;
    if (p->bm) {
        SelectObject(p->dc, b);
        DeleteObject(p->bm);
    } else
        p->obm = SelectObject(p->dc, b);
    p->bm = b;
    if (p->font) {
        SelectObject(p->dc, GetStockObject(13));
        DeleteObject(p->font);
    }
    /* Grundschrift wie die Geraeteschrift Courier 10 Zeichen/Zoll */
    p->font = CreateFont(-(short)(p->s.dpi / 6), 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 0, 0x31,
                         "Courier New");
    if (p->font)
        SelectObject(p->dc, p->font);
    return 1;
}
static void page_clear(struct prn *p)
{
    WORD y, pitch;
    BYTE FAR *r;
    /* direkt in der Bitmap: PatBlt rechnete im Abbildungsmodus des
       Programms (Access: Twips) und loeschte nur eine Ecke */
    if (p->color && !p->ic)
        gdi_bmwhite(p->bm);
    else if (!p->ic)
        for (y = 0; y < p->h && (r = gdi_bmrow(p->bm, y, &pitch)) != 0; y++)
            fmemset(r, 0xFF, pitch);            /* weiss = 1              */
    p->page = 1;
    p->fresh = 0;
    p->band = 0;
}
/* andere Einstellungen vor der naechsten Seite: neue Seitenbitmap. Der
   Auftrag bleibt bei seinem Geraet. Scheitert es, bleibt alles, wie es war */
static int page_set(struct prn *p, const struct pset FAR *n)
{
    struct pset alt = p->s;
    p->s = *n;
    if (p->doc && p->s.dev != p->jdev) {
        p->s.dev = p->jdev;
        p->s.color = alt.color;
        p->s.paper = pap[pap_ix(p->s.dev, p->s.paper)].id;
        p->s.dpi = dpi_fit(p->s.dev, p->s.dpi);
    }
    p->color = (BYTE)p->s.color;
    p->ps = (DCAPS(p->s.dev) & PDC_PS) != 0;
    if (!page_new(p)) {
        p->s = alt;
        p->color = (BYTE)p->s.color;
        p->ps = (DCAPS(p->s.dev) & PDC_PS) != 0;
        geom(p);
        return 0;
    }
    if (p->page) {                              /* war schon weiss       */
        page_clear(p);
        p->fresh = 1;
    }
    return 1;
}

static HDC prn_new(LPCSTR dev, LPCSTR prt, const BYTE FAR *dm, BYTE ic)
{
    short i;
    struct prn *p;
    short dv;
    def_load();
    if (pdv_n <= 0)                             /* kein Druckmodul       */
        return 0;
    for (i = 0; i < NPR && pr[i].dc; i++)
        ;
    if (i == NPR)
        return 0;
    p = &pr[i];
    fmemset(p, 0, sizeof(*p));
    dv = dev_of(dev);
    if (dv < 0 || dv == defdev)
        p->s = defs;
    else
        set_load(&p->s, dv);
    dm_take(&p->s, dm);
    p->ic = ic;
    p->task = (BYTE)(own_task() + 1);
    p->color = (BYTE)p->s.color;
    p->ps = (DCAPS(p->s.dev) & PDC_PS) != 0;
    p->fh = 0xFFFF;
    fstrncpy(p->out, prt && prt[0] ? prt : (LPCSTR)p->s.prt, sizeof(p->out));
    if ((p->dc = CreateCompatibleDC(0)) == 0)
        return 0;
    if (!page_new(p)) {
        DeleteDC(p->dc);
        p->dc = 0;
        return 0;
    }
    /* weiss wird die Seite erst mit dem Auftrag (doc_start): die meisten
       Drucker-DCs dienen nur der Auskunft, Word legt beim Start drei an
       (6.9, docs/OPTIMIERUNG.md B31) */
    return p->dc;
}

/* Treibername bekannt? ATPCL oder ein Treiber aus [devices] (die
   Drucker, die Windows-Setup eingetragen hat, druckt der eigene Treiber);
   Windows 3.1 gibt fuer einen unbekannten Treiber 0 (R_PRN) */
static int ncmp(LPCSTR a, LPCSTR b, WORD n)
{
    char x, y;
    for (; n; n--, a++, b++) {
        x = *a; y = *b;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y)
            return 1;
    }
    return 0;
}
static int drv_ok(LPCSTR drv)
{
    static char keys[512], v[40];
    char *k;
    WORD n;
    if (!drv)
        return 1;
    for (n = 0; drv[n] && drv[n] != '.'; n++)
        ;
    if (n == sizeof(DRVNAME) - 1 && !ncmp(drv, DRVNAME, n))
        return 1;
    GetProfileString("devices", (LPCSTR)0, "", keys, sizeof(keys));
    for (k = keys; *k; k += fstrlen(k) + 1) {
        GetProfileString("devices", k, "", v, sizeof(v));
        if (!ncmp(v, drv, n) && (v[n] == ',' || !v[n]))
            return 1;
    }
    return 0;
}

HDC API CreateDC(LPCSTR drv, LPCSTR dev, LPCSTR prt, LPVOID init)
{
    if (drv && !fstricmp(drv, "DISPLAY"))
        return dc_get(0, 0, 0);
    if ((!drv && !dev) || !drv_ok(drv))
        return 0;
    return prn_new(dev, prt, (const BYTE FAR *)init, 0);
}
HDC API CreateIC(LPCSTR drv, LPCSTR dev, LPCSTR prt, LPVOID init)
{
    if (drv && !fstricmp(drv, "DISPLAY"))
        return dc_get(0, 0, 0);
    if ((!drv && !dev) || !drv_ok(drv))
        return 0;
    return prn_new(dev, prt, (const BYTE FAR *)init, 1);
}

static void out_close(struct prn *p);
static void work_free(struct prn *p);
void prn_del(HDC h)
{
    struct prn *p = pdc(h);
    if (!p)
        return;
    out_close(p);
    work_free(p);
    if (p->spool) {                             /* ohne EndDoc geloescht */
        DeleteFile(p->spf);
        p->spool = 0;
    }
    SelectObject(p->dc, p->obm);
    SelectObject(p->dc, GetStockObject(13));    /* SYSTEM_FONT           */
    if (p->bm)
        DeleteObject(p->bm);
    if (p->font)
        DeleteObject(p->font);
    p->dc = 0;
}

/* gdi.c: Grundschrift statt der festen Schriften (8x16 waere auf dem
   Papier 1,4 mm hoch) */
HGDIOBJ prn_font(HGDIOBJ bmo, HGDIOBJ f, BYTE stock)
{
    struct prn *p;
    if (!stock || (p = pbm(bmo)) == 0 || !p->font)
        return f;
    return p->font;
}
/* gdi.c: Seite eines Druckers (Pinsel gerastert) */
int prn_isbm(HGDIOBJ bmo)
{
    return pbm(bmo) != 0;
}
/* gdi.c: Rasterschriften (.FON) passen nur zum Bildschirm - der Drucker
   nimmt die TrueType-Schrift der Familie */
int prn_face(HGDIOBJ bmo, int fc, BYTE pf)
{
    if (!pbm(bmo) || (fc >= 0 && !(tt_facestyle(fc) & 0x40)))
        return fc;
    switch (pf & 0xF0) {
    case 0x10: return tt_find("Times New Roman", 0);      /* FF_ROMAN  */
    case 0x30: return tt_find("Courier New", 0);          /* FF_MODERN */
    }
    if (pf & 1)                                         /* FIXED_PITCH */
        return tt_find("Courier New", 0);
    return tt_find("Arial", 0);
}
/* gdi.c: Schrifthoehe auf dem Drucker. 0 = 12 Punkt; "Courier" (EnumFonts:
   Geraeteschrift, 12 Punkt = 10 Zeichen/Zoll) hat als Zellenhoehe die
   Punktgroesse, sonst stimmten die Zeichen je Zoll nicht */
short prn_ht(HGDIOBJ bmo, short ht, LPCSTR nm)
{
    struct prn *p;
    if ((p = pbm(bmo)) == 0)
        return ht;
    tt_rqras = 0;                               /* keine Bildschirmmasse */
    if (ht < 0)
        return ht;
    if (!ht)
        return -(short)(p->s.dpi / 6);
    return fstricmp(nm, "Courier") ? ht : -ht;
}

short prn_caps(HDC h, short i)
{
    struct prn *p = pdc(h);
    WORD d;
    if (!p)
        return (short)0x8000;
    d = p->s.dpi;
    switch (i) {
    case 0: return 0x030A;                      /* DRIVERVERSION         */
    case 2: return 2;                           /* DT_RASPRINTER         */
    case 4: return (short)((DWORD)p->w * 254 / ((DWORD)d * 10));  /* mm  */
    case 6: return (short)((DWORD)p->h * 254 / ((DWORD)d * 10));
    case 8: return p->w;                        /* HORZRES               */
    case 10: return p->h;
    case 12: return 1;                          /* BITSPIXEL             */
    case 14: return p->color ? 3 : 1;           /* PLANES (C, M, Y)      */
    case 16: return -1;                         /* NUMBRUSHES            */
    case 18: return 2;                          /* NUMPENS               */
    case 24: return p->color ? 8 : 2;           /* NUMCOLORS             */
    case 26: return 0x40;                       /* PDEVICESIZE           */
    case 28: return 0;                          /* CURVECAPS: GDI malt   */
    case 30: return 0x0022;
    case 32: return 0x0008;
    case 34: return 0x0004;                     /* TEXTCAPS              */
    case 36: return 1;                          /* CLIPCAPS              */
    case 38: return 0x0001 | 0x0008 | 0x0080 | 0x0200 | 0x0400 | 0x0800 | 0x2000;
    case 40: case 42: return d;                 /* ASPECTX/Y             */
    case 44: return (short)((DWORD)d * 1414 / 1000);
    case 88: case 90: return d;                 /* LOGPIXELSX/Y          */
    default: return 0;
    }
}

/* ---- Ausgabe -------------------------------------------------------- */
static void flush(struct prn *p)
{
    if (p->lz && p->on) {               /* Ausgabedatei jetzt anlegen    */
        p->lz = 0;
        p->fh = f_own(_lcreat(p->spf, 0));
        if (p->fh == 0xFFFF)
            p->err = 1;
    }
    if (p->on && p->fh != 0xFFFF && !p->err &&
        _lwrite(p->fh, (LPCSTR)ob, p->on) != p->on)
        p->err = 1;
    p->on = 0;
}
/* ob gehoert allen Auftraegen: was ein anderer (zwischen zwei Seiten oder
   im Abbruchdialog) noch darin stehen hat, erst hinaus */
static void ob_take(struct prn *p)
{
    if (obp && obp != p && obp->on)
        flush(obp);
    obp = p;
}
static void put(struct prn *p, const BYTE FAR *s, WORD n)
{
    ob_take(p);
    while (n) {
        WORD k = OBUF - p->on;
        if (k > n)
            k = n;
        fmemcpy(ob + p->on, s, k);
        p->on += k;
        s += k;
        n -= k;
        if (p->on == OBUF)
            flush(p);
    }
}
/* ---- Spooler (Stufe 3b) -------------------------------------------- */
/* X:\DOS\<name> (name auch mit COMMAND\, SYSTEM\) auf dem Laufwerk der GUI */
static void dospath(LPSTR b, LPCSTR name)
{
    b[0] = gui_drive();
    fstrcpy(b + 1, ":\\DOS\\");
    fstrcat_(b, name);
}
/* Spooldatei anlegen, wenn der Spooler an ist und PRINT.EXE da */
static int spool_open(struct prn *p, LPCSTR port)
{
    static char sp[8];
    WORD h, k, i, e;
    GetProfileString("windows", "Spooler", "yes", sp, sizeof(sp));
    if (up(sp[0]) == 'N' || sp[0] == '0')
        return 0;
    dospath(p->spf, "COMMAND\\PRINT.EXE");
    h = _lopen(p->spf, 0);
    if (h == 0xFFFF)
        return 0;
    f_shut(h);
    dospath(p->spf, "SYSTEM\\SPOOL");
    CreateDirectory(p->spf, 0);                 /* gibt es schon: egal   */
    fstrcat_(p->spf, "\\~SPL0000.TMP");
    k = fstrlen(p->spf) - 8;                    /* die vier Ziffern      */
    for (i = 1; i < 10000; i++) {
        p->spf[k] = (char)('0' + i / 1000);
        p->spf[k + 1] = (char)('0' + i / 100 % 10);
        p->spf[k + 2] = (char)('0' + i / 10 % 10);
        p->spf[k + 3] = (char)('0' + i % 10);
        h = f_share(p->spf, 0, 0, &e);
        if (h != 0xFFFF)
            f_shut(h);
        else if (e == 2)                        /* belegt (ein zweiter   */
            break;                              /* Auftrag) gibt es auch */
    }
    p->fh = f_own(_lcreat(p->spf, 0));
    if (p->fh == 0xFFFF)
        return 0;
    fstrncpy(p->port, port, sizeof(p->port));
    p->spool = 1;
    p->err = 0;
    p->on = 0;
    return 1;
}
static int ob_need(void)                /* Ausgabepuffer                 */
{
    if (!ob) {
        WORD sel = seg_new(OBUF);
        if (sel)
            ob = (BYTE FAR *)MKFP(sel, 0);
    }
    return ob != 0;
}
/* EndDoc: an PRINT uebergeben; geht das nicht, selbst an den Anschluss */
static void spool_done(struct prn *p)
{
    static char cmd[180];
    WORD k, i, h, d, n;
    if (p->err) {
        DeleteFile(p->spf);
        return;
    }
    dospath(cmd, "COMMAND\\PRINT.EXE /D:");
    fstrcat_(cmd, p->port);
    fstrcat_(cmd, " /N:\"");
    k = fstrlen(cmd);
    for (i = 0; p->title[i] && k < 100; i++)    /* Titel in OEM          */
        if (p->title[i] != '"' && p->title[i] != '|')
            cmd[k++] = (char)ansi2oem((BYTE)p->title[i]);
    if (!p->title[0])
        for (i = 0; "Dokument"[i]; i++)
            cmd[k++] = "Dokument"[i];
    cmd[k++] = '"';
    cmd[k++] = ' ';
    cmd[k] = 0;
    fstrcat_(cmd, p->spf);
    if ((k = fx_detach(cmd)) == 0)
        return;
    glogfn("Drucken: PRINT nicht gestartet, direkt ", k);
    ob_take(p);
    h = _lopen(p->spf, 0);
    d = _lcreat(p->port, 0);
    n = 1;
    if (h != 0xFFFF && d != 0xFFFF)
        while ((n = _lread(h, ob, OBUF)) != 0 && n != 0xFFFF)
            if (_lwrite(d, (LPCSTR)ob, n) != n)
                break;
    if (h != 0xFFFF)
        f_shut(h);
    if (d != 0xFFFF && f_shut(d))
        n = 1;
    if (n)                                      /* nicht alles gedruckt  */
        p->err = 1;
    DeleteFile(p->spf);
}

/* Anschluss LPTn/COMn (nicht "LPTEST.PRN" oder "COMIC.PRN") */
static int is_port(LPCSTR n)
{
    char a = up(n[0]), b = up(n[1]), c = up(n[2]);
    return ((a == 'L' && b == 'P' && c == 'T') || (a == 'C' && b == 'O' && c == 'M')) &&
           n[3] >= '1' && n[3] <= '9' && !n[4];
}
static int out_open(struct prn *p, LPCSTR o)
{
    char n[80];
    short k = 0;
    if (p->fh != 0xFFFF)
        return 1;
    if (!o || !o[0] || !fstricmp(o, "FILE:")) {
        /* FILE: ohne Namen - in DRUCK.PRN im Windows-Verzeichnis */
        if (o && o[0] && fstricmp(o, "FILE:")) {
        } else if (fstricmp(p->out, "FILE:") && (!o || !o[0]))
            o = p->out;
        else {
            GetWindowsDirectory(n, 60);
            k = fstrlen(n);
            if (k && n[k - 1] != '\\')
                n[k++] = '\\';
            fstrcpy(n + k, "DRUCK.PRN");
            o = n;
        }
    }
    if (o != n) {
        fstrncpy(n, o, sizeof(n));
        k = fstrlen(n);
        if (k && n[k - 1] == ':')               /* LPT1: -> LPT1         */
            n[k - 1] = 0;
    }
    p->ctld = (BYTE)is_port(n);
    p->spool = 0;
    if (p->ctld && spool_open(p, n))
        return 1;
    p->on = 0;
    if (!p->ctld && fstrlen(n) < sizeof(p->spf)) {
        /* Datei wie Windows 3.1 erst mit der Ausgabe anlegen: ein
           abgebrochener Auftrag ohne Seite laesst die Datei des vorigen
           stehen (DDK PRNTTEST: AbortDoc-Test nach dem Testdruck) */
        fstrcpy(p->spf, n);
        p->lz = 1;
        p->err = 0;
        return 1;
    }
    p->fh = f_own(_lcreat(n, 0));
    p->err = p->fh == 0xFFFF;
    return !p->err;
}
static void out_close(struct prn *p)
{
    if (p->lz && !p->on)                /* nie geschrieben: nichts anlegen */
        p->lz = 0;
    if (p->fh == 0xFFFF && !p->lz)
        return;
    flush(p);
    if (p->fh != 0xFFFF && f_shut(p->fh))       /* Platte voll zeigt sich */
        p->err = 1;                             /* manchmal erst hier    */
    p->fh = 0xFFFF;
}

/* Abbruchroutine des Programms: 0 = abbrechen */
static int ask_abort(struct prn *p)
{
    WORD w[2];
    if (!p->abortp)
        return 1;
    w[0] = p->dc;
    w[1] = 0;
    return (short)call16f((void FAR *)p->abortp, cur_task >= 0 ? wt[cur_task].hinst : gui_ds,
                          2, w) != 0;
}

/* ---- Druckmodul (Druck-DDI) --------------------------------------- */
static struct pdi_req __far rq;
static struct pdi_job __far jb;

static void work_free(struct prn *p)
{
    if (p->wsel) {
        seg_del(p->wsel);
        p->wsel = 0;
    }
}
/* Befehl an das Modul des Auftrags; die Ausgabe landet in ob. rq.y/n/
   bpr/planes/row bzw. esc/in/inlen setzt der Aufrufer vorher -> 0 */
static short pcall(struct prn *p, WORD cmd)
{
    struct pdev __far *d = &pdv[p->jdev];
    short r;
    if (!d->fn || !ob) {
        p->err = 1;
        return -1;
    }
    ob_take(p);
    if (OBUF - p->on < PDI_OUTMIN)
        flush(p);
    jb.size = sizeof(jb);
    jb.dpi = p->s.dpi;
    jb.paper = p->s.paper;
    jb.orient = p->s.orient;
    jb.copies = p->s.copies;
    jb.color = p->color;
    jb.pw = p->pw; jb.ph = p->ph;
    jb.ox = p->ox; jb.oy = p->oy;
    jb.w = p->w; jb.h = p->h;
    if (jb.orient == 2 && (d->caps & PDC_PORTRAIT)) {   /* page_rot       */
        jb.orient = 1;
        jb.pw = p->ph; jb.ph = p->pw;
        jb.ox = p->oy; jb.oy = p->ox;
        jb.w = p->h; jb.h = p->w;
    }
    jb.port = p->ctld;
    fstrncpy(jb.title, p->title, sizeof(jb.title));
    rq.cmd = cmd;
    rq.size = sizeof(rq);
    rq.dev = d->dev;
    rq.rc = 0;
    rq.work = p->wsel ? MKFP(p->wsel, 0) : 0;
    rq.job = &jb;
    rq.out = ob + p->on;
    rq.outmax = OBUF - p->on;
    rq.outn = 0;
    while ((r = d->fn(&rq)) == PDI_MORE && (cmd == PDI_ROWS || cmd == PDI_ENDPAGE)) {
        if (rq.outn <= OBUF - p->on)            /* Puffer voll: weg damit */
            p->on += rq.outn;
        flush(p);
        if (p->err)
            return -1;
        rq.out = ob;
        rq.outmax = OBUF;
        rq.outn = 0;
    }
    if (rq.outn <= OBUF - p->on)
        p->on += rq.outn;
    if (p->on >= OBUF - PDI_OUTMIN)
        flush(p);
    if (r != PDI_OK) {
        if (cmd != PDI_ESCAPE || r != PDI_ERR_CMD) {
            glogfn("Drucken: Druckmodul meldet ", (cmd << 8) | r);
            p->err = 1;
        }
        return -1;
    }
    return 0;
}

/* Zeilen r0 .. r0 + nr - 1 der hochkant gedrehten Querseite nach b (je
   Ebene nr Zeilen zu n Byte, 1 = Punkt): Spalte x der Seite wird Zeile
   w - 1 - x, die Seite liest sich also vom rechten Blattrand her - wie
   beim PostScript-Drucker. Leere Bytes kosten fast nichts. */
static int rot_rows(struct prn *p, BYTE FAR *b, WORD r0, WORD nr, WORD n)
{
    WORD y, x, k, pitch, pl, lo = p->w - r0 - nr, hi = p->w - r0;
    BYTE FAR *q;
    BYTE v, m;
    fmemset(b, 0, nr * n * (p->color ? 3 : 1));
    for (y = 0; y < p->h; y++) {
        const BYTE FAR *r = 0;
        m = (BYTE)(0x80 >> (y & 7));
        if (p->color)
            gdi_rowcmy(p->bm, y, lo, hi, rb, rb2, rb3);
        else if ((r = gdi_bmrow(p->bm, y, &pitch)) == 0)
            return 0;
        q = b + (y >> 3);
        for (pl = 0; pl < (p->color ? 3 : 1); pl++, q += nr * n) {
            const BYTE FAR *s = pl == 0 ? rb : pl == 1 ? rb2 : rb3;
            for (k = lo >> 3; k <= (hi - 1) >> 3; k++) {
                v = r ? (BYTE)~r[k] : s[k];
                for (x = k << 3; v; v <<= 1, x++)
                    if ((v & 0x80) && x >= lo && x < hi)
                        q[(hi - 1 - x) * n] |= m;
            }
        }
    }
    return 1;
}
static int page_rot(struct prn *p)
{
    WORD y, nr, i, k, n = (p->h + 7) >> 3, np = p->color ? 3 : 1, sz, sel = 0;
    int ok = 0;
    BYTE FAR *b;
    for (sz = 60000U; sz >= 7500 && (sel = seg_new(sz)) == 0; sz >>= 1)
        ;
    if (!sel) {
        glogfn("Drucken: kein Speicher zum Drehen ", n);
        p->err = 1;
        return 0;
    }
    b = (BYTE FAR *)MKFP(sel, 0);
    nr = sz / (n * np);
    for (y = 0; y < p->w; y += k) {
        k = p->w - y < nr ? p->w - y : nr;
        if (!rot_rows(p, b, y, k, n))
            goto out;
        for (i = 0; i < k; i++) {
            rq.y = y + i;
            rq.n = 1;
            rq.bpr = n;
            rq.planes = np;
            rq.row[0] = b + i * n;
            rq.row[1] = b + (k + i) * n;
            rq.row[2] = b + (2 * k + i) * n;
            rq.row[3] = 0;
            if (pcall(p, PDI_ROWS))
                goto out;
            if ((i & 63) == 63 && !ask_abort(p))
                goto out;
            if (p->err)
                goto out;
        }
        flush(p);
        if (!ask_abort(p))
            goto out;
    }
    ok = 1;
out:
    seg_del(sel);
    return ok;
}

/* Seite ausgeben: Zeile fuer Zeile an das Modul, 1 = Punkt (die Bitmap
   hat hell = 1); farbig drei Ebenen C, M, Y */
static int page_out(struct prn *p)
{
    WORD y, pitch, n, k, am;
    BYTE m;
    if (p->ic || !p->doc)
        return 0;
    if (pcall(p, PDI_PAGE))
        return 0;
    n = (p->w + 7) >> 3;
    m = (BYTE)(0xFF << ((8 - (p->w & 7)) & 7));
    am = p->color && !p->ps ? 63 : 127;         /* Abbruch fragen         */
    if (p->s.orient == 2 && (DCAPS(p->jdev) & PDC_PORTRAIT)) {
        if (!page_rot(p))
            return 0;
    } else
    for (y = 0; y < p->h; y++) {
        if (p->color)
            gdi_rowcmy(p->bm, y, 0, p->w, rb, rb2, rb3);
        else {
            const BYTE FAR *r = gdi_bmrow(p->bm, y, &pitch);
            if (!r)
                break;
            for (k = 0; k < n; k++)
                rb[k] = (BYTE)~r[k];
            rb[n - 1] &= m;
        }
        rq.y = y;
        rq.n = 1;
        rq.bpr = n;
        rq.planes = p->color ? 3 : 1;
        rq.row[0] = rb;
        rq.row[1] = rb2;
        rq.row[2] = rb3;
        rq.row[3] = 0;
        if (pcall(p, PDI_ROWS))
            return 0;
        if ((y & am) == am) {
            flush(p);
            if (!ask_abort(p))
                return 0;
        }
        if (p->err)
            return 0;
    }
    if (pcall(p, PDI_ENDPAGE))
        return 0;
    flush(p);
    p->npage++;
    return !p->err;
}

/* ---- Auftrag und Seiten -------------------------------------------- */
static short doc_start(struct prn *p, LPCSTR o)
{
    if (p && p->ic)                             /* Auskunft: nur Antwort  */
        return 1;
    if (!p)
        return -1;
    if (p->doc)
        return 1;
    if (!out_open(p, o)) {
        glogfn("Drucken: Ausgabe nicht zu oeffnen, Fehler ", p->fh);
        return -1;
    }
    p->jdev = (BYTE)p->s.dev;
    ob_need();
    work_free(p);
    if (pdv[p->jdev].work && (p->wsel = seg_new(pdv[p->jdev].work)) != 0)
        fmemset(MKFP(p->wsel, 0), 0, pdv[p->jdev].work);
    if (!ob || (pdv[p->jdev].work && !p->wsel)) {
        glogfn("Drucken: kein Speicher fuer den Auftrag ", pdv[p->jdev].work);
        out_close(p);
        work_free(p);
        return -1;
    }
    p->doc = 1;
    p->sp = 1;
    p->npage = 0;
    pcall(p, PDI_START);
    page_clear(p);
    p->fresh = 1;
    return 1;
}
static short page_end(struct prn *p)
{
    short r, n;
    if (!p || !p->doc)
        return -1;
    /* Kopien: kann der Drucker sie nicht selbst, die Seite wiederholen  */
    n = (DCAPS(p->jdev) & PDC_COPIES) || p->s.copies < 1 ? 1 : p->s.copies;
    do
        r = page_out(p) ? 1 : -1;
    while (r > 0 && --n);
    p->page = 0;
    if (r < 0)
        return p->err ? -1 : -2;                /* SP_ERROR, SP_APPABORT */
    return 1;
}
/* ohne laufenden Auftrag melden EndDoc/AbortDoc wie Windows 3.1 Erfolg */
static short doc_end(struct prn *p)
{
    if (!p)
        return -1;
    if (!p->doc)
        return 1;
    pcall(p, PDI_END);
    out_close(p);
    work_free(p);
    if (p->spool) {
        spool_done(p);
        p->spool = 0;
    }
    p->title[0] = 0;
    p->doc = 0;
    p->page = 0;
    return p->err ? -1 : 1;
}
static short doc_abort(struct prn *p)
{
    if (!p)
        return -1;
    if (!p->doc)
        return 1;
    if (p->lz && !p->npage) {                   /* nichts ausgegeben:    */
        p->lz = 0;                              /* Datei nicht anlegen   */
        p->on = 0;
    }
    pcall(p, PDI_ABORT);
    out_close(p);
    work_free(p);
    if (p->spool) {                             /* nichts drucken        */
        DeleteFile(p->spf);
        p->spool = 0;
    }
    p->doc = 0;
    p->page = 0;
    return 1;
}

/* DOCINFO (3.1): Groesse, Dokumentname, Ausgabe */
short API StartDoc(HDC h, const void FAR *di)
{
    LPCSTR o = 0, t;
    struct prn *p = pdc(h);
    if (di && *(const short FAR *)di >= 10)
        o = *(LPCSTR const FAR *)((const BYTE FAR *)di + 6);
    if (p && !p->doc && di && *(const short FAR *)di >= 6 &&
        (t = *(LPCSTR const FAR *)((const BYTE FAR *)di + 2)) != 0)
        fstrncpy(p->title, t, sizeof(p->title));
    if (p && p->doc)                            /* schon offen: 0        */
        return 0;
    return doc_start(p, o);
}
/* Windows 3.1 (R_PRN): StartPage ohne Auftrag 1, EndPage ohne StartPage
   davor -1 (NEWFRAME dagegen geht immer) */
short API StartPage(HDC h)
{
    struct prn *p = pdc(h);
    if (!p)
        return -1;
    if (!p->doc)
        return 1;
    if (!p->page)
        page_clear(p);
    p->fresh = 0;
    p->sp = 1;
    return 1;
}
short API EndPage(HDC h)
{
    struct prn *p = pdc(h);
    if (p && p->doc && !p->sp)
        return -1;
    if (p)
        p->sp = 0;
    return page_end(p);
}
short API EndDoc(HDC h) { return doc_end(pdc(h)); }

/* ---- Auftraege ohne Drucker-DC: OpenJob ... CloseJob und SpoolFile wie
   im Spooler von Windows 3.x. Das Programm liefert fertige Druckerdaten
   (WordPerfect 6.0 druckt mit eigenem Prozess in eine Datei und reicht
   sie mit SpoolFile weiter). Ein Auftrag belegt einen Platz in pr[], dc
   ist dort JOB_DC (kein gueltiger DC); der Griff ist Platz + 1. */
#define JOB_DC  1
#define SP_ERR  (-1)
static struct prn *job_ptr(short j)
{
    return j > 0 && j <= NPR && pr[j - 1].dc == JOB_DC ? &pr[j - 1] : 0;
}
short API OpenJob(LPCSTR port, LPCSTR doc, HDC h)
{
    short i, k;
    struct prn *p;
    (void)h;
    for (i = 0; i < NPR && pr[i].dc; i++)
        ;
    if (i == NPR || !port || !port[0] || !ob_need())
        return SP_ERR;
    p = &pr[i];
    fmemset(p, 0, sizeof(*p));
    p->fh = 0xFFFF;
    p->task = (BYTE)(own_task() + 1);
    fstrncpy(p->out, port, sizeof(p->out));
    k = fstrlen(p->out);
    if (p->out[k - 1] == ':')                   /* LPT1: -> LPT1         */
        p->out[--k] = 0;
    if (doc)
        fstrncpy(p->title, doc, sizeof(p->title));
    if (!(is_port(p->out) && spool_open(p, p->out)))
        p->fh = f_own(_lcreat(p->out, 0));
    if (p->fh == 0xFFFF)
        return SP_ERR;
    p->dc = JOB_DC;
    return i + 1;
}
short API WriteSpool(short j, LPCSTR d, WORD n)
{
    struct prn *p = job_ptr(j);
    if (!p || p->err)
        return SP_ERR;
    if (n && _lwrite(p->fh, d, n) != n) {
        p->err = 1;
        return SP_ERR;
    }
    return n;
}
short API StartSpoolPage(short j) { return job_ptr(j) ? 1 : SP_ERR; }
short API EndSpoolPage(short j) { return job_ptr(j) ? 1 : SP_ERR; }
short API CloseJob(short j)
{
    struct prn *p = job_ptr(j);
    if (!p)
        return SP_ERR;
    out_close(p);
    if (p->spool)
        spool_done(p);
    p->dc = 0;
    return p->err ? SP_ERR : 1;
}
short API DeleteJob(short j, WORD f)
{
    struct prn *p = job_ptr(j);
    (void)f;
    if (!p)
        return SP_ERR;
    out_close(p);
    if (p->spool)
        DeleteFile(p->spf);
    p->dc = 0;
    return 1;
}
/* Datei mit Druckerdaten in die Warteschlange (kopiert) */
short API SpoolFile(LPCSTR prn, LPCSTR port, LPCSTR doc, LPCSTR file)
{
    WORD f, n;
    short j;
    (void)prn;
    f = file ? _lopen(file, 0) : 0xFFFF;
    if (f == 0xFFFF)
        return SP_ERR;
    if ((j = OpenJob(port, doc, 0)) > 0) {
        ob_take(job_ptr(j));
        while ((n = _lread(f, ob, OBUF)) != 0 && n != 0xFFFF)
            if (WriteSpool(j, (LPCSTR)ob, n) != (short)n)
                break;
        if (n) {
            DeleteJob(j, 0);
            j = SP_ERR;
        } else
            j = CloseJob(j) > 0 ? j : SP_ERR;
    }
    f_shut(f);
    return j;
}
short API AbortDoc(HDC h) { return doc_abort(pdc(h)); }
short API SetAbortProc(HDC h, DWORD proc)
{
    struct prn *p = pdc(h);
    if (p)
        p->abortp = proc;
    return 1;
}
HDC API ResetDC(HDC h, const void FAR *dm)
{
    struct prn *p = pdc(h);
    if (p) {                                    /* auf der Seite: 0      */
        struct pset n = p->s;
        dm_take(&n, (const BYTE FAR *)dm);
        if ((p->page && !p->fresh) || !page_set(p, &n))
            return 0;
    }
    return h;
}
/* Programm t ist zu Ende: offene Auftraege verwerfen, Druckerkontexte
   samt Seite (gehoert seinem Speicher) weg */
void prn_task_end(int t)
{
    short i;
    for (i = 0; i < NPR; i++)
        if (pr[i].dc && pr[i].task == (BYTE)(t + 1)) {
            if (pr[i].dc == JOB_DC)
                DeleteJob(i + 1, 0);
            else
                DeleteDC(pr[i].dc);
        }
}

/* Escape-Nummern (Windows 3.1) */
#define NEWFRAME          1
#define ABORTDOC          2
#define NEXTBAND          3
#define SETCOLORTABLE     4
#define GETCOLORTABLE     5
#define FLUSHOUTPUT       6
#define DRAFTMODE         7
#define QUERYESCSUPPORT   8
#define SETABORTPROC      9
#define STARTDOC          10
#define ENDDOC            11
#define GETPHYSPAGESIZE   12
#define GETPRINTINGOFFSET 13
#define GETSCALINGFACTOR  14
#define SETCOPYCOUNT      17
#define SELECTPAPERSOURCE 18
#define PASSTHROUGH       19
#define GETTECHNOLOGY     20
#define SETLINECAP        21
#define SETLINEJOIN       22
#define SETMITERLIMIT     23
#define BANDINFO          24
#define GETVECTORPENSIZE  26
#define GETVECTORBRUSHSIZE 27
#define ENABLEDUPLEX      28
#define GETSETPAPERBINS   29
#define GETSETPRINTORIENT 30
#define ENUMPAPERBINS     31
#define SETDIBSCALING     32
#define ENUMPAPERMETRICS  34
#define GETSETPAPERMETRICS 35
#define EPSPRINTING       33
#define POSTSCRIPT_DATA   37
#define POSTSCRIPT_IGNORE 38
#define POSTSCRIPT_PASSTHROUGH 4115

short API Escape(HDC h, short e, short n, LPCSTR in, LPVOID out)
{
    struct prn *p = pdc(h);
    POINT FAR *pt = (POINT FAR *)out;
    if (!p) {                                   /* Metadatei: aufzeichnen */
        short r = gx_escape(h, e, n, in);
        /* Bildschirm: QUERYESCSUPPORT kennt nur sich selbst (R_PRN) */
        if (r < 0 && e == QUERYESCSUPPORT && in && *(const short FAR *)in == QUERYESCSUPPORT)
            return 1;
        return r < 0 ? 0 : r;
    }
    switch (e) {
    case QUERYESCSUPPORT:
        switch (in ? *(const short FAR *)in : 0) {
        case NEWFRAME: case ABORTDOC: case NEXTBAND: case FLUSHOUTPUT: case DRAFTMODE:
        case QUERYESCSUPPORT: case SETABORTPROC: case STARTDOC: case ENDDOC:
        case GETPHYSPAGESIZE: case GETPRINTINGOFFSET: case GETSCALINGFACTOR:
        case SETCOPYCOUNT: case PASSTHROUGH: case GETTECHNOLOGY:
        case GETSETPRINTORIENT: case BANDINFO:
            return 1;
        case EPSPRINTING: case POSTSCRIPT_DATA: case POSTSCRIPT_IGNORE:
        case POSTSCRIPT_PASSTHROUGH:
            return p->ps;
        }
        return 0;
    case STARTDOC:                              /* in = Dokumentname     */
        if (in && !p->doc)
            fstrncpy(p->title, in, n > 0 && n < (short)sizeof(p->title) ? n + 1 : sizeof(p->title));
        return doc_start(p, 0);
    case NEWFRAME: {
        short r = page_end(p);
        if (r > 0) {
            page_clear(p);
            p->fresh = 1;
        }
        return r;
    }
    case NEXTBAND: {
        RECT FAR *r = (RECT FAR *)out;
        if (!p->doc || !r)
            return -1;
        if (!p->band) {                         /* ein Band: die Seite   */
            if (!p->page)
                page_clear(p);
            p->band = 1;
            r->left = r->top = 0;
            r->right = p->w;
            r->bottom = p->h;
            return 1;
        }
        r->left = r->top = r->right = r->bottom = 0;
        {
            short k = page_end(p);
            if (k < 0)
                return k;
        }
        page_clear(p);
        p->page = 0;
        return 1;
    }
    case BANDINFO:
        if (out) {                              /* Grafik und Text       */
            WORD FAR *b = (WORD FAR *)out;
            b[0] = 1; b[1] = 1;
            b[2] = b[3] = 0; b[4] = p->w; b[5] = p->h;
        }
        return 1;
    case ENDDOC:
        return doc_end(p);
    case ABORTDOC:
        return doc_abort(p);
    case SETABORTPROC:
        p->abortp = (DWORD)(void FAR *)in;     /* in = die Routine      */
        return 1;
    case FLUSHOUTPUT:
    case DRAFTMODE:
        return 1;
    case GETPHYSPAGESIZE:
        if (pt) { pt->x = p->pw; pt->y = p->ph; }
        return 1;
    case GETPRINTINGOFFSET:
        if (pt) { pt->x = p->ox; pt->y = p->oy; }
        return 1;
    case GETSCALINGFACTOR:
        if (pt) pt->x = pt->y = 0;
        return 1;
    case SETCOPYCOUNT:
        if (in) {
            short c = *(const short FAR *)in;
            if (c < 1)
                return 0;
            p->s.copies = c > 99 ? 99 : c;
        }
        if (out)
            *(short FAR *)out = p->s.copies;
        return 1;
    case POSTSCRIPT_DATA:
    case POSTSCRIPT_PASSTHROUGH:
        if (!p->ps)
            return 0;
        /* weiter */
    case PASSTHROUGH:
        if (!in || !p->doc)
            return -1;
        if (p->ps && !p->page)                  /* in die Seite          */
            page_clear(p);
        rq.esc = e;
        rq.inlen = *(const WORD FAR *)in;
        rq.in = in + 2;
        if (pcall(p, PDI_ESCAPE) || rq.rc != PDIR_RAW)
            return p->err ? -1 : 0;
        put(p, (const BYTE FAR *)in + 2, *(const WORD FAR *)in);
        return *(const WORD FAR *)in;
    case EPSPRINTING:
    case POSTSCRIPT_IGNORE:
        return p->ps;
    case GETTECHNOLOGY:
        if (out)
            fstrcpy((LPSTR)out, pdv[p->s.dev].tech);
        return 1;
    case GETSETPRINTORIENT:
        if (in && (!p->page || p->fresh)) {
            short o = *(const short FAR *)in;
            if (o == 1 || o == 2) {
                short a = p->s.orient;
                struct pset n = p->s;
                n.orient = o;
                page_set(p, &n);
                return a;
            }
        }
        return p->s.orient;
    }
    return 0;
}

/* ---- Druckdialoge (COMMDLG) ---------------------------------------- */
/* PRINTDLG (Win16): Groesse 0, Besitzer 4, hDevMode 6, hDevNames 8, hDC 10,
   Flags 12, Von 16, Bis 18, Min 20, Max 22, Exemplare 24, hInstance 26,
   lCustData 28, PrintHook 32, SetupHook 36, PrintTemplate 40, SetupTemplate
   44, hPrintTemplate 48, hSetupTemplate 50 */
#define PD_SELECTION        0x00000001UL
#define PD_PAGENUMS         0x00000002UL
#define PD_NOSELECTION      0x00000004UL
#define PD_NOPAGENUMS       0x00000008UL
#define PD_COLLATE          0x00000010UL
#define PD_PRINTTOFILE      0x00000020UL
#define PD_PRINTSETUP       0x00000040UL
#define PD_NOWARNING        0x00000080UL
#define PD_RETURNDC         0x00000100UL
#define PD_RETURNIC         0x00000200UL
#define PD_RETURNDEFAULT    0x00000400UL
#define PD_SHOWHELP         0x00000800UL
#define PD_ENABLEPRINTHOOK  0x00001000UL
#define PD_ENABLESETUPHOOK  0x00002000UL
#define PD_ENABLEPRINTTEMPLATE 0x00004000UL
#define PD_ENABLESETUPTEMPLATE 0x00008000UL
#define PD_ENABLEPRINTTEMPLATEHANDLE 0x00010000UL
#define PD_ENABLESETUPTEMPLATEHANDLE 0x00020000UL
#define PD_USEDEVMODECOPIES 0x00040000UL
#define PD_DISABLEPRINTTOFILE 0x00080000UL
#define PD_HIDEPRINTTOFILE  0x00100000UL

#define ID_PRN   0x440          /* stc1 Druckername                      */
#define ID_ALL   0x420          /* rad1                                  */
#define ID_SEL   0x421
#define ID_PAGES 0x422
#define ID_FROM  0x480          /* edt1                                  */
#define ID_TO    0x481
#define ID_COPY  0x482
#define ID_QUAL  0x470          /* cmb1                                  */
#define ID_FILE  0x410          /* chx1                                  */
#define ID_COLL  0x411
#define ID_SETUP 0x400          /* psh1                                  */
#define ID_HELP  0x040E         /* pshHelp                               */
#define ID_DEF   0x420          /* Einrichten: rad1 Standarddrucker      */
#define ID_SPEC  0x421
#define ID_DEFN  0x440          /* stc1                                  */
#define ID_PRNS  0x470          /* cmb1                                  */
#define ID_HOCH  0x422          /* rad3                                  */
#define ID_QUER  0x423          /* rad4                                  */
#define ID_PAPER 0x471          /* cmb2                                  */
#define ID_SRC   0x472          /* cmb3                                  */
#define CB_ADDSTRING   0x0403
#define CB_GETCURSEL   0x0407
#define CB_RESETCONTENT 0x040B
#define CB_SETCURSEL   0x040E
#define IDOK 1
#define IDCANCEL 2
#define WM_INITDIALOG  0x0110
#define WM_COMMAND     0x0111

extern const unsigned char __far dlg_PRINT[], dlg_PRINT_SETUP[];
static struct {                 /* Stand des Dialogs (commdlg.c st_use)  */
    BYTE FAR *p;                /* PRINTDLG                              */
    struct pset s;              /* Einstellungen im Dialog               */
    DWORD hook;
    WORD  inst;
    BYTE  init;                 /* WM_INITDIALOG laeuft (EN_CHANGE nicht werten) */
} pg;
#define pd    pg.p
#define ds    pg.s
#define dhook pg.hook
#define dinst pg.inst
#define pinit pg.init
static struct stk spg = { &pg, sizeof(pg), 0, 0, 0 };

static void prn_text(LPSTR b, short dev)
{
    char q[8];
    if (dev == ds.dev)
        fstrncpy(q, ds.prt, sizeof(q));
    else if (dev == defdev)
        fstrncpy(q, defs.prt, sizeof(q));
    else
        dev_port(dev, q);
    fstrcpy(b, pdv[dev].name);
    fstrcat_(b, " an \0\0");
    fstrcat_(b, q);
}

/* Papierliste eines Geraets in den Einrichten-Dialog */
static void pap_fill(HWND d, short dev, short id)
{
    WORD i;
    SendDlgItemMessage(d, ID_PAPER, CB_RESETCONTENT, 0, 0);
    for (i = 0; i < npap(dev); i++)
        SendDlgItemMessage(d, ID_PAPER, CB_ADDSTRING, 0, (DWORD)pap_name(i));
    SendDlgItemMessage(d, ID_PAPER, CB_SETCURSEL, pap_ix(dev, id), 0);
}
/* gewaehlter Drucker im Einrichten-Dialog */
static short setup_dev(HWND d)
{
    short v = (short)SendDlgItemMessage(d, ID_PRNS, CB_GETCURSEL, 0, 0);
    return IsDlgButtonChecked(d, ID_SPEC) && v >= 0 && v < pdv_n ? v : defdev;
}
static short setup_pap(HWND d)
{
    WORD i = (WORD)SendDlgItemMessage(d, ID_PAPER, CB_GETCURSEL, 0, 0);
    return pap[i < 3 ? i : 0].id;
}
/* Aufloesungen des Druckers in den Drucken-Dialog */
static void qual_fill(HWND d)
{
    WORD i, k = 0;
    SendDlgItemMessage(d, ID_QUAL, CB_RESETCONTENT, 0, 0);
    for (i = 0; pdv[ds.dev].res[i]; i++) {
        numtxt(tmp, pdv[ds.dev].res[i]);
        fstrcat_(tmp, " dpi");
        SendDlgItemMessage(d, ID_QUAL, CB_ADDSTRING, 0, (DWORD)(LPSTR)tmp);
        if (pdv[ds.dev].res[i] == (WORD)ds.dpi)
            k = i;
    }
    SendDlgItemMessage(d, ID_QUAL, CB_SETCURSEL, k, 0);
}

static BOOL FAR setup_proc(HWND d, WORD m, WORD wp, DWORD lp);
static BOOL setup_pr(HWND d, WORD m, WORD wp, DWORD lp)
{
    if (cd_hook(dhook, dinst, d, m, wp, lp, (IDLGPROC)setup_proc))
        return cd_ret;
    if (!st_use(&spg, d))
        return 0;
    switch (m) {
    case WM_INITDIALOG: {
        short i;
        tmp[0] = '(';
        prn_text(tmp + 1, defdev);
        fstrcat_(tmp, ")");
        SetDlgItemText(d, ID_DEFN, tmp);
        for (i = 0; i < pdv_n; i++) {           /* Druckerwahl          */
            prn_text(tmp, i);
            SendDlgItemMessage(d, ID_PRNS, CB_ADDSTRING, 0, (DWORD)(LPSTR)tmp);
        }
        SendDlgItemMessage(d, ID_PRNS, CB_SETCURSEL, ds.dev, 0);
        CheckRadioButton(d, ID_DEF, ID_SPEC, ds.dev == defdev ? ID_DEF : ID_SPEC);
        CheckRadioButton(d, ID_HOCH, ID_QUER, ds.orient == 2 ? ID_QUER : ID_HOCH);
        pap_fill(d, ds.dev, ds.paper);
        SendDlgItemMessage(d, ID_SRC, CB_ADDSTRING, 0, (DWORD)(LPSTR)"Automatisch");
        SendDlgItemMessage(d, ID_SRC, CB_SETCURSEL, 0, 0);
        EnableWindow(GetDlgItem(d, ID_SETUP), 0);
        return 1;
    }
    case WM_COMMAND:
        switch (wp) {
        case ID_PRNS:                           /* CBN_SELCHANGE         */
            if (HIWORD(lp) == 1) {
                CheckRadioButton(d, ID_DEF, ID_SPEC, ID_SPEC);
                pap_fill(d, setup_dev(d), setup_pap(d));
            }
            return 0;
        case ID_DEF:                            /* RADIOBUTTON (nicht    */
        case ID_SPEC:                           /* AUTO): selbst setzen  */
            CheckRadioButton(d, ID_DEF, ID_SPEC, wp);
            if (wp == ID_DEF)
                SendDlgItemMessage(d, ID_PRNS, CB_SETCURSEL, defdev, 0);
            pap_fill(d, setup_dev(d), setup_pap(d));
            return 1;
        case ID_HOCH:
        case ID_QUER:
            CheckRadioButton(d, ID_HOCH, ID_QUER, wp);
            return 1;
        case IDOK: {
            short v = setup_dev(d);
            if (v != ds.dev) {                  /* anderer Drucker: seine */
                struct pset n;                  /* Aufloesung, Anschluss  */
                set_load(&n, v);
                if (v == defdev)
                    fstrncpy(n.prt, defs.prt, sizeof(n.prt));
                ds.dev = v;
                ds.dpi = n.dpi;
                ds.color = n.color;
                fstrncpy(ds.prt, n.prt, sizeof(ds.prt));
            }
            ds.orient = IsDlgButtonChecked(d, ID_QUER) ? 2 : 1;
            ds.paper = pap[pap_ix(ds.dev, setup_pap(d))].id;
            EndDialog(d, 1);
            return 1;
        }
        case IDCANCEL:
            EndDialog(d, 0);
            return 1;
        }
    }
    return 0;
}

static BOOL FAR setup_proc(HWND d, WORD m, WORD wp, DWORD lp)
{
    HWND alt = spg.cur;
    BOOL r;
    if (!st_use(&spg, d))
        return 0;
    r = setup_pr(d, m, wp, lp);
    if (alt != d)
        st_use(&spg, alt);
    return r;
}
static BOOL FAR print_proc(HWND d, WORD m, WORD wp, DWORD lp);
/* Dialog zur PRINTDLG p fahren, Einstellungen in v; setup: Einrichten (auch
   aus dem Drucken-Dialog) -> 1 = OK, 0 = Abbrechen, -1 = ging nicht auf */
static short pg_run(BYTE FAR *p, struct pset FAR *v, HWND owner, int setup)
{
    DWORD fl = *(DWORD FAR *)(p + 12);
    WORD hinst = *(WORD FAR *)(p + 26), sel;
    const BYTE FAR *tpl;
    HWND d;
    short r;
    if (!st_new(&spg))
        return -1;
    pd = p;
    ds = *v;
    dinst = hinst;
    pinit = 0;
    if (setup) {
        dhook = (fl & PD_ENABLESETUPHOOK) ? *(DWORD FAR *)(p + 36) : 0;
        tpl = cd_tpl(fl, PD_ENABLESETUPTEMPLATE, PD_ENABLESETUPTEMPLATEHANDLE,
                     (fl & PD_ENABLESETUPTEMPLATEHANDLE) ? *(WORD FAR *)(p + 50) : hinst,
                     *(LPCSTR FAR *)(p + 44), dlg_PRINT_SETUP, &sel);
        d = dlg_tpl(tpl, tpl == dlg_PRINT_SETUP ? 0 : hinst, owner, (IDLGPROC)setup_proc,
                    (DWORD)p);
    } else {
        dhook = (fl & PD_ENABLEPRINTHOOK) ? *(DWORD FAR *)(p + 32) : 0;
        tpl = cd_tpl(fl, PD_ENABLEPRINTTEMPLATE, PD_ENABLEPRINTTEMPLATEHANDLE,
                     (fl & PD_ENABLEPRINTTEMPLATEHANDLE) ? *(WORD FAR *)(p + 48) : hinst,
                     *(LPCSTR FAR *)(p + 40), dlg_PRINT, &sel);
        d = dlg_tpl(tpl, tpl == dlg_PRINT ? 0 : hinst, owner, (IDLGPROC)print_proc,
                    (DWORD)p);           /* lParam von WM_INITDIALOG: Struktur */
    }
    if (sel)
        seg_del(sel);
    if (!d) {
        st_end(&spg, ST_PEND);
        cderr = 2;                              /* CDERR_INITIALIZATION  */
        return -1;
    }
    r = dlg_run(d, owner) == 1;
    if (st_use(&spg, d))
        *v = ds;
    st_end(&spg, d);
    return r;
}

/* Eingabe abgelehnt */
static BOOL pr_nein(HWND d, short id, LPCSTR t)
{
    MessageBox(d, t, "Drucken", 0x30);
    st_use(&spg, d);
    SetFocus(GetDlgItem(d, id));
    return 1;
}
static BOOL print_pr(HWND d, WORD m, WORD wp, DWORD lp)
{
    DWORD fl;
    if (cd_hook(dhook, dinst, d, m, wp, lp, (IDLGPROC)print_proc))
        return cd_ret;
    if (!st_use(&spg, d))
        return 0;
    fl = *(DWORD FAR *)(pd + 12);
    switch (m) {
    case WM_INITDIALOG:
        pinit = 1;
        prn_text(tmp, ds.dev);
        SetDlgItemText(d, ID_PRN, tmp);
        CheckRadioButton(d, ID_ALL, ID_PAGES,
                         (fl & PD_PAGENUMS) ? ID_PAGES : (fl & PD_SELECTION) ? ID_SEL : ID_ALL);
        if (fl & PD_NOSELECTION)
            EnableWindow(GetDlgItem(d, ID_SEL), 0);
        if (fl & PD_NOPAGENUMS) {
            EnableWindow(GetDlgItem(d, ID_PAGES), 0);
            EnableWindow(GetDlgItem(d, ID_FROM), 0);
            EnableWindow(GetDlgItem(d, ID_TO), 0);
        } else {                                /* FFFFh = keine Angabe   */
            if (*(WORD FAR *)(pd + 16) != 0xFFFF)
                SetDlgItemInt(d, ID_FROM, *(WORD FAR *)(pd + 16), 0);
            if (*(WORD FAR *)(pd + 18) != 0xFFFF)
                SetDlgItemInt(d, ID_TO, *(WORD FAR *)(pd + 18), 0);
        }
        /* Exemplare aus dem DEVMODE, wenn dort mehr als eins steht (R_PR2) */
        SetDlgItemInt(d, ID_COPY, *(WORD FAR *)(pd + 6) && ds.copies > 1 ? ds.copies :
                      *(WORD FAR *)(pd + 24) ? *(WORD FAR *)(pd + 24) : 1, 0);
        qual_fill(d);
        CheckDlgButton(d, ID_FILE, (fl & PD_PRINTTOFILE) ? 1 : 0);
        if (fl & PD_DISABLEPRINTTOFILE)
            EnableWindow(GetDlgItem(d, ID_FILE), 0);
        if (fl & PD_HIDEPRINTTOFILE)
            ShowWindow(GetDlgItem(d, ID_FILE), 0);
        CheckDlgButton(d, ID_COLL, (fl & PD_COLLATE) ? 1 : 0);
        if (!(fl & PD_SHOWHELP))
            ShowWindow(GetDlgItem(d, ID_HELP), 0);
        pinit = 0;
        /* Fokus auf den gewaehlten Knopf: ein RADIOBUTTON meldet sich beim
           Fokus, der erste ("Alles") schaltete sonst die Vorgabe um      */
        {
            HWND f = GetDlgItem(d, (fl & PD_PAGENUMS) ? ID_PAGES : (fl & PD_SELECTION) ? ID_SEL : ID_ALL);
            if (!f)
                return 1;
            SetFocus(f);
        }
        return 0;
    case WM_COMMAND:
        switch (wp) {
        case ID_FROM: case ID_TO:
            if (HIWORD(lp) == 0x0300 && !pinit &&  /* EN_CHANGE: Seiten   */
                GetDlgItem(d, wp) == GetFocus())
                CheckRadioButton(d, ID_ALL, ID_PAGES, ID_PAGES);
            return 0;
        case ID_ALL: case ID_SEL: case ID_PAGES:    /* RADIOBUTTON       */
            CheckRadioButton(d, ID_ALL, ID_PAGES, wp);
            return 1;
        case ID_SETUP: {
            struct pset v = ds;
            short r = pg_run(pd, &v, d, 1);
            st_use(&spg, d);
            if (r == 1) {                       /* anderer Drucker?      */
                ds = v;
                prn_text(tmp, ds.dev);
                SetDlgItemText(d, ID_PRN, tmp);
                qual_fill(d);
            }
            return 1;
        }
        case IDOK: {
            BOOL ok;
            WORD v;
            v = GetDlgItemInt(d, ID_COPY, &ok, 0);
            if (!ok || !v)
                return pr_nein(d, ID_COPY, "Die Zahl der Exemplare ist ung\xFC" "ltig.");
            /* Exemplare macht das Programm (nCopies) oder, wenn es das so
               will, der Drucker (dmCopies) - nie beide */
            if (fl & PD_USEDEVMODECOPIES) {
                ds.copies = v > 99 ? 99 : v;
                v = 1;
            } else
                ds.copies = 1;
            *(WORD FAR *)(pd + 24) = v;
            fl &= ~(PD_SELECTION | PD_PAGENUMS | PD_PRINTTOFILE | PD_COLLATE);
            if (IsDlgButtonChecked(d, ID_SEL))
                fl |= PD_SELECTION;
            else if (IsDlgButtonChecked(d, ID_PAGES)) {
                WORD a = GetDlgItemInt(d, ID_FROM, &ok, 0), b;
                WORD lo = *(WORD FAR *)(pd + 20), hi = *(WORD FAR *)(pd + 22);
                if (!ok || (hi && (a < lo || a > hi)))
                    return pr_nein(d, ID_FROM,
                                   "Die Seitenangabe liegt nicht im g\xFC" "ltigen Bereich.");
                b = GetDlgItemInt(d, ID_TO, &ok, 0);
                if (!ok) b = hi;                /* leer: bis zum Ende    */
                if (hi && (b < lo || b > hi))
                    return pr_nein(d, ID_TO,
                                   "Die Seitenangabe liegt nicht im g\xFC" "ltigen Bereich.");
                *(WORD FAR *)(pd + 16) = a;
                *(WORD FAR *)(pd + 18) = b;
                fl |= PD_PAGENUMS;
            }
            if (IsDlgButtonChecked(d, ID_FILE))
                fl |= PD_PRINTTOFILE;
            if (IsDlgButtonChecked(d, ID_COLL))
                fl |= PD_COLLATE;
            v = (WORD)SendDlgItemMessage(d, ID_QUAL, CB_GETCURSEL, 0, 0);
            if (v < nres(ds.dev))
                ds.dpi = pdv[ds.dev].res[v];
            *(DWORD FAR *)(pd + 12) = fl;
            EndDialog(d, 1);
            return 1;
        }
        case IDCANCEL:
            EndDialog(d, 0);
            return 1;
        }
    }
    return 0;
}

static BOOL FAR print_proc(HWND d, WORD m, WORD wp, DWORD lp)
{
    HWND alt = spg.cur;
    BOOL r;
    if (!st_use(&spg, d))
        return 0;
    r = print_pr(d, m, wp, lp);
    if (alt != d)
        st_use(&spg, alt);
    return r;
}

/* hDevMode/hDevNames des Programms anlegen bzw. fuellen */
static void pd_handles(BYTE FAR *p, const struct pset FAR *s)
{
    WORD hm = *(WORD FAR *)(p + 6), hn = *(WORD FAR *)(p + 8);
    BYTE FAR *b;
    WORD o;
    if (!hm || GlobalSize(hm) < DM_SIZE)
        hm = GlobalAlloc(0x0042, DM_SIZE);
    if (hm && (b = (BYTE FAR *)GlobalLock(hm)) != 0)
        dm_fill(b, s);
    if (!hn || GlobalSize(hn) < 64)
        hn = GlobalAlloc(0x0042, 64);
    if (hn && (b = (BYTE FAR *)GlobalLock(hn)) != 0) {
        /* DEVNAMES: Treiber, Geraet, Ausgabe, Vorgabe; danach die Texte */
        o = 8;
        *(WORD FAR *)b = o;
        fstrcpy((LPSTR)b + o, DRVNAME);
        o += sizeof(DRVNAME);
        *(WORD FAR *)(b + 2) = o;
        fstrcpy((LPSTR)b + o, pdv[s->dev].name);
        o += fstrlen(pdv[s->dev].name) + 1;
        *(WORD FAR *)(b + 4) = o;
        fstrncpy((LPSTR)b + o, s->prt, 16);
        *(WORD FAR *)(b + 6) = s->dev == defdev; /* DN_DEFAULTPRN        */
    }
    *(WORD FAR *)(p + 6) = hm;
    *(WORD FAR *)(p + 8) = hn;
}

BOOL API PrintDlg(BYTE FAR *p)
{
    DWORD fl = *(DWORD FAR *)(p + 12);
    WORD hm = *(WORD FAR *)(p + 6);
    HWND owner = *(WORD FAR *)(p + 4);
    struct pset v;
    short r;
    cderr = 0;
    if (*(DWORD FAR *)p != 52) {
        cderr = 1;                              /* CDERR_STRUCTSIZE      */
        return 0;
    }
    def_load();
    if (pdv_n <= 0) {                           /* kein Druckmodul       */
        cderr = 0x1008;                         /* PDERR_NODEFAULTPRN    */
        return 0;
    }
    if ((fl & PD_RETURNDEFAULT) && (hm || *(WORD FAR *)(p + 8))) {
        cderr = 0x1003;                         /* PDERR_RETDEFFAILURE   */
        *(WORD FAR *)(p + 10) = 0;
        return 0;
    }
    v = defs;
    if (hm && GlobalSize(hm) >= 54)
        dm_take(&v, (const BYTE FAR *)GlobalLock(hm));
    if (v.dev != defdev)                        /* DEVMODE eines anderen */
        dev_port(v.dev, v.prt);
    if (v.copies < 1)
        v.copies = 1;
    if (fl & PD_RETURNDEFAULT)
        r = 1;
    else {
        r = pg_run(p, &v, owner, (fl & PD_PRINTSETUP) != 0);
        if (r == 1 && (fl & PD_PRINTSETUP)) {   /* je Drucker merken     */
            set_save(&v);
            if (v.dev == defdev) {
                defs.orient = v.orient;
                defs.paper = v.paper;
            }
        }
    }
    if (r != 1)
        return 0;
    pd_handles(p, &v);
    fl = *(DWORD FAR *)(p + 12);
    if (fl & (PD_RETURNDC | PD_RETURNIC)) {
        BYTE FAR *b = (BYTE FAR *)GlobalLock(*(WORD FAR *)(p + 6));
        HDC h = prn_new(pdv[v.dev].name, (fl & PD_PRINTTOFILE) ? "FILE:" : (LPCSTR)v.prt, b,
                        (BYTE)((fl & PD_RETURNDC) ? 0 : 1));
        *(WORD FAR *)(p + 10) = h;
        if (!h) {
            cderr = 0x100A;                     /* PDERR_CREATEICFAILURE */
            return 0;
        }
    }
    return 1;
}
BOOL API PrintDlgProc(HWND d, WORD m, WORD wp, DWORD lp) { return print_proc(d, m, wp, lp); }
BOOL API PrintSetupDlgProc(HWND d, WORD m, WORD wp, DWORD lp) { return setup_proc(d, m, wp, lp); }

/* ---- Treiber-Schnittstelle (ATPCL.DRV): DeviceCapabilities ---------- */
/* DC_PAPERS 2, DC_PAPERSIZE 3, DC_MINEXTENT 4, DC_MAXEXTENT 5, DC_BINS 6,
   DC_DUPLEX 7, DC_SIZE 8, DC_EXTRA 9, DC_VERSION 10, DC_DRIVER 11,
   DC_BINNAMES 12, DC_ENUMRESOLUTIONS 13, DC_FILEDEPENDENCIES 14,
   DC_TRUETYPE 15, DC_PAPERNAMES 16, DC_ORIENTATION 17, DC_COPIES 18 */
DWORD API DeviceCapabilities(LPCSTR dev, LPCSTR prt, WORD cap, LPSTR out, const void FAR *dm)
{
    WORD i, n;
    short v;
    (void)prt; (void)dm;
    def_load();
    if (pdv_n <= 0)
        return 0xFFFFFFFFUL;
    v = dev_of(dev);
    if (v < 0)
        v = defdev;
    switch (cap) {
    case 1: return 0x01FFUL;                    /* DC_FIELDS             */
    case 2:
        for (i = 0; out && i < npap(v); i++)
            ((WORD FAR *)out)[i] = pap[i].id;
        return npap(v);
    case 3:
        if (out) {
            POINT FAR *s = (POINT FAR *)out;
            s[0].x = 2100; s[0].y = 2970;       /* 1/10 mm               */
            s[1].x = 2159; s[1].y = 2794;
            if (npap(v) > 2) {
                s[2].x = 2159; s[2].y = 3048;
            }
        }
        return npap(v);
    case 6:
        if (out) ((WORD FAR *)out)[0] = 7;
        return 1;
    case 7: return 0;
    case 8: return DM_SIZE;
    case 9: return 0;
    case 10: return 0x030A;
    case 11: return 0x0100;
    case 12:
        if (out) fstrcpy(out, "Automatisch");
        return 1;
    case 13:
        if (out) {
            DWORD FAR *q = (DWORD FAR *)out;
            for (n = nres(v), i = 0; i < n; i++)
                q[2 * i] = q[2 * i + 1] = pdv[v].res[i];
        }
        return nres(v);
    case 15: return 1;                          /* DCTT_BITMAP           */
    case 16:
        if (out) {
            fstrcpy(out, "A4");
            fstrcpy(out + 64, "Letter");
            if (npap(v) > 2)
                fstrcpy(out + 128, "Endlos 8 1/2 x 12 Zoll");
        }
        return npap(v);
    case 17: return 90;
    case 18: return 99;
    case 4: case 5: case 14:
        return 0;
    }
    return 0xFFFFFFFFUL;                        /* unbekannt: -1 wie HPPCL */
}
/* ExtDeviceMode: DM_UPDATE 1, DM_COPY 2, DM_PROMPT 4, DM_MODIFY 8 */
short API ExtDeviceMode(HWND w, WORD hdrv, BYTE FAR *out, LPCSTR dev, LPCSTR prt,
                        const BYTE FAR *in, LPCSTR prof, WORD mode)
{
    struct pset s;
    short dv;
    (void)hdrv; (void)prt; (void)prof;
    if (!mode)
        return DM_SIZE;
    def_load();
    dv = dev_of(dev);
    if (dv < 0 || dv == defdev)
        s = defs;
    else
        set_load(&s, dv);
    if (mode & 8)
        dm_take(&s, in);
    if (mode & 4) {
        static BYTE fake[52];                   /* PRINTDLG, alles 0     */
        if (pg_run(fake, &s, w, 1) != 1)
            return 2;                           /* IDCANCEL              */
    }
    if ((mode & 2) && out)
        dm_fill(out, &s);
    if (mode & 1) {                             /* je Drucker merken     */
        set_save(&s);
        if (s.dev == defdev) {
            defs.orient = s.orient;
            defs.paper = s.paper;
            defs.dpi = s.dpi;
        }
    }
    return 1;                                   /* IDOK                  */
}
/* DeviceMode (Treiber 3.0): Einrichten-Dialog, Vorgabe merken */
void API DeviceMode(HWND w, WORD hdrv, LPCSTR dev, LPCSTR prt)
{
    ExtDeviceMode(w, hdrv, 0, dev, prt, 0, 0, 4 | 1);
}
