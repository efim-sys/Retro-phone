#pragma once


#include "stdint.h"
#include "stdio.h"

typedef struct {
    uint32_t length;
    FILE *file;
} audio_sample_t;

enum {
    SAMPLE_NONE = 0,        // Used for immediate playback stop
    SAMPLE_CLICK = 1,
    SAMPLE_WELCOME,
    SAMPLE_BYE,
    SAMPLE_RINGTONE
};

extern audio_sample_t default_samples[5];

audio_sample_t sample_from_wav(const char *filename);

void init_default_samples();

void setup_sfx_processor();
void play_sample(uint8_t sample_id, bool loop);