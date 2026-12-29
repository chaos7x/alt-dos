/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - kleine Module: KEYBOARD (ANSI <-> OEM), SHELL (Ziehen und
 * Ablegen); Drucken steht in print.c.
 */
#include "gui.h"
WORD  API GetProfileInt(LPCSTR sec, LPCSTR key, short def);

extern const BYTE a2o[128];

BYTE oem2ansi(BYTE c)
{
    WORD i;
    if (c < 0x80)
        return c;
    for (i = 1; i < 128; i++)           /* 80h (Euro) fehlt in CP850     */
        if (a2o[i] == c)
            return (BYTE)(0x80 + i);
    return '_';
}
BYTE ansi2oem(BYTE c) { return c < 0x80 ? c : c == 0x80 ? '?' : a2o[c - 0x80]; }

/* ---- KEYBOARD ---- */
/* Text: wie Windows auch die Bildzeichen 14h/15h (Pilcrow, Paragraph) -
   nicht in oem2ansi, das auch Tasten (Strg+T/U) umsetzt */
static BYTE o2a_txt(BYTE c)
{
    return c == 0x14 ? 0xB6 : c == 0x15 ? 0xA7 : oem2ansi(c);
}
short API AnsiToOem(LPCSTR a, LPSTR o)
{
    while (*a)
        *o++ = ansi2oem(*a++);
    *o = 0;
    return -1;
}
BOOL API OemToAnsi(LPCSTR o, LPSTR a)
{
    while (*o)
        *a++ = o2a_txt(*o++);
    *a = 0;
    return -1;
}
void API AnsiToOemBuff(LPCSTR a, LPSTR o, WORD n)
{
    while (n--)
        *o++ = ansi2oem(*a++);
}
void API OemToAnsiBuff(LPCSTR o, LPSTR a, WORD n)
{
    while (n--)
        *a++ = o2a_txt(*o++);
}

/* ---- SHELL ---- */
void API DragAcceptFiles(HWND h, BOOL on) { (void)h; (void)on; }
WORD API DragQueryFile(WORD hd, WORD i, LPSTR buf, WORD n)
{
    (void)hd; (void)i; (void)n;
    if (buf)
        buf[0] = 0;
    return 0;
}
void API DragFinish(WORD hd) { (void)hd; }

/* ShellAbout: about.c */

/* ---- GDI: Drucker (CreateDC, Escape ...) in print.c ---- */

