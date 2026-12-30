/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Programme starten */
#include "lib.h"

static uint16_t child_rc;               /* Bit 8: abgebrochen */
static int32_t bg[8];                   /* EXEC_BG, 0 = frei */
static int32_t kid[8];                  /* EXEC_PID: PID - 1 -> Handle */

unsigned DosQChildRC(void)  { return child_rc & 0xFF; }
unsigned DosQChildEnd(void) { return child_rc; }

/* beendete Hintergrundprogramme vergessen; alle = 1: sie abbrechen */
static void sweep(int alle)
{
    unsigned i;
    for (i = 0; i < 8; i++)
        if (bg[i] && (alle || !nk_wait1(bg[i], 0))) {
            if (alle)
                nk2(NK_PROC_KILL, bg[i], 255);
            nk1(NK_CLOSE, bg[i]);
            bg[i] = 0;
        }
}

static void wait_child(int32_t h)
{
    struct nk_procinfo i;
    int32_t w[2];
    int alt = lib_brk_hold(), ab = 0;

    w[0] = h;
    w[1] = lib_brk;
    while (nk4(NK_WAIT, w, lib_brk < 0 ? 1 : 2, NKW_ANY, NK_FOREVER) == 1) {
        nk2(NK_PROC_KILL, h, 255);
        sweep(1);
        ab = 1;
    }
    if (ab)
        VioWrtTTY("^C\n", 3);
    if (!alt)
        lib_brk_drop();
    child_rc = 0x1FF;
    if (!nk2(NK_PROC_INFO, h, &i) && i.state == NKS_EXIT)
        child_rc = (uint16_t)(i.rc & 0xFF);
}

/* Name bis zum ersten Leerzeichen, in "..." auch darueber hinaus. Passt
 * nichts, gehoert vielleicht das naechste Wort noch dazu. */
static int32_t launch(const char *cmd, struct nk_start *s, char *args)
{
    char name[FAPI_PATHLEN + 4];
    unsigned n = 0, dot = 0, len;
    int q = 0;
    int32_t r = NK_E_NOTFOUND;

    while (*cmd == ' ')
        cmd++;
    while (r == NK_E_NOTFOUND && (*cmd || q >= 0)) {
        for (; *cmd && (*cmd != ' ' || q || !n || name[n - 1] == ' '); cmd++) {
            if (*cmd == '"') {
                q = !q;
                continue;
            }
            if (n >= FAPI_PATHLEN - 1)
                return NK_E_ARG;
            dot = *cmd == '.' ? 1 : *cmd == '\\' || *cmd == '/' ? 0 : dot;
            name[n++] = *cmd;
        }
        if (!n)
            break;
        memcpy(name + n, dot ? "" : ".EXE", dot ? 1 : 5);
        while (*cmd == ' ')
            cmd++;
        s->args_len = lib_utf8(args, NK_ARGMAX, cmd);
        if (*cmd && !s->args_len)
            return NK_E_ARG;
        s->name = lib_path(name, 0, &len);
        if (!s->name)
            return NK_E_NOTFOUND;
        s->name_len = len;
        r = nk1(NK_PROC_START, s);
        if (!*cmd)
            break;
        name[n++] = ' ';
        q = 0;
    }
    return r;
}

unsigned DosExecPgm(const char *cmd, unsigned mode)
{
    static char args[NK_ARGMAX], env[NK_ENVMAX];
    struct nk_start s;
    struct nk_fileinfo fi;
    int32_t h, own = -1;                /* NUL oder die neue Sitzung */
    unsigned i, nul, m = mode & 0xFF;

    lib_find_end();
    memset(&s, 0, sizeof s);
    s.args = args;
    s.env = env;
    s.env_len = lib_env_pack(env);
    if (!s.env_len)
        return FAPI_ERR(10);            /* BAD_ENVIRONMENT */
    s.filter = NK_ALLCALLS;
    for (i = 0; i < NK_NSTD; i++)
        s.std[i] = nk2(NK_FILEINFO, i, &fi) ? -1 : (int32_t)i;
    if (m == EXEC_SYNC || m == EXEC_BG || m == EXEC_REPLACE)
        s.flags = NKB_TIED;
    else if (m == EXEC_DETACH) {        /* schreibt weiter in diese Sitzung */
        own = nk2(NK_CREATE, NKO_NULL, 0);
        if (!nk2(NK_FILEINFO, 0, &fi) && fi.kind == NKH_CONSOLE)
            s.std[0] = own;
        s.flags = NKB_NOCONSOLE;
    } else if (m == EXEC_ASYNC || m == EXEC_WINDOW) {
        own = nk2(NK_CREATE, NKO_CONSOLE, m == EXEC_ASYNC ? NKC_NEWFRONT : NKC_NEW);
        if (own < 0)
            return lib_err(own);
        for (i = nul = 0; i < NK_NSTD; i++)
            nul += nk2(NK_FILEINFO, i, &fi) || fi.kind == NKH_NULL;
        for (i = 0; i < NK_NSTD; i++)   /* Umgeleitetes bleibt es; ein Dienst hat nichts */
            if (nul == NK_NSTD || (!nk2(NK_FILEINFO, i, &fi) && fi.kind == NKH_CONSOLE))
                s.std[i] = own;
        s.con = own;
        s.flags = NKB_CONSOLE;
    } else
        return FAPI_ERR_ARG;
    sweep(0);
    h = launch(cmd, &s, args);
    if (own >= 0)
        nk1(NK_CLOSE, own);
    if (h < 0)
        return lib_err(h);
    if (mode & EXEC_PID && (m == EXEC_BG || m == EXEC_DETACH)) {
        for (i = 0; i < 8 && kid[i] && nk_wait1(kid[i], 0); i++)
            ;                           /* frei oder zu Ende und vergessen */
        if (i < 8) {
            if (kid[i])
                nk1(NK_CLOSE, kid[i]);
            kid[i] = h;
            return EXEC_PIDRET | (i + 1);
        }
    }
    if (m == EXEC_BG) {
        for (i = 0; i < 8 && bg[i]; i++)
            ;
        if (i < 8) {
            bg[i] = h;
            return 0;
        }
    } else if (m == EXEC_SYNC || m == EXEC_REPLACE)
        wait_child(h);
    nk1(NK_CLOSE, h);
    if (m == EXEC_REPLACE)
        DosExit(child_rc);
    return 0;
}

/* Kinder von EXEC_PID. Die PID gilt nur hier, sie ist nicht die von DosProcId */
unsigned DosCWait(struct fapi_cwait *w, unsigned flags)
{
    struct nk_procinfo p;
    int32_t h[8], r;
    unsigned nr[8], i, n = 0;

    for (i = 0; i < 8; i++)
        if (kid[i] && (!w->pid || w->pid == i + 1)) {
            h[n] = kid[i];
            nr[n++] = i;
        }
    if (!n)
        return FAPI_ERR(128);           /* WAIT_NO_CHILDREN */
    r = nk4(NK_WAIT, h, n, NKW_ANY, flags & CW_NOWAIT ? 0 : NK_FOREVER);
    if (r < 0)
        return r == NK_E_TIMEOUT ? FAPI_ERR_AGAIN : lib_err(r);
    w->rcab = 0x1FF;
    if (!nk2(NK_PROC_INFO, h[r], &p) && p.state == NKS_EXIT)
        w->rcab = (uint16_t)(p.rc & 0xFF);
    w->pid = (uint16_t)(nr[r] + 1);
    nk1(NK_CLOSE, h[r]);
    kid[nr[r]] = 0;
    return 0;
}
