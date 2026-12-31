/* SPDX-License-Identifier: GPL-2.0-or-later */
/* WIN32S.DLL (docs/WIN32S.md): gemeinsam fuer gui/w32.c (Lader,
   Ausnahmen, Dienste fuer KERNEL32.DLL) und gui/w32api.c (Funktionen) */
#ifndef W32_H
#define W32_H
#include "gui.h"
#include "w32sys.h"

#define MF_POPUP 0x0010
#define MF_END   0x0080

#define W32_CSEG  (256 * 16)            /* Stummel der Prozeduren         */

/* Jeder Thread hat seinen eigenen Umschlag (w32thr.c): Kopf, TEB, 16-Bit-
   Stapel. Was dem Programm gehoert, steht nur im Umschlag des Hauptthreads
   (PENV, zugleich hInstance); csel, dsel, gds, lin, show und eret sind in
   beiden gleich. */
/* Kopf des Umschlags, Lage auch in w32thk.asm. 0-15 bleibt leer wie der
   Anfang eines Win16-Datensegments (Halde: ds:6) */
struct w32env {
    BYTE  null[16];
    WORD  sp;                           /* 10h 16-Bit-SP naechster Aufruf */
    WORD  dsel, csel, fsel;             /* 12h flach Daten, Code; TEB     */
    DWORD esp;                          /* 18h flacher ESP letzter Aufruf */
    WORD  gds;                          /* 1Ch                            */
    WORD  cs16;                         /* 1Eh Stummel, als Daten         */
    DWORD eret;                         /* 20h Ruecksprung im Fenster     */
    DWORD cb;                           /* 24h ESP beim letzten w32_call  */
    DWORD fn;                           /* 28h w32_entry: Ziel            */
    WORD  xl, xf;                       /* 2Ch w32msg.c: laufende         */
    WORD  xl0, xf0;                     /* 30h Nachrichten, Zwischenablage */
    WORD  cs16x, ncls;                  /* Stummel als Code, Anzahl       */
    WORD  xfc;                          /* belegt bis hier (w32_xfer)     */
    WORD  bh, names, nlen;              /* w32_far: Block; Menuenamen     */
    DWORD boff, blen;                   /* w32_far: Lage im Fenster       */
    WORD  quit, endw;                   /* PostQuitMessage, EndDialog:    */
    DWORD quitv, endv;                  /* die vollen 32 Bit              */
    WORD  cbn;                          /* GetClipboardData: letzte       */
    DWORD cbh[4];
    DWORD rbase;                        /* Modul der Ressourcen, 0 = EXE  */
    DWORD rmod[8];                      /* w32res.c                       */
    DWORD lin;                          /* lineare Adresse des Fensters   */
    DWORD stk;                          /* Stapel belegt ab hier          */
    WORD  show;
    WORD  utc;                          /* w32ut.c: laufender Aufruf      */
    WORD  mmh, snd;                     /* w32mm.c: Puffer, Klang         */
    DWORD olecb;                        /* w32ole.c: Methoden im Programm */
    WORD  skb;                          /* w32sock.c: Zwischenpuffer      */
    struct fapi_w32mem m;
    DWORD flat;                         /* Adresse des Umschlags im Fenster */
    DWORD xfb;                          /* Bereich von w32_xfer           */
    DWORD stklow;                       /* Anfang des Stapelraums         */
    DWORD cb0;                          /* cb ohne offenen Rueckruf       */
    WORD  fcw;                          /* Steuerwort der FPU (w32thr.c)  */
};
typedef DWORD (__far __cdecl *W32FN)();
struct w32imp { const char __far *name; W32FN fn; WORD n; };

/* Funktionen, die nur umgesetzte Argumente weiterreichen (w32tab.c): sig =
   Ergebnis und Argumente als Buchstaben, siehe dort */
struct w32sig { const char __far *name; void (__far __pascal *fn)(void); const char __far *sig; };
const struct w32sig __far *w32_sfind(LPCSTR dll, LPCSTR name);
DWORD w32_fast(const struct w32sig __far *g);
DWORD w32_regerr(long e);
DWORD __far __cdecl w32_sig(const struct w32sig __far *e, DWORD a0);

