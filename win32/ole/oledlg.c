/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OLEDLG.DLL fuer Win32s auf AT-DOS 6.8 (docs/WIN32S.md "Stand W4"): die
 * Dialoge zu OLE (Objekt einfuegen, Inhalte einfuegen, Verknuepfungen,
 * Umwandeln, Server ausgelastet) und das Verbmenue. Eigener Code nach der
 * veroeffentlichten Schnittstelle (oledlg.h); feste Ordinalzahlen, weil
 * Programme darueber binden. "Als Symbol" fehlt (braucht OleGetIconOfClass).
 */
#define STRICT 1
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <commdlg.h>
#include <ole2.h>
#include <oledlg.h>
#define OL
#define OL_(n)

static BOOL eng;
static const char *t(const char *de, const char *en) { return eng ? en : de; }
static BOOL same(const GUID *a, const GUID *b)
{
    const DWORD *x = (const DWORD *)a, *y = (const DWORD *)b;
    return x[0] == y[0] && x[1] == y[1] && x[2] == y[2] && x[3] == y[3];
}
static void clr(void *p, UINT n)
{
    while (n--)
        ((char *)p)[n] = 0;
}
static void ansi(const WCHAR *w, char *s, int n)
{
    if (!w || !WideCharToMultiByte(CP_ACP, 0, w, -1, s, n, 0, 0))
        s[w ? n - 1 : 0] = 0;
}

/* ---- Vorlagen ----------------------------------------------------------------- */
#define BT 0x80
#define ED 0x81
#define ST 0x82
#define LB 0x83
struct item { BYTE cls; WORD id; short x, y, w, h; DWORD style; const char *de, *en; };
#define TAB  WS_TABSTOP
#define GRP  (WS_TABSTOP | WS_GROUP)
#define LIST (LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_BORDER | WS_TABSTOP)

static const struct item d_io[] = {
    { BT, IDC_IO_CREATENEW, 6, 8, 80, 10, BS_AUTORADIOBUTTON | GRP, "&Neu erstellen", "Create &New" },
    { BT, IDC_IO_CREATEFROMFILE, 6, 22, 80, 10, BS_AUTORADIOBUTTON, "&Aus Datei", "Create from &File" },
    { ST, IDC_IO_OBJECTTYPETEXT, 92, 6, 110, 8, SS_LEFT, "&Objekttyp:", "Object &Type:" },
    { LB, IDC_IO_OBJECTTYPELIST, 92, 16, 130, 74, LIST | LBS_SORT, "", "" },
    { ST, IDC_IO_FILETEXT, 92, 16, 110, 8, SS_LEFT, "&Datei:", "Fil&e:" },
    { ED, IDC_IO_FILEDISPLAY, 92, 26, 130, 12, ES_AUTOHSCROLL | WS_BORDER | TAB, "", "" },
    { BT, IDC_IO_FILE, 92, 42, 56, 14, BS_PUSHBUTTON | TAB, "D&urchsuchen...", "&Browse..." },
    { BT, IDC_IO_LINKFILE, 156, 44, 66, 10, BS_AUTOCHECKBOX | TAB, "&Verkn\xFCpfen", "&Link" },
    { BT, IDOK, 230, 6, 56, 14, BS_DEFPUSHBUTTON | GRP, "OK", "OK" },
    { BT, IDCANCEL, 230, 23, 56, 14, BS_PUSHBUTTON | TAB, "Abbrechen", "Cancel" },
    { BT, IDC_OLEUIHELP, 230, 42, 56, 14, BS_PUSHBUTTON | TAB, "&Hilfe", "&Help" },
    { ST, IDC_IO_RESULTTEXT, 6, 98, 280, 26, SS_LEFT | SS_NOPREFIX, "", "" },
    { 0 } };
static const struct item d_ps[] = {
    { ST, 0, 6, 6, 24, 8, SS_LEFT, "Quelle:", "Source:" },
    { ST, IDC_PS_SOURCETEXT, 32, 6, 190, 8, SS_LEFT | SS_NOPREFIX, "", "" },
    { BT, IDC_PS_PASTE, 6, 28, 80, 10, BS_AUTORADIOBUTTON | GRP, "&Einf\xFCgen", "&Paste" },
    { BT, IDC_PS_PASTELINK, 6, 42, 80, 10, BS_AUTORADIOBUTTON, "&Verkn\xFCpfen", "Paste &Link" },
    { ST, 0, 92, 18, 60, 8, SS_LEFT, "&Als:", "&As:" },
    { LB, IDC_PS_DISPLAYLIST, 92, 28, 130, 62, LIST, "", "" },
    { BT, IDOK, 230, 6, 56, 14, BS_DEFPUSHBUTTON | GRP, "OK", "OK" },
    { BT, IDCANCEL, 230, 23, 56, 14, BS_PUSHBUTTON | TAB, "Abbrechen", "Cancel" },
    { BT, IDC_OLEUIHELP, 230, 42, 56, 14, BS_PUSHBUTTON | TAB, "&Hilfe", "&Help" },
    { ST, IDC_PS_RESULTTEXT, 6, 98, 280, 26, SS_LEFT | SS_NOPREFIX, "", "" },
    { 0 } };
static const struct item d_el[] = {
    { ST, 0, 6, 6, 120, 8, SS_LEFT, "&Verkn\xFCpfungen:", "&Links:" },
    { LB, IDC_EL_LINKSLISTBOX, 6, 16, 216, 74, LIST | LBS_USETABSTOPS, "", "" },
    { ST, 0, 6, 96, 28, 8, SS_LEFT, "Quelle:", "Source:" },
    { ST, IDC_EL_LINKSOURCE, 36, 96, 186, 8, SS_LEFT | SS_NOPREFIX, "", "" },
    { ST, 0, 6, 107, 28, 8, SS_LEFT, "Typ:", "Type:" },
    { ST, IDC_EL_LINKTYPE, 36, 107, 186, 8, SS_LEFT | SS_NOPREFIX, "", "" },
    { BT, IDC_EL_AUTOMATIC, 36, 119, 66, 10, BS_AUTORADIOBUTTON | GRP, "&Automatisch", "&Automatic" },
    { BT, IDC_EL_MANUAL, 106, 119, 60, 10, BS_AUTORADIOBUTTON, "&Manuell", "&Manual" },
    { BT, IDCANCEL, 230, 6, 70, 14, BS_DEFPUSHBUTTON | GRP, "Schlie\xDF" "en", "Close" },
    { BT, IDC_EL_UPDATENOW, 230, 26, 70, 14, BS_PUSHBUTTON | TAB, "A&ktualisieren", "&Update Now" },
    { BT, IDC_EL_OPENSOURCE, 230, 43, 70, 14, BS_PUSHBUTTON | TAB, "&Quelle \xF6" "ffnen", "&Open Source" },
    { BT, IDC_EL_CHANGESOURCE, 230, 60, 70, 14, BS_PUSHBUTTON | TAB, "Quelle \xE4&ndern...", "Cha&nge Source..." },
    { BT, IDC_EL_CANCELLINK, 230, 77, 70, 14, BS_PUSHBUTTON | TAB, "Verkn. &l\xF6sen", "&Break Link" },
    { BT, IDC_OLEUIHELP, 230, 97, 70, 14, BS_PUSHBUTTON | TAB, "&Hilfe", "&Help" },
    { 0 } };
