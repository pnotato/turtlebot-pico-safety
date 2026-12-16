#include "temp_adc.h"

#include "hardware/regs/addressmap.h"
#include "hardware/regs/adc.h"
#include "hardware/regs/dma.h"
#include "hardware/regs/dreq.h"
#include "hardware/regs/intctrl.h"
#include "hardware/regs/resets.h"
#include "hardware/irq.h"
#include "pico/time.h"
#include "reg.h"

#define CH_A        0u
#define CH_B        1u
#define CH_MASK     ((1u << CH_A) | (1u << CH_B))
#define TEMP_AINSEL 4u
#define ADC_CLK_HZ  48000000u

#define DMA_CH(ch, off)  REG(DMA_BASE, (ch) * 0x40u + (off))

static uint16_t s_buf[2][TEMP_ADC_BLOCK_LEN];
static TaskHandle_t s_task;
static volatile temp_adc_stats_t s_stats;
static volatile uint64_t s_last_irq_us;

static void dma_irq_handler(void)
{

    uint32_t done = REG(DMA_BASE, DMA_INTS0_OFFSET) & CH_MASK;
    REG(DMA_BASE, DMA_INTS0_OFFSET) = done;

    uint32_t bits = 0;
    for (uint32_t ch = CH_A; ch <= CH_B; ch++) {
        if (!(done & (1u << ch))) continue;

        uint32_t ctrl = DMA_CH(ch, DMA_CH0_AL1_CTRL_OFFSET);
        uint32_t err = ctrl & (DMA_CH0_CTRL_TRIG_READ_ERROR_BITS | DMA_CH0_CTRL_TRIG_WRITE_ERROR_BITS);
        if (err) {
            s_stats.dma_errors++;
            DMA_CH(ch, DMA_CH0_AL1_CTRL_OFFSET) = ctrl;
        }

        DMA_CH(ch, DMA_CH0_WRITE_ADDR_OFFSET) = (uint32_t)(uintptr_t)s_buf[ch];
        bits |= (ch == CH_A) ? TEMP_ADC_NOTIFY_BUF0 : TEMP_ADC_NOTIFY_BUF1;
        s_stats.blocks++;
    }
    if (!bits) return;

    s_last_irq_us = time_us_64();

    BaseType_t woken = pdFALSE;
    xTaskNotifyFromISR(s_task, bits, eSetBits, &woken);
    portYIELD_FROM_ISR(woken);
}

void temp_adc_init(TaskHandle_t notify_task)
{
    s_task = notify_task;

    const uint32_t blocks = RESETS_RESET_ADC_BITS | RESETS_RESET_DMA_BITS;
    REG_CLR(RESETS_BASE, RESETS_RESET_OFFSET) = blocks;
    while ((REG(RESETS_BASE, RESETS_RESET_DONE_OFFSET) & blocks) != blocks) { }

    REG(ADC_BASE, ADC_CS_OFFSET) = ADC_CS_EN_BITS | ADC_CS_TS_EN_BITS |
                                   (TEMP_AINSEL << ADC_CS_AINSEL_LSB);
    while (!(REG(ADC_BASE, ADC_CS_OFFSET) & ADC_CS_READY_BITS)) { }

    const uint32_t div_int = ADC_CLK_HZ / TEMP_ADC_SAMPLE_HZ - 1u;
    REG(ADC_BASE, ADC_DIV_OFFSET) = (div_int << ADC_DIV_INT_LSB) & ADC_DIV_INT_BITS;

    REG(ADC_BASE, ADC_FCS_OFFSET) = ADC_FCS_EN_BITS | ADC_FCS_DREQ_EN_BITS | ADC_FCS_ERR_BITS |
                                    (1u << ADC_FCS_THRESH_LSB);

    for (uint32_t ch = CH_A; ch <= CH_B; ch++) {
        uint32_t other = (ch == CH_A) ? CH_B : CH_A;
        DMA_CH(ch, DMA_CH0_READ_ADDR_OFFSET) = ADC_BASE + ADC_FIFO_OFFSET;
        DMA_CH(ch, DMA_CH0_WRITE_ADDR_OFFSET) = (uint32_t)(uintptr_t)s_buf[ch];
        DMA_CH(ch, DMA_CH0_TRANS_COUNT_OFFSET) = TEMP_ADC_BLOCK_LEN;

        DMA_CH(ch, DMA_CH0_AL1_CTRL_OFFSET) =
            (1u << DMA_CH0_CTRL_TRIG_DATA_SIZE_LSB) |
            DMA_CH0_CTRL_TRIG_INCR_WRITE_BITS |
            ((uint32_t)DREQ_ADC << DMA_CH0_CTRL_TRIG_TREQ_SEL_LSB) |
            (other << DMA_CH0_CTRL_TRIG_CHAIN_TO_LSB) |
            DMA_CH0_CTRL_TRIG_EN_BITS;
    }

    REG(DMA_BASE, DMA_INTS0_OFFSET) = CH_MASK;
    REG_SET(DMA_BASE, DMA_INTE0_OFFSET) = CH_MASK;
    irq_set_exclusive_handler(DMA_IRQ_0, dma_irq_handler);
    irq_set_enabled(DMA_IRQ_0, true);
}

void temp_adc_start(void)
{

    while (!(REG(ADC_BASE, ADC_FCS_OFFSET) & ADC_FCS_EMPTY_BITS)) {
        (void)REG(ADC_BASE, ADC_FIFO_OFFSET);
    }
    REG(ADC_BASE, ADC_FCS_OFFSET) |= ADC_FCS_OVER_BITS | ADC_FCS_UNDER_BITS;
    REG(DMA_BASE, DMA_MULTI_CHAN_TRIGGER_OFFSET) = 1u << CH_A;
    REG_SET(ADC_BASE, ADC_CS_OFFSET) = ADC_CS_START_MANY_BITS;
}

const uint16_t *temp_adc_buffer(uint32_t idx)
{
    return s_buf[idx & 1u];
}

float temp_adc_raw_to_c(uint32_t raw)
{

    const float v = (float)raw * (3.3f / 4096.0f);
    return 27.0f - (v - 0.706f) / 0.001721f;
}

uint64_t temp_adc_last_irq_us(void)
{

    uint64_t a, b;
    do {
        a = s_last_irq_us;
        b = s_last_irq_us;
    } while (a != b);
    return a;
}

temp_adc_stats_t temp_adc_get_stats(void)
{
    temp_adc_stats_t s;
    taskENTER_CRITICAL();
    s.blocks = s_stats.blocks;
    s.dma_errors = s_stats.dma_errors;
    taskEXIT_CRITICAL();
    return s;
}
