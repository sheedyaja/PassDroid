# SPDX-License-Identifier: GPL-3.0-or-later
# Part 05 (graphics): BoardConfig fragment for device/blackberry/passport.
# Part 04 copies this folder to $(PASSPORT_GRAPHICS_DIR) and includes this file from BoardConfig.mk:
#     include device/blackberry/passport/graphics/BoardConfigGraphics.mk
# Design: DESIGN.md. Checked by check-graphics.py.
#
# Stack: Mesa 26.2.7 freedreno (a3xx, GLES 3.0, no Vulkan) and minigbm gbm_mesa, both built with meson by
# aospext; drm_hwcomposer from the tree (Soong) behind the composer 2.4 passthrough service.

PASSPORT_GRAPHICS_DIR ?= device/blackberry/passport/graphics

# --- Mesa (aospext meson_mesa3d.mk) ----------------------------------------------------------------------
# Never set BOARD_MESA3D_USES_MESON_BUILD: it switches on Mesa's own android/Android.mk, which would define
# the same modules a second time.
BOARD_BUILD_AOSPEXT_MESA3D := true
BOARD_MESA3D_SRC_DIR := vendor/passport/mesa3d
# aospext applies every *.patch here with "patch -f -p1", in name order (tools/makefile_base.mk).
BOARD_MESA3D_PATCHES_DIRS := $(PASSPORT_GRAPHICS_DIR)/mesa-patches
# Adreno 330 only. msm is the only kernel interface (no kgsl). No Vulkan driver: a3xx has none.
BOARD_MESA3D_GALLIUM_DRIVERS := freedreno
BOARD_MESA3D_VULKAN_DRIVERS :=
# libgbm_mesa + gbm/dri_gbm.so, which the minigbm gbm_mesa backend allocates through.
BOARD_MESA3D_BUILD_LIBGBM := true
BOARD_MESA3D_EXTRA_MESON_ARGS := -Dfreedreno-kmds=msm

# --- minigbm gralloc4 with the gbm_mesa backend (aospext meson_minigbm.mk) ---------------------------------
BOARD_BUILD_AOSPEXT_MINIGBM := true
BOARD_MINIGBM_SRC_DIR := vendor/passport/minigbm
BOARD_MINIGBM_PATCHES_DIRS := $(PASSPORT_GRAPHICS_DIR)/minigbm-patches

# drm_hwcomposer comes from external/drm_hwcomposer (Soong, hwcomposer.drm). Do not build a second copy.
BOARD_BUILD_AOSPEXT_DRMHWCOMPOSER :=

# --- VINTF and SELinux -------------------------------------------------------------------------------------
DEVICE_MANIFEST_FILE += \
    $(PASSPORT_GRAPHICS_DIR)/vintf/android.hardware.graphics.allocator@4.0.xml \
    $(PASSPORT_GRAPHICS_DIR)/vintf/android.hardware.graphics.mapper@4.0.xml \
    $(PASSPORT_GRAPHICS_DIR)/vintf/android.hardware.graphics.composer@2.4.xml

BOARD_VENDOR_SEPOLICY_DIRS += $(PASSPORT_GRAPHICS_DIR)/sepolicy
