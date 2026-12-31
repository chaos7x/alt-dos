/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_PR2.EXE (docs/WIN16-TEST.md): Standard-
 * dialoge (Datei, Suchen, Schrift, Farbe, Drucken), Druckereinstellungen
 * mitten im Auftrag und Schriften an- und abmelden. Ein Zeitgeber bedient die
 * Dialoge nach einer Schrittliste; Meldungsfenster beantwortet er und merkt
 * sich die Zahl ihrer Knoepfe. Nur Zahlen und Texte, die nicht von der
 * Sprache abhaengen.
 */
#include "w16log.h"
#include <commdlg.h>
#include <drivinit.h>

HDC WINAPI ResetDC(HDC, const DEVMODE FAR *);

static HINSTANCE inst;
static HWND mw;
static char s[400], nm[60];
static void _mset(void FAR *p, int c, unsigned n)
{
    BYTE FAR *b = (BYTE FAR *)p;
    while (n--) *b++ = (BYTE)c;
}
static void _mcpy(void FAR *d, const void FAR *q, unsigned n)
{
    BYTE FAR *b = (BYTE FAR *)d;
    const BYTE FAR *c = (const BYTE FAR *)q;
    while (n--) *b++ = *c++;
}

/* ---- INT 21h roh ---- */
static WORD rax, rbx, rcx, rdx, rcf, rsi, rdi, res_;
static WORD ids;                        /* DS fuer den Aufruf              */
static void i21(void)
{
    _asm {
        push ds
        push si
        push di
        push bp
        mov ax, rax
        mov bx, rbx
        mov cx, rcx
        mov dx, rdx
        mov si, rsi
        mov di, rdi
        push ds
        mov ds, ids
        int 21h
        pop ds
        mov rax, ax
        mov rbx, bx
        mov rcx, cx
        mov rdx, dx
        mov res_, es
        mov ax, 0
        adc ax, 0
        mov rcf, ax
        pop bp
        pop di
        pop si
        pop ds
    }
}
static WORD dos(WORD ax, WORD bx, WORD cx, LPCSTR p, WORD dx)
{
    rax = ax; rbx = bx; rcx = cx;
    if (p) {
        ids = SELECTOROF(p);
        rdx = OFFSETOF(p);
    } else {
        rdx = dx;
        _asm mov ids, ds
    }
    i21();
    return rcf ? 0x8000u | rax : rax;
}

/* ---- Dialoge bedienen ---- */
struct step { char op; int id; LPCSTR s; };
/* T Text setzen, C Befehl (id, HIWORD 0), W Kombifeld waehlen (s[0] - '0')
   und CBN_SELCHANGE, K Haken setzen, U Haken weg, F Eintrag der Liste waehlen
   und doppelt klicken, L Stand merken, N Dialog im Dialog, 0 Ende */
static const struct step *st;
static HWND cd;                         /* laufender Dialog                */
static int still, ans = IDNO;
static char tr[300];
static void (*nest)(void);

