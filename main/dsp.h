/**
 * @file dsp.h
 * @brief Digital Signal Processing module
 *
 * Provides beamforming, adaptive filtering, and output processing.
 * All DSP operations are encapsulated here for testability and reuse.
 */

#ifndef DSP_H
#define DSP_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize all DSP state
 *
 * Must be called once before any DSP processing.
 * Clears filter weights, delay buffers, and AGC state.
 */
void dsp_init(void);

/**
 * @brief Process a frame through the complete DSP pipeline
 *
 * Pipeline stages:
 * 1. Beamformer (delay-and-subtract)
 * 2. NLMS adaptive noise cancellation
 * 3. Noise gate
 * 4. Soft limiter
 * 5. AGC (Automatic Gain Control)
 *
 * @param front     Front microphone samples (toward speaker)
 * @param rear      Rear microphone samples (toward noise)
 * @param output    Output buffer (must be same size as inputs)
 * @param samples   Number of samples to process
 */
void dsp_process_frame(const int16_t *front, const int16_t *rear,
                       int16_t *output, int samples);

/**
 * @brief Convert INMP441 raw 32-bit sample to 16-bit PCM
 *
 * INMP441 outputs 24-bit data left-aligned in 32-bit word.
 * This function extracts and scales to 16-bit.
 *
 * @param raw   Raw 32-bit sample from I2S
 * @return      16-bit signed PCM sample
 */
int16_t dsp_inmp441_to_16bit(int32_t raw);

/**
 * @brief Get current AGC gain value (for debugging)
 *
 * @return Current AGC multiplier
 */
float dsp_get_agc_gain(void);

#endif // DSP_H
