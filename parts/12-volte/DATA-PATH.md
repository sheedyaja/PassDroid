# Mobile data path: BAM-DMUX on the running modem (2026-12-12)

Work done on the Mac only. No adb, no ssh, nothing run on the phone. Nothing here is verified on the phone.

## Decision

Use **BAM-DMUX** (the A2 BAM of the modem). Do not enable the remoteproc node. Do not change the DT.

The board DT (cool51.dtb and its source) already has the full `qcom,bam-dmux` node, but as a child of the disabled
`remoteproc@fc880000`, so nothing creates its device. The new module `passport-bamdmux.ko` creates a platform device
for that existing node at insmod and binds a copy of mainline `qcom_bam_dmux.c` to it. The remoteproc node stays
disabled: no PIL, no MSS reset, no modem restart. No new dtb and no reboot are needed.

Result for the RIL: netdev `rmnet0` (BAM-DMUX channel 0, paired with QMUX port DATA5_CNTL = `/dev/smdcntl0`), raw IP,
with the msm_rmnet ioctls that `q20-ril.c` uses (`-i rmnet0 -l auto` should work unchanged).

## Findings

### Kernel (`/work/build-m3/.config`, 7.3.8-passport-m3-ge82b94abbad0)

| Option | Value | Meaning |
|---|---|---|
| QCOM_BAM_DMUX | not set | Built here as an external module |
| WWAN | not set | Not needed: qcom_bam_dmux.c uses no WWAN core symbol (alloc_netdev only) |
| QCOM_BAM_DMA | y | A2 BAM DMA engine (`bam-dma-engine` driver) |
| QCOM_SMSM | y | SMSM state bits and modem SMSM interrupts |
| QCOM_SMEM_STATE | y | `qcom,smem-states` API |
| RMNET | not set | Not needed: the port is raw IP, not QMAP |
| OF_OVERLAY, OF_DYNAMIC | not set | No runtime DT overlay is possible. This is why the module binds to the existing node |
| QCOM_Q6V5_MSS | not set | The modem cannot be restarted by mistake |

### DT (cool51.dts, decompiled from the dtb in use)

- `dma-controller@fc834000` (A2 BAM, `qcom,bam-v1.4.0`, GIC SPI 29, `qcom,powered-remotely`, num-channels 6,
  num-ees 1) is **enabled**. So `bam_dma` probes at boot. With `powered-remotely` its probe reads no register: it takes
  num-channels and num-ees from the DT. It touches the BAM only when the first channel is requested (`bam_reset`), and
  bam-dmux requests a channel only after the modem says the A2 is powered.
- `remoteproc@fc880000 / bam-dmux`: interrupts `pc` = modem SMSM bit 1, `pc-ack` = modem SMSM bit 11 (edge both);
  smem-states `pc` = apps SMSM bit 1, `pc-ack` = apps SMSM bit 11; dmas tx = A2 pipe 4, rx = pipe 5.
- `smsm`: apps entry 0 (state), modem entry 1 (interrupt controller, GIC SPI 26, kick to the modem = APCS IPC bit 13).

### Live state (`qmux/boot28/snap31.txt`, boot 31, after Linux's own SMSM probe)

- SMSM apps `0x08000009`: pc vote (bit 1) = 0, pc-ack (bit 11) = 0. BB10 withdrew its A2 vote before the hand-off.
- SMSM modem `0x08008009`: A2 power (bit 1) = 0, pc-ack (bit 11) = 0, no RESET (bit 6). A2 is powered down; the
  handshake is at a clean start point.
- SMSM interrupt masks (item 333), word 1 = the modem's subscription to the apps entry = `0x01804842`: it contains
  bit 1 and bit 11. So the modem listens to the apps vote and ack bits and gets a kick when they change.
  Linux's SMSM probe wrote 0 to the apps subscription to the modem entry (word 5); requesting the two bam-dmux
  interrupts sets bits 1 and 11 there again.
- SMD channel table: the only data-type channels are DATA1-4, DATA11 (stream) and DATA40. The modem has them in
  OPENING and BB10 never opened them. There is no DATA5..DATA14 data channel (only their _CNTL halves), so the
  modem offers no rmnet-over-SMD. BB10's IP data went over BAM-DMUX.

### Mainline `qcom_bam_dmux.c` handshake

- Apps power vote: apps sets its `pc` bit; the modem powers the A2 and toggles its `pc-ack` bit.
- Modem power state: the modem sets/clears its `pc` bit; apps (re)initialises the BAM (first channel request resets
  the BAM, then 32 RX buffers of 2 KiB are queued) and toggles its own `pc-ack` bit. On power down apps terminates the
  DMA, releases the channels (BAM software reset) and acks.
- Votes: runtime PM. The first TX resumes (vote, wait up to 2 s for the ack, 2 s for power); 1 s idle drops the vote.
- Netdevs appear only when the modem sends OPEN for a channel. The modem sends OPEN after its own boot; BB10 already
  received them, so the modem may never send them again in this session. Hence `assume_open`.
