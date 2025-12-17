/**
 * @file config.h
 * @brief System-wide configuration constants
 *
 * Single source of truth for all tunable parameters.
 * Modify these values to adjust system behavior.
 */

#ifndef CONFIG_H
#define CONFIG_H

#include "soc/gpio_num.h"

// ============================================================================
// HARDWARE CONFIGURATION
// ============================================================================

// I2S GPIO pins (ESP32-S3)
#define CFG_I2S_PIN_SCK GPIO_NUM_2 // Bit Clock (shared between mics)
#define CFG_I2S_PIN_WS GPIO_NUM_3  // Word Select (shared between mics)
#define CFG_I2S_PIN_SD GPIO_NUM_5  // Serial Data (both mics tied together)

// ============================================================================
// AUDIO CONFIGURATION
// ============================================================================

#define CFG_SAMPLE_RATE 16000  // Hz
#define CFG_BYTES_PER_SAMPLE 2 // 16-bit audio
#define CFG_BUFFER_SIZE 512    // Samples per processing frame

// ============================================================================
// BEAMFORMING CONFIGURATION
// ============================================================================

#define CFG_MIC_SPACING_MM 65     // Distance between microphones (mm)
#define CFG_SPEED_OF_SOUND 343.0f // m/s at ~20°C
#define CFG_DELAY_SAMPLES 3       // Calculated: (0.065/343)*16000 ≈ 3

// ============================================================================
// NLMS ADAPTIVE FILTER
// ============================================================================

#define CFG_NLMS_FILTER_LEN 32 // Number of filter taps
#define CFG_NLMS_MU 0.1f       // Step size (0.01 - 0.5)
#define CFG_NLMS_EPSILON 1e-6f // Regularization constant

// ============================================================================
// DOUBLE-TALK DETECTION
// ============================================================================

#define CFG_DTD_THRESHOLD 3.0f // Primary/Reference energy ratio

// ============================================================================
// OUTPUT PROCESSING
// ============================================================================

#define CFG_NOISE_GATE_THRESH 100.0f  // Samples below this → silence
#define CFG_TARGET_RMS 8000.0f        // AGC target output level
#define CFG_MAX_GAIN 8.0f             // Maximum AGC amplification
#define CFG_SOFT_CLIP_THRESH 28000.0f // Soft clipping begins here

// ============================================================================
// DEBUG / MODE SELECTION
// ============================================================================

#define CFG_MIC_TEST_MODE 0 // 0 = USB Audio, 1 = Console test

#endif // CONFIG_H
