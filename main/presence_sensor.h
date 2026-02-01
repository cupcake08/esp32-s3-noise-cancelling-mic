/**
 * @file presence_sensor.h
 * @brief Unified Presence Detection (PIR, Ultrasonic, mmWave)
 *
 * Implements customer detection logic for various sensor types.
 * - PIR/LD2410: Trigger counting + Hold timer.
 * - Ultrasonic: Distance threshold + Hold timer.
 */

#ifndef PRESENCE_SENSOR_H
#define PRESENCE_SENSOR_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize the selected presence sensor (from config.h)
 *
 * Configures GPIOs and starts monitoring tasks.
 */
void presence_sensor_init(void);

/**
 * @brief Check if customer is currently detected
 *
 * @return true if customer present (including hold period)
 * @return false if no customer
 */
bool presence_sensor_exists(void);

/**
 * @brief Manual confirmation signal (e.g. from VAD)
 *
 * If VAD detects speech, we can assume a customer is present
 * and extend the hold timer.
 */
void presence_sensor_confirm_voice(void);

#endif // PRESENCE_SENSOR_H
