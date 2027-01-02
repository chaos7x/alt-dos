/* SPDX-License-Identifier: GPL-2.0-or-later */
/* abbau.c - ein Programm wird beendet, waehrend es schlaeft, und das Schliessen
   seiner Dateien muss auf die Diskette warten: es darf dabei nicht noch einmal
   laufen (bis 02.01.2027 Kernel-Panik #GP: sein Codesegment war schon frei).
   Ohne Argument 6 Runden: starten (ABBAU k), kurz warten, beenden. Das Kind
   schlaeft aus einem zweiten Codesegment heraus, wie ein Dateileser (*.RDR). */
#include "fapi.h"
#include <i86.h>

static char args[FAPI_ARGLEN], nm[] = "A:\\ABBAU0.DAT";
static unsigned char buf[2048];

/* mov ax, FAPI_SLEEP; mov bx, 1; call far 0023:0000; jmp zurueck */
static const unsigned char schlaf[13] = {
    0xB8, FAPI_SLEEP, 0, 0xBB, 1, 0, 0x9A, 0, 0, 0x23, 0, 0xEB, 0xF3
};

static void kind(void)
{
    unsigned i, h, s;
    void (__far *f)(void);
    for (i = 0; i < 8; i++) {
        nm[8] = '0' + i;
        h = DosCreate(nm);
        if (!FAPI_FAILED(h))
            DosWrite(h, buf, sizeof(buf));
    }
    s = DosAllocSeg(sizeof(schlaf));
    for (i = 0; i < sizeof(schlaf); i++)
        ((unsigned char __far *)MK_FP(s, 0))[i] = schlaf[i];
    if (!FAPI_FAILED(fapi_call(FAPI_SEGCTL, SEG_TOCODE, s, 0))) {
        f = (void (__far *)(void))MK_FP(s, 0);
        f();
    }
    puts("kein zweites Codesegment\n");
}

void main(void)
{
    unsigned i, t;
    DosGetArgs(args);
    for (i = 0; args[i] == ' '; i++)
        ;
    if (args[i] == 'k') {
        kind();
        return;
    }
    for (i = 0; i < 6; i++) {
        t = DosExecPgm("C:\\ABBAU.EXE k", EXEC_DETACH | EXEC_PID);
        if (!(t & EXEC_PIDRET)) {
            puts("kein Start\n");
            break;
        }
        DosSleep(5000 + i * 13);
        fapi_call(FAPI_PROC, PROC_KILL, (t & 0xFF) - 1, 0);
        puts(".");
    }
    puts("\nfertig\n");
}
