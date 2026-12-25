#include "Dallas.h"
#include <Arduino.h>
#include "Acquire.h"
#include <string.h>

namespace Dallas {

enum { IDLE, RESET, BITS };
static uint8_t  g_st;
static bool     g_on, g_high, g_cut;
static uint16_t g_down, g_up;           // the thresholds, counts
static uint32_t g_run, g_highLen;       // samples: the stretch under way, the last high one
static uint32_t g_hz;
static uint16_t g_min;
static uint8_t  g_buf[36], g_nBits, g_n;    // a search with its command is 25 bytes
static bool     g_counted;              // this transaction has had its point
static uint8_t  g_points;               // transactions with commands that exist
static bool     g_crc;                  // a CRC held
static uint32_t g_at;                   // ms, the last presence
static bool     g_any;
static Dev      g_dev[4];
static uint8_t  g_nDev;
static uint32_t g_news;

static uint32_t us(uint32_t t) { return (uint32_t)((uint64_t)t * g_hz / 1000000u); }
// A one is low for 1..15 us and the wire's slow rise, a zero for 60 from the
// master; from the chip 15 at the least, some 30 in fact (28.7 measured).
static uint32_t s20, s8, s90, s45, s300, s380, s1000, s120;

void begin() {
    Acq::pause();
    g_on = false;
    g_st = IDLE;
    g_points = 0; g_crc = false; g_any = false;
    g_nDev = 0; g_news = 0;
    g_min = 0x0FFF;
    Acq::resume();
}

void listen(uint32_t hz, uint16_t zero, uint16_t rest) {
    Acq::pause();
    g_on = hz >= MIN_HZ && rest > zero;
    g_hz = hz;
    s8 = us(8); s20 = us(20); s45 = us(45); s90 = us(90); s120 = us(120);
    s300 = us(300); s380 = us(380); s1000 = us(1000);
    // A chip on 3.3 V or 5 V pulls to a few tenths of a volt; the way up is a
    // resistor's, slow on a long wire: seen as high past half.
    g_down = (uint16_t)(zero + (rest - zero) * 3 / 10);
    g_up   = (uint16_t)(zero + (rest - zero) * 5 / 10);
    g_st = IDLE; g_high = true; g_cut = true; g_run = 0; g_highLen = 0;
    Acq::resume();
}

static uint8_t crc8(const uint8_t* d, uint8_t n) {
    uint8_t c = 0;
    while (n--) {
        c ^= *d++;
        for (uint8_t i = 0; i < 8; i++) c = (c & 1) ? (uint8_t)((c >> 1) ^ 0x8C) : (uint8_t)(c >> 1);
    }
    return c;
}

// The sensor with this ROM (nullptr: addressed without one, "skip ROM").
static Dev* device(const uint8_t* rom) {
    if (!rom) {
        if (g_nDev == 1) return &g_dev[0];
        if (g_nDev) return nullptr;     // several: which one is not known
    } else {
        for (uint8_t i = 0; i < g_nDev; i++)
            if (g_dev[i].hasRom && !memcmp(g_dev[i].rom, rom, 8)) return &g_dev[i];
        if (g_nDev == 1 && !g_dev[0].hasRom) {      // the one read without its ROM so far
            memcpy(g_dev[0].rom, rom, 8);
            g_dev[0].hasRom = true;
            g_news++;
            return &g_dev[0];
        }
    }
    if (g_nDev == 4) return nullptr;
    Dev& d = g_dev[g_nDev++];
    memset(&d, 0, sizeof(d));
    if (rom) { memcpy(d.rom, rom, 8); d.hasRom = true; }
    g_news++;
    return &d;
}

static bool romOk(const uint8_t* r) { return r[0] && r[0] != 0xFF && crc8(r, 7) == r[7]; }

static void scratch(const uint8_t* rom, const uint8_t* q) {
    if (crc8(q, 8) != q[8]) return;
    int16_t raw = (int16_t)(q[0] | q[1] << 8), t;
    bool half = rom ? rom[0] == 0x10 : (q[4] == 0xFF && q[5] == 0xFF && q[7] == 0x10);
    if (half) {                         // DS18S20: half degrees, the rest from the counter
        if (q[7] != 0x10 || q[6] > 0x10) return;
        t = (int16_t)((raw >> 1) * 16 - 4 + (16 - q[6]));
    } else {
        // the configuration byte is 0RR11111 on the DS18B20, DS1822 and their
        // kin: all zeros (a line held low) has a good CRC too
        if ((q[4] & 0x9F) != 0x1F) return;
        if (rom && rom[0] != 0x28 && rom[0] != 0x22 && rom[0] != 0x42) return;
        t = (int16_t)(raw & ~((1 << (3 - (q[4] >> 5 & 3))) - 1));       // the bits a lower resolution leaves undefined
    }
    g_crc = true;
    Dev* d = device(rom);
    if (!d) return;
    d->t16 = t; d->hasT = true;
    g_news++;
}

static bool function(uint8_t c) {
    return c == 0x44 || c == 0xBE || c == 0x4E || c == 0x48 || c == 0xB8 || c == 0xB4;
}

// A byte is whole: is something complete?
static void gotByte() {
    const uint8_t* b = g_buf;
    uint8_t c = b[0], cmd = 0;          // cmd: where the function command stands
    if (g_n == 1) {
        if (c != 0xF0 && c != 0xEC && c != 0x55 && c != 0x33 && c != 0xCC) g_st = IDLE;
        return;
    }
    const uint8_t* rom = nullptr;
    if (c == 0xF0 || c == 0xEC) {       // search: each bit, its complement, the way taken
        if (g_n < 25) return;
        uint8_t r[8] = { 0 };
        for (uint8_t i = 0; i < 64; i++) {
            uint16_t k = (uint16_t)(8 + i * 3 + 2);
            if (b[k >> 3] >> (k & 7) & 1) r[i >> 3] |= (uint8_t)(1 << (i & 7));
        }
        if (romOk(r)) { g_crc = true; device(r); }
        g_st = IDLE;
        return;
    }
    if (c == 0xCC) cmd = 1;
    else {                              // 33 (the chip answers) or 55 (the master sends): the ROM
        if (g_n < 9) return;
        rom = b + 1;
        if (!romOk(rom)) { g_st = IDLE; return; }
        cmd = 9;
        if (g_n == 9) {
            // answered by the chip itself, or called by the master: one that is not there gets no presence
            g_crc = true;
            device(rom);
            return;
        }
    }
    if (g_n == cmd + 1) {
        if (!function(b[cmd])) { g_st = IDLE; return; }
        if (!g_counted) { g_counted = true; if (g_points < 255) g_points++; }
        if (b[cmd] != 0xBE) g_st = IDLE;
        return;
    }
    if (g_n == cmd + 10) { scratch(rom, b + cmd + 1); g_st = IDLE; }
}

// Kept out of feed(), and so in flash: RAM is short, and this runs once a pulse.
__attribute__((noinline)) static void low(uint32_t len) {
    if (len >= s380 && len <= s1000) { g_st = RESET; return; }
    if (g_st == RESET) {
        if (g_highLen >= s8 && g_highLen <= s90 && len >= s45 && len <= s300) {
            g_st = BITS;
            g_n = g_nBits = 0;
            g_counted = false;
            g_at = millis(); g_any = true;
        } else g_st = IDLE;
        return;
    }
    if (g_st != BITS) return;
    if (len > s120) { g_st = IDLE; return; }
    if (!g_nBits) g_buf[g_n] = 0;
    if (len <= s20) g_buf[g_n] |= (uint8_t)(1 << g_nBits);
    if (++g_nBits < 8) return;
    g_nBits = 0;
    g_n++;
    gotByte();
    if (g_n >= sizeof(g_buf)) g_st = IDLE;
}

T232_RAM void feed(const uint16_t* s, uint16_t n, bool overrun) {
    if (!g_on) return;
    if (overrun) { g_st = IDLE; g_cut = true; }
    uint32_t run = g_run;
    bool     high = g_high;
    const uint16_t down = g_down, up = g_up;
    for (uint16_t i = 0; i < n; ) {
        // the stretch to its end, or the block's
        uint16_t a = i;
        if (high) { while (i < n && s[i] >= down) i++; }
        else {
            uint16_t mn = g_min;
            while (i < n && s[i] <= up) { if (s[i] < mn) mn = s[i]; i++; }
            g_min = mn;
        }
        run += (uint16_t)(i - a);
        if (i == n) break;
        if (g_cut) g_cut = false;       // its start was not seen
        else if (high) g_highLen = run;
        else low(run);
        high = !high;
        run = 0;
    }
    g_run = run; g_high = high;
}

bool     found()  { return g_crc || g_points >= 2; }
bool     busy()   { return g_any && millis() - g_at < 40; }
uint8_t  count()  { return g_nDev; }
uint32_t news()   { return g_news; }
uint16_t lowest() { return g_min; }
Dev dev(uint8_t i) {
    Acq::pause();
    Dev d = g_dev[i & 3];
    Acq::resume();
    return d;
}

const char* family(const Dev& d) {
    if (!d.hasRom) return nullptr;
    switch (d.rom[0]) {
        case 0x28: return "DS18B20";
        case 0x10: return "DS18S20";
        case 0x22: return "DS1822";
        case 0x42: return "DS28EA00";
        case 0x01: return "DS1990";     // the iButton keys
    }
    return nullptr;
}

}  // namespace Dallas
