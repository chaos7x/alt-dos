/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Lader fuer Win16-Programme (NE) im Ring 3.
 *
 * Anders als der NE-Lader des Kernels (kernel/neload.c, Programme mit
 * eigener LDT je Task) laedt dieser in die LDT des GUI-Prozesses: alle
 * Win16-Programme teilen einen Adressraum wie unter Windows. Segmente
 * ueber DosAllocSeg, Codesegmente danach per NK_SEGCTL SEG_TOCODE.
 * Importe aus KERNEL, USER, GDI (und weiteren eingebauten Modulen) loest
 * exports.c ueber die Ordinalzahl auf; was fehlt, zeigt auf w16_stub und
 * steht in GUI.LOG.
 *
 * Der groesste Teil liegt in WIN16.DLL (Segment w16ldr16_TEXT); in GUI.EXE
 * bleibt nur, was WIN16.DLL holt (w16_need) und Codesegmente nachlaedt
 * (np_load) - docs/GUI-WIN16.md "WIN16.DLL".
 *
 * Format nach der veroeffentlichten NE-Beschreibung (Microsoft, "Executable
 * File Header Format"); eigener Code.
 */
#define W16_MOD                         /* beides: GUI.EXE und WIN16.DLL */
#include "gui.h"


#define STK_EXTRA 8192u           /* zusaetzlicher Stapel je Programm */

struct w16mod FAR *wm;
LPCSTR ld_dir;                          /* Verzeichnis des Moduls beim Laden */
WORD   ld_dlen;

int w16_init(void)
{
    WORD sel = seg_new(NMOD * sizeof(struct w16mod));
    if (!sel)
        return 1;
    wm = MKFP(sel, 0);
    fmemset((void FAR *)wm, 0, NMOD * sizeof(struct w16mod));
    return 0;
}

static char lpath[128];
static WORD lh = 0xFFFF;                /* Handle der Datei beim Laden,
                                           0xFFFF = keine offen         */
static unsigned long lpos;
static BYTE nh[64];                     /* NE-Kopf                       */
static WORD tsel;                       /* Kopftabellen (Segment)        */
static WORD tbase;                      /* Dateistelle des NE-Kopfes     */
static BYTE rb[8 * 32];
static BYTE mz[64];                     /* MZ-Kopf, nur beim Lesen des
                                           Kopfes gebraucht (gemeinsam) */
static WORD nmiss;

#define W(p)    (*(WORD *)(p))
#define TB(o)   (*(BYTE FAR *)MKFP(tsel, (o)))
#define TW(o)   (*(WORD FAR *)MKFP(tsel, (o)))

/* Datei des Laders schliessen und vergessen: w16_ord_byname stellt die
   Stelle nur her, wenn noch eine offen ist - sonst verstellte es mit dem
   alten Handle die Datei, die das Programm inzwischen unter derselben
   Nummer offen hat (Lotus 1-2-3 5.0: GetProcAddress mit Namen mitten im
   Entpacken setzte das Archiv auf eine alte Stelle, "cannot transfer") */
static void lh_close(void)
{
    DosClose(lh);
    lh = 0xFFFF;
}
/* Datei der letzten Ressource bleibt offen, bis die Oberflaeche nichts zu
   tun hat (main.c), ein anderes Modul dran ist oder jemand Dateien
   loescht, umbenennt oder zum Schreiben oeffnet: NOTEPAD holt beim Start
   13 Ressourcen, jede kostete eine Suche im Verzeichnis */
static WORD rh = 0xFFFF, rh_m;
void rh_drop(void)
{
    if (rh != 0xFFFF)
        DosClose(rh);
    rh = 0xFFFF;
}
static int lseek(unsigned long p)
{
    lpos = p;
    return NK_FAILED(DosSeek(lh, &lpos));
}
static int lread_near(void *b, WORD n)
{
    lpos += n;                          /* Stelle mitzaehlen (w16_ord_byname) */
    return DosRead(lh, b, n) != n;
}
static BYTE np_busy;
static int lread_sel(WORD sel, WORD off, WORD n)
{
    WORD r;
    while (n) {
        WORD k = n > 0x4000 ? 0x4000 : n;
        r = fapi_sel(NK_READ, sel, lh, off, k);
        lpos += r;
        if (r != k)
            return 1;
        if (!np_busy)                   /* nicht im #NP-Weg              */
            gdi_ptrpoll();
        off += k;
        n -= k;
    }
    return 0;
}

#pragma code_seg("w16ldr16_TEXT", "W16CODE")
/* Eintrag `ord` der Eintragstabelle (Kopie in ent_sel) -> Segment/Offset */
static int ent_lookup(struct w16mod FAR *w, WORD ord, WORD FAR *seg, WORD FAR *off)
{
    BYTE FAR *e = MKFP(w->ent_sel, 0);
    WORD i = 0, n, k = 1;
    BYTE ty;
    while (i < w->ent_len) {
        n = e[i];
        if (!n)
            break;
        ty = e[i + 1];
        i += 2;
        if (ty == 0) {                          /* leere Nummern         */
            k += n;
            continue;
        }
        if (ord < k)                            /* in der Luecke davor: gibt */
            return 1;                           /* es nicht (SIMBA.DLL 44)   */
        if (ord < k + n) {
            i += (ord - k) * (ty == 0xFF ? 6 : 3);
            if (ty == 0xFF) {
                *seg = e[i + 3];
                *off = e[i + 4] | (e[i + 5] << 8);
            } else {
                *seg = ty;
                *off = e[i + 1] | (e[i + 2] << 8);
            }
            return 0;
        }
        i += n * (ty == 0xFF ? 6 : 3);
        k += n;
    }
    return 1;
}

/* Modulname Nr. k (1..) aus der Referenztabelle */
static void modname(WORD k, char *d)
{
    WORD o = TW(W(nh + 0x28) + (k - 1) * 2), l, i;
    o += W(nh + 0x2A);
    l = TB(o);
    for (i = 0; i < l && i < 8; i++)
        d[i] = TB(o + 1 + i);
    d[i] = 0;
}

/* ---- Aufrufspur (SET GUITRACE=1) ----
   Jeder Import bekommt einen Vorschaltcode (24 Byte):
     push ds; push ax; mov ax,GUI-DS; mov ds,ax; mov ax,Kennung;
     call far tr_common; pop ax; pop ds; jmp far Ziel
   tr_common (gcrt.asm) legt die Kennung in einen Ring; tr_dump schreibt
   die letzten Aufrufe ins GUI.LOG (bei MessageBox und Abbruch). Die
   Stummel liegen je Modul in einem eigenen Segment, das nach dem Laden
   zu Code wird. */
BYTE  w16_trace;
char  tr_dlls[40];      /* SET GUITRACEDLL=VBA,TYPELIB: auch diese DLLs */
/* Spurnummer 14..15 fuer eine echte DLL aus GUITRACEDLL, sonst 0 (1..13
   sind die eingebauten Module). Vorsicht:
   DLLs exportieren auch Daten (GUIDs) - nur Module nennen, deren Importe
   Funktionen sind. */
static WORD tr_dllid(const char *mn)
{
    WORD k = 14, i = 0, j;
    while (tr_dlls[i] && k <= 15) {
        for (j = 0; tr_dlls[i + j] && tr_dlls[i + j] != ',' && mn[j]
             && (tr_dlls[i + j] | 0x20) == (mn[j] | 0x20); j++)
            ;
        if (!mn[j] && (!tr_dlls[i + j] || tr_dlls[i + j] == ','))
            return k;
        while (tr_dlls[i] && tr_dlls[i] != ',')
            i++;
        if (tr_dlls[i])
            i++;
        k++;
    }
    return 0;
}
WORD  tr_ring[128], tr_pos;
WORD  tr_dseg;          /* Rueckgaben + Schattenstapel (gcrt.asm TR_*) */
void __far __cdecl tr_common(void);
static WORD tr_sel, tr_off;
static void FAR *tr_thunk(void FAR *fp, WORD id)
{
    BYTE FAR *t;
    void FAR *tc = (void FAR *)tr_common;
    if (!tr_dseg) {
        tr_dseg = seg_new(800 + (NWT + 1) * 512);
        if (!tr_dseg)
            return fp;
    }
    if (!tr_sel) {
        tr_sel = seg_new(0xFFF0u);
        tr_off = 0;
        if (!tr_sel)
            return fp;
    }
    if (tr_off > 0xFFF0u - 24)
        return fp;
    t = MKFP(tr_sel, tr_off);
    t[0] = 0x1E; t[1] = 0x50;
    t[2] = 0xB8; *(WORD FAR *)(t + 3) = gui_ds;
    t[5] = 0x8E; t[6] = 0xD8;
    t[7] = 0xB8; *(WORD FAR *)(t + 8) = id;
    t[10] = 0x9A; *(WORD FAR *)(t + 11) = OFFOF(tc); *(WORD FAR *)(t + 13) = SELOF(tc);
    t[15] = 0x58; t[16] = 0x1F;
    t[17] = 0xEA; *(WORD FAR *)(t + 18) = OFFOF(fp); *(WORD FAR *)(t + 20) = SELOF(fp);
    t[22] = t[23] = 0x90;
    tr_off += 24;
    return MKFP(tr_sel | 3, tr_off - 24);
}
WORD API AllocDStoCSAlias(WORD s);
void FAR *tr_entry(void FAR *fp, WORD id)
{
    static WORD cs2;
    WORD os = tr_sel, oo = tr_off;
    void FAR *r;
    static WORD s2, o2;
    if (!w16_trace || !fp)
        return fp;
    if (!s2) {
        s2 = seg_new(0xFFF0u);
        cs2 = AllocDStoCSAlias(s2);
    }
    tr_sel = s2; tr_off = o2;
    r = tr_thunk(fp, id);
    o2 = tr_off;
    tr_sel = os; tr_off = oo;
    return MKFP(cs2 | 3, OFFOF(r));
}
/* Spaete Bindung (14.12.2026): Ein selbstladendes Modul fragt beim
   Entpacken per EntryAddrProc nach Eintraegen eines Moduls, das gerade
   selbst noch seine DLLs laedt (Kreis CDRGFX50 -> CDRFNT50 -> CDRGFX50,
   CorelDRAW 5). Windows legt die Moduldatenbank vor den Importen an;
   hier gibt es das Modul erst danach. Statt 0 (der Lader bricht dann ab)
   bekommt der Modulverweis einen Platzhalter FExxh, EntryAddrProc darauf
   einen Stummel: push ds; push ax; mov ax,GUI-DS; mov ds,ax; mov ax,Stelle;
   call far lb_common; pop ax; pop ds; jmp far Ziel. Beim ersten Aufruf
   traegt lb_resolve das Ziel ein (Modul ist dann geladen). Nur fuer
   Funktionen - exportierte Daten gingen so nicht. */
#define NLB 8
static int ld_find(LPCSTR mn);
static char __far lb_nm[NLB][9];
static WORD lb_sel, lb_cs, lb_off;
void __far __cdecl lb_common(void);
WORD lb_hmod(LPCSTR mn)
{
    WORD i, k;
    if (ld_find(mn) < 0)                /* nicht im Laden: wirklich fehlend */
        return 0;
    for (i = 0; i < NLB && lb_nm[i][0]; i++)
        if (!fstricmp(lb_nm[i], mn))
            return 0xFE00 | i;
    if (i == NLB)
        return 0;
    for (k = 0; k < 8 && mn[k]; k++)
        lb_nm[i][k] = mn[k];
    lb_nm[i][k] = 0;
    return 0xFE00 | i;
}
/* Platzhalter -> echtes Handle, sobald das Modul da ist (sonst 0) */
WORD lb_real(WORD h)
{
    WORD API GetModuleHandle(LPCSTR name);
    return (h & 0xFF00) == 0xFE00 && (h & 0xFF) < NLB && lb_nm[h & 0xFF][0] ?
           GetModuleHandle((LPCSTR)lb_nm[h & 0xFF]) : 0;
}
DWORD lb_entry(WORD h, WORD ord)
{
    BYTE FAR *t;
    void FAR *tc = (void FAR *)lb_common;
    int m = w16_byname(lb_nm[h & 0xFF]);
    if ((h & 0xFF) >= NLB)
        return 0;
    if (m >= 0)
        return (DWORD)w16_entry(m, ord);
    if (!lb_sel) {
        lb_sel = seg_new(0x1000);
        lb_cs = lb_sel ? AllocDStoCSAlias(lb_sel) : 0;
        if (!lb_cs)
            return 0;
    }
    if (lb_off > 0x1000 - 32)
        return 0;
    t = MKFP(lb_sel, lb_off);
    t[0] = 0x1E; t[1] = 0x50;
    t[2] = 0xB8; *(WORD FAR *)(t + 3) = gui_ds;
    t[5] = 0x8E; t[6] = 0xD8;
    t[7] = 0xB8; *(WORD FAR *)(t + 8) = lb_off;
    t[10] = 0x9A; *(WORD FAR *)(t + 11) = OFFOF(tc); *(WORD FAR *)(t + 13) = SELOF(tc);
    t[15] = 0x58; t[16] = 0x1F;
    t[17] = 0xEA; *(DWORD FAR *)(t + 18) = 0;
    t[22] = (BYTE)(h & 0xFF);
    *(WORD FAR *)(t + 24) = ord;
    lb_off += 32;
    if (w16_trace) {
        static const char __far k1[] = "  spaete Bindung: ", k2[] = "    Nummer ";
        glogfs(k1, lb_nm[h & 0xFF]);
        glogfn(k2, ord);
    }
    return MAKELONG(lb_off - 32, lb_cs | 3);
}
void __far lb_resolve(WORD off)
{
    BYTE FAR *t = MKFP(lb_sel, off);
    int m = w16_byname(lb_nm[t[22]]);
    void FAR *fp = m >= 0 ? w16_entry(m, *(WORD FAR *)(t + 24)) : 0;
    if (!fp) {
        static const char __far k1[] = "spaete Bindung gescheitert: ", k2[] = "  Nummer ";
        glogfs(k1, lb_nm[t[22]]);
        glogfn(k2, *(WORD FAR *)(t + 24));
    }
    *(DWORD FAR *)(t + 18) = (DWORD)fp;
}
/* GUITRACE=2: jeden Aufruf sofort (langsam, nur zur Fehlersuche) */
void __far tr_logall(WORD id)
{
    glogn("T ", TR_SHOW(id & 0x7FFF));
}
/* Rueckgabe (AX, DX) eines Imports, Watcom: AX, DX */
void __far tr_logret(WORD ax, WORD dx)
{
    glogn("R ", ax);
    glogn("  DX ", dx);
}
void tr_dump(const char *why)
{
    WORD i, n = tr_pos > 128 ? 128 : tr_pos;
    if (!w16_trace)
        return;
    glog(why);
    for (i = tr_pos - n; i != tr_pos; i++) {
        WORD k = i & 127;
        glogn("  Aufruf (Modul<<12|Nummer) ", TR_SHOW(tr_ring[k] >= 0xF000u ? tr_ring[k] : tr_ring[k] & 0x7FFF));
        if (tr_dseg && ((WORD FAR *)MKFP(tr_dseg, 512))[k]) {
            glogn("    AX ", ((WORD FAR *)MKFP(tr_dseg, 0))[k]);
            glogn("    DX ", ((WORD FAR *)MKFP(tr_dseg, 256))[k]);
        }
    }
}

/* F12: je Task die offenen Aufrufe (Schattenstapel, innerster zuletzt) -
   zeigt, worin eine haengende Task steckt */
void tr_tasks(void)
{
    WORD t, i, d;
    if (!w16_trace || !tr_dseg)
        return;
    for (t = 0; t < NWT; t++) {
        if (!wt[t].used)
            continue;
        d = ((WORD FAR *)MKFP(tr_dseg, 768))[t + 1];
        glogs("Task ", wt[t].name);
        glogn(" offene Aufrufe ", d);
        for (i = 0; i < d && i < 32; i++)
            glogn("   ", TR_SHOW(*(WORD FAR *)MKFP(tr_dseg, 800 + (t + 1) * 512 + i * 16 + 6) & 0x7FFF));
    }
}

#pragma aux lsl_p = 0x0F 0x03 0xC3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];
static unsigned lsl_p(unsigned sel);    /* LSL ax,bx; Fehler 0           */
/* Kette (nicht additiv) bzw. einmal (additiv) eintragen. Die Kette endet
   bei FFFFh, ausserdem wie bei Windows/Wine, wenn das naechste Glied auf
   sich selbst zeigt oder ausserhalb des Segments liegt: Delphi 1 (Calmira)
   legt im Datensegment Selektor-Eintraege ohne Kette an, dort steht im
   Wort schon Inhalt - ohne die Pruefung lief die Schleife endlos. */
static void patch_chain(WORD sel, WORD cur, BYTE src, BYTE fl, WORD tsg, WORD toff)
{
    WORD nxt, lim = lsl_p(sel);
    WORD w = (src & 0x0F) == 3 ? 3 : 1;    /* Breite - 1             */
    for (;;) {
        BYTE FAR *p;
        if (cur > lim || lim - cur < w)         /* Glied ausserhalb     */
            break;
        p = MKFP(sel, cur);
        nxt = *(WORD FAR *)p;
        switch (src & 0x0F) {
        case 0:
            if (fl & 4) *p += (BYTE)toff; else *p = (BYTE)toff;
            break;
        case 2:
            *(WORD FAR *)p = tsg;
            break;
        case 3:
            if (fl & 4)
                *(WORD FAR *)p += toff;
            else
                *(WORD FAR *)p = toff;
            *(WORD FAR *)(p + 2) = tsg;
            break;
        case 5:
            if (fl & 4) *(WORD FAR *)p += toff; else *(WORD FAR *)p = toff;
            break;
        default:
            break;
        }
        if (fl & 4 || nxt == 0xFFFF || (src & 0x0F) == 0 || nxt == cur)
            break;
        cur = nxt;
    }
}
static void pend_add(WORD sel, WORD cur, BYTE src, BYTE fl, WORD ord, BYTE code, BYTE who);
static char __far *pend_nm;                     /* Import ueber Namen    */
/* Module, die gerade laden (aeusserstes zuerst): Importe aus ihnen
   werden gemerkt und nach ihrem Laden eingetragen (pend_apply) */
#define NLDS 8
static char __far ld_name[NLDS][9];
static BYTE __far ld_ref[NLDS];         /* Verweise aus Kreisen (wie Windows:
                                           MSCUISTF haelt lcomstf, das das
                                           Programm wieder freigibt)      */
static BYTE ld_sp;
static int ld_find(LPCSTR mn)
{
    int i;
    for (i = 0; i < ld_sp; i++)
        if (!fstricmp(mn, ld_name[i]))
            return i;
    return -1;
}
#define RL_N 512
static int reloc_seg(struct w16mod FAR *w, int s)
{
    static WORD cnt;
    WORD i, j, src, fl, a, b, tsg, toff, cur;
    static char mn[10];
    WORD isc;
    void FAR *fp;
    WORD sel = w->seg[s].sel, n = 32;
    BYTE FAR *q0 = (BYTE FAR *)rb;
    static WORD __far rl_sel;           /* 4 KB, bleibt: Word und Excel   */
    if (!rl_sel)                        /* haben bis zu 900 je Segment    */
        rl_sel = seg_new(RL_N * 8);     /* (6.9, B31)                     */
    if (rl_sel)
        q0 = MKFP(rl_sel, 0), n = RL_N;
    if (lread_near(&cnt, 2))
        return 1;
    for (i = 0; i < cnt; i += n) {
        WORD k = cnt - i > n ? n : cnt - i;
        if (lread_sel(SELOF(q0), OFFOF(q0), k * 8))
            return 1;
        for (j = 0; j < k; j++) {
            BYTE FAR *r = q0 + j * 8;
            src = r[0];
            fl = r[1];
            cur = *(WORD FAR *)(r + 2);
            a = *(WORD FAR *)(r + 4);
            b = *(WORD FAR *)(r + 6);
            switch (fl & 3) {
            case 0:                             /* intern                */
                if ((a & 0xFF) == 0xFF) {
                    if (ent_lookup(w, b, &tsg, &toff))
                        continue;
                } else {
                    tsg = a & 0xFF;
                    toff = b;
                }
                if (!tsg || tsg > w->nseg)
                    continue;
                tsg = w->seg[tsg - 1].sel;
                break;
            case 1:                             /* Import Ordinalzahl    */
                modname(a, mn);
                fp = exp_find(mn, b, &isc);
                if (!fp && !isc)
                    fp = w16_entry(w16_byname(mn), b);
                if (!fp && !isc && (tsg = ld_find(mn)) != (WORD)-1) {
                    pend_add(sel, cur, (BYTE)src, (BYTE)fl, b, !(w->seg[s].flags & 1), (BYTE)tsg);
                    continue;
                }
                /* Spur nur fuer eingebaute Module: echte DLLs exportieren
                   auch Daten, oft im Codesegment (z. B. die IIDs von
                   COMPOBJ) - ein Spur-Thunk davor wurde zur GUID */
                if (!fp) {
                    glogn(mn, b);
                    nmiss++;
                    fp = (void FAR *)w16_stub;
                }
                else if (w16_trace && !isc && exp_builtin(mn) && !ole_data(mn, b) &&
                         !(!fstricmp(mn, "KERNEL") && (b == 91 || b == 102 || b == 55 || b == 56)) &&
                         fstricmp(mn, "WIN87EM"))
                    fp = tr_thunk(fp, TR_ID(exp_builtin(mn), b)
                                  | (!fstricmp(mn, "KERNEL") && (b == 55 || b == 56) ? 0x8000u : 0));
                else if (w16_trace && !isc && tr_dllid(mn))
                    fp = tr_thunk(fp, TR_ID(tr_dllid(mn), b));
                tsg = SELOF(fp);
                toff = OFFOF(fp);
                if (isc)
                    tsg = toff;
                break;
            case 2: {                           /* Import Name           */
                WORD o = W(nh + 0x2A) + b, l = TB(o), q;
                static char __far nm[128];      /* C++-Namen von Borland */
                for (q = 0; q < l && q < sizeof(nm) - 1; q++)   /* sind lang */
                    nm[q] = TB(o + 1 + q);
                nm[q] = 0;
                modname(a, mn);
                {
                    int bi = exp_builtin(mn), mm;
                    WORD od;
                    fp = 0;
                    isc = 0;
                    if (bi) {
                        od = exp_byname(bi - 1, nm);
                        if (od)
                            fp = exp_find(mn, od, &isc);
                    } else if ((mm = w16_byname(mn)) >= 0 &&
                               (od = w16_ord_byname(mm, nm)) != 0)
                        fp = w16_entry(mm, od);
                    else if (mm < 0 && (tsg = ld_find(mn)) != (WORD)-1) {
                        pend_nm = nm;           /* laedt gerade (Kreis)  */
                        pend_add(sel, cur, (BYTE)src, (BYTE)fl, 0, !(w->seg[s].flags & 1), (BYTE)tsg);
                        pend_nm = 0;
                        continue;
                    }
                }
                if (!fp) {
                    glogs("Import ueber Namen fehlt: ", nm);
                    nmiss++;
                    fp = (void FAR *)w16_stub;
                }
                tsg = SELOF(fp);
                toff = OFFOF(fp);
                if (isc)
                    tsg = toff;
                break;
            }
            default:
                continue;                       /* OSFIXUP               */
            }
            patch_chain(sel, cur, src, fl, tsg, toff);
        }
    }
    return 0;
}

/* Importe einer DLL aus dem Programm, das sie gerade nachlaedt (Word 6:
   WWINTL.DLL ruft 54 Funktionen von WINWORD.EXE). Windows legt das Modul
   des Programms vor seinen DLLs an; hier laden die DLLs zuerst, also
   merken und nach dem Laden des Programms eintragen (pend_apply) */
struct pend { WORD sel, cur, ord; BYTE src, fl, code, who; char nm[80]; };
#define NPEND 256
static WORD pend_sel, pend_n;
static void pend_add(WORD sel, WORD cur, BYTE src, BYTE fl, WORD ord, BYTE code, BYTE who)
{
    struct pend FAR *p;
    if (!pend_sel && !(pend_sel = seg_new(NPEND * sizeof(struct pend))))
        return;
    if (pend_n >= NPEND) {
        glogn("Zu viele Importe aus einem Modul, das noch laedt: ", ord);
        return;
    }
    p = (struct pend FAR *)MKFP(pend_sel, pend_n * sizeof(struct pend));
    p->sel = sel; p->cur = cur; p->ord = ord;
    p->src = src; p->fl = fl; p->code = code; p->who = who;
    p->nm[0] = 0;
    if (pend_nm)
        fstrncpy(p->nm, pend_nm, sizeof(p->nm));
    pend_n++;
}
#pragma aux lar_p = 0x0F 0x02 0xC3 0x74 0x02 0x31 0xC0 \
    0x88 0xE3 0x80 0xE3 0x1A 0x80 0xFB 0x10 0x75 0x03 0x80 0xCC 0x0A \
    __parm [__bx] __value [__ax] __modify [__bx];
unsigned lar_p(unsigned sel);           /* LAR ax,bx; Fehler 0           */
static void pend_apply(int m, BYTE who)
{
    WORD i, k = 0, g;
    for (i = 0; i < pend_n; i++) {
        struct pend FAR *p = (struct pend FAR *)MKFP(pend_sel, i * sizeof(struct pend));
        void FAR *fp;
        if (p->who != who) {                    /* anderes Modul: bleibt */
            if (k != i)
                fmemcpy(MKFP(pend_sel, k * sizeof(struct pend)), (void FAR *)p,
                        sizeof(struct pend));
            k++;
            continue;
        }
        if (m < 0)                              /* Laden gescheitert     */
            continue;
        fp = w16_entry(m, p->nm[0] ? w16_ord_byname(m, p->nm) : p->ord);
        if (!fp) {
            glogn("Import aus dem Programm fehlt: ", p->ord);
            fp = (void FAR *)w16_stub;
        }
        if (p->code && !(lar_p(p->sel) & 0x8000u))
            continue;                   /* verworfen: np_load loest beim
                                           Neuladen direkt auf           */
        if (p->code)
            g = xw_todata(p->sel);
        patch_chain(p->sel, p->cur, p->src, p->fl, SELOF(fp), OFFOF(fp));
        if (p->code)
            fapi_call(NK_SEGCTL, SEG_TOCODE, p->sel, g);
    }
    pend_n = k;
}

/* Prologe exportierter Funktionen einer DLL wie der Lader von Windows:
   "push ds; pop ax; nop" bzw. "mov ax,ds; nop" wird bei Eintraegen mit
   gemeinsamen Daten (Flag 2) zu "mov ax, DGROUP" - sonst liefe die DLL
   mit dem DS des Aufrufers (Excel: XLINTL las seine Tabellen aus dem
   Datensegment von Excel). Vorlage: Wine NE_FixupSegmentPrologs
   (wine-20020228, X11-Lizenz). Programme (EXE) bleiben, wie sie sind:
   ihre Rueckrufe bekommen DS ueber call16. */
static void fix_prologs(struct w16mod FAR *w, int only)
{
    BYTE FAR *e = MKFP(w->ent_sel, 0);
    WORD p = 0, n, i, dg;
    if (!(w->flags & 0x8000u) || !w->autodata || w->autodata > w->nseg)
        return;
    dg = w->seg[w->autodata - 1].sel;
    while (p + 2 <= w->ent_len && (n = e[p]) != 0) {
        BYTE ind = e[p + 1];
        p += 2;
        if (!ind)                               /* leere Eintraege      */
            continue;
        for (i = 0; i < n && p < w->ent_len; i++) {
            BYTE fl = e[p], sg;
            WORD off;
            BYTE FAR *f;
            if (ind == 0xFF) {                  /* verschiebbar, 6 Byte  */
                sg = e[p + 3];
                off = *(WORD FAR *)(e + p + 4);
                p += 6;
            } else {                            /* fest, 3 Byte          */
                sg = ind;
                off = *(WORD FAR *)(e + p + 1);
                p += 3;
            }
            if (!(fl & 2) || !sg || sg > w->nseg || (w->seg[sg - 1].flags & 1) ||
                (only < 0 ? w->seg[sg - 1].lazy != 0 : sg - 1 != only) ||
                (DWORD)off + 3 > (w->seg[sg - 1].minalloc ? (DWORD)w->seg[sg - 1].minalloc : 0x10000UL))
                continue;
            f = MKFP(w->seg[sg - 1].sel, off);
            if (f[2] != 0x90)
                continue;
            if ((f[0] == 0x1E && f[1] == 0x58) || (f[0] == 0x8C && f[1] == 0xD8)) {
                f[0] = 0xB8;                    /* mov ax, DGROUP        */
                *(WORD FAR *)(f + 1) = dg;
            }
        }
    }
}

/* Importierte Module eines NE-Moduls -> Segment: Pfad (128 Byte), dann
   bei DS_NAMES Zahl und je Name 13 Byte ("NAME.DLL"). Wie Windows laedt
   der Lader DLLs, die nicht eingebaut sind, vor dem Modul selbst (eigene
   Imports zuerst, LibEntry ueber LoadLibrary) - Excel/Word bringen OLE2,
   VBA, SDM usw. mit. Die Kopf-Puffer (nh, lh) sind danach wieder frei. */
#define DS_NAMES 128
#define DS_MAX   20
/* Modulname (residente Namen, Eintrag 0) der zuletzt mit dep_scan
   gelesenen Datei - Windows sucht Importe nach Modul-, nicht Dateinamen:
   STRESS.EXE (Modul "stress2") importiert aus STRESS.DLL (Modul STRESS),
   DBWIN.EXE (DBWINEXE) aus DBWIN.DLL (SDK 3.1) */
static char __far dep_mod[9];
static BYTE __far dep_ole;              /* ... importiert OLE 2          */
static WORD dep_scan(LPCSTR path)
{
    WORD sel, n, i, o, l, k, t0, tl, ts = 0;
    BYTE FAR *d;
    dep_mod[0] = 0;
    dep_ole = 0;
    sel = seg_new(DS_NAMES + 1 + DS_MAX * 13);
    if (!sel)
        return 0;
    d = MKFP(sel, 0);
    fstrncpy((char FAR *)d, path, DS_NAMES);
    d[DS_NAMES - 1] = 0;
    d[DS_NAMES] = 0;
    fstrncpy(lpath, path, sizeof(lpath));
    lh = DosOpen(lpath);
    if (NK_FAILED(lh))
        return sel;
    if (lread_near(mz, 64) || mz[0] != 'M' || mz[1] != 'Z')
        goto out;
    tbase = W(mz + 0x3C);
    if (lseek(tbase) || lread_near(nh, 64) || nh[0] != 'N' || nh[1] != 'E')
        goto out;
    if (!lseek(tbase + W(nh + 0x26)) && !lread_near(mz, 9) && mz[0] && mz[0] < 9) {
        for (i = 0; i < mz[0]; i++)
            dep_mod[i] = mz[1 + i];
        dep_mod[i] = 0;
    }
    n = W(nh + 0x1E);
    t0 = W(nh + 0x28);
    tl = W(nh + 4) > t0 ? W(nh + 4) - t0 : 0;
    if (!n || !tl || tl > 0x4000)
        goto out;
    ts = seg_new(tl);
    if (!ts || lseek(tbase + t0) || lread_sel(ts, 0, tl))
        goto out;
    for (i = 0, k = 0; i < n && k < DS_MAX; i++) {
        char FAR *q = (char FAR *)d + DS_NAMES + 1 + k * 13;
        WORD j;
        o = *(WORD FAR *)MKFP(ts, i * 2) + W(nh + 0x2A) - t0;
        if (o >= tl)
            continue;
        l = *(BYTE FAR *)MKFP(ts, o);
        for (j = 0; j < l && j < 8 && o + 1 + j < tl; j++)
            q[j] = *(char FAR *)MKFP(ts, o + 1 + j);
        q[j] = 0;
        if (j && exp_olemod(q))
            dep_ole = 1;
        if (!j || exp_builtin(q))
            continue;
        fstrncpy(q + j, ".DLL", 5);
        k++;
    }
    d[DS_NAMES] = (BYTE)k;
out:
    if (ts)
        seg_del(ts);
    lh_close();
    return sel;
}

/* fertig geladenes Codesegment zu Code; DISCARDABLE (NE-Flag 1000h) und
   aus der Datei: der Kernel darf es bei Speichermangel verwerfen statt
   auslagern (SEG_DISCARD), np_load laedt es beim naechsten Zugriff neu */
static void seg_code(struct w16seg FAR *g)
{
    fapi_call(NK_SEGCTL, SEG_TOCODE, g->sel, xw_dx());
    if (w16_lazy && g->fpos && (g->flags & 0x1000))
        fapi_call(NK_SEGCTL, SEG_DISCARD, g->sel, 0);
}

#pragma code_seg("w16ldr_TEXT", "CODE")
/* MZ- und NE-Kopf der offenen Datei (lh) lesen, Tabellen vom Kopf bis
   zum Ende der Eintragstabelle in ein Segment (tsel) */
static int hdr_read(void)
{
    WORD tlen;
    if (lread_near(mz, 64) || mz[0] != 'M' || mz[1] != 'Z')
        return 1;
    tbase = W(mz + 0x3C);
    if (lseek(tbase) || lread_near(nh, 64) || nh[0] != 'N' || nh[1] != 'E')
        return 1;
    tlen = W(nh + 4) + W(nh + 6);
    if (W(nh + 0x2A) > tlen)
        tlen = W(nh + 0x2A) + 0x400;
    if (tlen < 0x40)
        tlen = 0x40;
    tsel = seg_new(tlen);
    return !tsel || lseek(tbase) || lread_sel(tsel, 0, tlen);
}

#pragma code_seg("w16ldr16_TEXT", "W16CODE")
/* Iterierte Daten (Segmentflag 0008h, so legen Borland-Linker das
   Datensegment von Delphi-1-Programmen ab, z. B. Calmira): Folge von
   Saetzen { WORD Wiederholungen, WORD Laenge, Laenge Byte }, ausgepackt
   ab Offset 0. Rohdaten in ein Hilfssegment, dann ausbreiten; mehr als
   ins Segment passt, wird abgeschnitten. 1 = Fehler. */
static int seg_iter(WORD sel, WORD len)
{
    WORD tmp, i = 0, o = 0, lim = lsl_p(sel), r, n;
    BYTE FAR *t;
    if (!len || !(tmp = seg_new(len)))
        return 1;
    if (lread_sel(tmp, 0, len)) {
        seg_del(tmp);
        return 1;
    }
    t = MKFP(tmp, 0);
    while (len - i >= 4) {
        r = *(WORD FAR *)(t + i);
        n = *(WORD FAR *)(t + i + 2);
        i += 4;
        if (n > len - i)
            break;
        while (r--) {
            if (!n || o > lim || lim - o < n - 1)
                break;
            fmemcpy(MKFP(sel, o), t + i, n);
            o += n;
        }
        i += n;
    }
    seg_del(tmp);
    return 0;
}

/* Inhalt und Relokationen eines Segments (Datei offen, Kopf in nh/tsel) */
static int seg_read(struct w16mod FAR *w, int s, WORD o, WORD len, WORD sh)
{
    if (lseek((unsigned long)o << sh))
        return 1;
    if (w->seg[s].flags & 0x0008) {             /* iterierte Daten       */
        if (seg_iter(w->seg[s].sel, len))
            return 1;
    } else if (len ? lread_sel(w->seg[s].sel, 0, len) :
              (lread_sel(w->seg[s].sel, 0, 0x8000U) ||
               lread_sel(w->seg[s].sel, 0x8000U, 0x8000U)))
        return 1;
    if (w->seg[s].flags & 0x100)
        return lseek(((unsigned long)o << sh) + (len ? len : 0x10000UL)) ||
               reloc_seg(w, s);
    return 0;
}

#pragma code_seg("w16ldr_TEXT", "CODE")
/* Laden bei Bedarf wie Windows (LOADONCALL): Codesegmente ohne PRELOAD
   (Flag 40h) legt w16_load nur an (Seiten erst beim Zugriff) und setzt
   P = 0; der erste Zugriff gibt #NP, der Kernel ruft np_entry (gcrt.asm,
   NK_SEGCTL SEG_NPHND) und np_load liest Inhalt und Relokationen nach.
   Kommt der Zugriff mitten aus dem Lader (LibEntry einer DLL), sichert
   np_load dessen Kopfpuffer (nh, tsel, lh, Stelle) und stellt sie danach
   her; np_busy laesst einen zweiten Thread (Ton) warten. Word 6 und
   Excel 5 lasen vorher 3,2/3,5 MB beim Start. */
BYTE w16_lazy = 1;                      /* SET GUILAZY=0 schaltet ab      */
static BYTE np_busy;
/* np_busy belegen, 0 = war frei (am Stueck: zwei Threads) */
static BYTE np_take(BYTE NP *p);
#pragma aux np_take = "mov al,1" "xchg al,[bx]" __parm [__bx] __value [__al];
/* Zugesagter Speicher, den np_load fuer Kopf und Puffer hergibt: ein
   Codesegment eines laufenden Programms muss sich immer nachladen lassen,
   sonst endet die Oberflaeche. Kostet keine Seite, solange niemand
   hineinschreibt (386; 5.x belegt Segmente ganz: kein Vorrat) */
#ifdef CPU386
#define NP_RES 0x4000
static WORD np_res;
#endif

/* Eigene Codesegmente von GUI.EXE verwerfbar (6.6, docs/OPTIMIERUNG.md
   A3, wie Windows bei Code aus der EXE): bei Speichermangel gibt der
   Kernel sie frei statt sie auszulagern, der naechste Zugriff gibt #NP
   und gx_reload liest Inhalt und Relokationen neu aus GUI.EXE (Pfad ueber
   MODULE_NAME mit Kennung 0). Nur Segmente hinter dem, in dem dieser
   Lader steht (#NP-Weg: gcrt, main, krnl und w16ldr bleiben da; war es
   selbst verworfen, wartete np_load auf np_busy, also auf sich selbst),
   und vor dem ersten mit Teilen aus GXFLAGS (print.c, -zc: Texte im Code,
   die der Kernel per Zeiger lesen koennte). Die Segmente von WIN16.DLL
   sind nicht verwerfbar (dort gilt dasselbe, und np_read braucht exp_find
   fuer die Importe). GUI.EXE hat nur interne Relokationen. */
static WORD gx_lo, gx_hi;               /* LDT-Indizes [gx_lo, gx_hi)    */
static int gx_reload(WORD sel);
#define GX_SEGTAB(s) (W(nh + 0x22) + ((s) - 1) * 8)     /* in tsel       */
/* Beim Nachladen selbst nichts mehr anfordern: war die Zusage (RAM und
   Auslagerungsdatei) gerade ausgeschoepft, endete die ganze Oberflaeche
   mitten im Betrieb (2 MB mit sieben Programmen, 23.12.2026). Kopf und
   Segmenttabelle von GUI.EXE (gx_ts) und der Puffer fuer Relokationen
   (gx_buf) bleiben daher von Anfang an da. */
static WORD gx_ts, gx_buf, gx_tab, gx_sh;
#define GXW(o) (*(WORD FAR *)MKFP(gx_ts, gx_tab + (s - 1) * 8 + (o)))
/* Die GUI hat zwei Threads (Ton). Waehrend einer nachlaedt, laeuft der
   andere weiter: das Segment bleibt daher P = 0, bis es fertig ist (der
   andere bekommt #NP und wartet an np_busy), geladen wird ueber einen
   Alias - als Datensegment gab der Aufruf Ausnahme 13 (386SX 2 MB,
   23.12.2026). Und nichts aus DGROUP (lh, lpos, lpath): damit kann der
   andere gerade selbst laden. Pfad und Stelle liegen hinter gx_buf. */
#define GX_PATH 256
#define GX_POS  (GX_PATH + 128)
#define GX_NSEG 8
static WORD __far gx_al[GX_NSEG];       /* Alias je Segment ab gx_lo     */
static int gx_bufnew(void)
{
    return !gx_buf && !(gx_buf = seg_new(GX_POS + 4));
}
static int gx_seek(WORD h, unsigned long p)
{
    *(unsigned long FAR *)MKFP(gx_buf, GX_POS) = p;
    return NK_FAILED(fapi_sel(NK_SEEK, gx_buf, h, GX_POS, 0));
}
static int gx_read(WORD h, WORD sel, WORD off, WORD n)
{
    for (; n; ) {
        WORD k = n > 0x4000 ? 0x4000 : n;
        if (fapi_sel(NK_READ, sel, h, off, k) != k)
            return 1;
        off += k;
        n -= k;
    }
    return 0;
}

/* Relokationen ab Dateistelle rp der Datei h in das Segment al (Daten)
   eintragen, wie der Kernel-Lader (neload.c reloc). 1 = Fehler */
static int gx_fix(WORD h, WORD al, unsigned long rp)
{
    WORD n, k, j, src, rf, off, a, b, v, nxt, sel, lim = lsl_p(al);
    BYTE FAR *r;
    BYTE FAR *d = MKFP(al, 0);
    if (gx_seek(h, rp) || gx_read(h, gx_buf, 0, 2))
        return 1;
    n = *(WORD FAR *)MKFP(gx_buf, 0);
    while (n) {
        k = n > 32 ? 32 : n;
        if (gx_read(h, gx_buf, 0, k * 8))
            return 1;
        n -= k;
        for (r = MKFP(gx_buf, 0); k--; r += 8) {
            src = r[0];
            rf = r[1];
            off = *(WORD FAR *)(r + 2);
            a = *(WORD FAR *)(r + 4);
            b = *(WORD FAR *)(r + 6);
            if ((rf & 3) || (a & 0xFF) == 0xFF || !(a & 0xFF))
                return 1;                   /* nur intern, fest      */
            sel = (((a & 0xFF) + 1) << 3) | 7;
            for (j = 0; j < 4096; j++) {
                if ((unsigned long)off + (src == 3 ? 4 : src == 0 ? 1 : 2) >
                    (unsigned long)lim + 1)
                    return 1;
                nxt = *(WORD FAR *)(d + off);
                v = b;
                switch (src) {
                case 0:
                    d[off] = (BYTE)(rf & 4 ? d[off] + v : v);
                    break;
                case 2:
                    *(WORD FAR *)(d + off) = sel;
                    break;
                case 3:
                    if (rf & 4)
                        v += nxt;
                    *(WORD FAR *)(d + off) = v;
                    *(WORD FAR *)(d + off + 2) = sel;
                    break;
                case 5:
                    if (rf & 4)
                        v += nxt;
                    *(WORD FAR *)(d + off) = v;
                    break;
                default:
                    return 1;
                }
                if ((rf & 4) || src == 0 || nxt == 0xFFFF)
                    break;
                off = nxt;
            }
        }
    }
    return 0;
}

static int gx_open(void)
{
    if (NK_FAILED(fapi_call(NK_MODULE, MODULE_NAME, 0, (WORD)(void *)lpath)))
        return 1;
    lh = DosOpen(lpath);
    tsel = 0;
    return NK_FAILED(lh) || hdr_read();
}

static void gx_close(void)
{
    if (tsel)
        seg_del(tsel);
    tsel = 0;
    if (!NK_FAILED(lh))
        lh_close();
    lh = 0xFFFF;
}

void gx_discard(void)
{
    WORD i, lo = (SELOF((void FAR *)np_load) >> 3) + 1;
    WORD hi = SELOF((void FAR *)prn_caps) >> 3;
    if (!w16_lazy || hi <= lo || hi - lo > GX_NSEG || gx_open() || gx_bufnew()) {
        gx_close();
        return;
    }
    fmemcpy(MKFP(gx_buf, GX_PATH), (void FAR *)lpath, 128);
#ifdef CPU386
    np_res = seg_new(NP_RES);
#endif
    gx_tab = W(nh + 0x22);
    gx_sh = W(nh + 0x32) ? W(nh + 0x32) : 9;
    for (i = lo; i < hi && i - 1 <= W(nh + 0x1C); i++)
        if (!(TW(GX_SEGTAB(i - 1) + 4) & 1) && TW(GX_SEGTAB(i - 1))) {
            WORD al = fapi_call(NK_SEGCTL, SEG_ALIAS, (i << 3) | 7, 0);
            if (NK_FAILED(al))
                continue;                       /* bleibt eben da        */
            gx_al[i - lo] = al;
            fapi_call(NK_SEGCTL, SEG_DISCARD, (i << 3) | 7, 0);
        }
    gx_ts = tsel;                       /* gx_close laesst sie stehen    */
    tsel = 0;
    gx_close();
    gx_lo = lo;
    gx_hi = hi;
}

/* eigenes Segment neu laden (wie der Kernel-Lader, neload.c reloc) */
static int gx_reload(WORD sel)
{
    WORD s = (sel >> 3) - 1, sh, o, len, fl, lim, h;
    WORD al = gx_al[(sel >> 3) - gx_lo];
    int rc = 1;
    sh = gx_sh;
    o = GXW(0);
    len = GXW(2);
    fl = GXW(4);
    h = fapi_sel(NK_OPEN, gx_buf, GX_PATH, 0, 0);
    if (NK_FAILED(h))
        goto out;
    lim = lsl_p(al);
    if (gx_seek(h, (unsigned long)o << sh) ||
        (len ? gx_read(h, al, 0, len) :
               (gx_read(h, al, 0, 0x8000U) || gx_read(h, al, 0x8000U, 0x8000U))))
        goto out;
    if (len && lim >= len)
        fmemset(MKFP(al, len), 0, lim - len + 1);
    if ((fl & 0x100) && gx_fix(h, al, ((unsigned long)o << sh) + (len ? len : 0x10000UL)))
        goto out;
    rc = 0;
out:
    if (!NK_FAILED(h))
        DosClose(h);
    if (!rc) {                                  /* erst jetzt sichtbar   */
        sel = ((s + 1) << 3) | 7;
        fapi_call(NK_SEGCTL, SEG_TOCODE, sel, 0);
        fapi_call(NK_SEGCTL, SEG_DISCARD, sel, 0);
    }
    return rc;
}

/* ---- WIN16.DLL (6.8) --------------------------------------------------
   Die Win16-Schicht wird mit GUI.EXE in einem Lauf gelinkt; danach nimmt
   tools/w16split.py ihre Segmente (Klassen W16CODE, W16_DATA) heraus. In
   GUI.EXE bleiben dafuer leere Plaetze (1 Byte), damit die Selektoren und
   alle Relokationen stehen; WIN16.DLL ist eine NE-Datei mit denselben
   Segmentnummern, Inhalt nur in diesen. Das erste Win16-Programm holt
   sie (task_start -> w16_need), sie bleibt dann da. Bis dahin sind die
   Plaetze nicht vorhanden (P = 0): ruft die Oberflaeche doch einmal
   hinein, laedt np_load sie nach - build.sh prueft gegen gui/win16.txt,
   dass dort nur bekannte Aufrufe stehen. Beide Dateien tragen dieselbe
   Kennung (NE-Kopf + 8), sonst wird sie nicht genommen.
   Genauso WIN32S.DLL (Klassen W32CODE, W32_DATA, gui/win32s.txt) mit dem
   ersten 32-Bit-Programm; ihre leeren Plaetze haben 2 Byte. */
BYTE w16_on, w32_on;                    /* DLL ist geladen                */
static BYTE __far w16_pl[64];           /* LDT-Index: Platz der WIN16.DLL
                                           (1) oder der WIN32S.DLL (2)    */
/* Beim Start, solange die LDT nur die Segmente von GUI.EXE hat (LDT-Index =
   Segmentnummer + 1): Plaetze merken, dazu erstes und letztes Code-
   segment fuer gui_code() - die von WIN16.DLL liegen hinter allen anderen
   und zaehlen mit, dazwischen nur eigene ferne Daten */
void w16_stubs(void)
{
    WORD i, s;
    for (i = 2; i < 64; i++) {
        s = (i << 3) | 7;
        if ((lar_p(s) & 0x1800) == 0x1800) {
            if (!gcs_lo)
                gcs_lo = s;
            gcs_hi = s;
        }
        if (lar_p(s) && lsl_p(s) < 2) {
            w16_pl[i] = (BYTE)lsl_p(s) + 1;
            fapi_call(NK_SEGCTL, SEG_ABSENT, s, 0);
        }
    }
}

/* Uebersetzte Texte (tools/nls.py ne, SET LANG=) wie der Kernel bei
   GUI.EXE einsetzen: Liste {Segment, Stelle, Laenge, Bytes}. Fehlt etwas,
   bleiben die deutschen */
static void w16_texts(WORD h, BYTE pl)
{
    static char __far lg[8];
    WORD n = *(WORD *)(mz + 0x36), i, t, len;
    unsigned long p = *(unsigned long *)(mz + 0x38);
    BYTE FAR *b;
    if (mz[0x34] != 'N' || mz[0x35] != 'L' ||
        NK_FAILED(DosGetEnv("LANG", (char *)rb, 8)) || !rb[0] || !rb[1])
        return;
    lg[0] = (char)(rb[0] & 0xDF);
    lg[1] = (char)(rb[1] & 0xDF);
    for (i = 0; ; i++) {
        if (i >= n || gx_seek(h, p + i * 8) || gx_read(h, gx_buf, 0, 8))
            return;
        b = MKFP(gx_buf, 0);
        if (b[0] == lg[0] && b[1] == lg[1])
            break;
    }
    len = *(WORD FAR *)(b + 2);
    if (!len || gx_seek(h, *(unsigned long FAR *)(b + 4)) || !(t = seg_new(len)))
        return;
    if (!gx_read(h, t, 0, len))
        for (i = 0; len - i > 6; ) {
            WORD FAR *e = MKFP(t, i);
            WORD s = ((e[0] + 1) << 3) | 7;
            i += 6;
            if (!e[0] || e[0] > 62 || w16_pl[e[0] + 1] != pl || e[2] > len - i)
                break;
            if ((unsigned long)e[1] + e[2] <= (unsigned long)lsl_p(s) + 1)
                fmemcpy(MKFP(s, e[1]), MKFP(t, i), e[2]);
            i += e[2];
        }
    seg_del(t);
}

/* WIN16.DLL (pl = 1) oder WIN32S.DLL (2) in ihre Plaetze holen ->
   0 geladen, 1 fehlt oder passt nicht, 2 zu wenig Speicher, 3 nicht
   lesbar. Ruft nur Code aus diesem Segment (np_busy ist belegt) */
static int w16_fetch(BYTE pl)
{
    static const char __far nm1[] = "SYSTEM\\WIN16.DLL";
    static const char __far nm2[] = "SYSTEM\\WIN32S.DLL";
    LPCSTR nm = pl == 1 ? (LPCSTR)nm1 : (LPCSTR)nm2;
    unsigned long id;
    WORD i, k, s, h, o, len, sh, ns;
    int rc = 1;
    if (gx_bufnew())
        return 2;
    if (gx_open()) {
        gx_close();
        return 1;
    }
    id = *(unsigned long *)(nh + 8);
    ns = W(nh + 0x1C);
    gx_close();
    for (i = k = 0; lpath[i]; i++)      /* neben GUI.EXE in \SYSTEM       */
        if (lpath[i] == '\\' || lpath[i] == ':')
            k = i + 1;
    if (k + sizeof(nm2) > sizeof(lpath))
        return 1;
    fstrncpy(lpath + k, nm, sizeof(nm2));
    lh = DosOpen(lpath);
    if (NK_FAILED(lh)) {                /* sonst im selben Verzeichnis    */
        fstrncpy(lpath + k, nm + 7, sizeof(nm2) - 7);
        lh = DosOpen(lpath);
    }
    tsel = 0;
    if (NK_FAILED(lh) || hdr_read() || W(nh + 0x1C) != ns ||
        *(unsigned long *)(nh + 8) != id)
        goto out;
    h = lh;
    sh = W(nh + 0x32);
    for (i = 1; i <= ns && i < 63; i++) {       /* erst aller Speicher    */
        s = ((i + 1) << 3) | 7;
        if (w16_pl[i + 1] != pl)
            continue;
        fapi_call(NK_SEGCTL, SEG_TODATA, s, 0);
        if (NK_FAILED(fapi_call(NK_SEGCTL, SEG_REALLOC, s, TW(GX_SEGTAB(i) + 6)))) {
            rc = 2;
            goto out;
        }
    }
    rc = 3;
    for (i = 1; i <= ns && i < 63; i++) {
        s = ((i + 1) << 3) | 7;
        if (w16_pl[i + 1] != pl)
            continue;
        o = TW(GX_SEGTAB(i));
        len = TW(GX_SEGTAB(i) + 2);
        if (o && (gx_seek(h, (unsigned long)o << sh) || gx_read(h, s, 0, len) ||
                  ((TW(GX_SEGTAB(i) + 4) & 0x100) &&
                   gx_fix(h, s, ((unsigned long)o << sh) + len))))
            goto out;
    }
    w16_texts(h, pl);
    for (i = 1; i <= ns && i < 63; i++)
        if (w16_pl[i + 1] == pl && !(TW(GX_SEGTAB(i) + 4) & 1))
            fapi_call(NK_SEGCTL, SEG_TOCODE, ((i + 1) << 3) | 7, 0);
    rc = 0;
out:
    gx_close();
    if (rc) {                           /* Plaetze wieder leer            */
        static const char __far k[] = " nicht geladen, Fehler ";
        for (i = 2; i < 64; i++)
            if (w16_pl[i] == pl) {
                s = (i << 3) | 7;
                fapi_call(NK_SEGCTL, SEG_TODATA, s, 0);
                fapi_call(NK_SEGCTL, SEG_REALLOC, s, pl);
                fapi_call(NK_SEGCTL, SEG_ABSENT, s, 0);
            }
        glogfs(nm + 7, k);
        glogfn(k, rc);
    } else {
        static const char __far k[] = " geladen";
        *(pl == 1 ? &w16_on : &w32_on) = 1;
        glogfs(nm + 7, k);
    }
    return rc;
}

/* Vor dem Start eines Win16-Programms: 1 = WIN16.DLL ist da, 0 = nicht
   (nm_note: Meldung aus der Hauptschleife). w32_need: WIN32S.DLL vor dem
   ersten 32-Bit-Programm, WIN16.DLL ist dann schon da */
static int w16_get(BYTE pl)
{
    int rc;
    while (np_take(&np_busy))
        DosSleep(1);
    rc = w16_fetch(pl);
    np_busy = 0;
    if (rc)
        nm_note = rc == 2 ? 1 : pl + 1;
    return !rc;
}
int w16_need(void)
{
    if (w16_on)
        return 1;
    if (!w16_get(1))
        return 0;
    bda_init();                         /* Selektor 0040h (Kernel)        */
    return 1;
}
int w32_need(void)
{
    return w32_on || w16_get(2);
}

int np_read(struct w16mod FAR *w, int s);
static int sl_np(struct w16mod FAR *w, int s);
void np_fail(LPCSTR path);              /* krnl.c: Wiederholen? sonst Ende */
int np_load(WORD sel, WORD ip, WORD cs)
{
    int m, s;
    struct w16mod FAR *w;
again:
    while (np_take(&np_busy))
        DosSleep(1);
    if (lar_p(sel | 7) & 0x8000u) {     /* hat derweil der andere Thread */
        np_busy = 0;                    /* geladen: noch einmal hinein-  */
        return 0;                       /* schreiben, liefe er gerade    */
    }                                   /* darin, waere falsch           */
    if ((sel >> 3) < 64 && (w16_pl[sel >> 3] == 1 && !w16_on || w16_pl[sel >> 3] == 2 && !w32_on)) {
        /* Oberflaeche ruft ohne Win16-Programm in WIN16.DLL (bzw. ohne
           32-Bit-Programm in WIN32S.DLL): geht, soll aber nicht vorkommen
           (gui/win16.txt, gui/win32s.txt) */
        static const char __far k[] = "WIN16.DLL/WIN32S.DLL unerwartet gebraucht, CS ";
        static const char __far k2[] = "  IP ";
        int rc;
        glogfn(k, cs);
        glogfn(k2, ip);
        rc = w16_fetch(w16_pl[sel >> 3]);
        np_busy = 0;
        if (rc)
            fapi_call(NK_EXIT, 255, 0, 0);
        else if (w16_pl[sel >> 3] == 1)
            bda_init();
        return rc;
    }
    if ((sel >> 3) >= gx_lo && (sel >> 3) < gx_hi) {   /* GUI.EXE selbst */
        int rc = gx_reload(sel);
        np_busy = 0;
        if (rc) {
            static const char __far gx_err[] = "GUI.EXE: Segment nicht nachgeladen ";
            glogfn(gx_err, sel);
            fapi_call(NK_EXIT, 255, 0, 0);
        }
        return rc;
    }
    for (m = 0; m < NMOD; m++) {
        w = &wm[m];
        if (!w->used || !w->seg_sel)
            continue;
        for (s = 0; s < w->nseg; s++)
            if ((w->seg[s].sel | 7) == (sel | 7) && w->seg[s].fpos &&
                !(w->seg[s].flags & 1))
                goto found;
    }
    np_busy = 0;
    glogn("  Segment/Selektor ", sel);   /* #NP auf Fremdes */
    fapi_call(NK_EXIT, 255, 0, 0);
    return 1;
found:
    {
        WORD olh = lh, otsel = tsel, otbase = tbase, onm = nmiss, otr = tr_sel, oto = tr_off, sv;
        unsigned long olpos = lpos;
        WORD opn = pend_n;
        int rc;
        BYTE old = xw_ld;
        xw_ld = w->ingui ? 1 : 2;
#ifdef CPU386
        if (np_res) {                           /* Vorrat fuer Kopf und  */
            seg_del(np_res);                    /* Puffer freigeben      */
            np_res = 0;
        }
#endif
        sv = seg_new(64);
        if (!sv)
            goto bad;
        fmemcpy(MKFP(sv, 0), (void FAR *)nh, 64);
        tr_sel = 0;                             /* eigene Spur-Stummel   */
        rc = np_read(w, s);
        if (tr_sel)
            fapi_call(NK_SEGCTL, SEG_TOCODE, tr_sel, xw_dx());
        tr_sel = otr;
        tr_off = oto;
        fmemcpy((void FAR *)nh, MKFP(sv, 0), 64);
        seg_del(sv);
        lh = olh; tsel = otsel; tbase = otbase; nmiss = onm; lpos = olpos;
        xw_ld = old;
#ifdef CPU386
        np_res = seg_new(NP_RES);
#endif
        if (rc) {                       /* halb geladen: wieder P = 0    */
            pend_n = opn;
            if (lar_p(sel | 7) & 0x8000u) {
                fapi_call(NK_SEGCTL, SEG_TOCODE, sel | 7, w->ingui);
                fapi_call(NK_SEGCTL, SEG_ABSENT, sel | 7, 0);
            }
            goto bad;
        }
    }
    np_busy = 0;
    th_loadseg(m, s);                   /* Debugger: Haltepunkte setzen  */
    return 0;
bad:
    glogs("Laden abgebrochen: ", w->path);
    np_busy = 0;
    np_fail(w->path);                   /* kehrt nur zum Wiederholen zurueck */
    goto again;
}
#pragma code_seg("w16ldr16_TEXT", "W16CODE")
/* Kopf und Tabellen der Datei, aus der zuletzt nachgeladen wurde, bleiben
   da: Excel holt beim Oeffnen einer Mappe ueber 100 Segmente nach und las
   sie jedes Mal neu (6.9, docs/OPTIMIERUNG.md B31). hc_drop, wenn das
   Modul endet */
static struct w16mod FAR * __far hc_w;
static WORD __far hc_sel, __far hc_base;
static BYTE __far hc_nh[64];
static void hc_drop(struct w16mod FAR *w)
{
    if (!w || hc_w != w)
        return;
    hc_w = 0;
    seg_del(hc_sel);
}
int np_read(struct w16mod FAR *w, int s)
{
    WORD sh;
    int rc = 1;
    fstrncpy(lpath, w->path, sizeof(lpath));    /* DosOpen nimmt DS */
    lh = DosOpen(lpath);
    tsel = 0;
    if (NK_FAILED(lh))
        return 1;
    if (hc_w != w)                              /* nie zwei: Speicher    */
        hc_drop(hc_w);
    if (hc_w) {
        fmemcpy((void FAR *)nh, hc_nh, 64);
        tsel = hc_sel;
        tbase = hc_base;
    } else if (hdr_read())
        goto out;
    else if (!w->mdb) {
        hc_w = w;
        hc_sel = tsel;
        hc_base = tbase;
        fmemcpy(hc_nh, (void FAR *)nh, 64);
    }
    if (w->mdb) {
        rc = sl_np(w, s);
        goto out;
    }
    sh = W(nh + 0x32);
    if (!sh)
        sh = 9;
    fapi_call(NK_SEGCTL, SEG_TODATA, w->seg[s].sel, 0);
    if (seg_read(w, s, w->seg[s].fpos, w->seg[s].flen, sh))
        goto out;
    fix_prologs(w, s);
    w->seg[s].lazy = 0;
    seg_code(&w->seg[s]);
    rc = 0;
out:
    if (tsel && hc_w != w)
        seg_del(tsel);
    lh_close();
    return rc;
}

/* Moduldatenbank eines gewoehnlichen Moduls bei Bedarf: unter Windows ist
   hModule der Selektor des NE-Kopfs im Speicher, und manche Programme
   lesen darin (GlobalLock(hModule)) - MOVIE.DLL von Lotus 1-2-3 5.0 lief
   sonst mit 000F:0000 in eine Schutzverletzung. Aufbau wie fuer die
   selbstladenden (sl_boot2): Kopf und Tabellen bis zum Ende der
   Eintragstabelle wie in der Datei, Benutzungszaehler, Segmenttabelle mit
   10-Byte-Eintraegen (Griff hinten), Modulverweise als Handles, OFSTRUCT
   mit dem Pfad. Der Zustand eines gerade laufenden Ladens (Datei, Kopf)
   wird gesichert wie in np_load. -> Selektor, 0 = keiner */
WORD w16_pmdb(int m)
{
    struct w16mod FAR *w;
    WORD olh = lh, otsel = tsel, otbase = tbase, sv, tl, st, of, n, i;
    unsigned long olpos = lpos;
    BYTE FAR *mb;
    if (m < 0 || m >= NMOD || !wm[m].used)
        return 0;
    w = &wm[m];
    if (w->mdb)
        return w->mdb;
    if (w->pmdb)
        return w->pmdb;
    if (!(sv = seg_new(64)))
        return 0;
    fmemcpy(MKFP(sv, 0), (void FAR *)nh, 64);
    fstrncpy(lpath, w->path, sizeof(lpath));
    lh = DosOpen(lpath);
    tsel = 0;
    if (NK_FAILED(lh)) {
        lh = 0xFFFF;
        goto out;
    }
    if (hdr_read())
        goto close;
    tl = (W(nh + 4) + W(nh + 6) + 15) & ~15u;
    st = tl;
    of = st + w->nseg * 10;
    n = of + 8 + 128;
    if (n < of || !(w->pmdb = seg_new(n)))
        goto close;
    mb = MKFP(w->pmdb, 0);
    fmemset(mb, 0, n);
    fmemcpy(mb, MKFP(tsel, 0), W(nh + 4) + W(nh + 6));
    *(WORD FAR *)(mb + 2) = w->refs;            /* Benutzungszaehler     */
    *(WORD FAR *)(mb + 0x0A) = of;              /* OFSTRUCT der Datei    */
    *(WORD FAR *)(mb + 0x22) = st;              /* Segmenttabelle        */
    if (w->autodata && w->autodata <= w->nseg)
        *(WORD FAR *)(mb + 8) = st + (w->autodata - 1) * 10;
    for (i = 0; i < w->nseg; i++) {
        WORD FAR *e = (WORD FAR *)(mb + st + i * 10);
        WORD fe = W(nh + 0x22) + i * 8;
        e[0] = TW(fe); e[1] = TW(fe + 2); e[2] = TW(fe + 4); e[3] = TW(fe + 6);
        e[4] = w->seg_sel ? w->seg[i].sel : 0;
        if (e[4] && !w->seg[i].lazy)
            e[2] |= 0x0004;                     /* geladen               */
    }
    for (i = 0; i < W(nh + 0x1E); i++) {        /* Modulverweise: Handles */
        WORD FAR *mr = (WORD FAR *)(mb + W(nh + 0x28)) + i;
        WORD q = W(nh + 0x2A) + *mr, k;
        static char __far mn[9];
        if (W(nh + 0x28) + i * 2 + 2 > W(nh + 4) + W(nh + 6))
            break;
        for (k = 0; k < TB(q) && k < 8; k++)
            mn[k] = TB(q + 1 + k);
        mn[k] = 0;
        *mr = GetModuleHandle((LPCSTR)mn);
    }
    mb[of] = 8 + (BYTE)fstrlen(w->path);         /* cBytes                */
    fstrncpy((char FAR *)mb + of + 8, w->path, 128);
close:
    if (tsel)
        seg_del(tsel);
    lh_close();
out:
    fmemcpy((void FAR *)nh, MKFP(sv, 0), 64);
    seg_del(sv);
    lh = olh; tsel = otsel; tbase = otbase; lpos = olpos;
    if (lh != 0xFFFF)
        lseek(lpos);
    return w->pmdb;
}

/* ---- Selbstladende Module (NE-Flag 0800h, 12.12.2026) ----
   Wie Windows 3.1: der Lader liest nur Segment 1 (mit Relokationen), dort
   steht der SELFLOADHEADER ("A0", BootApp @4, LoadAppSeg @8, MyAlloc @16,
   EntryAddrProc @20, ExitProc @24, SetOwner @36). Die drei Dienste traegt
   er ein, ruft BootApp(hModule, hFile) und fuer jedes weitere Segment
   LoadAppSeg(hModule, hFile, Nummer) -> Selektor. Der Lader des Programms
   liest die Segmenttabelle aus der Moduldatenbank (hModule): sie ist hier
   eine Kopie der Kopftabellen aus der Datei (tsel), die Segmenttabelle mit
   10-Byte-Eintraegen (Stelle, Laenge, Flags, Mindestgroesse, Handle)
   dahinter, dazu OFSTRUCT mit dem Pfad. Vorlage: Wine NE_LoadAllSegments/
   NE_LoadSegment (wine-20020228, X11-Lizenz). CorelDRAW 5, WS_FTP16
   (Blinker). */
DWORD API MyAlloc(WORD w, WORD sz, WORD el);
WORD API GetModuleHandle(LPCSTR name);
void __cdecl EntryAddrProc(void);   /* gcrt.asm */
void API FarSetOwner(WORD h, WORD owner);
long __cdecl call16s(void FAR *fn, WORD ds, WORD nw, WORD NP *w, WORD ss, WORD sp);
#define SL_STK  0xFF00u                 /* Stapel des Laders (wie Wine)   */
static int sl_boot2(struct w16mod FAR *w, WORD sh, WORD ss);
static int sl_boot(struct w16mod FAR *w, WORD sh)
{
    /* wie Wine NE_LoadAllSegments: BootApp und LoadAppSeg laufen auf
       einem eigenen, genullten Segment von 0xFF00 Byte (der OPTLOAD-
       Lader von CorelDRAW 5 entpackt dort) */
    WORD ss = seg_new(SL_STK);
    int rc;
    if (!ss)
        return 1;
    fmemset(MKFP(ss, 0), 0, SL_STK);
    rc = sl_boot2(w, sh, ss);
    seg_del(ss);
    return rc;
}
static int sl_boot2(struct w16mod FAR *w, WORD sh, WORD ss)
{
    WORD tl = W(nh + 4) + W(nh + 6), st, of, n, i, ds, r;
    static WORD sw[3];                  /* call16 nimmt DS (SS != DS) */
    BYTE FAR *mb;
    BYTE FAR *hd;
    long x;
    tl = (tl + 15) & ~15u;
    st = tl;
    of = st + w->nseg * 10;
    n = of + 8 + 128 + W(nh + 0x1E) * 2;        /* + Namen der Modulverweise */
    if (!(w->mdb = seg_new(n)))
        return 1;
    mb = MKFP(w->mdb, 0);
    fmemcpy(mb, MKFP(tsel, 0), tl);
    *(WORD FAR *)(mb + 2) = 1;                  /* Benutzungszaehler     */
    *(WORD FAR *)(mb + 0x0A) = of;              /* OFSTRUCT der Datei    */
    *(WORD FAR *)(mb + 0x22) = st;              /* Segmenttabelle        */
    if (w->autodata && w->autodata <= w->nseg)
        *(WORD FAR *)(mb + 8) = st + (w->autodata - 1) * 10;
    for (i = 0; i < w->nseg; i++) {
        WORD FAR *e = (WORD FAR *)(mb + st + i * 10);
        WORD fe = W(nh + 0x22) + i * 8;
        e[0] = TW(fe); e[1] = TW(fe + 2); e[2] = TW(fe + 4); e[3] = TW(fe + 6);
        e[4] = i ? 0 : w->seg[i].sel;   /* wie Wine NE_CreateSegment: nur
                                           Segment 1, den Rest legt der
                                           Lader selbst an (MyAlloc)     */
        if (!i)                         /* Segment 1 ist angelegt und     */
            e[2] |= 0x0006;             /* geladen - sonst laedt der Lader
                                           von CDRUTL50.DLL (CorelDRAW 5)
                                           sich selbst neu und stuerzt   */
        if (i && w->seg[i].sel) {
            seg_del(w->seg[i].sel);
            w->seg[i].sel = 0;
        }
    }
    for (i = 0; i < W(nh + 0x1E); i++) {        /* Modulverweise: wie    */
        WORD FAR *mr = (WORD FAR *)(mb + W(nh + 0x28)) + i;   /* Windows */
        WORD q = W(nh + 0x2A) + *mr, k;                       /* Handles */
        static char mn[9];
        for (k = 0; k < TB(q) && k < 8; k++)
            mn[k] = TB(q + 1 + k);
        mn[k] = 0;
        ((WORD FAR *)(mb + of + 8 + 128))[i] = *mr;  /* fuer sl_np    */
        *mr = GetModuleHandle((LPCSTR)mn);
        if (!*mr)                               /* laedt noch (Kreis)    */
            *mr = lb_hmod((LPCSTR)mn);
    }
    mb[of] = 8 + (BYTE)fstrlen(w->path);         /* cBytes                */
    fstrncpy((char FAR *)mb + of + 8, w->path, 128);
    /* Segment 1 wie ueblich, dann die Dienste eintragen */
    i = TW(W(nh + 0x22));
    w->seg[0].fpos = 0;                         /* nie bei Bedarf laden  */
    if (!i || seg_read(w, 0, i, TW(W(nh + 0x22) + 2), sh))
        return 1;
    hd = MKFP(w->seg[0].sel, 0);
    if (hd[0] != 'A' || hd[1] != '0') {
        glogs("selbstladend ohne A0-Kopf: ", w->path);
        return 1;
    }
    *(DWORD FAR *)(hd + 16) = (DWORD)(void FAR *)MyAlloc;
    *(DWORD FAR *)(hd + 20) = (DWORD)(void FAR *)EntryAddrProc;
    *(DWORD FAR *)(hd + 36) = (DWORD)(void FAR *)FarSetOwner;
    if (!(w->seg[0].flags & 1))
        fapi_call(NK_SEGCTL, SEG_TOCODE, w->seg[0].sel, xw_dx());
    if (tr_sel) {                               /* Spur-Stummel der      */
        fapi_call(NK_SEGCTL, SEG_TOCODE, tr_sel, xw_dx());  /* Importe vor dem */
        tr_sel = 0;                             /* ersten Aufruf zu Code */
    }
    ds = ss;
    lpos = 0xFFFFFFFFUL;
    if (w16_trace) {
        glogs("selbstladend: ", w->path);
        glogn("  Moduldatenbank ", w->mdb);
        for (i = 0; i < w->nseg; i++)
            glogn("  Segment/Selektor ", ((WORD)(i + 1) << 12) | (w->seg[i].sel >> 3));
    }
    sw[0] = w->mdb; sw[1] = lh;
    call16s(*(void FAR * FAR *)(hd + 4), ds, 2, sw, ss, SL_STK - 0x20);
    for (i = 1; i < w->nseg; i++)               /* BootApp legte DGROUP an */
        if (((WORD FAR *)(mb + st + i * 10))[4] &&
            (((WORD FAR *)(mb + st + i * 10))[4] | 7) != (w->seg[i].sel | 7)) {
            if (w->seg[i].sel)
                seg_del(w->seg[i].sel);
            w->seg[i].sel = ((WORD FAR *)(mb + st + i * 10))[4] | 7;
            if (w16_trace)
                glogn("  BootApp: neues Segment ", ((WORD)(i + 1) << 12) | (w->seg[i].sel >> 3));
        }
    for (i = 1; i < w->nseg; i++) {
        if (((WORD FAR *)(mb + st + i * 10))[2] & 0x0004)
            continue;                   /* schon geladen (wie Wine)       */
        if (w16_lazy && !(w->seg[i].flags & 0x41) && w->seg[i].sel) {
            /* LOADONCALL wie Windows (Wine laedt hier alles): LoadAppSeg
               erst beim ersten Zugriff ueber np_load -> sl_np. Sonst
               scheitern DLL-Kreise: CDRMAI50 und CDRFNT50 (CorelDRAW 5)
               importieren voneinander, der Lader findet beim Entpacken
               den Modulverweis auf die noch nicht geladene andere DLL 0 */
            w->seg[i].lazy = 1;
            w->seg[i].fpos = 1;
            fapi_call(NK_SEGCTL, SEG_TOCODE, w->seg[i].sel, xw_dx());
            fapi_call(NK_SEGCTL, SEG_ABSENT, w->seg[i].sel, 0);
            continue;
        }
        sw[0] = w->mdb; sw[1] = lh; sw[2] = i + 1;
        x = call16s(*(void FAR * FAR *)(hd + 8), ds, 3, sw, ss, SL_STK - 0x20);
        r = LOWORD(x);
        if (!r) {
            glogn("LoadAppSeg gescheitert, Segment ", i + 1);
            return 1;
        }
        if ((r | 7) != (w->seg[i].sel | 7)) {  /* eigener Block des Laders */
            if (w->seg[i].sel)
                seg_del(w->seg[i].sel);
            w->seg[i].sel = r | 7;
            ((WORD FAR *)(mb + st + i * 10))[4] = r | 7;
        }
        w->seg[i].fpos = 0;
        if (!(w->seg[i].flags & 1) && !(lar_p(r | 7) & 0x0800))
            fapi_call(NK_SEGCTL, SEG_TOCODE, r | 7, xw_dx());
        if (w16_trace)
            glogn("  LoadAppSeg -> ", r);
    }
    /* DGROUP legt der Lader per MyAlloc nur so gross an, wie die Datei
       sagt; Stapel und Halde kommen hinzu wie beim normalen Laden (der
       Startwert von SP rechnet damit) - sonst lag beim Setup von
       CorelDRAW 5 (_CORINST) ein Puffer hinter der Segmentgrenze */
    if (w->autodata && w->autodata <= w->nseg && w->seg[w->autodata - 1].sel) {
        WORD API GlobalReAlloc(WORD h, DWORD size, WORD flags);
        struct w16seg FAR *g = &w->seg[w->autodata - 1];
        DWORD need = g->minalloc ? g->minalloc : 0x10000UL;
        if ((DWORD)lsl_p(g->sel) + 1 < need)
            GlobalReAlloc(g->sel, need, 0);
    }
    return 0;
}

/* Segment s eines selbstladenden Moduls bei Bedarf (np_read, Datei in lh
   offen): Modulverweise, die beim Laden 0 waren (DLL-Kreis), nachtragen,
   dann LoadAppSeg auf einem frischen Laderstapel wie in sl_boot */
static int sl_np(struct w16mod FAR *w, int s)
{
    BYTE FAR *mb = MKFP(w->mdb, 0);
    BYTE FAR *hd = MKFP(w->seg[0].sel, 0);
    WORD nm = *(WORD FAR *)(mb + 0x1E), of = *(WORD FAR *)(mb + 0x0A);
    WORD i, ss, r;
    static WORD sw[3];
    long x;
    for (i = 0; i < nm; i++) {
        WORD FAR *mr = (WORD FAR *)(mb + *(WORD FAR *)(mb + 0x28)) + i;
        BYTE FAR *q;
        static char mn[9];
        WORD k;
        if (*mr && (*mr & 0xFF00) != 0xFE00)
            continue;
        if (*mr && (k = lb_real(*mr)) != 0) {  /* Platzhalter: jetzt da  */
            *mr = k;
            continue;
        }
        q = mb + *(WORD FAR *)(mb + 0x2A) + ((WORD FAR *)(mb + of + 8 + 128))[i];
        for (k = 0; k < q[0] && k < 8; k++)
            mn[k] = q[1 + k];
        mn[k] = 0;
        if (!(*mr = GetModuleHandle((LPCSTR)mn)))
            *mr = lb_hmod((LPCSTR)mn);
    }
    if (!(ss = seg_new(SL_STK)))
        return 1;
    fmemset(MKFP(ss, 0), 0, SL_STK);
    fapi_call(NK_SEGCTL, SEG_TODATA, w->seg[s].sel, 0);
    lpos = 0xFFFFFFFFUL;
    sw[0] = w->mdb; sw[1] = lh; sw[2] = s + 1;
    x = call16s(*(void FAR * FAR *)(hd + 8), ss, 3, sw, ss, SL_STK - 0x20);
    seg_del(ss);
    r = LOWORD(x);
    if (w16_trace) {
        static const char __far k[] = "  LoadAppSeg bei Bedarf -> ";
        glogfn(k, r);
    }
    if (!r) {
        glogn("LoadAppSeg gescheitert, Segment ", s + 1);
        return 1;
    }
    if ((r | 7) != (w->seg[s].sel | 7)) {       /* sollte nicht sein: der */
        static const char __far k[] = "  LoadAppSeg: anderer Selektor ";
        glogfn(k, r);                           /* Code kennt den alten  */
    }
    w->seg[s].lazy = 0;
    if (!(lar_p(w->seg[s].sel | 7) & 0x0800))
        fapi_call(NK_SEGCTL, SEG_TOCODE, w->seg[s].sel | 7, xw_dx());
    return 0;
}

/* PatchCodeHandle: Prologe im Codesegment sel setzen (fix_prologs) */
void w16_patch(WORD sel)
{
    int m, s;
    for (m = 0; m < NMOD; m++)
        if (wm[m].used && wm[m].seg_sel)
            for (s = 0; s < wm[m].nseg; s++)
                if ((wm[m].seg[s].sel | 7) == (sel | 7) && !(wm[m].seg[s].flags & 1)) {
                    WORD g = xw_todata(wm[m].seg[s].sel);
                    fix_prologs(&wm[m], s);
                    fapi_call(NK_SEGCTL, SEG_TOCODE, wm[m].seg[s].sel, g);
                    return;
                }
}

static const char __far k_nseg[] = "kein Speicher fuer Segment ",
                        k_rseg[] = "nicht ladbar: Segment ";
/* Verweis auf ein Modul, das noch laedt: DEP_LD | Stelle in ld_name statt
   der Modulnummer. Ist es geladen (m) oder gescheitert (m < 0), eintragen
   bzw. streichen - w16_gc braucht alle Verweise */
#define DEP_LD 0x80
static void cyc_set(BYTE who, int m)
{
    int i, k, n;
    for (i = 0; i < NMOD; i++) {
        if (!wm[i].used)
            continue;
        for (k = n = 0; k < wm[i].ndep; k++) {
            BYTE d = wm[i].dep[k];
            if (d == (BYTE)(DEP_LD | who)) {
                if (m < 0)
                    continue;
                d = (BYTE)m;
            }
            wm[i].dep[n++] = d;
        }
        wm[i].ndep = (BYTE)n;
    }
}
/* Verweis eines Moduls auf seine DLL (oder im Kreis auf sein Programm)
   zurueckgeben */
static void dep_release(BYTE d)
{
    if (d & DEP_LD) {
        if (ld_ref[d & ~DEP_LD])
            ld_ref[d & ~DEP_LD]--;
    } else if (wm[d].flags & 0x8000u)
        lib_release(d);
    else
        w16_free(d);
}

static char __far ms_dll[13];           /* fehlende DLL (w16_missing)    */

int w16_load(LPCSTR path0)
{
    int m, s, rc = -1;
    struct w16mod FAR *w;
    WORD sh, o, len, min, sz, i;
    WORD dsel = (exp_rescan(), dep_scan(path0));   /* echtes OLE 2 da? */
    BYTE dl[NDEP], ole = dep_ole;
    int nd = 0;
    LPCSTR path = dsel ? (LPCSTR)MKFP(dsel, 0) : path0;
    BYTE top = 0;                       /* eigener Platz in ld_name       */
    ds_cache_clear();                   /* neue Codesegmente (call16)     */
    if (!ld_sp)
        ms_dll[0] = 0;
    if (ld_sp < NLDS) {                 /* Namen fuer Importe aus dem     */
        WORD j, k = 0, e;               /* ladenden Modul merken: Programm */
        char __far *pn = ld_name[ld_sp]; /* (DLL importiert vom EXE) und  */
        for (j = 0; path0[j]; j++)      /* Kreise zwischen DLLs (MS Setup: */
            if (path0[j] == '\\' || path0[j] == ':')  /* MSCOMSTF <-> MSSHLSTF) */
                k = j + 1;
        for (e = 0; e < 8 && path0[k + e] && path0[k + e] != '.'; e++)
            pn[e] = path0[k + e];
        pn[e] = 0;
        if (dep_mod[0])                 /* Modulname, wenn lesbar        */
            fstrncpy(pn, dep_mod, 9);
        ld_ref[ld_sp] = 0;
        top = ++ld_sp;
    }
    if (dsel) {                                 /* DLLs zuerst          */
        BYTE FAR *d = MKFP(dsel, 0);
        LPCSTR old = ld_dir;
        WORD oldl = ld_dlen, j, k = 0;
        for (j = 0; d[j]; j++)
            if (d[j] == '\\')
                k = j;                          /* Verzeichnis = d[0..k) */
        for (i = 0; i < d[DS_NAMES]; i++) {
            char FAR *q = (char FAR *)d + DS_NAMES + 1 + i * 13;
            WORD h, e;
            int mm;
            for (e = 0; q[e] && q[e] != '.'; e++)
                ;
            q[e] = 0;
            mm = w16_byname(q);
            h = ld_find(q);
            q[e] = '.';
            if (mm < 0 && h != (WORD)-1) {      /* laedt gerade (Kreis)  */
                ld_ref[h]++;
                if (nd < NDEP)                  /* Platz steht noch nicht */
                    dl[nd++] = (BYTE)(DEP_LD | h);      /* fest: cyc_set */
                continue;
            }
            if (mm >= 0) {
                wm[mm].refs++;
            } else {
                ld_dir = k ? (LPCSTR)d : 0;
                ld_dlen = k;
                h = w16_lib_load(q);
                ld_dir = old;
                ld_dlen = oldl;
                q[e] = 0;
                mm = h >= 32 ? w16_byname(q) : -1;
                q[e] = '.';
                if (mm < 0) {
                    glogs("DLL fehlt: ", q);
                    if (!ms_dll[0])
                        fstrncpy(ms_dll, q, sizeof(ms_dll));
                    continue;
                }
            }
            if (nd < NDEP)
                dl[nd++] = (BYTE)mm;
        }
    }
    for (m = 0; m < NMOD && wm[m].used; m++)
        ;
    if (m == NMOD) {
        glog("keine freie Modultabelle");
        goto deps;
    }
    w = &wm[m];
    fmemset((void FAR *)w, 0, sizeof(*w));
    for (i = 0; i < (WORD)nd; i++)
        w->dep[i] = dl[i];
    w->ndep = (BYTE)nd;
    w->ole = ole;
    nd = 0;
    fstrncpy(lpath, path, sizeof(lpath));
    lh = DosOpen(lpath);
    if (NK_FAILED(lh)) {
        glogs("nicht gefunden: ", path);
        tsel = 0;
        goto out;
    }
    tsel = 0;
    nmiss = 0;
    if (hdr_read())
        goto out;
    w->used = 1;
    w->ingui = (BYTE)xw_dx();
    w->refs = 1;
    full_path(path, w->path, sizeof(w->path));   /* voll: Programme wechseln das Verzeichnis */
    o = W(nh + 0x26);                           /* residente Namen: erster */
    for (i = 0; i < TB(o) && i < 8; i++)
        w->name[i] = TB(o + 1 + i);
    w->flags = W(nh + 0x0C);
    w->autodata = W(nh + 0x0E);
    w->heap = W(nh + 0x10);
    w->stack = W(nh + 0x12);
    w->expver = W(nh + 0x3E);
    w->entip = W(nh + 0x14);
    w->entcs = W(nh + 0x16);
    w->sp = W(nh + 0x18);
    w->ss = W(nh + 0x1A);
    w->nseg = W(nh + 0x1C);
    if (w->nseg > 255)                          /* 0: nur Ressourcen (.OLB) */
        goto out;
    w->seg_sel = seg_new(w->nseg ? w->nseg * sizeof(struct w16seg) : 2);
    if (!w->seg_sel)
        goto out;
    w->seg = MKFP(w->seg_sel, 0);
    fmemset((void FAR *)w->seg, 0, w->nseg * sizeof(struct w16seg));
    sh = W(nh + 0x32);
    if (!sh)
        sh = 9;
    /* Eintragstabelle aufheben */
    w->ent_len = W(nh + 6);
    w->ent_sel = seg_new(w->ent_len + 2);
    if (!w->ent_sel)
        goto out;
    fmemcpy(MKFP(w->ent_sel, 0), MKFP(tsel, W(nh + 4)), w->ent_len);
    /* Ressourcentabelle */
    if (W(nh + 0x24) < W(nh + 0x26)) {
        w->res_len = W(nh + 0x26) - W(nh + 0x24);
        w->res_sel = seg_new(w->res_len);
        if (w->res_sel)
            fmemcpy(MKFP(w->res_sel, 0), MKFP(tsel, W(nh + 0x24)), w->res_len);
    }
    /* Segmente anlegen */
    for (s = 0; s < w->nseg; s++) {
        WORD e = W(nh + 0x22) + s * 8;
        unsigned long sz32;
        o = TW(e);
        len = TW(e + 2);
        w->seg[s].flags = TW(e + 4);
        min = TW(e + 6);
        sz32 = min ? min : 0x10000UL;
        if (s + 1 == w->autodata) {
            /* Programme bekommen mehr Stapel als im NE-Kopf: USER/GDI/
               COMMDLG laufen hier auf dem Stapel des Programms und sind
               tiefer als unter Windows (PROGMAN: vier verschachtelte
               Dialoge brauchten mehr als seine 8 KB -> "Stack Overflow").
               Hoechstens die Haelfte des freien Platzes: die Halde muss
               wie unter Windows bis 64 KB wachsen koennen (WordPerfect 6.0
               WPINST: 44 KB Daten + 12 KB Stapel, Halde 512 Byte - mit
               dem ganzen Rest als Stapel scheiterte LocalAlloc beim Start).
               Wer selbst reichlich mitbringt, bekommt nichts dazu: die
               Laufzeit von Visual Basic 4.0 (40.000 Byte) schiebt noch ihre
               eigenen Daten davor und kam mit der Zugabe ueber 64 KB */
            if (!(w->flags & 0x8000u) && w->stack && w->stack < 3 * STK_EXTRA) {
                unsigned long room = 0x10000UL - sz32 - w->stack
                                     - (w->heap ? w->heap : 1024);
                if ((long)room > 0)
                    w->stack += (WORD)(room > 2UL * STK_EXTRA ? STK_EXTRA : room / 2);
            }
            /* SP gerade wie unter Windows: Bit 0 im gesicherten BP heisst
               "ferner Aufruf", daran haengt die BP-Kette (Delphi 1.0) */
            w->stack &= ~1u;
            sz32 = (sz32 + 1 & ~1UL) + w->stack;
            if (w->ss == w->autodata && w->sp == 0)
                w->sp = (WORD)(sz32 > 0xFFFE ? 0xFFFE : sz32);
            sz32 += w->heap ? w->heap : 1024;
            if (sz32 > 0x10000UL)
                sz32 = 0x10000UL;
        }
        sz = sz32 >= 0x10000UL ? 0 : (WORD)sz32;
        w->seg[s].minalloc = sz;
        w->seg[s].sel = seg_new(sz);
        if (!w->seg[s].sel) {
            glogfn(k_nseg, s + 1);
            goto out;
        }
    }
    if ((w->flags & 0x0800) && w->nseg) {      /* selbstladend          */
        if (sl_boot(w, sh))
            goto out;
        goto loaded;
    }
    /* Inhalt und Relokationen */
    for (s = 0; s < w->nseg; s++) {
        WORD e = W(nh + 0x22) + s * 8;
        o = TW(e);
        len = TW(e + 2);
        /* Laenge 0 heisst 64 KB in der Datei - aber nur, wenn das Segment
           auch 64 KB gross ist (Mindestgroesse 0): Borlands TLINK gibt
           leeren Segmenten eine Dateistelle (BCW.EXE aus C++ 4.52)      */
        if (!o || (!len && TW(e + 6)))
            continue;
        w->seg[s].flen = len;
        w->seg[s].fpos = o;
        if (w16_lazy && !(w->seg[s].flags & 0x41)) {
            w->seg[s].lazy = o;                 /* Code ohne PRELOAD     */
            continue;
        }
        if (seg_read(w, s, o, len, sh)) {
            glogfn(k_rseg, s + 1);
            goto out;
        }
    }
    fix_prologs(w, -1);
    for (s = 0; s < w->nseg; s++)
        if (!(w->seg[s].flags & 1)) {           /* erst Code (die CPU prueft
                                                   den Typ vor P), dann P = 0 */
            if (w->seg[s].lazy) {
                fapi_call(NK_SEGCTL, SEG_TOCODE, w->seg[s].sel, xw_dx());
                fapi_call(NK_SEGCTL, SEG_ABSENT, w->seg[s].sel, 0);
                if (w->seg[s].flags & 0x1000)   /* gleich verwerfbar: die */
                    fapi_call(NK_SEGCTL, SEG_DISCARD, w->seg[s].sel, 0);
            } else                              /* Seiten zaehlen nicht als
                                                   Zusage (Excel 5 auf 4 MB:
                                                   6,7 MB, PRINT startete
                                                   daneben nicht mehr) */
                seg_code(&w->seg[s]);
        }
loaded:
    if (tr_sel) {                               /* Spur: Stummel zu Code */
        fapi_call(NK_SEGCTL, SEG_TOCODE, tr_sel, xw_dx());
        tr_sel = 0;
    }
    w->rsh = w->res_sel ? *(WORD FAR *)MKFP(w->res_sel, 0) : 0;
    if (nmiss)
        glogn("fehlende Importe: ", nmiss);
    if (w16_trace) {                            /* Absturzstellen zuordnen */
        glogs("Modul ", w->name);
        for (s = 0; s < w->nseg; s++)
            glogn("  Segment/Selektor ", ((WORD)(s + 1) << 12) | (w->seg[s].sel >> 3));
    }
    rc = m;
out:
    if (rc < 0)
        glogs("Laden abgebrochen: ", path);
    if (tsel)
        seg_del(tsel);
    lh_close();
    if (rc < 0 && w->used)
        w16_free(m);                            /* gibt auch dep[] frei  */
    else if (rc < 0) {
        for (i = 0; i < w->ndep; i++)
            dep_release(w->dep[i]);
        w->ndep = 0;
    } else
        for (s = 0; s < w->nseg; s++)           /* NFY_LOADSEG           */
            if (!w->seg[s].lazy)
                th_loadseg(m, s);
deps:
    for (i = 0; i < (WORD)nd; i++)              /* ohne Platz: zurueck   */
        dep_release(dl[i]);
    if (dsel)
        seg_del(dsel);
    if (top) {
        if (pend_n)
            pend_apply(rc, (BYTE)(top - 1));
        if (rc >= 0)
            wm[rc].refs += ld_ref[top - 1];
        if (ld_ref[top - 1])
            cyc_set((BYTE)(top - 1), rc);
        ld_sp = top - 1;
    }
    return rc;
}

void icon_mod_free(int m);              /* icon.c */
void w16_free(int m)
{
    struct w16mod FAR *w = &wm[m];
    int s, n;
    ds_cache_clear();                   /* Codesegmente werden frei      */
    if (!w->used || --w->refs)
        return;
    th_notify(6, m + HM1);                        /* NFY_DELMODULE         */
    icon_mod_free(m);                           /* Symbole aus LoadIcon  */
    ls_drop(MAKELONG(0, m + 1));
    rh_drop();
    hc_drop(w);
    if (w->seg_sel && w->autodata) {
        user_mod_free(w->seg[w->autodata - 1].sel);
        atom_mod_free(w->seg[w->autodata - 1].sel);
    }
    for (s = 0; w->seg_sel && s < w->nseg; s++)
        if (w->seg[s].sel) {
            th_notify(2, w->seg[s].sel);        /* NFY_FREESEG           */
            th_drop_sel(w->seg[s].sel);
            kx_drop_sel(w->seg[s].sel);
            fapi_call(NK_SEGCTL, SEG_TODATA, w->seg[s].sel, 0);
            seg_del(w->seg[s].sel);
        }
    seg_del(w->seg_sel);
    seg_del(w->ent_sel);
    seg_del(w->res_sel);
    seg_del(w->mdb);
    if (w->pmdb)
        seg_del(w->pmdb);
    w->pmdb = 0;
    own_free((BYTE)(OWN_MOD + m));              /* Ressourcen, GMEM_SHARE */
    w->used = 0;
    n = w->ndep;                                /* DLLs des Moduls       */
    w->ndep = 0;
    for (s = 0; s < n; s++)
        dep_release(w->dep[s]);
}

/* Kreise aufloesen: Word 6 laedt WWINTL.DLL, und die importiert aus
   WINWORD.EXE. Beide zaehlen den Verweis des anderen und blieben nach dem
   Ende von Word fuer immer geladen (6,5 MB). Ein Modul lebt, wenn es mehr
   Verweise hat, als andere Module auf es halten (Task, LoadLibrary), oder
   wenn ein lebendes es braucht; der Rest geht. Nach dem Ende einer Task. */
void w16_gc(void)
{
    static BYTE __far live[NMOD];
    static int __far ext[NMOD];
    int m, k, n, again, dead = 0;
    if (ld_sp)                                  /* es laedt gerade etwas */
        return;
    for (m = 0; m < NMOD; m++)
        ext[m] = wm[m].used ? wm[m].refs : 0;
    for (m = 0; m < NMOD; m++)
        for (k = 0; wm[m].used && k < wm[m].ndep; k++)
            ext[wm[m].dep[k]]--;
    for (m = 0; m < NMOD; m++)
        live[m] = !wm[m].used || ext[m] != 0;
    do {
        again = 0;
        for (m = 0; m < NMOD; m++)
            for (k = 0; wm[m].used && live[m] && k < wm[m].ndep; k++)
                if (!live[wm[m].dep[k]])
                    live[wm[m].dep[k]] = 1, again = 1;
    } while (again);
    for (m = 0; m < NMOD; m++)                  /* erst alle WEP, solange */
        if (!live[m]) {                         /* noch jedes Modul da ist */
            dead = 1;
            if (wm[m].flags & 0x8000u)
                lib_wep(m);
        }
    if (!dead)
        return;
    for (m = 0; m < NMOD; m++)                  /* Verweise untereinander */
        if (!live[m] && wm[m].used) {           /* streichen              */
            for (k = n = 0; k < wm[m].ndep; k++)
                if (live[wm[m].dep[k]])
                    wm[m].dep[n++] = wm[m].dep[k];
            wm[m].ndep = (BYTE)n;
            wm[m].refs = 1;
        }
    for (m = 0; m < NMOD; m++)
        if (!live[m] && wm[m].used) {
            static const char __far t[] = "Modulkreis freigegeben: ";
            glogfs(t, wm[m].name);
            w16_free(m);
        }
}

/* ---- Ressourcen ----------------------------------------------------
   Kennung: Zahl (Selektor 0, MAKEINTRESOURCE) oder Name. Ergebnis von
   w16_res_find: Modul + 1 im Hochwort, Stelle des Eintrags (12 Byte) in
   der Tabelle im Niedrigwort; 0 = nicht gefunden. */
static int res_eq(struct w16mod FAR *w, WORD id, LPCSTR want)
{
    BYTE FAR *t = MKFP(w->res_sel, 0);
    WORD l, i;
    if (SELOF(want) == 0)
        return id == (OFFOF(want) | 0x8000u);
    if (id & 0x8000u) {                         /* "#123" als Zahl       */
        WORD v = 0;
        if (want[0] != '#')
            return 0;
        for (i = 1; want[i] >= '0' && want[i] <= '9'; i++)
            v = v * 10 + (want[i] - '0');
        return id == (v | 0x8000u);
    }
    l = t[id];
    for (i = 0; i < l; i++) {
        char a = t[id + 1 + i], b = want[i];
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b)
            return 0;
    }
    return want[l] == 0;
}

