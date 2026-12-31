/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - KERNEL fuer Win16-Programme: Tasks, Speicher, DOS.
 *
 * Tasks: jeder Win16-Task hat seinen Stapel (im eigenen Autodata wie bei
 * Windows, SS = DS). Gewechselt wird nur ueber die Hauptschleife der GUI
 * (main.c): ein Task, der auf Nachrichten wartet, springt mit tsw()
 * dorthin zurueck; sie springt in den naechsten Task mit Arbeit.
 *
 * Speicher: GlobalAlloc = eigenes Segment (Handle = Selektor, GlobalLock
 * liefert Selektor:0), lokale Halde im Autodata hinter dem Stapel.
 *
 * DOS: Win16-Programme rufen INT 21h direkt (Watcom-Bibliothek, DOS3Call).
 * Der Kernel leitet INT n aus Ring 3 an int_entry (gcrt.asm) weiter
 * (NK_SEGCTL SEG_INTHND); dos_int uebersetzt in FAPI-Aufrufe.
 */
#define W16_MOD                         /* beides: GUI.EXE und WIN16.DLL */
#include "gui.h"
#include "../include/fapi_err.h"
void user_sent(int t);                  /* user.c: an t Gesendetes bearbeiten */
DWORD API GetTickCount(void);

struct wtask wt[NWT];
int  cur_task = -1;
BYTE __far wt_main[NWT], __far wt_slp[NWT], __far wt_stop[NWT], __far wt_bg[NWT];
DWORD __far wt_due[NWT];
WORD w32_nthr;
int own_task(void) { return cur_task < 0 ? -1 : PROG(cur_task); }
WORD main_ss, main_sp;
WORD mainsave[2];
static char up(char c) { return (char)(c >= 'a' && c <= 'z' ? c - 32 : c); }

#pragma aux get_bp2 = 0x8B 0x46 0x02 __value [__ax];    /* mov ax,[bp+2] */
unsigned get_bp2(void);         /* in __loadds-Exporten: DS des Aufrufers */
#pragma aux lsl_ = 0x0F 0x03 0xC3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];
unsigned lsl_(unsigned sel);    /* LSL ax,bx; bei Fehler 0             */

void task_yield_to_main(void)
{
    int t = cur_task;
    if (t < 0)
        return;
    cur_task = -1;
    tsw((WORD FAR *)&wt[t].ss, mainsave[0], mainsave[1]);
    cur_task = t;
}

/* Aktuelles Laufwerk und Verzeichnis je Programm wie in der Taskdatenbank
   von Windows 3.1. Fuer den Kernel ist die ganze Oberflaeche ein Programm
   mit einem Verzeichnis; wechselte es ein Win16-Programm, galt das fuer
   alle. Das Setup von StarOffice 4.0 loeschte beim Aufraeumen deshalb seine
   Dateien im Programmverzeichnis statt in \TEMP (27.12.2026).
   Umgestellt wird wie bei Windows erst, wenn ein Programm wirklich einen
   Pfad braucht (cd_sync), nicht bei jedem Taskwechsel; nur Win32-Programme
   rufen den Kernel aus Ring 3 selbst, dort vorher (task_run). cd_id: Stand
   des Programms, cd_now: Stand im Kernel - gleich heisst nichts zu tun */
#define CDLEN 128
static char __far cd_p[NWT][CDLEN];     /* "C:\DIR", leer = unbekannt    */
static WORD __far cd_id[NWT];
static WORD __far cd_now, __far cd_last;
static char of_cur[FAPI_PATHLEN];        /* auch full_path (DGROUP knapp)  */
void cd_note(void)
{
    int t = own_task();
    cd_now = ++cd_last ? cd_last : ++cd_last;
    if (t < 0)
        return;
    cd_id[t] = cd_now;
    cd_p[t][0] = 0;
    if (!NK_FAILED(DosQCurDir(of_cur)) && of_cur[1] == ':' && fstrlen(of_cur) < CDLEN)
        fstrncpy(cd_p[t], of_cur, CDLEN);
}
static void cd_set(int t)
{
    if (t < 0 || cd_id[t] == cd_now || !cd_id[t])
        return;
    cd_now = cd_id[t];
    if (!cd_p[t][0])
        return;
    DosSelectDisk(up(cd_p[t][0]) - 'A');
    if (NK_FAILED(DosQCurDir(of_cur)) || fstricmp(of_cur, cd_p[t])) {
        fstrncpy(of_cur, cd_p[t], CDLEN);
        DosChDir(of_cur);
    }
}
void cd_sync(void) { cd_set(own_task()); }
void cd_new(int t)
{
    int me = own_task();
    if (me < 0) {                       /* von der Oberflaeche selbst     */
        me = cur_task;
        cur_task = t;
        cd_note();
        cur_task = me;
        return;
    }
    if (!cd_id[me])
        cd_note();
    cd_id[t] = cd_id[me];
    fstrncpy(cd_p[t], cd_p[me], CDLEN);
}

void task_run(int t)
{
    if (xw_task && xw_task != t + 1 && !xw_ingui(t))
        return;                         /* ein Win16-Programm rechnet noch */
    if (w32_task(t))
        cd_set(PROG(t));
    cur_task = t;
    if (xw_task == t + 1)
        xw_go((WORD FAR *)mainsave);
    else
        tsw((WORD FAR *)mainsave, wt[t].ss, wt[t].sp);
    /* Frist um (split.c): inzwischen lief vielleicht ein Programm, das t mit
       WinExec gestartet hat - dieses rechnet, nicht t */
    if (cur_task >= 0)
        t = cur_task;
    cur_task = -1;
    if (xw_late) {
        xw_after(t);
        return;
    }
    if (xw_task == t + 1)
        xw_task = 0;
}

int task_of_inst(WORD hinst)
{
    int t;
    for (t = 0; t < NWT; t++)
        if (wt[t].used && wt[t].hinst == hinst && !wt_main[t])
            return t;
    return -1;
}

/* Modul zu hInstance: Modulnummer + 1, DS einer Task oder einer DLL
   (LoadLibrary liefert wie Windows das Autodata der DLL) -> 0.., -1 */
int mod_of_inst(WORD hinst)
{
    int t = task_of_inst(hinst), m;
    if (IS_HMOD(hinst))
        return hinst - HM1;
    if (t >= 0)
        return wt[t].hmod - HM1;
    for (m = 0; m < NMOD; m++)
        if (wm[m].used && wm[m].mdb && (wm[m].mdb | 7) == (hinst | 7))
            return m;                   /* selbstladend: Moduldatenbank  */
    for (m = 0; m < NMOD; m++)
        if (wm[m].used && wm[m].seg_sel &&
            (wm[m].autodata ? wm[m].seg[wm[m].autodata - 1].sel == hinst
                            : (wm[m].seg_sel | 3) == (hinst | 3)))
            return m;                   /* ohne Autodata (Ressourcen-DLL, */
    return -1;                          /* .OLB): Kennung = seg_sel       */
}

/* Datensegment fuer einen Rueckruf nach dem Codesegment der Prozedur:
   wie unter Windows der Prolog einer DLL-Funktion bzw. der Thunk von
   MakeProcInstance - DLL: ihr Autodata, Programm: die Instanz der
   laufenden Task (sonst die erste Task des Moduls). Unbekannt: fb.
   Vorher bekam jeder Rueckruf das DS der Instanz des Fensters - der
   3D-Code von PowerPoint unterklasst Steuerelemente eines anderen Moduls
   und las seine Farben dann aus fremdem Speicher */
static WORD __far dsc_sel[8], __far dsc_ds[8];
static BYTE __far dsc_task[8];
static BYTE dsc_n;
void ds_cache_clear(void)
{
    BYTE i;
    for (i = 0; i < 8; i++)
        dsc_sel[i] = 0;
}
static WORD ds_find(WORD sel, WORD fb);
/* Code ausserhalb der Module (Delphi: MakeObjectInstance-Thunks in einem
   GlobalAlloc-Block): wie Windows DS = Stapel der Task, nicht ein
   hInstance, das nur ein Speicherblock ist - Delphi gibt TMemo einen
   eigenen Block als hInstance und gibt ihn im WM_NCDESTROY frei; das
   POP DS am Ende der Fensterprozedur lief dann auf den freien Selektor
   (Setup von PM16). Ebenso bei einem Modul-Handle als hInstance: unter
   Windows ein Selektor, hier nur eine Zahl (Borland C++ 4.52, OWL) */
static WORD ds_fb(WORD fb)
{
    if (fb && cur_task >= 0 && wt[cur_task].used &&
        (IS_HMOD(fb) || mod_of_inst(fb) < 0))
        return wt[cur_task].hinst;
    return fb;
}
WORD ds_of_code(WORD sel, WORD fb)
{
    BYTE i, ct = (BYTE)(cur_task + 1);
    WORD r;
    sel |= 3;
    for (i = 0; i < 8; i++)
        if (dsc_sel[i] == sel && dsc_task[i] == ct)
            return dsc_ds[i] ? dsc_ds[i] : ds_fb(fb);
    r = ds_find(sel, 0);
    i = dsc_n++ & 7;
    dsc_sel[i] = sel; dsc_task[i] = ct; dsc_ds[i] = r;
    return r ? r : ds_fb(fb);
}
static WORD ds_find(WORD sel, WORD fb)
{
    int m, i, t;
    for (m = 0; m < NMOD; m++) {
        if (!wm[m].used || !wm[m].seg_sel)
            continue;
        for (i = 0; i < (int)wm[m].nseg; i++)
            if ((wm[m].seg[i].sel | 3) == (sel | 3) && !(wm[m].seg[i].flags & 1))
                goto found;                     /* Codesegment (Bit 0 = Daten) */
    }
    return fb;
found:
    if (cur_task >= 0 && wt[cur_task].hmod == m + HM1)
        return wt[cur_task].hinst;
    for (t = 0; t < NWT; t++)
        if (wt[t].used && wt[t].hmod == m + HM1)
            return wt[t].hinst;
    if (wm[m].autodata)
        return wm[m].seg[wm[m].autodata - 1].sel;
    return fb;
}

/* Task t endet (INT 21h 4Ch, Absturz). Laeuft er gerade, steht er noch
   auf seinem eigenen Stapel (im Autodata, das hier frei wird): dann erst
   zur Hauptschleife, die raeumt ihn mit task_reap auf. */
void w32_end(int t);
int w32_xcpt(struct fapi_xcpt_info FAR *i);
/* Task eines 32-Bit-Programms (w32.c)? Ihr Modul hat keine Segmente */
int w32_task(int t)
{
    WORD m = wt[t].hmod;
    return w32_on && m && !wm[m - HM1].nseg && !wm[m - HM1].seg_sel;
}
void w32_thr_end(int t);
static void h_task_end(int t);
void task_reap(int t)
{
    int k;
    ds_cache_clear();
    if (!wt[t].used)
        return;
    if (xw_task == t + 1)
        xw_abort();                             /* rechnet noch drueben   */
    if (w16_on)
        xw_log();
    if (wt_main[t]) {                           /* Thread: was er von Win- */
        dde_task_end(t);                        /* dows hat; das Uebrige  */
        ole_task_end(t);                        /* gehoert dem Programm   */
        ws_task_end(t);
        user_task_end(t);
        mm_task_move(t, PROG(t));
        w32_thr_end(t);
        wt_main[t] = wt_slp[t] = wt_stop[t] = wt_bg[t] = 0;
        wt[t].used = 0;
        return;
    }
    if (w32_nthr)
        for (k = 0; k < NWT; k++)
            if (wt[k].used && wt_main[k] == t + 1)
                task_reap(k);
    wt_slp[t] = wt_stop[t] = 0;
    if (w16_on) {
        th_drop_task(t);
        ws_task_end(t);                         /* WINSOCK: Sockets zu  */
        nb_task_end(t);                         /* NetBIOS: NCBs weg    */
        dde_task_end(t);                        /* DDEML: Instanzen weg */
        ole_task_end(t);                        /* OLE: Klassen, Querrufe */
        vid_task_end(t);                        /* MSVIDEO: Griffe       */
    }
    user_task_end(t);
    cd_task_end(t);                             /* Standarddialoge       */
    prn_task_end(t);                            /* Druckauftraege        */
    mm_task_end(t);
    pal_task_end(t);                            /* Systempalette        */
    px_reap(t);
    h_task_end(t);
    if (wt[t].psp)
        seg_del(wt[t].psp);
    if (wt[t].env)
        seg_del(wt[t].env);
    if (w32_task(t))
        w32_end(t);
    if (wt[t].hmod)
        w16_free(wt[t].hmod - HM1);
    own_free((BYTE)(t + 1));                    /* wie GlobalFreeAll(PDB) */
    bm_keepfree();                              /* gdi.c, bm_new        */
    wt[t].used = 0;
    for (k = 0; k < NWT; k++)                   /* WaitForSingleObject auf */
        wt_slp[k] = 0;                          /* ein Programm: nachsehen */
    if (w16_on)
        w16_gc();
}

/* laufende Task t (nicht mehr bereit) fuer immer verlassen */
void task_leave(int t)
{
    cur_task = -1;
    tsw((WORD FAR *)&wt[t].ss, mainsave[0], mainsave[1]);
    for (;;)
        ;                                       /* nie wieder geweckt   */
}
/* Programm von t samt Threads als beendet markieren */
void task_mark(int t)
{
    int k, p = PROG(t);
    for (k = 0; k < NWT; k++)
        if (wt[k].used && PROG(k) == p)
            wt[k].state = WT_DEAD;
}

void task_exit(int t, WORD code)
{
    glogn("Task-Ende ", code);
    if (w16_on)
        th_notify(5, code & 0xFF);                  /* NFY_EXITTASK          */
    t = PROG(t);                                /* auch aus einem Thread */
    wt[t].quitcode = code;
    task_mark(t);
    if (t == own_task())
        task_leave(cur_task);
    task_reap(t);
}

/* ---- Start eines Programms ------------------------------------------ */
extern char fbuf[264];
#pragma code_seg("krnl16_TEXT", "W16CODE")
/* Startcode (LibEntry) der DLLs, die ein Programm fest einbindet: Windows
   ruft ihn erst in der neuen Task, auf deren Stapel und vor dem ersten
   Befehl des Programms (R_LIB, gemessen). Hier lief er beim Laden, also auf
   dem Stapel des Aufrufers und mit dessen GetCurrentTask/GetCurrentPDB: Die
   Skriptmaschine im Setup von Delphi 1.0 merkt sich dort SS, hielt spaeter
   ihre eigenen Variablen fuer fremde und uebersprang alle Auswahldialoge.
   LoadLibrary legt die Module waehrend li_on in Ladereihenfolge ab,
   task_libs (tstart in gcrt.asm) ruft sie */
#define LIMAX 40
static WORD lib_entry(int m);
static BYTE li_on;
static BYTE __far li_m[LIMAX], __far li_n;
void API task_libs(void)
{
    BYTE m[LIMAX];
    WORD r[10];                         /* ein LibEntry kann selbst ein  */
    int i, n = li_n;                    /* Programm starten: ts_* sichern */
    r[0] = ts_ax; r[1] = ts_bx; r[2] = ts_cx; r[3] = ts_dx; r[4] = ts_si;
    r[5] = ts_di; r[6] = ts_es; r[7] = ts_ds; r[8] = ts_ip; r[9] = ts_cs;
    for (i = 0; i < n; i++)
        m[i] = li_m[i];
    li_n = 0;
    for (i = 0; i < n; i++) {
        struct w16mod FAR *w = &wm[m[i]];
        w->nolib = 0;
        if (!lib_entry(m[i])) {         /* Windows: Programm endet stumm */
            glogs("LibEntry gescheitert: ", w->name);
            tr_dump("LE");
            for (; i < n; i++)
                wm[m[i]].nolib = 1;     /* kein WEP ohne LibEntry        */
            task_exit(cur_task, 0);
        }
    }
    ts_ax = r[0]; ts_bx = r[1]; ts_cx = r[2]; ts_dx = r[3]; ts_si = r[4];
    ts_di = r[5]; ts_es = r[6]; ts_ds = r[7]; ts_ip = r[8]; ts_cs = r[9];
}

WORD ts_hinst;                          /* hInstance der zuletzt gestarteten Task (WinExec) */

int w32_load(int t, LPCSTR path, LPCSTR args, WORD show);       /* w32.c   */
int task_start16(LPCSTR path, LPCSTR args, WORD show)
{
    int t, m;
    WORD ds, sp, n, hi;
    WORD FAR *st;
    char FAR *psp;
    struct w16mod FAR *w;
    for (t = 0; t < NWT && wt[t].used; t++)
        ;
    if (t == NWT)
        return 1;
    if (fx_pe) {                                /* PE: w32.c             */
        fmemset((void FAR *)&wt[t], 0, sizeof(wt[t]));
        if (!w32_need())
            return 4;
        if (w32_load(t, path, args, show))
            return 2;
        ts_cs = SELOF((void FAR *)task_start16);    /* nur fuer NFY_STARTTASK */
        ts_ip = 0;
        ts_hinst = hi = wt[t].hinst;
        glogs("Start (Win32) ", path);
        goto run;
    }
    li_on = 1;
    li_n = 0;
    n = xw_ld;
    xw_ld = xw_want(path);
    m = w16_load(path);
    xw_ld = (BYTE)n;
    li_on = 0;
    if (m < 0)
        return 2;
    w = &wm[m];
    if (w->flags & 0x8000u) {                   /* DLL                  */
        w16_free(m);
        return 3;
    }
    fmemset((void FAR *)&wt[t], 0, sizeof(wt[t]));
    wt[t].used = 1;
    cd_new(t);
    wt[t].poll = GetTickCount();
    wt[t].hmod = m + HM1;
    fstrncpy(wt[t].name, w->name, 9);
    ds = w->seg[w->autodata - 1].sel;
    wt[t].hinst = ds;
    ts_hinst = ds;
    hi = ds;
    /* PSP: 256 Byte, Befehlszeile bei 80h (Laenge, Text, CR, 0) */
    if (!(wt[t].psp = seg_new(256))) {
        wt[t].used = 0;
        w16_free(m);
        return 8;                               /* zu wenig Speicher    */
    }
    psp = MKFP(wt[t].psp, 0);
    psp[0] = (char)0xCD; psp[1] = 0x20;
    n = fstrlen(args);
    if (n > 120)
        n = 120;
    /* wie InitTask von Windows: das CR am Ende wird zur 0 (lpCmdLine
       ist eine C-Zeichenkette, ohne Argumente leer) */
    if (n) {
        psp[0x80] = (char)(n + 1);
        psp[0x81] = ' ';
        fmemcpy(psp + 0x82, args, n);
        psp[0x82 + n] = 0;
    } else {
        psp[0x80] = 0;
        psp[0x81] = 0;
    }
    /* Umgebung wie DOS: die Eintraege der Umgebung von GUI.EXE (PATH,
       COMSPEC, TEMP ... - vorher leer: das Setup von Office 4.3/Excel 5
       sucht SHARE.EXE im PATH), 0, Zaehler 1, Programmpfad. Die
       Startroutinen der C-Laufzeit durchsuchen PSP:2Ch - ein Selektor 0
       gibt dort #GP (QEMU laesst es durch, 86Box und echte CPUs nicht). */
    n = fstrlen(w->path);
    wt[t].env = seg_new(FAPI_ENVSIZE + n + 16);
    if (wt[t].env) {
        char *eb = fbuf;                        /* DGROUP ist voll      */
        char FAR *e = MKFP(wt[t].env, 0);
        WORD o = 0, i, l;
        for (i = 0; i < 64; i++) {
            l = DosEnvEntry(i, eb, sizeof(fbuf));
            if (NK_FAILED(l) || !eb[0])
                break;
            l = fstrlen(eb);
            if (o + l + 2 > FAPI_ENVSIZE)
                break;
            fmemcpy(e + o, eb, l + 1);
            o += l + 1;
        }
        if (!o)
            e[o++] = 0;                         /* leer: zwei Nullen    */
        e[o++] = 0;
        e[o++] = 1; e[o++] = 0;
        fmemcpy(e + o, w->path, n);
        e[o + n] = 0;
        *(WORD FAR *)(psp + 0x2C) = wt[t].env;
    }
    wt[t].dta_s = wt[t].psp;
    wt[t].dta_o = 0x80;
    /* Stapel: Rahmen fuer tsw (ds, di, si, bp, IP, CS) -> tstart */
    sp = w->sp;
    st = MKFP(ds, sp - 12);
    st[0] = gui_ds;     /* ds */
    st[1] = 0;          /* di */
    st[2] = 0;          /* si */
    st[3] = 0;          /* bp */
    st[4] = OFFOF((void FAR *)tstart);
    st[5] = SELOF((void FAR *)tstart);
    wt[t].ss = ds;
    wt[t].sp = sp - 12;
    wt[t].state = WT_RUN;
    wt[t].s_wp = show;                          /* nCmdShow fuer InitTask */
    /* Register fuer den ersten Einsprung */
    ts_ax = 0; ts_bx = w->stack; ts_cx = w->heap;
    ts_di = ds; ts_si = 0; ts_es = wt[t].psp; ts_ds = ds;
    ts_cs = w->seg[w->entcs - 1].sel; ts_ip = w->entip;
    th_out(t + 1);                              /* TDB steht ab Start    */
    /* das Segment mit dem Einsprung liegt beim Start, auch LOADONCALL: der
       Debugger von Delphi 1.0 setzt bei NFY_STARTTASK dort seinen ersten
       Haltepunkt (NFY_LOADSEG kommt wie unter Windows davor) */
    if (!(w->flags & 0x0800))
        seg_here(ts_cs);
    glogs("Start ", w->path);                   /* path kann ll_path sein */
    if (w16_trace) {
        static const char __far k1[] = "  Befehlszeile ";
        glogfs(k1, psp + 0x81);
    }
run:
    {   /* NFY_STARTTASK im Zusammenhang der neuen Task (GetCurrentTask):
           das Setup von Access 2.0 merkt sich so die Task, die es mit
           WinExec startet - hier endet sie oft, bevor WinExec zurueckkehrt */
        int me = cur_task;
        th_set_parent(t, me);
        cur_task = t;
        th_notify(4, MAKELONG(ts_ip, ts_cs));
        cur_task = me;
    }
    if (cur_task < 0) {
        task_run(t);                            /* bis zum ersten Warten */
    } else {
        /* aus einer Task (WinExec): direkt in die neue springen, der
           Aufrufer bleibt in seinem Platz bereit - die Hauptschleife setzt
           ihn fort. task_run hier ueberschriebe mainsave. */
        int me = cur_task;
        cur_task = t;
        tsw((WORD FAR *)&wt[me].ss, wt[t].ss, wt[t].sp);
        cur_task = me;
    }
    /* die neue Task lief schon bis zum ersten Warten; startete sie selbst
       eine weitere, stand deren hInstance in ts_hinst - WinExec gab dem
       Aufrufer dann die falsche zurueck (RUNALL hielt R_USER fuer beendet,
       als das von ihm gestartete R_CLS2 endete) */
    ts_hinst = hi;
    return 0;
}

#pragma code_seg("krnl_TEXT", "CODE")
/* Win16-Programm starten: dabei kommt WIN16.DLL dazu (w16ldr.c w16_need);
   fuer eine Datei, die es nicht gibt, nicht. -> 0 ok, 4 = ohne WIN16.DLL */
int task_start(LPCSTR path, LPCSTR args, WORD show)
{
    if (!w16_on && fx_kind(path) < 0)           /* setzt auch fx_pe      */
        return 2;
    return w16_need() ? task_start16(path, args, show) : 4;
}

/* ---- lokale Halde ----------------------------------------------------
   Im Segment ds: Kopf bei hs (Wort Anfang, Wort Ende), Bloecke mit einem
   Wort Laenge (gerade, Bit 0 = belegt), Daten dahinter. Zeiger = Handle. */
/* Kopf der Halde: Bloecke ab start, Ende, erste Grifftabelle (0 = keine) */
struct lheap { WORD start, end, ht; };

/* Verschiebbare Griffe wie LMEM_MOVEABLE von Windows: ein Griff ist die
   Stelle eines Eintrags {Stelle des Blocks, Sperrzaehler} in einer
   Grifftabelle (Block der Halde: naechste Tabelle, LH_NHE Eintraege).
   LocalReAlloc verschiebt den Block, der Griff bleibt - Programme wie
   Notepad halten sich den Griff aus EM_GETHANDLE. */
#define LH_NHE   32
#define LH_FREE  0xFFFFu
#define LH_DISC  0x0F00u                /* LMEM_DISCARDABLE              */
#define LH_GONE  0x4000u                /* LMEM_DISCARDED: ohne Block    */

static WORD lh_of(WORD ds)
{
    return *(WORD FAR *)MKFP(ds, 6);
}

BOOL lh_init(WORD ds, WORD start, WORD end)
{
    struct lheap FAR *h;
    WORD FAR *b;
    /* wie Windows: Bloecke auf 4 Byte (Kopf 2 Byte vor den Daten, Daten
       durch 4 teilbar), Griffe verschiebbarer Bloecke haben Bit 1 gesetzt -
       Write benutzt Griffe direkt ohne LocalLock */
    start = (start + 3) & ~3u;
    if (end < start + 22)
        return 0;
    end = start + 6 + ((end - start - 6) & ~3u);
    h = MKFP(ds, start);
    h->start = start + 6;
    h->end = end;
    h->ht = 0;
    b = MKFP(ds, start + 6);
    *b = end - (start + 6);
    *(WORD FAR *)MKFP(ds, 6) = start;
    return 1;
}

/* Halde am Ende des Segments vergroessern wie Windows (LocalAlloc waechst
   das Autodata bis 64 KB); Handles sind Stellen, sie bleiben gueltig */
static BOOL lh_grow(WORD ds, WORD need)
{
    WORD hs = lh_of(ds), lim = lsl_(ds), add;
    DWORD nsz;
    struct lheap FAR *h = MKFP(ds, hs);
    if (h->end >= 0xFFF0u)                      /* ganz gross: sonst liefe */
        return 0;                               /* h->end auf 0 um         */
    if (lim > 0xFFEFu)
        lim = 0xFFEFu;
    add = h->end < lim - 1 ? (lim + 1 - h->end) & ~3u : 0;
    if (add < 8) {                              /* Segment vergroessern    */
        nsz = (DWORD)lim + 1 + need + 1024;
        if (nsz > 0xFFF0UL)
            nsz = 0xFFF0UL;
        if (nsz <= (DWORD)lim + 1)
            return 0;
        if (NK_FAILED(fapi_call(NK_SEGCTL, SEG_REALLOC, ds, (WORD)nsz)))
            return 0;
        lim = lsl_(ds);
        if (lim > 0xFFEFu)
            lim = 0xFFEFu;
        add = (lim + 1 - h->end) & ~3u;
    }
    if (add < 8)
        return 0;
    *(WORD FAR *)MKFP(ds, h->end) = add;        /* neuer freier Block     */
    h->end += add;
    return 1;
}

