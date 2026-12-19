#include <Arduino.h>
#include <Wire.h>
#include <driver/ledc.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_adc/adc_cali_scheme.h>
#include "current_control.h"

// MKS Dual FOC V3.3 Plus NC2, counted from the end nearest the side header.
// GPIO18 -> pin 8 (A0 PWM), GPIO19 -> pin 7 (B0), GPIO20 -> pin 6 (C0).
// Connect ESP32 GND to NC2 pin 1. Power the ESP32 by USB and MKS by 12 V.
constexpr int phasePins[] = {18, 19, 20};
constexpr ledc_channel_t phaseChannels[] = {
    LEDC_CHANNEL_0, LEDC_CHANNEL_1, LEDC_CHANNEL_2
};
constexpr int encoderSda = 22;
constexpr int encoderScl = 23;
constexpr uint8_t encoderAddress = 0x36;
constexpr uint8_t encoderStatusRegister = 0x0B;
constexpr uint8_t magnetDetectedMask = 0x20;

constexpr float supplyVoltage = 12.0f;
constexpr float phaseVoltage = 1.0f;
constexpr int rpmPresets[] = {1, 5, 10, 20, 40, 60, 100, 150, 200};
constexpr float rampRpmPerSecond = 120.0f;
int targetRpm = 20;
int direction = 1;

constexpr int polePairs = 7;
constexpr float phaseSpacing = TWO_PI / 3.0f;
constexpr uint32_t pwmFrequency = 20000;
constexpr uint32_t dutySteps = 1024;  // LEDC_TIMER_10_BIT
constexpr uint32_t settleTimeMs = 300;
constexpr uint32_t spinTimeMs = 30000;

bool pwmReady = false;
bool encoderBusReady = false;
bool spinning = false;
bool showEncoder = false;
uint32_t spinStarted;
uint32_t lastEncoderPrint;

// NC2 pins 12/13. U6/U7 IN+ faces the motor, IN- faces the bridge.
// INA240A2 gain 50 * 10 milliohms = 500 mV/A. Positive into motor.
constexpr int sensePins[] = {0, 1};
constexpr float mvPerAmp = 500.0f;
constexpr float tripAmps = 0.65f; // Sampled bench guard, not a hardware current limit.
float zeroMv[2], amps[3];
int senseMv[2];
bool calibrated = false, showCurrent = false;
uint32_t lastCurrentPrint;
adc_oneshot_unit_handle_t adc;
adc_cali_handle_t calibration;
adc_channel_t channels[2];
bool adcReady = false;

bool setupAdc() {
    adc_oneshot_unit_init_cfg_t unit{};
    unit.unit_id = ADC_UNIT_1;
    if (adc_oneshot_new_unit(&unit, &adc) != ESP_OK) return false;
    adc_oneshot_chan_cfg_t config{};
    config.atten = ADC_ATTEN_DB_12;
    config.bitwidth = ADC_BITWIDTH_DEFAULT;
    for (int i = 0; i < 2; ++i) {
        adc_unit_t id;
        if (adc_oneshot_io_to_channel(sensePins[i], &id, &channels[i]) != ESP_OK ||
            id != ADC_UNIT_1 || adc_oneshot_config_channel(adc, channels[i], &config) != ESP_OK)
            return false;
    }
    adc_cali_curve_fitting_config_t curve{};
    curve.unit_id = unit.unit_id;
    curve.atten = config.atten;
    curve.bitwidth = config.bitwidth;
    return adc_cali_create_scheme_curve_fitting(&curve, &calibration) == ESP_OK;
}

bool convertMv(int i, int raw, int &mv) {
    return adc_cali_chan_raw_to_voltage(calibration, channels[i], raw, &mv) == ESP_OK;
}

