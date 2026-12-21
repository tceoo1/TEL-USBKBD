/*
 * event.h - 電話機側イベントの定義
 *
 * 数字・記号はそのまま ASCII ('0'-'9', '*', '#', 'A'-'D') で表し、
 * フック状態の変化とフッキングは 0x80 以上の値で表す。
 */
#ifndef EVENT_H
#define EVENT_H

#include <stdint.h>

typedef uint8_t tel_event_t;

#define EV_NONE     0x00
#define EV_OFFHOOK  0x80
#define EV_ONHOOK   0x81
/* フッキング (受話器のフックを短く押す) を n 回 (1〜EV_FLASH_MAX) */
#define EV_FLASH_BASE   0x90
#define EV_FLASH_MAX    15
#define EV_FLASH(n)     ((tel_event_t)(EV_FLASH_BASE + (n)))
#define EV_IS_FLASH(ev) ((ev) > EV_FLASH_BASE && (ev) <= EV_FLASH_BASE + EV_FLASH_MAX)
#define EV_FLASH_COUNT(ev) ((ev) - EV_FLASH_BASE)

#endif /* EVENT_H */
