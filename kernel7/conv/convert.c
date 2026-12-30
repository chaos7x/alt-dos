/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - CONVERT.EXE: ein Laufwerk umwandeln, die Dateien bleiben
 *
 *   CONVERT X: /FS:FAT|FAT32|HPFS|NTFS|EXT2|EXT3|EXT4 [/NOEA] [/V] [/AUTO]
 *
 * Die Arbeit macht AUTOCONV.EXE: gleich, wenn niemand das Laufwerk benutzt, sonst (C: immer)
 * beim naechsten Start, vorgemerkt in C:\AUTOCONV.LST. ERRORLEVEL: 0 umgewandelt, 1 nicht,
 * 2 beim Umschalten gescheitert (der naechste Start macht weiter), 3 abgebrochen, 4 vorgemerkt. */
#include "fapi32.h"

static char args[FAPI_ARGLEN], cmd[FAPI_ARGLEN + 64];
static const char *const kinds[] = { "FAT", "FAT12", "FAT16", "FAT32", "HPFS", "NTFS", "EXT2", "EXT3", "EXT4" };

static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static int same(const char *a, const char *b)
{
    while (*a && up(*a) == *b)
        a++, b++;
    return *a == *b;
}
static void add(char *d, const char *s)
{
    while (*d)
        d++;
    while ((*d++ = *s++) != 0)
        ;
}
static void __attribute__((noreturn)) stop(unsigned rc, const char *msg)
{
    puts(msg);
    DosExit(rc);
}
static int yes(int autom)
{
    char c = autom ? 'J' : 0;
    while (c != 'J' && c != 'Y' && c != 'N')
        c = up((char)KbdCharIn());
    puts(c == 'N' ? "N\n" : "J\n");
    return c != 'N';
}