static void tadd(LPCSTR t)
{
    if (lstrlen(tr) + lstrlen(t) < sizeof(tr) - 2)
        lstrcat(tr, t);
}
static void cmd(HWND d, int id, int code)
{
    PostMessage(d, WM_COMMAND, id, MAKELPARAM(GetDlgItem(d, id), code));
}
static void stand(void)
{
    char b[120], t[80];
    t[0] = 0;
    GetDlgItemText(cd, 0x480, t, sizeof(t));
    wsprintf(b, "<%s|%d|", (LPSTR)t, (int)SendDlgItemMessage(cd, 0x460, LB_GETCOUNT, 0, 0L));
    tadd(b);
    t[0] = 0;
    GetDlgItemText(cd, 0x440, t, sizeof(t));
    tadd(t);
    tadd("> ");
}
void CALLBACK __export Tick(HWND h, UINT m, UINT id, DWORD t)
{
    HWND a = GetActiveWindow(), c;
    char cl[20], b[20];
    const struct step *x;
    int n;
    (void)h; (void)m; (void)id; (void)t;
    cl[0] = 0;
    if (a)
        GetClassName(a, cl, sizeof(cl));
    if (a && a != cd && a != mw &&
        (!lstrcmp(cl, "#32770") || !lstrcmp(cl, "#MSGBOX")) &&      /* AT-DOS */
        !GetDlgItem(a, 0x480) && !GetDlgItem(a, 0x470)) {
        for (n = 0, c = GetWindow(a, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
            GetClassName(c, cl, sizeof(cl));
            if (!lstrcmpi(cl, "Button"))
                n++;
        }
        wsprintf(b, "[%d] ", n);
        tadd(b);
        PostMessage(a, WM_COMMAND, GetDlgItem(a, ans) ? ans : GetDlgItem(a, IDOK) ? IDOK : IDCANCEL, 0L);
        still = 0;
        return;
    }
    if (!cd || !IsWindow(cd))
        return;
    x = st;
    if (!x || !x->op) {
        if (++still == 4) {
            tadd("offen ");
            stand();
            PostMessage(cd, WM_COMMAND, IDCANCEL, 0L);
        }
        return;
    }
    st++;
    still = 0;
    switch (x->op) {
    case 'T': SetDlgItemText(cd, x->id, x->s); break;
    case 'C': cmd(cd, x->id, 0); break;
    case 'W':
        SendDlgItemMessage(cd, x->id, CB_SETCURSEL, x->s[0] - '0', 0L);
        cmd(cd, x->id, CBN_SELCHANGE);
        break;
    case 'K': SendDlgItemMessage(cd, x->id, BM_SETCHECK, 1, 0L); break;
    case 'U': SendDlgItemMessage(cd, x->id, BM_SETCHECK, 0, 0L); break;
    case 'F':
        SendDlgItemMessage(cd, x->id, LB_SELECTSTRING, -1, (LPARAM)x->s);
        cmd(cd, x->id, LBN_SELCHANGE);
        cmd(cd, x->id, LBN_DBLCLK);
        break;
    case 'L': stand(); break;
    case 'N': nest(); break;
    }
}
static void (*initfn)(HWND);
UINT CALLBACK __export Hook(HWND d, UINT m, WPARAM w, LPARAM l)
{
    (void)w; (void)l;
    if (m == WM_INITDIALOG) {
        cd = d;
        if (initfn)
            initfn(d);
    }
    return 0;
}
static FARPROC hook;
static UINT tim;
static void los(const struct step *x)
{
    st = x; cd = 0; still = 0; tr[0] = 0;
}

/* ---- Datei oeffnen und speichern ---- */
static OPENFILENAME of;
static char datei[140], titel[40], cwd[80];
static void ofn_init(void)
{
    _mset(&of, 0, sizeof(of));
    of.lStructSize = sizeof(of);
    of.hwndOwner = mw;
    of.hInstance = inst;
    of.lpstrFilter = "Text\0*.txt\0Alles\0*.*\0";
    of.lpstrFile = datei;
    of.nMaxFile = sizeof(datei);
    of.lpstrFileTitle = titel;
    of.nMaxFileTitle = sizeof(titel);
    of.lpfnHook = (LPOFNHOOKPROC)hook;
    of.Flags = OFN_ENABLEHOOK;
    of.lpstrDefExt = "txt";
}
static void dat_neu(LPCSTR n) { _lclose(_lcreat(n, 0)); }
static void ofn_run(LPCSTR k, int save, LPCSTR vor, const struct step *x)
{
    BOOL r;
    dos(0x0E00, 0, 0, NULL, 2);
    dos(0x3B00, 0, 0, "C:\\RPR2", 0);
    lstrcpy(datei, vor);
    titel[0] = 0;
    los(x);
    r = save ? GetSaveFileName(&of) : GetOpenFileName(&of);
    cd = 0;
    cwd[0] = 0;
    rsi = OFFSETOF((LPSTR)cwd);
    dos(0x4700, 0, 0, NULL, 0);
    if (r)
        wsprintf(s, "ja %s %d %d %s", (LPSTR)datei, of.nFileOffset, of.nFileExtension, (LPSTR)titel);
    else
        wsprintf(s, "nein %lX", CommDlgExtendedError());
    lg_str(k, s);
    wsprintf(nm, "%s.mehr", k);
    wsprintf(s, "%lX i%ld cd=%s %s", of.Flags & ~(DWORD)OFN_ENABLEHOOK, of.nFilterIndex, (LPSTR)cwd, (LPSTR)tr);
    lg_str(nm, s);
}
static const struct step ok[] = { {'C', IDOK}, {0} };
static const struct step sL[] = { {'L'}, {'C', IDCANCEL}, {0} };
#define TOK(v, t) static const struct step v[] = { {'T', 0x480, t}, {'C', IDOK}, {0} }
#define TLK(v, t) static const struct step v[] = { {'T', 0x480, t}, {'C', IDOK}, {'L'}, {'C', IDCANCEL}, {0} }
TOK(s_a, "a.txt"); TOK(s_a0, "a"); TOK(s_neu, "neu.txt"); TOK(s_neu0, "neu"); TOK(s_ohne, "neu.");
TOK(s_doc, "x.doc"); TOK(s_ro, "ro.txt"); TOK(s_ueb, "sub\\c.txt"); TOK(s_nix, "nixda\\x.txt");
TOK(s_lang, "langername.text"); TOK(s_boes, "a<b.txt"); TOK(s_voll, "C:\\RPR2\\SUB\\C.TXT");
TOK(s_zwei, "a.txt b.txt"); TOK(s_blank, "  a.txt  "); TOK(s_lw, "q:\\a.txt"); TOK(s_leer, "");
TLK(s_mu, "*.doc"); TLK(s_mup, "sub\\*.*"); TLK(s_mupv, "c:\\rpr2\\sub\\*.txt"); TLK(s_vz, "sub");
TLK(s_vz2, "sub\\"); TLK(s_hoch, ".."); TLK(s_wur, "c:\\"); TLK(s_lw2, "c:"); TLK(s_mun, "nixda\\*.*");
static const struct step s_dbl[] = { {'K', 0x410}, {'F', 0x460, "b.txt"}, {0} };
static const struct step s_dbl2[] = { {'U', 0x410}, {'F', 0x460, "b.txt"}, {0} };
static const struct step s_dir[] = { {'F', 0x461, "sub"}, {'L'}, {'C', IDCANCEL}, {0} };
static const struct step s_typn[] = { {'T', 0x480, "abc.txt"}, {'W', 0x470, "1"}, {'L'}, {'C', IDCANCEL}, {0} };
static const struct step s_typ[] = { {'W', 0x470, "1"}, {'L'}, {'T', 0x480, "x.doc"}, {'C', IDOK}, {0} };

static void nest_ofn(void)
{
    OPENFILENAME alt;
    static char d2[80], t2[20];
    const struct step *as = st;
    HWND ad = cd;
    BOOL r;
    alt = of;
    ofn_init();
    of.hwndOwner = cd;
    of.lpstrFile = d2;
    of.nMaxFile = sizeof(d2);
    of.lpstrFileTitle = t2;
    of.nMaxFileTitle = sizeof(t2);
    of.lpstrFilter = "Nur C\0*.c\0";
    d2[0] = 0;
    st = s_doc;
    r = GetOpenFileName(&of);
    tadd(r ? "innen ja " : "innen nein ");
    tadd(d2);
    tadd(" ");
    of = alt;
    st = as;
    cd = ad;
}
static void t_ofn(void)
{
    static const struct step s_nest[] = { {'N'}, {'L'}, {'W', 0x470, "0"}, {'L'}, {'T', 0x480, "a"}, {'C', IDOK}, {0} };
    lg_group("Oeffnen");
    ofn_init();
    ofn_run("Muster", 0, "", sL);
    ofn_run("Name", 0, "", s_a);
    ofn_run("OhneEndung", 0, "", s_a0);
    ofn_run("Vorgabe", 0, "b.txt", ok);
    ofn_run("Vorgabe.Muster", 0, "*.doc", sL);
    ofn_run("Vorgabe.PfadMuster", 0, "c:\\rpr2\\sub\\*.*", sL);
    ofn_run("Vorgabe.Pfad", 0, "c:\\rpr2\\sub\\c.txt", sL);
    ofn_run("Neu", 0, "", s_neu);
    ofn_run("Fremde.Endung", 0, "", s_doc);
    ofn_run("Endpunkt", 0, "", s_ohne);
    ofn_run("Unterordner", 0, "", s_ueb);
    ofn_run("Voll", 0, "", s_voll);
    ofn_run("Zu.lang", 0, "", s_lang);
    ofn_run("Zeichen", 0, "", s_boes);
    ofn_run("Leerzeichen", 0, "", s_blank);
    ofn_run("Leer", 0, "", s_leer);
    ofn_run("Zwei", 0, "", s_zwei);
    ofn_run("Pfad.fehlt", 0, "", s_nix);
    ofn_run("Laufwerk.fehlt", 0, "", s_lw);
    ofn_run("Muster.neu", 0, "", s_mu);
    ofn_run("Muster.Pfad", 0, "", s_mup);
    ofn_run("Muster.voll", 0, "", s_mupv);
    ofn_run("Muster.fehlt", 0, "", s_mun);
    ofn_run("Ordner", 0, "", s_vz);
    ofn_run("Ordner.Strich", 0, "", s_vz2);
    ofn_run("Ordner.hoch", 0, "", s_hoch);
    ofn_run("Ordner.Wurzel", 0, "", s_wur);
    ofn_run("Ordner.Laufwerk", 0, "", s_lw2);
    ofn_run("Ordner.doppelt", 0, "", s_dir);
    ofn_run("Typ", 0, "", s_typ);
    of.nFilterIndex = 2;
    ofn_run("Typ2", 0, "", sL);
    ofn_run("Typ.Name", 0, "", s_typn);
    ofn_init();
    ofn_run("Haken.doppelt", 0, "", s_dbl);
    ofn_run("Haken.weg", 0, "", s_dbl2);
    of.lpstrDefExt = NULL;
    ofn_run("OhneVorgabe", 0, "", s_neu0);
    ofn_run("OhneVorgabe.a", 0, "", s_a0);
    ofn_init();
    of.Flags |= OFN_FILEMUSTEXIST;
    ofn_run("Muss.da", 0, "", s_neu);
    ofn_run("Muss.da.a", 0, "", s_a0);
    ofn_run("Muss.da.Pfad", 0, "", s_nix);
    ofn_init();
    of.Flags |= OFN_PATHMUSTEXIST;
    ofn_run("PfadMuss", 0, "", s_nix);
    ofn_run("PfadMuss.neu", 0, "", s_neu);
    ofn_init();
    ans = IDYES;
    of.Flags |= OFN_CREATEPROMPT;
    ofn_run("Anlegen.ja", 0, "", s_neu);
    ans = IDNO;
    ofn_run("Anlegen.nein", 0, "", s_neu);
    ofn_init();
    of.Flags |= OFN_NOCHANGEDIR;
    ofn_run("Bleiben", 0, "", s_ueb);
    ofn_init();
    of.Flags |= OFN_NOVALIDATE;
    ofn_run("Ungeprueft", 0, "", s_boes);
    ofn_run("Ungeprueft.a", 0, "", s_a0);
    ofn_init();
    of.nMaxFile = 6;
    ofn_run("Puffer.klein", 0, "", s_a);
    wsprintf(s, "%u", *(WORD FAR *)datei);
    lg_str("Puffer.klein.Groesse", s);
    ofn_init();
    of.nMaxFileTitle = 4;
    ofn_run("Titel.klein", 0, "", s_a);
    ofn_init();
    of.lStructSize = 10;
    ofn_run("Struktur", 0, "", s_a);
    ofn_init();
    of.lpstrInitialDir = "C:\\RPR2\\SUB";
    ofn_run("Start", 0, "", sL);
    of.lpstrInitialDir = "C:\\NIXDA";
    ofn_run("Start.fehlt", 0, "", sL);
    ofn_init();
    {
        static char cf[60];
        _mcpy(cf, "Eigen\0*.c\0", 11);
        of.lpstrCustomFilter = cf;
        of.nMaxCustFilter = sizeof(cf);
        ofn_run("Eigen", 0, "", sL);
        ofn_run("Eigen.Muster", 0, "", s_mu);
        lg_str("Eigen.danach", cf + lstrlen(cf) + 1);
        of.nFilterIndex = 1;
        ofn_run("Eigen.Index1", 0, "", sL);
    }
    ofn_init();
    nest = nest_ofn;
    ofn_run("Verschachtelt", 0, "", s_nest);

    lg_group("Speichern");
    ofn_init();
    ofn_run("Neu", 1, "", s_neu0);
    ofn_run("Da", 1, "", s_a);
    of.Flags |= OFN_OVERWRITEPROMPT;
    ofn_run("Frage.nein", 1, "", s_a);
    ans = IDYES;
    ofn_run("Frage.ja", 1, "", s_a);
    ans = IDNO;
    ofn_run("Schutz", 1, "", s_ro);
    ofn_init();
    ofn_run("Schutz.ohne", 1, "", s_ro);
    of.Flags |= OFN_NOREADONLYRETURN;
    ofn_run("Schutz.nicht", 1, "", s_ro);
    ofn_init();
    ofn_run("Pfad.fehlt", 1, "", s_nix);
    ofn_run("Muster", 1, "", s_mup);
    ofn_run("Ordner", 1, "", s_vz);
    ofn_run("Vorgabe", 1, "sub\\neu.txt", ok);
}

/* ---- Suchen und Ersetzen ---- */
static UINT frm;
static char frb[200];
static FINDREPLACE f1, f2;
LRESULT CALLBACK __export WProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == frm && frm) {
        FINDREPLACE FAR *f = (FINDREPLACE FAR *)l;
        char b[90];
        wsprintf(b, "%d:%lX:%s:%s ", f == &f1 ? 1 : f == &f2 ? 2 : 9, f->Flags & 0xFF,
                 f->lpstrFindWhat, f->lpstrReplaceWith ? f->lpstrReplaceWith : (LPSTR)"-");
        if (lstrlen(frb) + lstrlen(b) < sizeof(frb))
            lstrcat(frb, b);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}
