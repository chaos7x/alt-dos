/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Prueft Aussagen aus docs/FAPI-REFERENZ.md am laufenden System: Fehlerwerte,
 * Grenzen und einige der Beispiele. build.sh baut es nach
 * build/reftest.exe; laufen lassen in AT-DOS auf einem beschreibbaren
 * Laufwerk, dessen aktuelles Verzeichnis es fuer Zwischendateien nimmt.
 * Letzte Zeile "REFTEST: ... 0 Fehler". Braucht die Version des Quellbaums
 * oder ihr Gegenstueck fuer den 286 (6.7 -> 5.7, dort ohne die Threads).
 */
#define FAPI_LIB
#include <i86.h>
#include "../../apps/fapi.h"
#include "../../apps/fapios2.h"
#include "../../apps/util.h"

static unsigned fehler, zahl;
static char buf[600];
static int threads;                     /* 5.x hat keine                  */

static void hex(unsigned v)
{
    static char t[5];
    unsigned i;
    for (i = 0; i < 4; i++, v <<= 4)
        t[i] = "0123456789ABCDEF"[v >> 12];
    puts(t);
}
static void soll(const char *was, unsigned ist, unsigned s)
{
    zahl++;
    if (ist == s)
        return;
    fehler++;
    puts("FEHLER ");
    puts(was);
    puts(": ");
    hex(ist);
    puts(" statt ");
    hex(s);
    puts("\r\n");
}

