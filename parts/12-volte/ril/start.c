int main(int, char **);
/* bionic without the NDK's crt: the same start stub as ~/passport-root/modem/qrtrls.c. */
__attribute__((visibility("default"))) void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), void *);
static void *arr[8];
static int main3(int c, char **v, char **e) { (void)e; return main(c, v); }
void start_c(void *sp) { struct { void *a, *b, *c, *d; } st = { arr, arr, arr, 0 }; __libc_init(sp, 0, main3, &st); }
__asm__(".globl _start\n.thumb_func\n_start: mov r0,sp\n bl start_c\n");
