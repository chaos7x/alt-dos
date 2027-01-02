/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - WINFILE auf der FAPI32: Dateien, Texte, Ressourcen, Ziehen
 *
 * Alles, was der Quelltext von Microsoft an Aufrufen erwartet und die FAPI32
 * anders macht, siehe wf32.h. */
#include "winfile.h"
#include "nk.h"

/* --- Dateiaufrufe und Threads ----------------------------------------------
 * Die FAPI32 benutzt eigene Puffer, es darf also immer nur ein Thread darin sein.
 * Ein Nebenthread laesst waehrend des Aufrufs die Fenster los, sonst stuende das
 * Programm, solange eine Diskette anlaeuft. Der erste Thread behaelt sie: mitten
 * in seinen Funktionen darf sich nichts aendern. */
static int32_t fs_lock = -1;
static const void *first_thread;
static BOOL aside;                      /* wer fs_lock hat, hat die Fenster losgelassen */
static DWORD last;
static int fs_out(DWORD r);

static void fs_in(void)
{
    if (fs_lock < 0)
        return;                         /* noch kein Nebenthread */
    BOOL a = GuiSelf() != first_thread;
    if (a)
        GuiLeave();
    nk4(NK_WAIT, &fs_lock, 1, NKW_ANY, -1);
    aside = a;
}
static int fs_out(DWORD r)              /* Ergebnis der FAPI -> 1 = gut */
{
    if (fs_lock >= 0) {
        BOOL a = aside;                 /* GuiSelf nennt jetzt evtl. einen anderen */
        nk2(NK_SIGNAL, fs_lock, 0);
        if (a)
            GuiEnter();
    }
    last = FAPI_FAILED(r) ? (DWORD)FAPI_ERRNO(r) : 0;
    return !last;
}
DWORD GetLastError(void) { return last; }
void SetLastError(DWORD e) { last = e; }

HANDLE CreateThread(void *sec, DWORD stack, LPTHREAD_START_ROUTINE f, void *arg, DWORD fl, DWORD *id)
{
    unsigned h;
    (void)sec, (void)fl;
    if (fs_lock < 0) {
        first_thread = GuiSelf();
        fs_lock = nk2(NK_CREATE, NKO_MUTEX, 0);
    }
    h = GuiThread(f, arg, stack ? stack : 32768);
    if (id)
        *id = h;
    return FAPI_FAILED(h) ? 0 : (HANDLE)(uintptr_t)h;
}
void EnterCriticalSection(CRITICAL_SECTION *c)
{
    const void *me = GuiSelf();
    while (c->who && c->who != me) {
        GuiLeave();
        nk4(NK_WAIT, 0, 0, NKW_ANY, 5);
        GuiEnter();
    }
    c->who = (void *)me;
    c->n++;
}
void LeaveCriticalSection(CRITICAL_SECTION *c)
{
    if (!--c->n)
        c->who = 0;
}
#define H(h) ((int32_t)(intptr_t)(h))
HANDLE CreateEvent(void *sec, BOOL manual, BOOL set, const char *name)
{
    int32_t h = nk2(NK_CREATE, manual ? NKO_EVENT : NKO_EVENT_AUTO, set);
    (void)sec, (void)name;
    return h < 0 ? 0 : (HANDLE)(intptr_t)h;
}
BOOL SetEvent(HANDLE h) { return nk2(NK_SIGNAL, H(h), 0) >= 0; }
BOOL ResetEvent(HANDLE h) { return nk1(NK_RESET, H(h)) >= 0; }
BOOL CloseHandle(HANDLE h) { return nk1(NK_CLOSE, H(h)) >= 0; }
DWORD WaitForSingleObject(HANDLE h, DWORD ms)
{
    int32_t k = H(h);
    return GuiWait(&k, 1, ms, FALSE) >= 0 ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}
DWORD MsgWaitForMultipleObjects(DWORD n, HANDLE *h, BOOL all, DWORD ms, DWORD mask)
{
    int32_t k[8];
    int r;
    DWORD i;
    (void)all, (void)mask;
    for (i = 0; i < n && i < 8; i++)
        k[i] = H(h[i]);
    r = GuiWait(k, i, ms, TRUE);
    return r < 0 ? WAIT_TIMEOUT : (DWORD)r;
}

