/**
 * @file dsp.c
 * @brief Digital Signal Processing implementation
 */

#include "dsp.h"
#include "config.h"
#include "fft_processing.h"
#include <math.h>
#include <string.h>

// ============================================================================
// PRIVATE STATE
// ============================================================================

// High-pass filter state (for DC offset removal)
// Single-pole IIR: y[n] = alpha * (y[n-1] + x[n] - x[n-1])
// alpha = 0.995 gives ~80Hz cutoff at 16kHz sample rate
static float s_hp_prev_in = 0.0f;
static float s_hp_prev_out = 0.0f;

// Beamformer delay buffer
static int16_t s_rear_delay_buffer[CFG_DELAY_SAMPLES + 1];
static int s_delay_idx = 0;

// NLMS filter state
static float s_nlms_weights[CFG_NLMS_FILTER_LEN];
static float s_nlms_buffer[CFG_NLMS_FILTER_LEN];

// AGC state
static float s_agc_gain = 1.0f;

// Noise gate state (0.0 = closed/silent, 1.0 = open/pass through)
static float s_gate_gain = 0.0f;

// Current audio RMS (for voice activity detection)
static float s_current_rms = 0.0f;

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
  s_gate_gain = 0.0f;
  s_current_rms = 0.0f;
  s_hp_prev_in = 0.0f;
  s_hp_prev_out = 0.0f;
}

float dsp_get_current_rms(void) { return s_current_rms; }

int16_t dsp_inmp441_to_16bit(int32_t raw) {
  // INMP441: 24-bit left-aligned in 32-bit word
  // Shift right 16 bits to get upper 16 bits
  int32_t sample = raw >> 16;
  return clamp_16bit((float)sample);
}

void dsp_beamform(const int16_t *front, const int16_t *rear, int16_t *output,
                  int count) {
  // Delay-and-subtract beamformer
  // Creates a cardioid pickup pattern: enhances front, attenuates rear
  for (int i = 0; i < count; i++) {
    // Get delayed rear sample (compensates for mic spacing)
    int read_idx = (s_delay_idx + 1) % (CFG_DELAY_SAMPLES + 1);
    int16_t rear_delayed = s_rear_delay_buffer[read_idx];

    // Store current rear sample in delay buffer
    s_rear_delay_buffer[s_delay_idx] = rear[i];
    s_delay_idx = read_idx;

    // Subtract rear from front with ratio control
    // Ratio < 1.0 means less aggressive cancellation (less harshness)
    float beamformed =
        (float)front[i] - CFG_BEAMFORM_RATIO * (float)rear_delayed;
    output[i] = clamp_16bit(beamformed);
  }
}

void dsp_nlms_filter(int16_t *primary, const int16_t *reference, int count) {
  // Compute energies for double-talk detection
  float primary_energy = 0.0f, ref_energy = 0.0f;
  for (int i = 0; i < count; i++) {
    primary_energy += (float)primary[i] * (float)primary[i];
    ref_energy += (float)reference[i] * (float)reference[i];
  }
  primary_energy = sqrtf(primary_energy / (float)count);
  ref_energy = sqrtf(ref_energy / (float)count);

  // Freeze adaptation during speech (double-talk)
  bool freeze = detect_double_talk(primary_energy, ref_energy);

  // Apply NLMS with blending for conservative output
  for (int i = 0; i < count; i++) {
    float original = (float)primary[i];
    float filtered = nlms_filter_sample(original, (float)reference[i], freeze);

    // Blend between original and filtered (CFG_NLMS_RATIO controls
    // aggressiveness)
    float blended =
        original * (1.0f - CFG_NLMS_RATIO) + filtered * CFG_NLMS_RATIO;
    primary[i] = clamp_16bit(blended);
  }
}

