/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ctl_cpl.c - fremde Module (.CPL) der Systemsteuerung, per #include in
 * task_control.c (docs/GUI-NATIV.md "Ausbau 6.7, Stufe 3").
 *
 * Ein .CPL ist eine Win16-DLL mit CPlApplet; ein FX-Programm kann sie nicht
 * laden. Das macht der Helfer CPLRUN.EXE (gui/cplrun.c): einmal je Datei
 * fragt er Namen, Erklaerung und Symbolnummer ab und legt sie in der
 * CONTROL.INI ab; danach laeuft er nur noch, wenn ein Bereich geoeffnet
 * wird. Ohne .CPL startet er nie.
 *
 *   CONTROL.INI [AT-DOS CPL]  DATEI.CPL=Stand,Anzahl
 *               [CPL DATEI.CPL]  0=Symbol|Name|Erklaerung
 *
 * Der Stand (Groesse, Datum, Zeit) steht mit Anzahl 0 da, BEVOR der Helfer
 * das Modul laedt: stuerzt es dabei ab oder ist es keins (Win32), bleibt es
 * draussen, bis sich die Datei aendert.
 */
#define MAXX    17                      /* fremde Bereiche (5 x 6 Symbole) */
#define MAXCF   12                      /* .CPL-Dateien                    */
#define WM_CPLRUN (WM_USER + 100)       /* von CPLRUN: 1 gelesen, 2 Fehler */
#define SEC_CPL "AT-DOS CPL"

static struct { char name[40], info[80]; BYTE file, idx; HICON ico; } cx[MAXX];
static short ncx;
static char cf_path[MAXCF][80];
static short ncf, cpl_busy;
static char ckeys[400];

static const char *base(const char *p)
{
    const char *b = p;
    for (; *p; p++)
        if (*p == '\\' || *p == ':')
            b = p + 1;
    return b;
}
static short is_cpl(const char *s)
{
    short l = slen(s);
    return l > 4 && s_eq(s + l - 4, ".CPL");
}
/* in [MMCPL] auch DLLs: Office traegt odbc=...\ODBCINST.DLL ein */
static short is_mod(const char *s)
{
    short l = slen(s);
    return is_cpl(s) || (l > 4 && s_eq(s + l - 4, ".DLL"));
}
static void hex(char *d, WORD v)
{
    short i;
    for (i = 3; i >= 0; i--, v >>= 4)
        d[i] = "0123456789ABCDEF"[v & 15];
    d[4] = 0;
}
/* von Windows 3.1, hier eigene Bereiche; [don't load] wie dort */
static short cpl_hidden(const char *n)
{
    static char v[8];
    if (s_eq(n, "MAIN.CPL") || s_eq(n, "SND.CPL") || s_eq(n, "CPWIN386.CPL"))
        return 1;
    return GuiGetProfile("CONTROL.INI", "don't load", n, "", v, sizeof(v)) > 0;
}

