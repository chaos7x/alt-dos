/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * OS/2-Namen fuer FAPI-Programme (6.6, sanfte Angleichung an die Family
 * API von OS/2 1.x, docs/FUNKTIONEN.md "OS/2-Namen"). Nach apps/fapi.h
 * einbinden, nur wer sie braucht (es sind kleine Funktionen, keine
 * Makros; mit FAPI_LIB kommen sie aus FAPI.LIB, sdk/os2.c). Name, Parameter und Fehlernummern wie bei OS/2 1.x
 * (Ergebnisse ueber Zeiger, 0 = NO_ERROR, Fehler aus FAPI_OS2ERR); die
 * Funktionen gehen ueber dieselben FAPI-Nummern wie die alten Namen.
 *
 * Wo der FAPI-Name schon etwas anderes bedeutet (DosOpen, DosRead,
 * DosWrite, DosGetEnv, DosExecPgm, DosSetSigHandler, KbdCharIn, ...),
 * bleibt die FAPI-Form; die OS/2-Form gibt es dann nur ueber die
 * OS/2-1.x-Schicht (NE mit DOSCALLS-Importen, docs/OS2-1X.md).
 */
#ifndef FAPIOS2_H
#define FAPIOS2_H

#ifndef FAPI_H
#include "fapi.h"
#endif

#define OS2ERR(r, allg) ((unsigned)(r) >= FAPI_ERR_FIRST ? FAPI_OS2ERR((unsigned)(r), (allg)) : 0)

/* Lesen/Schreiben in einen fernen Puffer (wie DosRead/DosWrite von OS/2):
   die FAPI nimmt den Puffer relativ zu DS, also DS fuer den Aufruf auf
   dessen Segment setzen (dasselbe macht die OS/2-Schicht). Laengen ueber
   7FFFh in Stuecken. */
unsigned fapi_far(unsigned fn, unsigned sel, unsigned a1, unsigned a2, unsigned a3);
#pragma aux fapi_far = \
    0x1E                        /* push ds                       */ \
    0xFF 0x36 0x04 0x00         /* push word [4] (Gate: Segment) */ \
    0xFF 0x36 0x02 0x00         /* push word [2] (Gate: Offset)  */ \
    0x8E 0xDE                   /* mov ds, si                    */ \
    0x89 0xE6                   /* mov si, sp                    */ \
    0x36 0xFF 0x1C              /* call far ss:[si]              */ \
    0x83 0xC4 0x04              /* add sp, 4                     */ \
    0x1F                        /* pop ds                        */ \
    __parm [__ax] [__si] [__bx] [__cx] [__dx] \
    __value [__ax] \
    __modify [__bx __cx __dx __si];

/* FILESTATUS (DosQFileInfo/DosSetFileInfo Stufe 1, 22 Byte): Anlage,
   Zugriff, Schreiben je Datum/Uhrzeit, Groesse, belegt, Attribut */
struct os2_filestatus {
    unsigned short fdateCreation, ftimeCreation;
    unsigned short fdateLastAccess, ftimeLastAccess;
    unsigned short fdateLastWrite, ftimeLastWrite;
    unsigned long  cbFile, cbFileAlloc;
    unsigned short attrFile;
};
#define DosReadFar(h, buf, cb, pgot)   fio_far(FAPI_READ, (h), (buf), (cb), (pgot))
#define DosWriteFar(h, buf, cb, pput)  fio_far(FAPI_WRITE, (h), (buf), (cb), (pput))
#define DCWW_WAIT       0           /* DosCWait                           */
#define DCWW_NOWAIT     1

#ifdef FAPI_LIB
#define FIO_API
#else
#define FIO_API static
#endif
FIO_API unsigned fio_far(unsigned fn, unsigned h, void __far *buf, unsigned cb,
                         unsigned *done);
FIO_API unsigned DosChgFilePtr(unsigned h, long dist, unsigned type, unsigned long *pnew);
FIO_API unsigned DosMakePipe(unsigned *phr, unsigned *phw, unsigned cb);
FIO_API unsigned DosDupHandle(unsigned h, unsigned *pnew);
FIO_API unsigned DosScanEnv(const char *name, char **pval);
FIO_API unsigned DosQFileInfo(unsigned h, unsigned lvl, struct os2_filestatus *fs, unsigned cb);
FIO_API unsigned DosSetFileInfo(unsigned h, unsigned lvl, struct os2_filestatus *fs, unsigned cb);
FIO_API unsigned DosCWait(unsigned scope, unsigned wait, unsigned short *res,
                          unsigned *ppid, unsigned pid);

#if !defined(FAPI_LIB) || defined(FAPI_LIB_BUILD)
FIO_API unsigned fio_far(unsigned fn, unsigned h, void __far *buf, unsigned cb,
                        unsigned *done)
{
    unsigned s = (unsigned)((unsigned long)buf >> 16), o = (unsigned)(unsigned long)buf;
    unsigned n = 0, r, k;
    while (n < cb) {
        k = cb - n > 0x7FFF ? 0x7FFF : cb - n;
        r = fapi_far(fn, s, h, o + n, k);
        if (r >= FAPI_ERR_FIRST) {
            *done = n;
            return n ? 0 : FAPI_OS2ERR(r, 6);   /* ERROR_INVALID_HANDLE */
        }
        n += r;
        if (r < k)
            break;
    }
    *done = n;
    return 0;
}

