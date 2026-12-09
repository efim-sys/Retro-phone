#include "codec.h"

#include "driver/i2s_std.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"
#include "esp_system.h"
#include "esp_codec_dev_defaults.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_vol.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "peripheral.h"
#include "pinout.h"
#include "sfx.h"
#include "config.h"

#define SAMPLE_RATE     16000
#define MCLK_MULTIPLE   (256) 

/* ES8374 speaker path registers:
 *  0x1D bit4 = SPKOUT drive mute, bits[1:0] = drive strength
 *  0x1E bit7 = Class-D amplifier enable */
#define ES8374_REG_SPK_MUTE   0x1D
#define ES8374_REG_CLASS_D    0x1E

static const char *TAG = "CODEC";

i2s_chan_handle_t i2s_tx_handle = NULL;
i2s_chan_handle_t i2s_rx_handle = NULL;
static esp_codec_dev_handle_t codec_handle = NULL;
int default_volume = 85;
static int current_volume = 85;

/* Cached hardware states so the codec is only touched over I2C when the
 * requested state actually differs from the current one. */
static bool s_speaker_enabled = true;
static bool s_i2s_tx_enabled = false;

static esp_err_t es8374_codec_init(void) {
    int devices_found = 0;
     for (uint8_t i = 0; i < 128; i++) {
        if (i % 16 == 0) {
            printf("%02x: ", i); // Печатаем номер строки таблицы
        }

        // Пропускаем зарезервированные адреса (0x00-0x02 и 0x78-0x7F)
        if (i < 0x03 || i > 0x77) {
            printf("   ");
            continue;
        }

        // 2. Аппаратный опрос (проба) адреса
        // Функция посылает сигнал старта и адрес, ожидая ответа ACK за 50 мс
        esp_err_t ret = i2c_master_probe(i2c_bus_handle, i, 50);

        if (ret == ESP_OK) {
            // Устройство ответило! Выводим его адрес на экран
            printf("%02x ", i);
            devices_found++;
        } else if (ret == ESP_ERR_NOT_FOUND) {
            // Устройства нет на этом адресе, выводим прочерк
            printf("-- ");
        } else {
            // Ошибка самой шины (например, КЗ на линии)
            printf("E  "); 
        }

        if ((i + 1) % 16 == 0) {
            printf("\n"); // Перенос строки каждые 16 адресов
        }
    }

    /* Create control interface with I2C bus handle */
    audio_codec_i2c_cfg_t i2c_cfg = {
        .port = I2C_NUM_0,
        .addr = ES8374_CODEC_DEFAULT_ADDR,
        .bus_handle = i2c_bus_handle,
    };
    const audio_codec_ctrl_if_t *ctrl_if = audio_codec_new_i2c_ctrl(&i2c_cfg);
    assert(ctrl_if);

    /* Create data interface with I2S bus handle */
    audio_codec_i2s_cfg_t i2s_cfg = {
        .port = I2S_NUM_0,
        .rx_handle = i2s_rx_handle,
        .tx_handle = i2s_tx_handle,
    };
    const audio_codec_data_if_t *data_if = audio_codec_new_i2s_data(&i2s_cfg);
    assert(data_if);

    /* Create ES8374 interface handle */
    const audio_codec_gpio_if_t *gpio_if = audio_codec_new_gpio();
    assert(gpio_if);
    es8374_codec_cfg_t es8374_cfg = {
        .ctrl_if = ctrl_if,
        .gpio_if = gpio_if,
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_BOTH,
        .master_mode = false,
        .pa_pin = -1,
        .pa_reverted = false,
    };
    const audio_codec_if_t *es8374_if = es8374_codec_new(&es8374_cfg);
    assert(es8374_if);

    

    /* Create the top codec handle with ES8374 interface handle and data interface */
    esp_codec_dev_cfg_t dev_cfg = {
        .dev_type = ESP_CODEC_DEV_TYPE_IN_OUT,
        .codec_if = es8374_if,
        .data_if = data_if,
    };
    codec_handle = esp_codec_dev_new(&dev_cfg);
    assert(codec_handle);

    /* Specify the sample configurations and open the device */
    esp_codec_dev_sample_info_t sample_cfg = {
        .bits_per_sample = I2S_DATA_BIT_WIDTH_16BIT,
        .channel = 1,
        .channel_mask = 0x03,
        .sample_rate = SAMPLE_RATE,
    };
    if (esp_codec_dev_open(codec_handle, &sample_cfg) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "Open codec device failed");
        return ESP_FAIL;
    }

    /* The ES8374 driver hardcodes LIN1 in reg 0x21 (0x14 = LIN1 + D2SE).
     * 0x24 = LIN2/RIN2 (bit 5) + D2SE (bit 2). */
    int adc_in_reg = 0;
    if (esp_codec_dev_read_reg(codec_handle, 0x21, &adc_in_reg) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "read codec reg 0x21 failed");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "ADC input reg 0x21 = 0x%02X, switching to LIN2/RIN2", adc_in_reg);
    if (esp_codec_dev_write_reg(codec_handle, 0x21, 0x24) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "set ADC input LIN2/RIN2 failed");
        return ESP_FAIL;
    }

    // /* Enable the ES8374 hardware ALC (noise gate + auto level control) */
    // ESP_LOGI(TAG, "enabling ES8374 ALC");
    // if (esp_codec_dev_write_reg(codec_handle, 0x28, 0x70) != ESP_CODEC_DEV_OK ||
    //     esp_codec_dev_write_reg(codec_handle, 0x26, 0x4E) != ESP_CODEC_DEV_OK ||
    //     esp_codec_dev_write_reg(codec_handle, 0x27, 0x10) != ESP_CODEC_DEV_OK ||
    //     esp_codec_dev_write_reg(codec_handle, 0x29, 0x00) != ESP_CODEC_DEV_OK ||
    //     esp_codec_dev_write_reg(codec_handle, 0x2B, 0x00) != ESP_CODEC_DEV_OK) {
    //     ESP_LOGE(TAG, "set ES8374 ALC failed");
    //     return ESP_FAIL;
    // }

    /* Set the initial volume and gain */
    if (esp_codec_dev_set_out_vol(codec_handle, current_volume) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "set output volume failed");
        return ESP_FAIL;
    }

    
    if (esp_codec_dev_set_in_gain(codec_handle, config_get()->mic_gain) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "set input gain failed");
        return ESP_FAIL;
    }

    return ESP_OK;
}

