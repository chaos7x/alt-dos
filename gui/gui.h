/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - gemeinsame Kopfdatei des GUI-Prozesses (docs/GUI-WIN16.md).
 *
 * Aufbau wie Windows 3.x im Standard-Modus: ein AT-DOS-Task (GUI.EXE)
 * mit einer LDT, darin alle Win16-Programme als kooperative Tasks (Wechsel
 * nur in GetMessage/PeekMessage/Yield). KERNEL, USER und GDI sind Code
 * dieses Prozesses; Win16-Programme rufen sie ueber Importe, die der Lader
 * (w16ldr.c) gegen die Tabellen in exports.c aufloest.
 *
 * Uebersetzt mit -mm -zu: Code fern, Daten nah in DGROUP, SS != DS (die
 * Exporte laufen auf dem Stapel des Programms). Adressen lokaler Variablen
 * nie als nahe Zeiger weitergeben - Warnung W112 ist ein Fehler.
 */
#ifndef GUI_H
#define GUI_H

#ifndef GUI_MAIN
#define FAPI_NO_IMPL
#endif
#include "../apps/fapi.h"
#include "../include/natapi.h"

#define FAR     __far
#define PASCAL  __pascal
#define WM_SETFONT      0x0030
#define WM_GETFONT      0x0031
#define API     __far __pascal __loadds            /* von Win16 gerufen */
#define APIC    __far __cdecl __loadds             /* ... mit cdecl (wsprintf) */
/* Fensterprozeduren der eingebauten Klassen: Programme holen sie mit
   GetWindowLong/GetClassInfo und rufen sie oft direkt (ohne
   CallWindowProc, WordPerfect 6.0) - dann mit ihrem eigenen DS */
#define WPROC   __far __pascal __loadds
/* Zeiger nach DGROUP: in Dateien mit Modell large (-ml, Win16-Zusaetze)
   muessen sie ausdruecklich nah bleiben */
#define NP      __near
typedef unsigned char  BYTE;
typedef unsigned short WORD;
typedef unsigned long  DWORD;
typedef short          BOOL;
typedef WORD           HANDLE;
typedef WORD           HWND, HDC, HINSTANCE, HGDIOBJ, HMENU, HBRUSH, HPEN, HFONT, HBITMAP;
typedef long           LONG;
typedef char FAR      *LPSTR;
typedef const char FAR *LPCSTR;
typedef void FAR      *LPVOID;
typedef struct { short left, top, right, bottom; } RECT;
typedef RECT FAR      *LPRECT;
typedef struct { short x, y; } POINT;
typedef struct { short cx, cy; } SIZE;
typedef struct { HWND hwnd; WORD message, wParam; DWORD lParam; DWORD time; POINT pt; } MSG;
typedef MSG FAR       *LPMSG;
typedef long (FAR PASCAL *WNDPROC)(HWND, WORD, WORD, DWORD);

#define MKFP(s, o)      ((void FAR *)(((WORD)(s)) :> ((void __near *)(WORD)(o))))  /* wie MK_FP; (long)-Weg wurde bei s = 0 zu DS:o */
#define SELOF(p)        ((WORD)((unsigned long)(void FAR *)(p) >> 16))
#define OFFOF(p)        ((WORD)(unsigned long)(void FAR *)(p))
#define LOWORD(l)       ((WORD)(l))
#define HIWORD(l)       ((WORD)((DWORD)(l) >> 16))
#define MAKELONG(a, b)  ((DWORD)(WORD)(a) | ((DWORD)(WORD)(b) << 16))

/* ---- gcrt.asm ---- */
void __cdecl tsw(WORD FAR *save, WORD ss, WORD sp);
void __cdecl tstart(void);
void __cdecl int_entry(void);
void __cdecl gp_entry(void);             /* #GP: w16gp.c, w16gpa.asm */
void __cdecl np_entry(void);             /* #NP: Laden bei Bedarf */
void __cdecl ptr_entry(void);            /* Mauszeiger (SEG_PTRHND)      */
void FAR gdi_ptrpoll(void);
void __cdecl xcpt_entry(void);           /* Ausnahme (SEG_XCPTHND) */
extern char __far xc_msg[200];          /* Schutzverletzung: Meldung steht an */
void __cdecl w16_stub(void);
long __cdecl call16(void FAR *fn, WORD ds, WORD nw, WORD NP *w);
long  call16f(void FAR *fn, WORD ds, WORD nw, const WORD FAR *w);   /* gsrv.c */
/* gsrv.c: eigene FX-Programme (docs/GUI-NATIV.md) */
int srv_init(void);
int srv_up(void);              /* laeuft schon eine Oberflaeche?         */
extern BYTE ex_any;            /* CMD will ein Programm starten (gsrv.c)  */
void ex_run(void);
void srv_poll(void);
void srv_idle(int ran);
extern BYTE srv_act, mm_fake;           /* gsrv.c, user.c: kurze Runde    */
DWORD API GetTickCount(void);
int  srv_pending(void);
extern BYTE nm_note;                    /* FX-Programm abgewiesen: Meldung */
int  px_waiting(int t);
int  px_ready(int t);
void px_reap(int t);
WORD px_ssel(int t);                            /* Segment des Kunden     */
extern BYTE __far gv_any;                       /* gvideo.c: Filme         */
void gv_show(int t, WORD data);
void gv_pump(void);
void gv_reap(int t);
int  px_is(int t);
int  cls_is(HWND h, LPCSTR s);
WORD px_icon(int t);
int  px_is_inst(WORD hinst);
int  fx_kind(LPCSTR path);
int  fx_start(LPCSTR path, LPCSTR args);
/* LibEntry einer DLL: DI = DS = ds, CX = Halde, ES:SI = 0 -> AX */
WORD __cdecl call_lib(void FAR *fn, WORD ds, WORD heap);
WORD __cdecl fapi_sel(WORD fn, WORD sel, WORD a1, WORD a2, WORD a3);
extern WORD ts_ax, ts_bx, ts_cx, ts_dx, ts_si, ts_di, ts_es, ts_ds, ts_ip, ts_cs;

/* ---- Hilfen (main.c) ---- */
void  fmemcpy(void FAR *d, const void FAR *s, WORD n);
void  fmemmove(void FAR *d, const void FAR *s, WORD n);
void  fmemset(void FAR *d, BYTE v, WORD n);
WORD  fstrlen(LPCSTR s);
void  fstrncpy(char FAR *d, LPCSTR s, WORD n);  /* mit 0, hoechstens n-1 */
/* reg.c: Registrierungsdatenbank */
int   reg_import(LPCSTR f);
void  reg_idle(void);
void  reg_done(void);
LONG  reg_get_str(LPCSTR path, LPCSTR name, LPSTR buf, WORD n);   /* 0 = da */
LONG  reg_set_str(LPCSTR path, LPCSTR name, LPCSTR s);           /* s 0: loeschen */
char  gui_drive(void);                  /* ini.c: Laufwerk von \DOS\GUI.EXE */
int   fstricmp(LPCSTR a, LPCSTR b);
int   fstrcmp(LPCSTR a, LPCSTR b);
void  glog(const char NP *s);                       /* GUI.LOG */
void  glogn(const char NP *s, WORD v);              /* s + hex */
void  glogs(const char NP *s, LPCSTR t);
void  gui_now(WORD FAR *o);                     /* exports.c: Datum, Zeit (DOS) */
void  glogfn(LPCSTR s, WORD v);                  /* fern: s + hex */
void  glogfs(LPCSTR s, LPCSTR t);                /* fern: s + t */
WORD  seg_new(WORD bytes);                       /* DosAllocSeg, 0 = Fehler */
void  seg_del(WORD sel);
extern WORD gui_ds;
WORD win_flags(void);                    /* GetWinFlags/__WINFLAGS (main.c) */
extern WORD gcs_lo, gcs_hi;                     /* Codeselektoren der GUI */
#define gui_code(s) (((s) | 7) >= gcs_lo && ((s) | 7) <= gcs_hi)

