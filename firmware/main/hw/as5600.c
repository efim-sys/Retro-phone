#include "as5600.h"

#include <stdlib.h>
#include "esp_log.h"

#define AS5600_REG_RAW_ANGLE 0x0C
#define AS5600_REG_ANGLE     0x0E

struct as5600_dev_t {
    i2c_master_dev_handle_t dev;
};

as5600_handle_t as5600_new(i2c_master_bus_handle_t bus, uint8_t addr)
{
    if (bus == NULL) {
        return NULL;
    }
    as5600_handle_t h = calloc(1, sizeof(*h));
    if (h == NULL) {
        return NULL;
    }
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 100000,
    };
    if (i2c_master_bus_add_device(bus, &cfg, &h->dev) != ESP_OK) {
        free(h);
        return NULL;
    }
    return h;
}

static esp_err_t as5600_read_reg(as5600_handle_t dev, uint8_t reg, uint16_t *val)
{
    uint8_t buf[2];
    esp_err_t ret = i2c_master_transmit_receive(dev->dev, &reg, 1, buf, 2, -1);
    if (ret != ESP_OK) {
        return ret;
    }
    *val = ((uint16_t)buf[0] << 8) | buf[1];
    return ESP_OK;
}

esp_err_t as5600_read_raw(as5600_handle_t dev, uint16_t *raw)
{
    uint16_t v;
    esp_err_t ret = as5600_read_reg(dev, AS5600_REG_ANGLE, &v);
    if (ret != ESP_OK) {
        return ret;
    }
    *raw = v & 0x3FFF;
    return ESP_OK;
}

#define AS5600_I2C_ADDR         0x36   // 7-битный адрес AS5600
#define AS5600_REG_STATUS       0x0B   // Адрес регистра статуса

// Битовые маски согласно даташиту AS5600
#define AS5600_BIT_MH           (1 << 3) // Магнит в норме
#define AS5600_BIT_ML           (1 << 4) // Магнит слишком сильный
#define AS5600_BIT_MD           (1 << 5) // Магнит слишком слабый

static const char *TAG = "AS5600_STATUS";

// Функция проверки состояния магнита
esp_err_t as5600_check_magnet_status(as5600_handle_t dev)
{
    uint8_t status_reg = 0;
    
    // 1. Читаем 1 байт из регистра STATUS (0x0B)
    esp_err_t ret = i2c_master_transmit_receive(dev->dev, 
                                                (uint8_t[]){AS5600_REG_STATUS}, 1, 
                                                &status_reg, 1, 
                                                -1);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Ошибка чтения шины I2C: %s", esp_err_to_name(ret));
        return ret;
    }

    // 2. Анализируем биты
    if (status_reg & AS5600_BIT_ML) {
        ESP_LOGW(TAG, "⚠️ Предупреждение: Магнит СЛИШКОМ СЛАБЫЙ или отсутствует! (ML=1)");
    } 
    
    if (status_reg & AS5600_BIT_MH) {
        ESP_LOGW(TAG, "⚠️ Предупреждение: Магнит СЛИШКОМ СИЛЬНЫЙ (слишком близко)! (MH=1)");
    }

    if (status_reg & AS5600_BIT_MD) {
        ESP_LOGI(TAG, "✅ Магнит обнаружен и работает корректно. (MD=1)");
    } else {
        ESP_LOGE(TAG, "❌ Ошибка: Валидный магнит не найден в поле видимости датчика.");
    }

    return ESP_OK;
}