bool calibrateCurrent() {
    if (spinning) return false;
    calibrated = false;
    if (!adcReady) return false;
    int sum[2] = {}, low[] = {5000, 5000}, high[] = {-5000, -5000};
    constexpr int samples = 128;
    bool valid = true;
    for (int n = 0; n < samples; ++n) {
        for (int i = 0; i < 2; ++i) {
            // Reject bad raw inputs before averaging ADC noise at zero load.
            int total = 0;
            for (int j = 0; j < 4; ++j) {
                int raw, rawMv;
                if (adc_oneshot_read(adc, channels[i], &raw) != ESP_OK || !convertMv(i, raw, rawMv)) {
                    Serial.println("ADC zero read failed");
                    return false;
                }
                if (rawMv < 1500 || rawMv > 1800) valid = false;
                total += rawMv;
            }
            const int mv = (total + 2) / 4;
            sum[i] += mv;
            low[i] = min(low[i], mv);
            high[i] = max(high[i], mv);
        }
        delay(1);
    }
    for (int i = 0; i < 2; ++i) {
        zeroMv[i] = float(sum[i]) / samples;
        Serial.printf("GPIO%d zero %.1f mV, averaged span %d mV\n", sensePins[i], zeroMv[i], high[i]-low[i]);
        if (low[i] < 1500 || high[i] > 1800 || high[i]-low[i] > 80) valid = false;
    }
    calibrated = valid;
    Serial.println(valid ? "Current zero OK" : "Zero failed: check MKS power, GND and NC2 12/13. Retry z with shaft still.");
    return valid;
}

// Capture consecutive raw readings before converting either one.
// These are not PWM synchronized; check every sample against the trip limit.
float sampleCurrent() {
    int raw[2];
    for (int i = 0; i < 2; ++i)
        if (!adcReady || adc_oneshot_read(adc, channels[i], &raw[i]) != ESP_OK)
            return INFINITY;
    if (!convertMv(0, raw[0], senseMv[0]) || !convertMv(1, raw[1], senseMv[1]))
        return INFINITY;
    for (int i = 0; i < 2; ++i)
        amps[i] = (zeroMv[i] - senseMv[i]) / mvPerAmp;
    amps[2] = -amps[0] - amps[1];
    return fmaxf(fabsf(amps[2]), fmaxf(fabsf(amps[0]), fabsf(amps[1])));
}

// Idle diagnostic: use the exact motion sampling path, not averaged zero readings.
void scanIdleCurrent() {
    if (spinning || !pwmReady || !calibrated) {
        Serial.println("Idle scan unavailable: check PWM and zero calibration.");
        return;
    }
    int low[2] = {5000, 5000}, high[2] = {}, jumps[2] = {}, previous[2] = {};
    float worst = 0;
    unsigned trips = 0;
    constexpr unsigned pairs = 4096;
    for (unsigned n = 0; n < pairs; ++n) {
        float peak = sampleCurrent();
        if (!isfinite(peak)) {
            Serial.println("Idle scan ADC error");
            return;
        }
        worst = fmaxf(worst, peak);
        if (peak >= tripAmps) ++trips;
        for (int i = 0; i < 2; ++i) {
            low[i] = min(low[i], senseMv[i]);
            high[i] = max(high[i], senseMv[i]);
            if (n) jumps[i] = max(jumps[i], abs(senseMv[i] - previous[i]));
            previous[i] = senseMv[i];
        }
        if (n % 32 == 31) delay(1);
    }
    if (trips) calibrated = false;
    Serial.printf("Idle %u pairs: peak %.3f A, %u over limit\n", pairs, worst, trips);
    for (int i = 0; i < 2; ++i)
        Serial.printf("GPIO%d %d..%d mV, max jump %d mV\n", sensePins[i], low[i], high[i], jumps[i]);
}

void printCurrent() {
    Serial.printf("GPIO0 %.3f GPIO1 %.3f inferred %.3f A\n", amps[0], amps[1], amps[2]);
}

