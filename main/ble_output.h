/**
 * @file ble_output.h
 * @brief BLE event output using NimBLE stack
 *
 * Sends customer detection JSON events via BLE GATT notifications.
 * Supports macOS with proper security/pairing.
 */

#ifndef BLE_OUTPUT_H
#define BLE_OUTPUT_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize BLE stack and start advertising
 *
 * Sets up NimBLE host, GATT service, and begins advertising
 * as "ESP32-S3-MIC". Enables security for macOS compatibility.
 */
void ble_output_init(void);

/**
 * @brief Send CUSTOMER_DETECTED event to connected BLE client
 *
 * Sends JSON: {"type":"CUSTOMER_DETECTED"}
 */
void ble_send_customer_detected(void);

/**
 * @brief Send CUSTOMER_LOST event to connected BLE client
 *
 * Sends JSON: {"type":"CUSTOMER_LOST"}
 */
void ble_send_customer_lost(void);

/**
 * @brief Send SPEECH_START event (VAD detected voice)
 *
 * Desktop app should start capturing audio for transcription.
 */
void ble_send_speech_start(void);

/**
 * @brief Send SPEECH_END event (VAD detected silence)
 *
 * Desktop app should process captured audio.
 */
void ble_send_speech_end(void);

/**
 * @brief Check if a BLE client is connected
 *
 * @return true if connected, false otherwise
 */
bool ble_is_connected(void);

/**
 * @brief Get echo reference samples from desktop app for AEC
 *
 * Desktop app sends speaker audio via BLE write characteristic.
 * Call this to retrieve samples for feeding to AFE AEC.
 *
 * @param output Buffer to store samples
 * @param max_samples Maximum number of samples to retrieve
 * @return Number of samples retrieved (0 if none available)
 */
int ble_get_echo_ref_samples(int16_t *output, int max_samples);

#endif // BLE_OUTPUT_H
