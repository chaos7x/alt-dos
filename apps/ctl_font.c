/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ctl_font.c - Bereich "Schriftarten", per #include in task_ctldesk.c:
 * Liste, Muster, Erklaerung, Groesse der Datei, Laden/Entfernen und die
 * Schalter "TrueType..." (WIN.INI [TrueType] TTEnable=, TTOnly=).
 */
/* ---- Schriftarten ------------------------------------------------------- */
/* Liste wie die Systemsteuerung von Windows 3.1: Anzeigename mit Art,
   z. B. "Arial Fett (TrueType)", nicht der Dateiname (vom Nutzer
   gemeldet). Quellen: TrueType-/OpenType-Dateien in \DOS\FONTS (Name aus
   der Tabelle 'name' der Datei: vollstaendiger Name, nameID 4, sonst
   Familie, nameID 1; Microsoft UTF-16BE vor Macintosh, Deutsch vor
   Englisch) und die Eintraege in WIN.INI [fonts] (Schluessel ist schon der
   Anzeigename, z. B. von Windows oder Office eingetragen). Die Liste ist
   sortiert; je Eintrag haelt LB_SETITEMDATA die Stelle in f_pool: Groesse
   der Datei (4 Byte) und Dateiname in \DOS\FONTS bzw. mit F_INI (Groesse 0)
   der Schluessel in [fonts]. Entfernen
   loescht die Datei bzw. nur den Schluessel (wie Windows 3.1 ohne
   "Schriftdatei auch loeschen"). */
#define F_POOL  12000                   /* GUI.EXE fuehrt bis 240 Schnitte */
#define F_INI   0x8000
static char f_dir[80], f_pool[F_POOL], f_keys[8192];
static WORD f_used;
static BYTE f_buf[256];
static short f_stil;                    /* f_ttname: head.macStyle        */
#define F_NAME(o) (f_pool + (o) + 4)

static WORD f_be16(const BYTE *p) { return (WORD)p[0] << 8 | p[1]; }
static int f_at(short h, unsigned long pos, BYTE *b, WORD n)
{
    return FAPI_FAILED(DosSeek(h, &pos)) || DosRead(h, b, n) != n;
}

/* Anzeigename aus der Tabelle 'name' einer TrueType-Datei -> out (ANSI),
   0 = gefunden; fam: Familie (nameID 1) und dazu f_stil (1 fett, 2 kursiv) */
static int f_ttname(const char *path, char *out, WORD n, BOOL fam)
{
    short h;
    WORD i, k, c, nt, so, best = 0, bl = 0, bo = 0, pid, lang, id, sc;
    unsigned long o = 0;
    out[0] = 0;
    if (FAPI_FAILED(h = DosOpen(path)))
        return -1;
    if (f_at(h, 0, f_buf, 12))
        goto aus;
    nt = f_be16(f_buf + 4);                     /* Tabellenverzeichnis    */
    f_stil = 0;
    for (i = 0; i < nt && i < 64 && !o; i++) {  /* 'head' steht vor 'name' */
        if (f_at(h, 12 + (WORD)(i * 16), f_buf, 16))
            goto aus;
        if (f_buf[0] == 'n' && f_buf[1] == 'a' && f_buf[2] == 'm' && f_buf[3] == 'e')
            o = (unsigned long)f_be16(f_buf + 8) << 16 | f_be16(f_buf + 10);
        if (fam && f_buf[0] == 'h' && f_buf[1] == 'e' && f_buf[2] == 'a' && f_buf[3] == 'd') {
            if (f_at(h, ((unsigned long)f_be16(f_buf + 8) << 16 | f_be16(f_buf + 10)) + 44,
                     f_buf, 2))
                goto aus;
            f_stil = f_buf[1] & 3;
        }
    }
    if (!o || f_at(h, o, f_buf, 6))
        goto aus;
    c = f_be16(f_buf + 2);
    so = f_be16(f_buf + 4);
    for (i = 0; i < c && i < 300; i += k) {     /* Saetze zu je 12 Byte   */
        k = c - i < 20 ? c - i : 20;
        if (f_at(h, o + 6 + (WORD)(i * 12), f_buf, k * 12))
            goto aus;
        for (nt = 0; nt < k; nt++) {
            const BYTE *r = f_buf + nt * 12;
            pid = f_be16(r);
            lang = f_be16(r + 4);
            id = f_be16(r + 6);
            if (id != 1 && (fam || id != 4))
                continue;
            if (pid == 3)                       /* Microsoft, UTF-16BE    */
                sc = lang == 0x0407 ? 6 : lang == 0x0409 ? 5 : 4;
            else if (pid == 1 && !f_be16(r + 2))
                sc = 2;                         /* Macintosh Roman        */
            else
                continue;
            if (id == 4)                        /* voller Name zuerst     */
                sc += 8;
            if (sc > best) {
                best = sc; bl = f_be16(r + 8); bo = f_be16(r + 10);
            }
        }
    }
    if (!best)
        goto aus;
    if (bl > sizeof(f_buf))
        bl = sizeof(f_buf);
    if (f_at(h, o + so + bo, f_buf, bl))
        goto aus;
    pid = (best & 7) >= 4;                      /* UTF-16BE               */
    for (i = k = 0; i < bl && k + 1 < n; i += pid ? 2 : 1) {
        WORD u = pid ? f_be16(f_buf + i) : f_buf[i];
        if (!pid && u >= 0x80)
            u = '?';                            /* Mac Roman ausserhalb ASCII */
        else if (u == 0x2019)
            u = '\'';
        else if (u > 0xFF)
            u = '?';
        if (u >= 0x20)
            out[k++] = (char)u;
    }
    out[k] = 0;
aus:
    DosClose(h);
    return out[0] ? 0 : -1;
}

