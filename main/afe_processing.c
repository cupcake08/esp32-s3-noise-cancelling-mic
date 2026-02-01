/**
 * @file afe_processing.c
 * @brief ESP-SR Audio Front-End implementation
 *
 * Wraps ESP-SR AFE for acoustic echo cancellation and neural VAD.
 */

#include "afe_processing.h"
#include "ble_output.h" // For ble_get_echo_ref_samples (AEC)
#include "config.h"
#include "esp_afe_config.h"
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vad.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <string.h>

static const char *TAG = "AFE";

// ============================================================================
// CONFIGURATION
// ============================================================================

#define AFE_SAMPLE_RATE 16000
#define AFE_MIC_CHANNELS 2 // Dual mic (front + rear)
#define AFE_REF_CHANNELS                                                       \
  0 // DISABLED - No AEC (enable when desktop sends echo ref)
#define AFE_TOTAL_CHANNELS (AFE_MIC_CHANNELS + AFE_REF_CHANNELS)

// Ringbuffer sizes
#define ECHO_REF_BUF_SIZE (8192)
#define MIC_BUF_SIZE (16384)

// ============================================================================
// STATE
// ============================================================================

static const esp_afe_sr_iface_t *s_afe_iface = NULL;
static esp_afe_sr_data_t *s_afe_data = NULL;
static RingbufHandle_t s_echo_ref_buf = NULL;
static RingbufHandle_t s_mic_buf = NULL;
static bool s_speech_detected = false;
static afe_vad_callback_t s_vad_callback = NULL;
static TaskHandle_t s_afe_feed_task_handle = NULL;
static TaskHandle_t s_afe_fetch_task_handle = NULL;
static volatile bool s_running = false;
static int s_feed_chunksize = 0;
static int s_fetch_chunksize = 0;
// Proximity status shared between I2S reader and Fetch task
#include <stdatomic.h>
static atomic_bool s_proximity_check_passed = false;
static atomic_int s_last_max_front = 0; // Shared raw amplitude for VAD

// Output ringbuffer for processed audio (Moved here for visibility)
static RingbufHandle_t s_output_buf = NULL;
#define OUTPUT_BUF_SIZE                                                        \
  (65536) // 4 seconds at 16kHz mono (increased for headroom)

// ============================================================================
// AFE FEED/FETCH TASK
// ============================================================================

static uint32_t s_feed_count = 0;
static uint32_t s_feed_skip_count = 0;

// Old afe_task removed (Split into feed/fetch tasks)