static const struct item d_cv[] = {
    { ST, 0, 6, 6, 60, 8, SS_LEFT, "Derzeitiger Typ:", "Current Type:" },
    { ST, IDC_CV_OBJECTTYPE, 68, 6, 150, 8, SS_LEFT | SS_NOPREFIX, "", "" },
    { BT, IDC_CV_CONVERTTO, 6, 28, 80, 10, BS_AUTORADIOBUTTON | GRP, "&Umwandeln in:", "&Convert to:" },
    { BT, IDC_CV_ACTIVATEAS, 6, 42, 80, 10, BS_AUTORADIOBUTTON, "A&ktivieren als:", "&Activate as:" },
    { ST, 0, 92, 18, 60, 8, SS_LEFT, "&Objekttyp:", "Object T&ype:" },
    { LB, IDC_CV_CONVERTLIST, 92, 28, 130, 62, LIST | LBS_SORT, "", "" },
    { BT, IDOK, 230, 6, 56, 14, BS_DEFPUSHBUTTON | GRP, "OK", "OK" },
    { BT, IDCANCEL, 230, 23, 56, 14, BS_PUSHBUTTON | TAB, "Abbrechen", "Cancel" },
    { BT, IDC_OLEUIHELP, 230, 42, 56, 14, BS_PUSHBUTTON | TAB, "&Hilfe", "&Help" },
    { ST, IDC_CV_RESULTTEXT, 6, 98, 280, 26, SS_LEFT | SS_NOPREFIX, "", "" },
    { 0 } };
static const struct item d_bz[] = {
    { ST, IDC_BZ_MESSAGE1, 8, 8, 214, 40, SS_LEFT | SS_NOPREFIX, "", "" },
    { BT, IDC_BZ_SWITCHTO, 8, 54, 66, 14, BS_DEFPUSHBUTTON | GRP, "&Wechseln zu...", "&Switch To..." },
    { BT, IDC_BZ_RETRY, 82, 54, 66, 14, BS_PUSHBUTTON | TAB, "Wieder&holen", "&Retry" },
    { BT, IDCANCEL, 156, 54, 66, 14, BS_PUSHBUTTON | TAB, "Abbrechen", "Cancel" },
    { 0 } };

static WORD *wstr(WORD *p, const char *s)
{
    int n = MultiByteToWideChar(CP_ACP, 0, s, -1, (WCHAR *)p, 100);
    return p + (n > 0 ? n : 1);
}
static WORD *build(const struct item *i, short w, short h, const char *cap)
{
    WORD *b = (WORD *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 3000), *p = b, *n;
    if (!b)
        return 0;
    *(DWORD *)p = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT;
    n = p + 4;
    p += 7;
    p[0] = w;
    p[1] = h;
    p = wstr(p + 4, cap);
    *p++ = 8;
    p = wstr(p, "MS Sans Serif");
    for (; i->cls; i++) {
        if ((p - b) & 1)
            p++;
        *(DWORD *)p = WS_CHILD | WS_VISIBLE | i->style;
        p += 4;
        *p++ = i->x; *p++ = i->y; *p++ = i->w; *p++ = i->h; *p++ = i->id;
        *p++ = 0xFFFF;
        *p++ = i->cls;
        p = wstr(p, t(i->de, i->en));
        p++;                            /* keine Zusatzdaten              */
        ++*n;
    }
    return b;
}
/* der gemeinsame Anfang aller OLEUI...-Strukturen */
struct ui { DWORD cb, flags; HWND own; LPCSTR cap; LPFNOLEUIHOOK hook; LPARAM cust; HINSTANCE inst; LPCSTR tpl; HRSRC res; };
static UINT m_help, m_end;
static UINT check(struct ui *u, DWORD cb)
{
    if (!u)
        return OLEUI_ERR_STRUCTURENULL;
    if (u->cb != cb)
        return OLEUI_ERR_CBSTRUCTINCORRECT;
    if (u->own && !IsWindow(u->own))
        return OLEUI_ERR_HWNDOWNERINVALID;
    if (u->inst && !u->tpl && !u->res)
        return OLEUI_ERR_LPSZTEMPLATEINVALID;
    return OLEUI_OK;
}
static UINT run(struct ui *u, const struct item *i, short w, short h, const char *cap, DLGPROC f)
{
    int r;
    if (u->cap)
        cap = u->cap;
    if (u->res) {
        HGLOBAL g = LoadResource(u->inst, u->res);
        if (!g)
            return OLEUI_ERR_LOADTEMPLATEFAILURE;
        r = DialogBoxIndirectParamA(u->inst, (LPCDLGTEMPLATEA)LockResource(g), u->own, f, (LPARAM)u);
    } else if (u->tpl && u->inst)
        r = DialogBoxParamA(u->inst, u->tpl, u->own, f, (LPARAM)u);
    else {
        WORD *b = build(i, w, h, cap);
        if (!b)
            return OLEUI_ERR_LOCALMEMALLOC;
        r = DialogBoxIndirectParamA(GetModuleHandleA(0), (LPCDLGTEMPLATEA)b, u->own, f, (LPARAM)u);
        HeapFree(GetProcessHeap(), 0, b);
    }
    return r == -1 || !r ? OLEUI_ERR_DIALOGFAILURE : r;
}
/* Nachricht zuerst dem Haken; WM_INITDIALOG bekommt er nach dem Aufbau */
static UINT hooked(HWND d, struct ui *u, UINT m, WPARAM w, LPARAM l)
{
    if (!u || !u->hook || m == WM_INITDIALOG)
        return 0;
    return u->hook(d, m, w, l);
}
static BOOL inited(HWND d, struct ui *u)
{
    if (u->cap)
        SetWindowTextA(d, u->cap);
    return u->hook ? u->hook(d, WM_INITDIALOG, 0, u->cust) : TRUE;
}
static void help(HWND d, struct ui *u, UINT id)
{
    if (u->own)
        SendMessageA(u->own, m_help, (WPARAM)d, MAKELPARAM(0, id));
}
static void show(HWND d, int id, BOOL on)
{
    HWND c = GetDlgItem(d, id);
    if (c) {
        ShowWindow(c, on ? SW_SHOWNA : SW_HIDE);
        EnableWindow(c, on);
    }
}

