/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DOSCALLS.DLL, was echte Programme ausserdem brauchen (docs/OS2-1X.md
 * „Stufe 5“): Ausnahmevektoren (DosSetVec), Unterteilen von Segmenten
 * (DosSub*), Namen umbauen, Kopieren, die *2-Fassungen von OS/2 1.2,
 * Geraeteangaben, Bereichssperren. Eigener Code nach der veroeffentlichten
 * Schnittstelle von OS/2 1.x.
 */
#include "os2dll.h"

/* ---- Ausnahmen (DosSetVec) -------------------------------------------- */
/* Vektoren 0, 4, 5, 6, 7 und 16. Der Kernel springt bei jeder Ausnahme, die
   das Programm beenden wuerde, einmal nach xv_entry (dosinit.asm) auf den
   Stapel xv_stk: Der sucht den Handler in xv_fn, meldet sich wieder an und
   springt mit den alten Registern hin, FLAGS, CS und IP auf dem Stapel des
   Programms wie bei einem Interrupt. Ohne Handler laeuft der Befehl noch
   einmal, dann beendet der Kernel das Programm wie immer. */
void __far *xv_fn[17];
unsigned char xv_stk[384];
struct fapi_xcpt_reg xv_reg;
extern char xv_entry[];
#pragma aux xv_entry "*";
unsigned my_cs(void);
#pragma aux my_cs = 0x8C 0xC8 __value [__ax];   /* mov ax, cs */

USHORT API DOSSETVEC(USHORT n, PVOID fn, PVOID __far *prev)
{
    unsigned i, on = 0;
    if (n > 16 || !((0x100F1UL >> n) & 1))
        return ERROR_INVALID_PARAMETER;
    *prev = xv_fn[n];
    xv_fn[n] = fn;
    for (i = 0; i < 17; i++)
        if (xv_fn[i])
            on = 1;
    xv_reg.ip = OWN(xv_entry);
    xv_reg.cs = my_cs();
    xv_reg.sp = OWN(xv_stk + sizeof(xv_stk));
    xv_reg.ss = my_ds();
    return F(NK_SEGCTL, SEG_XCPTHND, on, OWN(&xv_reg)) ? ERROR_INVALID_PARAMETER : NO_ERROR;
}

/* ---- Segmente unterteilen --------------------------------------------- */
/* Kopf 8 Byte: erster freier Block, Ende (0 = 64 KB), Kennung. Ein freier
   Block traegt den naechsten und seine Groesse; belegte haben keinen Kopf
   (DosSubFree nennt die Groesse). Alles in Schritten von 4 Byte. */
#define SUBSIG 0x5553
#define W(o) (*(USHORT __far *)MK_FP(sel, (o)))

static USHORT sub_put(SEL sel, unsigned o, unsigned n)
{
    unsigned p = 0, q = W(0);           /* p = Vorgaenger (0 = Kopf)       */
    while (q && q < o) {
        p = q;
        q = W(q);
    }
    if ((q && n > q - o) || (p && W(p + 2) > o - p))
        return 312;                     /* ERROR_DOSSUB_OVERLAP            */
    W(o) = q;
    W(o + 2) = n;
    if (q && o + n == q) {
        W(o) = W(q);
        W(o + 2) = n + W(q + 2);
    }
    if (p && p + W(p + 2) == o) {
        W(p + 2) += W(o + 2);
        W(p) = W(o);
    } else
        W(p) = o;
    return NO_ERROR;
}

static struct fapi_segdesc sg;

USHORT API DOSSUBSET(SEL sel, USHORT fl, USHORT size)
{
    unsigned old;
    if (fl > 1)
        return 314;                     /* ERROR_DOSSUB_BADFLAG            */
    if (F(NK_SEGCTL, SEG_GETDESC, sel, OWN(&sg)))
        return 315;                     /* ERROR_DOSSUB_BADSELECTOR        */
    if (size > 0xFFFC)
        size = 0;
    size = (size + 3) & 0xFFFC;
    if ((size && size < 12) || (unsigned)(size - 1) > sg.limit)
        return 313;                     /* ERROR_DOSSUB_BADSIZE            */
    if (fl) {
        W(0) = 0;
        W(2) = size;
        W(4) = SUBSIG;
        W(6) = 0;
        return sub_put(sel, 8, size - 8);
    }
    if (W(4) != SUBSIG)
        return 315;
    old = W(2);
    if (!old || (size && size < old))
        return size == old ? NO_ERROR : 310;    /* ERROR_DOSSUB_SHRINK    */
    if (size == old)
        return NO_ERROR;
    W(2) = size;
    return sub_put(sel, old, size - old);
}