// ============================================================================
// AFE FEED TASK (Producer) - with AEC support
// ============================================================================
static void afe_feed_task(void *arg) {
  ESP_LOGI(TAG, "AFE Feed Task started (AEC enabled: ref_channels=%d)",
           AFE_REF_CHANNELS);

  // Allocation for mic data
  size_t mic_bytes_needed =
      s_feed_chunksize * AFE_MIC_CHANNELS * sizeof(int16_t);
  int16_t *mic_accum_buf =
      heap_caps_malloc(mic_bytes_needed, MALLOC_CAP_SPIRAM);

  if (!mic_accum_buf) {
    ESP_LOGE(TAG, "Feed Task: Mic buffer alloc failed!");
    vTaskDelete(NULL);
    return;
  }

  // Allocation for echo reference (for AEC)
#if AFE_REF_CHANNELS > 0
  int16_t *ref_accum_buf = heap_caps_calloc(
      s_feed_chunksize, AFE_REF_CHANNELS * sizeof(int16_t), MALLOC_CAP_SPIRAM);
  if (!ref_accum_buf) {
    ESP_LOGE(TAG, "Feed Task: Ref buffer alloc failed!");
    free(mic_accum_buf);
    vTaskDelete(NULL);
    return;
  }
#else
#endif

  // Allocation for interleaved feed buffer
  int16_t *feed_buffer =
      heap_caps_malloc(s_feed_chunksize * AFE_TOTAL_CHANNELS * sizeof(int16_t),
                       MALLOC_CAP_SPIRAM);
  if (!feed_buffer) {
    ESP_LOGE(TAG, "Feed Task: Feed buffer alloc failed!");
    free(mic_accum_buf);
#if AFE_REF_CHANNELS > 0
    free(ref_accum_buf);
#endif
    vTaskDelete(NULL);
    return;
  }

  while (s_running) {
    // === 1. Accumulate Mic Data ===
    size_t bytes_collected = 0;
    while (bytes_collected < mic_bytes_needed) {
      size_t bytes_remaining = mic_bytes_needed - bytes_collected;
      size_t item_size = 0;

      // Wait for data (10ms timeout)
      int16_t *mic_data = xRingbufferReceiveUpTo(
          s_mic_buf, &item_size, pdMS_TO_TICKS(10), bytes_remaining);

      if (mic_data && item_size > 0) {
        memcpy((uint8_t *)mic_accum_buf + bytes_collected, mic_data, item_size);
        vRingbufferReturnItem(s_mic_buf, mic_data);
        bytes_collected += item_size;
        s_feed_skip_count = 0;
      } else {
        s_feed_skip_count++;
        if (!s_running)
          break;
      }
    }

    if (!s_running)
      break;

    // === 2. Accumulate Echo Reference (for AEC) ===
#if AFE_REF_CHANNELS > 0
    // Get echo reference samples from BLE (non-blocking)
    int ref_samples = ble_get_echo_ref_samples(ref_accum_buf, s_feed_chunksize);

    if (ref_samples > 0) {
      ref_samples_received += ref_samples;
      // Pad with zeros if we got less than needed
      if (ref_samples < s_feed_chunksize) {
        memset(ref_accum_buf + ref_samples, 0,
               (s_feed_chunksize - ref_samples) * sizeof(int16_t));
      }
    } else {
      // No echo reference available - use silence
      memset(ref_accum_buf, 0, s_feed_chunksize * sizeof(int16_t));
    }
#endif

    // === 3. Interleave and Feed to AFE ===
    // Format: [Mic1, Mic2, Ref, Mic1, Mic2, Ref, ...]
    for (int i = 0; i < s_feed_chunksize; i++) {
      feed_buffer[i * AFE_TOTAL_CHANNELS + 0] =
          mic_accum_buf[i * AFE_MIC_CHANNELS + 0]; // Mic L
      feed_buffer[i * AFE_TOTAL_CHANNELS + 1] =
          mic_accum_buf[i * AFE_MIC_CHANNELS + 1]; // Mic R
#if AFE_REF_CHANNELS > 0
      feed_buffer[i * AFE_TOTAL_CHANNELS + 2] = ref_accum_buf[i]; // Echo Ref
#endif
    }
    s_afe_iface->feed(s_afe_data, feed_buffer);

    s_feed_count++;
  }

  free(mic_accum_buf);
  free(feed_buffer);
#if AFE_REF_CHANNELS > 0
  free(ref_accum_buf);
#endif
  vTaskDelete(NULL);
}

