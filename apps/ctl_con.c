/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ctl_con.c - Bereich "Konsole", per #include in task_ctlsys.c (25.12.2026,
 * docs/GUI-NATIV.md "Ausbau 6.8"): Vorgaben fuer Fenster mit Befehlszeile
 * oder DOS-Programm. Ablage WIN.INI [Conhost], gelesen von CONHOST.EXE beim
 * Start: FullScreen=, Lines=, TextColor=, BackColor= (Farben 0-15 des
 * Textmodus, stehen fuer Attribut 7 auf 0), BlockCursor=, AskClose=
 * (englisch, damit die Uebersetzung sie nicht trifft). In der 7.x liest sie TERM.EXE,
 * dort ohne FullScreen= und Lines=.
 */
static const char *const co_name[16] = {
    "Schwarz", "Blau", "Gr\xFCn", "T\xFCrkis", "Rot\0", "Violett", "Braun", "Hellgrau",
    "Dunkelgrau", "Hellblau", "Hellgr\xFCn", "Hellt\xFCrkis", "Hellrot", "Hellviolett",
    "Gelb\0\0", "Wei\xDF" };
static const DWORD co_rgb[16] = {
    0x000000UL, 0x800000UL, 0x008000UL, 0x808000UL,
    0x000080UL, 0x800080UL, 0x008080UL, 0xC0C0C0UL,
    0x808080UL, 0xFF0000UL, 0x00FF00UL, 0xFFFF00UL,
    0x0000FFUL, 0xFF00FFUL, 0x00FFFFUL, 0xFFFFFFUL };
static const char co_sec[] = "Conhost";
static short co_t, co_g, co_blk;

static long con_bild(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT c;
    HDC dc;
    HBRUSH b;
    if (m != WM_PAINT)
        return GuiDefWindowProc(h, m, wp, lp);
    dc = GuiBeginPaint(h, &ps);
    GuiGetClientRect(h, &c);
    b = GuiCreateSolidBrush(co_rgb[co_g]);
    GuiFillRect(dc, &c, b);
    GuiDeleteObject(b);
    GuiSetTextColor(dc, co_rgb[co_t]);
    GuiSetBkMode(dc, TRANSPARENT);
    GuiTextOut(dc, 6, 4, "C:\\>DIR", 7);
    c.left = 6 + (short)LOWORD(GuiGetTextExtent(dc, "C:\\>DIR", 7));
    c.right = c.left + 8;
    c.top = co_blk ? 4 : 17;
    c.bottom = co_blk ? 20 : 19;
    GuiInvertRect(dc, &c);
    GuiEndPaint(h, &ps);
    return 0;
}
static void con_put(const char *key, WORD v)
{
    num(tmp, v);
    GuiWriteProfile("WIN.INI", co_sec, key, tmp);
}
static WORD con_get(const char *key, WORD def)
{
    return GuiGetProfileInt("WIN.INI", co_sec, key, def);
}

