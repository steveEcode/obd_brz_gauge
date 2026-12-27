#include "bsp_obd_dsp/knob.h"
#include "bsp_obd_dsp/hw/hw_board.h"

#if HW_HAS_KNOB

#include <stdatomic.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_timer.h"

#define KNOB_POLL_US        3000
#define KNOB_MIN_LOW_READS  2       /* shorter pulses are contact bounce */

typedef struct {
    gpio_num_t pin;
    int step;
    uint8_t low_reads;
} knob_line_t;

static const char *TAG = "knob";

static knob_line_t s_lines[] = {
    { .pin = HW_KNOB_CW_IO,  .step = 1 },
    { .pin = HW_KNOB_CCW_IO, .step = -1 },
};
static atomic_int s_pending;

static void knob_poll(void *arg)
{
    (void)arg;
    for (size_t i = 0; i < sizeof(s_lines) / sizeof(s_lines[0]); i++) {
        knob_line_t *line = &s_lines[i];
        if (gpio_get_level(line->pin) == 0) {
            if (line->low_reads < KNOB_MIN_LOW_READS) line->low_reads++;
        } else {
            if (line->low_reads >= KNOB_MIN_LOW_READS) atomic_fetch_add(&s_pending, line->step);
            line->low_reads = 0;
        }
    }
}

esp_err_t knob_init(void)
{
    const gpio_config_t io = {
        .pin_bit_mask = (1ULL << HW_KNOB_CW_IO) | (1ULL << HW_KNOB_CCW_IO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "GPIO config failed");

    const esp_timer_create_args_t args = {
        .callback = knob_poll,
        .name = "knob",
    };
    esp_timer_handle_t timer = NULL;
    ESP_RETURN_ON_ERROR(esp_timer_create(&args, &timer), TAG, "timer creation failed");
    return esp_timer_start_periodic(timer, KNOB_POLL_US);
}

int knob_take_step(void)
{
    int pending = atomic_load(&s_pending);
    if (pending == 0) return 0;
    int step = pending > 0 ? 1 : -1;
    atomic_fetch_sub(&s_pending, step);
    return step;
}

#endif /* HW_HAS_KNOB */