static int nt_eq(const char FAR *a, LPCSTR b)     /* ohne Gross/klein */
{
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y)
            return 0;
        if (!x)
            return 1;
    }
}

/* Namenstabelle (RT_NAMETABLE, Typ 15) aus Windows 3.0: Ressourcen mit
   Namen stehen dort als Zahl. Eintrag: WORD Laenge, WORD Typ (Zahl, Bit
   15 = Typ als Name dahinter), WORD Kennung, Typname, Name (je mit 0).
   Das Installationsprogramm von mIRC 5.91 (16 Bit) sucht so "INSTALL_DLG"
   (Dialog 1). Der Typ mit Bit 15 ist die Zahl aus der Ressourcentabelle:
   das Setup von Borland C++ 4.5 sucht "SCR"/"INSTALL" (7F01h, 1).
   Ergebnis: MAKELONG(Typ, Kennung) oder 0. */
static DWORD res_nametab(int m, LPCSTR type, LPCSTR name)
{
    struct w16mod FAR *w = &wm[m];
    WORD o = 2, cnt, k, sel, len, p;
    DWORD r = 0;
    while (!r && o + 8 <= w->res_len) {
        WORD tid = *(WORD FAR *)MKFP(w->res_sel, o);
        if (!tid)
            break;
        cnt = *(WORD FAR *)MKFP(w->res_sel, o + 2);
        o += 8;
        if (tid != 0x800Fu) {
            o += cnt * 12;
            continue;
        }
        for (k = 0; !r && k < cnt; k++, o += 12) {
            DWORD id = MAKELONG(o, m + 1);
            len = (WORD)w16_res_size(id);
            if ((sel = w16_res_load(m, id)) == 0)
                continue;
            for (p = 0; !r && p + 7 <= len; ) {
                WORD FAR *e = MKFP(sel, p);
                const char FAR *tn = MKFP(sel, p + 6), FAR *nm;
                if (e[0] < 7 || p + e[0] > len)
                    break;
                nm = tn;
                while (nm < (const char FAR *)MKFP(sel, p + e[0]) && *nm)
                    nm++;
                nm++;
                if (SELOF(type) ? e[1] & 0x8000u && nt_eq(tn, type)
                                : (e[1] & 0x7FFF) == OFFOF(type))
                    if (SELOF(name) ? nt_eq(nm, name)
                                    : (e[2] & 0x7FFF) == OFFOF(name))
                        r = MAKELONG(e[1] & 0x7FFF, e[2] & 0x7FFF);
                p += e[0];
            }
            seg_del(sel);
        }
    }
    return r;
}

