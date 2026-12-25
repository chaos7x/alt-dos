/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CTLSYS - Bereiche "System" und "Netzwerk" der Systemsteuerung
 * (docs/GUI-NATIV.md "Ausbau 6.7, Stufe 2"). Eigenes Programm, weil
 * CONTROL.EXE an der Groessengrenze liegt; CONTROL startet es.
 *   CTLSYS SYSTEM     Auslagerungsdatei (SWAPPATH=), Platten-Cache (CACHE=),
 *                     Sprache der Programme (SET LANG=), Knopf zum Geraete-
 *                     Manager (DEVMGR.EXE) - beides nur 6.x
 *   CTLSYS NETZWERK   Zustand der Karten, DHCP erneuern/freigeben; feste
 *                     Adresse, DNS, Firewall, IPv6 in der Zeile
 *                     DEVICE=TCPIP.SYS, Rechnername (/HOST:, HOSTNAME.EXE)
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

static void cfg_cut(char *out, WORD s, WORD e, WORD n)
{
    char __far *b = CFGB;
    while (s < e && --n)
        *out++ = b[s++];
    *out = 0;
}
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

static void center(HWND h)              /* ohne Besitzer: Bildmitte       */
{
    RECT r;
    GuiGetWindowRect(h, &r);
    GuiSetWindowPos(h, 0, (GuiGetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) >> 1,
                    (GuiGetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) >> 1, 0, 0,
                    SWP_NOSIZE | SWP_NOZORDER);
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
                warn(h, "Der Ger\xE4te-Manager fehlt (Setup-Diskette 6).", 0);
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
#define RADIO(x, y, w, id, t) DlgItem(&d, x, y, w, 10, id, BS_AUTORADIOBUTTON | WS_TABSTOP, "BUTTON", t)
#define RADIO1(x, y, w, id, t) DlgItem(&d, x, y, w, 10, id, BS_AUTORADIOBUTTON | WS_TABSTOP | \
                                       WS_GROUP, "BUTTON", t)       /* erster der Gruppe */
#define EDIT(x, y, w, id) DlgItem(&d, x, y, w, 12, id, ES_LEFT | ES_AUTOHSCROLL | WS_BORDER | \
                                  WS_TABSTOP, "EDIT", "")
#define COMBO(x, y, w, hh, id) DlgItem(&d, x, y, w, hh, id, CBS_DROPDOWNLIST | WS_VSCROLL | \
                                       WS_TABSTOP, "COMBOBOX", "")
