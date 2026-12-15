/* qrtrls: list QMI services the modem (and ADSP) offer over QRTR. Read-only: sends one lookup, prints the answers. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/time.h>
#define AF_QIPCRTR 42
struct sockaddr_qrtr { unsigned short sq_family; unsigned int sq_node, sq_port; };
struct ctrl { unsigned int cmd; union { struct { unsigned int service, instance, node, port; } s; } u; };
static const char *name(unsigned s) {
    switch (s) { case 1: return "WDS (mobile data)"; case 2: return "DMS (device info)"; case 3: return "NAS (network/signal)";
    case 5: return "WMS (SMS)"; case 9: return "VOICE (calls)"; case 0xb: return "UIM (SIM)"; case 0xc: return "PBM (phonebook)";
    case 0x10: return "LOC (GPS)"; case 0x12: return "IMSS (IMS settings)"; case 0x1a: return "WDA"; case 0x21: return "IMSA (VoLTE status)";
    case 0x22: return "COEX"; case 0x24: return "PDC (modem config)"; case 0x2a: return "DSD"; case 0x2b: return "SSCTL";
    case 0x2f: return "IMS_VT"; case 0x33: return "TMD (thermal)"; case 0x41: return "SERVREG_NOTIF"; case 0x42: return "SERVREG_LOC"; }
    return "";
}
int main(int ac, char **av, char **ev) {
    int fd = socket(AF_QIPCRTR, SOCK_DGRAM, 0); if (fd < 0) { perror("socket"); return 1; }
    struct sockaddr_qrtr me; socklen_t l = sizeof me;
    if (getsockname(fd, (void *)&me, &l)) { perror("getsockname"); return 1; }
    struct sockaddr_qrtr ns = { AF_QIPCRTR, me.sq_node, 0xfffffffe };
    struct ctrl q; memset(&q, 0, sizeof q); q.cmd = 10; /* NEW_LOOKUP, all services */
    if (sendto(fd, &q, sizeof q, 0, (void *)&ns, sizeof ns) < 0) { perror("lookup"); return 1; }
    struct timeval tv = { 3, 0 }; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    printf("local node %u\n", me.sq_node);
    for (;;) {
        struct ctrl r; int n = recv(fd, &r, sizeof r, 0); if (n <= 0) { printf("(timeout)\n"); break; }
        if (r.cmd != 4) continue;
        if (!r.u.s.service && !r.u.s.instance && !r.u.s.node && !r.u.s.port) { printf("end\n"); break; }
        printf("node %2u port %5u service 0x%02x v%u.%u %s\n", r.u.s.node, r.u.s.port, r.u.s.service,
               r.u.s.instance & 0xff, r.u.s.instance >> 8, name(r.u.s.service));
    }
    return 0;
}
__attribute__((visibility("default"))) void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), void *);
static void *arr[8];
void start_c(void *sp) { struct { void *a, *b, *c, *d; } st = { arr, arr, arr, 0 }; __libc_init(sp, 0, main, &st); }
__asm__(".globl _start\n.thumb_func\n_start: mov r0,sp\n bl start_c\n");
