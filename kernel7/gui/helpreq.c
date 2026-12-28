/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Auftraege an WINHELP
 *
 * Laeuft WINHELP, bekommt es sie ueber eine Named Pipe, sonst startet es mit dem
 * Auftrag auf der Befehlszeile. Braucht keine Fenster, darum auch fuer Programme mit
 * prog/ui.c. */
#include "gi.h"
#undef WEAK
#define WEAK_HERE                      /* npipe.o soll mitkommen */
#include "../fapi/handle.h"

/* Aufbau wie struct hlpreq in apps/task_winhelp.c */
struct help_req {
    uint16_t cmd;
    uint32_t data;
    uint16_t owner;
    char file[128], key[160];
} __attribute__((packed));

#define HELP_PIPE "\\PIPE\\ATHELP"

/* cmd HELP_*; nur Themen und Stichwoerter ohne Text, mehr braucht keiner */
int help_send(const char *file, unsigned cmd, uint32_t data)
{
    static struct help_req r;
    static char line[FAPI_ARGLEN];
    unsigned h, i, k;

    memset(&r, 0, sizeof r);
    r.cmd = (uint16_t)cmd;
    r.data = data;
    s_cpy(r.file, file, sizeof r.file);
    for (i = 0; i < 20 && lib_npipe_open(HELP_PIPE, &h); i++) {
        if (!FAPI_FAILED(h)) {
            k = DosWrite(h, &r, sizeof r);
            DosClose(h);
            return k == sizeof r;
        }
        if (h != FAPI_ERR_INUSE)
            break;                      /* es laeuft keine */
        DosSleep(50);
    }
    if (cmd == HELP_QUIT)
        return 1;
    GuiGetWindowsDirectory(line, sizeof line);
    k = (unsigned)s_len(line);
    s_cpy(line + k, "\\WINHELP.EXE ", (int)(sizeof line - k));
    k = (unsigned)s_len(line);
    s_cpy(line + k, file, (int)(sizeof line - k));
    k = (unsigned)s_len(line);
    if (cmd == HELP_PARTIALKEY)
        s_cpy(line + k, " -k", (int)(sizeof line - k));
    else if (cmd == HELP_CONTEXT) {
        s_cpy(line + k, " -i ", (int)(sizeof line - k));
        k += 4;
        for (i = 1; i <= data / 10; i *= 10)
            ;
        for (; i; i /= 10)
            line[k++] = (char)('0' + data / i % 10);
        line[k] = 0;
    }
    return !FAPI_FAILED(DosExecPgm(line, EXEC_DETACH));
}

/* eine Datei je Sprache */
int help_topic(unsigned t)
{
    char l[4];
    unsigned n = DosGetEnv("LANG", l, sizeof l);
    int en = !FAPI_FAILED(n) && (l[0] | 32) == 'e' && (l[1] | 32) == 'n';
    return help_send(en ? "ATDOSEN.HLP" : "ATDOSDE.HLP", t ? HELP_CONTEXT : HELP_PARTIALKEY, t);
}
