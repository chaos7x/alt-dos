/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ctl_desk.c - Bereich "Desktop", per #include in task_ctldesk.c
 * (23.12.2026, erweitert 25.12.2026 fuer 6.8/5.8, docs/GUI-NATIV.md
 * "Ausbau 6.8"): Muster (mit Editor), Hintergrundbild, Bildschirmschoner
 * mit Kennwort, Alt+Tab, Ziehen, Raster, Symbole, Blinkrate.
 */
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
static BYTE scr_art[NSCR];              /* Art in ATSAVER + 1, 0 = fremd  */
/* die Arten des eigenen Schoners stehen einzeln in der Liste (Nummern wie
   in task_atsaver.c) */
static const char *const at_name[4] = { "Laufzeile", "Polygone", "Schwarzer Schirm",
                                        "Sternenfeld" };
static const BYTE at_art[4] = { 3, 2, 0, 1 };
static short scr_n, scr_cur;
#ifndef FAPI32
static short bl_ms, bl_on;
#endif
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
#ifndef FAPI32                          /* 7.x: sie blinkt nicht          */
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
#endif

/* Groesse des Bildes: was es im Speicher der Oberflaeche kostet */
static void wall_info(HWND h)
{
    static BYTE b[36];
    WORD f, w, ht;
#ifndef FAPI32
    WORD bp = (WORD)GuiGetDeviceCaps(0, 12) * (WORD)GuiGetDeviceCaps(0, 14);
#endif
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
#ifdef FAPI32                           /* der Dienst packt nicht aus     */
            else if (b[14] < 40 || DosRead(f, b + 26, 8) != 8 || b[30] || b[28] == 16 ||
                     b[28] > 24)
                scpy(tmp, "Diese Art von Bild geht nicht.", 40);
#endif
            else {
                w = *(unsigned short *)(b + 18);
                ht = b[14] == 12 ? *(unsigned short *)(b + 20) : *(unsigned short *)(b + 22);
                p = num(tmp, w);
                scpy(p, " x ", 4);
                p = num(p + 3, ht);
#ifdef FAPI32                           /* kostet nichts, bleibt auf der Platte */
                scpy(p, " Punkte", 8);
#else
                scpy(p, ", belegt ", 12);
                p = num(p + 9, (WORD)((mulw((WORD)((mulw(w, bp) + 7) >> 3), ht) + 1023) >> 10));
                scpy(p, " KB", 4);
#endif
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
        if (s_eq(fe.name, "ATSAVER.SCR")) {
            for (l = 0; l < 4 && scr_n < NSCR; l++, scr_n++) {
                if (l)
                    scpy(scr_file[scr_n], scr_file[scr_n - 1], 64);
                scr_art[scr_n] = at_art[l] + 1;
                cb_add(h, 17, at_name[l]);
            }
            continue;
        }
        scr_name(scr_file[scr_n], tmp);
        scr_art[scr_n] = 0;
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
    if (scr_art[i]) {                           /* " /s 2"                */
        scat(line, " ");
        num(line + slen(line), scr_art[i] - 1);
    }
    if (GuiWinExec(line, SW_SHOWNORMAL) < 32)
        GuiMessageBox(h, "Der Bildschirmschoner l\xE4\xDF" "t sich nicht starten.",
                      "Desktop", MB_OK | MB_ICONEXCLAMATION);
}
static void scr_en(HWND h)
{
    short i = cb_cur(h, 17);
    GuiEnableWindow(GuiGetDlgItem(h, 18), i > 0);
    GuiEnableWindow(GuiGetDlgItem(h, 19), i > 0);
    GuiEnableWindow(GuiGetDlgItem(h, 20), i > 0);
    GuiEnableWindow(GuiGetDlgItem(h, 23), i > 0 && scr_art[i]);
    GuiEnableWindow(GuiGetDlgItem(h, 24), i > 0 && scr_art[i]);
}

/* ---- Kennwort des Schoners (savepw.c) ---- */
static void pw_err(HWND h, const char *t, short id)
{
    GuiMessageBox(h, t, "Kennwort \xE4ndern", MB_OK | MB_ICONEXCLAMATION);
    GuiSetDlgItemText(h, id, "");
    GuiSetFocus(GuiGetDlgItem(h, id));
}
static long d_pw(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char p[PW_MAX + 1], q[PW_MAX + 1], hx[84];
    static BYTE salt[8], sum[32];
    static unsigned short now[4];
    short i;
    (void)lp;
    if (m == WM_INITDIALOG) {
        for (i = 11; i <= 13; i++)
            GuiSendDlgItemMessage(h, i, EM_LIMITTEXT, PW_MAX, 0);
        if (!pw_ok(0)) {
            GuiEnableWindow(GuiGetDlgItem(h, 11), 0);
            GuiSetFocus(GuiGetDlgItem(h, 12));
            return 0;
        }
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (wp == IDOK) {
        GuiGetDlgItemText(h, 11, p, sizeof(p));
        if (!pw_ok(p)) {
            pw_err(h, "Das alte Kennwort ist falsch.", 11);
            return 1;
        }
        GuiGetDlgItemText(h, 12, p, sizeof(p));
        GuiGetDlgItemText(h, 13, q, sizeof(q));
        for (i = 0; p[i] && p[i] == q[i]; i++)
            ;
        if (p[i] != q[i]) {
            pw_err(h, "Die beiden neuen Kennw\xF6rter sind verschieden.", 13);
            return 1;
        }
        if (!p[0])                              /* leer: keins mehr       */
            GuiWriteProfile(pw_ini, pw_sec, "Kennwort", 0);
        else {                                  /* Salz: Uhr und Zeiger   */
            POINT c;
            GuiGetCursorPos(&c);
            DosGetDateTime(now);
            for (i = 0; i < 4; i++)
                *(unsigned short *)(salt + i * 2) = now[i] ^ (WORD)(i & 1 ? c.x : c.y) << 5;
            pw_hash(salt, p, sum);
            pw_hex(hx, salt, 8);
            pw_hex(hx + 16, sum, 32);
            GuiWriteProfile(pw_ini, pw_sec, "Kennwort", hx);
        }
        for (i = 0; i < PW_MAX; i++)
            p[i] = q[i] = 0;
    }
    if (wp == IDOK || wp == IDCANCEL) {
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}
static void a_pw(HWND h)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 40, 60, 190, 92,
             "Kennwort \xE4ndern");
#define PWF(i, y, t) \
    LBL(8, y + 2, 82, t); \
    DlgItem(&d, 92, y, 90, 12, i, ES_PASSWORD | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "")
    PWF(11, 8, "&Altes Kennwort:");
    PWF(12, 26, "&Neues Kennwort:");
    PWF(13, 44, "&Wiederholen:");
    okcancel(&d, 70, 190);
    GuiDialogBox(tpl, d.n, h, d_pw, 0);
}

/* Zahl aus einem Eingabefeld; ausserhalb lo..hi Meldung und -1 */
static short zahl(HWND h, short id, short lo, short hi, const char *t)
{
    short v;
    GuiGetDlgItemText(h, id, tmp, 6);
    v = (short)atou(tmp);
    if (tmp[0] && v >= lo && v <= hi)
        return v;
    GuiMessageBox(h, t, "Desktop", MB_OK | MB_ICONEXCLAMATION);
    GuiSetFocus(GuiGetDlgItem(h, id));
    GuiSendDlgItemMessage(h, id, EM_SETSEL, 0, 0x7FFF0000UL);
    return -1;
}
static void feld(HWND h, short id, WORD v)
{
    num(tmp, v);
    GuiSetDlgItemText(h, id, tmp);
}
#ifndef FAPI32
static short o_cool, o_full, o_wrap, o_grid, o_ic, o_bw;    /* vorher     */
static void set_sp(WORD act, short v, short old)
{
    if (v != old)
        GuiSysParam(act, v, 0, 0, 1);
}
#endif

static long d_desk(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char keys[1024];
    WORD o;
    short i, k, c;
#ifndef FAPI32
    short g;
#endif
    switch (m) {
    case WM_INITDIALOG:
        center(h);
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
        k = GuiGetProfileInt(pw_ini, pw_sec, "Art", 1) & 3;
        for (i = scr_n - 1; i > 0 && !(s_eq(scr_file[i], tmp) &&
                                      (!scr_art[i] || scr_art[i] == k + 1)); i--)
            ;
        if (!i && tmp[0] && tmp[0] != '(' && scr_n < NSCR) {
            i = scr_n++;
            scr_art[i] = 0;
            scpy(scr_file[i], tmp, 64);
            cb_add(h, 17, tmp);
        }
        cb_set(h, 17, i);
        scr_en(h);
        GuiCheckDlgButton(h, 23, GuiGetProfileInt(pw_ini, pw_sec, "Schutz", 0) != 0);
        feld(h, 18, (GuiGetProfileInt("WIN.INI", "windows", "ScreenSaveTimeOut", 300) + 59) / 60);
#ifndef FAPI32
        GuiCheckDlgButton(h, 30, o_cool);
        GuiCheckDlgButton(h, 31, o_full);
        GuiCheckDlgButton(h, 32, o_wrap);
        feld(h, 33, o_bw);
        feld(h, 34, o_grid);
        feld(h, 35, o_ic);
        sb_init(h, 21, 0, 11, (1300 - bl_ms) / 100);
        GuiSetTimer(h, 1, bl_ms);
#endif
        return 1;
    case WM_USER:                               /* Muster von Hand        */
        cb_set(h, 11, -1);
        return 1;
#ifndef FAPI32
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
#endif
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
    case 24: a_pw(h); return 1;
    case IDOK:
        scr_cur = cb_cur(h, 17);
        k = 1;
        if (scr_cur > 0 && (k = zahl(h, 18, 1, 99, "Bitte 1 bis 99 Minuten angeben.")) < 0)
            return 1;
#ifndef FAPI32
        i = zahl(h, 33, 1, 20, "Die Rahmenbreite geht von 1 bis 20 Punkten.");
        if (i < 0)
            return 1;
        o = (WORD)i;
        i = zahl(h, 34, 0, 49, "Das Raster geht von 0 (aus) bis 49.");
        if (i < 0)
            return 1;
        g = i;
        i = zahl(h, 35, 72, 512, "Der Abstand der Symbole geht von 72 bis 512 Punkten.");
        if (i < 0)
            return 1;
#endif
        c = scr_cur > 0 && scr_art[scr_cur] && GuiIsDlgButtonChecked(h, 23);
        if (c && !pw_ok(0)) {                   /* Schutz ohne Kennwort   */
            a_pw(h);
            if (!pw_ok(0))
                return 1;
        }
        if (scr_cur > 0) {
            GuiSysParam(SPI_SETSCREENSAVETIMEOUT, k * 60, 0, 0, 1);
            if (scr_art[scr_cur]) {
                num(tmp, scr_art[scr_cur] - 1);
                GuiWriteProfile(pw_ini, pw_sec, "Art", tmp);
                GuiWriteProfile(pw_ini, pw_sec, "Schutz", c ? "1" : "0");
            }
        }
        wp_neu = GuiIsDlgButtonChecked(h, 14) != 0;
#ifndef FAPI32
        set_sp(SPI_SETGRIDGRANULARITY, g, o_grid);
        set_sp(SPI_ICONHORIZONTALSPACING, i, o_ic);
        set_sp(SPI_SETFASTTASKSWITCH, GuiIsDlgButtonChecked(h, 30) != 0, o_cool);
        set_sp(SPI_SETDRAGFULLWINDOWS, GuiIsDlgButtonChecked(h, 31) != 0, o_full);
        set_sp(SPI_SETICONTITLEWRAP, GuiIsDlgButtonChecked(h, 32) != 0, o_wrap);
        if ((short)o != o_bw) {
            GuiSysParam(SPI_SETBORDER, o, 0, 0, 1);
            GuiMessageBox(h, "Die Rahmenbreite gilt nach dem Neustart der Oberfl\xE4" "che.",
                          "Desktop", MB_OK | MB_ICONINFORMATION);
        }
#endif
        /* weiter */
    case IDCANCEL:
        GuiKillTimer(h, 1);
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

#ifdef FAPI32
#define DESK_H  128
#else
#define DESK_H  218
#endif
static void a_desk(void)
{
    struct dlgb d;
    static BYTE reg;
#ifndef FAPI32
    WORD b = GuiGetProfileInt("WIN.INI", "windows", "CursorBlinkRate", 530);
    bl_ms = b < 200 ? 200 : b > 1300 ? 1300 : b;
#endif
    GuiGetProfile("WIN.INI", "Desktop", "Pattern", "", tmp, 80);
    dp_on = (BYTE)pat_get(tmp);
    GuiGetProfile("WIN.INI", "Desktop", "Wallpaper", "", dp_wall, sizeof(dp_wall));
    if (dp_wall[0] == '(')
        dp_wall[0] = 0;
#ifndef FAPI32
    o_cool = GuiGetProfileInt("WIN.INI", "windows", "CoolSwitch", 1) != 0;
    o_full = GuiGetProfileInt("WIN.INI", "Desktop", "DragFullWindows", 0) != 0;
    o_wrap = GuiGetProfileInt("WIN.INI", "Desktop", "IconTitleWrap", 1) != 0;
    o_grid = GuiGetProfileInt("WIN.INI", "Desktop", "GridGranularity", 0);
    o_ic = GuiGetSystemMetrics(SM_CXICONSPACING);
    o_bw = GuiGetProfileInt("WIN.INI", "windows", "BorderWidth", 3);
#endif
    if (!reg) {
        GuiRegisterClass("CpMuster", desk_must, 0, 0, 0, 0);
#ifndef FAPI32
        GuiRegisterClass("CpBlink", desk_blink, 0, 0, 0, 0);
#endif
        reg = 1;
    }
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 4, 4, 308, DESK_H,
             "Desktop");
#define BOX(x, y, w, h, t) DlgItem(&d, x, y, w, h, 0xFFFF, BS_GROUPBOX, "BUTTON", t)
#define CHK(x, y, w, id, t) \
    DlgItem(&d, x, y, w, 12, id, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON", t)
#define PSH(x, y, w, id, t) \
    DlgItem(&d, x, y, w, 14, id, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", t)
#define ZAHL(x, y, w, id) \
    DlgItem(&d, x, y, w, 12, id, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "")
    BOX(4, 2, 146, 52, "Muster\0");
    DlgItem(&d, 10, 14, 68, 90, 11, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    LBL(10, 32, 68, "Rechts Punkte");
    LBL(10, 41, 68, "anklicken");
    DlgItem(&d, 82, 14, 62, 36, 12, 0, "CpMuster", "");
    BOX(156, 2, 148, 52, "Hintergrundbild");
    DlgItem(&d, 162, 14, 70, 90, 13, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    PSH(236, 13, 62, 15, "D&urchsuchen...");
    CHK(162, 29, 60, 14, "&Kacheln");
    DlgItem(&d, 162, 42, 138, 10, 16, SS_LEFT, "STATIC", "");
    BOX(4, 56, 300, 46, "Bildschirmschoner");
    LBL(10, 70, 34, "Na&me:");
    DlgItem(&d, 46, 68, 118, 90, 17, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    PSH(170, 67, 62, 20, "&Einrichten...");
    PSH(236, 67, 62, 19, "&Test");
    LBL(10, 87, 34, "&Start in");
    ZAHL(46, 85, 24, 18);
    LBL(74, 87, 34, "Minuten");
    CHK(112, 85, 118, 23, "Kennwort beim &Beenden");
    PSH(236, 84, 62, 24, "Kennw&ort...");
#ifndef FAPI32
    BOX(4, 104, 146, 60, "Fenster");
    CHK(10, 114, 136, 30, "Schnelle &Alt+Tab-Umschaltung");
    CHK(10, 128, 136, 31, "Fenster aus&gef\xFCllt ziehen");
    LBL(10, 147, 32, "&Rahmen:");
    ZAHL(44, 145, 22, 33);
    LBL(80, 147, 36, "Raster &x 8:");
    ZAHL(122, 145, 22, 34);
    BOX(156, 104, 148, 60, "Symbole");
    LBL(162, 118, 40, "Abstan&d:");
    ZAHL(204, 116, 28, 35);
    LBL(236, 118, 50, "Punkte");
    CHK(162, 134, 136, 32, "Bes&chreibung umbrechen");
    BOX(4, 166, 300, 26, "B&linkrate der Schreibmarke");
    LBL(10, 177, 34, "Langsam");
    DlgItem(&d, 46, 177, 176, 10, 21, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    LBL(228, 177, 34, "Schnell");
    DlgItem(&d, 276, 176, 12, 12, 22, 0, "CpBlink", "");
#endif
    okcancel(&d, DESK_H - 20, 308);
    if (GuiDialogBox(tpl, d.n, 0, d_desk, 0) != IDOK)
        return;
    pat_str(line);
    GuiSysParam(SPI_SETDESKPATTERN, 0, line, slen(line) + 1, 1);
    GuiWriteProfile("WIN.INI", "Desktop", "TileWallpaper", wp_neu ? "1" : "0");
    if (!dp_wall[0])
        scpy(dp_wall, "(None)", 8);
    GuiSysParam(SPI_SETDESKWALLPAPER, 0, dp_wall, slen(dp_wall) + 1, 3);
    GuiWriteProfile("SYSTEM.INI", "boot", "SCRNSAVE.EXE", scr_cur > 0 ? scr_file[scr_cur] : 0);
    GuiSysParam(SPI_SETSCREENSAVEACTIVE, scr_cur > 0, 0, 0, 1);
#ifndef FAPI32
    win_int("CursorBlinkRate", bl_ms);
    GuiSetCaretBlinkTime(bl_ms);
#endif
}

