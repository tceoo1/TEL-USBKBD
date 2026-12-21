/*
 * dipsw.h - DIP スイッチの読み取り
 *
 * 割り当ては docs/manual.md の 2 章。かな入力は DIP ではなく、通話中に
 * *2*2 / *8 で切り替える (input.h)。
 */
#ifndef DIPSW_H
#define DIPSW_H

#include <stdint.h>

/* dipsw_read() の各ビット (1 = ON) */
#define DIPSW_TONE_US   (1u << 0)   /* SW1: 電話機に出すトーンを US にする (OFF は JP) */
#define DIPSW_DOCOMO    (1u << 1)   /* SW2: 変換表を旧ドコモにする (OFF は STD) */
#define DIPSW_US        (1u << 2)   /* SW3: ホストの配列を US にする (OFF は JIS) */
#define DIPSW_IME       (1u << 3)   /* SW4: IME を LANG1/LANG2 で自動で切り替える (kana.h) */

void    dipsw_init(void);
uint8_t dipsw_read(void);

#endif /* DIPSW_H */
