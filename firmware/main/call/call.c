#include "call.h"

#include <string.h>

#include "esp_log.h"
#include "effects.h"
#include "sfx.h"
#include "state_machine.h"
#include "protocol.h"
#include "driver/i2s_std.h"
#include "codec.h"
#include "config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "CALL PROCESSOR";

#define MAX_PACKETS 10
#define PREBUFFER_PACKETS 3        // Jitter buffer before playback starts
#define I2S_MAX_FAILURES 25        // Consecutive failed I2S writes -> give up the call

struct Audio_msg incoming_audio[MAX_PACKETS];

// incoming_audio[] is shared between the UDP receive task (producer) and
// the call processor task (consumer); every access is guarded by this spinlock.
// Critical sections only cover the slot bookkeeping + one struct copy (~us),
// never the blocking I2S write.
static portMUX_TYPE audio_mux = portMUX_INITIALIZER_UNLOCKED;

static int queued_audio_packets(void) {
    int count = 0;
    taskENTER_CRITICAL(&audio_mux);
    for(int i = 0; i < MAX_PACKETS; i++) {
        if(incoming_audio[i].type == MSG_AUDIO) count++;
    }
    taskEXIT_CRITICAL(&audio_mux);
    return count;
}

static void flush_incoming_audio(void) {
    taskENTER_CRITICAL(&audio_mux);
    for(int i = 0; i < MAX_PACKETS; i++) {
        incoming_audio[i].type = 0xff;  // Wrong type
    }
    taskEXIT_CRITICAL(&audio_mux);
}

static bool incoming_call_process(uint16_t target_number) {
    ESP_LOGI(TAG, "INCOMING CALL from №%hu", target_number);

    struct Color_RGB_speed *eff_param = malloc(sizeof(struct Color_RGB_speed));

    eff_param->color.red = 0x00;
    eff_param->color.green = 0x12;
    eff_param->color.blue = 0xff;
    eff_param->speed = 0.2f;

    show_effect(EFFECT_BREATHE_FOREVER, eff_param);

    set_state(STATE_TALKING);

    set_volume(config_get()->ring_volume);
    play_sample(SAMPLE_RINGTONE, true);     // Play looped ringtone

    ulTaskNotifyTake(1, pdMS_TO_TICKS(20000)); // Wait for handset operation or call-ending udp packet for 20 seconds

    play_sample(SAMPLE_NONE, false);
    set_volume(config_get()->default_volume);  // Restore the normal volume after ringing

    if(st_m.handset_up == false) {
        eff_param = malloc(sizeof(struct Color_RGB_speed));

        eff_param->color.red = 0xff;
        eff_param->color.green = 0xff;
        eff_param->color.blue = 0xdd;
        eff_param->speed = 0.04f;

        show_effect(EFFECT_BREATHE, eff_param);

        play_sample(SAMPLE_BYE, false);

        send_end_call();
        flush_incoming_audio();     // Drop packets that arrived for the ended call
        set_state(STATE_IDLE);      

        return false;  // Return if timeout is reached or call was rejected
    }

    send_accept();

    return true;    
}

bool call_accepted = false;