/* ---- Win16-Tasks (krnl.c) ---- */
#define NWT     32              /* Win16-Tasks, eigene Programme und Threads von
                                   Win32-Programmen zusammen */
#define NQ      48              /* Nachrichtenschlange je Task (Ring) */
struct wtask {
    BYTE  used, state;          /* WT_* */
    WORD  ss, sp;               /* gesichert, solange er nicht laeuft */
    WORD  hinst;                /* = Autodata-Selektor (DGROUP)       */
    WORD  hmod;                 /* Modul (w16ldr.c), 1..             */
    WORD  psp;                  /* Selektor des PSP                  */
    WORD  env;                  /* Umgebung (PSP:2Ch)                */
    WORD  dta_s, dta_o;         /* INT 21h 1Ah                        */
    WORD  qh, qt;               /* Nachrichtenschlange (Ring, TQ)     */
    WORD  rt;                   /* bis hier Mausziele geprueft (q_route) */
    BYTE  quit;                 /* WM_QUIT steht an                   */
    WORD  quitcode;
    BYTE  waiting;              /* wartet auf Nachrichten             */
    BYTE  burst;                /* Nachrichten ohne Abgabe (GetMessage) */
    /* gesendete Nachricht (SendMessage aus einem anderen Task)      */
    BYTE  sent;                 /* 1 = steht an                       */
    WORD  s_hwnd, s_msg, s_wp, s_from;
    DWORD s_lp;
    BYTE  s_dep;                /* Platz des Absenders fuer die Antwort */
    BYTE  s_out;                /* eigene Sendungen, deren Antwort fehlt */
    BYTE  in_s, in_d;           /* in Arbeit: Absender + 1, sein Platz (0:
                                   nichts oder schon beantwortet)     */
    BYTE s_bc;                  /* sendet gerade einen Rundruf          */
    BYTE  wait_reply;
    char  name[9];
    BYTE  show0;                /* WinExec-Anzeige + 1 fuers erste Hauptfenster (FX) */
    DWORD poll;                 /* zuletzt Nachrichten abgefragt (ms) */
};
#define WT_RUN  1               /* bereit                             */
#define WT_DEAD 2
extern struct wtask wt[NWT];
/* aktuelles Laufwerk und Verzeichnis je Programm (krnl.c) */
void cd_sync(void);             /* vor jedem relativen Pfad              */
void cd_note(void);             /* nach DosChDir/DosSelectDisk           */
/* Stand je Standarddialog (commdlg.c, print.c) */
struct stk { void FAR *p; WORD n; void FAR *p2; WORD n2; HWND cur; };
#define ST_PEND 0xFFFFu         /* angelegt, Fenster noch unbekannt      */
int  st_new(struct stk FAR *k);
int  st_use(struct stk FAR *k, HWND d);
void st_end(struct stk FAR *k, HWND d);
void cd_task_end(int t);
void prn_task_end(int t);       /* print.c                               */
void cd_new(int t);             /* neues Programm: wie der Aufrufer      */
/* Nachrichtenschlangen aller Tasks in einem eigenen Segment (in DGROUP
   waren es 10 KB): TQ(k) = Schlange der Task k (struct wtask *) */
extern WORD q_sel;
#define TQ(k)   ((MSG FAR *)MKFP(q_sel, (WORD)((k) - wt) * (NQ * sizeof(MSG))))
extern int  cur_task;           /* -1 = GUI selbst (Hauptschleife)    */
extern WORD main_ss, main_sp;
/* Threads von Win32-Programmen (w32thr.c) belegen wie Programme einen Platz.
   Nur Fenster, Nachrichten und Stapel gehoeren dem Thread, alles andere dem
   Programm: PROG(t) = dessen Platz (ohne Thread t selbst) */
extern BYTE __far wt_main[NWT]; /* Thread: Platz des Programms + 1, sonst 0 */
extern BYTE __far wt_slp[NWT];  /* schlaeft: TS_*, 0 = nein (geweckt)     */
extern BYTE __far wt_stop[NWT]; /* angehalten (SuspendThread)             */
extern BYTE __far wt_bg[NWT];   /* rechnet, vom Takt unterbrochen: main.c */
extern DWORD __far wt_due[NWT]; /* Ende der Frist (GetTickCount)          */
#define TS_ON   1
#define TS_MSG  2               /* auch bei Nachrichten                   */
#define TS_INF  4               /* ohne Frist                             */
extern WORD w32_nthr;           /* Threads aller Programme                */
#define PROG(t) (wt_main[t] ? wt_main[t] - 1 : (t))
int  own_task(void);            /* Platz des laufenden Programms oder -1  */
void task_leave(int t);         /* laufende Task fuer immer verlassen     */
/* split.c: Win16-Programme in eigenem Prozess (6.9) */
extern WORD mainsave[2];
extern int  xw_task;            /* Platz + 1 des Programms, das seit der  */
extern WORD xw_late;            /* Frist rechnet; Kernel: 1 Frist, 2 weg  */
void xw_own(void);
BYTE xw_want(LPCSTR path);
WORD xw_dx(void);
int  xw_ingui(int t);
WORD xw_todata(WORD sel);
extern BYTE __far xw_ld;
void xw_after(int t);
void xw_abort(void);
void xw_log(void);
void __far __cdecl xw_go(WORD FAR *save);
void task_yield_to_main(void);  /* aus einem Task zur Hauptschleife   */
void task_run(int t);           /* aus der Hauptschleife in Task t    */
void sent_reply(int t, WORD d, DWORD r);  /* Antwort auf Gesendetes */
void user_sent_wait(int t);     /* warten: Gesendetes bearbeiten/abgeben */
void ole_unloan(WORD h);        /* olerpc.c: Leihgabe frei (GlobalFree) */
extern BYTE __far ole_xpend[];  /* OLE-Querrufe je Task (olerpc.c)    */
void ole_xserve(int t);
void ole_task_end(int t);       /* ole2.c: Klassen und Querrufe der Task */
extern BYTE fx_wait;           /* WinExec wartet auf das erste Fenster (FX) */
extern BYTE fx_show;           /* WinExec: Anzeige + 1 fuer das naechste FX-Programm */
int  task_start(LPCSTR path, LPCSTR args, WORD show);
void atom_mod_free(WORD own);                   /* lokale Atome eines Moduls weg */
void user_mod_free(WORD hinst);                 /* Klassen eines Moduls weg */   /* -> 0 ok */
void task_exit(int t, WORD code);
void task_mark(int t);          /* Programm von t samt Threads: WT_DEAD */
void task_reap(int t);
int  task_of_inst(WORD hinst);
int  mod_of_inst(WORD hinst);
BOOL hook_cbt_create(HWND h, void FAR *cs);  /* u16x.c: WH_CBT */
BOOL hook_kbd(MSG FAR *m, BOOL rem);                /* WH_KEYBOARD */
void hook_kbd_posted(DWORD t);
void hook_getmsg(MSG FAR *m, BOOL rem);             /* WH_GETMESSAGE */
BOOL hook_cbt(short code, WORD wp, DWORD lp);       /* WH_CBT allgemein */
void hook_task_end(int t);                    /* Haken der Task weg */
BOOL hook_msgf(MSG FAR *m, short code);             /* WH_(SYS)MSGFILTER */
extern WORD __far hk_cwp, __far nip;                                /* u16x.c, oleip.c */
extern BYTE __far hk_cwp_skip;                      /* DispatchMessage */
void hook_cwp(HWND FAR *h, WORD FAR *m, WORD FAR *wp, DWORD FAR *lp);
void ole_menu_cwp(HWND h, WORD m, WORD wp, DWORD lp);   /* oleip.c */
void ole_menu_getmsg(MSG FAR *m);
short mod_builtin_path(WORD h, LPSTR buf, short n);   /* k16x.c */
LPCSTR exp_modname(int i);                   /* exports.c */
void th_notify(WORD id, DWORD d);            /* TOOLHELP-Meldung (thelp.c) */
void th_loadseg(int m, int s);               /* NFY_LOADSEG                */
void th_drop_task(int t);
void th_drop_sel(WORD sel);
void kx_drop_sel(WORD sel);              /* k16x.c, bei w16_free          */
void cdr_drop_sel(WORD sel);             /* krnl.c                        */
DWORD app_compat(int t);                 /* k16x.c: GetAppCompatFlags     */
#define GC_WINNT 0x01000000UL            /* unser Bit: GetWinFlags meldet NT */
void mpi_drop(WORD ds);                  /* k16x.c: Instanz ist zu Ende   */
void th_set_parent(int t, int p);
WORD th_parent(int t);
extern WORD __far tdb_sel[];            /* Selektoren der Task-Tabellen   */
WORD th_in(WORD h);                     /* HTASK -> Task + 1 (user2.c)     */
WORD task_nr(WORD h);                   /* wie th_in, 0 = keine laufende  */
WORD th_out(WORD n);                    /* Task + 1 -> HTASK (thelp.c)    */
/* wie th_out, auch ohne WIN16.DLL (Multimedia); n = laufende Task + 1 */
#define th_sel(n) (tdb_sel[(n) - 1] ? tdb_sel[(n) - 1] : (WORD)(n))
WORD win_task(HWND h);                  /* Fenster -> Task + 1            */
/* print.c: Drucker (docs/GUI-WIN16.md "Drucken") */
short prn_caps(HDC h, short i);              /* GetDeviceCaps, 8000h = kein Drucker */
void  prn_del(HDC h);                        /* DeleteDC */
HGDIOBJ prn_font(HGDIOBJ bmo, HGDIOBJ f, BYTE stock);
int   prn_face(HGDIOBJ bmo, int fc, BYTE pf);
short prn_ht(HGDIOBJ bmo, short ht, LPCSTR nm);
int   prn_isbm(HGDIOBJ bmo);                 /* Seite eines Druckers? */
HGDIOBJ gdi_pagebm(WORD w, WORD h);            /* Farbseite (print.c)   */
void  gdi_bmwhite(HGDIOBJ o);
void  gdi_rowcmy(HGDIOBJ o, WORD y, WORD x0, WORD w, BYTE FAR *c, BYTE FAR *m, BYTE FAR *ye);
BYTE FAR *gdi_bmrow(HGDIOBJ o, WORD y, WORD FAR *pitch);   /* gdi.c */
/* commdlg.c: fuer die Druckdialoge */
extern DWORD cderr;
extern BOOL cd_ret;
const BYTE FAR *cd_tpl(DWORD fl, DWORD f_tpl, DWORD f_hnd, WORD hinst,
                       LPCSTR name, const BYTE FAR *ours, WORD FAR *sel);
