/**
 * @file test_afe.h
 * @brief AFE test function declarations
 */

#ifndef TEST_AFE_H
#define TEST_AFE_H

/**
 * @brief Run the AFE test
 *
 * This function:
 * 1. Initializes I2S microphone
 * 2. Initializes AFE (AEC + VAD)
 * 3. Continuously reads mic data and processes through AFE
 * 4. Prints VAD state and audio level to serial console
 *
 * Call this instead of usb_audio_start() for testing.
 */
void test_afe_run(void);

#endif // TEST_AFE_H
