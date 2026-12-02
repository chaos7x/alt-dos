/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NOTIZEN - Texteditor der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf auf dem EDIT-Feld des Kerns (Text bis knapp 64 KB in der
 * lokalen Halde des Vertreters): Neu, Oeffnen, Speichern (unter), Rueck-
 * gaengig, Ausschneiden/Kopieren/Einfuegen, Alles markieren, Suchen und
 * Weitersuchen (F3), Zeichensatz DOS (OEM, Vorgabe - Dateien aus CMD und
 * EDIT) oder Windows (ANSI). LF allein wird beim Laden zu CR LF. Datei als
 * Argument. FX-Prozess neben GUI.EXE.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"

#define MAXTEXT 60000u
#define CHUNK   4096

#define ID_EDIT     10
#define ID_NEU      100
#define ID_OEFFNEN  101
#define ID_SPEICH   102
#define ID_SPUNTER  103
#define ID_ENDE     104
#define ID_UNDO     110
#define ID_CUT      111
#define ID_COPY     112
#define ID_PASTE    113
#define ID_DEL      114
#define ID_ALL      115
#define ID_SUCHEN   116
#define ID_WEITER   117
#define ID_OEM      120
#define ID_ANSI     121
#define ID_INFO     130

static HWND hmain, hed;
static HMENU hopt;
static char file[FAPI_PATHLEN];         /* ANSI, leer = unbenannt       */
static char ofile[FAPI_PATHLEN];        /* OEM fuer das FAPI            */
static char buf[CHUNK + 8], out[2 * CHUNK + 8], line[300];
static char pat[80];
static BYTE oem = 1;
static const char FILTER[] = "Textdateien (*.TXT)|*.TXT|Alle Dateien (*.*)|*.*";

/* ---- Zeichensatz ---------------------------------------------------------- */
static void conv(char *s, WORD n, int to_ansi)
{
    static char one[2];
    WORD i;
    if (!oem)
        return;
    for (i = 0; i < n; i++)
        if ((BYTE)s[i] >= 0x80) {
            one[0] = s[i];
            one[1] = 0;
            if (to_ansi)
                GuiOemToAnsi(one, one);
            else
                GuiAnsiToOem(one, one);
            s[i] = one[0];
        }
}

static void title(void)
{
    const char *n = file;
    const char *p;
    for (p = file; *p; p++)
        if (*p == '\\' || *p == ':')
            n = p + 1;
    scopy(line, "Notizen - ", sizeof(line));
    scat(line, *n ? n : "(unbenannt)", sizeof(line));
    GuiSetWindowText(hmain, line);
}

static void set_oem(BYTE v)
{
    oem = v;
    GuiCheckMenuItem(hopt, ID_OEM, oem ? MF_CHECKED : MF_UNCHECKED);
    GuiCheckMenuItem(hopt, ID_ANSI, oem ? MF_UNCHECKED : MF_CHECKED);
}

/* ---- Laden, Speichern ------------------------------------------------------- */
static void clear(void)
{
    GuiSetWindowText(hed, "");
    GuiSendMessage(hed, EM_SETMODIFY, 0, 0);
    GuiSendMessage(hed, EM_EMPTYUNDOBUFFER, 0, 0);
}

static int load(const char *ansi)
{
    WORD h, n, i, k;
    unsigned long total = 0;
    BYTE cr = 0;
    scopy(file, ansi, sizeof(file));
    GuiAnsiToOem(file, ofile);
    h = DosOpen(ofile);
    if (FAPI_FAILED(h)) {
        GuiMessageBox(hmain, "Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen.", "Notizen",
                      MB_OK | MB_ICONEXCLAMATION);
        file[0] = 0;
        title();
        return 0;
    }
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    clear();
    for (;;) {
        n = DosRead(h, buf, CHUNK);
        if (FAPI_FAILED(n) || !n)
            break;
        for (i = k = 0; i < n; i++) {            /* LF -> CR LF, ^Z = Ende */
            char c = buf[i];
            if (c == 0x1A)
                break;
            if (c == '\n' && !cr)
                out[k++] = '\r';
            cr = c == '\r';
            out[k++] = c;
        }
        out[k] = 0;
        conv(out, k, 1);
        total += k;
        if (total > MAXTEXT) {
            GuiMessageBox(hmain, "Die Datei ist zu gro\xDF f\xFCr Notizen (\xFC" "ber 60 KB) - "
                          "nur der Anfang ist geladen, Speichern gesperrt.",
                          "Notizen", MB_OK | MB_ICONEXCLAMATION);
            GuiSendMessage(hed, EM_SETREADONLY, 1, 0);
            break;
        }
        GuiSendMessageStr(hed, EM_REPLACESEL, 0, out);
        if (i < n)
            break;
    }
    DosClose(h);
    GuiSendMessage(hed, EM_SETSEL, 0, MAKELONG(0, 0));
    GuiSendMessage(hed, EM_SETMODIFY, 0, 0);
    GuiSendMessage(hed, EM_EMPTYUNDOBUFFER, 0, 0);
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
    title();
    return 1;
}

