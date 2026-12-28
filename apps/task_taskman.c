/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TASKMAN.EXE - Taskmanager: laufende Programme und DOS-Boxen zeigen und
 * beenden.
 *
 *   TASKMAN              Vollbild: Pfeile waehlen, Entf beendet (mit
 *                        Rueckfrage), Esc schliesst; die Liste wird jede
 *                        Sekunde neu gelesen
 *   TASKMAN /L           Liste auf die Standardausgabe
 *   TASKMAN /K n|Name    Task Nummer n bzw. alle mit diesem Programmnamen
 *                        beenden (ohne Rueckfrage)
 *
 * Beendet wird immer mit allem, was der Task gestartet hat (eine Sitzung
 * mit CMD und laufender DOS-Box geht ganz zu). Nicht beendbar: TASKMAN
 * selbst, seine Aufrufer und die Shell der ersten Sitzung. Haengt eine
 * DOS-Box im Vordergrund, geht auch Strg+Alt+Ende.
 */
#include "fapi.h"
#include "util.h"
#include "polcli.h"

#define NT      96                      /* Plaetze (NTASK im Kernel; ein aelterer
                                           Kernel meldet ab 8 Fehler)     */

static struct fapi_proc pr[NT];
static unsigned char used[NT];
static char args[FAPI_ARGLEN], row[81];
static unsigned rows;

/* Nummer, die der Benutzer sieht: der Platz, in der 7.x eine eindeutige */
#ifdef FAPI32
#define ID(t)   DosProcId(t)
#define X       3                       /* Spalten mehr dafuer            */
#else
#define ID(t)   (t)
#define X       0
#endif

static void read_all(void)
{
    unsigned t;
    for (t = 0; t < NT; t++)
        used[t] = DosProc(PROC_INFO, t, &pr[t]) == 0 && pr[t].state != 0;
}

static const char *kind_s(unsigned t)
{
    static char th[] = "Thread von 00";
    if (pr[t].kind == 3) {                      /* Thread: rsv = Prozess */
        th[11] = (char)('0' + pr[t].rsv / 10);
        th[12] = (char)('0' + pr[t].rsv % 10);
        return th;
    }
    return pr[t].kind == 1 ? "DOS-Box" : pr[t].kind == 2 ? "DOS-Box (ruht)" : "Programm";
}

static const char *state_s(unsigned t)
{
    return pr[t].state == 2 ? "wartet" : pr[t].state == 3 ? "Ger\x84t" :
           pr[t].state == 4 ? "steht" : "l\x84uft";
}

/* Zeile fuer Task t in row (80 Zeichen) */
static void fmt(unsigned t)
{
    char *p = row;
    unsigned i;
    const char *s;
    for (i = 0; i < 80; i++)
        row[i] = ' ';
    row[80] = 0;
    i = ID(t);
    p = row + 2 + X;
    do
        *p-- = (char)('0' + i % 10);
    while ((i /= 10) != 0 && p > row);
    p = row + 4 + X;
    for (s = pr[t].name; *s && p < row + 17 + X; )
        *p++ = *s++;
    p = row + 18 + X;
    for (s = kind_s(t); *s; )
        *p++ = *s++;
    i = pr[t].session + 1u;
    if (i >= 10)
        row[34] = (char)('0' + i / 10);
    row[35] = (char)('0' + i % 10);
    if (i > 255) {                              /* 7.x: Dienst ohne Sitzung */
        row[34] = ' ';
        row[35] = '-';
    }
    p = row + 39;
    for (s = state_s(t); *s; )
        *p++ = *s++;
    p = row + 47;
    if (pr[t].kb) {
        i = pr[t].kb;
        if (i >= 10000) *p++ = (char)('0' + i / 10000);
        if (i >= 1000) *p++ = (char)('0' + i / 1000 % 10);
        if (i >= 100) *p++ = (char)('0' + i / 100 % 10);
        if (i >= 10) *p++ = (char)('0' + i / 10 % 10);
        *p++ = (char)('0' + i % 10);
        *p++ = 'K';
    } else
        *p++ = '-';
    p = row + 54;
    for (s = skip(pr[t].args); *s && p < row + 79; )
        *p++ = *s++;
    if (pr[t].flags & PROC_SELF)
        row[0] = '*';
}

