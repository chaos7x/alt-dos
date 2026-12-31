; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 5.0 - Kernel-Einstieg und Low-Level-Routinen (80286)
;
; Der Kernel besteht aus zwei Segmenten wie ein Small-Modell-Programm:
; Code (CGROUP) ab linear 10000h, dahinter auf den naechsten Paragraphen
; ausgerichtet die Daten (DGROUP: CONST, _DATA, BSS mit Kernel-Stack).
; Beide duerfen je 64 KB gross werden. Im Real Mode ist CS=1000h und
; DS=SS=_kdata_seg, im Protected Mode zeigen KCODE und KDATA dorthin.
;
; Aufrufkonvention zu C: Watcom-Registerkonvention (AX, DX, BX, CX),
; aufgerufene Routinen erhalten alle Register ausser AX (bzw. DX:AX).

%include "atver.inc"             ; ATDOS_VER, ATDOS_OEM (aus VERSION)
cpu 386

KCODE   equ 0x08
KDATA   equ 0x10
VWIN    equ 0x3D0                       ; = VWIN_IDX * 8 (kern.h)
KCODE2  equ 0x3C8                       ; zweites Codesegment (kern.h)
KCODE3  equ 0x3D8                       ; drittes Codesegment (v86.c, redir.c)
KCODE4  equ 0x400                       ; viertes Codesegment (loop.c u. a.)
KCODE5  equ 0x428                       ; fuenftes Codesegment (IPC, NE-Lader)
KCODEI  equ 0x408                       ; Startcode (ITEXT, nach dem Start frei)
KPROCFS equ 0x440                       ; PROCFS.BIN (procfs.c, nur mit PROCFS=)
KSTKPT  equ 0x418                       ; Eintrag des Stapelfensters (kern.h)