- Only raw IP (or QMAP) frames. `q20-ril.c` notes that BB10 left DATA5 as raw IP **with the QoS header** (6-byte QMI
  QoS header on uplink packets, as msm_rmnet_bam sent it). Mainline has no QoS header; the Passport copy adds it.

## The module (`~/passport-root/bamdmux/`, copy of the sources in `parts/12-volte/bamdmux/`)

| File | |
|---|---|
| `passport-bamdmux.c` | mainline qcom_bam_dmux.c (GPL-2.0-only, Stephan Gerhold) + Passport changes, one module |
| `qcom_bam_dmux.c.orig` | the 7.3.8 original, for the diff (only in `~/passport-root/bamdmux/`) |
| `Kbuild`, `build.sh` | out-of-tree build against `/work/build-m3` (read only), LLVM, W=1; fails on any warning |
| `passport-bamdmux.ko` | built 2026-12-12, cksum `59643635 391036`, sha256 `32af948a...bf08` (see `SHA256SUMS`) |

Changes from mainline:

1. Matched by name, created by the module from the `qcom,bam-dmux` node (`device_set_node`). Before that it checks
   and prints: the node and its parent state, SMSM apps/modem words and bits, the A2 BAM DMA device and whether
   `bam-dma-engine` is bound. It refuses to attach if the DMA driver is not bound or the apps pc vote bit is set.
2. `attach=0` (default): report only. Nothing is created, nothing is written.
3. The apps pc-ack start value is read from SMEM (mainline assumes 0).
4. Runtime resume timeouts return `-EAGAIN` (mainline `-ETIMEDOUT`). Runtime PM stores any other error and then
   refuses every later resume; with `-EAGAIN` a missed modem ack can be retried without an rmmod.
5. `assume_open=MASK`: register netdevs for these channels at probe (BB10 already opened them).
6. `power_test=1`: one vote after probe; prints whether the modem acked and powered the A2.
7. Netdev name `ifname` (default `rmnet%d`; channel 0 registers first, so it gets rmnet0 if no other rmnet exists).
8. msm_rmnet ioctls: SET_LLP_IP (0x89F2) ok, SET_LLP_ETHERNET refused, QoS on/off (0x89F4/0x89F5),
   GET_LLP/GET_QOS/GET_OPMODE, OPEN/CLOSE no-ops. QoS on: each uplink packet gets `{version 1, flags 0, flow_id
   skb->mark}` before the payload. Downlink has no QoS header (as in msm_rmnet_bam).
9. More log lines at info level: modem A2 power changes, modem OPEN/CLOSE, channel -> netdev name.

Verified on the Mac: builds with W=1 and no warnings or errors; modpost resolves every import against the kernel's
Module.symvers (no `undefined!`); vermagic `7.3.8-passport-m3-ge82b94abbad0 SMP preempt mod_unload modversions
ARMv7 p2v8`, the same as passport-qmux.ko. No host test exists for the handshake.

## What is written, and when

| When | Written |
|---|---|
| insmod with `attach=0` | Nothing (reads SMEM item 85, the DT, the device list) |
| insmod with `attach=1` | SMEM item 333: apps subscription to modem bits 1 and 11 (two bits). If the modem's A2 power bit is already 1: A2 BAM reset and init, 32 RX descriptors, apps pc-ack toggle + kick |
| first TX (`power_test=1`, `ip link set rmnet0 up`, or any packet) | Apps SMSM bit 1 = 1 + kick (APCS IPC bit 13). After the modem's power-up: A2 BAM reset and init, RX queue, apps bit 11 toggle + kick. Then the DMUX OPEN command for the channel (to the modem through the A2) |
| 1 s idle | Apps bit 1 = 0 + kick; on the modem's power-down: DMA stop, BAM software reset, ack toggle |
| rmmod | Netdevs removed, vote 0, waits up to 2 s for the modem to power the A2 down, then frees everything |

Never written: modem EFS/NV, eMMC, SMD channels, smp2p, PIL/MSS registers, GCC clocks, the modem's SMSM entry.
Nothing written is persistent: the modem forgets it at its next start.

## Risks

- The modem may not answer the vote (no ack in 2 s). Then the vote is withdrawn; no harm seen in the code. Data does
  not work, and the reason must be found (for example BB10 left the modem's A2 side in a state the modem does not
  leave by itself).
- The modem may treat the A2 power-up or a repeated DMUX OPEN from a new apps side as an error and go to error fatal.
  With no SSR on Linux, the modem then stays down until the next BB10 start (the user restarts; we never do). Signs:
  SMSM modem bit 6 (RESET), an SFR string in item 421 that changes, QMI on /dev/smdcntl0 stops answering.
- `assume_open` rests on an inference (BB10 received the OPENs). If the modem has channel 0 closed, uplink data on it
  is dropped by the modem; nothing worse is expected.
- QMUX port to DMUX channel mapping (DATA5_CNTL = channel 0) is the downstream convention, not measured on BB10.
- Data format: `q20-ril -l auto` reads it with WDA get (0x21, already allowed in passport-qmux). If WDA reports 802.3
  (link protocol 1), rmnet0 cannot carry it and the RIL refuses the call. Then a WDA set data format (0x20, raw IP)
  would be needed: a QMUX write that passport-qmux does not allow today (request below).
