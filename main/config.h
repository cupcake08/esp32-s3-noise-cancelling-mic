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

// Presence Sensor Configuration
#define SENSOR_TYPE_PIR 0
#define SENSOR_TYPE_ULTRASONIC 1
#define SENSOR_TYPE_LD2410 2

#define CFG_ACTIVE_SENSOR_TYPE SENSOR_TYPE_PIR // Default to PIR for now

// PIR Sensor (Type 0)
#define CFG_PIR_GPIO GPIO_NUM_6 // PIR sensor input

// Ultrasonic Sensor (Type 1)
#define CFG_US_TRIG_GPIO GPIO_NUM_7
#define CFG_US_ECHO_GPIO GPIO_NUM_8
#define CFG_US_MAX_DIST_CM 100       // Detect customer if < 100cm (1 meter)
#define CFG_US_CHECK_INTERVAL_MS 200 // Ping every 200ms

// LD2410 mmWave Sensor (Type 2 - GPIO Mode)
#define CFG_LD2410_GPIO GPIO_NUM_9 // "OUT" pin from LD2410 (Active High)

// PIR/Presence Logic
#define CFG_PIR_CONFIRM_WINDOW_MS 10000 // Window to count triggers (10s)
#define CFG_PIR_CONFIRM_TRIGGERS 4      // Min triggers to confirm presence
#define CFG_PIR_DEBOUNCE_MS 500    // Ignore triggers within 500ms of each other
#define CFG_PIR_HOLD_TIME_MS 30000 // Hold presence for 30s after confirmed

// Voice Activity Detection (additional confirmation)
#define CFG_VOICE_DETECT_THRESHOLD 500.0f // RMS threshold for voice
#define CFG_VOICE_CONFIRM_DURATION_MS 300 // Need 300ms of sustained voice
#define CFG_VOICE_TIMEOUT_MS 5000 // 5s to detect voice after PIR confirmed
#define CFG_VAD_MODE                                                           \
  0 // 0=Amplitude (Custom), 1=Neural (ESP-SR) -> USING CUSTOM
#define CFG_VAD_MIN_SPEECH_MS 100 // Min speech duration to trigger SPEECH_START
#define CFG_VAD_MIN_SILENCE_MS 1500 // 1.5 seconds silence before SPEECH_END

// Proximity Detection (Front/Rear mic ratio)
#define CFG_PROXIMITY_RATIO_THRESHOLD 1.1f // Front/Rear ratio for "close"
#define CFG_PROXIMITY_MIN_AMPLITUDE 200    // Min amplitude to consider valid

// Serial Output (JSON events)
#define CFG_SERIAL_UART_NUM UART_NUM_0
#define CFG_SERIAL_TX_PIN GPIO_NUM_43 // Default UART0 TX
#define CFG_SERIAL_BAUD 115200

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

// Mode selection:
// 0 = USB Audio + BLE + PIR + AFE (full system)
// 1 = Console mic test (raw I2S levels)
// 2 = AFE test (mic + AFE/VAD, logs to console)
// 3 = USB Mic ONLY (no BLE, no PIR, no AFE - pure raw audio test)
// 4 = USB + AFE ONLY (no BLE, no PIR, no custom DSP - test ESP-SR quality)
#define CFG_MIC_TEST_MODE 0

#endif // CONFIG_H
