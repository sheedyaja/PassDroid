// SPDX-License-Identifier: GPL-2.0-only
/*
 * passport-qmux: the modem's QMUX control channels on the BlackBerry Passport (MSM8974), adopted
 * as BB10 left them, offered as /dev/smdcntl0-9.  Out-of-tree module for mainline Linux 7.3.
 *
 * Port of bb2droid's arch/arm/mach-msm/board-q20-modem.c (BlackBerry Classic, MSM8960;
 * kernel/msm8960/patches 0116, 0120, 0121, 0124, 0129; Copyright The bb2droid Authors,
 * GPL-2.0-only).  What changed for the Passport and mainline:
 *   - shared memory through qcom_smem_get() (SMEM at 0x0fa00000) instead of smem_get_entry();
 *   - modem -> apps interrupt: GIC SPI 25, rising edge, mapped from the "interrupts" property of
 *     /soc/remoteproc@fc880000/smd-edge (the remoteproc node stays disabled; this module never
 *     probes it and CONFIG_QCOM_Q6V5_MSS stays off);
 *   - apps -> modem kick: APCS IPC 0xf9011008 bit 12, sent through the mailbox channel the same
 *     smd-edge node names (mboxes = <&apcs 12>), exactly as qcom_smd_signal_channel() does.  The
 *     Classic's bit 3 is not used anywhere here;
 *   - the default allow-list is read-only: WDS start/stop network (and set IP family) need
 *     allow_wds=1, SMS (WMS) allow_wms=1, call control (VOICE) allow_voice=1, all off by default;
 *     CTL sync (0x27, releases BB10's clients too) is not allowed at all (the RIL never sends it);
 *   - reopen_closed=1 (off by default), see pq_reopen() below;
 *   - a loadable module (rmmod works when no device is open) with /proc/passport_qmux.
 *
 *   /dev/smdcntl0..4   DATA5_CNTL..DATA9_CNTL    (cid 38..42 on the Passport)
 *   /dev/smdcntl5..9   DATA12_CNTL..DATA16_CNTL  (cid 43..47)
 *
 * At load: read only.  The SMD channel table (SMEM item 13), the ten channels' half-channel
 * headers (item 14 + cid) and FIFOs (item 338 + cid) are located, the devices registered and the
 * mailbox channel requested (requesting writes nothing).  No interrupt is taken and nothing is
 * written to shared memory or to the IPC register before a device is opened.
 *
 * The first open of a device adopts its channel:
 *   check  both halves OPENED (the modem's may be FLUSHING), every index inside the FIFO, a
 *          packet channel of edge 0, FIFO a power of two; otherwise the open fails and nothing
 *          is written (with reopen_closed=1, see pq_reopen(), one more case is adopted);
 *   write  in the two headers only what an SMD driver writes for an OPENED channel:
 *            ours (tx half):      head (after a packet), fHEAD and fTAIL (set);
 *            the modem's (rx):    tail (after we read), fHEAD, fTAIL, fSTATE (cleared when seen);
 *          state words never (except reopen_closed); our FIFO half between our head and the
 *          modem's tail;
 *   kick   mailbox apcs channel 12 after a write or a read;
 *   irq    GIC SPI 25, requested at the first adoption.
 * Packets the modem queued for BB10's QMUX clients are read and dropped at adoption, and so are
 * packets that arrive while no one has the device open.  Never touched: SMSM, smp2p, PIL,
 * remoteproc, any other channel (IPCRTR, DIAG, DATA1 ...), the SMEM allocator, any modem EFS.
 *
 * A device file (as bb2droid's RIL expects, qmi.c): one write() sends one QMUX message (if_type
 * 0x01 included; at most FIFO half - 1 - 20 bytes); one read() returns one message (EMSGSIZE if
 * the buffer is shorter; the message stays queued).  Modem packets longer than a FIFO half are
 * collected in pieces up to 2048 bytes (QMI_MAX_MSG); longer ones (to 65535) are read and
 * dropped.  poll(): POLLIN, POLLOUT when 256 bytes fit, POLLERR|POLLHUP when stopped.  One
 * opener per device (EBUSY).  If the modem leaves OPENED, or a header has a length of 0 or above
 * 65535, the channel stops until the module is reloaded (ENETRESET).  At a panic or a reboot the
 * interrupt is disabled and nothing more is written.
 *
 * Every write must be one QMUX message from a control point with one QMI request in the
 * allow-list (pq_allowed[]); a service message must use a client ID the same open file obtained
 * (read from the CTL get client ID answers); CTL release only one of those.  At the last close
 * the client IDs the file still holds are released (CTL 0x23).  Anything else: EPERM.
 *
 * Do not load together with passport-modemlink.ko (mainline qcom_smd on the same edge): it
 * resets every channel of the edge (qcom_smd_create_channel() -> qcom_smd_channel_reset()).
 * The second one loaded fails: the mailbox channel and the interrupt are exclusive.
 */
#define pr_fmt(fmt) "passport-qmux: " fmt

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/list.h>
#include <linux/spinlock.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/delay.h>
#include <linux/sched.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/poll.h>
#include <linux/uaccess.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/notifier.h>
#include <linux/panic_notifier.h>
#include <linux/reboot.h>
#include <linux/ratelimit.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/property.h>
#include <linux/mailbox_client.h>
#include <linux/soc/qcom/smem.h>

#define PQ_EDGE_PATH	"/soc/remoteproc@fc880000/smd-edge"
#define PQ_MBOX_BIT	12		/* APCS IPC bit of the modem SMD edge on MSM8974 (not the Classic's 3) */
#define PQ_EDGE_ID	0		/* SMD edge apps <-> modem */
#define PQ_REMOTE_PID	1		/* SMEM host of the modem (fallback lookup) */

#define PQ_ALLOC_TBL	13		/* SMD channel allocation table */
#define PQ_INFO_BASE	14		/* + cid: the two half-channel headers */
#define PQ_FIFO_BASE	338		/* + cid: the FIFO, tx half then rx half (as qcom_smd.c) */
#define PQ_ALLOC_N	64
#define PQ_SMSM_ITEM	85		/* SMSM shared state: apps word 0, modem word 1 (read only) */
#define PQ_SSR_ITEM	421		/* modem subsystem-restart reason (read only) */

#define PQ_FLAG_EDGE	0xff
#define PQ_FLAG_STREAM	BIT(8)
#define PQ_FLAG_PACKET	BIT(9)

#define PQ_HDR		20		/* SMD packet header: length, four zero words */
#define PQ_NCH		10
#define PQ_Q_PKTS	64		/* queued for a reader, oldest dropped beyond */
#define PQ_POLLOUT	256
#define PQ_CIDS		32		/* client IDs one file may hold */
#define PQ_MAX_PKT	2048		/* longest packet queued for a reader (the RIL's QMI_MAX_MSG) */
#define PQ_LONG_MAX	65535		/* longest packet read and dropped; beyond: framing lost */

enum { SS_CLOSED, SS_OPENING, SS_OPENED, SS_FLUSHING, SS_CLOSING, SS_RESET, SS_RESET_OPENING };

#define QMI_CTL		0x00
#define QMI_WDS		0x01
#define QMI_DMS		0x02
#define QMI_NAS		0x03
#define QMI_WMS		0x05
#define QMI_VOICE	0x09
#define QMI_UIM		0x0B
#define QMI_WDA		0x1A

static bool reopen_closed;
module_param(reopen_closed, bool, 0444);
MODULE_PARM_DESC(reopen_closed,
		 "also adopt a channel whose apps half is CLOSED with fSTATE=1 while the modem half is OPENED with fSTATE=0 (default 0)");
static bool allow_wds;
module_param(allow_wds, bool, 0444);
MODULE_PARM_DESC(allow_wds, "allow WDS start/stop network and set IP family (default 0: read-only)");
static bool allow_wms;
module_param(allow_wms, bool, 0444);
MODULE_PARM_DESC(allow_wms, "allow the RIL's SMS (WMS) messages (default 0)");
static bool allow_voice;
module_param(allow_voice, bool, 0444);
MODULE_PARM_DESC(allow_voice, "allow the RIL's call control (VOICE) messages (default 0)");
static bool allow_mode;
module_param(allow_mode, bool, 0444);
MODULE_PARM_DESC(allow_mode, "allow DMS set operating mode online (0) / low power (1) and NAS initiate network register automatic; not kept by the modem across its restart (default 0)");