static const char head[] =
#ifdef FAPI32
    "    Nr Programm      Art      Sitzung  Zustand Gr\x94\xE1" "e  Befehlszeile";
#else
    "  Nr  Programm     Art            Sitzung  Zustand  Gr\x94\xE1" "e  Befehlszeile";
#endif

static void list(void)
{
    unsigned t, n;
    read_all();
    puts(head);
    puts("\r\n");
    for (t = 0; t < NT; t++)
        if (used[t]) {
            fmt(t);
            for (n = 79; n && row[n - 1] == ' '; n--)
                ;
            row[n] = 0;
            puts(row);
            puts("\r\n");
        }
}

/* t und alles darunter beenden (Kinder zuerst) -> 0 ok */
static unsigned kill_tree(unsigned t)
{
    unsigned c, r;
    read_all();
    if (pr[t].kind == 3)                        /* Thread: sein Prozess  */
        t = pr[t].rsv;
    for (c = 0; c < NT; c++)                    /* Threads enden mit ihm */
        if (used[c] && pr[c].parent == t && c != t && pr[c].kind != 3)
            kill_tree(c);
    r = DosProc(PROC_KILL, t, &pr[t]);
    return r;
}

static void kill_cmd(char *a)
{
    unsigned t, n = 0, r;
    char w[16];
    word(a, w, sizeof(w));
    read_all();
    for (r = n = 0; w[n] >= '0' && w[n] <= '9' && n < 5; n++)
        r = r * 10 + (unsigned)(w[n] - '0');
    if (n && !w[n]) {
        for (t = 0; t < NT && !(used[t] && ID(t) == r); t++)
            ;
        if (t >= NT) {
            puts("Kein Task mit dieser Nummer.\r\n");
            DosExit(1);
        }
        r = kill_tree(t);
        if (r) {
            puts(r == FAPI_ERR_DENIED ? "Dieser Task kann nicht beendet werden.\r\n" :
                                        "Beenden fehlgeschlagen.\r\n");
            DosExit(1);
        }
        puts("Beendet.\r\n");
        return;
    }
    for (t = n = 0; t < NT; t++) {
        char nm[16];
        unsigned i;
        if (!used[t] || pr[t].kind == 3)        /* Threads: beim Prozess */
            continue;
        scopy(nm, pr[t].name, sizeof(nm));
        for (i = 0; nm[i] && nm[i] != '.'; i++)
            ;
        if (!same(pr[t].name, w)) {     /* auch ohne Endung          */
            if (nm[i] != '.')
                continue;
            nm[i] = 0;
            if (!same(nm, w))
                continue;
        }
        if (pr[t].flags & (PROC_SELF | PROC_PROT))
            continue;
        if (kill_tree(t) == 0)
            n++;
        read_all();
    }
    if (!n) {
        puts("Kein passender Task beendet.\r\n");
        DosExit(1);
    }
    puts("Beendet.\r\n");
}

/* ---- Vollbild --------------------------------------------------------- */
static void put_at(unsigned r, unsigned c, const char *s, unsigned a)
{
    VioWrtStrAtt(r, c, (char *)s, a);
}

static void fill(unsigned r, unsigned a)
{
    unsigned i;
    for (i = 0; i < 80; i++)
        row[i] = ' ';
    row[80] = 0;
    put_at(r, 0, row, a);
}

static unsigned top;                    /* erste gezeigte Zeile (Rollen) */

