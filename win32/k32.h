/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL fuer Win32s auf AT-DOS 6.8 (docs/WIN32S.md) - gemeinsame
 * Kopfdatei. 32-Bit-Code (wcc386), je Programm eine eigene Kopie im
 * Fenster, ohne Laufzeitbibliothek. Was das System braucht, geht ueber die
 * Sys...-Funktionen (include/w32sys.h) an WIN32S.DLL; der Rest (Lader,
 * Speicher, Ausnahmen, Zeichensaetze) haengt an nichts von 6.x und ist
 * fuer 7.0 gedacht.
 *
 * K32 vor einer Funktion: Export (tools/w32exp.py). Funktionen, die nur
 * weiterreichen, stehen nicht hier, sondern in gui/w32api.c.
 */
#ifndef K32_H
#define K32_H

#define STRICT 1
#include <stdarg.h>
#include <windef.h>
#undef  DECLSPEC_IMPORT                 /* wir sind KERNEL32              */
#define DECLSPEC_IMPORT
#include <winbase.h>
#include <winnls.h>
#include <wincon.h>
#undef GetEnvironmentStrings            /* beide Namen sind Exporte       */
#undef OUT
#include "../include/w32sys.h"

#define K32
#define SW_SHOWNORMAL 1
#define EXCEPTION_EXECUTE_HANDLER    1  /* sonst in excpt.h               */
#define EXCEPTION_CONTINUE_SEARCH    0
#define EXCEPTION_CONTINUE_EXECUTION (-1)
VOID WINAPI RtlCaptureContext(PCONTEXT c);
#undef RtlMoveMemory                    /* winnt.h: Makros auf memcpy ...  */
#undef RtlFillMemory
#undef RtlZeroMemory
VOID WINAPI RtlMoveMemory(VOID *d, const VOID *s, SIZE_T n);

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;

/* W32M_* aus include/fapi_abi.h (dort 16-Bit-Kopf) */
#define M_COMMIT 0
#define M_FREE   1
#define M_RW     2
#define M_RO     3
#define M_NONE   4

u32  WINAPI SysFind(const char *dll, const char *name, struct w32find *f);
u32  WINAPI SysMem(u32 op, u32 off, u32 len);
u32  WINAPI SysDos(struct w32regs *r);
void WINAPI SysInfo(void);
u32  WINAPI SysEnv(void);
void WINAPI SysFault(u32 code, u32 eip, u32 addr);
void WINAPI SysFail(const char *text);
void WINAPI SysLog(const char *text);
void WINAPI SysExit(u32 rc);
u32  WINAPI SysDriveType(u32 d);
u32  WINAPI SysAlive(u32 h);
u32  WINAPI SysVer(void);
u32  WINAPI SysEnt(u32 n);
u32  WINAPI SysCurDir(u32 d);
u32  WINAPI SysVol(u32 d);
u32  WINAPI SysExec(u32 show);
u32  WINAPI SysHInfo(u32 h, u32 set);
u32  WINAPI SysThr(u32 op, u32 a, u32 b);
u32  WINAPI SysObj(u32 op, u32 a, u32 b);
u32  WINAPI SysPipe(u32 op, u32 a, u32 b);
u32  WINAPI SysUtReg(struct w32ut *u);
u32  WINAPI SysUtCall(struct w32ut *u);
u32  WINAPI SysUtFree(u32 lib);

#define START   ((struct w32start *)(W32_ENV + W32E_START))
#define SPATH   ((char *)START->path)
#define SCMD    ((char *)START->cmd)
#define IOBUF   ((char *)(W32_ENV + W32E_IO))
#define REGS    ((struct w32regs *)(W32_ENV + W32E_REGS))
#define DTA     ((u8 *)(W32_ENV + W32E_DTA))
#define INFO    ((struct w32info *)IOBUF)

/* Zeichenketten (k32str.c) */
u32  slen(const char *s);
void ord_name(char *d, u32 n);             /* "#123"                         */
char *scpy(char *d, const char *s, u32 max);        /* -> d, immer mit 0  */
int  sicmp(const char *a, const char *b);           /* ohne Gross/klein   */
void mcpy(void *d, const void *s, u32 n);
void mset(void *d, int c, u32 n);
#pragma aux mcpy = "mov eax,ecx" "shr ecx,2" "rep movsd" "mov ecx,eax" "and ecx,3" "rep movsb" \
    __parm [__edi] [__esi] [__ecx] __modify [__eax];
#pragma aux mset = "rep stosb" __parm [__edi] [__eax] [__ecx];
/* 64 durch 32 Bit: *h:*l / d -> Rest */
u32  div64(u32 *h, u32 *l, u32 d);

/* Fehler */
void err(u32 code);
BOOL fail(u32 code);                    /* setzt den Fehler, -> FALSE     */

/* k32mem.c */
void mem_init(void);
void mem_map(u32 base, u32 size, u8 prot);          /* Vorhandenes eintragen */
extern HANDLE heap0;
void *zalloc(u32 n);
u32  heap_len(const void *p);           /* Block der Halde ab p, 0 = keiner */

