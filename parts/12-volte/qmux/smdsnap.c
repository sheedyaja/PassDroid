/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * smdsnap [-a] [-f FILE] [SMEM_BASE]: read-only snapshot of the modem's SMD edge on the Passport (MSM8974).
 *
 * Maps shared memory (default 0x0fa00000, 2 MiB) through /dev/mem with O_RDONLY and PROT_READ only:
 * this program cannot write anything.  It walks the global SMEM table of contents directly (no
 * hardware mutex is taken: allocated TOC entries never change), and prints:
 *   - SMEM version words and heap state;
 *   - every channel of the SMD allocation tables (items 13 and 266) on edge 0 (the modem; -a: all
 *     edges), with both half-channel headers (item 14+cid / 138+cid): state, DSR CTS CD RI, fHEAD
 *     fTAIL fSTATE fBLOCKREADINTR, tail and head, the bytes pending each way, the FIFO size (item
 *     338+cid / 202+cid), the length word at the modem half's tail (packet framing check), and a
 *     verdict (adoptable as is, the reopen_closed case, the mainline-reset signature, other);
 *   - the SMSM shared state words (item 85) and interrupt masks (item 333, if present);
 *   - the smp2p items 427, 428, 435, 436 (header and entries);
 *   - the modem's failure records as text: item 421 (SSR reason), 6 (DIAG error), 408 (crash log).
 * -f FILE reads a saved 2 MiB SMEM image instead of /dev/mem.
 * Run first at boot, before anything opens a modem channel.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef unsigned int u32;
typedef unsigned char u8;

static const volatile u8 *smem;
static u32 smem_size = 0x200000;

static u32 rd32(u32 off) { return off + 4 <= smem_size ? *(const volatile u32 *)(smem + off) : 0xdeadbeef; }
static u8 rd8(u32 off) { return off < smem_size ? smem[off] : 0xee; }

#define TOC 0xd0	/* proc_comm[4] (64) + version[32] (128) + initialized, free_offset, available, reserved */

/* Item offset and size from the global TOC; 0 when not allocated or not in this region. */
static int item(u32 id, u32 *off, u32 *size)
{
	u32 e = TOC + 16 * id;

	if (id >= 512 || !rd32(e) || (rd32(e + 12) & ~3u))
		return 0;
	*off = rd32(e + 4);
	*size = rd32(e + 8);
	if (*off >= smem_size || *size > smem_size - *off)
		return 0;
	return 1;
}

static const char *ss(u32 s)
{
	static const char *const n[] = { "CLOSED", "OPENING", "OPENED", "FLUSHING", "CLOSING", "RESET", "RESETOPENING" };

	return s < 7 ? n[s] : "?";
}

struct half { u32 state, tail, head; u8 dsr, cts, cd, ri, fhead, ftail, fstate, fbri; };

static void half(u32 o, struct half *h)
{
	h->state = rd32(o);
	h->dsr = rd8(o + 4); h->cts = rd8(o + 5); h->cd = rd8(o + 6); h->ri = rd8(o + 7);
	h->fhead = rd8(o + 8); h->ftail = rd8(o + 9); h->fstate = rd8(o + 10); h->fbri = rd8(o + 11);
	h->tail = rd32(o + 12);
	h->head = rd32(o + 16);
}

static void phalf(const char *who, const struct half *h)
{
	printf("    %-5s %-8s DSR %u CTS %u CD %u RI %u  fHEAD %u fTAIL %u fSTATE %u fBLOCKREADINTR %u  tail 0x%x head 0x%x\n",
	       who, ss(h->state), h->dsr, h->cts, h->cd, h->ri, h->fhead, h->ftail, h->fstate, h->fbri, h->tail, h->head);
}

static void text(u32 id, const char *name, u32 max)
{
	u32 off, size, i;

	if (!item(id, &off, &size)) {
		printf("item %u (%s): not allocated\n", id, name);
		return;
	}
	printf("item %u (%s), %u bytes: \"", id, name, size);
	for (i = 0; i < size && i < max; i++) {
		u8 c = rd8(off + i);

		if (!c)
			break;
		putchar(c >= 0x20 && c < 0x7f && c != '"' ? c : '.');
	}
	printf("\"\n");
}

