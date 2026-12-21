/*
 * tone.c - 電話機へ送るトーンの生成 (TIM2_CH3 PWM ← DMA1_CH2 ← 正弦波の合成)
 *
 * TIM2 は 144MHz (PCLK1 72MHz x2)。PWM 周期 2250 カウント = 64kHz で、
 * 更新イベント (TIM2_UP → DMA1_CH2) ごとに DMA がバッファの次の値を CH3CVR に書く。
 * (TIM2_CH3 の DMA 要求は DMA1_CH1 で ADC と重なるので使わない)
 * 外付けの RC ローパスで PWM キャリアを落として電話機側へ入れる。
 *
 * US のトーンは 2 周波 (350 + 440Hz など) なので、1 周期ぶんのテーブルを作ると
 * 長くなりすぎる (350 + 440Hz は 100ms = 6400 点)。そこでバッファは 2 * BUF_HALF 点の
 * 循環にし、半分転送 / 転送完了の割り込み (1ms ごと) で、DMA が読み終えた半分を
 * 位相アキュムレータ (DDS) で埋め直す。JP の 400Hz も同じ仕組みで出す。
 *
 * ON/OFF は振幅を RAMP_SAMPLES かけて上げ下げする (クリックを出さない)。
 * 止めてから、無音の半分を 1 回鳴らし終えたら DMA 要求と割り込みを止める。
 */
#include "debug.h"
#include "board.h"
#include "config.h"
#include "tone.h"

#define TIM2_CLK_HZ  144000000
#define PWM_HZ       64000
#define PWM_PERIOD   (TIM2_CLK_HZ / PWM_HZ)     /* 2250 */
#define PWM_MID      (PWM_PERIOD / 2)
#define BUF_HALF     64                         /* 1ms */
#define RAMP_SAMPLES 64                         /* ON/OFF の振幅の上げ下げ (1ms) */
#define MAX_FREQS    2

/* sin の 1/4 周期 (Q15)。全周 256 点 */
static const int16_t quarter_sin[65] = {
        0,   804,  1608,  2410,  3212,  4011,  4808,  5602,
     6393,  7179,  7962,  8739,  9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
    27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
    32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767,
};

typedef struct {
    uint16_t on_ms;
    uint16_t off_ms;    /* 0 なら連続 */
    uint8_t  bursts;    /* ON をこの回数鳴らしたら止む。0 なら止まない */
    uint16_t freq[MAX_FREQS];   /* 0 は使わない */
    uint16_t lead_ms;   /* 鳴らす前の無音 (断続する音だけ) */
} tone_def_t;

/* [0] = JP (NTT)、[1] = US (Precise Tone Plan) */
static const tone_def_t tone_defs[2][TONE_COUNT] = {
    {
        [TONE_NONE]       = { 0,   0,   0, { 0 } },
        [TONE_DIAL]       = { 1,   0,   0, { TONE_FREQ_HZ } },
        [TONE_BUSY]       = { 500, 500, 0, { TONE_FREQ_HZ } },
        [TONE_BUSY_SHORT] = { 500, 500, TONE_SHORT_BUSY_BURSTS, { TONE_FREQ_HZ }, TONE_LEAD_MS },
        /* 第 2 発信音 (SDT): 240IPM、メーク率 50%
         * (NTT 西日本 技術参考資料「電話サービスのインタフェース」第 6.2 版 表 3.3.8) */
        [TONE_SECOND_DIAL] = { 125, 125, 0, { TONE_FREQ_HZ } },
        [TONE_MODE_KANA]   = { 125, 125, TONE_MODE_KANA_BURSTS, { TONE_FREQ_HZ }, TONE_LEAD_MS },
        /* 1 回で止めるので OFF の長さに意味は無い (0 だと連続になる) */
        [TONE_MODE_DIGIT]  = { TONE_MODE_DIGIT_MS, 1, 1, { TONE_FREQ_HZ }, TONE_LEAD_MS },
    },
    {
        [TONE_NONE]       = { 0,   0,   0, { 0 } },
        [TONE_DIAL]       = { 1,   0,   0, { 350, 440 } },
        [TONE_BUSY]       = { 500, 500, 0, { 480, 620 } },
        /* 入力を捨てた知らせはエラーなので、リオーダー音 */
        [TONE_BUSY_SHORT] = { 250, 250, TONE_US_REORDER_BURSTS, { 480, 620 }, TONE_LEAD_MS },
        /* スタッター発信音 */
        [TONE_SECOND_DIAL] = { 100, 100, 0, { 350, 440 } },
        [TONE_MODE_KANA]   = { 100, 100, TONE_MODE_KANA_BURSTS, { 350, 440 }, TONE_LEAD_MS },
        [TONE_MODE_DIGIT]  = { TONE_MODE_DIGIT_MS, 1, 1, { 350, 440 }, TONE_LEAD_MS },
    },
};

static uint16_t buf[2 * BUF_HALF];

