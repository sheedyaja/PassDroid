/* quiet test tone through Android's own audio libraries: 440 Hz, level and seconds from the command line */
#include <tinyalsa/asoundlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
int main(int ac, char **av, char **ev) {
    int lvl = ac > 1 ? atoi(av[1]) : 800, sec = ac > 2 ? atoi(av[2]) : 2, i, k;
    static short b[1920]; int x = 0, y;
    if (lvl > 4000) lvl = 4000;
    y = lvl * 4096;
    struct mixer *m = mixer_open(0); if (!m) return 1;
    struct mixer_ctl *c = mixer_get_ctl_by_name(m, "SLIMBUS_0_RX Audio Mixer MultiMedia1");
    printf("ctl %p set %d\n", c, c ? mixer_ctl_set_value(c, 0, 1) : -1);
    struct pcm_config cf = { .channels = 2, .rate = 48000, .period_size = 960, .period_count = 4, .format = PCM_FORMAT_S16_LE };
    struct pcm *p = pcm_open(0, 0, PCM_OUT, &cf);
    printf("ready %d %s\n", pcm_is_ready(p), pcm_get_error(p)); if (!pcm_is_ready(p)) return 1;
    int hold = ac > 3; if (hold) { pcm_write(p, b, sizeof b); sleep(sec); sec = 0; }
    for (k = 0; k < sec * 50; k++) {
        for (i = 0; i < 960; i++) { x += y * 115 / 2000; y -= x * 115 / 2000; b[2*i] = b[2*i+1] = x / 4096; }
        int e = pcm_write(p, b, sizeof b); if (e) { printf("write %d %s\n", e, pcm_get_error(p)); break; }
    }
    pcm_close(p); printf("done\n"); return 0;
}
__attribute__((visibility("default"))) void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), void *);
static void *arr[8]; 
void start_c(void *sp) { arr[0]=arr[1]=arr[2]=0; void *ia[] = {0}; struct { void *a, *b, *c, *d; } st = { arr, arr, arr, 0 }; (void)ia; __libc_init(sp, 0, main, &st); }
__asm__(".globl _start\n.thumb_func\n_start: mov r0,sp\n bl start_c\n");
