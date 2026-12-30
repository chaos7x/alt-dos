/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * mkfx - baut aus einem Programmabbild (wlink) eine FX-Datei mit MZ-Stub
 * (include/fx.h). C-Fassung von tools/mkfx.py fuer das SDK (docs/SDK-
 * DDK.md): dieselben Argumente, dasselbe Ergebnis Byte fuer Byte
 * (build.sh vergleicht beide bei jedem Bau). Nur ANSI C:
 *
 *   Linux, Windows  cc -o mkfx mkfx.c
 *   DOS, DOS-Box    wcl -q -mh -bt=dos -fe=mkfx.exe mkfx.c
 *
 *   mkfx [--driver] [--lfn] [--gui [--text]] [--stack=N] [--bind=DSTUB.BIN,DSTUB.MAP]
 *        [--res=A.ICO,B.ICO] [--lang=EN=DATEI] STUB.BIN IMAGE.BIN IMAGE.MAP AUSGABE.EXE [STACK]
 *
 * Zahlen sind durchweg unsigned long und werden byteweise abgelegt, damit
 * weder int-Groesse noch Bytefolge des Rechners eine Rolle spielen. -mh
 * wegen der Felder ueber 64 KB.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned long u32;

#define MZ_HDR      64UL        /* Kopfgroesse, Stub beginnt danach        */
#define STUB_STACK  1536UL      /* Stack des DOS-Stubs                     */
#define FX_HDR      16UL        /* Version 1 (Treiber, "format raw")       */
#define FX_HDR2     18UL        /* Version 2 (Programme, IFS-Module)       */
#define FX_HDR2R    22UL        /* Version 2 mit Ressourcenteil            */
#define FILE_MAX    0xFF00UL    /* so viel liest der Kernel (FX_LOADMAX), dahinter nur Symbole */
#define FXR_ICON    1
#define FXR_LANG    2
#define MAXRES      64
#define MAXLANG     8           /* Sprachen (--lang)                       */
#define IMG_MAX     0x21000UL   /* Code und Daten je 64 KB + Kopf          */
#define STUB_MAX    0x10000UL

static u8 img[IMG_MAX];
static u8 stub[STUB_MAX];
static u8 cbuf[1024];           /* Kopierpuffer                            */
static const char *out_f;
static FILE *out;

static void die(const char *f, const char *msg, u32 a, u32 b)
{
    fprintf(stderr, "%s: ", f);
    fprintf(stderr, msg, a, b);
    fputc('\n', stderr);
    if (out) {                  /* nichts Halbes liegen lassen             */
        fclose(out);
        remove(out_f);
    }
    exit(1);
}

static FILE *xopen(const char *f, const char *mode)
{
    FILE *fp = fopen(f, mode);
    if (!fp)
        die(f, "nicht zu oeffnen", 0, 0);
    return fp;
}

static u32 load(const char *f, u8 *dst, u32 max)
{
    FILE *fp = xopen(f, "rb");
    u32 n = 0, i;
    size_t k;
    while ((k = fread(cbuf, 1, sizeof(cbuf), fp)) > 0) {
        if (n + k > max)
            die(f, "groesser als %lu Bytes", max, 0);
        for (i = 0; i < k; i++)
            dst[n++] = cbuf[i];
    }
    if (ferror(fp))
        die(f, "Lesefehler", 0, 0);
    fclose(fp);
    return n;
}