static const char *const pq_names[PQ_NCH] = {
	"DATA5_CNTL", "DATA6_CNTL", "DATA7_CNTL", "DATA8_CNTL", "DATA9_CNTL",
	"DATA12_CNTL", "DATA13_CNTL", "DATA14_CNTL", "DATA15_CNTL", "DATA16_CNTL",
};

/* SMEM item 13 entry (qcom_smd.c struct smd_alloc_elm). */
struct pq_alloc {
	char name[20];
	__le32 cid;
	__le32 flags;
	__le32 ref_count;
} __packed;

/* One half-channel header, byte-based flags (qcom_smd.c struct smd_channel_info), 20 bytes. */
struct pq_half {
	__le32 state;
	u8 fDSR, fCTS, fCD, fRI, fHEAD, fTAIL, fSTATE, fBLOCKREADINTR;
	__le32 tail;
	__le32 head;
};

/* Item 14 + cid: tx = the apps half (we write head, the modem writes tail), rx = the modem's. */
struct pq_pair {
	struct pq_half tx;
	struct pq_half rx;
};
static_assert(sizeof(struct pq_pair) == 40);
static_assert(sizeof(struct pq_alloc) == 32);

struct pq_pkt {
	struct list_head list;
	u32 len;
	u8 data[];
};

static struct pq_ch {
	const char *name;
	bool found;			/* in the channel table at load */
	bool adopted;			/* checked and taken over */
	bool reopened;			/* adopted through reopen_closed */
	bool broken;			/* stopped until reload */
	bool rx_more;			/* pq_rx() stopped on its byte budget */
	bool open;			/* a file has the device */
	u32 cid, flags;
	struct pq_pair __iomem *sh;
	u8 __iomem *tx_fifo;		/* our half of the FIFO item */
	u8 __iomem *rx_fifo;		/* the modem's half */
	u32 fifo_size;			/* bytes per half, a power of two */
	u32 rx_left, rx_len;		/* the packet whose header was read: bytes still to read, its length */
	struct pq_pkt *rx_pkt;		/* its buffer, filled as it arrives; NULL: read and dropped */
	bool rx_stale_part;		/* its header was read while adopting: drop it too */
	spinlock_t rx_lock;		/* reading: rx_*, the queue, the modem's tail and flags, own_* */
	spinlock_t tx_lock;		/* writing: our head and fHEAD */
	struct mutex wlock;		/* one writer at a time */
	struct list_head q;		/* received packets for the reader */
	unsigned int q_n;
	wait_queue_head_t rq, wq;
	const char *why;		/* why it is broken */
	u8 own_svc[PQ_CIDS], own_cid[PQ_CIDS];	/* client IDs the open file obtained */
	unsigned int own_n;
	unsigned long opens, tx_pkts, rx_pkts, rx_stale, rx_unread, rx_overflow, rx_long, refused, tx_full;
	unsigned long cids_got, cids_released;
} pq_ch[PQ_NCH];

static struct {
	struct mutex lock;		/* opening, adopting, the interrupt */
	bool irq_on;
	bool stopped;			/* a panic or a reboot: nothing more is written */
	int irq;
	unsigned long irqs;
	struct platform_device *pdev;	/* mailbox client device, parent of the nodes */
	struct mbox_client mcl;
	struct mbox_chan *mbox;
	dev_t devt;
	struct cdev cdev;
	bool cdev_added;
	struct class *class;
	u32 __iomem *smsm;		/* item 85, read only */
	size_t smsm_n;
	char ssr[96];			/* item 421 at load, printable */
} pq = {
	.lock = __MUTEX_INITIALIZER(pq.lock),
	.irq = -1,
};

/* ---- shared memory ------------------------------------------------------------------- */

/* The global SMEM table (where the Passport's SMD items were measured), then the modem's host. */
static void __iomem *pq_smem_get(unsigned int item, size_t *size)
{
	void *p = qcom_smem_get(QCOM_SMEM_HOST_ANY, item, size);

	if (IS_ERR(p) && PTR_ERR(p) != -EPROBE_DEFER)
		p = qcom_smem_get(PQ_REMOTE_PID, item, size);
	return (void __force __iomem *)p;
}

#define RD(f)		readl(&(f))
#define WR(f, v)	writel((v), &(f))
#define RDB(f)		readb(&(f))
#define WRB(f, v)	writeb((v), &(f))

/* The apps -> modem SMD interrupt (qcom_smd_signal_channel()); the only IPC writer. */
static void pq_kick(void)
{
	if (pq.stopped || !pq.mbox)
		return;
	mb();
	mbox_send_message(pq.mbox, NULL);
	mbox_client_txdone(pq.mbox, 0);
}

/* Copy n bytes into our FIFO half at offset off, wrapping (n < fifo_size). */
static void pq_fifo_put(struct pq_ch *ch, u32 off, const void *src, u32 n)
{
	u32 first = min(n, ch->fifo_size - off);

	memcpy_toio(ch->tx_fifo + off, src, first);
	if (n > first)
		memcpy_toio(ch->tx_fifo, (const u8 *)src + first, n - first);
}

static void pq_fifo_get(struct pq_ch *ch, u32 off, void *dst, u32 n)
{
	u32 first = min(n, ch->fifo_size - off);

	memcpy_fromio(dst, ch->rx_fifo + off, first);
	if (n > first)
		memcpy_fromio((u8 *)dst + first, ch->rx_fifo, n - first);
}

/* ---- the QMI allow-list -------------------------------------------------------------- */

/*
 * (service, message) a control point may always send: the read-only subset of what bb2droid's
 * qmi-query and RIL send (bb2droid patch 0120 / 0129), plus client ID management.
 */
static const struct { u8 svc; u16 msg; } pq_allowed[] = {
	/* CTL: version info, get and release a client ID (own IDs only).  No sync (0x27). */
	{ QMI_CTL, 0x0021 }, { QMI_CTL, 0x0022 }, { QMI_CTL, 0x0023 },
	/* WDS reads: packet service status, profile list, profile settings, runtime settings,
	 * current data bearer, default profile number (get) */
	{ QMI_WDS, 0x0022 }, { QMI_WDS, 0x002A }, { QMI_WDS, 0x002B }, { QMI_WDS, 0x002D },
	{ QMI_WDS, 0x0044 }, { QMI_WDS, 0x0049 },
	/* WDA: get data format */
	{ QMI_WDA, 0x0021 },
	/* DMS: capabilities, revision, IDs, operating mode (get) */
	{ QMI_DMS, 0x0020 }, { QMI_DMS, 0x0023 }, { QMI_DMS, 0x0025 }, { QMI_DMS, 0x002D },
	/* NAS: signal strength, serving system, system selection preference (get), system info,
	 * signal info */
	{ QMI_NAS, 0x0020 }, { QMI_NAS, 0x0024 }, { QMI_NAS, 0x0034 }, { QMI_NAS, 0x004D },
	{ QMI_NAS, 0x004F },
	/* UIM: read transparent, read record, file attributes, card status */
	{ QMI_UIM, 0x0020 }, { QMI_UIM, 0x0021 }, { QMI_UIM, 0x0024 }, { QMI_UIM, 0x002F },
};

