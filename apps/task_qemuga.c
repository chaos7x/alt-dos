/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * QEMUGA.EXE - Gastagent fuer QEMU/Proxmox (AT-DOS 6.6)
 *
 * CONFIG.SYS:  DEVICE=VIOSER.SYS
 *              DEVICE=VIOBAL.SYS   (Balloon, wahlweise)
 *              RUN=QEMUGA.EXE
 *
 * Spricht das Protokoll des qemu-guest-agent (JSON-Befehle des Wirts auf
 * dem virtio-serial-Port "org.qemu.guest_agent.0", Antwort je Befehl;
 * nach der Beschreibung von QEMU qga/qapi-schema.json, eigene Umsetzung)
 * ueber VIOSER.SYS und FAPI_DEVIOCTL. Damit kann Proxmox die VM sauber
 * herunterfahren oder neu starten ("Shutdown"/"Reboot" mit aktiviertem
 * Agenten) und zeigt die IP-Adressen in der Uebersicht.
 *
 * Befehle: guest-sync, guest-sync-delimited, guest-ping, guest-info,
 * guest-get-osinfo, guest-get-host-name, guest-network-get-interfaces,
 * guest-shutdown (powerdown/halt -> ausschalten, reboot -> Neustart),
 * guest-fsfreeze-status ("thawed"), guest-fsfreeze-freeze/-thaw (nichts
 * eingefroren: 0). Unbekanntes -> CommandNotFound.
 *
 * Der Agent fragt den Treiber alle 50 ms (der Treiber wartet nie).
 * Ist VIOBAL.SYS geladen, ruft er dort jede Sekunde VBAL_POLL (Treiber
 * haben keinen eigenen Takt): Vorgabe des Balloons nachziehen,
 * Speicherzahlen fuer den Wirt. Ohne Port und ohne Balloon endet er
 * gleich mit einer Meldung.
 */
#include "fapi.h"
#include "util.h"
#define NET_NO_PTON
#include "net.h"
#include "../build/version.h"

#define AGENT_PORT  "org.qemu.guest_agent.0"
#define MAXMSG      1024

static struct fapi_devioctl io, bal;
static unsigned port;
static char inb[MAXMSG + 1], out[3600], rb[256], cmd[48], arg[48];
static unsigned inl, depth, instr, esc;
static struct fapi_netif ni;

static int ioc(unsigned fn, void *buf, unsigned len)
{
    unsigned r;
    scopy(io.name, "VIOSER.SYS", sizeof(io.name));
    io.fn = (unsigned char)(fn | (port << 4));
    io.len = len;
    io.buf = (unsigned short)buf;
    r = DosDevIOCtl(&io);
    return FAPI_FAILED(r) ? -1 : 0;
}

/* ---- Ausgabe ------------------------------------------------------------ */
static unsigned on;

static void o(const char *s)
{
    while (*s && on < sizeof(out) - 1)
        out[on++] = *s++;
    out[on] = 0;
}

static void onum(unsigned long v)      /* ohne 32-Bit-Division        */
{
    static const unsigned long pw[10] = {
        1000000000UL, 100000000UL, 10000000UL, 1000000UL, 100000UL,
        10000UL, 1000UL, 100UL, 10UL, 1UL
    };
    int i, started = 0;
    char c;
    for (i = 0; i < 10; i++) {
        for (c = '0'; v >= pw[i]; c++)
            v -= pw[i];
        if ((c != '0' || started || i == 9) && on < sizeof(out) - 1) {
            out[on++] = c;
            started = 1;
        }
    }
    out[on] = 0;
}

static void ostr(const char *s)        /* als JSON-Zeichenkette         */
{
    o("\"");
    for (; *s && on < sizeof(out) - 3; s++) {
        if (*s == '"' || *s == '\\')
            out[on++] = '\\';
        out[on++] = (unsigned char)*s < 32 || (unsigned char)*s > 126 ? '_' : *s;
    }
    out[on] = 0;
    o("\"");
}

static void send(void)
{
    unsigned k = 0, n, tries = 0;
    o("\n");
    while (k < on && tries < 100) {
        n = on - k;
        if (ioc(VSER_WRITE, out + k, n) || !io.len) {
            tries++;
            DosSleep(20);
            continue;
        }
        k += io.len;
    }
    on = 0;
}

/* ---- Lesen der Befehle -------------------------------------------------- */
/* Wert zu "key" im Befehl: Zeichenkette ohne Anfuehrungszeichen oder Zahl
   als Text -> 1 gefunden */
