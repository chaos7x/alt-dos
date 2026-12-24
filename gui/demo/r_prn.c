/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_PRN.EXE (docs/WIN16-TEST.md, Stufe 4):
 * Drucker-DCs. Drucker ist der Vorgabedrucker aus [windows] device=
 * (Windows 3.1: HP LaserJet Series II, HPPCL.DRV; AT-DOS: eingebauter
 * Laserdrucker ATPCL). Gemessen werden CreateDC/CreateIC, GetDeviceCaps,
 * Escape (QUERYESCSUPPORT und Abfragen), der Ablauf StartDoc/StartPage/
 * EndPage/EndDoc samt Fehlerfolgen, AbortDoc, die alten Escapes,
 * Abbruchroutine, Abbildungsmodi und Zustand eines frischen Drucker-DC.
 * Ausgabe in Dateien auf A: (DOCINFO.lpszOutput), nur ihr Dasein zaehlt.
 * Ideen nach Wines gdi32-Tests (dc.c, LGPL), Code eigen.
 */
#include "w16log.h"
#include <drivinit.h>

/* aus print.h/drivinit.h des SDK 3.1 (fehlen in Open Watcom) */
#define DM_ORIENTATION      0x0000001L
#define DM_PAPERSIZE        0x0000002L
#define DMORIENT_LANDSCAPE  2
#define DC_PAPERS           2
#define DC_VERSION          10
#define DC_COPIES           18
#define DC_ORIENTATION      17
HDC WINAPI ResetDC(HDC, const DEVMODE FAR *);

static char drv[40], dev[64], port[40];
static HINSTANCE hinst;
static int nabort;

BOOL FAR PASCAL __export PrnAbort(HDC h, int code)
{
    (void)h; (void)code;
    nabort++;
    return TRUE;
}
static FARPROC abp;

/* [windows] device= "Name,Treiber,Anschluss" zerlegen */
static void get_dev(void)
{
    static char b[160];
    char *p, *q;
    GetProfileString("windows", "device", "", b, sizeof(b));
    p = b;
    for (q = dev; *p && *p != ','; )
        *q++ = *p++;
    *q = 0;
    if (*p) p++;
    for (q = drv; *p && *p != ','; )
        *q++ = *p++;
    *q = 0;
    if (*p) p++;
    for (q = port; *p && *p != ','; )
        *q++ = *p++;
    *q = 0;
}

static HDC mkdc(void) { return CreateDC(drv, dev, port, NULL); }

static BOOL exists(LPCSTR f)
{
    OFSTRUCT of;
    return OpenFile(f, &of, OF_EXIST) != HFILE_ERROR;
}
static void del(LPCSTR f)
{
    OFSTRUCT of;
    OpenFile(f, &of, OF_DELETE);
}

