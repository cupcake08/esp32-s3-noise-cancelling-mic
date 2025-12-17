# ESP32-S3 Dual-Mic Noise Cancelling USB Microphone

This project turns an ESP32-S3 into a high-quality **USB Audio Class (UAC)** microphone with advanced **Dual-Microphone Beamforming** and **Noise Cancellation** designed for noisy shop counter environments.

## 🌟 Features

- **USB Audio Class 1.0**: Plug-and-play on macOS, Windows, and Linux (no drivers needed).
- **Dual Signal Processing Pipeline**:
  - **Endfire Beamformer**: Uses delay-and-subtract (cardioid pattern) to focus on the speaker in front and reject rear noise.
  - **NLMS Adaptive Filter**: 32-tap adaptive filter to cancel residual complex noise.
  - **Double-Talk Detection**: Freezes adaptation when the user speaks to prevent distortion.
  - **Noise Gate**: Silences background hiss during pauses.
  - **AGC (Automatic Gain Control)**: Normalizes volume levels for consistent output.
  - **Soft Limiter**: Prevents clipping and harsh distortion.
- **High Performance**: Runs efficient floating-point DSP on ESP32-S3.
- **Modular Codebase**: Clean, SOLID-inspired C architecture.

## 🛠 Hardware Setup

You need:
- **ESP32-S3** Development Board
- 2x **INMP441** I2S Omnidirectional Microphones

### Wiring Diagram

Both microphones share the I2S bus. The **L/R** pin determines the channel and role.

| Signal | ESP32-S3 Pin | Front Mic (Customer) | Rear Mic (Noise) |
|:------:|:------------:|:--------------------:|:----------------:|
| **VDD**| 3.3V         | VDD                  | VDD              |
| **GND**| GND          | GND                  | GND              |
| **SCK**| GPIO 2       | SCK                  | SCK              |
| **WS** | GPIO 3       | WS                   | WS               |
| **SD** | GPIO 5       | SD                   | SD               |
| **L/R**| —            | **GND** (Left Ch)    | **VDD** (Right Ch)|

> **Note**: The mics must be placed approximately **65mm apart** for the beamforming delay to match the default configuration. Front mic faces the user; Rear mic faces the noise source (e.g., street).

## 🚀 How to Build & Flash

This project uses **ESP-IDF** (v5.x recommended).

1.  **Clone the repository**:
    ```bash
    git clone https://github.com/yourusername/esp32-uac-beamforming.git
    cd esp32-uac-beamforming
    ```

2.  **Build**:
    ```bash
    idf.py build
    ```

3.  **Flash & Monitor**:
    ```bash
    idf.py flash monitor
    ```

4.  **Connect**:
    *   Connect the ESP32-S3 USB OTG port to your computer.
    *   Select **"ESP UAC Device"** as your input device in Sound Settings or Audio MIDI Setup.
    *   **Rate**: 16,000 Hz / 16-bit.

## ⚙️ Configuration

All tunable parameters are located in `main/config.h`. You can adjust:

- **Mic Spacing**: `CFG_MIC_SPACING_MM` (Default: 65mm)
- **Noise Gate Threshold**: `CFG_NOISE_GATE_THRESH`
- **AGC Target**: `CFG_TARGET_RMS`
- **I2S Pins**: `CFG_I2S_PIN_*`

## 📂 Project Structure

```
main/
├── config.h      # System-wide configuration constants
├── main.c        # Application entry point
├── dsp.c/.h      # Signal processing (Beamformer, NLMS, AGC)
├── i2s_mic.c/.h  # I2S driver for dual INMP441
└── usb_audio.c/.h# USB Audio Class 1.0 handling
```

## 📈 Roadmap (Phase 2)

See [phase2.md](phase2.md) for planned improvements:
- FFT-based Coherence Suppression
- Wiener Post-Filtering
- Machine Learning VAD

## License

MIT License
