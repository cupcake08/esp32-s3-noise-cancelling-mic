/**
 * @file afe_processing.h
 * @brief ESP-SR Audio Front-End wrapper for AEC and VAD
 *
 * Provides acoustic echo cancellation and neural voice activity detection
 * using Espressif's ESP-SR framework.
 */

#ifndef AFE_PROCESSING_H
#define AFE_PROCESSING_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief VAD state callback function type
 * @param is_speech true when speech detected, false when silence
 */
typedef void (*afe_vad_callback_t)(bool is_speech);

/**
 * @brief Initialize the ESP-SR AFE pipeline
 *
 * Sets up:
 * - 2-mic Audio Front-End (AFE)
 * - Acoustic Echo Cancellation (AEC)
 * - Noise Suppression (NS)
 * - Neural VAD (VADNet)
 *
 * @return true on success, false on failure
 */
bool afe_init(void);

/**
 * @brief Feed microphone data to AFE
 *
 * @param mic_data Interleaved stereo samples (L/R)
 * @param samples Number of sample pairs
 */
void afe_feed_mic_data(const int16_t *mic_data, int samples);

/**
 * @brief Feed echo reference data for AEC
 *
 * This should be the audio being played on the external speaker.
 * Call this with the same audio the desktop app sends to the speaker.
 *
 * @param ref_data Mono reference samples
 * @param samples Number of samples
 */
void afe_feed_echo_ref(const int16_t *ref_data, int samples);

/**
 * @brief Fetch processed (cleaned) audio from AFE
 *
 * Returns audio with:
 * - Echo cancelled (if reference was provided)
 * - Noise suppressed
 * - Ready for USB/BLE output
 *
 * @param output Output buffer
 * @param max_samples Maximum samples to fetch
 * @return Number of samples written to output (0 if not ready)
 */
int afe_fetch_output(int16_t *output, int max_samples);

/**
 * @brief Check if VAD detected speech in last fetch
 *
 * @return true if speech detected, false if silence
 */
bool afe_is_speech_detected(void);

/**
 * @brief Register callback for VAD state changes
 *
 * @param callback Function called on speech/silence transitions
 */
void afe_register_vad_callback(afe_vad_callback_t callback);

/**
 * @brief Start the complete I2S→AFE→Output processing pipeline
 *
 * This creates a task that:
 * - Reads directly from I2S microphones
 * - Feeds data to AFE for processing
 * - Fetches processed audio and stores in output ringbuffer
 *
 * After calling this, use afe_get_processed_audio() to read output.
 *
 * @return true on success, false on failure
 */
bool afe_start_processing_pipeline(void);

/**
 * @brief Get processed audio from AFE output buffer
 *
 * Non-blocking read from the output ringbuffer.
 *
 * @param output Output buffer for processed audio
 * @param max_samples Maximum samples to read
 * @return Number of samples read (0 if no data available)
 */
int afe_get_processed_audio(int16_t *output, int max_samples);

/**
 * @brief Deinitialize AFE and free resources
 */
void afe_deinit(void);

#endif // AFE_PROCESSING_H