/* ---- Klassen aus der Registrierung ------------------------------------------- */
#define NCLS 200
static CLSID *cls;                      /* Feld zum Listenfeld (ITEMDATA)  */
static UINT ncls;
static BOOL key_val(const char *k, const char *sub, char *v, LONG n)
{
    char b[160];
    lstrcpyA(b, k);
    lstrcatA(b, sub);
    if (v)
        v[0] = 0;
    return RegQueryValueA(HKEY_CLASSES_ROOT, b, v, &n) == ERROR_SUCCESS;
}
static void cls_key(const CLSID *c, char *k)
{
    WCHAR w[40];
    StringFromGUID2(c, w, 40);
    lstrcpyA(k, "CLSID\\");
    ansi(w, k + 6, 40);
}
static void cls_name(const CLSID *c, char *s, int n)
{
    char k[60];
    cls_key(c, k);
    if (!key_val(k, "", s, n) || !s[0])
        lstrcpynA(s, t("Unbekannt", "Unknown"), n);
}
static UINT cls_add(HWND lb, const CLSID *c, const char *name)
{
    int i;
    UINT k;
    for (k = 0; k < ncls; k++)
        if (same(&cls[k], c))
            return k;
    if (ncls >= NCLS || (i = (int)SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)name)) < 0)
        return 0;
    cls[ncls] = *c;
    SendMessageA(lb, LB_SETITEMDATA, i, ncls);
    return ncls++;
}
/* Liste fuellen; want prueft "CLSID\{...}" */
static void cls_fill(HWND lb, BOOL (*want)(const char *, void *), void *x, UINT nex, const CLSID *ex)
{
    HKEY h;
    char k[60], n[128];
    WCHAR w[44];
    CLSID c;
    DWORD i;
    UINT j;
    if (!cls && (cls = (CLSID *)HeapAlloc(GetProcessHeap(), 0, NCLS * sizeof(CLSID))) == 0)
        return;
    if (RegOpenKeyA(HKEY_CLASSES_ROOT, "CLSID", &h))
        return;
    lstrcpyA(k, "CLSID\\");
    for (i = 0; RegEnumKeyA(h, i, k + 6, 50) == ERROR_SUCCESS; i++) {
        if (k[6] != '{' || !want(k, x) || !key_val(k, "", n, sizeof(n)) || !n[0])
            continue;
        MultiByteToWideChar(CP_ACP, 0, k + 6, -1, w, 44);
        if (CLSIDFromString(w, &c) < 0)
            continue;
        for (j = 0; j < nex && !same(&ex[j], &c); j++)
            ;
        if (j == nex)
            cls_add(lb, &c, n);
    }
    RegCloseKey(h);
}
static const CLSID *cls_sel(HWND lb, char *name)
{
    int i = (int)SendMessageA(lb, LB_GETCURSEL, 0, 0);
    UINT k;
    if (i < 0)
        return 0;
    if (name && SendMessageA(lb, LB_GETTEXTLEN, i, 0) < 128)
        SendMessageA(lb, LB_GETTEXT, i, (LPARAM)name);
    k = (UINT)SendMessageA(lb, LB_GETITEMDATA, i, 0);
    return k < ncls ? &cls[k] : 0;
}
static void result(HWND d, int id, const char *fmt, const char *arg)
{
    char b[400];
    wsprintfA(b, fmt, arg);
    SetDlgItemTextA(d, id, b);
}
static BOOL browse(HWND d, char *f, UINT n, const char *title)
{
    OPENFILENAMEA o;
    char flt[40];
    const char *p = t("Alle Dateien (*.*)", "All files (*.*)");
    clr(&o, sizeof(o));
    clr(flt, sizeof(flt));
    lstrcpyA(flt, p);
    lstrcpyA(flt + lstrlenA(p) + 1, "*.*");
    o.lStructSize = sizeof(o);
    o.hwndOwner = d;
    o.lpstrFilter = flt;
    o.nFilterIndex = 1;
    o.lpstrFile = f;
    o.nMaxFile = n;
    o.lpstrTitle = title;
    o.Flags = OFN_HIDEREADONLY | OFN_FILEMUSTEXIST;
    return GetOpenFileNameA(&o);
}

/* ---- Objekt einfuegen ----------------------------------------------------------- */
static BOOL w_insert(const char *k, void *x)
{
    (void)x;
    return key_val(k, "\\Insertable", 0, 0);
}
static void io_state(HWND d, OLEUIINSERTOBJECTA *u)
{
    BOOL f = IsDlgButtonChecked(d, IDC_IO_CREATEFROMFILE);
    char n[128];
    show(d, IDC_IO_OBJECTTYPETEXT, !f);
    show(d, IDC_IO_OBJECTTYPELIST, !f);
    show(d, IDC_IO_FILETEXT, f);
    show(d, IDC_IO_FILEDISPLAY, f);
    show(d, IDC_IO_FILE, f);
    show(d, IDC_IO_LINKFILE, f && !(u->dwFlags & IOF_DISABLELINK));
    n[0] = 0;
    if (f)
        SetDlgItemTextA(d, IDC_IO_RESULTTEXT, IsDlgButtonChecked(d, IDC_IO_LINKFILE)
            ? t("F\xFCgt ein Bild des Dateiinhalts ein. Es bleibt mit der Datei verkn\xFCpft und zeigt deren \xC4nderungen.",
                "Inserts a picture of the file contents. It stays linked to the file and shows its changes.")
            : t("F\xFCgt den Inhalt der Datei als Objekt ein. Bearbeitet wird es mit dem Programm, das die Datei erstellt hat.",
                "Inserts the contents of the file as an object. You edit it with the program that created the file."));
    else if (cls_sel(GetDlgItem(d, IDC_IO_OBJECTTYPELIST), n))
        result(d, IDC_IO_RESULTTEXT, t("F\xFCgt ein neues Objekt vom Typ \"%s\" ein.",
                                       "Inserts a new \"%s\" object."), n);
    EnableWindow(GetDlgItem(d, IDOK), f || n[0]);
}
static HRESULT io_create(OLEUIINSERTOBJECTA *u, const WCHAR *w)
{
    if (u->dwFlags & IOF_CREATENEWOBJECT && !w)
        return OleCreate(&u->clsid, &u->iid, u->oleRender, u->lpFormatEtc, u->lpIOleClientSite, u->lpIStorage, u->ppvObj);
    if (u->dwFlags & IOF_CREATEFILEOBJECT && w && !(u->dwFlags & IOF_CHECKLINK))
        return OleCreateFromFile(&u->clsid, w, &u->iid, u->oleRender, u->lpFormatEtc, u->lpIOleClientSite,
                                 u->lpIStorage, u->ppvObj);
    if (u->dwFlags & IOF_CREATELINKOBJECT && w && u->dwFlags & IOF_CHECKLINK)
        return OleCreateLinkToFile(w, &u->iid, u->oleRender, u->lpFormatEtc, u->lpIOleClientSite, u->lpIStorage,
                                   u->ppvObj);
    return S_OK;
}
static BOOL CALLBACK io_proc(HWND d, UINT m, WPARAM w, LPARAM l)
{
    static OLEUIINSERTOBJECTA *u;
    const CLSID *c;
    char f[MAX_PATH];
    WCHAR wf[MAX_PATH];
    UINT r;
    if (m == WM_INITDIALOG)
        u = (OLEUIINSERTOBJECTA *)l;
    if ((r = hooked(d, (struct ui *)u, m, w, l)) != 0)
        return r;
    if (m == WM_INITDIALOG) {
        HWND lb = GetDlgItem(d, IDC_IO_OBJECTTYPELIST);
        ncls = 0;
        cls_fill(lb, w_insert, 0, u->cClsidExclude, u->lpClsidExclude);
        SendMessageA(lb, LB_SETCURSEL, 0, 0);
        CheckRadioButton(d, IDC_IO_CREATENEW, IDC_IO_CREATEFROMFILE,
                         u->dwFlags & IOF_SELECTCREATEFROMFILE ? IDC_IO_CREATEFROMFILE : IDC_IO_CREATENEW);
        CheckDlgButton(d, IDC_IO_LINKFILE, (u->dwFlags & IOF_CHECKLINK) != 0);
        SendDlgItemMessageA(d, IDC_IO_FILEDISPLAY, EM_LIMITTEXT, u->cchFile ? min(u->cchFile, MAX_PATH) - 1 : 0, 0);
        if (u->lpszFile)
            SetDlgItemTextA(d, IDC_IO_FILEDISPLAY, u->lpszFile);
        show(d, IDC_OLEUIHELP, (u->dwFlags & IOF_SHOWHELP) != 0);
        io_state(d, u);
        r = inited(d, (struct ui *)u);
        if (r) {                        /* Pfeiltasten waehlen gleich die Art */
            SetFocus(IsDlgButtonChecked(d, IDC_IO_CREATEFROMFILE) ? GetDlgItem(d, IDC_IO_FILEDISPLAY) : lb);
            r = FALSE;
        }
        return r;
    }
    if (m == m_end) {
        EndDialog(d, w);
        return TRUE;
    }
    if (m != WM_COMMAND || !u)
        return FALSE;
    switch (LOWORD(w)) {
    case IDC_IO_CREATENEW:
    case IDC_IO_CREATEFROMFILE:
    case IDC_IO_LINKFILE:
        io_state(d, u);
        break;
    case IDC_IO_OBJECTTYPELIST:
        if (HIWORD(w) == LBN_SELCHANGE)
            io_state(d, u);
        if (HIWORD(w) == LBN_DBLCLK)
            PostMessageA(d, WM_COMMAND, IDOK, 0);
        break;
    case IDC_IO_FILE:
        GetDlgItemTextA(d, IDC_IO_FILEDISPLAY, f, sizeof(f));
        if (browse(d, f, sizeof(f), t("Durchsuchen", "Browse")))
            SetDlgItemTextA(d, IDC_IO_FILEDISPLAY, f);
        break;
    case IDC_OLEUIHELP:
        help(d, (struct ui *)u, IDD_INSERTOBJECT);
        break;
    case IDCANCEL:
        EndDialog(d, OLEUI_CANCEL);
        break;
    case IDOK:
        u->dwFlags &= ~(IOF_SELECTCREATENEW | IOF_SELECTCREATEFROMFILE | IOF_CHECKLINK | IOF_CHECKDISPLAYASICON);
        u->sc = S_OK;
        if (IsDlgButtonChecked(d, IDC_IO_CREATEFROMFILE)) {
            f[0] = 0;
            GetDlgItemTextA(d, IDC_IO_FILEDISPLAY, f, sizeof(f));
            if (!f[0] || GetFileAttributesA(f) == 0xFFFFFFFFUL) {
                MessageBoxA(d, t("Diese Datei gibt es nicht.", "This file does not exist."), 0, MB_ICONEXCLAMATION);
                SetFocus(GetDlgItem(d, IDC_IO_FILEDISPLAY));
                break;
            }
            u->dwFlags |= IOF_SELECTCREATEFROMFILE;
            if (!(u->dwFlags & IOF_DISABLELINK) && IsDlgButtonChecked(d, IDC_IO_LINKFILE))
                u->dwFlags |= IOF_CHECKLINK;
            if (u->lpszFile)
                lstrcpynA(u->lpszFile, f, u->cchFile);
            MultiByteToWideChar(CP_ACP, 0, f, -1, wf, MAX_PATH);
            GetClassFile(wf, &u->clsid);
            u->sc = io_create(u, wf);
        } else {
            if ((c = cls_sel(GetDlgItem(d, IDC_IO_OBJECTTYPELIST), 0)) == 0)
                break;
            u->dwFlags |= IOF_SELECTCREATENEW;
            u->clsid = *c;
            u->sc = io_create(u, 0);
        }
        EndDialog(d, OLEUI_OK);
        break;
    default:
        return FALSE;
    }
    return TRUE;
}
OL_(3) OL UINT WINAPI OleUIInsertObjectA(LPOLEUIINSERTOBJECTA u)
{
    UINT r = check((struct ui *)u, sizeof(*u));
    if (r != OLEUI_OK)
        return r;
    if (u->dwFlags & (IOF_CREATENEWOBJECT | IOF_CREATEFILEOBJECT | IOF_CREATELINKOBJECT)) {
        if (!u->ppvObj)
            return OLEUI_IOERR_PPVOBJINVALID;
        if (!u->lpIStorage)
            return OLEUI_IOERR_LPISTORAGEINVALID;
        *u->ppvObj = 0;
    }
    u->hMetaPict = 0;
    r = run((struct ui *)u, d_io, 292, 130, t("Objekt einf\xFCgen", "Insert Object"), io_proc);
    return r == OLEUI_OK && FAILED(u->sc) ? OLEUI_IOERR_SCODEHASERROR : r;
}

