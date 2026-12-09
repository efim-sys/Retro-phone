
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "led_strip.h"

#include "peripheral.h"
#include "encoder.h"
#include "effects.h"
#include "config.h"
#include "comms.h"
#include "protocol.h"
#include "codec.h"

#include "state_machine.h"
#include "call.h"

#include "pinout.h"
#include "esp_timer.h"
#include "esp_sntp.h"
#include <time.h>


static const char *TAG = "MAIN";

uint16_t target_number = 0;
uint8_t number_in_step = 0;
const uint8_t max_in_step = 3;

void digit_callback(int digit_raw) {
    uint16_t digit = (digit_raw)%10;

    struct Color_RGB_digit *eff_param = malloc(sizeof(struct Color_RGB_digit));

    eff_param->color.red = 0x7f;
    eff_param->color.green = 0xb5;
    eff_param->color.blue = 0xb5;
    eff_param->digit = 10-digit_raw;

    show_effect(EFFECT_FLASH_DIGIT, eff_param);
    
    target_number *= 10;
    target_number += digit;
    number_in_step++;

    if(number_in_step >= max_in_step) {
        ESP_LOGI(TAG, "Input whole number: №%hu Calling...", target_number);

        st_m.state = STATE_TALKING;
        st_m.call_type = CALL_OUTGOING;
        st_m.target_number = target_number;

        call_notify();

        number_in_step = 0;
        target_number = 0;
    }

}

TaskHandle_t handset_det_worker_handle;

void handset_det_worker(void *p) {
    while(true) {
        ulTaskNotifyTake(1, portMAX_DELAY);

        vTaskDelay(pdMS_TO_TICKS(50));

        st_m.handset_up = !gpio_get_level(PIN_HANDSET_DET);  // Inversion

        if(st_m.state == STATE_TALKING) {
            call_notify();  // Notify call processor
            continue;       // Do not interfere with call logic
        }

        if(st_m.handset_up == false) {       // Handset down
            struct Color_RGB_speed *eff_param = malloc(sizeof(struct Color_RGB_speed));

            eff_param->color.red = 0xff;
            eff_param->color.green = 0x00;
            eff_param->color.blue = 0x00;
            eff_param->speed = 0.02f;

            show_effect(EFFECT_BREATHE, eff_param);

            set_state(STATE_IDLE);

            play_sample(SAMPLE_BYE, false);
        }
        else {                                      // Handset up
            st_m.handset_up = true;

            struct Color_RGB_speed *eff_param = malloc(sizeof(struct Color_RGB_speed));

            eff_param->color.red = 0x00;
            eff_param->color.green = 0xff;
            eff_param->color.blue = 0x00;
            eff_param->speed = 0.1f;

            show_effect(EFFECT_BREATHE, eff_param);

            set_state(STATE_READY);

            play_sample(SAMPLE_WELCOME, false);
        }
    }
}

void IRAM_ATTR handset_callback(void *p) {
    static int64_t last_interrupt = 0;

    int64_t now = esp_timer_get_time();
    if(now - last_interrupt < 50000) return;

    last_interrupt = now;

    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    vTaskNotifyGiveFromISR(handset_det_worker_handle, &xHigherPriorityTaskWoken);

    if (xHigherPriorityTaskWoken) {
        portYIELD_FROM_ISR();
    }
}



static void init_sntp(void)
{
    ESP_LOGI(TAG, "Initializing SNTP...");

    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();

    time_t now = 0;
    struct tm timeinfo = {0};
    int retry = 0;
    const int retry_count = 10;
    while (sntp_get_sync_status() == SNTP_SYNC_STATUS_RESET && retry++ < retry_count) {
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    time(&now);
    localtime_r(&now, &timeinfo);
    if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
        ESP_LOGI(TAG, "Time synchronized: %s", asctime(&timeinfo));
    } else {
        ESP_LOGW(TAG, "SNTP sync not completed yet, system time: %s", asctime(&timeinfo));
    }
}

void app_main(void)
{
    // gpio_set_direction(PIN_LED_BUILTIN, GPIO_MODE_INPUT_OUTPUT);

    // while(gpio_get_level(0)) {
    //     gpio_set_level(PIN_LED_BUILTIN, !gpio_get_level(PIN_LED_BUILTIN));

    //     vTaskDelay(100);
    //     ESP_LOGI(TAG, "PRESS BUTTON");
    // }
    read_number();

    init_peripheral();

    config_load(CONFIG_PATH);
    const device_config_t *cfg = config_get();

    set_neopixel_pwr(1);
    set_encoder_pwr(1);

    init_default_samples();

    if(setup_codec() != ESP_OK) {
        for(int i = 0; i < 3; i ++) {
            struct Color_RGB_digit *eff_param = malloc(sizeof(struct Color_RGB_digit));

            eff_param->color.red = 0xff;
            eff_param->color.green = 0x00;
            eff_param->color.blue = 0x00;
            eff_param->digit = 10-3;

            show_effect(EFFECT_FLASH_DIGIT, eff_param);

            vTaskDelay(pdMS_TO_TICKS(1000));
        }

        ESP_LOGE(TAG, "Critical es8374 audio codec failure. Restarting the device in 5 sec...");
        vTaskDelay(pdMS_TO_TICKS(5000));
        esp_restart();
    }
    
    digit_enter_callback = digit_callback;

    setup_tracking_processor();
    setup_effects_processor();

    xTaskCreate(handset_det_worker, "hds worker", 2048, NULL, 1, &handset_det_worker_handle);
    gpio_isr_handler_add(PIN_HANDSET_DET, handset_callback, NULL);
    

    

    struct Color_RGB_speed *eff_param = malloc(sizeof(struct Color_RGB_speed));

    float standby_brightness = cfg->standby_brightness / 100.0f;
    eff_param->color.red   = (uint8_t)(cfg->standby_color.red   * standby_brightness + 0.5f);
    eff_param->color.green = (uint8_t)(cfg->standby_color.green * standby_brightness + 0.5f);
    eff_param->color.blue  = (uint8_t)(cfg->standby_color.blue  * standby_brightness + 0.5f);
    eff_param->speed = cfg->standby_speed;

    

    setup_sfx_processor();

    struct Color_RGB_speed *p = malloc(sizeof(*p));
    p->color = (struct Color_RGB){ .red = 255, .green = 0, .blue = 0 }; // start hue = red
    p->speed = 0.2f;                                                    // 10 LEDs/s at 50 FPS
    show_effect(EFFECT_RAINBOW_RUN, p);

    vTaskDelay(pdMS_TO_TICKS(1000));

    setup_call_processor();
    setup_protocol();

    init_sntp();

    // play_sample(SAMPLE_WELCOME, false);

    default_effect = cfg->standby_effect;
    default_parameter = eff_param;

    show_effect(cfg->standby_effect, eff_param);

    while(true) {
        send_status();
        ESP_LOGI(TAG, "Free heap: %d bytes", esp_get_free_heap_size());

        vTaskDelay(pdMS_TO_TICKS(15000));

        time_t now = time(&now);
        if(now - st_m.last_comm_time > 180) {
            ESP_LOGE(TAG, "Critical network failure. Restarting the device in 5 sec...");
            vTaskDelay(pdMS_TO_TICKS(5000));
            esp_restart();
        }
        if(now - st_m.last_comm_time > 60) {
            ESP_LOGW(TAG, "No communication for 60 sec. Reconnecting Wi-Fi...");
            wifi_connect();
        }
        
    }
}
