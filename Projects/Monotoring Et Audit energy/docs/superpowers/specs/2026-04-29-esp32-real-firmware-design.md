# ESP32 Real Firmware Design

**Date:** 2026-04-29

## Goal
Pass the PlatformIO firmware from simulated telemetry to real ESP32 hardware readings while keeping the Flask backend contract unchanged.

## Scope
- Modify only the PlatformIO project.
- Keep WiFi, `SERVER_BASE`, `API_TOKEN`, `DEVICE_ID`, and the `/api/ingest` JSON shape.
- Add real reads for `DHT22` and `PIR`.
- Keep provisional fallback values for `PZEM-004T V3` until its integration.
- Execute only device-side measurement and command handling on the ESP32.

## Hardware Mapping
- `GPIO14`: DHT22 data
- `GPIO27`: PIR output
- `GPIO26`: relay lamp
- `GPIO25`: relay fan
- `GPIO23`: green LED lamp active
- `GPIO19`: blue LED fan active
- `GPIO18`: red LED local anomaly
- `GPIO5`: buzzer
- `GPIO33`: local reset button with `INPUT_PULLUP`
- `GPIO16/GPIO17`: reserved for future PZEM UART2
- `GPIO21/GPIO22`: reserved for optional LCD I2C

## Firmware Rules
- `window_open` stays forced to `false`.
- `power_w=250.0`, `current_a=1.1`, `energy_total_kwh=0.0`, `cost_mad=0.0` remain provisional fallback values.
- Supported commands in this phase: `lamp_on`, `lamp_off`, `fan_on`, `fan_off`, `fan_auto`, `reboot`, `set_period`.
- Unsupported legacy commands are not implemented in firmware.
- `fan_auto` only records remote auto mode on the ESP32; no local audit or comfort logic is added.
- Red LED and buzzer indicate only a certain local anomaly, mainly invalid DHT reads.

## Safety
- First tests stay in low voltage only.
- No `220V` load is connected during firmware validation.
- Relays are validated without sector load.

## Verification Target
- Build succeeds in PlatformIO.
- Serial logs clearly show boot, WiFi, sensor values, HTTP ingest status, and command execution.
- Flask dashboard continues to receive live telemetry with the unchanged JSON protocol.