USHORT API DOSSUBALLOC(SEL sel, PUSHORT po, USHORT n)
{
    unsigned p = 0, q, r;
    if (!n || n > 0xFFF8)
        return 313;
    if (W(4) != SUBSIG)
        return 315;
    n = (n + 3) & 0xFFFC;
    for (q = W(0); q; p = q, q = W(q)) {
        if (W(q + 2) < n)
            continue;
        r = W(q + 2) - n;
        if (r) {                        /* hinten abschneiden              */
            W(q + 2) = r;
            q += r;
        } else
            W(p) = W(q);
        *po = q;
        return NO_ERROR;
    }
    return 311;                         /* ERROR_DOSSUB_NOMEM              */
}

USHORT API DOSSUBFREE(SEL sel, USHORT o, USHORT n)
{
    if (!n || n > 0xFFF8)
        return 313;
    if (W(4) != SUBSIG)
        return 315;
    n = (n + 3) & 0xFFFC;
    if (o < 8 || (o & 3) || (unsigned)(o + n - 1) < o ||
        (unsigned)(o + n - 1) > (unsigned)(W(2) - 1))
        return 312;
    return sub_put(sel, o, n);
}

/* ---- Namen und Dateien ------------------------------------------------- */

/* Namen nach einem Muster umbauen (wie COPY und REN): * nimmt alles bis zum
   naechsten Zeichen des Musters, ? ein Zeichen, der Punkt springt hinter den
   Punkt der Quelle, andere Zeichen ersetzen eins */
USHORT API DOSEDITNAME(USHORT lvl, PSZ s, PSZ p, PBYTE d, USHORT cb)
{
    unsigned n = 0;
    if (lvl != 1)
        return ERROR_INVALID_LEVEL;
    for (; *p; p++) {
        if (*p == '*') {
            while (*s && *s != p[1]) {
                if (n + 1 >= cb)
                    return ERROR_BUFFER_OVERFLOW;
                d[n++] = *s++;
            }
            continue;
        }
        if (*p == '?') {
            if (!*s || *s == '.')
                continue;
        } else if (*p == '.') {
            while (*s && *s++ != '.')
                ;
        } else if (*s && *s != '.')
            s++;
        if (n + 1 >= cb)
            return ERROR_BUFFER_OVERFLOW;
        d[n++] = *p == '?' ? *s++ : *p;
    }
    if (!cb)
        return ERROR_BUFFER_OVERFLOW;
    d[n] = 0;
    return NO_ERROR;
}

USHORT API DOSMKDIR(PSZ name, ULONG rsv);
USHORT API DOSOPEN(PSZ name, PUSHORT ph, PUSHORT pact, ULONG size, USHORT attr,
                   USHORT oflag, USHORT omode, ULONG rsv);
USHORT API DOSREAD(USHORT h, PVOID buf, USHORT cb, PUSHORT got);
USHORT API DOSWRITE(USHORT h, PVOID buf, USHORT cb, PUSHORT put);
USHORT API DOSCLOSE(USHORT h);
USHORT API DOSQFILEMODE(PSZ name, PUSHORT attr, ULONG rsv);
USHORT API DOSSETFILEMODE(PSZ name, USHORT attr, ULONG rsv);
USHORT API DOSCHGFILEPTR(USHORT h, LONG dist, USHORT how, PULONG np);
USHORT API DOSNEWSIZE(USHORT h, ULONG size);
USHORT API DOSDELETE(PSZ name, ULONG rsv);

