/*
 * config.h - 検出パラメータ
 */
#ifndef CONFIG_H
#define CONFIG_H

/* ---- ダイヤルパルス (1ms 周期で判定) ----
 * 10pps: ブレーク約 67ms / メイク約 33ms
 * 20pps: ブレーク約 33ms / メイク約 17ms */
#define PULSE_DEBOUNCE_MS       5    /* 入力のチャタリング除去 */
#define PULSE_OFFHOOK_MS        100  /* ループ閉がこれだけ続いたらオフフック */
/* ブレークがこれ以上続いたらオンフック。NTT のフッキングを許容する回線の
 * 判定 (1.0〜2.2 秒) の中ほど */
#define PULSE_ONHOOK_MS         1500
#define PULSE_INTERDIGIT_MS     200  /* メイクがこれ以上続いたら 1 桁確定 */
/* 次のブレークを含む桁は捨てる (フックフラッシュ、受話器の跳ね) */
#define PULSE_GUARD_MS          300  /* オフフック確定からこの間に始まったブレーク */
#define PULSE_BREAK_MIN_MS      15   /* これより短いブレーク */
#define PULSE_BREAK_MAX_MS      100  /* これより長いブレーク (8pps でも約 80ms) */
/* ---- フッキング ----
 * PULSE_BREAK_MAX_MS を超え PULSE_FLASH_MAX_MS 以下のブレークはフッキング
 * (NTT はフッキング 0.1〜1.0 秒、端末は 0.3〜1.0 秒)。
 * PULSE_FLASH_MAX_MS を超え PULSE_ONHOOK_MS 未満のブレークは、どちらともつかないので捨てる */
#define PULSE_FLASH_MAX_MS      1000
#define PULSE_FLASH_CONFIRM_MS  700  /* メイクがこれだけ続いたらフッキングの回数を確定 */

/* ---- DTMF ----
 * DTMF_N サンプルの窓を DTMF_HOP サンプルずつずらして (半分ずつ重ねて) 判定する。
 * NTT の PB 信号 (送出 50ms 以上、ミニマムポーズ 30ms 以上) をどの位相でも区切れる:
 *   - 確定は 3 窓続けて検出したとき。32ms 以上をどの位相でも検出し、
 *     14ms 以下はどの位相でも捨てる (50ms の規格に余裕を持たせつつ、短い雑音は拾わない)
 *   - 30ms の休止には、全体が休止のホップ (12.9ms) が必ず 1 つ入る → そのホップで解除 */
#define DTMF_FS                 8000 /* サンプリング周波数 [Hz] */
#define DTMF_N                  205  /* Goertzel の窓の長さ (25.6ms) */
#define DTMF_HOP                103  /* 窓をずらす量 (12.9ms)。dtmf_feed() に渡すサンプル数 */
#define DTMF_MIN_RMS            20   /* 最小信号レベル [ADC LSB rms] */
/* 2 トーンが全エネルギーに占める割合の下限 [%]。
 * 実測: 正確な周波数で約 97%、±1.5% ずれで約 42%、±3.5% ずれで約 2%、音声的な信号で 4% 以下。 */
#define DTMF_PURITY_PCT         30
/* 二周波電力差。NTT は 5dB 以内、かつ低群 ≦ 高群。
 * アナログ部 (AC 結合、アンチエイリアスのローパス) の周波数特性の分だけ余裕を持たせる */
#define DTMF_TWIST_HIGH_RATIO   6    /* 高群/低群の電力比の上限 (約 7.8dB) */
#define DTMF_TWIST_LOW_RATIO    2    /* 低群/高群の電力比の上限 (約 3dB) */
#define DTMF_REL_PEAK_RATIO     4    /* 同じ群の 2 番目のトーンとの電力比 (6dB) */
#define DTMF_ON_BLOCKS          3    /* 連続して検出したら確定する窓の数 */
#define DTMF_OFF_BLOCKS         2    /* 連続して無検出なら解除する窓の数 */
/* 新しいホップのエネルギーが、確定中の数字を検出した窓 (ホップあたりに換算) の
 * 1/DTMF_PAUSE_RATIO 未満なら休止とみなして解除する (約 9dB) */
#define DTMF_PAUSE_RATIO        8

/* ---- 入力モード ---- */
/* '*' の後、モードを切り替えるコード (*2*2 / *8 など) の続きを待つ時間。
 * 過ぎたら溜めた入力をそのまま処理する ('*' 自体は何も送らない) */
#define INPUT_CMD_TIMEOUT_MS    1000
/* '#' の後、これ以内に来た '#' は "##" の 2 つ目とみなして無視する。過ぎていれば Enter を送る */
#define INPUT_HASH_REPEAT_MS    500
/* かなモードで 1 桁目の後、2 桁目をこれだけ待つ。過ぎたら 1 桁目を捨てて短い話中音を
 * 鳴らす (NTT のけた間タイミング 4〜6 秒の中ほど) */
#define INPUT_KANA_DIGIT_TIMEOUT_MS 5000

/* ---- トーン出力 ---- */
#define TONE_FREQ_HZ            400  /* JP の発信音・話中音の周波数 (US の周波数は tone.c) */
/* PWM の振幅 (100 = 0〜VDD フル振幅)。US の 2 周波は合計の電力が同じになるよう、
 * 1 周波数あたりを 1/√2 にする。外付けの LPF (利得 1) → 470Ω + 110Ω → 10µF で
 * 電話機 (600Ω) に入れると 0.508 倍になり、12% で約 71mVrms = −20.7dBm
 * (NTT の発信音 −22〜−19dBm の中ほど。11〜14% が範囲内。2 周波が飽和しないのは 70% まで) */
#define TONE_LEVEL_PCT          12
#define DIAL_TIMEOUT_MS         30000 /* 発信音のまま入力が無ければ話中音に切り替え */
/* 知らせの音 (短い話中音、モードを切り替えた音) を鳴らす前の無音。発信音などが鳴っていても、
 * つながって聞こえないようにする */
#define TONE_LEAD_MS            300
#define TONE_SHORT_BUSY_BURSTS  2    /* 短い話中音 (入力を捨てた知らせ) の ON の回数 */
#define TONE_US_REORDER_BURSTS  4    /* US で短い話中音の代わりに鳴らすリオーダー音の ON の回数 */
/* モードを切り替えた知らせ。短い話中音 (0.5 秒を 2 回) と聞き分けられる長さにする */
#define TONE_MODE_KANA_BURSTS   3    /* かなモードへ: 短い断続の ON の回数 */
#define TONE_MODE_DIGIT_MS      1000 /* 数字モードへ: 連続音の長さ */
/* 入力を受けた後や知らせの音の後、発信音に戻すまでの無音。音の区切りが聞き分けられる長さにする */
#define TONE_RESUME_MS          300

/* ---- キーボード出力 ---- */
#define KBD_QUEUE_SIZE          32
/* IME を切り替えた (LANG1 / LANG2) 後、次のキーまで空ける時間 (KEY_WAIT)。
 * Mac は入力ソースの切り替えに時間がかかることがある */
#define KBD_WAIT_MS             100

#endif /* CONFIG_H */