segment _TEXT  public class=CODE align=1 use16
segment _TEXTEND public class=CODE align=1 use16
; zweites Codesegment (KCODE2): selten gebrauchte Kernelteile, mit
; wcc -nt=KTEXT2 uebersetzt; Einspruenge __far, build.sh traegt die
; Selektoren der Fernaufrufe fest ein (Kernel liegt immer bei 10000h)
segment KTEXT2 public class=CODE align=16 use16
segment KTEXT2END public class=CODE align=1 use16
; drittes Codesegment (KCODE3): DOS-Boxen (v86.c, redir.c), wcc -nt=KTEXT3
segment KTEXT3 public class=CODE align=16 use16
segment KTEXT3END public class=CODE align=1 use16
; sechstes Codesegment (KCODE6): uebriger Code der DOS-Box (DEM, Redirector,
; Box-Start, Module), wcc -nt=KTEXT6 (build.sh K6MODS); direkt hinter KTEXT3,
; weil boxcode.c beide zusammen abgibt und holt
segment KTEXT6 public class=CODE align=16 use16
segment KTEXT6END public class=CODE align=1 use16
; PROCFS (KPROCFS; procfs.c, wcc -nt=PTEXT): eigene Datei PROCFS.BIN, die nur
; mit SET PROCFS= geladen wird (cfgboot.c procfs_boot); liegt zwischen dem
; Box-Code und KTEXT4, damit build.sh beides in einem Stueck herausschneidet
segment PTEXT public class=CODE align=16 use16
segment PTEXTEND public class=CODE align=1 use16
; viertes Codesegment (KCODE4): wcc -nt=KTEXT4 (build.sh K4MODS)
segment KTEXT4 public class=CODE align=16 use16
segment KTEXT4END public class=CODE align=1 use16
; fuenftes Codesegment (KCODE5): wcc -nt=KTEXT5 (build.sh K5MODS)
segment KTEXT5 public class=CODE align=16 use16
segment KTEXT5END public class=CODE align=1 use16
; Startcode (KCODEI, docs/INIT-SEGMENT.md): Funktionen, die nur beim Start
; laufen (#pragma code_seg("ITEXT", "CODE")); kinit_done gibt die ganzen
; Seiten danach frei und macht den Deskriptor ungueltig
segment ITEXT public class=CODE align=16 use16
segment ITEXTEND public class=CODE align=1 use16
; Texte des Startcodes (KIDATA): __based(__segname("IDATA")) gibt Klasse
; FAR_DATA, build.sh ordnet sie zwischen Code und DGROUP ein
segment IDATA public class=FAR_DATA align=16 use16
segment IDATAEND public class=FAR_DATA align=1 use16
segment _DSTART public class=DATA align=16 use16
segment CONST  public class=DATA align=2 use16
segment CONST2 public class=DATA align=2 use16
segment _DATA  public class=DATA align=2 use16
segment _BSS   public class=BSS  align=2 use16
segment _BSSEND public class=BSS align=2 use16
group CGROUP _TEXT _TEXTEND
group CGROUP2 KTEXT2 KTEXT2END
group CGROUP3 KTEXT3 KTEXT3END
group CGROUP6 KTEXT6 KTEXT6END
group CGROUP4 KTEXT4 KTEXT4END
group CGROUP5 KTEXT5 KTEXT5END
group CGROUPP PTEXT PTEXTEND
group CGROUPI ITEXT ITEXTEND
group CGROUPD IDATA IDATAEND
group DGROUP _DSTART CONST CONST2 _DATA _BSS _BSSEND

extern preload_, reboot_
extern _reboot_count
extern gdt_build_, kmain_, fapi_dispatch_, fault_, kbd_irq_, devhlp_dispatch_
extern fdc_isr_, preempt_
extern fpu_nm_
extern fpu_emu_
extern _gdtr, _idtr
extern nmi_hit_, panic_
extern v86_exc_, k3_tick_, _fault_vm, k3_trap_, swap_pf_
extern _kpit_div, _kpit_acc
extern _prof_sel, _prof_i, _kst_sel, pf_load_

; ---------------------------------------------------------------------------
segment _TEXT

..start:
global _start
_start:
        ; Real Mode, vom Bootsektor bei 1000:0000 angesprungen. AT-DOS 6.0
        ; braucht einen 386: pruefen mit 8086-Befehlen, bevor der erste
        ; 386-Befehl kommt (Flags-Bits 12-15: 8086 immer 1, 286 im Real
        ; Mode immer 0, 386 setzbar)
        pushf
        pop     ax
        and     ax, 0x0FFF
        push    ax
        popf
        pushf
        pop     ax
        and     ax, 0xF000
        cmp     ax, 0xF000
        je      .no386
        mov     ax, 0x7000
        push    ax
        popf
        pushf
        pop     ax
        test    ax, 0x7000
        jnz     .is386
.no386: push    cs                      ; nur hier im Real Mode: Text im
        pop     ds                      ; Codesegment lesen
        mov     si, .msg
.nput:  lodsb
        test    al, al
        jz      .nhalt
        mov     ah, 0x0E
        mov     bx, 0x0007
        int     0x10
        jmp     .nput
.nhalt: hlt
        jmp     .nhalt
.msg    db 13, 10, "AT-DOS ", ATDOS_VER, " braucht einen 80386 oder neuer.", 13, 10
          db "Auf dem 80286 l", 0x84, "uft AT-DOS 5.x.", 13, 10, 0
.is386:
        cli
        ; Datensegment: erster Paragraph hinter den Codesegmenten
        mov     ax, code_end
        add     ax, 15
        shr     ax, 4
        mov     bx, code2_end
        add     bx, 15
        shr     bx, 4
        add     ax, bx
        ; CGROUP3, CGROUP6 (DOS-Box) und CGROUPP (PROCFS) schneidet build.sh
        ; aus dem Abbild heraus (BOXCODE.BIN, PROCFS.BIN)
        mov     bx, code4_end
        add     bx, 15
        shr     bx, 4
        add     ax, bx
        mov     bx, code5_end
        add     bx, 15
        shr     bx, 4
        add     ax, bx
        mov     bx, codei_end
        add     bx, 15
        shr     bx, 4
        add     ax, bx
        mov     bx, idata_end
        add     bx, 15
        shr     bx, 4
        add     ax, bx
        mov     bx, cs
        add     ax, bx
        mov     ds, ax
        mov     es, ax
        ; BSS selbst nullen - der Kernel-Stack liegt darin, also vor dem
        ; ersten PUSH. Der Bootsektor hat hier nur Reste geladen.
        mov     di, bss_start
        mov     cx, bss_end
        sub     cx, di
        xor     al, al
        cld
        rep     stosb
        mov     ax, ds
        mov     [_kdata_seg], ax
        mov     ss, ax
        mov     sp, kstack_top
        mov     [_boot_drive], dl

        ; Speicher abfragen, solange das BIOS noch erreichbar ist
        int     0x12                    ; konventionell in KB
        mov     [_mem_conv_kb], ax
        mov     ah, 0x88                ; erweitert ab 1 MB in KB
        int     0x15
        jnc     .ext_ok
        xor     ax, ax
.ext_ok:
        mov     [_mem_ext_kb], ax

        ; Speicherkarte (INT 15h E820h, bis 32 Eintraege zu 20 Byte):
        ; RAM mit Luecken, auch ueber 64 MB. Fehlt sie: E801h.
        push    es
        push    ds
        pop     es
        xor     ebx, ebx
        mov     di, _e820_map
.e820_next:
        mov     eax, 0xE820
        mov     edx, 0x534D4150         ; 'SMAP'
        mov     ecx, 20
        int     0x15
        jc      .e820_end
        cmp     eax, 0x534D4150
        jne     .e820_end
        cmp     cx, 20
        jb      .e820_skip
        add     di, 20
        inc     word [_e820_n]
        cmp     word [_e820_n], 32
        jae     .e820_end
.e820_skip:
        test    ebx, ebx
        jnz     .e820_next
.e820_end:
        pop     es
        cmp     word [_e820_n], 0
        je      .e801
        ; mem_cap: Manche BIOSe (Award 4.51G, ASUS PCI/I-P5SP4 mit 8 MB)
        ; nennen bei E820h und E801h immer 14 MB ab 1 MB, der Kernel
        ; vergaebe Speicher, den es nicht gibt. AH=88h stimmt dort. Meldet
        ; die Karte ueber 16 MB nichts, endet der RAM daher spaetestens, wo
        ; AH=88h es sagt (0 = keine Angabe).
        movzx   ebx, word [_mem_ext_kb]
        test    bx, bx
        jz      .e801_end
        shl     ebx, 10
        add     ebx, 0x100000           ; Ende laut AH=88h
        mov     cx, [_e820_n]
        mov     si, _e820_map
.cap_hi:                                ; RAM ueber 16 MB: Karte gilt
        cmp     word [si+16], 1
        jne     .cap_hn
        mov     eax, [si+8]
        or      eax, [si+12]
        jz      .cap_hn                 ; Laenge 0
        cmp     dword [si+4], 0
        jne     .e801_end
        cmp     dword [si+12], 0
        jne     .e801_end
        mov     eax, [si]
        add     eax, [si+8]
        jc      .e801_end
        cmp     eax, 0x1000000
        ja      .e801_end
.cap_hn:
        add     si, 20
        loop    .cap_hi
        mov     cx, [_e820_n]
        mov     si, _e820_map
.cap_lo:
        cmp     word [si+16], 1
        jne     .cap_ln
        mov     eax, ebx
        sub     eax, [si]               ; hoechste Laenge bis zum Ende
        jnc     .cap_len
        xor     eax, eax
.cap_len:
        cmp     [si+8], eax
        jbe     .cap_ln
        mov     [si+8], eax
.cap_ln:
        add     si, 20
        loop    .cap_lo
        jmp     .e801_end
.e801:
        mov     ax, 0xE801              ; AX/CX: KB 1-16 MB, BX/DX: 64-KB-
        xor     bx, bx                  ; Bloecke ueber 16 MB
        xor     cx, cx
        xor     dx, dx
        int     0x15
        jc      .e801_end
        test    ax, ax
        jnz     .e801_ax
        mov     ax, cx
        mov     bx, dx
.e801_ax:
        ; siehe mem_cap: unter 16 MB gilt die kleinere Angabe
        test    bx, bx
        jnz     .e801_set
        cmp     word [_mem_ext_kb], 0
        je      .e801_set
        cmp     [_mem_ext_kb], ax
        jb      .e801_end
.e801_set:
        mov     [_e801_lo], ax
        mov     [_e801_hi], bx
.e801_end:

        ; Plattenparameter des BIOS fuer IDE.SYS sichern: Anzahl Platten
        ; (0040:0075) und die Tabellen hinter INT 41h/46h (je 16 Byte).
        ; MFM-Controller (WD1003) kennen kein IDENTIFY, die Geometrie gibt
        ; es nur hier. Die Tabellen koennen im RAM liegen, das der Kernel
        ; spaeter vergibt - deshalb jetzt kopieren.
        push    ds
        xor     ax, ax
        mov     ds, ax
        mov     al, [0x475]
        mov     [es:_bios_hdcount], al
        mov     di, _bios_fdpt
        lds     si, [0x41*4]
        mov     cx, 8
        rep     movsw
        xor     ax, ax
        mov     ds, ax
        lds     si, [0x46*4]
        mov     cx, 8
        rep     movsw
        pop     ds

        ; Geometrie der BIOS-Platten 80h-83h (INT 13h/08h) fuer FDISK: die
        ; CHS-Felder der Partitionstabelle muessen zur Uebersetzung des
        ; Controllers passen (Adaptec 64/32, IDE z. B. 16/63), sonst
        ; verwirft MS-DOS logische Laufwerke
        xor     cx, cx
        mov     cl, [_bios_hdcount]
        cmp     cl, 4
        jbe     .gok
        mov     cl, 4
.gok:   xor     bx, bx
.gloop: cmp     bx, cx
        jae     .gdone
        push    bx
        push    cx
        push    es
        mov     dl, bl
        or      dl, 0x80
        mov     ah, 0x08
        xor     di, di
        int     0x13
        pop     es
        jc      .gskip
        mov     si, cx                  ; CX der Antwort
        mov     al, dh                  ; Koepfe - 1
        pop     cx
        pop     bx
        push    bx
        push    cx
        mov     di, bx
        mov     [_bios_geo_h + di], al
        mov     ax, si
        and     al, 0x3F
        mov     [_bios_geo_s + di], al
        mov     ax, si
        xchg    al, ah                  ; AL = Zylinder unten, AH = CL
        shr     ah, 6                   ; Zylinder Bit 8-9
        inc     ax                      ; Anzahl = groesster + 1
        shl     di, 1
        mov     [_bios_geo_c + di], ax
.gskip: pop     cx
        pop     bx
        inc     bx
        jmp     .gloop
.gdone:

        ; VGA und Zeichensaetze fuer 43/50 Zeilen (MODE CON LINES=): Das
        ; BIOS sagt, ob es eine VGA ist (AX=1A00h -> AL=1Ah), und wo die
        ; ROM-Zeichensaetze liegen (AX=1130h: BH=3 8x8 0-127, BH=4 8x8
        ; 128-255, BH=6 8x16). Im Protected Mode gibt es kein BIOS mehr.
        push    bp
        push    es
        mov     ax, 0x1A00
        int     0x10
        cmp     al, 0x1A
        jne     .novga
        cmp     bl, 8                   ; aktive Anzeige: VGA Farbe
        jne     .novga
        mov     byte [_vga_ok], 1
        mov     bh, 3
        mov     di, _vga_font8a
        call    .font
        mov     bh, 4
        mov     di, _vga_font8b
        call    .font
        mov     bh, 6
        mov     di, _vga_font16
        call    .font
        jmp     .novga
.font:
        mov     ax, 0x1130
        push    di
        int     0x10                    ; -> ES:BP
        pop     di
        mov     [di], bp
        mov     [di+2], es
        ret
.novga:
        pop     es
        pop     bp

        ; Fuer MSD (DosSysInfo): Prozessor, Koprozessor, Ausstattungswort,
        ; Anschluesse aus dem BIOS-Datenbereich, BIOS-Datum und Modellbyte.
        ; 286 oder 386: im Real Mode haelt der 286 FLAGS Bit 12-15 auf 0
        ; (nur 286-Befehle; 386/486 unterscheiden ginge nur mit 32 Bit).
        pushf
        pushf
        pop     ax
        or      ax, 0x7000
        push    ax
        popf
        pushf
        pop     ax
        popf
        test    ax, 0x7000
        jz      .c286
        mov     byte [_cpu_386], 1
.c286:
        fninit                          ; 287/387 da? Statuswort 0
        mov     word [_fpu_ok], 0x5A5A
        fnstsw  [_fpu_ok]
        cmp     byte [_fpu_ok], 0
        mov     byte [_fpu_ok], 0
        mov     byte [_fpu_ok + 1], 0
        jne     .nofpu
        mov     byte [_fpu_ok], 1
        ; 287 oder 387-Kern (287XL, 387)? Der 287 rechnet nach FNINIT mit
        ; projektiver Unendlichkeit (+inf = -inf), der 387-Kern immer affin
        fld1
        fldz
        fdivp   st1, st0                ; 1/0 = +inf (Ausnahme maskiert)
        fld     st0
        fchs                            ; -inf
        fcompp
        fstsw   [_fpu_sw]
        fwait
        mov     ah, [_fpu_sw + 1]
        sahf
        je      .fpu287                 ; gleich: projektiv -> 287
        mov     byte [_fpu_ok], 2
.fpu287:
        fninit
.nofpu:
        int     0x11
        mov     [_bios_equip], ax
        push    ds
        mov     ax, 0x0040              ; COM1-4, LPT1-3 (0040:0000-000D)
        mov     ds, ax
        xor     si, si
        mov     di, _bios_ports
        mov     cx, 7
        rep     movsw
        mov     al, [0x17]              ; Umschaltzustand (NumLock beim Start)
        mov     [es:_bios_kbf], al
        in      al, 0xA1                ; PIC-Maske des BIOS (INT-13h-
        mov     ah, al                  ; Rueckfall, biosdisk.c)
        in      al, 0x21
        mov     [es:_bios_pic], ax
.f8:    mov     ah, 1                   ; schon getippt? F8 = schrittweise
        int     0x16
        jz      .f8e
        xor     ah, ah
        int     0x16
        cmp     ah, 0x3F                ; F5 = Notstart
        jne     .f8k
        mov     byte [es:_boot_f5], 1
.f8k:   cmp     ah, 0x42
        jne     .f8
        mov     byte [es:_boot_f8], 1
        jmp     .f8
.f8e:
        mov     ax, 0xF000              ; Datum F000:FFF5, Modell FFFE
        mov     ds, ax
        mov     si, 0xFFF5
        mov     di, _bios_date
        mov     cx, 8
        rep     movsb
        mov     al, [0xFFFE]
        mov     [es:_bios_model], al
        pop     ds

        ; Start von Festplatte: CONFIG.SYS und Treiber per BIOS vorladen,
        ; solange es noch geht (BIOS-Plattenroutinen brauchen Interrupts)
        test    byte [_boot_drive], 0x80
        jz      .nopre
        sti
        call    preload_
.nopre:
        cli

        call    a20_enable
        call    a20_check
        mov     [_a20_ok], al
        call    gdt_build_              ; C: GDT und IDT aufbauen

        lgdt    [_gdtr]
        lidt    [_idtr]
        mov     ax, 1                   ; MSW.PE - ab hier kein Weg zurueck
        lmsw    ax
        jmp     KCODE:pm_entry          ; Prefetch-Queue leeren, CS laden

pm_entry:
        mov     ax, KDATA
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        ; Startstapel fuer kmain: die Seite des Stapelfensters (erste ganze
        ; Seite hinter DGROUP, kernel.c kstk_lin) - 4 KB statt der 1 KB
        ; kstack. Bis zum ersten task_jump ist sie frei und 1:1 abgebildet
        ; (mem_init faengt dahinter an). Der Start von CD (ISO9660.IFS ->
        ; Platte -> ProcBlock -> IRQ) lief ueber kstack hinaus und
        ; ueberschrieb boot_f5 & Co. ("Notstart" in der Statuszeile)
        movzx   ebx, word [_kdata_seg]
        shl     ebx, 4                  ; DGROUP linear
        movzx   eax, word [_kdata_size]
        add     eax, ebx
        add     eax, 4095 + 4096        ; Ende der Fensterseite
        and     eax, ~4095
        sub     eax, ebx                ; als Offset in DS
        cmp     eax, 0x10000
        ja      .ksmall                 ; passt nicht (build.sh prueft das)
        sub     ax, 2                   ; 10000h -> FFFEh
        mov     sp, ax
        jmp     .kgo
.ksmall:
        mov     sp, kstack_top
.kgo:
        call    KCODEI:kmain_           ; Startcode (ITEXT, fern)
        jmp     halt_forever_

; A20 ueber den Tastaturcontroller freischalten (AT-Methode)
a20_enable:
        call    kbc_wait
        mov     al, 0xD1
        out     0x64, al
        call    kbc_wait
        mov     al, 0xDF
        out     0x60, al
        call    kbc_wait
        ret
; AL = 1, wenn A20 offen ist: 0000:0500 und FFFF:0510 liegen dann nicht
; auf derselben Speicherzelle. Der Tastaturcontroller braucht manchmal
; einen Moment, deshalb mehrere Versuche.
a20_check:
        push    ds
        push    es
        push    si
        push    di
        push    cx
        xor     ax, ax
        mov     ds, ax
        dec     ax
        mov     es, ax
        mov     si, 0x0500
        mov     di, 0x0510
        mov     cx, 0x4000
.again:
        mov     al, [si]
        mov     ah, [es:di]
        push    ax
        mov     byte [si], 0x00
        mov     byte [es:di], 0xFF
        mov     al, [si]                ; 0xFF hier = Umlauf, A20 zu
        pop     bx
        mov     [es:di], bh
        mov     [si], bl
        cmp     al, 0xFF
        jne     .open
        loop    .again
        xor     al, al
        jmp     .done
.open:  mov     al, 1
.done:  pop     cx
        pop     di
        pop     si
        pop     es
        pop     ds
        ret

kbc_wait:
        in      al, 0x64
        test    al, 2
        jnz     kbc_wait
        ret

; ---------------------------------------------------------------------------
; FAPI-Call-Gate: Ring 3 -> Ring 0
; Die CPU hat bereits auf den Ring-0-Stack aus dem TSS gewechselt.
; Eingang: AX = Funktion, BX/CX = Argumente, DS = Daten des Aufrufers
global fapi_entry_
; Rahmen (kernel.c FRAME/FRAMEX): oben die 14 Worte DI SI BP SP BX DX CX AX
; ES DS IP CS SP SS, darunter (6.6, Programme sind 386-Code) PUSHAD, FS, GS:
; Kernel-C (-3) benutzt die oberen Registerhaelften und FS/GS, das Programm
; bekommt sie unveraendert zurueck. POPAD stellt die oberen Haelften her,
; das POPA danach die unteren (AX = Ergebnis, Signal-Weiche).
fapi_entry_:
        push    ds
        push    es
        pusha
        pushad
        push    fs
        push    gs
        mov     si, ds                  ; Selektor des Aufrufers merken
        mov     di, KDATA
        mov     ds, di
        mov     es, di
        mov     [_fapi_dx], dx          ; viertes Argument
        mov     dx, si
        call    fapi_dispatch_          ; (fn, usel, a1, a2) -> AX
        mov     bp, sp
        mov     [bp+36+14], ax          ; Rueckgabewert in gesichertes AX
        ; ES/DS/FS/GS des Aufrufers koennen auf ein gerade freigegebenes
        ; Segment zeigen - dann beim Zurueckladen nicht abstuerzen, nullen
        mov     ax, [bp+36+16]
        call    sanitize_sel
        mov     [bp+36+16], ax
        mov     ax, [bp+36+18]
        call    sanitize_sel
        mov     [bp+36+18], ax
        mov     ax, [bp]
        call    sanitize_sel
        mov     [bp], ax
        mov     ax, [bp+2]
        call    sanitize_sel
        mov     [bp+2], ax
        pop     gs
        pop     fs
        popad
        popa
        pop     es
        pop     ds
        retf                            ; zurueck nach Ring 3

sanitize_sel:
        verr    ax
        jz      .ok
        xor     ax, ax
.ok:    ret

; ---------------------------------------------------------------------------
; Ausnahmen 0-16 und Hardware-Interrupts
; Seit 6.0 sind alle Gates 386-Interrupt-Gates (32-Bit-Rahmen, IRETD): nur
; solche Gates fuehren aus dem V86-Modus der DOS-Boxen in den Kernel. Der
; Code bleibt 16 Bit (use16). Rahmen der CPU, von unten nach oben:
;   EIP, CS, EFLAGS (je 4 Byte), bei Ringwechsel ESP, SS, aus V86 zusaetzlich
;   ES, DS, FS, GS (die CPU hat dann DS/ES/FS/GS genullt). Handler, die C
;   rufen, sichern mit PUSHAD: Programme in den Boxen benutzen 32-Bit-
;   Register, und Kernelteile (pragma aux) auch.
%macro EXC 1
exc%1:  push    dword 0
        push    word %1
        jmp     exc_common
%endmacro
%macro EXC_ERR 1
exc%1:  push    word %1                 ; Fehlercode (4 Byte) liegt schon
        jmp     exc_common
%endmacro

EXC 0
EXC 1
EXC 3
EXC 4
EXC 5
EXC 6
EXC_ERR 8
EXC 9
EXC_ERR 10
EXC_ERR 11
EXC_ERR 12
EXC_ERR 13
EXC_ERR 14                              ; #PF, Adresse in CR2
EXC 15
EXC 16

; NMI: Speicher- oder Busfehler (panic.c nmi_hit). Ist die Meldung echt,
; haelt panic() an, bevor falsche Daten auf die Platte kommen; sonst geht
; es weiter, wo es war.
exc2:   pushad
        push    ds
        push    es
        push    fs
        push    gs
        mov     ax, KDATA
        mov     ds, ax
        mov     es, ax
        cld
        call    KCODE4:nmi_hit_         ; -> Meldung oder 0
        test    ax, ax
        jnz     panic_
        pop     gs
        pop     fs
        pop     es
        pop     ds
        popad
        iretd

; #NM (Ausnahme 7): 287-Befehl nach einem Taskwechsel (der 286 setzt bei
; jedem Hardware-Taskwechsel MSW.TS). fpu_nm tauscht den 287-Zustand aus
; und gibt 0 zurueck - dann wird der Befehl wiederholt; sonst (kein 287)
; wie jede andere Ausnahme. 2: ohne 387 mit Emulator (EMU387.SYS) -
; fpu_emu fuehrt den Befehl aus (mit IF = 1, kann ueber Seitenfehler
; schlafen) und gibt 0 zurueck, sonst wie oben.
exc7:   pushad
        push    ds
        push    es
        mov     ax, KDATA
        mov     ds, ax
        mov     es, ax
        clts                            ; der Kernel darf jetzt an den 287
        call    fpu_nm_
        cmp     ax, 2
        je      .emu