// ============================================================================
// AFE FETCH TASK (Consumer)
// ============================================================================
static void afe_fetch_task(void *arg) {
  ESP_LOGI(TAG, "AFE Fetch Task started (VAD debounce enabled)");

  // VAD Debounce state
  static bool s_vad_debounced_state = false; // Debounced "speech active" state
  static int64_t s_speech_start_time = 0;  // When raw VAD first went to SPEECH
  static int64_t s_silence_start_time = 0; // When raw VAD first went to SILENCE
  static bool s_raw_vad_prev = false;      // Previous raw VAD state

  while (s_running) {
    // Fetch is blocking inside AFE usually, or returns quickly if no data
    afe_fetch_result_t *result = s_afe_iface->fetch(s_afe_data);

    if (!result || result->ret_value != 0) {
      vTaskDelay(1); // Yield if no data
      continue;
    }

    // Log first successful fetch (warm-up complete)
    static bool first_fetch_logged = false;
    if (!first_fetch_logged) {
      ESP_LOGI(TAG, "AFE Fetch: First valid data after %lld ms",
               esp_timer_get_time() / 1000);
      first_fetch_logged = true;
    }

    // === Valid Data ===
    int64_t now = esp_timer_get_time() / 1000; // Current time in ms

    // Calculate amplitude from processed audio
    int32_t max_amp = 0;
    if (result->data_size > 0) {
      int16_t *pcm = (int16_t *)result->data;
      for (int k = 0; k < result->data_size / 2; k += 8) {
        int32_t abs_val = abs(pcm[k]);
        if (abs_val > max_amp)
          max_amp = abs_val;
      }
    }

// Use AMPLITUDE-based VAD instead of ESP-SR neural VAD
// (ESP-SR VAD requires higher volume levels than we're getting)
// Higher threshold = only close/loud sounds trigger VAD
// Typical values: 150=sensitive, 300=normal, 500=close-only
#define VAD_AMP_THRESHOLD 200
    // VAD requires BOTH:
    // 1. Raw Front Amplitude > Threshold (bypass NS attenuation)
    // 2. Proximity Check Passed (Front Mic > 1.X Rear Mic)
    bool is_close = atomic_load(&s_proximity_check_passed);
    int raw_front_amp = atomic_load(&s_last_max_front);
    bool raw_vad = (raw_front_amp > VAD_AMP_THRESHOLD) && is_close;

    // === VAD Debounce State Machine ===
    // Debug why VAD isn't triggering
    static int s_debug_count = 0;
    s_debug_count++;
    if (atomic_load(&s_proximity_check_passed) && !raw_vad &&
        s_debug_count % 50 == 0) {
      ESP_LOGI(TAG, "VAD Blocked: ProcAmp=%d RawAmp=%d Thr=%d (Close=%d)",
               (int)max_amp, raw_front_amp, VAD_AMP_THRESHOLD, is_close);
    }

    if (raw_vad != s_raw_vad_prev) {
      // VAD state just changed
      if (raw_vad) {
        // SILENCE -> SPEECH transition
        s_speech_start_time = now;
        s_silence_start_time = 0;
      } else {
        // SPEECH -> SILENCE transition
        s_silence_start_time = now;
        s_speech_start_time = 0;
      }
      s_raw_vad_prev = raw_vad;
    }

    // Check if we should trigger debounced state change
    bool should_trigger_speech = false;
    bool should_trigger_silence = false;

    if (raw_vad && !s_vad_debounced_state) {
      // Currently in debounced-silence, raw VAD is speech
      // Check if speech has been sustained long enough
      if (s_speech_start_time > 0 &&
          (now - s_speech_start_time) >= CFG_VAD_MIN_SPEECH_MS) {
        should_trigger_speech = true;
      }
    } else if (!raw_vad && s_vad_debounced_state) {
      // Currently in debounced-speech, raw VAD is silence
      // Check if silence has been sustained long enough
      if (s_silence_start_time > 0 &&
          (now - s_silence_start_time) >= CFG_VAD_MIN_SILENCE_MS) {
        should_trigger_silence = true;
      }
    }

    // Fire callbacks only on debounced transitions
    if (should_trigger_speech) {
      s_vad_debounced_state = true;
      s_speech_detected = true;
      if (s_vad_callback) {
        s_vad_callback(true);
      }
      ESP_LOGI(TAG, "VAD: SPEECH_START (debounced, held %lldms)",
               now - s_speech_start_time);
    }

    if (should_trigger_silence) {
      s_vad_debounced_state = false;
      s_speech_detected = false;
      if (s_vad_callback) {
        s_vad_callback(false);
      }
      ESP_LOGI(TAG, "VAD: SPEECH_END (debounced, held %lldms)",
               now - s_silence_start_time);
    }

    // Output to RingBuffer (silently drop if full)
    if (s_output_buf && result->data_size > 0) {
      xRingbufferSend(s_output_buf, result->data, result->data_size, 0);
    }
  }

  vTaskDelete(NULL);
}