WORD ds_of_code(WORD sel, WORD fb);         /* DS fuer Rueckruf (krnl.c) */
void FAR *ole_data(LPCSTR mod, WORD ord);    /* IID-Daten von COMPOBJ/OLE2 (ole2.c) */
void ds_cache_clear(void);              /* Modul 0.. oder -1 */
void dos_int(void FAR *r);
void krnl_init(void);

/* ---- Lader (w16ldr.c) ---- */
#define NMOD    64              /* Word, Excel, PowerPoint, Access und Office-
                                   Manager zusammen: 29, 32 war zu knapp */
#define NDEP    15              /* DLLs, die ein Modul selbst nachlaedt */
struct w16seg { WORD sel, flags, minalloc, lazy, flen, fpos; };
                                /* fpos/flen: Stelle (Sektoren) und Laenge in
                                   der Datei; lazy: noch nie geladen
                                   (LOADONCALL). Codesegmente mit fpos laedt
                                   np_load bei #NP (neu) - auch verworfene */
struct w16mod {
    BYTE  used, refs;
    char  name[9];
    char  path[80];
    WORD  nseg, autodata, entcs, entip, ss, sp, heap, stack, flags;
    struct w16seg FAR *seg;     /* Segmenttabelle (eigenes Segment)     */
    WORD  seg_sel;
    WORD  ent_sel;              /* Kopie der Eintragstabelle (Segment)  */
    WORD  ent_len;
    WORD  res_sel, res_len;     /* Ressourcentabelle (Segment)          */
    WORD  rsh;                  /* Ausrichtung der Ressourcen           */
    BYTE  ndep;                 /* beim Laden nachgeladene DLLs (Modul) */
    BYTE  dep[NDEP];
    WORD  mdb;                  /* selbstladend: Moduldatenbank wie
                                   Windows (NE-Kopf im Speicher), hModule */
    WORD  pmdb;                 /* sonst: Moduldatenbank erst bei Bedarf
                                   (GlobalLock(hModule), w16_pmdb)     */
    BYTE  ole;                  /* importiert OLE 2 (GetModuleHandle)   */
    WORD  expver;               /* verlangte Windows-Version (NE 3Eh)   */
    BYTE  nolib;                /* LibEntry steht noch aus (task_libs)  */
    BYTE  ingui;                /* Code laeuft in der GUI (split.c)      */
};
extern struct w16mod FAR *wm;   /* NMOD Plaetze in eigenem Segment */
int   w16_init(void);
WORD  w16_pmdb(int m);              /* Moduldatenbank -> Selektor, 0 */
extern LPCSTR ld_dir;                           /* Verzeichnis beim Laden */
extern WORD   ld_dlen;
void  lib_release(int m);                        /* krnl.c: wie FreeLibrary */
int   w16_load(LPCSTR path);                     /* -> Modul 0.. oder -1 */
void  w16_free(int m);
void  w16_gc(void);                 /* Module, die sich nur gegenseitig halten */
void  lib_wep(int m);               /* krnl.c: WEP einer DLL rufen          */
/* Besitzer globaler Bloecke: 0 keiner, 1..NWT Task + 1,
   OWN_MOD + m Modul m */
