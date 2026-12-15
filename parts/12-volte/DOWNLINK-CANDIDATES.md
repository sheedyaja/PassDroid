# BAM-DMUX Downlink Candidates (RX = 0 on BlackBerry Passport)

Analysis done on the Mac only (read-only inspection of `DATA-PATH.md`, `passport-bamdmux.c`,
`passport-qmux.c`, `q20-ril.c`, bb2droid patches, and local BB10 10.3.3 Passport radio libraries
and firmware images kept outside git). Nothing was run on the phone or over the network; nothing
below is verified on the phone.

## Evidence Baseline (`DATA-PATH.md` step 6b run 6 vs BB10)

What already works in step 6b run 6:
- **A2 BAM + SMSM handshake**: A2 powered and held (`hold_power=1`), no modem RESET, SFR unchanged.
- **Control plane (`DATA5_CNTL` -> `/dev/smdcntl0`)**: `WDS 0x0020` starts the call; `WDS 0x002D`
  returns a valid IPv4 `/30`, gateway, DNS, and MTU 1500.
- **Downlink BAM pipe 5 works for small control frames**: 4 QMAP flow-control frames (DMUX cmd 5,
  len 20) arrived on **channel 0** (`flow enable`, `flow disable`, `flow disable`, `flow enable`).
- **Uplink BAM pipe 4 works for both cmd 5 and cmd 0**: QMAP ACKs stopped modem retries; uplink
  `CMD_DATA` frames on channel 0 reached the modem's QoS parser (non-zero `flow_id` caused a 9 ms
  exception in run 4; `flow_id=0` survived and 3 ms later triggered `QMAP flow disable` -> 127 ms
  later `QMAP flow enable`, consistent with LTE RRC/DRB wake-up).
- **Failure**: `RX = 0` data frames on channels 0..7 (no `downlink frame`, no `Data for inactive
  channel`, no `Invalid magic`, no `unknown command`, no `Data larger than buffer`), and pings get
  no reply.

What BB10's Passport radio stack actually does (local BB10 10.3.3 libraries, not in git):
- **Port pairing** (`rmnet_v3.conf`, `libqmux_io_platform_v3_bf.so`): `rmnet0` = `DATA5_CNTL` <->
  BAM-DMUX channel 0 (10 ports `DATA5..9_CNTL`, `DATA12..16_CNTL` <-> DMUX channels `0..7, 10, 11`),
  Single Port Dual IP (`iface dual rmnet0`), `qos_enabled`, `flow_control Both`.
- **Port format setup** (`librmnet_v3.so` `ControlPathQMI::Init`/`OnModemUp`, `libqmux_server_v3.so`):
  1. `WDA 0x002B` (`QMI_WDA_SET_QMAP_SETTINGS`): TLV `0x10` = `1` (in-band QMAP flow control on).
  2. `CTL 0x0026` (`QMI_CTL_SET_DATA_FORMAT`): TLV `0x01` = `1` (QoS header on), TLV `0x10` = `0x0002` (raw IP).
- **Call bring-up** (`libdsapi_v3.so` `dsqmhllif_init_qmi_services` / `dsqmhllif_start_network_cmd`):
  1. `WDS 0x004D` (`SET_CLIENT_IP_FAMILY_PREF`): TLV `0x01` = `0x04` (IPv4) **before** `WDS 0x0020`.
  2. `QOS 0x002D` (`SET_CLIENT_IP_PREF`), `WDS 0x0001` / `QOS 0x0001` (event reports), `WDS 0xFFF2` (route lookup).
  3. `WDS 0x0020` (`START_NETWORK_INTERFACE`) with tech pref (`0x30`), ext tech pref (`0x34`),
     profile index (`0x31`), IP family (`0x19`), and call type (`0x35`).
