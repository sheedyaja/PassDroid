// SPDX-License-Identifier: GPL-2.0-only
/*
 * Qualcomm BAM-DMUX network driver, Passport variant.
 *
 * Based on drivers/net/wwan/qcom_bam_dmux.c of Linux 7.3.8:
 *   Copyright (c) 2020, Stephan Gerhold <stephan@gerhold.net>
 *
 * Passport changes (BlackBerry Passport, MSM8974, mainline 7.3.8, modem left
 * running by BB10 after the hand-off):
 *  - No DT change. The board DT already has the "qcom,bam-dmux" node, but as a
 *    child of the disabled remoteproc@fc880000 node, so nothing creates its
 *    device. This module creates a platform device for that node at insmod.
 *    The remoteproc node stays disabled: the modem is not restarted.
 *  - attach=0 (the default) only reads and reports: SMSM bits, the A2 BAM DMA
 *    device, the node. Nothing is created and nothing is written.
 *  - The apps pc-ack bit's start value is read from SMEM instead of assumed 0.
 *    The device is not created if the apps pc vote bit is already set.
 *  - assume_open: channels to treat as opened by the modem at probe (BB10
 *    opened them in its session; the modem may not send OPEN again).
 *  - power_test=1: one power vote after probe (runtime resume), then the vote
 *    is dropped by autosuspend.
 *  - Netdevs are named "rmnet%d" by default (ifname) and accept the msm_rmnet
 *    ioctls the bb2droid RIL uses (SET_LLP_IP, QoS header on/off). With the
 *    QoS header on, each uplink packet gets the 6-byte QMI QoS header, as
 *    msm_rmnet_bam did.
 *
 * BB10-like DMUX use (2026-12-14, after a modem reset in the first data call,
 * see parts/12-volte/DATA-PATH.md). bb2droid found on the BlackBerry Classic
 * that BB10 votes for A2 power once and never drops it, sends OPEN only as
 * command 4 (OPEN_NO_A2_PC) and never CLOSE. Defaults now follow that:
 *  - hold_power=1: the first power-up (power_test or the first "up") keeps
 *    its runtime PM reference until unload: no A2 power collapse.
 *  - open_cmd=0: "up" sends no OPEN (1 or 4: that command).
 *  - send_close=0: "down" sends no CLOSE.
 *  - open_reply=4: an OPEN (1 or 4) from the modem is answered with this
 *    command on that channel (0: no answer).
 *  - Unknown commands are logged with the full header and the first bytes.
 *  - A 1 ms watcher reads the modem's SMSM word for 10 s after attach and
 *    after each "up". When the RESET bit (0x40) comes, the path stops at
 *    once: queues stopped, carrier off, no more power votes or TX.
 */

#include <linux/atomic.h>
#include <linux/bitops.h>
#include <linux/completion.h>
#include <linux/dma-mapping.h>
#include <linux/dmaengine.h>
#include <linux/hrtimer.h>
#include <linux/if_arp.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/netdevice.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/property.h>
#include <linux/soc/qcom/smem.h>
#include <linux/soc/qcom/smem_state.h>
#include <linux/spinlock.h>
#include <linux/wait.h>
#include <linux/workqueue.h>
#include <net/pkt_sched.h>

#define DRV_NAME			"passport-bam-dmux"

#define BAM_DMUX_BUFFER_SIZE		SZ_2K
#define BAM_DMUX_HDR_SIZE		sizeof(struct bam_dmux_hdr)
#define BAM_DMUX_MAX_DATA_SIZE		(BAM_DMUX_BUFFER_SIZE - BAM_DMUX_HDR_SIZE)
#define BAM_DMUX_NUM_SKB		32

#define BAM_DMUX_HDR_MAGIC		0x33fc

#define BAM_DMUX_AUTOSUSPEND_DELAY	1000
#define BAM_DMUX_REMOTE_TIMEOUT		msecs_to_jiffies(2000)

/* SMEM item of the SMSM state vector; entry 0 is apps, entry 1 the modem */
#define PP_SMEM_SMSM_SHARED_STATE	85
#define PP_SMSM_APPS			0
#define PP_SMSM_MODEM			1

/* msm_rmnet private ioctls (SIOCDEVPRIVATE range), as the bb2droid RIL uses them */
#define RMNET_IOCTL_SET_LLP_ETHERNET	0x89F1
#define RMNET_IOCTL_SET_LLP_IP		0x89F2
#define RMNET_IOCTL_GET_LLP		0x89F3
#define RMNET_IOCTL_SET_QOS_ENABLE	0x89F4
#define RMNET_IOCTL_SET_QOS_DISABLE	0x89F5
#define RMNET_IOCTL_GET_QOS		0x89F6
#define RMNET_IOCTL_GET_OPMODE		0x89F7
#define RMNET_IOCTL_OPEN		0x89F8
#define RMNET_IOCTL_CLOSE		0x89F9

#define RMNET_MODE_LLP_IP		0x02
#define RMNET_MODE_QOS			0x04

static bool attach;
module_param(attach, bool, 0444);
MODULE_PARM_DESC(attach, "Create the bam-dmux device (0: only read and report)");

static uint assume_open;
module_param(assume_open, uint, 0444);
MODULE_PARM_DESC(assume_open, "Bit mask of channels (0-7) to treat as opened by the modem at probe");

static bool power_test;
module_param(power_test, bool, 0444);
MODULE_PARM_DESC(power_test, "Vote for A2 power once after probe and report the result");

static char *ifname = "rmnet%d";
module_param(ifname, charp, 0444);
MODULE_PARM_DESC(ifname, "Netdev name pattern (must contain %d)");

static bool hold_power = true;
module_param(hold_power, bool, 0444);
MODULE_PARM_DESC(hold_power, "Keep the A2 power vote after the first power-up until unload (BB10 never drops it)");

static uint open_cmd;
module_param(open_cmd, uint, 0444);
MODULE_PARM_DESC(open_cmd, "Command sent on up: 0 none (default), 1 OPEN, 4 OPEN_NO_A2_PC");

static bool send_close;
module_param(send_close, bool, 0444);
MODULE_PARM_DESC(send_close, "Send CLOSE on down (BB10 never does)");

static uint open_reply = 4;
module_param(open_reply, uint, 0444);
MODULE_PARM_DESC(open_reply, "Command sent in reply to the modem's OPEN: 0 none, 1 OPEN, 4 OPEN_NO_A2_PC (default)");

static bool tx_pad;
module_param(tx_pad, bool, 0444);
static unsigned int log_frames = 3;
module_param(log_frames, uint, 0644);
MODULE_PARM_DESC(log_frames, "Log uplink/downlink frames while the packet count is at or below this (default 3; writable)");

MODULE_PARM_DESC(tx_pad, "Pad uplink frames to 4 bytes as mainline does (BB10 never pads; default off)");

static bool qos_mark;
module_param(qos_mark, bool, 0444);
MODULE_PARM_DESC(qos_mark, "Use skb->mark as the QoS flow id (msm_rmnet); default off: flow 0, the default bearer");

static bool qmap_ack = true;
module_param(qmap_ack, bool, 0444);
MODULE_PARM_DESC(qmap_ack, "ACK the modem's QMAP flow commands (DMUX command 5), as BB10 does (default on)");

enum {
	BAM_DMUX_CMD_DATA,
	BAM_DMUX_CMD_OPEN,
	BAM_DMUX_CMD_CLOSE,
	BAM_DMUX_CMD_STATUS,
	BAM_DMUX_CMD_OPEN_NO_A2_PC,
	BAM_DMUX_CMD_QMAP,	/* BB10: in-band QMAP command, answered with an ACK */
};

/* QMAP command payload (BB10 msm_qmap_receive_data; mainline rmnet_map_command) */
#define PP_QMAP_CD			0x80	/* byte 0: command, not data */
#define PP_QMAP_FLOW_DISABLE		1	/* byte 4: suspend */
#define PP_QMAP_FLOW_ENABLE		2	/* byte 4: resume */
#define PP_QMAP_TYPE_MASK		0x03	/* byte 5, low 2 bits */
#define PP_QMAP_TYPE_REQUEST		0
#define PP_QMAP_TYPE_ACK		1
#define PP_QMAP_MIN			12	/* map header + command header */
#define PP_QMAP_MAX			32
#define PP_QMAP_SLOTS			8