static void pump(void)
{
    MSG m;
    int i;
    for (i = 0; i < 40; i++)
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
}
static void fr_init(FINDREPLACE *f, LPSTR a, LPSTR b)
{
    _mset(f, 0, sizeof(*f));
    f->lStructSize = sizeof(*f);
    f->hwndOwner = mw;
    f->hInstance = inst;
    f->lpstrFindWhat = a;
    f->wFindWhatLen = 20;
    f->lpstrReplaceWith = b;
    f->wReplaceWithLen = b ? 20 : 0;
}
static void t_such(void)
{
    static char a1[20], a2[20], b2[20];
    HWND h1, h2;
    lg_group("Suchen");
    frm = RegisterWindowMessage("commdlg_FindReplace");
    lstrcpy(a1, "eins"); lstrcpy(a2, "zwei"); lstrcpy(b2, "neu");
    fr_init(&f1, a1, NULL);
    f1.Flags = FR_DOWN;
    fr_init(&f2, a2, b2);
    f2.Flags = FR_MATCHCASE | FR_WHOLEWORD;
    frb[0] = 0;
    h1 = FindText(&f1);
    lg_yes("Eins", h1 != 0);
    h2 = ReplaceText(&f2);
    lg_yes("Zwei", h2 != 0);
    lg_yes("Verschieden", h1 != h2);
    GetDlgItemText(h1, 0x480, s, 40); lg_str("Text1", s);
    GetDlgItemText(h2, 0x480, s, 40); lg_str("Text2", s);
    pump();
    SetDlgItemText(h1, 0x480, "uno");
    SendMessage(h1, WM_COMMAND, IDOK, 0L);
    SetDlgItemText(h2, 0x480, "due");
    SetDlgItemText(h2, 0x481, "zahl");
    SendMessage(h2, WM_COMMAND, 0x400, 0L);
    lg_str("Weiter", frb); frb[0] = 0;
    SendMessage(h1, WM_COMMAND, IDOK, 0L);
    SendMessage(h2, WM_COMMAND, IDOK, 0L);
    SendMessage(h2, WM_COMMAND, 0x401, 0L);
    lg_str("Nochmal", frb); frb[0] = 0;
    SendMessage(h1, WM_COMMAND, IDCANCEL, 0L);
    lg_yes("Eins.weg", !IsWindow(h1));
    lg_yes("Zwei.da", IsWindow(h2));
    SendMessage(h2, WM_COMMAND, IDCANCEL, 0L);
    lg_str("Ende", frb); frb[0] = 0;
    f1.lStructSize = 5;
    lg_yes("Struktur", FindText(&f1) != 0);
    lg_hex("Struktur.Fehler", CommDlgExtendedError());
    fr_init(&f1, a1, NULL);
    f1.wFindWhatLen = 0;
    lg_yes("Laenge0", (h1 = FindText(&f1)) != 0);
    lg_hex("Laenge0.Fehler", CommDlgExtendedError());
    if (h1 && IsWindow(h1)) DestroyWindow(h1);
    fr_init(&f1, NULL, NULL);
    lg_yes("OhneText", (h1 = FindText(&f1)) != 0);
    lg_hex("OhneText.Fehler", CommDlgExtendedError());
    if (h1 && IsWindow(h1)) DestroyWindow(h1);
    /* Suchen, waehrend ein anderer Dialog geschlossen wurde, ohne IDCANCEL */
    fr_init(&f1, a1, NULL);
    lstrcpy(a1, "drei");
    h1 = FindText(&f1);
    lg_yes("Drei", h1 != 0);
    DestroyWindow(h1);
    fr_init(&f2, a2, b2);
    h2 = ReplaceText(&f2);
    lg_yes("Vier", h2 != 0 && IsWindow(h2));
    frb[0] = 0;
    SendMessage(h2, WM_COMMAND, IDCANCEL, 0L);
    lg_str("Vier.Ende", frb);
    fr_init(&f1, a1, NULL);
    lstrcpy(a1, "");
    h1 = FindText(&f1);
    lg_yes("Leer.OK.an", IsWindowEnabled(GetDlgItem(h1, IDOK)));
    SetDlgItemText(h1, 0x480, "x");
    pump();
    lg_yes("Text.OK.an", IsWindowEnabled(GetDlgItem(h1, IDOK)));
    lg_num("Grenze", (long)SendDlgItemMessage(h1, 0x480, WM_GETTEXTLENGTH, 0, 0L));
    SendMessage(h1, WM_COMMAND, IDCANCEL, 0L);
}

