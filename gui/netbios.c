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

#define NCB_CMD     0
#define NCB_RET     1
#define NCB_BUF     4
#define NCB_LEN     8
#define NCB_CALL    10
#define NCB_POST    44
#define NCB_CPLT    49

#define R_BADLEN    0x01
#define R_TOOMANY   0x22
#define R_NOTLOADED 0xFB

static struct nbw_hdr FAR *nh;
static char nb_name[] = NBW_NAME;
static struct fapi_sem nb_sm;
static WORD nb_seq;

static struct nbs {                     /* Platz aus Sicht der GUI        */
    BYTE FAR *ncb;                      /* NCB im Programm (0: Task weg)  */
    DWORD buf, buf2;                    /* Puffer im Programm             */
    WORD  ao, al;                       /* Bereich im Segment             */
    WORD  l1;                           /* Laenge des ersten Puffers      */
    BYTE  dir;                          /* 1 hin, 2 zurueck               */
    BYTE  cmd;
    int   task;
} ns[NBW_SLOTS];

/* POST aufrufen (gcrt.asm nb_postcall): Ziel, ES:BX, AL, DS */
extern DWORD nb_pfn;
extern WORD nb_pes, nb_pbx, nb_pal, nb_pds;
void nb_postcall(void);

WORD nb_lsl(WORD sel);
#pragma aux nb_lsl = "lsl ax, ax" "jz l1" "xor ax, ax" "l1:" parm [ax] value [ax];

static WORD nb_sem(WORD fn, void FAR *sem)
{
    nb_sm.sem = (DWORD)sem;
    nb_sm.ms = 0xFFFFFFFFUL;
    return fapi_sel(FAPI_SEM, SELOF(&nb_sm), fn, OFFOF(&nb_sm), 0);
}

/* Dienst da? Beim ersten Mal Segment holen, Plaetze leeren, gen + 1
   (der Dienst vergisst dann, was ein frueherer GUI-Lauf angemeldet hat) */
static int nb_open(void)
{
    WORD r, i;
    if (nh)
        return nh->magic == NBW_MAGIC;
    r = fapi_sel(FAPI_SHRSEG, SELOF(nb_name), SHRSEG_GET, 0, OFFOF(nb_name));
    if (FAPI_FAILED(r))
        return 0;
    nh = (struct nbw_hdr FAR *)MKFP(r, 0);
    for (i = 0; i < NBW_SLOTS; i++)
        nh->s[i].st = NBWS_FREE;
    nh->gen++;
    return nh->magic == NBW_MAGIC;
}

static BYTE dir_of(BYTE c)
{
    switch (c) {
    case 0x14: case 0x17: case 0x20: case 0x22: case 0x71: case 0x72:
        return 1;                       /* SEND, CHAIN SEND, Datagramme   */
    case 0x15: case 0x16: case 0x21: case 0x23: case 0x33: case 0x34: case 0x78:
        return 2;                       /* RECEIVE, STATUS, FIND NAME     */
    }
    return 0;
}

/* Bereich fuer n Byte im Segment (erste Luecke) -> Versatz, 0 = kein Platz */
static WORD nb_alloc(WORD i, WORD n)
{
    WORD o = NBW_ARENA, j, moved;
    do {
        moved = 0;
        for (j = 0; j < NBW_SLOTS; j++)
            if (j != i && nh->s[j].st != NBWS_FREE && ns[j].al &&
                o < ns[j].ao + ns[j].al && ns[j].ao < (DWORD)o + n) {
                o = ns[j].ao + ns[j].al;
                moved = 1;
            }
    } while (moved);
    if ((DWORD)o + n > NBW_SIZE)
        return 0;
    ns[i].ao = o;
    ns[i].al = n;
    return o;
}

/* Platz i fertig: Daten und NCB ins Programm, Platz frei, ggf. POST */
static BYTE nb_fin(WORD i, int post)
{
    struct nbw_slot FAR *sl = &nh->s[i];
    struct nbs FAR *p = &ns[i];
    BYTE FAR *a = p->ncb;
    BYTE r = sl->ncb[NCB_RET];
    WORD n;
    DWORD pf;
    if (a) {
        if (p->dir == 2 && p->al && !(r && r != 6)) {
            n = *(WORD FAR *)(sl->ncb + NCB_LEN);
            if (n > p->l1)
                n = p->l1;
            fmemcpy((void FAR *)p->buf, (BYTE FAR *)nh + p->ao, n);
        }
        fmemcpy(a, sl->ncb, 64);
        *(DWORD FAR *)(a + NCB_BUF) = p->buf;
        if (p->cmd == 0x17 || p->cmd == 0x72)
            *(DWORD FAR *)(a + NCB_CALL + 2) = p->buf2;
    }
    p->al = 0;
    sl->st = NBWS_FREE;
    if (post && a && (pf = *(DWORD FAR *)(a + NCB_POST)) != 0 &&
        (SELOF(pf) & 7) == 7) {         /* nur Code der Programme         */
        nb_pfn = pf;
        nb_pes = SELOF(a);
        nb_pbx = OFFOF(a);
        nb_pal = r;
        nb_pds = ds_of_code(SELOF(pf), SELOF(a));
        p->ncb = 0;
        nb_postcall();
    }
    p->ncb = 0;
    return r;
}

