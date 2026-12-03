/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Registrierungsdatenbank von Windows 3.1 (SHELL Ordinal 1-7:
 * RegOpenKey, RegCreateKey, RegCloseKey, RegDeleteKey, RegSetValue,
 * RegQueryValue, RegEnumKey). Eigener Code.
 *
 * Wie bei Windows 3.1 gibt es nur HKEY_CLASSES_ROOT: einen Baum von
 * Schluesseln, jeder mit hoechstens einem Wert (Zeichenkette). Gebraucht
 * von OLE 2 (CLSID, TypeLib, Interface - Excel 5 und Word 6 finden ihre
 * Typbibliotheken nur hier), Dateizuordnungen und OLE-1-Servern.
 *
 * Ablage: Textdatei %WINDIR%\ATREG.REG im Format von REGEDIT 3.1
 * ("REGEDIT", dann Zeilen "HKEY_CLASSES_ROOT\pfad = wert") - lesbar und
 * mit EDIT zu bearbeiten. Fehlt sie, wird eine vorhandene REG.DAT von
 * Windows 3.1 uebernommen (nur gelesen; Format nach der Beschreibung in
 * Wine 20020228 misc/registry.c, Tor Sjoewall, nachgelesen, Code eigen).
 * Geschrieben wird die Datei, wenn sich etwas geaendert hat: spaetestens
 * 2 s danach aus der Hauptschleife (reg_idle) und am Ende der GUI.
 *
 * Einlesen von .REG-Dateien wie "REGEDIT /S datei.reg": GUI /REG datei.reg
 * (reg_import), so laesst sich z. B. OLE2.REG/EXCEL5.REG eintragen, wie es
 * SETUP taete.
 *
 * Speicher: Knoten (struct rn, 10 Byte) in einem Segment, Namen und Werte
 * in einem zweiten (Zeichenketten mit 0, Stelle 0 frei = "keiner"); wird
 * es voll, wird es zusammengeschoben. Handles = Knotennummer + 2
 * (0 und 1 = HKEY_CLASSES_ROOT).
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

#define NNODE   6000u                   /* 60.000 Byte                   */
#define PMAX    65000u                  /* Zeichenkettenspeicher         */
#define NONE    0xFFFFu
#define FREE    0xFFFEu                 /* parent eines freien Knotens   */

struct rn {
    WORD parent, child, next;           /* Baum (NONE = keiner)          */
    WORD name, val;                     /* Stellen in P (0 = keiner)     */
};

static WORD nsel, psel, wsel;           /* Knoten, Zeichen, Arbeit       */
static WORD ptop, nfree, ntop;          /* Pool belegt, freie Liste, ... */
static BYTE st;                         /* 0 neu, 1 geladen, 2 kein Speicher */
static BYTE dirty, armed;              /* geaendert, Frist laeuft       */
static DWORD dtime;

#define N(i)    (((struct rn FAR *)MKFP(nsel, 0))[i])
#define P(o)    ((char FAR *)MKFP(psel, (o)))
/* Arbeitssegment: Pfad, Zeile, E/A-Puffer */
#define W_PATH  0u
#define W_LINE  512u
#define W_IO    2048u
#define W_IOSZ  4096u
#define W_SIZE  (W_IO + W_IOSZ)
#define WP(o)   ((char FAR *)MKFP(wsel, (o)))

DWORD API GetTickCount(void);
WORD API GetWindowsDirectory(LPSTR buf, WORD n);
WORD  API _lopen(LPCSTR name, WORD mode);
WORD  API _lcreat(LPCSTR name, WORD attr);
WORD  API _lclose(WORD h);
WORD  API _lread(WORD h, void FAR *p, WORD n);
WORD  API _lwrite(WORD h, LPCSTR p, WORD n);
DWORD API _llseek(WORD h, DWORD pos, short how);

static char upc(char c) { return (char)(c >= 'a' && c <= 'z' ? c - 32 : c); }

