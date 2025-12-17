# Phase 2: Advanced DSP Techniques

## Project Context

**Hardware**: ESP32-S3 with dual INMP441 microphones (endfire array)
**Use Case**: Shop counter microphone for capturing customer speech in noisy environment
**Sample Rate**: 16kHz, 16-bit mono output over USB Audio

## Phase 1 (Completed) ✅

| Feature | Status | File |
|---------|--------|------|
| Endfire beamformer (delay-subtract) | ✅ Done | `main/dsp.c` |
| NLMS adaptive filter (32 taps) | ✅ Done | `main/dsp.c` |
| Double-talk detection | ✅ Done | `main/dsp.c` |
| Noise gate | ✅ Done | `main/dsp.c` |
| AGC + soft limiter | ✅ Done | `main/dsp.c` |
| Modular Refactoring | ✅ Done | `dsp.c`, `i2s_mic.c`, `usb_audio.c` |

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

**Implementation Details**:
- Add processing to `main/dsp.c`:
  - `dsp_process_fft()` function
  - Overlap-add buffering
- Add config to `main/config.h`:
  - `#define CFG_FFT_SIZE 256`
- **Resources**:
  - ESP-DSP `dsps_fft2r_fc32`
  - ~2KB RAM for buffers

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

**Integration**:
- Add to `dsp_process_frame()` in `main/dsp.c` (or new frequency domain handler)
- Use VAD state from `detect_double_talk()` to update noise estimate

---

### 3. Spectral Subtraction (Simpler Alternative)

**Purpose**: Quick-and-dirty noise reduction if Wiener is too complex.

**Algorithm**:
```
Y(k) = X(k) - α * N(k)
```

**Files to Modify**:
- `main/dsp.c`: Implement spectral subtraction logic
- `main/dsp.h`: Expose control functions

---

## Files to Modify

| File | Changes |
|------|---------|
| `main/dsp.c` | Add Frequency Domain processing (FFT, Coherence, etc.) |
| `main/dsp.h` | Add new public API for spectral features |
| `main/config.h` | Add FFT size, window type, overlap parameters |
| `main/CMakeLists.txt` | Ensure `esp-dsp` is linked (already done) |

---

## References

- [ESP-DSP FFT Documentation](https://docs.espressif.com/projects/esp-dsp/en/latest/esp-dsp-apis-reference.html)
- [Speech Enhancement: Theory and Practice](https://www.springer.com/gp/book/9783642002953)
- [Microphone Array Signal Processing](https://www.springer.com/gp/book/9783540786115)
