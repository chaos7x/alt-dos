/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * FAPI fuer Anwendungen - der einzige Weg aus Ring 3 nach unten.
 * Aufruf ueber den Gate-Zeiger bei DS:0002 (siehe apps/crt0.asm): unter
 * AT-DOS 0023:0000, unter MS-DOS die Uebersetzungsschicht des Stubs.
 */
#ifndef FAPI_H
#define FAPI_H

/* Ein Name je Aufruf, der von OS/2 1.x, wo es ihn gibt; tools/sdkcheck.py
   haelt Makros, Nummern und die Tabelle in docs/FUNKTIONEN.md zusammen.
   Interne Aufrufe (@INTERN in fapi_abi.h) haben hier kein Makro oder nur
   eines fuer die mitgelieferten Werkzeuge. */

#include "../include/fapi_abi.h"

unsigned short fapi_call(unsigned short fn, unsigned short a1,
                         unsigned short a2, unsigned short a3);
#pragma aux fapi_call = \
    0xFF 0x1E 0x02 0x00         /* call far [2]: Gate-Zeiger aus crt0 */ \
    __parm [__ax] [__bx] [__cx] [__dx] \
    __value [__ax] \
    __modify [__ax];

#define F2(fn, a, b)        fapi_call((fn), (unsigned short)(a), (unsigned short)(b), 0)