/* 32-Bit-Programm: Modul ohne Segmente (w32_load), Ressourcen im Fenster
   des Programms (gui/w32res.c) */
DWORD w32_res_find(int m, LPCSTR type, LPCSTR name);
DWORD w32_res_size(DWORD id);
WORD  w32_res_load(DWORD id);
int   w32_res_read(DWORD id, DWORD off, WORD sel, WORD n);
static int res_w32(int m)
{
    return w32_on && !wm[m].nseg && !wm[m].seg_sel && !wm[m].res_sel;
}

DWORD w16_res_find(int m, LPCSTR type, LPCSTR name)
{
    struct w16mod FAR *w;
    WORD o = 2, cnt, k;
    if (m >= 0 && m < NMOD && wm[m].used && res_w32(m))
        return w32_res_find(m, type, name);
    if (m < 0 || m >= NMOD || !wm[m].used || !wm[m].res_sel)
        return 0;
    w = &wm[m];
    while (o + 8 <= w->res_len) {
        WORD tid = *(WORD FAR *)MKFP(w->res_sel, o);
        if (!tid)
            break;
        cnt = *(WORD FAR *)MKFP(w->res_sel, o + 2);
        o += 8;
        if (res_eq(w, tid, type)) {
            for (k = 0; k < cnt; k++, o += 12)
                if (res_eq(w, *(WORD FAR *)MKFP(w->res_sel, o + 6), name))
                    return MAKELONG(o, m + 1);
            break;
        }
        o += cnt * 12;
    }
    if ((SELOF(name) && name[0] != '#') || SELOF(type)) {
        DWORD q = res_nametab(m, type, name);
        if (q)                                  /* zwei Zahlen: endet     */
            return w16_res_find(m, MKFP(0, LOWORD(q)), MKFP(0, HIWORD(q)));
    }
    return 0;
}

