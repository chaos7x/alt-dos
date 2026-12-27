/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s/Windows 95, Stufe C3 (docs/WIN32S.md, "Threads"): Threads, Warten,
 * Ereignisse, Mutexe, Semaphoren, kritische Abschnitte, Thread-Speicher,
 * Nachrichten zwischen Threads, Unterbrechen. Schreibt W32TTEST.LOG;
 * tests/win32/soll-t.txt ist dieselbe Datei aus Wine 9.0 (vergleich.py).
 */
#include <windows.h>

static HANDLE lf;
static void __cdecl val(const char *f, ...)
{
    char b[900];
    DWORD n, e = GetLastError();
    va_list a;
    va_start(a, f);
    wvsprintfA(b, f, a);
    va_end(a);
    lstrcatA(b, "\r\n");
    WriteFile(lf, b, lstrlenA(b), &n, 0);
    OutputDebugString(b);               /* nach einem Haenger in GUI.LOG  */
    SetLastError(e);
}
static HANDLE go(LPTHREAD_START_ROUTINE f, void *p, DWORD fl)
{
    DWORD id;
    return CreateThread(0, 0, f, p, fl, &id);
}
static void join(HANDLE h)
{
    if (WaitForSingleObject(h, 20000))
        val("join: Zeit um");
    CloseHandle(h);
}
static DWORD all(DWORD n, HANDLE *h) { return WaitForMultipleObjects(n, h, TRUE, 30000); }
static HANDLE ev1, ev2, mtx, sem;
static volatile LONG num, stop;

/* ---- Anfang und Ende ---- */
static DWORD WINAPI t_ret(LPVOID p) { SetLastError(77); return (DWORD)p + 1; }
static DWORD WINAPI t_exit(LPVOID p) { ExitThread((DWORD)p * 2); return 0; }
static DWORD WINAPI t_wait(LPVOID p) { WaitForSingleObject(ev1, 20000); return (DWORD)p; }
static DWORD WINAPI t_count(LPVOID p) { InterlockedIncrement((LONG *)&num); (void)p; return 0; }
static DWORD WINAPI t_id(LPVOID p) { *(DWORD *)p = GetCurrentThreadId(); return GetCurrentProcessId(); }
static void start(void)
{
    HANDLE h, h2;
    DWORD id = 0, rc = 0, x = 0, r;
    int i;
    SetLastError(5);
    h = CreateThread(0, 0, t_ret, (LPVOID)41, 0, &id);
    val("CreateThread %d %d", h != 0, id != 0 && id != GetCurrentThreadId());
    val("Warten %u", WaitForSingleObject(h, 20000));
    r = GetExitCodeThread(h, &rc);
    val("Ergebnis %u %u, Fehler bleibt %u", r, rc, GetLastError());
    val("nochmal %u", WaitForSingleObject(h, 0));
    CloseHandle(h);
    h = go(t_exit, (LPVOID)21, 0);
    WaitForSingleObject(h, 20000);
    GetExitCodeThread(h, &rc);
    val("ExitThread %u", rc);
    CloseHandle(h);
    h = CreateThread(0, 0, t_id, &x, 0, &id);
    WaitForSingleObject(h, 20000);
    GetExitCodeThread(h, &rc);
    val("Kennung %d, Prozess %d", x == id, rc == GetCurrentProcessId());
    CloseHandle(h);
    ResetEvent(ev1);
    h = go(t_wait, (LPVOID)7, 0);
    GetExitCodeThread(h, &rc);
    val("laeuft %u, Warten %u", rc, WaitForSingleObject(h, 50));
    r = DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &h2, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CloseHandle(h);
    SetEvent(ev1);
    val("zweiter Griff %u, Warten %u", r, WaitForSingleObject(h2, 20000));
    GetExitCodeThread(h2, &rc);
    val("Ergebnis %u", rc);
    CloseHandle(h2);
    num = 0;
    h = go(t_count, 0, CREATE_SUSPENDED);
    Sleep(60);
    val("angehalten %d", num);
    val("SuspendThread %u", SuspendThread(h));
    val("ResumeThread %u", ResumeThread(h));
    Sleep(60);
    val("weiter angehalten %d", num);
    val("ResumeThread %u", ResumeThread(h));
    r = WaitForSingleObject(h, 20000);
    val("Warten %u, %d", r, num);
    CloseHandle(h);
    ResetEvent(ev1);
    h = go(t_wait, 0, 0);
    val("Vorrang %d %d", GetThreadPriority(h), GetThreadPriority(GetCurrentThread()));
    val("SetThreadPriority %d", SetThreadPriority(h, THREAD_PRIORITY_BELOW_NORMAL));
    val("Vorrang %d", GetThreadPriority(h));
    val("TerminateThread %d", TerminateThread(h, 99));
    val("Warten %u", WaitForSingleObject(h, 20000));
    GetExitCodeThread(h, &rc);
    val("Ergebnis %u", rc);
    CloseHandle(h);
    num = 0;
    for (i = 0; i < 60; i++)            /* Plaetze werden wieder frei     */
        CloseHandle(go(t_count, 0, 0));
    for (i = 0; i < 100 && num < 60; i++)
        Sleep(20);
    val("60 nacheinander: %d", num);
    r = GetExitCodeThread((HANDLE)0x7770, &rc);
    val("falscher Griff %u %u", r, GetLastError());
    r = DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h, 0, FALSE,
                        DUPLICATE_SAME_ACCESS);
    val("eigener Griff %u %d, Warten %u", r, h != GetCurrentThread(), WaitForSingleObject(h, 10));
    CloseHandle(h);
}

