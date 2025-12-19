/**
 * @file usb_audio.c
 * @brief USB Audio Class implementation
 */

#include "usb_audio.h"
#include "config.h"
#include "dsp.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2s_mic.h"
#include "usb_device_uac.h"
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

// ============================================================================
// CALLBACKS
// ============================================================================

static esp_err_t uac_input_callback(uint8_t *buf, size_t len,
                                    size_t *bytes_read, void *cb_ctx) {
  (void)cb_ctx;
  s_callback_count++;

  // === OPTIMIZATION: Skip all processing when muted ===
  if (s_is_muted) {
    memset(buf, 0, len);
    *bytes_read = len;
    return ESP_OK;
  }

  size_t samples_needed = len / CFG_BYTES_PER_SAMPLE;
  if (samples_needed > CFG_BUFFER_SIZE) {
    samples_needed = CFG_BUFFER_SIZE;
  }

  // Read stereo data from I2S
  size_t i2s_bytes_read = 0;
  // Stereo 32-bit = 8 bytes per frame
  esp_err_t ret =
      i2s_mic_read(s_raw_buf, samples_needed * 8, &i2s_bytes_read, 100);

  if (ret != ESP_OK || i2s_bytes_read == 0) {
    s_underrun_count++; // Track underruns for debugging
    memset(buf, 0, len);
    *bytes_read = len;
    return ESP_OK;
  }

  int frames_read = i2s_bytes_read / 8;

  // Extract front (Left) and rear (Right) mic samples
  for (int i = 0; i < frames_read; i++) {
    s_front_samples[i] = dsp_inmp441_to_16bit(s_raw_buf[i * 2]); // Left = Front
    s_rear_samples[i] =
        dsp_inmp441_to_16bit(s_raw_buf[i * 2 + 1]); // Right = Rear
  }

  // === Run complete DSP pipeline ===
  dsp_process_pipeline(s_front_samples, s_rear_samples, s_output_buf,
                       frames_read);

  // Debug log every ~second
  if (s_callback_count % 100 == 0) {
    ESP_LOGI(TAG, "CB#%lu FULL_PIPELINE AGC=%.2f underruns=%lu",
             s_callback_count, dsp_get_agc_gain(), s_underrun_count);
  }

  memcpy(buf, s_output_buf, frames_read * CFG_BYTES_PER_SAMPLE);
  *bytes_read = frames_read * CFG_BYTES_PER_SAMPLE;
  s_bytes_sent += *bytes_read;

  return ESP_OK;
}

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

  if (!s_raw_buf || !s_front_samples || !s_rear_samples || !s_output_buf) {
    ESP_LOGE(TAG, "Buffer allocation failed!");
    return ESP_ERR_NO_MEM;
  }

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
  ESP_LOGI(TAG, "USB Audio Ready with Beamforming!");
  ESP_LOGI(TAG, "------------------------------------------------");
  ESP_LOGI(TAG, "DSP Pipeline:");
  ESP_LOGI(TAG, "  1. Beamformer (delay=%d samples)", CFG_DELAY_SAMPLES);
  ESP_LOGI(TAG, "  2. NLMS Filter (%d taps)", CFG_NLMS_FILTER_LEN);
  ESP_LOGI(TAG, "  3. Noise Gate (open=%.0f, close=%.0f)",
           CFG_NOISE_GATE_OPEN_THRESH, CFG_NOISE_GATE_CLOSE_THRESH);
  ESP_LOGI(TAG, "  4. AGC + Soft Limiter");
  ESP_LOGI(TAG, "================================================");

  // Main status loop
  while (1) {
    vTaskDelay(pdMS_TO_TICKS(5000));
    ESP_LOGI(TAG, "Status: CB=%lu bytes=%lu AGC=%.2f", s_callback_count,
             s_bytes_sent, dsp_get_agc_gain());
  }
}

void usb_audio_get_stats(uint32_t *callback_count, uint32_t *bytes_sent) {
  if (callback_count)
    *callback_count = s_callback_count;
  if (bytes_sent)
    *bytes_sent = s_bytes_sent;
}