/* 割り込みと共有する合成の状態 */
static volatile bool running;   /* DMA 要求と割り込みが動いている */
static volatile bool gate_on;   /* 鳴らす (false なら振幅を下げて止める) */
static uint32_t phase[MAX_FREQS];
static volatile uint32_t inc[MAX_FREQS];
static volatile int32_t  amp[MAX_FREQS];    /* PWM カウント */
static int32_t  env;            /* 0〜RAMP_SAMPLES */
static bool     prev_silent;    /* 前に埋めた半分 (いま DMA が読んでいる) が無音 */

/* main 側の状態 */
static bool     us;
static tone_t   current;
static uint32_t start_ms;
static bool     start_pending;  /* 鳴らし始めた。断続の起点は次の tone_task() の時刻 */

void DMA1_Channel2_IRQHandler(void) __attribute__((interrupt));

static int32_t sin256(uint32_t i)
{
    uint32_t q = i & 63;

    switch ((i >> 6) & 3) {
    case 0:  return  quarter_sin[q];
    case 1:  return  quarter_sin[64 - q];
    case 2:  return -quarter_sin[q];
    default: return -quarter_sin[64 - q];
    }
}

/* 位相 (1 周 = 2^32) の sin (Q15)。256 点の表を直線補間する */
static int32_t sin_q15(uint32_t ph)
{
    uint32_t i = ph >> 24;
    int32_t  a = sin256(i);
    int32_t  b = sin256(i + 1);
    return a + (((b - a) * (int32_t)((ph >> 16) & 0xff)) >> 8);
}

/* 半分を埋める。全部無音なら true */
static bool fill(uint16_t *p)
{
    const bool on = gate_on;
    const bool silent = (env == 0 && !on);
    uint32_t d[MAX_FREQS];
    int32_t  a[MAX_FREQS];

    for (int k = 0; k < MAX_FREQS; k++) {
        d[k] = inc[k];
        a[k] = amp[k];
    }
    for (int n = 0; n < BUF_HALF; n++) {
        if (on) {
            if (env < RAMP_SAMPLES)
                env++;
        } else if (env > 0) {
            env--;
        }
        int32_t v = 0;
        for (int k = 0; k < MAX_FREQS; k++) {
            phase[k] += d[k];
            v += (a[k] * sin_q15(phase[k])) >> 15;
        }
        p[n] = (uint16_t)(PWM_MID + v * env / RAMP_SAMPLES);
    }
    return silent;
}

void tone_init(void)
{
    GPIO_InitTypeDef gpio = { 0 };
    TIM_TimeBaseInitTypeDef tim = { 0 };
    TIM_OCInitTypeDef oc = { 0 };
    DMA_InitTypeDef dma = { 0 };

    for (int i = 0; i < 2 * BUF_HALF; i++)
        buf[i] = PWM_MID;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);

    gpio.GPIO_Pin   = TONE_GPIO_PIN;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(TONE_GPIO_PORT, &gpio);

    /* DMA: buf → TIM2->CH3CVR (循環)。鳴らすときに有効にする */
    DMA_DeInit(DMA1_Channel2);
    dma.DMA_PeripheralBaseAddr = (uint32_t)&TIM2->CH3CVR;
    dma.DMA_MemoryBaseAddr     = (uint32_t)buf;
    dma.DMA_DIR                = DMA_DIR_PeripheralDST;
    dma.DMA_BufferSize         = 2 * BUF_HALF;
    dma.DMA_PeripheralInc      = DMA_PeripheralInc_Disable;
    dma.DMA_MemoryInc          = DMA_MemoryInc_Enable;
    dma.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord;
    dma.DMA_MemoryDataSize     = DMA_MemoryDataSize_HalfWord;
    dma.DMA_Mode               = DMA_Mode_Circular;
    dma.DMA_Priority           = DMA_Priority_Medium;
    dma.DMA_M2M                = DMA_M2M_Disable;
    DMA_Init(DMA1_Channel2, &dma);
    NVIC_EnableIRQ(DMA1_Channel2_IRQn);

    /* TIM2: 64kHz PWM、CH3 は中点で待機 */
    tim.TIM_Prescaler         = 0;
    tim.TIM_Period            = PWM_PERIOD - 1;
    tim.TIM_ClockDivision     = TIM_CKD_DIV1;
    tim.TIM_CounterMode       = TIM_CounterMode_Up;
    tim.TIM_RepetitionCounter = 0;
    TIM_TimeBaseInit(TIM2, &tim);

    oc.TIM_OCMode      = TIM_OCMode_PWM1;
    oc.TIM_OutputState = TIM_OutputState_Enable;
    oc.TIM_Pulse       = PWM_MID;
    oc.TIM_OCPolarity  = TIM_OCPolarity_High;
    oc.TIM_OCIdleState = TIM_OCIdleState_Reset;
    TIM_OC3Init(TIM2, &oc);
    TIM_OC3PreloadConfig(TIM2, TIM_OCPreload_Enable);
    TIM_ARRPreloadConfig(TIM2, ENABLE);
    TIM_Cmd(TIM2, ENABLE);

    running = false;
    gate_on = false;
    current = TONE_NONE;
}

