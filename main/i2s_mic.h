/**
 * @file i2s_mic.h
 * @brief I2S Microphone interface
 *
 * Handles initialization and reading of dual INMP441 microphones.
 */

#ifndef I2S_MIC_H
#define I2S_MIC_H

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

/**
 * @brief Initialize I2S for dual INMP441 microphones
 *
 * Configures I2S in stereo mode to capture both front and rear mics.
 * Front mic: L/R pin = GND (Left channel)
 * Rear mic:  L/R pin = VDD (Right channel)
 *
 * @return ESP_OK on success
 */
esp_err_t i2s_mic_init(void);

/**
 * @brief Read a stereo frame from the microphones
 *
 * Reads interleaved stereo data [L0, R0, L1, R1, ...]
 * where L = front mic, R = rear mic.
 *
 * @param buffer        Output buffer for 32-bit stereo samples
 * @param buffer_size   Size of buffer in bytes
 * @param bytes_read    Actual bytes read (output)
 * @param timeout_ms    Read timeout in milliseconds
 * @return ESP_OK on success
 */
esp_err_t i2s_mic_read(int32_t *buffer, size_t buffer_size, size_t *bytes_read,
                       uint32_t timeout_ms);

/**
 * @brief Deinitialize I2S
 */
void i2s_mic_deinit(void);

#endif // I2S_MIC_H
