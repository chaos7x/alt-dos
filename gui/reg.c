/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Registrierungsdatenbank. Nach aussen wie Windows 3.1
 * (SHELL Ordinal 1-7: RegOpenKey, RegCreateKey, RegCloseKey, RegDeleteKey,
 * RegSetValue, RegQueryValue, RegEnumKey: nur HKEY_CLASSES_ROOT, je
 * Schluessel der unbenannte Wert als Zeichenkette). Eigener Code.
 * Gebraucht von OLE 2 (CLSID, TypeLib, Interface - Excel 5 und Word 6
 * finden ihre Typbibliotheken nur hier), Dateizuordnungen, OLE-1-Servern.
 *
 * Innen schon wie Windows 95/NT (fuer ein spaeteres Win32): ueber allem
 * ein unsichtbarer Wurzelknoten, darunter die Hauptschluessel
 * (HKEY_CLASSES_ROOT, seit 6.6 HKEY_LOCAL_MACHINE fuer die Einstellungen
 * der Oberflaeche selbst - RegGetDword/RegSetDword, nur fuer GUI.EXE und
 * eigene FX-Programme; Win16-Programme sehen weiter nur
 * HKEY_CLASSES_ROOT; HKEY_CURRENT_USER kommt mit Win32),
 * je Schluessel beliebig viele Werte mit Name, Typ und Daten (v_*). Der
 * Wert von Windows 3.1 ist der unbenannte vom Typ REG_SZ.
 *
 * Ablage: Textdatei %WINDIR%\ATREG.REG im Format von REGEDIT4
 * ("[HKEY_CLASSES_ROOT\pfad]", dann @="wert", "Name"="text",
 * "Name"=dword:0000002a, "Name"=hex(n):01,02,...) - lesbar und mit EDIT zu
 * bearbeiten. Gelesen werden beide Formate, auch das von REGEDIT 3.1
 * ("HKEY_CLASSES_ROOT\pfad = wert"). Fehlt die Datei, wird eine REG.DAT von
 * Windows 3.1 uebernommen (nur gelesen; Format nach der Beschreibung in
 * Wine 20020228 misc/registry.c, Tor Sjoewall, nachgelesen, Code eigen).
 * Geschrieben wird, wenn sich etwas geaendert hat: spaetestens 2 s danach
 * aus der Hauptschleife (reg_idle) und am Ende der GUI.
 *
 * Einlesen von .REG-Dateien wie "REGEDIT /S datei.reg": GUI /REG datei.reg
 * (reg_import), so laesst sich z. B. OLE2.REG/EXCEL5.REG eintragen, wie es
 * SETUP taete.
 *
 * Dienst (6.6, docs/REGISTRY.md Stufe 1): laeuft REGSRV.EXE, gehen alle
 * Aufrufe ueber apps/regcli.c dorthin (HKEY_CLASSES_ROOT = HKLM\SOFTWARE\
 * Classes wie NT, RegSetDword/RegGetDword mit vollem Pfad); der eigene
 * Baum und ATREG.REG bleiben nur der Rueckfall ohne Dienst.
 *
 * Speicher: Knoten (struct rn, 10 Byte) und Werte (struct rv, 10 Byte) in
 * je einem Segment, Namen und Daten in einem dritten (mit 0 dahinter,
 * Stelle 0 = keiner); wird es voll, wird es zusammengeschoben. Handles =
 * Knotennummer + 2 (0 und 1 = HKEY_CLASSES_ROOT).
 */
#include "gui.h"

#define ERROR_SUCCESS       0L
#define ERROR_BADDB         1L
#define ERROR_BADKEY        2L
#define ERROR_CANTOPEN      3L
#define ERROR_CANTWRITE     5L
#define ERROR_OUTOFMEMORY   6L
#define ERROR_INVALID_PARAMETER 7L
#define ERROR_NO_MORE_ITEMS 259L

#define REG_SZ          1
#define REG_EXPAND_SZ   2
#define REG_BINARY      3
#define REG_DWORD       4

#define NNODE   6000u                   /* 60.000 Byte                   */
#define NVAL    6000u
#define PMAX    65000u                  /* Namen und Daten               */
#define NONE    0xFFFFu
#define FREE    0xFFFEu                 /* parent eines freien Knotens   */

struct rn {
    WORD parent, child, next;           /* Baum (NONE = keiner)          */
    WORD name;                          /* Stelle in P                   */
    WORD val;                           /* erster Wert (NONE = keiner)   */
};
struct rv {
    WORD next;                          /* naechster Wert des Schluessels */
    WORD name;                          /* Stelle in P, 0 = unbenannt    */
    WORD data, len;                     /* Stelle in P, Laenge in Byte   */
    BYTE type, rsv;
};

static WORD nsel, vsel, psel, wsel;     /* Knoten, Werte, Zeichen, Arbeit */
static WORD ptop, nfree, ntop, vfree, vtop;
static WORD hk_cr;                      /* Knoten HKEY_CLASSES_ROOT      */
static BYTE st;                         /* 0 neu, 1 geladen, 2 kein Speicher */
static BYTE dirty, armed;               /* geaendert, Frist laeuft       */
static DWORD dtime;
static BYTE rem;                        /* 1 = Dienst REGSRV             */
extern char fbuf[264];                  /* krnl.c, Arbeitspuffer         */

/* Kunde des Dienstes (apps/regcli.c, mit RC_SEGDS uebersetzt) */
int  rc_avail(void);
long rc_open(DWORD k, LPCSTR sub, DWORD opt, DWORD FAR *res);
long rc_create(DWORD k, LPCSTR sub, LPCSTR cls, DWORD opt, DWORD FAR *res, DWORD FAR *disp);
long rc_delkey(DWORD k, LPCSTR sub);
long rc_enumkey(DWORD k, DWORD i, LPSTR name, DWORD n, DWORD FAR *ft);
long rc_import(LPCSTR path, DWORD FAR *nkeys);
DWORD rc_get_dword(LPCSTR path, LPCSTR name, DWORD def);
long rc_set_dword(LPCSTR path, LPCSTR name, DWORD v);
long rc_get_sz(DWORD h, LPCSTR name, LPSTR buf, DWORD FAR *n);
long rc_set_sz(DWORD h, LPCSTR name, LPCSTR s, DWORD n);
long rc_delval(DWORD k, LPCSTR name);
long rc_query(DWORD k, LPCSTR name, DWORD FAR *type, BYTE FAR *data, DWORD FAR *len);
long rc_set(DWORD k, LPCSTR name, DWORD type, const BYTE FAR *data, DWORD len);
long rc_enumval(DWORD k, DWORD i, LPSTR name, DWORD FAR *nlen, DWORD FAR *type,
                BYTE FAR *data, DWORD FAR *dlen);
