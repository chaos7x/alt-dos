/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: was vor dem Start des DOS feststehen muss (RMSIZE=, EMS
 * ohne Rahmen), aus DOSBOX.INI und BOXINI= (PIF-Dateien). Den Rest liest BOXSHELL
 * je Programm (INT E0h 16h-18h). Regeln wie ini_noframe in kernel/boxld.c der 6.x. */
#include "box.h"

static const char *key(const char *l, const char *k)
{
    while (*k && lib_up(*l) == *k)
        l++, k++;
    while (*l == ' ' || *l == '\t')
        l++;
    if (*k || *l != '=')
        return 0;
    for (l++; *l == ' ' || *l == '\t'; l++)
        ;
    return l;
}

/* [*] = 1, [NAME.EXT] des Programms = 2, sonst 0 */
static int section(const char *l, const char *prog)
{
    unsigned k;
    if (l[0] == '*')
        return 1;
    for (k = 0; prog[k] > ' ' && lib_up(l[k]) == lib_up(prog[k]); k++)
        ;
    return k && prog[k] <= ' ' && l[k] == ']' ? 2 : 0;
}

/* max: KB, die es hoechstens gibt -> KB unter 640 */
unsigned box_ini(unsigned max)
{
    static char b[4096 + 512];          /* nur hier gebraucht: eine Seite mehr */
    const char *prog = box_args, *p, *v;
    unsigned h, n, fe, i, k, kb = max, sec = 0, kown = 0, fown = 0, none = 0, x;
    char *l;

    for (p = box_args; *p > ' '; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            prog = p + 1;
    if (*prog <= ' ')
        prog = "COMMAND.COM";
    memcpy(b, "C:\\DOS\\MDOS\\DOSBOX.INI", 23);
    b[0] = (char)('A' + sys_drive);
    h = DosOpen(b);
    n = 0;
    if (!FAPI_FAILED(h)) {
        n = DosRead(h, b, 4095);
        if (FAPI_FAILED(n))
            n = 0;
        DosClose(h);
    }
    b[n++] = '\n';
    fe = n;
    if (!FAPI_FAILED(DosGetEnv("BOXINI", b + n, 400)))
        for (; b[n]; n++)
            if (b[n] == ' ')
                b[n] = '\n';
    for (i = 0; i < n; i++) {
        l = b + i;
        while (i < n && b[i] != '\r' && b[i] != '\n')
            i++;
        b[i] = 0;
        if (l >= b + fe)
            sec = 2;                    /* BOXINI= gilt wie der eigene Abschnitt */
        while (*l == ' ' || *l == '\t')
            l++;
        if (*l == '[')
            sec = (unsigned)section(l + 1, prog);
        if (!sec)
            continue;
        if ((v = key(l, "RMSIZE")) != 0) {
            for (k = 0; *v >= '0' && *v <= '9' && k < 6000; v++)
                k = k * 10 + (unsigned)(*v - '0');
            if (k >= 256 && k <= max && (sec == 2 || !kown)) {
                kb = k;
                kown = sec == 2;
            }
            continue;
        }
        if ((v = key(l, "EMS_MEMORY_LIMIT")) != 0)
            x = v[0] == '0' && (v[1] < '0' || v[1] > '9');
        else if ((v = key(l, "EMS_FRAME_LOCATION")) != 0)
            x = lib_up(v[0]) == 'N';
        else
            continue;
        if (sec == 2 || !fown) {
            none = x;
            fown = sec == 2;
        }
    }
    if (none)
        ems_frame = 0;
    return kb;
}
