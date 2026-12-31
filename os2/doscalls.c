/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DOSCALLS.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md, Stufe 1): die
 * Dos*-Aufrufe von OS/2 1.x auf die FAPI von AT-DOS abgebildet.
 * Eigener Code nach der veroeffentlichten Schnittstelle von OS/2 1.x
 * (Ordinalzahlen und Argumente in os2/ordinals.txt); FamilyAPI von
 * osFree (BSD-3) diente als Landkarte, nichts davon ist uebernommen.
 *
 * Was hier fehlt, beantwortet ein Stummel aus tools/os2stubs.py mit
 * ERROR_INVALID_FUNCTION und einer Zeile auf der Fehlerausgabe.
 * Zeiger des Programms gehen per fx() mit DS = ihr Selektor an die FAPI;
 * Zwischenpuffer liegen statisch im Datensegment der DLL (MULTIPLEDATA:
 * je Prozess eins), nie auf dem Stapel (SS ist der des Programms).
 */
#include "os2dll.h"
#include "../include/fx.h"

const char os2_mod[] = "DOSCALLS";

/* 16 x 16 -> 32 Bit ohne Laufzeitbibliothek (mul dx) */
static unsigned long mul16(unsigned a, unsigned b);
#pragma aux mul16 = 0xF7 0xE2 __parm [__ax] [__dx] __value [__dx __ax];

static char path1[FAPI_PATHLEN], path2[FAPI_PATHLEN];
static struct fapi_dirent_s de;         /* Verzeichnis, stat_path          */

/* Zeichenkette des Programms in einen eigenen Puffer (fuer FAPI-Aufrufe
   mit zwei Zeigern oder zum Zerlegen) -> 0, 1 = zu lang */
static int getstr(char *d, const char __far *s, unsigned max)
{
    unsigned i;
    for (i = 0; i < max; i++)
        if ((d[i] = s[i]) == 0)
            return 0;
    d[max - 1] = 0;
    return 1;
}

/* Fehler eines Pfadaufrufs */
static USHORT perr(unsigned r)
{
    return r ? os2_err(r, ERROR_PATH_NOT_FOUND) : NO_ERROR;
}

/* ---- Prozess ---------------------------------------------------------- */

USHORT API DOSGETVERSION(PUSHORT v)
{
    *v = 0x0A1E;                        /* 10.30 = OS/2 1.3                */
    return NO_ERROR;
}

USHORT API DOSGETMACHINEMODE(PBYTE m)
{
    *m = 1;                             /* MODE_PROTECTED                  */
    return NO_ERROR;
}

/* Umgebungssegment wie OS/2 1.x: "NAME=WERT\0...\0\0", dahinter der
   Programmname "D:\PFAD\PROG.EXE\0" und die Befehlszeile
   "argv[0]\0Argumente\0\0" (argv[0] ebenfalls der volle Name). Das
   Programm startet mit AX = Selektor, BX = Offset der Befehlszeile (die
   Laufzeit von Watcom und Microsoft C liest beides); die Start-Routine
   (dosinit.asm) ruft das je Prozess einmal, vor dem Programm. Bis 6.7 legte
   der Kernel das Segment fuer jedes NE-Programm an. */
static unsigned env_sel;                /* 0 = kein Platz                 */
unsigned env_cmd;

unsigned os2_mkenv(void)
{
    unsigned s, n = 0, i, k, l;
    char __far *o;
    if (env_sel)
        return env_sel;
    s = F(NK_ALLOCSEG, FAPI_ENVSIZE + 2 * FAPI_PATHLEN + FAPI_ARGLEN + 8, 0, 0);
    if (!s || s >= NK_E_FIRST)
        return 0;
    o = (char __far *)MK_FP(s, 0);
    for (i = 0; n < FAPI_ENVSIZE - 1; i++) {
        l = fx(FAPI_ENVENTRY, s, i, n, FAPI_ENVSIZE - n);
        if (l >= NK_E_FIRST)
            break;
        n += l + 1;
    }
    if (n > FAPI_ENVSIZE)
        n = FAPI_ENVSIZE;
    if (!n)
        o[n++] = 0;
    o[n++] = 0;
    for (k = 0; k < 2; k++) {           /* Programm mit Pfad, dann als    */
        if (k)                          /* argv[0] noch einmal            */
            env_cmd = n;
        if (fx(NK_MODULE, s, MODULE_NAME, 0, n) >= NK_E_FIRST)
            o[n] = 0;
        while (o[n++])
            ;
    }
    fx(FAPI_GETARGS, s, n, 0, 0);
    for (i = n; o[i] == ' '; i++)       /* ohne Leerzeichen davor         */
        ;
    do
        o[n++] = o[i];
    while (o[i++]);
    o[n] = 0;
    env_sel = s;
    return s;
}

USHORT API DOSGETENV(PSEL env, PUSHORT cmd)
{
    if (!env_sel)
        return ERROR_INVALID_FUNCTION;
    *env = env_sel;
    *cmd = env_cmd;
    return NO_ERROR;
}

USHORT API DOSSCANENV(PSZ name, PSZ __far *val)
{
    unsigned i, k;
    char __far *e;
    if (!env_sel)
        return ERROR_ENVVAR_NOT_FOUND;
    e = (char __far *)MK_FP(env_sel, 0);
    for (i = 0; e[i]; ) {
        for (k = 0; name[k] && (e[i + k] | 0x20) == (name[k] | 0x20); k++)
            ;
        if (!name[k] && e[i + k] == '=') {
            *val = (PSZ)(e + i + k + 1);
            return NO_ERROR;
        }
        while (e[i])
            i++;
        i++;
    }
    return ERROR_ENVVAR_NOT_FOUND;
}

/* PID des Prozesses pid (Taskplatz + 1) -> PID des Aufrufers, 0 = keiner;
   FFFFh = gibt es nicht. Der Wert der Systemuhr (Takte) nach *now */
static USHORT parent_of(USHORT pid, ULONG __far *now)
{
    struct fapi_proc2 pi;
    if (!pid || FS(FAPI_PROC, PROC_INFO2, pid - 1, LOC(&pi)) || !pi.p.state)
        return 0xFFFF;
    if (now)
        *now = pi.now;
    return pi.p.parent == 0xFF ? 0 : pi.p.parent + 1;
}

USHORT API DOSGETPID(PUSHORT p)        /* PIDINFO: pid, tid, pidParent    */
{
    USHORT par;
    p[0] = os2_pid();
    p[1] = os2_tid();
    par = parent_of(p[0], 0);
    p[2] = par == 0xFFFF ? 0 : par;
    return NO_ERROR;
}

USHORT API DOSGETPPID(USHORT child, PUSHORT parent)
{
    USHORT par = parent_of(child, 0);
    if (par == 0xFFFF)
        return 303;                     /* ERROR_INVALID_PROCID            */
    *parent = par;
    return NO_ERROR;
}

/* ---- Programme starten ------------------------------------------------ */

static char cmdl[FAPI_ARGLEN + FAPI_PATHLEN + 2];
static SEL exseg;                       /* Befehlszeile + Umgebung (EXEC_ENV) */
static int stat_path(PSZ name);

/* Hat der Name Laufwerk oder Verzeichnis? */
static int has_dir(const char *s)
{
    for (; *s; s++)
        if (*s == '\\' || *s == '/' || *s == ':')
            return 1;
    return 0;
}

/* name in den Verzeichnissen von list ("A;B;...") suchen -> 1, Pfad in path2 */
static int find_in(PSZ list, const char *name)
{
    unsigned n, i;
    while (*list) {
        for (n = 0; *list && *list != ';'; list++)
            if (n < sizeof(path2) - 1)
                path2[n++] = *list;
        if (*list)
            list++;
        if (!n)
            continue;
        if (path2[n - 1] != '\\' && path2[n - 1] != '/' && path2[n - 1] != ':' &&
            n < sizeof(path2) - 1)
            path2[n++] = '\\';
        for (i = 0; name[i] && n < sizeof(path2) - 1; i++)
            path2[n++] = name[i];
        path2[n] = 0;
        if (!name[i] && stat_path((PSZ)path2) && !(de.attr & 0x10))
            return 1;
    }
    return 0;
}

/* Groesse eines Umgebungsblocks mit beiden Nullen, 0 = laenger als erlaubt */
static unsigned env_len(PSZ e)
{
    unsigned n = 0;
    if (!e[0])
        return 2;
    while (n < FAPI_ENVSIZE) {
        while (n < FAPI_ENVSIZE && e[n])
            n++;
        n++;
        if (n < FAPI_ENVSIZE && !e[n])
            return n + 1;
    }
    return 0;
}


