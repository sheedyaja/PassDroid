# qmux: the modem's QMUX control channels on the Passport

This is a port of bb2droid's QMUX adoption (`board-q20-modem.c`, patches 0116, 0120, 0121, 0124
and 0129) to the BlackBerry Passport (MSM8974) running mainline 7.3.8, as an out-of-tree module.
It also includes a read-only snapshot tool and a read-only QMI test client.
Do not run bb2droid's own `qmi-query` on this phone. Its `/dev/mem` modes use the Classic's
addresses (SMEM at 0x80000000, IPC 0x02011008 bit 3), and on MSM8974 those addresses belong to
other hardware.

## Files

| File | What it does |
|---|---|
| `smdsnap.c`, `smdsnap` | Android executable that only reads. It maps SMEM (0x0fa00000, 2 MiB) through `/dev/mem` with `O_RDONLY` and `PROT_READ`, so it cannot write. It prints every modem-edge channel (items 13 and 266) with both halves: state, DSR/CTS/CD/RI, fHEAD/fTAIL/fSTATE/fBLOCKREADINTR, tail/head, pending bytes, FIFO size and the length word at the modem tail. It also gives a verdict per channel and prints SMSM (item 85, 333), smp2p 427/428/435/436 and the failure records 421/6/408 as text. `-a` lists all edges. `-f FILE` reads a saved image instead of `/dev/mem` |
| `passport-qmux.c`, `passport-qmux.ko` | The module. It adopts DATA5_CNTL..DATA9_CNTL and DATA12_CNTL..DATA16_CNTL as `/dev/smdcntl0-9` in bb2droid's order and with the same semantics (one write is one QMUX message, one read is one message, EMSGSIZE, ENETRESET, EBUSY, POLLERR). It keeps bb2droid's allow-list rules and client IDs per open file. `/proc/passport_qmux` (root only) shows the state and counters |
| `qmuxq.c`, `qmuxq` | Test client for `/dev/smdcntlN` that only reads. It sends CTL get version, then DMS get revision and NAS get signal strength, each with its own client ID, and releases the client IDs afterwards |
| `build.sh` | Builds all three in Docker: the module out of tree against `/work/build-m3`, and the executables against bionic `libc.so` from `../modem` with the custom `_start`. It also writes `SHA256SUMS` |
| `Kbuild` | `obj-m := passport-qmux.o` |

### Module parameters (all read-only after insmod, all default 0)

| Parameter | Effect |
|---|---|
| `reopen_closed=1` | Also adopts a channel whose apps half is CLOSED with fSTATE=1 while the modem half is OPENED (DSR/CTS/CD 1) with fSTATE=0. The reasoning is in the comment above `pq_reopen()` |
| `allow_wds=1` | Allows WDS start network (TLVs 0x31/0x14/0x19 only, no autoconnect, no credentials), stop network (0x01) and set IP family (0x01) |
| `allow_wms=1` | Allows the RIL's SMS messages (bb2droid 0124 list and TLV rules) |
| `allow_voice=1` | Allows the RIL's call-control messages (bb2droid 0124) |

Without any parameter, only these are allowed:

- CTL version, get client ID and release client ID (own IDs only).
- WDS reads: 0x22, 0x2A, 0x2B, 0x2D, 0x44, 0x49.
- WDA 0x21.
- DMS 0x20, 0x23, 0x25, 0x2D.
- NAS 0x20, 0x24, 0x34, 0x4D, 0x4F.
- UIM 0x20, 0x21, 0x24, 0x2F.

CTL sync (0x27) is never allowed: it releases BB10's clients too, and the RIL does not use it.

## Test order on the phone (as root)

Copy the files to `/data/local/tmp/qmux`, for example. Before you start:

- Boot fresh from BB10's hand-off.
- **Do not load `passport-modemlink.ko`** and do not run `modem/modem-test.sh` in this boot (see the risks below).