/* Groesse (32 Bit - Typbibliotheken haben 190 KB) */
DWORD w16_res_size(DWORD id)
{
    int m = HIWORD(id) - 1;
    if (m < 0 || m >= NMOD || !wm[m].used)
        return 0;
    if (res_w32(m))
        return w32_res_size(id);
    return (DWORD)*(WORD FAR *)MKFP(wm[m].res_sel, LOWORD(id) + 2) << wm[m].rsh;
}

/* Stelle in der Datei (AccessResource) */
DWORD w16_res_pos(DWORD id)
{
    int m = HIWORD(id) - 1;
    if (m < 0 || m >= NMOD || !wm[m].used)
        return 0;
    return (DWORD)*(WORD FAR *)MKFP(wm[m].res_sel, LOWORD(id)) << wm[m].rsh;
}

/* Ressourcen-Lader des Typs, zu dem der Eintrag o gehoert (Feld
   "resloader" im Typkopf, SetResourceHandler) */
static DWORD res_handler(struct w16mod FAR *w, WORD o)
{
    WORD t = 2, cnt;
    while (t + 8 <= w->res_len) {
        if (!*(WORD FAR *)MKFP(w->res_sel, t))
            break;
        cnt = *(WORD FAR *)MKFP(w->res_sel, t + 2);
        if (o >= t + 8 && o < t + 8 + cnt * 12)
            return *(DWORD FAR *)MKFP(w->res_sel, t + 4);
        t += 8 + cnt * 12;
    }
    return 0;
}