/* --- Dateien ----------------------------------------------------------------- */

struct find { unsigned h; char mask[1]; };      /* mask leer: nur diese eine Datei */

static BOOL match(const char *m, const char *s)
{
    for (; *m; m++, s++) {
        if (*m == '*') {
            while (*m == '*')
                m++;
            if (!*m || !lstrcmp(m, ".*"))       /* "*.*" ist alles */
                return TRUE;
            for (; *s; s++)
                if (match(m, s))
                    return TRUE;
            return m[0] == '.' && !m[1];        /* "*." */
        }
        if (!*s)
            return m[0] == '.' && (!m[1] || (m[1] == '*' && !m[2]));
        if (*m != '?' && lib_up(*m) != lib_up(*s))
            return FALSE;
    }
    return !*s;
}
static void give(WIN32_FIND_DATA *d, const struct fapi_dirent *e, const char *name)
{
    d->dwFileAttributes = e->attr ? e->attr : FILE_ATTRIBUTE_NORMAL;
    d->ftLastWriteTime.dwLowDateTime = (DWORD)e->date << 16 | e->time;
    d->ftLastWriteTime.dwHighDateTime = 0;
    d->nFileSizeHigh = 0;
    d->nFileSizeLow = e->size;
    StrNCpy(d->cFileName, name, MAX_PATH);
    d->cAlternateFileName[0] = 0;
}
BOOL FindNextFile(HANDLE h, WIN32_FIND_DATA *d)
{
    struct find *f = h;
    struct fapi_dirent e;
    if (!f->mask[0]) {
        last = ERROR_NO_MORE_FILES;
        return FALSE;
    }
    do {
        fs_in();
        if (!fs_out(DosFindNext(f->h, &e)))
            return FALSE;
    } while (!match(f->mask, e.name));
    give(d, &e, e.name);
    return TRUE;
}
HANDLE FindFirstFile(const char *name, WIN32_FIND_DATA *d)
{
    char dir[MAX_PATH];
    const char *s, *m = name;
    struct fapi_dirent e;
    struct find *f;
    unsigned h;
    BOOL wild = FALSE;
    for (s = name; *s; s++) {
        if (*s == '\\' || *s == '/' || *s == ':')
            m = s + 1;
        wild |= *s == '*' || *s == '?';
    }
    f = GuiAlloc((unsigned)(sizeof *f + lib_len(m)));
    if (!f) {
        last = ERROR_NOT_ENOUGH_MEMORY;
        return INVALID_HANDLE_VALUE;
    }
    if (!wild) {
        fs_in();
        if (!fs_out(DosQPathInfo(name, &e)))
            goto bad;
        give(d, &e, m);
        return f;
    }
    lstrcpy(f->mask, m);
    StrNCpy(dir, name, (int)(m - name) + 1);
    h = lib_len(dir);
    if (h > 3)
        dir[h - 1] = 0;
    fs_in();
    if (!fs_out(DosFindFirst(dir, &h, &e))) {
        if (last == ERROR_NO_MORE_FILES)
            last = ERROR_FILE_NOT_FOUND;
        goto bad;
    }
    f->h = h;
    if (match(f->mask, e.name)) {
        give(d, &e, e.name);
        return f;
    }
    if (FindNextFile(f, d))
        return f;
    if (last == ERROR_NO_MORE_FILES)
        last = ERROR_FILE_NOT_FOUND;
    DosFindClose(h);
bad:
    GuiFree(f);
    return INVALID_HANDLE_VALUE;
}
BOOL FindClose(HANDLE h)
{
    struct find *f = h;
    if (f->mask[0])
        DosFindClose(f->h);
    GuiFree(f);
    return TRUE;
}
DWORD GetFileAttributes(const char *name)
{
    struct fapi_dirent e;
    fs_in();
    if (!fs_out(DosQPathInfo(name, &e)))
        return INVALID_FILE_ATTRIBUTES;
    return e.attr ? e.attr : FILE_ATTRIBUTE_NORMAL;
}
BOOL SetFileAttributes(const char *name, DWORD a)
{
    struct fapi_finfo fi = { 1, (unsigned short)(a & 0x27), 0, 0 };
    fs_in();
    return fs_out(DosSetFInfo(name, &fi));
}
BOOL DeleteFile(const char *name) { fs_in(); return fs_out(DosDelete(name)); }
BOOL RemoveDirectory(const char *name) { fs_in(); return fs_out(DosRmDir(name)); }
BOOL CreateDirectory(const char *name, void *sec)
{
    (void)sec;
    fs_in();
    if (fs_out(DosMkDir(name)))
        return TRUE;
    if (last == ERROR_FILE_EXISTS)
        last = ERROR_ALREADY_EXISTS;
    return FALSE;
}
BOOL CreateDirectoryEx(const char *like, const char *name, void *sec)
{
    (void)like;
    return CreateDirectory(name, sec);
}
static BOOL sure;
/* Gibt es das Ziel schon, entsteht die Kopie daneben und tritt erst fertig an
 * seine Stelle: ein Abbruch oder eine volle Platte kostet die alte Datei nicht. */