short APIC _wsprintf(LPSTR out, LPCSTR fmt, ...);
/* GUITRACE=2: Name, bis zu 6 Argumente und der Rufer jedes Aufrufs */
void __far __cdecl w32_trace(DWORD a0);

/* w32thk.asm */
void __cdecl __far w32_entry(void);
void __cdecl __far w32_ret(void);
void __cdecl __far w32_wproc(void);
void __cdecl __far w32_tproc(void);
void __cdecl __far w32_eproc(void);
void __cdecl __far w32_dproc(void);
void __cdecl __far w32_fproc(void);
void __cdecl __far w32_aproc(void);
void __cdecl __far w32_mproc(void);
void __cdecl __far w32_hproc(void);
void __cdecl __far w32_uproc(void);
void __cdecl __far w32_xproc(void);
long __cdecl __far w32_pcall(void FAR *fn, const WORD FAR *w, WORD n);
long __cdecl __far w32_call(DWORD proc, WORD n, const DWORD FAR *arg);
void __cdecl __far w32_go(const void FAR *regs);
void __cdecl __far w32_cpy(WORD sel, DWORD off, void FAR *p, WORD n, WORD out);
WORD __cdecl __far w32_str(WORD sel, DWORD off, void FAR *p, WORD max);

/* w32api.c: Tabellen je DLL. name leer: nur, ob es die DLL gibt.
   -> 1 gefunden, 0 fehlt, 2 DLL unbekannt */
int w32_find(LPCSTR dll, LPCSTR name, struct w32imp FAR *out);

/* w32.c: Dienste ("W32SYS") */
extern const struct w32imp __far w32_sys[];
int w32_mem(struct w32env FAR *e, WORD op, DWORD off, DWORD len);
/* Kopie von Speicher im Fenster fuer 16-Bit-Code (Kacheln, __AHINCR 8), in:
   mit Inhalt; w32_fardone gibt sie frei, out: vorher zurueckschreiben. Eine
   zur Zeit. 0 = geht nicht */
void FAR *w32_far(DWORD off, DWORD len, int in);
void w32_big(DWORD off, void FAR *p, DWORD n, int out);     /* ueber 64 KB, p gekachelt */
DWORD w32_res_addr(DWORD id, DWORD FAR *len);
void w32_fardone(int out);

/* Ergebnis r eines Win16-Aufrufs, volle 32 Bit in v, falls k (w32user.c) */
DWORD w32_wide(WORD r, WORD k, DWORD v);

/* w32msg.c */
enum { P_WND = 1, P_TIMER, P_ENUM, P_DDA, P_FONT, P_ABORT, P_MM, P_UT, P_DDE,
       P_HOOK = 0x20,                   /* + Art + 1 (w32msg.c)           */
       P_OLD = 0xFF };
DWORD w32_mkproc(DWORD proc, BYTE kind);        /* 32 -> Stummel, 0       */
DWORD w32_unproc(DWORD proc);                   /* 16 -> 32               */
short w32_co(DWORD v);                          /* Koordinate             */
LPCSTR w32_text(DWORD off, char FAR *b, WORD n);        /* Text oder Zahl */
DWORD w32_flen(DWORD off);                      /* Laenge ohne die 0      */
/* Strukturen nach Beschreibung: w WORD <-> 32 Bit, c mit Vorzeichen, l
   DWORD, x Byte <-> 16 Bit, b Byte. -> Laenge der 32-Bit-Fassung */
WORD w32_cv(const char __far *d, void FAR *p16, void FAR *p32, int to16);
void w32_get(const char __far *d, void FAR *p16, DWORD off);
void w32_put(const char __far *d, void FAR *p16, DWORD off);
DWORD w32_xfer(const void FAR *p, DWORD n);     /* Platz im Fenster, p
                                                   kopiert (0: nichts)    */
extern const struct w32imp __far w32_msgtab[];  /* USER32: Nachrichten    */