#define PP_SMSM_RESET			BIT(6)
#define PP_WATCH_PERIOD_NS		(1 * NSEC_PER_MSEC)
#define PP_WATCH_SAMPLES		10000	/* 10 s */

enum {
	BAM_DMUX_CH_DATA_0,
	BAM_DMUX_CH_DATA_1,
	BAM_DMUX_CH_DATA_2,
	BAM_DMUX_CH_DATA_3,
	BAM_DMUX_CH_DATA_4,
	BAM_DMUX_CH_DATA_5,
	BAM_DMUX_CH_DATA_6,
	BAM_DMUX_CH_DATA_7,
	BAM_DMUX_NUM_CH
};

struct bam_dmux_hdr {
	u16 magic;
	u8 signal;
	u8 cmd;
	u8 pad;
	u8 ch;
	u16 len;
};

/* msm_rmnet's struct QMI_QOS_HDR_S on 32-bit ARM: 6 bytes, uplink only */
struct bam_dmux_qos_hdr {
	u8 version;
	u8 flags;
	__le32 flow_id;
} __packed;

struct bam_dmux_skb_dma {
	struct bam_dmux *dmux;
	struct sk_buff *skb;
	dma_addr_t addr;
};

struct bam_dmux {
	struct device *dev;

	int pc_irq;
	bool pc_state, pc_ack_state;
	struct qcom_smem_state *pc, *pc_ack;
	u32 pc_mask, pc_ack_mask;
	wait_queue_head_t pc_wait;
	struct completion pc_ack_completion;

	struct dma_chan *rx, *tx;
	struct bam_dmux_skb_dma rx_skbs[BAM_DMUX_NUM_SKB];
	struct bam_dmux_skb_dma tx_skbs[BAM_DMUX_NUM_SKB];
	spinlock_t tx_lock; /* Protect tx_skbs, tx_next_skb */
	unsigned int tx_next_skb;
	atomic_long_t tx_deferred_skb;
	struct work_struct tx_wakeup_work;

	DECLARE_BITMAP(remote_channels, BAM_DMUX_NUM_CH);
	struct work_struct register_netdev_work;
	struct net_device *netdevs[BAM_DMUX_NUM_CH];

	/* Passport: BB10-like use and the reset watcher */
	bool held;			/* hold_power reference taken */
	struct mutex hold_lock;		/* the first power-up, once */
	unsigned long reply_channels;	/* channels owed an OPEN reply */
	struct work_struct open_reply_work;
	u32 *smsm;			/* SMEM item 85, read only */
	u32 last_modem;
	atomic_t dead;			/* modem RESET seen: nothing more is sent */
	atomic_t watch_left;		/* samples left */
	struct hrtimer watch_timer;
	struct work_struct dead_work;
	/* QMAP ACKs owed to the modem: queued in RX (atomic), sent by qmap_work */
	spinlock_t qmap_lock;
	unsigned int qmap_head, qmap_tail;
	struct {
		u8 ch;
		u8 len;
		u8 data[PP_QMAP_MAX];
	} qmap_q[PP_QMAP_SLOTS];
	struct work_struct qmap_work;
	atomic_t qmap_acked, qmap_dropped;
};

struct bam_dmux_netdev {
	struct bam_dmux *dmux;
	u8 ch;
	bool qos;
};

/* SMSM words, read only. 0 on success. */
static int pp_smsm_read(u32 *apps, u32 *modem)
{
	size_t size = 0;
	u32 *states;

	states = qcom_smem_get(QCOM_SMEM_HOST_ANY, PP_SMEM_SMSM_SHARED_STATE, &size);
	if (IS_ERR(states))
		return PTR_ERR(states);
	if (size < 2 * sizeof(u32))
		return -EINVAL;

	*apps = readl(&states[PP_SMSM_APPS]);
	*modem = readl(&states[PP_SMSM_MODEM]);
	return 0;
}

static void bam_dmux_pc_vote(struct bam_dmux *dmux, bool enable)
{
	reinit_completion(&dmux->pc_ack_completion);
	qcom_smem_state_update_bits(dmux->pc, dmux->pc_mask,
				    enable ? dmux->pc_mask : 0);
}

static void bam_dmux_pc_ack(struct bam_dmux *dmux)
{
	qcom_smem_state_update_bits(dmux->pc_ack, dmux->pc_ack_mask,
				    dmux->pc_ack_state ? 0 : dmux->pc_ack_mask);
	dmux->pc_ack_state = !dmux->pc_ack_state;
}

static bool bam_dmux_skb_dma_map(struct bam_dmux_skb_dma *skb_dma,
				 enum dma_data_direction dir)
{
	struct device *dev = skb_dma->dmux->dev;

	skb_dma->addr = dma_map_single(dev, skb_dma->skb->data, skb_dma->skb->len, dir);
	if (dma_mapping_error(dev, skb_dma->addr)) {
		dev_err(dev, "Failed to DMA map buffer\n");
		skb_dma->addr = 0;
		return false;
	}

	return true;
}

static void bam_dmux_skb_dma_unmap(struct bam_dmux_skb_dma *skb_dma,
				   enum dma_data_direction dir)
{
	dma_unmap_single(skb_dma->dmux->dev, skb_dma->addr, skb_dma->skb->len, dir);
	skb_dma->addr = 0;
}

static void bam_dmux_tx_wake_queues(struct bam_dmux *dmux)
{
	int i;

	dev_dbg(dmux->dev, "wake queues\n");

	for (i = 0; i < BAM_DMUX_NUM_CH; ++i) {
		struct net_device *netdev = dmux->netdevs[i];

		if (netdev && netif_running(netdev))
			netif_wake_queue(netdev);
	}
}

static void bam_dmux_tx_stop_queues(struct bam_dmux *dmux)
{
	int i;

	dev_dbg(dmux->dev, "stop queues\n");

	for (i = 0; i < BAM_DMUX_NUM_CH; ++i) {
		struct net_device *netdev = dmux->netdevs[i];

		if (netdev)
			netif_stop_queue(netdev);
	}
}

static void bam_dmux_tx_done(struct bam_dmux_skb_dma *skb_dma)
{
	struct bam_dmux *dmux = skb_dma->dmux;
	unsigned long flags;

	pm_runtime_put_autosuspend(dmux->dev);

	if (skb_dma->addr)
		bam_dmux_skb_dma_unmap(skb_dma, DMA_TO_DEVICE);

	spin_lock_irqsave(&dmux->tx_lock, flags);
	skb_dma->skb = NULL;
	if (skb_dma == &dmux->tx_skbs[dmux->tx_next_skb % BAM_DMUX_NUM_SKB])
		bam_dmux_tx_wake_queues(dmux);
	spin_unlock_irqrestore(&dmux->tx_lock, flags);
}

static void bam_dmux_tx_callback(void *data)
{
	struct bam_dmux_skb_dma *skb_dma = data;
	struct sk_buff *skb = skb_dma->skb;

	bam_dmux_tx_done(skb_dma);
	dev_consume_skb_any(skb);
}

static bool bam_dmux_skb_dma_submit_tx(struct bam_dmux_skb_dma *skb_dma)
{
	struct bam_dmux *dmux = skb_dma->dmux;
	struct dma_async_tx_descriptor *desc;

	desc = dmaengine_prep_slave_single(dmux->tx, skb_dma->addr,
					   skb_dma->skb->len, DMA_MEM_TO_DEV,
					   DMA_PREP_INTERRUPT);
	if (!desc) {
		dev_err(dmux->dev, "Failed to prepare TX DMA buffer\n");
		return false;
	}

	desc->callback = bam_dmux_tx_callback;
	desc->callback_param = skb_dma;
	desc->cookie = dmaengine_submit(desc);
	return true;
}

