/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PRINTMAN.EXE - Druck-Manager der Oberflaeche (Drucken Stufe 3b,
 * docs/GUI-WIN16.md), eigener Entwurf nach dem Vorbild des Druck-Managers
 * von Windows 3.1: zeigt die Warteschlange von PRINT (printq.h) nach
 * Anschluessen geordnet - je Anschluss eine Kopfzeile mit dem Drucker
 * und dem Zustand (Druckt, Angehalten, Bereit), darunter die Auftraege
 * mit Titel und Groesse, beim laufenden mit dem Fortschritt.
 *
 *   Anhalten / Fortsetzen   den Anschluss der gewaehlten Zeile
 *                           (PRINT.HLD, wie PRINT /H bzw. /R)
 *   Loeschen                den gewaehlten Auftrag aus der Schlange
 *                           (Spooldateien werden mit geloescht)
 *
 * Die Liste wird jede Sekunde neu gelesen, aber nur neu aufgebaut, wenn
 * sich etwas geaendert hat. FX-Prozess.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "util.h"
#include "printq.h"

#define ID_LIST   100
#define ID_HOLD   101
#define ID_RES    102
#define ID_DEL    103
#define NROW      64
#define NPORTS    8
#ifndef WM_SETREDRAW
#define WM_SETREDRAW 0x000B
#endif

static HWND hmain, hlist, hbtn[3];

/* Zeilen der Liste */
static struct row {
    BYTE  job;                          /* 0 Kopfzeile, 1 Auftrag         */
    BYTE  port;                         /* Nummer in ports[]              */
    char  file[80];                     /* Auftrag: Pfad (gross)          */
} rw[NROW];
static short nrow;
static char ports[NPORTS][8];
static short nports;
static char sta[FAPI_PATHLEN + 96];     /* PRINT.STA                      */
static char oldq[QMAX + 1], oldsta[sizeof(sta)], oldhld[128];
static char line[200], dv[8], fl[FAPI_PATHLEN], ti[64], tmp[FAPI_PATHLEN];
static struct fapi_dirent de;

/* eingebaute Drucker der Oberflaeche (print.c) */
#ifdef FAPI32                           /* die Liste kommt aus den Modulen */
#include "../kernel7/print/prn.h"
#define NPRN        ((short)prn_ndev)
#define prn_name(i) prn_devs[i].name
#else
#define NPRN 7
#define prn_name(i) prn_nm[i]
static const char *const prn_nm[NPRN] = { "AT-DOS Laserdrucker", "AT-DOS Farbdrucker",
                                         "AT-DOS PostScript-Drucker",
                                         "AT-DOS Epson 24 Nadeln", "AT-DOS Epson 9 Nadeln",
                                         "AT-DOS IBM 24 Nadeln", "AT-DOS IBM 9 Nadeln" };
#endif

static short port_no(const char *d)
{
    short i;
    for (i = 0; i < nports; i++)
        if (same(ports[i], d))
            return i;
    if (nports == NPORTS)
        return NPORTS - 1;
    scopy(ports[nports], d, sizeof(ports[0]));
    return nports++;
}

/* Groesse einer Datei ueber das Verzeichnis (-1 = fehlt) */
static long fsize(const char *path)
{
    char *b;
    unsigned n;
    scopy(tmp, path, sizeof(tmp));
    b = base_name(tmp);
    scopy(fl, b, sizeof(fl));
    *b = 0;
    for (n = 0; !FAPI_FAILED(DosFindEntry(&de, n, tmp)); n++)
        if (same_full(de.name, fl))
            return (long)de.size;
    return -1;
}

static void kb(char *d, unsigned long v)
{
    pq_ultoa(d, (v + 1023) >> 10);
    scat(d, " KB", 12);
}

/* steht in v ("Treiber,LPT1:" bzw. "Name,Treiber,LPT1:") ab k der Anschluss p? */
static int on_port(const char *v, short p)
{
    short j;
    for (j = 0; ports[p][j] && up(v[j]) == up(ports[p][j]); j++)
        ;
    return !ports[p][j] && (v[j] == ':' || !v[j]);
}

/* Standarddrucker: "Name,Treiber,LPT1:" */
static void default_of(char *pv, unsigned max)
{
    GuiGetProfile("WIN.INI", "windows", "device", "", pv, max);
#ifdef FAPI32                           /* es gibt immer einen            */
    if (!pv[0]) {
        struct prn_set s;
        prn_load(&s, 0);
        scopy(pv, s.d->name, max);
        scat(pv, ",ATPCL,", max);
        scat(pv, s.port, max);
    }
#endif
}

