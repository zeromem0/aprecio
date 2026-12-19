// Logger: over 60 seconds, two channels side by side: the multimeter's
// voltage (knob on V) or current (knob on mA or A) (Meter.h), every reading its
// chip sends (about five a second); and the DC voltage on the scope input
// (ScopeDc.h), five readings a second. Two views, AUTO to change:
//   60 s record   RUN starts a recording of 60 s, drawn from the left, the
//                 readings sent to the page ("log" messages)
//   live          the last 60 s, the newest at the right edge, the graph
//                 sliding left and scaled to what it shows; RUN holds it
// and four layouts, DOWN / UP: two graphs one over the other, both traces in
// one graph (the scope's scale on the right), the meter alone, the scope
// alone.
//
//   MODE        the scope view (Scope.h, SCOPE_VIEW; DSO-510), and back; the
//               DMM (DMM_APP, DST-210); without either the menu. OK held: the
//               menu

#ifndef LOGGER_H
#define LOGGER_H

#include "Lcd.h"

namespace Logger {

enum { STAY, MENU, OTHER };      // what poll() asks for; OTHER: the DMM (MODE)
void enter(Lcd& tft);           // the meter powered, the screen drawn
uint8_t poll(Lcd& tft);
void leave(bool keepMeter);     // the meter off, unless the DMM comes next

}
#endif
