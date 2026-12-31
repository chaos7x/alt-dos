/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - Pipes und Textprogramme fuer KERNEL32.DLL (win32/k32pipe.c,
 * docs/WIN32S.md "Pipes und Textprogramme"). Eine Pipe ist eine benannte
 * Pipe des Kernels: nur dort laesst sich nachsehen, ob etwas da ist - ein
 * wartender Aufruf hielte die ganze Oberflaeche an.
 *
 * Textprogramme (DOS, FX) mit umgeleiteter Ausgabe laufen losgeloest, ohne
 * Fenster. Die DOS-Box uebernimmt die Umgebung des Aufrufers nicht, deshalb
 * startet ein DOS-Programm aus einer Stapeldatei im TEMP-Verzeichnis, die
 * sie vorher setzt; der Rueckgabewert kommt durch COMMAND.COM hindurch.
 */
#include "w32.h"

WORD API GetTempFileName(BYTE drv, LPCSTR pre, WORD uniq, LPSTR buf);
WORD API _lcreat(LPCSTR n, short attr);
WORD API _lwrite(WORD h, LPCSTR p, WORD n);
WORD API _lclose(WORD h);
int  fx_kind(LPCSTR path);
int  path_find(LPCSTR name, LPSTR out, WORD n);
void cd_sync(void);

#define ENVSEG  (wt[cur_task].hinst)
#define IO(o)   ((char FAR *)MKFP(ENVSEG, W32E_IO + (o)))

#define NPIP 16
static struct { WORD h, own; } __far pip[NPIP];         /* own: Platz + 1 */
#define NKID 8
static struct {
    WORD pid, id;                       /* pid 0: frei                    */
    WORD rc;                            /* FFFFh: laeuft noch             */
    char bat[80];                       /* Stapeldatei (ANSI), "" = keine */
} __far kid[NKID];
static WORD __far pip_nr, kid_nr;
/* was das zuletzt gestartete Win32-Textprogramm beim Start abholt */
static struct {
    WORD hi;                            /* sein hInstance, 0 = nichts, FFFFh =
                                           startet gerade                 */
    WORD h[3];                          /* 0 = nicht umgeleitet           */
    BYTE art[3];                        /* W32PH_*                        */
    WORD env, envn;                     /* Segment mit der Umgebung, Bytes */
} __far inh;
#define NOLD 8
static struct { WORD hi, rc; } __far old[NOLD];         /* beendete Win32-Programme */
static WORD __far old_nr;
extern BYTE fx_pe;                      /* gsrv.c                         */
extern WORD ts_hinst;                   /* krnl.c                         */
int  task_start(LPCSTR path, LPCSTR args, WORD show);

/* ---- Pipes ---------------------------------------------------------------------- */
static int pip_put(WORD h)
{
    WORD i;
    for (i = 0; i < NPIP; i++)
        if (!pip[i].own) {
            pip[i].h = h;
            pip[i].own = own_task() + 1;
            return 1;
        }
    return 0;
}
static void pip_del(WORD i)
{
    fapi_call(NK_CLOSE, pip[i].h, 0, 0);
    pip[i].own = 0;
}
static int pip_find(WORD h)
{
    int i;
    for (i = 0; i < NPIP; i++)
        if (pip[i].own == own_task() + 1 && pip[i].h == h)
            return i;
    return -1;
}
static void pip_mode(WORD h, WORD mode, WORD o)         /* o: Platz ab P0 */
{
    struct fapi_npstate FAR *s = (struct fapi_npstate FAR *)IO(o);
    fmemset(s, 0, sizeof(*s));
    s->mask = NPX_MODE;
    s->mode = mode;
    fapi_sel(NK_NPIPE, ENVSEG, NPIPE_STATE, h, OFFOF(s));
}
static DWORD pip_make(void)
{
    static const char __far fmt[] = "\\PIPE\\W32S%04X";
    WORD r, w;
    _wsprintf(IO(0), fmt, ++pip_nr);
    r = fapi_sel(NK_NPIPE, ENVSEG, NPIPE_MAKE, W32E_IO, NP_INBOUND | 0x100);
    if (NK_FAILED(r))
        return 0;
    /* erst lauschen, ohne zu warten, dann selbst der Kunde sein */
    pip_mode(r, NPM_NOWAIT, 64);
    fapi_call(NK_NPIPE, NPIPE_CONNECT, r, 0);
    w = fapi_sel(NK_OPEN, ENVSEG, W32E_IO, OPEN_RW, 0);
    pip_mode(r, 0, 64);
    if (!NK_FAILED(w)) {
        if (pip_put(r)) {
            if (pip_put(w))
                return MAKELONG(r, w);
            pip[pip_find(r)].own = 0;
        }
        fapi_call(NK_CLOSE, w, 0, 0);
    }
    fapi_call(NK_CLOSE, r, 0, 0);
    return 0;
}
/* n Byte ab P0 schreiben, was gerade passt. NOWAIT gilt fuer die Seite,
   nicht fuer das Handle - ein Kind mit demselben Ende soll warten */
