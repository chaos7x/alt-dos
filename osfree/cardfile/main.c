/*!

   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: BSD-3-Clause

   Geaendert fuer AT-DOS (21.12.2026, osfree/README.md): Zeiger in
   LPARAM/wsprintf fern (kleines Modell), Dateidialog unterscheidet
   Oeffnen, Speichern und Zusammenfuehren (dlg_mode); 25.12.2026 eigenes Symbol;
   26.12.2026 deutsch, Dateidialog aus COMMDLG, Klick in die Liste (LBN_* steht
   bei Win16 in lParam), Frage nach getipptem Text, Zusammenfuehren.
*/

/* main.c */
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <commdlg.h>
#include "cardfile.h"

#define APPNAME "Kartei"

#define JUMP 8   /* шаг для кнопок << и >> */

/* Глобальные переменные */
HINSTANCE hInst;
HWND      hMainWnd;
HWND      hListBox, hEdit;
HWND      hFindDlg = NULL;
BOOL      isModified = FALSE;
char      szFileName[128] = "";
char      szFileTitle[64] = "(unbenannt)";
char      szFindStr[128] = "";

/* Прототипы */
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
BOOL CALLBACK    SearchDlgProc(HWND, UINT, WPARAM, LPARAM);
BOOL CALLBACK    AddDlgProc(HWND, UINT, WPARAM, LPARAM);
BOOL CALLBACK    IndexDlgProc(HWND, UINT, WPARAM, LPARAM);
BOOL CALLBACK    AboutDlgProc(HWND, UINT, WPARAM, LPARAM);
void             RefreshListBox(void);
BOOL             SaveCurrentCard(void);
void             LoadCardToEdit(CardNode *node);
void             UpdateTitle(void);
BOOL             AskSave(void);
BOOL             PerformSave(void);
BOOL             PerformSaveAs(void);
void             GotoCard(int offset);
void             GotoCardByLetter(char c);    /* <-- добавлен прототип */
void             MergeCards(const char *filename);
static void      NewCards(void);
static void      OpenCards(void);
static void      OpenName(const char *name);
static BOOL      AskFile(char *name, int save);
static void      NoMem(void);