/* ---- Zeichenketten ---- */
static void p_compact(void)
{
    WORD t, i, o, l;
    if (!(t = seg_new(PMAX)))
        return;
    o = 1;
    for (i = 0; i < ntop; i++) {
        if (N(i).parent == FREE && i)
            continue;
        if (N(i).name) {
            l = fstrlen(P(N(i).name)) + 1;
            fmemcpy(MKFP(t, o), P(N(i).name), l);
            N(i).name = o;
            o += l;
        }
        if (N(i).val) {
            l = fstrlen(P(N(i).val)) + 1;
            fmemcpy(MKFP(t, o), P(N(i).val), l);
            N(i).val = o;
            o += l;
        }
    }
    seg_del(psel);
    psel = t;
    ptop = o;
}

/* s mit Laenge n ablegen -> Stelle, 0 = kein Platz */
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
    N(i).val = 0;
    N(i).next = N(parent).child;        /* vorn einhaengen; Ausgabe und  */
    N(parent).child = i;                /* RegEnumKey drehen es um       */
    return i;
}

static void n_free(WORD i)
{
    while (N(i).child != NONE)
        n_free(N(i).child);
    {
        WORD FAR *q = &N(N(i).parent).child;
        while (*q != NONE && *q != i)
            q = &N(*q).next;
        if (*q == i)
            *q = N(i).next;
    }
    N(i).parent = FREE;
    N(i).name = N(i).val = 0;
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

static void n_setval(WORD k, LPCSTR v, WORD n)
{
    WORD o = p_add(v, n);               /* auch "" (Wert gesetzt, leer)  */
    if (!o)
        return;
    N(k).val = o;
    dirty = 1;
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

static int hk_pref(LPCSTR s)
{
    static const char hk[] = "HKEY_CLASSES_ROOT";
    WORD i;
    for (i = 0; hk[i]; i++)
        if (upc(s[i]) != hk[i])
            return 0;
    return i;
}

/* Zeile "HKEY_CLASSES_ROOT\pfad [= wert]" eintragen */
static void line_in(char FAR *s)
{
    WORD i, k, e;
    char FAR *v = 0;
    if (!(i = hk_pref(s)))
        return;
    s += i;
    if (*s && *s != '\\' && *s != ' ' && *s != '=')
        return;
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

/* Textdatei im Format von REGEDIT (Name in W_PATH) -> Zahl der Zeilen,
   -1 = nicht zu oeffnen */
#define LMAX 1500
static int text_in(void)
{
    WORD h, r, o = 0, l = 0, n = 0;
    int lines = 0;
    char c;
    h = _lopen(WP(W_PATH), 0);
    if (h == 0xFFFF)
        return -1;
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
            if (n && n < LMAX) {
                WP(W_LINE)[n] = 0;
                line_in(WP(W_LINE));
                lines++;
            }
            n = 0;
            continue;
        }
        if (n < LMAX)
            WP(W_LINE)[n++] = c;
    }
    if (n && n < LMAX) {
        WP(W_LINE)[n] = 0;
        line_in(WP(W_LINE));
        lines++;
    }
    _lclose(h);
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
        _lclose(h);
        return -1;
    }
    pos = *(DWORD FAR *)(hd + 12);
    tabn = *(DWORD FAR *)(hd + 16);
    toff = *(DWORD FAR *)(hd + 20);
    tsz = *(DWORD FAR *)(hd + 24);
    if (!tabn || tabn > 8000 || tsz > 64000u) {
        _lclose(h);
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
        dat_tree(DT(0).child, 0, 0);
        ok = 1;
    }
    _lclose(h);
    if (dat_tab)
        seg_del(dat_tab);
    if (dat_txt)
        seg_del(dat_txt);
    dat_tab = dat_txt = 0;
    return ok ? 0 : -1;
}

/* ---- Schreiben ---- */
static WORD io_h, io_n;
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
            _lwrite(io_h, WP(W_IO), io_n);
            io_n = 0;
        }
    }
}

/* Pfad von k nach W_LINE (ohne Wurzel), -> Laenge */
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
        WP(W_LINE)[l++] = '\\';
        fmemcpy(WP(W_LINE) + l, P(N(stk[d]).name), n);
        l += n;
    }
    return l;
}

static void save_node(WORD k)
{
    WORD i, l;
    if (k) {
        if (N(k).val || N(k).child == NONE) {
            io_put("HKEY_CLASSES_ROOT", 17);
            l = path_of(k);
            io_put(WP(W_LINE), l);
            if (N(k).val) {
                io_put(" = ", 3);
                io_put(P(N(k).val), fstrlen(P(N(k).val)));
            }
            io_put("\r\n", 2);
        }
    }
    for (i = 0; (l = n_child(k, i)) != NONE; i++)
        save_node(l);
}

