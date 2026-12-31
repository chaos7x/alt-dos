/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NAMPIPES.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md): Named Pipes ueber
 * NK_NPIPE (kernel/npipe.c). Eigener Code nach der veroeffentlichten
 * Schnittstelle von OS/2 1.x. DosOpen, DosRead, DosWrite und DosClose auf
 * einer Named Pipe stehen in doscalls.c.
 */
#include "os2dll.h"

const char os2_mod[] = "NAMPIPES";

#define PM_NOWAIT    0x8000             /* Betriebsart wie bei OS/2       */
#define PM_SERVER    0x4000
#define PM_MSGTYPE   0x0400
#define PM_MSGREAD   0x0100

/* Name nach d (FAPI_PATHLEN Byte auf dem Stapel des Rufers: mehrere Threads
   duerfen zugleich warten), 1 = zu lang */
static int getname(char __far *d, PSZ s)
{
    unsigned i;
    for (i = 0; i < FAPI_PATHLEN; i++)
        if ((d[i] = s[i]) == 0)
            return 0;
    return 1;
}

/* Betriebsart setzen (NPM_*) */
static unsigned setmode(USHORT h, unsigned m)
{
    struct fapi_npstate np;
    np.mask = NPX_MODE;
    np.mode = m;
    return os2_npset(h, &np);
}

/* openmode Bits 0-2: 0 zum Diener, 1 zum Kunden, 2 beides; pipemode: PM_*,
   unteres Byte = Hoechstzahl der Instanzen (FFh beliebig). Die Puffer sind
   fest 2 KB je Richtung, cbOut/cbIn sind nur ein Wunsch wie bei OS/2 */
USHORT API DOSMAKENMPIPE(PSZ nm, PUSHORT ph, USHORT omode, USHORT pmode,
                         USHORT cbout, USHORT cbin, ULONG tmo)
{
    struct fapi_npstate np;
    unsigned fl, r, acc = omode & 7;
    (void)cbout; (void)cbin;
    if (acc > 2 || !(pmode & 0xFF) || (pmode & 0x7A00) ||
        ((pmode & PM_MSGREAD) && !(pmode & PM_MSGTYPE)))
        return ERROR_INVALID_PARAMETER;
    if (os2_strlen(nm) >= FAPI_PATHLEN)
        return ERROR_PATH_NOT_FOUND;
    fl = (pmode & PM_MSGTYPE ? NP_MSG : 0) |
         (acc == 0 ? NP_INBOUND : acc == 1 ? NP_OUTBOUND : 0) |
         ((pmode & 0xFF) == 0xFF ? 0 : pmode << 8);
    r = fx(NK_NPIPE, FP_SEG(nm), NPIPE_MAKE, FP_OFF(nm), fl);
    if (r >= NK_E_FIRST)
        return r == NK_E_INUSE ? ERROR_PIPE_BUSY :
               r == NK_E_FULL ? ERROR_NOT_ENOUGH_MEMORY : ERROR_PATH_NOT_FOUND;
    np.mask = NPX_MODE | NPX_MS;
    np.mode = (pmode & PM_NOWAIT ? NPM_NOWAIT : 0) |
                   (pmode & PM_MSGREAD ? 0 : NPM_BYTES);
    np.ms = tmo;
    os2_npset(r, &np);
    if (!(omode & 0x80))                /* Kinder erben sie wie eine Datei */
        F(NK_DUP, r, DUP_INHERIT, 0);
    *ph = r;
    return NO_ERROR;
}

USHORT API DOSCONNECTNMPIPE(USHORT h)
{
    struct fapi_npstate np;
    unsigned r;
    if (os2_npstat(h, &np) || np.side)
        return ERROR_BAD_PIPE;
    r = F(NK_NPIPE, NPIPE_CONNECT, h, 0);
    return !r ? NO_ERROR : r == NK_E_AGAIN ? ERROR_PIPE_NOT_CONNECTED : os2_nperr(h, r);
}

