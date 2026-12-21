/*
 * kana.c - 2タッチ入力 (ポケベル打ち) → ローマ字のキー入力
 *
 * コードは「1 桁目 = 行、2 桁目 = 段」。2 桁目が 1〜5 ならかな (両方式で共通)、
 * 6〜0 なら英数記号 (STD と旧ドコモで異なる)。
 * 「小」(STD 89、旧ドコモ 88。本装置の拡張) は濁点と同じく後置で、直前のかなを小さい文字にする。
 * 「変換」(STD 80、旧ドコモ 98。本装置の拡張) は Space。
 * IME の自動切り替えは kana.h。
 */
#include <stddef.h>
#include "kana.h"

#define NONE            0xFF

/* 英数記号のうち ASCII で表せないもの */
#define SYM_YEN         0x80
#define SYM_UP          0x82
#define SYM_DOWN        0x83
#define SYM_CLOCK       0x84
#define SYM_PHONE       0x85
#define SYM_CUP         0x86
#define SYM_SMALL       0x87    /* 本装置の拡張: 直前のかなを小さい文字にする */
#define SYM_CONVERT     0x88    /* 本装置の拡張: 変換 (Space) */
#define SYM_UNDEF       0x00

/* かな (2 桁目 1〜5)。訓令式で、先頭の 1 文字が子音 (濁音はそこを置き換える)。
 * 添字は 1 桁目の値 (0 = ワ行)。NULL は記号か濁点・半濁点 */
static const char *const kana_romaji[10][5] = {
    [0] = { "wa", "wo", "nn", NULL, NULL },
    [1] = { "a",  "i",  "u",  "e",  "o"  },
    [2] = { "ka", "ki", "ku", "ke", "ko" },
    [3] = { "sa", "si", "su", "se", "so" },
    [4] = { "ta", "ti", "tu", "te", "to" },
    [5] = { "na", "ni", "nu", "ne", "no" },
    [6] = { "ha", "hi", "hu", "he", "ho" },
    [7] = { "ma", "mi", "mu", "me", "mo" },
    [8] = { "ya", NULL, "yu", NULL, "yo" },
    [9] = { "ra", "ri", "ru", "re", "ro" },
};

/* 濁音・半濁音の子音 (1 桁目で決まる。0 は付かない) */
static const char voiced_cons[10]     = { [2] = 'g', [3] = 'z', [4] = 'd', [6] = 'b' };
static const char semivoiced_cons[10] = { [6] = 'p' };

/* 英数記号 (2 桁目 6, 7, 8, 9, 0)。添字は 1 桁目の値 */
static const uint8_t sym_std[10][5] = {
    [1] = { 'A', 'B', 'C', 'D', 'E' },
    [2] = { 'F', 'G', 'H', 'I', 'J' },
    [3] = { 'K', 'L', 'M', 'N', 'O' },
    [4] = { 'P', 'Q', 'R', 'S', 'T' },
    [5] = { 'U', 'V', 'W', 'X', 'Y' },
    [6] = { 'Z', '?', '!', '-', '/' },
    [7] = { SYM_YEN, '&', SYM_CLOCK, SYM_PHONE, SYM_CUP },
    [8] = { '*', '#', ' ', SYM_SMALL, SYM_CONVERT },   /* 89、80 は元は未定義 */
    [9] = { '1', '2', '3', '4', '5' },
    [0] = { '6', '7', '8', '9', '0' },
};

static const uint8_t sym_docomo[10][5] = {
    [1] = { 'A', 'B', 'C', 'D', '1' },
    [2] = { 'E', 'F', 'G', 'H', '2' },
    [3] = { 'I', 'J', 'K', 'L', '3' },
    [4] = { 'M', 'N', 'O', 'P', '4' },
    [5] = { 'Q', 'R', 'S', 'T', '5' },
    [6] = { 'U', 'V', 'W', 'X', '6' },
    [7] = { 'Y', 'Z', '?', '!', '7' },
    [8] = { '#', '*', SYM_SMALL, SYM_YEN, '8' },       /* 88 は元は ♥ */
    [9] = { SYM_DOWN, SYM_UP, SYM_CONVERT, SYM_PHONE, '9' },   /* 98 は元は時計 */
    [0] = { '/', '-', '&', ' ', '0' },
};

static bool    use_docomo;
static bool    use_us;
static uint8_t first = NONE;        /* 1 桁目 (NONE = まだ) */
static uint8_t base_row = NONE;     /* 直前に送った、濁点か「小」の付きうるかなの行 (NONE で無し) */
static uint8_t base_col;
static bool    dropped;             /* 入力を捨てた (kana_take_dropped() で戻す) */
static bool    use_ime;
/* IME に残っている未確定の文字の数。COMPOSING_UNKNOWN は数が分からない (変換した後、
 * IME を切り替えずに数字モードで打った後) ので、Enter で確定するまで残っているとみなす */
