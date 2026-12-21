/*
 * input.c - 数字モード / かなモードの切り替えと、送るキーの決定
 */
#include <string.h>
#include "config.h"
#include "input.h"
#include "kana.h"

/* モードを切り替えるコード。先頭はどれも '*' */
static const char *const codes[] = { "*2*2", "*6*6", "**9", "*8" };
#define CODE_TO_DIGIT   3       /* codes[] のうち、これより前はかなモードに入る */
#define CMD_MAX         4

static input_mode_t mode;
static tel_event_t  cmd[CMD_MAX];   /* '*' から溜めている入力 */
static uint8_t      cmd_len;
static uint32_t     cmd_time;       /* 最後に溜めた時刻 */
static bool         after_hash;     /* 直前の入力が (無視しなかった) '#' */
static uint32_t     last_time;      /* 最後に入力を受けた時刻 */
static bool         dropped;        /* 入力を捨てた (input_take_dropped() で戻す) */

static keycode_t *out_buf;
static uint8_t    n_out;

static void put(const keycode_t *k, uint8_t n)
{
    for (uint8_t i = 0; i < n && n_out < INPUT_MAX_KEYS; i++)
        out_buf[n_out++] = k[i];
}

/* 溜めた入力が、codes[] のどれかと一致すれば その添字、どれかの途中なら -1、
 * どれにもならなければ -2 */
static int match(void)
{
    bool prefix = false;

    for (int i = 0; i < (int)(sizeof codes / sizeof codes[0]); i++) {
        size_t len = strlen(codes[i]);
        if (cmd_len > len)
            continue;
        bool same = true;
        for (uint8_t j = 0; j < cmd_len; j++)
            if ((tel_event_t)codes[i][j] != cmd[j])
                same = false;
        if (!same)
            continue;
        if (cmd_len == len)
            return i;
        prefix = true;
    }
    return prefix ? -1 : -2;
}

/* コードとして扱わずに、今のモードで処理する */
static void process_plain(tel_event_t ev)
{
    if (mode == INPUT_MODE_KANA) {
        keycode_t k[KANA_MAX_KEYS];
        put(k, kana_feed(ev, k));
        dropped |= kana_take_dropped();
    } else {
        keycode_t k = keymap_lookup(ev);
        if (k.usage != 0)
            put(&k, 1);
    }
}

/* IME を on / off にする (DIP SW4 が ON のときだけ) */
static void ime(bool on)
{
    keycode_t k[KANA_MAX_KEYS];
    put(k, kana_ime(on, k));
}

static void execute(int code)
{
    if (code < CODE_TO_DIGIT) {
        if (mode != INPUT_MODE_KANA) {
            mode = INPUT_MODE_KANA;
            kana_reset();
            ime(true);
        }
    } else if (mode == INPUT_MODE_KANA) {
        dropped |= kana_drop_first();
        ime(false);                 /* 確定してから IME をオフ */
        mode = INPUT_MODE_DIGIT;
    }
}

static void feed_one(tel_event_t ev, uint32_t now_ms);

/* 溜めた入力をコードとして扱わずに処理する。rescan なら 2 つ目以降は
 * 新しいコードの始まりになりうるものとして処理し直す */
static void flush_cmd(bool rescan, uint32_t now_ms)
{
    tel_event_t buf[CMD_MAX];
    uint8_t n = cmd_len;

    memcpy(buf, cmd, sizeof buf);
    cmd_len = 0;
    process_plain(buf[0]);
    for (uint8_t i = 1; i < n; i++) {
        if (rescan)
            feed_one(buf[i], now_ms);
        else
            process_plain(buf[i]);
    }
}

/* 直前の 1 文字を取り消す */
static void undo(void)
{
    static const keycode_t bs = { 0, HID_KEY_BACKSPACE };

    if (cmd_len > 0) {
        cmd_len--;
        cmd_time = last_time;       /* 残りがあれば、ここから待ち直す */
        return;
    }
    if (mode == INPUT_MODE_KANA) {
        if (kana_drop_first())
            return;
        kana_undo();
    }
    put(&bs, 1);
}

