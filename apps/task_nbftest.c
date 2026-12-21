/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NBFTEST.EXE - Test fuer NetBios* der FAPI (apps/nbapi.c, wie NETAPI.DLL
 * des LAN Manager fuer OS/2), docs/NETBIOS-BOX.md "FAPI und OS/2".
 * Braucht den Dienst NETBIOS.EXE.
 *
 *   NBFTEST [name]   Geraete, Namen, Datagramm an sich selbst (ohne
 *                    Warten, Semaphore in NCB_POST); mit name zusaetzlich
 *                    CALL/HANGUP an diesen NetBIOS-Namen (z. B. Samba)
 */
#include "fapi.h"
#include "util.h"
#include "nbapi.h"

static char args[FAPI_ARGLEN];
static unsigned char ncb[64], ncb2[64];
static char buf[64], rbuf[64];
static unsigned short h, rd, tot, av;
static unsigned long sem;               /* RAM-Semaphore fuer NCB_POST    */
static struct fapi_sem sw;
static unsigned bad;

static void res(const char *what, unsigned got, unsigned want)
{
    puts(what);
    puts(got == want ? ": OK\n" : ": FEHLER, Ergebnis ");
    if (got != want) {
        put_num(got, 0, 0);
        puts(" statt ");
        put_num(want, 0, 0);
        puts("\n");
        bad++;
    }
}

static void name16(unsigned char *d, const char *s)
{
    unsigned i;
    for (i = 0; i < 15; i++)
        d[i] = *s ? (unsigned char)*s++ : ' ';
    d[15] = 0;
}

static void clr(unsigned char *n)
{
    unsigned i;
    for (i = 0; i < 64; i++)
        n[i] = 0;
}

static unsigned run(unsigned char *n)
{
    unsigned r = NetBiosSubmit(h, 0, n);
    return r ? r : n[1];
}

void main(void)
{
    char *a;
    unsigned i, num, r;

    DosGetArgs(args);
    for (a = args; *a == ' '; a++)
        ;
    puts("NBFTEST - NetBios* der FAPI\n");
    r = NetBiosEnum(0, 1, buf, sizeof(buf), &rd, &tot);
    res("NetBiosEnum Stufe 1", r, 0);
    res("  Eintraege", rd * 10 + tot, 11);
    res("  Name NET1", buf[0] == 'N' && buf[3] == '1' && !buf[4], 1);
    res("NetBiosEnum Stufe 7", NetBiosEnum(0, 7, buf, sizeof(buf), &rd, &tot), 124);
    r = NetBiosGetInfo(0, "net1", 1, buf, 10, &av);
    res("NetBiosGetInfo zu klein", r, NERR_BufTooSmall);
    res("  benoetigt", av, 42);
    res("NetBiosGetInfo falsches Geraet",
        NetBiosGetInfo(0, "NET2", 0, buf, sizeof(buf), &av), 87);
    res("NetBiosClose ohne Open", NetBiosClose(1, 0), 6);
    r = NetBiosOpen("NET1", 0, 1, &h);
    res("NetBiosOpen NET1", r, 0);
    if (r) {
        puts("Dienst NETBIOS.EXE laeuft nicht?\n");
        DosExit(1);
    }
    res("  Handle", h, 1);
    res("NetBiosSubmit Kette", NetBiosSubmit(h, 1, ncb), 87);
    res("NetBiosSubmit Handle 5", NetBiosSubmit(5, 0, ncb), 6);

    clr(ncb);                           /* ADD NAME mit Warten            */
    ncb[0] = 0x30;
    name16(ncb + 26, "NBFTEST");
    res("ADD NAME NBFTEST", run(ncb), 0);
    num = ncb[3];
    res("  Namensnummer", num != 0 && num != 0xFF, 1);

    clr(ncb2);                          /* RECEIVE DATAGRAM ohne Warten   */
    ncb2[0] = 0x21 | 0x80;
    ncb2[3] = (unsigned char)num;
    *(void __far **)(ncb2 + 4) = rbuf;
    *(unsigned *)(ncb2 + 8) = sizeof(rbuf);
    sem = 0;
    sw.sem = (unsigned long)(void __far *)&sem;
    sw.ms = 0;
    DosSemSet(&sw);
    *(unsigned long *)(ncb2 + 44) = sw.sem;
    r = NetBiosSubmit(h, 0, ncb2);
    res("RECEIVE DATAGRAM ohne Warten", r, 0);
    res("  laeuft (FFh)", ncb2[1] == 0xFF || ncb2[49] == 0xFF || ncb2[1] == 0, 1);

    clr(ncb);                           /* SEND DATAGRAM an sich selbst   */
    ncb[0] = 0x20;
    ncb[3] = (unsigned char)num;
    name16(ncb + 10, "NBFTEST");
    for (i = 0; i < 20; i++)
        buf[i] = (char)('A' + i);
    *(void __far **)(ncb + 4) = buf;
    *(unsigned *)(ncb + 8) = 20;
    res("SEND DATAGRAM an NBFTEST", run(ncb), 0);
    sw.ms = 5000;
    res("  Semaphore aus NCB_POST frei", DosSemWait(&sw), 0);
    res("  RECEIVE fertig", ncb2[49], 0);
    res("  Laenge", *(unsigned *)(ncb2 + 8), 20);
    for (i = 0; i < 20 && rbuf[i] == (char)('A' + i); i++)
        ;
    res("  Daten", i, 20);

    if (*a) {                           /* CALL/HANGUP an einen Server    */
        clr(ncb);
        ncb[0] = 0x10;
        name16(ncb + 10, a);
        name16(ncb + 26, "NBFTEST");
        ncb[42] = ncb[43] = 20;
        res("CALL", run(ncb), 0);
        if (!ncb[1]) {
            i = ncb[2];
            clr(ncb);
            ncb[0] = 0x12;
            ncb[2] = (unsigned char)i;
            res("HANGUP", run(ncb), 0);
        }
    }

    clr(ncb);
    ncb[0] = 0x31;
    name16(ncb + 26, "NBFTEST");
    res("DELETE NAME", run(ncb), 0);
    res("NetBiosClose", NetBiosClose(h, 0), 0);
    res("NetBiosClose zweimal", NetBiosClose(h, 0), 6);
    puts(bad ? "NBFTEST: Fehler: " : "NBFTEST: 0 Fehler\n");
    if (bad) {
        put_num(bad, 0, 0);
        puts("\n");
    }
    DosExit(bad ? 1 : 0);
}