/*--------------------------------------------------------------------*/
int PASCAL WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPSTR lpCmdLine, int nCmdShow)
{
    WNDCLASS wc;
    HWND     hwnd;
    MSG      msg;
    HACCEL   hAccel;
    hInst = hInstance;

    if (!hPrevInstance) {
        wc.style         = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc   = WndProc;
        wc.cbClsExtra    = 0;
        wc.cbWndExtra    = 0;
        wc.hInstance     = hInstance;
        wc.hIcon         = LoadIcon(hInstance, "CARDFILE");
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszMenuName  = "MAINMENU";
        wc.lpszClassName = "WincardsClass";
        if (!RegisterClass(&wc)) return 0;
    }

    hwnd = CreateWindow("WincardsClass", APPNAME " - (unbenannt)",
                        WS_OVERLAPPEDWINDOW,
                        CW_USEDEFAULT, CW_USEDEFAULT,
                        560, 380,      /* passt auch als zweites Fenster */
                        NULL, NULL, hInstance, NULL);
    if (!hwnd) return 0;

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);
    if (lpCmdLine[0]) {                 /* Doppelklick im Dateimanager   */
        static char name[128];
        int n;
        lstrcpyn(name, lpCmdLine, sizeof(name));
        if (name[0] == '"') {           /* "C:\Lange Datei.CRD"          */
            for (n = 0; name[n + 1] && name[n + 1] != '"'; n++)
                name[n] = name[n + 1];
            name[n] = 0;
        }
        for (n = lstrlen(name); n && name[n - 1] == ' '; )
            name[--n] = 0;
        if (n) OpenName(name);
    }

    hAccel = LoadAccelerators(hInst, "ACCELTABLE");

    while (GetMessage(&msg, NULL, 0, 0)) {
        if (hFindDlg && IsDialogMessage(hFindDlg, &msg))
            continue;
        if (!TranslateAccelerator(hwnd, hAccel, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }
    return msg.wParam;
}

/*--------------------------------------------------------------------*/
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_CREATE: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        /* кнопки навигации */
        CreateWindow("BUTTON", "<<", WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,
                     0,0,40,20, hwnd, (HMENU)BTN_FIRST, hInst, NULL);
        CreateWindow("BUTTON", "<", WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,
                     40,0,40,20, hwnd, (HMENU)BTN_PREV, hInst, NULL);
        CreateWindow("BUTTON", ">", WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,
                     80,0,40,20, hwnd, (HMENU)BTN_NEXT, hInst, NULL);
        CreateWindow("BUTTON", ">>", WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,
                     120,0,40,20, hwnd, (HMENU)BTN_LAST, hInst, NULL);
        /* список индексов */
        hListBox = CreateWindow("LISTBOX", NULL,
                                WS_CHILD|WS_VISIBLE|WS_VSCROLL|LBS_NOTIFY,
                                0,20, rc.right, (rc.bottom-20)/2,
                                hwnd, (HMENU)IDC_LISTBOX, hInst, NULL);
        /* редактор текста */
        hEdit = CreateWindow("EDIT", NULL,
                             WS_CHILD|WS_VISIBLE|WS_VSCROLL|
                             ES_MULTILINE|ES_AUTOVSCROLL,
                             0,20+(rc.bottom-20)/2, rc.right, (rc.bottom-20)/2,
                             hwnd, (HMENU)IDC_EDIT, hInst, NULL);
        SendMessage(hEdit, EM_LIMITTEXT, MAX_CARD_TEXT, 0L);    /* wie LoadCards */
        hMainWnd = hwnd;
        /* начальная пустая карточка */
        {
            CardNode *node;
            CardNode *p;
            node = CreateCardNode("", "");
            if (node) {
                p = node;
                InsertCardSorted(&p);
                topcard = firstcard;
            }
        }
        RefreshListBox();
        return 0;
    }

    case WM_SIZE: {
        int w = LOWORD(lParam), h = HIWORD(lParam);
        MoveWindow(GetDlgItem(hwnd, BTN_FIRST), 0,0,40,20, TRUE);
        MoveWindow(GetDlgItem(hwnd, BTN_PREV), 40,0,40,20, TRUE);
        MoveWindow(GetDlgItem(hwnd, BTN_NEXT), 80,0,40,20, TRUE);
        MoveWindow(GetDlgItem(hwnd, BTN_LAST), 120,0,40,20, TRUE);
        MoveWindow(hListBox, 0,20, w, (h-20)/2, TRUE);
        MoveWindow(hEdit, 0,20+(h-20)/2, w, (h-20)/2, TRUE);
        return 0;
    }

    /* wie Windows 3.1: Getipptes landet auf der Karte, auch gleich nach
       'Karte hinzufuegen' */
    case WM_SETFOCUS:
        SetFocus(topcard ? hEdit : hListBox);
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDM_NEW:
            if (AskSave()) NewCards();
            break;

        case IDM_OPEN:
            if (AskSave()) OpenCards();
            break;

        case IDM_SAVE:
            if (szFileName[0]) PerformSave(); else PerformSaveAs();
            break;
        case IDM_SAVEAS:
            PerformSaveAs();
            break;
        case IDM_MERGE:
            {
                static char name[128];
                name[0] = 0;
                if (!SaveCurrentCard()) break;
                if (AskFile(name, 0)) MergeCards(name);
            }
            break;
        case IDM_EXIT:
            SendMessage(hwnd, WM_CLOSE, 0, 0);
            break;

        case IDM_COPY:
            SendMessage(hEdit, WM_COPY, 0, 0); break;
        case IDM_CUT:
            SendMessage(hEdit, WM_CUT, 0, 0); isModified = TRUE; break;
        case IDM_PASTE:
            SendMessage(hEdit, WM_PASTE, 0, 0); isModified = TRUE; break;
        case IDM_INDEX:
            if (topcard) DialogBox(hInst, "INDEXDLG", hwnd, IndexDlgProc);
            break;

        case IDM_ADD:
            if (!SaveCurrentCard()) break;
            if (DialogBox(hInst, "ADDDLG", hwnd, AddDlgProc))
                isModified = TRUE;
            break;
        case IDM_DELETE:
            if (topcard && MessageBox(hwnd, topcard->data.index[0] ? topcard->data.index : "(ohne Stichwort)",
                    "Karte l\xF6schen?", MB_OKCANCEL | MB_ICONQUESTION) == IDOK) {
                CardNode *nextcard = topcard->next;
                if (nextcard == topcard) nextcard = NULL;
                RemoveCardNode(topcard);
                FreeCardNode(topcard);
                topcard = nextcard;
                if (!firstcard) {
                    CardNode *node;
                    CardNode *p;
                    node = CreateCardNode("", "");
                    if (node) {
                        p = node;
                        InsertCardSorted(&p);
                        topcard = firstcard;
                    }
                }
                isModified = TRUE;
                RefreshListBox();
                LoadCardToEdit(topcard);
            }
            break;
        case IDM_DUP:
            if (topcard) {
                if (!SaveCurrentCard()) break;
                {
                    CardNode *node;
                    CardNode *p;
                    node = CreateCardNode(topcard->data.index, topcard->data.text);
                    if (!node) NoMem();
                    else {
                        p = node;
                        InsertCardSorted(&p);
                        topcard = node;
                        isModified = TRUE;
                        RefreshListBox();
                        LoadCardToEdit(topcard);
                    }
                }
            }
            break;

        case IDM_FIND:
            if (!hFindDlg)
                hFindDlg = CreateDialog(hInst, "FINDDLG", hwnd, SearchDlgProc);
            ShowWindow(hFindDlg, SW_SHOW);
            break;

        case AT_IDHELP:
            AtHelp(hwnd, HLP_CARDFILE);
            break;

        case IDM_ABOUT:
            DialogBox(hInst, "ABOUTDLG", hwnd, AboutDlgProc);
            break;

        case BTN_FIRST: GotoCard(-10000); break;
        case BTN_PREV:  GotoCard(-1); break;
        case BTN_NEXT:  GotoCard(1); break;
        case BTN_LAST:  GotoCard(10000); break;

        case SRCH_C: GotoCardByLetter('c'); break;
        case SRCH_V: GotoCardByLetter('v'); break;
        case SRCH_X: GotoCardByLetter('x'); break;

        case IDC_LISTBOX:
            if (HIWORD(lParam) == LBN_SELCHANGE) {
                CardNode *n = CardAt((int)SendMessage(hListBox, LB_GETCURSEL, 0, 0L));
                if (n && SaveCurrentCard()) {
                    topcard = n;
                    LoadCardToEdit(topcard);
                } else if (n)           /* Auswahl bleibt bei der Karte */
                    SendMessage(hListBox, LB_SETCURSEL, CardPos(topcard), 0L);
            }
            break;
        }
        break;

    case WM_CLOSE:
        if (AskSave()) {
            if (hFindDlg) DestroyWindow(hFindDlg);
            DeleteAllCards();
            DestroyWindow(hwnd);
        }
        return 0;

    case WM_QUERYENDSESSION:            /* System herunterfahren         */
        return AskSave();

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