BOOL CopyFile(const char *from, const char *to, BOOL keep)
{
    char tmp[MAX_PATH + 14];
    const char *neu = to;
    enum { SIZE_ = 32768 };
    struct fapi_dirent e;
    struct fapi_finfo fi;
    unsigned a = 0, b = 0, n, r;
    char *buf = GuiAlloc(SIZE_);
    if (!buf) {
        last = ERROR_NOT_ENOUGH_MEMORY;
        return FALSE;
    }
    fs_in();
    r = DosQPathInfo(from, &e);
    if (!r && !DosQPathInfo(to, &(struct fapi_dirent){ 0 })) {
        n = (unsigned)lstrlen(to);
        if (keep || n > MAX_PATH)
            r = FAPI_ERR_EXIST;
        while (n && to[n - 1] != '\\' && to[n - 1] != ':')
            n--;
        if (!r) {
            memcpy(tmp, to, n);
            lstrcpy(tmp + n, "WF$COPY$.TMP");
            neu = tmp;
        }
    }
    if (!r)
        r = FAPI_FAILED(a = DosOpen(from)) ? a : 0;
    if (!fs_out(r)) {
        GuiFree(buf);
        return FALSE;
    }
    fs_in();
    b = DosCreate(neu);
    r = FAPI_FAILED(b) ? b : 0;
    fs_out(r);
    if (!r) {
        do {                            /* zwischendurch kommen die Fenster dran */
            fs_in();
            n = DosRead(a, buf, SIZE_);
            r = FAPI_FAILED(n) ? n : 0;
            if (!r && n) {
                unsigned w = DosWrite(b, buf, n);
                r = FAPI_FAILED(w) ? w : w < n ? FAPI_ERR_FULL : 0;
            }
            fs_out(r);
        } while (!r && n);
    }
    fs_in();
    DosClose(a);
    if (!FAPI_FAILED(b)) {
        /* geschrieben wird verzoegert: erst fragen, dann Altes loeschen */
        if (!r && (sure || neu != to))
            r = DosBufReset(b);
        n = DosClose(b);
        r = r ? r : FAPI_FAILED(n) ? n : 0;
        if (r)
            DosDelete(neu);             /* nichts Halbes stehen lassen */
        else {
            fi.mask = 3;
            fi.attr = e.attr & 0x27;
            fi.date = e.date;
            fi.time = e.time;
            DosSetFInfo(neu, &fi);
            if (neu != to) {
                r = DosDelete(to);
                r = r ? r : DosMove(neu, to);
                if (r && !DosQPathInfo(to, &(struct fapi_dirent){ 0 }))
                    DosDelete(neu);
            }
        }
    }
    GuiFree(buf);
    return fs_out(r);
}
/* wie bei NT auch auf ein anderes Laufwerk; Verzeichnisse zerlegt der Aufrufer */
BOOL MoveFile(const char *from, const char *to)
{
    BOOL r;
    fs_in();
    if (fs_out(DosMove(from, to)))
        return TRUE;
    if (last != ERROR_NOT_SAME_DEVICE)
        return FALSE;
    if (GetFileAttributes(from) & ATTR_DIR) {
        last = ERROR_NOT_SAME_DEVICE;
        return FALSE;
    }
    sure = TRUE;                        /* erst auf der Platte, dann die Quelle weg */
    r = CopyFile(from, to, TRUE);
    sure = FALSE;
    return r && DeleteFile(from);
}
BOOL SetCurrentDirectory(const char *name)
{
    unsigned r;
    fs_in();
    r = DosChDir(name);
    if (!r && name[0] && name[1] == ':')
        r = DosSelectDisk((unsigned)(lib_up(name[0]) - 'A'));
    return fs_out(r);
}
DWORD GetCurrentDirectory(DWORD n, char *buf)
{
    char t[FAPI_PATHLEN + 4];
    fs_in();
    fs_out(DosQCurDir(t));
    StrNCpy(buf, t, (int)n);
    return lib_len(buf);
}
DWORD GetFullPathName(const char *name, DWORD n, char *buf, char **file)
{
    char t[FAPI_PATHLEN + 4], *s, *o;
    unsigned d;
    if (name[0] && name[1] == ':') {
        d = (unsigned)(lib_up(name[0]) - 'A');
        name += 2;
    } else
        d = DosQCurDisk();
    t[0] = (char)('A' + d);
    t[1] = ':';
    t[2] = '\\';
    t[3] = 0;
    if (*name != '\\' && *name != '/') {
        fs_in();
        fs_out(DosQCurDirD(d, t));
    }
    o = t + lib_len(t);
    while (*name) {                     /* Stueck fuer Stueck, "." und ".." gleich weg */
        const char *e;
        unsigned k;
        while (*name == '\\' || *name == '/')
            name++;
        for (e = name; *e && *e != '\\' && *e != '/'; e++)
            ;
        k = (unsigned)(e - name);
        if (k == 2 && name[0] == '.' && name[1] == '.') {
            while (o > t + 3 && *--o != '\\')
                ;
        } else if (k && !(k == 1 && *name == '.')) {
            if (o - t + k + 2 > MAX_PATH) {
                last = ERROR_FILENAME_EXCED_RANGE;
                return 0;
            }
            if (o > t + 3)
                *o++ = '\\';
            memcpy(o, name, k);
            o += k;
        }
        *o = 0;
        name = e;
    }
    StrNCpy(buf, t, (int)n);
    if (file) {
        for (s = *file = buf; *s; s++)
            if (*s == '\\')
                *file = s + 1;
    }
    return lib_len(t);
}

