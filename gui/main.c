/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Hauptschleife und Hilfen (docs/GUI-WIN16.md).
 *
 * GUI [Programm.EXE [Argumente]] - startet die Oberflaeche in einer
 * Grafiksitzung (VGA 640x480x16) und darin das Win16-Programm. Die
 * Hauptschleife holt Maus und Tastatur ab, stoesst das Zeichnen an und
 * wechselt der Reihe nach in jeden Task, der etwas zu tun hat. Ohne Task
 * endet die GUI (spaeter: Shell).
 */
#define GUI_MAIN
#include "gui.h"
#include "ttf.h"

WORD gui_ds;
WORD gcs_lo, gcs_hi;
static WORD logh = 0xFFFF;
static char lbuf[160];

/* Kopieren und Fuellen mit REP MOVSW/STOSW (286): als Bytschleife in C
   kosteten sie auf dem 386 den Grossteil der Zeit beim Zeichnen (Profil in
   86Box: span und fmemcpy zusammen ueber drei Viertel) */
void fm_cpy(void FAR *d, const void FAR *s, WORD n);
#ifdef CPU386                           /* REP MOVSD: Grafikspeicher am PCI  */
#pragma aux fm_cpy = "push ds" "mov ds,dx" "mov ax,cx" "shr cx,2" \
    0xF3 0x66 0xA5 "mov cx,ax" "and cx,3" "rep movsb" "pop ds" \
    parm [es di] [dx si] [cx] modify [ax si di cx];
#else
#pragma aux fm_cpy = "push ds" "mov ds,dx" "shr cx,1" "rep movsw" \
    "adc cx,cx" "rep movsb" "pop ds" \
    parm [es di] [dx si] [cx] modify [si di cx];
#endif
void fm_set(void FAR *d, BYTE v, WORD n);
#ifdef CPU386                           /* obere Haelfte von EAX ist frei */
#pragma aux fm_set = "mov ah,al" "push ax" 0x66 0xC1 0xE0 0x10 "pop ax" \
    "push cx" "shr cx,2" 0xF3 0x66 0xAB "pop cx" "and cx,3" "rep stosb" \
    parm [es di] [al] [cx] modify [di cx ax];
#else
#pragma aux fm_set = "mov ah,al" "shr cx,1" "rep stosw" "adc cx,cx" "rep stosb" \
    parm [es di] [al] [cx] modify [di cx ah];
#endif

void fmemcpy(void FAR *d, const void FAR *s, WORD n)
{
    if (n)
        fm_cpy(d, s, n);
}
/* Bereiche duerfen sich ueberlappen */
void fmemmove(void FAR *d, const void FAR *s, WORD n)
{
    char FAR *a = d;
    const char FAR *b = s;
    if (OFFOF(a) <= OFFOF(b) || SELOF(a) != SELOF(b)) {
        if (n)
            fm_cpy(a, b, n);
    } else {
        a += n; b += n;
        while (n--)
            *--a = *--b;
    }
}
void fmemset(void FAR *d, BYTE v, WORD n)
{
    if (n)
        fm_set(d, v, n);
}
WORD fstrlen(LPCSTR s)
{
    WORD n = 0;
    while (s[n])
        n++;
    return n;
}
void fstrncpy(char FAR *d, LPCSTR s, WORD n)
{
    while (n > 1 && *s) {
        *d++ = *s++;
        n--;
    }
    *d = 0;
}
/* Gleiche Zeichen zuerst ohne Umwandlung (der haeufige Fall beim Laden:
   Modulnamen stehen gross in der Datei wie in den Tabellen) */
int fstricmp(LPCSTR a, LPCSTR b)
{
    for (;;) {
        BYTE x = *a++, y = *b++;
        if (x != y) {
            if (x >= 'a' && x <= 'z')
                x -= 32;
            if (y >= 'a' && y <= 'z')
                y -= 32;
            if (x != y)
                return x - y;
        }
        if (!x)
            return 0;
    }
}
int fstrcmp(LPCSTR a, LPCSTR b)
{
    while (*a && *a == *b)
        a++, b++;
    return (BYTE)*a - (BYTE)*b;
}

/* Protokoll GUI.LOG im Verzeichnis beim Start (Fehlersuche); voller Pfad,
   denn Programme wechseln das Verzeichnis (PROGMAN ins Windows-Verz.) */
