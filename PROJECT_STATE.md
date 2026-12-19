# SBR project state

## Current milestone

Resolve encoder field warning before operator validation of voltage-mode FOC. Earlier Uno experiments included spin, position hold and virtual detents. Intermittent shaking was reported on the Uno.

## Latest evidence — 2026-12-17

- Host: Windows detected native USB 303A:1001 on COM4. Both setup and loop are present. Pin assignments match AGENTS.md; physical wiring and exact board variant not independently inspected.
- Target build: esp32-c6-devkitc-1, platformio/espressif32 9.0.0, Arduino 4.0.0, hardware USB CDC on boot. Build passed.
- Upload: after closing a monitor holding COM4, esptool verified the flash hash and reset the target.
- Serial: COM4 at 115200. Sending e returned five AS5600 samples at 347.5–347.6 degrees; a second e stopped output. The operator later reported a blank monitor. The menu prints only at boot; idle firmware is silent.
- Physical: no motor command sent. Shaft movement and motor response not verified.

## Speed controls — 2026-12-17

- Host: COM4 matched the previous native USB device. No pin changes.
- Target: esp32-c6-devkitc-1 build passed; esptool identified ESP32-C6 revision 0.2 and verified all four flash hashes.
- USB: tested ? and preset/trim commands while idle. Confirmed 1 and 200 RPM limits, 40 → 41 → 40 and restored 20 RPM. No g sent.
- Open loop: keys 1–9 select 1/5/10/20/40/60/100/150/200 RPM, +/- trim by 1. Only g starts; s or 0 stops. 300 ms alignment then 3 s including ramp at 120 RPM/s. Phase amplitude remains 1 V. Actual speed and tracking unverified.

## Voltage-mode FOC — 2026-12-17 (current)

- Host: simulated encoder traces passed both polarities, wrap, reversal, timed ramp-down, timeout, failed alignment, lost encoder and timing fault. Not a physical plant test.
- Target: esp32-c6-devkitc-1 built and uploaded over native USB COM4; ESP32-C6 rev 0.2, four hashes verified. No wiring changes.
- Idle USB: ? r 5 f 4 confirmed signed targets and restored +20 RPM. One I2C failure, then repeated weak magnet flags including 15/15 follow-up samples. Earlier code checked detection only. Angles untrusted. No g sent; tuning, alignment and actual speed unverified.
- g initiates 2.3 s alignment sweep then 30 s including final ramp-down (preserved local timeout). f/r select direction; presets and trim retained. s/0 cuts drive. 1 V limit, no measured current control. Encoder faults inhibit motion.
- Next: keep 12 V off. Check magnet centering/gap and 3.3 V, ground, SDA22/SCL23. Use e to verify clean readings through a hand rotation. Only after faults clear, operator secures unloaded motor, clears shaft and tests preset 4 then g. Stop early with s if unstable. Compare reference and measured RPM before tuning.

## Field diagnostics — 2026-12-17

- Operator reports smooth continuous hand rotation after motor swap. Stationary stability and full-turn accuracy not confirmed.
- Host: COM4 native USB confirmed. Target build and upload passed (ESP32-C6, four hashes verified). New idle d command reads STATUS, AGC and MAG. No motion commanded.
- 10/10 samples: STATUS 0x33 (MD+ML), AGC 128 (3.3 V maximum), MAG 1682–1686, angle 49.7–66.5°. Weak-field interlock retained. Next: with motor supply off check sensor board seating, magnet centering and gap; repeat d at several shaft positions before motion.

## Bench override — 2026-12-17

- Weak field alone is now advisory, superseding the prior interlock. Missing magnet, strong field, I2C and motion fault stops remain. No pin changes.
- Host identified COM4 303A:1001. ESP32-C6 target build and upload passed, four hashes verified. Idle d reported 0x33, AGC 128, MAG 1584; e returned four 165.0 deg samples. No motion commanded.
- Weak field persists. Next: operator only, secure unloaded motor, clear shaft, try low speed and compare measured RPM with reference; stop with s if unstable. Closed-loop operation unverified.

## Motor 0 current sensing — 2026-12-17

- Operator reported NC2 12/13 connected to GPIO0/1. Schematic U6/U7: nominal 500 mV/A, positive motor current lowers output. Verify physically before torque control.
- Host mock checks passed for offsets, sign, inferred C, trip threshold and invalid offsets. Target esp32-c6-devkitc-1 built and uploaded over COM4, ESP32-C6 rev 0.2, four hashes verified.
- Boot or z: 128-sample idle calibration; i toggles idle currents. Four idle z trials failed, means GPIO0 609–649 mV and GPIO1 564–602 mV with 1.5–2.0 V swings. No motion requested. Check MKS power and ground, then retry z stationary. Expect stable ~1650 mV on both.
- Voltage mode still capped at 1 V. Invalid calibration inhibits start. 0.65 A sampled software stop only, sequential readings not synchronized to PWM. No hardware trip guarantee. Validate offsets, phase response and timing before current-loop control.

