/**
 * @file dsp.c
 * @brief Digital Signal Processing implementation
 */

#include "dsp.h"
#include "config.h"
#include <math.h>
#include <string.h>

// ============================================================================
// PRIVATE STATE
// ============================================================================

// Beamformer delay buffer
static int16_t s_rear_delay_buffer[CFG_DELAY_SAMPLES + 1];
static int s_delay_idx = 0;

// NLMS filter state
static float s_nlms_weights[CFG_NLMS_FILTER_LEN];
static float s_nlms_buffer[CFG_NLMS_FILTER_LEN];

// AGC state
static float s_agc_gain = 1.0f;

// ============================================================================
// PRIVATE FUNCTIONS
// ============================================================================

/**
 * @brief Detect if speech is present (for NLMS freeze)
 */
static bool detect_double_talk(float primary_energy, float ref_energy) {
  if (ref_energy < 1e-6f) {
    return true; // No reference = assume speech
  }
  return (primary_energy / ref_energy) > CFG_DTD_THRESHOLD;
}

/**
 * @brief NLMS adaptive filter - single sample
 */
static float nlms_filter_sample(float primary, float reference, bool freeze) {
  // Shift delay line
  for (int i = CFG_NLMS_FILTER_LEN - 1; i > 0; i--) {
    s_nlms_buffer[i] = s_nlms_buffer[i - 1];
  }
  s_nlms_buffer[0] = reference;

  // Compute filter output (noise estimate)
  float noise_est = 0.0f;
  for (int i = 0; i < CFG_NLMS_FILTER_LEN; i++) {
    noise_est += s_nlms_weights[i] * s_nlms_buffer[i];
  }

  // Error signal (cleaned output)
  float error = primary - noise_est;

  // Update weights if not frozen
  if (!freeze) {
    float power = CFG_NLMS_EPSILON;
    for (int i = 0; i < CFG_NLMS_FILTER_LEN; i++) {
      power += s_nlms_buffer[i] * s_nlms_buffer[i];
    }
    float norm_mu = CFG_NLMS_MU / power;
    for (int i = 0; i < CFG_NLMS_FILTER_LEN; i++) {
      s_nlms_weights[i] += norm_mu * error * s_nlms_buffer[i];
    }
  }

  return error;
}

/**
 * @brief Compute RMS of a buffer
 */
static float compute_rms(const int16_t *buf, int len) {
  float sum = 0.0f;
  for (int i = 0; i < len; i++) {
    float s = (float)buf[i];
    sum += s * s;
  }
  return sqrtf(sum / (float)len);
}

/**
 * @brief Apply soft clipping to prevent harsh distortion
 */
static inline float soft_clip(float sample) {
  if (sample > CFG_SOFT_CLIP_THRESH) {
    return CFG_SOFT_CLIP_THRESH + (sample - CFG_SOFT_CLIP_THRESH) * 0.1f;
  } else if (sample < -CFG_SOFT_CLIP_THRESH) {
    return -CFG_SOFT_CLIP_THRESH + (sample + CFG_SOFT_CLIP_THRESH) * 0.1f;
  }
  return sample;
}

/**
 * @brief Clamp to 16-bit range
 */
static inline int16_t clamp_16bit(float sample) {
  if (sample > 32767.0f)
    return 32767;
  if (sample < -32768.0f)
    return -32768;
  return (int16_t)sample;
}

// ============================================================================
// PUBLIC FUNCTIONS
// ============================================================================

void dsp_init(void) {
  memset(s_rear_delay_buffer, 0, sizeof(s_rear_delay_buffer));
  memset(s_nlms_weights, 0, sizeof(s_nlms_weights));
  memset(s_nlms_buffer, 0, sizeof(s_nlms_buffer));
  s_delay_idx = 0;
  s_agc_gain = 1.0f;
}

int16_t dsp_inmp441_to_16bit(int32_t raw) {
  // INMP441: 24-bit left-aligned in 32-bit word
  // Shift right 16 bits to get upper 16 bits
  int32_t sample = raw >> 16;
  return clamp_16bit((float)sample);
}

void dsp_process_frame(const int16_t *front, const int16_t *rear,
                       int16_t *output, int samples) {
  // Compute energies for double-talk detection
  float front_energy = 0.0f, rear_energy = 0.0f;
  for (int i = 0; i < samples; i++) {
    front_energy += (float)front[i] * (float)front[i];
    rear_energy += (float)rear[i] * (float)rear[i];
  }
  front_energy = sqrtf(front_energy / (float)samples);
  rear_energy = sqrtf(rear_energy / (float)samples);
  bool dtd_freeze = detect_double_talk(front_energy, rear_energy);

  // Process each sample through pipeline
  for (int i = 0; i < samples; i++) {
    // === STAGE 1: BEAMFORMER ===
    int read_idx = (s_delay_idx + 1) % (CFG_DELAY_SAMPLES + 1);
    int16_t rear_delayed = s_rear_delay_buffer[read_idx];
    s_rear_delay_buffer[s_delay_idx] = rear[i];
    s_delay_idx = read_idx;

    float beamformed = (float)front[i] - (float)rear_delayed;

    // === STAGE 2: NLMS ADAPTIVE FILTER ===
    float cleaned = nlms_filter_sample(beamformed, (float)rear[i], dtd_freeze);

    // === STAGE 3: NOISE GATE ===
    if (fabsf(cleaned) < CFG_NOISE_GATE_THRESH) {
      cleaned = 0.0f;
    }

    // === STAGE 4: SOFT LIMITER ===
    cleaned = soft_clip(cleaned);

    output[i] = clamp_16bit(cleaned);
  }

  // === STAGE 5: AGC ===
  float current_rms = compute_rms(output, samples);
  if (current_rms > 1.0f) {
    float target_gain = CFG_TARGET_RMS / current_rms;
    if (target_gain > CFG_MAX_GAIN)
      target_gain = CFG_MAX_GAIN;
    if (target_gain < 0.5f)
      target_gain = 0.5f;
    s_agc_gain = 0.95f * s_agc_gain + 0.05f * target_gain;
  }

  for (int i = 0; i < samples; i++) {
    float s = (float)output[i] * s_agc_gain;
    output[i] = clamp_16bit(s);
  }
}

float dsp_get_agc_gain(void) { return s_agc_gain; }
