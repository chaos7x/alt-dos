/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * POPUP - Kurznachrichten empfangen und verschicken (6.9, docs/NETBIOS-BOX.md
 * "Mailslots und Nachrichten"): Gegenstueck zu WinPopup von Windows for
 * Workgroups, eigener Entwurf. Oben die Liste der Nachrichten (Zeit, Von,
 * Anfang des Textes), darunter die gewaehlte ganz, dazu Knoepfe Antworten,
 * Neue Nachricht, Loeschen. FX-Prozess.
 *
 * Empfangen wird ueber den Mailslot \MAILSLOT\MESSNGR des Dienstes
 * NETBIOS.EXE. Laeuft POPUP nicht, hebt der Dienst Nachrichten auf und
 * startet "POPUP /AUTO": in der Oberflaeche als Fenster, das nach der
 * letzten geloeschten Nachricht von selbst geht, ohne sie als eigene
 * Textsitzung (/TEXT). Solange eine DOS-Box in Grafik vorn steht (Spiel),
 * wartet die Textsitzung, damit sie den Bildmodus nicht stoert.
 *
 * POPUP ohne Oberflaeche: Warten auf Nachrichten im Textmodus.
 */
#include <i86.h>
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "../include/nbmail.h"
#include "util.h"
#include "nbapi.h"
#include "acc.h"
#ifdef FAPI32
BOOL GuiRunning(void);
#define GUI_THERE() GuiRunning()        /* GuiInit beendet sonst          */
#else
#define GUI_THERE() 1
#endif

#define ID_LIST     10
#define ID_TEXT     11
#define ID_HEAD     12
#define ID_REPLY    20
#define ID_NEW      21
#define ID_DEL      22
#define ID_DELALL   23
#define ID_SOUND    24
#define ID_RAISE    25
#define ID_EXIT     26
#define ID_INFO     27
#define ID_TO       30
#define ID_ALL      31
#define ID_MSG      32

#ifndef SS_NOPREFIX
#define SS_NOPREFIX 0x80L
#endif
#ifndef LBS_NOINTEGRALHEIGHT
#define LBS_NOINTEGRALHEIGHT 0x0100L
#endif

#define TEXTMAX     1600                /* mehr nimmt der Dienst nicht an */
#define NMAX        40
#define STORE       20000U              /* Bytes fuer alle Nachrichten    */

static const char title[] = "Nachrichten";
#ifndef FAPI32
static const char regkey[] = "HKEY_CURRENT_USER\\Software\\AT-DOS\\Popup";
#endif
static char rb[NBM_MSGMAX + 4], tb[TEXTMAX * 2 + 8];
static char wto[20], me[20], cmd[FAPI_ARGLEN];
static unsigned short slot;             /* Handle des Mailslots, 0 = noch nicht */
static unsigned slot_err;
static BYTE autoend, texton;

/* Nachrichten liegen hintereinander im Segment st: Zeit, Von, An, Text */
static struct { WORD off, len; } mg[NMAX];
static short nm;
static WORD st_used;
static char __far *st;

/* ---- Empfang --------------------------------------------------------- */
static void slot_open(void)
{
    slot_err = DosMakeMailslot(NBM_SLOT, NBM_MSGMAX, 16384, &slot);
    if (slot_err)
        slot = 0;
}

/* eine Nachricht nach rb -> 1; vorn Von, An, Text je mit 0 am Ende */
static short slot_read(unsigned long ms)
{
    unsigned short n, nx, pr;
    unsigned r;
    if (!slot) {
        slot_open();
        if (!slot) {
            if (ms)
                DosSleep((unsigned)ms);
            return 0;
        }
    }
    r = DosReadMailslot(slot, rb, &n, &nx, &pr, ms);
    if (r) {
        /* Dienst neu gestartet. Andere Fehler (gerade kein Platz) gehen
           vorbei, der Mailslot bleibt */
        if (r == NBME_HANDLE || r == NBME_NETDOWN)
            slot = 0;
        return 0;
    }
    if (n > NBM_MSGMAX)
        n = NBM_MSGMAX;
    rb[n] = rb[n + 1] = rb[n + 2] = 0;
    return n != 0;
}
static char *nextz(char *p)
{
    while (*p) p++;
    return p + 1;
}