WORD lh_alloc(WORD ds, WORD n, WORD zero)
{
    WORD hs = lh_of(ds), p, sz, need, nx;
    struct lheap FAR *h;
    if (!hs || n > 0xFFE0u)                     /* need liefe ueber        */
        return 0;
    h = MKFP(ds, hs);
    if (w16_trace)
        lh_check(ds);
    need = (n + 2 + 3) & ~3u;
    if (need < 4)
        need = 4;
again:
    for (p = h->start; p < h->end; p += sz) {
        sz = *(WORD FAR *)MKFP(ds, p) & ~1u;
        if (!sz)
            break;
        if (*(WORD FAR *)MKFP(ds, p) & 1)
            continue;
        /* freie Nachbarn zusammenlegen */
        while (p + sz < h->end) {
            nx = *(WORD FAR *)MKFP(ds, p + sz);
            if (nx & 1 || !nx)
                break;
            sz += nx;
        }
        *(WORD FAR *)MKFP(ds, p) = sz;
        if (sz >= need) {
            if (sz - need >= 8) {
                *(WORD FAR *)MKFP(ds, p + need) = sz - need;
                sz = need;
            }
            *(WORD FAR *)MKFP(ds, p) = sz | 1;
            if (zero)
                fmemset(MKFP(ds, p + 2), 0, sz - 2);
            return p + 2;
        }
    }
    if (need < 0xFF00u && lh_grow(ds, need))
        goto again;
    return 0;
}

/* fester Block (LMEM_FIXED): Windows 3.1 rundet die Laenge auf 4 auf, erst
   dahinter kommt der naechste Kopf. Mit unserem Kopf von 2 Byte blieben von
   5 angeforderten Byte nur 6 - LIBW aus C/C++ 7.0 schreibt 8 und loeschte den
   naechsten Kopf (Setup blieb beim Bauen der Bibliotheken stehen) */
static WORD lh_fixed(WORD ds, WORD n, WORD zero)
{
    return n > 0xFF00u ? 0 : lh_alloc(ds, ((n + 3) & ~3u) + 2, zero);
}

static WORD raw_size(WORD ds, WORD a)
{
    return a ? (*(WORD FAR *)MKFP(ds, a - 2) & ~1u) - 2 : 0;
}

static void raw_free(WORD ds, WORD a)
{
    if (a)
        *(WORD FAR *)MKFP(ds, a - 2) &= ~1u;
}

/* Eintrag zu einem Griff, sonst NULL (dann ist es eine feste Stelle) */
static WORD FAR *lh_hent(WORD ds, WORD x)
{
    WORD hs, t;
    if ((x & 3) != 2 || !(hs = lh_of(ds)) || hs > lsl_(ds) - 5)
        return 0;                               /* fest bzw. keine Halde  */
    for (t = ((struct lheap FAR *)MKFP(ds, hs))->ht; t;
         t = *(WORD FAR *)MKFP(ds, t)) {
        if (x >= t + 2 && x < t + 2 + 4 * LH_NHE && !((x - t - 2) & 3)) {
            WORD FAR *e = MKFP(ds, x);
            return e[1] == LH_FREE ? 0 : e;
        }
    }
    return 0;
}

WORD lh_ptr(WORD ds, WORD x)
{
    WORD FAR *e = lh_hent(ds, x);
    return e ? e[0] : x;
}

/* neuer verschiebbarer Block -> Griff */
WORD lh_hnew(WORD ds, WORD n, WORD zero)
{
    WORD hs = lh_of(ds), t, i, p;
    struct lheap FAR *h;
    WORD FAR *tb;
    if (!hs)
        return 0;
    h = MKFP(ds, hs);
    for (t = h->ht; t; t = *(WORD FAR *)MKFP(ds, t)) {
        tb = MKFP(ds, t + 2);
        for (i = 0; i < LH_NHE; i++)
            if (tb[2 * i + 1] == LH_FREE)
                goto found;
    }
    t = lh_alloc(ds, 2 + 4 * LH_NHE, 0);
    if (!t)
        return 0;
    h = MKFP(ds, lh_of(ds));                    /* Segment kann gewachsen sein */
    *(WORD FAR *)MKFP(ds, t) = h->ht;
    h->ht = t;
    tb = MKFP(ds, t + 2);
    for (i = 0; i < LH_NHE; i++)
        tb[2 * i] = 0, tb[2 * i + 1] = LH_FREE;
    i = 0;
found:
    p = n ? lh_alloc(ds, n, zero) : 0;
    if (n && !p)
        return 0;
    tb = MKFP(ds, t + 2);
    tb[2 * i] = p;
    tb[2 * i + 1] = n ? 0 : LH_GONE;            /* leerer Griff: verworfen */
    return t + 2 + 4 * i;
}

/* Spur: Zustand einer lokalen Halde ins GUI.LOG */
void lh_dump(WORD ds)
{
    WORD hs = lh_of(ds), p, sz, fr = 0, us = 0, big = 0, nb = 0;
    struct lheap FAR *h;
    glogn("LH ", ds);
    glogn(" k ", hs);
    if (!hs)
        return;
    h = MKFP(ds, hs);
    glogn(" a ", h->start);
    glogn(" e ", h->end);
    glogn(" g ", lsl_(ds));
    for (p = h->start; p < h->end; p += sz) {
        sz = *(WORD FAR *)MKFP(ds, p) & ~1u;
        if (!sz)
            break;
        nb++;
        if (*(WORD FAR *)MKFP(ds, p) & 1)
            us += sz;
        else {
            fr += sz;
            if (sz > big) big = sz;
        }
    }
    glogn(" n ", nb);
    glogn(" b ", us);
    glogn(" f ", fr);
    glogn(" m ", big);
    glogn(" x ", p);
}

void lh_check(WORD ds)
{
    WORD hs = lh_of(ds);
    static BYTE once;
    if (hs && !once && ((struct lheap FAR *)MKFP(ds, hs))->start >
                       ((struct lheap FAR *)MKFP(ds, hs))->end) {
        once = 1;
        lh_dump(ds);
        tr_dump("LH!");
    }
}

WORD lh_size(WORD ds, WORD a)
{
    WORD p = lh_ptr(ds, a), n = raw_size(ds, p);
    return p == a && n > 2 ? n - 2 : n;         /* fest: s. lh_fixed       */
}

void lh_free(WORD ds, WORD a)
{
    WORD FAR *e = lh_hent(ds, a);
    if (e) {
        raw_free(ds, e[0]);
        e[0] = 0;
        e[1] = LH_FREE;
    } else if (!(a & 3))                        /* Griff schon frei: nichts */
        raw_free(ds, a);
}

#pragma code_seg("krnl16_TEXT", "W16CODE")
/* ---- Exporte KERNEL ---------------------------------------------- */
#define GMEM_ZEROINIT 0x40
#define LMEM_ZEROINIT 0x40

/* InitTask (KERNEL.91): Register; die Exportliste ruft init_task */
void init_task_c(void)
{
    int t = cur_task;
    struct w16mod FAR *w = &wm[wt[t].hmod - HM1];
    WORD ds = wt[t].hinst, top = w->sp, hs, he;
    WORD FAR *hd = MKFP(ds, 0);
    hd[5] = w->sp - w->stack;           /* pStackTop (oberste Grenze) */
    hd[6] = top;                        /* pStackMin                  */
    hd[7] = top;                        /* pStackBot                  */
    hs = w->sp + 16;                    /* Abstand: Word 6 schreibt an */
    he = w->sp + w->heap;               /* die Stapelobergrenze        */
    if (he < hs + 64 || w->heap == 0)
        he = hs + 512;
    lh_init(ds, hs, he);
    ts_ax = 1;
    /* wie InitTask von Windows: ES:BX auf die Befehlszeile ohne
       fuehrende Leerzeichen (Notepad nimmt lpCmdLine als Dateinamen) */
    {
        char FAR *c = MKFP(wt[t].psp, 0x81);
        WORD o = 0x81;
        while (o < 0xFF && (*c == ' ' || *c == '\t'))
            c++, o++;
        ts_bx = o;
    }
    ts_cx = w->sp - w->stack + 128;
    ts_dx = wt[t].s_wp;
    ts_si = 0;
    ts_di = ds;
    ts_es = wt[t].psp;
}

WORD API WaitEvent(WORD task) { (void)task; return 0; }
DWORD API GetVersion(void) { return 0x06160A03UL; }   /* Win 3.10, DOS 6.22 */

short API GetModuleFileName(WORD hinst, LPSTR buf, short n)
{
    int m = mod_of_inst(hinst);
    if (m >= 0)
        ;
    else if (hinst >= 0x100 && (m = mod_builtin_path(hinst, buf, n)) > 0)
        return m;
    else if (cur_task >= 0)
        m = wt[cur_task].hmod - HM1;
    else
        return 0;
    fstrncpy(buf, wm[m].path, n);
    return fstrlen(buf);
}

/* Die eingebauten OLE-2-Module gelten wie unter Windows erst als geladen,
   wenn ein laufendes Modul sie importiert oder eine Task sie mit
   LoadLibrary geholt hat: Das Setup von Visual Basic 4.0 fragt nach OLE2
   und verweigert sonst die Installation ("you have program running which
   will prohibit VB4 from installing", 27.12.2026) */
static WORD __far ole_ti[NWT];          /* hInstance der Task, die lud    */
static BYTE __far ole_tn[NWT];          /* wie oft                        */
static int ole_loaded(void)
{
    int i;
    for (i = 0; i < NMOD; i++)
        if (wm[i].used && wm[i].ole)
            return 1;
    for (i = 0; i < NWT; i++)
        if (wt[i].used && ole_tn[i] && ole_ti[i] == wt[i].hinst)
            return 1;
    return 0;
}
static void ole_ref(int d)
{
    if (cur_task < 0)
        return;
    if (ole_ti[cur_task] != wt[cur_task].hinst) {
        ole_ti[cur_task] = wt[cur_task].hinst;
        ole_tn[cur_task] = 0;
    }
    if (d > 0 ? ole_tn[cur_task] < 255 : ole_tn[cur_task] > 0)
        ole_tn[cur_task] += (BYTE)d;
}
WORD API GetModuleHandle(LPCSTR name)
{
    int m;
    if (SELOF(name) == 0)
        return OFFOF(name);
    for (m = 0; m < NMOD; m++)
        if (wm[m].used && !fstricmp(wm[m].name, name))
            return m + HM1;
    m = exp_builtin(name);
    if (!m) {
        /* TIMER.DRV laedt Windows mit MMSYSTEM. QuickTime 2.1.2 fragt
           danach und spielt ohne ihn keinen Film (Zeitgeber aus) */
        static const char __far k_tim[] = "TIMER", k_mm[] = "MMSYSTEM";
        if (!fstricmp(name, k_tim))
            m = exp_builtin(k_mm);
    }
    if (m && exp_olemod(name) && !ole_loaded())
        m = 0;
    if (m)
        return 0x100 + m - 1;
    {   /* wie Windows (Regeln nachgelesen in Wine GetModuleHandle16): auch
           ein Dateiname geht - voller Pfad gegen den Pfad des Moduls, sonst
           der Grundname (ohne Pfad und Endung) gegen den Modulnamen. Das
           SETUP von Office 4.3/Excel 5 wartet so auf ACMSETUP.EXE; mit 0
           hielt es das Setup fuer beendet und loeschte dessen Dateien. */
        static char bn[9];
        LPCSTR p = name, q;
        WORD k = 0;
        for (q = name; *q; q++)
            if (*q == '\\' || *q == '/' || *q == ':')
                p = q + 1;
        for (m = 0; m < NMOD; m++)
            if (wm[m].used && p != name && !fstricmp(wm[m].path, name))
                return m + HM1;
        /* Dateiname mit Endung gegen den Dateinamen des Moduls (Wine:
           "base filename of name matches base filename of the module
           filename"): Lotus 1-2-3 5.0 laedt PRFTEST.DLL (Modulname TEST)
           und fragt dann GetModuleHandle("PRFTEST.DLL") - mit 0 meldete
           das Setup "TOOLKIT+1105: 123+875: Error in loading DLL" */
        if (*p)
            for (m = 0; m < NMOD; m++) {
                LPCSTR f = wm[m].path, r;
                if (!wm[m].used)
                    continue;
                for (r = f; *r; r++)
                    if (*r == '\\' || *r == '/' || *r == ':')
                        f = r + 1;
                if (!fstricmp(f, p))
                    return m + HM1;
            }
        while (p[k] && p[k] != '.' && k < 8) {
            bn[k] = p[k];
            k++;
        }
        bn[k] = 0;
        if (k && (p != name || p[k] == '.')) {
            for (m = 0; m < NMOD; m++)
                if (wm[m].used && !fstricmp(wm[m].name, bn))
                    return m + HM1;
            m = exp_builtin(bn);        /* "GDI.EXE" (OLE-Registrierung
                                           im Office-Setup)              */
            /* mit Pfad nur KERNEL/USER/GDI/KEYBOARD: die uebrigen
               eingebauten (OLE2, COMMDLG ...) laedt Windows erst bei
               Bedarf - eine Datei, die es gar nicht gibt, ist nicht "in
               Benutzung" (Lotus 1-2-3 5.0 wollte C:\DOS\SYSTEM\OLE2.DLL
               installieren und meldete sonst "in use by another
               application") */
            if (m && (p == name || m <= 4) && (!exp_olemod(bn) || ole_loaded()))
                return 0x100 + m - 1;
        }
    }
    if (w16_trace) glogs("GetModuleHandle 0: ", name);
    return 0;
}

void API OutputDebugString(LPCSTR s) { glogs("Debug: ", s); }
BOOL API IsDBCSLeadByte(WORD c) { (void)c; return 0; }

void FAR *tr_entry(void FAR *fp, WORD id);
static const char __far k_w87[] = "WIN87EM";
DWORD API GetProcAddress(WORD hmod, LPCSTR name)
{
    void FAR *fp;
    WORD isc = 0, ord;
    int m;
    if (IS_BMOD(hmod)) {
        ord = SELOF(name) ? exp_byname(hmod - 0x100, name) : OFFOF(name);
        fp = ord ? exp_ord(hmod - 0x100, ord, &isc) : 0;
        if (!fp) {
            glogn("GetProcAddress fehlt: Modul/Nummer ", ((hmod - 0x100) << 12) | ord);
            if (SELOF(name))
                glogs("GetProcAddress: ", name);
        }
        /* Konstanten (__AHINCR, __0000H ...): Windows 3.1 liefert
           FFFF:Wert (gemessen, R_KRNL Modul.GetProcAddress.*) */
        if (isc)
            return MAKELONG(OFFOF(fp), 0xFFFF);
        if (!fp)
            return 0;
        /* Spur auch fuer so geholte Adressen (Corel-Setup), ausser den
           Sonderfaellen wie im Lader (InitTask, DOS3Call, Catch/Throw) */
        if (w16_trace && !(hmod == 0x100 && (ord == 91 || ord == 102 || ord == 55 || ord == 56))
            && hmod - 0xFF != exp_builtin(k_w87))
            fp = tr_entry(fp, TR_ID(hmod - 0xFF, ord));
        return (DWORD)fp;
    }
    m = mod_of_inst(hmod);
    if (m >= 0) {
        WORD cv;
        ord = SELOF(name) ? w16_ord_byname(m, name) : OFFOF(name);
        if (ord && w16_const(m, ord, &cv))
            return MAKELONG(cv, 0xFFFF);
        fp = ord ? w16_entry(m, ord) : 0;
        if (fp)
            return (DWORD)fp;
    }
    if (SELOF(name))
        glogs("GetProcAddress: ", name);
    return 0;
}

/* FindResource/LoadResource/FreeResource: HRSRC ist ein Platz in einer
   kleinen Tabelle (w16_res_find liefert Modul + Stelle als DWORD). Unter
   Windows gilt er, solange das Modul da ist, und ist fuer dieselbe
   Ressource derselbe (R_LIB "KERNEL.Resource.*"): die Datenbankoberflaeche
   von Delphi 1.0 sucht zwischen FindResource und LoadResource andere -
   mit acht Plaetzen lud sie dann eine davon. Hoechstens 64: darueber
   beginnen die Stellen in der Moduldatenbank (rs_of) */
#define NRSRC 64
static DWORD __far rs_tab[NRSRC];
static BYTE  rs_next;
WORD API FindResource(WORD hinst, LPCSTR name, LPCSTR type)
{
    int m = mod_of_inst(hinst);
    DWORD r;
    if (m < 0 && cur_task >= 0)
        m = wt[cur_task].hmod - HM1;
    r = w16_res_find(m, type, name);
    if (!r) {
        if (w16_trace) {
            static const char __far k1[] = "FindResource 0: Modul ",
                                    k2[] = "  Name ", k3[] = "  Art ";
            glogfn(k1, hinst);
            if (SELOF(name)) glogfs(k2, name); else glogfn(k2, OFFOF(name));
            if (SELOF(type)) glogfs(k3, type); else glogfn(k3, OFFOF(type));
        }
        return 0;
    }
    for (m = 0; m < NRSRC; m++)
        if (rs_tab[m] == r)
            return m + 1;
    rs_next = (BYTE)((rs_next + 1) % NRSRC);
    rs_tab[rs_next] = r;
    return rs_next + 1;
}
/* HRSRC -> Kennung: Platz der Tabelle oder (Ressourcen-Lader selbst-
   ladender Module) Stelle des NAMEINFO in der Moduldatenbank */
DWORD w16_res_bymdb(int m, WORD hr);
DWORD rs_of(WORD hinst, WORD hr)
{
    if (hr && hr <= NRSRC)
        return rs_tab[hr - 1];
    return hr ? w16_res_bymdb(mod_of_inst(hinst), hr) : 0;
}
WORD API LoadResource(WORD hinst, WORD hr)
{
    DWORD r = rs_of(hinst, hr);
    WORD h = r ? w16_res_load(0, r) : 0;
    if (h && HIWORD(r) && HIWORD(r) <= NMOD)    /* geht mit dem Modul     */
        own_set(h, (BYTE)(OWN_MOD + HIWORD(r) - 1));
    return h;
}
DWORD API SizeofResource(WORD hinst, WORD hr)
{
    return w16_res_size(rs_of(hinst, hr));
}
/* Symbole (icon.c): die aus LoadIcon gehoeren allen Aufrufern und bleiben,
   eigene gibt DestroyIcon samt ihrer Bitmaps frei */
int icon_is(WORD h);
BOOL API DestroyIcon(WORD h);
int own_sel(WORD h);
/* Eine freigegebene Ressource bleibt unter Windows verwerfbar liegen, bis
   der Speicher gebraucht wird. Das Setup von QuickTime 2.1.2 gibt seine
   Dialogvorlage frei und ruft erst dann DialogBoxIndirect damit. Kleine
   Ressourcen gehen deshalb erst nach den naechsten vier; der Besitzer
   OWN_LATE zeigt, dass der Selektor inzwischen nicht neu vergeben ist */
#define OWN_LATE 0xFE
#define NLATE    4
static WORD __far lt_h[NLATE];
static WORD __far lt_i;
DWORD API GlobalSize(WORD h);
BOOL API FreeResource(WORD h)
{
    WORD o;
    if (icon_is(h)) {
        DestroyIcon(h);
        return 0;
    }
    if (own_sel(h))
        return h;
    if (!h || own_get(h) == OWN_LATE || g_hfree(h))
        return 0;
    if (GlobalSize(h) > 4096) {
        seg_del(h);
        return 0;
    }
    lt_i = (lt_i + 1) % NLATE;
    o = lt_h[lt_i];
    if (o && own_get(o) == OWN_LATE)
        seg_del(o);
    lt_h[lt_i] = h;
    own_set(h, OWN_LATE);
    return 0;
}
WORD API LocalShrink(WORD seg, WORD n) { (void)seg; return n ? n : 0x1000; }

/* wie Windows (GetExePtr): Modul-Handle oder hInstance einer Task/DLL -
   das Setup von Office 4.3/Excel 5 fragt mit der hInstance aus WinExec,
   ob ACMSETUP noch laeuft; mit 0 loeschte es dessen Dateien sofort */
short API GetModuleUsage(WORD h)
{
    int m = mod_of_inst(h);
    return m >= 0 && m < NMOD && wm[m].used ? wm[m].refs : 0;
}

/* wie Windows: DX = erste Task der Liste (THHOOK hFirstTask) */
DWORD API GetCurrentTask(void)
{
    WORD k = 0;
    while (k < NWT && !wt[k].used)
        k++;
    /* LibEntry einer DLL, die ein Programm importiert, laeuft hier noch ohne
       Task, unter Windows in der des Aufrufers (Programm-Manager). Nie 0:
       OC25.DLL (MFC 2.5, Visual Basic 4.0) haelt 0 fuer "schon bekannt",
       nimmt einen Nullzeiger und stuerzte ab (27.12.2026) */
    return MAKELONG(th_out(cur_task >= 0 ? cur_task + 1 : NWT + 1), th_out(k < NWT ? k + 1 : 0));
}
BOOL API Yield(void)
{
    gdi_dsflush();
    task_yield_to_main();
    return 0;
}

void API FatalExit(short code)
{
    glogn("FatalExit ", code);
    task_exit(cur_task, 0xFF);
}
void API FatalAppExit(WORD f, LPCSTR msg)
{
    (void)f;
    glogs("FatalAppExit: ", msg);
    task_exit(cur_task, 0xFF);
}

#pragma code_seg("krnl_TEXT", "CODE")
/* verworfene Bloecke wie Windows: GlobalAlloc/GlobalReAlloc mit Groesse 0
   und GMEM_MOVEABLE liefert einen Griff, dessen GlobalLock NULL ist, bis ihn
   GlobalReAlloc wieder fuellt (PROGMAN laedt seine Gruppen so nach) */
/* GMEM_DISCARDED / mit GMEM_DISCARDABLE angelegt (GlobalFlags meldet 0100h):
   Merker je Selektor neben dem Besitzer (main.c). Bis 30.12.2026 zwei Listen
   zu 16 Plaetzen, ein Programm mit mehr verwerfbaren Bloecken verlor sie */
#define OF_GONE 1
#define OF_ABLE 2
#define disc_at(h)      (own_fl(h) & OF_GONE)
#define dable_at(h)     (own_fl(h) & OF_ABLE)
#define disc_set(h, on)  own_flset(h, OF_GONE, on)
#define dable_set(h, on) own_flset(h, OF_ABLE, on)
/* Griff im Bereich der eigenen Segmente (Code, DGROUP): gehoert nie einem
   Programm. Die Freigabe eines ungueltigen Griffs nahm der Oberflaeche
   sonst ihr Datensegment weg (Setup von StarOffice 4.0); Windows gibt so
   einen Griff unveraendert zurueck */
extern WORD gui_ncs;
static const char __far k_badh[] = "Freigabe eines fremden Griffs abgelehnt: ";
int own_sel(WORD h)
{
    if (!h || h >> 3 > gui_ncs)
        return 0;
    glogfn(k_badh, h);
    return 1;
}
#pragma aux lar_r = 0x0F 0x02 0xC3 0x74 0x02 0x31 0xC0 \
    0x88 0xE3 0x80 0xE3 0x1A 0x80 0xFB 0x10 0x75 0x03 0x80 0xCC 0x0A \
    __parm [__bx] __value [__ax] __modify [__bx];
unsigned lar_r(unsigned sel);
WORD API GlobalFree(WORD h);
void own_free(BYTE o)
{
    WORD i;
    for (i = 0; i < ownt_n; i++)
        if (own_get(i << 3) == o) {
            WORD h = i << 3 | 7;
            if (lar_r(h) & 0x0800)      /* Code daraus gemacht (Calmira)  */
                fapi_call(NK_SEGCTL, SEG_TODATA, h, 0);
            GlobalFree(h);
            own_set(h, 0);
        }
}
/* Besitzer eines neuen Blocks: cs = Aufrufer. Ruft die GUI selbst, keiner */
static WORD own_new(WORD cs, WORD flags, WORD h)
{
    int m, i;
    if (!h || cur_task < 0 || gui_code(cs))
        return h;
    if (!(flags & 0x2000)) {
        own_set(h, (BYTE)(own_task() + 1));
        return h;
    }
    for (m = 0; m < NMOD; m++)          /* GMEM_SHARE: Modul des Aufrufers */
        for (i = 0; wm[m].used && wm[m].seg_sel && i < (int)wm[m].nseg; i++)
            if ((wm[m].seg[i].sel | 3) == (cs | 3)) {
                own_set(h, (BYTE)(OWN_MOD + m));
                return h;
            }
    return h;
}
#pragma aux get_cs2 = 0x8B 0x46 0x06 __value [__ax];    /* mov ax,[bp+6] */
unsigned get_cs2(void);         /* in __loadds-Exporten: CS des Aufrufers */
static WORD g_alloc(WORD cs, WORD flags, DWORD size);
WORD API GlobalAlloc(WORD flags, DWORD size) { return g_alloc(get_cs2(), flags, size); }
static WORD g_alloc(WORD cs, WORD flags, DWORD size)
{
    WORD s;
    if (size > 0x10000UL) {                     /* Kacheln (k16x.c)       */
        s = g_huge(size);
        if (!s)
            glogn("GlobalAlloc ueber 64 KB gescheitert, KB: ", (WORD)(size >> 10));
        return own_new(cs, flags, s);
    }
    if (size && size <= 0xFFE0UL)               /* wie Windows: 32 Byte */
        size = (size + 31) & ~31UL;
    s = seg_new(size ? (WORD)size : 1);          /* Kernel nullt immer */
    if (!s)
        glogn("GlobalAlloc gescheitert: ", (WORD)size);
    else {
        /* Merker eines frueheren Besitzers des Selektors loeschen (frei
           ueber FreeResource o. a. ohne GlobalFree): sonst lieferte
           GlobalLock fuer den neuen Block 0 (WordPerfect 6.0) */
        disc_set(s, !size && (flags & 0x02));   /* GMEM_MOVEABLE         */
        dable_set(s, (flags & 0x0102) == 0x0102);   /* MOVEABLE|DISCARDABLE */
    }
    return own_new(cs, flags, s);
}