#define DosGetVersion()     F2(FAPI_GETVERSION, 0, 0)
#define DosYield()          F2(FAPI_YIELD, 0, 0)
#define DosSleep(ms)        F2(FAPI_SLEEP, (ms), 0)
#define DosExit(rc)         F2(FAPI_EXIT, (rc), 0)        /* ERRORLEVEL */
#define DosQChildRC()       F2(FAPI_QCHILDRC, 0, 0)
#define DosAllocSeg(size)   F2(FAPI_ALLOCSEG, (size), 0)
#define DosFreeSeg(sel)     F2(FAPI_FREESEG, (sel), 0)
#define DosMemInfo(p)       F2(FAPI_MEMINFO, (p), sizeof(struct fapi_meminfo))
#define DosExecPgm(cmd, m)  F2(FAPI_EXECPGM, (cmd), (m))
#define DosExecPgmEnv(cmd, m, env) fapi_call(FAPI_EXECPGM, (unsigned short)(cmd), (m) | EXEC_ENV, (unsigned short)(env))
#define DosGetArgs(buf)     F2(FAPI_GETARGS, (buf), 0)
#define DosOpen(name)       F2(FAPI_OPEN, (name), 0)
#define DosRead(h, buf, n)  fapi_call(FAPI_READ, (h), (unsigned short)(buf), (n))
#define DosClose(h)         F2(FAPI_CLOSE, (h), 0)
#define DosFindEntry(e, n, dir) fapi_call(FAPI_FINDENTRY, (unsigned short)(e), (n), (unsigned short)(dir))
#define DosChDir(p)         F2(FAPI_CHDIR, (p), 0)
#define DosQCurDir(buf)     F2(FAPI_QCURDIR, (buf), 0)
#define DosQCurDirD(d, buf) F2(FAPI_QCURDIR, (buf), (d) + 1)    /* d: 0 = A: */
#define DosSelectDisk(d)    F2(FAPI_SELECTDISK, (d), 0)
#define DosQCurDisk()       F2(FAPI_QCURDISK, 0, 0)
#define DosCreate(name)     F2(FAPI_CREATE, (name), 0)
#define DosAppend(name)     F2(FAPI_CREATE, (name), 1)          /* >> */
#define DosDup2(h, std)     F2(FAPI_DUP2, (h), (std))
#define DosDup(h)           F2(FAPI_DUP, (h), 0)
#define DosInheritHandle(h, on) F2(FAPI_DUP, (h), (on) ? DUP_INHERIT : DUP_NOINHERIT)   /* 6.8 */
#define DosPipe(hh)         F2(FAPI_PIPE, (hh), 0)
#define DosQHandType(h)     F2(FAPI_QHANDTYPE, (h), 0)
#define DosWrite(h, buf, n) fapi_call(FAPI_WRITE, (h), (unsigned short)(buf), (n))
#define DosDelete(name)     F2(FAPI_DELETE, (name), 0)
#define DosMkDir(p)         F2(FAPI_MKDIR, (p), 0)
#define DosRmDir(p)         F2(FAPI_RMDIR, (p), 0)
#define DosMove(from, to)   F2(FAPI_MOVE, (from), (to))
#define DosShutdown(restart) F2(FAPI_SHUTDOWN, (restart), 0)
#define DosGetEnv(name, buf, n)  fapi_call(FAPI_GETENV, (unsigned short)(name), (unsigned short)(buf), (n))
#define DosSetEnv(entry)         F2(FAPI_SETENV, (entry), 0)
#define DosSetEnvCaller(entry)   F2(FAPI_SETENV, (entry), ENV_CALLER)
#define DosFileLock(h, lk)       F2(FAPI_FILELOCK, (h), (lk))
#define DosEnvEntry(i, buf, n)   fapi_call(FAPI_ENVENTRY, (i), (unsigned short)(buf), (n))
#define DosGetDateTime(p)        F2(FAPI_GETDATETIME, (p), 0)
#define DosFreeSpace(d, p)  F2(FAPI_FREESPACE, (d), (p))   /* freie Bytes */
#define DosFreeSpaceKB(d, p) F2(FAPI_FREESPACE, (d) | FREESPACE_KB, (p)) /* p[0] Bytes, p[1] KB */
#define DosFreeSpaceGeo(d, p) F2(FAPI_FREESPACE, (d) | FREESPACE_GEO, (p)) /* + p[2] Cluster, Sektoren je Cluster */
#define DosOpenDrive(d, mode)  F2(FAPI_OPENDRIVE, (d), (mode))  /* DRV_OPEN_* */
#define DosComCtl(n, c, set) fapi_call(FAPI_COMCTL, (n), (unsigned short)(c), (set))
#define DosSysInfo(p)       F2(FAPI_SYSINFO, (p), 0)
#define DosEject(d)         fapi_call(FAPI_EJECT, (d), 0, 0)
#define DosLoadDriver(l, f) fapi_call(FAPI_DRIVER, DRVL_LOAD, (unsigned short)(l), (f))
#define DosUnloadDriver(n)  fapi_call(FAPI_DRIVER, DRVL_UNLOAD, (unsigned short)(n), 0)
#define DosLoop(w, a, b)    fapi_call(FAPI_LOOP, (w), (unsigned short)(a), (unsigned short)(b))   /* LOOP_*, struct fapi_loopinfo */
#define DosRescanDisk(n)    fapi_call(FAPI_DRIVER, DRVL_RESCAN, (n), 0)   /* Partitionen neu einlesen */
#define DosAssignDrive(d, to) fapi_call(FAPI_DRIVER, DRVL_ASSIGN, (d), (to))   /* Buchstabe aendern */
#define DosDrvInfo(i, p)    fapi_call(FAPI_DRIVER, DRVL_INFO, (i), (unsigned short)(p))   /* struct fapi_drvinfo */
#define DosDrvDdi(i, p)     fapi_call(FAPI_DRIVER, DRVL_DDI, (i), (unsigned short)(p))    /* struct drv_info (drv.h) */
#define DosGetCp()          fapi_call(FAPI_CODEPAGE, 0, 0, 0)
#define DosCpList(i)        fapi_call(FAPI_CODEPAGE, 0xFFFF, (i), 0)
#define DosSetCp(cp)        fapi_call(FAPI_CODEPAGE, (cp), 0, 0)
#define DosProc(w, i, p)    fapi_call(FAPI_PROC, (w), (i), (unsigned short)(p))   /* struct fapi_proc */
#define DosBusInfo(w, i, p) fapi_call(FAPI_BUSINFO, (w), (i), (unsigned short)(p))
#define VioVesa(sub, n, p)  fapi_call(FAPI_VESA, (sub), (n), (unsigned short)(p))   /* struct fapi_vesamode */
#define DosSubst(d, path)   F2(FAPI_SUBST, (d), (path))
#define DosQSubst(d, buf)   F2(FAPI_QSUBST, (d), (buf))
#define DosJoin(d, path)    F2(FAPI_JOIN, (d), (path))
#define DosCacheInfo(p)     F2(FAPI_CACHEINFO, (p), sizeof(*(p)))
#define VioSetAnsi(on)      F2(FAPI_VIOSETANSI, (on), 0)    /* 2 = abfragen */
#define DosQJoin(d, buf)    F2(FAPI_QJOIN, (d), (buf))
#define DosFmtTrack(h, p)   F2(FAPI_FMTTRACK, (h), (p))     /* struct fapi_fmttrack */
#define DosBufReset(h)      fapi_call(FAPI_BUFRESET, (h), 0, 0)    /* BUFR_ALL, BUFR_COUNT */
#define DosSetFilePtrL(h, pos2, how) fapi_call(FAPI_SEEKL, (h), (unsigned short)(pos2), (how))
#define DosSeek(h, posp)    F2(FAPI_SEEK, (h), (posp))      /* Zeiger auf unsigned long */
#define DosOpenRW(name)     F2(FAPI_OPEN, (name), OPEN_RW)  /* lesen + schreiben */
#define DosNewSize(h, szp)  F2(FAPI_NEWSIZE, (h), (szp))    /* Zeiger auf unsigned long */
#define DosQFSInfo(d, fi)   F2(FAPI_QFSINFO, (d), (fi))     /* struct fapi_fsinfo */
#define DosSetFInfo(p, fi)  F2(FAPI_SETFINFO, (p), (fi))    /* struct fapi_finfo */
#define DosHardLink(old, neu) fapi_call(FAPI_LINK, LNK_HARD, (unsigned short)(old), (unsigned short)(neu))
#define DosSymLink(ziel, neu) fapi_call(FAPI_LINK, LNK_SYM, (unsigned short)(ziel), (unsigned short)(neu))
#define DosReadLink(p, buf) fapi_call(FAPI_LINK, LNK_READ, (unsigned short)(p), (unsigned short)(buf))
#define DosLinkCaps(p)      fapi_call(FAPI_LINK, LNK_CAPS, (unsigned short)(p), 0)
#define DosSetDateTime(p)   F2(FAPI_SETDATETIME, (p), 0)    /* Datum, Uhrzeit (FAT) */
#define DosLabel(d, out, nl) fapi_call(FAPI_LABEL, (d), (unsigned short)(out), (unsigned short)(nl))
#define AudOpen(f)          F2(FAPI_AUDIO, AUD_OPEN, (unsigned short)(f))
#define AudWrite(b, n)      fapi_call(FAPI_AUDIO, AUD_WRITE, (unsigned short)(b), (n))
#define AudDrain()          F2(FAPI_AUDIO, AUD_DRAIN, 0)
#define AudClose()          F2(FAPI_AUDIO, AUD_CLOSE, 0)
#define AudMixer(c, v)      fapi_call(FAPI_AUDIO, AUD_MIXER, (c), (v))
#define AudInfo(b)          F2(FAPI_AUDIO, AUD_INFO, (unsigned short)(b))
#define AudCaps()           F2(FAPI_AUDIO, AUD_CAPS, 0)
#define AudRecOpen(f)       F2(FAPI_AUDIO, AUD_RECOPEN, (unsigned short)(f))   /* 6.6 */
#define AudRead(b, n)       fapi_call(FAPI_AUDIO, AUD_READ, (unsigned short)(b), (n))
#define AudRecClose()       F2(FAPI_AUDIO, AUD_RECCLOSE, 0)
#define AudMidiInOpen()     F2(FAPI_AUDIO, AUD_MIDIINOPEN, 0)     /* 6.8 */
#define AudMidiRead(b, n)   fapi_call(FAPI_AUDIO, AUD_MIDIREAD, (unsigned short)(b), (n))
#define AudMidiInClose()    F2(FAPI_AUDIO, AUD_MIDIINCLOSE, 0)
#define FmOpen()            F2(FAPI_AUDIO, AUD_FMOPEN, 0)
#define FmWrite(r, n)       fapi_call(FAPI_AUDIO, AUD_FMWRITE, (unsigned short)(r), (n))
#define FmClose()           F2(FAPI_AUDIO, AUD_FMCLOSE, 0)
#define MidiOpen()          F2(FAPI_AUDIO, AUD_MIDIOPEN, 0)
#define MidiWrite(b, n)     fapi_call(FAPI_AUDIO, AUD_MIDIWRITE, (unsigned short)(b), (n))
#define MidiClose()         F2(FAPI_AUDIO, AUD_MIDICLOSE, 0)
#define AweCmd(b, n)        fapi_call(FAPI_AUDIO, AUD_AWE, (unsigned short)(b), (n))
#define DosQTicks()         F2(FAPI_QTICKS, 0, 0)
#define DosJoystick(j)      F2(FAPI_JOYSTICK, (unsigned short)(j), 0)
#define FAPI_FAILED(r)      ((unsigned short)(r) >= FAPI_ERR_FIRST)
#define FAPI_MISSING(r)     ((r) == FAPI_ERROR)     /* DosOpen: gibt es nicht */
#define KbdCharIn()         F2(FAPI_KBDCHARIN, 0, 0)
/* Sondertaste (Zeichen 0 oder E0h = graue Taste wie beim AT-BIOS)? E0h ist
   in manchen Codepages auch ein Buchstabe (852: Ó, 737: ω) - graue Tasten
   haben immer Scancode 47h-53h, getippte Zeichen nie. Wertet c und sc
   mehrfach aus: nur Variablen uebergeben */
