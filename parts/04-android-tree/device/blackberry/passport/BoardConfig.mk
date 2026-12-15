# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport (part 04, 2026-12-10) from bb2droid
# devices/classic/android/device/BoardConfig.mk (commit c9880b87). Everything tied to the Classic's 3.4
# kernel is gone: CAF HALs, kgsl/Adreno blobs, the qcom legacy sepolicy, the 64-bit binder and memfd backport
# flags, the in-tree kernel source.
#
# BlackBerry Passport (SQW100-1): BoardConfig
# MSM8974 Pro (four Krait 400 cores) / Adreno 330 / PM8941 / 3 GiB RAM / 1440x1440 / BCM4339
# Kernel: mainline Linux 7.3.8 + 21 Passport commits (part 01), started by the Passport Linux hand-off (qload).
#
# Sources cited below (read 2026-12-10, tag android-12.1.0_r22 unless said otherwise):
#   [aosp-armv7]  device/generic/armv7-a-neon/BoardConfig.mk          generic 32-bit ARM board
#   [glodroid]    GloDroid glodroid_device v0.7.6 opi_pc/BoardConfig.mk, common/boardconfig-common.mk
#                 (mainline-kernel Android 12L-era, 32-bit Allwinner H3)
#   [b2d]         bb2droid BoardConfig.mk (LineageOS 19.1 on the BlackBerry Classic)
#   [soong]       build/soong cc/config/arm_device.go (krait is a valid CPU variant)
#   [core]        build/make/core/{Makefile,board_config.mk,envsetup.mk}, system/core/rootdir/Android.mk
# Part 04's REPORT.md lists what was and was not verified.

DEVICE_PATH := device/blackberry/passport

# ---------------------------------------------------------------------------------------------------------
# Architecture: 32-bit ARM only
# ---------------------------------------------------------------------------------------------------------
# [aosp-armv7] and [glodroid] use exactly these four lines (with CPU variant generic). Krait 400 is ARMv7-A with
# NEON, VFPv4 and hardware divide; [soong] maps krait to -mcpu=krait, which [b2d] runs on the Classic's Krait.
# If SIGILL shows up on the phone, set TARGET_CPU_VARIANT := generic (the [aosp-armv7] value).
TARGET_ARCH := arm
TARGET_ARCH_VARIANT := armv7-a-neon
TARGET_CPU_ABI := armeabi-v7a
TARGET_CPU_ABI2 := armeabi
TARGET_CPU_VARIANT := krait
TARGET_CPU_VARIANT_RUNTIME := krait
# Mainline binder has only the 64-bit ABI (no CONFIG_ANDROID_BINDER_IPC_32BIT in the 7.3.8 config), and
# config.mk requires this for PRODUCT_SHIPPING_API_LEVEL >= 28 (found by `build.sh nothing`, 2026-12-10).
TARGET_USES_64_BIT_BINDER := true

# build/make/core/main.mk writes ro.hwui.use_vulkan=$(TARGET_USES_VULKAN) to /vendor/build.prop. Unset, the empty value
# clashes with gfx-sw.mk's "false" and the build stops; equal values are allowed (found by the full build, 2026-12-11).
TARGET_USES_VULKAN := false
# [glodroid] opi_pc: no 64-bit anything.
TARGET_SUPPORTS_64_BIT_APPS := false

# ---------------------------------------------------------------------------------------------------------
# Platform
# ---------------------------------------------------------------------------------------------------------
# No BOARD_USES_QCOM_HARDWARE: that pulls in vendor/lineage/config/BoardConfigQcom.mk and the CAF HAL
# namespaces, which are written for vendor kernels. The Passport runs mainline drivers only.
TARGET_BOARD_PLATFORM := msm8974
TARGET_BOOTLOADER_BOARD_NAME := passport
TARGET_NO_BOOTLOADER := true
TARGET_NO_RADIOIMAGE := true
BOARD_VENDOR := blackberry

