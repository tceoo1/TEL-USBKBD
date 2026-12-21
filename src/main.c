/*
 * main.c - 電話機の DTMF / ダイヤルパルス → USB HID キーボード
 *
 * 割り込み:
 *   DMA1_CH1  DTMF サンプルの 1 ブロック (12.9ms) 完了通知
 *   DMA1_CH2  トーン出力の半分転送 / 転送完了 (1ms ごと): 読み終えた半分の波形を埋める (tone.c)
 *   TIM4      1ms ごとのループ電流サンプリングとパルス判定
 *   USB_LP    USB デバイス (USBD)
 * 割り込みの優先度はすべて同じ (ネストさせない) まま使うこと。
 * ハンドラは GCC 標準の interrupt 属性で書いているため。
 */
#include <stdio.h>
#include "debug.h"
#include "board.h"
#include "config.h"
#include "dipsw.h"
#include "dtmf.h"
#include "dtmf_adc.h"
#include "input.h"
#include "kana.h"
#include "loop_input.h"
#include "tone.h"
#include "tone_seq.h"
#include "usb_kbd.h"

/* ---- キー送信キュー (メインループ内だけで使う) ---- */

static keycode_t kbd_queue[KBD_QUEUE_SIZE];
static uint8_t   kbd_head, kbd_tail;

static void kbd_enqueue(keycode_t k)
{
    uint8_t next = (uint8_t)((kbd_head + 1) % KBD_QUEUE_SIZE);
    if (next == kbd_tail)
        return;     /* 満杯なら捨てる */
    kbd_queue[kbd_head] = k;
    kbd_head = next;
}

/* 1 キーずつ「押す → 離す」のレポートを順に送る。KEY_WAIT は送らずに KBD_WAIT_MS 待つ */
static void kbd_task(void)
{
    static bool     pressed;
    static bool     waiting;
    static uint32_t wait_until;
    uint8_t report[8] = { 0 };

    /* 未接続とサスペンド中 (PC のスリープ) は送れないので、溜めずに捨てる。
     * 溜めておくと、復帰したときに前に打ったものがまとめて入力されてしまう */
    if (!usb_kbd_configured() || usb_kbd_suspended()) {
        if (kbd_tail != kbd_head)
            printf("kbd: %u keys dropped (usb %s)\r\n",
                   (unsigned)((kbd_head - kbd_tail + KBD_QUEUE_SIZE) % KBD_QUEUE_SIZE),
                   usb_kbd_configured() ? "suspended" : "not configured");
        pressed = false;
        waiting = false;
        kbd_tail = kbd_head;
        return;
    }

    if (pressed) {
        if (usb_kbd_send(report))
            pressed = false;
    } else if (kbd_tail != kbd_head && kbd_queue[kbd_tail].usage == KEY_WAIT) {
        uint32_t now = millis();
        if (!waiting) {
            waiting = true;
            wait_until = now + KBD_WAIT_MS;
        } else if ((int32_t)(now - wait_until) >= 0) {
            waiting = false;
            kbd_tail = (uint8_t)((kbd_tail + 1) % KBD_QUEUE_SIZE);
        }
    } else if (kbd_tail != kbd_head) {
        report[0] = kbd_queue[kbd_tail].modifier;
        report[2] = kbd_queue[kbd_tail].usage;
        if (usb_kbd_send(report)) {
            kbd_tail = (uint8_t)((kbd_tail + 1) % KBD_QUEUE_SIZE);
            pressed = true;
        }
    }
}

/* DIP スイッチの状態 (dipsw_read() の値)。dip_update() で更新する */
static uint8_t dip;

/* ---- LED ---- */

static uint32_t led_flash_until;
static bool     led_flashing;       /* led_flash_until まで青を反転する */

static void led_init(void)
{
    uint16_t pins = 0;
#if LED_LINE_ENABLE
    pins |= LED_LINE_GPIO_PIN;
#endif
#if LED_MODE_ENABLE
    pins |= LED_MODE_GPIO_PIN;
#endif
    if (pins == 0)
        return;

    GPIO_InitTypeDef gpio = { 0 };
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
    /* 消灯から始める */
    GPIO_WriteBit(LED_GPIO_PORT, pins, LED_ON_LEVEL ? Bit_RESET : Bit_SET);
    gpio.GPIO_Pin   = pins;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_2MHz;
    GPIO_Init(LED_GPIO_PORT, &gpio);
}

static inline void led_write(uint16_t pin, bool on)
{
    GPIO_WriteBit(LED_GPIO_PORT, pin, on == (LED_ON_LEVEL != 0) ? Bit_SET : Bit_RESET);
}

/* 青 (USB・受話器): USB 未接続・サスペンド中: 点滅 / オフフック: 点灯 / イベント受信時: 一瞬反転
 * オレンジ (入力モード): 数字モード: 消灯 / かなモード: 点灯 /
 *   かなモードで、2 桁目待ち・かなモードに入った・入力を捨てた音のあいだ: 音と同時に点滅 */
