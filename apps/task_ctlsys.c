/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CTLSYS - Bereiche "System", "Netzwerk", "Konsole" und "Dienste" der
 * Systemsteuerung
 * (docs/GUI-NATIV.md "Ausbau 6.7, Stufe 2"). Eigenes Programm, weil
 * CONTROL.EXE an der Groessengrenze liegt; CONTROL startet es.
 *   CTLSYS SYSTEM     Auslagerungsdatei (SWAPPATH=), Platten-Cache (CACHE=),
 *                     Sprache der Programme (SET LANG=), Knopf zum Geraete-
 *                     Manager (DEVMGR.EXE) und zum Bearbeiten der
 *                     CONFIG.SYS (CFGEDIT.EXE) - alles nur 6.x
 *   CTLSYS NETZWERK   Zustand der Karten, DHCP erneuern/freigeben; feste
 *                     Adresse, DNS, Firewall, IPv6 in der Zeile
 *                     DEVICE=TCPIP.SYS, Rechnername (/HOST:, HOSTNAME.EXE);
 *                     Knopf "Domaene": beitreten/austreten ueber KINIT und
 *                     DOMJOIN, Anmeldung beim Start (LOGON in AUTOEXEC.CMD)
 *   CTLSYS KONSOLE    Vorgaben fuer CONHOST-Fenster (ctl_con.c, seit 6.8)
 *   CTLSYS DIENSTE    RUN=-Programme starten, beenden, abschalten (ctl_svc.c)
 * 7.x (FAPI32): ohne SYSTEM (nichts auszulagern, Cache regelt der Kernel); NETZWERK
 * schreibt die Zeile RUN=DHCP.EXE und SET HOSTNAME=, Adressen gelten dort sofort.
 * Was in der CONFIG.SYS steht, gilt ab dem naechsten Start; die alte
 * Fassung wird CONFIG.BAK.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/guiproto.h"
#define NET_NO_PTON
#include "net.h"

static char line[300], tmp[300];
static BYTE tpl[2600];

#define CTL_SMALL
#include "ctl_util.c"
#include "ctl_cfg.c"
#include "svc_list.c"

static short cfg_get(const char *key, char *out, WORD n)
{
    WORD s, e, v = cfg_find(key, &s, &e);
    out[0] = 0;
    if (!v)
        return 0;
    while (v < e && CFGB[v] == ' ')
        v++;
    cfg_cut(out, v, e, n);
    return 1;
}
static const char *title;

static void chk(HWND h, short id, WORD on) { GuiCheckDlgButton(h, id, on); }
static WORD is(HWND h, short id) { return GuiIsDlgButtonChecked(h, id) == 1; }
static void en(HWND h, short id, BOOL on) { GuiEnableWindow(GuiGetDlgItem(h, id), on); }
static void warn(HWND h, const char *t, short id)       /* id: dorthin    */
{
    GuiMessageBox(h, t, title, MB_OK | MB_ICONEXCLAMATION);
    if (id) {
        GuiSetFocus(GuiGetDlgItem(h, id));
        GuiSendDlgItemMessage(h, id, EM_SETSEL, 0, 0x7FFF0000UL);
    }
}
static void set_if(HWND h, short id, const char *t)     /* nur bei Aenderung */
{
    static char old[120];
    GuiGetDlgItemText(h, id, old, sizeof(old));
    if (!s_eq(old, t))
        GuiSetDlgItemText(h, id, t);
}
/* Zahl mit Punkten, ohne 32-Bit-Division; haengt an */
static void catd(char *d, DWORD v)
{
    static const DWORD p10[] = { 1000000000UL, 100000000UL, 10000000UL, 1000000UL,
                                 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    short i, any = 0;
    d += slen(d);
    for (i = 0; i < 10; i++) {
        char c = '0';
        while (v >= p10[i]) { v -= p10[i]; c++; }
        if (c != '0' || any || i == 9) {
            if (any && (10 - i) % 3 == 0)
                *d++ = '.';
            *d++ = c;
            any = 1;
        }
    }
    *d = 0;
}
static void catw(char *d, WORD v) { num(d + slen(d), v); }

/* Eingabefeld -> Zahl; 0xFFFF = leer, keine Zahl oder zu gross */
static WORD fld(HWND h, short id)
{
    static char b[12];
    const char *s = b;
    WORD v = 0;
    GuiGetDlgItemText(h, id, b, sizeof(b));
    while (*s == ' ')
        s++;
    if (!*s)
        return 0xFFFF;
    for (; *s >= '0' && *s <= '9'; s++) {
        if (v > 6552)
            return 0xFFFF;
        v = v * 10 + (*s - '0');
    }
    while (*s == ' ')
        s++;
    return *s ? 0xFFFF : v;
}
static void setnum(HWND h, short id, WORD v)
{
    char b[8];
    num(b, v);
    GuiSetDlgItemText(h, id, b);
}

/* CONFIG.SYS sichern und Neustart anbieten */
static void finish(HWND h, const char *extra)
{
    static const char *const err[4] = { 0,
        "Die CONFIG.SYS w\xFCrde gr\xF6\xDF" "er als 16 KB. Es wurde nichts ge\xE4ndert.",
        "Die CONFIG.SYS lie\xDF sich nicht schreiben. Die alte Fassung steht in CONFIG.BAK.",
        "Die Sicherung CONFIG.BAK lie\xDF sich nicht schreiben. Es wurde nichts ge\xE4ndert." };
    BYTE d = cfg_dirty;
    short r = cfg_save();
    if (r) {
        warn(h, err[r], 0);
        return;
    }
    if (!d)
        return;
    scpy(line, "Die \xC4nderungen gelten nach einem Neustart des Rechners.", sizeof(line));
    if (extra)
        scat(line, extra);
    scat(line, "\n\nJetzt neu starten?");
    if (GuiMessageBox(h, line, title, MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    if (!GuiExitWindowsRc(EW_REBOOTSYSTEM))
        GuiMessageBox(h, "Ein Programm hat das Beenden abgelehnt.", title,
                      MB_OK | MB_ICONINFORMATION);
}

#define RADIO(x, y, w, id, t) DlgItem(&d, x, y, w, 10, id, BS_AUTORADIOBUTTON | WS_TABSTOP, "BUTTON", t)
#define RADIO1(x, y, w, id, t) DlgItem(&d, x, y, w, 10, id, BS_AUTORADIOBUTTON | WS_TABSTOP | \
                                       WS_GROUP, "BUTTON", t)       /* erster der Gruppe */
#define EDIT(x, y, w, id) DlgItem(&d, x, y, w, 12, id, ES_LEFT | ES_AUTOHSCROLL | WS_BORDER | \
                                  WS_TABSTOP, "EDIT", "")
#define COMBO(x, y, w, hh, id) DlgItem(&d, x, y, w, hh, id, CBS_DROPDOWNLIST | WS_VSCROLL | \
                                       WS_TABSTOP, "COMBOBOX", "")
#define GROUP(x, y, w, hh, t) DlgItem(&d, x, y, w, hh, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", t)

#ifndef FAPI32
/* ---- System -------------------------------------------------------------- */
#ifdef CPU386
#define SW_MIN  2048                    /* wie swap_boot im Kernel        */
#define SW_MAX  65532U
#define CA_MAX  32768U
#else
#define SW_MIN  1024
#define SW_MAX  8192
#define CA_MAX  8192
#endif
#define SW_AUTO 20                      /* Knoepfe                        */
#define SW_NONE 21
#define SW_OWN  22
static struct fapi_meminfo mi;
static struct fapi_cacheinfo ci;
static struct fapi_fsinfo fi;
static char sw_dir[80], sw_drv[26], sw_old;
static short sw_mode, sw_n, sw_cur, ca_own, lang;
static WORD sw_kb, ca_min, ca_max, ca_s;        /* FFFFh = nicht genannt  */
#ifdef CPU386
static const char *const lang_t[2] = { "Deutsch", "Englisch" };
#endif

