#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Adapted from Passport Linux launcher/bb10-scripts/linux-helper.sh (upstream commit 015cc4b4), GPL-3.0-or-later,
# so that one helper serves Debian and Android. Changes (linux-helper.patch is the exact diff):
#   - two more request words, launch-android and install-android, which run android-go.sh; the words launch and
#     install, their card marker passport-install and linux-go.sh are handled exactly as upstream;
#   - sweep_copies, from upstream v0.4.1 (3f5dde80), for both folders;
#   - PASSPORT_TEST_ROOT prefixes every absolute path, for the host test only (btool starts this without it).
# linux-helper.sh (BB10, root): started once at BB10 boot by AutoRoot's btool, which (like root sshd) runs
# every /var/addons/NAME/init/start.sh in the background at boot (btool strings: "Scanning addons in %s",
# "/var/addons", "%s/init/start.sh"; install as /var/addons/passport-linux/init/start.sh, plus an empty
# /var/addons/passport-linux/data: btool checks "%s/data" and "%s/init" are directories). btool runs when Android
# starts, ~7 min after BB10 boots.
# The "Linux" app runs as a restricted user and cannot start Linux itself; it writes a request file in the shared
# folder (the one place both sides can write) and this helper does the launch (linux-go.sh or android-go.sh).
# A request left over from before a reboot is deleted at start, so BB10 can never boot straight back into Linux.
# Failure status lines carry the one marker "FAILED:" (see linux-go.sh's fail() and the
# app's FAILED_MARK): it is what ends the launch splash in the app.
R=${PASSPORT_TEST_ROOT:-}
D=$R/accounts/1000/shared/misc/passport-linux
# Old copies of the kit's programs (made by fresh in android-go.sh) are deleted once after each start of BB10, before
# any program of ours has run: deleting one that has run makes a later copy crash (see fresh). /dev/shmem is empty after
# a start, so the mark there says it is done.
SWEPT=$R/dev/shmem/passport-swept
sweep_copies() {
  [ -e $SWEPT ] && return 0
  rm -f $R/var/rootdata/linux/[qzh][0-9][0-9][0-9][0-9][0-9][0-9]* \
    $R/var/rootdata/linux/android/[qzh][0-9][0-9][0-9][0-9][0-9][0-9]*
  echo > $SWEPT	# not ":", whose failed redirect would end the helper
}
# "now" = started by the setup in a BB10 that has been running: its programs' numbers are in use, so no sweep then
[ "$1" = now ] || sweep_copies
mkdir -p $D && chmod 777 $D
rm -f $D/request
# Boot settle: a go 13 s after BB10's ssh answered failed to park CPUs 1-3; every good go came >= 49 s after.
# Requests made during the first 60 s wait here, then run. install.sh starts the helper with the argument
# "now" (BB10 has been up for a long time by then), which skips the wait.
echo "$(date +%T) Starting up..." > $D/status; chmod 666 $D/status
[ "$1" = now ] || sleep 60
echo "$(date +%T) helper ready" > $D/status
# The request folder is mode 777, so the request is untrusted: only its first word is read, matched exactly
# against "launch", "install", "launch-android" and "install-android", and never evaluated or used as a path.
# "install" writes the card marker passport-install, which the Linux-side initrd reads to reinstall; "launch"
# removes it first, so a plain launch never reinstalls.
# "install-android" writes the card marker android-install, which only the Android initrd reads (it writes the
# Android partitions, parts/08-launcher/DESIGN.md); "launch-android" removes it first. The Debian initrd never
# reads android-install and the Android initrd never reads passport-install.
CARD=$R/accounts/1000/removable/sdcard
AD=$R/var/rootdata/linux/android
while sleep 1; do
  [ -e $D/request ] || continue
  read -r word rest < $D/request
  rm -f $D/request
  GO=linux-go.sh GOLOG=go-last.log
  # An Android request with no Android set up (android-install.sh not run) changes nothing, not even a marker.
  case "$word" in *-android)
    [ -e $R/var/rootdata/linux/android-go.sh ] || {
      echo "$(date +%T) FAILED: Android is not set up (android-install.sh)" > $D/status; continue; };;
  esac
  case "$word" in
  launch)
    rm -f $CARD/passport-install
    ;;
  install)
    if [ ! -e $CARD/passport-root.img.xz ]; then
      # The image is not on the card: if the kit came with the fetcher and its
      # config (install.sh copies them), download it (about 550 MB over Wi-Fi);
      # passport-fetch.py writes the status lines. Both files are installed from
      # the kit by install.sh, so nothing from the untrusted request is used.
      if [ -e $R/var/rootdata/linux/passport-fetch.py ] &&
         [ -e $R/var/rootdata/linux/image.conf ]; then
        echo "$(date +%T) downloading the image (about 550 MB)" > $D/status
        $R/proc/boot/pathtrust !$R/var/rootdata/linux/passport-fetch.py > /dev/null 2>&1
        PYTHONHOME=/base/usr python3.2 $R/var/rootdata/linux/passport-fetch.py \
          $R/var/rootdata/linux/image.conf $CARD $D/status || continue
      else
        echo "$(date +%T) FAILED: no install image on the card: copy passport-root.img.xz to the card first" > $D/status
        continue
      fi
    fi
    touch $CARD/passport-install
    if command -v sync > /dev/null 2>&1; then sync; fi
    ;;
  launch-android)
    rm -f $CARD/android-install
    GO=android-go.sh GOLOG=android-go-last.log
    ;;
  install-android)
    # The two images and their three-line .sha256 companions (part 03, DESIGN.md section 4) must be on the
    # card. If one is missing and the Android kit brought a fetcher and its config (android-install.sh copies
    # them), download them; otherwise say what to copy. Nothing from the untrusted request is used.
    have=1
    for f in android-system.img.xz android-vendor.img.xz; do
      [ -e $CARD/$f ] && [ -e $CARD/$f.sha256 ] || have=
    done
    if [ -z "$have" ]; then
      if [ -e $AD/android-fetch.py ] && [ -e $AD/images.conf ]; then
        echo "$(date +%T) downloading Android (about 1 GB)" > $D/status
        $R/proc/boot/pathtrust !$AD/android-fetch.py > /dev/null 2>&1
        PYTHONHOME=/base/usr python3.2 $AD/android-fetch.py $AD/images.conf $CARD $D/status || continue
      else
        echo "$(date +%T) FAILED: copy the Android images to the card first" > $D/status
        continue
      fi
    fi
    # The consent marker: one fixed line, checked word for word by the Android initrd. Written only here, after
    # the user confirmed "Erase and install Android" in the app.
    echo "erase-card-and-install-android v1" > $CARD/android-install
    if command -v sync > /dev/null 2>&1; then sync; fi
    GO=android-go.sh GOLOG=android-go-last.log
    ;;
  *)
    echo "$(date +%T) FAILED: ignored an unknown request" > $D/status
    continue
    ;;
  esac
  # BB10's sh refuses a script whose path is not trust-marked, and marks last only one boot ("Operation not
  # permitted"): mark it before every run.
  $R/proc/boot/pathtrust !$R/var/rootdata/linux/$GO > /dev/null 2>&1
  sh $R/var/rootdata/linux/$GO > $R/var/rootdata/linux/$GOLOG 2>&1
  # linux-go.sh and android-go.sh return only when the launch did not happen: mark it for the app's splash
  # unless its last status line already says why (the FAILED: marker is there already).
  grep -q 'FAILED:' $D/status ||
    echo "$(date +%T) FAILED: Linux did not start" >> $D/status
done
