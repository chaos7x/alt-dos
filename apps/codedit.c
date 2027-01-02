/* SPDX-License-Identifier: GPL-2.0-or-later */
/* codedit.c - Liste der Dateileser und Dekoder aendern, siehe codedit.h */
#define FAPI_NO_IMPL
#include <i86.h>
#include "fapi.h"
#include "util.h"
#include "codedit.h"
#ifndef FAPI32
#include "regcli.h"
#endif

#define CK "SYSTEM\\CurrentControlSet\\Control\\MediaCodecs"

char ce_path[FAPI_PATHLEN];
static char line[224], old[2048];
static unsigned short mu[2048];

int ce_probe(const char *file, struct ce_info *ci)
{
    static struct rdr_info ri;
    static struct cs_rdr rd;
    static struct codec_head hd;
    unsigned h, n;
    cs_path(ce_path, file);
    ci->kind = 0;
    ci->name[0] = ci->what[0] = 0;
    ci->cpu = 386;
    ci->fpu = 0;
#ifdef FAPI32                           /* Dateileser stecken im Programm    */
    n = slen(file);
    if (n > 4 && same(file + n - 4, ".RDR"))
        goto reader;
#endif
    h = DosOpen(ce_path);
    if (FAPI_FAILED(h))
        return CE_OPEN;
    n = DosRead(h, &hd, sizeof(hd));
    DosClose(h);
    if (!FAPI_FAILED(n) && n >= CODEC_HEADMIN && hd.magic[0] == 'A' &&
        hd.magic[1] == 'T' && hd.magic[2] == 'C' && hd.magic[3] == 'D') {
        ci->kind = 'D';
        hd.name[sizeof(hd.name) - 1] = 0;
        hd.formats[sizeof(hd.formats) - 1] = 0;
        scopy(ci->name, hd.name, sizeof(ci->name));
        scopy(ci->what, hd.formats, sizeof(ci->what));
        if (hd.size >= CODEC_HEADMORE && n >= CODEC_HEADMORE && hd.more[0]) {
            hd.more[sizeof(hd.more) - 1] = 0;
            scat(ci->what, " ", sizeof(ci->what));
            scat(ci->what, hd.more, sizeof(ci->what));
        }
        ci->cpu = hd.cpu;
        ci->fpu = hd.flags & CF_FPU;
        return CE_OK;
    }
#ifdef FAPI32
reader:
#endif
    if (cs_rdload(&rd, ce_path, &ri))
        return CE_TYPE;
    ci->kind = 'R';
    ri.name[sizeof(ri.name) - 1] = 0;
    ri.exts[sizeof(ri.exts) - 1] = 0;
    scopy(ci->name, ri.name, sizeof(ci->name));
    scopy(ci->what, ri.exts, sizeof(ci->what));
    cs_rdfree(&rd);
    return CE_OK;
}

unsigned ce_find(const char *file)
{
    unsigned i;
    for (i = 0; i < cs_nmod && !same(cs_mods[i].file, file); i++)
        ;
    return i;
}

void ce_cut(unsigned i)
{
    for (cs_nmod--; i < cs_nmod; i++)
        cs_mods[i] = cs_mods[i + 1];
}

void ce_off(unsigned i)
{
    cs_mods[i].own = 1;
    cs_mods[i].what = "";
}

int ce_state(unsigned i)
{
    unsigned h;
    if (!cs_mods[i].what[0])
        return CES_OFF;
#ifdef FAPI32                           /* Dateileser stecken im Programm    */
    if (cs_mods[i].kind == 'R') {
        static struct rdr_info ri;
        static struct cs_rdr rd;
        if (cs_rdload(&rd, cs_mods[i].file, &ri))
            return CES_MISSING;
        cs_rdfree(&rd);
        return cs_mods[i].own ? CES_OWN : CES_STOCK;
    }
#endif
    cs_path(ce_path, cs_mods[i].file);
    h = DosOpen(ce_path);
    if (FAPI_FAILED(h))
        return CES_MISSING;
    DosClose(h);
    return cs_mods[i].own ? CES_OWN : CES_STOCK;
}

int ce_add(const char *file, const char *what)
{
    static struct ce_info ci;
    static char w[CS_WHAT];             /* gilt bis zum naechsten ce_add     */
    struct cs_mod *m;
    unsigned i;
    int r;
    if (!file[0] || slen(file) >= sizeof(cs_mods[0].file))
        return CE_NAME;
    r = ce_probe(file, &ci);
    if (r)
        return r;
    i = ce_find(file);
    if (i < cs_nmod)
        ce_cut(i);
    if (cs_nmod == CS_NMOD)
        return CE_FULL;
    for (i = cs_nmod++; i; i--)         /* das neueste geht vor              */
        cs_mods[i] = cs_mods[i - 1];
    m = &cs_mods[0];
    m->kind = ci.kind;
    m->own = 1;
    scopy(m->file, file, sizeof(m->file));
    scopy(w, what[0] ? what : ci.what, sizeof(w));
    m->what = w;
    return CE_OK;
}

static int put_line(unsigned h, const struct cs_mod *m, unsigned *n)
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
    return DosWrite(h, line, slen(line)) == slen(line);
}

/* Kommentare der alten Datei, dann die eigenen Zeilen */
int ce_save(void)
{
    unsigned h, n = 0, i, a, u = 0;
    int ok = 1;
#ifndef FAPI32
    HKEY_T k;
    long r;
#endif
    cs_path(ce_path, "CODECS.INI");
    h = DosOpen(ce_path);
    if (!FAPI_FAILED(h)) {
        n = DosRead(h, old, sizeof(old) - 1);
        DosClose(h);
        if (FAPI_FAILED(n))
            n = 0;
    }
    h = DosCreate(ce_path);
    if (FAPI_FAILED(h))
        return CE_WRITE;
    for (i = a = 0; i < n; i++)
        if (old[i] == '\n') {
            if (old[a] == ';')
                DosWrite(h, old + a, i + 1 - a);
            a = i + 1;
        }
    for (i = 0; i < cs_nmod; i++)
        if (cs_mods[i].own && !put_line(h, &cs_mods[i], &u))
            ok = 0;
    mu[u++] = 0;
    if (FAPI_FAILED(DosClose(h)) || !ok)
        return CE_WRITE;
#ifdef FAPI32                           /* 7.x: noch ohne Registry           */
    return CE_OK;
#else
    rc_nostart();
    if (!rc_avail())
        return CE_OK;
    r = rc_create(HKEY_LOCAL_MACHINE, CK, 0, 0, &k, 0);
    if (!r) {
        r = rc_set(k, "Modules", REG_MULTI_SZ, (unsigned char __far *)mu, u * 2);
        rc_close(k);
    }
    return r ? CE_REG : CE_OK;
#endif
}