/* erweiterte Attribute gibt es nicht: eaop bleibt unbeachtet */
USHORT API DOSMKDIR2(PSZ name, PVOID ea, ULONG rsv)
{
    (void)ea;
    return DOSMKDIR(name, rsv);
}

USHORT API DOSOPEN2(PSZ name, PUSHORT ph, PUSHORT pact, ULONG size, USHORT attr,
                    USHORT oflag, USHORT omode, PVOID ea, ULONG rsv)
{
    (void)ea;
    return DOSOPEN(name, ph, pact, size, attr, oflag, omode, rsv);
}

USHORT API DOSENUMATTRIBUTE(USHORT art, PVOID ref, ULONG first, PVOID buf,
                            ULONG cb, PULONG cnt, ULONG lvl, ULONG rsv)
{
    (void)art; (void)ref; (void)first; (void)buf; (void)cb; (void)rsv;
    if (lvl != 1)
        return ERROR_INVALID_LEVEL;
    *cnt = 0;
    return NO_ERROR;
}

/* DosCopy: Bit 0 Ziel ersetzen, Bit 1 anhaengen. Nur einzelne Dateien; das
   Ziel darf ein Verzeichnis sein. Datum und Attribut kommen mit. */
#define CPBUF 0x4000
static char cpto[FAPI_PATHLEN];
static struct fapi_fhinfo cfi;

USHORT API DOSCOPY(PSZ from, PSZ to, USHORT opt, ULONG rsv)
{
    USHORT a, e, hs, hd, act, got, put, da;
    unsigned i, k = 0, n;
    ULONG pos = 0;
    SEL b;
    if (rsv || opt > 7)
        return ERROR_INVALID_PARAMETER;
    if ((e = DOSQFILEMODE(from, &a, 0)) != 0)
        return e;
    if (a & 0x10)
        return ERROR_ACCESS_DENIED;     /* ganze Verzeichnisse nicht       */
    for (n = 0; (cpto[n] = to[n]) != 0; n++)
        if (n >= sizeof(cpto) - 14)
            return ERROR_FILENAME_EXCED_RANGE;
    if (!DOSQFILEMODE(to, &act, 0) && (act & 0x10)) {
        for (i = 0; from[i]; i++)       /* Verzeichnis: Name der Quelle    */
            if (from[i] == '\\' || from[i] == '/' || from[i] == ':')
                k = i + 1;
        if (n && cpto[n - 1] != '\\' && cpto[n - 1] != '/' && cpto[n - 1] != ':')
            cpto[n++] = '\\';
        for (; from[k] && n < sizeof(cpto) - 1; k++)
            cpto[n++] = from[k];
        cpto[n] = 0;
    }
    if ((e = DOSOPEN(from, &hs, &act, 0, 0, 1, 0x20, 0)) != 0)
        return e;
    e = DOSOPEN((PSZ)cpto, &hd, &da, 0, 0, opt & 2 ? 0x11 : opt & 1 ? 0x12 : 0x10,
                0x12, 0);
    if (e) {
        DOSCLOSE(hs);
        return e == ERROR_OPEN_FAILED ? ERROR_FILE_EXISTS : e;
    }
    if (opt & 2)
        DOSCHGFILEPTR(hd, 0, 2, &pos);
    b = F(NK_ALLOCSEG, CPBUF, 0, 0);
    if (!b || b >= NK_E_FIRST)
        e = ERROR_NOT_ENOUGH_MEMORY;
    while (!e && !(e = DOSREAD(hs, MK_FP(b, 0), CPBUF, &got)) && got)
        if (!(e = DOSWRITE(hd, MK_FP(b, 0), got, &put)) && put < got)
            e = ERROR_DISK_FULL;
    if (b && b < NK_E_FIRST)
        F(NK_FREESEG, b, 0, 0);
    if (!e && !(opt & 2) && !F(NK_FHINFO, hs, OWN(&cfi), 0)) {
        cfi.mask = 2;
        F(NK_FHINFO, hd, OWN(&cfi), 1);
    }
    DOSCLOSE(hs);
    if (e && da == 1)                   /* angehaengt: wie vorher          */
        DOSNEWSIZE(hd, pos);
    n = DOSCLOSE(hd);                   /* meldet verlorene Daten          */
    if (!e)
        e = n;
    if (e && da != 1)
        DOSDELETE((PSZ)cpto, 0);        /* kein halbes Ziel                */
    if (!e && !(opt & 2))
        DOSSETFILEMODE((PSZ)cpto, a & 0x27, 0);
    return e;
}