static void dateien(void)
{
    static struct fapi_dirent e;
    static struct fapi_finfo fi;
    struct os2_filestatus fs;
    unsigned long pos;
    unsigned h, h2, n, r;

    h = DosCreate("REFTEST.TMP");
    soll("Create", FAPI_FAILED(h), 0);
    soll("Write", DosWrite(h, "0123456789", 10), 10);
    soll("Open: jemand schreibt", DosOpen("REFTEST.TMP"), FAPI_ERR_INUSE);
    soll("OpenRW: offen", DosOpenRW("REFTEST.TMP"), FAPI_ERR_INUSE);
    soll("Create: offen", DosCreate("REFTEST.TMP"), FAPI_ERR_INUSE);
    soll("Delete: offen", DosDelete("REFTEST.TMP"), FAPI_ERR_INUSE);
    fi.mask = 1;
    fi.attr = 1;
    soll("SetFInfo: offen", DosSetFInfo("REFTEST.TMP", &fi), FAPI_ERR_INUSE);
    pos = 2;
    soll("BufReset", DosBufReset(h), 0);
    soll("BufReset alle", DosBufReset(BUFR_ALL), 0);
    soll("BufReset Zaehler", DosBufReset(BUFR_COUNT), DosBufReset(BUFR_COUNT));
    soll("BufReset ohne Handle", DosBufReset(200), FAPI_ERROR);
    soll("Seek", DosSeek(h, &pos), 0);
    soll("Midi-Eingang nicht offen", FAPI_FAILED(AudMidiRead(buf, 1)), 1);
    soll("Handle aus Create liest", DosRead(h, buf, 3), 3);
    soll("Read Inhalt", buf[0], '2');
    pos = 99;
    DosSeek(h, &pos);
    soll("Seek hinter das Ende", (unsigned)pos, 10);
    soll("Read am Ende", DosRead(h, buf, 3), 0);
    h2 = DosDup(h);
    pos = 4;
    DosSeek(h2, &pos);
    soll("Dup: eigene Stelle", DosRead(h, buf, 3), 0);
    soll("Dup: liest", DosRead(h2, buf, 1), 1);
    DosClose(h2);
    soll("ChgFilePtr ab Ende", DosChgFilePtr(h, -3L, 2, &pos), 0);
    soll("ChgFilePtr Stelle", (unsigned)pos, 7);
    soll("ReadFar", DosReadFar(h, (void __far *)buf, 100, &n), 0);
    soll("ReadFar Byte", n, 3);
    pos = 4;
    soll("NewSize", DosNewSize(h, &pos), 0);
    soll("QFileInfo", DosQFileInfo(h, 1, &fs, sizeof(fs)), 0);
    soll("QFileInfo Groesse", (unsigned)fs.cbFile, 4);
    soll("QFileInfo Stufe", DosQFileInfo(h, 2, &fs, sizeof(fs)), 124);
    soll("QFileInfo Laenge", DosQFileInfo(h, 1, &fs, 4), 111);
    soll("QFileInfo Handle", DosQFileInfo(99, 1, &fs, sizeof(fs)), 6);
    soll("HandType Datei", DosQHandType(h), HT_FILE);
    soll("Zeiger ueber das Ende", DosRead(h, (char *)0xFFF0, 100), FAPI_ERROR);
    soll("Close", DosClose(h), 0);
    soll("Close doppelt", DosClose(h), FAPI_ERROR);

    h = DosOpen("REFTEST.TMP");
    h2 = DosOpen("REFTEST.TMP");
    soll("zwei Leser", FAPI_FAILED(h) || FAPI_FAILED(h2), 0);
    soll("OpenRW: gelesen", DosOpenRW("REFTEST.TMP"), FAPI_ERR_INUSE);
    soll("Write ohne Recht", DosWrite(h, "x", 1), FAPI_ERROR);
    DosClose(h);
    DosClose(h2);
    h = DosAppend("REFTEST.TMP");
    pos = 0;
    fapi_call(FAPI_SEEK, h, (unsigned)&pos, 1);
    soll("Append Stelle", (unsigned)pos, 4);
    DosClose(h);

    soll("SetFInfo", DosSetFInfo("REFTEST.TMP", &fi), 0);
    soll("OpenRW schreibgeschuetzt", DosOpenRW("REFTEST.TMP"), FAPI_ERR_DENIED);
    soll("Create schreibgeschuetzt", DosCreate("REFTEST.TMP"), FAPI_ERR_DENIED);
    soll("Delete schreibgeschuetzt", DosDelete("REFTEST.TMP"), FAPI_ERR_DENIED);
    fi.attr = 0;
    DosSetFInfo("REFTEST.TMP", &fi);
    soll("Open fehlt", DosOpen("GIBTS.NCH"), FAPI_ERROR);
    soll("Delete fehlt", DosDelete("GIBTS.NCH"), FAPI_ERROR);
    soll("Move fehlt", DosMove("GIBTS.NCH", "X.Y"), FAPI_ERROR);

    soll("MkDir", DosMkDir("REFTEST.DIR"), 0);
    soll("MkDir doppelt", DosMkDir("REFTEST.DIR"), FAPI_ERR_EXIST);
    soll("MkDir Geraet", DosMkDir("CON"), FAPI_ERR_DENIED);
    soll("Delete Verzeichnis", DosDelete("REFTEST.DIR"), FAPI_ERROR);
    soll("OpenRW Verzeichnis", DosOpenRW("REFTEST.DIR"), FAPI_ERROR);
    soll("Create Verzeichnis", DosCreate("REFTEST.DIR"), FAPI_ERR_DENIED);
    soll("Move in Verzeichnis", DosMove("REFTEST.TMP", "REFTEST.DIR\\A.TMP"), 0);
    soll("RmDir nicht leer", DosRmDir("REFTEST.DIR"), FAPI_ERR_DENIED);
    soll("Move in sich", DosMove("REFTEST.DIR", "REFTEST.DIR\\B"), FAPI_ERROR);
    h = DosCreate("REFTEST.TMP");
    DosClose(h);
    soll("Move Ziel da", DosMove("REFTEST.TMP", "REFTEST.DIR\\A.TMP"), FAPI_ERR_EXIST);
    DosDelete("REFTEST.TMP");
    for (r = n = 0; DosFindEntry(&e, n, "REFTEST.DIR") == 0; n++)
        if (match(e.name, "*.TMP"))
            r++;
    soll("FindEntry", r, 1);
    soll("FindEntry fehlt", DosFindEntry(&e, 0, "GIBTS.NCH"), FAPI_ERROR);
    soll("ChDir", DosChDir("REFTEST.DIR"), 0);
    soll("RmDir aktuell", DosRmDir("..\\REFTEST.DIR"), FAPI_ERR_INUSE);
    soll("ChDir zurueck", DosChDir(".."), 0);
    soll("ChDir fehlt", DosChDir("GIBTS.NCH"), FAPI_ERROR);
    DosDelete("REFTEST.DIR\\A.TMP");
    soll("RmDir", DosRmDir("REFTEST.DIR"), 0);
    soll("OpenDrive offen", FAPI_FAILED(DosOpenDrive(25, 0)), 1);

    h = DosOpen("NUL");
    soll("NUL Art", DosQHandType(h), HT_DEVICE);
    soll("NUL liest", DosRead(h, buf, 5), 0);
    soll("NUL schreibt", DosWrite(h, buf, 5), 5);
    DosClose(h);
}

