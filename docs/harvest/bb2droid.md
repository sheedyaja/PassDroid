# Harvest: what the Passport Android port can reuse from bb2droid

Read-only study, 2026-12-12, on the Mac. Nothing was copied into the port's repo and nothing touched a phone.
Source: `~/passport-root/ref-bb2droid` (github.com/meowingwhitey/bb2droid, commit aa98ee84, 2026-12-11).
It targets the BlackBerry Classic Q20 (MSM8960, Adreno 225, Linux 3.4 downstream, LineageOS 19.1 32-bit). Its own code is Apache-2.0, so we
may adapt it with attribution (keep the SPDX header and the NOTICE).
Left out on purpose: the kernel QMUX channel adoption (patches 0116-0134, kernel side). Another agent is porting it.
Our state, as read from ROADMAP.md, HANDOFF.md and parts/: mainline 7.3.8, minigbm, freedreno and drm_hwcomposer are up, and the
modem's SMD channels are stuck (parts/12-volte). Camera: CAMSS 8974 patch written, not tested (parts/13-camera). Sensors: nothing
answers on i2c12 (parts/15-sensors). Sound: speaker only (parts/08-audio).

Effort: S = hours to 2 days, M = 3 days to 2 weeks, L = more than that.

## Ranked list

| # | Item | Path(s) in ref-bb2droid | Benefit for us | MSM8960 or downstream-only? | Effort |
|---|---|---|---|---|---|
| 1 | Kernel log that survives a reset, kept in BB10 "preserved memory" | `bb10/preserved-memory/pmem-object.c`, `README.md`; `docs/architecture.md` ("Preserved memory") | Roadmap 1.3: our resets leave no log, and our notes say a reset clears RAM. On BB10, a 14 MiB region survives a warm reset. `pmem-object reserve` gets a named object. After a reset, the object is read from BB10 (`read shm:<name>`). We could point mainline `ramoops` (`CONFIG_PSTORE_RAM=y` is already on) at such an object | No. The tool talks to BB10's `/dev/preservedmem` daemon, which is the same on 10.3.3. The region's address on the Passport is unknown: `pmem-object list` shows it. It must lie outside the RAM qload gives Linux | S-M |
| 2 | Lighter-GPU framework patches and performance properties | `android/patches/frameworks_base-c64137a25d5f-no-stretch-effect.patch`, `frameworks_base-78a960148b74-no-patterned-ripple.patch`; `devices/classic/android/device/perf/product.prop` (+ `perf/hosttest/test_perf_props.py`); `rootdir/etc/init.classic.rc` lines ~124-134 and ~616-629; `system.prop` | Speed and heat at 1440x1440. The two patches turn off the overscroll stretch and the patterned ripple, which cost full-screen GPU passes (FPS 10-20 on weak GPUs). Properties: an app-process pool (`usap_pool` 1-2), `dalvik.vm.madvise.{vdex,odex}file.size=16M`, which stops ART from reading 100 MiB ahead per file from our SD card. Init settings: `dirty_background_bytes` 4M / `dirty_bytes` 16M / `dirty_expire_centisecs` 200, `read_ahead_kb` 512 during boot and 128 after, the deadline I/O scheduler (mq-deadline on mainline), `cpu.shares` 52 for background and dex2oat, and the zygote JIT thread priority. None of these is in our tree yet (checked in parts/04 and parts/05) | No. The props and patches are generic 12L. On mainline, use mq-deadline, and cpu.shares or cpu.weight under cgroup v2 | S |
| 3 | `libq20-ril`: an Apache-2.0 QMI RIL for LineageOS 19.1 (IRadio 1.1 via legacy libril) | `devices/classic/android/device/modem/ril/` (`q20-ril.c`, `qmi.c`, `qmi.h`, `Android.bp`, `ril.prop`, `manifest_radio.xml`, `telephony.mk`, `hosttest/`) and `tools/modem-sim/hosttest` (simulated modem) | Roadmap 3.3, 3.4 and 3.5 (circuit-switched calls only), close to ready-made. Our Android version and ABI. It worked on a real phone: SIM, LTE and 3G registration, data, SMS, CS calls. See Q1 | User side: no. It needs any QMUX character device and a netdev. Downstream-only parts: the msm_rmnet ioctls `0x89F2/0x89F4/0x89F5` (skipped with `-l keep`) and the kernel allow-list `-EPERM` | M |
| 4 | `camera.q20`: a HAL3 (API 3.3, LEGACY) camera HAL with a CPU ISP, 3A, JPEG and torch | `devices/classic/android/device/camera/` (`hal3.c`, `engine.c`, `isp.c` with NEON, `aaa.c`, `jpeg.c` (libjpeg-turbo + EXIF), `metadata.c`, `streams.c`, `torch.c`, `v4l2.c`, `media_profiles_V1_0.xml`, `manifest_camera.xml`, `hosttest/`) | Roadmap 4.4. About 80 % of it is independent of the kernel. It ran on a phone (preview of both cameras, stills). See Q2 | The capture side (`v4l2.c`) expects a custom single-planar node per sensor. CAMSS needs multi-planar, media links and controls on the sensor subdev | M |
| 5 | BB10 radio state, read-only, from BB10's PPS objects | `tools/modem-sim/bb10-sim-status.sh` | VoLTE gate 1, our next step: during a BB10 call, read `services/cellular/radioctrl/status_*` (technology, LTE or GSM) and `services/ims/status_public` (IMS state). It is masked (no IMSI, IMEI or numbers), read-only, POSIX sh for BB10 ksh, and the same OS 10.3.3 | No. Should run unchanged on the Passport | S |
| 6 | VoLTE route without EFS writes: a temporary IMS profile and a user-space IMS registration probe | `tools/modem-sim/qmi-query.c` (`data -I`); `tools/ims-probe/ims-reg.c` + `README.md`; the method is described in the 0132/0134 commit messages (kernel side excluded) | Changes our VoLTE plan. Stock BB10 makes its IMS PDN with a non-persistent profile: WDS create profile 0x0027 with TLV 0x8F = 0 (persistent = false), then modify 0x0028 (APN, PDP type, P-CSCF request by PCO 0x1F, IM CN flag 0x22), then start the call. The modem forgets the profile at its next start, so there is no EFS write, unlike qcom32-volte. `ims-reg` does a full IMS REGISTER: ISIM/USIM identity, AKA via QMI UIM authenticate, sec-agree, XFRM ESP SAs. It shows that **BB10 runs IMS on the application processor** (an inference: BB10 sets up the IMS PDN itself, and PPS has `services/ims` from `ims_rrm`). The BB10 modem image may then have no IMS engine. See Q1 and Q3 | `qmi-query` reads 8960 shared memory only in its `channels` command. Its other commands are plain QMUX. `ims-reg` is generic Linux (XFRM, rtnetlink) | M (probe); L for a full VoLTE call (SIP calls, RTP and AMR-WB are not written) |
| 7 | CS voice through the DSP: the minimal APR command set, earpiece routing, call volume | Commit messages of `kernel/msm8960/patches/0125-*.patch`, `0126`, `0127` (the sequence only); `devices/classic/android/device/audio/mixer_paths.xml` (comments at the top and the `handset`, `handset-mic`, `voice-call` paths); `voice.prop`; `android/patches/hardware_qcom-caf_msm8960_audio-q20-voice-call-{switch,property,codec-volume}.patch` | Roadmap 2.6 and 3.5. The exact opcode list for a passive-control q6voice. Writing the call volume to the codec's digital gain, because the DSP refuses its volume index without calibration. Gains to start from. See Q3 | The opcodes are QDSP6 APR (same family on the 8974 ADSP). WCD9310 control names differ from WCD9320, but the signal path is the same | M (on top of a mainline q6voice port, which is L) |
| 8 | `tools/perf`: on-phone measurement scripts and a summariser on the computer | `tools/perf/phone/{boot,launch,memory,cpu,ui,battery,wakeups,lib}.sh`, `tools/perf/perf.py`, `README.md` | Speed, heat and battery: one change at a time, measured (boot timeline, cold/warm launch, kills under memory pressure, time per frequency and idle state, battery drain, wake-up sources). Works over our adb, not their serial shell | `ui` reads the Classic framebuffer's `flip_hist` (use `gfxinfo` instead). `cpu` has an optional `/proc/q20_clk` | S |
| 9 | "Finder" method: read-only samples of pins, PMIC rails, clocks and RPM words on BB10 across phases, compared on the computer | `bb10/physmem-read/physmem-read.c` (peek, tlmm, ssbi); `tools/camera-probe/bb10-camera-finder.sh` + `camera-finder-diff.py`; `tools/audio-probe/bb10-amp-finder.sh` + `amp-finder-diff.py`; `tools/register-dump/` | Sensors (find the rail or hub enable BB10 turns on when the sensor app runs), camera (reset and MCLK GPIOs, rails), call audio (earpiece path during a BB10 call). `raw2png.py` and `mipi-phase.py` check the first raw CAMSS frame | Address tables are 8960: TLMM layout, SSBI PM8921. The PM8941 on 8974 is SPMI, and reading it through the PMIC arbiter means writing a command register, so it is not strictly read-only. TLMM and clock peeks port easily | M |
| 10 | Square-screen apps: camera test app, hardware test app, launcher type-to-search | `tools/camera-test-app/` (`Rig.java`, `MainActivity.java`, `Calc.java`); `tools/hwtest-app/src/org/bb2droid/hwtest/*Screen.java`; `android/patches/packages_apps_Trebuchet-q20-type-to-search.patch` | The stock camera app does not fit a square screen, and the test app shows facing, orientation, sizes and the last capture. The hardware test app has sensor, touch, keyboard, battery, lid, vibration and audio screens. Type-to-search: typing on the home screen opens the All apps search (a keyboard phone without the Google app) | No (Java, for a 720x720 screen) | S (each) |