#define OWN_MOD 0x40
void  own_set(WORD sel, BYTE o);     /* main.c */
BYTE  own_get(WORD sel);
BYTE  own_fl(WORD sel);
void  own_flset(WORD sel, BYTE m, WORD on);
WORD  own_mod(WORD h);                         /* Besitzer: Modul (main.c) */
extern WORD __far ownt_n;            /* so viele Selektoren sind erfasst      */
void  bm_keepfree(void);            /* gdi.c */
void  own_free(BYTE o);             /* alle Bloecke von o freigeben         */
void ls_drop(DWORD id);                 /* user2.c, Block von LoadString */
int w16_selfload(DWORD id);
void reg_drop(void);                    /* reg.c, gemerkter Schluessel  */
void rh_drop(void);                     /* w16ldr.c, offene Ressourcendatei */
DWORD w16_res_find(int m, LPCSTR type, LPCSTR name);  /* Lage<<?: s.u. */
WORD  w16_res_load(int m, DWORD id);             /* -> Selektor */
DWORD w16_res_size(DWORD id);
int   w16_res_read(DWORD id, DWORD off, WORD sel, WORD n);  /* Teil -> sel:0 */
DWORD w16_res_pos(DWORD id);
void  w16_missing(void);
int   w16_byname(LPCSTR name);                    /* geladenes Modul -> 0.. */
void FAR *w16_entry(int m, WORD ord);
int w16_const(int m, WORD ord, WORD FAR *val);
WORD  w16_ord_byname(int m, LPCSTR name);
extern BYTE w16_lazy;                            /* LOADONCALL an      */
void  seg_here(WORD s);             /* k16x.c: Codesegment laden, wenn P = 0 */
int   np_load(WORD sel, WORD ip, WORD cs);    /* #NP (gcrt np_entry) */
extern BYTE w16_on, w32_on;             /* WIN16.DLL, WIN32S.DLL geladen  */
int   w16_need(void);                   /* laden, 0 = geht nicht          */
int   w32_need(void);
void  w16_stubs(void);
extern BYTE fx_pe;                      /* gsrv.c fx_kind: Datei ist ein PE */
int   fx_kind(LPCSTR path);             /* gsrv.c                         */
void  gx_discard(void);                         /* eigene Codesegmente verwerfbar (A3) */
void  w16_patch(WORD sel);                       /* PatchCodeHandle      */
WORD  w16_lib_load(LPCSTR name);                  /* LoadLibrary (krnl.c) */

/* ---- Exporte (exports.c) ---- */
void FAR *exp_find(LPCSTR mod, WORD ord, WORD FAR *isconst);
extern BYTE w16_trace;
extern WORD win_gen;               /* aendert sich mit Lage/Sichtbarkeit */
extern WORD __far cw_gen;              /* ebenso mit Fensterstil, Ende eines Fensters */
extern WORD tr_ring[128], tr_pos, tr_dseg;
/* Spur-Kennung: Bit 15 = ohne Rueckgabe, Modul in Bit 11-14, Ordinalzahl
   in Bit 0-10 (MMSYSTEM ist Modul 8); INT 21h als F000h | AH. Ins GUI.LOG
   als Modul << 12 | Nummer. */
#define TR_ID(m, o)     (((WORD)(m) << 11) | ((o) & 0x7FF))
extern char tr_dlls[40];
#define TR_SHOW(v)      ((v) >= 0xF000u ? (v) : (((v) >> 11) & 15) << 12 | ((v) & 0x7FF))
void  tr_tasks(void);                             /* F12: offene Aufrufe je Task */
void  tr_dump(const char NP *why);                   /* Aufrufspur ins GUI.LOG */
int   exp_builtin(LPCSTR mod);                    /* 1.. oder 0 */
int   bmod_sys(LPCSTR name, int bare);    /* krnl.c: eingebautes Modul als Datei im Systemverz. */
int   exp_olemod(LPCSTR mod);                     /* COMPOBJ/OLE2/STORAGE */
void  exp_rescan(void);                         /* OLE 2: echte DLLs neu suchen */
/* Handle eines eingebauten Moduls: 100h + Nummer - 1 (bis 32 Module) */
/* Modul-Handle geladener Module: Platz + HM1. Ueber 32 wie unter Windows -
   Programme halten Werte bis 32 fuer Fehler (Borland Resource Workshop:
   "WORKLIB2.DLL nicht gefunden") */
#define HM1     33
#define IS_HMOD(h) ((h) >= HM1 && (h) < HM1 + NMOD)
/* "Gestartet" ohne eigene Instanz (FX-Programm, REGEDIT /S eingebaut, DDE):
   groesser als 32, aber weder Modul noch Selektor. Frueher 33 = HM1, also
   das erste geladene Modul: das Setup von Video fuer Windows 1.1 wartete mit
   GetModuleUsage(33) ewig auf das Ende von REGEDIT (26.12.2026) */
#define HI_NONE 0x7FF1
/* GWL_/GCL_WNDPROC fuer Win16-Programme: Fernprozeduren (gsrv.c) als
   aufrufbare Adresse (k16x.c proc_out) und zurueck */
DWORD proc_out(DWORD p);
DWORD proc_in(DWORD p);
DWORD px_pout(DWORD p);
DWORD px_pin(DWORD p);
#define IS_BMOD(h) ((h) >= 0x100 && (h) < 0x120)
void FAR *exp_ord(WORD i, WORD ord, WORD FAR *isconst);
WORD  exp_byname(WORD i, LPCSTR name);           /* 0 = unbekannt */
/* lokale Halde eines Autodata (krnl.c), Handle = Stelle */
BOOL  lh_init(WORD ds, WORD start, WORD end);
WORD  lh_alloc(WORD ds, WORD n, WORD zero);
WORD  lh_ptr(WORD ds, WORD x);
void  lh_dump(WORD ds);
void  lh_check(WORD ds);
WORD  lh_hnew(WORD ds, WORD n, WORD zero);
WORD  lh_realloc(WORD ds, WORD h, WORD n);
WORD  lh_size(WORD ds, WORD a);
void  lh_free(WORD ds, WORD a);
void  full_path(LPCSTR n, LPSTR out, WORD max);
void  f_lnote(LPCSTR s, LPCSTR l);              /* Kurzpfad -> langer Name */
/* k16x.c: grosse Bloecke (GlobalAlloc ueber 64 KB), Zeitgeber von SYSTEM */
WORD  g_huge(DWORD size);
int   dpmi31(void FAR *rv);                       /* k16x.c: INT 31h */
int   dos_int13(void FAR *rv);                    /* k16x.c: INT 13h */
int   fp_int(WORD n, WORD cs, WORD FAR *ip);      /* k16x.c: INT 34h-3Dh */
/* pal.c: Systempalette im 256-Farben-Betrieb (gdi.c ruft) */
extern DWORD __far sysp[256];
extern BYTE  __far pal_live;
extern HDC   __far pal_cur;
DWORD pal_def(BYTE i);                              /* gdi.c: feste Palette */
void  gdi_dac(WORD f, WORD n);                      /* gdi.c: DAC laden    */
void  pal_clear(void);
void  pal_touch(void);                  /* Paletteneintraege geaendert  */
BYTE  pal_near(DWORD rgb);
WORD  pal_map(WORD j, WORD k);
WORD  pal_realize(WORD j, BYTE FAR *e, WORD n, BYTE bg);
void  pal_anim(WORD j, BYTE FAR *e, WORD start, WORD n, const BYTE FAR *q, BYTE dev);
extern WORD __far sys_pal_use;                      /* pal.c: SetSystemPaletteUse */
int   pal_drop(WORD j);
void  pal_task_end(int t);
BYTE  pal_w2h(BYTE w);                  /* pal.c: Windows-Platz -> Karte */
BYTE  pal_h2w(BYTE h);                  /* ... und zurueck               */
void  pal_setuse(WORD u);               /* SetSystemPaletteUse          */
extern BYTE __far pal_syschg;           /* letztes Realisieren aenderte den DAC */
void  user_palchg(HWND h);                          /* user.c */
short user_palfg(HWND h);                           /* user2.c */
int   g_hfree(WORD h);
DWORD g_hsize(WORD h);
WORD  g_hrealloc(WORD h, DWORD size);
void  sys_timers(void);
void  ws_poll(void);                    /* wsock.c: WINSOCK */
void  ws_task_end(int t);
void  nb_poll(void);                    /* netbios.c: NetBIOSCall */
void  nb_task_end(int t);
void  joy_poll(void);                   /* mm16x.c */
void  bda_tick(void);                   /* exports.c: __0040H */
extern WORD bda_sel;
void  gui_now(WORD FAR *o);
void  bda_init(void);                   /* exports.c: Selektor 0040h */
WORD gui_tick(void);                    /* main.c: Takt ohne Kernelaufruf */
#undef DosQTicks
#define DosQTicks() gui_tick()
#ifndef CPU386
int np_give(void);                      /* w16ldr.c: Reserve hergeben     */
#endif
DWORD bda_ticks(void);                  /* exports.c: INT 1Ah AH = 0 */

