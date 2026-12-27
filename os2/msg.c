/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MSG.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md): Meldungen ausgeben,
 * %1..%9 einsetzen und aus Meldungsdateien lesen (DosGetMessage, .MSG wie
 * von MKMSGF, tools/mkmsg.py). Eigener Code nach der veroeffentlichten
 * Schnittstelle.
 */
#include "os2dll.h"

const char os2_mod[] = "MSG";

USHORT API DOSPUTMESSAGE(USHORT h, USHORT n, PSZ m)
{
    unsigned r = fx(NK_WRITE, FP_SEG(m), h, FP_OFF(m), n);
    return r >= NK_E_FIRST ? os2_err(r, ERROR_INVALID_HANDLE) : NO_ERROR;
}

/* tab[0..cnt-1] = Einsetztexte; Ergebnis in d (Platz dlen), Laenge *pn */
USHORT API DOSINSMESSAGE(PSZ __far *tab, USHORT cnt, PSZ m, USHORT mlen,
                         PSZ d, USHORT dlen, PUSHORT pn)
{
    unsigned i, o = 0, k;
    if (cnt > 9)
        return 87;                      /* ERROR_INVALID_PARAMETER         */
    for (i = 0; i < mlen; i++) {
        if (m[i] == '%' && i + 1 < mlen && m[i + 1] >= '1' && m[i + 1] <= '9'
            && (unsigned)(m[i + 1] - '1') < cnt) {
            PSZ s = tab[m[i + 1] - '1'];
            for (k = 0; s[k]; k++) {
                if (o >= dlen)
                    return ERROR_BUFFER_OVERFLOW;
                d[o++] = s[k];
            }
            i++;
            continue;
        }
        if (o >= dlen)
            return ERROR_BUFFER_OVERFLOW;
        d[o++] = m[i];
    }
    *pn = o;
    return NO_ERROR;
}

/* ---- Meldungsdateien ---------------------------------------------------
   Kopf: FFh "MKMSGF" 0, 3 Zeichen Kennung (z. B. SYS), Anzahl, erste
   Nummer, 1 = Verzeichnis aus Worten (sonst Doppelworte), Version, Stelle
   des Verzeichnisses. Jede Meldung beginnt mit ihrer Art: E Fehler, W
   Warnung (beide mit "SYS0002: " davor), H Hilfe, I Hinweis, P Frage. */
#define MR_TOO_LONG   316
#define MR_NOT_FOUND  317
#define MR_NO_FILE    318
#define MR_BAD_FILE   319
#define MR_BAD_COUNT  320

static char fn[FAPI_PATHLEN + 16];
static unsigned char hd[32], rb[256];
static unsigned long mpos;
static char lang[8];

static unsigned msg_open(void)
{
    return F(NK_OPEN, OWN(fn), OPEN_READ | OPEN_DENYNONE, 0);
}

/* Verzeichnis dir (Laenge n) + Name -> oeffnen */
static unsigned open_in(const char __far *dir, unsigned n, PSZ name)
{
    unsigned i;
    if (n > FAPI_PATHLEN - 2)
        return NK_ERROR;
    for (i = 0; i < n; i++)
        fn[i] = dir[i];
    if (i && fn[i - 1] != '\\' && fn[i - 1] != ':')
        fn[i++] = '\\';
    for (n = 0; i < sizeof(fn) - 1 && name[n]; n++)
        fn[i++] = name[n];
    fn[i] = 0;
    return msg_open();
}

/* Wie OS/2: Name wie angegeben, dann beim System (dort, wo diese DLL
   liegt), dann DPATH. Die Systemmeldungen OSO001.MSG gibt es dort auch
   auf englisch (OSO001EN.MSG bei LANG=EN) */
static char dp[256];

static unsigned find_msg(PSZ name)
{
    static const char sys[] = "OSO001.MSG", en[] = "OSO001EN.MSG";
    static char me[FAPI_PATHLEN];
    unsigned h, i, k, m, eng = 1;
    for (i = 0; name[i]; i++)
        if (name[i] == '\\' || name[i] == ':' || name[i] == '/')
            return open_in((PSZ)me, 0, name);
    for (i = 0; sys[i] || name[i]; i++)
        if (sys[i] != (name[i] >= 'a' && name[i] <= 'z' ? name[i] - 32 : name[i])) {
            eng = 0;
            break;
        }
    if (!eng && (h = open_in((PSZ)me, 0, name)) < NK_E_FIRST)
        return h;
    m = F(NK_GETMOD, OWN(os2_mod), 0, 0);
    if (m && m < NK_E_FIRST && !F(NK_MODULE, MODULE_NAME, m, OWN(me))) {
        for (i = k = 0; me[i]; i++)
            if (me[i] == '\\')
                k = i;
        if (eng && F(FAPI_GETENV, OWN("LANG"), OWN(lang), sizeof(lang)) < NK_E_FIRST &&
            (lang[0] & 0xDF) == 'E' && (lang[1] & 0xDF) == 'N' &&
            (h = open_in((PSZ)me, k, (PSZ)en)) < NK_E_FIRST)
            return h;
        if ((h = open_in((PSZ)me, k, name)) < NK_E_FIRST)
            return h;
    }
    if (F(FAPI_GETENV, OWN("DPATH"), OWN(dp), sizeof(dp)) < NK_E_FIRST) {
        dp[sizeof(dp) - 1] = 0;
        for (i = 0; dp[i]; ) {
            for (k = i; dp[k] && dp[k] != ';'; k++)
                ;
            if (k > i && (h = open_in((PSZ)(dp + i), k - i, name)) < NK_E_FIRST)
                return h;
            i = dp[k] ? k + 1 : k;
        }
    }
    return NK_ERROR;
}