/* Eintrag in die Liste, s merkt sich die Stelle (Datei bzw. Schluessel) */
static void f_add(HWND h, const char *txt, const char *s, WORD flag, DWORD size)
{
    WORD l = slen(s) + 5;
    long i;
    if (f_used + l > F_POOL)
        return;
    *(DWORD *)(f_pool + f_used) = size;
    scpy(F_NAME(f_used), s, l);
    i = GuiSendMessageStr(GuiGetDlgItem(h, 11), LB_ADDSTRING, 0, txt);
    if (i >= 0)
        GuiSendDlgItemMessage(h, 11, LB_SETITEMDATA, (WORD)i, f_used | flag);
    f_used += l;
}

/* Dateiname ohne Pfad */
static const char *f_base(const char *p)
{
    const char *b = p;
    for (; *p; p++)
        if (*p == '\\' || *p == ':')
            b = p + 1;
    return b;
}
static void f_fill(HWND h)
{
    WORD n, l, c = 0, o;
    const char *x;
    GuiSendDlgItemMessage(h, 11, LB_RESETCONTENT, 0, 0);
    f_used = 0;
    /* DosFindEntry nimmt ein Verzeichnis, kein Muster (vorher stand hier
       \\*.TTF - die Liste blieb immer leer, vom Nutzer gemeldet) */
    for (n = 0; c < 500 && !FAPI_FAILED(DosFindEntry(&fe, n, f_dir)); n++) {
        if (fe.attr & 0x18)                     /* Verzeichnis, Bezeichnung */
            continue;
        l = slen(fe.name);
        if (l < 5 || fe.name[l - 4] != '.')
            continue;
        x = fe.name + l - 3;
        if (!((upc(x[0]) == 'T' || upc(x[0]) == 'O') && upc(x[1]) == 'T' &&
              upc(x[2]) == 'F'))                /* TrueType und OpenType  */
            continue;
        scpy(tmp, f_dir, sizeof(tmp));
        scat(tmp, "\\");
        scat(tmp, fe.name);
        if (f_ttname(tmp, line, 120, 0)) {         /* keine Namenstabelle    */
            GuiOemToAnsi(fe.name, line);
            line[120] = 0;
        }
        scat(line, " (TrueType)");             /* auch .OTF: nur mit TrueType-Umrissen */
        f_add(h, line, fe.name, 0, fe.size);
        c++;
    }
    /* WIN.INI [fonts]: Schluessel = Anzeigename; schon oben gezeigte
       Dateien aus \DOS\FONTS nicht doppelt */
    f_keys[0] = f_keys[1] = 0;
    GuiGetProfile("WIN.INI", "fonts", 0, "", f_keys, sizeof(f_keys) - 1);
    for (o = 0; o < sizeof(f_keys) - 1 && f_keys[o] && c < 800; o += slen(f_keys + o) + 1) {
        GuiGetProfile("WIN.INI", "fonts", f_keys + o, "", tmp, sizeof(tmp));
        if (!tmp[0])
            continue;
        x = f_base(tmp);
        for (n = 0; n < f_used; n += slen(F_NAME(n)) + 5)
            if (s_eq(F_NAME(n), x))
                break;
        if (n < f_used)
            continue;
        f_add(h, f_keys + o, f_keys + o, F_INI, 0);
        c++;
    }
    if (!c)
        lb_add(h, 11, "(keine - Core Fonts laden)");
}

