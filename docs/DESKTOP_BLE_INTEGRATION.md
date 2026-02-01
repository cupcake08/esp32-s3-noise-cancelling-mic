# Desktop Application BLE Integration Guide

This document describes how to integrate a desktop application with the ESP32-S3 Noise-Cancelling Microphone device via Bluetooth Low Energy (BLE).

---

## Device Overview

| Property | Value |
|----------|-------|
| **Device Name** | `ESP32-S3-MIC` |
| **BLE Protocol** | Bluetooth Low Energy (BLE) 4.2+ with Secure Connections |
| **Pairing** | Required (Just Works / No IO) |

---

## BLE Service & Characteristics

### Custom GATT Service

| Property | UUID |
|----------|------|
| **Service UUID** | `4fafc201-1fb5-459e-8fcc-c5c9c331914b` |

### Characteristics

| Characteristic | UUID | Properties | Purpose |
|----------------|------|------------|---------|
| **Event Notifications** | `beb5483e-36e1-4688-b7f5-ea07361b26a8` | Read, Notify | Customer detection events |
| **Echo Reference** | `beb5483f-36e1-4688-b7f5-ea07361b26a8` | Write, WriteNoRsp | **AEC audio reference** |

---

## Acoustic Echo Cancellation (AEC) Support

The ESP32-S3 uses **ESP-SR Audio Front-End** with AEC to cancel echo from external speakers. For AEC to work, the desktop app must send speaker audio samples to the ESP32 via the Echo Reference characteristic.

### How It Works

```
Desktop App                          ESP32-S3
    │                                    │
    │  Audio Output ───────┬──> Speaker  │
    │                      │             │
    │  (same samples)      └──> BLE ────►│ Echo Reference
    │                                    │ Characteristic
    │                                    │
    │  Mic Input ◄───────────────────────│ USB Audio
    │  (echo cancelled)                  │
```

### Echo Reference Data Format

- **Format**: 16-bit signed PCM, mono
- **Sample Rate**: 16000 Hz
- **Byte Order**: Little-endian
- **Max Write Size**: 512 bytes per BLE write (256 samples)

### Recommended Implementation

Send audio samples to the Echo Reference characteristic **in real-time** as they are played to the speaker. Timing doesn't need to be perfect - the AFE handles delay compensation.

---

## BLE Events (JSON Format)

Subscribe to the Event Notifications characteristic to receive:

### Customer Detected
```json
{"type":"CUSTOMER_DETECTED"}
```

### Customer Lost
```json
{"type":"CUSTOMER_LOST"}
```

### Speech Detected (Start)
Sent when the customer begins speaking (Neural VAD trigger). Desktop app should **start recording**.
```json
{"type":"SPEECH_START"}
```

### Speech Ended
Sent when the customer stops speaking. Desktop app should **stop recording** and process audio.
```json
{"type":"SPEECH_END"}
```

---

## Connection Flow

```
1. Scan for BLE devices
2. Find device named "ESP32-S3-MIC"
3. Connect to device
4. Pair/Bond (device initiates security)
5. Discover services → Find service 4fafc201-...
6. Subscribe to notifications on beb5483e-... (events)
7. Write echo reference samples to beb5483f-... (AEC)
8. Receive clean audio via USB Audio
```

---

## Platform-Specific Implementation

### Python (Bleak - Cross-Platform)

