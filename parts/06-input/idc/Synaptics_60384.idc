# SPDX-License-Identifier: GPL-3.0-or-later
# BlackBerry Passport keyboard touch surface: rmi4 device named "Synaptics 60384" ("Synaptics " + the F01 product
# ID, rmi_driver.c rmi_driver_set_input_name; the ID string is the one upstream's start script and test use).
# Android's file name replaces the blank with '_' (InputDevice.cpp isValidNameChar keeps only letters, digits,
# '-' and '_'). Both rmi4 devices have vendor 06cb and product 0, so the vendor/product file names are never tried.
#
# FALLBACK ONLY: passport-touchpadd grabs this device. When the daemon is not running, Android drives the surface as
# a pointer: one finger moves an arrow, a tap clicks, two fingers scroll (touch.deviceType pointer, gestureMode
# pointer; touch-devices documentation). It is not used for scrolling with one finger, which needs the daemon.
# PHONE-CONFIRM T1: `getevent -i` must show this exact name; if the F01 product ID differs, rename this file.
touch.deviceType = pointer
touch.gestureMode = pointer
device.internal = 1