static char logpath[FAPI_CURDIRLEN + 10];
/* je Zeile oeffnen und schliessen: nach einem Absturz steht alles drin.
   Die Stuecke einer Zeile sammelt lput bis zum Zeilenende - vorher
   oeffnete jedes die Datei (sechsmal beim Start eines Programms) */
static void lput(const char *s)
{
    static char l[160];
    static WORD n;
    WORD h;
    if (logh == 0xFFFF)
        return;
    for (; *s; s++) {
        l[n++] = *s;
        if (n < sizeof(l) && *s != '\n')
            continue;
        h = DosAppend(logpath);
        if (!NK_FAILED(h)) {
            DosWrite(h, l, n);
            DosClose(h);
        }
        n = 0;
    }
}
void glog(const char *s)
{
    lput(s);
    lput("\r\n");
}
void glogn(const char *s, WORD v)
{
    static char h[6];
    int i;
    for (i = 0; i < 4; i++)
        h[i] = "0123456789ABCDEF"[(v >> (12 - 4 * i)) & 15];
    h[4] = 0;
    lput(s);
    lput(h);
    lput("\r\n");
}
/* fern (Dateien mit Modell large: Texte im Code) */
void glogfn(LPCSTR s, WORD v)
{
    fstrncpy(lbuf, s, sizeof(lbuf));
    glogn(lbuf, v);
}
/* fern und fern: Text s, dann t (neue Meldungen ohne DGROUP) */
void glogfs(LPCSTR s, LPCSTR t)
{
    fstrncpy(lbuf, s, sizeof(lbuf));
    lput(lbuf);
    fstrncpy(lbuf, t, sizeof(lbuf));
    glog(lbuf);
}
void glogs(const char *s, LPCSTR t)
{
    fstrncpy(lbuf, t, sizeof(lbuf));
    lput(s);
    glog(lbuf);
}

/* Besitzer der Bloecke, die ein Programm anlegt (GlobalAlloc, LoadResource):
   Windows gibt beim Ende einer Task frei, was sie nicht selbst freigegeben
   hat (GlobalFreeAll), beim Entladen eines Moduls dessen Ressourcen und
   GMEM_SHARE-Bloecke. Word 6 laesst je Lauf rund 140 KB liegen. Ein Byte je
   LDT-Eintrag, waechst mit; Bloecke der GUI selbst haben keinen Besitzer */
/* je Eintrag Besitzer und Merker (own_fl) */
static WORD __far ownt_s;
WORD __far ownt_n;
static BYTE FAR *own_at(WORD sel, BYTE o)
{
    WORD i = sel >> 3;
    if (i >= ownt_n) {
        WORD n = (i | 255) + 1, r;
        if (!o)
            return 0;
        if (!ownt_s) {
            r = DosAllocSeg(2 * n);     /* nicht seg_new: ruft uns        */
            if (NK_FAILED(r))
                return 0;
            ownt_s = r;
        } else if (NK_FAILED(fapi_call(NK_SEGCTL, SEG_REALLOC, ownt_s, 2 * n)))
            return 0;                   /* dann bleibt der Block liegen   */
        fmemset(MKFP(ownt_s, 2 * ownt_n), 0, 2 * (n - ownt_n));
        ownt_n = n;
    }
    return MKFP(ownt_s, 2 * i);
}
void own_set(WORD sel, BYTE o)
{
    BYTE FAR *p = own_at(sel, o);
    if (p)
        *p = o;
}
BYTE own_get(WORD sel)
{
    return (sel >> 3) < ownt_n ? *(BYTE FAR *)MKFP(ownt_s, 2 * (sel >> 3)) : 0;
}
/* Merker eines Blocks (krnl.c: verworfen, verwerfbar) */
BYTE own_fl(WORD sel)
{
    return (sel >> 3) < ownt_n ? *(BYTE FAR *)MKFP(ownt_s, 2 * (sel >> 3) + 1) : 0;
}
void own_flset(WORD sel, BYTE m, WORD on)
{
    BYTE FAR *p = own_at(sel, (BYTE)on);
    if (p)
        p[1] = on ? p[1] | m : p[1] & ~m;
}
static void own_clr(WORD sel)           /* Selektor vergeben bzw. frei   */
{
    BYTE FAR *p = own_at(sel, 0);
    if (p)
        p[0] = p[1] = 0;
}
/* Modul, dem ein Speicherblock gehoert (0 = unbekannt): mit GMEM_SHARE das
   des Rufers von GlobalAlloc, sonst das Programm der Task (R_LIB
   "USER.Klasse") */
