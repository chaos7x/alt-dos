#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Prueft den 7.x-Kernel in QEMU: Start von Diskette und Platte mit mehreren
# Prozessoren und Speichergroessen, dazu die Ausnahmen (selftest.c). Baut
# je Pruefung in ein eigenes Verzeichnis, build/k7 bleibt unberuehrt.
# QEMU ist nachsichtiger als der 486 - vor dem Commit dazu 86Box.
cd "$(dirname "$0")"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT

for t in MEM SCHED PROC DISK WRITE CRASH BREAK NULL TEXT UD STACK ""; do
    (K7OUT=$T/b$t ./build.sh ${t:+TEST=$t} >$T/bau$t 2>&1 || echo "$t" >>$T/kaputt) &
done
wait
if [ -s $T/kaputt ]; then
    t=$(head -1 $T/kaputt); echo "Bau TEST=$t gescheitert:"; cat "$T/bau$t"; exit 1
fi

F="-m32 -g -D_FILE_OFFSET_BITS=64 -O1 -w -fsanitize=address,undefined -fno-sanitize=alignment -funsigned-char"
for f in chk/ntfs.c utf.c; do           # Pruefkern fuer NTFS: Quellen des Kernels
    n=${f##*/}
    gcc $F -fno-builtin -Ihost -Iinclude -Ix86 -I$T/b -I. -Ichk -c $f -o $T/chk${n%.c}.o || exit 1
done
gcc $F -fexec-charset=CP437 -Ifapi -Iinclude -Ichk -I$T/b -include atver.h -o $T/chkhost chk/host.c \
    chk/kind.c chk/fat.c chk/scan.c chk/mini.c chk/uhpfs.c chk/uext.c $T/chkntfs.o $T/chkutf.o || exit 1
gcc -m32 -g -O1 -w -fsanitize=address,undefined -fno-sanitize=alignment -funsigned-char \
    -fno-builtin -Ihost -Iinclude -Ix86 -I$T/b -I. -o $T/ntfshost ntfshost.c cache.c file.c \
    fs.c utf.c ntfs.c || exit 1
gcc -m32 -g -O1 -w -fsanitize=address,undefined -fno-sanitize=alignment -funsigned-char \
    -fno-builtin -Ihost -Iinclude -Ix86 -I$T/b -I. -DHOST_EXT -o $T/exthost ntfshost.c cache.c \
    file.c fs.c utf.c ext.c || exit 1
gcc -m32 -g -O1 -w -fsanitize=address,undefined -fno-sanitize=alignment -funsigned-char \
    -fno-builtin -Ihost -Iinclude -Ix86 -I$T/b -I. -DHOST_HPFS -o $T/hpfshost ntfshost.c cache.c \
    file.c fs.c utf.c hpfs.c || exit 1
gcc -D_FILE_OFFSET_BITS=64 -O2 -g -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined \
    -fno-sanitize=alignment -Ifmt -Iinclude -Ihost -Ix86 -I$T/b -I. -o $T/fmthost fmt/host.c fmt/mkfat.c \
    fmt/mkntfs.c utf.c || exit 1
# Netz (net/): beide Enden ueber ein Kabel, das verliert, vertauscht, verfaelscht
gcc -m32 -g -O1 -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-pointer-to-int-cast \
    -fsanitize=address,undefined -fno-sanitize=alignment -funsigned-char -fno-builtin -Ihost \
    -Iinclude -Ix86 -I. -I$T/b -o $T/nethost nethost.c || exit 1
$T/nethost 20 1 || exit 1
# die Rechenkerne in 32 Bit gegen die Fassung der 6.x
for v in "" "-DCRYPT_C32 fapi/crypt32.c" "-DCRYPT_C32 -DAES_SOFT fapi/crypt32.c"; do
    gcc -m32 -no-pie -O2 -w -DCRYPTO_HOST -I../apps -o $T/kryptest ../tools/cryptotest.c \
        ../apps/crypto.c $v && $T/kryptest >$T/krypt${v:+32} || exit 1
    cmp $T/krypt $T/krypt${v:+32} || exit 1
done
gcc -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -o $T/hidhost ../tests/chip/hidtest.c && $T/hidhost || exit 1
# CONVERT (conv/): wie AUTOCONV, aber Laufwerk = Datei
mkdir -p $T/cv
S="-m32 -g -O1 -w -fsanitize=address,undefined -fno-sanitize=alignment -funsigned-char -fno-pie -fno-builtin -D_FILE_OFFSET_BITS=64"
for f in fat hpfs ext ntfs cache utf fs conv/kern conv/conv fmt/mkfat fmt/mkntfs chk/ntfs; do
    echo "gcc $S -DCONVERT -Ihost -Iinclude -Ix86 -I$T/b -Ifmt -Ichk -I. -Iconv -c $f.c -o $T/cv/${f//\//_}.o"
done > $T/cv/l
for f in chk/fat chk/scan chk/uhpfs chk/uext chk/kind conv/dos conv/host; do
    echo "gcc $S -Ifapi -Iinclude -I$T/b -Ichk -Iconv -include atver.h -c $f.c -o $T/cv/${f//\//_}.o"
done >> $T/cv/l
xargs -P4 -d '\n' -n1 sh -c < $T/cv/l || exit 1
objcopy --keep-global-symbol=chk_ntfs $T/cv/chk_ntfs.o
gcc -no-pie $S $T/cv/*.o -o $T/convhost || exit 1
export CHKHOST=$T/chkhost
python3 mkdisk.py $T/bDISK/atdos7-hd.img $T/p >/dev/null || exit 1
cmp -s $T/bDISK/wtest.elf $T/bWRITE/wtest.elf || { echo "WTEST ungleich"; exit 1; }
cp $T/p/d0.img $T/bDISK/atdos7-hd.img
P0="-drive file=$T/p/d0.img,format=raw,index=0,snapshot=on"
P1="-drive file=$T/p/d1.img,format=raw,snapshot=on,index"
# dieselben ohne Anschluss: p0, p1
N0="-drive file=$T/p/d0.img,format=raw,if=none,id=p0,snapshot=on"
N1="-drive file=$T/p/d1.img,format=raw,if=none,id=p1,snapshot=on"

# statt des BIOS die UEFI-Firmware (x64)
O=/usr/share/OVMF/OVMF; V="if=pflash,format=raw"
UEFI="-drive $V,readonly=on,file=${O}_CODE_4M.fd -drive $V,snapshot=on,file=${O}_VARS_4M.fd"
[ -f ${O}_CODE_4M.fd ] || { echo "Es fehlt OVMF (Paket ovmf)"; exit 1; }

# lauf NAME TEST "erwarteter Text" fd|hd|uefi [qemu-Schalter]
nr=0
lauf() {
    nr=$((nr+1)); lauf1 $nr "$@" &
    [ $((nr % 4)) != 0 ] || wait
}
lauf1() {
    local n=$1 name=$2 bau=$3 want=$4 dev=$5 if=ide q i ende r=FEHLER L=$T/log$1 qemu=i386; shift 5
    [ $dev = fd ] && if=floppy
    [ $dev = uefi ] && { dev=hd; qemu=x86_64; set -- $UEFI "$@"; }
    : > $L
    qemu-system-$qemu -display none -net none -no-reboot -debugcon file:$L \
        -drive file=$T/b$bau/atdos7-$dev.img,format=raw,if=$if,snapshot=on \
        "$@" >$T/qemu$n 2>&1 &
    q=$!
    for i in $(seq 240); do
        sleep 0.25
        ende=; grep -q "^System angehalten\|: Ende$" $L && ende=1
        iconv -f CP437 -t UTF-8 $L | grep -q -- "$want" && { r=ok; break; }
        [ -z "$ende" ] || break         # fertig, aber nicht wie erwartet
        kill -0 $q 2>/dev/null || break
    done
    kill $q 2>/dev/null; wait $q 2>/dev/null
    printf '  %-7s %s\n' $r "$name" >$T/erg$(printf %02d $n)
    [ $r = ok ] || { cat $T/qemu$n; iconv -f CP437 -t UTF-8 $L | tail -12; } \
        >>$T/erg$(printf %02d $n)
}

M="TEST MEM: .* 0 Fehler, OK"
lauf "486, 2 MB"                    MEM "$M" fd -cpu 486 -m 2
lauf "486, 32 MB"                   MEM "$M" fd -cpu 486 -m 32
lauf "486, 32 MB, Platte"           MEM "$M" hd -cpu 486 -m 32
lauf "Pentium, 64 MB (PSE)"         MEM "$M" fd -cpu pentium -m 64
lauf "Pentium II, 256 MB (PSE, PGE)" MEM "$M" fd -cpu pentium2 -m 256
lauf "Pentium II, 3 GB (Grenze 1.792 MB)" MEM "$M" hd -cpu pentium2 -m 3072
lauf "q35, qemu64, 128 MB"          MEM "$M" fd -M q35 -m 128
lauf "UEFI, 3 GB (Grenze 1.792 MB)"  MEM "$M" uefi -m 3072
S="TEST SCHED: 0 Fehler, OK"
lauf "Threads, 486, 2 MB"           SCHED "$S" fd -cpu 486 -m 2
lauf "Threads, 486, 32 MB"          SCHED "$S" fd -cpu 486 -m 32
lauf "Threads, Pentium II, 256 MB"  SCHED "$S" hd -cpu pentium2 -m 256
wait
P="TEST PROC: 0 Fehler, OK"
lauf "Programme, 486, 2 MB"         PROC "$P" fd -cpu 486 -m 2
lauf "Programme, 486, 32 MB"        PROC "$P" fd -cpu 486 -m 32
lauf "Programme, Pentium II, 256 MB" PROC "$P" hd -cpu pentium2 -m 256
lauf "Programme, UEFI, 256 MB"      PROC "$P" uefi -m 256
wait                                    # Zeitmessung: nichts nebenher
D="TEST DISK: 0 Fehler, OK"
lauf "Platten, 486, 2 MB"           DISK "$D" fd -boot a -cpu 486 -m 2 $P0 $P1=1
lauf "Platten, 486, 16 MB"          DISK "$D" fd -boot a -cpu 486 -m 16 $P0 $P1=1
lauf "Platten, zweiter Kanal, Pentium II" DISK "$D" fd -boot a -cpu pentium2 -m 256 $P0 $P1=2
lauf "Platten, Start von C:"        DISK "$D" hd -cpu 486 -m 8 $P1=1
wait
lauf "Platten, virtio-blk, 486, 2 MB" DISK "$D" fd -boot a -cpu 486 -m 2 $N0 $N1 \
    -device virtio-blk-pci,drive=p0 -device virtio-blk-pci,drive=p1
lauf "Platten, virtio-blk alt und virtio-scsi" DISK "$D" fd -boot a -m 64 $N0 $N1 \
    -device virtio-blk-pci,drive=p0,disable-modern=on -device virtio-scsi-pci -device scsi-hd,drive=p1
lauf "Platten, AHCI, q35"           DISK "$D" hd -M q35 -m 64 $N1 \
    -device ide-hd,drive=p1,bus=ide.1
lauf "Platten, UEFI, Register ueber 4 GB" DISK "$D" uefi -M q35 -m 256 $N1 \
    -device pcie-root-port,id=rp -device virtio-blk-pci,drive=p1,bus=rp
lauf "Platten, UEFI, Start von der zweiten" DISK "$D" uefi -M q35 -m 256 $N1 \
    -device virtio-blk-pci,drive=p1
wait
lauf "INT3 laeuft weiter"       BREAK "TEST BREAK: Ende" fd -cpu 486
lauf "Lesen ueber Nullzeiger"   NULL "Lesen auf Adresse 00001234, Seite nicht" fd -cpu 486
lauf "Kernelcode ist geschuetzt" TEXT "Schreiben auf Adresse .*, Seite gesch" fd -cpu 486
lauf "Ungueltiger Befehl"       UD "ltiger Befehl (Ausnahme 6" fd -cpu 486
lauf "Stapelueberlauf"          STACK "Doppelfehler (Ausnahme 8" fd -cpu 486
lauf "normaler Bau"             "" "^HELP zeigt" fd -cpu 486 -m 32
lauf "ohne IDE (q35)"           "" "^HELP zeigt" fd -M q35 -m 64
lauf "UEFI, q35, 5 GB, 1920x1080" "" "^HILFE zeigt" uefi -M q35 -m 5120 -vga none -device VGA,xres=1920,yres=1080
wait
# Skript mit eigener Auswertung: py NAME skript ...
py() {
    nr=$((nr+1)); py1 $nr "$@" &
    [ $((++nebenher % 4)) != 0 ] || wait
}
py1() {
    local n=$1 name=$2 r=FEHLER; shift 2
    python3 "$@" >$T/py$n 2>&1 && r=ok
    { printf '  %-7s %s\n' $r "$name"; [ $r = ok ] || cat $T/py$n; } >$T/erg$(printf %02d $n)
}
py "CMD und Werkzeuge, 486, 2 MB"       cmdtest.py $T/b -cpu 486 -m 2 -M pc,acpi=off
py "Stapelsprache, Verlauf, DIR in Farbe"  stapeltest.py $T/b -cpu 486 -m 2
py "CMD und Werkzeuge, Pentium II"      cmdtest.py $T/b -cpu pentium2 -m 256
py "Sitzungen, 486, 8 MB"             sesstest.py $T/b -cpu 486 -m 8
py "Task-Manager, KILL, 486, 2 MB"      tasktest.py $T/b -cpu 486 -m 2
py "Task-Manager, KILL, Pentium II"     tasktest.py $T/b -cpu pentium2 -m 256
py "CMD und Werkzeuge, UEFI"            cmdtest.py $T/b -uefi -m 128
py "Sitzungen, UEFI"                    sesstest.py $T/b -uefi -m 128
py "Task-Manager, KILL, UEFI"           tasktest.py $T/b -uefi -m 128
W=$T/bWRITE/atdos7-fd.img
py "CONFIG.SYS: F5, F8, 6.x, fehlerhaft" starttest.py $T/b -cpu 486 -m 8
py "Befehlszeile, defekte Sektoren"     shelltest.py $T/b $T/p -cpu 486 -m 8
py "Schreiben, 486, 2 MB, fsck.fat"     writetest.py voll $W $T/p -cpu 486 -m 2
py "Schreiben, Pentium II, 256 MB"      writetest.py voll $W $T/p -cpu pentium2 -m 256
py "Schreiben, defekter Sektor"         writetest.py defekt $W $T/p -cpu 486 -m 8
py "Schreiben, IDE ohne DMA"            writetest.py voll $W $T/p -M isapc -cpu 486 -m 8
py "Schreiben, IDE ohne DMA, defekter Sektor" writetest.py defekt $W $T/p -M isapc -cpu 486 -m 8
for b in blk scsi ahci ncr nvme; do
    py "Schreiben, $b, fsck.fat"            writetest.py voll $W $T/p -bus=$b -m 64
    py "Schreiben, $b, defekter Sektor"     writetest.py defekt $W $T/p -bus=$b -m 16
    py "Lesen, $b, defekte Sektoren"        shelltest.py $T/b $T/p -bus=$b -m 16
done
py "CMD und Werkzeuge, UEFI, virtio-scsi, q35" cmdtest.py $T/b -uefi -bus=scsi -M q35 -m 128
py "CMD und Werkzeuge, UEFI, AHCI"      cmdtest.py $T/b -uefi -bus=ahci -m 128
py "Pruefkern, gezielte Schaeden"       chktest.py $T/chkhost faelle
py "Pruefkern, /R, defekte Sektoren"    chktest.py $T/chkhost defekt
for i in 1 2 3; do
    py "Pruefkern, 300 zufaellige Schaeden" chktest.py $T/chkhost zufall 300 $((RANDOM * 1000))
done
py "HPFS, ext2 bis ext4 anlegen"         chkfstest.py $T/chkhost anlegen
for i in 1 2 3; do
    py "HPFS, ext2 bis ext4, 100 zufaellige Schaeden" chkfstest.py $T/chkhost schaden 100 $((RANDOM * 1000))
done
py "AUTOCHK und CHKDSK, 486, 2 MB"      chkboot.py $T/b -cpu 486 -m 2
py "AUTOCHK und CHKDSK, AHCI"           chkboot.py $T/b -bus=ahci -m 64
py "Formatierkern, 117 Laufwerke"       fmttest.py $T/fmthost $T/chkhost
py "FORMAT, LABEL, SYS, 486, 2 MB"      fmtboot.py $T/b -cpu 486 -m 2
py "FORMAT, LABEL, SYS, UEFI"           fmtboot.py $T/b -uefi -m 128
py "FORMAT, LABEL, SYS, AHCI"           fmtboot.py $T/b -bus=ahci -m 64
py "FORMAT, LABEL, SYS, NCR 53C8xx"      fmtboot.py $T/b -bus=ncr -m 16
py "FORMAT, LABEL, SYS, NVMe"           fmtboot.py $T/b -bus=nvme -m 64
for f in hpfs ext2 ext3 ext4; do
    py "Start von $f, 486"              fsboot.py $T/b $f -cpu 486 -m 4
    py "Start von $f, UEFI"             fsboot.py $T/b $f -uefi -m 128
done
py "NVMe, UEFI, q35, CMD und Werkzeuge" cmdtest.py $T/b -uefi -bus=nvme -M q35 -m 128
py "Platte ueber 128 GB, IDE, 486"      bigtest.py $T/b -cpu 486 -m 4
py "Platte ueber 2 TB, GPT, NVMe"       bigtest.py $T/b -gpt -bus=nvme -m 64
py "Platte ueber 2 TB, GPT, AHCI"       bigtest.py $T/b -gpt -bus=ahci -m 64
py "Sektoren zu 4 KB, VirtIO"          sectest.py $T/b -bus=blk -m 32
py "Sektoren zu 4 KB, GPT, NVMe"       sectest.py $T/b -gpt -bus=nvme -m 32
py "Sektoren zu 4 KB, USB"             sectest.py $T/b -bus=usb -m 32
py "Sektoren zu 2 KB, SCSI"            sectest.py $T/b -bus=scsi -sek=2048 -m 32
py "Sektoren zu 4 KB, Start von NTFS"  sectest.py $T/b -start=ntfs -bus=scsi -uefi -m 128
py "Sektoren zu 4 KB, Start von FAT32" sectest.py $T/b -start=fat32 -bus=nvme -uefi -M q35 -m 128
py "SETUP, FDISK, 486"                  setuptest.py $T/b -cpu 486 -m 4
py "SETUP, FDISK, UEFI"                 setuptest.py $T/b -uefi -m 128
py "CFDISK, 486, 4 MB"                  cfdisktest.py $T/b -cpu 486 -m 4
py "CFDISK, UEFI"                       cfdisktest.py $T/b -uefi -m 128
py "SETUP, FDISK, AHCI"                 setuptest.py $T/b -bus=ahci -m 64
py "Diskette und CD, 486, IDE"          cdtest.py $T/b -cpu 486 -m 4
py "Diskette und CD, VirtIO-SCSI"       cdtest.py $T/b -bus=scsi -m 64
py "Diskette und CD, AHCI"              cdtest.py $T/b -bus=ahci -m 64
py "Diskette und CD, NCR 53C8xx"        cdtest.py $T/b -bus=ncr -m 16
py "SETUP von CD, 486"                  cdboot.py $T/b -cpu 486 -m 4
py "SETUP von CD, UEFI, AHCI"           cdboot.py $T/b -uefi -bus=ahci -m 128
py "SETUP von CD, VirtIO-SCSI, FAT32"   cdboot.py $T/b -bus=scsi --mb=700 -m 64
py "SETUP von CD, HPFS, 486"            cdboot.py $T/b -fs=3 -cpu 486 -m 4
py "SETUP von CD, ext3, UEFI"           cdboot.py $T/b -fs=5 -uefi -m 128
py "Netz, RTL8139, 486, 2 MB"           nettest.py $T/b -nic=rtl8139 -cpu 486 -m 2
py "Netz, PRO/100, UEFI"                nettest.py $T/b -nic=e100 -uefi -m 128
py "Netz, PCnet"                        nettest.py $T/b -nic=pcnet
py "Netz, Tulip, 486, 4 MB"             nettest.py $T/b -nic=tulip -cpu 486 -m 4
py "Netz, PRO/1000, UEFI"               nettest.py $T/b -nic=e1000 -uefi -m 128 -cpu max
py "Netz, VMXNET3"                      nettest.py $T/b -nic=vmxnet3 -m 64
py "Netz, VMXNET3, Verlust"             nettest.py $T/b -nic=vmxnet3 -m 16 -verlust
py "Netz, NE2000 PCI, Paketverlust"     nettest.py $T/b -nic=ne2k -verlust
py "Netz, NE2000 ISA, 486"              nettest.py $T/b -nic=ne2k-isa -cpu 486 -m 4
py "Netz, VirtIO"                       nettest.py $T/b -nic=virtio
py "Netz, VirtIO alt, Paketverlust"     nettest.py $T/b -nic=virtio-alt -verlust
py "USB, UHCI, 486, 2 MB"               usbtest.py $T/b uhci -cpu 486 -m 2
py "USB, OHCI, hinter einem Hub"        usbtest.py $T/b ohci -hub -cpu 486 -m 4
py "USB, EHCI mit Begleitern"           usbtest.py $T/b ehci
py "USB, xHCI, UEFI"                    usbtest.py $T/b xhci -uefi -m 128
py "USB, xHCI (NEC), hinter einem Hub"  usbtest.py $T/b nec -hub -m 16
py "USB, UHCI, Start vom Stick, 486"    usbtest.py $T/b uhci -start -cpu 486 -m 4
py "USB, OHCI, Start vom Stick, Hub"    usbtest.py $T/b ohci -start -hub
py "USB, xHCI, Start vom Stick, UEFI"   usbtest.py $T/b xhci -start -uefi -m 128
py "Fenster, PS/2-Maus"                 guitest.py $T/b -m 32
py "Fenster, USB-Maus, 486"             guitest.py $T/b -maus=usb -cpu 486 -m 4
py "Fenster, USB-Tablett, UEFI"         guitest.py $T/b -maus=tablett -uefi -m 128
py "Fenster, VirtIO-Grafik"             guitest.py $T/b -m 32 -vga virtio
py "Fenster, Cirrus, 16 Bit"            guitest.py $T/b -m 32 -vga cirrus
py "Fenster, VMware SVGA II"            guitest.py $T/b -m 32 -vga vmware
py "Programm-Manager, 486, 4 MB"        pmtest.py $T/b -maus=usb -cpu 486 -m 4
py "Programm-Manager, UEFI"             pmtest.py $T/b -maus=tablett -uefi -m 128
py "Gruppen und Textfenster, 486, 4 MB" grptest.py $T/b -maus=usb -cpu 486 -m 4
py "Gruppen und Textfenster, UEFI"      grptest.py $T/b -maus=tablett -uefi -m 128
if [ -d "${ALT6:-}" ]; then             # Programme der 6.x (docs/FAPI16-7X.md)
    py "FAPI16, Text"                   fapi16test.py $T/b $ALT6 text
    py "FAPI16, Fenster, 486, 4 MB"     fapi16test.py $T/b $ALT6 fenster -cpu 486 -m 4
fi
py "Datei-Manager und Editor, 486, 4 MB" filetest.py $T/b -maus=usb -cpu 486 -m 4
py "Datei-Manager und Editor, UEFI"     filetest.py $T/b -maus=tablett -uefi -m 128
py "Auswerfen, Stick und CD, 486, 8 MB"  ejecttest.py $T/b -cpu 486 -m 8
py "Programme der 6.x, 486, 4 MB"       apptest.py $T/b -maus=usb -cpu 486 -m 4
py "Programme der 6.x, UEFI"            apptest.py $T/b -maus=tablett -uefi -m 128
py "Terminal, 486, 4 MB"                termtest.py $T/b -maus=usb -cpu 486 -m 4
py "Terminal, UEFI"                     termtest.py $T/b -maus=tablett -uefi -m 128
py "Systemsteuerung, 486, 4 MB"         ctltest.py $T/b -maus=usb -cpu 486 -m 4
py "Systemsteuerung, UEFI"              ctltest.py $T/b -maus=tablett -uefi -m 128
py "Seiten der Systemsteuerung, 486"    pagetest.py $T/b -maus=usb -cpu 486 -m 4
py "Seiten der Systemsteuerung, UEFI"   pagetest.py $T/b -maus=tablett -uefi -m 128
py "Drucken, 486, 4 MB"                 printtest.py $T/b -maus=usb -cpu 486 -m 4
py "Drucker an USB, UHCI, 486"          lpttest.py $T/b usb uhci -cpu 486 -m 4
py "Drucker an USB und LPT1, OHCI"      lpttest.py $T/b usb ohci -par
py "Drucker an USB, EHCI"               lpttest.py $T/b usb ehci
py "Drucker an USB und LPT1, xHCI"      lpttest.py $T/b usb xhci -par
py "Drucker an USB, xHCI (NEC)"         lpttest.py $T/b usb nec
py "Drucker im Netz"                    lpttest.py $T/b netz
py "Drucken, UEFI"                      printtest.py $T/b -maus=tablett -uefi -m 128
py "Hilfe, 486, 4 MB"                   helptest.py $T/b -maus=usb -cpu 486 -m 4
py "Hilfe, UEFI"                        helptest.py $T/b -maus=tablett -uefi -m 128
py "Ton: Sound Blaster 16, 486, 4 MB"   soundtest.py $T/b -karte=sb16 -cpu 486 -m 4
py "Ton: AC'97"                         soundtest.py $T/b -karte=ac97
py "Ton: ES1370"                        soundtest.py $T/b -karte=es1370
py "Ton: HD Audio, UEFI"                soundtest.py $T/b -karte=ich9 -uefi -m 128
py "Ton: AdLib, 486"                    soundtest.py $T/b -karte=adlib -cpu 486 -m 4
py "Ton: keine Karte"                   soundtest.py $T/b -karte=keine
if command -v pulseaudio pacat > /dev/null; then
py "Aufnahme: AC'97, 486, 4 MB"         rectest.py $T/b -karte=ac97 -cpu 486 -m 4
py "Aufnahme: ES1370"                   rectest.py $T/b -karte=es1370
py "Aufnahme: HD Audio, UEFI"           rectest.py $T/b -karte=hda -uefi -m 128
py "Klangrecorder, 486, 4 MB"           recui.py $T/b -maus=usb -cpu 486 -m 4
py "Klangrecorder, UEFI"                recui.py $T/b -maus=tablett -uefi -m 128 -karte=AC97
else echo "Aufnahme: uebersprungen, braucht pulseaudio und pulseaudio-utils"; fi
py "Klaenge der Oberflaeche, 486, 4 MB" soundui.py $T/b -maus=usb -cpu 486 -m 4 -karte=sb16
py "Klaenge der Oberflaeche, UEFI"     soundui.py $T/b -maus=tablett -uefi -m 128
py "Medienwiedergabe, 486, 4 MB"        mediatest.py $T/b -maus=usb -cpu 486 -m 4
py "Medienwiedergabe, UEFI"             mediatest.py $T/b -maus=tablett -uefi -m 128
if command -v ffmpeg >/dev/null && [ -s $T/b/codec/mp3.cod ]; then       # Watcom
    py "Medien-Bibliothek, 486, 32 MB"  medlibtest.py $T/b $T/b/codec -nur=T1,T2,T3,T7,T8 -cpu 486 -m 32
    py "Medien-Bibliothek"              medlibtest.py $T/b $T/b/codec -nur=T4,T5,T6,T9
    py "Verdichteter Ton, 486, 16 MB"   deksnd.py $T/b $T/b/codec -cpu 486 -m 16
    py "Vorschaubilder"                 thumbtest.py $T/b
    py "Vorschaubilder, 486, 16 MB"     thumbtest.py $T/b -maus=usb -cpu 486 -m 16
    py "Medienplayer"                   playertest.py $T/b $T/b/codec
    py "Medienplayer, 486, 16 MB"       playertest.py $T/b $T/b/codec -maus=usb -cpu 486 -m 16
    py "Medienplayer, Cirrus, 16 Bit"   playertest.py $T/b $T/b/codec -vga cirrus
    py "Medienplayer, UEFI, VirtIO"     playertest.py $T/b $T/b/codec -maus=tablett -uefi -vga virtio
fi
py "Diagnose, 486, 4 MB"                 devtest.py $T/b -teile=alt -maus=usb -cpu 486 -m 4
py "Diagnose, UEFI"                      devtest.py $T/b -teile=neu -maus=tablett -uefi -m 128
py "Geräte-Manager, 486, 4 MB"          devmgrtest.py $T/b -teile=alt -maus=usb -cpu 486 -m 4
py "Geräte-Manager, UEFI"                devmgrtest.py $T/b -teile=neu -maus=tablett -uefi -m 128
py "Festplatten-Manager, 486, 4 MB"     diskmantest.py $T/b -maus=usb -cpu 486 -m 4
py "Festplatten-Manager, GPT, UEFI"     diskmantest.py $T/b -gpt -maus=tablett -uefi -m 128
py "Makrorecorder, 486, 4 MB"           macrotest.py $T/b -maus=usb -cpu 486 -m 4
py "Makrorecorder, UEFI"                macrotest.py $T/b -maus=tablett -uefi -m 128
py "Spiele und Zubehör, 486, 4 MB"      osftest.py $T/b -maus=usb -cpu 486 -m 4
py "Spiele und Zubehör, UEFI"           osftest.py $T/b -maus=tablett -uefi -m 128
py "DOS-Box, 486, 4 MB"                 boxtest.py $T/b -cpu 486 -m 4
py "DOS-Box, UEFI"                      boxtest.py $T/b -uefi -m 128
py "Nachrichten, NET SEND und POPUP"    msgtest.py $T/b
if command -v smbd >/dev/null; then     # Paket samba
py "Netzlaufwerke, 486, 4 MB, SMB 2.1"  smbtest.py $T/b -kurz -nic=rtl8139 -cpu 486 -m 4 -smb=SMB2_10
py "Netzlaufwerke, UEFI, verschluesselt" smbtest.py $T/b -kurz -nic=e100 -uefi -m 128 -krypt -cpu max
py "Netzlaufwerke, tap"                 smbtest.py $T/b -kurz -tap -nic=e100 -m 64
py "Netzlaufwerke, Server weg"          smbtest.py $T/b -abbruch
else echo "Netzlaufwerke nicht geprueft: Paket samba fehlt"; fi
py "12-mal mittendrin ausgeschaltet"    writetest.py absturz $T/bCRASH/atdos7-fd.img $T/p 12 -cpu 486 -m 8
py "12-mal ausgeschaltet, virtio-blk"   writetest.py absturz $T/bCRASH/atdos7-fd.img $T/p 12 -bus=blk -m 16
# HPFS und ext: schreiben, ausschalten, lesen (hpfsck.py, e2fsck, fsck.exfat)
W1="$T/bWRITE/wtest.elf $T/bWRITE/atdos7-fd.img"; W2="$T/bCRASH/wtest.elf $T/bCRASH/atdos7-fd.img"
py "HPFS schreiben, 486, 4 MB"            fstest.py voll hpfs $W1 -cpu 486 -m 4
py "HPFS schreiben, AHCI"                 fstest.py voll hpfs $W1 -bus=ahci -m 64
py "ext2 schreiben, 486, 4 MB"            fstest.py voll ext2 $W1 -cpu 486 -m 4
py "ext2 schreiben, 4-KB-Bloecke"         fstest.py voll ext2 $W1 -kb=4 -m 64
py "ext3 schreiben, 486, 4 MB"            fstest.py voll ext3 $W1 -cpu 486 -m 4
py "ext3 schreiben, 4-KB-Bloecke, virtio" fstest.py voll ext3 $W1 -kb=4 -bus=blk -m 64
py "ext4 schreiben, 486, 4 MB"            fstest.py voll ext4 $W1 -cpu 486 -m 4
py "ext4 schreiben, 4-KB-Bloecke, AHCI"   fstest.py voll ext4 $W1 -kb=4 -bus=ahci -m 64
py "ext4 schreiben, Zufall, 68 Laeufe"    ext4test.py $T/exthost $T/chkhost
py "HPFS bis zum letzten Sektor voll"    hpfsvoll.py $T/hpfshost 150
py "HPFS, 6-mal ausgeschaltet"            fstest.py absturz hpfs $W2 6 -m 16
py "ext2, 6-mal ausgeschaltet"            fstest.py absturz ext2 $W2 6 -m 16
py "ext3, 6-mal ausgeschaltet"            fstest.py absturz ext3 $W2 6 -m 16
py "ext3, 6-mal ausgeschaltet, virtio"    fstest.py absturz ext3 $W2 6 -kb=4 -bus=blk -m 16
py "ext4, 6-mal ausgeschaltet"            fstest.py absturz ext4 $W2 6 -m 16
py "ext4, 6-mal ausgeschaltet, virtio"    fstest.py absturz ext4 $W2 6 -kb=4 -bus=blk -m 16
for a in ext4 ext4gross ext3log exfat; do
    py "$a lesen"                         fsread.py $T/b $a -cpu 486 -m 8
done
py "CONVERT, alle Paare, Strom weg"     convtest.py $T/convhost $((RANDOM * 10))
for a in NTFS HPFS EXT2 EXT4 FAT32; do
    py "CONVERT nach $a, 486, 4 MB"     convboot.py $T/b $T/convhost $a -cpu 486 -m 4
done
py "CONVERT nach EXT4, MBR und GPT"     convboot.py $T/b $T/convhost EXT4 -gross -m 8
py "CONVERT, UEFI"                      convboot.py $T/b $T/convhost NTFS -uefi -m 128
if command -v ntfs-3g >/dev/null && [ -c /dev/fuse ]; then      # Paket ntfs-3g
py "NTFS, 6 Laufwerke, 60 Schaeden" ntfstest.py $T/ntfshost 60
py "NTFS formatieren, 9 Groessen"      fmtntfs.py $T/fmthost $T/chkhost $T/ntfshost
py "NTFS pruefen, 400 Schaeden"        chkntfs.py $T/chkhost $T/fmthost $T/ntfshost 400 $((RANDOM * 1000))
py "NTFS reparieren, Strom weg"        chkntfs.py $T/chkhost $T/fmthost $T/ntfshost -strom 200 $((RANDOM * 1000))
py "NTFS lesen, 486, 8 MB"              fsread.py $T/b ntfs -cpu 486 -m 8
py "NTFS lesen, 512-Byte-Cluster, AHCI" fsread.py $T/b ntfs512 -bus=ahci -m 64
py "NTFS schreiben, 486, 4 MB"          fstest.py voll ntfs $W1 -cpu 486 -m 4
py "NTFS schreiben, 512-Byte-Cluster"   fstest.py voll ntfs $W1 -kb=0 -bus=ahci -m 64
py "Start von ntfs, 486"                fsboot.py $T/b ntfs -cpu 486 -m 4
py "Start von ntfs, UEFI"               fsboot.py $T/b ntfs -uefi -m 128
py "Start von ntfs, 2600 MB"            fsboot.py $T/b ntfs -gross -m 32
py "NTFS, 6-mal ausgeschaltet"          fstest.py absturz ntfs $W2 6 -host=$T/ntfshost -m 16
py "NTFS, 6-mal ausgeschaltet, virtio"  fstest.py absturz ntfs $W2 6 -host=$T/ntfshost -kb=0 -bus=blk -m 16
else echo "NTFS nicht geprueft: Paket ntfs-3g oder FUSE fehlt"; fi
wait
cat $T/erg*
bad=$(grep -l '^  FEHLER' $T/erg* | wc -l)
echo "$((nr - bad)) ok, $bad Fehler"
[ $bad = 0 ]
