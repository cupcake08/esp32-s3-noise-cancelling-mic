/**
 * @file fft_processing.h
 * @brief FFT-based audio processing module
 *
 * Provides spectral subtraction for noise reduction using ESP-DSP FFT.
 */

#ifndef FFT_PROCESSING_H
#define FFT_PROCESSING_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize FFT processing
 *
 * Allocates buffers and initializes FFT coefficients.
 * Must be called before any FFT processing.
 *
 * @return true on success, false on failure
 */
bool fft_init(void);

/**
 * @brief Update noise estimate during silence
 *
 * Call this when VAD detects silence to update the noise floor estimate.
 *
 * @param samples   Audio samples to analyze
 * @param count     Number of samples (should be CFG_FFT_SIZE)
 */
void fft_update_noise_estimate(const int16_t *samples, int count);

/**
 * @brief Apply spectral subtraction to reduce noise
 *
 * Subtracts estimated noise spectrum from signal.
 * Uses overlap-add internally for smooth output.
 *
 * @param samples   Audio samples (modified in-place)
 * @param count     Number of samples to process
 */
void fft_spectral_subtract(int16_t *samples, int count);

/**
 * @brief Check if spectral subtraction is enabled
 *
 * @return true if enabled, false otherwise
 */
bool fft_is_enabled(void);

/**
 * @brief Enable/disable spectral subtraction
 *
 * @param enable    true to enable, false to disable
 */
void fft_set_enabled(bool enable);

#endif // FFT_PROCESSING_H
