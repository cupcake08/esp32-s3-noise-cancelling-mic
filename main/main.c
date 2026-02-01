/**
 * @file main.c
 * @brief Application entry point
 *
 * Dual-Mic Beamforming USB Microphone
 *
 * This is a minimal entry point that orchestrates the modules:
 * - config.h:    Configuration constants
 * - dsp.c:       Digital signal processing (beamformer, NLMS, etc.)
 * - i2s_mic.c:   I2S microphone driver
 * - usb_audio.c: USB Audio Class driver
 */

#include "ble_output.h"
#include "config.h"
#include "dsp.h"
#include "esp_log.h"
#include "fft_processing.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2s_mic.h"
#include "presence_sensor.h"
#include "serial_output.h"
#include "test_afe.h"
#include "usb_audio.h"

static const char *TAG = "MAIN";

// ============================================================================
// MIC TEST MODE (for debugging)
// ============================================================================

#if CFG_MIC_TEST_MODE

#include "esp_heap_caps.h"

static void mic_test_task(void *arg) {
  ESP_LOGI(TAG, "=== DUAL MIC TEST MODE ===");
  ESP_LOGI(TAG, "Front mic = Left channel, Rear mic = Right channel");
  ESP_LOGI(TAG, "Speak into front mic - levels should increase");

  int32_t *test_buf = heap_caps_malloc(128 * sizeof(int32_t), MALLOC_CAP_DMA);
  if (!test_buf) {
    ESP_LOGE(TAG, "Buffer allocation failed!");
    vTaskDelete(NULL);
    return;
  }

  while (1) {
    size_t bytes_read = 0;
    if (i2s_mic_read(test_buf, 128 * 4, &bytes_read, 1000) == ESP_OK) {
      int frames = bytes_read / 8; // 8 bytes per stereo frame

      int32_t front_sum = 0, rear_sum = 0;
      int16_t front_max = 0, rear_max = 0;

      for (int i = 0; i < frames; i++) {
        int16_t front = dsp_inmp441_to_16bit(test_buf[i * 2]);
        int16_t rear = dsp_inmp441_to_16bit(test_buf[i * 2 + 1]);

        front_sum += abs(front);
        rear_sum += abs(rear);
        if (abs(front) > abs(front_max))
          front_max = front;
        if (abs(rear) > abs(rear_max))
          rear_max = rear;
      }

      int front_avg = front_sum / frames;
      int rear_avg = rear_sum / frames;
      int f_level = front_avg / 500;
      int r_level = rear_avg / 500;

      printf("FRONT: %6d avg=%5d ", front_max, front_avg);
      for (int i = 0; i < f_level && i < 20; i++)
        printf("#");
      printf("\n");
      printf("REAR:  %6d avg=%5d ", rear_max, rear_avg);
      for (int i = 0; i < r_level && i < 20; i++)
        printf("#");
      printf("\n\n");
    }
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}

#endif

// ============================================================================
// APPLICATION ENTRY POINT
// ============================================================================

void app_main(void) {
  ESP_LOGI(TAG, "================================================");
  ESP_LOGI(TAG, "  Dual-Mic Beamforming USB Microphone");
  ESP_LOGI(TAG, "================================================");
  ESP_LOGI(TAG, "Sample Rate: %d Hz", CFG_SAMPLE_RATE);
  ESP_LOGI(TAG, "Mic Spacing: %d mm", CFG_MIC_SPACING_MM);
  ESP_LOGI(TAG, "Delay: %d samples", CFG_DELAY_SAMPLES);

#if CFG_MIC_TEST_MODE == 4
  // =====================================================================
  // MODE 4: USB + AFE ONLY (ESP-SR processing, no custom DSP, no BLE/PIR)
  // =====================================================================
  ESP_LOGW(TAG, "*** USB + AFE ONLY MODE (ESP-SR Quality Test) ***");
  ESP_LOGI(TAG, "AFE (AEC+NS+VAD) enabled, No BLE, No PIR, No custom DSP");

  // Initialize DSP (needed for sample conversion)
  dsp_init();

  // Initialize I2S microphones
  if (i2s_mic_init() != ESP_OK) {
    ESP_LOGE(TAG, "I2S initialization failed!");
    return;
  }

  // Initialize USB Audio (with AFE enabled)
  if (usb_audio_init() != ESP_OK) {
    ESP_LOGE(TAG, "USB Audio initialization failed!");
    return;
  }

  ESP_LOGI(TAG, "================================================");
  ESP_LOGI(TAG, "USB Mic Ready! (AFE Processing Active)");
  ESP_LOGI(TAG, "Open any audio recorder to test ESP-SR quality");
  ESP_LOGI(TAG, "================================================");

  // Start USB audio (blocks)
  usb_audio_start();

#elif CFG_MIC_TEST_MODE == 3
  // =====================================================================
  // MODE 3: MINIMAL USB MIC ONLY (no BLE, no PIR, no AFE)
  // =====================================================================
  ESP_LOGW(TAG, "*** USB MIC ONLY MODE (Pure Audio Test) ***");
  ESP_LOGI(TAG, "No BLE, No PIR, No AFE - Just USB Audio");

  // Initialize DSP only
  dsp_init();

  // Initialize I2S microphones
  if (i2s_mic_init() != ESP_OK) {
    ESP_LOGE(TAG, "I2S initialization failed!");
    return;
  }

  // Initialize USB Audio (without AFE)
  if (usb_audio_init() != ESP_OK) {
    ESP_LOGE(TAG, "USB Audio initialization failed!");
    return;
  }

  ESP_LOGI(TAG, "================================================");
  ESP_LOGI(TAG, "USB Mic Ready! Connect to USB-OTG port");
  ESP_LOGI(TAG, "Open any audio recorder to test audio quality");
  ESP_LOGI(TAG, "================================================");

  // Start USB audio (blocks)
  usb_audio_start();

#elif CFG_MIC_TEST_MODE == 1
  // Initialize DSP
  dsp_init();

  // Initialize I2S microphones
  if (i2s_mic_init() != ESP_OK) {
    ESP_LOGE(TAG, "I2S initialization failed!");
    return;
  }

  ESP_LOGW(TAG, "*** MIC TEST MODE (Raw I2S Levels) ***");
  xTaskCreate(mic_test_task, "mic_test", 4096, NULL, 5, NULL);

#elif CFG_MIC_TEST_MODE == 2
  // Initialize DSP
  dsp_init();

  // Initialize I2S microphones
  if (i2s_mic_init() != ESP_OK) {
    ESP_LOGE(TAG, "I2S initialization failed!");
    return;
  }

  ESP_LOGW(TAG, "*** AFE TEST MODE (Mic + AFE + VAD) ***");
  test_afe_run(); // This function loops forever

#else
  // =====================================================================
  // MODE 0: FULL SYSTEM (USB Audio + BLE + PIR + AFE)
  // =====================================================================

  // Initialize DSP
  dsp_init();

  // Initialize FFT processing (spectral subtraction)
  if (!fft_init()) {
    ESP_LOGW(TAG, "FFT init failed - spectral subtraction disabled");
  }

  // Initialize serial output (for JSON events - debug)
  serial_output_init();

  // Initialize BLE output (for JSON events - wireless)
  ble_output_init();

  // Initialize Presence sensor (PIR/Ultrasonic/LD2410)
  presence_sensor_init();

  // Initialize I2S microphones
  if (i2s_mic_init() != ESP_OK) {
    ESP_LOGE(TAG, "I2S initialization failed!");
    return;
  }

  // Initialize USB Audio
  if (usb_audio_init() != ESP_OK) {
    ESP_LOGE(TAG, "USB Audio initialization failed!");
    return;
  }

  // Start USB audio (blocks)
  usb_audio_start();
#endif
}