1. **Snapshot first, before anything touches the modem:**
   ```sh
   cd /data/local/tmp/qmux
   ./smdsnap > snap-0.txt; sleep 5; ./smdsnap > snap-1.txt; cat snap-0.txt
   lsmod | grep -E 'passport|qcom_smd|qrtr'; grep -E ' 25 |smd|smp2p' /proc/interrupts
   ```
   The snapshot settles the open question: does BB10 leave the apps half OPENED, as on the
   Classic, or CLOSED? Look at the DATA5_CNTL verdict:
   - `both OPENED`: go on with step 2 without any parameter.
   - `reopen_closed case; mainline qcom_smd_channel_reset() signature`: something registered the
     mainline edge in this boot. Check `lsmod`. Do not continue.
   - `reopen_closed case` without the signature: BB10 itself closed the apps half. Using
     `reopen_closed=1` is then a decision to take on purpose (see the risks).
   - Anything else: stop and keep the snapshot.
2. **Load the module.** It writes nothing to shared memory or IPC at this step:
   ```sh
   insmod passport-qmux.ko            # or: insmod passport-qmux.ko reopen_closed=1
   dmesg | grep passport-qmux; cat /proc/passport_qmux; ls -l /dev/smdcntl*
   ```
3. **Run the query.** This is the first write:
   ```sh
   ./qmuxq /dev/smdcntl0 -t 3000; echo rc=$?
   cat /proc/passport_qmux; grep passport_qmux /proc/interrupts; dmesg | grep passport-qmux | tail
   ./smdsnap > snap-2.txt
   ```
   - rc=0 means everything was answered.
   - rc=2 with "no answer" means the modem took nothing from the FIFO. Compare `to_modem` in
     `/proc/passport_qmux` and the snapshot's "pending to modem": if it stays at the size of the
     request, the modem is not servicing the channel.
4. **Unload:** `rmmod passport_qmux`. This only works while no `/dev/smdcntlN` is open. It frees
   the interrupt and the mailbox channel and writes nothing. Adopted channels stay OPENED as they
   were found, and loading the module again adopts them again.

`/dev/smdcntlN` nodes are root 0600, created by ueventd. bb2droid's RIL needs
`/dev/smdcntl0 0660 radio radio` in ueventd and the `radio_device` label.

## What is written to shared memory, and when

| When | Written |
|---|---|
| insmod | Nothing in SMEM and nothing to IPC. `qcom_smem_get()` takes and releases the SMEM hardware mutex (TCSR mutex), as every SMEM user does. The mailbox channel apcs 12 is requested, which sends nothing |
| first open of `/dev/smdcntlN` | GIC SPI 25 is requested. Packets the modem had queued are read and dropped. Writes: the modem half's **tail**, our **fTAIL**=1, and the modem half's fHEAD/fTAIL/fSTATE cleared if set. A kick (APCS IPC 0xf9011008 bit 12 through the mailbox) follows if anything was read and the modem's fBLOCKREADINTR is 0 |
| first open with `reopen_closed=1`, only for the CLOSED/fSTATE=1 vs OPENED/fSTATE=0 case | This happens before the read. Writes: our **head** := our tail; the modem half's **tail** := its head; our fHEAD=0, fTAIL=0; DSR=CTS=CD=1; then our **state** := OPENED; then our **fSTATE** := 0. One kick follows |
| `write()` | Our FIFO half (from our head), then our **head**, our **fHEAD**=1, and a kick |
| modem interrupt | The same as a read |
| last close | CTL release client ID for each client ID the file still holds (a normal `write`) |
| rmmod, reboot, panic | Nothing. On reboot or panic the interrupt is disabled and writing stops |

The module never touches SMSM, smp2p, PIL or remoteproc (CONFIG_QCOM_Q6V5_MSS stays off), any
other channel (IPCRTR, DIAG, DATA1..4, apr_voice_svc ...), the SMEM allocator, or modem EFS/NV.
WDS profile writes, DMS set operating mode, the SIM, network selection and autoconnect cannot
pass the allow-list.

## passport-modemlink.ko must not be loaded together with this module

Mainline `qcom_smd_register_edge()` calls `qcom_smd_create_channel()` for every channel of the
edge, and that function calls `qcom_smd_channel_reset()`. The reset writes state CLOSED,
DSR/CTS/CD/RI 0, fSTATE 1, fBLOCKREADINTR 1, our head 0 and the modem tail 0 for **every**
channel, then kicks the modem.

This is exactly what the 2026-12-12 measurement shows for DATA5_CNTL: apps head 0 but tail
0x293, modem head 0x247 but tail 0. So most likely that state was written by modemlink, not left
by BB10.

