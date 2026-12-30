/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * REGSRV.EXE - Registrierungsdatenbank als Dienst (docs/REGISTRY.md,
 * Stufe 1). Ring-3-Programm ohne Konsole. Seit 08.12.2026 startet es die
 * Kundenbibliothek (apps/regcli.c) beim ersten Bedarf mit /AUTO wie Wine
 * seinen wineserver; RUN=REGSRV.EXE in der CONFIG.SYS geht weiter.
 * Kunden schicken je Aufruf eine Nachricht ueber
 * \PIPE\REGISTRY (include/regproto.h, Befehle nach den Nt*Key-Aufrufen,
 * Antwort mit NTSTATUS). Eigener Code.
 *
 * Baum wie NT: \REGISTRY\MACHINE\{SYSTEM, SOFTWARE, HARDWARE} und
 * \REGISTRY\USER\.DEFAULT; HKEY_CLASSES_ROOT = MACHINE\SOFTWARE\Classes,
 * HKEY_CURRENT_USER = USER\.DEFAULT, SYSTEM\CurrentControlSet ist ein
 * Verweis (REG_LINK, Wert SymbolicLinkValue) auf ControlSet001.
 *
 * Speicher: Schluessel (struct rk, 24 Byte) und Werte (struct rv, 20 Byte)
 * in Tabellen ueber bis zu 32 Segmente (je 2048, Nummern 16 Bit), Namen
 * (UTF-16) und Daten in einer Halde ueber bis zu 64 Segmente (Verweis =
 * Segment + 1 << 16 | Stelle, freie Bloecke in Listen nach Groesse).
 *
 * Ablage je Hive als Text im Format von Wine ("WINE REGISTRY Version 2",
 * eigene Umsetzung): \DOS\SYSTEM\CONFIG\SYSTEM.REG, SOFTWARE.REG,
 * DEFAULT.REG des Startlaufwerks. Sicher geschrieben: erst NAME.NEW, dann
 * NAME.REG -> NAME.ALT, NAME.NEW -> NAME.REG. Gespeichert wird 5 s nach
 * der letzten Anfrage (nur solange etwas offen ist, wartet der Dienst
 * mit Frist auf den naechsten Kunden) und bei SIG_SHUTDOWN. Beim ersten Start uebernimmt der Dienst ATREG.REG der
 * Oberflaeche (REGEDIT4).
 *
 *   REGSRV [/AUTO]    Dienst (/AUTO: Standard-Handles auf NUL)
 *   REGSRV /STOP      laufenden Dienst sichern lassen und beenden
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"
#include "../include/regproto.h"

/* Schaltjahr nach dem gregorianischen Kalender (2100 ist keins) */
#define SCHALT(y)  (!((y) & 3) && ((y) % 100 || !((y) % 400)))

typedef unsigned char  BYTE;
typedef unsigned short WORD;
typedef unsigned long  DWORD;
#define FAR __far

#pragma aux mul16 = "mul bx" __parm [__ax] [__bx] __value [__dx __ax] __modify [__dx];
DWORD mul16(WORD a, WORD b);
int  fstrnicmp_(const char FAR *a, const char *b, WORD n);
void fmemset_(void *p, char c, WORD n);

/* ---- Tabellen ------------------------------------------------------- */
#define NONE    0xFFFFu
#define TSEG    32                      /* Segmente je Tabelle           */
#define TPER    2048                    /* Eintraege je Segment          */
#define HSEG    64                      /* Segmente der Halde            */
#define HSZ     65520u

#define K_USED  1
#define K_VOL   2                       /* fluechtig: nicht gespeichert  */
#define K_LINK  4                       /* Verweis (SymbolicLinkValue)   */
#define K_HIVE  8                       /* Wurzel eines Hives            */

struct rk {
    WORD  parent, child, next, gen;
    DWORD name;                         /* WORD n + n UTF-16             */
    DWORD cls;                          /* Klasse (wie name), 0 = keine  */
    DWORD time;                         /* FAT: Datum << 16 | Zeit       */
    WORD  val;                          /* erster Wert                   */
    BYTE  flags, hive;
};
struct rv {
    WORD  next, len;                    /* Laenge der Daten in Byte      */
    DWORD name;                         /* 0 = unbenannt (@)             */
    DWORD data;
    DWORD type;
    WORD  used, rsv;
};

static WORD ksel[TSEG], vsel[TSEG], hsel[HSEG];
static WORD knext, kfree = NONE, vnext, vfree = NONE, hn;
static WORD hfill[HSEG];                /* belegt bis (Halde)            */
static WORD nkeys, nvals;
#define K(i) (((struct rk FAR *)MK_FP(ksel[(i) >> 11], 0))[(i) & 2047])
#define V(i) (((struct rv FAR *)MK_FP(vsel[(i) >> 11], 0))[(i) & 2047])
#define HP(r) ((BYTE FAR *)MK_FP(hsel[(WORD)((r) >> 16) - 1], (WORD)(r)))

/* Halde: Block = WORD Groesse (gerundet auf 4, mit Kopf), danach Daten.
   Freie Bloecke: Listen je Groesse bis 512 Byte, darueber eine Liste */
#define NBIN 129
static DWORD hbin[NBIN];

static DWORD h_alloc(WORD n)
{
    WORD sz = (n + 2 + 3) & ~3u, b, s;
    DWORD r, FAR *pp;
    if (sz < 8)
        sz = 8;
    if (n > HSZ - 8)
        return 0;
    b = sz < 512 ? sz >> 2 : 128;
    pp = &hbin[b];
    for (r = *pp; r; ) {                /* passender freier Block        */
        BYTE FAR *p = HP(r);
        if (*(WORD FAR *)p == sz || (b == 128 && *(WORD FAR *)p >= sz)) {
            *pp = *(DWORD FAR *)(p + 2);
            if (b == 128 && *(WORD FAR *)p >= sz + 64) {   /* Rest frei  */
                WORD rest = *(WORD FAR *)p - sz;
                DWORD q = r + sz;
                *(WORD FAR *)HP(q) = rest;
                *(DWORD FAR *)(HP(q) + 2) = hbin[rest < 512 ? rest >> 2 : 128];
                hbin[rest < 512 ? rest >> 2 : 128] = q;
                *(WORD FAR *)p = sz;
            }
            return r + 2;
        }
        pp = (DWORD FAR *)(p + 2);
        r = *pp;
    }
    for (s = hn ? hn - 1 : 0; ; s = hn - 1) {
        if (hn && (DWORD)hfill[s] + sz <= HSZ) {
            r = ((DWORD)(s + 1) << 16) | hfill[s];
            hfill[s] += sz;
            *(WORD FAR *)HP(r) = sz;
            return r + 2;
        }
        if (hn >= HSEG)
            return 0;
        hsel[hn] = DosAllocSeg(HSZ);
        if (FAPI_FAILED(hsel[hn]))
            return 0;
        hfill[hn] = 4;                  /* Stelle 0 = keiner             */
        hn++;
    }
}

static void h_free(DWORD r)
{
    WORD sz, b;
    if (!r)
        return;
    r -= 2;
    sz = *(WORD FAR *)HP(r);
    b = sz < 512 ? sz >> 2 : 128;
    *(DWORD FAR *)(HP(r) + 2) = hbin[b];
    hbin[b] = r;
}

/* Zeichenkette UTF-16 in die Halde */
static DWORD s_new(const WORD FAR *s, WORD n)
{
    DWORD r = h_alloc(2 + 2 * n);
    WORD i;
    if (!r)
        return 0;
    *(WORD FAR *)HP(r) = n;
    for (i = 0; i < n; i++)
        ((WORD FAR *)(HP(r) + 2))[i] = s[i];
    return r;
}
#define S_LEN(r)  (*(WORD FAR *)HP(r))
#define S_TXT(r)  ((WORD FAR *)(HP(r) + 2))

static WORD upw(WORD c)                 /* Grossbuchstabe (wie up_uni)   */
{
    if (c < 0x80)
        return c >= 'a' && c <= 'z' ? c - 32 : c;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7)
        return c - 32;
    if (c == 0xFF)
        return 0x178;
    if (c >= 0x100 && c < 0x180) {
        if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E))
            return (c & 1) ? c : c - 1;
        if (c != 0x138 && c != 0x149 && c != 0x17F)
            return (c & 1) ? c - 1 : c;
        return c;
    }
    if (c >= 0x3B1 && c <= 0x3C9)
        return c == 0x3C2 ? 0x3A3 : c - 32;
    if (c >= 0x430 && c <= 0x44F)
        return c - 32;
    if (c >= 0x450 && c <= 0x45F)
        return c - 80;
    return c;
}

/* Vergleich ohne Gross/klein: <0, 0, >0 */
static int s_cmp(DWORD r, const WORD FAR *s, WORD n)
{
    WORD i, m = r ? S_LEN(r) : 0, a, b;
    for (i = 0; i < m && i < n; i++) {
        a = upw(S_TXT(r)[i]);
        b = upw(s[i]);
        if (a != b)
            return a < b ? -1 : 1;
    }
    return m < n ? -1 : m > n ? 1 : 0;
}

static int s_eq(DWORD r, const WORD FAR *s, WORD n)
{
    WORD i;
    if (!r)
        return n == 0;
    if (S_LEN(r) != n)
        return 0;
    for (i = 0; i < n; i++)
        if (upw(S_TXT(r)[i]) != upw(s[i]))
            return 0;
    return 1;
}

/* ---- Zeit ------------------------------------------------------------- */
static DWORD now_fat(void)
{
    WORD dt[2];
    DosGetDateTime(dt);
    return ((DWORD)dt[0] << 16) | dt[1];
}

