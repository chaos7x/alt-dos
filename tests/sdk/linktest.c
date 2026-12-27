/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * LINKTEST Verzeichnis - harte und symbolische Links auf ext2/ext3 (6.8,
 * FAPI_LINK, docs/EXT-SCHREIBEN.md "Links"). Legt in dem leeren
 * Verzeichnis Dateien und Links an und prueft Folgen, Loeschen, Umbenennen,
 * Schleifen und den Schutz offener Dateien; danach e2fsck -fn.
 */
#include "../../apps/fapi.h"
#include "../../apps/util.h"

static char args[FAPI_ARGLEN], base[FAPI_PATHLEN], a[FAPI_PATHLEN], b[FAPI_PATHLEN], t[FAPI_PATHLEN];
static char lng[120];
static unsigned bad, cnt;

static void ck(const char *was, int ok)
{
    cnt++;
    if (ok)
        return;
    bad++;
    puts("FEHLER: ");
    puts(was);
    puts("\r\n");
}

static char *P(char *o, const char *n)
{
    join(o, base, n, FAPI_PATHLEN);
    return o;
}

static int mk(const char *n, const char *txt)
{
    unsigned h = DosCreate(P(t, n));
    if (FAPI_FAILED(h))
        return 0;
    DosWrite(h, txt, slen(txt));
    return DosClose(h) == 0;
}

static int has(const char *n, const char *txt)
{
    static char r[64];
    unsigned h = DosOpen(P(t, n)), k;
    if (FAPI_FAILED(h))
        return 0;
    k = DosRead(h, r, sizeof(r) - 1);
    DosClose(h);
    if (k >= sizeof(r))
        return 0;
    r[k] = 0;
    return same(r, txt);
}

static int entry(const char *dir, const char *n, struct fapi_dirent *e)
{
    unsigned i;
    for (i = 0; DosFindEntry(e, i, dir) == 0; i++)
        if (same(e->name, n))
            return 1;
    return 0;
}

static unsigned sym(const char *ziel, const char *n) { return DosSymLink(ziel, P(b, n)); }

