# Volume bubble

Floating volume control for Android (the phone's volume keys are dead). Tap: + / level / - / mute; hold + or - to
repeat; drag to move; Hide in its notification hides it, opening the app brings it back. Starts after boot. `build.sh` makes out/volume-bubble.apk.

    adb install -r out/volume-bubble.apk
    adb shell appops set id.passport.volume SYSTEM_ALERT_WINDOW allow
    adb shell am start -n id.passport.volume/.MainActivity

Tested on an Android 15 emulator at 1440x1440 only: volume up, down, hold, mute, unmute, dragging. Installed on the phone 2026-12-11, its service and window run there. Start after a restart not tested yet.
