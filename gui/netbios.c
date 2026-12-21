/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - NetBIOSCall (KERNEL.103) fuer Win16-Programme, Stufe N2e
 * (docs/NETBIOS-BOX.md "N2e"). Wie INT 5Ch: NCB bei ES:BX, Ergebnis in AL.
 *
 * Ausgefuehrt wird jedes NCB vom Dienst NETBIOS.EXE wie fuer eine DOS-Box
 * (dort Kunde 8); der Weg dorthin ist ein gemeinsames Segment
 * (include/nbw.h) statt des Kernels. Die GUI kopiert das NCB in einen
 * freien Platz und die Daten in den Bereich dahinter, NCB_BUFFER zeigt
 * dann als 0:Versatz in das Segment. Befehle mit Warten warten auf die
 * Semaphore des Platzes. Befehle ohne Warten kehren mit FFh zurueck; die
 * Hauptschleife (nb_poll) holt fertige ab, schreibt NCB und Daten ins
 * Programm und ruft POST - mit ES:BX = NCB und AL = Ergebnis wie unter
 * DOS (Interrupts bleiben an: Ring 3); der Rueckweg nimmt IRET wie RETF.
 * Ohne Dienst antwortet NetBIOSCall wie bisher mit FBh ("nicht geladen").
 *
 * Grenzen: POST kommt aus der Hauptschleife, nicht zur Interruptzeit -
 * ein Programm, das ohne GetMessage/Yield auf NCB_CMD_CPLT wartet, wartet
 * ewig (Windows 3.1 setzt es zur Interruptzeit). Befehle mit Warten halten
 * die ganze Oberflaeche an, bis sie fertig sind (wie unter Windows 3.1
 * im Standard-Modus). Puffer zusammen hoechstens 59 KB je Befehl.
 */
#include "gui.h"
#include "../include/nbw.h"

static char nb_name[] = NBW_NAME;
static struct fapi_sem nb_sm;

static unsigned nbw_semop(unsigned fn, unsigned long sem)
{
    nb_sm.sem = sem;
    nb_sm.ms = 0xFFFFFFFFUL;
    return fapi_sel(FAPI_SEM, SELOF(&nb_sm), fn, OFFOF(&nb_sm), 0);
}
static unsigned nbw_getseg(void)
{
    return fapi_sel(FAPI_SHRSEG, SELOF(nb_name), SHRSEG_GET, 0, OFFOF(nb_name));
}
#define NBW_NOCLI
#include "../include/nbwcli.h"

#define NCB_CMD     0
#define NCB_RET     1
#define NCB_POST    44
#define NCB_CPLT    49
#define R_NOTLOADED 0xFB

/* POST aufrufen (gcrt.asm nb_postcall): Ziel, ES:BX, AL, DS */
extern DWORD nb_pfn;
extern WORD nb_pes, nb_pbx, nb_pal, nb_pds;
void nb_postcall(void);

WORD nb_lsl(WORD sel);
#pragma aux nb_lsl = "lsl ax, ax" "jz l1" "xor ax, ax" "l1:" parm [ax] value [ax];

static int nb_up;

/* Dienst da? Beim ersten Mal: Plaetze eines frueheren GUI-Laufs frei,
   gen + 1 (der Dienst vergisst, was jener angemeldet hat) */
static int nb_open(void)
{
    WORD i;
    if (!nbw_open())
        return 0;
    if (!nb_up) {
        nb_up = 1;
        nbw_lock();
        for (i = 0; i < NBW_SLOTS; i++)
            if (nbw_h->s[i].cli == 0)
                nbw_h->s[i].st = NBWS_FREE;
        nbw_h->gen++;
        nbw_unlock();
    }
    return 1;
}

/* Platz i fertig: ins Programm, ggf. POST */
static BYTE nb_fin(WORD i, int post)
{
    BYTE FAR *a;
    BYTE r = nbw_fin(i, &a);
    DWORD pf;
    if (post && a && (pf = *(DWORD FAR *)(a + NCB_POST)) != 0 &&
        (SELOF(pf) & 7) == 7) {         /* nur Code der Programme         */
        nb_pfn = pf;
        nb_pes = SELOF(a);
        nb_pbx = OFFOF(a);
        nb_pal = r;
        nb_pds = ds_of_code(SELOF(pf), SELOF(a));
        nb_postcall();
    }
    return r;
}

static BYTE nb_call(BYTE FAR *a)
{
    unsigned i;
    BYTE r;
    if (!nb_open()) {
        a[NCB_RET] = R_NOTLOADED;
        return R_NOTLOADED;
    }
    r = nbw_submit(0, a, &i);
    if (r) {
        a[NCB_RET] = a[NCB_CPLT] = r;
        return r;
    }
    nbw_p[i].task = cur_task;
    if (!nbw_h->s[i].nowait) {
        nbw_wait(i);
        return nb_fin(i, 0);
    }
    a[NCB_RET] = a[NCB_CPLT] = 0xFF;    /* laeuft (Dienst schreibt erst  */
    return 0;                           /* ins Segment, nb_poll zurueck)  */
}

/* NetBIOSCall: REGCALL in gcrt.asm, Rahmen DS ES DI SI BP SP BX DX CX AX */
extern WORD rg_ss, rg_sp;
#define RG(i)   (((WORD FAR *)MKFP(rg_ss, rg_sp))[i])
void rg_netbios(void)
{
    WORD es = RG(1), bx = RG(6), lim = nb_lsl(es);
    BYTE r;
    if (!lim || lim < bx + 63u || bx > 0xFFC0u)
        r = R_NOTLOADED;                /* kein NCB lesbar                */
    else
        r = nb_call((BYTE FAR *)MKFP(es, bx));
    RG(9) = (RG(9) & 0xFF00) | r;
}

/* Hauptschleife: fertige Befehle ohne Warten abholen, POST */
void nb_poll(void)
{
    WORD i;
    if (!nb_up)
        return;
    for (i = 0; i < NBW_SLOTS; i++)
        if (nbw_h->s[i].st == NBWS_DONE && nbw_h->s[i].nowait &&
            nbw_h->s[i].cli == 0)
            nb_fin(i, 1);
}

/* Task t endet: seine offenen NCBs nicht mehr ins Programm schreiben */
void nb_task_end(int t)
{
    WORD i;
    if (!nb_up)
        return;
    for (i = 0; i < NBW_SLOTS; i++)
        if (nbw_h->s[i].st != NBWS_FREE && nbw_h->s[i].cli == 0 &&
            nbw_p[i].task == t)
            nbw_p[i].ncb = 0;
}