Also worth knowing (lower rank):

| Item | Path | Note | Effort |
|---|---|---|---|
| Sensors HAL (libhardware 1.3), magnetometer hard-iron calibration, BOOTTIME timestamps | `devices/classic/android/device/sensors/sensors.c`, `magcal.c/.h`, `hosttest/`; `overlay-sensors/.../config.xml` (auto-brightness levels) | It reads evdev input devices with a fixed contract. Our mainline drivers are IIO, so the read layer needs rewriting. Reusable: the poll/batch/flush thread model, the BOOTTIME-MONOTONIC fix (`WindowOrientationListener` hangs after sleep without it), and `magcal.c`. Auto-brightness values are for the Classic's panel | M |
| Torch through an LED class device | `camera/torch.c`, `torch_node.c`, `init.q20.camera.rc` | If we write a PM8941 flash/torch driver exposing `/sys/class/leds/torch/brightness`, the HAL's torch and flash work unchanged | S (HAL side) |
| Low-memory and I/O comments | `rootdir/etc/init.classic.rc` (zram lz4, `max_comp_streams 2`, swappiness 100, `add_random 0`); `vendor.prop` `debug.stagefright.c2-poolmask` | Small proven settings for an SD-card phone | S |
| `debug.renderengine.backend=gles`, blur off, no wide colour, no HDR | `devices/classic/android/device/gfx-sw.prop` | We use `skiaglthreaded` (`parts/05-graphics/device-graphics.mk:63`). For heat, try `gles` + `ro.surface_flinger.supports_background_blur=0`. Measure first | S |
| `ro.surface_flinger.max_frame_buffer_acquired_buffers=3`, SF phase offsets | `devices/classic/android/device/gfx-60hz.prop` | Written for their framebuffer HAL. With drm_hwcomposer, only the phase-offset idea carries over (SF late in the period cuts latency by about one frame) | S (to try) |
| Hot-key daemon and key-assign app | `rootdir/bin/q20-keys.sh`, `hotkeys/q20-evread.c`, `keysapp/` | The Passport has no convenience keys. The idea could serve long-press actions on the touch keyboard or a key bar. `q20-evread` documents why `getevent` in a pipe is buffered | S-M, low value |
| Key layout and .kcm of a BlackBerry QWERTY | `keylayout/PM8922_keypad.kl/.kcm`, `idc/BlackBerry_Classic_Trackpad.idc` | The Passport keys are already mapped (parts/06). The .kcm alt-character table could feed the key bar's symbol page | S, low |
| Screen-off power ideas | commit messages of patches 0103 (slower polls while blanked), 0108 (panel off, MM fabric at rest), 0115 | Ideas for roadmap 1.5 only. The code is downstream 3.4 | idea |
| Bluetooth BD address and vendor config | `bluetooth/q20-bt-addr.sh`, `bt_vendor.conf` | Broadcom over UART like ours. A locally administered address made on the phone | S, later |
| Firmware from the phone's own BB10, checked at boot | `wifi/q20-firmware.txt`, installer firmware area | We already have Wi-Fi. The pattern (checksummed list, read-only tmpfs) suits calibration-type files | S, low |
| Boot-loop failsafe for an autostart hook | `bb10/autostart-hook/failsafe.c` | Roadmap 5.x | M, later |