/* ---- GDI (gdi.c) ---- */
/* Bildgroesse: 640x480 mit 16 Farben, mit 256 Farben ueber VESA auch
   groesser (SYSTEM.INI [display], gdi_init) */
extern short scr_w, scr_h;
#define SCR_W   scr_w
#define SCR_H   scr_h
#define SCR_WMAX 1920                   /* groesste Breite (Puffer; 32 Bit:
                                           8 Zeilen je Segment, 61.440 Byte) */
#define SCR_HMAX 1200
int  gdi_init(void);
short API GetDeviceCaps(HDC h, short i);
#ifdef CPU386
#define gdi_logmem()                                /* nur 5.x */
#else
void gdi_logmem(void);
#endif
extern BYTE lm_note;                        /* main.c: Hinweis 16 Farben */
WORD gdi_bpp(void);                         /* Bit je Punkt der Anzeige */
short API ChangeDisplay(WORD bits, WORD cx, WORD cy);   /* user.c */
int  gdi_mode(WORD bits, WORD w, WORD h);     /* Anzeige wechseln (4/8/16 Bit) */
void gdi_done(void);
WORD gdi_vfmt(void);                             /* Bilder: Format des Geraets */
void gdi_vpx(const BYTE FAR *bgr, BYTE FAR *o, WORD n);  /* B-G-R -> Punktwerte */
void gdi_vrgb(const BYTE FAR *p, BYTE FAR *bgr, WORD n); /* und zurueck          */
int  gdi_video(HDC h, const RECT FAR *r, WORD w, WORD hh, BYTE FAR * FAR *rows,
               const BYTE FAR *bi);
void gdi_flush(void);                            /* Schatten -> Karte  */
void q_purge(HWND h);                           /* Nachrichten eines Fensters */
HBITMAP gdi_dsnew(const BYTE FAR *bi, WORD use, WORD fsel, DWORD flat);
DWORD gdi_dsflat(HGDIOBJ o, BYTE FAR *hd);      /* Abschnitte von Win32        */
void gdi_dsend(WORD fsel);
void gdi_dsflush(void);                          /* DIB-Abschnitte: Bitmap -> Bits */
void gdi_cursor(short x, short y);
void gdi_setshape(WORD sel);            /* Zeigerform (cursor.c), 0 = keiner */
WORD cursor_sys(int i);                 /* eingebaute Form (IDC_* der Reihe nach) */
void cursor_init(void);
WORD API SetCursor(WORD c);
void gdi_dirty(short x0, short y0, short x1, short y1);
void gfx_fill(short x0, short y0, short x1, short y1, BYTE c);   /* ohne Clip */
void gfx_text(short x, short y, LPCSTR s, WORD n, BYTE fg, BYTE bg, BYTE opaque);
WORD gfx_textw(LPCSTR s, WORD n);
#define FONT_H  16
#define FONT_W  8
BYTE sysc(WORD i);                               /* Systemfarbe -> Nummer (desk.c) */
DWORD API GetSysColor(short i);
LONG ctl_def(HWND h, HDC dc, WORD type);         /* WM_CTLCOLOR, Vorgabe (desk.c) */
HBRUSH face_br(void);                            /* Pinsel fuer Dialoggrund (0 = Weiss) */
void sysbr_upd(void);                            /* Systemfarben geaendert (desk.c) */
void gdi_brkeep(HBRUSH b);                       /* Pinsel bleibt trotz DeleteObject */
int  dlg_is(HWND h);
BYTE rgb2c(DWORD rgb);                           /* -> Palettennummer (16: 0-15) */
HBRUSH ctl_color(HWND h, HDC dc, WORD type, const RECT FAR *rc, BYTE FAR *fg);   /* dlg.c */
void dc_clip_update(HDC h, const RECT FAR *r);  /* Bildschirmkoordinaten */
DWORD pal_rgb(BYTE i);                           /* Nummer -> RGB */
int   user_busy(void);                           /* Zeichnen steht aus */
void  user_repaint_all(void);                    /* alles neu zeichnen */
extern BYTE pend_any;                            /* etwas ungueltig (user.c) */
extern DWORD vga_rgb[16];
/* Zeichenflaeche eines DC: Ursprung + Clipping-Rechtecke (Bildschirm) */
#define NCLIP   48
struct clip { short n; RECT r[NCLIP]; };
/* ---- Desktop, Bildschirmschoner, Blinken (desk.c, GXFLAGS: fern) ---- */
extern BYTE FAR dsk_in;                          /* Eingabe kam (user_input) */
/* Einstellungen der Systemsteuerung (6.8, "Desktop") */
extern BYTE  FAR dsk_cool;              /* Alt+Tab mit Kasten             */
extern BYTE  FAR dsk_full;              /* Fenster ausgefuellt ziehen     */
extern BYTE  FAR dsk_wrap;              /* Symboltitel umbrechen          */
extern short FAR dsk_grid;              /* Raster in Punkten, 0 = aus     */
extern short FAR dsk_ic;                /* Abstand der Symbole, >= ICW    */
extern short FAR dsk_bw;                /* breiter Rahmen, Punkte         */
void dsk_snap(RECT FAR *r, BYTE e);     /* e = gezogene Kanten, 0 = alles */
void desk_init(void);
void desk_poll(void);
void desk_paint(HDC dc, struct clip FAR *c, BYTE col);
void desk_saver(void);
/* Rad, rechte und mittlere Taste (wheel.c, GXFLAGS: fern) */
extern BYTE FAR whl_on;                 /* Rasten offen: wheel_pump rufen */
extern BYTE FAR whl_ln;                 /* Zeilen je Raste, 0 = aus       */
void wheel_init(void);
void wheel_event(short x, short y, short n);
void wheel_pump(void);
void btn_event(HWND h, BYTE down, BYTE up, WORD kf, DWORD lp, short x, short y, DWORD now, int dbl);
LONG mouse_def(HWND h, WORD m, WORD wp, DWORD lp);
int  edit_menu(HWND h, DWORD lp, int ro);      /* 0 = keins (Win16-Programm)     */
void click_mark(HWND h, WORD m, DWORD lp);              /* user.c         */
void com_ini(WORD n, WORD FAR *div, BYTE FAR *lcr);
extern HWND ct_h;                                /* Fenster der Schreibmarke */
void caret_paint(int fertig);
void caret_blink(void);
void edit_blink(void);
void dlg_keep(HWND h, HWND f);
int dlg_want(HWND h, HWND f);
void clip_window(HWND h, int client, struct clip FAR *c);
void clip_sub(struct clip FAR *c, const RECT FAR *s);
void clip_isect(struct clip FAR *c, const struct clip FAR *s, short dx, short dy);
int  gdi_rgnrect(WORD h, short i, RECT FAR *r);   /* Rechteck i einer Region */
int  gdi_rgnbox(WORD h, RECT FAR *r);
HDC  dc_get(HWND h, int client, int paint);
int  win_scroll(HWND h, short dx, short dy, const RECT FAR *r, int erase, int kids);  /* Bits verschieben */
void dc_release(HDC dc);
int  dlg_dwlproc(HWND h, int set, DWORD FAR *v);   /* DWL_DLGPROC (dlg.c) */
HDC  dc_own(HWND h, int paint, WORD cc);    /* CS_OWNDC/CS_CLASSDC */
void dc_cls_drop(WORD cc);
int  dlg_w32far(HWND h, int t);     /* Dialog eines anderen Win32-Programms */
int  w32_task(int t);               /* krnl.c                               */
void dc_own_drop(HWND h);
/* Plaetze der eingebauten Fensterarten freigeben, wenn das Programm ohne
   WM_DESTROY endet (user_task_end) */