static void channels(int all)
{
	static const u32 tbl[2][3] = { { 13, 14, 338 }, { 266, 138, 202 } };
	int t;

	for (t = 0; t < 2; t++) {
		u32 toff, tsize, i, n;

		if (!item(tbl[t][0], &toff, &tsize)) {
			printf("channel table item %u: not allocated\n", tbl[t][0]);
			continue;
		}
		n = tsize / 32;
		if (n > 64)
			n = 64;
		printf("channel table item %u at +0x%x, %u bytes (%u entries)\n", tbl[t][0], toff, tsize, n);
		for (i = 0; i < n; i++) {
			u32 e = toff + 32 * i, cid = rd32(e + 20), fl = rd32(e + 24), ref = rd32(e + 28);
			u32 ioff, isize, foff, fsize, half_sz, j;
			struct half a, m;
			char name[21];

			if (!ref)
				continue;
			if (!all && (fl & 0xff) != 0)
				continue;
			for (j = 0; j < 20; j++) {
				u8 c = rd8(e + j);

				name[j] = c >= 0x20 && c < 0x7f ? c : (c ? '.' : 0);
				if (!c)
					break;
			}
			name[20] = 0;
			printf("  %-20s cid %-3u edge %-2u flags 0x%03x (%s) ref %u\n", name, cid, fl & 0xff, fl,
			       fl & 0x200 ? "packet" : fl & 0x100 ? "stream" : "type?", ref);
			if (!item(tbl[t][1] + cid, &ioff, &isize)) {
				printf("    info item %u: not allocated\n", tbl[t][1] + cid);
				continue;
			}
			fsize = 0;
			half_sz = 0;
			if (item(tbl[t][2] + cid, &foff, &fsize))
				half_sz = fsize / 2;
			if (isize != 40) {
				printf("    info item %u: %u bytes (not the byte-based 40): raw", tbl[t][1] + cid, isize);
				for (j = 0; j < isize && j < 80; j += 4)
					printf(" %08x", rd32(ioff + j));
				printf("\n");
				continue;
			}
			half(ioff, &a);
			half(ioff + 20, &m);
			phalf("apps", &a);
			phalf("modem", &m);
			if (half_sz && !(half_sz & (half_sz - 1))) {
				u32 msk = half_sz - 1;
				int idx_ok = a.head < half_sz && a.tail < half_sz && m.head < half_sz && m.tail < half_sz;

				printf("    fifo item %u: %u bytes, %u each way; pending to modem %u, from modem %u%s\n",
				       tbl[t][2] + cid, fsize, half_sz, (a.head - a.tail) & msk, (m.head - m.tail) & msk,
				       idx_ok ? "" : "  INDEX OUTSIDE FIFO");
				if (idx_ok && m.head != m.tail)
					printf("    word at modem tail (next packet length if framed): %u\n",
					       rd32(foff + half_sz + (m.tail & ~3u)));
			} else {
				printf("    fifo item %u: %s (%u bytes)\n", tbl[t][2] + cid, fsize ? "size not a power of two" : "not allocated", fsize);
			}
			if (a.state == 2 && (m.state == 2 || m.state == 3))
				printf("    verdict: both OPENED (adoptable as is)\n");
			else if (a.state == 0 && a.fstate == 1 && m.state == 2 && m.fstate == 0)
				printf("    verdict: apps CLOSED fSTATE=1 (never seen by the modem), modem OPENED: the reopen_closed case%s\n",
				       a.head == 0 && m.tail == 0 && a.fbri == 1 && !a.dsr ? "; mainline qcom_smd_channel_reset() signature (head 0, modem tail 0, fBLOCKREADINTR 1)" : "");
			else
				printf("    verdict: apps %s, modem %s\n", ss(a.state), ss(m.state));
		}
	}
}