/* DosExecPgm: Name + Argumente (zweite Zeichenkette in args) als
   Befehlszeile. Ein Name ohne Verzeichnis wird erst im aktuellen, dann
   ueber den PATH des Aufrufers gesucht. env = Umgebung des Kindes, 0 = die
   eigene. Argumente ueber 127 Zeichen kann AT-DOS nicht uebergeben:
   ERROR_BAD_LENGTH statt einer abgeschnittenen Zeile */
USHORT API DOSEXECPGM(PSZ fail, SHORT cbfail, USHORT flags, PSZ args,
                      PSZ env, PUSHORT res, PSZ name)
{
    unsigned n = 0, i, r, m, a, el = 0;
    PSZ pl;
    char __far *x;
    if (fail && cbfail > 0)
        fail[0] = 0;
    if (getstr(path1, name, sizeof(path1) - 4))
        return ERROR_FILENAME_EXCED_RANGE;
    if (env && FP_SEG(env)) {
        if (!(el = env_len(env)))
            return 10;                  /* ERROR_BAD_ENVIRONMENT           */
    }
    if (!has_dir(path1)) {
        for (i = a = 0; path1[i]; i++)
            if (path1[i] == '.')
                a = 1;
        if (!a) {
            path1[i++] = '.'; path1[i++] = 'E'; path1[i++] = 'X'; path1[i++] = 'E';
            path1[i] = 0;
        }
        if (!stat_path((PSZ)path1) && !DOSSCANENV("PATH", &pl) && find_in(pl, path1))
            getstr(path1, (PSZ)path2, sizeof(path1));
    }
    for (i = 0; path1[i] && path1[i] != ' '; i++)
        ;
    if (a = path1[i])                   /* Leerzeichen im Namen            */
        cmdl[n++] = '"';
    for (i = 0; path1[i] && n < sizeof(cmdl) - 3; i++)
        cmdl[n++] = path1[i];
    if (a)
        cmdl[n++] = '"';
    if (args) {
        for (i = 0; args[i]; i++)       /* Programmname ueberspringen      */
            ;
        i++;
        if (args[i] && args[i] != ' ')
            cmdl[n++] = ' ';
        for (a = 0; args[i] && n < sizeof(cmdl) - 1; i++, a++)
            cmdl[n++] = args[i];
        if (args[i] || a >= FAPI_ARGLEN)
            return 24;                  /* ERROR_BAD_LENGTH                */
    }
    cmdl[n++] = 0;
    m = flags == 0 ? EXEC_SYNC : flags == 4 ? EXEC_DETACH | EXEC_PID : EXEC_BG | EXEC_PID;
    if (el) {                           /* beides in ein Segment           */
        if (!exseg) {
            r = F(NK_ALLOCSEG, sizeof(cmdl) + FAPI_ENVSIZE, 0, 0);
            if (!r || r >= NK_E_FIRST)
                return ERROR_NOT_ENOUGH_MEMORY;
            exseg = r;
        }
        x = (char __far *)MK_FP(exseg, 0);
        for (i = 0; i < n; i++)
            x[i] = cmdl[i];
        x += sizeof(cmdl);
        for (i = 0; i + 1 < el; i++)
            x[i] = env[i];
        x[i] = 0;
        r = fx(NK_EXECPGM, exseg, 0, m | EXEC_ENV, sizeof(cmdl));
    } else
        r = F(NK_EXECPGM, OWN(cmdl), m, 0);
    if (r && !(r & EXEC_PIDRET)) {
        for (i = 0; fail && cbfail > 0 && i + 1 < (unsigned)cbfail && path1[i]; i++)
            fail[i] = path1[i];         /* Name, an dem es lag             */
        if (fail && cbfail > 0)
            fail[i] = 0;
        return r == EXEC_ERR_NOMEM ? ERROR_NOT_ENOUGH_MEMORY :
               r == EXEC_ERR_FORMAT ? 193 :         /* ERROR_BAD_EXE_FORMAT */
               r == EXEC_ERR_NOSLOT ? 89 :          /* ERROR_NO_PROC_SLOTS  */
               r == EXEC_ERR_ENV ? 10 : ERROR_FILE_NOT_FOUND;
    }
    if (m == EXEC_SYNC) {
        r = F(NK_QCHILDRC, 1, 0, 0);
        res[0] = (r & 0x100) ? 1 : 0;   /* TC_EXIT / TC_HARDERROR          */
        res[1] = r & 0xFF;
    } else {
        res[0] = r & ~EXEC_PIDRET;      /* PID des Kindes (DosCWait)       */
        res[1] = 0;
    }
    return NO_ERROR;
}

/* Bit 0 erst das aktuelle Verzeichnis, Bit 1 list nennt eine Umgebungs-
   variable mit der Liste (sonst ist es die Liste) */
USHORT API DOSSEARCHPATH(USHORT how, PSZ list, PSZ name, PBYTE buf, USHORT cb)
{
    unsigned n;
    if (getstr(path1, name, sizeof(path1)))
        return ERROR_FILENAME_EXCED_RANGE;
    if ((how & 1) && stat_path((PSZ)path1) && !(de.attr & 0x10) && !has_dir(path1)) {
        static char here[FAPI_CURDIRLEN];
        if (F(FAPI_QCURDIR, OWN(here), 0, 0) || !find_in((PSZ)here, path1))
            return ERROR_PATH_NOT_FOUND;
    } else {
        if ((how & 2) && DOSSCANENV(list, &list))
            return ERROR_ENVVAR_NOT_FOUND;
        if (!find_in(list, path1))
            return ERROR_FILE_NOT_FOUND;
    }
    n = os2_strlen(path2) + 1;
    if (n > cb)
        return ERROR_BUFFER_OVERFLOW;
    while (n--)
        buf[n] = path2[n];
    return NO_ERROR;
}

/* DosCWait: nur direkte Kinder (DCWA_PROCESS und DCWA_PROCESSTREE gleich),
   gestartet mit EXEC_ASYNC/EXEC_ASYNCRESULT/EXEC_BACKGROUND */
USHORT API DOSCWAIT(USHORT scope, USHORT wait, PUSHORT res, PUSHORT ppid,
                    USHORT pid)
{
    struct fapi_cwait cw;               /* wartet: nicht gemeinsam         */
    unsigned r;
    (void)scope;
    cw.pid = pid;
    r = FS(NK_CWAIT, LOC(&cw), wait ? CW_NOWAIT : 0, 0);
    if (r == NK_E_AGAIN)
        return 129;                     /* ERROR_CHILD_NOT_COMPLETE        */
    if (r == NK_E_INTR)
        return ERROR_INTERRUPT;
    if (r)
        return pid ? 303 : 128;         /* ERROR_INVALID_PROCID / _WAIT_NO_CHILDREN */
    res[0] = (cw.rcab & 0x100) ? 1 : 0;
    res[1] = cw.rcab & 0xFF;
    *ppid = cw.pid;
    return NO_ERROR;
}

USHORT API DOSERROR(USHORT f)          { (void)f; return NO_ERROR; }
USHORT API DOSSETMAXFH(USHORT n)       { (void)n; return NO_ERROR; }
USHORT API DOSSETVERIFY(USHORT f)      { (void)f; return NO_ERROR; }
/* FFFFh = alle Dateien des Programms, wie BUFR_ALL */
USHORT API DOSBUFRESET(USHORT h)
{
    unsigned r = F(NK_BUFRESET, h, 0, 0);
    return NK_FAILED(r) ? os2_err(r, ERROR_INVALID_HANDLE) : NO_ERROR;
}

USHORT API DOSQVERIFY(PUSHORT f)
{
    *f = 0;
    return NO_ERROR;
}

USHORT API DOSSETPRTY(USHORT scope, USHORT cls, SHORT delta, USHORT id)
{
    (void)scope; (void)cls; (void)delta; (void)id;
    return NO_ERROR;
}

USHORT API DOSGETPRTY(USHORT scope, PUSHORT prty, USHORT id)
{
    (void)scope; (void)id;
    *prty = 0x0200;                     /* PRTYC_REGULAR, Stufe 0          */
    return NO_ERROR;
}

/* ---- Zeit ------------------------------------------------------------- */

static unsigned short dt[2];            /* FAT-Datum, -Uhrzeit             */