/* ---- Ereignisse ---- */
static DWORD WINAPI t_ev(LPVOID p)
{
    DWORD r = WaitForSingleObject(ev1, (DWORD)p);
    if (!r)
        InterlockedIncrement((LONG *)&num);
    return r;
}
static DWORD WINAPI t_later(LPVOID p) { Sleep(80); SetEvent((HANDLE)p); return 0; }
static void events(void)
{
    HANDLE t[3], h[3], a;
    DWORD r, rc, i, t0;
    ResetEvent(ev1);                    /* setzt sich selbst zurueck: einer */
    num = 0;
    for (i = 0; i < 3; i++)
        t[i] = go(t_ev, (LPVOID)400, 0);
    Sleep(100);
    SetEvent(ev1);
    WaitForMultipleObjects(3, t, TRUE, 20000);
    val("ein Ereignis weckt %d", num);
    for (i = r = 0; i < 3; i++) {
        GetExitCodeThread(t[i], &rc);
        r += rc;
        CloseHandle(t[i]);
    }
    val("Summe %u", r);
    a = ev1;
    ev1 = CreateEvent(0, TRUE, FALSE, 0);
    num = 0;
    for (i = 0; i < 3; i++)
        t[i] = go(t_ev, (LPVOID)20000, 0);
    Sleep(100);
    SetEvent(ev1);
    r = all(3, t);
    val("alle fertig %u, %d", r, num);
    for (i = 0; i < 3; i++)
        CloseHandle(t[i]);
    ResetEvent(ev1);
    num = 0;
    for (i = 0; i < 3; i++)
        t[i] = go(t_ev, (LPVOID)20000, 0);
    Sleep(100);
    val("PulseEvent %d", PulseEvent(ev1));
    r = all(3, t);
    val("alle fertig %u, %d", r, num);
    val("danach %u", WaitForSingleObject(ev1, 0));
    for (i = 0; i < 3; i++)
        CloseHandle(t[i]);
    CloseHandle(ev1);
    ev1 = a;
    for (i = 0; i < 3; i++)
        h[i] = CreateEvent(0, i == 2, FALSE, 0);
    SetEvent(h[1]);
    val("eins von drei %u", WaitForMultipleObjects(3, h, FALSE, 1000));
    val("nochmal %u", WaitForMultipleObjects(3, h, FALSE, 30));
    SetEvent(h[0]);
    SetEvent(h[2]);
    val("alle drei %u", WaitForMultipleObjects(3, h, TRUE, 30));
    val("nichts genommen %u", WaitForSingleObject(h[0], 0));
    SetEvent(h[0]);
    a = go(t_later, h[1], 0);
    val("alle drei spaeter %u", WaitForMultipleObjects(3, h, TRUE, 20000));
    val("danach %u %u %u", WaitForSingleObject(h[0], 0), WaitForSingleObject(h[1], 0), WaitForSingleObject(h[2], 0));
    join(a);
    a = go(t_later, h[1], 0);
    ResetEvent(h[2]);
    val("einer spaeter %u", WaitForMultipleObjects(3, h, FALSE, 20000));
    join(a);
    t0 = GetTickCount();
    WaitForSingleObject(h[0], 200);
    t0 = GetTickCount() - t0;
    val("Frist %d", t0 >= 190 && t0 < 1000);
    r = WaitForSingleObject((HANDLE)0x7770, 0);
    val("falscher Griff %X %u", r, GetLastError());
    for (i = 0; i < 3; i++)
        CloseHandle(h[i]);
}

