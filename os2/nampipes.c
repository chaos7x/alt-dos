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

static char name[FAPI_PATHLEN];
static ULONG ms;

static int getname(PSZ s)
{
    unsigned i;
    for (i = 0; i < sizeof(name); i++)
        if ((name[i] = s[i]) == 0)
            return 0;
    return 1;
}

/* Betriebsart setzen (NPM_*) */
static unsigned setmode(USHORT h, unsigned m)
{
    os2_nps.mask = NPX_MODE;
    os2_nps.mode = m;
    os2_nps.name = 0;
    return F(NK_NPIPE, NPIPE_STATE, h, OWN(&os2_nps));
}

/* openmode Bits 0-2: 0 zum Diener, 1 zum Kunden, 2 beides; pipemode: PM_*,
   unteres Byte = Hoechstzahl der Instanzen (FFh beliebig). Die Puffer sind
   fest 2 KB je Richtung, cbOut/cbIn sind nur ein Wunsch wie bei OS/2 */
USHORT API DOSMAKENMPIPE(PSZ nm, PUSHORT ph, USHORT omode, USHORT pmode,
                         USHORT cbout, USHORT cbin, ULONG tmo)
{
    unsigned fl, r, acc = omode & 7;
    (void)cbout; (void)cbin;
    if (acc > 2 || !(pmode & 0xFF) || (pmode & 0x7A00) ||
        ((pmode & PM_MSGREAD) && !(pmode & PM_MSGTYPE)))
        return ERROR_INVALID_PARAMETER;
    if (getname(nm))
        return ERROR_PATH_NOT_FOUND;
    fl = (pmode & PM_MSGTYPE ? NP_MSG : 0) |
         (acc == 0 ? NP_INBOUND : acc == 1 ? NP_OUTBOUND : 0) |
         ((pmode & 0xFF) == 0xFF ? 0 : pmode << 8);
    r = F(NK_NPIPE, NPIPE_MAKE, OWN(name), fl);
    if (r >= NK_E_FIRST)
        return r == NK_E_INUSE ? ERROR_PIPE_BUSY :
               r == NK_E_FULL ? ERROR_NOT_ENOUGH_MEMORY : ERROR_PATH_NOT_FOUND;
    os2_nps.mask = NPX_MODE | NPX_MS;
    os2_nps.mode = (pmode & PM_NOWAIT ? NPM_NOWAIT : 0) |
                   (pmode & PM_MSGREAD ? 0 : NPM_BYTES);
    os2_nps.ms = tmo;
    os2_nps.name = 0;
    F(NK_NPIPE, NPIPE_STATE, r, OWN(&os2_nps));
    *ph = r;
    return NO_ERROR;
}

USHORT API DOSCONNECTNMPIPE(USHORT h)
{
    unsigned r;
    if (os2_npstat(h) || os2_nps.side)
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
    unsigned m;
    if (os2_npstat(h))
        return ERROR_BAD_PIPE;
    m = os2_nps.flags >> 8;
    if (!m)
        m = 0xFF;
    if (os2_nps.mode & NPM_NOWAIT)
        m |= PM_NOWAIT;
    if (!os2_nps.side)
        m |= PM_SERVER;
    if (os2_nps.flags & NP_MSG)
        m |= PM_MSGTYPE | (os2_nps.mode & NPM_BYTES ? 0 : PM_MSGREAD);
    *st = m;
    return NO_ERROR;
}

USHORT API DOSSETNMPHANDSTATE(USHORT h, USHORT st)
{
    if (st & ~(PM_NOWAIT | PM_MSGREAD))
        return ERROR_INVALID_PARAMETER;
    if (os2_npstat(h))
        return ERROR_BAD_PIPE;
    if ((st & PM_MSGREAD) && !(os2_nps.flags & NP_MSG))
        return ERROR_INVALID_PARAMETER;
    setmode(h, (st & PM_NOWAIT ? NPM_NOWAIT : 0) | (st & PM_MSGREAD ? 0 : NPM_BYTES));
    return NO_ERROR;
}

/* Stufe 1, PIPEINFO: Puffer hinaus und herein, Hoechstzahl, Zahl der
   Instanzen, Laenge des Namens mit Nullbyte, Name */
