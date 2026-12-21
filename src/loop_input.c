/*
 * loop_input.c - ループ電流検出入力の 1ms サンプリング (TIM4)
 */
#include "debug.h"
#include "board.h"
#include "loop_input.h"
#include "pulse.h"

#define TIM4_CLK_HZ 144000000
#define FIFO_SIZE   16      /* 2 のべき乗 */

/* 割り込み (書き手) とメインループ (読み手) の 1 対 1 なのでロック不要 */
static volatile tel_event_t fifo[FIFO_SIZE];
static volatile uint8_t     head;
static volatile uint8_t     tail;
static volatile uint32_t    ms_count;
static volatile bool        offhook;
static volatile bool        dialing;

void TIM4_IRQHandler(void) __attribute__((interrupt));

void loop_input_init(void)
{
    GPIO_InitTypeDef gpio = { 0 };
    TIM_TimeBaseInitTypeDef tim = { 0 };

    pulse_init();

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
    gpio.GPIO_Pin  = LOOP_GPIO_PIN;
    gpio.GPIO_Mode = LOOP_GPIO_MODE;
    GPIO_Init(LOOP_GPIO_PORT, &gpio);

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM4, ENABLE);
    tim.TIM_Prescaler     = TIM4_CLK_HZ / 1000000 - 1;  /* 1MHz */
    tim.TIM_Period        = 1000 - 1;                   /* 1ms */
    tim.TIM_ClockDivision = TIM_CKD_DIV1;
    tim.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM4, &tim);
    TIM_ITConfig(TIM4, TIM_IT_Update, ENABLE);
    NVIC_EnableIRQ(TIM4_IRQn);
    TIM_Cmd(TIM4, ENABLE);
}

tel_event_t loop_input_get_event(void)
{
    if (tail == head)
        return EV_NONE;
    tel_event_t ev = fifo[tail];
    tail = (tail + 1) & (FIFO_SIZE - 1);
    return ev;
}

bool loop_input_offhook(void)
{
    return offhook;
}

bool loop_input_dialing(void)
{
    /* 割り込みは結果を FIFO に積んでから dialing を下ろすので、この順に見れば隙間が無い */
    return dialing || tail != head;
}

uint32_t millis(void)
{
    return ms_count;
}

void TIM4_IRQHandler(void)
{
    TIM_ClearITPendingBit(TIM4, TIM_IT_Update);
    ms_count++;

    bool closed = GPIO_ReadInputDataBit(LOOP_GPIO_PORT, LOOP_GPIO_PIN) == LOOP_CLOSED_LEVEL;
    tel_event_t ev = pulse_step(closed);
    offhook = pulse_offhook();

    if (ev != EV_NONE) {
        uint8_t next = (head + 1) & (FIFO_SIZE - 1);
        if (next != tail) {     /* 満杯なら捨てる */
            fifo[head] = ev;
            head = next;
        }
    }
    dialing = pulse_dialing();
}
