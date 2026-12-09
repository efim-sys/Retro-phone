#pragma once

#include "sfx.h"
#include "esp_err.h"
#include "driver/i2s_std.h"

extern i2s_chan_handle_t i2s_tx_handle;
extern i2s_chan_handle_t i2s_rx_handle; 

extern int default_volume;

esp_err_t setup_codec();

/* Class-D loudspeaker amplifier (ES8374 reg 0x1D bit4 / 0x1E bit7) */
void codec_speaker_enable(bool enable);

/* Enable/disable the I2S playback channel. State is cached, so the driver
 * call is only made when the requested state differs from the actual one. */
void codec_i2s_enable_tx(bool enable);

void set_volume(int vol);