long rc_flush(void);
#define RC_HKCR 0x80000000UL
#define RC_NOMORE 259L
#define RH(k) ((k) <= 1 ? RC_HKCR : (k))
static LONG rc_err(long e)              /* Win32 -> Win16-Fehler         */
{
    return !e ? ERROR_SUCCESS : e == RC_NOMORE ? ERROR_NO_MORE_ITEMS :
           e == 14 ? ERROR_OUTOFMEMORY : ERROR_BADKEY;
}
/* GUITRACE=2: jeder Auftrag an REGSRV (Art, Schluessel, NTSTATUS) */
void rc_trace(WORD op, DWORD key, DWORD st)
{
    if (w16_trace == 2) {
        char *t = fbuf;                 /* ohne Literale: DGROUP ist voll */
        t[0] = 'R'; t[1] = 0;
        glogn(t, op);
        t[0] = ' ';
        glogn(t, (WORD)key);
        glogn(t, HIWORD(st));
        glogn(t, LOWORD(st));
    }
}
static DWORD rk, rk2;                   /* -zu: keine Zeiger auf den Stapel */
static DWORD rn;

#define N(i)    (((struct rn FAR *)MKFP(nsel, 0))[i])
#define V(i)    (((struct rv FAR *)MKFP(vsel, 0))[i])
#define P(o)    ((char FAR *)MKFP(psel, (o)))
/* Arbeitssegment: Pfad, Zeile, E/A-Puffer, Daten und Name eines Werts */
#define W_PATH  0u
#define W_LINE  512u
#define W_IO    2048u
#define W_IOSZ  4096u
#define W_DAT   6144u                   /* entschluesselte Daten         */
#define W_DATSZ 1536u
#define W_NAM   7680u                   /* Name eines Werts              */
#define W_SIZE  7936u
#define WP(o)   ((char FAR *)MKFP(wsel, (o)))

DWORD API GetTickCount(void);
WORD API GetWindowsDirectory(LPSTR buf, WORD n);
WORD  API _lopen(LPCSTR name, WORD mode);
WORD  API _lcreat(LPCSTR name, WORD attr);
WORD  API f_shut(WORD h);
int   f_replace(LPCSTR von, LPCSTR nach);       /* krnl.c               */
void  f_unlink(LPCSTR p);
WORD  API _lread(WORD h, void FAR *p, WORD n);
WORD  API _lwrite(WORD h, LPCSTR p, WORD n);
DWORD API _llseek(WORD h, DWORD pos, short how);

static char upc(char c) { return (char)(c >= 'a' && c <= 'z' ? c - 32 : c); }

/* ---- Namen und Daten ---- */
static WORD p_copy(WORD t, WORD o, WORD FAR *at, WORD l)
{
    fmemcpy(MKFP(t, o), P(*at), l);
    *at = o;
    return o + l;
}
static void p_compact(void)
{
    WORD t, i, o;
    if (!(t = seg_new(PMAX)))
        return;
    o = 1;
    for (i = 0; i < ntop; i++)
        if (N(i).parent != FREE && N(i).name)
            o = p_copy(t, o, &N(i).name, fstrlen(P(N(i).name)) + 1);
    for (i = 0; i < vtop; i++) {
        if (V(i).type == 0xFF)
            continue;                           /* frei                  */
        if (V(i).name)
            o = p_copy(t, o, &V(i).name, fstrlen(P(V(i).name)) + 1);
        if (V(i).data)
            o = p_copy(t, o, &V(i).data, V(i).len + 1);
    }
    seg_del(psel);
    psel = t;
    ptop = o;
}

/* s mit Laenge n ablegen (0 dahinter) -> Stelle, 0 = kein Platz */
static WORD p_add(LPCSTR s, WORD n)
{
    WORD o;
    if ((DWORD)ptop + n + 1 > PMAX) {
        p_compact();
        if ((DWORD)ptop + n + 1 > PMAX)
            return 0;
    }
    o = ptop;
    fmemcpy(P(o), s, n);
    P(o)[n] = 0;
    ptop += n + 1;
    return o;
}

/* ---- Werte ---- */
/* Wert name (0 oder "" = unbenannt) von k -> Index, NONE */
static WORD v_find(WORD k, LPCSTR name)
{
    WORD i;
    for (i = N(k).val; i != NONE; i = V(i).next) {
        if (!name || !name[0]) {
            if (!V(i).name)
                return i;
        } else if (V(i).name && !fstricmp(P(V(i).name), name))
            return i;
    }
    return NONE;
}

/* Wert setzen (Daten d, Laenge n; bei Zeichenketten mit der 0) */
static int v_set(WORD k, LPCSTR name, BYTE type, const void FAR *d, WORD n)
{
    WORD i = v_find(k, name), nm = 0, dt;
    if (i == NONE) {
        if (name && name[0] && !(nm = p_add(name, fstrlen(name))))
            return -1;
        if (vfree != NONE) {
            i = vfree;
            vfree = V(i).next;
        } else if (vtop < NVAL)
            i = vtop++;
        else
            return -1;
        V(i).name = nm;
        V(i).next = N(k).val;               /* vorn; Ausgabe dreht um   */
        N(k).val = i;
        V(i).data = 0;
        V(i).len = 0;
        V(i).type = REG_SZ;
    }
    if (!(dt = p_add((LPCSTR)d, n)))
        return -1;
    V(i).data = dt;
    V(i).len = n;
    V(i).type = type;
    dirty = 1;
    return 0;
}

static void v_unlink(WORD k, WORD i)
{
    WORD FAR *q = &N(k).val;
    while (*q != NONE && *q != i)
        q = &V(*q).next;
    if (*q == i)
        *q = V(i).next;
    V(i).type = 0xFF;
    V(i).name = V(i).data = 0;
    V(i).next = vfree;
    vfree = i;
    dirty = 1;
}

/* n-ter Wert in der Reihenfolge des Anlegens, NONE */
static WORD v_nth(WORD k, WORD n)
{
    WORD i, c = 0;
    for (i = N(k).val; i != NONE; i = V(i).next)
        c++;
    if (n >= c)
        return NONE;
    n = c - 1 - n;
    for (i = N(k).val; n; n--)
        i = V(i).next;
    return i;
}

/* ---- Knoten ---- */
static WORD n_new(WORD parent, LPCSTR name, WORD len)
{
    WORD i, nm;
    if (!(nm = p_add(name, len)))
        return NONE;
    if (nfree != NONE) {
        i = nfree;
        nfree = N(i).next;
    } else if (ntop < NNODE)
        i = ntop++;
    else
        return NONE;
    N(i).parent = parent;
    N(i).child = NONE;
    N(i).name = nm;
    N(i).val = NONE;
    N(i).next = N(parent).child;        /* vorn einhaengen; Ausgabe und  */
    N(parent).child = i;                /* RegEnumKey drehen es um       */
    return i;
}

static void n_free(WORD i)
{
    while (N(i).child != NONE)
        n_free(N(i).child);
    while (N(i).val != NONE)
        v_unlink(i, N(i).val);
    {
        WORD FAR *q = &N(N(i).parent).child;
        while (*q != NONE && *q != i)
            q = &N(*q).next;
        if (*q == i)
            *q = N(i).next;
    }
    N(i).parent = FREE;
    N(i).name = 0;
    N(i).next = nfree;
    nfree = i;
}

