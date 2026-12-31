/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CONHOST - Textsitzung im Fenster der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Startet ein Text- oder DOS-Programm (CMD.EXE, COMMAND.COM, ...) mit
 * EXEC_WINDOW in einer eigenen Sitzung, die nicht nach vorn kommt, und
 * zeigt deren Textpuffer in einem Fenster - wie das Fenster einer DOS-
 * Anwendung im erweiterten Modus von Windows 3.x. Der Kernel gibt der
 * Sitzung die Tasten, solange das Fenster den Fokus hat (FAPI_VIOWIN);
 * Alt+Eingabe schaltet ins Vollbild und zurueck, Grafik geht nur im
 * Vollbild. Gezeichnet wird mit dem 8x16-Zeichensatz der Codepage (GDI:
 * OEM_FIXED_FONT). Endet das Programm, schliesst sich das Fenster.
 * PIF-Dateien (Programminformation, PIFEDIT) wertet dieses Programm aus:
 * CONHOST X.PIF, und fuer ein DOS-Programm X.EXE wie Windows 3.x X.PIF im
 * selben oder im Windows-Verzeichnis, sonst dort _DEFAULT.PIF.
 * Eigener Entwurf, FX-Prozess.
 */
#include "fapi.h"
#include "atgui.h"
#include "util.h"
#include "pif.h"

#define CW          8                   /* Zelle                          */
#define CH          16
#define MAXR        50
#define OEM_FIXED_FONT 10
#define VioWin(sub, s, p) fapi_call(FAPI_VIOWIN, (sub), (s), (unsigned short)(p))

static HWND hmain;
static WORD ses, bsel;                  /* Sitzung, Alias auf ihren Puffer */
static struct fapi_viowin vi;
static WORD shadow[MAXR * 80];          /* zuletzt gezeichnet              */
static BYTE rows = 25, full, gfx, alive = 1;
static BYTE cur_on, cur_r, cur_c, blink, bcnt;
static BYTE hasfoc;                     /* Fenster hat den Fokus           */
static BYTE mbtn;                       /* Maustasten im Fenster (MOU_*)   */
static char args[FAPI_ARGLEN + 2], title[64];
static HFONT oem;

/* Farben der Textmodi (Attribut 0-15) wie die Standardpalette der VGA */
static const DWORD col[16] = {
    0x000000UL, 0x800000UL, 0x008000UL, 0x808000UL,
    0x000080UL, 0x800080UL, 0x008080UL, 0xC0C0C0UL,
    0x808080UL, 0xFF0000UL, 0x00FF00UL, 0xFFFF00UL,
    0x0000FFUL, 0xFF00FFUL, 0x00FFFFUL, 0xFFFFFFUL };
/* als COLORREF (0x00BBGGRR) */

/* Vorgaben der Systemsteuerung "Konsole" (WIN.INI [Conhost], ctl_con.c):
   Farben fuer Attribut 7 auf 0, Cursor als Block, Rueckfrage */
static BYTE c_text = 7, c_grund, c_block, c_frag = 1;
static WORD cfg(const char *key, WORD def)
{
    return GuiGetProfileInt("WIN.INI", "Conhost", key, def);
}
static DWORD vcol(BYTE a) { return col[a == 7 ? c_text : a]; }
static DWORD hcol(BYTE a) { return col[a ? a : c_grund]; }

static WORD __far *buf(void) { return (WORD __far *)((unsigned long)bsel << 16); }

static void cells(HDC dc, short r, short c0, short c1)
{
    WORD __far *b = buf() + r * 80;
    static char t[81];
    short c, k;
    BYTE a;
    for (c = c0; c < c1; ) {
        a = (BYTE)(b[c] >> 8);
        for (k = 0; c + k < c1 && (BYTE)(b[c + k] >> 8) == a; k++) {
            t[k] = (char)b[c + k];
            shadow[r * 80 + c + k] = b[c + k];
        }
        if (a & 0x70) {                 /* eigene Farben nur auf Schwarz  */
            GuiSetTextColor(dc, col[a & 15]);
            GuiSetBkColor(dc, col[(a >> 4) & 15]);
        } else {
            GuiSetTextColor(dc, vcol(a & 15));
            GuiSetBkColor(dc, hcol((a >> 4) & 15));
        }   /* Blinken als hell */
        GuiTextOut(dc, c * CW, r * CH, t, k);
        c += k;
    }
}