The two modules exclude each other:

- If modemlink is loaded first, our insmod fails because the mailbox channel is busy.
- If ours is loaded first, modemlink's `qcom_smd_parse_edge()` fails on the mailbox **before**
  it scans or resets anything (checked in the 7.3.8 source).

Do not rely on this exclusion; keep the two modules apart.

## Risks

- **The modem may not service SMD at all after the hand-off.** In the measured boot, mainline
  reset every channel and kicked bit 12 several times. Yet the modem did not clear a single
  fSTATE in our halves and raised zero interrupts. If that holds, `qmuxq` times out and the
  request stays in the FIFO, which is harmless.
- **reopen_closed rests on an inference.** fSTATE=1 means the modem never handled our CLOSE. If
  the modem has in fact seen it, for example through another path, writing OPENED could put its
  SMD state machine into a case it does not expect. In the worst case the modem hits an error
  fatal, and with no PIL or SSR on Linux it stays down until a reboot into BB10. Nothing
  persistent is written: no EFS, no NV, no profile.
- Bytes the modem had queued are discarded by setting its tail to its head. If the modem was in
  the middle of a packet longer than the FIFO, the next header is garbage. The module then stops
  that channel ("framing lost", ENETRESET) until it is reloaded.
- QMI requests reach the modem's QMUX server on a port BB10 used. Client IDs are taken and given
  back. Unlike bb2droid, nothing here blocks `/dev/mem`. Do not run any tool that writes SMEM
  while the module is loaded (`smdsnap` only reads, so it is safe).
- Built-in drivers (qcom_smsm, qcom_smp2p, the RPM edge of qcom_smd) have already run at boot
  before the snapshot. The snapshot therefore shows SMSM and smp2p as they are after Linux's own
  probe, not as BB10 left them.

## Verified and assumed

Verified (on the Mac, 2026-12-12):

- `passport-qmux.ko` builds with `W=1` and no warnings against `/work/build-m3`. Its vermagic
  `7.3.8-passport-m3-ge82b94abbad0 SMP preempt mod_unload modversions ARMv7 p2v8` is identical
  to the `passport-modemlink.ko` that already loaded on the phone. Imports: `qcom_smem_get`,
  `qcom_smem_is_available`, `mbox_*`, `irq_of_parse_and_map`, `class_create`.
- `smdsnap` and `qmuxq` build as PIE ARM executables that need only `libc.so`.
- `smdsnap -f` was built for the host and run on a synthetic SMEM image made from the measured
  DATA5_CNTL words. It printed the halves, the pending counts and the verdict "reopen_closed case
  plus mainline reset signature" correctly.
- The allow-list code (`pq_qmi_check`), extracted unchanged and run on the host, passed 13 cases:
  read allowed; WMS client, sync, foreign client ID, set opmode and WDS start without
  `allow_wds` refused; malformed length rejected; autoconnect TLV refused; release of own and
  foreign IDs.
- In the 7.3.8 source: the mainline reset path, the order of mbox before scan, the 40-byte info
  layout, FIFO item 338+cid split tx then rx, and the DT `mboxes = <&apcs 12>` and
  `interrupts = <GIC_SPI 25 IRQ_TYPE_EDGE_RISING>` on `/soc/remoteproc@fc880000/smd-edge`.
  The module checks the mboxes cell at load and refuses anything other than apcs 12.

Assumed (nothing has run on the phone):

- `/dev/mem` mmap of 0x0fa00000 works for `smdsnap`, as toybox devmem did. SELinux may deny
  `mmap`; in that case run from a root shell with permissive mode, as for devmem.
- The module loads and the mailbox and interrupt can be taken. If the remoteproc node's
  disabled status blocks fw_devlink for the helper platform device, the mailbox request could
  defer.
- The SMD items are in the global SMEM table (`QCOM_SMEM_HOST_ANY`), with host 1 as fallback.
- The modem answers QMUX on DATA5_CNTL at all (see the risks).
- bb2droid's FIFO, flag and packet conventions (20-byte header, who clears which flag) are the
  same on the MSM8974 modem as on MSM8960. Mainline `qcom_smd.c` uses the same conventions.
- The source of the CLOSED apps halves is still open: modemlink's reset (most likely) or BB10.
  Step 1 settles it.
