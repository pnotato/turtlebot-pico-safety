#include <stdio.h>
#include <string.h>
#include <inttypes.h>

#include "pico/stdlib.h"
#include "FreeRTOS.h"
#include "task.h"

#include "link.h"
#include "proto.h"
#include "record.h"
#include "ringbuf.h"
#include "temp_adc.h"
#include "wdog.h"

#define RECORDER_HZ          50u
#define RECORDER_PERIOD_US   (1000000u / RECORDER_HZ)
#define MONITOR_PERIOD_MS    200u
#define WDOG_TIMEOUT_MS      500u

#define WDOG_HANG_TEST_MS    0u

#define HB_MIN_RECORDER      5u
#define HB_MIN_SENSOR        1u
#define HB_MIN_USB           1u

enum { PRIO_HEALTH = 2, PRIO_SENSOR, PRIO_USB, PRIO_RECORDER, PRIO_MONITOR };

#define STACK_WORDS          1024u

enum { T_RECORDER, T_USB, T_SENSOR, T_MONITOR, T_HEALTH, T_COUNT };

static StaticTask_t s_tcb[T_COUNT];
static StackType_t  s_stack_recorder[STACK_WORDS], s_stack_usb[STACK_WORDS],
                    s_stack_sensor[STACK_WORDS], s_stack_monitor[STACK_WORDS],
                    s_stack_health[STACK_WORDS];
static TaskHandle_t s_task[T_COUNT];

typedef struct {
    uint32_t t_ms;
    int16_t  cmd_v, cmd_w;
    int32_t  left, right;
    int16_t  gyro_z;
    int16_t  ax, ay, az;
    uint16_t batt_mv;
} sample_t;

static sample_t g_latest;
static bool g_latest_fresh, g_have_sample;

static volatile uint32_t hb_recorder, hb_sensor;

static volatile int16_t g_temp_centi_c;
static volatile uint32_t g_rx_seq_gaps;
static bool g_boot_by_watchdog;

typedef struct {
    uint32_t samples, late_max_us, overruns;
    uint64_t late_sum_us;
} jitter_stats_t;
static jitter_stats_t g_jitter;

typedef struct {
    uint32_t overruns, irq_to_task_max_us;
} sensor_stats_t;
static sensor_stats_t g_sensor;

static void recorder_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    uint64_t ideal_us = time_us_64();
    uint16_t seq = 0;

    for (;;) {
        xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1000u / RECORDER_HZ));
        ideal_us += RECORDER_PERIOD_US;
        uint64_t now_us = time_us_64();
        uint32_t late_us = (now_us > ideal_us) ? (uint32_t)(now_us - ideal_us) : 0u;

        sample_t s;
        bool fresh, have;
        taskENTER_CRITICAL();
        s = g_latest;
        fresh = g_latest_fresh;
        have = g_have_sample;
        g_latest_fresh = false;
        taskEXIT_CRITICAL();

        bb_record_t r = {
            .t_us = (uint32_t)now_us,
            .seq = seq++,
            .flags = (uint16_t)((fresh ? REC_FLAG_FRESH : 0u) | (have ? 0u : REC_FLAG_NO_DATA)),
            .cmd_v = s.cmd_v, .cmd_w = s.cmd_w,
            .left_ticks = s.left, .right_ticks = s.right,
            .gyro_z = s.gyro_z, .ax = s.ax, .ay = s.ay, .az = s.az,
            .batt_mv = s.batt_mv,
        };
        record_seal(&r);
        ring_push(&r);

        taskENTER_CRITICAL();
        g_jitter.samples++;
        g_jitter.late_sum_us += late_us;
        if (late_us > g_jitter.late_max_us) g_jitter.late_max_us = late_us;
        if (late_us > RECORDER_PERIOD_US) g_jitter.overruns++;
        taskEXIT_CRITICAL();

        hb_recorder++;
    }
}

void app_on_frame(uint8_t type, const uint8_t *payload, size_t len, uint64_t rx_us)
{
    (void)len;
    (void)rx_us;

    if (type != MSG_STATE) return;

    static bool have_seq;
    static uint16_t last_seq;
    proto_state_t m;
    memcpy(&m, payload, sizeof(m));
    if (have_seq && m.seq != (uint16_t)(last_seq + 1u))
        g_rx_seq_gaps += (uint16_t)(m.seq - last_seq - 1u);
    have_seq = true;
    last_seq = m.seq;

    taskENTER_CRITICAL();
    g_latest = (sample_t){
        .t_ms = m.t_ms, .cmd_v = m.cmd_v, .cmd_w = m.cmd_w, .left = m.left,
        .right = m.right, .gyro_z = m.gyro_z, .ax = m.ax, .ay = m.ay, .az = m.az,
        .batt_mv = m.batt_mv,
    };
    g_latest_fresh = true;
    g_have_sample = true;
    taskEXIT_CRITICAL();
}