#define KEY_EXT(c, sc)      ((c) == 0 || ((c) == 0xE0 && (unsigned char)(sc) >= 0x47 && \
                                          (unsigned char)(sc) <= 0x53))
#define KbdPeek()           F2(FAPI_KBDPEEK, 0, 0)
#define KbdSetLayout(p)     F2(FAPI_KBDSETLAYOUT, (p), 0)
#define KbdGetLayout(p)     F2(FAPI_KBDGETLAYOUT, (p), 0)
#define VioCls()            F2(FAPI_VIOCLS, 0, 0)
#define VioWrtTTY(s, n)     F2(FAPI_VIOWRTTTY, (s), (n))
#define VioWrtStr(r, c, s)  F2(FAPI_VIOWRTSTR, (s), ((r) << 8) | (c))
#define VioSetMode(full)    F2(FAPI_VIOSETMODE, (full), 0)
#define VioSetCurPos(r, c)  F2(FAPI_VIOSETCURPOS, ((r) << 8) | (c), 0)
#define VioSetLines(n)      F2(FAPI_VIOSETLINES, (n), 0)
#define VioGetRows()        F2(FAPI_VIOGETROWS, 0, 0)
#define DosShutdownHold()   F2(FAPI_SHUTDOWNHOLD, 0, 0)
#define DosDevIOCtl(p)      F2(FAPI_DEVIOCTL, (p), 0)   /* struct fapi_devioctl */
#define KbdShift()          F2(FAPI_KBDSHIFT, 0, 0)
#define KbdRate(v)          F2(FAPI_KBDRATE, (v), 0)
#define DosBeep(hz, ms)     F2(FAPI_BEEP, (hz), (ms))
#define VioSetTitle(t)      F2(FAPI_SETTITLE, (t), 0)
#define DosUniName(op, n, u) fapi_call(FAPI_UNINAME, (op), (unsigned short)(n), (unsigned short)(u))
#define DosGetResource(h, ty, id) fapi_call(FAPI_GETRES, (h), (ty), (id))
#define DosGetModHandle(nm)  F2(FAPI_GETMOD, (unsigned short)(nm), 0)
#define DosLoadModule(nm, ph) fapi_call(FAPI_MODULE, MODULE_LOAD, (unsigned short)(nm), (unsigned short)(ph))
#define DosFreeModule(h)     fapi_call(FAPI_MODULE, MODULE_FREE, (h), 0)
#define DosGetProcAddr(q)    fapi_call(FAPI_MODULE, MODULE_PROCADDR, (unsigned short)(q), 0)
#define DosGetModName(h, b)  fapi_call(FAPI_MODULE, MODULE_NAME, (h), (unsigned short)(b))
/* Semaphoren (6.5): p = struct fapi_sem * */
#define DosCreateSem(p, nm)  fapi_call(FAPI_SEM, SEM_CREATE, (unsigned short)(p), (unsigned short)(nm))
#define DosOpenSem(p, nm)    fapi_call(FAPI_SEM, SEM_OPEN, (unsigned short)(p), (unsigned short)(nm))
#define DosCloseSem(p)       fapi_call(FAPI_SEM, SEM_CLOSE, (unsigned short)(p), 0)
#define DosSemSet(p)         fapi_call(FAPI_SEM, SEM_SET, (unsigned short)(p), 0)
#define DosSemClear(p)       fapi_call(FAPI_SEM, SEM_CLEAR, (unsigned short)(p), 0)
#define DosSemWait(p)        fapi_call(FAPI_SEM, SEM_WAIT, (unsigned short)(p), 0)
#define DosSemSetWait(p)     fapi_call(FAPI_SEM, SEM_SETWAIT, (unsigned short)(p), 0)
#define DosSemRequest(p)     fapi_call(FAPI_SEM, SEM_REQUEST, (unsigned short)(p), 0)
#define DosMuxSemWait(m)     fapi_call(FAPI_SEM, SEM_MUXWAIT, (unsigned short)(m), 0)
/* Threads (6.5 Stufe 6): p = struct fapi_thread * */
#define DosCreateThread(p)   fapi_call(FAPI_THREAD, THREAD_CREATE, (unsigned short)(p), 0)
#define DosExitThread(rc)    fapi_call(FAPI_THREAD, THREAD_EXIT, (rc), 0)
#define DosThreadSelf()      fapi_call(FAPI_THREAD, THREAD_SELF, 0, 0)
#define DosThreadState(n)    fapi_call(FAPI_THREAD, THREAD_STATE, (n), 0)
#define DosSuspendThread(n)  fapi_call(FAPI_THREAD, THREAD_SUSPEND, (n), 0)
#define DosSuspendThreadReq(n) fapi_call(FAPI_THREAD, THREAD_SUSPREQ, (n), 0)   /* 6.8 */
#define DosResumeThread(n)   fapi_call(FAPI_THREAD, THREAD_RESUME, (n), 0)
/* Stufe 7 (6.5): Warteschlangen (struct fapi_queue, Name), Prioritaeten
   (struct fapi_prty), Zeitgeber (struct fapi_timer) */
