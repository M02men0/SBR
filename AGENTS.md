# SBR — self-balancing robot

Read PROJECT_STATE.md alongside platformio.ini and src/main.cpp before working on firmware. Check the current branch and local changes. Flag any conflict between documented wiring and code before energizing hardware.

## Hardware and intended wiring

- Makerbase MKS Dual FOC V3.3 Plus with a classic ESP32 Dev Module, DFRobot FIT1034 2804 BLDC motor with seven pole pairs, and AS5600 encoder.
- Operator-confirmed firmware wiring: motor 0 A/B/C → GPIO32/33/25; motor 1 A/B/C → GPIO26/27/14.
- Encoder SDA → GPIO19, SCL → GPIO18, VCC → ESP32 3V3, GND → common ground. I2C address 0x36. Keep pull-ups at 3.3 V.
- USB powers the ESP32. External 12 V powers the MKS. Share ground. Keep motor power off during rewiring and initial serial/encoder checks.
- Reference the V3.3 Plus schematic when changing driver wiring. The current firmware does not use phase-current sensing.

## Development

Use VS Code, PlatformIO and Arduino C++. The current build environment is `esp32dev`. Keep instructions concise and use PowerShell commands on Windows. Check the actual board, build environment and COM port before flashing. Keep motion opt-in with a bounded timeout and stop command. Let the operator initiate motion at the bench.

## Handoff

After a meaningful change or test, update PROJECT_STATE.md with the result, evidence and next step. Distinguish host checks, target builds, uploads and physical observations. Record pin changes here when confirmed. Keep credentials and unrelated personal details out of both files.
