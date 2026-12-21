/*
 * input.h - 数字モード / かなモードの切り替えと、送るキーの決定
 *
 * 受話器を上げると数字モードで始まる。通話中に次のコードでモードを切り替える
 * (ポケベルの開始・解除コード):
 *   *2*2 / *6*6 / **9   かなモードに入る
 *   *8                  数字モードに戻る
 * '*' を受けたら、コードになるかが分かるまで後の入力を溜める。コードにならないと
 * 分かったとき、または INPUT_CMD_TIMEOUT_MS 入力が無いときは、溜めた入力を順に
 * 今のモードで処理する。'*' 自体はどちらのモードでも何も送らない。かなモードでは、捨てた
 * 入力として知らせる (変換は 2 桁のコード STD 80 / 旧ドコモ 98。'*' を変換にすると、
 * 続けて打った 81 などと合わせて "*8" に読めてしまう)。
 * かなモードで 1 桁目の後 INPUT_KANA_DIGIT_TIMEOUT_MS 入力が無いときは、1 桁目を捨てる
 * (input_take_dropped() で分かる。呼び出し側が短い話中音で知らせる)。
 * 付かない濁点・「小」、送れない記号、コードにならない '*'、1 桁目だけで '#' や
 * "*8" が来たときの 1 桁目も、捨てて同じように知らせる (取り消しとオンフックでは知らせない)。
 * フッキング (EV_FLASH(n)) は回数で:
 *   1  Enter (確定)。かなの 1 桁目だけを受けていれば、それを捨てるだけで
 *      Enter は送らない (取り消しなので知らせない)
 *   2  直前の 1 文字を取り消す。送っていない入力 (溜めている '*'、かなの
 *      1 桁目) があれば、最後のものを 1 つ捨てるだけ。無ければ BackSpace
 *   3  モード切り替え (数字 ⇔ かな)
 *   ほかの回数は何もしない
 * 1、3 で '*' の後を溜めていれば、先に時間切れと同じく処理する。3 では、かなの
 * 1 桁目は捨てて input_take_dropped() で知らせ、操作はそのまま行う。
 * '#' はどちらのモードでも Enter (確定)。'#' から INPUT_HASH_REPEAT_MS 以内の (間に他の入力が
 * 無い) '#' は無視するので、"##" でも "#" でも Enter 1 回になる ("####" は 2 回)。
 * 間を空けた '#' '#' は Enter 2 回 (確定してから改行・送信)。
 *
 * IME の自動切り替え (kana_config() の ime。DIP SW4) が有効なら、受話器を上げたときと
 * 数字モードに戻るときに LANG2 (戻るときは確定してから)、かなモードに入るときに LANG1 を
 * 送る (kana_ime())。かなモードの英字の前後の切り替えは kana.c。
 *
 * 数字モードは keymap_lookup()、かなモードは kana_feed() でキーにする。
 * ハードウェアに依存しないので、ホスト上でテストできる。
 */
#ifndef INPUT_H
#define INPUT_H

#include <stdbool.h>
#include <stdint.h>
#include "event.h"
#include "keymap.h"

/* input_feed() / input_poll() が 1 回に出すキーの最大数 */
#define INPUT_MAX_KEYS  16

typedef enum {
    INPUT_MODE_DIGIT,
    INPUT_MODE_KANA,
} input_mode_t;

/* 状態を捨てて数字モードにする */
void         input_reset(void);
/* イベントを 1 つ処理し、送るキーを out に書く。戻り値は個数 */
uint8_t      input_feed(tel_event_t ev, uint32_t now_ms, keycode_t out[INPUT_MAX_KEYS]);
/* 溜めている入力が時間切れなら処理し、送るキーを out に書く。メインループから呼ぶ。
 * dialing はダイヤルやフッキングの判定中のとき true。時間切れを待たせる */
uint8_t      input_poll(uint32_t now_ms, bool dialing, keycode_t out[INPUT_MAX_KEYS]);
input_mode_t input_mode(void);
/* '*' の後を溜めて、コードかどうかを待っているとき true */
bool         input_cmd_pending(void);
/* 前に呼んでから、かなモードの入力を捨てたら true。呼ぶと戻す */
bool         input_take_dropped(void);

#endif /* INPUT_H */