Not reusable: their kernel (3.4, MSM8960), `gralloc`/`gralloc-ion` (we use minigbm), the Adreno 225 blob handling (`devices/classic/android/graphics`),
the WebView patch (it allows WebView on GLES 2.0; freedreno gives us 3.0), `tz-watchdog-state` (tied to the Classic's executables; upstream
Passport Linux has its own kick), the loader, payload and installer (ours come from upstream Passport Linux).

## Answers to the specific questions

### Q1. Can q20-ril + qmi.c be our RIL on Android 12, given QMUX character devices?

Yes. It is the most direct reuse in the repo. It is a `cc_library_shared` loaded by `rild` (`vendor.rild.libpath`), RIL_VERSION 12, served
as IRadio 1.1 by LineageOS 19.1's `hardware/ril` libril: our Android version and ABI. It builds in a Soong tree with `ril_headers` and
`liblog` only.

What it needs from the kernel:
1. **A QMUX device**: one QMUX message per `write()` and per `read()`, starting with the 0x01 interface byte. It allocates its own client IDs
   through QMUX CTL (svc 0). The path is free (`-d`), and it waits for the node with inotify without spinning. Options:
   - the adoption module the other agent is porting (`/dev/smdcntlN`), for the modem BB10 left running;
   - **mainline `rpmsg_wwan_ctrl`** (`CONFIG_RPMSG_WWAN_CTRL`), which binds the SMD channel `DATA5_CNTL` and gives `/dev/wwan0qmi0` with
     QMUX framing (libqmi uses it). This works only once the modem serves the apps side again, for example after a remoteproc restart,
     which parts/12-volte calls the most likely route. Check the framing on the phone with one CTL get-version first.
   - if only QRTR is available, `qmi.c` needs a second backend: QMI over QRTR sockets has no QMUX header and no CTL client IDs, one socket
     per service. About 1-2 days on top of `qmi.c`'s simple framing code.
