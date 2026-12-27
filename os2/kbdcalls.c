/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KBDCALLS.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md, Stufe 1): Kbd* von
 * OS/2 1.x ueber KbdCharIn/KbdPeek/KbdShift der FAPI. Eigener Code nach
 * der veroeffentlichten Schnittstelle (os2/ordinals.txt).
 */
#include "os2dll.h"

const char os2_mod[] = "KBDCALLS";

/* KBDINFO.fsMask */
#define KM_ECHO_ON   0x0001
#define KM_ECHO_OFF  0x0002
#define KM_BINARY    0x0004
#define KM_ASCII     0x0008

static unsigned mask = KM_ECHO_ON | KM_ASCII;

/* Umschaltzustand wie OS/2 (Bits wie 0040:0017) aus KBDSHIFT_* */
static unsigned state(unsigned k)
{
    unsigned s = 0;
    if (k & KBDSHIFT_SHIFT)  s |= 0x0002;       /* linke Umschalt         */
    if (k & KBDSHIFT_CTRL)   s |= 0x0104;       /* Strg, linke Strg       */
    if (k & KBDSHIFT_ALT)    s |= 0x0208;       /* Alt, linke Alt         */
    if (k & KBDSHIFT_ALTGR)  s |= 0x0808;       /* rechte Alt             */
    if (k & KBDSHIFT_SCROLL) s |= 0x0010;
    if (k & KBDSHIFT_NUM)    s |= 0x0020;
    if (k & KBDSHIFT_CAPS)   s |= 0x0040;
    return s;
}

#define NOW()   state(F(NKD_KBDSHIFT, 0, 0, 0))  /* Zustand jetzt           */
/* Umschalttasten beim Druecken der zuletzt geholten Taste, Rasten jetzt    */
#define ATKEY() (F(NKD_KBDSHIFT, 1, 0, 0) & 0x0F | F(NKD_KBDSHIFT, 0, 0, 0) & 0x70)

/* Die FAPI liefert bei Zeichen 0 immer den Scancode der Taste und die
   Umschalttasten extra; OS/2 meldet wie das BIOS eigene Codes: Umschalt+F1
   54h, Strg+F1 5Eh, Alt+F1 68h, Strg+Links 73h ... (Toolkit-Beispiel
   TERMINAL endet mit Alt+F1). sh = KBDSHIFT_* der Taste */
static unsigned xlat(unsigned k, unsigned sh)
{
    static const unsigned char ct[] = { 0x77, 0x8D, 0x84, 0x8E, 0x73, 0x8F, 0x74,
                                        0x90, 0x75, 0x91, 0x76, 0x92, 0x93 };
    unsigned c = k & 0xFF, s = k >> 8, f = s >= 0x3B && s <= 0x44;
    if (c && c != 0xE0) {
        if (s == 0x0F && c == 9)        /* Tabulator                       */
            return sh & KBDSHIFT_CTRL ? 0x9400 : sh & KBDSHIFT_SHIFT ? 0x0F00 : k;
        if (sh & KBDSHIFT_CTRL && s == 0x0E && c == 8)
            return 0x0E7F;
        if (sh & KBDSHIFT_CTRL && s == 0x1C && c == 13)
            return 0x1C0A;
        return k;
    }
    if (sh & KBDSHIFT_ALT) {
        if (f)
            s += 0x2D;
        else if (s >= 0x02 && s <= 0x0D)    /* Alt+Ziffer                  */
            s += 0x76;
        else if (s >= 0x47 && s <= 0x53)
            s += 0x50;
        else if (s == 0x57 || s == 0x58)
            s += 0x34;
    } else if (sh & KBDSHIFT_CTRL) {
        if (f)
            s += 0x23;
        else if (s >= 0x47 && s <= 0x53)
            s = ct[s - 0x47];
        else if (s == 0x57 || s == 0x58)
            s += 0x32;
    } else if (s == 0x57 || s == 0x58)
        s += sh & KBDSHIFT_SHIFT ? 0x30 : 0x2E;
    else if (f && (sh & KBDSHIFT_SHIFT))
        s += 0x19;
    return s << 8 | c;
}