/* Werte, die vom Treiber abhaengen: lg_env (nur gegenuebergestellt) */
static void t_create(void)
{
    HDC h, ic, s;
    lg_group("PRN.Create");
    lg_yes("device.da", dev[0] && drv[0] && port[0]);
    h = mkdc();
    lg_yes("CreateDC", h != 0);
    lg_yes("CreateDC.ohneGeraet", (ic = CreateDC(drv, NULL, port, NULL)) != 0);
    if (ic) DeleteDC(ic);
    ic = CreateIC(drv, dev, port, NULL);
    lg_yes("CreateIC", ic != 0);
    lg_yes("CreateDC.unbekannt", CreateDC("R_NIXDA", "Nix", "LPT1:", NULL) != 0);
    s = CreateDC("DISPLAY", NULL, NULL, NULL);
    lg_yes("CreateDC.DISPLAY", s != 0);
    if (s) {
        lg_num("DISPLAY.TECHNOLOGY", GetDeviceCaps(s, TECHNOLOGY));
        DeleteDC(s);
    }
    if (h) {
        lg_num("TECHNOLOGY", GetDeviceCaps(h, TECHNOLOGY));
        lg_num("BITSPIXEL", GetDeviceCaps(h, BITSPIXEL));
        lg_num("PLANES", GetDeviceCaps(h, PLANES));
        lg_num("NUMCOLORS", GetDeviceCaps(h, NUMCOLORS));
        lg_num("LOGPIXELSX", GetDeviceCaps(h, LOGPIXELSX));
        lg_num("LOGPIXELSY", GetDeviceCaps(h, LOGPIXELSY));
        lg_yes("RC_BITBLT", (GetDeviceCaps(h, RASTERCAPS) & RC_BITBLT) != 0);
        lg_yes("RC_BANDING", (GetDeviceCaps(h, RASTERCAPS) & RC_BANDING) != 0);
        lg_yes("RC_PALETTE", (GetDeviceCaps(h, RASTERCAPS) & RC_PALETTE) != 0);
        lg_env("HORZRES", GetDeviceCaps(h, HORZRES));
        lg_env("VERTRES", GetDeviceCaps(h, VERTRES));
        lg_env("HORZSIZE", GetDeviceCaps(h, HORZSIZE));
        lg_env("VERTSIZE", GetDeviceCaps(h, VERTSIZE));
        lg_env("RASTERCAPS", GetDeviceCaps(h, RASTERCAPS));
        lg_env("TEXTCAPS", GetDeviceCaps(h, TEXTCAPS));
        lg_env("NUMFONTS", GetDeviceCaps(h, NUMFONTS));
        lg_env("NUMBRUSHES", GetDeviceCaps(h, NUMBRUSHES));
        lg_env("NUMPENS", GetDeviceCaps(h, NUMPENS));
        lg_env("ASPECTX", GetDeviceCaps(h, ASPECTX));
        lg_env("ASPECTY", GetDeviceCaps(h, ASPECTY));
        lg_env("ASPECTXY", GetDeviceCaps(h, ASPECTXY));
        lg_env("DRIVERVERSION", GetDeviceCaps(h, DRIVERVERSION));
        lg_env("CLIPCAPS", GetDeviceCaps(h, CLIPCAPS));
        lg_env("CURVECAPS", GetDeviceCaps(h, CURVECAPS));
        lg_env("LINECAPS", GetDeviceCaps(h, LINECAPS));
        lg_env("POLYGONALCAPS", GetDeviceCaps(h, POLYGONALCAPS));
        lg_env("SIZEPALETTE", GetDeviceCaps(h, SIZEPALETTE));
    }
    if (ic) {
        lg_num("IC.TECHNOLOGY", GetDeviceCaps(ic, TECHNOLOGY));
        lg_yes("IC.LOGPIXELS.gleich", h && GetDeviceCaps(ic, LOGPIXELSX) == GetDeviceCaps(h, LOGPIXELSX));
        lg_num("IC.StartDoc", Escape(ic, STARTDOC, 4, "Test", NULL));
        DeleteDC(ic);
    }
    if (h)
        lg_yes("DeleteDC", DeleteDC(h));
}

