/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s/Windows 95, Stufe C1 (docs/WIN32S.md): OLEAUT32.DLL - BSTR,
 * VARIANT umwandeln, Datum, SAFEARRAY, Fehlerobjekte. Schreibt W32ATEST.LOG;
 * tests/win32/soll-a.txt ist dieselbe Datei aus Wine 9.0 (vergleich.py).
 */
#define INITGUID
#define NONAMELESSUNION
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <oleauto.h>

static HANDLE lf;
static void __cdecl val(const char *f, ...)
{
    char b[900];
    DWORD n;
    va_list a;
    va_start(a, f);
    wvsprintfA(b, f, a);
    va_end(a);
    lstrcatA(b, "\r\n");
    WriteFile(lf, b, lstrlenA(b), &n, 0);
}
static const char *W(const WCHAR *w)
{
    static char b[4][200];
    static int n;
    char *p = b[n = (n + 1) & 3];
    int i;
    if (!w)
        return "(null)";
    for (i = 0; w[i] && i < 199; i++)
        p[i] = w[i] < 256 ? (char)w[i] : '?';
    p[i] = 0;
    return p;
}
static BSTR B(const char *s)
{
    WCHAR w[200];
    int i = 0;
    do
        w[i] = (BYTE)s[i];
    while (s[i++]);
    return SysAllocString(w);
}
/* Wert als Text ohne Gleitkomma-Ausgabe: Bits */
static void show(const char *n, HRESULT r, VARIANT *v)
{
    DWORD *p = (DWORD *)&V_I4(v);
    if (FAILED(r)) {
        val("%s = %08X", n, r);
        return;
    }
    switch (V_VT(v)) {
    case VT_BSTR:
        val("%s = %08X [%s] %u", n, r, W(V_BSTR(v)), SysStringLen(V_BSTR(v)));
        break;
    case VT_R8: case VT_DATE: case VT_CY:
        val("%s = %08X %u %08X%08X", n, r, V_VT(v), p[1], p[0]);
        break;
    case VT_I2: case VT_BOOL: case VT_UI2:
        val("%s = %08X %u %d", n, r, V_VT(v), V_I2(v));
        break;
    case VT_UI1: case VT_I1:
        val("%s = %08X %u %d", n, r, V_VT(v), V_UI1(v));
        break;
    case VT_EMPTY: case VT_NULL:
        val("%s = %08X %u", n, r, V_VT(v));
        break;
    default:
        val("%s = %08X %u %08X", n, r, V_VT(v), p[0]);
    }
}
static const VARTYPE to[] = { VT_I2, VT_I4, VT_R4, VT_R8, VT_CY, VT_DATE, VT_BSTR, VT_BOOL, VT_UI1, VT_I1, VT_UI2,
                              VT_UI4, VT_NULL, VT_ERROR, VT_DISPATCH, VT_INT };
