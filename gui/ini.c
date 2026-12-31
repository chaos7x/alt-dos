/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - INI-Dateien wie Windows 3.x (Get/WritePrivateProfileString,
 * WIN.INI ueber Get/WriteProfileString). Eigener Code.
 *
 * Eine Datei zur Zeit liegt im Speicher (Segment ini_sel, bis INI_MAX Byte);
 * Lesen sucht Abschnitt und Schluessel ohne Gross/klein, Schreiben aendert
 * den Puffer und schreibt die Datei sofort ganz zurueck. Dateinamen ohne
 * Pfad liegen im Windows-Verzeichnis (%WINDIR%, sonst X:\DOS auf dem
 * Laufwerk der Oberflaeche, bei alten Installationen X:\DOS\GUI - windir).
 */
#include "gui.h"

#define INI_MAX 0xFF00u                /* wie Windows 3.1 bis 64 KB (SETDATA.INI
                                           von CorelDRAW 5: 53 KB) */

static WORD ini_sel, ini_len;
static char ini_name[FAPI_PATHLEN];     /* geladene Datei ("" = keine)   */
static char ini_path[FAPI_PATHLEN];
static char win_dir[FAPI_PATHLEN];

#define IB ((char FAR *)MKFP(ini_sel, 0))

static char up(char c) { return (char)(c >= 'a' && c <= 'z' ? c - 32 : c); }

/* Laufwerk der Oberflaeche: das von COMSPEC, wenn dort \DOS\GUI.EXE
   liegt, sonst das aktuelle (Start von Diskette 1: COMSPEC ist A:, GUI.EXE,
   Zeichensatz und Symbole liegen auf der Platte), sonst C: */
char gui_drive(void)
{
    static char drv, t[] = "C:\\DOS\\GUI.EXE";
    static char cs[FAPI_PATHLEN];
    WORD h, k;
    if (drv)
        return drv;
    for (k = 0; k < 3; k++) {
        if (k == 0) {
            if (NK_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) || cs[1] != ':')
                continue;
            t[0] = cs[0] & 0xDF;
        } else
            t[0] = k == 1 ? (char)('A' + DosQCurDisk()) : 'C';
        h = DosOpen(t);
        if (!NK_FAILED(h)) {
            DosClose(h);
            return drv = t[0];
        }
    }
    return drv = 'C';
}

/* Windows-Verzeichnis (docs/SYSTEM-DATEN.md "Systemverzeichnisse"):
   %WINDIR%, sonst X:\DOS wie fuer die Befehle (GetSystemDirectory dann
   X:\DOS\SYSTEM neben den Treibern). Installationen von vor dem
   14.12.2026 hatten X:\DOS\GUI - liegt dort WIN.INI und in X:\DOS
   keine, bleibt es dabei (Programme haben den Pfad in ihre INI-Dateien
   und die Registry geschrieben). */
static const char __far wd_dos[] = "C:\\DOS";
static const char __far wd_gui[] = "\\GUI";
static const char __far wd_ini[] = "\\WIN.INI";

