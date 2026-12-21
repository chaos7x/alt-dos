/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Pruefprogramm NETAPI.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md,
 * docs/NETBIOS-BOX.md "FAPI und OS/2"): NetBios* wie der LAN Manager.
 * Braucht den Dienst NETBIOS.EXE. Uebersetzt mit Open Watcom fuer OS/2 1.x
 * (build.sh: wcc -bt=os2, wlink mit "import ... NETAPI.NAME").
 *   NBOS2 [name]   Datagramm an sich selbst ohne Warten (RAM-Semaphore in
 *                  NCB_POST), mit name zusaetzlich CALL/HANGUP
 */
#define INCL_DOS
#include <os2.h>
#include <stdio.h>
#include <string.h>

USHORT APIENTRY NetBiosOpen(PSZ dev, PSZ res, USHORT opt, PUSHORT ph);
USHORT APIENTRY NetBiosClose(USHORT h, USHORT res);
USHORT APIENTRY NetBiosEnum(PSZ srv, SHORT lev, PBYTE b, USHORT cb,
                            PUSHORT rd, PUSHORT tot);
USHORT APIENTRY NetBiosGetInfo(PSZ srv, PSZ dev, SHORT lev, PBYTE b,
                               USHORT cb, PUSHORT av);
USHORT APIENTRY NetBiosSubmit(USHORT h, USHORT opt, PBYTE ncb);

static BYTE ncb[64], ncb2[64], buf[64], rbuf[64];
static ULONG sem;
static int bad;

static void res(const char *w, unsigned got, unsigned want)
{
    printf("%s: %s", w, got == want ? "OK\n" : "FEHLER");
    if (got != want) {
        printf(", %u statt %u\n", got, want);
        bad++;
    }
}

static void name16(BYTE *d, const char *s)
{
    int i;
    for (i = 0; i < 15; i++)
        d[i] = *s ? (BYTE)*s++ : ' ';
    d[15] = 0;
}

static unsigned run(USHORT h, BYTE *n)
{
    unsigned r = NetBiosSubmit(h, 0, n);
    return r ? r : n[1];
}

int main(int argc, char **argv)
{
    USHORT h = 0, rd, tot, av, num, i;
    puts("NBOS2 - NETAPI.DLL");
    res("NetBiosEnum", NetBiosEnum(NULL, 1, buf, sizeof(buf), &rd, &tot), 0);
    res("  Eintraege", rd * 10 + tot, 11);
    res("NetBiosGetInfo zu klein", NetBiosGetInfo(NULL, "NET1", 0, buf, 4, &av), 2123);
    res("  benoetigt", av, 17);
    if (NetBiosOpen("NET1", NULL, 1, &h)) {
        puts("NetBiosOpen: FEHLER (NETBIOS.EXE laeuft nicht?)");
        return 1;
    }
    res("NetBiosOpen", h, 1);
    memset(ncb, 0, 64);
    ncb[0] = 0x30;
    name16(ncb + 26, "NBOS2");
    res("ADD NAME NBOS2", run(h, ncb), 0);
    num = ncb[3];
    memset(ncb2, 0, 64);
    ncb2[0] = 0x21 | 0x80;
    ncb2[3] = (BYTE)num;
    *(PBYTE *)(ncb2 + 4) = rbuf;
    *(USHORT *)(ncb2 + 8) = sizeof(rbuf);
    DosSemSet(&sem);
    *(PVOID *)(ncb2 + 44) = &sem;
    res("RECEIVE DATAGRAM ohne Warten", NetBiosSubmit(h, 0, ncb2), 0);
    memset(ncb, 0, 64);
    ncb[0] = 0x20;
    ncb[3] = (BYTE)num;
    name16(ncb + 10, "NBOS2");
    strcpy((char *)buf, "Hallo von OS/2");
    *(PBYTE *)(ncb + 4) = buf;
    *(USHORT *)(ncb + 8) = 15;
    res("SEND DATAGRAM", run(h, ncb), 0);
    res("  Semaphore aus NCB_POST", DosSemWait(&sem, 5000L), 0);
    res("  RECEIVE fertig", ncb2[49], 0);
    res("  Daten", strcmp((char *)rbuf, "Hallo von OS/2"), 0);
    if (argc > 1) {
        memset(ncb, 0, 64);
        ncb[0] = 0x10;
        name16(ncb + 10, argv[1]);
        name16(ncb + 26, "NBOS2");
        ncb[42] = ncb[43] = 20;
        res("CALL", run(h, ncb), 0);
        if (!ncb[1]) {
            i = ncb[2];
            memset(ncb, 0, 64);
            ncb[0] = 0x12;
            ncb[2] = (BYTE)i;
            res("HANGUP", run(h, ncb), 0);
        }
    }
    memset(ncb, 0, 64);
    ncb[0] = 0x31;
    name16(ncb + 26, "NBOS2");
    res("DELETE NAME", run(h, ncb), 0);
    res("NetBiosClose", NetBiosClose(h, 0), 0);
    printf("NBOS2: %d Fehler\n", bad);
    return bad ? 1 : 0;
}