/* Datei zu einem Eintrag aus [fonts] -> tmp (OEM), Groesse; ohne Pfad im
   Systemverzeichnis, sonst im Windows-Verzeichnis. Statt der .FOT von
   Windows zaehlt die .TTF daneben. 0 = nicht gefunden */
static DWORD f_find(const char *name)
{
    static char f[128];
    WORD n, i, k;
    short w;
    for (w = 0; w < 4; w++) {
        const char *b = f_base(name);
        if (b != name) {
            scpy(f, name, sizeof(f));
            f[b - name - 1] = 0;
            if (f[1] == ':' && !f[2])
                scat(f, "\\");
        } else {
            scpy(f, windir, sizeof(f));
            if (!(w & 1))
                scat(f, "\\SYSTEM");
        }
        GuiAnsiToOem(f, f);
        scpy(tmp, b, 80);
        GuiAnsiToOem(tmp, tmp);
        i = slen(tmp);
        if (w < 2 && i > 4) {                   /* erst X.TTF             */
            if (!s_eq(tmp + i - 4, ".FOT"))
                continue;
            scpy(tmp + i - 4, ".TTF", 5);
        }
        for (n = 0; !FAPI_FAILED(DosFindEntry(&fe, n, f)); n++)
            if (!(fe.attr & 0x18) && s_eq(fe.name, tmp)) {
                k = slen(f);
                scpy(tmp, f, sizeof(tmp));
                if (k && f[k - 1] != '\\')
                    scat(tmp, "\\");
                scat(tmp, fe.name);
                return fe.size;
            }
    }
    tmp[0] = 0;
    return 0;
}

/* Muster, Erklaerung und Groesse zum markierten Eintrag */
static HFONT f_mus;
static void f_show(HWND h)
{
    static LOGFONT lf;
    HFONT neu = 0;
    HWND c = GuiGetDlgItem(h, 12);
    short i = lb_cur(h, 11), k;
    WORD d;
    DWORD g = 0;
    const char *e = "";
    lf.lfFaceName[0] = 0;
    lf.lfWeight = 400;
    lf.lfItalic = 0;
    d = i < 0 ? 0xFFFF : (WORD)GuiSendDlgItemMessage(h, 11, LB_GETITEMDATA, i, 0);
    if ((d & ~F_INI) < f_used) {
        if (d & F_INI) {
            GuiGetProfile("WIN.INI", "fonts", F_NAME(d & ~F_INI), "", line, 100);
            g = f_find(line);
        } else {
            scpy(tmp, f_dir, sizeof(tmp));
            scat(tmp, "\\");
            scat(tmp, F_NAME(d));
            g = *(DWORD *)(f_pool + d);
        }
        k = slen(tmp);
        if (k > 4 && upc(tmp[k - 3]) != 'F' &&
            !f_ttname(tmp, lf.lfFaceName, sizeof(lf.lfFaceName), 1)) {
            lf.lfWeight = f_stil & 1 ? 700 : 400;
            lf.lfItalic = f_stil >> 1;
            e = "Skalierbare Schrift: Bildschirm und Drucker zeigen sie in jeder "
                "Gr\xF6\xDF" "e gleich.";
        } else {                                /* "MS Serif 8,10,12 (...)" */
            const char *s = F_NAME(d & ~F_INI);
            for (k = 0; s[k] && s[k] != '(' && !(s[k] >= '0' && s[k] <= '9') && k < 31; k++)
                lf.lfFaceName[k] = s[k];
            while (k && lf.lfFaceName[k - 1] == ' ')
                k--;
            lf.lfFaceName[k] = 0;
            e = "Rasterschrift: Es gibt sie nur in festen Gr\xF6\xDF" "en, sie ist f\xFCr den "
                "Bildschirm gedacht.";
        }
        lf.lfHeight = -24;
        neu = GuiCreateFontIndirect(&lf);
    }
    GuiSendMessage(c, WM_SETFONT, neu, 0);
    GuiSetDlgItemText(h, 12, neu ? "AaBbCcXxYyZz 123" : "");
    if (f_mus)
        GuiDeleteObject(f_mus);
    f_mus = neu;
    GuiSetDlgItemText(h, 13, e);
    line[0] = 0;
    if (g) {
        scpy(line, "Gr\xF6\xDF" "e auf dem Datentr\xE4" "ger: ", sizeof(line));
        g = (g + 1023) >> 10;
        num(line + slen(line), g > 65535UL ? 65535U : (WORD)g);
        scat(line, " KB");
    }
    GuiSetDlgItemText(h, 14, line);
    GuiEnableWindow(GuiGetDlgItem(h, 22), neu != 0);
}