- Power and heat: the A2 is powered only while there is traffic (1 s autosuspend), as on mainline msm8916.
- `passport-modemlink.ko` must stay unloaded (unchanged rule from qmux/README.md). passport-qmux and this module do
  not share anything: one uses SMD channels, the other SMSM bits 1/11 and the A2 BAM.

## On-phone steps (as root, after a fresh hand-off; boot with cool51.dtb or later, modem clocks protected)

Copy `passport-bamdmux.ko` to `/data/local/tmp/bamdmux/`. Keep `passport-qmux.ko`, `smdsnap`, `qmuxq` from
`qmux/` at hand. Do not load `passport-modemlink.ko`.

### Read-only

1. State before anything:
   ```sh
   cd /data/local/tmp/qmux; ./smdsnap | tail -14 > /data/local/tmp/bamdmux/smsm-0.txt; cat /data/local/tmp/bamdmux/smsm-0.txt
   ls -l /sys/bus/platform/drivers/bam-dma-engine/ ; grep -i -E 'bam|smsm| 26:| 29:' /proc/interrupts
   lsmod | grep -E 'passport|bam'
   ```
   Expect: `fc834000.dma-controller` linked under bam-dma-engine; SMSM apps bit 1 = 0. Stop if the apps bit 1 is 1
   or modem bit 6 (RESET) is 1.
2. Module report (`attach=0`, writes nothing):
   ```sh
   cd /data/local/tmp/bamdmux; insmod passport-bamdmux.ko; dmesg | grep passport-bam-dmux; rmmod passport_bamdmux
   ```
   Expect lines: node `/soc/remoteproc@fc880000/bam-dmux` parent disabled; SMSM bits; `A2 BAM ...: device
   fc834000.dma-controller, driver bam-dma-engine, powered remotely`; `attach=0: report only`.

### Writes (each needs the user's yes)

3. **[yes needed] Attach and one power vote.** Loads passport-qmux first if the RIL test follows (as in qmux/README).
   ```sh
   insmod passport-bamdmux.ko attach=1 power_test=1
   dmesg | grep -E 'passport-bam-dmux|bam-dma'; ip link | grep -A1 rmnet
   cd /data/local/tmp/qmux; ./smdsnap | tail -14
   ```
   - `power test: 0` and `modem A2 power: 1`: the handshake works. Watch for `modem opened channel N` (then
     rmnetN exist without `assume_open`).
   - `modem did not ack the power vote` / `power test: -11`: the modem ignores the vote. Stop, `rmmod`, keep dmesg
     and the snapshot.
   - Anything with `Invalid magic`, DMA errors, or SMSM modem bit 6 set: `rmmod`, stop, keep the logs.
   About 2 s later `modem A2 power: 0` should follow (the vote was dropped).
4. **[yes needed] If no rmnet0 appeared:** `rmmod passport_bamdmux; insmod passport-bamdmux.ko attach=1 assume_open=1`
   -> `channel 0: rmnet0`.
5. **[yes needed] Interface up** (sends the DMUX OPEN for channel 0): `ip link set rmnet0 up; dmesg | tail`.
   Then `ip link set rmnet0 down`.
6. **[yes needed] Data call** through the RIL (coordinating session): passport-qmux with `allow_wds=1`,
   `q20-ril -i rmnet0 -l auto`; or by hand: WDS start network on /dev/smdcntl0, address from WDS 0x2D on rmnet0,
   `ping -I rmnet0 <DNS server from the call>`. Check `/proc/net/dev` counters for rmnet0 in both directions.
7. Undo: `rmmod passport_bamdmux` (the RIL must have brought rmnet0 down, or rmmod waits for the netdev). Nothing
   persists; a fresh hand-off starts from BB10's state again.

## Fallback (not needed now)

If binding to the node under the disabled parent fails for an unforeseen reason (for example a fw_devlink rule), the
same driver can bind to a root-level copy of the node in a new dtb (needs a new dtb and a boot, staged by the
coordinating session):

```dts
/ {
	bam-dmux {
		compatible = "qcom,bam-dmux";
		interrupt-parent = <&modem_smsm>;
		interrupts = <1 IRQ_TYPE_EDGE_BOTH>, <11 IRQ_TYPE_EDGE_BOTH>;
		interrupt-names = "pc", "pc-ack";
		qcom,smem-states = <&apps_smsm 1>, <&apps_smsm 11>;
		qcom,smem-state-names = "pc", "pc-ack";
		dmas = <&bam_dmux_dma 4>, <&bam_dmux_dma 5>;
		dma-names = "tx", "rx";
	};
};
```
The module finds the first `qcom,bam-dmux` node; with two nodes, delete the one under remoteproc in that dtb.

## Routes not taken

- Enable `remoteproc@fc880000` (mss-pil): resets and reloads the modem. Forbidden.
- rmnet over SMD data channels: the modem offers no DATA5..14 data channels; DATA1-4/11/40 are AT/tty-type ports
  BB10 never opened.
- Runtime DT overlay: OF_OVERLAY and OF_DYNAMIC are off in the kernel.
- QMAP + rmnet driver: not needed while the port is raw IP.