static struct bam_dmux_skb_dma *
bam_dmux_tx_queue(struct bam_dmux *dmux, struct sk_buff *skb)
{
	struct bam_dmux_skb_dma *skb_dma;
	unsigned long flags;

	spin_lock_irqsave(&dmux->tx_lock, flags);

	skb_dma = &dmux->tx_skbs[dmux->tx_next_skb % BAM_DMUX_NUM_SKB];
	if (skb_dma->skb) {
		bam_dmux_tx_stop_queues(dmux);
		spin_unlock_irqrestore(&dmux->tx_lock, flags);
		return NULL;
	}
	skb_dma->skb = skb;

	dmux->tx_next_skb++;
	if (dmux->tx_skbs[dmux->tx_next_skb % BAM_DMUX_NUM_SKB].skb)
		bam_dmux_tx_stop_queues(dmux);

	spin_unlock_irqrestore(&dmux->tx_lock, flags);
	return skb_dma;
}

static int pp_send_frame(struct bam_dmux *dmux, u8 ch, u8 cmd, const u8 *data, unsigned int len)
{
	struct bam_dmux_skb_dma *skb_dma;
	struct bam_dmux_hdr *hdr;
	struct sk_buff *skb;
	unsigned int pad = ALIGN(len, 4) - len;
	int ret;

	if (atomic_read(&dmux->dead))
		return -ENODEV;

	skb = alloc_skb(sizeof(*hdr) + len + pad, GFP_KERNEL);
	if (!skb)
		return -ENOMEM;

	hdr = skb_put_zero(skb, sizeof(*hdr));
	hdr->magic = BAM_DMUX_HDR_MAGIC;
	hdr->cmd = cmd;
	hdr->ch = ch;
	hdr->pad = pad;
	hdr->len = len;
	if (len)
		skb_put_data(skb, data, len);
	if (pad)
		skb_put_zero(skb, pad);
	if (cmd != BAM_DMUX_CMD_QMAP)
		dev_info(dmux->dev, "send command %u on channel %u\n", cmd, ch);

	skb_dma = bam_dmux_tx_queue(dmux, skb);
	if (!skb_dma) {
		ret = -EAGAIN;
		goto free_skb;
	}

	ret = pm_runtime_get_sync(dmux->dev);
	if (ret < 0)
		goto tx_fail;

	if (!bam_dmux_skb_dma_map(skb_dma, DMA_TO_DEVICE)) {
		ret = -ENOMEM;
		goto tx_fail;
	}

	if (!bam_dmux_skb_dma_submit_tx(skb_dma)) {
		ret = -EIO;
		goto tx_fail;
	}

	dma_async_issue_pending(dmux->tx);
	return 0;

tx_fail:
	bam_dmux_tx_done(skb_dma);
free_skb:
	dev_kfree_skb(skb);
	return ret;
}

static int pp_send_cmd(struct bam_dmux *dmux, u8 ch, u8 cmd)
{
	return pp_send_frame(dmux, ch, cmd, NULL, 0);
}

/* hold_power: the first power-up keeps its reference until unload. */
static int pp_hold(struct bam_dmux *dmux)
{
	int ret = 0;

	if (!hold_power)
		return 0;
	mutex_lock(&dmux->hold_lock);
	if (!dmux->held) {
		ret = pm_runtime_resume_and_get(dmux->dev);
		if (!ret) {
			dmux->held = true;
			dev_info(dmux->dev, "A2 power vote held until unload\n");
		} else {
			dev_err(dmux->dev, "A2 power-up for the hold failed: %d\n", ret);
		}
	}
	mutex_unlock(&dmux->hold_lock);
	return ret;
}

static void pp_watch_start(struct bam_dmux *dmux, const char *why)
{
	if (atomic_read(&dmux->dead) || !dmux->smsm)
		return;
	dmux->last_modem = readl(&dmux->smsm[PP_SMSM_MODEM]);
	dev_info(dmux->dev, "SMSM watch 10 s (%s): modem %#010x\n", why, dmux->last_modem);
	atomic_set(&dmux->watch_left, PP_WATCH_SAMPLES);
	hrtimer_start(&dmux->watch_timer, ns_to_ktime(PP_WATCH_PERIOD_NS), HRTIMER_MODE_REL);
}

static int bam_dmux_netdev_open(struct net_device *netdev)
{
	struct bam_dmux_netdev *bndev = netdev_priv(netdev);
	struct bam_dmux *dmux = bndev->dmux;
	int ret;

	if (atomic_read(&dmux->dead))
		return -ENODEV;

	pp_watch_start(dmux, "up");

	ret = pp_hold(dmux);
	if (ret)
		return ret;

	if (open_cmd) {
		ret = pp_send_cmd(dmux, bndev->ch, open_cmd);
		if (ret) {
			netdev_err(netdev, "open command not sent: %d\n", ret);
			return ret;
		}
	}

	netif_start_queue(netdev);
	return 0;
}

static int bam_dmux_netdev_stop(struct net_device *netdev)
{
	struct bam_dmux_netdev *bndev = netdev_priv(netdev);

	netif_stop_queue(netdev);
	if (send_close)
		pp_send_cmd(bndev->dmux, bndev->ch, BAM_DMUX_CMD_CLOSE);
	return 0;
}

static unsigned int needed_room(unsigned int avail, unsigned int needed)
{
	if (avail >= needed)
		return 0;
	return needed - avail;
}

static int bam_dmux_tx_prepare_skb(struct bam_dmux_netdev *bndev,
				   struct sk_buff *skb)
{
	unsigned int qos = READ_ONCE(bndev->qos) ? sizeof(struct bam_dmux_qos_hdr) : 0;
	unsigned int head = needed_room(skb_headroom(skb), BAM_DMUX_HDR_SIZE + qos);
	/* BB10 (smd_bam_stream_write_ext) and bb2droid send pad 0, exact length */
	unsigned int pad = tx_pad ? sizeof(u32) - (skb->len + qos) % sizeof(u32) : 0;
	unsigned int tail = needed_room(skb_tailroom(skb), pad);
	struct bam_dmux_qos_hdr *qh;
	struct bam_dmux_hdr *hdr;
	int ret;

	if (head || tail || skb_cloned(skb)) {
		ret = pskb_expand_head(skb, head, tail, GFP_ATOMIC);
		if (ret)
			return ret;
	}

	if (qos) {
		qh = skb_push(skb, sizeof(*qh));
		qh->version = 1;
		qh->flags = 0;
		/*
		 * On Android skb->mark is netd's fwmark, not a modem QoS flow;
		 * an unknown flow id resets the modem (run 4). BB10 sends the
		 * QoS flow id, 0 for the default bearer.
		 */
		qh->flow_id = cpu_to_le32(qos_mark ? skb->mark : 0);
	}

	hdr = skb_push(skb, sizeof(*hdr));
	hdr->magic = BAM_DMUX_HDR_MAGIC;
	hdr->signal = 0;
	hdr->cmd = BAM_DMUX_CMD_DATA;
	hdr->pad = pad;
	hdr->ch = bndev->ch;
	hdr->len = skb->len - sizeof(*hdr);
	if (pad)
		skb_put_zero(skb, pad);

	return 0;
}

static netdev_tx_t bam_dmux_netdev_start_xmit(struct sk_buff *skb,
					      struct net_device *netdev)
{
	struct bam_dmux_netdev *bndev = netdev_priv(netdev);
	struct bam_dmux *dmux = bndev->dmux;
	struct bam_dmux_skb_dma *skb_dma;
	int active, ret;

	if (atomic_read(&dmux->dead)) {
		dev_kfree_skb_any(skb);
		netdev->stats.tx_dropped++;
		return NETDEV_TX_OK;
	}

	skb_dma = bam_dmux_tx_queue(dmux, skb);
	if (!skb_dma)
		return NETDEV_TX_BUSY;

	active = pm_runtime_get(dmux->dev);
	if (active < 0 && active != -EINPROGRESS)
		goto drop;

	ret = bam_dmux_tx_prepare_skb(bndev, skb);
	if (ret)
		goto drop;