/*
 * Behind parameters (all off by default), each with the TLV types it may carry (tlvs) and must
 * carry (need), as bb2droid 0120 (WDS) and 0124 (WMS, VOICE):
 *   WDS   0x0020 start network      0x31 profile, 0x14 APN, 0x19 IP family (no 0x33 autoconnect,
 *                                   no credentials: autoconnect persists in the modem)
 *   WDS   0x0021 stop network       0x01 packet data handle (no 0x10 autoconnect)
 *   WDS   0x004D set IP family      0x01
 *   WMS   0x0001 set event report   0x10;  0x0020 raw send 0x01;  0x0022 raw read 0x01 0x10;
 *         0x0034 get SMSC;  0x0037 send ack 0x01 (0x11)
 *   VOICE 0x0003 indication register 0x13;  0x0020 dial 0x01 (0x11);  0x0021 end 0x01;
 *         0x0022 answer 0x01;  0x0029/0x002A start/stop continuous DTMF 0x01;  0x002F all call info
 * Never: WMS delivery setting, delete, memory status, primary client, SMSC write; VOICE manage
 * calls, burst DTMF, supplementary services, USSD, settings; DMS set operating mode other than
 * online/low power (allow_mode); any write
 * of a profile, the SIM, the network selection or NV/EFS.
 */
enum { PQ_OPT_WDS, PQ_OPT_WMS, PQ_OPT_VOICE, PQ_OPT_MODE };

static const struct {
	u8 svc;
	u16 msg;
	u8 opt;
	const char *tlvs, *need;
} pq_allowed_opt[] = {
	{ QMI_WDS, 0x0020, PQ_OPT_WDS, "\x14\x19\x31", "" },
	{ QMI_WDS, 0x0021, PQ_OPT_WDS, "\x01", "\x01" },
	{ QMI_WDS, 0x004D, PQ_OPT_WDS, "\x01", "\x01" },
	{ QMI_WMS, 0x0001, PQ_OPT_WMS, "\x10", "\x10" },
	{ QMI_WMS, 0x0020, PQ_OPT_WMS, "\x01", "\x01" },
	{ QMI_WMS, 0x0022, PQ_OPT_WMS, "\x01\x10", "\x01\x10" },
	{ QMI_WMS, 0x0034, PQ_OPT_WMS, "", "" },
	{ QMI_WMS, 0x0037, PQ_OPT_WMS, "\x01\x11", "\x01" },
	{ QMI_VOICE, 0x0003, PQ_OPT_VOICE, "\x13", "\x13" },
	{ QMI_VOICE, 0x0020, PQ_OPT_VOICE, "\x01\x11", "\x01" },
	{ QMI_VOICE, 0x0021, PQ_OPT_VOICE, "\x01", "\x01" },
	{ QMI_VOICE, 0x0022, PQ_OPT_VOICE, "\x01", "\x01" },
	{ QMI_VOICE, 0x0029, PQ_OPT_VOICE, "\x01", "\x01" },
	{ QMI_VOICE, 0x002A, PQ_OPT_VOICE, "\x01", "\x01" },
	{ QMI_VOICE, 0x002F, PQ_OPT_VOICE, "", "" },
	{ QMI_DMS, 0x002E, PQ_OPT_MODE, "\x01", "\x01" },	/* value checked below: 0 or 1 */
	{ QMI_NAS, 0x0022, PQ_OPT_MODE, "\x01", "\x01" },	/* initiate network register: automatic only, checked below */
};

static bool pq_opt_on(u8 opt)
{
	return opt == PQ_OPT_WDS ? allow_wds : opt == PQ_OPT_WMS ? allow_wms : opt == PQ_OPT_VOICE ? allow_voice : allow_mode;
}

static u16 pq_le16(const u8 *p)
{
	return p[0] | (p[1] << 8);
}

/* The TLV of type t inside b[from..n): its value and length, or NULL.  Bounds-checked. */
static const u8 *pq_tlv(const u8 *b, size_t from, size_t n, u8 t, u16 *len)
{
	while (from + 3 <= n) {
		u16 l = pq_le16(b + from + 1);

		if (from + 3 + l > n)
			return NULL;
		if (b[from] == t) {
			*len = l;
			return b + from + 3;
		}
		from += 3 + l;
	}
	return NULL;
}

/* Every TLV of b[from..n) has a type in ok (the walk was checked by the caller). */
static bool pq_tlvs_only(const u8 *b, size_t from, size_t n, const char *ok, size_t nok)
{
	for (; from + 3 <= n; from += 3 + pq_le16(b + from + 1))
		if (!memchr(ok, b[from], nok))
			return false;
	return true;
}

/* rx_lock held */
static int pq_own_find(struct pq_ch *ch, u8 svc, u8 cid)
{
	unsigned int i;

	for (i = 0; i < ch->own_n; i++)
		if (ch->own_svc[i] == svc && ch->own_cid[i] == cid)
			return i;
	return -1;
}

/*
 * One QMUX message from a control point with one QMI request:
 *   QMUX  if_type 1, length (u16, everything after if_type), flags 0, service, client
 *   QMI   CTL:   flags 0, transaction u8,  message u16, TLV length u16, TLVs
 *         other: flags 0, transaction u16, message u16, TLV length u16, TLVs
 * The TLVs must fill the message exactly.  Returns 0, -EPERM or -EPROTO; *rel: index of the
 * own client ID a CTL release gives back, or -1.
 */
static int pq_qmi_check(struct pq_ch *ch, const u8 *b, size_t n, u8 *svc, u16 *msg, int *rel)
{
	unsigned long flags;
	const char *need;
	const u8 *v;
	size_t hdr, off;
	unsigned int i;
	u16 l;
	int rc = 0;

	*rel = -1;
	if (n < 12 || b[0] != 0x01 || pq_le16(b + 1) != n - 1 || b[3] != 0x00)
		return -EPROTO;
	*svc = b[4];
	hdr = *svc == QMI_CTL ? 12 : 13;
	if (n < hdr || b[6] != 0x00)
		return -EPROTO;
	*msg = pq_le16(b + hdr - 4);
	if (pq_le16(b + hdr - 2) != n - hdr)
		return -EPROTO;
	for (off = hdr; off < n; off += 3 + pq_le16(b + off + 1))
		if (off + 3 > n || off + 3 + pq_le16(b + off + 1) > n)
			return -EPROTO;
	for (i = 0; i < ARRAY_SIZE(pq_allowed); i++)
		if (pq_allowed[i].svc == *svc && pq_allowed[i].msg == *msg)
			break;
	if (i == ARRAY_SIZE(pq_allowed)) {
		for (i = 0; i < ARRAY_SIZE(pq_allowed_opt); i++)
			if (pq_allowed_opt[i].svc == *svc && pq_allowed_opt[i].msg == *msg &&
			    pq_opt_on(pq_allowed_opt[i].opt))
				break;
		if (i == ARRAY_SIZE(pq_allowed_opt))
			return -EPERM;
		if (!pq_tlvs_only(b, hdr, n, pq_allowed_opt[i].tlvs, strlen(pq_allowed_opt[i].tlvs)))
			return -EPERM;
		for (need = pq_allowed_opt[i].need; *need; need++)
			if (!pq_tlv(b, hdr, n, *need, &l))
				return -EPERM;
	}
	if (*svc == QMI_NAS && *msg == 0x0022) {
		v = pq_tlv(b, hdr, n, 0x01, &l);
		if (!v || l != 1 || v[0] != 1)	/* automatic registration only: never manual PLMN or RAT */
			return -EPERM;
	}
	if (*svc == QMI_DMS && *msg == 0x002E) {
		v = pq_tlv(b, hdr, n, 0x01, &l);
		if (!v || l != 1 || v[0] > 1)	/* online or low power only: never offline, reset, shutdown */
			return -EPERM;
	}
	if (*svc == QMI_CTL && (*msg == 0x0022 || *msg == 0x0023) && !pq_tlvs_only(b, hdr, n, "\x01", 1))
		return -EPERM;
	if (*svc == QMI_CTL && *msg == 0x0022) {
		v = pq_tlv(b, hdr, n, 0x01, &l);
		if (!v || l != 1 || !(memchr("\x01\x02\x03\x0b\x1a", v[0], 5) ||
				      (v[0] == QMI_WMS && allow_wms) || (v[0] == QMI_VOICE && allow_voice)))
			return -EPERM;
	}
	spin_lock_irqsave(&ch->rx_lock, flags);
	if (*svc != QMI_CTL) {
		if (pq_own_find(ch, *svc, b[5]) < 0)
			rc = -EPERM;	/* a client ID this file did not get (BB10's, or another file's) */
	} else if (*msg == 0x0023) {
		v = pq_tlv(b, hdr, n, 0x01, &l);
		if (!v || l != 2 || (*rel = pq_own_find(ch, v[0], v[1])) < 0)
			rc = -EPERM;
	}
	spin_unlock_irqrestore(&ch->rx_lock, flags);
	return rc;
}