- **BAM-DMUX framing** (`libsmd_bam_asic_BF.so`, `libdevnp-msm_v3.so`):
  - `smd_bam_stream_open()` sends **`BAM_DMUX_CMD_OPEN_NO_A2_PC` (`cmd = 4`)** on channel 0.
  - RX buffers are 2048 bytes (`0x800`), matching `BAM_DMUX_BUFFER_SIZE`.
  - Downlink `CMD_DATA` (`cmd = 0`) is raw IP (checks `data[0] >> 4 == 4 || 6` directly; no QMAP
    data header and no downlink QoS header). Uplink `CMD_DATA` prepends the 6-byte QoS header
    (`01 00 <flow_id LE32>`, `0` for default bearer) with DMUX `pad = 0`, `signal = 0`.

## Recommended First Read-Only Split Test (Before Changing Modem State)

Before testing writes, one read-only QMI query during an active data call immediately splits
"modem dropped/never sent uplink to LTE" from "LTE replied but modem dropped/misrouted downlink":
- **`QMI_WDS` (`0x01`), `0x0024` (`WDS_GET_PKT_STATISTICS`)**:
  - Request TLV `0x01` (`uint32` LE, 4 bytes): `0x000003FF` (all 10 TX/RX ok/err/overflow/bytes/dropped masks).
  - Response TLVs: `0x10` TX_OK (`u32`), `0x11` RX_OK (`u32`), `0x12` TX_ERR (`u32`), `0x13` RX_ERR (`u32`),
    `0x14` TX_OFL (`u32`), `0x15` RX_OFL (`u32`), `0x19` TX_BYTES (`u64`), `0x1A` RX_BYTES (`u64`),
    `0x1D` TX_DROPPED (`u32`), `0x1E` RX_DROPPED (`u32`).
- **`QMI_WDA` (`0x1A`), `0x0021` (`WDA_GET_DATA_FORMAT`)** (already allowed in `passport-qmux.ko`):
  - Empty request; hex-dump **all** returned TLVs `0x10..0x19` (currently `q20-ril.c` ignores `0x12..0x19`).
- **`QMI_WDA` (`0x1A`), `0x0024` (`WDA_PACKET_FILTER_GET_STATE`)** and **`0x002C` (`WDA_GET_QMAP_SETTINGS`)**:
  - Empty requests; check whether a restrictive packet filter is enabled and confirm in-band FC state.

---

## Ranked Candidates (Most Likely First)

### 1. Missing DMUX Channel Open from Apps (`BAM_DMUX_CMD_OPEN_NO_A2_PC`, cmd 4)

- **Service / Transport**: A2 BAM-DMUX in-band control header (not QMI).
- **Message ID**: DMUX `cmd = 4` (`BAM_DMUX_CMD_OPEN_NO_A2_PC`).
- **Exact fields and values**: 8-byte `struct bam_dmux_hdr` (no payload):
  - `magic` (`u16` LE) = `0x33fc` (`fc 33`)
  - `signal` (`u8`) = `0x00`
  - `cmd` (`u8`) = `0x04` (`BAM_DMUX_CMD_OPEN_NO_A2_PC`)
  - `pad` (`u8`) = `0x00`
  - `ch` (`u8`) = `0x00` (channel 0 = `rmnet0`)
  - `len` (`u16` LE) = `0x0000`
- **Why it fits the evidence**:
  - Step 6b run 6 loaded `passport-bamdmux.ko` with `open_cmd=0` (`assume_open=1`), so our driver
    **never sent an OPEN** for channel 0.
  - Both BB10 (`libsmd_bam_asic_BF.so` `smd_bam_stream_open`) and bb2droid's working driver
    (`board-q20-bamdmux.c`, patch 0118) send `cmd = 4` (`OPEN_NO_A2_PC`) on channel 0 when bringing
    the interface up.
  - `open_cmd` was disabled after Step 6, where `open_cmd=1` (`OPEN` with A2 PC enabled) was used
    before `qmap_ack` existed; Step 6b runs 1–2 later proved that reset was caused by un-ACKed QMAP
    cmd 5, not by `OPEN`. `open_cmd=4` has **never been tested** together with `qmap_ack=1, tx_pad=0,
    qos_mark=0, hold_power=1`.
  - Before hand-off, BB10 ran with Mobile Network OFF and ran `smd_bam_unmount()`, and Linux's
    `bam_dma` reset the A2 BAM. On Qualcomm's modem DMUX layer, downlink `CMD_DATA` delivery can stay
    gated until the peer marks channel 0 locally open, even while control-plane QMAP cmd 5 flows.