/* SetResourceHandler (KERNEL.67): Lader fuer alle Typen type eintragen,
   vorigen zurueck (wie Wine). Selbstladende Module (CorelDRAW 5) packen
   ihre Ressourcen und entpacken sie im eigenen Lader */
DWORD w16_res_sethandler(int m, LPCSTR type, DWORD proc)
{
    struct w16mod FAR *w;
    WORD t = 2, cnt;
    DWORD prev = 0;
    if (m < 0 || m >= NMOD || !wm[m].used || !wm[m].res_sel)
        return 0;
    w = &wm[m];
    while (t + 8 <= w->res_len) {
        WORD tid = *(WORD FAR *)MKFP(w->res_sel, t);
        if (!tid)
            break;
        cnt = *(WORD FAR *)MKFP(w->res_sel, t + 2);
        if (res_eq(w, tid, type)) {
            prev = *(DWORD FAR *)MKFP(w->res_sel, t + 4);
            *(DWORD FAR *)MKFP(w->res_sel, t + 4) = proc;
        }
        t += 8 + cnt * 12;
    }
    return prev;
}

/* HRSRC wie Windows (Stelle in der Moduldatenbank) -> Kennung */
DWORD w16_res_bymdb(int m, WORD hr)
{
    WORD o;
    if (m < 0 || m >= NMOD || !wm[m].used || !wm[m].mdb || !wm[m].res_sel)
        return 0;
    o = hr - *(WORD FAR *)MKFP(wm[m].mdb, 0x24);
    return o >= 10 && o < wm[m].res_len ? MAKELONG(o, m + 1) : 0;
}