2. **A data netdev**: they use downstream `msm_rmnet` (`rmnet0`) on the A2 BAM-DMUX. Mainline has `qcom_bam_dmux` (`CONFIG_QCOM_BAM_DMUX`,
   netdevs `wwan0..`, raw IP, no QoS header). Run with `-i wwan0 -l keep`, and add one WDA set data format (raw IP, no QoS) at start. It is
   a runtime port setting, not EFS, but still a modem write: ask the user first.
3. **The allow-list** (`-EPERM`): only the adoption module has it. On mainline nothing filters, so the RIL's own rules matter. It never sets
   the operating mode, network selection or preferred network type, never writes the SIM or profiles, refuses emergency numbers, logs no
   identifiers, and SMS and voice stay off unless `ro.vendor.q20.ril.sms/voice=on`.

Gaps for us:
- **RADIO_POWER**: it never sends DMS set operating mode (0x002E), because BB10 left the modem online. A modem restarted under Linux may
  start in low-power mode, so a small, guarded `online` request is needed. That is a modem state change, not EFS: ask the user.
- **No IMS/VoLTE requests** beyond `IMS_REGISTRATION_STATE` (answered as not registered). Calls are circuit-switched (QMI VOICE), shown on
  LTE through CS fallback. Our notes say 3G is off on the local networks; whether 2G CSFB still exists on the user's operator decides whether CS
  calls help at all.