static int jget(const char *key, char *v, unsigned max)
{
    unsigned i, k, kl = slen(key), n = 0;
    for (i = 0; i + kl + 2 < inl; i++) {
        if (inb[i] != '"')
            continue;
        for (k = 0; k < kl && inb[i + 1 + k] == key[k]; k++)
            ;
        if (k < kl || inb[i + 1 + kl] != '"')
            continue;
        i += kl + 2;
        while (i < inl && (inb[i] == ' ' || inb[i] == ':' || inb[i] == '\t'))
            i++;
        if (inb[i] == '"') {
            for (i++; i < inl && inb[i] != '"' && n < max - 1; i++)
                v[n++] = inb[i];
        } else
            for (; i < inl && (inb[i] == '-' || (inb[i] >= '0' && inb[i] <= '9')) &&
                   n < max - 1; i++)
                v[n++] = inb[i];
        v[n] = 0;
        return n > 0;
    }
    return 0;
}

static void hex2(unsigned char b)
{
    char t[3];
    t[0] = "0123456789abcdef"[b >> 4];
    t[1] = "0123456789abcdef"[b & 15];
    t[2] = 0;
    o(t);
}

static const char *const cmds[] = {
    "guest-sync", "guest-sync-delimited", "guest-ping", "guest-info",
    "guest-get-osinfo", "guest-get-host-name", "guest-network-get-interfaces",
    "guest-shutdown", "guest-fsfreeze-status", "guest-fsfreeze-freeze",
    "guest-fsfreeze-freeze-list", "guest-fsfreeze-thaw", 0
};

static void host_name(void)
{
    ni.ifc = 0;
    if (DosNet(NET_IFINFO, &ni, sizeof(ni)) == 0 && ni.host[0])
        ostr(ni.host);
    else
        ostr("atdos");
}

static void interfaces(void)
{
    unsigned i, k, first = 1;
    char a[48];

    o("{\"return\": [{\"name\": \"lo\", \"hardware-address\": \"00:00:00:00:00:00\", "
      "\"ip-addresses\": [{\"ip-address-type\": \"ipv4\", \"ip-address\": \"127.0.0.1\", "
      "\"prefix\": 8}]}");
    for (i = 0; i < 4; i++) {
        ni.ifc = i;
        if (DosNet(NET_IFINFO, &ni, sizeof(ni)) != 0)
            continue;
        o(", {\"name\": ");
        scopy(a, "eth0", sizeof(a));
        a[3] = (char)('0' + i);
        ostr(a);
        o(", \"hardware-address\": \"");
        for (k = 0; k < 6; k++) {
            if (k)
                o(":");
            hex2(ni.mac[k]);
        }
        o("\", \"ip-addresses\": [");
        first = 1;
        for (k = 0; k < ni.naddr && k < NET_MAXADDR; k++) {
            if (!first)
                o(", ");
            first = 0;
            o("{\"ip-address-type\": \"");
            o(net_is4(ni.addr[k].a) ? "ipv4" : "ipv6");
            o("\", \"ip-address\": ");
            ostr(net_ntop(ni.addr[k].a, a));
            o(", \"prefix\": ");
            onum(net_is4(ni.addr[k].a) ? ni.addr[k].plen - 96 : ni.addr[k].plen);
            o("}");
        }
        o("], \"statistics\": {\"rx-bytes\": 0, \"rx-packets\": ");
        onum(ni.rx_ok);
        o(", \"rx-errs\": ");
        onum(ni.rx_err);
        o(", \"rx-dropped\": ");
        onum(ni.rx_drop);
        o(", \"tx-bytes\": 0, \"tx-packets\": ");
        onum(ni.tx_ok);
        o(", \"tx-errs\": ");
        onum(ni.tx_err);
        o(", \"tx-dropped\": 0}}");
    }
    o("]}");
}