```python
import asyncio
import struct
from bleak import BleakClient, BleakScanner

SERVICE_UUID = "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
EVENT_CHAR_UUID = "beb5483e-36e1-4688-b7f5-ea07361b26a8"
ECHO_REF_CHAR_UUID = "beb5483f-36e1-4688-b7f5-ea07361b26a8"

def notification_handler(sender, data: bytearray):
    json_str = data.decode("utf-8")
    if "CUSTOMER_DETECTED" in json_str:
        print("🔔 Customer detected!")
    elif "CUSTOMER_LOST" in json_str:
        print("👋 Customer left")
    elif "SPEECH_START" in json_str:
        print("🎙️ Speech started - Recording...")
    elif "SPEECH_END" in json_str:
        print("✅ Speech ended - Processing...")

async def send_echo_reference(client, samples: list[int]):
    """Send speaker audio samples for AEC.
    
    Args:
        client: BleakClient instance
        samples: List of 16-bit signed integers (mono PCM @ 16kHz)
    """
    # Pack samples as little-endian 16-bit signed integers
    data = struct.pack(f'<{len(samples)}h', *samples)
    await client.write_gatt_char(ECHO_REF_CHAR_UUID, data, response=False)

async def main():
    print("Scanning for ESP32-S3-MIC...")
    device = await BleakScanner.find_device_by_name("ESP32-S3-MIC")
    
    if not device:
        print("Device not found!")
        return
    
    async with BleakClient(device) as client:
        print("Connected!")
        
        # Subscribe to event notifications
        await client.start_notify(EVENT_CHAR_UUID, notification_handler)
        
        # Example: Send echo reference while playing audio
        # In practice, hook this to your audio output pipeline
        example_samples = [0] * 256  # Silence
        await send_echo_reference(client, example_samples)
        
        print("Listening for events... (Ctrl+C to exit)")
        while True:
            await asyncio.sleep(1)

asyncio.run(main())
```

### macOS (Swift/CoreBluetooth)

```swift
import CoreBluetooth

class BLEManager: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    let SERVICE_UUID = CBUUID(string: "4fafc201-1fb5-459e-8fcc-c5c9c331914b")
    let EVENT_CHAR_UUID = CBUUID(string: "beb5483e-36e1-4688-b7f5-ea07361b26a8")
    let ECHO_REF_CHAR_UUID = CBUUID(string: "beb5483f-36e1-4688-b7f5-ea07361b26a8")
    
    var centralManager: CBCentralManager!
    var peripheral: CBPeripheral?
    var echoRefCharacteristic: CBCharacteristic?
    
    override init() {
        super.init()
        centralManager = CBCentralManager(delegate: self, queue: nil)
    }
    
    // ... connection code same as before ...
    
    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        for char in service.characteristics ?? [] {
            if char.uuid == EVENT_CHAR_UUID {
                peripheral.setNotifyValue(true, for: char)
            } else if char.uuid == ECHO_REF_CHAR_UUID {
                echoRefCharacteristic = char
            }
        }
    }
    
    // Send speaker audio for AEC
    func sendEchoReference(_ samples: [Int16]) {
        guard let char = echoRefCharacteristic else { return }
        let data = samples.withUnsafeBytes { Data($0) }
        peripheral?.writeValue(data, for: char, type: .withoutResponse)
    }
}
```

### Windows (C#)

```csharp
using Windows.Devices.Bluetooth.GenericAttributeProfile;
using System.Runtime.InteropServices.WindowsRuntime;

public class BleManager
{
    private static readonly Guid SERVICE_UUID = new("4fafc201-1fb5-459e-8fcc-c5c9c331914b");
    private static readonly Guid EVENT_CHAR_UUID = new("beb5483e-36e1-4688-b7f5-ea07361b26a8");
    private static readonly Guid ECHO_REF_CHAR_UUID = new("beb5483f-36e1-4688-b7f5-ea07361b26a8");
    
    private GattCharacteristic echoRefChar;
    
    public async Task SendEchoReference(short[] samples)
    {
        var bytes = new byte[samples.Length * 2];
        Buffer.BlockCopy(samples, 0, bytes, 0, bytes.Length);
        await echoRefChar.WriteValueAsync(bytes.AsBuffer(), 
            GattWriteOption.WriteWithoutResponse);
    }
}
```

---

## Troubleshooting

| Issue | Solution |
|-------|----------|
| **Device not found** | Ensure ESP32-S3 is powered and advertising. |
| **Connection fails** | Delete existing pairing in OS Bluetooth settings. |
| **No notifications** | Ensure subscribed to characteristic. Check ESP32 logs. |
| **Echo not cancelled** | Verify you're sending the exact audio played to speaker. |
| **High latency** | Send smaller chunks more frequently (256 samples/write). |

---

## Tips

1. **AEC Timing**: Send echo reference samples as close to speaker playback as possible.
2. **Reconnection**: Store device address for faster reconnection.
3. **Range**: BLE range is 10-30 meters depending on environment.
4. **Debugging**: Use nRF Connect (iOS/Android) to test BLE characteristics.
5. **Audio Sync**: If echo cancellation seems off, try adjusting the send timing by ±50ms.