/* Bereiche: je { Anfang, Laenge }, erst freigeben, dann sperren */
USHORT API DOSFILELOCKS(USHORT h, PULONG un, PULONG lo)
{
    struct fapi_lock lk;
    unsigned r, i;
    PULONG p;
    for (i = 0; i < 2; i++) {
        p = i ? lo : un;
        if (!p)
            continue;
        lk.ofs = p[0];
        lk.len = p[1];
        lk.flags = i ? 0 : LOCK_UNLOCK;
        r = FS(NK_FILELOCK, h, LOC(&lk), 0);
        if (r)
            return os2_err(r, ERROR_INVALID_HANDLE);
    }
    return NO_ERROR;
}

/* laufen gleich fertig; die Semaphore ist beim Rueckkehren frei */
USHORT API DOSSEMCLEAR(PVOID h);

USHORT API DOSREADASYNC(USHORT h, PULONG sem, PUSHORT perr, PVOID buf, USHORT cb,
                        PUSHORT got)
{
    *perr = DOSREAD(h, buf, cb, got);
    DOSSEMCLEAR(sem);
    return NO_ERROR;
}

USHORT API DOSWRITEASYNC(USHORT h, PULONG sem, PUSHORT perr, PVOID buf, USHORT cb,
                         PUSHORT put)
{
    *perr = DOSWRITE(h, buf, cb, put);
    DOSSEMCLEAR(sem);
    return NO_ERROR;
}

static char lbl[12];
static struct fapi_label lb;

/* Stufe 2: Bezeichnung (Laenge, Name) setzen */
USHORT API DOSSETFSINFO(USHORT d, USHORT lvl, PBYTE b, USHORT cb)
{
    unsigned i, r;
    if (lvl != 2)
        return ERROR_INVALID_LEVEL;
    if (cb < 2 || b[0] > 11 || b[0] + 1 > cb)
        return 154;                     /* ERROR_LABEL_TOO_LONG            */
    for (i = 0; i < b[0]; i++)
        lbl[i] = b[1 + i];
    lbl[i] = 0;
    if (!d)
        d = F(FAPI_QCURDISK, 0, 0, 0) + 1;
    r = F(NK_LABEL, d - 1, OWN(&lb), OWN(lbl));
    return r ? os2_err(r, ERROR_INVALID_DRIVE) : NO_ERROR;
}

/* Stufe 1: Dateisystem eines Laufwerks "X:" - FSQBUFFER: Art 3 (lokal),
   dann je Laenge und Text: Geraet, Dateisystem, Daten (keine) */
static struct fapi_fsinfo qf;

USHORT API DOSQFSATTACH(PSZ dev, USHORT ord, USHORT lvl, PBYTE b, PUSHORT pcb,
                        ULONG rsv)
{
    unsigned d = dev[0] & 0xDF, i, n = 0;
    (void)ord; (void)rsv;
    if (lvl != 1)
        return ERROR_INVALID_LEVEL;
    if (d < 'A' || d > 'Z' || dev[1] != ':' || F(NK_QFSINFO, d - 'A', OWN(&qf), 0))
        return ERROR_INVALID_DRIVE;
    if (*pcb < 13 + os2_strlen(qf.fsname))
        return ERROR_BUFFER_OVERFLOW;
    b[n++] = 3; b[n++] = 0;
    b[n++] = 2; b[n++] = 0;
    b[n++] = (UCHAR)d; b[n++] = ':'; b[n++] = 0;
    b[n++] = (UCHAR)os2_strlen(qf.fsname); b[n++] = 0;
    for (i = 0; (b[n++] = qf.fsname[i]) != 0; i++)
        ;
    b[n++] = 0; b[n++] = 0;
    *pcb = n;
    return NO_ERROR;
}