static WORD pip_write(WORD h, WORD n)
{
    WORD r;
    pip_mode(h, NPM_NOWAIT, n);
    r = fapi_sel(NK_WRITE, ENVSEG, h, W32E_IO, n);
    pip_mode(h, 0, n);
    return r == NK_E_AGAIN ? 0 : r;
}

/* ---- Textprogramme --------------------------------------------------------------- */
static void kid_del(WORD i)
{
    if (kid[i].bat[0])
        fapi_sel(NK_DELETE, SELOF((void FAR *)kid[i].bat), OFFOF((void FAR *)kid[i].bat), 0, 0);
    kid[i].pid = 0;
}
/* beendete Kinder abholen; der Platz bleibt mit dem Rueckgabewert belegt,
   bis kid_run ihn braucht */
static void kid_poll(void)
{
    struct fapi_cwait FAR *c = (struct fapi_cwait FAR *)IO(W32E_IOSZ - 16);
    WORD i, r;
    for (i = 0; i < NKID; i++) {
        if (!kid[i].pid || kid[i].rc != 0xFFFFu)
            continue;
        c->pid = kid[i].pid;
        r = fapi_sel(NK_CWAIT, ENVSEG, OFFOF(c), CW_NOWAIT, 0);
        if (r == NK_E_AGAIN || r == NK_E_INTR)
            continue;
        kid[i].rc = NK_FAILED(r) ? 0xFF : c->rcab & 0xFF;
        if (kid[i].bat[0]) {
            fapi_sel(NK_DELETE, SELOF((void FAR *)kid[i].bat), OFFOF((void FAR *)kid[i].bat), 0, 0);
            kid[i].bat[0] = 0;
        }
    }
}
/* s (ANSI) -> d (OEM), in Stapeldateien % doppelt. -> hinter dem Text */
static LPSTR put_oem(LPSTR d, LPCSTR s, int bat)
{
    for (; *s; s++) {
        if (bat && *s == '%')
            *d++ = '%';
        *d++ = ansi2oem((BYTE)*s);
    }
    return d;
}
static int is_var(LPCSTR s, const char __far *n)
{
    while (*n && (*s & 0xDF) == *n)
        s++, n++;
    return !*n && *s == '=';
}
/* Stapeldatei fuer die Befehlszeile bei P0 und die Umgebung bei P0 + 400h
   anlegen, Name -> kid[k].bat. 0 = ging nicht */
