/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * W32GDI.DLL: SHELL32 fuer Programme fuer Windows 95 (docs/WIN32S.md "Stand
 * C1"): Namensraum Desktop -> Arbeitsplatz -> Laufwerke -> Dateien als
 * IShellFolder und die Bilderliste des Systems (SHGetFileInfo). WinZip und
 * andere fuellen damit ihre Ordnerbaeume. Eigener Code.
 *
 * ITEMIDLIST: Folge von Eintraegen { u16 Laenge; u8 Art; Name, 0 }, am Ende
 * die Laenge 0. Arten: 'C' Arbeitsplatz, 'D' Laufwerk "C:\", 'F' Datei oder
 * Verzeichnis. Pfade setzt SHGetPathFromIDList in KERNEL32.DLL zusammen
 * (win32/k32lz.c), dort baut id_of auch welche. Speicher: Prozesshalde wie
 * SHGetMalloc.
 */
#include "w32gdi.h"
#include <shellapi.h>
#define NOTIMPL 0x80004001UL
#define NOIFACE 0x80004002UL
#define FAILED_ 0x80004005UL
#define BADARG  0x80070057UL
#define NOMEM   0x8007000EUL

BOOL WINAPI SHGetPathFromIDListA(const void *id, LPSTR p);

BOOL de(void) { return (GetUserDefaultLangID() & 0x3FF) == LANG_GERMAN; }
u32 idlen(const ID *p)           /* ohne die 0 am Ende             */
{
    u32 n = 0;
    if (p)
        for (; p->cb; p = NX(p))
            n += p->cb;
    return n;
}
ID *idcat(const ID *a, const ID *b, u32 nb)
{
    u32 na = idlen(a);
    u8 *o = HeapAlloc(GetProcessHeap(), 0, na + nb + 2);
    if (o) {
        cpymem(o, a, na);
        cpymem(o + na, b, nb);
        *(u16 *)(o + na + nb) = 0;
    }
    return (ID *)o;
}
static ID *idneu(u8 art, const char *n)
{
    u32 k = lstrlenA(n) + 4;
    ID *p = HeapAlloc(GetProcessHeap(), 0, k + 2);
    if (p) {
        p->cb = (u16)k;
        p->art = art;
        lstrcpyA(p->name, n);
        NX(p)->cb = 0;
    }
    return p;
}
const ID *letzter(const ID *p)
{
    if (!p->cb)
        return p;
    while (NX(p)->cb)
        p = NX(p);
    return p;
}

/* ---- Bilder ---------------------------------------------------------------------- */
enum { B_DATEI, B_ORDNER, B_OFFEN, B_DISK, B_PLATTE, B_CD, B_NETZ, B_RECHNER, B_DESKTOP, B_PROG, B_N };
/* 16 x 16 Punkte: . durchsichtig, sonst die Farbe aus der Tabelle unten  */
static const char *const bild[B_N] = {
    "..kkkkkkkkk.......kwwwwwwwkk......kwwwwwwwkwk.....kwwwwwwwkkkk....kwwwwwwwwwwk....kwggggggggwk.."
    "..kwwwwwwwwwwk....kwggggggggwk....kwwwwwwwwwwk....kwggggggggwk....kwwwwwwwwwwk....kwgggggwwwwk.."
    "..kwwwwwwwwwwk....kwwwwwwwwwwk....kkkkkkkkkkkk..................",
    "..................ggggg..........gyyyyyg........gyyyyyyyggggggg.gwwwwwwwwwwwwwgkgwyyyyyyyyyyyygk"
    "gwyyyyyyyyyyyygkgwyyyyyyyyyyyygkgwyyyyyyyyyyyygkgwyyyyyyyyyyyygkgwyyyyyyyyyyyygkgwyyyyyyyyyyyygk"
    "gggggggggggggggk.kkkkkkkkkkkkkkk................................",
    "...................ggggg.........gyyyyyg........gyyyyyyyggggg...gwyyyyyyyyyyygk.gwyyyyyyyyyyygk."
    "gwyggggggggggggggwgwwwwwwwwwwwwggwgyyyyyyyyyyygkggyyyyyyyyyyygk.ggyyyyyyyyyyygk.gyyyyyyyyyyygk.."
    "gggggggggggggk...kkkkkkkkkkkkk..................................",
    "..................kkkkkkkkkkkk....kbkwwwwwwkbk....kbkwggggwkbk....kbkwwwwwwkbk....kbkwggggwkbk.."
    "..kbkwwwwwwkbk....kbbkkkkkkbbk....kbbbbbbbbbbk....kbbkkkkkkbbk....kbbkllbllkbk....kbbkllbllkbk.."
    "..kbbkllbllkbk.....kkkkkkkkkkk..................................",
    "................................................................................kkkkkkkkkkkkkkkk"
    "klllllllllllllgkklllllllllllllgkklggggggggggglgkklllllllllllGlgkklllllllllllllgkkggggggggggggggk"
    "kkkkkkkkkkkkkkkk................................................",
    ".....kkkkkk........kkllwwllkk.....kllllwwllllk...kllllllwlllllk..klllllllllcclk.kwwlllkkklcccclk"
    "kwwwlkgggklcclllkwwllkg.gkllllwwklllllkgggklwwwwkllllllkkkllwwwk.klcclllllllwlk..kccllllwllllk.."
    "..klllllwwlllk....kkllllwwkk........kkkkkk......................",
    "................................................kkkkkkkkkkkkkkkkklllllllllllllgkklggggggggggglgk"
    "klllllllllllGlgkkggggggggggggggkkkkkkkkkkkkkkkkk.......kk..............kk.......GGGGGGGkkGGGGGGG"
    "kkkkkkkkkkkkkkkk................................................",
    ".kkkkkkkkkkkkk...kllllllllllllk..klkkkkkkkkkklk..klkccccccccklk..klkccccccccklk..klkccccccccklk."
    ".klkccccccccklk..klkccccccccklk..klkkkkkkkkkklk..kllllllllGGllk..kkkkkkkkkkkkkk....kllllllllk..."
    "kkkkkkkkkkkkkkkkklllllllllllllgkkllkkkkkkllllllkkkkkkkkkkkkkkkkk",
    "................kkkkkkkkkkkkkkkkkttttttttttttttkkttttttttttttttkktwwwttttttttttkktwbwttttttttttk"
    "ktwwwttttttttttkkttttttttttttttkktyyyttttttttttkktyyyttttttttttkkttttttttttttttkkllllllllllllllk"
    "kkkkkkkkkkkkkkkk................................................",
    "................kkkkkkkkkkkkkkkkkbbbbbbbbbbblblkkkkkkkkkkkkkkkkkkwwwwwwwwwwwwwwkkwwwwwwwwwwwwwwk"
    "kwwwwwwwwwwwwwwkkwwwwwwwwwwwwwwkkwwwwwwwwwwwwwwkkwwwwwwwwwwwwwwkkwwwwwwwwwwwwwwkkwwwwwwwwwwwwwwk"
    "kkkkkkkkkkkkkkkk................................................"
};
static HMODULE cc;
static HANDLE il[2];                    /* 0 = 32 x 32, 1 = 16 x 16       */
static HANDLE (WINAPI *il_create)(int, int, UINT, int, int);
static int (WINAPI *il_mask)(HANDLE, HBITMAP, COLORREF);
static int (WINAPI *il_icon)(HANDLE, int, HICON);
static HICON (WINAPI *il_get)(HANDLE, int, UINT);
static struct sym { struct sym *next; int idx; char path[1]; } *syms;   /* Programme und Endungen */

static BOOL bilder(void)
{
    static const char f[] = "kwgGlybct";
    static const COLORREF v[] = { 0, 0xFFFFFF, 0x808080, 0x00FF00, 0xC0C0C0, 0x00FFFF, 0x800000, 0xFFFF00, 0x808000 };
    HDC s, dc;
    int g, i, x, k;
    if (il[0])
        return TRUE;
    if (!cc && !(cc = LoadLibraryA("COMCTL32.DLL")))
        return FALSE;
    *(FARPROC *)&il_create = GetProcAddress(cc, "ImageList_Create");
    *(FARPROC *)&il_mask = GetProcAddress(cc, "ImageList_AddMasked");
    *(FARPROC *)&il_icon = GetProcAddress(cc, "ImageList_ReplaceIcon");
    *(FARPROC *)&il_get = GetProcAddress(cc, "ImageList_GetIcon");
    if (!il_create || !il_mask || !il_icon || !il_get)
        return FALSE;
    s = GetDC(0);
    dc = CreateCompatibleDC(s);
    for (g = 0; g < 2; g++) {
        int z = g ? 1 : 2;
        HBITMAP b = CreateCompatibleBitmap(s, 16 * z * B_N, 16 * z), o = SelectObject(dc, b);
        HBRUSH leer = CreateSolidBrush(0xFF00FF);
        RECT r;
        SetRect(&r, 0, 0, 16 * z * B_N, 16 * z);
        FillRect(dc, &r, leer);
        DeleteObject(leer);
        for (i = 0; i < B_N; i++)
            for (x = 0; x < 256 && bild[i][x]; x++) {
                for (k = 0; f[k] && f[k] != bild[i][x]; k++)
                    ;
                if (!f[k])
                    continue;
                SetRect(&r, (i * 16 + (x & 15)) * z, (x >> 4) * z, 0, 0);
                if (g)
                    SetPixel(dc, r.left, r.top, v[k]);
                else {
                    SetBkColor(dc, v[k]);
                    r.right = r.left + 2;
                    r.bottom = r.top + 2;
                    ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &r, 0, 0, 0);
                }
            }
        SelectObject(dc, o);
        il[g] = il_create(16 * z, 16 * z, 5, B_N, 8);          /* ILC_COLOR4 | ILC_MASK          */
        il_mask(il[g], b, 0xFF00FF);
        DeleteObject(b);
    }
    DeleteDC(dc);
    ReleaseDC(0, s);
    return il[0] != 0;
}
static BOOL endung(const char *p, const char *e)
{
    int n = lstrlenA(p);
    return n > 4 && !lstrcmpiA(p + n - 4, e);
}
static int nummer(const char *p, u32 at, BOOL offen)
{
    struct sym *s;
    HICON ic;
    const char *key;
    char b[MAX_PATH];
    int std;
    if (p[0] && p[1] == ':' && (!p[2] || (p[2] == '\\' && !p[3])))
        switch (GetDriveTypeA(p)) {
        case DRIVE_REMOVABLE: return B_DISK;
        case DRIVE_CDROM: return B_CD;
        case DRIVE_REMOTE: return B_NETZ;
        default: return B_PLATTE;
        }
    if (at & FILE_ATTRIBUTE_DIRECTORY)
        return offen ? B_OFFEN : B_ORDNER;
    /* Programme haben ihr eigenes Symbol, sonst gilt das des Programms, das
       die Endung oeffnet - einmal je Endung nachgesehen                   */
    if (endung(p, ".com") || endung(p, ".bat") || endung(p, ".cmd"))
        return B_PROG;
    for (key = p + lstrlenA(p); key > p && *key != '.' && *key != '\\'; key--)
        ;
    if (*key != '.')
        return B_DATEI;
    std = B_DATEI;
    if (endung(p, ".exe") || endung(p, ".ico")) {
        key = p;
        std = B_PROG;
    }
    for (s = syms; s; s = s->next)
        if (!lstrcmpiA(s->path, key))
            return s->idx;
    if (!(s = HeapAlloc(GetProcessHeap(), 0, sizeof(*s) + lstrlenA(key))))
        return std;
    lstrcpyA(s->path, key);
    s->idx = std;
    if (key != p) {
        b[0] = 0;
        if ((u32)FindExecutableA(p, 0, b) <= 32)
            b[0] = 0;
    } else
        lstrcpynA(b, p, sizeof(b));
    ic = b[0] ? ExtractIconA(GetModuleHandleA(0), b, 0) : 0;
    if ((u32)ic > 1) {
        if ((s->idx = il_icon(il[0], -1, ic)) < 0)
            s->idx = std;
        il_icon(il[1], -1, ic);
        DestroyIcon(ic);
    }
    s->next = syms;
    syms = s;
    return s->idx;
}