static void umgebung(void)
{
    unsigned i, n;
    char *p;
    soll("SetEnv", DosSetEnv("REFTEST=abcdef"), 0);
    soll("GetEnv", DosGetEnv("reftest", buf, sizeof(buf)), 6);
    buf[4] = 'X';
    soll("GetEnv kurz", DosGetEnv("REFTEST", buf, 4), 6);
    soll("GetEnv gekuerzt mit Nullbyte", buf[2] == 'c' && buf[3] == 0 && buf[4] == 'X', 1);
    soll("ScanEnv", DosScanEnv("REFTEST", &p), 0);
    soll("ScanEnv fehlt", DosScanEnv("GIBTSNICHT", &p), 203);
    soll("SetEnv ohne =", DosSetEnv("REFTEST"), FAPI_ERROR);
    for (i = 0; !FAPI_FAILED(n = DosEnvEntry(i, buf, sizeof(buf))); i++)
        ;
    soll("EnvEntry Ende", n, FAPI_ERROR);
    soll("SetEnv loeschen", DosSetEnv("REFTEST="), 0);
    soll("GetEnv weg", DosGetEnv("REFTEST", buf, sizeof(buf)), FAPI_ERROR);
    for (i = 0; i < 590; i++)
        buf[i] = 'a';
    buf[0] = 'Q';
    buf[1] = '=';
    buf[240] = 0;
    for (i = 0; i < 6 && (n = DosSetEnv(buf)) == 0; i++)
        buf[0]++;
    soll("SetEnv voll", n, FAPI_ERR_FULL);
    buf[2] = 0;
    for (buf[0] = 'Q'; i--; buf[0]++)
        DosSetEnv(buf);
}

static unsigned stapel[512];
static unsigned long ram, fertig;
static volatile unsigned lief;
static void arbeit(void)
{
    struct fapi_sem s;
    s.sem = (unsigned long)(void __far *)&fertig;
    s.ms = 0;
    lief = 1;
    DosSemClear(&s);
    DosExitThread(0);
}

static unsigned np;                     /* Diener aus dem Beispiel        */
static void diener(void)
{
    static char b[32];
    unsigned n, i;
    if (DosConnectNmPipe(np) == 0 && (n = DosRead(np, b, sizeof(b))) < 32) {
        for (i = 0; i < n; i++)
            b[i] = up(b[i]);
        DosWrite(np, b, n);
        DosRead(np, b, 1);              /* bis der Kunde schliesst        */
    }
    DosExitThread(0);
}