/* w32user.c: USER32, der Rest */
extern const struct w32imp __far w32_usrtab[];

/* w32gdi.c, w32dlg.c: Funktionen mit Strukturen, Bits, Griffen */
extern const struct w32imp __far w32_gditab[], __far w32_dlgtab[], __far w32_advtab[], __far w32_shltab[];

/* w32w95.c: USER32 und GDI32 fuer Programme fuer Windows 95 */
extern const struct w32imp __far w32_u95tab[], __far w32_g95tab[];

/* w32mm.c: WINMM, MPR, WINSPOOL */
extern const struct w32imp __far w32_mmtab[], __far w32_mprtab[], __far w32_spltab[];
DWORD w32_mmhdr(WORD m, DWORD lp);              /* WAVEHDR, MIDIHDR       */
void  w32_mmsync(void);                         /* Zustand der Puffer     */

/* w32dde.c: DDEML */
extern const struct w32imp __far w32_ddetab[];

/* w32ole.c: OLE 2 */
extern const struct w32imp __far w32_oletab[];
void w32_ole_end(int t);

/* w32sock.c: Sockets fuer WSOCK32.DLL */
extern const struct w32imp __far w32_socktab[];

/* w32thr.c: Threads, Warten, Objekte mit Namen */
DWORD __far __cdecl w32_Thr(DWORD op, DWORD a, DWORD b);
DWORD __far __cdecl w32_Obj(DWORD op, DWORD a, DWORD b);
void w32_pipe_end(int t);                       /* w32pipe.c             */
DWORD __far __cdecl w32_Pipe(DWORD op, DWORD a, DWORD b);
void w32_obj_end(int t);                        /* Programm (oder Thread) */
DWORD w32_wpost(HWND h, WORD m, DWORD w, DWORD l);      /* 32-Bit-wParam: */
DWORD w32_wtake(HWND h, WORD m, WORD w, DWORD l, int del);      /* merken */

/* w32file.c: lange Dateinamen */
DWORD __far __cdecl w32_Ent(DWORD n0);
DWORD __far __cdecl w32_CurDir(DWORD d);
DWORD __far __cdecl w32_Vol(DWORD d);
DWORD __far __cdecl w32_Exec(DWORD show);
DWORD __far __cdecl w32_alive(DWORD h);        /* laeuft die Task mit hInstance h? */
DWORD __far __cdecl w32_HInfo(DWORD h, DWORD set);

/* w32ut.c: Universal Thunk */
DWORD __far __cdecl w32_UtReg(DWORD u);
DWORD __far __cdecl w32_UtCall(DWORD u);
DWORD __far __cdecl w32_UtFree(DWORD lib);

/* w32res.c: Ressourcen fuer die Win16-Funktionen (gui/w16ldr.c) */
DWORD w32_res_find(int m, LPCSTR type, LPCSTR name);
DWORD w32_res_size(DWORD id);
WORD  w32_res_load(DWORD id);
int   w32_res_read(DWORD id, DWORD off, WORD sel, WORD n);
WORD  w32_dlg16(DWORD off);                     /* DLGTEMPLATE im Fenster */
WORD  w32_menu16(DWORD off);                    /* MENUITEMTEMPLATE...    */

/* Halde von KERNEL32.DLL (Griffe des Programms) */
DWORD w32_galloc(WORD fl, DWORD n);
DWORD w32_glock(DWORD h);
void  w32_gunlock(DWORD h);
DWORD w32_gsize(DWORD h);
void  w32_gfree(DWORD h);

extern WORD __far w32_tenv[NWT];        /* Umschlag je Platz              */
#define ENV ((struct w32env FAR *)MKFP(w32_tenv[cur_task], 0))
#define PENV ((struct w32env FAR *)MKFP(wt[cur_task].hinst, 0))
#define GET(off, p, n) w32_cpy(ENV->dsel, off, p, n, 0)
#define START ((struct w32start FAR *)MKFP(wt[cur_task].hinst, W32E_START))
#define PUT(off, p, n) w32_cpy(ENV->dsel, off, (void FAR *)(p), n, 1)
#endif