// ============================================================================
// PUBLIC FUNCTIONS
// ============================================================================

bool afe_init(void) {
  if (s_afe_data) {
    ESP_LOGW(TAG, "AFE already initialized");
    return true;
  }

  ESP_LOGI(TAG, "Initializing ESP-SR AFE (AEC + VAD)");

  // Create ringbuffers
  s_echo_ref_buf = xRingbufferCreate(ECHO_REF_BUF_SIZE, RINGBUF_TYPE_BYTEBUF);
  s_mic_buf = xRingbufferCreate(MIC_BUF_SIZE, RINGBUF_TYPE_BYTEBUF);

  if (!s_echo_ref_buf || !s_mic_buf) {
    ESP_LOGE(TAG, "Failed to create ringbuffers");
    return false;
  }

  // Configure AFE manually (ESP32-S3 settings)
  afe_config_t afe_config = {
      .aec_init = false, // DISABLED - No AEC until desktop sends echo reference
      .se_init = true,
      .vad_init = true,
      .wakenet_init = false,             // No wake word needed
      .voice_communication_init = false, // Not needed for NS only
      .voice_communication_agc_init = true,
      .voice_communication_agc_gain =
          35,                 // Increased for louder output (range: 0-40)
      .vad_mode = VAD_MODE_3, // More sensitive VAD (0=most sensitive, 3=most
                              // aggressive)
      .wakenet_model_name = NULL,
      .wakenet_model_name_2 = NULL,
      .wakenet_mode = DET_MODE_2CH_90,
      .afe_mode = SR_MODE_LOW_COST,
      .afe_perferred_core = 1, // Move to CPU1 (same as our tasks)
      .afe_perferred_priority = 5,
      .afe_ringbuf_size = 100, // Increase buffer
      .memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM,
      .afe_linear_gain = 4.0f, // 4x amplification for louder output
      .agc_mode = AFE_MN_PEAK_AGC_MODE_2,
      .pcm_config =
          {
              .total_ch_num = AFE_TOTAL_CHANNELS,
              .mic_num = AFE_MIC_CHANNELS,
              .ref_num = AFE_REF_CHANNELS,
              .sample_rate = AFE_SAMPLE_RATE,
          },
      .debug_init = false,
      .debug_hook = {{AFE_DEBUG_HOOK_MASE_TASK_IN, NULL},
                     {AFE_DEBUG_HOOK_FETCH_TASK_IN, NULL}},
      .afe_ns_mode = NS_MODE_SSP,
      .afe_ns_model_name = NULL,
      .fixed_first_channel = false, // Standard Order [Mic, Ref]
  };

  // Get AFE interface and create instance
  // Use SR handle for NS+VAD only (avoid VC handle which mandates AEC/VC init)
  s_afe_iface = &ESP_AFE_SR_HANDLE;
  s_afe_data = s_afe_iface->create_from_config(&afe_config);

  if (!s_afe_data) {
    ESP_LOGE(TAG, "Failed to create AFE instance");
    return false;
  }

  // Get chunk sizes
  s_feed_chunksize = s_afe_iface->get_feed_chunksize(s_afe_data);
  s_fetch_chunksize = s_afe_iface->get_fetch_chunksize(s_afe_data);

  ESP_LOGI(TAG, "AFE created: feed_chunk=%d, fetch_chunk=%d", s_feed_chunksize,
           s_fetch_chunksize);

  // Start AFE tasks (Feed and Fetch)
  s_running = true;

  // Create Feed Task (Priority 5, Core 1)
  BaseType_t ret1 = xTaskCreatePinnedToCore(
      afe_feed_task, "afe_feed", 8192, NULL, 5, &s_afe_feed_task_handle, 1);
  // Create Fetch Task (Priority 5, Core 1)
  BaseType_t ret2 = xTaskCreatePinnedToCore(
      afe_fetch_task, "afe_fetch", 8192, NULL, 5, &s_afe_fetch_task_handle, 1);

  if (ret1 != pdPASS || ret2 != pdPASS) {
    ESP_LOGE(TAG, "Failed to create AFE tasks");
    s_running = false;
    if (s_afe_feed_task_handle)
      vTaskDelete(s_afe_feed_task_handle);
    if (s_afe_fetch_task_handle)
      vTaskDelete(s_afe_fetch_task_handle);
    s_afe_iface->destroy(s_afe_data);
    s_afe_data = NULL;
    return false;
  }

  ESP_LOGI(TAG, "AFE initialized successfully");
  return true;
}

