/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Exporttabellen der eingebauten Win16-Module (KERNEL, USER,
 * GDI, KEYBOARD, COMMDLG, SHELL) nach Ordinalzahl. Die Nummern sind die der
 * Windows-3.1-Schnittstelle (gui/ordinals.txt); die Tabellen erzeugt
 * tools/mkexp.py (exp_all.h im Bauverzeichnis). Die Tabellen liegen in
 * einem eigenen fernen Datensegment - in DGROUP fehlte der Platz.
 */
#include "gui.h"

#define X(o, f)  { o, (void FAR *)f }
struct ex { WORD ord; void FAR *fn; };

/* Prototypen der Exporte (API, aus den Quelldateien der GUI) */
#include "expproto.h"

void __cdecl InitTask(void);
void __cdecl Dos3Call(void);
void __cdecl NetBIOSCall(void);
void __cdecl SwitchStackTo(void);
void __cdecl SwitchStackBack(void);
void __cdecl DebugBreak(void);
void __cdecl K327(void);
void __cdecl keybd_event(void);
void __cdecl mouse_event(void);
void __cdecl FpMath(void);
void __cdecl Catch(void);
void __cdecl Throw(void);
void __cdecl EntryAddrProc(void);

#include "exp_all.h"

/* Name des eingebauten Moduls i (1..) - GetModuleFileName (k16x.c) */
LPCSTR exp_modname(int i)
{
    short n;
    for (n = 0; modtab[n].name; n++)
        ;
    return i >= 1 && i <= n ? modtab[i - 1].name : 0;
}

/* OLE 2 (COMPOBJ/OLE2/STORAGE, gui/ole2.c) nur, wenn keine echte
   COMPOBJ.DLL zu finden ist: Office 4.x und andere bringen die DLLs von
   Microsoft mit, die gehen vor (wie "native,builtin" bei Wine). Alle drei
   zusammen, die echten rufen sich gegenseitig ueber Interna. Neu geprueft
   bei jedem Laden eines Moduls (w16_load -> exp_rescan). */
static signed char ole_nat = -1;
static const char __far k_compobj[] = "COMPOBJ";
static const char __far k_ole2[] = "OLE2";
static const char __far k_storage[] = "STORAGE";
static const char __far k_compdll[] = "COMPOBJ.DLL";
static const char __far k_olenat[] = "OLE 2 von Microsoft: ";
/* OLE2DISP/OLE2NLS (gui/odisp.c, gui/onls.c) ebenso, eigene Pruefung:
   OLE2DISP.DLL im Suchweg -> beide von Microsoft */
static signed char disp_nat = -1;
static const char __far k_disp[] = "OLE2DISP";
static const char __far k_nls[] = "OLE2NLS";
static const char __far k_dispdll[] = "OLE2DISP.DLL";
/* TYPELIB (gui/otlb.c) ebenso: TYPELIB.DLL im Suchweg -> die von Microsoft */
static signed char tlb_nat = -1;
static const char __far k_tlb[] = "TYPELIB";
static const char __far k_tlbdll[] = "TYPELIB.DLL";
/* MSVIDEO (gui/msvideo.c) ebenso: MSVIDEO.DLL im Suchweg (Video fuer
   Windows installiert) -> die von Microsoft */
static signed char vfw_nat = -1;
static const char __far k_vfw[] = "MSVIDEO";
static const char __far k_vfwdll[] = "MSVIDEO.DLL";
static const char __far k_vfwnat[] = "Video fuer Windows von Microsoft: ";
/* Letzte Antwort von exp_builtin (Name, Ergebnis): reloc_seg fragt beim
   Laden jedes Segments je Verweis nach demselben Modul - die Suche ueber
   alle Modulnamen kostete im PowerPoint-Profil rund 3 % der Rechenzeit.
   Gilt bis zum naechsten exp_rescan (OLE-Pruefungen neu). */