/* frischer Drucker-DC: Zustand wie Bildschirm-DC */
static void t_state(void)
{
    HDC h = mkdc();
    POINT p[2];
    TEXTMETRIC tm;
    DWORD r;
    lg_group("PRN.Zustand");
    if (!h)
        return;
    lg_num("MapMode", GetMapMode(h));
    lg_hex("TextColor", GetTextColor(h));
    lg_hex("BkColor", GetBkColor(h));
    lg_num("BkMode", GetBkMode(h));
    lg_num("ROP2", GetROP2(h));
    lg_num("PolyFillMode", GetPolyFillMode(h));
    lg_num("StretchBltMode", GetStretchBltMode(h));
    lg_num("TextAlign", GetTextAlign(h));
    lg_hex("WindowOrg", GetWindowOrg(h));
    lg_hex("ViewportExt", GetViewportExt(h));
    lg_hex("NearestColor.grau", GetNearestColor(h, RGB(128, 128, 128)));
    lg_hex("NearestColor.rot", GetNearestColor(h, RGB(255, 0, 0)));
    lg_hex("NearestColor.hell", GetNearestColor(h, RGB(200, 200, 200)));
    lg_yes("GetTextMetrics", GetTextMetrics(h, &tm));
    lg_env("tmHeight", tm.tmHeight);
    lg_env("tmAveCharWidth", tm.tmAveCharWidth);
    lg_env("tmPitchAndFamily", tm.tmPitchAndFamily);
    /* Abbildung mit festen Einheiten rechnet mit der Druckeraufloesung */
    SetMapMode(h, MM_LOMETRIC);
    p[0].x = 254; p[0].y = -254; p[1].x = 1000; p[1].y = 0;
    LPtoDP(h, p, 2);
    lg_num("LOMETRIC.x", p[0].x);
    lg_num("LOMETRIC.y", p[0].y);
    lg_num("LOMETRIC.x2", p[1].x);
    SetMapMode(h, MM_TWIPS);
    p[0].x = 1440; p[0].y = -1440;
    LPtoDP(h, p, 1);
    lg_num("TWIPS.x", p[0].x);
    lg_num("TWIPS.y", p[0].y);
    SetMapMode(h, MM_HIENGLISH);
    p[0].x = 1000; p[0].y = -500;
    LPtoDP(h, p, 1);
    lg_num("HIENGLISH.x", p[0].x);
    lg_num("HIENGLISH.y", p[0].y);
    r = GetViewportExt(h);
    lg_yes("HIENGLISH.ViewportExt.neg", (short)HIWORD(r) < 0);
    SetMapMode(h, MM_TEXT);
    lg_yes("SaveDC", SaveDC(h) != 0);
    lg_yes("RestoreDC", RestoreDC(h, -1));
    DeleteDC(h);
}

/* Escape: Unterstuetzung und Abfragen */
static void t_escape(void)
{
    static const short es[] = { NEWFRAME, ABORTDOC, NEXTBAND, SETCOLORTABLE,
        GETCOLORTABLE, FLUSHOUTPUT, DRAFTMODE, QUERYESCSUPPORT, SETABORTPROC,
        STARTDOC, ENDDOC, GETPHYSPAGESIZE, GETPRINTINGOFFSET,
        GETSCALINGFACTOR, MFCOMMENT, GETPENWIDTH, SETCOPYCOUNT,
        SELECTPAPERSOURCE, PASSTHROUGH, GETTECHNOLOGY, SETLINECAP,
        SETLINEJOIN, SETMITERLIMIT, BANDINFO, DRAWPATTERNRECT, GETVECTORPENSIZE,
        GETVECTORBRUSHSIZE, ENABLEDUPLEX, GETSETPAPERBINS, GETSETPRINTORIENT,
        ENUMPAPERBINS, GETEXTENDEDTEXTMETRICS, GETEXTENTTABLE, GETPAIRKERNTABLE,
        GETTRACKKERNTABLE, EXTTEXTOUT, ENABLERELATIVEWIDTHS, ENABLEPAIRKERNING,
        SETKERNTRACK, SETALLJUSTVALUES, SETCHARSET, STRETCHBLT, BEGIN_PATH,
        CLIP_TO_PATH, END_PATH, EXT_DEVICE_CAPS, RESTORE_CTM, SAVE_CTM,
        SET_ARC_DIRECTION, SET_BACKGROUND_COLOR, SET_POLY_MODE, SET_SCREEN_ANGLE,
        SET_SPREAD, TRANSFORM_CTM, SET_CLIP_BOX, SET_BOUNDS, 0x1000, 0x7FFF, 0 };
    static char kn[32];
    HDC h = mkdc(), s;
    POINT pt;
    short i, q, n;
    lg_group("PRN.Escape");
    if (!h)
        return;
    for (i = 0; es[i]; i++) {
        q = es[i];
        wsprintf(kn, "Query.%d", q);
        lg_env(kn, Escape(h, QUERYESCSUPPORT, sizeof(short), (LPCSTR)&q, NULL));
    }
    pt.x = pt.y = -1;
    lg_num("GETPHYSPAGESIZE", Escape(h, GETPHYSPAGESIZE, 0, NULL, &pt));
    lg_env("PhysPage.x", pt.x);
    lg_env("PhysPage.y", pt.y);
    pt.x = pt.y = -1;
    lg_num("GETPRINTINGOFFSET", Escape(h, GETPRINTINGOFFSET, 0, NULL, &pt));
    lg_env("Offset.x", pt.x);
    lg_env("Offset.y", pt.y);
    pt.x = pt.y = -1;
    lg_num("GETSCALINGFACTOR", Escape(h, GETSCALINGFACTOR, 0, NULL, &pt));
    lg_num("Scaling.x", pt.x);
    lg_num("Scaling.y", pt.y);
    n = 1;
    lg_env("SETCOPYCOUNT", Escape(h, SETCOPYCOUNT, sizeof(short), (LPCSTR)&n, &q));
    s = GetDC(0);
    q = NEWFRAME;
    lg_num("Bildschirm.Query.NEWFRAME", Escape(s, QUERYESCSUPPORT, sizeof(short), (LPCSTR)&q, NULL));
    q = QUERYESCSUPPORT;
    lg_num("Bildschirm.Query.QUERY", Escape(s, QUERYESCSUPPORT, sizeof(short), (LPCSTR)&q, NULL));
    lg_num("Bildschirm.GETPHYSPAGESIZE", Escape(s, GETPHYSPAGESIZE, 0, NULL, &pt));
    lg_num("Bildschirm.unbekannt", Escape(s, 0x7FFF, 0, NULL, NULL));
    ReleaseDC(0, s);
    lg_num("unbekannt", Escape(h, 0x7FFF, 0, NULL, NULL));
    DeleteDC(h);
}

