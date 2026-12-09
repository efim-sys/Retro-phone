#include "protocol.h"
#include <time.h>
#include "esp_log.h"
#include "effects.h"
#include "state_machine.h"
#include "call.h"

static const char *TAG = "PROTOCOL";

// time_t last_comm_time = 0;

static void msg_call_callback(void* data) {
    if(st_m.state == STATE_TALKING) return;

    struct Call_msg* msg = data;

    st_m.call_type = CALL_INCOMING;
    st_m.target_number = msg->phoneNumber;

    call_notify();
}

static void rx_callback(void *data, size_t length) {
    if(length < 1) {
        ESP_LOGE(TAG, "Zero-length packet received!");
    }

    uint8_t *bytes = data;

    uint8_t msg_type = bytes[0];

    ESP_LOGI(TAG, "Getting message of type 0x%02x", (uint32_t) msg_type);

    switch(msg_type) {
        case MSG_STATUS: default:       // Status only telephone -> server
            ESP_LOGE(TAG, "Incorrect received message type: %02x of size: %d", (size_t) msg_type, length);
            break;

        case MSG_OK:
            time(&st_m.last_comm_time);
            ESP_LOGI(TAG, "Normal server communication at %lld unix time", st_m.last_comm_time);
            break;

        case MSG_CALL:
            msg_call_callback(data);
            break;

        case MSG_END: case MSG_BUSY: case MSG_UNAVAILABLE: case MSG_WRONG_NUM:
            st_m.call_type = CALL_NONE;
            st_m.target_number = 0;
            st_m.handset_up = false;
            call_notify();
            break;

        case MSG_AUDIO:
            // ESP_LOGD(TAG, "Receiving audio of size: %d", length);
            add_audio_packet(data);
            break;

        case MSG_ACCEPT:
            call_accepted = true;
            call_notify();
            break;
    }
}

void setup_protocol() {
    wifi_init();
    wifi_connect();

    udp_rx_callback = rx_callback;
    init_udp_socket();
}