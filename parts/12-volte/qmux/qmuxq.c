/* SPDX-License-Identifier: GPL-2.0-only */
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
	const char *dev = "/dev/smdcntl0";
	const u8 *t, *v;
	int i, n, l, e, cid, bad = 0;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-t") && i + 1 < argc)
			tmo = atoi(argv[++i]);
		else
			dev = argv[i];
	}
	if (tmo < 100 || tmo > 20000)
		tmo = 3000;
	fd = open(dev, O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		printf("%s: %s (dmesg | grep passport-qmux says why)\n", dev, strerror(errno));
		return 1;
	}
	printf("%s opened (the module adopted the channel)\n", dev);

	printf("CTL get version info\n");
	n = request(0, 0, 0x0021, NULL, 0, &t);
	if (n >= 0) {
		e = result(t, n);
		v = tlv(t, n, 0x01, &l);
		printf("  QMI error %d\n", e);
		if (v && l >= 1)
			for (i = 0; i < v[0] && 1 + 5 * i + 5 <= l; i++)
				printf("  service 0x%02x version %u.%u\n", v[1 + 5 * i], le16(v + 2 + 5 * i), le16(v + 4 + 5 * i));
	} else {
		bad = 1;
	}

	printf("DMS get device revision\n");
	cid = get_client(0x02);
	if (cid >= 0) {
		n = request(0x02, cid, 0x0023, NULL, 0, &t);
		if (n >= 0) {
			e = result(t, n);
			v = tlv(t, n, 0x01, &l);
			printf("  QMI error %d; revision \"", e);
			for (i = 0; v && i < l && i < 128; i++)
				putchar(v[i] >= 0x20 && v[i] < 0x7f ? v[i] : '.');
			printf("\"\n");
		} else {
			bad = 1;
		}
		release_client(0x02, cid);
	} else {
		bad = 1;
	}

	printf("NAS get signal strength\n");
	cid = get_client(0x03);
	if (cid >= 0) {
		n = request(0x03, cid, 0x0020, NULL, 0, &t);
		if (n >= 0) {
			static const char *const ri[] = { "none", "cdma1x", "evdo", "amps", "gsm", "umts", "?", "?", "lte" };

			e = result(t, n);
			v = tlv(t, n, 0x01, &l);
			printf("  QMI error %d", e);
			if (v && l >= 2)
				printf("; %d dBm on %s", (signed char)v[0], v[1] < 9 ? ri[v[1]] : "?");
			printf("\n");
		} else {
			bad = 1;
		}
		release_client(0x03, cid);
	} else {
		bad = 1;
	}
	printf("DMS get operating mode\n");
	cid = get_client(0x02);
	if (cid >= 0) {
		n = request(0x02, cid, 0x002D, NULL, 0, &t);
		if (n >= 0) {
			static const char *const om[] = { "online", "low power", "factory test", "offline", "resetting",
							  "shutting down", "persistent low power", "mode-only low power" };
			e = result(t, n);
			v = tlv(t, n, 0x01, &l);
			printf("  QMI error %d; mode %s", e, v && l >= 1 ? (v[0] < 8 ? om[v[0]] : "?") : "-");
			v = tlv(t, n, 0x10, &l);
			if (v && l >= 2)
				printf(", offline reason 0x%04x", le16(v));
			v = tlv(t, n, 0x11, &l);
			if (v && l >= 1)
				printf(", hardware restricted %u", v[0]);
			printf("\n");
		} else {
			bad = 1;
		}
		release_client(0x02, cid);
	} else {
		bad = 1;
	}

	printf("NAS get system selection preference\n");
	cid = get_client(0x03);
	if (cid >= 0) {
		n = request(0x03, cid, 0x0034, NULL, 0, &t);
		if (n >= 0) {
			int k;
			printf("  QMI error %d\n", result(t, n));
			for (k = 0x10; k <= 0x2f; k++) {
				v = tlv(t, n, (u8)k, &l);
				if (!v)
					continue;
				printf("  tlv 0x%02x:", k);
				for (i = 0; i < l && i < 16; i++)
					printf(" %02x", v[i]);
				printf("\n");
			}
		} else {
			bad = 1;
		}
		release_client(0x03, cid);
	}
	printf("NAS get system info (service status per RAT)\n");
	cid = get_client(0x03);
	if (cid >= 0) {
		n = request(0x03, cid, 0x004D, NULL, 0, &t);
		if (n >= 0) {
			static const char *const rn[] = { "cdma", "hdr", "gsm", "wcdma", "lte" };
			static const char *const ss[] = { "no service", "limited", "service", "limited regional", "power save" };
			int k;
			printf("  QMI error %d\n", result(t, n));
			for (k = 0; k < 5; k++) {
				v = tlv(t, n, (u8)(0x10 + k), &l);
				if (v && l >= 2)
					printf("  %s: srv %s, true srv %s\n", rn[k], v[0] < 5 ? ss[v[0]] : "?", v[1] < 5 ? ss[v[1]] : "?");
			}
			v = tlv(t, n, 0x19, &l);	/* LTE sys info: first byte srv_domain_valid, srv_domain, srv_cap_valid, srv_cap, roam_valid, roam, is_sys_forbidden_valid, forbidden */
			if (v && l >= 8)
				printf("  lte: domain valid %u domain %u, forbidden valid %u forbidden %u\n", v[0], v[1], v[6], v[7]);
		} else {
			bad = 1;
		}
		release_client(0x03, cid);
	}

	printf("UIM get card status\n");
	cid = get_client(0x0b);
	if (cid >= 0) {
		n = request(0x0b, cid, 0x002F, NULL, 0, &t);
		if (n >= 0) {
			static const char *const cs[] = { "absent", "present", "error" };
			static const char *const as[] = { "unknown", "detected", "pin1-or-upin-req", "puk1-req",
							  "perso-check", "pin1-blocked", "illegal", "ready" };
			static const char *const at[] = { "unknown", "sim", "usim", "ruim", "csim", "isim" };
			int s, ns, na, k, o;

			e = result(t, n);
			v = tlv(t, n, 0x10, &l);
			printf("  QMI error %d\n", e);
			if (v && l >= 9) {
				ns = v[8]; o = 9;
				for (s = 0; s < ns && o + 6 <= l; s++) {
					printf("  slot %d: card %s, upin state %u\n", s, v[o] < 3 ? cs[v[o]] : "?", v[o + 1]);
					na = v[o + 5]; o += 6;
					for (k = 0; k < na && o + 7 <= l; k++) {
						int aid = v[o + 6];
						if (o + 7 + aid + 7 > l)
							break;
						printf("    app %d: %s, %s, pin1 state %u (retries %u)\n", k,
						       v[o] < 6 ? at[v[o]] : "?", v[o + 1] < 8 ? as[v[o + 1]] : "?",
						       v[o + 7 + aid + 1], v[o + 7 + aid + 2]);
						o += 7 + aid + 7;
					}
				}
			}
		} else {
			bad = 1;
		}
		release_client(0x0b, cid);
	} else {
		bad = 1;
	}

	printf("NAS get serving system\n");
	cid = get_client(0x03);
	if (cid >= 0) {
		n = request(0x03, cid, 0x0024, NULL, 0, &t);
		if (n >= 0) {
			static const char *const rs[] = { "not registered", "registered", "searching", "denied", "unknown" };

			e = result(t, n);
			v = tlv(t, n, 0x01, &l);
			printf("  QMI error %d", e);
			if (v && l >= 5) {
				printf("; %s, cs attach %u, ps attach %u, radio interfaces:", v[0] < 5 ? rs[v[0]] : "?", v[1], v[2]);
				for (i = 0; i < v[4] && 5 + i < l; i++)
					printf(" %u", v[5 + i]);
			}
			v = tlv(t, n, 0x12, &l);
			if (v && l >= 5) {
				printf("; PLMN %u-%u \"", le16(v), le16(v + 2));
				for (i = 0; i < v[4] && 5 + i < l; i++)
					putchar(v[5 + i] >= 0x20 && v[5 + i] < 0x7f ? v[5 + i] : '.');
				printf("\"");
			}
			printf("\n");
		} else {
			bad = 1;
		}
		release_client(0x03, cid);
	} else {
		bad = 1;
	}
	close(fd);
	return bad ? 2 : 0;
}

/* bionic without the NDK's crt: the same start stub as ~/passport-root/modem/qrtrls.c. */
__attribute__((visibility("default"))) void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), void *);
static void *arr[8];
static int main3(int c, char **v, char **e) { (void)e; return main(c, v); }
void start_c(void *sp) { struct { void *a, *b, *c, *d; } st = { arr, arr, arr, 0 }; __libc_init(sp, 0, main3, &st); }
__asm__(".globl _start\n.thumb_func\n_start: mov r0,sp\n bl start_c\n");
