# Passport Wi-Fi Drops & Reconnect Failure Analysis

## Executive Summary

Android on the BlackBerry Passport runs a Broadcom **BCM4339/2** combo chip (`wl0: Nov 15 2017 14:21:55 version 6.38.9.13 (r729190)`, `boot66/dmesg.log:42407`) on SDIO (`&sdhc_3`) with mainline `brcmfmac` + `brcmfmac_wcc`, using **only the HIDL 1.4 `wpa_supplicant` HAL** (`ANDROID_LIB_STUB`, no vendor Wi-Fi HAL).

The observed weak-signal drops (`-77` to `-85` dBm near the router, losing `adb` over Wi-Fi) and failure to auto-reconnect are caused by a **compounding chain** across calibration, driver defaults, suspend behavior, and framework recovery:

1. **Wrong prototype NVRAM (`windermere3row_11`)** produces a `-77` to `-85` dBm link near the router (`WIFI-2026-12-12.md`).
2. **`brcmfmac` internal roaming is ON (`roamoff=0` default)** with `WL_ROAM_TRIGGER_LEVEL = -75` and `bcn_timeout = 2`, so below `-75` dBm firmware constantly hunts for another BSSID and drops on brief beacon loss (`cfg80211.h:25,92`).
3. **`PM_FAST` power save** plus **broken ARP offload** (`arpoe = 1` enabled with `arp_hostip` returning `-52` / `-EBADE`) hurts idle reachability and packet delivery at weak signal.
4. **`s2idle` suspend disassociates `wlan0`** (`wowl == NULL` → `brcmf_link_down()` + `brcmf_delay(500)`) because `keep-power-in-suspend` is absent from `&sdhc_3` in the DTS and `wowlan_triggers` is absent from [`wifi/wpa_supplicant_overlay.conf`](wifi/wpa_supplicant_overlay.conf).
5. **Framework auto-reconnect fails to recover** whenever RSSI sits below `WifiNetworkSelector`'s entry threshold (if `PassportWifiOverlay` is inactive or RSSI drops below `-85`/`-88` dBm) and `passport-net.sh handover` only fires once at boot.
6. **CLM blob (`brcmfmac4339-sdio.clm_blob`) is never packed into `fw.cpio`** by `fwcpio.c`, so `brcmfmac` always probes in the initrd with `err=-2`, and `brcm,ccode-map-trivial` sends `rev = 0`, which firmware rejects.

---

## 1. Review of Current Wi-Fi Setup in `passport-android`

### 1.1 Headless Bring-up & Handover

- **Init flow ([`init/init.passport.connectivity.rc`](init/init.passport.connectivity.rc))**:
  - `on post-fs-data`: runs `passport-net.sh prepare`, which parses `passport-network/wifi.txt` from FAT, writes `/data/vendor/wifi/passport/wpa.conf` (`0640 root:wifi`), installs `adb_keys`, and sets `vendor.passport.net.state=ready` and `vendor.passport.net.handover`.
  - When `vendor.passport.net.state=ready && init.svc.netd=running`: starts `passport-wifi` (`passport-net.sh run`), which sets a CID-derived locally administered MAC (`stable_mac`), brings `wlan0` up, starts `/vendor/bin/hw/wpa_supplicant -i wlan0 -D nl80211 -c /data/vendor/wifi/passport/wpa.conf -d`, spawns `nudge()` (sends `SIGHUP` every `45 s` while `operstate != up`), runs `udhcpc` with an `ip rule pref 9000 from <ip> lookup main` bypass around `netd`, and restarts `adbd` on TCP port (`5555`).
  - `on property:sys.boot_completed=1 && property:vendor.passport.net.handover=framework && property:vendor.passport.net.state=ready`: executes `stop passport-wifi` and `exec_background .../passport-net.sh handover`.
