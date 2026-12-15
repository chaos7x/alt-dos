/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Test R_DISP.EXE (docs/WIN16-TEST.md): OLE-Automatisierung
 * aus OLE2DISP.DLL (BSTR, VARIANT, SafeArray, Umwandlungen) und die
 * Landeseinstellungen aus OLE2NLS.DLL. Laedt beide mit LoadLibrary/
 * GetProcAddress: unter Windows 3.1 die DLLs von Microsoft (Office 4.x
 * bringt sie mit; Sollwerte), unter AT-DOS die eingebauten.
 *
 * Teil 1 BSTR, Teil 2 VARIANT (Init/Clear/Copy/CopyInd), Teil 3
 * VariantChangeType ueber alle einfachen Typen, Teil 4 SafeArray, Teil 5
 * Var*From* direkt, Teil 6 OLE2NLS, Teil 7 Typinfo aus INTERFACEDATA,
 * Standard-IDispatch und DispInvoke mit eigenem Objekt. Gleitkommawerte stehen als Bytes im
 * Programm und im Protokoll - das Programm rechnet selbst nicht damit.
 */
#include "w16log.h"

#pragma disable_message(309)

typedef char FAR *BSTR;
typedef DWORD HR;
typedef struct { WORD vt, r1, r2, r3; DWORD lo, hi; } VAR;   /* VARIANT, 16 Byte */
typedef struct { DWORD n; long lb; } SAB;                    /* SAFEARRAYBOUND   */

typedef BSTR (FAR PASCAL *T_SAS)(LPCSTR);
typedef int  (FAR PASCAL *T_SRAS)(BSTR FAR *, LPCSTR);
typedef BSTR (FAR PASCAL *T_SASL)(LPCSTR, UINT);
typedef int  (FAR PASCAL *T_SRASL)(BSTR FAR *, LPCSTR, UINT);
typedef void (FAR PASCAL *T_SFS)(BSTR);
typedef UINT (FAR PASCAL *T_SSL)(BSTR);
typedef void (FAR PASCAL *T_VI)(VAR FAR *);
typedef HR   (FAR PASCAL *T_VC)(VAR FAR *);
typedef HR   (FAR PASCAL *T_VCP)(VAR FAR *, VAR FAR *);
typedef HR   (FAR PASCAL *T_VCT)(VAR FAR *, VAR FAR *, WORD, WORD);
typedef void FAR *(FAR PASCAL *T_SAC)(WORD, UINT, SAB FAR *);
typedef HR   (FAR PASCAL *T_SA1)(void FAR *);
typedef UINT (FAR PASCAL *T_SAU)(void FAR *);
typedef HR   (FAR PASCAL *T_SAB)(void FAR *, UINT, long FAR *);
typedef HR   (FAR PASCAL *T_SAAD)(void FAR *, void FAR * FAR *);
typedef HR   (FAR PASCAL *T_SAEL)(void FAR *, long FAR *, void FAR *);
typedef HR   (FAR PASCAL *T_SACP)(void FAR *, void FAR * FAR *);
typedef HR   (FAR PASCAL *T_SADS)(UINT, void FAR * FAR *);
typedef HR   (FAR PASCAL *T_SARD)(void FAR *, SAB FAR *);
/* Var*From*: double als zwei DWORD (hoch, niedrig - PASCAL legt das
   erste Argument hoeher ab, so liegt der double richtig im Speicher) */
typedef HR (FAR PASCAL *T_I2I4)(long, short FAR *);
typedef HR (FAR PASCAL *T_XR8)(DWORD, DWORD, void FAR *);
typedef HR (FAR PASCAL *T_XCY)(DWORD, DWORD, void FAR *);
typedef HR (FAR PASCAL *T_XSTR)(LPSTR, DWORD, DWORD, void FAR *);
typedef HR (FAR PASCAL *T_BI4)(long, DWORD, DWORD, BSTR FAR *);
typedef HR (FAR PASCAL *T_BR8)(DWORD, DWORD, DWORD, DWORD, BSTR FAR *);
typedef HR (FAR PASCAL *T_BI2)(short, DWORD, DWORD, BSTR FAR *);
/* OLE2NLS */
typedef DWORD (FAR PASCAL *T_LCID)(void);
typedef DWORD (FAR PASCAL *T_COINIT)(void FAR *);
typedef void (FAR PASCAL *T_COUNINIT)(void);
typedef WORD  (FAR PASCAL *T_LANG)(void);
typedef int (FAR PASCAL *T_GLI)(DWORD, DWORD, LPSTR, int);
typedef int (FAR PASCAL *T_LCM)(DWORD, DWORD, LPCSTR, int, LPSTR, int);
typedef int (FAR PASCAL *T_CMP)(DWORD, DWORD, LPCSTR, int, LPCSTR, int);

static HINSTANCE hd, hn;
static T_SAS pSAS; static T_SRAS pSRAS; static T_SASL pSASL; static T_SRASL pSRASL;
static T_SFS pSFS; static T_SSL pSSL;
static T_VI pVI; static T_VC pVC; static T_VCP pVCP, pVCPI; static T_VCT pVCT;

static char s[300];
static char key[64];
static BYTE buf[64];

#define P(h, n) GetProcAddress(h, n)

static void zap(void FAR *p, WORD n)
{
    BYTE FAR *q = (BYTE FAR *)p;
    while (n--)
        *q++ = 0;
}
static void fil(void FAR *p, WORD n, BYTE b)
{
    BYTE FAR *q = (BYTE FAR *)p;
    while (n--)
        *q++ = b;
}

/* BSTR: Laenge, die 4 Byte davor (Laengenwort?) und Inhalt */
/* Zeiger in einem Speicherabzug: haengt an der Speicherverwaltung, daher
   als "50 50 50 50" (PPPP) ausgeben, wenn er der erwartete ist */
static void lg_kopf(LPCSTR k, const void FAR *p, WORD n, WORD at)
{
    BYTE t[32];
    WORD i;
    for (i = 0; i < n && i < sizeof(t); i++)
        t[i] = ((const BYTE FAR *)p)[i];
    if (*(DWORD FAR *)(t + at))
        *(DWORD *)(t + at) = 0x50505050UL;
    lg_bytes(k, t, n);
}