/* ---- state ---------------------------------------------------------------------------- */

static bool pq_is_open(struct pq_ch *ch)
{
	u32 s0 = RD(ch->sh->tx.state), s1 = RD(ch->sh->rx.state);

	return s0 == SS_OPENED && (s1 == SS_OPENED || s1 == SS_FLUSHING);
}

static bool pq_idx_ok(struct pq_ch *ch)
{
	return RD(ch->sh->tx.head) < ch->fifo_size && RD(ch->sh->tx.tail) < ch->fifo_size &&
	       RD(ch->sh->rx.head) < ch->fifo_size && RD(ch->sh->rx.tail) < ch->fifo_size;
}

static void pq_log(struct pq_ch *ch, const char *when)
{
	struct pq_pair __iomem *s = ch->sh;

	pr_info("%s %s: cid %u, FIFO %u each way; apps state %u DSR/CTS/CD/RI %u%u%u%u head %u tail %u fHEAD %u fTAIL %u fSTATE %u fBLOCKREADINTR %u; modem state %u DSR/CTS/CD/RI %u%u%u%u head %u tail %u fHEAD %u fTAIL %u fSTATE %u fBLOCKREADINTR %u\n",
		ch->name, when, ch->cid, ch->fifo_size,
		RD(s->tx.state), RDB(s->tx.fDSR), RDB(s->tx.fCTS), RDB(s->tx.fCD), RDB(s->tx.fRI),
		RD(s->tx.head), RD(s->tx.tail), RDB(s->tx.fHEAD), RDB(s->tx.fTAIL), RDB(s->tx.fSTATE),
		RDB(s->tx.fBLOCKREADINTR),
		RD(s->rx.state), RDB(s->rx.fDSR), RDB(s->rx.fCTS), RDB(s->rx.fCD), RDB(s->rx.fRI),
		RD(s->rx.head), RD(s->rx.tail), RDB(s->rx.fHEAD), RDB(s->rx.fTAIL), RDB(s->rx.fSTATE),
		RDB(s->rx.fBLOCKREADINTR));
}

/* rx_lock held */
static void pq_stop(struct pq_ch *ch, const char *why)
{
	if (ch->broken)
		return;
	ch->broken = true;
	ch->why = why;
	pq_log(ch, "stopped");
	pr_err("%s: %s: the channel is no longer read or written until the module is reloaded\n", ch->name, why);
	wake_up_interruptible(&ch->rq);
	wake_up_interruptible(&ch->wq);
}

/* rx_lock held: the queue and the buffer of a packet being received (its rest is then dropped). */
static void pq_q_flush(struct pq_ch *ch)
{
	struct pq_pkt *p, *t;

	list_for_each_entry_safe(p, t, &ch->q, list) {
		list_del(&p->list);
		kfree(p);
	}
	ch->q_n = 0;
	kfree(ch->rx_pkt);
	ch->rx_pkt = NULL;
}

/* ---- receiving (rx_lock held, interrupts off) ----------------------------------------- */

/* The modem's head and the tail of its half, read once into locals and checked. */
static int pq_rx_idx(struct pq_ch *ch, u32 *head, u32 *tail)
{
	u32 h = RD(ch->sh->rx.head), t = RD(ch->sh->rx.tail);

	if (h >= ch->fifo_size || t >= ch->fifo_size)
		return -1;
	*head = h;
	*tail = t;
	return 0;
}

/* Read n bytes at the checked tail (dst NULL: discard), advance the modem's tail; new tail. */
static u32 pq_rx_take(struct pq_ch *ch, u32 tail, void *dst, u32 n)
{
	u32 next = (tail + n) & (ch->fifo_size - 1);

	if (dst)
		pq_fifo_get(ch, tail, dst, n);
	rmb();
	WR(ch->sh->rx.tail, next);
	wmb();
	WRB(ch->sh->tx.fTAIL, 1);
	return next;
}

/* A CTL get client ID answer for the open file: remember the (service, client ID). */
static void pq_rx_cid(struct pq_ch *ch, const u8 *b, u32 n)
{
	const u8 *v;
	u16 l;

	if (n < 12 || b[0] != 0x01 || b[3] != 0x80 || b[4] != QMI_CTL || (b[6] & 0x03) != 0x01 ||
	    pq_le16(b + 8) != 0x0022 || pq_le16(b + 10) != n - 12)
		return;
	v = pq_tlv(b, 12, n, 0x02, &l);
	if (!v || l < 4 || pq_le16(v))
		return;		/* no result TLV, or a failure */
	v = pq_tlv(b, 12, n, 0x01, &l);
	if (!v || l != 2 || pq_own_find(ch, v[0], v[1]) >= 0)
		return;
	if (ch->own_n >= PQ_CIDS) {
		pr_err_ratelimited("%s: more than %d client IDs for one file: not recorded\n", ch->name, PQ_CIDS);
		return;
	}
	ch->own_svc[ch->own_n] = v[0];
	ch->own_cid[ch->own_n] = v[1];
	ch->own_n++;
	ch->cids_got++;
}

static void pq_rx_start(struct pq_ch *ch, u32 len, bool drop)
{
	ch->rx_left = ch->rx_len = len;
	ch->rx_stale_part = drop;
	if (drop)
		return;
	if (len > PQ_MAX_PKT) {
		pr_info_ratelimited("%s: a %u-byte packet from the modem, longer than %d: read and dropped\n",
				    ch->name, len, PQ_MAX_PKT);
		return;
	}
	if (!ch->open)
		return;
	ch->rx_pkt = kmalloc(sizeof(*ch->rx_pkt) + len, GFP_ATOMIC);
	if (ch->rx_pkt)
		ch->rx_pkt->len = len;
}

static void pq_rx_done(struct pq_ch *ch, bool drop)
{
	struct pq_pkt *p = ch->rx_pkt;

	ch->rx_pkt = NULL;
	if (drop || ch->rx_stale_part) {
		kfree(p);
		ch->rx_stale_part = false;
		ch->rx_stale++;
		return;
	}
	if (ch->rx_len > PQ_MAX_PKT) {
		ch->rx_long++;
		return;
	}
	if (!p) {
		ch->rx_unread++;	/* nobody had the device open (or no memory) */
		return;
	}
	pq_rx_cid(ch, p->data, p->len);
	if (ch->q_n >= PQ_Q_PKTS) {
		struct pq_pkt *old = list_first_entry(&ch->q, struct pq_pkt, list);

		list_del(&old->list);
		kfree(old);
		ch->q_n--;
		ch->rx_overflow++;
	}
	list_add_tail(&p->list, &ch->q);
	ch->q_n++;
	ch->rx_pkts++;
}

/*
 * Read what the modem's half holds; drop = read and discard (adoption).  Returns the number of
 * packets completed.  A packet may be longer than the FIFO half: the part that is there is read,
 * the tail moves, and the modem is kicked so that it can write the rest (bb2droid 0121).
 */
