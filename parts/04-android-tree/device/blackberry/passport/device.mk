# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport (part 04, 2026-12-10) from bb2droid devices/classic/android/device/device.mk
# (commit c9880b87). Kept: the shape (fstab twice, init and ueventd in /vendor, software KeyMint and Gatekeeper,
# the audio stub). Dropped: everything for the Classic's 3.4 kernel and its blobs.
#
# BlackBerry Passport: product configuration (device/blackberry/passport).
#
# Which file comes from which part (build/tree-map.txt; build/install-device-tree.sh assembles the tree):
#   this folder                  part 04
#   boot/                        part 02  init.passport.boot.rc, passport-boot.sh, mb-end-android, passport-modprobe
#   fstab.passport               part 03
#   graphics/                    part 05  (used only with PASSPORT_GFX=mesa, milestone M3)
#   input/                       part 06  (installed by input.mk when present)
#   connectivity/                part 07  (device-connectivity.mk, when present)

LOCAL_PATH := device/blackberry/passport

# ---------------------------------------------------------------------------------------------------------
# Device level
# ---------------------------------------------------------------------------------------------------------
# A new Treble device on Android 12 (VINTF target level 6, manifest.xml). This also makes
# ro.product.first_api_level 31, which selects ueventd's file list (system/core/init/ueventd.cpp: with
# first_api_level <= 31 it also reads /vendor/ueventd.rc; /vendor/etc/ueventd.rc is imported by
# /system/etc/ueventd.rc in every case, and that is where this tree installs its rules).
PRODUCT_SHIPPING_API_LEVEL := 31

PRODUCT_CHARACTERISTICS := nosdcard
# 1440x1440 on 4.5 inches = 452.5 ppi; xxhdpi (part 05 DESIGN.md chooses density 480).
PRODUCT_AAPT_CONFIG := normal
PRODUCT_AAPT_PREF_CONFIG := xxhdpi
TARGET_SCREEN_HEIGHT := 1440
TARGET_SCREEN_WIDTH := 1440
# 3 GiB RAM. android-12.1.0_r22 has no 3072 profile (only xhdpi 1024/2048/4096/6144); the 2048 one has the same
# heapgrowthlimit/heapsize as 4096 and frees memory back sooner (found by the first `build.sh nothing`, 2026-12-10).
$(call inherit-product, frameworks/native/build/phone-xhdpi-2048-dalvik-heap.mk)

PRODUCT_SOONG_NAMESPACES += $(LOCAL_PATH)

# ---------------------------------------------------------------------------------------------------------
# Ramdisk, init, ueventd
# ---------------------------------------------------------------------------------------------------------
# The fstab (part 03) twice [b2d]:
#   /fstab.passport in the ramdisk root: first-stage init finds it through androidboot.hardware=passport
#     (fs_mgr_fstab.cpp GetFstabPath tries "/fstab.<hardware>").
#   /vendor/etc/fstab.passport: second-stage mount_all (init.passport.rc) and vold.
# This is the ONLY file this tree puts into the ramdisk. Part 02's initrd builder refuses a ramdisk without it,
# and part 02 needs the ramdisk free of /bin, /sbin, /lib, /tmp, /fat and /android-init (checked by
# tools/check-tree.py).
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/fstab.passport:$(TARGET_COPY_OUT_RAMDISK)/fstab.passport \
    $(LOCAL_PATH)/fstab.passport:$(TARGET_COPY_OUT_VENDOR)/etc/fstab.passport

# init: /vendor/etc/init/hw/init.passport.rc is imported by init.rc as init.${ro.hardware}.rc. It imports
# part 02's init.passport.boot.rc and part 07's init.passport.connectivity.rc from the same folder.
# ueventd: installed as /vendor/etc/ueventd.rc, the path /system/etc/ueventd.rc imports [b2d].
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/rootdir/etc/init.passport.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/hw/init.passport.rc \
    $(LOCAL_PATH)/rootdir/etc/ueventd.passport.rc:$(TARGET_COPY_OUT_VENDOR)/etc/ueventd.rc