/* ---- Mutexe ---- */
static DWORD WINAPI t_mtx(LPVOID p)
{
    DWORD r = WaitForSingleObject(mtx, (DWORD)p), e;
    if (r == WAIT_TIMEOUT) {
        r = ReleaseMutex(mtx);
        e = GetLastError();
        return 1000 + r * 10000 + e;
    }
    ReleaseMutex(mtx);
    return r;
}
static DWORD WINAPI t_keep(LPVOID p) { (void)p; return WaitForSingleObject(mtx, 20000); }
static DWORD rcof(HANDLE h)
{
    DWORD rc = 0;
    if (WaitForSingleObject(h, 20000))
        val("rcof: Zeit um");
    GetExitCodeThread(h, &rc);
    CloseHandle(h);
    return rc;
}
static void mutexes(void)
{
    HANDLE h;
    mtx = CreateMutex(0, TRUE, 0);
    val("nochmal %u", WaitForSingleObject(mtx, 0));
    val("fremder %u", rcof(go(t_mtx, (LPVOID)50, 0)));
    val("ReleaseMutex %d", ReleaseMutex(mtx));
    val("fremder %u", rcof(go(t_mtx, 0, 0)));
    h = go(t_mtx, (LPVOID)20000, 0);
    Sleep(60);
    val("ReleaseMutex %d", ReleaseMutex(mtx));
    val("fremder %u", rcof(h));
    val("frei %d", ReleaseMutex(mtx));
    val("Fehler %u", GetLastError());
    val("behaelt %u", rcof(go(t_keep, 0, 0)));
    val("verlassen %X", WaitForSingleObject(mtx, 1000));
    val("dann %X", WaitForSingleObject(mtx, 0));
    ReleaseMutex(mtx);
    ReleaseMutex(mtx);
    CloseHandle(mtx);
}

/* ---- Semaphoren und kritische Abschnitte ---- */
static CRITICAL_SECTION cs;
static volatile LONG inside, most, sum;
static DWORD WINAPI t_sem(LPVOID p)
{
    int i;
    (void)p;
    for (i = 0; i < 5; i++) {
        LONG n;
        WaitForSingleObject(sem, 20000);
        n = InterlockedIncrement((LONG *)&inside);
        EnterCriticalSection(&cs);
        if (n > most)
            most = n;
        LeaveCriticalSection(&cs);
        Sleep(5);
        InterlockedDecrement((LONG *)&inside);
        ReleaseSemaphore(sem, 1, 0);
    }
    return 0;
}
static DWORD WINAPI t_cs(LPVOID p)
{
    int i;
    LONG n;
    (void)p;
    for (i = 0; i < 40; i++) {
        EnterCriticalSection(&cs);
        EnterCriticalSection(&cs);
        n = sum;
        if (i % 4 == 0)
            Sleep(1);
        sum = n + 1;
        LeaveCriticalSection(&cs);
        LeaveCriticalSection(&cs);
    }
    return 0;
}
static void locks(void)
{
    HANDLE t[4];
    LONG old = -1;
    int i, r;
    InitializeCriticalSection(&cs);
    sem = CreateSemaphore(0, 0, 2, 0);
    val("leer %u", WaitForSingleObject(sem, 10));
    r = ReleaseSemaphore(sem, 3, &old);
    val("zu viel %d %u %d", r, GetLastError(), old);
    r = ReleaseSemaphore(sem, 2, &old);
    val("ReleaseSemaphore %d %d", r, old);
    for (i = 0; i < 4; i++)
        t[i] = go(t_sem, 0, 0);
    r = all(4, t);
    val("fertig %u, zugleich %d", r, most);
    for (i = 0; i < 4; i++)
        CloseHandle(t[i]);
    r = ReleaseSemaphore(sem, 1, &old);
    val("danach %d %u", r, GetLastError());
    CloseHandle(sem);
    for (i = 0; i < 4; i++)
        t[i] = go(t_cs, 0, 0);
    r = all(4, t);
    val("fertig %u, Summe %d", r, sum);
    for (i = 0; i < 4; i++)
        CloseHandle(t[i]);
}