static int bat_make(int k, LPCSTR prog, LPCSTR arg)
{
    static const char __far skip[][8] = { "COMSPEC", "BLASTER", "MDOS", "PROMPT", "BOXINI" };
    LPSTR o = IO(0x2000), d = o;
    LPCSTR e;
    WORD i, l, h;
    int ok;
    fstrncpy(d, "@ECHO OFF\r\n", 12);
    d += 11;
    for (e = IO(0x400); *e; e += fstrlen(e) + 1) {
        l = fstrlen(e);
        for (i = 0; i < 5 && !is_var(e, skip[i]); i++)
            ;
        if (i < 5 || l > 240 || (WORD)(d - o) + 2 * l > 0x1C00)
            continue;
        for (i = 0; i < l && e[i] != '<' && e[i] != '>' && e[i] != '|'; i++)
            ;
        if (i < l)                      /* liesse sich nicht schreiben    */
            continue;
        fstrncpy(d, "SET ", 5);
        d = put_oem(d + 4, e, 1);
        *d++ = '\r';
        *d++ = '\n';
    }
    i = fstrlen(prog);
    if (i > 4 && prog[i - 4] == '.' && (prog[i - 3] & 0xDF) == 'B') {
        fstrncpy(d, "CALL ", 6);
        d += 5;
    }
    d = put_oem(put_oem(d, prog, 1), arg, 1);
    *d++ = '\r';
    *d++ = '\n';
    GetTempFileName(0, "w32", (WORD)(DosQTicks() << 5) | k << 1 | 1, kid[k].bat);
    l = fstrlen(kid[k].bat);
    fstrncpy(kid[k].bat + l - 3, "BAT", 4);
    h = _lcreat(kid[k].bat, 0);
    if (h == 0xFFFF) {
        kid[k].bat[0] = 0;
        return 0;
    }
    l = (WORD)(d - o);
    ok = _lwrite(h, o, l) == l;
    _lclose(h);
    return ok;
}
/* nicht abgeholtes Erbe wegwerfen */
static void inh_drop(void)
{
    WORD i;
    for (i = 0; i < 3; i++)
        if (inh.h[i])
            fapi_call(NK_CLOSE, inh.h[i], 0, 0);
    if (inh.env)
        seg_del(inh.env);
    fmemset((void FAR *)&inh, 0, sizeof(inh));
}
/* Win32-Textprogramm ohne eigenen DOS-Extender (NTSPAWN von Visual C++ 1.5):
   laeuft als Task der Oberflaeche ohne Fenster -> hInstance oder Fehler */
static DWORD con_run(LPCSTR prog, LPCSTR arg, WORD in, WORD out, WORD er)
{
    WORD i, n, h[3];
    LPCSTR e;
    int r;
    if (inh.hi == 0xFFFF || inh.hi && w32_alive(inh.hi))
        return 8;                       /* das vorige lief noch nicht an  */
    inh_drop();
    h[0] = in; h[1] = out; h[2] = er;
    for (i = 0; i < 3; i++)
        if (h[i]) {
            inh.art[i] = pip_find(h[i]) < 0 ? W32PH_FILE : i ? W32PH_WR : W32PH_RD;
            inh.h[i] = DosDup(h[i]);
            if (NK_FAILED(inh.h[i]))
                inh.h[i] = 0;
        }
    for (e = IO(0x400); *e; e += fstrlen(e) + 1)
        ;
    e++;                                /* dahinter vererbte Griffe, je 4
                                           Worte bis zu einem Nullwort    */
    while (*(WORD FAR *)e)
        e += 8;
    n = (WORD)(e - IO(0x400));
    inh.envn = n;
    if ((inh.env = seg_new(n)) != 0)
        fmemcpy(MKFP(inh.env, 0), IO(0x400), n);
    while (*arg == ' ')
        arg++;
    inh.hi = 0xFFFF;                    /* es laeuft schon in task_start an */
    r = task_start(prog, arg, 0);
    if (r) {
        inh_drop();
        return r == 2 ? 2 : 8;
    }
    if (inh.hi)
        inh.hi = ts_hinst;
    return ts_hinst;
}
/* Teil a des Erbes: 0-2 Handle | Art << 16, 3 Umgebung nach P0 -> Laenge */
static DWORD inh_get(WORD a)
{
    DWORD r = 0;
    WORD n;
    if (!inh.hi || inh.hi != 0xFFFF && inh.hi != ENVSEG || a > 3)
        return 0;
    if (a < 3) {
        if (inh.h[a] && (inh.art[a] == W32PH_FILE || pip_put(inh.h[a])))
            r = MAKELONG(inh.h[a], inh.art[a]);
        else if (inh.h[a])
            fapi_call(NK_CLOSE, inh.h[a], 0, 0);
        inh.h[a] = 0;
        if (a == 2)
            inh_drop();
        return r;
    }
    if (inh.env) {
        n = inh.envn;
        if (n > W32E_IOSZ)
            n = W32E_IOSZ;
        fmemcpy(IO(0), MKFP(inh.env, 0), n);
        r = n;
    }
    return r;
}
/* Programm vorn in *p: Pfad nach d, *p dahinter -> Art wie fx_kind */
static int kid_path(LPSTR d, LPCSTR FAR *p)
{
    WORD i, f = 0;
    for (i = 0; (*p)[i] && (*p)[i] != ' ' && i < FAPI_PATHLEN - 5; i++) {
        d[i] = (*p)[i];
        f |= d[i] == '.' ? 1 : d[i] == '\\' || d[i] == ':' ? 2 : 0;
    }
    d[i] = 0;
    *p += i;
    if (!(f & 2)) {                     /* nur ein Name: suchen wie WinExec */
        if (!f)
            fstrncpy(d + i, ".EXE", 5);
        path_find(d, d, FAPI_PATHLEN);
    }
    return fx_kind(d);
}
/* Befehlszeile bei P0 (Programm als 8.3-Pfad oder Name), Umgebung bei P0 + 400h,
   Handles in, out, er (0 = keines) -> 10000h | Nummer, 0 kein Textprogramm
   (dann WinExec), sonst Fehler wie WinExec */
