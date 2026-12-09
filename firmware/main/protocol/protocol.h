#pragma once

#include "comms.h"

#include <stdint.h>
#include <stddef.h>

#define AUDIO_SIZE 1280


typedef enum {
    MSG_STATUS = 0x00,          // Tel -> Srv: phone status
    MSG_AUDIO = 0x01,           // Tel <-> Srv: audio data

    MSG_CALL = 0x10,            // Tel -> Srv: I want to call || Srv -> Tel: Incoming call
    // MSG_HANG_UP = 0x11,         // Tel -> Srv: I hanged up || Srv -> Tel: the target hanged up
    MSG_HOLD = 0x12,
    MSG_DIGIT = 0x13,           // Tel -> Srv: digit entered
    MSG_RINGING = 0x14,         // Tel -> Srv: I am ringing || Srv -> Tel: Ringing in progress... wait


    MSG_WRONG_NUM = 0x20,       // Srv -> Tel: Number does not exist
    MSG_BUSY = 0x21,            // Srv -> Tel: Target is talking right now
    MSG_UNAVAILABLE = 0x22,     // Srv -> Tel: Target is not available

    MSG_OK = 0x30,              // Srv -> Tel: acknowledge (1 byte)
    MSG_END = 0x31,             // Srv <-> Tel: end call  (1 byte)
    MSG_ACCEPT = 0x32,          // Srv <-> Tel: call was accepted (1 byte)
} msg_type_t;

typedef enum {
    STATE_DISCONNECTED = 0x00,
    STATE_IDLE = 0x10,             // Трубка лежит
    STATE_READY = 0x20,            // Трубка снята (возможно идет набор)
    STATE_TALKING = 0x30           // Сейчас разговаривает
} phone_state_t;

struct __attribute__((packed)) Status_msg {
    uint8_t type;           // ShouMustld be MSG_STATUS
    uint16_t phoneNumber;   // Number of this telephone
    uint8_t state;
    uint8_t raw_battery;    // Battery voltage * 50
};

struct __attribute__((packed)) Call_msg {
    uint8_t type;           // Must be MSG_CALL
    uint16_t phoneNumber;   // Number of telephone who calls
    uint8_t encryption;     // Zero for now
};

struct __attribute__((packed)) Audio_msg {
    uint8_t type;               // Must be MSG_AUDIO
    uint32_t timestamp;         // Sequence number of data packet (since the beginning of call)
    int16_t data[AUDIO_SIZE/2]; // Audio data (1280 bytes)
};


void setup_protocol();