/* Threads, die mitten im Warten beendet werden: niemand darf danach noch
   ihren Stapel lesen oder sie statt eines lebenden wecken */
static DWORD WINAPI t_wt(LPVOID p)
{
    HANDLE h[2];
    h[0] = mtx;
    h[1] = p;
    return WaitForMultipleObjects(2, h, FALSE, 20000);
}
static DWORD WINAPI t_wcs(LPVOID p) { EnterCriticalSection(&cs); LeaveCriticalSection(&cs); return (DWORD)p; }
static void killed(void)
{
    HANDLE a, b, e = CreateEvent(0, FALSE, FALSE, 0);
    DWORD rc = 0;
    int i;
    mtx = CreateEvent(0, TRUE, FALSE, 0);
    a = go(t_wt, e, 0);
    Sleep(50);
    val("beendet %d", TerminateThread(a, 7));
    b = go(t_wt, e, 0);
    for (i = 0; i < 10; i++)
        join(go(t_count, 0, 0));
    Sleep(50);
    SetEvent(e);
    val("lebender geweckt %u", WaitForSingleObject(b, 3000));
    GetExitCodeThread(b, &rc);
    val("durch %u", rc);
    CloseHandle(b);
    CloseHandle(a);
    EnterCriticalSection(&cs);
    a = go(t_wcs, 0, 0);
    Sleep(50);
    b = go(t_wcs, (void *)5, 0);
    Sleep(50);
    TerminateThread(a, 7);
    LeaveCriticalSection(&cs);
    val("Abschnitt frei %u", WaitForSingleObject(b, 3000));
    CloseHandle(b);
    CloseHandle(a);
    CloseHandle(e);
    CloseHandle(mtx);
}

/* ---- Speicher je Thread, Stapel, Ausnahmen ---- */
static DWORD tls;
static DWORD WINAPI t_tls(LPVOID p)
{
    DWORD a = (DWORD)TlsGetValue(tls), e;
    TlsSetValue(tls, p);
    SetLastError((DWORD)p);
    Sleep(30);
    e = GetLastError();
    return a * 100 + (TlsGetValue(tls) == p) * 10 + (e == (DWORD)p);
}
static int deep(int n)
{
    volatile char b[1000];
    b[0] = (char)n;
    b[999] = 1;
    return n ? deep(n - 1) + b[999] : 0;
}
static DWORD WINAPI t_deep(LPVOID p) { return deep((int)p); }
static DWORD WINAPI t_seh(LPVOID p)
{
    DWORD r = 0;
    __try {
        *(int *)p = 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        r = GetExceptionCode();
    }
    return r;
}
static void local(void)
{
    HANDLE a, b;
    tls = TlsAlloc();
    TlsSetValue(tls, (LPVOID)5);
    a = go(t_tls, (LPVOID)1, 0);
    b = go(t_tls, (LPVOID)2, 0);
    val("TLS %u %u", rcof(a), rcof(b));
    val("hier %u", TlsGetValue(tls));
    TlsFree(tls);
    val("Stapel %u", rcof(go(t_deep, (LPVOID)150, 0)));
    val("Ausnahme %X", rcof(go(t_seh, 0, 0)));
}