static void sensor_task(void *arg)
{
    (void)arg;
    temp_adc_start();

    for (;;) {
        uint32_t bits = 0;
        xTaskNotifyWait(0, TEMP_ADC_NOTIFY_BUF0 | TEMP_ADC_NOTIFY_BUF1, &bits, portMAX_DELAY);
        uint32_t latency = (uint32_t)(time_us_64() - temp_adc_last_irq_us());

        float temp = 0.0f;
        bool got = false;
        for (uint32_t i = 0; i < 2; i++) {
            if (!(bits & (1u << i))) continue;
            const uint16_t *buf = temp_adc_buffer(i);
            uint32_t sum = 0, n = 0;
            for (uint32_t k = 0; k < TEMP_ADC_BLOCK_LEN; k++) {
                if (buf[k] & 0x8000u) continue;
                sum += buf[k] & 0x0FFFu;
                n++;
            }
            if (n) { temp = temp_adc_raw_to_c((sum + n / 2u) / n); got = true; }
        }
        if (got) g_temp_centi_c = (int16_t)(temp * 100.0f);

        taskENTER_CRITICAL();
        if ((bits & (TEMP_ADC_NOTIFY_BUF0 | TEMP_ADC_NOTIFY_BUF1)) ==
            (TEMP_ADC_NOTIFY_BUF0 | TEMP_ADC_NOTIFY_BUF1)) {
            g_sensor.overruns++;
        }
        if (latency > g_sensor.irq_to_task_max_us) g_sensor.irq_to_task_max_us = latency;
        taskEXIT_CRITICAL();

        hb_sensor++;

        if (WDOG_HANG_TEST_MS && time_us_64() / 1000u > WDOG_HANG_TEST_MS) {
            for (;;) { }
        }
    }
}

static void monitor_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    wdog_start(WDOG_TIMEOUT_MS);
    uint32_t last_rec = hb_recorder, last_sen = hb_sensor, last_usb = hb_usb;

    for (;;) {
        xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(MONITOR_PERIOD_MS));

        uint32_t rec = hb_recorder, sen = hb_sensor, usb = hb_usb;
        uint32_t d_rec = rec - last_rec, d_sen = sen - last_sen, d_usb = usb - last_usb;
        last_rec = rec; last_sen = sen; last_usb = usb;
        if (d_rec >= HB_MIN_RECORDER && d_sen >= HB_MIN_SENSOR && d_usb >= HB_MIN_USB) {
            wdog_feed();
        } else {
            link_log("STALL: recorder=%" PRIu32 " sensor=%" PRIu32 " usb=%" PRIu32 " (not feeding)",
                     d_rec, d_sen, d_usb);
        }
    }
}

uint32_t bb_run_time_counter(void) { return time_us_32(); }

static void health_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    uint32_t last_idle = ulTaskGetIdleRunTimeCounter(), last_t = time_us_32();

    link_log("boot: TurtleBot black box day 1-3 firmware%s",
             g_boot_by_watchdog ? ", last reset: WATCHDOG" : "");

    for (;;) {
        xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1000));

        uint32_t idle = ulTaskGetIdleRunTimeCounter(), t = time_us_32();
        uint32_t busy_permille = 1000u - (uint32_t)(((uint64_t)(idle - last_idle) * 1000u) / (t - last_t));
        last_idle = idle;
        last_t = t;

        jitter_stats_t j;
        sensor_stats_t ss;
        taskENTER_CRITICAL();
        j = g_jitter;
        ss = g_sensor;
        taskEXIT_CRITICAL();
        link_stats_t ls = link_get_stats();

        proto_status_t st = {
            .uptime_ms = (uint32_t)(time_us_64() / 1000u),
            .temp_centi_c = g_temp_centi_c,
            .dtc_mask = 0,
            .boot_by_watchdog = g_boot_by_watchdog ? 1u : 0u,
            .records = ring_head(),
            .rx_ok = ls.rx_ok, .rx_bad_crc = ls.rx_bad_crc, .rx_bad_frame = ls.rx_bad_frame,
            .rx_seq_gaps = g_rx_seq_gaps,
            .tx_dropped = ls.tx_dropped,
            .rec_late_mean_us = (uint16_t)(j.samples ? j.late_sum_us / j.samples : 0u),
            .rec_late_max_us = (uint16_t)(j.late_max_us > 0xFFFFu ? 0xFFFFu : j.late_max_us),
            .rec_overruns = j.overruns,
            .cpu_load_permille = (uint16_t)busy_permille,
            .sensor_irq_task_max_us = (uint16_t)(ss.irq_to_task_max_us > 0xFFFFu ? 0xFFFFu : ss.irq_to_task_max_us),
            .sensor_overruns = ss.overruns,
            .dtc_detect_max_us = 0,
        };
        for (unsigned i = 0; i < T_COUNT; i++)
            st.stack_free_words[i] = (uint16_t)uxTaskGetStackHighWaterMark(s_task[i]);
        link_send(MSG_STATUS, &st, sizeof(st));
    }
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    printf("STACK OVERFLOW in %s\n", name);
    taskDISABLE_INTERRUPTS();
    for (;;) { }
}

int main(void)
{
    g_boot_by_watchdog = wdog_caused_reboot();
    stdio_init_all();
    link_init();

    s_task[T_RECORDER] = xTaskCreateStatic(recorder_task, "recorder", STACK_WORDS, NULL,
                                           PRIO_RECORDER, s_stack_recorder, &s_tcb[T_RECORDER]);
    s_task[T_USB]      = xTaskCreateStatic(link_task, "usb", STACK_WORDS, NULL,
                                           PRIO_USB, s_stack_usb, &s_tcb[T_USB]);
    s_task[T_SENSOR]   = xTaskCreateStatic(sensor_task, "sensor", STACK_WORDS, NULL,
                                           PRIO_SENSOR, s_stack_sensor, &s_tcb[T_SENSOR]);
    s_task[T_MONITOR]  = xTaskCreateStatic(monitor_task, "monitor", STACK_WORDS, NULL,
                                           PRIO_MONITOR, s_stack_monitor, &s_tcb[T_MONITOR]);
    s_task[T_HEALTH]   = xTaskCreateStatic(health_task, "health", STACK_WORDS, NULL,
                                           PRIO_HEALTH, s_stack_health, &s_tcb[T_HEALTH]);
    temp_adc_init(s_task[T_SENSOR]);

    vTaskStartScheduler();
    for (;;) { }
}