static void lg_bstr(LPCSTR k, BSTR b)
{
    if (!b) {
        wsprintf(s, "%s.null", k);
        lg_yes(s, 1);
        return;
    }
    wsprintf(s, "%s.len", k);
    lg_num(s, pSSL(b));
    if (OFFSETOF(b) >= 4) {
        wsprintf(s, "%s.vor", k);
        lg_bytes(s, (const BYTE FAR *)b - 4, 4);
    }
    wsprintf(s, "%s.daten", k);
    lg_bytes(s, (const BYTE FAR *)b, pSSL(b) + 1 > 24 ? 24 : pSSL(b) + 1);
}
static void lg_var(LPCSTR k, VAR FAR *v)
{
    wsprintf(s, "%s.vt", k);
    lg_hex(s, v->vt);
    if ((v->vt & 0xFFF) == 8 && !(v->vt & 0x4000)) {   /* VT_BSTR       */
        wsprintf(s, "%s.str", k);
        lg_str(s, v->lo ? (LPCSTR)v->lo : (LPCSTR)"(null)");
    } else {
        wsprintf(s, "%s.wert", k);
        lg_bytes(s, (const BYTE FAR *)&v->lo, 8);
    }
}

/* ---- Teil 1: BSTR ---------------------------------------------------- */
static void teil1(void)
{
    BSTR b, c;
    lg_group("bstr");
    b = pSAS("Hallo");
    lg_bstr("alloc", b);
    c = pSASL("ab\0cd", 5);
    lg_bstr("len5", c);
    pSFS(c);
    c = pSASL(0, 3);
    lg_bstr("lennull", c);
    pSFS(c);
    c = pSAS("");
    lg_bstr("leer", c);
    pSFS(c);
    c = pSAS(0);
    lg_yes("allocnull", c == 0);
    lg_num("re.r", pSRAS(&b, "Welt!"));
    lg_bstr("re", b);
    lg_num("rel.r", pSRASL(&b, "xyz", 2));
    lg_bstr("rel", b);
    lg_num("rel0.r", pSRASL(&b, 0, 4));
    lg_bstr("rel0", b);
    lg_num("lennull0", pSSL(0));
    pSFS(b);
    pSFS(0);
    lg_yes("frei", 1);
}

/* ---- Teil 2: VARIANT -------------------------------------------------- */
static void teil2(void)
{
    VAR a, b;
    long l = 4711;
    BSTR x;
    lg_group("var");
    fil(&a, sizeof(a), 0xAA);
    pVI(&a);
    lg_bytes("init", (const BYTE FAR *)&a, 16);
    fil(&a, sizeof(a), 0xAA);
    a.vt = 3; a.lo = 5;
    lg_hex("clear.r", pVC(&a));
    lg_bytes("clear", (const BYTE FAR *)&a, 16);
    fil(&a, sizeof(a), 0xAA);
    a.vt = 0x7F;
    lg_hex("clearbad.r", pVC(&a));
    lg_hex("clearbad.vt", a.vt);
    a.vt = 0x2003;  a.lo = 0;                   /* VT_ARRAY|VT_I4, kein Feld */
    lg_hex("cleararr0.r", pVC(&a));
    /* Kopie einer Zeichenkette ist eine neue */
    pVI(&a); pVI(&b);
    a.vt = 8; a.lo = (DWORD)pSAS("kopie");
    lg_hex("copy.r", pVCP(&b, &a));
    lg_var("copy", &b);
    lg_yes("copy.neu", b.lo != a.lo);
    pVC(&b);
    lg_kopf("copyclr", &b, 16, 8);
    /* Kopie ueber ein belegtes Ziel gibt das alte frei */
    b.vt = 8; b.lo = (DWORD)pSAS("alt");
    lg_hex("copyover.r", pVCP(&b, &a));
    lg_var("copyover", &b);
    pVC(&b);
    /* Verweise */
    b.vt = 0x4003; b.lo = (DWORD)(long FAR *)&l;
    pVI(&a);
    lg_hex("copyref.r", pVCP(&a, &b));
    lg_yes("copyref.zeiger", a.vt == 0x4003 && a.lo == b.lo);
    pVI(&a);
    lg_hex("copyind.r", pVCPI(&a, &b));
    lg_var("copyind", &a);
    x = pSAS("ref");
    b.vt = 0x4008; b.lo = (DWORD)(BSTR FAR *)&x;
    pVI(&a);
    lg_hex("copyindstr.r", pVCPI(&a, &b));
    lg_var("copyindstr", &a);
    lg_yes("copyindstr.neu", a.lo != (DWORD)x);
    pVC(&a);
    pSFS(x);
    b.vt = 0x400C; b.lo = (DWORD)(VAR FAR *)&a;  /* BYREF|VARIANT       */
    a.vt = 2; a.lo = 0x1234;
    { VAR c; pVI(&c);
      lg_hex("copyindvar.r", pVCPI(&c, &b));
      lg_var("copyindvar", &c); }
    /* eigener Inhalt, ungueltiger Typ */
    a.vt = 3; a.lo = 99;
    lg_hex("copyself.r", pVCP(&a, &a));
    lg_var("copyself", &a);
    b.vt = 0x55;
    pVI(&a);
    lg_hex("copybad.r", pVCP(&a, &b));
    lg_hex("copybad.vt", a.vt);
}