/* n-tes Kind in der Reihenfolge des Anlegens (Liste steht verkehrt) */
static WORD n_child(WORD k, WORD n)
{
    WORD i, c = 0;
    for (i = N(k).child; i != NONE; i = N(i).next)
        c++;
    if (n >= c)
        return NONE;
    n = c - 1 - n;
    for (i = N(k).child; n; n--)
        i = N(i).next;
    return i;
}

/* Teil s[0..len) unter k suchen (ohne Gross/klein) */
static WORD n_find(WORD k, LPCSTR s, WORD len)
{
    WORD i, j;
    LPCSTR a;
    for (i = N(k).child; i != NONE; i = N(i).next) {
        a = P(N(i).name);
        for (j = 0; j < len && a[j] && upc(a[j]) == upc(s[j]); j++)
            ;
        if (j == len && !a[j])
            return i;
    }
    return NONE;
}

/* Pfad "a\b\c" ab k; mk = anlegen -> Knoten oder NONE */
static WORD n_path(WORD k, LPCSTR s, int mk)
{
    WORD l, c;
    if (!s)
        return k;
    while (*s) {
        while (*s == '\\')
            s++;
        for (l = 0; s[l] && s[l] != '\\'; l++)
            ;
        if (!l)
            break;
        c = n_find(k, s, l);
        if (c == NONE) {
            if (!mk || (c = n_new(k, s, l)) == NONE)
                return NONE;
            dirty = 1;
        }
        k = c;
        s += l;
    }
    return k;
}

/* unbenannter Wert als Zeichenkette (Windows 3.1) */
static void n_setval(WORD k, LPCSTR v, WORD n)
{
    static char z;
    if (!n) {
        v_set(k, 0, REG_SZ, (const void FAR *)&z, 1);
        return;
    }
    /* mit 0 ablegen: Daten liegen in p_add ohnehin mit 0 dahinter */
    v_set(k, 0, REG_SZ, v, n);
    if (N(k).val != NONE) {
        WORD i = v_find(k, 0);
        if (i != NONE)
            V(i).len = n + 1;
    }
}

/* ---- Datei ---- */
/* Name nach W_PATH: ohne Pfad im Windows-Verzeichnis */
static void w_name(LPCSTR f)
{
    WORD i = 0;
    LPCSTR p;
    for (p = f; *p && *p != '\\' && *p != ':'; p++)
        ;
    if (!*p) {
        i = GetWindowsDirectory(WP(W_PATH), 200);
        if (i && WP(W_PATH)[i - 1] != '\\')
            WP(W_PATH)[i++] = '\\';
    }
    fstrncpy(WP(W_PATH) + i, f, 300 - i);
}

/* ---- Lesen: REGEDIT 3.1 und REGEDIT4 ---- */
static int fstrncmp_i(LPCSTR a, LPCSTR b, WORD n);
static WORD cur_key = NONE;             /* [Abschnitt] von REGEDIT4      */

static int hk_pref(LPCSTR s)            /* beginnt mit "HKEY_"?          */
{
    return upc(s[0]) == 'H' && upc(s[1]) == 'K' && upc(s[2]) == 'E'
        && upc(s[3]) == 'Y' && s[4] == '_';
}

/* REGEDIT 3.1: "HKEY_CLASSES_ROOT\pfad [= wert]" */
static void line31(char FAR *s)
{
    WORD i, k, e;
    char FAR *v = 0;
    /* Trenner: erstes " = ", sonst erstes '=' */
    for (e = 0; s[e]; e++)
        if (s[e] == ' ' && s[e + 1] == '=' && (s[e + 2] == ' ' || !s[e + 2]))
            break;
    if (s[e]) {
        v = s + e + 2;
        if (*v == ' ')
            v++;
    } else {
        for (e = 0; s[e] && s[e] != '='; e++)
            ;
        if (s[e])
            v = s + e + 1;
    }
    while (e && s[e - 1] == ' ')
        e--;
    s[e] = 0;
    k = n_path(0, s, 1);
    if (k == NONE || !v)
        return;
    for (i = fstrlen(v); i && (v[i - 1] == ' ' || v[i - 1] == '\t'); i--)
        ;
    n_setval(k, v, i);
}

/* "..." mit \\ und \" ab s+1 nach d -> Laenge, *end = hinter dem " */
static WORD q_str(char FAR *s, char FAR *d, WORD max, char FAR * FAR *end)
{
    WORD n = 0;
    s++;
    while (*s && *s != '"') {
        if (*s == '\\' && s[1])
            s++;
        if (n < max)
            d[n++] = *s;
        s++;
    }
    *end = *s ? s + 1 : s;
    return n;
}
static int hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = upc(c);
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* REGEDIT4: Wertzeile @=... oder "Name"=... unter cur_key */
static void line4(char FAR *s)
{
    char FAR *nm = WP(W_NAM);
    char FAR *d = WP(W_DAT);
    WORD n = 0;
    BYTE type = REG_SZ;
    if (cur_key == NONE)
        return;
    if (*s == '@') {
        nm[0] = 0;
        s++;
    } else {
        n = q_str(s, nm, 254, &s);
        nm[n] = 0;
    }
    while (*s == ' ')
        s++;
    if (*s++ != '=')
        return;
    while (*s == ' ')
        s++;
    if (*s == '-') {                            /* Wert loeschen         */
        n = v_find(cur_key, nm);
        if (n != NONE)
            v_unlink(cur_key, n);
        return;
    }
    if (*s == '"') {
        n = q_str(s, d, W_DATSZ - 1, &s);
        d[n++] = 0;
    } else if (!fstrncmp_i(s, "dword:", 6)) {
        DWORD v = 0;
        int h;
        for (s += 6; (h = hexv(*s)) >= 0; s++)
            v = (v << 4) | h;
        *(DWORD FAR *)d = v;
        n = 4;
        type = REG_DWORD;
    } else if (!fstrncmp_i(s, "hex", 3)) {
        int h1, h2;
        s += 3;
        type = REG_BINARY;
        if (*s == '(') {
            for (type = 0, s++; hexv(*s) >= 0; s++)
                type = (BYTE)(type * 16 + hexv(*s));
            if (*s == ')')
                s++;
        }
        if (*s++ != ':')
            return;
        for (n = 0; n < W_DATSZ; ) {
            while (*s == ' ' || *s == ',')
                s++;
            if ((h1 = hexv(s[0])) < 0 || (h2 = hexv(s[1])) < 0)
                break;
            d[n++] = (char)(h1 * 16 + h2);
            s += 2;
        }
    } else
        return;
    v_set(cur_key, nm, type, d, n);
}

static int fstrncmp_i(LPCSTR a, LPCSTR b, WORD n)
{
    while (n--) {
        if (upc(*a) != upc(*b))
            return 1;
        a++, b++;
    }
    return 0;
}