# ---------------------------------------------------------------------------------------------------------
# Kernel: built outside this tree (part 01); no boot.img, no recovery
# ---------------------------------------------------------------------------------------------------------
# qload on the BB10 side places zImage, initrd and dtb in RAM and enters the kernel. The initrd is part 02's
# mk-android-initrd.sh output, made from this build's ramdisk.img; the dtb carries the boot arguments
# (part 02 dtb-android.md). So:
#   - TARGET_NO_KERNEL := true. vendor/lineage/build/tasks/kernel.mk (lineage-19.1) is wrapped in
#     "ifneq ($(TARGET_NO_KERNEL),true)", so no TARGET_KERNEL_SOURCE is needed. [aosp-armv7] sets it too.
#   - No BOARD_BOOTIMAGE_PARTITION_SIZE: no boot.img rule [b2d]. BUILDING_RAMDISK_IMAGE stays true, so
#     "m ramdisk" makes out/target/product/passport/ramdisk.img with first-stage init [b2d].
#   - No BOARD_KERNEL_CMDLINE: nothing here would use it. The real command line is the dtb's bootargs.
TARGET_NO_KERNEL := true
TARGET_NO_RECOVERY := true

# Kernel modules for /vendor/lib/modules (part 02 DESIGN.md question 2; parts 06 and 07). Android's build runs
# depmod and installs them flat in /vendor/lib/modules with modules.dep, modules.alias, modules.softdep
# ([core] Makefile, build-image-kernel-modules; the VENDOR call installs into $(TARGET_OUT_VENDOR)/lib/modules).
# Nothing loads them by itself:
#   - the vendor modules.load the build writes is read by nobody (no rc of this tree runs "modprobe -a");
#   - ueventd's modalias_handling is off by default (system/core/init/ueventd_parser.h) and
#     ueventd.passport.rc never turns it on (checked by tools/check-tree.py);
#   - the blocklist below (modules.blocklist: qcom-spmi-keypad, rmi_core, rmi_i2c, kpwr-poll; no comment lines,
#     since libmodprobe's parser was not checked for them) keeps the keypad, rmi4 and the power-key poller out
#     even if someone turns modalias handling on later (part 06: never load them early): ueventd's
#     Modprobe uses the blocklist by default; toolbox modprobe only with -b, which part 06's late loader and
#     part 02's passport-modprobe do not pass (system/core/toolbox/modprobe.cpp).
#   - the ramdisk gets no modules at all: part 02's initrd brings its own, and a ramdisk modules.load would
#     make first-stage init load them out of order (part 02 report). No BOARD_*RAMDISK*_KERNEL_MODULES here.
# The .ko files come from part 01's kernel build, staged by build/stage-inputs.sh into
# $(PASSPORT_KERNEL_MODULES_DIR). Without them the image builds, but Wi-Fi re-probe, Bluetooth restart, the
# keypad, the gauge and the charger module cannot load (build/build.sh refuses image targets in that case).
PASSPORT_KERNEL_MODULES_DIR ?= vendor/passport-kernel/modules
BOARD_VENDOR_KERNEL_MODULES := $(sort $(wildcard $(PASSPORT_KERNEL_MODULES_DIR)/*.ko))
ifneq ($(BOARD_VENDOR_KERNEL_MODULES),)
BOARD_VENDOR_KERNEL_MODULES_BLOCKLIST_FILE := $(DEVICE_PATH)/modules.blocklist
endif

# ---------------------------------------------------------------------------------------------------------
# Treble, VNDK, APEX
# ---------------------------------------------------------------------------------------------------------
# Unlike [b2d] (non-Treble, because of KitKat-era blobs), this tree is a normal Treble build: no blobs, all
# HALs from source, like [glodroid]. The decisive reason: libcutils uses memfd instead of /dev/ashmem only
# if sys.use_memfd=true AND ro.vndk.version is a number >= 29 (system/core/libcutils/ashmem-dev.cpp
# check_vendor_memfd_allowed, __has_memfd_support). The 7.3 kernel has no ashmem (part 01
# options-not-in-7.3.md), so without a VNDK version every ashmem user fails. BOARD_VNDK_VERSION := current
# makes ro.vndk.version the platform VNDK version (31/32).
BOARD_VNDK_VERSION := current
# Property namespace and sysprop checks that apply to new Treble devices. Part 05 and part 07 set a few
# vendor properties outside the vendor.* namespace (ro.sf.lcd_density, wifi.interface, debug.*). If the first
# build rejects them, this is the escape hatch; it changes nothing at run time. [memory, not read for 12L]
BUILD_BROKEN_VENDOR_PROPERTY_NAMESPACE := true

# APEX: default (not flattened). The kernel has loop and ext4, which updatable APEX mounts need. If apexd
# fails at M2, OVERRIDE_TARGET_FLATTEN_APEX := true is the fallback (as [b2d] runs flattened).

# ---------------------------------------------------------------------------------------------------------
# Partitions: microSD, MBR, non-A/B, no dynamic partitions, no AVB, no verity, no metadata (part 03)
# ---------------------------------------------------------------------------------------------------------
# Sizes are part 03's layout.json (p2 system 4096 MiB, p3 vendor 512 MiB); checked by tools/check-tree.py.
# No product, system_ext or odm partition: they are folded into system and vendor (part 03 DESIGN.md §1).
# system-as-root: BOARD_BUILD_SYSTEM_ROOT_IMAGE is not set. system.img still has the root layout
# (build_image.py stages $(TARGET_ROOT_OUT) as the image root for every system.img), and first-stage init
# mounts /system from the fstab and switches root to it [glodroid sets it false explicitly].
BOARD_BUILD_SYSTEM_ROOT_IMAGE := false
TARGET_USERIMAGES_USE_EXT4 := true
BOARD_SYSTEMIMAGE_PARTITION_SIZE := 4294967296
BOARD_SYSTEMIMAGE_FILE_SYSTEM_TYPE := ext4
TARGET_COPY_OUT_VENDOR := vendor
BOARD_VENDORIMAGE_PARTITION_SIZE := 536870912
BOARD_VENDORIMAGE_FILE_SYSTEM_TYPE := ext4
# Only for "m userdataimage"; the real p5 is the rest of the card and Android formats it on first boot
# (fstab "formattable"; part 03 DESIGN.md §4).
BOARD_USERDATAIMAGE_PARTITION_SIZE := 4294967296
BOARD_USERDATAIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_FLASH_BLOCK_SIZE := 131072
# Raw (not sparse) ext4 images: the installer streams them to p2/p3 with dd and checks a sha256 of the raw
# bytes (part 03 DESIGN.md §4, part 08) [b2d].
TARGET_USERIMAGES_SPARSE_EXT_DISABLED := true
BOARD_SYSTEMIMAGE_JOURNAL_SIZE := 0
# Nothing of AVB, verity, dynamic partitions or A/B: BOARD_AVB_ENABLE, BOARD_SUPER_PARTITION_*,
# PRODUCT_USE_DYNAMIC_PARTITIONS and AB_OTA_UPDATER stay unset. dm-verity/dm-linear are modules in this
# kernel (part 01), so first stage could not use them anyway. tools/check-tree.py checks these stay unset.

# /sbin/reboot and /sbin/poweroff for the kernel's hw_protection path (critical thermal trip): the kernel runs
# them as usermode helpers (part 02 DESIGN.md question 4). The Android root has no /sbin; this puts a symlink
# /sbin -> /vendor/bin/passport-sbin into the root of system.img (system/core/rootdir/Android.mk:
# BOARD_ROOT_EXTRA_SYMLINKS is a list of <target>:<link name> made in $(TARGET_ROOT_OUT), which build_image.py
# stages as the root of system.img). It is not in the ramdisk, which must have no /sbin (part 02).
BOARD_ROOT_EXTRA_SYMLINKS += /vendor/bin/passport-sbin:/sbin

# ---------------------------------------------------------------------------------------------------------
# VINTF
# ---------------------------------------------------------------------------------------------------------
DEVICE_MANIFEST_FILE := $(DEVICE_PATH)/manifest.xml

# ---------------------------------------------------------------------------------------------------------
# Properties
# ---------------------------------------------------------------------------------------------------------
TARGET_SYSTEM_PROP += $(DEVICE_PATH)/system.prop
TARGET_VENDOR_PROP += $(DEVICE_PATH)/vendor.prop

# ---------------------------------------------------------------------------------------------------------
# SELinux: the stock policy plus a small vendor part; the bring-up boots permissive
# ---------------------------------------------------------------------------------------------------------
# androidboot.selinux=permissive (part 02 dtb) is honoured only by debuggable builds (ALLOW_PERMISSIVE_SELINUX
# in system/core/init/Android.bp, product_variables: debuggable). Every Passport init service runs as
# u:r:su:s0, which exists only in userdebug/eng. So: userdebug only (build/build.sh refuses "user").
BOARD_VENDOR_SEPOLICY_DIRS += $(DEVICE_PATH)/sepolicy/vendor
# Camera (part 13): the camera provider fragment and labels only when the libcamera HAL is staged (camera/camera.mk).
PASSPORT_CAMERA_HAL_DIR ?= vendor/passport-camera-hal
ifneq ($(wildcard $(PASSPORT_CAMERA_HAL_DIR)/lib/hw/camera.libcamera.so),)
DEVICE_MANIFEST_FILE += $(DEVICE_PATH)/camera/manifest_camera.xml
BOARD_VENDOR_SEPOLICY_DIRS += $(DEVICE_PATH)/camera/sepolicy
endif
# Same as [b2d]: neverallow checks off while the policy is permissive. Undo for an enforcing build.
SELINUX_IGNORE_NEVERALLOWS := true

# ---------------------------------------------------------------------------------------------------------
# Memory
# ---------------------------------------------------------------------------------------------------------
# 32-bit libc with the small allocator configuration [b2d].
MALLOC_SVELTE := true
MALLOC_SVELTE_FOR_LIBC32 := true

# ---------------------------------------------------------------------------------------------------------
# Graphics. PASSPORT_GFX is set in device.mk (the product makefiles are read before this file).
#   sw   (default, milestone M2): SwiftShader + gralloc.default on the kernel's fbdev emulation (gfx-sw.mk).
#   mesa (milestone M3): part 05's fragments, copied to $(DEVICE_PATH)/graphics by install-device-tree.sh.
# ---------------------------------------------------------------------------------------------------------
PASSPORT_GFX ?= sw
ifeq ($(PASSPORT_GFX),mesa)
include $(DEVICE_PATH)/graphics/BoardConfigGraphics.mk
else
DEVICE_MANIFEST_FILE += $(DEVICE_PATH)/manifest_graphics_sw.xml
endif

# ---------------------------------------------------------------------------------------------------------
# Wi-Fi, Bluetooth, battery (part 07) and input (part 06). Included when their folders are in the tree.
# ---------------------------------------------------------------------------------------------------------
-include $(DEVICE_PATH)/connectivity/BoardConfig-connectivity.mk
# Part 06's daemons have no seclabel in their rc: they need part 06's domain to be started at all
# (init refuses a service whose executable has no domain transition, permissive or not [memory: service.cpp
# ComputeContextFromExecutable, not re-read]).
ifneq ($(wildcard $(DEVICE_PATH)/input/sepolicy/passport_input.te),)
BOARD_VENDOR_SEPOLICY_DIRS += $(DEVICE_PATH)/input/sepolicy
endif

# ---------------------------------------------------------------------------------------------------------
# Not used: charger mode (BB10 charges the phone; Linux starts only after QNX booted), recovery, OTA.
# ---------------------------------------------------------------------------------------------------------

# Telephony (part 12): IRadio 1.1 slot1 from rild, and the smdcntl device label.
ifneq ($(PASSPORT_WITH_TELEPHONY),false)
DEVICE_MANIFEST_FILE += $(DEVICE_PATH)/telephony/manifest_radio.xml
BOARD_VENDOR_SEPOLICY_DIRS += $(DEVICE_PATH)/telephony/sepolicy
endif
