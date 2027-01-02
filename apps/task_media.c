/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MEDIA - Medienwiedergabe der Oberflaeche (docs/MULTIMEDIA.md Stufe 4)
 *
 * Eigener Entwurf: spielt alles, wofuer es ein MCI-Geraet gibt - Video
 * (AVI), Klang (WAV), MIDI und Audio-CDs. Oben eine Anzeige (Geraet,
 * Datei, Stelle/Laenge, Zustand), darunter eine Leiste zum Springen und
 * die Knoepfe Spielen, Pause, Stopp, Auswerfen. Gesteuert wird nur ueber
 * MCI-Befehle als Text (GuiMciSend = mciSendString), viermal je Sekunde
 * fragt das Programm Stelle und Zustand ab; nie mit "wait" (der Server
 * wartete sonst mit). Videos laufen im eigenen Fenster des Geraets.
 * MP3, M4A, FLAC, Ogg, Opus, WMA, AIFF und was sonst angemeldet ist (6.9): Codec-Dienst
 * (codstr.h) in eigenen Threads, ohne MCI.
 * Aufruf: MEDIA [Datei] - mit Datei spielt es gleich. FX-Prozess.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "util.h"
#ifdef FAPI32
#include "codnone.h"                    /* 7.x: noch kein Codec-Dienst     */
#else
#include "codstr.h"
#include "../codec/muldiv.h"
#endif

#define ID_PLAY     1
#define ID_PAUSE    2
#define ID_STOP     3
#define ID_AUSWURF  4
#define ID_LEISTE   10
#define ID_OEFFNEN  20
#define ID_CD       21
#define ID_SCHLIESS 22
#define ID_ENDE     23
#define ID_WDH      24
#define ID_INFO     25

#define AW 340                          /* Breite der Anzeige            */
#define AH 44

static const char app[] = "Medienwiedergabe";
static const char al[] = " medienw";    /* Alias (mit Leerzeichen davor) */
static const char filt[] = "Video (AVI)|*.AVI|"
                           "Klang (WAV)|*.WAV|MIDI|*.MID;*.RMI|Alle Dateien|*.*";
static HWND hmain, hbar, hbtn[4];
static HMENU hdev;
static char name[80];                   /* Anzeige: Datei oder "CD-Audio" */
static char kind[24];                   /* Geraetetyp (status ... device type) */
static char ans[128];
static unsigned char open_, cd_, wdh, mode_, running;
static unsigned char cod_;              /* 1 = ueber den Codec-Dienst    */
static unsigned long len, pos;
static unsigned shift;                  /* Leiste: Stelle >> shift        */

