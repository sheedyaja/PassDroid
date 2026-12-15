/* Silent Android-path mic test: records SEC seconds through AAudio (audioserver -> primary HAL), prints RMS per
 * 0.5 s, writes raw 48 kHz mono s16 to FILE. Plays nothing. Usage: aarec SEC FILE */
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
typedef struct AAudioStreamBuilderStruct AAudioStreamBuilder;
typedef struct AAudioStreamStruct AAudioStream;
int32_t AAudio_createStreamBuilder(AAudioStreamBuilder **);
void AAudioStreamBuilder_setDirection(AAudioStreamBuilder *, int32_t);
void AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder *, int32_t);
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder *, int32_t);
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder *, int32_t);
void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder *, int32_t);
int32_t AAudioStreamBuilder_openStream(AAudioStreamBuilder *, AAudioStream **);
int32_t AAudioStreamBuilder_delete(AAudioStreamBuilder *);
int32_t AAudioStream_requestStart(AAudioStream *);
int32_t AAudioStream_requestStop(AAudioStream *);
int32_t AAudioStream_read(AAudioStream *, void *, int32_t, int64_t);
int32_t AAudioStream_close(AAudioStream *);
int32_t AAudioStream_getSampleRate(AAudioStream *);
int32_t AAudioStream_getChannelCount(AAudioStream *);
const char *AAudio_convertResultToText(int32_t);
int main(int ac, char **av)
{
    int sec = ac > 1 ? atoi(av[1]) : 3, fd = ac > 2 ? open(av[2], O_WRONLY | O_CREAT | O_TRUNC, 0644) : -1;
    AAudioStreamBuilder *b; AAudioStream *s; int32_t r;
    if ((r = AAudio_createStreamBuilder(&b))) { printf("builder %s\n", AAudio_convertResultToText(r)); return 1; }
    AAudioStreamBuilder_setDirection(b, 1);          /* input */
    AAudioStreamBuilder_setSampleRate(b, 48000);
    AAudioStreamBuilder_setChannelCount(b, 1);
    AAudioStreamBuilder_setFormat(b, 1);             /* PCM I16 */
    AAudioStreamBuilder_setSharingMode(b, 1);        /* shared: through audioserver's mixer */
    if ((r = AAudioStreamBuilder_openStream(b, &s))) { printf("open %s\n", AAudio_convertResultToText(r)); return 1; }
    AAudioStreamBuilder_delete(b);
    printf("open ok: %d Hz, %d ch\n", AAudioStream_getSampleRate(s), AAudioStream_getChannelCount(s));
    if ((r = AAudioStream_requestStart(s))) { printf("start %s\n", AAudio_convertResultToText(r)); return 1; }
    static short buf[24000];
    for (int k = 0; k < sec * 2; k++) {
        int got = 0;
        while (got < 24000) {
            r = AAudioStream_read(s, buf + got, 24000 - got, 2000000000LL);
            if (r < 0) { printf("read %s\n", AAudio_convertResultToText(r)); goto out; }
            got += r;
        }
        double q = 0; for (int i = 0; i < 24000; i++) q += (double)buf[i] * buf[i];
        printf("%4.1f s rms %7.1f\n", k / 2.0, sqrt(q / 24000));
        if (fd >= 0) write(fd, buf, sizeof buf);
    }
out:
    AAudioStream_requestStop(s); AAudioStream_close(s); if (fd >= 0) close(fd); printf("done\n"); return 0;
}
__attribute__((visibility("default"))) void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), void *);
static void *arr[8];
void start_c(void *sp) { arr[0]=arr[1]=arr[2]=0; struct { void *a, *b, *c, *d; } st = { arr, arr, arr, 0 }; __libc_init(sp, 0, (int (*)(int, char **, char **))main, &st); }
__asm__(".globl _start\n.thumb_func\n_start: mov r0,sp\n bl start_c\n");