/* Text p -> tb mit CR LF (LAN Manager trennt Zeilen mit 14h) */
static void crlf(const char *p)
{
    WORD n = 0;
    for (; *p && n < sizeof(tb) - 3; p++) {
        if (*p == '\r' && p[1] == '\n')
            continue;
        if (*p == '\n' || *p == '\r' || *p == 0x14) {
            tb[n++] = '\r';
            tb[n++] = '\n';
        } else if (*p == '\t' || (unsigned char)*p >= ' ')
            tb[n++] = *p;
    }
    tb[n] = 0;
}

static void clock5(char *t)             /* 14:05                          */
{
    unsigned short d[2];                /* WORD hat in der 7.x 32 Bit   */
    WORD h, m;
    DosGetDateTime(d);
    h = d[1] >> 11;
    m = (d[1] >> 5) & 63;
    t[0] = (char)('0' + h / 10); t[1] = (char)('0' + h % 10); t[2] = ':';
    t[3] = (char)('0' + m / 10); t[4] = (char)('0' + m % 10); t[5] = 0;
}

/* Name des Rechners fuer die Titelzeile */
static void own_name(void)
{
    unsigned short n, on;
    me[0] = 0;
    if (!NbMessageNames(tb, sizeof(tb), &n, &on) && n)
        scopy(me, tb, 16);
    for (n = slen(me); n && me[n - 1] == ' '; n--)
        me[n - 1] = 0;
}

static const char *errtext(unsigned r)  /* OEM                            */
{
    switch (r) {
    case NBME_NONAME: return "Diesen Namen gibt es im Netz nicht.";
    case NBME_REFUSED: return "Der Empf\x84nger nimmt keine Nachrichten an.";
    case NBME_BUFSIZE: return "Der Text ist zu lang.";
    case NBME_NETDOWN: return "Der Dienst NETBIOS l\x84uft nicht.";
    case NBME_SENDERR: return "Die \x9A" "bertragung wurde abgebrochen.";
    }
    return "Die Nachricht lie\xE1 sich nicht senden.";
}

/* ==== Textmodus ======================================================= */
static short key(void)
{
    unsigned c = (unsigned)KbdCharIn();
    return (short)(c & 0xFF);
}
static void flushkeys(void)
{
    while (KbdPeek())
        KbdCharIn();
}
static void line80(void)
{
    short i;
    for (i = 0; i < 79; i++)
        putc('\xC4');
    puts("\r\n");
}
static short getl(char *b, short max)   /* Zeile lesen, 0 = Esc           */
{
    short n = 0, c;
    for (;;) {
        c = key();
        if (c == 27) {
            puts("\r\n");
            return 0;
        }
        if (c == 13) {
            b[n] = 0;
            puts("\r\n");
            return n;
        }
        if (c == 8) {
            if (n) {
                n--;
                puts("\b \b");
            }
        } else if ((unsigned char)c >= ' ' && n < max - 1) {
            b[n++] = (char)c;
            putc((char)c);
        }
    }
}

/* Text mit Umbruch an Leerzeichen, nach 15 Zeilen warten */
static void wrap(const char *p)
{
    short col = 0, row = 0, w, i;
    while (*p) {
        if (*p == '\r') {
            p++;
            continue;
        }
        for (w = 0; p[w] && p[w] != ' ' && p[w] != '\r' && p[w] != '\n' && w < 78; w++)
            ;
        if (*p == '\n' || (col && col + w > 78)) {
            puts("\r\n");
            col = 0;
            if (++row == 15) {
                VioWrtTTY("-- Mehr --", 10);
                key();
                VioWrtTTY("\r          \r", 12);
                row = 0;
            }
            if (*p == '\n' || *p == ' ') {
                p++;
                continue;
            }
        }
        if (!w)
            w = 1;
        for (i = 0; i < w; i++)
            putc(*p == '\t' ? ' ' : *p), p++;
        col += w;
    }
    if (col)
        puts("\r\n");
}

