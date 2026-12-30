/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CLIPBRD - Ablage-Betrachter der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf nach dem Vorbild der Zwischenablage von Windows 3.1:
 * zeigt den Inhalt und zieht bei jeder Aenderung nach (Betrachterkette),
 * Format waehlbar, Loeschen, Speichern und Laden als .CLP (Format nach
 * dem Windows-3.1-SDK, Programmer's Reference Band 4, Kapitel 2).
 *
 * Seit 6.9 ein FAPI-Programm (vorher Win16). Bilder und Metadateien bleiben
 * in der Oberflaeche: sie zeichnet (GuiDrawClipboard) und gibt jedes Format
 * in Dateiform heraus (GuiGetClipboardFlat).
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"

#define ID_OPEN   1
#define ID_SAVE   2
#define ID_EXIT   3
#define ID_CLEAR  4
#define ID_INFO   5
#define ID_AUTO   100                   /* dahinter je Format eins        */
#define MAXFMT    40
#define CLP_ID    0xC350
#define NAMELEN   79
#define CHUNK     4096
#define FILTER    "Zwischenablage|*.CLP|Alle Dateien|*.*"
#define TITLE     "Zwischenablage"

#define WM_QUERYNEWPALETTE 0x030F
#define WM_PALETTECHANGED  0x0311

struct clphdr { WORD id, n; };
struct clpent { WORD id; DWORD len, off; char name[NAMELEN]; };     /* 89 Byte */

static HWND hmain, hnext;
static HMENU mview;
static WORD want;                       /* gewaehlt, 0 = automatisch      */
static WORD shown;                      /* gerade gezeigt                 */
static WORD fid[MAXFMT];                /* Formate im Menue               */
static WORD nfid;
static short px, py, maxx, maxy;        /* Bildlauf in Punkten            */
static char file[128], ofile[128], line[128];
static BYTE buf[CHUNK];
static struct clpent ent;

static void err(const char *s)
{
    GuiMessageBox(hmain, s, TITLE, MB_OK | MB_ICONEXCLAMATION);
}
static BOOL ask(const char *s)
{
    return GuiMessageBox(hmain, s, TITLE, MB_YESNO | MB_ICONQUESTION) == IDYES;
}
static void wait(BOOL on) { GuiSetCursor(GuiLoadCursor(on ? IDC_WAIT : IDC_ARROW)); }

/* ---- Formate -------------------------------------------------------------- */
static void fmt_name(WORD f, char *d, short n)
{
    static const char hx[] = "0123456789ABCDEF";
    const char *s = 0;
    switch (f) {
    case CF_TEXT: s = "&Text"; break;
    case CF_BITMAP: s = "&Bild\0\0"; break;
    case CF_METAFILEPICT: s = "&Metadatei"; break;
    case CF_SYLK: s = "SYLK"; break;
    case CF_DIF: s = "DIF"; break;
    case CF_TIFF: s = "TIFF"; break;
    case CF_OEMTEXT: s = "&DOS-Text"; break;
    case CF_DIB: s = "Bild, &ger\xE4teunabh\xE4ngig"; break;
    case CF_PALETTE: s = "&Palette"; break;
    case CF_PENDATA: s = "Pen"; break;
    case CF_RIFF: s = "RIFF"; break;
    case CF_WAVE: s = "&Klang\0\0\0\0\0"; break;
    case CF_OWNERDISPLAY: s = "Vom Besitzer gezeichnet"; break;
    case CF_DSPTEXT: s = "DSP Text"; break;
    case CF_DSPBITMAP: s = "DSP Bitmap"; break;
    case CF_DSPMETAFILEPICT: s = "DSP Picture"; break;
    }
    if (s)
        scopy(d, s, n);
    else if (!GuiGetClipboardFormatName(f, d, n)) {
        d[0] = hx[f >> 12];
        d[1] = hx[f >> 8 & 15];
        d[2] = hx[f >> 4 & 15];
        d[3] = hx[f & 15];
        d[4] = 0;
    }
}

/* was gezeigt wird, wenn nichts gewaehlt ist, in dieser Reihenfolge */
static const WORD best[] = { CF_OWNERDISPLAY, CF_TEXT, CF_DSPTEXT, CF_BITMAP, CF_DSPBITMAP,
                             CF_DIB, CF_METAFILEPICT, CF_DSPMETAFILEPICT, CF_PALETTE, CF_OEMTEXT };
#define NBEST (sizeof(best) / sizeof(best[0]))

static BOOL can_show(WORD f)
{
    WORD i;
    for (i = 0; i < NBEST; i++)
        if (best[i] == f)
            return 1;
    return 0;
}

/* Menue "Anzeige" und das gezeigte Format neu bestimmen. Erst oeffnen, dann
   das Menue leeren: das Oeffnen kann selbst eine Aenderung melden (Text
   aus dem Textmodus) und fuehrt dann noch einmal hierher */
static void formats(void)
{
    WORD f = 0, i, j;
    BOOL op = GuiOpenClipboard(hmain);
    while (GuiGetMenuItemCount(mview) > 0)
        GuiDeleteMenu(mview, 0, MF_BYPOSITION);
    GuiAppendMenu(mview, MF_STRING, ID_AUTO, "&Automatisch");
    nfid = 0;
    shown = 0;
    if (!op)
        return;
    while (nfid < MAXFMT && (f = GuiEnumClipboardFormats(f)) != 0) {
        if (!nfid)
            GuiAppendMenu(mview, MF_SEPARATOR, 0, 0);
        fid[nfid++] = f;
        fmt_name(f, line, 60);
        GuiAppendMenu(mview, MF_STRING | (can_show(f) ? 0 : MF_GRAYED), ID_AUTO + nfid, line);
        if (f == want)
            shown = f;
    }
    GuiCloseClipboard();
    if (!shown) {
        want = 0;
        for (i = 0; i < NBEST && !shown; i++)
            for (j = 0; j < nfid; j++)
                if (fid[j] == best[i])
                    shown = best[i];
    }
    if (!want)
        GuiCheckMenuItem(mview, ID_AUTO, MF_CHECKED);
    for (i = 0; i < nfid; i++)
        if (want && fid[i] == want)
            GuiCheckMenuItem(mview, ID_AUTO + 1 + i, MF_CHECKED);
}

/* ---- Bildlauf --------------------------------------------------------------- */
static void bars(void)
{
    RECT r;
    DWORD e = shown ? GuiGetClipboardExtent(hmain, shown) : 0;
    short w = LOWORD(e), y = HIWORD(e), i;
    for (i = 0; i < 2; i++) {           /* eine Leiste nimmt der anderen Platz */
        GuiGetClientRect(hmain, &r);
        maxx = w > r.right ? w - r.right : 0;
        maxy = y > r.bottom ? y - r.bottom : 0;
        GuiSetScrollRange(hmain, SB_HORZ, 0, maxx, 0);
        GuiSetScrollRange(hmain, SB_VERT, 0, maxy, 0);
    }
    if (px > maxx) px = maxx;
    if (py > maxy) py = maxy;
    GuiSetScrollPos(hmain, SB_HORZ, px, 1);
    GuiSetScrollPos(hmain, SB_VERT, py, 1);
}

static void changed(void)
{
    px = py = 0;
    formats();
    bars();
    GuiInvalidateRect(hmain, 0, 1);
}

static void scroll(short bar, WORD code, short pos)
{
    RECT r;
    short *p = bar == SB_HORZ ? &px : &py, max = bar == SB_HORZ ? maxx : maxy, o = *p, page;
    long n = o;
    GuiGetClientRect(hmain, &r);
    page = (bar == SB_HORZ ? r.right : r.bottom) - 16;
    if (page < 16) page = 16;
    switch (code) {
    case SB_LINEUP: n -= 16; break;
    case SB_LINEDOWN: n += 16; break;
    case SB_PAGEUP: n -= page; break;
    case SB_PAGEDOWN: n += page; break;
    case SB_THUMBPOSITION:
    case SB_THUMBTRACK: n = pos; break;
    case SB_TOP: n = 0; break;
    case SB_BOTTOM: n = max; break;
    }
    if (n > max) n = max;
    if (n < 0) n = 0;
    if (n == o)
        return;
    *p = (short)n;
    GuiSetScrollPos(hmain, bar, *p, 1);
    GuiScrollWindow(hmain, bar == SB_HORZ ? o - *p : 0, bar == SB_VERT ? o - *p : 0, 0, 0);
    GuiUpdateWindow(hmain);
}

static void paint(void)
{
    PAINTSTRUCT ps;
    RECT r;
    const char *s = 0;
    HDC dc = GuiBeginPaint(hmain, &ps);
    if (!shown)
        s = nfid ? "Der Inhalt der Zwischenablage l\xE4\xDFt sich nicht anzeigen."
                 : "Die Zwischenablage ist leer.";
    else if (!GuiDrawClipboard(hmain, dc, shown, -px, -py, &ps.rcPaint) &&
             shown != CF_OWNERDISPLAY)
        s = "Das Programm hat die Daten nicht geliefert.";
    if (s) {
        GuiGetClientRect(hmain, &r);
        r.top += 8;
        GuiDrawTextB(dc, s, -1, &r, DT_CENTER | DT_WORDBREAK);
    }
    GuiEndPaint(hmain, &ps);
}

/* ---- .CLP ------------------------------------------------------------------- */
static BOOL put(WORD h, DWORD off, const void *p, WORD n)
{
    return !DosSeek(h, &off) && DosWrite(h, p, n) == n;
}
static BOOL get(WORD h, DWORD off, void *p, WORD n)
{
    return !DosSeek(h, &off) && DosRead(h, p, n) == n;
}
static void clr(void)
{
    WORD i;
    for (i = 0; i < sizeof(ent); i++)
        ((BYTE *)&ent)[i] = 0;
}

static BOOL write(WORD h)
{
    static struct clphdr hd;
    WORD i, k = 0, m = nfid, n;
    DWORD off, o;
    /* zu einem Bild das geraeteunabhaengige dazu, damit die Datei auch mit
       anderer Farbtiefe lesbar bleibt */
    if (GuiIsClipboardFormatAvailable(CF_BITMAP) && !GuiIsClipboardFormatAvailable(CF_DIB) &&
        m < MAXFMT)
        fid[m++] = CF_DIB;
    hd.id = CLP_ID;
    hd.n = 0;
    off = sizeof(hd) + m * sizeof(ent);
    clr();
    if (!put(h, 0, &hd, sizeof(hd)))
        return 0;
    for (i = 0; i < m; i++)                     /* Platz fuers Verzeichnis */
        if (!put(h, sizeof(hd) + i * sizeof(ent), &ent, sizeof(ent)))
            return 0;
    for (i = 0; i < m; i++) {
        clr();
        ent.id = fid[i];
        ent.off = off;
        ent.len = ent.id == CF_OWNERDISPLAY ? 0 : GuiGetClipboardFlatSize(ent.id);
        if (!ent.len)
            continue;
        for (o = 0; o < ent.len; o += n) {
            n = ent.len - o > CHUNK ? CHUNK : (WORD)(ent.len - o);
            if (GuiGetClipboardFlat(ent.id, o, buf, n) != n || !put(h, off + o, buf, n))
                return 0;
        }
        if (ent.id >= 0xC000)
            GuiGetClipboardFormatName(ent.id, ent.name, NAMELEN);
        if (!put(h, sizeof(hd) + k * sizeof(ent), &ent, sizeof(ent)))
            return 0;
        off += ent.len;
        k++;
    }
    hd.n = k;
    return put(h, 0, &hd, sizeof(hd));
}

static void save(void)
{
    WORD h;
    BOOL ok;
    if (!GuiCountClipboardFormats()) {
        err("Die Zwischenablage ist leer.");
        return;
    }
    scopy(line, file, sizeof(line));
    if (!GuiFileDialog(hmain, 1, "Speichern unter", FILTER, line, sizeof(line)) || !line[0])
        return;
    scopy(file, line, sizeof(file));
    if (!GuiOpenClipboard(hmain)) {
        err("Ein anderes Programm benutzt gerade die Zwischenablage.");
        return;
    }
    GuiAnsiToOem(file, ofile);
    h = DosCreate(ofile);
    if (FAPI_FAILED(h)) {
        GuiCloseClipboard();
        err("Die Datei l\xE4\xDFt sich nicht anlegen.");
        return;
    }
    wait(1);
    ok = write(h);
    if (FAPI_FAILED(DosClose(h)))
        ok = 0;
    GuiCloseClipboard();
    wait(0);
    if (!ok) {
        DosDelete(ofile);                       /* halbe Datei            */
        err("Fehler beim Schreiben (Datentr\xE4ger voll?).");
    }
}

/* ein Format aus der Datei in die Ablage */
static BOOL load_one(WORD h, WORD id)
{
    DWORD o;
    WORD n;
    for (o = 0; o < ent.len; o += n) {
        n = ent.len - o > CHUNK ? CHUNK : (WORD)(ent.len - o);
        if (!get(h, ent.off + o, buf, n) || !GuiSetClipboardFlat(id, ent.len, o, buf, n))
            return 0;
    }
    return 1;
}

static void load(const char *name)              /* ANSI                   */
{
    static struct clphdr hd;
    WORD h, i, k = 0, id;
    GuiAnsiToOem(name, ofile);
    h = DosOpen(ofile);
    if (FAPI_FAILED(h)) {
        err("Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen.");
        return;
    }
    if (!get(h, 0, &hd, sizeof(hd)) || hd.id != CLP_ID || !hd.n || hd.n > 200) {
        DosClose(h);
        err("Das ist keine Datei der Zwischenablage.");
        return;
    }
    if (GuiCountClipboardFormats() && !ask("Inhalt der Zwischenablage ersetzen?")) {
        DosClose(h);
        return;
    }
    if (!GuiOpenClipboard(hmain))
        err("Ein anderes Programm benutzt gerade die Zwischenablage.");
    else {
        wait(1);
        GuiEmptyClipboard();
        for (i = 0; i < hd.n && get(h, sizeof(hd) + i * sizeof(ent), &ent, sizeof(ent)); i++) {
            if (!ent.id || !ent.len || ent.off + ent.len < ent.off ||
                !get(h, ent.off + ent.len - 1, buf, 1))
                continue;                       /* reicht ueber das Ende  */
            ent.name[NAMELEN - 1] = 0;
            id = ent.id >= 0xC000 ? GuiRegisterClipboardFormat(ent.name) : ent.id;
            if (id && load_one(h, id))
                k++;
        }
        GuiCloseClipboard();
        wait(0);
        if (!k)
            err("Die Datei enth\xE4lt nichts Lesbares.");
    }
    DosClose(h);
}

/* ---- Fenster ------------------------------------------------------------------ */
static void clear(void)
{
    if (GuiCountClipboardFormats() && ask("Inhalt der Zwischenablage l\xF6schen?") &&
        GuiOpenClipboard(hmain)) {
        GuiEmptyClipboard();
        GuiCloseClipboard();
    }
}

static void command(WORD id)
{
    if (id >= ID_AUTO && id <= ID_AUTO + nfid) {
        want = id == ID_AUTO ? 0 : fid[id - ID_AUTO - 1];
        changed();
        return;
    }
    switch (id) {
    case ID_OPEN:
        scopy(line, file, sizeof(line));
        if (GuiFileDialog(hmain, 0, "\xD6" "ffnen", FILTER, line, sizeof(line)) && line[0]) {
            scopy(file, line, sizeof(file));
            load(file);
        }
        break;
    case ID_SAVE: save(); break;
    case ID_EXIT: GuiPostMessage(hmain, WM_CLOSE, 0, 0); break;
    case ID_CLEAR: clear(); break;
    case ID_INFO:
        GuiAbout(hmain, TITLE, "Zeigt, was kopiert wurde, und sichert es als .CLP.",
                 GuiExtractIcon("CLIPBRD.EXE", 0));
        break;
    }
}

static void key(WORD k)
{
    static const BYTE t[][3] = {
        { VK_UP, SB_VERT, SB_LINEUP }, { VK_DOWN, SB_VERT, SB_LINEDOWN },
        { VK_PRIOR, SB_VERT, SB_PAGEUP }, { VK_NEXT, SB_VERT, SB_PAGEDOWN },
        { VK_HOME, SB_VERT, SB_TOP }, { VK_END, SB_VERT, SB_BOTTOM },
        { VK_LEFT, SB_HORZ, SB_LINEUP }, { VK_RIGHT, SB_HORZ, SB_LINEDOWN } };
    WORD i;
    if (k == VK_DELETE)
        GuiPostMessage(hmain, WM_COMMAND, ID_CLEAR, 0);
    for (i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        if (t[i][0] == k)
            scroll(t[i][1], t[i][2], 0);
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD g;
    switch (m) {
    case WM_CREATE:
        hmain = h;
        return 0;
    case WM_DRAWCLIPBOARD:
        changed();
        if (hnext)
            GuiSendMessage(hnext, m, wp, lp);
        return 0;
    case WM_CHANGECBCHAIN:
        if (wp == hnext)
            hnext = LOWORD(lp);
        else if (hnext)
            GuiSendMessage(hnext, m, wp, lp);
        return 0;
    case WM_ACTIVATE:                   /* Text aus dem Textmodus meldet  */
        if (wp)                         /* sich erst beim Nachsehen       */
            GuiCountClipboardFormats();
        break;
    case WM_SIZE:
        if (wp != 1) {                  /* SIZE_MINIMIZED                 */
            bars();
            if (shown == CF_METAFILEPICT || shown == CF_DSPMETAFILEPICT || shown == CF_PALETTE ||
                !shown)
                GuiInvalidateRect(h, 0, 1);
        }
        return 0;
    case WM_PAINT:
        paint();
        return 0;
    case WM_QUERYNEWPALETTE:
    case WM_PALETTECHANGED:
        if (wp != h && shown && shown != CF_TEXT)
            GuiInvalidateRect(h, 0, 0);
        return 0;
    case WM_HSCROLL:
        scroll(SB_HORZ, wp, LOWORD(lp));
        return 0;
    case WM_VSCROLL:
        scroll(SB_VERT, wp, LOWORD(lp));
        return 0;
    case WM_KEYDOWN:
        key(wp);
        return 0;
    case WM_INITMENUPOPUP:
        g = GuiCountClipboardFormats() ? MF_ENABLED : MF_GRAYED;
        GuiEnableMenuItem(wp, ID_CLEAR, g);
        GuiEnableMenuItem(wp, ID_SAVE, g);
        return 0;
    case WM_COMMAND:
        command(wp);
        return 0;
    case WM_DESTROY:
        GuiChangeClipboardChain(h, hnext);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

/* laeuft schon: nach vorn holen */
static BOOL other(void)
{
    static char c[20];
    HWND h = GuiGetWindow(GuiGetDesktopWindow(), GW_CHILD);
    for (; h; h = GuiGetWindow(h, GW_HWNDNEXT)) {
        GuiGetClassName(h, c, sizeof(c));
        if (same(c, "ClipbrdWndClass")) {
            if (GuiIsIconic(h))
                GuiOpenIcon(h);
            GuiBringWindowToTop(h);
            return 1;
        }
    }
    return 0;
}

static HMENU popup(HMENU bar, const char *s)
{
    HMENU m = GuiCreatePopupMenu();
    GuiAppendMenu(bar, MF_POPUP, m, s);
    return m;
}
#define MI(m, id, t) GuiAppendMenu(m, MF_STRING, id, t)
#define MS(m) GuiAppendMenu(m, MF_SEPARATOR, 0, 0)

void main(void)
{
    static char args[FAPI_ARGLEN], a1[128];
    HMENU mb, m;
    if (!GuiInit("CLIPBRD")) {
        puts("CLIPBRD l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    DosGetArgs(args);
    if (*skip(args) == '"')
        word(skip(args), a1, sizeof(a1));
    else                                /* ein Name, auch mit Leerzeichen */
        scopy(a1, skip(args), sizeof(a1));
    if (other()) {                      /* einer reicht                   */
        GuiTerm();
        DosExit(0);
    }
    GuiRegisterClass("ClipbrdWndClass", mainproc, 0, COLOR_WINDOW + 1, 0, 0);
    mb = GuiCreateMenu();
    m = popup(mb, "&Datei");
    MI(m, ID_OPEN, "\xD6&ffnen...");
    MI(m, ID_SAVE, "Speichern &unter...");
    MS(m);
    MI(m, ID_EXIT, "&Beenden");
    m = popup(mb, "&Bearbeiten");
    MI(m, ID_CLEAR, "&L\xF6schen\tEntf");
    mview = popup(mb, "&Anzeige");
    m = popup(mb, "&Hilfe");
    GuiHelpMenu(m, HLP_CLIPBRD, 1);
    MS(m);
    MI(m, ID_INFO, "I&nfo...");
    GuiCreateWindow(0, "ClipbrdWndClass", TITLE, WS_OVERLAPPEDWINDOW | WS_HSCROLL | WS_VSCROLL,
                    CW_USEDEFAULT, 0, 420, 280, 0, mb, 0);
    hnext = GuiSetClipboardViewer(hmain);       /* meldet sich gleich     */
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    if (a1[0]) {
        GuiOemToAnsi(a1, file);
        load(file);
    }
    GuiRun();
    GuiTerm();
    DosExit(0);
}