/* Tage seit 1.1.1970 aus dem FAT-Datum */
static unsigned days1970(unsigned d)
{
    static const unsigned short mon[12] =
        { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    unsigned y = 1980 + (d >> 9), m = (d >> 5) & 15, t = d & 31, n;
    n = (y - 1970) * 365 + (y - 1969) / 4;      /* Schaltjahre davor       */
    if (m >= 1 && m <= 12)
        n += mon[m - 1];
    if (m > 2 && !(y & 3))
        n++;
    return n + t - 1;
}

USHORT API DOSGETDATETIME(PBYTE p)
{
    unsigned d, t;
    F(NK_GETDATETIME, OWN(dt), 0, 0);
    d = dt[0];
    t = dt[1];
    p[0] = (UCHAR)(t >> 11);            /* Stunden                         */
    p[1] = (UCHAR)((t >> 5) & 63);
    p[2] = (UCHAR)((t & 31) * 2);
    p[3] = 0;                           /* Hundertstel                     */
    p[4] = (UCHAR)(d & 31);
    p[5] = (UCHAR)((d >> 5) & 15);
    *(PUSHORT)(p + 6) = 1980 + (d >> 9);
    *(PUSHORT)(p + 8) = 0xFFFF;         /* Zeitzone unbekannt (-1)         */
    p[10] = (UCHAR)((days1970(d) + 4) % 7);     /* 1.1.1970 = Donnerstag */
    return NO_ERROR;
}

USHORT API DOSSETDATETIME(PBYTE p)
{
    dt[0] = ((*(PUSHORT)(p + 6) - 1980) << 9) | (p[5] << 5) | p[4];
    dt[1] = (p[0] << 11) | (p[1] << 5) | (p[2] >> 1);
    return F(NK_SETDATETIME, OWN(dt), 0, 0) ? ERROR_INVALID_PARAMETER : NO_ERROR;
}

USHORT API DOSSLEEP(ULONG ms)
{
    if (!ms)
        F(NK_YIELD, 0, 0, 0);
    while (ms) {
        unsigned n = ms > 30000 ? 30000 : (unsigned)ms;
        if (F(NK_SLEEP, n, 0, 0) == NK_E_INTR)
            return ERROR_INTERRUPT;
        ms -= n;
    }
    return NO_ERROR;
}

USHORT API DOSBEEP(USHORT hz, USHORT ms)
{
    if (hz < 37 || hz > 32767)
        return 395;                     /* ERROR_INVALID_FREQUENCY         */
    F(NKD_BEEP, hz, ms, 0);
    return NO_ERROR;
}

/* ---- Infosegmente ----------------------------------------------------- */

/* Globales und lokales Infosegment: je Prozess zwei eigene Segmente,
   bei jedem DosGetInfoSeg neu gefuellt (bei OS/2 laufen sie selbst mit
   - Programme, die die Uhr dort beobachten, sehen nur den Stand des
   letzten Aufrufs; docs/OS2-1X.md) */
static SEL gseg, lseg;

static void fill_info(void)
{
    unsigned char __far *g = (unsigned char __far *)MK_FP(gseg, 0);
    unsigned short __far *l = (unsigned short __far *)MK_FP(lseg, 0);
    unsigned d, t, i;
    unsigned long s, now = 0;
    USHORT par;
    F(NK_GETDATETIME, OWN(dt), 0, 0);
    d = dt[0];
    t = dt[1];
    for (i = 0; i < 64; i++)
        g[i] = 0;
    s = mul16(days1970(d), 43200U) << 1;        /* Sekunden seit 1970     */
    s += mul16(t >> 11, 3600) + ((t >> 5) & 63) * 60 + (t & 31) * 2;
    *(unsigned long __far *)g = s;
    l[0] = os2_pid();                   /* pidCurrent                      */
    par = parent_of(l[0], &now);
    l[1] = par == 0xFFFF ? 0 : par;
    *(unsigned long __far *)(g + 4) = (now << 3) + (now << 1);  /* ms seit dem Start */
    g[8] = (UCHAR)(t >> 11);
    g[9] = (UCHAR)((t >> 5) & 63);
    g[10] = (UCHAR)((t & 31) * 2);
    *(unsigned short __far *)(g + 12) = 0xFFFF;  /* Zeitzone              */
    *(unsigned short __far *)(g + 14) = 550;     /* Takt 55,0 ms (1/10 ms) */
    g[16] = (UCHAR)(d & 31);
    g[17] = (UCHAR)((d >> 5) & 15);
    *(unsigned short __far *)(g + 18) = 1980 + (d >> 9);
    g[20] = (UCHAR)((days1970(d) + 4) % 7);
    g[21] = 10;                         /* Version 10.30                   */
    g[22] = 30;
    g[24] = 0;                          /* sgCurrent                       */
    g[25] = 32;                         /* sgMax                           */
    g[26] = 3;                          /* cHugeShift (SEG_HUGE: Abstand 8) */
    g[27] = 1;                          /* nur Protected Mode              */
    *(unsigned short __far *)(g + 32) = 32;      /* Zeitscheibe min, max  */
    *(unsigned short __far *)(g + 34) = 32;
    *(unsigned short __far *)(g + 36) = F(FAPI_QCURDISK, 0, 0, 0) + 1;  /* Start-LW (Naeherung) */
    l[2] = 0x0200;                      /* Prioritaet                      */
    l[3] = os2_tid();                   /* tidCurrent                      */
    l[4] = 0;                           /* sgCurrent                       */
    l[5] = 0;                           /* rfProcStatus                    */
    l[6] = 1;                           /* fForeground                     */
    l[7] = 0;                           /* typeProcess: Vollbild           */
    l[8] = env_sel;
    l[9] = env_cmd;
}

USHORT API DOSGETINFOSEG(PSEL g, PSEL l)
{
    if (!gseg) {
        gseg = F(NK_ALLOCSEG, 64, 0, 0);
        lseg = F(NK_ALLOCSEG, 32, 0, 0);
        if (gseg >= NK_E_FIRST || lseg >= NK_E_FIRST) {
            gseg = lseg = 0;
            return ERROR_NOT_ENOUGH_MEMORY;
        }
    }
    fill_info();
    *g = gseg;
    *l = lseg;
    return NO_ERROR;
}

static struct fapi_segdesc sd;

/* ---- Speicher --------------------------------------------------------- */

USHORT API DOSALLOCSEG(USHORT size, PSEL sel, USHORT flags)
{
    unsigned s = F(NK_ALLOCSEG, size, 0, 0);
    (void)flags;
    if (s >= NK_E_FIRST)
        return ERROR_NOT_ENOUGH_MEMORY;
    *sel = s;
    return NO_ERROR;
}

USHORT API DOSREALLOCSEG(USHORT size, SEL sel)
{
    return F(NK_SEGCTL, SEG_REALLOC, sel, size) ? ERROR_NOT_ENOUGH_MEMORY : NO_ERROR;
}

/* DosFreeSeg steht in dosinit.asm (DS des Rufers kann das Segment sein) */

USHORT API DOSALLOCHUGE(USHORT nseg, USHORT part, PSEL sel, USHORT maxseg,
                        USHORT flags)
{
    unsigned n = (nseg << 8) + (part >> 8) + ((part & 255) != 0), s;
    (void)maxseg; (void)flags;
    if (!part && !nseg)
        return ERROR_INVALID_PARAMETER;
    if (!part)
        n = nseg << 8;
    if (nseg > 255)
        return ERROR_NOT_ENOUGH_MEMORY;
    s = nseg ? F(NK_SEGCTL, SEG_HUGE, n, 0) :
               F(NK_ALLOCSEG, part, 0, 0);      /* kann noch wachsen     */
    if (!s || s >= NK_E_FIRST)
        return ERROR_NOT_ENOUGH_MEMORY;
    *sel = s;
    return NO_ERROR;
}

/* Der Kernel legt grosse Bloecke am Stueck an: bis 64 KB aendert sich die
   Groesse wie bei DosReallocSeg, darueber geht nur kleiner (der Speicher
   bleibt belegt) */
USHORT API DOSREALLOCHUGE(USHORT nseg, USHORT part, SEL sel)
{
    unsigned long have, want = ((unsigned long)nseg << 16) + part;
    if (!want || F(NK_SEGCTL, SEG_GETDESC, sel, OWN(&sd)))
        return ERROR_INVALID_PARAMETER;
    have = sd.limit + 1;
    if (want <= have && (nseg || have > 0x10000UL))
        return NO_ERROR;
    if (want > 0x10000UL || have > 0x10000UL)
        return ERROR_NOT_ENOUGH_MEMORY;
    return F(NK_SEGCTL, SEG_REALLOC, sel, (unsigned)want) ?
           ERROR_NOT_ENOUGH_MEMORY : NO_ERROR;
}

USHORT API DOSGETHUGESHIFT(PUSHORT sh)
{
    *sh = 3;                            /* Abstand 8 wie SEG_HUGE          */
    return NO_ERROR;
}

USHORT API DOSCREATECSALIAS(SEL ds, PSEL cs)
{
    unsigned s = F(NK_SEGCTL, SEG_ALIAS, ds, 1);
    if (!s || s >= NK_E_FIRST)
        return ERROR_INVALID_SEGMENT_NUMBER;
    *cs = s;
    return NO_ERROR;
}


USHORT API DOSSIZESEG(SEL sel, PULONG size)
{
    if (F(NK_SEGCTL, SEG_GETDESC, sel, OWN(&sd)))
        return ERROR_INVALID_SEGMENT_NUMBER;
    *size = sd.limit + 1;
    return NO_ERROR;
}

USHORT API DOSLOCKSEG(SEL s)   { (void)s; return NO_ERROR; }
USHORT API DOSUNLOCKSEG(SEL s) { (void)s; return NO_ERROR; }

static struct fapi_meminfo mi;

USHORT API DOSMEMAVAIL(PULONG n)
{
    F(FAPI_MEMINFO, OWN(&mi), sizeof(mi), 0);
    *n = mi.free_kb32 << 10;
    return NO_ERROR;
}

/* ---- Dateien ---------------------------------------------------------- */

/* DosOpen: Aktion (fsOpenFlags) Bit 0-3 wenn vorhanden 0 Fehler,
   1 oeffnen, 2 ersetzen; Bit 4-7 wenn nicht vorhanden 0 Fehler,
   1 anlegen. Modus Bit 0-2 Zugriff (0 lesen, 1 schreiben, 2 beides),
   Bit 4-6 Freigabe wie OPEN_DENY*. pact: 1 da, 2 angelegt, 3 ersetzt */

/* Art eines Handles, damit DosRead/DosWrite nur bei Named Pipes den
   Zustand nachfragen: 0 unbekannt, 1 anderes, 2 Named Pipe. Dazu der Modus
   von DosOpen fuer DosQFHandState */
#define NHK 64
static unsigned char hk[NHK];
static unsigned short hmode[NHK];
static UCHAR hdrv[NHK];                /* Laufwerk + 1 (OPEN_FLAGS_DASD)   */
static unsigned long over[NHK];         /* Zeiger hinter dem Dateiende     */

/* DosDupHandle: die FAPI gibt der Kopie eine eigene Stelle in der Datei, bei
   OS/2 teilen sich beide eine. grp = Gruppe (0 keine), glast = wer in ihr
   zuletzt las, schrieb oder sprang; ein anderer holt sich erst dessen Stelle */
static UCHAR grp[NHK], glast[NHK];

static void share(USHORT h)
{
    unsigned g, l;
    unsigned long z = 0;
    if (h >= NHK || !(g = grp[h]) || (l = glast[g - 1]) == h)
        return;
    if (!FS(NK_SEEK, l, LOC(&z), 1)) {
        FS(NK_SEEK, h, LOC(&z), 0);
        over[h] = over[l];
    }
    glast[g - 1] = (UCHAR)h;
}

/* Handle h faellt weg: die Stelle an ein anderes seiner Gruppe */
static void unshare(USHORT h)
{
    unsigned i;
    if (h >= NHK || !grp[h])
        return;
    if (glast[grp[h] - 1] == h)
        for (i = 0; i < NHK; i++)
            if (i != h && grp[i] == grp[h]) {
                share(i);
                break;
            }
    grp[h] = 0;
}

/* neu ist eine Kopie von h (h hat die gueltige Stelle) */
static void joined(USHORT h, USHORT neu)
{
    unsigned g, i;
    if (h >= NHK || neu >= NHK)
        return;
    hdrv[neu] = hdrv[h];
    over[neu] = over[h];
    com_dup(h, neu);
    if (!grp[h]) {
        if (F(NK_QHANDTYPE, h, 0, 0) != HT_FILE)
            return;
        for (g = 1; g < NHK; g++) {
            for (i = 0; i < NHK && grp[i] != g; i++)
                ;
            if (i == NHK)
                break;
        }
        grp[h] = (UCHAR)g;
        glast[g - 1] = (UCHAR)h;
    }
    grp[neu] = grp[h];
}

static int is_np(USHORT h)
{
    unsigned k = h < NHK ? hk[h] : 0;
    struct fapi_npstate np;
    if (!k) {
        k = F(NK_QHANDTYPE, h, 0, 0) == HT_PIPE && !os2_npstat(h, &np) ? 2 : 1;
        if (h < NHK)
            hk[h] = (UCHAR)k;
    }
    return k == 2;
}

/* Neues Handle; Kinder erben es, wenn OPEN_FLAGS_NOINHERIT fehlt */
void hnew(USHORT h, unsigned mode)
{
    if (h > 2)
        F(NK_DUP, h, mode & 0x80 ? DUP_NOINHERIT : DUP_INHERIT, 0);
    if (h < NHK) {
        hk[h] = 0;
        hmode[h] = mode;
        hdrv[h] = 0;
        over[h] = 0;
        grp[h] = 0;
    }
}

static int pipe_name(PSZ s)
{
    static const char p[] = "\\PIPE\\";
    unsigned i;
    for (i = 0; i < 6; i++)
        if ((s[i] == '/' ? '\\' : s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]) != p[i])
            return 0;
    return 1;
}

