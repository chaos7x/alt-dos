/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * svc_list.c - Liste der Dienste und ob sie laufen, per #include hinter
 * ctl_cfg.c in task_ctlsys.c (Bereich "Dienste") und task_sysinfo.c
 * (Diagnose, Seite "Dienste"). Dienst ist, was in der CONFIG.SYS hinter
 * RUN= steht (auch als "REM RUN=X.EXE" abgeschaltet), dazu die eigenen aus
 * sv_def, soweit das Programm da ist.
 *   cfg_load() -> sv_load() -> sv[0..sv_n-1], sv_pid(n)
 */
static void cfg_cut(char *out, WORD s, WORD e, WORD n)
{
    char __far *b = CFGB;
    while (s < e && --n)
        *out++ = b[s++];
    *out = 0;
}
#define NSVC    12
#define NRUNMAX 8                       /* so viele RUN= nimmt der Kernel */
#define SVF_BLEIBT 1                    /* nicht beenden                  */
static const struct { const char *cmd, *name, *info; BYTE fl; } sv_def[] = {
    { "AT.EXE /SERVICE", "Zeitplan (AT)",
      "F\xFChrt Befehle zu festen Zeiten aus. Ist nichts geplant, endet er von selbst.", 0 },
    { "PRINT.EXE /WORK", "Druckwarteschlange",
      "Druckt im Hintergrund. Startet bei Bedarf und endet, wenn die Schlange leer ist.", 0 },
    { "NETBIOS.EXE", "NetBIOS",
      "NetBIOS \xFC" "ber TCP/IP f\xFCr DOS-Boxen und Programme. Braucht das Netzwerk.", 0 },
#ifdef CPU386
    { "SSHD.EXE", "SSH-Server",
      "Anmeldung und Dateien (SFTP) \xFC" "ber das Netz. Vorher Benutzer anlegen: SSHD /USER Name.", 0 },
#endif
    { "REGSRV.EXE", "Registrierung",
      "Einstellungen von Programmen. Die Oberfl\xE4" "che braucht ihn, er startet bei Bedarf.",
      SVF_BLEIBT },
#ifdef FAPI32
    { "DHCP.EXE", "Netzwerk (DHCP)",
      "Holt die Adresse vom Router und erneuert sie rechtzeitig.", 0 },
#endif
#ifdef CPU386
    { "QEMUGA.EXE", "QEMU-Gastagent",
      "Meldet dem Wirt (QEMU, Proxmox) die Adresse und f\xE4hrt auf Wunsch herunter.", 0 },
    { "VMTOOLS.EXE", "VMware-Werkzeuge",
      "Uhrzeit, Herunterfahren, Zwischenablage und Aufl\xF6sung unter VMware.", 0 },
#endif
};
#define NDEF (sizeof(sv_def) / sizeof(sv_def[0]))
static struct { char cmd[64], prog[13]; signed char def; BYTE an, neu; } sv[NSVC];
static short sv_n;

/* Programm einer RUN-Zeile (Name ohne Pfad) */
static void sv_prog(const char *cmd, char *o)
{
    const char *b = cmd, *p;
    short n = 0;
    for (p = cmd; *p && *p != ' '; p++)
        if (*p == '\\' || *p == ':')
            b = p + 1;
    while (*b && *b != ' ' && n < 12)
        o[n++] = (char)upc(*b++);
    o[n] = 0;
}
/* Zeile ab i: RUN= oder "REM RUN=X.EXE" -> 1 bzw. 2, Befehl nach line */
static short sv_line(WORD i, WORD z)
{
    char __far *b = CFGB;
    static char p[13];
    WORD v;
    short r = 1, k;
    if (z - i > 4 && upc(b[i]) == 'R' && upc(b[i + 1]) == 'E' && upc(b[i + 2]) == 'M' &&
        b[i + 3] == ' ') {
        r = 2;
        i += 4;
    }
    if (!(v = cfg_kw(i, z, "RUN")))
        return 0;
    while (v < z && b[v] == ' ')
        v++;
    cfg_cut(line, v, z, sizeof(sv[0].cmd));
    sv_prog(line, p);
    k = slen(p);
    return k > 4 && s_eq(p + k - 4, ".EXE") ? r : r == 1 && k ? 1 : 0;
}
/* Pfad des Programms -> tmp (Stamm, \DOS\COMMAND, \DOS, \DOS\SYSTEM wie der Kernel) */
static short sv_path(short n)
{
    static const char *const dir[4] = { "C:\\", "C:\\DOS\\COMMAND\\", "C:\\DOS\\", "C:\\DOS\\SYSTEM\\" };
    short k;
    WORD f;
    if (sv[n].cmd[1] == ':' || sv[n].cmd[0] == '\\') {
        scpy(tmp, sv[n].cmd, sizeof(tmp));
        return 1;
    }
    for (k = 0; k < 4; k++) {
        scpy(tmp, dir[k], sizeof(tmp));
        tmp[0] = cfg_path[0];
        scat(tmp, sv[n].prog);
        f = DosOpen(tmp);
        if (!FAPI_FAILED(f)) {
            DosClose(f);
            tmp[slen(tmp) - slen(sv[n].prog)] = 0;
            scat(tmp, sv[n].cmd);
            return 1;
        }
    }
    return 0;
}
static short sv_find(const char *cmd)
{
    static char p[13];
    short k;
    sv_prog(cmd, p);
    for (k = 0; k < sv_n && !s_eq(sv[k].prog, p); k++)
        ;
    return k;
}
static void sv_load(void)
{
    WORD i, z;
    short k, r;
    sv_n = 0;
    for (k = 0; k < NDEF; k++) {
        scpy(sv[sv_n].cmd, sv_def[k].cmd, sizeof(sv[0].cmd));
        sv_prog(sv[sv_n].cmd, sv[sv_n].prog);
        sv[sv_n].def = (signed char)k;
        sv[sv_n].an = 0;
        if (sv_path(sv_n))
            sv_n++;
    }
    for (i = 0; i < cfg_n; i = cfg_next(z)) {
        z = cfg_eol(i);
        if (!(r = sv_line(i, z)))
            continue;
        k = sv_find(line);
        if (k == sv_n) {
            if (sv_n == NSVC)
                continue;
            sv_n++;
            sv[k].def = -1;
            sv[k].an = 0;
            sv_prog(line, sv[k].prog);
        } else if (sv[k].an)
            continue;
        scpy(sv[k].cmd, line, sizeof(sv[0].cmd));
        sv[k].an = r == 1;
    }
    for (k = 0; k < sv_n; k++)
        sv[k].neu = sv[k].an;
}
/* laeuft das Programm? -> Platz + 1. AT und PRINT gibt es auch als
   gewoehnliche Befehle: dort muss der Schalter stimmen */
static WORD sv_pid(short n)
{
    static struct fapi_proc p;
    WORD t;
    const char *a, *b;
    for (t = 0; !FAPI_FAILED(DosProc(PROC_INFO, t, &p)); t++) {
        if (!p.state || p.kind || !s_eq(p.name, sv[n].prog))
            continue;
        for (a = sv[n].cmd; *a && *a != ' '; a++)
            ;
        while (*a == ' ')
            a++;
        for (b = p.args; *b == ' '; b++)
            ;
        if (sv[n].def < 0 || *a != '/' || !*b)
            return t + 1;
        while (*a && *a != ' ' && upc(*a) == upc(*b))
            a++, b++;
        if (!*a || *a == ' ')
            return t + 1;
    }
    return 0;
}