/* ---- Inhalte einfuegen -------------------------------------------------------------- */
static char ps_type[64], ps_src[128];
static void ps_name(const char *fmt, char *b, int n)    /* %s = Objekttyp   */
{
    char x[260];
    wsprintfA(x, fmt ? fmt : "", ps_type);
    lstrcpynA(b, x, n);
}
static BOOL ps_link(OLEUIPASTESPECIALA *u, DWORD fl)
{
    int i;
    FORMATETC f;
    clr(&f, sizeof(f));
    f.dwAspect = DVASPECT_CONTENT;
    f.lindex = -1;
    f.tymed = TYMED_HGLOBAL | TYMED_ISTREAM | TYMED_ISTORAGE;
    for (i = 0; i < u->cLinkTypes && i < PS_MAXLINKTYPES; i++) {
        f.cfFormat = (CLIPFORMAT)u->arrLinkTypes[i];
        if ((fl & OLEUIPASTE_LINKANYTYPE || fl & 1UL << i) &&
            IDataObject_QueryGetData(u->lpSrcDataObj, &f) == S_OK)
            return TRUE;
    }
    return FALSE;
}
static UINT ps_fill(HWND d, OLEUIPASTESPECIALA *u, BOOL link)
{
    HWND lb = GetDlgItem(d, IDC_PS_DISPLAYLIST);
    char b[128];
    int i, k;
    UINT n = 0;
    SendMessageA(lb, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < u->cPasteEntries; i++) {
        OLEUIPASTEENTRYA *e = &u->arrPasteEntries[i];
        FORMATETC f = e->fmtetc;
        if (link ? !ps_link(u, e->dwFlags)
                 : e->dwFlags && !(e->dwFlags & OLEUIPASTE_PASTE) || IDataObject_QueryGetData(u->lpSrcDataObj, &f) != S_OK)
            continue;
        ps_name(e->lpstrFormatName, b, sizeof(b));
        if (SendMessageA(lb, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)b) != LB_ERR)
            continue;
        if ((k = (int)SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)b)) >= 0) {
            SendMessageA(lb, LB_SETITEMDATA, k, i);
            n++;
        }
    }
    SendMessageA(lb, LB_SETCURSEL, 0, 0);
    return n;
}
static int ps_sel(HWND d, OLEUIPASTESPECIALA *u)
{
    HWND lb = GetDlgItem(d, IDC_PS_DISPLAYLIST);
    int i = (int)SendMessageA(lb, LB_GETCURSEL, 0, 0);
    if (i >= 0)
        i = (int)SendMessageA(lb, LB_GETITEMDATA, i, 0);
    return i < u->cPasteEntries ? i : -1;
}
static void ps_state(HWND d, OLEUIPASTESPECIALA *u)
{
    int i = ps_sel(d, u);
    char b[128];
    if (i >= 0) {
        ps_name(u->arrPasteEntries[i].lpstrResultText, b, sizeof(b));
        result(d, IDC_PS_RESULTTEXT, IsDlgButtonChecked(d, IDC_PS_PASTELINK)
               ? t("F\xFCgt den Inhalt der Zwischenablage als %s ein und verkn\xFCpft ihn mit der Quelle.",
                   "Inserts the contents of the Clipboard as %s, linked to its source.")
               : t("F\xFCgt den Inhalt der Zwischenablage als %s ein.",
                   "Inserts the contents of the Clipboard as %s."), b);
    }
    EnableWindow(GetDlgItem(d, IDOK), i >= 0);
}
/* Typ und Quelle aus dem Format "Object Descriptor" */
static void ps_desc(IDataObject *o)
{
    FORMATETC f;
    STGMEDIUM m;
    OBJECTDESCRIPTOR *p;
    clr(&f, sizeof(f));
    clr(&m, sizeof(m));
    f.cfFormat = (CLIPFORMAT)RegisterClipboardFormatA("Object Descriptor");
    f.dwAspect = DVASPECT_CONTENT;
    f.lindex = -1;
    f.tymed = TYMED_HGLOBAL;
    lstrcpyA(ps_type, t("Objekt", "Object"));
    lstrcpyA(ps_src, t("Unbekannt", "Unknown"));
    if (IDataObject_GetData(o, &f, &m) != S_OK)
        return;
    if (m.tymed == TYMED_HGLOBAL && (p = (OBJECTDESCRIPTOR *)GlobalLock(m.hGlobal)) != 0) {
        if (p->dwFullUserTypeName)
            ansi((WCHAR *)((char *)p + p->dwFullUserTypeName), ps_type, sizeof(ps_type));
        if (p->dwSrcOfCopy)
            ansi((WCHAR *)((char *)p + p->dwSrcOfCopy), ps_src, sizeof(ps_src));
        GlobalUnlock(m.hGlobal);
    }
    ReleaseStgMedium(&m);
}
static BOOL CALLBACK ps_proc(HWND d, UINT m, WPARAM w, LPARAM l)
{
    static OLEUIPASTESPECIALA *u;
    UINT r;
    BOOL link;
    if (m == WM_INITDIALOG)
        u = (OLEUIPASTESPECIALA *)l;
    if ((r = hooked(d, (struct ui *)u, m, w, l)) != 0)
        return r;
    if (m == WM_INITDIALOG) {
        UINT np, nl;
        ps_desc(u->lpSrcDataObj);
        SetDlgItemTextA(d, IDC_PS_SOURCETEXT, ps_src);
        nl = ps_fill(d, u, TRUE);
        np = ps_fill(d, u, FALSE);
        link = nl && (!np || u->dwFlags & PSF_SELECTPASTELINK);
        if (link)
            ps_fill(d, u, TRUE);
        EnableWindow(GetDlgItem(d, IDC_PS_PASTE), np != 0);
        EnableWindow(GetDlgItem(d, IDC_PS_PASTELINK), nl != 0);
        CheckRadioButton(d, IDC_PS_PASTE, IDC_PS_PASTELINK, link ? IDC_PS_PASTELINK : IDC_PS_PASTE);
        show(d, IDC_OLEUIHELP, (u->dwFlags & PSF_SHOWHELP) != 0);
        ps_state(d, u);
        return inited(d, (struct ui *)u);
    }
    if (m == m_end) {
        EndDialog(d, w);
        return TRUE;
    }
    if (m != WM_COMMAND || !u)
        return FALSE;
    link = IsDlgButtonChecked(d, IDC_PS_PASTELINK);
    switch (LOWORD(w)) {
    case IDC_PS_PASTE:
    case IDC_PS_PASTELINK:
        ps_fill(d, u, link);
        ps_state(d, u);
        break;
    case IDC_PS_DISPLAYLIST:
        if (HIWORD(w) == LBN_SELCHANGE)
            ps_state(d, u);
        if (HIWORD(w) == LBN_DBLCLK)
            PostMessageA(d, WM_COMMAND, IDOK, 0);
        break;
    case IDC_OLEUIHELP:
        help(d, (struct ui *)u, IDD_PASTESPECIAL);
        break;
    case IDCANCEL:
        EndDialog(d, OLEUI_CANCEL);
        break;
    case IDOK:
        if ((u->nSelectedIndex = ps_sel(d, u)) < 0)
            break;
        u->fLink = link;
        u->dwFlags &= ~(PSF_SELECTPASTE | PSF_SELECTPASTELINK | PSF_CHECKDISPLAYASICON);
        u->dwFlags |= link ? PSF_SELECTPASTELINK : PSF_SELECTPASTE;
        EndDialog(d, OLEUI_OK);
        break;
    default:
        return FALSE;
    }
    return TRUE;
}
OL_(4) OL UINT WINAPI OleUIPasteSpecialA(LPOLEUIPASTESPECIALA u)
{
    UINT r = check((struct ui *)u, sizeof(*u));
    BOOL own;
    if (r != OLEUI_OK)
        return r;
    if (!u->arrPasteEntries || u->cPasteEntries <= 0)
        return OLEUI_IOERR_ARRPASTEENTRIESINVALID;
    if ((own = !u->lpSrcDataObj) != 0 && OleGetClipboard(&u->lpSrcDataObj) != S_OK) {
        u->lpSrcDataObj = 0;
        return OLEUI_PSERR_GETCLIPBOARDFAILED;
    }
    u->hMetaPict = 0;
    r = run((struct ui *)u, d_ps, 292, 130, t("Inhalte einf\xFCgen", "Paste Special"), ps_proc);
    if (own && r != OLEUI_OK) {         /* sonst gibt es der Rufer frei   */
        IDataObject_Release(u->lpSrcDataObj);
        u->lpSrcDataObj = 0;
    }
    return r;
}