/* Kopfzeile: "AT-DOS PostScript-Drucker an LPT1: (Standard)  [Druckt]".
 * Wie der Druck-Manager von Windows 3.1 zuerst der Standarddrucker
 * ([windows] device=Name,Treiber,Anschluss), wenn er an diesem Anschluss
 * haengt; sonst der erste installierte Drucker dort ([devices]). */
static void head_text(short p, short state)
{
    static char pv[80];
    short i, k, n;
    line[0] = 0;
    default_of(pv, sizeof(pv));
    for (k = 0, n = 0; pv[k] && n < 2; k++)
        if (pv[k] == ',')
            n++;
    if (n == 2 && on_port(pv + k, p)) {
        for (i = 0; pv[i] && pv[i] != ','; i++)
            ;
        pv[i] = 0;
        scopy(line, pv, sizeof(line));
        scat(line, " an ", sizeof(line));
        scat(line, ports[p], sizeof(line));
        scat(line, ":  (Standard)", sizeof(line));
    }
    for (i = 0; i < NPRN && !line[0]; i++) {
        GuiGetProfile("WIN.INI", "devices", prn_name(i), "", pv, sizeof(pv));
        for (k = 0; pv[k] && pv[k] != ','; k++)
            ;
        if (pv[k] == ',' && on_port(pv + k + 1, p)) {
            scopy(line, prn_name(i), sizeof(line));
            scat(line, " an ", sizeof(line));
            scat(line, ports[p], sizeof(line));
            scat(line, ":", sizeof(line));
        }
    }
    if (!line[0]) {
        scopy(line, "Drucker an ", sizeof(line));
        scat(line, ports[p], sizeof(line));
        scat(line, ":", sizeof(line));
    }
    scat(line, state == 1 ? "  [Druckt]" : state == 3 ? "  [Drucker antwortet nicht]" : state == 2 ? "  [Angehalten]" : "  [Bereit]",
         sizeof(line));
}

/* laufender Auftrag laut PRINT.STA: Zeile und Bytes */
static unsigned long sta_done;
static const char *sta_line;
static char sta_stuck;                  /* 7.x: PRINT wartet auf den Drucker */
static void read_sta(void)
{
    unsigned h = DosOpen(spath), n = 0, i;
    if (!FAPI_FAILED(h)) {
        n = DosRead(h, sta, sizeof(sta) - 1);
        if (FAPI_FAILED(n))
            n = 0;
        DosClose(h);
    }
    sta[n] = 0;
    sta_done = 0;
    sta_line = 0;
    for (i = 0; sta[i] >= '0' && sta[i] <= '9'; i++)
        sta_done = (sta_done << 3) + (sta_done << 1) + (sta[i] - '0');
    while (sta[i] == '\r' || sta[i] == '\n')
        i++;
    if (sta[i] && !FAPI_FAILED(h))
        sta_line = sta + i;
    sta_stuck = n > 3 && sta[n - 1] == '!' && sta[n - 2] == '\n';
}

/* ist diese Zeile der Schlange (q + s) die laufende? */
static int is_running(unsigned s)
{
    unsigned k;
    if (!sta_line)
        return 0;
    for (k = 0; sta_line[k] && sta_line[k] != '\r' && sta_line[k] != '\n'; k++)
        if (q[s + k] != sta_line[k])
            return 0;
    return q[s + k] == '\r' || q[s + k] == '\n' || !q[s + k];
}

/* ganze Texte gleich? (util same() vergleicht nur das erste Wort) */
static int seq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static int changed(void)
{
    int c;
    read_q();
    read_sta();
    pq_held("");                        /* liest pq_hld                   */
    c = !seq(q, oldq) || !seq(sta, oldsta) || !seq(pq_hld, oldhld);
    scopy(oldq, q, sizeof(oldq));
    scopy(oldsta, sta, sizeof(oldsta));
    scopy(oldhld, pq_hld, sizeof(oldhld));
    return c;
}

/* Anschluss des Standarddruckers in die Liste */
static void def_port(void)
{
    static char pv[80];
    short k, n, j;
    default_of(pv, sizeof(pv));
    for (k = 0, n = 0; pv[k] && n < 2; k++)
        if (pv[k] == ',')
            n++;
    for (j = k; pv[j] && pv[j] != ':'; j++)
        ;
    pv[j] = 0;
    if (n == 2 && pv[k] && j - k < (short)sizeof(ports[0]))
        port_no(pv + k);
}

