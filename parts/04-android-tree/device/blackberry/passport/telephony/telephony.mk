# SPDX-License-Identifier: GPL-3.0-or-later
# Passport telephony (part 12): SIM, network, LTE and mobile data through the modem BB10 left running. Data is on
# (passport-bamdmux, WDS IPv4 family preference first, as BB10); SMS and voice stay off in libq20-ril until their
# props say "on".
PRODUCT_PACKAGES += \
    rild \
    libq20-ril \
    passport-radio
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/telephony/passport-ril.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/passport-ril.rc \
    $(LOCAL_PATH)/telephony/android.hardware.telephony.gsm.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.telephony.gsm.xml
PRODUCT_VENDOR_PROPERTIES += \
    vendor.rild.libpath=/vendor/lib/libq20-ril.so \
    vendor.rild.libargs=-d\ /dev/smdcntl0\ -i\ rmnet0\ -l\ auto \
    ro.vendor.q20.ril.data_default=on \
    vendor.q20.ril.ipfam=1 \
    ro.telephony.default_network=9 \
    keyguard.no_require_sim=true
