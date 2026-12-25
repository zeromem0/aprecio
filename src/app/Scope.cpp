// The scope view (Scope.h).
#include <Arduino.h>
#include "Scope.h"
#include "Build.h"
#include "Acquire.h"
#include "Frontend.h"
#include "Keys.h"
#include "Link.h"
#include "Pins.h"
#include "Theme.h"

#define REG(a) (*(volatile uint32_t *)(a))

#ifdef ZX
extern unsigned char zx_ram[];             // Zx.cpp: the Spectrum's 48 kB
#endif

namespace Scope {

// --- the capture ------------------------------------------------------------
// Above the build's 64 kB; the screen picture for the page (Link.cpp) uses the
// same place, so while the scope is on, Link reads the screen a row at a time.
// With the Spectrum the build's own variables reach past 0x20026000: there the
// capture goes in the Spectrum's 48 kB, idle while the tester runs (a first try
// at 0x20010000 wrote over the tester's variables, 2026-12-16). With EOPB0
// leaving 96 kB of RAM the stack starts at 0x20018000: 24 kB only.
#ifdef ZX
static volatile uint8_t* const BUF = (volatile uint8_t*)::zx_ram;
static const uint32_t N_MAX = 48000;
#else
static volatile uint8_t* const BUF = (volatile uint8_t*)0x20010000u;
static const uint32_t N_MAX = 64000;        // the DMA counts to 65 535
#endif
static uint32_t N_SINGLE = N_MAX;
static const uint32_t N_RUN    = 900;       // three screens: room to find the edge
static const uint32_t PRE_RUN  = 300;       // the trigger a screen in
// From 3 MS/s up the interrupt comes late by more samples than a screen (the
// core's EXTI dispatch, the moments USB or the screen keep interrupts off):
// at 2 us/div the edge was found nowhere near (2026-12-16). There the capture
// keeps more before the trigger, for the search back to reach the edge.
static const uint32_t FAST_HZ  = 3000000;
static const uint32_t N_FAST   = 1800, PRE_FAST = 900;

// The plot: 300 samples across at the closest, 10 divisions of 30; 200 rows
// for the converter's 256 levels, 8 divisions of 25.
static const int16_t  PW = 300, PY = 21, PH = 200, DIVX = 30, DIVY = 25;
static const int16_t  TRIG_X = 75;          // where the trigger sits on a running screen

// time/div in ns and the rate for it (30 samples a division, every one a
// whole divisor of the 240 MHz the timer runs at).
static const uint32_t TDIV_NS[] = { 1000, 2000, 5000, 10000, 20000, 50000, 100000, 200000, 500000,
                                    1000000, 2000000, 5000000, 10000000, 20000000, 50000000, 100000000 };
static const uint8_t  NTB = sizeof(TDIV_NS) / sizeof(TDIV_NS[0]);

enum { RUNNING, SINGLE, STOPPED };
static uint8_t  g_state;
static uint8_t  g_tb = 6;                   // 100 us/div
static bool     g_falling;
static bool     g_dc = true;                // the coupling: DC, or AC (POWER, short)
static uint8_t  g_level = 128;              // the trigger level, a converter byte
static uint32_t g_n, g_pre, g_post;         // the capture under way
static uint32_t g_armUs, g_armMs;
static bool     g_armed;                    // EXTI0 on
static bool     g_auto;                     // the last capture was taken without a trigger
// AUTO, a step per capture: the range on 10 ms/div, the edges counted there,
// the time base walked slower until whole periods show, the range once more.
enum { A_OFF, A_RANGE, A_COUNT, A_WALK, A_RANGE2 };
static uint8_t  g_ap;                       // which of them
static uint8_t  g_autoSteps;                // range steps still to go
static uint8_t  g_autoSpan;                 // the signal's height on 10 ms/div, levels
static bool     g_autoNone;                 // AUTO: no signal found
static const uint8_t RANGE_REST = 5;        // the range then: 625 mV/div
static uint8_t  g_autoOld;                  // AUTO: the time base before it, again if nothing is counted
static const uint8_t TB_AUTO = 12;          // 10 ms/div: five periods of 50 Hz

static volatile bool     g_trig, g_done;
static volatile uint32_t g_trigAt;          // the DMA's write index when the edge came

// What is on screen: the capture in time order, sample k at BUF[(g_old + k) % g_len].
static uint32_t g_len, g_old, g_t;          // its length, the oldest, the trigger (in order)
static uint32_t g_rate;                     // its sample rate
static uint32_t g_zoom = 1, g_pos;          // samples a column; the first one shown
static bool     g_have;
static uint8_t  g_lo = 255, g_hi = 0;       // of the last capture

static uint32_t g_freq, g_fMs;              // PA0 edges a second, from TMR2
static uint32_t g_perMhz;                   // from the last capture's periods, in mHz; 0: not to be had
static uint32_t g_rawMhz;                   // the same before it is held against the count
static uint32_t g_trust;                    // the last one known not to be an alias; 0: none
static bool     g_on;                       // the view is on
static bool     g_fresh;                    // a capture taken and not yet sent as a live frame
static uint16_t g_capId;                    // counts the stopped captures offered to the page

static inline uint8_t at(uint32_t k) {
    uint32_t i = g_old + k;
    if (i >= g_len) i -= g_len;
    return BUF[i];
}

static uint32_t timerClock() {
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();
    return ((RCC->CFGR >> 8) & 0x4u) ? pclk1 * 2u : pclk1;
}

static uint32_t rateOf(uint8_t tb) { return (uint32_t)(30000000000ull / TDIV_NS[tb]); }

// The comparator's threshold for a converter byte: DAC2 against the counts
// (byte x 16), from two points measured on range 6 (docs/hardware.md).
static void setLevel(uint8_t b) {
    g_level = b;
    int32_t dac = 2080 + ((int32_t)b * 16 - 2007) * 2914 / 10000;
    if (dac < 0) dac = 0;
    if (dac > 4095) dac = 4095;
    REG(0x40007414) = (uint32_t)dac;                    // DHR12R2
}

static void stopConverter() { TIM4->CR1 &= ~TIM_CR1_CEN; }

// The comparator's output is high while the signal is under the threshold
// (DAC2 swept, 2026-12-16): the signal rising is PA0 falling.
static void setEdge() {
    EXTI->RTSR = (EXTI->RTSR & ~1u) | (g_falling ? 1u : 0u);
    EXTI->FTSR = (EXTI->FTSR & ~1u) | (g_falling ? 0u : 1u);
}

// The converter running into BUF, n samples round, the trigger let in once
// `pre` of them are there.
static void arm(uint32_t n, uint32_t pre) {
    stopConverter();
    TIM7->CR1 = 0;
    EXTI->IMR &= ~1u;
    g_n = n; g_pre = pre; g_post = n - pre;

    uint32_t tclk = timerClock(), rate = Acq::sampleRate();
    uint64_t ticks = (uint64_t)tclk * g_post / rate;
    uint32_t psc = (uint32_t)(ticks >> 16);
    TIM7->PSC = psc;
    uint32_t arr = (uint32_t)(ticks / (psc + 1u));
    TIM7->ARR = arr > 1 ? arr - 1 : 1;
    TIM7->CR1 = TIM_CR1_URS | TIM_CR1_OPM;
    TIM7->EGR = TIM_EGR_UG;                             // the prescaler in, no interrupt (URS)
    TIM7->SR  = 0;
    TIM7->DIER = TIM_DIER_UIE;

    DMA1_Channel7->CCR &= ~(DMA_CCR_EN | DMA_CCR_HTIE | DMA_CCR_TCIE);
    DMA1_Channel7->CMAR  = (uint32_t)BUF;
    DMA1_Channel7->CNDTR = n;
    DMA1->IFCR = DMA_IFCR_CGIF7;
    DMA1_Channel7->CCR |= DMA_CCR_EN;

    g_trig = g_done = false;
    g_armed = false;
    g_armUs = micros() + (uint32_t)((uint64_t)pre * 1000000u / rate) + 20;
    g_armMs = millis();
    TIM4->CNT = 0;
    TIM4->CR1 |= TIM_CR1_CEN;
}

static void armRun() {
    if (Acq::sampleRate() >= FAST_HZ) arm(N_FAST, PRE_FAST);
    else arm(N_RUN, PRE_RUN);
    g_state = RUNNING;
}
static void armSingle() { arm(N_SINGLE, N_SINGLE / 10); g_state = SINGLE; }

// EXTI0 belongs to the core (attachInterrupt): this is its callback, the
// pending flag already cleared. Which edge, and whether at all, is set here
// in EXTI's registers.
static void onEdge() {
    EXTI->IMR &= ~1u;                                   // one edge: the comparator rings on
    uint32_t left = DMA1_Channel7->CNDTR;
    g_trigAt = (g_n - left) % g_n;
    TIM7->CNT = 0;
    TIM7->CR1 |= TIM_CR1_CEN;
    g_trig = true;
}

extern "C" void TIM7_IRQHandler(void) {
    TIM7->SR = 0;
    TIM4->CR1 &= ~TIM_CR1_CEN;                          // the samples after the trigger are in
    TIM7->CR1 &= ~TIM_CR1_CEN;
    g_done = true;
}

// The edge chosen between samples k - 1 and k, through the level. The signal
// has to come from an eighth of its height on the other side: on a gentle
// slope a step of noise at the level is a crossing the wrong way (a 1 kHz sine,
// falling: 37 captures of 192 drawn on the rising side, v0.79).
static bool crossAt(uint32_t k) {
    uint8_t a = at(k - 1), b = at(k);
    if (!(g_falling ? (a >= g_level && b < g_level) : (a < g_level && b >= g_level))) return false;
    int16_t h = (int16_t)((g_hi - g_lo) / 8);
    if (h < 2) h = 2;
    for (uint32_t j = k; j-- > 0; ) {
        int16_t v = (int16_t)at(j) - g_level;
        if (v >= h)  return g_falling;
        if (v <= -h) return !g_falling;
    }
    return true;
}

// The capture taken: where it starts, where its trigger is (the comparator's
// edge, moved onto the crossing in the samples: the interrupt comes some
// samples late at the fast rates).
// The frequency from the periods in the capture, the crossings of its middle
// placed between two samples. TMR2 counts for a quarter of a second, in steps
// of 4 Hz: 50 Hz was 48 or 52. Not where a period has few samples, nor where
// the count says something else (a fast signal seen slow in the samples).
static uint32_t g_perFrom, g_perTo;         // the samples of the whole periods found, for the mean; 0, 0: none
static void periods() {
    g_perMhz = g_rawMhz = 0;
    g_perFrom = g_perTo = 0;
    int16_t h = (int16_t)((g_hi - g_lo) / 4);
    if (h < 2) return;
    uint8_t mid = (uint8_t)((g_lo + g_hi) / 2);
    uint32_t first = 0, last = 0, n = 0;                // places in 1/64 of a sample
    bool low = false;
    for (uint32_t k = 9; k < g_len; k++) {
        uint8_t a = at(k - 1), b = at(k);
        if (b + h <= mid) low = true;
        else if (low && b >= mid) {
            low = false;
            last = (k - 1) * 64u + (b > a && mid > a ? (uint32_t)(mid - a) * 64u / (uint32_t)(b - a) : 0);
            if (!n++) first = last;
        }
    }
    if (n < 2 || (last - first) / 64u < 8u * (n - 1)) return;
    uint64_t f = (uint64_t)(n - 1) * g_rate * 64000u / (last - first);
    g_rawMhz = (uint32_t)f;                             // 3.75 MHz at most (8 samples at 30 MS/s)
    if (f >= 999900000u) return;                        // from 1 MHz on TMR2's count is fine enough (and fits the bar)
    if (g_freq) {
        // On a gentle slope noise crosses the comparator's level many times
        // (DSO-510: a 1 kHz sine counted as 13 kHz), so the count is the most
        // the frequency can be. Where even that is under half the sampling
        // rate there is no alias, and the periods are right.
        uint64_t c = (uint64_t)g_freq * 1000u, tol = c / 8 + 8000u;
        bool near  = f <= c + tol && f + tol >= c;
        bool fine  = f < c && g_freq < g_rate / 2;
        bool known = g_trust && f < g_trust + g_trust / 8 && f + g_trust / 8 > g_trust;
        if (!near && !fine && !known) return;
    }
    g_trust = (uint32_t)f;
    g_perMhz = (uint32_t)f;
    g_perFrom = first / 64u;
    g_perTo   = last / 64u;
}

// What the capture measures, in mV: taken with it, on its own range.
static struct {
    int32_t pp, max, min, avg;
    bool    over, under;                // off the converter's scale: more than is said
    uint8_t range;
} g_m;

static int32_t toMv(int32_t c16) {      // a converter level times 16
    return (c16 - (int32_t)Frontend::zeroCounts()) * 1000 / (int32_t)Frontend::countsPerVolt();
}

static void measure() {
    uint32_t a = 8, b = g_len, n = 0, step = g_len > 4000 ? 7 : 1;
    if (g_perTo > g_perFrom) { a = g_perFrom; b = g_perTo; }     // a part of a period would pull the mean
    uint64_t sum = 0;
    for (uint32_t k = a; k < b; k += step) { sum += at(k); n++; }
    g_m.max = toMv((int32_t)g_hi * 16);
    g_m.min = toMv((int32_t)g_lo * 16);
    g_m.pp  = g_m.max - g_m.min;
    g_m.avg = n ? toMv((int32_t)(sum * 16 / n)) : 0;
    g_m.over  = g_hi >= 253;
    g_m.under = g_lo <= 2;
    g_m.range = Frontend::range();
}

static void take(bool triggered) {
    uint32_t left = DMA1_Channel7->CNDTR;
    g_len  = g_n;
    g_old  = (g_n - left) % g_n;                        // the next write: the oldest
    g_rate = Acq::sampleRate();
    g_auto = !triggered;
    uint8_t lo = 255, hi = 0;
    // not the oldest few: the converter may stop short of them, and they are
    // the capture before, on another range
    for (uint32_t k = 8; k < g_len; k += (g_len > 4000 ? 7 : 1)) {
        uint8_t v = at(k);
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    g_lo = lo; g_hi = hi;
    if (triggered) {
        uint32_t t = (g_trigAt + g_n - g_old) % g_n;
        uint32_t best = t;
        bool found = false;
        uint32_t back = g_pre > 1 ? g_pre - 1 : 1;
        for (uint32_t d = 0; d < back; d++) {           // the crossing at or before the interrupt
            if (t < d + 1) break;
            if (crossAt(t - d)) { best = t - d; found = true; break; }
        }
        // The comparator rings on the other edge too, and now and then the
        // interrupt came on it: the crossing found back was then the one before,
        // too near the start to sit where the trigger is drawn (at x 3, not 75,
        // 2026-12-16). Then the next crossing on.
        if (!found || best < (uint32_t)TRIG_X)
            for (uint32_t k = t + 1; k + (uint32_t)(PW - TRIG_X) < g_n; k++)
                if (crossAt(k)) { best = k; break; }
        g_t = best;
    } else {
        g_t = g_n > g_post ? g_n - g_post : 0;
    }
    periods();
    measure();
    g_have = true;
    g_fresh = true;
}

// --- to the page (apre-protocol.html: capture, capdata, wave src "scope") ---------

#define g_out (Link::msgBuffer())                 // 3 kB, Link's own: a message at a time

static char* b64At(char* p, uint32_t from, uint16_t n) {     // samples from..from+n-1, in time order
    static const char B[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (uint16_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)at(from + i) << 16;
        if (i + 1 < n) v |= (uint32_t)at(from + i + 1) << 8;
        if (i + 2 < n) v |= at(from + i + 2);
        *p++ = B[(v >> 18) & 63];
        *p++ = B[(v >> 12) & 63];
        *p++ = i + 1 < n ? B[(v >> 6) & 63] : '=';
        *p++ = i + 2 < n ? B[v & 63] : '=';
    }
    return p;
}

static uint32_t crcAt(uint32_t from, uint16_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (uint16_t i = 0; i < n; i++) {
        c ^= at(from + i);
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

// What every message about samples carries: the rate, zero and the volt in
// sample units (the counts / 16), the range, the trigger.
static char* meta(char* p) {
    uint32_t pv = (uint32_t)Frontend::countsPerVolt() * 1000u / 16u;
    return p + sprintf(p, "\"hz\":%lu,\"zero\":%u,\"perVolt\":%lu.%03lu,\"range\":%u,\"trig\":%lu,"
                          "\"level\":%u,\"th\":%u,\"edge\":\"%s\",\"auto\":%s,\"coupling\":\"%s\"",
                       (unsigned long)g_rate, (Frontend::zeroCounts() + 8) / 16,
                       (unsigned long)(pv / 1000), (unsigned long)(pv % 1000), Frontend::range(),
                       (unsigned long)g_t, g_level, g_level, g_falling ? "fall" : "rise", g_auto ? "true" : "false",
                       g_dc ? "dc" : "ac");
}

// A stopped capture is there to be fetched: {"t":"capture","cap","cnt",…}.
static void announce() {
    if (!g_have || !Link::room()) return;
    char* p = g_out + sprintf(g_out, "{\"t\":\"capture\",\"cap\":%u,\"cnt\":%lu,", g_capId, (unsigned long)g_len);
    p = meta(p);
    strcpy(p, "}");
    Link::send(g_out);
}

// A running capture as it is drawn, five a second at most, while the queue has room.
static void sendLive() {
    static uint32_t lastMs;
    if (!g_fresh) return;
    g_fresh = false;
    uint16_t n = (uint16_t)(g_len > 1800 ? 1800 : g_len);
    if (millis() - lastMs < 200 || Link::room() < (uint16_t)(n / 3 * 4 + 600)) return;
    lastMs = millis();
    char* p = g_out + sprintf(g_out, "{\"t\":\"wave\",\"src\":\"scope\",\"kind\":\"live\",\"cnt\":%u,", n);
    p = meta(p);
    p += sprintf(p, ",\"d\":\"");
    p = b64At(p, 0, n);
    strcpy(p, "\"}");
    Link::send(g_out);
}

static void offer() { g_capId++; g_fresh = false; announce(); }

bool active() { return g_on; }
const char* runState() { return g_state == STOPPED ? "stop" : g_state == SINGLE ? "single" : "run"; }

bool command(const char* what, const char* line) {
    if (!g_on || strcmp(what, "capture")) return false;
    if (g_state != STOPPED || !g_have) return false;            // nothing that stays put
    int32_t from = Link::fieldNum(line, "from", -1);
    if (from < 0) { announce(); return true; }                   // tell again what is there
    int32_t n = Link::fieldNum(line, "n", 1536);
    if (n > 1536) n = 1536;
    if ((uint32_t)from >= g_len) return false;
    if ((uint32_t)(from + n) > g_len) n = (int32_t)(g_len - (uint32_t)from);
    char* p = g_out + sprintf(g_out, "{\"t\":\"capdata\",\"cap\":%u,\"at\":%ld,\"cnt\":%ld,\"crc\":%lu,\"d\":\"",
                              g_capId, (long)from, (long)n, (unsigned long)crcAt((uint32_t)from, (uint16_t)n));
    p = b64At(p, (uint32_t)from, (uint16_t)n);
    strcpy(p, "\"}");
    Link::send(g_out);
    return true;
}

// --- the screen ---------------------------------------------------------------

static int16_t yOf(uint8_t b) { return (int16_t)(PH - 1 - (int32_t)b * PH / 256); }

static void fmtTime(char* s, uint64_t ns) {
    if (ns >= 1000000000ull)  sprintf(s, "%lus", (unsigned long)(ns / 1000000000ull));
    else if (ns >= 1000000u)  sprintf(s, "%lums", (unsigned long)(ns / 1000000u));
    else if (ns >= 1000u)     sprintf(s, "%luus", (unsigned long)(ns / 1000u));
    else                      sprintf(s, "%luns", (unsigned long)ns);
}

static void fmtVdiv(char* s) {
    uint32_t mv = 512000u / Frontend::countsPerVolt();  // a division is 32 levels, 512 counts
    if (mv >= 1000) sprintf(s, "%lu.%02luV", (unsigned long)(mv / 1000), (unsigned long)(mv % 1000 / 10));
    else sprintf(s, "%lumV", (unsigned long)mv);
}

// The bar's columns, each of a fixed width, the figures set right in it, so
// nothing moves as they change ("1us/", "500us/"; "125mV/", "12.48V/"). A
// column is written only when it changes, over what was there, and the bar
// cleared only once: cleared at every capture it flickered (v0.77).
enum { B_STATE, B_TIME, B_VOLT, B_COUPL, B_EDGE, B_LEVEL, B_FREQ, B_UNIT, B_COLS };
static const int16_t B_X[B_COLS] = { 40, 80, 128, 180, 211, 220, 264, 300 };
static char    g_barWas[B_COLS][8];
static bool    g_barOn;                 // the bar is on the screen
static bool    g_footOn;                // and the running view's footer
static int16_t g_lyWas = -1;            // where the level's arrow is
static bool    g_zeroOn;                // "0V" is written

static void barCol(Lcd& tft, uint8_t k, const char* s, uint16_t c) {
    if (!strcmp(s, g_barWas[k])) return;
    strncpy(g_barWas[k], s, sizeof(g_barWas[k]) - 1);
    tft.setTextColor(c, TH.bar);
    tft.setCursor(B_X[k], Theme::BAR_TEXT_Y);
    tft.print(s);
}

// The trigger's edge, drawn: a step up or down. "/" is taken by the divisions.
static void barEdge(Lcd& tft) {
    const char* s = g_falling ? "f" : "r";
    if (!strcmp(s, g_barWas[B_EDGE])) return;
    strcpy(g_barWas[B_EDGE], s);
    int16_t x = B_X[B_EDGE], y = Theme::BAR_TEXT_Y;
    tft.fillRect(x, y, 7, 7, TH.bar);
    tft.drawFastVLine(x + 3, y, 7, TH.barText);
    tft.drawFastHLine(x, g_falling ? y : y + 6, 4, TH.barText);
    tft.drawFastHLine(x + 3, g_falling ? y + 6 : y, 4, TH.barText);
}

// The trigger's level in volts, short: it follows the signal's middle, and
// more figures would only show it tremble.
static void fmtLevel(char* s) {
    int32_t mv = ((int32_t)g_level * 16 - (int32_t)Frontend::zeroCounts()) * 1000 / (int32_t)Frontend::countsPerVolt();
    uint32_t m = (uint32_t)(mv < 0 ? -mv : mv);
    const char* sg = mv < 0 ? "-" : "";
    if (m >= 950) sprintf(s, "%s%lu.%luV", sg, (unsigned long)((m + 50) / 1000), (unsigned long)((m + 50) / 100 % 10));
    else          sprintf(s, "%s%lumV", m < 5 ? "" : sg, (unsigned long)((m + 5) / 10 * 10));
}

static void bar(Lcd& tft) {
    char a[16], b[16];
    tft.setTextSize(1);
    if (!g_barOn) {
        g_barOn = true;
        memset(g_barWas, 0, sizeof(g_barWas));
        tft.fillRect(0, 0, 320, Theme::BAR_H, TH.bar);
        tft.setCursor(2, Theme::BAR_TEXT_Y);
        tft.setTextColor(TH.barText, TH.bar);
        tft.print("Scope");
        tft.setCursor(202, Theme::BAR_TEXT_Y);          // the trigger: its edge and level
        tft.print('T');
    }
    if (g_state == STOPPED)     barCol(tft, B_STATE, "STOP", TH.err);
    else if (g_state == SINGLE) barCol(tft, B_STATE, "WAIT", TH.barHi);
    else if (g_auto)            barCol(tft, B_STATE, "Auto", TH.barHi);
    else                        barCol(tft, B_STATE, "Trig", TH.ok);
    uint64_t ns = g_state == STOPPED ? (uint64_t)DIVX * g_zoom * 1000000000ull / (g_rate ? g_rate : 1)
                                     : TDIV_NS[g_tb];
    fmtTime(a, ns); strcat(a, "/");
    snprintf(b, sizeof(b), "%6s", a);
    barCol(tft, B_TIME, b, TH.barText);
    fmtVdiv(a); strcat(a, "/");
    snprintf(b, sizeof(b), "%7s", a);
    barCol(tft, B_VOLT, b, TH.barText);
    barCol(tft, B_COUPL, g_dc ? "DC" : "AC", TH.barText);
    barEdge(tft);
    fmtLevel(a);
    snprintf(b, sizeof(b), "%6s", a);
    barCol(tft, B_LEVEL, b, TH.barText);
    const char* unit = "Hz ";
    if (g_perMhz && g_have) {                           // from the periods
        uint32_t f = g_perMhz;
        if (f >= 9995000u)      { sprintf(a, "%lu.%lu", (unsigned long)((f + 50000u) / 1000000u), (unsigned long)((f + 50000u) / 100000u % 10)); unit = "kHz"; }
        else if (f >= 999950u)  { sprintf(a, "%lu.%02lu", (unsigned long)((f + 5000u) / 1000000u), (unsigned long)((f + 5000u) / 10000u % 100)); unit = "kHz"; }
        else                    sprintf(a, "%lu.%lu", (unsigned long)((f + 50u) / 1000u), (unsigned long)((f + 50u) / 100u % 10));
    }
    else if (g_freq >= 1000000) { sprintf(a, "%lu.%lu", (unsigned long)(g_freq / 1000000), (unsigned long)(g_freq / 100000 % 10)); unit = "MHz"; }
    else if (g_freq >= 1000)    { sprintf(a, "%lu.%lu", (unsigned long)(g_freq / 1000), (unsigned long)(g_freq / 100 % 10)); unit = "kHz"; }
    else if (g_freq)            sprintf(a, "%lu", (unsigned long)g_freq);
    else                        { a[0] = 0; unit = "   "; }
    snprintf(b, sizeof(b), "%5s", a);
    barCol(tft, B_FREQ, b, TH.barText);
    barCol(tft, B_UNIT, unit, TH.barText);
}

static void footer(Lcd& tft) {
    bool strip = g_state == STOPPED && g_have;
    if (!strip && g_footOn) return;     // the same line as before
    g_footOn = !strip;
    tft.fillRect(0, 222, 320, 18, TH.bg);
    tft.setTextSize(1);
    tft.setTextColor(TH.muted, TH.bg);
    tft.setCursor(4, 228);
    if (strip) {
        // the whole capture as a strip, the part on screen marked
        int16_t x0 = 4, w = 120;
        tft.drawRect(x0, 225, w, 10, TH.line);
        int16_t a = (int16_t)((uint64_t)g_pos * w / g_len);
        int16_t b = (int16_t)((uint64_t)(g_pos + (uint64_t)PW * g_zoom) * w / g_len);
        if (b > w) b = w;
        tft.fillRect(x0 + a, 226, (b - a) < 2 ? 2 : b - a, 8, TH.trace);
        int16_t tx = (int16_t)((uint64_t)g_t * w / g_len);
        tft.drawFastVLine(x0 + tx, 224, 12, TH.mark);
        tft.setCursor(130, 228);
        char s[16];
        tft.print("x");
        tft.print(g_zoom);
        tft.print("  ");
        int64_t dt = ((int64_t)g_pos - (int64_t)g_t) * 1000000000ll / (int64_t)(g_rate ? g_rate : 1);
        if (dt < 0) { tft.print('-'); dt = -dt; }
        fmtTime(s, (uint64_t)dt);
        tft.print(s);
        tft.print("  RUN run  OK single");
    } else {
#ifdef DMM_APP
        tft.print("RUN stop  OK single  AUTO set  PWR AC/DC  MODE DMM");
#else
        tft.print("RUN stop  OK single  AUTO set  PWR AC/DC  MODE log");
#endif
    }
}

// The measurements, a line of small letters at the bottom of the plot, drawn
// into a byte a column and from there with the plot's own columns: nothing is
// cleared and written over, so nothing flickers.
static const int16_t MY = PH - 11;          // its first row in the plot
class Line : public Adafruit_GFX {
public:
    uint8_t px[PW];
    Line() : Adafruit_GFX(PW, 8) {}
    void drawPixel(int16_t x, int16_t y, uint16_t c) override {
        if (x >= 0 && x < PW && y >= 0 && y < 8 && c) px[x] |= (uint8_t)(1u << y);
    }
};
static Line     g_line;
static uint32_t g_lineMs;
static bool     g_lineOn;

// Three figures or so, no finer than the converter's steps on the range.
static void fmtMv(char* s, int32_t mv, bool off) {
    uint32_t m = (uint32_t)(mv < 0 ? -mv : mv);
    const char* sg = mv < 0 ? "-" : "";
    const char* o = off ? ">" : "";                     // clipped: farther than this
    if (m >= 9995)     sprintf(s, "%s%s%lu.%luV", o, sg, (unsigned long)((m + 50) / 1000), (unsigned long)((m + 50) / 100 % 10));
    else if (m >= 995) sprintf(s, "%s%s%lu.%02luV", o, sg, (unsigned long)((m + 5) / 1000), (unsigned long)((m + 5) / 10 % 100));
    else {
        if (g_m.range >= 4) m = (m + 5) / 10 * 10;      // a step there is 5 mV and more
        sprintf(s, "%s%s%lumV", o, m ? sg : "", (unsigned long)m);
    }
}

// Twice a second at most while it runs: the last figure is read, not watched.
static void measureLine() {
    if (!g_have) return;
    if (g_lineOn && g_state == RUNNING && millis() - g_lineMs < 500) return;
    g_lineOn = true;
    g_lineMs = millis();
    memset(g_line.px, 0, sizeof(g_line.px));
    static const char* const NAME[4] = { "Vpp", "max", "min", "avg" };
    const int32_t v[4] = { g_m.pp, g_m.max, g_m.min, g_m.avg };
    const bool  off[4] = { g_m.over || g_m.under, g_m.over, g_m.under, g_m.over != g_m.under };
    char s[16];
    g_line.setTextWrap(false);
    g_line.setTextColor(1);
    for (uint8_t i = 0; i < 4; i++) {
        g_line.setCursor((int16_t)(4 + i * 75), 0);
        g_line.print(NAME[i]);
        fmtMv(s, v[i], off[i]);
        g_line.setCursor((int16_t)(4 + i * 75 + 22), 0);    // next to its name, not to the one after
        g_line.print(s);
    }
}

// The plot, a column at a time: the grid, the trace as the span of the
// samples the column covers (and the next one, so that steps join up), the
// trigger. Everything outside the capture stays empty.
static void plot(Lcd& tft) {
    static uint16_t col[PH];
    measureLine();
    int16_t ly = yOf(g_level);
    int16_t zy = yOf((uint8_t)(Frontend::zeroCounts() / 16));      // 0 V
    for (int16_t x = 0; x < PW; x++) {
        bool vdiv = x % DIVX == 0;
        for (int16_t y = 0; y < PH; y++) {
            uint16_t c = TH.bg;
            if (y == zy || x == PW / 2) c = TH.line;    // the axes, unbroken: 0 V, and the middle of the time
            else if (vdiv && (y % 5 == 4)) c = TH.line;
            else if (y % DIVY == DIVY - 1 && (x % 5 == 0)) c = TH.line;     // whole divisions from 0 V
            col[y] = c;
        }
        if (g_lineOn)
            for (int16_t y = 0; y < 10; y++)
                col[MY + y] = y && y < 9 && (g_line.px[x] >> (y - 1) & 1) ? TH.text2 : TH.bg;
        if (g_have) {
            uint64_t k0 = (uint64_t)g_pos + (uint64_t)x * g_zoom;
            if (k0 < g_len) {
                uint64_t k1 = k0 + g_zoom;              // the next column's first: joins the steps
                if (k1 >= g_len) k1 = g_len - 1;
                uint8_t lo = 255, hi = 0;
                for (uint64_t k = k0; k <= k1; k++) {
                    uint8_t v = at((uint32_t)k);
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                }
                int16_t ya = yOf(hi), yb = yOf(lo);
                for (int16_t y = ya; y <= yb; y++) col[y] = TH.trace;
                if (g_t >= k0 && g_t < k0 + g_zoom)    // the trigger: a short mark at the top
                    for (int16_t y = 0; y < 6; y++) col[y] = TH.mark;
            }
        }
        if (x >= PW - 4 && ly >= 0 && ly < PH) col[ly] = TH.mark;
        tft.pushColumn(x, PY, PH, col);
    }
    if (!g_zeroOn) {                                    // the axis named, in the margin
        g_zeroOn = true;
        tft.setTextSize(1);
        tft.setTextColor(TH.muted, TH.bg);
        tft.setCursor(308, PY + zy - 3);
        tft.print("0V");
    }
    // the level, an arrow on the right
    if (ly < 4) ly = 4;
    if (ly > PH - 5) ly = PH - 5;
    if (ly == g_lyWas) return;
    if (g_lyWas >= 0) tft.fillRect(PW + 2, PY + g_lyWas - 4, 5, 9, TH.bg);
    g_lyWas = ly;
    for (int16_t d = 0; d < 5; d++) tft.drawFastVLine(PW + 2 + d, PY + ly - d, 2 * d + 1, TH.mark);     // its point to the signal
}

static void showStopped() {
    // the trigger a quarter of the way in, at the closest zoom that holds a screen
    g_zoom = 1;
    g_pos = g_t > (uint32_t)TRIG_X ? g_t - TRIG_X : 0;
}

static void draw(Lcd& tft) { bar(tft); plot(tft); footer(tft); }

// --- frequency: TMR2 counting the comparator's edges ----------------------------

static void freqBegin() {
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
    TIM2->CR1 = 0;
    TIM2->PSC = 0;
    TIM2->ARR = 0xFFFF;
    TIM2->CCMR1 = 0x01;                                 // CC1S = TI1
    TIM2->CCER  = 0x01;
    TIM2->SMCR  = (5u << 4) | 7u;                       // TI1FP1, external clock 1
    TIM2->EGR   = 1;
    TIM2->CNT   = 0;
    TIM2->CR1   = 1;
    g_fMs = millis();
}

// True when a count has just ended.
static bool freqPoll() {
    uint32_t now = millis();
    if (now - g_fMs < 250) return false;
    uint32_t c = TIM2->CNT;
    TIM2->CNT = 0;
    g_freq = c * 1000u / (now - g_fMs);
    g_fMs = now;
    return true;
}

// --- autoset --------------------------------------------------------------------
// A step per capture: the range until the trace fills the screen without
// clipping, the level to the middle; then, from poll(), the time base for two
// or three periods. The frequency is counted afresh for it: what was counted on
// another range was nothing (no edge reached the level) or a part of it, and
// the time base stayed or came out wrong (found in v0.74). All of it on
// 10 ms/div, which shows the whole of a slow signal: on a few us/div 50 Hz is a
// level that wanders, and the trigger wandered with it. Then the range once
// more on the new time base: at 10 ms/div (3 kS/s) 1 kHz has three samples a
// period, always the same three, and its peaks may be missed (v0.77, 2 of 14).
static void retime();

// Nothing but noise in the capture (or DC with noise on it). On R0, the input
// at rest: 28 levels from end to end with its spikes, 6 without the farthest 2 %
// either side (DST-210, 2026-12-20). The DSO-510 has up to 96 and 20 there, 35
// and 8 on R1, little above (2026-12-21). Narrow pulses reach farther.
static bool onlyNoise() {
    int16_t whole = 40, most = 12;
#if defined(BOARD_510)
    if (Frontend::range() == 0)      { whole = 120; most = 28; }
    else if (Frontend::range() == 1) { whole = 50;  most = 14; }
#else
    if (Frontend::range() == 0)      { whole = 80;  most = 20; }     // 57 from end to end once (2026-12-21)
#endif
    if (g_hi - g_lo >= whole) return false;
    uint16_t n[256] = { 0 };
    uint32_t all = 0, skip, c;
    for (uint32_t k = 8; k < g_len; k++) { n[at(k)]++; all++; }
    skip = all / 50;
    int16_t lo = 0, hi = 255;
    for (c = 0; lo < 255 && (c += n[lo]) <= skip; ) lo++;
    for (c = 0; hi > 0   && (c += n[hi]) <= skip; ) hi--;
    return hi - lo < most;
}

static bool autosetStep() {
    uint8_t r = Frontend::range();
    if ((g_lo <= 2 || g_hi >= 253) && r < Frontend::RANGE_MAX) { Frontend::setRange(r + 1); return true; }
    // The most sensitive range that holds the signal: its farthest point from
    // zero (the middle of the screen) under 110 of the 128 levels either side.
    // Counted from zero, it does for AC (round zero) as for DC (0 to 3.3 V on
    // AC went no finer than R6 with the old rule, a span under 60 levels).
    int32_t z = (Frontend::zeroCounts() + 8) / 16;
    int32_t far = (int32_t)g_hi - z > z - (int32_t)g_lo ? (int32_t)g_hi - z : z - (int32_t)g_lo;
    if (far < 1) far = 1;
    for (uint8_t k = 0; k < r; k++)
        if ((int64_t)far * Frontend::countsPerVoltAt(k) / Frontend::countsPerVolt() < 110) { Frontend::setRange(k); return true; }
    int32_t mid = (g_lo + g_hi) / 2;
    g_autoNone = onlyNoise();
    if (g_autoNone) {
        // No signal: a range to wait for one on, not the finest; the level off
        // the line, or the noise on it would pass for edges ("Trig", 959 Hz).
        if (r < RANGE_REST) {
            mid = z + (mid - z) * (int32_t)Frontend::countsPerVoltAt(RANGE_REST) / (int32_t)Frontend::countsPerVolt();
            Frontend::setRange(RANGE_REST);
        }
        mid = mid < 200 ? mid + 12 : mid - 12;
    }
    setLevel((uint8_t)mid);
    return false;
}

// The time base for 2.5 periods on the 10 divisions: time/div >= 0.25 / f,
// less a tenth (50 Hz may be counted as 48).
static uint8_t tbFor(uint64_t mhz) {
    uint64_t want = 225000000000ull / mhz;               // ns
    for (uint8_t i = 0; i < NTB; i++) if (TDIV_NS[i] >= want) return i;
    return NTB - 1;
}

static void autosetTo(uint8_t tb, uint8_t phase) {
    g_ap = phase;
    g_autoSteps = 6;
    if (tb != g_tb) { g_tb = tb; retime(); }
}

// After a capture. True: the count starts now, one that has just ended is not it.
static bool autosetCaptured() {
    switch (g_ap) {
        case A_RANGE: case A_RANGE2:
            g_autoSteps--;
            if (autosetStep() && g_autoSteps) return false;
            if (g_autoNone) {                           // the time base as it was
                g_freq = g_perMhz = 0;
                autosetTo(g_autoOld, A_OFF);
            } else if (g_ap == A_RANGE) {
                g_autoSpan = (uint8_t)(g_hi - g_lo);
                TIM2->CNT = 0;                          // counted afresh, on this range
                g_fMs = millis();
                g_ap = A_COUNT;
                return true;
            } else g_ap = A_OFF;
            break;
        case A_WALK:
            // from the most the frequency can be, slower, until periods as high
            // as the signal show (a slice of it holds only its noise)
            if (g_rawMhz && (g_hi - g_lo) * 4 >= g_autoSpan * 3) {
                g_trust = g_rawMhz;
                if (g_rawMhz < 999900000u) g_perMhz = g_rawMhz;
                autosetTo(tbFor(g_rawMhz), A_RANGE2);
            }
            else if (g_tb < TB_AUTO) { g_tb++; retime(); }
            else autosetTo(g_tb, A_RANGE2);
            break;
        default: break;
    }
    return false;
}

// The count is in. True: a new time base, to be captured on.
static bool autosetCounted() {
    if (g_ap != A_COUNT) return false;
    if (!g_freq) { autosetTo(g_autoOld, A_OFF); return true; }
    uint8_t tb = tbFor((uint64_t)g_freq * 1000u);
    // so fast that a period has too few samples to be told: the count it is
    autosetTo(tb, rateOf(tb) / 9 < g_freq ? A_RANGE2 : A_WALK);
    return true;
}

// --- the outside ------------------------------------------------------------------

void begin(Lcd& tft) {
#ifndef ZX
    N_SINGLE = (*(volatile uint8_t*)0x1FFFF810u & 1u) ? 24576u : N_MAX;    // EOPB0: 96 kB or 224 kB
#endif
    Acq::pause();
    Acq::onBlock(nullptr);
    NVIC_DisableIRQ(DMA1_Channel7_IRQn);
    Frontend::setCouplingDC(g_dc);

    RCC->APB2ENR |= RCC_APB2ENR_AFIOEN | RCC_APB2ENR_IOPAEN;
    RCC->APB1ENR |= (1u << 29) | RCC_APB1ENR_TIM7EN;    // DAC, TMR7
    Pins::mode(PIN_A(5), 0x0);                          // DAC2 out, analogue
    REG(0x40007400) |= 1u << 16;                        // EN2, no trigger
    Pins::mode(PIN_A(0), 0x4);                          // the comparator, floating in
    AFIO->EXTICR[0] &= ~0xFu;                           // EXTI0 <- PA0
    EXTI->IMR &= ~1u; EXTI->EMR &= ~1u;
    setEdge();
    attachInterrupt(digitalPinToInterrupt(PA0), onEdge, RISING);
    EXTI->IMR &= ~1u;                                   // armed only once the samples before are in
    EXTI->PR = 1;
    NVIC_SetPriority(EXTI0_IRQn, 0);
    NVIC_SetPriority(TIM7_IRQn, 0);
    NVIC_EnableIRQ(EXTI0_IRQn);
    NVIC_EnableIRQ(TIM7_IRQn);
    freqBegin();
    Link::liveScreen(true);
    g_on = true;

    setLevel(g_level);
    Acq::setSampleRate(rateOf(g_tb));
    NVIC_DisableIRQ(DMA1_Channel7_IRQn);
    g_have = false;
    g_trust = 0;
    g_ap = A_OFF;
    g_barOn = g_footOn = g_zeroOn = g_lineOn = false;
    g_perMhz = 0;
    g_lyWas = -1;
    g_zoom = 1; g_pos = 0;
    tft.fillScreen(TH.bg);
    armRun();
    draw(tft);
    Keys::sync();
}

void end() {
    stopConverter();
    EXTI->IMR &= ~1u;
    detachInterrupt(digitalPinToInterrupt(PA0));
    TIM7->CR1 = 0;
    NVIC_DisableIRQ(TIM7_IRQn);
    TIM2->CR1 = 0;
    Link::liveScreen(false);
    g_on = false;
    Frontend::setCouplingDC(true);                      // the Logger and AprecID read DC
    Acq::begin(Acq::sampleRate());                      // its own buffer again
}

static void retime() {                                  // a new time base: the rate (the caller captures again)
    stopConverter();
    Acq::setSampleRate(rateOf(g_tb));
    NVIC_DisableIRQ(DMA1_Channel7_IRQn);
}

void poll(Lcd& tft, uint8_t ok) {
    bool counted = freqPoll();
    bool redraw = false;
    bool rearm = false;                 // after the drawing: the next capture writes over this one

    if (g_state != STOPPED) {
        if (!g_armed && (int32_t)(micros() - g_armUs) >= 0) {
            setEdge();
            EXTI->PR = 1;
            EXTI->IMR |= 1u;
            g_armed = true;
        }
        if (g_done) {
            take(true);
            if (g_state == SINGLE) { g_state = STOPPED; showStopped(); offer(); }
            else {
                g_pos = g_t > (uint32_t)TRIG_X ? g_t - TRIG_X : 0;
                if (g_hi > g_lo + 8) setLevel((uint8_t)((g_lo + g_hi) / 2));   // the level follows the signal
            }
            redraw = true;
            if (autosetCaptured()) counted = false;
            rearm = g_state == RUNNING;
        } else if (g_state == RUNNING && g_armed && !g_trig) {
            // no edge: a picture all the same (Auto), after a while
            uint32_t wait = 150 + (uint32_t)((uint64_t)g_n * 1000u / Acq::sampleRate());
            if (millis() - g_armMs > wait) {
                EXTI->IMR &= ~1u;
                stopConverter();
                take(false);
                g_pos = g_t > (uint32_t)TRIG_X ? g_t - TRIG_X : 0;
                redraw = true;
                if (g_hi > g_lo + 8) setLevel((uint8_t)((g_lo + g_hi) / 2));   // the level follows the signal
                if (autosetCaptured()) counted = false;
                rearm = true;
            }
        }
    }

    // keys
    if (g_state == STOPPED) {
        int32_t step = (int32_t)DIVX * (int32_t)g_zoom;
        if (Keys::hit(Keys::LEFT))  { g_pos = g_pos > (uint32_t)step ? g_pos - step : 0; redraw = true; }
        if (Keys::hit(Keys::RIGHT)) {
            uint32_t last = g_len > (uint32_t)PW * g_zoom ? g_len - (uint32_t)PW * g_zoom : 0;
            g_pos = g_pos + step < last ? g_pos + step : last;
            redraw = true;
        }
        bool zin = Keys::hit(Keys::UP), zout = Keys::hit(Keys::DOWN);
        if (zin || zout) {
            static const uint16_t Z[] = { 1, 2, 5, 10, 20, 50, 100, 200, 500 };
            bool in = zin;
            uint8_t i = 0;
            while (i + 1 < sizeof(Z) / sizeof(Z[0]) && Z[i] < g_zoom) i++;
            uint32_t mid = g_pos + (uint32_t)PW * g_zoom / 2;
            if (in && i > 0) i--;
            else if (!in && i + 1 < sizeof(Z) / sizeof(Z[0]) && (uint32_t)PW * Z[i] < g_len) i++;
            g_zoom = Z[i];
            uint32_t half = (uint32_t)PW * g_zoom / 2;
            g_pos = mid > half ? mid - half : 0;
            uint32_t last = g_len > (uint32_t)PW * g_zoom ? g_len - (uint32_t)PW * g_zoom : 0;
            if (g_pos > last) g_pos = last;
            redraw = true;
        }
        if (Keys::hit(Keys::RUN)) { g_zoom = 1; g_state = RUNNING; rearm = true; redraw = true; }
        if (ok == Keys::SHORT) { g_zoom = 1; armSingle(); redraw = true; }
        Keys::press(Keys::AUTO);
    } else {
        if (counted && g_state == RUNNING && autosetCounted()) { rearm = true; redraw = true; }
        if (Keys::hit(Keys::LEFT)  && g_tb > 0)       { g_tb--; retime(); rearm = true; redraw = true; }
        if (Keys::hit(Keys::RIGHT) && g_tb + 1 < NTB) { g_tb++; retime(); rearm = true; redraw = true; }
        uint8_t r = Frontend::range();
        if (Keys::hit(Keys::UP)   && r > 0)                    { stopConverter(); Frontend::setRange(r - 1); rearm = true; redraw = true; }
        if (Keys::hit(Keys::DOWN) && r < Frontend::RANGE_MAX)  { stopConverter(); Frontend::setRange(r + 1); rearm = true; redraw = true; }
        if (Keys::hit(Keys::RUN)) {
            // the capture under way: with its trigger if that came (the samples
            // after it are a moment at most), else the latest samples as they are
            EXTI->IMR &= ~1u;
            uint32_t t0 = millis();
            while (g_trig && !g_done && millis() - t0 < 200) { }
            stopConverter();
            TIM7->CR1 &= ~TIM_CR1_CEN;
            take(g_done);
            g_state = STOPPED;
            showStopped();
            offer();
            rearm = false;
            redraw = true;
        }
        if (ok == Keys::SHORT) { armSingle(); redraw = true; }
        uint8_t a = Keys::press(Keys::AUTO);
        if (a == Keys::SHORT) {
            if (g_ap == A_OFF) g_autoOld = g_tb;
            g_ap = A_RANGE; g_autoSteps = 12; g_autoNone = false; g_trust = 0;
            g_tb = TB_AUTO;
            retime();
            g_state = RUNNING; rearm = true;
        }
        if (a == Keys::LONG)  { g_falling = !g_falling; stopConverter(); rearm = true; redraw = true; }
        // POWER, short: AC or DC. With AC a signal of 0..3.3 V sits round zero and
        // fits a range four times as fine (R5, +-2.5 V) as DC lets it (R7).
        if (Keys::hit(Keys::RELEARN)) {
            g_dc = !g_dc;
            stopConverter();
            Frontend::setCouplingDC(g_dc);
            rearm = true; redraw = true;
        }
    }

    static uint32_t barMs;
    if (redraw) { draw(tft); barMs = millis(); }
    else if (millis() - barMs > 500) { bar(tft); barMs = millis(); }   // the frequency, the state
    if (rearm && g_state == RUNNING) { sendLive(); armRun(); }
}

}  // namespace Scope