/* Kunde einer Named Pipe: liest wie bei OS/2 erst einmal Bytes */
static USHORT open_np(PSZ name, PUSHORT ph, PUSHORT pact, USHORT omode)
{
    unsigned h = fx(NK_OPEN, FP_SEG(name), FP_OFF(name), OPEN_RW, 0), acc = omode & 7;
    struct fapi_npstate np;
    if (h == NK_E_INUSE)
        return ERROR_PIPE_BUSY;
    if (h >= NK_E_FIRST)
        return os2_err(h, ERROR_FILE_NOT_FOUND);
    os2_npstat(h, &np);
    if ((acc != 1 && (np.flags & NP_INBOUND)) ||
        (acc && (np.flags & NP_OUTBOUND))) {
        F(NK_CLOSE, h, 0, 0);
        return ERROR_ACCESS_DENIED;
    }
    np.mask = NPX_MODE;
    np.mode = NPM_BYTES;
    os2_npset(h, &np);
    hnew(h, omode);
    *ph = h;
    *pact = 1;
    return NO_ERROR;
}

/* Zeichengeraete von OS/2, die es als Datei nicht gibt: MOUSE$ (Programmer's
   WorkBench sieht so nach, ob eine Maus da ist, und nimmt dann Mou*) und
   POINTER$ auf NUL, KBD$ und SCREEN$ auf CON -> Name oder 0 */
static const char *dev_name(PSZ n)
{
    static const char *const t[] = { "MOUSE$", "NUL", "POINTER$", "NUL",
                                     "KBD$", "CON", "SCREEN$", "CON" };
    static const char pre[] = "\\DEV\\";
    unsigned i, k;
    for (k = 0; pre[k] && (n[k] == pre[k] || (n[k] & 0xDF) == pre[k]); k++)
        ;
    if (pre[k])
        k = 0;
    for (i = 0; i < 8; i += 2) {
        const char *q = t[i];
        PSZ m = n + k;
        while (*q && (*m == *q || (*m & 0xDF) == *q))
            m++, q++;
        if (!*q && !*m)
            return t[i + 1];
    }
    return 0;
}