## Requests

- Coordinating session (RIL): use `-i rmnet0 -l auto`. If WDA get reports 802.3, a WDA set data format (0x20, TLV
  0x11 = 2 raw IP, TLV 0x10 = QoS as wanted) must pass passport-qmux's allow-list; it is not persistent in the modem.
- ueventd/sepolicy: the RIL needs CAP_NET_ADMIN for SIOCDEVPRIVATE ioctls (it already needs it for SIOCSIFADDR).

## Result: read-only steps 1-2 (boot 48, 2026-12-14 09:05, Android, SIM LOADED, LTE 510-10)

- passport-bamdmux.ko matched SHA256SUMS. `bam-dma-engine` has fc834000.dma-controller bound. passport_qmux loaded (RIL).
- Report (attach=0): node `/soc/remoteproc@fc880000/bam-dmux`, parent disabled; SMSM apps 0x08000009 (pc vote 0,
  pc-ack 0), modem 0x08008009 (A2 power 0, pc-ack 0, reset 0); A2 BAM device fc834000.dma-controller, driver
  bam-dma-engine, powered remotely; "attach=0: report only, nothing created". No error. Module unloaded (rmmod
  is needed: init returns 0 in report mode).
- All stop conditions are clear (apps bit 1 = 0, modem reset bit 6 = 0). Step 3 (attach + one power vote) is next;
  it needs the user's yes.

## Result: step 3, attach + one power vote (boot 51, 2026-12-14 11:13, user yes; SIM LOADED, LTE)

- Before: SMSM apps 0x08000009, modem 0x08008009 (A2 power 0, reset 0); A2 BAM fc834000 bound to bam-dma-engine.
- `insmod passport-bamdmux.ko attach=1 power_test=1` at 301.39 s: rc 0. `modem A2 power: 1` at 301.41 s (about 8 ms after
  the vote), `power test: 0 (A2 BAM powered, TX ready)`, `modem A2 power: 0` at 302.66 s (vote dropped after idle).
- No `modem opened channel N`, so no rmnet interface. Step 4 (`assume_open=1`) is the next case.
- No `Invalid magic`, no DMA error. After 10 s: modem reset bit 0, SFR string unchanged, voice and data registration
  IN_SERVICE, LTE.
- `rmmod passport_bamdmux` at about 322 s: rc 0; one more A2 power 1 -> 0 pair at 322.22 s (at unload). SMSM after unload is
  the same as before (apps 0x08000009, modem 0x08008009).
- Result: the A2 power handshake works on the modem that BB10 handed over. Steps 4-7 each need the user's yes.

## Result: step 4, attach with assume_open (boot 51, 2026-12-14, user yes)

- `insmod passport-bamdmux.ko attach=1 assume_open=1` at 382.64 s: rc 0, `channel 0: rmnet0`. rmnet0 exists, state
  DOWN (qdisc noop): no DMUX OPEN and no traffic sent. Nothing in Android brought it up in 10 s.
- Modem after 10 s: reset bit 0, SFR string unchanged, voice and data IN_SERVICE, LTE. No `Invalid magic`, no DMA error.
- `rmmod` at about 403 s: rc 0, rmnet0 removed. The unload again gives one A2 power 1 -> 0 pair (403.57 / 403.62 s),
  as in step 3: the module's teardown, not the modem. SMSM after unload is the same as before.
- Next: step 5 (`ip link set rmnet0 up`: sends the DMUX OPEN for channel 0). It needs the user's yes.

## Result: step 5, rmnet0 up (boot 51, 2026-12-14, user yes)

- Load `attach=1 assume_open=1` at 743.9 s: `channel 0: rmnet0`. IPv6 turned off on rmnet0 first
  (`/proc/sys/net/ipv6/conf/rmnet0/disable_ipv6` = 1), so the only message is the DMUX OPEN, with no IPv6 solicitations.
- `ip link set rmnet0 up` at about 745.1 s: rc 0, state UP/LOWER_UP. `modem A2 power: 1` at 745.11 s (the OPEN went out),
  `modem A2 power: 0` at 747.12 s (idle). No `Invalid magic`, no DMA error, no RX. Counters 0/0 (no IP traffic, as wanted).
- Modem after 10 s: reset bit 0, SFR string unchanged, voice and data IN_SERVICE, LTE.
- `ip link set rmnet0 down` at about 766 s: A2 power 1 -> 0 (766.12 / 767.30 s, the CLOSE). `rmmod` rc 0 with the usual
  teardown pair (769.24 / 769.30 s). SMSM unchanged.
- The modem accepts OPEN and CLOSE on channel 0 from the new apps side. Whether it maps a data call to channel 0 is
  step 6 (data call through the RIL, needs passport-qmux `allow_wds=1`). It needs the user's yes.

## Result: step 6, data call (boot 51, 2026-12-14 11:20-11:30, user yes): modem went to reset

Set-up: data held, rild stopped, passport-qmux reloaded with `allow_mode=1 allow_wds=1`, passport-bamdmux
`attach=1 assume_open=1`, IPv6 off on rmnet0, rild args `-l auto`, data `on`.

