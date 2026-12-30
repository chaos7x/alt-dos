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
 * Schreibt \DOS\SYSTEM\CODECS.INI und, wenn REGSRV laeuft, denselben Wert
 * in die Registry (REGSRV fuehrt beide zusammen).
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"
#include "codstr.h"
#include "regcli.h"

#define CK "SYSTEM\\CurrentControlSet\\Control\\MediaCodecs"

static char args[FAPI_ARGLEN], w[FAPI_PATHLEN], line[160], full[FAPI_PATHLEN], old[2048];
static unsigned short mu[2048];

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
    unsigned i, h;
    const char *st;
    for (i = 0; i < cs_nmod; i++) {
        if (cs_mods[i].kind != kind)
            continue;
        cs_path(full, cs_mods[i].file);
        h = DosOpen(full);
        if (!FAPI_FAILED(h))
            DosClose(h);
        st = !cs_mods[i].what[0] ? "abgeschaltet" : FAPI_FAILED(h) ? "fehlt" :
             cs_mods[i].own ? "angemeldet" : "mitgeliefert";
        out("  ");
        pad(cs_mods[i].file, 14);
        pad(st, 14);
        out(cs_mods[i].what);
        out("\r\n");
    }
}

static void put_line(unsigned h, const struct cs_mod *m, unsigned *n)
{
    unsigned i;
    scopy(line, m->kind == 'R' ? "READER " : "DECODER ", sizeof(line));
    scat(line, m->file, sizeof(line));
    if (m->what[0]) {
        scat(line, " ", sizeof(line));
        scat(line, m->what, sizeof(line));
    }
    for (i = 0; line[i]; i++)
        if (*n < sizeof(mu) / 2 - 2)
            mu[(*n)++] = (unsigned char)line[i];
    mu[(*n)++] = 0;
    scat(line, "\r\n", sizeof(line));
    if (DosWrite(h, line, slen(line)) != slen(line))
        fail("schreiben nicht m\x94glich - ", full);
}

/* Kommentare der alten Datei, dann die eigenen Zeilen */
static void save(void)
{
    unsigned h, n = 0, i, a, u = 0;
    HKEY_T k;
    long r;
    cs_path(full, "CODECS.INI");
    h = DosOpen(full);
    if (!FAPI_FAILED(h)) {
        n = DosRead(h, old, sizeof(old) - 1);
        DosClose(h);
        if (FAPI_FAILED(n))
            n = 0;
    }
    h = DosCreate(full);
    if (FAPI_FAILED(h))
        fail("schreiben nicht m\x94glich - ", full);
    for (i = a = 0; i < n; i++)
        if (old[i] == '\n') {
            if (old[a] == ';')
                DosWrite(h, old + a, i + 1 - a);
            a = i + 1;
        }
    for (i = 0; i < cs_nmod; i++)
        if (cs_mods[i].own)
            put_line(h, &cs_mods[i], &u);
    mu[u++] = 0;
    if (FAPI_FAILED(DosClose(h)))
        fail("schreiben nicht m\x94glich - ", full);
    rc_nostart();
    if (!rc_avail())
        return;
    r = rc_create(HKEY_LOCAL_MACHINE, CK, 0, 0, &k, 0);
    if (!r) {
        r = rc_set(k, "Modules", REG_MULTI_SZ, (unsigned char __far *)mu, u * 2);
        rc_close(k);
    }
    if (r)
        fail("Registry: Eintrag nicht geschrieben", "");
}

static void cut(unsigned i)
{
    for (cs_nmod--; i < cs_nmod; i++)
        cs_mods[i] = cs_mods[i + 1];
}

void main(void)
{
    static struct rdr_info ri;
    static struct codec_head hd;
    struct cs_mod *m;
    char *a, op = 0, kind = 0;
    unsigned h, i;
    DosGetArgs(args);
    a = skip(args);
    if (*a == '/') {
        op = up(a[1]);
        if (!(op == 'A' || op == 'O' || op == 'D')) {
            out("CODECS - Dateileser und Dekoder f\x81r PLAY und die Medienwiedergabe\r\n\r\n"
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
    if (!w[0] || slen(w) >= sizeof(cs_mods[0].file))
        fail("Datei fehlt (CODECS /? zeigt die Hilfe)", "");
    for (i = 0; w[i]; i++)
        w[i] = up(w[i]);
    for (i = 0; i < cs_nmod && !same(cs_mods[i].file, w); i++)
        ;
    if (op == 'D') {
        if (i == cs_nmod || !cs_mods[i].own)
            fail("kein eigener Eintrag - ", w);
        cut(i);
        save();
        DosExit(0);
    }
    if (op == 'O') {
        if (i == cs_nmod)
            fail("nicht angemeldet - ", w);
        cs_mods[i].own = 1;
        cs_mods[i].what[0] = 0;
        save();
        DosExit(0);
    }
    /* /ADD: das Modul sagt selbst, was es ist und kann */
    cs_path(full, w);
    h = DosOpen(full);
    if (FAPI_FAILED(h))
        fail("Datei nicht gefunden - ", full);
    if (DosRead(h, &hd, sizeof(hd)) >= sizeof(hd) - 4 && hd.magic[0] == 'A' &&
        hd.magic[1] == 'T' && hd.magic[2] == 'C' && hd.magic[3] == 'D') {
        kind = 'D';
        hd.formats[sizeof(hd.formats) - 1] = 0;
        scopy(line, hd.formats, sizeof(line));
    }
    DosClose(h);
    if (!kind) {
        if (cs_rdinfo(full, &ri))
            fail("weder Dateileser noch Dekoder - ", full);
        kind = 'R';
        ri.exts[sizeof(ri.exts) - 1] = 0;
        scopy(line, ri.exts, sizeof(line));
    }
    a = next_word(a);
    if (*a)
        scopy(line, a, sizeof(line));
    if (i < cs_nmod)
        cut(i);
    if (cs_nmod == CS_NMOD)
        fail("Liste voll", "");
    for (i = cs_nmod++; i; i--)         /* das neueste geht vor              */
        cs_mods[i] = cs_mods[i - 1];
    m = &cs_mods[0];
    m->kind = kind;
    m->own = 1;
    scopy(m->file, w, sizeof(m->file));
    scopy(m->what, line, sizeof(m->what));
    save();
    out(w);
    out(": ");
    out(m->what);
    out("\r\n");
    DosExit(0);
}