USHORT API DOSOPEN(PSZ name, PUSHORT ph, PUSHORT pact, ULONG size,
                   USHORT attr, USHORT oflag, USHORT omode, ULONG rsv)
{
    unsigned share = omode & OPEN_SHARE_MASK, h, act;
    unsigned s = FP_SEG(name), o = FP_OFF(name);
    const char *dev = dev_name(name);
    (void)rsv;
    if (dev) {
        s = my_ds();
        o = OWN(dev);
        oflag = 1;
    }
    if (omode & 0x8000) {               /* DASD: Laufwerk als Ganzes       */
        act = (name[0] | 0x20) - 'a';
        if (name[1] != ':' || name[2] || act > 25)
            return ERROR_OPEN_FAILED;
        h = F(NK_OPENDRIVE, act, share == OPEN_DENYALL && (omode & 7) ?
              DRV_OPEN_LOCK : DRV_OPEN_READ, 0);
        if (h >= NK_E_FIRST)
            return os2_err(h, ERROR_INVALID_DRIVE);
        hnew(h, omode);
        if (h < NHK)
            hdrv[h] = (UCHAR)(act + 1);
        *ph = h;
        *pact = 1;
        return NO_ERROR;
    }
    if (pipe_name(name))
        return open_np(name, ph, pact, omode);
    h = fx(NK_OPEN, s, o, ((omode & 7) ? OPEN_RW : OPEN_READ) | share, 0);
    if (h < NK_E_FIRST) {
        switch (oflag & 15) {
        case 1:
            hnew(h, omode);
            com_note(h, name);
            *ph = h;
            *pact = 1;
            return NO_ERROR;
        case 2:
            F(NK_CLOSE, h, 0, 0);
            act = 3;
            break;
        default:
            F(NK_CLOSE, h, 0, 0);
            return ERROR_OPEN_FAILED;
        }
    } else if (h != NK_ERROR) {
        return os2_err(h, ERROR_OPEN_FAILED);
    } else if (!(oflag & 0xF0)) {
        return ERROR_OPEN_FAILED;
    } else {
        act = 2;
    }
    h = fx(NK_CREATE, s, o, share, 0);
    if (h >= NK_E_FIRST)
        return os2_err(h, ERROR_PATH_NOT_FOUND);
    if (size && (s = FS(NK_NEWSIZE, h, LOC(&size), 0)) != 0) {
        F(NK_CLOSE, h, 0, 0);           /* kein Platz: nichts bleibt da    */
        fx(NK_DELETE, FP_SEG(name), FP_OFF(name), 0, 0);
        return os2_err(s, ERROR_DISK_FULL);
    }
    if (attr & 0x27) {                  /* gilt ab dem Schliessen          */
        struct fapi_fhinfo a;
        a.mask = 1;
        a.attr = attr & 0x27 | 0x20;
        FS(NK_FHINFO, h, LOC(&a), 1);
    }
    hnew(h, omode);
    *ph = h;
    *pact = act;
    return NO_ERROR;
}

static struct fapi_finfo fi;
static struct fapi_fsinfo fsi;

USHORT API DOSCLOSE(USHORT h)
{
    unshare(h);
    hnew(h, 0);
    com_note(h, 0);
    h = F(NK_CLOSE, h, 0, 0);
    return h ? os2_err(h, ERROR_INVALID_HANDLE) : NO_ERROR;
}

/* Zeiger hinter dem Dateiende: die FAPI haelt am Ende an, OS/2 erlaubt es
   und verlaengert die Datei erst beim Schreiben (LH16 laesst so Platz fuer
   den Kopf). over = gewuenschte Stelle, 0 = keine. Inzwischen kann die Datei
   gewachsen sein (DosNewSize, anderes Handle): erst noch einmal hin, nur
   was fehlt, kommt dazu -> 0 steht dort, 1 noch dahinter, 2 kein Platz */

static int over_go(USHORT h, int fill)
{
    unsigned long want, fpos;
    if (h >= NHK || !(want = over[h]))
        return 0;
    fpos = want;
    if (FS(NK_SEEK, h, LOC(&fpos), 0))
        return 0;
    if (fpos < want) {
        if (!fill)
            return 1;
        fpos = want;
        if (FS(NK_NEWSIZE, h, LOC(&fpos), 0) || FS(NK_SEEK, h, LOC(&fpos), 0))
            return 2;
    }
    over[h] = 0;
    return 0;
}

/* Lesen/Schreiben in Stuecken bis 7FFFh (FAPI-Grenze) */
USHORT API DOSREAD(USHORT h, PVOID buf, USHORT cb, PUSHORT got)
{
    unsigned s = FP_SEG(buf), o = FP_OFF(buf), n = 0, r, k, sig = os2_nsig;
    struct fapi_npstate np;
    share(h);
    if (over_go(h, 0)) {
        *got = 0;
        return NO_ERROR;
    }
    if ((r = com_read(h, buf, cb, got, &os2_nsig)) != 0xFFFF)
        return r;
    while (n < cb) {
        k = cb - n > 0x7FFF ? 0x7FFF : cb - n;
        r = fx(NK_READ, s, h, o + n, k);
        if (r >= NK_E_FIRST) {
            if (n)
                break;
            *got = 0;
            return is_np(h) ? os2_nperr(h, r) : os2_err(r, ERROR_INVALID_HANDLE);
        }
        n += r;
        if (r < k)
            break;
    }
    *got = n;
    if (!n && cb && *(volatile unsigned *)&os2_nsig != sig)
        return 95;                      /* ERROR_INTERRUPT: Strg+C mitten im
                                           Lesen, kein Dateiende            */
    if (n && n == cb && is_np(h) && !os2_npstat(h, &np) && np.rest &&
        !(np.mode & NPM_BYTES))
        return ERROR_MORE_DATA;         /* Nachricht laenger als cb        */
    return NO_ERROR;
}

USHORT API DOSWRITE(USHORT h, PVOID buf, USHORT cb, PUSHORT put)
{
    unsigned s = FP_SEG(buf), o = FP_OFF(buf), n = 0, r, k;
    share(h);
    if (cb && over_go(h, 1)) {
        *put = 0;
        return 112;                     /* ERROR_DISK_FULL                 */
    }
    while (n < cb) {
        k = cb - n > 0x7FFF ? 0x7FFF : cb - n;
        r = fx(NK_WRITE, s, h, o + n, k);
        if (r >= NK_E_FIRST) {
            *put = n;
            return n ? NO_ERROR : is_np(h) ? os2_nperr(h, r) :
                   os2_err(r, ERROR_INVALID_HANDLE);
        }
        n += r;
        if (r < k)
            break;
    }
    *put = n;
    return NO_ERROR;
}

/* Zeiger auf dem Stapel: in gemeinsamen Daten bekam ein zweiter Thread die
   Stelle der anderen Datei (tests/os2/os2race.c, 29.12.2026) */
USHORT API DOSCHGFILEPTR(USHORT h, LONG dist, USHORT how, PULONG np)
{
    unsigned long fpos;
    if (how > 2)
        return 1;                       /* ERROR_INVALID_FUNCTION          */
    share(h);
    if (how == 1 && h < NHK && over[h]) {
        dist += over[h];
        how = 0;
    } else if (how && dist > 0) {       /* kann hinter das Ende gehen      */
        fpos = 0;
        if (FS(NK_SEEK, h, LOC(&fpos), how))
            return 132;
        dist += fpos;
        how = 0;
    }
    if (!how && dist < 0)
        return 131;                     /* ERROR_NEGATIVE_SEEK             */
    fpos = dist;
    if (FS(NK_SEEK, h, LOC(&fpos), how))
        return 132;                     /* ERROR_SEEK_ON_DEVICE            */
    if (h < NHK) {
        over[h] = 0;
        if (!how && fpos < (ULONG)dist)
            fpos = over[h] = dist;
    }
    if (np)
        *np = fpos;
    return NO_ERROR;
}

USHORT API DOSNEWSIZE(USHORT h, ULONG size)
{
    unsigned r;
    r = FS(NK_NEWSIZE, h, LOC(&size), 0);
    return r ? os2_err(r, ERROR_ACCESS_DENIED) : NO_ERROR;
}

USHORT API DOSDUPHANDLE(USHORT h, PUSHORT nh)
{
    unsigned r;
    share(h);
    if (*nh == 0xFFFF) {
        r = F(NK_DUP, h, 0, 0);
        if (r >= NK_E_FIRST)
            return ERROR_TOO_MANY_OPEN_FILES;
        hnew(r, h < NHK ? hmode[h] : 0);
        joined(h, r);
        *nh = r;
        return NO_ERROR;
    }
    if (*nh > 2)                        /* FAPI legt nur 0-2 um            */
        return ERROR_INVALID_HANDLE;
    if (*nh == h)
        return NO_ERROR;
    unshare(*nh);
    if (F(NK_DUP2, h, *nh, 0))
        return ERROR_INVALID_HANDLE;
    hnew(*nh, h < NHK ? hmode[h] : 0);
    joined(h, *nh);                     /* derselbe Eintrag der FAPI       */
    return NO_ERROR;
}

