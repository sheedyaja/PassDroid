# Part 00 runbook: root the Passport from the Mac

For this phone: SQW100-1, OS 10.3.3.3216 (software release 10.3.3.2137), not rooted, power and volume buttons dead, battery
can be disconnected by the user. For this Mac: Apple silicon, Homebrew `libusb` 1.0.30 and `lzo`
2.10 already installed (checked 2026-12-10), about 14 GB of free disk.

The user runs every step. An agent does not download the kit or the firmware, does not run
`bb10mt`, and does not contact the phone (AGENTS.md rule 1). Paste output back to the agent if
you want it read; leave out the PIN, IMEI, serial number and passcode.

Sources: AutoRoot v4 page (bb10.root.sx/blog/autoroot-v4), the `bb10mt` README
(github.com/bb10root/bb10mt), and the rooting records in
`upstream/bb2droid/docs/install.md` ("A rooted phone", done once on a Classic from an Apple
silicon Mac) and `upstream/Blackberry-10-Linux-Passport/launcher/README.md` ("Root shell on
BlackBerry 10", done on a Passport from Windows). Nobody is recorded as having flashed a Passport
from a Mac. Where this runbook and the tool's own `--help` differ, the tool wins.

## What this does to the phone

- Erases it: contacts, messages, accounts, apps. Copy off anything you want first.
- Reinstalls OS 10.3.3.3216 (the build it already runs), rooted, with an SSH server that accepts your key.
- A flash that fails can leave a phone that does not boot. The way back is flashing the stock
  signed image the same way (step 9). Your hand reset is disconnecting the battery.

## Stop conditions

Stop and ask before going on if any of these happens:

- `bb10mt info` reports a hardware ID other than `87002C0A`.
- The loader is sent but the phone just boots BB10 as usual (the loader did not start).
- Anything suggests using `bb10mt nuke`. Never use it, and never anything that writes boot areas
  or modem calibration data.
- The battery is below about 50 %.

## 0. Before you start

- [ ] Back up what you want from the phone.
- [ ] Know the device passcode, if one is set. The boot ROM asks for it and allows ten attempts.
- [ ] Charge the phone above 50 %.
- [ ] Confirm the battery trick: disconnect the battery, reconnect it without a cable. Note
      whether the phone stays off (expected) or starts. Then plug in the cable and confirm it
      starts.

## The kit as downloaded (checked 2026-12-10)

`autoroot_v4.zip`, 23921140 bytes, SHA-256
`151f9f0f86d3083bdec3f87115a69bb04d924f3e61697d58d8a7ee85d1a7191a`, from
`https://bb10.root.sx/blog/autoroot-v4/autoroot_v4.zip`. It holds `bb10mt_aarch64_darwin` (the
Apple silicon Mac build used below), `bb10mt_x64_darwin`, `bb10mt` (not the Mac build),
`bb10mt.exe`, `bb10mt.ini` (has `87002c0a=LDR_77` on line 102), `loaders.dat`, `loaders.ini`,
`cap.exe`, `patch.txt` and `patchdata/`. There is no default private key file in it.

In this version `patch.txt` pushes the whole `patchdata/var` folder onto the phone
(`push "patchdata/var" "/var"`) and already sets the SSH file permissions. So the kit's
`authorized_keys2` and its 2015 host key are flashed unless you overwrite those files in
`patchdata/var/etc/ssh/`. There are no lines to uncomment.

## 1. Work folder

```bash
mkdir -p ~/passport-root && cd ~/passport-root
```

## 2. Get the two downloads yourself

- **AutoRoot v4 kit:** `autoroot_v4.zip`, linked at the bottom of
  `https://bb10.root.sx/blog/autoroot-v4`. Unpack it into `~/passport-root/autoroot`. It should
  contain the Apple silicon macOS build of `bb10mt`, `patch.txt`, `patchdata/`, `bb10mt.ini` and
  loader data. If its layout differs, follow the kit's own notes.
- **Stock autoloader:** the official BlackBerry autoloader for the Passport SQW100-1, OS
  10.3.3.3216. It is a Windows `.exe` of roughly 2 GB; it is only used as input here, never run.
  Check its size and, if the source publishes one, its checksum.

macOS will quarantine the downloaded tool. Clear that for the one binary only:

```bash
mkdir -p ~/passport-root/autoroot && unzip -q ~/passport-root/autoroot_v4.zip -d ~/passport-root/autoroot
```

```bash
xattr -dr com.apple.quarantine ~/passport-root/autoroot && chmod +x ~/passport-root/autoroot/bb10mt_aarch64_darwin
```

## 3. Check the tool runs

```bash
cd ~/passport-root/autoroot
```

```bash
DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib ./bb10mt_aarch64_darwin --version
```

```bash
DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib ./bb10mt_aarch64_darwin --help-complete > ../bb10mt-help.txt
```

Read `bb10mt-help.txt` for the exact `batch`, `info` and `flash` options of your version.

Check the loader entry for this phone. Expected: `87002c0a=LDR_77`.

```bash
grep -i 87002c0a bb10mt.ini
```

## 4. Replace the kit's SSH keys (do not skip)

The kit ships a private key that everyone has, and a public host key. A phone flashed with them
accepts root logins from anyone on the same network.

Make your own RSA key pair (BB10's SSH server is from 2015 and needs RSA):

```bash
ssh-keygen -t rsa -b 4096 -f ~/.ssh/passport_rsa -C passport
```

Make a new host key for the phone:

```bash
ssh-keygen -t rsa -b 2048 -N "" -f ~/passport-root/ssh_host_rsa_key -C passport-host
```

Put them into the kit:

```bash
cp ~/.ssh/passport_rsa.pub patchdata/var/etc/ssh/authorized_keys2
```

```bash
cp ~/passport-root/ssh_host_rsa_key ~/passport-root/ssh_host_rsa_key.pub patchdata/var/etc/ssh/
```

This kit's `patch.txt` already pushes `patchdata/var` and sets the permissions, so there is
nothing to uncomment. Leave `patch.txt` as it is: `use.root` and `use.sshd` on, `use.berrycore`
off, `sys.appworld` not removed (AutoRoot needs it).

Check that the kit's default key is gone from what will be pushed:

```bash
cat patchdata/var/etc/ssh/authorized_keys2
```

It must show only your key (comment `passport`). Then check the host key is the new one (comment
`passport-host`, not dated 2015):

```bash
cat patchdata/var/etc/ssh/ssh_host_rsa_key.pub
```

## 5. Build the patched image

Needs several GB free. Replace the file name with your autoloader's.

```bash
DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib ./bb10mt_aarch64_darwin batch -i ~/passport-root/<autoloader>.exe -s patch.txt -o ~/passport-root/out
```

In `~/passport-root/out` expect, among others, a patched OS image ending `.0.unsigned`, a stock
radio image ending `.1.signed`, and the stock OS image ending `.0.signed` (keep that one: it is
the way back). The `_os.exe` and `_radio.exe` files are the Windows flashers and are not used.

```bash
ls -l ~/passport-root/out
```

```bash
shasum -a 256 ~/passport-root/out/*signed > ~/passport-root/out-sha256.txt
```

## 6. Connect and identify, read-only

Order matters, as recorded on the Classic:

1. Disconnect the battery so the phone is off. Reconnect it. Leave the cable unplugged.
2. Start the tool. `script` gives it a terminal so it prints as it goes:

```bash
script -q -t 0 ~/passport-root/info.log env DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib ./bb10mt_aarch64_darwin info
```

3. Plug the cable into the phone. It starts by itself; the tool should catch it in the boot ROM
   and ask for the passcode if one is set.

Check the output: model SQW100-1, hardware ID `87002C0A`, and which loader it used. If the tool
never sees the phone, try another USB port (a port can get stuck with `LIBUSB_ERROR_IO`), then
`bb10mt loader`, which probes the loaders. If no loader starts, stop: the Classic needed a loader
extracted from the official autoloader with `bb10mt autoloader loaders` and placed in a
`loaders/` folder as `loader_<HARDWARE ID>-00.bin`; do that with help, not by guessing.

## 7. Flash

Same connecting order as step 6: phone off, tool started, then the cable. OS image first, then
the radio. Check the option names against your `bb10mt-help.txt` first.

```bash
script -q -t 0 ~/passport-root/flash.log env DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib ./bb10mt_aarch64_darwin flash -i ~/passport-root/out/<name>.0.unsigned,~/passport-root/out/<name>.1.signed
```

Expected for each file: `Send signature`, `Done`, then `Rebooting phone...`. About four minutes
on the Classic. Do not unplug while it writes.

## 8. After the flash

Done 2026-12-10: flash of `.0.unsigned` + `.1.signed` reported Done for both (second attempt; the
first failed three times sending the RAM loader with USB read/write errors before writing anything).
User data was kept (no setup screens). OS 10.3.3.3216, SSH root works, host key fingerprint matches
`passport-host`. Restart check done the same day: after battery out/in and cable start, root SSH answered over
USB networking (BB10 appears as a USB network device on macOS without drivers; Mac 169.254.0.2,
phone 169.254.0.1) before Wi-Fi had reconnected.

- The phone boots to the BB10 home screen, wiped, on 10.3.3.3216. Check Settings, About.
- Join Wi-Fi. Give AutoRoot about four minutes. On the Classic, root SSH only came up after a
  later restart once BlackBerry World had been opened once; open it if SSH does not answer.
- Find the phone's address in Settings, About, Network, then:

```bash
ssh -c aes128-ctr -m hmac-sha1 -o HostKeyAlgorithms=+ssh-rsa -o PubkeyAcceptedAlgorithms=+ssh-rsa -i ~/.ssh/passport_rsa root@<phone address>
# Without -c aes128-ctr the phone's OpenSSH_6.2 QNX_Secure_Shell-20130711 picks aes128-gcm and
# drops the connection during key exchange (seen 2026-12-10). The coreutils `id` is absent; use $USER.
```

- In that session, confirm root:

```bash
touch /var/rootdata/x && rm /var/rootdata/x && echo root-ok
```

- Restart the phone once (battery, then cable) and confirm SSH comes back.

## 9. The way back to stock

Flash `<name>.0.signed` and `<name>.1.signed` the same way as step 7. Not done by either
upstream project on their phones; recorded as the intended path only.

## 10. Then: Passport Linux

Do not launch Linux yet on this phone with the stock settings. Upstream's normal boot turns the
deadman off and relies on a power-button hold if Linux hangs. Until part 02's always-armed
deadman exists, the first launches use the development boot (`kx.test=1`: deadman 600 s, 40 minute
run limit; `upstream/Blackberry-10-Linux-Passport/launcher/docs/debugging.md`, "Test-boot
mode"), or you accept disconnecting the battery after a hang. Install steps:
`upstream/Blackberry-10-Linux-Passport/launcher/docs/install.md`.

## Record for the report

Write into `parts/00-baseline/REPORT.md`: date, tool version, loader used, whether each step
matched this runbook, anything that differed. No PIN, IMEI, serial number, passcode or keys.
