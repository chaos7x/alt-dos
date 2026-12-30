/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DELTREE.EXE - Verzeichnis mit allem Inhalt loeschen (wie MS-DOS 6):
 *
 *   DELTREE [/Y] [Laufwerk:]Pfad [[Laufwerk:]Pfad ...]
 *
 * Auch versteckte, System- und schreibgeschuetzte Dateien. Pfade duerfen
 * * und ? enthalten (DELTREE C:\TEMP\*.*). Ohne /Y wird je Eintrag gefragt.
 */
#include "fapi.h"
#include "util.h"
#include "mnt.h"

static char args[FAPI_ARGLEN], spec[FAPI_PATHLEN], path[FAPI_PATHLEN];
static char dir[FAPI_PATHLEN], pat[FAPI_PATHLEN];
static int yes, errors;

static void unprotect(const char *p)
{
    static struct fapi_finfo fi;
    fi.mask = 1;
    fi.attr = 0;
    DosSetFInfo(p, &fi);
}

/* p blieb stehen: sagen, welcher Eintrag und warum */
static void failed(const char *p, unsigned rc)
{
    errors++;
    puts(p);
    puts(rc == FAPI_ERR_INUSE  ? ": wird gerade benutzt (offen oder aktuelles Verzeichnis).\r\n" :
         rc == FAPI_ERR_DENIED ? ": Zugriff verweigert oder nicht leer.\r\n" :
         rc == FAPI_ERR_WP     ? ": Datentr\x84ger ist schreibgesch\x81tzt.\r\n" :
                                 ": l\x84\xE1t sich nicht l\x94schen.\r\n");
}

/* Haengt an p ein Laufwerk? Dann bleibt es samt Inhalt stehen */
static int keep_mount(const char *p)
{
    if (mounted(p) != 1)
        return 0;
    puts(p);
    puts(": Laufwerk eingeh\x84ngt, bleibt erhalten.\r\n");
    errors++;
    return 1;
}

static int del(char *p, struct fapi_dirent *e, int what, int depth)
{
    unsigned rc;
    (void)depth;
    if (what == WT_DIR)
        return keep_mount(p) ? 0 : WT_DESCEND;
    if (what == WT_FILE) {
        if (e->attr & 0x07)
            unprotect(p);
        rc = DosDelete(p);
        if (FAPI_FAILED(rc)) {
            failed(p, rc);
            return 0;
        }
        return WT_REMOVED;
    }
    if (mounted(p))                         /* bleibt mit dem Laufwerk    */
        return 0;
    rc = DosRmDir(p);                       /* WT_LEAVE: Verzeichnis leer */
    if (FAPI_FAILED(rc)) {
        failed(p, rc);
        return 0;
    }
    return WT_REMOVED;
}

/* ein Eintrag (Datei oder Verzeichnis) mit Rueckfrage; 1 = geloescht */
static int remove_one(char *p, unsigned attr)
{
    unsigned rc;
    if ((attr & 0x10) && keep_mount(p))
        return 0;
    if (!yes) {
        puts(attr & 0x10 ? "Verzeichnis \"" : "Datei \"");
        puts(p);
        puts(attr & 0x10 ? "\" und alle Unterverzeichnisse l\x94schen? [J/N] "
                         : "\" l\x94schen? [J/N] ");
        if (!ask_yn())
            return 0;
    }
    puts(p);
    puts(" wird gel\x94scht...\r\n");
    if (attr & 0x10) {
        walk_tree(p, del);
        return !is_dir(p);
    }
    if (attr & 0x07)
        unprotect(p);
    rc = DosDelete(p);
    if (FAPI_FAILED(rc)) {
        failed(p, rc);
        return 0;
    }
    return 1;
}

void main(void)
{
    static struct fapi_dirent e;
    char *a, *b;
    unsigned n, any = 0;

    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a))
        if (a[0] == '/' && up(a[1]) == 'Y')
            yes = 1;
        else if (a[0] == '/' && a[1] == '?') {
            puts("L\x94scht ein Verzeichnis mit allen Dateien und Unterverzeichnissen.\r\n\r\n"
                 "DELTREE [/Y] [Laufwerk:]Pfad [[Laufwerk:]Pfad ...]\r\n\r\n"
                 "  /Y  ohne R\x81" "ckfrage\r\n");
            return;
        }
    for (a = skip(args); *a; a = next_word(a)) {
        if (a[0] == '/')
            continue;
        any = 1;
        word(a, spec, sizeof(spec));
        abs_path(spec, path);
        if (slen(path) <= 3) {
            puts("Das Stammverzeichnis wird nicht gel\x94scht.\r\n");
            continue;
        }
        if (!has_wild(path)) {
            if (DosReadLink(path, dir) == 0)
                remove_one(path, 0);        /* Link: nicht sein Ziel      */
            else if (is_dir(path))
                remove_one(path, 0x10);
            else if (!FAPI_FAILED(n = DosOpen(path))) {
                DosClose(n);
                remove_one(path, 0);
            } else {
                puts("Nicht gefunden - ");
                puts(spec);
                puts("\r\n");
            }
            continue;
        }
        scopy(dir, path, sizeof(dir));
        b = base_name(dir);
        scopy(pat, b, sizeof(pat));
        *b = 0;
        if (slen(dir) > 3)
            dir[slen(dir) - 1] = 0;
        for (n = 0; !FAPI_FAILED(DosFindEntry(&e, n, dir)); ) {
            if ((e.name[0] == '.' && (!e.name[1] || (e.name[1] == '.' && !e.name[2]))) || (e.attr & 0x08) || !match(e.name, pat)) {
                n++;
                continue;
            }
            join(path, dir, e.name, sizeof(path));
            if (!remove_one(path, e.attr))
                n++;
        }
    }
    if (!any) {
        puts("Syntax: DELTREE [/Y] [Laufwerk:]Pfad\r\n");
        DosExit(1);
    }
    DosExit(errors ? 1 : 0);
}