/* ---- Teil 3: VariantChangeType --------------------------------------- */
struct src { const char *n; WORD vt; DWORD lo, hi; const char *str; };
static const struct src srcs[] = {
    { "empty", 0, 0, 0, 0 },
    { "null", 1, 0, 0, 0 },
    { "i2m5", 2, 0xFFFB, 0, 0 },
    { "i2max", 2, 0x7FFF, 0, 0 },
    { "i4big", 3, 70000L, 0, 0 },
    { "i4m123", 3, (DWORD)-123L, 0, 0 },
    { "r4_2.5", 4, 0x40200000UL, 0, 0 },
    { "r4_m0.5", 4, 0xBF000000UL, 0, 0 },
    { "r8_m1234.5678", 5, 0x6D5CFAADUL, 0xC0934A45UL, 0 },
    { "r8_3.5", 5, 0, 0x400C0000UL, 0 },
    { "r8_1e20", 5, 0x78B58C40UL, 0x4415AF1DUL, 0 },
    { "r8_0.1", 5, 0x9999999AUL, 0x3FB99999UL, 0 },
    { "cy_1.2345", 6, 12345L, 0, 0 },
    { "cy_m7", 6, (DWORD)-70000L, 0xFFFFFFFFUL, 0 },
    { "date35000.5", 7, 0, 0x40E11710UL, 0 },
    { "date0", 7, 0, 0, 0 },
    { "str42", 8, 0, 0, "42" },
    { "str3,5", 8, 0, 0, " 3,5 " },
    { "str1.5", 8, 0, 0, "1.5" },
    { "strabc", 8, 0, 0, "abc" },
    { "strdate", 8, 0, 0, "15.12.94" },
    { "strzeit", 8, 0, 0, "15.12.94 13:45:10" },
    { "strwahr", 8, 0, 0, "Wahr" },
    { "strtrue", 8, 0, 0, "True" },
    { "strleer", 8, 0, 0, "" },
    { "boolt", 11, 0xFFFF, 0, 0 },
    { "boolf", 11, 0, 0, 0 },
    { "err5", 10, 5, 0, 0 },
    { 0, 0, 0, 0, 0 }
};
static const WORD dsts[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11 };
static const char *const dstn[] = { "empty", "null", "i2", "i4", "r4", "r8", "cy",
                                     "date", "bstr", "err", "bool" };
static void teil3(void)
{
    const struct src *q;
    WORD i;
    VAR a, b;
    HR r;
    lg_group("cvt");
    for (q = srcs; q->n; q++) {
        for (i = 0; i < sizeof(dsts) / sizeof(dsts[0]); i++) {
            pVI(&a); pVI(&b);
            a.vt = q->vt; a.lo = q->lo; a.hi = q->hi;
            if (q->str)
                a.lo = (DWORD)pSAS(q->str);
            fil(&b, sizeof(b), 0);
            r = pVCT(&b, &a, 0, dsts[i]);
            wsprintf(s, "%s.%s.r", (LPSTR)q->n, (LPSTR)dstn[i]);
            lg_hex(s, r);
            if (!r) {
                wsprintf(key, "%s.%s", (LPSTR)q->n, (LPSTR)dstn[i]);
                /* Bits des Zeigers auf die Zeichenkette (Microsoft kopiert
                   sie vorher, AT-DOS nicht): Selektor bzw. ganz ausblenden */
                if (q->str && dsts[i] != 8 && (WORD)(b.lo >> 16) == (WORD)(a.lo >> 16))
                    b.lo = dsts[i] <= 1 ? 0x50505050UL : (b.lo & 0xFFFF) | 0x50500000UL;
                lg_var(key, &b);
            }
            pVC(&a); pVC(&b);
        }
    }
    /* an Ort und Stelle, und VT_BYREF als Quelle */
    a.vt = 3; a.lo = 12; a.hi = 0;
    lg_hex("inplace.r", pVCT(&a, &a, 0, 8));
    lg_var("inplace", &a);
    pVC(&a);
    {
        long l = -9;
        b.vt = 0x4003; b.lo = (DWORD)(long FAR *)&l;
        pVI(&a);
        lg_hex("byref.r", pVCT(&a, &b, 0, 2));
        lg_var("byref", &a);
        lg_hex("tobyref.r", pVCT(&a, &a, 0, 0x4002));
        lg_hex("toarray.r", pVCT(&a, &a, 0, 0x2003));
        lg_hex("tovariant.r", pVCT(&a, &a, 0, 12));
        lg_hex("todisp.r", pVCT(&a, &a, 0, 9));
    }
}