/* ---- Namen ---- */
static void names(void)
{
    HANDLE a, b, c;
    SetLastError(9);
    a = CreateEvent(0, FALSE, FALSE, "AT-T1");
    val("neu %d %u", a != 0, GetLastError());
    b = CreateEvent(0, FALSE, TRUE, "AT-T1");
    val("nochmal %d %u", b != 0, GetLastError());
    val("nicht gesetzt %u", WaitForSingleObject(b, 0));
    SetEvent(b);
    val("ueber den anderen %u", WaitForSingleObject(a, 0));
    val("einmal %u", WaitForSingleObject(b, 0));
    c = CreateMutex(0, FALSE, "AT-T1");
    val("andere Art %d %u", c != 0, GetLastError());
    c = OpenEvent(EVENT_ALL_ACCESS, FALSE, "AT-T2");
    val("OpenEvent %d %u", c != 0, GetLastError());
    c = OpenEvent(EVENT_ALL_ACCESS, FALSE, "AT-T1");
    val("OpenEvent %d", c != 0);
    CloseHandle(a);
    CloseHandle(b);
    SetEvent(c);
    val("lebt noch %u", WaitForSingleObject(c, 0));
    CloseHandle(c);
    c = OpenEvent(EVENT_ALL_ACCESS, FALSE, "AT-T1");
    val("weg %d %u", c != 0, GetLastError());
    mtx = CreateMutex(0, TRUE, "AT-T3");
    val("Mutex: fremder %u", rcof(go(t_mtx, (LPVOID)50, 0)));
    ReleaseMutex(mtx);
    val("Mutex: behaelt %u", rcof(go(t_keep, 0, 0)));
    val("Mutex: verlassen %X", WaitForSingleObject(mtx, 1000));
    ReleaseMutex(mtx);
    a = CreateMutex(0, TRUE, "AT-T3");
    val("Mutex da %u", GetLastError());
    CloseHandle(a);
    CloseHandle(mtx);
    sem = CreateSemaphore(0, 1, 3, "AT-T4");
    val("Semaphore %u %u", WaitForSingleObject(sem, 0), WaitForSingleObject(sem, 10));
    CloseHandle(sem);
}

