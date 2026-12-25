// 1-Wire (Dallas / Maxim) listened to on its data wire, while another master
// talks: the reset and the presence answer, the bytes after them, the sensors'
// ROM codes and the temperatures they give. Nothing is ever sent.
//
// Named only on something no other line does by chance: a ROM code or a
// scratchpad whose CRC-8 holds, or two transactions each opened by a reset, a
// presence and commands that exist.

#ifndef DALLAS_H
#define DALLAS_H

#include <stdint.h>

namespace Dallas {

const uint32_t MIN_HZ = 500000;         // a "1" is low for 1..15 us: no use listening slower

struct Dev {
    uint8_t rom[8];
    bool    hasRom, hasT;
    int16_t t16;                        // sixteenths of a degree C
};

void begin();                           // forgets all; off until listen()
// Goes on at this rate, the line resting at restCounts, 0 V at zeroCounts;
// what was found is kept, a transaction under way is not. hz 0 (or too slow): off.
void listen(uint32_t hz, uint16_t zeroCounts, uint16_t restCounts);
void feed(const uint16_t* s, uint16_t n, bool overrun);     // from block()

bool     found();                       // it is 1-Wire
bool     busy();                        // a transaction in the last moments
uint8_t  count();                       // sensors told apart, 4 at most
Dev      dev(uint8_t i);
uint32_t news();                        // changes when a ROM or a temperature came
uint16_t lowest();                      // the lowest sample of the line's lows
const char* family(const Dev& d);       // "DS18B20", ... or nullptr

}
#endif