# Part 02's Android-side boot glue: deadman pings, FAT boot log, firmware tmpfs, the only way out (mb-end).
# Files in /vendor/bin get mode 0755 from fs_config ("vendor/bin/*").
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/boot/init.passport.boot.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/hw/init.passport.boot.rc \
    $(LOCAL_PATH)/boot/passport-boot.sh:$(TARGET_COPY_OUT_VENDOR)/bin/passport-boot.sh \
    $(LOCAL_PATH)/boot/mb-end-android:$(TARGET_COPY_OUT_VENDOR)/bin/mb-end-android \
    $(LOCAL_PATH)/boot/passport-modprobe:$(TARGET_COPY_OUT_VENDOR)/bin/passport-modprobe

# /sbin/reboot and /sbin/poweroff (part 02): /sbin is a symlink to /vendor/bin/passport-sbin in the root of
# system.img (BoardConfig.mk, BOARD_ROOT_EXTRA_SYMLINKS). Both run mb-end-android.
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/rootdir/bin/passport-sbin/reboot:$(TARGET_COPY_OUT_VENDOR)/bin/passport-sbin/reboot \
    $(LOCAL_PATH)/rootdir/bin/passport-sbin/poweroff:$(TARGET_COPY_OUT_VENDOR)/bin/passport-sbin/poweroff

# Headless bring-up helpers of this part (init.passport.rc): kernel-log markers, logcat to the card's FAT.
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/rootdir/bin/passport-bringup.sh:$(TARGET_COPY_OUT_VENDOR)/bin/passport-bringup.sh

# ---------------------------------------------------------------------------------------------------------
# Firmware shipped in the image: only redistributable files, never the three files of the user's own BB10
# (AGENTS.md rule 5; part 02 fw-import takes those from the card's FAT at boot).
# ---------------------------------------------------------------------------------------------------------
# wireless-regdb (ISC licence): cfg80211 reads regulatory.db when Wi-Fi comes back after the ramdisk is gone
# (part 02 and part 07 requests). Staged on the build host by build/stage-inputs.sh, never committed.
# The Adreno 330 microcode is part 05's (graphics/device-graphics.mk, PASSPORT_GFX=mesa only): in the software
# path nothing opens the GPU.
PASSPORT_FIRMWARE_DIR ?= vendor/passport-firmware
PASSPORT_REGDB := regulatory.db regulatory.db.p7s
ifneq ($(wildcard $(PASSPORT_FIRMWARE_DIR)/regulatory.db),)
PRODUCT_COPY_FILES += \
    $(foreach f,$(PASSPORT_REGDB),$(PASSPORT_FIRMWARE_DIR)/$(f):$(TARGET_COPY_OUT_VENDOR)/firmware/$(f))
else
$(warning passport: no $(PASSPORT_FIRMWARE_DIR)/regulatory.db; run build/stage-inputs.sh (build.sh refuses images without it))
endif

# ---------------------------------------------------------------------------------------------------------
# Graphics
#   sw   (default): SwiftShader GLES on the CPU, gralloc.default on /dev/graphics/fb0 (gfx-sw.mk). Milestone M2.
#   mesa : part 05 (Mesa freedreno, minigbm gbm_mesa, drm_hwcomposer). Milestone M3. Needs part 05's local
#          manifest too (install-device-tree.sh with PASSPORT_GFX=mesa) and its firmware.
# ---------------------------------------------------------------------------------------------------------
PASSPORT_GFX ?= sw
ifeq ($(filter sw mesa,$(PASSPORT_GFX)),)
$(error passport: PASSPORT_GFX must be sw or mesa, not '$(PASSPORT_GFX)')
endif
ifeq ($(PASSPORT_GFX),mesa)
$(call inherit-product, $(LOCAL_PATH)/graphics/device-graphics.mk)
else
$(call inherit-product, $(LOCAL_PATH)/gfx-sw.mk)
endif