USHORT API DOSDISCONNECTNMPIPE(USHORT h)
{
    return F(NK_NPIPE, NPIPE_DISCONNECT, h, 0) ? ERROR_BAD_PIPE : NO_ERROR;
}

USHORT API DOSQNMPHANDSTATE(USHORT h, PUSHORT st)
{
    struct fapi_npstate np;
    unsigned m;
    if (os2_npstat(h, &np))
        return ERROR_BAD_PIPE;
    m = np.flags >> 8;
    if (!m)
        m = 0xFF;
    if (np.mode & NPM_NOWAIT)
        m |= PM_NOWAIT;
    if (!np.side)
        m |= PM_SERVER;
    if (np.flags & NP_MSG)
        m |= PM_MSGTYPE | (np.mode & NPM_BYTES ? 0 : PM_MSGREAD);
    *st = m;
    return NO_ERROR;
}

USHORT API DOSSETNMPHANDSTATE(USHORT h, USHORT st)
{
    struct fapi_npstate np;
    if (st & ~(PM_NOWAIT | PM_MSGREAD))
        return ERROR_INVALID_PARAMETER;
    if (os2_npstat(h, &np))
        return ERROR_BAD_PIPE;
    if ((st & PM_MSGREAD) && !(np.flags & NP_MSG))
        return ERROR_INVALID_PARAMETER;
    setmode(h, (st & PM_NOWAIT ? NPM_NOWAIT : 0) | (st & PM_MSGREAD ? 0 : NPM_BYTES));
    return NO_ERROR;
}

/* Stufe 1, PIPEINFO: Puffer hinaus und herein, Hoechstzahl, Zahl der
   Instanzen, Laenge des Namens mit Nullbyte, Name */
USHORT API DOSQNMPIPEINFO(USHORT h, USHORT lvl, PBYTE b, USHORT cb)
{
    struct fapi_npstate np;
    unsigned i, n;
    char nam[FAPI_PATHLEN];
    if (lvl != 1)
        return ERROR_INVALID_LEVEL;
    if (cb < 8)
        return ERROR_BUFFER_OVERFLOW;
    if (os2_npstat(h, &np))
        return ERROR_BAD_PIPE;
    np.name = LOC(nam);
    if (FS(NK_NPIPE, NPIPE_STATE, h, LOC(&np)))
        return ERROR_BAD_PIPE;
    n = os2_strlen(nam) + 1;
    *(PUSHORT)b = *(PUSHORT)(b + 2) = np.bufsize;
    b[4] = np.flags >> 8 ? np.flags >> 8 : 0xFF;
    b[5] = (UCHAR)np.inst;
    b[6] = n > 255 ? 0 : (UCHAR)n;
    for (i = 0; i < n && i + 7 < cb; i++)
        b[7 + i] = nam[i];
    return i < n ? ERROR_BUFFER_OVERFLOW : NO_ERROR;
}

/* PEEK nimmt Struktur und Puffer nur aus einem Segment: ueber ein eigenes.
   Wer es benutzt, nimmt es heraus (pktake), ein zweiter Thread holt sich
   solange ein neues */
static SEL pkseg;
SEL pktake(SEL neu);
#pragma aux pktake = "xchg ax, pkseg" __parm [__ax] __value [__ax] __modify []

