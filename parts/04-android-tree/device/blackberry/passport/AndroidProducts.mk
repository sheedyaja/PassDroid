# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport (part 04, 2026-12-10) from bb2droid devices/classic/android/device/AndroidProducts.mk.
#
# BlackBerry Passport (SQW100-1): LineageOS 19.1. Location in the source tree: device/blackberry/passport.
# Only userdebug and eng: the bring-up needs permissive SELinux and the su domain (BoardConfig.mk, "SELinux").

PRODUCT_MAKEFILES := \
    $(LOCAL_DIR)/lineage_passport.mk

COMMON_LUNCH_CHOICES := \
    lineage_passport-userdebug \
    lineage_passport-eng