/* eine Zeile: [Abschnitt], [-Abschnitt], Wertzeile, Zeile von 3.1 */
static void line_in(char FAR *s)
{
    WORD e;
    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == '[') {
        int del = s[1] == '-';
        s += del ? 2 : 1;
        for (e = 0; s[e] && s[e] != ']'; e++)
            ;
        s[e] = 0;
        cur_key = NONE;
        if (!hk_pref(s))
            return;
        if (del) {
            e = n_path(0, s, 0);
            if (e != NONE && N(e).parent != 0)  /* Hauptschluessel bleiben */
                n_free(e), dirty = 1;
            return;
        }
        cur_key = n_path(0, s, 1);
        return;
    }
    if (*s == '@' || *s == '"') {
        line4(s);
        return;
    }
    if (hk_pref(s)) {
        cur_key = NONE;
        line31(s);
    }
}

/* Textdatei im Format von REGEDIT (Name in W_PATH) -> Zahl der Zeilen,
   -1 = nicht zu oeffnen */
#define LMAX 1500
static int text_in(void)
{
    WORD h, r, o = 0, l = 0, n = 0;
    int lines = 0;
    char c;
    BYTE cont = 0;
    h = _lopen(WP(W_PATH), 0);
    if (h == 0xFFFF)
        return -1;
    cur_key = NONE;
    for (;;) {
        if (o >= l) {
            r = _lread(h, WP(W_IO), W_IOSZ);
            if (r == 0xFFFF || !r)
                break;
            l = r;
            o = 0;
        }
        c = WP(W_IO)[o++];
        if (c == '\r' || c == '\n' || c == 0x1A) {
            if (cont)                           /* Zeilenende nach "\\"  */
                continue;
            if (n && WP(W_LINE)[n - 1] == '\\' && n < LMAX) {
                n--;                            /* Fortsetzung (hex:)    */
                cont = 1;
                continue;
            }
            if (n && n < LMAX) {
                WP(W_LINE)[n] = 0;
                line_in(WP(W_LINE));
                lines++;
            }
            n = 0;
            continue;
        }
        cont = 0;
        if (n < LMAX)
            WP(W_LINE)[n++] = c;
    }
    if (n && n < LMAX) {
        WP(W_LINE)[n] = 0;
        line_in(WP(W_LINE));
        lines++;
    }
    f_shut(h);
    return lines;
}

/* REG.DAT von Windows 3.1 (Name in W_PATH): Kopf 32 Byte "SHCC3.10",
   +12 Stelle der Tabelle, +16 Zahl der Eintraege (8 Byte), +20/+24
   Stelle/Groesse des Texts. Eintrag 0: w1 = erster Verzeichniseintrag.
   Verzeichniseintrag: Geschwister, Kind, Schluessel, Wert (Indizes);
   Schluessel/Wert: Hash, Zaehler, Laenge, Stelle im Text. */
struct w31d { WORD sib, child, key, val; };
static WORD dat_tab, dat_txt, dat_n, dat_tl;
#define DT(i)   (((struct w31d FAR *)MKFP(dat_tab, 0))[i])

static int same_n(LPCSTR a, LPCSTR b, WORD n)
{
    while (n--)
        if (*a++ != *b++)
            return 0;
    return 1;
}

static void dat_tree(WORD idx, WORD k, int lvl)
{
    struct w31d FAR *d;
    struct w31d FAR *e;
    WORD c, guard = 0;
    LPCSTR s;
    while (idx && idx < dat_n && guard++ < 8000) {
        d = &DT(idx);
        c = k;
        if (d->key && d->key < dat_n) {
            e = &DT(d->key);            /* key = Laenge, val = Stelle    */
            if (e->key <= 255 && (DWORD)e->val + e->key <= dat_tl) {
                s = (LPCSTR)MKFP(dat_txt, e->val);
                if (!lvl && e->key == 8 && same_n(s, ".classes", 8)) {
                    dat_tree(d->child, k, lvl + 1);
                    idx = d->sib;
                    continue;
                }
                c = n_find(k, s, e->key);
                if (c == NONE && (c = n_new(k, s, e->key)) == NONE)
                    return;
                if (d->val && d->val < dat_n) {
                    e = &DT(d->val);
                    if ((DWORD)e->val + e->key <= dat_tl)
                        n_setval(c, (LPCSTR)MKFP(dat_txt, e->val), e->key);
                }
            }
        }
        if (lvl < 30)
            dat_tree(d->child, c, lvl + 1);
        idx = d->sib;
    }
}

static int dat_in(void)
{
    WORD h;
    DWORD pos, tabn, toff, tsz;
    BYTE FAR *hd = (BYTE FAR *)WP(W_IO);
    int ok = 0;
    h = _lopen(WP(W_PATH), 0);
    if (h == 0xFFFF)
        return -1;
    if (_lread(h, hd, 32) != 32 || !same_n((LPCSTR)hd, "SHCC3.10", 8)) {
        f_shut(h);
        return -1;
    }
    pos = *(DWORD FAR *)(hd + 12);
    tabn = *(DWORD FAR *)(hd + 16);
    toff = *(DWORD FAR *)(hd + 20);
    tsz = *(DWORD FAR *)(hd + 24);
    if (!tabn || tabn > 8000 || tsz > 64000u) {
        f_shut(h);
        return -1;
    }
    dat_n = (WORD)tabn;
    dat_tl = (WORD)tsz;
    dat_tab = seg_new(dat_n * 8);
    dat_txt = seg_new(dat_tl + 1);
    if (dat_tab && dat_txt
        && _llseek(h, pos, 0) == pos
        && _lread(h, MKFP(dat_tab, 0), dat_n * 8) == dat_n * 8
        && _llseek(h, toff, 0) == toff
        && _lread(h, MKFP(dat_txt, 0), dat_tl) == dat_tl) {
        dat_tree(DT(0).child, hk_cr, 0);
        ok = 1;
    }
    f_shut(h);
    if (dat_tab)
        seg_del(dat_tab);
    if (dat_txt)
        seg_del(dat_txt);
    dat_tab = dat_txt = 0;
    return ok ? 0 : -1;
}

/* ---- Schreiben ---- */
static WORD io_h, io_n;
static BYTE io_bad;                     /* Datentraeger voll o. ae.      */
static void io_put(LPCSTR s, WORD n)
{
    WORD k;
    while (n) {
        k = W_IOSZ - io_n;
        if (k > n)
            k = n;
        fmemcpy(WP(W_IO) + io_n, s, k);
        io_n += k;
        s += k;
        n -= k;
        if (io_n == W_IOSZ) {
            if (_lwrite(io_h, WP(W_IO), io_n) != io_n)
                io_bad = 1;
            io_n = 0;
        }
    }
}

/* voller Pfad von k (ab dem Hauptschluessel) nach W_LINE -> Laenge */
static WORD path_of(WORD k)
{
    WORD stk[32], d = 0, l = 0, n;
    while (k && d < 32) {
        stk[d++] = k;
        k = N(k).parent;
    }
    while (d--) {
        n = fstrlen(P(N(stk[d]).name));
        if (l + n + 2 >= LMAX)
            break;
        if (l)
            WP(W_LINE)[l++] = '\\';
        fmemcpy(WP(W_LINE) + l, P(N(stk[d]).name), n);
        l += n;
    }
    return l;
}