Android-side blockers found and passed (runtime only, nothing in the image yet):
- No APN for operator 51010 (`createAllApnList: No APN found`): the image has no apns-conf.xml. One APN added by hand
  through content://telephony/carriers (name Telkomsel, apn `internet`, type default,supl, IPv4) and set preferred.
- Mobile data was off in settings (`mobile_data=0`): `svc data enable` for the test, off again after.
- After the rild restart the always-on cellular request reached TelephonyNetworkFactory 1 s before PhoneSwitcher made
  the SIM the data SIM (`shouldApply false`) and was never checked again. Turning `mobile_data_always_on` 0 -> 1
  re-filed it. The phone process was also restarted once (not the framework).

The call:
- 1331.04 s: q20-ril `setup_data_call: started a call` (WDS start network), `iface rmnet0 up, llp ip, qos on, ipv4 set
  /30`. WDA reported raw IP with the QoS header. Module: `QoS header on`, `modem A2 power: 1` (the OPEN, command 1).
- 1331.058 / .061 / .066 s: three downlink frames from the modem with DMUX command 5 on channel 0:
  `Unsupported command 5 on channel 0`. Neither mainline bam_dmux.c nor bb2droid knows command 5
  (0 DATA, 1 OPEN, 2 CLOSE, 4 OPEN_NO_A2_PC).
- About 1343 s (12 s later): every QMI request times out (rc -110). 1342.57 s: `Failed to resume: -11` (the A2 power
  vote after the 1 s idle power-down got no ack).
- After: modem SMSM 0x0800884b (0x40 RESET set), apps 0x08000809; SFR item 421 changed from "SFR Init: wdog or kernel
  error suspected." to "    :Excep  :0:". The modem stays down until the next BB10 start. rmnet0 counters 0/0.
- Undo: data hold, mobile data off, rmnet0 down. The module stays loaded (an unload would wait for an A2 ack that cannot
  come). Logs (local only, chmod 600): ~/passport-root/bamdmux/step6/ (dmesg, radio logcat, smdsnap).

Analysis (not proven):
- BB10 does not run the DMUX as mainline does. bb2droid (BlackBerry Classic, same design) found that BB10 sets the A2
  vote once and never drops it (no A2 power collapse), sends OPEN only as command 4 (OPEN_NO_A2_PC) and never CLOSE.
  Our module follows mainline: vote on and off with a 1 s idle timer, OPEN as command 1, CLOSE on down. Steps 3-5
  sent CLOSE twice and power-collapsed the A2 five times on a modem that never sees that from BB10.
- bb2droid's first data attempt also ended in a modem reset (within 181 ms of the first up, SMSM 0x40). They then
  stopped sending OPEN on up (the modem holds channel 0 open from BB10) and padded uplink frames.
- Command 5 arrived 15-25 ms after our OPEN (command 1). It may be the modem's answer to an OPEN type it does not expect
  from the apps side, or a request we must answer.

Next (each needs a fresh BB10 start, and a module change):
1. Hold the A2 vote from attach until unload (no idle power collapse), as BB10 does.
2. Send no OPEN and no CLOSE by default; OPEN only as command 4, only in reply to the modem's OPEN.
3. Log the full 8-byte header and the first bytes of every unknown command (command 5).
4. A 1 ms SMSM watcher for 10 s after attach and after up (from bb2droid 0123), and stop at once on 0x40.
5. Image: add an APN list (apns-conf.xml) and keep `ro.vendor.q20.ril.data_default hold` until the path is proven.

## Module change after step 6: BB10-like DMUX use (2026-12-14, built, not run)

`passport-bamdmux.ko` (cksum 841128678 411804, W=1 clean). New parameters and defaults:

| Parameter | Default | Effect |
|---|---|---|
| `hold_power` | 1 | The first power-up (first `up`, or the OPEN reply) keeps its runtime PM reference until unload: no A2 power collapse |
| `open_cmd` | 0 | `up` sends no OPEN (1 or 4 to send that command) |
| `send_close` | 0 | `down` sends no CLOSE |
| `open_reply` | 4 | An OPEN (1 or 4) from the modem is answered with this command on that channel, also on an `assume_open` channel |

Also: a modem OPEN as command 4 is accepted; an unknown command (5) is logged with signal, pad, len and the first
40 bytes; every command sent is logged; a 1 ms hrtimer reads the modem SMSM word for 10 s after attach and after each
`up`, logs each change, and on RESET (0x40) stops the queues, turns the carrier off and blocks every later vote, TX
and BAM access. Probe refuses to attach when RESET is already set. After a RESET, do not rmmod: restart into BB10.

Next run (step 6b, needs a fresh BB10 start because the modem is down until then):
1. Fresh hand-off, Android up and stable. Stop checks as in step 1 (apps bit 1 = 0, modem bit 6 = 0).
2. `setprop vendor.q20.ril.data hold; stop vendor.ril-daemon; rmmod passport_qmux;
   insmod /vendor/lib/modules/passport-qmux.ko allow_mode=1 allow_wds=1; chown radio:radio /dev/smdcntl0; chmod 0660 /dev/smdcntl0`
