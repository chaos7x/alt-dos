/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SESMGR.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md): DosStartSession
 * startet eine unabhaengige Sitzung als eigene AT-DOS-Sitzung (FAPI
 * DosExecPgm EXEC_ASYNC). Eine abhaengige (Related = 1, so startet die
 * Watcom-Laufzeit mit spawn/P_WAIT Vollbildprogramme) laeuft in der
 * Sitzung des Aufrufers bis zum Ende; danach steht in der Warteschlange
 * TermQ die Endmeldung wie bei OS/2 (Kennwort 0, Daten = Sitzung,
 * Rueckgabewert). Die uebrigen Sitzungsaufrufe nehmen an. Eigener Code
 * nach der veroeffentlichten Schnittstelle (os2/ordinals.txt).
 */
#include "os2dll.h"

const char os2_mod[] = "SESMGR";

static char cmd[FAPI_ARGLEN + FAPI_PATHLEN];
static char qn[FAPI_PATHLEN];
static unsigned short term[2];          /* Endmeldung: Sitzung, Wert       */
static struct fapi_queue q;

/* STARTDATA: Length, Related, FgBg, TraceOpt, PgmTitle, PgmName,
   PgmInputs, TermQ ... */
USHORT API DOSSTARTSESSION(PBYTE sd, PUSHORT sid, PUSHORT pid)
{
    PSZ name = *(PSZ __far *)(sd + 12);
    PSZ args = *(PSZ __far *)(sd + 16);
    static const char shell[] = "CMD.EXE";
    unsigned n = 0, i, r, rel;
    PSZ tq;
    if (*(PUSHORT)sd < 24)
        return ERROR_INVALID_PARAMETER;
    if (name)
        for (i = 0; name[i] && n < sizeof(cmd) - 2; i++)
            cmd[n++] = name[i];
    else
        for (i = 0; shell[i]; i++)
            cmd[n++] = shell[i];
    if (args && args[0]) {
        cmd[n++] = ' ';
        for (i = 0; args[i] && n < sizeof(cmd) - 1; i++)
            cmd[n++] = args[i];
    }
    cmd[n] = 0;
    rel = *(PUSHORT)(sd + 2) == 1;
    r = F(FAPI_EXECPGM, OWN(cmd), rel ? EXEC_SYNC : EXEC_ASYNC, 0);
    if (r)
        return r == EXEC_ERR_NOMEM ? ERROR_NOT_ENOUGH_MEMORY : ERROR_FILE_NOT_FOUND;
    tq = *(PSZ __far *)(sd + 20);
    if (rel && tq) {                    /* Endmeldung in die Schlange      */
        for (i = 0; tq[i] && i < sizeof(qn) - 1; i++)
            qn[i] = tq[i];
        qn[i] = 0;
        term[0] = 0;
        term[1] = F(FAPI_QCHILDRC, 0, 0, 0) & 0xFF;
        if (!F(FAPI_QUEUE, QUEUE_OPEN, OWN(&q), OWN(qn))) {
            q.request = 0;
            q.len = sizeof(term);
            q.data = (unsigned long)(void __far *)term;
            q.prty = 0;
            F(FAPI_QUEUE, QUEUE_WRITE, OWN(&q), 0);
        }
    }
    if (sid)
        *sid = 0;
    if (pid)
        *pid = 0;
    return NO_ERROR;
}

USHORT API DOSSELECTSESSION(USHORT sid, ULONG rsv)
{
    (void)sid; (void)rsv;
    return NO_ERROR;
}

USHORT API DOSSETSESSION(USHORT sid, PBYTE st)
{
    (void)sid; (void)st;
    return NO_ERROR;
}

USHORT API DOSSTOPSESSION(USHORT scope, USHORT sid, ULONG rsv)
{
    (void)scope; (void)sid; (void)rsv;
    return NO_ERROR;
}
