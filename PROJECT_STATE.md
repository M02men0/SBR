# SBR project state - 2026-12-19

**Motor 0 runs successfully in closed-loop speed mode**, confirmed by the operator at the bench. The speed target is 2 rad/s (about 19 RPM); measured speed was not recorded.

## Working configuration

- Classic ESP32 Dev Module on MKS Dual FOC V3.3 Plus. USB powers the ESP32; external 12 V powers the driver. Common ground.
- DFRobot FIT1034 2804 BLDC, seven pole pairs. M0 A/B/C: GPIO32/33/25. M1 A/B/C: GPIO26/27/14, held low.
- AS5600: SDA GPIO19, SCL GPIO18, 3.3 V supply and pull-ups, address 0x36, 400 kHz.
- Voltage-mode PI speed control, 1 V phase amplitude limit, no current sensing. Magnet strength is advisory; loss of magnet detection or I2C communication stops drive.

## Operation and verification

- PlatformIO: esp32dev build passed. COM3 configured at 115200 baud. Latest upload not independently verified.
- With 12 V off, send e to read the angle. With the motor secured, shaft clear and driver powered, send a to align and run. Send s to stop at any time. Automatic stop after 15 seconds including 1.7 seconds of alignment.
- Next bench check: record the reported speed against the target and verify manual and automatic stops.
