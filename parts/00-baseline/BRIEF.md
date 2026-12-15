# Part 00: baseline on the phone — brief

Needs the user and the phone. An agent only helps with reading output; it never contacts the phone unless the user asks in that conversation (AGENTS.md rule 1).

## Goal
Know how Passport Linux behaves on this phone before Android is blamed for anything.

## This phone
BB10 10.3.3.2137, not rooted, power and volume buttons dead (HANDOFF.md, "This phone").

## Before flashing anything (step 0)
The power button is how a BlackBerry is normally forced to reset. Without it, answer these first, on BB10 as it is now, with nothing changed:
- Does the phone start when a charger or USB cable is plugged in while it is off?
- Can it be restarted from software (Settings, or the restart that an OS update or the autoloader triggers)?
- Does the autoloader detect and restart the running phone over USB by itself? (It normally does, and asks for the device password.) Find this out from the AutoRoot documentation and its community before running it, not by trying.
- What happens if a flash stops halfway and the phone is off with no way to press power? Have an answer before starting.
- Is a repair of the power button possible first? It removes most of this risk.
If any answer is "no" or "unknown", stop and decide with the user. A phone that cannot be powered on or reset by hand is easy to lose.

## Known so far (user, 2026-12-10)
- The phone starts by itself when a cable is plugged in.
- Only a MacBook is available. Use `bb10mt` on macOS for both patching and flashing, as recorded in `upstream/bb2droid/docs/install.md`, "A rooted phone" (Classic, Apple silicon Mac: Homebrew `libusb` and `lzo`, `DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib`, `bb10mt info` before `bb10mt flash`, run under `script -q -t 0` to see output, try another USB port on `LIBUSB_ERROR_IO`, the boot ROM asks for the device passcode). Read that whole section: it lists what went wrong there, including a loader table without an entry for the phone.
- Never use `bb10mt nuke` or anything that writes boot areas or modem calibration data.
- Model SQW100-1: hardware ID `87002C0A`, loader `LDR_77` in the table of the `bb10mt` repository. Confirm with `bb10mt info` and compare with the table in the AutoRoot archive.
- Switching off and hand reset: the user disconnects the battery. Reconnect it, then plug in the cable to start the phone.
- The power button will be repaired later. Doing the repair before flashing is the safer order.

## Steps (the user does them)
1. Root with AutoRoot v4: patch the 10.3.3.3216 Passport autoloader for this exact model with `bb10mt`, then flash with `bb10mt flash` from the Mac (upstream Passport Linux used the Windows `_os.exe` and `_radio.exe` instead). This moves the phone from 2137 to 3216 and erases user data. Replace the default SSH keys first: `upstream/Blackberry-10-Linux-Passport/launcher/README.md`, "Root shell on BlackBerry 10".
2. Install Passport Linux as released: `upstream/Blackberry-10-Linux-Passport/launcher/docs/install.md`.
3. Before the first launch, make sure a hang cannot strand the phone: use a development boot (`kx.test=1`, deadman 600 s and a 40-minute run limit, `launcher/docs/debugging.md`, "Test-boot mode") until part 02's always-armed deadman exists. Then launch Linux ten times. Record for each: reached the desktop or not, time to desktop, how it returned to BB10.
4. Enable SSH over Wi-Fi in Debian and confirm pstore holds the kernel log of the previous boot.
5. Milestone M1, once part 01 has a kernel: boot the same Debian image on the Android-config kernel and repeat step 3.

## Deliverables
`REPORT.md` with the table of ten boots, the firmware version, and anything that differs from upstream docs. No serial numbers, IMEI, MAC addresses or the watchdog key.

## Done when
The ten-boot table exists and the debug path (SSH, pstore) is confirmed.