/* KBDKEYINFO: chChar, chScan, fbStatus, bNlsShift, fsState, time */
static void fill(PBYTE ki, unsigned k, unsigned st)
{
    unsigned c = k & 0xFF;
    if (c == 0xE0 && k != c)            /* grauer Block als 0: das kennen  */
        c = 0;                          /* alle (Blackbeard schrieb E0h)   */
    ki[0] = (UCHAR)c;
    ki[1] = (UCHAR)(k >> 8);
    ki[2] = k ? (UCHAR)(0x40 | (c ? 0 : 0x02)) : 0;
    ki[3] = 0;
    *(PUSHORT)(ki + 4) = st;
    *(PULONG)(ki + 6) = 0;
}

/* ---- Tastaturmonitor (DosMon*, os2/moncalls.c) -------------------------
   Ein Programm, das sich als Monitor fuer KBD$ anmeldet (Programmer's
   WorkBench, QuickHelp), liest die Tasten mit DosMonRead vor allen anderen
   und gibt weiter, was KbdCharIn sehen soll. Hier nur im eigenen Prozess:
   ATMONREAD holt sie von der FAPI, ATMONWRITE legt sie in mq, daraus lesen
   Kbd*. Umschalttasten allein gibt es bei der FAPI nicht als Taste; der
   Monitor bekommt sie aus dem Umschaltzustand (alle 30 ms verglichen, nur
   waehrend jemand in DosMonRead wartet). Paket: Merker (Bit 0 Anmeldung,
   High-Byte Scancode), KBDKEYINFO, Merker des Treibers (40h losgelassen). */
#define NMQ 32
#define PKT 14
#define ERROR_MON_INVALID_HANDLE 381
#define ERROR_MON_BUFFER_EMPTY 383
static unsigned char mon;               /* angemeldet                      */
static unsigned char mon_open;          /* Anmeldepaket steht aus          */
static unsigned mon_sh;                 /* zuletzt gemeldeter Zustand      */
static unsigned char mon_brk;           /* noch zu meldendes Loslassen     */
static unsigned char mon_alt;           /* Alt gemeldet, seither keine Taste */
static unsigned mon_tid;                /* Thread in DosMonRead             */
static unsigned mq[NMQ], mqs[NMQ];      /* Tasten, Umschaltzustand dazu    */
static unsigned kst;                    /* ... der letzten aus getkey/peek */
static volatile unsigned mq_r, mq_w;
static unsigned long mq_sem;

static unsigned fgetkey(void)
{
    unsigned k;
    do                                  /* 0 = von einem Signal geweckt    */
        k = F(NKD_KBDCHARIN, 0, 0, 0);
    while (!k || k == KEY_ALT || k >= NK_E_FIRST && k != NK_E_INTR);
    if (k == NK_E_INTR)
        return 0;
    kst = ATKEY();
    k = xlat(k, kst);
    kst = state(kst);
    return k;
}

static void qsem(unsigned op)
{
    struct fapi_sem s;
    s.sem = (unsigned long)(void __far *)&mq_sem;
    s.ms = 0xFFFFFFFFUL;
    FS(NK_SEM, op, LOC(&s), 0);
}

/* Liest der Aufrufer hinter dem Monitor? Der Thread, der DosMonRead ruft,
   nicht: bei VioPopUp wartet er selbst auf eine Taste (Toolkit-Beispiel
   MONITORS), aus mq kaeme dann nie eine */
static int chained(void)
{
    return mon && F(NK_THREAD, THREAD_SELF, 0, 0) != mon_tid;
}

/* Naechste Taste ansehen, 0 = keine. Alt allein (KEY_ALT, Menue der eigenen
   Programme) kennt OS/2 nicht als Zeichen */
static unsigned peek(void)
{
    unsigned k;
    if (chained()) {
        kst = mq_r == mq_w ? NOW() : mqs[mq_r % NMQ];
        return mq_r == mq_w ? 0 : mq[mq_r % NMQ];
    }
    while ((k = F(NKD_KBDPEEK, 0, 0, 0)) == KEY_ALT)
        F(NKD_KBDCHARIN, 0, 0, 0);
    kst = F(NKD_KBDSHIFT, 0, 0, 0);
    k = k < NK_E_FIRST ? xlat(k, kst) : 0;
    kst = state(kst);
    return k;
}

static unsigned getkey(void)
{
    if (!chained())
        return fgetkey();
    while (mq_r == mq_w) {
        if (!mon)                       /* inzwischen abgemeldet           */
            return fgetkey();
        qsem(SEM_SET);
        if (mq_r == mq_w && mon)
            qsem(SEM_WAIT);
    }
    kst = mqs[mq_r % NMQ];
    return mq[mq_r++ % NMQ];
}