static int pq_rx(struct pq_ch *ch, bool drop)
{
	u32 hdr[PQ_HDR / 4];
	bool took = false;
	int n = 0;
	u32 budget = 2 * ch->fifo_size;	/* bytes per pass: never spin on a modem that keeps writing */

	ch->rx_more = false;
	if (ch->broken || pq.stopped)
		return 0;
	if (!pq_is_open(ch)) {
		pq_stop(ch, "no longer OPENED on both sides (the modem closed it or restarted)");
		return 0;
	}
	/* What qcom_smd_channel_intr() does with the modem's flags of an open channel. */
	if (RDB(ch->sh->rx.fHEAD))
		WRB(ch->sh->rx.fHEAD, 0);
	if (RDB(ch->sh->rx.fTAIL))
		WRB(ch->sh->rx.fTAIL, 0);
	if (RDB(ch->sh->rx.fSTATE))
		WRB(ch->sh->rx.fSTATE, 0);

	for (;;) {
		u32 head, tail, avail, k;

		if (!budget) {
			ch->rx_more = true;	/* the caller runs another pass after a reschedule */
			break;
		}
		if (pq_rx_idx(ch, &head, &tail)) {
			pq_stop(ch, "an index lies outside the FIFO");
			break;
		}
		avail = (head - tail) & (ch->fifo_size - 1);
		if (!ch->rx_left) {
			if (avail < sizeof(hdr))
				break;
			tail = pq_rx_take(ch, tail, hdr, sizeof(hdr));
			took = true;
			avail -= sizeof(hdr);
			budget -= min_t(u32, budget, sizeof(hdr));
			if (!hdr[0] || hdr[0] > PQ_LONG_MAX) {
				pr_err("%s: received a packet header with length %u\n", ch->name, hdr[0]);
				pq_stop(ch, "framing lost");
				break;
			}
			pq_rx_start(ch, hdr[0], drop);
		}
		k = min3(avail, ch->rx_left, budget);
		if (!k)
			break;
		budget -= k;
		pq_rx_take(ch, tail, ch->rx_pkt ? ch->rx_pkt->data + (ch->rx_len - ch->rx_left) : NULL, k);
		took = true;
		ch->rx_left -= k;
		if (ch->rx_left)
			break;		/* the rest once the modem has written it */
		pq_rx_done(ch, drop);
		n++;
	}
	if (took && !RDB(ch->sh->rx.fBLOCKREADINTR))
		pq_kick();
	if (n && !drop)
		wake_up_interruptible(&ch->rq);
	return n;
}

/*
 * Threaded handler (IRQF_ONESHOT): the FIFO work runs in a kernel thread, never in hard IRQ, and
 * each pass is limited by the byte budget in pq_rx(); a channel with more data gets further passes
 * after cond_resched().  A modem that floods or fails can no longer hold a CPU with interrupts off.
 */
static irqreturn_t pq_irq(int irq, void *data)
{
	unsigned long flags;
	int i, pass;
	bool more;

	pq.irqs++;
	for (i = 0; i < PQ_NCH; i++) {
		struct pq_ch *ch = &pq_ch[i];

		if (!ch->adopted)
			continue;
		for (pass = 0; pass < 64; pass++) {
			spin_lock_irqsave(&ch->rx_lock, flags);
			pq_rx(ch, false);
			more = ch->rx_more;
			spin_unlock_irqrestore(&ch->rx_lock, flags);
			if (!more)
				break;
			cond_resched();
		}
		if (more)
			pr_warn_ratelimited("%s: modem still writing after 64 passes, rest at the next interrupt\n",
					    ch->name);
		wake_up_interruptible(&ch->wq);		/* the modem may have read ours */
	}
	return IRQ_HANDLED;
}

/* ---- sending -------------------------------------------------------------------------- */

static u32 pq_tx_room(struct pq_ch *ch)
{
	u32 head = RD(ch->sh->tx.head), tail = RD(ch->sh->tx.tail);

	if (head >= ch->fifo_size || tail >= ch->fifo_size)
		return 0;
	return ch->fifo_size - 1 - ((head - tail) & (ch->fifo_size - 1));
}

/* One SMD packet: header and data, one head update.  Returns len, -EAGAIN or -ENETRESET. */
static int pq_tx(struct pq_ch *ch, const void *data, u32 len)
{
	u32 hdr[PQ_HDR / 4] = { len, 0, 0, 0, 0 };
	unsigned long flags;
	u32 head, tail;
	bool open;
	int rc = len;

	spin_lock_irqsave(&ch->tx_lock, flags);
	if (ch->broken || pq.stopped) {
		rc = -ENETRESET;
		goto out;
	}
	head = RD(ch->sh->tx.head);
	tail = RD(ch->sh->tx.tail);
	open = pq_is_open(ch);
	if (!open || head >= ch->fifo_size || tail >= ch->fifo_size) {
		spin_unlock_irqrestore(&ch->tx_lock, flags);
		spin_lock_irqsave(&ch->rx_lock, flags);
		pq_stop(ch, open ? "an index lies outside the FIFO" :
			"no longer OPENED on both sides (the modem closed it or restarted)");
		spin_unlock_irqrestore(&ch->rx_lock, flags);
		return -ENETRESET;
	}
	if (ch->fifo_size - 1 - ((head - tail) & (ch->fifo_size - 1)) < sizeof(hdr) + len) {
		rc = -EAGAIN;
		goto out;
	}
	pq_fifo_put(ch, head, hdr, sizeof(hdr));
	pq_fifo_put(ch, (head + sizeof(hdr)) & (ch->fifo_size - 1), data, len);
	wmb();
	WR(ch->sh->tx.head, (head + sizeof(hdr) + len) & (ch->fifo_size - 1));
	wmb();
	WRB(ch->sh->tx.fHEAD, 1);
	ch->tx_pkts++;
	pq_kick();
out:
	spin_unlock_irqrestore(&ch->tx_lock, flags);
	return rc;
}

/* ---- adopting ------------------------------------------------------------------------- */

static int pq_irq_on(void)
{
	int rc;

	if (pq.irq_on)
		return 0;
	rc = request_threaded_irq(pq.irq, NULL, pq_irq, IRQF_TRIGGER_RISING | IRQF_ONESHOT, "passport_qmux", &pq);
	if (rc) {
		pr_err("interrupt %d (modem SMD, GIC SPI 25): %d (is qcom_smd / passport-modemlink on this edge?)\n",
		       pq.irq, rc);
		return rc;
	}
	pq.irq_on = true;
	return 0;
}

/*
 * reopen_closed: the apps half reads CLOSED with fSTATE=1, the modem half OPENED (DSR/CTS/CD set)
 * with fSTATE=0.
 *
 * Why this is consistent.  fSTATE in a half is set by that half's owner when it changes its
 * state, and cleared by the other side when it has handled the change (qcom_smd_channel_intr()
 * clears the remote half's fSTATE; the modem's SMD does the same with ours).  Our fSTATE still 1
 * therefore means the modem never processed our CLOSED: from its point of view the channel never
 * stopped being OPENED on both sides, and its own half (OPENED, fSTATE 0, DSR/CTS/CD 1) says the
 * same.  The CLOSED we see is what mainline's qcom_smd_channel_reset() writes for every channel
 * of the edge when qcom_smd_register_edge() scans it (qcom_smd_create_channel()), which is what
 * passport-modemlink.ko did in the 2026-12-12 boot: state CLOSED, DSR/CTS/CD/RI 0, fHEAD/fTAIL 0,
 * fSTATE 1, fBLOCKREADINTR 1, our head 0 and the modem half's tail 0 (DATA5_CNTL measured: apps
 * head 0 but tail 0x293, modem head 0x247 but tail 0).  Writing back what an open channel has, and
 * withdrawing the unseen notification (fSTATE 0), restores the only state the modem believes in.
 *
 * The indices: the reset zeroed our head and the modem half's tail, so they no longer match
 * what the modem believes.  Left as they are, the modem would see (0 - tail) bytes "sent" by us
 * (stale FIFO contents parsed as packets) and we would parse its FIFO from offset 0, mid-stream.
 * So, before the state is written: our head := our tail (what the modem has consumed: nothing
 * pending toward the modem) and the modem half's tail := its head (everything the modem queued
 * so far counted as read and dropped, as bb2droid drops what the modem queued for BB10's
 * clients; it cannot be parsed, since its packet boundary is lost).  Both are values the modem
 * itself produced or accepts at any time (it is the side that moves our tail and its head).
 * fBLOCKREADINTR in our half is left as found (the reset set it to 1, as mainline runs open
 * channels): the modem then does not interrupt us after reading our FIFO, and the writer's wait
 * polls every 100 ms instead.  fRI is left 0 (qcom_smd_channel_set_state() does not set it).
 *
 * Order: indices, flags, DSR/CTS/CD, then state OPENED, then fSTATE 0, then one kick.  A modem
 * that looks in between sees either the old CLOSED+fSTATE (as now) or a consistent open channel.
 * Written: exactly these fields of this channel's apps half and the modem half's tail.
 */
