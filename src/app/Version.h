// What the start screen says this firmware is, so that one build is not
// taken for another once several are about. One version for every unit
// (aprecio, from 0.50): raise FW_VERSION with each build that goes to an
// instrument; the date is the compiler's.

#ifndef VERSION_H
#define VERSION_H

// FW_NAME: the firmware; DEV_NAME: the unit, as "dev" in "hello" (the page
// tells the units apart by it).
#if defined(BOARD_210)
#define FW_NAME     "APRE-210"
#define DEV_NAME    "DST-210"
#elif defined(BOARD_510)
#define FW_NAME     "APRE-510"
#define DEV_NAME    "DSO-510"
#else
#error "BOARD_210 or BOARD_510 (platformio.ini)"
#endif

#if defined(ZX)
#define FW_VERSION "0.88zx"     // zx_*: flash_* with the Spectrum (src/zx), local
#elif defined(SOLO)
#define FW_VERSION "0.88s"      // solo_510: on its own, in the place of the FNIRSI application
#elif defined(LINK_UART3)
#define FW_VERSION "0.88w"      // c3_210: flash_210 with Link also on USART3 (apre-c3, Wi-Fi), local
#elif defined(NO_USB_SENDER)
#define FW_VERSION "0.88"       // flash_*: no USB Sender, AprecID first in the menu
#else
#define FW_VERSION "0.88u"      // t232_*: with the USB Sender, local
#endif
#define FW_DATE     __DATE__

#endif