- **Cheap phone test**:
  - Zero code changes needed (`passport-bamdmux.ko` already exposes `open_cmd`).
  - Load with `insmod passport-bamdmux.ko attach=1 assume_open=1 power_test=1 open_cmd=4`, run the
    existing `step6b.sh` sequence, confirm `send command 4 on channel 0` in `dmesg`, and test
    `ping -I rmnet0 -c 3 <DNS from WDS 0x2D>` plus `/sys/class/net/rmnet0/statistics/rx_packets`.

---

### 2. Data Format / Aggregation / QoS Header Format Mismatch (`WDA_SET_DATA_FORMAT` / `CTL_SET_DATA_FORMAT` / `WDA_SET_QMAP_SETTINGS`)

- **QMI Service & Message IDs**:
  - **Inspect first**: `QMI_WDA` (`0x1A`), `0x0021` (`WDA_GET_DATA_FORMAT`, already allowed) and `0x002C` (`WDA_GET_QMAP_SETTINGS`).
  - **Set (WDA, full control)**: `QMI_WDA` (`0x1A`), `0x0020` (`WDA_SET_DATA_FORMAT`).
  - **Set (BB10 method)**: `QMI_CTL` (`0x00`), `0x0026` (`CTL_SET_DATA_FORMAT`).
  - **Optional FC toggle**: `QMI_WDA` (`0x1A`), `0x002B` (`WDA_SET_QMAP_SETTINGS`).
- **Exact TLVs and values** (verified against Passport `libqmi_wda.so` IDL and `libqmux_server_v3.so`):
  - `WDA 0x0020` (`WDA_SET_DATA_FORMAT`):
    - TLV `0x10` (`u8`, 1 B): `qos_format` = `0x00` (QoS header off — cleanest test) or `0x01` (QoS header on, as BB10).
    - TLV `0x11` (`u32` LE, 4 B): `link_prot` = `0x00000002` (Raw IP; `1` = 802.3 Ethernet).
    - TLV `0x12` (`u32` LE, 4 B): `ul_data_aggregation_protocol` = `0x00000000` (disabled; `5` = QMAP).
    - TLV `0x13` (`u32` LE, 4 B): `dl_data_aggregation_protocol` = `0x00000000` (disabled; `5` = QMAP).
    - TLV `0x15` (`u32` LE, 4 B): `dl_data_aggregation_max_datagrams` = `0x00000001` (omit or `1` when agg=0).
    - TLV `0x16` (`u32` LE, 4 B): `dl_data_aggregation_max_size` = `0x00000800` (2048 B, matching `BAM_DMUX_BUFFER_SIZE`).
    - TLV `0x18` (`u32` LE, 4 B): `qos_header_format` = `0x00000001` (6-byte QoS header; `2` = 8-byte QoS header; only relevant if TLV `0x10` = `1`).
    - *(TLV `0x17` `ep_id` is optional on QMUX `DATA5_CNTL` and omitted by BB10.)*
  - `CTL 0x0026` (`CTL_SET_DATA_FORMAT`, what BB10 `librmnet_v3.so` actually sends):
    - TLV `0x01` (`u8`, 1 B): `qos_format` = `0x01` (or `0x00`).
    - TLV `0x10` (`u16` LE, 2 B): `link_prot` = `0x0002` (IP mode).
  - `WDA 0x002B` (`WDA_SET_QMAP_SETTINGS`):
    - TLV `0x10` (`u8`, 1 B): `in_band_flow_control` = `0x00` (off) or `0x01` (on, as BB10).
