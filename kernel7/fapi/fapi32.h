/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32, die hauseigene API fuer native 32-Bit-Programme
 *
 * Dieselben Namen und Bedeutungen wie apps/fapi.h der 6.x (Referenz:
 * docs/FAPI-REFERENZ.md), aber flache Zeiger, und Fehler sind die Nummern
 * von OS/2, negativ: DosOpen liefert ein Handle oder -2 (Datei nicht
 * gefunden). FAPI_FAILED erkennt jeden Fehler, FAPI_ERRNO nennt die Nummer.
 * Strukturen und Schalter kommen unveraendert aus fapi_abi.h.
 *
 * Quellen der 6.x uebersetzt man mit "-include fapi32.h -Ifapi": der Schutz
 * FAPI_H haelt apps/fapi.h heraus, <i86.h> liegt daneben. Texte sind CP437.
 * Ein Programm hat main(void) und endet mit dessen Ende oder DosExit. */
#ifndef FAPI_H
#define FAPI_H
#define FAPI32

#include <stdint.h>
#define FAPI_VERSION        0x0700
#ifndef __far                           /* 16-Bit-Zeiger der GUI, hier ohne Bedeutung */
#define __far
#endif
#include "../../include/fapi_abi.h"

#undef FAPI_ERR_FIRST
#undef FAPI_ERROR
#undef FAPI_ERR_WP
#undef FAPI_ERR_WRITE
#undef FAPI_ERR_FULL
#undef FAPI_ERR_EXIST
#undef FAPI_ERR_DENIED
#undef FAPI_ERR_INUSE
#undef FAPI_ERR_NOTREADY
#undef FAPI_ERR_NOCON
#undef FAPI_ERR_LOCKED
#undef FAPI_ERR_INTR
#undef FAPI_ERR_TIMEOUT
#undef FAPI_ERR_NONET
#undef FAPI_ERR_RESET
#undef FAPI_ERR_AGAIN
#undef EXEC_ERR_NOTFOUND
#undef EXEC_ERR_NOMEM
#undef EXEC_ERR_FORMAT
#undef EXEC_ERR_NOSLOT
#undef EXEC_ERR_DLL
#undef FAPI_ARGLEN
#undef FAPI_ENVSIZE
#undef UFS_DATA

#define FAPI_ERR(n)         ((unsigned)-(n))
#define FAPI_ERR_FIRST      FAPI_ERR(4095)
#define FAPI_FAILED(r)      ((unsigned)(r) >= FAPI_ERR_FIRST)
#define FAPI_ERRNO(r)       (FAPI_FAILED(r) ? -(int)(r) : 0)

