/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ctl_cur.c - Bereich "Cursor", per #include in task_ctldesk.c (25.12.2026,
 * docs/GUI-NATIV.md "Ausbau 6.8"): Mauszeiger der Oberflaeche. Vier
 * eingebaute Schemata (WIN.INI [Cursors] Scheme=: Bit 0 schwarz, Bit 1
 * gross), dazu je Zeiger eine eigene .CUR-Datei; die Namen der Schluessel
 * sind die von NT. Jede Wahl gilt gleich, "Abbrechen" stellt den alten
 * Stand wieder her. Zeichnen und Laden: gui/cursor.c.
 */
#define NCUR 10
static const char *const cu_name[NCUR] = {
    "Pfeil", "Text", "Warten", "Kreuz", "Pfeil nach oben", "Verschieben",
    "Gr\xF6\xDF" "e diagonal 1", "Gr\xF6\xDF" "e diagonal 2", "Gr\xF6\xDF" "e waagerecht",
    "Gr\xF6\xDF" "e senkrecht" };
static const char *const cu_key[NCUR] = {
    "Arrow", "IBeam", "Wait", "Crosshair", "UpArrow", "SizeAll",
    "SizeNWSE", "SizeNESW", "SizeWE", "SizeNS" };
static const WORD cu_id[NCUR] = { 32512, 32513, 32514, 32515, 32516, 32640,
                                  32642, 32643, 32644, 32645 };
static const char *const cu_sch[4] = { "Wei\xDF (Vorgabe)\0", "Schwarz", "Wei\xDF, gro\xDF",
                                       "Schwarz, gro\xDF" };
static char cu_old[NCUR][100];
static short cu_osch, cu_i;

/* Bild des Zeigers, dahinter hell und dunkel wie auf dem Bildschirm */
static long cur_bild(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT c;
    HDC dc;
    if (m != WM_PAINT)
        return GuiDefWindowProc(h, m, wp, lp);
    dc = GuiBeginPaint(h, &ps);
    GuiGetClientRect(h, &c);
    fill(dc, 0, 0, c.right / 2, c.bottom, GuiGetSysColor(COLOR_WINDOW));
    fill(dc, c.right / 2, 0, c.right, c.bottom, GuiGetSysColor(1));
    GuiDrawIcon(dc, (c.right / 2 - 32) / 2, (c.bottom - 32) / 2, GuiLoadCursor(cu_id[cu_i]));
    GuiDrawIcon(dc, c.right / 2 + (c.right / 2 - 32) / 2, (c.bottom - 32) / 2,
                GuiLoadCursor(cu_id[cu_i]));
    GuiEndPaint(h, &ps);
    return 0;
}
static void cur_show(HWND h)
{
    GuiGetProfile("WIN.INI", "Cursors", cu_key[cu_i], "", line, 100);
    GuiSetDlgItemText(h, 13, line[0] ? line : "(eingebaut)");
    GuiEnableWindow(GuiGetDlgItem(h, 15), line[0] != 0);
    GuiInvalidateRect(GuiGetDlgItem(h, 12), 0, 0);
}
static void cur_neu(HWND h)             /* GUI liest die WIN.INI neu      */
{
    GuiSysParam(SPI_SETCURSORS, 0, 0, 0, 0);
    cur_show(h);
}
static void cur_scheme(short n)
{
    num(tmp, n);
    GuiWriteProfile("WIN.INI", "Cursors", "Scheme", tmp);
}
/* taugt die Datei? Zeiger (Art 2), einfarbig, hoechstens 64 Punkte - wie
   cu_file in gui/cursor.c */
