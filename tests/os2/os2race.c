/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Pruefprogramm der OS/2-1.x-Schicht (docs/OS2-1X.md): zwei Threads setzen
 * und lesen je 10 s lang den Zeiger ihrer eigenen Datei (DosChgFilePtr) und
 * fragen den Zustand ihrer eigenen Named Pipe ab. Mit gemeinsamen Daten in
 * der Schicht bekam ein Thread die Werte des anderen (29.12.2026).
 *   wcl -s -bt=os2 -l=os2 -i=$WATCOM/h/os21x tests/os2/os2race.c
 */
#define INCL_DOS
#include <os2.h>
#include <stdio.h>

static BYTE stk[4096];
static ULONG fertig, falsch[2], np_falsch[2], n[2];
static HFILE f[2];
static HPIPE p[2];
static USHORT soll[2];
static volatile USHORT stopp;

static void lauf(int k)
{
    ULONG z, i = 0;
    USHORT st;
    while (!stopp) {
        ULONG w = (i++ & 1023) * 2 + k;         /* 0 gerade, 1 ungerade   */
        if (DosChgFilePtr(f[k], w, FILE_BEGIN, &z) || z != w)
            falsch[k]++;
        if (DosChgFilePtr(f[k], 0L, FILE_CURRENT, &z) || z != w)
            falsch[k]++;
        if (DosQNmPHandState(p[k], &st) || st != soll[k])
            np_falsch[k]++;
        n[k]++;
    }
}

static void FAR faden(void)
{
    lauf(1);
    DosSemClear(&fertig);
    DosExit(EXIT_THREAD, 0);
}

static void FAR wecker(void)
{
    DosSleep(10000L);
    stopp = 1;
    DosExit(EXIT_THREAD, 0);
}
static BYTE stk2[2048];

void main(void)
{
    static char b[4096];
    static char *nf[2] = { "RACE1.TMP", "RACE2.TMP" };
    static char *np[2] = { "\\PIPE\\RACE1", "\\PIPE\\RACE2" };
    USHORT a, w, k;
    TID t;
    for (k = 0; k < 2; k++) {
        a = DosOpen(nf[k], &f[k], &w, 0L, 0, 0x12, 0x42, 0L);
        if (!a)
            a = DosWrite(f[k], b, sizeof(b), &w);
        printf("Datei %u: %u\n", k, a);
        a = DosMakeNmPipe(np[k], &p[k], 2, k ? 0x0503 : 2, 512, 512, 0L);
        printf("Pipe %u: %u\n", k, a);
        DosQNmPHandState(p[k], &soll[k]);
    }
    printf("Zustand %04X %04X\n", soll[0], soll[1]);
    fflush(stdout);
    DosSemSet(&fertig);
    DosCreateThread(faden, &t, stk + sizeof(stk));
    DosCreateThread(wecker, &t, stk2 + sizeof(stk2));
    lauf(0);
    DosSemWait(&fertig, 5000L);
    printf("Durchlaeufe %lu %lu\n", n[0], n[1]);
    printf("Zeiger falsch %lu %lu\n", falsch[0], falsch[1]);
    printf("Pipe falsch %lu %lu\n", np_falsch[0], np_falsch[1]);
    for (k = 0; k < 2; k++) {
        DosClose(f[k]);
        DosClose(p[k]);
        DosDelete(nf[k], 0L);
    }
    printf("%s\n", falsch[0] | falsch[1] | np_falsch[0] | np_falsch[1] ? "FEHLER" : "ok");
}