# Device-wide framework overlay (every graphics path): on-screen navigation bar, three-button mode.
# overlay/frameworks/base/core/res/res/values/config.xml says why; init.passport.rc keeps qemu.hw.mainkeys=0 as a fallback.
DEVICE_PACKAGE_OVERLAYS += $(LOCAL_PATH)/overlay

# ---------------------------------------------------------------------------------------------------------
# Input (part 06) and connectivity (part 07). Each is used when install-device-tree.sh copied its folder.
# ---------------------------------------------------------------------------------------------------------
$(call inherit-product-if-exists, $(LOCAL_PATH)/input.mk)
$(call inherit-product-if-exists, $(LOCAL_PATH)/connectivity/device-connectivity.mk)

# ---------------------------------------------------------------------------------------------------------
# Telephony (part 12): libq20-ril + rild on passport-qmux. PASSPORT_WITH_TELEPHONY=false leaves it out.
# passport-qmux.ko and passport-bamdmux.ko come with the other out-of-tree modules (PASSPORT_KERNEL_MODULES_DIR;
# stage them in extra-modules/).
# ---------------------------------------------------------------------------------------------------------
PASSPORT_WITH_TELEPHONY ?= true
ifeq ($(PASSPORT_WITH_TELEPHONY),true)
$(call inherit-product, $(LOCAL_PATH)/telephony/telephony.mk)
endif

# Health HAL: part 07 brings the AOSP default 2.1 service (and its VINTF fragment). Without part 07 the same
# packages come from here, so the battery service has a HAL either way.
ifeq ($(wildcard $(LOCAL_PATH)/connectivity/device-connectivity.mk),)
PRODUCT_PACKAGES += \
    android.hardware.health@2.1-impl \
    android.hardware.health@2.1-service
endif

# ---------------------------------------------------------------------------------------------------------
# Security HALs: software KeyMint and Gatekeeper (no TEE is reachable from Linux on this phone) [b2d].
# keystore2 and vold need a KeyMint to come up. Security weakening: keys live outside any TEE.
# ---------------------------------------------------------------------------------------------------------
PRODUCT_PACKAGES += \
    android.hardware.security.keymint-service \
    android.hardware.gatekeeper@1.0-service.software

# ---------------------------------------------------------------------------------------------------------
# Audio (part 08): speaker and handset mic through the ADSP and the WCD9320 (boot 35). audio/audio.mk says what.
# Sound starts only with persist.vendor.passport.sound=1; without the card the HAL behaves like AOSP's stub.
# ---------------------------------------------------------------------------------------------------------
$(call inherit-product, $(LOCAL_PATH)/audio/audio.mk)

# ---------------------------------------------------------------------------------------------------------
# Rear camera (part 13): modules, loader and (when staged) the libcamera HAL. camera/camera.mk says what.
# The camera starts only with persist.vendor.passport.camera=1.
# ---------------------------------------------------------------------------------------------------------
$(call inherit-product, $(LOCAL_PATH)/camera/camera.mk)

# ---------------------------------------------------------------------------------------------------------
# Feature declarations. Only what exists; parts 06/07 add theirs (Wi-Fi, Bluetooth).
# ---------------------------------------------------------------------------------------------------------
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/handheld_core_hardware.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/handheld_core_hardware.xml

# ---------------------------------------------------------------------------------------------------------
# adb for the headless bring-up
# ---------------------------------------------------------------------------------------------------------
# adbd listens on TCP when service.adb.tcp.port is set (init.passport.rc sets 5555 early; part 07's
# passport-net.sh may set another port from the card's wifi.txt and restart adbd) or, with no USB functionfs,
# on 5555 by itself (packages/modules/adb daemon/main.cpp). LineageOS userdebug keeps adb authentication on,
# so the user's public key must reach the phone: from the card (part 07, passport-network/adb_keys) or, at build
# time, from PASSPORT_ADB_KEYS (a file of public keys on the build host) through the build's own
# PRODUCT_ADB_KEYS [memory: the variable and its install path were not re-read for 12L].
ifneq ($(PASSPORT_ADB_KEYS),)
PRODUCT_ADB_KEYS := $(PASSPORT_ADB_KEYS)
endif