/* ========== Вспомогательные функции ========== */
void GotoCard(int offset)
{
    if (!topcard || !SaveCurrentCard()) return;
    if (offset == -10000) {
        topcard = firstcard;
    } else if (offset == 10000) {
        topcard = firstcard->prev;
    } else {
        MoveTopCard(offset);
    }
    LoadCardToEdit(topcard);
    SetFocus(hEdit);            /* nach Klick auf die Pfeile weitertippen */
}

void GotoCardByLetter(char c)
{
    if (!firstcard) return;
    {
        char upper[2];
        CardNode *cur;
        upper[0] = (char)toupper((unsigned char)c);
        upper[1] = '\0';
        cur = topcard;
        do {
            if (cur->data.index[0] && toupper((unsigned char)cur->data.index[0]) == upper[0]) {
                if (!SaveCurrentCard()) return;
                topcard = cur;
                LoadCardToEdit(topcard);
                return;
            }
            cur = cur->next;
        } while (cur != topcard);
    }
}

static void NoMem(void)
{
    MessageBox(hMainWnd, "Nicht genug Speicher.", APPNAME, MB_ICONERROR);
}

/* Text aus dem Feld in die Karte -> FALSE = kein Speicher, dann bleibt die
   Karte stehen (der Text steht nur noch im Feld) */
BOOL SaveCurrentCard(void)
{
    char *neu = NULL;
    int len;
    if (!topcard) return TRUE;
    if (SendMessage(hEdit, EM_GETMODIFY, 0, 0L)) isModified = TRUE;
    len = GetWindowTextLength(hEdit);
    if (len > 0) neu = (char*) malloc(len + 1);
    if (topcard->data.text) free(topcard->data.text);
    topcard->data.text = NULL;
    topcard->data.textlen = 0;
    if (len <= 0) return TRUE;
    if (!neu) neu = (char*) malloc(len + 1);        /* an die alte Stelle */
    if (!neu) {
        isModified = TRUE;
        NoMem();
        return FALSE;
    }
    GetWindowText(hEdit, neu, len + 1);
    topcard->data.text = neu;
    topcard->data.textlen = len;
    return TRUE;
}

