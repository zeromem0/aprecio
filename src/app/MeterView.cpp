// The DMM (MeterView.h): only drawing; what is measured is Dmm's.
#include "Build.h"
#ifdef DMM_APP
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include "MeterView.h"
#include "Dmm.h"
#include "Meter.h"
#include "Link.h"
#include "Theme.h"
#include "Keys.h"
#include "Din.h"

namespace MeterView {

// the zones, top to bottom
static const int16_t MAIN_Y = 24;                 // the main reading's digits (51 rows)
static const int16_t MAIN_R = 242;                // its right edge; the unit after it (to "mAAC", 72 px)
static const int16_t SEC_Y  = 84;                 // the second reading (MID, 26 rows)
static const int16_t SCALE_Y = 116, GRAPH_Y = 130, GRAPH_H = 10, GX0 = 10, GX1 = 310;
static const int16_t FIG_Y  = 152, FIG_STEP = 23; // min / mean / max, DIN SMALL
static const int16_t FOOT_Y = 229;

static bool     g_hold;
static uint32_t g_shown;                          // the reading on the screen
static uint8_t  g_digitW;                         // HUGE's widest digit: each digit gets that cell
static char     g_main[12], g_unit[6], g_sec[12]; // what is on the screen, drawn again only when it changes
static int16_t  g_barX = -1;
static int32_t  g_scaleOf = -1;
static uint8_t  g_scaleAc = 0xFF, g_pos = 0xFF;
static bool     g_bolt, g_probe;

static int16_t textW(Din::Size s, const char* t) {
    int16_t w = 0;
    for (const char* p = t; *p; p++) w += Din::advance(s, *p);
    return w;
}

// a unit in the bar (the built-in font, CP437 in Adafruit GFX's old
// numbering, one under CP437's past 0xB0): ` degree 0xF7, | micro 0xE5, ~ ohm 0xE9
static void unitSmall(Lcd& tft, const char* u) {
    for (const char* p = u; *p; p++)
        tft.print(*p == '`' ? (char)0xF7 : *p == '|' ? (char)0xE5 : *p == '~' ? (char)0xE9 : *p);
}

static void status(Lcd& tft) {
    const Dmm::Reading& r = Dmm::reading();
    tft.fillRect(0, 0, 320, Theme::BAR_H, TH.bar);
    tft.setTextSize(1);
    tft.setTextColor(TH.barText, TH.bar);
    tft.setCursor(2, Theme::BAR_TEXT_Y);
    tft.print("DMM");
    tft.setCursor(40, Theme::BAR_TEXT_Y);
    tft.setTextColor(TH.barHi, TH.bar);          // the bar's own colour that stands apart: the trace's is lost on some themes
    tft.print(Dmm::positionName(Meter::position()));
    if (Meter::position() == 7) {                 // whose temperature it is
        tft.setTextColor(TH.barText, TH.bar);
        tft.setCursor(130, Theme::BAR_TEXT_Y);
        tft.print(r.probe ? "DS18B20" : "inside the case");
    }
    g_probe = r.probe;
    if (r.num && Dmm::ranged()) {                 // the chip's range, as its full scale: "Auto  20 VDC"
        tft.setTextColor(TH.barText, TH.bar);
        tft.setCursor(130, Theme::BAR_TEXT_Y);
        char fs[16];                              // the figures right against the unit, which stays put
        snprintf(fs, sizeof(fs), "Auto %4ld ", (long)Dmm::fullScale());
        tft.print(fs);
        unitSmall(tft, r.unit);
    }
    if (g_hold) {
        tft.setCursor(286, Theme::BAR_TEXT_Y);
        tft.setTextColor(TH.err, TH.bar);
        tft.print("HOLD");
    }
    g_pos = Meter::position();
}

static void footer(Lcd& tft) {
    tft.fillRect(0, FOOT_Y - 3, 320, 14, TH.bg);
    tft.setTextSize(1);
    tft.setTextColor(TH.muted, TH.bg);
    tft.setCursor(4, FOOT_Y);
    if (Dmm::canAcdc()) tft.print("OK AC/DC  ");
    tft.print(g_hold ? "RUN go on  " : "RUN hold  ");
    tft.print("AUTO min/max  MODE logger");
}

// a lightning bolt, the sign of a dangerous voltage
static void bolt(Lcd& tft, bool on) {
    uint16_t c = on ? TH.err : TH.bg;
    tft.fillTriangle(16, 26, 4, 54, 14, 52, c);
    tft.fillTriangle(14, 46, 22, 46, 6, 78, c);
    tft.fillTriangle(16, 26, 24, 26, 14, 52, c);
    g_bolt = on;
}

// the main reading, every digit in a cell of one width set right against
// MAIN_R, so the figures stay put as the value changes
static void mainReading(Lcd& tft, const char* t, const char* unit) {
    if (strcmp(t, g_main)) {
        tft.fillRect(25, MAIN_Y - 2, MAIN_R - 25 + 2, 56, TH.bg);   // from the bolt's edge: a minus reaches x 25
        int16_t w = 0;
        for (const char* p = t; *p; p++) w += (*p >= '0' && *p <= '9') ? g_digitW : Din::advance(Din::HUGE, *p);
        int16_t x = (int16_t)(MAIN_R - w);
        Din::Text d(tft, Din::HUGE, x, MAIN_Y);
        d.color(TH.text, TH.bg);
        for (const char* p = t; *p; p++) {
            uint8_t a = Din::advance(Din::HUGE, *p), c = (*p >= '0' && *p <= '9') ? g_digitW : a;
            d.at((int16_t)(x + (c - a) / 2), MAIN_Y);
            d.write((uint8_t)*p);
            x += c;
        }
        strncpy(g_main, t, sizeof(g_main));
    }
    if (strcmp(unit, g_unit)) {
        tft.fillRect(MAIN_R + 2, MAIN_Y, 320 - MAIN_R - 2, 30, TH.bg);
        Din::Text u(tft, Din::MID, MAIN_R + 6, MAIN_Y + 2);
        u.color(TH.trace, TH.bg);
        u.print(unit);
        strncpy(g_unit, unit, sizeof(g_unit));
    }
}

// the second reading: on AC the frequency
static void second(Lcd& tft, const char* t, const char* unit) {
    char both[16];
    snprintf(both, sizeof(both), "%s|%s", t, unit);
    if (!strcmp(both, g_sec)) return;
    strncpy(g_sec, both, sizeof(g_sec));
    tft.fillRect(0, SEC_Y - 2, 320, 30, TH.bg);
    if (!*t) return;
    Din::Text d(tft, Din::MID, (int16_t)(MAIN_R - textW(Din::MID, t)), SEC_Y);
    d.color(TH.text, TH.bg);
    d.print(t);
    d.at(MAIN_R + 6, SEC_Y);
    d.color(TH.trace, TH.bg);
    d.print(unit);
}

// a scale value in tenths of the shown unit, as short as it goes: "0.5", "20"
static void printTenths(Lcd& tft, int32_t t) {
    if (t < 0) { tft.print('-'); t = -t; }
    tft.print(t / 10);
    if (t % 10) { tft.print('.'); tft.print(t % 10); }
}

// The scale under the second reading: 0 to the range's full scale in four
// steps, or on DC from minus it to plus it, 0 in the middle.
static void scale(Lcd& tft, int32_t fs, bool dc) {
    tft.fillRect(0, SCALE_Y - 2, 320, GRAPH_Y - SCALE_Y + 2, TH.bg);
    tft.setTextSize(1);
    tft.setTextColor(TH.text2, TH.bg);
    for (int8_t k = 0; k <= 4; k++) {
        int16_t x = (int16_t)(GX0 + (GX1 - GX0) * k / 4);
        int32_t t = dc ? (int32_t)fs * 10 * (k - 2) / 2 : (int32_t)fs * 10 * k / 4;
        int16_t w = 6 * (t < 0 ? 2 : 1) + (t % 10 ? 12 : 0) + (abs(t) >= 100 ? 6 : 0) + (abs(t) >= 1000 ? 6 : 0) + (abs(t) >= 10000 ? 6 : 0);
        int16_t lx = k == 0 ? x : k == 4 ? (int16_t)(x - w) : (int16_t)(x - w / 2);
        tft.setCursor(lx, SCALE_Y);
        printTenths(tft, t);
    }
    for (int8_t i = 0; i <= 40; i++) {
        int16_t x = (int16_t)(GX0 + (GX1 - GX0) * i / 40);
        tft.drawFastVLine(x, GRAPH_Y - (i % 5 ? 3 : 5), i % 5 ? 3 : 5, TH.text2);
    }
    tft.drawRect(GX0 - 1, GRAPH_Y + 1, GX1 - GX0 + 3, GRAPH_H + 2, TH.line);
    g_barX = -1;
}

// the bar, drawn by what changed only
static void graph(Lcd& tft, const Dmm::Reading& r, bool dc) {
    int16_t w = GX1 - GX0 + 1, zero = dc ? (int16_t)(GX0 + w / 2) : GX0;
    int32_t fs = r.num ? Dmm::fullScaleCounts() : 20000;   // the scale's end, in the reading's counts
    int32_t n = r.ol ? (r.n < 0 ? -fs : fs) : (r.num ? r.n : 0);
    if (n > fs) n = fs;
    if (n < -fs) n = -fs;
    int16_t x = dc ? (int16_t)(zero + (int64_t)n * (w / 2) / fs) : (int16_t)(GX0 + (int64_t)(n < 0 ? -n : n) * w / fs);
    if (x == g_barX) return;
    g_barX = x;
    int16_t a = x < zero ? x : zero, b = x < zero ? zero : x;
    tft.fillRect(GX0, GRAPH_Y + 2, w, GRAPH_H, TH.bg);
    tft.fillRect(a, GRAPH_Y + 2, (int16_t)(b - a + 1), GRAPH_H, r.ol ? TH.err : TH.text);
}

static void clock(char* b, uint8_t size, uint32_t ms) {
    uint32_t s = ms / 1000;
    if (s >= 3600) snprintf(b, size, "%lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
    else           snprintf(b, size, "%02lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
}

// Max, Average, Min, each with when it came (since the start of the figures;
// the mean: how long they have run)
static void figures(Lcd& tft, const char* unit) {
    const Dmm::Figures& f = Dmm::figures();
    static const char* const NAME[3] = { "Max", "Avg", "Min" };
    for (uint8_t i = 0; i < 3; i++) {
        int16_t y = (int16_t)(FIG_Y + i * FIG_STEP);
        tft.fillRect(60, y - 2, 260, FIG_STEP - 2, TH.bg);
        Din::Text t(tft, Din::FIG, 8, y);
        t.color(TH.muted, TH.bg);
        t.print(NAME[i]);
        if (!f.n) continue;
        char b[16], c[12];
        double x = i == 0 ? f.max : i == 2 ? f.min : f.sum / f.n;
        Dmm::format(b, sizeof(b), x);
        t.at((int16_t)(190 - textW(Din::FIG, b)), y);
        t.color(TH.text, TH.bg);
        t.print(b);
        t.at(196, y);
        t.color(TH.trace, TH.bg);
        t.print(unit);
        clock(c, sizeof(c), i == 0 ? f.tMax : i == 2 ? f.tMin : millis() - f.t0);
        tft.setTextSize(1);
        tft.setTextColor(TH.muted, TH.bg);
        tft.setCursor((int16_t)(314 - 6 * (int16_t)strlen(c)), y + 2);
        tft.print(c);
    }
}

static void show(Lcd& tft, bool all) {
    const Dmm::Reading& r = Dmm::reading();
    char m[12];
    if (!r.seq)     strcpy(m, "----");
    else if (r.ol)  strcpy(m, "OL");
    else if (r.num) {
        long v = r.n < 0 ? -r.n : r.n, div = 1;
        for (uint8_t i = 0; i < r.dp; i++) div *= 10;
        if (r.dp) snprintf(m, sizeof(m), "%s%ld.%0*ld", r.n < 0 ? "-" : "", v / div, r.dp, v % div);
        else      snprintf(m, sizeof(m), "%s%ld", r.n < 0 ? "-" : "", v);
    } else {                                      // a word of the chip's: in the second line
        strcpy(m, "----");
    }
    const char* unit = (r.num || r.ol) ? r.unit : "";
    mainReading(tft, m, unit);
    // the second reading: on AC the frequency; a word of the chip's ("AUto")
    if (r.ac == Meter::AC && r.hz) { char h[8]; snprintf(h, sizeof(h), "%u", r.hz); second(tft, h, "Hz"); }
    else if (int16_t raw = 0; r.seq && !r.num && !r.ol && Meter::position() == 1 && Link::probe(raw)) {
        // AUto with nothing on the terminals: the room's temperature meanwhile
        long t = ((raw < 0 ? -(long)raw : raw) * 10 + 8) / 16;
        char b[8];
        snprintf(b, sizeof(b), "%s%ld.%ld", raw < 0 && t ? "-" : "", t / 10, t % 10);
        second(tft, b, "`C");
    }
    else if (r.seq && !r.num && !r.ol) {
        const char* s = r.lcd;
        while (*s == ' ') s++;
        second(tft, s, "");
    }
    else second(tft, "", "");
    bool dc = r.ac == Meter::DC;
    int32_t fs = r.num ? Dmm::fullScale() : 2;
    if (all || fs != g_scaleOf || (uint8_t)dc != g_scaleAc) { scale(tft, fs, dc); g_scaleOf = fs; g_scaleAc = dc; status(tft); }
    else if (r.probe != g_probe) status(tft);
    graph(tft, r, dc);
    bool h = Dmm::hazard();
    if (all || h != g_bolt) bolt(tft, h);
    figures(tft, unit);
}

void begin(Lcd& tft) {
    g_digitW = 0;
    for (char c = '0'; c <= '9'; c++) {
        uint8_t a = Din::advance(Din::HUGE, c);
        if (a > g_digitW) g_digitW = a;
    }
    g_hold = false;
    g_main[0] = g_unit[0] = g_sec[0] = 1; g_main[1] = g_unit[1] = g_sec[1] = 0;   // nothing matches: all drawn
    g_scaleOf = -1;
    Dmm::clear();
    tft.fillScreen(TH.bg);
    status(tft);
    footer(tft);
    show(tft, true);
    g_shown = Dmm::reading().seq;
    Keys::sync();
}

uint8_t poll(Lcd& tft) {
    uint8_t ok = Keys::press(Keys::OK);
    if (ok == Keys::LONG) return MENU;
    if (Keys::hit(Keys::MODE)) return LOGGER;
    if (ok == Keys::SHORT) Dmm::acdc();
    if (Keys::hit(Keys::RUN))  { g_hold = !g_hold; status(tft); footer(tft); }
    if (Keys::hit(Keys::AUTO)) Dmm::clear();
    if (Meter::position() != g_pos) { status(tft); footer(tft); }
    const Dmm::Reading& r = Dmm::reading();
    if (g_hold || r.seq == g_shown) return STAY;
    g_shown = r.seq;
    show(tft, false);
    return STAY;
}

}  // namespace MeterView
#endif
