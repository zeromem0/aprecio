// What a build has, decided once from its -D flags (platformio.ini,
// tools/local.ini), so that every file asks the same question the same way.
#ifndef BUILD_H
#define BUILD_H

// The multimeter as an app of its own, "DMM" in the menu (MeterView.h,
// Dmm.h): a unit with the meter (DST-210), a menu with room for it (no USB
// Sender), flash for the view (not the builds run from RAM).
#if defined(NO_USB_SENDER) && !defined(NO_METER) && !defined(NO_METER_VIEW)
#define DMM_APP
#endif

#endif
