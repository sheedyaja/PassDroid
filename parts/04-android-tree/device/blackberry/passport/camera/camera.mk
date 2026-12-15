# SPDX-License-Identifier: GPL-3.0-or-later
# Rear camera (part 13): IMX135 on CSIPHY0 through mainline CAMSS (msm8974 port), RAW10 frames from the VFE's RDI.
#   passport-camera.sh + rc   one module load per boot, only with persist.vendor.passport.camera=1; after a good
#                             load it sets vendor.passport.camera.up=1 and the rc restarts the camera provider
#                             (libcamera finds cameras only at start: no udev, no hotplug)
#   libcamera HAL             part 13 hal/: simple pipeline + soft ISP, camera.libcamera.so with the AOSP camera
#                             provider 2.4 service. Built outside the tree (LGPL, hal/README.md), packed by
#                             hal/package.sh, staged by build/stage-inputs.sh (camera-hal/ folder) into
#                             vendor/passport-camera-hal. Without it: modules and loader only, apps see no camera.
# The modules come with the other out-of-tree modules (PASSPORT_KERNEL_MODULES_DIR, stage-inputs.sh camera-modules/).
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/camera/passport-camera.sh:$(TARGET_COPY_OUT_VENDOR)/bin/passport-camera.sh \
    $(LOCAL_PATH)/camera/init.passport.camera.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/init.passport.camera.rc

PASSPORT_CAMERA_HAL_DIR ?= vendor/passport-camera-hal
ifneq ($(wildcard $(PASSPORT_CAMERA_HAL_DIR)/lib/hw/camera.libcamera.so),)
PRODUCT_PACKAGES += \
    android.hardware.camera.provider@2.4-impl \
    android.hardware.camera.provider@2.4-service
PRODUCT_VENDOR_PROPERTIES += \
    ro.hardware.camera=libcamera
PRODUCT_COPY_FILES += \
    $(PASSPORT_CAMERA_HAL_DIR)/lib/hw/camera.libcamera.so:$(TARGET_COPY_OUT_VENDOR)/lib/hw/camera.libcamera.so \
    $(PASSPORT_CAMERA_HAL_DIR)/lib/libcamera.so:$(TARGET_COPY_OUT_VENDOR)/lib/libcamera.so \
    $(PASSPORT_CAMERA_HAL_DIR)/lib/libcamera-base.so:$(TARGET_COPY_OUT_VENDOR)/lib/libcamera-base.so \
    $(PASSPORT_CAMERA_HAL_DIR)/lib/libc++_shared.so:$(TARGET_COPY_OUT_VENDOR)/lib/libc++_shared.so \
    $(PASSPORT_CAMERA_HAL_DIR)/lib/libcamera/ipa/ipa_softisp.so:$(TARGET_COPY_OUT_VENDOR)/lib/libcamera/ipa/ipa_softisp.so \
    $(PASSPORT_CAMERA_HAL_DIR)/share/libcamera/ipa/softisp/uncalibrated.yaml:$(TARGET_COPY_OUT_VENDOR)/share/libcamera/ipa/softisp/uncalibrated.yaml \
    $(LOCAL_PATH)/camera/camera_hal.yaml:$(TARGET_COPY_OUT_VENDOR)/etc/libcamera/camera_hal.yaml \
    $(LOCAL_PATH)/camera/android.hardware.camera.passport.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.passport.xml
endif