WORD own_mod(WORD h)
{
    BYTE o = h ? own_get(h) : 0;
    if (o >= OWN_MOD)
        return o - OWN_MOD < NMOD && wm[o - OWN_MOD].used ? o - OWN_MOD + HM1 : 0;
    return o && o <= NWT && wt[o - 1].used ? wt[o - 1].hmod : 0;
}
WORD seg_new(WORD bytes)
{
    WORD s = DosAllocSeg(bytes);
#ifndef CPU386
    if (NK_FAILED(s) && np_give())      /* beim Nachladen: Reserve        */
        s = DosAllocSeg(bytes);
#endif
    if (NK_FAILED(s))
        return 0;
    own_clr(s);                         /* Selektor war schon vergeben?   */
    return s;
}
/* Systemtakt (100 Hz, untere 16 Bit) aus dem Speicher des Kernels: beim
   Start von Word fragten die Programme die Uhr 27.000-mal, je Aufruf durch
   das Gate. Nur 5.x (SEG_TICKS): mit Paging liegt der Kernel in Seiten,
   die Ring 3 nicht lesen darf */
WORD gui_tick(void)
{
#ifndef SEG_TICKS
    return fapi_call(NK_QTICKS, 0, 0, 0);
#else
    static WORD __far sel;
    if (!sel) {
        sel = fapi_call(NK_SEGCTL, SEG_TICKS, 0, 0);
        if (NK_FAILED(sel))
            sel = 1;
    }
    return sel == 1 ? fapi_call(NK_QTICKS, 0, 0, 0) : *(WORD FAR *)MKFP(sel, 0);
#endif
}
void seg_del(WORD sel)
{
    if (sel) {
        own_clr(sel);
        DosFreeSeg(sel);
    }
}

/* Abstand ganzer Runden der Hauptschleife, solange Programme rechnen
   (ms): auf dem 286 kostet eine rund 1 ms (zehn Kernelaufrufe) */
#ifdef CPU386
#define RUNDE 10
#else
#define RUNDE 20
#endif
#define BG_MAX 100                      /* rechnende Threads, ms          */
static char args[FAPI_ARGLEN];
static char prog[128];
extern BYTE __far dy_next;              /* krnl.c DirectedYield   */
extern char fbuf[264];                  /* krnl.c Arbeitspuffer  */

static int fstrchr_(const char *s, char c)
{
    for (; *s; s++)
        if (*s == c)
            return 1;
    return 0;
}

