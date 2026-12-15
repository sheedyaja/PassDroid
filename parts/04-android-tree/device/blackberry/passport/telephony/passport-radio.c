/* SPDX-License-Identifier: GPL-2.0-only */
/* radio online|lpm [DEVICE]: one DMS set operating mode (0x002E) through passport-qmux (needs allow_mode=1).
 * Not persistent: the modem forgets it at its next start. Built like qmuxq (shares its request code). */

/*
 * qmuxq [DEVICE] [-t MS]: read-only QMI test client for passport-qmux's /dev/smdcntlN (default
 * /dev/smdcntl0 = DATA5_CNTL).  One write() is one QMUX message, one read() one message.
 *
 *   1. CTL get version info (0x0021)                 -> the services the port offers
 *   2. CTL get client ID for DMS (0x0022)
 *      DMS get device revision ID (0x0023)           -> firmware revision string
 *      CTL release client ID (0x0023)
 *   3. CTL get client ID for NAS
 *      NAS get signal strength (0x0020)              -> dBm and radio interface
 *      CTL release client ID
 *   4. UIM get card status (0x002F), NAS get serving system (0x0024)
 *
 * Every request is in the module's default (read-only) allow-list; client IDs are always given
 * back (and the module releases any this file still holds at close).  Messages that are not the
 * expected answer (indications for BB10's clients) print only service, client, message, length.
 * Exit status: 0 all answered, 1 device error, 2 timeout or refused.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef unsigned char u8;
typedef unsigned short u16;

static int fd = -1, tmo = 3000;
static u8 ctl_txn, rbuf[4096];
static u16 svc_txn;

static u16 le16(const u8 *p) { return p[0] | p[1] << 8; }

static long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

/* Sends one request; waits for its answer; returns the answer length (TLVs at *tlv) or -errno. */
static int request(u8 svc, u8 client, u16 msg, const u8 *tlvs, int tlen, const u8 **tlv)
{
	u8 b[512];
	int n = 0, hdr = svc ? 7 : 6, qlen = 5 + hdr + tlen;
	u16 txn;
	long until;

	b[n++] = 0x01; b[n++] = qlen & 0xff; b[n++] = qlen >> 8; b[n++] = 0x00; b[n++] = svc; b[n++] = client;
	b[n++] = 0x00;
	if (!svc) {
		if (!++ctl_txn)
			ctl_txn = 1;
		txn = ctl_txn;
		b[n++] = (u8)txn;
	} else {
		if (!++svc_txn)
			svc_txn = 1;
		txn = svc_txn;
		b[n++] = txn & 0xff; b[n++] = txn >> 8;
	}
	b[n++] = msg & 0xff; b[n++] = msg >> 8; b[n++] = tlen & 0xff; b[n++] = tlen >> 8;
	memcpy(b + n, tlvs, tlen);
	n += tlen;
	if (write(fd, b, n) != n) {
		int e = errno;

		printf("  write svc 0x%02x msg 0x%04x: %s%s\n", svc, msg, strerror(e),
		       e == EPERM ? " (refused by the module's allow-list)" : "");
		return -e;
	}
	until = now_ms() + tmo;
	for (;;) {
		struct pollfd p = { fd, POLLIN, 0 };
		long left = until - now_ms();
		int r, h;

		if (left <= 0 || (r = poll(&p, 1, (int)left)) == 0) {
			printf("  svc 0x%02x msg 0x%04x: no answer in %d ms\n", svc, msg, tmo);
			return -ETIMEDOUT;
		}
		if (r < 0 && errno == EINTR)
			continue;
		if (r < 0 || (p.revents & (POLLERR | POLLHUP))) {
			printf("  poll: channel stopped by the module (see dmesg, /proc/passport_qmux)\n");
			return -ENETRESET;
		}
		r = read(fd, rbuf, sizeof(rbuf));
		if (r < 0) {
			printf("  read: %s\n", strerror(errno));
			return -errno;
		}
		if (r < 12 || rbuf[0] != 0x01) {
			printf("  a %d-byte packet that is not QMUX\n", r);
			continue;
		}
		h = rbuf[4] ? 13 : 12;
		if (r >= h && rbuf[4] == svc && rbuf[5] == client &&
		    (svc ? ((rbuf[6] & 0x06) == 0x02 && le16(rbuf + 7) == txn) : ((rbuf[6] & 0x03) == 0x01 && rbuf[7] == txn)) &&
		    le16(rbuf + h - 4) == msg && h + le16(rbuf + h - 2) <= r) {
			*tlv = rbuf + h;
			return le16(rbuf + h - 2);
		}
		printf("  (other message: svc 0x%02x client %u msg 0x%04x, %d bytes)\n", rbuf[4], rbuf[5],
		       r >= h ? le16(rbuf + h - 4) : 0, r);
	}
}