/* ---- USER: wsprintf (cdecl, Argumente auf dem Stapel des Programms) ---- */
static WORD fmtv(LPSTR out, LPCSTR f, const BYTE FAR *ap)
{
    static char num[16];
    WORD o = 0;
    while (*f && o < 1023) {
        BYTE left = 0, zero = 0, lng = 0, alt = 0, c;
        short wd = 0, prec = -1, n = 0, i;
        LPCSTR s;
        if (*f != '%') {
            out[o++] = *f++;
            continue;
        }
        f++;
        if (*f == '-') { left = 1; f++; }
        if (*f == '#') { alt = 1; f++; }       /* 0x/0X vor x/X       */
        if (*f == '0') { zero = 1; f++; }
        while (*f >= '0' && *f <= '9') wd = wd * 10 + (*f++ - '0');
        if (*f == '.') {
            prec = 0;
            for (f++; *f >= '0' && *f <= '9'; f++) prec = prec * 10 + (*f - '0');
        }
        if (*f == 'l' || *f == 'L') { lng = 1; f++; }
        else if (*f == 'h' || *f == 'H') f++;   /* %hs: wie Windows       */
        c = *f;
        if (!c)                                 /* '%' am Ende           */
            break;
        f++;
        s = num;
        switch (c) {
        case 'd': case 'i': case 'u': case 'x': case 'X': {
            DWORD v;
            BYTE neg = 0, base = (c == 'x' || c == 'X') ? 16 : 10;
            if (lng) { v = *(const DWORD FAR *)ap; ap += 4; }
            else { v = *(const WORD FAR *)ap; ap += 2; if (c == 'd' || c == 'i') v = (DWORD)(long)(short)v; }
            if ((c == 'd' || c == 'i') && (long)v < 0) { neg = 1; v = (DWORD)-(long)v; }
            i = sizeof(num) - 1;
            num[i] = 0;
            do {
                BYTE d = (BYTE)(v % base);
                num[--i] = (char)(d < 10 ? '0' + d : (c == 'x' ? 'a' : 'A') + d - 10);
                v /= base;
            } while (v && i > 1);
            while ((short)sizeof(num) - 1 - i < prec && i > 3)
                num[--i] = '0';                 /* Genauigkeit = Mindestzahl */
            if (neg) num[--i] = '-';
            if (alt && base == 16 && *(num + i) != '0') {
                num[--i] = c;                   /* 'x' bzw. 'X'          */
                num[--i] = '0';
            }
            s = num + i;
            n = fstrlen(s);
            break;
        }
        case 'c':
            num[0] = (char)*(const WORD FAR *)ap; ap += 2;
            num[1] = 0;
            n = 1;
            break;
        case 's':
            s = *(LPCSTR const FAR *)ap; ap += 4;
            if (!s) s = "(null)";
            n = fstrlen(s);
            if (prec >= 0 && n > prec) n = prec;
            break;
        case '%':
            num[0] = '%'; num[1] = 0; n = 1;
            break;
        default:                                /* wie Windows: unbekannte */
            num[0] = c; num[1] = 0; n = 1;      /* Art (z. B. '+') als Text */
            break;
        }
        if (!left)
            for (i = n; i < wd && o < 1023; i++)
                out[o++] = (zero && c != 's') ? '0' : ' ';
        for (i = 0; i < n && o < 1023; i++)
            out[o++] = s[i];
        if (left)
            for (i = n; i < wd && o < 1023; i++)
                out[o++] = ' ';
    }
    out[o] = 0;
    return o;
}
short APIC _wsprintf(LPSTR out, LPCSTR fmt, ...)
{
    short r = fmtv(out, fmt, (const BYTE FAR *)&fmt + sizeof(fmt));
    if (w16_trace == 2) {                       /* Vollspur: Text dazu   */
        glogs("wsprintf ", fmt);
        glogs("  -> ", out);
    }
    return r;
}
short API wvsprintf(LPSTR out, LPCSTR fmt, const BYTE FAR *args)
{
    return fmtv(out, fmt, args);
}

/* ---- USER: registrierte Nachrichten (C000h..) ---- */
#define NRMSG 16
static WORD rmsg_sel;                   /* Namen [NRMSG][32], eigenes Segment */
#define RMSG(i) ((char FAR *)MKFP(rmsg_sel, (i) * 32))
WORD API RegisterWindowMessage(LPCSTR name)
{
    short i;
    if (!rmsg_sel) {                    /* DGROUP ist voll: erst bei Bedarf */
        if ((rmsg_sel = seg_new(NRMSG * 32)) == 0)
            return 0;
        fmemset(MKFP(rmsg_sel, 0), 0, NRMSG * 32);
    }
    for (i = 0; i < NRMSG && RMSG(i)[0]; i++)
        if (!fstricmp(RMSG(i), name))
            return 0xC100 + i;
    if (i == NRMSG)
        return 0;
    fstrncpy(RMSG(i), name, 32);
    return 0xC100 + i;
}

/* ---- Hilfe: WinHelp() -> WINHELP.EXE (docs/WINHELP.md, 12.12.2026) ----
   Auftraege (Befehl, Daten, Datei mit vollem Pfad, Stichwort) liegen in
   einem eigenen Segment; ein laufendes Hilfefenster (Klasse MS_WINHELP)
   bekommt WM_HLPREQ und holt sie mit GnHelpReq ab, sonst startet WinHelp
   X:\DOS\WINHELP.EXE, das beim Start abholt. Aufbau wie struct hlpreq in
   apps/task_winhelp.c. */
#define WM_HLPREQ   (0x0400 + 0x0700)
#define NHREQ       4
#define HREQ_SZ     296
#define NHUSER      8
static WORD hq_sel, hq_n;
static HWND hq_user[NHUSER];
static const char __far k_hlpcls[] = "MS_WINHELP";
static const char __far k_hlpexe[] = "C:\\DOS\\WINHELP.EXE";
static const char __far k_hlpfail[] = "WINHELP.EXE fehlt im Verzeichnis \\DOS - die Hilfe "
                                      "l\xE4\xDF" "t sich nicht anzeigen.";