/* Ablauf mit StartDoc/StartPage/EndPage/EndDoc */
static void t_doc(void)
{
    static char out[160];
    DOCINFO di;
    HDC h = mkdc();
    RECT r;
    lg_group("PRN.Doc");
    if (!h)
        return;
    lg_dir(out, "PRN1.OUT");
    del(out);
    di.cbSize = sizeof(di);
    di.lpszDocName = "R_PRN Test";
    di.lpszOutput = out;
    lg_num("EndPage.vorher", EndPage(h));
    lg_num("StartPage.vorher", StartPage(h));
    lg_num("EndDoc.vorher", EndDoc(h));
    nabort = 0;
    lg_yes("SetAbortProc", SetAbortProc(h, (ABORTPROC)abp) > 0);
    lg_num("StartDoc", StartDoc(h, &di) > 0);
    lg_num("StartPage", StartPage(h));
    SetRect(&r, 100, 100, 400, 300);
    lg_yes("Rectangle", Rectangle(h, r.left, r.top, r.right, r.bottom));
    lg_yes("TextOut", TextOut(h, 100, 400, "R_PRN", 5));
    lg_yes("Ellipse", Ellipse(h, 500, 100, 800, 300));
    lg_num("MapMode.inSeite", GetMapMode(h));
    lg_num("EndPage", EndPage(h));
    lg_num("EndPage.doppelt", EndPage(h));
    lg_num("StartPage.2", StartPage(h));
    lg_yes("MoveTo", MoveTo(h, 0, 0) != 0x80008000UL);
    lg_yes("LineTo", LineTo(h, 300, 300));
    lg_num("EndPage.2", EndPage(h));
    lg_num("StartDoc.doppelt", StartDoc(h, &di) > 0);
    lg_num("EndDoc", EndDoc(h));
    lg_num("EndDoc.doppelt", EndDoc(h));
    lg_yes("Abbruchroutine.gerufen", nabort > 0);
    lg_yes("Datei", exists(out));
    del(out);
    /* zweites Dokument auf demselben DC */
    lg_num("StartDoc.wieder", StartDoc(h, &di) > 0);
    lg_num("StartPage.wieder", StartPage(h));
    lg_num("EndPage.wieder", EndPage(h));
    lg_num("EndDoc.wieder", EndDoc(h));
    lg_yes("Datei.wieder", exists(out));
    del(out);
    /* abbrechen */
    lg_num("StartDoc.ab", StartDoc(h, &di) > 0);
    lg_num("StartPage.ab", StartPage(h));
    lg_yes("Rectangle.ab", Rectangle(h, 10, 10, 50, 50));
    lg_num("AbortDoc", AbortDoc(h));
    lg_num("EndPage.nachAbort", EndPage(h));
    lg_num("EndDoc.nachAbort", EndDoc(h));
    lg_num("AbortDoc.doppelt", AbortDoc(h));
    del(out);
    DeleteDC(h);
}