/* ---- Namen ------------------------------------------------------------------------ */
static void lwname(const char *d, char *o)      /* "Bezeichnung (C:)"     */
{
    char v[40];
    UINT m = SetErrorMode(SEM_FAILCRITICALERRORS), t = GetDriveTypeA(d);
    v[0] = 0;
    if (t != DRIVE_REMOVABLE)           /* leere Diskettenlaufwerke nicht anfassen */
        GetVolumeInformationA(d, v, sizeof(v), 0, 0, 0, 0, 0);
    SetErrorMode(m);
    if (!v[0])
        lstrcpyA(v, t == DRIVE_REMOVABLE ? (de() ? "Diskette" : "Floppy") : t == DRIVE_CDROM ? "CD-ROM" : "");
    wsprintfA(o, v[0] ? "%s (%c:)" : "%s(%c:)", v, d[0]);
}
void idname(const ID *p, char *o)
{
    if (!p->cb)
        lstrcpyA(o, "Desktop");
    else if (p->art == 'C')
        lstrcpyA(o, de() ? "Arbeitsplatz" : "My Computer");
    else if (p->art == 'D')
        lwname(p->name, o);
    else
        lstrcpynA(o, p->name, MAX_PATH);
}
static void artname(const char *p, u32 at, int nr, char *o)
{
    const char *e = 0;
    if (nr == B_DISK || nr == B_CD || nr == B_NETZ || nr == B_PLATTE)
        lstrcpyA(o, de() ? "Laufwerk" : "Drive");
    else if (at & FILE_ATTRIBUTE_DIRECTORY)
        lstrcpyA(o, de() ? "Dateiordner" : "File Folder");
    else {
        for (; *p; p++)
            if (*p == '.')
                e = p + 1;
            else if (*p == '\\')
                e = 0;
        if (e && *e) {
            lstrcpynA(o, e, 60);
            CharUpperA(o);
            lstrcatA(o, de() ? "-Datei" : " File");
        } else
            lstrcpyA(o, de() ? "Datei" : "File");
    }
}

