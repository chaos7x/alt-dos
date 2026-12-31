/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CODECS.EXE - Dateileser und Dekoder anmelden (6.9, docs/CODEC.md
 * "Codec-Dienst")
 *
 *   CODECS                    zeigt, was es gibt
 *   CODECS /ADD Datei [...]   meldet ein Modul an; Kennungen bzw. Endungen
 *                             nennt es selbst, dahinter stehen eigene
 *   CODECS /OFF Datei         schaltet ein Modul ab
 *   CODECS /DEL Datei         nimmt die eigene Zeile wieder heraus
 *
 * Die Liste aendert codedit.c (auch fuer das Fenster CTLCODEC.EXE).
 */
#include "fapi.h"
#include "util.h"
#include "codedit.h"

static char args[FAPI_ARGLEN], w[FAPI_PATHLEN], what[64];

static void out(const char *s) { DosWrite(STDOUT, s, slen(s)); }
static void fail(const char *a, const char *b)
{
    out("CODECS: ");
    out(a);
    out(b);
    out("\r\n");
    DosExit(1);
}
static void pad(const char *s, unsigned n)
{
    unsigned k = slen(s);
    out(s);
    do
        out(" ");
    while (++k < n);
}

static void show(char kind)
{
    static const char *const st[] = { "abgeschaltet", "fehlt", "angemeldet", "mitgeliefert" };
    unsigned i;
    for (i = 0; i < cs_nmod; i++) {
        if (cs_mods[i].kind != kind || (!cs_mods[i].own && ce_state(i) == CES_MISSING))
            continue;                   /* z. B. nicht von der CD eingerichtet */
        out("  ");
        pad(cs_mods[i].file, 14);
        pad(st[ce_state(i)], 14);
        out(cs_mods[i].what);
        out("\r\n");
    }
}

static void check(int r)
{
    switch (r) {
    case CE_OPEN:  fail("Datei nicht gefunden - ", ce_path);
    case CE_TYPE:  fail("weder Dateileser noch Dekoder - ", ce_path);
    case CE_FULL:  fail("Liste voll", "");
    case CE_WRITE: fail("schreiben nicht m\x94glich - ", ce_path);
    case CE_REG:   fail("Registry: Eintrag nicht geschrieben", "");
    case CE_NAME:  fail("Datei fehlt (CODECS /? zeigt die Hilfe)", "");
    }
}

void main(void)
{
    char *a, op = 0;
    unsigned i;
    DosGetArgs(args);
    a = skip(args);
    if (*a == '/') {
        op = up(a[1]);
        if (!(op == 'A' || op == 'O' || op == 'D')) {
            out("CODECS - Dateileser und Dekoder f\x81r PLAY und den Medienplayer\r\n\r\n"
                "CODECS                    zeigt, was es gibt\r\n"
                "CODECS /ADD Datei [...]   Modul anmelden (*.RDR, *.COD); Endungen bzw.\r\n"
                "                          Kennungen nennt es selbst oder die Zeile\r\n"
                "CODECS /OFF Datei         Modul abschalten\r\n"
                "CODECS /DEL Datei         eigenen Eintrag entfernen\r\n\r\n"
                "Dateien ohne Pfad liegen in \\DOS\\SYSTEM.\r\n");
            DosExit(a[1] == '?' ? 0 : 1);
        }
        a = next_word(a);
    }
    cs_list();
    if (!op) {
        out("Dateileser\r\n");
        show('R');
        out("Dekoder\r\n");
        show('D');
        DosExit(0);
    }
    word(a, w, sizeof(w));
    if (!w[0])
        check(CE_NAME);
    for (i = 0; w[i]; i++)
        w[i] = up(w[i]);
    i = ce_find(w);
    if (op == 'D') {
        if (i == cs_nmod || !cs_mods[i].own)
            fail("kein eigener Eintrag - ", w);
        ce_cut(i);
    } else if (op == 'O') {
        if (i == cs_nmod)
            fail("nicht angemeldet - ", w);
        ce_off(i);
    } else {                            /* das Modul sagt selbst, was es kann */
        scopy(what, next_word(a), sizeof(what));
        check(ce_add(w, what));
    }
    check(ce_save());
    if (op == 'A') {
        out(w);
        out(": ");
        out(cs_mods[0].what);
        out("\r\n");
    }
    DosExit(0);
}