/* ---- Fenster und Nachrichten ---- */
static HWND win;
static DWORD mainid, seen;
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_USER + 1)
        return (GetCurrentThreadId() == mainid) * 0x10000 + w + l;
    if (m == WM_USER + 2) {
        seen = w;
        ReplyMessage(3);
        return 4;
    }
    if (m == WM_USER + 3) {
        PostQuitMessage((int)w);
        return 0;
    }
    if (m == WM_USER + 4)               /* zurueck in den Thread          */
        return SendMessage((HWND)w, WM_USER + 1, 5, l) + 1;
    return DefWindowProc(h, m, w, l);
}
static DWORD WINAPI t_send(LPVOID p)
{
    LRESULT r = SendMessage(win, WM_USER + 1, 0x12345678, 1);
    char b[40];
    (void)p;
    val("SendMessage aus Thread %X", r);
    val("ReplyMessage %d", SendMessage(win, WM_USER + 2, 0xABCDEF, 0));
    SendMessage(win, WM_SETTEXT, 0, (LPARAM)"aus dem Thread");
    r = SendMessage(win, WM_GETTEXT, sizeof(b), (LPARAM)b);
    val("Text %d [%s]", r, b);
    val("PostMessage %d", PostMessage(win, WM_USER + 3, 8, 0));
    return 0;
}
static DWORD WINAPI t_loop(LPVOID p)
{
    MSG m;
    PeekMessage(&m, 0, 0, 0, PM_NOREMOVE);
    SetEvent((HANDLE)p);
    while (GetMessage(&m, 0, 0, 0))
        val("Threadnachricht %d %X %X %X", m.hwnd != 0, m.message, m.wParam, m.lParam);
    return m.wParam;
}
static DWORD WINAPI t_win(LPVOID p)     /* eigenes Fenster im Thread      */
{
    MSG m;
    HWND h = CreateWindow("AT_T", "zwei", WS_POPUP, 0, 0, 50, 50, 0, 0, GetModuleHandle(0), 0);
    DWORD pid = 0, tid = GetWindowThreadProcessId(h, &pid);
    val("Fenster im Thread %d %d %d", h != 0, tid == GetCurrentThreadId(), pid == GetCurrentProcessId());
    *(HWND *)p = h;
    val("hin und zurueck %X", SendMessage(win, WM_USER + 4, (WPARAM)h, 2));
    SetEvent(ev2);
    while (GetMessage(&m, 0, 0, 0))
        DispatchMessage(&m);
    DestroyWindow(h);
    return m.wParam;
}
static void msgs(void)
{
    WNDCLASS c;
    MSG m;
    HANDLE h;
    HWND w2 = 0;
    DWORD id, r;
    ZeroMemory(&c, sizeof(c));
    c.lpfnWndProc = wp;
    c.hInstance = GetModuleHandle(0);
    c.lpszClassName = "AT_T";
    RegisterClass(&c);
    mainid = GetCurrentThreadId();
    win = CreateWindow("AT_T", "eins", WS_POPUP, 0, 0, 50, 50, 0, 0, c.hInstance, 0);
    h = go(t_send, 0, 0);
    while (GetMessage(&m, 0, 0, 0))
        DispatchMessage(&m);
    val("WM_QUIT %u, gesehen %X", m.wParam, seen);
    join(h);
    ResetEvent(ev2);
    h = CreateThread(0, 0, t_loop, ev2, 0, &id);
    WaitForSingleObject(ev2, 20000);
    val("PostThreadMessage %d", PostThreadMessage(id, WM_USER + 9, 0x11112222, 0x33334444));
    PostThreadMessage(id, WM_QUIT, 6, 0);
    val("Ende %u", rcof(h));
    r = PostThreadMessage(id, WM_USER, 0, 0);
    val("beendeter Thread %d %u", r, GetLastError());
    h = CreateThread(0, 0, t_win, &w2, 0, &id);
    for (;;) {
        r = MsgWaitForMultipleObjects(1, &ev2, FALSE, 20000, QS_ALLINPUT);
        if (r != WAIT_OBJECT_0 + 1)
            break;
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
            DispatchMessage(&m);
    }
    val("MsgWait %u", r);
    val("in den Thread %X", SendMessage(w2, WM_USER + 1, 1, 2));
    PostMessage(w2, WM_USER + 3, 12, 0);
    r = rcof(h);
    val("Ende %u, Fenster %d", r, IsWindow(w2));
    val("MsgWait leer %u", MsgWaitForMultipleObjects(0, 0, FALSE, 20, QS_ALLINPUT));
    PostMessage(win, WM_USER, 0, 0);
    val("MsgWait %u", MsgWaitForMultipleObjects(0, 0, FALSE, 2000, QS_POSTMESSAGE));
    while (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
        DispatchMessage(&m);
    DestroyWindow(win);
}

/* ---- rechnende Threads ---- */
static volatile DWORD spin[2];
static DWORD WINAPI t_spin(LPVOID p)
{
    while (!stop)
        ++*(DWORD *)p;
    return 1;
}
static double sums[3];
static DWORD WINAPI t_fp(LPVOID p)
{
    int k = (int)p, i, j;
    double s = 0;
    for (j = 0; j < 60; j++)
        for (i = 1; i < 5000; i++)
            s += 1.0 / (i + k) + (i - 2.5) * 0.001;
    sums[k] = s;
    return 0;
}
static void preempt(void)
{
    HANDLE a, b;
    DWORD x, y;
    double s1, s2;
    a = go(t_spin, (LPVOID)&spin[0], 0);
    b = go(t_spin, (LPVOID)&spin[1], 0);
    Sleep(500);
    x = spin[0];
    y = spin[1];
    val("beide rechnen %d %d", x != 0, y != 0);
    Sleep(500);
    val("weiter %d %d", spin[0] != x, spin[1] != y);
    val("SuspendThread %u", SuspendThread(a));
    x = spin[0];
    y = spin[1];
    Sleep(300);
    val("einer steht %d %d", spin[0] != x, spin[1] != y);
    ResumeThread(a);
    stop = 1;
    val("Ende %u %u", rcof(a), rcof(b));
    t_fp((LPVOID)1);
    t_fp((LPVOID)2);
    s1 = sums[1];
    s2 = sums[2];
    a = go(t_fp, (LPVOID)1, 0);
    b = go(t_fp, (LPVOID)2, 0);
    t_fp(0);
    rcof(a);
    rcof(b);
    val("Gleitkomma %d %d", s1 == sums[1], s2 == sums[2]);
    stop = 0;
    a = go(t_spin, (LPVOID)&spin[0], 0);
    Sleep(50);
    val("TerminateThread %d", TerminateThread(a, 3));
    val("Ergebnis %u", rcof(a));
}

/* ---- C-Laufzeit ---- */
static int *(__cdecl *p_errno)(void);
static char *(__cdecl *p_strtok)(char *, const char *);
static void __cdecl c_thr(void *p)
{
    char b[20], *t;
    *p_errno() = 12;
    lstrcpyA(b, "x y");
    t = p_strtok(b, " ");
    SetEvent(ev1);
    WaitForSingleObject(ev2, 20000);
    t = p_strtok(0, " ");
    val("im Thread %s errno %d [%s]", p, *p_errno(), t);
    SetEvent(ev1);
}
static void crt(void)
{
    HMODULE m = LoadLibrary("CRTDLL.DLL");
    DWORD (__cdecl *beg)(void (__cdecl *)(void *), unsigned, void *) = (void *)GetProcAddress(m, "_beginthread");
    char b[20], *t;
    p_errno = (void *)GetProcAddress(m, "_errno");
    p_strtok = (void *)GetProcAddress(m, "strtok");
    *p_errno() = 3;
    lstrcpyA(b, "a b");
    p_strtok(b, " ");
    ResetEvent(ev1);
    ResetEvent(ev2);
    val("_beginthread %d", beg(c_thr, 0, "eins") != (DWORD)-1);
    WaitForSingleObject(ev1, 20000);
    t = p_strtok(0, " ");
    val("hier errno %d [%s]", *p_errno(), t);
    SetEvent(ev2);
    WaitForSingleObject(ev1, 20000);
}

/* Datei im Thread: schliesst sie wirklich? (PolyView schrieb 0 Byte) */
static DWORD WINAPI t_datei(LPVOID p)
{
    DWORD n;
    HANDLE h = CreateFile("W32TT.TMP", GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    (void)p;
    WriteFile(h, "abcdef", 6, &n, 0);
    val("geschrieben %ld, zu %d", n, CloseHandle(h));
    return 0;
}
static void datei(void)
{
    HANDLE h, t = go(t_datei, 0, 0);
    join(t);
    h = CreateFile("W32TT.TMP", GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
    val("wieder auf %d, Laenge %ld", h != INVALID_HANDLE_VALUE, GetFileSize(h, 0));
    CloseHandle(h);
    val("geloescht %d", DeleteFile("W32TT.TMP"));
}

static DWORD WINAPI t_last(LPVOID p)
{
    (void)p;
    Sleep(150);
    val("Der Hauptthread ist zu Ende, dieser noch nicht");
    CloseHandle(lf);
    return 0;
}
int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    (void)hi; (void)hp; (void)cmd; (void)show;
    lf = CreateFile("W32TTEST.LOG", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    ev1 = CreateEvent(0, FALSE, FALSE, 0);
    ev2 = CreateEvent(0, FALSE, FALSE, 0);
    val("== Anfang und Ende");
    start();
    val("== Ereignisse");
    events();
    val("== Mutexe");
    mutexes();
    val("== Semaphoren, kritische Abschnitte");
    locks();
    val("== beendet im Warten");
    killed();
    val("== je Thread");
    local();
    val("== Namen");
    names();
    val("== Nachrichten");
    msgs();
    val("== Rechnen");
    preempt();
    val("== C-Laufzeit");
    crt();
    val("== Dateien");
    datei();
    CloseHandle(go(t_last, 0, 0));
    ExitThread(0);
    return 0;
}