WORD API GlobalReAlloc(WORD h, DWORD size, WORD flags)
{
    WORD rc, code, g, gone;
    if (flags & 0x80) {                         /* GMEM_MODIFY: nur Merker */
        dable_set(h, (flags & 0x0100) != 0);
        if ((flags & 0x2000) && own_get(h) && cur_task >= 0 && wt[cur_task].hmod)
            own_set(h, (BYTE)(OWN_MOD + wt[cur_task].hmod - HM1));
        return h;
    }
    if (h && !size && (flags & 0x02)) {         /* GlobalDiscard: nur ver- */
        if (disc_at(h))                         /* werfbare, sonst 0 und   */
            return h;                           /* unveraendert (R_KR2)    */
        if (!dable_at(h) && !(flags & 0x0100))
            return 0;
    }
    if (h && (size > 0x10000UL || g_hsize(h))) { /* grosser Block: neu    */
        BYTE o = own_get(h);
        h = g_hrealloc(h, size);
        if (h)
            own_set(h, o);
        return h;
    }
    if (!h) {
        glogn("GlobalReAlloc gescheitert, KB: ", (WORD)(size >> 10));
        return 0;
    }
    gone = !size && (flags & 0x02);             /* 0 + MOVEABLE: verwerfen */
    if (!size)
        size = 1;
    else if (size <= 0xFFE0UL)
        size = (size + 31) & ~31UL;
    /* Codesegmente wie Windows auch: der Lader selbstladender Module
       (OPTLOAD, CorelDRAW 5) holt sie per MyAlloc und vergroessert sie
       dann; der Kernel aendert nur Daten */
    code = (lar_r(h | 7) & 0x0800) != 0;
    if (code)
        g = xw_todata(h | 7);
    rc = fapi_call(NK_SEGCTL, SEG_REALLOC, h | 7, (WORD)size);
    if (code)
        fapi_call(NK_SEGCTL, SEG_TOCODE, h | 7, g);
    if (NK_FAILED(rc)) {
        glogn("GlobalReAlloc gescheitert: ", (WORD)size);
        return 0;
    }
    disc_set(h, gone);
    if (flags & 0x0100)
        dable_set(h, 1);
    return h;
}
WORD API GlobalFree(WORD h) { if (icon_is(h)) { DestroyIcon(h); return 0; } if (w16_on) ole_unloan(h); if (own_sel(h)) return h; disc_set(h, 0); dable_set(h, 0); if (!g_hfree(h)) seg_del(h & ~3u | 7); return 0; }
DWORD API GlobalLock(WORD h)
{
    /* Modul-Handle (IS_HMOD): die Moduldatenbank wie unter Windows, wo
       hModule ein globaler Block ist (MOVIE.DLL von Lotus 1-2-3 5.0) */
    if (IS_HMOD(h) && wm[h - HM1].used) {
        WORD s = w16_pmdb(h - HM1);
        return s ? MAKELONG(0, s) : 0;
    }
    return h && !disc_at(h) ? MAKELONG(0, h | 7) : 0;
}
BOOL API GlobalUnlock(WORD h) { (void)h; return 0; }
DWORD API GlobalSize(WORD h) { DWORD g = g_hsize(h); WORD l; return g ? g : h && !disc_at(h) && (l = lsl_(h | 7)) != 0 ? (DWORD)l + 1 : 0; }
DWORD API GlobalHandle(WORD sel) { return MAKELONG(sel, sel); }
WORD API GlobalFlags(WORD h)                    /* GMEM_DISCARDED/-ABLE  */
{
    return (disc_at(h) ? 0x4000 : 0) | (dable_at(h) ? 0x0100 : 0);
}
DWORD API GlobalCompact(DWORD n) { (void)n; return 0x100000UL; }
/* ---- grosse Bloecke (GlobalAlloc ueber 64 KB) ---------------------------- */
#define NHUGE 32
static WORD  __far hg_sel[NHUGE], __far hg_n;
static DWORD __far hg_size[NHUGE];

static int hg_at(WORD h)
{
    int i;
    if (!hg_n)                          /* laeuft bei jedem GlobalFree    */
        return -1;
    h = h | 7;
    for (i = 0; i < NHUGE; i++)
        if (hg_sel[i] && hg_sel[i] == h)
            return i;
    return -1;
}
WORD g_huge(DWORD size)
{
    int i;
    WORD s, n;
    if (size > 0xFF0000UL)                      /* bis 16 MB (Kernel: 255 Kacheln) */
        return 0;
    for (i = 0; i < NHUGE && hg_sel[i]; i++)
        ;
    if (i == NHUGE)
        return 0;
    if (size > 0x100000UL)                      /* wie Windows: ueber 1 MB */
        size = (size + 4095) & ~4095UL;         /* in 4-KB-Schritten       */
    n = (WORD)((size + 255) >> 8);
    s = fapi_call(NK_SEGCTL, SEG_HUGE, n, 0);
    if (NK_FAILED(s))
        return 0;
    own_set(s, 0);                              /* Merker frueherer Bloecke */
    own_flset(s, 0xFF, 0);
    hg_sel[i] = s | 7;
    hg_n++;
    hg_size[i] = size;
    return s;
}
/* 1 = war ein grosser Block */
int g_hfree(WORD h)
{
    int i = hg_at(h);
    WORD k, n;
    if (i < 0)
        return 0;
    n = (WORD)((hg_size[i] + 0xFFFFUL) >> 16);
    for (k = 0; k < n; k++)
        fapi_call(NK_FREESEG, hg_sel[i] + k * 8, 0, 0);
    hg_sel[i] = 0;
    hg_n--;
    return 1;
}
DWORD g_hsize(WORD h)
{
    int i = hg_at(h);
    return i < 0 ? 0 : hg_size[i];
}
/* neu anlegen und umkopieren (der Griff aendert sich - GlobalReAlloc
   liefert ihn zurueck) */
WORD g_hrealloc(WORD h, DWORD size)
{
    DWORD old = g_hsize(h), n;
    WORD nh, k;
    if (!old)
        old = (DWORD)lsl_(h | 7) + 1;
    nh = size > 0x10000UL ? g_huge(size) : GlobalAlloc(0, size);
    if (!nh)
        return 0;
    n = old < size ? old : size;
    for (k = 0; n; k++) {                       /* Kachel fuer Kachel     */
        WORD c = n > 0x8000UL ? 0x8000 : (WORD)n;
        WORD o = (k & 1) ? 0x8000 : 0;
        fmemcpy(MKFP((nh | 7) + (k >> 1) * 8, o), MKFP((h | 7) + (k >> 1) * 8, o), c);
        n -= c;
    }
    if (!g_hfree(h))
        GlobalFree(h);
    return nh;
}

/* GetFreeMemInfo: HIWORD = alle Seiten, LOWORD = freie (4 KB) */
DWORD API GetFreeMemInfo(void)
{
    static struct fapi_meminfo __far mi;
    WORD r = fapi_sel(FAPI_MEMINFO, SELOF((void FAR *)&mi), OFFOF((void FAR *)&mi),
                      sizeof(mi), 0);
    if (NK_FAILED(r))
        return 0xFFFFFFFFUL;
    return MAKELONG(mi.free_kb32 >> 2 > 0xFFFFUL ? 0xFFFF : (WORD)(mi.free_kb32 >> 2),
                    mi.total_kb32 >> 2 > 0xFFFFUL ? 0xFFFF : (WORD)(mi.total_kb32 >> 2));
}

/* ---- GetWinFlags / __WINFLAGS ------------------------------------------ */
/* Wie Windows 3.1 im erweiterten Modus (Entscheidung des Nutzers,
   12.12.2026 - AT-DOS hat Paging und Auslagerung wie WIN /3):
   WF_PMODE|WF_ENHANCED|WF_PAGING, dazu die echte CPU (WF_CPU286/386/486)
   und WF_80x87 nur mit Koprozessor (W3.1 /3 auf einem 486: 0C29h). Vorher
   fest 0413h (286, Standardmodus) - das Setup von Paint Shop Pro 3.11
   bricht dann mit "80386 erforderlich" ab, WordPerfect 6.0 verlangt den
   erweiterten Modus. */
static struct fapi_sysinfo __far wf_si; /* ueber fapi_sel                */
static WORD __far wf_val;

WORD win_flags(void)
{
    if (!wf_val) {
        wf_val = 0x0821;
        if (NK_FAILED(fapi_sel(FAPI_SYSINFO, SELOF((void FAR *)&wf_si),
                                 OFFOF((void FAR *)&wf_si), 1, 0)))  /* 1: ohne BIOS-Texte */
            wf_val |= 0x0402;
        else
            wf_val |= (wf_si.cpu >= 4 ? 0x0008 : wf_si.cpu == 3 ? 0x0004 : 0x0002)
                    | (wf_si.fpu ? 0x0400 : 0);
    }
    return wf_val;
}

/* GC_WINNT (WIN.INI [Compatibility], eigenes Bit): das Programm sieht
   WF_WINNT. Die Visual Workbench (Visual C++ 1.x, Vorgabe in ini.c)
   uebersetzt unter Windows ueber einen VxD (MMD.386), unter NT ueber
   WINTEE32.EXE mit Pipes. Den zweiten Weg gibt es hier (docs/WIN32S.md) */
DWORD API GetWinFlags(void) { return win_flags() | (w16_on && (app_compat(cur_task) & GC_WINNT) ? 0x4000 : 0); }

#pragma code_seg("krnl16_TEXT", "W16CODE")
/* wie Windows (Wine LockSegment16): -1 = Datensegment des Aufrufers */
WORD API LockSegment(WORD s) { WORD d = get_bp2(); return s == 0xFFFF ? d : s; }
void API UnlockSegment(WORD s) { (void)s; }
DWORD API GlobalWire(WORD h) { return GlobalLock(h); }
BOOL API GlobalUnWire(WORD h) { (void)h; return 1; }

static WORD la_impl(WORD ds, WORD flags, WORD n)
{
    WORD r = (flags & 0x02) ? lh_hnew(ds, n, flags & LMEM_ZEROINIT)   /* Griff */
                            : lh_fixed(ds, n, flags & LMEM_ZEROINIT);
    if (!r)
        glogn("LocalAlloc gescheitert: ", n);
    else if ((flags & 0x02) && (flags & LH_DISC))
        lh_hent(ds, r)[1] |= flags & LH_DISC;
    return r;
}
/* nur DS holen (get_bp2: vor BP darf der Export nichts sichern) */
WORD API LocalAlloc(WORD flags, WORD n) { return la_impl(get_bp2(), flags, n); }
WORD API LocalFree(WORD h)
{
    WORD ds = get_bp2();
    lh_free(ds, h);
    return 0;
}
#pragma code_seg("krnl_TEXT", "CODE")
/* Block h auf die Laenge total (samt Kopf) bringen, ohne ihn zu verschieben:
   kuerzen gibt den Rest frei, wachsen nimmt freien Platz dahinter dazu, am
   Ende der Halde waechst sie mit. So geht wie unter Windows auch ein Block
   ueber die Haelfte des Segments hinaus (R_KR2 "Halde.*") */
static BOOL raw_fit(WORD ds, WORD h, WORD total)
{
    struct lheap FAR *k = MKFP(ds, lh_of(ds));
    WORD p = h - 2, sz = *(WORD FAR *)MKFP(ds, p) & ~1u, nx;
    if (sz < total) {
again:
        while (p + sz < k->end) {
            nx = *(WORD FAR *)MKFP(ds, p + sz);
            if (nx & 1 || !nx)
                break;
            sz += nx;
        }
        if (sz < total && p + sz == k->end && lh_grow(ds, total - sz))
            goto again;
        *(WORD FAR *)MKFP(ds, p) = sz | 1;      /* bleibt sonst beim Block */
        if (sz < total)
            return 0;
    }
    if (sz - total >= 8) {
        *(WORD FAR *)MKFP(ds, p + total) = sz - total;
        *(WORD FAR *)MKFP(ds, p) = total | 1;
    }
    return 1;
}
static WORD raw_realloc(WORD ds, WORD h, WORD n, BOOL fest)
{
    WORD nh, old, k;
    if (!h)
        return fest ? lh_fixed(ds, n, 1) : lh_alloc(ds, n, 1);
    if (n > 0xFF00u || !lh_of(ds))
        return 0;
    old = raw_size(ds, h);
    k = (fest ? ((n + 3) & ~3u) + 4 : n + 2) + 3 & ~3u;    /* wie lh_fixed */
    if (raw_fit(ds, h, k < 4 ? 4 : k)) {
        nh = raw_size(ds, h);
        if (nh > old)
            fmemset(MKFP(ds, h + old), 0, nh - old);
        return h;
    }
    nh = fest ? lh_fixed(ds, n, 1) : lh_alloc(ds, n, 1);
    if (!nh)
        return 0;
    fmemcpy(MKFP(ds, nh), MKFP(ds, h), old);
    raw_free(ds, h);
    return nh;
}
/* Griff: Block verschieben, Griff bleibt; feste Stelle: neue Stelle */
WORD lh_realloc(WORD ds, WORD h, WORD n)
{
    WORD FAR *e = lh_hent(ds, h);
    WORD p;
    if (!e)
        return h & 3 ? 0 : raw_realloc(ds, h, n, 1);
    p = raw_realloc(ds, e[0], n, 0);
    if (!p)
        return 0;
    e = lh_hent(ds, h);                         /* Segment kann gewachsen sein */
    e[0] = p;
    e[1] &= ~LH_GONE;
    return h;
}
#pragma code_seg("krnl16_TEXT", "W16CODE")
#define LMEM_MOVEABLE 0x02
#define LMEM_MODIFY   0x80
static WORD lr_impl(WORD ds, WORD h, WORD n, WORD flags)
{
    WORD FAR *e;
    if ((flags & LMEM_MODIFY) || (!n && (flags & LMEM_MOVEABLE))) {
        e = lh_hent(ds, h);
        if (flags & LMEM_MODIFY) {
            if (e)
                e[1] = e[1] & ~LH_DISC | flags & LH_DISC;
            return h;
        }
        if (e) {                                /* LocalDiscard          */
            if (e[1] & 0xFF)
                return 0;                       /* gesperrt              */
            raw_free(ds, e[0]);
            e[0] = 0;
            e[1] |= LH_GONE;
            return h;
        }
    }
    return lh_realloc(ds, h, n);
}
WORD API LocalReAlloc(WORD h, WORD n, WORD flags)
{
    WORD ds = get_bp2();
    return lr_impl(ds, h, n, flags);
}
/* Griff-Aufrufe: op 0 Lock, 1 Unlock, 2 Handle, 3 Flags. Die Exporte
   holen nur DS (get_bp2 gilt nur ohne gesicherte SI/DI vor BP) und
   rufen dann diese Hilfe. */
static WORD lh_api(WORD ds, WORD h, int op)
{
    WORD FAR *e;
    WORD hs, t, i;
    if (op == 2) {
        hs = lh_of(ds);
        if (hs)
            for (t = ((struct lheap FAR *)MKFP(ds, hs))->ht; t;
                 t = *(WORD FAR *)MKFP(ds, t))
                for (i = 0; i < LH_NHE; i++) {
                    e = MKFP(ds, t + 2 + 4 * i);
                    if (e[1] != LH_FREE && e[0] == h && h)
                        return t + 2 + 4 * i;
                }
        return h;
    }
    e = lh_hent(ds, h);
    /* Excel sieht beim Bearbeiten in Word in die Halde von GDI
       (LoadLibrary, GlobalLock der Instanz, LocalLock des GDI-Griffs). Die
       gibt es hier nicht: DS ist irgendein kleines Segment, der Griff liegt
       dahinter - ungueltig, 0 wie Windows (sonst #GP, nur echte CPU und
       86Box pruefen die Grenze) */
    if (!e)
        return op == 0 && h <= lsl_(ds) ? h : 0;
    if (op == 0) {
        if (e[0] && (e[1] & 0xFF) < 0xFE)
            e[1]++;
        return e[0];
    }
    if (op == 1) {
        if (e[1] & 0xFF)
            e[1]--;
        return (e[1] & 0xFF) != 0;
    }
    return e[1];
}
WORD API LocalLock(WORD h)    { WORD ds = get_bp2(); return lh_api(ds, h, 0); }
BOOL API LocalUnlock(WORD h)  { WORD ds = get_bp2(); return lh_api(ds, h, 1); }
WORD API LocalSize(WORD h)    { WORD ds = get_bp2(); return lh_size(ds, h); }
WORD API LocalHandle(WORD p)  { WORD ds = get_bp2(); return lh_api(ds, p, 2); }
WORD API LocalFlags(WORD h)   { WORD ds = get_bp2(); return lh_api(ds, h, 3); }
/* groesster freie Block (nach Zusammenlegen) samt dem, was die Halde
   bis 64 KB noch wachsen kann - Write prueft damit beim Start. Ohne
   freien Griff geht die naechste Grifftabelle ab: LocalAlloc mit genau
   diesem Wert muss gelingen (Turbo Debugger fuer Windows, "Out of memory
   in _setargv0") */
static WORD lh_largest(WORD ds)
{
    WORD hs = lh_of(ds), p, sz, best = 0, last = 0, i, off = 2 + 4 + 4 * LH_NHE;
    struct lheap FAR *h;
    if (!hs)
        return 0;
    h = MKFP(ds, hs);
    for (p = h->start; p < h->end; p += sz) {
        sz = *(WORD FAR *)MKFP(ds, p) & ~1u;
        if (!sz)
            break;
        if (*(WORD FAR *)MKFP(ds, p) & 1) {
            last = 0;
            continue;
        }
        last += sz;
        if (last > best)
            best = last;
    }
    if (h->end < 0xFFF0u && 0xFFF0u - h->end + last > best)
        best = 0xFFF0u - h->end + last;
    for (p = h->ht; p; p = *(WORD FAR *)MKFP(ds, p))
        for (i = 0; i < LH_NHE; i++)
            if (*(WORD FAR *)MKFP(ds, p + 4 + 4 * i) == LH_FREE)
                off = 2;
    return best > off ? (best & ~3u) - off : 0;
}
WORD API LocalCompact(WORD n) { WORD ds = get_bp2(); (void)n; return lh_largest(ds); }
/* freie Bytes der lokalen Halde (k16x.c: LocalCountFree, GetHeapSpaces);
   *tot = Groesse der Halde */
WORD lh_free_bytes(WORD ds, WORD FAR *tot)
{
    WORD hs = lh_of(ds), p, sz, fr = 0;
    struct lheap FAR *h;
    *tot = 0;
    if (!hs)
        return 0;
    h = MKFP(ds, hs);
    *tot = h->end - h->start;
    for (p = h->start; p < h->end; p += sz) {
        sz = *(WORD FAR *)MKFP(ds, p) & ~1u;
        if (!sz)
            break;
        if (!(*(WORD FAR *)MKFP(ds, p) & 1))
            fr += sz;
    }
    return fr;
}
/* Griffe je Erweiterung der Grifftabelle: wir legen sie in festen
   Bloecken an (LH_NHE), der Wert wird nur gemerkt */
static WORD lh_delta = 32;
WORD API LocalHandleDelta(WORD d)
{
    if (d)
        lh_delta = d;
    return lh_delta;
}
BOOL API LocalInit(WORD seg, WORD start, WORD end)
{
    if (!seg)
        seg = get_bp2();
    if (!start) {
        /* wie Windows: start 0 = die letzten `end` Bytes des Segments (bei
           einer DLL also direkt hinter den statischen Daten - LibEntry ruft
           LocalInit(DS, 0, Haldengroesse)). Vorher lag die Halde ab 16 und
           ueberschrieb die Daten der DLL (Systemsteuerung, Laender) */
        WORD sz = (WORD)lsl_(seg);              /* Groesse - 1           */
        if (end && end <= sz - 16) {
            start = sz - end + 1;
            end = sz;
        } else {
            start = 16;
            end = sz;
        }
    }
    if (w16_trace) {
        glogn("LocalInit seg ", seg); glogn("  start ", start); glogn("  end ", end);
    }
    return lh_init(seg, start, end);
}

void API FreeProcInstance(DWORD fn) { (void)fn; }
/* wie Windows: die Umgebung der laufenden Task (PSP:2Ch) - vorher immer
   leer; das Setup von Office 4.3/Excel 5 sucht so SHARE.EXE im PATH */
DWORD API GetDOSEnvironment(void)
{
    static WORD envsel;
    if (cur_task >= 0 && wt[cur_task].env)
        return MAKELONG(0, wt[cur_task].env);
    if (!envsel && (envsel = seg_new(16)) != 0)
        fmemset(MKFP(envsel, 0), 0, 16);
    return MAKELONG(0, envsel);
}

short API lstrlen(LPCSTR s) { return s ? fstrlen(s) : 0; }
LPSTR API lstrcpy(LPSTR d, LPCSTR s)
{
    LPSTR r = d;
    while ((*d++ = *s++) != 0)
        ;
    return r;
}
LPSTR API lstrcat(LPSTR d, LPCSTR s)
{
    LPSTR r = d;
    while (*d)
        d++;
    while ((*d++ = *s++) != 0)
        ;
    return r;
}


#pragma code_seg("krnl_TEXT", "CODE")
/* ---- Dateien (KERNEL _lopen & Co., auch fuer INT 21h) ----------------
   NK_SEEK kennt nur die Stelle vom Anfang: Stelle und Groesse fuehrt
   die GUI je Handle selbst. */
char fbuf[264];                         /* auch cpl.c (Arbeitspuffer)   */
#define NFH 48
static struct { DWORD pos, size; } fh[NFH];
static struct fapi_dirent fd_e;

static int wm_rec(const char *p, const char FAR *n);
/* Platzhalter wie DOS (R_KRNL "Suche.*"): ein Muster ohne Punkt passt
   nur auf Namen ohne Endung ("*" wie "*."), "*." ebenso */
int wmatch(const char *p, const char FAR *n)
{
    const char *q;
    const char FAR *m;
    for (q = p; *q && *q != '.'; q++)
        ;
    if (!*q)
        for (m = n; *m; m++)
            if (*m == '.')
                return 0;
    return wm_rec(p, n);
}
static int wm_rec(const char *p, const char FAR *n)
{
    for (;;) {
        if (*p == '*') {
            p++;
            if (!*p)
                return 1;
            /* "*." wie DOS: nur Namen ohne Endung (WinVN) */
            if (*p == '.' && !p[1]) {
                for (; *n; n++)
                    if (*n == '.')
                        return 0;
                return 1;
            }
            while (*n) {
                if (wm_rec(p, n))
                    return 1;
                n++;
            }
            return wm_rec(p, n);
        }
        if (!*p)
            return !*n;
        if (*p == '.' && !*n && (p[1] == '*' || !p[1]))
            return p[1] != '*' || !p[2];
        if (*p != '?' && up(*p) != up(*n))
            return 0;
        if (!*n)
            return 0;
        p++, n++;
    }
}

/* Eintrag einer Datei (fbuf) ueber DosFindEntry suchen -> fd_e */
static BYTE f_nodir;                    /* f_ent: Verzeichnis fehlt      */
static unsigned long fr_dir;
/* Erster Eintrag von dir fehlt: gibt es das Verzeichnis nicht (1)? Jedes
   hat "." - nur der Stamm darf leer sein. Mit Fehler 3 statt 2 speicherte
   Word nichts auf eine leere Diskette, ohne Meldung (28.12.2026) */
static int no_dir(char *dir)
{
    char *p = dir[0] && dir[1] == ':' ? dir + 2 : dir;
    if (*p == '\\')
        p++;
    if (*p)
        return 1;
    return NK_FAILED(DosFreeSpace(p > dir + 1 ? up(dir[0]) - 'A' : DosQCurDisk(), &fr_dir));
}
static char fe_dir[sizeof(fbuf)];       /* auch pf_err, f_replace        */
static int f_ent(void)
{
    char *dir = fe_dir;
    char *b = fbuf, *ls = 0;
    WORD i, x;
    for (; *b; b++) {
        if (*b == '/')                  /* gilt DOS wie \: InterBase ISQL    */
            *b = '\\';                  /* fragt "C:\TEMP/isql_AA.AAA"       */
        if (*b == '\\' || *b == ':')
            ls = b;
    }
    if (ls) {
        i = (WORD)(ls - fbuf) + 1;
        fmemcpy(dir, fbuf, i);
        dir[i] = 0;
        if (*ls == '\\' && i > 1 && dir[i - 2] != ':')
            dir[i - 1] = 0;
        b = ls + 1;
    } else {
        dir[0] = 0;
        b = fbuf;
    }
    for (i = 0; ; i++) {
        x = fapi_call(NK_FINDENTRY, (WORD)&fd_e, i, dir[0] ? (WORD)dir : 0);
        if (NK_FAILED(x)) {
            f_nodir = i == 0 && no_dir(dir);
            return 0;
        }
        if (wmatch(b, fd_e.name))
            return 1;
    }
}
static DWORD f_size(void) { return f_ent() ? fd_e.size : 0; }

/* Pfad je Handle (voller Pfad fuer das Zweitoeffnen und die Sperren),
   eigenes Segment: je Platz 128 Byte Pfad, Task + 1, Merker "eigene Stelle"
   (Zweitoeffnen, f_reopen), Zugriffsart (INT 21h 3Dh AL: Bits 0-1 Zugriff,
   4-6 Freigabe), Nummer des Oeffnens (Wort): Kopien per 45h/46h haben
   dieselbe und teilen sich die Stelle wie unter DOS (gleicher SFT-Eintrag),
   ein Zweitoeffnen hat eine eigene. Bis 30.12.2026 stand der Name da, wie
   ihn das Programm angab (80 Zeichen): nach einem Verzeichniswechsel traf
   57h eine andere Datei; Datum und Attribut fuehrt jetzt der Kernel je
   Handle (NK_FHINFO) */
#define HP_PL 128
#define HP_TASK 128
#define HP_OWNPOS 129
#define HP_MODE 130
#define HP_RO 0x80                      /* Kopie, durch die nur gelesen wird */
#define HP_DUP 131                      /* es gibt Kopien (45h/46h)      */
#define HP_ID 132
#define HP_GUI 134                      /* haelt die GUI selbst (f_own) */
#define HP_SZ 136
static WORD hp_sel, hp_id;
#define HP(h) ((BYTE FAR *)MKFP(hp_sel, (h) * HP_SZ))
static char __far hp_f[HP_PL];          /* fbuf als voller Pfad          */
static void hp_full(void) { full_path(fbuf, hp_f, HP_PL); }
static void hp_note(WORD h, WORD mode)
{
    if (h >= NFH)
        return;
    if (!hp_sel && (hp_sel = seg_new(NFH * HP_SZ)) == 0)
        return;
    full_path(fbuf, (LPSTR)HP(h), HP_PL);
    HP(h)[HP_TASK] = (BYTE)(own_task() + 1);
    HP(h)[HP_OWNPOS] = HP(h)[HP_DUP] = HP(h)[HP_GUI] = 0;
    *(WORD FAR *)(HP(h) + HP_ID) = ++hp_id;
    HP(h)[HP_MODE] = (BYTE)(mode & 0x73);
}
/* Datum, Zeit, Attribut des Handles h (wie DosQ/SetFileInfo) -> 1 ok */
static struct fapi_fhinfo fhi;
static int f_info(WORD h, WORD set) { return !NK_FAILED(fapi_call(NK_FHINFO, h, (WORD)&fhi, set)); }
/* Darf eine von einem Win16-Programm offene Datei (Zugriffsart a) mit b
   ein zweites Mal geoeffnet werden? Wie SHARE (R_SHR): lesend neben einem
   Schreibenden, wenn der Leser alles erlaubt (40h) und der andere das
   Lesen (20h, 40h). Excel 5 oeffnet so eine Mappe, die in einem zweiten
   Excel offen ist, schreibgeschuetzt (24.12.2026) */
static int sh_read(BYTE a, WORD b)
{
    return (b & 0x73) == 0x40 && ((a & 0x70) == 0x20 || (a & 0x70) == 0x40);
}
/* Beide schreibend und beide erlauben alles (42h neben 42h, R_SHR): die
   OLE-2-DLLs von Microsoft oeffnen die Hilfsdatei eines eingebetteten
   Objekts so im Serverprogramm noch einmal - ohne das meldete Word nach
   dem Office-Setup "Server-Anwendungsprogramm ... nicht gefunden" */
