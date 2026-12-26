/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VERSION.DLL fuer Win32s auf AT-DOS 6.8 (docs/WIN32S.md "Stand WSOCK32"):
 * Versionsdaten aus PE- und NE-Dateien, eigener Code nach den
 * veroeffentlichten Dateiformaten. Gelesen wird die Datei, geladen nichts.
 *
 * GetFileVersionInfoA legt immer die 16-Bit-Fassung ab (Schluessel und Texte
 * ANSI); die aus PE-Dateien (Unicode) wird dabei umgesetzt und nur kuerzer.
 * VerQueryValueA kommt so ohne eigenen Speicher fuer Texte aus.
 */
#define STRICT 1
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winnt.h>
#include <winnls.h>
#include <winerror.h>

#define OL
typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;
#define PAD(n) (((n) + 3) & ~3UL)

struct res { HANDLE f; u32 off, len; BOOL pe; };

static void zero(void *d, u32 n) { while (n--) ((u8 *)d)[n] = 0; }
static BOOL rd(HANDLE f, u32 off, void *p, u32 n)
{
    DWORD k;
    return SetFilePointer(f, off, 0, FILE_BEGIN) == off && ReadFile(f, p, n, &k, 0) && k == n;
}
/* PE: Verzeichnis der Ressourcen, Typ 16, darunter jeweils der erste */
static BOOL pe_ver(struct res *r, u32 pe)
{
    IMAGE_NT_HEADERS nt;
    IMAGE_SECTION_HEADER s;
    IMAGE_RESOURCE_DIRECTORY d;
    IMAGE_RESOURCE_DIRECTORY_ENTRY e;
    IMAGE_RESOURCE_DATA_ENTRY x;
    u32 va, base = 0, at = 0, i, lev;
    if (!rd(r->f, pe, &nt, sizeof(nt)))
        return FALSE;
    va = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE].VirtualAddress;
    pe += 24 + nt.FileHeader.SizeOfOptionalHeader;
    for (i = 0; i < nt.FileHeader.NumberOfSections; i++, pe += sizeof(s)) {
        if (!rd(r->f, pe, &s, sizeof(s)))
            return FALSE;
        if (va >= s.VirtualAddress && va < s.VirtualAddress + s.SizeOfRawData)
            break;
    }
    if (!va || i == nt.FileHeader.NumberOfSections)
        return FALSE;
    base = s.PointerToRawData + (va - s.VirtualAddress);
    for (lev = 0; lev < 3; lev++) {
        u32 n;
        if (!rd(r->f, base + at, &d, sizeof(d)))
            return FALSE;
        n = d.NumberOfNamedEntries + d.NumberOfIdEntries;
        at += sizeof(d);
        for (i = 0; i < n; i++, at += sizeof(e)) {
            if (!rd(r->f, base + at, &e, sizeof(e)))
                return FALSE;
            if (lev || *(u32 *)&e == 16)        /* RT_VERSION             */
                break;
        }
        if (i == n)
            return FALSE;
        at = ((u32 *)&e)[1];
        if (!(at & 0x80000000UL))
            break;
        at &= 0x7FFFFFFFUL;
    }
    if (lev > 2 || !rd(r->f, base + at, &x, sizeof(x)))
        return FALSE;
    r->off = s.PointerToRawData + (x.OffsetToData - s.VirtualAddress);
    r->len = x.Size;
    r->pe = TRUE;
    return TRUE;
}
/* NE: Tabelle der Ressourcen, Typ 8010h */
static BOOL ne_ver(struct res *r, u32 ne)
{
    u16 v, sh, t[4], e[6];
    u32 at;
    if (!rd(r->f, ne + 0x24, &v, 2))
        return FALSE;
    at = ne + v;
    if (!rd(r->f, at, &sh, 2) || sh > 15)
        return FALSE;
    for (at += 2; rd(r->f, at, t, 2) && t[0]; at += 8 + 12UL * t[1]) {
        if (!rd(r->f, at, t, 8))
            return FALSE;
        if (t[0] == 0x8010 && t[1]) {
            if (!rd(r->f, at + 8, e, 12))
                return FALSE;
            r->off = (u32)e[0] << sh;
            r->len = (u32)e[1] << sh;
            r->pe = FALSE;
            return TRUE;
        }
    }
    return FALSE;
}
static BOOL find(const char *name, struct res *r)
{
    char path[MAX_PATH], *fp;
    u32 lfa, sig = 0;
    u16 mz;
    BOOL ok = FALSE;
    if (!name || !SearchPathA(0, name, 0, sizeof(path), path, &fp)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    r->f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (r->f == INVALID_HANDLE_VALUE)
        return FALSE;
    if (rd(r->f, 0, &mz, 2) && mz == 0x5A4D && rd(r->f, 60, &lfa, 4) && rd(r->f, lfa, &sig, 4))
        ok = sig == 0x4550 ? pe_ver(r, lfa) : (u16)sig == 0x454E ? ne_ver(r, lfa) : FALSE;
    if (!ok || r->len < 8 || r->len > 0xFFF0) {
        CloseHandle(r->f);
        SetLastError(ERROR_RESOURCE_DATA_NOT_FOUND);
        return FALSE;
    }
    return TRUE;
}
OL DWORD WINAPI GetFileVersionInfoSizeA(LPCSTR name, LPDWORD h)
{
    struct res r;
    if (h)
        *h = 0;
    if (!find(name, &r))
        return 0;
    CloseHandle(r.f);
    return PAD(r.len);
}

/* Block Unicode: Laenge, Laenge des Werts, Art (1 = Text, Laenge in Zeichen),
   Schluessel; Wert und Kinder auf 4 Byte. ANSI ebenso ohne die Art, die
   Laenge des Werts in Byte samt 0. -> Laenge in d */
static u32 conv(u8 *d, const u8 *s, u32 max)
{
    u32 len = *(const u16 *)s, vl = ((const u16 *)s)[1], txt = ((const u16 *)s)[2], i = 6, o = 4, st;
    if (len > max)
        len = max;
    for (; i + 1 < len; i += 2) {
        d[o] = s[i];
        if (!d[o++])
            break;
    }
    i = PAD(i + 2);
    while (o & 3)
        d[o++] = 0;
    st = o;
    if (txt) {
        u32 n = i + vl * 2 > len ? (i < len ? (len - i) / 2 : 0) : vl;
        if (n) {
            o += WideCharToMultiByte(CP_ACP, 0, (LPCWSTR)(s + i), n, (LPSTR)(d + o), n, 0, 0);
            if (d[o - 1])
                d[o++] = 0;
        }
        i += n * 2;
    } else
        for (; vl && i < len; vl--)
            d[o++] = s[i++];
    ((u16 *)d)[1] = (u16)(o - st);
    for (i = PAD(i); i + 6 < len && *(const u16 *)(s + i); i = PAD(i + *(const u16 *)(s + i))) {
        while (o & 3)
            d[o++] = 0;
        o += conv(d + o, s + i, len - i);
    }
    *(u16 *)d = (u16)o;
    return o;
}
OL BOOL WINAPI GetFileVersionInfoA(LPCSTR name, DWORD h, DWORD n, LPVOID p)
{
    struct res r;
    u8 *a = 0, *b = 0;
    u32 k, i;
    BOOL ok = FALSE;
    (void)h;
    if (!p || !n) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!find(name, &r))
        return FALSE;
    a = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, r.len + 8);
    b = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, r.len + 8);
    if (a && b && rd(r.f, r.off, a, r.len)) {
        k = r.len;
        if (r.pe)
            k = conv(b, a, r.len);
        else
            for (i = 0; i < k; i++)
                b[i] = a[i];
        zero(p, n);
        for (i = 0; i < k && i < n; i++)
            ((u8 *)p)[i] = b[i];
        if (k > n && n > 2)
            *(u16 *)p = (u16)n;
        ok = TRUE;
    }
    HeapFree(GetProcessHeap(), 0, a);
    HeapFree(GetProcessHeap(), 0, b);
    CloseHandle(r.f);
    return ok;
}
static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
OL BOOL WINAPI VerQueryValueA(const VOID *blk, LPSTR sub, LPVOID *pv, PUINT pn)
{
    const u8 *b = blk;
    u32 o, end, v;
    if (pv)
        *pv = 0;
    if (pn)
        *pn = 0;
    if (!b || !*(const u16 *)b)
        return FALSE;
    if (!sub)
        sub = "";
    for (;;) {
        const char *k;
        end = *(const u16 *)b;
        for (v = 4; v < end && b[v]; v++)
            ;
        v = PAD(v + 1);
        while (*sub == '\\')
            sub++;
        if (!*sub) {
            if (pv)
                *pv = (LPVOID)(b + v);
            if (pn)
                *pn = ((const u16 *)b)[1];
            return TRUE;
        }
        for (o = PAD(v + ((const u16 *)b)[1]); o + 4 < end && *(const u16 *)(b + o); o = PAD(o + *(const u16 *)(b + o))) {
            const char *s = sub;
            for (k = (const char *)b + o + 4; *k && low(*k) == low(*s); k++, s++)
                ;
            if (!*k && (!*s || *s == '\\')) {
                sub = (LPSTR)s;
                break;
            }
        }
        if (o + 4 >= end || !*(const u16 *)(b + o)) {
            SetLastError(ERROR_RESOURCE_TYPE_NOT_FOUND);
            return FALSE;
        }
        b += o;
    }
}
OL DWORD WINAPI VerLanguageNameA(DWORD lang, LPSTR b, DWORD n)
{
    return GetLocaleInfoA(lang & 0xFFFF, LOCALE_SLANGUAGE, b, n) ? lstrlenA(b) : 0;
}

