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
 * Modell large mit -zc -zt0 -zdp wie k16x.c (nichts in DGROUP).
 */
#include "gui.h"
#include "ttf.h"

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

#define DEVNAME  "AT-DOS Laserdrucker"
#define NDEV 3
#define DEV_PS 2                /* PostScript-Drucker                    */
static const char __far *const __far devn[NDEV] = { DEVNAME, "AT-DOS Farbdrucker",
                                                    "AT-DOS PostScript-Drucker" };
#define DRVNAME  "ATPCL"

/* ---- Einstellungen (DEVMODE-Teil) ---------------------------------- */
struct pset {
    short orient;               /* 1 hoch, 2 quer                       */
    short paper;                /* 9 A4, 1 Letter                       */
    short dpi;                  /* 75, 150, 300                         */
    short copies;
    short dev;                  /* 0 Laser, 1 Farbe, 2 PostScript (devn) */
    short color;                /* Seite farbig (Farbdrucker immer, PS: Color=1) */
    char  prt[8];               /* Anschluss "LPT1:" (WIN.INI [devices]) */
};
static struct pset defs;        /* Standarddrucker aus der WIN.INI       */
static short defdev;            /* Standarddrucker (devn)                */
static char sec[48];            /* "[AT-DOS Laserdrucker,LPT1]"         */
static char tmp[96];

