#include "encoder.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <esp_err.h>
#include "peripheral.h"
#include "codec.h"
#include "sfx.h"
#include "state_machine.h"
#include "effects.h"

static const char *TAG = "TRACKER";

int enc_offset = 0;
const int offset_hyst = 50;
const int start_moving_hyst = 300;
const int stop_moving_hyst = 100;
const int wheel_touch_hyst = 40;
const int sector_angle = 4096/12;

void (*digit_enter_callback)(int digit);
void (*wheel_touch_callback);


int read_pos(void) {
    uint16_t raw;
    ESP_ERROR_CHECK(as5600_read_raw(encoder, &raw));

    return ((int) raw + enc_offset) % AS5600_RES_12BIT;
}

void set_as_zero(void) {
    enc_offset = 0;
    enc_offset = offset_hyst - read_pos();
    if(enc_offset < 0) enc_offset += AS5600_RES_12BIT;
}

int digit_angle[10] = {450};  // 450 is for digit one, other values will be calculated

static void fill_digit_angle(void) {
    for(int i = 1; i < 10; i ++) {
        digit_angle[i] = digit_angle[i-1] + sector_angle;
    }
}

static void registerDigit(void) {
    int digit = 1;

   play_sample(SAMPLE_CLICK, false);

    int pos;

    while((pos = read_pos()) > stop_moving_hyst) {
        // ESP_LOGI(TAG, "Position: %d", pos);

        if(pos > digit_angle[digit]) {
            digit ++;

            play_sample(SAMPLE_CLICK, false);

            // ESP_LOGI(TAG, "Setting digit: %d", digit);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    ESP_LOGI(TAG, "digit=%d", digit);

    if(digit_enter_callback) digit_enter_callback(digit);
}

#define SAMPLE_PERIOD_MS        1
#define WINDOW_DURATION_MS     150
#define BUFFER_SIZE            (WINDOW_DURATION_MS / SAMPLE_PERIOD_MS)

typedef struct {
    uint16_t history[BUFFER_SIZE];
    size_t   head;
    size_t   count;
} signal_window_t;

static void signal_window_add(signal_window_t *win, uint16_t val) {
    win->history[win->head] = val;
    win->head = (win->head + 1) % BUFFER_SIZE;
    if (win->count < BUFFER_SIZE) {
        win->count++;
    }
}

static bool signal_is_stable(signal_window_t *win, uint16_t treshold) {
    if(win->count < BUFFER_SIZE) return false;    // Not enough data yet

    uint16_t min_val = 0xffff;
    uint16_t max_val = 0x0000;

    for(size_t i = 0; i < BUFFER_SIZE; i++) {
        uint16_t val = win->history[i];

        if(val < min_val) min_val = val;
        if(val > max_val) max_val = val;
    }

    return (max_val - min_val) <= treshold;
}

static void wait_to_satbilize() {
    signal_window_t win = {.count = 0, .head = 0};

    while(!signal_is_stable(&win, stop_moving_hyst)) {
        signal_window_add(&win, read_pos());
        vTaskDelay(pdMS_TO_TICKS(1));
        // ESP_LOGI(TAG, "waiting to stabilize...");
    }
}

const int max_vol_hyst = 3500;

/* True while the user is actively adjusting the volume. Used to turn the
 * loudspeaker off as soon as a new adjustment is started. */
static bool volume_op_active = false;

static void set_volume_from_pos(int pos) {
    if(pos > max_vol_hyst) {            // Set loudspeaker
        codec_speaker_enable(true);

        return;
    }

    int vol = (pos*100)/max_vol_hyst;

    set_volume(vol);

    struct Color_RGB_fill *param = malloc(sizeof(struct Color_RGB_fill));
    param->color = (struct Color_RGB) {
        .red =      255.0f * (vol/100.0f),
        .green =    255.0f * (1.0f - vol/100.0f),
        .blue =     0,
    };
    param->fill = vol / 100.0f;
    show_effect(EFFECT_FILL_CW, param);
}

static void handle_volume_control(void) {
    bool wait_return = false;
    signal_window_t win = {.count = 0, .head = 0};

    while(st_m.state == STATE_TALKING) {
        vTaskDelay(pdMS_TO_TICKS(10));

        int pos = read_pos();

        if(pos < start_moving_hyst) {
            if(wait_return) {
                wait_return = false;
                win.count = 0;        // Reset window
                wait_to_satbilize();
            }
            volume_op_active = false;   // Dial is back at rest, adjustment finished
            continue;
        }

        if(!volume_op_active) {         // A new adjustment just started
            volume_op_active = true;
            codec_speaker_enable(false);   // Loudspeaker off (cached, no redundant I2C)
        }

        if(wait_return) continue;

        wait_return = signal_is_stable(&win, 50);
        if(wait_return) {
            struct Color_RGB_speed *param = malloc(sizeof(struct Color_RGB_speed));
            param->color = (struct Color_RGB) {
                .red =      255,
                .green =    100,
                .blue =     0,
            };
            param->speed = 0.1f;
            show_effect(EFFECT_BREATHE, param);

            vTaskDelay(pdMS_TO_TICKS(500));

            struct Color_RGB_speed *eff_param = malloc(sizeof(struct Color_RGB_speed));
            eff_param->color.red = 0xff;
            eff_param->color.green = 0xbb;
            eff_param->color.blue = 0x00;
            eff_param->speed = 0.01f;
            show_effect(EFFECT_BREATHE_FOREVER, eff_param);  // Slow orange breathing as call ongoing

            continue;
        }
        signal_window_add(&win, pos);

        set_volume_from_pos(pos);
    }
}

static void tracker_task(void *param) {
    vTaskDelay(pdMS_TO_TICKS(10)); // Give the encoder and bus time to initialyze

    set_as_zero();

    fill_digit_angle();

    while(true) {
        handle_volume_control();

        int pos = read_pos();
        // ESP_LOGI(TAG, "Position: %d", pos);

        // as5600_check_magnet_status(encoder);

        if(pos > start_moving_hyst) {
            registerDigit();
            // vTaskDelay(pdMS_TO_TICKS(1500));   // Debounce for 1 second

            wait_to_satbilize();  // Wait for bouncing stop
        }

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void setup_tracking_processor(void) {
    // ESP_LOGI(TAG, "Launching tracker task");
    xTaskCreate(tracker_task, "tracker", 2048, NULL, 3, NULL);
}