	/* Passport: count uplink frames; log the first three (header bytes only) */
	netdev->stats.tx_packets++;
	netdev->stats.tx_bytes += skb->len;
	if (netdev->stats.tx_packets <= log_frames)
		netdev_info(netdev, "uplink frame %lu: %u bytes, head %*ph\n",
			    netdev->stats.tx_packets, skb->len,
			    (int)min_t(unsigned int, skb->len, 16), skb->data);

	if (!bam_dmux_skb_dma_map(skb_dma, DMA_TO_DEVICE))
		goto drop;

	if (active <= 0) {
		/* Cannot sleep here so mark skb for wakeup handler and return */
		if (!atomic_long_fetch_or(BIT(skb_dma - dmux->tx_skbs),
					  &dmux->tx_deferred_skb))
			queue_pm_work(&dmux->tx_wakeup_work);
		return NETDEV_TX_OK;
	}

	if (!bam_dmux_skb_dma_submit_tx(skb_dma))
		goto drop;

	dma_async_issue_pending(dmux->tx);
	return NETDEV_TX_OK;

drop:
	bam_dmux_tx_done(skb_dma);
	dev_kfree_skb_any(skb);
	return NETDEV_TX_OK;
}

static void bam_dmux_tx_wakeup_work(struct work_struct *work)
{
	struct bam_dmux *dmux = container_of(work, struct bam_dmux, tx_wakeup_work);
	unsigned long pending;
	int ret, i;

	ret = pm_runtime_resume_and_get(dmux->dev);
	if (ret < 0) {
		dev_err(dmux->dev, "Failed to resume: %d\n", ret);
		return;
	}

	pending = atomic_long_xchg(&dmux->tx_deferred_skb, 0);
	if (!pending)
		goto out;

	dev_dbg(dmux->dev, "pending skbs after wakeup: %#lx\n", pending);
	for_each_set_bit(i, &pending, BAM_DMUX_NUM_SKB) {
		bam_dmux_skb_dma_submit_tx(&dmux->tx_skbs[i]);
	}
	dma_async_issue_pending(dmux->tx);

out:
	pm_runtime_put_autosuspend(dmux->dev);
}

/* The msm_rmnet ioctls. Only raw IP is supported; the QoS header can be switched. */
static int bam_dmux_netdev_siocdevprivate(struct net_device *netdev, struct ifreq *ifr,
					  void __user *data, int cmd)
{
	struct bam_dmux_netdev *bndev = netdev_priv(netdev);
	unsigned long mode = RMNET_MODE_LLP_IP | (READ_ONCE(bndev->qos) ? RMNET_MODE_QOS : 0);

	switch (cmd) {
	case RMNET_IOCTL_SET_LLP_IP:
	case RMNET_IOCTL_OPEN:
	case RMNET_IOCTL_CLOSE:
		return 0;
	case RMNET_IOCTL_SET_LLP_ETHERNET:
		return -EOPNOTSUPP;
	case RMNET_IOCTL_SET_QOS_ENABLE:
		WRITE_ONCE(bndev->qos, true);
		netdev_info(netdev, "QoS header on\n");
		return 0;
	case RMNET_IOCTL_SET_QOS_DISABLE:
		WRITE_ONCE(bndev->qos, false);
		netdev_info(netdev, "QoS header off\n");
		return 0;
	case RMNET_IOCTL_GET_LLP:
		ifr->ifr_ifru.ifru_data = (void __user *)(mode & RMNET_MODE_LLP_IP);
		return 0;
	case RMNET_IOCTL_GET_QOS:
		ifr->ifr_ifru.ifru_data = (void __user *)(mode & RMNET_MODE_QOS);
		return 0;
	case RMNET_IOCTL_GET_OPMODE:
		ifr->ifr_ifru.ifru_data = (void __user *)mode;
		return 0;
	default:
		return -EOPNOTSUPP;
	}
}

static const struct net_device_ops bam_dmux_ops = {
	.ndo_open		= bam_dmux_netdev_open,
	.ndo_stop		= bam_dmux_netdev_stop,
	.ndo_start_xmit		= bam_dmux_netdev_start_xmit,
	.ndo_siocdevprivate	= bam_dmux_netdev_siocdevprivate,
};

static const struct device_type wwan_type = {
	.name = "wwan",
};

static void bam_dmux_netdev_setup(struct net_device *dev)
{
	dev->netdev_ops = &bam_dmux_ops;

	dev->type = ARPHRD_RAWIP;
	SET_NETDEV_DEVTYPE(dev, &wwan_type);
	dev->flags = IFF_POINTOPOINT | IFF_NOARP;

	dev->mtu = ETH_DATA_LEN;
	dev->max_mtu = BAM_DMUX_MAX_DATA_SIZE;
	dev->needed_headroom = sizeof(struct bam_dmux_hdr) + sizeof(struct bam_dmux_qos_hdr);
	dev->needed_tailroom = sizeof(u32); /* word-aligned */
	dev->tx_queue_len = DEFAULT_TX_QUEUE_LEN;

	/* This perm addr will be used as interface identifier by IPv6 */
	dev->addr_assign_type = NET_ADDR_RANDOM;
	eth_random_addr(dev->perm_addr);
}

static void bam_dmux_register_netdev_work(struct work_struct *work)
{
	struct bam_dmux *dmux = container_of(work, struct bam_dmux, register_netdev_work);
	struct bam_dmux_netdev *bndev;
	struct net_device *netdev;
	int ch, ret;

	for_each_set_bit(ch, dmux->remote_channels, BAM_DMUX_NUM_CH) {
		if (dmux->netdevs[ch])
			continue;

		netdev = alloc_netdev(sizeof(*bndev), ifname, NET_NAME_ENUM,
				      bam_dmux_netdev_setup);
		if (!netdev)
			return;

		SET_NETDEV_DEV(netdev, dmux->dev);
		netdev->dev_port = ch;

		bndev = netdev_priv(netdev);
		bndev->dmux = dmux;
		bndev->ch = ch;

		ret = register_netdev(netdev);
		if (ret) {
			dev_err(dmux->dev, "Failed to register netdev for channel %u: %d\n",
				ch, ret);
			free_netdev(netdev);
			return;
		}

		dmux->netdevs[ch] = netdev;
		dev_info(dmux->dev, "channel %u: %s\n", ch, netdev->name);
	}
}

static void bam_dmux_rx_callback(void *data);

static bool bam_dmux_skb_dma_submit_rx(struct bam_dmux_skb_dma *skb_dma)
{
	struct bam_dmux *dmux = skb_dma->dmux;
	struct dma_async_tx_descriptor *desc;

	desc = dmaengine_prep_slave_single(dmux->rx, skb_dma->addr,
					   skb_dma->skb->len, DMA_DEV_TO_MEM,
					   DMA_PREP_INTERRUPT);
	if (!desc) {
		dev_err(dmux->dev, "Failed to prepare RX DMA buffer\n");
		return false;
	}

	desc->callback = bam_dmux_rx_callback;
	desc->callback_param = skb_dma;
	desc->cookie = dmaengine_submit(desc);
	return true;
}

static bool bam_dmux_skb_dma_queue_rx(struct bam_dmux_skb_dma *skb_dma, gfp_t gfp)
{
	if (!skb_dma->skb) {
		skb_dma->skb = __netdev_alloc_skb(NULL, BAM_DMUX_BUFFER_SIZE, gfp);
		if (!skb_dma->skb)
			return false;
		skb_put(skb_dma->skb, BAM_DMUX_BUFFER_SIZE);
	}

	return bam_dmux_skb_dma_map(skb_dma, DMA_FROM_DEVICE) &&
	       bam_dmux_skb_dma_submit_rx(skb_dma);
}

