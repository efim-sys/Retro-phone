#include "sfx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "driver/i2s_std.h"

#include "codec.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "SFX";

audio_sample_t default_samples[5];

audio_sample_t sample_from_wav(const char *filename)
{
    audio_sample_t empty = { 0, NULL };

    FILE *f = fopen(filename, "rb");
    if (!f) {
        ESP_LOGE(TAG, "Cannot open file: %s", filename);
        return empty;
    }

    /* 44-byte standard PCM WAV header */
    uint8_t header[44];
    if (fread(header, 1, 44, f) != 44) { 
        ESP_LOGE(TAG, "Error reading file: %s", filename);
        fclose(f); return empty; 
    }

    if (memcmp(header,     "RIFF", 4) != 0 ||
        memcmp(header + 8, "WAVE", 4) != 0) {
        ESP_LOGE(TAG, "Wrong format: %s", filename);
        fclose(f);
        return empty;
    }

    /* Remaining bytes = PCM data */
    fseek(f, 0, SEEK_END);
    uint32_t data_len = ftell(f) - 44;

    // fseek(f, 44, SEEK_SET);

    return (audio_sample_t){ .length = data_len, .file = f};
}

static uint8_t next_sample_id = SAMPLE_NONE;
static bool change_sample = false;
static bool loop_sample = false;

TaskHandle_t sfx_task_handle;

#define CHUNK_SIZE 1024

void sfx_task(void *arg) {
    uint16_t *data = malloc(CHUNK_SIZE);


    while(true) {
        if(!loop_sample) ulTaskNotifyTake(1, portMAX_DELAY);

        uint8_t current_sample_id = next_sample_id;
        if(current_sample_id == SAMPLE_NONE) {
            loop_sample = false;
            continue;
        }
        
        size_t remaining_bytes = default_samples[current_sample_id].length;
        FILE *file = default_samples[current_sample_id].file;

        if(file == NULL) continue;

        codec_i2s_enable_tx(true);      // Re-enable playback if a previous call disabled it

        fseek(file, 44, SEEK_SET);

        change_sample = false;
        while(remaining_bytes > 0 && !change_sample) {
            size_t bytes_to_write = (remaining_bytes < CHUNK_SIZE) ? remaining_bytes : CHUNK_SIZE;   // min(CHUNK_SIZE, remaining_bytes)

            fread(data, 1, bytes_to_write, file);

            size_t bytes_written = 0;

            esp_err_t ret = i2s_channel_write(i2s_tx_handle, data, bytes_to_write, &bytes_written, pdMS_TO_TICKS(20));

            switch(ret) {
                case ESP_ERR_TIMEOUT:
                    continue;
                case ESP_OK:
                    remaining_bytes -= bytes_written;
                    break;
                default:
                    ESP_ERROR_CHECK_WITHOUT_ABORT(ret);
                    break;
            }            
        }
    }
}

void setup_sfx_processor() {
    xTaskCreate(sfx_task, "SFX", 2048, NULL, 6, &sfx_task_handle);
}

void play_sample(uint8_t sample_id, bool loop) {
    if(!sfx_task_handle) return;
    
    ESP_LOGI(TAG, "Registering sample: %d", (int) sample_id);

    next_sample_id = sample_id;
    change_sample = true;
    loop_sample = loop;

    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    vTaskNotifyGiveFromISR(sfx_task_handle, &xHigherPriorityTaskWoken);

    if (xHigherPriorityTaskWoken) {
        portYIELD_FROM_ISR();
    }
}

void init_default_samples() {
    default_samples[SAMPLE_NONE] = (audio_sample_t) {.length = 0, .file = NULL};
    default_samples[SAMPLE_CLICK] = sample_from_wav("/spiffs/click.wav");
    default_samples[SAMPLE_WELCOME] = sample_from_wav("/spiffs/welcome.wav");
    default_samples[SAMPLE_BYE] = sample_from_wav("/spiffs/bye.wav");
    default_samples[SAMPLE_RINGTONE] = sample_from_wav("/spiffs/ringtone.wav");
}