/* ---- Schrift ---- */
static CHOOSEFONT cf;
static LOGFONT lf;
static char stil[40];
static void cf_init(void)
{
    _mset(&cf, 0, sizeof(cf));
    _mset(&lf, 0, sizeof(lf));
    cf.lStructSize = sizeof(cf);
    cf.hwndOwner = mw;
    cf.hInstance = inst;
    cf.lpLogFont = &lf;
    cf.Flags = CF_SCREENFONTS | CF_ENABLEHOOK | CF_INITTOLOGFONTSTRUCT;
    cf.lpfnHook = (LPCFHOOKPROC)hook;
    cf.rgbColors = RGB(1, 2, 3);
    cf.lpszStyle = stil;
    lf.lfHeight = -16;
    lf.lfWeight = 400;
    lstrcpy(lf.lfFaceName, "Courier New");
}
static void cf_run(LPCSTR k, const struct step *x)
{
    BOOL r;
    los(x);
    r = ChooseFont(&cf);
    cd = 0;
    if (r)
        wsprintf(s, "ja %s h%d w%d i%d u%d s%d pt%d c%lX t%X", (LPSTR)lf.lfFaceName, lf.lfHeight, lf.lfWeight,
                 lf.lfItalic != 0, lf.lfUnderline != 0, lf.lfStrikeOut != 0, cf.iPointSize, cf.rgbColors, cf.nFontType);
    else
        wsprintf(s, "nein %lX", CommDlgExtendedError());
    lg_str(k, s);
    if (tr[0]) {
        wsprintf(nm, "%s.mehr", k);
        lg_str(nm, tr[0] == '[' ? (LPSTR)"Meldung" : (LPSTR)tr);
    }
}
static void t_schrift(void)
{
    static const struct step gr[] = { {'T', 0x472, "14"}, {'C', IDOK}, {0} };
    static const struct step gr0[] = { {'T', 0x472, "abc"}, {'C', IDOK}, {0} };
    static const struct step gr1[] = { {'T', 0x472, "0"}, {'C', IDOK}, {0} };
    static const struct step gr2[] = { {'T', 0x472, "40"}, {'C', IDOK}, {0} };
    static const struct step gr3[] = { {'T', 0x472, ""}, {'C', IDOK}, {0} };
    static const struct step fa[] = { {'T', 0x470, "Nixschrift"}, {'C', IDOK}, {0} };
    static const struct step fe[] = { {'W', 0x471, "2"}, {'C', IDOK}, {0} };
    static const struct step un[] = { {'K', 0x411}, {'C', IDOK}, {0} };
    lg_group("Schrift");
    cf_init();
    cf_run("OK", ok);
    cf_init(); lf.lfWeight = 700; lf.lfItalic = 1; lf.lfUnderline = 1;
    cf_run("FettKursivUnter", ok);
    cf_init(); cf.Flags |= CF_EFFECTS; lf.lfUnderline = 1; lf.lfStrikeOut = 1; cf.rgbColors = RGB(255, 0, 0);
    cf_run("Effekte", ok);
    cf_init(); cf.Flags |= CF_EFFECTS;
    cf_run("Effekte.Farbe", ok);
    cf_init(); cf.Flags |= CF_EFFECTS;
    cf_run("Effekte.Unter", un);
    cf_init();
    cf_run("Groesse", gr);
    cf_init();
    cf_run("Groesse.Text", gr0);
    cf_init();
    cf_run("Groesse.0", gr1);
    cf_init();
    cf_run("Groesse.leer", gr3);
    cf_init(); cf.Flags |= CF_LIMITSIZE; cf.nSizeMin = 8; cf.nSizeMax = 20;
    cf_run("Grenze", gr2);
    cf_init(); cf.Flags |= CF_LIMITSIZE; cf.nSizeMin = 8; cf.nSizeMax = 20;
    cf_run("Grenze.gut", gr);
    cf_init(); cf.Flags |= CF_LIMITSIZE; cf.nSizeMin = 20; cf.nSizeMax = 8;
    cf_run("Grenze.falsch", gr);
    cf_init();
    cf_run("Fehlt", fa);
    cf_init(); cf.Flags |= CF_FORCEFONTEXIST;
    cf_run("Fehlt.muss", fa);
    cf_init();
    cf_run("Fett", fe);
    cf_init(); lf.lfHeight = 0;
    cf_run("Hoehe0", ok);
    cf_init(); lf.lfFaceName[0] = 0;
    los(ok); lg_yes("OhneName", ChooseFont(&cf)); cd = 0;
    cf_init(); cf.Flags = (cf.Flags & ~CF_SCREENFONTS);
    cf_run("OhneArt", ok);
    cf_init(); cf.lStructSize = 5;
    cf_run("Struktur", ok);
    cf_init(); cf.Flags |= CF_TTONLY | CF_FIXEDPITCHONLY;
    cf_run("Fest", ok);
    cf_init(); cf.Flags |= CF_USESTYLE; stil[0] = 0;
    cf_run("Stil.leer", ok);
    lg_yes("Stil.danach", stil[0] != 0);
    cf_init(); cf.Flags |= CF_USESTYLE;
    cf_run("Stil.Fett", fe);
    lg_yes("Stil.Fett.danach", stil[0] == 'F' || stil[0] == 'B');
    cf_init(); cf.Flags |= CF_USESTYLE;         /* Stil aus dem letzten Mal */
    cf_run("Stil.gilt", ok);
}

