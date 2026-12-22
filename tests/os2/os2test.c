/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Pruefprogramm der OS/2-1.x-Schicht (docs/OS2-1X.md): ruft die
 * Funktionen von DOSCALLS, VIOCALLS, KBDCALLS, NLS und MSG direkt auf
 * und schreibt die Ergebnisse auf die Standardausgabe. Uebersetzt mit
 * Open Watcom fuer OS/2 1.x (Kopfdateien h/os21x, Bibliothek os2.lib):
 *
 *     wcl -q -bt=os2 -l=os2 -i=$WATCOM/h/os21x os2test.c
 *
 * Unter OS/2 1.3 liefert es dieselben Zeilen (bis auf Datum, Pfade und
 * Laufwerke); KBD-Teil nur mit Argument /K.
 */
#define INCL_BASE
#include <os2.h>
#include <stdio.h>
#include <string.h>

static void line(const char *what, USHORT rc)
{
    printf("%-22s rc=%u\n", what, rc);
}

int main(int argc, char **argv)
{
    SEL env, sel, gs, ls;
    USHORT cmd, rc, v, h, act, n, i, drv, cnt;
    ULONG map, pos;
    char buf[300];
    char far *p;
    PSZ val;
    DATETIME dt;
    FILEFINDBUF ff;
    HDIR hd;
    PIDINFO pid;
    VIOMODEINFO vm;
    BYTE cell[2];
    COUNTRYCODE cc;
    COUNTRYINFO ci;
    FILESTATUS fs;
    GINFOSEG FAR *gi;
    LINFOSEG FAR *li;
    RESULTCODES res;

    printf("argv[0]=%s argc=%d\n", argv[0], argc);
    DosGetVersion(&v);
    printf("Version %u.%u\n", v >> 8, v & 0xFF);
    rc = DosGetEnv(&env, &cmd);
    p = MAKEP(env, cmd);
    printf("DosGetEnv rc=%u argv0=[%Fs] Argumente=[%Fs]\n", rc, p,
           p + _fstrlen(p) + 1);
    rc = DosScanEnv("PATH", &val);
    printf("DosScanEnv PATH rc=%u [%Fs]\n", rc, rc ? "" : (char far *)val);
    DosGetPID(&pid);
    printf("PID %u TID %u Eltern %u\n", pid.pid, pid.tid, pid.pidParent);
    DosGetDateTime(&dt);
    printf("Datum %02u.%02u.%04u %02u:%02u Wochentag %u\n", dt.day, dt.month,
           dt.year, dt.hours, dt.minutes, dt.weekday);
    rc = DosGetInfoSeg(&gs, &ls);
    gi = MAKEPGINFOSEG(gs);
    li = MAKEPLINFOSEG(ls);
    printf("InfoSeg rc=%u Version %u.%u Shift %u PID %u Env %s\n", rc,
           gi->uchMajorVersion, gi->uchMinorVersion, gi->cHugeShift,
           li->pidCurrent, li->selEnvironment == env ? "gleich" : "anders");

    rc = DosAllocSeg(1000, &sel, 0);
    line("DosAllocSeg", rc);
    rc = DosReallocSeg(5000, sel);
    line("DosReallocSeg", rc);
    rc = DosSizeSeg(sel, &pos);
    printf("DosSizeSeg rc=%u %lu\n", rc, pos);
    line("DosFreeSeg", DosFreeSeg(sel));

    rc = DosQCurDisk(&drv, &map);
    printf("DosQCurDisk rc=%u Laufwerk %u Karte %s\n", rc, drv,
           (map & 4) ? "mit C" : "ohne C");
    n = sizeof(buf);
    rc = DosQCurDir(0, buf, &n);
    printf("DosQCurDir rc=%u [%s]\n", rc, buf);
    line("DosMkDir OS2TDIR", DosMkDir("OS2TDIR", 0));
    line("DosChDir OS2TDIR", DosChDir("OS2TDIR", 0));
    n = sizeof(buf);
    DosQCurDir(0, buf, &n);
    printf("jetzt [%s]\n", buf);
    rc = DosOpen("A.TXT", &h, &act, 0, 0, 0x12, 0x42, 0);
    printf("DosOpen neu rc=%u Aktion %u\n", rc, act);
    rc = DosWrite(h, "Hallo OS/2\r\n", 12, &n);
    printf("DosWrite rc=%u %u\n", rc, n);
    rc = DosChgFilePtr(h, -5, 1, &pos);
    printf("DosChgFilePtr rc=%u %lu\n", rc, pos);
    DosChgFilePtr(h, 0, 2, &pos);
    printf("Ende %lu\n", pos);
    DosQHandType(h, &v, &n);
    printf("DosQHandType Datei %u %04X\n", v, n);
    DosClose(h);
    rc = DosOpen("A.TXT", &h, &act, 0, 0, 0x01, 0x40, 0);
    printf("DosOpen da rc=%u Aktion %u\n", rc, act);
    rc = DosRead(h, buf, sizeof(buf), &n);
    buf[n] = 0;
    printf("DosRead rc=%u %u [%.10s]\n", rc, n, buf);
    DosClose(h);
    rc = DosOpen("FEHLT.TXT", &h, &act, 0, 0, 0x01, 0x40, 0);
    line("DosOpen fehlt", rc);
    rc = DosOpen("A.TXT", &h, &act, 0, 0, 0x10, 0x42, 0);
    line("DosOpen schon da", rc);
    rc = DosQPathInfo("A.TXT", 1, (PBYTE)&fs, sizeof(fs), 0);
    printf("DosQPathInfo rc=%u Groesse %lu Attr %02X\n", rc, fs.cbFile, fs.attrFile);
    line("DosMove A B", DosMove("A.TXT", "B.TXT", 0));
    hd = HDIR_CREATE;
    cnt = 1;
    rc = DosFindFirst("*.*", &hd, 0, &ff, sizeof(ff), &cnt, 0);
    printf("DosFindFirst rc=%u n=%u [%s] %lu\n", rc, cnt, ff.achName, ff.cbFile);
    cnt = 1;
    rc = DosFindNext(hd, &ff, sizeof(ff), &cnt);
    line("DosFindNext (Ende)", rc);
    DosFindClose(hd);
    line("DosDelete B", DosDelete("B.TXT", 0));
    DosChDir("..", 0);
    line("DosRmDir", DosRmDir("OS2TDIR", 0));
    hd = HDIR_SYSTEM;
    cnt = 4;
    rc = DosFindFirst("\\DOS\\SYSTEM\\*CALLS.DLL", &hd, 0, (PFILEFINDBUF)buf,
                      sizeof(buf), &cnt, 0);
    printf("DosFindFirst DLLs rc=%u n=%u:", rc, cnt);
    for (i = 0; i < cnt; i++)
        printf(" %s", ((PFILEFINDBUF)(buf + i * 36))->achName);
    printf("\n");

    cc.country = 0;
    cc.codepage = 0;
    rc = DosGetCtryInfo(sizeof(ci), &cc, &ci, &n);
    printf("DosGetCtryInfo rc=%u Land %u CP %u Datum %u [%s] [%s]\n", rc,
           ci.country, ci.codepage, ci.fsDateFmt, ci.szCurrency, ci.szDecimal);
    strcpy(buf, "abc\x84\x94\x81z");
    DosCaseMap(7, &cc, buf);
    printf("DosCaseMap [%s]\n", buf);

    rc = DosExecPgm(buf, sizeof(buf), 0, "CMD\0/C EXIT 7\0", 0, &res, "CMD.EXE");
    printf("DosExecPgm rc=%u Ende %u Wert %u\n", rc, res.codeTerminate, res.codeResult);

    vm.cb = sizeof(vm);
    VioGetMode(&vm, 0);
    printf("VioGetMode %ux%u Farben %u\n", vm.col, vm.row, vm.color);
    VioGetCurPos(&v, &n, 0);
    printf("VioGetCurPos %u,%u\n", v, n);
    VioWrtCharStrAtt("VIO ROT", 7, v, 40, "\x4F", 0);
    cell[0] = '*';
    cell[1] = 0x1E;
    VioWrtNCell(cell, 5, v, 50, 0);
    n = 4;
    VioReadCharStr(buf, &n, v, 40, 0);
    buf[4] = 0;
    printf("VioReadCharStr [%s]\n", buf);
    VioWrtTTY("VioWrtTTY\r\n", 11, 0);
    DosPutMessage(1, 12, "PutMessage\r\n");
    {
        PCHAR tab[2];
        tab[0] = "eins";
        tab[1] = "zwei";
        rc = DosInsMessage(tab, 2, "A %1 B %2 C", 11, buf, sizeof(buf), &n);
        buf[n] = 0;
        printf("DosInsMessage rc=%u [%s]\n", rc, buf);
    }
    if (argc > 1 && argv[1][1] == 'K') {
        KBDKEYINFO k;
        printf("Taste druecken ...\n");
        KbdCharIn(&k, 0, 0);
        printf("KbdCharIn %02X %02X Status %02X\n", k.chChar, k.chScan, k.fbStatus);
    }
    DosSleep(100);
    DosBeep(880, 50);
    printf("Ende\n");
    fflush(stdout);
    DosExit(1, 5);
    return 0;
}
