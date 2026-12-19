#include "Arduino.h"
#include <Wire.h>
#include <driver/ledc.h>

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

void loop() {
    static float origin, previous, velocity, integral;
    static int direction;
    static uint32_t lastUs;
    delay(1);
    int command = Serial0.read();
    uint32_t now = millis();
    if (!active) {
        if (now - lastMessage >= 2000) {
            Serial0.println(ready ? "e: angle | a: align + run M0 | s: stop" : "PWM/I2C setup failed");
            lastMessage = now;
        }
        if (!ready || (command != 'a' && command != 'e')) return;
    } else if (command == 's' || now - started >= durationMs) {
        stopMotor();
        return;
    }

    float angle;
    if (!readAngle(angle)) {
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
        direction = 0;
    }

    // Settle, sweep one electrical turn to learn polarity, then settle again.
    uint32_t elapsed = now - started;
    if (elapsed < 400) {
        origin = angle;
        drive(0, phaseVolts * fminf(elapsed / 150.0f, 1));
    } else if (elapsed < 1700) {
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
        lastUs = micros();
    } else {
        uint32_t sampleUs = micros();
        float dt = (sampleUs - lastUs) * 1e-6f;
        lastUs = sampleUs;
        if (dt <= 0 || dt > 0.02f) {
            stopMotor();
            return;
        }
        float speed = direction * difference(angle, previous) / dt;
        previous = angle;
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
    }
}
