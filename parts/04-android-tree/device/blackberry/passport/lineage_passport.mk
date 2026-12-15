# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport (part 04, 2026-12-10) from bb2droid devices/classic/android/device/lineage_classic.mk.
#
# BlackBerry Passport (SQW100-1): LineageOS 19.1 product definition.
#
# Wi-Fi only: there is no RIL (the modem is part 09). Same base as bb2droid's Wi-Fi-only build:
# common_mini_tablet_wifionly.mk (LineageOS common_mini.mk + LatinIME) and AOSP's aosp_base.mk.

$(call inherit-product, vendor/lineage/config/common_mini_tablet_wifionly.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/aosp_base.mk)

# Device-specific configuration
$(call inherit-product, device/blackberry/passport/device.mk)

## Everything below must come after all inherits
PRODUCT_DEVICE := passport
PRODUCT_NAME := lineage_passport
PRODUCT_BRAND := BlackBerry
PRODUCT_MODEL := Passport
PRODUCT_MANUFACTURER := BlackBerry

# The phone never had a stock Android build, so there is no fingerprint to imitate; the build's default is used.
# No number that identifies a phone (serial number, IMEI, MAC) is written anywhere in this tree.