static int wd_has(WORD l)               /* win_dir[0..l) + \WIN.INI da? */
{
    WORD h;
    fstrncpy(win_dir + l, wd_ini, sizeof(win_dir) - l);
    h = DosOpen(win_dir);
    win_dir[l] = 0;
    if (NK_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}

static void windir_get(void)
{
    /* hoechstens 52 Zeichen: die GUI fragt intern mit 60- bis 80-Byte-
       Puffern, und zu kleine Puffer bleiben seit 21.12.2026 leer */
    if (!NK_FAILED(DosGetEnv("WINDIR", win_dir, sizeof(win_dir))) && win_dir[0]
        && fstrlen(win_dir) <= 52)
        return;
    fstrncpy(win_dir, wd_dos, sizeof(win_dir));
    win_dir[0] = gui_drive();
    if (!wd_has(6)) {
        fstrncpy(win_dir + 6, wd_gui, sizeof(win_dir) - 6);
        if (!wd_has(10))
            win_dir[6] = 0;
    }
}

/* Die INI-Dateien des Programm- und des Datei-Managers heissen seit
   24.12.2026 englisch (Wunsch des Nutzers). Mit AT vorn, weil PROGMAN.INI
   und WINFILE.INI Windows gehoeren, wenn WINDIR dorthin zeigt. Beim ersten
   Griff ins Verzeichnis bekommen alte Dateien den neuen Namen - nur, wenn
   es die neue noch nicht gibt. ini_path ist hier noch frei. */
static const char __far wd_ren[] =
    "\\PROGRAMM.INI\0\\ATPROG.INI\0\\DATEIEN.INI\0\\ATFILE.INI\0";
static void windir(void)
{
    const char __far *t;
    WORD h, l;
    if (win_dir[0])
        return;
    windir_get();
    l = fstrlen(win_dir);
    if (l + 14 > sizeof(win_dir))
        return;
    for (t = wd_ren; *t; t += fstrlen(t) + 1) {
        fstrncpy(ini_path, win_dir, sizeof(ini_path));
        fstrncpy(win_dir + l, t, sizeof(win_dir) - l);
        t += fstrlen(t) + 1;
        fstrncpy(ini_path + l, t, sizeof(ini_path) - l);
        h = DosOpen(ini_path);
        if (NK_FAILED(h))
            DosMove(win_dir, ini_path);
        else
            DosClose(h);
        win_dir[l] = 0;
    }
}

/* Wie Windows 3.1 (SDK): passt der Pfad samt Null nicht in n Byte,
   bleibt der Puffer unberuehrt und die Antwort ist die noetige Groesse
   (win16test sysdir.c, auch NULL/0 fragt so die Laenge ab). */
static WORD dir_out(LPSTR buf, WORD n, WORD l)
{
    if (!buf || l + 1 > n)
        return l + 1;
    fstrncpy(buf, win_dir, l + 1);
    return l;
}

WORD API GetWindowsDirectory(LPSTR buf, WORD n)
{
    windir();
    return dir_out(buf, n, fstrlen(win_dir));
}
WORD API GetSystemDirectory(LPSTR buf, WORD n)
{
    static char made;
    WORD r, w;
    windir();
    w = fstrlen(win_dir);
    if (w + 8 > sizeof(win_dir))
        return dir_out(buf, n, w);
    fstrncpy(win_dir + w, "\\SYSTEM", 8);
    /* wie bei Windows muss es das Verzeichnis geben: Office-Setup
       kopiert DDEML.DLL/COMMDLG.DLL hinein und meldete sonst
       "Pfad ... nicht erstellbar" (vom Nutzer in 86Box gemeldet) */
    if (!made) {
        made = 1;
        DosMkDir(win_dir);
    }
    r = dir_out(buf, n, w + 7);
    win_dir[w] = 0;
    return r;
}

/* voller Pfad der INI-Datei -> ini_path */
static void ini_full(LPCSTR f)
{
    LPCSTR p;
    WORD i = 0;
    for (p = f; *p; p++)
        if (*p == '\\' || *p == ':' || *p == '/')
            break;
    if (*p) {
        fstrncpy(ini_path, f, sizeof(ini_path));
    } else {
        windir();
        fstrncpy(ini_path, win_dir, sizeof(ini_path));
        i = fstrlen(ini_path);
        if (i && ini_path[i - 1] != '\\' && i < sizeof(ini_path) - 1)
            ini_path[i++] = '\\';
        fstrncpy(ini_path + i, f, sizeof(ini_path) - i);
    }
    for (i = 0; ini_path[i]; i++)
        ini_path[i] = up(ini_path[i]);
}

static void sec_forget(void);
static void ini_load(LPCSTR f)
{
    WORD h, r;
    ini_full(f);
    if (!fstricmp(ini_path, ini_name))
        return;
    if (!ini_sel && !(ini_sel = seg_new(INI_MAX + 2)))
        return;
    fstrncpy(ini_name, ini_path, sizeof(ini_name));
    ini_len = 0;
    sec_forget();
    h = DosOpen(ini_path);
    if (NK_FAILED(h))
        return;
    do {                                /* je Aufruf hoechstens 7000h */
        r = fapi_sel(NK_READ, ini_sel, h, ini_len,
                     INI_MAX - ini_len > 0x7000u ? 0x7000u : INI_MAX - ini_len);
        if (NK_FAILED(r))
            break;
        ini_len += r;
    } while (r && ini_len < INI_MAX);
    DosClose(h);
    sec_forget();
}

static void ini_save(void)
{
    WORD h, i;
    static char dir[FAPI_PATHLEN];
    h = DosCreate(ini_path);
    if (NK_FAILED(h)) {                       /* Verzeichnis anlegen   */
        fstrncpy(dir, ini_path, sizeof(dir));
        for (i = fstrlen(dir); i && dir[i - 1] != '\\'; i--)
            ;
        if (i > 3) {
            dir[i - 1] = 0;
            DosMkDir(dir);
        }
        h = DosCreate(ini_path);
        if (NK_FAILED(h)) {
            glogs("INI nicht schreibbar: ", ini_path);
            return;
        }
    }
    for (i = 0; i < ini_len; ) {                /* je Aufruf bis 7000h   */
        WORD n = ini_len - i > 0x7000u ? 0x7000u : ini_len - i;
        if (NK_FAILED(fapi_sel(NK_WRITE, ini_sel, h, i, n)))
            break;
        i += n;
    }
    DosClose(h);
}

/* Zeile ab o: Ende (vor CR/LF) und naechste Zeile. Gesucht wird mit
   SCASB nach LF; nur Dateien mit einem CR ohne LF (ini_cr) gehen Zeichen
   fuer Zeichen (auf dem 286 kostete das beim Start von Word 3 s) */
static WORD lf_left(char FAR *p, WORD n);   /* n > 0 -> Rest ab dem LF    */
#pragma aux lf_left = "mov al,10" "repne scasb" "jne l1" "inc cx" "l1:" \
    parm [es di] [cx] value [cx] modify exact [ax cx di];
static WORD cr_left(char FAR *p, WORD n);
#pragma aux cr_left = "mov al,13" "repne scasb" "jne l1" "inc cx" "l1:" \
    parm [es di] [cx] value [cx] modify exact [ax cx di];
static BYTE __far ini_cr;
static void cr_check(void)
{
    WORD o;
    ini_cr = 0;
    for (o = 0; o < ini_len; o++) {
        o += ini_len - o - cr_left(IB + o, ini_len - o);
        if (o < ini_len && (o + 1 == ini_len || IB[o + 1] != '\n')) {
            ini_cr = 1;
            return;
        }
    }
}
static WORD lend(WORD o)
{
    WORD e;
    if (o >= ini_len)
        return o;
    if (ini_cr) {
        while (o < ini_len && IB[o] != '\r' && IB[o] != '\n')
            o++;
        return o;
    }
    e = ini_len - lf_left(IB + o, ini_len - o);
    return e > o && e < ini_len && IB[e - 1] == '\r' ? e - 1 : e;
}
static WORD eol(WORD o)                 /* Zeilenende -> naechste Zeile   */
{
    if (o < ini_len && IB[o] == '\r') o++;
    if (o < ini_len && IB[o] == '\n') o++;
    return o;
}
static WORD lnext(WORD o)
{
    return eol(lend(o));
}
static WORD skipsp(WORD o, WORD e)
{
    while (o < e && (IB[o] == ' ' || IB[o] == '\t'))
        o++;
    return o;
}
/* Text o..e gleich s (ohne Gross/klein, Leerzeichen hinten egal) */
static int same(WORD o, WORD e, LPCSTR s)
{
    while (e > o && (IB[e - 1] == ' ' || IB[e - 1] == '\t'))
        e--;
    while (o < e && *s) {
        if (up(IB[o]) != up(*s))
            return 0;
        o++, s++;
    }
    return o == e && !*s;
}

/* Abschnitt suchen: -> Stelle der ersten Zeile danach, 0xFFFF = fehlt.
   Der letzte bleibt gemerkt (Programme fragen einen nach dem anderen
   Schluessel desselben Abschnitts); ini_load und splice vergessen ihn */
static char __far ls_name[64];
static WORD __far ls_off;
static BYTE __far ls_ok;
static void sec_forget(void)
{
    ls_ok = 0;
    cr_check();
}
static WORD sec_find(LPCSTR sec)
{
    WORD o = 0, e, a, b;
    if (ls_ok && !fstricmp(ls_name, sec))
        return ls_off;
    while (o < ini_len) {
        a = skipsp(o, ini_len);
        e = lend(a);
        if (a < e && IB[a] == '[') {
            for (b = a + 1; b < e && IB[b] != ']'; b++)
                ;
            if (b < e && same(a + 1, b, sec)) {
                o = eol(e);
                if (fstrlen(sec) < sizeof(ls_name)) {
                    fstrncpy(ls_name, sec, sizeof(ls_name));
                    ls_off = o;
                    ls_ok = 1;
                }
                return o;
            }
        }
        o = eol(e);
    }
    return 0xFFFF;
}
static int is_sec(WORD o)
{
    WORD e = lend(o), a = skipsp(o, e);
    return a < e && IB[a] == '[';
}
/* Schluessel im Abschnitt ab o: -> Zeilenanfang, *v = Wert, 0xFFFF = fehlt */
static WORD key_find(WORD o, LPCSTR key, WORD FAR *v)
{
    WORD e, a, q;
    char c = up(*key);
    for (; o < ini_len; o = eol(e)) {
        a = skipsp(o, ini_len);
        e = lend(a);
        if (a >= e)
            continue;
        if (IB[a] == '[')
            break;
        if (IB[a] == ';' || (c && up(IB[a]) != c))
            continue;
        for (q = a; q < e && IB[q] != '='; q++)
            ;
        if (q < e && same(a, q, key)) {
            /* Windows 3.1 liest den Wert ohne Leerzeichen/Tabs vorn und
               hinten ("Name=  Wert", "Name = Wert" -> "Wert", gemessen
               R_KRNL Profile.Roh.*; CorelDRAW 5 NSHELL.LST) */
            *v = skipsp(q + 1, e);
            return o;
        }
    }
    return 0xFFFF;
}

/* Wert o..Zeilenende ohne Leerzeichen/Anfuehrungszeichen nach buf */
static short copy_val(WORD o, LPSTR buf, short n)
{
    WORD e = lend(o), k = 0;
    /* vorn kuerzt schon key_find; frisch geschriebene Werte liefert
       Windows 3.1 bis zum Neuladen ungekuerzt aus dem Zwischenspeicher -
       das bilden wir nicht nach (abweich.txt) */
    while (e > o && (IB[e - 1] == ' ' || IB[e - 1] == '\t'))
        e--;
    if (e - o >= 2 && (IB[o] == '"' || IB[o] == '\'') && IB[e - 1] == IB[o])
        o++, e--;
    while (o < e && (short)k < n - 1)
        buf[k++] = IB[o++];
    buf[k] = 0;
    return k;
}

/* Abschnitte, die Windows-Setup anlegt und die die GUI selbst bedient:
   fehlen sie in der Datei, gelten diese Vorgaben (die Datei bleibt). */
static const char __far v_mci[] = "SYSTEM.INI\0mci\0WaveAudio\0mciwave.drv\0Sequencer\0mciseq.drv\0CDAudio\0mcicda.drv\0AVIVideo\0mciavi.drv\0\0";
static const char __far v_ext[] = "WIN.INI\0mci extensions\0wav\0waveaudio\0mid\0sequencer\0rmi\0sequencer\0avi\0AVIVideo\0\0";
/* [intl] wie nach Setup mit Land Deutschland (spaeter aus COUNTRY=) */
static const char __far v_intl[] =
    "WIN.INI\0" "intl\0" "sLanguage\0" "deu\0" "sCountry\0" "Deutschland\0" "iCountry\0" "49\0" "sList\0" ";\0" "iMeasure\0" "0\0" "sDecimal\0" ",\0" "sThousand\0" ".\0" "iDigits\0" "2\0" "iLzero\0" "1\0" "sCurrency\0" "EUR\0" "iCurrency\0" "3\0" "iCurrDigits\0" "2\0" "iNegCurr\0" "8\0" "iDate\0" "1\0" "sDate\0" ".\0" "sShortDate\0" "dd.MM.yyyy\0" "sLongDate\0" "dddd, d. MMMM yyyy\0" "iTime\0" "1\0" "sTime\0" ":\0" "iTLZero\0" "1\0" "s1159\0" "\0" "s2359\0" "\0\0";
/* Tastatur und Sprache wie nach Setup (deutsch): die Systemsteuerung
   (Laendereinstellungen) sucht die Eintraege in den Listen von SETUP.INF -
   fehlten sie, griff sie ins Leere (Absturz mit Text als Selektor) */
static const char __far v_kbd[] = "SYSTEM.INI\0keyboard\0keyboard.dll\0kbdgr.dll\0type\0" "4\0" "subtype\0" "0\0" "oemansi.bin\0xlat850.bin\0\0";
static const char __far v_boot[] = "SYSTEM.INI\0boot\0language.dll\0langger.dll\0\0";
static const char __far v_bdesc[] = "SYSTEM.INI\0boot.description\0language.dll\0Deutsch\0keyboard.typ\0Erweiterte 101-/102-Tasten-US oder andere\0\0";
/* Ausnahmen je Programm wie bei Windows 3.1 (k16x.c app_compat): die
   Visual Workbench bekommt GC_WINNT */
static const char __far v_comp[] = "WIN.INI\0Compatibility\0MSVC\0" "0x01000000\0\0";
/* Anschluesse wie nach Setup (Drucker der Systemsteuerung) */
static const char __far v_ports[] = "WIN.INI\0ports\0LPT1:\0\0LPT2:\0\0LPT3:\0\0COM1:\09600,n,8,1,x\0COM2:\09600,n,8,1,x\0COM3:\09600,n,8,1,x\0COM4:\09600,n,8,1,x\0FILE:\0\0\0";
/* Systemklaenge wie nach Setup (Klang der Systemsteuerung zeigt die
   Ereignisse aus diesem Abschnitt; Namen hinter dem Komma). Die Dateien
   sind eigene (tools/mkaudio.py, in \DOS); eine Windows-Installation
   bringt ihre WIN.INI mit ding.wav & Co. mit */
static const char __far v_snd[] = "WIN.INI\0sounds\0SystemDefault\0bell.wav,Standard\0SystemExclamation\0notice.wav,Hinweis\0SystemStart\0atstart.wav,Oberfl\xE4" "che starten\0SystemExit\0atend.wav,Oberfl\xE4" "che beenden\0SystemHand\0stop.wav,Kritischer Abbruch\0SystemQuestion\0question.wav,Frage\0SystemAsterisk\0star.wav,Sternchen\0\0";
/* Drucker: die eingebauten (print.c), "AT-DOS Laserdrucker" als Standard */
static const char __far v_dev[] = "WIN.INI\0windows\0device\0AT-DOS Laserdrucker,ATPCL,LPT1:\0\0";
static const char __far v_devs[] = "WIN.INI\0devices\0AT-DOS Laserdrucker\0ATPCL,LPT1:\0AT-DOS Farbdrucker\0ATPCL,LPT1:\0AT-DOS PostScript-Drucker\0ATPCL,LPT1:\0AT-DOS Epson 24 Nadeln\0ATPCL,LPT1:\0AT-DOS Epson 9 Nadeln\0ATPCL,LPT1:\0AT-DOS IBM 24 Nadeln\0ATPCL,LPT1:\0AT-DOS IBM 9 Nadeln\0ATPCL,LPT1:\0\0";
static const char __far v_pports[] = "WIN.INI\0PrinterPorts\0AT-DOS Laserdrucker\0ATPCL,LPT1:,15,45\0AT-DOS Farbdrucker\0ATPCL,LPT1:,15,45\0AT-DOS PostScript-Drucker\0ATPCL,LPT1:,15,45\0AT-DOS Epson 24 Nadeln\0ATPCL,LPT1:,15,45\0AT-DOS Epson 9 Nadeln\0ATPCL,LPT1:,15,45\0AT-DOS IBM 24 Nadeln\0ATPCL,LPT1:,15,45\0AT-DOS IBM 9 Nadeln\0ATPCL,LPT1:,15,45\0\0";
static const char __far *const __far v_tab[] = { v_mci, v_ext, v_intl, v_kbd, v_boot, v_bdesc, v_ports, v_snd,
                                                v_dev, v_devs, v_pports, v_comp };
static int fseq(const char __far *a, const char FAR *b)
{
    while (*a && up(*a) == up(*b))
        a++, b++;
    return !*a && !*b;
}
static const char __far *fskip(const char __far *s)
{
    while (*s)
        s++;
    return s + 1;
}
static short ini_virt(LPCSTR sec, LPCSTR key, LPSTR buf, short n)
{
    WORD i, l, k = 0;
    const char __far *t;
    const char FAR *fn = ini_name;
    for (l = 0; ini_name[l]; l++)
        if (ini_name[l] == '\\' || ini_name[l] == ':')
            fn = ini_name + l + 1;
    for (i = 0; i < sizeof(v_tab) / sizeof(v_tab[0]); i++) {
        t = v_tab[i];
        if (!fseq(t, fn) || !fseq(fskip(t), sec))
            continue;
        for (t = fskip(fskip(t)); *t; t = fskip(fskip(t))) {
            if (key) {
                if (fseq(t, key)) {
                    fstrncpy(buf, fskip(t), n);
                    return fstrlen(buf);
                }
            } else {
                const char __far *c = t;
                while (*c && (short)k < n - 2)
                    buf[k++] = *c++;
                buf[k++] = 0;
            }
        }
        if (!key) {
            buf[k] = 0;
            return k ? k - 1 : 0;
        }
        return -1;
    }
    return -1;
}

/* INI-Zuordnung wie NT (IniFileMapping\win.ini): diese Abschnitte der
   WIN.INI stehen unter HKEY_CURRENT_USER. Gelesen wird zuerst die
   Registry (sie gilt, wie bei NT), fehlt der Wert dort, die WIN.INI;
   geschrieben wird beides - Win16-Programme und der Rueckfall ohne
   REGSRV lesen weiter die Datei. Abschnitt "windows": einzelne
   Schluessel wie bei NT unter Mouse/Keyboard/Sound, der Rest unter
   ...\Windows. Abschnitte ganz lesen (Schluessel 0) nur aus der Datei. */
static const char __far m_hk[] = "HKEY_CURRENT_USER\\";
static const char __far m_cp[] = "Control Panel\\";
/* Paare Name\0Ziel\0 ..., Ende \0 (keine Zeiger: Texte bleiben aus DGROUP) */
static const char __far m_sec[] = "colors\0Colors\0desktop\0Desktop\0intl\0International\0sounds\0Sounds\0";
static const char __far m_win[] = "DoubleClickSpeed\0Mouse\0SwapMouseButtons\0Mouse\0KeyboardSpeed\0Keyboard\0KeyboardDelay\0Keyboard\0Beep\0Sound\0";
static const char __far m_wini[] = "WIN.INI", m_wsec[] = "windows";
static const char __far m_wnt[] = "Software\\Microsoft\\Windows NT\\CurrentVersion\\Windows";
static char __far m_path[96];
static void fcat(char __far *d, const char __far *s)
{
    while (*d)
        d++;
    while ((*d++ = *s++) != 0)
        ;
}
/* -> Pfad in m_path, 0 = nicht zugeordnet */
static int ini_map(LPCSTR f, LPCSTR sec, LPCSTR key)
{
    WORD l;
    const char __far *t;
    const char FAR *fn = f;
    if (!f || !sec || !key)
        return 0;
    for (l = 0; f[l]; l++)
        if (f[l] == '\\' || f[l] == ':')
            fn = f + l + 1;
    if (!fseq(m_wini, fn))
        return 0;
    m_path[0] = 0;
    fcat(m_path, m_hk);
    if (fseq(m_wsec, sec)) {
        for (t = m_win; *t; t = fskip(fskip(t)))
            if (fseq(t, key)) {
                fcat(m_path, m_cp);
                fcat(m_path, fskip(t));
                return 1;
            }
        fcat(m_path, m_wnt);
        return 1;
    }
    for (t = m_sec; *t; t = fskip(fskip(t)))
        if (fseq(t, sec)) {
            fcat(m_path, m_cp);
            fcat(m_path, fskip(t));
            return 1;
        }
    return 0;
}

short API GetPrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR def,
                                  LPSTR buf, short n, LPCSTR f)
{
    WORD o, v, e, a, q, k = 0;
    if (w16_trace == 2) {                       /* Vollspur: was gesucht */
        glogs("Profil ", f);
        glogs("  [", sec ? sec : "");
        glogs("  ", key ? key : "(alle)");
    }
    if (!buf || n <= 0)
        return 0;
    /* buf erst beschreiben, wenn feststeht was hinein kommt: Programme
       geben oft denselben Puffer als Vorgabe und Ziel (Access 2.0: der
       Titel "Microsoft Access" steht schon im Puffer, TitleBar fehlt in
       MSACC20.INI) - vorher war der Titel danach leer */
    if (ini_map(f, sec, key) && !reg_get_str(m_path, key, buf, n))
        return fstrlen(buf);
    ini_load(f);
    if (!sec) {                                 /* alle Abschnitte       */
        for (o = 0; o < ini_len; o = lnext(o)) {
            e = lend(o); a = skipsp(o, e);
            if (a < e && IB[a] == '[')
                for (a++; a < e && IB[a] != ']' && (short)k < n - 2; a++)
                    buf[k++] = IB[a];
            if (a < e && IB[a] == ']' && (short)k < n - 1)
                buf[k++] = 0;
        }
        buf[k] = 0;
        return k ? k - 1 : 0;
    }
    o = sec_find(sec);
    if (o != 0xFFFF && !key) {                  /* alle Schluessel       */
        /* wie Windows 3.1: nur ganze Namen, jeder mit Null, am Ende eine
           zweite; passt einer nicht mehr, zwei Nullen und n - 2 zurueck */
        for (; o < ini_len && !is_sec(o); o = lnext(o)) {
            e = lend(o); a = skipsp(o, e);
            if (a >= e || IB[a] == ';')
                continue;
            for (q = a; q < e && IB[q] != '='; q++)
                ;
            if (q >= e)
                continue;
            while (q > a && (IB[q - 1] == ' ' || IB[q - 1] == '\t'))
                q--;
            if ((long)k + (q - a) + 1 > (long)n - 1) {
                buf[k] = 0;
                if ((short)k + 1 < n)
                    buf[k + 1] = 0;
                return n >= 2 ? n - 2 : 0;
            }
            for (; a < q; a++)
                buf[k++] = IB[a];
            buf[k++] = 0;
        }
        buf[k] = 0;
        return k;
    }
    if (o != 0xFFFF && key && key_find(o, key, &v) != 0xFFFF)
        return copy_val(v, buf, n);
    /* [windows] gibt es, sobald die Systemsteuerung etwas ablegt (Maus,
       Bildschirmschoner) - der Standarddrucker gilt trotzdem weiter, sonst
       meldet Office "Kein Drucker installiert" (24.12.2026) */
    if ((o == 0xFFFF || fseq(m_wsec, sec)) && (e = ini_virt(sec, key, buf, n)) != 0xFFFF)
        return e;
    if (!def)
        buf[0] = 0;
    else if (def != buf)
        fstrncpy(buf, def, n);
    else if (fstrlen(buf) >= (WORD)n)          /* Vorgabe = Ziel        */
        buf[n - 1] = 0;
    return fstrlen(buf);
}

