/*
 * keymap.c - 電話機のイベント → HID キー
 *
 * 数字はメインキーボード上段の数字キー (NumLock の状態に依存しない)。'#' は Enter (確定)。
 * '*' はモード切り替えのコード専用で、文字としては送らない (input.c)。
 * 'A'-'D'、フック操作は割り当て無し。フッキングは input.c が扱う。
 */
#include "keymap.h"

keycode_t keymap_lookup(tel_event_t ev)
{
    keycode_t k = { 0, 0 };

    if (ev >= '1' && ev <= '9')
        k.usage = (uint8_t)(HID_KEY_1 + (ev - '1'));
    else if (ev == '0')
        k.usage = HID_KEY_0;
    else if (ev == '#')
        k.usage = HID_KEY_ENTER;

    return k;
}
