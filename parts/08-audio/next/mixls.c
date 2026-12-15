/* Read-only mixer lister: prints every control of card 0 with its current value(s). Sets nothing. */
#include <stdio.h>
#include <stdlib.h>
#include <tinyalsa/asoundlib.h>
int main(int argc, char **argv)
{
    struct mixer *m = mixer_open(argc > 1 ? atoi(argv[1]) : 0);
    if (!m) { printf("no mixer\n"); return 1; }
    printf("mixer '%s', %u controls\n", mixer_get_name(m), mixer_get_num_ctls(m));
    for (unsigned i = 0; i < mixer_get_num_ctls(m); i++) {
        struct mixer_ctl *c = mixer_get_ctl(m, i);
        enum mixer_ctl_type t = mixer_ctl_get_type(c);
        printf("%3u %-6s %-48s", i, mixer_ctl_get_type_string(c), mixer_ctl_get_name(c));
        for (unsigned v = 0; v < mixer_ctl_get_num_values(c) && v < 8; v++) {
            if (t == MIXER_CTL_TYPE_ENUM) printf(" %s", mixer_ctl_get_enum_string(c, mixer_ctl_get_value(c, v)));
            else if (t == MIXER_CTL_TYPE_BYTE) { printf(" (bytes)"); break; }
            else printf(" %d", mixer_ctl_get_value(c, v));
        }
        printf("\n");
    }
    mixer_close(m);
    return 0;
}
__attribute__((visibility("default"))) void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), void *);
static void *arr[8]; 
void start_c(void *sp) { arr[0]=arr[1]=arr[2]=0; void *ia[] = {0}; struct { void *a, *b, *c, *d; } st = { arr, arr, arr, 0 }; (void)ia; __libc_init(sp, 0, (int (*)(int, char **, char **))main, &st); }
__asm__(".globl _start\n.thumb_func\n_start: mov r0,sp\n bl start_c\n");
