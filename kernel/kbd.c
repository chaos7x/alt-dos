/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - Tastaturtreiber (IRQ 1)
 *
 * Der Tastaturcontroller liefert Scancodes (Satz 1). Hier werden daraus
 * Zeichen in Codepage 437. Zwei Tastenkombinationen behandelt der Kernel
 * selbst: Alt+Esc wechselt die Sitzung, Strg+C bricht das Programm im
 * Vordergrund ab, Strg+Alt+Entf startet den Rechner neu - direkt hier im
 * Interrupt, damit es auch bei einem haengenden Programm wirkt.
 *
 * Die deutsche Belegung ist fest eingebaut, andere laedt KEYB.EXE aus
 * .KBL-Dateien (KbdSetLayout). Version 1 (CP437, drei Ebenen) und 2
 * (Unicode, vier Ebenen mit Umschalt+AltGr): der Kernel haelt die Belegung
 * als Unicode-Vorlage und leitet daraus die Zeichen der aktiven Codepage
 * ab (kbd_derive, auch nach CHCP). Beides liegt in einem Kernelsegment.
 */
#include "kern.h"
#include "../include/fapi_abi.h"

volatile unsigned char kbd_switch_req, kbd_break_req, kbd_tm_req;

#define NBUF KBD_NBUF
/* Tastenring; global fuer vio_tm_key (vio.c, KTEXT4: Strg+Umschalt+Esc
   an die Oberflaeche) - Zugriff nur bei IF aus */
unsigned short kbd_buf[NBUF];
unsigned char  kbd_bufsh[NBUF];        /* Umschalttasten beim Druecken     */
unsigned char kbd_lsh;                 /* ... der zuletzt geholten Taste   */
unsigned char  kbd_head, kbd_tail;
#define buf   kbd_buf
#define bufsh kbd_bufsh
#define head  kbd_head
#define tail  kbd_tail
static unsigned char  shift, ctrl, alt, altgr, caps, e0, alt_only;
static unsigned char  num, e1;          /* NumLock, Rest einer E1-Folge (Pause) */
static unsigned char  scroll;           /* Rollen (nur LED und Abfrage)  */

/* Befehle an die Tastatur mit einem Datenbyte: ED (LEDs, Bit 0 Rollen,
   1 Num, 2 Feststell) und F3 (Wiederholrate und Verzoegerung, MODE CON
   RATE=/DELAY=). Ablauf je Befehl: Befehl, Antwort FA, Wert, FA. Die
   Antworten kommen ueber IRQ 1 und werden hier abgefangen; FE heisst
   nochmal senden. Bleibt die Antwort aus (Tastatur ohne LEDs), gilt der
   Auftrag nach einer halben Sekunde als erledigt. Wartende Auftraege
   stehen in k_pend (1 LEDs, 2 Rate) und gehen danach der Reihe nach. */
extern volatile unsigned long ticks;
static unsigned char  led_st, led_try, k_cmd, k_pend;
static unsigned char  k_rate = 0x2B;    /* nach Reset: 10,9/s, 500 ms  */
static unsigned long  led_t;

static void kwr(unsigned char b)
{
    unsigned i;
    for (i = 0; i < 0x8000u && (inb(0x64) & 2); i++)
        ;
    outb(0x60, b);
}

static unsigned char led_val(void)
{
    return (unsigned char)((scroll ? 1 : 0) | (num ? 2 : 0) | (caps ? 4 : 0));
}

static unsigned char k_val(void)
{
    return k_cmd == 0xF3 ? k_rate : led_val();
}

/* naechsten wartenden Auftrag schicken (Bit 0 von what = LEDs, 1 = Rate) */
static void k_send(unsigned char what)
{
    k_pend |= what;
    if (led_st && ticks - led_t < 50)
        return;                     /* laeuft noch: danach              */
    led_st = 0;
    if (!k_pend)
        return;
    k_cmd = (k_pend & 1) ? 0xED : 0xF3;
    k_pend &= (unsigned char)(k_cmd == 0xED ? ~1 : ~2);
    led_st = 1;
    led_try = 0;
    led_t = ticks;
    kwr(k_cmd);
}