/* かなの 1 桁目だけを受けていれば、捨てて true。自分で取り消したので知らせない */
static bool cancel_partial(void)
{
    return mode == INPUT_MODE_KANA && kana_drop_first();
}

static void flash(uint8_t n, uint32_t now_ms)
{
    if (n == 2) {
        undo();
        return;
    }
    if (n != 1 && n != 3)
        return;
    if (cmd_len > 0)
        flush_cmd(false, now_ms);
    if (n == 1 && cancel_partial())
        return;
    if (mode == INPUT_MODE_KANA)
        dropped |= kana_drop_first();
    if (n == 1)
        process_plain('#');     /* Enter */
    else
        execute(mode == INPUT_MODE_KANA ? CODE_TO_DIGIT : 0);
}

static void feed_one(tel_event_t ev, uint32_t now_ms)
{
    if (EV_IS_FLASH(ev)) {
        flash((uint8_t)EV_FLASH_COUNT(ev), now_ms);
        return;
    }
    if (ev == EV_OFFHOOK) {
        input_reset();
        process_plain(ev);
        ime(false);                 /* 数字モードで始まる */
        return;
    }
    if (ev == EV_ONHOOK) {
        cmd_len = 0;                /* 途中のコードは捨てる */
        process_plain(ev);
        dropped = false;            /* 受話器を置いたら知らせない */
        return;
    }
    if (cmd_len == 0 && ev != '*') {
        process_plain(ev);
        return;
    }

    cmd[cmd_len++] = ev;
    cmd_time = now_ms;
    int m = match();
    if (m >= 0) {
        cmd_len = 0;
        execute(m);
    } else if (m == -2) {
        flush_cmd(true, now_ms);
    }
}

void input_reset(void)
{
    mode = INPUT_MODE_DIGIT;
    cmd_len = 0;
    after_hash = false;
    dropped = false;
    kana_reset();
}

uint8_t input_feed(tel_event_t ev, uint32_t now_ms, keycode_t out[INPUT_MAX_KEYS])
{
    out_buf = out;
    n_out = 0;
    uint32_t since = now_ms - last_time;
    last_time = now_ms;
    /* '#' のすぐ後の '#' は無視する。ドコモ式の "##" もテレメ式の "#" も Enter 1 回 */
    if (ev == '#' && after_hash && since <= INPUT_HASH_REPEAT_MS) {
        after_hash = false;
        return 0;
    }
    after_hash = (ev == '#');
    feed_one(ev, now_ms);
    return n_out;
}

uint8_t input_poll(uint32_t now_ms, bool dialing, keycode_t out[INPUT_MAX_KEYS])
{
    out_buf = out;
    n_out = 0;
    /* ダイヤルやフッキングの判定中は、どの時間切れも結果が出るまで待つ (先に処理すると、
     * 取り消しのつもりのフッキング 2 回が前の文字を消し、1 回が Enter になる) */
    if (dialing)
        return 0;
    if (cmd_len > 0 && now_ms - cmd_time >= INPUT_CMD_TIMEOUT_MS)
        flush_cmd(false, now_ms);
    /* 2 桁目が来ない。'*' の後を溜めている間は、そちらの時間切れを先に待つ */
    if (mode == INPUT_MODE_KANA && cmd_len == 0 && kana_pending()
        && now_ms - last_time >= INPUT_KANA_DIGIT_TIMEOUT_MS)
        dropped |= kana_drop_first();
    return n_out;
}

input_mode_t input_mode(void)
{
    return mode;
}

bool input_cmd_pending(void)
{
    return cmd_len > 0;
}

bool input_take_dropped(void)
{
    bool d = dropped;
    dropped = false;
    return d;
}