OL DWORD WINAPI SHGetFileInfoA(LPCSTR file, DWORD at, SHFILEINFOA *o, UINT n, UINT fl)
{
    char p[MAX_PATH], nm[MAX_PATH];
    int nr, k;
    const ID *id = 0;
    if (!file)
        return 0;
    if (fl & 0x2000)                    /* SHGFI_EXETYPE                  */
        return 0;
    if (fl & 8) {                       /* SHGFI_PIDL                     */
        id = letzter((const ID *)file);
        if (!SHGetPathFromIDListA(file, p))
            p[0] = 0;
        idname(id, nm);
        if (p[0])
            at = GetFileAttributesA(p);
    } else {
        if (!file[0] && !(fl & 0x10))
            GetCurrentDirectoryA(sizeof(p), p);
        else
            lstrcpynA(p, file, sizeof(p));
        if (!(fl & 0x10) && (at = GetFileAttributesA(p)) == 0xFFFFFFFFUL &&
            !(p[0] && p[1] == ':' && (!p[2] || !p[3])))
            return 0;                   /* ohne SHGFI_USEFILEATTRIBUTES   */
        k = lstrlenA(p);
        if (k <= 3 && k >= 2 && p[1] == ':')
            lwname(p, nm);
        else {
            while (k && p[k - 1] != '\\' && p[k - 1] != ':')
                k--;
            lstrcpyA(nm, p + k);
        }
    }
    if (at == 0xFFFFFFFFUL)
        at = 0;
    if (!bilder())
        return 0;
    if (id && !p[0])
        nr = id->cb ? B_RECHNER : B_DESKTOP;
    else
        nr = nummer(p, at, (fl & 2) != 0);      /* SHGFI_OPENICON         */
    if (o) {
        if (n < sizeof(*o))
            return 0;
        if (fl & 0x4100)                /* SHGFI_SYSICONINDEX, _ICON      */
            o->iIcon = nr;
        if (fl & 0x100)
            o->hIcon = il_get(il[fl & 1], nr, 1);
        if (fl & 0x800)                 /* SHGFI_ATTRIBUTES               */
            o->dwAttributes = nr == B_DATEI || nr >= B_PROG ? 0x40000077UL : 0xF0000077UL;
        if (fl & 0x200)
            lstrcpynA(o->szDisplayName, nm, sizeof(o->szDisplayName));
        if (fl & 0x400)
            artname(p, at, nr, o->szTypeName);
    }
    return fl & 0x4000 ? (u32)il[fl & 1] : 1;
}