static WORD dec(const char **p)
{
    WORD v = 0;
    const char *s = *p;
    while (*s == ' ')
        s++;
    if (*s < '0' || *s > '9') {
        *p = s;
        return 0xFFFF;
    }
    for (; *s >= '0' && *s <= '9'; s++)
        v = v > 6552 ? 65532U : v * 10 + (*s - '0');
    *p = s;
    return v;
}
static void sys_load(void)
{
    const char *s;
    short d, i;
    DosMemInfo(&mi);
    if (DosCacheInfo(&ci))
        ci.kb = 0;
    /* Auslagerungsdatei: [X:]\Verzeichnis [KB] */
    sw_mode = SW_NONE;
#ifdef CPU386
    sw_mode = SW_AUTO;
#endif
    scpy(sw_dir, "\\SWAP", sizeof(sw_dir));
    sw_old = cfg_path[0];
    sw_kb = 0xFFFF;
    if (cfg_get("SWAPPATH", line, sizeof(line))) {
        s = line;
        sw_mode = SW_OWN;
#ifdef CPU386
        if (upc(s[0]) == 'O' && upc(s[1]) == 'F')
            sw_mode = SW_NONE;
#endif
        if (sw_mode == SW_OWN) {
            if (*s && s[1] == ':') {
                sw_old = (char)upc(*s);
                s += 2;
            }
            for (i = 0; *s && *s != ' ' && i < (short)sizeof(sw_dir) - 1; )
                sw_dir[i++] = *s++;
            sw_dir[i] = 0;
            sw_kb = dec(&s);
        }
    }
    if (sw_kb == 0xFFFF || !sw_kb) {    /* Vorgabe wie der Kernel         */
#ifdef CPU386
        sw_kb = mi.swap_kb ? (WORD)mi.swap_kb : mi.total_kb > 4096 ? 8192 : mi.total_kb * 2;
#else
        sw_kb = mi.swap_kb ? (WORD)mi.swap_kb : 2048;   /* wie SETUP       */
#endif
        if (sw_kb < SW_MIN)
            sw_kb = SW_MIN;
    }
    /* Laufwerke, die der Kernel dafuer nimmt: feste Platten mit FAT, dazu
       das Startlaufwerk */
    sw_n = sw_cur = 0;
    for (d = 2; d < 26; d++) {
        if (d + 'A' != sw_old &&
            (DosQFSInfo(d, &fi) || (fi.flags & (FSI_REMOVABLE | FSI_READONLY | FSI_NOMEDIA)) ||
             fi.bsize != 512 || !fi.disk ||
             ((fi.fsname[0] != 'F' || fi.fsname[1] != 'A') && d + 'A' != cfg_path[0])))
            continue;
        if (d + 'A' == sw_old)
            sw_cur = sw_n;
        sw_drv[sw_n++] = (char)(d + 'A');
    }
    /* Cache: CACHE=min[,s[,max]] */
    ca_own = 0;
    ca_min = ci.min_kb;
    ca_max = ci.max_kb;
    ca_s = ci.kb ? ci.delay_s : 5;
    if (cfg_get("CACHE", line, sizeof(line))) {
        ca_own = 1;
        s = line;
        ca_min = dec(&s);
        ca_max = 0xFFFF;
        if (*s == ',') {
            s++;
            ca_s = dec(&s);
            if (*s == ',') {
                s++;
                ca_max = dec(&s);
            }
        }
    }
    lang = 0;
    if (cfg_get("SET LANG", line, sizeof(line)) && upc(line[0]) == 'E')
        lang = 1;
}
static void sys_en(HWND h)
{
    BOOL o = is(h, SW_OWN), c = is(h, 31);
    en(h, 23, o);
    en(h, 24, o);
    en(h, 32, c);
    en(h, 33, c);
    en(h, 34, c);
}
static void sys_now(HWND h)
{
    DosMemInfo(&mi);
    if (DosCacheInfo(&ci))
        ci.kb = 0;
    scpy(tmp, "Arbeitsspeicher: ", 60);
    catd(tmp, mi.total_kb32);
    scat(tmp, " KB, davon verf\xFCgbar ");      /* mit dem, was der Cache abgibt */
    catd(tmp, mi.free_kb32 + (ci.kb > ci.min_kb ? ci.kb - ci.min_kb : 0));
    scat(tmp, " KB");
    set_if(h, 11, tmp);
    if (mi.swap_kb) {
        scpy(tmp, "Zurzeit ", 60);
        catd(tmp, mi.swap_kb);
        scat(tmp, " KB, davon belegt ");
        catd(tmp, mi.swapped_kb);
        scat(tmp, " KB");
    } else
        scpy(tmp, "Zurzeit keine", 60);
    set_if(h, 25, tmp);
    if (ci.kb) {
        scpy(tmp, "Zurzeit ", 60);
        catd(tmp, ci.kb);
        scat(tmp, " KB (");
        catd(tmp, ci.min_kb);
        scat(tmp, " bis ");
        catd(tmp, ci.max_kb);
        scat(tmp, ")");
    } else
        scpy(tmp, "Zurzeit keiner", 60);
    set_if(h, 35, tmp);
}
/* Eingaben pruefen und uebernehmen -> 1 */
static short sys_take(HWND h)
{
    static DWORD fr[2];
    WORD v;
    short d;
    sw_mode = is(h, SW_OWN) ? SW_OWN : is(h, SW_NONE) ? SW_NONE : SW_AUTO;
    if (sw_mode == SW_OWN) {
        v = fld(h, 24);
        if (v == 0xFFFF || v < SW_MIN || v > SW_MAX) {
            scpy(tmp, "Gr\xF6\xDF" "e der Auslagerungsdatei: ", sizeof(tmp));
            catw(tmp, SW_MIN);
            scat(tmp, " bis ");
            catw(tmp, SW_MAX);
            scat(tmp, " KB.");
            warn(h, tmp, 24);
            return 0;
        }
        if ((d = cb_cur(h, 23)) < 0)
            d = sw_cur;
        fr[1] = 0;
        if (!DosFreeSpaceKB(sw_drv[d] - 'A', fr)) {
            if (sw_drv[d] == sw_old)    /* die jetzige Datei wird ersetzt */
                fr[1] += mi.swap_kb;
            if (fr[1] < v) {
                scpy(tmp, "Auf dem Laufwerk sind nur ", sizeof(tmp));
                catd(tmp, fr[1]);
                scat(tmp, " KB frei.");
                warn(h, tmp, 24);
                return 0;
            }
        }
        sw_cur = d;
        sw_kb = v;
    }
    ca_own = is(h, 31);
    if (ca_own) {
        ca_min = fld(h, 32);
        if (ca_min == 0xFFFF || ca_min < 16 || ca_min > CA_MAX ||
            ca_min > mi.total_kb >> 1) {
            warn(h, "Kleinste Cachegr\xF6\xDF" "e: mindestens 16 KB, h\xF6" "chstens der halbe "
                    "Arbeitsspeicher.", 32);
            return 0;
        }
        ca_max = fld(h, 33);
        GuiGetDlgItemText(h, 33, tmp, 8);
        if (tmp[0] && (ca_max == 0xFFFF || ca_max < ca_min || ca_max > CA_MAX)) {
            scpy(tmp, "Gr\xF6\xDFte Cachegr\xF6\xDF" "e: von der kleinsten bis ", sizeof(tmp));
            catw(tmp, CA_MAX);
            scat(tmp, " KB, oder leer f\xFCr automatisch.");
            warn(h, tmp, 33);
            return 0;
        }
        ca_s = fld(h, 34);
        if (ca_s > 60) {
            warn(h, "Verz\xF6gertes Schreiben: 0 bis 60 Sekunden (0 = sofort schreiben).", 34);
            return 0;
        }
    }
    if ((lang = cb_cur(h, 40)) < 0)
        lang = 0;
    return 1;
}
static long d_sys(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    (void)lp;
    switch (m) {
    case WM_INITDIALOG:
        for (i = 0; i < sw_n; i++) {
            tmp[0] = sw_drv[i];
            tmp[1] = ':';
            tmp[2] = 0;
            cb_add(h, 23, tmp);
        }
        cb_set(h, 23, sw_cur);
        GuiSendDlgItemMessage(h, 24, EM_LIMITTEXT, 5, 0);
        setnum(h, 24, sw_kb);
        chk(h, sw_mode, 1);
        chk(h, ca_own ? 31 : 30, 1);
        GuiSendDlgItemMessage(h, 32, EM_LIMITTEXT, 5, 0);
        GuiSendDlgItemMessage(h, 33, EM_LIMITTEXT, 5, 0);
        GuiSendDlgItemMessage(h, 34, EM_LIMITTEXT, 2, 0);
        if (ca_min != 0xFFFF)
            setnum(h, 32, ca_min);
        if (ca_max != 0xFFFF)
            setnum(h, 33, ca_max);
        setnum(h, 34, ca_s > 60 ? 5 : ca_s);
#ifdef CPU386
        cb_add(h, 40, lang_t[0]);
        cb_add(h, 40, lang_t[1]);
        cb_set(h, 40, lang);
#endif
        sys_en(h);
        sys_now(h);
        center(h);
        GuiSetTimer(h, 1, 2000);
        return 1;
    case WM_TIMER:
        sys_now(h);
        return 1;
    case WM_COMMAND:
        switch (wp) {
        case SW_AUTO: case SW_NONE: case SW_OWN: case 30: case 31:
            sys_en(h);
            return 1;
        case 50:
            GuiWinExec("SYSINFO.EXE", SW_SHOWNORMAL);
            return 1;
#ifdef CPU386
        case 51:
            if (GuiWinExec("DEVMGR.EXE", SW_SHOWNORMAL) < 32)
                warn(h, "Der Ger\xE4te-Manager fehlt (Setup-Diskette 7).", 0);
            return 1;
        case 52:                        /* zwei Bearbeiter zugleich: nein */
            if (GuiWinExec("CFGEDIT.EXE", SW_SHOWNORMAL) < 32)
                warn(h, "CFGEDIT.EXE fehlt (Setup-Diskette 6).", 0);
            else
                GuiEndDialog(h, IDCANCEL);
            return 1;
#endif
        case IDOK:
            if (!sys_take(h))
                return 1;
        case IDCANCEL:
            GuiEndDialog(h, wp);
            return 1;
        }
    }
    return 0;
}
static void a_sys(void)
{
    struct dlgb d;
    short y;
    static char sold[100], cold[40];
    title = "System";
    if (!cfg_load()) {
        warn(0, "Die CONFIG.SYS l\xE4\xDFt sich nicht lesen.", 0);
        return;
    }
    sys_load();
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 236,
#ifdef CPU386
             212,
#else
             180,
#endif
             title);
    DlgItem(&d, 8, 6, 220, 10, 11, SS_LEFT, "STATIC", "");
    GROUP(6, 20, 224, 70, "Auslagerungsdatei");
    DlgItem(&d, 14, 32, 210, 10, 25, SS_LEFT, "STATIC", "");
    y = 46;