#define COMPOSING_UNKNOWN 0xFF
static uint8_t composing;

static uint8_t n_out;
static keycode_t *out_buf;

static void put(uint8_t modifier, uint8_t usage)
{
    if (usage != 0 && n_out < KANA_MAX_KEYS) {
        out_buf[n_out].modifier = modifier;
        out_buf[n_out].usage = usage;
        n_out++;
        if (usage == HID_KEY_ENTER)
            composing = 0;          /* 確定 */
    }
}

/* 未確定の文字が 1 つ増えた */
static void add_composing(void)
{
    if (composing < COMPOSING_UNKNOWN - 1)
        composing++;
}

/* IME を on / off にする。off の前には確定する */
static void put_ime(bool on)
{
    if (!use_ime)
        return;
    if (!on && composing)
        put(0, HID_KEY_ENTER);
    put(0, on ? HID_KEY_LANG1 : HID_KEY_LANG2);
    put(0, KEY_WAIT);
}

/* 英大文字。IME を自動で切り替えるなら、IME をオフにして送る */
static void put_upper(uint8_t c)
{
    put_ime(false);
    put(MOD_LSHIFT, (uint8_t)(HID_KEY_A + (c - 'A')));
    if (use_ime) {
        composing = 0;              /* 確定してから IME オフで打ったので、未確定の文字は無い */
        put_ime(true);
    }
}

static void put_letters(const char *s)
{
    for (; *s; s++)
        put(0, (uint8_t)(HID_KEY_A + (*s - 'a')));
}

/* 配列によって位置が変わる記号 */
static void put_symbol(uint8_t c)
{
    switch (c) {
    case '&': put(MOD_LSHIFT, use_us ? HID_KEY_1 + 6 : HID_KEY_1 + 5); break;
    case '(': put(MOD_LSHIFT, use_us ? HID_KEY_1 + 8 : HID_KEY_1 + 7); break;
    case ')': put(MOD_LSHIFT, use_us ? HID_KEY_0 : HID_KEY_1 + 8);     break;
    case '*': put(MOD_LSHIFT, use_us ? HID_KEY_1 + 7 : HID_KEY_COLON); break;
    /* US 配列に ¥ のキーは無いので、代わりに \ を送る */
    case SYM_YEN: put(0, use_us ? HID_KEY_BACKSLASH : HID_KEY_INTL3);  break;
    }
}

static void put_char(uint8_t c)
{
    if (c >= 'a' && c <= 'z')
        put(0, (uint8_t)(HID_KEY_A + (c - 'a')));
    else if (c >= 'A' && c <= 'Z')
        put_upper(c);
    else if (c >= '1' && c <= '9')
        put(0, (uint8_t)(HID_KEY_1 + (c - '1')));
    else if (c == '0')
        put(0, HID_KEY_0);
    else if (c == ' ')
        put(0, HID_KEY_SPACE);
    else if (c == '-')
        put(0, HID_KEY_MINUS);      /* IME では長音「ー」になる */
    else if (c == '/')
        put(0, HID_KEY_SLASH);
    else if (c == '?')
        put(MOD_LSHIFT, HID_KEY_SLASH);
    else if (c == '!')
        put(MOD_LSHIFT, HID_KEY_1);
    else if (c == '#')
        put(MOD_LSHIFT, HID_KEY_1 + 2);
    else if (c == SYM_UP)
        put_letters("zk");          /* Google 日本語入力 / Mozc の z 系列 */
    else if (c == SYM_DOWN)
        put_letters("zj");
    else
        put_symbol(c);              /* ハート、時計などは送らない */
}

static bool can_voice(uint8_t row, uint8_t col)
{
    return voiced_cons[row] != 0 || (row == 1 && col == 2);   /* ウ → ヴ */
}

/* 濁点 (semi = false) / 半濁点 (semi = true)。直前に送ったかなを消して打ち直す。
 * 付かない組み合わせなら捨てる */
static void apply_mark(uint8_t row, uint8_t col, bool semi)
{
    if (row == NONE) {
        dropped = true;
        return;
    }

    char s[3] = { semi ? semivoiced_cons[row] : voiced_cons[row], kana_romaji[row][col][1], '\0' };
    if (!semi && row == 1 && col == 2) {
        s[0] = 'v';                 /* ヴ */
        s[1] = 'u';
    }
    if (s[0] == '\0') {
        dropped = true;
        return;
    }
    put(0, HID_KEY_BACKSPACE);
    put_letters(s);
}