/* ---- Verknuepfungen ------------------------------------------------------------------- */
#define LC(u) ((u)->lpOleUILinkContainer)
static void el_line(OLEUIEDITLINKSA *u, DWORD k, char *b, char *src, char *typ)
{
    LPSTR dn = 0, ty = 0, ls = 0;
    ULONG n;
    BOOL av = TRUE, sel;
    DWORD up = OLEUPDATE_ALWAYS;
    src[0] = typ[0] = 0;
    if (SUCCEEDED(LC(u)->lpVtbl->GetLinkSource(LC(u), k, &dn, &n, &ty, &ls, &av, &sel))) {
        if (dn)
            lstrcpynA(src, dn, 200);
        if (ty)
            lstrcpynA(typ, ty, 60);
    }
    CoTaskMemFree(dn);
    CoTaskMemFree(ty);
    CoTaskMemFree(ls);
    LC(u)->lpVtbl->GetLinkUpdateOptions(LC(u), k, &up);
    if (b)
        wsprintfA(b, "%s\t%s\t%s", src, typ, !av ? t("Nicht verf\xFCgbar", "Unavailable")
                  : up == OLEUPDATE_ALWAYS ? t("Automatisch", "Automatic") : t("Manuell", "Manual"));
}
static void el_fill(HWND d, OLEUIEDITLINKSA *u, int sel)
{
    HWND lb = GetDlgItem(d, IDC_EL_LINKSLISTBOX);
    char b[320], s[200], y[60];
    DWORD k = 0;
    int i;
    SendMessageA(lb, LB_RESETCONTENT, 0, 0);
    while ((k = LC(u)->lpVtbl->GetNextLink(LC(u), k)) != 0) {
        el_line(u, k, b, s, y);
        if ((i = (int)SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)b)) < 0)
            break;
        SendMessageA(lb, LB_SETITEMDATA, i, k);
    }
    i = (int)SendMessageA(lb, LB_GETCOUNT, 0, 0);
    SendMessageA(lb, LB_SETCURSEL, sel < i ? sel : i - 1, 0);
}
static DWORD el_state(HWND d, OLEUIEDITLINKSA *u)
{
    static const struct { WORD id; DWORD f; } bt[] = {
        { IDC_EL_AUTOMATIC, 0 }, { IDC_EL_MANUAL, 0 }, { IDC_EL_UPDATENOW, ELF_DISABLEUPDATENOW },
        { IDC_EL_OPENSOURCE, ELF_DISABLEOPENSOURCE }, { IDC_EL_CHANGESOURCE, ELF_DISABLECHANGESOURCE },
        { IDC_EL_CANCELLINK, ELF_DISABLECANCELLINK } };
    HWND lb = GetDlgItem(d, IDC_EL_LINKSLISTBOX);
    int i = (int)SendMessageA(lb, LB_GETCURSEL, 0, 0);
    DWORD k = i >= 0 ? (DWORD)SendMessageA(lb, LB_GETITEMDATA, i, 0) : 0, up = 0;
    char s[200], y[60];
    UINT j;
    s[0] = y[0] = 0;
    if (k) {
        el_line(u, k, 0, s, y);
        LC(u)->lpVtbl->GetLinkUpdateOptions(LC(u), k, &up);
    }
    SetDlgItemTextA(d, IDC_EL_LINKSOURCE, s);
    SetDlgItemTextA(d, IDC_EL_LINKTYPE, y);
    CheckDlgButton(d, IDC_EL_AUTOMATIC, up == OLEUPDATE_ALWAYS);
    CheckDlgButton(d, IDC_EL_MANUAL, up == OLEUPDATE_ONCALL);
    for (j = 0; j < sizeof(bt) / sizeof(bt[0]); j++)
        EnableWindow(GetDlgItem(d, bt[j].id), k && !(u->dwFlags & bt[j].f));
    return k;
}
static BOOL CALLBACK el_proc(HWND d, UINT m, WPARAM w, LPARAM l)
{
    static OLEUIEDITLINKSA *u;
    static int tabs[2] = { 110, 170 };
    HWND lb = GetDlgItem(d, IDC_EL_LINKSLISTBOX);
    char f[MAX_PATH], y[60];
    DWORD k;
    ULONG eaten;
    UINT r;
    int i;
    if (m == WM_INITDIALOG)
        u = (OLEUIEDITLINKSA *)l;
    if ((r = hooked(d, (struct ui *)u, m, w, l)) != 0)
        return r;
    if (m == WM_INITDIALOG) {
        SendMessageA(lb, LB_SETTABSTOPS, 2, (LPARAM)tabs);
        el_fill(d, u, 0);
        el_state(d, u);
        show(d, IDC_OLEUIHELP, (u->dwFlags & ELF_SHOWHELP) != 0);
        return inited(d, (struct ui *)u);
    }
    if (m == m_end) {
        EndDialog(d, w);
        return TRUE;
    }
    if (m != WM_COMMAND || !u)
        return FALSE;
    i = (int)SendMessageA(lb, LB_GETCURSEL, 0, 0);
    k = i >= 0 ? (DWORD)SendMessageA(lb, LB_GETITEMDATA, i, 0) : 0;
    switch (LOWORD(w)) {
    case IDC_EL_LINKSLISTBOX:
        if (HIWORD(w) == LBN_SELCHANGE)
            el_state(d, u);
        return TRUE;
    case IDC_EL_AUTOMATIC:
    case IDC_EL_MANUAL:
        if (k)
            LC(u)->lpVtbl->SetLinkUpdateOptions(LC(u), k, LOWORD(w) == IDC_EL_AUTOMATIC ? OLEUPDATE_ALWAYS
                                                                                       : OLEUPDATE_ONCALL);
        break;
    case IDC_EL_UPDATENOW:
        if (k)
            LC(u)->lpVtbl->UpdateLink(LC(u), k, TRUE, FALSE);
        break;
    case IDC_EL_OPENSOURCE:
        if (k && SUCCEEDED(LC(u)->lpVtbl->OpenLinkSource(LC(u), k)))
            EndDialog(d, OLEUI_CANCEL);
        return TRUE;
    case IDC_EL_CHANGESOURCE:
        if (!k)
            break;
        el_line(u, k, 0, f, y);
        if (GetFileAttributesA(f) == 0xFFFFFFFFUL)
            f[0] = 0;
        if (browse(d, f, sizeof(f), t("Quelle \xE4ndern", "Change Source")))
            LC(u)->lpVtbl->SetLinkSource(LC(u), k, f, lstrlenA(f), &eaten, TRUE);
        break;
    case IDC_EL_CANCELLINK:
        if (k && MessageBoxA(d, t("Die Verkn\xFCpfung wirklich l\xF6sen?", "Really break the link?"),
                             t("Verkn\xFCpfungen", "Links"), MB_YESNO | MB_ICONQUESTION) == IDYES)
            LC(u)->lpVtbl->CancelLink(LC(u), k);
        break;
    case IDC_OLEUIHELP:
        help(d, (struct ui *)u, IDD_EDITLINKS);
        return TRUE;
    case IDOK:
    case IDCANCEL:
        EndDialog(d, OLEUI_OK);
        return TRUE;
    default:
        return FALSE;
    }
    el_fill(d, u, i);
    el_state(d, u);
    return TRUE;
}
OL_(5) OL UINT WINAPI OleUIEditLinksA(LPOLEUIEDITLINKSA u)
{
    UINT r = check((struct ui *)u, sizeof(*u));
    if (r == OLEUI_OK && !LC(u))
        r = OLEUI_ELERR_LINKCNTRNULL;
    return r != OLEUI_OK ? r : run((struct ui *)u, d_el, 306, 136, t("Verkn\xFCpfungen", "Links"), el_proc);
}
OL_(9) OL BOOL WINAPI OleUIUpdateLinksA(LPOLEUILINKCONTAINERA c, HWND own, LPSTR title, int n)
{
    DWORD k = 0;
    BOOL ok = TRUE;
    HCURSOR o = SetCursor(LoadCursorA(0, IDC_WAIT));
    (void)n;
    while ((k = c->lpVtbl->GetNextLink(c, k)) != 0) {
        DWORD up = 0;
        if (SUCCEEDED(c->lpVtbl->GetLinkUpdateOptions(c, k, &up)) && up == OLEUPDATE_ALWAYS &&
            FAILED(c->lpVtbl->UpdateLink(c, k, FALSE, FALSE)))
            ok = FALSE;
    }
    SetCursor(o);
    if (!ok)
        MessageBoxA(own, t("Einige Verkn\xFCpfungen lie\xDF" "en sich nicht aktualisieren.",
                           "Some links could not be updated."), title, MB_ICONEXCLAMATION);
    return ok;
}