#ifdef CPU386
    RADIO1(14, y, 120, SW_AUTO, "&Automatisch");
    RADIO(140, y, 80, SW_NONE, "&Keine");
#else
    RADIO1(14, y, 120, SW_NONE, "&Keine");
#endif
    RADIO(14, 62, 60, SW_OWN, "&Eigene auf");
    COMBO(76, 60, 32, 70, 23);
    LBL(116, 62, 30, "&Gr\xF6\xDF" "e:");
    EDIT(146, 60, 36, 24);
    LBL(186, 62, 20, "KB");
    LBL(14, 76, 210, "Mehr Platz f\xFCr Programme, aber langsamer als RAM.");
    GROUP(6, 94, 224, 62, "Platten-Cache");
    DlgItem(&d, 14, 106, 210, 10, 35, SS_LEFT, "STATIC", "");
    RADIO1(14, 122, 80, 30, "A&utomatisch");
    RADIO(14, 138, 40, 31, "&Von");
    EDIT(56, 136, 30, 32);
    LBL(90, 138, 14, "&bis");
    EDIT(104, 136, 30, 33);
    LBL(138, 138, 54, "KB, s&chreiben in");
    EDIT(192, 136, 16, 34);
    LBL(212, 138, 16, "s");
    y = 162;
#ifdef CPU386
    DlgItem(&d, 8, 166, 100, 10, 0xFFFF, SS_LEFT | WS_GROUP, "STATIC", "Sprache der &Programme:");
    COMBO(110, 164, 62, 50, 40);
    DlgItem(&d, 176, 163, 54, 14, 52, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "CON&FIG.SYS...");
    LBL(8, 180, 222, "Programme ohne \xDC" "bersetzung bleiben deutsch.");
    y = 194;
