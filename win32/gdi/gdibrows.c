/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * W32GDI.DLL: SHBrowseForFolder (docs/WIN32S.md "Stand C4"): Ordnerwahl als
 * Baum ueber den Namensraum aus gdishell.c und SysTreeView32. Eigener Code.
 * Jeder Eintrag des Baums haelt in lParam seine volle ITEMIDLIST; gefuellt
 * wird ein Zweig erst beim Aufklappen.
 */
#include "w32gdi.h"
#include <commctrl.h>
#include <shellapi.h>

BOOL WINAPI SHGetPathFromIDListA(const void *id, LPSTR p);
DWORD WINAPI SHGetFileInfoA(LPCSTR file, DWORD at, SHFILEINFOA *o, UINT n, UINT fl);

struct browse {                         /* BROWSEINFOA                    */
    HWND own;
    const ID *root;
    LPSTR name;
    LPCSTR title;
    UINT fl;
    int (CALLBACK *fn)(HWND, UINT, LPARAM, LPARAM);
    LPARAM lp;
    int img;
};
#define F_NURORDNER 0x0001              /* BIF_*                          */
#define F_STATUS    0x0004
#define F_FELD      0x0010
#define F_DATEIEN   0x4000
#define ID_BAUM   0x3741
#define ID_TITEL  0x3742
#define ID_STATUS 0x3743
#define ID_FELD   0x3744
struct lauf { struct browse *b; HWND h, baum; const ID *wahl; ID *erg; HTREEITEM wo, ganz; };