static int sh_both(BYTE a, WORD b)
{
    return (b & 0x73) == 0x42 && (a & (0x73 | HP_RO)) == 0x42;
}
/* von einem Win16-Programm mit Freigabemodus offen? (Name in fbuf) */
static int sh_held(void)
{
    WORD k;
    hp_full();
    for (k = 0; hp_sel && k < NFH; k++)
        if (HP(k)[HP_TASK] && (HP(k)[HP_MODE] & 0x70) && !fstricmp((LPCSTR)HP(k), hp_f))
            return 1;
    return 0;
}

/* Zweites Oeffnen einer Datei, die derselbe Task noch offen hat: unter
   DOS (Kompatibilitaetsmodus, gleicher PSP) und Windows geht das, der
   Kernel lehnt es ab, solange sie zum Schreiben offen ist. CorelDRAW 5
   legt so beim Start CUSTOM\TEMP.ACT an, laesst sie offen und oeffnet sie
   gleich noch einmal ("Invalid Custom Directory specified in
   corelapp.ini"). Daher eine Kopie des Handles mit eigener Stelle: vor
   jedem Lesen/Schreiben setzt f_rw sie (HP_OWNPOS, auch beim Original). */
static unsigned long f_sp;              /* NK_SEEK (f_open, f_seek)   */
/* Stelle und Groesse von h auch fuer seine Kopien (45h/46h) */
static void fh_dup(WORD h)
{
    WORD k;
    if (!hp_sel || !HP(h)[HP_DUP])
        return;
    for (k = 0; k < NFH; k++)
        if (k != h && HP(k)[HP_TASK] && HP(k)[HP_DUP] &&     /* hp_id laeuft um */
            *(WORD FAR *)(HP(k) + HP_ID) == *(WORD FAR *)(HP(h) + HP_ID))
            fh[k] = fh[h];
}
static WORD f_reopen(WORD mode)
{
    WORD k, h;
    hp_full();
    if (!hp_sel || fstrlen(hp_f) >= HP_PL - 1)
        return NK_E_INUSE;
    for (k = 0; k < NFH; k++)
        if (((mode & 0x70) ? HP(k)[HP_TASK] && (sh_read(HP(k)[HP_MODE], mode) || sh_both(HP(k)[HP_MODE], mode))
                           : HP(k)[HP_TASK] == (BYTE)(own_task() + 1)) &&
            !fstricmp((LPCSTR)HP(k), hp_f)) {
            h = DosDup(k);
            if (NK_FAILED(h) || h >= NFH) {
                if (!NK_FAILED(h))
                    DosClose(h);
                continue;
            }
            fh[h].pos = 0;
            fh[h].size = fh[k].size;
            fmemcpy(HP(h), HP(k), HP_SZ);
            HP(h)[HP_DUP] = HP(h)[HP_GUI] = 0;
            *(WORD FAR *)(HP(h) + HP_ID) = ++hp_id;
            for (k = 0; k < NFH; k++)   /* auch die Kopien des Originals */
                if (HP(k)[HP_TASK] && !fstricmp((LPCSTR)HP(k), (LPCSTR)HP(h)))
                    HP(k)[HP_OWNPOS] = 1;
            if (mode & 0x70) {
                HP(h)[HP_TASK] = (BYTE)(own_task() + 1);
                HP(h)[HP_MODE] = (BYTE)(mode & 0x73) | ((mode & 3) ? 0 : HP_RO);
            }
            return h;
        }
    return NK_E_INUSE;
}
static WORD f_create(LPCSTR name, WORD attr);
static WORD derr(WORD f);
static WORD __far del_gen;              /* zaehlt Loeschen (find)       */
static WORD f_open(LPCSTR name, WORD mode)
{
    WORD h;
    cd_sync();
    if (mode & 3)
        rh_drop();
    fstrncpy(fbuf, name, sizeof(fbuf));
    h = (mode & 3) ? fapi_call(NK_OPEN, (WORD)fbuf, OPEN_RW, 0)
                   : fapi_call(NK_OPEN, (WORD)fbuf, 0, 0);
    if (h == NK_E_INUSE && (!(mode & 0x70) || (mode & 0x71) == 0x40))
        return f_reopen(mode);
    if (!NK_FAILED(h) && h < NFH) {
                                        /* Groesse: hinter das Ende setzen,
                                           NK_SEEK gibt die echte Stelle
                                           zurueck (vorher f_size: das ganze
                                           Verzeichnis Eintrag fuer Eintrag
                                           ueber DosFindEntry - mit 4 MB
                                           ohne Plattencache Tausende
                                           Lesezugriffe je Oeffnen) */
        f_sp = 0xFFFFFFFFUL;
        if (NK_FAILED(fapi_call(NK_SEEK, h, (WORD)&f_sp, 0)))
            f_sp = f_size();
        fh[h].size = f_sp;
        f_sp = 0;
        fapi_call(NK_SEEK, h, (WORD)&f_sp, 0);
        fh[h].pos = 0;
        hp_note(h, mode);
    }
    return h;
}
/* fuer stg.c: oeffnen (how = 1: anlegen), Fehler als DOS-Nummer (32 =
   Freigabe) */
WORD f_share(LPCSTR name, WORD mode, WORD how, WORD FAR *e)
{
    WORD h = how ? f_create(name, 0) : f_open(name, mode);
    *e = 0;
    if (NK_FAILED(h)) {
        *e = h == NK_E_INUSE ? 32 : derr(h);
        return 0xFFFF;
    }
    if (how && hp_sel && h < NFH)
        HP(h)[HP_MODE] = (BYTE)mode;
    return h;
}
/* Lange Dateinamen aus den Dateidialogen (commdlg.c, 6.8/5.8): das
   Programm kennt nur den Kurzpfad. Legt es ihn an (oder benennt seine
   Zwischendatei so) und gibt es die Datei nicht, bekommt sie den langen
   Namen. Das gilt auf jedem Dateisystem, solange der Eintrag nicht
   verdraengt ist (Tunneling im Kernel: nur FAT, 15 s). */
#define NLN 4
static struct { char s[128]; char l[FAPI_PATHLEN]; } __far ln_t[NLN];
static BYTE ln_next;                    /* 0 = Tabelle leer, sonst Zahl  */
void f_lnote(LPCSTR s, LPCSTR l)
{
    WORD i;
    if (fstrlen(s) >= sizeof(ln_t[0].s))
        return;
    for (i = 0; i < NLN && fstricmp(ln_t[i].s, s); i++)
        ;
    if (i == NLN) {
        i = ln_next % NLN;
        ln_next = (BYTE)(i + 1);
    }
    fstrncpy(ln_t[i].s, s, sizeof(ln_t[0].s));
    fstrncpy(ln_t[i].l, l, FAPI_PATHLEN);
}
/* Name fuer eine neue Datei p (naher Puffer): langer Name nach fbuf und 1 */
static int ln_new(char *p)
{
    static char __far f[FAPI_PATHLEN];
    WORD i, h;
    if (!ln_next)
        return 0;
    full_path(p, f, sizeof(f));
    for (i = 0; i < NLN; i++)
        if (ln_t[i].s[0] && !fstricmp(ln_t[i].s, f)) {
            h = DosOpen(p);
            if (!NK_FAILED(h))
                DosClose(h);
            if (!NK_FAILED(h) || h == NK_E_INUSE)
                return 0;                       /* gibt es schon         */
            fstrncpy(fbuf, ln_t[i].l, sizeof(fbuf));
            return 1;
        }
    return 0;
}
/* attr: wie CX bei INT 21h 3Ch (1 schreibgeschuetzt, 2 versteckt, 4 System) */
static WORD f_create(LPCSTR name, WORD attr)
{
    WORD h, l;
    static char __far kurz[FAPI_PATHLEN];
    cd_sync();
    fstrncpy(fbuf, name, sizeof(fbuf));
    rh_drop();
    if (ln_next)
        fstrncpy(kurz, fbuf, sizeof(kurz));
    l = ln_new(fbuf);
    h = fapi_call(NK_CREATE, (WORD)fbuf, 0, 0);
    if (l)
        fstrncpy(fbuf, kurz, sizeof(fbuf));     /* hp_note: Kurzname     */
    if (!NK_FAILED(h) && h < NFH) {
        fh[h].pos = fh[h].size = 0;
        hp_note(h, 2);
        if (attr & 7) {
            fhi.mask = 1;
            fhi.attr = attr & 7 | 0x20;
            f_info(h, 1);
        }
    }
    return h;
}
static WORD __far f_e;                  /* Fehler des letzten f_rw       */
static WORD f_rw(WORD fn, WORD h, void FAR *p, WORD n)
{
    WORD got = 0, k, r;
    f_e = NK_E_DENIED;
    if (fn == NK_WRITE && hp_sel && h < NFH && HP(h)[HP_TASK] && (HP(h)[HP_MODE] & HP_RO))
        return 0xFFFF;                          /* nur zum Lesen offen   */
    if (!n && fn == NK_WRITE && h < NFH) {    /* wie DOS: 0 Byte schreiben */
        static unsigned long ns;                /* = Groesse auf die Stelle */
        ns = fh[h].pos;                         /* (Word 6: Hilfsdatei)    */
        if (NK_FAILED(fapi_call(NK_NEWSIZE, h, (WORD)&ns, 0)))
            return 0xFFFF;
        fh[h].size = ns;
        fh_dup(h);
        return 0;
    }
    if (hp_sel && h < NFH && HP(h)[HP_OWNPOS]) {
        f_sp = fh[h].pos;
        if (!NK_FAILED(fapi_call(NK_SEEK, h, (WORD)&f_sp, 0)) && f_sp < fh[h].pos)
            fh[h].size = f_sp;          /* das andere Handle hat gekuerzt */
    }
    if (fn == NK_WRITE && h < NFH && fh[h].pos > fh[h].size) {
        f_sp = 0;                               /* hinter dem Ende: wie DOS */
        fapi_call(NK_SEEK, h, (WORD)&f_sp, 2);  /* Datei erst verlaengern, */
        if (fh[h].pos > f_sp) {                 /* NK_SEEK bleibt am Ende  */
            f_sp = fh[h].pos;                   /* stehen (6.8)            */
            if (NK_FAILED(fapi_call(NK_NEWSIZE, h, (WORD)&f_sp, 0)))
                return 0;
        }
        f_sp = fh[h].pos;
        fapi_call(NK_SEEK, h, (WORD)&f_sp, 0);
    }
    while (n) {
        k = n > 0x7000 ? 0x7000 : n;
        r = fapi_sel(fn, SELOF(p), h, OFFOF(p) + got, k);
        if (NK_FAILED(r)) {
            if (!got) {
                f_e = r;
                return 0xFFFF;
            }
            break;                              /* Stelle unten nachfuehren */
        }
        got += r;
        n -= r;
        if (r < k)
            break;
        if (k >= 512)
            gdi_ptrpoll();
    }
    if (h < NFH) {
        fh[h].pos += got;
        if (fh[h].pos > fh[h].size)
            fh[h].size = fh[h].pos;
        fh_dup(h);
    }
    return got;
}
static DWORD f_seek(WORD h, DWORD pos, WORD how)
{
    if (h >= NFH)
        return 0xFFFFFFFFUL;
    if (how == 2 && hp_sel && HP(h)[HP_OWNPOS]) {
        f_sp = 0xFFFFFFFFUL;            /* die andere Kopie kann sie   */
        if (!NK_FAILED(fapi_call(NK_SEEK, h, (WORD)&f_sp, 0)))
            fh[h].size = f_sp;          /* veraendert haben            */
    }
    if (how == 1)
        pos += fh[h].pos;
    else if (how == 2)
        pos += fh[h].size;
    f_sp = pos;
    if (NK_FAILED(fapi_call(NK_SEEK, h, (WORD)&f_sp, 0)))
        return 0xFFFFFFFFUL;
    fh[h].pos = pos;
    fh_dup(h);
    return pos;
}

/* _lopen, _lcreat und OpenFile bekommen Namen in ANSI (INT 21h: OEM).
   Aufrufe aus der GUI selbst geben OEM-Pfade weiter - geht der umgesetzte
   Name nicht, gilt daher der Name, wie er ist. 1 = umgesetzt in fbuf */
static int a2o_name(LPCSTR n)
{
    WORD i, u = 0;
    for (i = 0; n[i] && i < sizeof(fbuf) - 1; i++) {
        if ((BYTE)n[i] >= 0x80)
            u = 1;
        fbuf[i] = ansi2oem(n[i]);
    }
    fbuf[i] = 0;
    return u;
}
/* ES bleibt bei diesen Funktionen erhalten wie unter Windows (dort liegt nur
   ein INT 21h darunter). Der Entpacker im Setup von Lotus 1-2-3 5.0 fuellt
   nach _lwrite sein Fenster ueber ES weiter; seit f_rw die Handletabelle
   (hp_sel) anfasst, landeten die ersten Bytes dort statt im Fenster, die
   Dateien waren beschaedigt und das Setup stuerzte ab (27.12.2026). Ein
   #pragma aux mit modify wirkt bei __pascal __loadds nicht. */
extern WORD es_get(void);
#pragma aux es_get = "mov ax,es" value [ax] modify exact [ax];
extern void es_set(WORD);
/* Selektor inzwischen freigegeben (GlobalFree davor): 0 statt #GP */
#pragma aux es_set = "verr ax" "jz L1" "xor ax,ax" "L1: mov es,ax" parm [ax] modify exact [ax];
WORD API _lopen(LPCSTR name, WORD mode)
{
    WORD h, es = es_get();
    if (!a2o_name(name) || NK_FAILED(h = f_open(fbuf, mode)))
        h = f_open(name, mode);
    es_set(es);
    return NK_FAILED(h) ? 0xFFFF : h;
}
WORD API _lcreat(LPCSTR name, WORD attr)
{
    WORD h, es = es_get();
    if (!a2o_name(name) || NK_FAILED(h = f_create(fbuf, attr)))
        h = f_create(name, attr);
    es_set(es);
    return NK_FAILED(h) ? 0xFFFF : h;
}
/* Bereichssperren (INT 21h 5Ch) zwischen zwei Handles derselben Datei wie
   SHARE: 33, wenn ein anderes Handle dort sperrt. Der Kernel sperrt lokal
   nichts, und eine Kopie (f_reopen) ist fuer ihn dasselbe Handle. Die
   OLE-2-DLLs von Microsoft handeln so die Freigabe ihrer Verbunddateien
   aus; ohne den Konflikt haelt Word 6 die eigene NORMAL.DOT fuer frei. */
struct lkent { WORD h; DWORD o, n; };   /* h = Handle + 1                */
/* waechst nach Bedarf in Stuecken bis LKMAX: Access 2.0 haelt
   beim Laden seiner Add-Ins mehr als 32 Sperren (Office traegt dafuer
   SHARE /L:500 ein), mit fester Tabelle meldete es "Anzahl der
   MS-DOS-Dateisperrungen ueberschritten" (30.12.2026) */
#define LKSTEP 64
#define LKMAX  2048                     /* viermal so viel wie Office    */
static WORD __far lk_sel, __far lk_cap, __far lk_n;     /* lk_n: belegt bis */
#define LK(i) ((struct lkent FAR *)MKFP(lk_sel, (i) * sizeof(struct lkent)))
static int lk_grow(void)
{
    WORD n = lk_cap + LKSTEP;
    if (n > LKMAX)
        return 0;
    if (!lk_sel) {
        if (!(lk_sel = seg_new(n * sizeof(struct lkent))))
            return 0;
    } else if (NK_FAILED(fapi_call(NK_SEGCTL, SEG_REALLOC, lk_sel, n * sizeof(struct lkent))))
        return 0;
    lk_cap = n;
    return 1;
}
/* sperren -> 0, 33 = dort sperrt ein anderes Handle, 36 = Tabelle voll wie
   SHARE (bis 29.12.2026 hiess es dann "gesperrt", ohne dass es galt) */
static int lk_set(WORD h, DWORD o, DWORD n)
{
    WORD i, j, f = 0xFFFF;
    struct lkent FAR *l;
    if (!hp_sel || h >= NFH || !n)
        return 0;
    for (i = 0; i < lk_n; i++) {
        l = LK(i);
        if (!(j = l->h)) {
            f = i;
            continue;
        }
        j--;
        if (j != h && HP(j)[HP_TASK] && (o >= l->o ? o - l->o < l->n : l->o - o < n) &&
            !fstricmp((LPCSTR)HP(j), (LPCSTR)HP(h)))
            return 33;
    }
    if (f == 0xFFFF) {
        if (lk_n == lk_cap && !lk_grow())
            return 36;
        f = lk_n++;
    }
    l = LK(f);
    l->h = h + 1;
    l->o = o;
    l->n = n;
    return 0;
}
/* freigeben; n = 0: alles des Handles (Schliessen) */
static void lk_del(WORD h, DWORD o, DWORD n)
{
    WORD i;
    struct lkent FAR *l;
    for (i = 0; i < lk_n; i++) {
        l = LK(i);
        if (l->h == h + 1 && (!n || (l->o == o && l->n == n))) {
            l->h = 0;
            if (n)
                break;
        }
    }
    while (lk_n && !LK(lk_n - 1)->h)    /* Suche kurz halten             */
        lk_n--;
}
static WORD h_close(WORD h)              /* -> 0, 1Dh: Daten verloren     */
{
    WORD r = DosClose(h);
    lk_del(h, 0, 0);
    if (hp_sel && h < NFH)
        HP(h)[HP_TASK] = 0;
    return r == NK_E_WRITE ? 0x1D : 0;
}
/* Programm t ist zu Ende: was es offen liess, schliessen wie DOS bei INT 21h
   4Ch (R_FIL FILE.Ende). Sonst blieb die Datei belegt und gesperrt, und ein
   spaeteres Programm auf demselben Platz erbte die Handles (29.12.2026) */
static void h_task_end(int t)
{
    WORD h;
    for (h = 0; hp_sel && h < NFH; h++)
        if (HP(h)[HP_TASK] == (BYTE)(t + 1)) {
            if (HP(h)[HP_GUI])          /* haelt die GUI selbst (f_own)  */
                continue;
            h_close(h);
        }
}
/* Darf die laufende Task h schliessen? Unter Windows hat jede ihre eigene
   Handletabelle, hier teilen sich alle die der GUI. Startprogramme schliessen
   beim Ende blind 2 bis 19 (Setup von Borland C++ 4.5) - das traf die
   Ressourcendatei eines anderen Programms, die der Lader offen hielt. */
static int h_mine(WORD h)
{
    BYTE t;
    if (h >= NFH)
        return 1;
    if (!hp_sel || !(t = HP(h)[HP_TASK]) || HP(h)[HP_GUI])  /* der GUI   */
        return 0;
    return cur_task < 0 || t == (BYTE)(own_task() + 1) || !wt[t - 1].used;
}
/* Die GUI selbst schliesst ueber f_shut, ohne diese Pruefung. Was sie
   offen haelt (Schriftdatei, Spooldatei, Klang, Verbunddatei), kennzeichnet
   sie mit f_own: geoeffnet hat sie es oft waehrend eines Programms, dessen
   blindes Schliessen es sonst traefe (Borland C++ 4.52: der Schriftdatei
   fehlten danach Zeichen, Dialoge wurden halb so breit) */
WORD API f_own(WORD h)
{
    if (hp_sel && h < NFH)
        HP(h)[HP_GUI] = 1;
    return h;
}
WORD API f_shut(WORD h)
{
    return h_close(h);
}
WORD API _lclose(WORD h)
{
    WORD r = 0xFFFF, es = es_get();
    if (h_mine(h) && !h_close(h))
        r = 0;
    es_set(es);
    return r;
}
/* DX = Offset des Puffers wie unter Windows (dort bleibt es vom INT 21h
   stehen): der Linker in Borland C++ 3.1 rechnet damit sein Pufferende aus */
/* Liegt hinter dem Selektor noch eine Kachel desselben grossen Blocks? */
static int g_more(WORD sel)
{
    int i;
    sel |= 7;
    for (i = 0; hg_n && i < NHUGE; i++)
        if (hg_sel[i] && sel >= hg_sel[i] &&
            sel < hg_sel[i] + (WORD)((hg_size[i] - 1) >> 16) * 8)
            return 1;
    return 0;
}
/* Lesen und Schreiben ueber die 64-KB-Grenze eines grossen Blocks: unter
   Windows reicht der erste Selektor ueber den ganzen Block, _lread und
   INT 21h 3Fh/40h laufen durch (R_KRNL "File.64K"). Visual Basic 4.0 liest
   so Ressourcendateien und meldete sonst "Too many files" */
static WORD f_rwx(WORD fn, WORD h, void FAR *p, WORD n)
{
    WORD k = (WORD)(0 - OFFOF(p)), a, b;
    if (!k || n <= k || !g_more(SELOF(p)))
        return f_rw(fn, h, p, n);
    a = f_rw(fn, h, p, k);
    if (a != k)
        return a;
    b = f_rw(fn, h, MKFP(SELOF(p) + 8, 0), n - k);
    return b == 0xFFFF ? a : a + b;
}
static WORD l_rw(WORD fn, WORD h, void FAR *p, WORD n)
{
    WORD r, es = es_get();
    r = f_rwx(fn, h, p, n);
    es_set(es);
    return r;
}
DWORD API _lread(WORD h, LPVOID p, WORD n) { return MAKELONG(l_rw(NK_READ, h, p, n), OFFOF(p)); }
DWORD API _lwrite(WORD h, LPCSTR p, WORD n) { return MAKELONG(l_rw(NK_WRITE, h, (void FAR *)p, n), OFFOF(p)); }
DWORD API _llseek(WORD h, DWORD pos, short how)
{
    WORD es = es_get();
    pos = f_seek(h, pos, how);
    es_set(es);
    return pos;
}

/* voller Pfad wie Windows (OFSTRUCT.szPathName) */
static WORD derr(WORD f);
/* Datei loeschen, Verzeichnis anlegen fuer print.c (Spooler). Die Meldung
   ueber die Aenderung (FileCDR) hoeren nur Win16-Programme */
void fsc(WORD op, LPCSTR path);
void f_unlink(LPCSTR p)
{
    fstrncpy(fbuf, p, sizeof(fbuf));
    rh_drop();
    if (!NK_FAILED(DosDelete(fbuf)) && w16_on)
        fsc(0x4100, fbuf);
}
/* Datei von an die Stelle von nach setzen (reg.c) -> 1 ok */
int f_replace(LPCSTR von, LPCSTR nach)
{
    char *n = fe_dir;
    fstrncpy(fbuf, von, sizeof(fbuf));
    fstrncpy(n, nach, sizeof(fe_dir));
    rh_drop();
    DosDelete(n);
    return !NK_FAILED(DosMove(fbuf, n));
}
void f_mkdir(LPCSTR p)
{
    fstrncpy(fbuf, p, sizeof(fbuf));
    if (!NK_FAILED(DosMkDir(fbuf)) && w16_on)
        fsc(0x3900, fbuf);
}
/* "." und ".." in X:\... aufloesen wie Windows (R_KR2 "OpenFile.Punkt*");
   ein \ am Ende bleibt */
static void path_dots(LPSTR p)
{
    WORD r = 3, w = 3, e, cut = 0;
    if (!p[0] || p[1] != ':' || p[2] != '\\')
        return;
    while (p[r]) {
        for (e = r; p[e] && p[e] != '\\'; e++)
            ;
        cut = 0;
        if (e == r + 1 && p[r] == '.')
            cut = 1;
        else if (e == r + 2 && p[r] == '.' && p[r + 1] == '.') {
            cut = 1;
            if (w > 3)
                for (w--; w > 3 && p[w - 1] != '\\'; w--)
                    ;
        } else if (e > r)
            while (r <= e && p[r])
                p[w++] = p[r++];
        r = p[e] ? e + 1 : e;
    }
    if (cut && w > 3 && p[w - 1] == '\\')
        w--;
    p[w] = 0;
}
void full_path(LPCSTR n, LPSTR out, WORD max)
{
    WORD k = 0;
    if (n[0] && n[1] == ':' && (n[2] == '\\' || n[2] == '/')) {
        fstrncpy(out, n, max);
    } else {
        cd_sync();
        if (n[0] && n[1] == ':') {
            if (NK_FAILED(DosQCurDirD(up(n[0]) - 'A', of_cur))) {
                of_cur[0] = up(n[0]); of_cur[1] = ':'; of_cur[2] = '\\'; of_cur[3] = 0;
            }
            n += 2;
        } else
            DosQCurDir(of_cur);
        if (n[0] == '\\' || n[0] == '/')
            of_cur[2] = 0;
        fstrncpy(out, of_cur, max);
        k = fstrlen(out);
        if (n[0] && of_cur[2] && k > 3 && k < max - 1) {
            out[k++] = '\\';
            out[k] = 0;
        }
        fstrncpy(out + k, n, max - k);
    }
    for (k = 0; out[k]; k++)
        out[k] = out[k] == '/' ? '\\' : up(out[k]);
    path_dots(out);
}

static void mod_base(LPCSTR p, char *buf, short n);
/* Endung eines Moduls: DRV, DLL, EXE */
static int ext_mod(LPCSTR x)
{
    char a = up(x[0]), b = up(x[1]), c = up(x[2]);
    if (x[3])
        return 0;
    return (a == 'D' && b == 'R' && c == 'V') || (a == 'D' && b == 'L' && c == 'L') ||
           (a == 'E' && b == 'X' && c == 'E');
}
WORD API GetSystemDirectory(LPSTR buf, WORD n);
/* Eingebaute Module (COMMDLG, DDEML, ATPCL ...) gibt es nicht als Datei.
   OpenFile(OF_EXIST) meldet sie wie Windows im Systemverzeichnis; damit
   die anderen Wege zur Datei dazu passen, sehen auch INT 21h 4Eh und
   4300h dort einen Eintrag (bmod_sys). Name: Modulname mit .DRV/.DLL/
   .EXE (oder ohne Endung, nur OpenFile), nicht die OLE-Module. */
static int bmod_name(LPCSTR name, int noext)
{
    LPCSTR q, x = 0;
    for (q = name; *q; q++)
        if (*q == '\\' || *q == '/' || *q == ':')
            x = 0;
        else if (*q == '.')
            x = q + 1;
    mod_base(name, fbuf, 16);
    return w16_on && exp_builtin(fbuf) && !exp_olemod(fbuf) &&
           (x && *x ? ext_mod(x) : noext);
}
/* voller Pfad im Systemverzeichnis und Name eines eingebauten Moduls?
   bare: Name ohne Pfad gilt wie bei OpenFile (Suche, VER), sonst wie
   bei DOS relativ zum aktuellen Verzeichnis. Gemessen am Office-4.2c-Setup: es fand COMMDLG.DLL per OpenFile, die
   Suche (4Eh) danach scheiterte, und die Kostenrechnung nahm Muell als
   Groesse der vorhandenen Datei ("Erforderlich"/"Verfuegbar" um
   Gigabyte falsch, docs/GUI-WIN16.md) */