static void t_send(const char *to)      /* to 0 = fragen                  */
{
    unsigned r;
    if (to)
        scopy(wto, to, sizeof(wto));
    else {
        puts("An (Name, * = Arbeitsgruppe): ");
        if (!getl(wto, 17))
            return;
    }
    puts("Text: ");
    if (!getl(tb, 800))
        return;
    r = NetMessageBufferSend("", wto, tb, slen(tb));
    puts(r ? errtext(r) : "Gesendet.");
    puts("\r\n");
}

static void t_show(void)                /* rb zeigen, Tasten              */
{
    static char from[34], hm[6];
    char *to = nextz(rb), *tx = nextz(to);
    unsigned c;
    scopy(from, rb, sizeof(from));
    clock5(hm);
    puts("\r\n");
    line80();
    puts("Nachricht von ");
    puts(from);
    puts(" an ");
    puts(to);
    puts(", ");
    puts(hm);
    puts("\r\n");
    line80();
    crlf(tx);
    DosBeep(1000, 150);
    /* wer gerade tippt, soll sie nicht aus Versehen wegdruecken */
    wrap(tb);
    line80();
    for (;;) {
        puts("[Eingabe] Weiter   [A] Antworten ");
        DosSleep(600);
        flushkeys();
        do
            c = up((char)key());
        while (c != 13 && c != 27 && c != 'A');
        puts("\r\n");
        if (c != 'A')
            return;
        t_send(from);
    }
}

/* steht eine DOS-Box mit Grafik vorn? */
#ifdef FAPI32
#define box_gfx() 0
#else
static short box_gfx(void)
{
    static struct fapi_viogfx v;
    unsigned t;
    for (t = 0; t < 32; t++) {
        v.task = t;
        v.len = 0;
        v.off = 0;
        v.gfx = v.front = 0;
        if (!fapi_call(FAPI_VIOWIN, VW_GFX, 0, (unsigned)&v) && v.front && v.gfx)
            return 1;
    }
    return 0;
}

#endif

static void text_main(void)
{
    if (autoend && !texton) {           /* vom Dienst, ohne Konsole       */
        short n;
        for (n = 0; box_gfx() && n < 1200; n++) {
            if (n % 30 == 0)
                DosBeep(1000, 150);
            DosSleep(1000);
        }
        scopy(tb, "C", sizeof(tb));
        DosGetEnv("COMSPEC", tb, 40);
        scopy(tb + 1, ":\\DOS\\POPUP.EXE /TEXT", 40);
        DosExit(DosExecPgm(tb, EXEC_ASYNC) ? 1 : 0);
    }
    VioSetTitle("Nachrichten");
    if (!autoend) {
        slot_open();
        if (slot_err == NBME_EXISTS) {
            puts("POPUP l\x84uft schon.\r\n");
            DosExit(1);
        }
        own_name();
        puts("Warten auf Nachrichten");
        if (me[0]) {
            puts(" an ");
            puts(me);
        }
        puts(". [S] Senden  [Esc] Ende\r\n");
        if (slot_err) {
            puts(errtext(NBME_NETDOWN));
            puts("\r\n");
        }
    }
    for (;;) {
        if (slot_read(autoend ? 300 : 500)) {
            t_show();
            continue;
        }
        if (autoend)                    /* keine mehr da                  */
            break;
        while (KbdPeek()) {
            short c = key();
            if (c == 27)
                goto end;
            if (up((char)c) == 'S')
                t_send(0);
        }
    }
end:
    if (slot)
        DosDeleteMailslot(slot);
    DosExit(0);
}

/* ==== Oberflaeche ===================================================== */
static HWND hmain, hlist, htext, hhead, hbtn[3];
static HMENU mopt;
static BYTE o_sound, o_raise, seen;
static BYTE tpl[700];

static void f_get(WORD off, char *d, WORD max)  /* Zeichenkette aus st    */
{
    WORD i;
    for (i = 0; i + 1 < max && st[off + i]; i++)
        d[i] = st[off + i];
    d[i] = 0;
}
static WORD f_next(WORD off)
{
    while (st[off]) off++;
    return off + 1;
}
static WORD f_put(WORD off, const char *s)
{
    do
        st[off++] = *s;
    while (*s++);
    return off;
}

