/**
 * @file pir_sensor.h
 * @brief PIR sensor module for customer presence detection
 *
 * Implements a state machine with hold timer to prevent flickering.
 * Sends JSON events over serial when presence state changes.
 */

#ifndef PIR_SENSOR_H
#define PIR_SENSOR_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize PIR sensor GPIO and state machine
 *
 * Configures GPIO interrupt and starts background task.
 */
void pir_init(void);

/**
 * @brief Check if customer is currently detected
 *
 * @return true if customer present (including hold period)
 * @return false if no customer
 */
bool pir_is_customer_present(void);

/**
 * @brief Get time since last motion detected (ms)
 *
 * @return Milliseconds since last PIR trigger
 */
uint32_t pir_get_idle_time_ms(void);

#endif // PIR_SENSOR_H