void dsp_highpass_filter(int16_t *samples, int count) {
  // Single-pole IIR high-pass filter
  // y[n] = alpha * (y[n-1] + x[n] - x[n-1])
  // alpha = 0.995 gives ~80Hz cutoff at 16kHz sample rate
  const float alpha = 0.995f;

  for (int i = 0; i < count; i++) {
    float input = (float)samples[i];
    float output = alpha * (s_hp_prev_out + input - s_hp_prev_in);
    s_hp_prev_in = input;
    s_hp_prev_out = output;
    samples[i] = clamp_16bit(output);
  }
}

void dsp_soft_limit(int16_t *samples, int count) {
  // Apply soft clipping to prevent harsh distortion on loud sounds
  for (int i = 0; i < count; i++) {
    float s = soft_clip((float)samples[i]);
    samples[i] = clamp_16bit(s);
  }
}

void dsp_noise_gate(int16_t *samples, int count) {
  // Compute frame RMS for smooth gate decision
  float rms = compute_rms(samples, count);

  // Hysteresis: different thresholds for opening/closing
  float target_gain;
  if (rms > CFG_NOISE_GATE_OPEN_THRESH) {
    target_gain = 1.0f; // Open gate
  } else if (rms < CFG_NOISE_GATE_CLOSE_THRESH) {
    target_gain = 0.0f; // Close gate
  } else {
    // In hysteresis zone - maintain current state
    target_gain = s_gate_gain;
  }

  // Smooth gain transition with attack/release
  float rate = (target_gain > s_gate_gain) ? CFG_NOISE_GATE_ATTACK
                                           : CFG_NOISE_GATE_RELEASE;
  s_gate_gain = s_gate_gain + rate * (target_gain - s_gate_gain);

  // Clamp gate gain
  if (s_gate_gain < 0.01f)
    s_gate_gain = 0.0f;
  if (s_gate_gain > 0.99f)
    s_gate_gain = 1.0f;

  // Apply smooth gate gain to all samples
  for (int i = 0; i < count; i++) {
    samples[i] = (int16_t)((float)samples[i] * s_gate_gain);
  }
}

void dsp_agc(int16_t *samples, int count) {
  // Compute current RMS level
  float current_rms = compute_rms(samples, count);

  // Only adjust if there's significant signal
  if (current_rms > 100.0f) {
    // Store for voice activity detection
    s_current_rms = current_rms;
    // Calculate target gain
    float target_gain = CFG_TARGET_RMS / current_rms;

    // Clamp gain to reasonable range
    if (target_gain > CFG_MAX_GAIN) {
      target_gain = CFG_MAX_GAIN;
    }
    if (target_gain < 0.1f) {
      target_gain = 0.1f;
    }

    // Smooth gain transition (attack/release)
    s_agc_gain = 0.95f * s_agc_gain + 0.05f * target_gain;
  }

  // Apply gain
  for (int i = 0; i < count; i++) {
    float s = (float)samples[i] * s_agc_gain;
    samples[i] = clamp_16bit(s);
  }
}

void dsp_process_pipeline(const int16_t *front, const int16_t *rear,
                          int16_t *output, int count) {
  // Convert to 16-bit first (caller should pass raw 32-bit if needed)
  // This function assumes front/rear are already 16-bit

  // Stage 0: Beamformer
  dsp_beamform(front, rear, output, count);

  // Stage 1: NLMS adaptive filter
  dsp_nlms_filter(output, rear, count);

  // Stage 2: High-pass filter
  dsp_highpass_filter(output, count);

  // Stage 3: Soft limiter
  dsp_soft_limit(output, count);

  // Stage 4: Noise gate
  dsp_noise_gate(output, count);

  // Stage 5: Spectral subtraction (FFT-based)
  fft_spectral_subtract(output, count);

  // Stage 6: AGC
  dsp_agc(output, count);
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

    // === STAGE 3: NOISE GATE (legacy - use open thresh) ===
    if (fabsf(cleaned) < CFG_NOISE_GATE_OPEN_THRESH) {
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