static void drop(short i)
{
    WORD o = mg[i].off, l = mg[i].len, k;
    for (k = o; k + l < st_used; k++)
        st[k] = st[k + l];
    st_used -= l;
    for (nm--; i < nm; i++) {
        mg[i].off = mg[i + 1].off - l;
        mg[i].len = mg[i + 1].len;
    }
}

static short cursel(void) { return (short)GuiSendMessage(hlist, LB_GETCURSEL, 0, 0); }

static void show_sel(void)
{
    static char h[90];
    short i = cursel();
    WORD o;
    if (i < 0 || i >= nm) {
        GuiSetWindowText(hhead, nm ? "" : slot ? "Keine Nachrichten" :
                         "Der Dienst NETBIOS l\xE4uft nicht.");
        GuiSetWindowText(htext, "");
    } else {
        o = mg[i].off;
        scopy(h, "Von ", sizeof(h));
        f_get(f_next(o), h + 4, 34);
        scat(h, " an ", sizeof(h));
        o = f_next(f_next(o));
        f_get(o, h + slen(h), 34);
        scat(h, ", ", sizeof(h));
        f_get(mg[i].off, h + slen(h), 8);
        GuiSetWindowText(hhead, h);
        f_get(f_next(o), tb, sizeof(tb));
        GuiSetWindowText(htext, tb);
    }
    GuiEnableWindow(hbtn[0], i >= 0 && i < nm);
    GuiEnableWindow(hbtn[2], i >= 0 && i < nm);
}

static void caption(void)
{
    char t[40], *p;
    scopy(t, title, sizeof(t));
    if (me[0]) {
        scat(t, " - ", sizeof(t));
        scat(t, me, sizeof(t));
    }
    if (nm) {
        for (p = t; *p; p++) ;
        *p++ = ' '; *p++ = '(';
        if (nm >= 10)
            *p++ = (char)('0' + nm / 10);
        *p++ = (char)('0' + nm % 10);
        *p++ = ')'; *p = 0;
    }
    GuiSetWindowText(hmain, t);
}

/* Nachricht aus rb aufnehmen */
static void store(void)
{
    static char hm[6], ln[100];
    char *to = nextz(rb), *tx = nextz(to);
    WORD need, o, i, k;
    crlf(tx);
    GuiOemToAnsi(tb, tb);
    GuiOemToAnsi(rb, rb);
    GuiOemToAnsi(to, to);
    clock5(hm);
    if (slen(rb) > 32) rb[32] = 0;
    if (slen(to) > 32) to[32] = 0;
    need = 6 + slen(rb) + 1 + slen(to) + 1 + slen(tb) + 1;
    while (nm && (nm == NMAX || st_used + need > STORE)) {
        drop(0);                        /* die aelteste geht              */
        GuiSendMessage(hlist, LB_DELETESTRING, 0, 0);
    }
    mg[nm].off = o = st_used;
    mg[nm].len = need;
    o = f_put(o, hm);
    o = f_put(o, rb);
    o = f_put(o, to);
    f_put(o, tb);
    st_used += need;
    nm++;
    scopy(ln, hm, sizeof(ln));
    scat(ln, "\t", sizeof(ln));
    scat(ln, rb, sizeof(ln));
    scat(ln, "\t", sizeof(ln));
    i = slen(ln);
    for (k = 0; tb[k] && i < sizeof(ln) - 1; k++)
        if (tb[k] != '\r')
            ln[i++] = tb[k] == '\n' || tb[k] == '\t' ? ' ' : tb[k];
    ln[i] = 0;
    GuiSendMessageStr(hlist, LB_ADDSTRING, 0, ln);
}

static void poll(void)
{
    short neu = 0;
    BYTE had = slot != 0;
    while (slot_read(0)) {
        store();
        neu++;
    }
    if (had != (slot != 0)) {
        if (slot)
            own_name();
        caption();
        show_sel();
    }
    if (!neu)
        return;
    if (cursel() < 0 || !GuiIsWindowVisible(hmain) || GuiIsIconic(hmain) ||
        GuiGetActiveWindow() != hmain)  /* sonst bleibt, was gelesen wird */
        GuiSendMessage(hlist, LB_SETCURSEL, nm - 1, 0);
    caption();
    show_sel();
    if (o_sound)
        GuiMessageBeep(MB_ICONINFORMATION);
    if (o_raise && seen) {
        if (GuiIsIconic(hmain))
            GuiOpenIcon(hmain);
        GuiBringWindowToTop(hmain);
    }
}

