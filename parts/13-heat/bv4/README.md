# bv4 test kernel: bv3 + two patches from Lune Pass

Source: gitlab.com/nlunyev/bb-passport-debian-by-lune, commit aa9851a4, build/kernel/patches 0007 and 0012 (GPL-2.0),
unchanged. Goal: fewer silent resets. It is not a heat fix: L2 at 1728 or 384 MHz made no difference to our heat before.

- 01: the L2 clock follows the fastest CPU. Needs CONFIG_PASSPORT_L2_SCALE=y. Off switch on the kernel command line:
  `passport_l2.enable=0`. Current rate: /sys/module/passport_l2/parameters/l2_khz, errors: set_errors.
- 02: the bus driver does not resend a bandwidth value that the RPM already holds. A failed send is sent again.

Built 2026-12-21, zImage-bv4 cksum 347930580, 8062424 bytes, release 7.3.8-passport-m3-ge82b94abbad0 (same modules).
Not staged and not tested on the phone yet.
