/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ctl_svc.c - Bereich "Dienste", per #include in task_ctlsys.c (25.12.2026,
 * docs/GUI-NATIV.md "Ausbau 6.8"): Programme, die ohne Fenster nebenher
 * laufen (Liste: svc_list.c). Starten und Beenden wirkt gleich, "Beim Systemstart
 * starten" setzt bzw. entfernt das REM vor der Zeile.
 */
static short sv_cur;

static void sv_show(HWND h, BOOL alles)
{
    WORD t = sv_pid(sv_cur);
    short f = sv[sv_cur].def;
    if (alles) {
        GuiSetDlgItemText(h, 12, f >= 0 ? sv_def[f].info : "Eintrag RUN= in der CONFIG.SYS.");
        scpy(tmp, "Befehl: ", sizeof(tmp));
        scat(tmp, sv[sv_cur].cmd);
        GuiOemToAnsi(tmp, tmp);
        GuiSetDlgItemText(h, 13, tmp);
        chk(h, 17, sv[sv_cur].neu);
    }
    set_if(h, 14, t ? "Zustand: gestartet" : "Zustand: beendet");
    f = f >= 0 && (sv_def[f].fl & SVF_BLEIBT);
    if (GuiIsWindowEnabled(GuiGetDlgItem(h, 15)) != !t)
        en(h, 15, !t);
    if (GuiIsWindowEnabled(GuiGetDlgItem(h, 16)) != (t && !f))
        en(h, 16, t && !f);
}
/* Zeilen der CONFIG.SYS nach neu[] umstellen */
static void sv_save(void)
{
    WORD i, z, last;
    short k, r, hit;
    for (k = 0; k < sv_n; k++) {
        if (sv[k].neu == sv[k].an)
            continue;
        for (i = last = 0, hit = 0; i < cfg_n; i = cfg_next(z)) {
            z = cfg_eol(i);
            if (!(r = sv_line(i, z)))
                continue;
            last = cfg_next(z);
            if (sv_find(line) != k)
                continue;
            if (sv[k].neu && r == 2) {
                cfg_repl(i, i + 4, "");
                hit = 1;
                break;
            }
            if (!sv[k].neu && r == 1) {         /* auch doppelte Zeilen   */
                cfg_repl(i, i, "REM ");
                z += 4;
            }
        }
        if (!sv[k].neu || hit)
            continue;
        if (!last)
            last = cfg_n;
        if (last && CFGB[last - 1] != '\n') {
            cfg_repl(last, last, "\r\n");
            last += 2;
        }
        scpy(line, "RUN=", sizeof(line));
        scat(line, sv[k].cmd);
        scat(line, "\r\n");
        cfg_repl(last, last, line);
    }
}

static long d_svc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i, n;
    WORD t;
    switch (m) {
    case WM_INITDIALOG:
        center(h);
        for (i = 0; i < sv_n; i++)
            GuiSendMessageStr(GuiGetDlgItem(h, 11), LB_ADDSTRING, 0,
                              sv[i].def >= 0 ? sv_def[sv[i].def].name : sv[i].prog);
        GuiSendDlgItemMessage(h, 11, LB_SETCURSEL, 0, 0);
        sv_show(h, 1);
        GuiSetTimer(h, 1, 1000);
        return 1;
    case WM_TIMER:
        sv_show(h, 0);
        return 1;
    case WM_COMMAND:
        break;
    default:
        return 0;
    }
    switch (wp) {
    case 11:
        if (HIWORD(lp) == LBN_SELCHANGE &&
            (i = (short)GuiSendDlgItemMessage(h, 11, LB_GETCURSEL, 0, 0)) >= 0) {
            sv_cur = i;
            sv_show(h, 1);
        }
        return 1;
    case 15:                                    /* Starten                */
        if (!sv_path(sv_cur) || DosExecPgm(tmp, EXEC_DETACH))
            warn(h, "Der Dienst l\xE4\xDF" "t sich nicht starten.", 0);
        else {
            DosSleep(1000);
            if (!sv_pid(sv_cur))
                GuiMessageBox(h, "Der Dienst ist schon wieder zu Ende: Er hat nichts zu tun, "
                              "oder ihm fehlt etwas.", title, MB_OK | MB_ICONINFORMATION);
        }
        sv_show(h, 0);
        return 1;
    case 16:                                    /* Beenden                */
        t = sv_pid(sv_cur);
        if (t && FAPI_FAILED(DosProc(PROC_KILL, t - 1, tmp)))
            warn(h, "Der Dienst l\xE4\xDF" "t sich nicht beenden.", 0);
        DosSleep(200);
        sv_show(h, 0);
        return 1;
    case 17:
        sv[sv_cur].neu = (BYTE)is(h, 17);
        return 1;
    case IDOK:
        for (i = n = 0; i < sv_n; i++)
            n += sv[i].neu;
        if (n > NRUNMAX) {
            warn(h, "Beim Systemstart gehen h\xF6" "chstens 8 Dienste.", 0);
            return 1;
        }
        /* weiter */
    case IDCANCEL:
        GuiKillTimer(h, 1);
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void a_svc(void)
{
    struct dlgb d;
    title = "Dienste\0";
    if (!cfg_load()) {
        warn(0, "Die CONFIG.SYS l\xE4\xDFt sich nicht lesen.", 0);
        return;
    }
    sv_load();
    if (!sv_n) {
        warn(0, "Es ist kein Dienst eingerichtet.", 0);
        cfg_free();
        return;
    }
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 30, 20, 280, 150, title);
    LBL(8, 6, 100, "&Dienste:");
    DlgItem(&d, 8, 17, 104, 104, 11, LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP,
            "LISTBOX", "");
    DlgItem(&d, 120, 17, 152, 40, 12, SS_LEFT, "STATIC", "");
    DlgItem(&d, 120, 60, 152, 10, 13, SS_LEFT, "STATIC", "");
    DlgItem(&d, 120, 73, 152, 10, 14, SS_LEFT, "STATIC", "");
    DlgItem(&d, 120, 88, 50, 14, 15, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Starten");
    DlgItem(&d, 176, 88, 50, 14, 16, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Beenden");
    DlgItem(&d, 120, 108, 152, 12, 17, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "Beim S&ystemstart starten");
    okcancel(&d, 130, 280);
    if (GuiDialogBox(tpl, d.n, 0, d_svc, 0) != IDOK) {
        cfg_free();
        return;
    }
    sv_save();
    finish(0, 0);
}