/* Datei einrichten: neuere bleiben stehen (VIF_SRCOLD), ausser mit
   VIFF_FORCEINSTALL. Eine alte unter gleichem Namen in cur wird geloescht,
   wenn sie woanders liegt und VIFF_DONTDELETEOLD fehlt */
static void join(char *o, const char *d, const char *f)
{
    int n = 0;
    if (d) {
        lstrcpynA(o, d, MAX_PATH);
        n = lstrlenA(o);
        if (n && o[n - 1] != '\\' && o[n - 1] != ':')
            o[n++] = '\\';
    }
    lstrcpynA(o + n, f, MAX_PATH - n);
}
static BOOL fvers(const char *f, u32 *v)
{
    static u8 b[4096];
    void *p;
    UINT n;
    DWORD h, k = GetFileVersionInfoSizeA(f, &h);
    if (!k || k > sizeof(b) || !GetFileVersionInfoA(f, 0, k, b) || !VerQueryValueA(b, "\\", &p, &n))
        return FALSE;
    v[0] = ((u32 *)p)[2];               /* dwFileVersionMS, LS            */
    v[1] = ((u32 *)p)[3];
    return TRUE;
}
OL DWORD WINAPI VerInstallFileA(UINT fl, LPSTR src, LPSTR dst, LPSTR sdir, LPSTR ddir, LPSTR cdir, LPSTR tmp, PUINT nt)
{
    char s[MAX_PATH], d[MAX_PATH], c[MAX_PATH];
    u32 a[2], b[2];
    (void)tmp;
    if (nt)
        *nt = 0;
    join(s, sdir, src);
    join(d, ddir, dst);
    if (GetFileAttributesA(s) == 0xFFFFFFFFUL)
        return 0x10000L;                /* VIF_CANNOTREADSRC              */
    if (!(fl & 1) && fvers(d, b) && (!fvers(s, a) || a[0] < b[0] || a[0] == b[0] && a[1] < b[1]))
        return 4 | 1;                   /* VIF_SRCOLD | VIF_TEMPFILE      */
    if (GetFileAttributesA(d) != 0xFFFFFFFFUL && GetFileAttributesA(d) & FILE_ATTRIBUTE_READONLY)
        return 0x40;                    /* VIF_WRITEPROT                  */
    if (!CopyFileA(s, d, FALSE))
        return GetLastError() == ERROR_SHARING_VIOLATION ? 0x80 : 0x800;        /* INUSE, CANNOTCREATE */
    if (!(fl & 2) && cdir && *cdir && ddir && lstrcmpiA(cdir, ddir)) {
        join(c, cdir, dst);
        if (GetFileAttributesA(c) != 0xFFFFFFFFUL && !DeleteFileA(c))
            return 0x1000;              /* VIF_CANNOTDELETECUR            */
    }
    return 0;
}

BOOL WINAPI VeMain(HINSTANCE h, DWORD why, void *res)
{
    (void)res;
    if (why == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(h);
    return TRUE;
}