static int bild(const ID *id, UINT offen)
{
    SHFILEINFOA i;
    i.iIcon = 0;
    SHGetFileInfoA((LPCSTR)id, 0, &i, sizeof(i), 0x4009 | offen);
    return i.iIcon;
}
/* uebernimmt id */
static void neu(void *arg, ID *id)
{
    struct lauf *l = arg;
    char n[MAX_PATH];
    TV_INSERTSTRUCTA t;
    const ID *z = letzter(id);
    BOOL ord = !z->cb || z->art != 'F' || (sh_attr(id, 0x20000000UL) & 0x20000000UL);
    idname(z, n);
    t.hParent = l->wo;
    t.hInsertAfter = z->cb && z->art == 'F' ? TVI_SORT : TVI_LAST;
    t.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_CHILDREN | TVIF_IMAGE | TVIF_SELECTEDIMAGE;
    t.item.pszText = n;
    t.item.lParam = (LPARAM)id;
    t.item.iImage = bild(id, 0);
    t.item.iSelectedImage = z->cb && z->art == 'F' && ord ? bild(id, 2) : t.item.iImage;
    t.item.cChildren = !z->cb || z->art != 'F' ||
                       (ord && (l->b->fl & F_DATEIEN || sh_attr(id, 0x80000000UL)));
    l->ganz = (HTREEITEM)SendMessageA(l->baum, TVM_INSERTITEMA, 0, (LPARAM)&t);
    if (!l->ganz)
        HeapFree(GetProcessHeap(), 0, id);
}
static const ID *id_von(struct lauf *l, HTREEITEM h)
{
    TV_ITEMA i;
    i.mask = TVIF_PARAM | TVIF_HANDLE;
    i.hItem = h;
    i.lParam = 0;
    return h && SendMessageA(l->baum, TVM_GETITEMA, 0, (LPARAM)&i) ? (const ID *)i.lParam : 0;
}
#define ITEM(l, w, h) ((HTREEITEM)SendMessageA((l)->baum, TVM_GETNEXTITEM, w, (LPARAM)(h)))
static void fuellen(struct lauf *l, HTREEITEM h)
{
    const ID *id;
    HCURSOR c;
    TV_ITEMA i;
    if (ITEM(l, TVGN_CHILD, h) || !(id = id_von(l, h)))
        return;
    c = SetCursor(LoadCursorA(0, (LPCSTR)IDC_WAIT));
    l->wo = h;
    sh_kinder(id, 0x20 | (l->b->fl & F_DATEIEN ? 0x40 : 0), neu, l);
    SetCursor(c);
    if (!ITEM(l, TVGN_CHILD, h)) {      /* leer: kein Pluszeichen mehr    */
        i.mask = TVIF_CHILDREN | TVIF_HANDLE;
        i.hItem = h;
        i.cChildren = 0;
        SendMessageA(l->baum, TVM_SETITEMA, 0, (LPARAM)&i);
    }
}
static BOOL gleich(const ID *a, const ID *b)
{
    return a->cb && b->cb && a->art == b->art && !lstrcmpiA(a->name, b->name);
}
/* Zweige bis id aufklappen und dort waehlen */
static void hin(struct lauf *l, const ID *id)
{
    HTREEITEM h = ITEM(l, TVGN_ROOT, 0), k;
    const ID *w = id_von(l, h);
    if (!w)
        return;
    for (; w->cb; w = NX(w), id = NX(id))       /* die Wurzel muss passen */
        if (!gleich(w, id))
            return;
    for (; id->cb; id = NX(id)) {
        fuellen(l, h);
        for (k = ITEM(l, TVGN_CHILD, h); k; k = ITEM(l, TVGN_NEXT, k))
            if ((w = id_von(l, k)) != 0 && gleich(letzter(w), id))
                break;
        if (!k)
            break;
        SendMessageA(l->baum, TVM_EXPAND, TVE_EXPAND, (LPARAM)h);
        h = k;
    }
    SendMessageA(l->baum, TVM_SELECTITEM, TVGN_CARET, (LPARAM)h);
    SendMessageA(l->baum, TVM_ENSUREVISIBLE, 0, (LPARAM)h);
}
static ID *pfad_id(const char *p)       /* voller Pfad -> Liste           */
{
    ID *a = 0, *b;
    char t[MAX_PATH], *z;
    struct { u16 cb; u8 art; char n[MAX_PATH]; } e;
    int k;
    GetFullPathNameA(p, sizeof(t), t, 0);
    if (!t[0] || t[1] != ':')
        return 0;
    e.cb = 4; e.art = 'C'; e.n[0] = 0;
    a = idcat(0, (ID *)&e, 4);
    e.cb = 7; e.art = 'D';
    e.n[0] = t[0]; e.n[1] = ':'; e.n[2] = '\\'; e.n[3] = 0;
    for (z = t + 2; a; ) {
        b = idcat(a, (ID *)&e, e.cb);
        HeapFree(GetProcessHeap(), 0, a);
        a = b;
        while (*z == '\\')
            z++;
        if (!*z)
            break;
        for (k = 0; *z && *z != '\\'; )
            e.n[k++] = *z++;
        e.n[k] = 0;
        e.art = 'F';
        e.cb = (u16)(k + 4);
    }
    return a;
}
static int ruf(struct lauf *l, UINT m, LPARAM p) { return l->b->fn ? l->b->fn(l->h, m, p, l->b->lp) : 0; }

