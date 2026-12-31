/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - KERNEL-Ergaenzungen nach dem Umfang von Wine (docs/GUI-WIN16.md
 * "Win16 nach Wine"). Welche Aufrufe es gibt, steht in den 16-Bit-Specs von
 * Wine-20020228 (dlls/kernel/kernel.spec, X11-Lizenz, nur nachgelesen); der
 * Code ist eigener.
 *
 * Uebersetzt mit -ml -zc -zt0 (build.sh GXFLAGS): Texte im Code, Daten in
 * eigenen Segmenten - DGROUP der GUI ist voll. Nahe Zeiger nach DGROUP nur
 * ueber die mit NP markierten Hilfen aus gui.h.
 *
 * Inhalt: Selektoren (AllocSelector, Alias, Basis/Grenze ueber NK_SEGCTL
 * SEG_ALIAS/GETDESC/SETDESC/NEWSEL), grosse Bloecke ueber 64 KB (SEG_HUGE,
 * Kacheln im Abstand __AHINCR), Profile-Abschnitte und -Strukturen, die
 * Datei-Aufrufe aus dem KERNEL von Windows 95 (CreateDirectory,
 * FindFirstFile ...), Task-/Modul-Abfragen und die vielen Aufrufe, die
 * schon unter Windows 3.1 nichts mehr taten.
 */
#include "gui.h"

int  dos_call(WORD FAR *rg);                    /* krnl.c                */
WORD lh_free_bytes(WORD ds, WORD FAR *tot);     /* krnl.c                */
WORD API GlobalAlloc(WORD flags, DWORD size);
WORD API GlobalFree(WORD h);
int own_sel(WORD h);                    /* krnl.c                        */
DWORD API GlobalSize(WORD h);
WORD API GetModuleHandle(LPCSTR name);
short API GetPrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR def,
                                  LPSTR buf, short n, LPCSTR f);
BOOL API WritePrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR val, LPCSTR f);
short API GetPrivateProfileSection(LPCSTR sec, LPSTR buf, WORD n, LPCSTR f);
DWORD API GetTickCount(void);
DWORD API GetProcAddress(WORD hmod, LPCSTR name);
void FAR *tr_entry(void FAR *fp, WORD id);
void API OutputDebugString(LPCSTR s);
BOOL API Yield(void);
LPSTR API lstrcat(LPSTR d, LPCSTR s);
#pragma aux get_bp2 = 0x8B 0x46 0x02 __value [__ax];    /* mov ax,[bp+2] */
unsigned get_bp2(void);
unsigned lsl_(unsigned sel);
#pragma aux lsl_ = 0x0F 0x03 0xC3 __parm [__bx] __value [__ax];
#pragma aux lar_k = 0x0F 0x02 0xC3 0x74 0x02 0x31 0xC0 \
    0x88 0xE3 0x80 0xE3 0x1A 0x80 0xFB 0x10 0x75 0x03 0x80 0xCC 0x0A \
    __parm [__bx] __value [__ax] __modify [__bx];
unsigned lar_k(unsigned sel);

static char up(char c) { return (char)(c >= 'a' && c <= 'z' ? c - 32 : c); }

/* ---- Selektoren ---------------------------------------------------------- */
static struct fapi_segdesc sd;          /* fern (-zt0), ueber fapi_sel    */

static int getdesc(WORD sel)
{
    return !NK_FAILED(fapi_sel(NK_SEGCTL, SELOF((void FAR *)&sd), SEG_GETDESC,
                                 sel, OFFOF((void FAR *)&sd)));
}
static int setdesc(WORD sel)
{
    if (xw_dx())
        sd.acc |= 0x100;                /* Code laeuft in der GUI         */
    return !NK_FAILED(fapi_sel(NK_SEGCTL, SELOF((void FAR *)&sd), SEG_SETDESC,
                                 sel, OFFOF((void FAR *)&sd)));
}

/* MakeProcInstance wie Windows: fuer eine Prozedur eines Programms (EXE,
   Prolog "mov ax,ds; nop" bzw. "push ds; pop ax; nop" unveraendert) ein
   Stummel "mov ax, Instanz-DS; jmp far Prozedur+3" - der Prolog holt DS
   dann aus AX (Windows macht aus dem Prolog im Programm NOPs; hier wird
   er uebersprungen, der Code bleibt unberuehrt). Ruft eine DLL den
   Rueckruf direkt (InstallShield 5: ZDATA51.DLL liest ueber einen
   Rueckruf von ISINST51), lief er sonst mit dem DS der DLL. DLL-Prologe
   ("mov ax, DGROUP", fix_prologs) und alles andere: die Prozedur selbst,
   wie unter Windows. Stummel je (Prozedur, Instanz) nur einmal. */
#define NMPI 512
WORD API AllocDStoCSAlias(WORD s);
/* Fernprozedur eines eigenen Programms (GN_PROCSEL:Nummer) als Adresse,
   die ein Win16-Programm auch direkt rufen kann: je Prozedur ein Stummel,
   der CallWindowProc(proc, hwnd, msg, wParam, lParam) ruft. SetWindowLong
   mit dem Stummel setzt wieder die Fernprozedur selbst (proc_in). */
#define PO_SIZE 40
#define NPO     64
LONG API CallWindowProc(WNDPROC p, HWND h, WORD m, WORD wp, DWORD lp);
static WORD po_sel, po_cs, po_n;
DWORD proc_out(DWORD p)
{
    static const BYTE __far cd[] = {
        0x55, 0x8B, 0xEC,                       /* push bp; mov bp,sp     */
        0x68, 0, 0, 0x68, 0, 0,                 /* push sel; push off     */
        0xFF, 0x76, 14, 0xFF, 0x76, 12,         /* hwnd, msg              */
        0xFF, 0x76, 10, 0xFF, 0x76, 8,          /* wParam, lParam hoch    */
        0xFF, 0x76, 6,                          /* lParam niedrig         */
        0x9A, 0, 0, 0, 0,                       /* call far CallWindowProc */
        0x5D, 0xCA, 10, 0 };                    /* pop bp; retf 10        */
    WORD i;
    BYTE FAR *t;
    if (!po_sel) {
        po_sel = seg_new(NPO * PO_SIZE);
        po_cs = po_sel ? AllocDStoCSAlias(po_sel) : 0;
        if (!po_cs) {
            seg_del(po_sel);
            po_sel = 0;
            return p;
        }
    }
    for (i = 0; i < po_n; i++)
        if (*(WORD FAR *)MKFP(po_sel, i * PO_SIZE + 7) == LOWORD(p))
            return MAKELONG(i * PO_SIZE, po_cs | 3);
    if (po_n >= NPO)
        return p;
    t = MKFP(po_sel, po_n * PO_SIZE);
    for (i = 0; i < sizeof(cd); i++)
        t[i] = cd[i];
    *(WORD FAR *)(t + 4) = HIWORD(p);
    *(WORD FAR *)(t + 7) = LOWORD(p);
    *(DWORD FAR *)(t + 25) = (DWORD)(void FAR *)CallWindowProc;
    return MAKELONG(po_n++ * PO_SIZE, po_cs | 3);
}
DWORD proc_in(DWORD p)
{
    BYTE FAR *t;
    if (!po_sel || (HIWORD(p) | 7) != (po_cs | 7) || LOWORD(p) >= po_n * PO_SIZE)
        return p;
    t = MKFP(po_sel, LOWORD(p));
    return MAKELONG(*(WORD FAR *)(t + 7), *(WORD FAR *)(t + 4));
}
static WORD mpi_sel, mpi_cs, mpi_n;
/* Stummel der Instanz ds wieder vergebbar machen. Bis 30.12.2026 blieb jeder
   bis zum Ende der Oberflaeche belegt: nach 512 (jeder Programmstart braucht
   neue) bekam ein Rueckruf aus einer DLL das falsche Datensegment. Der Code
   bleibt stehen, falls beim Aufraeumen noch jemand ruft */
