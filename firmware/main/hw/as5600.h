#pragma once

#include <stdint.h>
#include <esp_err.h>
#include "driver/i2c_master.h"

#define AS5600_I2C_ADDR 0x36
#define AS5600_RES_12BIT     4096

typedef struct as5600_dev_t *as5600_handle_t;

as5600_handle_t as5600_new(i2c_master_bus_handle_t bus, uint8_t addr);
esp_err_t as5600_read_raw(as5600_handle_t dev, uint16_t *raw);

esp_err_t as5600_check_magnet_status(as5600_handle_t dev);