/* --- Laufwerke ----------------------------------------------------------------- */

#define DRV(root) ((unsigned)(lib_up((root)[0]) - 'A'))
UINT GetDriveType(const char *root)
{
    struct fapi_fsinfo f;
    fs_in();
    if (!fs_out(DosQFSInfo(DRV(root), &f)))
        return DRIVE_NO_ROOT_DIR;
    return f.flags & FSI_REMOTE ? DRIVE_REMOTE : f.bsize == 2048 ? DRIVE_CDROM :
           f.flags & (FSI_REMOVABLE | FSI_REMDISK) ? DRIVE_REMOVABLE : DRIVE_FIXED;
}
BOOL GetVolumeInformation(const char *root, char *vol, DWORD nvol, DWORD *serial, DWORD *maxname,
                          DWORD *flags, char *fs, DWORD nfs)
{
    struct fapi_fsinfo f;
    struct fapi_label l;
    unsigned r;
    fs_in();
    r = DosQFSInfo(DRV(root), &f);
    if (!r && f.flags & FSI_NOMEDIA)
        r = FAPI_ERR_NOTREADY;
    if (!r)
        r = DosLabel(DRV(root), &l, 0);
    if (!fs_out(r)) {
        if (r == FAPI_ERR_NOFS)
            last = ERROR_UNRECOGNIZED_VOLUME;
        return FALSE;
    }
    StrNCpy(vol, l.label, (int)nvol);
    *serial = l.serial;
    *maxname = 255;
    *flags = FS_CASE_IS_PRESERVED;
    StrNCpy(fs, f.fsname, (int)nfs);
    return TRUE;
}
BOOL wf_space(int drive, long long *free, long long *total)
{
    struct fapi_fsinfo f;
    unsigned long p[2];
    unsigned r;
    *free = *total = 0;
    fs_in();
    r = DosFreeSpaceKB((unsigned)drive, p);
    if (!r)
        r = DosQFSInfo((unsigned)drive, &f);
    if (!fs_out(r))
        return FALSE;
    *free = (long long)p[1] << 10;
    *total = (long long)f.sectors << 9;
    return TRUE;
}
BOOL wf_can_eject(int drive)
{
    struct nk_volinfo v;
    return !nk2(NK_VOLINFO, 'A' + drive, &v) && v.flags & NKV_EJECT;
}
unsigned wf_eject(int drive)
{
    unsigned r;
    fs_in();
    r = DosEject((unsigned)drive);
    fs_out(r);
    return r;
}
DWORD wf_label(int drive, const char *neu)
{
    struct fapi_label l;
    fs_in();
    fs_out(DosLabel((unsigned)drive, &l, neu));
    return last;
}

