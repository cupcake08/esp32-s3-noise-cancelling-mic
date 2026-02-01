/**
 * @file usb_audio.c
 * @brief USB Audio Class implementation
 */

#include "usb_audio.h"
#include "afe_processing.h"
#include "ble_output.h"
#include "config.h"
#include "dsp.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2s_mic.h"
#include "usb_device_uac.h"
#include <inttypes.h>
#include <string.h>

static const char *TAG = "USB_AUDIO";

// ============================================================================
// PRIVATE STATE
// ============================================================================

// Mute state - skip DSP when muted to save resources
static volatile bool s_is_muted = false;

// Statistics
static uint32_t s_callback_count = 0;
static uint32_t s_bytes_sent = 0;
static uint32_t s_underrun_count = 0; // Track I2S read failures

// Audio buffers
static int32_t *s_raw_buf = NULL;
static int16_t *s_front_samples = NULL;
static int16_t *s_rear_samples = NULL;
static int16_t *s_output_buf = NULL;
static int16_t *s_echo_ref_buf = NULL;    // Echo reference buffer
static int16_t *s_interleaved_buf = NULL; // Interleaved mic data for AFE

// AFE enabled flag
static bool s_afe_enabled = false;

// ============================================================================
// CALLBACKS
// ============================================================================

static void on_vad_change(bool is_speech) {
  ESP_LOGI(TAG, "VAD State Change: %s (BLE connected=%d)",
           is_speech ? "SPEECH" : "SILENCE", ble_is_connected());
  if (is_speech) {
    ble_send_speech_start();
  } else {
    ble_send_speech_end();
  }
}

static esp_err_t uac_input_callback(uint8_t *buf, size_t len,
                                    size_t *bytes_read, void *cb_ctx) {
  (void)cb_ctx;
  s_callback_count++;

  // Mute is now handled per-mode below to ensure AFE buffer is drained

  size_t samples_needed = len / CFG_BYTES_PER_SAMPLE;
  if (samples_needed > CFG_BUFFER_SIZE) {
    samples_needed = CFG_BUFFER_SIZE;
  }

#if CFG_MIC_TEST_MODE == 4
  // For consistency with original Mode 4 behavior (though now unified logic
  // works too)
  int out_samples = afe_get_processed_audio(s_output_buf, samples_needed);
  if (out_samples <= 0) {
    memset(buf, 0, len);
    *bytes_read = len;
    return ESP_OK;
  }
  memcpy(buf, s_output_buf, out_samples * CFG_BYTES_PER_SAMPLE);
  *bytes_read = out_samples * CFG_BYTES_PER_SAMPLE;
  s_bytes_sent += *bytes_read;
  return ESP_OK;

#else
  // =====================================================================
  // UNIFIED MODE (Mode 0, 1, 2)
  // If AFE is enabled, use the AFE Pipeline (Reader -> Feed -> Fetch -> Output)
  // =====================================================================
  if (s_afe_enabled) {
    // ALWAYS drain the AFE ringbuffer to prevent "Output RB FULL"
    int out_samples = afe_get_processed_audio(s_output_buf, samples_needed);

    if (s_is_muted) {
      memset(buf, 0, len);
      *bytes_read = len;
      return ESP_OK;
    }

    if (out_samples <= 0) {
      // No data yet (pipeline starting up)
      memset(buf, 0, len);
      *bytes_read = len;
      return ESP_OK;
    }

    memcpy(buf, s_output_buf, out_samples * CFG_BYTES_PER_SAMPLE);
    *bytes_read = out_samples * CFG_BYTES_PER_SAMPLE;
    s_bytes_sent += *bytes_read;

    // Debug info occasionally
    if (s_callback_count % 200 == 0) {
      ESP_LOGI(TAG, "USB(AFE): sent=%d bytes vad=%d", (int)*bytes_read,
               afe_is_speech_detected());
    }
    return ESP_OK;
  }

  // =====================================================================
  // LEGACY / NO-AFE MODE (Mode 3)
  // Manual I2S Read + Legacy DSP
  // =====================================================================

  // Read stereo data from I2S
  size_t i2s_bytes_read = 0;
  esp_err_t ret =
      i2s_mic_read(s_raw_buf, samples_needed * 8, &i2s_bytes_read, 100);

  if (ret != ESP_OK || i2s_bytes_read == 0) {
    s_underrun_count++;
    memset(buf, 0, len);
    *bytes_read = len;
    return ESP_OK;
  }

  int frames_read = i2s_bytes_read / 8;

  // Extract front/rear
  for (int i = 0; i < frames_read; i++) {
    s_front_samples[i] = dsp_inmp441_to_16bit(s_raw_buf[i * 2]);
    s_rear_samples[i] = dsp_inmp441_to_16bit(s_raw_buf[i * 2 + 1]);
  }

  // Legacy DSP Pipeline
  // Mode 3: Skip DSP entirely, output raw front mic or amplified
#if CFG_MIC_TEST_MODE == 3
  // Amplify by 16x
  for (int i = 0; i < frames_read; i++) {
    int32_t amplified = (int32_t)s_front_samples[i] * 64;
    if (amplified > 32767)
      amplified = 32767;
    if (amplified < -32768)
      amplified = -32768;
    s_output_buf[i] = (int16_t)amplified;
  }
#else
  // Fallback Legacy DSP
  dsp_process_pipeline(s_front_samples, s_rear_samples, s_output_buf,
                       frames_read);
#endif

  memcpy(buf, s_output_buf, frames_read * CFG_BYTES_PER_SAMPLE);
  *bytes_read = frames_read * CFG_BYTES_PER_SAMPLE;
  s_bytes_sent += *bytes_read;

  return ESP_OK;
#endif
}

