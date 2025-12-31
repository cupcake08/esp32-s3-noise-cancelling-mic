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

/**
 * @brief Get current audio RMS level (for voice activity detection)
 *
 * @return Current RMS level of processed audio
 */
float dsp_get_current_rms(void);

/**
 * @brief Apply high-pass filter to remove DC offset and low-frequency rumble
 *
 * Uses a single-pole IIR filter with ~80Hz cutoff at 16kHz sample rate.
 * This is essential for MEMS mics like INMP441 which may have DC offset.
 *
 * @param samples   Buffer of 16-bit samples (modified in-place)
 * @param count     Number of samples
 */
void dsp_highpass_filter(int16_t *samples, int count);

/**
 * @brief Apply delay-and-subtract beamformer
 *
 * Creates a cardioid pickup pattern to enhance front and reject rear.
 * Uses CFG_BEAMFORM_RATIO to control cancellation aggressiveness.
 *
 * @param front     Front microphone samples
 * @param rear      Rear microphone samples
 * @param output    Output buffer (modified)
 * @param count     Number of samples
 */
void dsp_beamform(const int16_t *front, const int16_t *rear, int16_t *output,
                  int count);

/**
 * @brief Apply NLMS adaptive filter for residual noise cancellation
 *
 * Uses reference signal to adaptively cancel correlated noise.
 * Double-talk detection freezes adaptation during speech.
 * CFG_NLMS_RATIO controls blending (0.0=bypass, 1.0=full effect).
 *
 * @param primary     Primary signal (modified in-place)
 * @param reference   Reference/noise signal
 * @param count       Number of samples
 */
void dsp_nlms_filter(int16_t *primary, const int16_t *reference, int count);

/**
 * @brief Apply soft limiting to prevent harsh clipping on loud sounds
 *
 * Compresses samples that exceed the threshold instead of hard clipping.
 *
 * @param samples   Buffer of 16-bit samples (modified in-place)
 * @param count     Number of samples
 */
void dsp_soft_limit(int16_t *samples, int count);

/**
 * @brief Apply smooth noise gate to silence low-level background noise
 *
 * Uses frame RMS with hysteresis and attack/release envelope for smooth
 * operation. Opens when RMS > CFG_NOISE_GATE_OPEN_THRESH, closes when RMS <
 * CFG_NOISE_GATE_CLOSE_THRESH.
 *
 * @param samples   Buffer of 16-bit samples (modified in-place)
 * @param count     Number of samples
 */
void dsp_noise_gate(int16_t *samples, int count);

/**
 * @brief Apply Automatic Gain Control to normalize volume levels
 *
 * Smoothly adjusts gain to maintain consistent output level.
 *
 * @param samples   Buffer of 16-bit samples (modified in-place)
 * @param count     Number of samples
 */
void dsp_agc(int16_t *samples, int count);

/**
 * @brief Process complete DSP pipeline in a single call
 *
 * Runs all stages: Beamformer → NLMS → HP Filter → Soft Limiter → Noise Gate →
 * AGC
 *
 * @param front   Front microphone samples (16-bit)
 * @param rear    Rear microphone samples (16-bit)
 * @param output  Output buffer
 * @param count   Number of samples
 */
void dsp_process_pipeline(const int16_t *front, const int16_t *rear,
                          int16_t *output, int count);

#endif // DSP_H