static void del(short all)
{
    short i = cursel();
    if (all) {
        nm = 0;
        st_used = 0;
        GuiSendMessage(hlist, LB_RESETCONTENT, 0, 0);
    } else {
        if (i < 0 || i >= nm)
            return;
        drop(i);
        GuiSendMessage(hlist, LB_DELETESTRING, i, 0);
        if (nm)
            GuiSendMessage(hlist, LB_SETCURSEL, i < nm ? i : nm - 1, 0);
    }
    if (!nm && autoend) {
        GuiPostMessage(hmain, WM_CLOSE, 0, 0);
        return;
    }
    caption();
    show_sel();
}

/* ---- Senden ---------------------------------------------------------- */
static long d_send(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiSendDlgItemMessage(h, ID_TO, EM_LIMITTEXT, 16, 0);
        GuiSendDlgItemMessage(h, ID_MSG, EM_LIMITTEXT, TEXTMAX, 0);
        GuiSetDlgItemText(h, ID_TO, wto);
        if (wto[0]) {
            GuiSetFocus(GuiGetDlgItem(h, ID_MSG));
            return 0;
        }
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (wp == ID_ALL) {
        GuiEnableWindow(GuiGetDlgItem(h, ID_TO), !GuiIsDlgButtonChecked(h, ID_ALL));
        return 1;
    }
    if (wp == IDCANCEL) {
        GuiEndDialog(h, 0);
        return 1;
    }
    if (wp == IDOK) {
        unsigned r;
        GuiGetDlgItemText(h, ID_TO, wto, 17);
        if (GuiIsDlgButtonChecked(h, ID_ALL)) {
            wto[0] = '*';
            wto[1] = 0;
        }
        if (!wto[0]) {
            GuiMessageBeep(0);
            GuiSetFocus(GuiGetDlgItem(h, ID_TO));
            return 1;
        }
        GuiGetDlgItemText(h, ID_MSG, tb, TEXTMAX + 1);
        if (!tb[0]) {
            GuiMessageBeep(0);
            GuiSetFocus(GuiGetDlgItem(h, ID_MSG));
            return 1;
        }
        GuiAnsiToOem(wto, wto);
        GuiAnsiToOem(tb, tb);
        r = NetMessageBufferSend("", wto, tb, slen(tb));
        if (r) {                        /* Fenster bleibt, Text auch      */
            scopy(tb, errtext(r), 80);
            GuiOemToAnsi(tb, tb);
            GuiMessageBox(h, tb, title, MB_OK | MB_ICONEXCLAMATION);
            return 1;
        }
        GuiEndDialog(h, 1);
        return 1;
    }
    return 0;
}
static void dlg_send(const char *to)
{
    struct dlgb d;
    scopy(wto, to, sizeof(wto));
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 20, 20, 230, 132,
             "Nachricht senden");
    DlgItem(&d, 8, 10, 24, 9, 0xFFFF, SS_LEFT, "STATIC", "&An:");
    DlgItem(&d, 34, 8, 80, 12, ID_TO, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 122, 9, 104, 11, ID_ALL, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "Ganze Arbeits&gruppe");
    DlgItem(&d, 8, 26, 60, 9, 0xFFFF, SS_LEFT, "STATIC", "&Text:");
    DlgItem(&d, 8, 36, 214, 70, ID_MSG, ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN |
            WS_BORDER | WS_VSCROLL | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 66, 112, 46, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "&Senden");
    DlgItem(&d, 120, 112, 46, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    GuiDialogBox(tpl, d.n, hmain, d_send, 0);
    GuiSetFocus(hlist);
}
static void reply(void)
{
    static char t[34];
    short i = cursel();
    if (i < 0 || i >= nm)
        return;
    f_get(f_next(mg[i].off), t, 17);
    dlg_send(t);
}