/* wie Windows 3.1: fehlt der Schluessel, die Vorgabe; sonst die Zahl am
   Anfang (auch 0x.. sedezimal), Text ohne Zahl ergibt 0 */
WORD API GetPrivateProfileInt(LPCSTR sec, LPCSTR key, short def, LPCSTR f)
{
    static char b[16];
    static const char miss[] = "\x01";
    short i = 0, neg = 0;
    WORD v = 0;
    GetPrivateProfileString(sec, key, miss, b, sizeof(b), f);
    if (b[0] == 1 && !b[1])
        return def;
    while (b[i] == ' ' || b[i] == '\t')
        i++;
    if (b[i] == '-') neg = 1, i++;
    if (b[i] == '0' && (b[i + 1] == 'x' || b[i + 1] == 'X'))
        for (i += 2;; i++) {
            BYTE c = b[i];
            if (c >= '0' && c <= '9') c -= '0';
            else if (c >= 'a' && c <= 'f') c -= 'a' - 10;
            else if (c >= 'A' && c <= 'F') c -= 'A' - 10;
            else break;
            v = (v << 4) | c;
        }
    else
        for (; b[i] >= '0' && b[i] <= '9'; i++)
            v = v * 10 + (b[i] - '0');
    return neg ? (WORD)-(short)v : v;
}

