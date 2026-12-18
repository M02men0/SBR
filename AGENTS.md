# SBR — self-balancing robot

Read PROJECT_STATE.md alongside platformio.ini and src/main.cpp before working on firmware. Check the current branch and local changes. Flag any conflict between documented wiring and code before energizing hardware.

## Hardware and intended wiring

- ESP32-C6 development board, Makerbase MKS Dual FOC V3.3 Plus, DFRobot FIT1034 2804 BLDC motor with seven pole pairs and AS5600 encoder.
- Use jumper wires. With the 2×9 header at the top and motor terminals on the left, count down the right 13-pin socket (NC2) starting at 1.
- ESP32 GND → NC2 pin 1. GPIO18 → pin 8 (A0), GPIO19 → pin 7 (B0), GPIO20 → pin 6 (C0). Motor leads go to A0/B0/C0 screw terminals. No separate enable wire.
- Encoder SDA → GPIO22, SCL → GPIO23, VCC → ESP32 3V3, GND → GND. I2C address 0x36. Keep pull-ups at 3.3 V.
- USB powers the ESP32. External 12 V powers the MKS. Share ground. Keep motor power off during rewiring and initial serial/encoder checks.
- Reference the V3.3 Plus schematic, NC2 and U3, for driver wiring.
- Motor 0 inline sensing: NC2 pin 12 (CURRENT0_A) → GPIO0, pin 13 (CURRENT0_B) → GPIO1. U6/U7 sense motor side minus bridge side; verify polarity under load.

## Development

Use VS Code, PlatformIO and Arduino C++. Keep instructions concise and use PowerShell commands on Windows. Check the actual board, build environment and COM port before flashing. Keep motion opt-in with a bounded timeout and stop command. Let the operator initiate motion at the bench.

## Handoff

After a meaningful change or test, update PROJECT_STATE.md with the result, evidence and next step. Distinguish host checks, target builds, uploads and physical observations. Record pin changes here when confirmed. Keep credentials and unrelated personal details out of both files.