static char __far bm_p[128], __far bm_s[100];
int bmod_sys(LPCSTR name, int bare)
{
    WORD l, i;
    LPCSTR q;
    for (q = name; *q && *q != '\\' && *q != '/' && *q != ':'; q++)
        ;
    if (!*q && bare)                            /* ohne Pfad: wie OpenFile */
        return bmod_name(name, 0);
    full_path(name, bm_p, sizeof(bm_p));
    l = GetSystemDirectory(bm_s, sizeof(bm_s));
    if (!l || l >= fstrlen(bm_p) || bm_p[l] != '\\')
        return 0;
    for (i = l + 1; bm_p[i]; i++)
        if (bm_p[i] == '\\' || bm_p[i] == '*' || bm_p[i] == '?')
            return 0;
    bm_p[l] = 0;
    i = !fstricmp(bm_p, bm_s);
    bm_p[l] = '\\';
    return i && bmod_name(bm_p, 0);
}
/* DOS-Fehler c zum Pfad in fbuf genauer: "nicht gefunden" ist 3, wenn schon
   das Verzeichnis fehlt, und (dir) 5, wenn der Name eines ist. Zwei Abfragen,
   nicht das ganze Verzeichnis (R_KR2 "Fehler.*") */
static WORD pf_err(WORD c, WORD dir)
{
    char *d = fe_dir;
    WORD i, k = 0;
    if (c != 2)
        return c;
    fstrncpy(d, fbuf, sizeof(fe_dir));
    for (i = 0; d[i]; i++) {
        if (d[i] == '/')
            d[i] = '\\';
        if (d[i] == '\\' || d[i] == ':')
            k = i + 1;
    }
    if (dir && d[k] && !NK_FAILED(fapi_call(NK_FINDENTRY, (WORD)&fd_e, 0, (WORD)d)))
        return 5;
    d[k] = 0;
    if (k > 1 && d[k - 1] == '\\' && d[k - 2] != ':')
        d[k - 1] = 0;
    return NK_FAILED(fapi_call(NK_FINDENTRY, (WORD)&fd_e, 0, d[0] ? (WORD)d : 0)) &&
           no_dir(d) ? 3 : 2;
}
/* Datei in fbuf loeschen wie INT 21h 41h: versteckte und Systemdateien auch,
   nur schreibgeschuetzte nicht (R_KR2 "Datei.HID.*"; der Kernel laesst sie
   stehen, wie DEL) */
static WORD f_del(void)
{
    static struct fapi_finfo fi;
    WORD x;
    rh_drop();
    x = DosDelete(fbuf);
    if (x == NK_E_DENIED && f_ent() && !(fd_e.attr & 0x11) && (fd_e.attr & 6)) {
        fi.mask = 1;
        fi.attr = 0x20;
        if (!NK_FAILED(fapi_call(NK_SETFINFO, (WORD)fbuf, (WORD)&fi, 0)))
            x = DosDelete(fbuf);
    }
    return x;
}
/* OpenFile (KERNEL.74): OFSTRUCT = Laenge, fest, Fehler, 4 frei, Pfad[128] */
WORD API OpenFile(LPCSTR name, BYTE FAR *of, WORD st)
{
    WORD h;
    LPSTR p = (LPSTR)(of + 8);
    if (!(st & 0x8000)) {                       /* OF_REOPEN: Pfad gilt     */
        full_path(name, p, 128);
        if (a2o_name(name)) {                   /* szPathName ist OEM       */
            static char __far o[128];
            full_path(fbuf, o, sizeof(o));
            fstrncpy(fbuf, o, sizeof(fbuf));
            if ((st & 0x1000) || f_ent())
                fstrncpy(p, o, 128);
        }
    } else
        name = p;                               /* name darf dann NULL sein:
           das Lernprogramm von Excel 5 und Word 6 (Modul PLAY) oeffnet so,
           #GP seit der Pruefung auf den leeren Namen (31.12.2026) */
    of[0] = (BYTE)(8 + fstrlen(p));             /* wie Windows (R_KR2)   */
    of[1] = up(p[0]) > 'B';                     /* feste Platte          */
    *(WORD FAR *)(of + 2) = 0;
    if (!name[0] && !(st & 0x8000)) {           /* leer: Verzeichnis, Fehler 2 */
        h = fstrlen(p);
        if (h && h < 126 && p[h - 1] != '\\') {
            p[h++] = '\\';
            p[h] = 0;
        }
        *(WORD FAR *)(of + 2) = 2;
        return 0xFFFF;
    }
    if (st & 0x100)                             /* OF_PARSE                 */
        return 0;
    if (st & 0x200) {                           /* OF_DELETE                */
        fstrncpy(fbuf, p, sizeof(fbuf));
        h = f_del();
        if (NK_FAILED(h)) {
            *(WORD FAR *)(of + 2) = pf_err(derr(h), 0);
            return 0xFFFF;
        }
        del_gen++;
        return 1;
    }
    if (st & 0x1000)                            /* OF_CREATE                */
    {
        h = f_create(p, 0);
        if (!NK_FAILED(h) && h < NFH && hp_sel && (st & 0x70))
            HP(h)[HP_MODE] = (BYTE)(st & 0x73); /* Freigabe gilt gleich     */
    } else {
        h = f_open(p, st & 0x73);
        /* wie Windows: Name ohne Pfad auch im Windows- und SYSTEM-
           Verzeichnis, beim Programm und im PATH suchen (MAIN.CPL oeffnet
           die .FOT-Dateien aus [fonts] so) */
        if (NK_FAILED(h) && h != NK_E_INUSE && !(st & 0x8000) && path_find(name, p, 128))
            h = f_open(p, st & 0x73);
        of[0] = (BYTE)(8 + fstrlen(p));
    }
    if (w16_trace == 2) { glogs("OpenFile ", name); glogs(" -> ", NK_FAILED(h) ? "fehlt" : p); }
    if (NK_FAILED(h) && (st & 0x4000)) {
        /* eingebaute Module (ATPCL, SOUND, MMSYSTEM ...) gibt es nicht als
           Datei - wie unter Windows im Systemverzeichnis melden. PowerPoint
           prueft den Druckertreiber so und nahm ohne ihn den Bildschirm
           als Drucker ("Unzureichende Systemressourcen") */
        LPCSTR e = name, q;
        WORD l;
        for (q = name; *q; q++)
            if (*q == '\\' || *q == '/' || *q == ':')
                e = q + 1;
        /* nur Modulnamen (.DRV/.DLL/.EXE oder ohne Endung): Corel-Setup
           prueft SYSTEM.COR, das ist nicht SYSTEM.DRV. Nicht die von
           OLE 2: die bringen Programme selbst mit, und ist die echte
           COMPOBJ.DLL da, tritt sie an die Stelle der eingebauten - das
           Setup von Lotus 1-2-3 5.0 hielt OLE2.DLL sonst fuer vorhanden
           und "in use by another application". Mit Pfad nur im System-
           verzeichnis: wie Windows sucht OpenFile dann nicht weiter - das
           Office-4.2c-Setup prueft C:\\<WINDIR>\\COMMDLG.DLL, fand es
           "vorhanden", aber nicht per 4Eh, und rechnete mit Muell */
        if (e == name ? bmod_name(name, 1) : bmod_sys(name, 0)) {
            l = GetSystemDirectory(p, 100);
            if (l && p[l - 1] != '\\')
                p[l++] = '\\';
            fstrncpy(p + l, e, 127 - l);
            return 1;
        }
    }
    if (NK_FAILED(h)) {
        /* belegt ist nicht "nicht gefunden": 32 wie Windows mit SHARE; nur
           nach dem Dasein gefragt (OF_EXIST), geht es dort im Kompatibili-
           taetsmodus auch bei einer offenen Datei (R_SHR) */
        if (h == NK_E_INUSE) {
            if ((st & 0x4070) == 0x4000 && !sh_held())
                return 1;
            *(WORD FAR *)(of + 2) = 32;
        } else {
            h = derr(h);
            fstrncpy(fbuf, p, sizeof(fbuf));
            h = pf_err(h, 1);
            *(WORD FAR *)(of + 2) = h == 3 || h == 5 ? h : 2;
        }
        return 0xFFFF;
    }
    if (f_info(h, 0)) {                         /* Datum, Zeit der Datei    */
        *(WORD FAR *)(of + 4) = fhi.date;
        *(WORD FAR *)(of + 6) = fhi.time;
    }
    if (st & 0x4000) {                          /* OF_EXIST: wieder zu      */
        h_close(h);
        return 1;
    }
    return h;
}

/* ---- INT 21h ---------------------------------------------------------- */
struct iregs { WORD di, si, dx, cx, bx, ax, es, ds, bp, n, ip, cs, fl; };
#define CF 1
static void ok(struct iregs FAR *r) { r->fl &= ~CF; }
static WORD last_err;                           /* fuer 59h             */
static BYTE nr_drv;                             /* Laufwerk + 1, das    */
                                                /* "nicht bereit" meldete */
static void err(struct iregs FAR *r, WORD c) { r->fl |= CF; r->ax = c; last_err = c; }
static WORD derr(WORD f)
{
    WORD c = FAPI_ERRCODE(f, 2, FERR_DOS);      /* include/fapi_err.h */
    if (c == 21 && !nr_drv)
        nr_drv = 0x80;                          /* Laufwerk aus fbuf    */
    return FAPI_ERRCODE_ALT(c);                 /* AX alter Aufrufe     */
}

#pragma code_seg("krnl16_TEXT", "W16CODE")
/* Suchzustand wie DOS im reservierten Teil des DTA: Byte 0 Kennung 'S',
   1 Platz in fs_t (voller Pfad + Muster), 2/3 laufende Nummer, 4/5 Stand
   von del_gen, 6/7 Nummer der Suche (steht auch im Platz: einer, den
   inzwischen eine andere Suche hat, liefert nichts Fremdes), 12 Attribute
   aus 4Eh (4Fh liest CX nicht). Bis 30.12.2026 vier Plaetze der Reihe nach:
   wer in der Schleife andere Dateien suchte oder Verzeichnisse tiefer als
   vier Ebenen durchging, bekam falsche Namen; der Pfad galt ab dem jeweils
   aktuellen Verzeichnis (R_KR2 "Suche.*"). Eine Suche ohne Platzhalter
   belegt keinen Platz, eine beendete gibt ihren zurueck */
#define NFS 32
static struct { WORD nr; char dir[128]; char pat[14]; } __far fs_t[NFS];
static WORD __far fs_nr;
static char fs_d[128], fs_p[14];                /* DosFindEntry, wmatch   */

/* DTA der Task. Das Setup von Access 2.0 sucht mit der DTA 0:0, wenn es nur
   wissen will, ob es die Datei gibt - ins Leere schreiben gaebe #GP, also
   landet das Ergebnis hier (25.12.2026) */
static char __far dta_0[44];
static char FAR *dta_ptr(int t)
{
    return t >= 0 && wt[t].dta_s ? MKFP(wt[t].dta_s, wt[t].dta_o) : (char FAR *)dta_0;
}

static struct fapi_label f_lb;          /* Bezeichnung (find, FCB 11h)  */
static void find(struct iregs FAR *r, int first)
{
    int t = cur_task;
    char FAR *dta = dta_ptr(t);
    char *b, *ls = 0, *dir = fs_d, *pat = fs_p;
    WORD x, i, n, nr;
    BYTE sl, at, joker = 0;
    if (first) {
        fstrncpy(fbuf, MKFP(r->ds, r->dx), sizeof(fbuf));
        for (b = fbuf; *b; b++) {
            if (*b == '/')                      /* gilt DOS wie \ (Setup von */
                *b = '\\';                      /* StarOffice: ZIP-Pfade)     */
            if (*b == '\\' || *b == ':')
                ls = b;
        }
        b = ls ? ls + 1 : fbuf;
        fstrncpy(pat, b, sizeof(fs_p));
        for (i = 0; pat[i]; i++)
            if (pat[i] == '*' || pat[i] == '?')
                joker = 1;
        if (ls && *ls == '\\' && ls > fbuf && ls[-1] != ':')
            *ls = 0;
        else
            *b = 0;
        full_path(fbuf, dir, sizeof(fs_d));
        n = 0;
        at = (BYTE)r->cx;
        if (at == 8) {                          /* nur die Bezeichnung wie
                                                   DOS: Word nannte sonst die
                                                   erste Datei (WINWORD.EXE)
                                                   im Laufwerksfeld          */
            WORD dr = dir[1] == ':' ? up(dir[0]) - 'A' : DosQCurDisk();
            if (NK_FAILED(DosLabel(dr, &f_lb, 0)) || !f_lb.label[0]) {
                err(r, 18);
                return;
            }
            dta[0] = 'L';                       /* FINDNEXT: keine weiteren */
            dta[21] = 8;
            *(WORD FAR *)(dta + 22) = 0;
            *(WORD FAR *)(dta + 24) = 0;
            *(DWORD FAR *)(dta + 26) = 0;
            for (i = n = 0; f_lb.label[i] && i < 11; i++) {
                if (i == 8)
                    dta[30 + n++] = '.';
                dta[30 + n++] = f_lb.label[i];
            }
            dta[30 + n] = 0;
            r->ax = 0;
            ok(r);
            return;
        }
        sl = 0;
        if (joker) {                            /* frei oder am aeltesten */
            for (i = 1; i < NFS && fs_t[sl].nr; i++)
                if (!fs_t[i].nr || (WORD)(fs_nr - fs_t[i].nr) > (WORD)(fs_nr - fs_t[sl].nr))
                    sl = (BYTE)i;
            if (!++fs_nr)
                fs_nr = 1;
            fs_t[sl].nr = fs_nr;
            fstrncpy(fs_t[sl].dir, dir, sizeof(fs_d));
            fstrncpy(fs_t[sl].pat, pat, sizeof(fs_p));
            *(WORD FAR *)(dta + 6) = fs_nr;
        }
        dta[0] = joker ? 'S' : 'L';             /* L: keine weiteren      */
        dta[1] = sl;
        dta[12] = at;
    } else {
        nr = *(WORD FAR *)(dta + 6);
        if (dta[0] != 'S' || (sl = dta[1]) >= NFS || !nr || fs_t[sl].nr != nr) {
            err(r, 18);
            return;
        }
        joker = 1;
        fstrncpy(dir, fs_t[sl].dir, sizeof(fs_d));
        fstrncpy(pat, fs_t[sl].pat, sizeof(fs_p));
        n = *(WORD FAR *)(dta + 2);
        at = dta[12];
        /* seither etwas geloescht: war es der letzte Treffer selbst (DEL in
           der Suchschleife), rueckt der naechste Eintrag auf seine Nummer -
           ohne Zuruecksetzen fiel jeder zweite aus */
        if (n && *(WORD FAR *)(dta + 4) != del_gen &&
            (NK_FAILED(fapi_call(NK_FINDENTRY, (WORD)&fd_e, n - 1, (WORD)dir)) ||
             fstricmp(fd_e.name, dta + 30)))
            n--;
    }
    *(WORD FAR *)(dta + 4) = del_gen;
    for (;;) {
        x = fapi_call(NK_FINDENTRY, (WORD)&fd_e, n++, (WORD)dir);
        if (NK_FAILED(x)) {
            if (joker)
                fs_t[sl].nr = 0;
            *(WORD FAR *)(dta + 2) = n - 1;
            if (x == NK_E_NOTREADY)
                nr_drv = dir[1] == ':' ? up(dir[0]) - 'A' + 1 : 0x81;
            /* wie MS-DOS (ISEARCH.ASM): kein Treffer im vorhandenen
               Verzeichnis 18, fehlendes Verzeichnis 3 (Aldus Setup
               prueft das Laufwerk mit "C:\__XX") */
            if (first && x != NK_E_NOTREADY && bmod_sys(MKFP(r->ds, r->dx), 0)) {
                /* eingebautes Modul im Systemverzeichnis (bmod_sys): wie
                   eine Datei von Windows 3.1 (10.03.1992 3:10), Groesse 0 -
                   ein Setup rechnet dann die volle neue Datei als Kosten */
                dta[0] = 'L';                   /* FINDNEXT: keine weiteren */
                dta[21] = 0x20;
                *(WORD FAR *)(dta + 22) = 0x1940;
                *(WORD FAR *)(dta + 24) = 0x186A;
                *(DWORD FAR *)(dta + 26) = 0;
                for (i = 0; bm_p[i]; i++)
                    if (bm_p[i] == '\\')
                        n = i + 1;
                fstrncpy(dta + 30, bm_p + n, 13);
                r->ax = 0;
                ok(r);
                return;
            }
            err(r, x == NK_E_NOTREADY ? 21 : first && n == 1 && no_dir(dir) ? 3 : 18);
            return;
        }
        if ((fd_e.attr & 0x16) & ~(at & 0x16))
            continue;
        if (wmatch(pat, fd_e.name))
            break;
    }
    *(WORD FAR *)(dta + 2) = n;
    dta[21] = fd_e.attr & 0x3F;
    *(WORD FAR *)(dta + 22) = fd_e.time;
    *(WORD FAR *)(dta + 24) = fd_e.date;
    *(DWORD FAR *)(dta + 26) = fd_e.size;
    fstrncpy(dta + 30, fd_e.name, 13);
    if (w16_trace == 2)
        glogs("  -> ", fd_e.name);
    r->ax = 0;                                  /* wie MS-DOS (PackName:  */
    ok(r);                                      /* XOR AX,AX) - Aldus     */
}                                               /* Setup nimmt AX als Code */

/* Aenderungsmeldungen wie KERNEL.FileCDR: ein Programm (der Datei-
   Manager) meldet eine Rueckruf-Funktion an, die nach jeder Aenderung im
   Dateisystem gerufen wird - Pascal (WORD ax, LPSTR pfad), ax = DOS-
   Funktion wie im AX des Aufrufs (3900h MD, 3A00h RD, 3C00h anlegen,
   4100h loeschen, 4301h Attribute; ermittelt durch Probieren: nur 3900h
   loeste im Datei-Manager die Aktualisierung aus) */
static DWORD cdr_fn;
static WORD cdr_ds;
DWORD API FileCDR(DWORD fn)
{
    DWORD o = cdr_fn;
    if (fn == 0xFFFFFFFFUL)                     /* nur abfragen          */
        return o;
    cdr_fn = fn;
    cdr_ds = cur_task < 0 ? 0 : wt[cur_task].hinst;
    return o ? o : 1;
}
void cdr_drop_sel(WORD sel)
{
    if (cdr_fn && (HIWORD(cdr_fn) | 7) == (sel | 7))
        cdr_fn = 0;
}
void fsc(WORD op, LPCSTR path)
{
    static char p[128];
    static WORD w[3];
    if (!cdr_fn)
        return;
    full_path(path, p, sizeof(p));
    if (w16_trace) glogs("FSC ", p);
    w[0] = op;
    w[1] = SELOF((LPSTR)p);
    w[2] = OFFOF((LPSTR)p);
    call16((void FAR *)cdr_fn, cdr_ds, 3, w);
}

static void dos_int1(void FAR *rv);
static WORD err_mode;                           /* SetErrorMode         */
/* INT 21h aus der GUI (k16x.c: Datei-Aufrufe von Windows 95) wie aus dem
   Programm: rg = ax bx cx dx si di ds es, zurueck geschrieben -> CF */
int dos_call(WORD FAR *rg)
{
    struct iregs r;                 /* auf dem Stapel: DGROUP ist voll */
    r.ax = rg[0]; r.bx = rg[1]; r.cx = rg[2]; r.dx = rg[3];
    r.si = rg[4]; r.di = rg[5]; r.ds = rg[6]; r.es = rg[7];
    r.n = 0x21; r.fl = 0; r.bp = 0;
    dos_int((void FAR *)&r);
    rg[0] = r.ax; rg[1] = r.bx; rg[2] = r.cx; rg[3] = r.dx;
    rg[4] = r.si; rg[5] = r.di; rg[6] = r.ds; rg[7] = r.es;
    return r.fl & CF;
}


/* Wie der Windows-Kern mit seinem INT-24h-Handler: meldet ein DOS-Aufruf
   "nicht bereit", fragt ein Systemfenster Wiederholen/Abbrechen (ausser
   bei SetErrorMode(SEM_FAILCRITICALERRORS)); Wiederholen ruft neu */
void dos_int(void FAR *rv)
{
    struct iregs FAR *r = rv;
    /* auf dem Stapel: waehrend das Fenster steht, ruft das Programm aus
       seinen Fensterprozeduren weiter INT 21h, und ein zweites Programm
       kann dieselbe Frage stellen (R_FIL /N, 29.12.2026) */
    struct iregs sv;
    char nrt[40];
    for (;;) {
        fmemcpy((void FAR *)&sv, r, sizeof(sv));
        nr_drv = 0;
        if (r->n == 0x21 && (r->ax >> 8) > 0x44)    /* Suchen, Umbenennen */
            gdi_ptrpoll();
        dos_int1(rv);
        if (w16_trace == 2 && r->n == 0x21)     /* Ergebnis: CF -> "E"  */
            glogn((r->fl & 1) ? "  E " : "  = ", r->ax);
        if (!nr_drv || (err_mode & 1) || r->n != 0x21)
            return;
        {
            BYTE d = nr_drv;
            if (d >= 0x80)
                d = (d == 0x80 && fbuf[0] && fbuf[1] == ':') ? up(fbuf[0]) - 'A' + 1
                    : (BYTE)DosQCurDisk() + 1;
            fstrncpy(nrt, "Laufwerk ?: ist nicht bereit.", sizeof(nrt));
            nrt[9] = 'A' + d - 1;
        }
        if (MessageBox(0, nrt, "Fehler", 0x1015) != 4)   /* RETRYCANCEL | */
            return;                             /* ICONHAND | SYSTEMMODAL */
        fmemcpy(r, (void FAR *)&sv, sizeof(sv));
    }
}
/* INT 21h 38h: die Angaben der Systemsteuerung (WIN.INI [intl]) wie unter
   Windows (R_KR2 "Fehler.38h.*") */
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
WORD  API GetProfileInt(LPCSTR sec, LPCSTR key, short def);
static void ctry38(struct iregs FAR *r)
{
    static const char __far in[] = "intl";
    static const char __far kn[4][10] = { "sThousand", "sDecimal", "sDate", "sTime" };
    static const char __far kd[4][2] = { ".", ",", ".", ":" };
    char FAR *d = MKFP(r->ds, r->dx);
    WORD i;
    fmemset(d, 0, 34);
    r->ax = r->bx = GetProfileInt(in, "iCountry", 49);
    d[0] = (char)GetProfileInt(in, "iDate", 1);
    GetProfileString(in, "sCurrency", "DM", d + 2, 5);
    for (i = 0; i < 4; i++)
        GetProfileString(in, kn[i], kd[i], d + 7 + 2 * i, 2);
    d[15] = (char)GetProfileInt(in, "iCurrency", 3);
    d[16] = (char)GetProfileInt(in, "iCurrDigits", 2);
    d[17] = (char)GetProfileInt(in, "iTime", 1);
    GetProfileString(in, "sList", ";", d + 22, 2);
}
/* zu err(): Handle h gibt es nicht (6) */
static int h_bad(WORD h) { return NK_FAILED(DosQHandType(h)); }
/* INT 21h 1Fh/32h/36h: gemeinsame Puffer (DGROUP voll) */
static unsigned long fr;
static struct fapi_fsinfo fi;

/* Platz fuer INT 21h 36h und den DPB (32h), beide gleich: Cluster
   hoechstens 16 KB (so klein, dass die Clusterzahl in 16 Bit passt) -
   bisher meldete 36h 32 KB (64 * 512, mit Vorzeichen negativ) und der
   DPB passte nicht dazu. Die falschen Werte der Platzpruefung im
   Office-4.2-Setup kamen nicht von hier, sondern von COMMDLG.DLL
   (bmod_sys, docs/GUI-WIN16.md).
   fr = freie Bytes (vorher DosFreeSpace) -> log2 Sektoren/Cluster */
static WORD df_tot, df_free;
static BYTE dfree(WORD drv)
{
    BYTE sh = 0;
    DWORD t;
    if (!NK_FAILED(DosQFSInfo(drv, &fi)) && fi.bsize) {
        t = fi.sectors;
        if (fi.bsize == 2048) {                 /* CD: 2-KB-Cluster      */
            sh = 2;
            t <<= 2;                            /* in 512-Byte-Sektoren  */
        }
    } else
        t = fr >> 9;
    while (sh < 5 && (t >> sh) > 0xFFFEUL)
        sh++;
    t >>= sh;
    df_tot = t > 0xFFFE ? 0xFFFE : (WORD)t;
    t = fr >> (9 + sh);
    df_free = t > df_tot ? df_tot : (WORD)t;
    return sh;
}

/* INT 21h 4408h (wechselbar?) und 440Dh/0860h (Geraeteparameter mit BPB)
   wie MS-DOS 6.22 fuer Platten und Disketten; CDs lehnt MSCDEX dort ab
   (Fehler 1). Das Setup von Lotus 1-2-3 5.0 rechnet mit dem BPB von C:
   den Platz aus und meldet sonst "Insufficient disk space". */
static void ioctl_blk(struct iregs FAR *r)
{
    WORD drv = (r->bx & 0xFF) ? (r->bx & 0xFF) - 1 : DosQCurDisk();
    BYTE FAR *p, sh;
    DWORD n;
    if (NK_FAILED(DosQFSInfo((r->ax & 0xFF) == 0x08 ? drv | QFS_NOPROBE : drv, &fi)) ||
        fi.bsize != 512) {
        err(r, (r->ax & 0xFF) == 0x08 ? 1 : 15);
        return;
    }
    if ((r->ax & 0xFF) == 0x08) {               /* 0 = wechselbar        */
        r->ax = drv < 2 ? 0 : 1;
        ok(r);
        return;
    }
    if (NK_FAILED(DosFreeSpace(drv, &fr)))
        fr = 0;
    sh = dfree(drv);
    n = fi.sectors;
    p = MKFP(r->ds, r->dx);
    fmemset(p + 1, 0, 32);
    p[1] = drv < 2 ? 7 : 5;                     /* 1,44 MB bzw. Platte  */
    p[2] = drv < 2 ? 2 : 1;                     /* Wechselleitung/fest  */
    *(WORD FAR *)(p + 4) = drv < 2 ? 80 : (WORD)(n / (63UL * 16) + 1);
    p[7 + 1] = 2;                               /* BPB: 512 Byte/Sektor */
    p[7 + 2] = (BYTE)(1 << sh);
    p[7 + 3] = 1;                               /* reservierte Sektoren */
    p[7 + 5] = 2;                               /* FATs                 */
    *(WORD FAR *)(p + 7 + 6) = drv < 2 ? 224 : 512;
    if (n < 0x10000UL)
        *(WORD FAR *)(p + 7 + 8) = (WORD)n;
    else
        *(DWORD FAR *)(p + 7 + 21) = n;
    p[7 + 10] = drv < 2 ? 0xF0 : 0xF8;
    *(WORD FAR *)(p + 7 + 11) = (WORD)((n >> sh) / 256 + 1);
    *(WORD FAR *)(p + 7 + 13) = drv < 2 ? 18 : 63;
    *(WORD FAR *)(p + 7 + 15) = drv < 2 ? 2 : 16;
    *(DWORD FAR *)(p + 7 + 17) = drv < 2 ? 0 : fi.hidden;
    ok(r);
}

