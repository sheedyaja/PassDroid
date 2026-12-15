# SPDX-License-Identifier: GPL-3.0-or-later
# BlackBerry Passport: virtual touchscreen "passport-touchpadd-touch" (passport-touchpadd, drag scrolling).
# It declares INPUT_PROP_DIRECT and a 0..1439 square, the panel's 1440x1440; Android scales it to the display.
# A scroll on the keyboard surface becomes one finger dragging on this device, so Android's own fling follows the
# lift. Vendor 7070 product 0004: Android tries Vendor_7070_Product_0004*.idc first; none exist, so this name is used.
touch.deviceType = touchScreen
touch.orientationAware = 1
device.internal = 1