.done:  pop     es
        pop     ds
        test    ax, ax
        popad
        jnz     .fault
        iretd
.emu:   push    fs
        push    gs
        cld
        mov     ax, sp                  ; -> struct emu_regs
        sti
        call    KCODE4:fpu_emu_
        cli
        pop     gs
        pop     fs
        jmp     .done
.fault: push    dword 0
        push    word 7
        jmp     exc_common

; Stack: [vec] [err 4] [eip 4] [cs 4] [eflags 4] ...
; Aus einer DOS-Box (EFLAGS.VM): erst der V86-Monitor (v86.c); kann er die
; Ausnahme erledigen (privilegierter Befehl, INT n, Dienst), geht es mit
; IRETD in die Box zurueck. Sonst wie bei Programmen: fault() beendet sie.
exc_common:
        push    bp                      ; BP gehoert noch dem Unterbrochenen
        mov     bp, sp
        test    byte [bp+18], 2         ; EFLAGS Bit 17 = VM
        pop     bp
        jz      .pm
        pushad                          ; Register der Box (fuer den Monitor)
        push    ds
        push    es
        mov     ax, KDATA
        mov     ds, ax
        mov     es, ax
        cld
        mov     ax, sp                  ; -> struct v86_frame
        call    KCODE3:v86_exc_         ; (Rahmen) -> 0 erledigt
        mov     [_fault_vm], al
        cmp     al, 2                   ; 2: weiter im Protected Mode (DPMI)
        je      .topm
        pop     es
        pop     ds                      ; DS ist jetzt 0 (aus V86): ueber SS
        popad
        cmp     byte [ss:_fault_vm], 0
        jne     .kf
        add     sp, 6                   ; Vektor + Fehlercode
        iretd
.topm:  mov     byte [_fault_vm], 0     ; DPMI: aus V86 in den Protected Mode
        pop     es                      ; der Box - die Segmentregister
        pop     ds                      ; stehen in den V86-Feldern des
        mov     bp, sp                  ; Rahmens (Selektoren), IRETD
        mov     ax, [bp+58]             ; nimmt dann nur EIP/CS/EFLAGS/
        mov     es, ax                  ; ESP/SS (VM = 0, Ring 3)
        mov     ax, [bp+66]
        mov     fs, ax
        mov     ax, [bp+70]
        mov     gs, ax
        mov     ax, [bp+62]
        mov     ds, ax
        popad
        add     sp, 6
        iretd
.pm:    push    bp                      ; aus Ring 3 (kein VM): DPMI-Programm
        mov     bp, sp                  ; einer Box? (CS-RPL im Rahmen)
        test    byte [bp+12], 3
        pop     bp
        jz      .k0
        pushad
        push    ds
        push    es
        push    fs
        push    gs
        mov     ax, KDATA
        mov     ds, ax
        mov     es, ax
        cld
        mov     bp, sp                  ; #NP auf verworfenen Code (Task-
        cmp     word [bp+40], 11        ; wechsel in ein Programm, dessen
        je      .dnp                    ; Code weg ist) oder #NP/#SS auf ein
        cmp     word [bp+40], 12        ; ausgelagertes Datensegment?
        jne     .dpm
.dnp:   call    kx_call
        or      al, al
        mov     al, 0
        jnz     .dpok
.dpm:   mov     ax, sp
        add     ax, 4                   ; -> struct v86_frame (ab ES)
        call    k3_trap_                ; 0 weiter, 1 Fehler, 2 nach V86
                                        ; (boxcode.c -> v86.c dpmi_trap)
.dpok:
        cmp     al, 1
        je      .r3f
        cmp     al, 2
        je      .tov86
.ps0:   pop     gs                      ; #GP hier: .k1 setzt 0 ein
        pop     fs
        pop     es
.ps1:   pop     ds
        popad
        add     sp, 6
        iretd
.tov86: add     sp, 8                   ; V86 laedt die Segmente aus dem Rahmen
        popad                           ; (esp0 der Boxen liegt 16 Byte tiefer,
        add     sp, 6                   ; die vier Felder passen darueber)
        iretd
.r3f:   pop     gs
        pop     fs
        pop     es
        pop     ds
        popad
.k0:    push    bp
        mov     bp, sp
        cmp     word [bp+2], 1          ; Einzelschritt eines Debuggers lief
        jne     .k1                     ; durch ein Call Gate herein: hier
        and     word [bp+16], ~100h     ; nicht weiter schrittweise
        pop     bp
        add     sp, 6
        iretd
