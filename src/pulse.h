/*
 * pulse.h - ダイヤルパルス / フッキング / フック検出
 *
 * pulse_step() を 1ms ごとに呼び、ループ電流の有無を渡す。
 * 確定したイベントを返す (無ければ EV_NONE)。
 * ハードウェアに依存しないので、ホスト上でテストできる。
 */
#ifndef PULSE_H
#define PULSE_H

#include <stdbool.h>
#include "event.h"

void        pulse_init(void);
tel_event_t pulse_step(bool loop_closed);
bool        pulse_offhook(void);
/* ダイヤルやフッキングを数えていて、まだ結果が出ていないとき true */
bool        pulse_dialing(void);

#endif /* PULSE_H */