/* ---- Farbe ---- */
static void t_farbe(void)
{
    static CHOOSECOLOR cc;
    static COLORREF cu[16];
    static const struct step rot[] = { {'T', 706, "300"}, {'C', IDOK}, {0} };
    static const struct step rgb[] = { {'T', 706, "10"}, {'T', 707, "20"}, {'T', 708, "30"}, {'C', 712}, {'C', IDOK}, {0} };
    static const struct step ab[] = { {'T', 706, "10"}, {'T', 707, "20"}, {'T', 708, "30"}, {'C', 712}, {'C', IDCANCEL}, {0} };
    int i, n;
    lg_group("Farbe");
    for (n = 0; n < 5; n++) {
        for (i = 0; i < 16; i++)
            cu[i] = RGB(i, i, i);
        _mset(&cc, 0, sizeof(cc));
        cc.lStructSize = n == 3 ? 7 : sizeof(cc);
        cc.hwndOwner = mw;
        cc.hInstance = (HWND)inst;
        cc.rgbResult = RGB(200, 100, 50);
        cc.lpCustColors = cu;
        cc.Flags = CC_ENABLEHOOK | (n ? CC_RGBINIT : 0) | (n > 1 ? CC_FULLOPEN : 0);
        cc.lpfnHook = (LPCCHOOKPROC)hook;
        los(n < 2 || n == 3 ? ok : n == 2 ? rgb : ab);
        i = ChooseColor(&cc);
        cd = 0;
        if (i)
            wsprintf(s, "ja %lX %lX %lX %s", cc.rgbResult, cu[0], cu[15], (LPSTR)tr);
        else
            wsprintf(s, "nein %lX %lX %lX", CommDlgExtendedError(), cu[0], cu[15]);
        wsprintf(nm, "Lauf%d", n);
        lg_str(nm, s);
    }
    (void)rot;
}