static BYTE gone;                       /* der gewaehlte Auftrag wurde geloescht */
static void rebuild(void)
{
    static char of[80], op[8];
    BYTE oj = 0;
    short hit = -1, hd = -1;
    static short run[NPORTS], cnt[NPORTS];
    short sel = (short)GuiSendMessage(hlist, LB_GETCURSEL, 0, 0), p, n;
    unsigned s;
    op[0] = 0;
    if (sel >= 0 && sel < nrow && !gone) {      /* dieselbe Zeile wieder waehlen */
        oj = rw[sel].job;
        scopy(of, rw[sel].file, sizeof(of));
        scopy(op, ports[rw[sel].port], sizeof(op));
    }
    gone = 0;
    nports = 0;
    port_no("LPT1");                    /* immer da                       */
    def_port();                         /* und der des Standarddruckers   */
    for (s = 0; q[s]; ) {               /* Anschluesse in der Schlange    */
        pq_split(q + s, dv, fl, sizeof(fl), 0, 0);
        port_no(dv);
        while (q[s] && q[s] != '\n')
            s++;
        if (q[s])
            s++;
    }
    for (p = 0; p < nports; p++)
        run[p] = cnt[p] = 0;
    GuiSendMessage(hlist, WM_SETREDRAW, 0, 0);
    GuiSendMessage(hlist, LB_RESETCONTENT, 0, 0);
    nrow = 0;
    for (p = 0; p < nports && nrow < NROW; p++) {
        short hrow = nrow;
        rw[nrow].job = 0;
        rw[nrow].port = (BYTE)p;
        rw[nrow].file[0] = 0;
        GuiSendMessageStr(hlist, LB_ADDSTRING, 0, "");
        nrow++;
        n = 0;
        for (s = 0; q[s] && nrow < NROW; ) {
            unsigned b = s;
            long sz;
            pq_split(q + s, dv, fl, sizeof(fl), ti, sizeof(ti));
            while (q[s] && q[s] != '\n')
                s++;
            if (q[s])
                s++;
            if (port_no(dv) != p)
                continue;
            n++;
            rw[nrow].job = 1;
            rw[nrow].port = (BYTE)p;
            scopy(rw[nrow].file, fl, sizeof(rw[0].file));
            line[0] = ' '; line[1] = ' '; line[2] = ' ';
            line[3] = (char)('0' + n / 10 % 10);
            line[4] = (char)('0' + n % 10);
            if (line[3] == '0') line[3] = ' ';
            line[5] = ' '; line[6] = ' '; line[7] = 0;
            if (!ti[0])                 /* ohne Titel: Dateiname          */
                scopy(ti, base_name(fl), sizeof(ti));
            GuiOemToAnsi(ti, ti);
            scat(line, ti, sizeof(line));
            scat(line, "  -  ", sizeof(line));
            sz = fsize(rw[nrow].file);
            if (is_running(b)) {
                run[p] = 1;
                kb(line + slen(line), sta_done);
                if (sz >= 0) {
                    scat(line, " von ", sizeof(line));
                    kb(line + slen(line), (unsigned long)sz);
                }
            } else if (sz >= 0)
                kb(line + slen(line), (unsigned long)sz);
            else
                scat(line, "(Datei fehlt)", sizeof(line));
            GuiSendMessageStr(hlist, LB_ADDSTRING, 0, line);
            nrow++;
        }
        cnt[p] = n;
        head_text(p, pq_held(ports[p]) ? 2 : run[p] ? sta_stuck ? 3 : 1 : 0);
        GuiSendMessage(hlist, LB_DELETESTRING, hrow, 0);
        GuiSendMessageStr(hlist, LB_INSERTSTRING, hrow, line);
    }
    (void)cnt;
    for (p = 0; op[0] && p < nrow; p++)
        if (seq(ports[rw[p].port], op)) {
            if (!rw[p].job)
                hd = p;
            if (rw[p].job == oj && seq(rw[p].file, of) && (hit < 0 || p <= sel))
                hit = p;
        }
    if (hit >= 0)
        sel = hit;
    else if (hd >= 0)                   /* fertig gedruckt: der Anschluss, */
        sel = hd;                       /* nicht der naechste Auftrag      */
    if (sel >= nrow)
        sel = nrow - 1;
    GuiSendMessage(hlist, LB_SETCURSEL, sel < 0 ? 0 : sel, 0);
    GuiSendMessage(hlist, WM_SETREDRAW, 1, 0);
    GuiInvalidateRect(hlist, 0, 1);
}