static bool outgoing_call_process(uint16_t target_number) {
    ESP_LOGI(TAG, "OUTGOING CALL to №%hu", target_number);

    struct Color_RGB_speed *eff_param = malloc(sizeof(struct Color_RGB_speed));

    eff_param->color.red = 0x00;
    eff_param->color.green = 0xff;
    eff_param->color.blue = 0xee;
    eff_param->speed = 0.2f;

    show_effect(EFFECT_BREATHE_FOREVER, eff_param);

    set_state(STATE_TALKING);

    uint32_t start = xTaskGetTickCount();
    const uint32_t call_timeout = pdMS_TO_TICKS(20000);

    call_accepted = false;

    codec_speaker_enable(false);
    play_sample(SAMPLE_CLICK, true);

    st_m.handset_up = true;

    while(!call_accepted && (xTaskGetTickCount() - start < call_timeout) && st_m.handset_up) {
        send_call((struct Call_msg) {
            .type = MSG_CALL,
            .phoneNumber = target_number,
            .encryption = 0,       
        });

        ulTaskNotifyTake(1, pdMS_TO_TICKS(3000));  // Wait for MSG_ACCEPT or 3 second timeout, the send again
    }

    // ESP_LOGI(TAG, "exiting outgoing call cycle because of: ");

    play_sample(SAMPLE_NONE, false);

    if(!call_accepted) {
        eff_param = malloc(sizeof(struct Color_RGB_speed));

        eff_param->color.red = 0xff;
        eff_param->color.green = 0x00;
        eff_param->color.blue = 0x00;
        eff_param->speed = 0.02f;

        show_effect(EFFECT_BREATHE, eff_param);

        set_state(STATE_READY);

        send_end_call();

        play_sample(SAMPLE_BYE, false);

        st_m.call_type = CALL_NONE;
        st_m.target_number = 0;

        codec_speaker_enable(true);
        return false;
    }

    // Call was accepted:

    return true;
}


static struct Audio_msg staged_sample;          // Consumer-private copy of the packet being played
static int16_t silence_frame[AUDIO_SIZE / 2];   // BSS -> all zeros

bool play_next_sample() {
    static uint32_t underruns = 0;

    // Pop the oldest packet atomically: the UDP task can't tear it mid-copy
    // and the slot is freed before the slow I2S write, not after.
    bool have_sample = false;
    int oldest = -1;
    taskENTER_CRITICAL(&audio_mux);
    for(int i = 0; i < MAX_PACKETS; i++) {
        if(incoming_audio[i].type != MSG_AUDIO) continue;

        // Signed difference also survives uint32 timestamp wraparound
        if(oldest < 0 || (int32_t)(incoming_audio[i].timestamp - incoming_audio[oldest].timestamp) < 0) oldest = i;
    }
    if(oldest >= 0) {
        memcpy(&staged_sample, incoming_audio + oldest, sizeof staged_sample);
        incoming_audio[oldest].type = 0xff;  // Wrong type
        have_sample = true;
    }
    taskEXIT_CRITICAL(&audio_mux);

    if(!have_sample) {
        underruns++;
        if((underruns % 25) == 1) ESP_LOGW(TAG, "audio underrun #%lu, playing silence", (unsigned long) underruns);
        vTaskDelay(pdMS_TO_TICKS(5));   // Keep DMA fed with silence, don't busy-spin
    }

    size_t bytes_written = 0;
    const void *out = have_sample ? staged_sample.data : silence_frame;
    esp_err_t ret = i2s_channel_write(i2s_tx_handle, out, AUDIO_SIZE, &bytes_written, pdMS_TO_TICKS(100));

    if(ret != ESP_OK || bytes_written != AUDIO_SIZE) {
        ESP_LOGW(TAG, "I2S write failed: %s (%u/%u bytes)", esp_err_to_name(ret),
                 (unsigned) bytes_written, (unsigned) AUDIO_SIZE);
        return false;
    }

    return true;
}

static bool tx_needed = false;
TaskHandle_t tx_audio_processor_handle;

void tx_notify() {
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    vTaskNotifyGiveFromISR(tx_audio_processor_handle, &xHigherPriorityTaskWoken);

    if (xHigherPriorityTaskWoken) {
        portYIELD_FROM_ISR();
    }
}

static void tx_task(void* arg) {
    struct Audio_msg msg = {
        .type = MSG_AUDIO
    };

    while(true) {
        ulTaskNotifyTake(1, portMAX_DELAY);   // Wait for call to start

        msg.timestamp = 0;

        while(tx_needed) {
            memset(msg.data, 0, sizeof(msg.data));
            msg.timestamp++;

            esp_err_t ret = i2s_channel_read(i2s_rx_handle, msg.data, sizeof(msg.data), NULL, pdMS_TO_TICKS(500));
            ESP_ERROR_CHECK_WITHOUT_ABORT(ret);

            send_audio(&msg);
        }
    }
    
}

TaskHandle_t call_processor_handle;

