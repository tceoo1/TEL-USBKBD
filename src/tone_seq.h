/*
 * tone_seq.h - 受話器に聞かせる音の進行 (いつ、どの音を鳴らすか)
 *
 * 受話器を上げているあいだ、入力を待つときは発信音を鳴らす。数字・'*'・'#' を受けたら止め、
 * TONE_RESUME_MS のあいだ次の入力が無ければ、また鳴らす。発信音のまま入力が
 * DIAL_TIMEOUT_MS 無ければ話中音にし、次の入力で発信音に戻す。オンフックで止める。
 * ダイヤルやフッキングは、数え終わるのを待たず、回し始め・押し始めでどの音も止める
 * (確定までの 0.2〜0.7 秒に、前の音が短く聞こえないようにする)。
 * かなモードで入力を捨てたときは短い話中音。
 * 鳴り終わる前でも、次の数字・'*'・'#' で止める (その入力も捨てたら、頭から鳴らし直す)。
 * フッキングでモードを切り替えたときは、切り替えた先のモードの音を鳴らす (これも次の数字・
 * '*'・'#' で止める)。同時にかなの 1 桁目を捨てていても、短い話中音よりこちらを優先する。
 * かなモードで 2 桁目を待つあいだは、発信音の代わりに第 2 発信音
 * (US はスタッター発信音) を鳴らす。
 *
 * 音そのもの (波形と断続) は tone.c。ここは tone.h の関数だけを使う。
 */
#ifndef TONE_SEQ_H
#define TONE_SEQ_H

#include <stdbool.h>
#include <stdint.h>
#include "event.h"

/* イベントを 1 つ処理した後 (input_feed() の後) に呼ぶ。
 * mode_changed: そのイベントで入力モードが変わった。kana: 変わった後がかなモード */
void tone_seq_event(tel_event_t ev, bool mode_changed, bool kana, uint32_t now_ms);
/* 入力を捨てたとき (input_take_dropped() が true) に呼ぶ */
void tone_seq_dropped(void);
/* メインループで毎回呼ぶ。tone_task() もここから呼ぶ。
 * offhook: 受話器を上げている。dialing: ダイヤルやフッキングを数えている途中。
 * second_digit: かなモードで 2 桁目を待っている */
void tone_seq_task(uint32_t now_ms, bool offhook, bool dialing, bool second_digit);

#endif /* TONE_SEQ_H */
