#include "effects.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <esp_err.h>
#include "math.h"

const char *TAG = "EFFECTS";


enum effects_t  default_effect = EFFECT_NONE;
void            *default_parameter = NULL; 

enum effects_t  current_effect = EFFECT_NONE;
void            *effect_parameter = NULL; 
bool            effect_change = false;

void set_effect(enum effects_t effect, void *param) {
    if(effect_parameter != default_parameter) free(effect_parameter);
    effect_parameter = param;

    current_effect = effect;
}

// parameter: NULL
bool shader_none(uint32_t frame, const void* parameter) {
    led_strip_clear(neopixel);
    set_effect(default_effect, default_parameter);
    return true;
}

// parameter: struct Color_RGB_speed
bool shader_breathe(uint32_t frame, const void* parameter) {
    const struct Color_RGB_speed *p = parameter;
    float brightness = cosf(p->speed * (float) frame);

    if(brightness <= 0.0f) {
        led_strip_clear(neopixel);
        set_effect(default_effect, default_parameter);
        return true;
    }

    uint8_t red     = p->color.red      * brightness;
    uint8_t green   = p->color.green    * brightness;
    uint8_t blue    = p->color.blue     * brightness;

    for(int i = 0; i < NEOPIXEL_LEDs; i++) {
        led_strip_set_pixel(neopixel, i, red, green, blue);
    }
    led_strip_refresh(neopixel);

    return false;
}

// parameter: struct Color_RGB_speed
bool shader_breathe_forever(uint32_t frame, const void* parameter) {
    const struct Color_RGB_speed *p = parameter;
    float brightness = 0.5f - 0.5f * cosf(p->speed * (float) frame);

    // ESP_LOGI(TAG, "frame = %u", frame);

    uint8_t red     = p->color.red      * brightness;
    uint8_t green   = p->color.green    * brightness;
    uint8_t blue    = p->color.blue     * brightness;

    for(int i = 0; i < NEOPIXEL_LEDs; i++) {
        led_strip_set_pixel(neopixel, i, red, green, blue);
    }
    led_strip_refresh(neopixel);

    return false;
}

// parameter: struct Color_RGB
bool shader_flash_all(uint32_t frame, const void* parameter) {
    if(frame > 10) {
        led_strip_clear(neopixel);
        set_effect(default_effect, default_parameter);
        return true;
    }

    const struct Color_RGB *p = parameter;
    for(int i = 0; i < NEOPIXEL_LEDs; i++) {
        led_strip_set_pixel(neopixel, i, p->red, p->green, p->blue);
    }
    led_strip_refresh(neopixel);

    return true;
}

// parameter: struct Color_RGB_digit
bool shader_run_to(uint32_t frame, const void* parameter) {
    return true;
}

// parameter: struct Color_RGB_digit
bool shader_flash_digit(uint32_t frame, const void* parameter) {
    if(frame > 10) {
        led_strip_clear(neopixel);
        set_effect(default_effect, default_parameter);
        return true;
    }
    if(frame == 0) led_strip_clear(neopixel);

    const struct Color_RGB_digit *p = parameter;
    
    led_strip_set_pixel(neopixel, p->digit, p->color.red, p->color.green, p->color.blue);
    led_strip_refresh(neopixel);

    return false;
}

// parameter: struct Color_RGB_fill
bool shader_fill_cw(uint32_t frame, const void* parameter) {
    if(frame == 0) led_strip_clear(neopixel);

    const struct Color_RGB_fill *p = parameter;

    float grad = p->fill * 10.0f;

    for(int i = 0; i < NEOPIXEL_LEDs; i++) {
        float bright = (grad <= 1.0f) ? grad : 1.0f;
        led_strip_set_pixel(neopixel, i, bright * p->color.red, bright * p->color.green, bright * p->color.blue);

        grad -= 1.0f;
        if(grad < 0.0f) grad = 0.0f;
    }
    
    led_strip_refresh(neopixel);

    return false;
}

/* Convert an RGB color (0-255 per channel) to HSV
 * (hue in 0..1, saturation and value in 0..1). */
static void rgb_to_hsv(const struct Color_RGB *rgb, float *h, float *s, float *v) {
    float r = rgb->red   / 255.0f;
    float g = rgb->green / 255.0f;
    float b = rgb->blue  / 255.0f;

    float max = fmaxf(r, fmaxf(g, b));
    float min = fminf(r, fminf(g, b));
    float delta = max - min;

    *v = max;
    *s = (max > 0.0f) ? (delta / max) : 0.0f;

    if(delta <= 0.0f) {
        *h = 0.0f;
    } else if(max == r) {
        *h = fmodf((g - b) / delta, 6.0f);
    } else if(max == g) {
        *h = (b - r) / delta + 2.0f;
    } else {
        *h = (r - g) / delta + 4.0f;
    }

    *h /= 6.0f;
    if(*h < 0.0f) *h += 1.0f;
}