#define DosQueue(op, q, nm)  fapi_call(FAPI_QUEUE, (op), (unsigned short)(q), (unsigned short)(nm))
#define DosSetPrty(p)        fapi_call(FAPI_PRTY, PRTY_SET, (unsigned short)(p), 0)
#define DosGetPrty(p)        fapi_call(FAPI_PRTY, PRTY_GET, (unsigned short)(p), 0)
#define DosTimer(op, p)      fapi_call(FAPI_TIMER, (op), (unsigned short)(p), 0)
/* dieselben Aufrufe unter ihren OS/2-Namen (q, p = Struktur wie oben) */
#define DosCreateQueue(q, nm) DosQueue(QUEUE_CREATE, (q), (nm))
#define DosOpenQueue(q, nm)  DosQueue(QUEUE_OPEN, (q), (nm))
#define DosWriteQueue(q)     DosQueue(QUEUE_WRITE, (q), 0)
#define DosReadQueue(q)      DosQueue(QUEUE_READ, (q), 0)
#define DosPeekQueue(q)      DosQueue(QUEUE_PEEK, (q), 0)
#define DosPurgeQueue(q)     DosQueue(QUEUE_PURGE, (q), 0)
#define DosCloseQueue(q)     DosQueue(QUEUE_CLOSE, (q), 0)
#define DosQueryQueue(q)     DosQueue(QUEUE_QUERY, (q), 0)
#define DosTimerAsync(p)     DosTimer(TIMER_ASYNC, (p))
#define DosTimerStart(p)     DosTimer(TIMER_START, (p))
#define DosTimerStop(p)      DosTimer(TIMER_STOP, (p))
/* Netz (NET_*, Parameterblock, dessen Groesse), Entropie, CD-Audio (CDA_*,
   struct fapi_cdaudio) */
