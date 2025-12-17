# Phase 2: Advanced DSP Techniques

## Project Context

**Hardware**: ESP32-S3 with dual INMP441 microphones (endfire array)
**Use Case**: Shop counter microphone for capturing customer speech in noisy environment
**Sample Rate**: 16kHz, 16-bit mono output over USB Audio

## Phase 1 (Completed) ✅

| Feature | Status | File |
|---------|--------|------|
| Endfire beamformer (delay-subtract) | ✅ Done | `mic_test.c` |
| NLMS adaptive filter (32 taps) | ✅ Done | `mic_test.c` |
| Double-talk detection | ✅ Done | `mic_test.c` |
| Noise gate | ✅ Done | `mic_test.c` |
| AGC + soft limiter | ✅ Done | `mic_test.c` |

---

## Phase 2: Frequency-Domain Enhancements

### 1. FFT-Based Coherence Suppression

**Purpose**: Suppress diffuse noise (many sources, all directions) by measuring inter-mic coherence.

**Algorithm**:
```
1. FFT both mic signals → F_front[k], F_rear[k]
2. Compute coherence: γ²(k) = |Pxy(k)|² / (Pxx(k) * Pyy(k))
3. High coherence → single source (keep it)
   Low coherence → diffuse noise (attenuate it)
4. Apply gain: G(k) = coherence_to_gain(γ²(k))
5. Multiply beamformer output spectrum by G(k)
6. IFFT back to time domain
```

**ESP32-S3 Resources Needed**:
- FFT size: 256 or 512 samples
- ESP-DSP `dsps_fft2r_fc32` for FFT
- ~2KB additional RAM for complex buffers
- ~5-10% additional CPU

**Implementation Hint**:
```c
#include "dsps_fft2r.h"
#include "dsps_wind_hann.h"

// Use Hann window to reduce spectral leakage
float window[FFT_SIZE];
dsps_wind_hann_f32(window, FFT_SIZE);
```

---

### 2. Wiener Post-Filter

**Purpose**: Polish beamformer output by estimating and suppressing residual noise.

**Algorithm**:
```
1. Estimate noise spectrum P_noise(k) during silence
2. Compute SNR: SNR(k) = P_signal(k) / P_noise(k)
3. Wiener gain: G(k) = SNR(k) / (SNR(k) + 1)
4. Apply to beamformer output spectrum
```

**Noise Estimation**:
- Use VAD (Voice Activity Detection) to detect silence
- Update noise estimate only during silence
- Smooth estimate: P_noise = α * P_noise + (1-α) * current

**ESP-DSP Functions**:
```c
dsps_mul_f32()    // Element-wise multiply
dsps_add_f32()    // Element-wise add
dsps_sqrt_f32()   // Square root
```

---

### 3. Simple VAD (Voice Activity Detection)

**Purpose**: Needed for Wiener filter noise estimation and double-talk detection improvement.

**Algorithm** (Energy-based):
```c
float frame_energy = compute_rms(buffer, len);
float long_term_energy = 0.99f * long_term + 0.01f * frame_energy;

bool is_speech = (frame_energy > 2.0f * long_term_energy) && 
                 (frame_energy > MIN_SPEECH_ENERGY);
```

**Zero-Crossing Rate Enhancement**:
```c
int zcr = 0;
for (int i = 1; i < len; i++) {
    if ((buffer[i] > 0) != (buffer[i-1] > 0)) zcr++;
}
// Speech: medium ZCR, Noise: high ZCR, Silence: low ZCR
```

---

### 4. Spectral Subtraction (Simpler Alternative to Wiener)

**Purpose**: Quick-and-dirty noise reduction if Wiener is too complex.

**Algorithm**:
```
Y(k) = X(k) - α * N(k)
if Y(k) < β * N(k): Y(k) = β * N(k)  // Prevent negative energy
```

Where:
- X(k) = noisy signal spectrum
- N(k) = estimated noise spectrum
- α = oversubtraction factor (1.0 - 2.0)
- β = spectral floor (0.01 - 0.1)

---

## Phase 3: Future Enhancements

### Configurable Parameters via USB
- Allow host to adjust NLMS μ, noise gate threshold, gain
- Use USB HID or custom descriptor

### Multi-Band Processing
- Split spectrum into bands (low/mid/high)
- Apply different gains per band
- Better handling of different noise types

### Machine Learning VAD
- Train small NN for speech/noise classification
- ESP32-S3 can run small quantized models

---

## Resource Budget (Phase 2)

| Component | CPU | RAM |
|-----------|-----|-----|
| Current (Phase 1) | ~10% | ~400B |
| FFT/IFFT (256pt) | ~8% | ~2KB |
| Coherence | ~3% | ~256B |
| Wiener | ~5% | ~512B |
| **Total** | **~26%** | **~3KB** |

ESP32-S3 @ 240MHz has plenty of headroom for Phase 2.

---

## Files to Modify

| File | Changes |
|------|---------|
| `mic_test.c` | Add FFT processing, coherence calc |
| `CMakeLists.txt` | May need to add ESP-DSP FFT libs |
| `sdkconfig.defaults` | Enable ESP-DSP FFT optimizations |

---

## References

- [ESP-DSP FFT Documentation](https://docs.espressif.com/projects/esp-dsp/en/latest/esp-dsp-apis-reference.html)
- [Speech Enhancement: Theory and Practice](https://www.springer.com/gp/book/9783642002953)
- [Microphone Array Signal Processing](https://www.springer.com/gp/book/9783540786115)