static void cur_inv(HDC dc)             /* Cursor: Unterstrich invertiert */
{
    RECT q;
    q.left = cur_c * CW;
    q.right = q.left + CW;
    q.top = cur_r * CH + (c_block ? 0 : CH - 3);
    q.bottom = c_block ? q.top + CH : q.top + 2;
    GuiInvertRect(dc, &q);
}

static void msg(HDC dc, const char *a, const char *b)
{
    RECT r, q;
    GuiGetClientRect(hmain, &r);
    GuiFillRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
    GuiSelectObject(dc, GuiGetStockObject(SYSTEM_FONT));   /* ANSI-Text */
    GuiSetTextColor(dc, 0xFFFFFFUL);
    GuiSetBkMode(dc, TRANSPARENT);
    q = r;
    q.bottom = r.bottom / 2;
    q.top = q.bottom - 20;
    GuiDrawTextB(dc, a, -1, &q, DT_CENTER | DT_SINGLELINE);
    q.top = q.bottom;
    q.bottom += 20;
    GuiDrawTextB(dc, b, -1, &q, DT_CENTER | DT_SINGLELINE);
    GuiSetBkMode(dc, OPAQUE);
    GuiSelectObject(dc, oem);
}

static void draw_all(HDC dc)
{
    short r;
    if (gfx || full) {
        if (gfx)
            msg(dc, "Grafik l\xE4uft nur im Vollbild.",
                "Klicken oder Alt+Eingabe dr\xFC" "cken.");
        else
            msg(dc, "Im Vollbild.", "Alt+Eingabe kehrt zur\xFC" "ck.");
        cur_on = 0;
        return;
    }
    /* Programm schon zu Ende (kurzer Befehl, vor dem ersten Bild): der
       Kernel hat den Puffer freigegeben, darin steht Fremdes. poll()
       schliesst das Fenster gleich */
    if (!bsel || FAPI_FAILED(VioWin(VW_INFO, ses, &vi)))
        return;
    for (r = 0; r < rows; r++)
        cells(dc, r, 0, 80);
    cur_on = 0;
}

/* Takt der Abfrage: 0,1 s; ohne Tastatur und nach 1 s ohne neue Ausgabe
   0,5 s - jeder Weckruf kostet auch einen Umlauf der Oberflaeche (SCAT
   286/25: ein ruhendes Fenster im Hintergrund nahm ~30 % der Zeit) */
static WORD tms = 100;
static BYTE still;

static void rate(WORD ms)
{
    if (ms == 100)
        still = 0;
    if (ms != tms) {
        tms = ms;
        GuiSetTimer(hmain, 1, ms);
    }
}

static void poll(void)
{
    HDC dc;
    short r, c0, c1;
    WORD __far *b;
    BYTE ng, nf, show;
    if (FAPI_FAILED(VioWin(VW_INFO, ses, &vi))) {
        alive = 0;                      /* Programm zu Ende             */
        GuiDestroyWindow(hmain);
        return;
    }
    ng = vi.gfx != 0;
    nf = vi.full;
    if (vi.rows != rows && vi.rows <= MAXR) {
        RECT w, c;
        rows = vi.rows;
        GuiGetWindowRect(hmain, &w);
        GuiGetClientRect(hmain, &c);
        GuiSetWindowPos(hmain, 0, 0, 0, w.right - w.left,
                        (w.bottom - w.top) - c.bottom + rows * CH, SWP_NOMOVE | SWP_NOZORDER);
        GuiInvalidateRect(hmain, 0, 0);
        gfx = ng; full = nf;
        return;
    }
    if (ng != gfx || nf != full) {
        gfx = ng; full = nf;
        GuiInvalidateRect(hmain, 0, 0);
        return;
    }
    if (gfx || full || !bsel)
        return;
    if (++bcnt >= 5) {                  /* Cursor blinkt je 0,5 s       */
        bcnt = 0;
        blink = (BYTE)!blink;
    }
    show = vi.focus && !vi.hidecur && (blink || vi.row != cur_r || vi.col != cur_c);
    b = buf();
    /* nichts geaendert: kein Weg in die Oberflaeche (Anlass: zwei
       Konsolenfenster holten 10-mal je Sekunde einen DC - die Oberflaeche
       wurde zaeh) */
    if (!(cur_on && (!show || vi.row != cur_r || vi.col != cur_c)) && !(show && !cur_on)) {
        WORD __far *p = b;
        WORD *q = shadow, n = rows * 80;
        while (n && *p == *q)
            p++, q++, n--;
        if (!n) {
            if (!hasfoc && ++still >= 10) {
                still = 10;
                rate(500);
            }
            return;
        }
    }
    rate(100);
    dc = GuiGetDC(hmain);
    GuiSelectObject(dc, oem);
    GuiSetBkMode(dc, OPAQUE);
    if (cur_on && (!show || vi.row != cur_r || vi.col != cur_c)) {
        cur_inv(dc);
        cur_on = 0;
    }
    for (r = 0; r < rows; r++) {
        WORD __far *p = b + r * 80;
        WORD *q = shadow + r * 80;
        for (c0 = 0; c0 < 80 && p[c0] == q[c0]; c0++)
            ;
        if (c0 == 80)
            continue;
        for (c1 = 80; p[c1 - 1] == q[c1 - 1]; c1--)
            ;
        if (cur_on && r == cur_r && cur_c >= c0 && cur_c < c1)
            cur_on = 0;                 /* wird uebermalt               */
        cells(dc, r, c0, c1);
    }
    if (show && !cur_on) {
        cur_r = vi.row;
        cur_c = vi.col;
        if (cur_r < rows && cur_c < 80) {
            cur_inv(dc);
            cur_on = 1;
        }
    }
    GuiReleaseDC(hmain, dc);
}