static BYTE __far mpi_fr[NMPI];
static WORD __far ac_i[NWT];            /* app_compat: Instanz zum Wert */
void mpi_drop(WORD ds)
{
    WORD i;
    for (i = 0; i < mpi_n; i++)
        if (*(WORD FAR *)MKFP(mpi_sel, i * 8 + 1) == (ds | 7))
            mpi_fr[i] = 1;
    for (i = 0; i < NWT; i++)                   /* WIN.INI beim naechsten  */
        if ((ac_i[i] | 7) == (ds | 7))         /* Start neu lesen         */
            ac_i[i] = 0;
}
DWORD API MakeProcInstance(DWORD fn, WORD hinst)
{
    WORD s = SELOF((void FAR *)fn), o = OFFOF((void FAR *)fn), i, ds, n = NMPI;
    BYTE FAR *f;
    BYTE FAR *t;
    if (!s || !hinst || !(lar_k(s) & 0x0800) || !(lar_k(s) & 0x0200) || lsl_(s) < (WORD)(o + 2))
        return fn;                              /* kein lesbarer Code   */
    f = MKFP(s, o);
    if (f[2] != 0x90 || !((f[0] == 0x1E && f[1] == 0x58) || (f[0] == 0x8C && f[1] == 0xD8)))
        return fn;
    ds = hinst | 7;
    if (!lar_k(ds))
        return fn;
    if (!mpi_sel) {
        if ((mpi_sel = seg_new(NMPI * 8)) == 0)
            return fn;
        if ((mpi_cs = AllocDStoCSAlias(mpi_sel)) == 0) {
            seg_del(mpi_sel);
            mpi_sel = 0;
            return fn;
        }
    }
    t = MKFP(mpi_sel, 0);
    for (i = 0; i < mpi_n; i++, t += 8)
        if (mpi_fr[i]) {
            if (n == NMPI)
                n = i;
        } else if (*(WORD FAR *)(t + 1) == ds && *(WORD FAR *)(t + 4) == o + 3 && *(WORD FAR *)(t + 6) == s)
            return (DWORD)MKFP(mpi_cs, i * 8);
    if (n == NMPI) {
        if (mpi_n == NMPI)
            return fn;
        n = mpi_n++;
    }
    mpi_fr[n] = 0;
    t = MKFP(mpi_sel, n * 8);
    t[0] = 0xB8;                                /* mov ax, ds           */
    *(WORD FAR *)(t + 1) = ds;
    t[3] = 0xEA;                                /* jmp far Prozedur+3   */
    *(WORD FAR *)(t + 4) = o + 3;
    *(WORD FAR *)(t + 6) = s;
    return (DWORD)MKFP(mpi_cs, n * 8);
}

/* AllocSelector(s): neuer Eintrag wie s (s = 0: leer, P = 0) */
WORD API AllocSelector(WORD s)
{
    WORD n;
    if (s && lar_k(s))
        n = fapi_call(NK_SEGCTL, SEG_ALIAS, s, (lar_k(s) & 0x0800) ? 1 : 0);
    else
        n = fapi_call(NK_SEGCTL, SEG_NEWSEL, 1, 0);
    return NK_FAILED(n) ? 0 : n;
}
WORD API AllocSelectorArray(WORD n)
{
    WORD s = fapi_call(NK_SEGCTL, SEG_NEWSEL, n, 0);
    return NK_FAILED(s) ? 0 : s;
}
WORD API FreeSelector(WORD s)
{
    if (own_sel(s))
        return s;
    return NK_FAILED(fapi_call(NK_FREESEG, s, 0, 0)) ? s : 0;
}
/* Codesegment eines Moduls, das noch nicht geladen (LOADONCALL) oder ver-
   worfen ist (P = 0), vor dem Alias holen: der Alias waere sonst auch
   P = 0, und np_load kennt ihn nicht. Der Debugger von Delphi 1.0 setzt
   so gleich beim Start Haltepunkte in Segmente, die noch nicht liefen.
   Selbstlader (0800h) holen ihre Segmente selbst und rufen dabei hierher */
void seg_here(WORD s)
{
    int m, i;
    struct w16mod FAR *w;
    if (lar_k(s) & 0x8000u)
        return;
    for (m = 0; m < NMOD; m++) {
        w = &wm[m];
        if (!w->used || !w->seg_sel || (w->flags & 0x0800))
            continue;
        for (i = 0; i < w->nseg; i++)
            if ((w->seg[i].sel | 7) == (s | 7) && w->seg[i].fpos &&
                !(w->seg[i].flags & 1)) {
                np_load(s, 0, 0);
                return;
            }
    }
}
WORD API AllocCStoDSAlias(WORD s)
{
    WORD n;
    seg_here(s);
    n = fapi_call(NK_SEGCTL, SEG_ALIAS, s, 0);
    return NK_FAILED(n) ? 0 : n;
}
WORD API AllocDStoCSAlias(WORD s)
{
    WORD n = fapi_call(NK_SEGCTL, SEG_ALIAS, s, 1 + xw_dx());
    return NK_FAILED(n) ? 0 : n;
}
/* Ziel dst bekommt Basis/Grenze von src, Art umgedreht (Code <-> Daten).
   src == dst kehrt den eigenen Eintrag um (Delphi 1, MakeObjectInstance:
   GlobalAlloc-Block wird Code fuer die Fenster-Thunks, Calmira) - das
   darf SEG_SETDESC nicht (nur Alias-Eintraege), also SEG_TOCODE/TODATA */
WORD API PrestoChangoSelector(WORD src, WORD dst)
{
    WORD code;
    if (!getdesc(src))
        return 0;
    code = (sd.acc & 0x08) != 0;
    sd.acc = (sd.acc & 0x80) | (code ? 0x72 : 0x7A);
    if (setdesc(dst))
        return dst;
    if ((src | 7) == (dst | 7) &&
        !NK_FAILED(fapi_call(NK_SEGCTL, code ? SEG_TODATA : SEG_TOCODE, dst, xw_dx())))
        return dst;
    return 0;
}
DWORD API GetSelectorBase(WORD s)
{
    return getdesc(s) ? sd.base : 0;
}
WORD API SetSelectorBase(WORD s, DWORD base)
{
    if (!getdesc(s))
        return 0;
    sd.base = base;
    sd.acc |= 0x80;
    return setdesc(s) ? s : 0;
}
DWORD API GetSelectorLimit(WORD s)
{
    if (getdesc(s))                     /* volle Grenze (grosse Bloecke) */
        return sd.limit;
    return lar_k(s) ? (DWORD)lsl_(s) : 0;
}
WORD API SetSelectorLimit(WORD s, DWORD lim)
{
    if (!getdesc(s))
        return 0;
    sd.limit = lim > 0xFFFFUL ? 0xFFFFUL : lim;
    return setdesc(s) ? s : 0;
}
/* INT 31h (DPMI) fuer Win16-Programme, so weit Windows es Anwendungen
   anbietet: Selektoren anlegen/freigeben, Basis/Grenze/Rechte, Alias,
   Deskriptor lesen/schreiben (DOGGIE aus dem WinG-SDK schiebt so ein
   Fenster ueber seine Bits). Register wie struct iregs in krnl.c.
   1 = bearbeitet */