static void sec_make(short dev, LPCSTR p)
{
    short k;
    fstrcpy(sec, devn[dev]);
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
        for (i = 0; i < NDEV; i++)
            if (!fstricmp(n, devn[i]))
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
/* Einstellungen eines Geraets: Anschluss aus [devices], Rest aus seinem
   Abschnitt [Name,LPTn] wie die Druckertreiber von Windows */
static void dev_port(short dev, LPSTR out)
{
    static char pv[32];
    GetProfileString("devices", devn[dev], DRVNAME ",LPT1:", pv, sizeof(pv));
    port_of(pv, out);
}
static void set_load(struct pset FAR *s, short dev)
{
    dev_port(dev, s->prt);
    sec_make(dev, s->prt);
    s->dev = dev;
    s->orient = GetProfileInt(sec, "Orientation", 1);
    s->paper = GetProfileInt(sec, "PaperSize", 9);
    s->dpi = GetProfileInt(sec, "Resolution", dev == 1 ? 150 : 300);
    s->copies = 1;
    s->color = dev == 1 || (dev == DEV_PS && GetProfileInt(sec, "Color", 0));
    if (s->orient != 2) s->orient = 1;
    if (s->paper != 1) s->paper = 9;
    if (s->dpi != 75 && s->dpi != 150) s->dpi = 300;
}
/* Standarddrucker aus [windows] device=Name,Treiber,Anschluss - bei jedem
   Druck neu gelesen: die Systemsteuerung kann ihn inzwischen umgestellt
   haben (Windows schickt dafuer WM_WININICHANGE) */
static void def_load(void)
{
    short i;
    char p[8];
    GetProfileString("windows", "device", DEVNAME "," DRVNAME ",LPT1:", tmp, sizeof(tmp));
    for (i = 0; tmp[i] && tmp[i] != ','; i++)
        ;
    port_of(tmp + i + (tmp[i] == ','), p);      /* hinter dem Treiber    */
    tmp[i] = 0;
    defdev = dev_of(tmp);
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
    if (s->dev == DEV_PS)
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
    if (s->dev != DEV_PS)                       /* Farbe nur beim PS frei */
        s->color = s->dev == 1;
    else if ((f & 0x800) && *(const WORD FAR *)(dm + 36) >= 62)
        s->color = *(const short FAR *)(dm + 60) == 2;
    else if (od != DEV_PS)
        s->color = 0;
    if ((f & 1) && *(const short FAR *)(dm + 44) >= 1 && *(const short FAR *)(dm + 44) <= 2)
        s->orient = *(const short FAR *)(dm + 44);
    if ((f & 2) && (*(const short FAR *)(dm + 46) == 1 || *(const short FAR *)(dm + 46) == 9))
        s->paper = *(const short FAR *)(dm + 46);
    if ((f & 0x100) && *(const WORD FAR *)(dm + 36) >= 56 && *(const short FAR *)(dm + 54) >= 1 && *(const short FAR *)(dm + 54) <= 99)
        s->copies = *(const short FAR *)(dm + 54);
    if ((f & 0x400) && *(const WORD FAR *)(dm + 36) >= 60) {
        short q = *(const short FAR *)(dm + 58);
        if (q == 75 || q == 150 || q == 300)
            s->dpi = q;
        else if (q == -1 || q == -2)            /* DMRES_DRAFT, LOW      */
            s->dpi = q == -1 ? 75 : 150;
        else if (q == -3 || q == -4)            /* MEDIUM, HIGH          */
            s->dpi = q == -3 ? 150 : 300;
    }
}
static void dm_fill(BYTE FAR *dm, const struct pset FAR *s)
{
    fmemset(dm, 0, DM_SIZE);
    fstrncpy((LPSTR)dm, devn[s->dev], 32);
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
#define OBUF 2048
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
    BYTE  ps, pgh;              /* PostScript; Seitenkopf schon geschrieben */
    BYTE  ctld;                 /* Ausgabe an LPT/COM: Strg+D am Ende    */
    BYTE  spool;                /* Auftrag geht in eine Spooldatei       */
    BYTE  lz;                   /* Datei erst beim ersten Schreiben anlegen (Name in spf) */
    char  port[8];              /* dahin dann (LPT1)                     */
    char  spf[64];              /* Spooldatei                            */
    BYTE  jdev;                 /* Geraet des laufenden Auftrags         */
    short jpap, jori, jcop;     /* was der Drucker zuletzt bekam         */
    BYTE  a85n, a85c;           /* ASCII85: Bytes in a85b, Zeichen in der Zeile */
    BYTE  a85b[4];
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
static BYTE ob[OBUF];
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
    WORD a = p->s.paper == 1 ? 2550 : 2480, b = p->s.paper == 1 ? 3300 : 3508;
    p->pw = (WORD)((DWORD)a * d / 300);
    p->ph = (WORD)((DWORD)b * d / 300);
    if (p->s.orient == 2) {
        WORD t = p->pw; p->pw = p->ph; p->ph = t;
    }
    p->ox = d / 4;
    p->oy = d / 6;
    p->w = p->pw - 2 * p->ox;
    p->h = p->ph - 2 * p->oy;
}

/* Seitenbitmap anlegen (Auskunft: 8x8); scheitert 300 dpi am Speicher,
   dann 150 */
static int page_new(struct prn *p)
{
    HGDIOBJ b;
    for (;;) {
        geom(p);
        b = p->ic ? CreateBitmap(8, 8, 1, 1, 0) :
            p->color ? gdi_pagebm(p->w, p->h) : CreateBitmap(p->w, p->h, 1, 1, 0);
        if (b || p->s.dpi <= 75)
            break;
        p->s.dpi = p->s.dpi == 300 ? 150 : 75;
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
    }
    p->color = (BYTE)p->s.color;
    p->ps = p->s.dev == DEV_PS;
    if (!page_new(p)) {
        p->s = alt;
        p->color = (BYTE)p->s.color;
        p->ps = p->s.dev == DEV_PS;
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
    p->task = (BYTE)(cur_task + 1);
    p->color = (BYTE)p->s.color;
    p->ps = p->s.dev == DEV_PS;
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
void prn_del(HDC h)
{
    struct prn *p = pdc(h);
    if (!p)
        return;
    out_close(p);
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
/* ESC + a + Zahl + b (Zahl ohne Vorzeichen) */
static void esc(struct prn *p, LPCSTR a, WORD v, char b)
{
    char t[16];
    short k;
    t[0] = 27;
    fstrcpy(t + 1, a);
    k = fstrlen(t);
    numtxt(t + k, v);
    k = fstrlen(t);
    t[k++] = b;
    put(p, (const BYTE FAR *)t, k);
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

static void job_set(struct prn *p)
{
    p->jpap = p->s.paper;
    p->jori = p->s.orient;
    p->jcop = p->s.copies;
    esc(p, "&l", p->s.paper == 1 ? 2 : 26, 'A');  /* Papier                */
    esc(p, "&l", p->s.orient == 2 ? 1 : 0, 'O');
    esc(p, "&l", p->s.copies, 'X');
    esc(p, "&l", 0, 'E');                       /* oberer Rand 0         */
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

/* PackBits: n Byte aus s nach d, Laenge zurueck */
static WORD packbits(BYTE FAR *d, const BYTE FAR *s, WORD n)
{
    WORD i = 0, o = 0;
    while (i < n) {
        WORD r = 1;
        while (i + r < n && r < 128 && s[i + r] == s[i])
            r++;
        if (r >= 2) {
            d[o++] = (BYTE)(257 - r);
            d[o++] = s[i];
            i += r;
        } else {
            WORD a = i, l = 0;
            while (i < n && l < 128 && !(i + 1 < n && s[i + 1] == s[i] &&
                                         (i + 2 >= n || s[i + 2] == s[i]))) {
                i++;
                l++;
            }
            if (!l) {                           /* Paar am Ende          */
                i++;
                l = 1;
            }
            d[o++] = (BYTE)(l - 1);
            fmemcpy(d + o, s + a, l);
            o += l;
        }
    }
    return o;
}

/* Ende einer Seite (beide Wege) */
static int page_fin(struct prn *p)
{
    esc(p, "*r", 0, 'B');
    put(p, (const BYTE FAR *)"\f", 1);
    flush(p);
    p->npage++;
    return !p->err;
}
/* Farbseite: je Zeile drei Ebenen (Farbe = 1), *b#V fuer C und M, *b#W
   fuer Gelb (schliesst die Zeile ab); leere Zeilen als *b#Y */
static int page_outc(struct prn *p, WORD n, BYTE FAR *pk)
{
    WORD y, k, blank = 0, pl;
    BYTE FAR *e[3];
    e[0] = rb; e[1] = rb2; e[2] = rb3;
    for (y = 0; y < p->h; y++) {
        gdi_rowcmy(p->bm, y, p->w, rb, rb2, rb3);
        for (k = 0; k < n && !rb[k] && !rb2[k] && !rb3[k]; k++)
            ;
        if (k == n) {
            blank++;
        } else {
            if (blank) {
                esc(p, "*b", blank, 'Y');
                blank = 0;
            }
            for (pl = 0; pl < 3; pl++) {
                WORD last = n;
                while (last && !e[pl][last - 1])
                    last--;
                k = last ? packbits(pk, e[pl], last) : 0;
                esc(p, "*b", k, pl < 2 ? 'V' : 'W');
                put(p, pk, k);
            }
        }
        if ((y & 63) == 63) {
            flush(p);
            if (!ask_abort(p))
                return 0;
        }
        if (p->err)
            return 0;
    }
    return page_fin(p);
}

/* ---- PostScript (Stufe 3) ------------------------------------------ */
static void pstr(struct prn *p, LPCSTR s)
{
    put(p, (const BYTE FAR *)s, fstrlen(s));
}
static void pnum(struct prn *p, WORD v)
{
    char t[8];
    numtxt(t, v);
    pstr(p, t);
    put(p, (const BYTE FAR *)" ", 1);
}
/* Papier in Punkten (1/72 Zoll), hochkant */
static WORD ps_pw(struct prn *p) { return p->s.paper == 1 ? 612 : 595; }
static WORD ps_ph(struct prn *p) { return p->s.paper == 1 ? 792 : 842; }

/* ASCII85: 4 Byte -> 5 Zeichen, 0 -> z, Zeilen bis 75 Zeichen */
static void a85_tuple(struct prn *p, WORD n)
{
    DWORD v;
    char c[5];
    short i;
    v = ((DWORD)p->a85b[0] << 24) | ((DWORD)p->a85b[1] << 16) |
        ((WORD)p->a85b[2] << 8) | p->a85b[3];
    if (n == 4 && !v) {
        put(p, (const BYTE FAR *)"z", 1);
        p->a85c++;
    } else {
        for (i = 4; i >= 0; i--) {
            c[i] = (char)('!' + (BYTE)(v % 85));
            v /= 85;
        }
        put(p, (const BYTE FAR *)c, n + 1);
        p->a85c += n + 1;
    }
    if (p->a85c >= 75) {
        put(p, (const BYTE FAR *)"\n", 1);
        p->a85c = 0;
    }
}
static void a85(struct prn *p, const BYTE FAR *s, WORD n)
{
    while (n--) {
        p->a85b[p->a85n++] = *s++;
        if (p->a85n == 4) {
            a85_tuple(p, 4);
            p->a85n = 0;
        }
    }
}
static void a85_end(struct prn *p)
{
    static const BYTE eod = 128;                /* Ende RunLengthDecode  */
    a85(p, &eod, 1);
    if (p->a85n) {
        WORD k = p->a85n;
        while (p->a85n < 4)
            p->a85b[p->a85n++] = 0;
        a85_tuple(p, k);
    }
    p->a85n = 0;
    pstr(p, "~>\n");
    p->a85c = 0;
}

static void ps_dev(struct prn *p)
{
    p->jpap = p->s.paper;
    p->jcop = p->s.copies;
    pstr(p, "[{ << /PageSize [");
    pnum(p, ps_pw(p));
    pnum(p, ps_ph(p));
    pstr(p, "] /NumCopies ");
    pnum(p, p->s.copies);
    pstr(p, ">> setpagedevice } stopped cleartomark\n");
}
/* Kopf des Auftrags (DSC 3.0) */
static void ps_head(struct prn *p)
{
    pstr(p, "%!PS-Adobe-3.0\n%%Creator: AT-DOS ATPCL\n%%Title: ");
    {                                           /* Clean7Bit             */
        short i;
        for (i = 0; p->title[i]; i++)
            if ((BYTE)p->title[i] < 32 || (BYTE)p->title[i] > 126)
                p->title[i] = '?';
    }
    pstr(p, p->title[0] ? (LPCSTR)p->title : "Dokument");
    pstr(p, "\n%%LanguageLevel: 2\n%%DocumentData: Clean7Bit\n%%Pages: (atend)\n%%BoundingBox: 0 0 ");
    pnum(p, ps_pw(p));
    pnum(p, ps_ph(p));
    pstr(p, "\n%%Orientation: ");
    pstr(p, p->s.orient == 2 ? "Landscape" : "Portrait");
    pstr(p, "\n%%EndComments\n%%BeginProlog\n%%EndProlog\n%%BeginSetup\n");
    ps_dev(p);
    pstr(p, "%%EndSetup\n");
}
/* Seitenkopf: Koordinaten wie das Geraet (Punkte der Seitenbitmap, oben
   links im bedruckbaren Bereich, y nach unten) - so liegen auch
   PASSTHROUGH-Daten der Programme wie unter PSCRIPT.DRV */
static void ps_pghead(struct prn *p)
{
    if (p->pgh)
        return;
    p->pgh = 1;
    pstr(p, "%%Page: ");
    pnum(p, p->npage + 1);
    pnum(p, p->npage + 1);
    pstr(p, "\n%%BeginPageSetup\n");
    if (p->jpap != p->s.paper || p->jcop != p->s.copies)
        ps_dev(p);                              /* ResetDC zwischen den Seiten */
    pstr(p, "/ATpgsave save def\n");
    if (p->s.orient == 2)                       /* quer: x laengs nach oben */
        pstr(p, "[0 1 1 0 0 0] concat 72 ");
    else {
        pstr(p, "0 ");
        pnum(p, ps_ph(p));
        pstr(p, "translate 72 ");
    }
    pnum(p, p->s.dpi);
    pstr(p, p->s.orient == 2 ? "div dup scale\n" : "div dup neg scale\n");
    pnum(p, p->ox);
    pnum(p, p->oy);
    pstr(p, "translate\n%%EndPageSetup\n");
}
/* drei Farbebenen (1 = Farbe) -> RGB mit 1 Bit je Kanal, Punkt fuer Punkt:
   Bit k eines Bytes landet an Stelle 3k im 24-Bit-Wort */
static DWORD __far spr[256];
static BYTE crow[3 * 680], cpk[3 * 680 + 32];
static void spr_init(void)
{
    WORD v, k;
    if (spr[255])
        return;
    for (v = 0; v < 256; v++) {
        DWORD r = 0;
        for (k = 0; k < 8; k++)
            if (v & (0x80 >> k))
                r |= 1UL << (23 - 3 * k);
        spr[v] = r;
    }
}
static int ps_page(struct prn *p)
{
    WORD y, pitch, n, k, nb;
    ps_pghead(p);
    if (p->color) {
        spr_init();
        pstr(p, "gsave /DeviceRGB setcolorspace ");
    } else
        pstr(p, "gsave 0 setgray ");
    pnum(p, p->w);
    pnum(p, p->h);
    pstr(p, "scale\n<< /ImageType 1 /Width ");
    pnum(p, p->w);
    pstr(p, "/Height ");
    pnum(p, p->h);
    pstr(p, p->color ? "/BitsPerComponent 1 /Decode [0 1 0 1 0 1]\n"
                     : "/BitsPerComponent 1 /Decode [0 1]\n");
    pstr(p, "/ImageMatrix [");
    pnum(p, p->w);
    pstr(p, "0 0 ");
    pnum(p, p->h);
    pstr(p, "0 0] /DataSource currentfile /ASCII85Decode filter /RunLengthDecode filter\n>> ");
    pstr(p, p->color ? "image\n" : "imagemask\n");
    p->a85n = p->a85c = 0;
    n = (p->w + 7) >> 3;
    nb = (WORD)(((DWORD)p->w * 3 + 7) >> 3);
    for (y = 0; y < p->h; y++) {
        if (p->color) {
            gdi_rowcmy(p->bm, y, p->w, rb, rb2, rb3);
            for (k = 0; k < n; k++) {
                DWORD v = ~(spr[rb[k]] | (spr[rb2[k]] >> 1) | (spr[rb3[k]] >> 2));
                crow[3 * k] = (BYTE)(v >> 16);
                crow[3 * k + 1] = (BYTE)(v >> 8);
                crow[3 * k + 2] = (BYTE)v;
            }
            k = packbits(cpk, crow, nb);
        } else {                                /* 0 = schwarz: gemalt   */
            const BYTE FAR *r = gdi_bmrow(p->bm, y, &pitch);
            if (!r)
                break;
            k = packbits(cpk, r, n);
        }
        a85(p, cpk, k);
        if ((y & 127) == 127) {
            flush(p);
            if (!ask_abort(p))
                return 0;
        }
        if (p->err)
            return 0;
    }
    a85_end(p);
    pstr(p, "grestore\nATpgsave restore showpage\n");
    flush(p);
    p->pgh = 0;
    p->npage++;
    return !p->err;
}
/* Ende des Auftrags; an LPT/COM wie PSCRIPT.DRV mit Strg+D */
static void ps_trail(struct prn *p)
{
    if (p->pgh) {                               /* nur PASSTHROUGH       */
        pstr(p, "ATpgsave restore showpage\n");
        p->pgh = 0;
        p->npage++;
    }
    pstr(p, "%%Trailer\n%%Pages: ");
    pnum(p, p->npage);
    pstr(p, "\n%%EOF\n");
    if (p->ctld)
        put(p, (const BYTE FAR *)"\x04", 1);
}

/* Seite ausgeben: Zeilen schwarz = 1 (die Bitmap hat hell = 1) */
static int page_out(struct prn *p)
{
    static BYTE pk[700];
    WORD y, pitch, n, k, blank = 0, last;
    BYTE m;
    if (p->ic || !p->doc)
        return 0;
    if (p->ps)
        return ps_page(p);
    if (p->jpap != p->s.paper || p->jori != p->s.orient || p->jcop != p->s.copies)
        job_set(p);                             /* ResetDC zwischen den Seiten */
    esc(p, "*t", p->s.dpi, 'R');
    esc(p, "*r", 0, 'F');                       /* Raster mit der Seite  */
    esc(p, "*p", 0, 'x');
    esc(p, "*p", (WORD)((DWORD)p->oy * 300 / p->s.dpi), 'Y');
    esc(p, "*r", 1, 'A');                       /* ab Schreibstelle      */
    if (p->color)                               /* drei Ebenen C, M, Y   */
        put(p, (const BYTE FAR *)"\x1B*r-3U", 6);
    esc(p, "*b", 2, 'M');                       /* TIFF PackBits         */
    n = (p->w + 7) >> 3;
    if (p->color)
        return page_outc(p, n, pk);
    m = (BYTE)(0xFF << ((8 - (p->w & 7)) & 7));
    for (y = 0; y < p->h; y++) {
        const BYTE FAR *r = gdi_bmrow(p->bm, y, &pitch);
        if (!r)
            break;
        for (k = 0; k < n; k++)
            rb[k] = (BYTE)~r[k];
        rb[n - 1] &= m;
        last = n;
        while (last && !rb[last - 1])
            last--;
        if (!last) {
            blank++;
        } else {
            if (blank) {
                esc(p, "*b", blank, 'Y');       /* leere Zeilen          */
                blank = 0;
            }
            k = packbits(pk, rb, last);
            esc(p, "*b", k, 'W');
            put(p, pk, k);
        }
        if ((y & 127) == 127) {
            flush(p);
            if (!ask_abort(p))
                return 0;
        }
        if (p->err)
            return 0;
    }
    return page_fin(p);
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
    p->doc = 1;
    p->sp = 1;
    p->npage = 0;
    p->jdev = (BYTE)p->s.dev;
    if (p->ps)
        ps_head(p);
    else {
        put(p, (const BYTE FAR *)"\x1B" "E", 2);        /* Reset         */
        job_set(p);
    }
    page_clear(p);
    p->fresh = 1;
    return 1;
}
static short page_end(struct prn *p)
{
    short r;
    if (!p || !p->doc)
        return -1;
    r = page_out(p) ? 1 : -1;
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
    if (p->ps)
        ps_trail(p);
    else
        put(p, (const BYTE FAR *)"\x1B" "E", 2);
    out_close(p);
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
    out_close(p);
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
    if (i == NPR || !port || !port[0])
        return SP_ERR;
    p = &pr[i];
    fmemset(p, 0, sizeof(*p));
    p->fh = 0xFFFF;
    p->task = (BYTE)(cur_task + 1);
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
        if (p->ps) {                            /* in die Seite          */
            if (!p->page)
                page_clear(p);
            ps_pghead(p);
        }
        put(p, (const BYTE FAR *)in + 2, *(const WORD FAR *)in);
        return *(const WORD FAR *)in;
    case EPSPRINTING:
    case POSTSCRIPT_IGNORE:
        return p->ps;
    case GETTECHNOLOGY:
        if (out)
            fstrcpy((LPSTR)out, p->ps ? "PostScript" : "PCL");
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
    fstrcpy(b, devn[dev]);
    fstrcat_(b, " an ");
    fstrcat_(b, q);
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
        for (i = 0; i < NDEV; i++) {            /* Druckerwahl          */
            prn_text(tmp, i);
            SendDlgItemMessage(d, ID_PRNS, CB_ADDSTRING, 0, (DWORD)(LPSTR)tmp);
        }
        SendDlgItemMessage(d, ID_PRNS, CB_SETCURSEL, ds.dev, 0);
        CheckRadioButton(d, ID_DEF, ID_SPEC, ds.dev == defdev ? ID_DEF : ID_SPEC);
        CheckRadioButton(d, ID_HOCH, ID_QUER, ds.orient == 2 ? ID_QUER : ID_HOCH);
        SendDlgItemMessage(d, ID_PAPER, CB_ADDSTRING, 0, (DWORD)(LPSTR)"A4 210 x 297 mm");
        SendDlgItemMessage(d, ID_PAPER, CB_ADDSTRING, 0, (DWORD)(LPSTR)"Letter 8 1/2 x 11 Zoll");
        SendDlgItemMessage(d, ID_PAPER, CB_SETCURSEL, ds.paper == 1 ? 1 : 0, 0);
        SendDlgItemMessage(d, ID_SRC, CB_ADDSTRING, 0, (DWORD)(LPSTR)"Automatisch");
        SendDlgItemMessage(d, ID_SRC, CB_SETCURSEL, 0, 0);
        EnableWindow(GetDlgItem(d, ID_SETUP), 0);
        return 1;
    }
    case WM_COMMAND:
        switch (wp) {
        case ID_PRNS:                           /* CBN_SELCHANGE         */
            if (HIWORD(lp) == 1)
                CheckRadioButton(d, ID_DEF, ID_SPEC, ID_SPEC);
            return 0;
        case ID_DEF:                            /* RADIOBUTTON (nicht    */
        case ID_SPEC:                           /* AUTO): selbst setzen  */
            CheckRadioButton(d, ID_DEF, ID_SPEC, wp);
            if (wp == ID_DEF)
                SendDlgItemMessage(d, ID_PRNS, CB_SETCURSEL, defdev, 0);
            return 1;
        case ID_HOCH:
        case ID_QUER:
            CheckRadioButton(d, ID_HOCH, ID_QUER, wp);
            return 1;
        case IDOK: {
            short v = (short)SendDlgItemMessage(d, ID_PRNS, CB_GETCURSEL, 0, 0);
            v = IsDlgButtonChecked(d, ID_SPEC) && v >= 0 && v < NDEV ? v : defdev;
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
            ds.paper = SendDlgItemMessage(d, ID_PAPER, CB_GETCURSEL, 0, 0) == 1 ? 1 : 9;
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
        SendDlgItemMessage(d, ID_QUAL, CB_ADDSTRING, 0, (DWORD)(LPSTR)"300 dpi");
        SendDlgItemMessage(d, ID_QUAL, CB_ADDSTRING, 0, (DWORD)(LPSTR)"150 dpi");
        SendDlgItemMessage(d, ID_QUAL, CB_ADDSTRING, 0, (DWORD)(LPSTR)"75 dpi");
        SendDlgItemMessage(d, ID_QUAL, CB_SETCURSEL, ds.dpi == 75 ? 2 : ds.dpi == 150 ? 1 : 0, 0);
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
            ds.dpi = v == 2 ? 75 : v == 1 ? 150 : 300;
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
        fstrcpy((LPSTR)b + o, devn[s->dev]);
        o += fstrlen(devn[s->dev]) + 1;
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
        HDC h = prn_new(devn[v.dev], (fl & PD_PRINTTOFILE) ? "FILE:" : (LPCSTR)v.prt, b,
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
    (void)dev; (void)prt; (void)dm;
    switch (cap) {
    case 1: return 0x01FFUL;                    /* DC_FIELDS             */
    case 2:
        if (out) { ((WORD FAR *)out)[0] = 9; ((WORD FAR *)out)[1] = 1; }
        return 2;
    case 3:
        if (out) {
            POINT FAR *s = (POINT FAR *)out;
            s[0].x = 2100; s[0].y = 2970;       /* 1/10 mm               */
            s[1].x = 2159; s[1].y = 2794;
        }
        return 2;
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
            DWORD FAR *v = (DWORD FAR *)out;
            v[0] = v[1] = 300; v[2] = v[3] = 150; v[4] = v[5] = 75;
        }
        return 3;
    case 15: return 1;                          /* DCTT_BITMAP           */
    case 16:
        if (out) {
            fstrcpy(out, "A4");
            fstrcpy(out + 64, "Letter");
        }
        return 2;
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