#define DosNet(fn, p, n)     fapi_call(FAPI_NET, (fn), (unsigned short)(p), (n))
#define DosRandom(buf, n)    fapi_call(FAPI_RANDOM, (unsigned short)(buf), (n), 0)
#define DosCdAudio(d, fn, p) fapi_call(FAPI_CDAUDIO, (d), (fn), (unsigned short)(p))
#define DosPower(op, p, n)   fapi_call(FAPI_POWER, (op), (unsigned short)(p), (n))
/* gemeinsame Segmente (6.5) -> Selektor */
#define DosAllocShrSeg(n, nm) fapi_call(FAPI_SHRSEG, SHRSEG_ALLOC, (n), (unsigned short)(nm))
#define DosGetShrSeg(nm)     fapi_call(FAPI_SHRSEG, SHRSEG_GET, 0, (unsigned short)(nm))
#define DosGiveSeg(s, t)     fapi_call(FAPI_SHRSEG, SHRSEG_GIVE, (s), (t))
/* Named Pipes (6.5); der Kunde oeffnet "\\PIPE\\name" mit DosOpen */
#define DosMakeNmPipe(nm, fl) fapi_call(FAPI_NPIPE, NPIPE_MAKE, (unsigned short)(nm), (fl))
#define DosConnectNmPipe(h)  fapi_call(FAPI_NPIPE, NPIPE_CONNECT, (h), 0)
#define DosDisConnectNmPipe(h) fapi_call(FAPI_NPIPE, NPIPE_DISCONNECT, (h), 0)
#define DosPeekNmPipe(h, p)  fapi_call(FAPI_NPIPE, NPIPE_PEEK, (h), (unsigned short)(p))
#define DosWaitNmPipe(nm, pms) fapi_call(FAPI_NPIPE, NPIPE_WAIT, (unsigned short)(nm), (unsigned short)(pms))
#define DosTransactNmPipe(h, t) fapi_call(FAPI_NPIPE, NPIPE_TRANSACT, (h), (unsigned short)(t))
#define DosQNmPipeState(h, s) fapi_call(FAPI_NPIPE, NPIPE_STATE, (h), (unsigned short)(s))
#define DosCallNmPipe(nm, c) fapi_call(FAPI_NPIPE, NPIPE_CALL, (unsigned short)(nm), (unsigned short)(c))
#define MouOpen()           F2(FAPI_MOUOPEN, 0, 0)
#define MouReadEvent(e, w)  F2(FAPI_MOUREADEVENT, (unsigned short)(e), (w))
#define MouShowPtr(on)      F2(FAPI_MOUSHOWPTR, (on), 0)
#define DosClipPut(sel, off, n) fapi_call(FAPI_CLIPPUT, (sel), (unsigned short)(off), (n))
#define DosClipGet(sel, off, n) fapi_call(FAPI_CLIPGET, (sel), (unsigned short)(off), (n))
#define VioGetBuf()         F2(FAPI_VIOGETBUF, 0, 0)
#define VioShowBuf(a, b)    F2(FAPI_VIOSHOWBUF, (a), (b))
#define VioSetGfx(m)        F2(FAPI_VIOSETGFX, (m), 0)
#define VioGetPhysBuf()     F2(FAPI_VIOGETPHYSBUF, 0, 0)
#define VioSetPal(f, n, p)  fapi_call(FAPI_VIOSETPAL, (f), (n), (unsigned short)(p))
#define VioSetPlane(p)      F2(FAPI_VIOSETPLANE, (p), 0)
#define VioDirect(g)        F2(FAPI_VIOSETPLANE, VIOPL_DIRECT, (unsigned)(g))
#define VioSetPage(p)       F2(FAPI_VIOSETPAGE, (p), 0)
#define DosDiskInfo(n, di)  F2(FAPI_DISKINFO, (n), (unsigned short)(di))
#define DosOpenDisk(n, m)   F2(FAPI_OPENDISK, (n), (m))
#define VioWrtStrAtt(r, c, s, a) fapi_call(FAPI_VIOWRTSTRATT, (unsigned short)(s), ((r) << 8) | (c), (a))