/* Bereich o..e (Bytes) durch s ersetzen */
static int splice(WORD o, WORD e, LPCSTR s, WORD n)
{
    WORD rest = ini_len - e;
    if ((unsigned long)ini_len - (e - o) + n > INI_MAX)
        return 0;
    fmemmove(IB + o + n, IB + e, rest);
    if (n)
        fmemcpy(IB + o, s, n);
    ini_len = ini_len - (e - o) + n;
    sec_forget();
    return 1;
}

static char wl[300];
BOOL API WritePrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR val, LPCSTR f)
{
    WORD o, v, ln, k;
    if (!sec)                                   /* Puffer leeren: sofort geschrieben */
        return 1;
    if (ini_map(f, sec, key))                   /* Registry mitfuehren  */
        reg_set_str(m_path, key, val);
    ini_load(f);
    if (!ini_sel)
        return 0;
    o = sec_find(sec);
    if (!key) {                                 /* Abschnitt loeschen    */
        WORD s0, e;
        if (o == 0xFFFF)
            return 1;
        for (s0 = 0; lnext(s0) < o && lnext(s0) != s0; s0 = lnext(s0))
            ;
        for (e = o; e < ini_len && !is_sec(e); e = lnext(e))
            ;
        splice(s0, e, 0, 0);
        ini_save();
        return 1;
    }
    if (o == 0xFFFF) {                          /* Abschnitt anhaengen   */
        if (!val)
            return 1;
        k = 0;
        if (ini_len && IB[ini_len - 1] != '\n') { wl[k++] = '\r'; wl[k++] = '\n'; }
        wl[k++] = '[';
        fstrncpy(wl + k, sec, sizeof(wl) - k - 4);
        k = fstrlen(wl);
        wl[k++] = ']'; wl[k++] = '\r'; wl[k++] = '\n';
        if (!splice(ini_len, ini_len, wl, k))
            return 0;
        o = ini_len;
    }
    ln = key_find(o, key, &v);
    k = 0;
    if (val) {
        fstrncpy(wl, key, 120);
        k = fstrlen(wl);
        wl[k++] = '=';
        fstrncpy(wl + k, val, sizeof(wl) - k - 3);
        k = fstrlen(wl);
        wl[k++] = '\r'; wl[k++] = '\n';
    }
    if (ln != 0xFFFF) {
        if (!splice(ln, lnext(ln), wl, k))
            return 0;
    } else if (val) {
        WORD e;                                 /* hinter die letzte Zeile mit Inhalt */
        for (e = o; e < ini_len && !is_sec(e); e = lnext(e))
            ;
        while (e > o && (IB[e - 1] == '\n' || IB[e - 1] == '\r')) {
            WORD p = e - 1;
            if (IB[p] == '\n' && p > o && IB[p - 1] == '\r') p--;
            if (p > o && (IB[p - 1] == '\n' || IB[p - 1] == '\r'))
                e = p;                          /* Leerzeile davor        */
            else
                break;
        }
        if (e > 0 && e == ini_len && IB[e - 1] != '\n') {
            if (!splice(e, e, "\r\n", 2))
                return 0;
            e += 2;
        }
        if (!splice(e, e, wl, k))
            return 0;
    }
    ini_save();
    return 1;
}