static DWORD kid_run(WORD in, WORD out, WORD er)
{
    static const char __far k_cmd[] = "CMD.EXE";
    WORD i, k, n, r, kind, h[3], sv[3];
    LPSTR c = IO(0x1800), d;
    LPCSTR p = IO(0), e, a;
    cd_sync();
    a = p;
    kind = kid_path(c, &a);
    /* "CMD /C Programm" mit einem DOS-Programm (so ruft NTSPAWN die 16-Bit-
       Werkzeuge von Visual C++): gleich dieses - die Box erbte die Umgebung
       von CMD nicht (bat_make) */
    n = fstrlen(c);
    if (kind == 1 && (n == 7 || n > 7 && c[n - 8] == '\\') && !fstricmp(c + n - 7, k_cmd) && a[0] == ' ' && a[1] == '/' &&
        (a[2] & 0xDF) == 'C' && a[3] == ' ') {
        e = a + 4;
        d = IO(0x1900);
        if (kid_path(d, &e) == 3 && fx_pe != 2) {
            fstrncpy(c, d, FAPI_PATHLEN);
            a = e;
            kind = 3;
            fx_pe = 0;
        }
    }
    if (kind == 0xFFFF)
        return 2;
    if (kind == 3 && fx_pe == 2)
        return con_run(c, a, in, out, er);
    if (kind != 1 && kind != 3)
        return 0;
    kid_poll();
    for (i = k = 0; i < NKID; i++) {    /* frei, sonst laengst beendet    */
        if (!kid[i].pid) {
            k = i;
            break;
        }
        if (kid[i].rc != 0xFFFFu && (kid[k].rc == 0xFFFFu || (short)(kid[i].id - kid[k].id) < 0))
            k = i;
    }
    if (kid[k].pid && kid[k].rc == 0xFFFFu)
        return 8;
    kid[k].bat[0] = 0;
    r = EXEC_DETACH | EXEC_PID;
    if (kind == 3) {
        if (!bat_make(k, c, a)) {
            kid_del(k);
            return 5;
        }
        d = put_oem(c, kid[k].bat, 0);
    } else {
        d = put_oem(c, c, 0);
        d = put_oem(d, a, 0);
        for (e = IO(0x400), i = 0; *e; e += fstrlen(e) + 1)
            i += fstrlen(e) + 1;
        if (i && i < FAPI_ENVSIZE) {    /* sonst erbt es unsere           */
            LPSTR v = IO(0x400);
            for (; i; i--, v++)
                *v = ansi2oem((BYTE)*v);
            r |= EXEC_ENV;
        }
    }
    *d = 0;
    h[0] = in; h[1] = out; h[2] = er;
    for (i = 0; i < 3; i++) {
        sv[i] = h[i] ? DosDup(i) : 0;
        if (h[i] && !NK_FAILED(sv[i]))
            fapi_call(NK_DUP2, h[i], i, 0);
    }
    glogfs("Textprogramm gestartet: ", c);
    r = fapi_sel(NK_EXECPGM, ENVSEG, OFFOF(c), r, W32E_IO + 0x400);
    for (i = 0; i < 3; i++)
        if (h[i] && !NK_FAILED(sv[i])) {
            fapi_call(NK_DUP2, sv[i], i, 0);
            fapi_call(NK_CLOSE, sv[i], 0, 0);
        }
    if (NK_FAILED(r) || !(r & EXEC_PIDRET)) {
        kid_del(k);
        return r == EXEC_ERR_NOTFOUND ? 2 : 8;
    }
    kid[k].pid = r & ~EXEC_PIDRET;
    kid[k].id = ++kid_nr;
    kid[k].rc = 0xFFFF;
    return 0x10000UL | kid[k].id;
}