3. `insmod passport-bamdmux.ko attach=1 assume_open=1`; `echo 1 > /proc/sys/net/ipv6/conf/rmnet0/disable_ipv6`
4. APN (content insert, as in step 6) and preferapn; `svc data enable`; `setprop vendor.rild.libargs "-d /dev/smdcntl0 -i rmnet0 -l auto"`;
   `setprop vendor.q20.ril.data on; start vendor.ril-daemon`; then `mobile_data_always_on` 0 -> 1.
5. Watch: `send command`, `modem OPEN`, `unknown command` lines, SMSM changes, rmnet0 counters, `ping -I rmnet0 -c 3` to the
   call's DNS server. Stop on RESET (the module stops the path itself).

## Result: step 6b run 1 (boot 52, 2026-12-14 12:09): modem reset 200 ms after A2 power-up, nothing sent by us

Module cksum 841128678 (hold_power=1, open_cmd=0, send_close=0, open_reply=4), script `bamdmux/step6b.sh`.
- Before: apps 0x08000009, modem 0x08008009. While rild was stopped (1165-1173 s) the modem toggled its bit 12
  (0x1000) every 1.28 s, 8 times; meaning unknown.
- 1181.187 s: RIL up on rmnet0 (`ipv4 set /27`); our hold vote; `modem A2 power: 1`. The A2 power-up opens the RX DMA
  channel, and bam_dma.c (`bam_alloc_chan`, line 585) does a whole-BAM software reset on the first channel of a
  powered-remotely BAM.
- 1181.223 s: modem pc-ack (bit 11) and the first command 5 frame: `fc 33 01 05 00 00 14 00` = magic, signal 0x01,
  command 5, pad 0, channel 0, len 20; payload `80 00 00 10 02 00 00 00 a6 32 60 99 00 01 00 00 00 00 00 00`.
- 1181.425 s: modem RESET (0x0800884b), SFR "    :Excep  :0:". The watcher stopped the path at once. TX packets 0:
  no OPEN, no CLOSE and no uplink data went out. So the reset is not caused by our OPEN/CLOSE or by uplink frames.
- Logs local: ~/passport-root/bamdmux/step6b-run1/.

Suspects: (1) the BAM reset at A2 power-up while a call is active (BB10 never resets the BAM, per bb2droid);
(2) command 5 needs an answer within about 200 ms. Run 2 tests (1): `power_test=1` with `hold_power=1` now powers and
holds the A2 at insmod, before the call (module cksum 2284939562). The BAM reset then happens once, with no call
active (as in step 3, which the modem survived), and never during the call. The script stops if the modem resets
during the hold.

## Result: step 6b run 2 (2026-12-14 19:31, Android up 5.5 h after a fresh BB10 start): modem reset 85 ms after command 5

Module cksum 2284939562 (`power_test=1` + `hold_power=1`: A2 powered and held at insmod, before the call).
- Hold: at insmod the A2 came up and was held (apps 0x0800080b, modem 0x0800880b). No reset during 30 s of hold.
  So the bam_dma whole-BAM reset at A2 power-up is not the cause (it happened here, with no call, and the modem lived).
- During the hold the modem toggled its bit 12 (0x1000) every 1.28 s, as in run 1 before `up`.
- 19985.383 s (WDS start network): command 5 on channel 0, four times at 19985.383 / .391 / .399 / .407 s (8 ms apart).
  Same header as before (`fc 33 01 05 00 00 14 00`, signal 0x01, len 20). Payload:
  `80 00 00 10  02 00 00 00  XX XX XX XX  00 01 00 00  00 00 00 00`; the third word rises in each frame
  (0x9c9d9ed0, 0x9c9ffad1, 0x9ca254b5, 0x9ca4aeac): a counter or time stamp.
- 19985.468 s: modem RESET (0x0800884b), SFR "    :Excep  :0:", 85 ms after the first command 5. TX 0: nothing sent
  by us.
- Logs local: ~/passport-root/bamdmux/step6b-run2/.

Conclusion: at the start of a data call the modem sends command 5 and waits for an answer; four tries 8 ms apart,
then it fails. Neither mainline bam_dmux.c nor bb2droid knows command 5. BB10's own DMUX driver must answer it. Next:
find BB10's DMUX driver (QNX) and read how it handles command 5 (read only, on the Mac). No further data call until
the answer is known.

## Command 5 is a QMAP command that needs an ACK (read from BB10's own libraries, 2026-12-14)

Read only, on the Mac, from BB10 10.3.3 libraries copied off the phone (kept local, not in git):
`/base/lib/libsmd_bam_asic_BF.so`, `/radio/lib/libdevnp-msm-link_v3_bf.so`, `/radio/lib/libdevnp-msm_v3.so`.

- `libsmd_bam_asic_BF.so`, RX callback (0x14f62): commands 0 and 5 take the same path. The frame is queued on the
  channel, not dropped. `smd_bam_stream_read_ext` gives the reader the command and the signal byte;
  `smd_bam_stream_write_ext` accepts only command 0 or 5 ("in-band parameters").
- `libdevnp-msm-link_v3_bf.so`: `link_smd_bam_read` maps command 0 to packet type 0 (data) and command 5 to packet
  type 1 (command). `link_smd_bam_write` sends packet type 1 as command 5 with signal 0.