#define GROUP(x, y, w, hh, t) DlgItem(&d, x, y, w, hh, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", t)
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
    COMBO(110, 164, 80, 50, 40);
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
/* letzte DEVICE-Zeile mit TCPIP.SYS -> 1; zerlegt sie */
static short tcp_load(void)
{
    static const char *const key[3] = { "DEVICE", "DEVICEHIGH", "BASEDEV" };
    WORD i, z, v, e;
    const char *a, *s;
    short k, found = 0;
    char __far *b = CFGB;
    for (i = 0; i < cfg_n; i = cfg_next(z)) {
        z = cfg_eol(i);
        for (k = 0, v = 0; k < 3 && !v; k++)
            v = cfg_kw(i, z, key[k]);
        if (!v)
            continue;
        for (e = v; e < z && b[e] == ' '; e++)
            ;
        while (e < z && b[e] != ' ' && b[e] != '/')
            e++;
        cfg_cut(tmp, v, e, sizeof(tmp));
        k = slen(tmp);
        if (k < 9 || !s_eq(tmp + k - 9, "TCPIP.SYS") ||
            (k > 9 && tmp[k - 10] != '\\' && tmp[k - 10] != ' ' && tmp[k - 10] != ':'))
            continue;
        t_s = i;
        t_e = z;
        cfg_cut(n_dev, i, e, sizeof(n_dev));
        cfg_cut(line, e, z, 130);
        found = 1;
    }
    if (!found)
        return 0;
    n_dhcp = n_fw = n_v6 = 1;
    n_mask = 24;
    n_keep[0] = 0;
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
    for (k = 0; k < 2; k++)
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
    n_fw = is(h, 28);
    n_v6 = is(h, 29);
    return 1;
}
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
        chk(h, 28, n_fw);
        chk(h, 29, n_v6);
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
        case IDOK:
            if (!net_take(h))
                return 1;
            scpy(ts, n_host, sizeof(ts));
            if (!n_dom)
                GuiGetDlgItemText(h, 27, n_host, sizeof(n_host));
            if (!n_dom && !s_eq(ts, n_host)) {
                /* /HOST: fuer den naechsten Start; HOSTNAME.EXE setzt den
                   Namen gleich und schreibt die Datei HOSTNAME, die ein
                   HOSTNAME /LOAD in der AUTOEXEC.CMD vorzieht (5.x hat das
                   Programm nur auf der Platte: fehlt es, reicht /HOST:) */
                scpy(n_hsw, n_host, sizeof(n_hsw));
                scpy(line, "C:\\DOS\\HOSTNAME.EXE ", 60);
                line[0] = cfg_path[0];
                scat(line, n_host);
                DosExecPgm(line, EXEC_DETACH);
            }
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
    WORD f;
    short k, y;
    title = "Netzwerk";
    if (!cfg_load()) {
        warn(0, "Die CONFIG.SYS l\xE4\xDFt sich nicht lesen.", 0);
        return;
    }
    for (n_if = 0; n_if < 4 && ifget(n_if); n_if++)
        ;
    if (!tcp_load()) {
        cfg_free();
        warn(0, "Auf diesem Rechner ist kein Netzwerk eingerichtet.\n\nSETUP /HW sucht "
                "Netzwerkkarten und tr\xE4gt die Treiber in die CONFIG.SYS ein.", 0);
        return;
    }
    if (n_if && ifget(0))
        scpy(n_host, ni.host, sizeof(n_host));
    if (!n_host[0] && FAPI_FAILED(DosGetEnv("COMPUTERNAME", n_host, sizeof(n_host))))
        scpy(n_host, "ATDOS", sizeof(n_host));
    /* Mitglied einer Domaene: der Name steht im Rechnerkonto (DOMJOIN) */
    scpy(line, "C:\\DOS\\SYSTEM\\DOMAIN.KEY", 60);
    line[0] = cfg_path[0];
    f = DosOpen(line);
    if (!FAPI_FAILED(f)) {
        n_dom = 1;
        DosClose(f);
    }
    n_rows = n_v6 ? 4 + NET_MAXADDR - 1 : 4;
    y = 9 * (n_rows - 4);                   /* eng gesetzt: muss auf      */
                                            /* 640x480 passen (480 = 240)  */
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 250, 199 + y, title);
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
    LBL(66, 140 + y, 178, "Leer: DNS-Server vom DHCP nehmen.");
    LBL(8, 154 + y, 56, "&Rechnername:");
    EDIT(66, 152 + y, 84, 27);
    if (n_dom)
        LBL(158, 154 + y, 86, "(Mitglied der Dom\xE4ne)");
    DlgItem(&d, 8, 168 + y, 110, 10, 28, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "Fire&wall einschalten");
    DlgItem(&d, 124, 168 + y, 118, 10, 29, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "IPv&6 verwenden");
    okcancel(&d, 181 + y, 250);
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
    if (!zero(n_dns[0], 4)) {
        scat(line, " /DNS:");
        cat4(line, n_dns[0]);
        if (!zero(n_dns[1], 4)) {
            scat(line, ",");
            cat4(line, n_dns[1]);
        }
    }
    if (n_hsw[0]) {
        scat(line, " /HOST:");
        scat(line, n_hsw);
    }
    if (!n_fw)
        scat(line, " /NOFW");
    if (!n_v6)
        scat(line, " /NOIPV6");
    scat(line, n_keep);
    if (slen(line) > 127) {
        warn(0, "Die Zeile DEVICE=TCPIP.SYS w\xFCrde l\xE4nger als 127 Zeichen. Es wurde "
                "nichts ge\xE4ndert.", 0);
        cfg_free();
        return;
    }
    cfg_line(t_s, t_e, line);
    finish(0, 0);
}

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
    else
        a_sys();
    GuiTerm();
    DosExit(0);
}