static void gewaehlt(struct lauf *l, const ID *id)
{
    char p[MAX_PATH];
    l->wahl = id;
    if (!id)
        return;
    EnableWindow(GetDlgItem(l->h, IDOK), !(l->b->fl & F_NURORDNER) || SHGetPathFromIDListA(id, p));
    if (l->b->fl & F_FELD) {
        idname(letzter(id), p);
        SetDlgItemTextA(l->h, ID_FELD, p);
    }
    ruf(l, 2, (LPARAM)id);              /* BFFM_SELCHANGED                */
}
/* OK mit Eingabefeld: der Name gilt, wenn es ihn gibt */
static BOOL feld(struct lauf *l)
{
    char n[MAX_PATH], t[MAX_PATH], p[2 * MAX_PATH];
    ID *id;
    GetDlgItemTextA(l->h, ID_FELD, n, sizeof(n));
    if (l->wahl) {
        idname(letzter(l->wahl), t);
        if (!lstrcmpiA(n, t))
            return TRUE;                /* nichts eingetippt              */
    }
    p[0] = 0;
    if (n[0] && n[1] != ':' && n[0] != '\\' && l->wahl && SHGetPathFromIDListA(l->wahl, p) &&
        p[lstrlenA(p) - 1] != '\\')
        lstrcatA(p, "\\");
    lstrcatA(p, n);
    if (lstrlenA(p) < MAX_PATH && GetFileAttributesA(p) != 0xFFFFFFFFUL && (id = pfad_id(p)) != 0) {
        l->erg = id;
        return TRUE;
    }
    return ruf(l, 3, (LPARAM)n) == 0;   /* BFFM_VALIDATEFAILEDA: 0 = Dialog zu */
}
static INT_PTR CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM lp)
{
    struct lauf *l = (struct lauf *)GetWindowLongA(h, DWL_USER);
    const NM_TREEVIEWA *nt = (const NM_TREEVIEWA *)lp;
    ID *id;
    HTREEITEM k;
    SHFILEINFOA fi;
    switch (m) {
    case WM_INITDIALOG:
        l = (struct lauf *)lp;
        SetWindowLongA(h, DWL_USER, lp);
        l->h = h;
        l->baum = GetDlgItem(h, ID_BAUM);
        if (l->b->title)
            SetDlgItemTextA(h, ID_TITEL, l->b->title);
        if (!(l->b->fl & F_STATUS))
            ShowWindow(GetDlgItem(h, ID_STATUS), SW_HIDE);
        if (!(l->b->fl & F_FELD))
            ShowWindow(GetDlgItem(h, ID_FELD), SW_HIDE);
        SendMessageA(l->baum, TVM_SETIMAGELIST, TVSIL_NORMAL, SHGetFileInfoA("", 0x10, &fi, sizeof(fi), 0x4011));
        if ((id = idcat(l->b->root, 0, 0)) != 0) {
            l->wo = TVI_ROOT;
            neu(l, id);
            k = ITEM(l, TVGN_ROOT, 0);
            SendMessageA(l->baum, TVM_EXPAND, TVE_EXPAND, (LPARAM)k);
            if (!l->b->root || !l->b->root->cb)         /* auch der Arbeitsplatz */
                SendMessageA(l->baum, TVM_EXPAND, TVE_EXPAND, (LPARAM)ITEM(l, TVGN_CHILD, k));
            SendMessageA(l->baum, TVM_SELECTITEM, TVGN_CARET, (LPARAM)k);
            gewaehlt(l, id_von(l, k));
        }
        ruf(l, 1, 0);                   /* BFFM_INITIALIZED               */
        SetFocus(l->baum);
        return FALSE;
    case WM_NOTIFY:
        if (!l || nt->hdr.idFrom != ID_BAUM)
            return FALSE;
        if (nt->hdr.code == TVN_ITEMEXPANDINGA && nt->action & TVE_EXPAND)
            fuellen(l, nt->itemNew.hItem);
        else if (nt->hdr.code == TVN_SELCHANGEDA)
            gewaehlt(l, (const ID *)nt->itemNew.lParam);
        else if (nt->hdr.code == TVN_DELETEITEMA) {
            if ((const ID *)nt->itemOld.lParam == l->wahl)
                l->wahl = 0;
            HeapFree(GetProcessHeap(), 0, (void *)nt->itemOld.lParam);
        }
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) {
            if (l->b->fl & F_FELD && !feld(l))
                return TRUE;
            if (!l->erg && l->wahl)
                l->erg = idcat(l->wahl, 0, 0);
            EndDialog(h, 1);
        } else if (LOWORD(w) == IDCANCEL)
            EndDialog(h, 0);
        else if (LOWORD(w) == ID_FELD && HIWORD(w) == EN_CHANGE && GetFocus() == (HWND)lp)
            EnableWindow(GetDlgItem(h, IDOK), TRUE);
        return TRUE;
    case WM_USER + 100:                 /* BFFM_SETSTATUSTEXTA            */
        SetDlgItemTextA(h, ID_STATUS, (LPCSTR)lp);
        return TRUE;
    case WM_USER + 101:                 /* BFFM_ENABLEOK                  */
        EnableWindow(GetDlgItem(h, IDOK), lp != 0);
        return TRUE;
    case WM_USER + 102:                 /* BFFM_SETSELECTIONA             */
        id = w ? pfad_id((const char *)lp) : idcat((const ID *)lp, 0, 0);
        if (id) {
            hin(l, id);
            HeapFree(GetProcessHeap(), 0, id);
        }
        return TRUE;
    }
    return FALSE;
}
static u16 *str(u16 *q, const char *s)
{
    do
        *q++ = (u8)*s;
    while (*s++);
    return q;
}
static u16 *teil(u16 *q, u32 st, u32 ex, int x, int y, int cx, int cy, int id, const char *cls, const char *s)
{
    q = (u16 *)(((u32)q + 3) & ~3UL);
    *(u32 *)q = st | WS_CHILD | WS_VISIBLE;
    *(u32 *)(q + 2) = ex;
    q[4] = (u16)x; q[5] = (u16)y; q[6] = (u16)cx; q[7] = (u16)cy; q[8] = (u16)id;
    q = str(str(q + 9, cls), s);
    *q++ = 0;
    return q;
}
OL void *WINAPI SHBrowseForFolderA(struct browse *b)
{
    u32 buf[160];
    u16 *q = (u16 *)buf;
    struct lauf l;
    HMODULE cc = LoadLibraryA("COMCTL32.DLL");
    FARPROC init = cc ? GetProcAddress(cc, "InitCommonControls") : 0;
    BOOL d = de();
    int k = 0;
    u32 i;
    if (!b || !init)
        return 0;
    ((void (WINAPI *)(void))init)();
    for (i = 0; i < sizeof(buf) / 4; i++)
        buf[i] = 0;
    l.b = b;
    l.wahl = 0;
    l.erg = 0;
    l.h = l.baum = 0;
    l.wo = l.ganz = 0;
    *(u32 *)q = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT | DS_3DLOOK | DS_CENTER;
    q[4] = 7;
    q[7] = 212; q[8] = 188;
    q = str(q + 11, d ? "Ordner suchen" : "Browse for Folder");
    *q++ = 8;
    q = str(q, "MS Sans Serif");
    if (b->fl & F_FELD)
        k = 16;
    q = teil(q, SS_LEFT | SS_NOPREFIX, 0, 7, 7, 198, 18, ID_TITEL, "STATIC", "");
    q = teil(q, SS_LEFT | SS_NOPREFIX, 0, 7, 27, 198, 9, ID_STATUS, "STATIC", "");
    q = teil(q, ES_AUTOHSCROLL | WS_TABSTOP | WS_BORDER, 0, 7, 38, 198, 12, ID_FELD, "EDIT", "");
    q = teil(q, TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP,
             0, 7, 38 + k, 198, 124 - k, ID_BAUM, "SysTreeView32", "");
    q = teil(q, BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 101, 168, 50, 14, IDOK, "BUTTON", "OK");
    teil(q, BS_PUSHBUTTON | WS_TABSTOP, 0, 155, 168, 50, 14, IDCANCEL, "BUTTON", d ? "Abbrechen" : "Cancel");
    if (DialogBoxIndirectParamA(GetModuleHandleA(0), (LPCDLGTEMPLATEA)buf, b->own, proc, (LPARAM)&l) != 1 || !l.erg) {
        if (l.erg)
            HeapFree(GetProcessHeap(), 0, l.erg);
        return 0;
    }
    if (b->name)
        idname(letzter(l.erg), b->name);
    b->img = bild(l.erg, 0);
    return l.erg;
}