## Powered bench retry — 2026-12-17

- Operator reported ready after requested 12 V setup; supply voltage not independently measured. COM4 native USB matched; no build, flash or motion command.
- Three z attempts failed: GPIO0 means 710.8–712.2 mV, spans 1665–1689 mV; GPIO1 means 668–670 mV, spans 1535–1598 mV. d returned 195.5 deg, weak field advisory. No valid current readings.
- Next: power down before checking jumper continuity and numbering. With motor idle and board powered, measure NC2 12 and 13 relative to pin 1 to isolate analog source vs wiring/ADC. Do not start until calibration passes.

## Idle retry — 2026-12-17

- COM4, three z attempts failed. GPIO1 now 1650.8–1651.5 mV (69/73/89 mV spans; last exceeds 80 mV). GPIO0 829.4–832.5 mV (828–851 mV spans). No build, flash or motion.
- Next: power down both boards, check NC2 pin 12 to GPIO0 jumper; swap only the ESP ends of the two sense leads for an idle diagnostic if needed. Restore original mapping before motion.

## Idle zero recovered — 2026-12-17

- Same native USB COM4. 3/4 z passes, last passed at GPIO0 1647.8 mV and GPIO1 1648.9 mV. Third failed on GPIO1 span 96 mV vs 80 mV limit.
- 12 idle samples: peak absolute A 64 mA, B 58 mA, inferred C 89 mA. Stream toggled off. No build, flash or motor start. Next: assess noise/repeatability and verify polarity under operator-controlled low-drive test before torque control.

## Current trip capture — 2026-12-17

- Operator reports light resistance causes Current trip or sense fault. A single sample >=0.65 A absolute on A, B or inferred C trips. Cause unknown; limits unchanged.
- Host mock verified 12-sample ordering across timer wrap and estimated-C trigger. Target esp32-c6-devkitc-1 built, COM4 upload verified, idle t returned No current trip since boot. No motion initiated.
- Next: operator only, secure unloaded motor and clear shaft. If a trip occurs, capture automatic trace or replay with t before reset. Compare ADC mV, phase trends and speed before changing control settings.

## Cascaded current FOC — 2026-12-17

- Operator reported wrong socket corrected. No firmware pin changes. Speed PI now requests signed Iq up to 0.30 A; d/q PI targets Id=0 with 1 V vector ceiling. 0.70 V alignment verifies A/B response during first sweep before feedback. Original 0.65 A raw sampled trip, trace, stops and timeout retained. ADC is sequential, not PWM synchronized.
- Host tests/current_control_test.cpp passed synthetic phase checks, rotation, saturation, reversal and stationary RL simulation. Target esp32-c6-devkitc-1 built and flashed on COM4 (ESP32-C6 rev 0.2), four hashes verified.
- Initial GPIO1 idle spans 86–93 mV failed. Zero calibration now checks each raw input within 1500–1800 mV and span of 128 four-sample means. Final 3/3 z passed, last 1647.6/1647.3 mV. Six idle samples: peak absolute estimated C 0.108 A. AS5600 still 0x33 weak field advisory.
- No start sent. Operator to secure unloaded motor, clear shaft, select 4 then g. Observe phase check and actual/target RPM and Iq; s to stop, t for trip. Physical current tracking, timing, phase mapping and load capability remain unverified.

## Phase fault investigation — 2026-12-17

- Operator reports repeated current phase check failure. No confirmed wiring error. ADC readings now compared with previous applied field, not the upcoming command. Original cutoffs retained. v selects a diagnostic-only 1 s alignment/sweep; g starts; s/0 stops; p replays last completed sweep; n restores normal mode.
- Host tests passed including swapped, inverted, missing and empty sweep diagnostics. Target build and COM4 upload verified (ESP32-C6, four hashes). Idle p/v/?/n verified, normal mode restored. No start sent.
- Next: operator selects v, verifies mode then g with secured unloaded motor. Inspect both GPIO RMS, in-phase and match lines before changing wiring or tuning.

## Alignment trip replay — 2026-12-17

- Operator phase-only run tripped at 362 ms before sweep completion. GPIO1 dropped 1722 to 1386 mV in 1989 us. Only reconstructed C crossed 0.65 A (-0.740 A); A +0.232, B +0.509 A. Alignment RPM display uses unset direction sign, not evidence of standstill.
- Host replay using actual sampleCurrent with inferred zeros 1638.8/1640.35 mV matched all 12 rounded rows; existing control tests passed. No flash or motion commanded. Cannot distinguish transient current from ADC/switching artifact yet. Next: capture closely spaced raw pairs around a trip without masking the cutoff. Operator initiates bench motion.

## Retry prepared — 2026-12-17

- COM4: six encoder readings at 16.9 deg, z passed (1646.3/1646.8 mV), v and ? confirmed phase-only mode. No flash or motion. Operator start pending; reset restores normal mode, verify mode before g.