- `libdevnp-msm_v3.so`, `msm_qmap_receive_data`: for packet type 1, byte 4 = 1 is "QMAP suspend", 2 is
  "QMAP resume" (qos id = bytes 16-19, big endian; seq num = bytes 14-15). It then sets byte 5 to
  `(b & 0xfc) | 1` (ACK) and queues the **same buffer** for transmit.

This is the QMAP (RmNet MAP) flow-control command, the same as mainline `rmnet_map_command.c`
(`rmnet_map_send_ack`). Our frames: `80 00 00 10 | 02 00 00 00 | <transaction id> | 00 01 00 00 | 00 00 00 00`
= command bit, length 16, FLOW_ENABLE, REQUEST, qos id 0. The modem retries 4 times 8 ms apart, then resets.

Module change (cksum 339965257, W=1 clean): new param `qmap_ack` (default on). On command 5 with a valid QMAP
request, the RX callback copies the bytes into an 8-slot queue with byte 5 set to ACK; a high-priority work item
sends them back as command 5, signal 0, same channel and length. Flow state (suspend/resume) is only logged for
now. Next: step 6b run 3 with this module.

## Result: step 6b run 3 (boot 55, 2026-12-14 21:31): ACK accepted, modem still resets 135 ms later

Module cksum 339965257 (`qmap_ack` on, A2 held at insmod).
- 352.859 s: one command 5 (QMAP flow enable, qos id 0). 352.863 s: our ACK sent (4 ms). The modem sent **no** retries,
  so it took the ACK (run 2: four tries 8 ms apart).
- 352.863 s: rmnet0 up (QoS header on). 352.995 s: modem RESET (0x0800884b), SFR "    :Excep  :0:", 135 ms later.
- The driver did not count TX packets, so it is not known if uplink frames went out. Android sends packets at once.
- After the RESET the phone restarted by itself into BB10 (Linux kept running for some minutes first).

BB10 uplink framing (libdevnp-msm_v3.so `msm_qos_prepend_header`, libsmd_bam `smd_bam_stream_write_ext`):
6-byte QoS header (1, 0, flow id LE) + IP packet, DMUX header with **pad 0** and len = exact size. Our driver (from
mainline) pads every frame by 1-4 bytes and sets the pad field. bb2droid's final code also sends pad 0
("BB10 sends no padding"), and their first data try also reset the modem about 180 ms after up.

Module change (cksum 1809250087, W=1 clean): param `tx_pad` (default off: pad 0, as BB10); TX packets and bytes
counted; the first 3 uplink frames logged (length and first 16 bytes). Next: step 6b run 4.

## Result: step 6b run 4 (boot 56, 2026-12-14 21:43): the first uplink frame resets the modem in 9 ms

Module cksum 1809250087 (`qmap_ack` on, `tx_pad` off).
- 267.832 s: QMAP flow enable (qos id 0); 267.836 s: ACK sent; no retries.
- 267.975 s: first uplink frame, 78 bytes: `fc 33 00 00 00 00 46 00 | 01 00 65 00 0f 00 | 45 00 ...`
  (DMUX pad 0 len 70; QoS header version 1, flow id 0x000f0065; IPv4).
- 267.984 s: modem RESET, 9 ms after that frame. SFR "    :Excep  :0:".

The flow id is `skb->mark`, as msm_rmnet does. On Android the mark is netd's fwmark (netId 101 plus permission
bits), not a modem QoS flow. The modem enabled only flow 0 (the QMAP command's qos id). BB10 passes the QoS flow id to
`msm_qos_prepend_header` (0 for the default bearer, `msm_qos_set_default_flow_bearer_id`).

Module change (cksum 3020438266, W=1 clean): param `qos_mark` (default off): the QoS header carries flow id 0.
Next: step 6b run 5.

## Result: step 6b run 5 (boot 57, 2026-12-14 21:56): the modem survives a data call

Module cksum 3020438266 (`qmap_ack` on, `tx_pad` off, `qos_mark` off: QoS flow id 0).
- No modem RESET. SFR unchanged ("SFR Init: ..."), modem word normal (bit 12 toggling as before).
- QMAP flow enable / disable / enable, all three ACKed within 5 ms; RIL had no QMI timeouts.
- Uplink frames now `fc 33 00 00 00 00 <len> 00 | 01 00 00 00 00 00 | 45 ...`; 93 frames (26 KB) sent.
- RX counter 0 and `ping -I rmnet0` got no reply. The driver did not count RX, and it passed any frame that does not
  start with an IP nibble up as ETH_P_MAP (the stack drops it). bb2droid strips a 6-byte QoS header from downlink.

Module change (cksum 671309704, W=1 clean): RX counted; first 3 downlink frames logged; a leading QoS header
(version 1, IP nibble after 6 bytes) is removed. Not unloaded on the phone (freeing the last DMA channel resets the
BAM); next test after a restart.

## Result: step 6b run 6 (boot 58, 2026-12-14 22:17): uplink goes out, no downlink at all

Module cksum 671309704 (RX counted, downlink QoS header strip).
- Modem healthy all through (no RESET, SFR unchanged). 67 uplink frames (26 KB), QoS flow id 0.
- RX 0 frames on any channel: no downlink, no dropped or unknown frames. Ping 8.8.8.8: no reply.
- QMAP order: flow enable (467.421), first uplink frame (467.531), flow disable (467.534, 467.543), enable (467.661).
  The modem takes our frames and flow-controls them, but sends nothing back.
- RIL: QoS on comes from the modem's own WDA data format (auto mode), so the uplink header is as the modem expects.

Open question: the QMI data call is up, but the modem does not route it to this A2 port. Next (Mac only): read what
BB10's radio stack sends at data-call setup that our RIL does not (for example a WDS data-port bind or a WDA format
set), from the BB10 radio binaries. No phone time needed for that.

