/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL (Win32s): PE-Lader (Abschnitte, Relokationen, Importe nach
 * Name und Nummer, Weiterleitungen, TLS, DllMain), Module und Ressourcen.
 * Format nach der veroeffentlichten PE/COFF-Beschreibung. docs/WIN32S.md.
 *
 * DLLs, die es nur in WIN32S.DLL gibt (USER32 ...), sind Module ohne
 * Abbild: jede benutzte Funktion bekommt einen Stummel (include/w32sys.h).
 */
#include "k32.h"

struct mod *mods;                       /* in der Reihenfolge des Startens */
static struct mod *busy;                /* gerade beim Laden              */
static struct mod *exe;
static u32 tls_used;                    /* Bitmaske der TLS-Plaetze 0-31  */
static u32 tls_used2;                   /* 32-63                          */
static char msg[128];

#define NT(b)   ((IMAGE_NT_HEADERS *)((b) + ((IMAGE_DOS_HEADER *)(b))->e_lfanew))
#define DIR(b, i) (NT(b)->OptionalHeader.DataDirectory[i])

struct mod *mod_of(HMODULE h)
{
    struct mod *m;
    if (!h)
        return exe;
    for (m = mods; m; m = m->next)
        if (m->base == (u32)h)
            return m;
    for (m = busy; m; m = m->next)
        if (m->base == (u32)h)
            return m;
    return 0;
}
struct mod *mod_at(u32 a)
{
    struct mod *m;
    for (m = mods; m; m = m->next)
        if (a - m->base < m->size)
            return m;
    for (m = busy; m; m = m->next)
        if (a - m->base < m->size)
            return m;
    return 0;
}

/* Name ohne Verzeichnis, gross, ohne ".DLL" */
static void base_name(char *d, const char *s, u32 max)
{
    const char *p = s;
    char *o = d;
    u32 n;
    for (; *s; s++)
        if (*s == '\\' || *s == '/' || *s == ':')
            p = s + 1;
    for (; *p && --max; p++)
        *d++ = *p >= 'a' && *p <= 'z' ? *p - 32 : *p;
    *d = 0;
    n = d - o;
    if (n > 4 && !sicmp(o + n - 4, ".DLL"))
        o[n - 4] = 0;
    else if (n && o[n - 1] == '.')
        o[n - 1] = 0;
}
static struct mod *by_name(const char *n)
{
    struct mod *m;
    char b[64];
    base_name(b, n, sizeof(b));
    for (m = mods; m; m = m->next)
        if (!sicmp(m->name, b))
            return m;
    for (m = busy; m; m = m->next)
        if (!sicmp(m->name, b))
            return m;
    return 0;
}
static void append(struct mod *m)
{
    struct mod **q = &mods;
    while (*q)
        q = &(*q)->next;
    m->next = 0;
    *q = m;
}

static void say(const char *a, const char *b, const char *c)
{
    scpy(msg, a, sizeof(msg));
    scpy(msg + slen(msg), b, sizeof(msg) - slen(msg));
    scpy(msg + slen(msg), c, sizeof(msg) - slen(msg));
}
static void complain(const char *a, const char *b, const char *c)
{
    char l[sizeof(msg)];
    BOOL first = !msg[0];
    if (first) {
        say(a, b, c);
        SysLog(msg);
        return;
    }
    scpy(l, msg, sizeof(l));            /* die erste Meldung bleibt       */
    say(a, b, c);
    SysLog(msg);
    scpy(msg, l, sizeof(msg));
}

/* ---- Stummel fuer Funktionen aus WIN32S.DLL -------------------------------- */
#define STUB_PG 0x1000
struct stubs { struct stubs *next; u32 n; };
static struct stubs *stubs;
static u32 stub(const struct w32find *f)
{
    struct stubs *p;
    u8 *c;
    u32 i;
    for (p = stubs; p; p = p->next)
        for (i = 0, c = (u8 *)p + W32_STUBSZ; i < p->n; i++, c += W32_STUBSZ)
            if (*(u32 *)(c + 1) == f->nargs && (f->fn ? c[5] == 0xB9 && *(u32 *)(c + 6) == f->fn : c[5] == 0x6A))
                return (u32)c;
    p = stubs;
    if (!p || (p->n + 2) * W32_STUBSZ > STUB_PG) {
        if (!(p = VirtualAlloc(0, STUB_PG, MEM_COMMIT, PAGE_READWRITE)))
            return 0;
        p->next = stubs;
        stubs = p;
    }
    c = (u8 *)p + W32_STUBSZ * ++p->n;
    c[0] = 0xB8;
    *(u32 *)(c + 1) = f->nargs;
    if (!f->fn) {                       /* push 120; call SetLastError;
                                           xor eax,eax; ret n             */
        c[5] = 0x6A;
        c[6] = ERROR_CALL_NOT_IMPLEMENTED;
        c[7] = 0xE8;
        *(u32 *)(c + 8) = (u32)SetLastError - (u32)(c + 12);
        *(u16 *)(c + 12) = 0xC031;
        c[14] = 0xC2;
        *(u16 *)(c + 15) = (u16)((f->nargs & 0xFF) * 4);
        return (u32)c;
    }
    c[5] = 0xB9;
    *(u32 *)(c + 6) = f->fn;
    c[10] = 0x9A;
    *(u32 *)(c + 11) = START->entry_ofs;
    *(u16 *)(c + 15) = START->entry_sel;
    c[17] = 0xC2;
    *(u16 *)(c + 18) = (u16)((f->nargs & 0xFF) * 4);
    return (u32)c;
}