/* Art: 0 Datei, 1 Geraet, 2 Pipe; Geraeteattribut wie OS/2 (Konsole
   8083h: Zeichengeraet, Standardein- und -ausgabe) */
USHORT API DOSQHANDTYPE(USHORT h, PUSHORT type, PUSHORT attr)
{
    unsigned r = F(NK_QHANDTYPE, h, 0, 0);
    switch (r) {
    case HT_FILE:    *type = 0; *attr = 0; break;
    case HT_PIPE:    *type = 2; *attr = 0; break;
    case HT_CONSOLE: *type = 1; *attr = 0x8083; break;
    case HT_DEVICE:  *type = 1; *attr = 0x8080; break;
    case HT_DRIVE:   *type = 0; *attr = 0; break;
    default:         return ERROR_INVALID_HANDLE;
    }
    return NO_ERROR;
}

/* Vererbung (Bit 7), Fehler als Code (13) und Durchschreiben (14) merkt
   sich die Schicht nur */
USHORT API DOSQFHANDSTATE(USHORT h, PUSHORT mode)
{
    if (F(NK_QHANDTYPE, h, 0, 0) >= NK_E_FIRST)
        return ERROR_INVALID_HANDLE;
    *mode = h < 3 ? 0x42 : h < NHK ? hmode[h] : 0;
    return NO_ERROR;
}

USHORT API DOSSETFHANDSTATE(USHORT h, USHORT mode)
{
    if (F(NK_QHANDTYPE, h, 0, 0) >= NK_E_FIRST)
        return ERROR_INVALID_HANDLE;
    if (h < NHK)
        hmode[h] = (hmode[h] & 0x7F) | (mode & 0xE080);
    if (h > 2)
        F(NK_DUP, h, mode & 0x80 ? DUP_NOINHERIT : DUP_INHERIT, 0);
    return NO_ERROR;
}

USHORT API DOSDELETE(PSZ name, ULONG rsv)
{
    (void)rsv;
    return perr(fx(NK_DELETE, FP_SEG(name), FP_OFF(name), 0, 0));
}

USHORT API DOSMKDIR(PSZ name, ULONG rsv)
{
    (void)rsv;
    return perr(fx(NK_MKDIR, FP_SEG(name), FP_OFF(name), 0, 0));
}

USHORT API DOSRMDIR(PSZ name, ULONG rsv)
{
    (void)rsv;
    return perr(fx(NK_RMDIR, FP_SEG(name), FP_OFF(name), 0, 0));
}

USHORT API DOSCHDIR(PSZ name, ULONG rsv)
{
    (void)rsv;
    return perr(fx(FAPI_CHDIR, FP_SEG(name), FP_OFF(name), 0, 0));
}

USHORT API DOSMOVE(PSZ from, PSZ to, ULONG rsv)
{
    (void)rsv;
    if (getstr(path1, from, sizeof(path1)) || getstr(path2, to, sizeof(path2)))
        return 206;                     /* ERROR_FILENAME_EXCED_RANGE      */
    return perr(F(NK_MOVE, OWN(path1), OWN(path2), 0));
}

USHORT API DOSSELECTDISK(USHORT d)
{
    return d && !F(FAPI_SELECTDISK, d - 1, 0, 0) ? NO_ERROR : ERROR_INVALID_DRIVE;
}

static char cwd[FAPI_CURDIRLEN];

USHORT API DOSQCURDISK(PUSHORT d, PULONG map)
{
    unsigned i;
    unsigned long m = 0;
    *d = F(FAPI_QCURDISK, 0, 0, 0) + 1;
    for (i = 0; i < 26; i++)            /* Laufwerk da = Verzeichnis lesbar */
        if (!F(FAPI_QCURDIR, OWN(cwd), i + 1, 0))
            m |= 1UL << i;
    *map = m;
    return NO_ERROR;
}

/* Verzeichnis ohne "X:\" wie bei OS/2 */
USHORT API DOSQCURDIR(USHORT d, PBYTE buf, PUSHORT cb)
{
    unsigned n, i;
    if (F(FAPI_QCURDIR, OWN(cwd), d, 0))
        return ERROR_INVALID_DRIVE;
    n = os2_strlen(cwd + 3);
    if (*cb < n + 1) {
        *cb = n + 1;
        return ERROR_BUFFER_OVERFLOW;
    }
    for (i = 0; i <= n; i++)
        buf[i] = cwd[3 + i];
    return NO_ERROR;
}

/* ---- Verzeichnisse durchsuchen ---------------------------------------- */

/* FILEFINDBUF (36 Byte): Datum/Zeit Anlage, Zugriff, Schreiben;
   Groesse, belegt; Attribut; Namenslaenge; Name[13] */
#define NFIND 4
static struct find {
    unsigned char used, attr;
    unsigned char ea;                   /* Stufe 2: 4 Byte EA-Groesse (0)  */
    unsigned next;                      /* naechste Nummer fuer FINDENTRY  */
    unsigned pat;                       /* Muster: Stelle in dir           */
    char dir[FAPI_PATHLEN + 1];         /* "" = aktuelles, dahinter das
                                           Muster                          */
} fs[NFIND];

static unsigned char up(unsigned char c)
{
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}

/* Muster mit * und ? (Gross/klein egal); "*.*" passt auch ohne Punkt */
static int match(const char *p, const char *n)
{
    while (*p) {
        if (*p == '*') {
            p++;
            if (!*p)
                return 1;
            for (; *n; n++)
                if (match(p, n))
                    return 1;
            return !*n && match(p, n) ? 1 : 0;
        }
        if (!*n) {                      /* "X.*" / "X.?" passt auf "X"     */
            if (*p == '.')
                p++;
            while (*p == '*' || *p == '?')
                p++;
            return !*p;
        }
        if (*p != '?' && up(*p) != up(*n))
            return 0;
        p++;
        n++;
    }
    return !*n;
}

static int find_one(struct find *f, PBYTE buf)
{
    const char *nm;
    unsigned i, a;
    for (;;) {
        if (F(NK_FINDENTRY, OWN(&de), f->next | FIND_SNAME | FIND_LNAME,
              f->dir[0] ? OWN(f->dir) : 0))
            return 0;
        f->next++;
        nm = de.sname[0] ? de.sname : de.name;
        if (nm[0] == '.' && (!nm[1] || (nm[1] == '.' && !nm[2])) && !(f->attr & 0x10))
            continue;
        a = de.attr & 0x3F;
        if ((a & 0x16) & ~f->attr)      /* versteckt/System/Verz. nur auf Wunsch */
            continue;
        if (!match(f->dir + f->pat, nm) && !match(f->dir + f->pat, de.name))
            continue;
        for (i = 0; i < 12; i++)
            buf[i] = 0;
        *(PUSHORT)(buf + 8) = de.date;
        *(PUSHORT)(buf + 10) = de.time;
        *(PULONG)(buf + 12) = de.size;
        *(PULONG)(buf + 16) = (de.size + 511) & ~511UL;
        *(PUSHORT)(buf + 20) = a;
        if (f->ea) {
            *(PULONG)(buf + 22) = 0;
            buf += 4;
        }
        for (i = 0; nm[i] && i < 12; i++)
            buf[23 + i] = nm[i];
        buf[23 + i] = 0;
        buf[22] = (UCHAR)i;
        return 1;
    }
}

static USHORT find_more(struct find *f, PBYTE buf, USHORT cb, PUSHORT cnt)
{
    unsigned n = 0, want = *cnt, sz = 36 + f->ea;
    if (want && cb < sz)
        return ERROR_BUFFER_OVERFLOW;
    while (n < want && cb >= sz && find_one(f, buf)) {
        buf += sz;
        cb -= sz;
        n++;
    }
    *cnt = n;
    return n ? NO_ERROR : ERROR_NO_MORE_FILES;
}

/* "D:\X\MUSTER" zerlegen -> 0, 1 = zu lang */
static int find_split(struct find *f, PSZ spec)
{
    unsigned i, k = 0;
    if (getstr(f->dir, spec, FAPI_PATHLEN))
        return 1;
    for (i = 0; f->dir[i]; i++)
        if (f->dir[i] == '\\' || f->dir[i] == '/' || f->dir[i] == ':')
            k = i + 1;
    for (; i + 1 > k; i--)              /* Muster eins weiter: davor die   */
        f->dir[i + 1] = f->dir[i];      /* Null des Verzeichnisses         */
    f->pat = k + 1;
    if (k > 1 && (f->dir[k - 1] == '\\' || f->dir[k - 1] == '/') && f->dir[k - 2] != ':')
        k--;                            /* "\X\*.*" -> "\X", "C:\*" bleibt */
    f->dir[k] = 0;
    f->next = 0;
    return 0;
}