/* FAT-Stempel -> Sekunden seit 1.1.1970 */
static DWORD fat_unix(DWORD f)
{
    static const WORD md[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    WORD d = (WORD)(f >> 16), t = (WORD)f;
    WORD y = (d >> 9) + 1980, m = (d >> 5) & 15, dd = d & 31, days, i;
    DWORD s;
    if (!d)
        return 0;
    if (m < 1 || m > 12)
        m = 1;
    days = 3652;                        /* 1970 .. 1979                  */
    for (i = 1980; i < y; i++)
        days += SCHALT(i) ? 366 : 365;
    days += md[m - 1] + dd - 1;
    if (m > 2 && SCHALT(y))
        days++;
    s = mul16(days, 43200u);
    s += s;                             /* * 86400                       */
    s += mul16(t >> 11, 3600) + (WORD)(((t >> 5) & 63) * 60) + (WORD)((t & 31) * 2);
    return s;
}

/* Sekunden seit 1970 -> FILETIME (100 ns seit 1601) */
static void unix_ft(DWORD u, DWORD *lo, DWORD *hi)
{
    WORD w[4], i;
    DWORD c, p;
    /* u * 10000000 + 116444736000000000 */
    w[0] = (WORD)u; w[1] = (WORD)(u >> 16); w[2] = w[3] = 0;
    for (i = 0; i < 2; i++) {           /* * 3125 * 3200 = 10^7          */
        WORD m = i ? 3200 : 3125, k;
        c = 0;
        for (k = 0; k < 4; k++) {
            p = mul16(w[k], m) + c;
            w[k] = (WORD)p;
            c = p >> 16;
        }
    }
    c = 0;
    {
        static const WORD e[4] = {0x8000, 0xD53E, 0xB1DE, 0x019D};   /* 116444736000000000 */
        for (i = 0; i < 4; i++) {
            p = (DWORD)w[i] + e[i] + c;
            w[i] = (WORD)p;
            c = p >> 16;
        }
    }
    *lo = ((DWORD)w[1] << 16) | w[0];
    *hi = ((DWORD)w[3] << 16) | w[2];
}

/* ---- Baum --------------------------------------------------------------- */
static BYTE dirty[4];                   /* je Hive 1..3                  */
static BYTE loading;                    /* beim Einlesen nicht schmutzig */

static void touch(WORD k)
{
    K(k).time = now_fat();
    if (!loading && K(k).hive && !(K(k).flags & K_VOL)) {
        dirty[K(k).hive] = 1;
    }
}

static WORD k_new(WORD parent, const WORD FAR *nm, WORD n, BYTE fl)
{
    WORD i;
    if (kfree != NONE) {
        i = kfree;
        kfree = K(i).next;
    } else {
        if (knext >= TSEG * TPER - 1)
            return NONE;
        if (!(knext & 2047)) {
            WORD s = DosAllocSeg(TPER * sizeof(struct rk));
            if (FAPI_FAILED(s))
                return NONE;
            ksel[knext >> 11] = s;
        }
        i = knext++;
        K(i).gen = 0;
    }
    K(i).name = n ? s_new(nm, n) : 0;
    if (n && !K(i).name) {
        K(i).next = kfree;
        kfree = i;
        return NONE;
    }
    K(i).gen = (K(i).gen + 1) & 0x7FFF;
    if (!K(i).gen)
        K(i).gen = 1;
    K(i).parent = parent;
    K(i).child = NONE;
    K(i).val = NONE;
    K(i).cls = 0;
    K(i).flags = K_USED | fl;
    K(i).hive = parent != NONE ? K(parent).hive : 0;
    if (parent != NONE) {               /* Unterschluessel sortiert wie NT */
        WORD c = K(parent).child, pc = NONE;
        while (c != NONE && s_cmp(K(c).name, nm, n) < 0) {
            pc = c;
            c = K(c).next;
        }
        K(i).next = c;
        if (pc == NONE)
            K(parent).child = i;
        else
            K(pc).next = i;
        if (K(parent).flags & K_VOL)
            K(i).flags |= K_VOL;
        touch(parent);
    } else
        K(i).next = NONE;
    K(i).time = now_fat();
    nkeys++;
    return i;
}

static WORD v_new(void)
{
    WORD i;
    if (vfree != NONE) {
        i = vfree;
        vfree = V(i).next;
    } else {
        if (vnext >= TSEG * TPER - 1)
            return NONE;
        if (!(vnext & 2047)) {
            WORD s = DosAllocSeg(TPER * sizeof(struct rv));
            if (FAPI_FAILED(s))
                return NONE;
            vsel[vnext >> 11] = s;
        }
        i = vnext++;
    }
    V(i).used = 1;
    nvals++;
    return i;
}

static void v_free(WORD i)
{
    h_free(V(i).name);
    h_free(V(i).data);
    V(i).used = 0;
    V(i).next = vfree;
    vfree = i;
    nvals--;
}

/* Wert des Schluessels k nach Name (n = 0: unbenannt) */
static WORD v_find(WORD k, const WORD FAR *nm, WORD n, WORD *prev)
{
    WORD i, p = NONE;
    for (i = K(k).val; i != NONE; p = i, i = V(i).next)
        if (s_eq(V(i).name, nm, n)) {
            if (prev)
                *prev = p;
            return i;
        }
    return NONE;
}

static WORD k_child(WORD k, const WORD FAR *nm, WORD n)
{
    WORD c;
    for (c = K(k).child; c != NONE; c = K(c).next)
        if (s_eq(K(c).name, nm, n))
            return c;
    return NONE;
}

/* Schluessel samt Unterschluesseln und Werten freigeben (aushaengen
   macht der Aufrufer) */
static void k_kill(WORD k)
{
    WORD c, v;
    while ((c = K(k).child) != NONE) {
        K(k).child = K(c).next;
        k_kill(c);
    }
    while ((v = K(k).val) != NONE) {
        K(k).val = V(v).next;
        v_free(v);
    }
    h_free(K(k).name);
    h_free(K(k).cls);
    K(k).flags = 0;
    K(k).gen = (K(k).gen + 1) & 0x7FFF;
    K(k).next = kfree;
    kfree = k;
    nkeys--;
}

static void k_unlink(WORD k)
{
    WORD p = K(k).parent, c;
    if (p == NONE)
        return;
    if (K(p).child == k)
        K(p).child = K(k).next;
    else
        for (c = K(p).child; c != NONE; c = K(c).next)
            if (K(c).next == k) {
                K(c).next = K(k).next;
                break;
            }
    touch(p);
}

/* Wert setzen (Daten in einem Stueck) */
static int v_set(WORD k, const WORD FAR *nm, WORD n, DWORD type, const void FAR *d, WORD len)
{
    WORD i = v_find(k, nm, n, 0), j;
    DWORD dr = 0;
    if (len) {
        dr = h_alloc(len);
        if (!dr)
            return -1;
        for (j = 0; j < len; j++)
            HP(dr)[j] = d ? ((const BYTE FAR *)d)[j] : 0;
    }
    if (i == NONE) {
        i = v_new();
        if (i == NONE) {
            h_free(dr);
            return -1;
        }
        V(i).name = n ? s_new(nm, n) : 0;
        V(i).data = 0;
        if (n && !V(i).name) {
            v_free(i);
            h_free(dr);
            return -1;
        }
        V(i).next = NONE;               /* hinten anhaengen wie NT       */
        if (K(k).val == NONE)
            K(k).val = i;
        else {
            WORD t = K(k).val;
            while (V(t).next != NONE)
                t = V(t).next;
            V(t).next = i;
        }
    } else
        h_free(V(i).data);
    V(i).data = dr;
    V(i).len = len;
    V(i).type = type;
    touch(k);
    return 0;
}

/* ---- Wurzel, Hives, Verweise ------------------------------------------ */
static WORD k_root, k_mach, k_user, k_sys, k_soft, k_hw, k_def;
static WORD ubuf[600];                  /* Arbeitspuffer UTF-16          */

static WORD a2w(const char *s, WORD *w)
{
    WORD n = 0;
    while (*s)
        w[n++] = (BYTE)*s++;
    return n;
}

static WORD k_mk(WORD parent, const char *name, BYTE fl)
{
    WORD w[64], n = a2w(name, w), k = k_child(parent, w, n);
    if (k == NONE)
        k = k_new(parent, w, n, fl);
    return k;
}

/* Pfad (Teile mit \ getrennt) ab Schluessel k; mk: fehlende anlegen;
   opt: REG_OPTION_*. -> Schluessel oder NONE; *st = NTSTATUS */
static WORD walk(WORD k, const WORD FAR *p, WORD n, int mk, DWORD opt, DWORD *st, int *created);

static WORD link_target(WORD k, DWORD *st)
{
    static const WORD slv[] = {'S','y','m','b','o','l','i','c','L','i','n','k','V','a','l','u','e'};
    WORD v = v_find(k, slv, 17, 0), n, off = 0;
    WORD FAR *t;
    if (v == NONE || !V(v).data) {
        *st = STATUS_OBJECT_NAME_NOT_FOUND;
        return NONE;
    }
    t = (WORD FAR *)HP(V(v).data);
    n = V(v).len / 2;
    /* "\REGISTRY\..." */
    if (n > 10 && t[0] == '\\')
        off = 10;
    return walk(k_root, t + off, n - off, 0, 0, st, 0);
}

static WORD walk(WORD k, const WORD FAR *p, WORD n, int mk, DWORD opt, DWORD *st, int *created)
{
    WORD i = 0, s, c, depth = 0;
    *st = STATUS_SUCCESS;
    if (created)
        *created = 0;
    while (i < n && p[i] == '\\')
        i++;
    while (i < n) {
        for (s = i; i < n && p[i] != '\\'; i++)
            ;
        if (i - s > REG_NAMEMAX) {
            *st = STATUS_OBJECT_NAME_INVALID;
            return NONE;
        }
        c = k_child(k, p + s, i - s);
        if (c == NONE) {
            if (!mk) {
                *st = STATUS_OBJECT_NAME_NOT_FOUND;
                return NONE;
            }
            if (!(opt & REG_OPTION_VOLATILE) && (K(k).flags & K_VOL)) {
                *st = STATUS_CHILD_MUST_BE_VOLATILE;
                return NONE;
            }
            c = k_new(k, p + s, i - s, (opt & REG_OPTION_VOLATILE) ? K_VOL : 0);
            if (c == NONE) {
                *st = STATUS_NO_MEMORY;
                return NONE;
            }
            if (created)
                *created = 1;
        }
        while (i < n && p[i] == '\\')
            i++;
        k = c;
        if ((K(k).flags & K_LINK) && !(i >= n && (opt & REG_OPTION_OPEN_LINK))) {
            if (++depth > 8) {
                *st = STATUS_OBJECT_NAME_NOT_FOUND;
                return NONE;
            }
            k = link_target(k, st);
            if (k == NONE)
                return NONE;
        }
    }
    return k;
}

/* Pfad (ASCII) unter base anlegen bzw. finden */
static WORD mkpath(WORD base, const char *p, DWORD opt)
{
    DWORD st;
    WORD n = a2w(p, ubuf);
    return walk(base, ubuf, n, 1, opt, &st, 0);
}

static void mk_link(WORD k, const char *target)
{
    static const WORD slv[] = {'S','y','m','b','o','l','i','c','L','i','n','k','V','a','l','u','e'};
    WORD n = a2w(target, ubuf);
    K(k).flags |= K_LINK;
    v_set(k, slv, 17, REG_LINK, (void FAR *)ubuf, 2 * n);
}

/* Handle <-> Schluessel */
static WORD hkey(DWORD h, DWORD *st)
{
    WORD k;
    *st = STATUS_SUCCESS;
    switch (h) {
    case HKEY_LOCAL_MACHINE: return k_mach;
    case HKEY_USERS:         return k_user;
    case HKEY_ROOT_NT:       return k_root;
    case HKEY_CLASSES_ROOT:
        k = k_mk(k_soft, "Classes", 0);
        if (k == NONE)
            *st = STATUS_INVALID_HANDLE;
        return k;
    case HKEY_CURRENT_USER:  return k_def;
    case HKEY_CURRENT_CONFIG:
        k = mkpath(k_sys, "CurrentControlSet\\Hardware Profiles\\Current", 0);
        if (k == NONE)
            *st = STATUS_INVALID_HANDLE;
        return k;
    }
    k = (WORD)h;
    if ((h & 0x80000000UL) || k >= knext || !(K(k).flags & K_USED) ||
        K(k).gen != (WORD)(h >> 16)) {
        *st = (k < knext && (h >> 16) && !(K(k).flags & K_USED)) ? STATUS_KEY_DELETED
                                                                : STATUS_INVALID_HANDLE;
        return NONE;
    }
    return k;
}
#define HANDLE(k) (((DWORD)K(k).gen << 16) | (k))

static void tree_init(void)
{
    k_root = k_new(NONE, (const WORD FAR *)L"REGISTRY", 8, K_VOL);
    k_mach = k_mk(k_root, "MACHINE", K_VOL);
    k_user = k_mk(k_root, "USER", K_VOL);
    k_sys = k_mk(k_mach, "SYSTEM", 0);
    K(k_sys).flags = K_USED | K_HIVE; K(k_sys).hive = 1;
    k_soft = k_mk(k_mach, "SOFTWARE", 0);
    K(k_soft).flags = K_USED | K_HIVE; K(k_soft).hive = 2;
    k_hw = k_mk(k_mach, "HARDWARE", K_VOL);
    k_def = k_mk(k_user, ".DEFAULT", 0);
    K(k_def).flags = K_USED | K_HIVE; K(k_def).hive = 3;
}

/* Vorgaben, wenn ein Hive leer ist (erster Start) */
static void tree_defaults(void)
{
    WORD k, cs;
    mkpath(k_sys, "ControlSet001\\Control\\ComputerName\\ComputerName", 0);
    mkpath(k_sys, "ControlSet001\\Services", 0);
    mkpath(k_sys, "ControlSet001\\Hardware Profiles\\Current", 0);
    k = k_mk(k_sys, "Select", 0);
    {
        static const WORD cur[] = {'C','u','r','r','e','n','t'};
        static const WORD def[] = {'D','e','f','a','u','l','t'};
        static const WORD lkg[] = {'L','a','s','t','K','n','o','w','n','G','o','o','d'};
        DWORD one = 1;
        v_set(k, cur, 7, REG_DWORD, (void FAR *)&one, 4);
        v_set(k, def, 7, REG_DWORD, (void FAR *)&one, 4);
        v_set(k, lkg, 13, REG_DWORD, (void FAR *)&one, 4);
    }
    cs = k_mk(k_sys, "CurrentControlSet", K_VOL);
    if (cs != NONE)
        mk_link(cs, "\\REGISTRY\\MACHINE\\SYSTEM\\ControlSet001");
    k_mk(k_soft, "Classes", 0);
    mkpath(k_soft, "Microsoft\\Windows NT\\CurrentVersion", 0);
    mkpath(k_soft, "Microsoft\\Windows\\CurrentVersion", 0);
    k_mk(k_soft, "AT-DOS", 0);
    k_mk(k_def, "Control Panel", 0);
    k_mk(k_def, "Software", 0);
    k_mk(k_def, "Network", 0);
}

/* CurrentControlSet ist fluechtig: bei jedem Start neu */
static void tree_links(void)
{
    WORD cs = k_mk(k_sys, "CurrentControlSet", K_VOL);
    if (cs != NONE && !(K(cs).flags & K_LINK))
        mk_link(cs, "\\REGISTRY\\MACHINE\\SYSTEM\\ControlSet001");
    mkpath(k_hw, "DESCRIPTION\\System", REG_OPTION_VOLATILE);
}

/* ---- Windows-1252 <-> UTF-16 ------------------------------------------ */
static const WORD w1252[32] = {
    0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D, 0x017D, 0x8F,
    0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178
};
static WORD a_uni(BYTE c) { return c >= 0x80 && c < 0xA0 ? w1252[c - 0x80] : c; }
static BYTE uni_a(WORD c)
{
    WORD i;
    if (c < 0x80 || (c >= 0xA0 && c < 0x100))
        return (BYTE)c;
    for (i = 0; i < 32; i++)
        if (w1252[i] == c)
            return (BYTE)(0x80 + i);
    return '?';
}

/* Die mitgefuehrten Einzeldateien schreibt man mit EDIT und NET USE: ihre
   Umlaute stehen in der Codepage der Konsole, nicht in Windows-1252 */
static const WORD c437[128] = {
    0xC7,0xFC,0xE9,0xE2,0xE4,0xE0,0xE5,0xE7,0xEA,0xEB,0xE8,0xEF,0xEE,0xEC,0xC4,0xC5,
    0xC9,0xE6,0xC6,0xF4,0xF6,0xF2,0xFB,0xF9,0xFF,0xD6,0xDC,0xA2,0xA3,0xA5,0x20A7,0x192,
    0xE1,0xED,0xF3,0xFA,0xF1,0xD1,0xAA,0xBA,0xBF,0x2310,0xAC,0xBD,0xBC,0xA1,0xAB,0xBB,
    0x2591,0x2592,0x2593,0x2502,0x2524,0x2561,0x2562,0x2556,0x2555,0x2563,0x2551,0x2557,0x255D,0x255C,0x255B,0x2510,
    0x2514,0x2534,0x252C,0x251C,0x2500,0x253C,0x255E,0x255F,0x255A,0x2554,0x2569,0x2566,0x2560,0x2550,0x256C,0x2567,
    0x2568,0x2564,0x2565,0x2559,0x2558,0x2552,0x2553,0x256B,0x256A,0x2518,0x250C,0x2588,0x2584,0x258C,0x2590,0x2580,
    0x3B1,0xDF,0x393,0x3C0,0x3A3,0x3C3,0xB5,0x3C4,0x3A6,0x398,0x3A9,0x3B4,0x221E,0x3C6,0x3B5,0x2229,
    0x2261,0xB1,0x2265,0x2264,0x2320,0x2321,0xF7,0x2248,0xB0,0x2219,0xB7,0x221A,0x207F,0xB2,0x25A0,0xA0
};
static const WORD c850[128] = {
    0xC7,0xFC,0xE9,0xE2,0xE4,0xE0,0xE5,0xE7,0xEA,0xEB,0xE8,0xEF,0xEE,0xEC,0xC4,0xC5,
    0xC9,0xE6,0xC6,0xF4,0xF6,0xF2,0xFB,0xF9,0xFF,0xD6,0xDC,0xF8,0xA3,0xD8,0xD7,0x192,
    0xE1,0xED,0xF3,0xFA,0xF1,0xD1,0xAA,0xBA,0xBF,0xAE,0xAC,0xBD,0xBC,0xA1,0xAB,0xBB,
    0x2591,0x2592,0x2593,0x2502,0x2524,0xC1,0xC2,0xC0,0xA9,0x2563,0x2551,0x2557,0x255D,0xA2,0xA5,0x2510,
    0x2514,0x2534,0x252C,0x251C,0x2500,0x253C,0xE3,0xC3,0x255A,0x2554,0x2569,0x2566,0x2560,0x2550,0x256C,0xA4,
    0xF0,0xD0,0xCA,0xCB,0xC8,0x131,0xCD,0xCE,0xCF,0x2518,0x250C,0x2588,0x2584,0xA6,0xCC,0x2580,
    0xD3,0xDF,0xD4,0xD2,0xF5,0xD5,0xB5,0xFE,0xDE,0xDA,0xDB,0xD9,0xFD,0xDD,0xAF,0xB4,
    0xAD,0xB1,0x2017,0xBE,0xB6,0xA7,0xF7,0xB8,0xB0,0xA8,0xB7,0xB9,0xB3,0xB2,0x25A0,0xA0
};
static BYTE oem850;                     /* Codepage 850 statt 437        */
static WORD o_uni(BYTE c)
{
    return c < 0x80 ? c : oem850 ? c850[c - 0x80] : c437[c - 0x80];
}
static BYTE uni_o(WORD c)
{
    const WORD *t = oem850 ? c850 : c437;
    WORD i;
    if (c < 0x80)
        return (BYTE)c;
    for (i = 0; i < 128; i++)
        if (t[i] == c)
            return (BYTE)(0x80 + i);
    return '?';
}

/* ---- Dateien ----------------------------------------------------------- */
static char sysd[FAPI_PATHLEN];         /* X:\DOS\SYSTEM\CONFIG\         */
static char fpath[FAPI_PATHLEN], fpath2[FAPI_PATHLEN];
static char obuf[2048];
static WORD ofill, oh;
static BYTE oerr;

static void o_flush(void)
{
    if (ofill && DosWrite(oh, obuf, ofill) != ofill)
        oerr = 1;
    ofill = 0;
}
static void o_ch(char c)
{
    if (ofill == sizeof(obuf))
        o_flush();
    obuf[ofill++] = c;
}
static void o_s(const char *s)
{
    while (*s)
        o_ch(*s++);
}
/* wortweise: 32-Bit-Schieben je Ziffer kostete auf dem 286 beim Sichern
   Sekunden */
static void o_hex(DWORD v, WORD digits)
{
    WORD w;
    while (digits--) {
        w = digits >= 4 ? (WORD)(v >> 16) : (WORD)v;
        o_ch("0123456789abcdef"[(w >> (4 * (digits & 3))) & 15]);
    }
}
static void o_dec(DWORD v)
{
    char b[12];
    int n = 0;
    WORD hi = (WORD)(v >> 16), lo = (WORD)v, r, t;
    do {                                /* / 10 byteweise, nur 16 Bit    */
        r = hi % 10;
        hi /= 10;
        t = (r << 8) | (lo >> 8);
        r = ((t % 10) << 8) | (lo & 0xFF);
        lo = ((t / 10) << 8) | (r / 10);
        b[n++] = (char)('0' + r % 10);
    } while (hi | lo);
    while (n)
        o_ch(b[--n]);
}

/* Zeichenkette in Anfuehrungszeichen-Schreibweise (Wine): \\ \" \n \x */
static void o_wstr(const WORD FAR *s, WORD n, int key)
{
    WORD i;
    for (i = 0; i < n; i++) {
        WORD c = s[i];
        if (c == '\\') { o_ch('\\'); o_ch('\\'); }
        else if (c == '"' && !key) { o_ch('\\'); o_ch('"'); }
        else if (c == ']' && key) { o_ch('\\'); o_ch(']'); }
        else if (c == '\n') { o_ch('\\'); o_ch('n'); }
        else if (c == '\r') { o_ch('\\'); o_ch('r'); }
        else if (c == 0) { o_ch('\\'); o_ch('0'); }
        else if (c < 0x20 || c > 0x7E) { o_ch('\\'); o_ch('x'); o_hex(c, 4); }
        else if (ofill < sizeof(obuf)) obuf[ofill++] = (char)c;
        else o_ch((char)c);
    }
}

/* Pfad eines Schluessels relativ zur Wurzel rel (Wine: \\ zwischen den Teilen) */
static void o_path(WORD k, WORD rel)
{
    WORD st[64], n = 0;
    for (; k != rel && k != NONE && n < 64; k = K(k).parent)
        st[n++] = k;
    while (n--) {
        WORD c = st[n];
        o_wstr(S_TXT(K(c).name), S_LEN(K(c).name), 1);
        if (n)
            o_s("\\\\");
    }
}

static void o_data(WORD v)
{
    WORD i, n = V(v).len, col = 0;
    DWORD t = V(v).type;
    BYTE FAR *d = V(v).data ? HP(V(v).data) : 0;
    /* als Text nur mit abschliessender Null (die setzt das Einlesen wieder
       dazu) und nicht zu lang (\x.... je Zeichen, LMAX), sonst als Hex */
    if ((t == REG_SZ || t == REG_EXPAND_SZ || (t == REG_MULTI_SZ && n > 2)) &&
        n >= 2 && n <= 16000 && !(n & 1) && !((const WORD FAR *)d)[n / 2 - 1]) {
        WORD m = n / 2 - 1;
        const WORD FAR *w = (const WORD FAR *)d;
        if (t == REG_EXPAND_SZ)
            o_s("str(2):\"");
        else if (t == REG_MULTI_SZ)
            o_s("str(7):\"");
        else
            o_ch('"');
        o_wstr(w, m, 0);
        o_ch('"');
        return;
    }
    if (t == REG_DWORD && n == 4) {
        o_s("dword:");
        o_hex(*(DWORD FAR *)d, 8);
        return;
    }
    if (t == REG_BINARY)
        o_s("hex:");
    else {
        o_s("hex(");
        o_hex(t, t > 15 ? (t > 255 ? 8 : 2) : 1);
        o_s("):");
    }
    for (i = 0; i < n; i++) {
        o_hex(d[i], 2);
        if (i + 1 < n) {
            o_ch(',');
            if (++col == 24) {
                o_s("\\\r\n  ");
                col = 0;
            }
        }
    }
}

static void o_key(WORD k, WORD rel)
{
    static DWORD t0, u, lo, hi;         /* viele Schluessel haben dieselbe */
    static BYTE tok;                    /* Zeit: nur einmal umrechnen      */
    WORD v, c;
    if (K(k).flags & K_VOL)
        return;
    if (k != rel || K(k).val != NONE) { /* "[]": Werte der Wurzel        */
        if (!tok || t0 != K(k).time) {
            tok = 1;
            t0 = K(k).time;
            u = fat_unix(t0);
            unix_ft(u, &lo, &hi);
        }
        o_ch('[');
        o_path(k, rel);
        o_s("] ");
        o_dec(u);
        o_s("\r\n#time=");
        o_hex(hi, 8);
        o_hex(lo, 8);
        o_s("\r\n");
        if (K(k).cls) {
            o_s("#class=\"");
            o_wstr(S_TXT(K(k).cls), S_LEN(K(k).cls), 0);
            o_s("\"\r\n");
        }
        if (K(k).flags & K_LINK)
            o_s("#link\r\n");
        for (v = K(k).val; v != NONE; v = V(v).next) {
            if (V(v).name) {
                o_ch('"');
                o_wstr(S_TXT(V(v).name), S_LEN(V(v).name), 0);
                o_ch('"');
            } else
                o_ch('@');
            o_ch('=');
            o_data(v);
            o_s("\r\n");
        }
        o_s("\r\n");
    }
    for (c = K(k).child; c != NONE; c = K(c).next)
        o_key(c, rel);
}

static const char *hname[4] = {"", "SYSTEM", "SOFTWARE", "DEFAULT"};
static const char *hrel[4] = {"", "\\\\Machine\\\\System", "\\\\Machine\\\\Software", "\\\\User\\\\.Default"};

static WORD hive_root(int h) { return h == 1 ? k_sys : h == 2 ? k_soft : k_def; }

static void hfile(char *d, int h, const char *ext)
{
    scopy(d, sysd, FAPI_PATHLEN);
    scat(d, hname[h], FAPI_PATHLEN);
    scat(d, ext, FAPI_PATHLEN);
}

static BYTE nosave[4];                  /* unvollstaendig gelesen: Datei
                                           nicht durch den Rest ersetzen */
static int hive_save(int h)
{
    if (nosave[h])
        return -1;
    hfile(fpath, h, ".NEW");
    oh = DosCreate(fpath);
    if (FAPI_FAILED(oh))
        return -1;
    ofill = 0;
    oerr = 0;
    o_s("WINE REGISTRY Version 2\r\n;; All keys relative to ");
    o_s(hrel[h]);
    o_s("\r\n#arch=win32\r\n\r\n");
    o_key(hive_root(h), hive_root(h));
    o_s(";; Ende\r\n");
    o_flush();
    if (FAPI_FAILED(DosClose(oh)) || oerr) {   /* auch verzoegerte Fehler */
        DosDelete(fpath);
        return -1;
    }
    hfile(fpath2, h, ".ALT");
    DosDelete(fpath2);
    hfile(fpath, h, ".REG");
    DosMove(fpath, fpath2);
    hfile(fpath2, h, ".NEW");
    if (FAPI_FAILED(DosMove(fpath2, fpath)))
        return -1;
    dirty[h] = 0;
    return 0;
}

/* ---- Einzeldateien mitfuehren (Stufe 3, docs/REGISTRY.md) -------------
   Werte, die Programme beim Start ohne Dienst brauchen, liegen weiter
   auch als Datei in X:\DOS\SYSTEM (bzw. %ETC%) - REGSRV soll ohne
   Oberflaeche keinen Speicher belegen. Die Registry ist die Stelle zum
   Aendern: nach jedem Sichern des SYSTEM-Hives schreibt REGSRV die Datei
   neu, wenn sie abweicht. Beim Start gilt die Datei, wenn sie abweicht
   (dann wurde sie geaendert, waehrend kein Dienst lief) oder der Wert
   fehlt (Uebernahme beim ersten Start). multi = 0: erste Zeile als
   REG_SZ; multi = 1: alle Zeilen ausser Kommentaren (';', REM) und
   Leerzeilen als REG_MULTI_SZ, beim Zurueckschreiben bleiben die
   Kommentare der Datei vorn stehen. */
struct mirror { const char *key, *val, *file; WORD multi; };
static const struct mirror mir[] = {
    { "ControlSet001\\Control\\ComputerName\\ComputerName", "ComputerName", "HOSTNAME", 0 },
    { "ControlSet001\\Services\\ATFW\\Parameters", "Rules", "FIREWALL.INI", 1 },
};
#define NMIR (sizeof(mir) / sizeof(mir[0]))
static char mfile[FAPI_PATHLEN], mtxt[64], mold[64];
static WORD mnam[32], mdat[64];
static char mbig[4096];                 /* ganze Datei (multi)           */
static WORD mbn, mw[4096];              /* Regeln als REG_MULTI_SZ       */

static void m_path(const char *f)
{
    WORD n;
    if (FAPI_FAILED(DosGetEnv("ETC", mfile, sizeof(mfile) - 12)) || !mfile[0]) {
        scopy(mfile, sysd, sizeof(mfile));          /* X:\DOS\SYSTEM\CONFIG\ */
        mfile[14] = 0;                              /* -> X:\DOS\SYSTEM\      */
    } else {
        n = slen(mfile);
        if (mfile[n - 1] != '\\')
            scat(mfile, "\\", sizeof(mfile));
    }
    scat(mfile, f, sizeof(mfile));
}

/* erste Zeile der Datei -> d (ohne Zeilenende); -> Laenge, 0 = keine */
static WORD m_read(char *d, WORD max)
{
    WORD h = DosOpen(mfile), n, i;
    if (FAPI_FAILED(h))
        return 0;
    n = DosRead(h, d, max - 1);
    DosClose(h);
    if (FAPI_FAILED(n))
        n = 0;
    for (i = 0; i < n && d[i] != '\r' && d[i] != '\n'; i++)
        ;
    while (i && (d[i - 1] == ' ' || d[i - 1] == '\t'))
        i--;
    d[i] = 0;
    return i;
}

/* Wert als ANSI -> mtxt; -> Laenge, NONE = kein REG_SZ */
static WORD m_val(WORD k, WORD nn)
{
    WORD i = v_find(k, mnam, nn, 0), n, j;
    const WORD FAR *w;
    if (i == NONE || V(i).type != REG_SZ || !V(i).data)
        return NONE;
    w = (const WORD FAR *)HP(V(i).data);
    n = V(i).len / 2;
    for (j = 0; j < n && j < sizeof(mtxt) - 1 && w[j]; j++)
        mtxt[j] = (char)uni_o(w[j]);
    mtxt[j] = 0;
    return j;
}

static int m_eq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* ganze Datei -> mbig/mbn (0 = keine); mbad: es gibt sie, sie ist aber
   zu lang oder nicht lesbar - dann bleibt sie, wie sie ist */
static BYTE mbad;
static WORD m_all(void)
{
    WORD h = DosOpen(mfile), n;
    mbn = 0;
    mbad = 0;
    if (FAPI_FAILED(h))
        return 0;
    n = DosRead(h, mbig, sizeof(mbig) - 1);
    DosClose(h);
    if (FAPI_FAILED(n) || n == sizeof(mbig) - 1)
        mbad = 1;
    else
        mbn = n;
    mbig[mbn] = 0;
    return mbn;
}

/* Datei neu schreiben: erst REGSRV.NEW daneben, dann umbenennen - auf
   voller Platte bliebe sonst die halbe Datei, und beim naechsten Start
   gaelte sie */
static char mtmp[FAPI_PATHLEN];
static BYTE merr;
static WORD m_create(void)
{
    WORD i;
    scopy(mtmp, mfile, sizeof(mtmp));
    for (i = slen(mtmp); i && mtmp[i - 1] != '\\'; i--)
        ;
    mtmp[i] = 0;
    scat(mtmp, "REGSRV.NEW", sizeof(mtmp));
    merr = 0;
    return DosCreate(mtmp);
}

static void m_done(WORD h)
{
    if (FAPI_FAILED(DosClose(h)) || merr) {
        DosDelete(mtmp);
        return;
    }
    DosDelete(mfile);
    DosMove(mtmp, mfile);
}

/* Zeile ab o: Anfang (ohne Leerraum) in *b, Ende in *e; -> naechste */
static WORD m_line(WORD o, WORD *b, WORD *e)
{
    WORD i;
    while (o < mbn && (mbig[o] == ' ' || mbig[o] == '\t'))
        o++;
    *b = o;
    for (i = o; i < mbn && mbig[i] != '\r' && mbig[i] != '\n'; i++)
        ;
    *e = i;
    while (*e > o && (mbig[*e - 1] == ' ' || mbig[*e - 1] == '\t'))
        (*e)--;
    if (i < mbn && mbig[i] == '\r')
        i++;
    if (i < mbn && mbig[i] == '\n')
        i++;
    return i;
}

/* Kommentar oder Leerzeile? */
static int m_rem(WORD b, WORD e)
{
    char c;
    if (b >= e || mbig[b] == ';')
        return 1;
    if (e - b < 3 || (mbig[b] | 0x20) != 'r' || (mbig[b + 1] | 0x20) != 'e' ||
        (mbig[b + 2] | 0x20) != 'm')
        return 0;
    c = e - b > 3 ? mbig[b + 3] : ' ';
    return c == ' ' || c == '\t';
}

/* Regelzeilen aus mbig -> mw als REG_MULTI_SZ; -> Laenge in Worten */
static WORD m_rules(void)
{
    WORD o = 0, b, e, n = 0;
    while (o < mbn) {
        o = m_line(o, &b, &e);
        if (m_rem(b, e) || n + (e - b) + 2 > sizeof(mw) / 2)
            continue;
        while (b < e)
            mw[n++] = o_uni((BYTE)mbig[b++]);
        mw[n++] = 0;
    }
    mw[n++] = 0;
    return n;
}

/* stimmt der Wert (k, nn) mit mw[0..n) ueberein? -1 = kein REG_MULTI_SZ */
static int m_same(WORD k, WORD nn, WORD n)
{
    WORD i = v_find(k, mnam, nn, 0), j;
    const WORD FAR *w;
    if (i == NONE || V(i).type != REG_MULTI_SZ || !V(i).data)
        return -1;
    if (V(i).len != 2 * n)
        return 0;
    w = (const WORD FAR *)HP(V(i).data);
    for (j = 0; j < n; j++)
        if (w[j] != mw[j])
            return 0;
    return 1;
}

static void m_wr(WORD h, const char *p, WORD n)
{
    if (n && DosWrite(h, p, n) != n)
        merr = 1;
}

/* Datei aus dem Wert neu schreiben: Kommentare der alten Datei, dann
   die Regeln */
static void m_multi_out(WORD k, WORD nn)
{
    WORD i = v_find(k, mnam, nn, 0), j, o, b, e, h, n, c;
    const WORD FAR *w;
    if (i == NONE || V(i).type != REG_MULTI_SZ || !V(i).data)
        return;
    m_all();
    n = m_rules();
    if (mbad || m_same(k, nn, n) == 1)
        return;
    h = m_create();
    if (FAPI_FAILED(h))
        return;
    for (o = 0; o < mbn; ) {
        WORD a = o;
        o = m_line(o, &b, &e);
        if (m_rem(b, e)) {
            m_wr(h, mbig + a, o - a);
            if (o == mbn && mbig[o - 1] != '\n')
                m_wr(h, "\r\n", 2);
        }
    }
    w = (const WORD FAR *)HP(V(i).data);
    n = V(i).len / 2;
    for (j = 0; j < n && w[j]; ) {
        for (c = 0; j < n && w[j] && c < sizeof(mtxt); j++)
            mtxt[c++] = (char)uni_o(w[j]);
        m_wr(h, mtxt, c);
        if (j >= n || !w[j]) {
            m_wr(h, "\r\n", 2);
            j++;
        }
    }
    m_done(h);
}

static void mirror_in(void)
{
    WORD m, k, nn, n, j;
    for (m = 0; m < NMIR; m++) {
        m_path(mir[m].file);
        if (mir[m].multi) {
            if (!m_all())
                continue;
            n = m_rules();
            nn = a2w(mir[m].val, mnam);
            k = mkpath(k_sys, mir[m].key, 0);
            if (k != NONE && m_same(k, nn, n) != 1 &&
                !v_set(k, mnam, nn, REG_MULTI_SZ, (void FAR *)mw, 2 * n))
                dirty[1] = 1;
            continue;
        }
        n = m_read(mold, sizeof(mold));
        if (!n)
            continue;
        nn = a2w(mir[m].val, mnam);
        k = mkpath(k_sys, mir[m].key, 0);
        if (k == NONE)
            continue;
        if (m_val(k, nn) == n && m_eq(mtxt, mold))
            continue;
        for (j = 0; j < n; j++)
            mdat[j] = o_uni((BYTE)mold[j]);
        mdat[n] = 0;
        if (!v_set(k, mnam, nn, REG_SZ, (void FAR *)mdat, 2 * (n + 1)))
            dirty[1] = 1;
    }
}

static void mirror_out(void)
{
    WORD m, k, nn, n, h;
    DWORD st;
    for (m = 0; m < NMIR; m++) {
        nn = a2w(mir[m].key, ubuf);
        k = walk(k_sys, ubuf, nn, 0, 0, &st, 0);
        if (k == NONE)
            continue;
        nn = a2w(mir[m].val, mnam);
        m_path(mir[m].file);
        if (mir[m].multi) {
            m_multi_out(k, nn);
            continue;
        }
        n = m_val(k, nn);
        if (n == NONE || !n)
            continue;
        if (m_read(mold, sizeof(mold)) == n && m_eq(mtxt, mold))
            continue;
        h = m_create();
        if (FAPI_FAILED(h))
            continue;
        m_wr(h, mtxt, n);
        m_wr(h, "\r\n", 2);
        m_done(h);
    }
}


/* ---- NETUSE.LST <-> HKCU\Network (wie NT) --------------------------------
   Gemerkte Netzverbindungen von NET USE: je Laufwerk ein Schluessel
   HKCU\Network\<L> (L = Buchstabe bzw. LPT1..3) mit RemotePath, UserName,
   ProviderName, ConnectionType (1 Laufwerk, 2 Drucker) wie NT, dazu
   NoSign (DWORD, AT-DOS: /NOSIGN); die Vorgabe PERSISTENT=YES|NO als
   SaveConnections ("yes"/"no") unter ...\Network\Persistent Connections.
   Datei immer X:\DOS\SYSTEM\NETUSE.LST (wie NET.EXE, ohne ETC). Verglichen
   wird in einer einheitlichen Form (nu_canon): Kopfzeile, dann je
   Verbindung "L: \\Rechner\Freigabe [/USER:x] [/NOSIGN]". */
#define NU_KEY  "Network"
#define NU_PER  "Software\\Microsoft\\Windows NT\\CurrentVersion\\Network\\Persistent Connections"
#define NU_MAX 4088
static char nuf[4096], nur[4096];       /* aus Datei / aus Registry      */
static WORD nufn, nurn;
static char nkp[16];                    /* "Network\\L"                 */

static void nu_path(void)
{
    scopy(mfile, sysd, sizeof(mfile));
    mfile[14] = 0;                      /* X:\DOS\SYSTEM\                */
    scat(mfile, "NETUSE.LST", sizeof(mfile));
}

static void nu_put(char *b, WORD *n, const char FAR *t, WORD len)
{
    while (len-- && *n < NU_MAX)
        b[(*n)++] = *t++;
}

static void nu_s(char *b, WORD *n, const char *t)
{
    nu_put(b, n, t, slen(t));
}

static int nu_upc(char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

/* Datei (mbig) -> nuf in einheitlicher Form */
static void nu_from_file(void)
{
    WORD o = 0, b, e, i, w, q;
    int per = 1;
    nufn = 0;
    if (mbn >= 12 && mbig[0] == 'P' && mbig[10] == '=')
        per = nu_upc(mbig[11]) != 'N';
    nu_s(nuf, &nufn, per ? "PERSISTENT=YES\r\n" : "PERSISTENT=NO\r\n");
    while (o < mbn) {
        o = m_line(o, &b, &e);
        if (m_rem(b, e) || (mbig[b] == 'P' && e > b + 1 && mbig[b + 1] != ':'))
            continue;                   /* Kommentar, Kopfzeile          */
        for (i = b; i < e && mbig[i] != ':'; i++)
            ;
        if (i >= e || i == b || i - b > 4)
            continue;
        for (w = b; w < i && nufn < NU_MAX; w++)
            nuf[nufn++] = (char)nu_upc(mbig[w]);
        nu_s(nuf, &nufn, ":");
        for (w = i + 1; w < e; ) {      /* Woerter einzeln, ein Leerzeichen */
            while (w < e && (mbig[w] == ' ' || mbig[w] == '\t'))
                w++;
            if (w >= e)
                break;
            nu_s(nuf, &nufn, " ");
            for (q = 0; w < e && (q || (mbig[w] != ' ' && mbig[w] != '\t')); w++) {
                q ^= mbig[w] == '"';    /* "\\\\Rechner\\Meine Daten"      */
                nu_put(nuf, &nufn, mbig + w, 1);
            }
        }
        nu_s(nuf, &nufn, "\r\n");
    }
}

/* REG_SZ-Wert name von k als ANSI anhaengen; -> Laenge, 0 = keiner */
static WORD nu_val(WORD k, const char *name, char *b, WORD *n)
{
    WORD nn = a2w(name, mnam), i = v_find(k, mnam, nn, 0), j, c = 0;
    const WORD FAR *w;
    if (i == NONE || V(i).type != REG_SZ || !V(i).data)
        return 0;
    w = (const WORD FAR *)HP(V(i).data);
    for (j = 0; j < V(i).len / 2 && w[j] && *n < NU_MAX; j++, c++)
        b[(*n)++] = (char)uni_o(w[j]);
    return c;
}

/* dasselbe mit " vor pre und hinter dem Wert, wenn er Leerzeichen hat */
static WORD nu_valq(WORD k, const char *pre, const char *name, char *b, WORD *n)
{
    WORD at = *n, i, c;
    nu_s(b, n, pre);
    i = *n;
    c = nu_val(k, name, b, n);
    if (!c) {
        *n = at;
        return 0;
    }
    for (; i < *n && b[i] != ' '; i++)
        ;
    if (i < *n && *n < NU_MAX - 1) {
        for (i = *n; i > at; i--)
            b[i] = b[i - 1];
        b[at] = '"';
        (*n)++;
        b[(*n)++] = '"';
    }
    return c;
}

static DWORD nu_dw(WORD k, const char *name)
{
    WORD nn = a2w(name, mnam), i = v_find(k, mnam, nn, 0);
    if (i == NONE || V(i).type != REG_DWORD || !V(i).data || V(i).len < 4)
        return 0;
    return *(DWORD FAR *)HP(V(i).data);
}

/* Registry -> nur in einheitlicher Form; -> 0 = nichts eingetragen */
static int nu_from_reg(void)
{
    WORD kn, kp, c, j, m;
    DWORD st;
    const WORD FAR *t;
    int any = 0;
    nurn = 0;
    m = a2w(NU_PER, ubuf);
    kp = walk(k_def, ubuf, m, 0, 0, &st, 0);
    j = nurn;
    if (kp != NONE && nu_val(kp, "SaveConnections", nur, &nurn)) {
        any = 1;
        c = nu_upc(nur[j]) == 'N';
        nurn = j;
        nu_s(nur, &nurn, c ? "PERSISTENT=NO\r\n" : "PERSISTENT=YES\r\n");
    } else
        nu_s(nur, &nurn, "PERSISTENT=YES\r\n");
    m = a2w(NU_KEY, ubuf);
    kn = walk(k_def, ubuf, m, 0, 0, &st, 0);
    if (kn == NONE)
        return any;
    for (c = K(kn).child; c != NONE; c = K(c).next) {
        any = 1;
        t = S_TXT(K(c).name);
        j = nurn;
        for (m = 0; m < S_LEN(K(c).name) && m < 4; m++)
            if (nurn < NU_MAX)
                nur[nurn++] = (char)nu_upc((char)uni_o(t[m]));
        nu_s(nur, &nurn, ": ");
        if (!nu_valq(c, "", "RemotePath", nur, &nurn)) {
            nurn = j;                   /* ohne Pfad: kein Eintrag       */
            continue;
        }
        j = nurn;
        nu_s(nur, &nurn, " ");
        if (!nu_valq(c, "/USER:", "UserName", nur, &nurn))
            nurn = j;
        if (nu_dw(c, "NoSign"))
            nu_s(nur, &nurn, " /NOSIGN");
        nu_s(nur, &nurn, "\r\n");
    }
    return any;
}

static void nu_setsz(WORD k, const char *name, const char *t, WORD n)
{
    WORD nn = a2w(name, mnam), i, j = 0;
    for (i = 0; i < n && j < 4094; i++)
        if (t[i] != '"')                /* nur in der Datei noetig       */
            mw[j++] = o_uni((BYTE)t[i]);
    mw[j] = 0;
    v_set(k, mnam, nn, REG_SZ, (void FAR *)mw, 2 * (j + 1));
}

static void nu_setdw(WORD k, const char *name, DWORD v)
{
    WORD nn = a2w(name, mnam);
    v_set(k, mnam, nn, REG_DWORD, (void FAR *)&v, 4);
}

static WORD nu_word(WORD w, WORD e)     /* Ende des Worts in nuf         */
{
    WORD q = 0;
    for (; w < e && (q || nuf[w] != ' '); w++)
        q ^= nuf[w] == '"';
    return w;
}

/* nuf (einheitliche Form) -> Registry: Network neu aufbauen */
static void nu_to_reg(void)
{
    WORD kn, k, o = 0, e, i, w, a;
    char nm[6];
    k = mkpath(k_def, NU_PER, 0);
    if (k != NONE)
        nu_setsz(k, "SaveConnections", nuf[11] == 'N' ? "no" : "yes", nuf[11] == 'N' ? 2 : 3);
    kn = mkpath(k_def, NU_KEY, 0);
    if (kn == NONE)
        return;
    while ((k = K(kn).child) != NONE) { /* alte Eintraege weg            */
        k_unlink(k);
        k_kill(k);
    }
    while (o < nufn && nuf[o] != '\n')  /* Kopfzeile                     */
        o++;
    for (o++; o < nufn; o = e + 2) {
        for (e = o; e < nufn && nuf[e] != '\r'; e++)
            ;
        for (i = o; i < e && nuf[i] != ':' && i - o < sizeof(nm) - 1; i++)
            nm[i - o] = nuf[i];
        nm[i - o] = 0;
        scopy(nkp, NU_KEY "\\", sizeof(nkp));
        scat(nkp, nm, sizeof(nkp));
        k = mkpath(k_def, nkp, 0);
        if (k == NONE)
            continue;
        w = i + 2;                      /* hinter ": "                   */
        a = nu_word(w, e);
        nu_setsz(k, "RemotePath", nuf + w, a - w);
        nu_setsz(k, "ProviderName", "Microsoft Windows Network", 25);
        nu_setdw(k, "ConnectionType", nm[0] && nm[1] ? 2 : 1);
        nu_setdw(k, "NoSign", 0);
        nu_setsz(k, "UserName", "", 0);
        while (a < e) {
            w = ++a;
            a = nu_word(w, e);
            if (w < e && nuf[w] == '"')
                w++;
            if (a - w > 6 && nu_upc(nuf[w + 1]) == 'U' && nuf[w + 5] == ':')
                nu_setsz(k, "UserName", nuf + w + 6, a - w - 6);
            else if (a - w == 7 && nu_upc(nuf[w + 1]) == 'N')
                nu_setdw(k, "NoSign", 1);
        }
    }
    dirty[3] = 1;
}

static int nu_same(void)
{
    WORD i;
    if (nufn != nurn)
        return 0;
    for (i = 0; i < nufn; i++)
        if (nuf[i] != nur[i])
            return 0;
    return 1;
}

/* beim Start: Datei gilt, wenn sie abweicht */
static void netuse_in(void)
{
    nu_path();
    if (!m_all())
        return;
    nu_from_file();
    nu_from_reg();
    if (!nu_same())
        nu_to_reg();
}

/* nach dem Sichern von DEFAULT: Datei nachziehen, wenn sie abweicht */
static void netuse_out(void)
{
    WORD h;
    if (!nu_from_reg())
        return;
    nu_path();
    m_all();
    nu_from_file();
    if (mbad || nu_same())
        return;
    h = m_create();
    if (FAPI_FAILED(h))
        return;
    m_wr(h, nur, nurn);
    m_done(h);
}

static BYTE sfail;                      /* letztes Sichern gescheitert   */
static int save_all(void)
{
    int h;
    sfail = 0;
    for (h = 1; h <= 3; h++)
        if (dirty[h]) {
            if (hive_save(h))
                sfail = 1;
            else if (h == 1)
                mirror_out();
            else if (h == 3)
                netuse_out();
        }
    return sfail;
}

/* ---- Einlesen ------------------------------------------------------------ */
static char ibuf[2048];
static WORD ih, ipos, ilen;
static BYTE ieof, ierr;                 /* Ende, Lesefehler              */
static WORD lsel;                       /* Zeile (bis 64 KB)             */
static WORD dsel;                       /* Daten eines Werts             */
/* Beide Puffer (128 KB) nur waehrend Laden und Import: der Dienst
   laeuft die ganze Sitzung und belegte sie vorher dauernd (A4,
   docs/OPTIMIERUNG.md) */
static int bufs_get(void)
{
    if (lsel)
        return 1;
    lsel = DosAllocSeg(0);
    if (FAPI_FAILED(lsel)) {
        lsel = 0;
        return 0;
    }
    dsel = DosAllocSeg(0);
    if (FAPI_FAILED(dsel)) {
        DosFreeSeg(lsel);
        lsel = dsel = 0;
        return 0;
    }
    return 1;
}
static void bufs_put(void)
{
    if (lsel) {
        DosFreeSeg(dsel);
        DosFreeSeg(lsel);
        lsel = dsel = 0;
    }
}
#define LINE ((char FAR *)MK_FP(lsel, 0))
#define DATA ((BYTE FAR *)MK_FP(dsel, 0))
#define LMAX 60000u                     /* dahinter ein Name (NAMEW)     */
#define NAMEW ((WORD FAR *)MK_FP(lsel, 61000u))

static int i_ch(void)
{
    if (ipos >= ilen) {
        if (ieof)
            return -1;
        ilen = DosRead(ih, ibuf, sizeof(ibuf));
        ipos = 0;
        if (FAPI_FAILED(ilen) || !ilen) {
            if (ilen)
                ierr = 1;
            ieof = 1;
            ilen = 0;
            return -1;
        }
    }
    return (BYTE)ibuf[ipos++];
}

/* Zeile lesen -> Laenge, -1 Ende. Fortsetzungen ("\" am Ende) holt
   i_value selbst: in einem Stueck passten nur rund 21.000 Byte */
static long i_line(void)
{
    WORD n = 0;
    int c;
    for (;;) {
        c = i_ch();
        if (c < 0) {
            if (!n)
                return -1;
            break;
        }
        if (c == '\r')
            continue;
        if (c == '\n')
            break;
        if (n < LMAX - 1)
            LINE[n++] = (char)c;
    }
    LINE[n] = 0;
    return n;
}

static int hexd(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Zeichenkette in "..." ab s (hinter dem ersten "): Escapes von Wine und
   REGEDIT4, ANSI = Windows-1252. -> Zeichen in w, *end hinter dem " */
static WORD q_str(const char FAR *s, WORD FAR *w, WORD max, const char FAR **end, int key)
{
    WORD n = 0;
    while (*s && n < max) {
        BYTE c = (BYTE)*s;
        if ((c == '"' && !key) || (c == ']' && key))
            break;
        s++;
        if (c == '\\' && *s) {
            c = (BYTE)*s++;
            if (c == 'n') { w[n++] = '\n'; continue; }
            if (c == 'r') { w[n++] = '\r'; continue; }
            if (c == 't') { w[n++] = '\t'; continue; }
            if (c == '0') { w[n++] = 0; continue; }
            if (c == 'x') {
                WORD v = 0, k = 0;
                while (k < 4 && hexd(*s) >= 0) {
                    v = (v << 4) | hexd(*s++);
                    k++;
                }
                w[n++] = v;
                continue;
            }
            w[n++] = a_uni(c);
            continue;
        }
        w[n++] = a_uni(c);
    }
    if (end)
        *end = *s ? s + 1 : s;
    return n;
}

/* Wert aus "Text" bzw. dword:/hex(n):/str(n): nach DATA -> Laenge, Typ */
static int i_value(const char FAR *s, DWORD *type, WORD *len, int ansi)
{
    WORD n = 0;
    const char FAR *e;
    if (*s == '"') {
        WORD m = q_str(s + 1, (WORD FAR *)DATA, 30000, &e, 0);
        ((WORD FAR *)DATA)[m] = 0;
        *type = REG_SZ;
        *len = 2 * m + 2;
        return 0;
    }
    if (*s == '-') {                    /* "name"=- loeschen             */
        *type = 0xFFFFFFFFUL;
        return 0;
    }
    if (!fstrnicmp_(s, "str(", 4)) {
        DWORD t = 0;
        WORD m;
        s += 4;
        while (hexd(*s) >= 0)
            t = (t << 4) | hexd(*s++);
        if (*s++ != ')' || *s++ != ':' || *s++ != '"')
            return -1;
        m = q_str(s, (WORD FAR *)DATA, 30000, &e, 0);
        /* bis 30.12.2026 kam bei jedem Sichern und Lesen eine Null dazu */
        if (t == REG_MULTI_SZ)
            while (m > 1 && !((WORD FAR *)DATA)[m - 1] && !((WORD FAR *)DATA)[m - 2])
                m--;
        else
            while (m && !((WORD FAR *)DATA)[m - 1])
                m--;
        ((WORD FAR *)DATA)[m] = 0;
        if (t == REG_MULTI_SZ && (!m || ((WORD FAR *)DATA)[m - 1]))
            ((WORD FAR *)DATA)[++m] = 0;
        *type = t;
        *len = 2 * m + 2;
        return 0;
    }
    if (!fstrnicmp_(s, "dword:", 6)) {
        DWORD v = 0;
        s += 6;
        while (hexd(*s) >= 0)
            v = (v << 4) | hexd(*s++);
        *(DWORD FAR *)DATA = v;
        *type = REG_DWORD;
        *len = 4;
        return 0;
    }
    if (!fstrnicmp_(s, "hex", 3)) {
        DWORD t = REG_BINARY;
        s += 3;
        if (*s == '(') {
            t = 0;
            for (s++; hexd(*s) >= 0; s++)
                t = (t << 4) | hexd(*s);
            if (*s++ != ')')
                return -1;
        }
        if (*s++ != ':')
            return -1;
        while (n < 65000u) {
            int a, b;
            while (*s == ' ' || *s == ',' || *s == '\t')
                s++;
            if (*s == '\\' && !s[1]) {  /* geht in der naechsten Zeile weiter */
                if (i_line() < 0)
                    break;
                s = LINE;
                continue;
            }
            if ((a = hexd(*s)) < 0 || (b = hexd(s[1])) < 0)
                break;
            DATA[n++] = (BYTE)(a * 16 + b);
            s += 2;
        }
        if (ansi && (t == REG_SZ || t == REG_EXPAND_SZ || t == REG_MULTI_SZ) && n <= 32000) {
            WORD i;                     /* REGEDIT4: Bytes der Codepage  */
            for (i = n; i--; )
                ((WORD FAR *)DATA)[i] = a_uni(DATA[i]);
            n *= 2;
        }
        *type = t;
        *len = n;
        return 0;
    }
    return -1;
}

int fstrnicmp_(const char FAR *a, const char *b, WORD n)
{
    while (n--) {
        char x = *a++, y = *b++;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y)
            return 1;
        if (!x)
            return 0;
    }
    return 0;
}

/* Hauptschluessel am Anfang eines REGEDIT-Pfads -> Schluessel, Laenge */
static WORD root_of(const WORD FAR *w, WORD n, WORD *skip)
{
    static const struct { const char *nm; DWORD h; } r[] = {
        {"HKEY_CLASSES_ROOT", HKEY_CLASSES_ROOT}, {"HKCR", HKEY_CLASSES_ROOT},
        {"HKEY_CURRENT_USER", HKEY_CURRENT_USER}, {"HKCU", HKEY_CURRENT_USER},
        {"HKEY_LOCAL_MACHINE", HKEY_LOCAL_MACHINE}, {"HKLM", HKEY_LOCAL_MACHINE},
        {"HKEY_USERS", HKEY_USERS}, {"HKU", HKEY_USERS},
        {"HKEY_CURRENT_CONFIG", HKEY_CURRENT_CONFIG}, {"HKCC", HKEY_CURRENT_CONFIG}
    };
    WORD i, j;
    DWORD st;
    for (i = 0; i < sizeof(r) / sizeof(r[0]); i++) {
        for (j = 0; r[i].nm[j] && j < n && upw(w[j]) == (BYTE)r[i].nm[j]; j++)
            ;
        if (!r[i].nm[j] && (j == n || w[j] == '\\')) {
            *skip = j;
            return hkey(r[i].h, &st);
        }
    }
    return NONE;
}

/* REGEDIT4/5 und REGEDIT 3.1 ("HKEY_CLASSES_ROOT\x = wert") einlesen.
   -> Zahl der Schluessel, -1 Datei nicht da, -2 Lesefehler, -3 kein
   Speicher */
static long reg_import(const char *path)
{
    long n;
    WORD cur = NONE, sk, cnt = 0, full = 0;
    DWORD st;
    WORD FAR *w = NAMEW;
    ih = DosOpen(path);
    if (FAPI_FAILED(ih))
        return -1;
    ipos = ilen = 0;
    ieof = ierr = 0;
    while ((n = i_line()) >= 0) {
        char FAR *s = LINE;
        const char FAR *e;
        WORD m;
        while (*s == ' ' || *s == '\t')
            s++;
        if (*s == '[') {
            int del = s[1] == '-';
            const char FAR *q = s + 1 + del;
            for (m = 0; q[m] && m < 1000; m++)      /* \ ist hier Trenner */
                w[m] = a_uni((BYTE)q[m]);
            while (m && w[m - 1] != ']')
                m--;
            if (m)
                m--;
            cur = root_of(w, m, &sk);
            if (cur == NONE)
                continue;
            if (del) {
                WORD k = walk(cur, w + sk, m - sk, 0, 0, &st, 0);
                if (k != NONE && K(k).parent != NONE && !(K(k).flags & K_HIVE)) {
                    k_unlink(k);
                    k_kill(k);
                }
                cur = NONE;
                continue;
            }
            cur = walk(cur, w + sk, m - sk, 1, 0, &st, 0);
            if (cur != NONE)
                cnt++;
            else if (st == STATUS_NO_MEMORY)
                full = 1;
            continue;
        }
        if (!fstrnicmp_(s, "HKEY_", 5)) {   /* REGEDIT 3.1             */
            WORD k;
            for (m = 0; s[m] && !(s[m] == ' ' && s[m + 1] == '=') && m < 1000; m++)
                w[m] = a_uni((BYTE)s[m]);
            k = root_of(w, m, &sk);
            if (k == NONE)
                continue;
            k = walk(k, w + sk, m - sk, 1, 0, &st, 0);
            if (k == NONE)
                continue;
            cnt++;
            if (s[m] == ' ' && s[m + 1] == '=') {
                WORD l = 0;
                const char FAR *v = s + m + 2;
                if (*v == ' ')
                    v++;
                while (v[l] && l < 30000)
                    ((WORD FAR *)DATA)[l] = a_uni((BYTE)v[l]), l++;
                ((WORD FAR *)DATA)[l] = 0;
                v_set(k, 0, 0, REG_SZ, DATA, 2 * l + 2);
            }
            continue;
        }
        if (cur == NONE)
            continue;
        if (*s == '@' || *s == '"') {
            DWORD t;
            WORD len = 0, vn = 0;
            if (*s == '"') {
                vn = q_str(s + 1, w, REG_VNAMEMAX, &e, 0);
                s = (char FAR *)e;
            } else
                s++;
            while (*s == ' ')
                s++;
            if (*s++ != '=')
                continue;
            while (*s == ' ')
                s++;
            if (i_value(s, &t, &len, 1))
                continue;
            if (t == 0xFFFFFFFFUL) {
                WORD prev, v = v_find(cur, w, vn, &prev);
                if (v != NONE) {
                    if (prev == NONE)
                        K(cur).val = V(v).next;
                    else
                        V(prev).next = V(v).next;
                    v_free(v);
                    touch(cur);
                }
                continue;
            }
            if (t == REG_LINK && vn == 17)
                K(cur).flags |= K_LINK;
            if (v_set(cur, w, vn, t, DATA, len))
                full = 1;
        }
    }
    DosClose(ih);
    return ierr ? -2 : full ? -3 : (long)cnt;
}

/* Hive im Format von Wine einlesen */
static int hive_load(int h)
{
    static const char *const ext[3] = {".REG", ".NEW", ".ALT"};
    long n;
    WORD cur = NONE, root = hive_root(h), x;
    DWORD st;
    WORD FAR *w = NAMEW;
    ierr = 0;
    for (x = 0; ; x++) {                /* .NEW: Abbruch beim Umbenennen,
                                           .ALT: .REG fehlt oder ist leer */
        if (x == 3) {
            nosave[h] = ierr;
            return -1;
        }
        hfile(fpath, h, ext[x]);
        ih = DosOpen(fpath);
        if (FAPI_FAILED(ih))
            continue;
        ipos = ilen = 0;
        ieof = 0;
        if (i_line() >= 0 && !fstrnicmp_(LINE, "WINE REGISTRY", 13))
            break;
        DosClose(ih);
    }
    ierr = 0;
    while ((n = i_line()) >= 0) {
        char FAR *s = LINE;
        const char FAR *e;
        WORD m, i, j;
        if (*s == '[') {
            m = q_str(s + 1, w, 1000, &e, 1);
            /* Wine verdoppelt \ zwischen den Teilen: "\\" -> "\" (q_str
               macht schon aus \\ ein \) */
            for (i = j = 0; i < m; i++)
                w[j++] = w[i];
            cur = walk(root, w, j, 1, 0, &st, 0);
            if (cur == NONE && st == STATUS_NO_MEMORY)
                nosave[h] = 1;
            continue;
        }
        if (cur == NONE)
            continue;
        if (*s == '#') {
            if (!fstrnicmp_(s, "#link", 5))
                K(cur).flags |= K_LINK;
            else if (!fstrnicmp_(s, "#class=\"", 8)) {
                m = q_str(s + 8, w, 1000, &e, 0);
                h_free(K(cur).cls);
                K(cur).cls = s_new(w, m);
            }
            continue;
        }
        if (*s == '@' || *s == '"') {
            DWORD t;
            WORD len = 0, vn = 0;
            if (*s == '"') {
                vn = q_str(s + 1, w, REG_VNAMEMAX, &e, 0);
                s = (char FAR *)e;
            } else
                s++;
            if (*s++ != '=')
                continue;
            if (i_value(s, &t, &len, 0) || t == 0xFFFFFFFFUL)
                continue;
            if (v_set(cur, w, vn, t, DATA, len))
                nosave[h] = 1;
        }
    }
    DosClose(ih);
    if (ierr)
        nosave[h] = 1;
    return 0;
}

/* ---- REGEDIT4 schreiben ------------------------------------------------ */
static void e_name(WORD k)
{
    static const char *hk[] = {"HKEY_LOCAL_MACHINE", "HKEY_USERS"};
    WORD st[64], n = 0, top;
    for (; k != NONE && k != k_mach && k != k_user && n < 64; k = K(k).parent)
        st[n++] = k;
    top = k == k_mach ? 0 : 1;
    o_s(hk[top]);
    while (n--) {
        WORD i, c = st[n];
        o_ch('\\');
        for (i = 0; i < S_LEN(K(c).name); i++)
            o_ch((char)uni_a(S_TXT(K(c).name)[i]));
    }
}

static void e_str(const WORD FAR *s, WORD n)
{
    WORD i;
    for (i = 0; i < n; i++) {
        BYTE c = uni_a(s[i]);
        if (c == '\\' || c == '"')
            o_ch('\\');
        o_ch((char)c);
    }
}

static void e_key(WORD k)
{
    WORD v, c, i;
    if (K(k).flags & K_VOL && k != k_hw)
        ;
    o_s("\r\n[");
    e_name(k);
    o_s("]\r\n");
    for (v = K(k).val; v != NONE; v = V(v).next) {
        BYTE FAR *d = V(v).data ? HP(V(v).data) : 0;
        WORD n = V(v).len;
        if (V(v).name) {
            o_ch('"');
            e_str(S_TXT(V(v).name), S_LEN(V(v).name));
            o_ch('"');
        } else
            o_ch('@');
        o_ch('=');
        for (i = 0; i < n / 2 && ((WORD FAR *)d)[i] >= ' '; i++)
            ;                           /* Zeilenwechsel: nur als Hex    */
        if (V(v).type == REG_SZ && !(n & 1) && i + 1 >= n / 2) {
            WORD m = n / 2;
            if (m && !((WORD FAR *)d)[m - 1])
                m--;
            o_ch('"');
            e_str((WORD FAR *)d, m);
            o_ch('"');
        } else if (V(v).type == REG_DWORD && n == 4) {
            o_s("dword:");
            o_hex(*(DWORD FAR *)d, 8);
        } else if ((V(v).type == REG_SZ || V(v).type == REG_EXPAND_SZ ||
                    V(v).type == REG_MULTI_SZ) && !(n & 1)) {
            WORD col = 0;               /* REGEDIT4: Bytes der Codepage  */
            o_s(V(v).type == REG_SZ ? "hex(1):" : V(v).type == REG_EXPAND_SZ ? "hex(2):" : "hex(7):");
            for (i = 0; i < n / 2; i++) {
                o_hex(uni_a(((WORD FAR *)d)[i]), 2);
                if (i + 1 < n / 2) {
                    o_ch(',');
                    if (++col == 24) {
                        o_s("\\\r\n  ");
                        col = 0;
                    }
                }
            }
        } else {
            WORD col = 0;
            if (V(v).type == REG_BINARY)
                o_s("hex:");
            else {
                o_s("hex(");
                o_hex(V(v).type, V(v).type > 15 ? 8 : 1);
                o_s("):");
            }
            for (i = 0; i < n; i++) {
                o_hex(d[i], 2);
                if (i + 1 < n) {
                    o_ch(',');
                    if (++col == 24) {
                        o_s("\\\r\n  ");
                        col = 0;
                    }
                }
            }
        }
        o_s("\r\n");
    }
    for (c = K(k).child; c != NONE; c = K(c).next)
        e_key(c);
}

static int reg_export(WORD k, const char *path)
{
    oh = DosCreate(path);
    if (FAPI_FAILED(oh))
        return -1;
    ofill = 0;
    oerr = 0;
    o_s("REGEDIT4\r\n");
    if (k == k_root) {                  /* alles (REGEDIT /E ohne Pfad)  */
        e_key(k_mach);
        e_key(k_user);
    } else
        e_key(k);
    o_s("\r\n");
    o_flush();
    return FAPI_FAILED(DosClose(oh)) || oerr ? -2 : 0;
}

/* ---- Anfragen ------------------------------------------------------------- */
static char rqb[REG_MSGMAX + 2], rpb[REG_MSGMAX + 2];
#define RQ ((struct reg_rq *)rqb)
#define RP ((struct reg_rp *)rpb)
#define RQNAME ((WORD *)(rqb + sizeof(struct reg_rq)))
#define RPDATA ((char *)(rpb + sizeof(struct reg_rp)))
#define RPMAX  (REG_MSGMAX - sizeof(struct reg_rp))

static WORD rp_name(DWORD s, WORD at)   /* Name in die Antwort -> Bytes  */
{
    WORD n = s ? S_LEN(s) : 0, i;
    if (2 * n + at > RPMAX)
        n = (RPMAX - at) / 2;
    for (i = 0; i < n; i++)
        ((WORD *)(RPDATA + at))[i] = S_TXT(s)[i];
    RP->n1 = n;
    return 2 * n;
}

static WORD maxlen(WORD k, int what)
{
    WORD c, m = 0, l;
    if (what < 3) {
        for (c = K(k).child; c != NONE; c = K(c).next) {
            DWORD s = what == 1 ? K(c).name : K(c).cls;
            l = s ? S_LEN(s) : 0;
            if (l > m)
                m = l;
        }
    } else
        for (c = K(k).val; c != NONE; c = V(c).next) {
            l = what == 3 ? (V(c).name ? S_LEN(V(c).name) : 0) : V(c).len;
            if (l > m)
                m = l;
        }
    return m;
}

static BYTE stop_req;
static WORD handle_rq(WORD got)
{
    WORD k, n1, at = 0, i;
    DWORD st;
    WORD *nm = RQNAME;
    fmemset_(rpb, 0, sizeof(struct reg_rp));
    if (got < sizeof(struct reg_rq)) {
        RP->status = STATUS_INVALID_PARAMETER;
        return sizeof(struct reg_rp);
    }
    n1 = RQ->n1;
    if (sizeof(struct reg_rq) + 2 * n1 > got) {
        RP->status = STATUS_INVALID_PARAMETER;
        return sizeof(struct reg_rp);
    }
    st = STATUS_SUCCESS;
    switch (RQ->op) {
    case RQ_PING:
        RP->a = REGSRV_VERSION;
        RP->b = nkeys;
        RP->c = nvals;
        break;
    case RQ_FLUSH:
        if (save_all())
            st = STATUS_UNSUCCESSFUL;
        if (RQ->a == 0x53544F50UL)          /* "STOP"                    */
            stop_req = 1;
        break;
    case RQ_OPEN:
    case RQ_CREATE: {
        int cr = 0;
        if (!RQ->key) {                 /* voller Pfad "HKEY_..\.."     */
            WORD sk;
            k = root_of((WORD FAR *)nm, n1, &sk);
            if (k == NONE) {
                st = STATUS_OBJECT_NAME_NOT_FOUND;
                break;
            }
            nm += sk;
            n1 -= sk;
        } else
            k = hkey(RQ->key, &st);
        if (k == NONE)
            break;
        k = walk(k, (WORD FAR *)nm, n1, RQ->op == RQ_CREATE, RQ->op == RQ_CREATE ? RQ->a : RQ->a & REG_OPTION_OPEN_LINK, &st, &cr);
        if (k == NONE)
            break;
        if (RQ->op == RQ_CREATE) {
            if (cr && RQ->n2 && sizeof(struct reg_rq) + 2 * n1 + 2 * RQ->n2 <= got)
                K(k).cls = s_new((WORD FAR *)(nm + n1), RQ->n2);
            if (cr && (RQ->a & REG_OPTION_CREATE_LINK))
                K(k).flags |= K_LINK;
            RP->a = cr ? REG_CREATED_NEW_KEY : REG_OPENED_EXISTING_KEY;
        }
        RP->handle = HANDLE(k);
        break;
    }
    case RQ_QUERYVAL:
    case RQ_ENUMVAL: {
        WORD v;
        DWORD pos;
        k = hkey(RQ->key, &st);
        if (k == NONE)
            break;
        if (RQ->op == RQ_QUERYVAL) {
            v = v_find(k, (WORD FAR *)nm, n1, 0);
            pos = RQ->a;
        } else {
            for (v = K(k).val, i = 0; v != NONE && i < (WORD)RQ->a; v = V(v).next, i++)
                ;
            pos = RQ->b;
            if (RQ->a > 65535UL)
                v = NONE;
        }
        if (v == NONE) {
            st = RQ->op == RQ_QUERYVAL ? STATUS_OBJECT_NAME_NOT_FOUND : STATUS_NO_MORE_ENTRIES;
            break;
        }
        RP->a = V(v).type;
        RP->b = V(v).len;
        if (RQ->op == RQ_ENUMVAL)
            at = rp_name(V(v).name, 0);
        if (pos < V(v).len) {
            WORD l = V(v).len - (WORD)pos;
            if (l > REG_CHUNK)
                l = REG_CHUNK;
            if (l > RPMAX - at)
                l = RPMAX - at;
            if (RQ->c && RQ->c < REG_MSGMAX &&      /* Puffer des Kunden   */
                (DWORD)l + at + sizeof(struct reg_rp) > RQ->c)
                l = RQ->c > at + sizeof(struct reg_rp) ? (WORD)RQ->c - at - sizeof(struct reg_rp) : 0;
            for (i = 0; i < l; i++)
                RPDATA[at + i] = HP(V(v).data)[(WORD)pos + i];
            RP->n2 = l;
            at += l;
        }
        break;
    }
    case RQ_SETVAL: {
        WORD len, pos, v;
        const BYTE *src = (const BYTE *)(nm + n1);
        k = hkey(RQ->key, &st);
        if (k == NONE)
            break;
        if (RQ->c > 65000UL || RQ->a > RQ->c || n1 > REG_VNAMEMAX ||
            sizeof(struct reg_rq) + 2 * n1 + RQ->n2 > got || RQ->a + RQ->n2 > RQ->c) {
            st = RQ->c > 65000UL ? STATUS_NO_MEMORY : STATUS_INVALID_PARAMETER;
            break;
        }
        len = (WORD)RQ->c;
        pos = (WORD)RQ->a;
        if (pos == 0) {
            if (v_set(k, (WORD FAR *)nm, n1, RQ->b, 0, len)) {
                st = STATUS_NO_MEMORY;
                break;
            }
            if (RQ->b == REG_LINK && n1 == 17)
                K(k).flags |= K_LINK;
        }
        v = v_find(k, (WORD FAR *)nm, n1, 0);
        if (v == NONE || V(v).len != len) {
            st = STATUS_INVALID_PARAMETER;
            break;
        }
        for (i = 0; i < RQ->n2; i++)
            HP(V(v).data)[pos + i] = src[i];
        touch(k);
        break;
    }
    case RQ_DELVAL: {
        WORD prev, v;
        k = hkey(RQ->key, &st);
        if (k == NONE)
            break;
        v = v_find(k, (WORD FAR *)nm, n1, &prev);
        if (v == NONE) {
            st = STATUS_OBJECT_NAME_NOT_FOUND;
            break;
        }
        if (prev == NONE)
            K(k).val = V(v).next;
        else
            V(prev).next = V(v).next;
        v_free(v);
        touch(k);
        break;
    }
    case RQ_DELKEY:
        k = hkey(RQ->key, &st);
        if (k == NONE)
            break;
        if (K(k).child != NONE || (K(k).flags & K_HIVE) || K(k).parent == NONE ||
            k == k_mach || k == k_user || k == k_hw) {
            st = STATUS_CANNOT_DELETE;
            break;
        }
        k_unlink(k);
        k_kill(k);
        break;
    case RQ_ENUMKEY: {
        WORD c;
        DWORD lo, hi;
        k = hkey(RQ->key, &st);
        if (k == NONE)
            break;
        for (c = K(k).child, i = 0; c != NONE && i < (WORD)RQ->a; c = K(c).next, i++)
            ;
        if (c == NONE || RQ->a > 65535UL) {
            st = STATUS_NO_MORE_ENTRIES;
            break;
        }
        at = rp_name(K(c).name, 0);
        if (K(c).cls) {
            WORD n = S_LEN(K(c).cls);
            if (at + 2 * n <= RPMAX) {
                for (i = 0; i < n; i++)
                    ((WORD *)(RPDATA + at))[i] = S_TXT(K(c).cls)[i];
                RP->n2 = 2 * n;
                at += 2 * n;
            }
        }
        unix_ft(fat_unix(K(c).time), &lo, &hi);
        RP->time_lo = lo;
        RP->time_hi = hi;
        RP->a = K(c).flags & (K_VOL | K_LINK);
        RP->b = K(c).child != NONE;     /* hat Unterschluessel (REGEDIT) */
        break;
    }
    case RQ_RENAME: {                   /* wie NtRenameKey               */
        WORD p, c, pc;
        DWORD nn;
        k = hkey(RQ->key, &st);
        if (k == NONE)
            break;
        p = K(k).parent;
        if (!n1 || p == NONE || (K(k).flags & K_HIVE) || k == k_mach ||
            k == k_user || k == k_hw) {
            st = n1 ? STATUS_ACCESS_DENIED : STATUS_OBJECT_NAME_INVALID;
            break;
        }
        for (i = 0; i < n1; i++)
            if (nm[i] == '\\') {
                st = STATUS_OBJECT_NAME_INVALID;
                break;
            }
        if (st)
            break;
        c = k_child(p, (WORD FAR *)nm, n1);
        if (c != NONE && c != k) {
            st = STATUS_OBJECT_NAME_COLLISION;
            break;
        }
        if (!(nn = s_new((WORD FAR *)nm, n1))) {
            st = STATUS_NO_MEMORY;
            break;
        }
        k_unlink(k);                    /* neu einsortieren wie k_new    */
        h_free(K(k).name);
        K(k).name = nn;
        for (c = K(p).child, pc = NONE; c != NONE && s_cmp(K(c).name, (WORD FAR *)nm, n1) < 0;
             pc = c, c = K(c).next)
            ;
        K(k).next = c;
        if (pc == NONE)
            K(p).child = k;
        else
            K(pc).next = k;
        touch(k);
        break;
    }
    case RQ_QUERYKEY: {
        struct reg_keyinfo *ki = (struct reg_keyinfo *)RPDATA;
        WORD c;
        DWORD lo, hi;
        k = hkey(RQ->key, &st);
        if (k == NONE)
            break;
        fmemset_(ki, 0, sizeof(*ki));
        for (c = K(k).child; c != NONE; c = K(c).next)
            ki->nsub++;
        for (c = K(k).val; c != NONE; c = V(c).next)
            ki->nval++;
        ki->maxsub = maxlen(k, 1);
        ki->maxclass = maxlen(k, 2);
        ki->maxvname = maxlen(k, 3);
        ki->maxvdata = maxlen(k, 4);
        at = sizeof(*ki);
        if (K(k).cls) {
            WORD n = S_LEN(K(k).cls);
            if (n > 200)
                n = 200;
            for (i = 0; i < n; i++)
                ((WORD *)(RPDATA + at))[i] = S_TXT(K(k).cls)[i];
            ki->nclass = n;
            at += 2 * n;
        }
        unix_ft(fat_unix(K(k).time), &lo, &hi);
        RP->time_lo = lo;
        RP->time_hi = hi;
        RP->a = K(k).flags & (K_VOL | K_LINK);
        RP->n2 = at;
        break;
    }
    case RQ_IMPORT:
    case RQ_EXPORT: {
        static char p[FAPI_PATHLEN];
        long r;
        for (i = 0; i < n1 && i < FAPI_PATHLEN - 1; i++)
            p[i] = (char)nm[i];
        p[i] = 0;
        if (RQ->op == RQ_IMPORT) {
            r = bufs_get() ? reg_import(p) : -3;
            bufs_put();
            if (r < 0)
                st = r == -1 ? STATUS_OBJECT_NAME_NOT_FOUND :
                     r == -2 ? STATUS_UNSUCCESSFUL : STATUS_NO_MEMORY;
            else
                RP->a = r;
        } else {
            k = hkey(RQ->key, &st);
            if (k == NONE)
                break;
            r = reg_export(k, p);
            if (r)
                st = r == -1 ? STATUS_ACCESS_DENIED : STATUS_UNSUCCESSFUL;
        }
        break;
    }
    default:
        st = STATUS_NOT_SUPPORTED;
    }
    RP->status = st;
    return sizeof(struct reg_rp) + at;
}

void fmemset_(void *p, char c, WORD n)
{
    char *d = p;
    while (n--)
        *d++ = c;
}

/* ---- 5 s nach der letzten Anfrage sichern -----------------------------
   Bis 24.12.2026 machte das ein zweiter Thread. Den gibt es auf 5.x nicht
   (DosCreateThread schlaegt fehl): gesichert wurde dort nur bei SHUTDOWN,
   nach hartem Ausschalten fehlte alles seit dem Start. Auf dem 286
   dauert das Sichern Sekunden, daher erst, wenn 5 s lang niemand mehr
   fragt (Excel traegt sich beim ersten Start in Schueben ein); fragt
   staendig jemand, spaetestens nach 60 s. */
#define SAVE_TICKS 500                  /* 5 s in Takten zu 10 ms         */
#define SAVE_MAX   6000                 /* 60 s                           */
static WORD lastrq;                     /* Takt der letzten Anfrage       */
static WORD since;                      /* ungesichert seit               */
static BYTE pend;

static int is_dirty(void)
{
    return dirty[1] | dirty[2] | dirty[3];
}

static void save_idle(void)
{
    WORD now = DosQTicks();

    if (!is_dirty()) {
        pend = 0;
        return;
    }
    if (!pend) {
        pend = 1;
        since = now;
    }
    if ((WORD)(now - lastrq) >= SAVE_TICKS || (WORD)(now - since) >= SAVE_MAX) {
        save_all();
        lastrq = DosQTicks();           /* Platte voll: nicht pausenlos   */
        pend = 0;
    }
}

static void on_signal(unsigned sig)
{
    if (sig & SIG_SHUTDOWN)
        stop_req = 2;
}

/* ---- Hauptprogramm -------------------------------------------------- */
static char args[FAPI_ARGLEN], gui_reg[FAPI_PATHLEN];

static int find_sysd(void)
{
    char cs[FAPI_PATHLEN];
    WORD d;
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) && cs[1] == ':')
        d = up(cs[0]);
    else
        d = 'A' + DosQCurDisk();
    sysd[0] = (char)d;
    scopy(sysd + 1, ":\\DOS\\SYSTEM\\CONFIG", sizeof(sysd) - 1);
    DosMkDir(sysd);
    scat(sysd, "\\", sizeof(sysd));
    /* Oberflaeche bisher: %WINDIR%\ATREG.REG, sonst X:\DOS\ATREG.REG,
       bei alten Installationen X:\DOS\GUI\ATREG.REG (wie gui/ini.c) */
    if (FAPI_FAILED(DosGetEnv("WINDIR", gui_reg, sizeof(gui_reg))) || !gui_reg[0]) {
        unsigned h;
        gui_reg[0] = (char)d;
        scopy(gui_reg + 1, ":\\DOS\\ATREG.REG", sizeof(gui_reg) - 1);
        if (!FAPI_FAILED(h = DosOpen(gui_reg))) {
            DosClose(h);
            return 0;
        }
        scopy(gui_reg + 1, ":\\DOS\\GUI", sizeof(gui_reg) - 1);
    }
    scat(gui_reg, "\\ATREG.REG", sizeof(gui_reg));
    return 0;
}

static int stop_other(void)
{
    static struct fapi_npcall c;
    fmemset_(rqb, 0, sizeof(struct reg_rq));
    RQ->op = RQ_FLUSH;
    RQ->a = 0x53544F50UL;
    c.ms = 3000;
    c.t.wbuf = (unsigned)rqb;
    c.t.wn = sizeof(struct reg_rq);
    c.t.rbuf = (unsigned)rpb;
    c.t.rn = sizeof(rpb);
    return DosCallNmPipe(REG_PIPE, &c) ? -1 : 0;
}

void main(void)
{
    WORD hp, r, h, fresh = 0;
    char *p;
    DosGetArgs(args);
    p = skip(args);
    if (p[0] == '/' && p[1] == '?') {
        puts("REGSRV - Registrierungsdatenbank als Dienst (startet bei Bedarf)\r\n"
             "  REGSRV        Dienst starten\r\n"
             "  REGSRV /STOP  laufenden Dienst sichern lassen und beenden\r\n"
             "Ablage: \\DOS\\SYSTEM\\CONFIG\\SYSTEM.REG, SOFTWARE.REG, DEFAULT.REG\r\n");
        DosExit(0);
    }
    if (same(p, "/STOP")) {
        if (stop_other()) {
            puts("REGSRV: Dienst laeuft nicht.\r\n");
            DosExit(1);
        }
        puts("REGSRV: Dienst beendet.\r\n");
        DosExit(0);
    }
    if (same(p, "/AUTO")) {             /* von regcli bei Bedarf gestartet:
                                           geerbte Umleitungen nicht halten */
        WORD n = DosOpen("NUL");
        if (!FAPI_FAILED(n)) {
            DosDup2(n, 0);
            DosDup2(n, 1);
            DosDup2(n, 2);
            DosClose(n);
        }
    }
    hp = DosMakeNmPipe(REG_PIPE, NP_MSG);
    if (FAPI_FAILED(hp)) {
        puts("REGSRV: \\PIPE\\REGISTRY nicht anlegbar (Dienst laeuft schon?)\r\n");
        DosExit(1);
    }
    if (!bufs_get()) {
        puts("REGSRV: zu wenig Speicher\r\n");
        DosExit(8);
    }
    find_sysd();
    oem850 = DosGetCp() == 850;
    loading = 1;
    tree_init();
    for (h = 1; h <= 3; h++)
        if (hive_load(h))
            fresh |= 1 << h;
    if (fresh)
        tree_defaults();
    if (fresh == 14)                    /* erster Start                  */
        reg_import(gui_reg);            /* bisherige Daten der Oberflaeche */
    tree_links();
    mirror_in();                        /* Einzeldateien (Stufe 3)       */
    netuse_in();
    bufs_put();
    loading = 0;
    if (fresh)
        for (h = 1; h <= 3; h++)
            if (fresh & (1 << h))
                dirty[h] = 1;
    save_all();
    DosSetSigHandler(on_signal, SIG_SHUTDOWN);
    while (!stop_req) {
        save_idle();
        r = DosConnectNmPipeT(hp, is_dirty() ? 1000 : 0);
        if (r == FAPI_ERR_INTR || stop_req)
            break;
        if (r == FAPI_ERR_TIMEOUT)
            continue;
        if (FAPI_FAILED(r)) {
            DosSleep(100);
            continue;
        }
        while ((r = DosRead(hp, rqb, REG_MSGMAX)) != 0 && !FAPI_FAILED(r)) {
            WORD n = handle_rq(r);
            lastrq = DosQTicks();
            DosWrite(hp, rpb, n);
        }
        DosDisConnectNmPipe(hp);
    }
    save_all();
    DosClose(hp);
    DosExit(0);
}
