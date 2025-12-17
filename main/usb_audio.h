/**
 * @file usb_audio.h
 * @brief USB Audio Class interface
 *
 * Handles USB Audio Device initialization and callbacks.
 */

#ifndef USB_AUDIO_H
#define USB_AUDIO_H

#include "esp_err.h"

/**
 * @brief Initialize USB Audio Class device
 *
 * Sets up USB as a microphone device.
 *
 * @return ESP_OK on success
 */
esp_err_t usb_audio_init(void);

/**
 * @brief Start USB audio streaming
 *
 * Call after usb_audio_init() and i2s_mic_init().
 * This function blocks and handles USB callbacks.
 */
void usb_audio_start(void);

/**
 * @brief Get callback statistics
 *
 * @param callback_count    Number of callbacks processed (output)
 * @param bytes_sent        Total bytes sent to host (output)
 */
void usb_audio_get_stats(uint32_t *callback_count, uint32_t *bytes_sent);

#endif // USB_AUDIO_H
