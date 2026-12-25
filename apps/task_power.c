/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * POWER.EXE - Energieverwaltung ueber APM (6.6), wie POWER.EXE von
 * MS-DOS 6, dazu Bereitschaft und Schlaf von Hand:
 *   POWER                 Zustand: APM-Version, Netz/Akku, Schlafphasen
 *   POWER STANDBY         Bereitschaft (APM 5307h CX = 1)
 *   POWER SUSPEND         Schlaf (5307h CX = 2), weiter nach dem Aufwachen
 *   POWER EVENTS ON|OFF   Anforderungen des BIOS (Taste, Deckel, Zeitgeber
 *                         im BIOS-Setup) befolgen oder abweisen
 * Der Kernel (apm.c) schreibt vorher alles auf die Platten und richtet
 * Treiber, PCI und Bildschirm nach dem Aufwachen neu ein.
 */
#include "fapi.h"
#include "util.h"

static char args[FAPI_ARGLEN];
static char w1[16], w2[16];
static struct fapi_power pw;
static struct fapi_drvinfo di;

static void nl(void) { puts("\r\n"); }

static void put_hex4(unsigned v)
{
    int i;
    for (i = 12; i >= 0; i -= 4)
        putc("0123456789ABCDEF"[(v >> i) & 15]);
}

static void bcd_ver(unsigned v)
{
    putc((char)('0' + (v >> 4)));
    putc('.');
    putc((char)('0' + (v & 15)));
}

static void show(void)
{
    unsigned d;
    if (DosPower(PWR_QUERY, &pw, sizeof(pw)) != 0) {
        puts("POWER: Kernel ohne Energieverwaltung (vor 6.6).\r\n");
        DosExit(1);
    }
    puts("APM:             ");
    if (pw.flags & PWRF_OFF)
        puts("ausgeschaltet (APM=OFF in CONFIG.SYS)");
    else if (!pw.ver)
        puts("kein APM-BIOS gefunden");
    else {
        bcd_ver(pw.ver);
        puts((pw.flags & PWRF_CONN) ? ", verbunden" : ", nicht verbunden");
    }
    nl();
    if (!pw.ver)
        return;
    puts("Stromversorgung: ");
    puts(pw.ac == 0 ? "Akku" : pw.ac == 1 ? "Netz" : pw.ac == 2 ? "Reserve" : "unbekannt");
    nl();
    if (pw.bat != 0xFF || pw.pct != 0xFF) {
        puts("Akku:            ");
        puts(pw.bat == 0 ? "gut" : pw.bat == 1 ? "schwach" : pw.bat == 2 ? "kritisch" :
             pw.bat == 3 ? "l\x84" "dt" : "unbekannt");
        if (pw.pct != 0xFF) {
            puts(", ");
            put_num(pw.pct, 0, 0);
            puts(" %");
        }
        if (pw.bat_min != 0xFFFF) {
            puts(", noch ");
            put_num(pw.bat_min, 0, 0);
            puts(" Min.");
        }
        nl();
    }
    puts("BIOS-Anforderungen: ");
    puts((pw.flags & PWRF_EVENTS) ? "werden befolgt" : "werden abgewiesen");
    if (pw.flags & PWRF_PEND)
        puts(" (eine wartet)");
    nl();
    puts("Schlafphasen:    ");
    put_num(pw.nsusp, 0, 0);
    if (pw.nsusp) {
        puts(", zuletzt ");
        put_num(pw.last_s, 0, 0);
        puts(" s");
    }
    nl();
    if (pw.last_ev) {
        puts("Letztes BIOS-Ereignis: ");
        put_hex4(pw.last_ev);
        puts("h");
        nl();
    }
    if (pw.noresume || pw.noresume2) {
        puts("Ohne Wiederaufnahme: ");
        for (d = 0; d < 24; d++)
            if (((d < 16 ? pw.noresume : pw.noresume2) & (1u << (d & 15))) && DosDrvInfo(d, &di) == 0 && di.name[0]) {
                puts(di.name);
                putc(' ');
            }
        nl();
    }
}

static void sleep_now(unsigned how)
{
    unsigned r;
    puts(how == PWR_STANDBY ? "Bereitschaft ...\r\n" : "Schlaf ...\r\n");
    r = DosPower(how, 0, 0);
    if (r == 0) {
        puts("Wieder wach.\r\n");
        return;
    }
    puts(r == FAPI_ERR_DENIED ? "POWER: kein APM-BIOS (oder APM=OFF).\r\n" :
         r == FAPI_ERR_NOTREADY ? "POWER: das BIOS hat abgelehnt.\r\n" :
         r == FAPI_ERR_INUSE ? "POWER: Energieverwaltung gerade besch\x84" "ftigt.\r\n" :
                               "POWER: Fehler.\r\n");
    DosExit(1);
}

void main(void)
{
    char *a;

    DosGetArgs(args);
    a = skip(args);
    if (a[0] == '/' && a[1] == '?') {
        puts("Energieverwaltung \x81" "ber APM.\r\n\r\n"
             "POWER [STANDBY | SUSPEND | EVENTS ON|OFF]\r\n\r\n"
             "  (ohne)       Zustand: APM, Netz/Akku, Schlafphasen\r\n"
             "  STANDBY      Bereitschaft\r\n"
             "  SUSPEND      Schlaf; weiter nach dem Aufwachen (Taste,\r\n"
             "               Netzschalter - je nach BIOS)\r\n"
             "  EVENTS ON    Anforderungen des BIOS befolgen (Vorgabe)\r\n"
             "  EVENTS OFF   ... abweisen\r\n");
        return;
    }
    a = word(a, w1, sizeof(w1));
    if (!w1[0]) {
        show();
        return;
    }
    if (same(w1, "STANDBY"))
        sleep_now(PWR_STANDBY);
    else if (same(w1, "SUSPEND"))
        sleep_now(PWR_SUSPEND);
    else if (same(w1, "EVENTS")) {
        word(a, w2, sizeof(w2));
        if (!same(w2, "ON") && !same(w2, "OFF")) {
            puts("POWER: EVENTS ON oder EVENTS OFF\r\n");
            DosExit(1);
        }
        DosPower(PWR_EVENTS, same(w2, "ON"), 0);
    } else {
        puts("POWER: unbekannter Befehl (POWER /? zeigt die Hilfe)\r\n");
        DosExit(1);
    }
}