static BYTE nb_call(BYTE FAR *a)
{
    struct nbw_slot FAR *sl;
    struct nbs FAR *p;
    WORD i, j, len = 0, l2 = 0, o;
    BYTE cmd = a[NCB_CMD] & 0x7F;
    if (!nb_open()) {
        a[NCB_RET] = R_NOTLOADED;
        return R_NOTLOADED;
    }
    for (i = 0; i < NBW_SLOTS && nh->s[i].st != NBWS_FREE; i++)
        ;
    if (i == NBW_SLOTS) {
        a[NCB_RET] = a[NCB_CPLT] = R_TOOMANY;
        return R_TOOMANY;
    }
    sl = &nh->s[i];
    p = &ns[i];
    fmemcpy(sl->ncb, a, 64);
    p->ncb = a;
    p->cmd = cmd;
    p->dir = dir_of(cmd);
    p->buf = *(DWORD FAR *)(a + NCB_BUF);
    p->al = 0;
    p->task = cur_task;
    if (p->dir)
        len = *(WORD FAR *)(a + NCB_LEN);
    if (cmd == 0x17 || cmd == 0x72) {   /* zweiter Puffer: Laenge, Adresse */
        l2 = *(WORD FAR *)(a + NCB_CALL);
        p->buf2 = *(DWORD FAR *)(a + NCB_CALL + 2);
    }
    p->l1 = len;
    if (cmd == 0x35) {                  /* CANCEL: Platz des Ziel-NCB     */
        *(DWORD FAR *)(sl->ncb + NCB_BUF) = 0;
        for (j = 0; j < NBW_SLOTS; j++)
            if (j != i && nh->s[j].st != NBWS_FREE && ns[j].ncb &&
                (DWORD)ns[j].ncb == p->buf)
                *(DWORD FAR *)(sl->ncb + NCB_BUF) =
                    OFFOF(nh->s[j].ncb) - OFFOF(nh);
    } else if (p->dir) {
        if ((DWORD)len + l2 > NBW_SIZE - NBW_ARENA ||
            ((len || l2) && (o = nb_alloc(i, len + l2)) == 0)) {
            a[NCB_RET] = a[NCB_CPLT] = R_BADLEN;
            return R_BADLEN;
        }
        if (!len && !l2)
            o = NBW_ARENA;
        if (p->dir == 1) {
            if (len)
                fmemcpy((BYTE FAR *)nh + o, (void FAR *)p->buf, len);
            if (l2)
                fmemcpy((BYTE FAR *)nh + o + len, (void FAR *)p->buf2, l2);
        }
        *(DWORD FAR *)(sl->ncb + NCB_BUF) = o;
        if (l2)
            *(DWORD FAR *)(sl->ncb + NCB_CALL + 2) = o + len;
    }
    sl->nowait = (a[NCB_CMD] & 0x80) != 0;
    sl->seq = ++nb_seq;
    if (!sl->nowait) {
        nb_sem(SEM_SET, &sl->sem);
        sl->st = NBWS_POST;
        nb_sem(SEM_WAIT, &sl->sem);
        return nb_fin(i, 0);
    }
    a[NCB_RET] = a[NCB_CPLT] = 0xFF;    /* laeuft                         */
    sl->st = NBWS_POST;
    return 0;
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
    if (!nh)
        return;
    for (i = 0; i < NBW_SLOTS; i++)
        if (nh->s[i].st == NBWS_DONE && nh->s[i].nowait)
            nb_fin(i, 1);
}

/* Task t endet: seine offenen NCBs nicht mehr ins Programm schreiben */
void nb_task_end(int t)
{
    WORD i;
    if (!nh)
        return;
    for (i = 0; i < NBW_SLOTS; i++)
        if (nh->s[i].st != NBWS_FREE && ns[i].task == t)
            ns[i].ncb = 0;
}