/* DosChgFilePtr: type 0 Anfang, 1 hier, 2 Ende */
FIO_API unsigned DosChgFilePtr(unsigned h, long dist, unsigned type, unsigned long *pnew)
{
    unsigned long pos = (unsigned long)dist;
    unsigned r = fapi_call(FAPI_SEEK, h, (unsigned short)&pos, type);
    if (r)
        return FAPI_OS2ERR(r, 6);
    *pnew = pos;
    return 0;
}

/* DosMakePipe (Groesse fest im Kernel) */
FIO_API unsigned DosMakePipe(unsigned *phr, unsigned *phw, unsigned cb)
{
    unsigned hh[2], r;
    (void)cb;
    r = fapi_call(FAPI_PIPE, (unsigned short)hh, 0, 0);
    if (r)
        return FAPI_OS2ERR(r, 4);                /* ERROR_TOO_MANY_OPEN_FILES */
    *phr = hh[0];
    *phw = hh[1];
    return 0;
}

/* DosDupHandle: *pnew = FFFFh -> neues Handle, sonst Ziel (wie Dup2) */
FIO_API unsigned DosDupHandle(unsigned h, unsigned *pnew)
{
    unsigned r;
    if (*pnew == 0xFFFF) {
        r = fapi_call(FAPI_DUP, h, 0, 0);
        if (r >= FAPI_ERR_FIRST)
            return FAPI_OS2ERR(r, 4);
        *pnew = r;
        return 0;
    }
    r = fapi_call(FAPI_DUP2, h, *pnew, 0);
    return r ? FAPI_OS2ERR(r, 6) : 0;
}

/* DosScanEnv: Wert der Variablen; *pval zeigt in einen eigenen Puffer
   (gilt bis zum naechsten Aufruf) */
static char scanenv_buf[FAPI_PATHLEN];
FIO_API unsigned DosScanEnv(const char *name, char **pval)
{
    if (fapi_call(FAPI_GETENV, (unsigned short)name, (unsigned short)scanenv_buf,
                  sizeof(scanenv_buf)) >= FAPI_ERR_FIRST)
        return 203;                              /* ERROR_ENVVAR_NOT_FOUND */
    *pval = scanenv_buf;
    return 0;
}

/* DosQFileInfo/DosSetFileInfo Stufe 1 (FILESTATUS) */
FIO_API unsigned DosQFileInfo(unsigned h, unsigned lvl, struct os2_filestatus *fs, unsigned cb)
{
    struct fapi_fhinfo fh;
    unsigned r;
    if (lvl != 1)
        return 124;                              /* ERROR_INVALID_LEVEL  */
    if (cb < sizeof(*fs))
        return 111;                              /* ERROR_BUFFER_OVERFLOW */
    r = fapi_call(FAPI_FHINFO, h, (unsigned short)&fh, 0);
    if (r)
        return FAPI_OS2ERR(r, 6);
    fs->fdateCreation = fs->fdateLastAccess = fs->fdateLastWrite = fh.date;
    fs->ftimeCreation = fs->ftimeLastAccess = fs->ftimeLastWrite = fh.time;
    fs->cbFile = fs->cbFileAlloc = fh.size;
    fs->attrFile = fh.attr & 0x3F;
    return 0;
}
FIO_API unsigned DosSetFileInfo(unsigned h, unsigned lvl, struct os2_filestatus *fs, unsigned cb)
{
    struct fapi_fhinfo fh;
    unsigned r;
    if (lvl != 1)
        return 124;
    if (cb < 12)
        return 111;
    fh.mask = fs->fdateLastWrite || fs->ftimeLastWrite ? 2 : 0;
    fh.date = fs->fdateLastWrite;
    fh.time = fs->ftimeLastWrite;
    if (!fh.mask)
        return 0;
    r = fapi_call(FAPI_FHINFO, h, (unsigned short)&fh, 1);
    return r ? FAPI_OS2ERR(r, 6) : 0;
}

/* DosCWait auf Kinder, die mit DosExecPgm(cmd, EXEC_BG | EXEC_PID) bzw.
   EXEC_DETACH | EXEC_PID gestartet sind (PID = Ergebnis & ~EXEC_PIDRET).
   res[0]: 0 normal, 1 vom System abgebrochen; res[1]: Rueckgabewert */
FIO_API unsigned DosCWait(unsigned scope, unsigned wait, unsigned short *res,
                         unsigned *ppid, unsigned pid)
{
    struct fapi_cwait cw;
    unsigned r;
    (void)scope;
    cw.pid = pid;
    r = fapi_call(FAPI_CWAIT, (unsigned short)&cw, wait ? CW_NOWAIT : 0, 0);
    if (r == FAPI_ERR_AGAIN)
        return 129;                              /* ERROR_CHILD_NOT_COMPLETE */
    if (r)
        return r == FAPI_ERROR ? (pid ? 303 : 128) : FAPI_OS2ERR(r, 128);
    res[0] = (cw.rcab & 0x100) ? 1 : 0;
    res[1] = cw.rcab & 0xFF;
    *ppid = cw.pid;
    return 0;
}

#endif  /* Code */

#endif