/* k32ldr.c */
struct mod {
    struct mod *next;
    u32  base, size;
    u32  entry, rsrc, tls;              /* Adressen, 0 = keine            */
    u16  refs, flags;                   /* MF_*                           */
    int  tlsidx;
    char path[MAX_PATH], name[16];      /* name: Grossbuchstaben ohne .DLL */
};
#define MF_EXE    1
#define MF_INIT   2                     /* DllMain lief                   */
#define MF_BRIDGE 4                     /* USER32 ...: nur in WIN32S.DLL  */
#define MF_NOTHR  8                     /* DisableThreadLibraryCalls      */
#define MF_OWN    16                    /* unsere (tools/petrim.py): Takt
                                           unterbricht sie nicht          */
extern struct mod *mods;
struct mod *mod_of(HMODULE h);          /* 0 = das Programm selbst        */
struct mod *mod_at(u32 addr);
void ldr_exit(void);
struct thr;
BOOL ldr_tls(struct thr *t);            /* __declspec(thread) eines neuen */
void ldr_thread(struct thr *t, u32 why);        /* DLL_THREAD_...         */

/* k32thr.c: Threads. Der laufende steht im TEB */
struct thr {
    struct thr *next;
    u32  id, block;                     /* Kennung; Stapel samt Umschlag  */
    u32  refs, rc, susp;                /* Griffe; Ergebnis; angehalten   */
    int  prio;
    u8   ended, main, wall;
    int  pulse;                         /* >= 0: PulseEvent traf diesen   */
    const struct hnd *wo;               /* wartet auf wn Objekte (Kopien der
                                           Griffe, wait in k32thr.c)      */
    u32  wn;
    CRITICAL_SECTION *wcs;
    u32  fn, arg;
    void *dir[64];                      /* FS:[2Ch], __declspec(thread)   */
    u32  val[64];                       /* TlsSetValue                    */
};
#define THR ((struct thr *)fs_get(W32T_THR))
extern struct thr *thrs;
void thr_init(void);
void thr_unref(struct thr *t);
void obj_unref(void *o);
void obj_ref(void *o);
#define FL_INH 0x80                     /* struct hnd.fl: Kinder erben ihn */
u32  obj_list(u16 *o, u32 max);         /* vererbbare Ereignisse & Co.: je 4
                                           Worte Griff, Art, Kennung -> n */
void obj_take(const u16 *o);            /* einen davon im Kind anlegen    */
void ldr_lock(BOOL on);                 /* wie der "loader lock"           */
void ldr_free(void);
FARPROC k32_user(LPCSTR n);             /* k32w95.c: USER32               */
u32  __cdecl thr_may(u32 eip);
void __cdecl thr_tick(void);            /* k32asm.asm: SEG_W32TICK        */

/* k32seh.c, k32asm.asm */
void WINAPI KiDispatch(EXCEPTION_RECORD *r, CONTEXT *c);
void __cdecl ctx_run(const CONTEXT *c); /* kehrt nicht zurueck            */
u32  __cdecl call_handler(EXCEPTION_RECORD *r, void *frame, CONTEXT *c, void **disp,
                          void *handler, void *guard);
u32  __cdecl call4(void *fn, u32 a, u32 b, u32 c);  /* DllMain, TLS: ESP
                                           danach wie vorher              */
u32  fs_get(u32 off);
void fs_set(u32 off, u32 v);
#pragma aux fs_get = "mov eax,fs:[edx]" __parm [__edx] __value [__eax];
#pragma aux fs_set = "mov fs:[edx],eax" __parm [__edx] [__eax];

/* k32file.c */
struct hnd;
void file_close(struct hnd *p);
void file_init(void);
BOOL dos(u32 ax, u32 bx, u32 cx, u32 dx);  /* INT 21h, REGS -> Erfolg     */
void a2o(char *d, const char *s, u32 max);  /* ANSI -> OEM                */
void o2a(char *s);
char *path_in(const char *p, u32 ofs);  /* ANSI-Pfad nach IOBUF + ofs als
                                           OEM, / -> \                    */

/* k32misc.c */
void misc_init(void);
HANDLE h_new(int type, u32 v);          /* Griff, 0 = voll                */
struct hnd { u8 type, refs, fl; u8 sig; u32 v; void *p; };
HANDLE h_put(HANDLE h, int type);       /* genau dieser Griff, 0 = belegt */
struct hnd *h_get(HANDLE h, int type);  /* type 0: jeder; 0 = falsch      */
enum { H_FREE, H_FILE, H_FIND, H_MAP, H_EVENT, H_MUTEX, H_SEM, H_PROC, H_THREAD, H_PIPE };
const char *env_get(const char *name);  /* 0 = nicht gesetzt              */
extern char win_dir[80], sys_dir[80];

/* k32pipe.c */
#define PIPE_MS 20                      /* so oft nachsehen               */
BOOL pipe_read(HANDLE h, void *b, u32 n, LPDWORD done);
BOOL pipe_write(HANDLE h, const void *b, u32 n, LPDWORD done);
HANDLE pipe_dup(const struct hnd *p);
void pipe_close(const struct hnd *p);
u32  pipe_run(const HANDLE *h, const char *ev, BOOL inh);
u32  proc_rc(u32 v);
HANDLE pipe_inh(int i);

/* k32nls.c */
void nls_init(void);
u16  a2w(u8 c);
int  w2a(u16 w, const u16 *tab);
u16  up_w(u16 c);
u16  lo_w(u16 c);
const u16 *cp_tab(u32 cp);              /* 80h-FFh, 0 = unbekannt         */
#endif