static void reg_save(void)
{
    if (st != 1 || !dirty)
        return;
    w_name("ATREG.REG");
    io_h = _lcreat(WP(W_PATH), 0);
    if (io_h == 0xFFFF) {
        glogs("Registry nicht schreibbar: ", WP(W_PATH));
        return;
    }
    io_n = 0;
    io_put("REGEDIT\r\n", 9);
    save_node(0);
    if (io_n)
        _lwrite(io_h, WP(W_IO), io_n);
    _lclose(io_h);
    dirty = armed = 0;
}

/* ---- Anlegen und Laden ---- */
static int reg_load(void)
{
    if (st)
        return st == 1;
    st = 2;
    if (!(nsel = seg_new(NNODE * sizeof(struct rn))) || !(psel = seg_new(PMAX))
        || !(wsel = seg_new(W_SIZE))) {
        glog("Registry: zu wenig Speicher");
        return 0;
    }
    ntop = 1;
    nfree = NONE;
    ptop = 1;
    N(0).parent = NONE;
    N(0).child = NONE;
    N(0).next = NONE;
    N(0).name = N(0).val = 0;
    st = 1;
    w_name("ATREG.REG");
    if (text_in() < 0) {
        w_name("REG.DAT");              /* von Windows 3.1 uebernehmen  */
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
    if (st != 1 || !dirty)
        return;
    t = GetTickCount();
    if (!armed) {
        armed = 1;
        dtime = t;
    } else if (t - dtime >= 2000)
        reg_save();
}
void reg_done(void) { reg_save(); }

/* ---- SHELL ---- */
/* Handle -> Knoten (0/1 = HKEY_CLASSES_ROOT), NONE = ungueltig */
static WORD hkey(DWORD h)
{
    WORD k;
    if (!reg_load())
        return NONE;
    if (h <= 1)
        return 0;
    if (h - 2 >= ntop)
        return NONE;
    k = (WORD)(h - 2);
    return N(k).parent == FREE ? NONE : k;
}
LONG API RegOpenKey(DWORD key, LPCSTR sub, DWORD FAR *res)
{
    WORD k = hkey(key);
    if (res)
        *res = 0;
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
    WORD k = hkey(key);
    if (res)
        *res = 0;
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
    return hkey(key) == NONE ? ERROR_BADKEY : ERROR_SUCCESS;
}
LONG API RegDeleteKey(DWORD key, LPCSTR sub)
{
    WORD k = hkey(key);
    if (k == NONE || (k = n_path(k, sub, 0)) == NONE || !k)
        return ERROR_BADKEY;
    n_free(k);
    dirty = 1;
    return ERROR_SUCCESS;
}
LONG API RegSetValue(DWORD key, LPCSTR sub, DWORD type, LPCSTR val, DWORD n)
{
    WORD k = hkey(key);
    (void)n;
    if (type != 1)                      /* REG_SZ                        */
        return ERROR_INVALID_PARAMETER;
    if (k == NONE)
        return ERROR_BADKEY;
    k = n_path(k, sub, 1);
    if (k == NONE)
        return ERROR_OUTOFMEMORY;
    n_setval(k, val ? val : "", val ? fstrlen(val) : 0);
    return ERROR_SUCCESS;
}
LONG API RegQueryValue(DWORD key, LPCSTR sub, LPSTR val, LONG FAR *n)
{
    WORD k = hkey(key), l;
    LPCSTR v;
    if (k == NONE || (k = n_path(k, sub, 0)) == NONE) {
        if (val && n && *n > 0)
            val[0] = 0;
        return ERROR_BADKEY;
    }
    v = N(k).val ? P(N(k).val) : "";
    l = fstrlen(v);
    if (val && n && *n > 0) {
        fstrncpy(val, v, *n > 0x7FFF ? 0x7FFF : (WORD)*n);
    }
    if (n)
        *n = l + 1;
    return ERROR_SUCCESS;
}
LONG API RegEnumKey(DWORD key, DWORD i, LPSTR buf, DWORD n)
{
    WORD k = hkey(key), c;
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
