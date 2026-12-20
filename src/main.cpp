#include "Arduino.h"
#include <Wire.h>
#include <driver/ledc.h>
#ifdef SMARTKNOB_TEST
#include "smartknob.h"
#endif

#ifndef CONFIG_IDF_TARGET_ESP32
#error "Select classic ESP32 (esp32dev) for the plug-in board."
#endif

// MKS Dual FOC V3.3 Plus. Rows are motors, columns are A, B, C.
constexpr int pins[2][3] = {{32, 33, 25}, {26, 27, 14}};
constexpr auto mode = LEDC_LOW_SPEED_MODE;
constexpr float busVolts = 12.0f;
constexpr float phaseVolts = 1.0f;
constexpr int polePairs = 7;  // FIT1034
constexpr float speedRadSec = 2.0f;
constexpr uint32_t durationMs = 15000;
bool active = false;
uint32_t started = 0;
uint32_t lastMessage = 0;
bool ready = false;

bool setupOutputs() {
    for (auto &motor : pins) {
        for (int pin : motor) {
            pinMode(pin, OUTPUT);
            digitalWrite(pin, LOW);
        }
    }
    ledc_timer_config_t timer{};
    timer.speed_mode = mode;
    timer.timer_num = LEDC_TIMER_0;
    timer.duty_resolution = LEDC_TIMER_10_BIT;
    timer.freq_hz = 20000;
    timer.clk_cfg = LEDC_AUTO_CLK;
    if (ledc_timer_config(&timer) != ESP_OK) return false;

    for (int i = 0; i < 6; ++i) {
        ledc_channel_config_t channel{};
        channel.speed_mode = mode;
        channel.timer_sel = LEDC_TIMER_0;
        channel.channel = static_cast<ledc_channel_t>(i);
        channel.gpio_num = pins[i / 3][i % 3];
        if (ledc_channel_config(&channel) != ESP_OK) return false;
    }
    return true;
}

bool writeDuty(int phase, uint32_t duty) {
    auto channel = static_cast<ledc_channel_t>(phase);
    return ledc_set_duty(mode, channel, duty) == ESP_OK &&
           ledc_update_duty(mode, channel) == ESP_OK;
}

void stopMotor() {
    for (int i = 0; i < 3; ++i) {
        if (!writeDuty(i, 0)) ready = false;
    }
    active = false;
    Serial0.println(ready ? "Stopped" : "PWM fault - disconnect motor power");
}

// STATUS and RAW ANGLE are consecutive AS5600 registers.
bool readAngle(float &angle) {
    Wire.beginTransmission(0x36);
    Wire.write(0x0B);
    if (Wire.endTransmission(false) != 0 || Wire.requestFrom(0x36, 3) != 3)
        return false;
    int status = Wire.read();
    if (!(status & 0x20)) return false; // No magnet detected.
    static bool warned = false;
    if (!active) warned = false;
    if ((status & 0x18) && !warned) {
        Serial0.println((status & 0x10) ? "Warning: weak magnet" : "Warning: strong magnet");
        warned = true;
    }
    int high = Wire.read();
    angle = ((high << 8) | Wire.read()) * (TWO_PI / 4096.0f);
    return true;
}

void drive(float field, float volts) {
    for (int phase = 0; phase < 3; ++phase) {
        float duty = 0.5f + volts / busVolts * sinf(field - phase * TWO_PI / 3);
        if (!writeDuty(phase, lroundf(1024 * duty))) {
            ready = false;
            stopMotor();
            return;
        }
    }
}

float difference(float angle, float previous) {
    float delta = angle - previous;
    if (delta > PI) delta -= TWO_PI;
    if (delta < -PI) delta += TWO_PI;
    return delta;
}

void setup() {
    Serial0.begin(115200);
    ready = setupOutputs() && Wire.begin(19, 18, 400000);
    Wire.setTimeOut(5);
}

#ifdef SMARTKNOB_TEST
bool webRun = false;
uint32_t heartbeat;

// Nonblocking !<key>:<integer> frames. Stop always preempts a partial frame.
int knobCommand(uint32_t now) {
    static int pos = -1, key, value;
    for (int n = 0; n < 32 && Serial0.available(); ++n) {
        int c = Serial0.read();
        if (c == 's') { pos = -1; return c; }
        if (c == '!') { pos = value = 0; continue; }
        if (pos >= 0) {
            if (c == '\n') {
                bool ok = pos >= 3 && pos <= 6 && smartknob::tune(key, value);
                pos = -1;
                if (ok) Serial0.printf("SET %d %d\n", key, value);
                else Serial0.println("Invalid setting");
                break;
            }
            if (pos == 1 && c == ':') ++pos;
            else if (pos != 1 && pos < 6 && c >= '0' && c <= '9') {
                if (!pos) key = c - '0';
                else value = value * 10 + c - '0';
                ++pos;
            } else pos = 7;
            continue;
        }
        if (c == '?') {
            using namespace smartknob;
            Serial0.printf("KNOB2 %d %ld %ld %ld %ld %ld %ld %d\n", clicksPerTurn,
                lroundf(peakVolts*1000), lroundf(damping*1000), lroundf(neutralHalfDegrees),
                lroundf(springPeakVolts*1000), lroundf(springTravelDegrees),
                lroundf(springDamping*1000), int(active));
            break;
        }
        if (c == '~') { heartbeat = now; continue; }
        if (!active) {
            webRun = c == 'P' || c == 'D' || c == 'C';
            if (webRun) heartbeat = now;
        }
        return c;
    }
    return -1;
}
#endif

