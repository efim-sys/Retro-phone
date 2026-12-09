#include "config.h"

#include "esp_log.h"

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "CONFIG";

#define CONFIG_LINE_MAX 128

static device_config_t s_cfg;
static bool s_loaded = false;

static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) {
        s++;
    }
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) {
        end--;
    }
    *end = '\0';
    return s;
}

static void config_set_defaults(void)
{
    s_cfg = (device_config_t){
        .config_version     = 1,
        .standby_effect     = EFFECT_BREATHE_FOREVER,
        .standby_color      = { .red = 0xf2, .green = 0x12, .blue = 0xff },
        .standby_speed      = 0.025f,
        .standby_brightness = 100,
        .default_volume     = 85,
        .mic_gain           = 18,
        .ring_volume        = 85,
    };
}

static bool parse_int(const char *value, int *out)
{
    char *end = NULL;
    errno = 0;
    long parsed = strtol(value, &end, 0);
    if (errno != 0 || end == value || *end != '\0') {
        return false;
    }
    *out = (int)parsed;
    return true;
}

static bool parse_float(const char *value, float *out)
{
    char *end = NULL;
    errno = 0;
    float parsed = strtof(value, &end);
    if (errno != 0 || end == value || *end != '\0') {
        return false;
    }
    *out = parsed;
    return true;
}

static bool parse_rgb(const char *value, struct Color_RGB *out)
{
    const char *hex = value;
    if (*hex == '#') {
        hex++;
    }

    char *end = NULL;
    errno = 0;
    unsigned long parsed = strtoul(hex, &end, 16);
    if (errno != 0 || end == hex || *end != '\0' ||
        (end - hex) != 6 || parsed > 0xFFFFFFUL) {
        return false;
    }

    out->red   = (parsed >> 16) & 0xff;
    out->green = (parsed >> 8) & 0xff;
    out->blue  = parsed & 0xff;
    return true;
}

typedef struct {
    const char *name;
    enum effects_t effect;
} effect_name_t;

/* Only effects that can run forever make sense for the standby indicator
 * and all of them take a Color_RGB_speed parameter. */
static const effect_name_t s_standby_effects[] = {
    { "none",            EFFECT_NONE },
    { "breathe_forever", EFFECT_BREATHE_FOREVER },
    { "rainbow_run",     EFFECT_RAINBOW_RUN },
};

static bool parse_effect(const char *value, enum effects_t *out)
{
    for (size_t i = 0; i < sizeof(s_standby_effects) / sizeof(s_standby_effects[0]); i++) {
        if (strcmp(value, s_standby_effects[i].name) == 0) {
            *out = s_standby_effects[i].effect;
            return true;
        }
    }
    return false;
}

static void apply_int(const char *key, const char *value, int *dst, int min, int max)
{
    int parsed;
    if (!parse_int(value, &parsed)) {
        ESP_LOGW(TAG, "Invalid integer for '%s': \"%s\" (keeping %d)", key, value, *dst);
        return;
    }
    if (parsed < min || parsed > max) {
        int clamped = (parsed < min) ? min : max;
        ESP_LOGW(TAG, "'%s' out of range [%d, %d]: %d (clamped to %d)",
                 key, min, max, parsed, clamped);
        parsed = clamped;
    }
    *dst = parsed;
}

static void apply_float(const char *key, const char *value, float *dst, float min, float max)
{
    float parsed;
    if (!parse_float(value, &parsed)) {
        ESP_LOGW(TAG, "Invalid number for '%s': \"%s\" (keeping %.3f)", key, value, *dst);
        return;
    }
    if (parsed < min || parsed > max) {
        float clamped = (parsed < min) ? min : max;
        ESP_LOGW(TAG, "'%s' out of range [%.3f, %.3f]: %.3f (clamped to %.3f)",
                 key, min, max, parsed, clamped);
        parsed = clamped;
    }
    *dst = parsed;
}

void config_load(const char *path)
{
    config_set_defaults();
    s_loaded = true;

    FILE *f = fopen(path, "r");
    if (f == NULL) {
        ESP_LOGW(TAG, "Config %s not found, using defaults", path);
        return;
    }

    char line[CONFIG_LINE_MAX];
    int line_no = 0;

    while (fgets(line, sizeof(line), f)) {
        line_no++;

        /* A line without a newline that is not EOF was truncated: drain it. */
        if (strchr(line, '\n') == NULL && !feof(f)) {
            int c;
            while ((c = fgetc(f)) != '\n' && c != EOF) {
            }
            ESP_LOGW(TAG, "%s:%d: line too long, ignored", path, line_no);
            continue;
        }

        line[strcspn(line, "\r\n")] = '\0';

        char *text = trim(line);
        if (*text == '\0' || *text == '#') {
            continue;
        }

        char *eq = strchr(text, '=');
        if (eq == NULL) {
            ESP_LOGW(TAG, "%s:%d: expected key = value, ignored", path, line_no);
            continue;
        }

        *eq = '\0';
        char *key = trim(text);
        char *value = trim(eq + 1);

        /* Inline comment: '#' after whitespace. A leading '#' is kept so that
         * colors can be written either as "f212ff" or "#f212ff". */
        for (char *p = value; *p != '\0'; p++) {
            if (*p == '#' && p != value && isspace((unsigned char)p[-1])) {
                *p = '\0';
                break;
            }
        }
        value = trim(value);

        if (*key == '\0' || *value == '\0') {
            ESP_LOGW(TAG, "%s:%d: empty key or value, ignored", path, line_no);
            continue;
        }

        if (strcmp(key, "config_version") == 0) {
            if (!parse_int(value, &s_cfg.config_version)) {
                ESP_LOGW(TAG, "Invalid integer for 'config_version': \"%s\" (keeping %d)",
                         value, s_cfg.config_version);
            }
        }
        else if (strcmp(key, "standby_effect") == 0) {
            if (!parse_effect(value, &s_cfg.standby_effect)) {
                ESP_LOGW(TAG, "Unknown standby effect '%s' (expected none, "
                         "breathe_forever or rainbow_run), keeping previous value", value);
            }
        }
        else if (strcmp(key, "standby_color") == 0) {
            if (!parse_rgb(value, &s_cfg.standby_color)) {
                ESP_LOGW(TAG, "Invalid RGB '%s' for 'standby_color' (expected RRGGBB)", value);
            }
        }
        else if (strcmp(key, "standby_speed") == 0) {
            apply_float(key, value, &s_cfg.standby_speed, 0.0f, 10.0f);
        }
        else if (strcmp(key, "standby_brightness") == 0) {
            apply_int(key, value, &s_cfg.standby_brightness, 0, 100);
        }
        else if (strcmp(key, "default_volume") == 0) {
            apply_int(key, value, &s_cfg.default_volume, 0, 100);
        }
        else if (strcmp(key, "mic_gain") == 0) {
            apply_int(key, value, &s_cfg.mic_gain, 0, 23);
        }
        else if (strcmp(key, "ring_volume") == 0) {
            apply_int(key, value, &s_cfg.ring_volume, 0, 100);
        }
        else {
            ESP_LOGW(TAG, "%s:%d: unknown key '%s', ignored", path, line_no, key);
        }
    }

    fclose(f);

    if (s_cfg.config_version != 1) {
        ESP_LOGW(TAG, "Unsupported config_version %d (expected 1)", s_cfg.config_version);
    }

    ESP_LOGI(TAG, "Loaded config from %s (version %d)", path, s_cfg.config_version);
}

const device_config_t *config_get(void)
{
    if (!s_loaded) {
        config_set_defaults();
        s_loaded = true;
    }
    return &s_cfg;
}
