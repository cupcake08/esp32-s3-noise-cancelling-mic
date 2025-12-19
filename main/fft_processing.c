/**
 * @file fft_processing.c
 * @brief FFT-based spectral subtraction for noise reduction
 *
 * Uses ESP-DSP FFT for frequency-domain processing.
 */

#include "fft_processing.h"
#include "config.h"
#include "dsps_fft2r.h"
#include "dsps_wind.h"
#include "esp_log.h"
#include <math.h>
#include <string.h>

static const char *TAG = "FFT";

// ============================================================================
// PRIVATE STATE
// ============================================================================

// FFT buffers (complex: real, imag, real, imag, ...)
static float *s_fft_input = NULL;      // Input buffer (windowed)
static float *s_fft_output = NULL;     // FFT output (complex)
static float *s_noise_spectrum = NULL; // Estimated noise magnitude spectrum
static float *s_window = NULL;         // Hann window

// Overlap-add state
static float *s_overlap_buf = NULL; // Previous frame overlap
static bool s_enabled = true;
static bool s_initialized = false;
static bool s_noise_estimated = false;

// ============================================================================
// PUBLIC FUNCTIONS
// ============================================================================

bool fft_init(void) {
  if (s_initialized) {
    return true;
  }

  ESP_LOGI(TAG, "Initializing FFT processing (size=%d)", CFG_FFT_SIZE);

  // Allocate buffers
  size_t complex_size = CFG_FFT_SIZE * 2 * sizeof(float);
  size_t real_size = CFG_FFT_SIZE * sizeof(float);
  size_t half_size = (CFG_FFT_SIZE / 2 + 1) * sizeof(float);

  s_fft_input = malloc(complex_size);
  s_fft_output = malloc(complex_size);
  s_noise_spectrum = malloc(half_size);
  s_window = malloc(real_size);
  s_overlap_buf = malloc(real_size);

  if (!s_fft_input || !s_fft_output || !s_noise_spectrum || !s_window ||
      !s_overlap_buf) {
    ESP_LOGE(TAG, "Buffer allocation failed!");
    return false;
  }

  // Initialize buffers
  memset(s_fft_input, 0, complex_size);
  memset(s_fft_output, 0, complex_size);
  memset(s_noise_spectrum, 0, half_size);
  memset(s_overlap_buf, 0, real_size);

  // Generate Hann window
  dsps_wind_hann_f32(s_window, CFG_FFT_SIZE);

  // Initialize FFT
  esp_err_t ret = dsps_fft2r_init_fc32(NULL, CFG_FFT_SIZE);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "FFT init failed: %s", esp_err_to_name(ret));
    return false;
  }

  s_initialized = true;
  ESP_LOGI(TAG, "FFT processing initialized");
  return true;
}

void fft_update_noise_estimate(const int16_t *samples, int count) {
  if (!s_initialized || count < CFG_FFT_SIZE) {
    return;
  }

  // Convert to float and apply window
  for (int i = 0; i < CFG_FFT_SIZE; i++) {
    s_fft_input[i * 2] = (float)samples[i] * s_window[i] / 32768.0f;
    s_fft_input[i * 2 + 1] = 0.0f; // Imaginary = 0
  }

  // Perform FFT
  dsps_fft2r_fc32(s_fft_input, CFG_FFT_SIZE);
  dsps_bit_rev_fc32(s_fft_input, CFG_FFT_SIZE);

  // Compute magnitude spectrum with smoothing
  float alpha = s_noise_estimated ? 0.9f : 0.5f; // Slower update after initial
  for (int i = 0; i <= CFG_FFT_SIZE / 2; i++) {
    float real = s_fft_input[i * 2];
    float imag = s_fft_input[i * 2 + 1];
    float mag = sqrtf(real * real + imag * imag);

    // Exponential smoothing
    s_noise_spectrum[i] = alpha * s_noise_spectrum[i] + (1.0f - alpha) * mag;
  }

  s_noise_estimated = true;
  ESP_LOGD(TAG, "Noise estimate updated");
}