static char sp_full[FAPI_PATHLEN], sp_path[512];
static int sp_try(LPCSTR dir, WORD n, LPCSTR name)
{
    WORD k = 0, i, h;
    for (i = 0; i < n && k < FAPI_PATHLEN - 2; i++)
        sp_full[k++] = dir[i];
    if (k && sp_full[k - 1] != '\\')
        sp_full[k++] = '\\';
    for (i = 0; name[i] && k < FAPI_PATHLEN - 1; i++)
        sp_full[k++] = name[i];
    sp_full[k] = 0;
    h = DosOpen(sp_full);
    if (NK_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}
/* Datei ohne Pfad finden -> out (voller oder relativer Pfad), 1 gefunden */
int path_find(LPCSTR name, LPSTR out, WORD n)
{
    char *s, *e;
    int ok = 0;
    WORD i;
    cd_sync();                                  /* Verzeichnis des Programms */
    for (i = 0; name[i]; i++)
        if (name[i] == '\\' || name[i] == ':')
            break;
    ok = sp_try("", 0, name);                   /* wie angegeben         */
    if (!ok && !name[i])
        ok = sp_try(sp_path, GetWindowsDirectory(sp_path, sizeof(sp_path)), name);
    if (!ok && !name[i]) {                      /* SYSTEM-Verzeichnis    */
        WORD k = GetWindowsDirectory(sp_path, sizeof(sp_path) - 8);
        if (k && sp_path[k - 1] != '\\')
            sp_path[k++] = '\\';
        fstrncpy(sp_path + k, "SYSTEM", 7);
        ok = sp_try(sp_path, k + 6, name);
    }
    if (!ok && !name[i] && cur_task >= 0 && wt[cur_task].hmod) {   /* Aufrufer */
        const char FAR *p = wm[wt[cur_task].hmod - HM1].path;
        WORD k = 0, j;
        for (j = 0; p[j]; j++)
            if (p[j] == '\\')
                k = j;
        ok = k && sp_try(p, k, name);
    }
    if (!ok && !name[i] && ld_dir)              /* Verzeichnis des Moduls,
                                                   dessen DLLs gerade kommen */
        ok = sp_try(ld_dir, ld_dlen, name);
    if (!ok && !name[i] && !NK_FAILED(DosGetEnv("PATH", sp_path, sizeof(sp_path))))
        for (s = sp_path; *s && !ok; s = *e ? e + 1 : e) {
            for (e = s; *e && *e != ';'; e++)
                ;
            ok = e > s && sp_try(s, (WORD)(e - s), name);
        }
    if (ok && out)                              /* sonst steht er in sp_full */
        fstrncpy(out, sp_full, n);
    return ok;
}
/* Signal (Weiche sig_tramp aus fapi.h in diesem Codesegment - der Kernel
   merkt sich CS/DS des Aufrufs von DosSetSigHandler): nur vormerken, die
   Hauptschleife fragt die Programme */
static volatile BYTE sd_req;
static void gui_sig(unsigned s)
{
    if (s == SIG_SHUTDOWN && !sd_req)
        sd_req = 1;
}
/* Shell bzw. Programm des Aufrufs starten -> 0 oder Fehler (EXEC_ERR_*,
   bei Win16 ueber den eigenen Lader 2) */
static BYTE __far sq0;                  /* auf 16 Farben zurueckgefallen */
BYTE lm_note;                           /* Rueckfall auf 16 Farben melden (gdi.c) */
static int shell_start(char *prog, char *p)
{
    int t;
    if (fx_kind(prog) > 0)
        return fx_start(prog, p);               /* eigenes FX-Programm  */
    t = task_start(prog, p, 1);
    if (t == 2 && fx_kind(prog) != 0)           /* NE: nicht an CONHOST  */
        t = fx_start(prog, p);
    return t;
}

static const char __far k_tmquit[] = "TASKMGR.EXE /Q";
WORD API WinExec(LPCSTR cmd, WORD show);

/* Zweite Oberflaeche: nur eine kann \QUEUES\ATGUI anlegen, ohne sie faenden
   die eigenen Programme keine Verbindung. Vorher hielt der Start das fuer
   Speichermangel und lief mit 640x480 weiter (27.12.2026) */
BOOL API OemToAnsi(LPCSTR o, LPSTR a);
static void gui_twice(void)
{
    static const char __far k_up[] =
        "GUI: Die Oberfl\x84" "che l\x84uft bereits, mit Alt+Esc dorthin wechseln.\r\n"
        "Programme dort starten oder in CMD einfach ihren Namen eingeben.\r\n";
    fstrncpy(lbuf, k_up, sizeof(lbuf));
    puts(lbuf);
    DosExit(3);
}

void gui_main(void)
{
    char *p, *q, qu;
    int up, any, t, isprg, busy = 0, ran = 0, kurz;
    DWORD bg_t = 0;                             /* zuletzt gerechnet      */
    int bg_n = 0, bg;
    DWORD now, voll = 0, xc_t = 0, xc_q = 0, we_t = 0, we_w = 1000; /* Fehlermeldung wartet seit xc_t, still seit xc_q */
    WORD st_snd = 0;
    gui_ds = SELOF((void FAR *)&gui_ds);
    if (w16_init())
        return;
    /* Strg+C = Taste (Signal verworfen); SHUTDOWN/Strg+Alt+Entf ueber den
       Kernel: Programme fragen (unten in der Schleife) */
    DosSetSigHandler(gui_sig, SIG_BREAK | SIG_SHUTDOWN);
    {
        static char tv[4];
        if (!NK_FAILED(DosGetEnv("GUITRACE", tv, sizeof(tv))) && (tv[0] == '1' || tv[0] == '2'))
            w16_trace = tv[0] - '0';
        if (w16_trace && NK_FAILED(DosGetEnv("GUITRACEDLL", tr_dlls, sizeof(tr_dlls))))
            tr_dlls[0] = 0;
        if (!NK_FAILED(DosGetEnv("GUILAZY", tv, sizeof(tv))) && tv[0] == '0')
            w16_lazy = 0;                       /* alles beim Start laden */
    }
    {
        WORD n;
        DosQCurDir(logpath);
        for (n = 0; logpath[n]; n++)
            ;
        if (n && logpath[n - 1] != '\\')
            logpath[n++] = '\\';
        fstrncpy(logpath + n, "GUI.LOG", 8);
    }
    up = srv_up();                              /* deren GUI.LOG bleibt   */
    if (!up) {
        logh = DosCreate(logpath);
        if (NK_FAILED(logh))
            logh = 0xFFFF;
        else
            DosClose(logh);
    }
    glog("AT-DOS GUI");
    if (w16_trace && tr_dlls[0])
        glogs("Spur-DLLs (Modul 14..15): ", tr_dlls);
    if (w16_trace) {                            /* Absturzstellen zuordnen */
        void FAR *seg2 = (void FAR *)path_find;   /* Code 2 (krnl, user, gdi) */
        void FAR *seg3 = (void FAR *)glog;
        glogn("GUI Code-Selektoren: main ", SELOF(seg2) >> 3);
        glogn("                     glog ", SELOF(seg3) >> 3);
    }
    DosGetArgs(args);
    p = args;
    while (*p == ' ')
        p++;
    if (*p == '/' && p[1] == '?') {
        puts("GUI [Programm.EXE [Argumente]]\r\n"
             "Startet ein Windows-3.x-Programm in der Oberflaeche. Ohne Angabe\r\n"
             "die Shell aus SYSTEM.INI im Windows-Verzeichnis ([boot] shell=,\r\n"
             "Vorgabe PROGMAN.EXE, die eigene Shell aus X:\\DOS).\r\n"
             "GUI /REG Datei.REG  traegt eine .REG-Datei in die\r\n"
             "Registrierungsdatenbank ein (wie REGEDIT /S).\r\n");
        DosExit(1);
    }
    if (*p == '/' && (p[1] | 0x20) == 'r' && (p[2] | 0x20) == 'e'
        && (p[3] | 0x20) == 'g' && (p[4] == ' ' || p[4] == ':')) {
        int n;
        for (p += 5; *p == ' '; p++)
            ;
        n = *p ? reg_import(p) : -1;
        if (n < 0) {
            puts("GUI: .REG-Datei nicht lesbar oder kein Speicher\r\n");
            DosExit(1);
        }
        puts("Registrierungsdatenbank aktualisiert\r\n");
        DosExit(0);
    }
    if (up)
        gui_twice();
    if (DosGetEnv("SSH_CLIENT", prog, sizeof(prog)) != NK_ERROR) {
        static const char __far k_ss[] = "GUI: Die Oberfl\x84" "che l\x84uft nicht \x81" "ber SSH.\r\n";
        fstrncpy(lbuf, k_ss, sizeof(lbuf));
        puts(lbuf);
        DosExit(1);
    }
    ini_sysdef();                               /* fehlt sie: anlegen  */
    if (!*p) {                                  /* Shell wie Windows   */
        GetPrivateProfileString("boot", "shell", "", args,
                                sizeof(args), "SYSTEM.INI");
        p = args;
        while (*p == ' ')
            p++;
        if (!*p)
            p = "PROGMAN.EXE";
        glogs("Shell aus SYSTEM.INI: ", p);
    } else
        OemToAnsi(p, p);                        /* alles Weitere ist ANSI */
    q = prog;
    qu = *p == '"' ? *p++ : ' ';                /* "C:\X Y\PROG.EXE"      */
    while (*p && *p != qu && q < prog + sizeof(prog) - 5) {
        *q++ = *p == '/' ? '\\' : *p;         /* wie WinExec            */
        p++;
    }
    if (qu != ' ' && *p)
        p++;
    *q = 0;
    for (q = prog; *q && *q != '.'; q++)
        ;
    if (!*q) {                                  /* ohne Endung: .EXE */
        q[0] = '.'; q[1] = 'E'; q[2] = 'X'; q[3] = 'E'; q[4] = 0;
    }
    while (*p == ' ')
        p++;
    krnl_init();
    w16_stubs();                                /* WIN16.DLL: noch nicht da */
    xw_own();
    if (gdi_init()) {
        puts("GUI: zu wenig Speicher f\x81r die Grafik\r\n");
        DosExit(8);
    }
    user_init();
    /* Speicher (samt Auslagerungsdatei) schon hier alle: das Schattenbild
       abgeben wie unten beim Start der Shell, sonst endete die GUI gleich
       wieder (4 MB mit 1024x768 True Color, 22.12.2026) */
    sq0 = 0;
    if (srv_init()) {
        if (srv_up()) {                         /* zwei Starts zugleich   */
            gdi_done();
            gui_twice();
        }
        if (gdi_bpp() != 4 && !gdi_mode(4, 640, 480) && !srv_init())
            sq0 = 1;                            /* Hinweis nach dem Start */
    }
    gx_discard();                               /* A3: Code verwerfbar */
    /* eigene Shell: ohne Angabe bzw. alter Name PROGRAMM.EXE (bis
       03.12.2026) -> X:\DOS\PROGMAN.EXE; shell=PROGMAN.EXE einer
       Windows-Installation sucht wie Windows (Windows-Verzeichnis zuerst) */
    isprg = !fstricmp(prog, "PROGRAMM.EXE") || (!*args && !fstricmp(prog, "PROGMAN.EXE"));
    if (isprg) {
        fstrncpy(prog, "C:\\DOS\\PROGMAN.EXE", sizeof(prog));
        prog[0] = gui_drive();
        if (fx_kind(prog) <= 0)                 /* eigene Shell fehlt    */
            fstrncpy(prog, "PROGMAN.EXE", sizeof(prog));
    }
    /* wie WinExec: erst suchen, dann am Kopf erkennen (ein FX-Programm
       nicht erst dem Win16-Lader geben) */
    if (!fstrchr_(prog, '\\') && !fstrchr_(prog, ':'))
        path_find(prog, prog, sizeof(prog));    /* Windows-Verz., PATH   */
    else if (prog[1] == ':' && prog[2] != '\\') {  /* "D:SETUP.EXE" voll  */
        full_path(prog, fbuf, sizeof(fbuf));    /* (wie WinExec)         */
        fstrncpy(prog, fbuf, sizeof(prog));
    }
    t = shell_start(prog, p);
    /* Kein Speicher fuer die Shell: das Schattenbild (256 Farben/High
       Color, bei 800x600 rund 470 KB) abgeben und mit 640x480 und 16
       Farben (direkt, ohne Schattenbild) noch einmal versuchen - auf dem
       286 mit 4 MB und PROTECTONLY=NO fehlte genau das (5.6, 22.12.2026) */
    if (t != 0 && t != EXEC_ERR_NOTFOUND && gdi_bpp() != 4 && !gdi_mode(4, 640, 480)) {
        static const char __far s_lm[] = "Start: zu wenig Speicher, jetzt 640x480 mit 16 Farben, Fehler (hex) ";
        glogfn(s_lm, t);
        t = shell_start(prog, p);
        if (t == 0)
            sq0 = 1;
    }
    if (sq0) {
        lm_note = 1;
        user_repaint_all();                     /* Hintergrund des neuen Modus */
    }
    if (t != 0) {
        gdi_done();
        if (t == EXEC_ERR_NOMEM)
#ifdef CPU386
            puts("GUI: zu wenig Arbeitsspeicher f\x81r die Shell. Abhilfe: Auslagerungsdatei\r\n"
                 "(SWAPPATH= in CONFIG.SYS), siehe GUI.LOG\r\n");
#else
            puts("GUI: zu wenig Arbeitsspeicher f\x81r die Shell. Abhilfe: Auslagerungsdatei\r\n"
                 "(SWAPPATH= in CONFIG.SYS) oder PROTECTONLY=YES (gibt die 640 KB der\r\n"
                 "DOS-Box frei), siehe GUI.LOG\r\n");
#endif
        else
            puts("GUI: Programm nicht geladen (siehe GUI.LOG)\r\n");
        glogn("task_start ", t);
        DosExit(2);
    }
    st_snd = 1;                                 /* Startklang, s. unten   */
    for (;;) {
        if (sd_req == 1) {                      /* Kernel faehrt herunter: */
            sd_req = 2;                         /* warten, bis alle Pro-   */
            DosShutdownHold();                  /* gramme gefragt sind     */
            glog("SIG_SHUTDOWN");
            if (WinExec(k_tmquit, 1) < 32)
                break;
        }
        if (ex_any)                             /* Start aus CMD (gsrv.c) */
            ex_run();
        /* Kurze Runde: in den letzten RUNDE ms lief schon eine ganze, und
           nur Programme arbeiten (leeres PeekMessage gibt hierher ab) -
           Eingabe, Ton, Netz und andere Prozesse kommen erst mit dem
           naechsten Takt wieder dran. Hat gerade ein FX-Programm gerufen,
           bleiben Auftraege und DosYield, sonst wartete es je Aufruf
           einen Takt */
        now = GetTickCount();
        kurz = ran && now - voll < RUNDE && !mm_fake && !st_snd;
        if (!kurz)
            voll = now;
        if (!kurz) {
            if (srv_act)
                srv_act--;
            srv_poll();
            user_input();
        } else if (srv_act)
            srv_poll();
        user_paint_pending();
        if (xc_msg[0]) {                        /* Schutzverletzung: Task */
            static const char __far cap[] = "Anwendungsfehler";
            for (t = 0; t < NWT; t++)           /* erst aufraeumen        */
                if (wt[t].used && wt[t].state == WT_DEAD)
                    task_reap(t);
            /* dann duerfen die uebrigen Programme aufdecken, was unter dem
               beendeten lag (hoechstens 2 s) - die Meldung haelt diese
               Schleife an, sein Bild bliebe solange stehen */
            if (!xc_t)
                xc_t = xc_q = now;
            if (pend_any || ran || srv_act)     /* es zeichnet noch einer */
                xc_q = now;
            if (now - xc_q > 200 || now - xc_t > 2000) {
                xc_t = 0;
                MessageBox(0, xc_msg, cap, 0x10);       /* MB_ICONSTOP    */
                xc_msg[0] = 0;
            }
        }
        if (nm_note) {                          /* FX-Programm abgewiesen */
            static const char __far k_nmc[] = "Programm starten";
            static const char __far k_nmt[] =
                "Nicht gen\xFCgend Arbeitsspeicher, um das Programm zu starten.\n\n"
                "Bitte schlie\xDF" "en Sie andere Programme und versuchen Sie es noch einmal.";
            static const char __far k_nm16[] =
                "Windows-Programme brauchen WIN16.DLL in \\DOS\\SYSTEM. Die Datei "
                "fehlt oder geh\xF6rt zu einer anderen Fassung der Oberfl\xE4" "che.\n\n"
                "Abhilfe: Aktualisierung mit SETUP.";
            static const char __far k_nm32[] =
                "32-Bit-Windows-Programme brauchen WIN32S.DLL und KERNEL32.DLL in "
                "\\DOS\\SYSTEM. Eine davon fehlt oder geh\xF6rt zu einer anderen "
                "Fassung der Oberfl\xE4" "che.\n\nAbhilfe: Aktualisierung mit SETUP.";
            static const char __far k_nmx[] =
                "Das Programm konnte nicht gestartet werden. Einzelheiten "
                "stehen in der Datei GUI.LOG.";
            t = nm_note;
            nm_note = 0;
            MessageBox(0, t == 4 ? k_nmx : t == 3 ? k_nm32 : t == 2 ? k_nm16 : k_nmt, k_nmc, 0x30);    /* MB_ICONEXCLAMATION */
        }
        if (now - we_t > we_w) {                /* verlorene Schreibdaten: */
            static const char __far k_wec[] = "Schreibfehler";
            static char __far k_we[] =          /* die Kernelzeile steht   */
                "Laufwerk ?: Daten konnten nicht geschrieben werden und "
                "gingen verloren.\n\nBitte pr\xFC" "fen Sie das Laufwerk mit "
                "CHKDSK /F und speichern Sie zuletzt gesicherte Dateien neu.";
            static BYTE __far we_i;             /* auf dem Startbildschirm */
            we_t = now;
            we_w = 1000;
            t = fapi_call(NK_BUFRESET, BUFR_LAST, 0, 0);
            if (t > 0 && t <= 26) {
                if (!we_i)
                    while (k_we[we_i] != '?')
                        we_i++;
                k_we[we_i] = (char)('A' - 1 + t);
                MessageBox(0, k_we, k_wec, 0x10);       /* MB_ICONSTOP     */
                we_t = GetTickCount();
                we_w = 60000U;                  /* tote Platte: nicht dauernd */
            }
        }
        any = bg = 0;
        for (t = 0; t < NWT; t++) {
            if (!wt[t].used)
                continue;
            if (wt[t].state == WT_DEAD) {
                task_reap(t);
                continue;
            }
            any = 1;
            if (wt[t].poll == 0xFFFFFFFFUL)
                wt[t].poll = now;
            if (wt_bg[t]) {                     /* rechnet nur: s. unten  */
                bg = 1;
                continue;
            }
            if (wt[t].state == WT_RUN && (xw_task ? xw_task == t + 1 || xw_ingui(t) : 1) &&
                (xw_task == t + 1 || user_task_has_work(t))) {
                BYTE n;
                /* rechnet drueben: nur warten, wenn sonst nichts zu tun
                   ist - sonst bekaeme jede Nachricht der anderen eine Frist */
                xw_late = xw_task == t + 1 && (ran || busy || srv_act);
                task_run(t);
                if (xw_task == t + 1)
                    continue;
                for (n = 0; dy_next && n < 8; n++) {    /* DirectedYield */
                    int d = dy_next - 1;
                    dy_next = 0;
                    if (wt[d].used && wt[d].state == WT_RUN && user_task_has_work(d))
                        task_run(d);
                }
                dy_next = 0;
                busy = 1;
            }
        }
        /* rechnende 32-Bit-Threads (w32thr.c): einer je Runde reihum, und
           nur, wenn sonst nichts zu tun ist - spaetestens nach BG_MAX ms */
        if (bg && (!busy && !srv_act || now - bg_t >= BG_MAX))
            for (t = 0; t < NWT; t++) {
                bg_n = (bg_n + 1) % NWT;
                if (wt_bg[bg_n] && wt[bg_n].state == WT_RUN && user_task_has_work(bg_n)) {
                    task_run(bg_n);
                    bg_t = GetTickCount();
                    busy = 1;
                    break;
                }
            }
        /* Klang zum Start (WIN.INI [sounds] SystemStart), sobald die
           Shell nichts mehr zu tun hat - waehrend sie laedt, stockte er
           auf dem 386 (86Box) */
        if (st_snd && (!busy || ++st_snd > 200)) {
            static const char __far k_st[] = "SystemStart";
            st_snd = 0;
            gdi_logmem();                       /* Speicher nach dem Start */
            mm_sysnd(k_st, 0);
        }
        /* Nach dem Rueckfall oben - erst wenn die Shell verbunden ist: der
           Dialog haelt diese Schleife an, nach 10 s waere ihre Frist
           (srv_pending) vorbei und die GUI endete mit OK (22.12.2026) */
        if (lm_note && !st_snd && !busy && !srv_pending()) {
            static const char __far k_lmc[] = "Oberfl\xE4" "che";
            static const char __far k_lmt[] =
                "Zu wenig Arbeitsspeicher f\xFCr die eingestellte Aufl\xF6sung. "
                "Die Oberfl\xE4" "che l\xE4uft daher mit 640 x 480 Punkten und 16 Farben.\n\n"
#ifdef CPU386
                "Mehr Platz schafft eine Auslagerungsdatei (SWAPPATH= in CONFIG.SYS).";
#else   /* 5.x: Auslagerung pendelt (Segmente) */
                "Mehr Platz schafft PROTECTONLY=YES in der CONFIG.SYS (gibt die "
                "640 KB der DOS-Box frei) oder mehr Arbeitsspeicher. Die "
                "Auslagerungsdatei hilft hier nicht: mit ihr wird die Oberfl\xE4" "che zu langsam.";
#endif
            lm_note = 0;
            MessageBox(0, k_lmt, k_lmc, 0x40);  /* MB_ICONINFORMATION    */
        }
        ran = busy;
        busy = 0;
        if (!ran) {
            rh_drop();
            reg_drop();
        }
        if (!any && !xc_msg[0] && !srv_pending())       /* Meldung zeigen */
            break;
        if (kurz && ran) {
            if (srv_act)
                DosYield();
            continue;
        }
        mm_pump_b(ran);
        if (gv_any)
            gv_pump();                          /* Filmbilder der Programme */
        if (w16_on) {
            sys_timers();                       /* SYSTEM.CreateSystemTimer */
            ws_poll();                          /* WINSOCK: Async-Meldungen */
            nb_poll();                          /* NetBIOSCall: POST    */
            joy_poll();                         /* MMSYSTEM joySetCapture */
            bda_tick();                         /* KERNEL __0040H         */
        }
        gdi_flush();
        reg_idle();
        if (!ran)
            tt_idle();
        desk_poll();                            /* Hintergrund, Schoner, Blinken */
        /* = DosSleep(10), aber nicht, solange ein Win16-Programm drueben
           rechnet (split.c): darauf wartet xw_go, und das kehrt gleich
           zurueck, wenn es die Oberflaeche braucht */
        srv_idle(ran || xw_task);
    }
    {   /* Klang zum Ende, ganz abspielen (Bild steht noch) */
        static const char __far k_ex[] = "SystemExit";
        mm_sysnd(k_ex, 1);
    }
    tt_end();
    reg_done();
    gdi_done();
    glog("Ende");
    if (ew_down && sd_req != 2)                 /* Dialog Strg+Alt+Entf  */
        DosShutdown(ew_down - 1);               /* kehrt nicht zurueck   */
    DosExit(ewx_sel ? ewx_run() : 0);
}