static void dos_int1(void FAR *rv)
{
    struct iregs FAR *r = rv;
    int t = cur_task;
    BYTE ah = r->ax >> 8;
    WORD x;
    static WORD dt[2];
    static const WORD __far e59[][2] = {
        { 2, 0x0803 }, { 3, 0x0803 }, { 4, 0x0104 }, { 5, 0x0303 }, { 6, 0x0704 },
        { 15, 0x0803 }, { 18, 0x0803 }, { 21, 0x0B01 }, { 32, 0x0A02 }, { 33, 0x0A02 },
        { 80, 0x0C03 } };
    cd_sync();
    if (r->n != 0x21) {
        if (r->n == 0x2F && r->ax == 0x1600) {  /* Enhanced Mode? nein */
            r->ax &= 0xFF00;
            return;
        }
        if (r->n == 0x2F && r->ax == 0x1000) {  /* SHARE geladen? ja: die */
            r->ax |= 0x00FF;                    /* Freigabemodi macht der  */
            return;                             /* Kernel (Setup von Excel 5/Office 4.3 bricht sonst ab) */
        }
        if (r->n == 0x2F && (r->ax == 0x1500 || r->ax == 0x150B)) {
            /* MSCDEX: CD-Laufwerke sind die mit 2048-Byte-Bloecken */
            /* fi nah (oben): DosQFSInfo schreibt nur ins eigene DS */
            static DWORD __far cdm;         /* CD-Laufwerke, 5 s gemerkt:   */
            static WORD __far cdt;          /* Word fragt beim Start 69-mal */
            static BYTE __far cdk;
            WORD d, n = 0, first = 0;
            /* ab C: - Diskettenlaufwerke sind nie CDs, und DosQFSInfo saehe
               dort jedes Mal nach dem Medium (Excel 5 fragt beim Start
               72-mal: ~0,5 s auf dem P3B-F, 23.12.2026) */
            if (!cdk || (WORD)((WORD)DosQTicks() - cdt) >= 500) {
                cdk = 1;
                cdt = (WORD)DosQTicks();
                cdm = 0;
                for (d = 2; d < 26; d++)
                    if (!NK_FAILED(DosQFSInfo(d, &fi)) &&
                        (fi.bsize == 2048 || !fstricmp(fi.fsname, "ISO9660")))
                        cdm |= 1UL << d;
            }
            for (d = 2; d < 26; d++)
                if ((r->ax != 0x150B || d == r->cx) && (cdm & (1UL << d)))
                    if (!n++) first = d;
            if (r->ax == 0x1500) {
                r->bx = n;
                r->cx = first;
            } else {
                r->ax = n ? 1 : 0;
                r->bx = 0xADAD;
            }
            return;
        }
        if (r->n == 0x25 || r->n == 0x26) {     /* absolut lesen/schreiben: */
            r->ax = 0x8002;                     /* "nicht bereit" (CF), die */
            r->fl |= 1;                         /* Flags bleiben (gcrt.asm) */
            return;
        }
        if (r->n >= 0x34 && r->n <= 0x3D && fp_int(r->n, r->cs, &r->ip))
            return;                             /* Gleitkomma-Emulator    */
        if (r->n == 0x31 && dpmi31(rv))         /* DPMI (k16x.c)        */
            return;
        if (r->n == 0x13 && dos_int13(rv))      /* Disketten (k16x.c)     */
            return;
        if (r->n == 0x11 || r->n == 0x12) {     /* Ausstattung, Speicher  */
            r->ax = r->n == 0x11 ? 0x0021 : 640;  /* unten (MSINFO): wie    */
            return;                             /* 0040:0010/0013         */
        }
        if (r->n == 0x1A) {                     /* BIOS-Uhr (ClipStack,   */
            if (ah == 0) {                      /* WPlany): Takt seit     */
                DWORD v = bda_ticks();          /* Mitternacht            */
                r->cx = (WORD)(v >> 16);
                r->dx = (WORD)v;
                r->ax &= 0xFF00;
                return;
            }
            if (ah == 2 || ah == 4) {           /* Uhrzeit/Datum in BCD   */
                WORD y, a, b, c;
                DosGetDateTime(dt);
                if (ah == 2) {
                    a = dt[1] >> 11; b = (dt[1] >> 5) & 63; c = (dt[1] & 31) * 2;
                    r->cx = (a / 10 << 12 | a % 10 << 8) | (b / 10 << 4 | b % 10);
                    r->dx = (c / 10 << 12 | c % 10 << 8);
                } else {
                    y = (dt[0] >> 9) + 1980;
                    a = (dt[0] >> 5) & 15; b = dt[0] & 31;
                    c = y / 100;
                    y %= 100;
                    r->cx = (c / 10 << 12 | c % 10 << 8) | (y / 10 << 4 | y % 10);
                    r->dx = (a / 10 << 12 | a % 10 << 8) | (b / 10 << 4 | b % 10);
                }
                r->fl &= ~1;
                return;
            }
        }
        glogn("INT ", r->n); glogn(" AX ", r->ax);
        return;                                 /* unbekannt: nichts   */
    }
    if (w16_trace == 2) {                       /* GUITRACE=2: jeder Aufruf */
        static const BYTE __far pfn[] = { 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x41, 0x43, 0x4E, 0x56, 0x5B, 0x6C, 0 };
        short i;
        glogn("D ", r->ax);
        for (i = 0; pfn[i]; i++)
            if (pfn[i] == ah && r->ds) {
                fstrncpy(fbuf, MKFP(r->ds, ah == 0x6C ? r->si : r->dx), 80);
                glogs("  ", fbuf);
            }
    }
    if (w16_trace)                              /* Aufrufspur: F000h|AH  */
        if (ah != 0x2C) { if (tr_dseg) ((WORD FAR *)MKFP(tr_dseg, 512))[tr_pos & 127] = 0;
          tr_ring[tr_pos++ & 127] = 0xF000u | ah; }
    switch (ah) {
    case 0x4C:
    case 0x00:
        task_exit(t, r->ax & 0xFF);
        return;
    case 0x0D:                                  /* Platten zuruecksetzen: */
        DosBufReset(BUFR_COUNT);                /* alles schreiben        */
        ok(r);
        return;
    case 0x30:
        r->ax = 0x1606;                         /* DOS 6.22 (wie Box)   */
        r->bx = 0;
        r->cx = 0;
        return;
    case 0x33:                                  /* Strg+C-Pruefung, Start- */
        switch (r->ax & 0xFF) {                 /* laufwerk (Setup von BC++ */
        case 0: r->dx &= 0xFF00; break;         /* 4.5), wahre Version     */
        case 1: break;
        case 5: {                               /* 1 = A: ... (\DOS)       */
            WORD API GetWindowsDirectory(LPSTR buf, WORD n);
            GetWindowsDirectory(fbuf, 128);
            r->dx = (r->dx & 0xFF00) | (fbuf[0] & 0x1F);
            break;
        }
        case 6: r->bx = 0x1606; r->dx = 0; break;
        default: r->ax |= 0xFF; break;
        }
        r->fl &= ~1;
        return;
    case 0x2A: case 0x2C:
        DosGetDateTime(dt);
        if (ah == 0x2A) {
            /* AL = Wochentag (0 = Sonntag), Verfahren nach Sakamoto -
               die Systemsteuerung zeigt das lange Datum damit an */
            static const BYTE __far wt_t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
            WORD y = (dt[0] >> 9) + 1980, mo = (dt[0] >> 5) & 15, d = dt[0] & 31;
            r->cx = y;
            r->dx = mo << 8 | d;
            if (mo < 3)
                y--;
            r->ax = (r->ax & 0xFF00) |
                    (y + y / 4 - y / 100 + y / 400 + wt_t[(mo - 1) % 12] + d) % 7;
        } else {
            r->cx = (dt[1] >> 11) << 8 | ((dt[1] >> 5) & 63);
            r->dx = ((dt[1] & 31) * 2) << 8;
        }
        return;
    case 0x2B: case 0x2D:                       /* Datum, Uhrzeit stellen */
        DosGetDateTime(dt);
        if (ah == 0x2B) {
            static const BYTE __far ml[12] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
            WORD y = r->cx, mo = r->dx >> 8, d = r->dx & 0xFF;
            x = y >= 1980 && y <= 2099 && mo && mo <= 12 && d && d <= ml[mo - 1] &&
                !(mo == 2 && d == 29 && (y & 3));
            dt[0] = y - 1980 << 9 | mo << 5 | d;
        } else {
            x = r->cx >> 8 < 24 && (r->cx & 0xFF) < 60 && r->dx >> 8 < 60;
            dt[1] = (r->cx & 0xFF00) << 3 | (r->cx & 0xFF) << 5 | r->dx >> 9;
        }
        r->ax |= 0xFF;
        if (x && !NK_FAILED(fapi_call(NK_SETDATETIME, (WORD)dt, 0, 0)))
            r->ax &= 0xFF00;
        ok(r);
        return;
    case 0x2E:                                  /* Pruefen nach Schreiben: */
        return;                                 /* bleibt aus              */
    case 0x54:
        r->ax &= 0xFF00;
        return;
    case 0x37:                                  /* Schalterzeichen        */
        if (!(r->ax & 0xFF))
            r->dx = (r->dx & 0xFF00) | '/';
        r->ax &= 0xFF00;
        return;
    case 0x38:                                  /* Laenderangaben         */
        if (r->dx != 0xFFFF)
            ctry38(r);
        ok(r);
        return;
    case 0x50:
        return;                                 /* PSP setzen: verpufft   */
    case 0x51: case 0x62:
        if (t >= 0)
            r->bx = wt[t].psp;
        return;
    case 0x67:                                  /* mehr Handles: wie Win- */
        err(r, 8);                              /* dows (SetHandleCount)  */
        return;
    case 0x19:
        r->ax = (r->ax & 0xFF00) | DosQCurDisk();
        return;
    case 0x0E:
        DosSelectDisk(r->dx & 0xFF);
        cd_note();
        r->ax = (r->ax & 0xFF00) | 26;
        return;
    case 0x1A:
        if (t < 0)                              /* aus der Hauptschleife */
            return;
        wt[t].dta_s = r->ds;
        wt[t].dta_o = r->dx;
        return;
    case 0x2F: {
        char FAR *d = dta_ptr(t);
        r->es = SELOF(d);
        r->bx = OFFOF(d);
        return;
    }
    case 0x25:
        return;                                 /* Vektoren: verpufft  */
    case 0x35:
        r->es = 0;
        r->bx = 0;
        return;
    case 0x3B:
        fstrncpy(fbuf, MKFP(r->ds, r->dx), sizeof(fbuf));
        x = DosChDir(fbuf);
        if (NK_FAILED(x)) err(r, 3); else { cd_note(); ok(r); }
        return;
    case 0x47: {
        char FAR *d = MKFP(r->ds, r->si);
        WORD dr = (r->dx & 0xFF) ? (r->dx & 0xFF) - 1 : DosQCurDisk();
        static struct fapi_fsinfo qi;           /* wie MS-DOS: leeres  */
        if (!NK_FAILED(DosQFSInfo(dr, &qi))   /* Laufwerk -> 15h     */
            && (qi.flags & FSI_NOMEDIA)) {      /* (WINFILE prueft so) */
            nr_drv = (BYTE)dr + 1;
            err(r, 21);
            return;
        }
        x = DosQCurDirD(dr, fbuf);
        if (NK_FAILED(x)) {
            err(r, 15);
            return;
        }
        fstrncpy(d, fbuf[1] == ':' ? fbuf + 3 : fbuf, 64);
        r->ax = 0x0100;                         /* wie MS-DOS (undokumentiert);
                                                   Write prueft es        */
        ok(r);
        return;
    }
    case 0x5A: {                                /* Datei mit eigenem Namen */
        /* DS:DX = Verzeichnis, der Name kommt dahinter. Microsofts Setup-
           Baukasten legt so eine Probedatei an und sperrt darin einen
           Bereich - ohne 5Ah meldete WordStar fuer Windows, SHARE fehle */
        LPSTR p = MKFP(r->ds, r->dx);
        WORD l = fstrlen(p), k, i, v;
        if (l && p[l - 1] != '\\' && p[l - 1] != ':')
            p[l++] = '\\';
        if (l > sizeof(fbuf) - 9) { err(r, 3); return; }
        x = NK_E_EXIST;
        for (k = 0; k < 100; k++) {
            v = (WORD)DosQTicks() + k * 7919u;
            for (i = 0; i < 8; i++, v = (v >> 4) | (v << 12))
                p[l + i] = (char)('A' + (v & 15));
            p[l + 8] = 0;
            fstrncpy(fbuf, p, sizeof(fbuf));
            if (f_ent())
                continue;
            x = f_create(p, r->cx);
            break;
        }
        if (NK_FAILED(x)) err(r, derr(x)); else { r->ax = x; ok(r); fsc(0x3C00, fbuf); }
        return;
    }
    case 0x5B:                                  /* nur neu anlegen       */
        fstrncpy(fbuf, MKFP(r->ds, r->dx), sizeof(fbuf));
        if (f_ent()) { err(r, 80); return; }
        /* weiter */
    case 0x3C:
        x = f_create(MKFP(r->ds, r->dx), r->cx);
        if (NK_FAILED(x)) err(r, pf_err(derr(x), 1)); else { r->ax = x; ok(r); fsc(0x3C00, fbuf); }
        return;
    case 0x6C: {                                /* erweitert oeffnen/anlegen */
        BYTE ex;
        fstrncpy(fbuf, MKFP(r->ds, r->si), sizeof(fbuf));
        ex = (BYTE)f_ent();
        if (ex && (fd_e.attr & 0x10)) { err(r, 5); return; }
        if (ex) {
            switch (r->dx & 0x0F) {
            case 1: x = f_open(MKFP(r->ds, r->si), r->bx & 0x73); r->cx = 1; break;
            case 2: x = f_create(MKFP(r->ds, r->si), r->cx); r->cx = 3; break;
            default: err(r, 80); return;
            }
        } else {
            if (((r->dx >> 4) & 0x0F) != 1) { err(r, pf_err(2, 0)); return; }
            x = f_create(MKFP(r->ds, r->si), r->cx);
            r->cx = 2;
        }
        if (NK_FAILED(x)) { err(r, pf_err(derr(x), 0)); return; }
        r->ax = x;
        ok(r);
        if (r->cx != 1) fsc(0x3C00, fbuf);
        return;
    }
    case 0x3D:
        x = f_open(MKFP(r->ds, r->dx), r->ax & 0x73);
        if (NK_FAILED(x)) err(r, pf_err(derr(x), 1)); else { r->ax = x; ok(r); }
        return;
    case 0x3E:
        if (!h_mine(r->bx) || h_bad(r->bx)) { err(r, 6); return; }
        if (h_close(r->bx)) err(r, 0x1D); else ok(r);
        return;
    case 0x39: case 0x3A:                       /* Verzeichnis an/weg    */
        fstrncpy(fbuf, MKFP(r->ds, r->dx), sizeof(fbuf));
        x = ah == 0x39 ? DosMkDir(fbuf) : DosRmDir(fbuf);
        if (NK_FAILED(x)) {
            x = x == NK_E_EXIST ? 5 : pf_err(derr(x), 0);
            err(r, x == 2 ? 3 : x);
        }
        else { ok(r); del_gen++; fsc(ah << 8, fbuf); }
        return;
    case 0x56: {                                /* umbenennen/verschieben */
        static char to[FAPI_PATHLEN];           /* nah: DosMove          */
        fstrncpy(fbuf, MKFP(r->ds, r->dx), sizeof(fbuf));
        fstrncpy(to, MKFP(r->es, r->di), sizeof(to));
        rh_drop();
        if (ln_next) {                          /* langer Name aus dem   */
            static char __far von[FAPI_PATHLEN];    /* Dateidialog       */
            static char __far kz[FAPI_PATHLEN];
            fstrncpy(von, fbuf, sizeof(von));
            fstrncpy(kz, to, sizeof(kz));
            if (ln_new(to))
                fstrncpy(to, fbuf, sizeof(to));
            fstrncpy(fbuf, von, sizeof(fbuf));
            x = DosMove(fbuf, to);
            fstrncpy(to, kz, sizeof(to));       /* fsc: Kurzname         */
        } else
            x = DosMove(fbuf, to);
        if (NK_FAILED(x)) err(r, derr(x));
        else { ok(r); del_gen++; fsc(0x4100, fbuf); fsc(0x3C00, to); }
        return;
    }
    case 0x45:                                  /* Handle verdoppeln     */
    case 0x46:                                  /* ... auf CX            */
        /* Word 6 und Excel 5 (Datei wegschreiben ueber eine Kopie des
           Handles, ohne das Original zu schliessen). Stelle und Groesse
           fuehrt die GUI je Handle selbst - die Kopie uebernimmt sie */
        x = ah == 0x45 ? DosDup(r->bx) : fapi_call(NK_DUP2, r->bx, r->cx, 0);
        if (NK_FAILED(x)) { err(r, ah == 0x45 && !h_bad(r->bx) ? 4 : 6); return; }
        if (ah == 0x46)
            x = r->cx;
        if (x != r->bx && x < NFH && r->bx < NFH) {
            lk_del(x, 0, 0);            /* 46h hat das alte CX geschlossen */
            fh[x] = fh[r->bx];
            if (hp_sel) {
                HP(r->bx)[HP_DUP] = HP(r->bx)[HP_OWNPOS] = 1;  /* der Kernel
                                           fuehrt je Kopie eine Stelle   */
                fmemcpy(HP(x), HP(r->bx), HP_SZ);
                HP(x)[HP_TASK] = (BYTE)(own_task() + 1);
                HP(x)[HP_GUI] = 0;
            }
        }
        if (ah == 0x45)
            r->ax = x;
        ok(r);
        return;
    case 0x5C: {                                /* Bereich sperren (SHARE) */
        /* Word 6 prueft damit, ob SHARE geladen ist ("Sie muessen Windows
           verlassen und SHARE.EXE laden"). Kernel: NK_FILELOCK (lokal
           immer erfolgreich, auf NET-USE-Laufwerken beim Server) */
        static struct fapi_lock lk;
        if ((r->ax & 0xFF) > 1) { err(r, 1); return; }
        lk.ofs = MAKELONG(r->dx, r->cx);
        lk.len = MAKELONG(r->di, r->si);
        lk.flags = (r->ax & 0xFF) ? LOCK_UNLOCK : 0;
        if (!lk.flags && (x = lk_set(r->bx, lk.ofs, lk.len)) != 0) { err(r, x); return; }
        x = DosFileLock(r->bx, (WORD)(void __near *)&lk);
        if (lk.flags || NK_FAILED(x))
            lk_del(r->bx, lk.ofs, lk.len);
        if (x == NK_E_LOCKED) err(r, 0x21);
        else if (NK_FAILED(x)) err(r, 6);
        else ok(r);
        return;
    }
    case 0x68: case 0x6A:                       /* Datei festschreiben:    */
        if (r->bx >= NFH) { err(r, 6); return; }/* Jet (Access 2.0) nach   */
        ok(r);                                  /* jedem Schreiben - so    */
        return;                                 /* oft waere DosBufReset zu
                                                   teuer; Fehler meldet das
                                                   naechste Schreiben      */
    case 0x5E:                                  /* 5E00h Rechnername: wie  */
        if ((r->ax & 0xFF) == 0) {              /* MS-DOS ohne Netz - CH 0 */
            r->cx &= 0x00FF;                    /* = kein Name (Jet fragt  */
            ok(r);                              /* fuer die .LDB-Datei)    */
        } else
            err(r, 1);
        return;
    case 0x57:                                  /* Datum/Zeit ueber Handle */
        x = r->ax & 0xFF;
        if (x > 1) { err(r, 1); return; }
        fhi.mask = 2;
        fhi.date = r->dx;
        fhi.time = r->cx;
        if (!f_info(r->bx, x)) { err(r, 6); return; }
        if (!x) {
            r->dx = fhi.date;
            r->cx = fhi.time;
        }
        ok(r);
        return;
    case 0x3F: case 0x40:
        x = f_rwx(ah == 0x3F ? NK_READ : NK_WRITE, r->bx, MKFP(r->ds, r->dx), r->cx);
        if (x == 0xFFFF)
            err(r, h_bad(r->bx) ? 6 : f_e == NK_E_LOCKED ? 33 : f_e == NK_E_WRITE ? 29 : 5);
        else { r->ax = x; ok(r); }
        return;
    case 0x41:
        fstrncpy(fbuf, MKFP(r->ds, r->dx), sizeof(fbuf));
        x = f_del();
        if (NK_FAILED(x)) err(r, pf_err(derr(x), 0)); else { ok(r); del_gen++; fsc(0x4100, fbuf); }
        return;
    case 0x42: {
        DWORD p = f_seek(r->bx, MAKELONG(r->dx, r->cx), r->ax & 0xFF);
        if (p == 0xFFFFFFFFUL) err(r, 6);
        else { r->ax = LOWORD(p); r->dx = HIWORD(p); ok(r); }
        return;
    }
    case 0x44:
        if ((r->ax & 0xFF) == 0) {
            x = DosQHandType(r->bx);
            if (NK_FAILED(x)) { err(r, 6); return; }
            r->dx = (x == HT_FILE) ? 0 : 0x80;
            ok(r);
        } else if ((r->ax & 0xFF) == 0x08 || ((r->ax & 0xFF) == 0x0D && r->cx == 0x0860))
            ioctl_blk(r);
        else
            err(r, 1);
        return;
    case 0x4E: case 0x4F:
        find(r, ah == 0x4E);
        return;
    case 0x36: {
        WORD drv = (r->dx & 0xFF) ? (r->dx & 0xFF) - 1 : DosQCurDisk();
        if (NK_FAILED(x = DosFreeSpace(drv, &fr))) {
            r->ax = 0xFFFF;
            last_err = x == NK_E_NOTREADY ? 21 : 15;
            if (last_err == 21) nr_drv = drv + 1;
            return;
        }
        x = dfree(drv);
        r->ax = 1 << x; r->cx = 512;
        r->dx = df_tot; r->bx = df_free;
        return;
    }
    case 0x11: case 0x12: {                     /* FCB-Suche: nur die    */
        BYTE FAR *f = MKFP(r->ds, r->dx);       /* Bezeichnung (Attr. 8) */
        BYTE FAR *d = (BYTE FAR *)dta_ptr(t);
        BYTE dr, i;
        r->ax |= 0xFF;
        if (ah == 0x12 || f[0] != 0xFF || !(f[6] & 8))
            return;
        dr = f[7] ? f[7] - 1 : (BYTE)DosQCurDisk();
        if (NK_FAILED(DosLabel(dr, &f_lb, 0)) || !f_lb.label[0])
            return;
        fmemset(d, 0, 44);
        d[0] = 0xFF; d[6] = 8; d[7] = dr + 1;
        for (i = 0; i < 11; i++) {
            BYTE c = f_lb.label[i] && f_lb.label[i] != '.' ? f_lb.label[i] : ' ';
            if (!f_lb.label[i]) { for (; i < 11; i++) d[8 + i] = ' '; break; }
            d[8 + i] = c;
        }
        d[8 + 11] = 8;                          /* Attribut im Eintrag   */
        r->ax &= 0xFF00;
        return;
    }
    case 0x1B: case 0x1C:                       /* Belegungsdaten (FCB-  */
    case 0x1F: case 0x32: {                     /* Zeit, WPWin-Setup);   */
        static BYTE __far dpb[33];              /* DPB: Jet (Access 2.0) */
        WORD drv = ah == 0x1F || ah == 0x1B || !(r->dx & 0xFF) ? DosQCurDisk() : (r->dx & 0xFF) - 1;
        if (NK_FAILED(DosFreeSpace(drv, &fr))) {
            r->ax |= 0xFF;
            return;
        }
        x = dfree(drv);                         /* wie 36h               */
        fmemset(dpb, 0, sizeof(dpb));
        dpb[0] = (BYTE)drv; dpb[1] = (BYTE)drv;
        *(WORD FAR *)(dpb + 2) = 512;           /* Bytes je Sektor       */
        dpb[4] = (BYTE)((1 << x) - 1); dpb[5] = (BYTE)x;
        *(WORD FAR *)(dpb + 6) = 1;
        dpb[8] = 2;
        *(WORD FAR *)(dpb + 9) = 512;
        *(WORD FAR *)(dpb + 0x0B) = 64;
        *(WORD FAR *)(dpb + 0x0D) = df_tot + 1; /* hoechster Cluster + 1 */
        *(WORD FAR *)(dpb + 0x0F) = 32;
        *(WORD FAR *)(dpb + 0x11) = 32;
        dpb[0x17] = 0xF8;
        *(WORD FAR *)(dpb + 0x19) = 0xFFFF; *(WORD FAR *)(dpb + 0x1B) = 0xFFFF;
        *(WORD FAR *)(dpb + 0x1F) = df_free;
        if (ah == 0x1B || ah == 0x1C) {         /* AL Sekt./Cluster, CX  */
            dpb[0x17] = drv < 2 ? 0xF0 : 0xF8;  /* Bytes/Sektor, DX      */
            r->ax = (r->ax & 0xFF00) | (1 << x);/* Cluster, DS:BX ->     */
            r->cx = 512;                        /* Medienbyte            */
            r->dx = df_tot;
            r->ds = SELOF((void FAR *)(dpb + 0x17));
            r->bx = OFFOF((void FAR *)(dpb + 0x17));
            return;
        }
        r->ds = SELOF((void FAR *)dpb);
        r->bx = OFFOF((void FAR *)dpb);
        r->ax &= 0xFF00;
        return;
    }
    case 0x59:                                  /* erweiterter Fehler   */
        r->ax = last_err;
        r->bx = 0x0D01;                          /* Klasse/Aktion wie die */
        for (x = 0; x < sizeof(e59) / sizeof(e59[0]); x++)  /* Tabelle   */
            if (e59[x][0] == last_err)           /* in MS-DOS             */
                r->bx = e59[x][1];
        r->cx &= 0x00FF; r->cx |= 0x0200;        /* Ort: Blockgeraet     */
        return;
    case 0x43:                                  /* Attribute            */
        fstrncpy(fbuf, MKFP(r->ds, r->dx), sizeof(fbuf));
        if ((r->ax & 0xFF) == 0) {
            char *q = fbuf[0] && fbuf[1] == ':' ? fbuf + 2 : fbuf;
            WORD n = fstrlen(q);
            /* wie Windows 3.1/MS-DOS 6.22 (R_KRNL File.Attr.*): "C:\\" und
               "C:\\." 10h, "C:" und "C:\\DOS\\" Fehler 3, "\\." am Ende
               gilt als das Verzeichnis selbst */
            if (n >= 2 && q[n - 1] == '.' && (q[n - 2] == '\\' || q[n - 2] == '/'))
                q[n -= (n == 2 ? 1 : 2)] = 0;
            if (!n || (n > 1 && (q[n - 1] == '\\' || q[n - 1] == '/'))) {
                err(r, 3);
                return;
            }
            if ((q[0] == '\\' || q[0] == '/') && !q[1]) {
                r->cx = 0x10;                   /* Stamm: Verzeichnis (Corel-
                                                   Setup prueft "C:\\")    */
                ok(r);
                return;
            }
            f_nodir = 0;
            if (!f_ent()) {
                if (!f_nodir && bmod_sys(MKFP(r->ds, r->dx), 0)) {
                    r->cx = 0x20;               /* wie 4Eh: eingebautes Modul */
                    ok(r);
                    return;
                }
                err(r, f_nodir ? 3 : 2);
                return;
            }
            r->cx = fd_e.attr & 0x3F;
            ok(r);
        } else {
            static struct fapi_finfo fi;
            fi.mask = 1; fi.attr = r->cx;
            x = fapi_call(NK_SETFINFO, (WORD)fbuf, (WORD)&fi, 0);
            if (NK_FAILED(x)) err(r, derr(x)); else { ok(r); fsc(0x4301, fbuf); }
        }
        return;
    default:
        glogn("INT 21h AX=", r->ax);
        err(r, 1);
        return;
    }
}

