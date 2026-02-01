/**
 * @file test_afe.c
 * @brief Simple test to verify microphone and AFE/VAD are working
 *
 * This test bypasses USB audio and directly tests:
 * 1. I2S microphone input
 * 2. AFE processing
 * 3. VAD detection
 *
 * Run this test by calling test_afe_run() from app_main instead of
 * usb_audio_start()
 */

#include "afe_processing.h"
#include "config.h"
#include "dsp.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2s_mic.h"
#include <inttypes.h>
#include <string.h>

static const char *TAG = "TEST_AFE";

// Buffer for raw I2S data (stereo 32-bit)
static int32_t *s_raw_buf = NULL;
// Buffers for extracted 16-bit samples
static int16_t *s_left_samples = NULL;
static int16_t *s_right_samples = NULL;
// Interleaved buffer for AFE
static int16_t *s_interleaved_buf = NULL;
// Output buffer from AFE
static int16_t *s_output_buf = NULL;

#define TEST_SAMPLES 512 // Process this many samples per iteration

static void vad_callback(bool is_speech) {
  ESP_LOGI(TAG, "========================================");
  ESP_LOGI(TAG, ">>> VAD EVENT: %s <<<",
           is_speech ? "SPEECH DETECTED!" : "SILENCE");
  ESP_LOGI(TAG, "========================================");
}

void test_afe_run(void) {
  ESP_LOGI(TAG, "");
  ESP_LOGI(TAG, "================================================");
  ESP_LOGI(TAG, "       AFE + MICROPHONE TEST STARTING");
  ESP_LOGI(TAG, "================================================");
  ESP_LOGI(TAG, "");

  // Allocate buffers
  s_raw_buf =
      heap_caps_malloc(TEST_SAMPLES * 2 * sizeof(int32_t), MALLOC_CAP_DMA);
  s_left_samples =
      heap_caps_malloc(TEST_SAMPLES * sizeof(int16_t), MALLOC_CAP_DMA);
  s_right_samples =
      heap_caps_malloc(TEST_SAMPLES * sizeof(int16_t), MALLOC_CAP_DMA);
  s_interleaved_buf =
      heap_caps_malloc(TEST_SAMPLES * 2 * sizeof(int16_t), MALLOC_CAP_DMA);
  s_output_buf =
      heap_caps_malloc(TEST_SAMPLES * sizeof(int16_t), MALLOC_CAP_DMA);

  if (!s_raw_buf || !s_left_samples || !s_right_samples || !s_interleaved_buf ||
      !s_output_buf) {
    ESP_LOGE(TAG, "Buffer allocation failed!");
    return;
  }
  ESP_LOGI(TAG, "[OK] Buffers allocated");

  // Note: I2S is already initialized by main.c before we get here
  // Do NOT call i2s_mic_init() again - it corrupts the I2S controller!

  // Initialize AFE
  if (!afe_init()) {
    ESP_LOGE(TAG, "AFE init failed!");
    return;
  }
  ESP_LOGI(TAG, "[OK] AFE initialized (AEC + VAD)");

  // Register VAD callback
  afe_register_vad_callback(vad_callback);
  ESP_LOGI(TAG, "[OK] VAD callback registered");

  ESP_LOGI(TAG, "");
  ESP_LOGI(TAG, ">>> Now speak into the microphone! <<<");
  ESP_LOGI(TAG, "    You should see VAD events when speech is detected.");
  ESP_LOGI(TAG, "");

  // Statistics
  uint32_t iteration_count = 0;
  uint32_t i2s_fail_count = 0;
  uint32_t afe_success_count = 0;
  uint32_t afe_fail_count = 0;
  int32_t max_amplitude = 0;
  int32_t min_amplitude = 0;

  while (1) {
    iteration_count++;

    // Read from I2S (stereo 32-bit = 8 bytes per sample)
    // Increase timeout to 500ms to ensure we have time for data
    size_t bytes_read = 0;
    esp_err_t ret = i2s_mic_read(s_raw_buf, TEST_SAMPLES * 8, &bytes_read, 500);

    if (ret != ESP_OK) {
      i2s_fail_count++;
      if (iteration_count % 50 == 1) {
        ESP_LOGW(TAG, "I2S read FAILED: %s (error=%d, fails=%" PRIu32 ")",
                 esp_err_to_name(ret), ret, i2s_fail_count);
      }
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }

    if (bytes_read == 0) {
      i2s_fail_count++;
      if (iteration_count % 50 == 1) {
        ESP_LOGW(TAG, "I2S read returned 0 bytes (fails=%" PRIu32 ")",
                 i2s_fail_count);
      }
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }

    // Success! Log first few reads
    if (iteration_count <= 5) {
      ESP_LOGI(TAG,
               "I2S read OK: %" PRId32
               " bytes, first sample: L=0x%08lX R=0x%08lX",
               (int32_t)bytes_read, (unsigned long)s_raw_buf[0],
               (unsigned long)s_raw_buf[1]);
    }

    int frames = bytes_read / 8; // 8 bytes per stereo frame

    // Extract left and right channels and track amplitude
    for (int i = 0; i < frames; i++) {
      s_left_samples[i] = dsp_inmp441_to_16bit(s_raw_buf[i * 2]);
      s_right_samples[i] = dsp_inmp441_to_16bit(s_raw_buf[i * 2 + 1]);

      // Track max amplitude for audio level indication
      if (s_left_samples[i] > max_amplitude)
        max_amplitude = s_left_samples[i];
      if (s_left_samples[i] < min_amplitude)
        min_amplitude = s_left_samples[i];
    }

    // Interleave for AFE
    for (int i = 0; i < frames; i++) {
      s_interleaved_buf[i * 2] = s_left_samples[i];
      s_interleaved_buf[i * 2 + 1] = s_right_samples[i];
    }

    // Feed to AFE
    afe_feed_mic_data(s_interleaved_buf, frames);

    // Fetch from AFE (this triggers VAD callback on state change)
    int out_samples = afe_fetch_output(s_output_buf, frames);
    if (out_samples > 0) {
      afe_success_count++;
    } else {
      afe_fail_count++;
    }

    // Print status every ~2 seconds (at 16kHz, 512 samples = ~32ms, so 62
    // iterations ≈ 2s)
    if (iteration_count % 62 == 0) {
      // Calculate audio level as a simple visual indicator
      int32_t amplitude =
          (max_amplitude > -min_amplitude) ? max_amplitude : -min_amplitude;
      int level = (amplitude * 20) / 32768; // Scale to 0-20
      if (level > 20)
        level = 20;

      char level_bar[22];
      for (int i = 0; i < 20; i++) {
        level_bar[i] = (i < level) ? '#' : '-';
      }
      level_bar[20] = '\0';

      ESP_LOGI(TAG,
               "Audio [%s] amp=%" PRId32 " | VAD=%s | AFE ok=%" PRIu32
               " fail=%" PRIu32,
               level_bar, amplitude,
               afe_is_speech_detected() ? "SPEECH" : "silence",
               afe_success_count, afe_fail_count);

      // Reset amplitude tracking
      max_amplitude = 0;
      min_amplitude = 0;
    }

    // Small delay to prevent watchdog
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}
