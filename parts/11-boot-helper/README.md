# Boot Helper

BB10 app that looks at the memory card and shows a button for each system on it: Boot to Android, Boot to Debian. It needs the root helper from part 08.
Android is recognised by `android-installed` on the card, Debian by `INSTALL OK` in `INSTALL-LOG.txt` (or a file
`debian-installed`). If the card cannot be read, only Android is offered, because its launch script checks the card itself.

`bash build.sh` runs the host test and makes `out/boot-helper.bar` (needs Docker and the `passport-kbuild:trixie` image; no BlackBerry NDK).
It also needs Pillow and a Roboto font (`FONT=path`, variable). Installed on the phone; the buttons are not confirmed there yet.
