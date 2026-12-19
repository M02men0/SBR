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
constexpr uint32_t durationMs = 1500;
int active = -1;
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
    auto channel = static_cast<ledc_channel_t>(3 * active + phase);
    return ledc_set_duty(mode, channel, duty) == ESP_OK &&
           ledc_update_duty(mode, channel) == ESP_OK;
}

void stopMotor() {
    for (int i = 0; i < 3; ++i) {
        if (!writeDuty(i, 0)) ready = false;
    }
    active = -1;
    Serial0.println(ready ? "Stopped" : "PWM fault - disconnect motor power");
}

void checkEncoder() {
    // J1 SDA_0 and SCL_0. Only run this check with the encoder powered.
    if (!Wire.begin(19, 18, 100000)) {
        Serial0.println("I2C setup failed");
        return;
    }
    Wire.beginTransmission(0x36);
    Serial0.println(Wire.endTransmission() == 0 ?
        "Encoder 0: ACK at 0x36" : "No ACK on SDA0/SCL0");
    Wire.end();
}

void setup() {
    ready = setupOutputs();
    Serial0.begin(115200);
}

void loop() {
    uint32_t now = millis();
    int command = Serial0.read();
    if (active < 0) {
        if (now - lastMessage >= 2000) {
            Serial0.println(ready ? "MKS OK | e: encoder | a: M0 | b: M1 | s: stop"
                                 : "USB OK | PWM setup failed");
            lastMessage = now;
        }
        if (command == 'e') checkEncoder();
        if (ready && (command == 'a' || command == 'b')) {
            active = command == 'a' ? 0 : 1;
            started = now;
        }
    } else {
        uint32_t elapsed = now - started;
        if (command == 's' || elapsed >= durationMs) {
            stopMotor();
        } else {
            // Ramp in at a fixed angle, then rotate the field open loop.
            float angle = polePairs * speedRadSec * (elapsed > 250 ? elapsed - 250 : 0) * 0.001f;
            float amplitude = (phaseVolts / busVolts) * fminf(elapsed / 150.0f, 1.0f);
            for (int phase = 0; phase < 3; ++phase) {
                float duty = 0.5f + amplitude * sinf(angle - phase * TWO_PI / 3.0f);
                if (!writeDuty(phase, lroundf(1024 * duty))) {
                    ready = false;
                    stopMotor();
                    break;
                }
            }
        }
    }
    delay(1);
}