static short cur_gut(const char *name)
{
    static BYTE b[134];
    WORD f, n, i;
    unsigned long at;
    short ok = 0;
    GuiAnsiToOem(name, tmp);
    f = DosOpen(tmp);
    if (FAPI_FAILED(f))
        return 0;
    n = DosRead(f, b, sizeof(b));
    if (!FAPI_FAILED(n) && n >= 22 && !*(WORD *)b && *(WORD *)(b + 2) == 2) {
        n = (n - 6) / 16;
        if (*(WORD *)(b + 4) < n)
            n = *(WORD *)(b + 4);
        for (i = 0; i < n && b[6 + i * 16] != 32; i++)
            ;
        if (i == n)
            i = 0;
        at = *(unsigned long *)(b + 6 + i * 16 + 12);
        if (n && !FAPI_FAILED(DosSeek(f, &at)) && DosRead(f, b, 40) == 40)
            ok = b[0] == 40 && *(WORD *)(b + 14) == 1 && *(WORD *)(b + 4) <= 64 &&
                 *(WORD *)(b + 8) <= 128;
    }
    DosClose(f);
    return ok;
}

static long d_cur(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    if (m == WM_INITDIALOG) {
        center(h);
        for (i = 0; i < 4; i++)
            cb_add(h, 10, cu_sch[i]);
        cb_set(h, 10, cu_osch);
        for (i = 0; i < NCUR; i++)
            lb_add(h, 11, cu_name[i]);
        GuiSendDlgItemMessage(h, 11, LB_SETCURSEL, 0, 0);
        cur_show(h);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (wp == 10 && HIWORD(lp) == CBN_SELCHANGE) {
        cur_scheme(cb_cur(h, 10));
        cur_neu(h);
        return 1;
    }
    if (wp == 11 && HIWORD(lp) == LBN_SELCHANGE) {
        if ((i = lb_cur(h, 11)) >= 0) {
            cu_i = i;
            cur_show(h);
        }
        return 1;
    }
    switch (wp) {
    case 14:                                    /* Durchsuchen...         */
        line[0] = 0;
        if (GuiFileDialog(h, 0, "Mauszeiger", "Zeiger (*.CUR)|*.CUR|Alle (*.*)|*.*", line, 99) &&
            line[0]) {
            if (!cur_gut(line)) {
                GuiMessageBox(h, "Das ist kein einfarbiger Mauszeiger (.CUR).", "Cursor",
                              MB_OK | MB_ICONEXCLAMATION);
                return 1;
            }
            GuiWriteProfile("WIN.INI", "Cursors", cu_key[cu_i], line);
            cur_neu(h);
        }
        return 1;
    case 15:                                    /* wieder der eingebaute  */
        GuiWriteProfile("WIN.INI", "Cursors", cu_key[cu_i], 0);
        cur_neu(h);
        GuiSetFocus(GuiGetDlgItem(h, 11));
        return 1;
    case IDCANCEL:
        cur_scheme(cu_osch);
        for (i = 0; i < NCUR; i++)
            GuiWriteProfile("WIN.INI", "Cursors", cu_key[i], cu_old[i][0] ? cu_old[i] : 0);
        cur_neu(h);
        /* weiter */
    case IDOK:
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void a_cur(void)
{
    struct dlgb d;
    short i;
    cu_osch = GuiGetProfileInt("WIN.INI", "Cursors", "Scheme", 0) & 3;
    for (i = 0; i < NCUR; i++)
        GuiGetProfile("WIN.INI", "Cursors", cu_key[i], "", cu_old[i], sizeof(cu_old[0]));
    GuiRegisterClass("CpCursor", cur_bild, 0, 0, 0, 0);
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 40, 20, 236, 152,
             "Cursor");
    LBL(8, 10, 40, "&Schema:");
    DlgItem(&d, 50, 8, 106, 60, 10, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    LBL(8, 28, 100, "&Mauszeiger:");
    DlgItem(&d, 8, 39, 106, 84, 11, LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP,
            "LISTBOX", "");
    DlgItem(&d, 122, 39, 106, 30, 12, WS_BORDER, "CpCursor", "");
    DlgItem(&d, 122, 73, 106, 20, 13, SS_LEFT, "STATIC", "");
    DlgItem(&d, 122, 97, 62, 14, 14, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Durchsuchen...");
    DlgItem(&d, 188, 97, 40, 14, 15, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Vorgabe");
    okcancel(&d, 130, 236);
    GuiDialogBox(tpl, d.n, 0, d_cur, 0);
}