struct dregs { WORD di, si, dx, cx, bx, ax, es, ds, bp, n, ip, cs, fl; };
int dpmi31(void FAR *rv)
{
    struct dregs FAR *r = rv;
    BYTE FAR *d;
    WORD v;
    r->fl &= ~1;
    switch (r->ax) {
    case 0x0000:                                /* Selektoren anlegen    */
        v = AllocSelectorArray(r->cx ? r->cx : 1);
        if (!v) goto fail;
        r->ax = v;
        return 1;
    case 0x0001:
        if (FreeSelector(r->bx)) goto fail;
        return 1;
    case 0x0003:
        r->ax = 8;
        return 1;
    case 0x0006:
        if (!getdesc(r->bx)) goto fail;
        r->cx = (WORD)(sd.base >> 16); r->dx = (WORD)sd.base;
        return 1;
    case 0x0007:
        if (!SetSelectorBase(r->bx, ((DWORD)r->cx << 16) | r->dx)) goto fail;
        return 1;
    case 0x0008:
        if (!SetSelectorLimit(r->bx, ((DWORD)r->cx << 16) | r->dx)) goto fail;
        return 1;
    case 0x0009:
        if (!getdesc(r->bx)) goto fail;
        sd.acc = r->cx & 0xFF;
        if (!setdesc(r->bx)) goto fail;
        return 1;
    case 0x000A:
        if (!(v = AllocCStoDSAlias(r->bx))) goto fail;
        r->ax = v;
        return 1;
    case 0x000B:                                /* Deskriptor nach ES:DI */
        if (!getdesc(r->bx)) goto fail;
        d = MKFP(r->es, r->di);
        {
            DWORD lim = sd.limit;
            BYTE g = 0;
            if (lim > 0xFFFFFUL) { lim >>= 12; g = 0x80; }
            d[0] = (BYTE)lim; d[1] = (BYTE)(lim >> 8);
            d[2] = (BYTE)sd.base; d[3] = (BYTE)(sd.base >> 8); d[4] = (BYTE)(sd.base >> 16);
            d[5] = (BYTE)sd.acc;
            d[6] = (BYTE)(((lim >> 16) & 0x0F) | g | ((sd.acc >> 8) & 0x40));
            d[7] = (BYTE)(sd.base >> 24);
        }
        return 1;
    case 0x000C:                                /* Deskriptor aus ES:DI  */
        d = MKFP(r->es, r->di);
        sd.base = d[2] | ((DWORD)d[3] << 8) | ((DWORD)d[4] << 16) | ((DWORD)d[7] << 24);
        sd.limit = d[0] | ((DWORD)d[1] << 8) | ((DWORD)(d[6] & 0x0F) << 16);
        if (d[6] & 0x80)
            sd.limit = (sd.limit << 12) | 0xFFF;
        sd.acc = d[5] | ((WORD)(d[6] & 0x40) << 8);
        if (sd.limit > 0xFFFFUL)                /* nur 16 Bit (Kernel)   */
            sd.limit = 0xFFFFUL;
        if (!setdesc(r->bx)) goto fail;
        return 1;
    }
    return 0;
fail:
    r->fl |= 1;
    r->ax = 0x8022;                             /* ungueltiger Selektor  */
    return 1;
}
/* INT 13h fuer Diskettenlaufwerke (WinImage, auch unter Win32s ueber seine
   16-Bit-DLL): ueber DosOpenDrive, das Laufwerk ist je Aufruf offen. Fremde
   Formate (DMF, 82 Spuren) gehen nur, soweit sie das Dateisystem kennt.
   Festplatten bleiben zu. -> 1 erledigt */
WORD API GetDriveType(WORD d);
static struct fapi_fsinfo i13f;                 /* nicht in DGROUP: Aufrufe */
#define I13(fn, a, p) fapi_sel(fn, SELOF((void FAR *)(p)), a, OFFOF((void FAR *)(p)), 0)
int dos_int13(void FAR *rv)
{
    struct dregs FAR *r = rv;
    BYTE fn = r->ax >> 8, dl = (BYTE)r->dx;
    static struct fapi_fmttrack ft;
    WORD spt, n, h, x, i;
    DWORD lba;
    BYTE e = 1;                                 /* ungueltiger Aufruf     */
    r->fl &= ~1;
    if (dl > 1 || GetDriveType(dl) != 2) {
        if (fn == 0)                            /* Zuruecksetzen          */
            r->ax = 0;
        else if (fn == 8 && dl < 0x80)          /* kein solches Laufwerk  */
            r->ax = r->bx = r->cx = 0, r->dx = GetDriveType(0) == 2;
        else if (fn == 0x15)
            r->ax &= 0xFF;
        else
            r->ax = 0x0100, r->fl |= 1;
        return 1;
    }
    switch (fn) {
    case 0x00: case 0x04: case 0x16: case 0x17: case 0x18:
        r->ax = fn == 4 ? r->ax & 0xFF : 0;
        return 1;
    case 0x08:                                  /* 1,44 MB, 80 Spuren     */
        r->ax = 0;
        r->bx = 4;
        r->cx = 79 << 8 | 18;
        r->dx = 1 << 8 | (GetDriveType(1) == 2 ? 2 : 1);
        r->es = r->di = 0;
        return 1;
    case 0x15:
        r->ax = 0x0200;                         /* mit Wechselleitung     */
        return 1;
    case 0x02: case 0x03: case 0x05:
        break;
    default:
        r->ax = 0x0100;
        r->fl |= 1;
        return 1;
    }
    x = I13(NK_QFSINFO, dl, &i13f);
    if (!NK_FAILED(x) && !i13f.sectors && !(i13f.flags & FSI_NOMEDIA)) {
        I13(NK_FREESPACE, dl, &i13f.sectors);  /* noch nie angesehen: das */
        x = I13(NK_QFSINFO, dl, &i13f);              /* Format kennt der Kernel */
    }                                           /* erst danach             */
    if (NK_FAILED(x) || (i13f.flags & FSI_NOMEDIA)) {
        r->ax = 0x8000;                         /* nicht bereit           */
        r->fl |= 1;
        return 1;
    }
    i = (WORD)i13f.sectors;
    if (fn == 5) {                              /* ES:BX = CHRN-Liste, AL
                                                   Sektoren je Spur       */
        n = (BYTE)r->ax;
        ft.cyl = r->cx >> 8 | (r->cx & 0xC0) << 2;
        ft.head = r->dx >> 8;
        ft.blocks = n == 8 || n == 9 ? 1440 : n == 15 ? 2400 : n == 36 ? 5760 : 2880;
        h = fapi_call(NK_OPENDRIVE, dl, DRV_OPEN_LOCK, 0);
        if (NK_FAILED(h))
            e = 0x80;
        else {
            x = I13(FAPI_FMTTRACK, h, &ft);
            DosClose(h);
            e = !NK_FAILED(x) ? 0 : x == NK_E_WP ? 3 : 0x40;
        }
    } else {
        spt = i == 2880 || !i ? 18 : i == 1440 || i == 720 ? 9 : i == 2400 ? 15 :
              i == 5760 ? 36 : i == 3360 ? 21 : 18;
        n = (r->ax & 0xFF);
        x = (r->cx & 0x3F) - 1;
        lba = (DWORD)((r->cx >> 8 | (r->cx & 0xC0) << 2) * 2 + (r->dx >> 8)) * spt + x;
        if (n && n <= 127 && x < spt) {
            h = fapi_call(NK_OPENDRIVE, dl, (fn == 3 ? DRV_OPEN_LOCK : DRV_OPEN_READ) | DRV_OPEN_LBA, 0);
            if (NK_FAILED(h))
                e = 0x80;
            else {
                i13f.sectors = lba;
                if (NK_FAILED(I13(NK_SEEK, h, &i13f.sectors)))
                    e = 4;                      /* Sektor nicht gefunden  */
                else {
                    x = fapi_sel(fn == 3 ? NK_WRITE : NK_READ, r->es, h, r->bx, n << 9);
                    e = x == n << 9 ? 0 : x == NK_E_WP ? 3 : 4;
                }
                DosClose(h);
            }
        }
    }
    r->ax = e << 8 | (e ? 0 : n);
    if (e)
        r->fl |= 1;
    return 1;
}