static void led_go(void)
{
    k_send(1);
}

/* Antwort der Tastatur auf einen Auftrag? -> 1 = verbraucht */
static int led_ack(unsigned sc)
{
    if (!led_st || (sc != 0xFA && sc != 0xFE))
        return 0;
    led_t = ticks;
    if (sc == 0xFE) {               /* nochmal senden                   */
        if (++led_try > 3) {
            led_st = 0;
            k_send(0);
        } else
            kwr(led_st == 1 ? k_cmd : k_val());
        return 1;
    }
    if (led_st == 1) {
        led_st = 2;
        led_try = 0;
        kwr(k_val());
    } else {
        led_st = 0;
        k_send(0);
    }
    return 1;
}

/* Wiederholrate/Verzoegerung (Byte fuer F3: Bit 0-4 Rate, 31 = 2/s,
   0 = 30/s; Bit 5-6 Verzoegerung 250/500/750/1000 ms); v = FFFFh nur
   abfragen -> bisheriger Wert */
unsigned kbd_rate(unsigned v)
{
    unsigned f, old = k_rate;
    if (v != 0xFFFFu) {
        f = irq_off();
        k_rate = (unsigned char)(v & 0x7F);
        k_send(2);
        irq_restore(f);
    }
    return old;
}

/* Belegung: Kopf "KBL" 01h, Kennung, dann je 90 Zeichen ohne Umschalt,
   mit Umschalt und mit AltGr (Format siehe tools/mkkbl.py) */
#include "../build/kbd_gr.h"
#define KBL_N     0x5A
#define KB_HDR    8                     /* "KBL" Version, Kennung      */
#define KB_UNI    (KB_HDR + 4 * KBL_N)  /* Vorlage: 4 Ebenen in Unicode */
#define KB_SZ     (KB_UNI + 8 * KBL_N)
unsigned kbd_sel;                       /* Kernelsegment der Belegung  */

unsigned kf_save(void);
#pragma aux kf_save = "pushf" "pop ax" "cli" __value [__ax];
void kf_rest(unsigned f);
#pragma aux kf_rest = "push ax" "popf" __parm [__ax];

/* DH_KBDEVENT (6.7): Scancode einer Tastatur, die nicht am Controller
   haengt (USB-HID) - wie IRQ 1, auch aus dem Nachlauf (IF = 1) gerufen.
   -> LEDs | Wiederholrate << 8, damit der Treiber seine LEDs nachzieht
   und selbst wiederholt (USB-Tastaturen wiederholen nicht) */
void kbd_irq(unsigned sc);

unsigned kbd_event(unsigned sc)
{
    unsigned f;
    if (sc) {
        f = kf_save();
        if (sc >> 8)
            kbd_irq(sc >> 8);
        kbd_irq(sc & 0xFF);
        kf_rest(f);
    }
    return led_val() | (k_rate << 8);
}
#define KB        ((unsigned char __far *)MK_FP(kbd_sel, 0))
#define KBU       ((unsigned short __far *)MK_FP(kbd_sel, KB_UNI))
#define NORM(sc)  KB[KB_HDR + (sc)]
#define SHFT(sc)  KB[KB_HDR + KBL_N + (sc)]
#define ALTG(sc)  KB[KB_HDR + 2 * KBL_N + (sc)]
#define SALT(sc)  KB[KB_HDR + 3 * KBL_N + (sc)]

static void put(unsigned short k)
{
    unsigned char n = (unsigned char)((head + 1) % NBUF);
    if (n != tail) {                /* voll: Taste verwerfen            */
        buf[head] = k;
        bufsh[head] = (unsigned char)((shift ? KBDSHIFT_SHIFT : 0) |
                      (ctrl ? KBDSHIFT_CTRL : 0) | (alt ? KBDSHIFT_ALT : 0) |
                      (altgr ? KBDSHIFT_ALTGR : 0));
        head = n;
    }
}

/* Strg+Alt+Entf: GUI im Vordergrund zeigt ihren Dialog (vio_gui_key),
   sonst geordneter Neustart */