/* ---- IEnumIDList: gleich alle Eintraege ---------------------------------------------- */
typedef struct { const void *const *v; long ref; ID **t; u32 n, i, max; } EN;
static const void *const en_v[];
static const GUID g_unk = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID g_enum = { 0x214F2, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID g_fold = { 0x214E6, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static BOOL gleich(const GUID *a, const GUID *b)
{
    const u32 *p = (const u32 *)a, *q = (const u32 *)b;
    return p[0] == q[0] && p[1] == q[1] && p[2] == q[2] && p[3] == q[3];
}
static HRESULT WINAPI en_qi(EN *e, const GUID *g, void **o)
{
    *o = 0;
    if (!gleich(g, &g_unk) && !gleich(g, &g_enum))
        return NOIFACE;
    e->ref++;
    *o = e;
    return 0;
}
static u32 WINAPI en_add(EN *e) { return ++e->ref; }
static u32 WINAPI en_rel(EN *e)
{
    u32 i;
    if (--e->ref)
        return e->ref;
    for (i = 0; i < e->n; i++)
        HeapFree(GetProcessHeap(), 0, e->t[i]);
    if (e->t)
        HeapFree(GetProcessHeap(), 0, e->t);
    HeapFree(GetProcessHeap(), 0, e);
    return 0;
}
static HRESULT WINAPI en_next(EN *e, u32 n, ID **o, u32 *got)
{
    u32 k = 0;
    for (; k < n && e->i < e->n; k++, e->i++)
        if (!(o[k] = idcat(0, e->t[e->i], e->t[e->i]->cb)))
            break;
    if (got)
        *got = k;
    return k == n ? 0 : 1;
}
static HRESULT WINAPI en_skip(EN *e, u32 n)
{
    if (n > e->n - e->i) {
        e->i = e->n;
        return 1;
    }
    e->i += n;
    return 0;
}
static HRESULT WINAPI en_reset(EN *e) { e->i = 0; return 0; }
static HRESULT WINAPI en_clone(EN *e, void **o) { (void)e; *o = 0; return NOTIMPL; }
static const void *const en_v[] = { (void *)en_qi, (void *)en_add, (void *)en_rel, (void *)en_next, (void *)en_skip,
                                    (void *)en_reset, (void *)en_clone };
static void dazu(EN *e, ID *p)
{
    if (!p)
        return;
    if (e->n == e->max) {
        ID **t = e->t ? HeapReAlloc(GetProcessHeap(), 0, e->t, (e->max + 64) * 4) :
                        HeapAlloc(GetProcessHeap(), 0, 64 * 4);
        if (!t) {
            HeapFree(GetProcessHeap(), 0, p);
            return;
        }
        e->t = t;
        e->max += 64;
    }
    e->t[e->n++] = p;
}

/* ---- IShellFolder ---------------------------------------------------------------------- */
typedef struct { const void *const *v; long ref; ID *id; } FO;
static const void *const fo_v[];
static HRESULT WINAPI fo_attr(FO *f, UINT n, const ID **t, u32 *fl);
static FO *fo_neu(ID *id)               /* uebernimmt id                  */
{
    FO *f = id ? HeapAlloc(GetProcessHeap(), 0, sizeof(*f)) : 0;
    if (f) {
        f->v = fo_v;
        f->ref = 1;
        f->id = id;
    } else if (id)
        HeapFree(GetProcessHeap(), 0, id);
    return f;
}
static HRESULT WINAPI fo_qi(FO *f, const GUID *g, void **o)
{
    *o = 0;
    if (!gleich(g, &g_unk) && !gleich(g, &g_fold))
        return NOIFACE;
    f->ref++;
    *o = f;
    return 0;
}
static u32 WINAPI fo_add(FO *f) { return ++f->ref; }
static u32 WINAPI fo_rel(FO *f)
{
    if (--f->ref)
        return f->ref;
    HeapFree(GetProcessHeap(), 0, f->id);
    HeapFree(GetProcessHeap(), 0, f);
    return 0;
}
/* Pfad des Ordners f, wahlweise mit einem Eintrag darin; "" = keiner     */
static void fo_pfad(FO *f, const ID *p, char *o)
{
    ID *q = idcat(f->id, p, p ? p->cb : 0);
    if (!q || !SHGetPathFromIDListA(q, o))
        o[0] = 0;
    if (q)
        HeapFree(GetProcessHeap(), 0, q);
}
static HRESULT WINAPI fo_parse(FO *f, HWND h, void *bc, LPWSTR w, u32 *eaten, ID **o, u32 *at)
{
    char b[MAX_PATH], t[MAX_PATH];
    ID *r = 0, *q, *n;
    int i, k, z = 0;
    u8 kind = f->id->cb ? letzter(f->id)->art : 0;
    (void)h; (void)bc;
    *o = 0;
    w2a(w, -1, b, sizeof(b));
    if (kind == 'D' || kind == 'F') {   /* bezogen auf den Ordner         */
        fo_pfad(f, 0, t);
        i = lstrlenA(t);
        if (i && t[i - 1] != '\\')
            t[i++] = '\\';
        z = i;
        lstrcpynA(t + i, b, MAX_PATH - i);
        r = idcat(0, 0, 0);
    } else {
        GetFullPathNameA(b, sizeof(t), t, 0);
        if (t[1] != ':')
            return BADARG;
        if (!kind)
            r = idneu('C', "");
        else
            r = idcat(0, 0, 0);
        k = t[3];
        t[3] = 0;
        q = idneu('D', t);
        t[3] = (char)k;
        if (r && q && (n = idcat(r, q, q->cb)) != 0) {
            HeapFree(GetProcessHeap(), 0, r);
            r = n;
        }
        if (q)
            HeapFree(GetProcessHeap(), 0, q);
        z = 3;
    }
    if (GetFileAttributesA(t) == 0xFFFFFFFFUL && t[3])
        goto no;
    while (r && t[z]) {
        for (k = 0; t[z] && t[z] != '\\';)
            b[k++] = t[z++];
        b[k] = 0;
        if (t[z])
            z++;
        if (!k)
            continue;
        if (!(q = idneu('F', b)))
            goto no;
        n = idcat(r, q, q->cb);
        HeapFree(GetProcessHeap(), 0, q);
        HeapFree(GetProcessHeap(), 0, r);
        r = n;
    }
    if (!r)
        return NOMEM;
    if (eaten)
        *eaten = lstrlenW(w);
    if (at)
        *at &= 0x70000077UL;
    *o = r;
    return 0;
no:
    if (r)
        HeapFree(GetProcessHeap(), 0, r);
    return 0x80070002UL;                /* Datei nicht gefunden           */
}
static HRESULT WINAPI fo_enum(FO *f, HWND h, u32 fl, EN **o)
{
    EN *e = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*e));
    WIN32_FIND_DATAA d;
    char p[MAX_PATH + 4];
    HANDLE s;
    int i;
    (void)h;
    *o = 0;
    if (!e)
        return NOMEM;
    e->v = en_v;
    e->ref = 1;
    *o = e;
    if (!f->id->cb) {                   /* Desktop                        */
        if (fl & 0x20)                  /* SHCONTF_FOLDERS                */
            dazu(e, idneu('C', ""));
        return 0;
    }
    if (letzter(f->id)->art == 'C') {
        u32 m = GetLogicalDrives();
        if (fl & 0x20)
            for (i = 0; i < 26; i++)
                if (m >> i & 1) {
                    lstrcpyA(p, "A:\\");
                    p[0] = (char)('A' + i);
                    dazu(e, idneu('D', p));
                }
        return 0;
    }
    fo_pfad(f, 0, p);
    i = lstrlenA(p);
    lstrcpyA(p + i, i && p[i - 1] == '\\' ? "*" : "\\*");
    i = SetErrorMode(SEM_FAILCRITICALERRORS);
    s = FindFirstFileA(p, &d);
    SetErrorMode(i);
    if (s == INVALID_HANDLE_VALUE)
        return 0;
    do {
        BOOL dir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (d.cFileName[0] == '.' && (!d.cFileName[1] || (d.cFileName[1] == '.' && !d.cFileName[2])))
            continue;
        if ((d.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) && !(fl & 0x80))       /* INCLUDEHIDDEN */
            continue;
        if (fl & (dir ? 0x20 : 0x40))
            dazu(e, idneu('F', d.cFileName));
    } while (FindNextFileA(s, &d));
    FindClose(s);
    return 0;
}
static HRESULT WINAPI fo_bind(FO *f, const ID *p, void *bc, const GUID *g, void **o)
{
    FO *n;
    HRESULT r;
    (void)bc;
    *o = 0;
    if (!p || !p->cb)                   /* der Ordner selbst: Fehler wie bei Windows, */
        return BADARG;                  /* WinZip fuellt den Desktop sonst doppelt    */
    if (!(n = fo_neu(idcat(f->id, p, idlen(p)))))
        return NOMEM;
    r = fo_qi(n, g, o);
    fo_rel(n);
    return r;
}
static HRESULT WINAPI fo_store(FO *f, const ID *p, void *bc, const GUID *g, void **o)
{
    (void)f; (void)p; (void)bc; (void)g;
    *o = 0;
    return NOTIMPL;
}
/* fuer gdibrows.c: alle Eintraege im Ordner id als volle Listen; f je Eintrag */
void sh_kinder(const ID *id, u32 fl, void (*f)(void *arg, ID *voll), void *arg)
{
    FO *o = fo_neu(idcat(id, 0, 0));
    EN *e = 0;
    u32 i;
    if (o && !fo_enum(o, 0, fl, &e)) {
        for (i = 0; i < e->n; i++) {
            ID *v = idcat(id, e->t[i], e->t[i]->cb);
            if (v)
                f(arg, v);
        }
        en_rel(e);
    }
    if (o)
        fo_rel(o);
}
/* Attribute des letzten Eintrags (SFGAO_*, nur die in want) */
u32 sh_attr(const ID *id, u32 want)
{
    const ID *l = letzter(id);
    FO *o = fo_neu(idcat(id, 0, 0));
    if (!o)
        return 0;
    ((ID *)((u8 *)o->id + ((u8 *)l - (u8 *)id)))->cb = 0;
    fo_attr(o, 1, &l, &want);
    fo_rel(o);
    return want;
}
static BOOL istdir(FO *f, const ID *p)
{
    char b[MAX_PATH];
    u32 a;
    if (p->art != 'F')
        return TRUE;
    fo_pfad(f, p, b);
    a = GetFileAttributesA(b);
    return a != 0xFFFFFFFFUL && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static HRESULT WINAPI fo_cmp(FO *f, LPARAM l, const ID *a, const ID *b)
{
    int r = 0;
    (void)l;
    while (!r && a->cb && b->cb) {
        if (a->art != b->art)
            r = a->art - b->art;
        else if ((r = lstrcmpiA(a->name, b->name)) != 0 && !NX(a)->cb && !NX(b)->cb) {
            int x = istdir(f, a), y = istdir(f, b);     /* Ordner zuerst  */
            if (x != y)
                r = y - x;
        }
        a = NX(a);
        b = NX(b);
    }
    if (!r)
        r = a->cb ? 1 : b->cb ? -1 : 0;
    return (u16)(short)(r < 0 ? -1 : r > 0);
}
static HRESULT WINAPI fo_view(FO *f, HWND h, const GUID *g, void **o) { (void)f; (void)h; (void)g; *o = 0; return NOTIMPL; }
static HRESULT WINAPI fo_attr(FO *f, UINT n, const ID **t, u32 *fl)
{
    u32 all = 0xFFFFFFFFUL, a;
    UINT i;
    if (!n)                             /* der Ordner selbst              */
        all = 0xF0000000UL;
    for (i = 0; i < n; i++) {
        char b[MAX_PATH + 4];           /* dahinter "\\*"                */
        const ID *p = t[i];
        if (!p->cb || p->art == 'C')    /* Desktop, Arbeitsplatz          */
            a = 0xB0000004UL;           /* Ordner, darunter Laufwerke     */
        else if (p->art == 'D') {
            a = 0xF0000044UL;
            if (GetDriveTypeA(p->name) == DRIVE_REMOVABLE)
                a |= 0x02000000UL;      /* SFGAO_REMOVABLE                */
        } else {
            u32 k;
            fo_pfad(f, p, b);
            k = GetFileAttributesA(b);
            a = 0x40000077UL;           /* Datei: kopieren, umbenennen ... */
            if (k != 0xFFFFFFFFUL && (k & FILE_ATTRIBUTE_READONLY))
                a |= 0x40000UL;
            if (k != 0xFFFFFFFFUL && (k & FILE_ATTRIBUTE_DIRECTORY)) {
                a |= 0x30000000UL;
                if (*fl & 0x80000000UL) {       /* Unterordner? nur wenn gefragt */
                    WIN32_FIND_DATAA d;
                    HANDLE s;
                    lstrcatA(b, "\\*");
                    if ((s = FindFirstFileA(b, &d)) != INVALID_HANDLE_VALUE) {
                        do
                            if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && d.cFileName[0] != '.')
                                a |= 0x80000000UL;
                        while (!(a & 0x80000000UL) && FindNextFileA(s, &d));
                        FindClose(s);
                    }
                }
            }
        }
        all &= a;
    }
    *fl &= all;
    return 0;
}
static HRESULT WINAPI fo_ui(FO *f, HWND h, UINT n, const ID **t, const GUID *g, UINT *rs, void **o)
{
    (void)f; (void)h; (void)n; (void)t; (void)g; (void)rs;
    *o = 0;
    return NOIFACE;
}
struct strret { UINT art; char s[MAX_PATH]; };
static HRESULT WINAPI fo_name(FO *f, const ID *p, u32 fl, struct strret *o)
{
    o->art = 2;                         /* STRRET_CSTR                    */
    o->s[0] = 0;
    if (fl & 0x8000)                    /* SHGDN_FORPARSING: Pfad         */
        fo_pfad(f, p && p->cb ? p : 0, o->s);
    if (!o->s[0])
        idname(p && p->cb ? p : letzter(f->id), o->s);
    return 0;
}
static HRESULT WINAPI fo_setname(FO *f, HWND h, const ID *p, LPCWSTR w, u32 fl, ID **o)
{
    char a[MAX_PATH], b[MAX_PATH], n[MAX_PATH];
    int k;
    (void)h; (void)fl;
    if (o)
        *o = 0;
    if (!p || p->art != 'F')
        return FAILED_;
    w2a(w, -1, n, sizeof(n));
    fo_pfad(f, p, a);
    lstrcpyA(b, a);
    for (k = lstrlenA(b); k && b[k - 1] != '\\'; k--)
        ;
    lstrcpynA(b + k, n, MAX_PATH - k);
    if (!MoveFileA(a, b))
        return 0x80070000UL | GetLastError();
    if (o)
        *o = idneu('F', n);
    return 0;
}
static const void *const fo_v[] = {
    (void *)fo_qi, (void *)fo_add, (void *)fo_rel, (void *)fo_parse, (void *)fo_enum, (void *)fo_bind,
    (void *)fo_store, (void *)fo_cmp, (void *)fo_view, (void *)fo_attr, (void *)fo_ui, (void *)fo_name,
    (void *)fo_setname
};
OL HRESULT WINAPI SHGetDesktopFolder(void **o)
{
    *o = fo_neu(idcat(0, 0, 0));
    return *o ? 0 : NOMEM;
}
