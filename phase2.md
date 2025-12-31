# Phase 2: Frequency-Domain DSP Enhancements

## Project Context

**Hardware**: ESP32-S3 with dual INMP441 microphones (endfire array)  
**Use Case**: Shop counter microphone for capturing customer speech in noisy environment  
**Sample Rate**: 16kHz, 16-bit mono output over USB Audio

---

## Phase 1 (Completed) ✅

| Feature | Status | File |
|---------|--------|------|
| Endfire beamformer (delay-subtract) | ✅ Done | `dsp.c` |
| NLMS adaptive filter (32 taps) | ✅ Done | `dsp.c` |
| Double-talk detection | ✅ Done | `dsp.c` |
| Smooth noise gate (hysteresis) | ✅ Done | `dsp.c` |
| AGC + soft limiter | ✅ Done | `dsp.c` |
| High-pass filter | ✅ Done | `dsp.c` |
| Unified `dsp_process_pipeline()` | ✅ Done | `dsp.c` |

---

## Phase 2 Progress

### Stage 1: Spectral Subtraction ✅ IMPLEMENTED

| Task | Status |
|------|--------|
| ESP-DSP FFT integration | ✅ Done |
| FFT wrapper (`fft_processing.c/.h`) | ✅ Done |
| Overlap-add buffering | ✅ Done |
| Noise estimation during silence | ✅ Done |
| Spectral subtraction | ✅ Done |
| Pipeline integration (Stage 5) | ✅ Done |
| Testing & tuning | ⏳ Pending |

**Config parameters** (`config.h`):
```c
CFG_FFT_SIZE = 256
CFG_FFT_OVERLAP = 128
CFG_SPECTRAL_SUB_FACTOR = 1.0  // Subtraction strength
CFG_SPECTRAL_FLOOR = 0.01     // Minimum gain
```

---

### Stage 2: Wiener Post-Filter ⏳ NEXT

**Purpose**: Optimal frequency-domain noise suppression using SNR estimation.

**Algorithm**:
```
1. Estimate noise spectrum P_noise(k) during silence
**Changes needed**:
- Modify `fft_processing.c` to compute Wiener gain instead of simple subtraction
- Use VAD/noise gate state to trigger noise estimate updates

---

### Stage 3: Coherence-Based Suppression ⏳ FUTURE

**Purpose**: Suppress diffuse noise using inter-microphone coherence.

**Algorithm**:
```
1. FFT both mic signals → F_front[k], F_rear[k]
2. Compute coherence: γ²(k) = |Pxy(k)|² / (Pxx(k) * Pyy(k))
3. High coherence = single source (keep)
4. Low coherence = diffuse noise (attenuate)
```

**Changes needed**:
- Pass both front and rear samples to FFT processing
- Compute cross-spectrum and auto-spectra
- Apply coherence-based gain mask

---

## Current DSP Pipeline

```
Stage 0: Beamformer (delay-subtract)
Stage 1: NLMS adaptive filter
Stage 2: High-pass filter
Stage 3: Soft limiter
Stage 4: Noise gate (smooth, hysteresis)
Stage 5: Spectral subtraction ← NEW (FFT-based)
Stage 6: AGC
```

---

## Files Modified in Phase 2

| File | Changes |
|------|---------|
| `fft_processing.c` | NEW - FFT wrapper, spectral subtraction |
| `fft_processing.h` | NEW - Public API |
| `config.h` | Added FFT parameters |
| `dsp.c` | Integrated `fft_spectral_subtract()` |
| `main.c` | Added `fft_init()` |
| `CMakeLists.txt` | Added esp-dsp dependency |

---

## Future Roadmap ⏳

| Feature | Description | Priority |
|---------|-------------|----------|
| **Wiener Post-Filter** | Optimal noise suppression using SNR estimation | High |
| **Coherence Suppression** | Diffuse noise rejection using inter-mic coherence | Medium |
| **BLE Event Output** | Send detection JSON wirelessly (single-cable setup) | Medium |
| **OTA Updates** | Over-the-air firmware updates via Wi-Fi/BLE | Low |
| **AEC Integration** | Acoustic Echo Cancellation for full-duplex comms | Low |

---

## References

- [ESP-DSP FFT Documentation](https://docs.espressif.com/projects/esp-dsp/en/latest/esp-dsp-apis-reference.html)
- [Speech Enhancement: Theory and Practice](https://www.springer.com/gp/book/9783642002953)