static int pq_reopen(struct pq_ch *ch)
{
	struct pq_pair __iomem *s = ch->sh;
	u32 txt = RD(s->tx.tail), rxh = RD(s->rx.head);

	if (txt >= ch->fifo_size || rxh >= ch->fifo_size)
		return -EINVAL;
	pr_warn("%s: reopen_closed: apps half CLOSED (fSTATE 1, never seen by the modem), modem half OPENED: writing the apps half back to OPENED; apps head %u -> %u, modem tail %u -> %u (%u queued bytes dropped)\n",
		ch->name, RD(s->tx.head), txt, RD(s->rx.tail), rxh,
		(rxh - RD(s->rx.tail)) & (ch->fifo_size - 1));
	WR(s->tx.head, txt);
	WR(s->rx.tail, rxh);
	WRB(s->tx.fHEAD, 0);
	WRB(s->tx.fTAIL, 0);
	WRB(s->tx.fDSR, 1);
	WRB(s->tx.fCTS, 1);
	WRB(s->tx.fCD, 1);
	wmb();
	WR(s->tx.state, SS_OPENED);
	wmb();
	WRB(s->tx.fSTATE, 0);
	pq_kick();
	ch->reopened = true;
	return 0;
}

static bool pq_reopen_candidate(struct pq_ch *ch)
{
	struct pq_pair __iomem *s = ch->sh;

	return RD(s->tx.state) == SS_CLOSED && RDB(s->tx.fSTATE) == 1 &&
	       RD(s->rx.state) == SS_OPENED && RDB(s->rx.fSTATE) == 0 &&
	       RDB(s->rx.fDSR) && RDB(s->rx.fCTS) && RDB(s->rx.fCD);
}

/* pq.lock held */
static int pq_adopt(struct pq_ch *ch)
{
	unsigned long flags;
	bool reopen = false;
	int rc, dropped;

	if (!ch->found)
		return -ENODEV;
	pq_log(ch, "as found");
	if (!pq_idx_ok(ch)) {
		pr_err("%s: an index lies outside the FIFO: not adopted, nothing written\n", ch->name);
		return -EINVAL;
	}
	if (!pq_is_open(ch)) {
		if (!reopen_closed || !pq_reopen_candidate(ch)) {
			pr_err("%s: not OPENED on both sides%s: not adopted, nothing written\n", ch->name,
			       reopen_closed ? ", and not the CLOSED/fSTATE=1 vs OPENED/fSTATE=0 case" :
			       " (reopen_closed=0)");
			return -ENOTCONN;
		}
		reopen = true;
	}
	rc = pq_irq_on();
	if (rc)
		return rc;
	if (reopen) {
		rc = pq_reopen(ch);
		if (rc)
			return rc;
	}
	spin_lock_irqsave(&ch->rx_lock, flags);
	ch->adopted = true;
	dropped = pq_rx(ch, true);
	spin_unlock_irqrestore(&ch->rx_lock, flags);
	if (ch->broken)
		return -EPROTO;
	pq_log(ch, "adopted");
	pr_info("%s adopted as /dev/smdcntl%d%s: %d packet(s) queued for BB10 dropped%s\n",
		ch->name, (int)(ch - pq_ch), reopen ? " (reopened)" : "", dropped,
		ch->rx_left ? "; one more is incomplete and will be dropped when complete" : "");
	return 0;
}

static int pq_find(void)
{
	struct pq_alloc __iomem *tbl;
	struct pq_alloc e;
	size_t size = 0;
	unsigned int i, n, k, found = 0;
	void __iomem *p;

	tbl = pq_smem_get(PQ_ALLOC_TBL, &size);
	if (IS_ERR(tbl)) {
		pr_err("no SMD channel table (SMEM item %d): %ld\n", PQ_ALLOC_TBL, PTR_ERR(tbl));
		return PTR_ERR(tbl);
	}
	n = min_t(size_t, size / sizeof(e), PQ_ALLOC_N);
	for (i = 0; i < n; i++) {
		struct pq_ch *ch = NULL;
		u32 cid, fl;

		memcpy_fromio(&e, &tbl[i], sizeof(e));
		if (!le32_to_cpu(e.ref_count))
			continue;
		cid = le32_to_cpu(e.cid);
		fl = le32_to_cpu(e.flags);
		if ((fl & PQ_FLAG_EDGE) != PQ_EDGE_ID)
			continue;
		for (k = 0; k < PQ_NCH; k++)
			if (!strncmp(e.name, pq_names[k], sizeof(e.name)))
				ch = &pq_ch[k];
		if (!ch || ch->found)
			continue;
		if (!(fl & PQ_FLAG_PACKET) || (fl & PQ_FLAG_STREAM)) {
			pr_err("%s: flags 0x%x: not a packet channel, left alone\n", ch->name, fl);
			continue;
		}
		p = pq_smem_get(PQ_INFO_BASE + cid, &size);
		if (IS_ERR(p) || size < sizeof(struct pq_pair) || size == 80) {
			pr_err("%s: half-channel item %u: %s, %zu bytes (byte-based 40 expected)\n", ch->name,
			       PQ_INFO_BASE + cid, IS_ERR(p) ? "absent" : "wrong size", IS_ERR(p) ? 0 : size);
			continue;
		}
		ch->sh = p;
		p = pq_smem_get(PQ_FIFO_BASE + cid, &size);
		if (IS_ERR(p) || size < 64 || (size & (size - 1))) {
			pr_err("%s: FIFO item %u: %s, %zu bytes\n", ch->name, PQ_FIFO_BASE + cid,
			       IS_ERR(p) ? "absent" : "size not a power of two", IS_ERR(p) ? 0 : size);
			ch->sh = NULL;
			continue;
		}
		ch->fifo_size = size / 2;
		ch->tx_fifo = p;
		ch->rx_fifo = (u8 __iomem *)p + size / 2;
		ch->cid = cid;
		ch->flags = fl;
		ch->found = true;
		found++;
	}
	p = pq_smem_get(PQ_SMSM_ITEM, &size);
	if (!IS_ERR(p)) {
		pq.smsm = p;
		pq.smsm_n = size / 4;
	}
	p = pq_smem_get(PQ_SSR_ITEM, &size);
	if (!IS_ERR(p)) {
		size_t j;

		for (j = 0; j < min(size, sizeof(pq.ssr) - 1); j++) {
			u8 c = readb((u8 __iomem *)p + j);

			if (!c)
				break;
			pq.ssr[j] = (c >= 0x20 && c < 0x7f) ? c : '.';
		}
		pq.ssr[j] = '\0';
	}
	return found;
}

/* ---- the devices ---------------------------------------------------------------------- */

static int pq_open(struct inode *inode, struct file *f)
{
	unsigned int idx = iminor(inode) - MINOR(pq.devt);
	struct pq_ch *ch;
	unsigned long flags;
	int rc = 0;

	if (idx >= PQ_NCH)
		return -ENODEV;
	ch = &pq_ch[idx];
	mutex_lock(&pq.lock);
	if (pq.stopped)
		rc = -ESHUTDOWN;
	else if (ch->open)
		rc = -EBUSY;
	else if (ch->broken)
		rc = -ENETRESET;
	else if (!ch->adopted)
		rc = pq_adopt(ch);
	if (!rc) {
		spin_lock_irqsave(&ch->rx_lock, flags);
		pq_q_flush(ch);
		ch->own_n = 0;
		ch->open = true;
		spin_unlock_irqrestore(&ch->rx_lock, flags);
		ch->opens++;
		f->private_data = ch;
		stream_open(inode, f);
	}
	mutex_unlock(&pq.lock);
	return rc;
}

