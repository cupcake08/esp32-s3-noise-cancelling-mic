/**
 * @file serial_output.h
 * @brief Serial JSON output for presence events
 *
 * Sends JSON messages over UART for desktop application integration.
 */

#ifndef SERIAL_OUTPUT_H
#define SERIAL_OUTPUT_H

/**
 * @brief Initialize UART for JSON output
 */
void serial_output_init(void);

/**
 * @brief Send customer detected event
 *
 * Outputs: {"type": "CUSTOMER_DETECTED"}
 */
void serial_send_customer_detected(void);

/**
 * @brief Send customer lost event
 *
 * Outputs: {"type": "CUSTOMER_LOST"}
 */
void serial_send_customer_lost(void);

#endif // SERIAL_OUTPUT_H