void call_processor(void *arg) {
    while(true) {
        ulTaskNotifyTake(1, portMAX_DELAY);   // Wait for call to start

        uint16_t target_number = st_m.target_number;

        switch(st_m.call_type) {
            case CALL_INCOMING:
                if(!incoming_call_process(target_number)) continue;  // If rejected or timed out, reset the cycle
                break;      // If accepted, exit the switch
            case CALL_OUTGOING:
                if(!outgoing_call_process(target_number)) continue;  // If outgoing call was rejected / timed out
                break;      // If accepted, exit the switch
            case CALL_NONE: default: 
                continue;
        }

        // If call was accepted:

        codec_speaker_enable(false);

        struct Color_RGB_speed *eff_param = malloc(sizeof(struct Color_RGB_speed));
        eff_param->color.red = 0xff;
        eff_param->color.green = 0xbb;
        eff_param->color.blue = 0x00;
        eff_param->speed = 0.01f;
        show_effect(EFFECT_BREATHE_FOREVER, eff_param);  // Slow orange breathing

        tx_needed = true;
        tx_notify();

        // Small jitter buffer: absorb network bursts before opening the tap,
        // otherwise playback stutters from the very first seconds.
        for(int waited_ms = 0;
            queued_audio_packets() < PREBUFFER_PACKETS && st_m.handset_up == true && waited_ms < 200;
            waited_ms += 10) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }

        // No artificial pacing here: i2s_channel_write blocks once the DMA ring
        // is full, which paces the loop at exactly real-time (25 packets/s).
        int i2s_failures = 0;
        while(st_m.handset_up == true) {        // Handset declared down also if MSG_END was recevide
            if(play_next_sample()) {
                i2s_failures = 0;
            } else if(++i2s_failures >= I2S_MAX_FAILURES) {   // I2S is persistently dead
                ESP_LOGE(TAG, "I2S writes keep failing, ending call");
                break;
            }
        }

        // After the call has ended:

        tx_needed = false;

        st_m.call_type = CALL_NONE;
        st_m.target_number = 0;
        st_m.handset_up = false;

        send_end_call();
        flush_incoming_audio();     // Drop stragglers that arrived after MSG_END
        set_state(STATE_IDLE);

        set_volume(default_volume);        // Restore the default volume


        eff_param = malloc(sizeof(struct Color_RGB_speed));

        eff_param->color.red = 0xff;
        eff_param->color.green = 0xff;
        eff_param->color.blue = 0xdd;
        eff_param->speed = 0.04f;

        show_effect(EFFECT_BREATHE, eff_param);

        vTaskDelay(pdMS_TO_TICKS(500));
        codec_speaker_enable(true);


    }
}

void call_notify() {
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    vTaskNotifyGiveFromISR(call_processor_handle, &xHigherPriorityTaskWoken);

    if (xHigherPriorityTaskWoken) {
        portYIELD_FROM_ISR();
    }
}



void setup_call_processor() {
    xTaskCreate(call_processor, "call_proc", 4096, NULL, 7, &call_processor_handle);
    xTaskCreate(tx_task, "TX audio", 4096, NULL, 7, &tx_audio_processor_handle);
}

void add_audio_packet(struct Audio_msg *msg) {
    int slot = -1;
    int oldest = -1;

    taskENTER_CRITICAL(&audio_mux);
    for(int i = 0; i < MAX_PACKETS; i++) {
        if(incoming_audio[i].type == MSG_AUDIO) {
            if(oldest < 0 || (int32_t)(incoming_audio[i].timestamp - incoming_audio[oldest].timestamp) < 0) oldest = i;
            continue;
        }
        if(slot < 0) slot = i;
    }
    if(slot < 0) slot = oldest;     // Queue full: overwrite the stalest packet

    memcpy(incoming_audio + slot, msg, sizeof(struct Audio_msg));
    taskEXIT_CRITICAL(&audio_mux);

    if(oldest >= 0 && slot == oldest) ESP_LOGD(TAG, "audio queue full, overwrote oldest packet");
}