/* ---- Rueckfragen ------------------------------------------------------------------------- */
#define PU_LINKS    900                 /* ID_PU_...: Knopf des Dialogs   */
#define PU_CONVERT  902
OL_(10) OL int WINAPIV OleUIPromptUserA(int id, HWND own, ...)
{
    char b[600], ti[100];
    const char *s, *f = 0;
    const DWORD *a = (const DWORD *)(&own + 1);
    int r = 0;
    ti[0] = 0;
    switch (id) {
    case IDD_LINKSOURCEUNAVAILABLE:
        s = t("Die Quelle der Verkn\xFCpfung ist nicht verf\xFCgbar.\n\nVerkn\xFCpfungen bearbeiten?",
              "The source of the link is not available.\n\nEdit the links?");
        r = PU_LINKS;
        break;
    case IDD_CANNOTUPDATELINK:
        s = t("Einige Verkn\xFCpfungen lie\xDF" "en sich nicht aktualisieren.\n\nVerkn\xFCpfungen bearbeiten?",
              "Some links could not be updated.\n\nEdit the links?");
        r = PU_LINKS;
        break;
    case IDD_SERVERNOTREGA:
    case IDD_SERVERNOTREGW:
        f = t("F\xFCr \"%.100s\" ist kein Programm angemeldet.\n\nDas Objekt umwandeln?",
              "No application is registered for \"%.100s\".\n\nConvert the object?");
        r = PU_CONVERT;
        break;
    case IDD_LINKTYPECHANGEDA:
    case IDD_LINKTYPECHANGEDW:
        f = t("Die Verkn\xFCpfung zeigt nicht mehr auf \"%.100s\". Bitte neu ausw\xE4hlen.",
              "The link no longer refers to \"%.100s\". Please choose again.");
        break;
    case IDD_SERVERNOTFOUND:
        s = t("Das Programm zum Objekt fehlt oder l\xE4sst sich nicht starten.",
              "The application for this object is missing or cannot be started.");
        break;
    case IDD_OUTOFMEMORY:
        s = t("Zu wenig Speicher.", "Out of memory.");
        break;
    default:
        return -1;
    }
    if (a[0])                           /* erstes Argument: der Titel     */
        lstrcpynA(ti, (LPCSTR)a[0], sizeof(ti));
    if (f) {
        wsprintfA(b, f, a[1] ? (LPCSTR)a[1] : "?");
        s = b;
    }
    id = MessageBoxA(own, s, ti, MB_ICONEXCLAMATION | (r ? MB_YESNO : MB_OK));
    return id == IDYES ? r : id == IDNO ? IDCANCEL : id;
}

