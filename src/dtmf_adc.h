/*
 * dtmf_adc.h - DTMF 入力のサンプリング (TIM3 → ADC1 → DMA1_CH1)
 *
 * TIM3 の更新イベントで 8kHz ごとに ADC を起動し、DMA で 2 面バッファに書き込む。
 * DTMF_HOP サンプル溜まるごとに dtmf_adc_get_block() でそのブロックを取り出せる。
 */
#ifndef DTMF_ADC_H
#define DTMF_ADC_H

#include <stdint.h>

void            dtmf_adc_init(void);
/* 新しいブロックがあれば先頭ポインタを返す (無ければ NULL)。
 * 次のブロックが溜まるまで (12.9ms) に処理を終えること。 */
const uint16_t *dtmf_adc_get_block(void);
/* 処理が間に合わずに捨てたブロック数。取り出されないまま次のブロックが
 * 溜まった回数だけを数える。取り出したブロックを処理している途中で DMA が
 * そこを上書きした場合 (処理が 1 ブロック分の時間を超えた場合) は数えない。 */
uint32_t        dtmf_adc_overruns(void);

#endif /* DTMF_ADC_H */