static void cad(void)
{
    if (!vio_gui_key(KEY_CTRLALTDEL))
        reboot_request();
}

/* Zeichen der aktiven Codepage aus der Vorlage; -> Anzahl Zeichen, die
   es dort nicht gibt (Taste liefert dann nur den Scancode) */
int kbd_derive(void)
{
    unsigned i, u, c;
    int miss = 0;
    if (!kbd_sel)
        return 0;
    for (i = 0; i < 4 * KBL_N; i++) {
        u = KBU[i];
        c = u < 0x80 ? u : cp_from_uni(u);
        if (!c && (u == 0xA7 || u == 0xB6))
            c = u == 0xA7 ? 0x15 : 0x14;    /* § und ¶ wie CP437 (unter 20h) */
        if (u && !c)
            miss++;
        KB[KB_HDR + i] = (unsigned char)c;
    }
    return miss;
}

/* neue Belegung aus sel:off, sel 0 = eingebaute; -> fehlende Zeichen
   (0 = alle da), -1 = keine Belegung */
int kbd_set_layout(unsigned sel, unsigned off)
{
    const unsigned char __far *p;
    unsigned i;

    if (sel == 0) {
        sel = KDATA;
        off = (unsigned)kbl_gr;
    }
    p = MK_FP(sel, off);
    if (p[0] != 'K' || p[1] != 'B' || p[2] != 'L' || (p[3] != 1 && p[3] != 2) ||
        (!kbd_sel && !(kbd_sel = kseg_alloc(KB_SZ))))
        return -1;
    for (i = 0; i < KB_HDR; i++)
        KB[i] = p[i];
    if (p[3] == 1)                      /* CP437, ohne Umschalt+AltGr  */
        for (i = 0; i < 4 * KBL_N; i++)
            KBU[i] = i < 3 * KBL_N ? cp437_uni(p[KB_HDR + i]) : 0;
    else
        for (i = 0; i < 4 * KBL_N; i++)
            KBU[i] = p[KB_HDR + 2 * i] | ((unsigned)p[KB_HDR + 2 * i + 1] << 8);
    return kbd_derive();
}

/* Grossbuchstabe zu einem Kleinbuchstaben (Feststelltaste) in Unicode:
   lateinisch, Latin-1, Latin Extended-A, griechisch, kyrillisch */
static unsigned up_uni(unsigned u)
{
    if ((u >= 'a' && u <= 'z') || (u >= 0xE0 && u <= 0xFE && u != 0xF7) ||
        (u >= 0x3B1 && u <= 0x3C9 && u != 0x3C2) || (u >= 0x430 && u <= 0x44F))
        return u - 32;
    if (u >= 0x450 && u <= 0x45F)
        return u - 80;
    if ((((u >= 0x101 && u <= 0x137) || (u >= 0x14B && u <= 0x177)) && (u & 1) &&
         u != 0x131) ||
        (((u >= 0x13A && u <= 0x148) || (u >= 0x17A && u <= 0x17E)) && !(u & 1)))
        return u - 1;                   /* Latin Extended-A: Paare      */
    return 0;
}

/* Dezimalzeichen des Ziffernblocks wie KEYB von MS-DOS: Komma bei den
   Belegungen mit Dezimalkomma, sonst Punkt */
static unsigned char kp_dec(void)
{
    static const char cm[] = "GRSPDKNOSVPL";
    unsigned i;
    if (kbd_sel)
        for (i = 0; i < sizeof cm - 1; i += 2)
            if (KB[4] == cm[i] && KB[5] == cm[i + 1])
                return ',';
    return '.';
}

/* Taste der Oberflaeche, waehrend ein Fenster (CONHOST) die Tasten hat:
   Strg+Esc, Alt+Tab, Alt+Leertaste, Druck, Alt+Druck - wie im Fenster
   einer DOS-Anwendung unter Windows 3.x. Im Vollbild gehoeren sie dem
   Programm. */
