/*
 * dtmf.c - DTMF デコーダ (Goertzel 法、固定小数点)
 *
 * 振幅 A の正弦波に対する Goertzel の電力は (A*N/2)^2、ブロックのエネルギーは
 * Σx^2 = N*A^2/2 なので、2*P/(N*E) は 「その周波数に集中しているエネルギーの割合」
 * になる。これを使って、音声などの DTMF 以外の音を除外する。
 *
 * 本装置は電話機にトーン (発信音など) を送るので、ADC にはそれも混ざる。
 * 自分が出す周波数 (JP: 400Hz、US: 350 / 440 / 480 / 620Hz) の成分 (2*P/N) は、
 * 全エネルギーから差し引いてから判定する。鳴らしているかどうかによらず、
 * dtmf_set_tones() で選んだ地域の周波数をすべて差し引く。
 */
#include <stdbool.h>
#include <string.h>
#include "dtmf.h"
#include "config.h"

/* 2*cos(2*pi*f/DTMF_FS) の Q14 表現 (DTMF_FS = 8000Hz) */
static const int32_t row_coef[4] = { 27980, 26956, 25701, 24219 }; /*  697,  770,  852,  941 Hz */
static const int32_t col_coef[4] = { 19073, 16325, 13085,  9315 }; /* 1209, 1336, 1477, 1633 Hz */

/* 自分が出すトーンの周波数の 2*cos(2*pi*f/8000) (Q14) */
static const int32_t jp_tone_coef[] = { 31164 };                      /* 400 Hz */
static const int32_t us_tone_coef[] = { 31538, 30831, 30467, 28959 }; /* 350, 440, 480, 620 Hz */
#if DTMF_FS != 8000
#error "tone coefficients must be recalculated"
#endif

static const char keypad[4][4] = {
    { '1', '2', '3', 'A' },
    { '4', '5', '6', 'B' },
    { '7', '8', '9', 'C' },
    { '*', '0', '#', 'D' },
};

static uint16_t    win[DTMF_N];   /* 直近 DTMF_N サンプル */
static uint16_t    win_fill;      /* 起動直後に溜まったサンプル数 (DTMF_N で頭打ち) */
static tel_event_t current;       /* 確定中の数字 (EV_NONE = 無音) */
static tel_event_t candidate;     /* 確定待ちの数字 */
static uint8_t     on_count;
static uint8_t     off_count;
static int64_t     ref_energy;    /* 確定中の数字を検出した窓のエネルギー */
static const int32_t *tone_coef = jp_tone_coef;   /* 差し引く周波数 */
static int            tone_count = 1;

static int64_t goertzel(const int16_t *x, int32_t coef)
{
    int32_t s1 = 0, s2 = 0;

    for (int i = 0; i < DTMF_N; i++) {
        int32_t s0 = x[i] + (int32_t)(((int64_t)coef * s1) >> 14) - s2;
        s2 = s1;
        s1 = s0;
    }
    return (int64_t)s1 * s1 + (int64_t)s2 * s2
         - ((((int64_t)coef * s1) >> 14) * s2);
}

/* 4 つの電力から最大のものを選ぶ。2 番目との差が足りなければ -1。 */
static int pick_peak(const int64_t p[4])
{
    int best = 0;

    for (int i = 1; i < 4; i++)
        if (p[i] > p[best])
            best = i;
    for (int i = 0; i < 4; i++)
        if (i != best && p[i] * DTMF_REL_PEAK_RATIO > p[best])
            return -1;
    return best;
}

/*
 * 窓 1 つを判定する。energy に窓全体の、hop_energy に後ろ DTMF_HOP サンプルの
 * エネルギー (平均を引いたもの) を返す。
 */
