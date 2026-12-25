// The multimeter as a measurement (Dmm.h).
#include "Build.h"
#ifdef DMM_APP
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include "Dmm.h"
#include "Meter.h"

namespace Dmm {

// the knob, as Meter numbers it (1..10)
static const char* const POS_NAME[11] = { "-", "AUto", "V", "Ohm", "buzzer", "diode", "capacitance",
                                          "temperature", "Hz", "mA", "A" };

static Reading  g_r;
static Figures  g_f;
static uint32_t g_seq;                  // the meter's last reading taken
static int8_t   g_exp;                  // its unit, as a power of ten of V or A
static bool     g_va;                   // in V or A, on one of the chip's ranges
// After the knob, AC/DC or the start the chip sends a blank and a "0000"
// before it has measured: the figures leave out the first second after it
// took the command (at the start it is ready only ~1.5 s after its power),
// and the first second after clear().
static const uint32_t SETTLE_MS = 1000;
// After the chip's answer to a command: on AC it sends zeros for 1.5 s.
static const uint32_t SETTLE_ACK_MS = 2000;

const Reading& reading() { return g_r; }
const Figures& figures() { return g_f; }
const char* positionName(uint8_t pos) { return POS_NAME[pos <= 10 ? pos : 0]; }

void clear() {
    g_f.n = 0; g_f.sum = 0; g_f.min = 0; g_f.max = 0;
    g_f.t0 = millis(); g_f.tMin = 0; g_f.tMax = 0;
}

bool canAcdc() { return Meter::acWord(Meter::position()) != 0; }

bool acdc() {
    uint8_t pos = Meter::position();
    if (!Meter::acWord(pos)) return false;
    Meter::command(g_r.ac == Meter::AC ? Meter::dcWord(pos) : Meter::acWord(pos));
    clear();
    return true;
}

bool ranged() { return g_va; }

// V and A: the chip's range, 19999 counts (2, 20, 200...). Elsewhere (ohms,
// degrees, hertz...) the first of 10, 20, 50, 100... that holds the reading.
int32_t fullScale() {
    if (g_va) {
        int32_t f = 2;
        for (int8_t k = (int8_t)(4 - g_r.dp); k > 0; k--) f *= 10;
        return f;
    }
    int32_t v = g_r.n < 0 ? -g_r.n : g_r.n, d = 1;
    for (uint8_t i = 0; i < g_r.dp; i++) d *= 10;
    v = (v + d - 1) / d;                        // the reading in whole units, up
    static const int32_t NICE[] = { 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
    for (int32_t f : NICE) if (f >= v) return f;
    return 20000;
}

int32_t fullScaleCounts() {
    int32_t f = fullScale();
    for (uint8_t i = 0; i < g_r.dp; i++) f *= 10;
    return f;
}

bool hazard() {
    if (!g_r.num || g_exp != 0 || (g_r.unit[0] != 'V')) return false;
    double a = g_r.x < 0 ? -g_r.x : g_r.x;
    return g_r.ac == Meter::AC ? a >= 30.0 : a >= 60.0;
}

void format(char* b, uint8_t size, double x) {
    for (int8_t k = (int8_t)(g_f.exp - g_f.dp); k > 0; k--) x /= 10;
    for (int8_t k = (int8_t)(g_f.exp - g_f.dp); k < 0; k++) x *= 10;
    long v = (long)(x < 0 ? x - 0.5 : x + 0.5);
    bool neg = v < 0;
    if (neg) v = -v;
    long div = 1;
    for (uint8_t i = 0; i < g_f.dp; i++) div *= 10;
    if (g_f.dp) snprintf(b, size, "%s%ld.%0*ld", neg ? "-" : "", v / div, g_f.dp, v % div);
    else        snprintf(b, size, "%s%ld", neg ? "-" : "", v);
}

void poll() {
    if (!Meter::on()) return;
    const Meter::Value& v = Meter::value();
    uint8_t pos = Meter::position();
    if (pos != g_r.pos) { g_r.pos = pos; clear(); }
    if (v.seq == g_seq) return;
    g_seq = v.seq;
    if (v.ac != g_r.ac || v.probe != g_r.probe) clear();
    g_r.probe = v.probe;
    g_r.seq++;
    g_r.num = v.num;
    g_r.ol  = v.ol;
    g_r.n   = v.n;
    g_r.dp  = v.dp;
    g_r.ac  = v.ac;
    g_r.hz  = v.hz;
    g_exp   = v.exp;
    g_va    = pos == 2 || pos == 9 || pos == 10 || (pos == 1 && v.ac);
    double x = v.n;
    for (int8_t k = (int8_t)(v.exp - v.dp); k > 0; k--) x *= 10;
    for (int8_t k = (int8_t)(v.exp - v.dp); k < 0; k++) x /= 10;
    g_r.x = x;
    memcpy(g_r.lcd, v.lcd, sizeof(g_r.lcd));
    // the unit as a meter writes it: "VAC", "mVDC", "kHz", with the signs the
    // DMM's fonts hold in place of three ASCII characters (tools/numfont.py,
    // MeterView's bar): ` degree, | micro, ~ ohm. AC or DC on V and A only.
    const char* sign = !g_va ? "" : v.ac == Meter::AC ? "AC" : v.ac == Meter::DC ? "DC" : "";
    const char* u = v.unit;
    char base[5];
    if (!strcmp(u, "C"))          strcpy(base, "`C");
    else if (!strcmp(u, "Ohm"))   strcpy(base, "~");
    else if (!strcmp(u, "kOhm"))  strcpy(base, "k~");
    else if (!strcmp(u, "MOhm"))  strcpy(base, "M~");
    else if (u[0] == 'u')         snprintf(base, sizeof(base), "|%s", u + 1);
    else                          snprintf(base, sizeof(base), "%s", u);
    snprintf(g_r.unit, sizeof(g_r.unit), "%s%s", base, sign);
    bool settled = millis() - g_f.t0 >= SETTLE_MS && Meter::ackMs() && millis() - Meter::ackMs() >= SETTLE_ACK_MS;
    if (v.num && !v.ol && settled) {
        uint32_t t = millis() - g_f.t0;
        if (!g_f.n || x < g_f.min) { g_f.min = x; g_f.tMin = t; }
        if (!g_f.n || x > g_f.max) { g_f.max = x; g_f.tMax = t; }
        g_f.sum += x;
        g_f.n++;
        g_f.exp = v.exp;
        g_f.dp  = v.dp;
    }
}

}  // namespace Dmm
#endif
