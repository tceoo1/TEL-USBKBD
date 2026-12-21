/*
 * tone.h - 電話機へ送る可聴トーンの生成 (JP: 400Hz、US: Precise Tone Plan の 2 周波)
 *
 * TIM2_CH3 の PWM のデューティを DMA で更新する。鳴っている間は 1ms ごとの
 * DMA 割り込みで次の 1ms ぶんの正弦波を合成する。ON/OFF の断続は tone_task() で行う。
 * 断続の起点は、tone_play() のあと最初に呼んだ tone_task() の時刻。
 */
#ifndef TONE_H
#define TONE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    TONE_NONE,
    TONE_DIAL,      /* 発信音: 連続 (JP 400Hz、US 350 + 440Hz) */
    TONE_BUSY,      /* 話中音: 0.5s ON / 0.5s OFF (JP 400Hz、US 480 + 620Hz) */
    TONE_BUSY_SHORT,/* 短い話中音: 入力を捨てたことを知らせる。TONE_LEAD_MS の無音の後、JP は話中音を
                     * TONE_SHORT_BUSY_BURSTS 回、US はリオーダー音 (0.25s ON / 0.25s OFF)
                     * を TONE_US_REORDER_BURSTS 回鳴らして止む */
    TONE_SECOND_DIAL,/* 2 桁目を待つ音: JP は第 2 発信音 (400Hz、0.125s ON / 0.125s OFF)、
                     * US はスタッター発信音 (350 + 440Hz、0.1s ON / 0.1s OFF) */
    TONE_MODE_KANA, /* かなモードに切り替えた知らせ: TONE_LEAD_MS の無音の後、2 桁目を待つ音を
                     * TONE_MODE_KANA_BURSTS 回鳴らして止む */
    TONE_MODE_DIGIT,/* 数字モードに切り替えた知らせ: 同じ無音の後、発信音を TONE_MODE_DIGIT_MS
                     * 鳴らして止む */
    TONE_COUNT
} tone_t;

void   tone_init(void);
/* 地域を選ぶ (false = JP、true = US)。鳴っている音は止める。初期値は JP */
void   tone_set_us(bool us);
void   tone_play(tone_t t);
void   tone_stop(void);
tone_t tone_current(void);
/* いま音を出しているか (断続の OFF と、鳴らす前の無音では false)。LED を音に合わせるのに使う */
bool   tone_sounding(void);
void   tone_task(uint32_t now_ms);

#endif /* TONE_H */