/* ---- Exporte --------------------------------------------------------------- */
static struct mod *load(const char *name, u32 fl);

/* Name im Verzeichnis e der DLL bei b -> Nummer, sonst FFFFFFFFh */
static u32 exp_name(u32 b, const IMAGE_EXPORT_DIRECTORY *e, const char *name)
{
    u32 *n = (u32 *)(b + e->AddressOfNames), lo, hi;
    for (lo = 0, hi = e->NumberOfNames; lo < hi; ) {
        u32 k = (lo + hi) >> 1;
        const u8 *x = (const u8 *)name, *y = (const u8 *)(b + n[k]);
        while (*x && *x == *y)
            x++, y++;
        if (*x == *y)
            return ((u16 *)(b + e->AddressOfNameOrdinals))[k];
        if (*x < *y)
            hi = k;
        else
            lo = k + 1;
    }
    return 0xFFFFFFFFUL;
}
static u32 export(struct mod *m, const char *name)      /* oder Nummer    */
{
    IMAGE_EXPORT_DIRECTORY *e;
    struct w32find f;
    u32 b = m->base, i, rva, len;
    char t[80];
    if (m->base == W32_K32BASE || !(m->flags & MF_BRIDGE)) {
        rva = DIR(b, 0).VirtualAddress;
        len = DIR(b, 0).Size;
        if (!rva)
            return 0;
        e = (IMAGE_EXPORT_DIRECTORY *)(b + rva);
        if ((u32)name < 0x10000)
            i = (u32)name - e->Base;
        else
            i = exp_name(b, e, name);
        if (i < e->NumberOfFunctions && (i = ((u32 *)(b + e->AddressOfFunctions))[i]) != 0) {
            const char *s = (const char *)(b + i);
            u32 k;
            if (i < rva || i >= rva + len)
                return b + i;
            for (k = 0; s[k] && s[k] != '.' && k < 60; k++)     /* DLL.Name */
                t[k] = s[k];
            t[k] = 0;
            if (!s[k] || !(m = load(t, 1)))
                return 0;
            s += k + 1;
            if (*s == '#') {
                for (k = 0, s++; *s; s++)
                    k = k * 10 + (*s - '0');
                s = (const char *)k;
            }
            return export(m, s);
        }
        if (m->base != W32_K32BASE)
            return 0;
    }
    if ((u32)name < 0x10000) {
        ord_name(t, (u32)name);
        name = t;
    }
    if (m->base != W32_K32BASE) {       /* USER32 ...: was in 32 Bit laeuft,
                                           steht in KERNEL32 (k32user.c)  */
        b = W32_K32BASE;
        e = (IMAGE_EXPORT_DIRECTORY *)(b + DIR(b, 0).VirtualAddress);
        if ((i = exp_name(b, e, name)) != 0xFFFFFFFFUL)
            return b + ((u32 *)(b + e->AddressOfFunctions))[i];
    }
    if (SysFind(m->name, name, &f) == 1)
        return stub(&f);
    /* FunktionW: es gibt sie wie bei Win32s und Windows 95, sie meldet aber
       nur ERROR_CALL_NOT_IMPLEMENTED. Zahl der Argumente wie bei ...A     */
    i = slen(name);
    if (i < 2 || i >= sizeof(t) || name[i - 1] != 'W')
        return 0;
    if (name != t)
        scpy(t, name, sizeof(t));
    t[i - 1] = 'A';
    if (SysFind(m->name, t, &f) != 1)
        return 0;
    f.fn = 0;
    return stub(&f);
}

/* ---- Laden ------------------------------------------------------------------ */
static BOOL rd(HANDLE h, u32 pos, void *p, u32 n)
{
    DWORD k;
    return SetFilePointer(h, pos, 0, FILE_BEGIN) == pos && ReadFile(h, p, n, &k, 0) && k == n;
}
static BOOL reloc(u32 b, u32 d)
{
    IMAGE_BASE_RELOCATION *r;
    u32 end;
    if (!DIR(b, 5).VirtualAddress || (NT(b)->FileHeader.Characteristics & IMAGE_FILE_RELOCS_STRIPPED))
        return FALSE;
    r = (IMAGE_BASE_RELOCATION *)(b + DIR(b, 5).VirtualAddress);
    end = (u32)r + DIR(b, 5).Size;
    while ((u32)r + 8 <= end && r->SizeOfBlock >= 8) {
        u16 *p = (u16 *)(r + 1);
        u32 n = (r->SizeOfBlock - 8) >> 1;
        for (; n--; p++) {
            u8 *a = (u8 *)b + r->VirtualAddress + (*p & 0xFFF);
            switch (*p >> 12) {
            case 0: break;
            case 1: *(u16 *)a += (u16)(d >> 16); break;
            case 2: *(u16 *)a += (u16)d; break;
            case 3: *(u32 *)a += d; break;
            default: return FALSE;
            }
        }
        r = (IMAGE_BASE_RELOCATION *)((u32)r + r->SizeOfBlock);
    }
    return TRUE;
}