/* 小さい文字にできるかな: ァ行、ャュョ、ッ、ヮ、ヵ、ヶ */
static bool can_small(uint8_t row, uint8_t col)
{
    return row == 1 || (row == 8 && col % 2 == 0) || (row == 4 && col == 2)
        || (row == 0 && col == 0) || (row == 2 && (col == 0 || col == 3));
}

/* 「小」。直前に送ったかなを消して、小さい文字 (x + ローマ字) で打ち直す。
 * IME は ki + xya を「きゃ」にする。小さくできなければ捨てる */
static void apply_small(uint8_t row, uint8_t col)
{
    if (row == NONE || !can_small(row, col)) {
        dropped = true;
        return;
    }
    put(0, HID_KEY_BACKSPACE);
    put_letters("x");
    put_letters(kana_romaji[row][col]);
}

static void handle_code(uint8_t row, uint8_t col_digit)
{
    uint8_t prev_row = base_row;

    base_row = NONE;        /* 濁点と「小」は、かなの直後のコードだけで付く */
    if (col_digit >= 1 && col_digit <= 5) {
        uint8_t col = (uint8_t)(col_digit - 1);
        const char *r = kana_romaji[row][col];

        if (row == 0 && (col_digit == 4 || col_digit == 5)) {
            apply_mark(prev_row, base_col, col_digit == 5);
        } else if (r != NULL) {
            put_letters(r);
            add_composing();
            if (can_voice(row, col) || can_small(row, col)) {
                base_row = row;
                base_col = col;
            }
        } else {
            put_symbol(col_digit == 2 ? '(' : ')');     /* 82, 84 */
            add_composing();
        }
    } else {
        uint8_t idx = col_digit == 0 ? 4 : (uint8_t)(col_digit - 6);
        uint8_t c = use_docomo ? sym_docomo[row][idx] : sym_std[row][idx];
        if (c == SYM_SMALL) {
            apply_small(prev_row, base_col);
            return;
        }
        if (c == SYM_CONVERT) {
            put(0, HID_KEY_SPACE);  /* 確定はしない */
            /* 変換した後の BackSpace は、変換を戻すだけで文字を消さないことがある */
            if (composing)
                composing = COMPOSING_UNKNOWN;
            return;
        }
        if (c == ' ' && composing)
            put(0, HID_KEY_ENTER);  /* スペースのコードは確定してから送る */
        uint8_t before = n_out;
        put_char(c);
        if (n_out == before)
            dropped = true;     /* 送れない記号 */
        else if (c != ' ' && !(c >= 'A' && c <= 'Z'))
            add_composing();    /* 空白は未確定の文字が無いときに送るので、そのまま入る */
    }
}

void kana_config(bool docomo, bool us, bool ime)
{
    use_docomo = docomo;
    use_us = us;
    use_ime = ime;
}

bool kana_pending(void)
{
    return first != NONE;
}

void kana_reset(void)
{
    first = NONE;
    base_row = NONE;
    dropped = false;
    /* IME を切り替えないなら、数字モードで打った数字が未確定で残っているかもしれない */
    composing = use_ime ? 0 : COMPOSING_UNKNOWN;
}

bool kana_drop_first(void)
{
    bool had = first != NONE;
    first = NONE;
    return had;
}

void kana_undo(void)
{
    base_row = NONE;
    if (composing > 0 && composing != COMPOSING_UNKNOWN)
        composing--;
}

bool kana_take_dropped(void)
{
    bool d = dropped;
    dropped = false;
    return d;
}

uint8_t kana_ime(bool on, keycode_t out[KANA_MAX_KEYS])
{
    out_buf = out;
    n_out = 0;
    put_ime(on);
    return n_out;
}

uint8_t kana_feed(tel_event_t ev, keycode_t out[KANA_MAX_KEYS])
{
    out_buf = out;
    n_out = 0;

    if (ev >= '0' && ev <= '9') {
        uint8_t d = (uint8_t)(ev - '0');
        if (first == NONE) {
            first = d;
        } else {
            handle_code(first, d);
            first = NONE;
        }
    } else if (ev == '#') {
        dropped |= first != NONE;
        first = NONE;
        base_row = NONE;
        put(0, HID_KEY_ENTER);
    } else if (ev == '*') {
        /* 切り替えコードにならなかった '*'。何も送らないので、直前のかなにはまだ濁点が付く */
        first = NONE;
        dropped = true;
    } else if (ev == EV_ONHOOK) {
        first = NONE;
        base_row = NONE;
    } else if (ev == EV_OFFHOOK) {
        kana_reset();
    }
    /* 'A'-'D' は使わない */

    return n_out;
}