- **Handover details ([`bin/passport-net.sh`](bin/passport-net.sh#L298-L343))**:
  - `handover()` tears down `route_down`, deletes `wpa.conf`, calls `cmd wifi set-wifi-enabled enabled`, waits up to 30 s, runs `cmd wifi force-country-code enabled $c_country`, and compares a `cksum` of `wifi.txt` against `/data/vendor/wifi/passport/imported`:
    - **First import**: runs `cmd wifi add-network` if `add-network` exists in `cmd wifi help` (fallback `connect-network`) and exits without waiting or falling back to `connect-network`.
    - **Subsequent boots**: waits 20 s for `Wifi is connected`; if auto-join fails, sends one user-style `cmd wifi connect-network` (bypasses entry RSSI filter).
  - **Overlay interaction**: [`defaults.xml`](overlay/frameworks/base/packages/SettingsProvider/res/values/defaults.xml) sets `def_wifi_on=false` and `def_wifi_scan_always_available=false` **only on a fresh `/data`**. On later boots `wifi_on` is already `1`, so the framework can begin bringing up Wi-Fi around `sys.boot_completed=1` as `stop passport-wifi` runs (`DESIGN.md:155-157`).

### 1.2 Supplicant HAL & Framework Overlay

- **HAL / Build ([`BoardConfig-connectivity.mk`](BoardConfig-connectivity.mk))**: Sets `BOARD_WPA_SUPPLICANT_DRIVER := NL80211`, `WPA_SUPPLICANT_USE_HIDL := true`, no `BOARD_WLAN_DEVICE`, and no `BOARD_WPA_SUPPLICANT_PRIVATE_LIB` (`ANDROID_LIB_STUB`). Logcat (`boot74/logcat.log`) shows benign `SupplicantStaIfaceHal` `FAILURE_UNKNOWN` calls (`getMacAddress`, `setBtCoexistenceScanModeEnabled`, `setSuspendModeEnabled`) as expected without a vendor HAL.
- **Supplicant overlays**:
  - [`wifi/wpa_supplicant_overlay.conf`](wifi/wpa_supplicant_overlay.conf) contains only `disable_scan_offload=1` and `p2p_disabled=1`. Unlike the reference `ref-wseries/dev/wifi/wpa_supplicant_overlay.conf` (which includes `wowlan_triggers=any`), `wowlan_triggers` is omitted here.
  - Note [`HANDOFF.md`](../../HANDOFF.md#L121-L122) and [`REPORT.md`](REPORT.md#L81) flag that `wpa_supplicant.conf` template module inclusion and RRO compilation were unverified in the initial build notes.
- **Framework RRO ([`rro/PassportWifiOverlay/res/values/config.xml`](rro/PassportWifiOverlay/res/values/config.xml))**: Disables connected MAC randomization (`config_wifi_connected_mac_randomization_supported=false`) and lowers RSSI score thresholds by 8 dB relative to AOSP defaults:
  - `5 GHz`: `bad=-88`, `entry=-85`, `low=-78`, `good=-65`
  - `2.4 GHz`: `bad=-91`, `entry=-88`, `low=-81`, `good=-68`
  - (`PassportWifiOverlay` installation/activation on the phone is unchecked per `REPORT.md:81`.)

### 1.3 NVRAM, CLM Import, and DTS Configuration

- **NVRAM default**: `upstream/Blackberry-10-Linux-Passport/launcher/bb10-scripts/get-firmware.sh:11` copies `bcm_cfg_bcm4339_windermere3row_11.ini` to `brcmfmac4339-sdio.txt` (`Sample NVRAM for BCM94339 WLBGA`, `boardrev=0x1101`, `boardtype=0x06c9`, `ccode=XV`, `regrev=18`; `WIFI-2026-12-12.md:29-31`).
- **CLM import vs initrd gap**:
  - `brcmfmac` is loaded in the initrd (`parts/02-boot-glue/init-wrapper:111`: `modprobe brcmfmac` with no module parameters), where `brcmf_c_preinit_dcmds()` immediately calls `brcmf_c_process_clm_blob()` (`drivers/net/wireless/broadcom/brcm80211/brcmfmac/common.c:342`).
  - `parts/08-launcher/android-install.sh:111-117` copies `CLM=<file>` to FAT `passport-firmware/brcm/brcmfmac4339-sdio.clm_blob`, and both [`bin/passport-fw.sh`](bin/passport-fw.sh#L112-L120) and `parts/02-boot-glue/passport-boot.sh:104-105` place it into `/mnt/vendor/passport-fw/brcm/` at `post-fs`.
  - `parts/02-boot-glue/mk-android-initrd.sh:66-67` packs `.clm_blob` into `/lib/firmware/brcm/` if present, **however [`fwcpio.c`](../../upstream/Blackberry-10-Linux-Passport/launcher/fwcpio/fwcpio.c#L41-L50) (invoked by `android-install.sh:123` on the phone) uses a fixed `table[]` containing only `.bin`, `.txt`, `BCM4335C0.hcd`, and `BCM.hcd` — it never packs `brcmfmac4339-sdio.clm_blob` into `fw.cpio`**. Thus `boot66/dmesg.log:42405` always logs `brcmf_c_process_clm_blob: no clm_blob available (err=-2)` at initial probe.
- **DTS (`qcom-msm8974pro-blackberry-passport.dts:166-201`)**:
  - `&sdhc_3` has `vmmc-supply = <&vreg_wlan>` (`always-on`), `mmc-pwrseq = <&wlan_pwrseq>` (TLMM 57), **`brcm,ccode-map-trivial;`**, `interrupts-extended = <&tlmm 77 IRQ_TYPE_EDGE_FALLING>;` (`UNVERIFIED`), and **no `keep-power-in-suspend`**.

---

## 2. Kernel Log Errors Explained

### 2.1 `brcmf_cfg80211_reg_notifier: Firmware rejected country setting`

- **Code path**: [`cfg80211.c:8268-8309`](../../upstream/passport-kernel/drivers/net/wireless/broadcom/brcm80211/brcmfmac/cfg80211.c#L8268-L8309) → `brcmf_translate_country_code()` (`cfg80211.c:7989-8043`) → `of.c:26-38`.
- **What happens**: Because the DTS only sets `brcm,ccode-map-trivial` (and BCM4339 is not in `brmcf_use_iso3166_ccode_fallback()`, `cfg80211.c:7978-7986`, though `trivial_ccode_map` returns `true`), `brcmf_translate_country_code()` zeroes `ccreq` (`rev = 0`) and copies `alpha2` (`ID`) into `ccode`. Without a loaded CLM blob and with NVRAM `ccode=XV regrev=18`, BCM4339 firmware `6.38.9.13` rejects `ID` with `rev = 0` on `brcmf_fil_iovar_data_set(ifp, "country", &ccreq, sizeof(ccreq))`.
- **Effect**: Firmware stays on `XV/18` (`country 99`, 20 dBm EIRP cap across bands in `iw phy0 info`; `brcmf_setup_wiphybands()` is skipped at `cfg80211.c:8308`), and repeated `force-country-code` / framework regulatory updates trigger it again (also seen with `err = -5` in `boot74/dmesg.log:13060,13160` when the bus is down during suspend).

### 2.2 `brcmf_inetaddr_changed: fail to get arp ip table err:-52`

- **Code path**: [`core.c:999-1038`](../../upstream/passport-kernel/drivers/net/wireless/broadcom/brcm80211/brcmfmac/core.c#L999-L1038), [`core.c:96-126`](../../upstream/passport-kernel/drivers/net/wireless/broadcom/brcm80211/brcmfmac/core.c#L96-L126), [`fwil.c:118-122`](../../upstream/passport-kernel/drivers/net/wireless/broadcom/brcm80211/brcmfmac/fwil.c#L118-L122), [`cfg80211.c:7846`](../../upstream/passport-kernel/drivers/net/wireless/broadcom/brcm80211/brcmfmac/cfg80211.c#L7846).
- **What happens**:
  1. During interface bring-up (`brcmf_config_dongle()`, `cfg80211.c:7846`), `brcmfmac` calls `brcmf_configure_arp_nd_offload(ifp, true)`, which successfully sets `arp_ol = BRCMF_ARP_OL_AGENT | BRCMF_ARP_OL_PEER_AUTO_REPLY` (`0x09`) and `arpoe = 1`.
  2. When IPv4 is added, renewed, or flushed (`NETDEV_UP` / `NETDEV_DOWN`), `brcmf_inetaddr_changed()` queries `arpoe` (succeeds, so it continues!), queries `arp_hostip` to read the existing table, and firmware returns a negative `fwerr` (`BCME_UNSUPPORTED` / `BCME_NOTFOUND`), which `fwil.c:121` converts to **`-EBADE` (`-52`)**.
  3. `brcmf_inetaddr_changed()` aborts at `core.c:1037` **before ever adding `ifa->ifa_address` to `arp_hostip`**.
- **Effect**: Firmware ARP offload remains **enabled (`arpoe = 1`, `arp_ol = 0x09`) with an empty host IP table**. While the host sleeps or sits in `PM_FAST` power save, firmware either fails to auto-reply to ARP requests for the phone or swallows them instead of waking the host/forwarding cleanly, making the Mac see `Host is down` / dead `adb` over Wi-Fi.

---

## 3. Ranked Causes, Concrete Fixes, and Phone Tests

### Rank 1: Prototype NVRAM (`windermere3row_11`) Giving `-77` to `-85` dBm Signal
- **Cause**: `get-firmware.sh` defaults to `bcm_cfg_bcm4339_windermere3row_11.ini` (prototype `Sample NVRAM` identical to `ref-wseries/dev/wifi/bcm_cfg_bcm4339.ini`). Wrong antenna switch map (`swctrlmap*`), RX LNA/TR isolation (`rxgains*`), PA curves (`pa2ga0`, `pa5ga0`), or RSSI offset (`rssicorrnorm*`) leaves both 2.4 GHz and 5 GHz reading `-77` to `-85` dBm even near the router (`WIFI-2026-12-12.md`).
- **Concrete fix**:
  1. Under BB10, extract all `/base/lib/firmware/bcm/bcm_cfg_bcm4339_windermere*.ini` files and check `slog2info` / `pidin arg` for which `.ini` BB10 loads (likely `windermerena_10` or `windermerena_11` on SQW100-1).
  2. Replace `passport-firmware/brcm/brcmfmac4339-sdio.txt` on the FAT partition (and update `CKSUMS` if present) **and** re-run `fwcpio` (`android-install.sh`) with `NVRAM=<retail-variant>.ini` so the initrd probe gets the same file before `post-fs`.
- **Phone test**:
  ```sh
  iw dev wlan0 link
  iw dev wlan0 scan | grep -E "SSID:|signal:|freq:"
  ```
  Success: RSSI near the router improves above `-60` dBm and 5 GHz RX bitrate exceeds `6 Mbit/s`.

### Rank 2: Firmware Internal Roaming Engine (`roamoff=0`, `-75` dBm Trigger, `bcn_timeout=2`)
- **Cause**: In [`cfg80211.c:6921-6966`](../../upstream/passport-kernel/drivers/net/wireless/broadcom/brcm80211/brcmfmac/cfg80211.c#L6921-L6966) and [`cfg80211.h:25-26,92-93`](../../upstream/passport-kernel/drivers/net/wireless/broadcom/brcm80211/brcmfmac/cfg80211.h#L25-L26), `brcmf_roamoff` defaults to `0`:
  - `WL_ROAM_TRIGGER_LEVEL = -75` dBm (`WL_ROAM_DELTA = 20`): because Passport RSSI hovers at `-77..-85` dBm, firmware is **permanently below its roam trigger** and constantly runs off-channel roam scans / attempts handoffs.
  - `BRCMF_DEFAULT_BCN_TIMEOUT_ROAM_ON = 2` s (vs `4` s when `roamoff=1`), dropping the link on brief missed beacons during weak signal or off-channel scans.
- **Concrete fix**: Set **`roamoff=1`** when loading `brcmfmac`:
  - In `parts/02-boot-glue/init-wrapper:111`: change `modprobe brcmfmac` to `modprobe brcmfmac roamoff=1` (or pass `brcmfmac.roamoff=1` in DTB `chosen/bootargs`).
  - This disables firmware internal roaming (letting `wpa_supplicant` / Android handle roam decisions) and doubles `bcn_timeout` from `2` to `4` seconds.
- **Phone test**:
  ```sh
  cat /sys/module/brcmfmac/parameters/roamoff   # expect 1
  iw event -t
  ```
  Run a 30+ minute `ping` and `adb` session at `-78..-83` dBm and verify roam-induced disconnects stop.

### Rank 3: Framework Entry RSSI Filter + One-Shot `handover` Stopping Reconnect
- **Cause**: After a link drop, AOSP `WifiNetworkSelector` filters out saved BSSIDs weaker than `entry_rssi_threshold` (`-77` dBm 5 GHz / `-80` dBm 2.4 GHz stock; `-85` / `-88` dBm in [`PassportWifiOverlay`](rro/PassportWifiOverlay/res/values/config.xml)). `WIFI-2026-12-12.md` proved stock thresholds blocked every scan result (`No candidates`). Even with `PassportWifiOverlay` defined in source:
  - Its actual presence/activation on the built image is unverified (`REPORT.md:81`).
  - `WifiConnectivityManager` also temporarily blocklists/disables a BSSID after repeated association/L2 failures.
  - [`passport-net.sh`](bin/passport-net.sh#L335-L342) `handover` only runs once after `sys.boot_completed=1`, and on first import (`add-network` branch) does not fall back to `connect-network`.
- **Concrete fix**:
  1. Ensure `PassportWifiOverlay` is built and enabled in the Android image (`rro/PassportWifiOverlay`), or further tune `entry` / `bad` thresholds if Rank 1 NVRAM still leaves edge rooms weak.
  2. Fix `handover()` in `passport-net.sh` so first-boot `add-network` also checks connection after 20 s and sends `connect-network` if needed.
  3. For headless/`adb`-reliant debugging, use `handover=headless` in `wifi.txt` (keeps `nudge()` sending `SIGHUP` every 45 s if `operstate != up`), or investigate why `WifiConnectivityManager` stops retrying after `DISCONNECTED`.
- **Phone test**:
  ```sh
  cmd overlay list | grep -i passport
  dumpsys wifi | grep -E "threshold|No candidates|NetworkSelectionStatus|mWifiScore"
  iw dev wlan0 disconnect
  ```
  Confirm `PassportWifiOverlay` is `[x]` enabled and verify Android automatically re-associates within ~30 s after `iw dev wlan0 disconnect` without manual intervention.

### Rank 4: `s2idle` Suspend Disassociating `wlan0` (`keep-power-in-suspend` Missing)
- **Cause**: During `s2idle` (`boot74/dmesg.log:4432-4437`), [`brcmf_cfg80211_suspend()`](../../upstream/passport-kernel/drivers/net/wireless/broadcom/brcm80211/brcmfmac/cfg80211.c#L4303-L4320) checks `if (wowl == NULL)` and explicitly calls **`brcmf_link_down(vif, WLAN_REASON_UNSPECIFIED, true)`** + `brcmf_delay(500)` + `brcmf_set_mpc(ifp, 1)` (explaining the observed `529 ms` device suspend in `boot74` right alongside `bus is down`). Why `wowl` stays `NULL`/disabled:
  1. `&sdhc_3` in `qcom-msm8974pro-blackberry-passport.dts` lacks **`keep-power-in-suspend;`**, so `sdio_get_host_pm_caps()` lacks `MMC_PM_KEEP_POWER` (`drivers/mmc/core/host.c:374-375`, `bcmsdh.c:1160-1164`).
  2. [`wifi/wpa_supplicant_overlay.conf`](wifi/wpa_supplicant_overlay.conf) omits **`wowlan_triggers=any`** (present in `ref-wseries`), so `wpa_supplicant` does not configure WoWLAN triggers (`cfg80211.c:4322-4328` would otherwise keep the association alive and send 30 s null-data keepalives via `brcmf_keepalive_start(ifp, 30)`).
- **Concrete fix**:
  1. **Real fix**: Add `keep-power-in-suspend;` to `&sdhc_3` in `qcom-msm8974pro-blackberry-passport.dts`, verify TLMM GPIO 77 (`host-wake`) polarity (`EDGE_FALLING` vs `LEVEL_LOW` / wakeup capability), and add `wowlan_triggers=any` to `wpa_supplicant_overlay.conf`. Note: keeping `wlan0` associated across `s2idle` requires verifying `brcmfmac` + `sdhci-msm` do not wedge on resume.
  2. **Immediate workaround** during `adb` over Wi-Fi testing: hold a wakelock (`echo wifi_keepalive > /sys/power/wake_lock`) so the device stays out of `s2idle`.
- **Phone test**:
  ```sh
  iw phy0 wowlan show
  cat /sys/kernel/debug/mmc*/ios   # check host pm_caps / suspend state
  ```
  Test 10 min screen-off idle with and without a wakelock while tailing `dmesg` (`PM: suspend entry (s2idle)` / `bus is down`) and pinging from the Mac.

### Rank 5: Wi-Fi Power Save (`PM_FAST`) + Broken ARP Offload (`arpoe=1` with `err:-52`)
- **Cause**:
  - `brcmfmac` defaults to `cfg->pwr_save = true` (`PM_FAST`, `cfg80211.c:7831`). At `-80..-85` dBm, DTIM beacon misses during power-save doze increase frame loss and `adb` timeouts.
  - Meanwhile, `brcmf_configure_arp_nd_offload()` (`core.c:107-118`) leaves `arpoe=1` (`ARP_OL_AGENT | PEER_AUTO_REPLY`) turned on in firmware even though `arp_hostip` returns `-52` (`-EBADE`), leaving firmware's host-IP table unpopulated (`core.c:1033-1037`).
- **Concrete fix**:
  1. Disable power save during active debugging (`iw dev wlan0 set power_save off`) or set `wifi_idle_ms` / overlay hook after connect (note: keeping `PM_OFF` costs extra idle mA when screen is off).
  2. Patch `brcmfmac` (`core.c:111-136` or `core.c:1033-1038`) to disable `arpoe` (`brcmf_fil_iovar_int_set(ifp, "arpoe", 0)`) and `arp_ol = 0` when `arp_hostip` returns `-EBADE`, eliminating both the spurious error and half-configured ARP agent state (or test disabling `FEATURE_ARP` via `feature_disable` if mapped in `feature.c`).
- **Phone test**:
  ```sh
  iw dev wlan0 get power_save
  iw dev wlan0 set power_save off
  ```
  From the Mac, verify steady low-latency ICMP `ping` and `arp -a` / `ip neigh` reachability over 30 minutes idle.

### Rank 6: Missing `clm_blob` in `fwcpio.c` & `brcm,ccode-map-trivial` (`rev=0`) Country Rejection
- **Cause**: Even when `CLM=bcm_blob_bcm4339_windermerena.bin` is passed to `android-install.sh`, `fwcpio.c` never packs `brcmfmac4339-sdio.clm_blob` into the initrd where `brcmfmac` probes (`err=-2` in `boot66/dmesg.log:42405`). Separately, `brcm,ccode-map-trivial` forces `rev = 0`, which firmware `6.38.9.13` rejects (`cfg80211.c:8305`), locking the chip to `XV/18` (`country 99`, 20 dBm max on all bands). Lower priority for drops on channels already permitted by `XV` (e.g., ch 149), unless higher regulatory TX power or specific 5 GHz channels are blocked.
- **Concrete fix**:
  1. Update [`fwcpio.c`](../../upstream/Blackberry-10-Linux-Passport/launcher/fwcpio/fwcpio.c) (or pack via `mk-android-initrd.sh`) to include optional `lib/firmware/brcm/brcmfmac4339-sdio.clm_blob` so `brcmf_c_process_clm_blob()` succeeds at initrd probe (note: `TOTAL` size in `fwcpio.c` must remain sufficient for all 5 files).
  2. If `ID` with `rev = 0` is still rejected once the CLM blob loads, replace `brcm,ccode-map-trivial;` in DTS with an explicit `brcm,ccode-map = "ID-ID-<rev>", ...` matching BB10's CLM/SAR table revision.
- **Phone test**:
  ```sh
  dmesg | grep -iE "clm_blob|clmver|country|Firmware rejected"
  iw reg get
  iw phy0 info | grep -E "MHz|dBm|disabled|no IR"
  ```
  Success: no `err=-2` on `clm_blob`, `clmver` logged, no `Firmware rejected country setting`, and `iw reg get` / `phy#0` show target country limits.

### Rank 7: Supplicant Overlay & `boot_completed` Handover Race
- **Cause**: On subsequent boots (`wifi_on=1` saved in `/data`), Android's framework supplicant can start around `sys.boot_completed=1` close to `stop passport-wifi` (`DESIGN.md:155-157`), or `wpa_supplicant.conf` may be misconfigured if absent/modified on `/vendor`. Meanwhile, [`wifi/wpa_supplicant_overlay.conf`](wifi/wpa_supplicant_overlay.conf) disables PNO (`disable_scan_offload=1`) and P2P (`p2p_disabled=1`), which is correct, so scans depend on `wpa_supplicant`/framework timers.
- **Concrete fix**: Verify `/vendor/etc/wifi/wpa_supplicant.conf` and `/vendor/etc/wifi/wpa_supplicant_overlay.conf` are present in the built vendor image (`HANDOFF.md:121`), and add a brief guard/sync in `passport-net.sh handover` (wait for `passport-wifi` PID/HIDL teardown before `cmd wifi set-wifi-enabled enabled`).
- **Phone test**:
  ```sh
  ls -l /vendor/etc/wifi/
  logcat -b all | grep -iE "wpa_supplicant|SupplicantStaIface|passport-net|WifiConnectivity"
  ```
  Confirm clean single-instance supplicant startup across `sys.boot_completed=1`.

---

## 4. Not Verified on the Phone

Per [`AGENTS.md`](../../AGENTS.md) Rule 8, this analysis was performed **strictly offline on the Mac** (`adb`, `ssh`, `fastboot`, and network commands were not run):

- **Actual BB10 NVRAM and CLM variant**: Which `bcm_cfg_bcm4339_windermere*.ini` and `bcm_blob_bcm4339_*.bin` BB10 loads on SQW100-1, and the exact `regrev` for `ID` inside BB10's CLM/SAR files, were not read from BB10 on the phone.
- **Built image overlay status**: Whether `PassportWifiOverlay` and `/vendor/etc/wifi/wpa_supplicant.conf` are currently active on the running Android build was not checked live via `cmd overlay list` / `dumpsys wifi`.
- **Firmware `arpoe` and `s2idle` WoWLAN behavior**: Whether setting `arpoe=0` prevents `"Host is down"`, whether `keep-power-in-suspend;` + `wowlan_triggers=any` wakes cleanly via TLMM GPIO 77 (`IRQ_TYPE_EDGE_FALLING`), and whether `roamoff=1` eliminates disconnects on `6.38.9.13` are verified in kernel source only and not yet tested on hardware.
