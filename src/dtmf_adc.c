/*
 * dtmf_adc.c - DTMF 入力のサンプリング (TIM3 → ADC1 → DMA1_CH1)
 *
 * クロック: HCLK 144MHz, PCLK1 72MHz (TIM3 は x2 で 144MHz), PCLK2 72MHz,
 *           ADCCLK = PCLK2/6 = 12MHz (上限 14MHz)
 */
#include <stddef.h>
#include "debug.h"
#include "board.h"
#include "config.h"
#include "dtmf_adc.h"

#define TIM3_CLK_HZ 144000000

static uint16_t buf[2 * DTMF_HOP];
static const uint16_t *volatile ready;
static volatile uint32_t overruns;

void DMA1_Channel1_IRQHandler(void) __attribute__((interrupt));

void dtmf_adc_init(void)
{
    GPIO_InitTypeDef gpio = { 0 };
    ADC_InitTypeDef adc = { 0 };
    DMA_InitTypeDef dma = { 0 };
    TIM_TimeBaseInitTypeDef tim = { 0 };

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_ADC1, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);
    RCC_ADCCLKConfig(RCC_PCLK2_Div6);

    gpio.GPIO_Pin  = DTMF_GPIO_PIN;
    gpio.GPIO_Mode = GPIO_Mode_AIN;
    GPIO_Init(DTMF_GPIO_PORT, &gpio);

    /* DMA: ADC1->RDATAR → buf (循環、半分/全部で割り込み) */
    DMA_DeInit(DMA1_Channel1);
    dma.DMA_PeripheralBaseAddr = (uint32_t)&ADC1->RDATAR;
    dma.DMA_MemoryBaseAddr     = (uint32_t)buf;
    dma.DMA_DIR                = DMA_DIR_PeripheralSRC;
    dma.DMA_BufferSize         = 2 * DTMF_HOP;
    dma.DMA_PeripheralInc      = DMA_PeripheralInc_Disable;
    dma.DMA_MemoryInc          = DMA_MemoryInc_Enable;
    dma.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord;
    dma.DMA_MemoryDataSize     = DMA_MemoryDataSize_HalfWord;
    dma.DMA_Mode               = DMA_Mode_Circular;
    dma.DMA_Priority           = DMA_Priority_High;
    dma.DMA_M2M                = DMA_M2M_Disable;
    DMA_Init(DMA1_Channel1, &dma);
    DMA_ITConfig(DMA1_Channel1, DMA_IT_HT | DMA_IT_TC, ENABLE);
    NVIC_EnableIRQ(DMA1_Channel1_IRQn);
    DMA_Cmd(DMA1_Channel1, ENABLE);

    /* ADC1: 1 チャネル、TIM3 TRGO でトリガ */
    ADC_DeInit(ADC1);
    adc.ADC_Mode               = ADC_Mode_Independent;
    adc.ADC_ScanConvMode       = DISABLE;
    adc.ADC_ContinuousConvMode = DISABLE;
    adc.ADC_ExternalTrigConv   = ADC_ExternalTrigConv_T3_TRGO;
    adc.ADC_DataAlign          = ADC_DataAlign_Right;
    adc.ADC_NbrOfChannel       = 1;
    ADC_Init(ADC1, &adc);
    ADC_RegularChannelConfig(ADC1, DTMF_ADC_CHANNEL, 1, ADC_SampleTime_239Cycles5);
    ADC_DMACmd(ADC1, ENABLE);
    ADC_Cmd(ADC1, ENABLE);

    ADC_ResetCalibration(ADC1);
    while (ADC_GetResetCalibrationStatus(ADC1))
        ;
    ADC_StartCalibration(ADC1);
    while (ADC_GetCalibrationStatus(ADC1))
        ;
    ADC_ExternalTrigConvCmd(ADC1, ENABLE);

    /* TIM3: 8kHz で TRGO */
    tim.TIM_Prescaler     = 0;
    tim.TIM_Period        = TIM3_CLK_HZ / DTMF_FS - 1;
    tim.TIM_ClockDivision = TIM_CKD_DIV1;
    tim.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM3, &tim);
    TIM_SelectOutputTrigger(TIM3, TIM_TRGOSource_Update);
    TIM_Cmd(TIM3, ENABLE);
}

const uint16_t *dtmf_adc_get_block(void)
{
    const uint16_t *p;

    NVIC_DisableIRQ(DMA1_Channel1_IRQn);
    p = ready;
    ready = NULL;
    NVIC_EnableIRQ(DMA1_Channel1_IRQn);
    return p;
}

uint32_t dtmf_adc_overruns(void)
{
    return overruns;
}

void DMA1_Channel1_IRQHandler(void)
{
    if (ready != NULL)
        overruns++;

    if (DMA_GetITStatus(DMA1_IT_HT1)) {
        DMA_ClearITPendingBit(DMA1_IT_HT1);
        ready = &buf[0];
    }
    if (DMA_GetITStatus(DMA1_IT_TC1)) {
        DMA_ClearITPendingBit(DMA1_IT_TC1);
        ready = &buf[DTMF_HOP];
    }
}
