# VoLTE findings (2026-12-12, from github.com/Octo-o-o-o/qcom32-volte, read on the Mac only)

Licence PolyForm Noncommercial 1.0.0: personal use allowed. It has a verified Passport profile (SQW100-1, "wolverine").
How it works on their ROMs (Android flashed over BB10, downstream 3.4-era kernel, Android modem firmware AAB982):
1. A provisioner writes 54 modem EFS items over DIAG: /pdp_profiles/profile4 (factory "ims" APN, disabled) enabled as IPV4V6,
   and /nv/item_files/ims/qp_ims_reg_config (mode 0, no carrier IPs). Backup and rollback included. These are modem EFS
   (modemst1/2 on eMMC), the area our rules forbid writing.
2. An Android IMS service (APK, platform-signed) talks to Qualcomm's proprietary rild over /dev/socket/qmux_radio/rild_ims0.
3. Call audio through the ADSP voice path Voice-MMode1 (vsid 0x10c02000) in the downstream audio HAL.

What that means for us (mainline 7.3 kernel, BB10 modem firmware still running):
- Gate 1, does OUR modem (BB10's baseband) have the IMS engine? Unknown. BB10's modem image is Q6ZIP-compressed; check strings
  qp_ims_reg_config / qipcall after decompression, and ask whether BB10 itself does VoLTE on the user's SIM.
- Gate 2, RIL: Qualcomm's rild needs the downstream kernel (qmuxd, smd). We need an open QMI path (qrtr, rmnet) and a RIL that
  exposes the IMS calls, or a bridge so their IMS service can talk to it. Largest piece of work.
- Gate 3, voice audio: mainline has no MSM8974 q6voice; port from the msm8916 community q6voice work.
- EFS: with our hand-off, who stores modem EFS writes is not known (BB10's server is gone after hand-off). If writes only live in
  modem RAM, a test could be undone by a restart. Not verified: no write of any kind without the user's explicit yes.
Order: modem up + data -> SMS -> QMI RIL -> voice audio -> gate 1 check -> IMS service -> (user's yes) EFS profile.

User, 2026-12-12: calls work on BB10 with their SIM (operator and whether over VoLTE or 2G not yet known; SIM not in the
phone now). If it is VoLTE, BB10's own modem already has the IMS engine and its EFS setup, and since the modem keeps running
after hand-off, Android may only need the QMI/RIL side and voice audio: no EFS write. To verify with the SIM in, from the Mac
during a BB10 call: radio technology (LTE vs GSM) in BB10's radio PPS objects.

## Step 1 built (2026-12-12): attach to the running modem, read-only

Mainline describes the modem as one remoteproc node (fc880000) whose smd-edge sits inside it; enabling that node would load
and restart the modem (BB10's running one). CONFIG_QCOM_Q6V5_MSS is off in our kernel, so that path cannot happen.
modemlink/passport-modemlink.c registers only the SMD edge (qcom_smd_register_edge, exported) on a plain platform device:
channels the modem has open appear under /sys/bus/rpmsg/devices; qrtr-smd binds "IPCRTR" if the modem offers it.
modemlink/qrtrls.c sends one QRTR lookup and names the QMI services (WDS data, NAS, WMS SMS, VOICE, UIM, IMSA/IMSS = VoLTE).
modem-test.sh runs both. Built: passport-modemlink.ko cksum 1311721290, qrtrls 20271981. NOT run yet.
Unknowns the test answers: does BB10 leave the modem's channels usable; IPCRTR (QRTR) or only DATA*_CNTL (old QMUX);
are VOICE / IMSA present (if yes, VoLTE without any EFS write becomes plausible).
Risk: opening channels BB10 had open could upset the modem; worst seen class of failure is a reset back to BB10.

## Call audio (2026-12-12)
BB10's acoustic files for windermere (handset/speaker/headset .qcf/.rcf) are DSP tuning blobs, not codec routing; maxmics_handset 1.
The speaker path was found by reading WCD9320 registers while BB10 played music. Do the same during a BB10 voice call
(SIM needed): dump the codec registers and SLIMbus port setup -> earpiece (EAR PA) and handset microphone path for Android.
Also read which ADSP voice session BB10 opens (needed for VoLTE audio; mainline has no msm8974 q6voice yet).

## Boot 27 result (2026-12-12 ~09:00, zImage-5, read-only)
- passport-modemlink attached the modem SMD edge; the modem's channel table is intact: IPCRTR, DATA1-4/40 (data), DATA5..9,12..16,
  23..26,40 _CNTL (QMUX control, the old qmuxd transport), DIAG*, sys_mon, SSM_RTR, apr_voice_svc (voice for calls/VoLTE).
- Opening any channel fails: "remote side did not enter opening state". Shared memory (read with devmem) shows the modem side of
  every channel still OPENED from BB10's session, ours CLOSED with fSTATE=1: the modem never handled our state change.
- The modem sent ZERO interrupts since boot (smd-edge SPI 25 and smp2p-modem both 0) and DIAG does not move.
- Modem status (smp2p item 435 "slave-kernel" = 0x6: ready + handover, no fatal, no stop-ack); SMSM apps 0x08000009,
  modem 0x08008009 (INIT|SMDINIT|..|MODEM_CONTINUE, no RESET). So the modem is not crashed but no longer serves the apps side.
- Conclusion: attaching to BB10's modem does not work as is. Most likely route: restart the modem from Linux (remoteproc mss with
  BB10's mba/modem firmware, rmtfs serving RAM copies of modemst1/2 read-only, tqftpserv), as postmarketOS does on MSM8974 phones.
  Calibration partitions are only read. Needs the user's yes before any try.

## Boot 28 (2026-12-12 09:44, clean boot, no mainline SMD edge loaded)
- smdsnap before anything: 16 modem channels OPENED on both sides as BB10 left them (DATA5..9,12..16_CNTL, IPCRTR, DIAG*,
  sys_mon, apr_voice_svc, DATA1..4/40). Boot 27's CLOSED apps halves were written by our own qcom_smd_register_edge reset.
- passport-qmux adopted DATA5_CNTL as /dev/smdcntl0 and wrote 3 read-only QMI requests (CTL version, DMS revision,
  NAS signal) with a kick on APCS IPC bit 12. No answer; 104 bytes stay pending in the modem's FIFO; modem tail unchanged.
- Modem SMD interrupt (SPI 25): 0. The other edges work in the same boot (ADSP SPI 200: 147, WCNSS SPI 188: 17).
- Modem SFR string: "SFR Init: wdog or kernel error suspected." (may be only the init value); smp2p slave-kernel 0x6.
- Conclusion: the channels are intact, but the modem CPU does not service SMD after the hand-off (halted, power-collapsed,
  or waiting). Next: read-only check of the MSS/Q6 state; compare with BB10 (what BB10 does to the modem before qload).

## Boot 30: why the modem is silent (2026-12-12 11:20, read-only registers)
- TCSR halt ports (0xfd485180/200/280): no halt request, IDLE=1. GCC_MSS_RESTART (0xfc401680) = 0: not in reset.
- GCC_MSS_CFG_AHB_CBCR (0xfc400280) = 0x80008000 and GCC_MSS_Q6_BIMC_AXI_CBCR (0xfc400284) = 0x80000000: CLK_OFF.
  Linux's clk_disable_unused turned them off a few seconds after boot: no driver claims them (mss node disabled).
  Without the BIMC AXI clock the modem Q6 cannot reach DDR, so it stops servicing SMEM/SMD.
- mssclk/passport-mssclk.ko turned them on at 1476 s (CBCR 0x20008001 / 0x1); the modem still did not answer QMI:
  after 24 min without memory it is probably dead until the next BB10 start.
- Next: parts/16-heat cool51.dtb = cool50.dtb + `protected-clocks = <GCC_MSS_CFG_AHB_CLK GCC_MSS_Q6_BIMC_AXI_CLK>`
  (179, 180) on the GCC node, so Linux never registers or disables them; other unused clocks still turn off.

## Boot 31 (2026-12-12 11:21, cool51.dtb = fuse voltages +50 mV + protected modem clocks): THE MODEM ANSWERS
- At 78 s: GCC_MSS_CFG_AHB_CBCR 0x20008001, GCC_MSS_Q6_BIMC_AXI_CBCR 0x00000001 (on). 16 channels OPENED on both sides.
- passport-qmux adopted DATA5_CNTL; qmuxq (read-only) got answers, modem interrupt (SPI 25) 7 times:
  - CTL version info: services 0x00 1.5, 0x01 WDS 1.36, 0x02 DMS 1.14, 0x03 NAS 1.25, 0x04 QOS 1.3, 0x05 WMS 1.10,
    0x07 AUTH? 1.3, 0x08 AT 1.2, 0x09 VOICE 2.1, 0x0a CAT2 2.23, 0x0b UIM 1.33, 0x0c PBM 1.4, 0x0f 1.0, 0x10 LOC 2.0,
    0x11 SAR 1.0, 0x17 1.0, 0x18 1.0, 0x1a WDA 1.11, 0x1d 1.1, 0x22 1.0, 0x24 1.0, 0x29 1.0, 0x2a 1.0, 0x2b 1.0.
    No IMSA (0x21) or IMS settings (0x12) service on this QMUX port.
  - DMS revision: "MPSS.DI.2.0.1.c1.16-00029-M8974AAAAANPZM-1 1 [Feb 10 2016]".
  - NAS signal: -128 dBm, no radio (no SIM inserted).
- So: BB10's modem keeps running across the hand-off as long as Linux leaves its GCC clocks alone. Next: SIM status (UIM),
  then bb2droid's libq20-ril against /dev/smdcntl0 (ueventd: radio 0660 + radio_device label).
- SIM (inserted while Android ran): UIM card status: slot 0 card present, USIM app ready, PIN1 disabled (state 3).
- NAS serving system: searching, no radio interface; signal -128 dBm. DMS get operating mode: 5 = "shutting down".
  BB10 began a radio shutdown before the hand-off (likely when the launcher stops BB10's services) and the modem stays
  in that state. Next: DMS set operating mode online (0x002E, not persistent: the modem forgets it at its next start),
  only with the user's yes; or keep BB10's radio service from shutting the radio down before the hand-off.
- 11:33 (user's yes): passport-qmux allow_mode=1 (new parameter: DMS 0x002E with mode 0 online or 1 low power only)
  + `radio online`: QMI error 0. 20 s later: mode online, NAS registered, CS and PS attached, LTE, -71 dBm,
  PLMN 510-10 (home operator network). Not persistent in the modem.
- Android itself has no RIL yet, so the status bar shows no signal. Next: RIL (bb2droid libq20-ril) on /dev/smdcntl*,
  then WDS data (allow_wds), WMS SMS, VOICE calls.

## Boot 31 RIL (2026-12-12 11:34)
rild (parts/12-volte/ril/rild.c, ~70 lines, built against the phone's own libril) + bb2droid libq20-ril installed in
/vendor with passport-ril.rc, manifest_radio.xml and the telephony feature file. First start: RIL_Init OK, QMI clients
dms/nas/uim/wds/wda; libril could not register IRadio slot1 because hwservicemanager had cached the VINTF manifest.
11:44 framework restart (ctl.restart hwservicemanager, user's yes): result not yet read (Wi-Fi did not rejoin).
- 11:44 framework restart: phone hung on a black screen (no pstore record); user pulled the battery.
## Boot 32 (2026-12-12 12:02): SIM and network in Android
- passport-ril.rc ran at boot: passport-qmux allow_mode=1, `passport-radio online`, rild; IRadio slot1 declared.
- First rild only slept after RIL_register, so nobody served IRadio: com.android.phone blocked in IRadio.getService
  (PhoneFactory.makeDefaultPhone), no "phone"/"isub" services. Fix: rild calls libril's rilc_thread_pool(), as AOSP rild.
- Modem: 12:05 LTE on 510-01 denied, 12:08 GSM 510-21 denied, 12:09 registered home on 510-10 (home operator), GSM.
- 12:11 Android: gsm.sim.state LOADED, SIM operator name read, voice and data reg IN_SERVICE, network 51010, type GSM.
- Open: LTE (stays on GSM), data (held), SMS/calls (off), smdcntl0 SELinux label (device:s0, permissive now).
## Boots 32-34 (2026-12-12 12:15-12:52)
- Boot 32 hung (black screen, no network) ~10 min after the RIL started; boot 31 hung at a framework restart. No log (battery
  pull clears ramoops). Review of passport-qmux: no proven deadlock; worst risk = unbounded FIFO loop in hard IRQ under rx_lock.
  Fix: threaded IRQ (IRQF_ONESHOT), byte budget 2 x fifo per pass, max 64 passes with cond_resched (passport-qmux.c).
- Boot 33 reset by itself during start (BB10 reset_cause: cold, pmic 80810e04). It was the only start with BB10's mobile data
  connected at the hand-off (BB10 radio ON, LTE B3, internet active on msm0). Keep BB10 Mobile Network OFF before a launch.
- BB10 with the radio on: LTE band 3 (active_bands.lte=4), data connected (APN internet), IMS disconnected.
- Boot 34 (12:45, BB10 radio off): nopanic at start, live log to the Mac (livelog.sh), hardened module swapped in at 301 s,
  radio online, rild restarted. Modem: LTE 510-01 forbidden (limited) for ~2 min, then 12:51 registered LTE on 510-10, -72 dBm.
  NAS prefs: mode GSM+UMTS+LTE, acq order LTE>UMTS>GSM, LTE bands 1,2,3,4,5,7,8,13,17,20, automatic selection.
- Module source also has a guarded NAS 0x0022 (initiate network register, automatic only, behind allow_mode); not installed.