/* op 0: Zugriffsrechte lesen (wie LAR, Byte 5 + Bit 4-7 von Byte 6),
   op 1: setzen - nur Code/Daten umschalten */
WORD API SelectorAccessRights(WORD s, WORD op, WORD val)
{
    if (!op)
        return lar_k(s) >> 8;
    if (!getdesc(s))
        return 0;
    if (((lar_k(s) >> 8) & 0x08) == (val & 0x08))
        return 0;                               /* Art stimmt schon       */
    /* SEG_SETDESC aendert nur Alias-Eintraege; eigene Segmente schaltet
       der Kernel mit TODATA/TOCODE um (Lader von CDRUTL50.DLL, CorelDRAW 5:
       macht sein Segment 1 zu Daten und schreibt ueber ES hinein) */
    if (NK_FAILED(fapi_call(NK_SEGCTL, (val & 0x08) ? SEG_TOCODE : SEG_TODATA, s | 7, xw_dx()))) {
        sd.acc = (sd.acc & 0x80) | ((val & 0x08) ? 0x7A : 0x72);
        setdesc(s);
    }
    return 0;
}
BOOL API IsSharedSelector(WORD s) { (void)s; return 0; }

/* ---- Speicher und Tasks -------------------------------------------------- */
WORD API GlobalHandleNoRIP(WORD s) { return s; }
WORD API GlobalPageLock(WORD h) { (void)h; return 1; }
WORD API GlobalPageUnlock(WORD h) { (void)h; return 0; }
WORD API GlobalFix(WORD h) { (void)h; return 1; }
void API GlobalUnfix(WORD h) { (void)h; }
void API GlobalFreeAll(WORD owner) { (void)owner; }
WORD API GlobalLRUOldest(WORD h) { return h; }
WORD API GlobalLRUNewest(WORD h) { return h; }
WORD API GlobalMasterHandle(void) { return 0; }
DWORD API GlobalNotify(DWORD proc) { (void)proc; return 0; }
DWORD API LocalNotify(DWORD proc) { (void)proc; return 0; }
WORD API AllocResource(WORD hinst, WORD hrsrc, DWORD size)
{
    DWORD rs_of(WORD hinst, WORD hr), n = w16_res_size(rs_of(hinst, hrsrc));
    if (size < n)                               /* wie Wine: mindestens */
        size = n;                               /* die Ressource        */
    return GlobalAlloc(0, size ? size : 1);
}
WORD API DirectResAlloc(WORD hinst, WORD id, WORD size)
{
    (void)hinst; (void)id;
    return GlobalAlloc(0, size ? size : 1);
}
DWORD API SetResourceHandler(WORD hinst, LPCSTR type, DWORD proc)
{
    DWORD w16_res_sethandler(int m, LPCSTR type, DWORD proc);
    return w16_res_sethandler(mod_of_inst(hinst), type, proc);
}
DWORD API LimitEMSPages(DWORD n) { (void)n; return 0; }
WORD API A20Proc(WORD on) { (void)on; return 0; }
BOOL API DefineHandleTable(WORD off) { (void)off; return 1; }
/* Prologe exportierter Funktionen im Codesegment h setzen (wie Windows;
   selbstladende DLLs rufen es nach dem Laden ihrer Segmente) */
WORD API PatchCodeHandle(WORD h) { w16_patch(h); return h; }
WORD API GetAtomHandle(WORD a) { (void)a; return 0; }
/* freie Bytes der lokalen Halde des Aufrufers */
WORD API LocalCountFree(void)
{
    WORD ds = get_bp2(), tot;
    return lh_free_bytes(ds, &tot);
}
WORD API LocalHeapSize(void)
{
    WORD ds = get_bp2(), tot;
    lh_free_bytes(ds, &tot);
    return tot;
}
/* Halde des Moduls/der Instanz: HIWORD Groesse, LOWORD frei */
DWORD API GetHeapSpaces(WORD h)
{
    WORD ds = h, fr, tot;
    int t = task_of_inst(h);
    if (t >= 0)
        ds = wt[t].hinst;
    if (!lar_k(ds | 7))
        return 0;
    fr = lh_free_bytes(ds | 7, &tot);
    return MAKELONG(fr, tot);
}
/* Modul-Handle (ab HM1 bzw. 100h+ eingebaut) zu Instanz/Task/Modul */
WORD API GetExePtr(WORD h)
{
    int m;
    if (IS_BMOD(h))
        return h;
    if (IS_HMOD(h) && wm[h - HM1].used)
        return h;
    if ((m = task_nr(h)) != 0)                  /* Task-Handle            */
        return wt[m - 1].hmod;
    m = mod_of_inst(h);
    return m >= 0 ? m + HM1 : own_mod(h);
}
/* erwartete Windows-Version aus dem NE-Kopf (R_KR2 "Sonst.ExpWinVer");
   eingebaute Module 3.10 */