/* ---- Umwandeln --------------------------------------------------------------------------- */
struct cvq { char fmt[64]; const char *sub; };
/* steht das Format in der durch Kommas getrennten Liste? */
static BOOL in_list(const char *s, const char *f)
{
    while (*s) {
        const char *p = f;
        while (*s == ' ')
            s++;
        while (*p && *s == *p)
            s++, p++;
        if (!*p && (!*s || *s == ',' || *s == ' '))
            return TRUE;
        while (*s && *s++ != ',')
            ;
    }
    return FALSE;
}
static BOOL w_conv(const char *k, void *x)
{
    struct cvq *q = (struct cvq *)x;
    char v[200];
    return q->fmt[0] && key_val(k, q->sub, v, sizeof(v)) && in_list(v, q->fmt);
}
static void cv_fmt(WORD f, char *b, int n)      /* Name oder Nummer         */
{
    b[0] = 0;
    if (f && !GetClipboardFormatNameA(f, b, n))
        wsprintfA(b, "%u", f);
}
static void cv_fill(HWND lb, const CLSID *c, WORD fmt, BOOL act, UINT nex, const CLSID *ex, const char *own)
{
    struct cvq q;
    int i;
    UINT k;
    SendMessageA(lb, LB_RESETCONTENT, 0, 0);
    ncls = 0;
    cv_fmt(fmt, q.fmt, sizeof(q.fmt));
    q.sub = act ? "\\Conversion\\ReadWritable\\Main" : "\\Conversion\\Readable\\Main";
    cls_fill(lb, w_conv, &q, nex, ex);
    if (!cls)
        return;
    k = cls_add(lb, c, own);
    for (i = (int)SendMessageA(lb, LB_GETCOUNT, 0, 0) - 1; i > 0; i--)
        if ((UINT)SendMessageA(lb, LB_GETITEMDATA, i, 0) == k)
            break;
    SendMessageA(lb, LB_SETCURSEL, i, 0);
}
static void cv_state(HWND d)
{
    char n[128];
    n[0] = 0;
    cls_sel(GetDlgItem(d, IDC_CV_CONVERTLIST), n);
    result(d, IDC_CV_RESULTTEXT, IsDlgButtonChecked(d, IDC_CV_ACTIVATEAS)
           ? t("\xD6" "ffnet alle Objekte dieses Typs als \"%s\", ohne sie umzuwandeln.",
               "Opens every object of this type as \"%s\" without converting it.")
           : t("Wandelt das markierte Objekt dauerhaft in den Typ \"%s\" um.",
               "Permanently changes the selected object to \"%s\"."), n);
}
static BOOL CALLBACK cv_proc(HWND d, UINT m, WPARAM w, LPARAM l)
{
    static OLEUICONVERTA *u;
    static char own[128];
    HWND lb = GetDlgItem(d, IDC_CV_CONVERTLIST);
    const CLSID *c;
    BOOL act;
    UINT r;
    if (m == WM_INITDIALOG)
        u = (OLEUICONVERTA *)l;
    if ((r = hooked(d, (struct ui *)u, m, w, l)) != 0)
        return r;
    if (m == WM_INITDIALOG) {
        if (u->lpszUserType)
            lstrcpynA(own, u->lpszUserType, sizeof(own));
        else
            cls_name(&u->clsid, own, sizeof(own));
        SetDlgItemTextA(d, IDC_CV_OBJECTTYPE, own);
        act = u->dwFlags & CF_SELECTACTIVATEAS && !u->fIsLinkedObject;
        CheckRadioButton(d, IDC_CV_CONVERTTO, IDC_CV_ACTIVATEAS, act ? IDC_CV_ACTIVATEAS : IDC_CV_CONVERTTO);
        if (u->fIsLinkedObject || u->dwFlags & (CF_DISABLEACTIVATEAS | CF_CONVERTONLY))
            EnableWindow(GetDlgItem(d, IDC_CV_ACTIVATEAS), FALSE);
        cv_fill(lb, &u->clsid, u->fIsLinkedObject ? 0 : u->wFormat, act, u->cClsidExclude, u->lpClsidExclude, own);
        show(d, IDC_OLEUIHELP, (u->dwFlags & CF_SHOWHELPBUTTON) != 0);
        cv_state(d);
        return inited(d, (struct ui *)u);
    }
    if (m == m_end) {
        EndDialog(d, w);
        return TRUE;
    }
    if (m != WM_COMMAND || !u)
        return FALSE;
    act = IsDlgButtonChecked(d, IDC_CV_ACTIVATEAS);
    switch (LOWORD(w)) {
    case IDC_CV_CONVERTTO:
    case IDC_CV_ACTIVATEAS:
        cv_fill(lb, &u->clsid, u->fIsLinkedObject ? 0 : u->wFormat, act, u->cClsidExclude, u->lpClsidExclude, own);
        cv_state(d);
        break;
    case IDC_CV_CONVERTLIST:
        if (HIWORD(w) == LBN_SELCHANGE)
            cv_state(d);
        if (HIWORD(w) == LBN_DBLCLK)
            PostMessageA(d, WM_COMMAND, IDOK, 0);
        break;
    case IDC_OLEUIHELP:
        help(d, (struct ui *)u, IDD_CONVERT);
        break;
    case IDCANCEL:
        EndDialog(d, OLEUI_CANCEL);
        break;
    case IDOK:
        if ((c = cls_sel(lb, 0)) == 0)
            break;
        u->clsidNew = *c;
        u->dwFlags &= ~(CF_SELECTCONVERTTO | CF_SELECTACTIVATEAS);
        if (act)
            u->dwFlags |= CF_SELECTACTIVATEAS;
        else if (!same(c, &u->clsid))
            u->dwFlags |= CF_SELECTCONVERTTO;
        EndDialog(d, OLEUI_OK);
        break;
    default:
        return FALSE;
    }
    return TRUE;
}
OL_(7) OL UINT WINAPI OleUIConvertA(LPOLEUICONVERTA u)
{
    UINT r = check((struct ui *)u, sizeof(*u));
    if (r != OLEUI_OK)
        return r;
    u->fObjectsIconChanged = FALSE;
    u->clsidNew = u->clsid;
    r = run((struct ui *)u, d_cv, 292, 130, t("Umwandeln", "Convert"), cv_proc);
    if (u->lpszUserType) {              /* gehoert laut SDK dem Dialog    */
        CoTaskMemFree(u->lpszUserType);
        u->lpszUserType = 0;
    }
    return r;
}
OL_(2) OL BOOL WINAPI OleUICanConvertOrActivateAs(REFCLSID c, BOOL link, WORD fmt)
{
    HKEY h;
    char k[60], own[60];
    struct cvq q, p;
    DWORD i;
    BOOL ok = FALSE;
    if (link || !fmt || RegOpenKeyA(HKEY_CLASSES_ROOT, "CLSID", &h))
        return FALSE;
    cv_fmt(fmt, q.fmt, sizeof(q.fmt));
    p = q;
    q.sub = "\\Conversion\\Readable\\Main";
    p.sub = "\\Conversion\\ReadWritable\\Main";
    cls_key(c, own);
    lstrcpyA(k, "CLSID\\");
    for (i = 0; !ok && RegEnumKeyA(h, i, k + 6, 50) == ERROR_SUCCESS; i++)
        ok = lstrcmpiA(k, own) && (w_conv(k, &q) || w_conv(k, &p));
    RegCloseKey(h);
    return ok;
}

