#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Prueft 32-Bit-Code (ELF- und PE-Objekte, Archive, fertige Programme) auf
# Befehle, die die Ziel-CPU nicht kennt. Grundlage ist eine Liste der
# erlaubten Befehle: was dort fehlt, wird gemeldet - auch Befehle, an die
# hier niemand gedacht hat. Beschreibung: docs/BUILD-32.md.
#
#   tools/cpucheck.py [--cpu i486|pentium|pentium2] [--allow DATEI] DATEI...
#
# Namen der CPU wie bei -march=. Ergebnis 1, wenn etwas gefunden wurde,
# 2, wenn sich eine Datei nicht pruefen liess.
#
# Ausnahmen (--allow) fuer Code, der die CPU vorher selbst prueft, je Zeile:
#   Funktion  Befehl[,Befehl...]  # Grund
# Funktion und Befehl duerfen * und ? enthalten; ohne Grund gilt die Zeile
# als Fehler.
#
# Grenze: 16-Bit-Code und Daten in Codeabschnitten liest objdump falsch;
# solche Stuecke in einen eigenen Abschnitt legen und mit --skip-section
# auslassen.
import argparse, fnmatch, re, subprocess, sys

I486 = set('''
aaa aad aam aas adc add and arpl bound bsf bsr bswap bt btc btr bts call
cbw cdq clc cld cli clts cmc cmp cmps cmpxchg cwd cwde daa das dec div enter
hlt idiv imul in inc ins int int3 into invd invlpg iret iretd iretw jmp
ja jae jb jbe jc jcxz je jecxz jg jge jl jle jna jnae jnb jnbe jnc jne jng
jnge jnl jnle jno jnp jns jnz jo jp jpe jpo js jz lahf lar lcall lds lea
leave les lfs lgdt lgdtd lgs lidt lidtd ljmp lldt lmsw lods loop loope loopne
retfw lret lsl lss ltr mov movs movsx movzx mul neg nop not or out outs pop popa
popad popaw popf popfd popfw push pusha pushad pushaw pushf pushfd pushfw
rcl rcr ret retf retw rol ror sahf sal salc sar sbb scas seta setae setb
setbe setc sete setg setge setl setle setna setnae setnb setnbe setnc setne
setng setnge setnl setnle setno setnp setns setnz seto setp setpe setpo sets
setz sgdt sgdtd shl shld shr shrd sidt sidtd sldt smsw stc std sti stos str
sub test ud2 verr verw wbinvd xadd xchg xlat xlatb xor
f2xm1 fabs fadd faddp fbld fbstp fchs fclex fcom fcomp fcompp fcos fdecstp
fdiv fdivp fdivr fdivrp ffree fiadd ficom ficomp fidiv fidivr fild fimul
fincstp finit fist fistp fisub fisubr fld fld1 fldcw fldenv fldl2e fldl2t
fldlg2 fldln2 fldpi fldz fmul fmulp fnclex fninit fnop fnsave fnstcw fnstenv
fnstsw fpatan fprem fprem1 fptan frndint frstor fsave fscale fsin fsincos
fsqrt fst fstcw fstenv fstp fstsw fsub fsubp fsubr fsubrp ftst fucom fucomp
fucompp fwait fxam fxch fxtract fyl2x fyl2xp1 wait
'''.split())
# ud2 (0F 0B) loest auf jeder CPU ab 286 "ungueltiger Befehl" aus - gewollt.
PENTIUM = I486 | set('cpuid cmpxchg8b rdtsc rdmsr wrmsr rsm'.split())
PENTIUM2 = PENTIUM | set('''
rdpmc sysenter sysexit fxsave fxrstor
cmova cmovae cmovb cmovbe cmovc cmove cmovg cmovge cmovl cmovle cmovna
cmovnae cmovnb cmovnbe cmovnc cmovne cmovng cmovnge cmovnl cmovnle cmovno
cmovnp cmovns cmovnz cmovo cmovp cmovpe cmovpo cmovs cmovz
fcmovb fcmovbe fcmove fcmovnb fcmovnbe fcmovne fcmovnu fcmovu
fcomi fcomip fcompi fucomi fucomip fucompi
emms movd packssdw packsswb packuswb paddb paddd paddsb paddsw paddusb
paddusw paddw pand pandn pcmpeqb pcmpeqd pcmpeqw pcmpgtb pcmpgtd pcmpgtw
pmaddwd pmulhw pmullw por pslld psllq psllw psrad psraw psrld psrlq psrlw
psubb psubd psubsb psubsw psubusb psubusw psubw punpckhbw punpckhdq
punpckhwd punpcklbw punpckldq punpcklwd pxor
'''.split())
CPUS = {'i486': I486, 'pentium': PENTIUM, 'pentium2': PENTIUM2}
PREFIX = {'lock', 'rep', 'repz', 'repnz', 'repe', 'repne', 'data16',
          'addr16', 'cs', 'ds', 'es', 'ss', 'fs', 'gs',
          'notrack'}                    # = DS-Praefix, auf dem 486 wirkungslos