WORD API GetExpWinVer(WORD h)
{
    h = GetExePtr(h);
    return IS_HMOD(h) && wm[h - HM1].expver ? wm[h - HM1].expver : 0x030A;
}
WORD API GetExeVersion(void) { return 0x030A; }
/* Ausnahmen je Programm wie Windows 3.1: WIN.INI, Abschnitt [Compatibility],
   Modulname=Zahl (0x...). Windows liest den Abschnitt beim Start des Programms;
   hier ebenso einmal je Task. Vorgaben fuer Programme, die eine brauchen,
   stehen in ini.c (v_comp) und gelten, solange die Datei nichts anderes sagt
   (docs/GUI-WIN16.md "Ausnahmen je Programm") */
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
static DWORD __far ac_v[NWT];
DWORD app_compat(int t)
{
    static const char __far sec[] = "Compatibility", leer[] = "";
    static char __far b[16];
    DWORD v = 0;
    WORD i, c, bas = 10;
    if (t < 0 || t >= NWT || !wt[t].used || !wt[t].hinst)
        return 0;
    if (ac_i[t] == wt[t].hinst)
        return ac_v[t];
    GetProfileString(sec, wt[t].name, leer, b, sizeof(b));
    i = 0;
    if (b[0] == '0' && (b[1] | 0x20) == 'x')
        bas = 16, i = 2;
    for (; (c = (BYTE)b[i]) != 0; i++) {
        c = c >= '0' && c <= '9' ? c - '0' : (c | 0x20) >= 'a' && (c | 0x20) <= 'f' ? (c | 0x20) - 'a' + 10 : 99;
        if (c >= bas)
            break;
        v = (bas == 16 ? v << 4 : (v << 3) + (v << 1)) + c;
    }
    ac_i[t] = wt[t].hinst;
    ac_v[t] = v;
    return v;
}
DWORD API GetAppCompatFlags(WORD task)
{
    return app_compat(task ? (int)th_in(task) - 1 : cur_task);
}

WORD API GetTaskDS(void) { return cur_task >= 0 ? wt[cur_task].hinst : 0; }
WORD API GetTaskQueue(WORD task)
{
    if (!task)
        task = th_out(cur_task + 1);
    return task;                                /* Schlange = Task        */
}
WORD API SetTaskQueue(WORD task, WORD q) { (void)task; (void)q; return 0; }
WORD API GetTaskQueueDS(void) { return gui_ds; }
WORD API GetTaskQueueES(void) { return gui_ds; }
void API PostEvent(WORD task)
{
    task = th_in(task);
    if (task && task <= NWT && wt[task - 1].used)
        wt[task - 1].waiting = 0;
}
short API SetPriority(WORD task, short d) { (void)task; (void)d; return 0; }
WORD API LockCurrentTask(WORD on) { (void)on; return 0; }
BOOL API IsTaskLocked(void) { return 0; }
DWORD API SetTaskSignalProc(WORD task, DWORD proc) { (void)task; (void)proc; return 0; }
WORD API SetSigHandler(DWORD h, DWORD FAR *old, WORD FAR *oldact, WORD act, WORD sig)
{
    (void)h; (void)act; (void)sig;
    if (old) *old = 0;
    if (oldact) *oldact = 0;
    return 0;
}
void API OldYield(void) { Yield(); }
DWORD API GetCurPID(DWORD x) { (void)x; return 0; }
BOOL API IsWinOldApTask(WORD task) { (void)task; return 0; }
BOOL API IsRomFile(WORD h) { (void)h; return 0; }
DWORD API HasGPHandler(DWORD a) { (void)a; return 0; }
DWORD API ToolHelpHook(DWORD a) { (void)a; return 0; }
DWORD API GetSetKernelDOSProc(DWORD p) { (void)p; return 0; }
void API ExitKernel(void) { }
void API KERNEL_nop(void) { }
void API LogError(WORD e, LPVOID p) { (void)p; glogfn("LogError ", e); }
void API LogParamError(WORD e, DWORD fn, DWORD p) { (void)fn; (void)p; glogfn("LogParamError ", e); }
BOOL API DiagQuery(void) { return 0; }
WORD API DiagOutput(LPCSTR s) { OutputDebugString(s); return 0; }
void API DebugFillBuffer(LPSTR b, WORD n) { fmemset(b, 0xF9, n); }
BOOL API GetWinDebugInfo(LPVOID p, WORD f) { (void)p; (void)f; return 0; }
BOOL API SetWinDebugInfo(LPVOID p) { (void)p; return 0; }
void API FarSetOwner(WORD h, WORD owner)
{
    WORD m = GetExePtr(owner);
    own_set(h, IS_HMOD(m) ? (BYTE)(OWN_MOD + m - HM1) : 0);
}
WORD API FarGetOwner(WORD h) { (void)h; return cur_task >= 0 ? wt[cur_task].hmod : 0; }

/* GetCodeInfo(lpProc, SEGINFO): Lage eines Codesegments */
struct seginfo { WORD offs, len, flags, minalloc, h, align, rsv[2]; };
BOOL API GetCodeInfo(DWORD proc, struct seginfo FAR *si)
{
    int m;
    WORD s, sel = HIWORD(proc);
    for (m = 0; m < NMOD; m++) {
        if (!wm[m].used)
            continue;
        for (s = 0; s < wm[m].nseg; s++)
            if ((wm[m].seg[s].sel | 7) == (sel | 7)) {
                si->offs = wm[m].seg[s].fpos;
                si->len = wm[m].seg[s].flen;
                si->flags = wm[m].seg[s].flags;
                si->minalloc = wm[m].seg[s].minalloc;
                si->h = wm[m].seg[s].sel;
                si->align = 9;
                si->rsv[0] = si->rsv[1] = 0;
                return 1;
            }
    }
    return 0;
}

/* ---- Zeichenketten ------------------------------------------------------- */
LPSTR API lstrcatn(LPSTR d, LPCSTR s, short n)
{
    LPSTR p = d;
    while (*p) {
        p++;
        n--;
    }
    if (n <= 0)
        return d;
    while (--n > 0 && *s)
        *p++ = *s++;
    *p = 0;
    return d;
}

/* ---- Profile (Windows 95) ------------------------------------------------ */
static const char winini[] = "WIN.INI";