#define FAPI_ERROR          FAPI_ERR(1)     /* ERROR_INVALID_FUNCTION   */
#define FAPI_ERR_NOFILE     FAPI_ERR(2)     /* FILE_NOT_FOUND           */
#define FAPI_ERR_NOPATH     FAPI_ERR(3)     /* PATH_NOT_FOUND           */
#define FAPI_MISSING(r)     ((r) == FAPI_ERR_NOFILE || (r) == FAPI_ERR_NOPATH)
#define FAPI_ERR_DENIED     FAPI_ERR(5)     /* ACCESS_DENIED            */
#define FAPI_ERR_HANDLE     FAPI_ERR(6)     /* INVALID_HANDLE           */
#define FAPI_ERR_NOMEM      FAPI_ERR(8)     /* NOT_ENOUGH_MEMORY        */
#define FAPI_ERR_NODRIVE    FAPI_ERR(15)    /* INVALID_DRIVE            */
#define FAPI_ERR_CURDIR     FAPI_ERR(16)    /* CURRENT_DIRECTORY        */
#define FAPI_ERR_DEVICE     FAPI_ERR(17)    /* NOT_SAME_DEVICE          */
#define FAPI_ERR_NOMORE     FAPI_ERR(18)    /* NO_MORE_FILES            */
#define FAPI_ERR_WP         FAPI_ERR(19)    /* WRITE_PROTECT            */
#define FAPI_ERR_NOTREADY   FAPI_ERR(21)    /* NOT_READY                */
#define FAPI_ERR_READ       FAPI_ERR(30)    /* READ_FAULT               */
#define FAPI_ERR_INUSE      FAPI_ERR(32)    /* SHARING_VIOLATION        */
#define FAPI_ERR_NOFS       FAPI_ERR(26)    /* NOT_DOS_DISK: unformatiert */
#define FAPI_ERR_LOCKED     FAPI_ERR(33)    /* LOCK_VIOLATION           */
#define FAPI_ERR_NOSUPPORT  FAPI_ERR(50)    /* NOT_SUPPORTED            */
#define FAPI_ERR_EXIST      FAPI_ERR(80)    /* FILE_EXISTS              */
#define FAPI_ERR_ARG        FAPI_ERR(87)    /* INVALID_PARAMETER        */
#define FAPI_ERR_INTR       FAPI_ERR(95)    /* INTERRUPT                */
#define FAPI_ERR_PIPE       FAPI_ERR(109)   /* BROKEN_PIPE              */
#define FAPI_ERR_WRITE      FAPI_ERR(29)    /* WRITE_FAULT: etwas ging verloren */
#define FAPI_ERR_FULL       FAPI_ERR(112)   /* DISK_FULL                */
#define FAPI_ERR_FORMAT     FAPI_ERR(193)   /* BAD_EXE_FORMAT           */
#define FAPI_ERR_NOENV      FAPI_ERR(203)   /* ENVVAR_NOT_FOUND         */
#define FAPI_ERR_NOCON      FAPI_ERR(464)   /* KBD_DETACHED             */
#define FAPI_ERR_TIMEOUT    FAPI_ERR(640)   /* TIMEOUT                  */
/* OS/2 kennt dafuer keine Nummern, diese sind die von Windows */
#define FAPI_ERR_NONET      FAPI_ERR(1231)  /* NETWORK_UNREACHABLE      */
#define FAPI_ERR_RESET      FAPI_ERR(1236)  /* CONNECTION_ABORTED       */
#define FAPI_ERR_AGAIN      FAPI_ERR(1237)  /* RETRY                    */

/* DosExecPgm: anders als in der 6.x richtige Fehlernummern */
#define EXEC_ERR_NOTFOUND   FAPI_ERR_NOFILE
#define EXEC_ERR_NOMEM      FAPI_ERR_NOMEM
#define EXEC_ERR_FORMAT     FAPI_ERR_FORMAT
#define EXEC_ERR_NOSLOT     FAPI_ERR(89)    /* NO_PROC_SLOTS            */
#define EXEC_ERR_DLL        FAPI_ERR(126)   /* MOD_NOT_FOUND            */

#define FAPI_ARGLEN         512
#define FAPI_ENVSIZE        2048

/* --- Dateien und Verzeichnisse --- */
unsigned DosOpen(const char *name);
unsigned DosOpenRW(const char *name);
unsigned DosCreate(const char *name);
unsigned DosAppend(const char *name);
unsigned DosClose(unsigned h);
/* Ganze Platten, 0 = erste. LOCK und TABLE sind hier dasselbe: schreiben darf
 * nur einer, und nie in ein eingehaengtes Laufwerk. */
struct fapi_diskinfo;
unsigned DosDiskInfo(unsigned n, struct fapi_diskinfo *di);
unsigned DosOpenDisk(unsigned n, unsigned mode);
/* Partitionen neu einlesen, danach haben sie Buchstaben. Die Platte darf
 * niemand zum Schreiben offen haben. FAPI_ERR_INUSE: auf einem geloeschten
 * Laufwerk ist etwas offen; FAPI_ERR_DENIED: das Startlaufwerk fiele weg */