/* Zeichenkette in "...", \\ und \" maskiert */
static void put_q(LPCSTR s, WORD n)
{
    WORD i;
    io_put("\"", 1);
    for (i = 0; i < n; i++) {
        if (s[i] == '\\' || s[i] == '"')
            io_put("\\", 1);
        io_put(s + i, 1);
    }
    io_put("\"", 1);
}

static void put_hex(BYTE v, int comma)
{
    static char h[3];
    h[0] = "0123456789abcdef"[v >> 4];
    h[1] = "0123456789abcdef"[v & 15];
    h[2] = ',';
    io_put(h, comma ? 3 : 2);
}

static void save_val(WORD i)
{
    const BYTE FAR *d = (const BYTE FAR *)P(V(i).data);
    WORD n = V(i).len, k;
    if (V(i).name)
        put_q(P(V(i).name), fstrlen(P(V(i).name)));
    else
        io_put("@", 1);
    io_put("=", 1);
    if (V(i).type == REG_SZ) {
        if (n && !d[n - 1])                     /* ohne die 0            */
            n--;
        put_q((LPCSTR)d, n);
    } else if (V(i).type == REG_DWORD && n == 4) {
        io_put("dword:", 6);
        for (k = 4; k--; )
            put_hex(d[k], 0);
    } else {
        if (V(i).type == REG_BINARY)
            io_put("hex:", 4);
        else {
            io_put("hex(", 4);
            if (V(i).type >= 16)
                put_hex(V(i).type, 0);
            else
                io_put("0123456789abcdef" + V(i).type, 1);
            io_put("):", 2);
        }
        for (k = 0; k < n; k++) {
            put_hex(d[k], k + 1 < n);
            if ((k & 15) == 15 && k + 1 < n)
                io_put("\\\r\n  ", 5);       /* Zeilen wie REGEDIT4   */
        }
    }
    io_put("\r\n", 2);
}

/* Abschnitt je Schluessel mit Werten oder ohne Kinder (sonst ginge ein
   leerer Schluessel verloren) */
static void save_node(WORD k)
{
    WORD i, l;
    if (k && (N(k).val != NONE || N(k).child == NONE)) {
        io_put("\r\n[", 3);
        l = path_of(k);
        io_put(WP(W_LINE), l);
        io_put("]\r\n", 3);
        for (i = 0; (l = v_nth(k, i)) != NONE; i++)
            save_val(l);
    }
    for (i = 0; (l = n_child(k, i)) != NONE; i++)
        save_node(l);
}

/* Erst ATREG.NEW schreiben, dann tauschen: bis 30.12.2026 kuerzte reg_save
   gleich die alte Datei, auf einer vollen Platte war die Registry weg */
static void reg_save(void)
{
    static char __far nw[300];
    if (st != 1 || !dirty)
        return;
    io_bad = 0;
    w_name("ATREG.NEW");
    fstrncpy(nw, WP(W_PATH), sizeof(nw));
    io_h = _lcreat(nw, 0);
    if (io_h != 0xFFFF) {
        io_n = 0;
        io_put("REGEDIT4\r\n", 10);
        save_node(0);
        if (io_n && _lwrite(io_h, WP(W_IO), io_n) != io_n)
            io_bad = 1;
        if (f_shut(io_h))
            io_bad = 1;
        w_name("ATREG.REG");
        if (!io_bad && !f_replace(nw, WP(W_PATH)))
            io_bad = 1;
        if (io_bad)
            f_unlink(nw);
    } else
        io_bad = 1;
    if (io_bad) {                       /* bleibt faellig, in 1 min wieder */
        glogs("Registry nicht schreibbar: ", nw);
        dtime = GetTickCount();
        return;
    }
    dirty = armed = 0;
}

/* ---- Anlegen und Laden ---- */
static int reg_load(void)
{
    if (st)
        return st == 1;
    if (rc_avail()) {                   /* Dienst REGSRV laeuft          */
        rem = 1;
        st = 1;
        glog("Registry: Dienst REGSRV");
        return 1;
    }
    st = 2;
    if (!(nsel = seg_new(NNODE * sizeof(struct rn))) || !(vsel = seg_new(NVAL * sizeof(struct rv)))
        || !(psel = seg_new(PMAX)) || !(wsel = seg_new(W_SIZE))) {
        glog("Registry: zu wenig Speicher");
        return 0;
    }
    ntop = 1;
    nfree = vfree = NONE;
    vtop = 0;
    ptop = 1;
    N(0).parent = NONE;                         /* Wurzel ueber allem    */
    N(0).child = NONE;
    N(0).next = NONE;
    N(0).name = 0;
    N(0).val = NONE;
    hk_cr = n_new(0, "HKEY_CLASSES_ROOT", 17);
    st = 1;
    w_name("ATREG.REG");
    if (text_in() >= 0)
        dirty = 0;                      /* Laden ist keine Aenderung    */
    else if (w_name("ATREG.NEW"), text_in() >= 0)
        dirty = 1;                      /* Strom weg zwischen den Schritten */
    else {
        w_name("REG.DAT");              /* von Windows 3.1 uebernehmen  */
        dirty = 0;
        if (!dat_in()) {
            glogs("Registry aus ", WP(W_PATH));
            dirty = 1;
        }
    }
    return 1;
}

/* .REG-Datei einlesen (GUI /REG) -> Zahl der Zeilen, -1 Fehler */
int reg_import(LPCSTR f)
{
    int r;
    if (!reg_load())
        return -1;
    if (rem) {                          /* Dienst: voller Pfad noetig    */
        WORD n = 0, sg = seg_new(FAPI_CURDIRLEN + 80);
        char FAR *fp = (char FAR *)MKFP(sg, 0);
        if (!sg)
            return -1;
        if (f[1] != ':') {
            fp[0] = (char)('A' + DosQCurDisk());
            fp[1] = ':';
            n = 2;
            if (f[0] != '\\') {
                fp[2] = '\\';
                if (!NK_FAILED(DosQCurDir(fbuf)))
                    fstrncpy(fp + 3, fbuf, FAPI_CURDIRLEN);
                n = fstrlen(fp);
                if (fp[n - 1] != '\\')
                    fp[n++] = '\\';
            }
        }
        fstrncpy(fp + n, f, FAPI_CURDIRLEN + 80 - n);
        r = rc_import(fp, &rn) ? -1 : (int)rn;
        seg_del(sg);
        return r;
    }
    w_name(f);
    r = text_in();
    if (r >= 0) {
        dirty = 1;
        reg_save();
    }
    return r;
}

/* Hauptschleife: Geaendertes nach 2 s schreiben */
void reg_idle(void)
{
    DWORD t;
    if (st != 1 || !dirty || rem)
        return;
    t = GetTickCount();
    if (!armed) {
        armed = 1;
        dtime = t;
    } else if (t - dtime >= (io_bad ? 60000UL : 2000UL))
        reg_save();
}
static char __far lk_path[96];
static DWORD lk_h, lk_t;
static long lk_e;
void reg_drop(void) { lk_path[0] = 0; }         /* vor jedem Schreiben, im Leerlauf */
void reg_done(void) { if (!rem) reg_save(); }

