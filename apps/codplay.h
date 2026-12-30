/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * codplay.h - Teil von PLAY (6.9, docs/CODEC.md): Dateien ueber den
 * Codec-Dienst (codstr.h) spielen, dazu Anzeige und Messung (/T).
 */
static void put_h(unsigned long v)      /* Hundertstel als n,nn             */
{
    static char b[4] = ",00";
    unsigned r = (unsigned)(v % 100);
    put_num(v / 100, 0, 0);
    b[1] = (char)('0' + r / 10);
    b[2] = (char)('0' + r % 10);
    puts(b);
}

static void cod_show(void)              /* erstes Stueck Ton                */
{
    static char one[6];
    unsigned k;
    if (quiet)
        return;
    puts("  ");
    puts(cb_head.name);
    puts(", ");
    for (k = 0; k < 4; k++)
        one[k] = ((char *)&cs.format)[k] == ' ' ? 0 : ((char *)&cs.format)[k];
    puts(one);
    puts(", ");
    if (cb_req->bitrate || cs.bitrate) {
        put_num((cb_req->bitrate ? cb_req->bitrate : cs.bitrate) / 1000, 0, 0);
        puts(" kbit/s, ");
    }
    put_num(cb_req->rate, 0, 1);
    puts(cb_req->chans == 2 ? " Hz, stereo\r\n" : " Hz, mono\r\n");
}
static int cod_esc(void)
{
    if ((KbdPeek() & 0xFF) == 0x1B) {   /* nur Esc, siehe play()             */
        KbdCharIn();
        stop = 1;
    }
    return stop;
}

static void cod_file(void)
{
    unsigned k;
    unsigned long n;
    if (opened) {                       /* WAV davor                         */
        AudDrain();
        AudClose();
        opened = 0;
    }
    k = cs_open(name, o_opt, *o_cod ? o_cod : 0);
    switch (k) {
    case 0:
        break;
    case CS_UNKNOWN:
        err("unbekanntes Format - ", name);
        return;
    case CS_EMPTY:
        err("darin ist nichts, was PLAY spielen kann - ", name);
        return;
    case CB_FORMAT:
        err("der Dekoder nimmt die Datei nicht an - ", name);
        return;
    case CS_NORDR:
        err("Dateileser fehlt - ", cs_mod_path);
        return;
    case CS_NODEC:
        err("kein Dekoder angemeldet f\x81r ", name);
        return;
    default:
        err(k == CB_NOFILE ? "Dekoder fehlt - " :
            k == CB_NOCPU ? "Dekoder braucht einen 486 - " :
            k == CB_NOFPU ? "Dekoder braucht einen Koprozessor - " :
            k == CB_NOMEM ? "zu wenig Speicher - " : "kein Dekoder - ", cs_mod_path);
        return;
    }
    if (((o_opt & CO_HALF) && !(cb_head.flags & CF_HALF)) ||
        ((o_opt & CO_MONO) && !(cb_head.flags & CF_MONO)))
        err("der Dekoder kennt /H oder /M nicht", "");
    cs_first = cod_show;
    cs_poll = cod_esc;
    k = cs_run(o_time);
    if (k == CSR_NONE)
        err("keine Tondaten - ", name);
    else if (k == CSR_NOAUD)
        err("Audioger\x84t belegt oder Format nicht m\x94glich", "");
    else if (k == CSR_MEM)
        err("zu wenig Speicher", "");
    if (!quiet && cs_gaps) {
        put_num(cs_gaps, 0, 0);
        puts(cb_head.flags & CF_HALF ?
             " Aussetzer: der Rechner kommt nicht nach (/H und /M brauchen weniger)\r\n" :
             " Aussetzer: der Rechner kommt nicht nach\r\n");
    }
    if (o_time && cs_smp) {
        n = cs_smp / ((unsigned)cb_req->rate / 100);     /* 1/100 s          */
        puts("  ");
        put_h(n);
        puts(" s Ton, Rechenzeit ");
        put_h(cs_ticks);
        puts(" s = ");
        put_h(n ? cs_ticks * 10000 / n : 0);
        puts(" %, ");
        put_num(cb_req->errors, 0, 0);
        puts(" Fehler\r\n");
    }
    cs_close();
}
