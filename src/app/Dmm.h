// The multimeter as a measurement (DST-210): what the meter's chip sends
// (Meter.h, the acquisition) turned into a reading in volts or amps with its
// AC or DC, unit and range, and the figures kept over it (min, mean, max and
// when). Nothing here draws: the DMM view (MeterView.h) only shows what is
// here, so that what is measured and how it is shown stay apart.
#ifndef DMM_H
#define DMM_H

#include <stdint.h>

namespace Dmm {

struct Reading {
    uint32_t seq;        // counts the readings; 0: none yet
    uint8_t  pos;        // the knob (Meter.h, 1..10)
    bool     num;        // a number (not a word: "AUto", "L1uE"...)
    bool     ol;         // over the range
    int32_t  n;          // the digits, signed, 19999 at most
    uint8_t  dp;         // digits after the point
    double   x;          // the value in V or A (elsewhere what the LCD shows)
    uint8_t  ac;         // Meter::AC, Meter::DC or 0
    uint16_t hz;         // on AC: the frequency
    char     unit[6];    // as shown: "VAC", "mVDC", "|ADC", "k~", "kHz", "`C" (` degree, | micro, ~ ohm), ""
    bool     probe;      // temperature off the DS18B20 (Meter.h)
    char     lcd[6];     // the chip's LCD as text, for the words
};

// Min, mean and max of the numbers since clear(), the knob turned or AC/DC
// changed; when each came, in ms after the start.
struct Figures {
    uint32_t n;
    double   min, max, sum;
    uint32_t t0;         // millis() at the start
    uint32_t tMin, tMax; // ms after t0
    int8_t   exp;        // the last reading's unit and decimals: the figures are shown in them
    uint8_t  dp;
};

void poll();                     // every turn: takes a new reading of the meter's
const Reading& reading();
const Figures& figures();
void clear();
bool acdc();                     // V, mA, A: AC to DC or back (false elsewhere)
bool canAcdc();
const char* positionName(uint8_t pos);
// the range the reading is on, as its full scale in the shown unit: on V and A
// the chip's (19999 counts: 2, 20, 200...), elsewhere 10, 20, 50... as the
// reading needs; and the same in counts (the reading's n)
bool ranged();
int32_t fullScale();
int32_t fullScaleCounts();
// a dangerous voltage on the terminals: 30 V AC or 60 V DC and over
bool hazard();
// a figure as text in the unit and decimals of the last reading ("-1.4132")
void format(char* b, uint8_t size, double x);

}
#endif