/* die alten Escapes: STARTDOC, NEWFRAME, ENDDOC, ABORTDOC, SETABORTPROC */
static void t_old(void)
{
    static char out[160];
    HDC h = mkdc();
    lg_group("PRN.Alt");
    if (!h)
        return;
    lg_dir(out, "PRN2.OUT");
    del(out);
    nabort = 0;
    lg_yes("SETABORTPROC", Escape(h, SETABORTPROC, 0, (LPCSTR)abp, NULL) > 0);
    lg_num("NEWFRAME.vorher", Escape(h, NEWFRAME, 0, NULL, NULL));
    lg_num("ENDDOC.vorher", Escape(h, ENDDOC, 0, NULL, NULL));
    /* STARTDOC als Escape kennt keine Ausgabedatei: StartDoc mit DOCINFO */
    {
        DOCINFO di;
        di.cbSize = sizeof(di);
        di.lpszDocName = "R_PRN alt";
        di.lpszOutput = out;
        lg_num("StartDoc", StartDoc(h, &di) > 0);
    }
    lg_yes("Rectangle", Rectangle(h, 100, 100, 200, 200));
    lg_num("NEWFRAME", Escape(h, NEWFRAME, 0, NULL, NULL));
    lg_yes("LineTo", LineTo(h, 300, 300));
    lg_num("NEWFRAME.2", Escape(h, NEWFRAME, 0, NULL, NULL));
    lg_num("ENDDOC", Escape(h, ENDDOC, 0, NULL, NULL));
    lg_yes("Abbruchroutine.gerufen", nabort > 0);
    lg_yes("Datei", exists(out));
    del(out);
    {
        DOCINFO di;
        di.cbSize = sizeof(di);
        di.lpszDocName = "R_PRN ab";
        di.lpszOutput = out;
        lg_num("StartDoc.ab", StartDoc(h, &di) > 0);
    }
    lg_num("ABORTDOC", Escape(h, ABORTDOC, 0, NULL, NULL));
    lg_num("NEWFRAME.nachAbort", Escape(h, NEWFRAME, 0, NULL, NULL));
    del(out);
    DeleteDC(h);
}

