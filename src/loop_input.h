/*
 * loop_input.h - ループ電流検出入力の 1ms サンプリング (TIM4)
 *
 * 割り込みの中で pulse_step() を回し、確定したイベントを FIFO に積む。
 */
#ifndef LOOP_INPUT_H
#define LOOP_INPUT_H

#include <stdbool.h>
#include <stdint.h>
#include "event.h"

void        loop_input_init(void);
/* FIFO から 1 つ取り出す (無ければ EV_NONE) */
tel_event_t loop_input_get_event(void);
bool        loop_input_offhook(void);
/* ダイヤルやフッキングの判定中、または結果がまだ FIFO にあるとき true */
bool        loop_input_dialing(void);
/* 起動からの経過時間 [ms] */
uint32_t    millis(void);

#endif /* LOOP_INPUT_H */
