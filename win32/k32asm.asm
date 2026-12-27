; SPDX-License-Identifier: GPL-2.0-or-later
; KERNEL32.DLL (Win32s, docs/WIN32S.md): was in C nicht geht
cpu 386
segment _TEXT public class=CODE align=16 use32

; Lage in CONTEXT (winnt.h, x86)
C_DS    equ     98h
C_ES    equ     94h
C_EDI   equ     9Ch
C_ESI   equ     0A0h
C_EBX   equ     0A4h
C_EDX   equ     0A8h
C_ECX   equ     0ACh
C_EAX   equ     0B0h
C_EBP   equ     0B4h
C_EIP   equ     0B8h
C_CS    equ     0BCh
C_FL    equ     0C0h
C_ESP   equ     0C4h

; void ctx_run(const CONTEXT *c)  cdecl: alle Register laden und weiter.
; IRETD laesst im selben Ring ESP stehen, daher kommen EIP/CS/EFLAGS direkt
; unter das neue ESP. *c darf nicht dort liegen (k32seh.c nimmt eine Kopie)
global _ctx_run
_ctx_run:
        mov     esi, [esp+4]
        mov     edx, [esi+C_ESP]
        mov     eax, [esi+C_FL]
        mov     [edx-4], eax
        movzx   eax, word [esi+C_CS]
        mov     [edx-8], eax
        mov     eax, [esi+C_EIP]
        mov     [edx-12], eax
        mov     eax, [esi+C_ESI]
        mov     [edx-16], eax
        lea     esp, [edx-16]
        mov     edi, [esi+C_EDI]
        mov     ebx, [esi+C_EBX]
        mov     ebp, [esi+C_EBP]
        mov     edx, [esi+C_EDX]
        mov     ecx, [esi+C_ECX]
        mov     es, [esi+C_ES]
        mov     eax, [esi+C_EAX]
        mov     ds, [esi+C_DS]
        pop     esi
        iretd

; u32 call_handler(rec, frame, ctx, disp, handler, guard)  cdecl: ruft einen
; Eintrag der Ausnahmekette mit einem eigenen Schutzrahmen davor (guard) -
; kommt darin noch eine Ausnahme, erkennt sie der Dispatcher daran. frame
; steht im Rahmen hinter dem Handler (wie bei Windows NT)
global _call_handler
_call_handler:
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        push    dword [ebp+12]          ; Rahmen, fuer guard
        push    dword [ebp+28]
        push    dword [fs:0]
        mov     [fs:0], esp
        push    dword [ebp+20]
        push    dword [ebp+16]
        push    dword [ebp+12]
        push    dword [ebp+8]
        call    [ebp+24]
        mov     esp, [fs:0]
        pop     dword [fs:0]
        lea     esp, [ebp-12]           ; nicht ueber ESP: Delphi wickelt im
                                        ; Handler ab, wirft dann weiter und
                                        ; kommt mit anderem Rahmen zurueck
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret

; u32 call4(fn, a, b, c)  cdecl: stdcall oder cdecl, ESP zaehlt nicht
global _call4
_call4:
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        push    dword [ebp+20]
        push    dword [ebp+16]
        push    dword [ebp+12]
        call    [ebp+8]
        lea     esp, [ebp-12]
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret

; K32 GetVersion
; DWORD WINAPI GetVersion(void): ver_for(Ruecksprungadresse) in k32misc.c
extern _ver_for
global _GetVersion@0
_GetVersion@0:
        push    dword [esp]
        call    _ver_for
        pop     ecx
        ret

; void WINAPI RtlCaptureContext(CONTEXT *c): Register des Aufrufers
global _RtlCaptureContext@4
_RtlCaptureContext@4:
        push    ebx
        mov     ebx, [esp+8]
        mov     dword [ebx], 10007h     ; CONTEXT_FULL
        mov     [ebx+C_EAX], eax
        mov     [ebx+C_ECX], ecx
        mov     [ebx+C_EDX], edx
        pop     eax
        mov     [ebx+C_EBX], eax
        push    eax
        mov     [ebx+C_ESI], esi
        mov     [ebx+C_EDI], edi
        mov     [ebx+C_EBP], ebp
        pushfd
        pop     dword [ebx+C_FL]
        mov     eax, [esp+4]
        mov     [ebx+C_EIP], eax
        lea     eax, [esp+12]
        mov     [ebx+C_ESP], eax
        xor     eax, eax
        mov     ax, cs
        mov     [ebx+C_CS], eax
        mov     ax, ds
        mov     [ebx+C_DS], eax
        mov     ax, es
        mov     [ebx+C_ES], eax
        mov     ax, fs
        mov     [ebx+90h], eax
        mov     ax, gs
        mov     [ebx+8Ch], eax
        mov     ax, ss
        mov     [ebx+0C8h], eax
        mov     eax, [ebx+C_EAX]
        pop     ebx
        ret     4

; K32 RaiseException
; void WINAPI RaiseException(code, flags, n, args): Register festhalten,
; bevor C sie benutzt, dann raise_c(ctx, code, flags, n, args)
extern _raise_c
global _RaiseException@16
_RaiseException@16:
        push    ebp
        mov     ebp, esp
        sub     esp, 716 + 32
        push    esp
        call    _RtlCaptureContext@4
        mov     eax, [ebp]
        mov     [esp+C_EBP], eax
        mov     eax, [ebp+4]
        mov     [esp+C_EIP], eax
        lea     eax, [ebp+24]
        mov     [esp+C_ESP], eax
        mov     eax, esp
        push    dword [ebp+20]
        push    dword [ebp+16]
        push    dword [ebp+12]
        push    dword [ebp+8]
        push    eax
        call    _raise_c
        mov     esp, ebp                ; nur, wenn weitergemacht wird
        pop     ebp
        ret     16

; void start_exe(entry, stack)  cdecl: Startpunkt des Programms auf frischem
; Stapel, danach ExitProcess mit dem Ergebnis
extern _ExitProcess@4
global _start_exe
_start_exe:
        mov     eax, [esp+4]
        mov     esp, [esp+8]
        xor     ebp, ebp
        call    eax
        push    eax
        call    _ExitProcess@4

; Takt in rechnendem Code dieses Fensters (SEG_W32TICK, nur mit mehreren
; Threads): Stapel EIP, CS, EFLAGS. thr_may (k32thr.c) entscheidet: 0 weiter,
; sonst abgeben, 2 = davor die FPU sichern. Danach gilt fuer andere Threads
; wieder das Steuerwort, das FNSAVE auf die Grundstellung setzt
extern _thr_may
extern _thr_yield
global _thr_tick
_thr_tick:
        pushad
        push    dword [esp+32]
        call    _thr_may
        add     esp, 4
        or      eax, eax
        jz      .out
        cmp     eax, 2
        je      .fpu
        call    _thr_yield
.out:   popad
        iretd
.fpu:   sub     esp, 108
        fnsave  [esp]
        fldcw   [esp]
        call    _thr_yield
        frstor  [esp]
        add     esp, 108
        jmp     .out
