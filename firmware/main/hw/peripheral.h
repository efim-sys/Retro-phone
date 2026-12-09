#pragma once

#include <stdint.h>
#include "led_strip.h"
#include "as5600.h"

#define NEOPIXEL_LEDs 10

extern i2c_master_bus_handle_t i2c_bus_handle;
extern led_strip_handle_t neopixel;
extern as5600_handle_t    encoder;

void init_peripheral(void);

void set_neopixel_pwr(uint32_t level);  // Set neopixels on/off
void set_encoder_pwr (uint32_t level);  // Set encoder on/off

void  init_battery_adc(void);
float read_battery_voltage(void);