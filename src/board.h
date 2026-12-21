/*
 * board.h - ピン割り当て (CH32V203K8T6 / LQFP32)
 *
 *   PA0   ADC_IN0   DTMF 音声入力 (VDD/2 バイアス、AC 結合)
 *   PA1   GPIO in   ループ電流検出 ... ダイヤルパルス/フック
 *   PA2   TIM2_CH3  トーン出力 (64kHz PWM、RC ローパス後に給電回路へ)
 *   PA4-7 GPIO in   DIP スイッチ SW1-SW4
 *   PA9   USART1_TX デバッグ出力 / シリアル BOOT
 *   PA10  USART1_RX シリアル BOOT
 *   PA11  USB DM
 *   PA12  USB DP
 *   PA13  SWDIO     WCH-Link
 *   PA14  SWCLK     WCH-Link
 *   PB0   GPIO out  入力モード LED (オレンジ)
 *   PB1   GPIO out  USB・受話器の LED (青)
 */
#ifndef BOARD_H
#define BOARD_H

/* DTMF 入力 (ADC1) */
#define DTMF_GPIO_PORT      GPIOA
#define DTMF_GPIO_PIN       GPIO_Pin_0
#define DTMF_ADC_CHANNEL    ADC_Channel_0

/* ループ電流検出入力 */
#define LOOP_GPIO_PORT      GPIOA
#define LOOP_GPIO_PIN       GPIO_Pin_1
/* 入力のプル。外部回路がループ開のとき PA1 を GND に引くので、プルアップのままにする */
#define LOOP_GPIO_MODE      GPIO_Mode_IPU
/* ループ閉 (オフフック/メイク) のときの入力レベル */
#define LOOP_CLOSED_LEVEL   1

/* DIP スイッチ。SW1 = PA4 ... SW4 = PA7 (連続したピンであること) */
#define DIPSW_GPIO_PORT     GPIOA
#define DIPSW_FIRST_BIT     4
#define DIPSW_COUNT         4
#define DIPSW_GPIO_MODE     GPIO_Mode_IPU
/* ON のときの入力レベル (スイッチで GND に落とす) */
#define DIPSW_ON_LEVEL      0

/* トーン出力 (TIM2_CH3 の PWM) */
#define TONE_GPIO_PORT      GPIOA
#define TONE_GPIO_PIN       GPIO_Pin_2

/* 状態表示 LED。どちらも GPIOB にあること (*_ENABLE を 0 にすると無効) */
#define LED_GPIO_PORT       GPIOB
#define LED_ON_LEVEL        0
/* 青: USB・受話器の状態 */
#define LED_LINE_ENABLE     1
#define LED_LINE_GPIO_PIN   GPIO_Pin_1
/* オレンジ: 入力モード */
#define LED_MODE_ENABLE     1
#define LED_MODE_GPIO_PIN   GPIO_Pin_0

#endif /* BOARD_H */