- **Why it fits the evidence**:
  - `q20-ril.c` calls `WDA 0x0021` (`GET_DATA_FORMAT`) and checks **only** TLV `0x10` (QoS on/off)
    and TLV `0x11` (link protocol). It never reads or logs TLVs `0x12` (UL agg), `0x13` (DL agg),
    `0x15`/`0x16` (DL agg limits), or `0x19` (QoS header format: 6-byte vs 8-byte), and never sends
    `WDA 0x0020` or `CTL 0x0026`.
  - Two failure modes produce the exact run 6 symptoms (`QMAP cmd 5` works, UL doesn't crash, `RX=0`):
    1. If `qos_header_format` (`WDA 0x0021` resp TLV `0x19`) is `2` (8-byte) while we prepend 6
       bytes, the modem strips 8 bytes and corrupts the first 2 bytes of every uplink IPv4 header,
       so the network drops every uplink packet and never replies.
    2. If DL aggregation (`TLV 0x13 != 0`) or a `dl_max_size > 2048` is configured on `DATA5_CNTL`,
       downlink framing/buffering mismatches `passport-bamdmux`'s 2 KiB non-aggregated RX path.
  - Setting `WDA 0x0020` with `qos=0, link_prot=2, ul_agg=0, dl_agg=0` (and letting `q20-ril -l auto`
    turn QoS header off on `rmnet0`) removes both QoS header length and aggregation variables in one
    non-persistent step.
- **Cheap phone test**:
  1. **Read-only first (no kernel change)**: extend `qmuxq` to send `WDA 0x0021` on `/dev/smdcntl0`
     and print all returned TLVs (`0x10..0x19`) in hex.
  2. **Write test (non-persistent, forgotten on modem restart)**: allow `WDA 0x0020` (TLVs `0x10..0x16, 0x18`)
     under `allow_wds=1` in `passport-qmux.c`, send `0x10=0, 0x11=2, 0x12=0, 0x13=0` before `WDS 0x0020`,
     start the call with `q20-ril -l auto` (confirm `QoS header off`), and check `WDS 0x0024` + `ping`.

---

### 3. Missing `WDS_SET_CLIENT_IP_FAMILY_PREF` (`0x01` / `0x004D`) on Single Port Dual IP

- **QMI Service**: `QMI_WDS` (`0x01`)
- **Message ID**: `0x004D` (`QMI_WDS_SET_CLIENT_IP_FAMILY_PREF`)
- **Exact TLVs and values**:
  - TLV `0x01` (`u8`, 1 B, mandatory): `ip_preference` = `0x04` (IPv4; `0x06` = IPv6).
- **Why it fits the evidence**:
  - BB10's `rmnet_v3.conf` configures `DATA5_CNTL` / channel 0 as **Single Port Dual IP (SPDI)**
    (`iface dual rmnet0`), and `libdsapi_v3.so` (`dsqmhllif_init_qmi_services`) **always** sends
    `WDS 0x004D` (`0x01 = 0x04`) right after allocating the WDS client, before `WDS 0x0020`.
  - `q20-ril.c` never sends `WDS 0x004D`; it only includes TLV `0x19 = 4` in `WDS 0x0020`.
  - Lower probability than Candidates 1–2 because `WDS 0x002D` did return IPv4 runtime settings and
    QMAP flow enable fired on channel 0, but on SPDI ports omitting client-level IP family binding
    diverges directly from BB10 and can leave the IPv4 RmNet binding incomplete.
- **Cheap phone test**:
  - **No kernel change needed**: `passport-qmux.c` already allows `{ QMI_WDS, 0x004D, PQ_OPT_WDS, "\x01", "\x01" }`
    when `allow_wds=1`.
  - Add one `WDS 0x004D` (`01 01 00 04`) call on `c_wds` before `WDS 0x0020` (in a small test tool
    or `q20-ril.c`) and retest `WDS 0x0024` + `ping`.

---

### 4. Restrictive WDA Downlink Packet Filter Left Enabled (`WDA_PACKET_FILTER_*`)

- **QMI Service**: `QMI_WDA` (`0x1A`)
- **Message IDs**:
  - Read: `0x0024` (`WDA_PACKET_FILTER_GET_STATE`), `0x0027` (`WDA_PACKET_FILTER_GET_RULE_HANDLES`).
  - Write (if enabled): `0x0023` (`WDA_PACKET_FILTER_DISABLE`).
- **Exact TLVs and values** (verified in Passport `libqmi_wda.so` IDL and `qdsp6sw.mbn`):
  - `0x0024` request: empty (or optional TLV `0x10` `u8`). Response: TLV `0x10` (`u8`)
    `filter_is_restrictive` (`0` = disabled/permissive, `1` = restrictive), TLV `0x11` (`u8`) `ips_id`.
  - `0x0023` request: empty (or optional TLV `0x10` `u8` `filter_id` = `0x00`).
- **Why it fits the evidence**:
  - The Passport modem implements the full `qmi_wdai_packet_filter_*` suite (`0x0022..0x0028`),
    used on mobile OSes to drop unwanted downlink packets during AP suspend.
  - If BB10 left a restrictive packet filter enabled on `DATA5_CNTL` before hand-off, **uplink and
    QMAP flow control work normally while the modem silently drops all unmatched downlink IP packets**
    before A2 BAM-DMUX (`RX = 0`).
- **Cheap phone test**:
  - Add read-only `WDA 0x0024` and `0x0027` to `passport-qmux.c`'s read allow-list and query them on
    `/dev/smdcntl0`. Only if `WDA 0x0024` reports active/restrictive filtering, allow and send
    `WDA 0x0023` (`PACKET_FILTER_DISABLE`) and retry `ping`.

---

### 5. `WDS_START_NETWORK_INTERFACE` (`0x0020`) TLVs, Profile/Port Reservation, or `WDS_BIND_DATA_PORT` (`0x0089`)

- **QMI Service**: `QMI_WDS` (`0x01`)
- **Message IDs & exact TLVs**:
  - `0x0020` (`WDS_START_NETWORK_INTERFACE`) — TLVs BB10 (`dsqmhllif_start_network_cmd` / `qmi_wds_start_nw_if`)
    sends that `q20-ril.c` omits:
    - TLV `0x30` (`u8`, 1 B): `technology_preference` = `0x01` (3GPP).
    - TLV `0x34` (`u16` LE, 2 B): `ext_technology_preference` = `0x8004` (3GPP/LTE) or `0x7FFF` (auto).
    - TLV `0x35` (`u8`, 1 B): `call_type` = `0x01` (embedded; `0x00` = laptop).
    - Plus `q20-ril.c`'s existing TLV `0x31` (`u8`, `profile_index_3gpp`) or `0x14` (APN) and `0x19` (`0x04` IPv4).
  - `0x0089` (`WDS_BIND_DATA_PORT`, confirmed in Passport `libqmi_wds.so` and `qdsp6sw.mbn`, though
    BB10 does **not** call it on `DATA5_CNTL`):
    - TLV `0x01` (`u16` LE, 2 B, mandatory): `data_port` = `0x0E05` (`SIO_PORT_SMD_DATA5`).
- **Why it fits the evidence**:
  - In BB10's `rmnet_v3.conf`, `rmnet0` (`DATA5_CNTL`, ch 0) is reserved for `3gpp_prof=2`, whereas
    `rmnet7` (`DATA14_CNTL`, ch 7) is reserved for `3gpp_prof=1` (often the initial LTE attach profile).
    Also, `passport-bamdmux.c` only registers channels `0..7` and silently drops `hdr->ch >= 8` at
    `dev_dbg` (whereas BB10 also uses DMUX channels `10` and `11` for `rmnet8`/`rmnet9`).
  - Less likely to be the primary cause because `QMAP flow enable/disable` arrived specifically on
    **channel 0** in lockstep with `WDS 0x0020` and our first UL packet on channel 0 — proving the
    call is attached to channel 0 — and BB10 itself does not call `WDS 0x0089`.
- **Cheap phone test**:
  1. Read-only (already allowed): query `WDS 0x002A` (profile list), `0x002B` (profile settings),
     and `0x0049` (default profile) to verify which 3GPP profile `q20-ril` selected on `DATA5_CNTL`.
  2. Change `dev_dbg(dmux->dev, "Unsupported channel: %u\n", hdr->ch)` in `passport-bamdmux.c` to
     `dev_warn_ratelimited` so any downlink on channels `>= 8` cannot be silently hidden.
  3. Only if `WDS 0x0024` shows the call is not routing to ch 0, try adding `0x30=0x01, 0x35=0x01`
     to `WDS 0x0020` (or test `WDS 0x0089` with `0x01=0x0E05`).

---

### 6. Data-Plane Flow Handling / Carrier Probe Target (Non-QMI Sanity Check)

- **Component**: `passport-bamdmux.c` + test script (`step6b.sh`).
- **Details**:
  - `passport-bamdmux.c` currently only **logs** QMAP `flow disable` / `flow enable` without calling
    `netif_stop_queue()` / `netif_wake_queue()`, so run 6 sent uplink frames 2 and 3 while flow was
    disabled (pings ran 30 s later, after `flow enable`, so this is unlikely to explain 0/3 pings,
    but worth honouring once downlink works).
  - `step6b.sh` only pinged `8.8.8.8`; some mobile carriers drop ICMP to public IPs or require testing
    the call's gateway/DNS or UDP port 53 (though Android's own connectivity probes also got 0 RX).