static void handle(void)
{
    unsigned i;

    if (!jget("execute", cmd, sizeof(cmd)))
        return;
    if (same(cmd, "guest-sync-delimited") || same(cmd, "guest-sync")) {
        if (!jget("id", arg, sizeof(arg)))
            scopy(arg, "0", sizeof(arg));
        if (same(cmd, "guest-sync-delimited")) {
            out[0] = (char)0xFF;        /* Trennbyte vor der Antwort     */
            on = 1;
        }
        o("{\"return\": ");
        o(arg);
        o("}");
    } else if (same(cmd, "guest-ping")) {
        o("{\"return\": {}}");
    } else if (same(cmd, "guest-info")) {
        o("{\"return\": {\"version\": \"" ATDOS_VER "\", \"supported_commands\": [");
        for (i = 0; cmds[i]; i++) {
            if (i)
                o(", ");
            o("{\"enabled\": true, \"name\": \"");
            o(cmds[i]);
            o("\", \"success-response\": ");
            o(same(cmds[i], "guest-shutdown") ? "false}" : "true}");
        }
        o("]}}");
    } else if (same(cmd, "guest-get-osinfo")) {
        o("{\"return\": {\"id\": \"atdos\", \"name\": \"AT-DOS\", "
          "\"pretty-name\": \"AT-DOS " ATDOS_VER "\", \"version\": \"" ATDOS_VER "\", "
          "\"version-id\": \"" ATDOS_VER "\", \"kernel-release\": \"Build " ATDOS_BUILD "\", "
          "\"kernel-version\": \"" ATDOS_VER "\", \"machine\": \"i386\"}}");
    } else if (same(cmd, "guest-get-host-name")) {
        o("{\"return\": {\"host-name\": ");
        host_name();
        o("}}");
    } else if (same(cmd, "guest-network-get-interfaces")) {
        interfaces();
    } else if (same(cmd, "guest-fsfreeze-status")) {
        o("{\"return\": \"thawed\"}");
    } else if (same(cmd, "guest-fsfreeze-freeze") || same(cmd, "guest-fsfreeze-freeze-list") ||
               same(cmd, "guest-fsfreeze-thaw")) {
        o("{\"return\": 0}");           /* nichts eingefroren            */
    } else if (same(cmd, "guest-shutdown")) {
        i = jget("mode", arg, sizeof(arg)) && same(arg, "reboot");
        ioc(VSER_CLOSE, 0, 0);          /* Erfolg ohne Antwort (Protokoll) */
        DosShutdown(i);
        return;
    } else {
        o("{\"error\": {\"class\": \"CommandNotFound\", \"desc\": \"The command ");
        o(cmd);
        o(" has not been found\"}}");
    }
    send();
}

/* Bytes in den Befehlspuffer; ganzes JSON-Objekt -> handle */
static void feed(char c)
{
    if ((unsigned char)c == 0xFF) {     /* Wirt setzt den Leser zurueck  */
        inl = depth = instr = esc = 0;
        return;
    }
    if (!depth && c != '{')
        return;                         /* Leerraum zwischen Befehlen    */
    if (inl < MAXMSG)
        inb[inl++] = c;
    if (instr) {
        if (esc)
            esc = 0;
        else if (c == '\\')
            esc = 1;
        else if (c == '"')
            instr = 0;
        return;
    }
    if (c == '"')
        instr = 1;
    else if (c == '{')
        depth++;
    else if (c == '}' && depth && !--depth) {
        inb[inl] = 0;
        if (inl < MAXMSG)
            handle();
        else {                          /* sonst wartet der Wirt         */
            on = 0;
            o("{\"error\": {\"class\": \"GenericError\", \"desc\": \"Request too long\"}}");
            send();
        }
        inl = 0;
    }
}

/* VIOBAL.SYS anstossen -> 0 = da */
static int balloon(void)
{
    scopy(bal.name, "VIOBAL.SYS", sizeof(bal.name));
    bal.fn = VBAL_POLL;
    bal.len = 0;
    bal.buf = 0;
    return FAPI_FAILED(DosDevIOCtl(&bal)) ? -1 : 0;
}

void main(void)
{
    unsigned i, n, tick = 0, agent = 1, hasbal;

    hasbal = balloon() == 0;
    port = 0;
    if (ioc(VSER_FIND, (void *)AGENT_PORT, sizeof(AGENT_PORT) - 1) ||
        (port = io.len, ioc(VSER_OPEN, 0, 0))) {
        if (!hasbal) {
            puts("QEMUGA: kein Port " AGENT_PORT " (VIOSER.SYS geladen? In Proxmox\r\n"
                 "unter Optionen den QEMU Guest Agent einschalten).\r\n");
            DosExit(1);
        }
        agent = 0;
    }
    puts(agent ? "QEMUGA: Gastagent l\x84uft.\r\n" : "");
    puts(hasbal ? "QEMUGA: Balloon wird bedient.\r\n" : "");
    for (;;) {
        if (!agent) {                   /* nur Balloon                   */
            DosSleep(1000);
            balloon();
            continue;
        }
        if (hasbal && ++tick >= 20) {   /* etwa jede Sekunde             */
            tick = 0;
            balloon();
        }
        if (ioc(VSER_READ, rb, sizeof(rb)) || !io.len) {
            DosSleep(50);
            continue;
        }
        n = io.len;                     /* send() benutzt io.len weiter  */
        for (i = 0; i < n; i++)
            feed(rb[i]);
    }
}