static long d_con(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
#ifndef FAPI32
    short z;
#endif
    if (m == WM_INITDIALOG) {
        center(h);
#ifndef FAPI32
        z = con_get("Lines", 25);
        chk(h, con_get("FullScreen", 0) ? 11 : 10, 1);
        chk(h, z == 50 ? 22 : z == 43 ? 21 : 20, 1);
#endif
        chk(h, co_blk ? 31 : 30, 1);
        for (i = 0; i < 16; i++) {
            cb_add(h, 40, co_name[i]);
            cb_add(h, 41, co_name[i]);
        }
        cb_set(h, 40, co_t);
        cb_set(h, 41, co_g);
        chk(h, 50, con_get("AskClose", 1));
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if ((wp == 40 || wp == 41) && HIWORD(lp) == CBN_SELCHANGE) {
        co_t = cb_cur(h, 40) & 15;
        co_g = cb_cur(h, 41) & 15;
    } else if (wp == 30 || wp == 31)
        co_blk = is(h, 31);
    else if (wp == IDOK) {
        if (co_t == co_g) {
            warn(h, "Text und Hintergrund haben dieselbe Farbe.", 0);
            return 1;
        }
#ifndef FAPI32
        con_put("FullScreen", is(h, 11));
        con_put("Lines", is(h, 22) ? 50 : is(h, 21) ? 43 : 25);
#endif
        con_put("TextColor", co_t);
        con_put("BackColor", co_g);
        con_put("BlockCursor", co_blk);
        con_put("AskClose", is(h, 50));
        GuiEndDialog(h, IDOK);
        return 1;
    } else if (wp == IDCANCEL) {
        GuiEndDialog(h, IDCANCEL);
        return 1;
    } else
        return 0;
    GuiInvalidateRect(GuiGetDlgItem(h, 42), 0, 0);
    return 1;
}

static void a_con(void)
{
    struct dlgb d;
    title = "Konsole";
    co_t = con_get("TextColor", 7) & 15;
    co_g = con_get("BackColor", 0) & 15;
    co_blk = con_get("BlockCursor", 0) == 1;
    GuiRegisterClass("CpKonsole", con_bild, 0, 0, 0, 0);
#ifdef FAPI32
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 40, 20, 240, 130, title);
    GROUP(6, 4, 228, 48, "Farben");
    DlgItem(&d, 14, 18, 46, 10, 0xFFFF, SS_LEFT | WS_GROUP, "STATIC", "&Text:");
    COMBO(62, 16, 74, 90, 40);
    LBL(14, 35, 46, "&Grund:");
    COMBO(62, 33, 74, 90, 41);
    DlgItem(&d, 144, 16, 82, 29, 42, WS_BORDER, "CpKonsole", "");
    GROUP(6, 56, 228, 24, "Cursor");
    RADIO1(14, 66, 90, 30, "&Strich");
    RADIO(132, 66, 90, 31, "&Block");
    DlgItem(&d, 8, 85, 224, 12, 50, BS_AUTOCHECKBOX | WS_TABSTOP | WS_GROUP, "BUTTON",
            "Vor dem Schlie\xDF" "en &nachfragen, wenn ein Programm l\xE4uft");
    LBL(8, 98, 224, "Gilt f\xFCr neue Fenster.");
    okcancel(&d, 111, 240);
#else
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 40, 20, 240, 174, title);
    GROUP(6, 4, 110, 36, "Anzeige");
    RADIO1(14, 14, 90, 10, "&Fenster");
    RADIO(14, 26, 90, 11, "&Vollbild");
    GROUP(124, 4, 110, 36, "Cursor");
    RADIO1(132, 14, 90, 30, "&Strich");
    RADIO(132, 26, 90, 31, "&Block");
    GROUP(6, 44, 228, 26, "Zeilen im Fenster");
    RADIO1(14, 55, 50, 20, "&25");
    RADIO(76, 55, 50, 21, "&43");
    RADIO(138, 55, 50, 22, "5&0");
    GROUP(6, 74, 228, 48, "Farben");
    DlgItem(&d, 14, 88, 46, 10, 0xFFFF, SS_LEFT | WS_GROUP, "STATIC", "&Text:");
    COMBO(62, 86, 74, 90, 40);
    LBL(14, 105, 46, "&Grund:");
    COMBO(62, 103, 74, 90, 41);
    DlgItem(&d, 144, 86, 82, 29, 42, WS_BORDER, "CpKonsole", "");
    DlgItem(&d, 8, 126, 224, 12, 50, BS_AUTOCHECKBOX | WS_TABSTOP | WS_GROUP, "BUTTON",
            "Vor dem &Schlie\xDF" "en nachfragen, wenn ein Programm l\xE4uft");
    LBL(8, 140, 224, "Gilt f\xFCr neue Fenster. 43 Zeilen ab 1024x768, 50 ab 1280x1024.");
    okcancel(&d, 154, 240);
#endif
    GuiDialogBox(tpl, d.n, 0, d_con, 0);
}