static uint32_t s_mic_feed_count = 0;
static uint32_t s_mic_feed_bytes = 0;

void afe_feed_mic_data(const int16_t *mic_data, int samples) {
  if (!s_mic_buf || !mic_data || samples <= 0) {
    return;
  }

  // mic_data is interleaved L/R
  size_t bytes = samples * AFE_MIC_CHANNELS * sizeof(int16_t);
  BaseType_t ret = xRingbufferSend(s_mic_buf, mic_data, bytes, 0);

  s_mic_feed_count++;
  if (ret == pdTRUE) {
    s_mic_feed_bytes += bytes;
  }

  // Log periodically (Frequent debug)
  // if (s_mic_feed_count % 20 == 1) {
  //   ESP_LOGI(TAG,
  //            "afe_feed_mic_data: calls=%" PRIu32 " bytes=%" PRIu32
  //            " last_ret=%d samples=%d",
  //            s_mic_feed_count, s_mic_feed_bytes, ret, samples);
  // }
}

void afe_feed_echo_ref(const int16_t *ref_data, int samples) {
  if (!s_echo_ref_buf || !ref_data || samples <= 0) {
    return;
  }

  size_t bytes = samples * sizeof(int16_t);
  xRingbufferSend(s_echo_ref_buf, ref_data, bytes, 0);
}

// Debug counter for logging rate limiting
static uint32_t s_fetch_count = 0;
static uint32_t s_fetch_fail_count = 0;

int afe_fetch_output(int16_t *output, int max_samples) {
  if (!s_afe_data || !s_afe_iface || !output || max_samples <= 0) {
    return 0;
  }

  afe_fetch_result_t *result = s_afe_iface->fetch(s_afe_data);
  s_fetch_count++;

  if (!result) {
    s_fetch_fail_count++;
    // Log every ~2 seconds to avoid spam
    if (s_fetch_fail_count % 100 == 1) {
      ESP_LOGW(TAG, "AFE fetch returned NULL (fail#%" PRIu32 "/%" PRIu32 ")",
               s_fetch_fail_count, s_fetch_count);
    }
    return 0;
  }

  if (result->ret_value != 0) {
    s_fetch_fail_count++;
    if (s_fetch_fail_count % 100 == 1) {
      ESP_LOGW(TAG, "AFE fetch ret=%d (fail#%" PRIu32 "/%" PRIu32 ")",
               result->ret_value, s_fetch_fail_count, s_fetch_count);
    }
    return 0;
  }

  // Update VAD state
  bool prev_speech = s_speech_detected;
  s_speech_detected = (result->vad_state == AFE_VAD_SPEECH);

  // Call VAD callback on state change
  if (s_vad_callback && s_speech_detected != prev_speech) {
    ESP_LOGI(TAG, ">>> VAD CHANGE: %s -> %s (callback=%s)",
             prev_speech ? "SPEECH" : "SILENCE",
             s_speech_detected ? "SPEECH" : "SILENCE",
             s_vad_callback ? "registered" : "NULL");
    s_vad_callback(s_speech_detected);
  }

  // Debug log VAD state periodically
  if (s_fetch_count % 500 == 0) {
    ESP_LOGI(TAG, "AFE: fetches=%" PRIu32 " fails=%" PRIu32 " vad=%s",
             s_fetch_count, s_fetch_fail_count,
             s_speech_detected ? "SPEECH" : "silence");
  }

  // Copy output audio
  int copy_samples = result->data_size / sizeof(int16_t);
  if (copy_samples > max_samples) {
    copy_samples = max_samples;
  }

  memcpy(output, result->data, copy_samples * sizeof(int16_t));
  return copy_samples;
}