/* ---- Teil 4: SafeArray ----------------------------------------------- */
static void teil4(void)
{
    T_SAC pC = (T_SAC)P(hd, "SafeArrayCreate");
    T_SA1 pD = (T_SA1)P(hd, "SafeArrayDestroy");
    T_SAU pDim = (T_SAU)P(hd, "SafeArrayGetDim");
    T_SAU pES = (T_SAU)P(hd, "SafeArrayGetElemsize");
    T_SAB pUB = (T_SAB)P(hd, "SafeArrayGetUBound");
    T_SAB pLB = (T_SAB)P(hd, "SafeArrayGetLBound");
    T_SA1 pLk = (T_SA1)P(hd, "SafeArrayLock");
    T_SA1 pUl = (T_SA1)P(hd, "SafeArrayUnlock");
    T_SAAD pAD = (T_SAAD)P(hd, "SafeArrayAccessData");
    T_SA1 pUAD = (T_SA1)P(hd, "SafeArrayUnaccessData");
    T_SAEL pGE = (T_SAEL)P(hd, "SafeArrayGetElement");
    T_SAEL pPE = (T_SAEL)P(hd, "SafeArrayPutElement");
    T_SACP pCp = (T_SACP)P(hd, "SafeArrayCopy");
    T_SADS pADs = (T_SADS)P(hd, "SafeArrayAllocDescriptor");
    T_SA1 pADa = (T_SA1)P(hd, "SafeArrayAllocData");
    T_SA1 pDDs = (T_SA1)P(hd, "SafeArrayDestroyDescriptor");
    T_SA1 pDDa = (T_SA1)P(hd, "SafeArrayDestroyData");
    T_SARD pRd = (T_SARD)P(hd, "SafeArrayRedim");
    SAB bd[2];
    void FAR *a, FAR *c;
    void FAR *d;
    long ix[2], v, u;
    BSTR x, y;
    VAR vv;
    WORD i;
    lg_group("sa");
    lg_yes("procs", pC && pD && pDim && pES && pUB && pLB && pLk && pUl && pAD && pUAD
           && pGE && pPE && pCp && pADs && pADa && pDDs && pDDa && pRd);
    if (!(pC && pD && pDim && pES && pUB && pLB && pLk && pUl && pAD && pUAD
          && pGE && pPE && pCp && pADs && pADa && pDDs && pDDa && pRd))
        return;
    bd[0].n = 3; bd[0].lb = 1;
    bd[1].n = 4; bd[1].lb = -2;
    a = pC(3, 2, bd);
    lg_yes("create", a != 0);
    if (!a)
        return;
    lg_kopf("kopf", a, 32, 12);
    lg_num("dim", pDim(a));
    lg_num("elem", pES(a));
    for (i = 0; i <= 3; i++) {
        v = u = 77;
        wsprintf(s, "lb%u.r", i); lg_hex(s, pLB(a, i, &v));
        wsprintf(s, "lb%u", i); lg_num(s, v);
        wsprintf(s, "ub%u.r", i); lg_hex(s, pUB(a, i, &u));
        wsprintf(s, "ub%u", i); lg_num(s, u);
    }
    /* Elemente: Index 1 = erste Dimension (wie rgsabound[0]?) */
    for (i = 0; i < 12; i++) {
        ix[0] = 1 + i % 3; ix[1] = -2 + i / 3;
        v = 100 + i;
        pPE(a, ix, &v);
    }
    lg_yes("access.r", pAD(a, &d) == 0);
    lg_kopf("kopflock", a, 32, 12);
    lg_bytes("daten", (const BYTE FAR *)d, 48);
    lg_hex("destroylocked.r", pD(a));
    pUAD(a);
    ix[0] = 4; ix[1] = 0;
    lg_hex("putaus.r", pPE(a, ix, &v));
    ix[0] = 2; ix[1] = 1;
    v = 0;
    lg_hex("get.r", pGE(a, ix, &v));
    lg_num("get", v);
    lg_hex("lock.r", pLk(a));
    lg_hex("unlock.r", pUl(a));
    lg_hex("unlock2.r", pUl(a));
    c = 0;
    lg_hex("copy.r", pCp(a, &c));
    if (c) {
        lg_kopf("copykopf", c, 32, 12);
        ix[0] = 3; ix[1] = 1;
        v = 0; pGE(c, ix, &v);
        lg_num("copyget", v);
        lg_hex("copydestroy.r", pD(c));
    }
    lg_hex("destroy.r", pD(a));
    /* Zeichenketten: Put kopiert, Get liefert eine Kopie */
    bd[0].n = 2; bd[0].lb = 0;
    a = pC(8, 1, bd);
    lg_yes("bstr.create", a != 0);
    if (a) {
        lg_num("bstr.elem", pES(a));
        x = pSAS("feld");
        ix[0] = 1;
        lg_hex("bstr.put.r", pPE(a, ix, x));
        y = 0;
        lg_hex("bstr.get.r", pGE(a, ix, &y));
        lg_yes("bstr.neu", y && y != x);
        if (y) lg_str("bstr.get", y);
        pSFS(y); pSFS(x);
        lg_hex("bstr.destroy.r", pD(a));
    }
    a = pC(12, 1, bd);
    lg_yes("var.create", a != 0);
    if (a) {
        lg_num("var.elem", pES(a));
        pVI(&vv); vv.vt = 8; vv.lo = (DWORD)pSAS("im feld");
        ix[0] = 0;
        lg_hex("var.put.r", pPE(a, ix, &vv));
        pVC(&vv);
        lg_hex("var.get.r", pGE(a, ix, &vv));
        lg_var("var.get", &vv);
        pVC(&vv);
        pD(a);
    }
    for (i = 0; i <= 13; i++) {                 /* welche Typen gehen    */
        a = pC(i, 1, bd);
        wsprintf(s, "typ%u", i);
        lg_num(s, a ? (long)pES(a) : -1L);
        if (a) pD(a);
    }
    a = pC(3, 0, bd);
    lg_yes("dim0", a != 0);
    if (a) pD(a);
    /* von Hand: Beschreibung, Daten, Groesse aendern */
    a = 0;
    lg_hex("ads.r", pADs(2, &a));
    if (a) {
        lg_kopf("ads.kopf", a, 32, 12);
        ((WORD FAR *)a)[2] = 2;                 /* cbElements            */
        ((SAB FAR *)((BYTE FAR *)a + 16))[0].n = 5;
        ((SAB FAR *)((BYTE FAR *)a + 16))[0].lb = 0;
        ((SAB FAR *)((BYTE FAR *)a + 16))[1].n = 2;
        ((SAB FAR *)((BYTE FAR *)a + 16))[1].lb = 0;
        lg_hex("ada.r", pADa(a));
        lg_kopf("ada.kopf", a, 32, 12);
        bd[0].n = 3; bd[0].lb = 1;
        lg_hex("redim.r", pRd(a, bd));
        lg_kopf("redim.kopf", a, 32, 12);
        lg_hex("dda.r", pDDa(a));
        lg_hex("dds.r", pDDs(a));
    }
}