/* --- Einstellungen und Programme: auch das sind Dateiaufrufe --- */
int wf_getini(const char *file, const char *sec, const char *key, const char *def, char *buf, int n)
{
    int r;
    fs_in();
    r = GuiGetProfile(file, sec, key, def, buf, n);
    fs_out(0);
    return r;
}
int wf_getint(const char *file, const char *sec, const char *key, int def)
{
    int r;
    fs_in();
    r = (int)GuiGetProfileInt(file, sec, key, def);
    fs_out(0);
    return r;
}
BOOL wf_setini(const char *file, const char *sec, const char *key, const char *val)
{
    BOOL r;
    fs_in();
    r = GuiWriteProfile(file, sec, key, val);
    fs_out(0);
    return r;
}
const char *wf_cmdline(void)
{
    static char b[FAPI_ARGLEN];
    char *p = b;
    DosGetArgs(b);
    while (*p == ' ')
        p++;
    return p;
}
void wf_nogui(void)
{
    puts("WINFILE braucht die grafische Oberfl\x84" "che: GUI starten.\r\n");
    DosExit(1);
}

/* --- Texte (CP437) --------------------------------------------------------------- */

char *lstrcpy(char *d, const char *s)
{
    char *o = d;
    while ((*d++ = *s++))
        ;
    return o;
}
char *lstrcat(char *d, const char *s) { lstrcpy(d + lib_len(d), s); return d; }
int lstrcmp(const char *a, const char *b)
{
    for (; *a && *a == *b; a++, b++)
        ;
    return (BYTE)*a - (BYTE)*b;
}
int lstrcmpi(const char *a, const char *b)
{
    for (; *a && lib_up(*a) == lib_up(*b); a++, b++)
        ;
    return (BYTE)lib_up(*a) - (BYTE)lib_up(*b);
}
int wf_lower(int c)
{
    static const char up[] = "\x80\x8E\x8F\x90\x92\x99\x9A\xA5", lo[] = "\x87\x84\x86\x82\x91\x94\x81\xA4";
    int i;
    if (c >= 'A' && c <= 'Z')
        return c + 32;
    for (i = 0; up[i]; i++)
        if ((char)c == up[i])
            return lo[i];
    return c;
}
char *CharUpper(char *s) { CharUpperBuff(s, lib_len(s)); return s; }
void CharUpperBuff(char *s, unsigned n)
{
    for (; n--; s++)
        *s = lib_up(*s);
}
char *CharLower(char *s)
{
    char *o = s;
    for (; *s; s++)
        *s = (char)wf_lower(*s);
    return o;
}
char *StrChr(const char *s, int c)
{
    for (; *s; s++)
        if (*s == (char)c)
            return (char *)s;
    return 0;
}
char *StrRChr(const char *s, const char *end, int c)
{
    const char *r = 0;
    for (; *s && s != end; s++)
        if (*s == (char)c)
            r = s;
    return (char *)r;
}
void StrNCpy(char *d, const char *s, int n)     /* endet immer mit 0 */
{
    if (n <= 0)
        return;
    while (--n && *s)
        *d++ = *s++;
    *d = 0;
}
int atoi(const char *s)
{
    int v = 0, neg = 0;
    while (*s == ' ')
        s++;
    if (*s == '-') {
        neg = 1;
        s++;
    }
    while (*s >= '0' && *s <= '9')
        v = v * 10 + *s++ - '0';
    return neg ? -v : v;
}
void wf_move(void *d, const void *s, unsigned n)
{
    char *a = d;
    const char *b = s;
    if (a <= b || a >= b + n)
        while (n--)
            *a++ = *b++;
    else
        while (n--)
            a[n] = b[n];
}
int wvsprintf(char *d, const char *f, __builtin_va_list a)
{
    char *o = d;
    for (; *f; f++) {
        char t[12], pad = ' ';
        const char *s;
        int w = 0, left = 0, n, neg = 0;
        unsigned v, base = 10;
        if (*f != '%') {
            *d++ = *f;
            continue;
        }
        f++;
        if (*f == '-') {
            left = 1;
            f++;
        }
        if (*f == '0')
            pad = *f++;
        while (*f >= '0' && *f <= '9')
            w = w * 10 + *f++ - '0';
        if (*f == 'l')
            f++;
        switch (*f) {
        case 'c':
            t[0] = (char)__builtin_va_arg(a, int);
            s = t;
            n = 1;
            break;
        case 's':
            s = __builtin_va_arg(a, const char *);
            s = s ? s : "";
            n = (int)lib_len(s);
            break;
        case 'x':
        case 'X':
            base = 16;                  /* und weiter */
        case 'd':
        case 'u':
            v = __builtin_va_arg(a, unsigned);
            if (*f == 'd' && (int)v < 0) {
                neg = 1;
                v = -v;
            }
            n = sizeof t;
            do
                t[--n] = "0123456789ABCDEF"[v % base];
            while (v /= base);
            if (neg)
                t[--n] = '-';
            s = t + n;
            n = (int)sizeof t - n;
            break;
        default:                        /* %% */
            *d++ = *f;
            if (!*f)
                return (int)(d - 1 - o);
            continue;
        }
        for (; !left && w > n; w--)
            *d++ = pad;
        memcpy(d, s, (unsigned)n);
        d += n;
        for (; w > n; w--)
            *d++ = ' ';
    }
    *d = 0;
    return (int)(d - o);
}
int wsprintf(char *d, const char *f, ...)
{
    __builtin_va_list a;
    int n;
    __builtin_va_start(a, f);
    n = wvsprintf(d, f, a);
    __builtin_va_end(a);
    return n;
}
int wf_error(DWORD e, char *d, int n)
{
    static const struct { short e; const char *s; } t[] = {
        { 1, "Diese Funktion gibt es hier nicht." },
        { 2, "Die Datei wurde nicht gefunden." },
        { 3, "Der Pfad wurde nicht gefunden." },
        { 5, "Der Zugriff wurde verweigert." },
        { 8, "Der Arbeitsspeicher reicht nicht aus." },
        { 15, "Dieses Laufwerk gibt es nicht." },
        { 16, "Das aktuelle Verzeichnis kann nicht entfernt werden." },
        { 17, "Das geht nur innerhalb eines Laufwerks." },
        { 19, "Der Datentr\x84ger ist schreibgesch\x81tzt." },
        { 21, "Das Laufwerk ist nicht bereit." },
        { 26, "Der Datentr\x84ger ist nicht formatiert." },
        { 29, "Beim Schreiben auf den Datentr\x84ger ist ein Fehler aufgetreten." },
        { 30, "Beim Lesen vom Datentr\x84ger ist ein Fehler aufgetreten." },
        { 32, "Die Datei wird gerade benutzt." },
        { 33, "Das Laufwerk ist gesperrt." },
        { 80, "Die Datei gibt es schon." },
        { 87, "Eine Angabe ist falsch." },
        { 112, "Auf dem Datentr\x84ger ist nicht genug Platz." },
        { 123, "Der Name ist ung\x81ltig." },
        { 145, "Das Verzeichnis ist nicht leer." },
        { 183, "Das Verzeichnis gibt es schon." },
        { 206, "Der Name ist zu lang." },
        { 1005, "Der Datentr\x84ger ist nicht formatiert." },
    };
    unsigned i;
    for (i = 0; i < COUNTOF(t); i++)
        if ((DWORD)t[i].e == e) {
            StrNCpy(d, t[i].s, n);
            return lstrlen(d);
        }
    if (n < 32)
        return 0;
    return wsprintf(d, "Fehler Nr. %u.", (unsigned)e);
}