static void ipc(void)
{
    struct fapi_npcall c;
    struct fapi_sem s, s2;
    static struct fapi_muxsem m;
    static struct fapi_thread t;
    static struct fapi_queue q;
    struct fapi_timer ti;
    struct fapi_nptrans tr;
    struct fapi_nppeek pk;
    static struct fapi_npstate nst;
    unsigned long ms = 0;
    unsigned h, h2, hh[2], sel, r, i;

    s.sem = (unsigned long)(void __far *)&ram;
    s.ms = 0;
    soll("RAM Request", DosSemRequest(&s), 0);
    soll("RAM belegt", DosSemRequest(&s), FAPI_ERR_TIMEOUT);
    soll("RAM Wait", DosSemWait(&s), FAPI_ERR_TIMEOUT);
    soll("RAM Clear", DosSemClear(&s), 0);
    soll("RAM frei", DosSemWait(&s), 0);
    s.ms = 0;
    soll("CreateSem", DosCreateSem(&s, "\\SEM\\REFTEST"), 0);
    s2.ms = 0;
    soll("CreateSem doppelt", DosCreateSem(&s2, "\\SEM\\REFTEST"), FAPI_ERR_EXIST);
    soll("CreateSem Name", DosCreateSem(&s2, "REFTEST"), FAPI_ERROR);
    soll("OpenSem fehlt", DosOpenSem(&s2, "\\SEM\\GIBTSNICHT"), FAPI_ERROR);
    soll("Sys Request", DosSemRequest(&s), 0);
    soll("Sys Request 2", DosSemRequest(&s), 0);
    soll("CloseSem gehoert mir", DosCloseSem(&s), FAPI_ERR_INUSE);
    DosSemClear(&s);
    soll("Sys noch belegt", DosSemWait(&s), FAPI_ERR_TIMEOUT);
    DosSemClear(&s);
    soll("Sys frei", DosSemWait(&s), 0);

    ti.ms = 50;
    ti.sem = s.sem;
    DosSemSet(&s);
    soll("TimerAsync", DosTimerAsync(&ti), 0);
    s.ms = 2000;
    soll("Timer kommt", DosSemWait(&s), 0);
    ti.sem = (unsigned long)(void __far *)&ram;
    soll("Timer RAM-Semaphore", FAPI_FAILED(DosTimerAsync(&ti)), 1);
    soll("CloseSem", DosCloseSem(&s), 0);

    if (threads) {
        s.sem = (unsigned long)(void __far *)&fertig;
        s.ms = 2000;
        DosSemSet(&s);
        t.ip = (unsigned)arbeit;
        t.sp = (unsigned)(stapel + 512);
        r = DosCreateThread(&t);
        soll("CreateThread", FAPI_FAILED(r), 0);
        soll("Thread meldet sich", DosSemWait(&s), 0);
        soll("Thread lief", lief, 1);
        DosSleep(50);
        soll("ThreadState beendet", DosThreadState(r), 0);
    } else
        soll("CreateThread auf 5.x", DosCreateThread(&t), FAPI_ERROR);
    soll("ThreadState selbst", DosThreadState(DosThreadSelf()), 1);
    soll("Suspend fremd", DosSuspendThread(95), FAPI_ERROR);
    m.n = 2;
    m.ms = 0;
    m.sem[0] = (unsigned long)(void __far *)&ram;
    m.sem[1] = (unsigned long)(void __far *)&fertig;
    ram = 1;
    soll("MuxSemWait", DosMuxSemWait(&m), 0);
    soll("MuxSemWait index", m.index, 1);
    ram = 0;

    sel = DosAllocShrSeg(4096, "\\SHAREMEM\\REFTEST");
    soll("AllocShrSeg", FAPI_FAILED(sel), 0);
    soll("AllocShrSeg doppelt", DosAllocShrSeg(16, "\\SHAREMEM\\REFTEST"), FAPI_ERR_EXIST);
    soll("GetShrSeg", FAPI_FAILED(DosGetShrSeg("\\SHAREMEM\\REFTEST")), 0);
    soll("GetShrSeg fehlt", DosGetShrSeg("\\SHAREMEM\\NICHTDA"), FAPI_ERROR);
    DosFreeSeg(sel);

    q.order = QUE_PRIORITY;
    soll("CreateQueue", DosCreateQueue(&q, "\\QUEUES\\REFTEST"), 0);
    soll("CreateQueue doppelt", DosCreateQueue(&q, "\\QUEUES\\REFTEST"), FAPI_ERR_EXIST);
    q.elem = 0;
    q.ms = 0;
    soll("ReadQueue leer", DosReadQueue(&q), FAPI_ERR_AGAIN);
    q.ms = 30;
    soll("ReadQueue Frist", DosReadQueue(&q), FAPI_ERR_TIMEOUT);
    for (i = 1; i < 4; i++) {
        q.request = i;
        q.prty = (unsigned char)i;
        soll("WriteQueue", DosWriteQueue(&q), 0);
    }
    soll("QueryQueue", DosQueryQueue(&q), 3);
    q.elem = 0;
    DosReadQueue(&q);
    soll("ReadQueue Prioritaet", q.request, 3);
    for (i = 2; (r = DosWriteQueue(&q)) == 0 && i < 100; i++)
        ;
    soll("Queue voll", r, FAPI_ERR_FULL);
    soll("Queue Plaetze", i, 64);
    DosPurgeQueue(&q);
    soll("PurgeQueue", DosQueryQueue(&q), 0);
    soll("CloseQueue", DosCloseQueue(&q), 0);

    soll("Pipe", DosPipe(hh), 0);
    soll("Pipe Art", DosQHandType(hh[0]), HT_PIPE);
    soll("Pipe schreiben", DosWrite(hh[1], "abc", 3), 3);
    soll("Pipe lesen", DosRead(hh[0], buf, 100), 3);
    soll("Pipe falsches Ende", DosRead(hh[1], buf, 1), FAPI_ERROR);
    DosClose(hh[1]);
    soll("Pipe Ende", DosRead(hh[0], buf, 1), 0);
    DosClose(hh[0]);

    h = DosMakeNmPipe("\\PIPE\\REFTEST", NP_MSG);
    soll("MakeNmPipe", FAPI_FAILED(h), 0);
    soll("Kunde: niemand lauscht", DosOpen("\\PIPE\\REFTEST"), FAPI_ERR_INUSE);
    soll("WaitNmPipe Frist 0", DosWaitNmPipe("\\PIPE\\REFTEST", &ms), FAPI_ERR_INUSE);
    ms = 30;
    soll("WaitNmPipe Frist", DosWaitNmPipe("\\PIPE\\REFTEST", &ms), FAPI_ERR_TIMEOUT);
    soll("WaitNmPipe fehlt", DosWaitNmPipe("\\PIPE\\NICHTDA", &ms), FAPI_ERROR);
    pk.buf = (unsigned)buf;
    pk.n = 10;
    soll("PeekNmPipe", DosPeekNmPipe(h, &pk), 0);
    soll("PeekNmPipe Zustand", pk.state, NPS_DISC);
    nst.mask = NPX_MODE;
    nst.mode = NPM_NOWAIT;
    nst.name = (unsigned)buf;
    soll("QNmPipeState", DosQNmPipeState(h, &nst), 0);
    soll("QNmPipeState Seite", nst.side, 0);
    soll("QNmPipeState Art", nst.flags, NP_MSG);
    soll("QNmPipeState Instanzen", nst.inst, 1);
    soll("QNmPipeState Name", buf[6] == 'R' && buf[12] == 'T' && !buf[13], 1);
    soll("ConnectNmPipe NOWAIT", DosConnectNmPipe(h), FAPI_ERR_AGAIN);
    nst.mode = 0;
    soll("QNmPipeState zurueck", DosQNmPipeState(h, &nst), 0);
    tr.wn = 1;
    tr.wbuf = tr.rbuf = (unsigned)buf;
    tr.rn = 1;
    h2 = DosTransactNmPipe(h, &tr);
    soll("Transact ohne Kunde", FAPI_FAILED(h2), 1);
    if (threads) {
        np = h;
        t.ip = (unsigned)diener;
        soll("Diener", FAPI_FAILED(DosCreateThread(&t)), 0);
        c.ms = 2000;
        c.t.wbuf = (unsigned)"frage";
        c.t.wn = 5;
        c.t.rbuf = (unsigned)buf;
        c.t.rn = 20;
        soll("CallNmPipe", DosCallNmPipe("\\PIPE\\REFTEST", &c), 0);
        soll("CallNmPipe Laenge", c.t.got, 5);
        soll("CallNmPipe Antwort", buf[0] == 'F' && buf[4] == 'E', 1);
        DosSleep(100);
    }
    DosClose(h);
}