/* The last close: CTL release client ID for every ID the file still holds (rild is SIGKILLed). */
static void pq_release_cids(struct pq_ch *ch)
{
	u8 svc[PQ_CIDS], cid[PQ_CIDS];
	unsigned long flags;
	unsigned int i, n, done = 0;
	int rc = 0, tries;

	spin_lock_irqsave(&ch->rx_lock, flags);
	n = ch->own_n;
	memcpy(svc, ch->own_svc, n);
	memcpy(cid, ch->own_cid, n);
	ch->own_n = 0;
	spin_unlock_irqrestore(&ch->rx_lock, flags);
	for (i = 0; i < n; i++) {
		/* QMUX: if 1, length 16, flags 0, CTL, client 0; CTL: request, txn, 0x0023, TLVs 5 */
		u8 pkt[17] = { 0x01, 16, 0, 0x00, QMI_CTL, 0x00, 0x00, 0xf0 + (i & 0xf), 0x23, 0x00, 5, 0,
			       0x01, 2, 0, svc[i], cid[i] };

		for (tries = 0; tries < 40; tries++) {
			rc = pq_tx(ch, pkt, sizeof(pkt));
			if (rc != -EAGAIN)
				break;
			msleep(5);
		}
		if (rc == sizeof(pkt))
			done++;
	}
	ch->cids_released += done;
	if (n)
		pr_info("%s: closed with %u client ID(s) held: %u released (CTL 0x23)\n", ch->name, n, done);
}

static int pq_release(struct inode *inode, struct file *f)
{
	struct pq_ch *ch = f->private_data;
	unsigned long flags;

	mutex_lock(&ch->wlock);
	if (!ch->broken && !pq.stopped)
		pq_release_cids(ch);
	mutex_unlock(&ch->wlock);
	mutex_lock(&pq.lock);
	spin_lock_irqsave(&ch->rx_lock, flags);
	ch->open = false;
	pq_q_flush(ch);
	spin_unlock_irqrestore(&ch->rx_lock, flags);
	mutex_unlock(&pq.lock);
	return 0;
}

static bool pq_have(struct pq_ch *ch)
{
	return !list_empty(&ch->q) || ch->broken || pq.stopped;
}

static ssize_t pq_read(struct file *f, char __user *buf, size_t count, loff_t *ppos)
{
	struct pq_ch *ch = f->private_data;
	struct pq_pkt *p;
	unsigned long flags;
	ssize_t rc;

	for (;;) {
		spin_lock_irqsave(&ch->rx_lock, flags);
		if (!list_empty(&ch->q))
			break;
		rc = ch->broken ? -ENETRESET : pq.stopped ? -ESHUTDOWN : -EAGAIN;
		spin_unlock_irqrestore(&ch->rx_lock, flags);
		if (rc != -EAGAIN || (f->f_flags & O_NONBLOCK))
			return rc;
		rc = wait_event_interruptible(ch->rq, pq_have(ch));
		if (rc)
			return rc;
	}
	p = list_first_entry(&ch->q, struct pq_pkt, list);
	if (p->len > count) {
		spin_unlock_irqrestore(&ch->rx_lock, flags);
		return -EMSGSIZE;
	}
	list_del(&p->list);
	ch->q_n--;
	spin_unlock_irqrestore(&ch->rx_lock, flags);
	rc = copy_to_user(buf, p->data, p->len) ? -EFAULT : p->len;
	kfree(p);
	return rc;
}

static ssize_t pq_write(struct file *f, const char __user *buf, size_t count, loff_t *ppos)
{
	struct pq_ch *ch = f->private_data;
	unsigned long deadline = jiffies + 5 * HZ;
	unsigned long flags;
	u8 *b, svc = 0;
	u16 msg = 0;
	long rc;
	int rel;

	if (!count || count > ch->fifo_size - 1 - PQ_HDR)
		return -EMSGSIZE;
	b = memdup_user(buf, count);
	if (IS_ERR(b))
		return PTR_ERR(b);
	mutex_lock(&ch->wlock);
	rc = pq_qmi_check(ch, b, count, &svc, &msg, &rel);
	if (rc) {
		ch->refused++;
		pr_info_ratelimited("%s: refused %s: service 0x%02x message 0x%04x, %zu bytes\n", ch->name,
				    rc == -EPERM ? "a message, TLV or client ID not allowed" :
				    "a packet that is not one QMUX request", svc, msg, count);
		goto out;
	}
	for (;;) {
		rc = pq_tx(ch, b, count);
		if (rc != -EAGAIN || (f->f_flags & O_NONBLOCK))
			break;
		ch->tx_full++;
		if (time_after(jiffies, deadline)) {
			rc = -ETIMEDOUT;
			break;
		}
		rc = wait_event_interruptible_timeout(ch->wq, ch->broken || pq.stopped ||
						      pq_tx_room(ch) >= PQ_HDR + count, HZ / 10);
		if (rc < 0)
			break;
	}
	if (rc == count && svc == QMI_CTL && msg == 0x0023) {
		spin_lock_irqsave(&ch->rx_lock, flags);
		if (rel >= 0 && rel < ch->own_n) {
			ch->own_n--;
			ch->own_svc[rel] = ch->own_svc[ch->own_n];
			ch->own_cid[rel] = ch->own_cid[ch->own_n];
			ch->cids_released++;
		}
		spin_unlock_irqrestore(&ch->rx_lock, flags);
	}
out:
	mutex_unlock(&ch->wlock);
	kfree(b);
	return rc;
}

static __poll_t pq_poll(struct file *f, poll_table *wait)
{
	struct pq_ch *ch = f->private_data;
	__poll_t mask = 0;
	unsigned long flags;

	poll_wait(f, &ch->rq, wait);
	poll_wait(f, &ch->wq, wait);
	spin_lock_irqsave(&ch->rx_lock, flags);
	if (!list_empty(&ch->q))
		mask |= EPOLLIN | EPOLLRDNORM;
	if (ch->broken || pq.stopped)
		mask |= EPOLLERR | EPOLLHUP;
	else if (pq_tx_room(ch) >= PQ_HDR + PQ_POLLOUT)
		mask |= EPOLLOUT | EPOLLWRNORM;
	spin_unlock_irqrestore(&ch->rx_lock, flags);
	return mask;
}

static const struct file_operations pq_fops = {
	.owner = THIS_MODULE,
	.open = pq_open,
	.release = pq_release,
	.read = pq_read,
	.write = pq_write,
	.poll = pq_poll,
};

/* ---- /proc/passport_qmux -------------------------------------------------------------- */

static const char *pq_ss(u32 s)
{
	static const char *const n[] = { "closed", "opening", "opened", "flushing", "closing", "reset", "resetopening" };

	return s < ARRAY_SIZE(n) ? n[s] : "?";
}

static int pq_proc_show(struct seq_file *m, void *v)
{
	int i;

	seq_printf(m, "interrupt %d %s, %lu taken; %s; reopen_closed=%d allow_wds=%d allow_wms=%d allow_voice=%d\n",
		   pq.irq, pq.irq_on ? "requested" : "not requested", pq.irqs,
		   pq.stopped ? "stopped (panic or reboot)" : "running",
		   reopen_closed, allow_wds, allow_wms, allow_voice);
	if (pq.smsm && pq.smsm_n > 1)
		seq_printf(m, "smsm: apps 0x%08x modem 0x%08x (read only)\n", readl(pq.smsm), readl(pq.smsm + 1));
	seq_printf(m, "ssr reason at load: \"%s\"\n", pq.ssr);
	seq_puts(m, "dev        channel      cid  fifo apps     modem    to_modem from_modem us       opens tx    rx    stale unread overflow long refused full clients(held/got/released)\n");
	for (i = 0; i < PQ_NCH; i++) {
		struct pq_ch *ch = &pq_ch[i];
		struct pq_pair __iomem *s = ch->sh;

		if (!ch->found) {
			seq_printf(m, "smdcntl%-3d %-12s not in the channel table, or not a usable packet channel\n", i, pq_names[i]);
			continue;
		}
		seq_printf(m, "smdcntl%-3d %-12s %-4u %-4u %-8s %-8s %-8u %-10u %-8s %-5lu %-5lu %-5lu %-5lu %-6lu %-8lu %-4lu %-7lu %-4lu %u/%lu/%lu%s%s\n",
			   i, ch->name, ch->cid, ch->fifo_size,
			   pq_ss(RD(s->tx.state)), pq_ss(RD(s->rx.state)),
			   (RD(s->tx.head) - RD(s->tx.tail)) & (ch->fifo_size - 1),
			   (RD(s->rx.head) - RD(s->rx.tail)) & (ch->fifo_size - 1),
			   ch->broken ? "broken" : ch->open ? "open" : ch->reopened ? "reopened" : ch->adopted ? "adopted" : "-",
			   ch->opens, ch->tx_pkts, ch->rx_pkts, ch->rx_stale, ch->rx_unread, ch->rx_overflow,
			   ch->rx_long, ch->refused, ch->tx_full, ch->own_n, ch->cids_got, ch->cids_released,
			   ch->why ? ": " : "", ch->why ? ch->why : "");
	}
	return 0;
}