/* alle Tasks der Sitzung beenden, Kinder zuerst */
static void kill_all(void)
{
    static struct fapi_proc p[96];
    static BYTE use[96];
    WORD t, n, k, any, pass;
    for (pass = 0; pass < 8; pass++) {
        for (n = 0; n < 96; n++) {
            use[n] = 0;
            if (FAPI_FAILED(DosProc(PROC_INFO, n, &p[n])))
                break;
            use[n] = p[n].state && p[n].session == (BYTE)ses;
        }
        any = 0;
        for (t = 0; t < n; t++) {
            if (!use[t])
                continue;
            any = 1;
            for (k = 0; k < n && !(use[k] && p[k].parent == (BYTE)t); k++)
                ;
            if (k == n)
                DosProc(PROC_KILL, t, &p[t]);
        }
        if (!any)
            return;
        DosSleep(100);
    }
}

/* Maus im Fenster an die Sitzung (Programme mit MouOpen, INT 33h der
   DOS-Box): Zelle unter dem Zeiger und Tasten; bei gedrueckter Taste
   bleibt die Maus beim Fenster (Ziehen ueber den Rand) */
static BYTE rasten;                     /* Rad, > 0 = runter (WM_MOUSEWHEEL) */
static void mouse(HWND h, WORD b, DWORD lp)
{
    short x = (short)(WORD)lp, y = (short)(WORD)(lp >> 16);
    if (!alive || gfx || full)
        return;
    if (b && !mbtn)
        GuiSetCapture(h);
    else if (!b && mbtn)
        GuiReleaseCapture();
    mbtn = (BYTE)b;
    x = x < 0 ? 0 : x / CW;
    y = y < 0 ? 0 : y / CH;
    if (x > 79)
        x = 79;
    if (y >= rows)
        y = rows - 1;
    fapi_call(FAPI_VIOWIN, VW_MOUSE, ses | ((b | (WORD)(BYTE)(rasten << 3)) << 8), (WORD)(y << 8 | x));
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    switch (m) {
    case WM_CREATE:
        GuiSetTimer(h, 1, 100);
        return 0;
    case WM_TIMER:
        if (alive)
            poll();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiSelectObject(dc, oem);
        GuiSetBkMode(dc, OPAQUE);
        draw_all(dc);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_SETFOCUS:
        hasfoc = 1;
        rate(100);
        VioWin(VW_FOCUS, ses | 0x8000, 0);
        return 0;
    case WM_KILLFOCUS:
        hasfoc = 0;
        VioWin(VW_FOCUS, ses, 0);
        return 0;
    case WM_SYSCOMMAND: {               /* Systemmenue, Verschieben: die  */
        long r;                         /* Tasten braucht solange die GUI */
        if (alive)
            VioWin(VW_FOCUS, ses, 0);
        r = GuiDefWindowProc(h, m, wp, lp);
        if (alive && hasfoc)
            VioWin(VW_FOCUS, ses | 0x8000, 0);
        return r;
    }
    case WM_SYSKEYDOWN:
        if (wp == VK_SPACE)             /* Alt+Leertaste: Systemmenue     */
            break;
        /* weiter */
    case WM_KEYDOWN: case WM_CHAR:
        VioWin(VW_FOCUS, ses | 0x8000, 0);  /* Tasten kamen hier an: */
        return 0;                           /* zurueck an die Sitzung */
    case WM_KEYUP:
        if (wp == 0x2C && hasfoc)           /* nach Druck (VK_SNAPSHOT) */
            VioWin(VW_FOCUS, ses | 0x8000, 0);
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        if (gfx) {
            VioWin(VW_FULL, ses, 0);
            return 0;
        }
        mouse(h, mbtn | MOU_LEFT, lp);
        return 0;
    case WM_RBUTTONDOWN:
        mouse(h, mbtn | MOU_RIGHT, lp);
        return 0;
    case WM_LBUTTONUP:
        mouse(h, mbtn & ~MOU_LEFT, lp);
        return 0;
    case WM_RBUTTONUP:
        mouse(h, mbtn & ~MOU_RIGHT, lp);
        return 0;
    case WM_RBUTTONDBLCLK:
        mouse(h, mbtn | MOU_RIGHT, lp);
        return 0;
    case WM_MOUSEWHEEL: {               /* Rad: an die Sitzung            */
        POINT p;
        p.x = LOWORD(lp);
        p.y = HIWORD(lp);
        GuiScreenToClient(h, &p);
        rasten = (BYTE)((short)wp > 0 ? -1 : 1);
        mouse(h, mbtn, MAKELONG(p.x, p.y));
        rasten = 0;
        return 0;
    }
    case WM_MOUSEMOVE:
        mouse(h, wp & (MOU_LEFT | MOU_RIGHT), lp);
        return 0;
    case WM_CLOSE:
        if (alive && c_frag && GuiMessageBox(h, "Das Programm l\xE4uft noch. Beenden?",
                                   title, MB_YESNO | MB_ICONEXCLAMATION) != IDYES)
            return 0;
        if (alive)
            kill_all();
        alive = 0;
        GuiDestroyWindow(h);
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

/* ---- PIF-Dateien (pif.h, docs/DOSBOX.md "PIF-Dateien") ----------------- */
static struct pif pf;
static BYTE pbuf[PIF_MAX];
static char prog[FAPI_PATHLEN], tmp[FAPI_PATHLEN], run[FAPI_PATHLEN + FAPI_ARGLEN + 24];
static BYTE has_pif, hold;

static short there(const char *f)
{
    WORD h = DosOpen(f);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}
/* DOS-Programm? (.COM, .BAT, EXE ohne FX- oder NE-Kopf) */
static short is_dos(const char *f)
{
    WORD h = DosOpen(f), n = slen(f);
    unsigned long pos;
    short r = 0;
    if (FAPI_FAILED(h))
        return 0;
    if (n > 4 && same(f + n - 4, ".CMD"))
        ;
    else if (DosRead(h, pbuf, 64) != 64 || pbuf[0] != 'M' || pbuf[1] != 'Z')
        r = 1;
    else {
        pos = *(unsigned long *)(pbuf + 0x3C);
        r = FAPI_FAILED(DosSeek(h, &pos)) || DosRead(h, pbuf, 2) != 2 ||
            !((pbuf[0] == 'C' && pbuf[1] == 'H') || (pbuf[0] == 'N' && pbuf[1] == 'E'));
    }
    DosClose(h);
    return r;
}
/* Programmname ohne Verzeichnis: hier, dann im PATH suchen (DosExecPgm
   sucht nicht selbst) */
static void locate(char *f)
{
    WORD i, k, n;
    for (i = 0; f[i]; i++)
        if (f[i] == '\\' || f[i] == ':')
            return;
    if (there(f) || FAPI_FAILED(DosGetEnv("PATH", pbuf, sizeof(pbuf))))
        return;
    pbuf[sizeof(pbuf) - 1] = 0;
    for (i = 0; pbuf[i]; ) {
        for (k = 0; pbuf[i] && pbuf[i] != ';'; i++)
            if (k < FAPI_PATHLEN - 16)
                tmp[k++] = pbuf[i];
        while (pbuf[i] == ';')
            i++;
        if (k && tmp[k - 1] != '\\')
            tmp[k++] = '\\';
        for (n = 0; f[n] && k < FAPI_PATHLEN - 1; n++)
            tmp[k++] = f[n];
        tmp[k] = 0;
        if (there(tmp)) {
            scopy(f, tmp, FAPI_PATHLEN);
            return;
        }
    }
}
static void go_dir(const char *d)
{
    scopy(tmp, d, sizeof(tmp));
    if (!tmp[0] || FAPI_FAILED(DosChDir(tmp)))
        return;
    if (tmp[1] == ':')
        DosSelectDisk(up(tmp[0]) - 'A');
}
/* X.PIF zum Programm prog: 1 = geladen, 2 = nur _DEFAULT.PIF */
static short find_pif(void)
{
    char *b;
    WORD i, k = 0;
    if (!is_dos(prog))
        return 0;
    scopy(tmp, prog, sizeof(tmp));
    b = base_name(tmp);
    for (i = 0; b[i]; i++)
        if (b[i] == '.')
            k = i;
    if (!k)
        k = i;
    if (b + k + 5 >= tmp + sizeof(tmp))
        return 0;
    scopy(b + k, ".PIF", 5);
    if (pif_load(tmp, pbuf, &pf) > 1)
        return 1;
    scopy(run, b, 64);                          /* im Windows-Verzeichnis */
    if (!GuiGetWindowsDirectory(tmp, 128))
        return 0;
    GuiAnsiToOem(tmp, tmp);
    k = slen(tmp);
    if (k && tmp[k - 1] != '\\')
        tmp[k++] = '\\';
    scopy(tmp + k, run, 64);
    if (pif_load(tmp, pbuf, &pf) > 1)
        return 1;
    scopy(tmp + k, "_DEFAULT.PIF", 13);
    return pif_load(tmp, pbuf, &pf) > 1 ? 2 : 0;
}

/* Befehlszeile p auswerten -> Befehl fuer DosExecPgm, 0 = abgebrochen */
static char *pif_cmd(char *p)
{
    static char par[FAPI_ARGLEN];
    static char set[PIF_BOXLEN + 8] = "BOXINI=";
    char *q;
    WORD i, n;
    short k;
    if (*p == '"')                              /* "C:\Meine Spiele\X.PIF" */
        q = word(p, prog, sizeof(prog));
    else {
        for (i = 0; p[i] && p[i] != ' ' && i < sizeof(prog) - 1; i++)
            prog[i] = p[i];
        prog[i] = 0;
        q = skip(p + i);
    }
    if (pif_name(prog)) {
        n = pif_load(prog, pbuf, &pf);
        if (n <= 1) {
            GuiOemToAnsi(prog, prog);
            GuiMessageBox(0, n ? "Das ist keine g\xFCltige PIF-Datei." :
                          "Die PIF-Datei wurde nicht gefunden.", prog, MB_OK | MB_ICONEXCLAMATION);
            return 0;
        }
        if (pif_name(pf.prog))                  /* kein Kreis             */
            pf.prog[0] = 0;
        pif_home(prog, &pf);
        go_dir(pf.dir);
        scopy(prog, pf.prog, sizeof(prog));
        locate(prog);
        k = 1;
    } else if ((k = find_pif()) == 0)
        return p;
    else if (k == 1)
        go_dir(pf.dir);
    else
        pf.title[0] = pf.par[0] = 0;
    has_pif = 1;
    scopy(par, *q ? q : pf.par, sizeof(par));
    if (par[0] == '?' && !par[1]) {             /* beim Start fragen      */
        par[0] = 0;
        scopy(title, pf.title[0] ? pf.title : base_name(prog), sizeof(title));
        GuiOemToAnsi(title, title);
        if (!GuiInputBox(0, title, "Programmparameter:", par, sizeof(par)))
            return 0;
        GuiAnsiToOem(par, par);
    }
    pif_box(&pf, set + 7);
    DosSetEnv(set);
    n = slen(prog) + slen(par) + 24;
    hold = !(pf.fl & PF_EXIT) && n < FAPI_ARGLEN &&
           !FAPI_FAILED(DosGetEnv("COMSPEC", tmp, sizeof(tmp))) && tmp[0];
    run[0] = 0;
    if (hold) {                                 /* Fenster bleibt stehen: */
        scopy(run, tmp, sizeof(run));           /* CMD wartet danach auf  */
        scat(run, " /C ", sizeof(run));         /* eine Taste             */
    }
    for (i = 0; prog[i] && prog[i] != ' '; i++)
        ;
    if (prog[i]) {                              /* Leerzeichen im Pfad    */
        scat(run, "\"", sizeof(run));
        scat(run, prog, sizeof(run));
        scat(run, "\"", sizeof(run));
    } else
        scat(run, prog, sizeof(run));
    if (par[0]) {
        scat(run, " ", sizeof(run));
        scat(run, par, sizeof(run));
    }
    if (hold)
        scat(run, " & PAUSE", sizeof(run));
    return run;
}

void main(void)
{
    WORD r, i, k;
    RECT w, c;
    char *p;
    DosGetArgs(args);
    for (p = args; *p == ' '; p++)
        ;
    if (!*p) {                          /* ohne Angabe: Befehlszeile    */
        if (FAPI_FAILED(DosGetEnv("COMSPEC", args, sizeof(args))) || !args[0]) {
            args[0] = 'C'; args[1] = 'M'; args[2] = 'D'; args[3] = 0;
        }
        p = args;
    }
    if (!GuiInit("CONHOST")) {
        puts("CONHOST l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    if (!(p = pif_cmd(p))) {
        GuiTerm();
        DosExit(1);
    }
    r = DosExecPgm(p, EXEC_WINDOW);
    if (!(r & 0x8000)) {
        GuiMessageBox(0, "Das Programm l\xE4\xDF" "t sich nicht starten.", p,
                      MB_OK | MB_ICONEXCLAMATION);
        GuiTerm();
        DosExit(2);
    }
    ses = r & 0xFF;
    bsel = VioWin(VW_GETBUF, ses, 0);
    if (FAPI_FAILED(bsel))
        bsel = 0;
    c_text = cfg("TextColor", 7) & 15;
    c_grund = cfg("BackColor", 0) & 15;
    c_block = cfg("BlockCursor", 0) == 1;
    c_frag = cfg("AskClose", 1) != 0;
    i = cfg("Lines", 25);              /* nur wenn es auf den Schirm geht */
    if (i > 25 && (i - 2) * CH + 24 <= (WORD)GuiGetSystemMetrics(SM_CYSCREEN))
        VioWin(VW_LINES, ses, i);
    if (!FAPI_FAILED(VioWin(VW_INFO, ses, &vi)) && vi.rows && vi.rows <= MAXR)
        rows = vi.rows;
    if (has_pif)
        c_frag = !(pf.fl & PF_ACTIVE);
    k = 0;                              /* Titel: Programmname (ANSI)   */
    if (has_pif) {
        scopy(title, pf.title[0] ? pf.title : base_name(prog), sizeof(title));
        k = slen(title);
    } else
    for (i = 0; i < 12 && vi.title[i]; i++)
        title[k++] = vi.title[i];
    if (!k)
        for (i = 0; p[i] && p[i] != ' ' && k < 40; i++)
            title[k++] = p[i];
    title[k] = 0;
    GuiOemToAnsi(title, title);
    oem = GuiGetStockObject(OEM_FIXED_FONT);
    for (i = 0; i < MAXR * 80; i++)
        shadow[i] = 0xFFFF;             /* erstes Bild ganz zeichnen    */
    GuiRegisterClass("ConHost", mainproc, 0, 0, 0, 0);
    hmain = GuiCreateWindow(0, "ConHost", title,
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                            -1, 0, 80 * CW + 2, rows * CH + 24, 0, 0, 0);
    GuiGetWindowRect(hmain, &w);        /* Rahmen dazurechnen           */
    GuiGetClientRect(hmain, &c);
    GuiSetWindowPos(hmain, 0, 0, 0, (w.right - w.left) - c.right + 80 * CW,
                    (w.bottom - w.top) - c.bottom + rows * CH, SWP_NOMOVE | SWP_NOZORDER);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hmain);
    if (has_pif ? pf.fl & PF_FULL : cfg("FullScreen", 0))
        VioWin(VW_FULL, ses, 0);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