/* Convert HSV (hue in 0..1, saturation and value in 0..1) back to RGB. */
static void hsv_to_rgb(float h, float s, float v, uint8_t *r, uint8_t *g, uint8_t *b) {
    h = fmodf(h, 1.0f);
    if(h < 0.0f) h += 1.0f;

    float c = v * s;
    float x = c * (1.0f - fabsf(fmodf(h * 6.0f, 2.0f) - 1.0f));
    float m = v - c;

    float rf, gf, bf;
    switch((int)(h * 6.0f)) {
        case 0:  rf = c; gf = x; bf = 0; break;
        case 1:  rf = x; gf = c; bf = 0; break;
        case 2:  rf = 0; gf = c; bf = x; break;
        case 3:  rf = 0; gf = x; bf = c; break;
        case 4:  rf = x; gf = 0; bf = c; break;
        default: rf = c; gf = 0; bf = x; break;
    }

    *r = (uint8_t)((rf + m) * 255.0f + 0.5f);
    *g = (uint8_t)((gf + m) * 255.0f + 0.5f);
    *b = (uint8_t)((bf + m) * 255.0f + 0.5f);
}

// parameter: struct Color_RGB_speed
bool shader_rainbow_run(uint32_t frame, const void* parameter) {
    const int   RAINBOW_TRACE_LEN = 4;      // number of dimming trail LEDs behind the head
    const float RAINBOW_HUE_SPEED = 0.01f;  // hue change per frame (1.0 = full 360 degrees)

    const struct Color_RGB_speed *p = parameter;

    /* Hue advances with time; saturation and value come from the start color. */
    float hue, sat, val;
    rgb_to_hsv(&p->color, &hue, &sat, &val);
    hue = fmodf(hue + RAINBOW_HUE_SPEED * (float) frame, 1.0f);
    if(hue < 0.0f) hue += 1.0f;

    uint8_t red, green, blue;
    hsv_to_rgb(hue, sat, val, &red, &green, &blue);

    /* The head runs up through the LED indices and wraps around. */
    int head = (int)(p->speed * (float) frame) % NEOPIXEL_LEDs;
    if(head < 0) head += NEOPIXEL_LEDs;

    led_strip_clear(neopixel);
    led_strip_set_pixel(neopixel, head, red, green, blue);

    /* Dimming trace behind the head, wrapping around cyclically. */
    for(int t = 1; t <= RAINBOW_TRACE_LEN; t++) {
        int index = head - t;
        if(index < 0) index += NEOPIXEL_LEDs;

        float dim = (float)(RAINBOW_TRACE_LEN - t + 1) / (float)(RAINBOW_TRACE_LEN + 1);
        led_strip_set_pixel(neopixel, index, red * dim, green * dim, blue * dim);
    }

    led_strip_refresh(neopixel);

    return false;
}


bool (*shader [8])(uint32_t frame, const void* parameter) = {
    shader_none,
    shader_breathe,
    shader_breathe_forever,
    shader_flash_all,
    shader_run_to,
    shader_flash_digit,
    shader_fill_cw,
    shader_rainbow_run
};

TaskHandle_t efp_handle = NULL;

void show_effect(enum effects_t effect, void *param) {
    set_effect(effect, param);

    effect_change = true;

    ESP_LOGI(TAG, "Registering effect: %d", (int) effect);

    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    if(!efp_handle) return;
    vTaskNotifyGiveFromISR(efp_handle, &xHigherPriorityTaskWoken);

    if (xHigherPriorityTaskWoken) {
        portYIELD_FROM_ISR();
    }
}

void effects_processor(void *p) {
    while(true) {
        ulTaskNotifyTake(1, pdMS_TO_TICKS(1000));
        effect_change = false;
        // ESP_LOGI(TAG, "Task notified!");

        uint32_t frame = 0;
        
        while(!effect_change) {
            effect_change |= shader[current_effect](frame, effect_parameter);
            frame++;
            vTaskDelay(pdMS_TO_TICKS(1000/50));    // ~ 50 FPS
        }
    }
}

void setup_effects_processor() {
    xTaskCreate(effects_processor, "effects", 2048, NULL, 4, &efp_handle);
}