#if TONE_LEVEL_PCT * 1414 > 100 * 1000
#error "TONE_LEVEL_PCT: 2 周波の尖頭値 (√2 倍) が PWM のフルスケールを超える"
#endif

/* 1/√n (Q10)。n = 周波数の数 */
static const uint16_t inv_sqrt_q10[] = { 0, 1024, 724, 591, 512 };
_Static_assert(MAX_FREQS < sizeof inv_sqrt_q10 / sizeof inv_sqrt_q10[0], "inv_sqrt_q10");

/* 周波数を設定する。n 周波なら 1 周波数あたりの振幅を 1/√n にして、合計の電力を
 * JP の 1 周波と同じにする (NTT の発信音のレベルの範囲に入れる) */
static void set_freqs(const uint16_t *f)
{
    const int32_t total = PWM_MID * TONE_LEVEL_PCT / 100;
    int n = 0;

    for (int k = 0; k < MAX_FREQS; k++)
        if (f[k] != 0)
            n++;
    const int32_t each = (total * inv_sqrt_q10[n]) >> 10;
    NVIC_DisableIRQ(DMA1_Channel2_IRQn);
    for (int k = 0; k < MAX_FREQS; k++) {
        inc[k] = (uint32_t)(((uint64_t)f[k] << 32) / PWM_HZ);
        amp[k] = (f[k] != 0) ? each : 0;
    }
    NVIC_EnableIRQ(DMA1_Channel2_IRQn);
}

static void gate(bool on)
{
    NVIC_DisableIRQ(DMA1_Channel2_IRQn);
    gate_on = on;
    if (on && !running) {
        /* 位相 0、振幅 0 から上げていく。両方の半分を埋めてから先頭から読ませる */
        for (int k = 0; k < MAX_FREQS; k++)
            phase[k] = 0;
        env = 0;
        fill(buf);
        prev_silent = fill(buf + BUF_HALF);
        DMA_Cmd(DMA1_Channel2, DISABLE);
        DMA_SetCurrDataCounter(DMA1_Channel2, 2 * BUF_HALF);
        DMA_ClearITPendingBit(DMA1_IT_GL2);
        DMA_ITConfig(DMA1_Channel2, DMA_IT_HT | DMA_IT_TC, ENABLE);
        DMA_Cmd(DMA1_Channel2, ENABLE);
        TIM_DMACmd(TIM2, TIM_DMA_Update, ENABLE);
        running = true;
    }
    NVIC_EnableIRQ(DMA1_Channel2_IRQn);
}

void tone_set_us(bool on)
{
    tone_stop();
    us = on;
}

void tone_play(tone_t t)
{
    if (t == current)
        return;
    current = t;
    start_pending = true;
    if (t != TONE_NONE)
        set_freqs(tone_defs[us][t].freq);   /* 鳴っていても位相は続く */
    gate(t != TONE_NONE && tone_defs[us][t].lead_ms == 0);
}

void tone_stop(void)
{
    tone_play(TONE_NONE);
}

tone_t tone_current(void)
{
    return current;
}

bool tone_sounding(void)
{
    return gate_on;
}

void tone_task(uint32_t now_ms)
{
    const tone_def_t *c = &tone_defs[us][current];

    if (start_pending) {
        start_ms = now_ms;
        start_pending = false;
    }
    if (current == TONE_NONE || c->off_ms == 0)
        return;
    uint32_t period  = (uint32_t)(c->on_ms + c->off_ms);
    uint32_t elapsed = now_ms - start_ms;
    if (elapsed < c->lead_ms)
        return;             /* tone_play() で止めたまま */
    elapsed -= c->lead_ms;
    if (c->bursts != 0 && elapsed >= period * (c->bursts - 1u) + c->on_ms) {
        tone_stop();        /* 最後の ON の終わり */
        return;
    }
    bool on = elapsed % period < c->on_ms;
    if (on != gate_on)
        gate(on);
}

void DMA1_Channel2_IRQHandler(void)
{
    uint16_t *p;

    if (DMA_GetITStatus(DMA1_IT_HT2)) {
        DMA_ClearITPendingBit(DMA1_IT_HT2);
        p = buf;                /* 前半を読み終えた */
    } else {
        DMA_ClearITPendingBit(DMA1_IT_TC2);
        p = buf + BUF_HALF;     /* 後半を読み終えた */
    }

    /* いま読んでいる半分が無音で、まだ止めたままなら、そこで止める */
    if (prev_silent && !gate_on) {
        DMA_ITConfig(DMA1_Channel2, DMA_IT_HT | DMA_IT_TC, DISABLE);
        TIM_DMACmd(TIM2, TIM_DMA_Update, DISABLE);
        TIM_SetCompare3(TIM2, PWM_MID);
        running = false;
        return;
    }
    prev_silent = fill(p);
}