char gui_drive(void);
WORD API OpenFile(LPCSTR name, BYTE FAR *of, WORD st);
HWND API FindWindow(LPCSTR cls, LPCSTR title);
BOOL API IsWindow(HWND h);
BOOL API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
WORD API WinExec(LPCSTR cmd, WORD show);

BOOL API WinHelp(HWND h, LPCSTR file, WORD cmd, DWORD data)
{
    BYTE FAR *of;                               /* hinter den Auftraegen */
    LPSTR nm;
    HWND w = FindWindow(k_hlpcls, 0);
    BYTE FAR *r;
    LPCSTR key = 0;
    short i;
    if (cmd == 2) {                             /* HELP_QUIT: Windows    */
                                                /* liest file nicht (CORINST */
                                                /* gibt einen alten Zeiger) */
        short left = 0;
        for (i = 0; i < NHUSER; i++) {
            if (hq_user[i] == h || (hq_user[i] && !IsWindow(hq_user[i])))
                hq_user[i] = 0;
            if (hq_user[i])
                left++;
        }
        if (w && !left)
            PostMessage(w, 0x0010, 0, 0);       /* WM_CLOSE */
        return 1;
    }
    if (cmd == 0x203)                           /* HELP_SETWINPOS        */
        return 1;
    glogs("WinHelp: ", file ? file : "");
    if (!hq_sel) {
        if ((hq_sel = seg_new(NHREQ * HREQ_SZ + 136 + 128)) == 0)
            return 0;
        fmemset(MKFP(hq_sel, 0), 0, NHREQ * HREQ_SZ);
    }
    of = (BYTE FAR *)MKFP(hq_sel, NHREQ * HREQ_SZ);
    nm = (LPSTR)MKFP(hq_sel, NHREQ * HREQ_SZ + 136);
    if (hq_n == NHREQ) {                        /* aeltesten verwerfen   */
        fmemmove(MKFP(hq_sel, 0), MKFP(hq_sel, HREQ_SZ), (NHREQ - 1) * HREQ_SZ);
        hq_n--;
    }
    r = (BYTE FAR *)MKFP(hq_sel, hq_n * HREQ_SZ);
    fmemset(r, 0, HREQ_SZ);
    *(WORD FAR *)r = cmd;
    if ((cmd == 0x101 || cmd == 0x102 || cmd == 0x105) && SELOF(data))
        key = (LPCSTR)data;                     /* KEY, COMMAND, PARTIALKEY */
    else if (cmd == 0x201 && SELOF(data)) {     /* MULTIKEY: Liste, Text */
        key = (LPCSTR)data + 3;
        data = ((BYTE FAR *)data)[2];
    }
    *(DWORD FAR *)(r + 2) = key ? 0 : data;
    *(WORD FAR *)(r + 6) = h;
    if (file && SELOF(file) && *file) {         /* ohne ">Fenster", Pfad */
        for (i = 0; i < 127 && file[i] && file[i] != '>'; i++)
            nm[i] = file[i];
        nm[i] = 0;
        if (OpenFile(nm, of, 0x4000) != 0xFFFF)  /* OF_EXIST: wie Windows */
            fstrncpy((LPSTR)(r + 8), (LPCSTR)(of + 8), 128);
        else
            fstrncpy((LPSTR)(r + 8), nm, 128);
    }
    if (key)
        fstrncpy((LPSTR)(r + 136), key, 160);
    hq_n++;
    for (i = 0; i < NHUSER && hq_user[i] != h; i++)    /* Benutzer merken */
        ;
    if (i == NHUSER)
        for (i = 0; i < NHUSER && hq_user[i]; i++)
            ;
    if (i < NHUSER)
        hq_user[i] = h;
    if (w) {
        PostMessage(w, WM_HLPREQ, 0, 0);
        return 1;
    }
    fstrncpy(nm, k_hlpexe, 128);
    nm[0] = gui_drive();
    if (WinExec(nm, 1) < 32) {
        hq_n = 0;
        MessageBox(h, k_hlpfail, "Hilfe", 0x30);
        return 0;
    }
    return 1;
}

