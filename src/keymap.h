/*
 * keymap.h - 電話機のイベント → HID キー
 */
#ifndef KEYMAP_H
#define KEYMAP_H

#include <stdint.h>
#include "event.h"

typedef struct {
    uint8_t modifier;   /* bit0: LCtrl, bit1: LShift, bit2: LAlt, bit3: LGUI, ... */
    uint8_t usage;      /* HID Usage ID (0 = 割り当て無し) */
} keycode_t;

/* HID Usage ID (Keyboard/Keypad Page)。キーの位置で決まり、印字は配列 (JIS / US) による */
#define HID_KEY_A           0x04    /* 'a'..'z' = 0x04..0x1D */
#define HID_KEY_1           0x1E    /* '1'..'9' = 0x1E..0x26 */
#define HID_KEY_0           0x27
#define HID_KEY_ENTER       0x28
#define HID_KEY_BACKSPACE   0x2A
#define HID_KEY_SPACE       0x2C
#define HID_KEY_MINUS       0x2D
#define HID_KEY_BACKSLASH   0x31    /* US の '\\' キー */
#define HID_KEY_COLON       0x34    /* JIS の ':' '*' キー (US の ''' キー) */
#define HID_KEY_SLASH       0x38
#define HID_KEY_INTL3       0x89    /* JIS の '¥' キー */
#define MOD_LSHIFT          0x02
/* IME の切り替え (絶対指定。押せば必ずその状態になる) */
#define HID_KEY_LANG1   0x90    /* IME オン (Windows: ひらがな、Mac: かなキー) */
#define HID_KEY_LANG2   0x91    /* IME オフ (Windows: 半角英数、Mac: 英数キー) */
/* キーではなく「次のキーまで KBD_WAIT_MS 空ける」印。送るキューの中だけで使い、
 * ホストには送らない (0x03 は HID の ErrorUndefined で、キーには使われない) */
#define KEY_WAIT        0x03

keycode_t keymap_lookup(tel_event_t ev);

#endif /* KEYMAP_H */