/* ---- Teil 5: Var*From* direkt ---------------------------------------- */
static void teil5(void)
{
    T_I2I4 pI2I4 = (T_I2I4)P(hd, "VarI2FromI4");
    T_XR8 pI4R8 = (T_XR8)P(hd, "VarI4FromR8");
    T_XR8 pR4R8 = (T_XR8)P(hd, "VarR4FromR8");
    T_XR8 pCyR8 = (T_XR8)P(hd, "VarCyFromR8");
    T_XCY pR8Cy = (T_XCY)P(hd, "VarR8FromCy");
    T_XSTR pR8S = (T_XSTR)P(hd, "VarR8FromStr");
    T_XSTR pI4S = (T_XSTR)P(hd, "VarI4FromStr");
    T_XSTR pDS = (T_XSTR)P(hd, "VarDateFromStr");
    T_XSTR pCyS = (T_XSTR)P(hd, "VarCyFromStr");
    T_BI4 pBI4 = (T_BI4)P(hd, "VarBstrFromI4");
    T_BI2 pBI2 = (T_BI2)P(hd, "VarBstrFromI2");
    T_BR8 pBR8 = (T_BR8)P(hd, "VarBstrFromR8");
    T_BR8 pBD = (T_BR8)P(hd, "VarBstrFromDate");
    T_BR8 pBCy = (T_BR8)P(hd, "VarBstrFromCy");
    static const DWORD r8s[][2] = {             /* hoch, niedrig         */
        { 0x40040000UL, 0 },                    /* 2.5                   */
        { 0x400C0000UL, 0 },                    /* 3.5                   */
        { 0xC0040000UL, 0 },                    /* -2.5                  */
        { 0x41E00000UL, 0 },                    /* 2^31                  */
        { 0x3FB99999UL, 0x9999999AUL },         /* 0.1                   */
        { 0x400921FBUL, 0x54442D18UL },         /* pi                    */
        { 0x4415AF1DUL, 0x78B58C40UL },         /* 1e20                  */
        { 0x3E7AD7F2UL, 0x9ABCAF48UL },         /* 1e-7                  */
        { 0x40E1178EUL, 0x38DA3C21UL },         /* 35004.44444 (Datum)   */
        { 0xC0934A45UL, 0x6D5CFAADUL },         /* -1234.5678            */
    };
    static const char *const strs[] = { "1,5", "1.5", "  -17 ", "1e3", "1,5e-2", "12.345,67",
                                        "&H1F", "abc", "15.12.1994", "1994-12-15", "13:45",
                                        "15. Dezember 1994", "2147483648", "" };
    BYTE o[8];
    BSTR b;
    short sh;
    WORD i;
    DWORD lc = 0x0407;
    lg_group("conv");
    if (pI2I4) {
        sh = 1; lg_hex("i2i4big.r", pI2I4(70000L, &sh)); lg_num("i2i4big", sh);
        sh = 1; lg_hex("i2i4.r", pI2I4(-300L, &sh)); lg_num("i2i4", sh);
    }
    for (i = 0; i < sizeof(r8s) / sizeof(r8s[0]); i++) {
        if (pI4R8) { zap(o, 8); wsprintf(s, "i4r8.%u.r", i); lg_hex(s, pI4R8(r8s[i][0], r8s[i][1], o));
                     wsprintf(s, "i4r8.%u", i); lg_bytes(s, o, 4); }
        if (pR4R8) { zap(o, 8); wsprintf(s, "r4r8.%u.r", i); lg_hex(s, pR4R8(r8s[i][0], r8s[i][1], o));
                     wsprintf(s, "r4r8.%u", i); lg_bytes(s, o, 4); }
        if (pCyR8) { zap(o, 8); wsprintf(s, "cyr8.%u.r", i); lg_hex(s, pCyR8(r8s[i][0], r8s[i][1], o));
                     wsprintf(s, "cyr8.%u", i); lg_bytes(s, o, 8); }
        if (pBR8) { b = 0; wsprintf(s, "bstrr8.%u.r", i); lg_hex(s, pBR8(r8s[i][0], r8s[i][1], lc, 0, &b));
                    wsprintf(s, "bstrr8.%u", i); lg_str(s, b ? b : (LPSTR)"(null)"); pSFS(b); }
        if (pBD) { b = 0; wsprintf(s, "bstrdate.%u.r", i); lg_hex(s, pBD(r8s[i][0], r8s[i][1], lc, 0, &b));
                   wsprintf(s, "bstrdate.%u", i); lg_str(s, b ? b : (LPSTR)"(null)"); pSFS(b); }
        if (pBCy) { b = 0; wsprintf(s, "bstrcy.%u.r", i); lg_hex(s, pBCy(r8s[i][1], r8s[i][0], lc, 0, &b));
                    wsprintf(s, "bstrcy.%u", i); lg_str(s, b ? b : (LPSTR)"(null)"); pSFS(b); }
        if (pR8Cy) { zap(o, 8); wsprintf(s, "r8cy.%u.r", i); lg_hex(s, pR8Cy(r8s[i][1], r8s[i][0], o));
                     wsprintf(s, "r8cy.%u", i); lg_bytes(s, o, 8); }
    }
    for (i = 0; i < sizeof(strs) / sizeof(strs[0]); i++) {
        if (pR8S) { zap(o, 8); wsprintf(s, "r8str.%u.r", i); lg_hex(s, pR8S((LPSTR)strs[i], lc, 0, o));
                    wsprintf(s, "r8str.%u", i); lg_bytes(s, o, 8); }
        if (pI4S) { zap(o, 8); wsprintf(s, "i4str.%u.r", i); lg_hex(s, pI4S((LPSTR)strs[i], lc, 0, o));
                    wsprintf(s, "i4str.%u", i); lg_bytes(s, o, 4); }
        if (pDS) { zap(o, 8); wsprintf(s, "datestr.%u.r", i); lg_hex(s, pDS((LPSTR)strs[i], lc, 0, o));
                   wsprintf(s, "datestr.%u", i); lg_bytes(s, o, 8); }
        if (pCyS) { zap(o, 8); wsprintf(s, "cystr.%u.r", i); lg_hex(s, pCyS((LPSTR)strs[i], lc, 0, o));
                    wsprintf(s, "cystr.%u", i); lg_bytes(s, o, 8); }
    }
    if (pBI4) {
        b = 0; lg_hex("bstri4.r", pBI4(-1234567L, lc, 0, &b)); lg_str("bstri4", b ? b : (LPSTR)"(null)"); pSFS(b);
        b = 0; lg_hex("bstri4us.r", pBI4(1234567L, 0x0409, 0, &b)); lg_str("bstri4us", b ? b : (LPSTR)"(null)"); pSFS(b);
    }
    if (pBI2) {
        b = 0; lg_hex("bstri2.r", pBI2(-5, lc, 0, &b)); lg_str("bstri2", b ? b : (LPSTR)"(null)"); pSFS(b);
    }
    if (pBR8) {
        b = 0; lg_hex("bstrr8us.r", pBR8(0xC0934A45UL, 0x6D5CFAADUL, 0x0409, 0, &b));
        lg_str("bstrr8us", b ? b : (LPSTR)"(null)"); pSFS(b);
    }
}