static tel_event_t detect(const uint16_t *samples, int64_t *energy_out, int64_t *hop_energy)
{
    static int16_t x[DTMF_N];
    int32_t sum = 0;
    int64_t energy = 0;
    int64_t row_p[4], col_p[4];

    for (int i = 0; i < DTMF_N; i++)
        sum += samples[i];
    int32_t mean = sum / DTMF_N;

    *hop_energy = 0;
    for (int i = 0; i < DTMF_N; i++) {
        x[i] = (int16_t)((int32_t)samples[i] - mean);
        int32_t e = (int32_t)x[i] * x[i];
        energy += e;
        if (i >= DTMF_N - DTMF_HOP)
            *hop_energy += e;
    }
    *energy_out = energy;

    /* どの周波数もビンの中心から外れているので少なめに見積もられる (除き過ぎない)。
     * US の 440 と 480Hz はビン 1 つぶんしか離れておらず互いに漏れ込むので、
     * 除き過ぎると下の集中度の判定が甘くなる */
    for (int i = 0; i < tone_count; i++)
        energy -= goertzel(x, tone_coef[i]) * 2 / DTMF_N;

    if (energy < (int64_t)DTMF_N * DTMF_MIN_RMS * DTMF_MIN_RMS)
        return EV_NONE;

    for (int i = 0; i < 4; i++) {
        row_p[i] = goertzel(x, row_coef[i]);
        col_p[i] = goertzel(x, col_coef[i]);
    }

    int r = pick_peak(row_p);
    int c = pick_peak(col_p);
    if (r < 0 || c < 0)
        return EV_NONE;

    int64_t pr = row_p[r];
    int64_t pc = col_p[c];

    /* 二周波電力差 (低群と高群のレベル差)。高群が強い側を広く許す */
    if (pc > pr * DTMF_TWIST_HIGH_RATIO || pr > pc * DTMF_TWIST_LOW_RATIO)
        return EV_NONE;

    /* 2 トーンへのエネルギー集中度 */
    if ((pr + pc) * 2 * 100 < (int64_t)DTMF_PURITY_PCT * DTMF_N * energy)
        return EV_NONE;

    return (tel_event_t)keypad[r][c];
}

void dtmf_set_tones(bool us)
{
    tone_coef  = us ? us_tone_coef : jp_tone_coef;
    tone_count = us ? (int)(sizeof us_tone_coef / sizeof us_tone_coef[0])
                    : (int)(sizeof jp_tone_coef / sizeof jp_tone_coef[0]);
}

void dtmf_init(void)
{
    win_fill   = 0;
    current    = EV_NONE;
    candidate  = EV_NONE;
    on_count   = 0;
    off_count  = 0;
    ref_energy = 0;
}

tel_event_t dtmf_feed(const uint16_t *samples)
{
    int64_t energy, hop_energy;

    memmove(win, win + DTMF_HOP, (DTMF_N - DTMF_HOP) * sizeof win[0]);
    memcpy(win + DTMF_N - DTMF_HOP, samples, DTMF_HOP * sizeof win[0]);
    if (win_fill < DTMF_N) {
        win_fill += DTMF_HOP;
        if (win_fill < DTMF_N)
            return EV_NONE;
    }

    tel_event_t d = detect(win, &energy, &hop_energy);

    if (current != EV_NONE) {
        /* 新しいホップが休止なら、すぐに解除する。この窓の前半は確定中の信号の
         * 残りなので、次の数字の検出には数えない */
        if (hop_energy * DTMF_N * DTMF_PAUSE_RATIO < ref_energy * DTMF_HOP
            || hop_energy < (int64_t)DTMF_HOP * DTMF_MIN_RMS * DTMF_MIN_RMS) {
            current = EV_NONE;
            candidate = EV_NONE;
            off_count = 0;
            on_count = 0;
            return EV_NONE;
        }
        /* 確定中: 同じ数字が続く限り保持し、途切れが続いたら解除 */
        if (d == current) {
            ref_energy = energy;
            off_count = 0;
            return EV_NONE;
        }
        if (++off_count < DTMF_OFF_BLOCKS)
            return EV_NONE;
        current = EV_NONE;
        off_count = 0;
        on_count = 0;
    }

    if (d == EV_NONE) {
        on_count = 0;
        return EV_NONE;
    }
    if (d != candidate) {
        candidate = d;
        on_count = 0;
    }
    if (++on_count < DTMF_ON_BLOCKS)
        return EV_NONE;

    current = d;
    candidate = EV_NONE;
    on_count = 0;
    off_count = 0;
    ref_energy = energy;
    return d;
}
