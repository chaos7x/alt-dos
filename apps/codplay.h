/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * codplay.h - Teil von PLAY (6.9, docs/CODEC.md): Dateien ueber den
 * Medien-Bibliothek (medlib.h) spielen, dazu Anzeige und Messung (/T).
 */
static struct md med;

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
    unsigned long br;
    unsigned k;
    if (quiet)
        return;
    puts("  ");
    puts(med.aa.head.name);
    puts(", ");
    for (k = 0; k < 4; k++)
        one[k] = ((char *)&med.at.format)[k] == ' ' ? 0 : ((char *)&med.at.format)[k];
    puts(one);
    puts(", ");
    br = med.aa.req->bitrate ? med.aa.req->bitrate : med.at.bitrate;
    if (br) {
        put_num(br / 1000, 0, 0);
        puts(" kbit/s, ");
    }
    put_num(med.aa.req->rate, 0, 1);
    puts(med.aa.req->chans == 2 ? " Hz, stereo\r\n" : " Hz, mono\r\n");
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
    unsigned k, shown = 0;
    unsigned long n;
    if (opened) {                       /* WAV davor                         */
        AudDrain();
        AudClose();
        opened = 0;
    }
    med.aopt = o_opt;
    med.dec = *o_cod ? o_cod : 0;
    med.measure = (unsigned char)o_time;
    k = md_open(&med, name);
    switch (k) {
    case 0:
        break;
    case CS_UNKNOWN:
        err("unbekanntes Format - ", name);
        return;
    case CS_EMPTY:
    case MDE_NONE:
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
    if (((o_opt & CO_HALF) && !(med.aa.head.flags & CF_HALF)) ||
        ((o_opt & CO_MONO) && !(med.aa.head.flags & CF_MONO)))
        err("der Dekoder kennt /H oder /M nicht", "");
    if (md_play(&med))
        err("zu wenig Speicher", "");
    while (!cod_esc()) {
        k = md_poll(&med) != MDS_PLAY;
        if (med.heard && !shown) {
            shown = 1;
            cod_show();
        }
        if (k)
            break;
        DosSleep(50);
    }
    md_pause(&med);
    if (med.err == MDE_NOAUD)
        err("Audioger\x84t belegt oder Format nicht m\x94glich", "");
    else if (!shown && !stop && !med.err)
        err("keine Tondaten - ", name);
    if (!quiet && med.gaps) {
        put_num(med.gaps, 0, 0);
        puts(med.aa.head.flags & CF_HALF ?
             " Aussetzer: der Rechner kommt nicht nach (/H und /M brauchen weniger)\r\n" :
             " Aussetzer: der Rechner kommt nicht nach\r\n");
    }
    if (o_time && med.smp) {
        n = med.smp / ((unsigned)med.aa.req->rate / 100);     /* 1/100 s          */
        puts("  ");
        put_h(n);
        puts(" s Ton, Rechenzeit ");
        put_h(med.ticks);
        puts(" s = ");
        put_h(n ? med.ticks * 10000 / n : 0);
        puts(" %, ");
        put_num(med.aa.req->errors, 0, 0);
        puts(" Fehler\r\n");
    }
    md_close(&med);
}