/* SYSTEM.INI anlegen, wenn sie fehlt (beim Start der GUI): Setup-
   Programme oeffnen sie wie unter Windows direkt als Datei, um
   [386Enh]/[drivers] zu ergaenzen - Office-4.2c-Setup meldete sonst
   "Datei ... SYSTEM.INI konnte nicht geoeffnet werden" (vom Nutzer
   gemeldet). Inhalt: die Vorgaben oben, dazu die leeren Abschnitte. */
static const char __far k_sysini[] = "SYSTEM.INI";
static const char __far k_sysx[] = "[386Enh]\r\n\r\n[drivers]\r\n";
/* [386Enh] device=vshare.386: das Teilen von Dateien (VSHARE unter
   Windows 3.1) macht der Kernel. Das Setup von CorelDRAW 5 sucht die
   Zeile und will sonst VSHARE.386 einrichten und Windows neu starten.
   Fehlt sie, traegt die GUI sie beim Start ein (Wert mit "vshare" gilt). */
static const char __far k_enh[] = "386Enh";
static const char __far k_dev[] = "device";
static const char __far k_vsh[] = "device=vshare.386\r\n";
static void sys_vshare(void)
{
    WORD o, l, v, e;
    ini_load(k_sysini);
    if ((o = sec_find(k_enh)) == 0xFFFF)
        return;
    for (l = o; (l = key_find(l, k_dev, &v)) != 0xFFFF; l = lnext(l))
        for (e = lend(l); v + 6 <= e; v++)
            if (up(IB[v]) == 'V' && up(IB[v + 1]) == 'S' && up(IB[v + 2]) == 'H' &&
                up(IB[v + 3]) == 'A' && up(IB[v + 4]) == 'R' && up(IB[v + 5]) == 'E')
                return;
    if (splice(o, o, k_vsh, sizeof(k_vsh) - 1))
        ini_save();
}
/* [mci] CDAudio=, AVIVideo= (6.6, MCI cdaudio/avivideo): aeltere
   SYSTEM.INI kennen nur Wave und Sequenzer; Medienwiedergabe zaehlt die
   Geraete aus dem Abschnitt. [mci extensions] avi= in WIN.INI ebenso.
   Umgekehrt legt das Setup von Video fuer Windows 1.1 beide Abschnitte
   nur mit seinem AVIVideo an: dann fehlten Wave und Sequenzer, weil die
   Vorgaben v_mci/v_ext nur fuer fehlende Abschnitte gelten. */