static char __far eb_name[9];
static short __far eb_res = -1;
void exp_rescan(void)
{
    eb_res = -1;
    ole_nat = -1;
    disp_nat = -1;
    tlb_nat = -1;
    vfw_nat = -1;
}
static int vfw_native(void)
{
    if (vfw_nat < 0) {
        int path_find(LPCSTR name, LPSTR out, WORD n);
        vfw_nat = (signed char)(w16_byname(k_vfw) >= 0 || path_find(k_vfwdll, 0, 0));
        if (vfw_nat)
            glogfs(k_vfwnat, k_vfwdll);
    }
    return vfw_nat;
}
static int tlb_native(void)
{
    if (tlb_nat < 0) {
        int path_find(LPCSTR name, LPSTR out, WORD n);
        tlb_nat = (signed char)(w16_byname(k_tlb) >= 0 || path_find(k_tlbdll, 0, 0));
        if (tlb_nat)
            glogfs(k_olenat, k_tlbdll);
    }
    return tlb_nat;
}
static int disp_mod(LPCSTR mod)
{
    return !fstricmp(mod, k_disp) || !fstricmp(mod, k_nls);
}
static int disp_native(void)
{
    if (disp_nat < 0) {
        int path_find(LPCSTR name, LPSTR out, WORD n);
        disp_nat = (signed char)(w16_byname(k_disp) >= 0 || path_find(k_dispdll, 0, 0));
        if (disp_nat)
            glogfs(k_olenat, k_dispdll);
    }
    return disp_nat;
}
static int ole_mod(LPCSTR mod)
{
    return !fstricmp(mod, k_compobj) || !fstricmp(mod, k_ole2)
        || !fstricmp(mod, k_storage);
}
int exp_olemod(LPCSTR mod)
{
    return ole_mod(mod) || disp_mod(mod) || !fstricmp(mod, k_tlb);
}
static int ole_native(void)
{
    if (ole_nat < 0) {
        int path_find(LPCSTR name, LPSTR out, WORD n);
        ole_nat = (signed char)(w16_byname(k_compobj) >= 0
                                || path_find(k_compdll, 0, 0));
        if (ole_nat) {
            void reg_ole1(void);
            glogfs(k_olenat, k_compdll);
            reg_ole1();                 /* Package ueber OLE 1 (reg.c)    */
        }
    }
    return ole_nat;
}

/* eingebautes Modul? (fuer LoadLibrary/GetModuleHandle) */
static int eb_find(LPCSTR mod)
{
    short i;
    for (i = 0; modtab[i].name; i++)
        if (!fstricmp(mod, modtab[i].name))
            return (ole_mod(mod) && ole_native()) || (disp_mod(mod) && disp_native())
                   || (!fstricmp(mod, k_tlb) && tlb_native())
                   || (!fstricmp(mod, k_vfw) && vfw_native()) ? 0 : i + 1;
    return 0;
}
int exp_builtin(LPCSTR mod)
{
    short n;
    if (eb_res >= 0 && !fstricmp(mod, eb_name))
        return eb_res;
    n = eb_find(mod);
    if (fstrlen(mod) < sizeof(eb_name)) {      /* Modulnamen haben 8 Zeichen */
        fstrncpy(eb_name, mod, sizeof(eb_name));
        eb_res = n;
    }
    return n;
}

/* KERNEL-Konstanten fuer feste Speicherbereiche (__0040H ...): Windows
   gibt Selektoren auf den echten Speicher - hier Ersatzsegmente. __0040H
   ist ein Abbild des BIOS-Datenbereichs, das die Hauptschleife fortschreibt
   (Takt bei 6Ch, Tastaturmerker, Bildschirm 80x25), damit Programme, die
   dort auf den Takt warten, weiterkommen. */
static WORD __far thhook[8];
static DWORD bda_t;
static WORD bda_last;
WORD bda_sel;
void bda_tick(void)
{
    BYTE FAR *b;
    WORD n;
    if (!bda_sel)
        return;
    b = (BYTE FAR *)MKFP(bda_sel, 0);
    n = DosQTicks();                            /* 1/100 s               */
    bda_t += (WORD)(n - bda_last);
    bda_last = n;
    if (bda_t >= 8640000UL)                     /* Mitternacht             */
        bda_t -= 8640000UL;
    *(DWORD FAR *)(b + 0x6C) = bda_t * 182UL / 1000UL;
    b[0x49] = 3;                                /* Bildmodus             */
    *(WORD FAR *)(b + 0x4A) = 80;
    b[0x84] = 24;
    *(WORD FAR *)(b + 0x10) = 0x0021;           /* Ausstattung           */
    *(WORD FAR *)(b + 0x13) = 640;              /* KB unten              */
}

/* Datum und Uhrzeit (DOS-Format) fuer Code im Modell large: DosGetDateTime
   nimmt einen Zeiger in DGROUP, dort liegen dessen Daten nicht */
void gui_now(WORD FAR *o)
{
    static WORD dt[2];
    DosGetDateTime(dt);
    o[0] = dt[0];
    o[1] = dt[1];
}

/* Beim Start: Abbild anlegen; der #GP-Handler (w16gp.c) setzt es auch fuer
   den fest geladenen Selektor 0040h ein (ClipStack, WPlany) */
void bda_init(void)
{
    static WORD dt[2];                          /* SS != DS: nicht lokal   */
    DosGetDateTime(dt);                         /* Takt ab Mitternacht wie */
    bda_t = ((dt[1] >> 11) * 3600UL + ((dt[1] >> 5) & 63) * 60U +   /* das BIOS */
             (dt[1] & 31) * 2U) * 100UL;
    bda_last = DosQTicks();
    if (!bda_sel && (bda_sel = seg_new(0x300)) != 0)
        bda_tick();
    fapi_call(NK_SEGCTL, SEG_GPHND, SELOF((void FAR *)gp_entry),
              OFFOF((void FAR *)gp_entry));
}