static esp_err_t i2s_driver_init(void) {
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.auto_clear = true; // Auto clear the legacy data in the DMA buffer
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &i2s_tx_handle, &i2s_rx_handle));
    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = PIN_I2S_MCK_IO,
            .bclk = PIN_I2S_BCK_IO,
            .ws = PIN_I2S_WS_IO,
            .dout = PIN_I2S_DO_IO,
            .din = PIN_I2S_DI_IO,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    std_cfg.clk_cfg.mclk_multiple = MCLK_MULTIPLE;

    ESP_ERROR_CHECK(i2s_channel_init_std_mode(i2s_tx_handle, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(i2s_rx_handle, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(i2s_tx_handle));
    ESP_ERROR_CHECK(i2s_channel_enable(i2s_rx_handle));
    s_i2s_tx_enabled = true;
    return ESP_OK;
}

#define EXAMPLE_RECV_BUF_SIZE   (2400)

static const char err_reason[][30] = {"input param is invalid",
                                      "operation timeout"
                                     };

static void i2s_echo(void *args)
{   

    vTaskDelay(pdMS_TO_TICKS(20));

    int *mic_data = malloc(EXAMPLE_RECV_BUF_SIZE);
    if (!mic_data) {
        ESP_LOGE(TAG, "[echo] No memory for read data buffer");
        abort();
    }
    esp_err_t ret = ESP_OK;
    size_t bytes_read = 0;
    size_t bytes_write = 0;
    ESP_LOGI(TAG, "[echo] Echo start");

    while (1) {
        memset(mic_data, 0, EXAMPLE_RECV_BUF_SIZE);
        /* Read sample data from mic */
        ret = i2s_channel_read(i2s_rx_handle, mic_data, EXAMPLE_RECV_BUF_SIZE, &bytes_read, 1000);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "[echo] i2s read failed, %s", err_reason[ret == ESP_ERR_TIMEOUT]);
            abort();
        }

        /* Write sample data to earphone */
        ret = i2s_channel_write(i2s_tx_handle, mic_data, EXAMPLE_RECV_BUF_SIZE, &bytes_write, 1000);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "[echo] i2s write failed, %s", err_reason[ret == ESP_ERR_TIMEOUT]);
            abort();
        }
        if (bytes_read != bytes_write) {
            ESP_LOGW(TAG, "[echo] %d bytes read but only %d bytes are written", bytes_read, bytes_write);
        }
    }
    vTaskDelete(NULL);
}


