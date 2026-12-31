/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * vmrpc_host.c - Gegenstelle fuer VMTOOLS.SYS/VMTOOLS.EXE in QEMU: bildet die
 * Auftraege der "Hintertuer" nach, die QEMU nicht kennt (Nachrichtenkanaele,
 * Uhr). Eigener Entwurf nach dem Verhalten, das die
 * open-vm-tools voraussetzen. Wird von bauen.sh in hw/i386/vmport.c von QEMU
 * 8.2 eingebunden, nichts davon kommt nach AT-DOS.
 *
 * Alles laeuft ueber das Verzeichnis $VMRPC_DIR (ohne: abgeschaltet):
 *   <app>.NNNN   Nachricht an den Gast (wird nach dem Lesen geloescht),
 *                app = toolbox oder toolbox-dnd
 *   log          je Zeile: "RPCI Text", "TCLO app Antwort"; Binaeres als \xx
 *   bin.NNNN     RPCI-Nachrichten "copypaste.transport ..." im Original
 *   nic.NNNN     ebenso "SetGuestInfo  10 ..." (Karten und Adressen)
 *   timeoff      Sekunden, um die die Uhr des Wirts verstellt ist
 *   kein         Anfaenge von RPCI-Befehlen, die der Wirt nicht kennt
 *   version      Antwort auf vmx.capability.copypaste_version
 *   checkpoint   n: die naechsten n Stuecke scheitern wie nach einem
 *                Schnappschuss
 */
#include <glib/gstdio.h>

#define VR_NCH  8
static struct vr_chan {
    uint8_t used, state;            /* state 1 = Senden laeuft            */
    uint32_t proto, c1, c2;
    char app[32];
    GString *in;                    /* kommt vom Gast                     */
    uint32_t want;
    GString *out;                   /* geht zum Gast                      */
    uint32_t pos;
    int reset;
} vr_ch[VR_NCH];

static const char *vr_dir(void)
{
    static const char *d;
    if (!d) {
        d = getenv("VMRPC_DIR");
        if (!d)
            d = "";
    }
    return *d ? d : NULL;
}

static char *vr_file(const char *name, gsize *len)
{
    g_autofree char *p = g_build_filename(vr_dir(), name, NULL);
    char *b = NULL;
    if (!g_file_get_contents(p, &b, len, NULL))
        return NULL;
    return b;
}

static void vr_log(const char *a, const char *b, GString *s)
{
    g_autofree char *p = g_build_filename(vr_dir(), "log", NULL);
    FILE *f = fopen(p, "a");
    gsize i, n = MIN(s->len, 300);
    if (!f)
        return;
    fprintf(f, "%s%s%s ", a, *b ? " " : "", b);
    for (i = 0; i < n; i++) {
        unsigned char c = s->str[i];
        if (c >= 32 && c < 127 && c != '\\')
            fputc(c, f);
        else
            fprintf(f, "\\%02x", c);
    }
    fprintf(f, "%s\n", s->len > n ? " ..." : "");
    fclose(f);
}

static void vr_rpci(struct vr_chan *c)
{
    static int nb;
    g_autofree char *kein = vr_file("kein", NULL);
    g_auto(GStrv) l = g_strsplit(kein ? kein : "", "\n", 0);
    int i;
    vr_log("RPCI", "", c->in);
    if (g_str_has_prefix(c->in->str, "copypaste.transport ") || g_str_has_prefix(c->in->str, "SetGuestInfo  10 ")) {
        gsize ab = c->in->str[0] == 'c' ? 20 : 0;
        g_autofree char *n = g_strdup_printf("%s.%04d", ab ? "bin" : "nic", nb++);
        g_autofree char *p = g_build_filename(vr_dir(), n, NULL);
        g_autofree char *q = g_strconcat(p, ".neu", NULL);
        g_file_set_contents(q, c->in->str + ab, c->in->len - ab, NULL);
        g_rename(q, p);
    }
    c->out = g_string_new("1 ");
    for (i = 0; l[i]; i++)
        if (*l[i] && g_str_has_prefix(c->in->str, l[i]))
            g_string_assign(c->out, "0 Unknown command");
    if (g_str_has_prefix(c->in->str, "vmx.capability.copypaste_version ") &&
        c->out->str[0] == '1') {
        g_autofree char *v = vr_file("version", NULL);
        g_string_append(c->out, v ? g_strstrip(v) : "4");
    }
}

static void vr_tclo_in(struct vr_chan *c)
{
    if (!c->in->len)
        return;
    if (g_str_has_prefix(c->in->str, "OK ATR "))
        g_strlcpy(c->app, c->in->str + 7, sizeof(c->app));
    vr_log("TCLO", c->app, c->in);
}

/* naechste Nachricht fuer den Gast */
static void vr_tclo_out(struct vr_chan *c)
{
    GDir *d;
    const char *n;
    char best[256] = "";
    size_t l = strlen(c->app);
    if (c->out)
        return;
    if (!c->reset) {
        c->reset = 1;
        c->out = g_string_new("reset");
        return;
    }
    if (!l || !(d = g_dir_open(vr_dir(), 0, NULL)))
        return;
    while ((n = g_dir_read_name(d)))
        if (!strncmp(n, c->app, l) && n[l] == '.' && !strstr(n, ".neu") &&
            (!*best || strcmp(n, best) < 0))
            g_strlcpy(best, n, sizeof(best));
    g_dir_close(d);
    if (*best) {
        gsize len;
        char *b = vr_file(best, &len);
        g_autofree char *p = g_build_filename(vr_dir(), best, NULL);
        if (b) {
            c->out = g_string_new_len(b, len);
            g_free(b);
            g_unlink(p);
        }
    }
}