/* Treiberschnittstelle: ExtDeviceMode / DeviceCapabilities ueber den Treiber */
typedef int (FAR PASCAL *EDM)(HWND, HANDLE, LPDEVMODE, LPSTR, LPSTR, LPDEVMODE, LPSTR, WORD);
typedef DWORD (FAR PASCAL *DCP)(LPSTR, LPSTR, WORD, LPSTR, LPDEVMODE);
static void t_drv(void)
{
    static char lib[60];
    static BYTE dmb[1024];
    LPDEVMODE dm = (LPDEVMODE)dmb;
    HINSTANCE l;
    EDM edm;
    DCP dcp;
    int n;
    HDC h;
    lg_group("PRN.Treiber");
    wsprintf(lib, "%s.DRV", (LPSTR)drv);
    l = LoadLibrary(lib);
    lg_yes("LoadLibrary", l >= 32);
    if (l < 32)
        return;
    edm = (EDM)GetProcAddress(l, "EXTDEVICEMODE");
    dcp = (DCP)GetProcAddress(l, "DEVICECAPABILITIES");
    lg_yes("ExtDeviceMode.da", edm != 0);
    lg_yes("DeviceCapabilities.da", dcp != 0);
    if (edm) {
        n = edm(0, l, NULL, dev, port, NULL, NULL, 0);
        lg_yes("EDM.Groesse", n >= (int)sizeof(DEVMODE));
        lg_env("EDM.Groesse.Wert", n);
        if (n > 0 && n <= (int)sizeof(dmb)) {
            lg_num("EDM.OUTBUFFER", edm(0, l, dm, dev, port, NULL, NULL, DM_OUT_BUFFER));
            lg_str("dmDeviceName", (LPCSTR)dm->dmDeviceName);
            lg_hex("dmSpecVersion", dm->dmSpecVersion);
            lg_yes("dmSize", dm->dmSize == sizeof(DEVMODE));
            lg_yes("dmFields.ORIENTATION", (dm->dmFields & DM_ORIENTATION) != 0);
            lg_yes("dmFields.PAPERSIZE", (dm->dmFields & DM_PAPERSIZE) != 0);
            lg_num("dmOrientation", dm->dmOrientation);
            lg_env("dmPaperSize", dm->dmPaperSize);
            lg_env("dmPrintQuality", dm->dmPrintQuality);
            /* quer: ResetDC tauscht die Seitengroesse */
            h = mkdc();
            if (h) {
                int w = GetDeviceCaps(h, HORZRES), v = GetDeviceCaps(h, VERTRES);
                dm->dmOrientation = DMORIENT_LANDSCAPE;
                dm->dmFields = DM_ORIENTATION;
                lg_yes("ResetDC", ResetDC(h, dm) != 0);
                lg_yes("ResetDC.quer", GetDeviceCaps(h, HORZRES) > GetDeviceCaps(h, VERTRES));
                lg_yes("ResetDC.getauscht", GetDeviceCaps(h, HORZRES) == v && GetDeviceCaps(h, VERTRES) == w);
                DeleteDC(h);
                h = CreateDC(drv, dev, port, dm);
                lg_yes("CreateDC.quer", h && GetDeviceCaps(h, HORZRES) > GetDeviceCaps(h, VERTRES));
                if (h)
                    DeleteDC(h);
                h = mkdc();
                lg_yes("CreateDC.wiederHoch", h && GetDeviceCaps(h, HORZRES) < GetDeviceCaps(h, VERTRES));
                if (h)
                    DeleteDC(h);
            }
        }
    }
    if (dcp) {
        lg_num("DC_VERSION", (int)dcp(dev, port, DC_VERSION, NULL, NULL));
        lg_num("DC_ORIENTATION", (int)dcp(dev, port, DC_ORIENTATION, NULL, NULL));
        lg_yes("DC_PAPERS", (long)dcp(dev, port, DC_PAPERS, NULL, NULL) > 0);
        lg_num("DC_COPIES", (int)dcp(dev, port, DC_COPIES, NULL, NULL) > 0);
        lg_num("DC_unbekannt", (int)dcp(dev, port, 999, NULL, NULL));
    }
    FreeLibrary(l);
}

/* EnumFonts auf Bildschirm und Drucker: Werte des ersten Eintrags einer
   TrueType-Familie (PRNTTEST zeigte "Arial 3", Windows "Arial 26") */
