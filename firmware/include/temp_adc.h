#ifndef TEMP_ADC_H
#define TEMP_ADC_H

#include <stdint.h>
#include "FreeRTOS.h"
#include "task.h"

#define TEMP_ADC_SAMPLE_HZ     1000u
#define TEMP_ADC_BLOCK_LEN     100u

#define TEMP_ADC_NOTIFY_BUF0   (1u << 0)
#define TEMP_ADC_NOTIFY_BUF1   (1u << 1)

typedef struct {
    uint32_t blocks;
    uint32_t dma_errors;
} temp_adc_stats_t;

void temp_adc_init(TaskHandle_t notify_task);

void temp_adc_start(void);

const uint16_t *temp_adc_buffer(uint32_t idx);

float temp_adc_raw_to_c(uint32_t raw);

uint64_t temp_adc_last_irq_us(void);

temp_adc_stats_t temp_adc_get_stats(void);

#endif