unsigned DosRescanDisk(unsigned n);
unsigned DosOpenDrive(unsigned d, unsigned mode);       /* DRV_OPEN_*: READ, LOCK, LBA */
unsigned DosRead(unsigned h, void *buf, unsigned n);
unsigned DosWrite(unsigned h, const void *buf, unsigned n);
unsigned DosSeek(unsigned h, unsigned long *pos);
unsigned DosSetFilePtrL(unsigned h, unsigned long *pos, unsigned how);   /* unten, oben */
unsigned DosNewSize(unsigned h, unsigned long *size);
unsigned DosBufReset(unsigned h);           /* sichern: Handle, BUFR_*  */
unsigned DosDup(unsigned h);                /* gemeinsame Stelle (OS/2) */
unsigned DosDup2(unsigned h, unsigned std); /* h FFFFh = Konsole        */
unsigned DosPipe(unsigned *hh);
unsigned DosQHandType(unsigned h);
unsigned DosMakeNmPipe(const char *name, unsigned flags);
unsigned DosConnectNmPipe(unsigned h);
unsigned DosDisConnectNmPipe(unsigned h);
unsigned DosQNmPipeState(unsigned h, struct fapi_npstate *s);
long     DosWaitHandle(unsigned h);         /* fuer GuiWait (gui/atgui.h) */
unsigned DosComCtl(unsigned n, struct fapi_comcfg *c, unsigned set);   /* retry Bit 3: XON/XOFF */
unsigned DosDelete(const char *name);
unsigned DosMkDir(const char *name);
unsigned DosRmDir(const char *name);
unsigned DosMove(const char *from, const char *to);
unsigned DosSetFInfo(const char *name, const struct fapi_finfo *fi);
unsigned DosFindEntry(struct fapi_dirent *e, unsigned n, const char *dir);
unsigned DosFindFirst(const char *dir, unsigned *h, struct fapi_dirent *e);      /* nur FAPI32 */
unsigned DosFindNext(unsigned h, struct fapi_dirent *e);
unsigned DosFindClose(unsigned h);
unsigned DosQPathInfo(const char *name, struct fapi_dirent *e);         /* ohne Namen */
unsigned DosChDir(const char *name);
unsigned DosQCurDirD(unsigned d, char *buf);
unsigned DosQCurDir(char *buf);
unsigned DosSelectDisk(unsigned d);
unsigned DosQCurDisk(void);
unsigned DosFreeSpaceKB(unsigned d, unsigned long *p);
unsigned DosFreeSpace(unsigned d, unsigned long *p);
unsigned DosQFSInfo(unsigned d, struct fapi_fsinfo *fi);
/* Koepfe und Sektoren je Spur fuer den Bootsektor (nur FAPI32) */
unsigned DosQGeometry(unsigned d, unsigned *heads, unsigned *spt);
unsigned DosLabel(unsigned d, struct fapi_label *out, const char *neu);

/* --- Programme, Umgebung, Speicher, Zeit --- */
void     DosExit(unsigned rc) __attribute__((noreturn));
unsigned DosExecPgm(const char *cmd, unsigned mode);
unsigned DosCWait(struct fapi_cwait *w, unsigned flags);
unsigned DosQChildRC(void);
unsigned DosQChildEnd(void);                /* dazu Bit 8: abgebrochen  */
unsigned DosGetArgs(char *buf);             /* FAPI_ARGLEN              */
unsigned DosGetEnv(const char *name, char *buf, unsigned n);
unsigned DosSetEnv(const char *entry);
unsigned DosEnvEntry(unsigned i, char *buf, unsigned n);
unsigned DosAllocMem(unsigned long bytes);  /* Adresse oder Fehler      */
unsigned DosFreeMem(unsigned addr);
unsigned DosSleep(unsigned ms);
unsigned DosYield(void);
unsigned DosGetDateTime(void *p);            /* Datum, Zeit (FAT) */
unsigned DosSetDateTime(const unsigned short *p);
unsigned DosQTicks(void);
unsigned DosShutdown(unsigned restart);
unsigned DosMemInfo(struct fapi_meminfo *m);
/* what = PROC_*, i = Platz ab 0 (Platz 0 liest die Liste neu). Anders als in
   der 6.x ist die Nummer eines Programms nicht sein Platz, sondern eindeutig:
   DosProcId, 0 = frei. */
#define FAPI_NPROC          96
unsigned DosProc(unsigned what, unsigned i, void *buf);
unsigned DosProcId(unsigned i);
unsigned lib_cacheinfo(struct fapi_cacheinfo *c, unsigned n);
#define  DosCacheInfo(p)    lib_cacheinfo((p), sizeof *(p))
unsigned DosGetCp(void);
unsigned DosCpList(unsigned i);
unsigned DosSetCp(unsigned cp);
#define  DosGetVersion()    FAPI_VERSION

unsigned DosRandom(void *buf, unsigned n);

/* --- Geraete und Treiber (fapi/devinfo.c) ---
   Die Treiber der 7.x stecken im Kernel: DosDrvInfo zaehlt die, die etwas bedienen,
   unter dem Namen ihrer 6.x-Datei ohne ".SYS". DosBusInfo kennt BUS_PCI und BUS_RES.
   Der erste Aufruf mit Platz 0 liest die Liste neu. */