static char fk[40], fv[80], fn[40];
static int nfe;
int CALLBACK __export FontProc(const LOGFONT FAR *lf, const TEXTMETRIC FAR *tm, int t, LPARAM l)
{
    nfe++;
    if (nfe > 1)
        return 1;
    wsprintf(fk, "%s.lf", (LPSTR)l);
    /* Breiten haengen an der Ersatzschrift (eigene Arial-Masse): nur
       lfWidth = tmAveCharWidth pruefen */
    wsprintf(fv, "%d/%s/%d out%d clip%d q%d", lf->lfHeight,
             (LPSTR)(lf->lfWidth == tm->tmAveCharWidth ? "=tmAve" : "anders"), lf->lfWeight,
             lf->lfOutPrecision, lf->lfClipPrecision, lf->lfQuality);
    lg_str(fk, fv);
    wsprintf(fk, "%s.tm", (LPSTR)l);
    wsprintf(fv, "%d/%d/%d", tm->tmHeight, tm->tmAscent, tm->tmInternalLeading);
    lg_str(fk, fv);
    wsprintf(fk, "%s.typ", (LPSTR)l);
    lg_num(fk, t);
    return 1;
}

/* Schriftliste des Druckers: keine Rasterschriften des Bildschirms, dafuer
   die Geraeteschrift Courier mit 10 Zeichen/Zoll und 12 Punkt (der HP
   LaserJet meldet sie so; PRNTTEST zeigte bei uns "Courier 3") */
static int ncour, nras;
int CALLBACK __export ListProc(const LOGFONT FAR *lf, const TEXTMETRIC FAR *tm, int t, LPARAM l)
{
    HDC h = (HDC)LOWORD(l);
    if (!(t & DEVICE_FONTTYPE) && (t & RASTER_FONTTYPE))
        nras++;
    if (!lstrcmpi(lf->lfFaceName, "Courier") && !ncour++) {
        wsprintf(fv, "%d Punkt, %d Zeichen, typ%d w%d pf%02X il%d", MulDiv(lf->lfHeight, 72,
                 GetDeviceCaps(h, LOGPIXELSY)), GetDeviceCaps(h, LOGPIXELSX) / tm->tmAveCharWidth,
                 t, lf->lfWeight, tm->tmPitchAndFamily, tm->tmInternalLeading);
        lg_str("Drucker.Courier", fv);
    }
    return 1;
}

static void t_liste(void)
{
    FARPROC p = MakeProcInstance((FARPROC)ListProc, hinst);
    HDC h = mkdc();
    lg_group("PRN.Schrift");
    if (h) {
        ncour = nras = 0;
        EnumFonts(h, NULL, (FONTENUMPROC)p, (LPSTR)MAKELONG(h, 0));
        lg_num("Drucker.Raster", nras);
        DeleteDC(h);
    }
    FreeProcInstance(p);
}

static void t_font(void)
{
    static char nm[2][8] = { "Schirm", "Drucker" };
    FARPROC p = MakeProcInstance((FARPROC)FontProc, hinst);
    HDC h;
    int i, n;
    lg_group("PRN.Schrift");
    for (i = 0; i < 2; i++) {
        h = i ? mkdc() : GetDC(0);
        if (!h)
            continue;
        wsprintf(fk, "%s.LOGPIXELSY", (LPSTR)nm[i]);
        lg_env(fk, GetDeviceCaps(h, LOGPIXELSY));
        nfe = 0;
        wsprintf(fn, "%s.Arial", (LPSTR)nm[i]);
        n = EnumFonts(h, "Arial", (FONTENUMPROC)p, (LPSTR)fn);
        lg_num(fn, n);
        if (i)
            DeleteDC(h);
        else
            ReleaseDC(0, h);
    }
    FreeProcInstance(p);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    (void)hp; (void)cmd; (void)show;
    hinst = hi;
    lg_open(hi, "R_PRN");
    SetErrorMode(SEM_NOOPENFILEERRORBOX);
    get_dev();
    lg_note(dev);
    abp = MakeProcInstance((FARPROC)PrnAbort, hi);
    t_create();
    t_state();
    t_escape();
    t_doc();
    t_old();
    t_drv();
    t_font();
    t_liste();
    FreeProcInstance(abp);
    lg_close();
    return 0;
}
