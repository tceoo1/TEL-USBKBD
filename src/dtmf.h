/*
 * dtmf.h - DTMF デコーダ (Goertzel 法、固定小数点)
 *
 * 12bit ADC のサンプルを DTMF_HOP 個ずつ dtmf_feed() に渡す。直前の分と合わせた
 * DTMF_N サンプルの窓で判定し、新しく確定した数字を 1 回だけ返す (無ければ EV_NONE)。
 * ハードウェアに依存しないので、ホスト上でテストできる。
 */
#ifndef DTMF_H
#define DTMF_H

#include <stdbool.h>
#include <stdint.h>
#include "event.h"

void        dtmf_init(void);
/* 本装置が電話機に出すトーンの地域 (false = JP 400Hz、true = US)。その周波数の成分を
 * 判定前に差し引く。初期値は JP。dtmf_init() では変わらない */
void        dtmf_set_tones(bool us);
tel_event_t dtmf_feed(const uint16_t *samples);

#endif /* DTMF_H */