static void rest(void)
{
    static struct fapi_fsinfo fi;
    static struct fapi_proc p;
    static struct fapi_label lb;
    struct fapi_comcfg cc;
    struct fapi_prty pr;
    unsigned short res[2], dt[2];
    unsigned long fr[2];
    unsigned sel, r, pid, i;
    unsigned char __far *f;

    soll("Version", DosGetVersion() & 0xFF, FAPI_VERSION & 0xFF);    /* 5.7 / 6.7 */
    sel = DosAllocSeg(0);
    soll("AllocSeg", FAPI_FAILED(sel), 0);
    f = MK_FP(sel, 0);
    soll("AllocSeg Nullen", f[0] | f[0xFFFF], 0);
    soll("FreeSeg", DosFreeSeg(sel), 0);
    soll("FreeSeg doppelt", DosFreeSeg(sel), FAPI_ERROR);
    soll("Exec fehlt", DosExecPgm("GIBTSNCH", EXEC_SYNC), EXEC_ERR_NOTFOUND);
    soll("Exec sync", DosExecPgm("C:\\CMD /C EXIT 7", EXEC_SYNC), 0);
    soll("QChildRC", DosQChildRC(), 7);
    r = DosCreate("RTENV.CMD");
    DosWrite(r, "@EXIT %reftest%\r\n", 17);
    DosClose(r);
    soll("Exec Umgebung", DosExecPgmEnv("C:\\CMD /C RTENV", EXEC_SYNC,
                                        "refTest=4\0"), 0);
    soll("Exec Umgebung RC", DosQChildRC() & 0xFF, 4);
    DosDelete("RTENV.CMD");
    r = DosExecPgm("C:\\CMD /C EXIT 5", EXEC_BG | EXEC_PID);
    soll("Exec PID", r & EXEC_PIDRET, EXEC_PIDRET);
    soll("CWait", DosCWait(0, DCWW_WAIT, res, &pid, r & ~EXEC_PIDRET), 0);
    soll("CWait rc", res[1], 5);
    soll("CWait PID", pid, r & ~EXEC_PIDRET);
    soll("CWait keins", DosCWait(0, DCWW_WAIT, res, &pid, 0), 128);
    soll("CWait falsch", DosCWait(0, DCWW_WAIT, res, &pid, 77), 303);
    for (i = 0; DosProc(PROC_INFO, i, &p) == 0; i++)
        if (p.flags & PROC_SELF) {
            soll("Proc Name", same(p.name, "REFTEST.EXE"), 1);
            soll("Proc Kill selbst", DosProc(PROC_KILL, i, 0), FAPI_ERR_DENIED);
        }
    soll("Proc Kill Ende", DosProc(PROC_KILL, i, 0), FAPI_ERROR);
    pr.id = 0xFFFF;
    soll("GetPrty", DosGetPrty(&pr) >> 8, PRTYC_REGULAR);
    soll("QFSInfo", DosQFSInfo(DosQCurDisk(), &fi), 0);
    soll("QFSInfo fehlt", DosQFSInfo(25, &fi), FAPI_ERROR);
    soll("FreeSpace", DosFreeSpaceKB(DosQCurDisk(), fr), 0);
    soll("Label", DosLabel(DosQCurDisk(), &lb, 0), 0);
    r = DosSelectDisk(0);               /* FAPI_ERROR: Rechner ohne A:    */
    soll("SelectDisk leer", r == FAPI_ERR_NOTREADY || r == FAPI_ERROR, 1);
    soll("SelectDisk fehlt", DosSelectDisk(25), FAPI_ERROR);
    soll("OpenDrive", FAPI_FAILED(r = DosOpenDrive(DosQCurDisk(), DRV_OPEN_READ)), 0);
    soll("OpenDrive lesen", DosRead(r, buf, 512), 512);
    soll("OpenDrive krumm", FAPI_FAILED(DosRead(r, buf, 100)) || !DosRead(r, buf, 100), 1);
    DosClose(r);
    soll("Eject Platte", DosEject(DosQCurDisk()), FAPI_ERR_DENIED);
    soll("Beep", DosBeep(20, 10), FAPI_ERROR);
    soll("SetDateTime", (dt[0] = dt[1] = 0xFFFF, DosSetDateTime(dt)), FAPI_ERROR);
    soll("SetCp", DosSetCp(1), FAPI_ERROR);
    soll("ShutdownHold", DosShutdownHold(), FAPI_ERROR);
    soll("ComCtl", DosComCtl(8, &cc, 0), FAPI_ERROR);
    soll("SetTitle lang", VioSetTitle("12345678901234567890123456789012345678901"), FAPI_ERROR);
    soll("WrtStr aussen", VioWrtStr(60, 0, "x"), FAPI_ERROR);
    soll("SetPlane Text", VioSetPlane(0), FAPI_ERROR);
    soll("PhysBuf Text", VioGetPhysBuf(), FAPI_ERROR);
    if (threads)                        /* 5.x kennt den Modus (ET4000 ...) */
        soll("SetGfx SVGA8", VioSetGfx(VIO_SVGA8), FAPI_ERROR);
    soll("SetLines", VioSetLines(33), FAPI_ERROR);
    soll("Random", DosRandom(buf, 100), 34);
    soll("LoadModule fehlt", DosLoadModule("NICHTDA", &sel), FAPI_ERROR);
    soll("GetModHandle", DosGetModHandle("NICHTDA"), 0);
    if (DosGetVersion() >= 0x0664) {    /* 6.10: auch FX, "X:\...\REFTEST.EXE" */
        soll("GetModName selbst", DosGetModName(0, buf), 0);
        for (i = 0; buf[i]; i++)
            ;
        soll("GetModName Pfad", buf[1] == ':' && buf[2] == '\\' && i > 11 &&
             buf[i - 11] == 'R' && buf[i - 5] == 'T' && buf[i - 4] == '.', 1);
        puts(buf);
        puts("\r\n");
    }
    soll("GetResource", DosGetResource(0, 1, 1), FAPI_ERROR);
    soll("ClipPut", DosClipPut(0, "Hallo", 5), 5);
    soll("ClipGet Laenge", DosClipGet(0, buf, 2), 5);
    soll("unbekannter Aufruf", fapi_call(0xF0, 0, 0, 0), FAPI_ERROR);
}

void main(void)
{
    threads = DosGetVersion() >= 0x0600;
    dateien();
    umgebung();
    ipc();
    rest();
    puts("REFTEST: ");
    put_num(zahl, 0, 0);
    puts(" Pruefungen, ");
    put_num(fehler, 0, 0);
    puts(" Fehler\r\n");
    DosExit(fehler ? 1 : 0);
}
