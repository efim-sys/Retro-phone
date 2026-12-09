#pragma once

#include "peripheral.h"

extern enum effects_t  default_effect;
extern void            *default_parameter; 

enum effects_t {
    EFFECT_NONE = 0,

    EFFECT_BREATHE,
    EFFECT_BREATHE_FOREVER,

    EFFECT_FLASH_ALL,

    EFFECT_RUN_TO,

    EFFECT_FLASH_DIGIT,

    EFFECT_FILL_CW,     // Stays forever

    EFFECT_RAINBOW_RUN  // Cyclic rainbow pixel with a dimming trace, stays forever
};

struct Color_RGB {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
};

struct Color_RGB_speed {
    struct Color_RGB color;
    float speed;
};

struct Color_RGB_digit {
    struct Color_RGB color;
    int digit;
};

struct Color_RGB_fill {
    struct Color_RGB color;
    float fill;     // 0-1
};

void setup_effects_processor(void);
void show_effect(enum effects_t effect, void *param);