/* INT 1Ah AH = 0 (Takt seit Mitternacht) fuer Win16-Programme: derselbe
   Zaehler wie 0040:006C -> CX:DX */
DWORD bda_ticks(void)
{
    if (!bda_sel)
        return 0;
    bda_tick();
    return *(DWORD FAR *)MKFP(bda_sel, 0x6C);
}

static short __far ex_nr;               /* exp_ord: Platz + 1 in modtab   */
void FAR *exp_find(LPCSTR mod, WORD ord, WORD FAR *isconst)
{
    const struct ex __far *t;
    const char __far *n;
    short i;
    *isconst = 0;
    i = ex_nr ? ex_nr : exp_builtin(mod);
    if (!i)
        return 0;
    if (modtab[i - 1].name == m_KERNEL) {
        if (ord == 114) { *isconst = 1; return MKFP(0, 8); }        /* __AHINCR  */
        if (ord == 113) { *isconst = 1; return MKFP(0, 3); }        /* __AHSHIFT */
        if (ord == 178) { *isconst = 1; return MKFP(0, win_flags()); }   /* __WINFLAGS */
        if (ord == 332)                                             /* THHOOK    */
            return (void FAR *)thhook;
        if (ord == 193) {                                           /* __0040H   */
            if (!bda_sel && (bda_sel = seg_new(0x300)) != 0)
                bda_tick();
            *isconst = 1;
            return MKFP(0, bda_sel);
        }
        if (ord == 174 || ord == 179 || ord == 181 || ord == 182 ||   /* __A000H __D000H */
            ord == 183 || ord == 190 || ord == 195) {               /* __B000H __B800H __0000H __E000H __C000H */
            static WORD zsel;                   /* Ersatz: 64 KB Nullen   */
            if (!zsel)
                zsel = seg_new(0);
            *isconst = 1;
            return MKFP(0, zsel);
        }
        if (ord == 173 || ord == 194) {                             /* __ROMBIOS, __F000H */
            static WORD rom;                    /* Ersatz: Nullen, Modell AT */
            if (!rom && (rom = seg_new(0)) != 0) {
                fmemset(MKFP(rom, 0), 0, 0xFFFF);
                *(BYTE FAR *)MKFP(rom, 0xFFFE) = 0xFC;
            }
            *isconst = 1;
            return MKFP(0, rom);
        }
    }
    n = modtab[i - 1].name;
    if (n == m_COMPOBJ || n == m_OLE2 || n == m_OLE2DISP || n == m_TYPELIB) {
        void FAR *d = ole_data(mod, ord);       /* IIDs von COMPOBJ/OLE2 (Daten) */
        if (d)
            return d;
    }
    {                                   /* Tabellen nach Ordinalzahl sortiert */
        WORD lo = 0, hi = modtab[i - 1].n;
        t = modtab[i - 1].t;
        while (lo < hi) {
            WORD m = (lo + hi) >> 1;
            if (t[m].ord < ord)
                lo = m + 1;
            else
                hi = m;
        }
        if (lo < modtab[i - 1].n && t[lo].ord == ord)
            return t[lo].fn;
    }
    return 0;
}

/* Eintrag nach Modulnummer (GetProcAddress mit Modulhandle 100h + i). Wer
   das Handle hat, bekommt das eingebaute Modul auch dann noch, wenn inzwischen
   eine echte DLL im Suchweg liegt: Das Setup von Access 2.0 holt sich
   OleInitialize, kopiert Microsofts OLE 2 und fragt dann nach
   OleUninitialize - ohne Adresse brach es am Ende ab (25.12.2026) */
void FAR *exp_ord(WORD i, WORD ord, WORD FAR *isconst)
{
    short k;
    void FAR *p;
    for (k = 0; modtab[k].name; k++)
        if (k == (short)i) {
            ex_nr = k + 1;
            p = exp_find(modtab[k].name, ord, isconst);
            ex_nr = 0;
            return p;
        }
    *isconst = 0;
    return 0;
}

/* Ordinalzahl eines eingebauten Moduls (Nummer i) zu einem Namen, 0 =
   unbekannt (GetProcAddress mit Namen, z. B. KEYBOARD.SetSpeed) */
WORD exp_byname(WORD i, LPCSTR name)
{
    const unsigned char __far *p;
    WORD l, k;
    if (i >= sizeof(modnam) / sizeof(modnam[0]))
        return 0;
    for (p = modnam[i]; (l = *p) != 0; p += l + 3) {
        for (k = 0; k < l; k++) {
            char c = name[k];
            if (c >= 'a' && c <= 'z') c -= 32;
            if (c != (char)p[1 + k])
                break;
        }
        if (k == l && !name[l])
            return p[1 + l] | (p[2 + l] << 8);
    }
    return 0;
}
