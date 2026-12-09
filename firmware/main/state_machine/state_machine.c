#include "state_machine.h"
#include "protocol.h"

#include "driver/gpio.h"
#include "pinout.h"
#include "esp_log.h"
#include "effects.h"
#include "sfx.h"
#include "peripheral.h"

static const char *TAG = "STATE MACHINE";

const uint8_t num_set_pins[10] = {
    3, 4, 5, 6, 7, 41, 40, 39, 38, 37
};

struct Telephone_state_machine st_m = {
    .battery_v = 0.0f,
    .number = 107,
    .state = STATE_IDLE,
};


void send_status() {
    struct Status_msg msg = {
        .type = MSG_STATUS,

        .phoneNumber = st_m.number,
        .raw_battery = st_m.battery_v * 50,
        .state = st_m.state,
    };

    udp_client_send_packet(&msg, sizeof(msg));
}

void send_end_call() {
    uint8_t msg = MSG_END;

    udp_client_send_packet(&msg, sizeof(msg));
}

void send_call(struct Call_msg msg) {
    udp_client_send_packet(&msg, sizeof(msg));
}

void send_accept() {
    uint8_t msg = MSG_ACCEPT;

    udp_client_send_packet(&msg, sizeof(msg));
}

void send_audio(struct Audio_msg *msg) {
    // ESP_LOGI(TAG, "Sending Audio of size: %d", sizeof(*msg));
    udp_client_send_packet(msg, sizeof(*msg));
}

void set_state(phone_state_t state) {
    st_m.state = state;
    st_m.battery_v = read_battery_voltage();
    send_status();
}

void read_number() {
    uint64_t pin_bit_mask = 0;

    for(int i = 0; i < sizeof(num_set_pins); i++) {
        pin_bit_mask |= BIT64(num_set_pins[i]);
    }

    gpio_config_t cfg = {
        .pin_bit_mask = pin_bit_mask,
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_ENABLE
    };

    ESP_ERROR_CHECK(gpio_config(&cfg));

    uint16_t number = 0;

    for(int i = 0; i < sizeof(num_set_pins); i++) {
        if(0 == gpio_get_level(num_set_pins[i])) number += (1 << i);
    }

    ESP_LOGI(TAG, "READING NUMBER: %d", number);

    st_m.number = number;
}

