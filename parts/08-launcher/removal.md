<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Removing Android (part 08)

How to take the Android part off a Passport while keeping Passport Linux (Debian) working, or as the first step of
removing everything. The list comes from reading this part's scripts; **no command below has been run on a phone.**
To remove Passport Linux itself afterwards, follow upstream's `launcher/docs/removing.md`.

## Get back to BB10 first

- Android running: reboot or power off from Android. `mb-end-android` (part 02) ends Android and BB10 is back about
  100 seconds later.
- Android hung, or the screen stays dark: wait. The hand-off driver's deadman is armed in every Android boot, and the
  boot budget stops the pings of a boot that never completes, so the phone returns to BB10 by itself (at most about
  20 minutes plus 100 seconds with the default budget). No key is needed, and this phone's keys are dead anyway. Only
  if it has not come back after half an hour: disconnect the battery (HANDOFF.md).

## On BB10 (root shell: Term49, then `u_root`)

Check each path with `ls` first.

1. The Android staged set and its run files (`zImage`, `initrd.xz` with this phone's firmware in front,
   `android.dtb`, `sums.txt`, `run.dtb`, `dry.txt`, `go.txt`, the one-boot copies `q*`, `z*`, `h*`, and the optional
   `android-fetch.py`, `images.conf`):

       rm -rf /var/rootdata/linux/android

2. The Android launch script and its log:

       rm -f /var/rootdata/linux/android-go.sh /var/rootdata/linux/android-go-last.log

3. The helper. `android-install.sh` replaced `/var/rootdata/linux/linux-helper.sh` and
   `/var/addons/passport-linux/init/start.sh` with this part's two-system helper. Its Debian requests behave exactly
   like upstream's, so it may stay. To go back to upstream's file, run upstream's `install.sh` again from the Passport
   Linux kit (it copies its own helper), or copy it by hand:

       cp /var/rootdata/linux/linux-helper.sh /var/rootdata/linux/linux-helper.sh.ours   # optional backup
       cp <Passport Linux kit>/linux-helper.sh /var/rootdata/linux/linux-helper.sh
       cp <Passport Linux kit>/linux-helper.sh /var/addons/passport-linux/init/start.sh.new
       mv /var/addons/passport-linux/init/start.sh.new /var/addons/passport-linux/init/start.sh

   The running helper keeps its old file until it is restarted; with no Android set up (steps 1 and 2) it answers
   the Android words with "Android is not set up" and changes nothing.

Not touched by the Android part, so nothing to undo: `qload`, `tzpatch`, `hcalc`, `tzpcap`, `fwcpio`, `get-p.sh`,
`get-firmware.sh`, `P`, Debian's `zImage`, `initrd.xz`, `linux.dtb`, `sums.txt`, `linux-go.sh` (test-android-install.sh
checks that the install leaves them byte for byte as they were). BB10's system, settings and internal flash are never
written.

Things that clear themselves, as in upstream's removal guide: the `pathtrust` marks (one BB10 boot), the PPS screen
wake events (transient), the stopped USB services (BB10 starts them at its next boot; not verified).

## On the card

Android's card (MBR, p1 FAT, p2 system, p3 vendor, p4 extended, p5 data; part 03) holds nothing BB10 needs.

- On the FAT partition (BB10's file manager or a shell): `android-system.img.xz`, `android-vendor.img.xz` and their
  `.sha256` files, `android-install` (consent marker, if an install never ran), `android-installed` (install stamp),
  `ANDROID-INSTALL-LOG.txt`, `ANDROID-BOOT-LOG.txt`, the folder `android-logs/`, and the folder `passport-firmware/`
  (this phone's Wi-Fi and Bluetooth firmware, and the ADSP firmware `dsp2.mbn` and the optional Wi-Fi CLM file;
  the Wi-Fi files are shared with Debian's `get-firmware.sh` default, so keep them if Debian
  uses it). The unpacked kit folder `passport-android-kit/` and `passport-android-kit.zip` if they were put there.
- The Android partitions (p2, p3, p5) cannot be removed from BB10. To get a plain card back, reformat the whole card
  on a computer as upstream's removal guide describes (check the device name twice), or let Passport Linux's
  "Install / Reinstall" rewrite it for Debian (that erases the whole card).

## Checklist

1. `[ ]` `rm -rf /var/rootdata/linux/android`
2. `[ ]` `rm -f /var/rootdata/linux/android-go.sh /var/rootdata/linux/android-go-last.log`
3. `[ ]` optional: put upstream's helper back (step 3)
4. `[ ]` delete the Android files from the card's FAT, or reformat the card
5. `[ ]` delete the host-side kit output folder (`mk-android-kit.sh OUTDIR`)