/* puts und die Signalweiche stehen normalerweise als Code hier im Header
   (Programme aus einer C-Datei). Mit FAPI_LIB kommen sie aus FAPI.LIB
   (sdk/, docs/SDK-DDK.md) und jede C-Datei darf fapi.h einbinden;
   FAPI_NO_IMPL (util.c) deklariert nur puts. */
#if defined(FAPI_LIB) || !defined(FAPI_NO_IMPL)
/* Signale: Der Kernel springt in sig_tramp (AX = Signal), die ruft den
   Handler und meldet sich mit DosSigReturn zurueck. */
typedef void (*sig_fn)(unsigned sig);
#define DosSetSigHandler(fn, mask) \
    (sig_user = (fn), F2(FAPI_SETSIGHANDLER, (unsigned short)sig_tramp, (mask)))
#endif

#ifdef FAPI_LIB
extern sig_fn sig_user;
void sig_tramp(unsigned sig);
void puts(const char *s);
#elif !defined(FAPI_NO_IMPL)
sig_fn sig_user;
void sig_tramp(unsigned sig)
{
    sig_user(sig);
    fapi_call(FAPI_SIGRETURN, 0, 0, 0);
}

/* Zeichenkette mit Nullbyte auf die Standardausgabe (Handle 1: Konsole,
   Datei oder Pipe - je nach Umleitung) */
void puts(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    fapi_call(FAPI_WRITE, STDOUT, (unsigned short)s, n);
}
#else
void puts(const char *s);
#endif

#endif
