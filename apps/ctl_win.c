/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ctl_win.c - Bereiche der Systemsteuerung wie bei Windows 3.1, per
 * #include in task_control.c (23.12.2026, docs/GUI-NATIV.md):
 *   Farben             Schemata (eingebaut, CONTROL.INI [color schemes]),
 *                      jede Farbe einzeln, Vorschau, speichern/loeschen
 *   Desktop            Muster (mit Editor), Hintergrundbild, Bildschirm-
 *                      schoner, Blinkrate der Schreibmarke
 *   Laendereinstellungen  WIN.INI [intl] und COUNTRY= in der CONFIG.SYS
 *   Anschluesse        COM1-COM4 und weitere: WIN.INI [ports] und die Schnittstelle
 * Eigene Entwuerfe; nur die Schluessel in den INI-Dateien sind die von
 * Windows, damit Windows-Programme dieselben Einstellungen sehen.
 */

static long cb_add(HWND h, short id, const char *s)
{
    return GuiSendMessageStr(GuiGetDlgItem(h, id), CB_ADDSTRING, 0, s);
}
static short cb_cur(HWND h, short id)
{
    return (short)GuiSendDlgItemMessage(h, id, CB_GETCURSEL, 0, 0);
}
static void cb_set(HWND h, short id, short i)
{
    GuiSendDlgItemMessage(h, id, CB_SETCURSEL, (WORD)i, 0);
}
static void cb_text(HWND h, short id, short i, char *out)
{
    out[0] = 0;
    GuiSendMessageBuf(GuiGetDlgItem(h, id), CB_GETLBTEXT, i, out, 80, 1);
}
static short s_eq(const char *a, const char *b)
{
    while (*a && upc(*a) == upc(*b))
        a++, b++;
    return !*a && !*b;
}
#define LBL(x, y, w, t) DlgItem(&d, x, y, w, 10, 0xFFFF, SS_LEFT, "STATIC", t)

/* ---- Farben -------------------------------------------------------------- */
#define NCOL 21
static const char *const col_de[NCOL] = {
    "Bildlaufleiste", "Desktop", "Aktive Titelleiste", "Inaktive Titelleiste",
    "Men\xFC", "Fensterhintergrund", "Fensterrahmen", "Men\xFCtext", "Fenstertext",
    "Titeltext", "Aktiver Rand", "Inaktiver Rand", "Arbeitsbereich",
    "Hervorhebung", "Hervorgehobener Text", "Schaltfl\xE4" "che",
    "Schatten der Schaltfl\xE4" "che", "Gesperrter Text",
    "Text der Schaltfl\xE4" "che", "Inaktiver Titeltext", "Licht der Schaltfl\xE4" "che" };
/* Folge der Farben in CONTROL.INI [color schemes] (RRGGBB hexadezimal je
   BBGGRR ohne fuehrende Nullen, durch Kommas getrennt) */
static const BYTE sch_ord[NCOL] = {
    1, 12, 5, 8, 4, 7, 2, 3, 9, 10, 11, 6, 0, 15, 16, 18, 17, 13, 14, 19, 20 };
static DWORD cc[NCOL];                  /* in Arbeit                      */
static short c_el;                      /* gewaehlter Teil                */

static void sch_read(short i, const char *name)
{
    const char *s;
    short k;
    if (i < NSCH) {
        for (k = 0; k < NCOL; k++)
            cc[k] = sch[i][k];
        return;
    }
    GuiGetProfile("CONTROL.INI", "color schemes", name, "", line, sizeof(line));
    for (k = 0, s = line; k < NCOL && *s; k++) {
        DWORD v = 0;
        for (; *s && *s != ','; s++) {
            short c = upc(*s);
            if (c >= '0' && c <= '9')
                v = (v << 4) | (c - '0');
            else if (c >= 'A' && c <= 'F')
                v = (v << 4) | (c - 'A' + 10);
        }
        if (*s)
            s++;
        cc[sch_ord[k]] = v & 0xFFFFFFUL;
    }
}
static void sch_write(const char *name)
{
    static const char hx[] = "0123456789ABCDEF";
    char *p = line;
    short k, n;
    for (k = 0; k < NCOL; k++) {
        DWORD v = cc[sch_ord[k]];
        BYTE on = 0;
        if (k)
            *p++ = ',';
        for (n = 5; n >= 0; n--) {
            BYTE x = (BYTE)(v >> 20) & 15;
            v <<= 4;
            if (x || on || !n) {
                *p++ = hx[x];
                on = 1;
            }
        }
    }
    *p = 0;
    GuiWriteProfile("CONTROL.INI", "color schemes", name, line);
}
static void sch_list(HWND h)
{
    static char keys[1024];
    WORD o;
    short k;
    GuiSendDlgItemMessage(h, 11, CB_RESETCONTENT, 0, 0);
    for (k = 0; k < NSCH; k++)
        cb_add(h, 11, sch_name[k]);
    keys[0] = keys[1] = 0;
    GuiGetProfile("CONTROL.INI", "color schemes", 0, "", keys, sizeof(keys) - 1);
    for (o = 0; o < sizeof(keys) - 1 && keys[o]; o += slen(keys + o) + 1)
        cb_add(h, 11, keys + o);
}

/* Vorschau: zwei Fenster auf dem Desktop; Klick waehlt den Teil. Dieselbe
   Tabelle zum Malen und Treffen (Zehntel der Breite, Zwanzigstel der Hoehe) */
static const BYTE pv[][5] = {           /* l, t, r, b, Farbe              */
    { 0, 0, 80, 40, 1 },
    { 3, 2, 60, 20, 6 }, { 4, 3, 59, 19, 11 }, { 5, 4, 58, 8, 3 }, { 5, 8, 58, 18, 12 },
    { 10, 10, 77, 38, 6 }, { 11, 11, 76, 37, 10 }, { 12, 12, 75, 16, 2 },
    { 12, 16, 75, 20, 4 }, { 12, 20, 71, 36, 5 }, { 71, 20, 75, 36, 0 },
    { 15, 25, 52, 28, 13 },
    { 40, 30, 62, 35, 20 }, { 41, 31, 62, 35, 16 }, { 41, 31, 61, 34, 15 } };
static const struct { BYTE x, y, c; const char *t; } pt[] = {
    { 8, 4, 19, "Inaktiv" }, { 30, 12, 9, "Aktiv" }, { 14, 16, 7, "Men\xFC" },
    { 28, 16, 17, "Gesperrt" }, { 15, 21, 8, "Fenstertext" },
    { 16, 25, 14, "Hervorgehoben" }, { 47, 31, 18, "OK" } };
#define NPV (sizeof(pv) / sizeof(pv[0]))
#define NPT (sizeof(pt) / sizeof(pt[0]))