#pragma aux (__pascal) DOSPEEKNMPIPE API_ES;
USHORT API DOSPEEKNMPIPE(USHORT h, PBYTE buf, USHORT cb, PUSHORT got,
                         PUSHORT av, PUSHORT st)
{
    struct fapi_npstate np;
    struct fapi_nppeek __far *p;
    unsigned i, r;
    USHORT e;
    SEL s;
    if (os2_npstat(h, &np))
        return ERROR_BAD_PIPE;
    if (!(s = pktake(0))) {
        s = F(NK_ALLOCSEG, np.bufsize + sizeof(*p), 0, 0);
        if (!s || s >= NK_E_FIRST)
            return ERROR_NOT_ENOUGH_MEMORY;
    }
    p = (struct fapi_nppeek __far *)MK_FP(s, 0);
    p->buf = sizeof(*p);
    p->n = cb > np.bufsize ? np.bufsize : cb;
    r = fx(NK_NPIPE, s, NPIPE_PEEK, h, 0);
    if (r)
        e = os2_nperr(h, r);
    else {
        for (i = 0; i < p->got; i++)
            buf[i] = ((PBYTE)(p + 1))[i];
        *got = p->got;
        av[0] = os2_npstat(h, &np) ? p->msg : np.data;  /* AVAILDATA       */
        av[1] = p->msg;
        *st = p->state;                 /* NPS_* = NP_* von OS/2           */
        e = p->state == NPS_DISC ? ERROR_PIPE_NOT_CONNECTED : NO_ERROR;
    }
    if ((s = pktake(s)) != 0)           /* ein anderer legte seins zurueck */
        F(NK_FREESEG, s, 0, 0);
    return e;
}

USHORT API DOSWAITNMPIPE(PSZ nm, ULONG tmo)
{
    unsigned r;
    char nam[FAPI_PATHLEN];
    ULONG ms = tmo ? tmo : NPW_DEFAULT;
    if (getname(nam, nm))
        return ERROR_PATH_NOT_FOUND;
    r = FS(NK_NPIPE, NPIPE_WAIT, LOC(nam), LOC(&ms));
    return !r ? NO_ERROR : r == NK_E_TIMEOUT ? ERROR_SEM_TIMEOUT :
           os2_err(r, ERROR_FILE_NOT_FOUND);
}

/* Nachricht hin, Antwort zurueck; h wartet und liest Nachrichten */
static USHORT trans(USHORT h, PVOID out, USHORT cbo, PVOID in, USHORT cbi, PUSHORT got)
{
    struct fapi_npstate np;
    unsigned r = fx(NK_WRITE, FP_SEG(out), h, FP_OFF(out), cbo);
    *got = 0;
    if (r >= NK_E_FIRST)
        return os2_nperr(h, r);
    r = fx(NK_READ, FP_SEG(in), h, FP_OFF(in), cbi);
    if (r >= NK_E_FIRST)
        return os2_nperr(h, r);
    *got = r;
    return !os2_npstat(h, &np) && np.rest ? ERROR_MORE_DATA : NO_ERROR;
}

USHORT API DOSTRANSACTNMPIPE(USHORT h, PVOID out, USHORT cbo, PVOID in,
                             USHORT cbi, PUSHORT got)
{
    struct fapi_npstate np;
    unsigned m;
    USHORT e;
    if (os2_npstat(h, &np) || !(np.flags & NP_MSG) || (np.mode & NPM_BYTES))
        return ERROR_BAD_PIPE;
    m = np.mode;
    if (m)                              /* wartet immer, auch bei NOWAIT  */
        setmode(h, 0);
    e = trans(h, out, cbo, in, cbi, got);
    if (m)
        setmode(h, m);
    return e;
}

USHORT API DOSCALLNMPIPE(PSZ nm, PVOID out, USHORT cbo, PVOID in, USHORT cbi,
                         PUSHORT got, ULONG tmo)
{
    struct fapi_npstate np;
    unsigned h;
    USHORT e;
    while ((h = fx(NK_OPEN, FP_SEG(nm), FP_OFF(nm), OPEN_RW, 0)) == NK_E_INUSE)
        if ((e = DOSWAITNMPIPE(nm, tmo)) != 0)
            return e == ERROR_SEM_TIMEOUT ? ERROR_PIPE_BUSY : e;
    if (h >= NK_E_FIRST)
        return os2_err(h, ERROR_FILE_NOT_FOUND);
    e = os2_npstat(h, &np) || !(np.flags & NP_MSG) ? ERROR_BAD_PIPE :
        trans(h, out, cbo, in, cbi, got);
    F(NK_CLOSE, h, 0, 0);
    return e;
}