/* ---- Rechner und System ------------------------------------------------ */

static struct fapi_sysinfo si;

/* 0 Drucker, 1 serielle, 2 Diskettenlaufwerke, 3 Koprozessor, 4 Untermodell,
   5 Modell, 6 Art der ersten Grafikkarte (1 = nicht monochrom) */
USHORT API DOSDEVCONFIG(PBYTE p, USHORT item, USHORT rsv)
{
    unsigned i, n = 0;
    if (rsv || item > 6)
        return ERROR_INVALID_PARAMETER;
    F(FAPI_SYSINFO, OWN(&si), sizeof(si), 0);
    switch (item) {
    case 0:
        for (i = 0; i < 3; i++)
            n += si.lpt[i] != 0;
        break;
    case 1:
        for (i = 0; i < 4; i++)
            n += si.com[i] != 0;
        break;
    case 2: n = (si.fdtype[0] != 0) + (si.fdtype[1] != 0); break;
    case 3: n = si.fpu != 0; break;
    case 5: n = si.model; break;
    case 6: n = 1; break;
    }
    *p = (UCHAR)n;
    return NO_ERROR;
}

USHORT API DOSQSYSINFO(USHORT idx, PBYTE b, USHORT cb)
{
    if (idx)
        return ERROR_INVALID_PARAMETER;
    if (cb < 2)
        return ERROR_BUFFER_OVERFLOW;
    *(PUSHORT)b = FAPI_PATHLEN - 1;     /* laengster Pfad                  */
    return NO_ERROR;
}

/* Klasse, Massnahme, Ort: 1.x-Tabelle in Kurzform */
USHORT API DOSERRCLASS(USHORT e, PUSHORT cls, PUSHORT act, PUSHORT loc)
{
    static const UCHAR t[][4] = {       /* Fehler, Klasse, Massnahme, Ort  */
        { 2, 8, 3, 2 }, { 3, 8, 3, 2 }, { 4, 1, 4, 1 }, { 5, 3, 3, 1 },
        { 6, 7, 4, 1 }, { 8, 1, 4, 5 }, { 15, 8, 3, 2 }, { 18, 8, 6, 2 },
        { 19, 11, 7, 2 }, { 21, 5, 7, 2 }, { 32, 10, 2, 2 }, { 33, 10, 2, 2 },
        { 80, 12, 3, 2 }, { 87, 7, 4, 1 }, { 95, 2, 1, 1 }, { 110, 8, 3, 2 },
        { 112, 1, 7, 2 }, { 0, 13, 5, 1 }       /* unbekannt, abbrechen   */
    };
    unsigned i;
    for (i = 0; t[i][0] && t[i][0] != e; i++)
        ;
    *cls = t[i][1];
    *act = t[i][2];
    *loc = t[i][3];
    return NO_ERROR;
}

/* Codepage des Bildschirms und der Tastatur gilt je Sitzung */
USHORT API DOSSETCP(USHORT cp, USHORT rsv)
{
    if (rsv || F(FAPI_CODEPAGE, cp ? cp : 437, 0, 0))
        return 472;                     /* ERROR_INVALID_CODE_PAGE         */
    return NO_ERROR;
}

USHORT API DOSSETPROCCP(USHORT cp, USHORT rsv)
{
    return DOSSETCP(cp, rsv);
}

USHORT API DOSGETRESOURCE(USHORT mod, USHORT type, USHORT id, PSEL sel);

USHORT API DOSGETRESOURCE2(USHORT mod, USHORT type, USHORT id, PULONG p)
{
    USHORT s, e = DOSGETRESOURCE(mod, type, id, &s);
    if (!e)
        *p = (ULONG)s << 16;
    return e;
}

#pragma aux (__pascal) DOSFREERESOURCE API_ES;
USHORT API DOSFREERESOURCE(PBYTE p)
{
    return F(NK_FREESEG, FP_SEG(p), 0, 0) ? ERROR_ACCESS_DENIED : NO_ERROR;
}