/* ---- SHELL (Windows 3.1) ---- */
/* Handle -> Knoten (0/1 = HKEY_CLASSES_ROOT), NONE = ungueltig */
static const char __far hk_nm[6][24] = {
    "HKEY_CLASSES_ROOT", "HKEY_CURRENT_USER", "HKEY_LOCAL_MACHINE",
    "HKEY_USERS", "HKEY_PERFORMANCE_DATA", "HKEY_CURRENT_CONFIG"
};
static WORD hkey(DWORD h)
{
    WORD k;
    if (!reg_load())
        return NONE;
    if (h <= 1 || h == RC_HKCR)
        return hk_cr;
    if (h > RC_HKCR && h <= RC_HKCR + 5)        /* Hauptschluessel (Windows 95) */
        return n_path(0, hk_nm[(WORD)(h - RC_HKCR)], 0);
    if (h - 2 >= ntop)
        return NONE;
    k = (WORD)(h - 2);
    return N(k).parent == FREE || !k ? NONE : k;
}
/* Windows 3.1 lehnt leere Teile im Pfad ab ("\\a", "a\\", "a\\\\b"; gemessen,
   R_IPC SHELL.Reg); NULL und "" stehen fuer den Schluessel selbst */
static int sub_bad(LPCSTR s)
{
    if (!s || !*s)
        return 0;
    for (;; s++) {
        if (*s == '\\' || !*s)
            return 1;
        while (*s && *s != '\\')
            s++;
        if (!*s)
            return 0;
    }
}
/* Klasse des Objekt-Managers (gui/packager/): Dialoge "Objekt einfuegen"
   lesen die Registrierung selbst, daher steht sie dort. Eingetragen beim
   ersten Zugriff, wenn sie fehlt; eigene Eintraege bleiben.
   protocol\StdFileEditing (OLE 1 ueber DDE) erst, wenn die OLE-2-DLLs von
   Microsoft da sind (exports.c ole_native): die sprechen Package nur so an.
   Mit dem eingebauten OLE bliebe es ohne Wirkung, Write & Co. boeten aber
   ein Paket an, das ihr OLECLI nicht anlegen kann */
LONG API RegSetValue(DWORD key, LPCSTR sub, DWORD type, LPCSTR val, DWORD n);
LONG API RegQueryValue(DWORD key, LPCSTR sub, LPSTR val, LONG FAR *n);
#define PKG_ID "{0003000C-0000-0000-C000-000000000046}"
static const char __far pk_id[] = PKG_ID;
static const char __far pk_exe[] = "PACKAGER.EXE";
static const char __far pk_name[] = "Paket\0\0";
static const char __far pk_v0c[] = "&Inhalt aktivieren,0,2";
static const char __far pk_v1c[] = "&Paket bearbeiten,0,2";
static const char __far pk_icon[] = "PACKAGER.EXE,0";
static const char __far pk_k0[] = "Package";
static const char __far pk_k1[] = "Package\\CLSID";
static const char __far pk_k2[] = "Package\\Insertable";
static const char __far pk_c0[] = "CLSID\\" PKG_ID;
static const char __far pk_c1[] = "CLSID\\" PKG_ID "\\ProgID";
static const char __far pk_c2[] = "CLSID\\" PKG_ID "\\LocalServer";
static const char __far pk_c3[] = "CLSID\\" PKG_ID "\\DefaultIcon";
static const char __far pk_c4[] = "CLSID\\" PKG_ID "\\Verb\\0";
static const char __far pk_c5[] = "CLSID\\" PKG_ID "\\Verb\\1";
static const char __far pk_c6[] = "CLSID\\" PKG_ID "\\Insertable";
static void pk_set(LPCSTR k, LPCSTR v) { RegSetValue(1UL, k, REG_SZ, v, 0); }
static const char __far pk_o0[] = "Package\\protocol\\StdFileEditing\\server";
static const char __far pk_o1[] = "Package\\protocol\\StdFileEditing\\verb\\0";
static const char __far pk_o2[] = "Package\\protocol\\StdFileEditing\\verb\\1";
static const char __far pk_o3[] = "CLSID\\" PKG_ID "\\Ole1Class";
static const char __far pk_v0o[] = "&Inhalt aktivieren";
static const char __far pk_v1o[] = "&Paket bearbeiten";
static BYTE pk_done;                    /* Eintraege geprueft */
static BYTE pk_ole1;
void reg_ole1(void)
{
    if (!pk_ole1)
        pk_done = 0;
    pk_ole1 = 1;
}
static void pk_seed(void)
{
    char b[4];
    LONG n = sizeof(b);
    pk_done = 1;
    b[0] = 0;
    if (pk_ole1 && (RegQueryValue(1UL, pk_o0, b, &n) || !b[0])) {
        pk_set(pk_o0, pk_exe);
        pk_set(pk_o1, pk_v0o);
        pk_set(pk_o2, pk_v1o);
        pk_set(pk_o3, pk_k0);
    }
    n = sizeof(b);
    b[0] = 0;
    if (!RegQueryValue(1UL, pk_c2, b, &n) && b[0])
        return;
    pk_set(pk_k0, pk_name);
    pk_set(pk_k1, pk_id);
    pk_set(pk_k2, "");
    pk_set(pk_c0, pk_name);
    pk_set(pk_c1, pk_k0);
    pk_set(pk_c2, pk_exe);
    pk_set(pk_c3, pk_icon);
    pk_set(pk_c4, pk_v0c);
    pk_set(pk_c5, pk_v1c);
    pk_set(pk_c6, "");
}
#define SEED() (pk_done ? (void)0 : pk_seed())