bool afe_is_speech_detected(void) { return s_speech_detected; }

void afe_register_vad_callback(afe_vad_callback_t callback) {
  s_vad_callback = callback;
}

void afe_deinit(void) {
  if (!s_afe_data) {
    return;
  }

  s_running = false;
  if (s_afe_feed_task_handle) {
    vTaskDelay(pdMS_TO_TICKS(100));
    s_afe_feed_task_handle = NULL;
  }
  if (s_afe_fetch_task_handle) {
    s_afe_fetch_task_handle = NULL;
  }

  s_afe_iface->destroy(s_afe_data);
  s_afe_data = NULL;
  s_afe_iface = NULL;

  if (s_echo_ref_buf) {
    vRingbufferDelete(s_echo_ref_buf);
    s_echo_ref_buf = NULL;
  }

  if (s_mic_buf) {
    vRingbufferDelete(s_mic_buf);
    s_mic_buf = NULL;
  }

  ESP_LOGI(TAG, "AFE deinitialized");
}

// ============================================================================
// COMPLETE I2S → AFE → OUTPUT PIPELINE
// ============================================================================

#include "dsp.h"
#include "esp_task_wdt.h" // Added for WDT reset
#include "i2s_mic.h"

// Output ringbuffer decl moved to top
// Pipeline task vars (Restored)
static TaskHandle_t s_pipeline_task_handle = NULL;
static volatile bool s_pipeline_running = false;

// Pipeline statistics
static uint32_t s_pipeline_feeds = 0;