/* Datei path (Eintrag in fe) aufnehmen; unbekannt -> Helfer starten */
static void cpl_file(HWND h, const char *path)
{
    static char st[24], val[32], sec[24], key[4];
    const char *b = base(path);
    char *p;
    short i, n;
    if (ncf >= MAXCF || slen(path) >= 80 || slen(b) > 12 || cpl_hidden(b))
        return;
    for (i = 0; i < ncf; i++)
        if (s_eq(base(cf_path[i]), b))
            return;
    hex(st, (WORD)(fe.size >> 16));
    hex(st + 4, (WORD)fe.size);
    hex(st + 8, fe.date);
    hex(st + 12, fe.time);
    GuiGetProfile("CONTROL.INI", SEC_CPL, b, "", val, sizeof(val));
    n = val[16] == ',' ? (short)atou(val + 17) : 0;
    p = val + (val[16] == ',' ? 16 : 0);
    *p = 0;
    if (!s_eq(val, st)) {
        if (cpl_busy)
            return;                             /* nacheinander           */
        scpy(tmp, st, sizeof(tmp));
        scat(tmp, ",0");
        GuiWriteProfile("CONTROL.INI", SEC_CPL, b, tmp);
        scpy(tmp, "CPLRUN.EXE /L ", sizeof(tmp));
        num(tmp + slen(tmp), h);
        scat(tmp, " ");
        scat(tmp, st);
        scat(tmp, " ");
        scat(tmp, path);
        if (GuiWinExec(tmp, SW_SHOWNORMAL) < 32)
            GuiWriteProfile("CONTROL.INI", SEC_CPL, b, 0);
        else
            cpl_busy = 1;
        return;
    }
    if (!n)
        return;
    scpy(cf_path[ncf], path, 80);
    scpy(sec, "CPL ", sizeof(sec));
    scat(sec, b);
    for (i = 0; i < n && ncx < MAXX; i++) {
        num(key, i);
        if (GuiGetProfile("CONTROL.INI", sec, key, "", line, sizeof(line)) <= 0)
            continue;
        for (p = line; *p && *p != '|'; p++) ;
        if (!*p)
            continue;
        *p++ = 0;
        scpy(tmp, p, sizeof(tmp));
        for (p = tmp; *p && *p != '|'; p++) ;
        if (*p)
            *p++ = 0;
        scpy(cx[ncx].name, tmp, sizeof(cx[0].name));
        scpy(cx[ncx].info, p, sizeof(cx[0].info));
        cx[ncx].file = (BYTE)ncf;
        cx[ncx].idx = (BYTE)i;
        /* Kennung -> ExtractIcon mit gesetztem oberen Bit */
        cx[ncx].ico = GuiExtractIcon(path, atou(line) | 0x8000u);
        if (cx[ncx].ico <= 1)
            cx[ncx].ico = GuiExtractIcon(path, 0);
        if (cx[ncx].ico <= 1)
            cx[ncx].ico = GuiLoadIcon(IDI_APPLICATION);
        ncx++;
    }
    ncf++;
}

/* Module aus CONTROL.INI [MMCPL] (Name=Datei, ohne Pfad: \DOS\SYSTEM).
   Treiber mit CPlApplet aus SYSTEM.INI [drivers] (Sound-Mapper MSACM.DRV)
   bewusst nicht: MMSYSTEM laedt keine fremden Treiber */
static void cpl_ini(HWND h)
{
    static char dir[80], path[160];
    const char *b;
    WORD n, i;
    ckeys[0] = ckeys[1] = 0;
    GuiGetProfile("CONTROL.INI", "MMCPL", 0, "", ckeys, sizeof(ckeys) - 1);
    for (n = 0; n < sizeof(ckeys) - 1 && ckeys[n]; n += slen(ckeys + n) + 1) {
        GuiGetProfile("CONTROL.INI", "MMCPL", ckeys + n, "", path, 80);
        if (!is_mod(path))                      /* X=, NumApps= ...       */
            continue;
        i = (WORD)(base(path) - path);
        if (!i) {
            scpy(tmp, path, sizeof(tmp));
            scpy(path, windir, 60);
            scat(path, "\\SYSTEM\\");
            i = slen(path);
            scat(path, tmp);
        }
        b = path + i;
        scpy(dir, path, sizeof(dir));
        dir[i > 3 ? i - 1 : i] = 0;             /* C:\ behaelt den Strich */
        for (i = 0; !FAPI_FAILED(DosFindEntry(&fe, i, dir)); i++)
            if (!(fe.attr & 0x18) && s_eq(fe.name, b)) {
                cpl_file(h, path);
                break;
            }
    }
}

/* alle Module wie Windows: [MMCPL], dann <Windows>\SYSTEM\*.CPL */
static void cpl_scan(HWND h)
{
    static char dir[80], path[340];
    WORD n;
    ncx = ncf = 0;
    cpl_ini(h);
    scpy(dir, windir, sizeof(dir) - 8);
    scat(dir, "\\SYSTEM");
    for (n = 0; !FAPI_FAILED(DosFindEntry(&fe, n, dir)); n++)
        if (!(fe.attr & 0x18) && is_cpl(fe.name)) {
            scpy(path, dir, sizeof(path));
            scat(path, "\\");
            scat(path, fe.name);
            cpl_file(h, path);
        }
}

static void cpl_open(HWND h, short i)
{
    scpy(tmp, "CPLRUN.EXE /O ", sizeof(tmp));
    num(tmp + slen(tmp), h);
    scat(tmp, " ");
    num(tmp + slen(tmp), cx[i].idx);
    scat(tmp, " ");
    scat(tmp, cf_path[cx[i].file]);
    run_app(tmp);
}