static int prt_key(unsigned code)       /* E0 37 bzw. mit Alt 54        */
{
    return (e0 && code == 0x37) || (alt && code == 0x54);
}
static int gui_key(unsigned code)
{
    return vio_fg() != vio_front() && (prt_key(code) ||
           ((ctrl && !alt && code == 0x01) || (alt && !ctrl && (code == 0x0F || code == 0x39))));
}

void kbd_irq(unsigned sc)
{
    unsigned char rel = (unsigned char)(sc & 0x80), c, base;
    unsigned code = sc & 0x7F;

    if (led_ack(sc))                /* Antwort auf ED: nicht an die Box */
        return;
    if (!(alt && code == 0x01) &&   /* Alt+Esc (Sitzungswechsel) und     */
        !(alt && code == 0x1C && vio_winkey()) &&   /* Alt+Eingabe (Fenster) */
        !(ctrl && shift && code == 0x01) && !gui_key(code))   /* Strg+Umschalt+Esc (Task- */
        k3_key(sc);                /* manager) gehoeren dem Kernel, sonst
                                       DOS-Box: Port 60h */
    if (sc == 0xE0) {
        e0 = 1;
        return;
    }
    if (sc == 0xE1) {               /* Pause: E1 1D 45 (E1 9D C5) - die  */
        e1 = 2;                     /* beiden Folgebytes sind nicht Strg */
        return;                     /* und nicht NumLock                 */
    }
    if (e1) {
        e1--;
        return;
    }
    if (!rel && code != 0x38)
        alt_only = 0;               /* Alt nicht mehr allein gedrueckt  */
    if (prt_key(code)) {
        e0 = 0;
        if (!rel)
            vio_prt_key(alt ? KEY_ALTPRTSC : KEY_PRTSC);
        return;
    }
    if (e0) {                       /* erweiterte Tasten                */
        e0 = 0;
        if (code == 0x38) altgr = !rel;
        else if (code == 0x1D) ctrl = !rel;
        else if (code == 0x1C && !rel) put(13 | (0x1C << 8));
        else if (code == 0x35 && !rel && !alt) put('/' | (0x35 << 8));  /* / */
        else if (code == 0x53 && !rel && ctrl && (alt || altgr))
            cad();                          /* Strg+Alt+Entf (Entf-Taste)       */
        else if (code == 0x4F && !rel && ctrl && (alt || altgr) && k3_fgbox())
            kbd_break_req = 1;              /* Strg+Alt+Ende: DOS-Box beenden   */
        else if (code == 0x46 && !rel && ctrl)
            vio_prt_key(KEY_BREAK);         /* Strg+Untbr                      */
        else if (!rel && code >= 0x47 && code <= 0x53)
            put(0xE0 | (code << 8));        /* graue Pfeile, Bild, Pos1, Ende,
                                               Einfg, Entf: wie das AT-BIOS  */
        return;
    }

    switch (code) {
    case 0x2A: case 0x36: shift = !rel; return;
    case 0x1D: ctrl = !rel; return;
    case 0x38:
        if (!rel && !alt)
            alt_only = 1;
        else if (rel && alt_only) {
            alt_only = 0;
            put(KEY_ALT);           /* Alt allein: Menue (EDIT)         */
        }
        alt = !rel;
        return;
    case 0x3A: if (!rel) { caps = !caps; led_go(); } return;
    case 0x45: if (!rel) { num = !num; led_go(); } return;
    case 0x46: if (!rel && !ctrl) { scroll = !scroll; led_go(); } return;
    }
    if (rel)
        return;

    if (ctrl && (alt || altgr) && code == 0x53)
        cad();                              /* Strg+Alt+Entf (Ziffernblock)     */
    if (ctrl && shift && !alt && !altgr && code == 0x01) {  /* Strg+Umschalt+ */
        if (!vio_gui_key(KEY_TASKMGR))  /* Esc: Taskmanager (wie NT; */
            kbd_tm_req = 1;         /* GUI im Vordergrund: ihr eigener)  */
        return;
    }
    if (gui_key(code))
        vio_unwin();                /* danach wie gewohnt in den Puffer */
    if (alt && code == 0x01) {      /* Alt+Esc                          */
        kbd_switch_req = 1;
        return;
    }
    if (alt && code == 0x1C && vio_winkey()) {  /* Alt+Eingabe: Sitzung   */
        kbd_switch_req = 2;         /* im Fenster <-> Vollbild (6.6)    */
        return;
    }
    if (ctrl && alt && code == 0x4F && k3_fgbox()) {  /* Strg+Alt+Ende:  */
        kbd_break_req = 1;          /* haengende DOS-Box abschiessen    */
        return;
    }
    if (ctrl && code == 0x2E && !k3_fgbox() && !ctrlc_key(vio_fg())) { /* Strg+C (Box: */
        kbd_break_req = 1;          /* mit DOS gehoert es dem DOS)      */
        return;
    }

    if (code >= 0x47 && code <= 0x53 && !alt && !altgr && !ctrl) {
        c = 0;                      /* Ziffernblock wie das BIOS: mit   */
        if (code == 0x4A)           /* NumLock (oder Umschalt ohne)     */
            c = '-';                /* Ziffern, sonst Pfeile & Co.      */
        else if (code == 0x4E)
            c = '+';
        else if (num != (shift != 0))
            c = (unsigned char)(code == 0x53 ? kp_dec() :
                                "789-456+1230"[code - 0x47]);
        put(c | (code << 8));
        return;
    }
    if (!kbd_sel || code >= KBL_N || (alt && !altgr)) {
        c = 0;                      /* Alt+Taste: nur Scancode (BIOS)   */
    } else if (altgr) {                 /* Umschalt+AltGr: 4. Ebene,   */
        c = (shift != (caps && up_uni(KBU[2 * KBL_N + code]) != 0)) ?
            SALT(code) : 0;                 /* Feststelltaste wie Umschalt */
        if (!c)
            c = ALTG(code);
    } else {
        base = NORM(code);
        c = shift ? SHFT(code) : base;
        if (caps && up_uni(KBU[code]))      /* Buchstabe: Feststelltaste */
            c = shift ? base : SHFT(code);
        if (ctrl && base >= 'a' && base <= 'z')
            c = (unsigned char)(base - 'a' + 1);
    }
    if (c)
        put(c | (code << 8));
    else if (code && code < 0x59)
        put(code << 8);             /* F-Tasten u. ae.: Zeichen 0, Scancode */
}