static void bam_dmux_cmd_data(struct bam_dmux_skb_dma *skb_dma)
{
	struct bam_dmux *dmux = skb_dma->dmux;
	struct sk_buff *skb = skb_dma->skb;
	struct bam_dmux_hdr *hdr = (struct bam_dmux_hdr *)skb->data;
	struct net_device *netdev = dmux->netdevs[hdr->ch];

	if (!netdev || !netif_running(netdev)) {
		dev_warn_ratelimited(dmux->dev, "Data for inactive channel %u\n", hdr->ch);
		return;
	}

	if (hdr->len > BAM_DMUX_MAX_DATA_SIZE) {
		dev_err(dmux->dev, "Data larger than buffer? (%u > %u)\n",
			hdr->len, (u16)BAM_DMUX_MAX_DATA_SIZE);
		return;
	}

	skb_dma->skb = NULL; /* Hand over to network stack */

	skb_pull(skb, sizeof(*hdr));
	skb_trim(skb, hdr->len);
	skb->dev = netdev;

	/* Passport: count and log the first downlink frames */
	netdev->stats.rx_packets++;
	netdev->stats.rx_bytes += skb->len;
	if (netdev->stats.rx_packets <= log_frames)
		netdev_info(netdev, "downlink frame %lu: %u bytes, head %*ph\n",
			    netdev->stats.rx_packets, skb->len,
			    (int)min_t(unsigned int, skb->len, 16), skb->data);

	/*
	 * bb2droid / msm_rmnet: a downlink packet may start with the 6-byte QMI
	 * QoS header (version 1, then an IP version nibble after 6 bytes): drop it.
	 */
	if (skb->len > sizeof(struct bam_dmux_qos_hdr) && skb->data[0] == 1 &&
	    ((skb->data[sizeof(struct bam_dmux_qos_hdr)] & 0xf0) == 0x40 ||
	     (skb->data[sizeof(struct bam_dmux_qos_hdr)] & 0xf0) == 0x60))
		skb_pull(skb, sizeof(struct bam_dmux_qos_hdr));

	/* Only Raw-IP/QMAP is supported by this driver */
	switch (skb->data[0] & 0xf0) {
	case 0x40:
		skb->protocol = htons(ETH_P_IP);
		break;
	case 0x60:
		skb->protocol = htons(ETH_P_IPV6);
		break;
	default:
		skb->protocol = htons(ETH_P_MAP);
		break;
	}

	netif_receive_skb(skb);
}

static void bam_dmux_cmd_open(struct bam_dmux *dmux, struct bam_dmux_hdr *hdr)
{
	struct net_device *netdev = dmux->netdevs[hdr->ch];

	dev_info(dmux->dev, "modem opened channel %u\n", hdr->ch);

	/* Passport: BB10 answers the modem's OPEN with command 4, also on an open channel */
	if (open_reply) {
		set_bit(hdr->ch, &dmux->reply_channels);
		schedule_work(&dmux->open_reply_work);
	}

	if (__test_and_set_bit(hdr->ch, dmux->remote_channels)) {
		dev_warn(dmux->dev, "Channel already open: %u\n", hdr->ch);
		return;
	}

	if (netdev) {
		netif_device_attach(netdev);
	} else {
		/* Cannot sleep here, schedule work to register the netdev */
		schedule_work(&dmux->register_netdev_work);
	}
}

static void pp_open_reply_work(struct work_struct *work)
{
	struct bam_dmux *dmux = container_of(work, struct bam_dmux, open_reply_work);
	int ch, ret;

	for (ch = 0; ch < BAM_DMUX_NUM_CH; ch++) {
		if (!test_and_clear_bit(ch, &dmux->reply_channels))
			continue;
		ret = pp_hold(dmux);
		if (!ret)
			ret = pp_send_cmd(dmux, ch, open_reply);
		if (ret)
			dev_err(dmux->dev, "OPEN reply on channel %d not sent: %d\n", ch, ret);
	}
}

/* Log what the modem sent that this driver does not know, with its bytes. */
static void pp_log_unknown(struct bam_dmux *dmux, struct sk_buff *skb, struct bam_dmux_hdr *hdr)
{
	unsigned int n = min_t(unsigned int, BAM_DMUX_HDR_SIZE + hdr->len, 40);

	dev_err_ratelimited(dmux->dev,
			    "unknown command %u on channel %u: signal %#04x pad %u len %u, bytes %*ph\n",
			    hdr->cmd, hdr->ch, hdr->signal, hdr->pad, hdr->len,
			    (int)min_t(unsigned int, n, BAM_DMUX_BUFFER_SIZE), skb->data);
}

/*
 * DMUX command 5 carries a QMAP command (BB10 libsmd_bam: read_ext type 5 ->
 * link packet type 1). BB10's msm_qmap_receive_data sets the type bits of
 * byte 5 to ACK and sends the same bytes back as command 5, signal 0
 * (link_smd_bam_write). The modem resets if no ACK comes. Atomic context:
 * copy the bytes here, send from qmap_work.
 */
static void pp_cmd_qmap(struct bam_dmux *dmux, struct sk_buff *skb, struct bam_dmux_hdr *hdr)
{
	const u8 *p = skb->data + BAM_DMUX_HDR_SIZE;
	unsigned long flags;
	unsigned int next;

	if (!qmap_ack || hdr->len < PP_QMAP_MIN || hdr->len > PP_QMAP_MAX ||
	    hdr->len > BAM_DMUX_MAX_DATA_SIZE || !(p[0] & PP_QMAP_CD) ||
	    (p[5] & PP_QMAP_TYPE_MASK) != PP_QMAP_TYPE_REQUEST) {
		pp_log_unknown(dmux, skb, hdr);
		return;
	}

	dev_info_ratelimited(dmux->dev, "QMAP %s on channel %u, transaction %*phN, ACK queued\n",
			     p[4] == PP_QMAP_FLOW_ENABLE ? "flow enable" :
			     p[4] == PP_QMAP_FLOW_DISABLE ? "flow disable" : "command",
			     hdr->ch, 4, p + 8);

	spin_lock_irqsave(&dmux->qmap_lock, flags);
	next = (dmux->qmap_head + 1) % PP_QMAP_SLOTS;
	if (next == dmux->qmap_tail) {
		spin_unlock_irqrestore(&dmux->qmap_lock, flags);
		atomic_inc(&dmux->qmap_dropped);
		dev_err_ratelimited(dmux->dev, "QMAP ACK queue full, ACK lost\n");
		return;
	}
	dmux->qmap_q[dmux->qmap_head].ch = hdr->ch;
	dmux->qmap_q[dmux->qmap_head].len = hdr->len;
	memcpy(dmux->qmap_q[dmux->qmap_head].data, p, hdr->len);
	dmux->qmap_q[dmux->qmap_head].data[5] =
		(p[5] & ~PP_QMAP_TYPE_MASK) | PP_QMAP_TYPE_ACK;
	dmux->qmap_head = next;
	spin_unlock_irqrestore(&dmux->qmap_lock, flags);

	queue_work(system_highpri_wq, &dmux->qmap_work);
}

static void pp_qmap_work(struct work_struct *work)
{
	struct bam_dmux *dmux = container_of(work, struct bam_dmux, qmap_work);
	u8 data[PP_QMAP_MAX];
	unsigned long flags;
	u8 ch, len;
	int ret;

	for (;;) {
		spin_lock_irqsave(&dmux->qmap_lock, flags);
		if (dmux->qmap_tail == dmux->qmap_head) {
			spin_unlock_irqrestore(&dmux->qmap_lock, flags);
			return;
		}
		ch = dmux->qmap_q[dmux->qmap_tail].ch;
		len = dmux->qmap_q[dmux->qmap_tail].len;
		memcpy(data, dmux->qmap_q[dmux->qmap_tail].data, len);
		dmux->qmap_tail = (dmux->qmap_tail + 1) % PP_QMAP_SLOTS;
		spin_unlock_irqrestore(&dmux->qmap_lock, flags);

		ret = pp_send_frame(dmux, ch, BAM_DMUX_CMD_QMAP, data, len);
		if (ret) {
			atomic_inc(&dmux->qmap_dropped);
			dev_err_ratelimited(dmux->dev, "QMAP ACK on channel %u not sent: %d\n", ch, ret);
		} else {
			dev_info_ratelimited(dmux->dev, "QMAP ACK sent on channel %u (%d so far)\n",
					     ch, atomic_inc_return(&dmux->qmap_acked));
		}
	}
}