// Old I2S→AFE feeder task removed - now using afe_start_processing_pipeline()

static void uac_mute_callback(uint32_t mute, void *cb_ctx) {
  (void)cb_ctx;
  s_is_muted = (mute != 0);
  ESP_LOGI(TAG, "Mute: %s (DSP %s)", s_is_muted ? "ON" : "OFF",
           s_is_muted ? "PAUSED" : "ACTIVE");
}

static void uac_volume_callback(uint32_t volume, void *cb_ctx) {
  (void)cb_ctx;
  ESP_LOGI(TAG, "Volume: %lu", volume);
}

// ============================================================================
// PUBLIC FUNCTIONS
// ============================================================================

esp_err_t usb_audio_init(void) {
  ESP_LOGI(TAG, "Initializing USB Audio Device...");

  // Allocate DMA-capable buffers
  s_raw_buf =
      heap_caps_malloc(CFG_BUFFER_SIZE * 2 * sizeof(int32_t), MALLOC_CAP_DMA);
  s_front_samples =
      heap_caps_malloc(CFG_BUFFER_SIZE * sizeof(int16_t), MALLOC_CAP_DMA);
  s_rear_samples =
      heap_caps_malloc(CFG_BUFFER_SIZE * sizeof(int16_t), MALLOC_CAP_DMA);
  s_output_buf =
      heap_caps_malloc(CFG_BUFFER_SIZE * sizeof(int16_t), MALLOC_CAP_DMA);
  s_echo_ref_buf =
      heap_caps_malloc(CFG_BUFFER_SIZE * sizeof(int16_t), MALLOC_CAP_DMA);
  s_interleaved_buf =
      heap_caps_malloc(CFG_BUFFER_SIZE * 2 * sizeof(int16_t), MALLOC_CAP_DMA);

  if (!s_raw_buf || !s_front_samples || !s_rear_samples || !s_output_buf ||
      !s_echo_ref_buf || !s_interleaved_buf) {
    ESP_LOGE(TAG, "Buffer allocation failed!");
    return ESP_ERR_NO_MEM;
  }

  // Initialize AFE (AEC + NS + VAD) - skip in USB-only mode (mode 3)
#if CFG_MIC_TEST_MODE == 3
  // Mode 3: Pure USB mic - skip AFE, use only legacy DSP
  s_afe_enabled = false;
  ESP_LOGI(TAG, "AFE disabled (USB-only mode) - using legacy DSP");
#else
  if (afe_init()) {
    s_afe_enabled = true;
    afe_register_vad_callback(on_vad_change);
    ESP_LOGI(TAG, "ESP-SR AFE enabled (AEC + VAD)");

    // Start complete I2S→AFE→Output processing pipeline
    // This starts the reader/feed/fetch tasks we refactored
    if (!afe_start_processing_pipeline()) {
      ESP_LOGE(TAG, "Failed to start AFE processing pipeline!");
      return ESP_FAIL;
    }
    ESP_LOGI(TAG, "I2S→AFE→Output pipeline started");
  } else {
    s_afe_enabled = false;
    ESP_LOGW(TAG, "AFE init failed - using legacy DSP");
  }
#endif

  // Initialize UAC
  uac_device_config_t uac_config = {
      .skip_tinyusb_init = false,
      .output_cb = NULL,
      .input_cb = uac_input_callback,
      .set_mute_cb = uac_mute_callback,
      .set_volume_cb = uac_volume_callback,
      .cb_ctx = NULL,
  };

  esp_err_t ret = uac_device_init(&uac_config);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "UAC init failed: %s", esp_err_to_name(ret));
    return ret;
  }

  ESP_LOGI(TAG, "USB Audio initialized successfully");
  return ESP_OK;
}

void usb_audio_start(void) {
  ESP_LOGI(TAG, "================================================");
  ESP_LOGI(TAG, "USB Audio Ready!");
  ESP_LOGI(TAG, "------------------------------------------------");
  if (s_afe_enabled) {
    ESP_LOGI(TAG, "Audio Pipeline: ESP-SR AFE");
    ESP_LOGI(TAG, "  - Acoustic Echo Cancellation (AEC)");
    ESP_LOGI(TAG, "  - Noise Suppression (NS)");
    ESP_LOGI(TAG, "  - Neural Voice Activity Detection (VAD)");
  } else {
    ESP_LOGI(TAG, "Audio Pipeline: Legacy DSP");
    ESP_LOGI(TAG, "  1. Beamformer (delay=%d samples)", CFG_DELAY_SAMPLES);
    ESP_LOGI(TAG, "  2. NLMS Filter (%d taps)", CFG_NLMS_FILTER_LEN);
    ESP_LOGI(TAG, "  3. Noise Gate");
    ESP_LOGI(TAG, "  4. AGC + Soft Limiter");
  }
  ESP_LOGI(TAG, "================================================");

  // Main loop - just keep the task alive (no status spam)
  while (1) {
    vTaskDelay(pdMS_TO_TICKS(60000)); // Sleep for 1 minute
  }
}

void usb_audio_get_stats(uint32_t *callback_count, uint32_t *bytes_sent) {
  if (callback_count)
    *callback_count = s_callback_count;
  if (bytes_sent)
    *bytes_sent = s_bytes_sent;
}