static void led_task(void)
{
    uint32_t now = millis();
    (void)now;

#if LED_LINE_ENABLE
    bool line;
    if (!usb_kbd_configured() || usb_kbd_suspended())
        line = (now / 500) & 1;
    else
        line = loop_input_offhook();
    /* 期限を過ぎたら落とす (比べ続けると、約 24.8 日後に差の符号が戻って反転してしまう) */
    if (led_flashing && (int32_t)(led_flash_until - now) <= 0)
        led_flashing = false;
    if (led_flashing)
        line = !line;
    led_write(LED_LINE_GPIO_PIN, line);
#endif

#if LED_MODE_ENABLE
    /* 数字モードでは、知らせの音が鳴っていても消しておく (かなモードと見間違えないように) */
    bool mode = input_mode() == INPUT_MODE_KANA && loop_input_offhook();
    tone_t tone = tone_current();
    if (tone == TONE_SECOND_DIAL || tone == TONE_BUSY_SHORT || tone == TONE_MODE_KANA)
        mode = mode && tone_sounding();
    led_write(LED_MODE_GPIO_PIN, mode);
#endif
}

/* ---- DIP スイッチ ----
 * 起動時とオフフック (受話器を上げたとき) に読む。オンフック中に切り替えた設定は、
 * 次に受話器を上げたときから効く。オフフック中 (入力の途中) は変えない。 */

static void dip_update(void)
{
    uint8_t v = dipsw_read();

    if (v != dip) {
        printf("dipsw: SW1-4 = %c%c%c%c\r\n",
               (v & DIPSW_TONE_US) ? '1' : '0', (v & DIPSW_DOCOMO) ? '1' : '0',
               (v & DIPSW_US)      ? '1' : '0', (v & DIPSW_IME)    ? '1' : '0');
        kana_config((v & DIPSW_DOCOMO) != 0, (v & DIPSW_US) != 0, (v & DIPSW_IME) != 0);
        kana_reset();
        tone_set_us((v & DIPSW_TONE_US) != 0);
        dtmf_set_tones((v & DIPSW_TONE_US) != 0);
    }
    dip = v;
}

/* ---- イベント処理 ---- */

static void handle_event(tel_event_t ev, const char *source)
{
    if (ev == EV_OFFHOOK)
        printf("[%s] off-hook\r\n", source);
    else if (ev == EV_ONHOOK)
        printf("[%s] on-hook\r\n", source);
    else if (EV_IS_FLASH(ev))
        printf("[%s] flash x%d\r\n", source, EV_FLASH_COUNT(ev));
    else
        printf("[%s] '%c'\r\n", source, ev);

    /* 受話器を上げたら、この通話で使う設定を読む (かなの途中状態とモードは、
     * この後の input_feed() が捨てて数字モードに戻す) */
    if (ev == EV_OFFHOOK)
        dip_update();

    input_mode_t before = input_mode();
    keycode_t keys[INPUT_MAX_KEYS];
    uint8_t n = input_feed(ev, millis(), keys);
    for (uint8_t i = 0; i < n; i++)
        kbd_enqueue(keys[i]);

    bool changed = input_mode() != before;
    bool kana = input_mode() == INPUT_MODE_KANA;
    if (changed && ev != EV_OFFHOOK)
        printf("input: %s mode\r\n", kana ? "kana" : "digit");
    tone_seq_event(ev, changed, kana, millis());
    led_flash_until = millis() + 50;
    led_flashing = true;
}

int main(void)
{
    /* ADCCLK を 14MHz 以下にするため PCLK2 = 72MHz にする */
    RCC_PCLK2Config(RCC_HCLK_Div2);

    Delay_Init();
    USART_Printf_Init(115200);
    printf("\r\ntel-usb: SystemClk=%lu\r\n", (unsigned long)SystemCoreClock);

    led_init();
    dipsw_init();
    dip = (uint8_t)~0;  /* 起動時は必ず表示する */
    dip_update();
    dtmf_init();
    dtmf_adc_init();
    loop_input_init();
    tone_init();
    usb_kbd_init();

    uint32_t last_overruns = 0;
    bool     last_suspended = false;

    for (;;) {
        const uint16_t *block = dtmf_adc_get_block();
        if (block) {
            tel_event_t ev = dtmf_feed(block);
            /* オンフック中は電話機に電流が流れず PB 信号を出せないので、雑音として捨てる */
            if (ev != EV_NONE && loop_input_offhook())
                handle_event(ev, "dtmf");
        }

        tel_event_t ev;
        while ((ev = loop_input_get_event()) != EV_NONE)
            handle_event(ev, "loop");

        uint32_t ov = dtmf_adc_overruns();
        if (ov != last_overruns) {
            printf("warning: dtmf block overrun (%lu)\r\n", (unsigned long)ov);
            last_overruns = ov;
        }

        keycode_t keys[INPUT_MAX_KEYS];
        uint8_t n = input_poll(millis(), loop_input_dialing(), keys);
        for (uint8_t i = 0; i < n; i++)
            kbd_enqueue(keys[i]);
        if (input_take_dropped()) {
            printf("input: dropped\r\n");
            tone_seq_dropped();
        }

        bool susp = usb_kbd_suspended();
        if (susp != last_suspended) {
            printf("usb: %s\r\n", susp ? "suspend" : "resume");
            last_suspended = susp;
        }
        kbd_task();
        tone_seq_task(millis(), loop_input_offhook(), loop_input_dialing(),
                      input_mode() == INPUT_MODE_KANA && kana_pending());
        led_task();
    }
}