static void all(const char *n, VARIANT *s)
{
    char b[60];
    VARIANT d;
    int i;
    for (i = 0; i < sizeof(to) / sizeof(to[0]); i++) {
        VariantInit(&d);
        wsprintfA(b, "%s.%d", n, to[i]);
        show(b, VariantChangeTypeEx(&d, s, 0x409, 0, to[i]), &d);
        VariantClear(&d);
    }
}
static void strs(void)
{
    BSTR a = B("Hallo"), b;
    val("len = %u %u", SysStringLen(a), SysStringByteLen(a));
    val("null = %u", SysStringLen(0));
    b = SysAllocStringLen(a, 3);
    val("teil = [%s] %u", W(b), SysStringLen(b));
    val("re = %d [%s]", SysReAllocString(&b, a), W(b));
    val("relen = %d %u", SysReAllocStringLen(&b, a, 2), SysStringLen(b));
    SysFreeString(b);
    b = SysAllocStringByteLen("abc", 3);
    val("byte = %u %u", SysStringByteLen(b), SysStringLen(b));
    SysFreeString(b);
    SysFreeString(a);
    SysFreeString(0);
}
static void num(const char *s, VARTYPE t)
{
    VARIANT v, d;
    char b[80];
    V_VT(&v) = VT_BSTR;
    V_BSTR(&v) = B(s);
    VariantInit(&d);
    wsprintfA(b, "str.%d[%s]", t, s);
    show(b, VariantChangeTypeEx(&d, &v, 0x409, 0, t), &d);
    VariantClear(&v);
    VariantClear(&d);
}
static void r8(const char *n, double x, LCID lc)
{
    BSTR b = 0;
    HRESULT r = VarBstrFromR8(x, lc, LOCALE_NOUSEROVERRIDE, &b);
    val("r8s.%s = %08X [%s]", n, r, W(b));
    SysFreeString(b);
}
static void dat(const char *n, double x, DWORD fl)
{
    BSTR b = 0;
    SYSTEMTIME t;
    HRESULT r = VarBstrFromDate(x, 0x409, fl | LOCALE_NOUSEROVERRIDE, &b);
    val("dat.%s = %08X [%s]", n, r, W(b));
    SysFreeString(b);
    ZeroMemory(&t, sizeof(t));
    r = VariantTimeToSystemTime(x, &t);
    val("dat.%s.st = %d %u-%u-%u (%u) %u:%u:%u", n, r, t.wYear, t.wMonth, t.wDay, t.wDayOfWeek, t.wHour, t.wMinute, t.wSecond);
}
static void dstr(const char *s, LCID lc)
{
    double d = 0;
    BSTR b = B(s);
    HRESULT r = VarDateFromStr(b, lc, LOCALE_NOUSEROVERRIDE, &d);
    val("dstr.%x[%s] = %08X %08X%08X", lc, s, r, ((DWORD *)&d)[1], ((DWORD *)&d)[0]);
    SysFreeString(b);
}
static void vars(void)
{
    VARIANT v, d, e;
    long l;
    short k;
    double x;
    BSTR b;
    CY c;
    unsigned char u;
    WORD dd, dt;
    SYSTEMTIME t;
    HRESULT r;
    VariantInit(&v);
    V_I4(&v) = 0;
    all("leer", &v);
    V_VT(&v) = VT_NULL;
    all("null", &v);
    V_VT(&v) = VT_I4;
    V_I4(&v) = 1234;
    all("i4", &v);
    V_I4(&v) = -70000;
    all("i4n", &v);
    V_VT(&v) = VT_BOOL;
    V_BOOL(&v) = -1;
    all("bool", &v);
    V_VT(&v) = VT_R8;
    V_R8(&v) = 2.5;
    all("r8", &v);
    V_R8(&v) = -3.5;
    all("r8n", &v);
    V_R8(&v) = 1e20;
    all("r8g", &v);
    V_VT(&v) = VT_R4;
    V_R4(&v) = 0.1f;
    all("r4", &v);
    V_VT(&v) = VT_CY;
    V_CY(&v).int64 = 1234567;
    all("cy", &v);
    V_CY(&v).int64 = -5000;
    all("cyn", &v);
    V_VT(&v) = VT_DATE;
    V_DATE(&v) = 35000.75;
    all("date", &v);
    V_VT(&v) = VT_ERROR;
    V_ERROR(&v) = 5;
    all("err", &v);
    V_VT(&v) = VT_BSTR;
    V_BSTR(&v) = B(" 42.5 ");
    all("str", &v);
    VariantClear(&v);
    /* ueber Zeiger */
    l = 77;
    V_VT(&v) = VT_I4 | VT_BYREF;
    V_I4REF(&v) = &l;
    all("ref", &v);
    VariantInit(&d);
    show("ind", VariantCopyInd(&d, &v), &d);
    V_VT(&e) = VT_VARIANT | VT_BYREF;
    V_VARIANTREF(&e) = &v;
    show("ind.var", VariantCopyInd(&d, &e), &d);
    b = B("Ref");
    V_VT(&v) = VT_BSTR | VT_BYREF;
    V_BSTRREF(&v) = &b;
    show("ind.str", VariantCopyInd(&d, &v), &d);
    val("ind.eigen = %d", V_BSTR(&d) != b);
    VariantClear(&d);
    SysFreeString(b);
    V_VT(&v) = 99;
    val("art = %08X", VariantClear(&v));
    V_VT(&v) = 99;
    val("art.copy = %08X", VariantCopy(&d, &v));
    num("12", VT_I4); num("-12", VT_I4); num("12-", VT_I4); num("(12)", VT_I4); num("1,234", VT_I4);
    num("$5.50", VT_CY); num("1e3", VT_R8); num("1.5E-2", VT_R8); num("&H1F", VT_I4); num("", VT_I4);
    num("abc", VT_I4); num("1.2.3", VT_R8); num("99999999999", VT_I4); num("300", VT_UI1); num("2.5", VT_I2);
    num("3.5", VT_I2); num("0.1", VT_R4); num("True", VT_BOOL); num("false", VT_BOOL); num("0", VT_BOOL);
    num("ja", VT_BOOL); num("-1", VT_BOOL); num("+7", VT_I2); num("- 7", VT_I2); num("7 7", VT_I2);
    r8("null", 0, 0x409); r8("1", 1, 0x409); r8("halb", 0.5, 0x409); r8("drittel", 1.0 / 3, 0x409);
    r8("gross", 123456789012345.0, 0x409); r8("g15", 1234567890123456.0, 0x409); r8("e", 1.5e100, 0x409);
    r8("klein", 0.00001234, 0x409); r8("neg", -2.25, 0x409); r8("de", 1234.5, 0x407);
    dat("0", 0, 0); dat("1", 1, 0); dat("halb", 0.5, 0); dat("35000", 35000.75, 0); dat("neg", -1.25, 0);
    dat("1900", 60, 0); dat("1900b", 61, 0); dat("2000", 36585.999, 0); dat("nurzeit", 35000.75, VAR_TIMEVALUEONLY);
    dat("nurtag", 35000.75, VAR_DATEVALUEONLY); dat("max", 2958465.5, 0); dat("zu", 2958466.0, 0);
    dat("min", -657434.0, 0); dat("runden", 35000.99999, 0); dat("sek", 35000.123456, 0);
    dstr("12/30/1995", 0x409); dstr("30.12.1995", 0x407); dstr("12:34", 0x409); dstr("1/2/96 3:04:05 PM", 0x409);
    dstr("5 March 1996", 0x409); dstr("March 5, 1996", 0x409); dstr("1996-03-05", 0x409); dstr("1.2.1996 13:00", 0x407);
    dstr("31.2.1996", 0x407); dstr("Unsinn", 0x409); dstr("5. Dezember 1995", 0x407); dstr("12:00 AM", 0x409);
    dstr("25:00", 0x409); dstr("2/29/1996", 0x409); dstr("2/29/1995", 0x409);
    val("i2i4 = %08X", VarI2FromI4(40000, &k));
    r = VarI2FromR8(-0.5, &k);
    val("i2r8 = %08X %d", r, k);
    r = VarI4FromR8(2147483647.4, &l);
    val("i4r8 = %08X %ld", r, l);
    val("i4r8.zu = %08X", VarI4FromR8(2147483648.0, &l));
    r = VarUI1FromR4(1.5f, &u);
    val("ui1r4 = %08X %d", r, u);
    r = VarCyFromR8(1.00005, &c);
    val("cyr8 = %08X %ld", r, c.Lo);
    r = VarR8FromCy(c, &x);
    val("r8cy = %08X %08X%08X", r, ((DWORD *)&x)[1], ((DWORD *)&x)[0]);
    b = 0;
    r = VarBstrFromBool(-1, 0x409, 0, &b);
    val("boolstr = %08X [%s]", r, W(b));
    SysFreeString(b);
    c.int64 = -1234567890123;
    r = VarBstrFromCy(c, 0x409, LOCALE_NOUSEROVERRIDE, &b);
    val("cystr = %08X [%s]", r, W(b));
    SysFreeString(b);
    val("dos = %d", DosDateTimeToVariantTime(0x2085, 0x6A1F, &x));
    val("dos.wert = %08X%08X", ((DWORD *)&x)[1], ((DWORD *)&x)[0]);
    val("dos.zur = %d", VariantTimeToDosDateTime(x, &dd, &dt));
    val("dos.zur.wert = %04X %04X", dd, dt);
    ZeroMemory(&t, sizeof(t));
    t.wYear = 1996; t.wMonth = 2; t.wDay = 29; t.wHour = 6;
    val("st = %d", SystemTimeToVariantTime(&t, &x));
    val("st.wert = %08X%08X", ((DWORD *)&x)[1], ((DWORD *)&x)[0]);
    t.wMonth = 13;
    val("st.falsch = %d", SystemTimeToVariantTime(&t, &x));
}
static void arrays(void)
{
    SAFEARRAYBOUND b[2];
    SAFEARRAY *a, *c;
    long ix[2], l, m;
    void *p;
    BSTR s;
    VARIANT v, w;
    HRESULT r;
    b[0].cElements = 3; b[0].lLbound = 1;
    b[1].cElements = 4; b[1].lLbound = -1;
    a = SafeArrayCreate(VT_I4, 2, b);
    val("feld = %d %u %u", a != 0, SafeArrayGetDim(a), SafeArrayGetElemsize(a));
    SafeArrayGetLBound(a, 1, &l);
    SafeArrayGetUBound(a, 1, &m);
    val("feld.1 = %ld %ld", l, m);
    SafeArrayGetLBound(a, 2, &l);
    SafeArrayGetUBound(a, 2, &m);
    val("feld.2 = %ld %ld", l, m);
    val("feld.3 = %08X", SafeArrayGetUBound(a, 3, &m));
    val("feld.roh = %lu %ld", a->rgsabound[0].cElements, a->rgsabound[0].lLbound);
    for (ix[0] = 1; ix[0] <= 3; ix[0]++)
        for (ix[1] = -1; ix[1] <= 2; ix[1]++) {
            l = ix[0] * 100 + ix[1];
            r = SafeArrayPutElement(a, ix, &l);
        }
    val("feld.put = %08X", r);
    r = SafeArrayAccessData(a, &p);
    val("feld.daten = %08X %ld %ld %ld %ld", r, ((long *)p)[0], ((long *)p)[1], ((long *)p)[3], ((long *)p)[11]);
    val("feld.gesperrt = %08X", SafeArrayDestroy(a));
    val("feld.redim.sperre = %08X", SafeArrayRedim(a, &b[1]));
    SafeArrayUnaccessData(a);
    val("feld.frei = %08X", SafeArrayUnlock(a));
    ix[0] = 4; ix[1] = 0;
    val("feld.aussen = %08X", SafeArrayGetElement(a, ix, &l));
    ix[0] = 2; ix[1] = 1;
    r = SafeArrayGetElement(a, ix, &l);
    val("feld.get = %08X %ld", r, l);
    b[1].cElements = 6;
    val("feld.redim = %08X", SafeArrayRedim(a, &b[1]));
    ix[1] = 4;
    l = -1;
    r = SafeArrayGetElement(a, ix, &l);
    val("feld.neu = %08X %ld", r, l);
    r = SafeArrayCopy(a, &c);
    ix[1] = 1;
    SafeArrayGetElement(c, ix, &l);
    val("feld.kopie = %08X %ld", r, l);
    val("feld.weg = %08X %08X", SafeArrayDestroy(a), SafeArrayDestroy(c));
    /* Texte: Kopien */
    a = SafeArrayCreate(VT_BSTR, 1, b);
    s = B("eins");
    ix[0] = 1;
    val("text.put = %08X", SafeArrayPutElement(a, ix, s));
    SysFreeString(s);
    r = SafeArrayGetElement(a, ix, &s);
    val("text.get = %08X [%s]", r, W(s));
    SysFreeString(s);
    ix[0] = 2;
    r = SafeArrayGetElement(a, ix, &s);
    val("text.leer = %08X [%s]", r, W(s));
    val("text.art = %04X", a->fFeatures & 0xF00);
    V_VT(&v) = VT_ARRAY | VT_BSTR;
    V_ARRAY(&v) = a;
    VariantInit(&w);
    val("var.copy = %08X", VariantCopy(&w, &v));
    val("var.eigen = %d %04X", V_ARRAY(&w) != a, V_VT(&w));
    val("var.typ = %08X", VariantChangeType(&w, &w, 0, VT_I4));
    val("var.weg = %08X %08X", VariantClear(&w), VariantClear(&v));
    a = SafeArrayCreate(VT_VARIANT, 1, b);
    V_VT(&v) = VT_BSTR;
    V_BSTR(&v) = B("Variante");
    ix[0] = 3;
    val("va.put = %08X", SafeArrayPutElement(a, ix, &v));
    VariantClear(&v);
    show("va.get", SafeArrayGetElement(a, ix, &v), &v);
    VariantClear(&v);
    val("va.weg = %08X", SafeArrayDestroy(a));
    val("feld.falsch = %d", SafeArrayCreate(VT_EMPTY, 1, b) != 0);
}
static void rest(void)
{
    ICreateErrorInfo *c;
    IErrorInfo *e, *f;
    BSTR s;
    DISPPARAMS p;
    VARIANT a[2], o;
    UINT bad = 99;
    HRESULT r;
    val("fehler.leer = %08X", GetErrorInfo(0, &e));
    val("fehler.neu = %08X", CreateErrorInfo(&c));
    s = B("Quelle");
    ICreateErrorInfo_SetSource(c, s);
    SysFreeString(s);
    ICreateErrorInfo_SetHelpContext(c, 12);
    val("fehler.qi = %08X", ICreateErrorInfo_QueryInterface(c, &IID_IErrorInfo, (void **)&e));
    val("fehler.set = %08X", SetErrorInfo(0, e));
    IErrorInfo_Release(e);
    ICreateErrorInfo_Release(c);
    val("fehler.get = %08X", GetErrorInfo(0, &f));
    IErrorInfo_GetSource(f, &s);
    val("fehler.quelle = [%s]", W(s));
    SysFreeString(s);
    val("fehler.weg = %lu", IErrorInfo_Release(f));
    val("fehler.leer2 = %08X", GetErrorInfo(0, &e));
    V_VT(&a[0]) = VT_I4;
    V_I4(&a[0]) = 5;
    V_VT(&a[1]) = VT_BSTR;
    V_BSTR(&a[1]) = B("xy");
    p.rgvarg = a;
    p.rgdispidNamedArgs = 0;
    p.cArgs = 2;
    p.cNamedArgs = 0;
    VariantInit(&o);
    show("param.1", DispGetParam(&p, 1, VT_I2, &o, &bad), &o);
    r = DispGetParam(&p, 0, VT_I2, &o, &bad);
    val("param.0 = %08X %u", r, bad);
    val("param.2 = %08X", DispGetParam(&p, 2, VT_I2, &o, &bad));
    VariantClear(&a[1]);
}
int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int sh)
{
    (void)hi; (void)hp; (void)cmd; (void)sh;
    lf = CreateFileA("W32ATEST.LOG", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    strs();
    vars();
    arrays();
    rest();
    val("ende = 1");
    CloseHandle(lf);
    return 0;
}