bool setupPwm() {
    for (int pin : phasePins) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);
    }

    ledc_timer_config_t timer{};
    timer.speed_mode = LEDC_LOW_SPEED_MODE;
    timer.timer_num = LEDC_TIMER_0;
    timer.duty_resolution = LEDC_TIMER_10_BIT;
    timer.freq_hz = pwmFrequency;
    timer.clk_cfg = LEDC_AUTO_CLK;
    if (ledc_timer_config(&timer) != ESP_OK) {
        return false;
    }

    // Use the same hardware timer and edge for all three phases.
    for (int i = 0; i < 3; ++i) {
        ledc_channel_config_t channel{};
        channel.gpio_num = phasePins[i];
        channel.speed_mode = LEDC_LOW_SPEED_MODE;
        channel.channel = phaseChannels[i];
        channel.timer_sel = LEDC_TIMER_0;
        if (ledc_channel_config(&channel) != ESP_OK) {
            return false;
        }
    }
    return true;
}

const char *encoderError = nullptr;
bool readEncoder(int &counts, int *statusOut = nullptr) {
    counts = -1;
    encoderError = "AS5600 I2C failure: check power, SDA and SCL.";
    if (!encoderBusReady) return false;
    Wire.beginTransmission(encoderAddress);
    Wire.write(encoderStatusRegister);
    if (Wire.endTransmission(false) != 0 ||
        Wire.requestFrom(encoderAddress, static_cast<size_t>(3)) != 3) return false;
    const int status = Wire.read();
    const int high = Wire.read();
    const int low = Wire.read();
    // Bench mode: weak field is diagnostic only; require magnet detection.
    if (status < 0 || high < 0 || low < 0) return false;
    if (statusOut) *statusOut = status;
    counts = ((high & 15) << 8) | low;
    if (!(status & magnetDetectedMask)) encoderError = "AS5600: magnet not detected.";
    else if (status & 0x08) encoderError = "AS5600: magnet too strong.";
    else encoderError = nullptr;
    return !encoderError;
}

// Idle only: don't add I2C transactions to the feedback loop.
void printDiagnostics() {
    int raw, status = 0;
    readEncoder(raw, &status);
    if (raw < 0) {
        Serial.println(encoderError);
        return;
    }
    Wire.beginTransmission(encoderAddress);
    Wire.write(0x1A); // AGC followed by 12-bit MAGNITUDE
    if (Wire.endTransmission(false) != 0 ||
        Wire.requestFrom(encoderAddress, static_cast<size_t>(3)) != 3) {
        Serial.println("AGC/magnitude read failed");
        return;
    }
    const int gain = Wire.read();
    const int high = Wire.read();
    const int low = Wire.read();
    Serial.printf("%.1f deg | STATUS=0x%02X AGC=%d MAG=%d | %s\n",
                  raw * (360.0f / 4096), status, gain, ((high & 15) << 8) | low,
                  encoderError ? encoderError : ((status & 0x10) ? "Weak field (advisory)" : "OK"));
}

bool setPhaseDuty(int phase, uint32_t duty) {
    const auto channel = phaseChannels[phase];
    return ledc_set_duty(LEDC_LOW_SPEED_MODE, channel, duty) == ESP_OK &&
           ledc_update_duty(LEDC_LOW_SPEED_MODE, channel) == ESP_OK;
}

bool shortTest = false;
constexpr uint32_t testMs = 2000;
constexpr float testIq = 0.12f;
struct SpeedSample {
    uint32_t ms;
    float rpm, ref, iq, target, id, vq;
};
SpeedSample speedLog[testMs / 10 + 1];
unsigned logged = 0;
const char *testStop = "No completed short test";

void printSpeedLog() {
    Serial.printf("%s | %u samples\n", testStop, logged);
    Serial.println("ms,rpm,ref,iq,target,id,vq");
    for (unsigned i = 0; i < logged; ++i) {
        const auto &v = speedLog[i];
        Serial.printf("%lu,%.2f,%.2f,%.3f,%.3f,%.3f,%.3f\n",
                      (unsigned long)v.ms, v.rpm, v.ref, v.iq, v.target, v.id, v.vq);
    }
}

