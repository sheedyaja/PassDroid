# SPDX-License-Identifier: GPL-3.0-or-later
# BlackBerry Passport, part 07: board-side makefile fragment (included from part 04's BoardConfig.mk).

# Wi-Fi. BOARD_WLAN_DEVICE is deliberately NOT set: every value selects a vendor libwifi-hal written for a vendor
# driver (bcmdhd, qcwcn, ...) and the fallback library only returns WIFI_ERROR_NOT_SUPPORTED
# (frameworks/opt/net/wifi/libwifi_hal/Android.mk, android12L-release). No android.hardware.wifi service is built.
BOARD_WPA_SUPPLICANT_DRIVER := NL80211
WPA_SUPPLICANT_VERSION := VER_0_8_X
WPA_SUPPLICANT_USE_HIDL := true
WIFI_HIDL_UNIFIED_SUPPLICANT_SERVICE_RC_ENTRY := true
# No BOARD_WPA_SUPPLICANT_PRIVATE_LIB: with it empty, wpa_supplicant is built with ANDROID_LIB_STUB
# (wpa_supplicant/Android.mk), which is right for brcmfmac (no vendor driver commands).
# No hostapd: hotspot is out of scope.

# Bluetooth.
BOARD_HAVE_BLUETOOTH := true

# SELinux: nothing yet. sepolicy/file_contexts is a draft whose types have no .te file; adding the folder to
# BOARD_VENDOR_SEPOLICY_DIRS now would fail the build. Enable it together with the .te files (sepolicy/SELINUX.md).
#BOARD_VENDOR_SEPOLICY_DIRS += device/blackberry/passport/connectivity/sepolicy

# VINTF. Only Bluetooth: the wpa_supplicant and health services install their own fragments (seen in the built image).
# It is here and not in device-connectivity.mk, because BoardConfig.mk starts DEVICE_MANIFEST_FILE with := after the
# product files are read, which silently dropped it: btlinux then exits every 5 s as undeclared (phone, 2026-12-11).
DEVICE_MANIFEST_FILE += device/blackberry/passport/connectivity/manifest_bluetooth.xml