int kbd_get(void)
{
    unsigned f;
    int k = vio_paste(1);           /* Einfuegen mit der Maus zuerst    */
    if (k >= 0)
        return k;
    f = irq_off();
    if (head != tail) {
        k = buf[tail];
        kbd_lsh = bufsh[tail];
        tail = (unsigned char)((tail + 1) % NBUF);
    }
    irq_restore(f);
    return k;
}

unsigned kbd_shift(void)
{
    return (shift ? KBDSHIFT_SHIFT : 0) | (ctrl ? KBDSHIFT_CTRL : 0) |
           (alt ? KBDSHIFT_ALT : 0) | (altgr ? KBDSHIFT_ALTGR : 0) |
           (num ? KBDSHIFT_NUM : 0) | (caps ? KBDSHIFT_CAPS : 0) |
           (scroll ? KBDSHIFT_SCROLL : 0);
}

int kbd_peek(void)
{
    unsigned f;
    int k = vio_paste(0);
    if (k >= 0)
        return k;
    f = irq_off();
    k = head != tail ? buf[tail] : -1;
    irq_restore(f);
    return k;
}

void kbd_flush(void)
{
    unsigned f = irq_off();
    head = tail = 0;
    irq_restore(f);
}

void kbd_init(void)
{
    unsigned i;
    /* Reste im Ausgabepuffer des Controllers abholen (nur lesen) */
    for (i = 0; i < 16 && (inb(0x64) & 1); i++)
        inb(0x60);
    num = (bios_kbf >> 5) & 1;      /* Sperrtasten wie beim Start (BIOS, */
    caps = (bios_kbf >> 6) & 1;     /* die LEDs stehen schon so)         */
    scroll = (bios_kbf >> 4) & 1;
    kbd_set_layout(0, 0);           /* eingebaut: deutsch               */
    kbd_flush();
}
