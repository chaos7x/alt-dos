/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * QUECALLS.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md): Warteschlangen von
 * OS/2 1.x ueber NK_QUEUE (docs/FAPI-IPC.md), die sie schon in der
 * Art von OS/2 kennt. Eigener Code nach der veroeffentlichten
 * Schnittstelle (os2/ordinals.txt).
 */
#include "os2dll.h"

const char os2_mod[] = "QUECALLS";

#define ERROR_QUE_PROC_NOT_OWNED  330
#define ERROR_QUE_DUPLICATE       332
#define ERROR_QUE_NO_MEMORY       334
#define ERROR_QUE_INVALID_HANDLE  337
#define ERROR_QUE_EMPTY           342
#define ERROR_QUE_NAME_NOT_EXIST  343
#define ERROR_QUE_INVALID_WAIT    433
#define ERROR_QUE_ELEMENT_NOT_EXIST 333

static char nm[FAPI_PATHLEN];

/* `q` liegt auf dem Stapel (DosReadQueue wartet: mehrere Threads); wo der
   Name dazugehoert, in den gemeinsamen Daten, denn die FAPI nimmt beide aus
   einem Segment */
static struct fapi_queue qn;

static int name(PSZ s)
{
    unsigned i;
    for (i = 0; i < sizeof(nm) - 1 && s[i]; i++)
        nm[i] = s[i];
    nm[i] = 0;
    return s[i] != 0;
}

USHORT API DOSCREATEQUEUE(PUSHORT hq, USHORT order, PSZ n)
{
    unsigned r;
    if (name(n))
        return ERROR_INVALID_PARAMETER;
    qn.order = (UCHAR)order;
    r = F(NK_QUEUE, QUEUE_CREATE, OWN(&qn), OWN(nm));
    if (r == NK_E_EXIST)
        return ERROR_QUE_DUPLICATE;
    if (r)
        return r == NK_E_FULL ? ERROR_QUE_NO_MEMORY : ERROR_INVALID_PARAMETER;
    *hq = qn.hq;
    return NO_ERROR;
}

USHORT API DOSOPENQUEUE(PUSHORT pid, PUSHORT hq, PSZ n)
{
    if (name(n))
        return ERROR_INVALID_PARAMETER;
    if (F(NK_QUEUE, QUEUE_OPEN, OWN(&qn), OWN(nm)))
        return ERROR_QUE_NAME_NOT_EXIST;
    *hq = qn.hq;
    *pid = qn.pid + 1;                   /* PID = Taskplatz + 1 (DOSCALLS) */
    return NO_ERROR;
}

USHORT API DOSWRITEQUEUE(USHORT hq, USHORT req, USHORT cb, PBYTE buf, USHORT prty)
{
    struct fapi_queue q;
    unsigned r;
    q.hq = hq;
    q.request = req;
    q.len = cb;
    q.data = (unsigned long)(void __far *)buf;
    q.prty = (UCHAR)(prty & 15);
    r = FS(NK_QUEUE, QUEUE_WRITE, LOC(&q), 0);
    if (r == NK_E_FULL)
        return ERROR_QUE_NO_MEMORY;
    return r ? ERROR_QUE_INVALID_HANDLE : NO_ERROR;
}

/* gemeinsamer Teil von DosReadQueue/DosPeekQueue */
static USHORT rd(unsigned op, USHORT hq, PUSHORT res, PUSHORT cb, PULONG data,
                 PUSHORT pelem, USHORT wait, PBYTE prty)
{
    struct fapi_queue q;
    unsigned r, elem = *pelem;
    if (wait > 1)
        return ERROR_QUE_INVALID_WAIT;
    q.hq = hq;
    q.elem = elem;
    q.ms = wait ? 0 : 0xFFFFFFFFUL;
    r = FS(NK_QUEUE, op, LOC(&q), 0);
    if (r == NK_E_AGAIN)
        return ERROR_QUE_EMPTY;
    if (r == NK_E_INTR)
        return ERROR_INTERRUPT;
    if (r)
        return elem && FS(NK_QUEUE, QUEUE_QUERY, LOC(&q), 0) < NK_E_FIRST ?
               ERROR_QUE_ELEMENT_NOT_EXIST : ERROR_QUE_INVALID_HANDLE;
    res[0] = q.pid + 1;
    res[1] = q.request;
    *cb = q.len;
    *data = q.data;
    if (prty)
        *prty = q.prty;
    *pelem = q.elem;
    return NO_ERROR;
}

USHORT API DOSREADQUEUE(USHORT hq, PUSHORT res, PUSHORT cb, PULONG data,
                        USHORT elem, USHORT wait, PBYTE prty, ULONG sem)
{
    (void)sem;
    return rd(QUEUE_READ, hq, res, cb, data, &elem, wait & 0xFF, prty);
}

USHORT API DOSPEEKQUEUE(USHORT hq, PUSHORT res, PUSHORT cb, PULONG data,
                        PUSHORT elem, USHORT wait, PBYTE prty, ULONG sem)
{
    (void)sem;
    return rd(QUEUE_PEEK, hq, res, cb, data, elem, wait & 0xFF, prty);
}

USHORT API DOSPURGEQUEUE(USHORT hq)
{
    struct fapi_queue q;
    q.hq = hq;
    return FS(NK_QUEUE, QUEUE_PURGE, LOC(&q), 0) ? ERROR_QUE_PROC_NOT_OWNED : NO_ERROR;
}

USHORT API DOSCLOSEQUEUE(USHORT hq)
{
    struct fapi_queue q;
    q.hq = hq;
    return FS(NK_QUEUE, QUEUE_CLOSE, LOC(&q), 0) ? ERROR_QUE_INVALID_HANDLE : NO_ERROR;
}

USHORT API DOSQUERYQUEUE(USHORT hq, PUSHORT n)
{
    struct fapi_queue q;
    unsigned r;
    q.hq = hq;
    r = FS(NK_QUEUE, QUEUE_QUERY, LOC(&q), 0);
    if (r >= NK_E_FIRST)
        return ERROR_QUE_INVALID_HANDLE;
    *n = r;
    return NO_ERROR;
}
