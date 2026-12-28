/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - Fern-Thunks fuer Kernelteile im zweiten Codesegment
 *
 * Code in KCODE2 kann nahe Funktionen des ersten Codesegments nicht
 * direkt rufen (anderes CS). Diese Huellen liegen im ersten Segment und
 * sind fern erreichbar. Neue Hilfen hier und in k2.h eintragen.
 */
#include "kern.h"
#include "mem.h"
void cp_hw(unsigned i);                 /* kernel.c */


unsigned long __far kf_get_ticks(void) { return get_ticks(); }
unsigned __far kf_proc_block(unsigned long id, unsigned t) { return proc_block(id, t); }
unsigned __far kf_proc_run(unsigned long id) { return proc_run(id); }
void __far kf_far_copy(unsigned ds, unsigned dof, unsigned ss, unsigned sof, unsigned n)
{
    far_copy(ds, dof, ss, sof, n);
}
unsigned __far kf_kseg_dma(unsigned bytes, unsigned long *lin) { return kseg_dma(bytes, lin); }
void __far kf_scratch_map(unsigned long b, unsigned l) { scratch_map(b, l); }
void __far kf_scratch2_map(unsigned long b, unsigned l) { scratch2_map(b, l); }
void __far kf_win_save(unsigned short *b) { win_save(b); }
void __far kf_win_restore(const unsigned short *b) { win_restore(b); }
void __far kf_zero_seg(unsigned sel, unsigned w) { zero_seg(sel, w); }
unsigned __far kf_mem_alloc(unsigned u) { return mem_alloc(u); }
void __far kf_mem_free(unsigned s, unsigned u) { mem_free(s, u); }
void __far kf_ldt_drop(int t, unsigned sel) { ldt_drop(t, sel); }
int __far kf_mem_is_free(unsigned a, unsigned b) { return mem_is_free(a, b); }
void __far kf_mem_reserve(unsigned a, unsigned b) { mem_reserve(a, b); }
void __far kf_vio_rehw(void) { vio_rehw(); }
int __far kf_kbd_get(void) { return kbd_get(); }
void __far kf_vio_kputs(int s, const char *t) { vio_kputs(s, t); }
void __far kf_kbd_flush(void) { kbd_flush(); }
unsigned kbd_mods(unsigned set);
unsigned __far kf_kbd_mods(unsigned set) { return kbd_mods(set); }

/* fat.c (FAT-Treiber in KTEXT2) */
int __far kf_blk_read(int dev, unsigned long lba) { return blk_read(dev, lba); }
int __far kf_blk_read_n(int dev, unsigned long lba, unsigned n) { return blk_read_n(dev, lba, n); }
int __far kf_blk_write(int dev, unsigned long lba) { return blk_write(dev, lba); }
void __far kf_blk_invalidate(void) { blk_invalidate(); }
int __far kf_blk_media(int dev) { return blk_media(dev); }
int __far kf_blk_nomedia(int dev) { return blk_nomedia(dev); }
unsigned __far kf_kseg_alloc(unsigned long bytes) { return kseg_alloc(bytes); }
void __far kf_blk_flush(void) { blk_flush(); }
void __far kf_set_desc(int i, unsigned long b, unsigned l, unsigned char a) { set_desc(i, b, l, a); }
void __far kf_cp_hw(unsigned i) { cp_hw(i); }
unsigned __far kf_mem_top(void) { return mem_top(); }
void __far kf_mem_take(unsigned u) { mem_take(u); }