static int save_to(const char *ansi)
{
    WORD h, len, off, n;
    scopy(line, ansi, sizeof(line));
    GuiAnsiToOem(line, ofile);
    h = DosCreate(ofile);
    if (FAPI_FAILED(h)) {
        GuiMessageBox(hmain, "Die Datei l\xE4\xDFt sich nicht anlegen.", "Notizen",
                      MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    len = GuiGetWindowTextLength(hed);
    for (off = 0; off < len; off += n) {
        n = GuiGetTextPart(hed, off, buf, CHUNK);
        if (!n)
            break;
        conv(buf, n, 0);
        if (DosWrite(h, buf, n) != n) {
            DosClose(h);
            GuiMessageBox(hmain, "Fehler beim Schreiben (Datentr\xE4ger voll?).", "Notizen",
                          MB_OK | MB_ICONEXCLAMATION);
            return 0;
        }
    }
    DosClose(h);
    scopy(file, ansi, sizeof(file));
    GuiSendMessage(hed, EM_SETMODIFY, 0, 0);
    title();
    return 1;
}

static int save_as(void)
{
    scopy(line, file, sizeof(line));
    if (!GuiFileDialog(hmain, 1, "Speichern unter", FILTER, line, sizeof(line)) || !line[0])
        return 0;
    return save_to(line);
}

static int save(void)
{
    if (!file[0])
        return save_as();
    return save_to(file);
}

/* 1 = weitermachen (gespeichert oder verworfen), 0 = abgebrochen */
static int ask_save(void)
{
    short r;
    if (!GuiSendMessage(hed, EM_GETMODIFY, 0, 0))
        return 1;
    r = GuiMessageBox(hmain, "Der Text wurde ge\xE4ndert. Speichern?", "Notizen",
                      MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL)
        return 0;
    return r == IDNO || save();
}

/* ---- Suchen ----------------------------------------------------------------- */
static BYTE upa(BYTE c)
{
    if (c >= 'a' && c <= 'z') return c - 32;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;   /* Latin-1 */
    return c;
}

static void find_next(void)
{
    WORD len = GuiGetWindowTextLength(hed), pl = slen(pat), off, n, i, j;
    DWORD sel = GuiSendMessage(hed, EM_GETSEL, 0, 0);
    WORD start = HIWORD(sel);
    if (!pl)
        return;
    for (off = start; off < len; ) {
        n = GuiGetTextPart(hed, off, buf, CHUNK);
        if (n < pl)
            break;
        for (i = 0; i + pl <= n; i++) {
            for (j = 0; j < pl && upa(buf[i + j]) == upa(pat[j]); j++)
                ;
            if (j == pl) {
                GuiSendMessage(hed, EM_SETSEL, 0, MAKELONG(off + i, off + i + pl));
                return;
            }
        }
        if (n < CHUNK)
            break;
        off += n - pl + 1;                      /* Ueberlappung          */
    }
    scopy(line, "\"", sizeof(line));
    scat(line, pat, sizeof(line));
    scat(line, "\" nicht gefunden.", sizeof(line));
    GuiMessageBox(hmain, line, "Suchen", MB_OK | MB_ICONINFORMATION);
}

/* ---- Fenster ------------------------------------------------------------------ */
static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    RECT r;
    switch (m) {
    case WM_CREATE:
        hed = GuiCreateWindow(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL |
                              ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL, 0, 0, 100, 100,
                              h, ID_EDIT, 0);
        GuiSendMessage(hed, EM_LIMITTEXT, (WORD)MAXTEXT, 0);
        return 0;
    case WM_SIZE:
        GuiGetClientRect(h, &r);
        GuiMoveWindow(hed, 0, 0, r.right, r.bottom, 1);
        return 0;
    case WM_SETFOCUS:
        GuiSetFocus(hed);
        return 0;
    case WM_COMMAND:
        switch (wp) {
        case ID_NEU:
            if (ask_save()) {
                clear();
                GuiSendMessage(hed, EM_SETREADONLY, 0, 0);
                file[0] = 0;
                title();
            }
            return 0;
        case ID_OEFFNEN:
            if (ask_save()) {
                line[0] = 0;
                if (GuiFileDialog(h, 0, "\xD6" "ffnen", FILTER, line, sizeof(line)) && line[0]) {
                    GuiSendMessage(hed, EM_SETREADONLY, 0, 0);
                    load(line);
                }
            }
            return 0;
        case ID_SPEICH: save(); return 0;
        case ID_SPUNTER: save_as(); return 0;
        case ID_ENDE: GuiPostMessage(h, WM_CLOSE, 0, 0); return 0;
        case ID_UNDO: GuiSendMessage(hed, WM_UNDO, 0, 0); return 0;
        case ID_CUT: GuiSendMessage(hed, WM_CUT, 0, 0); return 0;
        case ID_COPY: GuiSendMessage(hed, WM_COPY, 0, 0); return 0;
        case ID_PASTE: GuiSendMessage(hed, WM_PASTE, 0, 0); return 0;
        case ID_DEL: GuiSendMessage(hed, WM_CLEAR, 0, 0); return 0;
        case ID_ALL: GuiSendMessage(hed, EM_SETSEL, 0, MAKELONG(0, 0xFFFF)); return 0;
        case ID_SUCHEN:
            if (GuiInputBox(h, "Suchen", "Suchen nach:", pat, sizeof(pat)))
                find_next();
            return 0;
        case ID_WEITER:
            if (pat[0]) find_next();
            else GuiPostMessage(h, WM_COMMAND, ID_SUCHEN, 0);
            return 0;
        case ID_OEM: set_oem(1); return 0;
        case ID_ANSI: set_oem(0); return 0;
        case ID_INFO:
            GuiMessageBox(h, "Notizen - Texteditor der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Zeichensatz DOS (Codepage) oder Windows (ANSI)\n"
                          "unter Optionen, F3 sucht weiter.", "Info",
                          MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (ask_save())
            GuiDestroyWindow(h);
        return 0;
    case WM_QUERYENDSESSION:
        return ask_save();
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HMENU mb, m1, m2, m4;
    MSG msg;
    static char args[FAPI_ARGLEN];
    char *a;
    if (!GuiInit("NOTIZEN")) {
        puts("NOTIZEN l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    GuiRegisterClass("Notizen", mainproc, 0, 0, 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_NEU, "&Neu");
    GuiAppendMenu(m1, MF_STRING, ID_OEFFNEN, "\xD6&" "ffnen...");
    GuiAppendMenu(m1, MF_STRING, ID_SPEICH, "&Speichern");
    GuiAppendMenu(m1, MF_STRING, ID_SPUNTER, "Speichern &unter...");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "&Beenden");
    m2 = GuiCreatePopupMenu();
    GuiAppendMenu(m2, MF_STRING, ID_UNDO, "&R\xFC" "ckg\xE4ngig\tStrg+Z");
    GuiAppendMenu(m2, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m2, MF_STRING, ID_CUT, "&Ausschneiden\tStrg+X");
    GuiAppendMenu(m2, MF_STRING, ID_COPY, "&Kopieren\tStrg+C");
    GuiAppendMenu(m2, MF_STRING, ID_PASTE, "&Einf\xFCgen\tStrg+V");
    GuiAppendMenu(m2, MF_STRING, ID_DEL, "&L\xF6schen\tEntf");
    GuiAppendMenu(m2, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m2, MF_STRING, ID_ALL, "Alles &markieren");
    GuiAppendMenu(m2, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m2, MF_STRING, ID_SUCHEN, "&Suchen...");
    GuiAppendMenu(m2, MF_STRING, ID_WEITER, "&Weitersuchen\tF3");
    hopt = GuiCreatePopupMenu();
    GuiAppendMenu(hopt, MF_STRING, ID_OEM, "Zeichensatz &DOS (Codepage)");
    GuiAppendMenu(hopt, MF_STRING, ID_ANSI, "Zeichensatz &Windows (ANSI)");
    m4 = GuiCreatePopupMenu();
    GuiAppendMenu(m4, MF_STRING, ID_INFO, "&Info...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Datei");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Bearbeiten");
    GuiAppendMenu(mb, MF_POPUP, hopt, "&Optionen");
    GuiAppendMenu(mb, MF_POPUP, m4, "&Hilfe");
    hmain = GuiCreateWindow(0, "Notizen", "Notizen", WS_OVERLAPPEDWINDOW, 40, 30, 560, 380,
                            0, mb, 0);
    set_oem(1);
    DosGetArgs(args);
    a = skip(args);
    if (*a) {
        GuiOemToAnsi(a, line);                  /* Befehlszeile ist OEM  */
        load(line);
    } else
        title();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hed);
    while (GuiGetMessage(&msg, 0, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F3) {
            GuiPostMessage(hmain, WM_COMMAND, ID_WEITER, 0);
            continue;
        }
        GuiTranslateMessage(&msg);
        GuiDispatchMessage(&msg);
    }
    GuiTerm();
    DosExit(0);
}