void mdi_gone(HWND h);
void dlg_gone(HWND h);
void ed_gone(HWND h);
void cb_gone(HWND h);

/* ---- MDI (mdi.c) ---- */
LONG WPROC mdi_client_proc(HWND h, WORD m, WORD wp, DWORD lp);
int  mdi_is_kid(HWND h);
void mdi_click_act(HWND kid);
int  mdi_kid_active(HWND h);

/* ---- USER (user.c) ---- */
#define NWMAX   256              /* Fenster fuer alle Programme zusammen: Griffe
                                    und Listen mit BYTE, Texte je 256 Byte
                                    (ein Segment) - mehr geht so nicht    */
struct wnd {
    BYTE   used, visible, enabled, internal;
    WORD   cls;                  /* Klasse 1..                         */
    HWND   parent, owner;
    DWORD  style, exstyle;
    RECT   wr;                   /* Fenster, Bildschirmkoordinaten     */
    RECT   cr;                   /* Client, Bildschirmkoordinaten      */
    RECT   upd;                  /* ungueltiger Bereich (Client-Koord.) */
    BYTE   need_paint, need_ncpaint, erase;
    BYTE   ncsub;                /* Rahmen nur in ncr neu (expose)      */
    BYTE   sbdone;               /* #MENU: Hintergrund schon gesichert  */
    RECT   ncr;                  /* dazu: Bereich, Bildschirmkoord.     */
    BYTE   sized;                /* Bit 0 WM_SIZE schon geschickt, dazu
                                    NCA_* und Bits in user.c            */
    int    task;                 /* Besitzer                           */
    WORD   hinst;
    WORD   id;                   /* Kind-Kennung / Menue                */
    WNDPROC proc;
    BYTE   extra[16];            /* GetWindowWord/Long ab 0            */
    WORD   z;                    /* Rang (groesser = oben)             */
    WORD   zl;                   /* Kinder: Platz in der Geschwisterliste
                                    (kleiner = vorn, GW_CHILD) - wie
                                    Windows: neue Kinder hinten        */
    HMENU  menu;                 /* Menueleiste (oberste Fenster)      */
    HMENU  sysm;                 /* GetSystemMenu: eigenes Systemmenue */
    short  sb[2][3];             /* Bildlauf waagerecht/senkrecht: min, max, Stelle */
    RECT   norm;                 /* Lage vor Minimieren/Maximieren (wie fuer MoveWindow) */
    HGDIOBJ font;                /* WM_SETFONT (0 = eingebaute Schrift) */
    BYTE   bux, buy;             /* Dialog: Basiseinheiten (0 = 8x16)   */
    WORD   dicon;                /* Symbol aus WM_QUERYDRAGICON (Klasse ohne
                                    Symbol): 0 nie gefragt, 1 keins/offen */
    WORD   uhinst;               /* hInstance aus CreateWindow (GetWindow-
                                    Word); hinst = Datensegment des Aufrufs */
    WORD   sbdis;                /* gesperrte Bildlaufpfeile (SBDIS)    */
    BYTE   look3;                /* graue Flaeche eines FX-Programms:   */
                                 /* Steuerelemente darauf vertieft      */
    BYTE   b3;                   /* Kind darauf: Rand 2 breit, vertieft */
};
/* wnd.sbdis (EnableScrollBar): gesperrte Pfeile, 1 links/oben, 2 rechts/
   unten; waagerecht Bits 0-1, senkrecht 2-3 */
#define SBDIS(w, v) ((w)->sbdis >> ((v) ? 2 : 0) & 3)
/* Einschraenkungen, die ein Programm setzt (u16y.c), die Oberflaeche
   beachtet sie nur: Mausgrenzen (ClipCursor), systemmodales Fenster, Zeichen-
   sperre (LockWindowUpdate; lk_used: seitdem wollte jemand zeichnen) */
struct ulim { RECT clip; BYTE clip_on, lk_used; int clip_t; HWND sysm, lk; };
extern struct ulim __far ulim;          /* user.c                         */
void mou_clip(short FAR *x, short FAR *y);      /* wheel.c                */
int  sysm_ok(struct wnd FAR *w);        /* wheel.c: Eingaben trotz systemmodal */
int  cls_info(short i, LPSTR nm, WORD FAR *hinst);      /* user.c, Klasse i */
WORD sys_res(void);                     /* about.c, freie Ressourcen in %  */
/* wnd.sized: Titel laut DefWindowProc(WM_NCACTIVATE); keins = nie gesagt */
#define RMAX     0x08            /* Symbol war Vollbild (wnd_state)      */
#define NCA_ON   0x20
#define NCA_OFF  0x40
#define NCA      (NCA_ON | NCA_OFF)
#define CAPH     20              /* Titelleiste                        */
#define MENUH    20              /* Menueleiste                        */
#define SBW      16              /* Bildlaufleiste                     */
#define MT_MOUSE 0x7F00          /* interne Nachrichten beim Menue     */
#define MT_KEY   0x7F01
/* Fenstertabelle in einem eigenen Segment, waechst bei Bedarf (w_grow in
   user2.c); der Selektor bleibt dabei, Zeiger auf Fenster gelten weiter */
extern struct wnd FAR *ww;
/* naechstes benutztes Fenster mit Eltern me (Versatz geprueft in user.c) */
WORD wscan_kid(struct wnd FAR *w, HWND me, WORD n);     /* -> uebrige Plaetze */
#pragma aux wscan_kid = "jcxz e" \
    "l: cmp es:[bx+6],ax" "je k" "x: add bx,122" "dec cx" "jnz l" "jmp e" \
    "k: cmp byte ptr es:[bx],0" "je x" "e:" \
    parm [es bx] [ax] [cx] value [cx] modify exact [bx cx];
extern WORD ww_n;                /* Plaetze angelegt                      */
extern WORD ww_top;              /* hoechster je belegter Platz + 1 (waechst
                                    nur) - Schleifen laufen nur bis dahin */
