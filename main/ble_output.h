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

/**
 * @brief Initialize BLE stack and start advertising
 *
 * Sets up NimBLE host, GATT service, and begins advertising
 * as "ESP32-S3-MIC". Enables security for macOS compatibility.
 */
void ble_output_init(void);

/**
 * @brief Send customer detected event via BLE
 *
 * Sends JSON: {"type":"CUSTOMER_DETECTED"}
 */
void ble_send_customer_detected(void);

/**
 * @brief Send customer lost event via BLE
 *
 * Sends JSON: {"type":"CUSTOMER_LOST"}
 */
void ble_send_customer_lost(void);

/**
 * @brief Check if a BLE client is connected
 *
 * @return true if connected, false otherwise
 */
bool ble_is_connected(void);

#endif // BLE_OUTPUT_H
