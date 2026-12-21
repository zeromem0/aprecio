// The signal generator output, DAC1 on PA4 (both instruments; FNIRSI drives
// it the same way: a table of 100 values per period, sent to the DAC by DMA2
// channel 3 at each trigger from a timer). FNIRSI's trigger is TMR6; here it
// is TMR5, since TMR6 times the DSO-510's Cal out test line. What it puts
// out is a setting (Config::genOut): nothing, or a fixed wave.

#ifndef GEN_H
#define GEN_H

namespace Gen {

// Sets the output as the setting has it. After the clock is settled.
void apply();

}
#endif