#pragma code_seg("krnl_TEXT", "CODE")
/* ---- Schutzverletzung (6.6, wie Windows 3.1) ----------------------
   Eine Ausnahme in einem Win16-Programm (oder in GUI-Code, den es
   gerade aufgerufen hat) beendete frueher die ganze Oberflaeche. Jetzt
   meldet der Kernel sie an xcpt_entry (NK_SEGCTL SEG_XCPTHND, eigener
   Stapel): die Task des Programms bzw. der Vertreter eines FX-Kunden wird
   beendet, die Hauptschleife zeigt die Meldung. Ausnahmen in der
   Hauptschleife selbst oder in einem anderen Thread (Ton) beenden die
   GUI wie bisher, mit Eintrag im GUI.LOG. */
#define XC_STK 4096
#define PT_STK 2048                     /* darunter: Stapel fuer ptr_entry */
WORD gui_ncs, ptr_sss;                  /* letztes eigenes Codesegment    */
static struct fapi_xcpt_reg xc_reg;
char __far xc_msg[200];
static const char __far xc_fmt[] =
    "%s hat eine Schutzverletzung verursacht (Ausnahme %d bei %04X:%04X, "
    "Fehlercode %04X) und wurde beendet.";
static const char __far xc_fmtg[] =
    "GUI: Ausnahme %d bei %04X:%04X (Fehlercode %04X, Task %d, Thread %d)";
static const char __far xc_log[] = "Schutzverletzung, Task ";
static const char __far xc_gui[] = "Oberfl\xE4" "che";
void gdi_xreset(void);
/* LibEntry/WEP aus der Hauptschleife: Rueckweg bei Fehlern (lib_call) */
extern void __far __cdecl Catch(void);
extern void __far __cdecl Throw(void);
#define CATCH(b)    ((WORD (__far __pascal *)(WORD FAR *))Catch)(b)
#define THROW(b, v) ((void (__far __pascal *)(WORD FAR *, WORD))Throw)(b, v)
static WORD FAR * __far lc_buf;          /* 0 = niemand faengt ab        */
short APIC _wsprintf(LPSTR out, LPCSTR fmt, ...);
void xc_arm(void)
{
    fapi_call(NK_SEGCTL, SEG_XCPTHND, 1, (WORD)(void *)&xc_reg);
}
/* Register und Stapelauszug ins GUI.LOG (wie Dr. Watson): 48 Worte ab
   SS:SP, damit sich der Aufrufer auch ohne GUITRACE finden laesst */
static const char __far xc_sfmt[] =
    "  DS %04X ES %04X SS:SP %04X:%04X:";
static const char __far xc_wfmt[] = " %04X";
static const char __far xc_rfmt[] =
    "  AX %04X BX %04X CX %04X DX %04X SI %04X DI %04X BP %04X";
static void xc_stack(struct fapi_xcpt_info FAR *i)
{
    WORD lim = lsl_(i->ss), k, n, sp = i->sp;
    WORD FAR *p = (WORD FAR *)MKFP(i->ss, sp);
    _wsprintf(xc_msg, xc_rfmt, (WORD)i->eax, (WORD)i->ebx, (WORD)i->ecx,
              (WORD)i->edx, (WORD)i->esi, (WORD)i->edi, (WORD)i->ebp);
    glogs("", xc_msg);
    n = _wsprintf(xc_msg, xc_sfmt, i->ds, i->es, i->ss, sp);
    for (k = 0; k < 48 && lim && sp + k * 2 + 1 <= lim; k++) {
        if (k && !(k & 15)) {               /* 16 Worte je Zeile          */
            glogs("", xc_msg);
            n = 0;
        }
        n += _wsprintf(xc_msg + n, xc_wfmt, p[k]);
    }
    glogs("", xc_msg);
}
void FAR gui_xcpt(struct fapi_xcpt_info FAR *i)
{
    int t = cur_task;
    /* Ausnahme im 32-Bit-Teil eines Programms: Stapel vergroessern oder
       seine Ausnahmebehandlung rufen - kehrt dann nicht zurueck, sonst
       1 = sein Stapel ist flach (SP allein sagt dann nichts)             */
    int flat = !i->thread && t >= 0 && wt[t].used && w32_task(t) && w32_xcpt(i);
    gdi_xreset();
    if (i->thread || t < 0 || !wt[t].used || wt[t].state == WT_DEAD) {
        _wsprintf(xc_msg, xc_fmtg, i->vec, i->cs, i->ip, i->err, t, i->thread);
        glogs("", xc_msg);
        if (lc_buf && t < 0 && !i->thread) {    /* LibEntry/WEP (lib_call)  */
            xc_stack(i);
            xc_msg[0] = 0;                      /* kein Meldungsfenster     */
            xc_arm();
            THROW(lc_buf, 1);
        }
        gdi_done();
        fstrncpy(fbuf, xc_msg, sizeof(fbuf));
        puts(fbuf);
        puts("\r\n");
        DosExit(255);
    }
    glogfn(xc_log, t);
    if (!flat)
        xc_stack(i);
    _wsprintf(xc_msg, xc_fmt, px_is(t) ? (LPCSTR)xc_gui : (LPCSTR)wt[t].name,
              i->vec, i->cs, i->ip, i->err);
    glogs("", xc_msg);
    xc_arm();                               /* fuer die naechste          */
    task_exit(t, 0xFF);                     /* -> Hauptschleife            */
}

/* Codesegment eines Programms liess sich nicht nachladen (np_load): CD
   oder Diskette herausgenommen, Netzlaufwerk weg. Frueher endete die ganze
   Oberflaeche. Wie Windows 3.1 fragen; -> bei Wiederholen, sonst endet nur
   das Programm (aus der Hauptschleife: LibEntry/WEP, lib_call). Der
   Tonthread kann nicht fragen, und ohne Rueckweg bleibt nur das Ende */
int mm_isthr(void);                     /* mmsystem.c                     */
void np_fail(LPCSTR path)
{
    static const char __far fmt[] =
        "%s l\xE4\xDFt sich nicht lesen.\n\nBitte die CD oder Diskette wieder "
        "einlegen und Wiederholen w\xE4hlen. Abbrechen beendet das Programm.";
    static const char __far cap[] = "Lesefehler";
    char b[240];
    int t = cur_task;
    if (!mm_isthr()) {
        _wsprintf(b, fmt, path);
        if (MessageBox(0, b, cap, 0x1015) == 4)     /* RETRYCANCEL |      */
            return;                     /* ICONHAND | SYSTEMMODAL         */
        if (t >= 0 && wt[t].used && wt[t].state != WT_DEAD)
            task_exit(t, 0xFF);         /* -> Hauptschleife               */
        if (t < 0 && lc_buf)
            THROW(lc_buf, 1);
    }
    gdi_done();
    DosExit(255);
}

unsigned lar_p(unsigned sel);           /* LAR ax,bx; Fehler 0           */
#pragma aux lar_p = 0x0F 0x02 0xC3 0x74 0x02 0x31 0xC0 \
    0x88 0xE3 0x80 0xE3 0x1A 0x80 0xFB 0x10 0x75 0x03 0x80 0xCC 0x0A \
    __parm [__bx] __value [__ax] __modify [__bx];
WORD q_sel;
void krnl_init(void)
{
    q_sel = seg_new(NWT * NQ * sizeof(MSG));
    fapi_call(NK_SEGCTL, SEG_INTHND, SELOF((void FAR *)int_entry),
              OFFOF((void FAR *)int_entry));
    fapi_call(NK_SEGCTL, SEG_NPHND, SELOF((void FAR *)np_entry),
              OFFOF((void FAR *)np_entry));
    xc_reg.ss = seg_new(PT_STK + XC_STK);
    xc_reg.sp = PT_STK + XC_STK;
    xc_reg.cs = SELOF((void FAR *)xcpt_entry);
    xc_reg.ip = OFFOF((void FAR *)xcpt_entry);
    if (xc_reg.ss) {
        WORD i;
        xc_arm();
        for (i = 1; i < 64; i++)            /* noch kein Programm geladen */
            if ((lar_p((i << 3) | 7) & 0x1800) == 0x1800)
                gui_ncs = i;
        ptr_sss = xc_reg.ss;
        fapi_call(NK_SEGCTL, SEG_PTRHND, SELOF((void FAR *)ptr_entry),
                  OFFOF((void FAR *)ptr_entry));
    }
}

#pragma code_seg("krnl16_TEXT", "W16CODE")
/* ---- Stufe 1 fuer die osFree-Programme (25.11.2026) ---- */
WORD API SetErrorMode(WORD m) { WORD o = err_mode; err_mode = m; return o; }

LPSTR API lstrcpyn(LPSTR d, LPCSTR s, short n)
{
    LPSTR r = d;
    if (n <= 0)
        return d;
    while (--n > 0 && *s)
        *d++ = *s++;
    *d = 0;
    return r;
}

#pragma code_seg("krnl_TEXT", "CODE")
/* Name ohne Pfad und Endung, gross -> buf */
static void mod_base(LPCSTR p, char *buf, short n)
{
    LPCSTR s = p, e;
    short i = 0;
    for (e = p; *e; e++)
        if (*e == '\\' || *e == '/' || *e == ':')
            s = e + 1;
    while (*s && *s != '.' && i < n - 1)
        buf[i++] = up(*s++);
    buf[i] = 0;
}

#pragma code_seg("krnl16_TEXT", "W16CODE")
/* hInstance eines geladenen Moduls: Autodata, sonst die Segmenttabelle
   (wie Windows ein Selektor > 32 - LoadLibrary < 32 hiesse Fehler) */
static WORD mod_inst(int m)
{
    return wm[m].autodata ? wm[m].seg[wm[m].autodata - 1].sel : wm[m].seg_sel;
}

/* eingebaute Module (KERNEL, USER, ...) liefern ihre Kennung; DLLs wie
   die Systemsteuerungsmodule (.CPL) laedt der Lader, ruft LibEntry (DI =
   hInstance, CX = Halde, DS = Autodata, ES:SI = 0) und gibt hInstance
   zurueck - wie Windows: 2 = nicht gefunden, 11 = kein Win16-Modul */
/* LibEntry (wa = 0) oder WEP einer DLL rufen. Aus der Hauptschleife
   (Programm noch nicht gestartet oder schon beendet) riss ein Fehler darin
   die ganze Oberflaeche mit: LCOMSTF.DLL aus dem Setup von Lotus 1-2-3 liest
   im WEP einen Block, den LSIRUN schon freigegeben hat (Ausnahme, gui_xcpt);
   DLLs einer unvollstaendigen StarOffice-Installation rufen im LibEntry
   fehlende Funktionen (w16_missing -> lib_abort, vorher Endlosschleife in
   _w16_stub). Jetzt gilt LibEntry als gescheitert bzw. das WEP als fertig.
   LibEntry kann weitere DLLs laden: jede Stufe hat ihren eigenen Rueckweg */
static WORD lib_call(void FAR *fn, WORD ds, WORD heap, WORD *wa)
{
    WORD buf[9];
    WORD FAR * volatile old = lc_buf;
    volatile WORD r = 0;
    if (cur_task >= 0)
        return wa ? (WORD)call16(fn, ds, 1, wa) : call_lib(fn, ds, heap);
    if (!CATCH(buf)) {
        lc_buf = buf;
        r = wa ? (WORD)call16(fn, ds, 1, wa) : call_lib(fn, ds, heap);
    }
    lc_buf = old;
    return r;
}
void lib_abort(void)
{
    if (lc_buf && cur_task < 0)
        THROW(lc_buf, 1);
}

static WORD lib_entry(int m)
{
    WORD ds = wm[m].autodata ? wm[m].seg[wm[m].autodata - 1].sel : 0;
    return lib_call(MKFP(wm[m].seg[wm[m].entcs - 1].sel, wm[m].entip), ds,
                    wm[m].heap, 0);
}

static char we_path[FAPI_PATHLEN];
#define ll_path we_path                  /* nie gleichzeitig in Gebrauch  */
WORD API LoadLibrary(LPCSTR name)
{
    static char b[16];
    int m;
    cd_sync();
    mod_base(name, b, sizeof(b));
    if (exp_olemod(b))          /* neu nachsehen: Das Setup von Access 2.0  */
        exp_rescan();           /* hat Microsofts OLE 2 gerade erst kopiert */
    m = exp_builtin(b);
    if (m) {
        if (exp_olemod(b))
            ole_ref(1);
        return 0x100 + m - 1;
    }
    m = w16_byname(b);
    if (m < 0 && path_find(name, ll_path, sizeof(ll_path))) {
        full_path(ll_path, fbuf, 128);
        for (m = NMOD - 1; m >= 0; m--)         /* schon geladen (Pfad)? */
            if (wm[m].used && !fstricmp(wm[m].path, fbuf))
                break;
    }
    if (m >= 0) {
        wm[m].refs++;
        return mod_inst(m);
    }
    if (!path_find(name, ll_path, sizeof(ll_path))) {
        glogs("LoadLibrary: nicht vorhanden: ", name);
        return 2;
    }
    m = w16_load(ll_path);
    if (m < 0)
        return 11;
    if (!(wm[m].flags & 0x8000u)) {             /* keine DLL            */
        w16_free(m);
        return 11;
    }
    if (wm[m].entcs && wm[m].entcs <= wm[m].nseg) {
        if (li_on && li_n < LIMAX) {        /* erst in der neuen Task   */
            wm[m].nolib = 1;
            li_m[li_n++] = (BYTE)m;
        } else if (!lib_entry(m)) {
            glogs("LibEntry gescheitert: ", name);
            tr_dump("LE");                  /* Spur (GUITRACE=1) */
            w16_free(m);
            return 0;                       /* wie Windows (R_LIB)      */
        }
    }
    return mod_inst(m);
}
WORD w16_lib_load(LPCSTR name) { return LoadLibrary(name); }

/* Freigeben: WEP rufen und das Modul loswerden, wenn keiner es mehr hat */
void API FreeLibrary(WORD h)
{
    if (IS_BMOD(h)) {
        if (exp_olemod(exp_modname(h - 0xFF)))
            ole_ref(-1);
        return;
    }
    lib_release(mod_of_inst(h));
}

BOOL API FreeModule(WORD h)                     /* KERNEL.46, Word 6 */
{
    FreeLibrary(h);
    return 1;
}

/* TOOLHELP.65 TaskFindHandle(TASKENTRY FAR *, HTASK): Angaben zu einer
   Task (Word 6 fragt die eigene ab). TASKENTRY: dwSize, hTask, hTask-
   Parent, hInst, hModule, wSS, wSP, wStackTop, wStackMinimum,
   wStackBottom, wcEvents, hQueue, szModule[10], wPSPOffset, hNext */
BOOL API TaskFindHandle(WORD FAR *te, WORD task)
{
    struct wtask *k;
    WORD i;
    task = th_in(task);
    if (!task || task > NWT || !wt[task - 1].used)
        return 0;
    k = &wt[task - 1];
    te[2] = th_out(task);
    te[3] = th_out(th_parent(task - 1));               /* hTaskParent           */
    te[4] = k->hinst;
    te[5] = k->hmod;
    te[6] = k->ss;
    te[7] = k->sp;
    te[8] = te[9] = te[10] = 0;
    te[11] = 0;                                 /* wcEvents              */
    te[12] = 0;                                 /* hQueue                */
    for (i = 0; i < 9 && k->name[i]; i++)
        ((char FAR *)(te + 13))[i] = k->name[i];
    ((char FAR *)(te + 13))[i] = 0;
    te[18] = 0x100;                             /* wPSPOffset            */
    te[19] = 0;                                 /* hNext                 */
    for (i = task; i < NWT; i++)
        if (wt[i].used) {
            te[19] = th_out(i + 1);
            break;
        }
    return 1;
}

/* Modul m einmal freigeben (FreeLibrary, beim Laden nachgeladene DLLs) */
void lib_wep(int m)
{
    WORD o = wm[m].nolib ? 0 : w16_ord_byname(m, "WEP"), ds;
    void FAR *wep = o ? w16_entry(m, o) : 0;
    if (wep) {
        static WORD wa[1];
        ds = wm[m].autodata ? wm[m].seg[wm[m].autodata - 1].sel : 0;
        wa[0] = 0;                              /* WEP_FREE_DLL         */
        lib_call(wep, ds, 0, wa);
    }
}
void lib_release(int m)
{
    if (m < 0 || m >= NMOD || !wm[m].used || !(wm[m].flags & 0x8000u))
        return;
    if (wm[m].refs > 1) {
        wm[m].refs--;
        return;
    }
    lib_wep(m);
    w16_free(m);
}

#pragma code_seg("krnl_TEXT", "CODE")
/* WinExec: Win16-Programm als neue Task, sonst ueber das FAPI (DOS-
   oder FX-Programm) in eigener Sitzung. > 31 = gestartet */
static int fstrchr_s(LPCSTR s, char c)
{
    for (; *s; s++)
        if (*s == c)
            return 1;
    return 0;
}
/* "REGEDIT [/S] datei.reg" ohne REGEDIT.EXE: AT-DOS hat kein Programm
   dafuer, die Registry fuehrt die GUI (gui/reg.c). Wie GUI /REG die Datei
   gleich eintragen - das Setup von Lotus 1-2-3 5.0 meldete sonst "error
   trying to start Regedit.exe". Nur mit Datei; ohne bleibt es ein
   Fehler wie bisher. -> 1 = erledigt */
static const char __far k_regedit[] = "REGEDIT.EXE";
static const char __far k_regimp[] = "REGEDIT (eingebaut): ";
static int we_regedit(LPCSTR a)
{
    LPCSTR b = we_path, q;
    WORD h, i;
    for (q = we_path; *q; q++)
        if (*q == '\\' || *q == ':')
            b = q + 1;
    if (fstricmp(b, k_regedit))
        return 0;
    /* Mit Datei immer selbst eintragen (Setups warten nicht auf ein
       zweites Programm), ohne Datei startet WinExec REGEDIT.EXE. */
    for (;;) {                          /* Schalter (/S, /V ...) weg     */
        while (*a == ' ')
            a++;
        if (*a != '/' && *a != '-')
            break;
        while (*a && *a != ' ')
            a++;
    }
    for (i = 0; a[i] && a[i] != ' ' && i < sizeof(fbuf) - 1; i++)
        fbuf[i] = a[i];
    fbuf[i] = 0;
    if (!i || !(h = seg_new(FAPI_PATHLEN)))
        return 0;
    {                                   /* voll machen; reg_import nimmt */
        LPSTR f = (LPSTR)MKFP(h, 0);    /* fbuf selbst                   */
        full_path(fbuf, f, FAPI_PATHLEN);
        glogfs(k_regimp, f);
        i = reg_import(f) >= 0;
    }
    seg_del(h);
    return i;
}

#ifdef CPU386
/* COMMAND.COM liegt in \DOS\MDOS des Startlaufwerks (nicht im PATH) -
   wie in CMD und im Programm-Manager auch unter "Ausfuehren", "Neuer Task"
   und aus Win16-Programmen starten. 5.x: dort ist die DOS-Box RBOX */
static const char __far k_cmdexe[] = "COMMAND.EXE";
static const char __far k_cmdcom[] = "COMMAND.COM";
static const char __far k_mdos[] = ":\\DOS\\MDOS\\COMMAND.COM";
static void we_command(void)
{
    if (fstricmp(we_path, k_cmdexe) && fstricmp(we_path, k_cmdcom))
        return;
    GetWindowsDirectory(fbuf, sizeof(fbuf));    /* Startlaufwerk         */
    we_path[0] = fbuf[0];
    fstrncpy(we_path + 1, k_mdos, sizeof(we_path) - 1);
}
#endif

/* "SETUP\SETUP16.EXE" gibt es im aktuellen Verzeichnis nicht: neben dem
   Aufrufer nachsehen. Unter Windows wechselt der Programm-Manager vor dem
   Start dorthin; "GUI D:\SETUP.EXE" aus der Befehlszeile laesst das
   Verzeichnis stehen (Hauptsetup von Visual Basic 4.0, 27.12.2026) */
static void we_rel(void)
{
    LPCSTR p;
    WORD i, k = 0;
    if (cur_task < 0 || !wt[cur_task].hmod || path_find(we_path, 0, 0))
        return;
    p = wm[wt[cur_task].hmod - HM1].path;
    for (i = 0; p[i] && i < sizeof(fbuf) - 1; i++) {
        fbuf[i] = p[i];
        if (p[i] == '\\')
            k = i + 1;
    }
    if (!k || k + fstrlen(we_path) >= sizeof(we_path))
        return;
    fstrncpy(fbuf + k, we_path, sizeof(fbuf) - k);
    if (path_find(fbuf, 0, 0))
        fstrncpy(we_path, fbuf, sizeof(we_path));
}

/* Der Lader benutzt we_path fuer die DLLs, die ein Programm oder eine DLL
   einbindet: scheitert der Start als Programm, steht dort ein anderer Name
   (WinExec mit einer DLL lieferte die zuletzt eingebundene, R_FIL) */
static char __far we_keep[FAPI_PATHLEN];
/* Programme bekommen hoechstens FAPI_ARGLEN - 1 Zeichen: ist der Pfad einer
   Datei laenger (Dateimanager, tiefe Verzeichnisse), fehlte hinten die Endung.
   Dann dorthin wechseln und nur den Namen uebergeben (30.12.2026) */
static LPCSTR we_args(LPCSTR a)
{
    WORD i, e = 0;
    if (fstrlen(a) <= FAPI_ARGLEN - 2 || a[1] != ':' || a[2] != '\\')
        return a;
    for (i = 2; a[i] && i < sizeof(fbuf) - 1; i++)
        if (a[i] == '\\')
            e = i;
    for (i = 0; i < e || i < 3; i++)            /* Stamm behaelt den \   */
        fbuf[i] = ansi2oem((BYTE)a[i]);
    fbuf[i] = 0;
    if (NK_FAILED(DosChDir(fbuf)))
        return a;
    DosSelectDisk(up(fbuf[0]) - 'A');
    cd_note();
    return a + e + 1;
}
WORD API WinExec(LPCSTR cmd, WORD show)
{
    LPCSTR a;
    short i = 0, dot = 0;
    char q = ' ';
    cd_sync();
    while (*cmd == ' ')
        cmd++;
    if (*cmd == '"')                            /* "C:\X Y\PROG.EXE" (CMD) */
        q = *cmd++;
    for (a = cmd; *a && *a != q && i < FAPI_PATHLEN - 5; a++) {
        if (*a == '.') dot = 1;
        we_path[i] = *a;
        if (*a == '/')                  /* GetModuleFileName meldet immer
                                           \, Programme suchen es darin  */
            we_path[i] = '\\';
        if (we_path[i++] == '\\') dot = 0;
    }
    if (!dot) {
        we_path[i++] = '.'; we_path[i++] = 'E'; we_path[i++] = 'X'; we_path[i++] = 'E';
    }
    we_path[i] = 0;
    if (q != ' ' && *a)
        a++;
    while (*a == ' ')
        a++;
    /* erst die Datei suchen (wie LoadModule: aktuelles Verzeichnis,
       Windows-Verzeichnis, Aufrufer, PATH), dann am Kopf erkennen: ein
       FX-Programm gleich starten - vorher versuchte der Win16-Lader jede
       Stelle, scheiterte und schrieb jedes Mal ins GUI.LOG (Rechner: 60 ms
       auf dem 386) */
    if (!fstrchr_s(we_path, '\\') && !fstrchr_s(we_path, ':')) {
#ifdef CPU386
        if (!path_find(we_path, we_path, sizeof(we_path)))
            we_command();
#else
        path_find(we_path, we_path, sizeof(we_path));
#endif
    } else if (we_path[1] == ':' && we_path[2] != '\\') {
        /* "F:SETUP.EXE": relativ zum aktuellen Verzeichnis von F: wie
           Windows voll machen - sonst startete nichts, ohne Meldung */
        full_path(we_path, fbuf, sizeof(fbuf));
        fstrncpy(we_path, fbuf, sizeof(we_path));
    } else if (we_path[0] != '\\' && !fstrchr_s(we_path, ':'))
        we_rel();
    if (we_regedit(a))
        return HI_NONE;
    a = we_args(a);
    /* wie Windows: Erfolg = hInstance der neuen Task (> 32) - das Setup
       von Office 4.3/Excel 5 wartet mit GetModuleUsage darauf (vorher fest
       33: es hielt ACMSETUP fuer beendet und loeschte dessen Dateien);
       FX-Programme haben keine hInstance, dort HI_NONE */
    if ((i = fx_kind(we_path)) <= 0) {
        fstrncpy(we_keep, we_path, sizeof(we_keep));
        i = task_start(we_path, a, show);
        if (i)
            fstrncpy(we_path, we_keep, sizeof(we_path));
        else {
            /* sendet das neue Programm schon beim Start einen Rundruf
               (SendMessage an HWND_BROADCAST), nimmt ihn der Aufrufer
               noch in WinExec an, und zwar an allen seinen Fenstern:
               Excel 5 wartet gleich danach in GetMessage nur noch auf
               die Antwort des Lernprogramms und kaeme sonst nie weiter.
               Gezielt Gesendetes bleibt liegen, bis der Aufrufer selbst
               Nachrichten holt: Access 2.0 oeffnet seinen Ratgeber nur
               dann */
            WORD hi = ts_hinst > 32 ? ts_hinst : HI_NONE;
            struct wtask *k = &wt[cur_task];
            int n;
            int user_sent_done(int t);          /* user.c */
            int user_active_task(void);         /* user2.c */
            void act_flush(int t);
            for (n = NWT - 1; n >= 0; n--)
                if (wt[n].used && wt[n].hinst == ts_hinst && !wt_main[n])
                    break;
            /* laeuft der Rundruf noch, kann er erst bei einem anderen
               Programm sein (Programm-Manager): dann liegt beim Aufrufer
               noch nichts, er muss trotzdem warten */
            if (cur_task >= 0 && n >= 0 && n != cur_task && wt[n].s_bc) {
                do {                            /* samt allem, was der  */
                    if (k->sent == 1)           /* Absender danach noch */
                        user_sent(cur_task);    /* schickt              */
                    else
                        task_yield_to_main();
                } while (k->sent == 1 ||
                         (wt[n].used && wt[n].state != WT_DEAD &&
                          (wt[n].s_bc ||
                           user_sent_done(n))));
            }
            /* hat es dabei ein Fenster gezeigt, meldet Windows den Aufrufer
               noch in WinExec ab (WM_ACTIVATE, WM_ACTIVATEAPP, WM_KILLFOCUS,
               unter Windows 3.11 mitgelesen): PowerPoint 4 meldete sonst,
               es habe die Kurzuebersicht nicht starten koennen */
            if (cur_task >= 0 && (n = user_active_task()) >= 0 && n != cur_task)
                act_flush(cur_task);
            return hi;
        }
        /* NE, aber keine Task: nie an CONHOST weiterreichen (das meldete
           irrefuehrend "Das Programm laesst sich nicht starten", Test des
           Nutzers mit MSCPYDIS.DLL). Wie LoadModule von Windows: eine DLL
           wird als Bibliothek geladen (hInstance), sonst Fehler 8 (zu
           wenig Speicher - haeufigster Grund, Einzelheiten im GUI.LOG) */
        if (i == 3)
            return LoadLibrary(we_path);
        if (i == 4) {                           /* ohne WIN16.DLL        */
            i = 20;
            goto fail;
        }
        if (i != 2 || fx_kind(we_path) == 0) {
            i = 8;
            goto fail;
        }
    }
    fx_show = (BYTE)(show + 1);                 /* wie nCmdShow (gsrv.c) */
    if (!fx_start(we_path, a)) {
        /* wie Windows: ein mit WinExec gestartetes Programm laeuft, bis
           es sein Fenster zeigt, dann kehrt WinExec zurueck - sonst
           erschien die Shell (FX, nebenlaeufig) erst nach dem naechsten
           Dialog des Aufrufers und verdeckte ihn (Setup von Office 4.3/
           Excel 5). Hoechstens 5 s. */
        if (cur_task >= 0) {
            WORD t0 = (WORD)DosQTicks();
            fx_wait = 1;
            while (fx_wait && (WORD)((WORD)DosQTicks() - t0) < 500)
                task_yield_to_main();
            fx_wait = 0;
        }
        return HI_NONE;
    }
    i = 2;
fail:
    glogs("WinExec gescheitert: ", we_path);
    return i;
}