static u32 align16(u32 v) { return (v + 15) & ~15UL; }
static u32 rd16(const u8 *p) { return p[0] | ((u32)p[1] << 8); }
static void wr16(u8 *p, u32 v)
{
    if (v > 0xFFFFUL)
        die(out_f, "Wert %lu passt nicht in 16 Bit (Programm zu gross)", v, 0);
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}
static void wr32(u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

static void put(const u8 *p, u32 n)
{
    while (n--)
        if (fputc(*p++, out) == EOF)
            die(out_f, "Schreibfehler", 0, 0);
}
static void zeros(u32 n)
{
    while (n--)
        if (fputc(0, out) == EOF)
            die(out_f, "Schreibfehler", 0, 0);
}

/* ---- Watcom-Map --------------------------------------------------------- */
static int hexnum(const char *s, u32 *v)
{
    char *e;
    *v = strtoul(s, &e, 16);
    return *s && !*e;
}

/* naechste Zeile in Felder zerlegen -> Anzahl (hoechstens 6), -1 = Ende */
static char line[512];
static char *fld[6];
static int fields(FILE *fp)
{
    int n = 0;
    char *p;
    if (!fgets(line, sizeof(line), fp))
        return -1;
    for (p = strtok(line, " \t\r\n\f\v"); p && n < 6; p = strtok(NULL, " \t\r\n\f\v"))
        fld[n++] = p;
    return n;
}

/* Ende von DGROUP: groesstes Segmentende darin */
static u32 group_end(const char *mapf)
{
    FILE *fp = xopen(mapf, "r");
    u32 end = 0, a, l;
    int n;
    while ((n = fields(fp)) >= 0)
        if (n >= 5 && !strcmp(fld[2], "DGROUP") && hexnum(fld[3], &a) &&
            hexnum(fld[4], &l) && a + l > end)
            end = a + l;
    fclose(fp);
    return end;
}

/* Segment name in DGROUP -> 1 und Anfang/Groesse */
static int seg_range(const char *mapf, const char *name, u32 *a, u32 *l)
{
    FILE *fp = xopen(mapf, "r");
    int n, ok = 0;
    while (!ok && (n = fields(fp)) >= 0)
        ok = n >= 5 && !strcmp(fld[0], name) && !strcmp(fld[2], "DGROUP") &&
             hexnum(fld[3], a) && hexnum(fld[4], l);
    fclose(fp);
    return ok;
}

/* Gruppe aus einer Map von "format dos" -> 1 und linearer Anfang/Groesse */
static int group(const char *mapf, const char *name, u32 *off, u32 *len)
{
    FILE *fp = xopen(mapf, "r");
    int n, ok = 0;
    u32 s, o, l;
    char *c;
    while ((n = fields(fp)) >= 0)
        if (n == 3 && !strcmp(fld[0], name) && (c = strchr(fld[1], ':')) != NULL) {
            *c = 0;
            if (hexnum(fld[1], &s) && hexnum(c + 1, &o) && hexnum(fld[2], &l)) {
                *off = s * 16 + o;
                *len = l;
                ok = 1;
            }
        }
    fclose(fp);
    return ok;
}

/* ---- Ressourcenteil ------------------------------------------------------ */
static char *res[MAXRES];
static int nres;                /* Symbole, dahinter Sprachteile (tools/nls.py) */
static char *lang[MAXLANG];     /* "EN=DATEI"                              */
static int nlang;

static u32 icon_len(const char *f, int ico)
{
    static const u8 sig[4] = { 0, 0, 1, 0 };
    FILE *fp = xopen(f, "rb");
    long n;
    if (ico && (fread(cbuf, 1, 4, fp) != 4 || memcmp(cbuf, sig, 4)))
        die(f, "keine .ICO-Datei", 0, 0);
    fseek(fp, 0L, SEEK_END);
    n = ftell(fp);
    fclose(fp);
    return (u32)n;
}

/* "RS", Anzahl, Eintraege, dann die Dateien je auf Paragraph;
   (Sprachteile zuerst, res[0..nlang-1]); schreiben = 0: nur die Groesse,
   *lend = Ende der Sprachteile */
static u32 res_part(int schreiben, u32 *lend)
{
    u32 off = align16(4 + 12UL * nres), pos = off, n;
    u8 e[12];
    size_t k;
    FILE *fp;
    int i;
    if (schreiben) {
        wr16(e, 0x5352);
        wr16(e + 2, nres);
        put(e, 4);
    }
    for (i = 0; i < nres; i++) {
        k = i >= nlang;                 /* sonst Sprachteil                */
        n = icon_len(res[i], (int)k);
        if (schreiben) {
            wr16(e, k ? FXR_ICON : FXR_LANG);
            wr16(e + 2, k ? (u32)(i - nlang) : (u32)(u8)lang[i][0] |
                                               (u32)(u8)lang[i][1] << 8);
            wr32(e + 4, pos);
            wr32(e + 8, n);
            put(e, 12);
        }
        pos += align16(n);
        if (!k && lend)
            *lend = pos;
    }
    if (schreiben) {
        zeros(off - (4 + 12UL * nres));
        for (i = 0; i < nres; i++) {
            fp = xopen(res[i], "rb");
            n = 0;
            while ((k = fread(cbuf, 1, sizeof(cbuf), fp)) > 0) {
                put(cbuf, k);
                n += k;
            }
            fclose(fp);
            zeros(align16(n) - n);
        }
    }
    return pos;
}

static void usage(void)
{
    fputs("mkfx [--driver] [--lfn] [--gui [--text]] [--stack=N] [--bind=STUB.BIN,STUB.MAP]\n"
          "     [--res=A.ICO,B.ICO] [--lang=EN=DATEI] STUB.BIN IMAGE.BIN IMAGE.MAP AUSGABE.EXE [STACK]\n",
          stderr);
    exit(1);
}

int main(int argc, char **argv)
{
    char *arg[5], *bind = NULL, *dmap = NULL, *p;
    const char *image_f, *map_f, *name;
    int na = 0, i, driver = 0, lfn = 0, gui = 0, text = 0, gap = 0, have = 0;
    u32 stack = 0, len, stub_len, code = 0, entry = 0, bss, total, tail = 0;
    u32 fx_off, fx_hdr, image_off, size, res_off = 0, minalloc, sp, k, v;
    u32 doff, dlen, coff, clen, ba, bl, ia, il;
    u8 mz[64], fx[32];

    for (i = 1; i < argc; i++) {
        p = argv[i];
        if (strncmp(p, "--", 2)) {
            if (na < 5)
                arg[na++] = p;
        } else if (!strcmp(p, "--driver"))
            driver = 1;
        else if (!strcmp(p, "--lfn"))
            lfn = 1;
        else if (!strcmp(p, "--gui"))
            gui = 1;
        else if (!strcmp(p, "--text"))
            text = 1;
        else if (!strncmp(p, "--stack=", 8)) {
            stack = strtoul(p + 8, NULL, 10);
            have = 1;
        } else if (!strncmp(p, "--bind=", 7)) {
            bind = p + 7;
            dmap = strchr(bind, ',');
            if (!dmap)
                usage();
            *dmap++ = 0;
        } else if (!strncmp(p, "--res=", 6)) {
            for (p = strtok(p + 6, ","); p; p = strtok(NULL, ",")) {
                if (nres == MAXRES)
                    die(p, "mehr als %lu Symbole", MAXRES, 0);
                res[nres++] = p;
            }
        } else if (!strncmp(p, "--lang=", 7)) {
            p += 7;
            if (strlen(p) < 4 || p[2] != '=')
                usage();
            if (nlang == MAXLANG)
                die(p, "mehr als %lu Sprachen", MAXLANG, 0);
            lang[nlang++] = p;
        } else
            usage();
    }
    if (nres + nlang > MAXRES)
        die("--lang", "mehr als %lu Ressourcen", MAXRES, 0);
    memmove(res + nlang, res, nres * sizeof(res[0]));   /* Sprachen vorn  */
    for (i = 0; i < nlang; i++)
        res[i] = lang[i] + 3;
    nres += nlang;
    if (na < 4)
        usage();
    image_f = arg[1];
    map_f = arg[2];
    out_f = arg[3];
    if (!have)
        stack = na > 4 ? strtoul(arg[4], NULL, 10) : driver ? 0 : 2048;

    stub_len = load(bind ? bind : arg[0], stub, STUB_MAX);
    if (bind) {                 /* + BSS und Stack des Stubs (schon null)  */
        k = group_end(dmap);
        if (k > stub_len)
            stub_len = k;
        stub_len = align16(stub_len + STUB_STACK);
        if (stub_len > STUB_MAX)
            die(bind, "Stub mit BSS und Stack groesser als 64 KB", 0, 0);
    }

    len = load(image_f, img, IMG_MAX);
    if (len >= 10 && img[0] == 'M' && img[1] == 'Z') {
        /* Version 2: wlink "format dos" - Kopf ab, Code (CGROUP) ab 0,
           Daten (DGROUP) ab dem naechsten Paragraphen */
        if (rd16(img + 6))
            die(image_f, "%lu Segment-Relokationen (seg-Bezug im Programm?)",
                rd16(img + 6), 0);
        k = rd16(img + 8) * 16;
        if (k > len)
            die(image_f, "MZ-Kopf groesser als die Datei", 0, 0);
        len -= k;
        for (v = 0; v < len; v++)
            img[v] = img[v + k];
        if (!group(map_f, "DGROUP", &doff, &dlen))
            die(image_f, "keine DGROUP in der Map", 0, 0);
        if (!group(map_f, "CGROUP", &coff, &clen))
            clen = 0;
        code = doff;
        if ((code & 15) || code < clen)
            die(image_f, "DGROUP liegt nicht hinter dem Code", 0, 0);
        if (code > 0x10000UL)
            die(image_f, "Code %lu Bytes, mehr als 64 KB", code, 0);
        for (; len < code; len++)
            img[len] = 0;
        k = len - code;                         /* initialisierte Daten   */
        bss = dlen > k ? dlen - k : 0;
        total = k + bss + stack;
        if (total > 0x10000UL)
            die(image_f, "Code %lu oder Daten + BSS + Stack %lu Bytes, mehr als 64 KB",
                code, total);
    } else {
        k = group_end(map_f);
        bss = k > len ? k - len : 0;
        /* Treiber mit Startcode (ITEXT hinter dem BSS, docs/INIT-
           SEGMENT.md): die BSS-Nullen nicht in die Datei (FX_FLAG_GAP) */
        if (driver && seg_range(map_f, "_BSS", &ba, &bl) &&
            seg_range(map_f, "ITEXT", &ia, &il) && ba < len) {
            if (ia + il > ba + bl && il) {
                bss = ia - ba;
                for (v = 0; ia + v < len; v++)
                    img[ba + v] = img[ia + v];
                len = ba + v;
                entry = ba;
                gap = 1;
            } else {                            /* kein Startcode         */
                bss = k > ba ? k - ba : 0;
                len = ba;
            }
        }
        total = len + bss + stack;
        if (total > 0x10000UL)
            die(image_f, "Abbild + BSS + Stack = %lu Bytes, mehr als 64 KB", total, 0);
    }
    if (nres && !code)
        die(out_f, "Ressourcen nur in Version 2", 0, 0);

    fx_hdr = code ? (nres ? FX_HDR2R : FX_HDR2) : FX_HDR;
    fx_off = align16(MZ_HDR + stub_len);
    if (bind)
        wr16(stub + 2, fx_off - MZ_HDR);
    /* Paragraph (DOS-Stub); Treiber mit Platz fuer res_off (nls.py drv)  */
    image_off = align16(fx_off + (driver ? FX_HDR2R : fx_hdr));
    size = image_off + len;
    if (nres) {
        u32 lend = 0;
        tail = res_part(0, &lend);
        res_off = align16(size);
        if (res_off + lend > FILE_MAX)
            die(out_f, "mit Sprachen %lu Bytes, der Kernel laedt hoechstens %lu",
                res_off + lend, FILE_MAX);
    }

    memset(fx, 0, sizeof(fx));
    fx[0] = 'C';
    fx[1] = 'H';
    wr16(fx + 2, code ? 2 : 1);
    wr16(fx + 4, image_off);
    wr16(fx + 6, len);
    wr16(fx + 8, bss);
    wr16(fx + 10, stack);
    wr16(fx + 12, entry);
    wr16(fx + 14, (driver ? 1 : 0) | (lfn ? 2 : 0) | (bind ? 4 : 0) |
                  (gap ? 8 : 0) | (gui ? 16 : 0) | (nres ? 32 : 0) | (text ? 64 : 0));
    if (code) {
        wr16(fx + 16, code);
        if (nres)
            wr32(fx + 18, res_off);
    }

    if (bind) {                 /* DOS: Platz fuer das Datensegment (V2)  */
        k = image_off - MZ_HDR + (code ? code + total : 0x10000UL);
        v = size - MZ_HDR;      /* bzw. das ganze 64-KB-Segment           */
        minalloc = k > v ? (k - v + 15) / 16 : 0;
        sp = stub_len;
    } else {
        minalloc = 0x10;
        sp = 0x100 + size - MZ_HDR;
    }
    memset(mz, 0, sizeof(mz));
    mz[0] = 'M';
    mz[1] = 'Z';
    wr16(mz + 2, size % 512);           /* Bytes auf letzter Seite        */
    wr16(mz + 4, (size + 511) / 512);   /* Seiten                         */
    wr16(mz + 8, MZ_HDR / 16);          /* Kopf in Paragraphen            */
    wr16(mz + 10, minalloc);
    wr16(mz + 12, 0xFFFFUL);
    wr16(mz + 16, sp);                  /* SS = 0, CS:IP = Stub           */
    wr16(mz + 24, 0x40);                /* Relokationstabelle             */
    wr32(mz + 0x3C, fx_off);

    out = xopen(out_f, "wb");
    put(mz, MZ_HDR);
    put(stub, stub_len);
    zeros(fx_off - MZ_HDR - stub_len);
    put(fx, fx_hdr);
    zeros(image_off - fx_off - fx_hdr);
    put(img, len);
    if (nres) {
        k = res_off - size;
        zeros(k);
        res_part(1, 0);
        tail += k;
    }
    if (fclose(out)) {
        out = NULL;
        die(out_f, "Schreibfehler", 0, 0);
    }

    for (name = p = arg[3]; *p; p++)
        if (*p == '/' || *p == '\\')
            name = p + 1;
    printf("  %-12s ", name);
    if (code)
        printf("Code %5lu, ", code);
    printf("Daten %5lu, BSS %5lu, Stack %5lu -> %5lu Bytes", len - code, bss, stack, total);
    if (bind)
        printf(", DOS-Stub %lu", stub_len);
    if (nres)
        printf(", %d Symbol(e) %lu Bytes", nres, tail);
    printf("\n");
    return 0;
}