- WMS/VOICE need `config_sms_capable`/`config_voice_capable` overlays (`overlay-telephony-dev/`). The data hold (`ro.vendor.q20.ril.data_default=hold`)
  is worth keeping for the first tests.

Testing without a phone: `modem/ril/hosttest/` (harness.c + test_ril.py) runs the RIL against `tools/modem-sim/hosttest/fake_modem.py`
over a `unix:` socket, on macOS. Effort to adapt and build in our tree: M (about 1 week including the QRTR backend if needed).

On VoLTE: BB10 builds the IMS PDN itself with a non-persistent profile, and BB10 publishes `services/ims` from `ims_rrm`. That points to
**VoLTE in BB10 being an AP-side IMS stack**. The modem firmware BB10 loads may then have no IMS engine (no IMSA/IMSS services). That would
make the qcom32-volte route (Android modem firmware with modem IMS) unavailable on BB10's modem. Check it: `qrtrls`/QMI service list for
IMSA (0x21)/IMSS after the modem answers, strings in the decompressed modem image, and `bb10-sim-status.sh` with `services/ims/status_public`
during a BB10 VoLTE call. If confirmed, VoLTE on our port means an Android-side IMS client: `ims-reg.c` covers registration, while calls
(SIP INVITE, RTP, AMR/AMR-WB) are not written anywhere. On the good side, the call's audio would then be plain PCM through our HAL, like
VoIP, with no DSP voice path.

### Q2. Can their camera HAL work over a mainline CAMSS V4L2 device?

Yes, with a rewritten capture layer. The HAL is cleanly split: `hal3.c`/`metadata.c`/`streams.c` (Android glue), `engine.c` (request loop,
newest-frame policy, fps cap), `isp.c` (black level, WB, tone curve, quad/bilinear demosaic, resampling to RGBA/YUV, NEON, 3A statistics),
`aaa.c`, `jpeg.c` (libjpeg-turbo, line-streamed, EXIF), and only `v4l2.c` talks to the kernel, through a `struct q20_sys` table that also
lets the host tests fake the driver.

What CAMSS changes:
- Nodes: CAMSS gives `msm_vfe0_rdi0`… video nodes that are **multi-planar** (`V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE`). The HAL finds nodes by
  `QUERYCAP.card` "q20-rear"/"q20-front" and uses single-planar buffers. Find the nodes by media-entity name instead, and switch to mplane
  (one plane).
- Pipeline: links sensor → csiphy → csid → ispif → vfe-rdi and the format on every pad must be set first: media-ctl at boot from an rc
  file, or a small libmediactl-free setup in C. Only one camera at a time is fine (the HAL already assumes that).
- Controls: EXPOSURE (µs), GAIN (1/256), FOCUS_ABSOLUTE, test pattern and the private line time and lines-per-frame live on the video node
  in their driver. With CAMSS they are on the **sensor subdev** (`/dev/v4l-subdevN`: `V4L2_CID_EXPOSURE` in lines, `ANALOGUE_GAIN`, `VBLANK`,
  `HBLANK`, `PIXEL_RATE`). Convert units in `v4l2.c`. Focus would sit on a separate VCM subdev.
- Modes: their driver lists discrete sizes and intervals on the video node. With CAMSS they come from the sensor subdev
  (`ENUM_FRAME_SIZE`, and the frame interval derived from pixel rate and blanking).
- Formats: RDI outputs MIPI-packed RAW10 (`pRAA`/`pgAA`/`pGAA`/`pBAA`), which `isp.c` already decodes (`Q20_RAW10_MIPI`). The QCOM-packed
  path is not needed.