USHORT API ATMONREG(USHORT on)
{
    mon = mon_open = (unsigned char)on;
    mon_tid = 0xFFFF;
    mon_sh = F(NKD_KBDSHIFT, 0, 0, 0) & 0x0F;
    qsem(SEM_CLEAR);                    /* wer auf eine Taste wartet, liest
                                           nach dem Abmelden selbst        */
    return NO_ERROR;
}

/* Umschalttaste gedrueckt/losgelassen -> Scancode | 80h beim Loslassen */
static unsigned shift_ev(void)
{
    static const unsigned char sc[4] = { 0x2A, 0x1D, 0x38, 0x38 };
    unsigned k = F(NKD_KBDSHIFT, 0, 0, 0) & 0x0F, d = k ^ mon_sh, i;
    if (mon_brk) {                      /* Alt schnell angetippt           */
        i = mon_brk;
        mon_brk = 0;
        return i;
    }
    for (i = 0; i < 4; i++)
        if (d & (1 << i)) {
            mon_sh ^= 1 << i;
            if (i > 1 && (k & (1 << i)))
                mon_alt = 1;
            return sc[i] | (k & (1 << i) ? 0 : 0x80);
        }
    return 0;
}

/* wait: 0 warten, 1 nicht; Paket nach p */
USHORT API ATMONREAD(USHORT wait, PBYTE p, USHORT cb)
{
    unsigned k, e;
    unsigned char i;
    if (cb < PKT)
        return ERROR_BUFFER_OVERFLOW;
    mon_tid = F(NK_THREAD, THREAD_SELF, 0, 0);
    for (i = 0; i < PKT; i++)
        p[i] = 0;
    if (mon_open) {
        mon_open = 0;
        p[0] = 1;
        return NO_ERROR;
    }
    for (;;) {
        if (!mon)
            return ERROR_MON_INVALID_HANDLE;
        if ((e = shift_ev()) != 0) {
            p[1] = p[3] = (UCHAR)e;     /* Scancode; KBDKEYINFO ohne Taste */
            p[2] = 0;
            *(PUSHORT)(p + 6) = NOW();
            if (e & 0x80)
                p[12] = 0x40;
            return NO_ERROR;
        }
        k = F(NKD_KBDPEEK, 0, 0, 0);
        if (k && k < NK_E_FIRST) {
            k = F(NKD_KBDCHARIN, 0, 0, 0);
            if (k == KEY_ALT) {         /* kuerzer als 30 ms gedrueckt?    */
                if (!mon_alt) {
                    mon_brk = 0xB8;
                    p[1] = p[3] = 0x38;
                    *(PUSHORT)(p + 6) = NOW() | 0x0208;
                    return NO_ERROR;
                }
                mon_alt = 0;
                continue;
            }
            if (k && k < NK_E_FIRST) {
                mon_alt = 0;
                p[1] = (UCHAR)(k >> 8);
                e = ATKEY();
                fill(p + 2, xlat(k, e), state(e));
                return NO_ERROR;
            }
        }
        if (wait)
            return ERROR_MON_BUFFER_EMPTY;
        F(NK_SLEEP, 30, 0, 0);
    }
}

/* Paket zurueck in den Strom: nur Tasten mit Zeichen */
USHORT API ATMONWRITE(PBYTE p)
{
    if (p[0] || (p[12] & 0x40) || !(p[4] & 0x40))
        return NO_ERROR;
    if (mq_w - mq_r >= NMQ)
        return NO_ERROR;                /* voll: wie beim Treiber verloren */
    mq[mq_w % NMQ] = p[2] | (unsigned)p[3] << 8;
    mqs[mq_w % NMQ] = *(PUSHORT)(p + 6);
    mq_w++;
    qsem(SEM_CLEAR);
    return NO_ERROR;
}

/* wait: 0 warten, 1 nicht warten */
USHORT API KBDCHARIN(PBYTE ki, USHORT wait, USHORT h)
{
    unsigned k;
    (void)h;
    if (wait > 1)
        return ERROR_KBD_INVALID_IOWAIT;
    k = wait && !peek() ? 0 : getkey();
    fill(ki, k, k ? kst : NOW());
    return NO_ERROR;
}

USHORT API KBDPEEK(PBYTE ki, USHORT h)
{
    unsigned k = peek();
    (void)h;
    fill(ki, k, kst);
    return NO_ERROR;
}

USHORT API KBDFLUSHBUFFER(USHORT h)
{
    (void)h;
    while (peek())
        getkey();
    return NO_ERROR;
}

