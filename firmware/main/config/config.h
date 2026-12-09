#pragma once

#include "effects.h"

#define CONFIG_PATH "/spiffs/config.txt"

typedef struct {
    int config_version;

    /* Standby (handset down) indicator */
    enum effects_t standby_effect;
    struct Color_RGB standby_color;
    float standby_speed;
    int standby_brightness;     // 0-100, scales standby_color

    /* Audio */
    int default_volume;         // 0-100
    int mic_gain;               // dB, ES8374 accepts 0-23

    /* Calls */
    int ring_volume;            // 0-100, used while the ringtone plays
} device_config_t;

/**
 * @brief Load device configuration from a "key = value" text file.
 *
 * Compiled-in defaults are applied first, then every valid line overrides
 * them. Missing file, unknown keys and invalid values are logged and ignored.
 *
 * @param path Path to the config file (e.g. "/spiffs/config.txt").
 */
void config_load(const char *path);

/**
 * @brief Get the current configuration. Returns defaults if not loaded yet.
 */
const device_config_t *config_get(void);
