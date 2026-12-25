#include <Arduino.h>
#include <math.h>
#include <utility>
#include "Gen.h"
#include "Config.h"
#include "Pins.h"
#include "Version.h"

namespace Gen {

static const uint8_t  N  = 100;         // values per period, as FNIRSI
static const uint16_t LO = 124;         // about 0.1 V of 3.3
static const uint16_t HI = 3723;        // about 3.0 V
static uint16_t g_tab[N];

// The test line (GEN_TTL): one 8-bit DAC value a bit, the text and then a rest
// of 30 ms. Made by the compiler and sent straight from flash: the RAM has no
// room for it.
static constexpr char     MSG[]     = FW_NAME " 9600 8N1\r\n";
static constexpr uint16_t MSG_BITS  = (sizeof(MSG) - 1) * 10;
static constexpr uint16_t LINE_BITS = MSG_BITS + 288;
static constexpr uint32_t LINE_BAUD = 9600;
struct Line { uint8_t v[LINE_BITS]; };
static constexpr uint8_t lineAt(uint16_t i) {           // start low, eight bits from the lowest, stop high
    return (i >= MSG_BITS || i % 10 == 9 || (i % 10 && ((uint8_t)MSG[i / 10] >> (i % 10 - 1) & 1))) ? 232 : 0;   // 3.0 V, 0 V
}
template <size_t... I> static constexpr Line lineOf(std::index_sequence<I...>) { return {{ lineAt(I)... }}; }
static constexpr Line LINE = lineOf(std::make_index_sequence<LINE_BITS>{});

static uint32_t timer5Clock() {         // APB1 timers: twice PCLK1 when it is divided
    uint32_t ppre1 = (RCC->CFGR >> 8) & 0x7u;
    uint32_t pclk1 = (ppre1 & 0x4u) ? SystemCoreClock >> ((ppre1 & 0x3u) + 1u) : SystemCoreClock;
    return (ppre1 & 0x4u) ? pclk1 * 2u : pclk1;
}

static void fill(uint8_t wave) {
    for (uint8_t i = 0; i < N; i++) {
        float x = (float)i / N, y;      // y from 0 to 1
        switch (wave) {
            case Config::GEN_SQUARE: y = i < N / 2 ? 1.0f : 0.0f;                 break;
            case Config::GEN_TRI:    y = x < 0.5f ? 2.0f * x : 2.0f - 2.0f * x;   break;
            default:                 y = 0.5f + 0.5f * sinf(6.2831853f * x);      break;
        }
        g_tab[i] = (uint16_t)(LO + y * (HI - LO) + 0.5f);
    }
}

static void stop() {
    RCC->APB1ENR |= RCC_APB1ENR_DACEN | RCC_APB1ENR_TIM5EN;
    RCC->AHBENR  |= RCC_AHBENR_DMA2EN;
    TIM5->CR1 = 0;
    DMA2_Channel3->CCR = 0;
    DAC->CR &= 0xFFFF0000u;             // channel 1 off; channel 2 (the scope's threshold) left alone
}

void apply() {
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;
    stop();
    uint8_t w = Config::genOut;
    if (w == Config::GEN_OFF || w >= Config::NGEN) {
        // Held low, not left floating: with the pin floating the output stage
        // rises to about 3 V (seen on a DST-210, v0.72).
        Pins::output(PIN_A(4), false);
        return;
    }
    uint32_t hz = w == Config::GEN_SINE50 ? 50u : 1000u;
    bool line = w == Config::GEN_TTL;
    if (!line) fill(w);
    Pins::mode(PIN_A(4), 0x0);          // analogue: DAC1 out

    DMA2_Channel3->CPAR  = line ? (uint32_t)&DAC->DHR8R1 : (uint32_t)&DAC->DHR12R1;
    DMA2_Channel3->CMAR  = line ? (uint32_t)LINE.v : (uint32_t)g_tab;
    DMA2_Channel3->CNDTR = line ? LINE_BITS : N;
    DMA2_Channel3->CCR   = (line ? 0 : DMA_CCR_MSIZE_0) | DMA_CCR_PSIZE_0 | DMA_CCR_MINC | DMA_CCR_CIRC
                         | DMA_CCR_DIR | DMA_CCR_EN;               // 16 bits (the line: 8 from flash), memory to DAC, round

    if (line) DAC->DHR8R1 = 232;        // a line at rest is high
    else      DAC->DHR12R1 = g_tab[0];
    DAC->CR = (DAC->CR & 0xFFFF0000u) | DAC_CR_DMAEN1 | (3u << 3) | DAC_CR_TEN1 | DAC_CR_EN1;  // TSEL1 = TMR5

    TIM5->PSC = 0;
    uint32_t rate = line ? LINE_BAUD : hz * N;
    TIM5->ARR = (timer5Clock() + rate / 2) / rate - 1u;
    TIM5->CR2 = TIM_CR2_MMS_1;          // TRGO on update
    TIM5->EGR = TIM_EGR_UG;
    TIM5->SR  = 0;
    TIM5->CR1 = TIM_CR1_CEN;
}

}