static void bam_dmux_cmd_close(struct bam_dmux *dmux, struct bam_dmux_hdr *hdr)
{
	struct net_device *netdev = dmux->netdevs[hdr->ch];

	dev_info(dmux->dev, "modem closed channel %u\n", hdr->ch);

	if (!__test_and_clear_bit(hdr->ch, dmux->remote_channels)) {
		dev_err(dmux->dev, "Channel not open: %u\n", hdr->ch);
		return;
	}

	if (netdev)
		netif_device_detach(netdev);
}

static void bam_dmux_rx_callback(void *data)
{
	struct bam_dmux_skb_dma *skb_dma = data;
	struct bam_dmux *dmux = skb_dma->dmux;
	struct sk_buff *skb = skb_dma->skb;
	struct bam_dmux_hdr *hdr = (struct bam_dmux_hdr *)skb->data;

	bam_dmux_skb_dma_unmap(skb_dma, DMA_FROM_DEVICE);

	if (hdr->magic != BAM_DMUX_HDR_MAGIC) {
		dev_err_ratelimited(dmux->dev, "Invalid magic in header: %#x\n", hdr->magic);
		goto out;
	}

	if (hdr->ch >= BAM_DMUX_NUM_CH) {
		dev_dbg(dmux->dev, "Unsupported channel: %u\n", hdr->ch);
		goto out;
	}

	switch (hdr->cmd) {
	case BAM_DMUX_CMD_DATA:
		bam_dmux_cmd_data(skb_dma);
		break;
	case BAM_DMUX_CMD_OPEN:
	case BAM_DMUX_CMD_OPEN_NO_A2_PC:
		dev_info(dmux->dev, "modem OPEN (command %u)\n", hdr->cmd);
		bam_dmux_cmd_open(dmux, hdr);
		break;
	case BAM_DMUX_CMD_CLOSE:
		bam_dmux_cmd_close(dmux, hdr);
		break;
	case BAM_DMUX_CMD_QMAP:
		pp_cmd_qmap(dmux, skb, hdr);
		break;
	default:
		pp_log_unknown(dmux, skb, hdr);
		break;
	}

out:
	if (bam_dmux_skb_dma_queue_rx(skb_dma, GFP_ATOMIC))
		dma_async_issue_pending(dmux->rx);
}

static bool bam_dmux_power_on(struct bam_dmux *dmux)
{
	struct device *dev = dmux->dev;
	struct dma_slave_config dma_rx_conf = {
		.direction = DMA_DEV_TO_MEM,
		.src_maxburst = BAM_DMUX_BUFFER_SIZE,
	};
	int i;

	dmux->rx = dma_request_chan(dev, "rx");
	if (IS_ERR(dmux->rx)) {
		dev_err(dev, "Failed to request RX DMA channel: %pe\n", dmux->rx);
		dmux->rx = NULL;
		return false;
	}
	dmaengine_slave_config(dmux->rx, &dma_rx_conf);

	for (i = 0; i < BAM_DMUX_NUM_SKB; i++) {
		if (!bam_dmux_skb_dma_queue_rx(&dmux->rx_skbs[i], GFP_KERNEL))
			return false;
	}
	dma_async_issue_pending(dmux->rx);

	return true;
}

static void bam_dmux_free_skbs(struct bam_dmux_skb_dma skbs[],
			       enum dma_data_direction dir)
{
	int i;

	for (i = 0; i < BAM_DMUX_NUM_SKB; i++) {
		struct bam_dmux_skb_dma *skb_dma = &skbs[i];

		if (skb_dma->addr)
			bam_dmux_skb_dma_unmap(skb_dma, dir);
		if (skb_dma->skb) {
			dev_kfree_skb(skb_dma->skb);
			skb_dma->skb = NULL;
		}
	}
}

static void bam_dmux_power_off(struct bam_dmux *dmux)
{
	if (dmux->tx) {
		dmaengine_terminate_sync(dmux->tx);
		dma_release_channel(dmux->tx);
		dmux->tx = NULL;
	}

	if (dmux->rx) {
		dmaengine_terminate_sync(dmux->rx);
		dma_release_channel(dmux->rx);
		dmux->rx = NULL;
	}

	bam_dmux_free_skbs(dmux->rx_skbs, DMA_FROM_DEVICE);
}

static irqreturn_t bam_dmux_pc_irq(int irq, void *data)
{
	struct bam_dmux *dmux = data;
	bool new_state = !dmux->pc_state;

	if (atomic_read(&dmux->dead)) {
		dev_warn(dmux->dev, "modem A2 power: %u after RESET, ignored\n", new_state);
		return IRQ_HANDLED;
	}

	dev_info(dmux->dev, "modem A2 power: %u\n", new_state);

	if (new_state) {
		if (bam_dmux_power_on(dmux))
			bam_dmux_pc_ack(dmux);
		else
			bam_dmux_power_off(dmux);
	} else {
		bam_dmux_power_off(dmux);
		bam_dmux_pc_ack(dmux);
	}

	dmux->pc_state = new_state;
	wake_up_all(&dmux->pc_wait);

	return IRQ_HANDLED;
}

static irqreturn_t bam_dmux_pc_ack_irq(int irq, void *data)
{
	struct bam_dmux *dmux = data;

	dev_dbg(dmux->dev, "pc ack\n");
	complete_all(&dmux->pc_ack_completion);

	return IRQ_HANDLED;
}

static int bam_dmux_runtime_suspend(struct device *dev)
{
	struct bam_dmux *dmux = dev_get_drvdata(dev);

	dev_dbg(dev, "runtime suspend\n");
	if (atomic_read(&dmux->dead))
		return 0;
	bam_dmux_pc_vote(dmux, false);

	return 0;
}

static int __maybe_unused bam_dmux_runtime_resume(struct device *dev)
{
	struct bam_dmux *dmux = dev_get_drvdata(dev);

	dev_dbg(dev, "runtime resume\n");

	if (atomic_read(&dmux->dead))
		return -ENODEV;

	/*
	 * Passport: timeouts return -EAGAIN, not -ETIMEDOUT. Runtime PM keeps any
	 * other error in runtime_error and then refuses every later resume, so one
	 * missed modem ack would need an rmmod.
	 */

	/* Wait until previous power down was acked */
	if (!wait_for_completion_timeout(&dmux->pc_ack_completion,
					 BAM_DMUX_REMOTE_TIMEOUT))
		return -EAGAIN;

	/* Vote for power state */
	bam_dmux_pc_vote(dmux, true);

	/* Wait for ack */
	if (!wait_for_completion_timeout(&dmux->pc_ack_completion,
					 BAM_DMUX_REMOTE_TIMEOUT)) {
		dev_warn(dev, "modem did not ack the power vote\n");
		bam_dmux_pc_vote(dmux, false);
		return -EAGAIN;
	}

	/* Wait until we're up */
	if (!wait_event_timeout(dmux->pc_wait, dmux->pc_state,
				BAM_DMUX_REMOTE_TIMEOUT)) {
		dev_warn(dev, "modem acked but did not power the A2 BAM\n");
		bam_dmux_pc_vote(dmux, false);
		return -EAGAIN;
	}

	/* Ensure that we actually initialized successfully */
	if (!dmux->rx) {
		bam_dmux_pc_vote(dmux, false);
		return -ENXIO;
	}

	/* Request TX channel if necessary */
	if (dmux->tx)
		return 0;

	dmux->tx = dma_request_chan(dev, "tx");
	if (IS_ERR(dmux->tx)) {
		dev_err(dev, "Failed to request TX DMA channel: %pe\n", dmux->tx);
		dmux->tx = NULL;
		bam_dmux_runtime_suspend(dev);
		return -ENXIO;
	}

	return 0;
}

/* 1 ms SMSM watcher: reads only. Stops the path at once on the modem's RESET bit. */
static enum hrtimer_restart pp_watch_fn(struct hrtimer *t)
{
	struct bam_dmux *dmux = container_of(t, struct bam_dmux, watch_timer);
	u32 modem = readl(&dmux->smsm[PP_SMSM_MODEM]);

