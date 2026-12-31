/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - Programmart einer Datei erkennen (KTEXT4). Einzige Stelle, die
 * Programmkoepfe unterscheidet; task_create fragt einmal je Start und
 * laedt dann ueber die Tabelle prog_art (kernel.c, docs/KERNEL.md
 * "Programmarten"). Eine neue Art bekommt eine Nummer PK_* (kern.h), hier
 * ihre Erkennung und dort eine Zeile.
 *
 * Endung: .COM und .BAT laufen immer in der DOS-Box, .IMG ist ein
 * Startabbild fuer sie. Alles andere entscheidet der Kopf: FX und NE unter
 * jeder Endung, sonst ist nur eine .EXE ein DOS-Programm (auch PE: dort
 * laeuft ihr DOS-Teil). Was uebrig bleibt, geht an den FX-Lader, der mit
 * EXEC_ERR_NOTFOUND bzw. EXEC_ERR_FORMAT ablehnt.
 */
#include "kern.h"
#include "ifs.h"
#include "../include/fx.h"
#include "k2.h"

extern struct ifs_file dk_f;            /* kernel.c, Kontext je Task      */
extern unsigned char dk_hb[64];
extern unsigned char dos_session;

static int ext_is(const char *e, char a, char b, char c)
{
    return e[0] == '.' && e[1] == a && e[2] == b && e[3] == c;
}

static unsigned kind(unsigned dos);

unsigned __far prog_kind(int drive, const char *path)
{
    unsigned n, dos = PK_FX;
    const char *e;

    for (n = 0; path[n]; n++)
        ;
    if (n > 4) {
        e = path + n - 4;
        if (ext_is(e, 'C', 'O', 'M') || ext_is(e, 'B', 'A', 'T'))
            return PK_DOS;
        if (ext_is(e, 'I', 'M', 'G'))
            return PK_IMG;
        if (ext_is(e, 'E', 'X', 'E'))
            dos = PK_DOS;
    }
    if (ifs_open(drive, path, &dk_f))
        return PK_FX;
    n = kind(dos);
    ifs_close(&dk_f);                   /* Netzlaufwerk: Handle am Server */
    return n;
}

/* ELF: ein Programm mit Fenstern hat einen Abschnitt, der mit "ATS1" und einer
   1 beginnt (.atdos, kernel7/mksym.py). Jeder Abschnittskopf nennt bei 16 die
   Stelle in der Datei */
static unsigned elf_kind(void)
{
    unsigned long at = *(unsigned long *)(dk_hb + 32), off;
    unsigned n = *(unsigned *)(dk_hb + 48);

    if (*(unsigned *)(dk_hb + 46) != 40 || n > 64)
        return PK_ELF;
    for (; n; n--, at += 40) {
        if (at > dk_f.size || ifs_read(&dk_f, at + 16, KDATA, (unsigned)dk_hb, 4) != 4)
            break;
        off = *(unsigned long *)dk_hb;
        if (off && off < dk_f.size && ifs_read(&dk_f, off, KDATA, (unsigned)dk_hb, 8) == 8 &&
            *(unsigned long *)dk_hb == 0x31535441UL && *(unsigned long *)(dk_hb + 4) == 1)
            return PK_ELFW;
    }
    return PK_ELF;
}

/* Kopf der offenen Datei dk_f; dos = Art, wenn sie kein FX/NE ist */
static unsigned kind(unsigned dos)
{
    unsigned n, fx;

    if (ifs_read(&dk_f, 0, KDATA, (unsigned)dk_hb, 64) != 64)
        return dos;
    /* ELF, 32 Bit, i386, feste Adresse: FAPI32-Programm der 7.x, der Wirt
       FAPI32S.EXE startet es, eins mit Fenstern FAPI32W.EXE (docs/FAPI32S.md) */
    if (dk_hb[0] == 0x7F && dk_hb[1] == 'E' && dk_hb[2] == 'L' && dk_hb[3] == 'F')
        return dk_hb[4] == 1 && dk_hb[5] == 1 && dk_hb[16] == 2 && dk_hb[18] == 3 &&
               !dk_hb[19] ? elf_kind() : PK_FX;
    if (dk_hb[0] != 'M' || dk_hb[1] != 'Z')
        return dos;
    fx = dk_hb[0x3C] | (dk_hb[0x3D] << 8);
    if ((unsigned long)fx + 2 > dk_f.size ||
        ifs_read(&dk_f, fx, KDATA, (unsigned)dk_hb, 2) != 2)
        return dos;
    if (dk_hb[0] == FX_SIG0 && dk_hb[1] == FX_SIG1)
        return PK_FX;
    if (dk_hb[0] != 'N' || dk_hb[1] != 'E')
        return dos;
    /* NE (OS/2 1.x, Win16). Gebunden (Family API, NEBOUND 0800h im NE-Kopf,
       keine DLL): OS/2-1.x-Schicht, fehlt ein Import oder mit BOUND=BOX der
       DOS-Teil in der Box (docs/OS2-1X.md). Borlands DPMI-Programme sind
       NE-Dateien, aber DOS-Programme (ne_dos in neload.c) */
    n = dos == PK_DOS ? ne_dos(&dk_f, fx, dk_hb) : 0;
    if (n & 1)
        return PK_DOS;
    if (n & 2)
        return dos_session & DS_BOUNDBOX ? PK_DOS : PK_NE | PK_BOUND;
    return PK_NE;
}