static const char __far k_mci[] = "mci";
static const char __far k_wva[] = "WaveAudio";
static const char __far k_wvl[] = "WaveAudio=mciwave.drv\r\n";
static const char __far k_seq[] = "Sequencer";
static const char __far k_sql[] = "Sequencer=mciseq.drv\r\n";
static const char __far k_wav[] = "wav";
static const char __far k_wal[] = "wav=waveaudio\r\n";
static const char __far k_mid[] = "mid";
static const char __far k_mil[] = "mid=sequencer\r\n";
static const char __far k_rmi[] = "rmi";
static const char __far k_rml[] = "rmi=sequencer\r\n";
static const char __far k_cda[] = "CDAudio";
static const char __far k_cdl[] = "CDAudio=mcicda.drv\r\n";
static const char __far k_avv[] = "AVIVideo";
static const char __far k_avl[] = "AVIVideo=mciavi.drv\r\n";
static const char __far k_mex[] = "mci extensions";
static const char __far k_avx[] = "avi";
static const char __far k_axl[] = "avi=AVIVideo\r\n";
static const char __far k_wini[] = "WIN.INI";
static void sec_add(const char __far *file, const char __far *sec, const char __far *key,
                    const char __far *line, WORD n)
{
    WORD o, v;
    ini_load(file);
    if ((o = sec_find(sec)) == 0xFFFF || key_find(o, key, &v) != 0xFFFF)
        return;
    if (splice(o, o, line, n))
        ini_save();
}
static void sys_mcicda(void)
{
    sec_add(k_sysini, k_mci, k_wva, k_wvl, sizeof(k_wvl) - 1);
    sec_add(k_sysini, k_mci, k_seq, k_sql, sizeof(k_sql) - 1);
    sec_add(k_sysini, k_mci, k_cda, k_cdl, sizeof(k_cdl) - 1);
    sec_add(k_sysini, k_mci, k_avv, k_avl, sizeof(k_avl) - 1);
    sec_add(k_wini, k_mex, k_wav, k_wal, sizeof(k_wal) - 1);
    sec_add(k_wini, k_mex, k_mid, k_mil, sizeof(k_mil) - 1);
    sec_add(k_wini, k_mex, k_rmi, k_rml, sizeof(k_rml) - 1);
    sec_add(k_wini, k_mex, k_avx, k_axl, sizeof(k_axl) - 1);
}
/* WIN.INI anlegen, wenn sie fehlt: unter Windows gibt es sie immer.
   Das Setup von CorelDRAW 5 schreibt seine WIN.INI-Zeilen
   ([CorelGraphics5] Dir=, [Extensions]) nur in eine vorhandene Datei,
   ohne sie startete CORELDRW.EXE nicht. Nur eine Kommentarzeile: die
   Vorgaben oben gelten nur fuer fehlende Abschnitte (ein leeres
   [windows] nahm R_PRN den Drucker), die Registry bleibt unberuehrt. */