/* ---- Serielle Anschluesse (DosDevIOCtl Gruppe 1 und 11) -----------------
   DosOpen auf COM1-9 merkt den Anschluss (com_note), DosRead geht dann ueber
   com_read. Solange das Programm keinen Geraeteblock setzt (SETDCB), gilt
   das Warten der FAPI wie bisher; danach die drei Arten von OS/2: warten,
   bis alles da ist oder die Zeit um ist, bis irgendetwas da ist, gar nicht.
   Nicht dabei: Break senden, DTR/RTS einzeln, Ereignisse (Funktion 1). */
#define NCH 64
static UCHAR com_n[NCH];                /* Anschluss + 1                    */
static struct dcb {                     /* DCBINFO, 11 Byte                 */
    USHORT wto, rto;                    /* Wartezeit in 0,01 s              */
    UCHAR  f1, f2, f3, err, brk, xon, xoff;
} dcb[9];
static UCHAR dcb_set[9];

/* Handle h = Datei name (0: geschlossen) */
void com_note(USHORT h, PSZ name)
{
    PSZ p = name, q;
    if (h >= NCH)
        return;
    com_n[h] = 0;
    if (!name)
        return;
    for (q = name; *q; q++)             /* auch \DEV\COM1                   */
        if (*q == '\\' || *q == '/' || *q == ':' && q[1])
            p = q + 1;
    if ((p[0] & 0xDF) == 'C' && (p[1] & 0xDF) == 'O' && (p[2] & 0xDF) == 'M' &&
        p[3] >= '1' && p[3] <= '9' && (!p[4] || p[4] == ':' && !p[5]))
        com_n[h] = p[3] - '0';
}

void com_dup(USHORT h, USHORT neu)       /* DosDupHandle                     */
{
    if (h < NCH && neu < NCH)
        com_n[neu] = com_n[h];
}

static unsigned com_ctl(unsigned n, struct fapi_comcfg __far *cf, unsigned set)
{
    return fx(NKD_COMCTL, FP_SEG(cf), n, FP_OFF(cf), set) ? 1 : 0;
}

/* -> 0xFFFF: kein Anschluss oder ohne SETDCB */
unsigned com_read(USHORT h, PVOID buf, USHORT cb, PUSHORT got, unsigned volatile *sig)
{
    unsigned n, r, k = 0, s = *sig, mode;
    unsigned long left;
    if (h >= NCH || !com_n[h] || !dcb_set[com_n[h] - 1])
        return 0xFFFF;
    n = com_n[h] - 1;
    mode = dcb[n].f3 >> 1 & 3;
    left = mode == 3 ? 0 : (unsigned long)dcb[n].rto + 1;
    for (;;) {
        if (k < cb) {
            r = fx(NK_READ, FP_SEG(buf), h, FP_OFF(buf) + k,
                   cb - k > 0x7FFF ? 0x7FFF : cb - k);
            if (r >= NK_E_FIRST)
                return ERROR_INVALID_HANDLE;
            k += r;
        }
        if (k == cb || k && mode != 1 || !left)
            break;
        if (*sig != s) {
            *got = k;
            return 95;                  /* ERROR_INTERRUPT                  */
        }
        F(NK_SLEEP, 10, 0, 0);
        left--;
    }
    *got = k;
    return NO_ERROR;
}

