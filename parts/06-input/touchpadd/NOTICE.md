<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# passport-touchpadd: copied unchanged

`gesture.c`, `gesture.h`, `main.c`, `test_gesture.c` and `Makefile` are byte-for-byte copies of
`image/src/touchpadd/` in Blackberry-10-Linux-Passport, commit
015cc4b487de1c87f841469780997000908d9fda (gitlab.com/blackberry-10-linux). Licence GPL-3.0-or-later,
SPDX headers kept. The design is upstream's `SCROLL-DESIGN.md` (not copied; read it there).

Only `Android.bp`, `passport-touchpadd-start.sh` and this file are ours. Android differences are all
command-line options set in `passport-touchpadd-start.sh` (see `../DESIGN.md`, "Touchpad"); the
source is not changed. If it must change later, change it upstream or record the diff here.

Check the copies with:

    for f in gesture.c gesture.h main.c test_gesture.c Makefile; do
      cmp "$f" ../../../upstream/Blackberry-10-Linux-Passport/image/src/touchpadd/"$f"
    done
