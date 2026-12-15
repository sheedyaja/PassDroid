# SPDX-License-Identifier: GPL-3.0-or-later
# BlackBerry Passport: installs part 06 (input). Part 06 ships no makefile; this file follows its install table
# (parts/06-input/DESIGN.md §7). device.mk inherits it with inherit-product-if-exists; it does nothing unless
# install-device-tree.sh copied part 06 to $(PASSPORT_INPUT_DIR).
#
# The daemons and the late module loader start only after sys.boot_completed (part 06's init.passport.input.rc,
# installed by its Android.bp through init_rc), so nothing in the boot waits on input. The keypad and rmi4
# modules are kept out of every early path (BoardConfig.mk: no ramdisk modules, modules.blocklist, ueventd.rc).

PASSPORT_INPUT_DIR := device/blackberry/passport/input

ifneq ($(wildcard $(PASSPORT_INPUT_DIR)/keysd/Android.bp),)

# Daemons and scripts (Soong modules of part 06's keysd/ and touchpadd/ Android.bp).
PRODUCT_PACKAGES += \
    passport-keysd \
    passport-input-modules.sh \
    passport-touchpadd \
    passport-touchpadd-start.sh

# Key layouts, character maps, input device configurations. Not touchscreen.idc.template: the display touch
# controller's name is not known until the phone shows it (part 06). No Vendor_0001_Product_0001* file (part 06 K1).
PASSPORT_INPUT_KL := kpwr-poll passport-keys qcom-spmi-keypad
PASSPORT_INPUT_KCM := passport-keys qcom-spmi-keypad
PASSPORT_INPUT_IDC := Synaptics_60384 passport-keys passport-touchpadd-touch passport-touchpadd qcom-spmi-keypad
PRODUCT_COPY_FILES += \
    $(foreach f,$(PASSPORT_INPUT_KL),$(PASSPORT_INPUT_DIR)/keylayout/$(f).kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/$(f).kl) \
    $(foreach f,$(PASSPORT_INPUT_KCM),$(PASSPORT_INPUT_DIR)/keychars/$(f).kcm:$(TARGET_COPY_OUT_VENDOR)/usr/keychars/$(f).kcm) \
    $(foreach f,$(PASSPORT_INPUT_IDC),$(PASSPORT_INPUT_DIR)/idc/$(f).idc:$(TARGET_COPY_OUT_VENDOR)/usr/idc/$(f).idc)

# Hides part 06's unused pad-mode virtual device from Android. No other part ships this file today; a later part
# that needs it must merge its entries into part 06's copy rather than install a second one.
PRODUCT_COPY_FILES += \
    $(PASSPORT_INPUT_DIR)/configs/excluded-input-devices.xml:$(TARGET_COPY_OUT_VENDOR)/etc/excluded-input-devices.xml

# The physical keyboard is always attached: part 06 wants the on-screen keyboard shown anyway
# (Settings.Secure.SHOW_IME_WITH_HARD_KEYBOARD = 1). That is a setting, not a resource: init.passport.rc sets it
# once after boot completed, only while it is unset (passport-bringup.sh ime-default), so a user's choice stays.

endif
