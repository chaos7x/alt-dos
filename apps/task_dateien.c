/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DATEIEN - Dateiverwaltung der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf: Laufwerk waehlen, links die Ordner des aktuellen
 * Verzeichnisses, rechts die Dateien mit Groesse und Datum. Oeffnen
 * (Programme starten, Texte in NOTIZEN), Kopieren, Verschieben,
 * Umbenennen, Loeschen (auch ganze Baeume), Ordner anlegen. Lange Namen
 * (FX_FLAG_LONGNAMES); Namen kommen OEM vom FAPI und werden fuer die
 * Anzeige nach ANSI umgerechnet. FX-Prozess neben GUI.EXE.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"

#define NENT    700
#define POOL    16000

#define ID_LW       10
#define ID_PFAD     11
#define ID_ORDNER   12
#define ID_DATEIEN  13
#define ID_STATUS   14
#define ID_OEFFNEN  100
#define ID_KOPIEREN 101
#define ID_VERSCH   102
#define ID_UMBEN    103
#define ID_LOESCHEN 104
#define ID_NEUORD   105
#define ID_ENDE     106
#define ID_AKTUELL  110
#define ID_INFO     120

struct ent { WORD off; BYTE attr; DWORD size; WORD date, time; };
static struct ent de[NENT];             /* Ordner zuerst, dann Dateien  */
static char pool[POOL];
static WORD npool, nent, ndir;
static char cwd[FAPI_PATHLEN];          /* OEM                         */
static char path[FAPI_PATHLEN], path2[FAPI_PATHLEN], line[300], an[300];
static HWND hmain, hlw, hpfad, hord, hdat, hstat;
static struct fapi_dirent e;
static struct fapi_finfo fi;
static WORD op_err;
static short drv[26], ndrv;

#define NAME(i) (pool + de[i].off)

/* ---- Hilfen ------------------------------------------------------------ */
static int cmpe(WORD a, WORD b)
{
    const char *x = NAME(a), *y = NAME(b);
    while (*x && up(*x) == up(*y))
        x++, y++;
    return (int)(BYTE)up(*x) - (int)(BYTE)up(*y);
}
static void swap(WORD a, WORD b)
{
    struct ent t;
    BYTE *p = (BYTE *)&de[a], *q = (BYTE *)&de[b], *r = (BYTE *)&t;
    WORD i;
    for (i = 0; i < sizeof(t); i++) r[i] = p[i];
    for (i = 0; i < sizeof(t); i++) p[i] = q[i];
    for (i = 0; i < sizeof(t); i++) q[i] = r[i];
}
static void sort(WORD lo, WORD n)       /* Shellsort ab lo, n Eintraege */
{
    WORD gap, i, j;
    for (gap = n / 2; gap; gap /= 2)
        for (i = gap; i < n; i++)
            for (j = i; j >= gap && cmpe(lo + j - gap, lo + j) > 0; j -= gap)
                swap(lo + j - gap, lo + j);
}

