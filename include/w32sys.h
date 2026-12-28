/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s (6.8): Grenze zwischen KERNEL32.DLL (win32/, 32 Bit) und
 * WIN32S.DLL (gui/w32.c, gui/w32api.c, 16 Bit) - docs/WIN32S.md.
 *
 * Fenster eines Programms (64 MB, Adressen darin):
 *   00010000  frei fuer EXE, DLLs, VirtualAlloc
 *   03E00000  Stapel, waechst nach unten in vorgemerkten Raum
 *   03F00000  KERNEL32.DLL
 *   03FE0000  Stummel fuer die Importe von KERNEL32.DLL
 *   03FF0000  Umschlag: derselbe Speicher mit einem 16-Bit-Selektor
 */
#ifndef W32SYS_H
#define W32SYS_H

#define W32_WIN         0x04000000UL
#define W32_STKTOP      0x03F00000UL    /* Ende des Stapels               */
#define W32_K32BASE     0x03F00000UL
#define W32_STUBS       0x03FE0000UL
#define W32_ENV         0x03FF0000UL

/* im Umschlag */
#define W32E_TEB        0x0400          /* FS:0, 1 KB                     */
#define W32E_START      0x0800          /* struct w32start                */
#define W32E_DTA        0x0F00          /* INT 21h 4Eh/4Fh                */
#define W32E_IO         0x1000          /* Puffer fuer SysDos, SysInfo    */
#define W32E_IOSZ       0x4000
#define W32E_STK        0x5000          /* darueber: 16-Bit-Stapel        */

/* im TEB, ueber dem, was Programme davon kennen */
#define W32T_ENV        0x100           /* Wort: Umschlag des Threads     */
#define W32T_THR        0x104           /* struct thr (win32/k32thr.c)    */

/* Aufruf einer 16-Bit-Funktion aus dem Fenster (gui/w32thk.asm):
     mov eax, Zahl der Argumente
     mov ecx, Fernzeiger
     call far w32_entry
     ret  Zahl * 4                                                        */
#define W32_STUBSZ      20

struct w32start {                       /* von w32_load an KrnlStart      */
    unsigned long  exe_base, exe_size;  /* Wunschadresse, Laenge          */
    unsigned long  stk_low;             /* Anfang des Stapelraums         */
    unsigned long  k32_size;
    unsigned long  dispatch;            /* <- KrnlStart: Ausnahmen        */
    unsigned short show, tid;
    unsigned short pad1, entry_ofs, entry_sel;      /* fuer Stummel       */
    unsigned short pad;
    unsigned long  tick;                /* <- KrnlStart: SEG_W32TICK      */
    /* <- KrnlStart: GlobalAlloc, -Lock, -Unlock, -Size, -Free            */
    unsigned long  galloc, glock, gunlock, gsize, gfree;
    char path[260];                     /* CP der Dateinamen (OEM)        */
    char cmd[512];                      /* ANSI                           */
};

struct w32regs {                        /* SysDos: INT 21h, DS = ES =
                                           Umschlag, steht in W32E_IO - 32 */
    unsigned short ax, bx, cx, dx, si, di, ds, es, cf;
};
#define W32E_REGS       (W32E_IO - 32)

/* Threads (gui/w32thr.c, win32/k32thr.c): SysThr(Auftrag, a, b) */
struct w32thrnew {                      /* Speicher eines neuen Threads,  */
    unsigned long low, top;             /* nur vorgemerkt: Stapel,        */
    unsigned long xfer, env;            /* je 64 KB: w32_xfer, Umschlag   */
    unsigned long entry, param;         /* stdcall entry(param)           */
};
#define W32T_NEW        0               /* a = struct w32thrnew -> Kennung */
#define W32T_EXIT       1               /* kehrt nicht zurueck            */
#define W32T_WAIT       2               /* a = ms, b = 1: auch Nachrichten */
#define W32T_WAKE       3               /* a = Kennung                    */
#define W32T_STOP       4               /* a = Kennung (0: alle anderen des
                                           Programms), b = 1 anhalten     */
#define W32T_KILL       5               /* a = Kennung                    */
#define W32T_REAP       6               /* beendete Threads aufraeumen    */
#define W32T_TICK       7               /* 1 = abgeben erlaubt            */
#define W32T_FPU        8               /* 1 = es gibt eine (Emulator)    */
#define W32T_YIELD      9               /* nur abgeben (nach TICK)        */
/* Objekte mit Namen, ueber alle Programme: SysObj(Auftrag, a, b) */
struct w32obj { unsigned long type, sig, cnt, max; char name[128]; };
#define W32O_OPEN       0               /* a = struct w32obj, b = 1: anlegen
                                           -> Nr + 1, | 100h gab es schon,
                                           0 fehlt, FFFFh andere Art      */
#define W32O_CLOSE      1               /* a = Nr                         */
#define W32O_DUP        2
#define W32O_TRY        3               /* a = Nr, b = 1 nehmen -> 0, 1, 2
                                           (Mutex: Besitzer endete)       */
#define W32O_SET        4               /* Ereignis: b = 0, 1, 2 (Pulse)  */
#define W32O_REL        5               /* Mutex, Semaphore (b = Anzahl) ->
                                           voriger Stand, FFFFFFFFh Fehler */

