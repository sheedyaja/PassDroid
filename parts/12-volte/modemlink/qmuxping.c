/* qmuxping CHANNEL: open an SMD channel through /dev/rpmsg_ctrl1 (modem edge) and send one QMI CTL "Get Version Info"
   (read-only). Prints the reply: the list of QMI services and versions the modem offers on that channel. */
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <dirent.h>
#include <sys/ioctl.h>
struct ept { char name[32]; unsigned int src, dst; };
#define CREATE _IOW(0xb5, 0x1, struct ept)
#define DESTROY _IO(0xb5, 0x2)
static int newest(char *out) { DIR *d = opendir("/dev"); struct dirent *e; int best = -1, n;
  while ((e = readdir(d))) if (sscanf(e->d_name, "rpmsg%d", &n) == 1 && !strchr(e->d_name, '_') && n > best) best = n;
  closedir(d); if (best < 0) return -1; sprintf(out, "/dev/rpmsg%d", best); return 0; }
int main(int ac, char **av, char **ev) {
  const char *ch = ac > 1 ? av[1] : "DATA5_CNTL"; char dev[64];
  int c = open("/dev/rpmsg_ctrl1", O_RDWR); if (c < 0) { perror("ctrl1"); return 1; }
  struct ept e; memset(&e, 0, sizeof e); strncpy(e.name, ch, 31); e.src = 0xffffffff; e.dst = 0xffffffff;
  if (ioctl(c, CREATE, &e)) { perror("create endpoint"); return 1; }
  usleep(300000); if (newest(dev)) { printf("no rpmsg node\n"); return 1; }
  int f = open(dev, O_RDWR); if (f < 0) { perror(dev); return 1; }
  printf("%s opened as %s\n", ch, dev);
  unsigned char q[] = { 0x01, 0x0b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x21, 0x00, 0x00, 0x00 };
  if (write(f, q, sizeof q) != sizeof q) { perror("write"); }
  struct pollfd p = { f, POLLIN, 0 }; unsigned char b[2048]; int n, i, k;
  for (k = 0; k < 3 && poll(&p, 1, 3000) > 0; k++) {
    n = read(f, b, sizeof b); printf("reply %d bytes:", n); for (i = 0; i < n; i++) printf(" %02x", b[i]); printf("\n");
    /* CTL Get Version reply: TLV 0x01 = list of (service u8, major u16, minor u16) */
    for (i = 12; n > 12 && i + 3 <= n;) { int t = b[i], l = b[i+1] | b[i+2] << 8; if (t == 1 && i + 4 <= n) {
        int cnt = b[i+3], j; for (j = 0; j < cnt && i + 4 + j*5 + 5 <= n; j++) { unsigned char *s = b + i + 4 + j*5;
          printf("  service 0x%02x v%d.%d\n", s[0], s[1] | s[2] << 8, s[3] | s[4] << 8); } }
      i += 3 + l; }
  }
  if (k == 0) printf("no reply in 3 s\n");
  close(f); ioctl(c, DESTROY); return 0;
}
__attribute__((visibility("default"))) void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), void *);
static void *arr[8];
void start_c(void *sp) { struct { void *a, *b, *c, *d; } st = { arr, arr, arr, 0 }; __libc_init(sp, 0, main, &st); }
__asm__(".globl _start\n.thumb_func\n_start: mov r0,sp\n bl start_c\n");