/* Zahl mit Punkten (deutsch), ohne 32-Bit-Division */
static void fmtnum(char *d, DWORD v)
{
    static const DWORD p10[] = { 1000000000UL, 100000000UL, 10000000UL, 1000000UL,
                                 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    short i, any = 0, k = 0;
    for (i = 0; i < 10; i++) {
        char c = '0';
        while (v >= p10[i]) { v -= p10[i]; c++; }
        if (c != '0' || any || i == 9) {
            if (any && (10 - i) % 3 == 0)
                d[k++] = '.';
            d[k++] = c;
            any = 1;
        }
    }
    d[k] = 0;
}
static void two(char *d, WORD v)
{
    d[0] = (char)('0' + v / 10 % 10);
    d[1] = (char)('0' + v % 10);
}

static void status(void)
{
    static DWORD fr[2];
    DWORD sum = 0;
    WORD i, nf = nent - ndir;
    for (i = ndir; i < nent; i++)
        sum += de[i].size;
    fmtnum(line, nf);
    scat(line, nf == 1 ? " Datei, " : " Dateien, ", sizeof(line));
    fmtnum(line + slen(line), (sum + 1023) >> 10);
    scat(line, " KB", sizeof(line));
    if (!FAPI_FAILED(DosFreeSpaceKB(up(cwd[0]) - 'A', fr))) {
        scat(line, "   \xB7   frei: ", sizeof(line));
        fmtnum(line + slen(line), fr[1]);
        scat(line, " KB", sizeof(line));
    }
    GuiSetWindowText(hstat, line);
}

/* ---- Verzeichnis lesen und zeigen ---------------------------------------- */
static int add(WORD i)
{
    WORD n = slen(e.name) + 1;
    if (nent >= NENT || npool + n > POOL)
        return 0;
    de[i].off = npool;
    scopy(pool + npool, e.name, n);
    npool += n;
    de[i].attr = e.attr;
    de[i].size = e.size;
    de[i].date = e.date;
    de[i].time = e.time;
    return 1;
}

static void fill(void)
{
    WORD i, k;
    short sel = (short)GuiSendMessage(hdat, LB_GETCURSEL, 0, 0);
    GuiSendMessage(hord, LB_RESETCONTENT, 0, 0);
    GuiSendMessage(hdat, LB_RESETCONTENT, 0, 0);
    if (slen(cwd) > 3)
        GuiSendMessageStr(hord, LB_ADDSTRING, 0, "[..]");
    for (i = 0; i < ndir; i++) {
        line[0] = '[';
        GuiOemToAnsi(NAME(i), line + 1);
        scat(line, "]", sizeof(line));
        GuiSendMessageStr(hord, LB_ADDSTRING, 0, line);
    }
    for (i = ndir; i < nent; i++) {
        /* Name 22 Stellen, Groesse 11, Datum, Zeit (feste Schrift) */
        GuiOemToAnsi(NAME(i), an);
        k = slen(an);
        if (k > 22) {
            an[21] = '\xBB';
            an[22] = 0;
            k = 22;
        }
        scopy(line, an, sizeof(line));
        while (k < 22) line[k++] = ' ';
        fmtnum(an, de[i].size);
        while (k < 22 + 11 - (short)slen(an)) line[k++] = ' ';
        line[k] = 0;
        scat(line, an, sizeof(line));
        k = slen(line);
        line[k++] = ' '; line[k++] = ' ';
        two(line + k, de[i].date & 31); k += 2; line[k++] = '.';
        two(line + k, de[i].date >> 5 & 15); k += 2; line[k++] = '.';
        two(line + k, (1980 + (de[i].date >> 9)) / 100); k += 2;
        two(line + k, (1980 + (de[i].date >> 9)) % 100); k += 2;
        line[k++] = ' ';
        two(line + k, de[i].time >> 11); k += 2; line[k++] = ':';
        two(line + k, de[i].time >> 5 & 63); k += 2;
        line[k] = 0;
        GuiSendMessageStr(hdat, LB_ADDSTRING, 0, line);
    }
    GuiSendMessage(hdat, LB_SETCURSEL, sel >= 0 && sel < (short)(nent - ndir) ? sel : 0, 0);
    GuiSendMessage(hord, LB_SETCURSEL, 0, 0);
    GuiOemToAnsi(cwd, line);
    GuiSetWindowText(hpfad, line);
    status();
}

static void read_dir(void)
{
    WORD n, i, nd = 0;
    DosQCurDir(cwd);
    nent = npool = 0;
    /* Ordner und Dateien getrennt sammeln: erst zaehlen geht nicht billig,
       also Ordner vorn einsortieren, Dateien hinten anhaengen */
    for (n = 0; nent < NENT; n++) {
        if (FAPI_FAILED(DosFindEntry(&e, n, 0)))
            break;
        if (e.attr & 0x06)                      /* versteckt, System    */
            continue;
        if (e.name[0] == '.' && (!e.name[1] || (e.name[1] == '.' && !e.name[2])))
            continue;
        if (e.attr & 0x10) {
            for (i = nent; i > nd; i--)          /* Platz vorn schaffen   */
                swap(i, i - 1);
            if (!add(nd)) {
                for (i = nd; i < nent; i++)      /* zurueck               */
                    swap(i, i + 1);
                break;
            }
            nd++;
        } else if (!add(nent))
            break;
        nent++;
    }
    ndir = nd;
    sort(0, ndir);
    sort(ndir, nent - ndir);
    fill();
}

static void set_drive(short d)
{
    if (FAPI_FAILED(DosSelectDisk(d))) {
        short k, c = DosQCurDisk();
        GuiMessageBox(hmain, "Laufwerk nicht bereit.", "Dateien", MB_OK | MB_ICONEXCLAMATION);
        for (k = 0; k < ndrv; k++)              /* Auswahl zurueck       */
            if (drv[k] == c)
                GuiSendMessage(hlw, CB_SETCURSEL, k, 0);
        return;
    }
    read_dir();
}

static void drives(void)
{
    static struct fapi_fsinfo fs;
    short d, cur = DosQCurDisk(), k = 0;
    char s[4];
    ndrv = 0;
    for (d = 0; d < 26; d++) {
        if (FAPI_FAILED(DosQFSInfo(d, &fs)))
            continue;
        drv[ndrv++] = d;
        s[0] = (char)('A' + d); s[1] = ':'; s[2] = 0;
        GuiSendMessageStr(hlw, CB_ADDSTRING, 0, s);
        if (d == cur)
            k = ndrv - 1;
    }
    GuiSendMessage(hlw, CB_SETCURSEL, k, 0);
}

/* ---- Auswahl ------------------------------------------------------------- */
/* -> Index in de[] der Auswahl (Fokus-Liste), -1 keine; dir: [..] = -2 */
static short selected(void)
{
    HWND f = GuiGetFocus();
    short s;
    if (f == hord) {
        s = (short)GuiSendMessage(hord, LB_GETCURSEL, 0, 0);
        if (s < 0)
            return -1;
        if (slen(cwd) > 3) {
            if (s == 0)
                return -2;
            s--;
        }
        return s < (short)ndir ? s : -1;
    }
    s = (short)GuiSendMessage(hdat, LB_GETCURSEL, 0, 0);
    return s < 0 ? -1 : (short)(ndir + s);
}

static void full(char *d, WORD i)
{
    join(d, cwd, NAME(i), FAPI_PATHLEN);
}

static short ext_is(const char *n, const char *list)
{
    const char *x = n + slen(n);
    while (x > n && x[-1] != '.' && x[-1] != '\\')
        x--;
    if (x == n || x[-1] != '.')
        return 0;
    while (*list) {
        const char *a = x, *b = list;
        while (*a && *b && *b != ' ' && up(*a) == *b)
            a++, b++;
        if (!*a && (!*b || *b == ' '))
            return 1;
        while (*list && *list != ' ')
            list++;
        while (*list == ' ')
            list++;
    }
    return 0;
}

static void open_sel(void)
{
    short i = selected();
    if (i == -2) {
        DosChDir("..");
        read_dir();
        return;
    }
    if (i < 0)
        return;
    if (de[i].attr & 0x10) {
        DosChDir(NAME(i));
        read_dir();
        GuiSendMessage(hord, LB_SETCURSEL, 0, 0);
        return;
    }
    full(path, i);
    if (ext_is(path, "EXE COM BAT CMD"))
        scopy(line, path, sizeof(line));
    else if (ext_is(path, "TXT INI CFG LOG MAC C H ASM INC BAS PAS MD LST ME DOC SYS")) {
        scopy(line, "NOTIZEN.EXE ", sizeof(line));
        scat(line, path, sizeof(line));
    } else {
        GuiMessageBox(hmain, "F\xFCr diese Dateiart ist kein Programm zugeordnet.",
                      "Dateien", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (ext_is(path, "CMD")) {
        scopy(path2, "CMD.EXE /C ", sizeof(path2));
        scat(path2, line, sizeof(path2));
        scopy(line, path2, sizeof(line));
    }
    GuiOemToAnsi(line, an);
    if (GuiWinExec(an, SW_SHOWNORMAL) < 32)
        GuiMessageBox(hmain, "Das Programm lie\xDF sich nicht starten.", "Dateien",
                      MB_OK | MB_ICONEXCLAMATION);
}

/* ---- Baeume kopieren, loeschen (walk_tree) ------------------------------- */
static char dst_root[FAPI_PATHLEN];
static WORD src_len;

static void dst_of(const char *src, char *o)
{
    scopy(o, dst_root, FAPI_PATHLEN);
    if (src[src_len]) {
        if (slen(o) > 3)
            scat(o, "\\", FAPI_PATHLEN);
        scat(o, src + src_len + (src[src_len] == '\\'), FAPI_PATHLEN);
    }
}
static int copy_visit(char *p, struct fapi_dirent *x, int what, int depth)
{
    (void)x; (void)depth;
    if (what == WT_LEAVE)
        return 0;
    dst_of(p, path2);
    if (what == WT_DIR) {
        DosMkDir(path2);
        return WT_DESCEND;
    }
    if (copy_file(p, path2))
        op_err++;
    return 0;
}
static int del_visit(char *p, struct fapi_dirent *x, int what, int depth)
{
    (void)depth;
    if (what == WT_DIR)
        return WT_DESCEND;
    if (what == WT_FILE) {
        if (x->attr & 0x07) {
            fi.mask = 1;
            fi.attr = 0;
            DosSetFInfo(p, &fi);
        }
        if (FAPI_FAILED(DosDelete(p))) {
            op_err++;
            return 0;
        }
        return WT_REMOVED;
    }
    if (FAPI_FAILED(DosRmDir(p))) {
        op_err++;
        return 0;
    }
    return WT_REMOVED;
}
static void copy_tree(const char *src, int isdir, const char *dst)
{
    static char sp[FAPI_PATHLEN];
    if (!isdir) {
        if (copy_file(src, dst))
            op_err++;
        return;
    }
    scopy(sp, src, sizeof(sp));
    src_len = slen(sp);
    scopy(dst_root, dst, sizeof(dst_root));
    DosMkDir(dst);
    walk_tree(sp, copy_visit);
}
static void remove_tree(const char *src, int isdir)
{
    static char sp[FAPI_PATHLEN];
    if (!isdir) {
        if (FAPI_FAILED(DosDelete(src)))
            op_err++;
        return;
    }
    scopy(sp, src, sizeof(sp));
    walk_tree(sp, del_visit);
}

static void busy(int on)
{
    GuiSetCursor(GuiLoadCursor(on ? IDC_WAIT : IDC_ARROW));
    GuiFlush();
}

static void report(const char *what)
{
    if (op_err) {
        scopy(line, what, sizeof(line));
        scat(line, ": ", sizeof(line));
        fmtnum(line + slen(line), op_err);
        scat(line, " Fehler.", sizeof(line));
        GuiMessageBox(hmain, line, "Dateien", MB_OK | MB_ICONEXCLAMATION);
    }
}

/* Kopieren/Verschieben: Ziel abfragen (Verzeichnis oder neuer Name) */
static void copy_move(int move)
{
    short i = selected();
    int isdir;
    if (i < 0)
        return;
    isdir = (de[i].attr & 0x10) != 0;
    GuiOemToAnsi(cwd, an);
    if (!GuiInputBox(hmain, move ? "Verschieben" : "Kopieren",
                     move ? "Verschieben nach:" : "Kopieren nach:", an, 200) || !an[0])
        return;
    GuiAnsiToOem(an, line);
    if (abs_path(line, path2)) {
        GuiMessageBox(hmain, "Ung\xFCltiges Ziel.", "Dateien", MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    if (is_dir(path2))                          /* ins Verzeichnis       */
        join(path2, path2, NAME(i), sizeof(path2));
    full(path, i);
    {
        WORD k = 0;
        while (path[k] && up(path[k]) == up(path2[k]))
            k++;
        if (!path[k] && !path2[k])
            return;                             /* auf sich selbst       */
    }
    op_err = 0;
    busy(1);
    if (move && up(path[0]) == up(path2[0]) && !FAPI_FAILED(DosMove(path, path2)))
        ;                                       /* gleiches Laufwerk     */
    else {
        copy_tree(path, isdir, path2);
        if (move && !op_err)
            remove_tree(path, isdir);
    }
    busy(0);
    read_dir();
    report(move ? "Verschieben" : "Kopieren");
}

static void rename_sel(void)
{
    short i = selected();
    if (i < 0)
        return;
    GuiOemToAnsi(NAME(i), an);
    if (!GuiInputBox(hmain, "Umbenennen", "Neuer Name:", an, 200) || !an[0])
        return;
    GuiAnsiToOem(an, line);
    full(path, i);
    join(path2, cwd, line, sizeof(path2));
    if (FAPI_FAILED(DosMove(path, path2)))
        GuiMessageBox(hmain, "Umbenennen nicht m\xF6glich.", "Dateien", MB_OK | MB_ICONEXCLAMATION);
    read_dir();
}

static void delete_sel(void)
{
    short i = selected();
    int isdir;
    if (i < 0)
        return;
    isdir = (de[i].attr & 0x10) != 0;
    GuiOemToAnsi(NAME(i), an);
    scopy(line, isdir ? "Ordner \"" : "Datei \"", sizeof(line));
    scat(line, an, sizeof(line));
    scat(line, isdir ? "\" mit allem Inhalt l\xF6schen?" : "\" l\xF6schen?", sizeof(line));
    if (GuiMessageBox(hmain, line, "L\xF6schen", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    full(path, i);
    op_err = 0;
    busy(1);
    remove_tree(path, isdir);
    busy(0);
    read_dir();
    report("L\xF6schen");
}

static void mkdir_(void)
{
    an[0] = 0;
    if (!GuiInputBox(hmain, "Ordner anlegen", "Name des neuen Ordners:", an, 200) || !an[0])
        return;
    GuiAnsiToOem(an, line);
    join(path, cwd, line, sizeof(path));
    if (FAPI_FAILED(DosMkDir(path)))
        GuiMessageBox(hmain, "Der Ordner lie\xDF sich nicht anlegen.", "Dateien",
                      MB_OK | MB_ICONEXCLAMATION);
    read_dir();
}

/* ---- Fenster ------------------------------------------------------------- */
static void layout(HWND h)
{
    RECT r;
    short lw;
    GuiGetClientRect(h, &r);
    lw = r.right / 4;
    if (lw > 150) lw = 150;
    GuiMoveWindow(hlw, 6, 6, 70, 160, 1);
    GuiMoveWindow(hpfad, 86, 10, r.right - 92, 18, 1);
    GuiMoveWindow(hord, 6, 34, lw, r.bottom - 62, 1);
    GuiMoveWindow(hdat, lw + 12, 34, r.right - lw - 18, r.bottom - 62, 1);
    GuiMoveWindow(hstat, 6, r.bottom - 22, r.right - 12, 18, 1);
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    switch (m) {
    case WM_CREATE:
        hlw = GuiCreateWindow(0, "COMBOBOX", 0, WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                              CBS_DROPDOWNLIST | WS_VSCROLL, 6, 6, 70, 160, h, ID_LW, 0);
        hpfad = GuiCreateWindow(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_LEFT,
                                86, 10, 300, 18, h, ID_PFAD, 0);
        hord = GuiCreateWindow(0, "LISTBOX", 0, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER |
                               WS_VSCROLL | LBS_NOTIFY, 6, 34, 160, 200, h, ID_ORDNER, 0);
        hdat = GuiCreateWindow(0, "LISTBOX", 0, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER |
                               WS_VSCROLL | LBS_NOTIFY, 170, 34, 300, 200, h, ID_DATEIEN, 0);
        hstat = GuiCreateWindow(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_LEFT,
                                6, 240, 300, 18, h, ID_STATUS, 0);
        return 0;
    case WM_SIZE:
        layout(h);
        return 0;
    case WM_SETFOCUS:
        GuiSetFocus(hdat);
        return 0;
    case WM_COMMAND:
        switch (wp) {
        case ID_LW:
            if (HIWORD(lp) == CBN_SELCHANGE) {
                short k = (short)GuiSendMessage(hlw, CB_GETCURSEL, 0, 0);
                if (k >= 0 && k < ndrv)
                    set_drive(drv[k]);
            }
            return 0;
        case ID_ORDNER:
        case ID_DATEIEN:
            if (HIWORD(lp) == LBN_DBLCLK)
                open_sel();
            return 0;
        case IDOK:
        case ID_OEFFNEN: open_sel(); return 0;
        case ID_KOPIEREN: copy_move(0); return 0;
        case ID_VERSCH: copy_move(1); return 0;
        case ID_UMBEN: rename_sel(); return 0;
        case ID_LOESCHEN: delete_sel(); return 0;
        case ID_NEUORD: mkdir_(); return 0;
        case ID_AKTUELL: read_dir(); return 0;
        case ID_ENDE: GuiDestroyWindow(h); return 0;
        case ID_INFO:
            GuiMessageBox(h, "Dateien - Dateiverwaltung der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Doppelklick oder Eingabe \xF6" "ffnet, Tab wechselt\n"
                          "zwischen Ordnern und Dateien.", "Info",
                          MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        break;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HMENU mb, m1, m2, m3;
    MSG msg;
    static char args[FAPI_ARGLEN];
    char *a;
    if (!GuiInit("DATEIEN")) {
        puts("DATEIEN l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    DosGetArgs(args);
    a = skip(args);
    if (*a)                                     /* Verzeichnis als Argument */
        DosChDir(a);
    GuiRegisterClass("Dateien", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_OEFFNEN, "\xD6&ffnen\tEingabe");
    GuiAppendMenu(m1, MF_STRING, ID_KOPIEREN, "&Kopieren...");
    GuiAppendMenu(m1, MF_STRING, ID_VERSCH, "&Verschieben...");
    GuiAppendMenu(m1, MF_STRING, ID_UMBEN, "&Umbenennen...");
    GuiAppendMenu(m1, MF_STRING, ID_LOESCHEN, "&L\xF6schen...");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_NEUORD, "&Ordner anlegen...");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "&Beenden");
    m2 = GuiCreatePopupMenu();
    GuiAppendMenu(m2, MF_STRING, ID_AKTUELL, "&Aktualisieren");
    m3 = GuiCreatePopupMenu();
    GuiAppendMenu(m3, MF_STRING, ID_INFO, "&Info...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Datei");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Ansicht");
    GuiAppendMenu(mb, MF_POPUP, m3, "&Hilfe");
    hmain = GuiCreateWindow(0, "Dateien", "Dateien", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            10, 20, 620, 400, 0, mb, 0);
    drives();
    read_dir();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hdat);
    GuiSendMessage(hdat, LB_SETCURSEL, 0, 0);
    while (GuiGetMessage(&msg, 0, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_DELETE) {
            delete_sel();
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F5) {
            read_dir();
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB) {
            HWND f = GuiGetFocus();             /* Laufwerk, Ordner, Dateien */
            int back = GuiGetKeyState(VK_SHIFT) < 0;
            GuiSetFocus(f == hord ? (back ? hlw : hdat) : f == hdat ? (back ? hord : hlw)
                                  : (back ? hdat : hord));
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && GuiGetFocus() != hlw) {
            open_sel();
            continue;
        }
        GuiTranslateMessage(&msg);
        GuiDispatchMessage(&msg);
    }
    GuiTerm();
    DosExit(0);
}