	if (modem != dmux->last_modem) {
		pr_info(DRV_NAME ": SMSM modem %#010x -> %#010x, apps %#010x\n",
			dmux->last_modem, modem, readl(&dmux->smsm[PP_SMSM_APPS]));
		dmux->last_modem = modem;
	}
	if ((modem & PP_SMSM_RESET) && !atomic_xchg(&dmux->dead, 1)) {
		schedule_work(&dmux->dead_work);
		return HRTIMER_NORESTART;
	}
	if (atomic_dec_return(&dmux->watch_left) <= 0)
		return HRTIMER_NORESTART;
	hrtimer_forward_now(t, ns_to_ktime(PP_WATCH_PERIOD_NS));
	return HRTIMER_RESTART;
}

static void pp_dead_work(struct work_struct *work)
{
	struct bam_dmux *dmux = container_of(work, struct bam_dmux, dead_work);
	int i;

	dev_emerg(dmux->dev, "modem RESET bit set (modem %#010x, apps %#010x): data path stopped, nothing more is sent\n",
		  readl(&dmux->smsm[PP_SMSM_MODEM]), readl(&dmux->smsm[PP_SMSM_APPS]));
	rtnl_lock();
	for (i = 0; i < BAM_DMUX_NUM_CH; i++) {
		if (!dmux->netdevs[i])
			continue;
		netif_stop_queue(dmux->netdevs[i]);
		netif_carrier_off(dmux->netdevs[i]);
	}
	rtnl_unlock();
}

static int bam_dmux_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct bam_dmux *dmux;
	int ret, pc_ack_irq, i;
	unsigned int bit;
	u32 apps, modem;

	dmux = devm_kzalloc(dev, sizeof(*dmux), GFP_KERNEL);
	if (!dmux)
		return -ENOMEM;

	dmux->dev = dev;
	platform_set_drvdata(pdev, dmux);

	dmux->pc_irq = platform_get_irq_byname(pdev, "pc");
	if (dmux->pc_irq < 0)
		return dmux->pc_irq;

	pc_ack_irq = platform_get_irq_byname(pdev, "pc-ack");
	if (pc_ack_irq < 0)
		return pc_ack_irq;

	dmux->pc = devm_qcom_smem_state_get(dev, "pc", &bit);
	if (IS_ERR(dmux->pc))
		return dev_err_probe(dev, PTR_ERR(dmux->pc),
				     "Failed to get pc state\n");
	dmux->pc_mask = BIT(bit);

	dmux->pc_ack = devm_qcom_smem_state_get(dev, "pc-ack", &bit);
	if (IS_ERR(dmux->pc_ack))
		return dev_err_probe(dev, PTR_ERR(dmux->pc_ack),
				     "Failed to get pc-ack state\n");
	dmux->pc_ack_mask = BIT(bit);

	/* Passport: start from the bits BB10 left, do not assume 0 */
	ret = pp_smsm_read(&apps, &modem);
	if (ret)
		return dev_err_probe(dev, ret, "SMSM state not readable\n");
	if (apps & dmux->pc_mask) {
		dev_err(dev, "apps pc vote already set (apps %#010x): not attaching\n", apps);
		return -EBUSY;
	}
	dmux->pc_ack_state = !!(apps & dmux->pc_ack_mask);

	init_waitqueue_head(&dmux->pc_wait);
	init_completion(&dmux->pc_ack_completion);
	complete_all(&dmux->pc_ack_completion);

	spin_lock_init(&dmux->tx_lock);
	INIT_WORK(&dmux->tx_wakeup_work, bam_dmux_tx_wakeup_work);
	INIT_WORK(&dmux->register_netdev_work, bam_dmux_register_netdev_work);

	/* Passport: BB10-like use and the reset watcher */
	mutex_init(&dmux->hold_lock);
	INIT_WORK(&dmux->open_reply_work, pp_open_reply_work);
	INIT_WORK(&dmux->dead_work, pp_dead_work);
	spin_lock_init(&dmux->qmap_lock);
	INIT_WORK(&dmux->qmap_work, pp_qmap_work);
	hrtimer_setup(&dmux->watch_timer, pp_watch_fn, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	{
		size_t size = 0;
		u32 *states = qcom_smem_get(QCOM_SMEM_HOST_ANY, PP_SMEM_SMSM_SHARED_STATE, &size);

		if (IS_ERR(states) || size < 2 * sizeof(u32))
			return dev_err_probe(dev, -EINVAL, "SMSM item not usable for the watcher\n");
		dmux->smsm = states;
	}
	if (modem & PP_SMSM_RESET)
		return dev_err_probe(dev, -ENODEV, "modem RESET bit already set (%#010x): not attaching\n", modem);
	dev_info(dev, "hold_power %d, open_cmd %u, send_close %d, open_reply %u, qmap_ack %d, tx_pad %d, qos_mark %d\n",
		 hold_power, open_cmd, send_close, open_reply, qmap_ack, tx_pad, qos_mark);

	for (i = 0; i < BAM_DMUX_NUM_SKB; i++) {
		dmux->rx_skbs[i].dmux = dmux;
		dmux->tx_skbs[i].dmux = dmux;
	}

	/* Runtime PM manages our own power vote.
	 * Note that the RX path may be active even if we are runtime suspended,
	 * since it is controlled by the remote side.
	 */
	pm_runtime_set_autosuspend_delay(dev, BAM_DMUX_AUTOSUSPEND_DELAY);
	pm_runtime_use_autosuspend(dev);
	pm_runtime_enable(dev);

	ret = devm_request_threaded_irq(dev, pc_ack_irq, NULL, bam_dmux_pc_ack_irq,
					IRQF_ONESHOT, NULL, dmux);
	if (ret)
		goto err_disable_pm;

	ret = devm_request_threaded_irq(dev, dmux->pc_irq, NULL, bam_dmux_pc_irq,
					IRQF_ONESHOT, NULL, dmux);
	if (ret)
		goto err_disable_pm;

	ret = irq_get_irqchip_state(dmux->pc_irq, IRQCHIP_STATE_LINE_LEVEL,
				    &dmux->pc_state);
	if (ret)
		goto err_disable_pm;

	dev_info(dev, "probe: apps %#010x modem %#010x, modem A2 power %u, pc-ack start %u\n",
		 apps, modem, dmux->pc_state, dmux->pc_ack_state);

	/* Check if remote finished initialization before us */
	if (dmux->pc_state) {
		if (bam_dmux_power_on(dmux))
			bam_dmux_pc_ack(dmux);
		else
			bam_dmux_power_off(dmux);
	}

	/* Passport: channels BB10 had opened, if asked */
	for (i = 0; i < BAM_DMUX_NUM_CH; i++)
		if (assume_open & BIT(i))
			set_bit(i, dmux->remote_channels);
	if (assume_open)
		schedule_work(&dmux->register_netdev_work);

	pp_watch_start(dmux, "attach");
	return 0;

err_disable_pm:
	pm_runtime_disable(dev);
	pm_runtime_dont_use_autosuspend(dev);
	return ret;
}