/* WinExec mit Arbeitsverzeichnis (Programm-Manager, Eigenschaft
   "Arbeitsverzeichnis", .GRP-Kennung 8101h): wie Windows 3.1 vorher dorthin
   wechseln - das Programm findet es als aktuelles Verzeichnis vor. Nicht
   zurueckgestellt (Windows tat es auch nicht). 21.12.2026 */
short API AnsiToOem(LPCSTR a, LPSTR o);
int shell_doc(LPCSTR cmd, LPCSTR FAR *out);
int shell_dde(void);
WORD API GnExecDir(LPCSTR cmd, WORD show, LPCSTR dir)
{
    LPCSTR c;
    WORD i;
    cd_sync();
    if (dir && *dir) {
        for (i = 0; dir[i] && i < sizeof(fbuf) - 1; i++)
            fbuf[i] = dir[i];
        fbuf[i] = 0;
        AnsiToOem(fbuf, fbuf);
        if (!NK_FAILED(DosChDir(fbuf)) && fbuf[1] == ':')
            DosSelectDisk(up(fbuf[0]) - 'A');
        cd_note();
    }
    i = shell_doc(cmd, &c);                     /* Dokument (user2.c)    */
    if (i == 31)
        return 31;
    if (i) {
        if (shell_dde())                        /* Programm laeuft schon */
            return HI_NONE;
        shell_doc(cmd, &c);                     /* Puffer ist ueberholt  */
        cmd = c;
    }
    return WinExec(cmd, show);
}

/* ---- Atome: globale und lokale in einer Tabelle, jedes mit Besitzer: 0 =
   global, sonst DGROUP des Programms oder der DLL (AddAtom). Bis 27.12.2026
   teilten sich alle 128 Plaetze - Visual C++ 1.5 legt je Projekt einige
   hundert lokale Atome an und stuerzte ab, wenn AddAtom 0 lieferte. Namen
   bis 255 Zeichen wie Windows. atom_sel: Ort je Platz (0 = frei), atom_ns:
   die Eintraege [Platz][Besitzer][Zaehler][Laenge][Name] am Stueck; wird
   es eng, schiebt atom_pack die lebenden zusammen, dann waechst das
   Segment. Atom = C000h + Platz. Zahlen (MAKEINTATOM, "#123") sind ihr
   eigenes Atom. ---- */
#define NATOM   2048
#define ATOMLEN 255
#define ATOMHD  6
#define ATOMSTEP 4096u
static WORD atom_sel, atom_ns, atom_sz, atom_top;       /* top: belegte Plaetze */
static WORD atom_end;                   /* erstes freies Byte in atom_ns */
#define ATOMOFF(i) (((WORD FAR *)MKFP(atom_sel, 0))[i])
#define ATOMP(i) ((BYTE FAR *)MKFP(atom_ns, ATOMOFF(i) + 4))    /* Zaehler */
#define ATOMOWN(i) (*(WORD FAR *)MKFP(atom_ns, ATOMOFF(i) + 2))
static int atom_num(LPCSTR s, WORD FAR *v)
{
    WORD i, n = 0;
    if (SELOF(s) == 0) {                /* MAKEINTATOM: 1..BFFFh, sonst 0 */
        *v = OFFOF(s) < 0xC000u ? OFFOF(s) : 0;
        return 1;
    }
    if (s[0] != '#')
        return 0;
    for (i = 1; s[i] >= '0' && s[i] <= '9'; i++)
        n = n * 10 + (s[i] - '0');
    if (s[i])                           /* "#12x" ist ein Name (wie Wine) */
        return 0;
    *v = n < 0xC000u ? n : 0;
    return 1;
}
static short atom_look(LPCSTR s, WORD own)
{
    WORD i, k, l = fstrlen(s);
    WORD FAR *o = MKFP(atom_sel, 0);
    if (!atom_sel || l > ATOMLEN)
        return -1;
    for (i = 0; i < atom_top; i++) {
        BYTE FAR *p;
        if (!o[i])
            continue;
        p = MKFP(atom_ns, o[i]);
        if (p[5] != (BYTE)l || *(WORD FAR *)(p + 2) != own)
            continue;
        for (k = 0; k < l; k++) {
            BYTE a = p[ATOMHD + k], b = s[k];
            if (a >= 'a' && a <= 'z') a -= 32;
            if (b >= 'a' && b <= 'z') b -= 32;
            if (a != b)
                break;
        }
        if (k == l)
            return (short)i;
    }
    return -1;
}
/* lebende Eintraege nach vorn schieben; tote haben Platz FFFFh */
static void atom_pack(void)
{
    BYTE FAR *b = MKFP(atom_ns, 0);
    WORD at = ATOMHD, to = ATOMHD, n, i, k;
    while (at < atom_end) {
        n = b[at + 5] + ATOMHD;
        i = *(WORD FAR *)(b + at);
        if (i != 0xFFFFu) {
            if (to != at) {
                for (k = 0; k < n; k++)         /* nach unten: vorwaerts */
                    b[to + k] = b[at + k];
                ATOMOFF(i) = to;
            }
            to += n;
        }
        at += n;
    }
    atom_end = to;
}
/* Platz fuer n Byte in atom_ns: 1 = da */
static int atom_room(WORD n)
{
    if (atom_end + n <= atom_sz)
        return 1;
    atom_pack();
    /* mindestens ein Viertel frei lassen, sonst packt jeder Aufruf neu */
    if (atom_end + n <= atom_sz - atom_sz / 4)
        return 1;
    if (atom_sz < 0xF000u) {
        (void)*(volatile BYTE FAR *)MKFP(atom_ns, 0);   /* 5.x: ausgelagert */
        if (!NK_FAILED(fapi_call(NK_SEGCTL, SEG_REALLOC, atom_ns, atom_sz + ATOMSTEP)))
            atom_sz += ATOMSTEP;
    }
    return atom_end + n <= atom_sz;
}
static void atom_kill(WORD i)
{
    *(WORD FAR *)MKFP(atom_ns, ATOMOFF(i)) = 0xFFFFu;
    ATOMOFF(i) = 0;
    while (atom_top && !ATOMOFF(atom_top - 1))
        atom_top--;
}
/* Modul mit dieser DGROUP wird entladen (w16_free): seine Atome auch */
void atom_mod_free(WORD own)
{
    WORD i;
    if (!atom_sel || !own)
        return;
    for (i = atom_top; i--; )
        if (ATOMOFF(i) && ATOMOWN(i) == own)
            atom_kill(i);
}
static WORD atom_new(LPCSTR s, WORD own)
{
    WORD v, i, l;
    short f;
    if (atom_num(s, &v))
        return v;
    if (!*s)                                    /* wie Windows: "" -> 0  */
        return 0;
    l = fstrlen(s);
    if (l > ATOMLEN)                            /* wie Windows: zu lang  */
        return 0;
    if (!atom_sel) {
        if (!atom_ns && !(atom_ns = seg_new(ATOMSTEP)))
            return 0;
        atom_sz = ATOMSTEP;
        atom_end = ATOMHD;                      /* Ort 0 heisst frei     */
        if (!(atom_sel = seg_new(NATOM * 2)))
            return 0;
        fmemset(MKFP(atom_sel, 0), 0, NATOM * 2);
    }
    f = atom_look(s, own);
    if (f >= 0) {
        if (ATOMP(f)[0] < 255)
            ATOMP(f)[0]++;
        return 0xC000u + f;
    }
    for (i = 0; i < atom_top && ATOMOFF(i); i++)
        ;
    if (i < NATOM && atom_room(l + ATOMHD)) {
        BYTE FAR *p = MKFP(atom_ns, atom_end);
        *(WORD FAR *)p = i;
        *(WORD FAR *)(p + 2) = own;
        p[4] = 1;
        p[5] = (BYTE)l;
        fmemcpy(p + ATOMHD, s, l);
        ATOMOFF(i) = atom_end;
        atom_end += l + ATOMHD;
        if (i >= atom_top)
            atom_top = i + 1;
        return 0xC000u + i;
    }
    glog("Atomtabelle voll");
    return 0;
}
WORD atom_add(LPCSTR s) { return atom_new(s, 0); }
static WORD atom_find(LPCSTR s, WORD own)
{
    WORD v;
    short f;
    if (atom_num(s, &v))
        return v;
    f = atom_look(s, own);
    return f < 0 ? 0 : 0xC000u + f;
}
static WORD atom_del(WORD a)
{
    WORD i = a - 0xC000u;
    if (a >= 0xC000u && i < NATOM && atom_sel && ATOMOFF(i)) {
        BYTE FAR *p = ATOMP(i);
        if (p[0] < 255 && !--p[0])      /* letzter Verweis: Platz frei   */
            atom_kill(i);
        return 0;
    }
    return a < 0xC000u ? 0 : a;         /* Zahlenatome: immer Erfolg     */
}
static WORD atom_name(WORD a, LPSTR buf, short n)
{
    WORD l;
    if (!buf || n <= 0 || !a)
        return 0;
    if (a < 0xC000u) {                          /* Zahl -> "#123"        */
        static char t[8];
        WORD i = sizeof(t) - 1;
        t[i] = 0;
        do t[--i] = (char)('0' + a % 10); while ((a /= 10) && i > 1);
        t[--i] = '#';
        fstrncpy(buf, t + i, n);
        return fstrlen(buf);
    }
    if (!atom_sel || a - 0xC000u >= NATOM || !ATOMOFF(a - 0xC000u)) {
        buf[0] = 0;
        return 0;
    }
    l = ATOMP(a - 0xC000u)[1];
    if (l >= (WORD)n)
        l = n - 1;
    fmemcpy(buf, ATOMP(a - 0xC000u) + 2, l);
    buf[l] = 0;
    return l;
}
/* lokale Atome gehoeren der DGROUP des Rufers; Name und Freigabe gehen nach
   der Nummer (jede gibt es nur einmal) */
BOOL API InitAtomTable(short n) { (void)n; return 1; }
WORD API AddAtom(LPCSTR s) { return atom_new(s, get_bp2()); }
WORD API FindAtom(LPCSTR s) { return atom_find(s, get_bp2()); }
WORD API DeleteAtom(WORD a) { return atom_del(a); }
WORD API GetAtomName(WORD a, LPSTR buf, short n) { return atom_name(a, buf, n); }
WORD API GlobalAddAtom(LPCSTR s) { return atom_add(s); }
WORD API GlobalFindAtom(LPCSTR s) { return atom_find(s, 0); }
WORD API GlobalDeleteAtom(WORD a) { return atom_del(a); }
WORD API GlobalGetAtomName(WORD a, LPSTR buf, short n) { return atom_name(a, buf, n); }

/* ---- temporaere Dateien: %TEMP% (sonst Stamm des Startlaufwerks) ---- */
DWORD API GetTickCount(void);
static char tmpdir[FAPI_PATHLEN];
static void tmp_dir(void)
{
    WORD l;
    if (NK_FAILED(DosGetEnv("TEMP", tmpdir, sizeof(tmpdir))) || !tmpdir[0])
        if (NK_FAILED(DosGetEnv("TMP", tmpdir, sizeof(tmpdir))) || !tmpdir[0])
            fstrncpy(tmpdir, "C:\\", sizeof(tmpdir));
    l = fstrlen(tmpdir);
    if (l && tmpdir[l - 1] != '\\' && l + 1 < sizeof(tmpdir)) {
        tmpdir[l] = '\\';
        tmpdir[l + 1] = 0;
    }
}
BYTE API GetTempDrive(BYTE d)
{
    (void)d;
    tmp_dir();
    return (BYTE)(tmpdir[1] == ':' ? (tmpdir[0] & ~0x20) : 'C');
}
WORD API GetTempFileName(BYTE drv, LPCSTR pre, WORD uniq, LPSTR buf)
{
    WORD u = uniq, k, l, tries;
    static const char hx[] = "0123456789ABCDEF";
    tmp_dir();
    if (drv & 0x80) {                           /* TF_FORCEDRIVE: wie   */
        buf[0] = (char)(drv & 0x7F);            /* Windows 3.1 "C:~...": */
        buf[1] = ':';                           /* im aktuellen Verzeich- */
        buf[2] = 0;                             /* nis des Laufwerks. Office-
                                                   Setup wechselt erst ins
                                                   Ziel und haengt den Namen
                                                   ab Zeichen 3 an (sonst
                                                   "Pfad ... nicht erstellbar") */
    } else
        fstrncpy(buf, tmpdir, 128);
    l = fstrlen(buf);
    if (!u)
        u = (WORD)GetTickCount();
    for (tries = 0; tries < 100; tries++, u++) {
        WORD i = l, h;
        if (!u)
            u = 1;
        buf[i++] = '~';
        for (k = 0; k < 3 && pre && pre[k]; k++)
            buf[i++] = pre[k];
        for (k = 0; k < 4; k++)
            buf[i++] = hx[(u >> (12 - 4 * k)) & 15];
        fstrncpy(buf + i, ".TMP", 5);
        if (uniq)
            return u;                           /* nicht anlegen         */
        h = _lopen(buf, 0);
        if (h != 0xFFFF) {
            f_shut(h);
            continue;                           /* gibt es schon         */
        }
        h = _lcreat(buf, 0);                    /* scheitert auch, wenn  */
        if (h == 0xFFFF)                        /* die Datei offen ist   */
            continue;                           /* (Jet: zwei in einem   */
        f_shut(h);                             /* Takt) - weiterzaehlen */
        return u;
    }
    return 0;
}

#pragma code_seg("krnl16_TEXT", "W16CODE")
/* Daten aus der Instanz hinst an dieselbe Stelle im eigenen DS kopieren
   (eine zweite Instanz holt so Einstellungen der ersten) */
static short gid_impl(WORD ds, WORD hinst, WORD off, short n)
{
    if (!hinst || n <= 0)
        return 0;
    fmemcpy(MKFP(ds, off), MKFP(hinst, off), n);
    return n;
}
short API GetInstanceData(WORD hinst, WORD off, short n)
{
    return gid_impl(get_bp2(), hinst, off, n);  /* nur DS holen (s. LocalAlloc) */
}

/* ---- fuer den Datei-Manager ---- */
WORD API SetHandleCount(WORD n) { return n < 255 ? n : 255; }
/* DOS-Speicher: es gibt keinen Real Mode - ein Segment, HIWORD gilt nur
   fuer INT 21h, das ohnehin uebersetzt wird */
DWORD API GlobalDOSAlloc(DWORD n)
{
    WORD s = seg_new(n > 0xFFF0UL ? 0xFFF0U : (WORD)n);
    if (s)
        fmemset(MKFP(s, 0), 0, n > 0xFFF0UL ? 0xFFF0U : (WORD)n);
    return MAKELONG(s, s);
}
WORD API GlobalDOSFree(WORD s) { seg_del(s); return 0; }
/* grosse Zeiger: Selektoren im Abstand __AHINCR (8) */
DWORD API LongPtrAdd(DWORD p, DWORD n)
{
    DWORD o = (DWORD)LOWORD(p) + n;
    return MAKELONG(LOWORD(o), HIWORD(p) + HIWORD(o) * 8);
}

/* ---- Zeigerpruefungen wie Windows 3.1 (Excel/OLE pruefen damit jeden
   uebergebenen Zeiger): Selektor gueltig und lesbar/beschreibbar (VERR/
   VERW), Bereich innerhalb der Grenze (LSL); Huge-Bereiche ueber die
   Selektorkette (__AHINCR = 8) ---- */
#pragma aux verr_ = 0xB8 0x01 0x00 0x0F 0x00 0xE3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];
#pragma aux verw_ = 0xB8 0x01 0x00 0x0F 0x00 0xEB 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];
unsigned verr_(unsigned sel);   /* 1 = lesbar                          */
unsigned verw_(unsigned sel);   /* 1 = beschreibbar                    */
/* volle Grenze: das erste Segment eines grossen Blocks reicht ueber 64 KB,
   LSL mit 16 Bit liefert davon nur die untere Haelfte - Microsofts OLE nahm
   so kein Paket ueber 64 KB an (28.12.2026) */
#ifdef CPU386
#pragma aux lsl32_ = 0x66 0x31 0xC0         /* xor eax,eax             */ \
                     0x66 0x0F 0x03 0xC3    /* lsl eax,ebx             */ \
                     0x66 0x8B 0xD0         /* mov edx,eax             */ \
                     0x66 0xC1 0xEA 0x10    /* shr edx,16              */ \
                     __parm [__bx] __value [__dx __ax];
unsigned long lsl32_(unsigned sel);
#else
#define lsl32_(s) ((DWORD)lsl_(s))
#endif
static BOOL bad_rng(WORD sel, WORD off, DWORD cb, int wr)
{
    for (;;) {
        DWORD room;
        if (!sel || !(wr ? verw_(sel) : verr_(sel)))
            return 1;
        room = lsl32_(sel);
        if (room < off)
            return 1;
        room -= off;
        if (cb - 1 <= room)
            return 0;
        cb -= room + 1;
        sel += 8;
        off = 0;
    }
}
BOOL API IsBadReadPtr(const void FAR *p, WORD cb) { return cb && bad_rng(SELOF(p), OFFOF(p), cb, 0); }
BOOL API IsBadWritePtr(void FAR *p, WORD cb) { return cb && bad_rng(SELOF(p), OFFOF(p), cb, 1); }
BOOL API IsBadHugeReadPtr(const void FAR *p, DWORD cb) { return cb && bad_rng(SELOF(p), OFFOF(p), cb, 0); }
BOOL API IsBadHugeWritePtr(void FAR *p, DWORD cb) { return cb && bad_rng(SELOF(p), OFFOF(p), cb, 1); }
/* IsBadCodePtr wie Windows: nur ein Codesegment des Programms (LAR:
   13-14 DPL 3, 11 Code; auch ausgelagert) mit der Stelle innerhalb.
   Word 6 haelt Fensterprozeduren als Segmentnummer:Stelle in seinen Daten
   und rechnet sie nur um, wenn IsBadCodePtr sie ablehnt - 0090h ist bei
   uns ein lesbarer Kernel-Selektor (VERR allein liess ihn durch) */
#pragma aux lar_ = 0x0F 0x02 0xC3 0x74 0x02 0x31 0xC0 \
    0x88 0xE3 0x80 0xE3 0x1A 0x80 0xFB 0x10 0x75 0x03 0x80 0xCC 0x0A \
    __parm [__bx] __value [__ax] __modify [__bx];
unsigned lar_(unsigned sel);    /* LAR ax,bx; bei Fehler 0             */
BOOL API IsBadCodePtr(void FAR *p)
{
    WORD sel = SELOF(p), ar;
    if (!sel || (sel & 3) != 3)
        return 1;
    ar = lar_(sel);
    if ((ar & 0x6800u) != 0x6800u)             /* ohne Bit 15: ein ausge-
                                                   lagertes Codesegment (P = 0,
                                                   #NP holt es) gilt wie unter
                                                   Windows - Excel hielt es mit
                                                   4 MB sonst fuer eine Segment-
                                                   nummer und rechnete um */
        return 1;
    return lsl_(sel) < OFFOF(p);
}
BOOL API IsBadStringPtr(const void FAR *p, WORD cb)
{
    WORD sel = SELOF(p), off = OFFOF(p);
    DWORD lim;
    const char FAR *s = p;
    if (!cb)
        return 0;
    if (!sel || !verr_(sel) || (lim = lsl32_(sel)) < off)
        return 1;
    while (cb--) {
        if (!*s)
            return 0;
        if (OFFOF(s) == lim)
            return 1;
        s++;
    }
    return 0;
}

/* Huge-Zeiger weiterruecken (Selektorkette) */
static void FAR *hstep(void FAR *p, WORD k)
{
    WORD o = OFFOF(p) + k;
    return MKFP(SELOF(p) + (o < OFFOF(p) ? 8 : 0), o);
}
/* Stueck bis zur Segmentgrenze, hoechstens 32 KB */
static WORD hpart(void FAR *a, void FAR *b, DWORD n)
{
    DWORD m = 0x8000UL, ra = 0x10000UL - OFFOF(a), rb = 0x10000UL - OFFOF(b);
    if (ra < m) m = ra;
    if (rb < m) m = rb;
    if (n < m) m = n;
    return (WORD)m;
}
void API hmemcpy(void FAR *d, const void FAR *s, DWORD n)
{
    while (n) {
        WORD k = hpart(d, (void FAR *)s, n);
        fmemmove(d, s, k);
        d = hstep(d, k);
        s = hstep((void FAR *)s, k);
        n -= k;
    }
}
static DWORD h_rw(WORD fn, WORD h, void FAR *p, DWORD n)
{
    DWORD got = 0;
    if (!n)                                     /* 0 Byte: Groesse setzen */
        return f_rw(fn, h, p, 0) == 0xFFFF ? 0xFFFFFFFFUL : 0;
    while (n) {
        WORD k = hpart(p, p, n), r = f_rw(fn, h, p, k);
        if (r == 0xFFFF)
            return got ? got : 0xFFFFFFFFUL;
        got += r;
        if (r < k)
            break;
        p = hstep(p, k);
        n -= k;
    }
    return got;
}
DWORD API _hread(WORD h, void FAR *p, DWORD n) { return h_rw(NK_READ, h, p, n); }
DWORD API _hwrite(WORD h, const void FAR *p, DWORD n) { return h_rw(NK_WRITE, h, (void FAR *)p, n); }

WORD API GetCurrentPDB(void) { return cur_task >= 0 ? wt[cur_task].psp : 0; }
BOOL API IsTask(WORD t) { t = th_in(t); return t && t <= NWT && wt[t - 1].used; }
/* DirectedYield: die genannte Task kommt als naechste dran, nicht die im
   naechsten Platz - der Debugger in Borland C++ 4.52 haelt so das Programm
   an, bis die Oberflaeche ihre Haltepunkte gesetzt hat */
BYTE __far dy_next;                     /* Task + 1 (main.c)             */
void API DirectedYield(WORD t)
{
    t = task_nr(t);
    if (t && (int)t - 1 != cur_task)
        dy_next = (BYTE)t;
    task_yield_to_main();
}
/* NetBIOS gibt es nicht: Register-Schnittstelle, AX unveraendert */
/* LoadModule(Name, LOADPARAMS): Befehlszeile mit Laengenbyte -> WinExec */
WORD API LoadModule(LPCSTR name, void FAR *lp)
{
    static char lm_cmd[FAPI_PATHLEN + 130];
    WORD i = 0, n, show = 1;
    while (name[i] && i < FAPI_PATHLEN)
        lm_cmd[i] = name[i], i++;
    if (lp && SELOF(lp)) {
        LPCSTR c = *(LPCSTR FAR *)((BYTE FAR *)lp + 2);
        WORD FAR *sh = *(WORD FAR * FAR *)((BYTE FAR *)lp + 6);
        if (c && SELOF(c)) {
            n = (BYTE)c[0];
            lm_cmd[i++] = ' ';
            while (n-- && *++c && *c != '\r' && i < sizeof(lm_cmd) - 1)
                lm_cmd[i++] = *c;
        }
        if (sh && SELOF(sh) && sh[0] == 2)
            show = sh[1];
    }
    lm_cmd[i] = 0;
    return WinExec(lm_cmd, show);
}

/* ---- WIN87EM: Gleitkomma-Schnittstelle der Microsoft-C-Laufzeit. Der
   Rechner hat immer einen Koprozessor (287/387 oder eingebaut) - die
   Programme benutzen ihn direkt (OSFIXUPs bleiben unangewendet), es
   bleiben Verwaltungsaufrufe: __fpMath (Register, gcrt.asm), Info,
   Sichern/Laden des Zustands. Vorlage: Wine dlls/kernel/win87em.c
   (wine-20020228, X11-Lizenz) ---- */
WORD API __Win87EmInfo(void FAR *p, WORD n)
{
    WORD FAR *w = p;
    if (n < 12)
        return 1;
    w[0] = 0x0650;                              /* Version             */
    w[1] = 94;                                  /* FSAVE-Bereich       */
    w[2] = gui_ds;
    w[3] = 0;
    w[4] = 1;                                   /* 80x87 vorhanden     */
    w[5] = 0;
    return 0;
}
#pragma aux fpu_save = "fsave es:[bx]" "fwait" __parm [__es __bx];
#pragma aux fpu_rest = "frstor es:[bx]" __parm [__es __bx];
void fpu_save(void FAR *p);
void fpu_rest(void FAR *p);
WORD API __Win87EmSave(void FAR *p, WORD n) { if (n < 94) return 1; fpu_save(p); return 0; }
WORD API __Win87EmRestore(void FAR *p, WORD n) { if (n < 94) return 1; fpu_rest(p); return 0; }

WORD API GetCodeHandle(DWORD fp) { return HIWORD(fp); }
/* Datei des Moduls, an der Stelle der Ressource geoeffnet (TYPELIB liest
   die Typbibliothek einer .OLB - 190 KB - so mit _lread) */
short API AccessResource(WORD hinst, WORD hres)
{
    DWORD r;
    WORD h;
    int m;
    if (!(r = rs_of(hinst, hres)))
        return -1;
    m = HIWORD(r) - 1;
    h = f_open(wm[m].path, 0);
    if (NK_FAILED(h))
        return -1;
    if (f_seek(h, w16_res_pos(r), 0) == 0xFFFFFFFFUL) {
        h_close(h);
        return -1;
    }
    return h;
}
DWORD API SetSwapAreaSize(WORD n) { return MAKELONG(n, n); }
