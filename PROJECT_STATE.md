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

## SmartKnob test - 2026-12-19

- Optional smartknob environment; esp32dev remains the default speed test. Same pins and commands. After 1.7 s hands-off alignment at up to 1 V, wait for Ready before turning M0. 24 detents/rev, 0.60 V peak with damping. Stop with s or at 15 s total.
- Host C++ assertions passed for click centers, restoring signs and saturation. PlatformIO smartknob passed; esp32dev failed in the combined run then passed on isolated retry. No upload or physical knob observations.
- Next: verify board and port, upload smartknob with 12 V off, check e, then bench-test feel and stops.
- Stronger clicks: raised peak from 0.45 to 0.60 V and doubled the voltage slope near each center. Host center, restoring-force and limit checks passed; smartknob target build passed. Not uploaded. Check for chatter and heating at the bench.
- Smartknob: p starts spring, a retains clicks. Center after alignment; zero neutral width, 0.60 V at 60 degrees either way, damped return, multi-turn tracking. Host sweep +/-720 degrees and voltage limits passed; both PlatformIO builds passed. No upload or bench test. Next: test small offsets and controlled return, then s and timeout.
- Operator reported weak resistance and slow spring return. Retuned p only: 0.90 V at 30 degrees, return damping 0.03 rising to 0.06 near center. Host voltage sweep and braking checks passed; smartknob build passed. Not uploaded. Next: test 10-degree releases, watch for overshoot, chatter and heat.

## USB live tuning
- Upload smartknob once, close serial monitor, open tuner.html in desktop Chrome/Edge and connect at 115200. Read angle with 12 V off. Current defaults: 16 clicks, 0.99 V, damping 0.01; spring 0.90 V over 60 degrees, neutral +/-0, damping 0.06. Settings reset at reboot.
- Browser P/D starts require ~ heartbeat (900 ms timeout); s stops, 15 s total unchanged. Manual p/a still work. ? reads settings; !key:value plus LF updates RAM. LIVE shows relative degrees, commanded volts and ms remaining.
- Both PlatformIO builds passed. Host setting checks and simulated browser serial flow passed. No upload or physical USB/motor test. Next: verify board/port, upload with driver off, check encoder and settings, then bench-test stop and disconnect.

## KNOB2 - supersedes browser timing above
- Connect & align sends C once after handshake (shaft moves), then drive stops. USB only skips motion. P/D reuse electrical alignment and center at current angle. Reconnect or use Align motor after an encoder fault. Browser runs have no fixed duration; stop with Stop, disconnect or 900 ms heartbeat loss. LIVE reports degrees and commanded volts only. Manual a/p and speed tests retain 15 s limit.
- Both target builds passed. Simulated firmware loop verified 20 s operation, restart without sweep, manual stop, heartbeat loss and encoder fault. Mock browser sent C,P,s,D. Not uploaded or bench-tested. Next: upload smartknob with driver off, verify USB only, then test alignment, stop and temperature under supervision.