/* KBDINFO: cb, fsMask, chTurnAround, fsInterim, fsState */
USHORT API KBDGETSTATUS(PUSHORT ki, USHORT h)
{
    (void)h;
    if (ki[0] < 10)
        return 376;                     /* ERROR_KBD_INVALID_LENGTH        */
    ki[1] = mask;
    ki[2] = 0x0D;                       /* Eingabe endet mit CR            */
    ki[3] = 0;
    ki[4] = NOW();
    return NO_ERROR;
}

USHORT API KBDSETSTATUS(PUSHORT ki, USHORT h)
{
    unsigned m;
    (void)h;
    if (ki[0] < 10)
        return 376;
    m = ki[1];
    if (m & KM_ECHO_ON)
        mask = (mask & ~KM_ECHO_OFF) | KM_ECHO_ON;
    if (m & KM_ECHO_OFF)
        mask = (mask & ~KM_ECHO_ON) | KM_ECHO_OFF;
    if (m & KM_BINARY)
        mask = (mask & ~KM_ASCII) | KM_BINARY;
    if (m & KM_ASCII)
        mask = (mask & ~KM_BINARY) | KM_ASCII;
    return NO_ERROR;
}

static char echo[3];

static void out(const char *s, unsigned n)
{
    if (mask & KM_ECHO_ON)
        F(NKD_VIOWRTTTY, OWN(s), n, 0);
}

/* STRINGINBUF: cb (Platz), cchIn (gelesen). ASCII: Zeile bis Enter mit
   Ruecktaste und Echo; binaer: cb Zeichen */
USHORT API KBDSTRINGIN(PBYTE b, PUSHORT si, USHORT wait, USHORT h)
{
    unsigned n = 0, max = si[0], k, c;
    (void)h;
    if (wait > 1)
        return ERROR_KBD_INVALID_IOWAIT;
    if (!max)
        return NO_ERROR;
    while (n < max) {
        if (wait && !peek())
            break;
        k = getkey();
        if (!k)
            break;
        c = k & 0xFF;
        if (mask & KM_BINARY) {
            b[n++] = (UCHAR)c;
            continue;
        }
        if (c == 0x0D) {
            b[n] = 0x0D;                /* bleibt hinter cchIn stehen      */
            echo[0] = 0x0D; echo[1] = 0x0A;
            out(echo, 2);
            break;
        }
        if (c == 8) {
            if (n) {
                n--;
                echo[0] = 8; echo[1] = ' '; echo[2] = 8;
                out(echo, 3);
            }
            continue;
        }
        if (c == 0 || c == 0xE0)        /* Sondertasten                    */
            continue;
        if (n + 1 >= max)               /* Platz fuer CR lassen            */
            continue;
        b[n++] = (UCHAR)c;
        echo[0] = (char)c;
        out(echo, 1);
    }
    si[1] = n;
    return NO_ERROR;
}

USHORT API KBDGETCP(ULONG rsv, PUSHORT cp, USHORT h)
{
    (void)rsv; (void)h;
    *cp = F(FAPI_CODEPAGE, 0, 0, 0);
    return NO_ERROR;
}

USHORT API KBDOPEN(PUSHORT h)
{
    *h = 0;
    return NO_ERROR;
}

USHORT API KBDCLOSE(USHORT h)          { (void)h; return NO_ERROR; }
USHORT API KBDGETFOCUS(USHORT w, USHORT h) { (void)w; (void)h; return NO_ERROR; }
USHORT API KBDFREEFOCUS(USHORT h)      { (void)h; return NO_ERROR; }
USHORT API KBDSYNCH(USHORT w)          { (void)w; return NO_ERROR; }

/* Codepage der Tastatur folgt der Sitzung; eigene Tabellen nimmt AT-DOS an,
   benutzt aber die Belegung aus KEYB */
USHORT API KBDSETCP(USHORT rsv, USHORT cp, USHORT h)
{
    (void)h;
    return rsv || (cp && F(FAPI_CODEPAGE, cp, 0, 0)) ? 472 : NO_ERROR;
}                                       /* ERROR_INVALID_CODE_PAGE         */

USHORT API KBDSETCUSTXT(PVOID t, USHORT h) { (void)t; (void)h; return NO_ERROR; }

USHORT API KBDGETHWID(PUSHORT p, USHORT h)
{
    (void)h;
    if (p[0] < 4)
        return ERROR_INVALID_PARAMETER;
    p[1] = 0xAB41;                      /* erweiterte Tastatur             */
    return NO_ERROR;
}
