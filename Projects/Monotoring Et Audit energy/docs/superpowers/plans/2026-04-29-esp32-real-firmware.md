# ESP32 Real Firmware Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace simulated ESP32 telemetry with real DHT22 and PIR readings while preserving the existing Flask ingest and command protocol.

**Architecture:** Keep a single `src/main.cpp` entrypoint, but structure it into focused helpers for WiFi, sensors, outputs, command parsing, telemetry JSON, and local safety handling. Keep the backend contract unchanged and leave energy analytics on Flask.

**Tech Stack:** PlatformIO, Arduino framework for ESP32, `WiFi`, `HTTPClient`, Adafruit `DHT` library.

---

### Task 1: Prepare PlatformIO Dependencies

**Files:**
- Modify: `platformio.ini`
- Test: `pio run`

- [ ] **Step 1: Declare serial monitor speed and DHT dependencies**

```ini
[env:esp32dev]
platform = espressif32
board = esp32dev
framework = arduino
monitor_speed = 115200
lib_deps =
    adafruit/DHT sensor library @ ^1.4.6
    adafruit/Adafruit Unified Sensor @ ^1.1.15
```

- [ ] **Step 2: Run build to verify dependency resolution**

Run: `pio run`
Expected: build starts with the declared `esp32dev` environment and resolves the DHT libraries.

### Task 2: Replace Simulated Firmware With Real Hardware Reads

**Files:**
- Modify: `src/main.cpp`
- Test: `pio run`

- [ ] **Step 1: Add pin map, fallback constants, and output helpers**

```cpp
constexpr uint8_t DHT_PIN = 14;
constexpr uint8_t PIR_PIN = 27;
constexpr uint8_t RELAY_LAMP_PIN = 26;
constexpr uint8_t RELAY_FAN_PIN = 25;
constexpr uint8_t LED_LAMP_PIN = 23;
constexpr uint8_t LED_FAN_PIN = 19;
constexpr uint8_t LED_ALERT_PIN = 18;
constexpr uint8_t BUZZER_PIN = 5;
constexpr uint8_t RESET_BUTTON_PIN = 33;

constexpr float FALLBACK_POWER_W = 250.0f;
constexpr float FALLBACK_CURRENT_A = 1.1f;
constexpr float FALLBACK_ENERGY_TOTAL_KWH = 0.0f;
constexpr float FALLBACK_COST_MAD = 0.0f;
```

- [ ] **Step 2: Add focused helpers for DHT, PIR, telemetry JSON, and command handling**

```cpp
TelemetrySnapshot readTelemetry();
String buildTelemetryPayload(const TelemetrySnapshot& snapshot);
void sendTelemetry();
void pullCommand();
void handleCommand(const String& command, int periodMs);
```

- [ ] **Step 3: Keep the ingest JSON contract unchanged**

```json
{
  "device_id": "esp32-1",
  "presence": true,
  "window_open": false,
  "temp_ok": true,
  "temp_c": 30.0,
  "current_a": 1.1,
  "power_w": 250.0,
  "energy_total_kwh": 0.0,
  "cost_mad": 0.0,
  "lamp_on": false,
  "fan_on": false,
  "anomaly_dht_fail": false,
  "alerts": 0,
  "remote_enabled": true
}
```

- [ ] **Step 4: Support the required commands only**

```cpp
if (command == "lamp_on") { ... }
else if (command == "lamp_off") { ... }
else if (command == "fan_on") { ... }
else if (command == "fan_off") { ... }
else if (command == "fan_auto") { ... }
else if (command == "reboot") { ... }
else if (command == "set_period") { ... }
```

- [ ] **Step 5: Run build to verify the firmware compiles**

Run: `pio run`
Expected: `SUCCESS` and a produced ESP32 firmware image.

### Task 3: Manual Hardware Validation

**Files:**
- Modify: none
- Test: serial monitor plus Flask dashboard

- [ ] **Step 1: Flash and monitor serial output**

Run: `pio run --target upload`
Then run: `pio device monitor --baud 115200`
Expected: boot logs, WiFi IP, telemetry summary, and HTTP statuses appear clearly.

- [ ] **Step 2: Validate low-voltage-only command loop**

Run: use the Flask dashboard or `POST /api/cmd` for `lamp_on`, `lamp_off`, `fan_on`, `fan_off`, `fan_auto`, `set_period`, and `reboot`.
Expected: relay outputs and LEDs react without any `220V` load connected.

- [ ] **Step 3: Validate local anomaly path**

Run: disconnect the DHT22 data or power temporarily.
Expected: `temp_ok=false`, `anomaly_dht_fail=true`, red LED on, buzzer on, and ingest still reaches Flask.