void stopSpin(const char *reason) {
    for (int i = 0; i < 3; ++i) {
        if (!setPhaseDuty(i, 0)) {
            ledc_stop(LEDC_LOW_SPEED_MODE, phaseChannels[i], 0);
            pwmReady = false;
        }
    }
    spinning = false;
    Serial.println(reason);
    if (shortTest) {
        testStop = reason;
        Serial.printf("Short test: %u samples. Press l to replay.\n", logged);
    }
}

// Project the commanded voltage vector onto the three winding axes.
bool driveField(float angle, float volts) {
    for (int i = 0; i < 3; ++i) {
        float duty = 0.5f + volts / supplyVoltage * cosf(angle - i * phaseSpacing);
        if (!setPhaseDuty(i, lroundf(duty * dutySteps))) return false;
    }
    return true;
}

constexpr uint32_t sweepMs = 700;
constexpr uint32_t turnMs = settleTimeMs + sweepMs;
constexpr uint32_t returnMs = turnMs + settleTimeMs;
constexpr uint32_t alignMs = returnMs + sweepMs + settleTimeMs;
constexpr uint32_t brakeMs = 1800;
constexpr float countsPerPole = 4096.0f / polePairs;

struct Controller {
    int previous, position, origin, peak, sign;
    uint32_t sampleUs, reportMs, errorMs;
    float rpm, reference;
    foc::PhaseCheck phaseCheck;
    foc::Mapping mapping;
    float appliedAngle;
    bool samplingSweep;
    foc::CurrentLoop current;
    bool aligned;
} motor;

// Keep the last trip in RAM across subsequent runs. No serial I/O until PWM is off.
struct CurrentTrace {
    struct Sample {
        uint32_t us;
        int aMv, bMv;
        float a, b, c;
    } rows[12];
    unsigned next, count;
    uint32_t elapsedMs;
    float ref, actual;
    bool aligned;

    void record() {
        rows[next] = {micros(), senseMv[0], senseMv[1], amps[0], amps[1], amps[2]};
        next = (next + 1) % 12;
        if (count < 12) ++count;
    }
} trace, lastTrip;

void printTrip() {
    if (!lastTrip.count) {
        Serial.println("No current trip since boot.");
        return;
    }
    if (lastTrip.aligned)
        Serial.printf("Trip at %lu ms | speed | ref %.1f actual %.1f RPM\n",
                      (unsigned long)lastTrip.elapsedMs, lastTrip.ref, lastTrip.actual);
    else
        Serial.printf("Trip at %lu ms | alignment | encoder %.1f RPM (raw direction)\n",
                      (unsigned long)lastTrip.elapsedMs, lastTrip.actual);
    Serial.println("us before | GPIO0/1 mV | GPIO0 GPIO1 inferred amps | over limit");
    const auto &end = lastTrip.rows[(lastTrip.next + 11) % 12];
    for (unsigned n = lastTrip.count; n; --n) {
        const auto &v = lastTrip.rows[(lastTrip.next + 12 - n) % 12];
        Serial.printf("%lu | %d %d | %.3f %.3f %.3f | %s%s%s\n",
                      (unsigned long)(end.us - v.us), v.aMv, v.bMv, v.a, v.b, v.c,
                      fabsf(v.a) >= tripAmps ? "GPIO0 " : "", fabsf(v.b) >= tripAmps ? "GPIO1 " : "",
                      fabsf(v.c) >= tripAmps ? "inferred" : "");
    }
}

void startSpin() {
    motor = {};
    trace = {};
    if (!calibrated && !calibrateCurrent()) return;
    if (sampleCurrent() > 0.15f) {
        Serial.println("Unexpected idle current: check wiring and zero with z.");
        calibrated = false;
        return;
    }
    if (!pwmReady || !readEncoder(motor.previous)) {
        Serial.println(pwmReady ? encoderError : "PWM setup failed.");
        return;
    }
    showEncoder = false;
    showCurrent = false;
    if (shortTest) logged = 0;
    spinStarted = millis();
    motor.sampleUs = micros();
    spinning = true;
}

