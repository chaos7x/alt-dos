/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * REG.EXE - Registrierungsdatenbank bearbeiten, Bedienung wie REG von NT:
 *
 *   REG QUERY  Schluessel [/v Name | /ve] [/s]
 *   REG ADD    Schluessel [/v Name | /ve] [/t Typ] [/s Trenner] [/d Daten] [/f]
 *   REG DELETE Schluessel [/v Name | /ve | /va] [/f]
 *   REG IMPORT Datei.REG
 *   REG EXPORT Schluessel Datei.REG [/y]
 *   REG FLUSH                 (AT-DOS: alles sofort schreiben)
 *
 * Schluessel mit Hauptschluessel vorn: HKLM, HKCU, HKCR, HKU, HKCC oder
 * ausgeschrieben (HKEY_LOCAL_MACHINE\...). Spricht den Dienst REGSRV.EXE
 * ueber apps/regcli.c. Eigener Code.
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"
#include "regcli.h"

typedef unsigned char  BYTE;
typedef unsigned short WORD;
typedef unsigned long  DWORD;

WORD rc_to_u(BYTE c);
BYTE rc_from_u(WORD c);

static char args[FAPI_ARGLEN], keyp[512], vname[260], tname[24], dtext[FAPI_ARGLEN], sep[4];
static char file[FAPI_PATHLEN], nbuf[260];
static WORD dsel;                       /* Daten eines Werts (64 KB)     */
#define DATA ((BYTE __far *)MK_FP(dsel, 0))
static BYTE o_v, o_ve, o_va, o_s, o_f, o_t, o_d, o_y, o_sep;

static void out(const char *s) { puts(s); }
static void nl(void) { puts("\r\n"); }

static void out_hex(DWORD v, int dig)
{
    char b[9];
    int i;
    for (i = dig - 1; i >= 0; i--, v >>= 4)
        b[i] = "0123456789ABCDEF"[(WORD)v & 15];
    b[dig] = 0;
    puts(b);
}

static void fail(const char *m, int rc)
{
    puts("FEHLER: ");
    puts(m);
    nl();
    DosExit(rc);
}

static void err(long e)
{
    switch (e) {
    case ERROR_SERVICE_NOT_ACTIVE:
        fail("Der Dienst REGSRV laesst sich nicht starten.", 1);
    case ERROR_FILE_NOT_FOUND:
        fail("Der angegebene Registrierungsschluessel bzw. -wert wurde nicht gefunden.", 1);
    case ERROR_ACCESS_DENIED:
        fail("Zugriff verweigert (Schluessel hat Unterschluessel oder ist geschuetzt).", 1);
    case ERROR_BADKEY:
        fail("Ungueltiger Schluesselname (HKLM, HKCU, HKCR, HKU, HKCC vorn).", 1);
    case ERROR_OUTOFMEMORY:
        fail("Zu wenig Speicher im Dienst.", 1);
    case ERROR_CANTWRITE:
        fail("Lese- oder Schreibfehler auf dem Datentr\x84ger.", 1);
    }
    fail("Ungueltiger Parameter.", 1);
}

/* ---- Typen ------------------------------------------------------------- */
static const char *tnames[] = {
    "REG_NONE", "REG_SZ", "REG_EXPAND_SZ", "REG_BINARY", "REG_DWORD",
    "REG_DWORD_BIG_ENDIAN", "REG_LINK", "REG_MULTI_SZ", 0, 0, 0, "REG_QWORD"
};
static void out_type(DWORD t)
{
    if (t < 12 && tnames[(WORD)t])
        out(tnames[(WORD)t]);
    else {
        out("0x");
        out_hex(t, 8);
    }
}

static int type_of(const char *s, DWORD *t)
{
    WORD i;
    for (i = 0; i < 12; i++)
        if (tnames[i] && same(s, tnames[i])) {
            *t = i;
            return 0;
        }
    return -1;
}

