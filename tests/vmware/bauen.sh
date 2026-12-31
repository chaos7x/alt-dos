# SPDX-License-Identifier: GPL-2.0-or-later
# bauen.sh QUELLE : QEMU 8.2 mit der Gegenstelle vmrpc_host.c bauen (nur
# i386-softmmu, etwa zwei Minuten). QUELLE = entpacktes qemu-8.2.x, ergibt
# (braucht libslirp-dev) QUELLE/b/qemu-system-i386; Start mit -L /usr/share/qemu (BIOS der Distribution)
set -e
H=$(cd "$(dirname "$0")" && pwd); cd "$1"
grep -q vmrpc_host hw/i386/vmport.c || sed -i "s|^static const MemoryRegionOps vmport_ops|#include \"$H/vmrpc_host.c\"\n&|; s|^    /\* Register some generic port commands \*/|    vr_register();\n&|" hw/i386/vmport.c
sed -i 's/^    VMPORT_ENTRIES\( = .*\)\?$/    VMPORT_ENTRIES = 128/' include/hw/i386/vmport.h
# dem Quellpaket von Debian fehlen die UEFI-Abbilder; hier unnoetig
for a in aarch64-code arm-code arm-vars i386-code i386-secure-code i386-vars x86_64-code x86_64-secure-code; do
    [ -f pc-bios/edk2-$a.fd.bz2 ] || : > pc-bios/edk2-$a.fd.bz2
done
mkdir -p b; cd b
[ -f build.ninja ] || ../configure --target-list=i386-softmmu --disable-docs --disable-tools --disable-guest-agent --disable-werror --without-default-features --enable-tcg --enable-pixman --enable-slirp --disable-install-blobs
ninja qemu-system-i386