/* ---- Drucken ---- */
static PRINTDLG pd;
static void pd_init(void)
{
    _mset(&pd, 0, sizeof(pd));
    pd.lStructSize = sizeof(pd);
    pd.hwndOwner = mw;
    pd.hInstance = inst;
    pd.Flags = PD_ENABLEPRINTHOOK | PD_ENABLESETUPHOOK;
    pd.lpfnPrintHook = (LPPRINTHOOKPROC)hook;
    pd.lpfnSetupHook = (LPSETUPHOOKPROC)hook;
    pd.nMinPage = 1; pd.nMaxPage = 20;
    pd.nCopies = 1;
}
static void pd_such(HWND d)                     /* Stand beim Oeffnen      */
{
    char b[80];
    BOOL o;
    wsprintf(b, "%d%d%d ", IsDlgButtonChecked(d, 0x420) != 0, IsDlgButtonChecked(d, 0x421) != 0, IsDlgButtonChecked(d, 0x422) != 0);
    tadd(b);
    wsprintf(b, "von%u bis%u ", GetDlgItemInt(d, 0x480, &o, 0), GetDlgItemInt(d, 0x481, &o, 0));
    tadd(b);
    wsprintf(b, "n%u ", GetDlgItemInt(d, 0x482, &o, 0));
    tadd(b);
}
static int dmc(int neu)                         /* dmCopies (neu: setzen)  */
{
    LPDEVMODE d;
    int c;
    if (!pd.hDevMode || (d = (LPDEVMODE)GlobalLock(pd.hDevMode)) == 0)
        return -1;
    if (neu) {
        d->dmCopies = neu;
        d->dmFields |= 0x100;                   /* DM_COPIES               */
    }
    c = d->dmCopies;
    GlobalUnlock(pd.hDevMode);
    return c;
}
static void pd_run(LPCSTR k, const struct step *x)
{
    BOOL r;
    los(x);
    r = PrintDlg(&pd);
    cd = 0;
    if (r)
        wsprintf(s, "ja n%u dm%d %u-%u %lX", pd.nCopies, dmc(0), pd.nFromPage, pd.nToPage,
                 pd.Flags & 0x33);
    else
        wsprintf(s, "nein %lX n%u", CommDlgExtendedError(), pd.nCopies);
    lg_str(k, s);
    wsprintf(nm, "%s.mehr", k);
    lg_str(nm, tr);
}
static void t_dlgdruck(void)
{
    static const struct step co[] = { {'T', 0x482, "3"}, {'C', IDOK}, {0} };
    static const struct step co0[] = { {'T', 0x482, "0"}, {'C', IDOK}, {0} };
    static const struct step coL[] = { {'T', 0x482, ""}, {'C', IDOK}, {0} };
    static const struct step se[] = { {'C', 0x422}, {'T', 0x480, "2"}, {'T', 0x481, "5"}, {'C', IDOK}, {0} };
    static const struct step seu[] = { {'C', 0x422}, {'T', 0x480, "7"}, {'T', 0x481, "5"}, {'C', IDOK}, {0} };
    static const struct step sea[] = { {'C', 0x422}, {'T', 0x480, "7"}, {'T', 0x481, "50"}, {'C', IDOK}, {0} };
    static const struct step sel[] = { {'C', 0x422}, {'T', 0x480, ""}, {'T', 0x481, ""}, {'C', IDOK}, {0} };
    static const struct step seo[] = { {'C', 0x422}, {'T', 0x480, "3"}, {'T', 0x481, ""}, {'C', IDOK}, {0} };
    static const struct step da[] = { {'K', 0x410}, {'C', IDOK}, {0} };
    static const struct step ab[] = { {'T', 0x482, "3"}, {'C', IDCANCEL}, {0} };
    HGLOBAL hm;
    lg_group("Drucken");
    initfn = pd_such;
    pd_init();
    pd_run("OK", ok);
    pd_run("Nochmal", co);                      /* mit den Griffen davon   */
    pd_run("Drittes", ok);
    pd_init();
    pd.nCopies = 4;
    pd_run("Kopien4", ok);
    pd_init();
    pd.Flags |= PD_USEDEVMODECOPIES;
    pd_run("DevKopien", co);
    pd.nCopies = 1;
    pd_run("DevKopien.wieder", ok);
    pd.Flags &= ~PD_USEDEVMODECOPIES;
    dmc(5); pd.nCopies = 2;
    pd_run("DevModeOhne", ok);
    pd_init();
    pd_run("Kopien0", co0);
    pd_init();
    pd_run("KopienLeer", coL);
    pd_init(); pd.nCopies = 0;
    pd_run("nCopies0", ok);
    pd_init();
    pd_run("Seiten", se);
    pd_run("Seiten.nochmal", ok);
    pd_init();
    pd_run("Seiten.verkehrt", seu);
    pd_init();
    pd_run("Seiten.ausserhalb", sea);
    pd_init();
    pd_run("Seiten.leer", sel);
    pd_init();
    pd_run("Seiten.offen", seo);
    pd_init(); pd.nFromPage = 0xFFFF; pd.nToPage = 0xFFFF;
    pd_run("Seiten.FFFF", ok);
    pd_init(); pd.nFromPage = 3; pd.nToPage = 30; pd.Flags |= PD_PAGENUMS;
    pd_run("Seiten.Vorgabe.falsch", ok);
    pd_init(); pd.Flags |= PD_SELECTION;
    pd_run("Auswahl", ok);
    pd_init();
    pd_run("Abbruch", ab);
    pd_init();
    pd_run("InDatei", da);
    if (pd.hDevNames) {
        DEVNAMES FAR *n = (DEVNAMES FAR *)GlobalLock(pd.hDevNames);
        lg_str("InDatei.Ausgabe", (LPCSTR)n + n->wOutputOffset);
        lg_num("InDatei.Vorgabe", n->wDefault);
        GlobalUnlock(pd.hDevNames);
    }
    pd_init(); pd.lStructSize = 9;
    pd_run("Struktur", ok);
    initfn = NULL;
    pd_init(); pd.Flags |= PD_RETURNDEFAULT;
    pd_run("Vorgabe", ok);
    lg_yes("Vorgabe.Griffe", pd.hDevMode && pd.hDevNames);
    hm = pd.hDevMode;
    pd_run("Vorgabe.mitGriff", ok);
    pd.hDevNames = 0; pd.hDevMode = hm;
    pd_run("Vorgabe.nurModus", ok);
    pd_init(); pd.Flags |= PD_RETURNDEFAULT | PD_RETURNDC;
    pd_run("Vorgabe.DC", ok);
    lg_yes("Vorgabe.DC.da", pd.hDC != 0);
    if (pd.hDC) DeleteDC(pd.hDC);
    pd_init(); pd.Flags |= PD_RETURNDC | PD_RETURNIC;
    pd_run("DCundIC", ok);
    lg_yes("DCundIC.da", pd.hDC != 0);
    if (pd.hDC) DeleteDC(pd.hDC);
    pd_init(); pd.Flags |= PD_PRINTSETUP | PD_RETURNDC;
    pd_run("Einrichten.DC", ok);
    lg_yes("Einrichten.DC.da", pd.hDC != 0);
    if (pd.hDC) DeleteDC(pd.hDC);
}

