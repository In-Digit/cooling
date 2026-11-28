# AGENT.md

## Project overview
This repository contains firmware for an ESP8266-based cooling module controller.
It reads local temperature from an NTC sensor, controls two PWM fans, communicates with a gateway over TCP, and sends telemetry packets.

## Build and run
Use PlatformIO commands from the repository root:
- Build: `pio run`
- Upload: `pio run -t upload`
- Monitor serial output: `pio device monitor`

## Key files
- `src/main.cpp` - setup/loop orchestration, OTA, test mode, debug logging
- `src/fancontrol.cpp` - fan state machine, PWM control, thermostat-like behavior
- `src/network.cpp` - Wi-Fi/TCP connection, gateway registration, packet parsing
- `src/sensors.cpp` - NTC reading and EEPROM-based minimum temperature tracking
- `src/telemetry.cpp` - telemetry packet generation and sending
- `include/config.h` - pins, thresholds, timing, Wi-Fi/gateway config, protocol constants
- `include/*.h` - public declarations for each subsystem

## Important implementation notes
- This firmware targets the ESP8266 Arduino core, so keep code compatible with Arduino-style APIs.
- Prefer small, deterministic changes. Avoid introducing dynamic allocation or heavy dependencies.
- Be careful with EEPROM usage and persistence logic; preserve existing behavior unless explicitly requested.
- Network and OTA behavior are hardware-dependent; changes there should be tested carefully.
- PWM fan logic is stateful and timing-based; avoid breaking ramping or hold behavior.

## Editing guidance
- Keep changes localized to the relevant subsystem (`fancontrol`, `network`, `sensors`, `telemetry`).
- Preserve existing naming and style where possible.
- When changing protocol packets or telemetry payload structure, update both sender and receiver expectations.
- If you modify thresholds or timing constants, document the reason in the change.

## Verification
Before claiming success, run at least:
- `pio run`

If the change affects runtime behavior, also verify with the serial monitor or hardware upload when possible.
