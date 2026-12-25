#include "Keys.h"
#include "Pins.h"

namespace Keys {

// in the order of the keys in Keys.h
#if defined(BOARD_210)
// UP PC6, DOWN PC9, LEFT PC7, RIGHT PC8, OK (ENTER) PD13, MODE PB14, AUTO PD12,
// RUN PB15, RELEARN (power) PA6
static const Pins::Pin PIN[COUNT] = {
    PIN_C(6), PIN_C(9), PIN_C(7), PIN_C(8),
    PIN_D(13), PIN_B(14), PIN_D(12), PIN_B(15), PIN_A(6)
};
#else
// DSO-510: UP PC7, DOWN PC8, LEFT PB13, RIGHT PB15, OK PB14, MODE PC6,
// AUTO PD13, RUN PC9, RELEARN (power) PD2
static const Pins::Pin PIN[COUNT] = {
    PIN_C(7), PIN_C(8), PIN_B(13), PIN_B(15),
    PIN_B(14), PIN_C(6), PIN_D(13), PIN_C(9), PIN_D(2)
};
#endif

static const uint32_t SETTLE_MS = 60;
static const uint32_t LONG_MS   = 700;

static bool     g_last[COUNT];
static uint32_t g_upMs[COUNT];      // when the key was last seen down

// for press(): a key is not armed while it is still down from the screen before
static bool     g_armed[COUNT], g_held[COUNT], g_fired[COUNT];
static uint32_t g_since[COUNT];

void begin() {
    for (uint8_t k = 0; k < COUNT; k++) Pins::inputPullUp(PIN[k]);
    sync();
}

// Keys from USB. Every press is one of its own: those that come while the key is
// still down wait their turn, with the key seen up between two (three clicks in
// a quarter of a second were one long press, v0.95). The times run from when
// the key is looked at, so that a press which comes while a screen is being
// drawn is not over before anything looks. One nothing looks at (a key the
// screen has no use for) is dropped: it must not go off in the next screen.
static const uint8_t  INJ_KEYS = 4, INJ_MAX = 5;     // keys at a time, presses waiting on each
static const uint32_t INJ_GAP_MS = SETTLE_MS + 20, INJ_OLD_MS = 1500;
enum { INJ_FREE, INJ_UP, INJ_READY, INJ_DOWN };     // READY: seen up past the gap, the next look starts one
struct Inj {
    uint32_t t;                         // DOWN: down till then; UP, READY: since then
    uint32_t seen;                      // the last press asked for, or the last look
    uint8_t  st, key, n;
    uint8_t  ms20[INJ_MAX];             // how long each lasts, in 20 ms
};
static Inj g_inj[INJ_KEYS];

static Inj* injOf(uint8_t k, uint32_t now) {
    for (Inj& q : g_inj) {
        if (q.st != INJ_FREE && now - q.seen > INJ_OLD_MS) q.st = INJ_FREE;
        if (q.st != INJ_FREE && q.key == k) return &q;
    }
    return nullptr;
}

void inject(uint8_t k, uint16_t ms) {
    if (k >= COUNT) return;
    uint32_t now = millis();
    Inj* q = injOf(k, now);
    if (!q) {
        for (Inj& e : g_inj) if (e.st == INJ_FREE) { q = &e; break; }
        if (!q) return;
        q->st = INJ_UP; q->t = now; q->key = k; q->n = 0;
    }
    q->seen = now;
    if (q->n < INJ_MAX) q->ms20[q->n++] = (uint8_t)((ms + 19) / 20);
}

static bool injected(uint8_t k) {
    uint32_t now = millis();
    Inj* q = injOf(k, now);
    if (!q) return false;
    q->seen = now;
    if (q->st == INJ_DOWN) {
        if ((int32_t)(q->t - now) > 0) return true;
        q->st = q->n ? INJ_UP : INJ_FREE;
        q->t = now;
        return false;
    }
    if (q->st == INJ_UP) {
        if (now - q->t >= INJ_GAP_MS) { q->st = INJ_READY; q->t = now; }
        return false;
    }
    if (now - q->t < 2) return false;
    q->st = INJ_DOWN;
    q->t = now + q->ms20[0] * 20u;
    q->n--;
    for (uint8_t i = 0; i < q->n; i++) q->ms20[i] = q->ms20[i + 1];
    return true;
}

bool down(uint8_t k) {
    if (k >= COUNT) return false;
    return injected(k) || !Pins::read(PIN[k]);
}

// Every key is taken as down this moment, whatever it reads: the press that
// led here may still be bouncing, and a key read up in the middle of that
// would be armed at once and its next bounce taken for a new press (RUN in
// the menu, then out of Settings straight away). A key has to be seen up for
// SETTLE_MS before it counts again.
void sync() {
    uint32_t now = millis();
    for (uint8_t k = 0; k < COUNT; k++) {
        g_last[k]  = true;
        g_upMs[k]  = now;
        g_armed[k] = false;
        g_held[k]  = false;
        g_fired[k] = false;
    }
    // one from USB still to come waits till this screen has seen the key up
    for (Inj& q : g_inj) if (q.st == INJ_READY || q.st == INJ_UP) { q.st = INJ_UP; q.t = q.seen = now; }
}

bool hit(uint8_t k) {
    if (k >= COUNT) return false;
    bool d = down(k);
    uint32_t now = millis();
    bool h = d && !g_last[k] && (now - g_upMs[k]) >= SETTLE_MS;
    if (d) g_upMs[k] = now;
    g_last[k] = d;
    return h;
}

uint8_t press(uint8_t k) {
    if (k >= COUNT) return 0;
    bool d = down(k);
    uint32_t now = millis();

    if (d) g_upMs[k] = now;
    if (!g_armed[k]) {
        if (!d && now - g_upMs[k] >= SETTLE_MS) g_armed[k] = true;
        return 0;
    }
    if (d) {
        if (!g_held[k]) { g_held[k] = true; g_since[k] = now; g_fired[k] = false; }
        else if (!g_fired[k] && (now - g_since[k]) >= LONG_MS) { g_fired[k] = true; return LONG; }
        return 0;
    }
    if (g_held[k]) {
        uint32_t held = now - g_since[k];
        g_held[k] = false;
        if (!g_fired[k] && held >= 30) return SHORT;
    }
    return 0;
}

}