foc::PhaseCheck lastSweep;
bool sweepInterrupted = false;
bool sweepOnly = true;
void printSweep() {
    if (!lastSweep.count) {
        Serial.println("No phase samples available.");
        return;
    }
    const auto map = lastSweep.mapping();
    Serial.printf("Phase sweep: %u samples | %s\n", lastSweep.count,
                  sweepInterrupted ? "INCOMPLETE: pre-trip samples only" :
                  map == foc::Mapping::AC ? "PASS A/C (infer B)" :
                  map == foc::Mapping::AB ? "PASS A/B (infer C)" : "FAIL");
    for (int i = 0; i < 2; ++i) {
        const auto reason = lastSweep.issue(i);
        const int phase = i == 1 && lastSweep.fits(1, 2) ? 2 : i;
        Serial.printf("GPIO%d: rms %.3f A | %c peak %.3f A | match A %.2f B %.2f C %.2f | %s\n",
                      sensePins[i], sqrtf(lastSweep.energy[i] / lastSweep.count),
                      'A' + phase, lastSweep.amplitude(i, phase),
                      lastSweep.match(i, 0), lastSweep.match(i, 1), lastSweep.match(i, 2),
                      sweepInterrupted ? "diagnostic only" : (reason ? reason : "OK"));
    }
}

// Sweep one electrical revolution and return. Verify travel in both
// directions before trusting the encoder polarity and zero offset.
void alignRotor(uint32_t elapsed) {
    if (elapsed < settleTimeMs) motor.origin = motor.position;
    if (elapsed >= turnMs && elapsed < returnMs) motor.peak = motor.position;
    float turns = 0;
    if (elapsed >= returnMs)
        turns = fmaxf(0, 1 - (elapsed - returnMs) / float(sweepMs));
    else if (elapsed >= settleTimeMs)
        turns = fminf(1, (elapsed - settleTimeMs) / float(sweepMs));
    // ADC measurements precede this tick's PWM update, so use the previous field.
    if (motor.samplingSweep) {
        motor.phaseCheck.add(motor.appliedAngle, amps[0], amps[1]);
        if (elapsed >= turnMs) {
            lastSweep = motor.phaseCheck;
            sweepInterrupted = false;
            if (!lastSweep.valid() || sweepOnly) {
                stopSpin(lastSweep.valid() ? "Phase test complete: drive off" : "Current phase check failed: drive off");
                printSweep();
                return;
            }
        }
    }
    motor.samplingSweep = elapsed >= settleTimeMs && elapsed < turnMs;
    motor.appliedAngle = TWO_PI * turns;
    if (!driveField(motor.appliedAngle, foc::alignmentVolts * fminf(1, elapsed / 150.0f)))
        stopSpin("PWM fault");
}