/* Wert wie REG von NT ausgeben */
static void out_val(const char *name, DWORD t, DWORD len)
{
    WORD i, n = (WORD)len;
    out("    ");
    out(*name ? name : "(Standard)");
    out("    ");
    out_type(t);
    out("    ");
    if (t == REG_SZ || t == REG_EXPAND_SZ || t == REG_MULTI_SZ || t == REG_LINK) {
        char c[2];
        c[1] = 0;
        for (i = 0; i + 1 < n; i += 2) {
            WORD w = DATA[i] | (DATA[i + 1] << 8);
            if (!w) {
                if (t != REG_MULTI_SZ || i + 2 >= n)
                    break;
                if (i + 3 < n && !(DATA[i + 2] | DATA[i + 3]))
                    break;
                out("\\0");
                continue;
            }
            c[0] = (char)rc_from_u(w);
            out(c);
        }
    } else if (t == REG_DWORD && n == 4) {
        out("0x");
        out_hex(*(DWORD __far *)DATA, 1 + (*(DWORD __far *)DATA > 15) +
                (*(DWORD __far *)DATA > 255) + (*(DWORD __far *)DATA > 4095) +
                (*(DWORD __far *)DATA > 0xFFFFUL) + (*(DWORD __far *)DATA > 0xFFFFFUL) +
                (*(DWORD __far *)DATA > 0xFFFFFFUL) + (*(DWORD __far *)DATA > 0xFFFFFFFUL));
    } else if (t == REG_QWORD && n == 8) {
        out("0x");
        out_hex(*(DWORD __far *)(DATA + 4), 8);
        out_hex(*(DWORD __far *)DATA, 8);
    } else
        for (i = 0; i < n; i++)
            out_hex(DATA[i], 2);
    nl();
}

/* ---- Schluessel ------------------------------------------------------- */
static HKEY_T open_key(const char *path, int mk)
{
    HKEY_T r, h;
    const char __far *rest;
    long e;
    if (rc_root(path, &r, &rest))
        err(ERROR_BADKEY);
    e = mk ? rc_create(r, rest, 0, 0, &h, 0) : rc_open(r, rest, 0, &h);
    if (e)
        err(e);
    return h;
}

static WORD shown;                      /* gezeigte Werte                */
static void show_vals(HKEY_T h, const char *path, int only, const char *which, int head)
{
    DWORD i, t, nl_, dl;
    for (i = 0; ; i++) {
        nl_ = sizeof(nbuf);
        dl = 65000UL;
        if (rc_enumval(h, i, nbuf, &nl_, &t, DATA, &dl))
            break;
        if (only && !(which ? same(nbuf, which) && slen(nbuf) == slen(which) : !nbuf[0]))
            continue;
        if (!head) {
            nl();
            out(path);
            nl();
            head = 1;
        }
        out_val(nbuf, t, dl);
        shown = 1;
    }
}

/* REG QUERY: ohne /s Werte und Unterschluessel, mit /s rekursiv */
#define DMAX 32
static void query(void)
{
    HKEY_T h = open_key(keyp, 0), hs[DMAX];
    WORD idx[DMAX], plen[DMAX], d = 0;
    if (!o_s) {
        DWORD i;
        show_vals(h, keyp, o_v || o_ve, o_v ? vname : 0, 0);
        if (o_v || o_ve) {
            if (!shown)
                err(ERROR_FILE_NOT_FOUND);
            return;
        }
        nl();
        for (i = 0; !rc_enumkey(h, i, nbuf, sizeof(nbuf), 0); i++) {
            out(keyp);
            out("\\");
            out(nbuf);
            nl();
        }
        return;
    }
    hs[0] = h;
    idx[0] = 0;
    plen[0] = slen(keyp);
    show_vals(h, keyp, o_v || o_ve, o_v ? vname : 0, 0);
    for (;;) {
        if (!rc_enumkey(hs[d], idx[d]++, nbuf, sizeof(nbuf), 0) && d + 1 < DMAX &&
            plen[d] + slen(nbuf) + 2 < sizeof(keyp)) {
            HKEY_T c;
            keyp[plen[d]] = '\\';
            scopy(keyp + plen[d] + 1, nbuf, sizeof(keyp) - plen[d] - 1);
            if (rc_open(hs[d], nbuf, 0, &c))
                continue;
            if (!o_v && !o_ve) {
                nl();
                out(keyp);
                nl();
            }
            show_vals(c, keyp, o_v || o_ve, o_v ? vname : 0, !o_v && !o_ve);
            d++;
            hs[d] = c;
            idx[d] = 0;
            plen[d] = slen(keyp);
            continue;
        }
        if (!d)
            break;
        d--;
        keyp[plen[d]] = 0;
    }
    if ((o_v || o_ve) && !shown)
        err(ERROR_FILE_NOT_FOUND);
}