/* ---- Einstellungen im Auftrag ---- */
static char gdev[60], *gdrv, *gport;
static HDC mk(void)
{
    char *p;
    GetProfileString("windows", "device", "", gdev, sizeof(gdev));
    for (p = gdev; *p && *p != ','; p++) ;
    if (*p) *p++ = 0;
    gdrv = p;
    for (; *p && *p != ','; p++) ;
    if (*p) *p++ = 0;
    gport = p;
    return CreateDC(gdrv, gdev, gport, NULL);
}
static void lage(LPCSTR k, HDC h)
{
    lg_raw(k, GetDeviceCaps(h, HORZRES) > GetDeviceCaps(h, VERTRES) ? "quer" : "hoch");
}
static void t_auftrag(void)
{
    static BYTE dmb[1024];
    LPDEVMODE dm = (LPDEVMODE)dmb, g;
    DOCINFO di;
    HDC h;
    int n, a;
    struct { short o, r; } op;
    lg_group("Auftrag");
    pd_init();
    pd.Flags = PD_RETURNDEFAULT;
    if (!PrintDlg(&pd) || !pd.hDevMode)
        return;
    g = (LPDEVMODE)GlobalLock(pd.hDevMode);
    _mcpy(dm, g, GlobalSize(pd.hDevMode) > sizeof(dmb) ? sizeof(dmb) : (WORD)GlobalSize(pd.hDevMode));
    GlobalUnlock(pd.hDevMode);
    dm->dmFields = 1;
    di.cbSize = sizeof(di);
    di.lpszDocName = "R_PR2";
    di.lpszOutput = "C:\\RPR2\\P.OUT";
    h = mk();
    lage("Anfang", h);
    lg_yes("StartDoc", StartDoc(h, &di) > 0);
    dm->dmOrientation = 2;
    lg_yes("Reset.vorSeite", ResetDC(h, dm) != 0);
    lage("Reset.vorSeite.Lage", h);
    lg_yes("StartPage", StartPage(h) > 0);
    lage("Seite1", h);
    dm->dmOrientation = 1;
    lg_yes("Reset.inSeite", ResetDC(h, dm) != 0);
    lage("Reset.inSeite.Lage", h);
    lg_yes("EndPage", EndPage(h) > 0);
    lg_yes("Reset.danach", ResetDC(h, dm) != 0);
    lage("Reset.danach.Lage", h);
    lg_yes("StartPage2", StartPage(h) > 0);
    lage("Seite2", h);
    lg_yes("EndPage2", EndPage(h) > 0);
    lg_yes("EndDoc", EndDoc(h) > 0);
    DeleteDC(h);
    /* Escape GETSETPRINTORIENT */
    h = mk();
    op.o = 2; op.r = 0;
    lg_num("ORIENT.frage", Escape(h, GETSETPRINTORIENT, 0, NULL, NULL));
    lg_num("ORIENT.quer", Escape(h, GETSETPRINTORIENT, sizeof(op), (LPCSTR)&op, NULL));
    lage("ORIENT.quer.Lage", h);
    lg_num("ORIENT.quer.frage", Escape(h, GETSETPRINTORIENT, 0, NULL, NULL));
    DeleteDC(h);
    /* Kopien */
    h = mk();
    n = 3; a = -1;
    lg_num("SETCOPYCOUNT.3", Escape(h, SETCOPYCOUNT, sizeof(n), (LPCSTR)&n, &a));
    lg_num("SETCOPYCOUNT.3.ist", a);
    n = 0; a = -1;
    lg_num("SETCOPYCOUNT.0", Escape(h, SETCOPYCOUNT, sizeof(n), (LPCSTR)&n, &a));
    lg_num("SETCOPYCOUNT.0.ist", a);
    n = 200; a = -1;
    lg_num("SETCOPYCOUNT.200", Escape(h, SETCOPYCOUNT, sizeof(n), (LPCSTR)&n, &a));
    lg_num("SETCOPYCOUNT.200.ist", a);
    DeleteDC(h);
    /* viele Drucker-DCs auf einmal */
    {
        HDC ic[12];
        for (n = 0; n < 12 && (ic[n] = CreateIC(gdrv, gdev, gport, NULL)) != 0; n++)
            ;
        lg_num("ICs", n);
        while (n)
            DeleteDC(ic[--n]);
    }
    dos(0x4100, 0, 0, "C:\\RPR2\\P.OUT", 0);
}