void LoadCardToEdit(CardNode *node)
{
    if (!node) return;
    SetWindowText(hEdit, node->data.text ? node->data.text : "");
    {
        int idx = CardPos(node);
        if (idx >= 0) SendMessage(hListBox, LB_SETCURSEL, idx, 0);
    }
}

void RefreshListBox(void)
{
    CardNode *cur;
    SendMessage(hListBox, LB_RESETCONTENT, 0, 0);
    if (!firstcard) return;
    cur = firstcard;
    do {
        SendMessage(hListBox, LB_ADDSTRING, 0, (LPARAM)(LPSTR)cur->data.index);
        cur = cur->next;
    } while (cur != firstcard);
    if (topcard) {
        int idx = CardPos(topcard);
        if (idx >= 0) SendMessage(hListBox, LB_SETCURSEL, idx, 0);
    }
}

void UpdateTitle(void)
{
    char title[256];
    wsprintf(title, APPNAME " - %s", (LPSTR)szFileTitle);
    SetWindowText(hMainWnd, title);
}

BOOL AskSave(void)
{
    if (!SaveCurrentCard()) return FALSE;
    if (isModified) {
        int res = MessageBox(hMainWnd, "Die Karten wurden ge\xE4ndert. Speichern?", APPNAME, MB_YESNOCANCEL|MB_ICONQUESTION);
        if (res == IDYES) {
            if (szFileName[0]) return PerformSave();
            else return PerformSaveAs();
        } else if (res == IDCANCEL) return FALSE;
    }
    return TRUE;
}

BOOL PerformSave(void)
{
    if (!SaveCurrentCard()) return FALSE;
    if (SaveCards(szFileName)) {
        isModified = FALSE;
        SendMessage(hEdit, EM_SETMODIFY, 0, 0L);
        UpdateTitle();
        return TRUE;
    }
    MessageBox(hMainWnd, "Die Datei l\xE4sst sich nicht speichern.", APPNAME, MB_ICONERROR);
    return FALSE;
}

static void SetName(const char *name)
{
    char *p;
    lstrcpy(szFileName, name);
    p = strrchr(szFileName, '\\');
    lstrcpy(szFileTitle, p ? p + 1 : szFileName);
}

/* Standarddialog; name: Vorgabe und Ergebnis (128 Byte) */
static BOOL AskFile(char *name, int save)
{
    static OPENFILENAME of;
    memset(&of, 0, sizeof(of));
    of.lStructSize = sizeof(of);
    of.hwndOwner = hMainWnd;
    of.lpstrFilter = "Karteien (*.CRD)\0*.CRD\0Alle Dateien (*.*)\0*.*\0";
    of.nFilterIndex = 1;
    of.lpstrFile = name;
    of.nMaxFile = 128;
    of.lpstrDefExt = "CRD";
    of.Flags = OFN_HIDEREADONLY | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return save ? GetSaveFileName(&of) : GetOpenFileName(&of);
}

BOOL PerformSaveAs(void)
{
    static char name[128], old[128], oldt[64];
    lstrcpy(name, szFileName);
    if (!AskFile(name, 1)) return FALSE;
    lstrcpy(old, szFileName);
    lstrcpy(oldt, szFileTitle);
    SetName(name);
    if (PerformSave()) return TRUE;
    lstrcpy(szFileName, old);           /* nicht gespeichert: alter Name */
    lstrcpy(szFileTitle, oldt);
    return FALSE;
}

static void EmptyCard(void)
{
    CardNode *p = CreateCardNode("", "");
    if (p) InsertCardSorted(&p);
}

static void NewCards(void)
{
    DeleteAllCards();
    EmptyCard();
    szFileName[0] = 0;
    lstrcpy(szFileTitle, "(unbenannt)");
    isModified = FALSE;
    UpdateTitle();
    RefreshListBox();
    LoadCardToEdit(topcard);
}

static BOOL LoadMsg(const char *name)
{
    int r = LoadCards(name);
    if (r != 1)
        MessageBox(hMainWnd, r < 0
            ? "Karten mit Bildern oder Objekten kann diese Kartei nicht lesen."
            : "Die Datei l\xE4sst sich nicht lesen oder ist keine Kartei.", APPNAME, MB_ICONERROR);
    return r == 1;
}

static void OpenCards(void)
{
    static char name[128];
    name[0] = 0;
    if (AskFile(name, 0)) OpenName(name);
}