void loop() {
    static float origin, previous, velocity, integral;
    static int direction;
    static uint32_t lastUs;
#ifdef SMARTKNOB_TEST
    static bool springMode;
    static bool alignOnly;
    static float springOffset;
#endif
    delay(1);
    uint32_t now = millis();
#ifdef SMARTKNOB_TEST
    int command = knobCommand(now);
    if (active && webRun && now - heartbeat > 900) command = 's';
    bool timedOut = !webRun && now - started >= durationMs;
#else
    int command = Serial0.read();
    bool timedOut = now - started >= durationMs;
#endif
    if (!active) {
        if (now - lastMessage >= 2000) {
#ifdef SMARTKNOB_TEST
            Serial0.println(ready ? "e: angle | a: detents | p: spring | hands off until Ready | s: stop" : "PWM/I2C setup failed");
#else
            Serial0.println(ready ? "e: angle | a: align + run M0 | s: stop" : "PWM/I2C setup failed");
#endif
            lastMessage = now;
        }
        bool start = command == 'a';
#ifdef SMARTKNOB_TEST
        if ((command == 'P' || command == 'D') && !direction) {
            Serial0.println("Alignment required");
            return;
        }
        alignOnly = command == 'C';
        if (alignOnly) direction = 0;
        start = start || command == 'p' || command == 'P' || command == 'D' || alignOnly;
        springMode = command == 'p' || command == 'P';
        if (!ready && start) Serial0.println("PWM/I2C setup failed");
#endif
        if (!ready || (!start && command != 'e')) return;
    } else if (command == 's' || timedOut) {
        stopMotor();
        return;
    }

    float angle;
    if (!readAngle(angle)) {
        direction = 0;
        if (active) stopMotor();
        Serial0.println("AS5600 read failed or no magnet detected");
        return;
    }
    if (!active) {
        if (command == 'e') {
            Serial0.printf("%.1f deg\n", angle * RAD_TO_DEG);
            return;
        }
        active = true;
        started = now;
#ifdef SMARTKNOB_TEST
        if (direction) {
            // Keep the electrical zero; only the haptic center moves on restart.
            previous = angle;
            velocity = springOffset = 0;
            lastUs = micros();
            Serial0.println("Ready");
            return;
        }
#else
        direction = 0;
#endif
    }

    // Settle, sweep one electrical turn to learn polarity, then settle again.
    uint32_t elapsed = now - started;
    if (!direction && elapsed < 400) {
        origin = angle;
        drive(0, phaseVolts * fminf(elapsed / 150.0f, 1));
    } else if (!direction && elapsed < 1700) {
        drive(TWO_PI * fminf((elapsed - 400) / 1000.0f, 1), phaseVolts);
    } else if (!direction) {
        float travel = difference(angle, origin);
        if (fabsf(fabsf(travel) - TWO_PI / polePairs) > 0.2f) {
            stopMotor();
            Serial0.println("Alignment failed");
            return;
        }
        direction = travel > 0 ? 1 : -1;
        origin = previous = angle;
        velocity = integral = 0;
#ifdef SMARTKNOB_TEST
        if (alignOnly) {
            stopMotor();
            if (ready) Serial0.println("ALIGNED");
            return;
        }
        drive(0, 0);
        if (!active) return;
        springOffset = 0;
        if (springMode) Serial0.println("Ready: spring centered here. s: stop");
        else Serial0.printf("Ready: turn knob (%d clicks/turn). s: stop\n", smartknob::clicksPerTurn);
#endif
        lastUs = micros();
    } else {
        uint32_t sampleUs = micros();
        float dt = (sampleUs - lastUs) * 1e-6f;
        lastUs = sampleUs;
        if (dt <= 0 || dt > 0.02f) {
            stopMotor();
            return;
        }
        float step = direction * difference(angle, previous);
        float speed = step / dt;
        previous = angle;
#ifdef SMARTKNOB_TEST
        velocity += dt / (0.005f + dt) * (speed - velocity);
        float displacement = direction * difference(angle, origin);
        // Accumulate across encoder wraps so the spring never flips at half a turn.
        springOffset += step;
        float volts = springMode ? smartknob::springVoltage(springOffset, velocity)
                                 : smartknob::voltage(springOffset, velocity);
        drive(polePairs * displacement + HALF_PI, volts);
        if (active && webRun && now - lastMessage >= 100 && Serial0.availableForWrite() >= 48) {
            Serial0.printf("LIVE %.1f %.2f\n", springOffset * RAD_TO_DEG, volts);
            lastMessage = now;
        }
#else
        velocity += dt / (0.03f + dt) * (speed - velocity);

        // PI speed control: apply signed voltage a quarter turn ahead of the rotor.
        float error = speedRadSec - velocity;
        integral = constrain(integral + error * dt, -phaseVolts, phaseVolts);
        float volts = constrain(0.2f * error + integral, -phaseVolts, phaseVolts);
        drive(direction * polePairs * (angle - origin) + HALF_PI, volts);
        if (now - lastMessage >= 250) {
            Serial0.printf("%.2f rad/s\n", velocity);
            lastMessage = now;
        }
#endif
    }
}