/* --- Ressourcen: wfres.c, von mkres.py aus wfres.rc --- */
static const void *res(unsigned type, unsigned id, unsigned *n)
{
    const struct wf_res *r;
    for (r = wf_restab; r->p; r++)
        if (r->type == type && r->id == id) {
            if (n)
                *n = r->n;
            return r->p;
        }
    return 0;
}
int LoadString(HINSTANCE i, unsigned id, char *d, int n)
{
    const struct wf_str *s;
    (void)i;
    *d = 0;
    for (s = wf_strtab; s->s; s++)
        if (s->id == id) {
            StrNCpy(d, s->s, n);
            break;
        }
    return lstrlen(d);
}
const void *wf_bitmap(unsigned id) { return res(WFR_BITMAP, id, 0); }
HICON wf_icon(unsigned id) { return (HICON)(uintptr_t)res(WFR_ICON, id, 0); }
const void *wf_menu(unsigned id) { return res(WFR_MENU, id, 0); }
HWND wf_dialog(unsigned id, HWND owner, WNDPROC p, LPARAM param)
{
    return GuiCreateDialog(res(WFR_DIALOG, id, 0), owner, (GUIPROC)p, (DWORD)param);
}
int wf_dialogbox(unsigned id, HWND owner, WNDPROC p, LPARAM param)
{
    unsigned n;
    const void *t = res(WFR_DIALOG, id, &n);
    return GuiDialogBox(t, n, owner, (GUIPROC)p, (DWORD)param);
}