static void smp2p(u32 id)
{
	u32 off, size, i, total, valid;

	if (!item(id, &off, &size)) {
		printf("smp2p item %u: not allocated\n", id);
		return;
	}
	total = rd32(off + 12) & 0xffff;
	valid = rd32(off + 12) >> 16;
	printf("smp2p item %u: magic 0x%08x version/features 0x%08x local pid %u remote pid %u entries %u/%u flags 0x%08x\n",
	       id, rd32(off), rd32(off + 4), rd32(off + 8) & 0xffff, rd32(off + 8) >> 16, valid, total, rd32(off + 16));
	for (i = 0; i < valid && i < 16 && 20 + 20 * i + 20 <= size; i++) {
		u32 e = off + 20 + 20 * i, j;
		char name[17];

		for (j = 0; j < 16; j++) {
			u8 c = rd8(e + j);

			name[j] = c >= 0x20 && c < 0x7f ? c : (c ? '.' : 0);
			if (!c)
				break;
		}
		name[16] = 0;
		printf("  entry %-16s value 0x%08x\n", name, rd32(e + 16));
	}
}

int main(int argc, char **argv)
{
	unsigned long base = 0x0fa00000;
	const char *path = "/dev/mem";
	int all = 0, fd, i;
	u32 off, size;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-a"))
			all = 1;
		else if (!strcmp(argv[i], "-f") && i + 1 < argc) {
			path = argv[++i];
			base = 0;
		} else
			base = strtoul(argv[i], NULL, 0);
	}
	if (base & 0xfff) {
		fprintf(stderr, "base not page aligned\n");
		return 2;
	}
	fd = open(path, O_RDONLY | O_SYNC);
	if (fd < 0) {
		perror(path);
		return 1;
	}
	smem = mmap(NULL, smem_size, PROT_READ, MAP_SHARED, fd, (off_t)base);
	if (smem == MAP_FAILED) {
		perror("mmap");
		return 1;
	}
	printf("smdsnap: SMEM 0x%08lx (read only)\n", base);
	printf("version words:");
	for (i = 0; i < 32; i++)
		if (rd32(64 + 4 * i))
			printf(" [%d]=0x%08x", i, rd32(64 + 4 * i));
	printf("\nheap: initialized %u free_offset 0x%x available 0x%x\n", rd32(192), rd32(196), rd32(200));
	if (rd32(192) != 1)
		printf("WARNING: heap not initialized: wrong base?\n");

	channels(all);

	if (item(85, &off, &size)) {
		printf("smsm item 85, %u bytes:", size);
		for (i = 0; i < 8 && 4u * i < size; i++)
			printf(" [%d]=0x%08x", i, rd32(off + 4 * i));
		printf("   (0 apps, 1 modem)\n");
	} else {
		printf("smsm item 85: not allocated\n");
	}
	if (item(333, &off, &size)) {
		printf("smsm intr mask item 333, %u bytes:", size);
		for (i = 0; i < 16 && 4u * i < size; i++)
			printf(" %08x", rd32(off + 4 * i));
		printf("\n");
	}
	smp2p(427);
	smp2p(428);
	smp2p(435);
	smp2p(436);
	text(421, "SSR reason, modem", 160);
	text(6, "DIAG error message", 160);
	text(408, "error crash log", 200);
	munmap((void *)smem, smem_size);
	close(fd);
	return 0;
}

#ifndef HOSTTEST
/* bionic without the NDK's crt: the same start stub as ~/passport-root/modem/qrtrls.c. */
__attribute__((visibility("default"))) void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), void *);
static void *arr[8];
static int main3(int c, char **v, char **e) { (void)e; return main(c, v); }
void start_c(void *sp) { struct { void *a, *b, *c, *d; } st = { arr, arr, arr, 0 }; __libc_init(sp, 0, main3, &st); }
__asm__(".globl _start\n.thumb_func\n_start: mov r0,sp\n bl start_c\n");
#endif
