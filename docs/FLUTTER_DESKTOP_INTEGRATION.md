# KnownSenseAI Mic - Flutter Desktop Integration Guide

This guide is for AI agents and developers building Flutter desktop applications that integrate with the **KnownSenseAI Mic** ESP32-S3 device.

---

## Device Identification

### USB Audio Device

| Property | Value |
|----------|-------|
| **Manufacturer** | `KnownSenseAI` |
| **Product Name** | `KnownSenseAI Mic` |
| **Serial Number** | `KS-MIC-001` |
| **Audio Format** | 16kHz, 16-bit, Mono PCM |

### BLE Device

| Property | Value |
|----------|-------|
| **Device Name** | `ESP32-S3-MIC` |
| **Service UUID** | `4fafc201-1fb5-459e-8fcc-c5c9c331914b` |
| **Event Characteristic** | `beb5483e-36e1-4688-b7f5-ea07361b26a8` (Notify) |
| **Echo Ref Characteristic** | `beb5483f-36e1-4688-b7f5-ea07361b26a8` (Write) |

---

## Finding the KnownSenseAI Mic

### Using `record` Package

```dart
import 'package:record/record.dart';

class MicDetectionService {
  final AudioRecorder _recorder = AudioRecorder();

  /// Find KnownSenseAI Mic from available input devices
  Future<InputDevice?> findKnownSenseMic() async {
    final devices = await _recorder.listInputDevices();
    
    // Search for our device by name
    for (final device in devices) {
      if (device.label.toLowerCase().contains('knownsenseai') ||
          device.label.toLowerCase().contains('ks-mic')) {
        return device;
      }
    }
    return null;
  }

  /// Check if KnownSenseAI Mic is connected
  Future<bool> isMicConnected() async {
    return await findKnownSenseMic() != null;
  }
}
```

---

## Application State Machine

```
┌─────────────────────────────────────────────────────────────────┐
│                        APP STATES                                │
├─────────────────────────────────────────────────────────────────┤
│                                                                  │
│  ┌──────────────┐                                                │
│  │  DISCONNECTED │ ◄─── USB mic not found                       │
│  └──────┬───────┘                                                │
│         │ USB mic found                                          │
│         ▼                                                        │
│  ┌──────────────┐                                                │
│  │  USB_READY   │ ◄─── Mic ready, no BLE                        │
│  └──────┬───────┘                                                │
│         │ BLE connected                                          │
│         ▼                                                        │
│  ┌──────────────┐                                                │
│  │  CONNECTED   │ ◄─── Both USB + BLE ready (OPTIMAL)           │
│  └──────┬───────┘                                                │
│         │ CUSTOMER_DETECTED event                                │
│         ▼                                                        │
│  ┌──────────────┐                                                │
│  │ CUSTOMER_NEAR│ ◄─── Customer in proximity                    │
│  └──────┬───────┘                                                │
│         │ SPEECH_START event                                     │
│         ▼                                                        │
│  ┌──────────────┐                                                │
│  │  RECORDING   │ ◄─── Actively recording audio                 │
│  └──────┬───────┘                                                │
│         │ SPEECH_END event                                       │
│         ▼                                                        │
│  ┌──────────────┐                                                │
│  │  PROCESSING  │ ◄─── Processing recorded audio                │
│  └──────┬───────┘                                                │
│         │ Processing complete                                    │
│         ▼                                                        │
│      (back to CUSTOMER_NEAR or CONNECTED)                        │
│                                                                  │
└─────────────────────────────────────────────────────────────────┘
```

---

## State Management (Riverpod Example)

```dart
import 'package:riverpod/riverpod.dart';

enum MicConnectionState {
  disconnected,    // USB mic not found
  usbReady,        // USB mic found, no BLE
  connected,       // Both USB + BLE connected (optimal)
  customerNear,    // CUSTOMER_DETECTED received
  recording,       // SPEECH_START - actively recording
  processing,      // SPEECH_END - processing audio
}

@riverpod
class MicStateNotifier extends _$MicStateNotifier {
  @override
  MicConnectionState build() => MicConnectionState.disconnected;

  void onUsbMicFound() => state = MicConnectionState.usbReady;
  void onBleConnected() => state = MicConnectionState.connected;
  void onCustomerDetected() => state = MicConnectionState.customerNear;
  void onSpeechStart() => state = MicConnectionState.recording;
  void onSpeechEnd() => state = MicConnectionState.processing;
  void onProcessingComplete() => state = MicConnectionState.connected;
  void onCustomerLost() => state = MicConnectionState.connected;
  void onDisconnected() => state = MicConnectionState.disconnected;
}
```

---

## BLE Event Handling

### JSON Event Types

| Event | When to React |
|-------|---------------|
| `{"type":"CUSTOMER_DETECTED"}` | Show "Customer detected" UI, prepare for recording |
| `{"type":"CUSTOMER_LOST"}` | Reset state, stop any pending operations |
| `{"type":"SPEECH_START"}` | **Start recording USB audio immediately** |
| `{"type":"SPEECH_END"}` | **Stop recording, process audio** |

### Event Handler Example