static void i2s_reader_task(void *arg) {
  ESP_LOGI(TAG, "I2S reader task started");

  // Get chunk sizes from AFE
  int feed_chunk = s_afe_iface->get_feed_chunksize(s_afe_data);
  ESP_LOGI(TAG, "Feed chunk size: %d", feed_chunk);

  // Allocate I2S buffer
  int32_t *i2s_raw =
      heap_caps_malloc(feed_chunk * 2 * sizeof(int32_t), MALLOC_CAP_DMA);
  // Interleaved buffer for afe_feed_mic_data
  int16_t *feed_buf =
      heap_caps_malloc(feed_chunk * AFE_TOTAL_CHANNELS * sizeof(int16_t),
                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

  if (!i2s_raw || !feed_buf) {
    ESP_LOGE(TAG, "Buffer allocation failed!");
    if (i2s_raw)
      free(i2s_raw);
    if (feed_buf)
      free(feed_buf);
    vTaskDelete(NULL);
    return;
  }

  ESP_LOGI(TAG, "I2S Reader: Entering main loop");
  uint32_t loop_count = 0;

  while (s_pipeline_running) {
    loop_count++;
    // 1. Read from I2S (blocking up to 100ms)
    size_t bytes_read = 0;
    esp_err_t ret = i2s_mic_read(i2s_raw, feed_chunk * 8, &bytes_read, 100);

    if (ret != ESP_OK && ret != ESP_ERR_TIMEOUT) {
      if (loop_count % 50 == 0)
        ESP_LOGW(TAG, "I2S Read Error: ret=%d", ret);
      vTaskDelay(pdMS_TO_TICKS(1));
      continue;
    }

    if (bytes_read == 0) {
      continue;
    }

    // Process whatever we got (robust against partial reads)
    int samples_to_process = bytes_read / 8; // 32-bit * 2 channels = 8 bytes

    // 2. Convert and interleave
    // 2. Convert, interleave, and calculate proximity
    int32_t max_front = 0;
    int32_t max_rear = 0;

    for (int i = 0; i < samples_to_process; i++) {
      int16_t left = dsp_inmp441_to_16bit(i2s_raw[i * 2]);
      int16_t right = dsp_inmp441_to_16bit(i2s_raw[i * 2 + 1]);

      if (abs(left) > max_front)
        max_front = abs(left);
      if (abs(right) > max_rear)
        max_rear = abs(right);

      feed_buf[i * AFE_TOTAL_CHANNELS + 0] = left;
      feed_buf[i * AFE_TOTAL_CHANNELS + 1] = right;
    }

    // Store raw front amplitude for VAD to use (bypass NS attenuation)
    atomic_store(&s_last_max_front, max_front);

    // Proximity logic: Front mic must be significantly louder than rear
    // Use a hold timer to prevent flickering (if close, stay close for 1s)
    static int64_t s_proximity_hold_until = 0;
    int64_t now_reader = esp_timer_get_time() / 1000;

    if (max_front > VAD_AMP_THRESHOLD) {
      float ratio =
          (max_rear > 0) ? ((float)max_front / (float)max_rear) : 100.0f;
      bool current_close = (ratio >= CFG_PROXIMITY_RATIO_THRESHOLD);

      if (current_close) {
        s_proximity_hold_until = now_reader + 1000; // Hold for 1000ms
      }

      bool effective_close = (now_reader < s_proximity_hold_until);
      atomic_store(&s_proximity_check_passed, effective_close);

      // Debug ratio (Always print to verify levels)
      if (s_pipeline_feeds % 50 == 0) {
        ESP_LOGI(TAG, "Proximity: Front=%d Rear=%d Ratio=%.2f Close=%d (Held)",
                 (int)max_front, (int)max_rear, ratio, effective_close);
      }
    } else {
      // If signal too weak, maintain hold if active, otherwise false
      bool effective_close = (now_reader < s_proximity_hold_until);
      atomic_store(&s_proximity_check_passed, effective_close);
    }

    // 3. Feed to ringbuffer (this wakes up afe_task)
    afe_feed_mic_data(feed_buf, samples_to_process);

    s_pipeline_feeds++;
  }

  free(i2s_raw);
  free(feed_buf);
  ESP_LOGI(TAG, "I2S reader task stopped");
  vTaskDelete(NULL);
}

bool afe_start_processing_pipeline(void) {
  if (!s_afe_data) {
    ESP_LOGE(TAG, "AFE not initialized!");
    return false;
  }

  if (s_pipeline_running) {
    ESP_LOGW(TAG, "Pipeline already running");
    return true;
  }

  // Create output ringbuffer
  s_output_buf = xRingbufferCreate(OUTPUT_BUF_SIZE, RINGBUF_TYPE_BYTEBUF);
  if (!s_output_buf) {
    ESP_LOGE(TAG, "Failed to create output ringbuffer");
    return false;
  }

  // Start pipeline task (now simple reader)
  s_pipeline_running = true;
  // Run on CPU1 to avoid starving CPU0 system tasks (with priority 5)
  // i2s_reader_task is IO bound (blocks on I2S read), so it works well.
  BaseType_t ret = xTaskCreatePinnedToCore(i2s_reader_task, "i2s_reader", 4096,
                                           NULL, 5, &s_pipeline_task_handle, 1);

  if (ret != pdPASS) {
    ESP_LOGE(TAG, "Failed to create pipeline task");
    vRingbufferDelete(s_output_buf);
    s_output_buf = NULL;
    s_pipeline_running = false;
    return false;
  }

  ESP_LOGI(TAG, "I2S→AFE→Output pipeline started");
  return true;
}

int afe_get_processed_audio(int16_t *output, int max_samples) {
  if (!s_output_buf || !output || max_samples <= 0) {
    return 0;
  }

  size_t bytes_wanted = max_samples * sizeof(int16_t);
  size_t item_size = 0;

  // Non-blocking receive
  void *data =
      xRingbufferReceiveUpTo(s_output_buf, &item_size, 0, bytes_wanted);

  if (!data || item_size == 0) {
    return 0;
  }

  memcpy(output, data, item_size);
  vRingbufferReturnItem(s_output_buf, data);

  return item_size / sizeof(int16_t);
}