static void draw(unsigned sel, const char *msg)
{
    unsigned t, r = 3, i = 0, vis = rows - 5, pos = 0;
    fill(0, 0x70);
    put_at(0, 30, "AT-DOS Taskmanager", 0x70);
    fill(1, 0x17);
    fill(2, 0x1E);
    put_at(2, 0, head, 0x1E);
    for (t = 0; t < NT && t != sel; t++)
        if (used[t])
            pos++;                      /* Zeile des gewaehlten          */
    if (pos < top)
        top = pos;
    if (pos >= top + vis)
        top = pos - vis + 1;
    for (t = 0; t < NT; t++) {
        if (!used[t])
            continue;
        if (i++ < top || r >= rows - 2)
            continue;
        fmt(t);
        put_at(r++, 0, row, t == sel ? 0x70 : (pr[t].flags & PROC_PROT) ? 0x18 : 0x17);
    }
    while (r < rows - 2)
        fill(r++, 0x17);
    fill(rows - 2, 0x17);
    if (msg)
        put_at(rows - 2, 2, msg, 0x1F);
    fill(rows - 1, 0x70);
    put_at(rows - 1, 1, "Pfeile w\x84hlen  Entf beendet (mit allem, was es gestartet hat)  Esc schlie\xE1t", 0x70);
}

static int valid(unsigned *sel)
{
    unsigned t;
    if (*sel < NT && used[*sel])
        return 1;
    for (t = 0; t < NT; t++)
        if (used[t]) {
            *sel = t;
            return 1;
        }
    return 0;
}

static void step(unsigned *sel, int d)
{
    int t = (int)*sel;
    for (;;) {
        t += d;
        if (t < 0 || t >= NT)
            return;
        if (used[t]) {
            *sel = (unsigned)t;
            return;
        }
    }
}

static void interactive(void)
{
    unsigned sel = 0, k, c, n, r;
    const char *msg = 0;
    static char q[80];
    rows = VioSetMode(1);
    if (FAPI_FAILED(rows) || rows < 25)
        rows = 25;
    VioSetCurPos(0xFF, 0);
    for (;;) {
        read_all();
        valid(&sel);
        draw(sel, msg);
        for (n = 0; n < 20 && !KbdPeek(); n++)  /* 1 s, dann neu lesen */
            DosSleep(50);
        if (!KbdPeek())
            continue;
        msg = 0;
        k = KbdCharIn();
        c = k & 0xFF;
        if (c == 27)
            break;
        if (!KEY_EXT(c, k >> 8))
            continue;
        c = k >> 8;
        if (c == 0x48)
            step(&sel, -1);
        else if (c == 0x50)
            step(&sel, 1);
        else if (c == 0x53 && valid(&sel)) {    /* Entf                */
            if (pr[sel].flags & (PROC_PROT | PROC_SELF)) {
                msg = "Dieser Task kann nicht beendet werden.";
                continue;
            }
            scopy(q, pr[sel].name, 13);
            scat(q, " beenden (J/N)?", sizeof(q));
            fill(rows - 2, 0x17);
            put_at(rows - 2, 2, q, 0x1F);
            k = KbdCharIn() & 0xFF;
            if (up((char)k) != 'J' && up((char)k) != 'Y')
                continue;
            r = kill_tree(sel);
            msg = r ? "Beenden fehlgeschlagen." : "Beendet.";
        }
    }
    VioSetMode(0);
}

void main(void)
{
    char *a;
    DosGetArgs(args);
    a = skip(args);
    if (a[0] == '/' && a[1] == '?') {
        puts("Zeigt laufende Programme und DOS-Boxen und beendet sie.\r\n\r\n"
             "TASKMAN [/L | /K Nummer|Name]\r\n\r\n"
             "  (ohne)  Vollbild: Pfeile w\x84hlen, Entf beendet, Esc schlie\xE1t\r\n"
             "  /L      Liste ausgeben\r\n"
             "  /K      Task (mit allem, was er gestartet hat) beenden\r\n\r\n"
             "Eine h\x84ngende DOS-Box im Vordergrund beendet auch Strg+Alt+Ende.\r\n");
        return;
    }
    if (a[0] == '/' && up(a[1]) == 'L') {
        list();
        return;
    }
    /* Gruppenrichtlinie wie NT (DisableTaskMgr): nur die Liste bleibt */
    if (pol_dword("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion"
                  "\\Policies\\System", "DisableTaskMgr", 0)) {
        puts("Der Task-Manager wurde vom Administrator deaktiviert.\r\n");
        DosExit(1);
    }
    if (a[0] == '/' && up(a[1]) == 'K') {
        kill_cmd(skip(a + 2));
        return;
    }
    interactive();
}