## Run 7 (boot 69, 2026-12-15): DMUX OPEN (cmd 4) opens the downlink

Candidate 1 of DOWNLINK-CANDIDATES.md: the same step 6b with `open_cmd=4` (script `bamdmux/step6b-open4.sh`).
The driver sent DMUX command 4 on channel 0 right after the first QMAP flow enable; 260 ms later the first
**downlink frames arrived**: raw IPv4 (no QoS header), all from the carrier's DNS server (UDP replies and a
40-byte TCP segment). rmnet0 RX went from 0 to 22-25 packets; the modem stayed up (no RESET, SFR unchanged).
Still failing: ping to public addresses (0/3) and Android's validation probes (cellular network not VALIDATED);
RX does not move during them. So DNS to the carrier works, traffic beyond it does not yet.
Next: read-only WDA 0x0021 / 0x002C dump (candidate 2: QoS header format 6 vs 8 bytes, aggregation), then
WDS 0x004D IPv4 family preference before the call (candidate 3).

## Run 8 (boot 70, 2026-12-15): IPv4 family preference; HTTP works, HTTPS does not

- RIL change (q20-ril.c): logs every TLV of WDA get data format; with `vendor.q20.ril.ipfam=1` sends WDS 0x004D
  (IPv4) before WDS 0x0020, as BB10's libdsapi does. For the test the new library is bind-mounted over
  /vendor/lib/libq20-ril.so (a library path in /data is refused by the vendor linker namespace: rild exits 1).
- WDA data format on DATA5: TLV 0x10 QoS header 01, 0x11 link protocol 2 (raw IP), 0x12..0x16 all 0 (no UL/DL
  aggregation), no 0x19. Our framing (raw IP, 6-byte QoS header uplink) matches; candidate 2 ruled out.
- WDS 0x004D answered with no error. With it the cellular network went from not validated to
  PARTIAL_CONNECTIVITY: Android's DNS probe OK (25-115 ms), HTTP probe OK (204 in ~100 ms), HTTPS probe and the
  HTTP fallback time out. rmnet0 MTU 1400 does not change that. The carrier's DNS server does not answer ping.
- Next (run 9): driver parameter `log_frames` (writable) logs every frame and its size, to see whether the
  HTTPS exchange stops in the uplink or the downlink.

## Run 9 (boot 71, 2026-12-15): the data path works; the carrier holds the traffic

- `log_frames=100000` and a 60 s tcpdump on rmnet0 (headers only, kept local) while curl ran over rmnet0.
- DNS and `http://connectivitycheck.gstatic.com/generate_204` work end to end (SYN, SYN-ACK, GET, 204, FIN both
  ways). The uplink and downlink framing, QoS header and DMUX open (cmd 4) are therefore correct.
- Every other TCP connection (HTTPS to two unrelated servers, HTTP to another Google host) gets a SYN-ACK, then no
  ACK for any data, small or large (207, 249 and 517 bytes). The SYN-ACKs of unrelated servers carry the same
  options (443: win 22400, mss 1400, wscale 5; 80: win 65535, mss 1400, wscale 8): a carrier proxy answers them.
- MTU 500 and 1400 change nothing. APN in use: the carrier's standard "internet" APN.
- Conclusion: the remaining block is on the carrier side (no active data package or quota on the SIM: only
  whitelisted check addresses pass). Confirmed 2026-12-15: the SIM has no data package now. Retest with a package: open_cmd=4, vendor.q20.ril.ipfam=1, then make both the defaults.

## Boot 73 (2026-12-15): mobile data on by default (vendor v49)

- Vendor v49 = v48 + passport-bamdmux.ko, the new libq20-ril.so and part 12's passport-ril.rc
  (`parts/12-volte/patch-vendor-data.sh`); the device tree carries the same change.
- With no manual step: qmux allow_wds=Y, bamdmux open_cmd=4, rmnet0 IPv4 only, RIL `-l auto`, ipfam=1, data
  default on. The data call was up about 30 s after boot_completed (IPv4 family preference answered, call
  started, rmnet0 up). HTTP check over rmnet0: 204. Android: PARTIAL_CONNECTIVITY, as expected with no data
  package on the SIM.
- Boot 72 never reached Linux: qload "tight-park workers not ready" (launched about 3 min after BB10 started;
  self-reset to BB10). Boot 73 launched 1 min after the helper was ready and started normally.