static int hexd(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c |= 32;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Zahl dezimal oder 0x... -> v[0] unten, v[1] oben; was keine Zahl ist
   oder nicht in bits passt, wird abgelehnt */
static void num(const char *s, DWORD *v, int bits)
{
    WORD w[4], i, hex = 0, any = 0;
    DWORD c;
    int d;
    w[0] = w[1] = w[2] = w[3] = 0;
    if (s[0] == '0' && (s[1] | 32) == 'x')
        hex = 1, s += 2;
    for (; *s; s++, any = 1) {
        d = hexd(*s);
        if (d < 0 || (!hex && d > 9))
            break;
        c = d;
        for (i = 0; i < 4; i++) {
            c += hex ? (DWORD)w[i] << 4 : ((DWORD)w[i] << 3) + ((DWORD)w[i] << 1);
            w[i] = (WORD)c;
            c >>= 16;
        }
        if (c || (bits == 32 && (w[2] | w[3])))
            break;
    }
    if (!any || *s)
        fail("/d: keine g\x81ltige Zahl f\x81r diesen Typ.", 1);
    v[0] = w[0] | (DWORD)w[1] << 16;
    v[1] = w[2] | (DWORD)w[3] << 16;
}

static int ask(const char *q)
{
    puts(q);
    puts(" (J/N)? ");
    return ask_yn();
}

static void add(void)
{
    HKEY_T h;
    DWORD t = REG_SZ, len = 0, ex, q[2];
    WORD i, n;
    long e;
    if (o_t && type_of(tname, &t))
        fail("Unbekannter Typ (REG_SZ, REG_EXPAND_SZ, REG_MULTI_SZ, REG_DWORD, REG_QWORD, REG_BINARY, REG_NONE).", 1);
    n = slen(dtext);
    if (o_v || o_ve) {                  /* erst pruefen, dann anlegen    */
        if (t == REG_DWORD || t == REG_QWORD)
            num(o_d ? dtext : "0", q, t == REG_DWORD ? 32 : 64);
        else if (t == REG_BINARY || t == REG_NONE) {
            for (i = 0; i < n && hexd(dtext[i]) >= 0; i++)
                ;
            if (i < n || (n & 1))
                fail("/d: Hexbytes erwartet (zwei Ziffern je Byte).", 1);
        }
    }
    h = open_key(keyp, 1);
    if (!o_v && !o_ve) {
        out("Der Vorgang wurde erfolgreich beendet.");
        nl();
        return;
    }
    if (!o_f && !rc_query(h, o_v ? vname : "", &ex, 0, 0) &&
        !ask(o_v ? "Der Wert existiert schon. Ueberschreiben" : "Der Standardwert existiert schon. Ueberschreiben")) {
        out("Abgebrochen.");
        nl();
        return;
    }
    if (t == REG_SZ || t == REG_EXPAND_SZ || t == REG_MULTI_SZ) {
        WORD k = 0;
        char s = o_sep ? sep[0] : '\0';
        for (i = 0; i < n; i++) {
            WORD w = rc_to_u((BYTE)dtext[i]);
            if (t == REG_MULTI_SZ) {
                if (o_sep && dtext[i] == s)
                    w = 0;
                else if (!o_sep && dtext[i] == '\\' && dtext[i + 1] == '0') {
                    w = 0;
                    i++;
                }
            }
            ((WORD __far *)DATA)[k++] = w;
        }
        ((WORD __far *)DATA)[k++] = 0;
        if (t == REG_MULTI_SZ && k > 1)
            ((WORD __far *)DATA)[k++] = 0;
        len = 2 * k;
    } else if (t == REG_DWORD) {
        *(DWORD __far *)DATA = q[0];
        len = 4;
    } else if (t == REG_QWORD) {
        *(DWORD __far *)DATA = q[0];
        *(DWORD __far *)(DATA + 4) = q[1];
        len = 8;
    } else {                            /* REG_BINARY, REG_NONE: Hex     */
        for (i = 0; i + 1 < n; i += 2)
            DATA[i / 2] = (BYTE)(hexd(dtext[i]) << 4 | hexd(dtext[i + 1]));
        len = n / 2;
    }
    if ((e = rc_set(h, o_v ? vname : "", t, DATA, len)) != 0)
        err(e);
    out("Der Vorgang wurde erfolgreich beendet.");
    nl();
}

/* Schluessel mit allem darunter loeschen (Unterschluessel zuerst) */
static long del_tree(HKEY_T h)
{
    HKEY_T hs[DMAX];
    WORD d = 0;
    long e;
    hs[0] = h;
    for (;;) {
        HKEY_T c;
        if (!rc_enumkey(hs[d], 0, nbuf, sizeof(nbuf), 0)) {
            if (d + 1 >= DMAX || (e = rc_open(hs[d], nbuf, REG_OPTION_OPEN_LINK, &c)) != 0)
                return ERROR_ACCESS_DENIED;
            hs[++d] = c;
            continue;
        }
        if (!d)
            break;
        if ((e = rc_delkey(hs[d], "")) != 0)
            return e;
        d--;
    }
    return 0;
}

static void del(void)
{
    HKEY_T h = open_key(keyp, 0);
    long e;
    if (o_v || o_ve) {
        if (!o_f && !ask("Den Registrierungswert loeschen"))
            return;
        if ((e = rc_delval(h, o_v ? vname : "")) != 0)
            err(e);
    } else if (o_va) {
        DWORD t;
        if (!o_f && !ask("Alle Werte des Schluessels loeschen"))
            return;
        for (;;) {
            DWORD nl_ = sizeof(nbuf);
            if (rc_enumval(h, 0, nbuf, &nl_, &t, 0, 0))
                break;
            if ((e = rc_delval(h, nbuf)) != 0)
                err(e);
        }
    } else {
        HKEY_T r;
        const char __far *rest;
        /* sonst waere alles darunter weg, bevor der Dienst ablehnt */
        if (rc_root(keyp, &r, &rest) || !*rest)
            err(ERROR_ACCESS_DENIED);
        if (!o_f && !ask("Den Registrierungsschluessel mit allen Unterschluesseln loeschen"))
            return;
        if ((e = del_tree(h)) != 0 || (e = rc_delkey(h, "")) != 0)
            err(e);
    }
    out("Der Vorgang wurde erfolgreich beendet.");
    nl();
}

static int is_file(const char *p)
{
    WORD h = DosOpen(p);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}

static void abspath(char *p)
{
    char t[FAPI_PATHLEN];
    if (!abs_path(p, t))
        scopy(p, t, FAPI_PATHLEN);
}

static void usage(void)
{
    puts("REG - Registrierungsdatenbank (Dienst REGSRV)\r\n\r\n"
         "  REG QUERY  Schl\x81ssel [/v Name | /ve] [/s]\r\n"
         "  REG ADD    Schl\x81ssel [/v Name | /ve] [/t Typ] [/s Trenner] [/d Daten] [/f]\r\n"
         "  REG DELETE Schl\x81ssel [/v Name | /ve | /va] [/f]\r\n"
         "  REG IMPORT Datei.REG\r\n"
         "  REG EXPORT Schl\x81ssel Datei.REG [/y]\r\n"
         "  REG FLUSH  alles sofort schreiben\r\n\r\n"
         "Schl\x81ssel: HKLM, HKCU, HKCR, HKU, HKCC (auch ausgeschrieben) und Pfad,\r\n"
         "z. B. HKLM\\SYSTEM\\CurrentControlSet\\Services. Typen: REG_SZ, REG_EXPAND_SZ,\r\n"
         "REG_MULTI_SZ (Trenner \\0 oder /s), REG_DWORD, REG_QWORD, REG_BINARY, REG_NONE.\r\n");
}

/* Wort, auch in "..." */
static char *qword(char *p, char *out, unsigned max)
{
    unsigned n = 0;
    p = skip(p);
    if (*p == '"') {
        for (p++; *p && *p != '"'; p++)
            if (n + 1 < max)
                out[n++] = *p;
        if (*p == '"')
            p++;
    } else
        for (; *p && *p != ' '; p++)
            if (n + 1 < max)
                out[n++] = *p;
    out[n] = 0;
    return skip(p);
}

#define POL_CV "Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System"

void main(void)
{
    char cmd[12], w[16];
    char *p;
    long e;
    DosGetArgs(args);
    p = qword(args, cmd, sizeof(cmd));
    if (!cmd[0] || cmd[0] == '/') {
        usage();
        DosExit(cmd[0] ? 0 : 1);
    }
    rc_oem(1);
    dsel = DosAllocSeg(0);
    if (FAPI_FAILED(dsel))
        fail("Zu wenig Speicher.", 1);
    {   /* Gruppenrichtlinie wie NT: 1 sperrt REG, 2 laesst IMPORT zu
           (wie REGEDIT /S unter Windows) */
        DWORD d = rc_get_dword("HKCU\\" POL_CV, "DisableRegistryTools", 0);
        if (!d)
            d = rc_get_dword("HKLM\\" POL_CV, "DisableRegistryTools", 0);
        if (d && !(d == 2 && same(cmd, "IMPORT")))
            fail("Die Bearbeitung der Registrierung wurde vom Administrator "
                 "deaktiviert.", 1);
    }
    if (same(cmd, "FLUSH")) {
        if ((e = rc_flush()) != 0)
            err(e);
        out("Der Vorgang wurde erfolgreich beendet.");
        nl();
        DosExit(0);
    }
    if (same(cmd, "IMPORT")) {
        DWORD n;
        p = qword(p, file, sizeof(file));
        if (!file[0])
            fail("Dateiname fehlt.", 1);
        abspath(file);
        if ((e = rc_import(file, &n)) != 0)
            err(e);
        out("Der Vorgang wurde erfolgreich beendet.");
        nl();
        DosExit(0);
    }
    p = qword(p, keyp, sizeof(keyp));
    if (!keyp[0])
        fail("Schl\x81ssel fehlt.", 1);
    if (same(cmd, "EXPORT")) {
        p = qword(p, file, sizeof(file));
        if (!file[0])
            fail("Dateiname fehlt.", 1);
    }
    while (*p) {
        p = qword(p, w, sizeof(w));
        if (same(w, "/v")) { o_v = 1; p = qword(p, vname, sizeof(vname)); }
        else if (same(w, "/ve")) o_ve = 1;
        else if (same(w, "/va")) o_va = 1;
        else if (same(w, "/f")) o_f = 1;
        else if (same(w, "/y")) o_y = 1;
        else if (same(w, "/t")) { o_t = 1; p = qword(p, tname, sizeof(tname)); }
        else if (same(w, "/d")) { o_d = 1; p = qword(p, dtext, sizeof(dtext)); }
        else if (same(w, "/s")) {
            if (same(cmd, "ADD")) { o_sep = 1; p = qword(p, sep, sizeof(sep)); }
            else o_s = 1;
        } else
            fail("Ungueltiger Parameter.", 1);
    }
    if (same(cmd, "QUERY"))
        query();
    else if (same(cmd, "ADD"))
        add();
    else if (same(cmd, "DELETE"))
        del();
    else if (same(cmd, "EXPORT")) {
        HKEY_T h = open_key(keyp, 0);
        abspath(file);
        if (!o_y && is_file(file) && !ask("Die Datei existiert. Ueberschreiben"))
            DosExit(1);
        if ((e = rc_export(h, file)) != 0)
            err(e);
        out("Der Vorgang wurde erfolgreich beendet.");
        nl();
    } else {
        usage();
        DosExit(1);
    }
    DosExit(0);
}