esp_err_t setup_codec() {
    /* Apply audio settings from the device config before the codec is opened. */
    const device_config_t *cfg = config_get();
    default_volume = cfg->default_volume;
    current_volume = default_volume;

    esp_err_t e = ESP_OK;
    if((e=i2s_driver_init()) != ESP_OK) return e;
    if((e=es8374_codec_init()) != ESP_OK) return e;
    
    return e;

    // xTaskCreate(i2s_echo, "echo", 16384, NULL, 5, NULL);
}

/* Mute before powering the amp down (and unmute after power up) so the
 * speaker never pops. Mirrors es8374_stop()/es8374_start() in esp_codec_dev:
 * off -> 0x1D=0x12, 0x1E bit7=0; on -> 0x1E bit7=1, 0x1D drive bits restored. */
void codec_speaker_enable(bool enable) {
    int reg = 0;
    if (codec_handle == NULL) {
        return;
    }
    // if (s_speaker_enabled == enable) {
    //     return;
    // }
    // s_speaker_enabled = enable;

    if (!enable) {
        if (esp_codec_dev_read_reg(codec_handle, ES8374_REG_SPK_MUTE, &reg) == ESP_CODEC_DEV_OK) {
            esp_codec_dev_write_reg(codec_handle, ES8374_REG_SPK_MUTE, reg | 0x10);   // mute SPKOUT drive
        }
        if (esp_codec_dev_read_reg(codec_handle, ES8374_REG_CLASS_D, &reg) == ESP_CODEC_DEV_OK) {
            esp_codec_dev_write_reg(codec_handle, ES8374_REG_CLASS_D, reg & ~0x80);   // Class-D off
        }
        ESP_LOGI(TAG, "Class-D amplifier disabled");
    } else {
        if (esp_codec_dev_read_reg(codec_handle, ES8374_REG_CLASS_D, &reg) == ESP_CODEC_DEV_OK) {
            esp_codec_dev_write_reg(codec_handle, ES8374_REG_CLASS_D, reg | 0x80);    // Class-D on
        }
        if (esp_codec_dev_read_reg(codec_handle, ES8374_REG_SPK_MUTE, &reg) == ESP_CODEC_DEV_OK) {
            esp_codec_dev_write_reg(codec_handle, ES8374_REG_SPK_MUTE, reg & ~0x10);  // un-mute SPKOUT drive
        }
        ESP_LOGI(TAG, "Class-D amplifier enabled");
    }
}

void codec_i2s_enable_tx(bool enable) {
    if (i2s_tx_handle == NULL) {
        return;
    }
    if (s_i2s_tx_enabled == enable) {
        return;
    }

    esp_err_t ret = enable ? i2s_channel_enable(i2s_tx_handle)
                           : i2s_channel_disable(i2s_tx_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "failed to %s I2S playback channel: %s",
                 enable ? "enable" : "disable", esp_err_to_name(ret));
        return;
    }
    s_i2s_tx_enabled = enable;
    ESP_LOGI(TAG, "I2S playback channel %s", enable ? "enabled" : "disabled");
}

void set_volume(int vol) {
    if(current_volume == vol) return;

    if(vol < 0) {
        ESP_LOGW(TAG, "Set volume less than 0");
        vol = 0;
    }
    else if(vol > 100) {
        ESP_LOGW(TAG, "Set volume over 100");
        vol = 100;
    }

    current_volume = vol;

    if (esp_codec_dev_set_out_vol(codec_handle, current_volume) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "set output volume failed");
        return;
    }
}