extern WORD ltx_sel, wx_sel;     /* Fenstertexte, Fensterbytes ab 16      */
#define LTXN 256
#define WXN  64
void wic_draw(HDC dc, short x, short y, struct wnd FAR *w);  /* Symbol */
#define ICW     72                      /* Fenster als Symbol: Breite, Hoehe  */
#define ICH     64                      /* (Bild 36, Titel bis zwei Zeilen)   */
void icon_paint(HDC dc, struct wnd FAR *w, int act);    /* mit Titel  */
int  cur_icon(HDC dc, short x, short y, WORD c);   /* cursor.c: DrawIcon   */
void cursor_ini(void);                  /* WIN.INI [Cursors] neu lesen    */
void cs_paint(struct wnd FAR *w, const RECT FAR *r, int neu); /* Alt+Tab-Feld */
int  w_grow(void);               /* 0 = kein Platz                        */
#define CLS_MAX  512             /* so weit waechst die Klassentabelle    */
/* Systemressourcen (about.c): belegte Plaetze bzw. freier Anteil in % */
WORD  cls_used(void);            /* user.c, von CLS_MAX                   */
WORD  menu_freep(void);          /* menu.c                                */
WORD  icon_freep(void);          /* icon.c                                */
WORD  gdi_freep(void);           /* gdi.c                                 */
WORD  icon_dib(const BYTE FAR *bi);     /* Symbol aus einem Icon-DIB      */
int   icon_is(WORD h);           /* Symbol? Masse in Wort 2 und 3          */
LPCSTR cls_menu(LPCSTR src, LPSTR dst, WORD n); /* Menuename der Klasse kopiert */
short cl_grow(WORD s, short n, WORD sz);    /* Klassentabelle: neue Zahl, 0 */
#define HW(i)    ((HWND)(0x4000u + ((i) << 2)))
#define WI(h)    ((((WORD)(h)) - 0x4000u) >> 2)
struct wnd FAR *wptr(HWND h);
void  w_settext(struct wnd FAR *w, LPCSTR s);      /* Fenstertext           */
LPCSTR w_text(struct wnd FAR *w);
void user_init(void);
void user_input(void);           /* Maus/Tastatur abholen, zustellen   */
void user_paint_pending(void);   /* NC zeichnen, WM_PAINT anstossen     */
int  user_task_has_work(int t);
short wnd_border(struct wnd FAR *w);
void  look3_init(struct wnd FAR *w, struct wnd FAR *p, HBRUSH bg, WORD hinst);  /* dlg.c */
void prop_drop(HWND h);                 /* user2.c */
BOOL user_get_msg(MSG FAR *m, HWND filt, WORD lo, WORD hi, int remove, int wait);
void dc_rawfill(HDC h, short x0, short y0, short x1, short y1, BYTE c);
void dc_rawtext(HDC h, short x, short y, LPCSTR s, WORD n, BYTE fg);
void dc_ptext(HDC h, short x, short y, LPCSTR s, WORD n, BYTE fg);   /* proportional */
WORD gfx_ptextw(LPCSTR s, WORD n);
void gfx_ptight(int on);                         /* enger setzen, wenn es nicht passt */
void dc_ftext(HDC h, HGDIOBJ f, short x, short y, LPCSTR s, WORD n, BYTE fg); /* Schrift f (0 = eingebaut) */
WORD gfx_ftextw(HGDIOBJ f, LPCSTR s, WORD n);
short gfx_fh(HGDIOBJ f);                         /* Zeilenhoehe der Schrift */
DWORD gfx_fbase(HGDIOBJ f);                      /* Dialog-Basiseinheiten   */
int ctl_font(HWND h, WORD m, WORD wp, DWORD lp, LONG FAR *r); /* dlg.c: WM_SET/GETFONT */
HWND API CreateWindowEx(DWORD ex, LPCSTR cname, LPCSTR title, DWORD style,
                        short x, short y, short cx, short cy, HWND parent,
                        HMENU menu, WORD hinst, LPVOID param);
BOOL API DestroyWindow(HWND h);
void API InvalidateRect(HWND h, const RECT FAR *r, BOOL erase);
LONG API DefWindowProc(HWND h, WORD m, WORD wp, DWORD lp);
LONG API DispatchMessage(const MSG FAR *m);
void API PostQuitMessage(short code);
HWND API GetParent(HWND h);
HDC  API BeginPaint(HWND h, void FAR *ps);
BOOL API EndPaint(HWND h, void FAR *ps);
HDC  ctl_bp(HWND h, WORD wp, void FAR *ps);     /* dlg.c: wie BeginPaint/EndPaint, */
void ctl_ep(HWND h, WORD wp, void FAR *ps);     /* DC in wParam geht vor          */
/* ---- Menues (menu.c) ---- */
void  menu_free(HMENU h);
void  menu_task_end(int t);
void  menu_bar_paint(HDC dc, struct wnd FAR *w);
void  menu_bar_rect(struct wnd FAR *w, RECT FAR *r);
short menu_bar_hit(struct wnd FAR *w, short x, short y);
short menu_mnemonic(HMENU h, BYTE ch);
void  menu_track(HWND h, short bar, int bykey);
HMENU API CreatePopupMenu(void);
BOOL  API AppendMenu(HMENU h, WORD fl, WORD id, LPCSTR s);
BOOL  API DestroyMenu(HMENU h);
BOOL  API DrawIcon(HDC hdc, short x, short y, WORD h);
WORD  API LoadIcon(WORD hinst, LPCSTR name);
void  wnd_raise(HWND h);                       /* oben, ohne Aktivieren */
void  zl_front(struct wnd FAR *w);              /* Kind: vorn in der Liste */
void  zl_back(struct wnd FAR *w);               /* Kind: hinten           */
void  zl_after(struct wnd FAR *w, struct wnd FAR *a);   /* hinter a       */
int   track_on(HWND h);                       /* Maus/Tasten als MT_* an h */
int   track_busy(void);
void  menu_again(HWND h, short bar);
void  menu_ncdbl(HWND h, DWORD lp);
extern BYTE ldbl;                       /* user.c: letzter Druck = Doppelklick */
void  track_off(void);
HWND  menu_owner(void);                 /* Fenster mit offenem Menue      */
void  menu_abort(HWND h);
extern BYTE mbtn;                       /* user.c: gedrueckte Maustasten */
WORD  menu_popup(HWND h, HMENU hm, short x, short y, const RECT FAR *box, int mouse);
int   menu_input_mouse(short x, short y, BYTE btn);
int   menu_input_key(WORD k);
HMENU API LoadMenu(WORD hinst, LPCSTR name);
LONG WPROC menu_pop_proc(HWND h, WORD msg, WORD wp, DWORD lp);
LONG WPROC edit_proc(HWND h, WORD msg, WORD wp, DWORD lp);
/* ---- Dialoge, Knoepfe, Listen (dlg.c) ---- */
LONG WPROC button_proc(HWND h, WORD msg, WORD wp, DWORD lp);
LONG WPROC static_proc(HWND h, WORD msg, WORD wp, DWORD lp);
LONG WPROC dlg_proc(HWND h, WORD msg, WORD wp, DWORD lp);
LONG WPROC listbox_proc(HWND h, WORD msg, WORD wp, DWORD lp);
LONG WPROC ddeprog_proc(HWND h, WORD msg, WORD wp, DWORD lp);  /* ddeprog.c */
void ddeprog_initiate(HWND client, DWORD lp);
LONG WPROC ddeml_proc(HWND h, WORD msg, WORD wp, DWORD lp);    /* ddeml.c */
LONG WPROC ole_clip_proc(HWND h, WORD msg, WORD wp, DWORD lp); /* oleclip.c */
LONG WPROC avi_wnd_proc(HWND h, WORD msg, WORD wp, DWORD lp); /* avi.c */
void ddeml_initiate(HWND client, DWORD lp);
void dde_task_end(int t);
LONG WPROC combo_proc(HWND h, WORD msg, WORD wp, DWORD lp);
void  ui_bevel(HDC dc, short l, short t, short r, short b, int down);
void  ui_sysbar(HDC dc, short x, short y, int kid);     /* menu.c: Systemfeld */
void  ui_updown(HDC dc, short x, short y);
void  ui_sunk(HDC dc, short l, short t, short r, short b);      /* user.c */
HBITMAP sys_bitmap(WORD id);
typedef BOOL (FAR *IDLGPROC)(HWND h, WORD m, WORD wp, DWORD lp);
HWND  dlg_new(HWND owner, LPCSTR title, short x, short y, short cx, short cy,
              IDLGPROC proc, WORD hinst);           /* interner Dialog     */
HWND  dlg_item(HWND d, LPCSTR cls, LPCSTR text, DWORD style, short x, short y,
               short cx, short cy, WORD id);
