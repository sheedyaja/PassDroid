# SPDX-License-Identifier: GPL-3.0-or-later
# Part 05 (graphics): product fragment for device/blackberry/passport.
# Part 04 includes it from device.mk (after copying this folder to $(PASSPORT_GRAPHICS_DIR)):
#     $(call inherit-product, device/blackberry/passport/graphics/device-graphics.mk)
# A headless M2 build leaves it out. Design: DESIGN.md. Checked by check-graphics.py.

PASSPORT_GRAPHICS_DIR ?= device/blackberry/passport/graphics

# --- OpenGL ES: Mesa freedreno (aospext). GLES 3.0 on Adreno 330; no Vulkan anywhere. ----------------------
# Mesa >= 25 has no libglapi (aospext meson_mesa3d.mk installs it only for Mesa < 25.0).
PRODUCT_PACKAGES += \
    libEGL_mesa \
    libGLESv1_CM_mesa \
    libGLESv2_mesa \
    libgallium_dri \
    libgbm_mesa \
    dri_gbm

# --- Buffers: minigbm gralloc4 with the gbm_mesa backend (aospext, GloDroid patches) ------------------------
PRODUCT_PACKAGES += \
    android.hardware.graphics.allocator@4.0-service.minigbm_gd \
    android.hardware.graphics.mapper@4.0-impl.minigbm_gd \
    libminigbm_gralloc_gd \
    libgbm_mesa_wrapper

# --- Display: drm_hwcomposer (external/drm_hwcomposer, Soong) behind the HIDL composer 2.4 passthrough -------
PRODUCT_PACKAGES += \
    android.hardware.graphics.composer@2.4-impl \
    android.hardware.graphics.composer@2.4-service \
    hwcomposer.drm

# --- Screen brightness (light/) ---
PRODUCT_PACKAGES += android.hardware.lights-service.passport

# --- Init: allocator service and the Mesa environment ------------------------------------------------------
# /vendor/etc/init/*.rc are read by init at start, so no import line is needed.
PRODUCT_COPY_FILES += \
    $(PASSPORT_GRAPHICS_DIR)/init/android.hardware.graphics.allocator@4.0-service.minigbm_gd.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/android.hardware.graphics.allocator@4.0-service.minigbm_gd.rc \
    $(PASSPORT_GRAPHICS_DIR)/init/init.passport.graphics.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/init.passport.graphics.rc

# --- Adreno 330 microcode (linux-firmware qcom/a330_pm4.fw, qcom/a330_pfp.fw) ------------------------------
# Never committed (AGENTS.md rule 5). The build host keeps them outside the repo; firmware.md says where they
# come from and their sha256. They land in /vendor/firmware/qcom/; part 02's fw-import copies /vendor/firmware
# into the tmpfs that firmware_class.path names before any graphics HAL starts.
PASSPORT_GPU_FIRMWARE_DIR ?= vendor/passport-firmware
PASSPORT_GPU_FIRMWARE := qcom/a330_pm4.fw qcom/a330_pfp.fw
$(foreach f,$(PASSPORT_GPU_FIRMWARE),\
    $(if $(wildcard $(PASSPORT_GPU_FIRMWARE_DIR)/$(f)),,\
        $(error part 05: $(PASSPORT_GPU_FIRMWARE_DIR)/$(f) is missing; see device/blackberry/passport/graphics/firmware.md)))
PRODUCT_COPY_FILES += \
    $(foreach f,$(PASSPORT_GPU_FIRMWARE),$(PASSPORT_GPU_FIRMWARE_DIR)/$(f):$(TARGET_COPY_OUT_VENDOR)/firmware/$(f))

# --- Properties ---------------------------------------------------------------------------------------------
# Density: 1440x1440 on a 4.5-inch diagonal = 452.5 ppi; 480 (xxhdpi) gives a 480 dp wide screen. DESIGN.md.
PRODUCT_VENDOR_PROPERTIES += \
    ro.sf.lcd_density=480 \
    ro.hardware.egl=mesa \
    ro.hardware.hwcomposer=drm \
    ro.opengles.version=196608 \
    vendor.gralloc.minigbm.backend=gbm_mesa \
    ro.hwui.use_vulkan=false \
    debug.hwui.renderer=skiagl \
    debug.renderengine.backend=skiaglthreaded \
    vendor.hwc.drm.use_overlay_planes=0 \
    ro.surface_flinger.max_frame_buffer_acquired_buffers=3 \
    ro.surface_flinger.has_wide_color_display=false \
    ro.surface_flinger.has_HDR_display=false \
    ro.surface_flinger.use_color_management=false \
    ro.surface_flinger.supports_background_blur=0

# --- Screen-off for bring-up (screen-off.md): Android never blanks the panel by itself ----------------------
# Static overlay (still supported in 12L): SettingsProvider defaults for a fresh /data.
DEVICE_PACKAGE_OVERLAYS += $(PASSPORT_GRAPHICS_DIR)/overlay
