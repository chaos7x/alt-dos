/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Groessen aller Strukturen, die Programme, Treiber und Module mit dem
 * Kernel oder miteinander austauschen (docs/SDK-DDK.md). build.sh
 * uebersetzt die Datei mit -zp1, -zp2 (Vorgabe von Watcom), -zp4 und
 * -zp8: die Header legen die Packung selbst fest, eine Abweichung ist
 * ein Uebersetzungsfehler. Es entsteht nichts ausser der Pruefung.
 *
 * Eine Groesse hier aendert sich nur, wenn eine Struktur mit size/version
 * hinten waechst (docs/DDI.md, Regel 2); neue Strukturen eintragen.
 */
#include <i86.h>
#include "../../include/fapi_abi.h"
#include "../../include/drv.h"
#include "../../include/net.h"
#include "../../include/vdd.h"
#include "../../include/ifsmod.h"
#include "../../include/pdi.h"
#include "../../include/gdr.h"
#include "../../include/fx.h"
#include "../../include/usbddi.h"
#include "../../include/comddi.h"
#include "../../include/lptddi.h"
#include "../../include/guiproto.h"
#include "../../include/regproto.h"
#include "../../include/nbw.h"

#define G(t, n)     extern char groesse[sizeof(t) == (n) ? 1 : -1]

/* include/fapi_abi.h */
G(struct fapi_diskinfo, 26);
G(struct fapi_comcfg, 8);
G(struct fapi_sysinfo, 248);
G(struct fapi_drvinfo, 20);
G(struct fapi_joy, 10);
G(struct fapi_segdesc, 10);
G(struct fapi_xcpt_reg, 8);
G(struct fapi_w32mem, 10);
G(struct fapi_xcpt_info, 68);
G(struct fapi_procaddr, 42);
G(struct fapi_sem, 8);
G(struct fapi_muxsem, 72);
G(struct fapi_nppeek, 12);
G(struct fapi_nptrans, 10);
G(struct fapi_npcall, 14);
G(struct fapi_npstate, 24);
G(struct fapi_queue, 20);
G(struct fapi_prty, 6);
G(struct fapi_timer, 10);
G(struct fapi_power, 16);
G(struct fapi_cdaudio, 12);
G(struct fapi_devioctl, 18);
G(struct fapi_ecc, 38);
G(struct ddi_info, 26);
G(struct ddi_setup, 10);
G(struct ddi_cursor, 260);
G(struct ddi_curpos, 4);
G(struct ddi_fill, 12);
G(struct ddi_copy, 12);
G(struct ddi_rows, 9);
G(struct fapi_viowin, 23);
G(struct fapi_thread, 10);
G(struct fapi_lock, 10);
G(struct fapi_ufsreg, 84);
G(struct fapi_ufsreq, 554);
G(struct fapi_netaddr, 18);
G(struct fapi_netif, 270);
G(struct fapi_ping, 46);
G(struct fapi_netcmd, 4);
G(struct fapi_hostname, 32);
G(struct fapi_fwrule, 40);
G(struct fapi_fwctl, 58);
G(struct fapi_sockinfo, 60);
G(struct fapi_neigh, 28);
G(struct fapi_netstat, 248);
G(struct fapi_tcpinfo, 68);
G(struct fapi_select, 36);
G(struct fapi_sockaddr, 28);
G(struct fapi_socket, 6);
G(struct fapi_sockio, 38);
G(struct fapi_resolve, 200);
G(struct fapi_loopinfo, 275);
G(struct fapi_proc, 62);
G(struct fapi_proc2, 74);
G(struct fapi_proc3, 90);
G(struct fapi_ofile, 281);
G(struct fapi_pnpdev, 24);
G(struct fapi_pcidev, 10);
G(struct fapi_res, 19);
G(struct fapi_awecmd, 8);
G(struct fapi_awezone, 58);
G(struct fapi_awepre, 6);
G(struct fapi_awestat, 88);
G(struct fapi_fmreg, 4);
G(struct fapi_audfmt, 4);
G(struct fapi_cacheinfo, 18);
G(struct fapi_fmttrack, 6);
G(struct fapi_finfo, 8);
G(struct fapi_label, 16);
G(struct fapi_gdir, 4);
G(struct fapi_mouevent, 8);
G(struct fapi_mouevtime, 10);
G(struct fapi_fsinfo, 24);
G(struct fapi_meminfo, 62);
G(struct fapi_vesamode, 14);
G(struct fapi_dirent, 265);
G(struct fapi_dirent_s, 278);
G(struct fapi_nbq, 84);
G(struct fapi_fhinfo, 12);
G(struct fapi_cwait, 4);

/* include/drv.h */
G(struct drv_header, 6);
G(struct drv_req, 155);
G(struct idc_ent, 6);
G(struct emu_req, 16);
G(struct emu_regs, 76);
G(struct gfx_xmode, 10);
G(struct aud_req, 18);
G(struct drv_info, 46);
G(struct drv_ioc, 10);

/* include/net.h */
G(struct net_reg, 34);
G(struct net_pkt, 8);
G(struct net_ctl, 14);
G(struct net_stats, 24);
G(struct net_proto, 14);
G(struct net_run, 4);
G(struct net_call, 26);
G(struct net_tap, 18);

/* include/vdd.h */
G(struct vdd_reg, 26);
G(struct vdd_call, 34);
G(struct vdd_svc, 30);

/* include/ifsmod.h */
G(struct ifs_file, 29);
G(struct ifs_dirent, 278);
G(struct ifs_req, 861);

/* include/gdr.h, DDI_MAP */
G(struct gdr_req, 14);
G(struct gdr_info, 6);
G(struct ddi_map, 34);
/* include/pdi.h */
G(struct pdi_info, 70);
G(struct pdi_job, 66);
G(struct pdi_req, 56);

/* include/fx.h */
G(struct fx_header, 22);
G(struct fx_res, 4);
G(struct fx_res_ent, 12);

/* include/usbddi.h */
G(struct usb_call, 12);
G(struct usb_req, 56);
G(struct usb_hcreg, 20);
G(struct usb_hcdev, 18);
G(struct usb_clreg, 18);

/* include/comddi.h */
G(struct com_reg, 8);
G(struct com_io, 24);

/* include/lptddi.h */
G(struct lpt_reg, 10);
G(struct lpt_io, 18);

G(struct usb_ep, 5);
G(struct usb_dev, 54);
G(struct usb_item, 10);

/* include/guiproto.h */
G(struct gnhdr, 56);
G(struct gnfr, 14);
G(struct gtask, 66);
G(struct gnexec, 662);

/* include/regproto.h */
G(struct reg_rq, 22);
G(struct reg_rp, 32);
G(struct reg_keyinfo, 26);

/* include/nbw.h */
G(struct nbw_slot, 78);
G(struct nbw_cli, 8);
G(struct nbw_hdr, 1324);