/* Modul der Ressource laedt sich selbst: sein Lader vergibt den Speicher */
int w16_selfload(DWORD id)
{
    return wm[HIWORD(id) - 1].mdb != 0;
}

WORD w16_res_load(int m, DWORD id)
{
    struct w16mod FAR *w;
    unsigned long pos;
    DWORD l32;
    WORD len, sel;
    (void)m;
    m = HIWORD(id) - 1;
    if (m < 0 || m >= NMOD || !wm[m].used)
        return 0;
    if (res_w32(m))
        return w32_res_load(id);
    w = &wm[m];
    if (w->mdb) {                       /* selbstladend: Lader der Ressource? */
        DWORD hp = res_handler(w, LOWORD(id));
        if (hp) {
            /* wie Wine NE_LoadResource: Handler(hMem, hModule, hRsrc),
               hRsrc = Stelle des NAMEINFO in der Moduldatenbank */
            static WORD rw[3];
            long x;
            rw[0] = 0; rw[1] = w->mdb;
            rw[2] = *(WORD FAR *)MKFP(w->mdb, 0x24) + LOWORD(id);
            x = call16((void FAR *)hp, w->autodata && w->seg[w->autodata - 1].sel ?
                       w->seg[w->autodata - 1].sel : w->mdb, 3, rw);
            return LOWORD(x) ? (LOWORD(x) | 7) : 0;
        }
    }
    pos = w16_res_pos(id);
    l32 = w16_res_size(id);
    if (!l32)
        return 0;
    /* ueber 64 KB wie Windows 3.1 als grosser Block (Selektorkette,
       __AHINCR = 8): das Setup von Yeah Write 1.5 traegt sein Archiv als
       806-KB-Ressource und las mit 0 nichts aus */
    sel = l32 > 0xFFF0u ? g_huge(l32) : seg_new((WORD)l32);
    if (!sel)
        return 0;
    if (rh != 0xFFFF && rh_m == (WORD)m) {
        lh = rh;
        rh = 0xFFFF;
    } else {
        rh_drop();
        fstrncpy(lpath, w->path, sizeof(lpath));
        lh = DosOpen(lpath);
    }
    len = 0;
    if (!NK_FAILED(lh) && !lseek(pos)) {
        WORD s = sel;
        DWORD rest = l32;
        while (rest) {
            WORD k = rest > 0x8000UL ? 0x8000U : (WORD)rest;
            if (lread_sel(s, len, k))
                break;
            rest -= k;
            len += k;
            if (!len)                   /* 64 KB voll: naechste Kachel */
                s += 8;
        }
        len = rest != 0;
    } else
        len = 1;
    if (len) {
        glogs("Ressource nicht lesbar: ", w->path); glogn(" h ", lh);
        if (!NK_FAILED(lh))
            lh_close();
        if (!g_hfree(sel))
            seg_del(sel);
        return 0;
    }
    rh = lh;
    rh_m = m;
    lh = 0xFFFF;                        /* siehe lh_close                */
    return sel;
}