```dart
void handleBleEvent(String jsonEvent) {
  final event = jsonDecode(jsonEvent);
  
  switch (event['type']) {
    case 'CUSTOMER_DETECTED':
      ref.read(micStateProvider.notifier).onCustomerDetected();
      _showCustomerIndicator();
      break;
      
    case 'SPEECH_START':
      ref.read(micStateProvider.notifier).onSpeechStart();
      _startRecording();  // Start capturing USB audio
      break;
      
    case 'SPEECH_END':
      ref.read(micStateProvider.notifier).onSpeechEnd();
      final audio = await _stopRecording();
      await _processAudio(audio);  // Send to AI/transcription
      ref.read(micStateProvider.notifier).onProcessingComplete();
      break;
      
    case 'CUSTOMER_LOST':
      ref.read(micStateProvider.notifier).onCustomerLost();
      _cancelPendingOperations();
      break;
  }
}
```

---

## Recording with `record` Package

```dart
import 'package:record/record.dart';
import 'package:path_provider/path_provider.dart';

class AudioService {
  final AudioRecorder _recorder = AudioRecorder();
  String? _currentRecordingPath;

  Future<void> startRecording(InputDevice knownSenseMic) async {
    final dir = await getTemporaryDirectory();
    _currentRecordingPath = '${dir.path}/recording_${DateTime.now().millisecondsSinceEpoch}.wav';
    
    await _recorder.start(
      RecordConfig(
        encoder: AudioEncoder.wav,
        sampleRate: 16000,  // Must match device: 16kHz
        numChannels: 1,     // Mono
        bitRate: 256000,
      ),
      path: _currentRecordingPath!,
      device: knownSenseMic,  // Specifically use KnownSenseAI Mic
    );
  }

  Future<String?> stopRecording() async {
    await _recorder.stop();
    return _currentRecordingPath;
  }
}
```

---

## UX Best Practices

### 1. Device Discovery Feedback

```dart
Widget buildConnectionStatus(MicConnectionState state) {
  return switch (state) {
    MicConnectionState.disconnected => StatusIndicator(
      color: Colors.red,
      text: 'KnownSenseAI Mic not found',
      action: 'Connect your device via USB',
    ),
    MicConnectionState.usbReady => StatusIndicator(
      color: Colors.orange,
      text: 'Mic ready (USB only)',
      action: 'Enable Bluetooth for full features',
    ),
    MicConnectionState.connected => StatusIndicator(
      color: Colors.green,
      text: 'KnownSenseAI Mic connected',
    ),
    MicConnectionState.customerNear => StatusIndicator(
      color: Colors.blue,
      text: 'Customer detected - listening...',
    ),
    MicConnectionState.recording => StatusIndicator(
      color: Colors.red,
      text: 'Recording...',
      pulsing: true,
    ),
    MicConnectionState.processing => StatusIndicator(
      color: Colors.purple,
      text: 'Processing audio...',
      loading: true,
    ),
  };
}
```

### 2. Auto-Reconnection

```dart
class DeviceMonitor {
  Timer? _pollTimer;
  
  void startMonitoring() {
    _pollTimer = Timer.periodic(Duration(seconds: 3), (_) async {
      final connected = await _micService.isMicConnected();
      if (!connected && _wasConnected) {
        _onDeviceDisconnected();
      } else if (connected && !_wasConnected) {
        _onDeviceConnected();
      }
      _wasConnected = connected;
    });
  }
}
```

### 3. Graceful Degradation

| Feature | With BLE | Without BLE (USB Only) |
|---------|----------|------------------------|
| Audio Recording | ✅ Auto-triggered by VAD | ✅ Manual button press |
| Customer Detection | ✅ Automatic via PIR | ❌ Not available |
| Echo Cancellation | ✅ Full AEC | ❌ Basic only |

---

## Error Handling

```dart
Future<void> ensureMicReady() async {
  final mic = await _micService.findKnownSenseMic();
  
  if (mic == null) {
    throw MicNotFoundError(
      'KnownSenseAI Mic not found.\n\n'
      'Please ensure:\n'
      '• Device is connected via USB\n'
      '• Device is powered on (LED should be lit)\n'
      '• No other app is using the microphone',
    );
  }
  
  // Verify we can actually use it
  final hasPermission = await _recorder.hasPermission();
  if (!hasPermission) {
    throw MicPermissionError('Microphone permission denied');
  }
}
```

---

## Summary for AI Agents

When implementing audio recording in the Flutter desktop app:

1. **Find mic by name**: Search for `"KnownSenseAI"` or `"KS-MIC"` in device labels
2. **Use 16kHz sample rate**: Device outputs 16kHz mono audio
3. **Connect BLE for events**: BLE provides `SPEECH_START`/`SPEECH_END` for auto-recording
4. **Handle state transitions**: Follow the state machine for proper UX
5. **Show clear feedback**: Users should always know if the mic is connected
6. **Graceful fallback**: App should work with USB-only mode (manual recording)

---

## Quick Reference

| What to Search For | Value |
|--------------------|-------|
| USB Device Name | `KnownSenseAI Mic` or `KS-MIC` |
| BLE Device Name | `ESP32-S3-MIC` |
| Sample Rate | `16000` Hz |
| Bit Depth | 16-bit |
| Channels | 1 (Mono) |
| Audio Format | PCM / WAV |