/* Pipes und Textprogramme (gui/w32pipe.c): SysPipe(Auftrag, a, b) */
#define W32P_MAKE       0               /* -> Leseende | Schreibende << 16,
                                           0 = Fehler                     */
#define W32P_PEEK       1               /* a = Ende -> Bytes, | 10000h die
                                           andere Seite ist offen,
                                           FFFFFFFFh Fehler               */
#define W32P_READ       2               /* a = Ende, b = hoechstens -> Bytes
                                           bei P0; vorher PEEK            */
#define W32P_WRITE      3               /* a = Ende, b = Bytes bei P0 (bis
                                           800h) -> geschrieben, FFFFFFFFh
                                           andere Seite zu                */
#define W32P_CLOSE      4
#define W32P_DUP        5               /* -> neues Ende, 0 = Fehler      */
#define W32P_RUN        6               /* a = Eingabe | Ausgabe << 16, b =
                                           Fehlerausgabe (Handles, 0 =
                                           keines); Befehlszeile bei P0,
                                           Umgebung bei P0 + 400h (ANSI)
                                           -> 10000h | Nummer, 0 = kein
                                           Textprogramm, sonst Fehler     */
#define W32P_RC         7               /* a = Nummer -> Rueckgabewert,
                                           FFFFFFFFh laeuft noch          */
#define W32P_INH        8               /* beim Start zuerst a = 3: Umgebung
                                           (ANSI) nach P0, dahinter vererbte
                                           Griffe zu je 4 Worten -> Laenge,
                                           0 = nichts geerbt; dann a = 0-2:
                                           Handle | W32PH_* << 16, 0 keines */
#define W32P_OLD        9               /* a = hInstance eines beendeten
                                           Win32-Programms -> Rueckgabewert */
#define W32P_KILL       10              /* a = Nummer (b = 1) oder hInstance
                                           (b = 0) beenden -> 1 = ging    */
#define W32PH_FILE      1
#define W32PH_RD        2
#define W32PH_WR        3

struct w32find { unsigned long fn, nargs; };

/* Universal Thunk (win32/k32ut.c, gui/w32ut.c): lib und fn vorn schreibt
   SysUtReg zurueck */
#define W32UT_MAX       0xFFF0UL        /* je Stueck                      */
#define W32UT_NREG      12
#define W32UT_NVAR      16
struct w32ut {
    unsigned long lib, fn;
    unsigned long dll, init, proc, cb;  /* nur SysUtReg                   */
    unsigned long buf, user, nreg, nvar;
    struct { unsigned long off, len; } r[W32UT_NREG];
    unsigned long var[W32UT_NVAR];      /* Adressen der Zeiger            */
};

/* Aufbau wie in include/fapi_abi.h (dort 16-Bit-Kopf), Texte in OEM       */
#pragma pack(push, 1)
struct w32ent {                         /* fapi_dirent_s                  */
    char           name[256];
    unsigned char  attr;
    unsigned long  size;
    unsigned short date, time;
    char           sname[13];           /* "" = name ist schon 8.3        */
};
struct w32vol {                         /* fapi_fsinfo, ab 40h fapi_label */
    char           fs[10];
    unsigned long  sectors;
    unsigned short bsize, flags;
    unsigned long  hidden;
    unsigned char  ptype, disk, pad[40];
    char           label[12];
    unsigned long  serial;
};
struct w32hinfo {                       /* fapi_fhinfo                    */
    unsigned short mask, attr, date, time;
    unsigned long  size;
};
#pragma pack(pop)

struct w32info {                        /* SysInfo -> Puffer              */
    unsigned long ram_kb, free_kb, swap_kb, swapfree_kb;
    unsigned long oemcp, drives, cpu;   /* cpu = 3, 4, 5 ...              */
};

/* Funktionen fuer KERNEL32.DLL ("W32SYS" in gui/w32api.c), alle stdcall:
   SysFind(DLL, Name, struct w32find *)  1 gefunden, 0 fehlt, 2 DLL fehlt
   SysMem(op, off, len)                  op = W32M_*, 0 = Erfolg
   SysDos(struct w32regs *)              -> CF
   SysInfo()                             fuellt W32E_IO
   SysEnv()                              Umgebung -> W32E_IO, Laenge
   SysFault(Kennung, EIP, Adresse)       Meldung, beendet das Programm
   SysFail(Text)                         ebenso, Laden gescheitert
   SysExit(Rueckgabewert)
   SysDriveType(Nr)                      wie GetDriveType von Win16
   SysEnt(n)                             Verzeichniseintrag, siehe gui/w32file.c
   SysCurDir(Nr), SysVol(Nr), SysHInfo(Griff, setzen)     ebenda
   SysExec(Anzeige)                      WinExec, Befehlszeile bei W32E_IO
   SysAlive(hInst)                       laeuft diese Task noch?
   SysVer()                              gemeldete Windows-Version fuer den
                                         Dateinamen bei W32E_IO, 0 = Win32s
   SysUtReg(struct w32ut *)              16-Bit-DLL laden, 0 = Fehler
   SysUtCall(struct w32ut *), SysUtFree(DLL)
   SysThr, SysObj, SysPipe               oben
   SysLog(Text)                          GUI.LOG                          */
#endif