static const char __far k_winx[] = "; WIN.INI (AT-DOS)\r\n";
static void win_ini_def(void)
{
    WORD h;
    ini_full(m_wini);
    h = DosOpen(ini_path);
    if (!NK_FAILED(h)) {
        DosClose(h);
        return;
    }
    if (!ini_sel && !(ini_sel = seg_new(INI_MAX + 2)))
        return;
    fstrncpy(ini_name, ini_path, sizeof(ini_name));
    ini_len = 0;
    sec_forget();
    if (splice(0, 0, k_winx, sizeof(k_winx) - 1))
        ini_save();
}
void ini_sysdef(void)
{
    WORD i, h;
    const char __far *t;
    const char __far *sec;
    win_ini_def();
    ini_full(k_sysini);
    h = DosOpen(ini_path);
    if (!NK_FAILED(h)) {
        DosClose(h);
        sys_vshare();
        sys_mcicda();
        return;
    }
    ini_name[0] = 0;                            /* neu laden: leer       */
    for (i = 0; i < sizeof(v_tab) / sizeof(v_tab[0]); i++) {
        t = v_tab[i];
        if (!fseq(t, k_sysini))
            continue;
        sec = fskip(t);
        for (t = fskip(sec); *t; t = fskip(fskip(t)))
            WritePrivateProfileString(sec, t, fskip(t), k_sysini);
    }
    if (ini_sel && !fstricmp(ini_name, ini_path)) {
        if (ini_len && splice(ini_len, ini_len, "\r\n", 2)
            && splice(ini_len, ini_len, k_sysx, sizeof(k_sysx) - 1))
            ini_save();
    }
    sys_vshare();
}

