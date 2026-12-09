#pragma once
#include "stdint.h"
#include "protocol.h"
#include <time.h>

typedef enum {
    CALL_NONE = 0,
    CALL_INCOMING = 1,
    CALL_OUTGOING = 2,
} call_type_t;

struct Telephone_state_machine {
    uint16_t number;
    phone_state_t state;
    float battery_v;
    call_type_t call_type;
    uint16_t target_number;
    bool handset_up;
    time_t last_comm_time;
};

extern struct Telephone_state_machine st_m;



void set_state(phone_state_t state);
void send_status();
void send_end_call();
void read_number();
void send_call(struct Call_msg msg);
void send_accept();
void send_audio(struct Audio_msg *msg);