/* ---- Text und Zahlen (ohne 32-Bit-Multiplikation/Division) ------------- */
static char *put_ul(char *p, unsigned long v)
{
    static const unsigned long pw[] = { 1000000000UL, 100000000UL, 10000000UL, 1000000UL,
                                        100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    unsigned i, any = 0;
    for (i = 0; i < 10; i++) {
        char c = '0';
        while (v >= pw[i]) {
            v -= pw[i];
            c++;
        }
        if (c != '0' || any || i == 9) {
            *p++ = c;
            any = 1;
        }
    }
    *p = 0;
    return p;
}
static unsigned long get_ul(const char *s)
{
    unsigned long v = 0;
    while (*s == ' ')
        s++;
    while (*s >= '0' && *s <= '9')
        v = (v << 3) + (v << 1) + (unsigned)(*s++ - '0');
    return v;
}
/* Millisekunden als m:ss */
static char *mmss(char *p, unsigned long ms)
{
    unsigned m = 0, s = 0;
    while (ms >= 60000UL) {
        ms -= 60000UL;
        m++;
    }
    while (ms >= 1000UL) {
        ms -= 1000UL;
        s++;
    }
    p = put_ul(p, m);
    *p++ = ':';
    *p++ = (char)('0' + s / 10);
    *p++ = (char)('0' + s % 10);
    *p = 0;
    return p;
}

/* ---- MCI -------------------------------------------------------------- */
/* Befehl "<verb> medienw <rest>" -> 0 oder MCIERR_*, Antwort in ans */
static DWORD mci(const char *verb, const char *rest)
{
    static char c[200];
    scopy(c, verb, sizeof(c));
    scat(c, al, sizeof(c));
    if (rest) {
        scat(c, " ", sizeof(c));
        scat(c, rest, sizeof(c));
    }
    ans[0] = 0;
    return GuiMciSend(c, ans, sizeof(ans));
}
static void err_box(DWORD e)
{
    static char t[160];
    if (e == 0x100 + 9)                 /* MCIERR_DEVICE_OPEN: je Art    */
        scopy(t, "Ein anderes Programm hat schon eine Datei dieser\n"
                 "Art ge\xF6" "ffnet, vielleicht eine zweite Medienwiedergabe.\n"
                 "Bitte dort erst schlie\xDF" "en.", sizeof(t));
    else if (!GuiMciError(e, t, sizeof(t)) || !t[0])
        scopy(t, "Unbekannter MCI-Fehler.", sizeof(t));
    GuiMessageBox(hmain, t, app, MB_OK | MB_ICONEXCLAMATION);
}

/* ---- Codec-Dienst ------------------------------------------------------ */
static void cod_err(unsigned e)
{
    static char t[200], a[FAPI_PATHLEN];
    scopy(t, e == CS_FILE ? "Die Datei l\xE4sst sich nicht \xF6" "ffnen." :
             e == CS_EMPTY ? "In der Datei ist nichts, was sich hier spielen l\xE4sst." :
             e == CS_NODEC ? "F\xFC" "r dieses Format ist kein Dekoder angemeldet." :
             e == CS_NORDR ? "Der Dateileser fehlt:\n" :
             e == CB_NOFILE ? "Der Dekoder fehlt:\n" :
             e == CB_NOCPU ? "Dieses Format braucht mindestens einen 486." :
             e == CB_NOFPU ? "Dieses Format braucht einen Koprozessor." :
             e == CB_NOMEM ? "Der Speicher reicht nicht." :
             "Der Dekoder nimmt die Datei nicht an.", sizeof(t));
    if (e == CS_NORDR || e == CB_NOFILE) {
        GuiOemToAnsi(cs_mod_path, a);
        scat(t, a, sizeof(t));
    }
    GuiMessageBox(hmain, t, app, MB_OK | MB_ICONEXCLAMATION);
}
/* ab p spielen; vorher angehalten */
static void cod_play(unsigned long p)
{
    pos = cs_seek(p);
    if (cs_go()) {
        cod_err(CB_NOMEM);
        mode_ = 3;
        return;
    }
    running = 1;
    mode_ = 1;
}
static int cod_poll(void)
{
    unsigned long op = pos;
    if (mode_ != 1)
        return 0;
    if (cs_busy) {
        pos = cs_where();
        return pos != op;
    }
    running = 0;                        /* Ende                          */
    mode_ = 3;
    pos = len;
    if (cs_result == CSR_NOAUD) {
        pos = 0;
        GuiMessageBox(hmain, "Die Soundkarte fehlt oder ist belegt.", app,
                      MB_OK | MB_ICONEXCLAMATION);
    } else if (wdh && cs_result == CSR_END)
        cod_play(0);
    return 1;
}

static void enable(void)
{
    GuiEnableWindow(hbtn[0], open_ && mode_ != 1);
    GuiEnableWindow(hbtn[1], open_ && (mode_ == 1 || mode_ == 2));
    GuiEnableWindow(hbtn[2], open_ && (mode_ == 1 || mode_ == 2 || pos));
    GuiEnableWindow(hbtn[3], open_ && cd_);
    GuiEnableWindow(hbar, open_ && len);
    GuiEnableMenuItem(hdev, ID_SCHLIESS, open_ ? 0 : MF_GRAYED);
}

/* Stelle und Zustand holen; 1 = geaendert */
static int poll(void)
{
    unsigned long op = pos;
    unsigned char om = mode_;
    if (!open_)
        return 0;
    if (cod_)
        return cod_poll();
    if (!mci("status", "position"))
        pos = get_ul(ans);
    if (!mci("status", "mode")) {
        if (same(ans, "playing"))
            mode_ = 1;
        else if (same(ans, "paused"))
            mode_ = 2;
        else if (same(ans, "stopped"))
            mode_ = 3;
        else if (same(ans, "seeking"))
            mode_ = 4;
        else if (same(ans, "open"))
            mode_ = 5;
        else
            mode_ = 6;                  /* not ready / unbekannt         */
    }
    if (running && mode_ == 3 && om == 1) {     /* zu Ende gespielt      */
        if (wdh) {
            mci("seek", "to start");
            mci("play", 0);
            mode_ = 1;
        } else
            running = 0;
    }
    return pos != op || mode_ != om;
}

static void set_bar(void)
{
    unsigned long l = len;
    shift = 0;
    while (l > 1000UL) {
        l >>= 1;
        shift++;
    }
    GuiSetScrollRange(hbar, SB_CTL, 0, (short)l, 0);
    GuiSetScrollPos(hbar, SB_CTL, (short)(pos >> shift), 1);
}

static void show(void)
{
    static RECT r = { 8, 8, 8 + AW, 8 + AH };
    GuiInvalidateRect(hmain, &r, 0);
    if (open_ && len)
        GuiSetScrollPos(hbar, SB_CTL, (short)(pos >> shift), 1);
    enable();
}

static void do_close(void)
{
    if (open_ && !cod_) {
        mci("stop", 0);
        mci("close", 0);
    }
    cs_close();
    open_ = cod_ = cd_ = running = 0;
    mode_ = 0;
    len = pos = 0;
    name[0] = kind[0] = 0;
    GuiSetWindowText(hmain, app);
    GuiSetScrollRange(hbar, SB_CTL, 0, 0, 1);
    show();
}

static void opened(const char *path)
{
    static char t[120];
    scopy(name, path ? base_name((char *)path) : "CD-Audio", sizeof(name));
    scopy(t, app, sizeof(t));
    scat(t, " - ", sizeof(t));
    scat(t, name, sizeof(t));
    GuiSetWindowText(hmain, t);
    pos = 0;
    poll();
    set_bar();
    show();
}
static unsigned cod_open(const char *path)
{
    static char o[FAPI_PATHLEN];
    unsigned e, i;
    GuiAnsiToOem(path, o);
    e = cs_open(o, 0, 0);
    if (e)
        return e;
    open_ = cod_ = 1;
    mode_ = 5;
    len = cs.total;
    if (cs.format == CODEC_ID('v','o','r','b'))
        scopy(kind, "Vorbis", sizeof(kind));
    else if ((cs.format & 0xFFFFFFUL) == CODEC_ID('p','c','m',0))
        scopy(kind, "PCM", sizeof(kind));
    else if (cs.format == CODEC_ID('m','s','a','d') || cs.format == CODEC_ID('i','m','a','w'))
        scopy(kind, "ADPCM", sizeof(kind));
    else {
        for (i = 0; i < 4; i++)
            kind[i] = up(((char *)&cs.format)[i]);
        while (i && kind[i - 1] == ' ')
            i--;
        kind[i] = 0;
    }
    if (cs.bitrate >= 1000) {
        scat(kind, " ", sizeof(kind));
        put_ul(kind + slen(kind), muldiv(cs.bitrate, 1, 1000));
        scat(kind, " kbit/s", sizeof(kind));
    }
    opened(path);
    return 0;
}

/* Datei oder CD oeffnen (path == 0: CD-Audio) */
static int do_open(const char *path)
{
    static char c[FAPI_PATHLEN + 40];
    DWORD e;
    unsigned k = CS_UNKNOWN;
    do_close();
    if (path && cs_known(path)) {
        k = cod_open(path);
        if (!k)
            return 1;
        if (k != CS_UNKNOWN) {
            cod_err(k);
            show();
            return 0;
        }
    }
    if (path) {
        scopy(c, "open \"", sizeof(c));
        scat(c, path, sizeof(c));
        scat(c, "\" alias", sizeof(c));
        scat(c, al, sizeof(c));
    } else
        scopy(c, "open cdaudio alias medienw shareable", sizeof(c));
    ans[0] = 0;
    if ((e = GuiMciSend(c, ans, sizeof(ans))) != 0) {
        if (path && k == CS_UNKNOWN && !cod_open(path))
            return 1;                   /* Endung fremd, Inhalt bekannt  */
        err_box(e);
        show();
        return 0;
    }
    open_ = 1;
    cd_ = path == 0;
    if (!mci("capability", "device type"))
        scopy(kind, same(ans, "avivideo") ? "Video" : same(ans, "waveaudio") ? "Klang" :
                    same(ans, "sequencer") ? "MIDI" : same(ans, "cdaudio") ? "CD-Audio" : ans,
              sizeof(kind));
    mci("set", "time format milliseconds");
    len = mci("status", "length") ? 0 : get_ul(ans);
    opened(path);
    return 1;
}

static void play(void)
{
    DWORD e;
    if (!open_)
        return;
    poll();
    if (cod_) {
        if (mode_ != 1)
            cod_play(len && pos + 50 >= len ? 0 : pos);
        return;
    }
    if (len && pos + 50 >= len)         /* am Ende: von vorn             */
        mci("seek", "to start");
    if ((e = mci("play", 0)) != 0) {
        err_box(e);
        return;
    }
    running = 1;
    mode_ = 1;
}

static void seek_to(unsigned long p)
{
    char t[24];
    unsigned char was = mode_ == 1;
    if (!open_)
        return;
    if (p > len)
        p = len;
    if (cod_) {
        cs_stop();
        pos = p;
        if (was)
            cod_play(p);
        return;
    }
    scopy(t, "to ", sizeof(t));
    put_ul(t + 3, p);
    mci("seek", t);
    if (was)
        mci("play", 0);
    pos = p;
}

static void paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    RECT r;
    HBRUSH b;
    static char t[120];
    char *p;
    r.left = 8;
    r.top = 8;
    r.right = 8 + AW;
    r.bottom = 8 + AH;
    b = GuiCreateSolidBrush(RGB(0, 0, 0));
    GuiFillRect(dc, &r, b);
    GuiDeleteObject(b);
    GuiSetBkMode(dc, TRANSPARENT);
    GuiSetTextColor(dc, RGB(0, 255, 0));
    r.top += 4;
    if (!open_)
        scopy(t, "Keine Datei ge\xF6" "ffnet (Datei, \xD6" "ffnen)", sizeof(t));
    else {
        p = mmss(t, pos);
        *p++ = ' '; *p++ = '/'; *p++ = ' ';
        p = mmss(p, len);
        scopy(p, mode_ == 1 ? "   spielt" : mode_ == 2 ? "   Pause" :
                 mode_ == 5 ? "   offen" : mode_ == 6 ? "   nicht bereit" : "", 20);
    }
    GuiDrawTextB(dc, t, -1, &r, DT_CENTER | DT_SINGLELINE);
    if (open_) {
        r.top += 18;
        scopy(t, kind, sizeof(t));
        scat(t, ": ", sizeof(t));
        if (slen(t) + slen(name) > AW / 8) {    /* lang: Anfang zeigen    */
            scat(t, name, AW / 8 - 3);
            scat(t, "...", sizeof(t));
        } else
            scat(t, name, sizeof(t));
        GuiSetTextColor(dc, RGB(0, 160, 0));
        GuiDrawTextB(dc, t, -1, &r, DT_CENTER | DT_SINGLELINE);
    }
    GuiEndPaint(h, &ps);
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static const char *lab[4] = { "Spielen", "Pause", "Stopp", "Auswurf" };
    static char file[260], fl[560];
#ifndef FAPI32
    static char ex[200];
#endif
    short i;
    switch (m) {
    case WM_CREATE:
        hbar = GuiCreateWindow(0, "SCROLLBAR", "", WS_CHILD | WS_VISIBLE | SBS_HORZ,
                               8, 8 + AH + 6, AW, 16, h, ID_LEISTE, 0);
        for (i = 0; i < 4; i++)
            hbtn[i] = GuiCreateWindow(0, "BUTTON", lab[i], WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                      8 + i * 86, 8 + AH + 28, 82, 24, h, ID_PLAY + i, 0);
        GuiSetTimer(h, 1, 250);
        return 0;
    case WM_TIMER:
        if (poll())
            show();
        return 0;
    case WM_HSCROLL: {
        unsigned long p = pos, step = len >> 4;
        if (!open_ || !len)
            return 0;
        switch (wp) {
        case SB_LINEUP:   p = p > 1000 ? p - 1000 : 0; break;
        case SB_LINEDOWN: p += 1000; break;
        case SB_PAGEUP:   p = p > step ? p - step : 0; break;
        case SB_PAGEDOWN: p += step; break;
        case SB_TOP:      p = 0; break;
        case SB_BOTTOM:   p = len; break;
        case SB_THUMBTRACK:
            GuiSetScrollPos(hbar, SB_CTL, (short)LOWORD(lp), 1);
            return 0;
        case SB_THUMBPOSITION: p = (unsigned long)LOWORD(lp) << shift; break;
        default: return 0;
        }
        seek_to(p);
        show();
        return 0;
    }
    case WM_COMMAND:
        switch (wp) {
        case ID_PLAY:
            play();
            break;
        case ID_PAUSE:
            if (mode_ == 2)
                play();
            else if (cod_) {
                pos = cs_where();
                cs_stop();
                mode_ = 2;
            } else
                mci("pause", 0);
            break;
        case ID_STOP:
            running = 0;
            if (cod_) {
                cs_stop();
                pos = 0;
                mode_ = 3;
                break;
            }
            mci("stop", 0);
            mci("seek", "to start");
            break;
        case ID_AUSWURF:
            mci("set", "door open");
            break;
        case ID_OEFFNEN:
            file[0] = 0;
#ifdef FAPI32
            scopy(fl, "Medien|*.AVI;*.WAV;*.MID;*.RMI|", sizeof(fl));
#else
            cs_exts(ex, sizeof(ex));
            scopy(fl, "Medien|", sizeof(fl));
            scat(fl, ex, sizeof(fl));
            scat(fl, ";*.AVI;*.WAV;*.MID;*.RMI|", sizeof(fl));
            scat(fl, "Musik (MP3, FLAC, WMA usw.)|", sizeof(fl));
            scat(fl, ex, sizeof(fl));
            scat(fl, "|", sizeof(fl));
#endif
            scat(fl, filt, sizeof(fl));
            if (GuiFileDialog(h, 0, "\xD6" "ffnen", fl, file, 170 /* do_open: c */) && file[0] &&
                do_open(file))
                play();
            return 0;
        case ID_CD:
            do_open(0);
            return 0;
        case ID_SCHLIESS:
            do_close();
            return 0;
        case ID_WDH:
            wdh = !wdh;
            GuiCheckMenuItem(hdev, ID_WDH, wdh ? MF_CHECKED : 0);
            return 0;
        case ID_ENDE:
            GuiSendMessage(h, WM_CLOSE, 0, 0);
            return 0;
        case ID_INFO:
#ifdef FAPI32
            GuiMessageBox(h, "Medienwiedergabe der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Spielt Videos (AVI), Kl\xE4nge (WAV), MIDI-Dateien\n"
                          "und Audio-CDs \xFC" "ber die MCI-Ger\xE4te der Oberfl\xE4" "che.\n"
                          "Videos erscheinen in einem eigenen Fenster.\n\n"
                          "Aufruf auch als MEDIA Datei (spielt gleich).",
                          app, MB_OK | MB_ICONINFORMATION);
#else
            GuiMessageBox(h, "Medienwiedergabe der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Spielt Videos (AVI), Kl\xE4nge (WAV), Musik (MP3, AAC,\n"
                          "FLAC, Ogg, Opus, WMA, AIFF), MIDI-Dateien und Audio-CDs.\n"
                          "Videos erscheinen in einem eigenen Fenster.\n\n"
                          "Aufruf auch als MEDIA Datei (spielt gleich).",
                          app, MB_OK | MB_ICONINFORMATION);
#endif
            return 0;
        }
        poll();
        show();
        return 0;
    case WM_PAINT:
        paint(h);
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        do_close();
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    static char args[FAPI_ARGLEN], full[260], line[260];
    HMENU mb, m2;
    char *a;
    if (!GuiInit("MEDIA")) {
        puts("MEDIA l\x84uft nur in der Oberfl\x84" "che (GUI). Ohne Oberfl\x84" "che: PLAY.\r\n");
        DosExit(1);
    }
    GuiRegisterClass("Medien", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    mb = GuiCreateMenu();
    hdev = GuiCreatePopupMenu();
    GuiAppendMenu(hdev, MF_STRING, ID_OEFFNEN, "\xD6" "&ffnen...");
    GuiAppendMenu(hdev, MF_STRING, ID_CD, "&Audio-CD");
    GuiAppendMenu(hdev, MF_STRING, ID_SCHLIESS, "&Schlie\xDF" "en");
    GuiAppendMenu(hdev, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(hdev, MF_STRING, ID_WDH, "&Wiederholen");
    GuiAppendMenu(hdev, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(hdev, MF_STRING, ID_ENDE, "&Beenden");
    m2 = GuiCreatePopupMenu();
    GuiHelpMenu(m2, HLP_PLAYER, 1);
    GuiAppendMenu(m2, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m2, MF_STRING, ID_INFO, "I&nfo...");
    GuiAppendMenu(mb, MF_POPUP, hdev, "&Datei");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Hilfe");
    hmain = GuiCreateWindow(0, "Medien", app, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                            WS_MINIMIZEBOX, 60, 300, AW + 24, AH + 28 + 24 + 64, 0, mb, 0);
    enable();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    DosGetArgs(args);
    a = skip(args);
    if (*a == '"')                      /* "C:\Lange Datei.MP3"          */
        word(a, a, FAPI_ARGLEN);
    if (*a) {
        if (abs_path(a, full))          /* der Server hat ein anderes    */
            scopy(full, a, sizeof(full));  /* aktuelles Verzeichnis      */
        GuiOemToAnsi(full, line);       /* Befehlszeile ist OEM          */
        if (do_open(line))
            play();
    }
    GuiRun();
    GuiTerm();
    DosExit(0);
}
