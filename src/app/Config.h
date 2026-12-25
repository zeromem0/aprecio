// The settings: the theme, how the sender exports, and when the unit
// switches itself off.
//
// Kept in the last page of the flash over a power cycle (Config.cpp), on
// both units; from RAM (RAM_RUN) only the defaults.

#ifndef CONFIG_H
#define CONFIG_H

#include "Build.h"
#include <stdint.h>

namespace Config {

extern uint8_t format;          // Export::RAW or DUMP
extern uint8_t block;           // which of the block sizes

extern uint8_t autoOff;         // which of the auto-off times

// What the tester opens on: AprecID, the menu, AprecID on made-up lines, or
// the Logger (only where the menu has it; elsewhere the menu), or the game
// (Game.h).
// Kept in flash with the rest (Config.cpp); the menu when nothing is kept, or
// when the start found something to say (image CRC, the clock).
// The DMM (DMM_APP, DST-210) last, so that what is kept in flash means the same
// on every build; where there is no DMM it is not offered.
enum { START_INSP, START_MENU, START_DEMO, START_LOG, START_GAME, START_DMM };
#ifdef DMM_APP
const uint8_t NSTART = START_DMM + 1;
#else
const uint8_t NSTART = START_DMM;
#endif
extern uint8_t startup;
const char* startupName(uint8_t i);

// The inspector reads made-up lines (DemoSig.cpp) instead of the input: on
// with Startup "Demo" (and always in the demo build), so that it is said on
// the settings page, and the bar says DEMO.
extern bool demo;

// The inspector starts again by itself when the line under the probe
// changes, and beeps at each result: the probe taken from pad to pad, no
// hand off the board for RUN. On at start.
extern bool handsOff;

// The calibration output (CalOut.cpp): the 1 kHz square wave, a test line,
// or nothing. The square wave is first: a record kept by an older version
// has 0 here.
enum { CAL_1K, CAL_TTL, CAL_OFF, NCAL };
extern uint8_t calOut;
const char* calOutName(uint8_t i);

// The signal generator (Gen.cpp, DAC1 = PA4): off, or a fixed wave of about
// 0.1..3.0 V, or a TTL test line at 9600 8N1. Off is 0: a record kept by an older version has 0 there.
enum { GEN_OFF, GEN_SINE, GEN_SQUARE, GEN_TRI, GEN_SINE50, GEN_TTL, NGEN };
extern uint8_t genOut;
const char* genOutName(uint8_t i);

const uint8_t NBLOCK = 4;
const uint8_t NAUTOOFF = 3;
uint32_t autoOffMs();           // 0: never
const char* autoOffName(uint8_t i);
uint16_t blockSize();           // 0: everything in one
uint16_t blockSizeAt(uint8_t i);

void load();                    // at start; defaults if nothing valid is there
bool save();                    // only writes if something differs; false: it did not take

// The Wi-Fi bridge (apre-c3, on USART3: LINK_UART3, DST-210): its radio on or
// off, told to it in every tick. Off at every power-on: on only when turned
// on in Settings (the record has a byte for it, not read back).
extern bool wifi;

}
#endif