static void layout(short cx, short cy)
{
    short lh = (cy - 60) / 3, y, i;
    if (cx < 120 || cy < 120)
        return;
    GuiMoveWindow(hlist, 6, 6, cx - 12, lh, 1);
    y = 6 + lh + 6;
    GuiMoveWindow(hhead, 8, y, cx - 16, 16, 1);
    y += 18;
    GuiMoveWindow(htext, 6, y, cx - 12, cy - y - 36, 1);
    for (i = 0; i < 3; i++)
        GuiMoveWindow(hbtn[i], 6 + i * 126, cy - 30, 120, 24, 1);
}

static void opt(WORD id, BYTE *v, const char *nam)
{
    *v = !*v;
    GuiCheckMenuItem(mopt, id, *v ? MF_CHECKED : MF_UNCHECKED);
#ifdef FAPI32
    GuiWriteProfile("WIN.INI", "Popup", nam, *v ? "1" : "0");
#else
    GuiRegSetDword(regkey, nam, *v);
#endif
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static const char *const lab[3] = { "&Antworten...", "&Neue Nachricht...", "&L\xF6schen" };
    static const int tabs[2] = { 26, 80 };
    short i;
    switch (m) {
    case WM_CREATE:
        hlist = GuiCreateWindow(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP |
                                WS_VSCROLL | LBS_NOTIFY | LBS_USETABSTOPS | LBS_NOINTEGRALHEIGHT,
                                0, 0, 0, 0, h, ID_LIST, 0);
        GuiSendMessageBuf(hlist, LB_SETTABSTOPS, 2, (void *)tabs, sizeof(tabs), 0);
        hhead = GuiCreateWindow(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                                0, 0, 0, 0, h, ID_HEAD, 0);
        htext = GuiCreateWindow(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP |
                                WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                                0, 0, 0, 0, h, ID_TEXT, 0);
        for (i = 0; i < 3; i++)
            hbtn[i] = GuiCreateWindow(0, "BUTTON", lab[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                                      BS_PUSHBUTTON, 0, 0, 0, 0, h, ID_REPLY + i, 0);
        i = (short)GuiGetStockObject(ANSI_VAR_FONT);
        GuiSendMessage(hlist, WM_SETFONT, i, 0);
        GuiSendMessage(htext, WM_SETFONT, i, 0);
        GuiSetTimer(h, 1, 1000);
        return 0;
    case WM_SIZE:
        if (wp != 1)
            layout(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_SETFOCUS:
        GuiSetFocus(hlist);
        return 0;
    case WM_CTLCOLOR:
        if (HIWORD(lp) == CTLCOLOR_STATIC)
            return acc_gray(wp, lp);
        break;
    case WM_TIMER:
        poll();
        return 0;
    case WM_COMMAND:
        switch (wp) {
        case ID_LIST:
            if (HIWORD(lp) == LBN_SELCHANGE)
                show_sel();
            else if (HIWORD(lp) == LBN_DBLCLK)
                reply();
            break;
        case ID_REPLY: reply(); break;
        case ID_NEW: dlg_send(""); break;
        case ID_DEL: del(0); break;
        case ID_DELALL: del(1); break;
        case ID_SOUND: opt(ID_SOUND, &o_sound, "Sound"); break;
        case ID_RAISE: opt(ID_RAISE, &o_raise, "Raise"); break;
        case ID_EXIT: GuiSendMessage(h, WM_CLOSE, 0, 0); break;
        case ID_INFO:
            GuiMessageBox(h, "Nachrichten der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Tauscht kurze Nachrichten mit anderen AT-DOS-Rechnern,\n"
                          "WinPopup (Windows f\xFCr Workgroups) und NET SEND aus.",
                          title, MB_OK | MB_ICONINFORMATION);
            break;
        }
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static BOOL other(void)                 /* laeuft schon: nach vorn holen  */
{
    static char c[20];
    HWND h = GuiGetWindow(GuiGetDesktopWindow(), GW_CHILD);
    for (; h; h = GuiGetWindow(h, GW_HWNDNEXT)) {
        GuiGetClassName(h, c, sizeof(c));
        if (same(c, "ATPopup")) {
            if (GuiIsIconic(h))
                GuiOpenIcon(h);
            GuiBringWindowToTop(h);
            return 1;
        }
    }
    return 0;
}

static void gui_main(void)
{
    HMENU mb, m1, m2;
    MSG mg1;
    unsigned s;
    if (other())
        return;
    s = DosAllocSeg(STORE);
    if (!s || s >= FAPI_ERR_FIRST) {
        GuiMessageBox(0, "Zu wenig Speicher.", title, MB_OK | MB_ICONHAND);
        return;
    }
    st = (char __far *)MK_FP(s, 0);
#ifdef FAPI32
    o_sound = GuiGetProfileInt("WIN.INI", "Popup", "Sound", 1) != 0;
    o_raise = GuiGetProfileInt("WIN.INI", "Popup", "Raise", 1) != 0;
#else
    o_sound = GuiRegGetDword(regkey, "Sound", 1) != 0;
    o_raise = GuiRegGetDword(regkey, "Raise", 1) != 0;
#endif
    slot_open();
    own_name();
    GuiOemToAnsi(me, me);
    GuiRegisterClass("ATPopup", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_NEW, "&Neu...\tStrg+N");
    GuiAppendMenu(m1, MF_STRING, ID_REPLY, "&Antworten...\tStrg+R");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_DEL, "&L\xF6schen\tEntf");
    GuiAppendMenu(m1, MF_STRING, ID_DELALL, "A&lle l\xF6schen");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_EXIT, "&Beenden");
    mopt = GuiCreatePopupMenu();
    GuiAppendMenu(mopt, MF_STRING | (o_sound ? MF_CHECKED : 0), ID_SOUND, "&Klang");
    GuiAppendMenu(mopt, MF_STRING | (o_raise ? MF_CHECKED : 0), ID_RAISE, "&Fenster nach vorn");
    m2 = GuiCreatePopupMenu();
    GuiHelpMenu(m2, HLP_MESSAGES, 1);
    GuiAppendMenu(m2, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m2, MF_STRING, ID_INFO, "I&nfo...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Nachricht");
    GuiAppendMenu(mb, MF_POPUP, mopt, "&Optionen");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Hilfe");
    hmain = GuiCreateWindow(0, "ATPopup", title, WS_OVERLAPPEDWINDOW, 90, 70, 402, 310, 0, mb, 0);
    poll();
    caption();
    show_sel();
    if (nm || !autoend) {
        seen = 1;
        GuiShowWindow(hmain, SW_SHOWNORMAL);
        GuiUpdateWindow(hmain);
        GuiSetFocus(hlist);
        while (GuiGetMessage(&mg1, 0, 0, 0)) {
            if (mg1.message == WM_KEYDOWN) {
                BOOL c = GuiGetKeyState(0x11) < 0;
                WORD id = c && mg1.wParam == 'N' ? ID_NEW : c && mg1.wParam == 'R' ? ID_REPLY :
                          mg1.wParam == 0x2E && mg1.hwnd == hlist ? ID_DEL : 0;
                if (id) {
                    GuiSendMessage(hmain, WM_COMMAND, id, 0);
                    continue;
                }
            }
            if (GuiIsDialogMessage(hmain, &mg1))
                continue;
            GuiTranslateMessage(&mg1);
            GuiDispatchMessage(&mg1);
        }
    }
    if (slot)
        DosDeleteMailslot(slot);
}

void main(void)
{
    char *p;
    short text = 0;
    DosGetArgs(cmd);
    for (p = skip(cmd); *p; p = next_word(p)) {
        word(p, wto, sizeof(wto));
        if (same(wto, "/AUTO"))
            autoend = 1;
        else if (same(wto, "/TEXT")) {
            text = 1;
            texton = 1;
            autoend = 1;
        } else {
            puts("POPUP: Nachrichten an diesen Rechner anzeigen und beantworten.\r\n\r\n"
                 "POPUP     in der Oberfl\x84" "che als Fenster, sonst im Textmodus\r\n\r\n"
                 "Senden ohne Fenster: NET SEND Name Text\r\n");
            DosExit(1);
        }
    }
    if (!text && GUI_THERE() && GuiInit("POPUP")) {
        gui_main();
        GuiTerm();
        DosExit(0);
    }
    text_main();
}