struct fapi_sysinfo;
struct fapi_drvinfo;
struct drv_info;                            /* ../include/drv.h */
unsigned DosSysInfo(struct fapi_sysinfo *s);
unsigned DosBusInfo(unsigned what, unsigned i, void *buf);
unsigned DosDrvInfo(unsigned i, struct fapi_drvinfo *d);
unsigned DosDrvDdi(unsigned i, struct drv_info *d);
/* nur FAPI32: alles, was im Rechner steckt, auch was niemand bedient */
struct fapi_devinfo {
    unsigned id, parent;                    /* parent: daran haengt es, 0 = am Rechner */
    unsigned char bus, cls;                 /* DEVB_*, DEVC_* */
    unsigned char irq, dma;                 /* 0, FFh = keiner */
    unsigned short loc, vendor, device;     /* PCI: wie fapi_pcidev; USB: Anschluss << 8 | Tempo */
    unsigned char ports;                    /* Bit n: res[n] sind Ports, sonst Speicher */
    unsigned char rsv;
    unsigned char type[4];                  /* Klasse, Unterklasse, Schnittstelle, Revision */
    unsigned long res[6], len0;             /* Adressen; Laenge der ersten, 0 = unbekannt */
    unsigned long drives;                   /* Bit n = Laufwerk 'A' + n */
    char driver[16];                        /* "" = keiner */
    char unit[12];                          /* Laufwerke: "IDE 0" */
    char name[64];                          /* wie es sich selbst nennt, oder "" */
};
#define DEVB_NONE           0
#define DEVB_ISA            1
#define DEVB_PCI            2
#define DEVB_USB            3
#define DEVC_OTHER          0
#define DEVC_DISK           1               /* Controller */
#define DEVC_NET            2
#define DEVC_DISPLAY        3
#define DEVC_SOUND          4
#define DEVC_KEYBOARD       5
#define DEVC_MOUSE          6
#define DEVC_SERIAL         7
#define DEVC_PARALLEL       8
#define DEVC_USB            9               /* Controller */
#define DEVC_BRIDGE         10
#define DEVC_DRIVE          11
#define DEVC_FLOPPY         12              /* Controller */
#define DEVC_CPU            13
#define DEVC_FIRMWARE       14
#define DEVC_HUB            15
unsigned DosDevInfo(unsigned i, struct fapi_devinfo *d);

/* --- Netz (fapi/net.c) ---
   Wie in der 6.x, NET_* mit denselben Strukturen; fapi_sockio.buf ist eine
   flache Adresse, len und timeout bleiben 16 Bit. Es fehlen noch LISTEN,
   ACCEPT, MSG_PEEK, IPv6, NET_FWCTL, NET_SOCKLIST, NET_NEIGH. */
unsigned DosNet(unsigned fn, void *p, unsigned n);

/* --- Laufwerke, die ein Programm bedient (fapi/ufs.c) --- wie FAPI_UFS */
#define UFS_DATA            32768u      /* so weit liest der Cache voraus */
unsigned DosUfs(unsigned fn, unsigned a, unsigned b);

typedef void (*sig_fn)(unsigned sig);
unsigned DosSetSigHandler(sig_fn fn, unsigned mask);    /* nur SIG_BREAK */

/* --- Ton (fapi/sound.c) ---
   Wie in der 6.x, ein Strom je Programm; zu hoeren sind aber alle, der Kernel mischt.
   Es fehlt die Wellentabelle der AWE. */
#define AUDMIX_SOURCE       6       /* AudMixer: Aufnahme von 0 Mikrofon, 1 Line */
struct fapi_audfmt;
struct fapi_fmreg;
unsigned AudOpen(const struct fapi_audfmt *f);
unsigned AudWrite(const void *b, unsigned n);
unsigned AudDrain(void);
unsigned AudLeft(void);                          /* Werte je Kanal, die noch nicht zu hoeren waren */
unsigned AudClose(void);
unsigned AudMixer(unsigned c, unsigned v);      /* v = 0xFFFF: nur fragen */
unsigned AudInfo(char *b);                      /* 64 Byte */
unsigned AudCaps(void);
unsigned AudRecOpen(const struct fapi_audfmt *f);
unsigned AudRead(void *b, unsigned n);          /* 0 = die Karte liefert nichts */
unsigned AudRecClose(void);                     /* -> verlorene Byte */
unsigned AudMidiInOpen(void);
unsigned AudMidiRead(void *b, unsigned n);      /* wartet nie */
unsigned AudMidiInClose(void);                  /* -> verlorene Byte */
unsigned DosCdAudio(unsigned d, unsigned fn, struct fapi_cdaudio *q);
unsigned DosEject(unsigned d);
unsigned FmOpen(void);
unsigned FmWrite(const struct fapi_fmreg *r, unsigned n);
unsigned FmClose(void);
unsigned MidiOpen(void);
unsigned MidiWrite(const void *b, unsigned n);
unsigned MidiClose(void);
unsigned DosBeep(unsigned hz, unsigned ms);