.k1:    cmp     word [bp+2], 13         ; Ruecksprung ins DPMI-Programm mit
        jne     .k2                     ; einem Selektor, den es freigegeben
        cmp     word [bp+12], KCODE     ; oder unladbar gemacht hat (CodeView
        jne     .k2                     ; 4: INT 21h 2Fh nennt den alten DTA):
        cmp     word [bp+8], .ps0       ; das Register wird 0 statt Panik
        jb      .k2
        cmp     word [bp+8], .ps1
        ja      .k2
        mov     word [bp+20], 0         ; Wort, das POP gerade laden wollte
        pop     bp
        add     sp, 6
        iretd
.k2:                                    ; Ring 0: Seitenfehler auf eine
                                        ; ausgelagerte Seite einer Box
        cmp     word [bp+2], 14         ; (Kernel greift fuer sie ueber
        je      .kx                     ; VWIN/RWIN zu) oder #NP auf
        cmp     word [bp+2], 11         ; verworfenen Programmcode (IRET/
        je      .kx                     ; RETF zurueck ins Programm) oder
        cmp     word [bp+2], 12         ; #NP/#SS auf ein ausgelagertes
        pop     bp                      ; Datensegment? Dann holen und den
        jne     .kf                     ; Befehl wiederholen
        push    bp
.kx:    pop     bp
        pushad
        push    ds
        push    es
        push    fs
        push    gs
        mov     ax, KDATA
        mov     ds, ax
        mov     es, ax
        cld
        call    kx_call                 ; -> AL = 1 erledigt
        mov     [swap_rc], al
        pop     gs
        pop     fs
        pop     es
        pop     ds
        popad
        cmp     byte [ss:swap_rc], 0
        je      .kf
        add     sp, 6                   ; Vektor + Fehlercode
        iretd
.kf:    mov     bp, sp
        mov     ax, KDATA
        mov     ds, ax
        mov     es, ax
        mov     ax, [bp+0]              ; Vektor
        mov     dx, [bp+2]              ; Fehlercode
        mov     bx, [bp+10]             ; CS
        mov     cx, [bp+6]              ; IP
        call    fault_                  ; kehrt nicht zurueck
        jmp     halt_forever_

; Seitenfehler/#NP im Kernel bzw. #NP aus Ring 3: Stapel ab SP+2 wie
; in exc_common (gs fs es ds, PUSHAD, Vektor, Fehlercode) -> AL
kx_call:
        push    bp
        mov     bp, sp
        cmp     word [bp+4+40], 11
        je      .np
        cmp     word [bp+4+40], 12
        jne     .pf
.np:
        xor     al, al                  ; #NP/#SS: seit 6.6 gibt es keine
        pop     bp                      ; ausgelagerten Segmente mehr
        ret
.pf:    call    KCODE2:swap_pf_
        pop     bp
        ret

; IRQ 0: Systemtakt, 100 Hz
irq0:
        push    ax
        push    ds
        mov     ax, KDATA
        mov     ds, ax
        inc     word [_irq0_n]          ; jeder echte Takt (v86.c t8_ok)
        mov     ax, [_kpit_div]         ; PIT umgestellt (DOS-Box vorn mit
        or      ax, ax                  ; eigenem Takt, v86.c): je 11932
        jz      .one                    ; Schritte ein Kerneltakt - bei
        add     [_kpit_acc], ax         ; langsamerem Takt (HW_TIMER)
        jnc     .cnt                    ; mehrere je Interrupt
        add     word [_kpit_acc], 5876  ; Ueberlauf: 65536 = 5*11932+5876
        add     byte [kpend], 5
.cnt:   cmp     word [_kpit_acc], 11932
        jb      .more
        sub     word [_kpit_acc], 11932
        inc     byte [kpend]
        jmp     .cnt
.one:   inc     byte [kpend]
.more:  cmp     byte [kpend], 0
        je      .eoi
        dec     byte [kpend]
.tick:  add     word [_ticks], 1
        adc     word [_ticks+2], 0
        cmp     word [_kst_sel], 0          ; PROCFS: Rechenzeit und Last
        je      .nst
        push    bp
        mov     bp, sp                      ; Rahmen wie bei prof_tick
        call    KCODE5:stat_tick
        pop     bp
.nst:
        cmp     word [_reboot_count], 0     ; Strg+Alt+Entf angefordert und
        je      .norb                       ; niemand gibt ab: nach 5 s
        dec     word [_reboot_count]        ; trotzdem neu starten
        jnz     .norb
        call    reboot_
.norb:
        inc     byte [subtick]
        cmp     byte [subtick], 100
        jb      .more
        mov     byte [subtick], 0
        inc     word [_uptime_s]
        inc     byte [_up60]                ; Minuten fuer die Statuszeile
        cmp     byte [_up60], 60            ; (uptime_s laeuft nach 18 h
        jb      .upm                        ;  ueber)
        mov     byte [_up60], 0
        inc     word [_uptime_m]
.upm:
        jmp     .more
.eoi:
        mov     al, 0x20
        out     0x20, al
        ; Praeemptiv (6.0): war ein Programm in Ring 3 unterbrochen, darf der
        ; Scheduler wechseln - es haelt nie die Kernelsperre, und alle
        ; anderen Tasks stehen an ihren normalen Wartepunkten. Im Kernel
        ; (Ring 0) wird nie unterbrochen, erst beim Ruecksprung (FAPI).
        ; Ebenso aus einer DOS-Box (V86, CS sagt dann nichts ueber den Ring).
        ; Stack: [ds] [ax] [eip 4] [cs 4] [eflags 4] ...
        push    bp
        mov     bp, sp
        cmp     word [_prof_sel], 0     ; SET PROFILE= (procfs.c): CS:IP
        je      .npf                    ; in den Ring (KTEXT5: das erste
        call    KCODE5:prof_tick        ; Segment ist voll)
.npf:   test    byte [bp+16], 2         ; VM
        jnz     .pre
        test    byte [bp+10], 3
        jz      .nopre
.pre:   pop     bp
        pushad
        push    es
        push    fs                      ; Watcom-Code im Kernel benutzt FS/
        push    gs                      ; GS (DPMI-Programme in Ring 3 auch)
        mov     ax, ds
        mov     es, ax
        cld                             ; das Programm kann DF gesetzt haben
        call    preempt_
        mov     bx, sp                  ; [gs][fs][es][pushad][ds][ax][eip ...]
        test    byte [ss:bx+52], 2      ; Box: virtuellen Takt/Tasten
        jnz     .tk                     ; zustellen (v86.c); DPMI-Programm
        test    byte [ss:bx+46], 3      ; (Ring 3): nur Einfrieren
        jz      .nov                    ; pruefen (Grafik im Hintergrund)
.tk:    lea     ax, [bx+42]
        call    k3_tick_                ; boxcode.c -> v86.c v86_tick
.nov:   pop     gs
        pop     fs
        pop     es
        popad
        jmp     .ret
.nopre: pop     bp
.ret:
        pop     ds
        pop     ax
        iretd

; PROCFS INTERRUPTS: IRQ zaehlen (kern.h struct kst: irq[] vorn), nur
; mit PROCFS=. BX = IRQ * 4, DS = KDATA
icnt:   push    es
        mov     es, [_kst_sel]
        inc     dword [es:bx]
        pop     es
        ret
%macro ICNT 1
        cmp     word [_kst_sel], 0
        je      %%n
        mov     bx, %1 * 4
        call    icnt
%%n:
%endmacro

; IRQ 6: Diskettencontroller fertig - Flag setzen, wartenden Task wecken
irq6:
        pushad
        push    ds
        push    es
        mov     ax, KDATA
        mov     ds, ax
        mov     es, ax
        mov     byte [_fdc_irq], 1
        ICNT    6
        call    fdc_isr_
        mov     al, 0x20
        out     0x20, al
        pop     es
        pop     ds
        popad
        iretd

;; Entropie (FAPI_RANDOM): Zeitpunkt jedes Hardware-Interrupts ausser dem
;; Takt (Tastatur, Platten, Netz, Maus) mit dem laufenden PIT-Zaehler in einen
;; Pool von 8 Doppelworten. Alle anderen Leser von Kanal 0 latchen bei
;; gesperrten Interrupts, Boxen kommen nur ueber Fallen an 40h/43h.
;; Erwartet DS = KDATA; aendert EBX, ECX, EDX (nach PUSHAD).
%macro ENTMIX 0
        push    ax
        xor     al, al
        out     0x43, al                ; Kanal 0 latchen
        in      al, 0x40
        mov     cl, al
        in      al, 0x40
        mov     ch, al
        pop     ax
        movzx   ecx, cx
        movzx   edx, ax
        shl     edx, 16
        xor     ecx, edx                ; Zaehler | Quelle << 16
        mov     bx, [_ent_i]
        inc     word [_ent_i]
        and     bx, 7
        shl     bx, 2
        mov     edx, [_ent_pool+bx]
        rol     edx, 7
        xor     edx, ecx
        add     edx, [_ticks]
        add     edx, 0x9E3779B9
        mov     [_ent_pool+bx], edx
%endmacro

; IRQ 1: Tastatur
irq1:
        pushad
        push    ds
        push    es
        mov     ax, KDATA
        mov     ds, ax
        mov     es, ax
        cmp     byte [_kbd_aux], 0      ; PS/2-Maus aktiv (DevHlp KbdLock)?
        je      .key
        in      al, 0x64                ; Byte von der Maus (AUX)?
        test    al, 0x20                ; dann gehoert es IRQ 12
        jnz     .aux
.key:   ICNT    1
        in      al, 0x60
        xor     ah, ah
        push    ax
        ENTMIX                          ; (Scancode und Zeitpunkt)
        pop     ax
        call    kbd_irq_
.aux:   mov     al, 0x20
        out     0x20, al
        pop     es
        pop     ds
        popad
        iretd

; IRQs fuer Treiber (DevHlp SetIRQ): Tabelle irq_hoff/irq_hcs/irq_hds,
; Routine fern mit DS = Treiberdaten, AX = IRQ, danach EOI. Interrupt-Gate:
; IF bleibt aus, Verschachtelung gibt es nicht (ic_ptr darf global sein).
%macro IRQ 1
irq%1:  pushad
        mov     ax, %1
        jmp     irq_common
%endmacro
IRQ 3
IRQ 4
IRQ 5
IRQ 7
IRQ 8
IRQ 9
IRQ 10
IRQ 11
IRQ 12
IRQ 14
IRQ 15