void updateMotor() {
    uint32_t elapsed = millis() - spinStarted;
    const uint32_t duration = shortTest ? testMs : spinTimeMs;
    if (elapsed >= alignMs + duration) return stopSpin("Timeout: drive off");
    // Never feed a failed ADC conversion into the controller.
    const float peak = sampleCurrent();
    if (!isfinite(peak)) return stopSpin("ADC read failed");
    trace.record();
    if (peak >= tripAmps) {
        stopSpin("Current trip or sense fault");
        lastTrip = trace;
        lastTrip.elapsedMs = elapsed;
        lastTrip.aligned = motor.aligned;
        lastTrip.ref = motor.reference;
        lastTrip.actual = motor.aligned ? motor.sign * motor.rpm : motor.rpm;
        if (elapsed < turnMs || motor.samplingSweep) {
            lastSweep = motor.phaseCheck;
            sweepInterrupted = true;
        }
        printTrip();
        if (sweepInterrupted) printSweep();
        return;
    }
    int raw;
    if (!readEncoder(raw)) return stopSpin(encoderError);
    const uint32_t now = micros();
    const uint32_t period = now - motor.sampleUs;
    motor.sampleUs = now;
    if (!period || period > 10000) return stopSpin("Control timing fault");
    const float dt = period * 1e-6f;
    int delta = raw - motor.previous;
    if (delta > 2048) delta -= 4096;
    if (delta < -2048) delta += 4096;
    motor.previous = raw;
    if (abs(delta) > 8 + 4096 * 8 * dt) return stopSpin("Encoder jump");
    motor.position += delta;
    const float instant = delta * (60.0f / 4096) / dt;
    motor.rpm += dt / (0.025f + dt) * (instant - motor.rpm);
    if (fabsf(motor.rpm) > 250) return stopSpin("Overspeed");
    if (elapsed < alignMs) return alignRotor(elapsed);
    if (!motor.aligned) {
        motor.mapping = motor.phaseCheck.mapping();
        if (motor.mapping == foc::Mapping::unknown) return stopSpin("Incomplete current phase check");
        int travel = motor.peak - motor.origin;
        if (fabsf(abs(travel) - countsPerPole) > countsPerPole * 0.15f ||
            abs(motor.position - motor.origin) > countsPerPole * 0.08f ||
            fabsf(motor.rpm) > 5) return stopSpin("Alignment failed: check power, phases and encoder");
        motor.sign = travel > 0 ? 1 : -1;
        motor.origin = motor.position;
        motor.aligned = true;
    }

    const uint32_t remaining = alignMs + duration - elapsed;
    const float goal = shortTest ? (remaining <= 400 ? 0 : 10)
                                 : (remaining <= brakeMs ? 0 : direction * targetRpm);
    float step = (shortTest ? 40.0f : rampRpmPerSecond) * dt;
    motor.reference += constrain(goal - motor.reference, -step, step);
    const float measured = motor.sign * motor.rpm;
    const float error = motor.reference - measured;
    if (fabsf(error) > fmaxf(0.75f, fabsf(motor.reference) * 0.7f)) {
        if (!motor.errorMs) motor.errorMs = elapsed;
        if (elapsed - motor.errorMs > 700) return stopSpin("Speed tracking fault");
    } else motor.errorMs = 0;

    const float rotor = motor.sign * (motor.position - motor.origin) * (TWO_PI / countsPerPole);
    auto &loopPI = motor.current;
    loopPI.update(error, rotor, amps[0], foc::phaseB(motor.mapping, amps), dt, phaseVoltage,
                  shortTest ? testIq : foc::maxIq);
    if (shortTest) {
        const uint32_t ms = elapsed - alignMs;
        if (logged < sizeof(speedLog)/sizeof(speedLog[0]) && (!logged || ms >= speedLog[logged-1].ms + 10))
            speedLog[logged++] = {ms, measured, motor.reference, loopPI.iq, loopPI.target, loopPI.id, loopPI.vq};
        if (fabsf(measured) > 25 || measured < -5) return stopSpin("Short test: speed out of range");
    }
    const float volts = hypotf(loopPI.vd, loopPI.vq);
    if (!driveField(rotor + atan2f(loopPI.vq, loopPI.vd), volts)) return stopSpin("PWM fault");
    if (!shortTest && elapsed - motor.reportMs >= 250 && Serial.availableForWrite() >= 144) {
        motor.reportMs = elapsed;
        Serial.printf("RPM %.1f/%.1f | Iq %.3f/%.3f A | Id %.3f A | %.2f V\n",
                      measured, motor.reference, loopPI.iq, loopPI.target, loopPI.id, volts);
        printCurrent();
    }
}