void main(void)
{
    static struct fapi_fsinfo fi;
    static struct fapi_sysinfo si;
    static struct fapi_diskinfo di;
    char efi[] = "X:\\EFI\\BOOT\\BOOTX64.EFI";
    static char what[FAPI_ARGLEN];
    const char *kind = 0;
    char *p = args, *w, c;
    unsigned d = 99, i, h, n;
    int autom = 0;
    char l[] = "Laufwerk X: wird umgewandelt in ";

    DosGetArgs(args);
    while (*p) {
        while (*p == ' ')
            p++;
        for (w = p; *p && *p != ' '; p++)
            ;
        c = *p;
        *p = 0;
        if (!*w)
            break;
        if (w[1] == ':' && !w[2] && up(*w) >= 'A' && up(*w) <= 'Z' && d == 99)
            d = (unsigned)(up(*w) - 'A');
        else if (same(w, "/NOEA"))
            add(what, " /NOEA");
        else if (same(w, "/V"))
            add(what, " /V");
        else if (same(w, "/AUTO"))
            autom = 1;
        else if (w[0] == '/' && up(w[1]) == 'F' && up(w[2]) == 'S' && w[3] == ':' && !kind) {
            for (i = 0; i < sizeof kinds / sizeof *kinds; i++)
                if (same(w + 4, kinds[i]))
                    kind = kinds[i];
            if (!kind)
                stop(1, "In dieses Dateisystem kann CONVERT nicht umwandeln.\n");
        } else
            d = 100;
        *p = c;
        if (d == 100)
            break;
    }
    if (d > 25 || !kind)
        stop(1, "Wandelt ein Laufwerk in ein anderes Dateisystem um, die Dateien bleiben erhalten.\n\n"
                "CONVERT X: /FS:Dateisystem [/NOEA] [/V] [/AUTO]\n\n"
                "  /FS:    FAT, FAT32, HPFS, NTFS, EXT2, EXT3 oder EXT4\n"
                "  /NOEA   auch, wenn dabei Verweise oder erweiterte Attribute verloren gehen\n"
                "  /V      jede Datei zeigen\n"
                "  /AUTO   alle Fragen mit Ja beantworten\n");
    h = DosQFSInfo(d, &fi);
    if (h == FAPI_ERR_NODRIVE || (!FAPI_FAILED(h) && fi.flags & FSI_NOMEDIA))
        stop(1, "Das Laufwerk gibt es nicht.\n");
    if (!FAPI_FAILED(h) && fi.flags & FSI_REMOTE)
        stop(1, "Nur Festplatten und Sticks lassen sich umwandeln.\n");
    if (!FAPI_FAILED(h) && same(fi.fsname, kind))
        stop(1, "Das Laufwerk hat dieses Dateisystem schon.\n");
    if (!FAPI_FAILED(h) && fi.disk && !DosDiskInfo(fi.disk - 1U, &di) && di.bsize > 512)
        stop(1, "CONVERT geht nur auf Platten mit Sektoren zu 512 Byte.\n");

    efi[0] = (char)('A' + d);
    if (kind[0] != 'F' && !DosSysInfo(&si) && same(si.bios_name, "UEFI") && !FAPI_FAILED(h = DosOpen(efi))) {
        DosClose(h);
        stop(1, "Von diesem Laufwerk startet der Rechner mit UEFI, es mu\xE1 FAT bleiben.\n");
    }
    l[9] = (char)('A' + d);
    puts(l);
    puts(kind);
    puts(". Die Dateien bleiben erhalten, eine\n"
         "Sicherung vorher ist trotzdem ratsam. Fortfahren (J/N)? ");
    if (!yes(autom))
        DosExit(3);

    cmd[0] = (char)('A' + d);
    add(cmd, ": /FS:");
    add(cmd, kind);
    add(cmd, what);
    h = d == 2 ? FAPI_ERR_INUSE : DosOpenDrive(d, DRV_OPEN_LOCK | DRV_OPEN_LBA);
    if (!FAPI_FAILED(h)) {
        DosClose(h);
        for (n = 0; cmd[n]; n++)
            args[n] = cmd[n];
        args[n] = 0;
        cmd[0] = 0;
        add(cmd, "C:\\DOS\\SYSTEM\\AUTOCONV.EXE ");
        add(cmd, args);
        if (DosExecPgm(cmd, EXEC_SYNC))
            stop(1, "AUTOCONV.EXE fehlt in C:\\DOS\\SYSTEM.\n");
        n = DosQChildRC();
        if (!n && DosQFSInfo(d, &fi))
            puts("Das Laufwerk ist nach dem n\x84" "chsten Neustart benutzbar.\n");
        DosExit(n);
    }
    if (h == FAPI_ERR_WP)
        stop(1, "Der Datentr\x84ger ist schreibgesch\x81tzt.\n");
    if (h != FAPI_ERR_INUSE)
        stop(1, "Das Laufwerk kann nicht ge\x94" "ffnet werden.\n");
    puts(d == 2 ? "Vom Laufwerk C: l\x84uft das System. Soll es beim n\x84" "chsten Neustart umgewandelt\n"
                  "werden (J/N)? " :
                  "Das Laufwerk kann nicht gesperrt werden, weil Dateien darauf ge\x94" "ffnet sind.\n"
                  "Soll es beim n\x84" "chsten Neustart umgewandelt werden (J/N)? ");
    if (!yes(autom))
        DosExit(3);
    add(cmd, "\r\n");
    for (n = 0; cmd[n]; n++)
        ;
    h = DosAppend("C:\\AUTOCONV.LST");
    i = FAPI_FAILED(h) ? 0 : DosWrite(h, cmd, n);
    if (!FAPI_FAILED(h) && DosClose(h))
        i = 0;
    if (i != n)
        stop(1, "C:\\AUTOCONV.LST kann nicht geschrieben werden.\n");
    puts("Das Laufwerk wird beim n\x84" "chsten Neustart umgewandelt.\n");
    DosExit(4);
}