; IRQ 13: Fehler des 287 (unmaskierte Ausnahme). Beim AT haelt ein Latch
; BUSY fest, bis man Port F0h beschreibt - sonst wartet der naechste
; 287-Befehl ewig. Kam der Fehler aus einem Programm, wird es wie bei
; einer Ausnahme beendet (wie OS/2 ohne eigenen Handler); im Kernel nur
; quittieren.
irq13:  push    ax
        xor     al, al
        out     0xF0, al                ; BUSY-Latch loeschen
        mov     al, 0x20
        out     0xA0, al
        out     0x20, al
        pop     ax
        push    bp
        mov     bp, sp
        test    byte [bp+12], 2         ; aus einer DOS-Box (VM)?
        jnz     .user
        test    byte [bp+6], 3          ; CS des Unterbrochenen
        jz      .kern
.user:  pop     bp
        push    dword 0
        push    word 16
        jmp     exc_common
.kern:  pop     bp
        iretd

irq_common:                             ; PUSHAD liegt schon (irqN)
        push    ds
        push    es
        push    fs                      ; Kernel-C haelt Fernzeiger in FS/GS;
        push    gs                      ; IRQ-Routinen rufen DevHlp (Netz)
        mov     bx, KDATA
        mov     ds, bx
        mov     es, bx
        ENTMIX
        cmp     word [_kst_sel], 0
        je      .nct
        mov     bx, ax
        shl     bx, 2
        call    icnt
.nct:   mov     bx, ax
        add     bx, bx
        cmp     word [_irq_hcs+bx], 0
        je      .eoi                    ; niemand zustaendig
        cmp     al, 7                   ; IRQ 7/15: Geister-Interrupt?
        je      .spur
        cmp     al, 15
        jne     .call
.spur:  push    ax
        mov     dx, 0x20
        cmp     al, 8
        jb      .isr
        mov     dx, 0xA0
.isr:   mov     al, 0x0B                ; OCW3: ISR lesen
        out     dx, al
        in      al, dx
        test    al, 0x80
        pop     ax
        jnz     .call
        cmp     al, 8                   ; Geist: kein EOI am eigenen PIC
        jb      .out
        mov     al, 0x20
        out     0x20, al                ; Slave-Geist: Master hat IRQ 2
        jmp     .out
.call:  xor     di, di                  ; Platz 0, 1, 2 (geteilter IRQ)
.nxt:   push    ax
        push    bx
        push    di
        add     bx, di
        mov     cx, [_irq_hoff+bx]
        mov     [ic_ptr], cx
        mov     cx, [_irq_hcs+bx]
        mov     [ic_ptr+2], cx
        mov     ds, [_irq_hds+bx]
        call    far [es:ic_ptr]
        mov     bx, KDATA
        mov     ds, bx
        mov     es, bx
        pop     di
        pop     bx
        pop     ax
        add     di, 32
        cmp     di, 96
        jae     .eoi
        push    bx
        add     bx, di
        cmp     word [_irq_hcs+bx], 0
        pop     bx
        jne     .nxt
.eoi:   cmp     al, 8
        mov     al, 0x20
        jb      .m
        out     0xA0, al
.m:     out     0x20, al
.out:   pop     bx                      ; GS/FS nur zurueck, wenn der
        verr    bx                      ; Deskriptor noch gilt (Handler
        jz      .g1                     ; kann Segmente freigeben)
        xor     bx, bx
.g1:    mov     gs, bx
        pop     bx
        verr    bx
        jz      .f1
        xor     bx, bx
.f1:    mov     fs, bx
        pop     es
        pop     ds
        popad
        iretd

; IRQ 2 (Kaskade): maskiert, nur fuer den Fall der Faelle
irq_other:
        push    ax
        mov     al, 0x20
        out     0xA0, al
        out     0x20, al
        pop     ax
        iretd

; ---------------------------------------------------------------------------
; Hilfsroutinen fuer C

; void pvi_sw(int t) - CR4.VME/PVI fuer den naechsten Task (v86.c: pvi_t[t]
; Bit 0 VME, Bit 1 PVI, nur wenn die CPU es kann; pvi_cur = Stand in CR4)
global pvi_sw_
extern _pvi_t, _pvi_cur
pvi_sw_:
        push    bx
        mov     bx, ax
        mov     al, [_pvi_t+bx]
        cmp     al, [_pvi_cur]
        je      .r
        mov     [_pvi_cur], al
        push    ecx
        db      0Fh, 20h, 0E1h          ; mov ecx, cr4
        and     cl, 0FCh                ; Bit 0 VME, Bit 1 PVI
        or      cl, al
        db      0Fh, 22h, 0E1h          ; mov cr4, ecx
        pop     ecx
.r:     pop     bx
        ret

; void task_jump(unsigned tss_sel)  - Hardware-Taskwechsel per JMP auf TSS
global task_jump_
extern _kstk_pte
; Das 386-TSS sichert auch ES, FS und GS, und beim Zurueckwechseln laedt
; die CPU sie wieder. Watcom benutzt FS/GS fuer Fernzeiger (z. B. auf
; Sitzungspuffer); wird das Segment inzwischen freigegeben (Sitzung zu),
; faende der Wechsel einen leeren Deskriptor vor -> #GP (auf der 486 in
; 86Box nach dem Ende einer Box-Sitzung). Deshalb gehen ES = KDATA und
; FS/GS = 0 ins TSS; FS/GS selbst kommen danach vom Stack zurueck, aber
; nur, wenn sie noch gueltig sind.
task_jump_:
        push    fs
        push    gs
        push    bx
        mov     bx, KDATA
        mov     es, bx
        xor     bx, bx
        mov     fs, bx
        mov     gs, bx
        mov     [tj_sel], ax
        pushf                           ; Stapelfenster (6.5 Stufe 5):
        push    ebx                     ; erst alles auf den alten Stapel,
        push    es                      ; dann Eintrag umlegen - ab dort
        cli                             ; bis zum Sprung kein Stapelzugriff
        mov     bx, KSTKPT              ; (EAX ist frei: tj_sel steht)
        mov     es, bx
        mov     ebx, [_kstk_pte]
        mov     [es:0], ebx
        mov     eax, cr3                ; TLB leeren: ab hier zeigt das
        mov     cr3, eax                ; Fenster auf den neuen Stapel
        jmp     far [tj_ptr]
        pop     es                      ; zurueck in diesem Task: eigenes
        pop     ebx                     ; Fenster ist wieder eingeblendet
        popf
        pop     bx                      ; hier geht es weiter, wenn dieser
        pop     ax                      ; Task wieder an der Reihe ist
        call    sanitize_sel
        mov     gs, ax
        pop     ax
        call    sanitize_sel
        mov     fs, ax
        ret