void printControls() {
    Serial.println("u: idle current noise scan");
    Serial.println("b: select 10 RPM short test | l: replay short test");
    Serial.printf("PWM %lu Hz | drive off\n", (unsigned long)ledc_get_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0));
    Serial.println("v: select phase test only | n: select normal mode | g: start selected mode");
    Serial.printf("Current FOC: actual/target | Iq cap %.2f A | vector cap %.2f V\n", foc::maxIq, phaseVoltage);
    Serial.println("p: last phase report | t: last current trip (idle only)");
    Serial.println("z: zero with MKS powered, shaft still | i: idle currents | run: sampled currents");
    Serial.println("1-9: 1, 5, 10, 20, 40, 60, 100, 150, 200 RPM | +/-: 1 RPM");
    Serial.println("f/r: forward/reverse | s or 0: stop | e: idle encoder | d: diagnostics | ?: help");
    if (shortTest) Serial.println("Selected: align then 2 s at 10 RPM, Iq target capped at 0.12 A");
    else if (sweepOnly) Serial.println("Selected: phase test only (1 s)");
    else Serial.printf("g: align then run %lu s incl. deceleration | target %d RPM\n",
                  (unsigned long)(spinTimeMs / 1000), direction * targetRpm);
}

void setup() {
    Serial.begin(115200);
    pwmReady = setupPwm();
    adcReady = setupAdc();
    if (!adcReady) Serial.println("ADC setup failed");
    calibrateCurrent();
    encoderBusReady = Wire.begin(encoderSda, encoderScl, 100000);
    Wire.setTimeOut(5);
    if (!pwmReady) Serial.println("PWM setup failed.");
    printControls();
}

void loop() {
    const int command = Serial.read();
    if (command == 's' || command == '0') {
        if (spinning) stopSpin("Drive off");
    } else if (command == 'g' && !spinning) {
        startSpin();
    } else if (command == 'u' && !spinning) {
        scanIdleCurrent();
    } else if (command == 'l' && !spinning) {
        printSpeedLog();
    } else if ((command == 'v' || command == 'n' || command == 'b') && !spinning) {
        shortTest = command == 'b';
        sweepOnly = command == 'v';
        if (shortTest) Serial.println("Short test: g for alignment then 2 s at 10 RPM, Iq target <= 0.12 A");
        else Serial.println(sweepOnly ? "Phase test only: g for 1 s sweep" : "Normal mode: g to align and run");
    } else if (command == '?' && !spinning) {
        printControls();
    } else if (command == 'p' && !spinning) {
        printSweep();
    } else if (command == 't' && !spinning) {
        printTrip();
    } else if (command == 'd' && !spinning) {
        printDiagnostics();
    } else if (command == 'z' && !spinning) {
        calibrateCurrent();
    } else if (command == 'i' && !spinning) {
        showCurrent = !showCurrent;
        if (showCurrent && !calibrated) showCurrent = calibrateCurrent();
    } else if (command == 'e' && !spinning) {
        showEncoder = !showEncoder;
        lastEncoderPrint = millis() - 200;
    } else if (shortTest && command >= 0) {
        // Fixed speed and direction for this test.
    } else if ((command >= '1' && command <= '9') || command == '+' ||
               command == '-' || command == 'f' || command == 'r') {
        if (command == '+') targetRpm = min(200, targetRpm + 1);
        else if (command == '-') targetRpm = max(1, targetRpm - 1);
        else if (command == 'f' || command == 'r') direction = command == 'f' ? 1 : -1;
        else targetRpm = rpmPresets[command - '1'];
        if (!spinning || Serial.availableForWrite() >= 32)
            Serial.printf("Target: %d RPM\n", direction * targetRpm);
    }

    if (spinning) updateMotor();
    else {
        if (showCurrent && calibrated && millis() - lastCurrentPrint >= 250) {
            lastCurrentPrint = millis();
            if (isfinite(sampleCurrent())) printCurrent();
            else Serial.println("ADC read failed");
        }
        if (showEncoder && millis() - lastEncoderPrint >= 200) {
            lastEncoderPrint = millis();
            int raw;
            if (readEncoder(raw)) Serial.printf("%.1f deg\n", raw * (360.0f / 4096));
            else if (raw >= 0) Serial.printf("%.1f deg (untrusted) | %s\n", raw * (360.0f / 4096), encoderError);
            else Serial.println(encoderError);
        }
    }
    delay(1);
}
