# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport (part 04, 2026-12-10) from bb2droid devices/classic/android/device/gfx-sw.mk
# (commit c9880b87): the same CPU-only chain, with AOSP's own gralloc.default instead of the Classic's
# gralloc.classic, and none of the Adreno 225 blobs.
#
# BlackBerry Passport: software rendering for the headless bring-up (milestone M2). device.mk inherits this with
# PASSPORT_GFX=sw (the default). Part 05 replaces the whole file for M3 (PASSPORT_GFX=mesa).
#
# Goal at M2: SurfaceFlinger and system_server start and stay up without the GPU, so that boot can complete
# with nobody looking at the screen. A correct picture is welcome but not required.
#
# The chain (all user space):
#   apps, SurfaceFlinger -> libEGL/GLES_swiftshader (CPU) -> gralloc.default buffers (ashmem API = memfd here)
#   SurfaceFlinger (client composition only) -> composer@2.1-service (passthrough)
#     -> no hwcomposer.* module, so HWC2OnFbAdapter -> framebuffer HAL of gralloc.default -> /dev/graphics/fb0
# The kernel side is the msm DRM driver's fbdev emulation (/dev/fb0, which ueventd names /dev/graphics/fb0).
# Passport Linux sets a console font on it in its initrd, which suggests the fbdev exists; not checked under
# Android. gralloc.default page-flips when the fbdev offers a double-height virtual screen and copies
# otherwise [memory: hardware/libhardware/modules/gralloc/framebuffer.cpp, not re-read].
# If /dev/graphics/fb0 is missing, SurfaceFlinger cannot start: boot does not complete, part 02's boot budget
# returns the phone to BB10 after 1200 s, and adb (started before SurfaceFlinger) still answers meanwhile.

# --- gralloc / composer -------------------------------------------------------------------------------------
# hw_get_module("gralloc") tries ro.hardware.gralloc first (vendor.prop below says "default").
PRODUCT_PACKAGES += \
    gralloc.default \
    android.hardware.graphics.allocator@2.0-impl \
    android.hardware.graphics.allocator@2.0-service \
    android.hardware.graphics.composer@2.1-service \
    android.hardware.graphics.mapper@2.0-impl-2.1

# --- SwiftShader GLES 1.1/2.0/3.0 (external/swiftshader) [b2d builds these in 12L] ---------------------------
PRODUCT_PACKAGES += \
    libEGL_swiftshader \
    libGLESv1_CM_swiftshader \
    libGLESv2_swiftshader

# --- Properties (/vendor/build.prop) -------------------------------------------------------------------------
# Density 480: part 05's value for the 452.5 ppi panel, so M2 and M3 lay out the same.
# No Vulkan: HWUI and RenderEngine on GL.
PRODUCT_VENDOR_PROPERTIES += \
    ro.hardware.egl=swiftshader \
    ro.hardware.gralloc=default \
    ro.sf.lcd_density=480 \
    ro.opengles.version=196608 \
    ro.hwui.use_vulkan=false \
    debug.hwui.renderer=skiagl \
    debug.renderengine.backend=gles \
    ro.surface_flinger.max_frame_buffer_acquired_buffers=2 \
    ro.surface_flinger.has_wide_color_display=false \
    ro.surface_flinger.has_HDR_display=false \
    ro.surface_flinger.use_color_management=false \
    ro.surface_flinger.supports_background_blur=0

# The VINTF fragment for allocator 2.0, composer 2.1 and mapper 2.1 is manifest_graphics_sw.xml (BoardConfig.mk).

# No screen-off and no keyguard on a fresh /data (part 05's overlay does the same at M3; the two never both apply).
DEVICE_PACKAGE_OVERLAYS += device/blackberry/passport/overlay-sw