/* --- Fenster --- */
HWND wf_active(void)
{
    return (HWND)LOWORD(GuiSendMessage(hwndMDIClient, WM_MDIGETACTIVE, 0, 0));
}
void wf_client_rect(HWND h, RECT *r)    /* ohne Werkzeugleiste und Statuszeile */
{
    RECT t;
    GetClientRect(h, r);
    if (bToolbar && hwndToolbar) {
        GetClientRect(hwndToolbar, &t);
        r->top += t.bottom;
    }
    if (bStatusBar && hwndStatus) {
        GetClientRect(hwndStatus, &t);
        r->bottom -= t.bottom;
    }
}
DWORD wf_color(HDC d, DWORD c, int ground)
{
    static DWORD was[2] = { 0, 0xFFFFFF };      /* je Zeichenfolge gesetzt und zurueckgesetzt */
    DWORD o = was[ground];
    was[ground] = c;
    if (ground)
        GuiSetBkColor(d, c);
    else
        GuiSetTextColor(d, c);
    return o;
}
HFONT wf_font(int h, int weight, int italic, const char *face)
{
    LOGFONT f;
    memset(&f, 0, sizeof f);
    f.lfHeight = (short)h;
    f.lfWeight = (short)weight;
    f.lfItalic = (BYTE)italic;
    StrNCpy(f.lfFaceName, face, sizeof f.lfFaceName);
    return GuiCreateFontIndirect(&f);
}