/* WINHELP.EXE holt den naechsten Auftrag -> 1, 0 = keiner da */
WORD API GnHelpReq(BYTE FAR *buf, WORD n)
{
    if (!hq_n || !hq_sel)
        return 0;
    fmemcpy(buf, MKFP(hq_sel, 0), n < HREQ_SZ ? n : HREQ_SZ);
    hq_n--;
    if (hq_n)
        fmemmove(MKFP(hq_sel, 0), MKFP(hq_sel, HREQ_SZ), hq_n * HREQ_SZ);
    return 1;
}

/* Text mit Tabulatoren (USER) wie Windows 3.1 (R_TXT Ausmass.tab*):
   mehrere Stopps aus der Tabelle (relativ zu org), danach und ohne
   Tabelle alle 8 mittlere Zeichenbreiten - gemessen ueber A-Z und a-z,
   gerundet -, ein einzelner Wert ist der Abstand. Ergebnis Breite und
   Zeichenhoehe der Schrift */
BOOL  API TextOut(HDC h, short x, short y, LPCSTR s, short n);
DWORD API GetTextExtent(HDC h, LPCSTR s, short n);
BOOL  API GetTextMetrics(HDC h, void FAR *tm);
static const char __far tab_az[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
static DWORD tab_text(HDC dc, short x, short y, LPCSTR s, short n, short nt,
                      short FAR *tabs, short org, BYTE draw)
{
    short i, a = 0, px = x, tw = 0, tm[16];
    for (i = 0; i <= n; i++) {
        if (i == n || s[i] == '\t') {
            if (i > a) {
                if (draw)
                    TextOut(dc, px, y, s + a, i - a);
                px += LOWORD(GetTextExtent(dc, s + a, i - a));
            }
            if (i < n) {
                short k, st = 0, rel = px - org;
                for (k = 0; nt > 1 && k < nt && tabs; k++)
                    if (tabs[k] > rel) { st = tabs[k]; break; }
                if (!st) {
                    tw = (nt == 1 && tabs) ? tabs[0] : 0;
                    if (tw <= 0)
                        tw = 8 * (short)((LOWORD(GetTextExtent(dc, tab_az, 52)) + 26) / 52);
                    if (tw <= 0)
                        tw = 8;
                    st = (short)(((WORD)rel / (WORD)tw + 1) * (WORD)tw);   /* vorzeichenlos */
                }
                px = org + st;
            }
            a = i + 1;
        }
    }
    GetTextMetrics(dc, (void FAR *)tm);
    return MAKELONG(px - x, tm[0]);
}
DWORD API TabbedTextOut(HDC dc, short x, short y, LPCSTR s, short n, short nt,
                        short FAR *tabs, short org)
{
    return tab_text(dc, x, y, s, n, nt, tabs, org, 1);
}
DWORD API GetTabbedTextExtent(HDC dc, LPCSTR s, short n, short nt, short FAR *tabs)
{
    return tab_text(dc, 0, 0, s, n, nt, tabs, 0, 0);
}

/* KEYBOARD.132: Codepage der Tastatur = aktive Codepage des Systems */
short API GetKBCodePage(void)
{
    WORD cp = fapi_call(FAPI_CODEPAGE, 0, 0, 0);
    return NK_FAILED(cp) || !cp ? 437 : (short)cp;
}


/* ---- fuer Write & Co. ---- */
WORD atom_add(LPCSTR s);
WORD API RegisterClipboardFormat(LPCSTR name) { return atom_add(name); }
/* Taste zu einem Zeichen, deutsche Belegung wie KBDGR von Windows 3.1:
   Hochbyte 1 = Umschalt, 6 = AltGr (Strg+Alt); Zeichen in ANSI.
   Buchstaben nach Zeichen (z -> VK_Z, wie Windows), uebrige Tasten mit
   den VK_OEM-Nummern der deutschen Tastatur (Win16-Vergleichstest R_USER) */
static const struct { BYTE ch; WORD vk; } __far vk_gr[] = {
    { 0xDF, 0x0DB }, { 0xFC, 0x0BA }, { 0x2B, 0x0BB }, { 0x23, 0x0BF },
    { 0xF6, 0x0C0 }, { 0xE4, 0x0DE }, { 0x3C, 0x0E2 }, { 0x2C, 0x0BC },
    { 0x2E, 0x0BE }, { 0x2D, 0x0BD }, { 0x21, 0x131 }, { 0x22, 0x132 },
    { 0xA7, 0x133 }, { 0x24, 0x134 }, { 0x25, 0x135 }, { 0x26, 0x136 },
    { 0x2F, 0x137 }, { 0x28, 0x138 }, { 0x29, 0x139 }, { 0x3D, 0x130 },
    { 0x3F, 0x1DB }, { 0xDC, 0x1BA }, { 0x2A, 0x1BB }, { 0x27, 0x1BF },
    { 0xD6, 0x1C0 }, { 0xC4, 0x1DE }, { 0x3E, 0x1E2 }, { 0x3B, 0x1BC },
    { 0x3A, 0x1BE }, { 0x5F, 0x1BD }, { 0xB0, 0x1DC }, { 0xB2, 0x632 },
    { 0xB3, 0x633 }, { 0x7B, 0x637 }, { 0x5B, 0x638 }, { 0x5D, 0x639 },
    { 0x7D, 0x630 }, { 0x5C, 0x6DB }, { 0x40, 0x651 }, { 0x7E, 0x6BB },
    { 0x7C, 0x6E2 }, { 0xB5, 0x64D },
};
WORD API VkKeyScan(WORD ch)
{
    BYTE c = (BYTE)ch;
    WORD i;
    for (i = 0; i < sizeof(vk_gr) / sizeof(vk_gr[0]); i++)
        if (vk_gr[i].ch == c)
            return vk_gr[i].vk;
    if (c >= 'a' && c <= 'z')
        return c - 32;
    if (c >= 'A' && c <= 'Z')
        return 0x100 | c;
    if (c >= '0' && c <= '9' || c == ' ' || c == 8 || c == 9 || c == 13 || c == 27)
        return c;
    return 0xFFFF;
}

/* Schriften wie die Rasterschriften von Windows 3.1 (gezeichnet wird mit
   der Systemschrift; Write & Co. brauchen proportionale Familien):
   Name, Familie|Abstand (lfPitchAndFamily), Zeichensatz */
static const struct { const char *n; BYTE pf, cs; } fonts[] = {
    { "System",        0x22, 0 },               /* FF_SWISS, variabel   */
    { "MS Sans Serif", 0x22, 0 },
    { "MS Serif",      0x12, 0 },               /* FF_ROMAN             */
    { "Courier",       0x31, 0 },               /* FF_MODERN, fest      */
    { "Small Fonts",   0x22, 0 },
    { "Symbol",        0x52, 2 },               /* FF_DECORATIVE        */
    { "Terminal",      0x31, 0xFF },            /* OEM                  */
};
#define EF_COUR 3                       /* Plaetze in fonts[]            */
#define EF_SYM  5
static BYTE ef_lf[50], ef_tm[31];
#include "ttf.h"
/* Teiltext ohne Gross/klein */
static int fstrstr_i(LPCSTR s, const char *t)
{
    WORD i, k;
    for (i = 0; s[i]; i++) {
        for (k = 0; t[k]; k++) {
            char a = s[i + k], b = t[k];
            if (a >= 'a' && a <= 'z') a -= 32;
            if (b >= 'a' && b <= 'z') b -= 32;
            if (a != b)
                break;
        }
        if (!t[k])
            return 1;
    }
    return 0;
}
static WORD ef_w[7];
void tm_fill(BYTE FAR *tm);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL  API DeleteObject(HGDIOBJ o);
HGDIOBJ API CreateFontIndirect(const void FAR *lf);
short API GetDeviceCaps(HDC h, short i);
short API MulDiv(short a, short b, short c);
HDC   API GetDC(HWND h);
short API ReleaseDC(HWND w, HDC h);
static BYTE ef_dev;
/* Drucker: Aufloesung im TEXTMETRIC (tmDigitizedAspectX/Y)              */
static void ef_asp(HDC h)
{
    *(short *)(ef_tm + 27) = GetDeviceCaps(h, 88);
    *(short *)(ef_tm + 29) = GetDeviceCaps(h, 90);
}
static short ef_call(DWORD proc, DWORD data, WORD typ)
{
    ef_w[0] = SELOF((void FAR *)ef_lf); ef_w[1] = OFFOF((void FAR *)ef_lf);
    ef_w[2] = SELOF((void FAR *)ef_tm); ef_w[3] = OFFOF((void FAR *)ef_tm);
    ef_w[4] = typ;
    ef_w[5] = HIWORD(data); ef_w[6] = LOWORD(data);
    return (short)call16((void FAR *)proc,
                         cur_task >= 0 ? wt[cur_task].hinst : 0, 7, ef_w);
}
/* Skalierbare Schriften meldet Windows 3.1 in 32 Punkt Geviert je 96 dpi
   des Geraets (Schirm: Hoehe 36, HP LaserJet mit 300 dpi: 112 - in WfW
   gemessen, R_PRN PRN.Schrift); lfHeight = tmHeight, lfWidth =
   tmAveCharWidth, auf einem Drucker zusaetzlich DEVICE_FONTTYPE */
static void ef_size(HDC h, int face)
{
    HDC d = h ? h : GetDC(0);
    HGDIOBJ f, o;
    ef_dev = 0;
    ((short *)ef_lf)[0] = -MulDiv(32, GetDeviceCaps(d, 90), 96);   /* LOGPIXELSY */
    f = CreateFontIndirect((void FAR *)ef_lf);
    o = f ? SelectObject(d, f) : 0;
    tm_fill(ef_tm);
    if (o) {
        tt_nurmass = (BYTE)(face >= 0);         /* -1: Hoehen bleiben, wie sie sind */
        GetTextMetrics(d, (void FAR *)ef_tm);
        tt_nurmass = 0;
        SelectObject(d, o);
        /* EnumFonts nennt gerundete Hoehen, keine aus VDMX */
        tt_enummet(face, MulDiv(32, GetDeviceCaps(d, 90), 96), (short FAR *)ef_tm);
    }
    if (f)
        DeleteObject(f);
    ((short *)ef_lf)[0] = ((short *)ef_tm)[0];
    ((short *)ef_lf)[1] = ((short *)ef_tm)[5];
    if (GetDeviceCaps(d, 2) == 2)               /* TECHNOLOGY: Drucker   */
        ef_dev = 2;
    if (!h)
        ReleaseDC(0, d);
}
static const char __far tt_sec[] = "TrueType", __far tt_only[] = "TTOnly";
short API EnumFonts(HDC h, LPCSTR face, DWORD proc, DWORD data)
{
    short r = 1;
    WORD i;
    BYTE drk = (BYTE)(h && GetDeviceCaps(h, 2) == 2);   /* TECHNOLOGY: Drucker */
    /* "Nur TrueType-Schriften anzeigen": Listen ohne Rasterschriften, mit
       Namen gefragt gibt es sie weiter */
    BYTE tto = (BYTE)(!face && GetProfileInt(tt_sec, tt_only, 0));
    if (!proc)
        return 0;
    /* Drucker: statt der Rasterschriften des Bildschirms die Geraeteschrift
       Courier wie beim HP LaserJet - 10 Zeichen/Zoll mit 12 Punkt und 12 mit
       10 Punkt, ohne Namen nur die erste (gemessen an Windows 3.11; vorher
       bot PRNTTEST "Courier 3" an). Gezeichnet wird Courier New */
    for (i = 0; drk && r && i < 4 && (!i || face); i++) {
        short y = GetDeviceCaps(h, 90), x = GetDeviceCaps(h, 88);
        if (face && fstricmp(face, fonts[EF_COUR].n))
            break;
        fmemset((void FAR *)ef_lf, 0, sizeof(ef_lf));
        tm_fill(ef_tm);
        ((short *)ef_tm)[0] = ((short *)ef_lf)[0] = MulDiv(y, i & 2 ? 10 : 12, 72);
        ((short *)ef_tm)[1] = ((short *)ef_tm)[0] * 3 / 4;
        ((short *)ef_tm)[2] = ((short *)ef_tm)[0] - ((short *)ef_tm)[1];
        ((short *)ef_tm)[3] = ((short *)ef_tm)[4] = 0;
        ((short *)ef_tm)[5] = ((short *)ef_tm)[6] = ((short *)ef_lf)[1] = x / (i & 2 ? 12 : 10);
        ((short *)ef_tm)[7] = ((short *)ef_lf)[4] = i & 1 ? 700 : 400;
        ef_lf[14] = 2; ef_lf[15] = 1;           /* OUT_CHARACTER, CLIP_CHARACTER */
        ef_lf[17] = 0x31;
        ef_tm[23] = 0x38;                       /* FF_MODERN, TMPF_DEVICE */
        fstrncpy((LPSTR)(ef_lf + 18), fonts[EF_COUR].n, 32);
        ef_asp(h);
        r = ef_call(proc, data, 3);             /* RASTER_ + DEVICE_FONTTYPE */
    }
    for (i = 0; i < sizeof(fonts) / sizeof(fonts[0]) && r; i++) {
        if (face && fstricmp(face, fonts[i].n))
            continue;
        if (drk ? i != EF_SYM : tto)
            continue;
        fmemset((void FAR *)ef_lf, 0, sizeof(ef_lf));
        ((short *)ef_lf)[0] = FONT_H;           /* lfHeight             */
        ((short *)ef_lf)[1] = FONT_W;           /* lfWidth              */
        ((short *)ef_lf)[4] = 400;              /* lfWeight             */
        ef_lf[13] = fonts[i].cs;                /* lfCharSet            */
        ef_lf[17] = fonts[i].pf;                /* lfPitchAndFamily     */
        fstrncpy((LPSTR)(ef_lf + 18), fonts[i].n, 32);
        tm_fill(ef_tm);
        if (drk) {                              /* Symbol: skalierbar    */
            ef_size(h, -1);
            ef_asp(h);
        }
        ef_tm[23] = (BYTE)((fonts[i].pf & 0xF0) | ((fonts[i].pf & 3) == 2));  /* Bit 0 = variabel */
        ef_tm[24] = fonts[i].cs;
        r = ef_call(proc, data, drk ? 6 : 1);  /* RASTER_FONTTYPE     */
    }
    /* TrueType- und Type-1-Familien (gui/ttf.c, t1.c), jede einmal;
       dahinter die Grundschriften, die nur ueber den Ersatz da sind */
    for (i = 0; r; i++) {
        LPCSTR fam;
        BYTE st, pf;
        WORD k;
        if ((short)i < tt_nface()) {
            fam = tt_facename(i);
            st = tt_facestyle(i);
            if (!fam[0])                        /* RemoveFontResource   */
                continue;
            for (k = 0; k < i; k++)
                if (!fstricmp(tt_facename(k), fam))
                    break;
            if (k < i)
                continue;
            if ((st & 0x40) && drk)
                continue;
            if ((st & 0x40) && tto)
                continue;
            if (st & 0x40) {                    /* Rasterschrift (.FON): */
                if (face && fstricmp(face, fam))    /* jede Groesse,     */
                    continue;                   /* ohne Namen die erste  */
                for (k = 0; r && tt_rsenum(i, k, ef_lf, ef_tm); k++) {
                    r = ef_call(proc, data, 1); /* RASTER_FONTTYPE      */
                    if (!face)
                        break;
                }
                continue;
            }
        } else if ((fam = tt_alias(i - tt_nface(), &st)) == 0)
            break;
        else if (!fam[0])
            continue;
        if (face && fstricmp(face, fam))
            continue;
        pf = (st & 0x20) ? 0x50 : (st & 0x10) ? 0x30 :
             (fstrstr_i(fam, "Times") || fstrstr_i(fam, "Roman")) ? 0x10 : 0x20;
        pf |= (st & 0x10) ? 1 : 2;
        fmemset((void FAR *)ef_lf, 0, sizeof(ef_lf));
        ((short *)ef_lf)[4] = 400;
        ef_lf[13] = (st & 0x20) ? 2 : 0;
        ef_lf[14] = 3;                          /* OUT_STROKE_PRECIS    */
        ef_lf[15] = 2;                          /* CLIP_STROKE_PRECIS   */
        ef_lf[16] = 1;                          /* DRAFT_QUALITY        */
        ef_lf[17] = pf;
        fstrncpy((LPSTR)(ef_lf + 18), fam, 32);
        ef_size(h, tt_find(fam, 0));
        if (drk)
            ef_asp(h);
        ef_tm[23] = (BYTE)((pf & 0xF0) | ((st & 0x10) ? 0 : 1) | ((st & 0x80) ? 2 : 2 | 4));
        ef_tm[24] = ef_lf[13];
        r = ef_call(proc, data, (st & 0x80) ? 0 : 4 | ef_dev); /* Type 1: kein TrueType */
    }
    return r;
}
/* Namen aller Schriftfamilien fuer eigene Programme (GuiFontList): je Familie
   ein Byte Art (80h, Bit 0 TrueType/Type 1, Bit 1 Symbolschrift, Bit 2 feste
   Breite, Bit 3 Zeichensatz OEM), der Name und 0; am Ende noch eine 0. Was
   nicht mehr in n Byte passt, fehlt. Ergebnis: Anzahl */
WORD API GnFontList(LPSTR b, WORD n)
{
    WORD i, k, o = 0, cnt = 0, nt = tt_nface(), nf = sizeof(fonts) / sizeof(fonts[0]);
    LPCSTR s;
    BYTE st, a;
    for (i = 0; ; i++) {                /* Dateien, eingebaute, Ersatznamen */
        if (i >= nt && i < nt + nf) {
            k = i - nt;
            if (k == EF_SYM)                    /* ohne Datei keine Symbole */
                continue;
            s = fonts[k].n;
            a = (BYTE)(0x80 | (fonts[k].pf & 1 ? 4 : 0) | (fonts[k].cs == 0xFF ? 8 : 0));
        } else {
            if (i < nt) {
                s = tt_facename(i);
                st = tt_facestyle(i);
            } else if ((s = tt_alias(i - nt - nf, &st)) == 0)
                break;
            a = (BYTE)(0x80 | (st & 0x40 ? 0 : 1) | (st & 0x20 ? 2 : 0) | (st & 0x10 ? 4 : 0));
        }
        if (!s[0])
            continue;
        for (k = 0; k < o && fstricmp(b + k + 1, s); k++)   /* jede einmal */
            while (b[k])
                k++;
        if (k < o)
            continue;
        k = 0;
        while (s[k])
            k++;
        if (k + 3 > n - o)
            break;
        b[o] = (char)a;
        fstrncpy(b + o + 1, s, k + 1);
        o += k + 2;
        cnt++;
    }
    if (n)
        b[o] = 0;
    return cnt;
}
/* EnumFontFamilies (GDI.330): gleiche Rueckrufe, je Familie */
short API EnumFontFamilies(HDC h, LPCSTR fam, DWORD proc, DWORD data)
{
    return EnumFonts(h, fam, proc, data);
}

/* a = a und b: groesseres links/oben, kleineres rechts/unten. Laeuft je
   Rechteck jeder Ausgabe - in C lud Watcom ES fuer jeden Wert neu.
   Hier statt in gdi.c, sonst setzt Watcom sie dort ueberall ein (GDI2_TEXT
   ist fast voll) */
void rand_(RECT FAR *a, const RECT FAR *b);
#pragma aux rand_ = "push ds" "mov ds,dx" \
    "mov ax,[si]" "cmp ax,es:[di]" "jle l1" "mov es:[di],ax" \
    "l1: mov ax,[si+2]" "cmp ax,es:[di+2]" "jle l2" "mov es:[di+2],ax" \
    "l2: mov ax,[si+4]" "cmp ax,es:[di+4]" "jge l3" "mov es:[di+4],ax" \
    "l3: mov ax,[si+6]" "cmp ax,es:[di+6]" "jge l4" "mov es:[di+6],ax" \
    "l4: pop ds" parm [es di] [dx si] modify exact [ax];
void rect_and(RECT FAR *a, const RECT FAR *b)
{
    rand_(a, b);
}