/* res bleibt bei einem Fehler unberuehrt (wie Windows 3.1) */
LONG API RegOpenKey(DWORD key, LPCSTR sub, DWORD FAR *res)
{
    WORD k;
    SEED();
    if (sub_bad(sub))
        return ERROR_BADKEY;
    if (reg_load() && rem) {
        LONG e = rc_err(rc_open(RH(key), sub ? sub : "", 0, &rk));
        if (res && !e)
            *res = rk;
        return e;
    }
    k = hkey(key);
    if (k == NONE)
        return ERROR_BADKEY;
    if ((k = n_path(k, sub, 0)) == NONE)
        return ERROR_BADKEY;
    if (res)
        *res = (DWORD)k + 2;
    return ERROR_SUCCESS;
}
LONG API RegCreateKey(DWORD key, LPCSTR sub, DWORD FAR *res)
{
    WORD k;
    if (sub_bad(sub))
        return ERROR_BADKEY;
    if (reg_load() && rem) {
        LONG e = (reg_drop(), rc_err(rc_create(RH(key), sub ? sub : "", 0, 0, &rk, 0)));
        if (res && !e)
            *res = rk;
        return e;
    }
    k = hkey(key);
    if (k == NONE)
        return ERROR_BADKEY;
    k = n_path(k, sub, 1);
    if (k == NONE)
        return ERROR_OUTOFMEMORY;
    if (res)
        *res = (DWORD)k + 2;
    return ERROR_SUCCESS;
}
LONG API RegCloseKey(DWORD key)
{
    if (reg_load() && rem)
        return ERROR_SUCCESS;
    return hkey(key) == NONE ? ERROR_BADKEY : ERROR_SUCCESS;
}
/* Windows 3.1 loescht mit allen Unterschluesseln */
static LONG rem_deltree(DWORD key, LPCSTR sub)
{
    static DWORD hs[16];
    char *nm = fbuf;                    /* 260 Byte, gemeinsam           */
    WORD d = 0;
    long e;
    if ((e = rc_open(RH(key), sub ? sub : "", 8, &rk)) != 0)
        return rc_err(e);
    hs[0] = rk;
    for (;;) {
        if (!rc_enumkey(hs[d], 0, nm, 260, 0)) {
            if (d + 1 >= 16 || rc_open(hs[d], nm, 8, &rk2))
                return ERROR_BADKEY;
            hs[++d] = rk2;
            continue;
        }
        reg_drop();
        if ((e = rc_delkey(hs[d], "")) != 0)
            return rc_err(e);
        if (!d)
            break;
        d--;
    }
    return ERROR_SUCCESS;
}
/* ohne Unterschluessel loescht Windows 3.1 nichts */
LONG API RegDeleteKey(DWORD key, LPCSTR sub)
{
    WORD k;
    if (!sub || !*sub || sub_bad(sub))
        return ERROR_BADKEY;
    if (reg_load() && rem)
        return rem_deltree(key, sub);
    k = hkey(key);
    if (k == NONE || (k = n_path(k, sub, 0)) == NONE || N(k).parent == 0)
        return ERROR_BADKEY;                    /* Hauptschluessel bleiben */
    n_free(k);
    dirty = 1;
    return ERROR_SUCCESS;
}
LONG API RegSetValue(DWORD key, LPCSTR sub, DWORD type, LPCSTR val, DWORD n)
{
    WORD k;
    (void)n;
    if (type == REG_SZ && sub_bad(sub))
        return ERROR_BADKEY;
    if (reg_load() && rem) {
        long e;
        if (type != REG_SZ)
            return ERROR_INVALID_PARAMETER;
        reg_drop();
        if ((e = rc_create(RH(key), sub ? sub : "", 0, 0, &rk, 0)) == 0)
            e = rc_set_sz(rk, "", val ? val : "", (DWORD)-1L);
        return rc_err(e);
    }
    k = hkey(key);
    if (type != REG_SZ)
        return ERROR_INVALID_PARAMETER;
    if (k == NONE)
        return ERROR_BADKEY;
    k = n_path(k, sub, 1);
    if (k == NONE)
        return ERROR_OUTOFMEMORY;
    n_setval(k, val ? val : "", val ? fstrlen(val) : 0);
    return ERROR_SUCCESS;
}
/* unbenannter Wert; fehlt er oder ist er keine Zeichenkette: ""; fehlt der
   Schluessel, bleibt val unberuehrt (wie Windows 3.1) */
LONG API RegQueryValue(DWORD key, LPCSTR sub, LPSTR val, LONG FAR *n)
{
    WORD k, l = 0, i;
    LPCSTR v = "";
    SEED();
    if (sub_bad(sub))
        return ERROR_BADKEY;
    if (reg_load() && rem) {
        long e = rc_open(RH(key), sub ? sub : "", 0, &rk);
        if (e)
            return ERROR_BADKEY;
        rn = val && n && *n > 0 ? (DWORD)*n : 0;
        e = rc_get_sz(rk, "", val, &rn);
        if (e == 2L || e == 87L) {      /* kein bzw. kein Text-Wert: ""  */
            if (val && n && *n > 0)
                val[0] = 0;
            rn = 1;
            e = 0;
        }
        if (n)
            *n = (LONG)rn;
        return e == 234L ? ERROR_SUCCESS : rc_err(e);  /* gekuerzt wie 3.1 */
    }
    k = hkey(key);
    if (k == NONE || (k = n_path(k, sub, 0)) == NONE)
        return ERROR_BADKEY;
    i = v_find(k, 0);
    if (i != NONE && (V(i).type == REG_SZ || V(i).type == REG_EXPAND_SZ)) {
        v = P(V(i).data);
        l = fstrlen(v);
    }
    if (val && n && *n > 0)
        fstrncpy(val, v, *n > 0x7FFF ? 0x7FFF : (WORD)*n);
    if (n)
        *n = l + 1;
    return ERROR_SUCCESS;
}
/* ---- eigene Aufrufe (Kernaufrufe fuer FX-Programme, nicht Win16) ----
   Wert als DWORD unter einem vollen Pfad "HKEY_LOCAL_MACHINE\..." (wie
   RegQueryValueEx/RegSetValueEx mit REG_DWORD bei Win32) */
LONG API RegSetDword(LPCSTR path, LPCSTR name, DWORD v)
{
    static DWORD sv;                    /* -zu: kein Zeiger auf den Stapel */
    WORD k;
    if (path && reg_load() && rem)
        return reg_drop(), rc_err(rc_set_dword(path, name, v));
    if (!path || !hk_pref(path) || !reg_load()) {
        glogs("RegSetDword: Pfad/Registry ", path ? path : "");
        return ERROR_BADKEY;
    }
    if ((k = n_path(0, path, 1)) == NONE)
        return ERROR_OUTOFMEMORY;
    sv = v;
    return v_set(k, name, REG_DWORD, (const void FAR *)&sv, 4) ? ERROR_OUTOFMEMORY : ERROR_SUCCESS;
}
DWORD API RegGetDword(LPCSTR path, LPCSTR name, DWORD def)
{
    WORD k, i;
    if (path && reg_load() && rem)
        return rc_get_dword(path, name, def);
    if (!path || !hk_pref(path) || !reg_load() || (k = n_path(0, path, 0)) == NONE ||
        (i = v_find(k, name)) == NONE || V(i).type != REG_DWORD || V(i).len != 4)
        return def;
    return *(DWORD FAR *)P(V(i).data);
}
/* Zeichenkette unter vollem Pfad (INI-Zuordnung, ini.c) -> 0 gefunden;
   ohne Dienst im eigenen Baum */