static void bam_dmux_remove(struct platform_device *pdev)
{
	struct bam_dmux *dmux = platform_get_drvdata(pdev);
	struct device *dev = dmux->dev;
	LIST_HEAD(list);
	int i;

	/* Unregister network interfaces */
	cancel_work_sync(&dmux->register_netdev_work);
	rtnl_lock();
	for (i = 0; i < BAM_DMUX_NUM_CH; ++i)
		if (dmux->netdevs[i])
			unregister_netdevice_queue(dmux->netdevs[i], &list);
	unregister_netdevice_many(&list);
	rtnl_unlock();
	cancel_work_sync(&dmux->tx_wakeup_work);

	/* Passport: watcher and works off; the hold reference goes */
	hrtimer_cancel(&dmux->watch_timer);
	cancel_work_sync(&dmux->open_reply_work);
	cancel_work_sync(&dmux->dead_work);
	cancel_work_sync(&dmux->qmap_work);
	if (dmux->held) {
		pm_runtime_put_noidle(dev);
		dmux->held = false;
	}
	if (atomic_read(&dmux->dead)) {
		/*
		 * The A2 is down with the modem: a BAM access may stall the bus
		 * (bb2droid). No vote, no DMA terminate; the RX buffers stay mapped
		 * and allocated (a leak by design) until the next BB10 start.
		 */
		dev_warn(dev, "modem in RESET: BAM left as is, RX buffers kept\n");
		disable_irq(dmux->pc_irq);
		pm_runtime_disable(dev);
		pm_runtime_dont_use_autosuspend(dev);
		return;
	}

	/* Drop our own power vote */
	pm_runtime_disable(dev);
	pm_runtime_dont_use_autosuspend(dev);
	bam_dmux_runtime_suspend(dev);
	pm_runtime_set_suspended(dev);

	/* Try to wait for remote side to drop power vote */
	if (!wait_event_timeout(dmux->pc_wait, !dmux->rx, BAM_DMUX_REMOTE_TIMEOUT))
		dev_err(dev, "Timed out waiting for remote side to suspend\n");

	/* Make sure everything is cleaned up before we return */
	disable_irq(dmux->pc_irq);
	bam_dmux_power_off(dmux);
	bam_dmux_free_skbs(dmux->tx_skbs, DMA_TO_DEVICE);
}

static const struct dev_pm_ops bam_dmux_pm_ops = {
	SET_RUNTIME_PM_OPS(bam_dmux_runtime_suspend, bam_dmux_runtime_resume, NULL)
};

/* Matched by name only: the device is created below, never from the DT. */
static struct platform_driver bam_dmux_driver = {
	.probe = bam_dmux_probe,
	.remove = bam_dmux_remove,
	.driver = {
		.name = DRV_NAME,
		.pm = &bam_dmux_pm_ops,
	},
};

/* ---- Passport: find the node and the A2 BAM, report, create the device ---- */

static struct platform_device *pp_pdev;

/* Read only. 0 if attaching is possible. */
static int pp_report(struct device_node *np, struct device_node **dma_np_out)
{
	struct of_phandle_args args;
	struct platform_device *dma_pdev;
	struct device_node *dma_np;
	bool bound;
	u32 apps, modem;
	int ret;

	pr_info(DRV_NAME ": node %pOF, parent %pOF %s\n", np, np->parent,
		of_device_is_available(np->parent) ? "enabled" : "disabled");

	ret = pp_smsm_read(&apps, &modem);
	if (ret) {
		pr_err(DRV_NAME ": SMSM item %d not readable: %d\n",
		       PP_SMEM_SMSM_SHARED_STATE, ret);
		return ret;
	}
	pr_info(DRV_NAME ": SMSM apps %#010x (pc vote %u, pc-ack %u), modem %#010x (A2 power %u, pc-ack %u, reset %u)\n",
		apps, (apps >> 1) & 1, (apps >> 11) & 1,
		modem, (modem >> 1) & 1, (modem >> 11) & 1, (modem >> 6) & 1);

	ret = of_parse_phandle_with_args(np, "dmas", "#dma-cells", 0, &args);
	if (ret) {
		pr_err(DRV_NAME ": no dmas phandle: %d\n", ret);
		return ret;
	}
	dma_np = args.np;

	dma_pdev = of_find_device_by_node(dma_np);
	bound = dma_pdev && dma_pdev->dev.driver;
	pr_info(DRV_NAME ": A2 BAM %pOF: device %s, driver %s%s\n", dma_np,
		dma_pdev ? dev_name(&dma_pdev->dev) : "none",
		bound ? dma_pdev->dev.driver->name : "none",
		of_property_read_bool(dma_np, "qcom,powered-remotely") ? ", powered remotely" : "");
	if (dma_pdev)
		put_device(&dma_pdev->dev);

	if (!bound) {
		of_node_put(dma_np);
		pr_err(DRV_NAME ": A2 BAM DMA driver not bound: not attaching\n");
		return -ENODEV;
	}

	if (apps & BIT(1)) {
		of_node_put(dma_np);
		pr_err(DRV_NAME ": apps pc vote already set: not attaching\n");
		return -EBUSY;
	}

	*dma_np_out = dma_np;
	return 0;
}

static int __init pp_bamdmux_init(void)
{
	struct device_node *np, *dma_np = NULL;
	int ret;

	if (!qcom_smem_is_available())
		return -ENODEV;

	if (!strstr(ifname, "%d") || strlen(ifname) >= IFNAMSIZ - 1) {
		pr_err(DRV_NAME ": ifname must contain %%d and be short\n");
		return -EINVAL;
	}
	if ((open_cmd != 0 && open_cmd != BAM_DMUX_CMD_OPEN && open_cmd != BAM_DMUX_CMD_OPEN_NO_A2_PC) ||
	    (open_reply != 0 && open_reply != BAM_DMUX_CMD_OPEN && open_reply != BAM_DMUX_CMD_OPEN_NO_A2_PC)) {
		pr_err(DRV_NAME ": open_cmd and open_reply must be 0, 1 or 4\n");
		return -EINVAL;
	}
	if (assume_open & ~GENMASK(BAM_DMUX_NUM_CH - 1, 0)) {
		pr_err(DRV_NAME ": assume_open has bits above channel 7\n");
		return -EINVAL;
	}

	np = of_find_compatible_node(NULL, NULL, "qcom,bam-dmux");
	if (!np) {
		pr_err(DRV_NAME ": no qcom,bam-dmux node in the DT\n");
		return -ENODEV;
	}

	ret = pp_report(np, &dma_np);
	of_node_put(dma_np);
	if (ret || !attach) {
		if (!ret)
			pr_info(DRV_NAME ": attach=0: report only, nothing created\n");
		of_node_put(np);
		return ret;
	}

	ret = platform_driver_register(&bam_dmux_driver);
	if (ret) {
		of_node_put(np);
		return ret;
	}

	pp_pdev = platform_device_alloc(DRV_NAME, PLATFORM_DEVID_NONE);
	if (!pp_pdev) {
		of_node_put(np);
		ret = -ENOMEM;
		goto err_driver;
	}
	/* The reference on np goes to the device; it is put on release */
	device_set_node(&pp_pdev->dev, of_fwnode_handle(np));

	ret = platform_device_add(pp_pdev);
	if (ret) {
		platform_device_put(pp_pdev);
		pp_pdev = NULL;
		goto err_driver;
	}

	if (!pp_pdev->dev.driver) {
		pr_err(DRV_NAME ": probe failed, see the messages above\n");
		ret = -ENODEV;
		goto err_device;
	}

	if (power_test && hold_power) {
		/*
		 * Power the A2 and keep it, before any data call: bam_dma resets the
		 * whole BAM when its first channel opens (bam_alloc_chan), and holds
		 * it in reset when the last one closes. With the hold, that reset
		 * happens once, here, and never during a call.
		 */
		ret = pp_hold(platform_get_drvdata(pp_pdev));
		pr_info(DRV_NAME ": power test with hold: %d (%s)\n", ret,
			ret ? "modem did not power the A2 BAM" : "A2 BAM powered and held, TX ready");
	} else if (power_test) {
		ret = pm_runtime_resume_and_get(&pp_pdev->dev);
		pr_info(DRV_NAME ": power test: %d (%s)\n", ret,
			ret ? "modem did not power the A2 BAM" : "A2 BAM powered, TX ready");
		if (!ret)
			pm_runtime_put_autosuspend(&pp_pdev->dev);
	}

	return 0;

err_device:
	platform_device_unregister(pp_pdev);
	pp_pdev = NULL;
err_driver:
	platform_driver_unregister(&bam_dmux_driver);
	return ret;
}

static void __exit pp_bamdmux_exit(void)
{
	if (!pp_pdev)
		return;

	platform_device_unregister(pp_pdev);
	platform_driver_unregister(&bam_dmux_driver);
}

module_init(pp_bamdmux_init);
module_exit(pp_bamdmux_exit);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Qualcomm BAM-DMUX network driver, attached to a running modem (Passport)");
MODULE_AUTHOR("Stephan Gerhold <stephan@gerhold.net>");
