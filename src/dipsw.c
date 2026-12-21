/*
 * dipsw.c - DIP スイッチの読み取り
 */
#include "debug.h"
#include "board.h"
#include "dipsw.h"

#define DIPSW_MASK  ((1u << DIPSW_COUNT) - 1)

void dipsw_init(void)
{
    GPIO_InitTypeDef gpio = { 0 };

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
    gpio.GPIO_Pin  = (uint16_t)(DIPSW_MASK << DIPSW_FIRST_BIT);
    gpio.GPIO_Mode = DIPSW_GPIO_MODE;
    GPIO_Init(DIPSW_GPIO_PORT, &gpio);
    Delay_Us(10);   /* プルアップで入力が上がりきるのを待つ */
}

uint8_t dipsw_read(void)
{
    uint8_t v = (uint8_t)((GPIO_ReadInputData(DIPSW_GPIO_PORT) >> DIPSW_FIRST_BIT) & DIPSW_MASK);

    return DIPSW_ON_LEVEL ? v : (uint8_t)(~v & DIPSW_MASK);
}