void main(void)
{
    static struct fapi_dirent e;
    static struct fapi_finfo fi;
    unsigned h, i;

    DosGetArgs(args);
    abs_path(skip(args), base);
    if (DosLinkCaps(base) != (LNKC_HARD | LNKC_SYM)) {
        puts("keine Links auf diesem Laufwerk\r\n");
        ck("SymLink ohne Faehigkeit", sym("X", "Y") == FAPI_ERROR);
        DosExit(2);
    }
    mk("eins.txt", "eins");
    DosMkDir(P(a, "dir"));
    mk("dir\\zwei.txt", "zwei");

    ck("sym rel", sym("eins.txt", "s1") == 0);
    ck("sym lesen", has("s1", "eins"));
    ck("readlink", DosReadLink(P(a, "s1"), b) == 0 && same(b, "eins.txt"));
    ck("readlink Datei", DosReadLink(P(a, "eins.txt"), b) == FAPI_ERROR);
    ck("sym da", sym("eins.txt", "s1") == FAPI_ERR_EXIST);
    ck("sym dir", sym("dir", "sd") == 0);
    ck("durch Link", has("sd\\zwei.txt", "zwei"));
    ck("is_dir Link", is_dir(P(a, "sd")));
    ck("Eintrag", entry(base, "sd", &e) && (e.attr & 0x50) == DIRA_LINK && !e.size);
    ck("Eintrag Datei", entry(base, "s1", &e) && (e.attr & 0x50) == DIRA_LINK && e.size == 4);
    ck("Aufzaehlen", entry(P(a, "sd"), "zwei.txt", &e));
    ck("sym ..", sym("..\\eins.txt", "dir\\hoch") == 0 && has("sd\\hoch", "eins"));
    ck("sym . ..", sym(".\\dir\\..\\dir\\hoch", "kette") == 0 && has("kette", "eins"));
    P(a, "dir\\zwei.txt");
    ck("sym abs", DosSymLink(a, P(b, "sabs")) == 0 && has("sabs", "zwei"));
    ck("abs Text", DosReadLink(P(a, "sabs"), b) == 0 && b[0] == '\\');
    ck("..\\.. ueber Stamm", sym("..\\..\\..\\..\\", "stamm") == 0 && is_dir(P(a, "stamm")));

    for (i = 0; i < 90; i++)            /* .\.\.\ ... dir\zwei.txt        */
        lng[i] = i & 1 ? '\\' : '.';
    lng[90] = 0;
    scat(lng, "dir\\zwei.txt", sizeof(lng));
    ck("sym lang", sym(lng, "slang") == 0 && has("slang", "zwei"));
    ck("lang Text", DosReadLink(P(a, "slang"), b) == 0 && same(b, lng));

    ck("haengend", sym("fehlt", "tot") == 0 && !has("tot", ""));
    ck("Eintrag tot", entry(base, "tot", &e) && (e.attr & 0x50) == DIRA_LINK && !e.size);
    ck("anlegen ueber tot", FAPI_FAILED(DosCreate(P(a, "tot"))));
    ck("Schleife", sym("rund2", "rund1") == 0 && sym("rund1", "rund2") == 0 &&
                   !has("rund1", "") && !is_dir(P(a, "rund1")));
    ck("Umlaut", sym("dir\\\x81" "bel", "ul") == 0 && DosReadLink(P(a, "ul"), b) == 0 &&
                 same(b, "dir\\\x81" "bel"));

    ck("schreiben durch", mk("s1", "neu") && has("eins.txt", "neu"));
    ck("bleibt Link", DosReadLink(P(a, "s1"), b) == 0);
    fi.mask = 1;
    fi.attr = 1;
    DosSetFInfo(P(a, "s1"), &fi);
    ck("RO nicht am Ziel", entry(base, "eins.txt", &e) && !(e.attr & 1));

    P(a, "eins.txt");
    ck("hart", DosHardLink(a, P(b, "h1")) == 0 && has("h1", "neu"));
    ck("hart da", DosHardLink(a, P(b, "h1")) == FAPI_ERR_EXIST);
    ck("hart dir", DosHardLink(P(a, "dir"), P(b, "h2")) == FAPI_ERR_DENIED);
    ck("hart fehlt", DosHardLink(P(a, "nix"), P(b, "h2")) == FAPI_ERROR);
    ck("hart schreiben", mk("h1", "hart") && has("eins.txt", "hart"));

    h = DosOpen(P(a, "eins.txt"));
    ck("offen: anlegen ueber h1", DosCreate(P(a, "h1")) == FAPI_ERR_INUSE);
    ck("offen: anlegen ueber s1", DosCreate(P(a, "s1")) == FAPI_ERR_INUSE);
    ck("offen: h1 loeschen", DosDelete(P(a, "h1")) == FAPI_ERR_INUSE);
    ck("offen: auch lesen", has("s1", "hart"));
    DosClose(h);
    ck("copy auf sich", copy_file(P(a, "eins.txt"), P(b, "s1")) != 0 && has("eins.txt", "hart"));

    ck("umbenennen", DosMove(P(a, "s1"), P(b, "s2")) == 0 && has("s2", "hart") && !has("s1", "hart"));
    ck("hart weg", DosDelete(P(a, "eins.txt")) == 0 && has("h1", "hart") && !has("s2", "hart"));
    ck("sym weg", DosDelete(P(a, "s2")) == 0);
    ck("rd Link", DosRmDir(P(a, "sd")) == 0 && has("dir\\zwei.txt", "zwei"));
    ck("sym lang weg", DosDelete(P(a, "slang")) == 0);
    sym(lng, "bleibt");                 /* fuer e2fsck                    */
    sym("dir", "dirlink");
    put_num(cnt, 0, 0);
    puts(" Pruefungen, ");
    put_num(bad, 0, 0);
    puts(" Fehler\r\n");
    DosExit(bad ? 1 : 0);
}