static int vr_checkpoint(void)
{
    g_autofree char *b = vr_file("checkpoint", NULL);
    int n = b ? atoi(b) : 0;
    if (n > 0) {
        g_autofree char *p = g_build_filename(vr_dir(), "checkpoint", NULL);
        g_autofree char *s = g_strdup_printf("%d", n - 1);
        g_file_set_contents(p, s, -1, NULL);
    }
    return n > 0;
}

static uint32_t vr_message(void *opaque, uint32_t addr)
{
    CPUX86State *env = &X86_CPU(current_cpu)->env;
    uint32_t type = (uint32_t)env->regs[R_ECX] >> 16, st = 0x81, i;
    uint32_t ebx = env->regs[R_EBX], id = (uint32_t)env->regs[R_EDX] >> 16;
    struct vr_chan *c = id < VR_NCH ? &vr_ch[id] : NULL;

    if (!vr_dir())
        return UINT32_MAX;
    if (type == 0) {
        for (i = 0; i < VR_NCH && vr_ch[i].used; i++)
            ;
        if (i == VR_NCH) {
            env->regs[R_ECX] = env->regs[R_ECX] & 0xffff;
            return 0;
        }
        c = &vr_ch[i];
        memset(c, 0, sizeof(*c));
        c->used = 1;
        c->proto = ebx & 0x7fffffff;
        c->c1 = 0x11223344 + i;
        c->c2 = 0xa5a50000 + i;
        c->in = g_string_new("");
        env->regs[R_EDX] = (i << 16) | 0x5658;
        env->regs[R_ESI] = c->c1;
        env->regs[R_EDI] = c->c2;
        goto out;
    }
    if (!c || !c->used || (uint32_t)env->regs[R_ESI] != c->c1 ||
        (uint32_t)env->regs[R_EDI] != c->c2) {
        fprintf(stderr, "vmrpc: falscher Kanal %u, Art %u\n", id, type);
        st = 0;
        goto out;
    }
    if (type != 6 && vr_checkpoint()) {
        st = 0x90;                      /* alles auf Anfang               */
        g_string_truncate(c->in, 0);
        c->state = 0;
        c->pos = 0;
        goto out;
    }
    switch (type) {
    case 1:
        c->want = ebx;
        g_string_truncate(c->in, 0);
        c->state = 1;
        if (!c->want)
            goto done;
        break;
    case 2:
        if (!c->state) {
            st = 0;
            break;
        }
        for (i = 0; i < 4 && c->in->len < c->want; i++)
            g_string_append_c(c->in, (char)(ebx >> (8 * i)));
        if (c->in->len < c->want)
            break;
    done:
        c->state = 0;
        if (c->proto == 0x49435052)
            vr_rpci(c);
        else
            vr_tclo_in(c);
        break;
    case 3:
        if (c->proto != 0x49435052)
            vr_tclo_out(c);
        if (c->out) {
            st = 0x83;
            c->pos = 0;
            env->regs[R_EDX] = (1 << 16) | 0x5658;
            env->regs[R_EBX] = c->out->len;
        }
        break;
    case 4:
        if (!c->out || !(ebx & 1)) {
            st = 0;
            break;
        }
        for (ebx = 0, i = 0; i < 4 && c->pos < c->out->len; i++)
            ebx |= (uint32_t)(uint8_t)c->out->str[c->pos++] << (8 * i);
        st = 0x83;
        env->regs[R_EDX] = (2 << 16) | 0x5658;
        env->regs[R_EBX] = ebx;
        break;
    case 5:
        if (c->out && c->pos >= c->out->len) {
            g_string_free(c->out, TRUE);
            c->out = NULL;
        }
        break;
    case 6:
        if (c->out)
            g_string_free(c->out, TRUE);
        g_string_free(c->in, TRUE);
        memset(c, 0, sizeof(*c));
        break;
    default:
        st = 0;
    }
out:
    env->regs[R_ECX] = (st << 16) | 30;
    return 0;
}

static uint32_t vr_time(void *opaque, uint32_t addr)
{
    CPUX86State *env = &X86_CPU(current_cpu)->env;
    g_autofree char *b = vr_dir() ? vr_file("timeoff", NULL) : NULL;
    int64_t us = g_get_real_time();
    uint64_t s;
    if (!vr_dir())
        return UINT32_MAX;
    if (b)
        us += g_ascii_strtoll(b, NULL, 10) * 1000000;
    s = us / 1000000;
    env->regs[R_ESI] = (uint32_t)(s >> 32);
    env->regs[R_EDX] = (uint32_t)s;
    env->regs[R_EBX] = us % 1000000;
    env->regs[R_ECX] = 20000;
    env->regs[R_EDI] = 0;
    return VMPORT_MAGIC;
}

static uint32_t vr_nop(void *opaque, uint32_t addr)
{
    return 0;
}

static void vr_register(void)
{
    vmport_register(30, vr_message, NULL);
    vmport_register(46, vr_time, NULL);
    vmport_register(55, vr_time, NULL);
    vmport_register(24, vr_nop, NULL);
}