LONG reg_get_str(LPCSTR path, LPCSTR name, LPSTR buf, WORD n)
{
    WORD k, i;
    if (!n || !reg_load())
        return ERROR_BADKEY;
    if (rem) {
        /* Schluessel der letzten Anfrage merken (auch: gibt es nicht).
           Programme lesen [intl] und [windows] der WIN.INI Wert fuer
           Wert, jede Anfrage an den Dienst kostet zwei Taskwechsel */
        long e;
        DWORD now = GetTickCount();
        if (!lk_path[0] || now - lk_t > 500 || fstrcmp(lk_path, path)) {
            lk_e = rc_open(0, path, 0, &rk);
            lk_h = rk;
            lk_t = now;
            fstrncpy(lk_path, path, sizeof(lk_path));
            if (fstrlen(path) >= sizeof(lk_path) || (lk_e && lk_e != 2L))
                lk_path[0] = 0;
        }
        if (lk_e)
            return rc_err(lk_e);
        rk = lk_h;
        rn = n;
        e = rc_get_sz(rk, name, buf, &rn);
        return e == 234L ? ERROR_SUCCESS : rc_err(e);
    }
    if ((k = n_path(0, path, 0)) == NONE || (i = v_find(k, name)) == NONE ||
        (V(i).type != REG_SZ && V(i).type != REG_EXPAND_SZ))
        return ERROR_BADKEY;
    fstrncpy(buf, P(V(i).data), n);
    buf[n - 1] = 0;
    return ERROR_SUCCESS;
}
LONG reg_set_str(LPCSTR path, LPCSTR name, LPCSTR s)
{
    static char z;
    WORD k, i, l;
    if (!reg_load())
        return ERROR_BADKEY;
    if (rem) {
        long e = (reg_drop(), rc_create(0, path, 0, 0, &rk, 0));
        if (!e)
            e = s ? rc_set_sz(rk, name, s, (DWORD)-1L) : rc_delval(rk, name);
        return rc_err(e);
    }
    if ((k = n_path(0, path, s != 0)) == NONE)
        return s ? ERROR_OUTOFMEMORY : ERROR_SUCCESS;
    if (!s) {
        if ((i = v_find(k, name)) != NONE) {
            v_unlink(k, i);
            dirty = 1;
        }
        return ERROR_SUCCESS;
    }
    l = fstrlen(s);
    if (v_set(k, name, REG_SZ, l ? (const void FAR *)s : (const void FAR *)&z, l ? l : 1))
        return ERROR_OUTOFMEMORY;
    if (l && (i = v_find(k, name)) != NONE)
        V(i).len = l + 1;                       /* mit der 0 wie n_setval */
    return ERROR_SUCCESS;
}
LONG API RegEnumKey(DWORD key, DWORD i, LPSTR buf, DWORD n)
{
    WORD k, c;
    SEED();
    if (reg_load() && rem) {
        long e;
        if (buf && n)
            buf[0] = 0;
        e = rc_enumkey(RH(key), i, buf, n, 0);
        return e == RC_NOMORE ? ERROR_NO_MORE_ITEMS : rc_err(e);
    }
    k = hkey(key);
    if (buf && n)
        buf[0] = 0;
    if (k == NONE)
        return ERROR_BADKEY;
    if (i > 0xFFFE || (c = n_child(k, (WORD)i)) == NONE)
        return ERROR_NO_MORE_ITEMS;
    if (buf && n)
        fstrncpy(buf, P(N(c).name), n > 0x7FFF ? 0x7FFF : (WORD)n);
    return ERROR_SUCCESS;
}

/* ---- KERNEL von Windows 95: benannte Werte (RegQueryValueEx & Co.),
   Fehler wie Win32 (234 = ERROR_MORE_DATA) ---- */
LONG API RegQueryValueEx(DWORD key, LPCSTR name, DWORD FAR *res, DWORD FAR *type,
                         BYTE FAR *data, DWORD FAR *len)
{
    WORD k, i, l;
    (void)res;
    if (reg_load() && rem) {
        long e = rc_query(RH(key), name ? name : "", type, data, len);
        return e == 234L ? 234L : rc_err(e);
    }
    k = hkey(key);
    if (k == NONE)
        return ERROR_BADKEY;
    if ((i = v_find(k, name)) == NONE)
        return 2L;                              /* ERROR_FILE_NOT_FOUND  */
    l = V(i).len;
    if (type)
        *type = V(i).type;
    if (data && len && *len < l) {
        *len = l;
        return 234L;
    }
    if (data && l)
        fmemcpy(data, P(V(i).data), l);
    if (len)
        *len = l;
    return ERROR_SUCCESS;
}
LONG API RegSetValueEx(DWORD key, LPCSTR name, DWORD res, DWORD type,
                       const BYTE FAR *data, DWORD len)
{
    WORD k;
    (void)res;
    if (len > 0x7FF0UL)
        return ERROR_INVALID_PARAMETER;
    if (reg_load() && rem)
        return reg_drop(), rc_err(rc_set(RH(key), name ? name : "", type, data, len));
    k = hkey(key);
    if (k == NONE)
        return ERROR_BADKEY;
    if (!data || !len) {                        /* leer: p_add braucht ein Byte */
        WORD i;
        if (v_set(k, name, (BYTE)type, (const void FAR *)(hk_nm[0] + 17), 1))
            return ERROR_OUTOFMEMORY;
        if ((i = v_find(k, name)) != NONE)
            V(i).len = 0;
        return ERROR_SUCCESS;
    }
    return v_set(k, name, (BYTE)type, data, (WORD)len) ? ERROR_OUTOFMEMORY : ERROR_SUCCESS;
}
LONG API RegDeleteValue(DWORD key, LPCSTR name)
{
    WORD k, i;
    if (reg_load() && rem)
        return reg_drop(), rc_err(rc_delval(RH(key), name ? name : ""));
    k = hkey(key);
    if (k == NONE)
        return ERROR_BADKEY;
    if ((i = v_find(k, name)) == NONE)
        return 2L;
    v_unlink(k, i);
    dirty = 1;
    return ERROR_SUCCESS;
}
LONG API RegEnumValue(DWORD key, DWORD idx, LPSTR name, DWORD FAR *nlen, DWORD FAR *res,
                      DWORD FAR *type, BYTE FAR *data, DWORD FAR *dlen)
{
    WORD k, i, l;
    LPCSTR nm;
    (void)res;
    if (reg_load() && rem) {
        long e = rc_enumval(RH(key), idx, name, nlen, type, data, dlen);
        return e == RC_NOMORE ? ERROR_NO_MORE_ITEMS : e == 234L ? 234L : rc_err(e);
    }
    k = hkey(key);
    if (k == NONE)
        return ERROR_BADKEY;
    i = idx > 0xFFFEUL ? NONE : v_nth(k, (WORD)idx);    /* wie angelegt     */
    if (i == NONE)
        return ERROR_NO_MORE_ITEMS;
    nm = V(i).name ? P(V(i).name) : hk_nm[0] + 17;
    l = V(i).name ? fstrlen(nm) : 0;
    if (nlen) {
        if (name && *nlen <= l) {
            *nlen = l;
            return 234L;
        }
        if (name)
            fstrncpy(name, nm, l + 1);
        *nlen = l;
    }
    if (type)
        *type = V(i).type;
    if (data && dlen && *dlen < V(i).len) {
        *dlen = V(i).len;
        return 234L;
    }
    if (data && V(i).len)
        fmemcpy(data, P(V(i).data), V(i).len);
    if (dlen)
        *dlen = V(i).len;
    return ERROR_SUCCESS;
}
LONG API RegFlushKey(DWORD key)
{
    (void)key;
    if (reg_load() && rem)
        return rc_err(rc_flush());
    if (dirty)
        reg_save();
    return ERROR_SUCCESS;
}