/* -> 0xFFFF: Handle ist kein serieller Anschluss */
unsigned com_ioctl(PVOID data, PVOID parm, USHORT func, USHORT cat, USHORT h)
{
    struct fapi_comcfg cf;
    unsigned n, i, d;
    unsigned long b;
    PBYTE p = parm, q = data;
    UCHAR junk[16];

    if (h >= NCH || !com_n[h] || cat != 1 && cat != 11)
        return 0xFFFF;
    n = com_n[h] - 1;
    if (cat == 11) {
        if (func == 1) {                /* Empfangenes verwerfen            */
            if (com_ctl(n, &cf, 0))
                return ERROR_GEN_FAILURE;
            d = cf.retry;
            cf.retry |= 2;
            com_ctl(n, &cf, 1);
            for (i = 0; i < 1024; i++) {
                b = fx(NK_READ, my_ss(), h, LOC(junk), sizeof(junk));
                if (!b || b >= NK_E_FIRST)
                    break;
            }
            cf.retry = (UCHAR)d;
            com_ctl(n, &cf, 1);
            return NO_ERROR;
        }
        return func == 2 ? NO_ERROR : 1;    /* gesendet wird sofort        */
    }
    if (com_ctl(n, &cf, 0))
        return ERROR_GEN_FAILURE;
    switch (func) {
    case 0x41:                          /* Baud setzen                      */
        d = *(PUSHORT)p;
        if (!d)
            return ERROR_INVALID_PARAMETER;
        for (i = 0, b = 115200UL; b >= d; b -= d)
            i++;
        cf.divisor = b * 2 >= d ? i + 1 : i;
        break;
    case 0x42:                          /* Datenbits, Paritaet, Stoppbits   */
        if (p[0] < 5 || p[0] > 8 || p[1] > 4 || p[2] > 2)
            return ERROR_INVALID_PARAMETER;
        cf.lcr = (UCHAR)(p[0] - 5 | (p[2] ? 4 : 0) |
                         (p[1] ? (p[1] << 1 | 1) - 2 << 3 : 0));
        break;
    case 0x53:                          /* Geraeteblock setzen              */
        for (i = 0; i < sizeof(struct dcb); i++)
            ((UCHAR *)&dcb[n])[i] = p[i];
        if (!(dcb[n].f3 & 6))
            dcb[n].f3 |= 2;
        dcb_set[n] = 1;
        cf.retry = (UCHAR)(cf.retry & ~4 | 2 | (dcb[n].f1 & 8 ? 4 : 0));
        break;                          /* CTS bremst das Senden            */
    case 0x61:
        if (!cf.divisor)
            *(PUSHORT)q = 0;
        else {
            for (i = 0, b = 115200UL; b >= cf.divisor; b -= cf.divisor)
                if (!++i)
                    return ERROR_GEN_FAILURE;
            *(PUSHORT)q = i;
        }
        return NO_ERROR;
    case 0x62:
        q[0] = (UCHAR)((cf.lcr & 3) + 5);
        q[1] = (UCHAR)(cf.lcr & 8 ? (cf.lcr >> 4 & 3) + 1 : 0);
        q[2] = (UCHAR)(cf.lcr & 4 ? (cf.lcr & 3 ? 2 : 1) : 0);
        q[3] = 0;
        return NO_ERROR;
    case 0x64:                          /* Senden wird nicht angehalten     */
        *q = 0;
        return NO_ERROR;
    case 0x65:                          /* nichts mehr zu senden            */
        *q = 0;
        return NO_ERROR;
    case 0x66:
        *q = 3;                         /* DTR und RTS an                   */
        return NO_ERROR;
    case 0x67:
        *q = (UCHAR)(cf.msr & 0xF0);
        return NO_ERROR;
    case 0x68:                          /* Empfangsring (mindestens so viel) */
        ((PUSHORT)q)[0] = cf.lsr & 1;
        ((PUSHORT)q)[1] = 4096;
        return NO_ERROR;
    case 0x69:
        ((PUSHORT)q)[0] = 0;
        ((PUSHORT)q)[1] = 16;
        return NO_ERROR;
    case 0x6D:                          /* Fehler: Ueberlauf, Paritaet, Rahmen */
        *(PUSHORT)q = cf.lsr & 0x0E;
        return NO_ERROR;
    case 0x73:
        if (!dcb_set[n]) {              /* Vorgabe von OS/2                 */
            dcb[n].wto = dcb[n].rto = 6000;
            dcb[n].f1 = 1;              /* DTR an                           */
            dcb[n].f2 = 0x40;           /* RTS an                           */
            dcb[n].f3 = 2;
            dcb[n].xon = 0x11;
            dcb[n].xoff = 0x13;
        }
        for (i = 0; i < sizeof(struct dcb); i++)
            q[i] = ((UCHAR *)&dcb[n])[i];
        return NO_ERROR;
    default:
        return 1;                       /* ERROR_INVALID_FUNCTION           */
    }
    return com_ctl(n, &cf, 1) ? ERROR_INVALID_PARAMETER : NO_ERROR;
}
