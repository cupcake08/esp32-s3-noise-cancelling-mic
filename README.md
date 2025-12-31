# ESP32-S3 Dual-Mic Noise Cancelling USB Microphone

High-quality **USB Audio Class (UAC)** microphone with **Dual-Microphone Beamforming** and advanced **DSP Noise Cancellation** for noisy environments.

## Features

- **USB Audio Class 1.0** – Plug-and-play on macOS, Windows, and Linux
- **16kHz / 16-bit** mono audio output
- **Dual-Mic Beamforming** – Cardioid pickup pattern for directional audio
- **NLMS Adaptive Filter** – Cancels residual correlated noise
- **Spectral Subtraction** – FFT-based noise reduction
- **Smooth Noise Gate** – Silences background during pauses (with hysteresis)
- **AGC** – Automatic gain control for consistent volume
- **Soft Limiter** – Prevents harsh clipping
- **Customer Detection** – PIR + voice activity for robust presence detection
- **BLE Event Output** – Wireless JSON notifications (macOS compatible)

## DSP Pipeline

```
┌─────────────┐   ┌─────────────┐   ┌─────────────┐
│ Front Mic   │──▶│ Beamformer  │──▶│ NLMS Filter │──▶
│ (Speaker)   │   │ (Cardioid)  │   │ (Adaptive)  │
└─────────────┘   └─────────────┘   └─────────────┘
      │                   ▲
      │                   │
┌─────────────┐           │
│ Rear Mic    │───────────┘
│ (Noise)     │
└─────────────┘

    ┌─────────────┐   ┌─────────────┐   ┌─────────────┐
──▶ │ HP Filter   │──▶│ Soft Limit  │──▶│ Noise Gate  │──▶
    │ (80Hz cut)  │   │ (Clip prot) │   │ (Hysteresis)│
    └─────────────┘   └─────────────┘   └─────────────┘

    ┌─────────────┐   ┌─────────────┐
──▶ │    AGC      │──▶│   USB Out   │
    │ (Normalize) │   │             │
    └─────────────┘   └─────────────┘
```

## Hardware

### Components
- ESP32-S3 Development Board
- 2× INMP441 I2S MEMS Microphones
- PIR Motion Sensor (HC-SR501 or similar)

### Wiring

**Dual Microphones (I2S)**
| Signal | ESP32-S3 | Front Mic | Rear Mic |
|--------|----------|-----------|----------|
| VDD    | 3.3V     | VDD       | VDD      |
| GND    | GND      | GND       | GND      |
| SCK    | GPIO 2   | SCK       | SCK      |
| WS     | GPIO 3   | WS        | WS       |
| SD     | GPIO 5   | SD        | SD       |
| L/R    | —        | **GND**   | **VDD**  |

**PIR Sensor**
| Signal | ESP32-S3 | PIR Sensor |
|--------|----------|------------|
| VCC    | 3.3V     | VCC        |
| GND    | GND      | GND        |
| OUT    | GPIO 4   | DO         |

> **Note**: Microphones must be ~65mm apart. Front mic faces the speaker; rear mic faces the noise source.

## Build & Flash

Requires ESP-IDF v5.x.

```bash
# Build
idf.py build

# Flash and monitor
idf.py flash monitor
```

Connect ESP32-S3 USB OTG port to computer and select **"ESP UAC Device"** as audio input.

## Configuration

All parameters in `main/config.h`:

### Beamforming
| Parameter | Default | Description |
|-----------|---------|-------------|
| `CFG_BEAMFORM_RATIO` | 0.8 | Rear subtraction (0.0-1.0) |
| `CFG_DELAY_SAMPLES` | 3 | Mic spacing delay |

### NLMS Filter
| Parameter | Default | Description |
|-----------|---------|-------------|
| `CFG_NLMS_MU` | 0.06 | Adaptation speed (0.01-0.1) |
| `CFG_NLMS_RATIO` | 0.5 | Blend ratio (0.0-1.0) |
| `CFG_NLMS_FILTER_LEN` | 32 | Filter taps |

### Noise Gate
| Parameter | Default | Description |
|-----------|---------|-------------|
| `CFG_NOISE_GATE_OPEN_THRESH` | 60 | RMS to open gate |
| `CFG_NOISE_GATE_CLOSE_THRESH` | 30 | RMS to close gate |
| `CFG_NOISE_GATE_ATTACK` | 0.5 | Opening speed |
| `CFG_NOISE_GATE_RELEASE` | 0.015 | Closing speed |

### AGC
| Parameter | Default | Description |
|-----------|---------|-------------|
| `CFG_TARGET_RMS` | 12000 | Target output level |
| `CFG_MAX_GAIN` | 12 | Maximum amplification |

## Tuning Guide

### If voice sounds rough/harsh:
1. Reduce `CFG_BEAMFORM_RATIO` → 0.4-0.6
2. Reduce `CFG_NLMS_RATIO` → 0.3-0.4
3. Reduce `CFG_NLMS_MU` → 0.03-0.05

### If voice sounds thin/hollow:
- Reduce both `CFG_BEAMFORM_RATIO` and `CFG_NLMS_RATIO`

### If words get cut off:
- Increase `CFG_NOISE_GATE_ATTACK` → 0.7
- Decrease `CFG_NOISE_GATE_RELEASE` → 0.01

### If too much background noise:
- Increase `CFG_NOISE_GATE_OPEN_THRESH` → 80-100
- Increase `CFG_NOISE_GATE_CLOSE_THRESH` → 40-50

## Project Structure

```
main/
├── config.h       # All tunable parameters
├── main.c         # Application entry point
├── dsp.c/.h       # DSP pipeline (beamformer, NLMS, AGC)
├── i2s_mic.c/.h   # I2S driver for dual INMP441
└── usb_audio.c/.h # USB Audio Class handling
```

## API Reference

```c
// Initialize DSP state
void dsp_init(void);

// Process complete pipeline (front + rear → output)
void dsp_process_pipeline(const int16_t *front, const int16_t *rear,
                          int16_t *output, int count);

// Individual stages (for custom pipelines)
void dsp_beamform(const int16_t *front, const int16_t *rear,
                  int16_t *output, int count);
void dsp_nlms_filter(int16_t *primary, const int16_t *reference, int count);
void dsp_highpass_filter(int16_t *samples, int count);
void dsp_soft_limit(int16_t *samples, int count);
void dsp_noise_gate(int16_t *samples, int count);
void dsp_agc(int16_t *samples, int count);

// Utility
int16_t dsp_inmp441_to_16bit(int32_t raw);
float dsp_get_agc_gain(void);
```

## License

MIT License
