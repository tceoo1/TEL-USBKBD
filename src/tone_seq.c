/*
 * tone_seq.c - 受話器に聞かせる音の進行。説明は tone_seq.h
 */
#include "config.h"
#include "tone.h"
#include "tone_seq.h"

static uint32_t dial_deadline;  /* 発信音を話中音に替える時刻 */
static uint32_t dial_resume;    /* この時刻までは発信音を鳴らさない */

static bool tone_is_mode(void)
{
    return tone_current() == TONE_MODE_KANA || tone_current() == TONE_MODE_DIGIT;
}

void tone_seq_event(tel_event_t ev, bool mode_changed, bool kana, uint32_t now_ms)
{
    if (ev == EV_OFFHOOK) {
        tone_play(TONE_DIAL);
        dial_resume   = now_ms;
        dial_deadline = now_ms + DIAL_TIMEOUT_MS;
        return;                     /* 受話器を上げて数字モードに戻るときは、発信音だけにする */
    }
    /* オンフックで止める。ほかは止め、2 桁目をまだ待つなら tone_seq_task() がすぐ第 2 発信音を鳴らす */
    tone_stop();
    if (ev != EV_ONHOOK)
        dial_resume = now_ms + TONE_RESUME_MS;
    if (mode_changed)
        tone_play(kana ? TONE_MODE_KANA : TONE_MODE_DIGIT);
}

void tone_seq_dropped(void)
{
    if (!tone_is_mode())
        tone_play(TONE_BUSY_SHORT);
}

void tone_seq_task(uint32_t now_ms, bool offhook, bool dialing, bool second_digit)
{
    tone_t cur = tone_current();

    if (dialing) {
        tone_stop();
        dial_resume = now_ms + TONE_RESUME_MS;
        return;
    }

    /* '*' の続きを待ち終えて溜めた入力を処理したときは、イベント無しで 2 桁目待ちが変わる */
    if (offhook && second_digit) {
        if (cur == TONE_NONE || cur == TONE_DIAL)
            tone_play(TONE_SECOND_DIAL);
    } else if (cur == TONE_SECOND_DIAL) {
        tone_stop();
        dial_resume = now_ms + TONE_RESUME_MS;
    } else if (cur == TONE_DIAL) {
        if ((int32_t)(now_ms - dial_deadline) >= 0)
            tone_play(TONE_BUSY);
    } else if (cur == TONE_NONE && offhook
               && (int32_t)(now_ms - dial_resume) >= 0) {
        tone_play(TONE_DIAL);
        dial_deadline = now_ms + DIAL_TIMEOUT_MS;
    }

    cur = tone_current();
    tone_task(now_ms);
    /* 知らせの音が鳴り終わった。発信音とつながって聞こえないように空ける */
    if (cur != TONE_NONE && tone_current() == TONE_NONE)
        dial_resume = now_ms + TONE_RESUME_MS;
}