/* Programm t endet: seine Pipes zu, seine Kinder laufen weiter */
void w32_pipe_end(int t)
{
    WORD i;
    for (i = 0; i < NPIP; i++)
        if (pip[i].own == t + 1)
            pip_del(i);
    i = old_nr++ % NOLD;
    old[i].hi = wt[t].hinst;
    old[i].rc = wt[t].quitcode;
}

static DWORD pipe_do(DWORD op, DWORD a, DWORD b)
{
    WORD h = LOWORD(a), r;
    int i;
    struct fapi_nppeek FAR *k;
    switch (LOWORD(op)) {
    case W32P_MAKE:
        return pip_make();
    case W32P_PEEK:
        k = (struct fapi_nppeek FAR *)IO(0);
        fmemset(k, 0, sizeof(*k));
        if (NK_FAILED(fapi_sel(NK_NPIPE, ENVSEG, NPIPE_PEEK, h, W32E_IO)))
            return 0xFFFFFFFFUL;
        return MAKELONG(k->avail, k->state == NPS_CONN);
    case W32P_READ:
        r = fapi_sel(NK_READ, ENVSEG, h, W32E_IO, LOWORD(b));
        return NK_FAILED(r) ? 0 : r;
    case W32P_WRITE:
        r = pip_write(h, LOWORD(b));
        return NK_FAILED(r) ? 0xFFFFFFFFUL : r;
    case W32P_CLOSE:
        if ((i = pip_find(h)) >= 0)
            pip_del(i);
        return 0;
    case W32P_DUP:
        r = DosDup(h);
        if (NK_FAILED(r))
            return 0;
        if (pip_put(r))
            return r;
        fapi_call(NK_CLOSE, r, 0, 0);
        return 0;
    case W32P_RUN:
        return kid_run(h, HIWORD(a), LOWORD(b));
    case W32P_INH:
        return inh_get(h);
    case W32P_OLD:
        for (i = NOLD; i > 0; i--)
            if (old[(old_nr + i - 1) % NOLD].hi == h)
                return old[(old_nr + i - 1) % NOLD].rc;
        return 0;
    case W32P_KILL:
        if (b) {
            static struct fapi_proc __far pr;
            for (i = 0; i < NKID; i++)
                if (kid[i].pid && kid[i].id == h && kid[i].rc == 0xFFFFu)
                    return !NK_FAILED(fapi_sel(FAPI_PROC, SELOF((void FAR *)&pr), PROC_KILL, kid[i].pid - 1,
                                               OFFOF((void FAR *)&pr)));
            return 0;
        }
        for (i = 0; i < NWT; i++)
            if (wt[i].used && wt[i].state != WT_DEAD && wt[i].hinst == h && PROG(i) == i) {
                wt[i].quitcode = 0xFF;
                task_mark(i);           /* die Hauptschleife raeumt auf   */
                return 1;
            }
        return 0;
    case W32P_RC:
        kid_poll();
        for (i = 0; i < NKID; i++)
            if (kid[i].pid && kid[i].id == h)
                return kid[i].rc == 0xFFFFu ? 0xFFFFFFFFUL : kid[i].rc;
        return 0;
    }
    return 0;
}
DWORD __far __cdecl w32_Pipe(DWORD op, DWORD a, DWORD b)
{
    static const char __far fmt[] = "%d %lX %lX -> %lX";
    DWORD r = pipe_do(op, a, b);
    char t[40];
    if (w16_trace == 2 && LOWORD(op) != W32P_PEEK && (LOWORD(op) != W32P_RC || r != 0xFFFFFFFFUL)) {
        _wsprintf(t, fmt, LOWORD(op), a, b, r);
        glogfs("SysPipe ", t);
    }
    return r;
}