#endif
    DlgItem(&d, 6, y, 52, 14, 50, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Sys&teminfo...");
#ifdef CPU386
    DlgItem(&d, 62, y, 70, 14, 51, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Ge&r\xE4te-Manager...");
#endif
    DlgItem(&d, 138, y, 42, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 184, y, 46, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    if (GuiDialogBox(tpl, d.n, 0, d_sys, 0) != IDOK) {
        cfg_free();
        return;
    }
    if (sw_mode == SW_AUTO)
        cfg_put("SWAPPATH", 0);
    else if (sw_mode == SW_NONE)
#ifdef CPU386
        cfg_put("SWAPPATH", "SWAPPATH=OFF");
#else
        cfg_put("SWAPPATH", 0);
#endif
    else {
        scpy(sold, "SWAPPATH=C:", sizeof(sold));
        sold[9] = sw_drv[sw_cur];
        scat(sold, sw_dir);
        scat(sold, " ");
        catw(sold, sw_kb);
        cfg_put("SWAPPATH", sold);
    }
    if (!ca_own)
        cfg_put("CACHE", 0);
    else {
        scpy(cold, "CACHE=", sizeof(cold));
        catw(cold, ca_min);
        scat(cold, ",");
        catw(cold, ca_s);
        if (ca_max != 0xFFFF) {
            scat(cold, ",");
            catw(cold, ca_max);
        }
        cfg_put("CACHE", cold);
    }
#ifdef CPU386
    cfg_put("SET LANG", lang ? "SET LANG=EN" : 0);
#endif
    finish(0, mi.swap_kb && (sw_mode == SW_NONE || (sw_mode == SW_OWN && sw_drv[sw_cur] != sw_old))
              ? " Die bisherige Datei \\SWAP\\SWAPPER.DAT l\xE4\xDFt sich danach l\xF6schen." : 0);
}

#endif

/* ---- Netzwerk ------------------------------------------------------------ */
static struct fapi_netif ni;
static struct fapi_netcmd nc;
static short n_if, n_cur, n_dhcp, n_fw, n_v6, n_dom;
static BYTE n_ip[4], n_mask, n_gw[4], n_dns[2][4];
static char n_host[32], n_hsw[32], n_keep[130], n_dev[80], ts[48];
static WORD t_s, t_e;                   /* Zeile von TCPIP.SYS            */

static char *cat4(char *d, const BYTE *a)
{
    short k;
    for (k = 0; k < 4; k++) {
        catw(d, a[k]);
        if (k < 3)
            scat(d, ".");
    }
    return d;
}
static short zero(const BYTE *a, short n)
{
    while (n--)
        if (*a++)
            return 0;
    return 1;
}
/* "a.b.c.d" -> 1 und Stelle dahinter, 0 = keine Adresse */
static short rd4(const char **p, BYTE *a)
{
    const char *s = *p;
    short k;
    WORD v;
    BYTE b[4];
    while (*s == ' ')
        s++;
    for (k = 0; k < 4; k++) {
        if (*s < '0' || *s > '9')
            return 0;
        for (v = 0; *s >= '0' && *s <= '9' && v < 256; s++)
            v = v * 10 + (*s - '0');
        if (v > 255 || (k < 3 && *s++ != '.'))
            return 0;
        b[k] = (BYTE)v;
    }
    for (k = 0; k < 4; k++)
        a[k] = b[k];
    *p = s;
    return 1;
}
static void mask4(BYTE *m, short plen)
{
    short k;
    for (k = 0; k < 4; k++) {
        m[k] = plen >= 8 ? 255 : plen > 0 ? (BYTE)(0xFF00 >> plen) : 0;
        plen -= 8;
    }
}
/* Schalter am Wortanfang? Gross/Klein egal -> Wert dahinter */
static const char *sw(const char *s, const char *k)
{
    while (*k && upc(*s) == *k)
        s++, k++;
    return *k ? 0 : s;
}
/* letzte DEVICE-Zeile mit TCPIP.SYS -> 1; zerlegt sie. In der 7.x die Zeile
   RUN=DHCP.EXE, die fuer Karte 0 gilt; ohne sie bleibt t_s 0 */
#ifdef FAPI32
#define TCP_KEYS 1
#define TCP_PROG "DHCP.EXE"
#else
#define TCP_KEYS 3
#define TCP_PROG "TCPIP.SYS"
#endif
#define TCP_LEN (sizeof(TCP_PROG) - 1)
static short tcp_load(void)
{
#ifdef FAPI32
    static const char *const key[TCP_KEYS] = { "RUN" };
#else
    static const char *const key[TCP_KEYS] = { "DEVICE", "DEVICEHIGH", "BASEDEV" };
#endif
    WORD i, z, v, e;
    const char *a, *s;
    short k, found = 0;
    char __far *b = CFGB;
    for (i = 0; i < cfg_n; i = cfg_next(z)) {
        z = cfg_eol(i);
        for (k = 0, v = 0; k < TCP_KEYS && !v; k++)
            v = cfg_kw(i, z, key[k]);
        if (!v)
            continue;
        for (e = v; e < z && b[e] == ' '; e++)
            ;
        while (e < z && b[e] != ' ' && b[e] != '/')
            e++;
        cfg_cut(tmp, v, e, sizeof(tmp));
        k = slen(tmp);
        if (k < (short)TCP_LEN || !s_eq(tmp + k - TCP_LEN, TCP_PROG) ||
            (k > (short)TCP_LEN && tmp[k - TCP_LEN - 1] != '\\' && tmp[k - TCP_LEN - 1] != ' ' &&
             tmp[k - TCP_LEN - 1] != ':'))
            continue;
#ifdef FAPI32                           /* Zeile einer weiteren Karte     */
        cfg_cut(line, e, z, 130);
        for (a = line; *a && !sw(a, "/IF:"); a++)
            ;
        if (*a && a[4] != '0')
            continue;
#endif
        t_s = i;
        t_e = z;
        cfg_cut(n_dev, i, e, sizeof(n_dev));
        cfg_cut(line, e, z, 130);
        found = 1;
    }
    if (!found) {
#ifdef FAPI32
        scpy(n_dev, "RUN=DHCP.EXE", sizeof(n_dev));
        line[0] = 0;
#else
        return 0;
#endif
    }
    n_dhcp = n_fw = n_v6 = 1;
    n_mask = 24;
    n_keep[0] = 0;
#ifdef FAPI32
    n_v6 = 0;
#endif
    for (s = line; *s; ) {              /* Schalter: unsere und fremde    */
        while (*s == ' ' || *s == '\t')
            s++;
        if (!*s)
            break;
        if ((a = sw(s, "/IP:")) != 0) {
            if (rd4(&a, n_ip)) {
                n_dhcp = 0;
                if (*a == '/')
                    n_mask = (BYTE)atou(a + 1);
            }
        } else if ((a = sw(s, "/GW:")) != 0)
            rd4(&a, n_gw);
        else if ((a = sw(s, "/DNS:")) != 0) {
            if (rd4(&a, n_dns[0]) && *a == ',') {
                a++;
                rd4(&a, n_dns[1]);
            }
        } else if ((a = sw(s, "/HOST:")) != 0) {
            for (k = 0; a[k] && a[k] != ' ' && k < 31; k++)
                n_hsw[k] = a[k];
            n_hsw[k] = 0;
        } else if (sw(s, "/NOFW"))
            n_fw = 0;
        else if (sw(s, "/NOIPV6"))
            n_v6 = 0;
        else {
            for (k = 0; s[k] && s[k] != ' '; k++)
                tmp[k] = s[k];
            tmp[k] = 0;
            scat(n_keep, " ");
            scat(n_keep, tmp);
        }
        while (*s && *s != ' ')
            s++;
    }
    return 1;
}
static short ifget(short n)             /* Zustand der Karte n -> ni      */
{
    ni.ifc = n;
    return DosNet(NET_IFINFO, &ni, sizeof(ni)) == 0;
}
static short first4(void)               /* erste IPv4-Adresse, -1 = keine */
{
    short k;
    for (k = 0; k < (short)ni.naddr && k < NET_MAXADDR; k++)
        if (net_is4(ni.addr[k].a))
            return k;
    return -1;
}
/* Zustandszeilen ab Nummer 30, von oben nach unten gefuellt; mit IPv6
   drei mehr (NET_MAXADDR - 1 Adressen), was uebrig ist, bleibt leer */
#define N_ST    30
static short n_row, n_rows;
#ifdef FAPI32
static char n_line[300];
static BYTE h_neu;                      /* anderer Rechnername: Neustart  */
#endif
static void row(HWND h)
{
    if (n_row < n_rows)
        set_if(h, N_ST + n_row++, tmp);
}
static void net_now(HWND h)
{
    static const char hx[] = "0123456789ABCDEF";
    BYTE mk[4];
    short k, i, ll;
    char *p;
    n_row = 0;
    if (n_cur >= n_if || !ifget(n_cur)) {
        set_if(h, N_ST, "Das Netzwerk ist nicht geladen.");
        return;
    }
    scpy(tmp, ni.link & 1 ? "Verbunden" : "Kabel nicht verbunden", 80);
    if (ni.link & 1) {
        scat(tmp, ", ");
        catw(tmp, (ni.link >> 8) * 10);
        scat(tmp, " Mbit/s");
    }
    scat(tmp, ", MAC ");
    p = tmp + slen(tmp);
    for (k = 0; k < 6; k++) {
        *p++ = hx[ni.mac[k] >> 4];
        *p++ = hx[ni.mac[k] & 15];
        if (k < 5)
            *p++ = '-';
    }
    *p = 0;
    row(h);
    i = first4();
    if (i < 0)
        scpy(tmp, "Adresse: noch keine (DHCP l\xE4uft)", 80);
    else {
        scpy(tmp, "Adresse: ", 80);
        cat4(tmp, ni.addr[i].a + 12);
        mask4(mk, ni.addr[i].plen - 96);
        scat(tmp, ", Maske ");
        cat4(tmp, mk);
        scat(tmp, ni.addr[i].kind == NA_STATIC ? " (fest)" : " (DHCP)");
    }
    row(h);
    for (ll = 0; ll < 2 && n_v6; ll++)      /* link-lokale zuletzt         */
        for (k = 0; k < (short)ni.naddr && k < NET_MAXADDR; k++) {
            if (net_is4(ni.addr[k].a) || (ni.addr[k].kind == NA_LINK) != ll)
                continue;
            scpy(tmp, "IPv6: ", 80);
            scat(tmp, net_ntop(ni.addr[k].a, ts));
            scat(tmp, "/");
            catw(tmp, ni.addr[k].plen);
            if (ll)
                scat(tmp, " (nur lokal)");
            row(h);
        }
    scpy(tmp, "Gateway: ", 80);
    if (net_is4(ni.gw4))
        cat4(tmp, ni.gw4 + 12);
    else if (zero(ni.gw6, 16))
        scat(tmp, "-");
    if (!zero(ni.gw6, 16)) {
        if (net_is4(ni.gw4))
            scat(tmp, ", ");
        scat(tmp, net_ntop(ni.gw6, ts));
    }
    row(h);
    scpy(tmp, "DNS: ", 80);
    if (zero(ni.dns[0], 16))
        scat(tmp, "-");
    else
        scat(tmp, net_ntop(ni.dns[0], ts));
    if (!zero(ni.dns[1], 16)) {
        scat(tmp, ", ");
        scat(tmp, net_ntop(ni.dns[1], ts));
    }
    row(h);
    tmp[0] = 0;
    while (n_row < n_rows)
        row(h);
    i = i < 0 || ni.addr[i].kind != NA_STATIC;
    en(h, 15, i);
    en(h, 16, i);
}
static void net_en(HWND h)
{
    BOOL f = is(h, 21);
    en(h, 22, f);
    en(h, 23, f);
    en(h, 24, f);
#ifdef FAPI32                           /* sonst nennt sie der DHCP-Server */
    en(h, 25, f);
    en(h, 26, f);
#endif
}
static void put4(HWND h, short id, const BYTE *a)
{
    tmp[0] = 0;
    if (!zero(a, 4))
        cat4(tmp, a);
    GuiSetDlgItemText(h, id, tmp);
}
/* Feld -> Adresse: 1 ok, 0 falsch, -1 leer */
static short get4(HWND h, short id, BYTE *a)
{
    static char b[24];
    const char *s = b;
    short k;
    for (k = 0; k < 4; k++)
        a[k] = 0;
    GuiGetDlgItemText(h, id, b, sizeof(b));
    while (*s == ' ')
        s++;
    if (!*s)
        return -1;
    if (!rd4(&s, a))
        return 0;
    while (*s == ' ')
        s++;
    return !*s;
}
static short net_take(HWND h)
{
    BYTE m[4], bit;
    short k, r;
    n_dhcp = !is(h, 21);
    if (!n_dhcp) {
        if (get4(h, 22, n_ip) != 1 || !n_ip[0] || n_ip[0] == 127 || n_ip[0] >= 224) {
            warn(h, "Die IP-Adresse ist ung\xFCltig. Beispiel: 192.168.1.20", 22);
            return 0;
        }
        r = get4(h, 23, m);
        for (k = 0, n_mask = 0; k < 32; k++) {  /* Einsen am Stueck vorn */
            bit = (m[k >> 3] >> (7 - (k & 7))) & 1;
            if (bit && n_mask != k)
                r = 0;
            n_mask += bit;
        }
        if (r != 1 || !n_mask || n_mask > 30) {
            warn(h, "Die Subnetzmaske ist ung\xFCltig. Beispiel: 255.255.255.0", 23);
            return 0;
        }
        for (k = 0, r = 3; k < 4; k++) {        /* Netz- oder Rundrufadresse */
            if (n_ip[k] & (BYTE)~m[k])
                r &= ~1;
            if ((BYTE)(n_ip[k] | m[k]) != 0xFF)
                r &= ~2;
        }
        if (r) {
            warn(h, "Diese IP-Adresse steht f\xFCr das ganze Netz und geht nicht f\xFCr "
                    "einen Rechner.", 22);
            return 0;
        }
        r = get4(h, 24, n_gw);
        for (k = 0; r == 1 && k < 4; k++)
            if ((n_gw[k] ^ n_ip[k]) & m[k])
                r = 0;
        if (!r) {
            warn(h, "Das Gateway ist ung\xFCltig oder liegt nicht im selben Netz wie die "
                    "IP-Adresse. Ohne Gateway das Feld leer lassen.", 24);
            return 0;
        }
    }
#ifdef FAPI32
    for (k = 0; k < (n_dhcp ? 0 : 2); k++)
#else
    for (k = 0; k < 2; k++)
#endif
        if (!get4(h, 25 + k, n_dns[k])) {
            warn(h, "Die Adresse des DNS-Servers ist ung\xFCltig.", 25 + k);
            return 0;
        }
    if (zero(n_dns[0], 4))
        for (k = 0; k < 4; k++) {
            n_dns[0][k] = n_dns[1][k];
            n_dns[1][k] = 0;
        }
    GuiGetDlgItemText(h, 27, tmp, 40);
    for (k = 0; tmp[k]; k++) {
        r = upc(tmp[k]);
        if (!((r >= 'A' && r <= 'Z') || (r >= '0' && r <= '9') || (r == '-' && k)))
            break;
    }
    if (!k || k > 31 || tmp[k]) {
        warn(h, "Rechnername: nur Buchstaben, Ziffern und Bindestrich, bis 31 Zeichen.", 27);
        return 0;
    }
#ifndef FAPI32
    n_fw = is(h, 28);
    n_v6 = is(h, 29);
#endif
    return 1;
}
#ifdef FAPI32
static void set_host(void)              /* fuer den naechsten Start       */
{
    scpy(tmp, "SET HOSTNAME=", 60);
    scat(tmp, n_host);
    cfg_put("SET HOSTNAME", tmp);
}
/* die Adresse gilt gleich: DHCP.EXE traegt sie ein bzw. holt eine neue */
static void net_now2(const char *arg)
{
    short k;
    scpy(tmp, "C:\\DOS\\DHCP.EXE ", 60);
    tmp[0] = cfg_path[0];
    scat(tmp, n_dhcp ? "/RENEW:0" : arg);
    DosExecPgm(tmp, EXEC_DETACH);
    sv_load();
    k = sv_find("DHCP.EXE");
    if (n_dhcp && k < sv_n && !sv_pid(k)) {     /* der Dienst erneuert sie */
        scpy(sv[k].cmd, "DHCP.EXE", sizeof(sv[0].cmd));
        if (sv_path(k))
            DosExecPgm(tmp, EXEC_DETACH);
    }
}
#else
/* /HOST: fuer den naechsten Start; HOSTNAME.EXE setzt den Namen gleich und
   schreibt die Datei HOSTNAME, die ein HOSTNAME /LOAD in der AUTOEXEC.CMD
   vorzieht (5.x hat das Programm nur auf der Platte: fehlt es, reicht
   /HOST:) */
static void set_host(void)
{
    scpy(n_hsw, n_host, sizeof(n_hsw));
    scpy(line, "C:\\DOS\\" CMD_SUB "HOSTNAME.EXE ", 60);
    line[0] = cfg_path[0];
    scat(line, n_host);
    DosExecPgm(line, EXEC_DETACH);
}

/* ---- Domaene (Knopf in "Netzwerk") --------------------------------------- */
/* Beitreten und Austreten machen KINIT und DOMJOIN; das Kennwort bekommt
   KINIT ueber eine Pipe an der Standardeingabe (nie in der Befehlszeile).
   Das Ticket liegt nur fuer diesen Vorgang in einer eigenen Ablage - die
   Anmeldung des Benutzers bleibt unberuehrt - und wird danach geloescht */
#define DS_IDLE   0
#define DS_KINIT  1
#define DS_JOIN   2
#define DS_WIPE   3                     /* KDESTROY                       */
#define ID_DGO    47
static char d_name[16], d_dom[64], d_dc[64], d_out[260], d_pw[66], d_cc[80];
static char d_msg[260];                 /* Ergebnis fuer die Anzeige      */
static short d_st;
static BYTE d_ok, d_log;
static WORD d_pid, d_rd;
static volatile WORD d_no;
static volatile BYTE d_end;
static char d_stk[768];
static char d_c[2];

static void d_reader(void)              /* Ausgabe des Programms sammeln  */
{
    while (DosRead(d_rd, d_c, 1) == 1)
        if (d_no < sizeof(d_out) - 1)
            d_out[d_no++] = d_c[0];
    d_end = 1;
    DosExitThread(0);
}
/* line starten: Ausgabe in die Pipe, in = Zeile fuer die Eingabe */
static short d_run(const char *in)
{
    static WORD ho[2], hi[2];
    static struct fapi_thread t;
    WORD o1, o0, r;
    if (FAPI_FAILED(DosPipe(ho)))
        return 0;
    if (FAPI_FAILED(DosPipe(hi))) {
        DosClose(ho[0]);
        DosClose(ho[1]);
        return 0;
    }
    if (in)
        DosWrite(hi[1], in, slen(in));
    o1 = DosDup(1);
    o0 = DosDup(0);
    DosDup2(ho[1], 1);
    DosDup2(hi[0], 0);
    r = DosExecPgm(line, EXEC_DETACH | EXEC_PID);
    if (!FAPI_FAILED(o1)) {
        DosDup2(o1, 1);
        DosClose(o1);
    }
    if (!FAPI_FAILED(o0)) {
        DosDup2(o0, 0);
        DosClose(o0);
    }
    DosClose(ho[1]);
    DosClose(hi[0]);
    DosClose(hi[1]);
    if (FAPI_FAILED(r) || !(r & EXEC_PIDRET)) {
        DosClose(ho[0]);
        return 0;
    }
    d_pid = r & ~EXEC_PIDRET;
    d_rd = ho[0];
    d_no = 0;
    d_end = 0;
    t.ip = (WORD)d_reader;
    t.cs = 0;
    t.sp = (WORD)&d_stk[sizeof(d_stk)];
    t.ss = t.ds = 0;
    if (FAPI_FAILED(DosCreateThread(&t)))
        d_end = 1;
    return 1;
}
static void d_prog(const char *nm)      /* line = X:\DOS\COMMAND\nm       */
{
    scpy(line, "C:\\DOS\\" CMD_SUB, sizeof(line));
    line[0] = cfg_path[0];
    scat(line, nm);
}
/* DOMAIN.KEY: Name, Domaene, DC (ohne das Kennwort dahinter zu lesen) */
static void dom_load(void)
{
    WORD f;
    short k;
    n_dom = 0;
    scpy(line, "C:\\DOS\\SYSTEM\\DOMAIN.KEY", 60);
    line[0] = cfg_path[0];
    f = DosOpen(line);
    if (FAPI_FAILED(f))
        return;
    if (DosRead(f, tmp, 248) == 248) {  /* struct djfile, ldapc.h         */
        for (k = 0; k < 7 && tmp[k] == "ATDOMJ1"[k]; k++)
            ;
        if (k == 7) {
            n_dom = 1;
            scpy(d_dom, tmp + 72, sizeof(d_dom));
            scpy(d_name, tmp + 136, sizeof(d_name));
            scpy(d_dc, tmp + 152, sizeof(d_dc));
        }
    }
    DosClose(f);
}
/* Zeile LOGON der AUTOEXEC.CMD: on = -1 fragen, 0 auskommentieren, 1
   einschalten (samt dem IPCONFIG /WAIT davor). Die geladene CONFIG.SYS
   bleibt dabei, wie sie ist */
static short ae_logon(short on)
{
    WORD sg = cfg_seg, n = cfg_n, n0 = cfg_n0, i, z, p, pz, s;
    BYTE dy = cfg_dirty, nb = cfg_nobak;
    char __far *b;
    short r = 0, rem;
    cfg_seg = 0;
    scpy(cfg_path + 3, "AUTOEXEC.CMD", 16);
    if (cfg_load()) {
        p = pz = 0;
        for (i = 0; i < cfg_n; i = cfg_next(z)) {
            z = cfg_eol(i);
            b = CFGB;
            s = i;
            rem = z - i > 4 && upc(b[i]) == 'R' && upc(b[i + 1]) == 'E' &&
                  upc(b[i + 2]) == 'M' && b[i + 3] == ' ';
            if (rem)
                s += 4;
            /* "LOGON" allein oder mit Schaltern, kein Satz im Kommentar  */
            if (z - s >= 5 && upc(b[s]) == 'L' && upc(b[s + 1]) == 'O' &&
                upc(b[s + 2]) == 'G' && upc(b[s + 3]) == 'O' && upc(b[s + 4]) == 'N' &&
                (z - s == 5 || (b[s + 5] == ' ' && (!rem || b[s + 6] == '/')))) {
                r = rem ? 0 : 1;
                if (on < 0) {
                    if (r)
                        break;
                } else if (on && rem) {
                    cfg_repl(i, i + 4, "");
                    b = CFGB;
                    if (pz - p > 14 && upc(b[p]) == 'R' && upc(b[p + 4]) == 'I' &&
                        upc(b[p + 5]) == 'P' && upc(b[p + 6]) == 'C')
                        cfg_repl(p, p + 4, "");
                    r = 1;
                    break;
                } else if (!on && !rem) {
                    cfg_repl(i, i, "REM ");
                    r = 0;
                    break;
                } else if (on)
                    break;              /* steht schon da                 */
            }
            p = i;
            pz = z;
        }
        if (on == 1 && !r) {            /* keine Zeile da: hinten an      */
            if (cfg_n && CFGB[cfg_n - 1] != '\n')
                cfg_repl(cfg_n, cfg_n, "\r\n");
            cfg_repl(cfg_n, cfg_n, "IPCONFIG /WAIT:10 > NUL\r\nLOGON\r\n");
            r = 1;
        }
        if (cfg_save())
            r = -1;
    }
    scpy(cfg_path + 3, "CONFIG.SYS", 16);
    cfg_seg = sg;
    cfg_n = n;
    cfg_n0 = n0;
    cfg_dirty = dy;
    cfg_nobak = nb;
    return r;
}
static void dom_show(HWND h)            /* Zustand und Knoepfe            */
{
    BOOL i = d_st == DS_IDLE;
    if (n_dom) {
        scpy(tmp, "Mitglied der Dom\xE4ne ", sizeof(tmp));
        scat(tmp, d_dom);
        scat(tmp, " (");
        scat(tmp, d_dc);
        scat(tmp, ")");
    } else
        scpy(tmp, "Dieser Rechner geh\xF6rt zu keiner Dom\xE4ne.", sizeof(tmp));
    set_if(h, 40, tmp);
    set_if(h, ID_DGO, n_dom ? "Aus&treten" : "Bei&treten");
    set_if(h, 46, d_st == DS_IDLE ? d_msg : "Bitte warten, der Dom\xE4nencontroller "
                                            "wird gefragt ...");
    en(h, 41, i && !n_dom);
    en(h, 42, i && !n_dom);
    en(h, 43, i);
    en(h, 44, i);
    en(h, 45, i && !n_dom);
    en(h, 48, i);
    en(h, ID_DGO, i);
    en(h, IDCANCEL, i);
}
static void dom_fin(HWND h, short ok)   /* Vorgang zu Ende                */
{
    WORD k;
    for (k = 0; k < sizeof(d_pw); k++)
        d_pw[k] = 0;
    GuiSetDlgItemText(h, 44, "");
    d_st = DS_IDLE;
    DosSetEnv("KRB5CCNAME=");
    if (ok) {
        k = n_dom;
        dom_load();
        if (!k && n_dom) {
            if (is(h, 48))              /* Haken gilt erst als Mitglied   */
                ae_logon(1);
            if (!s_eq(n_host, d_name)) {        /* wie das Rechnerkonto   */
                scpy(n_host, d_name, sizeof(n_host));
                set_host();
            }
        }
        if (k && !n_dom) {
            chk(h, 48, 0);
            ae_logon(0);
        }
    }
    dom_show(h);
    GuiSendMessage(h, WM_NEXTDLGCTL, GuiGetDlgItem(h, ok ? IDCANCEL : 44), 1);
}
/* Ausgabe -> d_msg (ANSI); Zeilenenden werden Leerzeichen */
static void dom_text(void)
{
    WORD k, n = 0;
    d_out[d_no] = 0;
    for (k = 0; d_out[k] && n < sizeof(d_msg) - 1; k++)
        if (d_out[k] == '\r' || d_out[k] == '\n') {
            if (n && d_msg[n - 1] != ' ')
                d_msg[n++] = ' ';
        } else
            d_msg[n++] = d_out[k];
    d_msg[n] = 0;
    GuiOemToAnsi(d_msg, d_msg);
}
static void dom_tick(HWND h)
{
    static struct fapi_cwait cw;
    WORD r;
    if (d_st == DS_IDLE || !d_end)
        return;
    cw.pid = d_pid;
    r = fapi_call(FAPI_CWAIT, (WORD)&cw, CW_NOWAIT, 0);
    if (r == FAPI_ERR_AGAIN)
        return;
    DosClose(d_rd);
    r = r || cw.rcab;                   /* 0 = gelungen                   */
    if (d_st == DS_WIPE) {
        DosDelete(d_cc);                /* falls KDESTROY fehlt           */
        dom_fin(h, d_ok);
        return;
    }
    dom_text();
    if (d_st == DS_KINIT && !r) {
        d_prog("DOMJOIN.EXE ");
        if (n_dom)
            scat(line, "/LEAVE");
        else {
            scat(line, d_name);
            GuiGetDlgItemText(h, 45, tmp, 90);
            if (tmp[0]) {
                scat(line, " \"/OU:");
                GuiAnsiToOem(tmp, tmp);
                scat(line, tmp);
                scat(line, "\"");
            }
        }
        if (d_run(0)) {
            d_st = DS_JOIN;
            return;
        }
        scpy(d_msg, "DOMJOIN.EXE l\xE4\xDFt sich nicht starten (Setup-Diskette 8).",
             sizeof(d_msg));
    } else if (d_st == DS_KINIT && d_msg[0] == 'K' && d_msg[1] == 'D')
        scpy(d_msg, "Die Dom\xE4ne wurde nicht gefunden. Als DNS-Server muss meist der "
                    "Dom\xE4nencontroller eingetragen sein.", sizeof(d_msg));
    else if (d_st == DS_JOIN && !r)
        d_ok = 1;
    d_prog("KDESTROY.EXE");
    if (d_run(0))
        d_st = DS_WIPE;
    else {
        DosDelete(d_cc);
        dom_fin(h, d_ok);
    }
}
static void dom_go(HWND h)
{
    static char u[64];
    char *a;
    short k, c;
    if (!n_if) {
        warn(h, "Das Netzwerk ist nicht geladen.", 0);
        return;
    }
    if (!n_dom) {
        GuiGetDlgItemText(h, 41, d_name, sizeof(d_name));
        for (k = 0; d_name[k]; k++) {
            c = upc(d_name[k]);
            if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c == '-' && k)))
                break;
            d_name[k] = (char)c;
        }
        if (!k || d_name[k]) {
            warn(h, "Rechnername: nur Buchstaben, Ziffern und Bindestrich, bis 15 Zeichen.", 41);
            return;
        }
        GuiGetDlgItemText(h, 42, d_dom, sizeof(d_dom));
        for (k = 0; d_dom[k] && d_dom[k] != ' '; k++)
            ;
        if (!k || d_dom[k]) {
            warn(h, "Der Name der Dom\xE4ne fehlt. Beispiel: firma.local", 42);
            return;
        }
    }
    GuiGetDlgItemText(h, 43, u, sizeof(u));
    for (a = u, k = 0; u[k]; k++)       /* DOMAENE\Name                   */
        if (u[k] == '\\')
            a = u + k + 1;
    if (!*a) {
        warn(h, "Der Benutzername fehlt.", 43);
        return;
    }
    for (k = 0; a[k] && a[k] != ' ' && a[k] != '"'; k++)
        ;
    if (a[k]) {
        warn(h, "Der Benutzername enth\xE4lt ung\xFCltige Zeichen.", 43);
        return;
    }
    GuiGetDlgItemText(h, 44, d_pw, sizeof(d_pw) - 2);
    if (!d_pw[0]) {
        warn(h, "Das Kennwort fehlt.", 44);
        return;
    }
    if (n_dom && GuiMessageBox(h, "Der Rechner verl\xE4\xDFt die Dom\xE4ne, sein Konto wird "
                               "gel\xF6scht. Fortfahren?", title,
                               MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    /* eigene Ablage der Tickets */
    if (FAPI_FAILED(DosGetEnv("TEMP", d_cc, 60)) || !d_cc[0]) {
        scpy(d_cc, "C:", sizeof(d_cc));
        d_cc[0] = cfg_path[0];
    }
    if (d_cc[slen(d_cc) - 1] != '\\')
        scat(d_cc, "\\");
    scat(d_cc, "KRB5JOIN.DAT");
    scpy(tmp, "KRB5CCNAME=", sizeof(tmp));
    scat(tmp, d_cc);
    DosSetEnv(tmp);
    d_prog("KINIT.EXE ");
    GuiAnsiToOem(a, a);
    scat(line, a);
    for (k = 0; a[k] && a[k] != '@'; k++)
        ;
    if (!a[k]) {
        scat(line, "@");
        scat(line, d_dom);
    }
    GuiAnsiToOem(d_pw, d_pw);
    scat(d_pw, "\r\n");
    d_ok = 0;
    d_msg[0] = 0;
    if (slen(line) > 126 || !d_run(d_pw)) {
        scpy(d_msg, "KINIT.EXE l\xE4\xDFt sich nicht starten (Setup-Diskette 6).", sizeof(d_msg));
        dom_fin(h, 0);
        return;
    }
    for (k = 0; k < (short)sizeof(d_pw); k++)
        d_pw[k] = 0;
    d_st = DS_KINIT;
    dom_show(h);
}
static long d_domain(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    switch (m) {
    case WM_INITDIALOG:
        GuiSendDlgItemMessage(h, 41, EM_LIMITTEXT, 15, 0);
        GuiSendDlgItemMessage(h, 42, EM_LIMITTEXT, 62, 0);
        GuiSendDlgItemMessage(h, 43, EM_LIMITTEXT, 62, 0);
        GuiSendDlgItemMessage(h, 44, EM_LIMITTEXT, 62, 0);
        GuiSendDlgItemMessage(h, 45, EM_LIMITTEXT, 80, 0);
        GuiSetDlgItemText(h, 41, d_name);
        GuiSetDlgItemText(h, 42, d_dom);
        GuiSetDlgItemText(h, 43, "Administrator");
        d_log = ae_logon(-1) == 1;
        chk(h, 48, n_dom ? d_log : 1);
        dom_show(h);
        GuiSetTimer(h, 1, 300);
        return 1;
    case WM_TIMER:
        dom_tick(h);
        return 1;
    case WM_COMMAND:
        switch (wp) {
        case 48:
            if (n_dom && ae_logon(is(h, 48)) < 0)
                warn(h, "Die AUTOEXEC.CMD lie\xDF sich nicht schreiben.", 0);
            return 1;
        case ID_DGO:
        case IDOK:
            if (d_st == DS_IDLE)
                dom_go(h);
            return 1;
        case IDCANCEL:
            if (d_st == DS_IDLE)
                GuiEndDialog(h, wp);
            return 1;
        }
    }
    return 0;
}
static void a_dom(HWND own)
{
    struct dlgb d;
    short was = n_dom, k;
    title = "Dom\xE4ne";
    if (!n_dom) {                       /* Vorschlaege                    */
        GuiGetDlgItemText(own, 27, d_name, sizeof(d_name));
        for (k = 0; d_name[k]; k++)
            d_name[k] = (char)upc(d_name[k]);
        d_dom[0] = 0;
        if (n_if && ifget(0))
            scpy(d_dom, ni.domain, sizeof(d_dom));
    }
    d_msg[0] = 0;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 5, 12, 240, 190, title);
    DlgItem(&d, 8, 8, 226, 10, 40, SS_LEFT, "STATIC", "");
    LBL(8, 24, 66, "Rechner&name:");
    EDIT(78, 22, 90, 41);
    LBL(8, 39, 66, "&Dom\xE4ne:");
    EDIT(78, 37, 152, 42);
    GROUP(6, 54, 228, 61, "Konto, das Rechner anlegen darf");
    LBL(14, 68, 62, "&Benutzername:");
    EDIT(78, 66, 152, 43);
    LBL(14, 83, 62, "&Kennwort:");
    DlgItem(&d, 78, 81, 152, 12, 44, ES_LEFT | ES_AUTOHSCROLL | ES_PASSWORD | WS_BORDER |
            WS_TABSTOP, "EDIT", "");
    LBL(14, 98, 62, "&OU (leer: keine):");
    EDIT(78, 96, 152, 45);
    DlgItem(&d, 8, 120, 226, 10, 48, BS_AUTOCHECKBOX | WS_TABSTOP | WS_GROUP, "BUTTON",
            "Beim Start an der Dom\xE4ne an&melden (LOGON)");
    DlgItem(&d, 8, 134, 226, 34, 46, SS_LEFT, "STATIC", "");
    DlgItem(&d, 66, 171, 50, 14, ID_DGO, BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", "");
    DlgItem(&d, 124, 171, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Schlie\xDF" "en");
    GuiDialogBox(tpl, d.n, own, d_domain, 0);
    title = "Netzwerk";
    if (n_dom && !was)
        GuiSetDlgItemText(own, 27, n_host);
    en(own, 27, !n_dom);
}
#endif

static long d_net(HWND h, WORD m, WORD wp, DWORD lp)
{
    short k;
    BYTE mk[4];
    switch (m) {
    case WM_INITDIALOG:
        for (k = 0; k < n_if; k++) {
            ifget(k);
            scpy(tmp, "Karte ", 20);
            catw(tmp, k);
            scat(tmp, ": ");
            scat(tmp, ni.name);
            cb_add(h, 10, tmp);
        }
        if (!n_if) {
            cb_add(h, 10, "(keine)");
            en(h, 15, 0);
            en(h, 16, 0);
        }
        cb_set(h, 10, 0);
        chk(h, n_dhcp ? 20 : 21, 1);
        mask4(mk, n_mask);
        if (n_dhcp && n_if && ifget(0) && (k = first4()) >= 0) {
            for (wp = 0; wp < 4; wp++) {        /* Vorschlag: was DHCP gab */
                n_ip[wp] = ni.addr[k].a[12 + wp];
                n_gw[wp] = net_is4(ni.gw4) ? ni.gw4[12 + wp] : 0;
#ifdef FAPI32
                n_dns[0][wp] = net_is4(ni.dns[0]) ? ni.dns[0][12 + wp] : 0;
                n_dns[1][wp] = net_is4(ni.dns[1]) ? ni.dns[1][12 + wp] : 0;
#endif
            }
            mask4(mk, ni.addr[k].plen - 96);
        }
        put4(h, 22, n_ip);
        put4(h, 23, mk);
        put4(h, 24, n_gw);
        put4(h, 25, n_dns[0]);
        put4(h, 26, n_dns[1]);
        for (k = 22; k <= 26; k++)
            GuiSendDlgItemMessage(h, k, EM_LIMITTEXT, 15, 0);
        GuiSendDlgItemMessage(h, 27, EM_LIMITTEXT, 31, 0);
        GuiSetDlgItemText(h, 27, n_host);
        en(h, 27, !n_dom);
#ifndef FAPI32
        chk(h, 28, n_fw);
        chk(h, 29, n_v6);
#endif
        net_en(h);
        net_now(h);
        center(h);
        GuiSetTimer(h, 1, 1000);
        return 1;
    case WM_TIMER:
        net_now(h);
        return 1;
    case WM_COMMAND:
        switch (wp) {
        case 10:
            if (HIWORD(lp) == CBN_SELCHANGE && (k = cb_cur(h, 10)) >= 0) {
                n_cur = k;
                net_now(h);
            }
            return 1;
        case 15: case 16:                       /* Erneuern, Freigeben    */
            nc.ifc = n_cur;
            nc.arg = wp - 15;
            DosNet(NET_DHCP, &nc, sizeof(nc));
            net_now(h);
            return 1;
        case 20: case 21:
            net_en(h);
            return 1;
#ifndef FAPI32
        case 17:
            a_dom(h);
            return 1;
#endif
        case IDOK:
            if (!net_take(h))
                return 1;
            scpy(ts, n_host, sizeof(ts));
            if (!n_dom)
                GuiGetDlgItemText(h, 27, n_host, sizeof(n_host));
#ifdef FAPI32
            h_neu = !s_eq(ts, n_host);  /* erst nach der Zeile RUN=       */
#else
            if (!n_dom && !s_eq(ts, n_host))
                set_host();
#endif
        case IDCANCEL:
            GuiEndDialog(h, wp);
            return 1;
        }
    }
    return 0;
}
static void a_net(void)
{
    struct dlgb d;
    short k, y;
    title = "Netzwerk";
    if (!cfg_load()) {
        warn(0, "Die CONFIG.SYS l\xE4\xDFt sich nicht lesen.", 0);
        return;
    }
    for (n_if = 0; n_if < 4 && ifget(n_if); n_if++)
        ;
#ifdef FAPI32
    if (!n_if) {
        cfg_free();
        warn(0, "Dieser Rechner hat keine Netzwerkkarte, die AT-DOS kennt.", 0);
        return;
    }
    tcp_load();
#else
    if (!tcp_load()) {
        cfg_free();
        warn(0, "Auf diesem Rechner ist kein Netzwerk eingerichtet.\n\nSETUP /HW sucht "
                "Netzwerkkarten und tr\xE4gt die Treiber in die CONFIG.SYS ein.", 0);
        return;
    }
#endif
    if (n_if && ifget(0))
        scpy(n_host, ni.host, sizeof(n_host));
    if (!n_host[0] && FAPI_FAILED(DosGetEnv("COMPUTERNAME", n_host, sizeof(n_host))))
        scpy(n_host, "ATDOS", sizeof(n_host));
#ifndef FAPI32
    dom_load();                 /* Mitglied: Name steht im Rechnerkonto   */
#endif
    n_rows = n_v6 ? 4 + NET_MAXADDR - 1 : 4;
    y = 9 * (n_rows - 4);                   /* eng gesetzt: muss auf      */
                                            /* 640x480 passen (480 = 240)  */
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 250,
#ifdef FAPI32
             174 + y,
#else
             199 + y,
#endif
             title);
    COMBO(8, 6, 118, 60, 10);
    DlgItem(&d, 132, 5, 52, 14, 15, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Erneuern");
    DlgItem(&d, 190, 5, 52, 14, 16, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Frei&geben");
    for (k = 0; k < n_rows; k++)
        DlgItem(&d, 8, 22 + 9 * k, 236, 10, N_ST + k, SS_LEFT, "STATIC", "");
    GROUP(6, 60 + y, 238, 63, "IP-Adresse der Karte 0");
    RADIO1(14, 70 + y, 200, 20, "&Automatisch beziehen (DHCP)");
    RADIO(14, 83 + y, 72, 21, "&Fest:");
    LBL(90, 84 + y, 60, "&IP-Adresse:");
    EDIT(152, 82 + y, 84, 22);
    LBL(90, 97 + y, 60, "&Subnetzmaske:");
    EDIT(152, 95 + y, 84, 23);
    LBL(90, 110 + y, 60, "Ga&teway:");
    EDIT(152, 108 + y, 84, 24);
    DlgItem(&d, 8, 129 + y, 56, 10, 0xFFFF, SS_LEFT | WS_GROUP, "STATIC", "&DNS-Server:");
    EDIT(66, 127 + y, 84, 25);
    EDIT(158, 127 + y, 84, 26);
#ifndef FAPI32
    LBL(66, 140 + y, 178, "Leer: DNS-Server vom DHCP nehmen.");
#endif
#ifdef FAPI32
    LBL(8, 142 + y, 56, "&Rechnername:");
    EDIT(66, 140 + y, 84, 27);
#else
    LBL(8, 154 + y, 56, "&Rechnername:");
    EDIT(66, 152 + y, 84, 27);
#endif
#ifdef FAPI32
    okcancel(&d, 156 + y, 250);
#else
    DlgItem(&d, 158, 151 + y, 84, 14, 17, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "D&om\xE4ne...");
    DlgItem(&d, 8, 168 + y, 110, 10, 28, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "Fire&wall einschalten");
    DlgItem(&d, 124, 168 + y, 118, 10, 29, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "IPv&6 verwenden");
    okcancel(&d, 181 + y, 250);
#endif
    if (GuiDialogBox(tpl, d.n, 0, d_net, 0) != IDOK) {
        cfg_free();
        return;
    }
    scpy(line, n_dev, sizeof(line));
    if (!n_dhcp) {
        scat(line, " /IP:");
        cat4(line, n_ip);
        scat(line, "/");
        catw(line, n_mask);
        if (!zero(n_gw, 4)) {
            scat(line, " /GW:");
            cat4(line, n_gw);
        }
    }
#ifdef FAPI32
    if (!n_dhcp && !zero(n_dns[0], 4)) {
#else
    if (!zero(n_dns[0], 4)) {
#endif
        scat(line, " /DNS:");
        cat4(line, n_dns[0]);
        if (!zero(n_dns[1], 4)) {
            scat(line, ",");
            cat4(line, n_dns[1]);
        }
    }
#ifndef FAPI32
    if (n_hsw[0]) {
        scat(line, " /HOST:");
        scat(line, n_hsw);
    }
    if (!n_fw)
        scat(line, " /NOFW");
    if (!n_v6)
        scat(line, " /NOIPV6");
#endif
    scat(line, n_keep);
#ifdef FAPI32
    scpy(n_line, line, sizeof(n_line));     /* finish braucht line    */
    for (k = t_s; k < (short)t_e && CFGB[k] == n_line[k - t_s]; k++)
        ;
    y = !t_e || k < (short)t_e || n_line[t_e - t_s];
    if (t_e)
        cfg_line(t_s, t_e, line);
    else
        cfg_put("RUN=DHCP.EXE", line);
    if (y)
        net_now2(n_line + slen(n_dev) + 1);
    if (h_neu) {
        set_host();
        finish(0, 0);
    } else if (cfg_save())
        warn(0, "Die CONFIG.SYS lie\xDF sich nicht schreiben. Die Adresse gilt nur bis zum "
                "Ausschalten.", 0);
#else
    if (slen(line) > 127) {
        warn(0, "Die Zeile DEVICE=TCPIP.SYS w\xFCrde l\xE4nger als 127 Zeichen. Es wurde "
                "nichts ge\xE4ndert.", 0);
        cfg_free();
        return;
    }
    cfg_line(t_s, t_e, line);
    finish(0, 0);
#endif
}

#include "ctl_con.c"
#include "ctl_svc.c"

void main(void)
{
    static char args[FAPI_ARGLEN];
    const char *a = args;
    if (!GuiInit("CTLSYS")) {
        puts("CTLSYS l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    DosGetArgs(args);
    while (*a == ' ' || *a == '/')
        a++;
    if (upc(*a) == 'N')
        a_net();
    else if (upc(*a) == 'K')
        a_con();
    else if (upc(*a) == 'D')
        a_svc();
#ifndef FAPI32
    else
        a_sys();
#endif
    GuiTerm();
    DosExit(0);
}
