/*
 * pulse.c - ダイヤルパルス / フッキング / フック検出
 *
 *   ONHOOK --(閉が OFFHOOK_MS 継続)--> IDLE            [EV_OFFHOOK]
 *   IDLE   --(開)--------------------> BREAK
 *   BREAK  --(閉)--------------------> MAKE  (ブレーク長でパルスかフッキングを数える)
 *   BREAK  --(開が ONHOOK_MS 継続)---> ONHOOK          [EV_ONHOOK]
 *   MAKE   --(開)--------------------> BREAK
 *   MAKE   --(閉が INTERDIGIT_MS 継続、フッキング無し)---> IDLE  [数字]
 *   MAKE   --(閉が FLASH_CONFIRM_MS 継続、フッキング有り)-> IDLE  [EV_FLASH(回数)]
 *
 * ブレーク長:
 *   BREAK_MIN_MS〜BREAK_MAX_MS     ダイヤルパルス
 *   BREAK_MAX_MS 超〜FLASH_MAX_MS  フッキング
 *   それ以外 (ONHOOK_MS 未満)       不正
 *
 * IDLE から始まり IDLE に戻るまで (1 桁、またはフッキングのひとまとまり) を
 * 出さずに捨てるのは:
 *   - オフフック確定から GUARD_MS 以内に始まった (受話器を取った直後の跳ね)
 *   - 不正なブレークを含む
 *   - パルスとフッキングが混ざっている
 * オンフックになったときは、数えていたものも捨てる。
 */
#include <stdint.h>
#include "pulse.h"
#include "config.h"

typedef enum {
    PS_ONHOOK,
    PS_IDLE,
    PS_BREAK,
    PS_MAKE,
} pulse_state_t;

static pulse_state_t state;
static uint8_t  debounce;   /* 0..PULSE_DEBOUNCE_MS の積分カウンタ */
static bool     closed;     /* チャタリング除去後のループ状態 */
static uint16_t timer;      /* 現在の状態が続いている時間 [ms] */
static uint8_t  count;      /* ダイヤルパルスの数 */
static uint8_t  flashes;    /* フッキングの数 */
static bool     valid;      /* 数えたものを出してよいか */
static uint16_t guard;      /* オフフック直後のガードの残り [ms] */

void pulse_init(void)
{
    state    = PS_ONHOOK;
    debounce = 0;
    closed   = false;
    timer    = 0;
    count    = 0;
    flashes  = 0;
    valid    = false;
    guard    = 0;
}

bool pulse_offhook(void)
{
    return state != PS_ONHOOK;
}

bool pulse_dialing(void)
{
    return state == PS_BREAK || state == PS_MAKE;
}

tel_event_t pulse_step(bool loop_closed)
{
    tel_event_t ev = EV_NONE;

    if (loop_closed) {
        if (debounce < PULSE_DEBOUNCE_MS && ++debounce == PULSE_DEBOUNCE_MS)
            closed = true;
    } else {
        if (debounce > 0 && --debounce == 0)
            closed = false;
    }

    if (timer < UINT16_MAX)
        timer++;
    if (guard > 0)
        guard--;

    switch (state) {
    case PS_ONHOOK:
        if (!closed) {
            timer = 0;
        } else if (timer >= PULSE_OFFHOOK_MS) {
            state = PS_IDLE;
            guard = PULSE_GUARD_MS;
            ev = EV_OFFHOOK;
        }
        break;

    case PS_IDLE:
        if (!closed) {
            state = PS_BREAK;
            timer = 0;
            count = 0;
            flashes = 0;
            valid = guard == 0;
        }
        break;

    case PS_BREAK:
        if (closed) {
            if (timer >= PULSE_BREAK_MIN_MS && timer <= PULSE_BREAK_MAX_MS) {
                if (count < UINT8_MAX)
                    count++;
            } else if (timer > PULSE_BREAK_MAX_MS && timer <= PULSE_FLASH_MAX_MS) {
                if (flashes < UINT8_MAX)
                    flashes++;
            } else {
                valid = false;
            }
            state = PS_MAKE;
            timer = 0;
        } else if (timer >= PULSE_ONHOOK_MS) {
            /* ダイヤルやフッキングの途中で切られた場合も、数えたものは捨てる */
            state = PS_ONHOOK;
            timer = 0;
            ev = EV_ONHOOK;
        }
        break;

    case PS_MAKE:
        if (!closed) {
            state = PS_BREAK;
            timer = 0;
        } else if (flashes == 0 && timer >= PULSE_INTERDIGIT_MS) {
            state = PS_IDLE;
            if (valid && count >= 1 && count <= 10)
                ev = count == 10 ? '0' : (tel_event_t)('0' + count);
        } else if (flashes > 0 && timer >= PULSE_FLASH_CONFIRM_MS) {
            state = PS_IDLE;
            if (valid && count == 0 && flashes <= EV_FLASH_MAX)
                ev = EV_FLASH(flashes);
        }
        break;
    }

    return ev;
}
