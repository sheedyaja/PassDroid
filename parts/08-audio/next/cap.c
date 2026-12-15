/* Silent mic test: records SEC seconds from pcmC0D2c (48 kHz mono 16 bit) and prints peak and RMS every 0.1 s.
 * Optional FILE: raw samples are written there. Plays nothing. Usage: cap SEC [FILE] */
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <tinyalsa/asoundlib.h>
int main(int ac, char **av)
{
    int sec = ac > 1 ? atoi(av[1]) : 3, fd = ac > 2 ? open(av[2], O_WRONLY | O_CREAT | O_TRUNC, 0644) : -1;
    struct mixer *m = mixer_open(0);
    struct mixer_ctl *c = m ? mixer_get_ctl_by_name(m, "MultiMedia2 Mixer SLIMBUS_0_TX") : NULL;
    if (!c || mixer_ctl_set_value(c, 0, 1)) { printf("route missing\n"); return 1; }
    mixer_close(m);
    struct pcm_config cf = { .channels = 1, .rate = 48000, .period_size = 960, .period_count = 4, .format = PCM_FORMAT_S16_LE };
    static short b[4800];
    struct pcm *p = NULL;
    int tries = 0;
    /* Workaround: some streams carry only exact zeros (cause below the driver; xperia-sirius has the same). A live
     * mic is never exactly zero for 20 ms, so reopen the stream until the first period has data (at most 8 tries). */
    for (;;) {
        p = pcm_open(0, 2, PCM_IN, &cf);
        if (!pcm_is_ready(p)) { printf("ready 0 %s\n", pcm_get_error(p)); return 1; }
        tries++;
        int nz = 0;
        if (!pcm_read(p, b, 960 * sizeof(short)))
            for (int i = 0; i < 960; i++) nz += b[i] != 0;
        if (nz > 0 || tries >= 8) break;
        pcm_close(p);
    }
    printf("ready after %d open(s)\n", tries);
    for (int k = 0; k < sec * 10; k++) {
        int e = 0; for (int j = 0; j < 5 && !e; j++) e = pcm_read(p, b + j * 960, 960 * sizeof(short)); if (e) { printf("read %d %s\n", e, pcm_get_error(p)); break; }
        int pk = 0; double s = 0;
        for (int i = 0; i < 4800; i++) { int v = abs(b[i]); if (v > pk) pk = v; s += (double)b[i] * b[i]; }
        printf("%4.1f s peak %5d rms %7.1f\n", k / 10.0, pk, sqrt(s / 4800));
        if (fd >= 0) write(fd, b, sizeof b);
    }
    pcm_close(p); if (fd >= 0) close(fd); printf("done\n"); return 0;
}
__attribute__((visibility("default"))) void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), void *);
static void *arr[8];
void start_c(void *sp) { arr[0]=arr[1]=arr[2]=0; struct { void *a, *b, *c, *d; } st = { arr, arr, arr, 0 }; __libc_init(sp, 0, (int (*)(int, char **, char **))main, &st); }
__asm__(".globl _start\n.thumb_func\n_start: mov r0,sp\n bl start_c\n");
