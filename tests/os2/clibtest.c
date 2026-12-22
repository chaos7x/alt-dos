/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Stufe 2 der OS/2-1.x-Schicht (docs/OS2-1X.md): die C-Laufzeit von
 * Open Watcom fuer OS/2 1.x so, wie gewoehnliche Programme sie benutzen
 * (Verzeichnisse, stat, Dateien, system/spawn, Zeit, Tastatur) - alles
 * geht ueber DOSCALLS/VIOCALLS/KBDCALLS.
 *
 *     wcl -q -bt=os2 -l=os2 -i=$WATCOM/h/os21x clibtest.c
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <direct.h>
#include <process.h>
#include <conio.h>
#include <io.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>

static int cmp(const void *a, const void *b)
{
    return strcmp(*(char **)a, *(char **)b);
}

int main(void)
{
    char cwd[128], buf[64], *names[16];
    DIR *d;
    struct dirent *e;
    struct stat st;
    FILE *f;
    int n = 0, i, r, fd;
    time_t t;
    struct tm *tm;
    long pos;

    getcwd(cwd, sizeof(cwd));
    printf("getcwd %s\n", cwd);
    printf("mkdir %d\n", mkdir("CLT"));
    printf("chdir %d\n", chdir("CLT"));
    for (i = 0; i < 3; i++) {
        sprintf(buf, "D%d.TXT", 3 - i);
        f = fopen(buf, "w");
        fprintf(f, "%*s", (i + 1) * 100, "x");
        fclose(f);
    }
    f = fopen("D1.TXT", "r+");
    fseek(f, 0, SEEK_END);
    pos = ftell(f);
    fseek(f, -10, SEEK_CUR);
    printf("fseek/ftell %ld %ld\n", pos, ftell(f));
    fclose(f);
    d = opendir("*.*");
    while (d && (e = readdir(d)) != NULL && n < 16)
        if (e->d_name[0] != '.')
            names[n++] = strdup(e->d_name);
    if (d)
        closedir(d);
    qsort(names, n, sizeof(names[0]), cmp);
    printf("readdir %d:", n);
    for (i = 0; i < n; i++)
        printf(" %s", names[i]);
    printf("\n");
    r = stat("D2.TXT", &st);
    printf("stat %d Groesse %ld Datei %d\n", r, (long)st.st_size, S_ISREG(st.st_mode) ? 1 : 0);
    r = stat("..\\CLT", &st);
    printf("stat Verz %d %d\n", r, S_ISDIR(st.st_mode) ? 1 : 0);
    fd = open("D3.TXT", O_RDONLY | O_BINARY);
    fstat(fd, &st);
    printf("open/fstat %ld\n", (long)st.st_size);
    close(fd);
    printf("rename %d\n", rename("D3.TXT", "E3.TXT"));
    printf("access %d %d\n", access("E3.TXT", 0), access("D3.TXT", 0));
    for (i = 0; i < n; i++)
        remove(names[i]);
    remove("E3.TXT");
    chdir("..");
    printf("rmdir %d\n", rmdir("CLT"));
    printf("isatty %d %d\n", isatty(0), isatty(1));
    fflush(stdout);
    r = system("ECHO system() aus CMD");
    printf("system %d\n", r);
    fflush(stdout);
    r = spawnlp(P_WAIT, "CMD.EXE", "CMD.EXE", "/C", "EXIT", "9", NULL);
    printf("spawnlp %d\n", r);
    time(&t);
    tm = localtime(&t);
    strftime(buf, sizeof(buf), "%d.%m.%Y %H:%M", tm);
    printf("strftime %s Wochentag %d\n", buf, tm->tm_wday);
    printf("clock %s\n", clock() != (clock_t)-1 ? "ok" : "fehlt");
    printf("kbhit %d\n", kbhit());
    printf("Ende\n");
    return 0;
}
