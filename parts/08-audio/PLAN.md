# Sound: investigation and plan (2026-12-11)

Read-only study; nothing built, nothing changed on the phone.

## Findings

- Now: no sound card. The kernel has no SND_SOC/SLIMBUS, QCOM_APR=m; the dts disables remoteproc_adsp; Android loads
  the AOSP stub (audio.primary.default). QCOM_Q6V5_PAS, SCM, SMP2P and SMD are already built in.
- Audio processor (ADSP): BB10's radio image has its firmware, /radio/lib/firmware/dsp2.mbn (a dsp1.mbn.gz is also
  named), version ADSP.BF.2.4.C7-00010. Proprietary: copy it from the user's own phone, keep it local.
- Codec: BB10 ships libwcd_9320.so (also 9304 and 9310, so the Passport's chip is LIKELY, not proven, a WCD9320).
- Speaker amplifier: UNKNOWN. Could be the codec's own or a separate chip.
- Linux 7.3.8 has the ADSP/q6 side and a SLIMbus controller driver, but no WCD9320 driver and no msm8974 sound card.
- github.com/RobLymm/xperia-sirius-linux (GPL-2.0, kernel 6.16, Xperia Z2, msm8974pro): speakers, earpiece, headphones
  and microphone work; call microphone does not; about every other recording is silent. Its speakers use TFA9890
  amplifiers on MI2S, the headphones a WCD9320 on SLIMbus. Claimed by its README, not tested here.
- github.com/KorelisLabs/lumia-1520-mainline: ADSP and q6core run on msm8974. MahanHD/postmarketos-amami: codec
  answers, no samples over SLIMbus yet. So SLIMbus is the step where ports get stuck.
- upstream/bb2droid (Classic, MSM8960, 3.4 kernel): the speaker played by ADOPTING the DSP BB10 left running.

## Main risks

1. BB10 has probably started the ADSP already. Whether it survives the hand-off, and whether TrustZone lets Linux
   reload it, is unknown. A wrong access can reset the phone.
2. SLIMbus may carry no samples.
3. Amplifier unknown: never drive a guessed GPIO or a guessed gain; start at the lowest volume.

## Stages (stop at the first that fails)

0. In BB10, read-only: codec library and process in use, sound config, GPIO/I2C state quiet vs playing. Copy dsp2.mbn.
1. Kernel with the ADSP only: does it answer (q6core version)? Optional start, off by default.
2. SLIMbus and codec identification only. No sound.
3. Headphone tone at lowest volume (safest first sound).
4. Speaker, once the amplifier is identified.
5. Android: audio HAL on ALSA (tinyalsa) with mixer paths; then microphone. Calls are a separate, later project.

## Stage 0 results (BB10 over USB, read-only, 2026-12-11 14:30)

- Firmware copied to ~/passport-root/audio/fw (private, never commit): adsp.mdt + dsp2.mbn. dsp2.mbn is a whole ELF,
  load address 0x0dc00000, which matches the kernel's adsp_region.
- BB10 runs `io-audio -d msm-8974 aif=0`, so the DSP is in use and (nearly certainly) running at hand-off.
- libcsd_oem_lib-windermere.so (board file) holds SLIMbus pin setup and drives a GPIO; its strings show no I2C
  amplifier. So the speaker amplifier is probably GPIO-switched; GPIO number not read yet (disassemble next).
- "Spark" is a separate headset chip on I2C (libspark-qct.so), with its own power rail and interrupt; headphones use
  the line-out path through it. So headphones may NOT be the easiest first sound; the speaker may be.

## Board audio file decoded (2026-12-11 15:30)

From libcsd_oem_lib-windermere.so (csd_dev_oem_tlmm_cfg) and strings of libcsd_asic_8974.so:
- TLMM pins per AFE port: GPIO 79-82 (secondary MI2S), 58-61 (quaternary MI2S), and GPIO 96 as a plain output (then
  driven) for three port numbers. Which port numbers these are is NOT settled yet.
- The speaker has feedback protection done through the codec library (WCD_IOCTL_ENABLE_FB_SPKR_PROT) and a PMIC rail
  request "/audio_spkr". That points to the WCD9320's OWN class-D speaker driver, not a separate amplifier.
  Feedback protection matters: without it, keep the level low.

## Stage 1 PASSED (phone, 2026-12-11 21:02-21:10, boot 20)

- Ordinary kernel zImage-3 (remoteproc, PAS, SMD are built in) + adsp1.dtb (safe.dtb with remoteproc_adsp on). zImage-snd not needed.
- Firmware: the whole dsp2.mbn, named adsp.mdt, copied by hand into the tmpfs /mnt/vendor/passport-fw after boot. It is not on the card, so
  the ADSP never starts by itself.
- `echo start` / `echo stop` on remoteproc0: up in 0.3 s, stop acknowledged in 20 ms, started again. No phone reset, wdog/fatal interrupts 0.
- FIRST start: stale SMD channel states from BB10 hide most channels. Stop and start once more: all appear, apr_audio_svc included.
- APR on apr_audio_svc (aprtool.c over rpmsg_chrdev): GET_STATE = 1 (ready); GET_VERSIONS (0x12905) lists 11 services, core (3) 0x40000,
  AFE (4) 0x200000. The old GET_VERSION and GET_FWK are refused (status 3, unsupported).
- Not tested: whether the ADSP can play anything. Next is stage 2: SLIMbus + codec identification (kernel with SLIM_QCOM_NGD_CTRL, dts nodes,
  a WCD9320 driver that Linux 7.3.8 lacks).

## Stage 2, where it stands (2026-12-11 21:20; nothing built yet)

- Kernel source: docker volume passport-kbuild (colima default), /work/linux; sound build tree /work/build-snd (same release string as zImage-3).
  Next: enable SLIM_QCOM_NGD_CTRL there, as a module, and QRTR_SMD (already =m; the ADSP's IPCRTR channel is there).
- qcom-ngd-ctrl.c accepts qcom,slim-ngd-v1.5.0, and needs dma channels "rx"/"tx", the ADSP's QMI slimbus service, a PDR "avs/audio" lookup
  and the "lpass" SSR notifier (the adsp smd-edge has that label).
- dts to write (from memory of msm8974.dtsi, CHECK before use): slim-ngd at 0xfe12f000, its BAM at 0xfe104000, interrupts GIC SPI 163/164.
- Codec power and reset: libcsd_asic_8974.so, functions csd_dev_reset_codec_gpio, csd_dev_release_reset_codec_gpio,
  csd_dev_pmic_enable_basic_codec_rails, csd_dev_tlmm_codec_mclk_gpio_control, csd_dev_clk_codec_mclk_control: disassemble for the GPIO and rails.
- Goal: the codec's SLIMbus address appears. No sound, no guessed GPIO.
- No WCD9320 driver in Linux 7.3.8 (only wcd9335/934x and newer). A third-party one exists (xperia-sirius-linux): ask the user before fetching it.

## Stage 2 PASSED (phone, 2026-12-11, boot 20, no restart needed)

- The codec IS a WCD9320: SLIMbus 217:a0, interface device at logical address 0xca, codec at 0xcb; chip ID registers 04-07 = 01 00 02 01.
  Register reads over SLIMbus (offset 0x800) work, ret 0.
- Done on the running system with zImage-3 and adsp1.dtb. slim/ holds it all: passport-slimdt.ko adds the SLIMbus nodes to the live device
  tree (no OF_OVERLAY in this kernel), then the stock ngd driver, and passport-wcd.ko, which only reads. Order: qrtr-smd, pdr_interface,
  slimbus, passport-wcd, passport-slimdt, slim-qcom-ngd-ctrl, then start the ADSP.
- Confirmed: slim-ngd 0xfe12f000 and BAM 0xfe104000 (both in the ADSP firmware's own table), SPI 163/164, message pipes 3 and 4 (NGD status
  0x40c), EE 1, NGD base +0x1000. The QMI slimbus service answers at once.
- BB10's library confirms the codec reset is TLMM GPIO 63 and MCLK is the PMIC div_clk1 with divider 2 (9.6 MHz). At run time GPIO 63 is
  already high and GPIO 70/71 already on the SLIMbus function, so none of them was touched.
- After a SECOND ADSP start the codec missed its logical address once ("Failed to get logical address"): a retry is needed.
- build-snd's vmlinux symbol CRCs equal zImage-3's except snd_jack_*: the ASoC modules can be loaded without a new kernel if built
  with SND_JACK off.
- Next, the first tone: codec register sequence for the speaker (from a GPL WCD9320 driver or BB10's libwcd_9320.so, never from memory),
  a SLIMbus RX stream, AFE port SLIMBUS_0_RX started over APR. Not tested: rails, MCLK, any sound.

## Stage 3, first tone sent (phone, 2026-12-11, boot 20): AUDIBLE OR NOT IS UNKNOWN, the user has to say

- Register sequence from Google's Nexus 5 kernel (android-msm-hammerhead-3.4-marshmallow-mr3, GPL-2.0, wcd9320.c), copied with the user's yes to
  ~/passport-root/audio/ref. tone/: init.sh (codec defaults), ph1 (reset by GPIO 63, ADSP on, mclk on), ph2 (bandgap, clock, AFE SLIMBUS_0_RX 48 kHz
  16 bit mono on channel 144, SLIM RX1 -> RX7), ph3 (speaker on, four 600 Hz beeps at AFE DTMF gain 512..4096 of 8192, -20 dB digital, lowest
  speaker gain, speaker off).
- All accepted: AFE config/start/tone status 0, SLIMbus stream prepare/enable 0, speaker driver status 0x80 (on), over-current 0x00.
- Interface register 0x60 reads 01 (port 0 interrupt pending): may be an under-run, i.e. no samples arriving. Not decoded yet.
- Not checked: the speaker's supply (BB10 asks its PMIC service for "/audio_spkr") and the MCLK divider (BB10 sets div_clk1 to /2).
- Passport has two speakers; the codec drives one. GPIO 96 may switch another amplifier; not touched.

## Stage 3 results: no sound yet through SPK PA

- The user heard nothing from the codec's own speaker PA (SPKR_DRV), including a louder repeat.
- MCLK is right: div_clk1 is enabled with divider 2, so 9.6 MHz (the kernel reports 19.2 MHz); PMIC gpio15 carries it.
- Interface register 0x60 = 01 was a port overflow: the stream started before the codec's RX path.
  Starting the codec path first (`tone/ph2c.sh`) removes it. The flag shows samples reached the port;
  it does not prove the analog output worked.
- BB10's board library (`csd_dev_oem_tlmm_cfg`) drives TLMM GPIO 96 high for AFE port ids 10-12, and its
  device table maps device 14 (likely speaker, by Qualcomm numbering) to id 11. So the speaker probably
  uses an external amplifier fed by codec line outputs. Not proven.
- `tone/ph4.sh` follows BB10's line-out power-up order, then raises GPIO 96 for the beeps and lowers it after.
  It ran with no overflow and no reset. Whether it was audible: waiting for the user.

## Speaker wiring, from public source (BBAndroids, kernel + device trees)

- The user heard nothing from `ph4.sh` either.
- `BBAndroids/android_kernel_blackberry_msm8974` (msm8974-common.dtsi) and
  `BBAndroids/android_device_blackberry_wseries` (mixer_paths.xml) describe this phone family:
  speaker = RX3/RX5 to LINEOUT1-4, differential (RDAC5 DEM3_INV, RDAC7 DEM5_INV);
  amplifier enable = TLMM GPIO 96; amplifier 5 V supply = TLMM GPIO 103 (active high, 1.3 ms start-up).
  GPIO 102 is USB VBUS: leave it low.
- GPIO 103 was low in every earlier test, so the amplifier had no 5 V: the likely cause of the silence.
- `tone/ph5.sh` turns on 103, then 96, plays 4 x 3 beeps from the lowest gain up, then turns both off.
  It ran clean (both pins read high during the beeps, no overflow, no reset). Audible or not: waiting for the user.
- Their speaker settings are louder than ours: LINEOUT volume 16 of 20, digital 0 dB.
- That ROM is not a dual boot: its fstab uses internal eMMC partitions. The Ubuntu Touch port built on the
  same base says the phone must first be converted by replacing the eMMC chip.

- The user heard nothing from `ph5.sh`.
- `tone/ph6.sh` raises the level to the ROM's speaker settings (LINEOUT 16 of 20, digital 0 dB, tone at half scale),
  then toggles the line-out DACs so the output clicks even without an audio stream. Ran clean; waiting for the user.
- BB10's `rdacs_enabled` is bookkeeping for the line outputs in the code we read; no register write was found.
- Not checked yet: whether the speakers are physically connected (the phone is open), and whether the tone command
  puts real samples on the port.

## 2026-12-11: ph6 silent, and BB10 is silent too

- ph6 (gain up to 0x24, digital 0 dB, -6 dBFS tone, then DAC clicks): registers read back right, no sound.
- The user then reports that music in BB10 is silent on the speaker as well, though it worked some days ago.
- BB10 volume status: output speaker, not muted, 96.9 %.
- BB10's codec register cache, read from memory while its player ran (not the chip itself): LINEOUT path up, like ph6:
  1ca=0f, 1cd/1d1/1d5/1d9=24, 1cf/1d3/1d7/1db=c0, 181=a1, 192=bf, 194=25, 1a2=80, 101=55, 108=05, 109=04, 3b1=07.
  Differences to try later: 30f=14 (ours 3c), 38a=06 stereo (ours 05), 3ae=0a, 30c=24, 2c3/2d3=09, 2c5/2d5=88.
- So the Android test cannot pass or fail the speaker now. Suspects: speaker contact (the phone is open), amp, speaker.
  Not ruled out: an effect of our tests. Not read: GPIO 96/103 in BB10 (it refuses to run our pin reader).
- BBAndroids (board files for this model) uses the same route: LINEOUT1-4, GPIO 96, 5 V on GPIO 103.
  Its Passport pin list also drives GPIO 90 high, with no comment saying why; do not drive it on that alone.
- Next: headphones and earpiece in BB10, then battery out for a minute and a look at the speaker contacts.

## 2026-12-11 21:47: the speaker is healthy

- The back cover was off in every test above. With it on, BB10's speaker plays again (user). So all "silent" results
  through ph6 say nothing about our audio path. Repeat with the cover on, quiet first: `tone/ph7.sh 34 512`.
- The "check the speaker hardware" conclusion above is withdrawn. Not run yet: ph7.

## 2026-12-11 22:30: the audio chip can be turned on after startup (boot 25)

- `adspon/passport-adspon.c` enables the ADSP node at runtime, so the boot dtb stays safe.dtb. Order: insmod passport-adspon.ko,
  slim1.sh, slim2.sh, ph1.sh. The codec came up on SLIMbus (laddr ca, cb) and the phone stayed up; no speaker output tried yet.

## 2026-12-11 22:33: FIRST SOUND from the speaker in Android (boot 25)

- The user heard the tones with the back cover on: `sh ph7.sh 34 512` (lowest line-out gain, amp on GPIO 96, 5 V on GPIO 103). Not yet
  told apart: which of the four tones, how loud, one or both speakers.
- After the test the script turned the amp and 5 V off (both pins read 0) and the phone stayed up.
- This is a test tone made in the ADSP. Android apps have no sound yet. Next: PCM from Android to this path (audio HAL), low volume cap.

## 2026-12-11 22:50: Android plays through a real sound card (boot 25). Audible or not: waiting for the user

- `card/`: ALSA card for the unchanged zImage-3. The mainline q6 modules come from build-snd with SND_JACK and SND_DYNAMIC_MINORS off (both
  `select`s dropped from sound/soc/Kconfig), so its vmlinux symbol CRCs equal build-m3's. passport-aprdt.ko adds the APR nodes under smd-edge
  while the ADSP is stopped; passport-snd.ko = the codec, the speaker switch and the card. `sndload.sh` loads it all. It also needs
  passport-adspon.ko and slim1/slim2 first. Nothing loads by itself yet: after a restart Android is silent again.
- Level is capped: line-out gain 0x34, digital -20 dB (/sys/module/passport_snd/parameters/{lo_gain,dvol_db}). Never above BB10's 0x24.
- `hal/`: audio.primary.passport.so (AOSP stub plus tinyalsa, 48 kHz stereo in, mono out), installed in /vendor/lib/hw; the audio policy is
  now 48000 (old file kept as .orig). With no card it behaves like the stub. Recording still returns silence.
- Seen: an app's ogg plays at 50 writes/s, RUNNING, no XRUN. The q6 driver counts a buffer as played once the DSP copied it, so the HAL
  fills the whole buffer first and sets stop_threshold above it.

- 22:51: the user did not hear the ringtone at -20 dB. Raised to 0 dB with a 4-6 s tone (wavtest 2048): answer pending. During it the codec's
  registers, GPIO 96 and GPIO 103 read as in ph7 (which was heard), but the SLIMbus RX port shows overflow (if 34 = 01, if 60 = 01/05), which
  ph7 did not. Bringing the codec path up before the AFE start, and keeping the NGD controller awake, did not clear it.

## 2026-12-11 22:55: why Android was silent, and a hang

- Control: ph7 again, the user heard it; port flags stayed 00. From Android, only the FIRST stream after a codec reset is clean (00); after a
  stop the port reports closed/overflow (04/01/05), so the next ones are silent. Cutting the codec path or the SLIMbus stream while the
  ADSP still sends appears to be the trigger. passport-snd.c now leaves both up and only switches the amplifier. Built, NOT tested.
- Phone hung about 1960 s into boot 25 and reset to BB10, no message. Cause unknown; ADSP and sound modules had been reloaded several times.
  Next: fresh boot, sound-up.sh once, no reloads. Nothing of it starts by itself.

- Boot 26 (safe.dtb + zImage-3), 23:09: sound-up.sh once, then three 3 s tones in a row: port flags 00 in all three, so leaving the path up
  fixes the closed port. Then an app's ringtone at -10 dB. Audible or not: waiting for the user.

## 2026-12-13 23:30: speaker too low in YouTube (boot 46)

- User: YouTube too low. Android music volume 15/15 (0 dB), HAL has no software scaling.
- Raised live, step by step on the user's word: dvol_db -20 -> -10 -> 0; lo_gain 0x34 -> 0x2c -> 0x24 (BB10's
  own level, the driver maximum). dmesg "wcd: speaker on, gain 24, 0 dB". User: still too low.
- Gains now match BB10's register cache (1cd/1d1/1d5/1d9 = 24). Still different from BB10 (from the cache
  above, meaning not yet decoded): 38a = 06 "stereo" (ours 05), 30f = 14 (ours 3c), 3ae = 0a, 30c = 24,
  2c3/2d3 = 09, 2c5/2d5 = 88. If 38a selects which RX feeds the second line-out pair, one speaker side may
  be silent. Next: decode these registers from a GPL WCD9320 driver before any write.
- Live values are lost at restart (module defaults 0x34 / -20).

## 2026-12-13 23:35: speaker boost in the HAL (boot 46, user: "loud and clean")

- Decoded (wcd9320_registers.h, GPL): 0x38a = CONN_RX5_B1_CTL (RX5 mixer input: BB10 RX2 = stereo, ours RX1),
  0x30f = CLK_RX_B1_CTL (clocks), 0x2c3/0x2d3 = RX3/RX5_B4_CTL (DC cut-off), 0x2c5/0x2d5 = RX B6 (chain).
  None is a level. So the codec level equals BB10 at lo_gain 0x24 / dvol 0 dB.
- BB10's extra loudness: acoustic_windermere.conf runs the "atp" library with windermere/speaker.qcf
  (software gain/limiter before the codec). Not copied; closed format.
- Fix: next/audio_hw.c spk_boost(): gain from persist.vendor.passport.audio.spk_boost_db (0..12, default 9),
  peak limiter (instant attack, ~50 ms release, ceiling 32000), speaker only (not g_ear).
  Built with AOSP clang-r416183b1 (mk.sh), sha256 64e436f6d334c398..., bind-mounted live.
- User result at lo_gain 0x24, dvol_db 0, boost 9 dB: loud and clean.
- To keep after restart: the HAL on the card, plus module params lo_gain=0x24 dvol_db=0 at load.