- Sensor specifics: their table is for S5K3H7/OV8835 + DRV201 and A2030. Ours: IMX135 13 MP (OIS, actuator, OTP) and A2030 2 MP. The
  front sensor is the same part. The active-array and mode numbers in `camera.c`/`engine.c` and the camcorder profiles need our values.
  The 13 MP still on the CPU will take a few hundred ms to seconds. Their note about a contiguous-memory (CMA) failure at full size also
  applies: plan CMA for 13 MP RAW10 buffers (about 21 MB each).
- Heat: preview uses the 2x2 "quad" demosaic at half resolution, which is the light path, and the frame-rate cap stays (30 fps).

Effort: M (`v4l2.c` rework with media setup, our sensor numbers, tests against `hosttest/fake_v4l2.c` updated for mplane). It is lighter
than libcamera + its Android adapter (C++ and more dependencies), and it is plain C, which fits "light and good".

### Q3. Audio HAL voice-call path ideas for WCD9320 + q6 on 8974

- **DSP command set (from 0125's commit message)**: MVM `0x000110FF` create passive control, `0x0001123E/0x0001123F` attach/detach vocproc,
  `0x00011190/91/92` start/standby/stop voice, `0x00011196` TTY, `0x00011243` wide voice. CVS `0x00011140` create passive control,
  `0x00011022` mute, `0x00011103` UI property. CVP `0x000100C3` create full control, `0x000100C4` set device, `0x000100C6` enable, `0x000110E1`
  disable, `0x000110EE` RX volume index, `0x000110EF` mute, `0x0001003C` destroy. The AFE ports are SLIMBUS_0_RX 0x4000 and TX 0x4001.
  The modem keeps full control of the voice session; the apps side joins passively and only owns the vocproc. This is a small, safe
  subset to aim for when porting a mainline q6voice (the msm8916-mainline q6voice/q6mvm/q6cvs/q6cvp work).
- **Earpiece path**: RX1 → RX1 mixer → DAC1 → EAR PA → EAR, EAR PA gain at the lower value. Handset mic AMIC4 → ADC4 → DEC3 → SLIM TX7,
  ADC4 volume 2 of 3 (BB10's value). WCD9320 (taiko) has the same EAR PA/DAC1 structure as WCD9310 (tabla). Confirm ours from the BB10
  register dump during a call (parts/12-volte already plans this).
- **Volume**: without DSP calibration (ACDB), the DSP refused the voice volume index, so the HAL maps Android's call volume to the codec's
  digital RX gain (64-84 linear), also after a device change. Our own HAL (`parts/08-audio/hal/audio_hw.c`) can do the same in a few lines.
  Keep the "never louder than BB10's gain" rule.
- **Gate by property**: no voice mixer control is touched unless `ro.vendor.*.audio.voice=true` (`voice-call-property.patch`). The audio
  policy offers the earpiece only in voice-capable images (`primary_audio_policy_configuration_voice.xml`). Good for staged bring-up.
- If VoLTE turns out to be AP-side (Q1), VoLTE audio needs no DSP voice at all: uplink and downlink PCM go through normal playback and
  capture streams plus the earpiece path. The DSP voice path then matters for CS calls only.
- ref-wseries has Passport ACDB files (`dev/audio/acdbdata/Wolverine_*_cal.acdb`, proprietary). They are only a source of handset/earpiece
  gain values to read, not to ship.

### Q4. Keyboard: hotkeys, keylayout, touch-keyboard ideas

Little that we lack: parts/06 and parts/10 already cover the Passport's capacitive keyboard (keysd, touchpadd, key bar). Worth taking:
- `packages_apps_Trebuchet-q20-type-to-search.patch`: typing on the home screen opens the All apps search, and Enter launches the first
  result. It applies next to our `trebuchet-square-screen.patch`. S, useful daily.
- `keysapp/` + `q20-keys.sh`: the pattern for user-assignable key actions (dial, close task, ringer cycle, app, keycode), stored in
  `persist.*` props, using `cmd` instead of `am`/`input`. It could map long-press or swipe gestures of the touch keyboard. Low priority.
- `q20-evread.c`: a 100-line unbuffered evdev reader for shell daemons (`getevent` in a pipe is block-buffered). Only if we keep shell-based
  key handling.
- `PM8922_keypad.kcm`: the BlackBerry alt-character map, a reference for the key bar's symbol page.
- The trackpad `.idc` uses `cursor.mode = navigation`. We use our own touchpadd. Not needed.

### Q5. Performance and thermal props, gfx tricks

- Take: the two framework patches (stretch, patterned ripple). In `perf/product.prop`: the app-process pool (1-2) and madvise 16 MiB. The
  file's comments explain why `ro.config.low_ram` is deliberately not set (Play hides apps and apps cut features). In init: the dirty-page
  bytes, read-ahead 512→128 KiB, the I/O scheduler (mq-deadline), `cpu.shares` 52 for background/dex2oat, `add_random 0`, zram lz4 with 2
  streams and swappiness 100. In `system.prop`: `dalvik.vm.dex2oat-threads=1`/`boot-dex2oat-threads=2` (we learned 2 threads is our
  heat limit; their 1 is for a 2-core phone), `ro.iorapd.enable=false`.
- `gfx-60hz.prop`: three buffers, and SF phase offsets for a panel without a TE pulse. Our panel path is drm_hwcomposer with a 59.56 Hz vsync
  model, so only try the phase idea (`vsync_sf_event_phase_offset_ns`) after measuring.
- `gfx-sw.prop`/`gfx-sw.mk`: software-rendering fallbacks. Useful bits for us: `debug.renderengine.backend=gles` (cheaper than
  skiaglthreaded on old GPUs, worth an A/B for heat), `supports_background_blur=0`, no wide colour, no HDR.
- Thermal: bb2droid has no CPU scaling and no thermal HAL. Nothing to take for heat control. ref-wseries has
  `dev/configs/thermal-engine-8974.conf` (BlackBerry's own 8974 thresholds: CPU shutdown at 115 °C plus the mitigation sections). Read it for
  trip points to put into our dtb's thermal zones.
- `tools/perf` (rank 8) is the way to check every one of these one at a time.

### Q6. BB10-side tools for radio state, SIM and calibration, safely

- `tools/modem-sim/bb10-sim-status.sh`: read-only PPS reader (radio control, UICC card status, SMS, engineering, IMS), masked output.
  Should work unchanged on the Passport (same OS build). Use it now for VoLTE gate 1.
- `bb10/physmem-read/physmem-read.c`: read-only physical memory/MMIO peek with a signal guard. The last line names the address if a read hangs.
  `peek` is SoC-agnostic. `tlmm` and `ssbi` are 8960-specific: no SSBI on 8974, and PM8941 is SPMI. Built for QNX without the SDK
  (`bb10/common/start.S`, `start-libc.c`, `toolio.h`, `check-no-sdk-code.py`), which is the same idea as our Boot Helper's clang/lld build.
- `bb10/preserved-memory/pmem-object.c`: see rank 1.
- Calibration: bb2droid never reads or writes modem EFS. Wi-Fi/BT calibration and firmware are copied from BB10's own files into a
  checksummed card area (`wifi/q20-firmware.txt`). There is no EFS backup tool in the repo, so nothing to take for modemst1/2. Our rule
  (never write) stands. The non-persistent profile technique (rank 6) is how they avoided EFS for IMS.

### Q7. Sensors on BB10 devices (power rails, sensor hub)

- Classic: all sensors on GSBI12 I2C, powered by **L11 2.85 V + LVS5**, which BB10 leaves on after the hand-off. BB10 turns the bus clock off
  between uses (`hardware/i2c-devices.csv`; commit messages of 0055/0056). bb2droid writes no regulator, TLMM or PMIC register. It only
  restores the 24 MHz QUP clock BB10 used, reads one ID register per candidate chip, and polls.
- Passport: ref-wseries (`dev/rootdir/init.wseries.target.rc` lines 47-64) shows **`/sys/class/sensors/sensor_hub` with its own
  interrupt**, plus a `vl6180` reset GPIO and lsm303d/l3gd20 nodes. So the Passport puts a sensor hub or mux in front of the sensors.
  HANDOFF.md already names `sensor_mux.c`. That fits our scan seeing only 0x03 on i2c12: the sensors are probably behind the hub or mux,
  and/or the hub is held in reset or unpowered. Next steps: (a) find the hub's reset/enable GPIO and rail with the finder method (rank 9),
  sampling TLMM while BB10's compass/light sensor is active; (b) read BB10's `windermere.pm` as planned. bb2droid has no hub code.
- HAL-side reuse is in "Also worth knowing" (magcal, BOOTTIME timestamps).

## ref-wseries, identified

`~/passport-root/ref-wseries/dev` is **BBAndroids `android_device_blackberry_wseries`**, branch lineage-18.1 (from `.git/config`,
shallow clone, not a git checkout at the top level). It is the device tree for BlackBerry's Android 18.1 port to the 8974 "W-series":
`TARGET_OTA_ASSERT_DEVICE := wolverine,wichita,oslo,keian`, where `init/init_wseries.cpp` names windermere/wolverine = **Passport**,
wichita = Passport AT&T, oslo = a related model. It uses a downstream kernel and Qualcomm blobs: QCamera2 HAL, a sensors wrapper around a
blob, a CAF GPS stack, libril shims, ACDB audio calibration (Oslo/Wolverine), `thermal-engine-8974.conf`, liblight, and
`nvdata/efs_convert.c`, which **writes a modem NV item (6853) and reboots**. That falls under our "never write modem calibration/EFS" rule;
do not use it. Our ROADMAP already lists this tree as a source (vibrator, LED, sensors, props). New from this pass: the sensor-hub evidence
(Q7), the 8974 thermal thresholds (Q5), and the Passport ACDB gain references (Q3).

## Recheck 2026-12-13 (bb2droid aa98ee8 → 17f6313, 18 commits of 2026-12-12)

| Commit(s) | What | Use for the Passport |
|---|---|---|
| 5749792, 3c89f06, f9a6e91 | qmi-query data: IPv4+IPv6 and P-CSCF; ims-reg options (-P port, -A, -D, -N, -6, TCP reconnect); ims-call (one call) and imsd (daemon); AMR/AMR-WB sources (opencore-amr 0.1.6, vo-amrwbenc 0.1.3, Apache-2.0) | VoLTE part: read as reference for the IMS REGISTER and call flow. Hard rule stays: never run qmi-query (or ims-reg, which uses QMI) on the phone. |
| 66047e0, 0c6cf22 | msm-pcm-q6 capture copy: took one DSP buffer per call and said all frames were read; bounds of a read-done | Sound part: check that our 7.3 capture path has no such short-read fault when we test the microphone. The patches are for the 3.4 kernel. |
| 382c0b6, 3e4ca6e | keyboard light comes on with a screen touch (q20_kbl=auto), rate limit from INITIAL_JIFFIES, no keypad lock in the touch path | Keyboard part: same idea for the Passport keyboard light. |
| 04133be, 625ccb9, 0dd7c01, cfbfbff | handoff waits for a lit screen; boot chooser exports the watchdog state at the pet | Launch: our hand-off is from upstream; note the lit-screen need if a hand-off fails. |
| a8ccaf1, 86bbc94 | FunctionFS callbacks in the 3.4 android gadget | Not for us (mainline configfs gadget). |
| 2f8ff88, f9b3cea, 35cefb5, e30c2de, 17f6313 | host tools and tests | None. |

Other references on the same day: nghoang has no release after v88-r1 (we have it). Passport Linux main has 159 commits
for the v0.3 app and installer (we do not use them). The Passport kernel main has the 7 v0.3 fixes we already carry
in parts/09-v03, plus an RFCOMM module that was added and reverted.