/* Teil einer Ressource (ab off, n Byte) nach sel:0 - fuer Ressourcen ueber
   64 KB, die w16_res_load nicht am Stueck laedt (Startbild von Access 2.0:
   Bitmap 520x317 mit 16 Farben, 82 KB). 0 = gelesen */
int w16_res_read(DWORD id, DWORD off, WORD sel, WORD n)
{
    int m = HIWORD(id) - 1, bad;
    if (m < 0 || m >= NMOD || !wm[m].used || off + n > w16_res_size(id))
        return 1;
    if (res_w32(m))
        return w32_res_read(id, off, sel, n);
    fstrncpy(lpath, wm[m].path, sizeof(lpath));
    lh = DosOpen(lpath);
    if (NK_FAILED(lh))
        return 1;
    bad = lseek(w16_res_pos(id) + off) || lread_sel(sel, 0, n);
    lh_close();
    return bad;
}

/* geladenes Modul nach Namen (DLL-Importe, LoadLibrary) -> 0.. oder -1 */
int w16_byname(LPCSTR name)
{
    int m;
    for (m = 0; m < NMOD; m++)
        if (wm[m].used && !fstricmp(wm[m].name, name))
            return m;
    return -1;
}

/* Adresse des Eintrags `ord` eines geladenen Moduls (GetProcAddress) */
void FAR *w16_entry(int m, WORD ord)
{
    WORD sg, off;
    if (m < 0 || m >= NMOD || !wm[m].used || ent_lookup(&wm[m], ord, &sg, &off)
        || !sg || sg > wm[m].nseg)
        return 0;
    return MKFP(wm[m].seg[sg - 1].sel, off);
}