static const u8 *tlv(const u8 *t, int n, u8 type, int *len)
{
	int i = 0;

	while (i + 3 <= n) {
		int l = le16(t + i + 1);

		if (i + 3 + l > n)
			return NULL;
		if (t[i] == type) {
			*len = l;
			return t + i + 3;
		}
		i += 3 + l;
	}
	return NULL;
}

/* QMI result TLV 0x02: 0 success, else the error code; -1 when absent. */
static int result(const u8 *t, int n)
{
	int l;
	const u8 *r = tlv(t, n, 0x02, &l);

	if (!r || l < 4)
		return -1;
	return le16(r) ? le16(r + 2) : 0;
}

static int get_client(u8 svc)
{
	const u8 *t;
	u8 q[4] = { 0x01, 0x01, 0x00, svc };
	int n = request(0, 0, 0x0022, q, 4, &t), l, e;
	const u8 *v;

	if (n < 0)
		return n;
	e = result(t, n);
	v = tlv(t, n, 0x01, &l);
	if (e || !v || l != 2 || v[0] != svc) {
		printf("  CTL get client ID for 0x%02x: QMI error %d\n", svc, e);
		return -EIO;
	}
	printf("  client ID %u for service 0x%02x\n", v[1], svc);
	return v[1];
}

static void release_client(u8 svc, u8 cid)
{
	const u8 *t;
	u8 q[5] = { 0x01, 0x02, 0x00, svc, cid };
	int n = request(0, 0, 0x0023, q, 5, &t);

	if (n >= 0)
		printf("  client ID %u released: QMI error %d\n", cid, result(t, n));
}

int main(int argc, char **argv)
{
	const u8 *t;
	int cid, n, e, l;
	const u8 *v;
	u8 mode;
	const char *dev = argc > 2 ? argv[2] : "/dev/smdcntl0";

	if (argc < 2 || (strcmp(argv[1], "online") && strcmp(argv[1], "lpm") && strcmp(argv[1], "register"))) {
		printf("usage: radio online|lpm|register [DEVICE]\n");
		return 1;
	}
	mode = strcmp(argv[1], "online") ? 1 : 0;
	fd = open(dev, O_RDWR);
	if (fd < 0) {
		printf("%s: %s\n", dev, strerror(errno));
		return 1;
	}
	if (!strcmp(argv[1], "register")) {
		u8 q[4] = { 0x01, 0x01, 0x00, 0x01 };	/* TLV 0x01 action = automatic */

		cid = get_client(0x03);
		if (cid < 0)
			return 2;
		n = request(0x03, cid, 0x0022, q, 4, &t);
		if (n >= 0)
			printf("initiate network register (automatic): QMI error %d\n", result(t, n));
		release_client(0x03, cid);
		close(fd);
		return 0;
	}
	cid = get_client(0x02);
	if (cid < 0)
		return 2;
	{
		u8 q[4] = { 0x01, 0x01, 0x00, mode };
		n = request(0x02, cid, 0x002E, q, 4, &t);
	}
	if (n >= 0)
		printf("set operating mode %s: QMI error %d\n", argv[1], result(t, n));
	n = request(0x02, cid, 0x002D, NULL, 0, &t);
	if (n >= 0) {
		e = result(t, n);
		v = tlv(t, n, 0x01, &l);
		printf("operating mode now: %d (QMI error %d; 0 online, 1 low power, 5 shutting down)\n", v && l ? v[0] : -1, e);
	}
	release_client(0x02, cid);
	close(fd);
	return 0;
}

#ifdef PASSPORT_STANDALONE
/* bionic without the NDK's crt: the same start stub as ~/passport-root/modem/qrtrls.c. */
__attribute__((visibility("default"))) void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), void *);
static void *arr[8];
static int main3(int c, char **v, char **e) { (void)e; return main(c, v); }
void start_c(void *sp) { struct { void *a, *b, *c, *d; } st = { arr, arr, arr, 0 }; __libc_init(sp, 0, main3, &st); }
__asm__(".globl _start\n.thumb_func\n_start: mov r0,sp\n bl start_c\n");
#endif