def bad_operands(cpu, ins, args):
    """Bekannter Name, aber Form oder Register erst auf neueren CPUs."""
    if ins == 'nop':                    # 0F 1F, lange NOPs ab Pentium Pro
        return bool(args) and cpu != 'pentium2'
    if re.search(r'\b[xyz]mm\d', args):  # movd/pxor ... mit SSE-Registern
        return True
    return cpu == 'i486' and re.search(r'\bcr4\b', args) is not None


def load_allow(name):
    out = []
    for n, l in enumerate(open(name, encoding='utf-8'), 1):
        rule, _, why = l.partition('#')
        if not rule.strip():
            continue
        f = rule.split()
        if len(f) != 2 or not why.strip():
            sys.exit(f'{name}:{n}: erwartet "Funktion Befehl,... # Grund"')
        out.append((f[0], f[1].split(',')))
    return out


def check(path, cpu, allow, skip, objdump):
    known = CPUS[cpu]
    p = subprocess.Popen([objdump, '-d', '-w', '-M', 'intel',
                          '--no-show-raw-insn', path],
                         stdout=subprocess.PIPE, text=True, errors='replace')
    member = sym = sect = '?'
    count, found = 0, {}
    for l in p.stdout:
        m = re.match(r'\s*([0-9a-f]+):\t(.*)', l)
        if not m:
            if m := re.match(r'(\S.*):\s+file format ', l):
                member, sym = m.group(1), '?'
            elif m := re.match(r'Disassembly of section (.*):$', l):
                sect, sym = m.group(1), '?'
            elif m := re.match(r'[0-9a-f]+ <(.*)>:$', l):
                sym = m.group(1)
            continue
        if sect in skip:
            continue
        count += 1
        text = re.sub(r'\s+[#<].*', '', m.group(2)).strip()
        w = text.split()
        while w and w[0] in PREFIX:
            w.pop(0)
        if not w:                       # Praefix allein
            continue
        ins, args = w[0], ' '.join(w[1:])
        if ins in known and not bad_operands(cpu, ins, args):
            continue
        if any(fnmatch.fnmatchcase(sym, s) and
               any(fnmatch.fnmatchcase(ins, i) for i in il)
               for s, il in allow):
            continue
        found.setdefault((member, sym, ins), [0, m.group(1), text])[0] += 1
    return p.wait(), count, found


ap = argparse.ArgumentParser(description='zu neue CPU-Befehle finden')
ap.add_argument('--cpu', choices=CPUS, default='i486')
ap.add_argument('--allow', action='append', default=[], metavar='DATEI')
ap.add_argument('--skip-section', action='append', default=[], metavar='NAME')
ap.add_argument('--objdump', default='objdump')
ap.add_argument('files', nargs='+')
a = ap.parse_args()
allow = [r for f in a.allow for r in load_allow(f)]
rc = 0
for f in a.files:
    err, count, found = check(f, a.cpu, allow, set(a.skip_section), a.objdump)
    if err or not count:
        print(f'cpucheck: {f}: kein pruefbarer Code', file=sys.stderr)
        rc = 2
        continue
    for (member, sym, ins), (n, adr, text) in found.items():
        where = f if member == f else f'{f}({member})'
        print(f'{where}: {sym}: {ins} ({n}x, zuerst {adr}: {text})')
    if found:
        rc = max(rc, 1)
    print(f'cpucheck: {f}: {count} Befehle, '
          f'{sum(v[0] for v in found.values())} zu neu fuer {a.cpu}')
sys.exit(rc)