/* Konstanter Eintrag (Segment FEh) `ord`: 1 und *val = Wert, sonst 0
   (GetProcAddress liefert dafuer wie Windows 3.1 FFFF:Wert) */
int w16_const(int m, WORD ord, WORD FAR *val)
{
    WORD sg, off;
    if (m < 0 || m >= NMOD || !wm[m].used || ent_lookup(&wm[m], ord, &sg, &off)
        || sg != 0xFE)
        return 0;
    *val = off;
    return 1;
}

/* Ordinalzahl zu einem exportierten Namen: residente Namen, dann die
   nicht residenten - beide liest es neu aus der Datei (die Kopftabellen
   gibt w16_load nach dem Laden frei; DAO2016.DLL hat ueber 16 KB
   residente Namen). 0 = nicht gefunden */
static WORD nm_scan(WORD sel, WORD len, LPCSTR name)
{
    BYTE FAR *t = MKFP(sel, 0);
    WORD o = 0, l, i;
    while (o < len && (l = t[o]) != 0 && o + l + 3 <= len) {
        for (i = 0; i < l; i++) {
            char a = t[o + 1 + i], b = name[i];
            if (a >= 'a' && a <= 'z') a -= 32;
            if (b >= 'a' && b <= 'z') b -= 32;
            if (a != b)
                break;
        }
        if (i == l && !name[l] && o)            /* Eintrag 0 = Modulname */
            return t[o + 1 + l] | (t[o + 2 + l] << 8);
        o += l + 3;
    }
    return 0;
}
static WORD ord_byname(int m, LPCSTR name);
/* auch waehrend des Ladens (Import ueber Namen): Zustand des laufenden
   Ladens (Datei, Stelle, NE-Kopf) sichern und danach zurueck */
WORD w16_ord_byname(int m, LPCSTR name)
{
    BYTE keep[64];
    WORD kh = lh, i, ord;
    unsigned long kp = lpos;
    for (i = 0; i < 64; i++)
        keep[i] = nh[i];
    ord = ord_byname(m, name);
    for (i = 0; i < 64; i++)
        nh[i] = keep[i];
    lh = kh;
    if (lh != 0xFFFF)                   /* mitten im Laden: Stelle zurueck */
        lseek(kp);
    return ord;
}
static WORD ord_byname(int m, LPCSTR name)
{
    WORD ord = 0, sel = 0, len;
    unsigned long base;
    if (m < 0 || m >= NMOD || !wm[m].used)
        return 0;
    fstrncpy(lpath, wm[m].path, sizeof(lpath));
    lh = DosOpen(lpath);
    if (NK_FAILED(lh))
        return 0;
    if (lread_near(mz, 64))
        goto out;
    base = W(mz + 0x3C);
    if (lseek(base) || lread_near(nh, 64))
        goto out;
    len = W(nh + 0x28) - W(nh + 0x26);          /* residente Namen      */
    if (len && len < 0xFFF0u && (sel = seg_new(len)) != 0) {
        if (!lseek(base + W(nh + 0x26)) && !lread_sel(sel, 0, len))
            ord = nm_scan(sel, len, name);
        seg_del(sel);
    }
    len = W(nh + 0x20);                         /* nicht residente      */
    if (!ord && len && len < 0xFFF0u && (sel = seg_new(len)) != 0) {
        if (!lseek(*(DWORD *)(nh + 0x2C)) && !lread_sel(sel, 0, len))
            ord = nm_scan(sel, len, name);
        seg_del(sel);
    }
out:
    lh_close();
    return ord;
}

/* Windows meldet eine fehlende DLL schon beim Start und startet das Programm
   nicht. Hier laeuft es, bis es sie wirklich braucht; dann sagt die
   Hauptschleife (xc_msg), woran es lag - vorher verschwand es stumm */
short APIC _wsprintf(LPSTR out, LPCSTR fmt, ...);
static const char __far ms_f1[] =
    "%s wurde beendet: Die Datei %s fehlt.";
static const char __far ms_f2[] =
    "%s wurde beendet: Das Programm braucht eine Funktion, die es hier nicht gibt.";
void lib_abort(void);                   /* krnl.c                       */
void w16_missing(void)
{
    glog("Aufruf einer fehlenden Win16-Funktion - Programm beendet");
    if (cur_task >= 0) {
        if (!xc_msg[0])
            _wsprintf(xc_msg, ms_dll[0] ? ms_f1 : ms_f2, (LPCSTR)wt[cur_task].name,
                      (LPCSTR)ms_dll);
        task_exit(cur_task, 0xFF);
    }
    lib_abort();
}