/* ---- Server ausgelastet --------------------------------------------------------------------- */
static BOOL CALLBACK bz_proc(HWND d, UINT m, WPARAM w, LPARAM l)
{
    static OLEUIBUSYA *u;
    UINT r;
    if (m == WM_INITDIALOG)
        u = (OLEUIBUSYA *)l;
    if ((r = hooked(d, (struct ui *)u, m, w, l)) != 0)
        return r;
    if (m == WM_INITDIALOG) {
        SetDlgItemTextA(d, IDC_BZ_MESSAGE1, u->dwFlags & BZ_NOTRESPONDINGDIALOG
            ? t("Die Aktion l\xE4sst sich nicht abschlie\xDF" "en, weil das andere Programm nicht antwortet. "
                "Mit \"Wechseln zu\" l\xE4sst es sich aufrufen und der Fehler dort beheben.",
                "This action cannot be completed because the other program is not responding. "
                "Choose \"Switch To\" to activate it and correct the problem.")
            : t("Die Aktion l\xE4sst sich nicht abschlie\xDF" "en, weil das andere Programm besch\xE4" "ftigt ist. "
                "Mit \"Wechseln zu\" l\xE4sst es sich aufrufen und der Fehler dort beheben.",
                "This action cannot be completed because the other program is busy. "
                "Choose \"Switch To\" to activate it and correct the problem."));
        EnableWindow(GetDlgItem(d, IDCANCEL), !(u->dwFlags & BZ_DISABLECANCELBUTTON));
        EnableWindow(GetDlgItem(d, IDC_BZ_SWITCHTO), !(u->dwFlags & BZ_DISABLESWITCHTOBUTTON));
        EnableWindow(GetDlgItem(d, IDC_BZ_RETRY), !(u->dwFlags & BZ_DISABLERETRYBUTTON));
        if (u->lphWndDialog)
            *u->lphWndDialog = d;
        return inited(d, (struct ui *)u);
    }
    if (m == m_end) {
        EndDialog(d, w);
        return TRUE;
    }
    if (m == WM_DESTROY && u && u->lphWndDialog)
        *u->lphWndDialog = 0;
    if (m != WM_COMMAND || !u)
        return FALSE;
    switch (LOWORD(w)) {
    case IDC_BZ_SWITCHTO:
        WinExec("TASKMAN.EXE", SW_SHOWNORMAL);
        EndDialog(d, OLEUI_BZ_SWITCHTOSELECTED);
        break;
    case IDC_BZ_RETRY:
        EndDialog(d, OLEUI_BZ_RETRYSELECTED);
        break;
    case IDCANCEL:
        if (!(u->dwFlags & BZ_DISABLECANCELBUTTON))
            EndDialog(d, OLEUI_CANCEL);
        break;
    default:
        return FALSE;
    }
    return TRUE;
}
OL_(8) OL UINT WINAPI OleUIBusyA(LPOLEUIBUSYA u)
{
    UINT r = check((struct ui *)u, sizeof(*u));
    return r != OLEUI_OK ? r
        : run((struct ui *)u, d_bz, 230, 74, u->dwFlags & BZ_NOTRESPONDINGDIALOG
              ? t("Server antwortet nicht", "Server Not Responding") : t("Server ausgelastet", "Server Busy"), bz_proc);
}

/* ---- Verbmenue --------------------------------------------------------------------------------- */
OL_(1) OL BOOL WINAPI OleUIAddVerbMenuA(LPOLEOBJECT o, LPCSTR type, HMENU menu, UINT pos, UINT lo, UINT hi,
                                        BOOL conv, UINT idconv, HMENU *sub)
{
    IEnumOLEVERB *e = 0;
    OLEVERB v[16];
    char b[200], n[64], name[64];
    LPOLESTR w = 0;
    ULONG got;
    UINT k = 0, i;
    HMENU p;
    if (sub)
        *sub = 0;
    if (!menu)
        return FALSE;
    DeleteMenu(menu, pos, MF_BYPOSITION);
    if (!o) {
        InsertMenuA(menu, pos, MF_BYPOSITION | MF_STRING | MF_GRAYED, lo, t("&Objekt", "&Object"));
        return FALSE;
    }
    if (type)
        lstrcpynA(n, type, sizeof(n));
    else {
        if (IOleObject_GetUserType(o, USERCLASSTYPE_SHORT, &w) != S_OK)
            w = 0;
        ansi(w, n, sizeof(n));
        CoTaskMemFree(w);
        if (!n[0])
            lstrcpyA(n, t("Unbekanntes", "Unknown"));
    }
    if (SUCCEEDED(IOleObject_EnumVerbs(o, &e)) && e) {
        while (k < 16 && IEnumOLEVERB_Next(e, 1, &v[k], &got) == S_OK)
            if (v[k].grfAttribs & OLEVERBATTRIB_ONCONTAINERMENU && v[k].lVerb >= 0 && v[k].lpszVerbName)
                k++;
            else
                CoTaskMemFree(v[k].lpszVerbName);
        IEnumOLEVERB_Release(e);
    }
    if (k <= 1 && !conv) {
        UINT fl = MF_BYPOSITION | MF_STRING, id = lo;
        if (k) {
            ansi(v[0].lpszVerbName, name, sizeof(name));
            wsprintfA(b, eng ? "%s %s &Object" : "%s-&Objekt %s", eng ? name : n, eng ? n : name);
            fl |= v[0].fuFlags;
            id += (UINT)v[0].lVerb;
        } else {
            wsprintfA(b, eng ? "%s &Object" : "%s-&Objekt", n);
            fl |= MF_GRAYED;
        }
        InsertMenuA(menu, pos, fl, id, b);
    } else {
        p = CreatePopupMenu();
        for (i = 0; i < k; i++) {
            ansi(v[i].lpszVerbName, name, sizeof(name));
            if (!hi || lo + (UINT)v[i].lVerb <= hi)
                AppendMenuA(p, MF_STRING | v[i].fuFlags, lo + (UINT)v[i].lVerb, name);
        }
        if (conv) {
            if (k)
                AppendMenuA(p, MF_SEPARATOR, 0, 0);
            AppendMenuA(p, MF_STRING, idconv, t("&Umwandeln...", "Con&vert..."));
        }
        wsprintfA(b, eng ? "%s &Object" : "%s-&Objekt", n);
        InsertMenuA(menu, pos, MF_BYPOSITION | MF_STRING | MF_POPUP, (UINT)p, b);
        if (sub)
            *sub = p;
    }
    for (i = 0; i < k; i++)
        CoTaskMemFree(v[i].lpszVerbName);
    return TRUE;
}
/* Symbolwahl fehlt: wie abgebrochen */
OL_(6) OL UINT WINAPI OleUIChangeIconA(LPOLEUICHANGEICONA u)
{
    UINT r = check((struct ui *)u, sizeof(*u));
    return r != OLEUI_OK ? r : OLEUI_CANCEL;
}

BOOL WINAPI OdMain(HINSTANCE h, DWORD why, void *res)
{
    char b[8];
    (void)res;
    if (why == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        eng = GetEnvironmentVariableA("LANG", b, sizeof(b)) >= 2 && (b[0] | 32) == 'e' && (b[1] | 32) == 'n';
        m_help = RegisterWindowMessageA("OLEUI_MSG_HELP");
        m_end = RegisterWindowMessageA("OLEUI_MSG_ENDDIALOG");
    }
    return TRUE;
}