static void OpenName(const char *name)
{
    DeleteAllCards();
    if (LoadMsg(name)) {
        static char full[128];
        OFSTRUCT of;
        if (!firstcard) EmptyCard();
        /* ganzer Pfad: der Dateidialog wechselt das Verzeichnis */
        if (OpenFile(name, &of, OF_EXIST) != HFILE_ERROR) {
            OemToAnsi(of.szPathName, full);
            name = full;
        }
        SetName(name);
        isModified = FALSE;
        UpdateTitle();
        RefreshListBox();
        LoadCardToEdit(topcard);
    } else
        NewCards();
}

/* LoadCards fuegt die Karten zu den vorhandenen */
void MergeCards(const char *filename)
{
    if (!LoadMsg(filename)) return;
    isModified = TRUE;
    RefreshListBox();
    LoadCardToEdit(topcard);
}

BOOL CALLBACK SearchDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    static char buf[128];
    switch (msg) {
    case WM_INITDIALOG:
        SetDlgItemText(hDlg, IDD_SEARCH, szFindStr);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK) {
            GetDlgItemText(hDlg, IDD_SEARCH, buf, sizeof(buf));
            if (buf[0]) {
                CardNode *found;
                lstrcpy(szFindStr, buf);
                if (!SaveCurrentCard()) return TRUE;    /* auch frisch Getipptes */
                found = FindCardByText(topcard ? topcard->next : firstcard, szFindStr);
                if (!found) found = FindCardByText(firstcard, szFindStr);
                if (found) {
                    topcard = found;
                    LoadCardToEdit(topcard);
                    if (topcard->data.text) {
                        char *p = strstr(topcard->data.text, szFindStr);
                        if (p) {
                            int start = (int)(p - topcard->data.text);
                            SendMessage(hEdit, EM_SETSEL, 0, MAKELONG(start, start + lstrlen(szFindStr)));
                        }
                    }
                } else
                    MessageBox(hDlg, "Der Text wurde nicht gefunden.", APPNAME, MB_ICONINFORMATION);
            }
            EndDialog(hDlg, TRUE);
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL) { EndDialog(hDlg, FALSE); return TRUE; }
        break;
    }
    return FALSE;
}

BOOL CALLBACK AddDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    static char buf[MAX_INDEX_LEN+1];
    switch (msg) {
    case WM_INITDIALOG:
        SendDlgItemMessage(hDlg, IDD_ADD, EM_LIMITTEXT, MAX_INDEX_LEN, 0);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK) {
            CardNode *node;
            CardNode *p;
            GetDlgItemText(hDlg, IDD_ADD, buf, sizeof(buf));
            if (buf[0]) {
                node = CreateCardNode(buf, "");
                if (!node) NoMem();
                else {
                    p = node;
                    InsertCardSorted(&p);
                    topcard = node;
                }
                RefreshListBox();
                LoadCardToEdit(topcard);
                EndDialog(hDlg, TRUE);
            }
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL) { EndDialog(hDlg, FALSE); return TRUE; }
        break;
    }
    return FALSE;
}

BOOL CALLBACK IndexDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    static char buf[MAX_INDEX_LEN+1];
    switch (msg) {
    case WM_INITDIALOG:
        SendDlgItemMessage(hDlg, IDD_INDEX, EM_LIMITTEXT, MAX_INDEX_LEN, 0);
        if (topcard) SetDlgItemText(hDlg, IDD_INDEX, topcard->data.index);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK) {
            GetDlgItemText(hDlg, IDD_INDEX, buf, sizeof(buf));
            if (buf[0]) {
                if (FindCardByIndex(buf) && FindCardByIndex(buf) != topcard) {
                    MessageBox(hDlg, "Eine Karte mit diesem Stichwort gibt es schon.", APPNAME, MB_ICONEXCLAMATION);
                    return TRUE;
                }
                SaveCurrentCard();
                {
                    int len = lstrlen(buf);
                    if (len > MAX_INDEX_LEN) len = MAX_INDEX_LEN;
                    memcpy(topcard->data.index, buf, len);
                    topcard->data.index[len] = '\0';
                    {                       /* neu einsortieren */
                        CardNode *p = topcard;
                        RemoveCardNode(p);
                        InsertCardSorted(&p);
                    }
                }
                isModified = TRUE;
                RefreshListBox();
                LoadCardToEdit(topcard);
                EndDialog(hDlg, TRUE);
            }
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL) { EndDialog(hDlg, FALSE); return TRUE; }
        break;
    }
    return FALSE;
}

BOOL CALLBACK AboutDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_COMMAND && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)) {
        EndDialog(hDlg, TRUE);
        return TRUE;
    }
    return FALSE;
}