BOOL GetWindowPlacement(HWND h, WINDOWPLACEMENT *p)
{
    static const BYTE sw[] = { SW_SHOWNORMAL, SW_SHOWMINIMIZED, SW_SHOWMAXIMIZED };
    p->showCmd = sw[GuiGetNormalRect(h, &p->rcNormalPosition)];
    p->ptMinPosition.x = p->ptMinPosition.y = -1;
    return TRUE;
}
DWORD wf_ticks(void)
{
    uint64_t t;
    nk1(NK_CLOCK, &t);
    return (DWORD)(t >> 10);            /* fast Millisekunden, genau genug */
}

/* --- Ziehen: wie DragObject im USER von Windows 3.x ---
 * Das Ziel (sink) ist das Fenster unter dem Zeiger oder das naechste darueber, das
 * WM_QUERYDROPOBJECT mit etwas anderem als 0 beantwortet. */
/* Listen reichen die Fragen an ihr Elternfenster weiter und nennen dabei den
 * Eintrag unter dem Zeiger (-1 = keiner) */
static LRESULT drop_ask(HWND h, UINT m, WPARAM wp, DROPSTRUCT *d)
{
    char cls[12];
    RECT r;
    int i, n;
    GuiGetClassName(h, cls, sizeof cls);
    if (lstrcmpi(cls, "LISTBOX"))
        return SendMessage(h, m, wp, d);
    if (m != WM_DRAGSELECT || wp) {
        n = (int)SendMessage(h, LB_GETCOUNT, 0, 0);
        for (i = (int)SendMessage(h, LB_GETTOPINDEX, 0, 0); i < n; i++) {
            if (SendMessage(h, LB_GETITEMRECT, i, &r) == LB_ERR) {
                i = n;
                break;
            }
            if (PtInRect(&r, d->ptDrop))
                break;
        }
        d->dwControlData = i < n ? (DWORD)i : (DWORD)-1;
    }
    return SendMessage(GetParent(h), m, wp, d);
}
static HWND sink_at(DROPSTRUCT *d, POINT p, WPARAM nc)
{
    HWND h;
    for (h = GuiWindowFromPoint(p); h; h = GetParent(h)) {
        d->hwndSink = h;
        d->ptDrop = p;
        ScreenToClient(h, &d->ptDrop);
        if (drop_ask(h, WM_QUERYDROPOBJECT, nc, d))
            return h;
    }
    d->hwndSink = 0;
    return 0;
}
DWORD DragObject(HWND parent, HWND from, UINT fmt, DWORD data, HCURSOR cur)
{
    DROPSTRUCT d;
    HWND old = 0, now;
    MSG m;
    DWORD r = 0;
    POINT p;
    (void)parent, (void)cur;
    memset(&d, 0, sizeof d);
    d.hwndSource = from;
    d.wFmt = fmt;
    d.dwData = data;
    SetCapture(from);
    while (GetMessage(&m, 0, 0, 0)) {
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE)
            break;
        if (m.message != WM_MOUSEMOVE && m.message != WM_LBUTTONUP) {
            if (m.message < WM_KEYFIRST || m.message > WM_KEYLAST)
                DispatchMessage(&m);
            continue;
        }
        GetCursorPos(&p);
        now = sink_at(&d, p, 0);
        if (now != old) {
            DROPSTRUCT o = d;
            if (old) {
                o.hwndSink = old;
                drop_ask(old, WM_DRAGSELECT, 0, &o);
            }
            if (now)
                drop_ask(now, WM_DRAGSELECT, 1, &d);
            old = now;
        }
        if (now)
            drop_ask(now, WM_DRAGMOVE, 0, &d);
        SendMessage(from, WM_DRAGLOOP, now != 0, &d);
        if (m.message == WM_LBUTTONUP) {
            ReleaseCapture();
            if (now)
                r = (DWORD)drop_ask(now, WM_DROPOBJECT, 0, &d);
            return r;
        }
    }
    ReleaseCapture();
    if (old)
        drop_ask(old, WM_DRAGSELECT, 0, &d);
    return 0;
}
