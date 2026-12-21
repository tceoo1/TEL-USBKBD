/*
 * kana.h - 2タッチ入力 (ポケベル打ち) → ローマ字のキー入力
 *
 * 数字を 2 桁ずつかな・英数記号として読み、ホストの IME (ローマ字入力) に送るキーにする。
 * '#' は Enter (確定)。'*' はモード切り替えのコード専用 (input.c) で、ここに来たものは捨てる。
 * 「変換」(STD 80、旧ドコモ 98。本装置の拡張) は Space。スペースのコード (STD 88、旧ドコモ 09) は
 * Enter で確定してから Space を送る (IME がオンなら全角スペース)。未確定の文字が無ければ Space だけ
 * (何も無いのに Enter を送ると改行や送信になる)。かなモードに入った直後は、ime = false なら
 * 残っているかもしれないとみなす。
 * かなモードへの出入りと、'#' の直後の '#' を無視するのは input.c が扱う。
 * かなはすぐ送る。濁点・半濁点と「小」(STD 89、旧ドコモ 88。本装置の拡張) は後から来るので、
 * 直前に送ったかなに付くときは BackSpace で消して打ち直す (21 04 → ka BS ga、81 89 → ya BS xya)。
 * IME の未確定の 1 かなが BackSpace 1 回で消える前提。
 * 間に確定・変換・記号・取り消しなどが入った後の濁点・半濁点・「小」は捨てる。
 * 小さい文字は x + ローマ字で送る。小さくした文字に濁点は付かず、濁点を付けた文字も小さくできない。
 * 変換表は docs/manual.md の 10 章。
 *
 * IME の自動切り替え (kana_config() の ime = true。DIP SW4):
 *   英字 (A〜Z) は、確定 (Enter)、LANG2、英字、LANG1 の順に送る (IME をオフにして送る)。
 *   ime = false なら Shift+英字だけ (IME がオンなら、IME が半角英字にする)。
 *   切り替えのキーの後には KEY_WAIT を入れる (送る側が KBD_WAIT_MS 空ける)。
 *   確定の Enter は、IME に未確定の文字が残っているかもしれないときだけ送る
 *   (何も無いのに Enter を送ると改行になってしまう)。送ったかな・記号の数を数え、取り消し
 *   (kana_undo()) で減らす。変換した後は数が分からないので、確定するまで残っているとみなす。
 */
#ifndef KANA_H
#define KANA_H

#include <stdbool.h>
#include <stdint.h>
#include "event.h"
#include "keymap.h"

/* kana_feed() が 1 回に出すキーの最大数 */
#define KANA_MAX_KEYS   8

/* docomo: 英数記号を旧ドコモの表で読む (false は STD)
 * us:     ホストの配列を US とみなす (false は JIS)
 * ime:    IME を LANG1 / LANG2 で自動で切り替える */
void    kana_config(bool docomo, bool us, bool ime);
/* 途中の入力 (1 桁目) を捨てる。ime = true なら、IME には未確定の文字が無いとみなす */
void    kana_reset(void);
/* イベントを 1 つ処理し、送るキーを out に書く。戻り値は個数 */
uint8_t kana_feed(tel_event_t ev, keycode_t out[KANA_MAX_KEYS]);
/* 1 桁目だけを捨てる (直前に送ったかなには、まだ濁点や「小」が付く)。捨てたら true */
bool    kana_drop_first(void);
/* 取り消しで BackSpace を送る前に呼ぶ。直前に送ったかなに、もう濁点や「小」を付けず、
 * 未確定の文字を 1 つ減らす (無くなれば、IME を off にする前に確定しない) */
void    kana_undo(void);
/* 前に呼んでから kana_feed() が入力を捨てていたら true。呼ぶと戻す。捨てるのは:
 *   付かない濁点・半濁点・「小」、送れない記号、1 桁目だけで '#' が来たときの 1 桁目、'*' (1 桁目があればそれも)。
 * オンフックで捨てたものは数えない */
bool    kana_take_dropped(void);
/* 1 桁目を受けて 2 桁目を待っているとき true */
bool    kana_pending(void);
/* IME を on (LANG1) / off (LANG2) にするキーを out に書く。戻り値は個数。
 * kana_config() の ime が false なら何も書かない。off にする前には、未確定の文字が
 * 残っているかもしれなければ確定 (Enter) する。数字モードとの出入りで input.c が使う */
uint8_t kana_ime(bool on, keycode_t out[KANA_MAX_KEYS]);

#endif /* KANA_H */