/* ---- Schriften an- und abmelden ---- */
int CALLBACK __export Zaehl(const LOGFONT FAR *l, const TEXTMETRIC FAR *t, int ty, LPARAM p)
{
    (void)l; (void)t; (void)ty;
    ++*(int FAR *)p;
    return 1;
}
static FARPROC zp;
static int zahl(LPCSTR f)
{
    int n = 0;
    HDC h = GetDC(0);
    EnumFontFamilies(h, f, (FONTENUMPROC)zp, (LPSTR)(int FAR *)&n);
    ReleaseDC(0, h);
    return n;
}
static BOOL kennt(LPCSTR f)                     /* liefert CreateFont sie? */
{
    HDC h = GetDC(0);
    HFONT o, n = CreateFont(-16, 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, f);
    char b[40];
    o = SelectObject(h, n);
    GetTextFace(h, sizeof(b), b);
    DeleteObject(SelectObject(h, o));
    ReleaseDC(0, h);
    return !lstrcmpi(b, f);
}
static void t_fonts(void)
{
    static char fon[100];
    int i;
    OFSTRUCT o;
    lg_group("Schriften");
    lg_dir(fon, "R_TEST.FON");
    if (OpenFile(fon, &o, OF_EXIST) == HFILE_ERROR) {
        lg_note("R_TEST.FON fehlt");
        return;
    }
    lg_num("Vorher", zahl("RTProp"));
    lg_num("Add1", AddFontResource(fon));
    lg_num("Add2", AddFontResource(fon));
    i = zahl("RTProp");
    lg_yes("Da", i > 0);
    lg_yes("Kennt", kennt("RTProp"));
    lg_num("Remove1", RemoveFontResource(fon));
    lg_yes("Remove1.da", zahl("RTProp") > 0);
    lg_yes("Remove1.kennt", kennt("RTProp"));
    lg_num("Remove2", RemoveFontResource(fon));
    lg_yes("Remove2.da", zahl("RTProp") > 0);
    lg_yes("Remove2.kennt", kennt("RTProp"));
    lg_num("Remove3", RemoveFontResource(fon));
    for (i = 0; i < 40; i++) {
        AddFontResource(fon);
        RemoveFontResource(fon);
    }
    lg_num("Wieder", AddFontResource(fon));
    lg_yes("Wieder.kennt", kennt("RTProp"));
    lg_num("Wieder.weg", RemoveFontResource(fon));
    lg_num("Fehlt", AddFontResource("NIXDA.FON"));
    lg_num("Fehlt.weg", RemoveFontResource("NIXDA.FON"));
}
/* zusammengesetzte TrueType-Zeichen mit Massstab, Drehung und Spiegelung
   (R_ZUS.TTF aus tools/mkttf.py): Bild je Zeichen */
static void t_zus(void)
{
    static char dir[100], fot[100], k[40], s[100];
    static BYTE b[1400];
    GLYPHMETRICS gm;
    MAT2 mt;
    HDC dc;
    HFONT f;
    DWORD n;
    WORD i, j;
    lg_group("Zus");
    lg_dir(fot, "R_ZUS.FOT");
    lg_dir(dir, "R_ZUS.TTF");
    lg_yes("Fot", CreateScalableFontResource(0, fot, dir, NULL));
    lg_num("Add", AddFontResource(fot));
    f = CreateFont(-60, 0, 0, 0, 400, 0, 0, 0, 0, OUT_TT_ONLY_PRECIS, 0, 0, 0, "RTZus");
    dc = CreateCompatibleDC(NULL);
    f = SelectObject(dc, f);
    GetTextFace(dc, sizeof(s), s);
    lg_str("Name", s);
    _mset(&mt, 0, sizeof(mt));
    mt.eM11.value = mt.eM22.value = 1;
    for (i = 'A'; i <= 'G'; i++) {
        n = GetGlyphOutline(dc, i, GGO_BITMAP, &gm, 0, 0, &mt);
        wsprintf(s, "%ld,%u,%u,%d,%d,%d", n, gm.gmBlackBoxX, gm.gmBlackBoxY,
                 gm.gmptGlyphOrigin.x, gm.gmptGlyphOrigin.y, gm.gmCellIncX);
        wsprintf(k, "%c", i);
        lg_raw(k, s);
        if ((long)n <= 0 || n > sizeof(b))
            continue;
        GetGlyphOutline(dc, i, GGO_BITMAP, &gm, n, b, &mt);
        for (j = 0; j < (WORD)n; j += 48) {
            wsprintf(k, "%c.%d", i, j / 48);
            lg_bytes(k, b + j, (int)n - j > 48 ? 48 : (int)n - j);
        }
    }
    DeleteObject(SelectObject(dc, f));
    DeleteDC(dc);
    lg_num("Remove", RemoveFontResource(fot));
    dos(0x4100, 0, 0, fot, 0);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmdl, int show)
{
    WNDCLASS wc;
    (void)prev; (void)show;
    inst = hi;
    SetErrorMode(0x8001);
    lg_open(hi, "R_PR2");
    _mset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = WProc;
    wc.hInstance = hi;
    wc.lpszClassName = "RPR2";
    RegisterClass(&wc);
    mw = CreateWindow("RPR2", "R_PR2", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 200, 0, 0, hi, NULL);
    hook = MakeProcInstance((FARPROC)Hook, hi);
    zp = MakeProcInstance((FARPROC)Zaehl, hi);
    tim = SetTimer(NULL, 0, 110, (TIMERPROC)MakeProcInstance((FARPROC)Tick, hi));
    dos(0x0E00, 0, 0, NULL, 2);
    dos(0x3900, 0, 0, "C:\\RPR2", 0);
    dos(0x3900, 0, 0, "C:\\RPR2\\SUB", 0);
    dos(0x3B00, 0, 0, "C:\\RPR2", 0);
    dat_neu("A.TXT"); dat_neu("B.TXT"); dat_neu("RO.TXT"); dat_neu("X.DOC"); dat_neu("SUB\\C.TXT"); dat_neu("SUB\\D.DOC");
    dos(0x4301, 0, 1, "RO.TXT", 0);
    t_ofn();
    t_such();
    t_farbe();
    t_schrift();
    t_dlgdruck();
    t_auftrag();
    t_fonts();
    t_zus();
    KillTimer(NULL, tim);
    dos(0x0E00, 0, 0, NULL, 2);
    dos(0x3B00, 0, 0, "C:\\RPR2", 0);
    dos(0x4301, 0, 0, "RO.TXT", 0);
    dos(0x4100, 0, 0, "A.TXT", 0); dos(0x4100, 0, 0, "B.TXT", 0); dos(0x4100, 0, 0, "RO.TXT", 0);
    dos(0x4100, 0, 0, "X.DOC", 0); dos(0x4100, 0, 0, "SUB\\C.TXT", 0); dos(0x4100, 0, 0, "SUB\\D.DOC", 0);
    dos(0x3B00, 0, 0, "C:\\", 0);
    dos(0x3A00, 0, 0, "C:\\RPR2\\SUB", 0);
    dos(0x3A00, 0, 0, "C:\\RPR2", 0);
    lg_note("Ende");
    lg_close();
    if (cmdl[0] == '/' && (cmdl[1] == 'X' || cmdl[1] == 'x'))
        ExitWindows(0, 0);
    return 0;
}