short dlg_run(HWND d, HWND owner);
HWND  dlg_tpl(const BYTE FAR *tpl, WORD hinst, HWND owner, IDLGPROC proc, DWORD param);
WORD  load_tpl(WORD hinst, LPCSTR name);                  /* DIALOG-Ressource -> Selektor */                   /* modal, -> EndDialog */
BOOL API IsDialogMessage(HWND d, MSG FAR *m);
BOOL API EndDialog(HWND d, short r);
HWND API GetDlgItem(HWND p, short id);
BOOL API SetDlgItemText(HWND d, short id, LPCSTR s);
short API GetDlgItemText(HWND d, short id, LPSTR s, short n);
LONG API SendDlgItemMessage(HWND p, short id, WORD m, WORD wp, DWORD lp);
BOOL API EnableWindow(HWND h, BOOL on);
BOOL API SetWindowText(HWND h, LPCSTR s);
short API GetWindowText(HWND h, LPSTR s, short n);
HWND API SetFocus(HWND h);
HWND API GetFocus(void);
BOOL API IsChild(HWND p, HWND h);
int   wmatch(const char NP *p, const char FAR *n);
short dir_fill(HWND l, WORD attr, LPCSTR spec, int combo);      /* cpl.c: LB_DIR */
short dir_list(HWND d, LPSTR spec, short id, short ids, WORD attr, int combo);
void user_task_end(int t);
long send_msg(HWND h, WORD m, WORD wp, DWORD lp);
int  gdi_paldev(void);                     /* Palettengeraet? (gdi.c) */
void parent_notify(struct wnd FAR *w, WORD m);  /* WM_PARENTNOTIFY (user.c) */
void wpos_msg(HWND h, WORD m, WORD f);          /* WM_WINDOWPOS* (dlg.c)   */
void wpos_ask(HWND h, short FAR *q);
void user_nccalc(HWND h);                       /* WM_NCCALCSIZE (user.c)  */
void sb_show(HWND h, WORD bar, int on);          /* Bildlaufleiste ein/aus */
BOOL post_msg(HWND h, WORD m, WORD wp, DWORD lp);
void kmsg_sync(void);
extern HWND desktop;
DWORD GetSysColor_c(WORD i);
void  MessageBeep_c(void);
/* ---- MMSYSTEM (mmsystem.c) ---- */
void  mm_pump(void);                             /* Hauptschleife      */
void  mm_pump_b(int busy);                       /* ebenso, Programme liefen */
void  mm_task(int t);                            /* GetMessage: Rueckrufe */
int   mm_has_work(int t);
void  mm_task_end(int t);
void  vid_task_end(int t);              /* msvideo.c                      */
void  mm_task_move(int t, int p);      /* Thread t -> Programm p         */
void  mm_task(int t);                   /* faellige Rueckrufe             */
int   mm_has_work(int t);
void  mm_beep(WORD type);
void  mm_sysnd(LPCSTR key, int sync);
int   path_find(LPCSTR name, LPSTR out, WORD n);
int   timer_due_peek(int t);
#define NTIM 32                         /* wie Windows 3.1                */
struct utimer { HWND h; WORD id, ms; int task; DWORD due; DWORD proc; };
extern struct utimer __far utm[NTIM];
/* ms -> Takte zu 10 ms, aufgerundet. Nicht (ms + 9) / 10: das laeuft ab
   65.527 ms ueber, der Zeitgeber war dann immer faellig (Monopoly, 65.535) */
#define TM_STEP(ms) ((ms) / 10 + ((ms) % 10 != 0))
extern short tm_hi;
BOOL  API ShowWindow(HWND h, short cmd);
BOOL  API ExtTextOut(HDC h, short x, short y, WORD opt, LPRECT r, LPCSTR s, WORD n, short FAR *dx);
short API SetROP2(HDC h, short r);
short API SetBkMode(HDC h, short m);
short API MessageBox(HWND owner, LPCSTR text, LPCSTR cap, WORD type);
BYTE  ansi2oem(BYTE c);
void  clip_wdestroy(HWND h);                    /* clipbd.c */
char FAR *clip_text(void);
void  lb_text(HWND h, short i, LPSTR d, WORD n);    /* dlg.c */
extern BYTE ew_down;                    /* ExitWindows: 1 aus, 2 Neustart */
int   sys_key(WORD k);                  /* Tasten vom Kernel (clipbd.c)   */
void  cad_key(void);                    /* Strg+Alt+Entf (user2.c)       */
extern WORD ewx_sel;                    /* ExitWindowsExec      */
WORD  ewx_run(void);
BYTE  oem2ansi(BYTE c);

WORD API GetWindowsDirectory(LPSTR buf, WORD n);
void  ini_sysdef(void);                          /* SYSTEM.INI anlegen    */
short API GetPrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR def,
                                  LPSTR buf, short n, LPCSTR f);

/* ---- WIN16.DLL (docs/GUI-WIN16.md "WIN16.DLL") ----
   Win16-Teile, die auch die Oberflaeche ruft (sonst nur dort benutzt).
   Solange WIN16.DLL nicht geladen ist, gilt der Wert, den sie ohne
   Win16-Programm lieferten: kein Haken, Vorgaben des DC, keine Ressource.
   In den Win16-Quellen selbst (-DW16_MOD, krnl.c, w16ldr.c) gelten die
   Makros nicht. */
DWORD hook_next(short code, WORD wp, DWORD lp);     /* u16x.c */
BOOL  hook_journal(void);                           /* nur wenn hk_jr */
BOOL  hook_jr_due(int t);
extern WORD __far hk_jr;                            /* dlg.c */
void  ddeml_initiate(HWND client, DWORD lp);        /* ddeml.c */
short gx_escape(HDC h, short e, short n, LPCSTR in);    /* g16x.c */
void  dca_get(HDC h, BYTE FAR *x);
void  dca_set(HDC h, const BYTE FAR *x);
short API GetPolyFillMode(HDC h);
short API GetStretchBltMode(HDC h);
short API GetTextCharacterExtra(HDC h);
#ifndef W16_MOD
#define hook_cbt(c, w, l)       (w16_on && hook_cbt(c, w, l))
#define hook_cbt_create(h, c)   (w16_on && hook_cbt_create(h, c))
#define hook_kbd(m, r)          (w16_on && hook_kbd(m, r))
#define hook_msgf(m, c)         (w16_on && hook_msgf(m, c))
#define hook_next(c, w, l)      (w16_on ? hook_next(c, w, l) : 0UL)
#define hook_getmsg(m, r)       (w16_on ? hook_getmsg(m, r) : (void)0)
#define hook_kbd_posted(t)      (w16_on ? hook_kbd_posted(t) : (void)0)
#define hook_task_end(t)        (w16_on ? hook_task_end(t) : (void)0)
#define ddeml_initiate(h, l)    (w16_on ? ddeml_initiate(h, l) : (void)0)
#define tr_dump(s)              (w16_on ? tr_dump(s) : (void)0)
#define tr_tasks()              (w16_on ? tr_tasks() : (void)0)
#define w16_res_find(m, t, n)   (w16_on ? w16_res_find(m, t, n) : 0UL)
#define gx_escape(h, e, n, p)   (w16_on ? gx_escape(h, e, n, p) : -1)
#define dca_get(h, x)           (w16_on ? dca_get(h, x) : dca_def(x))
#define dca_set(h, x)           (w16_on ? dca_set(h, x) : (void)0)
#define GetPolyFillMode(h)      (w16_on ? GetPolyFillMode(h) : 1)       /* ALTERNATE    */
#define GetStretchBltMode(h)    (w16_on ? GetStretchBltMode(h) : 1)     /* BLACKONWHITE */
#define GetTextCharacterExtra(h) (w16_on ? GetTextCharacterExtra(h) : 0)
#endif
#endif
