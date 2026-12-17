#include "adc.h"
#include "board.h"
#include "clock.h"
#include "ch32x035_adc.h"
#include "ch32x035_dma.h"

/* ADC1, 12 bit, reference = VDD. A burst is two DMA-driven scan sequences (the regular sequence holds 16 entries):
 *   pass 1: 16 x T_CH1 (PA0, channel 0)
 *   pass 2: VH (PA4, ch 4), OUT (PA2, ch 2), NTC (PA5, ch 5), VREFINT (ch 15)
 * ADC clock 48 MHz / 6 = 8 MHz, 11 cycles sampling (the sources are buffered by 1 nF .. 100 nF): ~3 us per conversion,
 * ~70 us per burst. Channels 3/7/11/15 do not work on some lots (datasheet §1.4.16): only VREFINT (15) is affected, and
 * VREFINT_CHECK=0 disables its use. */
#define CH_TC    ADC_Channel_0
#define CH_VH    ADC_Channel_4
#define CH_OUT   ADC_Channel_2
#define CH_NTC   ADC_Channel_5
#define CH_VREF  ADC_Channel_Vrefint
#define N_AUX    4u

static adc_burst_t g_burst;
static uint16_t g_buf[ADC_BURST_N];
static volatile uint8_t g_pass;                 /* 0 idle, 1 thermocouple, 2 auxiliary */

static void dma_start(uint16_t n)
{
    DMA1_Channel1->CFGR &= ~(uint32_t)DMA_CFGR1_EN;
    DMA1_Channel1->PADDR = (uint32_t)&ADC1->RDATAR;
    DMA1_Channel1->MADDR = (uint32_t)g_buf;
    DMA1_Channel1->CNTR = n;
    DMA1->INTFCR = DMA1_FLAG_GL1 | DMA1_FLAG_TC1 | DMA1_FLAG_HT1 | DMA1_FLAG_TE1;
    DMA1_Channel1->CFGR |= DMA_CFGR1_EN;
}

static void seq_tc(void)
{
    for (uint8_t i = 0; i < ADC_BURST_N; i++) ADC_RegularChannelConfig(ADC1, CH_TC, (uint8_t)(i + 1u), ADC_SampleTime_11Cycles);
    ADC1->RSQR1 = (ADC1->RSQR1 & ~(0xFu << 20)) | ((uint32_t)(ADC_BURST_N - 1u) << 20);   /* L = number of conversions - 1 */
}

static void seq_aux(void)
{
    ADC_RegularChannelConfig(ADC1, CH_VH, 1, ADC_SampleTime_11Cycles);
    ADC_RegularChannelConfig(ADC1, CH_OUT, 2, ADC_SampleTime_11Cycles);
    ADC_RegularChannelConfig(ADC1, CH_NTC, 3, ADC_SampleTime_11Cycles);
    ADC_RegularChannelConfig(ADC1, CH_VREF, 4, ADC_SampleTime_11Cycles);
    ADC1->RSQR1 = (ADC1->RSQR1 & ~(0xFu << 20)) | ((uint32_t)(N_AUX - 1u) << 20);
}

bool adc_init(void)
{
    RCC->APB2PCENR |= RCC_ADC1EN;
    RCC->AHBPCENR |= RCC_DMA1EN;
    ADC_DeInit(ADC1);
    ADC_CLKConfig(ADC1, ADC_CLK_Div6);
    ADC_InitTypeDef a;
    ADC_StructInit(&a);
    a.ADC_Mode = ADC_Mode_Independent;
    a.ADC_ScanConvMode = ENABLE;
    a.ADC_ContinuousConvMode = DISABLE;
    a.ADC_ExternalTrigConv = ADC_ExternalTrigConv_None;
    a.ADC_DataAlign = ADC_DataAlign_Right;
    a.ADC_NbrOfChannel = ADC_BURST_N;
    ADC_Init(ADC1, &a);

    DMA_DeInit(DMA1_Channel1);
    DMA_InitTypeDef d;
    DMA_StructInit(&d);
    d.DMA_PeripheralBaseAddr = (uint32_t)&ADC1->RDATAR;
    d.DMA_MemoryBaseAddr = (uint32_t)g_buf;
    d.DMA_DIR = DMA_DIR_PeripheralSRC;
    d.DMA_BufferSize = ADC_BURST_N;
    d.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
    d.DMA_MemoryInc = DMA_MemoryInc_Enable;
    d.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord;
    d.DMA_MemoryDataSize = DMA_MemoryDataSize_HalfWord;
    d.DMA_Mode = DMA_Mode_Normal;
    d.DMA_Priority = DMA_Priority_VeryHigh;
    d.DMA_M2M = DMA_M2M_Disable;
    DMA_Init(DMA1_Channel1, &d);
    DMA_ITConfig(DMA1_Channel1, DMA_IT_TC, ENABLE);

    ADC_DMACmd(ADC1, ENABLE);
    ADC_Cmd(ADC1, ENABLE);
    delay_us(50);                                       /* ADC power-up */
    NVIC_SetPriority(DMA1_Channel1_IRQn, 0xA0);         /* group 1, after the frame timer */
    NVIC_EnableIRQ(DMA1_Channel1_IRQn);
    g_pass = 0;
    return true;
}

void adc_start_burst(void)
{
    if (g_pass != 0) return;                            /* the previous burst has not finished: skip (the heartbeat E08 notices) */
    g_pass = 1;
    seq_tc();
    dma_start(ADC_BURST_N);
    ADC_SoftwareStartConvCmd(ADC1, ENABLE);
}

bool adc_busy(void) { return g_pass != 0; }

void DMA1_Channel1_IRQHandler(void) __attribute__((interrupt));
void DMA1_Channel1_IRQHandler(void)
{
    const uint32_t f = DMA1->INTFR;
    DMA1->INTFCR = DMA1_FLAG_GL1 | DMA1_FLAG_TC1 | DMA1_FLAG_HT1 | DMA1_FLAG_TE1;
    if (f & DMA1_FLAG_TE1) { g_pass = 0; return; }      /* transfer error: no burst this frame */
    if (!(f & DMA1_FLAG_TC1)) return;
    if (g_pass == 1) {
        for (uint8_t i = 0; i < ADC_BURST_N; i++) g_burst.v[i] = g_buf[i];
        g_pass = 2;
        seq_aux();
        dma_start(N_AUX);
        ADC_SoftwareStartConvCmd(ADC1, ENABLE);
    } else if (g_pass == 2) {
        g_burst.vh = g_buf[0];
        g_burst.out = g_buf[1];
        g_burst.ntc = g_buf[2];
        g_burst.vref = g_buf[3];
        g_pass = 0;
        control_on_burst(&g_burst);
    }
}