## Phase identification — 2026-12-17

- Operator sweep: 348 samples, GPIO0 match A 0.94, GPIO1 match A -0.43/B -0.54, suggesting C ~+0.97 for uniform sampling. This differs from expected PWM-relative B; schematic NC2 pin labels unchanged. Physical cause unconfirmed.
- New phase check measures all three correlations. Requires A on GPIO0 and unique positive B or C on GPIO1 each run. If AC, infer B by negative sum. Trip checks still cover both measured and inferred currents.
- Synthetic host regression matched reported scores and identified AC; AB, invalid mapping and loop tests passed. Target build and upload COM4 verified, z 1645.6/1646.1 mV, v selected. No motor start. Operator to confirm phase-only mode before g and inspect measured C match. Reset defaults to normal mode.

## A/C confirmed by operator — 2026-12-17

- Operator reported a 989 ms trip (inferred -0.661 A) then a full 350-sample PASS A/C. GPIO0 A match 0.97 peak 0.236 A, GPIO1 C match 0.98 peak 0.228 A. This is relative to commanded PWM, not a change to socket labels. Keep wiring. No normal speed run confirmed.
- Host tests passed. Updated alignment 0.70 to 0.55 V, preserved 0.65 A trip, added partial pre-trip p report and corrected alignment RPM display. Built and flashed COM4 ESP32-C6 with four hashes verified; idle v/p/z returned empty history and zero OK 1645.9/1645.4 mV. No motion commanded by agent. Operator pass not verified on the new build.
- Next: secured unloaded bench test. Normal mode rechecks mapping before speed control. Check low-speed RPM and Iq; stop if unstable. If tripped inspect t and p, not a higher limit.

## Speed trip and ADC timing — 2026-12-17

- Operator 100 RPM target, 63 RPM measured at 3915 ms: GPIO0 1650→1946 mV in 1989 us, GPIO1 stable, inferred 0.721 A tripped. Physical current vs switching/ADC transient unresolved.
- Switched to timed ESP-IDF raw reads, conversion after capture. 20 kHz raw calls exceeded early window (0/768 inside); bench 6250 Hz (audible, potentially more ripple) timed starts on separate cycles, not simultaneous hardware triggering. 0.65 A trip unchanged.
- Final ESP32-C6 build and flash verified on COM4. Idle j: 768/768 inside, max 55 us. z passed 1646.5/1647.9 mV. v selected; no start sent. Next operator phase-only test then low-speed validation. Timing under PWM load and trip cause unverified.

## Whine and shaking — 2026-12-17

- Operator reports high-pitched whine and shaking after 6.25 kHz change. Stop sent; no stored phase or trip report available. Physical cause of shaking unknown.
- Restored 20 kHz, removed PWM waits, consecutive ADC reads before conversion (not synchronized), retained 0.65 A cutoff. Boot selects phase-only, no automatic motion.
- Host tests passed. COM4 ESP32-C6 build/flash verified; idle menu reported 20000 Hz and phase-only, encoder 247.9 deg STATUS 0x33. No powered motion tested. Keep 12 V off pending clarification whether shaking occurred during alignment or sustained speed control and review feedback.

## Running vibration diagnostic — 2026-12-17

- Operator reports shaking while spinning, not just alignment. Cause unconfirmed. Added b mode: 2.3 s alignment then 2 s including ramps to/from 10 RPM, 0.12 A Iq request cap during speed stage, extra speed bounds. l replays RAM samples after stopping. Original limits and normal mode unchanged.
- Host control tests including reduced Iq cap passed. COM4 ESP32-C6 flash hashes verified. Idle b/?/l/v checked, 20 kHz, returned to phase-only mode. No motion commanded.
- Next: only operator starts secured unloaded test with b then g after z passes. Stop immediately on vibration. Retrieve l before reset; inspect speed and current traces before tuning.

## Early alignment trip and drive-off baseline — 2026-12-17

- Operator short test stopped 10 ms into alignment before speed logging. GPIO0 1641→912 mV, +1.456 A indicated, inferred -1.425 A. Alignment request below 0.04 V. Not proof of winding current; no sweep or speed data.
- Host COM4 confirmed. ESP32-C6 build and flash verified, new idle u scan. Zero 1639.6/1638.7 mV. Four scans (16,384 pairs) zero trips, maximum indicated peak 0.299 A, max adjacent jumps 139/124 mV. No motion commanded. Switching-related interference possible but unconfirmed.
- Next: power down, inspect common ground and GPIO0/1 jumpers, separate sense wires from phase leads. Compare u baseline before further powered tests. Keep 0.65 A cutoff.

## Idle repeat — 2026-12-18

- COM4 u only, no flash or motion. 16,384 pairs, zero trips; max indicated 0.320 A vs 0.299 A prior, GPIO0/1 jumps 152/116 mV. Wiring changes unconfirmed. No clear improvement. Next isolate wiring/ADC noise before motion.