#ifdef FAPI32
/* ---- "Laden...": eine .TTF nach \DOS\FONTS kopieren ---- */
static void f_load(HWND h)
{
    int r;
    line[0] = 0;
    if (!GuiFileDialog(h, 0, "Schriftart laden", "TrueType (*.TTF)|*.TTF", line, 200) ||
        !line[0])
        return;
    GuiAnsiToOem(line, line);
    scpy(tmp, f_dir, sizeof(tmp));
    scat(tmp, "\\");
    scat(tmp, f_base(line));
    if (s_eq(line, tmp))
        return;
    if (f_ttname(line, tmp + 150, 100, 0)) {
        GuiMessageBox(h, "Das ist keine TrueType-Schrift.", "Schriftarten",
                      MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    r = copy_file(line, tmp);
    GuiFontRescan();
    if (r)
        GuiMessageBox(h, "Die Schrift lie\xDF sich nicht kopieren.", "Schriftarten",
                      MB_OK | MB_ICONEXCLAMATION);
    f_fill(h);
}
#else
/* ---- "TrueType..." ---- */
static long d_tt(HWND h, WORD m, WORD wp, DWORD lp)
{
    short a, b;
    (void)lp;
    if (m == WM_INITDIALOG) {
        a = GuiGetProfileInt("WIN.INI", "TrueType", "TTEnable", 1) != 0;
        GuiCheckDlgButton(h, 11, a);
        GuiCheckDlgButton(h, 12, GuiGetProfileInt("WIN.INI", "TrueType", "TTOnly", 0) != 0);
        GuiEnableWindow(GuiGetDlgItem(h, 12), a);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    a = GuiIsDlgButtonChecked(h, 11) != 0;
    if (wp == 11) {
        GuiEnableWindow(GuiGetDlgItem(h, 12), a);
        return 1;
    }
    if (wp == IDOK) {
        b = a && GuiIsDlgButtonChecked(h, 12);
        if (a != (GuiGetProfileInt("WIN.INI", "TrueType", "TTEnable", 1) != 0))
            GuiMessageBox(h, "Die \xC4nderung gilt nach dem Neustart der Oberfl\xE4" "che.",
                          "TrueType", MB_OK | MB_ICONINFORMATION);
        GuiWriteProfile("WIN.INI", "TrueType", "TTEnable", a ? "1" : "0");
        GuiWriteProfile("WIN.INI", "TrueType", "TTOnly", b ? "1" : "0");
    }
    if (wp == IDOK || wp == IDCANCEL)
        GuiEndDialog(h, wp);
    return 1;
}
static void a_tt(HWND h)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 20, 40, 200, 64,
             "TrueType");
    DlgItem(&d, 8, 8, 184, 12, 11, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "TrueType-Schriften &verwenden");
    DlgItem(&d, 8, 22, 184, 12, 12, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "&Nur TrueType-Schriften anbieten");
    okcancel(&d, 44, 200);
    GuiDialogBox(tpl, d.n, h, d_tt, 0);
}

#endif

static long d_schr(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    WORD d;
    if (m == WM_INITDIALOG) {
        center(h);
        f_fill(h);
        GuiSendDlgItemMessage(h, 11, LB_SETCURSEL, 0, 0);
        f_show(h);
        return 1;
    }
    if (m == WM_COMMAND && wp == 11 && HIWORD(lp) == LBN_SELCHANGE) {
        f_show(h);
        return 1;
    }
#ifdef FAPI32
    if (m == WM_COMMAND && wp == 21) {
        f_load(h);
        GuiSendDlgItemMessage(h, 11, LB_SETCURSEL, 0, 0);
        f_show(h);
        return 1;
    }
#else
    if (m == WM_COMMAND && wp == 23) {
        a_tt(h);
        return 1;
    }
    if (m == WM_COMMAND && wp == 21) {          /* Core Fonts laden       */
        if (GuiWinExec("COREFONT.EXE", SW_SHOWNORMAL) < 32)
            GuiMessageBox(h, "COREFONT.EXE fehlt (Setup-Diskette 3).", "Schriftarten",
                          MB_OK | MB_ICONEXCLAMATION);
        return 1;
    }
#endif
    if (m == WM_COMMAND && wp == 22) {          /* entfernen              */
        if ((i = lb_cur(h, 11)) < 0)
            return 1;
        GuiSendMessageBuf(GuiGetDlgItem(h, 11), LB_GETTEXT, i, tmp, 120, 1);
        if (tmp[0] == '(')
            return 1;
        d = (WORD)GuiSendDlgItemMessage(h, 11, LB_GETITEMDATA, i, 0);
        if ((d & ~F_INI) >= f_used)
            return 1;
        scpy(line, "Schriftart ", sizeof(line));
        scat(line, tmp);
        if (d & F_INI)
            scat(line, " aus WIN.INI [fonts] entfernen?");
        else {
            scat(line, " entfernen?\nDie Datei ");
            GuiOemToAnsi(F_NAME(d), tmp);
            scat(line, tmp);
            scat(line, " wird gel\xF6scht.");
        }
        if (GuiMessageBox(h, line, "Schriftarten", MB_YESNO | MB_ICONEXCLAMATION) != IDYES)
            return 1;
        if (d & F_INI)
            GuiWriteProfile("WIN.INI", "fonts", F_NAME(d & ~F_INI), 0);
        else {
            scpy(line, f_dir, sizeof(line));
            scat(line, "\\");
            scat(line, F_NAME(d));
#ifdef FAPI32                                   /* das Muster haelt sie offen */
            GuiFontRescan();
#endif
            if (FAPI_FAILED(DosDelete(line)))
                GuiMessageBox(h, "Die Datei ist in Benutzung (Oberfl\xE4" "che neu starten).",
                              "Schriftarten", MB_OK | MB_ICONEXCLAMATION);
        }
        f_fill(h);
        GuiSendDlgItemMessage(h, 11, LB_SETCURSEL, i ? i - 1 : 0, 0);
        f_show(h);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        GuiEndDialog(h, wp);                    /* f_mus gibt GuiTerm frei */
        return 1;
    }
    return 0;
}

static void a_schr(void)
{
    struct dlgb d;
    scpy(f_dir, "C:\\DOS\\FONTS", sizeof(f_dir));
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", tmp, sizeof(tmp))) && tmp[1] == ':')
        f_dir[0] = tmp[0];
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 40, 10, 250, 198,
             "Schriftarten");
    LBL(8, 6, 160, "&Installierte Schriftarten:");
    DlgItem(&d, 8, 18, 172, 84, 11, LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP | LBS_SORT,
            "LISTBOX", "");
    DlgItem(&d, 188, 18, 54, 14, 21, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Laden...");
    DlgItem(&d, 188, 36, 54, 14, 22, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Entfernen");
#ifndef FAPI32
    DlgItem(&d, 188, 54, 54, 14, 23, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&TrueType...");
#endif
    DlgItem(&d, 188, 88, 54, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "Schlie\xDF" "en");
    DlgItem(&d, 4, 104, 242, 62, 0xFFFF, BS_GROUPBOX, "BUTTON", "Muster\0");
    DlgItem(&d, 12, 115, 226, 24, 12, SS_CENTER, "STATIC", "");
    DlgItem(&d, 12, 142, 226, 20, 13, SS_LEFT, "STATIC", "");
    DlgItem(&d, 8, 170, 234, 10, 14, SS_LEFT, "STATIC", "");
#ifdef FAPI32
    LBL(8, 184, 234, "Programme sehen neue Schriften, wenn sie danach starten.");
#else
    LBL(8, 184, 234, "Neue Schriften gelten nach dem Neustart der Oberfl\xE4" "che.");
#endif
    GuiDialogBox(tpl, d.n, 0, d_schr, 0);
}