/* ---- panic and reboot: nothing more is written ---------------------------------------- */

static void pq_quiesce(void)
{
	pq.stopped = true;
	if (pq.irq_on)
		disable_irq_nosync(pq.irq);
}

static int pq_panic_event(struct notifier_block *nb, unsigned long ev, void *p)
{
	pq_quiesce();
	return NOTIFY_DONE;
}

static int pq_reboot_event(struct notifier_block *nb, unsigned long ev, void *p)
{
	pq_quiesce();
	return NOTIFY_DONE;
}

static struct notifier_block pq_panic_nb = { .notifier_call = pq_panic_event };
static struct notifier_block pq_reboot_nb = { .notifier_call = pq_reboot_event };

/* ---- load and unload ------------------------------------------------------------------ */

static void pq_cleanup(void)
{
	int i;

	if (pq.class) {
		for (i = 0; i < PQ_NCH; i++)
			if (pq_ch[i].found)
				device_destroy(pq.class, MKDEV(MAJOR(pq.devt), MINOR(pq.devt) + i));
		class_destroy(pq.class);
		pq.class = NULL;
	}
	if (pq.cdev_added)
		cdev_del(&pq.cdev);
	if (pq.devt)
		unregister_chrdev_region(pq.devt, PQ_NCH);
	if (pq.irq_on)
		free_irq(pq.irq, &pq);
	pq.irq_on = false;
	if (pq.mbox && !IS_ERR(pq.mbox))
		mbox_free_channel(pq.mbox);
	pq.mbox = NULL;
	/* The SPI 25 mapping is not disposed: another user (qcom_smd) may share it. */
	if (pq.pdev)
		platform_device_unregister(pq.pdev);
	pq.pdev = NULL;
	for (i = 0; i < PQ_NCH; i++)
		pq_q_flush(&pq_ch[i]);
}

static int __init pq_init(void)
{
	struct of_phandle_args args;
	struct device_node *np;
	int i, found, rc;

	for (i = 0; i < PQ_NCH; i++) {
		struct pq_ch *ch = &pq_ch[i];

		ch->name = pq_names[i];
		spin_lock_init(&ch->rx_lock);
		spin_lock_init(&ch->tx_lock);
		mutex_init(&ch->wlock);
		INIT_LIST_HEAD(&ch->q);
		init_waitqueue_head(&ch->rq);
		init_waitqueue_head(&ch->wq);
	}

	if (!qcom_smem_is_available())
		return -EPROBE_DEFER;
	found = pq_find();
	if (found < 0)
		return found;
	if (!found) {
		pr_err("none of the ten QMUX control channels is in the SMD table\n");
		return -ENODEV;
	}

	np = of_find_node_by_path(PQ_EDGE_PATH);
	if (!np) {
		pr_err("%s not in the device tree\n", PQ_EDGE_PATH);
		return -ENODEV;
	}
	/* The kick must be bit 12 of the APCS IPC register: check what the node says. */
	rc = of_parse_phandle_with_args(np, "mboxes", "#mbox-cells", 0, &args);
	if (rc || args.args_count != 1 || args.args[0] != PQ_MBOX_BIT ||
	    !of_device_is_compatible(args.np, "qcom,msm8974-apcs-kpss-global")) {
		pr_err("%s: mboxes is not <&apcs %d> (rc %d, cell %u): refusing\n", PQ_EDGE_PATH, PQ_MBOX_BIT, rc,
		       !rc && args.args_count ? args.args[0] : 0);
		if (!rc)
			of_node_put(args.np);
		of_node_put(np);
		return -EINVAL;
	}
	of_node_put(args.np);
	pq.irq = irq_of_parse_and_map(np, 0);
	if (pq.irq <= 0) {
		pr_err("%s: no interrupt\n", PQ_EDGE_PATH);
		of_node_put(np);
		return -ENODEV;
	}

	/* A device carrying the smd-edge node only so that the mailbox core finds "mboxes". */
	pq.pdev = platform_device_alloc("passport-qmux", PLATFORM_DEVID_NONE);
	if (!pq.pdev) {
		of_node_put(np);
		rc = -ENOMEM;
		goto fail;
	}
	device_set_node(&pq.pdev->dev, of_fwnode_handle(np));	/* takes the reference of np */
	rc = platform_device_add(pq.pdev);
	if (rc) {
		platform_device_put(pq.pdev);
		pq.pdev = NULL;
		goto fail;
	}
	pq.mcl.dev = &pq.pdev->dev;
	pq.mcl.tx_block = false;
	pq.mcl.knows_txdone = true;
	pq.mbox = mbox_request_channel(&pq.mcl, 0);	/* writes nothing */
	if (IS_ERR(pq.mbox)) {
		rc = PTR_ERR(pq.mbox);
		pq.mbox = NULL;
		pr_err("mailbox apcs %d: %d (busy: qcom_smd / passport-modemlink already owns the modem edge)\n",
		       PQ_MBOX_BIT, rc);
		goto fail;
	}

	for (i = 0; i < PQ_NCH; i++)
		if (pq_ch[i].found)
			pq_log(&pq_ch[i], "found (read only)");

	rc = alloc_chrdev_region(&pq.devt, 0, PQ_NCH, "passport_qmux");
	if (rc) {
		pq.devt = 0;
		goto fail;
	}
	cdev_init(&pq.cdev, &pq_fops);
	pq.cdev.owner = THIS_MODULE;
	rc = cdev_add(&pq.cdev, pq.devt, PQ_NCH);
	if (rc)
		goto fail;
	pq.cdev_added = true;
	pq.class = class_create("passport_qmux");
	if (IS_ERR(pq.class)) {
		rc = PTR_ERR(pq.class);
		pq.class = NULL;
		goto fail;
	}
	for (i = 0; i < PQ_NCH; i++)
		if (pq_ch[i].found)
			device_create(pq.class, &pq.pdev->dev, MKDEV(MAJOR(pq.devt), MINOR(pq.devt) + i), NULL,
				      "smdcntl%d", i);
	if (!proc_create_single("passport_qmux", 0400, NULL, pq_proc_show))
		pr_err("no /proc/passport_qmux\n");
	atomic_notifier_chain_register(&panic_notifier_list, &pq_panic_nb);
	register_reboot_notifier(&pq_reboot_nb);
	pr_info("%d of %d QMUX control channels found; irq %d, mailbox apcs %d; nothing written until a /dev/smdcntlN is opened; reopen_closed=%d allow_wds=%d allow_wms=%d allow_voice=%d; ssr reason \"%s\"\n",
		found, PQ_NCH, pq.irq, PQ_MBOX_BIT, reopen_closed, allow_wds, allow_wms, allow_voice, pq.ssr);
	return 0;

fail:
	pq_cleanup();
	return rc;
}

static void __exit pq_exit(void)
{
	unregister_reboot_notifier(&pq_reboot_nb);
	atomic_notifier_chain_unregister(&panic_notifier_list, &pq_panic_nb);
	remove_proc_entry("passport_qmux", NULL);
	pq_cleanup();
	pr_info("unloaded; adopted channels stay OPENED as found (nothing reset)\n");
}

module_init(pq_init);
module_exit(pq_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Passport: adopt the modem's QMUX control channels BB10 left open, as /dev/smdcntl0-9 (port of bb2droid board-q20-modem.c)");