/* Datei h ins Fenster -> Adresse, 0 = geht nicht */
static u32 image(HANDLE h, BOOL isexe)
{
    IMAGE_DOS_HEADER mz;
    IMAGE_NT_HEADERS nt;
    IMAGE_SECTION_HEADER *s;
    u32 b, i, n;
    if (!rd(h, 0, &mz, sizeof(mz)) || mz.e_magic != IMAGE_DOS_SIGNATURE ||
        !rd(h, mz.e_lfanew, &nt, sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE ||
        nt.FileHeader.Machine != IMAGE_FILE_MACHINE_I386 || nt.OptionalHeader.Magic != 0x10B ||
        nt.OptionalHeader.SizeOfImage > W32_WIN || nt.OptionalHeader.SizeOfHeaders > 0x10000) {
        err(ERROR_BAD_EXE_FORMAT);
        return 0;
    }
    b = nt.OptionalHeader.ImageBase;
    n = nt.OptionalHeader.SizeOfImage;
    if ((b & 0xFFFF) || !b || !VirtualAlloc((void *)b, n, MEM_RESERVE, PAGE_READWRITE)) {
        if (isexe && (nt.FileHeader.Characteristics & IMAGE_FILE_RELOCS_STRIPPED)) {
            err(ERROR_BAD_EXE_FORMAT);
            return 0;
        }
        if (!(b = (u32)VirtualAlloc(0, n, MEM_RESERVE, PAGE_READWRITE)))
            return 0;
    }
    /* wrc haengt .rsrc an, ohne SizeOfHeaders zu erhoehen: die Tabelle der
       Abschnitte reicht dann darueber hinaus (NT bildet ganze Seiten ab) */
    n = mz.e_lfanew + 24 + nt.FileHeader.SizeOfOptionalHeader +
        nt.FileHeader.NumberOfSections * sizeof(*s);
    if (n < nt.OptionalHeader.SizeOfHeaders)
        n = nt.OptionalHeader.SizeOfHeaders;
    if (n > nt.OptionalHeader.SizeOfImage || !VirtualAlloc((void *)b, n, MEM_COMMIT, PAGE_READWRITE) ||
        !rd(h, 0, (void *)b, n))
        goto no;
    s = (IMAGE_SECTION_HEADER *)((u8 *)&NT(b)->OptionalHeader + nt.FileHeader.SizeOfOptionalHeader);
    for (i = nt.FileHeader.NumberOfSections; i--; s++) {
        n = s->Misc.VirtualSize ? s->Misc.VirtualSize : s->SizeOfRawData;
        if (!n)
            continue;
        if (!VirtualAlloc((void *)(b + s->VirtualAddress), n, MEM_COMMIT, PAGE_READWRITE))
            goto no;
        if (s->SizeOfRawData < n)
            n = s->SizeOfRawData;
        if (n && s->PointerToRawData && !rd(h, s->PointerToRawData, (void *)(b + s->VirtualAddress), n)) {
            err(ERROR_BAD_EXE_FORMAT);
            goto no;
        }
    }
    if (b != nt.OptionalHeader.ImageBase && !reloc(b, b - nt.OptionalHeader.ImageBase)) {
        err(ERROR_BAD_EXE_FORMAT);
        goto no;
    }
    return b;
no:
    VirtualFree((void *)b, 0, MEM_RELEASE);
    return 0;
}

#ifdef K32TRACE
/* Fehlersuche: jeder Aufruf in KERNEL32 mit Ruecksprung und Argumenten ins
   GUI.LOG (uebersetzen mit -dK32TRACE) */
static BOOL leise(const char *n)        /* zu oft, um etwas zu sagen       */
{
    return !lstrcmpA(n, "GetLastError") || !lstrcmpA(n, "SetLastError") || !lstrcmpA(n, "TlsGetValue") ||
           !lstrcmpA(n, "EnterCriticalSection") || !lstrcmpA(n, "LeaveCriticalSection");
}
static void __stdcall ktrace(const char *n, u32 *r)
{
    static const char hx[] = "0123456789ABCDEF";
    char b[200];
    u32 i, k = 4, j;
    scpy(b, "K32 ", 5);
    for (i = 8; i < 13; i++) {
        for (j = 28; (long)j >= 0; j -= 4)
            b[k++] = hx[(r[i] >> j) & 15];
        b[k++] = ' ';
        if (i == 8) {
            scpy(b + k, n, 40);
            k = slen(b);
            b[k++] = ' ';
        }
    }
    b[k] = 0;
    if (r[9] > 0x400000 && !IsBadReadPtr((void *)r[9], 1) && *(char *)r[9] > 32)
        scpy(b + k, (char *)r[9], 50);
    if (r[10] > 0x400000 && !IsBadReadPtr((void *)r[10], 1) && *(char *)r[10] > 32) {
        k += slen(b + k);
        b[k++] = '|';
        scpy(b + k, (char *)r[10], 50);
    }
    SysLog(b);
}
static u32 relay(const char *n, u32 a)
{
    static u8 *p, *e;
    u32 r;
    if (p + 32 > e) {
        p = VirtualAlloc(0, 0x4000, MEM_COMMIT, PAGE_READWRITE);
        e = p + 0x4000;
    }
    r = (u32)p;
    *p++ = 0x60; *p++ = 0x54;           /* pushad; push esp               */
    *p++ = 0x68; *(u32 *)p = (u32)n; p += 4;
    *p++ = 0xE8; *(u32 *)p = (u32)ktrace - (u32)(p + 4); p += 4;
    *p++ = 0x61;
    *p++ = 0xE9; *(u32 *)p = a - (u32)(p + 4); p += 4;
    return r;
}
#endif
static void unref(struct mod *m);
static void unimport(struct mod *m)     /* eingebundene DLLs abmelden     */
{
    IMAGE_IMPORT_DESCRIPTOR *d;
    struct mod *t;
    if (DIR(m->base, 1).VirtualAddress)
        for (d = (void *)(m->base + DIR(m->base, 1).VirtualAddress); d->Name && d->FirstThunk; d++)
            if ((t = by_name((const char *)(m->base + d->Name))) != 0)
                unref(t);
}
static BOOL imports(struct mod *m)
{
    IMAGE_IMPORT_DESCRIPTOR *d;
    struct mod *t;
    u32 b = m->base, *iat, *n, a;
    BOOL ok = TRUE;
    if (!DIR(b, 1).VirtualAddress)
        return TRUE;
    for (d = (void *)(b + DIR(b, 1).VirtualAddress); d->Name && d->FirstThunk; d++) {
        const char *dll = (const char *)(b + d->Name);
        if (!(t = load(dll, 0))) {
            complain(m->name, (GetUserDefaultLangID() & 0x3FF) == 7 ? " braucht " : " needs ", dll);
            ok = FALSE;
            continue;
        }
        iat = (u32 *)(b + d->FirstThunk);
        n = d->OriginalFirstThunk ? (u32 *)(b + d->OriginalFirstThunk) : iat;
        for (; *n; n++, iat++) {
            const char *s = *n & 0x80000000UL ? (const char *)(*n & 0xFFFF) :
                            (const char *)(b + *n + 2);
            if (!(a = export(t, s))) {
                char w[80];
                scpy(w, t->name, 20);
                scpy(w + slen(w), ".", 2);
                if ((u32)s < 0x10000)
                    ord_name(w + slen(w), (u32)s);
                else
                    scpy(w + slen(w), s, 50);
                complain(m->name, (GetUserDefaultLangID() & 0x3FF) == 7 ? " braucht " : " needs ", w);
                ok = FALSE;
                continue;
            }
#ifdef K32TRACE
            if ((u32)s >= 0x10000 && a > W32_K32BASE && a < W32_K32BASE + 0x40000 && !leise(s))
                a = relay(s, a);
#endif
            *iat = a;
        }
    }
    return ok;
}

/* TLS-Verzeichnis: je Thread ein eigener Bereich */
static BOOL tls_new(struct mod *m, struct thr *t)
{
    IMAGE_TLS_DIRECTORY *d = (void *)m->tls;
    u32 n = (u32)d->EndAddressOfRawData - (u32)d->StartAddressOfRawData;
    void *p = zalloc(n + d->SizeOfZeroFill + 4);
    if (!p)
        return FALSE;
    mcpy(p, (void *)d->StartAddressOfRawData, n);
    t->dir[m->tlsidx] = p;
    return TRUE;
}
static BOOL tls(struct mod *m)
{
    IMAGE_TLS_DIRECTORY *d;
    struct thr *t;
    u32 i;
    m->tlsidx = -1;
    if (!DIR(m->base, 9).VirtualAddress)
        return TRUE;
    d = (void *)(m->base + DIR(m->base, 9).VirtualAddress);
    for (i = 0; i < 64 && THR->dir[i]; i++)
        ;
    if (i == 64)
        return FALSE;
    m->tlsidx = i;
    m->tls = (u32)d;
    for (t = thrs; t; t = t->next)
        if (!t->ended && !tls_new(m, t))
            return FALSE;
    if (d->AddressOfIndex)
        *(DWORD *)d->AddressOfIndex = i;
    return TRUE;
}
BOOL ldr_tls(struct thr *t)
{
    struct mod *m;
    for (m = mods; m; m = m->next)
        if (m->tlsidx >= 0 && !tls_new(m, t))
            return FALSE;
    return TRUE;
}
static void tls_call(struct mod *m, u32 why)
{
    u32 *cb;
    if (m->tls && (cb = (u32 *)((IMAGE_TLS_DIRECTORY *)m->tls)->AddressOfCallBacks) != 0)
        for (; *cb; cb++)
            call4((void *)*cb, m->base, why, 0);
}

static BOOL exists(char *p)
{
    u32 a = GetFileAttributesA(p);
    return a != 0xFFFFFFFFUL && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static void drop(struct mod *m)
{
    struct thr *t;
    if (m->tlsidx >= 0)
        for (t = thrs; t; t = t->next) {
            HeapFree(heap0, 0, t->dir[m->tlsidx]);
            t->dir[m->tlsidx] = 0;
        }
    if (m->base && !(m->flags & MF_BRIDGE))
        VirtualFree((void *)m->base, 0, MEM_RELEASE);
    HeapFree(heap0, 0, m);
}

/* fl: 1 = nicht zaehlen */
static struct mod *load(const char *name, u32 fl)
{
    struct mod *m = by_name(name);
    HANDLE h;
    char *f, b[MAX_PATH];
    if (m) {
        if (!(fl & 1))
            m->refs++;
        return m;
    }
    if (!(m = zalloc(sizeof(*m))))
        return 0;
    m->tlsidx = -1;
    m->refs = 1;
    base_name(m->name, name, sizeof(m->name));
    if (SysFind(m->name, 0, 0) == 1) {  /* nur in WIN32S.DLL              */
        static u32 fake = 0x100;        /* Griff: nie eine echte Adresse  */
        m->flags = MF_BRIDGE | MF_INIT;
        m->base = fake++ << 4 | 1;
        scpy(m->path, sys_dir, MAX_PATH);
        scpy(m->path + slen(m->path), "\\", 2);
        scpy(m->path + slen(m->path), m->name, 20);
        scpy(m->path + slen(m->path), ".DLL", 5);
        append(m);
        return m;
    }
    /* WING32: immer die in \DOS\SYSTEM - Programme bringen die von
       Microsoft mit, die neben der EXE nur "falsch eingerichtet" meldet   */
    if (!(!sicmp(m->name, "WING32") && SearchPathA(sys_dir, "WING32.DLL", 0, MAX_PATH, b, &f)) &&
        (!SearchPathA(0, name, ".DLL", MAX_PATH, b, &f) || !exists(b))) {
        HeapFree(heap0, 0, m);
        err(ERROR_MOD_NOT_FOUND);
        return 0;
    }
    scpy(m->path, b, MAX_PATH);
    h = CreateFileA(b, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) {
        HeapFree(heap0, 0, m);
        return 0;
    }
    m->base = image(h, FALSE);
    CloseHandle(h);
    if (!m->base) {
        HeapFree(heap0, 0, m);
        return 0;
    }
    m->size = NT(m->base)->OptionalHeader.SizeOfImage;
    if (NT(m->base)->OptionalHeader.AddressOfEntryPoint &&
        (NT(m->base)->FileHeader.Characteristics & IMAGE_FILE_DLL))
        m->entry = m->base + NT(m->base)->OptionalHeader.AddressOfEntryPoint;
    if (NT(m->base)->OptionalHeader.Win32VersionValue == 0x32335441UL)
        m->flags |= MF_OWN;             /* "AT32", tools/petrim.py        */
    m->next = busy;
    busy = m;
    if (!imports(m)) {
        busy = m->next;
        unimport(m);      /* was schon da war, nicht behalten */
        drop(m);
        err(ERROR_PROC_NOT_FOUND);
        return 0;
    }
    busy = m->next;
    if (!tls(m)) {
        unimport(m);
        drop(m);
        err(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    append(m);
    return m;
}

/* DllMain aller neuen Module ab `m`, die gebrauchten zuerst */
static struct mod *attach(struct mod *m, void *res)
{
    for (; m; m = m->next)
        if (!(m->flags & (MF_INIT | MF_EXE))) {
            m->flags |= MF_INIT;
            tls_call(m, DLL_PROCESS_ATTACH);
            if (m->entry && !call4((void *)m->entry, m->base, DLL_PROCESS_ATTACH, (u32)res))
                return m;
        }
    return 0;
}
static void detach(struct mod *m, void *res)
{
    if ((m->flags & (MF_INIT | MF_BRIDGE)) == MF_INIT) {
        m->flags &= ~MF_INIT;
        if (m->entry)
            call4((void *)m->entry, m->base, DLL_PROCESS_DETACH, (u32)res);
        tls_call(m, DLL_PROCESS_DETACH);
    }
}
/* Beginn (von vorn) und Ende (von hinten) eines Threads an alle DLLs */
void ldr_thread(struct thr *t, u32 why)
{
    struct mod *m, *q, *stop = 0;
    u32 i;
    ldr_lock(TRUE);
    for (;;) {
        if (why == DLL_THREAD_ATTACH)
            m = stop ? stop->next : mods;
        else
            for (m = 0, q = mods; q != stop && q; q = q->next)
                m = q;
        if (!m)
            break;
        stop = m;
        if ((m->flags & MF_EXE) || (m->flags & (MF_INIT | MF_BRIDGE | MF_NOTHR)) == MF_INIT) {
            if (m->entry && !(m->flags & MF_EXE))
                call4((void *)m->entry, m->base, why, 0);
            tls_call(m, why);
        }
    }
    if (why == DLL_THREAD_DETACH)
        for (i = 0; i < 64; i++) {
            HeapFree(heap0, 0, t->dir[i]);
            t->dir[i] = 0;
        }
    ldr_lock(FALSE);
}
static void unref(struct mod *m)
{
    struct mod **q;
    if (m->base == W32_K32BASE || (m->flags & (MF_EXE | MF_BRIDGE)) || --m->refs)
        return;
    detach(m, 0);
    for (q = &mods; *q && *q != m; q = &(*q)->next)
        ;
    if (*q)
        *q = m->next;
    unimport(m);
    drop(m);
}
/* Programmende: alle DLLs abmelden, die zuletzt gestartete zuerst */
void ldr_exit(void)
{
    struct mod *m, *l;
    do {
        l = 0;
        for (m = mods; m; m = m->next)
            if ((m->flags & (MF_INIT | MF_BRIDGE | MF_EXE)) == MF_INIT)
                l = m;
        if (l)
            detach(l, (void *)1);
    } while (l);
}

/* ---- Start: von w32_main (gui/w32.c) auf dem flachen Stapel gerufen --------- */
void __cdecl start_exe(u32 entry, u32 esp);
void WINAPI KrnlStart(void)
{
    struct mod *m, *x;
    HANDLE h;
    START->dispatch = (u32)KiDispatch;
    START->galloc = (u32)GlobalAlloc;
    START->glock = (u32)GlobalLock;
    START->gunlock = (u32)GlobalUnlock;
    START->gsize = (u32)GlobalSize;
    START->gfree = (u32)GlobalFree;
    START->tick = (u32)thr_tick;
    thr_init();
    mem_init();
    if (!(heap0 = HeapCreate(0, 0, 0)))
        SysFail("Zu wenig Speicher.");
    /* wir selbst; Funktionen, die hier fehlen, aus WIN32S.DLL */
    m = zalloc(sizeof(*m));
    m->base = W32_K32BASE;
    m->size = START->k32_size;
    m->flags = MF_INIT | MF_BRIDGE;
    m->refs = 1;
    m->tlsidx = -1;
    scpy(m->name, "KERNEL32", sizeof(m->name));
    misc_init();
    file_init();
    scpy(m->path, sys_dir, MAX_PATH);
    scpy(m->path + slen(m->path), "\\KERNEL32.DLL", 14);
    append(m);

    x = zalloc(sizeof(*x));
    x->flags = MF_EXE;
    x->refs = 1;
    x->tlsidx = -1;
    scpy(x->path, SPATH, MAX_PATH);
    base_name(x->name, SPATH, sizeof(x->name));
    exe = x;
    h = CreateFileA(x->path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE)
        SysFail("Datei nicht lesbar.");
    x->base = image(h, TRUE);
    CloseHandle(h);
    if (!x->base)
        SysFail(GetLastError() == ERROR_BAD_EXE_FORMAT ? "Dateiformat nicht unterst\xFCtzt." :
                "Zu wenig Speicher.");
    x->size = NT(x->base)->OptionalHeader.SizeOfImage;
    START->exe_base = x->base;
    busy = x;
    if (!imports(x))
        SysFail(msg);
    busy = 0;
    if (!tls(x))
        SysFail("Zu wenig Speicher.");
    append(x);
    ldr_lock(TRUE);
    if ((m = attach(mods, (void *)1)) != 0) {
        say(m->name, ".DLL meldet einen Fehler.", "");
        SysFail(msg);
    }
    tls_call(x, DLL_PROCESS_ATTACH);
    ldr_lock(FALSE);
    err(0);
    if (!NT(x->base)->OptionalHeader.AddressOfEntryPoint)
        ExitProcess(0);
    start_exe(x->base + NT(x->base)->OptionalHeader.AddressOfEntryPoint, W32_STKTOP - 64);
}

/* ---- Aufrufe ---------------------------------------------------------------- */
K32 HMODULE WINAPI LoadLibraryExA(LPCSTR name, HANDLE hf, DWORD fl)
{
    struct mod *m, *bad, *last;
    (void)hf; (void)fl;
    if (!name) {
        err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    ldr_lock(TRUE);
    msg[0] = 0;
    /* nur, was dieser Aufruf mitbringt: aus einem DllMain gerufen, warten
       andere Module noch auf ihren (sie brauchen den laufenden) */
    for (last = mods; last->next; last = last->next)
        ;
    if ((m = load(name, 0)) != 0 && (bad = attach(last->next, 0)) != 0) {
        bad->flags &= ~MF_INIT;
        unref(m);
        m = 0;
        err(ERROR_DLL_INIT_FAILED);
    }
    ldr_lock(FALSE);
    return m ? (HMODULE)m->base : 0;
}
K32 HMODULE WINAPI LoadLibraryA(LPCSTR name) { return LoadLibraryExA(name, 0, 0); }
K32 BOOL WINAPI FreeLibrary(HMODULE h)
{
    struct mod *m = h ? mod_of(h) : 0;
    if (!m)
        return fail(ERROR_INVALID_HANDLE);
    ldr_lock(TRUE);
    unref(m);
    ldr_lock(FALSE);
    return TRUE;
}
K32 VOID WINAPI FreeLibraryAndExitThread(HMODULE h, DWORD rc)
{
    FreeLibrary(h);
    ExitThread(rc);
}
K32 FARPROC WINAPI GetProcAddress(HMODULE h, LPCSTR name)
{
    struct mod *m = mod_of(h), *last;
    u32 a = 0;
    if (m) {
        ldr_lock(TRUE);
        for (last = mods; last->next; last = last->next)
            ;
        a = export(m, name);
        /* eine Weiterleitung kann eine DLL laden: auch die will starten  */
        if (a && last->next && (last = attach(last->next, 0)) != 0) {
            last->flags &= ~MF_INIT;
            a = 0;
        }
        ldr_lock(FALSE);
    }
    if (!a)
        err(m ? ERROR_PROC_NOT_FOUND : ERROR_INVALID_HANDLE);
    return (FARPROC)a;
}
K32 HMODULE WINAPI GetModuleHandleA(LPCSTR name)
{
    struct mod *m;
    if (!name)
        return (HMODULE)exe->base;
    if ((m = by_name(name)) != 0)
        return (HMODULE)m->base;
    err(ERROR_MOD_NOT_FOUND);
    return 0;
}
K32 DWORD WINAPI GetModuleFileNameA(HMODULE h, LPSTR p, DWORD n)
{
    struct mod *m = mod_of(h);
    if (!m) {
        err(ERROR_INVALID_HANDLE);
        return 0;
    }
    if (!n)
        return 0;
    scpy(p, m->path, n);
    return slen(p);
}
K32 DWORD WINAPI GetModuleFileNameW(HMODULE h, LPWSTR p, DWORD n)
{
    char b[MAX_PATH];
    u32 k = GetModuleFileNameA(h, b, sizeof(b)), i;
    if (!k || !n)
        return 0;
    if (k >= n)
        k = n - 1;
    for (i = 0; i < k; i++)
        p[i] = a2w(b[i]);
    p[k] = 0;
    return k;
}
K32 BOOL WINAPI DisableThreadLibraryCalls(HMODULE h)
{
    struct mod *m = mod_of(h);
    if (m)
        m->flags |= MF_NOTHR;
    return m != 0;
}
K32 DWORD WINAPI GetProcessVersion(DWORD pid)
{
    IMAGE_OPTIONAL_HEADER *o = &NT(exe->base)->OptionalHeader;
    (void)pid;
    return (u32)o->MajorSubsystemVersion << 16 | o->MinorSubsystemVersion;
}

K32 DWORD WINAPI TlsAlloc(void)
{
    struct thr *t;
    u32 i;
    for (i = 0; i < 64; i++) {
        u32 *w = i < 32 ? &tls_used : &tls_used2;
        if (!(*w & 1UL << (i & 31))) {
            *w |= 1UL << (i & 31);
            for (t = thrs; t; t = t->next)
                t->val[i] = 0;
            return i;
        }
    }
    err(ERROR_NO_MORE_ITEMS);
    return TLS_OUT_OF_INDEXES;
}
static BOOL tls_ok(u32 i)
{
    return i < 64 && ((i < 32 ? tls_used : tls_used2) & 1UL << (i & 31)) ? TRUE :
           fail(ERROR_INVALID_PARAMETER);
}
K32 BOOL WINAPI TlsFree(DWORD i)
{
    if (!tls_ok(i))
        return FALSE;
    *(i < 32 ? &tls_used : &tls_used2) &= ~(1UL << (i & 31));
    return TRUE;
}
K32 LPVOID WINAPI TlsGetValue(DWORD i)
{
    if (!tls_ok(i))
        return 0;
    err(NO_ERROR);
    return (LPVOID)THR->val[i];
}
K32 BOOL WINAPI TlsSetValue(DWORD i, LPVOID v)
{
    if (!tls_ok(i))
        return FALSE;
    THR->val[i] = (u32)v;
    return TRUE;
}

/* ---- Ressourcen -------------------------------------------------------------- */
typedef IMAGE_RESOURCE_DIRECTORY RDIR;
typedef IMAGE_RESOURCE_DIRECTORY_ENTRY RENT;

static int id_cmp(const char *id, const u16 *w)         /* w: Laenge, Text */
{
    u32 n = *w++;
    while (n && *id) {
        u16 a = up_w(a2w(*id++)), b = up_w(*w++);
        if (a != b)
            return 1;
        n--;
    }
    return n || *id;
}
/* Eintrag id (Nummer oder Name, "#123" auch) im Verzeichnis d; id = -1: der
   erste, lang: genau diese Sprache, sonst Deutsch/Neutral/Englisch/erste */
static u32 res_dir(u32 root, RDIR *d, const char *id)
{
    RENT *e = (RENT *)(d + 1);
    u32 n = d->NumberOfNamedEntries + d->NumberOfIdEntries;
    if ((u32)id >= 0x10000 && *id == '#') {
        u32 v = 0;
        while (*++id >= '0' && *id <= '9')
            v = v * 10 + *id - '0';
        id = (const char *)v;
    }
    for (; n--; e++)
        if ((u32)id < 0x10000 ? e->Name == (u32)id :
            (e->Name & 0x80000000UL) && !id_cmp(id, (u16 *)(root + (e->Name & 0x7FFFFFFFUL))))
            return e->OffsetToData;
    return 0;
}
static u32 res_lang(RDIR *d, u32 lang)
{
    RENT *e = (RENT *)(d + 1);
    u32 n = d->NumberOfNamedEntries + d->NumberOfIdEntries, i, k;
    u16 try_[5];
    if (!n)
        return 0;
    try_[0] = (u16)lang;
    try_[1] = (u16)GetUserDefaultLangID();
    try_[2] = try_[1] & 0x3FF;
    try_[3] = 0;
    try_[4] = 0x409;
    for (k = lang ? 0 : 1; k < 5; k++)
        for (i = 0; i < n; i++)
            if (e[i].Name == try_[k])
                return e[i].OffsetToData;
    return e[0].OffsetToData;
}
static u32 res_root(HMODULE h)
{
    struct mod *m = mod_of(h);
    if (!m || (m->flags & MF_BRIDGE) || !DIR(m->base, 2).VirtualAddress) {
        err(m ? ERROR_RESOURCE_DATA_NOT_FOUND : ERROR_INVALID_HANDLE);
        return 0;
    }
    return m->base + DIR(m->base, 2).VirtualAddress;
}
#define SUB(o) ((RDIR *)(root + ((o) & 0x7FFFFFFFUL)))
K32 HRSRC WINAPI FindResourceExA(HMODULE h, LPCSTR type, LPCSTR name, WORD lang)
{
    u32 root = res_root(h), o;
    if (!root)
        return 0;
    if (!(o = res_dir(root, (RDIR *)root, type))) {
        err(ERROR_RESOURCE_TYPE_NOT_FOUND);
        return 0;
    }
    if (!(o = res_dir(root, SUB(o), name)) || ((o & 0x80000000UL) && !(o = res_lang(SUB(o), lang)))) {
        err(ERROR_RESOURCE_NAME_NOT_FOUND);
        return 0;
    }
    return (HRSRC)(root + o);           /* IMAGE_RESOURCE_DATA_ENTRY      */
}
K32 HRSRC WINAPI FindResourceA(HMODULE h, LPCSTR name, LPCSTR type)
{
    return FindResourceExA(h, type, name, 0);
}
K32 HGLOBAL WINAPI LoadResource(HMODULE h, HRSRC r)
{
    struct mod *m = r ? mod_at((u32)r) : 0;
    (void)h;
    if (!m) {
        err(ERROR_INVALID_HANDLE);
        return 0;
    }
    return (HGLOBAL)(m->base + ((IMAGE_RESOURCE_DATA_ENTRY *)r)->OffsetToData);
}
K32 LPVOID WINAPI LockResource(HGLOBAL h) { return h; }
K32 BOOL WINAPI FreeResource(HGLOBAL h) { (void)h; return FALSE; }
K32 DWORD WINAPI SizeofResource(HMODULE h, HRSRC r)
{
    (void)h;
    if (!r) {
        err(ERROR_INVALID_HANDLE);
        return 0;
    }
    return ((IMAGE_RESOURCE_DATA_ENTRY *)r)->Size;
}
K32 BOOL WINAPI EnumResourceNamesA(HMODULE h, LPCSTR type, ENUMRESNAMEPROCA fn, LONG_PTR p)
{
    u32 root = res_root(h), o, n;
    RENT *e;
    char b[128];
    if (!root)
        return FALSE;
    if (!(o = res_dir(root, (RDIR *)root, type)))
        return fail(ERROR_RESOURCE_TYPE_NOT_FOUND);
    e = (RENT *)(SUB(o) + 1);
    for (n = SUB(o)->NumberOfNamedEntries + SUB(o)->NumberOfIdEntries; n--; e++) {
        char *s = (char *)(u32)e->Name;
        if (e->Name & 0x80000000UL) {
            u16 *w = (u16 *)(root + (e->Name & 0x7FFFFFFFUL));
            u32 i;
            for (i = 0; i < w[0] && i < sizeof(b) - 1; i++)
                b[i] = (char)w2a(w[i + 1], cp_tab(CP_ACP));
            b[i] = 0;
            s = b;
        }
        if (!fn(h, type, s, p))
            break;
    }
    return TRUE;
}
