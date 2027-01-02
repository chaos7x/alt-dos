/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Lage des Kernels: physisch ab 1 MB, linear ab KBASE.
 *
 *   1 MB        .boot   Einsprung ohne Paging; danach unbenutzt und
 *                       ausgeblendet = Schutzseite unter dem Stapel
 *   + 4 KB      Stapel des Startwegs (4 KB)
 *   danach      Code und Konstanten (nur lesen), Startcode (wird nach dem
 *               Start freigegeben), Daten, BSS
 */
ENTRY(entry32)
KBASE = 0x80000000;     /* wie x86/hal_x86.h */

PHDRS
{
    boot  PT_LOAD FLAGS(5);
    stack PT_LOAD FLAGS(6);
    text  PT_LOAD FLAGS(5);
    init  PT_LOAD FLAGS(7);
    data  PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0x100000;
    .boot : { *(.boot) } :boot
    . = 0x101000 + KBASE;
    .stack (NOLOAD) : AT(ADDR(.stack) - KBASE) { *(.stack) } :stack
    . = ALIGN(4096);
    __text = .;
    .text : AT(ADDR(.text) - KBASE) { *(EXCLUDE_FILE(*grp_*.o) .text EXCLUDE_FILE(*grp_*.o) .text.*) } :text
    . = ALIGN(16);
    .rodata : AT(ADDR(.rodata) - KBASE) { *(EXCLUDE_FILE(*grp_*.o) .rodata EXCLUDE_FILE(*grp_*.o) .rodata.*) *(.ptab) } :text
    . = ALIGN(4096);
    /* mitgelieferte Programme, eigene Seiten: Prozesse sehen sie direkt */
    .progs : AT(ADDR(.progs) - KBASE) { *(.progs) } :text
    . = ALIGN(4096);
    /* Treiber, die frei werden, wenn es ihre Geraete nicht gibt (blk.c). Die
     * Gruppen bindet build.sh vor */
    __ahci_start = .;
    .ahci : AT(ADDR(.ahci) - KBASE) { *grp_ahci.o(.text .text.*) } :text
    .ahcid : AT(ADDR(.ahcid) - KBASE) { *grp_ahci.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __nvme_start = .;
    .nvme : AT(ADDR(.nvme) - KBASE) { *grp_nvme.o(.text .text.*) } :text
    .nvmed : AT(ADDR(.nvmed) - KBASE) { *grp_nvme.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __virtio_start = .;
    .virtio : AT(ADDR(.virtio) - KBASE) { *grp_virtio.o(.text .text.*) } :text
    .virtiod : AT(ADDR(.virtiod) - KBASE) { *grp_virtio.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __scsi_start = .;
    .scsi : AT(ADDR(.scsi) - KBASE) { *grp_scsi.o(.text .text.*) } :text
    .scsid : AT(ADDR(.scsid) - KBASE) { *grp_scsi.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __x54x_start = .;
    .x54x : AT(ADDR(.x54x) - KBASE) { *grp_x54x.o(.text .text.*) } :text
    .x54xd : AT(ADDR(.x54xd) - KBASE) { *grp_x54x.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __ncr_start = .;
    .ncr : AT(ADDR(.ncr) - KBASE) { *grp_ncr.o(.text .text.*) } :text
    .ncrd : AT(ADDR(.ncrd) - KBASE) { *grp_ncr.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __aic_start = .;
    .aic : AT(ADDR(.aic) - KBASE) { *grp_aic.o(.text .text.*) } :text
    .aicd : AT(ADDR(.aicd) - KBASE) { *grp_aic.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __net_start = .;
    .net : AT(ADDR(.net) - KBASE) { *grp_net.o(.text .text.*) } :text
    .netd : AT(ADDR(.netd) - KBASE) { *grp_net.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __tul_start = .;
    .tul : AT(ADDR(.tul) - KBASE) { *grp_tul.o(.text .text.*) } :text
    .tuld : AT(ADDR(.tuld) - KBASE) { *grp_tul.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __pcn_start = .;
    .pcn : AT(ADDR(.pcn) - KBASE) { *grp_pcn.o(.text .text.*) } :text
    .pcnd : AT(ADDR(.pcnd) - KBASE) { *grp_pcn.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __rhi_start = .;
    .rhi : AT(ADDR(.rhi) - KBASE) { *grp_rhi.o(.text .text.*) } :text
    .rhid : AT(ADDR(.rhid) - KBASE) { *grp_rhi.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __epi_start = .;
    .epi : AT(ADDR(.epi) - KBASE) { *grp_epi.o(.text .text.*) } :text
    .epid : AT(ADDR(.epid) - KBASE) { *grp_epi.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __dpm_start = .;
    .dpm : AT(ADDR(.dpm) - KBASE) { *grp_dpm.o(.text .text.*) } :text
    .dpmd : AT(ADDR(.dpmd) - KBASE) { *grp_dpm.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __e1k_start = .;
    .e1k : AT(ADDR(.e1k) - KBASE) { *grp_e1k.o(.text .text.*) } :text
    .e1kd : AT(ADDR(.e1kd) - KBASE) { *grp_e1k.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __vmx_start = .;
    .vmx : AT(ADDR(.vmx) - KBASE) { *grp_vmx.o(.text .text.*) } :text
    .vmxd : AT(ADDR(.vmxd) - KBASE) { *grp_vmx.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __ne2k_start = .;
    .ne2k : AT(ADDR(.ne2k) - KBASE) { *grp_ne2k.o(.text .text.*) } :text
    .ne2kd : AT(ADDR(.ne2kd) - KBASE) { *grp_ne2k.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __el3_start = .;
    .el3 : AT(ADDR(.el3) - KBASE) { *grp_el3.o(.text .text.*) } :text
    .el3d : AT(ADDR(.el3d) - KBASE) { *grp_el3.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __wd_start = .;
    .wd : AT(ADDR(.wd) - KBASE) { *grp_wd.o(.text .text.*) } :text
    .wdd : AT(ADDR(.wdd) - KBASE) { *grp_wd.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __el2_start = .;
    .el2 : AT(ADDR(.el2) - KBASE) { *grp_el2.o(.text .text.*) } :text
    .el2d : AT(ADDR(.el2d) - KBASE) { *grp_el2.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __usb_start = .;
    .usb : AT(ADDR(.usb) - KBASE) { *grp_usb.o(.text .text.*) } :text
    .usbd : AT(ADDR(.usbd) - KBASE) { *grp_usb.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __uhci_start = .;
    .uhci : AT(ADDR(.uhci) - KBASE) { *grp_uhci.o(.text .text.*) } :text
    .uhcid : AT(ADDR(.uhcid) - KBASE) { *grp_uhci.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __ohci_start = .;
    .ohci : AT(ADDR(.ohci) - KBASE) { *grp_ohci.o(.text .text.*) } :text
    .ohcid : AT(ADDR(.ohcid) - KBASE) { *grp_ohci.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __ehci_start = .;
    .ehci : AT(ADDR(.ehci) - KBASE) { *grp_ehci.o(.text .text.*) } :text
    .ehcid : AT(ADDR(.ehcid) - KBASE) { *grp_ehci.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __xhci_start = .;
    .xhci : AT(ADDR(.xhci) - KBASE) { *grp_xhci.o(.text .text.*) } :text
    .xhcid : AT(ADDR(.xhcid) - KBASE) { *grp_xhci.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __xhci_end = .;
    __disp_start = .;
    .disp : AT(ADDR(.disp) - KBASE) { *grp_disp.o(.text .text.*) } :text
    .dispd : AT(ADDR(.dispd) - KBASE) { *grp_disp.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __snd_start = .;
    .snd : AT(ADDR(.snd) - KBASE) { *grp_snd.o(.text .text.*) } :text
    .sndd : AT(ADDR(.sndd) - KBASE) { *grp_snd.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __sb_start = .;
    .sb : AT(ADDR(.sb) - KBASE) { *grp_sb.o(.text .text.*) } :text
    .sbd : AT(ADDR(.sbd) - KBASE) { *grp_sb.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __isa_start = .;
    .isa : AT(ADDR(.isa) - KBASE) { *grp_isa.o(.text .text.*) } :text
    .isad : AT(ADDR(.isad) - KBASE) { *grp_isa.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __ac97_start = .;
    .ac97 : AT(ADDR(.ac97) - KBASE) { *grp_ac97.o(.text .text.*) } :text
    .ac97d : AT(ADDR(.ac97d) - KBASE) { *grp_ac97.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __es_start = .;
    .es : AT(ADDR(.es) - KBASE) { *grp_es.o(.text .text.*) } :text
    .esd : AT(ADDR(.esd) - KBASE) { *grp_es.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __hda_start = .;
    .hda : AT(ADDR(.hda) - KBASE) { *grp_hda.o(.text .text.*) } :text
    .hdad : AT(ADDR(.hdad) - KBASE) { *grp_hda.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __cd_start = .;
    .cd : AT(ADDR(.cd) - KBASE) { *grp_cd.o(.text .text.*) } :text
    .cdd : AT(ADDR(.cdd) - KBASE) { *grp_cd.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __cd_end = .;
    /* Dateisysteme, die frei werden, wenn keine Partition sie braucht (fs.c) */
    __hpfs_start = .;
    .hpfs : AT(ADDR(.hpfs) - KBASE) { *grp_hpfs.o(.text .text.*) } :text
    .hpfsd : AT(ADDR(.hpfsd) - KBASE) { *grp_hpfs.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __ext_start = .;
    .ext : AT(ADDR(.ext) - KBASE) { *grp_ext.o(.text .text.*) } :text
    .extd : AT(ADDR(.extd) - KBASE) { *grp_ext.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __exfat_start = .;
    .exfat : AT(ADDR(.exfat) - KBASE) { *grp_exfat.o(.text .text.*) } :text
    .exfatd : AT(ADDR(.exfatd) - KBASE) { *grp_exfat.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __ntfs_start = .;
    .ntfs : AT(ADDR(.ntfs) - KBASE) { *grp_ntfs.o(.text .text.*) } :text
    .ntfsd : AT(ADDR(.ntfsd) - KBASE) { *grp_ntfs.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __ntfs_end = .;
    /* CONFIG.SYS lesen, PCI absuchen: wird frei, sobald der Befehlsinterpreter laeuft */
    __late_start = .;
    .late : AT(ADDR(.late) - KBASE) { *grp_late.o(.text .text.*) } :text
    .lated : AT(ADDR(.lated) - KBASE) { *grp_late.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __late_end = .;
    __init_start = .;
    .init : AT(ADDR(.init) - KBASE) { *(.init.text) *(.init.data) } :init
    . = ALIGN(4096);
    __init_end = .;
    .data : AT(ADDR(.data) - KBASE) { *(.data .data.*) } :data
    .bss : AT(ADDR(.bss) - KBASE) { *(.bss.page) *(.bss .bss.*) *(COMMON) } :data
    . = ALIGN(4096);
    __end = .;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