/* --- Konsole --- */
unsigned KbdCharIn(void);
unsigned KbdPeek(void);
unsigned VioWrtTTY(const char *s, unsigned n);
unsigned VioWrtTTYAtt(const char *s, unsigned n, unsigned a);  /* in Farbe */
unsigned lib_title(const char *t);           /* 0 oder leer: Programmname */
#define VioSetTitle(t)      lib_title((const char *)(t))
unsigned VioCls(void);
unsigned VioGetRows(void);
unsigned VioWrtStr(unsigned r, unsigned c, const char *s);
unsigned VioWrtStrAtt(unsigned r, unsigned c, const char *s, unsigned a);
unsigned VioSetCurPos(unsigned r, unsigned c);  /* r = FFh: Cursor aus  */
unsigned VioSetMode(unsigned full);         /* -> Zeilen                */
unsigned VioGetBuf(void);                   /* Adresse, 80 Zellen je Zeile */
unsigned VioShowBuf(unsigned a, unsigned b);
unsigned KbdShift(void);
unsigned KbdRate(unsigned v);               /* wie die 6.x, 0xFFFF: lesen */
void     puts(const char *s);
#define  KEY_EXT(c, sc)     ((c) == 0 || ((c) == 0xE0 && (unsigned char)(sc) >= 0x47 && \
                                          (unsigned char)(sc) <= 0x53))

/* Fehlt der 7.x noch: meldet FAPI_ERR_NOSUPPORT, damit gemeinsame Quellen
   ihren Weg fuer "gibt es nicht" gehen */
static inline unsigned fapi32_no(void) { return FAPI_ERR_NOSUPPORT; }
#define DosReadLink(p, b)   ((void)(p), (void)(b), fapi32_no())
#define DosDevIOCtl(p)      ((void)(p), fapi32_no())
#define DosQSubst(d, b)     ((void)(d), (void)(b), fapi32_no())
#define DosQJoin(d, b)      ((void)(d), (void)(b), fapi32_no())
#define DosLoop(w, a, b)    fapi32_no()
#define DosQueue(o, q, n)   ((void)(q), fapi32_no())
#define DosCallNmPipe(n, c) ((void)(c), fapi32_no())
#define DosClipPut(s, o, n) ((void)(s), fapi32_no())
#define DosClipGet(s, o, n) fapi32_no()
#define DosShutdownHold()   fapi32_no()
#define MouOpen()           0u
#define MouShowPtr(on)      fapi32_no()
#define MouReadEvent(e, w)  ((void)(e), fapi32_no())

/* Namen der 6.x fuer Segmente und einzelne Aufrufe ueber ihre Nummer */
#define DosAllocSeg(n)      DosAllocMem((n) ? (n) : 0x10000UL)
#define DosFreeSeg(s)       DosFreeMem(s)
#define fapi_call(fn, a, b, c)  FC_##fn(a, b, c)
#define FC_FAPI_NET(fn, p, n)   DosNet(fn, (void *)(p), n)
#define FC_FAPI_UFS(fn, a, b)   DosUfs(fn, (unsigned)(a), (unsigned)(b))
#define FC_FAPI_CWAIT(w, f, x)  DosCWait((void *)(w), f)
#define FC_FAPI_CDAUDIO(d, fn, q)   DosCdAudio(d, fn, (void *)(q))
#define FC_FAPI_EJECT(d, a, b)  DosEject(d)
#define FC_FAPI_RANDOM(b, n, x) DosRandom((void *)(b), n)
#define F2(fn, a, b)        F2_##fn(a, b)
#define F2_FAPI_SETSIGHANDLER(a, b) DosSetSigHandler(0, 0)
#define F2_FAPI_QCHILDRC(a, b)      ((a) ? DosQChildEnd() : DosQChildRC())

#endif
