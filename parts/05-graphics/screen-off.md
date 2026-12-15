# Screen-off behaviour

## The facts

- Upstream (`launcher/docs/status.md`): "blanking the screen and getting a picture back is broken, so the display
  is effectively either on or dark (one software wake has brought the picture back)". Suspend does not work either.
- This phone's power button is dead (HANDOFF.md). The volume buttons are dead too.
- The panel driver (`drivers/gpu/drm/panel/panel-blackberry-passport.c` in `upstream/passport-kernel`):
  - `prepare` after the first one does nothing (no reset, no DCS) unless the doze knob put the panel to sleep;
    `unprepare` sends no DCS sleep. Its comments record why: after a disable/enable with DCS 28/10 and 11/29 the
    MDP tear-check frame counter stayed 0 (no TE, black screen), and a reset plus init after a DSI host power
    cycle failed with -110.
  - `drm_panel_of_backlight()` ties the WLED to the panel, so a DRM disable switches the backlight off and an
    enable switches it on.
  - A sysfs attribute `doze` on the DSI device: `1` sends display-off and sleep-in (0x28, 0x10) with the rails,
    reset and DSI link left up, saving about 60-100 mA; `0` resets the panel, clears the touch IC's wake mode and
    sends the init list, with the DSI host left up.
- drm_hwcomposer at android-12.1.0_r22 (`DrmHwcTwo.cpp` `SetPowerMode`): Off and On become a DPMS composition
  (CRTC `ACTIVE` 0 or 1, atomic); Doze and DozeSuspend return Unsupported.

So when Android turns the screen off, the chain is: PowerManager -> SurfaceFlinger `setPowerMode(OFF)` ->
drm_hwcomposer CRTC ACTIVE=0 -> msm MDP5 command-mode encoder and DSI host disabled -> panel `disable`/`unprepare`
(backlight off, panel left in display-on). Turning it on runs the same chain back. That is the DRM disable/enable
cycle upstream reports as broken or unreliable. The likely result of the first screen-off is a dark screen that
does not come back, while Android keeps running.

## Bring-up rule: Android never turns the screen off by itself

What `device-graphics.mk` and its overlay do:

- `def_screen_off_timeout` = 2147483647 ms and `def_lockscreen_disabled` = true (SettingsProvider defaults,
  `overlay/`). They apply to a fresh `/data` only.
- No doze or always-on display: AOSP's defaults (`config_dozeComponent` empty) are kept; Doze is also Unsupported
  in this drm_hwcomposer.
- No key sends SLEEP: the power key is dead, and part 06 must not map any keyboard key to `POWER` or `SLEEP`
  during bring-up (request in `kernel-requests.md`).

What that leaves open: the Settings app can still set a shorter timeout, and `adb shell input keyevent SLEEP`
or `cmd power` can still blank it. If it goes dark: over Wi-Fi adb, `input keyevent WAKEUP` is the first try;
then `settings put system screen_off_timeout 2147483647` and a restart of SurfaceFlinger
(`stop; start`). If none brings the picture back, reboot (which returns to BB10). The deadman of part 02 does
not depend on the display, so a dark screen never hangs the phone.

Power cost: the panel and backlight stay on while Android runs. That matches upstream Debian (Phosh with blanking
effectively unusable) and the phone already gets warm; part 07's thermal policy applies as under Debian.

## Experiments for when Android draws (M3), in this order

Each needs Wi-Fi adb, which part 04 brings up. Each records the kernel log; `check-graphics.py logscan` reads it.

1. **DPMS through drm_hwcomposer.** `input keyevent SLEEP`, wait 5 s, `input keyevent WAKEUP`. Watch for
   `pp done time out`, `cmd dma tx failed` and the MDP tear-check counter in debugfs. If the picture comes back
   three times in a row, normal screen-off can be enabled (shorter timeout) and this page updated.
2. **Doze knob instead of DPMS.** If 1 fails: keep the CRTC active and use the panel's `doze` knob plus backlight 0
   as "screen off". SurfaceFlinger must then never be told the display is off (that is what runs the broken
   chain), so the knob would be written from the power HAL's interactive hint by a small vendor service, after
   frames stop. Upstream drove the knob from userspace with the status bar hidden first, so no compositor
   commits reached the sleeping panel. Part 07 (power) or a later part would own that service. Not designed
   further here.
3. **Backlight only.** If 2 fails as well: set brightness 0 and leave the panel running. Saves only the backlight.

The sysfs path of the knob is `/sys/bus/mipi-dsi/devices/<dsi host>.0/doze` with `<dsi host>` the DSI device
name (probably `fd922800.dsi`; not checked, read it on the phone with `ls /sys/bus/mipi-dsi/devices`).

## Not verified

Everything on this page about runtime behaviour is reasoning from source; none of it ran on a phone. The overlay
resource names are from memory of AOSP's SettingsProvider and have not been checked against the 12L tree.
