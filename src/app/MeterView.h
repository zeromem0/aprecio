// The DMM (DST-210): what the multimeter measures (Dmm.h), shown as a
// multimeter shows it. From the top: the knob and the range; the main reading
// large with its unit ("VAC", "mVDC") and a bolt at 30 V AC / 60 V DC and over;
// the second reading (the frequency, on AC); a bar over the range, from the
// middle on DC; min, mean and max with when they came.
//
//   OK          AC / DC on V, mA and A
//   RUN         hold what is shown, and go on
//   AUTO        min / mean / max again
//   MODE        the Logger; OK held: the menu

#ifndef METERVIEW_H
#define METERVIEW_H

#include "Lcd.h"

namespace MeterView {

enum { STAY, MENU, LOGGER };     // what poll() asks for

void begin(Lcd& tft);            // the screen drawn (the meter is on: main.cpp powers it)
uint8_t poll(Lcd& tft);          // every turn

}
#endif