static USHORT find_first(PSZ spec, PUSHORT hdir, USHORT attr, PBYTE buf,
                         USHORT cb, PUSHORT cnt, unsigned ea)
{
    struct find *f;
    unsigned i, h = *hdir;
    if (h == 0xFFFF) {                  /* HDIR_CREATE                     */
        for (h = 2; h <= NFIND && fs[h - 1].used; h++)
            ;
        if (h > NFIND)
            return 113;                 /* ERROR_NO_MORE_SEARCH_HANDLES    */
    } else if (h != 1)                  /* HDIR_SYSTEM                     */
        return 6;
    f = &fs[h - 1];
    if (find_split(f, spec))
        return 206;
    f->attr = (UCHAR)attr;
    f->ea = (UCHAR)ea;
    f->used = 1;
    *hdir = h;
    i = find_more(f, buf, cb, cnt);
    if (i) {
        f->used = 0;
        return i;                       /* Anfang: nichts gefunden         */
    }
    return NO_ERROR;
}

USHORT API DOSFINDFIRST(PSZ spec, PUSHORT hdir, USHORT attr, PBYTE buf,
                        USHORT cb, PUSHORT cnt, ULONG rsv)
{
    (void)rsv;
    return find_first(spec, hdir, attr, buf, cb, cnt, 0);
}

/* Stufe 1 wie DosFindFirst; Stufe 2 mit der Groesse der erweiterten
   Attribute (immer 0) vor dem Namen, auch bei DosFindNext danach */
USHORT API DOSFINDFIRST2(PSZ spec, PUSHORT hdir, USHORT attr, PBYTE buf,
                         USHORT cb, PUSHORT cnt, USHORT lvl, ULONG rsv)
{
    (void)rsv;
    if (lvl != 1 && lvl != 2)
        return ERROR_INVALID_LEVEL;
    return find_first(spec, hdir, attr, buf, cb, cnt, lvl == 2 ? 4 : 0);
}

USHORT API DOSFINDNEXT(USHORT h, PBYTE buf, USHORT cb, PUSHORT cnt)
{
    if (!h || h > NFIND || !fs[h - 1].used)
        return 6;                       /* ERROR_INVALID_HANDLE            */
    return find_more(&fs[h - 1], buf, cb, cnt);
}

USHORT API DOSFINDCLOSE(USHORT h)
{
    if (!h || h > NFIND || !fs[h - 1].used)
        return 6;
    fs[h - 1].used = 0;
    return NO_ERROR;
}

/* Eintrag zu einem Pfad suchen (DosQFileMode, DosQPathInfo) */
static int stat_path(PSZ name)
{
    static struct find q;
    static unsigned char b[36];
    const char *p;
    if (find_split(&q, name))
        return 0;
    for (p = q.dir + q.pat; *p; p++)
        if (*p == '*' || *p == '?')
            return 0;                   /* Platzhalter sind kein Name      */
    if (p == q.dir + q.pat) {           /* nur der Stamm endet auf "\"     */
        p = q.dir[0] && q.dir[1] == ':' ? q.dir + 2 : q.dir;
        if ((*p != '\\' && *p != '/') || p[1] ||
            F(NK_QFSINFO, p == q.dir ? F(FAPI_QCURDISK, 0, 0, 0) :
              (q.dir[0] & 0xDF) - 'A', OWN(&fsi), 0) || (fsi.flags & FSI_NOMEDIA))
            return 0;
        de.attr = 0x10;
        de.size = 0;
        de.date = de.time = 0;
        return 1;
    }
    q.attr = 0x16;
    return find_one(&q, (PBYTE)b);
}

USHORT API DOSQFILEMODE(PSZ name, PUSHORT attr, ULONG rsv)
{
    (void)rsv;
    if (!stat_path(name))
        return ERROR_FILE_NOT_FOUND;
    *attr = de.attr & 0x3F;
    return NO_ERROR;
}

USHORT API DOSSETFILEMODE(PSZ name, USHORT attr, ULONG rsv)
{
    (void)rsv;
    if (getstr(path1, name, sizeof(path1)))
        return 206;
    fi.mask = 1;
    fi.attr = attr & 0x27;
    return perr(F(NK_SETFINFO, OWN(path1), OWN(&fi), 0));
}

/* FILESTATUS (22 Byte) */
static void put_status(PBYTE p, unsigned date, unsigned time, unsigned long size,
                       unsigned attr)
{
    unsigned i;
    for (i = 0; i < 3; i++) {
        *(PUSHORT)(p + 4 * i) = date;
        *(PUSHORT)(p + 4 * i + 2) = time;
    }
    *(PULONG)(p + 12) = size;
    *(PULONG)(p + 16) = (size + 511) & ~511UL;
    *(PUSHORT)(p + 20) = attr;
}

/* Stufe 2: FILESTATUS mit der Groesse der erweiterten Attribute, Stufe 3:
   EAOP (GEALIST, FEALIST, Fehlerstelle) - es gibt keine, die Liste
   bleibt leer. 0 = Stufe 1/2 weiter, sonst Ergebnis + 1 */
static USHORT ea_level(USHORT lvl, PBYTE buf, USHORT cb)
{
    if (lvl == 1 || lvl == 2) {
        if (cb < (lvl == 1 ? 22 : 26))
            return ERROR_BUFFER_OVERFLOW + 1;
        if (lvl == 2)
            *(PULONG)(buf + 22) = 0;
        return 0;
    }
    if (lvl != 3)
        return ERROR_INVALID_LEVEL + 1;
    if (cb < 12)
        return ERROR_BUFFER_OVERFLOW + 1;
    **(PULONG __far *)(buf + 4) = 4;    /* FEALIST.cbList                  */
    return NO_ERROR + 1;
}

USHORT API DOSQPATHINFO(PSZ name, USHORT lvl, PBYTE buf, USHORT cb, ULONG rsv)
{
    USHORT e;
    (void)rsv;
    if (!stat_path(name))
        return ERROR_FILE_NOT_FOUND;
    e = ea_level(lvl, buf, cb);
    if (e)
        return e - 1;
    put_status(buf, de.date, de.time, de.size, de.attr & 0x3F);
    return NO_ERROR;
}

/* Datum, Attribut und Groesse ueber das Handle (NK_FHINFO, 6.6);
   Geraete und Pipes: alles 0 */
static struct fapi_fhinfo fh;

USHORT API DOSQFILEINFO(USHORT h, USHORT lvl, PBYTE buf, USHORT cb)
{
    USHORT e = ea_level(lvl, buf, cb);
    if (e)
        return e - 1;
    if (F(NK_QHANDTYPE, h, 0, 0) >= NK_E_FIRST)
        return ERROR_INVALID_HANDLE;
    if (F(NK_FHINFO, h, OWN(&fh), 0))
        put_status(buf, 0, 0, 0, 0);
    else
        put_status(buf, fh.date, fh.time, fh.size, fh.attr & 0x3F);
    return NO_ERROR;
}

/* FILESTATUS: drei Paare Datum/Uhrzeit (Anlage, Zugriff, Schreiben) -
   FAT kennt nur das Schreiben (Paar 3); 0/0 = nicht aendern */
static int fs_time(PBYTE b, USHORT __far *d, USHORT __far *t)
{
    *d = *(PUSHORT)(b + 8);
    *t = *(PUSHORT)(b + 10);
    return *d || *t;
}

/* Datum/Uhrzeit traegt das Dateisystem beim Schliessen ein */
USHORT API DOSSETFILEINFO(USHORT h, USHORT lvl, PBYTE buf, USHORT cb)
{
    if (lvl != 1)
        return lvl == 2 ? NO_ERROR : ERROR_INVALID_LEVEL;  /* EAs: keine */
    if (cb < 12)
        return ERROR_BUFFER_OVERFLOW;
    fh.mask = fs_time(buf, &fh.date, &fh.time) ? 2 : 0;
    if (fh.mask && F(NK_FHINFO, h, OWN(&fh), 1))
        return ERROR_INVALID_HANDLE;
    return NO_ERROR;
}

