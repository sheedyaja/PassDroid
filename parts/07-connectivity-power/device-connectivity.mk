# SPDX-License-Identifier: GPL-3.0-or-later
# BlackBerry Passport, part 07: product-side makefile fragment for Wi-Fi, Bluetooth, battery and charger.
# Part 04 includes it from device.mk:   $(call inherit-product, $(LOCAL_PATH)/connectivity/device-connectivity.mk)
# and the board half from BoardConfig.mk:   include $(LOCAL_PATH)/connectivity/BoardConfig-connectivity.mk
# It assumes this part's folder is copied to device/blackberry/passport/connectivity/. Not built yet: no Android
# build host exists for this project (HANDOFF.md).
P7 := device/blackberry/passport/connectivity

# --- Wi-Fi: mainline brcmfmac over nl80211, supplicant HAL only, no vendor Wi-Fi HAL --------------------------
# Without android.hardware.wifi in the manifest the framework uses the existing interface named by wifi.interface
# (default wlan0) (packages/modules/Wifi WifiNative.java, handleIfaceCreationWhenVendorHalNotSupported).
PRODUCT_PACKAGES += \
    wpa_supplicant \
    wpa_supplicant.conf
PRODUCT_VENDOR_PROPERTIES += wifi.interface=wlan0
PRODUCT_COPY_FILES += \
    $(P7)/wifi/wpa_supplicant_overlay.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/wpa_supplicant_overlay.conf \
    $(P7)/wifi/p2p_supplicant_overlay.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/p2p_supplicant_overlay.conf \
    frameworks/native/data/etc/android.hardware.wifi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.xml
DEVICE_PACKAGE_OVERLAYS += $(P7)/overlay
PRODUCT_PACKAGES += PassportWifiOverlay

# --- Bluetooth: kernel hci0 (hci_uart + hci_bcm) through the HCI user channel ------------------------------------
PRODUCT_PACKAGES += android.hardware.bluetooth@1.1-service.btlinux
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.bluetooth.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth.xml \
    frameworks/native/data/etc/android.hardware.bluetooth_le.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth_le.xml

# --- Battery and charger: health HAL 2.1 default implementation on /sys/class/power_supply ------------------------
PRODUCT_PACKAGES += \
    android.hardware.health@2.1-impl \
    android.hardware.health@2.1-service

# --- Glue scripts and init fragment ----------------------------------------------------------------------------
PRODUCT_COPY_FILES += \
    $(P7)/init/init.passport.connectivity.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/hw/init.passport.connectivity.rc \
    $(P7)/seccomp/mediaextractor.policy:$(TARGET_COPY_OUT_VENDOR)/etc/seccomp_policy/mediaextractor.policy \
    $(P7)/seccomp/mediaswcodec.policy:$(TARGET_COPY_OUT_VENDOR)/etc/seccomp_policy/mediaswcodec.policy \
    $(P7)/bin/passport-net.sh:$(TARGET_COPY_OUT_VENDOR)/bin/passport-net.sh \
    $(P7)/bin/passport-hw.sh:$(TARGET_COPY_OUT_VENDOR)/bin/passport-hw.sh \
    $(P7)/bin/passport-bt-addr.sh:$(TARGET_COPY_OUT_VENDOR)/bin/passport-bt-addr.sh \
    $(P7)/bin/passport-fw.sh:$(TARGET_COPY_OUT_VENDOR)/bin/passport-fw.sh

# udhcpc for ip=dhcp in the headless network file: a static armhf busybox (GPL-2.0; the same binary part 02 puts
# in the initrd, BUSYBOX of mk-android-initrd.sh). Set PASSPORT_BUSYBOX to its path; without it, headless Wi-Fi
# works only with a static ip= (passport-net.sh says so in the boot log).
# The name must start with "busybox": under any other name busybox looks for an applet of that name.
ifneq ($(PASSPORT_BUSYBOX),)
PRODUCT_COPY_FILES += $(PASSPORT_BUSYBOX):$(TARGET_COPY_OUT_VENDOR)/bin/busybox-passport
endif