- **Cheap phone test**:
  - Check `/proc/interrupts` for `fc834000.dma-controller` (GIC SPI 29) before and after sending
    `ping -I rmnet0 -c 3 <DNS from WDS 0x2D>`, `ping -I rmnet0 -c 3 <gateway from WDS 0x2D>`, and a
    UDP DNS query to `<DNS from WDS 0x2D>:53`, paired with `WDS 0x0024` before and after.

---

## Ruled Out / Not Present on This Modem (Do Not Spend Phone Time On)

1. **`QMI_WDS` (`0x01`), `0x00A2` (`WDS_BIND_MUX_DATA_PORT`) and QMAP mux ID mapping**:
   - **Absent from this modem's WDS 1.36**. Passport's `libqmi_wds.so` IDL table (100 requests) ends at
     `0x00A0` (`0x00A2` does not exist), and `qdsp6sw.mbn` has zero `bind_mux` references.
   - `rmnet_v3.conf` and `libdevnp-msm_v3.so` confirm BB10 does **not** use QMAP data multiplexing
     (no 4-byte QMAP data header, no mux IDs): it pairs 10 dedicated BAM-DMUX channels (`0..7, 10, 11`)
     1:1 with `DATA5..9_CNTL` / `DATA12..16_CNTL`, and uses QMAP **only** for in-band flow control
     (`DMUX cmd 5`, enabled by `WDA 0x002B`).
2. **`QMI_DPM` (`0x2F`), `0x0020` (`DPM_OPEN_PORT`)**:
   - **Service does not exist on this modem**. Boot 31 CTL Get Version Info (`FINDINGS.md`) lists
     services `0x00..0x2B` (no `0x2F`), no BB10 radio library references DPM open, and `qdsp6sw.mbn`
     has no `dpm_open`. DPM is used on IPA-based modems, not MSM8974 A2 BAM-DMUX.