/* ---- Teil 6: OLE2NLS -------------------------------------------------- */
static void teil6(void)
{
    T_LCID pLC = (T_LCID)P(hn, "GetUserDefaultLCID");
    T_LCID pSLC = (T_LCID)P(hn, "GetSystemDefaultLCID");
    T_LANG pLG = (T_LANG)P(hn, "GetUserDefaultLangID");
    T_LANG pSLG = (T_LANG)P(hn, "GetSystemDefaultLangID");
    T_GLI pGLI = (T_GLI)P(hn, "GetLocaleInfoA");
    T_LCM pLCM = (T_LCM)P(hn, "LCMapStringA");
    T_CMP pCMP = (T_CMP)P(hn, "CompareStringA");
    static const WORD lt[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
                               0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A,
                               0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25,
                               0x26, 0x27, 0x28, 0x29, 0x2A, 0x30, 0x31, 0x38, 0x43, 0x44, 0x45,
                               0x46, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57,
                               0x1001, 0x1002, 0x1003, 0x1004, 0x1005, 0x1006, 0x1007 };
    static const char *const cmp[][2] = {
        { "abc", "ABC" }, { "abc", "abd" }, { "a", "\xE4" }, { "\xE4", "b" }, { "\xDF", "ss" },
        { "ab", "a-b" }, { "co-op", "coop" }, { "Z", "a" }, { "1", "a" }, { "a b", "ab" },
        { "\xC4rger", "Arger" }, { "\xF6", "oe" }, { "", "a" }, { "x", "" }
    };
    static const DWORD cfl[] = { 0, 1, 2, 4, 0x1000 };
    static const char mapin[] = "\xC4\xF6\xFC\xDF abcXYZ 1-2";
    static const DWORD mfl[] = { 0x100, 0x200, 0x400, 0x401, 0x1000 | 0x400 };
    WORD i, k;
    int n;
    DWORD lc;
    lg_group("nls");
    lg_yes("procs", pLC && pLG && pGLI && pLCM && pCMP);
    if (!(pLC && pLG && pGLI && pLCM && pCMP))
        return;
    lc = pLC();
    lg_hex("lcid", lc);
    lg_hex("langid", pLG());
    if (pSLC) lg_hex("syslcid", pSLC());
    if (pSLG) lg_hex("syslangid", pSLG());
    for (k = 0; k < 2; k++) {
        DWORD l = k ? 0x0409 : lc;
        for (i = 0; i < sizeof(lt) / sizeof(lt[0]); i++) {
            fil(s, 80, 'x');
            n = pGLI(l, lt[i], s, 80);
            wsprintf(lg_buf + 128, "%s%X", (LPSTR)(k ? "us." : "de."), lt[i]);
            if (n > 0 && n <= 80) {
                s[n < 80 ? n : 79] = 0;
                lg_str(lg_buf + 128, s);
            } else
                lg_num(lg_buf + 128, n);
        }
    }
    lg_num("gli.groesse", pGLI(lc, 0x0E, 0, 0));
    lg_num("gli.knapp", pGLI(lc, 0x20, s, 3));
    lg_num("gli.bad", pGLI(lc, 0x7777, s, 80));
    lg_num("gli.badlcid", pGLI(0x0C0C, 0x0E, s, 80));
    for (i = 0; i < sizeof(cmp) / sizeof(cmp[0]); i++)
        for (k = 0; k < sizeof(cfl) / sizeof(cfl[0]); k++) {
            wsprintf(s, "cmp.%u.%lX", i, cfl[k]);
            lg_num(s, pCMP(lc, cfl[k], cmp[i][0], -1, cmp[i][1], -1));
        }
    lg_num("cmp.len", pCMP(lc, 0, "abcd", 2, "abxx", 2));
    for (k = 0; k < sizeof(mfl) / sizeof(mfl[0]); k++) {
        fil(buf, sizeof(buf), 0xEE);
        n = pLCM(lc, mfl[k], mapin, -1, (LPSTR)buf, sizeof(buf));
        wsprintf(s, "map.%lX.n", mfl[k]);
        lg_num(s, n);
        wsprintf(s, "map.%lX", mfl[k]);
        lg_bytes(s, buf, n > 0 && n < 40 ? n : 40);
    }
    lg_num("map.groesse", pLCM(lc, 0x400, mapin, -1, 0, 0));
}

/* ---- Teil 7: CreateDispTypeInfo, CreateStdDispatch, DispInvoke ------- */
/* eigenes Objekt: Methoden FAR CDECL mit dem Objekt vorn (wie OLE 2) */
typedef struct { void FAR *vt; long x; long ref; } OBJ;
#define MC __far __cdecl __loadds
static long MC o_add(OBJ FAR *o, short a, long b) { (void)o; return a + b; }
static short MC o_getx(OBJ FAR *o) { return (short)o->x; }
static void MC o_putx(OBJ FAR *o, short v) { o->x = v; }
static BSTR MC o_cat(OBJ FAR *o, BSTR a, BSTR b)
{
    char t[64];
    (void)o;
    lstrcpy(t, a ? a : "");
    lstrcat(t, b ? b : "");
    return pSAS(t);
}
static long MC o_hi(OBJ FAR *o, DWORD lo, DWORD hi) { (void)o; (void)lo; return (long)hi; }
static long MC o_var(OBJ FAR *o, VAR v) { (void)o; return (long)v.vt << 16 | (WORD)v.lo; }
static long MC o_ref(OBJ FAR *o, long FAR *p) { (void)o; return p ? ++*p : -1; }
static void (FAR *o_vt[])() = {
    0, 0, 0, (void (FAR *)())o_add, (void (FAR *)())o_getx, (void (FAR *)())o_putx,
    (void (FAR *)())o_cat, (void (FAR *)())o_hi, (void (FAR *)())o_var,
    (void (FAR *)())o_ref
};
typedef struct { char FAR *nm; WORD vt; } PD;
typedef struct { char FAR *nm; PD FAR *pd; long id; WORD im, cc, na, fl, vr; } MD;
typedef struct { MD FAR *md; WORD n; } IDATA;
typedef struct { VAR FAR *arg; long FAR *named; WORD n, nnamed; } DPAR;
static PD pd_add[] = { { "a", 2 }, { "b", 3 } };
static PD pd_put[] = { { "wert", 2 } };
static PD pd_cat[] = { { "s1", 8 }, { "s2", 8 } };
static PD pd_hi[] = { { "d", 5 } };
static PD pd_var[] = { { "v", 12 } };
static PD pd_ref[] = { { "p", 0x4003 } };
static MD md7[] = {
    { "Add", pd_add, 1, 3, 1, 2, 1, 3 },
    { "X", 0, 2, 4, 1, 0, 2, 2 },
    { "X", pd_put, 2, 5, 1, 1, 4, 0 },
    { "Cat", pd_cat, 3, 6, 1, 2, 1, 8 },
    { "Hi", pd_hi, 4, 7, 1, 1, 1, 3 },
    { "Var", pd_var, 5, 8, 1, 1, 1, 3 },
    { "Ref", pd_ref, 6, 9, 1, 1, 1, 3 },
};
typedef HR (FAR PASCAL *T_CDTI)(IDATA FAR *, DWORD, void FAR * FAR *);
typedef HR (FAR PASCAL *T_CSD)(void FAR *, void FAR *, void FAR *, void FAR * FAR *);
typedef HR (FAR PASCAL *T_DGI)(void FAR *, char FAR * FAR *, UINT, long FAR *);
typedef HR (FAR __cdecl *T_QI)(void FAR *, const void FAR *, void FAR * FAR *);
typedef DWORD (FAR __cdecl *T_AR)(void FAR *);
typedef HR (FAR __cdecl *T_GTC)(void FAR *, UINT FAR *);
typedef HR (FAR __cdecl *T_GTI)(void FAR *, UINT, DWORD, void FAR * FAR *);
typedef HR (FAR __cdecl *T_DIDS)(void FAR *, const void FAR *, char FAR * FAR *, UINT, DWORD,
                                 long FAR *);