USHORT API DOSSETPATHINFO(PSZ name, USHORT lvl, PBYTE buf, USHORT cb,
                          USHORT flags, ULONG rsv)
{
    (void)flags; (void)rsv;
    if (lvl != 1)
        return lvl == 2 ? NO_ERROR : ERROR_INVALID_LEVEL;  /* EAs: keine */
    if (cb < 22)
        return ERROR_BUFFER_OVERFLOW;
    if (getstr(path1, name, sizeof(path1)))
        return 206;
    fi.mask = fs_time(buf, &fi.date, &fi.time) ? 3 : 1;
    fi.attr = *(PUSHORT)(buf + 20) & 0x27;
    return perr(F(NK_SETFINFO, OWN(path1), OWN(&fi), 0));
}

static unsigned long fre[4];
static struct fapi_label lab;

/* Stufe 1: FSALLOCATE ueber Sektoren zu 512 Byte; Stufe 2: Bezeichnung */
USHORT API DOSQFSINFO(USHORT d, USHORT lvl, PBYTE buf, USHORT cb)
{
    unsigned i;
    if (!d)
        d = F(FAPI_QCURDISK, 0, 0, 0) + 1;
    if (lvl == 1) {
        if (cb < 18)
            return ERROR_BUFFER_OVERFLOW;
        if (F(NK_QFSINFO, d - 1, OWN(&fsi), 0))
            return ERROR_INVALID_DRIVE;
        if (F(NK_FREESPACE, (d - 1) | FREESPACE_GEO, OWN(fre), 0) >= NK_E_FIRST)
            fre[1] = fre[2] = fre[3] = 0;
        *(PULONG)buf = 0;
        if (*(unsigned *)&fre[3]) {
            /* FAT: die echten Cluster. Setup von BASIC PDS 7.1 erkennt daran
               das Diskettenformat, das von Fortran 5.1 rechnet mit 16 Bit */
            unsigned c = *(unsigned *)&fre[3];
            unsigned long k = fre[1] << 1;
            *(PULONG)(buf + 4) = c;
            *(PULONG)(buf + 8) = fre[2];
            for (; c > 1; c >>= 1)
                k >>= 1;
            *(PULONG)(buf + 12) = k;
            *(PUSHORT)(buf + 16) = 512;
            return NO_ERROR;
        }
        *(PULONG)(buf + 4) = 2;         /* 2 Sektoren je Einheit = 1 KB    */
        *(PULONG)(buf + 8) = fsi.bsize == 512 ? fsi.sectors >> 1 :
                                fsi.sectors << 1;      /* CD: 2 KB */
        *(PULONG)(buf + 12) = fre[1];
        *(PUSHORT)(buf + 16) = 512;
        return NO_ERROR;
    }
    if (lvl == 2) {                     /* FSINFO: Datum, Zeit, Laenge, Name */
        if (cb < 17)
            return ERROR_BUFFER_OVERFLOW;
        if (F(NK_LABEL, d - 1, OWN(&lab), 0))
            lab.label[0] = 0;
        for (i = 0; i < 4; i++)
            buf[i] = 0;
        for (i = 0; lab.label[i] && i < 11; i++)
            buf[5 + i] = lab.label[i];
        buf[5 + i] = 0;
        buf[4] = (UCHAR)i;
        return NO_ERROR;
    }
    return ERROR_INVALID_LEVEL;
}

/* Gruppe 8 (Laufwerke): 20h wechselbar, 21h logische Laufwerke. Das Setup
   von Fortran 5.1 sucht damit die Festplatten; Laufwerk aus dem Handle von
   DosOpen mit OPEN_FLAGS_DASD oder bei Handle -1 aus parm[1]. Alles andere:
   Gruppe bzw. Funktion unbekannt. Serielle Anschluesse: dosmisc.c */
USHORT API DOSDEVIOCTL(PVOID data, PVOID parm, USHORT func, USHORT cat, USHORT h)
{
    unsigned d;
    if ((d = com_ioctl(data, parm, func, cat, h)) != 0xFFFF)
        return d;
    if (h == 0xFFFF && cat == 8 && parm)
        d = ((PBYTE)parm)[1] + 1;
    else if (F(NK_QHANDTYPE, h, 0, 0) >= NK_E_FIRST)
        return ERROR_INVALID_HANDLE;
    else
        d = h < NHK ? hdrv[h] : 0;
    if (cat != 8 || !d)
        return 117;                     /* ERROR_INVALID_CATEGORY          */
    if (F(NK_QFSINFO, d - 1, OWN(&fsi), 0) >= NK_E_FIRST)
        return ERROR_INVALID_DRIVE;
    switch (func) {
    case 0x20:                          /* 0 = wechselbar, 1 = fest        */
        *(PBYTE)data = !(fsi.flags & (FSI_REMOVABLE | FSI_REMDISK |
                                         FSI_READONLY | FSI_NOMEDIA));
        return NO_ERROR;
    case 0x21:                          /* 0 = nur ein Buchstabe           */
        *(PBYTE)data = 0;
        return NO_ERROR;
    }
    return 1;                           /* ERROR_INVALID_FUNCTION          */
}

/* ---- Landessprache, Module -------------------------------------------- */

USHORT API DOSGETCP(USHORT cb, PUSHORT cp, PUSHORT got)
{
    unsigned n = 0, i, c;
    if (cb < 2)
        return ERROR_BUFFER_OVERFLOW;
    cp[n++] = F(FAPI_CODEPAGE, 0, 0, 0);        /* aktive zuerst          */
    for (i = 0; n < cb / 2; i++) {
        c = F(FAPI_CODEPAGE, 0xFFFF, i, 0);
        if (!c || c >= NK_E_FIRST)
            break;
        if (c != cp[0])
            cp[n++] = c;
    }
    *got = n * 2;
    return NO_ERROR;
}

USHORT API DOSGETRESOURCE(USHORT mod, USHORT type, USHORT id, PSEL sel)
{
    unsigned s = F(NK_GETRES, mod, type, id);
    if (!s || s >= NK_E_FIRST)
        return 1609;                    /* ERROR_INVALID_RESOURCE ... (1.x: 87) */
    *sel = s;
    return NO_ERROR;
}

USHORT API DOSGETMODHANDLE(PSZ name, PUSHORT h)
{
    unsigned r;
    if (getstr(path1, name, 9))
        return 123;                     /* ERROR_INVALID_NAME              */
    r = F(NK_GETMOD, OWN(path1), 0, 0);
    if (!r || r >= NK_E_FIRST)
        return 126;                     /* ERROR_MOD_NOT_FOUND             */
    *h = r;
    return NO_ERROR;
}

/* Programmart aus dem Kopf: NE-Flags Bit 8-10 (1 Vollbild, 2 Fenster,
   3 PM), 8 gebunden, 10h DLL; MZ ohne NE/FX 20h (DOS); FX 2 (laeuft im
   Vollbild wie im Fenster - sonst startet die Watcom-Laufzeit es ueber
   DosStartSession) */
static unsigned char hdr[64];

USHORT API DOSQAPPTYPE(PSZ name, PUSHORT type)
{
    unsigned i, dot = 0, h, n, o;
    unsigned long fpos;
    if (getstr(path1, name, sizeof(path1) - 4))
        return 206;
    for (i = 0; path1[i]; i++)
        if (path1[i] == '\\' || path1[i] == '/' || path1[i] == ':')
            dot = 0;
        else if (path1[i] == '.')
            dot = 1;
    if (!dot) {
        path1[i++] = '.'; path1[i++] = 'E'; path1[i++] = 'X'; path1[i++] = 'E';
        path1[i] = 0;
    }
    h = F(NK_OPEN, OWN(path1), OPEN_READ | OPEN_DENYNONE, 0);
    if (h >= NK_E_FIRST)
        return ERROR_FILE_NOT_FOUND;
    *type = 0x20;                       /* FAPPTYP_DOS                     */
    n = F(NK_READ, h, OWN(hdr), 64);
    if (n == 64 && hdr[0] == 'M' && hdr[1] == 'Z') {
        o = hdr[0x3C] | (hdr[0x3D] << 8);
        fpos = o;
        if (o >= 64 && !FS(NK_SEEK, h, LOC(&fpos), 0) &&
            F(NK_READ, h, OWN(hdr), 16) == 16) {
            if (hdr[0] == 'N' && hdr[1] == 'E')
                *type = (hdr[13] & 7) | (hdr[13] & 0x08) |
                        ((hdr[13] & 0x80) ? 0x10 : 0);
            else if (hdr[0] == FX_SIG0 && hdr[1] == FX_SIG1)
                *type = 2;
        }
    } else if (n < 2)
        *type = 0;
    F(NK_CLOSE, h, 0, 0);
    return NO_ERROR;
}