/* Namen aller Abschnitte, je mit 0, am Ende 0 */
WORD API GetPrivateProfileSectionNames(LPSTR buf, WORD n, LPCSTR f)
{
    return GetPrivateProfileString(0, 0, "", buf, n, f);
}
WORD API GetProfileSectionNames(LPSTR buf, WORD n)
{
    return GetPrivateProfileString(0, 0, "", buf, n, winini);
}
short API GetProfileSection(LPCSTR sec, LPSTR buf, WORD n)
{
    return GetPrivateProfileSection(sec, buf, n, winini);
}
/* Abschnitt neu: "Schluessel=Wert\0...\0" */
BOOL API WritePrivateProfileSection(LPCSTR sec, LPCSTR s, LPCSTR f)
{
    static char key[80];
    LPCSTR p, q;
    WORD k;
    WritePrivateProfileString(sec, 0, 0, f);    /* Abschnitt weg          */
    for (p = s; p && *p; p = q + 1) {
        for (q = p; *q; q++)
            ;
        for (k = 0; p[k] && p[k] != '=' && k < sizeof(key) - 1; k++)
            key[k] = p[k];
        key[k] = 0;
        if (p[k] == '=')
            WritePrivateProfileString(sec, key, p + k + 1, f);
    }
    return 1;
}
BOOL API WriteProfileSection(LPCSTR sec, LPCSTR s)
{
    return WritePrivateProfileSection(sec, s, winini);
}
/* Strukturen wie Windows 95: Hexziffern, dahinter die Summe der Bytes */
BOOL API WritePrivateProfileStruct(LPCSTR sec, LPCSTR key, const void FAR *p,
                                   WORD n, LPCSTR f)
{
    static char b[520];
    const BYTE FAR *q = p;
    BYTE sum = 0;
    WORD i;
    static const char hx[] = "0123456789ABCDEF";
    if (!p)
        return WritePrivateProfileString(sec, key, 0, f);
    if (n > 255)
        return 0;
    for (i = 0; i < n; i++) {
        b[2 * i] = hx[q[i] >> 4];
        b[2 * i + 1] = hx[q[i] & 15];
        sum = (BYTE)(sum + q[i]);
    }
    b[2 * n] = hx[sum >> 4];
    b[2 * n + 1] = hx[sum & 15];
    b[2 * n + 2] = 0;
    return WritePrivateProfileString(sec, key, b, f);
}
static int hexd(char c)
{
    c = up(c);
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
BOOL API GetPrivateProfileStruct(LPCSTR sec, LPCSTR key, void FAR *p, WORD n, LPCSTR f)
{
    static char b[520];
    BYTE FAR *q = p;
    BYTE sum = 0, v;
    WORD i;
    int a, c;
    if (n > 255 || (WORD)GetPrivateProfileString(sec, key, "", b, sizeof(b), f) != 2 * n + 2)
        return 0;
    for (i = 0; i <= n; i++) {
        a = hexd(b[2 * i]);
        c = hexd(b[2 * i + 1]);
        if (a < 0 || c < 0)
            return 0;
        v = (BYTE)(a * 16 + c);
        if (i == n)
            return v == sum;
        q[i] = v;
        sum = (BYTE)(sum + v);
    }
    return 0;
}

/* ---- Dateien wie im KERNEL von Windows 95 -------------------------------- */
static WORD last_error;
void API SetLastError(DWORD e) { last_error = (WORD)e; }
DWORD API GetLastError(void) { return last_error; }

/* INT 21h mit DS:DX = Name */
static int dname(WORD ax, LPCSTR name, WORD cx)
{
    WORD rg[8];
    rg[0] = ax; rg[1] = 0; rg[2] = cx; rg[3] = OFFOF(name);
    rg[4] = rg[5] = 0; rg[6] = SELOF(name); rg[7] = 0;
    if (dos_call(rg)) {
        last_error = rg[0];
        return 0;
    }
    return 1;
}
BOOL API CreateDirectory(LPCSTR p, LPVOID sa) { (void)sa; return dname(0x3900, p, 0); }
BOOL API RemoveDirectory(LPCSTR p) { return dname(0x3A00, p, 0); }
BOOL API DeleteFile(LPCSTR p) { return dname(0x4100, p, 0); }
BOOL API SetCurrentDirectory(LPCSTR p)
{
    if (p[0] && p[1] == ':') {                  /* Laufwerk mitwechseln   */
        WORD rg[8];
        rg[0] = 0x0E00; rg[3] = (WORD)(up(p[0]) - 'A');
        rg[1] = rg[2] = rg[4] = rg[5] = rg[6] = rg[7] = 0;
        dos_call(rg);
    }
    return dname(0x3B00, p, 0);
}
DWORD API GetCurrentDirectory(DWORD n, LPSTR buf)
{
    WORD rg[8], l;
    static char cd[FAPI_CURDIRLEN + 4];
    rg[0] = 0x1900;
    rg[1] = rg[2] = rg[3] = rg[4] = rg[5] = rg[6] = rg[7] = 0;
    dos_call(rg);
    cd[0] = (char)('A' + (rg[0] & 0xFF));
    cd[1] = ':';
    cd[2] = '\\';
    rg[0] = 0x4700; rg[3] = 0; rg[4] = OFFOF((LPSTR)cd + 3); rg[6] = SELOF((LPSTR)cd);
    if (dos_call(rg))
        cd[3] = 0;
    l = fstrlen(cd);
    if (n <= l)
        return l + 1;
    fstrncpy(buf, cd, (WORD)n);
    return l;
}
DWORD API GetFileAttributes(LPCSTR p)
{
    WORD rg[8];
    rg[0] = 0x4300; rg[1] = rg[2] = 0; rg[3] = OFFOF(p);
    rg[4] = rg[5] = 0; rg[6] = SELOF(p); rg[7] = 0;
    if (dos_call(rg)) {
        last_error = rg[0];
        return 0xFFFFFFFFUL;
    }
    return rg[2] ? rg[2] : 0x80;                /* FILE_ATTRIBUTE_NORMAL  */
}
BOOL API SetFileAttributes(LPCSTR p, DWORD a)
{
    return dname(0x4301, p, (WORD)a & 0x27);
}
BOOL API GetDiskFreeSpace(LPCSTR root, DWORD FAR *spc, DWORD FAR *bps,
                          DWORD FAR *nfree, DWORD FAR *ntot)
{
    WORD rg[8];
    rg[0] = 0x3600;
    rg[3] = root && root[0] && root[1] == ':' ? (WORD)(up(root[0]) - 'A' + 1) : 0;
    rg[1] = rg[2] = rg[4] = rg[5] = rg[6] = rg[7] = 0;
    dos_call(rg);
    if (rg[0] == 0xFFFF)
        return 0;
    if (spc) *spc = rg[0];
    if (bps) *bps = rg[2];
    if (nfree) *nfree = rg[1];
    if (ntot) *ntot = rg[3];
    return 1;
}
/* GetVersionEx (OSVERSIONINFO, Windows 3.1 wie GetVersion) */
struct osvi { DWORD size, major, minor, build, plat; char csd[128]; };
BOOL API GetVersionEx(struct osvi FAR *v)
{
    if (!v || v->size < 20)
        return 0;
    v->major = 3;
    v->minor = 10;
    v->build = 0;
    v->plat = 0;                                /* VER_PLATFORM_WIN32s    */
    if (v->size >= sizeof(*v))
        v->csd[0] = 0;
    return 1;
}

/* FindFirstFile/FindNextFile (WIN32_FIND_DATA) ueber INT 21h 4Eh/4Fh mit
   eigener DTA je Suche */
#define NFIND 8
struct dta { BYTE r[21], attr; WORD time, date; DWORD size; char name[13]; };
static struct dta fdta[NFIND];
static BYTE fused[NFIND];
struct w32find {
    DWORD attr, ct[2], at[2], wt[2], szhi, szlo, r0, r1;
    char name[260], alt[14];
};
/* DOS-Datum/Zeit -> FILETIME (100 ns seit 1601), Ortszeit wie bei Win32s */
static void ft_dos(WORD date, WORD time, DWORD FAR *ft)
{
    static const WORD md[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    WORD y = (date >> 9) + 1980, mo = (date >> 5) & 15, d = date & 31;
    DWORD days, secs, hi, lo, a, b;
    if (!mo || mo > 12) mo = 1;
    if (!d) d = 1;
    /* Tage von 1601 bis 1980: 138426 */
    days = 138426UL + (DWORD)(y - 1980) * 365 + (y - 1977) / 4 - (y > 2100) +
           md[mo - 1] + d - 1;
    if (mo > 2 && !(y & 3) && y != 2100)        /* 2100 kein Schaltjahr */
        days++;
    secs = (DWORD)(time >> 11) * 3600 + ((time >> 5) & 63) * 60 + (time & 31) * 2;
    /* (days * 86400 + secs) * 10^7 in 64 Bit: x = days * 86400 + secs */
    a = days * 675UL;                           /* days * 86400 = a * 128 */
    hi = a >> 25;                               /* a * 128 als hi:lo      */
    lo = a << 7;
    lo += secs;
    if (lo < secs)
        hi++;
    /* * 10^7 = * 10000 * 1000 */
    {
        DWORD m[2] = { 10000UL, 1000UL };
        int k;
        for (k = 0; k < 2; k++) {
            DWORD l0 = (lo & 0xFFFF) * m[k], l1 = (lo >> 16) * m[k];
            b = l0 + (l1 << 16);
            hi = hi * m[k] + (l1 >> 16) + (b < l0 ? 1 : 0);
            lo = b;
        }
    }
    ft[0] = lo;
    ft[1] = hi;
}
static void fill_find(int i, struct w32find FAR *f)
{
    struct dta *d = &fdta[i];
    WORD k;
    fmemset(f, 0, sizeof(*f));
    f->attr = d->attr ? d->attr : 0x80;
    ft_dos(d->date, d->time, f->wt);
    f->ct[0] = f->at[0] = f->wt[0];
    f->ct[1] = f->at[1] = f->wt[1];
    f->szlo = d->size;
    for (k = 0; k < 12 && d->name[k]; k++)
        f->name[k] = f->alt[k] = d->name[k];
}
/* Suche mit der DTA von Platz i (DTA der Task bleibt) */
static int fsearch(int i, WORD ax, LPCSTR pat)
{
    WORD rg[8], os, oo, cf;
    rg[0] = 0x2F00;
    rg[1] = rg[2] = rg[3] = rg[4] = rg[5] = rg[6] = rg[7] = 0;
    dos_call(rg);
    os = rg[7]; oo = rg[1];
    rg[0] = 0x1A00; rg[3] = OFFOF((void FAR *)&fdta[i]); rg[6] = SELOF((void FAR *)&fdta[i]);
    dos_call(rg);
    rg[0] = ax; rg[2] = 0x37;
    rg[3] = pat ? OFFOF(pat) : 0; rg[6] = pat ? SELOF(pat) : 0;
    cf = dos_call(rg);
    if (cf)
        last_error = rg[0];
    rg[0] = 0x1A00; rg[3] = oo; rg[6] = os;
    dos_call(rg);
    return !cf;
}
WORD API FindFirstFile(LPCSTR pat, struct w32find FAR *f)
{
    int i;
    for (i = 0; i < NFIND && fused[i]; i++)
        ;
    if (i == NFIND || !fsearch(i, 0x4E00, pat))
        return 0xFFFF;                          /* INVALID_HANDLE_VALUE   */
    fused[i] = 1;
    fill_find(i, f);
    return 0x4000 + i;
}
BOOL API FindNextFile(WORD h, struct w32find FAR *f)
{
    int i = h - 0x4000;
    if (i < 0 || i >= NFIND || !fused[i] || !fsearch(i, 0x4F00, 0))
        return 0;
    fill_find(i, f);
    return 1;
}
BOOL API FindClose(WORD h)
{
    int i = h - 0x4000;
    if (i < 0 || i >= NFIND || !fused[i])
        return 0;
    fused[i] = 0;
    return 1;
}

/* ---- SYSTEM.DRV ---------------------------------------------------------- */
/* InquireSystem(code, drive): 0 Zeitgeber (Aufloesung in us), 1 Laufwerk
   (Art: 2 Wechsel, 3 fest, 4 fern), 2 Bildschirmwechsel moeglich */
DWORD API InquireSystem(WORD code, WORD drive)
{
    WORD rg[8];
    switch (code) {
    case 0:
        return 54925UL;                         /* 18,2 Hz wie Windows    */
    case 1:
        rg[0] = 0x4408; rg[1] = drive + 1;
        rg[2] = rg[3] = rg[4] = rg[5] = rg[6] = rg[7] = 0;
        if (dos_call(rg))
            return 0;
        return rg[0] ? 3 : 2;
    case 2:
        return 0;
    }
    return 0;
}
/* Zeitgeber des Systemtreibers: Rueckruf alle n ms, aus der Haupt-
   schleife (sys_timers) - wie die Zeitgeber von USER, nur ohne Fenster */
#define NSYST 4
static DWORD st_proc[NSYST], st_due[NSYST];
static WORD  st_rate[NSYST], st_on = 1;
WORD API CreateSystemTimer(WORD rate, DWORD proc)
{
    int i;
    for (i = 0; i < NSYST && st_proc[i]; i++)
        ;
    if (i == NSYST || !proc)
        return 0;
    st_proc[i] = proc;
    st_rate[i] = rate ? rate : 55;
    st_due[i] = GetTickCount() + st_rate[i];
    return i + 1;
}
WORD API SysKillSystemTimer(WORD id)
{
    if (id && id <= NSYST)
        st_proc[id - 1] = 0;
    return 0;
}
void API EnableSystemTimers(void) { st_on = 1; }
void API DisableSystemTimers(void) { st_on = 0; }
/* Segment eines Moduls geht weg: keine Rueckrufe mehr hinein. Ein Programm,
   das sie nicht abmeldete, liess die Oberflaeche in freien Speicher springen */
void kx_drop_sel(WORD sel)
{
    int i;
    for (i = 0; i < NSYST; i++)
        if (st_proc[i] && (HIWORD(st_proc[i]) | 7) == (sel | 7))
            st_proc[i] = 0;
    cdr_drop_sel(sel);
    mpi_drop(sel);
}
/* aus der Hauptschleife (main.c) */
void sys_timers(void)
{
    int i;
    DWORD now;
    if (!st_on)
        return;
    now = GetTickCount();
    for (i = 0; i < NSYST; i++)
        if (st_proc[i] && (long)(now - st_due[i]) >= 0) {
            st_due[i] = now + st_rate[i];
            call16((void FAR *)st_proc[i], gui_ds, 0, (WORD NP *)0);
        }
}
WORD API Get80x87SaveSize(void) { return 94; }
void API Save80x87State(LPSTR p) { (void)p; }
void API Restore80x87State(LPCSTR p) { (void)p; }

/* GetModuleName (KERNEL.27, Windows 3.0): Name eines Moduls */
BOOL API GetModuleName(WORD hinst, LPSTR buf, short n)
{
    int m = mod_of_inst(hinst);
    if (m < 0 || !buf || n < 1)
        return 0;
    fstrncpy(buf, wm[m].name, n);
    return 1;
}

/* DebugBreak: kein Debugger - nur vermerkt */
void rg_debug(void) { glogfn("DebugBreak", cur_task); }    /* gcrt.asm */

/* Thunk-Hilfen von Windows 95: Segmentzeiger <-> lineare Adresse (die rohe
   Basis im Programmbereich) */
DWORD API MapSL(DWORD sp)
{
    WORD s = HIWORD(sp);
    if (!s || !getdesc(s))
        return 0;
    return sd.base + LOWORD(sp);
}
DWORD API MapLS(DWORD lin)
{
    WORD s;
    DWORD lim;
    if (!lin)
        return 0;
    s = AllocSelector(0);
    if (!s)
        return 0;
    /* Grenze so gross wie moeglich, aber im eigenen Speicher (der Kernel
       lehnt sonst ab): von 64 KB abwaerts halbieren */
    for (lim = 0xFFFFUL; lim; lim >>= 1) {
        sd.base = lin;
        sd.limit = lim;
        sd.acc = 0xF2;
        if (setdesc(s))
            return MAKELONG(0, s);
    }
    FreeSelector(s);
    return 0;
}
void API UnMapLS(DWORD sp)
{
    if (HIWORD(sp))
        FreeSelector(HIWORD(sp));
}

/* GetModuleFileName fuer eingebaute Module (Griff 100h + Nummer): wie
   Windows die Datei im Systemverzeichnis (KERNEL = KRNL386.EXE, USER/GDI
   .EXE, sonst .DLL). Access 2.0 prueft so mit VER die Version von
   COMMDLG.DLL - vorher kam der Pfad der laufenden Task (MSACCESS.EXE),
   Access meldete "Veraltete COMMDLG.DLL". -> Laenge, 0 = kein solches */
WORD API GetSystemDirectory(LPSTR buf, WORD n);
short mod_builtin_path(WORD h, LPSTR buf, short n)
{
    LPCSTR nm;
    static char p[80];
    WORD l, exe;
    if (h < 0x100 || !(nm = exp_modname(h - 0x100 + 1)) || n < 1)
        return 0;
    l = GetSystemDirectory(p, 64);
    if (l && p[l - 1] != '\\')
        p[l++] = '\\';
    exe = !fstricmp(nm, "USER") || !fstricmp(nm, "GDI");
    if (!fstricmp(nm, "KERNEL")) {
        nm = "KRNL386";
        exe = 1;
    }
    while (*nm && l < 75)
        p[l++] = *nm++;
    nm = exe ? ".EXE" : ".DLL";
    while (*nm)
        p[l++] = *nm++;
    p[l] = 0;
    fstrncpy(buf, p, n);
    return fstrlen(buf);
}

/* ---- Selbstladende Module (NE-Flag 0800h, 12.12.2026) ----
   Der Lader des Programms ruft sie ueber den SELFLOADHEADER (w16ldr.c
   sl_boot), Vorlage Wine MyAlloc16/EntryAddrProc16 (wine-20020228,
   X11-Lizenz). MyAlloc: Segment mit NE-Flags w, Groesse sz << el;
   Codesegmente werden gleich Code (der Lader schreibt ueber
   AllocCStoDSAlias), -> AX = Handle, DX = Selektor */
DWORD API MyAlloc(WORD w, WORD sz, WORD el)
{
    WORD API GlobalAlloc(WORD flags, DWORD size);
    DWORD n = (DWORD)sz << el;
    WORD h = 0;
    if (sz || (w & 0x10))
        h = GlobalAlloc(0x42, n);               /* GMEM_MOVEABLE|ZEROINIT */
    if (h && (w & 7) != 1 && (w & 7) != 7)
        fapi_call(NK_SEGCTL, SEG_TOCODE, h, xw_dx());
    /* wie Windows (Wine GLOBAL_CreateBlock): Griff eines beweglichen
       Segments = Selektor - 1; der Blinker-Lader (WS_FTP) rechnet den
       Selektor als Griff + 1 */
    if (h && (w & 0x10))                        /* NE: MOVEABLE           */
        return n ? MAKELONG(h - 1, h) : MAKELONG(0, h - 1);
    return n ? MAKELONG(h, h) : MAKELONG(0, h);
}
/* C-Teil von EntryAddrProc (KERNEL.667); der Einsprung in gcrt.asm
   setzt danach CX = AX | DX wie Windows 3.1 (gemessen in WfW 3.11 am
   Blinker-Lader von WS_FTP: der prueft nach dem Aufruf JCXZ und meldet
   bei CX = 0 "Unknown relocation type") */
DWORD __far __pascal __loadds EntryAddrProcC(WORD hmod, WORD ord)
{
    int m;
    if (IS_BMOD(hmod)) {                /* eingebaut (Corel-Lader holt so
                                           KERNEL.15 ff. selbst)          */
        /* Konstanten (__WINFLAGS, __AHINCR, __0040H ...) wie Wine
           NE_GetEntryPointEx: Selektor FFFFh, Wert als Offset - sonst
           meldet OPTLOAD (CorelDRAW 5) "Error loading module" */
        WORD isc;
        void FAR *fp = exp_ord(hmod - 0x100, ord, &isc);
        if (fp && isc)
            return MAKELONG(OFFOF(fp), 0xFFFF);
        return (DWORD)GetProcAddress(hmod, (LPCSTR)MAKELONG(ord, 0)); /* mit Spur */
    }
    if ((hmod & 0xFF00) == 0xFE00) {    /* Platzhalter (w16ldr.c lb_*)  */
        DWORD lb_entry(WORD h, WORD ord);
        return lb_entry(hmod, ord);
    }
    m = mod_of_inst(hmod);
    return m < 0 ? 0 : (DWORD)w16_entry(m, ord);
}

/* INT 34h-3Dh: Gleitkomma-Befehle in Emulator-Form (Microsoft C /FPi).
   Der Linker macht aus "FWAIT ESC" per FIxRQQ-Fixup "INT 34h+n"; mit
   Koprozessor schreibt WIN87EM sie beim ersten Ausfuehren in echte
   Befehle um und fuehrt sie erneut aus. Der NE-Lader wendet OSFIXUPs
   nicht an, manche Selbstlader schon (CorelDRAW 5). Gemessen in WfW 3.11
   (R_KRNL KERNEL.FpEmu): das FWAIT wird zum NOP, INT 3Dh (FWAIT allein)
   bleibt stehen und kehrt nur zurueck.
   34h-3Bh: CD 3x m      -> 90 D8+(x-34h) m
   3Ch:     CD 3C e m    -> 90 Praefix D8+(e&7) m  (e>>6: 0 DS, 1 CS,
                            2 SS, 3 ES - FIARQQ/FJARQQ usw.)
   3Dh:     bleibt                                                      */
int fp_int(WORD n, WORD cs, WORD FAR *ip)
{
    static const BYTE __far pref[4] = { 0x3E, 0x2E, 0x36, 0x26 };
    WORD a, o = *ip - 2;
    BYTE FAR *p;
    if (n == 0x3D)
        return 1;
    if (*ip < 2 || !(a = AllocCStoDSAlias(cs)))
        return 0;
    p = MKFP(a, o);
    if (p[0] != 0xCD || p[1] != (BYTE)n) {
        FreeSelector(a);
        return 0;
    }
    p[0] = 0x90;
    if (n <= 0x3B) {
        p[1] = (BYTE)(0xD8 + n - 0x34);
    } else {
        p[1] = pref[p[2] >> 6]; p[2] = 0xD8 | (p[2] & 7);
    }
    FreeSelector(a);
    *ip = o;
    return 1;
}
