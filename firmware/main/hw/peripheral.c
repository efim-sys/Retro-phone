#include "peripheral.h"

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_spiffs.h"
#include "esp_log.h"
#include "pinout.h"
#include "as5600.h"

static const char *TAG = "peripheral";

#define ENCODER_DIRECTION 0

i2c_master_bus_handle_t     i2c_bus_handle  = NULL;

led_strip_handle_t          neopixel        = NULL;
as5600_handle_t             encoder         = NULL;

// ###################################################

void init_gpio_neopixel_pwr() {
    gpio_config(& (gpio_config_t) {
        .pin_bit_mask = BIT64(PIN_NEOPIXEL_PWR),
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_DEF_OUTPUT,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_DISABLE
    });
}


void init_neopixel(void)
{
    led_strip_config_t strip_config = {
        .strip_gpio_num = PIN_NEOPIXEL_DATA,
        .max_leds = NEOPIXEL_LEDs,
    };

    led_strip_spi_config_t spi_config = {
        .clk_src = SPI_CLK_SRC_DEFAULT,
        .spi_bus = SPI2_HOST,
        .flags.with_dma = true,
    };
    ESP_ERROR_CHECK(led_strip_new_spi_device(&strip_config, &spi_config, &neopixel));

    led_strip_clear(neopixel);
}

void set_neopixel_pwr(uint32_t level) {
    gpio_set_level(PIN_NEOPIXEL_PWR, level);
}

// ###############################################

void init_i2c_bus(void) {
    i2c_master_bus_config_t i2c_mst_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_I2C_SDA,
        .scl_io_num = PIN_I2C_SCL,

        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_mst_cfg, &i2c_bus_handle));
}

// ###############################################

void init_gpio_encoder(void) {
    gpio_config(& (gpio_config_t) {
        .pin_bit_mask = BIT64(PIN_ENCODER_PWR) | BIT64(PIN_ENCODER_DIR),
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_DEF_OUTPUT,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_DISABLE
    });

    gpio_set_level(PIN_ENCODER_DIR, ENCODER_DIRECTION);
}

void set_encoder_pwr(uint32_t level) {
    gpio_set_level(PIN_ENCODER_PWR, level);
}

void init_encoder(void) {
    encoder = as5600_new(i2c_bus_handle, AS5600_I2C_ADDR);

    assert(encoder);
}

// ###############################################

void init_handset_det() {
    gpio_config(& (gpio_config_t) {
        .pin_bit_mask = BIT64(PIN_HANDSET_DET),
        .intr_type = GPIO_INTR_ANYEDGE,
        .mode = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_ENABLE
    });

    gpio_install_isr_service(0); 
}

// ###############################################

void init_spiffs() {
    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = "storage",
        .max_files = 5,
        .format_if_mount_failed = true,
    };
    esp_err_t ret = esp_vfs_spiffs_register(&conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "[wav] Failed to mount SPIFFS (%s)", esp_err_to_name(ret));
        abort();
    }
}

#include <stdio.h>
#include <sys/types.h>  // Добавлено: нужно для некоторых типов VFS
#include <dirent.h>     // Изменено: в ESP-IDF путь именно такой, без "sys/"
#include <sys/stat.h>   // Оставляем для функции stat()

void list_spiffs_files(void) 
{
    const char *base_path = "/spiffs";
    DIR *dir = opendir(base_path);

    if (dir == NULL) {
        printf("Ошибка: Не удалось открыть директорию %s\n", base_path);
        return;
    }

    printf("\n--- Список файлов в %s ---\n", base_path);
    
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        // Формируем полный путь к файлу для получения его размера
        char full_path[300];
        snprintf(full_path, sizeof(full_path), "%s/%s", base_path, entry->d_name);

        // Получаем метаданные файла (размер)
        struct stat entry_stat;
        if (stat(full_path, &entry_stat) == 0) {
            printf("Имя: %-25s | Размер: %ld байт\n", entry->d_name, entry_stat.st_size);
        } else {
            printf("Имя: %-25s | (Не удалось узнать размер)\n", entry->d_name);
        }
    }

    printf("--------------------------------\n\n");
    closedir(dir);
}

// ###############################################

void init_gpio_battery_adc(void) {
    gpio_config(& (gpio_config_t) {
        .pin_bit_mask = BIT64(PIN_BATV_EN),
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_DEF_OUTPUT,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_DISABLE
    });
    gpio_set_level(PIN_BATV_EN, 0);

    gpio_config(& (gpio_config_t) {
        .pin_bit_mask = BIT64(PIN_BATV_SENS),
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_DISABLE
    });
}

void init_control_gpio(void) {
    // Very important to init ES_ADDR at startup
    gpio_set_direction(PIN_ES8374_ADDR, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_ES8374_ADDR, 0);


    init_gpio_neopixel_pwr();
    set_neopixel_pwr(0);

    init_gpio_encoder();
    set_encoder_pwr(0);

    init_handset_det();

    init_gpio_battery_adc();
}




static adc_oneshot_unit_handle_t adc2_handle;
static adc_cali_handle_t adc2_cali_handle;

void init_battery_adc(void) {
    adc_oneshot_unit_init_cfg_t init_cfg = {
        .unit_id = ADC_UNIT_2,
    };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_cfg, &adc2_handle));

    adc_oneshot_chan_cfg_t config = {
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .atten = ADC_ATTEN_DB_12,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc2_handle, ADC_CHANNEL_2, &config));

    adc_cali_line_fitting_config_t cali_config = {
        .unit_id = ADC_UNIT_2,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_line_fitting(&cali_config, &adc2_cali_handle) != ESP_OK) {
        adc2_cali_handle = NULL;
        ESP_LOGW(TAG, "ADC calibration failed, using raw reading");
    }
}

float read_battery_voltage(void) {
    int raw = 0;
    gpio_set_level(PIN_BATV_EN, 1);
    esp_rom_delay_us(10);
    adc_oneshot_read(adc2_handle, ADC_CHANNEL_2, &raw);
    gpio_set_level(PIN_BATV_EN, 0);

    int voltage_mv;
    if (adc2_cali_handle) {
        adc_cali_raw_to_voltage(adc2_cali_handle, raw, &voltage_mv);
        return voltage_mv * 2.0f / 1000.0f;
    }
    return raw * 3.3f / 4095.0f * 2.0f;
}

void init_peripheral(void) {
    init_control_gpio();

    init_battery_adc();

    init_neopixel();

    init_i2c_bus();

    // vTaskDelay(pdMS_TO_TICKS(50)); 

    init_encoder();

    init_spiffs();
    list_spiffs_files();
}