USHORT API DOSQNMPIPEINFO(USHORT h, USHORT lvl, PBYTE b, USHORT cb)
{
    unsigned i, n;
    if (lvl != 1)
        return ERROR_INVALID_LEVEL;
    if (cb < 8)
        return ERROR_BUFFER_OVERFLOW;
    os2_nps.mask = 0;
    os2_nps.name = OWN(name);
    if (F(NK_NPIPE, NPIPE_STATE, h, OWN(&os2_nps)))
        return ERROR_BAD_PIPE;
    n = os2_strlen(name) + 1;
    *(PUSHORT)b = *(PUSHORT)(b + 2) = os2_nps.bufsize;
    b[4] = os2_nps.flags >> 8 ? os2_nps.flags >> 8 : 0xFF;
    b[5] = (UCHAR)os2_nps.inst;
    b[6] = n > 255 ? 0 : (UCHAR)n;
    for (i = 0; i < n && i + 7 < cb; i++)
        b[7 + i] = name[i];
    return i < n ? ERROR_BUFFER_OVERFLOW : NO_ERROR;
}

/* PEEK nimmt Struktur und Puffer nur aus einem Segment: ueber ein eigenes */
static SEL pkseg;

USHORT API DOSPEEKNMPIPE(USHORT h, PBYTE buf, USHORT cb, PUSHORT got,
                         PUSHORT av, PUSHORT st)
{
    struct fapi_nppeek __far *p;
    unsigned i, r;
    if (os2_npstat(h))
        return ERROR_BAD_PIPE;
    if (!pkseg) {
        r = F(NK_ALLOCSEG, os2_nps.bufsize + sizeof(*p), 0, 0);
        if (!r || r >= NK_E_FIRST)
            return ERROR_NOT_ENOUGH_MEMORY;
        pkseg = r;
    }
    p = (struct fapi_nppeek __far *)MK_FP(pkseg, 0);
    p->buf = sizeof(*p);
    p->n = cb > os2_nps.bufsize ? os2_nps.bufsize : cb;
    r = fx(NK_NPIPE, pkseg, NPIPE_PEEK, h, 0);
    if (r)
        return os2_nperr(h, r);
    for (i = 0; i < p->got; i++)
        buf[i] = ((PBYTE)(p + 1))[i];
    *got = p->got;
    av[0] = os2_npstat(h) ? p->msg : os2_nps.data;     /* AVAILDATA        */
    av[1] = p->msg;
    *st = p->state;                     /* NPS_* = NP_* von OS/2           */
    return p->state == NPS_DISC ? ERROR_PIPE_NOT_CONNECTED : NO_ERROR;
}

USHORT API DOSWAITNMPIPE(PSZ nm, ULONG tmo)
{
    unsigned r;
    if (getname(nm))
        return ERROR_PATH_NOT_FOUND;
    ms = tmo ? tmo : NPW_DEFAULT;
    r = F(NK_NPIPE, NPIPE_WAIT, OWN(name), OWN(&ms));
    return !r ? NO_ERROR : r == NK_E_TIMEOUT ? ERROR_SEM_TIMEOUT :
           os2_err(r, ERROR_FILE_NOT_FOUND);
}

/* Nachricht hin, Antwort zurueck; h wartet und liest Nachrichten */
static USHORT trans(USHORT h, PVOID out, USHORT cbo, PVOID in, USHORT cbi, PUSHORT got)
{
    unsigned r = fx(NK_WRITE, FP_SEG(out), h, FP_OFF(out), cbo);
    *got = 0;
    if (r >= NK_E_FIRST)
        return os2_nperr(h, r);
    r = fx(NK_READ, FP_SEG(in), h, FP_OFF(in), cbi);
    if (r >= NK_E_FIRST)
        return os2_nperr(h, r);
    *got = r;
    return !os2_npstat(h) && os2_nps.rest ? ERROR_MORE_DATA : NO_ERROR;
}

USHORT API DOSTRANSACTNMPIPE(USHORT h, PVOID out, USHORT cbo, PVOID in,
                             USHORT cbi, PUSHORT got)
{
    unsigned m;
    USHORT e;
    if (os2_npstat(h) || !(os2_nps.flags & NP_MSG) || (os2_nps.mode & NPM_BYTES))
        return ERROR_BAD_PIPE;
    m = os2_nps.mode;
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
    unsigned h;
    USHORT e;
    while ((h = fx(NK_OPEN, FP_SEG(nm), FP_OFF(nm), OPEN_RW, 0)) == NK_E_INUSE)
        if ((e = DOSWAITNMPIPE(nm, tmo)) != 0)
            return e == ERROR_SEM_TIMEOUT ? ERROR_PIPE_BUSY : e;
    if (h >= NK_E_FIRST)
        return os2_err(h, ERROR_FILE_NOT_FOUND);
    e = os2_npstat(h) || !(os2_nps.flags & NP_MSG) ? ERROR_BAD_PIPE :
        trans(h, out, cbo, in, cbi, got);
    F(NK_CLOSE, h, 0, 0);
    return e;
}
