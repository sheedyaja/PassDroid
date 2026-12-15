# SPDX-License-Identifier: GPL-3.0-or-later
# Audio (part 08): speaker and handset mic on the WCD9320 through the ADSP, as on boot 35.
#   audio.primary.passport   HAL (audio/hal/audio_hw.c); without the card it behaves like the AOSP stub
#   passport-sound.sh + rc   one module load and ADSP start per boot, only with persist.vendor.passport.sound=1
#   policy                   speaker, earpiece (unused unless persist.vendor.passport.audio.ear=1), mic at 48 kHz mono
# The sound modules come with the other out-of-tree modules (PASSPORT_KERNEL_MODULES_DIR); the ADSP firmware comes
# from the user's own BB10 at run time (passport-sound.sh), never from the image.
PRODUCT_PACKAGES += \
    android.hardware.audio@6.0-impl \
    android.hardware.audio.effect@6.0-impl \
    android.hardware.audio.service \
    audio.primary.default \
    audio.primary.passport \
    audio.r_submix.default \
    libtinyalsa
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/audio/passport-sound.sh:$(TARGET_COPY_OUT_VENDOR)/bin/passport-sound.sh \
    $(LOCAL_PATH)/audio/init.passport.sound.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/init.passport.sound.rc \
    $(LOCAL_PATH)/audio/primary_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/primary_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/audio_policy_configuration_generic.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/r_submix_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/r_submix_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/surround_sound_configuration_5_0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/surround_sound_configuration_5_0.xml \
    frameworks/av/services/audiopolicy/config/audio_policy_volumes.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_volumes.xml \
    frameworks/av/services/audiopolicy/config/default_volume_tables.xml:$(TARGET_COPY_OUT_VENDOR)/etc/default_volume_tables.xml \
    frameworks/av/media/libeffects/data/audio_effects.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_effects.xml