static void layout(void)
{
    RECT r;
    short i;
    GuiGetClientRect(hmain, &r);
    for (i = 0; i < 3; i++)
        GuiMoveWindow(hbtn[i], 6 + i * 96, 6, 90, 24, 1);
    GuiMoveWindow(hlist, 6, 36, r.right - 12, r.bottom - 42, 1);
}

static short cur(void)
{
    short s = (short)GuiSendMessage(hlist, LB_GETCURSEL, 0, 0);
    return s >= 0 && s < nrow ? s : -1;
}

static void command(WORD id)
{
    static char f[80];                  /* sich die Liste                */
    short s = cur();
    if (s < 0)
        return;
    if (id == ID_HOLD || id == ID_RES) {
        pq_hold(ports[rw[s].port], id == ID_HOLD);
    } else if (id == ID_DEL) {
        if (!rw[s].job) {
            GuiMessageBox(hmain, "Bitte einen Druckauftrag w\xE4hlen.", "Druck-Manager",
                          MB_OK | MB_ICONINFORMATION);
            return;
        }
        scopy(f, rw[s].file, sizeof(f));        /* waehrend der Frage aendert */
        if (GuiMessageBox(hmain, "Druckauftrag l\xF6schen?", "Druck-Manager",
                          MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        remove_lines(f, 0);
        gone = 1;
    }
    if (changed())
        rebuild();
}

static HMENU hctx;                      /* rechte Taste in der Liste      */
static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    switch (m) {
    case WM_CREATE:
        hctx = GuiCreatePopupMenu();
        GuiAppendMenu(hctx, MF_STRING, ID_HOLD, "&Anhalten");
        GuiAppendMenu(hctx, MF_STRING, ID_RES, "&Fortsetzen");
        GuiAppendMenu(hctx, MF_STRING, ID_DEL, "&L\xF6schen");
        hbtn[0] = GuiCreateWindow(0, "BUTTON", "&Anhalten", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                  0, 0, 10, 10, h, ID_HOLD, 0);
        hbtn[1] = GuiCreateWindow(0, "BUTTON", "&Fortsetzen", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                  0, 0, 10, 10, h, ID_RES, 0);
        hbtn[2] = GuiCreateWindow(0, "BUTTON", "&L\xF6schen", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                  0, 0, 10, 10, h, ID_DEL, 0);
        hlist = GuiCreateWindow(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL |
                                LBS_NOTIFY | WS_TABSTOP, 0, 0, 10, 10, h, ID_LIST, 0);
        return 0;
    case WM_SIZE:
        hmain = h;
        if (hlist)
            layout();
        return 0;
    case WM_SETFOCUS:
        if (hlist)
            GuiSetFocus(hlist);
        return 0;
    case WM_TIMER:
        if (changed())
            rebuild();
        return 0;
    case WM_CONTEXTMENU:
        if (wp == hlist)
            GuiTrackPopupMenu(hctx, 2, LOWORD(lp), HIWORD(lp), h);
        return 0;
    case WM_COMMAND:
        if (wp == ID_HOLD || wp == ID_RES || wp == ID_DEL) {
            command(wp);
            GuiSetFocus(hlist);
        }
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    (void)lp;
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    MSG msg;
    if (!GuiInit("PRINTMAN")) {
        puts("PRINTMAN l\x84uft nur in der Oberfl\x84" "che (GUI); in der Befehlszeile: PRINT\r\n");
        DosExit(1);
    }
    pq_init();
    GuiRegisterClass("PrintMan", mainproc, CS_HREDRAW | CS_VREDRAW,
                     GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    hmain = GuiCreateWindow(0, "PrintMan", "Druck-Manager", WS_OVERLAPPEDWINDOW,
                            60, 60, 480, 260, 0, 0, 0);
    layout();
    changed();
    rebuild();
    GuiSetTimer(hmain, 1, 1000);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiHelpKey(HLP_PRINTMAN);
    while (GuiGetMessage(&msg, 0, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_DELETE) {
            GuiPostMessage(hmain, WM_COMMAND, ID_DEL, 0);
            continue;
        }
        if (GuiIsDialogMessage(hmain, &msg))    /* Tab, Alt+Buchstabe     */
            continue;
        GuiTranslateMessage(&msg);
        GuiDispatchMessage(&msg);
    }
    GuiTerm();
    DosExit(0);
}