typedef HR (FAR __cdecl *T_DINV)(void FAR *, long, const void FAR *, DWORD, WORD, DPAR FAR *,
                                 VAR FAR *, void FAR *, UINT FAR *);
typedef HR (FAR __cdecl *T_TGN)(void FAR *, long, BSTR FAR *, UINT, UINT FAR *);
#define VTF(o, k) (((void (FAR * FAR *)())*(void FAR * FAR *)(o))[k])
static const BYTE iid_null[16];
static const BYTE iid_disp[16] = { 0x00, 0x04, 0x02, 0, 0, 0, 0, 0,
                                   0xC0, 0, 0, 0, 0, 0, 0, 0x46 };
static OBJ obj7;
static VAR av[4], rv;
static long nmd[4];
static DPAR dp7;
static UINT aerr;
static void inv7(LPCSTR k, void FAR *d, long id, WORD fl, WORD n, WORD nn)
{
    HR r;
    dp7.arg = av; dp7.named = nmd; dp7.n = n; dp7.nnamed = nn;
    fil(&rv, sizeof(rv), 0x77);
    aerr = 0x5555;
    r = ((T_DINV)VTF(d, 6))(d, id, iid_null, 0x0407, fl, &dp7, &rv, 0, &aerr);
    wsprintf(s, "%s.rc", k);
    lg_hex(s, r);
    if (!r)
        lg_var(k, &rv);
    else {
        wsprintf(s, "%s.argerr", k);
        lg_hex(s, aerr);
    }
    if (!r && rv.vt == 8)
        pVC(&rv);
}
static void teil7(void)
{
    T_CDTI pCDTI = (T_CDTI)P(hd, "CreateDispTypeInfo");
    T_CSD pCSD = (T_CSD)P(hd, "CreateStdDispatch");
    T_DGI pDGI = (T_DGI)P(hd, "DispGetIDsOfNames");
    IDATA id;
    void FAR *ti = 0, FAR *un = 0, FAR *d = 0, FAR *t2 = 0;
    char FAR *nm[3];
    long ids[3];
    BSTR bn[4];
    UINT c;
    HR r;
    lg_group("disp");
    lg_yes("inv.procs", pCDTI && pCSD && pDGI);
    if (!pCDTI || !pCSD || !pDGI)
        return;
    obj7.vt = o_vt;
    id.md = md7; id.n = sizeof(md7) / sizeof(md7[0]);
    r = pCDTI(&id, 0x0407, &ti);
    lg_hex("inv.cdti.rc", r);
    if (r || !ti)
        return;
    nm[0] = "ADD"; nm[1] = "b"; nm[2] = "a";
    fil(ids, sizeof(ids), 0x66);
    lg_hex("inv.ids.rc", pDGI(ti, nm, 3, ids));
    lg_bytes("inv.ids", (BYTE *)ids, 12);
    nm[0] = "add"; nm[1] = "zz";
    fil(ids, sizeof(ids), 0x66);
    lg_hex("inv.ids3.rc", pDGI(ti, nm, 2, ids));
    lg_bytes("inv.ids3", (BYTE *)ids, 8);
    /* Beschreibung kopiert? Namen im Original danach ueberschreiben */
    md7[0].nm = "Weg";
    nm[0] = "Weg";
    fil(ids, sizeof(ids), 0x66);
    lg_hex("inv.ids2.rc", pDGI(ti, nm, 1, ids));
    lg_bytes("inv.ids2", (BYTE *)ids, 4);
    md7[0].nm = "Add";
    for (c = 0; c < 4; c++) {
        static const long mid[4] = { 1, 2, 3, 0 };
        UINT n = 0x5555, j;
        zap(bn, sizeof(bn));
        r = ((T_TGN)VTF(ti, 7))(ti, mid[c], bn, 4, &n);
        wsprintf(s, "inv.names%u.rc", c);
        lg_hex(s, r);
        wsprintf(s, "inv.names%u.n", c);
        lg_hex(s, n);
        for (j = 0; j < 4; j++)
            if (bn[j]) {
                wsprintf(s, "inv.names%u.%u", c, j);
                lg_str(s, bn[j]);
                pSFS(bn[j]);
            }
    }
    r = pCSD(0, &obj7, ti, &un);
    lg_hex("inv.csd.rc", r);
    if (r || !un)
        return;
    r = ((T_QI)VTF(un, 0))(un, iid_disp, &d);
    lg_hex("inv.qi.rc", r);
    lg_yes("inv.qi.anders", d != un);
    if (r || !d)
        return;
    c = 0x5555;
    lg_hex("inv.gtc.rc", ((T_GTC)VTF(d, 3))(d, &c));
    lg_num("inv.gtc", c);
    lg_hex("inv.gti.rc", ((T_GTI)VTF(d, 4))(d, 0, 0x0407, &t2));
    lg_yes("inv.gti.gleich", t2 == ti);
    if (t2)
        ((T_AR)VTF(t2, 2))(t2);
    t2 = (void FAR *)1;
    lg_hex("inv.gti1.rc", ((T_GTI)VTF(d, 4))(d, 1, 0x0407, &t2));
    lg_yes("inv.gti1.null", !t2);
    nm[0] = "Cat";
    lg_hex("inv.dids.rc", ((T_DIDS)VTF(d, 5))(d, iid_null, nm, 1, 0x0407, ids));
    lg_num("inv.dids", (WORD)ids[0]);
    /* Add(7, 5): rgvarg rueckwaerts */
    zap(av, sizeof(av));
    av[1].vt = 2; av[1].lo = 7;
    av[0].vt = 3; av[0].lo = 5;
    inv7("inv.add", d, 1, 1, 2, 0);
    av[1].vt = 8; av[1].lo = (DWORD)pSAS("12");
    av[0].vt = 2; av[0].lo = 3;
    inv7("inv.addstr", d, 1, 1, 2, 0);
    pVC(&av[1]);
    av[1].vt = 8; av[1].lo = (DWORD)pSAS("xyz");
    av[0].vt = 2; av[0].lo = 3;
    inv7("inv.addfalsch", d, 1, 1, 2, 0);
    pVC(&av[1]);
    av[0].vt = 2; av[0].lo = 3;
    inv7("inv.add1", d, 1, 1, 1, 0);
    av[1].vt = 2; av[1].lo = 7;
    av[0].vt = 3; av[0].lo = 5;
    inv7("inv.addget", d, 1, 2, 2, 0);
    inv7("inv.unbek", d, 99, 1, 2, 0);
    /* benannt: b = 5 (Index 1), a = 7 (Index 0) */
    av[0].vt = 3; av[0].lo = 5; nmd[0] = 1;
    av[1].vt = 2; av[1].lo = 7; nmd[1] = 0;
    inv7("inv.addnamen", d, 1, 1, 2, 2);
    /* Eigenschaft X: setzen (DISPID_PROPERTYPUT benannt), lesen */
    av[0].vt = 3; av[0].lo = 42; nmd[0] = -3;
    inv7("inv.putx", d, 2, 4, 1, 1);
    av[0].vt = 3; av[0].lo = 43;
    inv7("inv.putxohne", d, 2, 4, 1, 0);
    inv7("inv.getx", d, 2, 2, 0, 0);
    inv7("inv.getxm", d, 2, 3, 0, 0);
    /* Cat("ab", 5) */
    av[1].vt = 8; av[1].lo = (DWORD)pSAS("ab");
    av[0].vt = 3; av[0].lo = 5;
    inv7("inv.cat", d, 3, 1, 2, 0);
    pVC(&av[1]);
    /* Hi(2.5): double auf dem Stapel */
    av[0].vt = 5; av[0].lo = 0; av[0].hi = 0x40040000UL;
    inv7("inv.hi", d, 4, 1, 1, 0);
    av[0].vt = 2; av[0].lo = 3; av[0].hi = 0;
    inv7("inv.hii2", d, 4, 1, 1, 0);
    /* Var(VARIANT als Wert) */
    av[0].vt = 3; av[0].lo = 0x12340007UL;
    inv7("inv.var", d, 5, 1, 1, 0);
    /* Ref(long FAR *) */
    obj7.ref = 9;
    av[0].vt = 0x4003; av[0].lo = (DWORD)(long FAR *)&obj7.ref;
    inv7("inv.ref", d, 6, 1, 1, 0);
    lg_num("inv.ref.danach", (WORD)obj7.ref);
    av[0].vt = 3; av[0].lo = 9;
    inv7("inv.refwert", d, 6, 1, 1, 0);
    av[0].vt = 0x4002; av[0].lo = (DWORD)(long FAR *)&obj7.ref;
    inv7("inv.refi2", d, 6, 1, 1, 0);
    lg_num("inv.rel.d", (WORD)((T_AR)VTF(d, 2))(d));
    lg_num("inv.rel.un", (WORD)((T_AR)VTF(un, 2))(un));
    lg_num("inv.rel.ti", (WORD)((T_AR)VTF(ti, 2))(ti));
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    (void)hp; (void)show;
    lg_open(hi, "R_DISP");
    {   /* OLE2DISP holt Speicher beim Task-Allokator von COMPOBJ */
        HINSTANCE hc = LoadLibrary("COMPOBJ.DLL");
        T_COINIT pCI = hc >= 32 ? (T_COINIT)P(hc, "CoInitialize") : 0;
        lg_hex("coinit", pCI ? pCI(0) : 0xFFFFFFFFUL);
    }
    hd = LoadLibrary("OLE2DISP.DLL");
    hn = LoadLibrary("OLE2NLS.DLL");
    lg_yes("dlls", hd >= 32 && hn >= 32);
    if (hd < 32 || hn < 32) {
        lg_close();
        return 0;
    }
    pSAS = (T_SAS)P(hd, "SysAllocString");
    pSRAS = (T_SRAS)P(hd, "SysReAllocString");
    pSASL = (T_SASL)P(hd, "SysAllocStringLen");
    pSRASL = (T_SRASL)P(hd, "SysReAllocStringLen");
    pSFS = (T_SFS)P(hd, "SysFreeString");
    pSSL = (T_SSL)P(hd, "SysStringLen");
    pVI = (T_VI)P(hd, "VariantInit");
    pVC = (T_VC)P(hd, "VariantClear");
    pVCP = (T_VCP)P(hd, "VariantCopy");
    pVCPI = (T_VCP)P(hd, "VariantCopyInd");
    pVCT = (T_VCT)P(hd, "VariantChangeType");
    lg_yes("procs", pSAS && pSRAS && pSASL && pSRASL && pSFS && pSSL && pVI && pVC && pVCP
           && pVCPI && pVCT);
    if (pSAS && pSRAS && pSASL && pSRASL && pSFS && pSSL && pVI && pVC && pVCP && pVCPI && pVCT) {
        if (!*cmd || *cmd == '1') teil1();
        if (!*cmd || *cmd == '2') teil2();
        if (!*cmd || *cmd == '3') teil3();
        if (!*cmd || *cmd == '4') teil4();
        if (!*cmd || *cmd == '5') teil5();
        if (!*cmd || *cmd == '7') teil7();
    }
    if (!*cmd || *cmd == '6') teil6();
    lg_close();
    return 0;
}
