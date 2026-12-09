#pragma once

#include "protocol.h"

extern struct Audio_msg incoming_audio[10];

extern bool call_accepted;

void setup_call_processor();
void call_notify();
void add_audio_packet(struct Audio_msg *msg);