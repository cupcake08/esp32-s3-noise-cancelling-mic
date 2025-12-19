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
#define CFG_BUFFER_SIZE 256    // Samples per processing frame

// ============================================================================
// BEAMFORMING CONFIGURATION
// ============================================================================

#define CFG_MIC_SPACING_MM 65     // Distance between microphones (mm)
#define CFG_SPEED_OF_SOUND 343.0f // Speed of sound (m/s at ~20°C)
#define CFG_DELAY_SAMPLES 3       // Calculated: (0.065/343)*16000 ≈ 3
#define CFG_BEAMFORM_RATIO                                                     \
  0.8f // Rear mic subtraction ratio (0.0-1.0)
       // Lower = less cancellation, smoother
       // Higher = more cancellation, more aggressive

// ============================================================================
// NLMS ADAPTIVE FILTER
// ============================================================================

#define CFG_NLMS_FILTER_LEN 32 // Number of filter taps
#define CFG_NLMS_MU 0.06f      // Adaptation step size (0.01-0.1)
#define CFG_NLMS_EPSILON 1e-6f // Regularization constant
#define CFG_NLMS_RATIO 0.5f    // Blend ratio (0.0=bypass, 1.0=full NLMS)

// ============================================================================
// DOUBLE-TALK DETECTION
// ============================================================================

#define CFG_DTD_THRESHOLD 3.0f // Primary/Reference energy ratio

// ============================================================================
// FFT / SPECTRAL SUBTRACTION
// ============================================================================

#define CFG_FFT_SIZE 256             // FFT size (power of 2)
#define CFG_FFT_OVERLAP 128          // Overlap samples (50% overlap)
#define CFG_SPECTRAL_SUB_FACTOR 1.0f // Noise subtraction strength (1.0 = full)
#define CFG_SPECTRAL_FLOOR 0.01f     // Minimum gain to prevent silence

// ============================================================================
// NOISE GATE
// ============================================================================

#define CFG_NOISE_GATE_OPEN_THRESH 60.0f  // RMS threshold to open gate
#define CFG_NOISE_GATE_CLOSE_THRESH 30.0f // RMS threshold to close gate
#define CFG_NOISE_GATE_ATTACK 0.5f        // Gate opening speed (0.0-1.0)
#define CFG_NOISE_GATE_RELEASE 0.015f     // Gate closing speed (0.0-1.0)

// ============================================================================
// AGC & OUTPUT PROCESSING
// ============================================================================

#define CFG_TARGET_RMS 12000.0f       // AGC target output level
#define CFG_MAX_GAIN 12.0f            // Maximum AGC amplification
#define CFG_SOFT_CLIP_THRESH 28000.0f // Soft clipping threshold

// ============================================================================
// DEBUG / MODE SELECTION
// ============================================================================

#define CFG_MIC_TEST_MODE 0 // 0 = USB Audio, 1 = Console test

#endif // CONFIG_H