; 287: void fpu_save(unsigned sel, unsigned off) / fpu_restore(...) -
; 94 Byte Zustand; fpu_reset() leert den 287 und setzt TS wieder (damit
; der naechste Befehl eines Programms wieder ueber #NM laeuft);
; fpu_pm_init() einmal nach dem Umschalten: MSW.MP, FSETPM (der 287 muss
; erfahren, dass die CPU im Protected Mode ist; 287XL/387 uebergehen es)
global fpu_save_, fpu_restore_, fpu_reset_, fpu_pm_init_
fpu_save_:
        push    ds
        push    bx
        mov     ds, ax
        mov     bx, dx
        fnsave  [bx]
        fwait
        pop     bx
        pop     ds
        ret
fpu_restore_:
        push    ds
        push    bx
        mov     ds, ax
        mov     bx, dx
        frstor  [bx]
        fwait
        pop     bx
        pop     ds
        ret
fpu_reset_:
        push    ax
        clts
        fninit
        smsw    ax
        or      al, 8                   ; TS
        lmsw    ax
        pop     ax
        ret
fpu_pm_init_:
        push    ax
        smsw    ax
        or      al, 2                   ; MP: auch WAIT prueft TS
        lmsw    ax
        clts
        fsetpm
        fninit
        pop     ax
        ret

; void load_tr(unsigned sel)
global load_tr_
load_tr_:
        ltr     ax
        ret

; void far_copy(dsel, doff, ssel, soff, n) - Watcom: AX, DX, BX, CX, n auf
; dem Stapel (ret 2). In Doppelworten (vorher C-Schleife Byte für Byte –
; beim Lesen über den Platten-Cache 10 % der Wirtszeit beim Windows-
; Start). Nach vorn überlappend nur mit Abstand >= 4.
global far_copy_
far_copy_:
        push    si
        push    di
        push    cx
        push    ds
        mov     si, sp
        mov     es, ax
        mov     di, dx
        mov     ds, bx
        mov     dx, [ss:si+10]
        mov     si, cx
        mov     cx, dx
        shr     cx, 2
        cld
        rep     movsd
        mov     cx, dx
        and     cx, 3
        rep     movsb
        pop     ds
        pop     cx
        pop     di
        pop     si
        ret     2

; gemeinsames Ende der beiden folgenden: AX = Selektor. Flache Daten
; (D-Bit, Fenster eines Win32-Programms, SEG_W32WIN) nimmt der Kernel nicht
; an - dort kann jede Seite fehlen, der Fehler laege dann im Kernel
sel_flat:
        push    eax
        movzx   eax, ax
        lar     eax, eax
        and     eax, 400800h            ; D/B und Code
        cmp     eax, 400000h
        pop     eax
        je      .no
        mov     ax, 1
        ret
.no:    xor     ax, ax
        ret

; unsigned sel_readable(unsigned sel)  - 1, wenn Ring 3 lesen darf
global sel_readable_
sel_readable_:
        verr    ax
        jnz     sel_flat.no
        jmp     sel_flat

; unsigned sel_writable(unsigned sel)  - 1, wenn Ring 3 schreiben darf
global sel_writable_
sel_writable_:
        verw    ax
        jnz     sel_flat.no
        jmp     sel_flat

; unsigned sel_limit(unsigned sel)
global sel_limit_
sel_limit_:                             ; 32 Bit lesen, auf FFFFh kappen
        push    ecx                     ; (Kacheln grosser Win16-Bloecke
        movzx   ecx, ax                 ;  reichen bis zum Blockende -
        lsl     ecx, ecx                ;  LSL mit 16 Bit gaebe nur das
        jnz     .no                     ;  untere Wort)
        cmp     ecx, 0FFFFh
        jbe     .ok
        mov     ecx, 0FFFFh
.ok:    mov     ax, cx
        pop     ecx
        ret
.no:    xor     ax, ax
        pop     ecx
        ret

; void outb(unsigned port, unsigned val)
global outb_
outb_:
        xchg    ax, dx
        out     dx, al
        out     0x80, al                ; kurze I/O-Pause
        xchg    ax, dx
        ret

; unsigned inb(unsigned port)
global inb_
inb_:
        push    dx
        mov     dx, ax
        in      al, dx
        xor     ah, ah
        pop     dx
        ret

; void enable_ints(void)
global enable_ints_
enable_ints_:
        sti
        ret

; unsigned long get_ticks(void)
global get_ticks_
get_ticks_:
        pushf
        cli
        mov     ax, [_ticks]
        mov     dx, [_ticks+2]
        popf
        ret

; void idle_wait(void)  - bis zum naechsten Interrupt schlafen
global idle_wait_
idle_wait_:
        sti
        hlt
idle_ip:                                ; hierher kehrt der Interrupt zurueck,
        ret                             ; der den Leerlauf beendet (stat_tick)

; void zero_seg(unsigned sel, unsigned words)
global zero_seg_
zero_seg_:
        push    es
        push    di
        push    cx
        mov     es, ax
        mov     cx, dx
        xor     di, di
        push    eax
        xor     eax, eax                ; Doppelworte (6.9, B31)
        cld
        shr     cx, 1
        rep     stosd
        adc     cx, cx
        rep     stosw
        pop     eax
        pop     cx
        pop     di
        pop     es
        ret

; ---------------------------------------------------------------------------
; Geraetetreiber

; void drv_call(unsigned code_sel, unsigned data_sel, unsigned entry,
;               unsigned req_off)
; Strategieroutine fern aufrufen: DS = Treiberdaten, ES:BX = Anforderung
global drv_call_
drv_call_:
        pusha
        push    ds
        push    es
        mov     [dc_ptr], bx
        mov     [dc_ptr+2], ax
        mov     bx, cx
        mov     ax, KDATA
        mov     es, ax
        mov     ds, dx
        call    far [es:dc_ptr]
        pop     es
        pop     ds
        popa
        ret

; DevHlp: Treiber ruft fern, DS = Treiberdaten.
; AX = Funktion, BX/CX/DX = Argumente -> devhlp_dispatch(fn, dsel, bx, cx)
global devhlp_entry_
devhlp_entry_:
        push    ds
        push    es
        push    fs                      ; Kernel-C benutzt FS/GS - dem
        push    gs                      ; Treiber (auch im IRQ) erhalten
        push    si
        push    di
        push    bp
        push    dx
        push    bx
        push    cx
        mov     si, ds
        push    ax
        mov     ax, KDATA
        mov     ds, ax
        mov     es, ax
        pop     ax
        push    word [_devhlp_dx]       ; wiedereintrittsfest: DevHlp auch
        mov     [_devhlp_dx], dx        ; aus Interruptroutinen
        mov     dx, si
        call    devhlp_dispatch_
        pop     word [_devhlp_dx]
        mov     bp, sp                  ; FS/GS nur zurueck, wenn noch
        mov     bx, [bp+12]             ; gueltig (DevHlp gibt Segmente
        verr    bx                      ; frei: DH_KSEG, Entladen ...)
        jz      .dg
        mov     word [bp+12], 0
.dg:    mov     bx, [bp+14]
        verr    bx
        jz      .df
        mov     word [bp+14], 0
.df:    mov     bx, [bp+16]             ; ES ebenso
        verr    bx
        jz      .de
        mov     word [bp+16], 0
.de:    pop     cx
        pop     bx
        pop     dx
        pop     bp
        pop     di
        pop     si
        pop     gs
        pop     fs
        pop     es
        pop     ds
        retf

; unsigned irq_off(void)  - Flags sichern, Interrupts aus
global irq_off_
irq_off_:
        pushf
        pop     ax
        cli
        ret

; void irq_restore(unsigned flags)
global irq_restore_
irq_restore_:
        push    ax
        popf
        ret

; void cpu_reset(void)  - Neustart ueber den Tastaturcontroller (Puls auf
; der Reset-Leitung), als Rueckfall ein Dreifachfehler
; int rm_geometry(void) - Geometrie des Startlaufwerks (INT 13h/08h), Real Mode
global rm_geometry_
rm_geometry_:
        push    bx
        push    cx
        push    dx
        push    di
        push    es
        xor     di, di
        mov     es, di
        mov     ah, 0x08
        mov     dl, [_boot_drive]
        int     0x13
        jc      .err
        mov     al, cl
        and     ax, 0x3F
        jz      .err
        mov     [geo_spt], ax
        mov     al, dh
        xor     ah, ah
        inc     ax
        mov     [geo_heads], ax
        mov     ah, 0x41                ; LBA-Erweiterungen (INT 13h/42h)?
        mov     bx, 0x55AA
        mov     dl, [_boot_drive]
        int     0x13
        jc      .nolba
        cmp     bx, 0xAA55
        jne     .nolba
        test    cl, 1
        jz      .nolba
        mov     byte [geo_lba], 1
.nolba: xor     ax, ax
        jmp     .done
.err:   mov     ax, 1
.done:  pop     es
        pop     di
        pop     dx
        pop     cx
        pop     bx
        ret

; int no_pci(const unsigned char __far *p) - CONFIG.SYS der Setup-CD (6.10):
; BASEDEV=/PCI:vvvv:dddd[,vvvv:dddd...] NAME, nur laden, wenn es eins dieser
; PCI-Geraete gibt (INT 1Ah/B102h, Real Mode). DX:AX = p, hinter dem
; Schraegstrich. 1 = keins davon da, 0 = doch oder andere Option (/L:1).
; CF und AH sind vorher gesetzt: ein BIOS ohne PCI laesst beides stehen
global no_pci_
no_pci_:
        pusha
        push    es
        mov     es, dx
        mov     si, ax
        es lodsw
        or      ax, 0x2020
        cmp     ax, 'pc'
        jne     .ja
        lodsw                           ; "I:"
.wert:  xor     bx, bx
.zif:   es lodsb
        cmp     al, ','
        je      .frag
        cmp     al, ':'
        je      .her
        cmp     al, ' '
        jbe     .frag
        test    al, 0x40                ; Buchstabe
        jz      .dez
        add     al, 9
.dez:   and     al, 15
        shl     bx, 4
        or      bl, al
        jmp     .zif
.her:   mov     dx, bx
        jmp     .wert
.frag:  pusha
        push    es
        mov     cx, bx
        xor     si, si
        mov     ax, 0xB102
        stc
        int     0x1A
        sti
        adc     ah, ah                  ; 0 = gefunden
        pop     es
        popa
        jz      .ja                     ; POP und POPA lassen ZF stehen
        cmp     al, ','
        je      .wert
        pop     es
        popa
        mov     ax, 1
        ret
.ja:    pop     es
        popa
        xor     ax, ax
        ret

; int rm_read(unsigned long lba) - DX:AX = LBA, ein Sektor nach 0000:8000
; ueber INT 13h, Real Mode. 0 = ok. CHS, solange der Sektor in 1024
; Zylinder passt, sonst INT 13h/42h: das Award-BIOS des ASUS P3B-F (in
; 86Box) meldet bei 42h Erfolg und liefert Nullen - der Bootsektor liest
; per CHS und kam durch, CONFIG.SYS wurde nicht gefunden
global rm_read_
rm_read_:
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    es
        mov     di, 3                   ; Versuche
.again:
        push    ax
        push    dx
        jmp     .chs                    ; erst CHS, LBA nur dahinter
.lba:   cmp     byte [geo_lba], 0       ; mit Erweiterungen ueber LBA
        je      .bad                    ; (FAT32-Partitionen ueber 8 GB)
        mov     [geo_dap + 8], ax
        mov     [geo_dap + 10], dx
        mov     si, geo_dap
        mov     dl, [_boot_drive]
        mov     ah, 0x42
        int     0x13
        pop     dx
        pop     ax
        jnc     .ok
        push    ax
        push    dx
        jmp     .reset
.chs:
        mov     bx, ax                  ; LBA / Sektoren je Spur
        mov     ax, dx
        xor     dx, dx
        div     word [geo_spt]
        mov     cx, ax
        mov     ax, bx
        div     word [geo_spt]
        mov     si, dx                  ; Sektor-Index
        mov     bx, ax                  ; Spur CX:BX / Koepfe
        mov     ax, cx
        xor     dx, dx
        div     word [geo_heads]
        test    ax, ax
        jnz     .far
        mov     ax, bx
        div     word [geo_heads]        ; AX = Zylinder, DX = Kopf
        cmp     ax, 1024
        jb      .near
.far:   pop     dx                      ; hinter Zylinder 1023: LBA
        pop     ax
        push    ax
        push    dx
        jmp     .lba
.near:
        mov     ch, al
        mov     cl, ah
        shl     cl, 6
        mov     bx, si
        inc     bx
        or      cl, bl
        mov     dh, dl
        mov     dl, [_boot_drive]
        mov     bx, 0x0800
        mov     es, bx
        xor     bx, bx
        mov     ax, 0x0201
        int     0x13
        pop     dx
        pop     ax
        jnc     .ok
        push    ax
        push    dx
.reset: xor     ax, ax                  ; Laufwerk zuruecksetzen
        mov     dl, [_boot_drive]
        int     0x13
        pop     dx
        pop     ax
        dec     di
        jnz     .again
        mov     ax, 1
        jmp     .out
.bad:   pop     dx
        pop     ax
        mov     ax, 1
        jmp     .out
.ok:    xor     ax, ax
.out:   pop     es
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        ret

global cpu_reset_
cpu_reset_:
        cli
.w:     in      al, 0x64
        test    al, 2
        jnz     .w
        mov     al, 0xFE
        out     0x64, al
        mov     cx, 0xFFFF
.wait:  loop    .wait
        lidt    [null_idtr]             ; keine Interrupts mehr erreichbar:
        int     3                       ; Ausnahme -> Doppel- -> Dreifachfehler
.h:     hlt
        jmp     .h

global halt_forever_
halt_forever_:
        cli
.h:     hlt
        jmp     .h

;
; ---------------------------------------------------------------------------
; void __far rm_int10(void) - Video-BIOS aus dem Kernel (VESA, Phase 5)
;
; Wie OS/2 1.x: kurz in den Real Mode, INT 10h, zurueck. Register stehen
; physisch bei 6F00h (rmregs: ax bx cx dx si di bp es ds flags), Stapel
; darunter, Puffer ab 7000h (alles im ersten MB unterhalb des Kernels,
; nach dem Start frei). Interrupts aus, PIC ganz maskiert; CR3 = Seiten-
; verzeichnis des Kernels (_rm_kcr3, dort ist das erste MB 1:1). Der
; Weg: KCODE2 und VWIN kurz mit roher Basis (ohne KALIAS), Paging und PE
; aus, Real Mode bei _rm_cs16:...; zurueck mit roher GDTR, PE, Paging,
; dann wieder Alias-GDTR und Deskriptoren.
RMR     equ     6F00h                   ; Register
RMGDT   equ     6FD0h                   ; rohe GDTR
RMIVT   equ     6FE0h                   ; IDTR fuer den Real Mode
RMESP   equ     6FF0h                   ; ESP des Kernels
extern _gdt, _rm_kcr3, _rm_cs16
segment KTEXT2
global rm_int10_
rm_int10_:
        pushfd
        pushad
        push    ds
        push    es
        push    fs
        push    gs
        cli
        in      al, 0A1h
        mov     ah, al
        in      al, 21h
        push    ax
        mov     al, 0FFh
        out     0A1h, al
        out     21h, al
        mov     eax, cr3
        push    eax
        mov     eax, [_rm_kcr3]
        mov     cr3, eax
        mov     si, _gdt + VWIN         ; VWIN sichern, roh 0..FFFF
        push    dword [si]
        push    dword [si+4]
        mov     dword [si], 0000FFFFh
        mov     dword [si+4], 00009200h
        mov     di, _gdt + KCODE2       ; KCODE2 sichern, Basis roh
        push    dword [di+4]
        push    word [di]               ; Grenze: der Real Mode behaelt sie
        mov     word [di], 0FFFFh
        sub     byte [di+7], 80h
        mov     dx, [_rm_cs16]
        mov     ax, VWIN
        mov     es, ax
        mov     ax, [_gdtr]
        mov     [es:RMGDT], ax
        mov     eax, [_gdtr+2]
        sub     eax, 80000000h
        mov     [es:RMGDT+2], eax
        mov     word [es:RMIVT], 3FFh
        mov     dword [es:RMIVT+2], 0
        mov     [es:RMESP], esp
        jmp     KCODE2:.raw
.raw:   mov     ax, VWIN                ; alles roh, linear = physisch
        mov     ss, ax
        mov     sp, RMR
        mov     ds, ax
        mov     es, ax
        mov     fs, ax
        mov     gs, ax
        push    dx                      ; Real-Mode-CS
        push    word .real
        mov     eax, cr0
        and     eax, 7FFFFFFEh          ; Paging und PE aus
        mov     cr0, eax
        retf
.real:  xor     ax, ax
        mov     ss, ax
        mov     ds, ax
        mov     es, ax
        mov     fs, ax
        mov     gs, ax
        lidt    [RMIVT]
        cmp     byte [RMR+20], 13h      ; INT 13h: BIOS-Interrupts und
        je      .bi                     ; -Takt (Fristen, IRQ 14/15);
        cmp     byte [RMR+21], 0        ; ebenso APM-Suspend (intno
        je      .nb                     ; 0115h, apm.c)
.bi:
        mov     al, 11h                 ; PIC auf die BIOS-Vektoren
        out     20h, al
        out     0A0h, al
        mov     al, 08h
        out     21h, al
        mov     al, 70h
        out     0A1h, al
        mov     al, 4
        out     21h, al
        mov     al, 2
        out     0A1h, al
        mov     al, 1
        out     21h, al
        out     0A1h, al
        mov     ax, [RMR+22]            ; Maske des BIOS (vom Start)
        out     21h, al
        mov     al, ah
        out     0A1h, al
        mov     al, 36h                 ; PIT 18,2 Hz wie das BIOS
        out     43h, al
        xor     al, al
        out     40h, al
        out     40h, al
        mov     ax, [046Ch]
        mov     [RMR+24], ax            ; BIOS-Takt vorher
        sti
.nb:    mov     bx, [RMR+2]
        mov     cx, [RMR+4]
        mov     dx, [RMR+6]
        mov     si, [RMR+8]
        mov     di, [RMR+10]
        mov     bp, [RMR+12]
        mov     ax, [RMR+14]
        mov     es, ax
        push    word [RMR+16]
        mov     ax, [RMR]
        pop     ds
        cmp     byte [ss:RMR+20], 15h   ; APM (INT 15h) oder Video-BIOS
        je      .i15
        cmp     byte [ss:RMR+20], 13h
        je      .i13
        int     10h
        jmp     .ret
.i13:   int     13h
        jmp     .ret
.i15:   int     15h
.ret:   mov     [ss:RMR], ax
        mov     [ss:RMR+2], bx
        mov     [ss:RMR+4], cx
        mov     [ss:RMR+6], dx
        mov     [ss:RMR+8], si
        mov     [ss:RMR+10], di
        mov     [ss:RMR+12], bp
        mov     [ss:RMR+14], es
        mov     [ss:RMR+16], ds
        pushf
        pop     ax
        mov     [ss:RMR+18], ax
        cli
        xor     ax, ax
        mov     ds, ax
        cmp     byte [RMR+20], 13h      ; INT 13h/Suspend: PIC und PIT
        je      .bk                     ; zurueck
        cmp     byte [RMR+21], 0
        je      .nk
.bk:
        mov     ax, [046Ch]
        mov     [RMR+26], ax            ; BIOS-Takt nachher
        mov     al, 11h
        out     20h, al
        out     0A0h, al
        mov     al, 20h
        out     21h, al
        mov     al, 28h
        out     0A1h, al
        mov     al, 4
        out     21h, al
        mov     al, 2
        out     0A1h, al
        mov     al, 1
        out     21h, al
        out     0A1h, al
        mov     al, 0FFh                ; Maske des Kernels stellt das
        out     21h, al                 ; Ende des Ausflugs her
        out     0A1h, al
        mov     al, 34h                 ; PIT wie pic_pit_init / kpit_set
        out     43h, al
        mov     ax, [RMR+28]
        out     40h, al
        mov     al, ah
        out     40h, al
        xor     ax, ax
.nk:
        o32 lgdt [RMGDT]                ; rohe Basis
        mov     eax, cr0
        or      al, 1
        mov     cr0, eax
        jmp     KCODE2:.pm1
.pm1:   mov     ax, VWIN
        mov     ss, ax
        mov     ds, ax
        mov     ebx, [RMESP]
        mov     eax, cr0
        or      eax, 80000000h          ; Paging wieder an (1:1 im ersten MB)
        mov     cr0, eax
        jmp     short .pg
.pg:    mov     ax, KDATA
        mov     ds, ax
        o32 lgdt [_gdtr]                ; Alias-Basis
        mov     ss, ax
        mov     esp, ebx
        mov     di, _gdt + KCODE2
        pop     word [di]
        pop     dword [di+4]
        jmp     KCODE2:.pm2             ; CS wieder mit Alias
.pm2:   mov     si, _gdt + VWIN
        pop     dword [si+4]
        pop     dword [si]
        o32 lidt [_idtr]
        pop     eax
        mov     cr3, eax
        pop     ax
        out     21h, al
        mov     al, ah
        out     0A1h, al
        pop     ax                      ; GS/FS/ES nur zurueck, wenn noch
        verr    ax                      ; gueltig: nach config_sys zeigt GS
        jz      .g                      ; auf den freigegebenen cfg_sel
        xor     ax, ax                  ; (INT-13h-Rueckfall direkt danach)
.g:     mov     gs, ax
        pop     ax
        verr    ax
        jz      .f
        xor     ax, ax
.f:     mov     fs, ax
        pop     ax
        verr    ax
        jz      .e
        xor     ax, ax
.e:     mov     es, ax
        pop     ds
        popad
        popfd
        retf

; ---------------------------------------------------------------------------
segment _TEXTEND
code_end:

; ---------------------------------------------------------------------------
; Kurzer Weg zwischen GUI und Win16-Programm (w16proc.c, 6.9). Das
; Gate von #GP zeigt hierher, solange es W16PROC gibt. Zwei Faelle, je
; Aufruf einer: das Programm ruft eine Funktion (INT CDh aus der Fuellung)
; und die Funktion kehrt mit RETF [n] ins Programm zurueck. Alles, was nicht
; genau so aussieht, geht unveraendert an exc13 und damit an x_trap.
; Stapel: [bp+2] Fehlercode, +6 EIP, +10 CS, +14 EFLAGS, +18 ESP, +22 SS
extern _current, _x_gi, _x_in, _x_aus, _x_late, _x_pk, _x_frist, _x_tk
extern _x_lg, _x_lw, _x_tldt, _x_ownsel, _x_st, _x_p
segment KTEXT4
global x_fast_
x_fast_:
        push    bp
        mov     bp, sp
        push    ax
        mov     ax, [ss:_x_gi]          ; GUI-Prozess in Ring 3, kein V86?
        cmp     ax, [ss:_current]
        jne     .no
        test    byte [bp+16], 2
        jnz     .no
        test    byte [bp+10], 3
        jz      .no
        push    bx
        push    ds
        cmp     byte [ss:_x_in], 0
        je      .gw
        ; Programm -> GUI
        cmp     word [bp+2], (0CDh << 3) | 2
        jne     .no2
        cmp     byte [ss:_x_aus], 0
        jne     .no2
        mov     ax, [ss:_x_ownsel]      ; auf dem Stapel der GUI: x_wtrap
        cmp     [bp+22], ax             ; nimmt das Schreibrecht zurueck
        jbe     .no2
        lldt    [ss:_x_lg]
        lar     ax, [bp+10]             ; Code der GUI und da?
        jnz     .bw
        and     ah, 98h
        cmp     ah, 98h
        jne     .bw
        lds     bx, [ss:_x_tldt]
        mov     ax, [ss:_x_lg]
        mov     [bx], ax
        mov     byte [ss:_x_in], 0
        inc     dword [ss:_x_st]        ; calls
        pop     ds
        pop     bx
        pop     ax
        pop     bp
        add     sp, 4
        iretd
.bw:    lldt    [ss:_x_lw]
.no2:   pop     ds
        pop     bx
.no:    pop     ax
        pop     bp
        jmp     KCODE:exc13

        ; GUI -> Programm
.gw:    mov     al, [bp+2]              ; #GP(Selektor der LDT)?
        and     al, 7
        cmp     al, 4
        jne     .no2
        mov     al, [ss:_x_late]
        or      al, [ss:_x_pk]
        jnz     .no2
        lds     bx, [ss:_x_p+12]        ; cur: laeuft ein Programm?
        cmp     word [bx], 0
        jl      .no2
        push    eax
        lar     eax, [bp+10]
        test    eax, 400000h            ; 32-Bit-Code (D)
        pop     eax
        jnz     .no2
        push    cx
        push    dx
        xor     cx, cx
        mov     ds, [bp+10]
        mov     bx, [bp+6]
        mov     al, [bx]
        cmp     al, 0CBh
        je      .rf
        cmp     al, 0CAh
        jne     .no3
        mov     cx, [bx+1]
.rf:    mov     bx, [bp+18]
        cmp     bx, 0FFFAh
        ja      .no3
        mov     ds, [bp+22]
        mov     dx, [bx+2]              ; Ruecksprung DX:BX
        mov     bx, [bx]
        mov     ax, dx
        xor     ax, [bp+2]              ; Fehlercode: RPL 0
        cmp     ax, 3
        jne     .no3
        lldt    [ss:_x_lw]
        lar     ax, dx                  ; Programmcode, da und lesbar?
        jnz     .bg
        and     ah, 9Ah
        cmp     ah, 9Ah
        jne     .bg
        verw    [bp+22]
        jnz     .bg
        ; DS (oben auf dem Stapel gesichert), ES, FS, GS dort ladbar? Dann
        ; neu laden: die GUI hat ihre eigenen Segmente noch im Register
%macro XSEG 1
        test    ax, 0FFFCh
        jz      %%ok
        verr    ax
        jnz     .bg
%%ok:
%ifnidn %1,ds
        mov     %1, ax
%endif
%endmacro
        mov     ax, [bp-6]
        XSEG    ds
        mov     ax, es
        XSEG    es
        mov     ax, fs
        XSEG    fs
        mov     ax, gs
        XSEG    gs
        mov     [bp+6], bx
        mov     [bp+10], dx
        add     cx, 4
        add     [bp+18], cx
        lds     bx, [ss:_x_tldt]
        mov     ax, [ss:_x_lw]
        mov     [bx], ax
        mov     byte [ss:_x_in], 1
        mov     byte [ss:_x_frist], 1
        mov     byte [ss:_x_tk], 0
        inc     dword [ss:_x_st+4]      ; rets
        pop     dx
        pop     cx
        pop     ds
        pop     bx
        pop     ax
        pop     bp
        add     sp, 4
        iretd
.bg:    lldt    [ss:_x_lg]
.no3:   pop     dx
        pop     cx
        jmp     .no2

; KPAD2/KPAD4: Auffuellen, damit die naechste Codegruppe so liegt, dass
; QEMU 8.2 ihre Spruenge ueber die 64-KB-Grenze richtig ausfuehrt
; (tools/wrapcheck.py, build.sh)
segment KTEXT2END
%ifdef KPAD2
        times KPAD2 db 0
%endif
code2_end:

segment KTEXT3END
code3_end:

segment KTEXT6END
code6_end:

segment KTEXT4END
%ifdef KPAD4
        times KPAD4 db 0
%endif
code4_end:

segment KTEXT5END
code5_end:

segment PTEXTEND
ptext_end:

segment ITEXTEND
codei_end:

segment IDATAEND
%ifdef IDATA_PAD
        times IDATA_PAD db 0            ; bis zur Seitengrenze (build.sh)
%endif
idata_end:

segment _DATA

global _k3_id
_k3_id: db "K3ID"                       ; Kennung von BOXCODE.BIN (build.sh)
global _kcode_size
_kcode_size: dw code_end                ; Codegroesse (Offset in CGROUP)
global _kcode2_size
_kcode2_size: dw code2_end              ; zweites Codesegment (CGROUP2)
global _kcode3_size
_kcode3_size: dw code3_end              ; drittes Codesegment (CGROUP3)
global _kcode6_size
_kcode6_size: dw code6_end              ; uebriger Box-Code (CGROUP6)
global _kcode4_size
_kcode4_size: dw code4_end              ; viertes Codesegment (CGROUP4)
global _kcode5_size
_kcode5_size: dw code5_end              ; fuenftes Codesegment (CGROUP5)
global _kptext_size
_kptext_size: dw ptext_end              ; PROCFS.BIN (CGROUPP)
global _kcodei_size
_kcodei_size: dw codei_end              ; Startcode (CGROUPI)
global _kidata_size
_kidata_size: dw idata_end              ; Texte des Startcodes (CGROUPD)
global _kdata_size
_kdata_size: dw bss_end                 ; Datengroesse samt BSS (DGROUP)

global _isr_table
_isr_table:
        dw exc0, exc1, exc2, exc3, exc4, exc5, exc6, exc7
        dw exc8, exc9, exc10, exc11, exc12, exc13, exc14, exc15
        dw exc16, 0, 0, 0, 0, 0, 0, 0
        dw 0, 0, 0, 0, 0, 0, 0, 0
        dw irq0, irq1, irq_other, irq3
        dw irq4, irq5, irq6, irq7
        dw irq8, irq9, irq10, irq11
        dw irq12, irq13, irq14, irq15

ic_ptr:    dw 0, 0

tj_ptr: dw 0
tj_sel: dw 0
dc_ptr: dw 0, 0
null_idtr: dw 0, 0, 0
geo_spt:   dw 63
geo_heads: dw 16
geo_lba:   db 0
           db 0
geo_dap:   db 16, 0                     ; Disk Address Packet: 1 Sektor
           dw 1, 0, 0x0800              ; nach 0800:0000 (linear 8000h)
           dd 0, 0                      ; LBA

segment _BSS

bss_start:
global _boot_drive, _ticks, _uptime_s, _uptime_m, _up60, _irq0_n
global _fapi_dx, _devhlp_dx
_fapi_dx:    resw 1
_devhlp_dx:  resw 1
global _irq_hoff, _irq_hcs, _irq_hds
_irq_hoff:   resw 48                    ; Einsprung im Treibercode (6.6: drei
_irq_hcs:    resw 48                    ; Plaetze je IRQ zu 16 Worten Abstand,
_irq_hds:    resw 48                    ; geteilte PCI-IRQs; 0 = frei, BSS)
_boot_drive: resb 1
subtick:     resb 1
kpend:       resb 1                     ; irq0: noch zu zaehlende Kerneltakte
_np_frm:     resw 1                     ; kx_call: Rahmen (gs fs es ds PUSHAD Vektor Fehler EIP CS ...)
global _np_frm
swap_rc:     resb 1                     ; Ring-0-Seitenfehler: eingelagert?
_ticks:      resw 2
global _ent_pool, _ent_i
_ent_pool:   resd 8                     ; Entropie (ENTMIX, FAPI_RANDOM)
_ent_i:      resw 1
_uptime_s:   resw 1
_uptime_m:   resw 1                ; Minuten seit dem Start (45 Tage)
_up60:       resb 1                ; Sekunden in der Minute
_irq0_n:     resw 1
global _a20_ok
_a20_ok:     resb 1
global _kdata_seg
_kdata_seg:  resw 1
global _fdc_irq
_fdc_irq:    resb 1
global _kbd_aux
_kbd_aux:    resb 1
global _mem_conv_kb, _mem_ext_kb, _e820_map, _e820_n, _e801_lo, _e801_hi
_mem_conv_kb: resw 1
_mem_ext_kb:  resw 1
_e820_n:      resw 1
_e801_lo:     resw 1
_e801_hi:     resw 1
_e820_map:    resb 32 * 20
global _bios_hdcount, _bios_fdpt, _bios_geo_h, _bios_geo_s, _bios_geo_c
_bios_hdcount: resb 1
_bios_fdpt:   resb 32
_bios_geo_h:  resb 4                    ; Koepfe - 1 (INT 13h/08h)
_bios_geo_s:  resb 4                    ; Sektoren je Spur, 0 = keine
_bios_geo_c:  resw 4                    ; Zylinder
global _cpu_386, _cpu_486, _fpu_ok, _bios_equip, _bios_ports, _bios_date, _bios_model, _bios_kbf, _boot_f8, _boot_f5, _bios_pic
_cpu_386:     resb 1
_cpu_486:     resb 1
_fpu_ok:      resw 1
_fpu_sw:      resw 1
_bios_equip:  resw 1
_bios_ports:  resw 7                    ; COM1-4, LPT1-3
_bios_date:   resb 9
_bios_model:  resb 1
_bios_kbf:    resb 1                    ; 0040:0017 beim Start
_boot_f8:     resb 1                    ; F8 vor dem Kernel getippt
_boot_f5:     resb 1                    ; F5 (Notstart) vor dem Kernel
_bios_pic:    resw 1                    ; PIC-Maske beim Start (Master, Slave)
global _vga_ok, _vga_font8a, _vga_font8b, _vga_font16
_vga_ok:      resb 1
_vga_font8a:  resw 2                    ; Offset, Segment (ROM)
_vga_font8b:  resw 2
_vga_font16:  resw 2
kstack:      resb 1024
kstack_top:

segment _BSSEND
bss_end:

; PROCFS STAT/LOADAVG (irq0, je Kerneltakt; BP = Rahmen wie prof_tick,
; Flags bei +14): wessen Takt war das? kern.h struct kst: cpu[] bei 64
; (Programme, Kernel, Leerlauf, Boxen), lcnt bei 80
segment KTEXT5
stat_tick:
        push    es
        push    bx
        mov     es, [_kst_sel]
        mov     bx, 64 + 12
        test    byte [bp+16], 2         ; VM: DOS-Box
        jnz     .z
        mov     bx, 64
        test    byte [bp+10], 3         ; Ring 3
        jnz     .z
        mov     bx, 64 + 4
        cmp     word [bp+10], KCODE     ; HLT in idle_wait?
        jne     .z
        cmp     word [bp+6], idle_ip wrt CGROUP
        jne     .z
        mov     bx, 64 + 8
.z:     inc     dword [es:bx]
        dec     word [es:80]
        jnz     .r
        mov     word [es:80], 500       ; alle 5 s wie Linux
        pushad
        push    fs
        push    gs
        mov     ax, ds
        mov     es, ax
        cld
        call    KPROCFS:pf_load_
        pop     gs
        pop     fs
        popad
.r:     pop     bx
        pop     es
        retf

; Stichprobe fuer SET PROFILE= (irq0, BP = Rahmen: CS bei +10, IP bei +6),
; 16380 Eintraege im Ring prof_sel; AX darf irq0 hier verlieren
segment KTEXT5
prof_tick:
        push    es
        push    bx
        mov     es, [_prof_sel]
        mov     bx, [_prof_i]
        mov     ax, [bp+10]
        mov     [es:bx], ax
        mov     ax, [bp+6]
        mov     [es:bx+2], ax
        add     bx, 4
        cmp     bx, 65520
        jb      .w
        xor     bx, bx
.w:     mov     [_prof_i], bx
        pop     bx
        pop     es
        retf