static PBYTE ob;                        /* Ausgabe: Puffer, Groesse, Stand */
static unsigned ocb, on;

static void out(unsigned char c)
{
    if (on < ocb)
        ob[on] = c;
    if (on != 0xFFFF)
        on++;
}

static void out_id(const unsigned char *id, unsigned no)        /* "SYS0002: " */
{
    unsigned d;
    for (d = 0; d < 3; d++)
        out(id[d]);
    for (d = no > 9999 ? 10000 : 1000; d; d /= 10)
        out((unsigned char)('0' + no / d % 10));
    out(':');
    out(' ');
}

static int rd(unsigned h, unsigned long at, void *b, unsigned n)
{
    mpos = at;
    return !F(NK_SEEK, h, OWN(&mpos), 0) && F(NK_READ, h, OWN(b), n) == n;
}

static USHORT get_msg(unsigned h, PSZ __far *tab, USHORT cnt, USHORT no)
{
    static const char sig[] = "\377MKMSGF";
    unsigned long a, e;
    unsigned i, k, n, sz, id, pct = 0;
    if (!rd(h, 0, hd, 31))
        return MR_BAD_FILE;
    for (i = 0; i < 8; i++)
        if (hd[i] != (unsigned char)sig[i])
            return MR_BAD_FILE;
    n = *(unsigned short *)(hd + 11);
    k = no - *(unsigned short *)(hd + 13);
    if (no < *(unsigned short *)(hd + 13) || k >= n)
        return MR_NOT_FOUND;
    sz = hd[15] == 1 ? 2 : 4;
    a = *(unsigned short *)(hd + 18);
    if (*(unsigned short *)(hd + 16) != 2 || a < 31)
        a = 31;                         /* aeltere Fassung                 */
    a += sz == 4 ? (unsigned long)k << 2 : (unsigned long)k << 1;
    e = 0;
    *(unsigned long *)rb = *(unsigned long *)(rb + 4) = 0;
    if (!rd(h, a, rb, sz))
        return MR_BAD_FILE;
    if (k + 1 < n) {
        if (!rd(h, a + sz, rb + 4, sz))
            return MR_BAD_FILE;
        e = *(unsigned long *)(rb + 4);
    } else {
        mpos = 0;
        if (F(NK_SEEK, h, OWN(&mpos), 2))
            return MR_BAD_FILE;
        e = mpos;
    }
    a = *(unsigned long *)rb;
    if (e <= a || !rd(h, a, rb, 1))
        return MR_NOT_FOUND;
    id = rb[0];
    if (id == '?')                      /* Luecke in den Nummern           */
        return MR_NOT_FOUND;
    if (id == 'E' || id == 'W')
        out_id(hd + 8, no);
    for (a++; a < e; a += n) {          /* Datei steht richtig             */
        n = e - a > sizeof(rb) ? sizeof(rb) : (unsigned)(e - a);
        if (F(NK_READ, h, OWN(rb), n) != n)
            return MR_BAD_FILE;
        for (i = 0; i < n; i++) {
            if (pct) {
                pct = 0;
                if (rb[i] == '0')       /* %0: Ende ohne Zeilenwechsel     */
                    return NO_ERROR;
                if (rb[i] >= '1' && rb[i] <= '9' && (unsigned)(rb[i] - '1') < cnt) {
                    PSZ s = tab[rb[i] - '1'];
                    while (*s)
                        out(*s++);
                    continue;
                }
                out('%');
            }
            if (rb[i] == '%')
                pct = 1;
            else
                out(rb[i]);
        }
    }
    if (pct)
        out('%');
    return NO_ERROR;
}

/* DosGetMessage: Programme rufen es ueber ein Stueck aus ihrer Laufzeit-
   bibliothek, das hinten einen Zeiger auf mitgebundene Meldungen (MSGBIND)
   anhaengt - die liest AT-DOS nicht, es nimmt immer die Datei */
USHORT API DOSTRUEGETMESSAGE(PSZ __far *tab, USHORT cnt, PBYTE buf, USHORT cb,
                             USHORT no, PSZ file, PUSHORT pn, PVOID bound)
{
    unsigned h;
    USHORT e;
    (void)bound;
    if (cnt > 9)
        return MR_BAD_COUNT;
    ob = buf;
    ocb = cb;
    on = 0;
    h = find_msg(file);
    if (h >= NK_E_FIRST)
        e = MR_NO_FILE;
    else {
        e = get_msg(h, tab, cnt, no);
        F(NK_CLOSE, h, 0, 0);
    }
    if (e) {                            /* wie OS/2 trotzdem ein Text      */
        static const unsigned char id[] = "SYS";
        unsigned i;
        on = 0;
        out_id(id, e);
        for (i = 0; file[i]; i++)
            out(file[i]);
        out(' ');
        for (i = no > 9999 ? 10000 : no > 999 ? 1000 : no > 99 ? 100 : no > 9 ? 10 : 1;
             i; i /= 10)
            out((unsigned char)('0' + no / i % 10));
        out('\r');
        out('\n');
    }
    *pn = on > cb ? cb : on;
    return e ? e : on > cb ? MR_TOO_LONG : NO_ERROR;
}