static long far_bild(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT c;
    HDC dc;
    short i, x, y;
    if (m == WM_ERASEBKGND)
        return 1;
    if (m != WM_PAINT && m != WM_LBUTTONDOWN)
        return GuiDefWindowProc(h, m, wp, lp);
    GuiGetClientRect(h, &c);
    if (m == WM_LBUTTONDOWN) {
        x = (short)muldiv(LOWORD(lp), 80, c.right);
        y = (short)muldiv(HIWORD(lp), 40, c.bottom);
        for (i = 0; i < NPT; i++)               /* Text vor Flaeche       */
            if (x >= pt[i].x && x < pt[i].x + slen(pt[i].t) * 2 - 1 &&
                y >= pt[i].y && y < pt[i].y + 4) {
                GuiSendMessage(GuiGetParent(h), WM_USER, pt[i].c, 0);
                return 0;
            }
        for (i = NPV - 1; i >= 0; i--)
            if (x >= pv[i][0] && x < pv[i][2] && y >= pv[i][1] && y < pv[i][3])
                break;
        GuiSendMessage(GuiGetParent(h), WM_USER, i < 0 ? 1 : pv[i][4], 0);
        return 0;
    }
    dc = GuiBeginPaint(h, &ps);
    for (i = 0; i < NPV; i++)
        fill(dc, (short)muldiv(pv[i][0], c.right, 80), (short)muldiv(pv[i][1], c.bottom, 40),
             (short)muldiv(pv[i][2], c.right, 80), (short)muldiv(pv[i][3], c.bottom, 40),
             cc[pv[i][4]]);
    GuiSetBkMode(dc, TRANSPARENT);
    for (i = 0; i < NPT; i++) {
        GuiSetTextColor(dc, cc[pt[i].c]);
        GuiTextOut(dc, (short)muldiv(pt[i].x, c.right, 80),
                   (short)muldiv(pt[i].y, c.bottom, 40), pt[i].t, slen(pt[i].t));
    }
    GuiEndPaint(h, &ps);
    return 0;
}
/* 16 Grundfarben, 8 x 2; Klick waehlt */
static long far_wahl(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT c;
    HDC dc;
    short i, x, y;
    if (m == WM_LBUTTONDOWN) {
        GuiGetClientRect(h, &c);
        i = (short)muldiv(LOWORD(lp), 8, c.right) +
            ((short)HIWORD(lp) >= c.bottom / 2 ? 8 : 0);
        GuiSendMessage(GuiGetParent(h), WM_USER + 1, i, 0);
        return 0;
    }
    if (m != WM_PAINT)
        return GuiDefWindowProc(h, m, wp, lp);
    dc = GuiBeginPaint(h, &ps);
    GuiGetClientRect(h, &c);
    for (i = 0; i < 16; i++) {
        x = (i & 7) * (c.right / 8);
        y = (i >> 3) * (c.bottom / 2);
        fill(dc, x + 1, y + 1, x + c.right / 8 - 1, y + c.bottom / 2 - 1, 0);
        fill(dc, x + 2, y + 2, x + c.right / 8 - 2, y + c.bottom / 2 - 2, vga16[i]);
    }
    GuiEndPaint(h, &ps);
    return 0;
}
static void col_show(HWND h, short regler)
{
    short k;
    for (k = 0; k < 3; k++) {
        WORD v = (WORD)(cc[c_el] >> (k * 8)) & 255;
        if (regler)
            GuiSetScrollPos(GuiGetDlgItem(h, 17 + k), SB_CTL, v, 1);
        num(tmp, v);
        GuiSetDlgItemText(h, 21 + k, tmp);
    }
    if (cb_cur(h, 15) != c_el)
        cb_set(h, 15, c_el);
    GuiInvalidateRect(GuiGetDlgItem(h, 14), 0, 0);
}
static void sch_none(HWND h)                    /* kein Schema gewaehlt   */
{
    cb_set(h, 11, -1);
    GuiEnableWindow(GuiGetDlgItem(h, 13), 0);
}
static long d_farben(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i, k;
    switch (m) {
    case WM_INITDIALOG:
        sch_list(h);
        cb_set(h, 11, cur_sch);
        for (i = 0; i < NCOL; i++)
            cb_add(h, 15, col_de[i]);
        for (k = 0; k < 3; k++)
            sb_init(h, 17 + k, 0, 255, 0);
        col_show(h, 1);
        GuiEnableWindow(GuiGetDlgItem(h, 13), 0);
        return 1;
    case WM_USER:                               /* Teil in der Vorschau   */
        c_el = wp;
        col_show(h, 1);
        return 1;
    case WM_USER + 1:                           /* Grundfarbe             */
        cc[c_el] = vga16[wp & 15];
        col_show(h, 1);
        sch_none(h);
        return 1;
    case WM_HSCROLL:
        for (k = 0; k < 3 && HIWORD(lp) != GuiGetDlgItem(h, 17 + k); k++)
            ;
        if (k < 3 && (i = sb_move(h, wp, lp, 0, 255, 16)) >= 0) {
            cc[c_el] = (cc[c_el] & ~(0xFFUL << (k * 8))) | ((DWORD)i << (k * 8));
            col_show(h, 0);
            sch_none(h);
        }
        return 1;
    case WM_COMMAND:
        break;
    default:
        return 0;
    }
    if (wp == 11 && HIWORD(lp) == CBN_SELCHANGE) {
        if ((i = cb_cur(h, 11)) >= 0) {
            cb_text(h, 11, i, tmp);
            sch_read(i, tmp);
            col_show(h, 1);
            GuiEnableWindow(GuiGetDlgItem(h, 13), i >= NSCH);
        }
        return 1;
    }
    if (wp == 15 && HIWORD(lp) == CBN_SELCHANGE) {
        if ((i = cb_cur(h, 15)) >= 0) {
            c_el = i;
            col_show(h, 1);
        }
        return 1;
    }
    if (wp == 12) {                             /* Speichern...           */
        static char nm[40];
        if (!GuiInputBox(h, "Farbschema speichern", "&Name des Schemas:", nm, 32) || !nm[0])
            return 1;
        for (i = 0; nm[i]; i++)
            if (nm[i] == '=' || nm[i] == '[')
                nm[i] = '-';
        for (i = 0; i < NSCH; i++)
            if (s_eq(nm, sch_name[i])) {
                GuiMessageBox(h, "Diesen Namen hat ein mitgeliefertes Schema.",
                              "Farben", MB_OK | MB_ICONEXCLAMATION);
                return 1;
            }
        sch_write(nm);
        sch_list(h);
        GuiSendMessageStr(GuiGetDlgItem(h, 11), CB_SELECTSTRING, 0xFFFF, nm);
        GuiEnableWindow(GuiGetDlgItem(h, 13), 1);
        return 1;
    }
    if (wp == 13 && (i = cb_cur(h, 11)) >= NSCH) {      /* Loeschen       */
        static char nm[80];
        cb_text(h, 11, i, nm);
        scpy(line, "Farbschema \"", sizeof(line));
        scat(line, nm);
        scat(line, "\" l\xF6schen?");
        if (GuiMessageBox(h, line, "Farben", MB_YESNO | MB_ICONQUESTION) == IDYES) {
            GuiWriteProfile("CONTROL.INI", "color schemes", nm, 0);
            sch_list(h);
            sch_none(h);
        }
        return 1;
    }
    if (wp == IDOK || wp == IDCANCEL) {
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void a_farben(void)
{
    struct dlgb d;
    static short idx[NCOL];
    static BYTE reg;
    char *p;
    short i, k;
    for (i = 0; i < NCOL; i++)
        cc[i] = GuiGetSysColor(i);
    for (k = 0; k < NSCH; k++) {                /* welches gilt gerade?   */
        for (i = 0; i < NCOL && cc[i] == sch[k][i]; i++)
            ;
        if (i == NCOL)
            break;
    }
    cur_sch = k < NSCH ? k : -1;
    c_el = 1;
    if (!reg) {
        GuiRegisterClass("CpFarbe", far_bild, 0, 0, 0, 0);
        GuiRegisterClass("CpWahl", far_wahl, 0, 0, 0, 0);
        reg = 1;
    }
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 256, 196,
             "Farben");
    LBL(8, 8, 46, "Farb&schema:");
    DlgItem(&d, 56, 6, 90, 90, 11, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 150, 5, 50, 14, 12, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "S&peichern...");
    DlgItem(&d, 202, 5, 48, 14, 13, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&L\xF6schen");
    DlgItem(&d, 8, 24, 128, 104, 14, 0, "CpFarbe", "");
    LBL(144, 26, 106, "&Teil (oder links anklicken):");
    DlgItem(&d, 144, 37, 106, 90, 15, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
            "COMBOBOX", "");
    LBL(144, 58, 106, "Grundfarben:");
    DlgItem(&d, 144, 70, 104, 28, 16, 0, "CpWahl", "");
    LBL(8, 134, 24, "&Rot:");
    LBL(8, 147, 24, "&Gr\xFCn:");
    LBL(8, 160, 24, "&Blau:");
    for (k = 0; k < 3; k++) {
        DlgItem(&d, 34, 134 + k * 13, 188, 10, 17 + k, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
        DlgItem(&d, 226, 134 + k * 13, 22, 10, 21 + k, SS_RIGHT, "STATIC", "");
    }
    okcancel(&d, 176, 256);
    if (GuiDialogBox(tpl, d.n, hmain, d_farben, 0) != IDOK)
        return;
    for (i = 0; i < NCOL; i++)
        idx[i] = i;
    GuiSetSysColors(NCOL, idx, cc);
    for (i = 0; i < NCOL; i++) {
        p = num(tmp, (WORD)cc[i] & 255);
        *p++ = ' ';
        p = num(p, (WORD)(cc[i] >> 8) & 255);
        *p++ = ' ';
        num(p, (WORD)(cc[i] >> 16) & 255);
        GuiWriteProfile("WIN.INI", "colors", col_key[i], tmp);
    }
}

/* ---- Desktop -------------------------------------------------------------- */
#define NPAT 12
static const char *const pat_name[NPAT] = {
    "Grau 50 %", "Punkte", "Schr\xE4gstriche", "Gitter", "Ziegel", "Rauten", "Wellen",
    "Karos", "Pluszeichen", "Treppen", "Querstreifen", "K\xF6rner" };
static const BYTE pat_tab[NPAT][8] = {
    { 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA },
    { 0x88, 0x00, 0x22, 0x00, 0x88, 0x00, 0x22, 0x00 },
    { 0x11, 0x22, 0x44, 0x88, 0x11, 0x22, 0x44, 0x88 },
    { 0xFF, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80 },
    { 0xFF, 0x80, 0x80, 0x80, 0xFF, 0x08, 0x08, 0x08 },
    { 0x10, 0x28, 0x44, 0x82, 0x44, 0x28, 0x10, 0x00 },
    { 0x00, 0x30, 0x48, 0x86, 0x01, 0x00, 0x00, 0x00 },
    { 0xF0, 0xF0, 0xF0, 0xF0, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x20, 0x70, 0x20, 0x00, 0x02, 0x07, 0x02, 0x00 },
    { 0xE0, 0x20, 0x38, 0x08, 0x0E, 0x02, 0x83, 0x80 },
    { 0xFF, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00 },
    { 0x40, 0x02, 0x10, 0x81, 0x04, 0x20, 0x01, 0x48 } };
#define NSCR 16
static BYTE dp[8], dp_on;               /* Muster in Arbeit               */
static char dp_wall[128];               /* Bild, leer = keins             */
static char scr_file[NSCR][64];         /* [0] = keiner                   */
static short scr_n, scr_cur, bl_ms, bl_on;
static BYTE wp_neu;

static void pat_str(char *o)
{
    short i;
    if (!dp_on) {
        scpy(o, "(None)", 8);
        return;
    }
    for (i = 0; i < 8; i++) {
        o = num(o, dp[i]);
        if (i < 7)
            *o++ = ' ';
    }
}
static short pat_get(const char *s)     /* "170 85 ..." -> dp, 1 = gueltig */
{
    short i;
    for (i = 0; i < 8; i++) {
        while (*s == ' ' || *s == ',')
            s++;
        if (*s < '0' || *s > '9')
            return 0;
        dp[i] = (BYTE)atou(s);
        while (*s >= '0' && *s <= '9')
            s++;
    }
    return 1;
}
/* Mustereditor: 8 x 8 Felder, Klick kehrt einen Punkt um; rechts dasselbe
   in Originalgroesse */
static long desk_must(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT c;
    HDC dc;
    DWORD bg, fg;
    short x, y, z;
    if (m == WM_ERASEBKGND)
        return 1;
    if (m != WM_PAINT && m != WM_LBUTTONDOWN)
        return GuiDefWindowProc(h, m, wp, lp);
    GuiGetClientRect(h, &c);
    z = c.bottom / 8;
    if (m == WM_LBUTTONDOWN) {
        x = (short)LOWORD(lp) / z;
        y = (short)HIWORD(lp) / z;
        if (x < 8 && y < 8) {
            if (!dp_on)
                for (dp_on = 1, z = 0; z < 8; z++)
                    dp[z] = 0;
            dp[y] ^= 0x80 >> x;
            GuiInvalidateRect(h, 0, 0);
            GuiSendMessage(GuiGetParent(h), WM_USER, 0, 0);
        }
        return 0;
    }
    dc = GuiBeginPaint(h, &ps);
    bg = GuiGetSysColor(1);
    fg = GuiGetSysColor(COLOR_WINDOWTEXT);
    fill(dc, 0, 0, c.right, c.bottom, GuiGetSysColor(COLOR_WINDOW));
    fill(dc, 0, 0, z * 8, z * 8, bg);
    fill(dc, z * 8 + 8, 0, c.right, z * 8, bg);
    if (dp_on)
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                if (dp[y] & (0x80 >> x)) {
                    short u, v;
                    fill(dc, x * z, y * z, x * z + z, y * z + z, fg);
                    for (v = y; v < z * 8; v += 8)
                        for (u = z * 8 + 8 + x; u < c.right; u += 8)
                            GuiSetPixel(dc, u, v, fg);
                }
    GuiEndPaint(h, &ps);
    return 0;
}
/* Schreibmarke im Takt der Blinkrate */
static long desk_blink(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT c;
    HDC dc;
    if (m != WM_PAINT)
        return GuiDefWindowProc(h, m, wp, lp);
    dc = GuiBeginPaint(h, &ps);
    GuiGetClientRect(h, &c);
    fill(dc, 0, 0, c.right, c.bottom, GuiGetSysColor(COLOR_WINDOW));
    if (bl_on)
        fill(dc, c.right / 2, 0, c.right / 2 + 2, c.bottom, GuiGetSysColor(COLOR_WINDOWTEXT));
    GuiEndPaint(h, &ps);
    return 0;
}

/* Groesse des Bildes: was es im Speicher der Oberflaeche kostet */
static void wall_info(HWND h)
{
    static BYTE b[30];
    WORD f, w, ht, bp = (WORD)GuiGetDeviceCaps(0, 12) * (WORD)GuiGetDeviceCaps(0, 14);
    char *p;
    tmp[0] = 0;
    if (dp_wall[0]) {
        for (f = 0; dp_wall[f] && dp_wall[f] != '\\' && dp_wall[f] != ':'; f++)
            ;
        line[0] = 0;
        if (!dp_wall[f]) {
            scpy(line, windir, sizeof(line));
            scat(line, "\\");
        }
        scat(line, dp_wall);
        GuiAnsiToOem(line, line);
        f = DosOpen(line);
        if (FAPI_FAILED(f))
            scpy(tmp, "Datei nicht gefunden.", 40);
        else {
            if (DosRead(f, b, 26) != 26 || b[0] != 'B' || b[1] != 'M')
                scpy(tmp, "Kein Windows-Bild (BMP).", 40);
            else {
                w = *(WORD *)(b + 18);
                ht = b[14] == 12 ? *(WORD *)(b + 20) : *(WORD *)(b + 22);
                p = num(tmp, w);
                scpy(p, " x ", 4);
                p = num(p + 3, ht);
                scpy(p, ", belegt ", 12);
                p = num(p + 9, (WORD)((mulw((w * bp + 7) >> 3, ht) + 1023) >> 10));
                scpy(p, " KB", 4);
            }
            DosClose(f);
        }
    }
    GuiSetDlgItemText(h, 16, tmp);
}

/* Name eines Bildschirmschoners: Win16-Module nennen ihn in ihrer
   Beschreibung ("SCRNSAVE : Name"), sonst der Dateiname */
static void scr_name(const char *path, char *o)
{
    static BYTE b[72];
    unsigned long at;
    WORD f = DosOpen(path), i, l;
    const char *s = path, *e;
    if (!FAPI_FAILED(f)) {
        at = 0x3C;
        if (!FAPI_FAILED(DosSeek(f, &at)) && DosRead(f, b, 4) == 4) {
            unsigned long ne = *(unsigned long *)b;
            at = ne;
            if (!FAPI_FAILED(DosSeek(f, &at)) && DosRead(f, b, 0x30) == 0x30 &&
                b[0] == 'N' && b[1] == 'E') {
                at = *(unsigned long *)(b + 0x2C);
                if (!FAPI_FAILED(DosSeek(f, &at)) && DosRead(f, b, 70) >= 12) {
                    l = b[0] > 68 ? 68 : b[0];
                    b[l + 1] = 0;
                    for (i = 1; i <= l && b[i] != ':'; i++)
                        ;
                    if (b[i] == ':') {
                        for (i++; b[i] == ' '; i++)
                            ;
                        if (b[i]) {
                            DosClose(f);
                            scpy(o, (char *)b + i, 40);
                            return;
                        }
                    }
                }
            }
        }
        DosClose(f);
    }
    for (e = path; *e; e++)
        if (*e == '\\')
            s = e + 1;
    if (s_eq(s, "SCHONER.SCR")) {               /* der eigene             */
        scpy(o, "AT-DOS (vier Arten)", 40);
        return;
    }
    GuiOemToAnsi(s, o);
    for (; *o && *o != '.'; o++)
        ;
    *o = 0;
}
static void scr_dir(HWND h, const char *dir)
{
    WORD n;
    short l;
    for (n = 0; scr_n < NSCR && !FAPI_FAILED(DosFindEntry(&fe, n, dir)); n++) {
        l = slen(fe.name);
        if ((fe.attr & 0x18) || l < 5 || l > 12 || !s_eq(fe.name + l - 4, ".SCR") ||
            slen(dir) + l > 60)
            continue;
        scpy(scr_file[scr_n], dir, 64);
        scat(scr_file[scr_n], "\\");
        scat(scr_file[scr_n], fe.name);
        scr_name(scr_file[scr_n], tmp);
        cb_add(h, 17, tmp);
        scr_n++;
    }
}
static void scr_run(HWND h, const char *arg)
{
    short i = cb_cur(h, 17);
    if (i <= 0)
        return;
    scpy(line, scr_file[i], sizeof(line));
    scat(line, arg);
    if (GuiWinExec(line, SW_SHOWNORMAL) < 32)
        GuiMessageBox(h, "Der Bildschirmschoner l\xE4\xDF" "t sich nicht starten.",
                      "Desktop", MB_OK | MB_ICONEXCLAMATION);
}
static void scr_en(HWND h)
{
    BOOL on = cb_cur(h, 17) > 0;
    GuiEnableWindow(GuiGetDlgItem(h, 18), on);
    GuiEnableWindow(GuiGetDlgItem(h, 19), on);
    GuiEnableWindow(GuiGetDlgItem(h, 20), on);
}

static long d_desk(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char keys[1024];
    WORD o;
    short i, k;
    switch (m) {
    case WM_INITDIALOG:
        cb_add(h, 11, "(Kein)");
        for (i = 0, k = dp_on ? -1 : 0; i < NPAT; i++) {
            cb_add(h, 11, pat_name[i]);
            for (o = 0; o < 8 && dp[o] == pat_tab[i][o]; o++)
                ;
            if (dp_on && o == 8)
                k = i + 1;
        }
        keys[0] = keys[1] = 0;                  /* Muster von Windows     */
        GuiGetProfile("CONTROL.INI", "Patterns", 0, "", keys, sizeof(keys) - 1);
        for (o = 0; o < sizeof(keys) - 1 && keys[o]; o += slen(keys + o) + 1)
            if (keys[o] != '(')
                cb_add(h, 11, keys + o);
        cb_set(h, 11, k);
        cb_add(h, 13, "(Kein)");
        k = 0;
        for (i = 1, o = 0; o < 600 && !FAPI_FAILED(DosFindEntry(&fe, o, windir)); o++) {
            short l = slen(fe.name);
            if ((fe.attr & 0x18) || l < 5 || l > 60 || !s_eq(fe.name + l - 4, ".BMP"))
                continue;
            GuiOemToAnsi(fe.name, tmp);
            cb_add(h, 13, tmp);
            if (s_eq(tmp, dp_wall))
                k = i;
            i++;
        }
        if (dp_wall[0] && !k) {                 /* anderes Verzeichnis    */
            cb_add(h, 13, dp_wall);
            k = i;
        }
        cb_set(h, 13, k);
        GuiCheckDlgButton(h, 14, GuiGetProfileInt("WIN.INI", "Desktop", "TileWallpaper", 0) != 0);
        wall_info(h);
        scr_file[0][0] = 0;
        scr_n = 1;
        cb_add(h, 17, "(Kein)");
        GuiAnsiToOem(windir, line);
        scr_dir(h, line);
        GuiAnsiToOem(windir, line);
        scat(line, "\\SYSTEM");
        scr_dir(h, line);
        GuiGetProfile("SYSTEM.INI", "boot", "SCRNSAVE.EXE", "", tmp, 80);
        for (i = scr_n - 1; i > 0 && !s_eq(scr_file[i], tmp); i--)
            ;
        if (!i && tmp[0] && tmp[0] != '(' && scr_n < NSCR) {
            i = scr_n++;
            scpy(scr_file[i], tmp, 64);
            cb_add(h, 17, tmp);
        }
        cb_set(h, 17, i);
        scr_en(h);
        num(tmp, (GuiGetProfileInt("WIN.INI", "windows", "ScreenSaveTimeOut", 300) + 59) / 60);
        GuiSetDlgItemText(h, 18, tmp);
        sb_init(h, 21, 0, 11, (1300 - bl_ms) / 100);
        GuiSetTimer(h, 1, bl_ms);
        return 1;
    case WM_USER:                               /* Muster von Hand        */
        cb_set(h, 11, -1);
        return 1;
    case WM_TIMER:
        bl_on ^= 1;
        GuiInvalidateRect(GuiGetDlgItem(h, 22), 0, 0);
        return 1;
    case WM_HSCROLL:
        if ((i = sb_move(h, wp, lp, 0, 11, 3)) >= 0) {
            bl_ms = 1300 - i * 100;
            GuiSetTimer(h, 1, bl_ms);
        }
        return 1;
    case WM_COMMAND:
        break;
    default:
        return 0;
    }
    if (HIWORD(lp) == CBN_SELCHANGE && wp == 11) {
        i = cb_cur(h, 11);
        dp_on = i > 0;
        if (i > NPAT) {
            cb_text(h, 11, i, tmp);
            GuiGetProfile("CONTROL.INI", "Patterns", tmp, "", line, 80);
            dp_on = (BYTE)pat_get(line);
        } else if (i > 0)
            for (k = 0; k < 8; k++)
                dp[k] = pat_tab[i - 1][k];
        GuiInvalidateRect(GuiGetDlgItem(h, 12), 0, 0);
        return 1;
    }
    if (HIWORD(lp) == CBN_SELCHANGE && wp == 13) {
        i = cb_cur(h, 13);
        dp_wall[0] = 0;
        if (i > 0)
            cb_text(h, 13, i, dp_wall);
        wall_info(h);
        return 1;
    }
    if (HIWORD(lp) == CBN_SELCHANGE && wp == 17) {
        scr_en(h);
        return 1;
    }
    switch (wp) {
    case 15:                                    /* Durchsuchen...         */
        line[0] = 0;
        if (GuiFileDialog(h, 0, "Hintergrundbild", "Bilder (*.BMP)|*.BMP|Alle (*.*)|*.*",
                          line, 127) && line[0]) {
            scpy(dp_wall, line, sizeof(dp_wall));
            cb_set(h, 13, (short)cb_add(h, 13, dp_wall));
            wall_info(h);
        }
        return 1;
    case 19: scr_run(h, " /s"); return 1;
    case 20: scr_run(h, " /c"); return 1;
    case IDOK:
        scr_cur = cb_cur(h, 17);
        GuiGetDlgItemText(h, 18, tmp, 6);
        k = (short)atou(tmp);
        if (scr_cur > 0 && (k < 1 || k > 99)) {
            GuiMessageBox(h, "Bitte 1 bis 99 Minuten angeben.", "Desktop",
                          MB_OK | MB_ICONEXCLAMATION);
            return 1;
        }
        wp_neu = GuiIsDlgButtonChecked(h, 14) != 0;
        if (scr_cur > 0)
            GuiSysParam(SPI_SETSCREENSAVETIMEOUT, k * 60, 0, 0, 1);
        /* weiter */
    case IDCANCEL:
        GuiKillTimer(h, 1);
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void a_desk(void)
{
    struct dlgb d;
    static BYTE reg;
    WORD b = GuiGetProfileInt("WIN.INI", "windows", "CursorBlinkRate", 530);
    bl_ms = b < 200 ? 200 : b > 1300 ? 1300 : b;
    GuiGetProfile("WIN.INI", "Desktop", "Pattern", "", tmp, 80);
    dp_on = (BYTE)pat_get(tmp);
    GuiGetProfile("WIN.INI", "Desktop", "Wallpaper", "", dp_wall, sizeof(dp_wall));
    if (dp_wall[0] == '(')
        dp_wall[0] = 0;
    if (!reg) {
        GuiRegisterClass("CpMuster", desk_must, 0, 0, 0, 0);
        GuiRegisterClass("CpBlink", desk_blink, 0, 0, 0, 0);
        reg = 1;
    }
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 260, 210,
             "Desktop");
    DlgItem(&d, 4, 2, 252, 50, 0xFFFF, BS_GROUPBOX, "BUTTON", "Muster");
    LBL(10, 16, 34, "&Name:");
    DlgItem(&d, 46, 14, 84, 90, 11, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    LBL(10, 34, 120, "Rechts: Punkte anklicken");
    DlgItem(&d, 144, 12, 104, 36, 12, 0, "CpMuster", "");
    DlgItem(&d, 4, 54, 252, 46, 0xFFFF, BS_GROUPBOX, "BUTTON", "Hintergrundbild");
    LBL(10, 68, 34, "&Datei:");
    DlgItem(&d, 46, 66, 120, 90, 13, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 172, 65, 78, 14, 15, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "D&urchsuchen...");
    DlgItem(&d, 10, 84, 60, 12, 14, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON", "&Kacheln");
    DlgItem(&d, 76, 85, 174, 10, 16, SS_LEFT, "STATIC", "");
    DlgItem(&d, 4, 102, 252, 46, 0xFFFF, BS_GROUPBOX, "BUTTON", "Bildschirmschoner");
    LBL(10, 116, 34, "Na&me:");
    DlgItem(&d, 46, 114, 120, 80, 17, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 172, 113, 78, 14, 20, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Einrichten...");
    LBL(10, 133, 34, "&Start in");
    DlgItem(&d, 46, 131, 24, 12, 18, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    LBL(74, 133, 60, "Minuten");
    DlgItem(&d, 172, 130, 78, 14, 19, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Test");
    DlgItem(&d, 4, 150, 252, 34, 0xFFFF, BS_GROUPBOX, "BUTTON", "&Blinkrate der Schreibmarke");
    LBL(10, 164, 34, "Langsam");
    DlgItem(&d, 46, 164, 130, 10, 21, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    LBL(180, 164, 34, "Schnell");
    DlgItem(&d, 230, 163, 12, 12, 22, 0, "CpBlink", "");
    okcancel(&d, 190, 260);
    if (GuiDialogBox(tpl, d.n, hmain, d_desk, 0) != IDOK)
        return;
    pat_str(line);
    GuiSysParam(SPI_SETDESKPATTERN, 0, line, slen(line) + 1, 1);
    GuiWriteProfile("WIN.INI", "Desktop", "TileWallpaper", wp_neu ? "1" : "0");
    if (!dp_wall[0])
        scpy(dp_wall, "(None)", 8);
    GuiSysParam(SPI_SETDESKWALLPAPER, 0, dp_wall, slen(dp_wall) + 1, 3);
    GuiWriteProfile("SYSTEM.INI", "boot", "SCRNSAVE.EXE", scr_cur > 0 ? scr_file[scr_cur] : 0);
    GuiSysParam(SPI_SETSCREENSAVEACTIVE, scr_cur > 0, 0, 0, 1);
    win_int("CursorBlinkRate", bl_ms);
    GuiSetCaretBlinkTime(bl_ms);
}

/* ---- Laendereinstellungen -------------------------------------------------- */
/* Felder von WIN.INI [intl]; die Wahl eines Landes fuellt sie (country.h),
   danach laesst sich jedes einzeln aendern. COUNTRY= in der CONFIG.SYS gilt
   fuer die Textprogramme und erst nach dem Neustart, [intl] sofort */
static struct {
    WORD order, h12, cur, curd, dig, ms, y4;
    char dsep[2], tsep[2], th[2], dec[2], sym[6], list[2], am[6], pm[6];
} il;
static const char *const ord_t[3] = { "MM TT JJ", "TT MM JJ", "JJ MM TT" };
static const char *const cur_t[4] = { "DM1", "1DM", "DM 1", "1 DM" };

static void one(char *d, char c) { d[0] = c; d[1] = 0; }
static void il_land(short i)
{
    const struct ctry *c = &ctry_tab[i];
    il.order = c->dfmt;
    one(il.dsep, c->dsep);
    one(il.tsep, c->tsep);
    one(il.th, c->th);
    one(il.dec, c->dec);
    il.h12 = c->h12;
    il.cur = c->cfmt & 3;
    il.curd = 2;
    il.dig = 2;
    il.ms = c->code == 1;                       /* 1 = angloamerikanisch  */
    one(il.list, c->dec == ',' ? ';' : ',');
    GuiOemToAnsi(c->cur, il.sym);
    scpy(il.am, c->h12 ? "AM" : "", 6);
    scpy(il.pm, c->h12 ? "PM" : "", 6);
}
static void il_str(const char *key, const char *def, char *d, short n)
{
    GuiGetProfile("WIN.INI", "intl", key, def, d, n);
}
static void il_load(void)
{
    il.order = GuiGetProfileInt("WIN.INI", "intl", "iDate", 1) % 3;
    il.h12 = !GuiGetProfileInt("WIN.INI", "intl", "iTime", 1);
    il.cur = GuiGetProfileInt("WIN.INI", "intl", "iCurrency", 3) & 3;
    il.curd = GuiGetProfileInt("WIN.INI", "intl", "iCurrDigits", 2);
    il.dig = GuiGetProfileInt("WIN.INI", "intl", "iDigits", 2);
    il.ms = GuiGetProfileInt("WIN.INI", "intl", "iMeasure", 0) & 1;
    il_str("sDate", ".", il.dsep, 2);
    il_str("sTime", ":", il.tsep, 2);
    il_str("sThousand", ".", il.th, 2);
    il_str("sDecimal", ",", il.dec, 2);
    il_str("sList", ";", il.list, 2);
    il_str("sCurrency", "DM", il.sym, 6);
    il_str("s1159", "", il.am, 6);
    il_str("s2359", "", il.pm, 6);
    il_str("sShortDate", "", tmp, 40);
    {
        short i, y = 0;
        for (i = 0; tmp[i]; i++)
            y += tmp[i] == 'y';
        il.y4 = y > 2;
    }
}
/* Beispiele: 1.234,56 / 1.234,56 DM / Datum und Uhrzeit */
static void il_demo(HWND h)
{
    char *p;
    static WORD dt[2];
    WORD y, hh, v[3], i;
    short k;
    p = line;
    *p++ = '1';
    if (il.th[0]) *p++ = il.th[0];
    scpy(p, "234", 4);
    p += 3;
    if (il.dig) {
        *p++ = il.dec[0];
        for (k = 0; k < (short)il.dig && k < 9; k++)
            *p++ = "567890000"[k];
    }
    *p = 0;
    scat(line, "      ");
    if (!(il.cur & 1)) {
        scat(line, il.sym);
        if (il.cur & 2) scat(line, " ");
    }
    p = line + slen(line);
    *p++ = '9'; *p++ = '9';
    if (il.curd) {
        *p++ = il.dec[0];
        for (k = 0; k < (short)il.curd && k < 9; k++)
            *p++ = "500000000"[k];
    }
    *p = 0;
    if (il.cur & 1) {
        if (il.cur & 2) scat(line, " ");
        scat(line, il.sym);
    }
    scat(line, "      ");
    DosGetDateTime(dt);
    y = 1980 + (dt[0] >> 9);
    v[il.order == 2 ? 2 : il.order == 1 ? 0 : 1] = dt[0] & 31;
    v[il.order == 0 ? 0 : 1] = (dt[0] >> 5) & 15;
    v[il.order == 2 ? 0 : 2] = il.y4 ? y : y % 100;
    p = line + slen(line);
    for (i = 0; i < 3; i++) {
        if (v[i] < 10) *p++ = '0';
        p = num(p, v[i]);
        if (i < 2) *p++ = il.dsep[0] ? il.dsep[0] : ' ';
    }
    scpy(p, "      ", 7);
    p += 6;
    hh = dt[1] >> 11;
    i = hh;
    if (il.h12) { i = hh % 12; if (!i) i = 12; }
    p = num(p, i);
    *p++ = il.tsep[0] ? il.tsep[0] : ' ';
    i = (dt[1] >> 5) & 63;
    if (i < 10) *p++ = '0';
    p = num(p, i);
    *p++ = ' ';
    *p = 0;
    scat(line, il.h12 ? (hh >= 12 ? il.pm : il.am) : "");
    GuiSetDlgItemText(h, 40, line);
}
static BYTE il_busy;
static void il_show(HWND h)
{
    il_busy = 1;
    cb_set(h, 12, il.order);
    GuiSetDlgItemText(h, 13, il.dsep);
    GuiCheckDlgButton(h, 14, il.y4);
    cb_set(h, 15, il.h12);
    GuiSetDlgItemText(h, 16, il.tsep);
    GuiSetDlgItemText(h, 17, il.am);
    GuiSetDlgItemText(h, 18, il.pm);
    GuiSetDlgItemText(h, 19, il.th);
    GuiSetDlgItemText(h, 20, il.dec);
    num(tmp, il.dig);
    GuiSetDlgItemText(h, 21, tmp);
    GuiSetDlgItemText(h, 22, il.sym);
    cb_set(h, 23, il.cur);
    num(tmp, il.curd);
    GuiSetDlgItemText(h, 24, tmp);
    GuiSetDlgItemText(h, 25, il.list);
    cb_set(h, 26, il.ms);
    il_busy = 0;
    il_demo(h);
}
static void il_take(HWND h)
{
    il.order = cb_cur(h, 12);
    GuiGetDlgItemText(h, 13, il.dsep, 2);
    il.y4 = GuiIsDlgButtonChecked(h, 14) != 0;
    il.h12 = cb_cur(h, 15);
    GuiGetDlgItemText(h, 16, il.tsep, 2);
    GuiGetDlgItemText(h, 17, il.am, 6);
    GuiGetDlgItemText(h, 18, il.pm, 6);
    GuiGetDlgItemText(h, 19, il.th, 2);
    GuiGetDlgItemText(h, 20, il.dec, 2);
    GuiGetDlgItemText(h, 21, tmp, 3);
    il.dig = atou(tmp) % 10;
    GuiGetDlgItemText(h, 22, il.sym, 6);
    il.cur = cb_cur(h, 23);
    GuiGetDlgItemText(h, 24, tmp, 3);
    il.curd = atou(tmp) % 10;
    GuiGetDlgItemText(h, 25, il.list, 2);
    il.ms = cb_cur(h, 26);
}
static long d_land(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    if (m == WM_INITDIALOG) {
        il_busy = 1;
        for (i = 0; i < CTRY_N; i++)
            cb_add(h, 11, land_name[i]);
        cb_set(h, 11, l_sel);
        for (i = 0; i < 3; i++)
            cb_add(h, 12, ord_t[i]);
        cb_add(h, 15, "24 Stunden");
        cb_add(h, 15, "12 Stunden");
        for (i = 0; i < 4; i++)
            cb_add(h, 23, cur_t[i]);
        cb_add(h, 26, "Metrisch");
        cb_add(h, 26, "Angloamerikanisch");
        for (i = 13; i <= 25; i++)
            if (i != 14 && i != 15 && i != 23)
                GuiSendDlgItemMessage(h, i, EM_LIMITTEXT,
                                      i == 17 || i == 18 || i == 22 ? 5 : 1, 0);
        il_show(h);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (wp == IDOK || wp == IDCANCEL) {
        if (wp == IDOK) {
            il_take(h);
            if (!il.dec[0] || !il.dsep[0] || !il.tsep[0]) {
                GuiMessageBox(h, "Trennzeichen f\xFCr Datum, Uhrzeit und Dezimalstellen "
                              "d\xFCrfen nicht leer sein.", "L\xE4ndereinstellungen",
                              MB_OK | MB_ICONEXCLAMATION);
                return 1;
            }
        }
        GuiEndDialog(h, wp);
        return 1;
    }
    if (il_busy)
        return 0;
    if (wp == 11 && HIWORD(lp) == CBN_SELCHANGE) {
        if ((i = cb_cur(h, 11)) >= 0) {
            l_sel = i;
            il_land(i);
            il_show(h);
        }
        return 1;
    }
    if (wp >= 12 && wp <= 26 && (wp == 14 || HIWORD(lp) == EN_CHANGE ||
                                 HIWORD(lp) == CBN_SELCHANGE)) {
        il_take(h);
        il_demo(h);
        return 1;
    }
    return 0;
}
static void il_put(const char *key, const char *v)
{
    GuiWriteProfile("WIN.INI", "intl", key, v);
}
static void il_num(const char *key, WORD v)
{
    char t[6];
    num(t, v);
    il_put(key, t);
}
static void il_ed(struct dlgb *d, short x, short y, short w, WORD id)
{
    DlgItem(d, x, y, w, 12, id, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
}

static void a_land(void)
{
    struct dlgb d;
    WORD i, oc, ot, y0;
    char *p;
    oc = GuiGetProfileInt("WIN.INI", "intl", "iCountry", ctry.code);
    ot = ctry.code;                             /* aus der CONFIG.SYS     */
    l_sel = CTRY_DE;
    for (i = 0; i < CTRY_N; i++)
        if (ctry_tab[i].code == oc)
            l_sel = i;
    il_load();
    y0 = il.order;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 262, 196,
             "L\xE4ndereinstellungen");
    LBL(8, 8, 30, "&Land:");
    DlgItem(&d, 40, 6, 116, 100, 11, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 4, 22, 124, 46, 0xFFFF, BS_GROUPBOX, "BUTTON", "Datum");
    LBL(10, 35, 40, "&Folge:");
    DlgItem(&d, 52, 33, 70, 60, 12, CBS_DROPDOWNLIST | WS_TABSTOP, "COMBOBOX", "");
    LBL(10, 53, 40, "&Trenner:");
    il_ed(&d, 52, 51, 14, 13);
    DlgItem(&d, 70, 51, 54, 12, 14, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON", "&Jahrhundert");
    DlgItem(&d, 134, 22, 124, 46, 0xFFFF, BS_GROUPBOX, "BUTTON", "Uhrzeit");
    LBL(140, 35, 36, "For&mat:");
    DlgItem(&d, 178, 33, 74, 60, 15, CBS_DROPDOWNLIST | WS_TABSTOP, "COMBOBOX", "");
    LBL(140, 53, 36, "T&renner:");
    il_ed(&d, 178, 51, 14, 16);
    LBL(196, 53, 18, "a/p:");
    il_ed(&d, 214, 51, 18, 17);
    il_ed(&d, 234, 51, 18, 18);
    DlgItem(&d, 4, 70, 124, 62, 0xFFFF, BS_GROUPBOX, "BUTTON", "Zahlen");
    LBL(10, 84, 76, "T&ausendertrenner:");
    il_ed(&d, 100, 82, 14, 19);
    LBL(10, 99, 76, "&Dezimaltrenner:");
    il_ed(&d, 100, 97, 14, 20);
    LBL(10, 114, 76, "Dezimal&stellen:");
    il_ed(&d, 100, 112, 14, 21);
    DlgItem(&d, 134, 70, 124, 62, 0xFFFF, BS_GROUPBOX, "BUTTON", "W\xE4hrung");
    LBL(140, 84, 60, "S&ymbol:");
    il_ed(&d, 210, 82, 28, 22);
    LBL(140, 99, 60, "St&ellung:");
    DlgItem(&d, 200, 96, 52, 60, 23, CBS_DROPDOWNLIST | WS_TABSTOP, "COMBOBOX", "");
    LBL(140, 114, 60, "Dezimalstelle&n:");
    il_ed(&d, 210, 112, 14, 24);
    LBL(8, 138, 60, "L&istentrenner:");
    il_ed(&d, 70, 136, 14, 25);
    LBL(134, 138, 34, "Ma\xDF&e:");
    DlgItem(&d, 170, 136, 88, 50, 26, CBS_DROPDOWNLIST | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 8, 156, 246, 10, 40, SS_CENTER, "STATIC", "");
    okcancel(&d, 174, 262);
    if (GuiDialogBox(tpl, d.n, hmain, d_land, 0) != IDOK)
        return;
    i = ctry_tab[l_sel].code;
    il_num("iCountry", i);
    il_put("sCountry", land_name[l_sel]);
    il_num("iDate", il.order);
    il_put("sDate", il.dsep);
    {                                           /* "dd.MM.yy"             */
        static const char *const part[3][3] = {
            { "MM", "dd", "yy" }, { "dd", "MM", "yy" }, { "yy", "MM", "dd" } };
        for (y0 = 0, p = tmp; y0 < 3; y0++) {
            const char *s = part[il.order][y0];
            *p++ = s[0]; *p++ = s[1];
            if (s[0] == 'y' && il.y4) { *p++ = 'y'; *p++ = 'y'; }
            if (y0 < 2) *p++ = il.dsep[0];
        }
        *p = 0;
        il_put("sShortDate", tmp);
    }
    if (i != oc)
        il_put("sLongDate", il.order == 0 ? "dddd, MMMM dd, yyyy" : i == 49 || i == 43 || i == 41 ?
               "dddd, d. MMMM yyyy" : il.order == 2 ? "yyyy MMMM d" : "dddd, d MMMM yyyy");
    il_num("iTime", !il.h12);
    il_num("iTLZero", !il.h12);
    il_put("sTime", il.tsep);
    il_put("s1159", il.am);
    il_put("s2359", il.pm);
    il_put("sThousand", il.th);
    il_put("sDecimal", il.dec);
    il_num("iDigits", il.dig);
    il_num("iLzero", 1);
    il_put("sCurrency", il.sym);
    il_num("iCurrency", il.cur);
    il_num("iCurrDigits", il.curd);
    il_num("iNegCurr", il.cur == 3 ? 8 : il.cur == 1 ? 5 : 1);
    il_put("sList", il.list);
    il_num("iMeasure", il.ms);
    GuiSendMessageStr(0xFFFF, WM_WININICHANGE, 0, "intl");
    if (i == ot)
        return;
    if (!cfg_country(i))
        GuiMessageBox(hmain, "CONFIG.SYS l\xE4\xDF" "t sich nicht schreiben.",
                      "L\xE4ndereinstellungen", MB_OK | MB_ICONEXCLAMATION);
    else
        GuiMessageBox(hmain, "Das Land steht jetzt auch in der CONFIG.SYS: f\xFCr "
                      "Textprogramme gilt es nach dem n\xE4" "chsten Start.",
                      "L\xE4ndereinstellungen", MB_OK);
}

/* ---- Anschluesse ------------------------------------------------------------ */
static const char *const baud_t[11] = { "110", "300", "600", "1200", "2400", "4800", "9600",
                                        "19200", "38400", "57600", "115200" };
static const char *const par_t[5] = { "Keine", "Ungerade", "Gerade", "Markierung", "Leer" };
static const char *const stop_t[3] = { "1", "1.5", "2" };
static const char *const prot_t[3] = { "Kein", "Xon/Xoff", "Hardware" };
/* COM1-COM4 stehen immer da, weitere (ladbare serielle Treiber), soweit
   DosComCtl sie der Reihe nach kennt */
#define NCOMP 9
static struct { BYTE baud, par, data, stop, prot; } pc[NCOMP];
static short p_n = 4;
static struct fapi_comcfg pcf;
static short p_cur;
static WORD p_state[NCOMP];             /* DosComCtl: 0, INUSE, Fehler     */

static void port_key(short n, char *k)
{
    scpy(k, "COM1:", 6);
    k[3] = (char)('1' + n);
}
static void port_load(void)
{
    short n, i, j;
    const char *s;
    char key[8];
    p_n = 4;
    for (n = 0; n < NCOMP; n++) {
        pc[n].baud = 6; pc[n].par = 0; pc[n].data = 3; pc[n].stop = 0; pc[n].prot = 0;
        p_state[n] = DosComCtl(n, &pcf, 0);
        if (n >= 4) {
            if (FAPI_FAILED(p_state[n]) && p_state[n] != FAPI_ERR_INUSE)
                break;
            p_n = n + 1;
        }
        port_key(n, key);
        GuiGetProfile("WIN.INI", "ports", key, "", tmp, 40);
        for (i = 0; tmp[i] && tmp[i] != ','; i++)
            ;
        if (!tmp[i])
            continue;
        tmp[i] = 0;
        for (j = 0; j < 11; j++)
            if (s_eq(tmp, baud_t[j]))
                pc[n].baud = (BYTE)j;
        s = tmp + i + 1;
        j = upc(*s);
        pc[n].par = j == 'O' ? 1 : j == 'E' ? 2 : j == 'M' ? 3 : j == 'S' ? 4 : 0;
        if (!*s || s[1] != ',')
            continue;
        s += 2;
        if (*s >= '5' && *s <= '8')
            pc[n].data = *s - '5';
        if (!*s || s[1] != ',')
            continue;
        s += 2;
        pc[n].stop = *s == '2' ? 2 : s[0] == '1' && s[1] == '.' ? 1 : 0;
        for (; *s && *s != ','; s++)
            ;
        pc[n].prot = !*s ? 0 : upc(s[1]) == 'X' ? 1 : upc(s[1]) == 'P' ? 2 : 0;
    }
}
static void port_show(HWND h)
{
    char *p;
    cb_set(h, 12, pc[p_cur].baud);
    cb_set(h, 13, pc[p_cur].data);
    cb_set(h, 14, pc[p_cur].par);
    cb_set(h, 15, pc[p_cur].stop);
    cb_set(h, 16, pc[p_cur].prot);
    if (p_state[p_cur] == FAPI_ERR_INUSE)
        scpy(tmp, "Belegt von einem Treiber (z. B. der Maus).", 80);
    else if (FAPI_FAILED(p_state[p_cur]) || FAPI_FAILED(DosComCtl(p_cur, &pcf, 0)))
        scpy(tmp, "Diesen Anschluss gibt es im Rechner nicht.", 80);
    else {
        static const char hx[] = "0123456789ABCDEF";
        scpy(tmp, "Vorhanden, Adresse ", 80);
        p = tmp + slen(tmp);
        *p++ = hx[(pcf.base >> 8) & 15];
        *p++ = hx[(pcf.base >> 4) & 15];
        *p++ = hx[pcf.base & 15];
        *p++ = 'h';
        *p = 0;
    }
    GuiSetDlgItemText(h, 20, tmp);
}
static long d_port(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < p_n; i++) {
            port_key(i, tmp);
            cb_add(h, 11, tmp);
        }
        for (i = 0; i < 11; i++)
            cb_add(h, 12, baud_t[i]);
        for (i = 0; i < 4; i++) {
            one(tmp, (char)('5' + i));
            cb_add(h, 13, tmp);
        }
        for (i = 0; i < 5; i++)
            cb_add(h, 14, par_t[i]);
        for (i = 0; i < 3; i++) {
            cb_add(h, 15, stop_t[i]);
            cb_add(h, 16, prot_t[i]);
        }
        cb_set(h, 11, p_cur);
        port_show(h);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (HIWORD(lp) == CBN_SELCHANGE && wp >= 11 && wp <= 16) {
        if ((i = cb_cur(h, wp)) < 0)
            return 1;
        switch (wp) {
        case 11: p_cur = i; port_show(h); break;
        case 12: pc[p_cur].baud = (BYTE)i; break;
        case 13: pc[p_cur].data = (BYTE)i; break;
        case 14: pc[p_cur].par = (BYTE)i; break;
        case 15: pc[p_cur].stop = (BYTE)i; break;
        case 16: pc[p_cur].prot = (BYTE)i; break;
        }
        return 1;
    }
    if (wp == IDOK || wp == IDCANCEL) {
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}
static void a_port(void)
{
    static const WORD divs[11] = { 1047, 384, 192, 96, 48, 24, 12, 6, 3, 2, 1 };
    static const BYTE plcr[5] = { 0, 0x08, 0x18, 0x28, 0x38 };
    struct dlgb d;
    short n;
    char key[8];
    port_load();
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 176, 142,
             "Anschl\xFCsse");
    LBL(8, 8, 60, "&Anschluss:");
    DlgItem(&d, 80, 6, 88, 60, 11, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 8, 22, 160, 10, 20, SS_LEFT, "STATIC", "");
    LBL(8, 38, 60, "&Baud:");
    DlgItem(&d, 80, 36, 88, 80, 12, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    LBL(8, 54, 60, "&Datenbits:");
    DlgItem(&d, 80, 52, 88, 60, 13, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    LBL(8, 70, 60, "&Parit\xE4t:");
    DlgItem(&d, 80, 68, 88, 60, 14, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    LBL(8, 86, 60, "&Stoppbits:");
    DlgItem(&d, 80, 84, 88, 60, 15, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    LBL(8, 102, 60, "P&rotokoll:");
    DlgItem(&d, 80, 100, 88, 60, 16, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    okcancel(&d, 122, 176);
    if (GuiDialogBox(tpl, d.n, hmain, d_port, 0) != IDOK)
        return;
    for (n = 0; n < p_n; n++) {
        static char old[40];
        scpy(line, baud_t[pc[n].baud], 40);
        scat(line, ",");
        one(tmp, "noems"[pc[n].par]);
        scat(line, tmp);
        scat(line, ",");
        one(tmp, (char)('5' + pc[n].data));
        scat(line, tmp);
        scat(line, ",");
        scat(line, stop_t[pc[n].stop]);
        scat(line, pc[n].prot == 1 ? ",x" : pc[n].prot == 2 ? ",p" : "");
        port_key(n, key);
        GuiGetProfile("WIN.INI", "ports", key, "", old, sizeof(old));
        if (s_eq(old, line))
            continue;
        GuiWriteProfile("WIN.INI", "ports", key, line);
        if (FAPI_FAILED(DosComCtl(n, &pcf, 0)))
            continue;                           /* fehlt oder Maus daran  */
        pcf.divisor = divs[pc[n].baud];
        pcf.lcr = pc[n].data | (pc[n].stop ? 4 : 0) | plcr[pc[n].par];
        DosComCtl(n, &pcf, 1);
    }
    GuiSendMessageStr(0xFFFF, WM_WININICHANGE, 0, "ports");
}