void fft_spectral_subtract(int16_t *samples, int count) {
  if (!s_initialized || !s_enabled || !s_noise_estimated) {
    return;
  }

  if (count < CFG_FFT_SIZE) {
    return;
  }

  // Only process first CFG_FFT_SIZE samples (simplification for now)
  int process_count = (count < CFG_FFT_SIZE) ? count : CFG_FFT_SIZE;

  // Convert to float and apply window
  for (int i = 0; i < process_count; i++) {
    s_fft_input[i * 2] = (float)samples[i] * s_window[i] / 32768.0f;
    s_fft_input[i * 2 + 1] = 0.0f;
  }

  // Perform FFT
  dsps_fft2r_fc32(s_fft_input, CFG_FFT_SIZE);
  dsps_bit_rev_fc32(s_fft_input, CFG_FFT_SIZE);

  // Apply spectral subtraction
  for (int i = 0; i <= CFG_FFT_SIZE / 2; i++) {
    float real = s_fft_input[i * 2];
    float imag = s_fft_input[i * 2 + 1];
    float mag = sqrtf(real * real + imag * imag);
    float phase = atan2f(imag, real);

    // Subtract noise estimate
    float clean_mag = mag - CFG_SPECTRAL_SUB_FACTOR * s_noise_spectrum[i];

    // Apply spectral floor
    if (clean_mag < mag * CFG_SPECTRAL_FLOOR) {
      clean_mag = mag * CFG_SPECTRAL_FLOOR;
    }

    // Reconstruct complex value
    s_fft_output[i * 2] = clean_mag * cosf(phase);
    s_fft_output[i * 2 + 1] = clean_mag * sinf(phase);

    // Mirror for negative frequencies (except DC and Nyquist)
    if (i > 0 && i < CFG_FFT_SIZE / 2) {
      int mirror_idx = CFG_FFT_SIZE - i;
      s_fft_output[mirror_idx * 2] = s_fft_output[i * 2];
      s_fft_output[mirror_idx * 2 + 1] = -s_fft_output[i * 2 + 1];
    }
  }

  // Inverse FFT (use same function with conjugate trick)
  // Conjugate
  for (int i = 0; i < CFG_FFT_SIZE; i++) {
    s_fft_output[i * 2 + 1] = -s_fft_output[i * 2 + 1];
  }

  // Forward FFT
  dsps_fft2r_fc32(s_fft_output, CFG_FFT_SIZE);
  dsps_bit_rev_fc32(s_fft_output, CFG_FFT_SIZE);

  // Conjugate and scale
  float scale = 1.0f / (float)CFG_FFT_SIZE;
  for (int i = 0; i < CFG_FFT_SIZE; i++) {
    s_fft_output[i * 2] *= scale;
    s_fft_output[i * 2 + 1] = -s_fft_output[i * 2 + 1] * scale;
  }

  // Apply window and overlap-add
  for (int i = 0; i < process_count; i++) {
    float windowed = s_fft_output[i * 2] * s_window[i];

    // Overlap-add with previous frame
    if (i < CFG_FFT_OVERLAP) {
      windowed += s_overlap_buf[i + CFG_FFT_OVERLAP];
    }

    // Convert back to int16
    float sample = windowed * 32768.0f;
    if (sample > 32767.0f)
      sample = 32767.0f;
    if (sample < -32768.0f)
      sample = -32768.0f;
    samples[i] = (int16_t)sample;
  }

  // Save overlap for next frame
  for (int i = 0; i < CFG_FFT_OVERLAP; i++) {
    s_overlap_buf[i] =
        s_fft_output[(CFG_FFT_OVERLAP + i) * 2] * s_window[CFG_FFT_OVERLAP + i];
  }
}

bool fft_is_enabled(void) { return s_enabled; }

void fft_set_enabled(bool enable) {
  s_enabled = enable;
  ESP_LOGI(TAG, "Spectral subtraction %s", enable ? "enabled" : "disabled");
}