/* Windows 95: ganzer Abschnitt als "Schluessel=Wert\0...\0" (Kommentare
   und Leerzeilen weg) */
short API GetPrivateProfileSection(LPCSTR sec, LPSTR buf, WORD n, LPCSTR f)
{
    WORD o, e, a, k = 0;
    if (!buf || n < 2)
        return 0;
    ini_load(f);
    o = sec ? sec_find(sec) : 0xFFFF;
    for (; o != 0xFFFF && o < ini_len && !is_sec(o); o = lnext(o)) {
        e = lend(o);
        a = skipsp(o, e);
        if (a >= e || IB[a] == ';')
            continue;
        if (e - a + 2 > n - k)
            break;
        while (a < e)
            buf[k++] = IB[a++];
        buf[k++] = 0;
    }
    buf[k] = 0;
    return k;                                   /* ohne die letzte Null   */
}

short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n)
{
    return GetPrivateProfileString(sec, key, def, buf, n, "WIN.INI");
}
WORD API GetProfileInt(LPCSTR sec, LPCSTR key, short def)
{
    return GetPrivateProfileInt(sec, key, def, "WIN.INI");
}
BOOL API WriteProfileString(LPCSTR sec, LPCSTR key, LPCSTR val)
{
    return WritePrivateProfileString(sec, key, val, "WIN.INI");
}
void API WriteOutProfiles(void) { }
